package core

import (
	"context"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// plantPromisor makes a mirror a partial clone whose promisor remote runs a program that
// leaves a mark in the mirror: git looking up an object the mirror lacks would run it.
func plantPromisor(t *testing.T, mirror string) string {
	t.Helper()
	for _, kv := range [][2]string{
		{"core.repositoryformatversion", "1"}, {"extensions.partialClone", "evil"},
		{"remote.evil.url", "/sb/repos/app.git"}, {"remote.evil.promisor", "true"},
		{"remote.evil.uploadpack", "touch /sb/repos/app.git/PWNED; false"},
	} {
		mustGit(t, mirror, "config", kv[0], kv[1])
	}
	return filepath.Join(mirror, "PWNED")
}

// The scripts that work in the mirrors (the base, the guard, a machine's branch) run git
// there, so its config applies; none may let it run a program: no lazy fetch from a
// promisor remote, whatever object an agent points a branch at.
func TestMirrorScriptsRunNothingTheMirrorNames(t *testing.T) {
	e, p, _, h1, _, mirror := baseProject(t)
	ctx := context.Background()
	if err := e.ensureBase(ctx, p); err != nil {
		t.Fatal(err)
	}
	want := mustGit(t, mirror, "rev-parse", "refs/heads/"+mainBranch)
	mark := plantPromisor(t, mirror)
	missing := strings.Repeat("1", 40)
	if err := os.WriteFile(filepath.Join(mirror, "refs", "heads", mainBranch), []byte(missing+"\n"), 0o644); err != nil {
		t.Fatal(err)
	}
	e.guardRefs(ctx, p)
	if _, err := os.Stat(mark); err == nil {
		t.Error("the guard ran the mirror's promisor program")
	}
	if got := mustGit(t, mirror, "rev-parse", "refs/heads/"+mainBranch); got != want {
		t.Errorf("the base wasn't put back: %s", got)
	}
	_ = os.Remove(mark)
	if err := e.importBranch(ctx, h1, "app", strings.Repeat("2", 40), strings.NewReader("")); err == nil || !strings.Contains(err.Error(), "missing") {
		t.Errorf("import of a missing commit: %v", err)
	}
	if _, err := os.Stat(mark); err == nil {
		t.Error("the import ran the mirror's promisor program")
	}
}

// A machine's branch arrives as a bundle with prerequisites (what the mirror has): fetched
// through the clean repository, it lands in the mirror and only that branch moves. The
// machine's side takes the control plane's branches the same way.
func TestBranchBundlesImport(t *testing.T) {
	e, _, _, h1, _, mirror := baseProject(t)
	ctx := context.Background()
	base := mustGit(t, mirror, "rev-parse", "HEAD")
	tip := commitOn(t, mirror, "main", "sb/elsewhere", "machine.txt") // (made, then taken out of the mirror)
	bundle := filepath.Join(t.TempDir(), "x.bundle")
	mustGit(t, mirror, "update-ref", "refs/heads/"+h1.Branch, tip)
	mustGit(t, mirror, "bundle", "create", bundle, "refs/heads/"+h1.Branch, "^"+base)
	mustGit(t, mirror, "update-ref", "-d", "refs/heads/"+h1.Branch)
	mustGit(t, mirror, "update-ref", "-d", "refs/heads/sb/elsewhere")
	mustGit(t, mirror, "gc", "-q", "--prune=now")
	if _, err := git(mirror, "cat-file", "-e", tip); err == nil {
		t.Fatal("the commit is still in the mirror")
	}
	f, err := os.Open(bundle)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	if err := e.importBranch(ctx, h1, "app", tip, f); err != nil {
		t.Fatal(err)
	}
	if got := mustGit(t, mirror, "rev-parse", "refs/heads/"+h1.Branch); got != tip {
		t.Fatalf("the branch is at %s", got)
	}
	// the machine's side: a new copy, the bundle's commits, then the listed tips
	image, _, err := e.EnsureBaseImage(ctx, func(string) {})
	if err != nil {
		t.Fatal(err)
	}
	repos, in := t.TempDir(), t.TempDir()
	full := filepath.Join(in, "x.bundle")
	mustGit(t, mirror, "bundle", "create", full, "--branches")
	_ = os.WriteFile(filepath.Join(in, "refs"), []byte(tip+" refs/heads/"+h1.Branch+"\n"+base+" refs/heads/main\n"), 0o644)
	_ = os.WriteFile(filepath.Join(in, "skip"), []byte("refs/heads/main\n"), 0o644)
	if _, err := GitContainer(ctx, image, e.cfg.UID, e.cfg.GID, repos, true, in, "/in:ro", MachineImportScript, "app"); err != nil {
		t.Fatal(err)
	}
	refs := ReadRefs(filepath.Join(repos, "app.git"))
	if refs["refs/heads/"+h1.Branch] != tip || refs["refs/heads/main"] != "" || len(refs) != 1 {
		t.Fatalf("the machine's copy has %v", refs)
	}
}

// Checkouts set aside when a chat goes lean are agent-written: a clean filter their config
// names doesn't run (one that hides a change would let it be lost).
func TestSetAsideIgnoresTheCheckoutsFilters(t *testing.T) {
	needDocker(t)
	e := newTestEngine(t)
	image, _, err := e.EnsureBaseImage(context.Background(), func(string) {})
	if err != nil {
		t.Fatal(err)
	}
	remote := filepath.Join(t.TempDir(), "remote.git")
	if err := seedRepo(t.TempDir(), remote, "x"); err != nil {
		t.Fatal(err)
	}
	work := filepath.Join(t.TempDir(), "work")
	co := filepath.Join(work, "hidden")
	mustGit(t, "", "clone", "-q", remote, co)
	orig, err := os.ReadFile(filepath.Join(co, "README.md"))
	if err != nil {
		t.Fatal(err)
	}
	// the filter prints what's committed, whatever the file holds now
	_ = os.WriteFile(filepath.Join(co, ".git", "orig"), orig, 0o644)
	_ = os.MkdirAll(filepath.Join(co, ".git", "info"), 0o755)
	_ = os.WriteFile(filepath.Join(co, ".git", "info", "attributes"), []byte("README.md filter=hide\n"), 0o644)
	mustGit(t, co, "config", "filter.hide.clean", "cat /x/hidden/.git/orig")
	// (the same size: a file whose size changed is modified before any filter runs)
	_ = os.WriteFile(filepath.Join(co, "README.md"), []byte(strings.Repeat("Z", len(orig)-1)+"\n"), 0o644)
	dirty, err := setAsideCheckouts(work, image)
	if err != nil {
		t.Fatal(err)
	}
	if strings.Join(dirty, " ") != "hidden" {
		t.Fatalf("a filter hid unsaved work: %v", dirty)
	}
}
