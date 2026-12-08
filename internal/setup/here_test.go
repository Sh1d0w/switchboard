package setup_test

import (
	"context"
	"errors"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"

	"switchboard/internal/setup"
	"switchboard/internal/ui"
)

// fakeHost is this computer for the light --here path: a home in a temp folder, a systemctl
// that records, and a server that starts answering when enabled.
type fakeHost struct {
	mu        sync.Mutex
	home, exe string
	calls     []string
	running   bool // something answers on 7777
	tools     map[string]bool
	docker    error
	installed string
	neverUp   bool
	oldUnit   string // switchboardd.service is "active" or (only) "enabled"
}

func (f *fakeHost) Home() string                { return f.home }
func (f *fakeHost) ConfigDir() string           { return filepath.Join(f.home, ".config") }
func (f *fakeHost) Executable() (string, error) { return f.exe, nil }
func (f *fakeHost) InstalledVersion(_ context.Context, p string) string {
	if _, err := os.Stat(p); err != nil {
		return ""
	}
	return f.installed
}
func (f *fakeHost) Systemctl(_ context.Context, args ...string) error {
	f.mu.Lock()
	defer f.mu.Unlock()
	f.calls = append(f.calls, strings.Join(args, " "))
	if args[0] == "is-active" || args[0] == "is-enabled" {
		if args[len(args)-1] == "switchboardd.service" && (f.oldUnit == "enabled" && args[0] == "is-enabled" || f.oldUnit == "active") {
			return nil
		}
		return errors.New("inactive")
	}
	if args[0] == "enable" && !f.neverUp {
		f.running = true
	}
	return nil
}
func (f *fakeHost) Health(context.Context) error {
	f.mu.Lock()
	defer f.mu.Unlock()
	if f.running {
		return nil
	}
	return errors.New("connection refused")
}
func (f *fakeHost) LookPath(n string) (string, error) {
	if f.tools[n] {
		return "/usr/bin/" + n, nil
	}
	return "", errors.New("not found")
}
func (f *fakeHost) DockerUsable(context.Context) error { return f.docker }

func newFakeHost(t *testing.T) *fakeHost {
	d := t.TempDir()
	exe := filepath.Join(d, "swbctl-build")
	os.WriteFile(exe, []byte("#!/bin/sh\necho 0.2.0\n"), 0o755)
	home := filepath.Join(d, "home")
	os.MkdirAll(home, 0o755)
	return &fakeHost{home: home, exe: exe, tools: map[string]bool{"docker": true, "git": true, "pacman": true}}
}

func runHere(t *testing.T, f *fakeHost, o setup.Options) ([]ui.Event, error) {
	h := newHarness(t)
	h.deps.Host = f
	h.deps.HealthWait = 2 * time.Second
	o.Mode, o.Here = "server", true
	return h.run(o, nil)
}

func TestHereLight(t *testing.T) {
	f := newFakeHost(t)
	f.tools["docker"] = false
	ev, err := runHere(t, f, setup.Options{})
	if err != nil {
		t.Fatal(err)
	}
	golden(t, "here", ev)
	bin, _ := os.ReadFile(filepath.Join(f.home, ".local/bin/swbctl"))
	if string(bin) != "#!/bin/sh\necho 0.2.0\n" {
		t.Fatalf("swbctl: %q", bin)
	}
	if fi, _ := os.Stat(filepath.Join(f.home, ".local/bin/swbctl")); fi.Mode().Perm() != 0o755 {
		t.Fatalf("mode %v", fi.Mode())
	}
	unit, _ := os.ReadFile(filepath.Join(f.home, ".config/systemd/user/switchboard.service"))
	if !strings.Contains(string(unit), "ExecStart=%h/.local/bin/swbctl serve -addr 127.0.0.1:7777 -network local\n") {
		t.Fatalf("unit:\n%s", unit)
	}
	if got := strings.Join(f.calls, "; "); got != "is-active --quiet switchboardd.service; is-enabled --quiet switchboardd.service; daemon-reload; enable --now switchboard.service" {
		t.Fatalf("systemctl: %s", got)
	}
	var check *ui.Step
	for _, e := range ev {
		if e.Type == ui.EventStep && e.Step.ID == "check" && e.Step.State == "ok" {
			check = e.Step
		}
	}
	if check == nil || len(check.Warnings) != 1 || !strings.Contains(check.Warnings[0], "sudo pacman -S docker") {
		t.Fatalf("check: %+v", check)
	}
}

