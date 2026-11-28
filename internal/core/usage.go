package core

import (
	"encoding/json"
	"strconv"
	"sync"
	"time"

	"switchboard/internal/store"
)

// recordUsage stores the tokens a turn used, as the agent reported them at its end.
func (e *Engine) recordUsage(t *store.Thread, payload json.RawMessage) {
	var p struct {
		Usage struct {
			Input  int64 `json:"inputTokens"`
			Output int64 `json:"outputTokens"`
			Cached int64 `json:"cachedReadTokens"`
		} `json:"usage"`
	}
	if json.Unmarshal(payload, &p) != nil || p.Usage.Input+p.Usage.Output == 0 {
		return
	}
	_ = e.st.AddUsage(t.ProjectID, t.ID, t.ModelID, p.Usage.Input, p.Usage.Output, p.Usage.Cached)
}

// UsageReport is usage per project and model with its cost (when the model has prices).
type UsageReport struct {
	store.Usage
	Cost float64 `json:"cost"`
}

func (e *Engine) Usage(days int) ([]UsageReport, error) {
	rows, err := e.st.UsageSince(time.Now().AddDate(0, 0, -days).UnixMilli())
	if err != nil {
		return nil, err
	}
	out := []UsageReport{}
	for _, u := range rows {
		r := UsageReport{Usage: u}
		if m, err := e.st.Model(u.ModelID); err == nil {
			r.Cost = (float64(u.Input)*m.Caps.PriceIn + float64(u.Output)*m.Caps.PriceOut) / 1e6
		}
		out = append(out, r)
	}
	return out, nil
}

var rateNotes sync.Map // thread id -> time of the last rate-limit notice

// rateLimited tells the chat its provider is limiting requests (OpenCode retries by itself);
// at most once a minute per chat.
func (e *Engine) rateLimited(t *store.Thread, pv *store.Provider, retryAfter string) {
	now := time.Now()
	if last, ok := rateNotes.Load(t.ID); ok && now.Sub(last.(time.Time)) < time.Minute {
		return
	}
	rateNotes.Store(t.ID, now)
	secs, _ := strconv.Atoi(retryAfter)
	e.Emit(t.ProjectID, t.ID, "rate_limited", map[string]any{"provider": pv.Name, "retry_after": secs}, false)
}
