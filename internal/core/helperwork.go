package core

import (
	"encoding/json"
	"fmt"
	"regexp"
	"strings"
	"time"

	"switchboard/internal/store"
)

// How long wait_for_messages may wait, and how long the agent's MCP client waits for any
// Switchboard tool to answer: comfortably longer, or the client gives up on a wait first
// ("Request timed out" after OpenCode's default 60 s).
const (
	defaultWaitSeconds = 90
	maxWaitSeconds     = 240
	mcpRequestTimeout  = 300 * time.Second
)

// topChat is the top-level chat a helper belongs to (its parent's parent… up to one without
// a parent): the chat the user reads. A chat without a parent is its own.
func (e *Engine) topChat(t *store.Thread) *store.Thread {
	cur := t
	for i := 0; cur.ParentID != "" && i < 10; i++ {
		p, err := e.st.Thread(cur.ParentID)
		if err != nil || p.ProjectID != t.ProjectID {
			break
		}
		cur = p
	}
	return cur
}

// showMedia puts a file an agent attached in its own chat and, for a helper, in the
// top-level chat as well, attributed to the helper (from, role, title), so the user sees a
// helper's screenshots where they talk to the coordinator. It says where the file is shown.
func (e *Engine) showMedia(t *store.Thread, blob *store.Blob, caption string) string {
	media := map[string]any{"sha": blob.SHA, "mime": blob.Mime, "name": blob.Name, "size": blob.Size, "caption": caption}
	if w, h := e.imageSize(blob.SHA); w > 0 { // (room for it before it loads: the transcript doesn't jump)
		media["w"], media["h"] = w, h
	}
	e.Emit(t.ProjectID, t.ID, "media", media, false)
	top := e.topChat(t)
	if top.ID == t.ID {
		return "Shown to the user: " + blob.Name
	}
	media["from"], media["role"], media["title"] = t.ID, t.Role, t.Title
	e.Emit(top.ProjectID, top.ID, "media", media, false)
	return "Shown to the user: " + blob.Name + ". The user can see this in the main chat too, under your name; mention it in your report."
}

// unfinishedTodos is what a chat's todo list still has open: items pending or in progress.
// An item that is the report itself ("Report to the coordinator") is left out: it can't be
// ticked before reporting (tickReportTodos ticks it after).
func (e *Engine) unfinishedTodos(t *store.Thread) []string {
	var open []string
	items := e.todosOf(t)
	for i, it := range items {
		if (it.Status == "pending" || it.Status == "in_progress") && !isReportStep(items, i) {
			open = append(open, clip(it.Content, 80))
		}
	}
	return open
}

// reportLed: a step that starts as the report ("Report back: findings, blockers, verdict",
// "Write report with file:line references"); taken for the report itself only as the list's
// last item with nothing else open, since "Report export: add PDF" mid-list is work.
var reportLed = regexp.MustCompile(`(?i)^\s*((write|send|give|deliver|submit|post|compose|prepare)\s+(up\s+)?)?(the\s+|a\s+|my\s+|your\s+)?(final\s+)?report\b`)

// isReportStep: items[i] is the report's own step, which the report itself completes.
func isReportStep(items []todoItem, i int) bool {
	if reportTodo.MatchString(items[i].Content) {
		return true
	}
	if i != len(items)-1 || !reportLed.MatchString(items[i].Content) {
		return false
	}
	for _, it := range items[:i] {
		if it.Status == "pending" || it.Status == "in_progress" {
			return false
		}
	}
	return true
}

func (e *Engine) todosOf(t *store.Thread) []todoItem {
	raw, err := e.st.Todos(t.ID)
	if err != nil || len(raw) <= 2 {
		return nil
	}
	var items []todoItem
	if json.Unmarshal(raw, &items) != nil {
		return nil
	}
	return items
}

// reportTodo: a todo that is entirely the report itself ("Report", "Send report to the
// coordinator", "Final report", "Call switchboard_report", "Write review report", "Report
// findings ordered by severity"…). The whole item must be that: "Report export: add PDF
// option" or "Fix bug and report back" are work, and stay open. A reviewer's "Write review
// report" once wasn't taken for it, and its finished report was refused and sent again.
var reportTodo = regexp.MustCompile(`(?i)^\s*(` +
	// a verb, then a kind of report ("Write review report", "Send the final report")
	`(send|write|give|deliver|submit|call|make|file|final|post|compose|prepare)\s+(up\s+)?(the\s+|a\s+|my\s+|your\s+)?(final\s+)?` +
	`(((code[- ]?)?review|structured|summary|findings|status|verification)\s+)?` +
	// or none ("Report", "Final report"): a bare kind ("Status report") may be work
	`|(the\s+|a\s+|my\s+|your\s+)?(final\s+)?)` +
	`(switchboard_)?report(\s+(back|results?|findings|verdicts?))?` +
	`(\s+(to|for)\s+(the\s+|my\s+)?(parent|coordinator|lead|orchestrator|user|main\s+chat)(\s+(agent|chat))?)?` +
	// only these tails: "Report with a fix and commit" is work
	`(\s+((ordered\s+)?by\s+severity|with\s+(the\s+|a\s+)?verdicts?|with\s+(the\s+)?screenshots?(\s+attached)?|per\s+(pr|pull\s+request)|via\s+switchboard_report))?` +
	`\s*[.!]?\s*$`)

// tickReportTodos marks the report's own todo items completed once the report is delivered.
func (e *Engine) tickReportTodos(t *store.Thread) {
	items := e.todosOf(t)
	changed := false
	for i, it := range items {
		if (it.Status == "pending" || it.Status == "in_progress") && isReportStep(items, i) {
			items[i].Status, changed = "completed", true
		}
	}
	if !changed {
		return
	}
	raw, _ := json.Marshal(items)
	if e.st.SetTodos(t.ID, raw) == nil {
		e.Emit(t.ProjectID, t.ID, "todo_update", map[string]any{"items": items}, false)
	}
}

