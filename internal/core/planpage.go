package core

import (
	_ "embed"
	"encoding/json"
	"fmt"
	"html"
	"regexp"
	"strings"
	"time"

	"switchboard/internal/store"
)

//go:embed pages/plan.css
var planCSS string

//go:embed pages/plan.js
var planJS string

// PlanPage is the page the apps show for a plan: its markdown, rendered in the page by
// Switchboard's own renderer (pages/plan.js) into a structured, interactive document: a
// header, a card per "##" section with a contents list, callouts, tables with state pills
// and effort totals, flows, stats, timelines and tick-able task lists. The markdown goes
// in as JSON (Go escapes "<", so nothing in it can end the script); the page runs nothing
// the plan says.
func PlanPage(title, markdown string) string {
	src, _ := json.Marshal(markdown)
	var b strings.Builder
	b.WriteString("<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n")
	b.WriteString("<meta name=\"switchboard-theme\" content=\"app\">\n<title>")
	b.WriteString(html.EscapeString(title))
	b.WriteString("</title>\n<style>\n")
	b.WriteString(planCSS)
	b.WriteString("</style>\n</head>\n<body>\n<div class=\"sbp\" id=\"sb-plan\"></div>\n<script type=\"application/json\" id=\"sb-plan-json\">")
	b.Write(src)
	b.WriteString("</script>\n<script>\n(function(){var j=document.getElementById('sb-plan-json');var s=document.createElement('script');s.type='text/plain';s.id='sb-plan-src';s.textContent=JSON.parse(j.textContent);document.body.appendChild(s);})();\n")
	b.WriteString(planJS)
	b.WriteString("</script>\n</body>\n</html>\n")
	return b.String()
}

// planFormat: the plan-format system skill's text (skills/plan-format.md), sent back with a plan
// that misses it.
var planFormat = systemSkills["plan-format"].Body

// planShort: a plan shorter than this is checked only for HTML
const planShort = 1500

// planRetry: how long after a plan was sent back the next one from that chat is saved as it
// comes (improved or insisted on: never a loop).
const planRetry = 15 * time.Minute

var (
	planSectionRe = regexp.MustCompile(`(?m)^##\s+(.+)$`)
	planSummaryRe = regexp.MustCompile(`(?i)^\s*(\d+[.)]?\s*)?(summary|tl;?dr|overview|at a glance|executive summary)\b`)
	planHTMLRe    = regexp.MustCompile(`(?i)<(div|span|table|section|br|p|style|script)\b`)
	planVisualRe  = regexp.MustCompile("(?m)^\\s*(```\\s*(stats|flow|timeline|cards|swatches|steps)\\b|\\|.*\\|\\s*$|>\\s*\\[!\\w+\\])")
)

// planProblems: where a plan's markdown misses the plan format (pages/plan-format.md).
func planProblems(md string) []string {
	var probs []string
	if len(md) < planShort { // (a short plan is no wall of text: only what would show wrong)
		if planHTMLRe.MatchString(md) {
			probs = append(probs, "it has HTML, which shows as text: use markdown and the blocks")
		}
		return probs
	}
	secs := planSectionRe.FindAllStringSubmatch(md, -1)
	switch {
	case len(secs) == 0:
		probs = append(probs, "it has no `##` sections")
	case !planSummaryRe.MatchString(secs[0][1]):
		probs = append(probs, fmt.Sprintf("its first section is %q, not the summary", strings.TrimSpace(secs[0][1])))
	}
	if planHTMLRe.MatchString(md) {
		probs = append(probs, "it has HTML, which shows as text: use markdown and the blocks")
	}
	if !planVisualRe.MatchString(md) {
		probs = append(probs, "it's all prose: no table, block (stats, flow, timeline, cards) or callout")
	}
	long, cells, inFence := 0, 0, false
	for _, para := range strings.Split(md, "\n\n") {
		for _, l := range strings.Split(para, "\n") {
			if strings.HasPrefix(strings.TrimSpace(l), "```") {
				inFence = !inFence
			}
		}
		t := strings.TrimSpace(para)
		if inFence || t == "" || strings.ContainsAny(t[:1], "#|>-*`") {
			continue
		}
		if len(t) > 600 {
			long++
		}
	}
	for _, l := range strings.Split(md, "\n") {
		if l = strings.TrimSpace(l); strings.HasPrefix(l, "|") {
			for _, c := range strings.Split(strings.Trim(l, "|"), "|") {
				if len(strings.Fields(c)) > 40 {
					cells++
				}
			}
		}
	}
	if long > 0 {
		probs = append(probs, fmt.Sprintf("%d paragraph(s) over 600 characters: make them bullets or a table", long))
	}
	if cells > 0 {
		probs = append(probs, fmt.Sprintf("%d table cell(s) over 40 words: keep a cell to a phrase, details in a callout or the notes", cells))
	}
	if len(md) > 30000 {
		probs = append(probs, fmt.Sprintf("%d KB: keep the plan under 30 KB, move the evidence to a separate markdown artifact and link it", len(md)>>10))
	}
	return probs
}

// shapeArtifact is what an artifact's content is stored as, or why it isn't: a plan that
// misses the format is sent back once with the format (planProblems); a canvas source is
// checked and built into its page (canvaspage.go).
func (e *Engine) shapeArtifact(t *store.Thread, kind, content, prev string) (string, error) {
	if strings.TrimSpace(content) == "" {
		return "", fmt.Errorf("no content: give the artifact's content (or file, a file in your workspace that holds it)")
	}
	switch {
	case kind == "plan":
		probs := planProblems(content)
		if len(probs) == 0 {
			e.planRefused.Delete(t.ID)
			return content, nil
		}
		if at, ok := e.planRefused.Load(t.ID); ok && time.Since(at.(time.Time)) < planRetry {
			e.planRefused.Delete(t.ID) // (sent back once: this one is saved as it is)
			return content, nil
		}
		e.planRefused.Store(t.ID, time.Now())
		return "", fmt.Errorf("plan not saved: %s. Rewrite it in the plan format below and send it again (sent as it is again, it's saved as it is).\n\n%s",
			strings.Join(probs, "; "), planFormat)
	case kind == "html" && isCanvasSource(content):
		content, err := keepDesign(content, prev)
		if err != nil {
			return "", err
		}
		if p := checkCanvas(content); p != "" {
			return "", fmt.Errorf("canvas not saved: %s", p)
		}
		return expandCanvas(content), nil
	}
	return content, nil
}
