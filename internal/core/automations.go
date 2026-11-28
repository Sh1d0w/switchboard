package core

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"log"
	"slices"
	"strings"
	"time"

	"switchboard/internal/store"
)

// Automations: each starts an agent with the user's instructions on a timetable. A run is an
// ordinary chat in its own container, so it has the project's memory, skills and everything
// else: a helper under the project's main chat that reports there (mode helper, what
// schedules did), or a chat of its own (mode chat). The repositories it checks out can be
// limited (Thread.Repos), and the user can let it push its own branch and open a pull request
// (allow_push, allow_pr). Each run is recorded (automation_runs) and follows its chat's
// status: done, needed the user, failed or stopped.

// retryAfter: a run that couldn't start is tried again this much later, until it starts.
const retryAfter = 5 * time.Minute

var (
	automationModes  = []string{"helper", "chat"}
	automationNotify = []string{"never", "attention", "always"}
	automationAfter  = []string{"archive", "keep"}
)

// normalizeAutomation checks and tidies an automation against its project. checkWhen: its
// timetable is new or changed (or it's being switched on), so the frequency limit and a
// one-off's time in the future are checked; a row from before keeps a timetable it had.
func (e *Engine) normalizeAutomation(x *store.Automation, checkWhen bool) error {
	x.Name, x.Task, x.TZ, x.Model = strings.TrimSpace(x.Name), strings.TrimSpace(x.Task), strings.TrimSpace(x.TZ), strings.TrimSpace(x.Model)
	x.Cron = strings.Join(strings.Fields(x.Cron), " ")
	switch {
	case x.Name == "":
		return fmt.Errorf("an automation needs a name")
	case len([]rune(x.Name)) > 80:
		return fmt.Errorf("the name is too long (80 characters at most)")
	case x.Task == "":
		return fmt.Errorf("an automation needs instructions")
	case len(x.Task) > 32<<10:
		return fmt.Errorf("the instructions are too long (32 KB at most)")
	}
	if strings.ContainsAny(x.Name, "\n\r") {
		x.Name = strings.Join(strings.Fields(x.Name), " ")
	}
	if x.Mode == "" {
		x.Mode = "helper"
	}
	if x.Notify == "" {
		x.Notify = "attention"
	}
	if x.After == "" {
		x.After = "archive"
	}
	switch {
	case !slices.Contains(automationModes, x.Mode):
		return fmt.Errorf("mode must be helper or chat")
	case !slices.Contains(automationNotify, x.Notify):
		return fmt.Errorf("notify must be never, attention or always")
	case !slices.Contains(automationAfter, x.After):
		return fmt.Errorf("after must be archive or keep")
	}
	if x.OnceAt > 0 {
		x.Cron = ""
	}
	if err := checkTimetable(x.Cron, x.OnceAt, x.TZ); err != nil {
		if checkWhen || !strings.Contains(err.Error(), "at most every") {
			return err
		}
	}
	if checkWhen && x.OnceAt > 0 && x.Enabled && x.OnceAt <= time.Now().UnixMilli() {
		return fmt.Errorf("that time has passed: pick a time in the future")
	}
	p, err := e.st.Project(x.ProjectID)
	if err != nil {
		return fmt.Errorf("no project %q", x.ProjectID)
	}
	names := map[string]bool{}
	for _, r := range ProjectRepos(p) {
		names[r.Name] = true
	}
	var repos []string
	for _, r := range x.Repos {
		r = strings.TrimSpace(r)
		if !names[r] {
			return fmt.Errorf("the project has no repository %q", r)
		}
		if !slices.Contains(repos, r) {
			repos = append(repos, r)
		}
	}
	if repos == nil {
		repos = []string{}
	}
	x.Repos = repos
	if x.Model != "" {
		if _, err := e.st.Model(x.Model); err != nil {
			return fmt.Errorf("unknown model %q", x.Model)
		}
	}
	return nil
}

