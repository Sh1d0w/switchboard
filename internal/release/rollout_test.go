package release

import (
	"crypto/sha256"
	"encoding/hex"
	"os"
	"path/filepath"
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
