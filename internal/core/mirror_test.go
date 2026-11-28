package core

import (
	"os"
	"path/filepath"
	"testing"

	"switchboard/internal/store"
)

// An agent can write the shared mirrors. One that deletes HEAD and plants hooks must not get
// the host to run git there (a hook would run outside the sandbox).
func TestDamagedMirrorIsNeverRepairedInPlace(t *testing.T) {
	e := newTestEngine(t)
	p := &store.Project{Name: "demo"}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	if err := e.ensureMirrors(p); err != nil {
		t.Fatal(err)
	}
	repo := ProjectRepos(p)[0].Name
	m := e.mirrorPath(p.ID, repo)
	proof := filepath.Join(t.TempDir(), "hook-ran")
	hook := "#!/bin/sh\ntouch " + proof + "\n"
	for _, h := range []string{"pre-receive", "post-receive", "update", "post-update", "reference-transaction"} {
		if err := os.WriteFile(filepath.Join(m, "hooks", h), []byte(hook), 0o755); err != nil {
			t.Fatal(err)
		}
	}
	if err := os.Remove(filepath.Join(m, "HEAD")); err != nil {
		t.Fatal(err)
	}
	if err := e.ensureMirrors(p); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(proof); err == nil {
		t.Fatal("a planted hook ran on the host")
	}
	if _, err := os.Stat(filepath.Join(m, "HEAD")); err != nil {
		t.Fatal("the mirror wasn't made again")
	}
	if _, err := os.Stat(filepath.Join(m, "hooks", "pre-receive")); err == nil {
		t.Fatal("the new mirror kept the planted hooks")
	}
}
