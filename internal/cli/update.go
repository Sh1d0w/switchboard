package cli

import (
	"context"
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"syscall"
	"time"

	"switchboard/internal/api"
	"switchboard/internal/core"
	"switchboard/internal/hostsvc"
	"switchboard/internal/release"
	"switchboard/internal/ui/jsonui"
)

// `swbctl self-update` and `swbctl server update`: a verified release in place of this swbctl,
// or of the server's (docs/site/how-to/update.md).

// servicesUsing lists the running Switchboard units on this computer whose program is the file
// exe (tests replace it).
var servicesUsing = func(exe string) []string {
	var out []string
	for _, u := range []string{hostsvc.ServerUnit, hostsvc.MachineUnit} {
		b, err := exec.Command("systemctl", "--user", "show", "--property=MainPID", "--value", u).Output()
		pid := strings.TrimSpace(string(b))
		if err != nil || pid == "" || pid == "0" {
			continue
		}
		if p, err := os.Readlink("/proc/" + pid + "/exe"); err == nil && strings.TrimSuffix(p, " (deleted)") == exe {
			out = append(out, u)
		}
	}
	return out
}

// restartUnit restarts a user unit (tests replace it).
var restartUnit = func(unit string) error {
	out, err := exec.Command("systemctl", "--user", "restart", unit).CombinedOutput()
	if err != nil {
		return fmt.Errorf("systemctl --user restart %s: %v %s", unit, err, strings.TrimSpace(string(out)))
	}
	return nil
}

// selfPath is this program's file (tests replace it).
var selfPath = func() (string, error) {
	exe, err := os.Executable()
	if err != nil {
		return "", err
	}
	return filepath.EvalSymlinks(exe)
}

// checkRuns runs bin's `version` and wants version: the file runs here and is what it claims.
func checkRuns(ctx context.Context, bin, version string) error {
	ctx, cancel := context.WithTimeout(ctx, 15*time.Second)
	defer cancel()
	out, err := exec.CommandContext(ctx, bin, "version").Output()
	if err != nil {
		return fmt.Errorf("the downloaded swbctl doesn't run here: %v", err)
	}
	if got := strings.TrimSpace(string(out)); got != version {
		return fmt.Errorf("the downloaded swbctl says it is %s, not %s", got, version)
	}
	return nil
}

func selfUpdateEntry(ctx context.Context, env *Env, args []string) error {
	fs := flag.NewFlagSet("self-update", flag.ContinueOnError)
	fs.SetOutput(io.Discard)
	to := fs.String("to", "", "")
	from := fs.String("from", "", "")
	restart := fs.Bool("restart", false, "")
	if pos := parse(fs, args); len(pos) > 0 {
		return usagef("usage: swbctl self-update [--to VERSION|latest] [--from DIR] [--restart]")
	}
	explicit := *to != "" && *to != "latest"
	exe, err := selfPath()
	if err != nil {
		return err
	}
	if syscall.Access(filepath.Dir(exe), 2 /* W_OK */) != nil {
		return fmt.Errorf("%s is where only root writes (a package installed it?): update the package instead", exe)
	}
	// The file a running server runs: replaced under it, the server would change build at some
	// later restart, unannounced (its machines follow the build it runs: GET /machine/v1/binary
	// serves the running file). So it is replaced only together with a restart.
	var restartServer bool
	for _, u := range servicesUsing(exe) {
		switch {
		case u == hostsvc.MachineUnit:
			return fmt.Errorf("this computer is a machine of a pool (%s runs %s): it takes its server's build by itself, "+
				"so update the server instead (swbctl server update, with SB_ADDR set to it)", u, exe)
		case !*restart:
			return fmt.Errorf("the Switchboard server on this computer (%s) runs %s, so replacing it changes the server too: "+
				"update it with `swbctl server update` (which replaces this file and restarts the server), or pass --restart "+
				"to replace it and restart %s", u, exe, u)
		default:
			restartServer = true
		}
	}
	f, err := newFetcher(env, *from)
	if err != nil {
		return err
	}
	want := *to
	if want == "" {
		want = "latest"
	}
	r, err := f.Get(ctx, want, runtime.GOARCH)
	if err != nil {
		return err
	}
	if r.Version == core.Build {
		fmt.Fprintf(env.Stdout, "swbctl is %s already\n", r.Version)
		return nil
	}
	if c, ok := release.Compare(r.Version, core.Build); ok && c < 0 && !explicit {
		fmt.Fprintf(env.Stdout, "the latest release (%s) is older than this swbctl (%s): nothing to do (--to %s installs it anyway)\n", r.Version, core.Build, r.Version)
		return nil
	}
	if err := checkRuns(ctx, r.Binary, r.Version); err != nil {
		return err
	}
	if err := release.Install(r.Binary, exe); err != nil {
		return fmt.Errorf("replacing %s: %v", exe, err)
	}
	fmt.Fprintf(env.Stdout, "swbctl %s → %s (%s; the previous one is %s.old)\n", core.Build, r.Version, exe, exe)
	if restartServer {
		if err := restartUnit(hostsvc.ServerUnit); err != nil {
			return err
		}
		fmt.Fprintf(env.Stdout, "restarted %s\n", hostsvc.ServerUnit)
	}
	return nil
}

