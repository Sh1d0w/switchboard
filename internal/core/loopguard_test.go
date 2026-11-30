package core

import (
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"switchboard/internal/store"
)

func loopCall(title, output string) json.RawMessage {
	b, _ := json.Marshal(map[string]string{"title": title, "status": "completed", "input": `{"command":"` + title + `"}`, "output": output})
	return b
}

// the two greps a helper once ran in turn for seven hours
var loopA, loopB = loopCall(`grep -rn "qmlContext" tests/switchboard_tests.cpp`, "621: QQmlExpression e(qmlContext(dv)…"), loopCall(`grep -rn "qmlContext" . | wc -l`, "3")

func cancels(rt *threadRT) int {
	rt.mu.Lock()
	defer rt.mu.Unlock()
	n := 0
	for _, c := range rt.control {
		if c.Type == "cancel" {
			n++
		}
	}
	return n
}

func loopErrors(t *testing.T, e *Engine, th *store.Thread) []string {
	t.Helper()
	evs, err := e.st.RecentEvents(th.ID, []string{"error"}, 20)
	if err != nil {
		t.Fatal(err)
	}
	var out []string
	for _, ev := range evs {
		var p struct{ Message string }
		_ = json.Unmarshal(ev.Payload, &p)
		out = append(out, p.Message)
	}
	return out
}

// An A, B, A, B loop: warned once when the window fills, then stopped after the grace, with
// a note to the agent that started it; no "ended silently" on top.
func TestLoopGuardWarnsThenStops(t *testing.T) {
	a := newAdvisorSetup(t) // (no advisor set: the plain warning)
	h, _ := a.e.st.Thread(a.helper.ID)
	rt := &threadRT{id: h.ID, ch: make(chan struct{})}
	a.e.loopWatch(rt, h, "run_started", nil)
	for i := 0; i < loopWindow-1; i++ {
		a.e.loopWatch(rt, h, "tool_call", []json.RawMessage{loopA, loopB}[i%2])
	}
	if n := rt.takeNudge(); n != "" {
		t.Fatalf("warned before the window filled: %q", n)
	}
	a.e.loopWatch(rt, h, "tool_call", loopB)
	n := rt.takeNudge()
	if !strings.Contains(n, "going round in a loop") || !strings.Contains(n, "qmlContext") || !strings.Contains(n, "switchboard_send_message") {
		t.Fatalf("warning: %q", n)
	}
	for i := 0; i < loopWindow-1; i++ {
		a.e.loopWatch(rt, h, "tool_call", []json.RawMessage{loopA, loopB}[i%2])
	}
	if rt.takeNudge() != "" || cancels(rt) != 0 {
		t.Fatal("warned twice, or stopped before the grace was over")
	}
	a.e.loopWatch(rt, h, "tool_call", loopA)
	if cancels(rt) != 1 {
		t.Fatalf("not stopped after the grace: %d cancels", cancels(rt))
	}
	for i := 0; i < loopWindow-1; i++ { // (calls already on their way)
		a.e.loopWatch(rt, h, "tool_call", loopA)
	}
	if cancels(rt) != 1 {
		t.Error("cancelled again too soon")
	}
	a.e.loopWatch(rt, h, "tool_call", loopA) // a whole window more: the cancel went missing
	if cancels(rt) != 2 {
		t.Error("the cancel isn't sent again while calls keep coming")
	}
	if errs := loopErrors(t, a.e, h); len(errs) != 1 {
		t.Errorf("said more than once: %q", errs)
	}
	if n, _ := a.e.st.PendingMail(a.lead.ID); n != 1 {
		t.Errorf("the coordinator wasn't told: %d mails", n)
	}
	if errs := loopErrors(t, a.e, h); len(errs) != 1 || !strings.Contains(errs[0], "Switchboard stopped this turn") || !strings.Contains(errs[0], "even after it was told") {
		t.Errorf("the chat doesn't say why: %q", errs)
	}
	a.e.endedSilently(rt, h)
	if n, _ := a.e.st.PendingMail(a.lead.ID); n != 1 {
		t.Error("an 'ended silently' note came on top of the stop note")
	}
	// a new turn starts afresh
	a.e.loopWatch(rt, h, "run_started", nil)
	for i := 0; i < loopWindow; i++ {
		a.e.loopWatch(rt, h, "tool_call", []json.RawMessage{loopA, loopB}[i%2])
	}
	if !strings.Contains(rt.takeNudge(), "going round in a loop") {
		t.Error("a new turn didn't start afresh")
	}
}

