package core

import (
	"archive/zip"
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"regexp"
	"strings"
	"time"

	"switchboard/internal/store"
)

// An export: chats as readable transcripts in a zip, for looking into what a model did
// (local models above all). Each chat is chats/<project>/<date>-<title>-<id>/transcript.md,
// and manifest.json lists them. The events are written as the store has them: secrets were
// masked when they were recorded, and nothing else is changed.

// ExportManifest is the zip's manifest.json.
type ExportManifest struct {
	Format   int                `json:"format"`
	Server   string             `json:"server"`
	Created  int64              `json:"created"`
	Filter   store.ExportFilter `json:"filter"`
	Chats    []ExportEntry      `json:"chats"`
	Redacted string             `json:"redacted"`
}

// ExportEntry is one chat in the manifest: what says what it was, not where it ran.
type ExportEntry struct {
	ID         string   `json:"id"`
	ProjectID  string   `json:"project_id"`
	Project    string   `json:"project"`
	ParentID   string   `json:"parent_id,omitempty"`
	Kind       string   `json:"kind"`
	Role       string   `json:"role,omitempty"`
	Title      string   `json:"title"`
	ModelID    string   `json:"model_id"`
	Models     []string `json:"models"`
	Effort     string   `json:"effort,omitempty"`
	Status     string   `json:"status"`
	Archived   bool     `json:"archived"`
	Created    int64    `json:"created"`
	LastActive int64    `json:"last_active"`
	Events     int      `json:"events"`
	Path       string   `json:"path"`
}

const exportPageSize = 5000

// Export writes the chats the filter picks as a zip to w. Nothing is buffered beyond one
// chat's page of events; an error after the first byte leaves the zip unfinished.
func (e *Engine) Export(w io.Writer, f store.ExportFilter) error {
	chats, err := e.st.ExportChats(f)
	if err != nil {
		return err
	}
	names := map[string]string{}
	if ps, err := e.st.Projects(); err == nil {
		for _, p := range ps {
			names[p.ID] = p.Name
		}
	}
	zw := zip.NewWriter(w)
	m := ExportManifest{Format: 1, Server: Build, Created: time.Now().UnixMilli(), Filter: f, Chats: []ExportEntry{},
		Redacted: "Secret values of each project were masked (•••) when the events were recorded; nothing else is removed."}
	for _, c := range chats {
		project := names[c.ProjectID]
		if project == "" {
			project = c.ProjectID
		}
		// (titles are written by models, from what they saw: masked like the events were)
		c.Title, c.Role = e.maskText(c.ProjectID, c.Title), e.maskText(c.ProjectID, c.Role)
		project = e.maskText(c.ProjectID, project)
		dir := "chats/" + fileSlug(project, 40) + "/" + time.UnixMilli(c.Created).UTC().Format("2006-01-02") + "-" + fileSlug(c.Title, 50) + "-" + c.ID
		path := dir + "/transcript.md"
		fw, err := zw.CreateHeader(&zip.FileHeader{Name: path, Method: zip.Deflate, Modified: time.UnixMilli(c.LastActive)})
		if err != nil {
			return err
		}
		if err := e.writeTranscript(fw, c, project); err != nil {
			return err
		}
		m.Chats = append(m.Chats, ExportEntry{ID: c.ID, ProjectID: c.ProjectID, Project: project, ParentID: c.ParentID, Kind: c.Kind,
			Role: c.Role, Title: c.Title, ModelID: c.ModelID, Models: c.Models, Effort: c.Effort, Status: c.Status,
			Archived: c.Archived, Created: c.Created, LastActive: c.LastActive, Events: c.Events, Path: path})
	}
	fw, err := zw.Create("manifest.json")
	if err != nil {
		return err
	}
	enc := json.NewEncoder(fw)
	enc.SetIndent("", "  ")
	if err := enc.Encode(m); err != nil {
		return err
	}
	return zw.Close()
}

func (e *Engine) writeTranscript(w io.Writer, c store.ExportChat, project string) error {
	var b bytes.Buffer
	title := c.Title
	if title == "" {
		title = c.Role
	}
	if title == "" {
		title = c.ID
	}
	fmt.Fprintf(&b, "# %s\n\n", oneLineMD(title))
	row := func(k, v string) {
		if v != "" {
			fmt.Fprintf(&b, "- **%s:** %s\n", k, v)
		}
	}
	kind := c.Kind
	if c.Role != "" {
		kind += ", " + c.Role
	}
	row("Chat", "`"+c.ID+"` ("+kind+")")
	row("Project", project+" (`"+c.ProjectID+"`)")
	if c.ParentID != "" {
		row("Started by", "`"+c.ParentID+"`")
	}
	row("Model", "`"+c.ModelID+"`")
	if len(c.Models) > 1 || (len(c.Models) == 1 && c.Models[0] != c.ModelID) {
		row("Models used", "`"+strings.Join(c.Models, "`, `")+"`")
	}
	row("Effort", c.Effort)
	row("Created", stamp(c.Created))
	row("Last active", stamp(c.LastActive))
	row("Status", c.Status)
	row("Events", fmt.Sprint(c.Events))
	b.WriteString("\n---\n")
	if _, err := w.Write(b.Bytes()); err != nil {
		return err
	}
	var since int64
	for {
		evs, err := e.st.Events("", c.ID, since, exportPageSize)
		if err != nil {
			return err
		}
		b.Reset()
		for _, ev := range evs {
			renderEvent(&b, ev)
			since = ev.ID
		}
		if _, err := w.Write(b.Bytes()); err != nil {
			return err
		}
		if len(evs) < exportPageSize {
			return nil
		}
	}
}