// view fills what the engine adds to an automation: its timetable in words, next runs, the
// run going on and the last one.
func (e *Engine) view(x *store.Automation, last *store.AutomationRun) {
	x.Describe = describeTimetable(x.Cron, x.OnceAt, x.TZ)
	x.Next = []int64{}
	if x.Enabled {
		if ts, err := nextRuns(x.Cron, x.OnceAt, x.TZ, time.Now(), 3); err == nil {
			for _, t := range ts {
				x.Next = append(x.Next, t.UnixMilli())
			}
		}
	}
	x.Last, x.RunningThread, x.Failing = last, "", false
	if last != nil {
		if last.Status == "starting" || last.Status == "running" || last.Status == "needs_you" {
			x.RunningThread = last.ThreadID
		}
		x.Failing = last.Status == "error" || last.Status == "start_failed" || last.Status == "stopped"
	}
}

// Automations lists a project's automations ("" every project's), as the app shows them.
func (e *Engine) Automations(projectID string) ([]store.Automation, error) {
	xs, err := e.st.Automations(projectID)
	if err != nil {
		return nil, err
	}
	last, _ := e.st.LastRuns(projectID)
	for i := range xs {
		e.view(&xs[i], last[xs[i].ID])
	}
	return xs, nil
}

// Automation is one automation, as the app shows it.
func (e *Engine) Automation(id string) (*store.Automation, error) {
	x, err := e.st.Automation(id)
	if err != nil {
		return nil, err
	}
	var last *store.AutomationRun
	if rs, _ := e.st.Runs(id, 1); len(rs) > 0 {
		last = &rs[0]
	}
	e.view(x, last)
	return x, nil
}

// emitAutomation tells the apps (and, when an agent did it, that agent's chat) what happened
// to an automation.
func (e *Engine) emitAutomation(action string, x *store.Automation, by, reason string, run *store.AutomationRun, notify bool) {
	if cur, err := e.Automation(x.ID); err == nil {
		x = cur
	} else if x.Describe == "" { // deleted: the definition as it was
		e.view(x, nil)
	}
	payload := map[string]any{"action": action, "automation": x, "by": by}
	if reason != "" {
		payload["reason"] = reason
	}
	if run != nil {
		payload["run"] = run
	}
	if notify {
		payload["notify"] = true
	}
	thread := ""
	if by != "" && by != "user" { // an agent's change shows in its chat
		thread = by
	}
	e.Emit(x.ProjectID, thread, "automation", payload, false)
}

// CreateAutomation stores the user's new automation. resolves: an agent's proposal (an
// approval) this one replaces, answered as declined.
func (e *Engine) CreateAutomation(x *store.Automation, resolves string) error {
	x.ID, x.Rev, x.CreatedBy, x.Approved, x.Legacy = "", 0, "user", 0, false
	if err := e.normalizeAutomation(x, true); err != nil {
		return err
	}
	if err := e.st.CreateAutomation(x); err != nil {
		return err
	}
	e.emitAutomation("created", x, "user", "", nil, false)
	e.replaceProposal(resolves, x)
	return nil
}

// AutomationPatch is a change to an automation: only the fields given change.
type AutomationPatch struct {
	Name      *string   `json:"name"`
	Task      *string   `json:"task"`
	Cron      *string   `json:"cron"`
	OnceAt    *int64    `json:"once_at"`
	TZ        *string   `json:"tz"`
	Repos     *[]string `json:"repos"`
	Model     *string   `json:"model"`
	Mode      *string   `json:"mode"`
	Notify    *string   `json:"notify"`
	After     *string   `json:"after"`
	AllowPush *bool     `json:"allow_push"`
	AllowPR   *bool     `json:"allow_pr"`
	Enabled   *bool     `json:"enabled"`
}

func (p *AutomationPatch) apply(x *store.Automation) {
	set := func(dst *string, v *string) {
		if v != nil {
			*dst = *v
		}
	}
	set(&x.Name, p.Name)
	set(&x.Task, p.Task)
	set(&x.TZ, p.TZ)
	set(&x.Model, p.Model)
	set(&x.Mode, p.Mode)
	set(&x.Notify, p.Notify)
	set(&x.After, p.After)
	if p.Cron != nil {
		x.Cron = *p.Cron
		if strings.TrimSpace(x.Cron) != "" && p.OnceAt == nil {
			x.OnceAt = 0
		}
	}
	if p.OnceAt != nil {
		x.OnceAt = *p.OnceAt
		if x.OnceAt > 0 && p.Cron == nil {
			x.Cron = ""
		}
	}
	if p.Repos != nil {
		x.Repos = *p.Repos
	}
	if p.AllowPush != nil {
		x.AllowPush = *p.AllowPush
	}
	if p.AllowPR != nil {
		x.AllowPR = *p.AllowPR
	}
	if p.Enabled != nil {
		x.Enabled = *p.Enabled
	}
}

