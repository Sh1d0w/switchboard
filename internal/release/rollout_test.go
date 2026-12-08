package release

import (
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// Review L7: a server's update keeps the build that ran before as .prev while the new one is on
// trial; .old (the last known-good) changes only once the new build passed its /health. An
// update during a pending trial keeps the .prev that proved itself.
func TestReplaceTrial(t *testing.T) {
	dir := t.TempDir()
	exe := filepath.Join(dir, "swbctl")
	write := func(p, b string) { os.WriteFile(p, []byte(b), 0o755) }
	read := func(p string) string { b, _ := os.ReadFile(p); return string(b) }
	sumOf := func(b string) (string, int64) {
		s := sha256.Sum256([]byte(b))
		return hex.EncodeToString(s[:]), int64(len(b))
	}
	write(exe, "A")
	write(exe+".old", "Z")
	running := filepath.Join(dir, "running") // (the server's /proc/self/exe)
	write(running, "A")
	src := filepath.Join(dir, "upload")
	write(src, "B")
	sum, size := sumOf("B")
	if err := (Replace{Exe: exe, Running: running, RunningSig: []byte("sigA"), Trial: "0.3.0"}).Do(src, sum, size, []byte("sigB")); err != nil {
		t.Fatal(err)
	}
	if read(exe) != "B" || read(exe+".sig") != "sigB" || read(exe+".prev") != "A" || read(exe+".prev.sig") != "sigA" || read(exe+".old") != "Z" {
		t.Errorf("after the update: exe %q sig %q prev %q old %q", read(exe), read(exe+".sig"), read(exe+".prev"), read(exe+".old"))
	}
	// B didn't prove itself, and another update (C) comes: .prev stays A, the last good build
	write(running, "B")
	write(src, "C")
	sum, size = sumOf("C")
	if err := (Replace{Exe: exe, Running: running, Trial: "0.3.1"}).Do(src, sum, size, nil); err != nil {
		t.Fatal(err)
	}
	if read(exe+".prev") != "A" || read(exe+".prev.sig") != "sigA" {
		t.Errorf("a pending trial's .prev was replaced: %q", read(exe+".prev"))
	}
	// another build's PassTrial (put back by hand) only ends the trial
	if passed, err := PassTrial(exe, "0.3.0"); err != nil || passed || read(exe+".old") != "Z" {
		t.Errorf("PassTrial of another build: %v %v old %q", passed, err, read(exe+".old"))
	}
	// C passes: A, the build before it that ran, becomes .old
	write(exe+".trial", `{"version":"0.3.1"}`)
	if passed, err := PassTrial(exe, "0.3.1"); err != nil || !passed {
		t.Fatalf("PassTrial: %v %v", passed, err)
	}
	if read(exe+".old") != "A" || read(exe+".old.sig") != "sigA" {
		t.Errorf(".old after passing: %q %q", read(exe+".old"), read(exe+".old.sig"))
	}
	for _, f := range []string{".trial", ".prev", ".prev.sig"} {
		if _, err := os.Stat(exe + f); !os.IsNotExist(err) {
			t.Errorf("%s left", f)
		}
	}
	if passed, err := PassTrial(exe, "0.3.1"); passed || err != nil {
		t.Errorf("no trial: %v %v", passed, err)
	}
}

// Review M3: the signature a server serves is the one for the build it runs, found among the
// kept ones; a signature for another build, or by a key not trusted, is none.
func TestSigFor(t *testing.T) {
	cur := newKey(t)
	trust(t, cur)
	dir := t.TempDir()
	exe := filepath.Join(dir, "swbctl")
	r1 := makeRelease(t, cur, "0.3.0")
	r2 := makeRelease(t, cur, "0.3.1")
	os.WriteFile(exe, r2.files["swbctl-linux-amd64"], 0o755) // the file now: 0.3.1
	running := filepath.Join(dir, "running")
	os.WriteFile(running, r1.files["swbctl-linux-amd64"], 0o755) // what runs: 0.3.0
	os.WriteFile(exe+".sig", MarshalUpdateSig(r2.files[ManifestName], r2.files[SignatureName]), 0o644)
	if SigFor(running, exe, "amd64") != nil {
		t.Error("served 0.3.1's signature for 0.3.0")
	}
	sig1 := MarshalUpdateSig(r1.files[ManifestName], r1.files[SignatureName])
	os.WriteFile(exe+".old.sig", sig1, 0o644)
	if string(SigFor(running, exe, "amd64")) != string(sig1) {
		t.Error("didn't find the running build's signature")
	}
	if SigFor(running, exe, "arm64") != nil {
		t.Error("a signature for another CPU")
	}
	trust(t, newKey(t))
	if SigFor(running, exe, "amd64") != nil {
		t.Error("a signature by a key not trusted")
	}
}

// Review N2 and N4: a crash at any step of an update, or of its trial's end, leaves files the
// next start (PassTrial) makes consistent: the build that runs with its signature beside it, the
// known-good .old with its own signature (or none), nothing half-done. A crash is simulated by
// stopping at the step (crashAt), then "restarting" the build exe holds.
func TestUpdateCrashPoints(t *testing.T) {
	read := func(p string) (string, bool) {
		b, err := os.ReadFile(p)
		return string(b), err == nil
	}
	sumOf := func(b string) (string, int64) {
		s := sha256.Sum256([]byte(b))
		return hex.EncodeToString(s[:]), int64(len(b))
	}
	builds := map[string]string{"A": "0.3.0", "B": "0.3.1"}
	t.Cleanup(func() { crashAt = nil })
	for _, signedA := range []bool{true, false} {
		for _, point := range []string{"kept", "sig staged", "trial written", "sig placed", "", "prev renamed", "before trial removed"} {
			name := fmt.Sprintf("A signed %v, crash at %q", signedA, point)
			dir := t.TempDir()
			exe := filepath.Join(dir, "swbctl")
			os.WriteFile(exe, []byte("A"), 0o755)
			os.WriteFile(exe+".old", []byte("O"), 0o755)
			os.WriteFile(exe+".old.sig", []byte("sigO"), 0o644)
			var sigA []byte
			if signedA {
				sigA = []byte("sigA")
				os.WriteFile(exe+".sig", sigA, 0o644)
			}
			src := filepath.Join(dir, "upload")
			os.WriteFile(src, []byte("B"), 0o644)
			sum, size := sumOf("B")
			crashAt = func(p string) bool { return p == point }
			err := Replace{Exe: exe, RunningSig: sigA, Trial: "0.3.1"}.Do(src, sum, size, []byte("sigB"))
			if errors.Is(err, errCrash) {
				// stopped in the update: the next start runs whatever exe holds now
			} else if err != nil {
				t.Fatalf("%s: %v", name, err)
			} else if _, err := PassTrial(exe, "0.3.1"); err != nil && !errors.Is(err, errCrash) {
				t.Fatalf("%s: %v", name, err)
			}
			// the restart, with no crash
			crashAt = nil
			running, _ := read(exe)
			if _, err := PassTrial(exe, builds[running]); err != nil {
				t.Fatalf("%s: restart: %v", name, err)
			}
			want := map[string]string{} // file → content ("" absent)
			switch running {
			case "A": // the update never took: as before it
				want = map[string]string{"": "A", ".sig": string(sigA), ".old": "O", ".old.sig": "sigO"}
			case "B": // it took and passed: A is the known-good .old, with its signature or none
				want = map[string]string{"": "B", ".sig": "sigB", ".old": "A", ".old.sig": string(sigA)}
			default:
				t.Fatalf("%s: exe holds %q", name, running)
			}
			for _, f := range []string{"", ".sig", ".old", ".old.sig", ".prev", ".prev.sig", ".trial"} {
				got, ok := read(exe + f)
				if !ok {
					got = ""
				}
				if got != want[f] {
					t.Errorf("%s: running %s, swbctl%s is %q, want %q", name, running, f, got, want[f])
				}
			}
			ents, _ := os.ReadDir(dir)
			for _, e := range ents {
				if strings.HasSuffix(e.Name(), ".new") {
					t.Errorf("%s: left %s", name, e.Name())
				}
			}
		}
	}
}
