package core

import (
	"os"
	"strings"
	"testing"

	"switchboard/internal/store"
)

// SB_PLAN_RENDER=in.md:out.html writes the page for a plan (for looking at it in a browser).
func TestPlanPageRender(t *testing.T) {
	io := os.Getenv("SB_PLAN_RENDER")
	if io == "" {
		t.Skip("SB_PLAN_RENDER not set")
	}
	in, out, _ := strings.Cut(io, ":")
	b, err := os.ReadFile(in)
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(out, []byte(PlanPage("Plan", string(b))), 0o644); err != nil {
		t.Fatal(err)
	}
}

func TestPlanPageEscapes(t *testing.T) {
	p := PlanPage("a</title><script>x()</script>", "# T\n\n</script><script>alert(1)</script>")
	if strings.Count(p, "<script") != 2 || !strings.Contains(p, `\u003c/script\u003e\u003cscript\u003ealert`) || strings.Contains(p, "<title>a</title>") {
		t.Fatalf("the plan broke out of its frame:\n%s", p[:300])
	}
}

// SB_CANVAS_RENDER=in.html:out.html checks a canvas source and writes its page.
func TestCanvasPageRender(t *testing.T) {
	io := os.Getenv("SB_CANVAS_RENDER")
	if io == "" {
		t.Skip("SB_CANVAS_RENDER not set")
	}
	in, out, _ := strings.Cut(io, ":")
	b, err := os.ReadFile(in)
	if err != nil {
		t.Fatal(err)
	}
	if p := checkCanvas(string(b)); p != "" {
		t.Fatalf("check: %s", p)
	}
	if err := os.WriteFile(out, []byte(expandCanvas(string(b))), 0o644); err != nil {
		t.Fatal(err)
	}
}

// The format's own example passes the checks; a wall of text doesn't, and is sent back once per
// chat: sent again as it is, it's saved.
func TestPlanGate(t *testing.T) {
	_, ex, _ := strings.Cut(systemSkills["plan-format"].Body, "````markdown\n")
	ex, _, _ = strings.Cut(ex, "\n````")
	if p := planProblems(ex); len(p) != 0 {
		t.Errorf("the plan-format example fails the checks: %v", p)
	}
	wall := "# Plan\n\n## Background\n\n" + strings.Repeat("This is a long sentence about the plan. ", 20) + "\n\n" + strings.Repeat("More of the same, in a second paragraph. ", 20) + "\n\n" + strings.Repeat("And a third one, as long. ", 25) + "\n"
	if p := planProblems("# Steps\nAdd rate limiting."); len(p) != 0 {
		t.Errorf("a short plan: %v", p)
	}
	if p := planProblems("# Steps\n<div>x</div>"); len(p) != 1 {
		t.Errorf("a short plan with HTML: %v", p)
	}
	p := planProblems(wall)
	if len(p) != 3 {
		t.Errorf("a wall of text: %v", p)
	}
	e := newTestEngine(t)
	th := &store.Thread{ID: "th_plan"}
	if _, err := e.shapeArtifact(th, "plan", wall, ""); err == nil || !strings.Contains(err.Error(), "## Summary") {
		t.Fatalf("first wall of text: %v", err)
	}
	if got, err := e.shapeArtifact(th, "plan", wall, ""); err != nil || got != wall {
		t.Fatalf("sent again: %v", err)
	}
	if _, err := e.shapeArtifact(th, "plan", wall, ""); err == nil {
		t.Fatal("a later plan isn't checked again")
	}
	if _, err := e.shapeArtifact(th, "plan", ex, ""); err != nil {
		t.Fatalf("a good plan: %v", err)
	}
	if _, err := e.shapeArtifact(th, "markdown", "", ""); err == nil {
		t.Fatal("empty content saved")
	}
}

