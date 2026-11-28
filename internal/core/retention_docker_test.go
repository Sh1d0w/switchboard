package core

import (
	"database/sql"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"switchboard/internal/store"
)

// Retention leaves a chat whose committed work isn't in the project's base, its parent's
// branch or upstream yet: deleting it would lose that work. Once accepted, it goes.
func TestRetentionKeepsUnacceptedWork(t *testing.T) {
	e, p, parent, _ := newRepoProject(t) // the parent's branch (sb/t1) has a commit beyond main
	db, err := sql.Open("sqlite", "file:"+filepath.Join(e.cfg.DataDir, "db"))
	if err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	mirror := e.mirrorPath(p.ID, "app")
	work := filepath.Join(t.TempDir(), "w")
	mustGit(t, "", "clone", "-q", mirror, work)
	mustGit(t, work, "push", "-q", "origin", "origin/main:refs/heads/sb/main") // the base
	mustGit(t, work, "checkout", "-q", "-b", "sb/h1", "origin/main")
	mine := commit(t, work, "the helper's own work")
	mustGit(t, work, "push", "-q", "origin", "sb/h1", "origin/main:refs/heads/sb/h2")
	add := func(branch string) *store.Thread {
		th := &store.Thread{ProjectID: p.ID, ParentID: parent.ID, Kind: "sub", Branch: branch, Archived: true, Disk: diskFreed, MachineID: store.LocalMachine}
		if err := e.st.CreateThread(th); err != nil {
			t.Fatal(err)
		}
		if _, err := db.Exec(`UPDATE threads SET updated=? WHERE id=?`, time.Now().Add(-40*24*time.Hour).UnixMilli(), th.ID); err != nil {
			t.Fatal(err)
		}
		return th
	}
	unaccepted, inParent := add("sb/h1"), add("sb/h2") // (sb/h2 is main, which the parent's branch contains)
	_ = e.SetRetentionDays(30)
	e.applyRetention()
	if _, err := e.st.Thread(inParent.ID); err == nil {
		t.Error("a chat whose work is in its parent's branch wasn't deleted")
	}
	if _, err := e.st.Thread(unaccepted.ID); err != nil {
		t.Fatal("a chat with unaccepted work was deleted")
	}
	evs, _ := e.st.RecentEvents(unaccepted.ID, []string{"error"}, 5)
	if len(evs) != 1 || !strings.Contains(string(evs[0].Payload), "isn't in the project base or upstream") {
		t.Errorf("notice: %d events", len(evs))
	}
	e.applyRetention() // said once
	if evs, _ := e.st.RecentEvents(unaccepted.ID, []string{"error"}, 5); len(evs) != 1 {
		t.Errorf("the notice was given again: %d", len(evs))
	}
	mustGit(t, work, "push", "-q", "origin", mine+":refs/heads/sb/main") // accepted
	e.applyRetention()
	if _, err := e.st.Thread(unaccepted.ID); err == nil {
		t.Error("accepted, yet not deleted")
	}
}
