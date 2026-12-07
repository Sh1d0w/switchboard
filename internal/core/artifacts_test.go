package core

import (
	"context"
	"encoding/json"
	"errors"
	"os"
	"strings"
	"testing"

	"switchboard/internal/store"
)

func artifactFixture(t *testing.T) (*Engine, *store.Thread, *store.Thread) {
	t.Helper()
	e := newTestEngine(t)
	var chats []*store.Thread
	for _, name := range []string{"one", "two"} {
		p := &store.Project{Name: name}
		if err := e.st.CreateProject(p); err != nil {
			t.Fatal(err)
		}
		th := &store.Thread{ProjectID: p.ID, Kind: "orchestrator", Title: name}
		if err := e.st.CreateThread(th); err != nil {
			t.Fatal(err)
		}
		chats = append(chats, th)
	}
	return e, chats[0], chats[1]
}

// turn starts a turn the way the runner does: with the chat's waiting mail (from, kind).
func turn(t *testing.T, e *Engine, th *store.Thread, from, kind string) {
	t.Helper()
	e.st.EndGrant(th.ID) // the previous turn ended
	if err := e.st.PutMail(&store.Mail{ThreadID: th.ID, FromThread: from, Kind: kind, Body: "hi"}); err != nil {
		t.Fatal(err)
	}
	mails, err := e.st.TakeMail(th.ID, 10, true)
	if err != nil {
		t.Fatal(err)
	}
	var ids []int64
	for _, m := range mails {
		ids = append(ids, m.ID)
	}
	if _, err := e.st.ConfirmMail(th.ID, ids); err != nil {
		t.Fatal(err)
	}
}

func tool(t *testing.T, e *Engine, th *store.Thread, name string, args map[string]any) (string, error) {
	t.Helper()
	raw, _ := json.Marshal(args)
	return e.callTool(context.Background(), nil, th, name, raw)
}

func TestArtifactToolsSearchListAndDelete(t *testing.T) {
	e, mine, _ := artifactFixture(t)
	if _, err := tool(t, e, mine, "artifact_create", map[string]any{"title": "Auth plan", "kind": "plan", "content": "# Steps\nAdd rate limiting."}); err != nil {
		t.Fatal(err)
	}
	if _, err := tool(t, e, mine, "artifact_create", map[string]any{"title": "Old notes", "kind": "markdown", "content": "scratch"}); err != nil {
		t.Fatal(err)
	}
	list, _, _ := e.st.ListArtifacts(mine.ProjectID, store.ArtifactFilter{Sort: "title"})
	plan, notes := list[0], list[1]

	out, err := tool(t, e, mine, "artifact_search", map[string]any{"query": "RATE limiting"})
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(out, plan.ID) || !strings.Contains(out, "[Auth plan](artifact:"+plan.ID+")") || !strings.Contains(out, "Add rate limiting.") || strings.Contains(out, notes.ID) {
		t.Errorf("search:\n%s", out)
	}
	if _, err := tool(t, e, mine, "artifact_search", map[string]any{}); err == nil {
		t.Error("search without a query")
	}
	out, _ = tool(t, e, mine, "artifact_list", map[string]any{"kind": "markdown"})
	if !strings.Contains(out, notes.ID) || strings.Contains(out, plan.ID) {
		t.Errorf("list by kind:\n%s", out)
	}
	out, _ = tool(t, e, mine, "artifact_list", map[string]any{"limit": 1})
	if !strings.Contains(out, "of 2; pass offset=1") {
		t.Errorf("paging hint missing:\n%s", out)
	}

	turn(t, e, mine, "user", "user") // the user asked for it
	if _, err := tool(t, e, mine, "artifact_delete", map[string]any{"ids": []string{notes.ID}}); err == nil {
		t.Error("delete without a reason")
	}
	tooMany := make([]string, 101)
	for i := range tooMany {
		tooMany[i] = notes.ID
	}
	if _, err := tool(t, e, mine, "artifact_delete", map[string]any{"ids": tooMany, "reason": "x"}); err == nil {
		t.Error("an agent deleted more than 100 at once")
	}
	out, err = tool(t, e, mine, "artifact_delete", map[string]any{"ids": []string{notes.ID}, "reason": "user asked to clean up notes"})
	if err != nil || !strings.Contains(out, "Deleted 1") {
		t.Fatalf("delete: %v %s", err, out)
	}
	// gone from everything, for good
	if _, err := e.st.Artifact(notes.ID, 0); !errors.Is(err, store.ErrNotFound) {
		t.Error("artifact still stored")
	}
	if out, _ := tool(t, e, mine, "artifact_list", nil); strings.Contains(out, notes.ID) {
		t.Errorf("deleted artifact listed:\n%s", out)
	}
	if out, _ := tool(t, e, mine, "artifact_search", map[string]any{"query": "scratch"}); strings.Contains(out, notes.ID) {
		t.Errorf("deleted artifact found:\n%s", out)
	}
	// the user sees it in the chat that did it
	evs, _ := e.st.Events(mine.ProjectID, mine.ID, 0, 0)
	var got map[string]any
	for _, ev := range evs {
		if ev.Type == "artifacts_deleted" {
			_ = json.Unmarshal(ev.Payload, &got)
		}
	}
	if got == nil || got["reason"] != "user asked to clean up notes" || got["by"] != mine.ID || got["count"] != float64(1) ||
		len(got["ids"].([]any)) != 1 || got["ids"].([]any)[0] != notes.ID || got["titles"].([]any)[0] != "Old notes" {
		t.Errorf("event: %v", got)
	}
}