// UpdateAutomation changes the user's automation. ifRev >= 0: only while it's at that rev
// (store.ErrConflict otherwise: someone changed it since).
func (e *Engine) UpdateAutomation(id string, p AutomationPatch, ifRev int, resolves string) (*store.Automation, error) {
	cur, err := e.st.Automation(id)
	if err != nil {
		return nil, err
	}
	if ifRev >= 0 && cur.Rev != ifRev {
		return nil, fmt.Errorf("%w: the automation changed since you opened it (now revision %d)", store.ErrConflict, cur.Rev)
	}
	x := *cur
	x.Repos = slices.Clone(cur.Repos)
	p.apply(&x)
	whenChanged := x.Cron != cur.Cron || x.OnceAt != cur.OnceAt || x.TZ != cur.TZ || (x.Enabled && !cur.Enabled)
	if err := e.normalizeAutomation(&x, whenChanged); err != nil {
		return nil, err
	}
	if err := e.st.UpdateAutomation(&x, ifRev); err != nil {
		if errors.Is(err, store.ErrConflict) {
			return nil, fmt.Errorf("%w: the automation changed since you opened it (now revision %d)", store.ErrConflict, x.Rev)
		}
		return nil, err
	}
	action := "updated"
	if p.Enabled != nil && onlyEnabled(p) {
		action = map[bool]string{true: "enabled", false: "paused"}[x.Enabled]
	}
	if x.Enabled && !cur.Enabled {
		e.retries.Delete(x.ID)
	}
	e.emitAutomation(action, &x, "user", "", nil, false)
	e.replaceProposal(resolves, &x)
	return e.Automation(id)
}

func onlyEnabled(p AutomationPatch) bool {
	q := p
	q.Enabled = nil
	return q == AutomationPatch{}
}

// DeleteAutomation removes an automation and its run history (its runs' chats stay).
// by: "user", or the agent's chat that deleted it (with its reason).
func (e *Engine) DeleteAutomation(id, by, reason string) error {
	x, err := e.st.Automation(id)
	if err != nil {
		return err
	}
	if err := e.st.DeleteAutomation(id); err != nil {
		return err
	}
	e.retries.Delete(id)
	e.view(x, nil)
	x.Next = []int64{}
	e.emitAutomation("deleted", x, by, reason, nil, false)
	return nil
}

// RestoreAutomation brings back a deleted automation from its definition (the event of its
// deletion), switched off and without its history.
func (e *Engine) RestoreAutomation(def store.Automation) (*store.Automation, error) {
	if _, err := e.st.Automation(def.ID); err == nil {
		return nil, fmt.Errorf("%w: that automation exists", store.ErrConflict)
	}
	x := store.Automation{ID: def.ID, ProjectID: def.ProjectID, Name: def.Name, Task: def.Task, Cron: def.Cron, OnceAt: def.OnceAt, TZ: def.TZ,
		Repos: def.Repos, Model: def.Model, Mode: def.Mode, Notify: def.Notify, After: def.After, AllowPush: def.AllowPush, AllowPR: def.AllowPR,
		CreatedBy: def.CreatedBy, Approved: def.Approved}
	if x.CreatedBy == "" {
		x.CreatedBy = "user"
	}
	if x.OnceAt > 0 && x.OnceAt <= time.Now().UnixMilli() { // a one-off that ran: kept as it was, off
		x.Enabled = false
	}
	if err := e.normalizeAutomation(&x, false); err != nil {
		return nil, err
	}
	if !strings.HasPrefix(x.ID, "sc_") || len(x.ID) > 40 {
		x.ID = ""
	}
	if err := e.st.CreateAutomation(&x); err != nil {
		if !errors.Is(err, store.ErrConflict) {
			return nil, err
		}
		x.ID = ""
		if err := e.st.CreateAutomation(&x); err != nil {
			return nil, err
		}
	}
	e.emitAutomation("restored", &x, "user", "", nil, false)
	return e.Automation(x.ID)
}

