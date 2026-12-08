package api

import (
	"context"
	"errors"
	"fmt"
	"io"
	"log"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"sync"
	"syscall"
	"time"

	"switchboard/internal/core"
	"switchboard/internal/release"
)

// Updating the server from the app (or swbctl): the client uploads its copy of swbctl, the
// whole product in one binary, for this server's CPU, then asks for it to be put in place. The
// server checks the upload runs here and is the version asked for, swaps it in atomically and
// restarts into it (`swbctl serve …` again); chats keep running across the restart, and
// machines follow on their own (they take the control plane's build when they reconnect).

// updateFiles: the files an update may carry, by the name each is uploaded as and the name it's
// kept as: swbctl, and swbctl.sig, the release's manifest.json and its signature in one file
// (internal/release.MarshalUpdateSig), which a release-build server requires. Before the single
// binary, an update carried switchboardd (the server) and swbctl or sbctl (the CLI): an app from
// then uploads those names, and is told to update itself.
var updateFiles = map[string]string{"swbctl": "swbctl", release.UpdateSigName: release.UpdateSigName}

// legacyUploads are the names apps from before the single binary upload.
var legacyUploads = map[string]bool{"switchboardd": true, "sbctl": true}

// errAppOlder answers an upload from an app older than this server.
const errAppOlder = "this app is older than the server: update the app"

const maxUpdateFile = release.MaxBinary

// verifyUpdate checks the staged binary (its SHA-256 and size, as written) against the release
// it claims to be, before it is run: only a development build takes any upload; every other
// server installs only the binary listed for its CPU in a manifest.json signed by a release key
// that may vouch for it, for the version asked, and never older than itself (sig: the swbctl.sig
// upload, nil when none came; release.CheckUpdate; docs/site/concepts/access-decisions.md).
var verifyUpdate = func(sum string, size int64, version string, sig []byte) error {
	return release.CheckUpdate(core.Build, sum, size, version, runtime.GOARCH, sig)
}

type updater struct {
	mu      sync.Mutex
	dir     string // where uploads wait: <data>/update
	restart func() // nil: this server can't restart itself
	exe     string // the binary to replace; "" is the running one (tests set it)
	running string // the program running now, known good; "" is release.RunningBinary() (tests set it)
	staged  *release.Staged
	sigMu   sync.Mutex
	sig     []byte // the running build's swbctl.sig, once found (none yet: looked for again)
}

// target is the running binary's path, and whether it can be replaced in place (a package
// puts it where only root writes).
func (u *updater) target() (string, bool) {
	exe, err := u.exe, error(nil)
	if exe == "" {
		exe, err = os.Executable()
	}
	if err != nil {
		return "", false
	}
	if p, err := filepath.EvalSymlinks(exe); err == nil {
		exe = p
	}
	return exe, u.restart != nil && syscall.Access(filepath.Dir(exe), 2 /* W_OK */) == nil
}

func (u *updater) runningFile() string {
	if u.running != "" {
		return u.running
	}
	return release.RunningBinary()
}

// runningSig is the swbctl.sig of the build this server runs, kept beside its binary (nil: it
// isn't a signed release, or the signature wasn't kept). Machines that aren't development builds
// take the server's binary only with it (GET /machine/v1/binary.sig).
func (u *updater) runningSig() []byte {
	u.sigMu.Lock()
	defer u.sigMu.Unlock()
	if u.sig == nil { // (not found once for all: a signature put beside the binary later counts)
		if exe, _ := u.target(); exe != "" {
			u.sig = release.SigFor(u.runningFile(), exe, runtime.GOARCH)
		}
	}
	return u.sig
}

func (u *updater) info() map[string]any {
	_, can := u.target()
	return map[string]any{"version": core.Build, "api": core.APIVersion, "api_min": core.APIMin, "arch": runtime.GOARCH, "updatable": can, "restartable": u.restart != nil}
}

