package setup

import (
	"strings"
	"unicode/utf8"
)

// Clean makes text that came from another computer or program (the script's progress lines,
// its stderr, ssh's messages, a tailnet peer's name) safe to put on a terminal: tab, CR and LF
// become a space; every other C0 control, DEL, C1 control and invalid UTF-8 byte goes. So no
// escape sequence (ESC, CSI, an OSC 52 clipboard write, a window title) ever reaches a view:
// it is done once, here, where such text enters the setup.
func Clean(s string) string {
	return strings.Map(func(r rune) rune {
		switch {
		case r == '\t' || r == '\n' || r == '\r':
			return ' '
		case r < 0x20 || r == 0x7f || r >= 0x80 && r <= 0x9f || r == utf8.RuneError:
			return -1
		}
		return r
	}, s)
}
