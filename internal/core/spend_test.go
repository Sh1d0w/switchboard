package core

import (
	"context"
	"errors"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"switchboard/internal/store"
)

func spendSetup(t *testing.T) (*Engine, *store.Project, *store.Model, *store.Thread) {
	t.Helper()
	e := newTestEngine(t)
	yes := true
	pv, _ := e.st.CreateProvider("vendor", KindOpenAI, "https://api.openai.com/v1", "k")
	_ = e.st.SyncModels(pv.ID, []string{"big"}, map[string]store.Caps{"big": {Tools: &yes, PriceIn: 1, PriceOut: 1}})
	ms, _ := e.st.Models()
	m := &ms[0]
	p := &store.Project{Name: "p"}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	u := &store.User{Name: "dev"}
	if err := e.st.CreateUser(u, "x"); err != nil {
		t.Fatal(err)
	}
	th := &store.Thread{ProjectID: p.ID, Kind: "chat", ModelID: m.ID}
	if err := e.st.CreateThread(th); err != nil {
		t.Fatal(err)
	}
	if err := e.st.SetThreadActor(th.ID, u.ID); err != nil {
		t.Fatal(err)
	}
	return e, p, m, th
}

// A hard limit refuses the next call once spend reaches it; a top-up lifts it for the month.
func TestBudgetHardLimit(t *testing.T) {
	e, p, m, th := spendSetup(t)
	user := e.st.ThreadActor(th.ID)
	if err := e.st.SetBudget(store.Budget{Scope: store.ScopeProject, Target: p.ID, SoftUSD: 1, HardUSD: 2}); err != nil {
		t.Fatal(err)
	}
	if err := e.spendAllowed(p.ID, user, m); err != nil {
		t.Fatal(err)
	}
	e.recordUsage(th, m, tokenUsage{input: 1_500_000}) // $1.50: past soft, not hard
	if err := e.spendAllowed(p.ID, user, m); err != nil {
		t.Fatalf("refused under the hard limit: %v", err)
	}
	evs, _ := e.st.Events(p.ID, "", 0, 100)
	if !strings.Contains(typesOf(evs), "budget.soft") {
		t.Fatalf("no soft-limit event: %s", typesOf(evs))
	}
	e.recordUsage(th, m, tokenUsage{output: 600_000}) // $2.10
	var b ErrBudget
	if err := e.spendAllowed(p.ID, user, m); !errors.As(err, &b) || b.Scope != store.ScopeProject {
		t.Fatalf("over the hard limit: %v", err)
	}
	if err := e.st.TopUp(store.ScopeProject, p.ID, 5, store.Month(time.Now())); err != nil {
		t.Fatal(err)
	}
	if err := e.spendAllowed(p.ID, user, m); err != nil {
		t.Fatalf("after a top-up: %v", err)
	}
	// the person's own budget counts their usage (who started the turn)
	if err := e.st.SetBudget(store.Budget{Scope: store.ScopeUser, Target: user, Tokens: 2_000_000}); err != nil {
		t.Fatal(err)
	}
	if err := e.spendAllowed(p.ID, user, m); !errors.As(err, &b) || b.Scope != store.ScopeUser {
		t.Fatalf("over the person's token limit: %v", err)
	}
	if err := e.spendAllowed(p.ID, "someone-else", m); err != nil {
		t.Fatalf("someone else's turn is refused for dev's budget: %v", err)
	}
	// totals read from usage after a restart agree with the running ones
	e.ForgetSpend()
	if sp := e.Spent(store.ScopeUser, user); sp.Tokens != 2_100_000 {
		t.Fatalf("spent tokens after reading usage again: %d", sp.Tokens)
	}
}

// The kill switch refuses every call; the project's policy picks its models.
func TestKillSwitchAndModelPolicy(t *testing.T) {
	e, p, m, _ := spendSetup(t)
	if err := e.SetPaused(true); err != nil {
		t.Fatal(err)
	}
	if err := e.spendAllowed(p.ID, "", m); !errors.Is(err, ErrPaused) {
		t.Fatalf("paused: %v", err)
	}
	_ = e.SetPaused(false)
	if err := e.st.SetPolicy(p.ID, store.ProjectPolicy{Models: []string{"other"}}); err != nil {
		t.Fatal(err)
	}
	if err := e.spendAllowed(p.ID, "", m); err == nil || !strings.Contains(err.Error(), "doesn't use") {
		t.Fatalf("a model off the project's list: %v", err)
	}
	if err := e.st.SetPolicy(p.ID, store.ProjectPolicy{LocalOnly: true}); err != nil {
		t.Fatal(err)
	}
	if err := e.spendAllowed(p.ID, "", m); err == nil || !strings.Contains(err.Error(), "self-hosted") {
		t.Fatalf("a vendor's model in a local-only project: %v", err)
	}
}

func TestSelfHosted(t *testing.T) {
	for url, want := range map[string]bool{
		"http://127.0.0.1:11434/v1": true, "http://192.168.1.5:8000/v1": true, "http://100.101.1.2/v1": true,
		"http://gpu-box:8000/v1": true, "http://llm.tail1234.ts.net/v1": true, "http://localhost:1234/v1": true,
		"https://openrouter.ai/api/v1": false, "https://8.8.8.8/v1": false,
	} {
		if got := selfHosted(&store.Provider{Kind: KindCompatible, BaseURL: url}); got != want {
			t.Errorf("%s: %v", url, got)
		}
	}
	if selfHosted(&store.Provider{Kind: KindOpenAI, BaseURL: "http://127.0.0.1/v1"}) {
		t.Error("a vendor's API kind counted as self-hosted")
	}
}

