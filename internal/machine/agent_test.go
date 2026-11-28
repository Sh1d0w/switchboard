package machine

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestReadRefs(t *testing.T) {
	dir := t.TempDir()
	a, b, c := strings.Repeat("a", 40), strings.Repeat("b", 40), strings.Repeat("c", 40)
	must := func(err error) {
		if err != nil {
			t.Fatal(err)
		}
	}
	must(os.MkdirAll(filepath.Join(dir, "refs", "heads", "sb"), 0o700))
	must(os.WriteFile(filepath.Join(dir, "packed-refs"), []byte("# pack-refs with: peeled\n"+a+" refs/heads/main\n"+a+" refs/tags/v1\n"+b+" refs/heads/sb/t1\n"), 0o600))
	must(os.WriteFile(filepath.Join(dir, "refs", "heads", "sb", "t1"), []byte(c+"\n"), 0o600)) // loose wins
	must(os.WriteFile(filepath.Join(dir, "refs", "heads", "junk"), []byte("not a sha\n"), 0o600))
	must(os.Symlink("/etc/passwd", filepath.Join(dir, "refs", "heads", "link")))
	got := readRefs(dir)
	want := map[string]string{"refs/heads/main": a, "refs/heads/sb/t1": c}
	if len(got) != len(want) || got["refs/heads/main"] != a || got["refs/heads/sb/t1"] != c {
		t.Fatalf("readRefs = %v, want %v", got, want)
	}
	if changed(want, got, nil) {
		t.Fatal("same refs reported as changed")
	}
	cp := map[string]string{"refs/heads/main": a, "refs/heads/sb/t1": b}
	if !changed(cp, got, nil) || changed(cp, got, []string{"refs/heads/sb/t1"}) {
		t.Fatal("changed ignores skip or misses a moved branch")
	}
	if len(readRefs(filepath.Join(dir, "missing"))) != 0 {
		t.Fatal("a missing repository has no refs")
	}
}
