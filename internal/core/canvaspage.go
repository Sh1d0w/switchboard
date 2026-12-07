package core

import (
	_ "embed"
	"fmt"
	"html"
	"regexp"
	"strings"
)

// A design canvas an agent writes is only its designs: artboards (sections with numbered
// regions) and the app's own CSS. Switchboard builds the page around them (canvasShell):
// the pan-and-zoom chrome, the feedback bridge the apps talk to, the fallback panel and the
// self-check, the same on every canvas. An agent once had to copy a 400-line template and
// keep it intact; a small model drew placeholders instead of designs.

//go:embed pages/canvas.css
var canvasCSS string

//go:embed pages/canvas.js
var canvasJS string

//go:embed pages/canvas-bar.html
var canvasBar string

const (
	canvasMeta       = `<meta name="switchboard-canvas"`
	canvasBoardsOpen = "<!--sb-artboards-->"
	canvasBoardsEnd  = "<!--/sb-artboards-->"
	canvasMaxBytes   = 2 << 20
)

// isCanvasSource: an html artifact's content is a canvas as an agent writes it.
func isCanvasSource(content string) bool {
	return strings.Contains(content, canvasMeta) && !strings.Contains(content, canvasBoardsOpen)
}

var (
	canvasTitleRe  = regexp.MustCompile(`(?is)<title>(.*?)</title>`)
	canvasDesignRe = regexp.MustCompile(`(?is)<style[^>]*\bid=["']design["'][^>]*>(.*?)</style>`)
	canvasAttrRe   = regexp.MustCompile(`(?i)\b(data-[a-z-]+)=("([^"]*)"|'([^']*)')`)
	canvasRegionRe = regexp.MustCompile(`(?i)<[a-z][\w-]*\b[^>]*\bdata-region=["']([^"']*)["'][^>]*>`)
	canvasLabelRe  = regexp.MustCompile(`(?i)\bdata-label=["'][^"']+["']`)
	canvasNetRe    = regexp.MustCompile(`(?i)(\b(src|href|srcset|poster|action)\s*=\s*["']?\s*(https?:)?//|url\(\s*["']?\s*(https?:)?//|@import\b)`)
	canvasLoremRe  = regexp.MustCompile(`(?i)\blorem ipsum\b`)
	canvasBoardRe  = regexp.MustCompile(`^[A-Z]$`)
	canvasRegIDRe  = regexp.MustCompile(`^[A-Z][0-9]{1,3}$`)
)

type canvasBoard struct {
	html, id, title, group, note string
}

// canvasBoards splits the source's artboards: each <section class="artboard" …> with the
// sections nested in it.
func canvasBoards(src string) []canvasBoard {
	var out []canvasBoard
	low := strings.ToLower(src)
	for i := 0; ; {
		j := strings.Index(low[i:], "<section")
		if j < 0 {
			return out
		}
		j += i
		end := strings.IndexByte(low[j:], '>')
		if end < 0 {
			return out
		}
		open := src[j : j+end+1]
		if !regexp.MustCompile(`(?i)\bclass=["'][^"']*\bartboard\b`).MatchString(open) {
			i = j + 8
			continue
		}
		depth, k := 0, j
		for k < len(low) {
			a, b := strings.Index(low[k:], "<section"), strings.Index(low[k:], "</section")
			if b < 0 {
				k = len(low)
				break
			}
			if a >= 0 && a < b {
				depth++
				k += a + 8
				continue
			}
			depth--
			k += b + 9
			if depth == 0 {
				if e := strings.IndexByte(low[k:], '>'); e >= 0 {
					k += e + 1
				}
				break
			}
		}
		b := canvasBoard{html: src[j:k]}
		for _, m := range canvasAttrRe.FindAllStringSubmatch(open, -1) {
			v := html.UnescapeString(m[3] + m[4])
			switch strings.ToLower(m[1]) {
			case "data-artboard":
				b.id = v
			case "data-title":
				b.title = v
			case "data-group":
				b.group = v
			case "data-group-note":
				b.note = v
			}
		}
		out = append(out, b)
		i = k
	}
}