// reportGate refuses a helper's report while its todo list has open items: the user follows
// the helper there, and a finished helper with unticked items looks unfinished. A helper
// that wrote no list may report (its task reminder asks for one).
func (e *Engine) reportGate(t *store.Thread) error {
	open := e.unfinishedTodos(t)
	if len(open) == 0 {
		return nil
	}
	more := ""
	if len(open) > 5 {
		open, more = open[:5], fmt.Sprintf(" and %d more", len(open)-5)
	}
	return fmt.Errorf("Update your todo list first: mark finished items completed and dropped ones cancelled. Still open: %s%s. Then call report again",
		strings.Join(open, "; "), more)
}

// uiFile: a file that draws the user interface, whose change is shown on screen before it's
// reported: QML, web front ends, stylesheets, Android layouts, and Kotlin, Swift or Dart under
// a ui/screen/view/widget directory. testFile: tests and docs, which aren't.
var (
	uiFile   = regexp.MustCompile(`(?i)\.(qml|ui|tsx|jsx|vue|svelte|css|scss|sass|less|html?)$|/res/layout[^/]*/[^/]+\.xml$|/(ui|screens?|views?|widgets?|compose)/.*\.(kt|swift|dart)$`)
	testFile = regexp.MustCompile(`(?i)(^|/)(docs?|tests?|__tests__|testdata|fixtures?)/|\.(test|spec|stories)\.[a-z]+$`)
)

// proofGate refuses a helper's report on a change to the user interface that it never showed:
// no image attached (switchboard_attach) or put in a pull request (upload_image) since its task
// came, and no reason why not. The rules ask for one and small models skip it; the reason,
// when it can't, goes to its parent with the report (proofNote). The runner lists the
// branch's changed files.
func (e *Engine) proofGate(t *store.Thread, a map[string]any) error {
	ui := uiChanges(a)
	if len(ui) == 0 || proofNote(a) != "" || e.showedSomething(t) {
		e.proofAsks.Delete(t.ID)
		return nil
	}
	n := 1
	if v, ok := e.proofAsks.Load(t.ID); ok {
		n = v.(int) + 1
	}
	if n > maxProofAsks { // (asked enough: the report goes, and its coordinator knows it wasn't shown)
		a["not_shown"] = fmt.Sprintf(proofGaveUp+"it didn't show this change on screen after being asked %d times, and gave no reason.", maxProofAsks)
		e.proofAsks.Delete(t.ID) // (its next report with an unshown change is asked again)
		return nil
	}
	e.proofAsks.Store(t.ID, n)
	return fmt.Errorf("Your change touches the user interface (%s), and you haven't shown it. Run the app (offscreen or under Xvfb "+
		"when there's no display: QT_QPA_PLATFORM=offscreen, xvfb-run), take a screenshot of the changed screen, look at it, "+
		"and attach it (switchboard_attach): that's enough; put it in your pull request too when upload_image works for the "+
		"repository (then update_pull_request). Then report again. "+
		"If you really can't, call report again with not_shown saying exactly why (the error output, the missing tool): your "+
		"coordinator gets that with your report", fileList(ui))
}

// maxProofAsks: proofGate refuses a report this many times, then lets it through with a note.
const maxProofAsks = 3

// uiChanges: the user-interface files among the branch's changes (the runner lists them).
func uiChanges(a map[string]any) []string {
	var ui []string
	files, _ := a["changed_files"].([]any)
	for _, f := range files {
		if s, ok := f.(string); ok && uiFile.MatchString(s) && !testFile.MatchString(s) && !notCodePath(s) { // (not a coverage report's HTML)
			ui = append(ui, s)
		}
	}
	return ui
}

// fileList: the first five, and how many more.
func fileList(files []string) string {
	if len(files) > 5 {
		return strings.Join(files[:5], ", ") + fmt.Sprintf(" and %d more", len(files)-5)
	}
	return strings.Join(files, ", ")
}

// showedSomething: since its task came, the chat attached an image or a video, or uploaded
// an image for a pull request.
func (e *Engine) showedSomething(t *store.Thread) bool {
	since := e.taskStart(t) // (a helper started again keeps its earlier pictures)
	if evs, err := e.st.RecentEvents(t.ID, []string{"media"}, 50); err == nil {
		for _, ev := range evs {
			var p struct{ Mime string }
			if ev.ID > since && json.Unmarshal(ev.Payload, &p) == nil && (strings.HasPrefix(p.Mime, "image/") || strings.HasPrefix(p.Mime, "video/")) {
				return true
			}
		}
	}
	evs, err := e.st.RecentEvents(t.ID, []string{"tool_call"}, 500)
	if err != nil {
		return false
	}
	for _, ev := range evs {
		var p struct{ Title, Status string }
		if ev.ID > since && json.Unmarshal(ev.Payload, &p) == nil && p.Status == "completed" && p.Title == "switchboard_upload_image" {
			return true
		}
	}
	return false
}

// proofNote is what the parent reads with a report that couldn't show its change.
func proofNote(a map[string]any) string {
	why, _ := a["not_shown"].(string)
	if why = strings.TrimSpace(why); why == "" {
		return ""
	}
	if rest, ok := strings.CutPrefix(why, proofGaveUp); ok {
		return "\n\nNot shown on screen (Switchboard: " + rest + ")"
	}
	return "\n\nNot shown on screen (the agent's reason): " + clip(why, 1500)
}

// proofGaveUp starts proofGate's own not_shown, when it lets a report through unshown.
const proofGaveUp = "\x00switchboard: "
