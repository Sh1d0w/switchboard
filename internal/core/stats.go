package core

import (
	"bytes"
	"encoding/json"
	"sync"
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

var chatStats sync.Map // thread id -> ChatStats

func (e *Engine) Stats(threadID string) (ChatStats, bool) {
	v, ok := chatStats.Load(threadID)
	if !ok {
		return ChatStats{}, false
	}
	return v.(ChatStats), true
}

// modelStats updates a chat's stats after one of its agent's steps.
func (e *Engine) modelStats(t *store.Thread, m *store.Model, u tokenUsage, tm timing, agentStep bool) {
	if !agentStep { // titles, compaction summaries: not the conversation itself
		return
	}
	limit, known := m.Caps.ContextLimit()
	prev, _ := e.Stats(t.ID)
	s := ChatStats{Model: m.ID, Context: u.input + u.cached + u.cacheWrite + u.output, Limit: limit, Known: known, Output: u.output, Compact: prev.Compact}
	if !tm.first.IsZero() {
		s.TTFT = tm.first.Sub(tm.start).Milliseconds()
		if gen := tm.end.Sub(tm.first); gen > 200*time.Millisecond && u.output > 0 {
			s.TPS = float64(u.output) / gen.Seconds()
		}
	}
	chatStats.Store(t.ID, s)
	e.Emit(t.ProjectID, t.ID, "chat_stats", s, true)
}

// compacting records that the agent is summarising its conversation to free context.
// The chat shows the summary that follows as this compaction, not as an answer.
func (e *Engine) compacting(t *store.Thread) {
	s, _ := e.Stats(t.ID)
	s.Compact++
	chatStats.Store(t.ID, s)
	e.Emit(t.ProjectID, t.ID, "context_compacted", map[string]any{"from": s.Context, "limit": s.Limit}, false)
}

// OpenCode (1.19) compacts with a request whose last message holds the conversation in
// <conversation> tags and asks for an "anchored summary" (or updates a <prior-summary>).
var compactionMarkers = [][]byte{[]byte("anchored summary"), []byte("<prior-summary>")}

// isCompaction tells OpenCode's compaction request from the agent's own steps.
func isCompaction(body []byte) bool {
	if !bytes.Contains(body, []byte("<conversation>")) {
		return false
	}
	var req struct {
		Messages []json.RawMessage `json:"messages"` // OpenAI-style and Anthropic
		Input    []json.RawMessage `json:"input"`    // OpenAI Responses
		Contents []json.RawMessage `json:"contents"` // Google
	}
	if json.Unmarshal(body, &req) != nil {
		return false
	}
	for _, list := range [][]json.RawMessage{req.Messages, req.Input, req.Contents} {
		if len(list) == 0 {
			continue
		}
		last := list[len(list)-1]
		for _, m := range compactionMarkers {
			if bytes.Contains(last, m) && bytes.Contains(last, []byte("<conversation>")) {
				return true
			}
		}
		return false
	}
	return false
}