// checkCanvas: what keeps a canvas source from working, in words an agent acts on ("" when
// nothing does).
// an icon or image design_kit hasn't put in: an empty <i data-icon>, an <img data-asset>
var canvasUnbuiltRe = regexp.MustCompile(`(?i)<i\b[^>]*\bdata-icon\s*=\s*["'][^"']*["'][^>]*>\s*</i>|<img\b[^>]*\bdata-asset\s*=[^>]*>`) // (design_kit swaps data-asset for the src)

func checkCanvas(src string) string {
	var probs []string
	boards := canvasBoards(src)
	if len(boards) == 0 {
		return `no artboards: put each screen in <section class="artboard" data-artboard="A" data-title="A · Sign-up" data-width="1440">…</section>`
	}
	seenB, seenR := map[string]bool{}, map[string]bool{}
	for _, b := range boards {
		if !canvasBoardRe.MatchString(b.id) {
			probs = append(probs, fmt.Sprintf("artboard %q: data-artboard must be one capital letter (A, B, C…)", b.title))
		} else if seenB[b.id] {
			probs = append(probs, "two artboards are "+b.id)
		}
		seenB[b.id] = true
		regions := canvasRegionRe.FindAllStringSubmatch(b.html, -1)
		if len(regions) == 0 {
			probs = append(probs, fmt.Sprintf("artboard %s has no regions: mark the parts to review with data-region=\"%s1\" data-label=\"Header\"", b.id, b.id))
		}
		for _, r := range regions {
			id := r[1]
			switch {
			case !canvasRegIDRe.MatchString(id):
				probs = append(probs, fmt.Sprintf("region %q: ids are the artboard's letter and a number (%s1, %s2…)", id, b.id, b.id))
			case id[:1] != b.id:
				probs = append(probs, fmt.Sprintf("region %s is in artboard %s: start it with %s", id, b.id, b.id))
			case seenR[id]:
				probs = append(probs, "two regions are "+id)
			}
			seenR[id] = true
			if !canvasLabelRe.MatchString(r[0]) {
				probs = append(probs, fmt.Sprintf("region %s has no data-label (a short name: \"Sign-up form\")", id))
			}
		}
		if strings.Contains(strings.ToLower(b.html), "<script") {
			probs = append(probs, fmt.Sprintf("artboard %s has a <script>: designs are markup and CSS only (the canvas runs its own script)", b.id))
		}
	}
	if m := canvasNetRe.FindString(src); m != "" {
		probs = append(probs, fmt.Sprintf("%q loads from the network, which the sandbox blocks: embed images as data: URLs or inline <svg>, fonts as data: URLs in @font-face", strings.TrimSpace(m)))
	}
	if m := canvasUnbuiltRe.FindString(src); m != "" {
		probs = append(probs, fmt.Sprintf("%s isn't built in yet: call design_kit with repo and html set to the source file (it puts in the real icon or image), or draw it as inline <svg>", strings.TrimSpace(m)))
	}
	if canvasLoremRe.MatchString(src) {
		probs = append(probs, "lorem ipsum: use the app's real copy (or text the user would see)")
	}
	if len(src) > canvasMaxBytes {
		probs = append(probs, fmt.Sprintf("%d KB, over the 2 MB a canvas may be: fewer artboards, or only the CSS they use", len(src)>>10))
	}
	if len(probs) > 8 {
		probs = append(probs[:8], fmt.Sprintf("and %d more", len(probs)-8))
	}
	return strings.Join(probs, "; ")
}

