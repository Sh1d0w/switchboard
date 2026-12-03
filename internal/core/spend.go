package core

import (
	"errors"
	"fmt"
	"log"
	"net/netip"
	"net/url"
	"slices"
	"strings"
	"sync"
	"time"

	"switchboard/internal/store"
)

// ---------- spend limits and model access, checked before every model call ----------

// spendAllowed runs before each model request (the gateway, the advisor, titles, memory
// embeddings) and recordUsage counts after it: no reservations, so a hard limit can be
// overshot by the requests already in flight in its scope, each up to its output limit.
// Totals are kept in memory, read from usage the first time a scope is asked about in a
// month, and added to as usage is recorded.

// ErrPaused: an admin paused every agent (the kill switch).
var ErrPaused = fmt.Errorf("an admin paused every agent on this server: model calls are refused until they resume them")

// ErrBudget: a hard limit was reached.
type ErrBudget struct {
	Scope string // server | project | user
	Who   string // who can raise it
}

func (e ErrBudget) Error() string {
	what := map[string]string{store.ScopeServer: "This server's", store.ScopeProject: "This project's", store.ScopeUser: "Your"}[e.Scope]
	return fmt.Sprintf("Budget reached: %s monthly budget is used up. Nothing was lost; %s can raise it (it resets on the 1st).", what, e.Who)
}

type spendMeter struct {
	mu     sync.Mutex
	month  string
	totals map[string]*store.Spent // "server:", "project:<id>", "user:<id>"
	warned map[string]bool         // soft limits already announced this month
}

func spendKey(scope, target string) string { return scope + ":" + target }

// spent is a scope's spend this month.
func (e *Engine) spent(scope, target string) store.Spent {
	m := &e.spend
	m.mu.Lock()
	defer m.mu.Unlock()
	now := time.Now()
	if month := store.Month(now); m.month != month {
		m.month, m.totals, m.warned = month, map[string]*store.Spent{}, map[string]bool{}
	}
	k := spendKey(scope, target)
	if sp, ok := m.totals[k]; ok {
		return *sp
	}
	sp, err := e.st.SpentSince(scope, target, store.MonthStart(now))
	if err != nil {
		log.Printf("spend of %s: %v", k, err)
		return sp // (not kept: read again next time)
	}
	m.totals[k] = &sp
	return sp
}

// countSpend adds a recorded request to the totals already read (the others read it from
// usage when first asked).
func (e *Engine) countSpend(projectID, userID string, usd float64, tokens int64) {
	m := &e.spend
	m.mu.Lock()
	defer m.mu.Unlock()
	if m.month != store.Month(time.Now()) {
		return // (the new month's totals are read afresh)
	}
	for _, k := range []string{spendKey(store.ScopeServer, ""), spendKey(store.ScopeProject, projectID), spendKey(store.ScopeUser, userID)} {
		if sp, ok := m.totals[k]; ok {
			sp.USD += usd
			sp.Tokens += tokens
		}
	}
}

// ForgetSpend drops the totals (after usage rows are deleted with a project or chat).
func (e *Engine) ForgetSpend() {
	e.spend.mu.Lock()
	e.spend.month = ""
	e.spend.mu.Unlock()
}

// Paused says whether the kill switch is on.
func (e *Engine) Paused() bool { return e.st.Setting("models_paused") == "1" }

// SetPaused turns the kill switch on or off, and tells every client.
func (e *Engine) SetPaused(paused bool) error {
	v := ""
	if paused {
		v = "1"
	}
	if err := e.st.SetSetting("models_paused", v); err != nil {
		return err
	}
	if paused { // every turn under way stops now (its queued messages stay, for after)
		e.mu.Lock()
		live := make([]*threadRT, 0, len(e.rts))
		for _, rt := range e.rts {
			live = append(live, rt)
		}
		e.mu.Unlock()
		for _, rt := range live {
			rt.push(Command{Type: "cancel"})
		}
	}
	e.Emit("", "", "server.paused", map[string]bool{"paused": paused}, false)
	return nil
}