// SetAutomationEnabled switches an automation on or off. by: "user" or an agent's chat.
func (e *Engine) SetAutomationEnabled(id string, on bool, by, reason string) error {
	x, err := e.st.Automation(id)
	if err != nil {
		return err
	}
	if on && x.OnceAt > 0 && x.OnceAt <= time.Now().UnixMilli() {
		return fmt.Errorf("its one-off time has passed: pick a new time to switch it on")
	}
	if err := e.st.SetAutomationEnabled(id, on); err != nil {
		return err
	}
	if on {
		e.retries.Delete(id)
	}
	e.emitAutomation(map[bool]string{true: "enabled", false: "paused"}[on], x, by, reason, nil, false)
	return nil
}

// PreviewTimetable is what the editor shows while the user picks a timetable: the next runs
// and the timetable in words, or what's wrong with it.
func PreviewTimetable(cron string, onceAt int64, tz string) (next []int64, describe string, err error) {
	cron = strings.Join(strings.Fields(cron), " ")
	if err := checkTimetable(cron, onceAt, tz); err != nil {
		return nil, "", err
	}
	if onceAt > 0 && onceAt <= time.Now().UnixMilli() {
		return nil, "", fmt.Errorf("that time has passed: pick a time in the future")
	}
	ts, err := nextRuns(cron, onceAt, tz, time.Now(), 3)
	if err != nil {
		return nil, "", err
	}
	next = []int64{}
	for _, t := range ts {
		next = append(next, t.UnixMilli())
	}
	return next, describeTimetable(cron, onceAt, tz), nil
}

// AutomationRuns is an automation's run history, newest first.
func (e *Engine) AutomationRuns(id string, limit int) ([]store.AutomationRun, error) {
	if _, err := e.st.Automation(id); err != nil {
		return nil, err
	}
	return e.st.Runs(id, limit)
}

// ---------- running ----------

// RunAutomation starts an automation's run now (the user's "Run now", or sbctl). A run
// already going doesn't stop another one by hand.
func (e *Engine) RunAutomation(id string) (*store.Thread, *store.AutomationRun, error) {
	x, err := e.st.Automation(id)
	if err != nil {
		return nil, nil, err
	}
	run := &store.AutomationRun{AutomationID: x.ID, ProjectID: x.ProjectID, Trigger: "manual", Status: "starting", Attempts: 1}
	t, err := e.startRun(x)
	if err != nil {
		run.Status, run.Error, run.Ended = "start_failed", err.Error(), time.Now().UnixMilli()
		_ = e.st.AddRun(run)
		e.emitAutomation("run", x, "user", "", run, false)
		return nil, run, err
	}
	run.ThreadID = t.ID
	if err := e.st.AddRun(run); err != nil {
		return nil, nil, err
	}
	e.ranAutomation(x, t, run)
	return t, run, nil
}

// runRepos is the set of repositories a chat checks out (nil: all of the project's). An
// automation's run whose repositories are all gone from the project can't start.
func runRepos(t *store.Thread, p *store.Project) (map[string]bool, error) {
	if t.Repos == nil {
		return nil, nil
	}
	only := map[string]bool{}
	for _, r := range ProjectRepos(p) {
		if slices.Contains(t.Repos, r.Name) {
			only[r.Name] = true
		}
	}
	if len(only) == 0 {
		return nil, fmt.Errorf("none of the repositories this chat works on (%s) is in the project any more", strings.Join(t.Repos, ", "))
	}
	return only, nil
}

