package core

import (
	"context"
	"encoding/json"
	"errors"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"switchboard/internal/store"
)

// contextChat is a chat whose agent had a conversation: a session, and a transcript.
func contextChat(t *testing.T, e *Engine, kind, parent string) *store.Thread {
	t.Helper()
	ps, _ := e.st.Projects()
	var p *store.Project
	if len(ps) > 0 {
		p = &ps[0]
	} else {
		pv, _ := e.st.CreateProvider("local", "openai-compatible", "http://127.0.0.1:1/v1", "")
		_ = e.st.SyncModels(pv.ID, []string{"m"}, nil)
		p = &store.Project{Name: "demo", DefaultModel: pv.ID + "/m"}
		if err := e.st.CreateProject(p); err != nil {
			t.Fatal(err)
		}
	}
	th := &store.Thread{ProjectID: p.ID, Kind: kind, ParentID: parent, ModelID: p.DefaultModel, Status: "idle"}
	if err := e.st.CreateThread(th); err != nil {
		t.Fatal(err)
	}
	_ = e.st.SetThreadField(th.ID, "session_id", "ses_old")
	e.Emit(th.ProjectID, th.ID, "user_message", map[string]string{"text": "OLDWORDS from before"}, false)
	e.Emit(th.ProjectID, th.ID, "assistant_text", map[string]string{"text": "OLDREPLY"}, false)
	th, _ = e.st.Thread(th.ID)
	return th
}

func eventTypes(t *testing.T, e *Engine, th *store.Thread) []string {
	t.Helper()
	evs, err := e.st.Events(th.ProjectID, th.ID, 0, 1000)
	if err != nil {
		t.Fatal(err)
	}
	var out []string
	for _, ev := range evs {
		out = append(out, ev.Type)
	}
	return out
}

func countOf(list []string, s string) (n int) {
	for _, x := range list {
		if x == s {
			n++
		}
	}
	return n
}

// A chat whose agent isn't running: /clear is the server's alone. The session to resume
// goes, so does a handoff brief still waiting, the transcript is marked, and what the agent
// is told on a later handoff starts at the mark.
func TestClearContextOfAChatNotRunning(t *testing.T) {
	e := newTestEngine(t)
	th := contextChat(t, e, "chat", "")
	_ = e.st.PutMail(&store.Mail{ThreadID: th.ID, FromThread: "system", Kind: "system", Body: e.handoffBrief(th.ID)})
	if !strings.Contains(e.handoffBrief(th.ID), "OLDWORDS") {
		t.Fatal("the brief before the clear lacks the conversation")
	}
	e.statsMu.Lock()
	e.stats[th.ID] = ChatStats{Model: th.ModelID, Context: 50_000, Limit: 100_000, Compact: 2}
	e.statsMu.Unlock()

	res, err := e.ClearContext(th.ID)
	if err != nil || res.AfterTurn {
		t.Fatalf("clear: %+v %v", res, err)
	}
	if cur, _ := e.st.Thread(th.ID); cur.SessionID != "" {
		t.Errorf("the session to resume is still %q", cur.SessionID)
	}
	if n, _ := e.st.PendingMail(th.ID); n != 0 {
		t.Errorf("%d messages still wait (the handoff brief carries the old conversation)", n)
	}
	if n := countOf(eventTypes(t, e, th), contextCleared); n != 1 {
		t.Errorf("%d context_cleared lines", n)
	}
	if s, _ := e.Stats(th.ID); s.Context != 0 || s.Compact != 2 || !s.cleared {
		t.Errorf("stats after the clear %+v", s)
	}
	if b := e.handoffBrief(th.ID); b != "" {
		t.Errorf("the brief right after the clear: %q", b)
	}
	e.Emit(th.ProjectID, th.ID, "user_message", map[string]string{"text": "NEWWORDS"}, false)
	if b := e.handoffBrief(th.ID); !strings.Contains(b, "NEWWORDS") || strings.Contains(b, "OLDWORDS") || strings.Contains(b, "OLDREPLY") {
		t.Errorf("the brief after the clear: %q", b)
	}
	// nothing to compact: no session and no agent running
	if _, err := e.CompactContext(th.ID); !errors.Is(err, store.ErrConflict) {
		t.Errorf("compact after the clear: %v", err)
	}
	if _, err := e.ClearContext("nope"); !errors.Is(err, store.ErrNotFound) {
		t.Errorf("an unknown chat: %v", err)
	}
}

