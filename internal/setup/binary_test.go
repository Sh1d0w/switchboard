package setup_test

import (
	"context"
	"crypto/ed25519"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"switchboard/internal/release"
	"switchboard/internal/setup"
	"switchboard/internal/ui"
)

// fakeReleases is the release download: it records what was asked and hands out a file.
type fakeReleases struct {
	asked []string
	path  string
	err   error
}

func (f *fakeReleases) Fetch(_ context.Context, version, arch string, progress func(done, total int64)) (string, error) {
	f.asked = append(f.asked, version+" "+arch)
	if f.err != nil {
		return "", f.err
	}
	progress(10, 10)
	return f.path, nil
}

// signedCache puts release version's swbctl for every CPU into cache, signed by priv, with
// body as the binary; it returns the arm64 binary's path.
func signedCache(t *testing.T, cache string, priv ed25519.PrivateKey, version, body string) string {
	t.Helper()
	dir := filepath.Join(cache, version)
	assets := map[string]string{}
	for _, a := range release.Arches {
		p := filepath.Join(dir, "linux-"+a, "swbctl")
		os.MkdirAll(filepath.Dir(p), 0o755)
		os.WriteFile(p, []byte(body), 0o755)
		sum := sha256.Sum256([]byte(body))
		assets[a] = fmt.Sprintf(`{"sha256":%q,"size":%d}`, hex.EncodeToString(sum[:]), len(body))
	}
	m := fmt.Sprintf(`{"version":%q,"commit":"abc","api":2,"api_min":1,"protocol":3,"setup_schema":1,"assets":{"swbctl-linux-amd64":%s,"swbctl-linux-arm64":%s}}`+"\n",
		version, assets["amd64"], assets["arm64"])
	os.WriteFile(filepath.Join(dir, "manifest.json"), []byte(m), 0o644)
	sig := base64.StdEncoding.EncodeToString(ed25519.Sign(priv, []byte(m)))
	os.WriteFile(filepath.Join(dir, "manifest.json.sig"), []byte(sig+"\n"), 0o644)
	return filepath.Join(dir, "linux-arm64", "swbctl")
}

// A server on another CPU (arm64, from amd64): the release cache's swbctl of this very version
// when its signature and hash check out; a changed cache file is downloaded anew; a failed
// download, or a build that isn't a release, names --binary.
func TestOtherCPUBinaryOrder(t *testing.T) {
	_, priv, _ := ed25519.GenerateKey(rand.Reader)
	t.Cleanup(release.SetKeysForTest(priv.Public().(ed25519.PublicKey)))
	opts := setup.Options{Mode: "server", Target: "me@box", Network: "local", Version: "0.2.0"}
	newArm := func(t *testing.T) (*harness, *fakeReleases) {
		h := newHarness(t)
		h.sb.Switch(t, "arch", "aarch64\n")
		h.sb.Switch(t, "nopasswd", "")
		h.sb.InstallDocker(t)
		h.deps.CacheDir = filepath.Join(h.sb.Home, ".cache", "switchboard", "releases")
		f := &fakeReleases{}
		h.deps.Releases = f
		return h, f
	}

	t.Run("verified cache", func(t *testing.T) {
		h, f := newArm(t)
		body := fakeSwbctl + "# the cache's arm64\n"
		signedCache(t, h.deps.CacheDir, priv, "0.2.0", body)
		if _, err := h.run(opts, nil); err != nil {
			t.Fatalf("%v\n%s", err, h.sb.Logs())
		}
		if got := h.sb.Read("remote/.local/bin/swbctl"); got != body {
			t.Fatalf("installed %q", got)
		}
		if len(f.asked) != 0 {
			t.Fatalf("downloaded: %v", f.asked)
		}
	})

	t.Run("changed cache file", func(t *testing.T) {
		h, f := newArm(t)
		bin := signedCache(t, h.deps.CacheDir, priv, "0.2.0", fakeSwbctl+"# the cache's arm64\n")
		os.WriteFile(bin, []byte(fakeSwbctl+"# changed by someone\n"), 0o755)
		fetched := fakeSwbctl + "# downloaded arm64\n"
		f.path = filepath.Join(t.TempDir(), "swbctl")
		os.WriteFile(f.path, []byte(fetched), 0o755)
		ev, err := h.run(opts, nil)
		if err != nil {
			t.Fatalf("%v\n%s", err, h.sb.Logs())
		}
		if got := h.sb.Read("remote/.local/bin/swbctl"); got != fetched {
			t.Fatalf("installed %q", got)
		}
		if strings.Join(f.asked, ",") != "0.2.0 arm64" {
			t.Fatalf("asked %v", f.asked)
		}
		progress := false
		for _, e := range ev {
			progress = progress || e.Type == ui.EventProgress && e.Progress.ID == "download"
		}
		if !progress {
			t.Fatal("no download progress")
		}
	})

	t.Run("download fails", func(t *testing.T) {
		h, f := newArm(t)
		f.err = errors.New("release 0.2.0 not found")
		ev, err := h.run(opts, nil)
		msg := ev[len(ev)-1].Err.Message
		if code(err) != ui.ExitUsage || !strings.Contains(msg, "release 0.2.0 not found") || !strings.Contains(msg, "--binary") {
			t.Fatalf("exit %d %q", code(err), msg)
		}
	})

	t.Run("not a release", func(t *testing.T) {
		h, f := newArm(t)
		o := opts
		o.Version = "0.2.1-dev.3+gabcdef0"
		signedCache(t, h.deps.CacheDir, priv, "0.2.0", fakeSwbctl)
		ev, err := h.run(o, nil)
		msg := ev[len(ev)-1].Err.Message
		if code(err) != ui.ExitUsage || !strings.Contains(msg, "not a release") || !strings.Contains(msg, "--binary") || len(f.asked) != 0 {
			t.Fatalf("exit %d %q %v", code(err), msg, f.asked)
		}
	})
}
