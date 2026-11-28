package core

import (
	"context"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"os"
	"path"
	"strings"
	"time"

	"switchboard/internal/store"
)

type ToolDef struct {
	Name        string         `json:"name"`
	Description string         `json:"description"`
	InputSchema map[string]any `json:"inputSchema"`
}

func obj(props map[string]any, required ...string) map[string]any {
	if required == nil {
		required = []string{}
	}
	return map[string]any{"type": "object", "properties": props, "required": required}
}

func str(desc string) map[string]any { return map[string]any{"type": "string", "description": desc} }

var allTools = []ToolDef{
	{"spawn_agent", "Start a helper agent with its own container and git branch to do one self-contained task. Returns the helper's id. Afterwards call wait_for_messages to receive its report.",
		obj(map[string]any{"role": str("Short role name, e.g. 'tester', 'backend', 'reviewer'"), "task": str("Complete task description: goal, relevant files, constraints, definition of done"), "model": str("Optional model id; defaults to yours")}, "role", "task")},
	{"send_message", "Send a message to another agent in this project (your parent, a helper, or a sibling).",
		obj(map[string]any{"to": str("Agent id"), "text": str("Message")}, "to", "text")},
	{"wait_for_messages", "Wait for messages or reports from other agents (or the user). Returns as soon as something arrives, or after the timeout. Use this instead of sleep.",
		obj(map[string]any{"timeout_seconds": map[string]any{"type": "integer", "description": "Max seconds to wait (default 90, max 240)"}})},
	{"list_agents", "List the agents in this project with their role, status and model.", obj(map[string]any{})},
	{"report", "Final action of a helper: deliver your result to the agent that started you.",
		obj(map[string]any{"result": str("Summary: what you did, your branch, how you verified it, open issues")}, "result")},
	{"memory_read", "Read a project memory file (e.g. MEMORY.md or notes/build.md).", obj(map[string]any{"path": str("Path ending in .md")}, "path")},
	{"memory_write", "Create or replace a project memory file. Memory is shared by all chats and models of this project.",
		obj(map[string]any{"path": str("Path ending in .md, e.g. MEMORY.md or notes/testing.md"), "content": str("Full new file content"), "reason": str("One-line reason, used as the commit message")}, "path", "content", "reason")},
	{"memory_search", "Keyword search across project memory.", obj(map[string]any{"query": str("Words to find")}, "query")},
	{"memory_list", "List project memory files.", obj(map[string]any{})},
	{"artifact_create", "Create a document the user sees in a side panel: plan, spec, report, mermaid diagram, small HTML page.",
		obj(map[string]any{"title": str("Title"), "kind": map[string]any{"type": "string", "enum": []string{"markdown", "plan", "mermaid", "html", "code"}}, "content": str("Full content")}, "title", "kind", "content")},
	{"artifact_update", "Replace an artifact's content. base_version must be the version you last read; a stale version is rejected so you never overwrite the user's edits.",
		obj(map[string]any{"id": str("Artifact id"), "base_version": map[string]any{"type": "integer"}, "content": str("Full new content"), "title": str("Optional new title")}, "id", "base_version", "content")},
	{"artifact_read", "Read an artifact's current content and version.", obj(map[string]any{"id": str("Artifact id")}, "id")},
	{"artifact_list", "List this project's artifacts.", obj(map[string]any{})},
	{"attach", "Show a file from your workspace to the user (image, video, PDF, any file). The path must be under /work.",
		obj(map[string]any{"path": str("Absolute path under /work"), "caption": str("Optional caption")}, "path")},
	{"ask_user", "Ask the user a question that only they can answer. The answer arrives later as a message; continue with other work meanwhile.",
		obj(map[string]any{"question": str("The question, with options if relevant")}, "question")},
}

func (e *Engine) depth(t *store.Thread) int {
	d := 0
	for cur := t; cur.ParentID != "" && d < 10; d++ {
		p, err := e.st.Thread(cur.ParentID)
		if err != nil {
			break
		}
		cur = p
	}
	return d
}

func (e *Engine) toolsFor(t *store.Thread) []ToolDef {
	var out []ToolDef
	for _, d := range allTools {
		switch d.Name {
		case "report":
			if t.Kind != "sub" {
				continue
			}
		case "spawn_agent":
			if e.depth(t) >= e.cfg.MaxDepth {
				continue
			}
		}
		out = append(out, d)
	}
	return out
}