// spendAllowed says whether a model request for a project, run for a user ("" before
// accounts), may go out now.
func (e *Engine) spendAllowed(projectID, userID string, m *store.Model) error {
	if e.Paused() {
		return ErrPaused
	}
	if err := e.modelAllowedIn(projectID, m); err != nil {
		return err
	}
	// a restricted model runs only for a maintainer, however it was picked (a mention, an
	// agent's spawn): the person the turn runs for decides
	if userID != "" && e.st.Restricted(m.ID) && e.st.MayRun(projectID, userID) != "" {
		return fmt.Errorf("%s is for this project's maintainers only", modelName(m))
	}
	return e.budgetsAllow(projectID, userID)
}

// embedAllowed: memory embeddings aren't chat models, so a project's model list doesn't
// apply; the kill switch, local only and budgets do.
func (e *Engine) embedAllowed(projectID string, m *store.Model) error {
	if e.Paused() {
		return ErrPaused
	}
	if projectID != "" && e.st.Policy(projectID).LocalOnly {
		if pv, err := e.st.Provider(m.ProviderID); err != nil || !selfHosted(pv) {
			return fmt.Errorf("this project uses self-hosted models only, and %s isn't one", modelName(m))
		}
	}
	return e.budgetsAllow(projectID, "")
}

// budgetsAllow checks every budget in scope (the server's, the project's, the person's).
func (e *Engine) budgetsAllow(projectID, userID string) error {
	scopes := [][2]string{{store.ScopeServer, ""}, {store.ScopeProject, projectID}}
	if userID != "" {
		scopes = append(scopes, [2]string{store.ScopeUser, userID})
	}
	month := store.Month(time.Now())
	for _, sc := range scopes {
		b := e.st.Budget(sc[0], sc[1])
		if b == nil {
			continue
		}
		sp := e.spent(sc[0], sc[1])
		if (b.Hard(month) > 0 && sp.USD >= b.Hard(month)) || (b.Tokens > 0 && sp.Tokens >= b.Tokens) {
			who := "an admin"
			if sc[0] == store.ScopeProject {
				who = "an admin (the project's maintainers see it)"
			}
			return ErrBudget{Scope: sc[0], Who: who}
		}
		if b.SoftUSD > 0 && sp.USD >= b.SoftUSD {
			e.softLimit(sc[0], sc[1], projectID, b, sp)
		}
	}
	return nil
}

// softLimit tells the project (and admins) once a month that a soft limit was passed.
func (e *Engine) softLimit(scope, target, projectID string, b *store.Budget, sp store.Spent) {
	k := spendKey(scope, target)
	e.spend.mu.Lock()
	seen := e.spend.warned[k]
	e.spend.warned[k] = true
	e.spend.mu.Unlock()
	if seen {
		return
	}
	pid := projectID
	if scope == store.ScopeServer {
		pid = "" // (server-wide: admins)
	}
	e.Emit(pid, "", "budget.soft", map[string]any{"scope": scope, "target": target, "soft_usd": b.SoftUSD, "spent_usd": sp.USD}, false)
}

// ---------- model access ----------

// modelAllowedIn: the project's policy lets its chats use model m (its allowlist, and
// self-hosted only when it's local only). Checked when a model is chosen and again at every
// request, so taking a model off the list reaches chats that are already running.
func (e *Engine) modelAllowedIn(projectID string, m *store.Model) error {
	pol := e.st.Policy(projectID)
	if len(pol.Models) > 0 && !slices.Contains(pol.Models, m.ID) {
		return fmt.Errorf("this project doesn't use %s: pick one of its models", modelName(m))
	}
	if pol.LocalOnly {
		pv, err := e.st.Provider(m.ProviderID)
		if err != nil || !selfHosted(pv) {
			return fmt.Errorf("this project uses self-hosted models only, and %s isn't one", modelName(m))
		}
	}
	return nil
}

