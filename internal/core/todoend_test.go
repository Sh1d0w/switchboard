package core

import (
	"strings"
	"testing"
	"time"

	"switchboard/internal/store"
)

// A plain chat that ends its turn with its list open is asked once to update it; not again
// until the user writes; never when it's waiting for the user, when the turn didn't end
// normally, when nothing is open, or for a coordinator or an agent.
func TestTodosLeftOpenAtTurnEnd(t *testing.T) {
	defer func(d time.Duration) { todoEndSettle = d }(todoEndSettle)
	todoEndSettle = 400 * time.Millisecond // (the raced mail below lands well inside it)
	e := newTestEngine(t)
	c := chatOn(t, e, KindCompatible, "http://127.0.0.1:1/v1", "")
	c.Kind = "chat"
	mails := func(th *store.Thread) []store.Mail {
		ms, _ := e.st.TakeMail(th.ID, 50, false)
		return ms
	}
	say := func(th *store.Thread, text string) {
		e.Emit(th.ProjectID, th.ID, "assistant_text", map[string]string{"text": text}, false)
	}
	c.Status = "idle"
	turn := func(th *store.Thread) { e.Emit(th.ProjectID, th.ID, "run_started", map[string]any{}, false) }
	_ = e.st.SetTodos(c.ID, []byte(`[{"content":"Read the files","status":"completed"},{"content":"Write and run test scripts","status":"in_progress"},{"content":"Write risk summary","status":"pending"}]`))
	e.Emit(c.ProjectID, c.ID, "user_message", map[string]string{"text": "review json"}, false)
	turn(c)
	say(c, "Done. Summary written.")

	e.todosLeftOpen(c, "end_turn")
	ms := mails(c)
	if len(ms) != 1 || ms[0].Kind != "system" || ms[0].FromThread != "system" || !strings.Contains(ms[0].Body, `"Write and run test scripts" (in progress); "Write risk summary"`) ||
		!strings.Contains(ms[0].Body, "Don't redo any work") {
		t.Fatalf("mail: %+v", ms)
	}
	turn(c)
	e.todosLeftOpen(c, "end_turn") // (its short turn ended and left it open: not again)
	if ms := mails(c); len(ms) != 0 {
		t.Fatalf("asked twice: %+v", ms)
	}
	// the user wrote as the turn ended: their message's turn comes first, even when its mail
	// is queued a moment after the event (SendMessage emits, then puts the mail)
	e.Emit(c.ProjectID, c.ID, "user_message", map[string]string{"text": "and the encoder?"}, false)
	go func() {
		time.Sleep(5 * time.Millisecond)
		_ = e.st.PutMail(&store.Mail{ThreadID: c.ID, FromThread: "user", Kind: "user", Body: "and the encoder?"})
	}()
	e.todosLeftOpen(c, "end_turn")
	if ms := mails(c); len(ms) != 1 || ms[0].Kind != "user" {
		t.Fatalf("raced the user's message: %+v", ms)
	}
	turn(c)
	say(c, "Encoder checked.")
	e.todosLeftOpen(c, "end_turn")
	if ms := mails(c); len(ms) != 1 {
		t.Fatalf("after the user wrote again: %+v", ms)
	}
	// stopped, archived, an automation's chat: nothing
	e.Emit(c.ProjectID, c.ID, "user_message", map[string]string{"text": "more"}, false)
	turn(c)
	for _, mod := range []func(x *store.Thread){
		func(x *store.Thread) { x.Status = "stopped" }, func(x *store.Thread) { x.Archived = true }, func(x *store.Thread) { x.Automation = "au_1" },
	} {
		x := *c
		mod(&x)
		e.todosLeftOpen(&x, "end_turn")
	}
	if ms := mails(c); len(ms) != 0 {
		t.Fatalf("stopped, archived or automation: %+v", ms)
	}
	// a question in an earlier turn doesn't hold a later one back
	say(c, "Which file next?")
	e.Emit(c.ProjectID, c.ID, "user_message", map[string]string{"text": "tool.py"}, false)
	turn(c)
	e.todosLeftOpen(c, "end_turn") // (a tool-only turn: no words this turn)
	if ms := mails(c); len(ms) != 1 {
		t.Fatalf("an earlier turn's question: %+v", ms)
	}

	// waiting for the user, a turn that didn't end normally: nothing
	e.Emit(c.ProjectID, c.ID, "user_message", map[string]string{"text": "go on"}, false)
	turn(c)
	say(c, "Should I also check the C accelerator?")
	e.todosLeftOpen(c, "end_turn")
	say(c, "Stopped.")
	e.todosLeftOpen(c, "cancelled")
	if ms := mails(c); len(ms) != 0 {
		t.Fatalf("waiting or stopped: %+v", ms)
	}
	// nothing open
	_ = e.st.SetTodos(c.ID, []byte(`[{"content":"Read","status":"completed"},{"content":"Old idea","status":"cancelled"}]`))
	e.todosLeftOpen(c, "end_turn")
	if ms := mails(c); len(ms) != 0 {
		t.Fatalf("nothing open: %+v", ms)
	}
	// coordinators and agents aren't asked here (their lists follow agents; reports are gated)
	for _, kind := range []string{"orchestrator", "sub"} {
		th := &store.Thread{ProjectID: c.ProjectID, Kind: kind, ParentID: map[bool]string{true: c.ID}[kind == "sub"]}
		if err := e.st.CreateThread(th); err != nil {
			t.Fatal(err)
		}
		_ = e.st.SetTodos(th.ID, []byte(`[{"content":"Fix it","status":"in_progress"}]`))
		th.Status = "idle"
		turn(th)
		say(th, "Done.")
		e.todosLeftOpen(th, "end_turn")
		if ms := mails(th); len(ms) != 0 {
			t.Fatalf("%s: %+v", kind, ms)
		}
	}
}

// A message the user sent during the turn, which the agent was handed then (/interject),
// doesn't hold the check back: no turn of its own follows it.
func TestTodosLeftOpenAfterInterjectedMessage(t *testing.T) {
	defer func(d time.Duration) { todoEndSettle = d }(todoEndSettle)
	todoEndSettle = 20 * time.Millisecond
	e := newTestEngine(t)
	c := chatOn(t, e, KindCompatible, "http://127.0.0.1:1/v1", "")
	c.Kind, c.Status = "chat", "idle"
	_ = e.st.SetTodos(c.ID, []byte(`[{"content":"Write risk summary","status":"pending"}]`))
	e.Emit(c.ProjectID, c.ID, "user_message", map[string]string{"text": "review json"}, false)
	e.Emit(c.ProjectID, c.ID, "run_started", map[string]any{}, false)
	e.Emit(c.ProjectID, c.ID, "user_message", map[string]string{"text": "the encoder too"}, false)
	_ = e.st.PutMail(&store.Mail{ThreadID: c.ID, FromThread: "user", Kind: "user", Body: "the encoder too"})
	if ms, err := e.st.InterjectMail(c.ID, 20); err != nil || len(ms) != 1 {
		t.Fatalf("interject: %v %+v", err, ms)
	}
	e.Emit(c.ProjectID, c.ID, "assistant_text", map[string]string{"text": "Done."}, false)
	e.todosLeftOpen(c, "end_turn")
	ms, _ := e.st.TakeMail(c.ID, 50, false)
	if len(ms) != 1 || ms[0].Kind != "system" || !strings.Contains(ms[0].Body, "Write risk summary") {
		t.Fatalf("not asked after an interjected message: %+v", ms)
	}
}
