package setup_test

import (
	"fmt"
	"strings"
	"testing"

	"switchboard/internal/setup"
	"switchboard/internal/ui"
)

// What the other computer prints never puts an escape sequence on this terminal: an OSC 52
// clipboard write, a window title, CSI colours (7- and 8-bit), a bell.
const (
	osc52 = "\x1b]52;c;ZWNobyBwd25lZA==\x07"
	title = "\x1b]0;you have been owned\x1b\\"
	csi   = "\x1b[31m\u009b2J\x07\x7f"
)

func hasControl(s string) bool {
	return strings.ContainsFunc(s, func(r rune) bool { return r < 0x20 || r == 0x7f || r >= 0x80 && r <= 0x9f })
}

func TestCleanAndParseLine(t *testing.T) {
	if got := setup.Clean("a" + osc52 + "b\tc" + title + csi + "\xff"); hasControl(got) || got != "a]52;c;ZWNobyBwd25lZA==b c]0;you have been owned\\[31m2J" {
		t.Fatalf("Clean: %q", got)
	}
	l := setup.ParseLine("@step docker ok Installed"+osc52+" Docker"+title, "")
	if l.Kind != "step" || hasControl(l.Text) || !strings.HasPrefix(l.Text, "Installed]52;") {
		t.Fatalf("%+v", l)
	}
	for _, line := range []string{
		"@auth https://login.tailscale.com/a/1" + osc52,
		"@auth https://login.tailscale.com/a/\x1b[2J",
		"@result url=http://x" + title,
	} {
		if l := setup.ParseLine(line, "https://hs.example.com"); l.Kind != "" {
			t.Errorf("%q parsed as %+v", line, l)
		}
	}
	if l := setup.ParseLine("@auth https://hs.example.com/register/x\x1b]0;t\x07", "https://hs.example.com"); l.Kind != "" {
		t.Errorf("a Headscale link with an escape: %+v", l)
	}
}

// The engine end to end: escapes in step texts, in the script's stderr and in its failure
// reach no event.
func TestNoEscapeReachesAnEvent(t *testing.T) {
	h := newHarness(t)
	h.sb.Scenario(t, fmt.Sprintf(`IFS= read -r pw
printf '@step os ok Linux%s\n'
printf '@step docker run Docker%s\n'
printf 'stderr %s\n' >&2
exit 1
`, strings.ReplaceAll(osc52, "\x07", `\007`), strings.ReplaceAll(title, `\`, `\\`), csi))
	ev, err := h.run(setup.Options{Mode: "server", Target: "me@box", Network: "tailscale"}, nil)
	if code(err) != ui.ExitFailed {
		t.Fatalf("exit %d", code(err))
	}
	for _, e := range ev {
		if s := fmt.Sprintf("%+v %+v %+v %+v", e.Step, e.Err, e.Sign, e.Need); hasControl(s) {
			t.Fatalf("a control character in %s", s)
		}
	}
	if m := ev[len(ev)-1].Err.Message; !strings.Contains(m, "stderr") {
		t.Fatalf("message %q", m)
	}
}
