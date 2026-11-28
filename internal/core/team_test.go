package core

import (
	"context"
	"encoding/json"
	"strings"
	"testing"

	"switchboard/internal/store"
)

func TestTeamStatus(t *testing.T) {
	e := newTestEngine(t)
	p := &store.Project{Name: "demo"}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	lead := &store.Thread{ProjectID: p.ID, Kind: "orchestrator"}
	if err := e.st.CreateThread(lead); err != nil {
		t.Fatal(err)
	}
	if out, _ := e.teamStatus(lead); !strings.Contains(out, "no helpers") {
		t.Fatalf("no helpers yet: %q", out)
	}
	h := &store.Thread{ProjectID: p.ID, ParentID: lead.ID, Kind: "sub", Role: "tester", Title: "Write the tests", Status: "running"}
	if err := e.st.CreateThread(h); err != nil {
		t.Fatal(err)
	}
	items, _ := json.Marshal([]map[string]string{{"content": "Unit tests", "status": "completed"}, {"content": "Edge cases", "status": "in_progress"}})
	if err := e.st.SetTodos(h.ID, items); err != nil {
		t.Fatal(err)
	}
	e.Emit(p.ID, h.ID, "tool_call", map[string]string{"title": "go test ./..."}, false)
	out, err := e.teamStatus(lead)
	if err != nil {
		t.Fatal(err)
	}
	for _, want := range []string{"tester", "Write the tests", "1 of 2 done", "[x] Unit tests", "[>] Edge cases", "ran: go test ./..."} {
		if !strings.Contains(out, want) {
			t.Errorf("team status lacks %q:\n%s", want, out)
		}
	}

	// A message the helper received isn't one of its steps; its report is, through the
	// report tool (which also archives it: archived helpers stay in the team).
	if err := e.deliver(lead, h, "agent", "Also cover the empty input"); err != nil {
		t.Fatal(err)
	}
	items, _ = json.Marshal([]map[string]string{{"content": "Unit tests", "status": "completed"}, {"content": "Edge cases", "status": "completed"}})
	_ = e.st.SetTodos(h.ID, items) // (report needs them ticked)
	if _, err := e.callTool(context.Background(), nil, h, "report", json.RawMessage(`{"result":"All 12 tests pass on the branch"}`)); err != nil {
		t.Fatal(err)
	}
	out, err = e.teamStatus(lead)
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(out, "reported: All 12 tests pass on the branch") || !strings.Contains(out, "ran: go test ./...") {
		t.Errorf("team status lacks the report:\n%s", out)
	}
	if strings.Contains(out, "empty input") {
		t.Errorf("team status shows a message the helper received:\n%s", out)
	}
}
