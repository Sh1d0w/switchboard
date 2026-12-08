package cli

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strings"
)

// Secrets (provider keys, connected tools' keys, project secrets) never need to be on the
// command line, where they land in the shell's history and in the process list: they're asked
// for without echo on a terminal, or read as one line from stdin (--key-stdin). A secret given
// as a flag still works, for scripts, with a warning.

var (
	secretIn  io.Reader = os.Stdin
	secretOut io.Writer = os.Stderr
	// stdinTerminal says whether stdin is a terminal to ask on (tests change it).
	stdinTerminal = func() bool { return isTerminal(os.Stdin) }
	// readHidden reads one line from the terminal without echo (tests change it).
	readHidden = func() (string, error) { return readNoEcho(os.Stdin) }
)

// argvWarning is the stderr line for a secret given on the command line (as flag, or as an
// argument when flag is "--value").
func argvWarning(flag string) {
	what := flag
	if flag == "--value" {
		what = "a value on the command line"
	}
	fmt.Fprintf(secretOut, "warning: %s puts the secret in your shell history and the process list; leave it out to be asked, or pass %s-stdin\n", what, flag)
}

// readLine reads one line of stdin, without its line ending.
func readLine(r io.Reader) (string, error) {
	line, err := bufio.NewReader(r).ReadString('\n')
	if err != nil && !(errors.Is(err, io.EOF) && line != "") {
		if errors.Is(err, io.EOF) {
			return "", errors.New("nothing on stdin")
		}
		return "", err
	}
	return strings.TrimRight(line, "\r\n"), nil
}

// secretArg resolves a secret from its flag (given: warned), its -stdin flag, or a prompt
// without echo when stdin is a terminal. asked is false when there was no way to get it (no
// flag, no terminal): the caller decides whether that's fine.
func secretArg(flagName, flagValue string, fromStdin bool, prompt string) (value string, asked bool, err error) {
	switch {
	case flagValue != "" && fromStdin:
		return "", false, usagef("give %s or %s-stdin, not both", flagName, flagName)
	case flagValue != "":
		argvWarning(flagName)
		return flagValue, true, nil
	case fromStdin:
		v, err := readLine(secretIn)
		return v, true, err
	case stdinTerminal():
		fmt.Fprint(secretOut, prompt)
		v, err := readHidden()
		fmt.Fprintln(secretOut)
		return strings.TrimSpace(v), true, err
	}
	return "", false, nil
}
