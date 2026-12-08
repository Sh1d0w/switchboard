package setup_test

import (
	"context"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"switchboard/internal/setup"
	"switchboard/internal/ui"
)

// A host key remembered for the first time (accept-new) is said on the connect step.
func TestNewHostKeyIsSaid(t *testing.T) {
	h := newHarness(t)
	h.sb.Switch(t, "new-host", "")
	h.sb.Scenario(t, happyServer)
	ev, err := h.run(setup.Options{Mode: "server", Target: "me@box", Network: "tailscale"}, nil)
	if err != nil {
		t.Fatalf("%v\n%s", err, h.sb.Logs())
	}
	w := stepWarnings(ev, "connect")
	if len(w) != 1 || !strings.Contains(w[0], "hadn't seen me@box before") || !strings.Contains(w[0], "Permanently added 'box' (ED25519)") ||
		!strings.Contains(w[0], "ssh-keygen -F me@box") {
		t.Fatalf("connect warnings %q", w)
	}
}

// A swbctl.sig left in the setup's folder there by an earlier run that stopped is gone before
// this run copies (or doesn't copy) its own.
func TestStaleCopiedSigRemoved(t *testing.T) {
	h := newHarness(t)
	h.sb.Switch(t, "nopasswd", "")
	h.sb.InstallDocker(t)
	h.deps.Releases.(*fakeReleases).sig = nil // (none sent this time)
	d := filepath.Join(h.sb.Remote, setup.RemoteDir)
	os.MkdirAll(d, 0o700)
	os.WriteFile(filepath.Join(d, "swbctl.sig"), []byte("left over\n"), 0o644)
	if _, err := h.run(setup.Options{Mode: "server", Target: "me@box", Network: "local"}, nil); err != nil {
		t.Fatalf("%v\n%s", err, h.sb.Logs())
	}
	if h.sb.Read(remoteSig) != "" {
		t.Fatal("the left-over swbctl.sig was installed")
	}
}

// Ctrl+C over SSH: what the script started there, in its own process group (setsid), is ended
// with a second connection; it doesn't run on.
func TestStopEndsTheRemoteRun(t *testing.T) {
	h := newHarness(t)
	h.sb.Scenario(t, `IFS= read -r pw
setsid sh -c 'echo $$ > "$HOME/.cache/switchboard-setup/run.pid"; echo $$ > "$SB_FAKE/detached.pid"; exec sleep 60 >/dev/null 2>&1' &
while [ ! -s "$HOME/.cache/switchboard-setup/run.pid" ]; do sleep 0.05; done
echo "@step os ok Linux, x86_64"
echo "@step docker run Docker"
wait
`)
	ctx, cancel := context.WithCancel(context.Background())
	h.ctx = ctx
	h.onEvent = cancelAt("docker", cancel)
	_, err := h.run(setup.Options{Mode: "server", Target: "me@box", Network: "tailscale"}, nil)
	if code(err) != ui.ExitInterrupted {
		t.Fatalf("exit %d", code(err))
	}
	if !strings.Contains(h.sb.Log("ssh"), setup.StopCommand) {
		t.Fatalf("no stop sent:\n%s", h.sb.Log("ssh"))
	}
	pid := strings.TrimSpace(h.sb.Read("fake/detached.pid"))
	for i := 0; ; i++ { // (the signal is sent; the process takes a moment to go)
		st, err := os.ReadFile("/proc/" + pid + "/stat")
		if err != nil || strings.Contains(string(st), ") Z") {
			break
		}
		if i > 100 {
			t.Fatalf("the remote run (%s) still runs", pid)
		}
		time.Sleep(20 * time.Millisecond)
	}
	if _, err := os.Stat(filepath.Join(h.sb.Remote, setup.RemoteDir, setup.RunPID)); err == nil {
		t.Fatal("run.pid was left")
	}
}