// Not a loop: varied work, the same command with new answers, and waiting on purpose (with
// the check after it), even for longer than the step limit.
func TestLoopGuardLeavesWorkAlone(t *testing.T) {
	a := newAdvisorSetup(t)
	h, _ := a.e.st.Thread(a.own.ID)
	rt := &threadRT{id: h.ID, ch: make(chan struct{})}
	a.e.loopWatch(rt, h, "run_started", nil)
	for i := 0; i < maxStepsPerTurn; i++ {
		a.e.loopWatch(rt, h, "tool_call", loopCall("switchboard_wait_for_messages", "no messages"))
	}
	for i := 0; i < 200; i++ {
		switch i % 4 {
		case 0:
			a.e.loopWatch(rt, h, "tool_call", loopCall("go test ./...", fmt.Sprintf("FAIL %d", i))) // a new answer each time
		case 1:
			a.e.loopWatch(rt, h, "tool_call", loopCall("sleep 30 && gh pr checks 16", "pending"))
			a.e.loopWatch(rt, h, "tool_call", loopCall("sleep 60", ""))
			a.e.loopWatch(rt, h, "tool_call", loopCall("gh pr checks 16", "pending")) // (the check it waited for)
		case 2:
			a.e.loopWatch(rt, h, "tool_call", loopCall("switchboard_wait_for_messages", "no messages"))
		case 3:
			a.e.loopWatch(rt, h, "tool_call", loopCall(fmt.Sprintf("edit file%d.go", i), "ok"))
		}
	}
	if n := rt.takeNudge(); n != "" || cancels(rt) != 0 {
		t.Errorf("work taken for a loop: %q, %d cancels", n, cancels(rt))
	}
	if errs := loopErrors(t, a.e, h); len(errs) != 0 {
		t.Errorf("errors: %q", errs)
	}
}

// With an advisor, the plane asks it about the loop itself and hands its advice over with
// the warning; the grace counts from the advice.
func TestLoopGuardConsultsTheAdvisor(t *testing.T) {
	a := newAdvisorSetup(t)
	_ = a.e.SetAdvisorModel(a.advisor)
	a.answer = "Change course: the backend change isn't in your tree; ask your coordinator."
	h, _ := a.e.st.Thread(a.helper.ID)
	rt := &threadRT{id: h.ID, ch: make(chan struct{})}
	a.e.loopWatch(rt, h, "run_started", nil)
	for i := 0; i < loopWindow; i++ {
		a.e.loopWatch(rt, h, "tool_call", []json.RawMessage{loopA, loopB}[i%2])
	}
	var n string
	for deadline := time.Now().Add(5 * time.Second); n == "" && time.Now().Before(deadline); time.Sleep(10 * time.Millisecond) {
		n = rt.takeNudge()
	}
	if !strings.Contains(n, "going round in a loop") || !strings.Contains(n, "the backend change isn't in your tree") {
		t.Fatalf("no advice with the warning: %q", n)
	}
	a.mu.Lock()
	sent, _ := json.Marshal(a.sent)
	a.mu.Unlock()
	if !strings.Contains(string(sent), "caught in a loop") || !strings.Contains(string(sent), "qmlContext") {
		t.Errorf("the advisor wasn't told about the loop: %s", clip(string(sent), 600))
	}
	if evs, _ := a.e.st.RecentEvents(h.ID, []string{"advice"}, 5); len(evs) != 1 {
		t.Errorf("no advice card in the chat: %d", len(evs))
	}
	for i := 0; i < loopWindow; i++ {
		a.e.loopWatch(rt, h, "tool_call", []json.RawMessage{loopA, loopB}[i%2])
	}
	if cancels(rt) != 1 {
		t.Errorf("not stopped when it kept looping after the advice: %d", cancels(rt))
	}
}

// A turn stops at the step limit, loop or not.
func TestLoopGuardStepLimit(t *testing.T) {
	a := newAdvisorSetup(t)
	h, _ := a.e.st.Thread(a.helper.ID)
	rt := &threadRT{id: h.ID, ch: make(chan struct{})}
	a.e.loopWatch(rt, h, "run_started", nil)
	for i := 0; i < maxStepsPerTurn-1; i++ {
		a.e.loopWatch(rt, h, "tool_call", loopCall(fmt.Sprintf("cat f%d", i), "x"))
	}
	if cancels(rt) != 0 {
		t.Fatal("stopped before the limit")
	}
	a.e.loopWatch(rt, h, "tool_call", loopCall("cat last", "x"))
	if cancels(rt) != 1 {
		t.Fatal("not stopped at the limit")
	}
	if errs := loopErrors(t, a.e, h); len(errs) != 1 || !strings.Contains(errs[0], "Switchboard's limit") {
		t.Errorf("why: %q", errs)
	}
}