func (e *Engine) callTool(ctx context.Context, rt *threadRT, t *store.Thread, name string, raw json.RawMessage) (string, error) {
	var a map[string]any
	if len(raw) > 0 {
		if err := json.Unmarshal(raw, &a); err != nil {
			return "", fmt.Errorf("bad arguments: %v", err)
		}
	}
	s := func(k string) string { v, _ := a[k].(string); return strings.TrimSpace(v) }
	n := func(k string) int { v, _ := a[k].(float64); return int(v) }
	allowed := false
	for _, d := range e.toolsFor(t) {
		if d.Name == name {
			allowed = true
		}
	}
	if !allowed {
		return "", fmt.Errorf("tool %q is not available to this agent", name)
	}
	switch name {
	case "spawn_agent":
		child, err := e.Spawn(t, s("role"), s("task"), s("model"))
		if err != nil {
			return "", err
		}
		return fmt.Sprintf("Started helper %s (%s) on its own branch %s. Call wait_for_messages to receive its report.", child.ID, child.Role, "sb/"+child.ID), nil

	case "send_message":
		to, err := e.st.Thread(s("to"))
		if err != nil || to.ProjectID != t.ProjectID {
			return "", fmt.Errorf("no agent %q in this project", s("to"))
		}
		if to.ID == t.ID {
			return "", fmt.Errorf("cannot message yourself")
		}
		if err := e.deliver(t, to, "agent", s("text")); err != nil {
			return "", err
		}
		return "Sent.", nil

	case "wait_for_messages":
		timeout := n("timeout_seconds")
		if timeout <= 0 {
			timeout = 90
		}
		timeout = min(timeout, 240)
		deadline := time.NewTimer(time.Duration(timeout) * time.Second)
		defer deadline.Stop()
		gen := rt.generation()
		for {
			ch := rt.wait()
			if rt.generation() != gen { // the chat was stopped; leave the cancel for the runner
				return "Interrupted by the user. Stop and end your turn.", nil
			}
			mails, err := e.st.TakeMail(t.ID, 20, false)
			if err != nil {
				return "", err
			}
			if len(mails) > 0 {
				return e.formatMail(mails), nil
			}
			select {
			case <-ch:
			case <-deadline.C:
				return e.waitSummary(t), nil
			case <-ctx.Done():
				return "Interrupted.", nil
			}
		}

	case "list_agents":
		threads, err := e.st.Threads(t.ProjectID)
		if err != nil {
			return "", err
		}
		var lines []string
		for _, x := range threads {
			me := ""
			if x.ID == t.ID {
				me = " (you)"
			}
			lines = append(lines, fmt.Sprintf("%s%s kind=%s role=%s status=%s model=%s parent=%s", x.ID, me, x.Kind, x.Role, x.Status, x.ModelID, x.ParentID))
		}
		return strings.Join(lines, "\n"), nil

	case "report":
		parent, err := e.st.Thread(t.ParentID)
		if err != nil {
			return "", fmt.Errorf("no parent to report to")
		}
		if err := e.deliver(t, parent, "report", s("result")); err != nil {
			return "", err
		}
		e.setStatus(t, "done")
		e.Emit(parent.ProjectID, parent.ID, "subagent_finished", map[string]string{"child": t.ID, "role": t.Role}, false)
		return "Report delivered. Your task is complete; end your turn now.", nil

	case "memory_read":
		c, err := e.MemoryRead(t.ProjectID, s("path"))
		if errors.Is(err, store.ErrNotFound) {
			return "", fmt.Errorf("no memory file %q (use memory_list)", s("path"))
		}
		return c, err
	case "memory_write":
		content, ok := a["content"].(string)
		if !ok {
			return "", fmt.Errorf("content is required")
		}
		if err := e.MemoryWrite(t.ProjectID, t.ID, s("path"), content, s("reason")); err != nil {
			return "", err
		}
		return "Saved to project memory: " + s("path"), nil
	case "memory_search":
		hits, err := e.MemorySearch(t.ProjectID, s("query"))
		if err != nil {
			return "", err
		}
		if len(hits) == 0 {
			return "No matches.", nil
		}
		var lines []string
		for _, h := range hits {
			lines = append(lines, h["path"]+":"+h["line"]+": "+h["text"])
		}
		return strings.Join(lines, "\n"), nil
	case "memory_list":
		files, err := e.MemoryList(t.ProjectID)
		return strings.Join(files, "\n"), err

	case "artifact_create":
		content, _ := a["content"].(string)
		ar := &store.Artifact{ProjectID: t.ProjectID, ThreadID: t.ID, Kind: s("kind"), Title: s("title"), Content: content, Author: t.ID}
		if ar.Kind == "" {
			ar.Kind = "markdown"
		}
		if err := e.st.CreateArtifact(ar); err != nil {
			return "", err
		}
		e.Emit(t.ProjectID, t.ID, "artifact", map[string]any{"id": ar.ID, "title": ar.Title, "kind": ar.Kind, "version": ar.Version, "action": "created", "by": t.ID}, false)
		return fmt.Sprintf("Created artifact %s (version 1).", ar.ID), nil
	case "artifact_update":
		content, _ := a["content"].(string)
		if cur, err := e.st.Artifact(s("id"), 0); err != nil || cur.ProjectID != t.ProjectID {
			return "", fmt.Errorf("no artifact %q", s("id"))
		}
		ar, err := e.st.UpdateArtifact(s("id"), n("base_version"), content, t.ID, s("title"))
		if errors.Is(err, store.ErrConflict) {
			return "", fmt.Errorf("artifact %s is at version %d, not %d (the user may have edited it). Read it again, merge, and retry", ar.ID, ar.Version, n("base_version"))
		} else if err != nil {
			return "", err
		}
		e.Emit(t.ProjectID, t.ID, "artifact", map[string]any{"id": ar.ID, "title": ar.Title, "kind": ar.Kind, "version": ar.Version, "action": "updated", "by": t.ID}, false)
		return fmt.Sprintf("Updated %s to version %d.", ar.ID, ar.Version), nil
	case "artifact_read":
		ar, err := e.st.Artifact(s("id"), 0)
		if err != nil || ar.ProjectID != t.ProjectID {
			return "", fmt.Errorf("no artifact %q", s("id"))
		}
		return fmt.Sprintf("id: %s\ntitle: %s\nkind: %s\nversion: %d\nlast edited by: %s\n\n%s", ar.ID, ar.Title, ar.Kind, ar.Version, ar.Author, ar.Content), nil
	case "artifact_list":
		list, err := e.st.Artifacts(t.ProjectID)
		if err != nil {
			return "", err
		}
		var lines []string
		for _, ar := range list {
			lines = append(lines, fmt.Sprintf("%s v%d [%s] %s", ar.ID, ar.Version, ar.Kind, ar.Title))
		}
		if len(lines) == 0 {
			return "No artifacts yet.", nil
		}
		return strings.Join(lines, "\n"), nil

	case "attach":
		// The in-container MCP server reads the file and sends it base64-encoded.
		data, err := base64.StdEncoding.DecodeString(s("data_b64"))
		if err != nil || len(data) == 0 {
			return "", fmt.Errorf("could not read %s", s("path"))
		}
		if len(data) > 50<<20 {
			return "", fmt.Errorf("file too large (max 50 MB)")
		}
		blob, err := e.PutBlob(t.ProjectID, path.Base(s("path")), data)
		if err != nil {
			return "", err
		}
		e.Emit(t.ProjectID, t.ID, "media", map[string]any{"sha": blob.SHA, "mime": blob.Mime, "name": blob.Name, "size": blob.Size, "caption": s("caption")}, false)
		return "Shown to the user: " + blob.Name, nil

	case "ask_user":
		it := &store.InboxItem{ProjectID: t.ProjectID, ThreadID: t.ID, Kind: "question", Body: s("question")}
		if err := e.st.PutInbox(it); err != nil {
			return "", err
		}
		e.Emit(t.ProjectID, t.ID, "question", map[string]string{"id": it.ID, "text": it.Body}, false)
		return "Question sent to the user (" + it.ID + "). Their answer will arrive as a message; continue with anything that doesn't depend on it.", nil
	}
	return "", fmt.Errorf("unknown tool %q", name)
}

