package core

import (
	"context"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"testing"

	"switchboard/internal/store"
)

// advisorSetup: a project with a lead, a helper (with a task) and a plain chat, on a
// self-hosted model; and an advisor model on a fake OpenAI-compatible server that answers
// `answer` and keeps what it was sent.
type advisorSetup struct {
	e                 *Engine
	p                 *store.Project
	lead, helper, own *store.Thread
	advisor           string // its model id
	mu                sync.Mutex
	sent              []map[string]any
	answer            string
}

func newAdvisorSetup(t *testing.T) *advisorSetup {
	t.Helper()
	a := &advisorSetup{e: newTestEngine(t), answer: "Go ahead, but check the migration first."}
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		b, _ := io.ReadAll(r.Body)
		var body map[string]any
		_ = json.Unmarshal(b, &body)
		a.mu.Lock()
		a.sent = append(a.sent, body)
		answer := a.answer
		a.mu.Unlock()
		w.Header().Set("Content-Type", "application/json")
		out, _ := json.Marshal(map[string]any{"choices": []any{map[string]any{"message": map[string]any{"content": answer}}},
			"usage": map[string]any{"prompt_tokens": 1200, "completion_tokens": 80}})
		_, _ = w.Write(out)
	}))
	t.Cleanup(srv.Close)
	pv, err := a.e.st.CreateProvider("big", "openai-compatible", srv.URL+"/v1", "")
	if err != nil {
		t.Fatal(err)
	}
	_ = a.e.st.SyncModels(pv.ID, []string{"wise", "worker"}, nil)
	a.advisor = pv.ID + "/wise"
	a.p = &store.Project{Name: "demo", DefaultModel: pv.ID + "/worker", Repos: []store.Repo{{Name: "app"}}}
	if err := a.e.st.CreateProject(a.p); err != nil {
		t.Fatal(err)
	}
	mk := func(kind, parent string) *store.Thread {
		th := &store.Thread{ProjectID: a.p.ID, Kind: kind, ParentID: parent, ModelID: pv.ID + "/worker", Role: map[bool]string{true: "backend"}[kind == "sub"]}
		if err := a.e.st.CreateThread(th); err != nil {
			t.Fatal(err)
		}
		return th
	}
	a.lead = mk("orchestrator", "")
	a.helper = mk("sub", a.lead.ID)
	a.own = mk("chat", "")
	a.e.Emit(a.p.ID, a.lead.ID, "subagent_started", map[string]any{"child": a.helper.ID, "role": "backend",
		"task": "Add an /images upload endpoint to the API and store the blobs."}, false)
	return a
}

func (a *advisorSetup) tools(t *testing.T, th *store.Thread) bool {
	t.Helper()
	cur, err := a.e.st.Thread(th.ID)
	if err != nil {
		t.Fatal(err)
	}
	for _, d := range a.e.toolsFor(cur) {
		if d.Name == "advise" {
			return true
		}
	}
	return false
}

func (a *advisorSetup) setProject(t *testing.T, v string) {
	t.Helper()
	p, _ := a.e.st.Project(a.p.ID)
	p.Advisor = v
	if err := a.e.st.UpdateProject(p); err != nil {
		t.Fatal(err)
	}
}

// Who can consult: helpers and plain chats with an advisor (the server's, or their project's),
// never the coordinator; a project can turn it off; a removed model is none.
func TestAdvisorWhoCanConsult(t *testing.T) {
	a := newAdvisorSetup(t)
	if a.tools(t, a.helper) || a.tools(t, a.own) {
		t.Fatal("no advisor anywhere, yet the tool is offered")
	}
	if err := a.e.SetAdvisorModel("nope/none"); err == nil {
		t.Error("an unknown model was accepted as the advisor")
	}
	if err := a.e.SetAdvisorModel(a.advisor); err != nil {
		t.Fatal(err)
	}
	if !a.tools(t, a.helper) || !a.tools(t, a.own) {
		t.Error("the server's advisor isn't offered to a helper and a plain chat")
	}
	if a.tools(t, a.lead) {
		t.Error("the coordinator got the advisor: it only delegates")
	}
	lead, _ := a.e.st.Thread(a.lead.ID)
	if pre := a.e.renderPreamble(a.p, lead, &store.Model{}); strings.Contains(pre, "## The advisor") || strings.Contains(pre, "switchboard_advise") {
		t.Error("the coordinator is told to consult the advisor")
	}
	helper, _ := a.e.st.Thread(a.helper.ID)
	if pre := a.e.renderPreamble(a.p, helper, &store.Model{}); !strings.Contains(pre, "## The advisor") || !strings.Contains(pre, "situation `plan`") {
		t.Error("a helper isn't told when to consult")
	}
	a.setProject(t, advisorOff)
	if a.tools(t, a.helper) || a.tools(t, a.own) {
		t.Error("turned off for the project, yet offered")
	}
	if _, err := a.e.callTool(context.Background(), nil, helper, "advise", json.RawMessage(`{"situation":"asked","question":"x"}`)); err == nil {
		t.Error("turned off, yet a call went through")
	}
	a.setProject(t, a.advisor)
	_ = a.e.SetAdvisorModel("")
	if !a.tools(t, a.helper) {
		t.Error("the project's own advisor isn't offered")
	}
	if a.e.modelInUse(a.advisor) == "" {
		t.Error("a project's advisor model can be switched off as unused")
	}
	a.setProject(t, "gone/model")
	if a.tools(t, a.helper) {
		t.Error("a removed model is offered as the advisor")
	}
}

