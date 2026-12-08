package jsonui

import (
	"bytes"
	"context"
	"io"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"switchboard/internal/ui"
)

// Every transcript decodes and is written back byte for byte.
func TestRoundTrip(t *testing.T) {
	files, _ := filepath.Glob("../../setup/testdata/protocol/v1/*.ndjson")
	if len(files) < 5 {
		t.Fatalf("%d transcripts", len(files))
	}
	for _, f := range files {
		b, _ := os.ReadFile(f)
		events, err := Decode(bytes.NewReader(b))
		if err != nil {
			t.Fatal(err)
		}
		if events[0].Type != ui.EventHello || events[0].Hello.Schema != 1 {
			t.Fatalf("%s: the first line isn't the hello", f)
		}
		var out bytes.Buffer
		ch := make(chan ui.Event, len(events))
		for _, e := range events {
			ch <- e
		}
		close(ch)
		(&Renderer{Out: &out}).Run(context.Background(), ch, make(chan ui.Answer, 8))
		if !bytes.Equal(out.Bytes(), b) {
			t.Fatalf("%s doesn't round-trip:\n%s\n%s", f, out.String(), b)
		}
	}
}

// Answers on stdin: the secrets line (token and server) and a sudo line, decoded into bytes
// (escapes included); a sign line answers "sign it from here"; unknown lines are ignored; a
// need nothing on stdin can answer is "none" at once; stdin's end answers a waiting sudo
// "none".
func TestAnswersFromStdin(t *testing.T) {
	pr, pw := io.Pipe()
	r := &Renderer{Out: io.Discard, In: pr}
	ch := make(chan ui.Event, 8)
	answers := make(chan ui.Answer, 8)
	done := make(chan struct{})
	go func() { r.Run(context.Background(), ch, answers); close(done) }()
	need := func(id string, kind ui.PromptKind) {
		p := ui.NewPrompt(id, "--x", kind, id)
		ch <- ui.Event{Type: ui.EventNeed, Need: &p}
	}
	next := func() ui.Answer {
		select {
		case a := <-answers:
			return a
		case <-time.After(3 * time.Second):
			t.Fatal("no answer")
		}
		return ui.Answer{}
	}
	need("network", ui.KindSelect)
	if a := next(); !a.None || a.ID != "network" {
		t.Fatalf("network: %+v", a)
	}
	need("server", ui.KindText)
	pw.Write([]byte(`{"type":"what-is-this","x":1}` + "\n" + `{"type":"secrets","machine_token":"sbm_\u0041b\"c","server_url":"https://box.ts.net","plain_ok":true}` + "\n"))
	if a := next(); a.Value != "https://box.ts.net" || !a.PlainOK {
		t.Fatalf("server: %+v", a)
	}
	need("token", ui.KindSecret)
	if a := next(); string(a.Secret) != `sbm_Ab"c` {
		t.Fatalf("token: %q", a.Secret)
	}
	need("sudo", ui.KindSecret)
	pw.Write([]byte(`{"type":"sudo","password":"p\u00e4ss\\word"}` + "\n"))
	if a := next(); string(a.Secret) != `päss\word` {
		t.Fatalf("sudo: %q", a.Secret)
	}
	pw.Write([]byte(`{"type":"sign"}` + "\n"))
	if a := next(); a.ID != "sign" || a.Value != "yes" {
		t.Fatalf("sign: %+v", a)
	}
	need("sudo", ui.KindSecret)
	pw.Close()
	if a := next(); !a.None {
		t.Fatalf("sudo after EOF: %+v", a)
	}
	close(ch)
	<-done
}

func TestNeedLine(t *testing.T) {
	p := ui.NewPrompt("network", "--network", ui.KindSelect, "Who should be able to reach it?")
	p.Options = []ui.Option{{Value: "tailscale", Label: "Tailscale", Help: "Your devices <only>."}}
	p.Default = "tailscale"
	var out bytes.Buffer
	ch := make(chan ui.Event, 1)
	ch <- ui.Event{Type: ui.EventNeed, Need: &p}
	close(ch)
	(&Renderer{Out: &out}).Run(context.Background(), ch, make(chan ui.Answer, 1))
	want := `{"type":"need","what":"network","flag":"--network","kind":"select","title":"Who should be able to reach it?","options":[{"value":"tailscale","label":"Tailscale","help":"Your devices <only>."}],"default":"tailscale"}` + "\n"
	if out.String() != want {
		t.Fatalf("%s", out.String())
	}
	if strings.Count(out.String(), "\n") != 1 {
		t.Fatal("not one line")
	}
}
