package runner

import (
	"encoding/json"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
	"time"
)

// design_kit (designkit.ts), run by Node on a small repository: the survey finds the styling,
// tokens, logo and icon set; the build puts the app's stylesheets, fonts, logo and icons into a
// canvas source (lucide-react's and tabler's file shapes are copied from their published
// packages, 0.460.0 and 3.20.0).
func TestDesignKit(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	work := t.TempDir()
	repo := filepath.Join(work, "shop")
	files := map[string]string{
		"package.json": `{"dependencies":{"react":"19.0.0","next":"15.0.0","lucide-react":"0.460.0","@tabler/icons":"3.20.0","@mdi/js":"7.4.47","@fontsource-variable/inter":"5.0.0"}}`,
		"src/app/layout.tsx": `import { Lexend } from "next/font/google";
import localFont from "next/font/local";
const lexend = Lexend({ subsets: ["latin"], variable: "--font-lexend" });
const brand = localFont({ src: "../fonts/Brand.woff2", variable: "--font-brand" });`,
		"src/fonts/Brand.woff2": "wOF2brand",
		"node_modules/@mdi/js/mdi.js": `export var mdiAccount = "M12,4A4,4 0 0,1 16,8Z";
export var mdiAccountBox = "M6,17C6,15Z";`,
		"src/styles/app.css": `@import "./tokens.css";
.btn { background: var(--color-brand); border-radius: var(--radius-lg); font-family: "Inter Variable", sans-serif; }`,
		"src/styles/tokens.css":          `:root { --color-brand: #0fa489; --radius-lg: 12px; --font-sans: "Inter Variable", sans-serif; }`,
		"legacy/old.css":                 `:root { --old-noise: #123456; } .legacy-rule { color: red }`,
		"public/brand/logo.svg":          `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10"><rect width="10" height="10"/></svg>`,
		"public/logos/customer-logo.svg": `<svg xmlns="http://www.w3.org/2000/svg"/>`,
		"src/components/Header.tsx":      `export const Header = () => <header className="btn" />;`,
		"src/components/Icon.tsx":        `export const Icon = () => <svg />;`,
		".scratch/cv/A.html":             `<!doctype html><html><head><title>Two parts</title></head><body><section class="artboard" data-artboard="A"><p class="btn">One</p></section></body></html>`,
		".scratch/cv/B.html":             `<section class="artboard" data-artboard="B"><img data-asset="public/brand/logo.svg" alt="x"></section>`,
		".scratch/cv/C.html":             `<section class="artboard" data-artboard="C"><section data-region="C1"><p>Open</p></section><!-- </section> -->`,
		"../tw/package.json":             `{"devDependencies":{"tailwindcss":"4.0.0"}}`,
		"../tw/src/app.css":              `@import "tailwindcss";`,
		"../tw/.scratch/c.html":          `<section class="artboard" data-artboard="A"></section>`,
		"../plain/package.json":          `{"dependencies":{"@heroicons/react":"2.0.0"}}`,
		"../plain/src/styles/site.css":   `@import url("https://fonts.googleapis.com/css2?family=Inter"); @import "./parts.css"; /* fonts come in via @import in index.html */ .hero { background: url(https://cdn.example.com/a.png) } .pic { background-image: image-set("https://cdn.example.com/a.png" 1x) } .card { color: red }`,
		"../plain/src/styles/theme.css":  "/*! Theme v1 | MIT */\n@import url(\"https://fonts.googleapis.com/css2?family=Inter\");\n.u::after { content: \"/*\" } .after-string { color: teal }",
		"../plain/src/styles/mixins.css": `@import "./extra.css"; .m { @apply flex; }`,
		"../plain/src/styles/extra.css":  `.extra { color: green }`,
		"../plain/src/styles/parts.css":  `.part { color: blue }`,
		".scratch/plain.html":            `<section class="artboard" data-artboard="A" data-title="A · x"><div class="card" data-region="A1" data-label="Head"><img data-asset="/etc/hostname" alt=""></div></section>`,
		".scratch/gt.html":               `<section class="artboard" data-artboard="A" data-title="A · x"><div data-region="A1" data-label="Head"><i class="[&>svg]:size-4" data-icon="arrow-right"></i></div></section>`,
		"node_modules/@fontsource-variable/inter/index.css": `@font-face { font-family: 'Inter Variable'; font-weight: 100 900; src: url(./files/inter-latin-wght-normal.woff2) format('woff2-variations'); unicode-range: U+0000-00FF, U+0131; }
@font-face { font-family: 'Inter Variable'; src: url(./files/inter-greek-wght-normal.woff2) format('woff2-variations'); unicode-range: U+0370-03FF; }`,
		"node_modules/@fontsource-variable/inter/files/inter-latin-wght-normal.woff2": "wOF2fake",
		"node_modules/lucide-react/dist/esm/icons/arrow-right.js": `import createLucideIcon from '../createLucideIcon.js';

const ArrowRight = createLucideIcon("ArrowRight", [
  ["path", { d: "M5 12h14", key: "1ays0h" }],
  ["path", { d: "m12 5 7 7-7 7", key: "xquz4c" }]
]);

export { ArrowRight as default };`,
		"node_modules/@tabler/icons/icons/outline/bell.svg": `<!-- tabler -->
<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" class="icon icon-tabler"><path d="M10 5a2 2 0 1 1 4 0" /></svg>`,
		".scratch/canvas.html": `<!doctype html><html><head><title>Shop</title></head><body>
<section class="artboard" data-artboard="A" data-title="A · Home"><div data-region="A1" data-label="Header">
<img data-asset="public/brand/logo.svg" alt="Shop"> <i data-icon="ArrowRight" class="size-4"></i> <i data-icon="tabler:bell"></i> <i data-icon="mdi:account"></i> <i data-icon="no-such-icon"></i>
</div></section></body></html>`,
	}
	for name, body := range files {
		dir := work
		if !strings.HasPrefix(name, ".scratch/") {
			dir = repo
		}
		p := filepath.Join(dir, name)
		if err := os.MkdirAll(filepath.Dir(p), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(p, []byte(body), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	src := filepath.Join(work, ".scratch", "canvas.html")
	_ = os.Symlink("/etc", filepath.Join(work, ".scratch", "etc"))
	// a repository linked into the workspace: its files are the workspace's
	outside := t.TempDir()
	_ = os.WriteFile(filepath.Join(outside, "package.json"), []byte(`{}`), 0o644)
	_ = os.WriteFile(filepath.Join(outside, "c.html"), []byte(`<section class="artboard" data-artboard="A"><p>x</p></section>`), 0o644)
	_ = os.Symlink(outside, filepath.Join(work, "linked"))
	// links that aren't a repository: a folder such as /etc, a file
	_ = os.Symlink("/etc", filepath.Join(work, "etclink"))
	_ = os.Symlink("/etc/hostname", filepath.Join(work, "top.html"))
	big := `<section class="artboard" data-artboard="A"><p>` + strings.Repeat("Lots of markup. ", 120000) + `</p></section>`
	_ = os.WriteFile(filepath.Join(work, ".scratch", "big.html"), []byte(big), 0o644)
	script := `
import { designKit } from "./designkit.ts";
const out = {};
out.survey = await designKit({ repo: "shop" });
out.build = await designKit({ repo: "shop", html: ` + "`" + src + "`" + ` });
out.outside = await designKit({ repo: "shop", html: "/etc/passwd" });
out.norepo = await designKit({ repo: "nope" });
out.built = await designKit({ repo: "shop", html: ` + "`" + src + "`" + `.replace(/\.html$/, ".built.html") });
out.tw = await designKit({ repo: "tw", html: "tw/.scratch/c.html" });
out.folder = await designKit({ repo: "/work/shop", html: "/work/.scratch/cv" });
out.plainSurvey = await designKit({ repo: "plain" });
out.plain = await designKit({ repo: "plain", html: "/work/.scratch/plain.html" });
out.gt = await designKit({ repo: "shop", html: "/work/.scratch/gt.html" });
out.link = await designKit({ repo: "shop", html: "/work/.scratch/etc/hostname" });
out.big = await designKit({ repo: "plain", html: "/work/.scratch/big.html" });
out.linked = await designKit({ repo: "linked", html: "/work/linked/c.html" });
out.etclink = await designKit({ repo: "shop", html: "/work/etclink/hostname" });
out.top = await designKit({ repo: "shop", html: "/work/top.html" });
out.nodir = await designKit({ repo: "shop", html: "/work/.scratch/nope/c.html" });
console.log(JSON.stringify(out));
`
	cmd := exec.Command(node, "--experimental-strip-types", "--no-warnings", "--input-type=module", "-e", script)
	cmd.Dir = "."
	cmd.Env = append(os.Environ(), "SB_WORK_DIR="+work, "SB_GOOGLE_FONTS=http://127.0.0.1:1") // (no network)
	b, err := cmd.CombinedOutput()
	if err != nil {
		t.Fatalf("%v: %s", err, b)
	}
	var out map[string]struct {
		Text    string `json:"text"`
		IsError bool   `json:"isError"`
	}
	if err := json.Unmarshal(b, &out); err != nil {
		t.Fatalf("%v: %s", err, b)
	}
	sv := out["survey"].Text
	for _, want := range []string{"react", "--color-brand: #0fa489", "--radius-lg: 12px", "public/brand/logo.svg", "lucide-react", "@fontsource-variable/inter", "src/components/Header.tsx"} {
		if !strings.Contains(sv, want) {
			t.Errorf("survey doesn't mention %q:\n%s", want, sv)
		}
	}
	for _, bad := range []string{"--old-noise", "customer-logo"} {
		if strings.Contains(sv, bad) {
			t.Errorf("survey mentions %q:\n%s", bad, sv)
		}
	}
	bd := out["build"]
	if bd.IsError || !strings.Contains(bd.Text, "icons NOT found: no-such-icon") || !strings.Contains(bd.Text, "Inter Variable") || !strings.Contains(bd.Text, "fonts NOT found: Lexend") {
		t.Errorf("build: %+v", bd)
	}
	if s, _ := os.ReadFile(src); strings.Contains(string(s), "<style") {
		t.Error("the source was overwritten: the build goes to a copy")
	}
	page, _ := os.ReadFile(strings.TrimSuffix(src, ".html") + ".built.html")
	p := string(page)
	for _, want := range []string{
		`<meta name="switchboard-canvas"`, `<style id="design">`, "--color-brand: #0fa489", ".btn {",
		"data:font/woff2;base64,", `src="data:image/svg+xml;base64,`, `d="M5 12h14"`, `class="size-4"`, `d="M10 5a2 2 0 1 1 4 0"`, `data-icon="no-such-icon"`,
		`d="M12,4A4,4 0 0,1 16,8Z"`, `--font-brand: "brand"`, `--font-lexend: "Lexend"`, "d09GMmJyYW5k", // (Brand.woff2)
	} {
		if !strings.Contains(p, want) {
			t.Errorf("built source lacks %q", want)
		}
	}
	for _, bad := range []string{"inter-greek", ".legacy-rule", "data-asset=", "icon-tabler", "<!-- tabler"} {
		if strings.Contains(p, bad) {
			t.Errorf("built source has %q", bad)
		}
	}
	if n := strings.Count(p, `<style id="design">`); n != 1 {
		t.Errorf("%d design stylesheets", n)
	}
	if !strings.Contains(sv, "src/components/Icon.tsx") {
		t.Errorf("survey doesn't point at the app's own icons:\n%s", sv)
	}
	if !out["outside"].IsError || !out["norepo"].IsError || !out["built"].IsError {
		t.Errorf("refusals: %+v %+v %+v", out["outside"], out["norepo"], out["built"])
	}
	// a folder of artboard files is joined: one head, its title, both artboards, the design CSS
	if f := out["folder"]; f.IsError || !strings.Contains(f.Text, "cv.built.html") {
		t.Errorf("folder: %+v", f)
	}
	joined, _ := os.ReadFile(filepath.Join(work, ".scratch", "cv.built.html"))
	for _, want := range []string{"<title>Two parts</title>", `data-artboard="A"`, `data-artboard="B"`, ".btn {", `src="data:image/svg+xml;base64,`} {
		if !strings.Contains(string(joined), want) {
			t.Errorf("joined folder lacks %q", want)
		}
	}
	// C.html left its artboard open: closed at its end, and the build says so
	if c := regexp.MustCompile(`(?s)<!--.*?-->`).ReplaceAllString(string(joined), ""); strings.Count(c, "<section") != strings.Count(c, "</section>") || !strings.Contains(out["folder"].Text, "C.html left a <section> open") {
		t.Errorf("an unclosed artboard: %s", out["folder"].Text)
	}
	if strings.Count(string(joined), "<head>") != 1 || strings.Count(string(joined), "<body") != 1 {
		t.Error("the folder's files kept their own documents")
	}
	// Tailwind that can't compile is an error, not a canvas without its CSS
	if tw := out["tw"]; !tw.IsError || !strings.Contains(tw.Text, "install its dependencies") {
		t.Errorf("tailwind without node_modules: %+v", tw)
	}
	// icons it can't put in by name aren't promised
	if ps := out["plainSurvey"].Text; !strings.Contains(ps, "can't put in by name") || strings.Contains(ps, "<i data-icon") {
		t.Errorf("heroicons survey: %s", ps)
	}
	// no Tailwind: the app's CSS with its local @import put in, nothing remote; an image outside
	// the workspace isn't read; a source of only artboards still builds as a canvas
	plain, _ := os.ReadFile(filepath.Join(work, ".scratch", "plain.built.html"))
	for _, want := range []string{".part { color: blue }", ".card { color: red }", `<meta name="switchboard-canvas" content="1">`, `data-asset="/etc/hostname"`} {
		if !strings.Contains(string(plain), want) {
			t.Errorf("plain build lacks %q", want)
		}
	}
	if !strings.Contains(string(plain), ".extra { color: green }") {
		t.Error("a stylesheet imported by one left out (@apply) was dropped too")
	}
	for _, want := range []string{"/*! Theme v1 | MIT */", `content: "/*"`, ".after-string { color: teal }"} {
		if !strings.Contains(string(plain), want) {
			t.Errorf("plain build lacks %q", want)
		}
	}
	for _, k := range []string{"etclink", "top"} {
		if r := out[k]; !r.IsError || !strings.Contains(r.Text, "must be a file under") {
			t.Errorf("%s: %+v", k, r)
		}
	}
	if _, err := os.Stat("/etc/hostname.built.html"); err == nil {
		t.Error("a built copy was written through a link out")
	}
	if l := out["linked"]; l.IsError {
		t.Errorf("a source in a linked repository: %+v", l)
	}
	if n := out["nodir"]; !n.IsError || !strings.Contains(n.Text, "write the canvas source there first") {
		t.Errorf("a missing folder: %+v", n)
	}
	if strings.Count(string(plain), ".part { color: blue }") != 1 {
		t.Error("an imported stylesheet went in twice")
	}
	if strings.Contains(string(plain), "@import") || strings.Contains(string(plain), "https://") {
		t.Errorf("plain build loads from the network: %s", plain)
	}
	if p := out["plain"].Text; !strings.Contains(p, "left out of the CSS") || !strings.Contains(p, "images NOT found: /etc/hostname") {
		t.Errorf("plain notes: %s", p)
	}
	// a > in a quoted class doesn't hide the icon
	if gt, _ := os.ReadFile(filepath.Join(work, ".scratch", "gt.built.html")); !strings.Contains(string(gt), "<svg") {
		t.Errorf("icon with a > in its class: %s", gt)
	}
	// a source through a link out of the workspace is refused
	if l := out["link"]; !l.IsError || !strings.Contains(l.Text, "must be a file under") {
		t.Errorf("a link out: %+v", l)
	}
	// over the size a canvas is saved at: an error with what it's made of
	if bg := out["big"]; !bg.IsError || !strings.Contains(bg.Text, "markup") {
		t.Errorf("too big: %+v", bg)
	}
}

// Tailwind runs in a child that can't hold the call: a config that leaves a process behind
// holding the output pipe answers when the compiler exits, and one that never finishes is
// stopped at the timeout (with everything it started).
func TestDesignKitCompileBounded(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	work := t.TempDir()
	mk := func(repo, body string) {
		for name, s := range map[string]string{
			"package.json": `{"devDependencies":{"tailwindcss":"4.0.0","@tailwindcss/node":"4.0.0"}}`,
			"src/app.css":  `@import "tailwindcss";`,
			"node_modules/@tailwindcss/node/package.json": `{"name":"@tailwindcss/node","main":"index.mjs"}`,
			"node_modules/@tailwindcss/node/index.mjs":    body,
		} {
			p := filepath.Join(work, repo, name)
			_ = os.MkdirAll(filepath.Dir(p), 0o755)
			_ = os.WriteFile(p, []byte(s), 0o644)
		}
	}
	// (a grandchild that keeps stdout open for 60 s)
	mk("lingers", `import { spawn } from "node:child_process";
spawn("sleep", ["60"], { stdio: ["ignore", "inherit", "inherit"] });
export async function compile() { return { build: () => ".ok { color: red }" }; }`)
	mk("hangs", `export async function compile() { return new Promise(() => { setInterval(() => {}, 1000); }); }`)
	_ = os.MkdirAll(filepath.Join(work, ".scratch"), 0o755)
	_ = os.WriteFile(filepath.Join(work, ".scratch", "c.html"), []byte(`<section class="artboard" data-artboard="A"><p class="ok">x</p></section>`), 0o644)
	script := `
import { designKit } from "./designkit.ts";
const t0 = Date.now();
const lingers = await designKit({ repo: "lingers", html: "/work/.scratch/c.html" });
const t1 = Date.now();
const hangs = await designKit({ repo: "hangs", html: "/work/.scratch/c.html" });
console.log(JSON.stringify({ lingers, hangs, a: t1 - t0, b: Date.now() - t1 }));
`
	cmd := exec.Command(node, "--experimental-strip-types", "--no-warnings", "--input-type=module", "-e", script)
	cmd.Env = append(os.Environ(), "SB_WORK_DIR="+work, "SB_GOOGLE_FONTS=http://127.0.0.1:1", "SB_COMPILE_TIMEOUT=3000")
	done := make(chan struct{})
	var b []byte
	go func() { b, err = cmd.Output(); close(done) }()
	select {
	case <-done:
	case <-time.After(40 * time.Second):
		_ = cmd.Process.Kill()
		t.Fatal("design_kit held the call past its timeout")
	}
	if err != nil {
		t.Fatalf("%v: %s", err, b)
	}
	var out struct {
		Lingers, Hangs struct {
			Text    string `json:"text"`
			IsError bool   `json:"isError"`
		}
		A, B int
	}
	if err := json.Unmarshal(b, &out); err != nil {
		t.Fatalf("%v: %s", err, b)
	}
	if out.Lingers.IsError || out.A > 10000 {
		t.Errorf("a compile that left a process behind: %d ms %+v", out.A, out.Lingers)
	}
	if built, _ := os.ReadFile(filepath.Join(work, ".scratch", "c.built.html")); !strings.Contains(string(built), ".ok { color: red }") {
		t.Errorf("its CSS: %s", built)
	}
	if !out.Hangs.IsError || !strings.Contains(out.Hangs.Text, "ran over 3 s") || out.B > 10000 {
		t.Errorf("a compile that never ends: %d ms %+v", out.B, out.Hangs)
	}
}