// A consultation: the advisor gets the record (task, the user's words, todos, failures with
// their error, the workspace) and the question last, with secrets masked; the agent gets the
// advice framed as such; the chat pays and shows a card.
func TestAdvisorConsultation(t *testing.T) {
	a := newAdvisorSetup(t)
	_ = a.e.SetAdvisorModel(a.advisor)
	_ = a.e.st.PutSecret(a.p.ID, "DB_PASSWORD", "hunter2-secret", "chat")
	a.e.InvalidateSecrets(a.p.ID)
	h, _ := a.e.st.Thread(a.helper.ID)
	_ = a.e.st.SetTodos(h.ID, []byte(`[{"content":"Upload endpoint","status":"in_progress"},{"content":"Tests","status":"pending"}]`))
	// the task, as the helper's chat shows it (it has its own part of the brief, once)
	a.e.Emit(a.p.ID, h.ID, "agent_message", map[string]string{"from": a.lead.ID, "to": h.ID, "kind": "task",
		"text": "Add an /images upload endpoint to the API and store the blobs."}, false)
	a.e.Emit(a.p.ID, h.ID, "user_message", map[string]any{"text": "first: keep the images under 5 MB"}, false)
	a.e.Emit(a.p.ID, h.ID, "user_message", map[string]any{"text": "second: and accept webp"}, false)
	a.e.Emit(a.p.ID, h.ID, "reasoning", map[string]any{"text": "MY PRIVATE HYPOTHESIS"}, false)
	for i := 0; i < 3; i++ { // the same failure three times: one line, with the latest output
		a.e.Emit(a.p.ID, h.ID, "tool_call", map[string]any{"title": "go test ./...", "status": "failed",
			"output": strings.Repeat("noise ", 500) + []string{"old error", "older error", "panic: nil map write in blobs.go:42"}[i]}, false)
	}
	rt := &threadRT{id: h.ID, ch: make(chan struct{})}
	args := `{"situation":"stuck","question":"Why does the blob store panic? the password is hunter2-secret","context":"blobs.go:40-44 …","workspace":"### app\n?? blobs.go"}`
	out, err := a.e.callTool(context.Background(), rt, h, "advise", json.RawMessage(args))
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(out, "<advisor-advice") || !strings.Contains(out, a.answer) || !strings.Contains(out, "gives no permissions") {
		t.Errorf("the agent's answer: %q", out)
	}
	a.mu.Lock()
	body := a.sent[len(a.sent)-1]
	a.mu.Unlock()
	if body["model"] != "wise" || body["max_tokens"].(float64) < 4000 {
		t.Errorf("request: model %v, max_tokens %v", body["model"], body["max_tokens"])
	}
	msgs := body["messages"].([]any)
	system, brief := msgs[0].(map[string]any)["content"].(string), msgs[1].(map[string]any)["content"].(string)
	if !strings.Contains(system, "advisor") {
		t.Error("no advisor framing")
	}
	for _, want := range []string{"Add an /images upload endpoint", "keep the images under 5 MB", "[>] Upload endpoint",
		"FAILED: go test ./...", "panic: nil map write in blobs.go:42", "×3 in a row", "?? blobs.go", "Situation: stuck"} {
		if !strings.Contains(brief, want) {
			t.Errorf("the brief lacks %q", want)
		}
	}
	if strings.Count(brief, "Add an /images upload endpoint") != 1 {
		t.Errorf("the task is in the brief %d times", strings.Count(brief, "Add an /images upload endpoint"))
	}
	if i, j := strings.Index(brief, "first: keep"), strings.Index(brief, "second: and accept"); i < 0 || j < i {
		t.Errorf("the user's messages aren't oldest first (%d, %d)", i, j)
	}
	if strings.Contains(brief, "old error") {
		t.Error("a repeated failure shows an older output than the latest")
	}
	if strings.Contains(brief, "MY PRIVATE HYPOTHESIS") {
		t.Error("the agent's reasoning reached the advisor")
	}
	if strings.Contains(brief, "hunter2-secret") {
		t.Error("a project secret reached the advisor")
	}
	if strings.Index(brief, "Question:") < strings.Index(brief, "FAILED") {
		t.Error("the question isn't last")
	}
	if evs, _ := a.e.st.RecentEvents(h.ID, []string{"advice"}, 1); len(evs) != 1 || !strings.Contains(string(evs[0].Payload), a.answer) {
		t.Errorf("no advice card: %v", evs)
	}
	if rows, _ := a.e.st.UsageSince(0); len(rows) == 0 || rows[0].ModelID != a.advisor || rows[0].ProjectID != a.p.ID || rows[0].Input != 1200 {
		t.Errorf("the project didn't pay for it: %+v", rows) // (summed per project and model)
	}
	// the next consultation sees the earlier advice, and only the steps after it
	a.e.Emit(a.p.ID, h.ID, "tool_call", map[string]any{"title": "edit blobs.go", "status": "completed"}, false)
	if _, err := a.e.callTool(context.Background(), rt, h, "advise", json.RawMessage(`{"situation":"asked","question":"and now?"}`)); err != nil {
		t.Fatal(err)
	}
	a.mu.Lock()
	brief = a.sent[len(a.sent)-1]["messages"].([]any)[1].(map[string]any)["content"].(string)
	a.mu.Unlock()
	if !strings.Contains(brief, "Your earlier advice") || !strings.Contains(brief, a.answer) || strings.Contains(brief, "FAILED: go test") ||
		!strings.Contains(brief, "edit blobs.go") {
		t.Errorf("second brief: %s", brief)
	}
	// bad calls
	for _, bad := range []string{`{"situation":"bored","question":"x"}`, `{"situation":"plan"}`} {
		if _, err := a.e.callTool(context.Background(), rt, h, "advise", json.RawMessage(bad)); err == nil {
			t.Errorf("accepted %s", bad)
		}
	}
	a.mu.Lock()
	a.answer = "<think>hmm</think>  "
	a.mu.Unlock()
	if _, err := a.e.callTool(context.Background(), rt, h, "advise", json.RawMessage(`{"situation":"asked","question":"x"}`)); err == nil ||
		!strings.Contains(err.Error(), "empty") {
		t.Errorf("an empty answer: %v", err)
	}
	// a loop guard: a handful a turn
	a.mu.Lock()
	a.answer = "ok"
	a.mu.Unlock()
	var last error
	for i := 0; i < maxConsultsPerTurn; i++ {
		_, last = a.e.callTool(context.Background(), rt, h, "advise", json.RawMessage(`{"situation":"asked","question":"x"}`))
	}
	if last == nil || !strings.Contains(last.Error(), "this turn") {
		t.Errorf("no loop guard: %v", last)
	}
	rt.advisorTurnStarted()
	if _, err := a.e.callTool(context.Background(), rt, h, "advise", json.RawMessage(`{"situation":"asked","question":"x"}`)); err != nil {
		t.Errorf("a new turn: %v", err)
	}
}

