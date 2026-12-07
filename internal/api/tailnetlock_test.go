package api

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// helperBlock is the Tailscale-state helpers of a script (from their comment to wait_until).
func helperBlock(t *testing.T, file string) string {
	t.Helper()
	b, err := os.ReadFile(file)
	if err != nil {
		t.Fatal(err)
	}
	s := string(b)
	i := strings.Index(s, "# Tailscale's states after signing in")
	j := strings.Index(s, "wait_until() {")
	if i < 0 || j < i {
		t.Fatalf("%s: no Tailscale-state helpers", file)
	}
	return s[i : j+strings.Index(s[j:], "\n")+1]
}

// A computer signed into a tailnet with Tailnet Lock (or device approval) on isn't on it until
// a signing device signs it (an admin approves it): setup-host.sh waits for that, shows what to
// run on a signing device, and gives up after its tries. (The machine installer has no wait: a
// computer held back can't download it.)
func TestTailnetLockWait(t *testing.T) {
	block := helperBlock(t, "../../scripts/setup-host.sh")
	dir := t.TempDir()
	fns := filepath.Join(dir, "fns.sh")
	if err := os.WriteFile(fns, []byte(block), 0o644); err != nil {
		t.Fatal(err)
	}
	nk, tl := strings.Repeat("ab", 32), strings.Repeat("cd", 32)
	// a fake tailscale: locked out (and awaiting approval) for the first $SIGN_AFTER looks at
	// each (counted apart)
	fake := `#!/bin/sh
c="$COUNT.$1"; n=$(cat "$c" 2>/dev/null || echo 0); n=$((n + 1)); echo "$n" > "$c"
case "$1 $2" in
  "lock status")
    [ "$MODE" = old ] && { echo "unknown subcommand: lock" >&2; exit 1; }
    signed=false; [ "$n" -gt "$SIGN_AFTER" ] && signed=true
    printf '{\n  "SchemaVersion": "1",\n  "Enabled": %s,\n  "PublicKey": "tlpub:` + tl + `",\n  "NodeKey": "nodekey:` + nk + `",\n  "NodeKeySigned": %s,\n  "VisiblePeers": [{"NodeKey": "nodekey:` + strings.Repeat("ee", 32) + `", "PublicKey": "tlpub:` + strings.Repeat("ff", 34) + `"}]\n}\n' "$ENABLED" "$signed" ;;
  "status --peers=false")
    state=NeedsMachineAuth; [ "$n" -gt "$SIGN_AFTER" ] && state=Running
    printf '{\n  "BackendState": "%s"\n}\n' "$state" ;;
esac
`
	bin := filepath.Join(dir, "bin")
	if err := os.MkdirAll(bin, 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(bin, "tailscale"), []byte(fake), 0o755); err != nil {
		t.Fatal(err)
	}
	run := func(script string, env ...string) string {
		t.Helper()
		for _, k := range []string{"lock", "status"} {
			_ = os.Remove(filepath.Join(dir, "count."+k))
		}
		cmd := exec.Command("sh", "-c", "set -eu; . "+fns+"; sleep() { :; }; "+script)
		cmd.Env = append(os.Environ(), append([]string{"PATH=" + bin + ":" + os.Getenv("PATH"), "COUNT=" + filepath.Join(dir, "count"), "ENABLED=true", "SIGN_AFTER=3", "MODE="}, env...)...)
		out, err := cmd.CombinedOutput()
		if err != nil {
			t.Fatalf("%s: %v: %s", script, err, out)
		}
		return strings.TrimSpace(string(out))
	}

	// the script's own wait, as it runs after the sign-in: the app's @sign line, then on
	b, err := os.ReadFile("../../scripts/setup-host.sh")
	if err != nil {
		t.Fatal(err)
	}
	script := string(b)
	i, j := strings.Index(script, "  if needs_approval; then"), strings.Index(script, `  NAME="$(tailscale status`)
	if i < 0 || j < i {
		t.Fatal("setup-host.sh: no wait after the sign-in")
	}
	wait := `step() { printf '@step %s %s %s\n' "$1" "$2" "$3"; }; fail() { step "$1" fail "$2"; exit 1; }; NET=tailscale; ` + script[i:j] + ` echo on`
	want := "@step tailscale run Waiting for an admin to approve this computer in Tailscale's admin console (Machines)\n" +
		"@step tailscale run Tailnet Lock is on: waiting for one of your signing devices to sign this computer\n" +
		"@sign nodekey:" + nk + " tlpub:" + tl + "\non"
	if got := run(wait, "SIGN_AFTER=4"); got != want {
		t.Errorf("the script's wait:\n%s\nwant:\n%s", got, want)
	}
	if got := run(wait, "ENABLED=false", "SIGN_AFTER=0"); got != "on" {
		t.Errorf("an open tailnet: %q", got)
	}

	if got := run(`sign_command`); got != "nodekey:"+nk+" tlpub:"+tl {
		t.Errorf("sign command: %q", got)
	}
	if got := run(`wait_until 10 locked_out && echo signed`); got != "signed" {
		t.Errorf("waiting to be signed: %q", got)
	}
	if got := run(`wait_until 10 needs_approval && echo approved`); got != "approved" {
		t.Errorf("waiting for approval: %q", got)
	}
	if got := run(`wait_until 2 locked_out || echo gave up`); got != "gave up" {
		t.Errorf("never signed: %q", got)
	}
	if got := run(`locked_out && echo locked || echo free`, "ENABLED=false"); got != "free" {
		t.Errorf("Tailnet Lock off: %q", got)
	}
	if got := run(`locked_out && echo locked || echo free; s="$(sign_command)"; echo "[$s]"`, "MODE=old"); got != "free\n[]" {
		t.Errorf("a Tailscale without lock (or Headscale): %q", got)
	}
}
