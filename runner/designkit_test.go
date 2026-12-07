package runner

import (
	"encoding/json"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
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
}