func (e *Engine) waitSummary(t *store.Thread) string {
	kids, _ := e.st.Children(t.ID)
	if len(kids) == 0 {
		return "No new messages yet."
	}
	var s []string
	for _, k := range kids {
		s = append(s, fmt.Sprintf("%s (%s): %s", k.ID, k.Role, k.Status))
	}
	return "No new messages yet. Helpers: " + strings.Join(s, "; ") + ". Call wait_for_messages again to keep waiting."
}

// MainThread returns the project's main chat (its orchestrator), creating it if needed.
func (e *Engine) MainThread(projectID string) (*store.Thread, error) {
	l := e.lock("main:" + projectID)
	l.Lock()
	defer l.Unlock()
	p, err := e.st.Project(projectID)
	if err != nil {
		return nil, err
	}
	threads, err := e.st.Threads(projectID)
	if err != nil {
		return nil, err
	}
	for i := range threads {
		if threads[i].Kind == "orchestrator" && threads[i].ParentID == "" {
			return &threads[i], nil
		}
	}
	if p.DefaultModel == "" {
		return nil, fmt.Errorf("pick a default model for the project first")
	}
	t := &store.Thread{ProjectID: p.ID, Kind: "orchestrator", Title: p.Name, ModelID: p.DefaultModel}
	if err := e.st.CreateThread(t); err != nil {
		return nil, err
	}
	e.Emit(p.ID, t.ID, "thread", t, false)
	return t, nil
}

