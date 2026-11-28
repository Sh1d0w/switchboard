package core

import (
	"os"
	"path/filepath"
	"slices"
	"strings"
	"syscall"
	"testing"
	"time"
)

func TestReadRefs(t *testing.T) {
	dir := t.TempDir()
	a, b, c := strings.Repeat("a", 40), strings.Repeat("b", 40), strings.Repeat("c", 40)
	must := func(err error) {
		t.Helper()
		if err != nil {
			t.Fatal(err)
		}
	}
	heads := filepath.Join(dir, "refs", "heads")
	must(os.MkdirAll(filepath.Join(heads, "sb"), 0o700))
	must(os.WriteFile(filepath.Join(dir, "packed-refs"), []byte("# pack-refs with: peeled\n"+a+" refs/heads/main\n"+a+" refs/tags/v1\n"+b+" refs/heads/sb/t1\n"+a+" refs/heads/-x\n"), 0o600))
	must(os.WriteFile(filepath.Join(heads, "sb", "t1"), []byte(c+"\n"), 0o600)) // loose wins
	must(os.WriteFile(filepath.Join(heads, "junk"), []byte("not a sha\n"), 0o600))
	must(os.Symlink("/etc/passwd", filepath.Join(heads, "link")))
	must(syscall.Mkfifo(filepath.Join(heads, "fifo"), 0o600)) // must not block
	done := make(chan map[string]string)
	go func() { done <- ReadRefs(dir) }()
	var got map[string]string
	select {
	case got = <-done:
	case <-time.After(5 * time.Second):
		t.Fatal("ReadRefs blocked on a FIFO")
	}
	if len(got) != 2 || got["refs/heads/main"] != a || got["refs/heads/sb/t1"] != c {
		t.Fatalf("ReadRefs = %v", got)
	}
	// a packed-refs that isn't a regular file is skipped, not read
	must(os.Remove(filepath.Join(dir, "packed-refs")))
	must(os.Symlink("/dev/zero", filepath.Join(dir, "packed-refs")))
	if got := ReadRefs(dir); len(got) != 1 {
		t.Fatalf("followed a packed-refs symlink: %v", got)
	}
	if len(ReadRefs(filepath.Join(dir, "missing"))) != 0 {
		t.Fatal("a missing repository has no refs")
	}
}

// Tags count as known commits for the unsaved-work check: lightweight, annotated (the tag
// and the commit it peels to), loose and packed; branches and odd files don't.
func TestReadTagTips(t *testing.T) {
	dir := t.TempDir()
	a, b, c, d, e, f := strings.Repeat("a", 40), strings.Repeat("b", 40), strings.Repeat("c", 40), strings.Repeat("d", 40), strings.Repeat("e", 40), strings.Repeat("f", 40)
	must := func(err error) {
		t.Helper()
		if err != nil {
			t.Fatal(err)
		}
	}
	tags := filepath.Join(dir, "refs", "tags")
	must(os.MkdirAll(filepath.Join(tags, "rel"), 0o700))
	must(os.WriteFile(filepath.Join(dir, "packed-refs"), []byte("# pack-refs with: peeled fully-peeled sorted\n"+
		a+" refs/heads/main\n^"+f+"\n"+ // (a peel line after a branch isn't a tag's)
		b+" refs/tags/vrelease_1.x.x\n"+
		c+" refs/tags/v2\n^"+d+"\n"), 0o600))
	must(os.WriteFile(filepath.Join(tags, "rel", "v3"), []byte(e+"\n"), 0o600))
	must(os.WriteFile(filepath.Join(tags, "junk"), []byte("not a sha\n"), 0o600))
	must(os.Symlink("/etc/passwd", filepath.Join(tags, "link")))
	must(syscall.Mkfifo(filepath.Join(tags, "fifo"), 0o600))
	done := make(chan []string)
	go func() { done <- ReadTagTips(dir) }()
	var got []string
	select {
	case got = <-done:
	case <-time.After(5 * time.Second):
		t.Fatal("ReadTagTips blocked on a FIFO")
	}
	slices.Sort(got)
	if want := []string{b, c, d, e}; !slices.Equal(got, want) {
		t.Fatalf("ReadTagTips = %v, want %v", got, want)
	}
	if len(ReadTagTips(filepath.Join(dir, "missing"))) != 0 {
		t.Fatal("a missing repository has no tags")
	}
}

func TestValidRef(t *testing.T) {
	for ref, ok := range map[string]bool{"refs/heads/main": true, "refs/heads/sb/t1": true, "refs/heads/a..b": false,
		"refs/heads/-x": false, "refs/tags/v1": false, "refs/heads/": false, "--upload-pack=x": false} {
		if ValidRef(ref) != ok {
			t.Errorf("ValidRef(%q) = %v", ref, !ok)
		}
	}
}