// a second run: the same file, nothing replaced; the running service isn't restarted
func TestHereAgainAndDockerNotUsable(t *testing.T) {
	f := newFakeHost(t)
	f.docker = errors.New("permission denied")
	if _, err := runHere(t, f, setup.Options{}); err != nil {
		t.Fatal(err)
	}
	f.calls, f.installed = nil, "0.2.0"
	ev, err := runHere(t, f, setup.Options{Version: "0.2.0"})
	if err != nil {
		t.Fatal(err)
	}
	for _, c := range f.calls {
		if strings.HasPrefix(c, "restart") {
			t.Fatalf("restarted although nothing changed: %v", f.calls)
		}
	}
	warned := false
	for _, e := range ev {
		if e.Type == ui.EventStep && e.Step.ID == "check" && len(e.Step.Warnings) == 1 && strings.Contains(e.Step.Warnings[0], "usermod -aG docker") {
			warned = true
		}
	}
	if !warned {
		t.Fatal("no Docker access warning")
	}
}

// an older server (switchboardd.service, running or only enabled) or something else on 7777:
// refused, saying what it is and what to do; nothing changed
func TestHereSomethingElseOn7777(t *testing.T) {
	for _, c := range []struct {
		old     string
		running bool
	}{{"active", true}, {"enabled", false}, {"", true}} {
		f := newFakeHost(t)
		f.running, f.oldUnit = c.running, c.old
		ev, err := runHere(t, f, setup.Options{})
		msg := ev[len(ev)-1].Err.Message
		want := "Something else answers on 127.0.0.1:7777 (not a Switchboard service)"
		if c.old != "" {
			want = setup.OldServerMessage
		}
		if ui.Code(err) != ui.ExitFailed || msg != want && !strings.Contains(msg, want) {
			t.Fatalf("%s: %v %s", c.old, err, msg)
		}
		for _, call := range f.calls {
			if !strings.HasPrefix(call, "is-active") && !strings.HasPrefix(call, "is-enabled") {
				t.Fatalf("systemctl changed something: %v", f.calls)
			}
		}
	}
}

// the light path and setup-host.sh refuse an older server with the same words
func TestOldServerMessageMatchesTheScript(t *testing.T) {
	if !strings.Contains(string(setup.Script), `fail install "`+setup.OldServerMessage+`"`) {
		t.Fatal("setup-host.sh's refusal of switchboardd.service differs from setup.OldServerMessage")
	}
}

func TestHereNeverStarts(t *testing.T) {
	f := newFakeHost(t)
	f.neverUp = true
	ev, err := runHere(t, f, setup.Options{})
	if ui.Code(err) != ui.ExitFailed || !strings.Contains(ev[len(ev)-1].Err.Message, "journalctl --user -u switchboard") {
		t.Fatalf("%v %+v", err, ev[len(ev)-1].Err)
	}
}

// a newer swbctl already installed is kept
func TestHereKeepsNewer(t *testing.T) {
	f := newFakeHost(t)
	os.MkdirAll(filepath.Join(f.home, ".local/bin"), 0o755)
	os.WriteFile(filepath.Join(f.home, ".local/bin/swbctl"), []byte("newer"), 0o755)
	f.installed = "0.3.0"
	ev, err := runHere(t, f, setup.Options{Version: "0.2.0"})
	if err != nil {
		t.Fatal(err)
	}
	if b, _ := os.ReadFile(filepath.Join(f.home, ".local/bin/swbctl")); string(b) != "newer" {
		t.Fatal("replaced a newer swbctl")
	}
	for _, e := range ev {
		if e.Type == ui.EventStep && e.Step.ID == "install" && e.Step.State == "ok" && !strings.Contains(e.Step.Text, "0.3.0 (newer than this one, so kept)") {
			t.Fatalf("%q", e.Step.Text)
		}
	}
}