func TestCapEffort(t *testing.T) {
	m := &store.Model{Caps: store.Caps{Efforts: []string{"low", "medium", "high", "max"}}}
	for _, c := range [][3]string{{"max", "high", "high"}, {"low", "high", "low"}, {"max", "", "max"}, {"xhigh", "minimal", ""}, {"max", "xhigh", "high"}} {
		if got := capEffort(m, c[0], c[1]); got != c[2] {
			t.Errorf("capEffort(%s, cap %s) = %q, want %q", c[0], c[1], got, c[2])
		}
	}
}

func typesOf(evs []store.Event) string {
	var out []string
	for _, ev := range evs {
		out = append(out, ev.Type)
	}
	return strings.Join(out, ",")
}

// The gateway refuses a chat's request over budget before it reaches the vendor, tells the
// chat, and lowers effort to the project's cap.
func TestGatewayBudgetAndEffortCap(t *testing.T) {
	e := newTestEngine(t)
	f := &fakeOR{}
	srv := f.serve(t)
	pv, _ := e.st.CreateProvider("OpenRouter", KindOpenRouter, srv.URL+"/api/v1", "sk-or-real")
	if _, err := e.SetEnabledModels(context.Background(), pv.ID, []string{"anthropic/claude-opus-5.5"}); err != nil {
		t.Fatal(err)
	}
	p := &store.Project{Name: "p", DefaultModel: pv.ID + "/anthropic/claude-opus-5.5"}
	_ = e.st.CreateProject(p)
	th := &store.Thread{ProjectID: p.ID, Kind: "chat", ModelID: p.DefaultModel, Effort: "xhigh"}
	_ = e.st.CreateThread(th)
	gw := newGateway(e, th.ID)
	send := func() int {
		rec := httptest.NewRecorder()
		gw.ServeHTTP(rec, httptest.NewRequest("POST", "/v1/chat/completions", strings.NewReader(`{"model":"anthropic/claude-opus-5.5","messages":[],"tools":[{"type":"function","function":{"name":"bash","parameters":{}}}]}`)))
		return rec.Code
	}
	_ = e.st.SetPolicy(p.ID, store.ProjectPolicy{EffortCap: "high"})
	if code := send(); code != 200 {
		t.Fatalf("%d", code)
	}
	f.mu.Lock()
	up, sent := f.body[len(f.body)-1], len(f.body)
	f.mu.Unlock()
	if !strings.Contains(up, `"effort":"high"`) {
		t.Errorf("effort over the cap went out: %s", up)
	}
	m, _ := e.st.Model(p.DefaultModel)
	_ = e.addUsage(p.ID, th.ID, "", m, tokenUsage{cost: 3})
	_ = e.st.SetBudget(store.Budget{Scope: store.ScopeServer, HardUSD: 2})
	if code := send(); code != http.StatusForbidden {
		t.Fatalf("over budget: %d", code)
	}
	f.mu.Lock()
	after := len(f.body)
	f.mu.Unlock()
	if after != sent {
		t.Fatal("a refused request reached the vendor")
	}
	evs, _ := e.st.Events("", th.ID, 0, 10)
	if !strings.Contains(typesOf(evs), "model.refused") {
		t.Fatalf("the chat wasn't told: %s", typesOf(evs))
	}
}

// A restricted model runs only for maintainers, however a turn got to it; embeddings
// aren't held to the project's list of chat models.
func TestRestrictedModelByActor(t *testing.T) {
	e, p, m, th := spendSetup(t)
	dev := e.st.ThreadActor(th.ID)
	_ = e.st.SetRestricted(m.ID, true)
	_ = e.st.SetMember(p.ID, dev, store.RoleMember, "manual", "")
	if err := e.spendAllowed(p.ID, dev, m); err == nil || !strings.Contains(err.Error(), "maintainers only") {
		t.Fatalf("a member's turn on a restricted model: %v", err)
	}
	_ = e.st.SetMember(p.ID, dev, store.RoleMaintainer, "manual", "")
	if err := e.spendAllowed(p.ID, dev, m); err != nil {
		t.Fatalf("a maintainer's turn: %v", err)
	}
	_ = e.st.SetPolicy(p.ID, store.ProjectPolicy{Models: []string{"some-chat-model"}})
	if err := e.embedAllowed(p.ID, m); err != nil {
		t.Fatalf("embeddings held to the chat model list: %v", err)
	}
	_ = e.st.SetPolicy(p.ID, store.ProjectPolicy{LocalOnly: true})
	if err := e.embedAllowed(p.ID, m); err == nil {
		t.Fatal("a vendor's embeddings in a local-only project")
	}
}

// A person's message says who sent it.
func TestMessageSaysWhoSentIt(t *testing.T) {
	e, _, _, th := spendSetup(t)
	payload := map[string]any{"text": "hi"}
	e.signMessage(th, payload)
	by, _ := payload["by"].(map[string]string)
	if by["name"] != "dev" {
		t.Fatalf("by: %v", payload["by"])
	}
}