// expandCanvas builds the page around a canvas source.
func expandCanvas(src string) string {
	title := "Design canvas"
	if m := canvasTitleRe.FindStringSubmatch(src); m != nil && strings.TrimSpace(m[1]) != "" {
		title = strings.TrimSpace(html.UnescapeString(m[1]))
	}
	design := ""
	if m := canvasDesignRe.FindStringSubmatch(src); m != nil {
		design = m[1]
	}
	var b strings.Builder
	b.WriteString("<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n")
	b.WriteString("<meta name=\"switchboard-theme\" content=\"app\">\n" + canvasMeta + " content=\"2\">\n<title>" + html.EscapeString(title) + "</title>\n<style>\n")
	b.WriteString(canvasCSS)
	b.WriteString("</style>\n<script type=\"text/css\" id=\"sb-design\">")
	b.WriteString(strings.ReplaceAll(design, "</", "<\\/")) // (inert text: it styles the artboards only, through the script)
	b.WriteString("</script>\n</head>\n<body>\n")
	b.WriteString(canvasBar)
	b.WriteString("<div id=\"viewport\">\n  <div id=\"world\">\n" + canvasBoardsOpen + "\n")
	boards := canvasBoards(src)
	for i := 0; i < len(boards); {
		g := boards[i].group
		j := i + 1
		for j < len(boards) && boards[j].group == g {
			j++
		}
		b.WriteString("<div class=\"sb-row\">")
		if g != "" {
			b.WriteString("<div class=\"sb-row-title\">" + html.EscapeString(g) + "</div>")
			if boards[i].note != "" {
				b.WriteString("<div class=\"sb-row-note\">" + html.EscapeString(boards[i].note) + "</div>")
			}
		}
		b.WriteString("<div class=\"sb-row-boards\">\n")
		for _, bd := range boards[i:j] {
			b.WriteString(bd.html + "\n")
		}
		b.WriteString("</div></div>\n")
		i = j
	}
	b.WriteString(canvasBoardsEnd + "\n  </div>\n  <div id=\"marquee\"></div>\n</div>\n")
	b.WriteString("<div id=\"fb\">\n  <span class=\"hint\">Click regions (Shift+drag for several) and write a note on each. Then select the text below and paste it into the chat, or just quote the ids.</span>\n  <div id=\"chips\"></div>\n  <pre id=\"payload\" tabindex=\"0\"></pre>\n</div>\n<pre id=\"check\"></pre>\n<script>\n")
	b.WriteString(canvasJS)
	b.WriteString("</script>\n</body>\n</html>\n")
	return b.String()
}

// canvasKeepOver: a design CSS longer than this is read back as a placeholder, and an update that
// leaves the placeholder keeps the CSS of the version before
const canvasKeepOver = 6 << 10

var (
	canvasPageDesignRe = regexp.MustCompile(`(?s)<script type="text/css" id="sb-design">(.*?)</script>`)
	canvasKeptRe       = regexp.MustCompile(`(?is)<style[^>]*\bid=["']design["'][^>]*\bdata-kept\b[^>]*>.*?</style>`)
)

// pageDesign is the design CSS of a page expandCanvas built.
func pageDesign(page string) string {
	if m := canvasPageDesignRe.FindStringSubmatch(page); m != nil {
		return strings.ReplaceAll(m[1], "<\\/", "</")
	}
	return ""
}

// keepDesign puts the CSS of the version before (prev, a built page) back in place of the
// placeholder compactCanvas read out.
func keepDesign(src, prev string) (string, error) {
	loc := canvasKeptRe.FindStringIndex(src)
	if loc == nil {
		return src, nil
	}
	design := pageDesign(prev)
	if design == "" {
		return "", fmt.Errorf(`the <style id="design" data-kept> placeholder stands for the CSS of the version before, and there is none: put the CSS in <style id="design">, or build it with design_kit`)
	}
	return src[:loc[0]] + "<style id=\"design\">" + design + "</style>" + src[loc[1]:], nil
}

// compactCanvas is the source of a page expandCanvas built, as the agent wrote it (what it
// reads back and edits); any other content as it is.
func compactCanvas(page string) string {
	i, j := strings.Index(page, canvasBoardsOpen), strings.Index(page, canvasBoardsEnd)
	if !strings.Contains(page, canvasMeta) || i < 0 || j < i {
		return page
	}
	title := "Design canvas"
	if m := canvasTitleRe.FindStringSubmatch(page); m != nil {
		title = m[1]
	}
	design := pageDesign(page)
	var b strings.Builder
	b.WriteString("<!doctype html>\n<html>\n<head>\n" + canvasMeta + " content=\"1\">\n<title>" + title + "</title>\n")
	switch {
	case len(design) > canvasKeepOver: // (built CSS: the agent needn't carry it back and forth)
		fmt.Fprintf(&b, "<style id=\"design\" data-kept>/* The design's CSS (%d KB) is kept as it is: leave this tag unchanged, or replace it whole (design_kit does). */</style>\n", len(design)>>10)
	case design != "":
		b.WriteString("<style id=\"design\">" + design + "</style>\n")
	}
	b.WriteString("</head>\n<body>\n")
	for _, bd := range canvasBoards(page[i:j]) {
		b.WriteString(bd.html + "\n\n")
	}
	b.WriteString("</body>\n</html>\n")
	return b.String()
}