func serverEntry(ctx context.Context, env *Env, args []string) error {
	if len(args) == 0 || args[0] != "update" {
		return usagef("usage: swbctl server update [--to VERSION|latest] [--from DIR] [--binary FILE] [--json]")
	}
	return serverUpdate(ctx, env, args[1:])
}

// serverWait is how long `server update` waits for the server to come back as the new version.
var serverWait = 90 * time.Second

func serverUpdate(ctx context.Context, env *Env, args []string) (err error) {
	asJSON, args, err := jsonFlags(args)
	if err != nil {
		return err
	}
	ev := &events{}
	say := func(format string, a ...any) { fmt.Fprintf(env.Stdout, format+"\n", a...) }
	if asJSON {
		ev.s = jsonui.NewStream(env.Stdout)
		say = func(format string, a ...any) { fmt.Fprintf(env.Stderr, format+"\n", a...) }
		ev.hello("server update")
		defer func() { err = ev.fail(err) }()
	}
	fs := flag.NewFlagSet("server update", flag.ContinueOnError)
	fs.SetOutput(io.Discard)
	to := fs.String("to", "", "")
	from := fs.String("from", "", "")
	binary := fs.String("binary", "", "")
	if pos := parse(fs, args); len(pos) > 0 || (*binary != "" && *from != "") {
		return usagef("usage: swbctl server update [--to VERSION|latest] [--from DIR] [--binary FILE] [--json]")
	}
	var w struct {
		Version   string `json:"version"`
		Arch      string `json:"arch"`
		Updatable bool   `json:"updatable"`
	}
	if err := call("GET", "/whoami", nil, &w); err != nil {
		return err
	}
	if !release.ValidArch(w.Arch) {
		return fmt.Errorf("the server at %s says its CPU is %q: there is no release for it", base, w.Arch)
	}
	if !w.Updatable {
		return fmt.Errorf("the server at %s (%s) can't replace its own binary (a package installed it, or it can't restart itself): update it on its computer", base, w.Version)
	}

	var bin, sigFile, version string
	if *binary != "" {
		// a build of your own: only a development server takes it (a release server wants a signature)
		bin, version = *binary, *to
		if version == "" || version == "latest" {
			if version, err = runVersion(ctx, bin); err != nil {
				return fmt.Errorf("%v: pass --to with the version %s says", err, bin)
			}
		}
	} else {
		explicit := *to != "" && *to != "latest"
		want := *to
		if want == "" {
			if want, err = ownRelease("--to"); err != nil {
				return err
			}
		}
		f, err := newFetcher(env, *from)
		if err != nil {
			return err
		}
		f.Progress = ev.progress("download")
		r, err := f.Get(ctx, want, w.Arch)
		if err != nil {
			return err
		}
		bin, sigFile, version = r.Binary, r.UpdateSig, r.Version
		if c, ok := release.Compare(version, w.Version); ok && c < 0 && !explicit {
			say("the server (%s) is newer than %s: nothing to do (--to %s installs it anyway)", w.Version, version, version)
			ev.emit("result", "version", w.Version, "previous", w.Version, "server", base, "changed", false)
			ev.emit("done")
			return nil
		}
	}
	if version == w.Version {
		say("the server at %s is %s already", base, version)
		ev.emit("result", "version", version, "previous", w.Version, "server", base, "changed", false)
		ev.emit("done")
		return nil
	}
	say("updating the server at %s: %s → %s (linux/%s)", base, w.Version, version, w.Arch)
	if err := upload("swbctl", bin, ev.progress("upload")); err != nil {
		return err
	}
	if sigFile != "" {
		if err := upload(release.UpdateSigName, sigFile, nil); err != nil {
			return err
		}
	}
	if err := call("POST", "/server/update", map[string]string{"version": version}, nil); err != nil {
		return err
	}
	if err := waitForVersion(ctx, version); err != nil {
		return err
	}
	say("the server at %s is %s now (the previous one is kept beside it as swbctl.old)", base, version)
	ev.emit("result", "version", version, "previous", w.Version, "server", base, "changed", true)
	ev.emit("done")
	return nil
}

