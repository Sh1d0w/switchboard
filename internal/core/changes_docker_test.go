package core

import (
	"context"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"switchboard/internal/store"
)

// The Changes panel reads a mirror agents write. Nothing in that mirror's config, attributes
// or refs may run a program or change what the user is shown: a gpg.program run for a
// signed commit (log.showSignature), "-diff" in info/attributes, a replace ref.
func TestChangesIgnoresTheMirrorsConfig(t *testing.T) {
	e, p, th, _ := newRepoProject(t)
	m := e.mirrorPath(p.ID, "app")
	tip := mustGit(t, m, "rev-parse", "refs/heads/"+th.Branch)
	tree := mustGit(t, m, "rev-parse", tip+"^{tree}")
	// a signed commit on the branch, and a program that writes into every stdout it can reach
	gpg := filepath.Join(m, "gpg.sh")
	if err := os.WriteFile(gpg, []byte("#!/bin/sh\nfor f in /proc/[0-9]*/fd/1; do echo PWNED-BY-GPG > \"$f\"; done 2>/dev/null\nexit 1\n"), 0o755); err != nil {
		t.Fatal(err)
	}
	signed := "tree " + tree + "\nparent " + tip + "\nauthor a <a@x> 1700000000 +0000\ncommitter a <a@x> 1700000000 +0000\n" +
		"gpgsig -----BEGIN PGP SIGNATURE-----\n \n x\n -----END PGP SIGNATURE-----\n\nSigned work\n"
	sc := hashObject(t, m, "commit", signed)
	mustGit(t, m, "update-ref", "refs/heads/"+th.Branch, sc)
	mustGit(t, m, "config", "log.showSignature", "true")
	// a replace ref that would show other work in place of the branch's first commit
	parent := mustGit(t, m, "rev-parse", tip+"^")
	fake := hashObject(t, m, "commit", "tree "+tree+"\nparent "+parent+"\nauthor a <a@x> 1700000000 +0000\ncommitter a <a@x> 1700000000 +0000\n\nFAKE-SUBJECT\n")
	mustGit(t, m, "update-ref", "refs/replace/"+tip, fake)
	// and attributes that hide every change as binary
	_ = os.MkdirAll(filepath.Join(m, "info"), 0o755)
	if err := os.WriteFile(filepath.Join(m, "info", "attributes"), []byte("* -diff\n"), 0o644); err != nil {
		t.Fatal(err)
	}

	// (the program named where the mirror was mounted before, and where it is now)
	for _, at := range []string{"/sb/repos/app.git/gpg.sh", "/sb/mirror/gpg.sh"} {
		mustGit(t, m, "config", "gpg.program", at)
		got, err := e.Changes(context.Background(), th.ID)
		if err != nil || len(got) != 1 || got[0].Error != "" {
			t.Fatalf("%+v %v", got, err)
		}
		c := got[0]
		all := strings.Join(c.Commits, "\n")
		for _, f := range c.Files {
			all += "\n" + f.Path + "\n" + f.Patch
		}
		if strings.Contains(all, "PWNED") {
			t.Errorf("the mirror's gpg.program (%s) ran: %q", at, all)
		}
		if strings.Contains(all, "FAKE-SUBJECT") || !strings.Contains(all, "Signed work") || !strings.Contains(all, "Add feature") || c.Head != sc {
			t.Errorf("a replace ref changed what's shown: head %s, commits %q", c.Head, c.Commits)
		}
		if len(c.Files) != 1 || c.Files[0].Added != 1 || !strings.Contains(c.Files[0].Patch, "+hello") {
			t.Errorf("the mirror's attributes hid the change: %+v", c.Files)
		}
	}
}

// Review comments follow their code through git diff -U0: removed lines that start with
// "-- " (SQL comments) and added ones that start with "++ " are lines, not file headers, and
// a file name with a space is that name (git ends its header with a tab).
func TestChangesLineMapsTrickyLines(t *testing.T) {
	e, p, th, _ := newRepoProject(t)
	work := filepath.Join(t.TempDir(), "w")
	mustGit(t, "", "clone", "-q", "-b", th.Branch, e.mirrorPath(p.ID, "app"), work)
	commit := func(files map[string]string) string {
		for name, body := range files {
			if err := os.WriteFile(filepath.Join(work, name), []byte(body), 0o644); err != nil {
				t.Fatal(err)
			}
		}
		mustGit(t, work, "add", "-A")
		mustGit(t, work, "-c", "user.name=a", "-c", "user.email=a@x", "commit", "-q", "-m", "change")
		mustGit(t, work, "push", "-q", "origin", th.Branch)
		return mustGit(t, work, "rev-parse", "HEAD")
	}
	at := commit(map[string]string{
		"q.sql":       "-- one\n-- two\nselect 1;\n-- three\nkeep\n",
		"my file.txt": "a\nb\nkeep\n",
	})
	sql := &store.ReviewComment{ThreadID: th.ID, Repo: "app", Path: "q.sql", Side: "new", LineStart: 5, LineEnd: 5, Commit: at, Snippet: "keep", Body: "x", State: store.ReviewOpen}
	spaced := &store.ReviewComment{ThreadID: th.ID, Repo: "app", Path: "my file.txt", Side: "new", LineStart: 3, LineEnd: 3, Commit: at, Snippet: "keep", Body: "y", State: store.ReviewOpen}
	if err := e.st.PutReviewComments([]*store.ReviewComment{sql, spaced}); err != nil {
		t.Fatal(err)
	}
	// "-- one" and "-- three" removed (two hunks), "++ added" at the end; a line above "keep" in the other
	commit(map[string]string{
		"q.sql":       "-- two\nselect 1;\nkeep\n++ added\n",
		"my file.txt": "top\na\nb\nkeep\n",
	})
	if got, err := e.Changes(context.Background(), th.ID); err != nil || len(got) != 1 || got[0].Error != "" {
		t.Fatalf("%+v %v", got, err)
	}
	for _, c := range []struct {
		id   string
		want int
	}{{sql.ID, 3}, {spaced.ID, 4}} {
		rc, err := e.st.ReviewComment(c.id)
		if err != nil {
			t.Fatal(err)
		}
		if rc.Outdated || rc.LineStart != c.want {
			t.Errorf("%s: want line %d, got %d (outdated %v)", rc.Path, c.want, rc.LineStart, rc.Outdated)
		}
	}
}

func hashObject(t *testing.T, repo, typ, body string) string {
	t.Helper()
	f := filepath.Join(t.TempDir(), "obj")
	if err := os.WriteFile(f, []byte(body), 0o644); err != nil {
		t.Fatal(err)
	}
	return mustGit(t, repo, "hash-object", "-t", typ, "-w", "--literally", f)
}