// A canvas source is checked, built into its page, read back as its source (the built CSS as a
// placeholder) and updated with the placeholder kept.
func TestCanvasRoundTrip(t *testing.T) {
	css := ".card{color:red}" + strings.Repeat("/* pad */", 1000) + " .x::after{content:'</script>'}"
	src := `<!doctype html><html><head><meta name="switchboard-canvas" content="1"><title>T &amp; U</title>
<style id="design">` + css + `</style></head><body>
<section class="artboard" data-artboard="A" data-title="A · One" data-group="Current"><div class="card" data-region="A1" data-label="Card">Hi<img alt="logo" src="data:image/png;base64,` + strings.Repeat("QUJD", 300) + `"></div></section>
<section class="artboard" data-artboard="B" data-title="B · Two" data-width="390" data-group="Proposed"><div data-region="B1" data-label="Card">Yo</div></section>
</body></html>`
	e := newTestEngine(t)
	th := &store.Thread{ID: "th_canvas"}
	page, err := e.shapeArtifact(th, "html", src, "")
	if err != nil {
		t.Fatal(err)
	}
	if strings.Contains(page, "content:'</script>'") {
		t.Error("the design CSS can end its <script type=text/css>")
	}
	back := compactCanvas(page)
	if !strings.Contains(back, "data-kept") || strings.Contains(back, "/* pad */") || strings.Contains(back, "QUJDQUJD") || !strings.Contains(back, "data:kept/") {
		t.Errorf("read back with the whole CSS: %d bytes", len(back))
	}
	if !strings.Contains(back, `data-region="A1"`) || !strings.Contains(back, `data-width="390"`) || !strings.Contains(back, `data-group="Proposed"`) {
		t.Errorf("read back without the artboards:\n%s", back)
	}
	edited := strings.Replace(back, ">Hi<", ">Hello<", 1)
	page2, err := e.shapeArtifact(th, "html", edited, page)
	if err != nil {
		t.Fatal(err)
	}
	if pageDesign(page2) != pageDesign(page) || pageDesign(page) != css {
		t.Error("the kept CSS changed")
	}
	if !strings.Contains(page2, ">Hello<") || !strings.Contains(page2, strings.Repeat("QUJD", 300)) {
		t.Error("the edit or the image was lost")
	}
	if _, err := e.shapeArtifact(th, "html", edited, ""); err == nil {
		t.Error("a placeholder with nothing before it was saved")
	}
	for bad, want := range map[string]string{
		strings.Replace(src, `data-region="B1" data-label="Card"`, `data-region="A1" data-label="Card"`, 1): "start it with B",
		strings.Replace(src, `data-label="Card">Hi`, `>Hi`, 1):                                              "no data-label",
		strings.Replace(src, `>Hi<`, `><img src="https://x.test/a.png"><`, 1):                               "network",
		strings.Replace(src, `>Hi<`, `><script>1</script><`, 1):                                             "<script>",
		strings.Replace(src, `>Hi<`, `>Lorem ipsum dolor<`, 1):                                              "lorem",
		strings.Replace(src, `>Hi<`, `><img data-asset="logo.svg" alt=""><`, 1):                             "design_kit",
		strings.Replace(src, `data-artboard="B"`, `data-artboard="A"`, 1):                                   "two artboards",
	} {
		if p := checkCanvas(bad); !strings.Contains(p, want) {
			t.Errorf("want %q, got %q", want, p)
		}
	}
}

// SB_SHAPE=kind:in:out[:prev] runs an artifact's content through the server's checks and writes
// what would be stored, or "ERROR: why" (for the eval harnesses; the plan's send-back-once is
// theirs to keep).
func TestShapeCLI(t *testing.T) {
	spec := os.Getenv("SB_SHAPE")
	if spec == "" {
		t.Skip("SB_SHAPE not set")
	}
	f := strings.SplitN(spec, ":", 4)
	if len(f) < 3 {
		t.Fatal("SB_SHAPE=kind:in:out[:prev]")
	}
	b, err := os.ReadFile(f[1])
	if err != nil {
		t.Fatal(err)
	}
	prev := ""
	if len(f) == 4 {
		p, err := os.ReadFile(f[3])
		if err != nil {
			t.Fatal(err)
		}
		prev = string(p)
	}
	e := newTestEngine(t)
	out, err := e.shapeArtifact(&store.Thread{ID: "th_cli"}, f[0], string(b), prev)
	if err != nil {
		out = "ERROR: " + err.Error()
	}
	if err := os.WriteFile(f[2], []byte(out), 0o644); err != nil {
		t.Fatal(err)
	}
}

// The desktop's canvas tests drive a page the server built (clients/desktop/tests/
// server-canvas.html) from testdata/canvas-fernwood.html: it must be what expandCanvas makes
// today. SB_UPDATE_FIXTURES=1 writes it again.
func TestDesktopCanvasFixture(t *testing.T) {
	src, err := os.ReadFile("testdata/canvas-fernwood.html")
	if err != nil {
		t.Fatal(err)
	}
	if p := checkCanvas(string(src)); p != "" {
		t.Fatalf("the fixture's source fails the check: %s", p)
	}
	page := expandCanvas(string(src))
	const fixture = "../../clients/desktop/tests/server-canvas.html"
	if os.Getenv("SB_UPDATE_FIXTURES") != "" {
		if err := os.WriteFile(fixture, []byte(page), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	if got, err := os.ReadFile(fixture); err != nil || string(got) != page {
		t.Fatalf("%s is out of date with expandCanvas: run this test with SB_UPDATE_FIXTURES=1 (%v)", fixture, err)
	}
}
