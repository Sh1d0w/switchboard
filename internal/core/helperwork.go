package core

import (
	"encoding/json"
	"fmt"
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
func (e *Engine) unfinishedTodos(t *store.Thread) []string {
	raw, err := e.st.Todos(t.ID)
	if err != nil || len(raw) <= 2 {
		return nil
	}
	var items []todoItem
	if json.Unmarshal(raw, &items) != nil {
		return nil
	}
	var open []string
	for _, it := range items {
		if it.Status == "pending" || it.Status == "in_progress" {
			open = append(open, clip(it.Content, 80))
		}
	}
	return open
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
