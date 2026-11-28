package core

import (
	"strings"
	"time"

	"switchboard/internal/store"
)

// ChatStats is what the chat shows about its model: how full the context is, and how fast
// the model answers. Measured by the gateway on every agent step.
type ChatStats struct {
	Model   string  `json:"model"`
	Context int64   `json:"context"` // tokens in the conversation after the last step
	Limit   int     `json:"limit"`   // the model's context size
	Known   bool    `json:"known"`   // false: Limit is the default, not the model's
	Output  int64   `json:"output"`  // tokens the last step wrote
	TPS     float64 `json:"tps"`     // its output tokens per second, from the first token
	TTFT    int64   `json:"ttft_ms"` // time to its first token
	Compact int     `json:"compactions"`
}

func (e *Engine) Stats(threadID string) (ChatStats, bool) {
	e.statsMu.Lock()
	defer e.statsMu.Unlock()
	s, ok := e.stats[threadID]
	return s, ok
}

// modelStats updates a chat's stats after one of its agent's steps.
func (e *Engine) modelStats(t *store.Thread, m *store.Model, u tokenUsage, tm timing, agentStep bool) {
	if !agentStep { // titles and other side requests: not the conversation itself
		return
	}
	limit, known := m.Caps.ContextLimit()
	e.statsMu.Lock()
	s := ChatStats{Model: m.ID, Context: u.input + u.cached + u.cacheWrite + u.output, Limit: limit, Known: known, Output: u.output, Compact: e.stats[t.ID].Compact}
	if !tm.first.IsZero() {
		s.TTFT = tm.first.Sub(tm.start).Milliseconds()
		if gen := tm.end.Sub(tm.first); gen > 200*time.Millisecond && u.output > 0 {
			s.TPS = float64(u.output) / gen.Seconds()
		}
	}
	e.stats[t.ID] = s
	e.statsMu.Unlock()
	e.Emit(t.ProjectID, t.ID, "chat_stats", s, true)
}

// compacted records that the agent summarised its conversation to free context. The event
// carries the summary, so the chat shows the agent's message with that text as this
// compaction (whichever arrives first); a compaction that wrote nothing isn't shown.
func (e *Engine) compacted(t *store.Thread, summary string) {
	summary = strings.TrimSpace(summary)
	if summary == "" {
		return
	}
	e.statsMu.Lock()
	s := e.stats[t.ID]
	s.Compact++
	e.stats[t.ID] = s
	e.statsMu.Unlock()
	e.Emit(t.ProjectID, t.ID, "context_compacted", map[string]any{"from": s.Context, "limit": s.Limit, "summary": summary}, false)
}