// put stores one uploaded file. The body is streamed to a fresh file of its own without the lock
// (a slow upload blocks nobody); the lock is taken only to put it in place.
func (u *updater) put(name string, body io.Reader) error {
	as, known := updateFiles[name]
	if legacyUploads[name] {
		return errors.New(errAppOlder)
	}
	if !known {
		return fmt.Errorf("an update carries swbctl (and its release's swbctl.sig) only")
	}
	if err := os.MkdirAll(u.dir, 0o700); err != nil {
		return err
	}
	if as == release.UpdateSigName {
		b, err := io.ReadAll(io.LimitReader(body, release.MaxUpdateSig+1))
		if err != nil {
			return err
		}
		if len(b) > release.MaxUpdateSig {
			return fmt.Errorf("swbctl.sig is over %d KB: not a release's manifest and signature", release.MaxUpdateSig>>10)
		}
		u.mu.Lock()
		defer u.mu.Unlock()
		return os.WriteFile(filepath.Join(u.dir, as), b, 0o600)
	}
	st, err := release.Stage(u.dir, ".upload-*", body, maxUpdateFile)
	if errors.Is(err, release.ErrTooBig) {
		return fmt.Errorf("the file is over %d MB", maxUpdateFile>>20)
	}
	if err != nil {
		return err
	}
	u.mu.Lock()
	old := u.staged
	u.staged = st
	u.mu.Unlock()
	if old != nil {
		old.Remove()
	}
	return nil
}

// apply checks the uploaded swbctl is the signed release `version` (verifyUpdate, before it is
// run at all) and that it runs here and says so, then puts it in place of the running one and
// restarts. The build running now is kept beside it as swbctl.prev until the new one answers its
// own /health, then as swbctl.old (release.Replace, PassTrial): the last known-good build, to go
// back to by hand.
func (u *updater) apply(version string) error {
	exe, can := u.target()
	if !can {
		if u.restart == nil {
			return fmt.Errorf("this server can't restart itself into an update")
		}
		return fmt.Errorf("this server was installed by a package (%s): update the package there, then restart it", exe)
	}
	runningSig := u.runningSig()
	u.mu.Lock()
	defer u.mu.Unlock()
	st := u.staged
	if st == nil {
		return fmt.Errorf("upload swbctl first")
	}
	defer func() { u.staged = nil; os.RemoveAll(u.dir) }() // installed or not, the upload goes
	sig, err := os.ReadFile(filepath.Join(u.dir, release.UpdateSigName))
	if err != nil {
		sig = nil // none uploaded
	}
	if err := verifyUpdate(st.SHA256, st.Size, version, sig); err != nil {
		return err
	}
	probe := func(bin string) error {
		ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
		defer cancel()
		out, err := exec.CommandContext(ctx, bin, "version").Output()
		if err != nil {
			return fmt.Errorf("the uploaded swbctl doesn't run here (is it for %s?): %v", runtime.GOARCH, err)
		}
		if got := strings.TrimSpace(string(out)); got != version {
			return fmt.Errorf("the uploaded swbctl is %s, not %s", got, version)
		}
		return nil
	}
	// copied beside the target while hashed (the checked bytes, not the file read again), run,
	// renamed over it; its signature beside it, for machines (none for an unsigned upload)
	r := release.Replace{Exe: exe, Running: u.runningFile(), RunningSig: runningSig, Trial: version, Probe: probe}
	if err := r.Do(st.Path, st.SHA256, st.Size, sig); err != nil {
		return err
	}
	log.Printf("updated to %s; restarting", version)
	go func() { time.Sleep(300 * time.Millisecond); u.restart() }() // after the reply
	return nil
}

// uploadStall is how long an update's upload may send nothing before it is dropped.
var uploadStall = 60 * time.Second

// stallBody reads an upload, extending the connection's read deadline by uploadStall before
// each read: a client that stops sending is cut off, one that keeps sending isn't.
type stallBody struct {
	r  io.Reader
	rc *http.ResponseController
}

func (s stallBody) Read(b []byte) (int, error) {
	_ = s.rc.SetReadDeadline(time.Now().Add(uploadStall))
	return s.r.Read(b)
}

func (a *API) updateRoutes(h func(string, func(http.ResponseWriter, *http.Request) error)) {
	h("PUT /api/v1/server/update/{file}", func(w http.ResponseWriter, r *http.Request) error {
		rc := http.NewResponseController(w)
		defer rc.SetReadDeadline(time.Time{})
		return ok(w, a.up.put(r.PathValue("file"), stallBody{r.Body, rc}))
	})
	h("POST /api/v1/server/update", func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Version string `json:"version"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if err := a.up.apply(req.Version); err != nil {
			return err
		}
		writeJSON(w, 202, map[string]string{"version": req.Version})
		return nil
	})
	// Restarting runs what's installed now: how a server a package updated takes the update.
	h("POST /api/v1/server/restart", func(w http.ResponseWriter, r *http.Request) error {
		if a.up.restart == nil {
			return fmt.Errorf("this server can't restart itself")
		}
		go func() { time.Sleep(300 * time.Millisecond); a.up.restart() }()
		writeJSON(w, 202, map[string]string{})
		return nil
	})
}