// ModelAllowed says whether a project may use a model (for choosing one).
func (e *Engine) ModelAllowed(projectID, modelID string) error {
	m, err := e.st.Model(modelID)
	if err != nil {
		return fmt.Errorf("unknown model %q", modelID)
	}
	return e.modelAllowedIn(projectID, m)
}

func modelName(m *store.Model) string {
	if m.Caps.Label != "" {
		return m.Caps.Label
	}
	return m.Name
}

// selfHosted: a provider on this computer or the private network (loopback, private and
// mesh addresses, and names that only resolve inside it). Only OpenAI-compatible servers
// run there; the vendors' APIs never do.
func selfHosted(pv *store.Provider) bool {
	if pv.Kind != KindCompatible {
		return false
	}
	u, err := url.Parse(pv.BaseURL)
	if err != nil {
		return false
	}
	host := strings.ToLower(u.Hostname())
	if ip, err := netip.ParseAddr(host); err == nil {
		return ip.IsLoopback() || ip.IsPrivate() || ip.IsLinkLocalUnicast() || cgnat.Contains(ip.Unmap())
	}
	return host == "localhost" || !strings.Contains(host, ".") || strings.HasSuffix(host, ".ts.net") ||
		strings.HasSuffix(host, ".local") || strings.HasSuffix(host, ".internal") || strings.HasSuffix(host, ".lan")
}

// capEffort is level, or when it asks for more than the project's cap, the most model m
// takes within the cap ("" when it takes none: the vendor's default).
func capEffort(m *store.Model, level, cap string) string {
	if level == "" || cap == "" || slices.Index(effortLevels, level) <= slices.Index(effortLevels, cap) {
		return level
	}
	best := ""
	for _, l := range effortLevels[:slices.Index(effortLevels, cap)+1] {
		if m.Caps.HasEffort(l) {
			best = l
		}
	}
	return best
}

// modelRefused tells a chat why its model request was refused (once a minute at most: a
// runner that asks again gets the same answer without a new line each time).
func (e *Engine) modelRefused(t *store.Thread, err error) {
	if last, ok := e.refusedAt.Load(t.ID); ok && time.Since(last.(time.Time)) < time.Minute {
		return
	}
	e.refusedAt.Store(t.ID, time.Now())
	kind := "paused"
	var b ErrBudget
	switch {
	case errors.As(err, &b):
		kind = "budget"
	case !errors.Is(err, ErrPaused):
		kind = "model"
	}
	e.Emit(t.ProjectID, t.ID, "model.refused", map[string]string{"kind": kind, "error": err.Error()}, false)
}

// Spent is a budget scope's spend this month.
func (e *Engine) Spent(scope, target string) store.Spent { return e.spent(scope, target) }

// EffortRank orders effort levels (-1 for one Switchboard doesn't know).
func EffortRank(level string) int { return slices.Index(effortLevels, level) }

// signMessage adds who sent a person's message to a chat ("by": {"id", "name"}), for shared
// chats and the record. Messages from before accounts have none.
func (e *Engine) signMessage(t *store.Thread, payload map[string]any) {
	id := e.st.ThreadActor(t.ID)
	if id == "" {
		return
	}
	if u, err := e.st.User(id); err == nil {
		payload["by"] = map[string]string{"id": u.ID, "name": u.Name, "display": u.Display}
	}
}

// KeySource is where the vault key came from: file, credential or command.
func (e *Engine) KeySource() string {
	if e.cfg.KeySource == "" {
		return "file"
	}
	return e.cfg.KeySource
}

// LiveChats is how many chats have a runtime now.
func (e *Engine) LiveChats() int {
	e.mu.Lock()
	defer e.mu.Unlock()
	return len(e.rts)
}