// renderEvent writes one stored event as Markdown (nothing for kinds that say nothing about
// what the model did).
func renderEvent(b *bytes.Buffer, ev store.Event) {
	var p map[string]any
	_ = json.Unmarshal(ev.Payload, &p)
	s := func(k string) string {
		switch v := p[k].(type) {
		case string:
			return v
		case nil:
			return ""
		default:
			j, _ := json.Marshal(v)
			return string(j)
		}
	}
	at := stamp(ev.TS)
	head := func(who string) { fmt.Fprintf(b, "\n### %s · %s\n\n", who, at) }
	note := func(text string) { fmt.Fprintf(b, "\n> %s · %s\n", text, at) }
	switch ev.Type {
	case "user_message":
		head("User")
		b.WriteString(strings.TrimSpace(s("text")) + "\n")
	case "assistant_text":
		head("Assistant")
		b.WriteString(strings.TrimSpace(s("text")) + "\n")
	case "reasoning":
		fmt.Fprintf(b, "\n<details><summary>Reasoning · %s</summary>\n\n%s\n</details>\n", at, fenced(s("text"), "text"))
	case "tool_call":
		status := s("status")
		mark := "✓"
		if status == "failed" {
			mark = "✗"
		}
		fmt.Fprintf(b, "\n<details><summary>%s Tool: %s (%s, %s) · %s</summary>\n\n", mark, htmlEsc(oneLineMD(s("title"))), htmlEsc(s("kind")), htmlEsc(status), at)
		b.WriteString("Input:\n\n" + fenced(prettyJSON(s("input")), "json"))
		if out := s("output"); out != "" {
			b.WriteString("\nOutput:\n\n" + fenced(out, "text"))
		}
		b.WriteString("</details>\n")
	case "agent_message":
		head(fmt.Sprintf("Message %s → %s (%s)", s("from"), s("to"), s("kind")))
		b.WriteString(strings.TrimSpace(s("text")) + "\n")
	case "error":
		note("**Error:** " + oneLineMD(s("message")))
	case "warning":
		note("**Warning:** " + oneLineMD(s("message")))
	case "rate_limited":
		note(fmt.Sprintf("**Rate limited** by %s (retry after %s s)", s("provider"), s("retry_after")))
	case "egress_blocked":
		note(fmt.Sprintf("**Network blocked:** %s (%s)", s("host"), s("reason")))
	case "handoff":
		note(fmt.Sprintf("**Model changed:** `%s` → `%s` %s", s("from"), s("to"), oneLineMD(s("reason"))))
	case "context_compacted":
		note(fmt.Sprintf("**Context compacted** (was %s tokens, limit %s)", s("from"), s("limit")))
		if sum := s("summary"); sum != "" {
			fmt.Fprintf(b, "\n<details><summary>Summary</summary>\n\n%s\n</details>\n", fenced(sum, "text"))
		}
	case "run_started":
		note("Turn started")
	case "run_finished":
		line := "Turn finished"
		if r := s("stop_reason"); r != "" {
			line += ": " + r
		}
		if u := s("usage"); u != "" && u != "null" {
			line += " · usage `" + u + "`"
		}
		note(line)
	case "subagent_started":
		note(fmt.Sprintf("Started agent `%s` (%s) on `%s`", s("child"), s("role"), s("model")))
	case "subagent_finished":
		note(fmt.Sprintf("Agent `%s` (%s) reported", s("child"), s("role")))
	case "advice":
		head("Advisor (" + s("model") + ")")
		b.WriteString("Question: " + strings.TrimSpace(s("question")) + "\n\n" + strings.TrimSpace(s("advice")) + "\n")
	}
}

func stamp(ms int64) string {
	if ms <= 0 {
		return ""
	}
	return time.UnixMilli(ms).UTC().Format("2006-01-02 15:04:05Z")
}

// fenced puts text in a code block whose fence no run of backticks inside it can close.
func fenced(text, lang string) string {
	n, run := 3, 0
	for _, r := range text {
		if r == '`' {
			run++
			if run >= n {
				n = run + 1
			}
		} else {
			run = 0
		}
	}
	f := strings.Repeat("`", n)
	return f + lang + "\n" + strings.TrimRight(text, "\n") + "\n" + f + "\n"
}

func prettyJSON(s string) string {
	var v any
	if json.Unmarshal([]byte(s), &v) != nil {
		return s
	}
	b, err := json.MarshalIndent(v, "", "  ")
	if err != nil {
		return s
	}
	return string(b)
}

func oneLineMD(s string) string { return strings.Join(strings.Fields(s), " ") }

func htmlEsc(s string) string {
	return strings.NewReplacer("&", "&amp;", "<", "&lt;", ">", "&gt;").Replace(s)
}

var slugBad = regexp.MustCompile(`[^a-z0-9]+`)

// fileSlug is a file name part made of ASCII letters, digits and dashes, at most n long.
func fileSlug(s string, n int) string {
	s = strings.Trim(slugBad.ReplaceAllString(strings.ToLower(s), "-"), "-")
	if len(s) > n {
		s = strings.TrimRight(s[:n], "-")
	}
	if s == "" {
		s = "untitled"
	}
	return s
}