// A running chat: the runner gets the commands, holds them while a turn runs, and reports
// back. A compaction is a turn of its own the server does nothing else for.
func TestContextActionsGoToTheRunner(t *testing.T) {
	e := newTestEngine(t)
	lead := contextChat(t, e, "orchestrator", "")
	th := contextChat(t, e, "sub", lead.ID) // an agent: a turn that ends without reporting tells its parent
	rt, err := e.runtime(th.ID)
	if err != nil {
		t.Fatal(err)
	}
	next := func(idle bool) (Command, bool) {
		ctx, cancel := context.WithTimeout(context.Background(), 300*time.Millisecond)
		defer cancel()
		q := "/next?idle=0"
		if idle {
			q = "/next?idle=1"
		}
		rec := httptest.NewRecorder()
		rt.ctl.ServeHTTP(rec, httptest.NewRequest("GET", q, nil).WithContext(ctx))
		var c Command
		if rec.Code != 200 || json.NewDecoder(rec.Body).Decode(&c) != nil {
			return c, false
		}
		return c, true
	}
	events := func(evs ...string) {
		rec := httptest.NewRecorder()
		rt.ctl.ServeHTTP(rec, httptest.NewRequest("POST", "/events", strings.NewReader("["+strings.Join(evs, ",")+"]")))
		if rec.Code != 204 {
			t.Fatalf("events: %d %s", rec.Code, rec.Body)
		}
	}

	// idle: compacted now
	res, err := e.CompactContext(th.ID)
	if err != nil || res.AfterTurn {
		t.Fatalf("compact: %+v %v", res, err)
	}
	if _, err := e.CompactContext(th.ID); err != nil { // asked twice: one waits
		t.Fatal(err)
	}
	if c, ok := next(true); !ok || c.Type != "compact" {
		t.Fatalf("the runner got %+v %v", c, ok)
	}
	if c, ok := next(true); ok {
		t.Fatalf("a second command %+v", c)
	}
	// the compaction's turn: working, and back as it was after it
	_ = e.st.PutMail(&store.Mail{ThreadID: th.ID, FromThread: "user", Kind: "user", Body: "later"})
	events(`{"type":"run_started","payload":{"mail_ids":[],"compact":true}}`)
	if cur, _ := e.st.Thread(th.ID); cur.Status != "running" {
		t.Errorf("status while compacting %q", cur.Status)
	}
	if res, _ := e.CompactContext(th.ID); !res.AfterTurn {
		t.Error("a compaction under way isn't the chat at work")
	}
	next(true) // (that second compaction, taken)
	events(`{"type":"assistant_text","payload":{"text":"## Objective"}}`,
		`{"type":"run_finished","payload":{"stop_reason":"end_turn","compact":true}}`)
	if cur, _ := e.st.Thread(th.ID); cur.Status != "idle" {
		t.Errorf("status after compacting %q", cur.Status)
	}
	if n, _ := e.st.PendingMail(lead.ID); n != 0 {
		t.Error("the compaction's end told the parent its agent ended its turn silently")
	}
	if n, _ := e.st.PendingMail(th.ID); n != 1 {
		t.Error("the user's message waiting was taken by the compaction")
	}
	_ = e.st.DropMail(th.ID)

	// at work: the clear waits for the turn's end, and the transcript is marked when the
	// runner says the session was started afresh
	events(`{"type":"run_started","payload":{"mail_ids":[]}}`)
	res, err = e.ClearContext(th.ID)
	if err != nil || !res.AfterTurn {
		t.Fatalf("clear at work: %+v %v", res, err)
	}
	if cur, _ := e.st.Thread(th.ID); cur.SessionID != "" {
		t.Error("the session to resume stayed")
	}
	if c, ok := next(false); !ok || c.Type != "clear" {
		t.Fatalf("the busy runner got %+v %v", c, ok)
	}
	if n := countOf(eventTypes(t, e, th), contextCleared); n != 0 {
		t.Error("marked before the runner cleared it")
	}
	events(`{"type":"run_finished","payload":{"stop_reason":"end_turn"}}`,
		`{"type":"session","payload":{"id":"ses_new"}}`,
		`{"type":"runner","payload":{"state":"cleared"}}`)
	types := eventTypes(t, e, th)
	if countOf(types, contextCleared) != 1 || types[len(types)-1] != contextCleared {
		t.Errorf("events %v", types)
	}
	if cur, _ := e.st.Thread(th.ID); cur.SessionID != "ses_new" {
		t.Errorf("session %q", cur.SessionID)
	}
	// a fresh session: nothing to compact until the agent takes a step
	if _, err := e.CompactContext(th.ID); !errors.Is(err, store.ErrConflict) {
		t.Errorf("compact right after a clear: %v", err)
	}
}

// An older runner ignores commands it doesn't know: they wait for the renewed runner while
// the rest go through.
func TestOldRunnerKeepsTheNewCommands(t *testing.T) {
	rt := &threadRT{id: "t", ch: make(chan struct{})}
	rt.setOldRunner(true)
	rt.push(Command{Type: "compact"})
	rt.push(Command{Type: "cancel"})
	if c, ok := rt.popControl(); !ok || c.Type != "cancel" {
		t.Fatalf("got %+v %v", c, ok)
	}
	if c, ok := rt.popControl(); ok {
		t.Fatalf("the old runner got %+v", c)
	}
	if !rt.hasNewControl() {
		t.Fatal("the compaction is gone")
	}
	rt.setOldRunner(false) // renewed
	if c, ok := rt.popControl(); !ok || c.Type != "compact" {
		t.Fatalf("the new runner got %+v %v", c, ok)
	}
}

// A chat whose agent isn't running is started for /compact, and its runner gets it.
func TestCompactStartsAChatNotRunning(t *testing.T) {
	fake := installFakeDocker(t)
	e := newTestEngine(t)
	th := contextChat(t, e, "orchestrator", "")
	fake.update(func(s *fakeState) { // the base image the lean main chat runs on
		s.Images = append(s.Images, fakeImage{Ref: e.images.BaseTag(), Labels: map[string]string{"switchboard": "1"}})
	})
	if _, err := e.CompactContext(th.ID); err != nil {
		t.Fatal(err)
	}
	deadline := time.Now().Add(10 * time.Second)
	for e.liveRuntime(th.ID) == nil || fake.box(containerName(th.ID)) == nil {
		if time.Now().After(deadline) {
			t.Fatal("the chat wasn't started")
		}
		time.Sleep(20 * time.Millisecond)
	}
	rt := e.liveRuntime(th.ID)
	if c, ok := rt.popControl(); !ok || c.Type != "compact" {
		t.Fatalf("its runner gets %+v %v", c, ok)
	}
}
