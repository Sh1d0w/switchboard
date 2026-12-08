package tui

import (
	"context"
	"io"
	"testing"
	"time"

	"github.com/creack/pty"
	"golang.org/x/sys/unix"

	"switchboard/internal/ui"
)

// A bug in the view (a panic in the model): the terminal is given back as it was and Run
// returns an error, the stream still read to its end.
func TestPanicRestoresTheTerminal(t *testing.T) {
	ptmx, tty, err := pty.Open()
	if err != nil {
		t.Skipf("no pty: %v", err)
	}
	defer ptmx.Close()
	defer tty.Close()
	pty.Setsize(ptmx, &pty.Winsize{Cols: 80, Rows: 24})
	go io.Copy(io.Discard, ptmx)
	before, _ := unix.IoctlGetTermios(int(tty.Fd()), unix.TCGETS)
	events := make(chan ui.Event, 4)
	events <- ui.Event{Type: ui.EventPlan, Plan: []ui.PlanStep{{ID: "os", Title: "Checking the system"}}}
	events <- ui.Event{Type: ui.EventStep} // (no Step: the model dereferences nil)
	events <- ui.Event{Type: ui.EventDone}
	close(events)
	done := make(chan error, 1)
	go func() {
		done <- (&Renderer{In: tty, Out: tty}).Run(context.Background(), events, make(chan ui.Answer, 1))
	}()
	select {
	case err := <-done:
		if err == nil {
			t.Fatal("no error from a panic")
		}
	case <-time.After(10 * time.Second):
		t.Fatal("still running")
	}
	after, _ := unix.IoctlGetTermios(int(tty.Fd()), unix.TCGETS)
	if after.Lflag != before.Lflag || after.Iflag != before.Iflag {
		t.Fatalf("termios %#x/%#x, was %#x/%#x", after.Lflag, after.Iflag, before.Lflag, before.Iflag)
	}
}