// Spawn creates a helper chat under parent and starts it on its task.
func (e *Engine) Spawn(parent *store.Thread, role, task, modelID string) (*store.Thread, error) {
	if task == "" {
		return nil, fmt.Errorf("task is required")
	}
	if e.depth(parent) >= e.cfg.MaxDepth {
		return nil, fmt.Errorf("helpers cannot start more helpers at this depth")
	}
	threads, err := e.st.Threads(parent.ProjectID)
	if err != nil {
		return nil, err
	}
	active := 0 // helpers doing work right now; idle or finished ones don't count
	for _, x := range threads {
		if x.Kind == "sub" && (x.Status == "running" || x.Status == "starting") {
			active++
		}
	}
	if active >= e.cfg.MaxActive {
		return nil, fmt.Errorf("%d helpers are already active in this project (limit %d); wait for one to report", active, e.cfg.MaxActive)
	}
	if modelID == "" {
		modelID = parent.ModelID
	} else if _, err := e.st.Model(modelID); err != nil {
		return nil, fmt.Errorf("unknown model %q", modelID)
	}
	if role == "" {
		role = "helper"
	}
	child := &store.Thread{ProjectID: parent.ProjectID, ParentID: parent.ID, Kind: "sub", Role: role, Title: role, ModelID: modelID}
	if err := e.st.CreateThread(child); err != nil {
		return nil, err
	}
	e.Emit(child.ProjectID, child.ID, "thread", child, false)
	e.Emit(parent.ProjectID, parent.ID, "subagent_started", map[string]string{"child": child.ID, "role": role, "model": modelID, "task": task}, false)
	body := fmt.Sprintf("Task from %s:\n\n%s", e.agentLabel(parent.ID), task)
	e.Emit(child.ProjectID, child.ID, "agent_message", map[string]string{"from": parent.ID, "to": child.ID, "text": body}, false)
	if err := e.st.PutMail(&store.Mail{ThreadID: child.ID, FromThread: parent.ID, Kind: "system", Body: body}); err != nil {
		return nil, err
	}
	e.wake(child.ID)
	return child, nil
}

// deliver puts a message in the recipient's mailbox and shows it in both chats.
func (e *Engine) deliver(from, to *store.Thread, kind, text string) error {
	if text == "" {
		return fmt.Errorf("empty message")
	}
	payload := map[string]string{"from": from.ID, "to": to.ID, "text": text, "kind": kind}
	e.Emit(from.ProjectID, from.ID, "agent_message", payload, false)
	e.Emit(to.ProjectID, to.ID, "agent_message", payload, false)
	if err := e.st.PutMail(&store.Mail{ThreadID: to.ID, FromThread: from.ID, Kind: kind, Body: text}); err != nil {
		return err
	}
	if to.Status == "done" || to.Status == "stopped" {
		e.setStatus(to, "idle")
	}
	e.wake(to.ID)
	return nil
}

// AnswerInbox records the user's answer and delivers it to the asking agent.
func (e *Engine) AnswerInbox(id, answer string) error {
	it, err := e.st.AnswerInbox(id, answer)
	if err != nil {
		return err
	}
	e.Emit(it.ProjectID, it.ThreadID, "answer", map[string]string{"id": it.ID, "question": it.Body, "text": answer}, false)
	if err := e.st.PutMail(&store.Mail{ThreadID: it.ThreadID, FromThread: "user", Kind: "answer", Body: "Q: " + it.Body + "\nA: " + answer}); err != nil {
		return err
	}
	e.wake(it.ThreadID)
	return nil
}

// PutBlob stores content-addressed bytes and records metadata.
func (e *Engine) PutBlob(projectID, name string, data []byte) (*store.Blob, error) {
	sum := sha256.Sum256(data)
	sha := hex.EncodeToString(sum[:])
	p := e.BlobPath(sha)
	if _, err := os.Stat(p); err != nil {
		tmp := p + ".tmp"
		if err := os.WriteFile(tmp, data, 0o600); err != nil {
			return nil, err
		}
		if err := os.Rename(tmp, p); err != nil {
			return nil, err
		}
	}
	mime := http.DetectContentType(data)
	switch strings.ToLower(path.Ext(name)) { // DetectContentType misses some media
	case ".svg":
		mime = "image/svg+xml"
	case ".mp4":
		mime = "video/mp4"
	case ".webm":
		mime = "video/webm"
	case ".md":
		mime = "text/markdown; charset=utf-8"
	}
	b := &store.Blob{SHA: sha, Mime: mime, Size: int64(len(data)), Name: name, ProjectID: projectID}
	return b, e.st.PutBlob(b)
}