// Through the runner's control API, as a real turn: the warning comes with a tool result
// (/interject), the stop as the runner's next command (/next), and when the cancelled turn
// ends the coordinator has exactly one note.
func TestLoopGuardThroughTheRunnerAPI(t *testing.T) {
	a := newAdvisorSetup(t)
	h, _ := a.e.st.Thread(a.helper.ID)
	rt := &threadRT{id: h.ID, ch: make(chan struct{}), machine: store.LocalMachine, started: time.Now()}
	rt.ctl = a.e.ctlHandler(rt)
	a.e.mu.Lock()
	a.e.rts[h.ID] = rt
	a.e.mu.Unlock()
	post := func(evs ...string) {
		t.Helper()
		if code := ctlCall(t, rt, "POST", "/events", "["+strings.Join(evs, ",")+"]"); code != http.StatusNoContent {
			t.Fatalf("events: %d", code)
		}
	}
	ev := func(typ string, payload json.RawMessage) string {
		b, _ := json.Marshal(map[string]any{"type": typ, "payload": payload})
		return string(b)
	}
	interject := func() string {
		rec := httptest.NewRecorder()
		rt.ctl.ServeHTTP(rec, httptest.NewRequest("POST", "/interject", nil))
		var r struct{ Text string }
		_ = json.Unmarshal(rec.Body.Bytes(), &r)
		return r.Text
	}
	post(ev("run_started", json.RawMessage(`{"mail_ids":[]}`)))
	for i := 0; i < loopWindow; i++ {
		post(ev("tool_call", []json.RawMessage{loopA, loopB}[i%2]))
		if i < loopWindow-1 && interject() != "" {
			t.Fatalf("warned early, at call %d", i+1)
		}
	}
	if n := interject(); !strings.Contains(n, "going round in a loop") {
		t.Fatalf("no warning with the tool result: %q", n)
	}
	for i := 0; i < loopWindow; i++ {
		post(ev("tool_call", []json.RawMessage{loopA, loopB}[i%2]))
	}
	rec := httptest.NewRecorder()
	rt.ctl.ServeHTTP(rec, httptest.NewRequest("GET", "/next?idle=0", nil))
	if !strings.Contains(rec.Body.String(), `"cancel"`) {
		t.Fatalf("the runner wasn't told to cancel: %d %s", rec.Code, rec.Body.String())
	}
	post(ev("run_finished", json.RawMessage(`{"stop_reason":"cancelled"}`)))
	if n, _ := a.e.st.PendingMail(a.lead.ID); n != 1 {
		t.Errorf("the coordinator has %d notes, want 1", n)
	}
	if cur, _ := a.e.st.Thread(h.ID); cur.Status != "idle" {
		t.Errorf("status after the stopped turn: %s", cur.Status)
	}
}

// An agent that takes the warning (it writes to its coordinator, then waits for the answer)
// isn't stopped; one that moves on and later loops again gets a fresh warning, not a stop.
func TestLoopGuardTakenWarning(t *testing.T) {
	a := newAdvisorSetup(t)
	h, _ := a.e.st.Thread(a.helper.ID)
	rt := &threadRT{id: h.ID, ch: make(chan struct{})}
	loopFor := func(n int) {
		for i := 0; i < n; i++ {
			a.e.loopWatch(rt, h, "tool_call", []json.RawMessage{loopA, loopB}[i%2])
		}
	}
	a.e.loopWatch(rt, h, "run_started", nil)
	loopFor(loopWindow)
	if !strings.Contains(rt.takeNudge(), "going round in a loop") {
		t.Fatal("no warning")
	}
	a.e.loopWatch(rt, h, "tool_call", loopCall("switchboard_send_message", "sent"))
	for i := 0; i < 3*loopWindow; i++ {
		a.e.loopWatch(rt, h, "tool_call", loopCall("switchboard_wait_for_messages", "no messages"))
	}
	if cancels(rt) != 0 {
		t.Fatal("stopped while it waited, as it was told to")
	}
	for i := 0; i < loopWindow; i++ { // other work: it moved on
		a.e.loopWatch(rt, h, "tool_call", loopCall(fmt.Sprintf("edit f%d.go", i), "ok"))
	}
	loopFor(loopWindow)
	if cancels(rt) != 0 || !strings.Contains(rt.takeNudge(), "going round in a loop") {
		t.Errorf("a new loop after moving on: %d cancels, no fresh warning", cancels(rt))
	}
}

// A memory tidy isn't watched.
func TestLoopGuardSkipsTidy(t *testing.T) {
	e := newTestEngine(t)
	th := chatOn(t, e, KindOpenAI, "https://api.openai.com/v1", "k")
	rt := &threadRT{id: th.ID, ch: make(chan struct{})}
	e.loopWatch(rt, th, "run_started", nil)
	rt.loop.off = true // (as isTidy would say)
	for i := 0; i < maxStepsPerTurn+loopWindow; i++ {
		e.loopWatch(rt, th, "tool_call", loopA)
	}
	if rt.takeNudge() != "" || cancels(rt) != 0 {
		t.Error("an unwatched turn was warned or stopped")
	}
}