// startRun makes and starts the chat of one run.
func (e *Engine) startRun(x *store.Automation) (*store.Thread, error) {
	p, err := e.st.Project(x.ProjectID)
	if err != nil {
		return nil, err
	}
	var repos []string // nil: all
	if len(x.Repos) > 0 {
		repos = []string{}
		for _, r := range ProjectRepos(p) {
			if slices.Contains(x.Repos, r.Name) {
				repos = append(repos, r.Name)
			}
		}
		if len(repos) == 0 {
			return nil, fmt.Errorf("none of its repositories (%s) is in the project any more", strings.Join(x.Repos, ", "))
		}
	}
	model := x.Model
	if model != "" {
		if _, err := e.st.Model(model); err != nil {
			return nil, fmt.Errorf("its model %q is gone: pick another", model)
		}
	}
	loc, err := zone(x.TZ)
	if err != nil {
		loc = time.Local
	}
	title := plainTitle(clip(x.Name+" · "+time.Now().In(loc).Format("Jan 2 15:04"), 60))
	prep := func(t *store.Thread) { t.Title, t.Automation, t.Repos = title, x.ID, repos }

	if x.Mode == "chat" {
		if model == "" {
			model = p.DefaultModel
		}
		if model == "" {
			return nil, fmt.Errorf("pick a default model for the project first")
		}
		t := &store.Thread{ProjectID: p.ID, Kind: "chat", ModelID: model}
		prep(t)
		if err := e.st.CreateThread(t); err != nil {
			return nil, err
		}
		e.Emit(p.ID, t.ID, "thread", t, false)
		// the instructions are the user's words, written ahead: shown as theirs, but the turn
		// they start isn't the user's (no permission comes with it; Grant.User stays false)
		e.Emit(p.ID, t.ID, "user_message", map[string]any{"text": x.Task, "automation": x.ID, "name": x.Name, "grant": store.Grant{}}, false)
		body := fmt.Sprintf("[Switchboard] The automation %q started this chat: a scheduled run, with nobody watching. "+
			"Its instructions, which the user wrote when they set it up, follow. Do the work, then end with a short summary of what you did and found. "+
			"Only ask the user (switchboard_ask_user) when you can't go on without them.\n\n%s", x.Name, x.Task)
		if err := e.st.PutMail(&store.Mail{ThreadID: t.ID, FromThread: "automation", Kind: "system", Body: body}); err != nil {
			return nil, err
		}
		e.wake(t.ID)
		return t, nil
	}
	main, err := e.MainThread(x.ProjectID)
	if err != nil {
		return nil, err
	}
	return e.spawnPrepared(main, "scheduled", x.Task, model, store.Grant{}, prep, nil)
}

// ranAutomation records a run that started and tells the apps (and, for a helper, its
// coordinator's chat).
func (e *Engine) ranAutomation(x *store.Automation, t *store.Thread, run *store.AutomationRun) {
	if x.Mode != "chat" && t.ParentID != "" {
		e.Emit(x.ProjectID, t.ParentID, "automation_ran", map[string]any{"automation": x.ID, "name": x.Name, "child": t.ID, "run": run.ID}, false)
	}
	e.trackRun(t.ID, run.ID)
	e.emitAutomation("run", x, "user", "", run, false)
}

// due starts the automations whose time has come. One that came due while the daemon was
// off runs once when it starts, not once per missed time.
func (e *Engine) dueAutomations(now time.Time) {
	xs, err := e.st.Automations("")
	if err != nil {
		return
	}
	last, _ := e.st.LastRuns("")
	for i := range xs {
		x := &xs[i]
		if !x.Enabled {
			continue
		}
		var due time.Time
		if x.OnceAt > 0 {
			if x.LastRun < x.OnceAt {
				due = time.UnixMilli(x.OnceAt)
			}
		} else {
			from := time.UnixMilli(max(x.LastRun, x.Created, x.Since))
			if ts, err := nextRuns(x.Cron, 0, x.TZ, from, 1); err == nil && len(ts) == 1 {
				due = ts[0]
			}
		}
		if due.IsZero() || due.After(now) {
			continue
		}
		if v, ok := e.retries.Load(x.ID); ok && now.Before(v.(time.Time)) {
			continue // a failed start is tried again every few minutes
		}
		e.runDue(x, last[x.ID], now)
	}
}

