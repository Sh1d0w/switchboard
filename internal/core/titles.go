package core

import (
	"context"
	"log"
	"net"
	"net/url"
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

// skipPreamble drops a leading context sentence such as "In the repo /work/x (Go daemon).",
// which every delegated task starts with and which says nothing about the task itself.
func skipPreamble(ln string) string {
	if !strings.HasPrefix(strings.ToLower(ln), "in the repo") {
		return ln
	}
	depth := 0
	for i, r := range ln {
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
// background. Failures keep the fallback title.
func (e *Engine) autoTitle(t *store.Thread, task string) {
	e.goBG(func() {
		ctx, cancel := context.WithTimeout(e.bgCtx, 90*time.Second)
		defer cancel()
		m, err := e.st.Model(t.ModelID)
		if err != nil {
			return
		}
		pv, err := e.st.Provider(m.ProviderID)
		if err != nil || selfHosted(pv) {
			return // (the request would evict a chat's cached prompt on the same GPU; the fallback title stays)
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

// selfHosted: a model server on this computer, the LAN or the tailnet (one GPU that every
// chat shares, with a small prompt cache), as opposed to a vendor's or a hosted API.
func selfHosted(pv *store.Provider) bool {
	if pv.Kind != "openai-compatible" {
		return false
	}
	u, err := url.Parse(pv.BaseURL)
	if err != nil {
		return false
	}
	h := strings.ToLower(u.Hostname())
	if h == "localhost" || strings.HasSuffix(h, ".ts.net") || strings.HasSuffix(h, ".local") || strings.HasSuffix(h, ".lan") || !strings.Contains(h, ".") {
		return true
	}
	if ip := net.ParseIP(h); ip != nil {
		return ip.IsLoopback() || ip.IsPrivate() || ip.IsLinkLocalUnicast() || (ip.To4() != nil && ip.To4()[0] == 100 && ip.To4()[1]&0xc0 == 64) // (tailnet 100.64/10)
	}
	return false
}