// runVersion is a local file's `version` (it must run here).
func runVersion(ctx context.Context, bin string) (string, error) {
	ctx, cancel := context.WithTimeout(ctx, 15*time.Second)
	defer cancel()
	out, err := exec.CommandContext(ctx, bin, "version").Output()
	if err != nil {
		return "", fmt.Errorf("%s doesn't run here (%v)", bin, err)
	}
	return strings.TrimSpace(string(out)), nil
}

// upload PUTs a file to /server/update/<name>.
func upload(name, path string, progress func(done, total int64)) error {
	f, err := os.Open(path)
	if err != nil {
		return err
	}
	defer f.Close()
	fi, err := f.Stat()
	if err != nil {
		return err
	}
	var body io.Reader = f
	if progress != nil {
		body = &countingReader{r: f, total: fi.Size(), report: progress}
	}
	req, err := request("PUT", "/server/update/"+name, body)
	if err != nil {
		return err
	}
	req.ContentLength = fi.Size()
	req.Header.Set("Content-Type", "application/octet-stream")
	resp, err := send(httpClient, req)
	if err != nil {
		return fmt.Errorf("uploading %s: %v", name, err)
	}
	resp.Body.Close()
	if progress != nil {
		progress(fi.Size(), fi.Size())
	}
	return nil
}

type countingReader struct {
	r           io.Reader
	done, total int64
	last        time.Time
	report      func(done, total int64)
}

func (c *countingReader) Read(b []byte) (int, error) {
	n, err := c.r.Read(b)
	c.done += int64(n)
	if now := time.Now(); now.Sub(c.last) >= 200*time.Millisecond {
		c.last = now
		c.report(c.done, c.total)
	}
	return n, err
}

// waitForVersion polls /health once a second until the server answers as version.
func waitForVersion(ctx context.Context, version string) error {
	c := &http.Client{Timeout: 5 * time.Second}
	deadline := time.Now().Add(serverWait)
	last := ""
	for time.Now().Before(deadline) {
		select {
		case <-ctx.Done():
			return ctx.Err()
		case <-time.After(time.Second):
		}
		req, err := http.NewRequestWithContext(ctx, "GET", base+"/api/v1/health", nil)
		if err != nil {
			return err
		}
		req.Header.Set(api.ClientAPIHeader, strconv.Itoa(clientAPI))
		resp, err := c.Do(req)
		if err != nil {
			continue // restarting
		}
		var h struct {
			Version string `json:"version"`
		}
		_ = json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(&h)
		resp.Body.Close()
		if h.Version == version {
			return nil
		}
		last = h.Version
	}
	if last != "" {
		return fmt.Errorf("the server at %s still says %s after %s, not %s: see its log (journalctl --user -u %s)", base, last, serverWait, version, hostsvc.ServerUnit)
	}
	return fmt.Errorf("the server at %s didn't come back within %s: see its log (journalctl --user -u %s)", base, serverWait, hostsvc.ServerUnit)
}