// runDue starts one automation that came due: skipped when its previous run is still going,
// retried later when it can't start.
func (e *Engine) runDue(x *store.Automation, last *store.AutomationRun, now time.Time) {
	ms := now.UnixMilli()
	if last != nil && (last.Status == "starting" || last.Status == "running") {
		run := &store.AutomationRun{AutomationID: x.ID, ProjectID: x.ProjectID, Trigger: "schedule", Started: ms, Ended: ms, Status: "skipped",
			Error: "the previous run was still going"}
		_ = e.st.AddRun(run)
		_ = e.st.AutomationDue(x.ID, ms, "", "")
		e.emitAutomation("run", x, "user", "", run, false)
		return
	}
	// a start that failed before is this one, tried again
	run := &store.AutomationRun{AutomationID: x.ID, ProjectID: x.ProjectID, Trigger: "schedule", Started: ms, Status: "starting"}
	retry := last != nil && last.Status == "start_failed" && last.Trigger == "schedule" && last.Ended == 0
	if retry {
		run = last
	}
	run.Attempts++
	t, err := e.startRun(x)
	if err != nil {
		run.Status, run.Error = "start_failed", err.Error()
		if retry {
			_ = e.st.UpdateRun(run)
		} else {
			_ = e.st.AddRun(run)
		}
		e.retries.Store(x.ID, now.Add(retryAfter))
		_ = e.st.SetAutomationError(x.ID, err.Error())
		if run.Attempts == 1 { // said once: a notice in the inbox, and the app's toast
			log.Printf("automation %s (%s) couldn't start: %v", x.ID, x.Name, err)
			e.automationNotice(x, err)
		}
		e.emitAutomation("run", x, "user", "", run, run.Attempts == 1 && x.Notify != "never")
		return
	}
	e.retries.Delete(x.ID)
	run.Status, run.ThreadID, run.Error = "starting", t.ID, ""
	if retry {
		_ = e.st.UpdateRun(run)
	} else {
		_ = e.st.AddRun(run)
	}
	_ = e.st.AutomationDue(x.ID, ms, t.ID, "")
	e.ranAutomation(x, t, run)
}

// automationNotice puts "couldn't start" in the user's inbox.
func (e *Engine) automationNotice(x *store.Automation, err error) {
	body, _ := json.Marshal(map[string]string{"action": "automation_failed", "automation_id": x.ID, "name": x.Name, "error": clip(err.Error(), 500)})
	it := &store.InboxItem{ProjectID: x.ProjectID, Kind: "automation", Body: string(body)}
	if e.st.PutInbox(it) == nil {
		e.Emit(x.ProjectID, "", "automation_notice", map[string]any{"id": it.ID, "automation": x.ID, "name": x.Name, "error": clip(err.Error(), 500)}, false)
	}
}

// trackRun follows a run's chat (statusChanged).
func (e *Engine) trackRun(threadID string, runID int64) { e.runChats.Store(threadID, runID) }

// runStatus is what a run's chat status means for the run, given the run's own status;
// "" for no change.
func runStatus(run, chat string, openInbox bool) string {
	switch chat {
	case "running": // (a chat goes starting, then idle once its container is up, then running)
		if run == "starting" {
			return "running"
		}
	case "idle", "done": // its turn ended (a chat), or it reported (a helper)
		if run == "running" || run == "needs_you" || (run == "starting" && chat == "done") {
			if openInbox {
				return "needs_you"
			}
			return "done"
		}
	case "error":
		if run == "starting" || run == "running" || run == "needs_you" {
			return "error"
		}
	case "stopped":
		if run == "starting" || run == "running" || run == "needs_you" {
			return "stopped"
		}
	}
	return ""
}

// statusChanged moves a run on when its chat's status changes: running, finished (done, or
// it needs the user), failed or stopped. A finished run's chat is archived or kept open as
// the automation says (a run that needs the user is never archived), and the user is told
// as its notify setting says.
func (e *Engine) statusChanged(threadID, status string) {
	v, ok := e.runChats.Load(threadID)
	if !ok {
		return
	}
	l := e.lock("run:" + threadID)
	l.Lock()
	defer l.Unlock()
	run, err := e.st.Run(v.(int64))
	if err != nil {
		e.runChats.Delete(threadID)
		return
	}
	open := e.st.OpenInbox(threadID) > 0
	next := runStatus(run.Status, status, open)
	if next == "" || next == run.Status {
		return
	}
	was := run.Status
	run.Status = next
	finished := next != "running"
	if finished {
		run.Ended = time.Now().UnixMilli()
		if was == "needs_you" && next == "done" {
			run.Answered = true
		}
		if next == "error" {
			run.Error = "the chat stopped with an error"
		}
	}
	if next == "done" || next == "error" || next == "stopped" {
		e.runChats.Delete(threadID)
	}
	_ = e.st.UpdateRun(run)
	x, err := e.st.Automation(run.AutomationID)
	if err != nil {
		return
	}
	if finished {
		if next == "done" && x.After == "archive" {
			_ = e.SetArchived(threadID, true)
		} else if next == "needs_you" {
			_ = e.SetArchived(threadID, false)
		}
	}
	notify := false
	switch x.Notify {
	case "always":
		notify = finished
	case "attention":
		notify = next == "needs_you" || next == "error" || next == "stopped"
	}
	e.emitAutomation("run", x, "user", "", run, notify)
}

