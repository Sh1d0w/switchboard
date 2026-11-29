package core

import (
	"testing"

	"switchboard/internal/store"
)

// What the user says in a helper's chat goes to the chat that runs that helper's work: its
// top-level ancestor (the user's own chat, or the project's main chat), never to the main
// chat for a helper of another chat.
func TestRelayGoesToTheHelpersOwnChat(t *testing.T) {
	e := newTestEngine(t)
	p := &store.Project{Name: "p"}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	mk := func(parent, kind string) *store.Thread {
		th := &store.Thread{ProjectID: p.ID, ParentID: parent, Kind: kind}
		if err := e.st.CreateThread(th); err != nil {
			t.Fatal(err)
		}
		return th
	}
	main := mk("", "orchestrator")
	mine := mk("", "chat")
	ofMine := mk(mine.ID, "sub")
	ofThat := mk(ofMine.ID, "sub")
	ofMain := mk(main.ID, "sub")
	pending := func(th *store.Thread) int { n, _ := e.st.PendingMail(th.ID); return n }
	e.relayMail(ofMine, "relay", "use the blue one")
	if pending(mine) != 1 || pending(main) != 0 {
		t.Errorf("a helper of the user's chat: mail in that chat %d, in the main chat %d", pending(mine), pending(main))
	}
	e.relayMail(ofThat, "relay", "and the small one")
	if pending(mine) != 2 || pending(main) != 0 || pending(ofMine) != 0 {
		t.Errorf("a helper's helper: %d %d %d", pending(mine), pending(main), pending(ofMine))
	}
	e.relayMail(ofMain, "relay", "ship it")
	if pending(main) != 1 {
		t.Errorf("a helper of the main chat: %d", pending(main))
	}
	// a helper whose chain is broken goes nowhere
	lost := mk("t_gone", "sub")
	e.relayMail(lost, "relay", "x")
	if pending(main) != 1 || pending(mine) != 2 {
		t.Error("a helper without a parent relayed")
	}
	orphan := mk("", "sub") // (nor does one under a helper without a parent)
	e.relayMail(mk(orphan.ID, "sub"), "relay", "x")
	if pending(orphan) != 0 {
		t.Error("relayed to a helper without a parent")
	}
	// ...and, like one with no parent at all, never starts helpers (whatever the depth limit)
	e.cfg.MaxDepth = 5
	for _, h := range []*store.Thread{lost, orphan} {
		for _, d := range e.toolsFor(h) {
			if d.Name == "spawn_agent" {
				t.Errorf("a helper without its parent (%q) may start helpers", h.ParentID)
			}
		}
		if _, err := e.spawn(h, "x", "y", "", store.Grant{}); err == nil {
			t.Errorf("a helper without its parent (%q) started one", h.ParentID)
		}
	}
}
