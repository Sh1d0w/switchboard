package cli

import (
	"errors"
	"fmt"
	"os"
	"os/signal"
	"syscall"

	"switchboard/internal/ui"
)

func isTerminal(f *os.File) bool { return ui.IsTerminal(f) }

// readNoEcho reads one line from the terminal f with echo off (ui.NoEcho, the setup's too),
// and turns echo back on after, also when a signal ends swbctl meanwhile (Ctrl+C: exit 130;
// SIGTERM, SIGQUIT, SIGHUP: 128 + the signal).
func readNoEcho(f *os.File) (string, error) {
	b, err := readNoEchoBytes(f)
	s := string(b)
	ui.Zero(b)
	return s, err
}

// readNoEchoBytes is readNoEcho into bytes only (a secret the caller zeroes).
func readNoEchoBytes(f *os.File) ([]byte, error) {
	restore, err := ui.NoEcho(f)
	if err != nil {
		return nil, err
	}
	sig := make(chan os.Signal, 1)
	signal.Notify(sig, os.Interrupt, syscall.SIGTERM, syscall.SIGQUIT, syscall.SIGHUP)
	done := make(chan struct{})
	go func() {
		select {
		case s := <-sig:
			restore()
			fmt.Fprintln(secretOut)
			code := 130
			if n, ok := s.(syscall.Signal); ok {
				code = 128 + int(n)
			}
			os.Exit(code)
		case <-done:
		}
	}()
	defer func() { close(done); signal.Stop(sig); restore() }()
	var buf []byte
	b := make([]byte, 1)
	for {
		n, err := f.Read(b)
		if n == 1 {
			if b[0] == '\n' || b[0] == '\r' {
				return buf, nil
			}
			buf = append(buf, b[0])
		}
		if err != nil {
			if len(buf) > 0 {
				return buf, nil
			}
			return nil, errors.New("no answer")
		}
	}
}