// keepRunOpen: a helper an automation started stays out of the archive when it reports,
// if the automation keeps its runs open or the run needs the user.
func (e *Engine) keepRunOpen(t *store.Thread) bool {
	if t.Automation == "" {
		return false
	}
	if e.st.OpenInbox(t.ID) > 0 {
		return true
	}
	x, err := e.st.Automation(t.Automation)
	return err == nil && x.After == "keep"
}

// automationGrant adds what the user allowed an automation's runs (pushing their own branch,
// opening a pull request) to a run's permission. Read live: switching it off holds at once.
func (e *Engine) automationGrant(t *store.Thread, g store.Grant) store.Grant {
	if t.Automation == "" {
		return g
	}
	if x, err := e.st.Automation(t.Automation); err == nil {
		g.Push = g.Push || x.AllowPush || x.AllowPR
		g.PR = g.PR || x.AllowPR
	}
	return g
}

// reconcileRuns catches up with runs whose chat changed while no one was listening (a
// restart, a lagging subscription) or is gone.
func (e *Engine) reconcileRuns() {
	runs, err := e.st.ActiveRuns()
	if err != nil {
		return
	}
	for _, r := range runs {
		if r.ThreadID == "" {
			continue
		}
		e.trackRun(r.ThreadID, r.ID)
		t, err := e.st.Thread(r.ThreadID)
		if err != nil {
			r.Status, r.Ended, r.Error = "stopped", time.Now().UnixMilli(), "its chat was deleted"
			_ = e.st.UpdateRun(&r)
			e.runChats.Delete(r.ThreadID)
			continue
		}
		if t.Status != "idle" || r.Status != "starting" { // (idle and starting: not begun yet)
			e.statusChanged(t.ID, t.Status)
		}
	}
}

// RunAutomations starts due automations and follows their runs until ctx ends.
func (e *Engine) RunAutomations(ctx context.Context) {
	sub := e.hub.Subscribe("")
	defer e.hub.Unsubscribe(sub)
	go func() {
		for {
			select {
			case <-ctx.Done():
				return
			case ev := <-sub.C:
				switch ev.Type {
				case "status":
					var p struct{ Status string }
					if json.Unmarshal(ev.Payload, &p) == nil {
						e.statusChanged(ev.ThreadID, p.Status)
					}
				case "question", "approval":
					// a run asking the user while it works: it needs them (shown at once)
					if _, ok := e.runChats.Load(ev.ThreadID); ok {
						e.needsUser(ev.ThreadID)
					}
				}
			}
		}
	}()
	tick := time.NewTicker(20 * time.Second)
	defer tick.Stop()
	for {
		e.reconcileRuns()
		e.dueAutomations(time.Now())
		select {
		case <-ctx.Done():
			return
		case <-tick.C:
		}
	}
}

// needsUser marks a running run as needing the user (it asked something).
func (e *Engine) needsUser(threadID string) {
	v, ok := e.runChats.Load(threadID)
	if !ok {
		return
	}
	l := e.lock("run:" + threadID)
	l.Lock()
	defer l.Unlock()
	run, err := e.st.Run(v.(int64))
	if err != nil || (run.Status != "running" && run.Status != "starting") {
		return
	}
	run.Status = "needs_you"
	_ = e.st.UpdateRun(run)
	_ = e.SetArchived(threadID, false)
	if x, err := e.st.Automation(run.AutomationID); err == nil {
		e.emitAutomation("run", x, "user", "", run, x.Notify != "never")
	}
}
