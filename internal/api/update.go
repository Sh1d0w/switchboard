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

const maxUpdateFile = 512 << 20

// verifyUpdate checks the staged binary against the release it claims to be, before it is run:
// a server that is itself a release build installs only a binary whose SHA-256 is its CPU's in
// a manifest.json signed by a built-in release key, for the version asked (sig: the swbctl.sig
// upload, nil when none came); a development server takes any (release.CheckUpdate;
// docs/site/concepts/access-decisions.md).
var verifyUpdate = func(staged, version string, sig []byte) error {
	return release.CheckUpdate(core.Build, staged, version, runtime.GOARCH, sig)
}

type updater struct {
	mu      sync.Mutex
	dir     string // where uploads wait: <data>/update
	restart func() // nil: this server can't restart itself
	exe     string // the binary to replace; "" is the running one (tests set it)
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

func (u *updater) info() map[string]any {
	_, can := u.target()
	return map[string]any{"version": core.Build, "api": core.APIVersion, "api_min": core.APIMin, "arch": runtime.GOARCH, "updatable": can, "restartable": u.restart != nil}
}

// put stores one uploaded file.
func (u *updater) put(name string, body io.Reader) error {
	as, known := updateFiles[name]
	if legacyUploads[name] {
		return errors.New(errAppOlder)
	}
	if !known {
		return fmt.Errorf("an update carries swbctl (and its release's swbctl.sig) only")
	}
	u.mu.Lock()
	defer u.mu.Unlock()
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
		return os.WriteFile(filepath.Join(u.dir, as), b, 0o600)
	}
	return writeExecutable(filepath.Join(u.dir, as), io.LimitReader(body, maxUpdateFile+1))
}

// apply checks the uploaded swbctl is the signed release `version` (a release-build server:
// verifyUpdate, before it is run at all) and that it runs here and says so, then puts it in
// place of the running one (keeping the previous one beside it as swbctl.old, to go back by hand) and
// restarts.
func (u *updater) apply(version string) error {
	exe, can := u.target()
	if !can {
		if u.restart == nil {
			return fmt.Errorf("this server can't restart itself into an update")
		}
		return fmt.Errorf("this server was installed by a package (%s): update the package there, then restart it", exe)
	}
	u.mu.Lock()
	defer u.mu.Unlock()
	staged := filepath.Join(u.dir, "swbctl")
	if _, err := os.Stat(staged); err != nil {
		return fmt.Errorf("upload swbctl first")
	}
	defer os.RemoveAll(u.dir) // installed or not, the upload goes
	sig, err := os.ReadFile(filepath.Join(u.dir, release.UpdateSigName))
	if err != nil {
		sig = nil // none uploaded
	}
	if err := verifyUpdate(staged, version, sig); err != nil {
		return err
	}
	ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
	defer cancel()
	out, err := exec.CommandContext(ctx, staged, "version").Output()
	if err != nil {
		return fmt.Errorf("the uploaded swbctl doesn't run here (is it for %s?): %v", runtime.GOARCH, err)
	}
	if got := strings.TrimSpace(string(out)); got != version {
		return fmt.Errorf("the uploaded swbctl is %s, not %s", got, version)
	}
	// written beside the target and renamed over it, never half-written; the previous one
	// stays beside it as swbctl.old
	if err := copyFile(exe, exe+".old"); err != nil {
		return fmt.Errorf("keeping the current server: %v", err)
	}
	f, err := os.Open(staged)
	if err != nil {
		return err
	}
	err = writeExecutable(exe, f)
	f.Close()
	if err != nil {
		return fmt.Errorf("installing %s: %v", filepath.Base(exe), err)
	}
	log.Printf("updated to %s; restarting", version)
	go func() { time.Sleep(300 * time.Millisecond); u.restart() }() // after the reply
	return nil
}

// writeExecutable writes r to path through a temporary file beside it. More than
// maxUpdateFile bytes is refused.
func writeExecutable(path string, r io.Reader) error {
	tmp := path + ".new"
	f, err := os.OpenFile(tmp, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0o755)
	if err != nil {
		return err
	}
	n, err := io.Copy(f, r)
	if err == nil {
		err = f.Sync() // on disk before it replaces anything
	}
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err == nil && n > maxUpdateFile {
		err = fmt.Errorf("the file is over %d MB", maxUpdateFile>>20)
	}
	if err == nil {
		err = os.Rename(tmp, path)
	}
	if err != nil {
		os.Remove(tmp)
	}
	return err
}

func copyFile(from, to string) error {
	f, err := os.Open(from)
	if err != nil {
		return err
	}
	defer f.Close()
	return writeExecutable(to, f)
}

func (a *API) updateRoutes(h func(string, func(http.ResponseWriter, *http.Request) error)) {
	h("PUT /api/v1/server/update/{file}", func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.up.put(r.PathValue("file"), r.Body))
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
