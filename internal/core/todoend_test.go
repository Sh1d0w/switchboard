package core

import (
	"strings"
	"testing"

	"switchboard/internal/store"
)

// A plain chat that ends its turn with its list open is asked once to update it; not again
// until the user writes; never when it's waiting for the user, when the turn didn't end
// normally, when nothing is open, or for a coordinator or an agent.
func TestTodosLeftOpenAtTurnEnd(t *testing.T) {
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
	_ = e.st.SetTodos(c.ID, []byte(`[{"content":"Read the files","status":"completed"},{"content":"Write and run test scripts","status":"in_progress"},{"content":"Write risk summary","status":"pending"}]`))
	e.Emit(c.ProjectID, c.ID, "user_message", map[string]string{"text": "review json"}, false)
	say(c, "Done. Summary written.")

	e.todosLeftOpen(c, "end_turn")
	ms := mails(c)
	if len(ms) != 1 || ms[0].Kind != "system" || !strings.Contains(ms[0].Body, `"Write and run test scripts" (in progress); "Write risk summary"`) ||
		!strings.Contains(ms[0].Body, "Don't redo any work") {
		t.Fatalf("mail: %+v", ms)
	}
	e.todosLeftOpen(c, "end_turn") // (its short turn ended and left it open: not again)
	if ms := mails(c); len(ms) != 0 {
		t.Fatalf("asked twice: %+v", ms)
	}
	e.Emit(c.ProjectID, c.ID, "user_message", map[string]string{"text": "and the encoder?"}, false)
	e.todosLeftOpen(c, "end_turn")
	if ms := mails(c); len(ms) != 1 {
		t.Fatalf("after the user wrote again: %+v", ms)
	}

	// waiting for the user, a turn that didn't end normally: nothing
	e.Emit(c.ProjectID, c.ID, "user_message", map[string]string{"text": "go on"}, false)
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
		say(th, "Done.")
		e.todosLeftOpen(th, "end_turn")
		if ms := mails(th); len(ms) != 0 {
			t.Fatalf("%s: %+v", kind, ms)
		}
	}
}
