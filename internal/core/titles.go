package core

import (
	"context"
	"encoding/json"
	"log"
	"strings"
	"time"
	"unicode"

	"switchboard/internal/store"
)

// fallbackTitle names a helper right away from its role and the start of its task; the
// model-written title replaces it a moment later.
func fallbackTitle(role, task string) string {
	words := strings.Fields(task)
	if len(words) > 7 {
		words = words[:7]
	}
	t := strings.TrimRight(strings.Join(words, " "), ".,:;")
	if t == "" {
		return role
	}
	return plainTitle(clip(role+": "+t, 60))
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
	go func() {
		ctx, cancel := context.WithTimeout(context.Background(), 90*time.Second)
		defer cancel()
		m, err := e.st.Model(t.ModelID)
		if err != nil {
			return
		}
		pv, err := e.st.Provider(m.ProviderID)
		if err != nil {
			return
		}
		b, err := providerRequest(ctx, pv, "POST", "/chat/completions", map[string]any{
			"model":       m.Name,
			"max_tokens":  600, // reasoning models think first
			"temperature": 0.2,
			"messages": []map[string]string{
				{"role": "system", "content": "You write short titles for tasks. Reply with only the title: 3 to 6 words, sentence case, no quotes, no final full stop."},
				{"role": "user", "content": clip(task, 3000)},
			},
		})
		if err != nil {
			log.Printf("title for %s: %v", t.ID, err)
			return
		}
		var r struct {
			Choices []struct {
				Message struct {
					Content string `json:"content"`
				} `json:"message"`
			} `json:"choices"`
		}
		if json.Unmarshal(b, &r) != nil || len(r.Choices) == 0 {
			return
		}
		title := cleanTitle(stripThinking(r.Choices[0].Message.Content))
		if len([]rune(title)) < 3 {
			return
		}
		if changed, err := e.st.SetTitleIf(t.ID, t.Title, title); err != nil || !changed {
			return
		}
		if cur, err := e.st.Thread(t.ID); err == nil {
			e.Emit(cur.ProjectID, cur.ID, "thread", cur, false)
		}
	}()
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
	if t.Archived == archived {
		return nil
	}
	if err := e.st.SetArchived(t.ID, archived); err != nil {
		return err
	}
	t.Archived = archived
	e.Emit(t.ProjectID, t.ID, "thread", t, false)
	return nil
}