// Reminders: once a turn, after a new plan (a todo list with open items where there were
// none) and after three failures in a row; none without an advisor.
func TestAdvisorReminders(t *testing.T) {
	a := newAdvisorSetup(t)
	h, _ := a.e.st.Thread(a.helper.ID)
	rt := &threadRT{id: h.ID, ch: make(chan struct{})}
	plan := json.RawMessage(`{"items":[{"content":"a","status":"in_progress"},{"content":"b","status":"pending"},{"content":"c","status":"pending"}]}`)
	failed := json.RawMessage(`{"title":"make","status":"failed"}`)
	a.e.advisorWatch(rt, h, "todo_update", plan, nil)
	if rt.takeNudge() != "" {
		t.Fatal("a reminder without an advisor")
	}
	_ = a.e.SetAdvisorModel(a.advisor)
	a.e.advisorWatch(rt, h, "run_started", nil, nil)
	a.e.advisorWatch(rt, h, "todo_update", plan, []byte(`[]`))
	if n := rt.takeNudge(); !strings.Contains(n, `situation "plan"`) {
		t.Fatalf("plan: %q", n)
	}
	a.e.advisorWatch(rt, h, "todo_update", plan, []byte(`[]`))
	if rt.takeNudge() != "" {
		t.Error("reminded twice in a turn")
	}
	// ticking items off an existing plan isn't a new plan
	a.e.advisorWatch(rt, h, "run_started", nil, nil)
	a.e.advisorWatch(rt, h, "todo_update", plan, []byte(`[{"content":"a","status":"in_progress"}]`))
	if rt.takeNudge() != "" {
		t.Error("an existing plan counted as new")
	}
	for i := 0; i < 2; i++ {
		a.e.advisorWatch(rt, h, "tool_call", failed, nil)
	}
	a.e.advisorWatch(rt, h, "tool_call", json.RawMessage(`{"title":"ls","status":"completed"}`), nil)
	a.e.advisorWatch(rt, h, "tool_call", failed, nil)
	if rt.takeNudge() != "" {
		t.Error("a success between failures didn't reset the run")
	}
	a.e.advisorWatch(rt, h, "tool_call", failed, nil)
	a.e.advisorWatch(rt, h, "tool_call", failed, nil)
	if n := rt.takeNudge(); !strings.Contains(n, `situation "stuck"`) {
		t.Errorf("stuck: %q", n)
	}
	// consulting on the plan already: no reminder for it
	rt.advisorTurnStarted()
	rt.advisor.consulted = true
	a.e.advisorWatch(rt, h, "todo_update", plan, []byte(`[]`))
	if rt.takeNudge() != "" {
		t.Error("reminded after it consulted")
	}
}
