package core

import (
	"context"
	"log"
	"strings"
	"time"
	"unicode"

	"switchboard/internal/store"
)

// roleTag is " (role)" after an agent's id or name, or "" for the default role ("agent",
// "helper" in older chats), so nothing reads "agent … (agent)".
func roleTag(role string) string {
	if role == "" || role == "agent" || role == "helper" {
		return ""
	}
	return " (" + role + ")"
}

// fallbackTitle names a helper right away from the first meaningful line of its task; the
// model-written title replaces it a moment later.
func fallbackTitle(role, task string) string {
	lines := strings.Split(task, "\n")
	t := ""
	for _, ln := range lines {
		ln = strings.TrimSpace(ln)
		if ln == "" {
			continue
		}
		ln = strings.TrimLeft(ln, "#*- ")
		if ln == "" {
			continue
		}
		if ln = skipPreamble(ln); ln == "" {
			continue
		}
		t = strings.TrimRight(ln, ".,:;")
		break
	}
	if t == "" {
		return role
	}
	return plainTitle(clip(t, 60))
}

// skipPreamble drops a leading context sentence such as "In the repo /work/x (Go daemon)." or
// "Repo: /work/x (desktop).", which delegated tasks start with and which says nothing about
// the task itself.
func skipPreamble(ln string) string {
	lower, start := strings.ToLower(ln), -1
	for _, p := range []string{"in the repo", "in repo ", "repo:", "repos:", "repository:", "repositories:"} {
		if strings.HasPrefix(lower, p) {
			start = len(p)
			break
		}
	}
	if start < 0 {
		return ln
	}
	depth := 0
	for i, r := range ln {
		if i < start {
			continue
		}
		switch r {
		case '(':
			depth++
		case ')':
			depth--
		case '.', ':':
			if depth <= 0 && (i+1 == len(ln) || ln[i+1] == ' ') {
				return strings.TrimSpace(ln[i+1:])
			}
		}
	}
	return ""
}

// plainTitle drops markup characters and control characters: titles are plain text.
func plainTitle(s string) string {
	return strings.Map(func(r rune) rune {
		if r == '<' || r == '>' || unicode.IsControl(r) {
			return -1
		}
		return r
	}, s)
}

func clip(s string, n int) string {
	r := []rune(s)
	if len(r) <= n {
		return s
	}
	return strings.TrimSpace(string(r[:n-1])) + "…"
}

// cleanTitle keeps the first line of a model reply, without quotes, markdown or a trailing
// full stop.
func cleanTitle(s string) string {
	s = strings.TrimSpace(s)
	if i := strings.IndexByte(s, '\n'); i >= 0 {
		s = s[:i]
	}
	s = strings.TrimPrefix(s, "Title:")
	s = strings.Trim(plainTitle(s), " \"'`*#_.")
	return clip(strings.TrimSpace(s), 60)
}

// autoTitle asks the chat's own model for a short title for a helper's task, in the
// background, self-hosted ones too (a short request: with room for parallel requests on the
// model server it doesn't evict another chat's cached prompt). Failures keep the fallback title.
func (e *Engine) autoTitle(t *store.Thread, task string) {
	e.goBG(func() {
		ctx, cancel := context.WithTimeout(e.bgCtx, 90*time.Second)
		defer cancel()
		m, err := e.st.Model(t.ModelID)
		if err != nil {
			return
		}
		pv, err := e.st.Provider(m.ProviderID)
		if err != nil {
			return
		}
		ans, used, err := complete(ctx, pv, m.Name,
			"You write short titles for tasks. Name the task's main topic (what is to be done), ignoring context such as which repository or project it is in. Reply with only the title: 2 to 6 words, sentence case, no quotes, no final full stop. Examples: Screenshot the app; Fix Latest pill; Fix Agents panel race.",
			clip(task, 3000))
		if err != nil {
			log.Printf("title for %s: %v", t.ID, err)
			return
		}
		// the chat's to pay, like its own requests
		e.recordUsage(t, m, used.normalise(kindOf(pv)))
		title := cleanTitle(stripThinking(ans))
		if len([]rune(title)) < 3 {
			return
		}
		if changed, err := e.st.SetTitleIf(t.ID, t.Title, title); err != nil || !changed {
			return
		}
		if cur, err := e.st.Thread(t.ID); err == nil {
			e.Emit(cur.ProjectID, cur.ID, "thread", cur, false)
		}
	})
}

// stripThinking drops a <think>…</think> block some models put before their answer.
func stripThinking(s string) string {
	if i := strings.LastIndex(s, "</think>"); i >= 0 {
		return s[i+len("</think>"):]
	}
	return s
}

// SetArchived files a chat away (or brings it back) and tells clients.
func (e *Engine) SetArchived(threadID string, archived bool) error {
	t, err := e.st.Thread(threadID)
	if err != nil {
		return err
	}
	// (a chat brought back also forgets a done mark and what was known of its disk)
	if t.Archived == archived && (archived || t.Disk == "" && t.DoneBy == "") {
		return nil
	}
	if err := e.st.SetArchived(t.ID, archived); err != nil {
		return err
	}
	t.Archived, t.Disk, t.DoneBy = archived, "", ""
	e.Emit(t.ProjectID, t.ID, "thread", t, false)
	return nil
}