// An agent can never read, change, find or delete another project's artifacts.
func TestArtifactToolsStayInTheirProject(t *testing.T) {
	e, mine, theirs := artifactFixture(t)
	if _, err := tool(t, e, theirs, "artifact_create", map[string]any{"title": "Secret plan", "kind": "plan", "content": "theirs"}); err != nil {
		t.Fatal(err)
	}
	if _, err := tool(t, e, mine, "artifact_create", map[string]any{"title": "My plan", "kind": "plan", "content": "mine"}); err != nil {
		t.Fatal(err)
	}
	turn(t, e, mine, "user", "user") // even when the user asked
	other, _, _ := e.st.ListArtifacts(theirs.ProjectID, store.ArtifactFilter{})
	own, _, _ := e.st.ListArtifacts(mine.ProjectID, store.ArtifactFilter{})
	id, ownID := other[0].ID, own[0].ID

	for _, call := range []struct {
		name string
		args map[string]any
	}{
		{"artifact_delete", map[string]any{"ids": []string{id}, "reason": "x"}},
		{"artifact_delete", map[string]any{"ids": []string{ownID, id}, "reason": "mixed batch"}},
		{"artifact_delete", map[string]any{"ids": id + "," + ownID, "reason": "as one string"}},
		{"artifact_read", map[string]any{"id": id}},
		{"artifact_update", map[string]any{"id": id, "base_version": 1, "content": "pwned"}},
	} {
		if _, err := tool(t, e, mine, call.name, call.args); err == nil {
			t.Errorf("%s %v: allowed across projects", call.name, call.args)
		}
	}
	for _, q := range []string{"secret", "theirs"} {
		if out, _ := tool(t, e, mine, "artifact_search", map[string]any{"query": q}); strings.Contains(out, id) {
			t.Errorf("search found another project's artifact:\n%s", out)
		}
	}
	if out, _ := tool(t, e, mine, "artifact_list", nil); strings.Contains(out, id) {
		t.Errorf("list shows another project's artifact:\n%s", out)
	}
	for _, x := range []string{id, ownID} {
		if a, err := e.st.Artifact(x, 0); err != nil || a.Version != 1 {
			t.Errorf("%s changed: %v %+v", x, err, a)
		}
	}
}

func TestDeletingAnArtifactRemovesBlobsOnlyItUsed(t *testing.T) {
	e, mine, _ := artifactFixture(t)
	only, err := e.PutBlob(mine.ProjectID, "only.png", []byte("only this artifact"))
	if err != nil {
		t.Fatal(err)
	}
	shared, _ := e.PutBlob(mine.ProjectID, "shared.png", []byte("also in the chat"))
	e.Emit(mine.ProjectID, mine.ID, "media", map[string]any{"sha": shared.SHA}, false)
	ar := &store.Artifact{ProjectID: mine.ProjectID, ThreadID: mine.ID, Kind: "markdown", Title: "pics",
		Content: "![a](blob:" + only.SHA + ") ![b](blob:" + shared.SHA + ")", Author: mine.ID}
	if err := e.st.CreateArtifact(ar); err != nil {
		t.Fatal(err)
	}
	if _, err := e.DeleteArtifacts(mine.ProjectID, "", "user", []string{ar.ID}, ""); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(e.BlobPath(only.SHA)); !os.IsNotExist(err) {
		t.Error("the blob only the artifact used is still on disk")
	}
	if _, err := os.Stat(e.BlobPath(shared.SHA)); err != nil {
		t.Error("a blob the chat still shows was removed")
	}
}

