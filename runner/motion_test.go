package runner

import (
	"encoding/json"
	"fmt"
	"image/png"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// switchboard_motion (motion/): the music's analysis on click tracks of known tempo (the beats
// within 30 ms, the bar's first beat found, a double-time track read at its slower tempo); a
// composition fitted to a track and its stills; a composition that flashes white on every beat,
// rendered with its sound, whose flashes land on the beats heard in the MP4 itself (the analysis,
// the renderer and the mux agree); clear errors for a broken composition. In the chat image
// (Chromium, ffmpeg); elsewhere it skips.
func TestMotion(t *testing.T) {
	if _, err := os.Stat("/.dockerenv"); err != nil && os.Getenv("SB_TEST_RECORD") == "" {
		t.Skip("runs in a container (the chat image) or with SB_TEST_RECORD=1")
	}
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	for _, tool := range []string{"ffmpeg", "ffprobe", "chromium"} {
		if _, err := exec.LookPath(tool); err != nil {
			t.Skipf("%s is not installed (it is in the chat image)", tool)
		}
	}
	work := t.TempDir()
	// click tracks: a kick on every beat from 0.5 s, the bar's first beat louder, a hat between
	click := func(name string, bpm float64, secs int) string {
		p := 60 / bpm
		f := filepath.Join(work, name)
		expr := fmt.Sprintf("0.8*gte(t,0.5)*sin(2*PI*(50+80*exp(-30*mod(t-0.5,%[1]f)))*mod(t-0.5,%[1]f))*exp(-22*mod(t-0.5,%[1]f))*(0.6+0.4*eq(mod(floor((t-0.5)/%[1]f),4),0))"+
			"+0.1*gte(t,0.5)*(random(0)-0.5)*exp(-90*mod(t-0.5+%[1]f/2,%[1]f))", p)
		out, err := exec.Command("ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "aevalsrc='"+expr+"':s=22050:d="+fmt.Sprint(secs), f).CombinedOutput()
		if err != nil {
			t.Fatalf("click track: %v %s", err, out)
		}
		return f
	}
	c120 := click("c120.wav", 120, 12)
	c174 := click("c174.wav", 174, 12)
	comp := func(name, src string) {
		d := filepath.Join(work, ".scratch", "motion", name)
		os.MkdirAll(d, 0o755)
		os.WriteFile(filepath.Join(d, "video.js"), []byte(src), 0o644)
	}
	comp("flash", `export default {
  size: "360x640", fps: 30, audio: { src: "`+c120+`" }, theme: "mono", beat: false, background: { type: "solid" },
  scenes: [{ layout: "html", from: "start", html: '<div id="f" style="position:absolute;inset:0;background:#fff"></div>',
    update: (h) => { h.$("#f").style.opacity = h.beat(0.05) > 0.5 ? "1" : "0"; } }],
};`)
	// a clip, red for a second then black, a white square at (480, 40) all along: two scenes cut
	// from it by trim, the second with the clip whole in the frame and the square highlighted
	clip := filepath.Join(work, "clip.mp4")
	if out, err := exec.Command("ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
		"-f", "lavfi", "-i", "color=c=red:s=640x360:d=1:r=30", "-f", "lavfi", "-i", "color=c=black:s=640x360:d=1:r=30",
		"-filter_complex", "[0][1]concat=n=2:v=1,drawbox=x=480:y=40:w=80:h=80:color=white:t=fill,format=yuv420p",
		"-c:v", "libx264", clip).CombinedOutput(); err != nil {
		t.Fatalf("clip: %v %s", err, out)
	}
	if out, err := exec.Command("ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "color=c=red:s=64x64", "-frames:v", "1", filepath.Join(work, "clip-red.png")).CombinedOutput(); err != nil {
		t.Fatalf("picture: %v %s", err, out)
	}
	comp("clips", `export default {
  size: "360x640", duration: 6, theme: "mono", beat: false, background: { type: "solid" },
  scenes: [
    { layout: "video", from: 0, to: 2, src: "`+clip+`", trim: [0, 1], transition: "cut" },
    { layout: "video", from: 2, to: 4, src: "`+clip+`", trim: [1, 2], fit: "contain", transition: "cut",
      annotations: [{ type: "highlight", x: 480, y: 40, w: 80, h: 80, color: "#00ff00", at: "+0.2s" }] },
    { layout: "video", from: 4, to: 6, src: "`+clip+`", trim: [1, 2], device: "browser", url: "example.com", crop: { x: 400, y: 0, w: 240, h: 160 }, title: "A *title*", transition: "cut" },
  ],
};`)
	// what the review found: a loop in the page, every 0, a % in a path, an exit in the composition,
	// and a render that failed then was fixed
	comp("loop", `export default { size: "360x640", duration: 2, beat: false, scenes: [{ layout: "html", html: "<div></div>", update: () => { for (;;) {} } }] };`)
	comp("every0", `export default { size: "360x640", duration: 2, beat: false, scenes: [{ layout: "words", words: ["A", "B"], every: 0 }] };`)
	comp("percent", `export default { size: "360x640", duration: 2, beat: false, scenes: [{ layout: "image", src: "/work/100%.png" }] };`)
	comp("exit", `if (typeof process !== "undefined") process.exit(3);
export default { size: "360x640", duration: 2, scenes: [{ layout: "title", title: "x" }] };`)
	comp("later", `export default { size: "360x640", duration: 1.5, beat: false, scenes: [{ layout: "image", src: "/work/later.png" }] };`)
	comp("bad", `export default { size: "wide", duration: 4, scenes: [{ layout: "nope", title: "x" }] };`)
	comp("syntax", `export default { size: "wide", scenes: [ { layout: "title", title: "x" ];`)
	script := `
import { analyze } from "./motion/audio.ts";
import { motion } from "./motion/tool.ts";
import { activity } from "./record.ts";
import fs from "node:fs";
const out = {};
for (const [k, f] of [["c120", "` + c120 + `"], ["c174", "` + c174 + `"]]) {
  const a = await analyze(f);
  out[k] = { bpm: a.bpm, beats: a.beats, downbeats: a.downbeats };
}
const an = await motion({ action: "analyze", audio: "c120.wav" });
out.analyze = { text: an.text, isError: an.isError };
const nw = await motion({ action: "new", name: "song", audio: "c120.wav", title: "Click Track", lines: ["ONE TWO THREE", "FOUR"] });
out.new = { text: nw.text, isError: nw.isError };
const st = await motion({ action: "stills", name: "song", times: ["bar 2", "drop", 3.5] });
out.stills = { text: st.text, isError: st.isError, image: !!st.image };
out.clips = await motion({ action: "stills", name: "clips", times: [1, 3.5, 5.5] });
out.loop = await motion({ action: "stills", name: "loop" });
out.every0 = await motion({ action: "stills", name: "every0" });
out.percent = await motion({ action: "stills", name: "percent" });
out.exit = await motion({ action: "stills", name: "exit" });
out.later1 = await motion({ action: "render", name: "later" });
fs.copyFileSync(process.env.SB_WORK_DIR + "/clip-red.png", process.env.SB_WORK_DIR + "/later.png");
out.later2 = await motion({ action: "render", name: "later" });
out.bad = await motion({ action: "stills", name: "bad" });
out.syntax = await motion({ action: "stills", name: "syntax" });
out.nothing = await motion({ action: "render", name: "none" });
out.placeholder = await motion({ action: "render", name: "song" });
const r = await motion({ action: "render", name: "flash" });
out.render = { text: r.text, isError: r.isError, image: !!r.image };
const mp4 = process.env.SB_WORK_DIR + "/.scratch/motion/flash/out/flash.mp4";
// the beats heard in the MP4, and the frames that flash
if (!r.isError) {
  const heard = await analyze(mp4);
  out.heard = heard.beats;
  const fr = await activity(mp4, 30);
  out.flashes = fr.filter((f, i) => f.avg > 128 && (i === 0 || fr[i - 1].avg <= 128)).map((f) => f.t);
}
console.log(JSON.stringify(out));
`
	cmd := exec.Command(node, "--input-type=module", "-e", script)
	cmd.Dir = "."
	cmd.Env = append(os.Environ(), "SB_WORK_DIR="+work, "HOME="+work, "SB_MOTION_PAGE_WAIT=3000")
	b, err := cmd.CombinedOutput()
	lines := strings.Split(strings.TrimSpace(string(b)), "\n")
	var out struct {
		C120, C174 struct {
			Bpm              float64
			Beats, Downbeats []float64
		}
		Analyze, New, Bad, Syntax, Nothing, Clips, Placeholder, Loop, Every0, Percent, Exit, Later1, Later2 struct {
			Text    string
			IsError bool
		}
		Stills, Render struct {
			Text    string
			IsError bool
			Image   bool
		}
		Heard, Flashes []float64
	}
	if err := json.Unmarshal([]byte(lines[len(lines)-1]), &out); err != nil {
		t.Fatalf("node: %v\n%s", err, b)
	}
	// a page in a loop is ended, with the reason (not a hung call and a spinning Chromium)
	if !out.Loop.IsError || !strings.Contains(out.Loop.Text, "didn't answer") {
		t.Errorf("a loop in a scene: %+v", out.Loop)
	}
	if !out.Every0.IsError || !strings.Contains(out.Every0.Text, "too short") {
		t.Errorf("every 0: %+v", out.Every0)
	}
	// a % in a path: an error for that picture, and the runner still answers (the calls after it ran)
	if !out.Percent.IsError || !strings.Contains(out.Percent.Text, "didn't load") {
		t.Errorf("a %% in a path: %+v", out.Percent)
	}
	// an exit in the composition ends its own reader, not this process
	if !out.Exit.IsError || !strings.Contains(out.Exit.Text, "doesn't load") {
		t.Errorf("process.exit in video.js: %+v", out.Exit)
	}
	// a render that failed (a picture missing), then fixed: rendered again, not the old failure
	if !out.Later1.IsError || out.Later2.IsError {
		t.Errorf("a failed render, fixed: first %+v, then %+v", out.Later1, out.Later2)
	}
	// a final render of a template with its placeholders left is refused, saying which
	if !out.Placeholder.IsError || !strings.Contains(out.Placeholder.Text, "EDIT ME") {
		t.Errorf("final render with placeholders left: %+v", out.Placeholder)
	}
	// clips: each scene its own moment of the recording, annotations on the clip's own pixels
	if out.Clips.IsError {
		t.Errorf("clips: %s", out.Clips.Text)
	} else {
		px := func(at string, x, y float64) (r, g, b uint32) {
			f, err := os.Open(filepath.Join(work, ".scratch/motion/clips/stills/at-"+at+".png"))
			if err != nil {
				t.Fatalf("still: %v", err)
			}
			defer f.Close()
			im, err := png.Decode(f)
			if err != nil {
				t.Fatalf("still: %v", err)
			}
			k := float64(im.Bounds().Dx()) / 360
			r, g, b, _ = im.At(int(x*k), int(y*k)).RGBA()
			return r >> 8, g >> 8, b >> 8
		}
		if r, g, b := px("1.00", 180, 320); r < 180 || g > 80 || b > 80 {
			t.Errorf("scene 1 (trim 0–1 s, red) shows %d,%d,%d", r, g, b)
		}
		if r, g, b := px("3.50", 180, 320); r > 60 || g > 60 || b > 60 {
			t.Errorf("scene 2 (trim 1–2 s, black) shows %d,%d,%d at the clip's centre", r, g, b)
		}
		// the square: (480+40, 40+40) in the clip, which is 0.5625 of its size, 218.75 px down
		if r, g, b := px("3.50", 292.5, 263.75); g < 220 || r > 210 || b > 210 {
			t.Errorf("the highlight isn't on the square (clip pixels): %d,%d,%d there", r, g, b)
		}
		// a browser window cropped round the square: the square, magnified, mid-window (the
		// crop's 240×160 from x 400 is shown 1.356× in the window, whose picture starts 277 px down)
		if r, g, b := px("5.50", 180, 385); r < 200 || g < 200 || b < 200 {
			t.Errorf("device scene: the cropped square isn't where it should be: %d,%d,%d", r, g, b)
		}
	}
	// the tempo, the beats, the bars
	if math.Abs(out.C120.Bpm-120) > 1.5 {
		t.Errorf("120 BPM read as %.1f", out.C120.Bpm)
	}
	for _, x := range out.C120.Beats {
		k := math.Round((x - 0.5) / 0.5)
		if math.Abs(x-(0.5+k*0.5)) > 0.03 {
			t.Errorf("beat at %.3f s is off the 120 BPM grid", x)
		}
	}
	if len(out.C120.Beats) < 20 || out.C120.Beats[0] > 0.55 {
		t.Errorf("beats: %d from %v (want ~23 from 0.5 s)", len(out.C120.Beats), out.C120.Beats)
	}
	for _, d := range out.C120.Downbeats {
		if k := math.Round((d - 0.5) / 0.5); int(k)%4 != 0 {
			t.Errorf("downbeat at %.3f s is beat %d of its bar, not the first", d, int(k)%4+1)
		}
	}
	if math.Abs(out.C174.Bpm-87) > 1.5 {
		t.Errorf("174 BPM (off-beat hats) read as %.1f, want its half time 87", out.C174.Bpm)
	}
	if out.Analyze.IsError || !strings.Contains(out.Analyze.Text, "BPM") || !strings.Contains(out.Analyze.Text, "bar") {
		t.Errorf("analyze: %+v", out.Analyze)
	}
	// a composition from the template, and its stills
	if out.New.IsError || !strings.Contains(out.New.Text, `title: "Click Track"`) || !strings.Contains(out.New.Text, `"ONE TWO THREE"`) || !strings.Contains(out.New.Text, `"FOUR"`) {
		t.Errorf("new: %+v", out.New)
	}
	if out.Stills.IsError || !out.Stills.Image || !strings.Contains(out.Stills.Text, "Timeline") || !strings.Contains(out.Stills.Text, "EDIT ME") {
		t.Errorf("stills: %+v", out.Stills)
	}
	// errors that say what's wrong
	if !out.Bad.IsError || !strings.Contains(out.Bad.Text, `layout "nope" doesn't exist`) {
		t.Errorf("an unknown layout: %+v", out.Bad)
	}
	if !out.Syntax.IsError || !strings.Contains(out.Syntax.Text, "doesn't load") {
		t.Errorf("a syntax error: %+v", out.Syntax)
	}
	if !out.Nothing.IsError || !strings.Contains(out.Nothing.Text, `start one with action "new"`) {
		t.Errorf("no composition: %+v", out.Nothing)
	}
	// the render: with its sound, and its flashes on the beats it plays
	if out.Render.IsError || !out.Render.Image || !strings.Contains(out.Render.Text, "H.264 + AAC") || !strings.Contains(out.Render.Text, "Sync:") {
		t.Fatalf("render: %+v", out.Render)
	}
	if len(out.Heard) < 20 || len(out.Flashes) < 20 {
		t.Fatalf("heard %d beats, saw %d flashes", len(out.Heard), len(out.Flashes))
	}
	near := func(x float64, ys []float64) float64 {
		best := math.Inf(1)
		for _, y := range ys {
			best = math.Min(best, math.Abs(x-y))
		}
		return best
	}
	for _, f := range out.Flashes {
		if d := near(f, out.Heard); d > 1.5/30 {
			t.Errorf("a flash at %.3f s is %.0f ms from the nearest beat heard in the video", f, d*1000)
		}
	}
	for _, h := range out.Heard {
		if h > 11.5 {
			continue
		}
		if d := near(h, out.Flashes); d > 1.5/30 {
			t.Errorf("the beat heard at %.3f s has no flash (nearest %.0f ms away)", h, d*1000)
		}
	}
	t.Logf("render: %s", strings.SplitN(out.Render.Text, "\n", 2)[0])
}