// artifact_delete is for the user's own chats, in a turn in which the user wrote: never for a
// helper, nor a turn another agent, a helper's report, a schedule or an approval started.
func TestArtifactDeleteNeedsTheUsersRequest(t *testing.T) {
	e, mine, _ := artifactFixture(t)
	mk := func() string {
		ar := &store.Artifact{ProjectID: mine.ProjectID, ThreadID: mine.ID, Kind: "plan", Title: "p", Content: "x", Author: mine.ID}
		if err := e.st.CreateArtifact(ar); err != nil {
			t.Fatal(err)
		}
		return ar.ID
	}
	del := func(th *store.Thread) error {
		_, err := tool(t, e, th, "artifact_delete", map[string]any{"ids": []string{mk()}, "reason": "cleanup"})
		return err
	}
	if err := del(mine); !errors.Is(err, errNotAskedToDelete) {
		t.Errorf("no turn: %v", err)
	}
	for _, c := range []struct{ from, kind string }{
		{"t_other", "agent"}, {"t_helper", "report"}, {"system", "system"}, {"user", "system"}, // an agent, a report, the system, an approval's notice
	} {
		turn(t, e, mine, c.from, c.kind)
		if err := del(mine); !errors.Is(err, errNotAskedToDelete) {
			t.Errorf("turn from %s/%s: %v", c.from, c.kind, err)
		}
	}
	for _, kind := range []string{"user", "answer"} { // the user's message, or their answer to a question
		turn(t, e, mine, "user", kind)
		if err := del(mine); err != nil {
			t.Errorf("user's %s: %v", kind, err)
		}
	}
	e.st.EndGrant(mine.ID) // the turn ended
	if err := del(mine); !errors.Is(err, errNotAskedToDelete) {
		t.Errorf("after the turn: %v", err)
	}
	// an agent's turn the user then writes into
	turn(t, e, mine, "t_other", "agent")
	if err := e.st.PutMail(&store.Mail{ThreadID: mine.ID, FromThread: "user", Kind: "user", Body: "and delete the old plan"}); err != nil {
		t.Fatal(err)
	}
	if _, err := e.st.InterjectMail(mine.ID, 10); err != nil {
		t.Fatal(err)
	}
	if err := del(mine); err != nil {
		t.Errorf("the user wrote during the turn: %v", err)
	}

	// helpers never have it
	helper := &store.Thread{ProjectID: mine.ProjectID, ParentID: mine.ID, Kind: "sub", Role: "cleaner"}
	if err := e.st.CreateThread(helper); err != nil {
		t.Fatal(err)
	}
	for _, d := range e.toolsFor(helper) {
		if d.Name == "artifact_delete" {
			t.Error("a helper is offered artifact_delete")
		}
	}
	turn(t, e, helper, "user", "user")
	if err := del(helper); err == nil {
		t.Error("a helper deleted an artifact")
	}
	found := false
	for _, d := range e.toolsFor(mine) {
		found = found || d.Name == "artifact_delete"
	}
	if !found {
		t.Error("the main chat lacks artifact_delete")
	}
}

// A stale base_version is a conflict before the plan is checked: it doesn't use up the plan's
// one refusal, and the agent reads the conflict, not a format complaint.
func TestArtifactUpdateConflictBeforeShaping(t *testing.T) {
	e, mine, _ := artifactFixture(t)
	out, err := tool(t, e, mine, "artifact_create", map[string]any{"title": "Plan", "kind": "plan", "content": "# Steps\nOne."})
	if err != nil {
		t.Fatal(err)
	}
	id := strings.Fields(strings.TrimPrefix(out, "Created artifact "))[0]
	wall := "# Plan\n\n## Background\n\n" + strings.Repeat(strings.Repeat("A long sentence about the plan. ", 25)+"\n\n", 3)
	if _, err := tool(t, e, mine, "artifact_update", map[string]any{"id": id, "base_version": 7, "content": wall}); err == nil || !strings.Contains(err.Error(), "not 7") {
		t.Fatalf("stale: %v", err)
	}
	if _, err := tool(t, e, mine, "artifact_update", map[string]any{"id": id, "base_version": 1, "content": wall}); err == nil || !strings.Contains(err.Error(), "plan not saved") {
		t.Fatalf("the refusal was used up by the conflict: %v", err)
	}
}
