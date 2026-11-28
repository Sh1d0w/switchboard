package core

import (
	"strconv"
	"time"

	"switchboard/internal/store"
)

// recordUsage stores one model response's tokens (measured by the gateway) with its cost at
// the model's current prices.
func (e *Engine) recordUsage(t *store.Thread, m *store.Model, u tokenUsage) {
	if u.input+u.output+u.cached+u.cacheWrite == 0 {
		return
	}
	c := m.Caps
	cachedPrice := c.PriceCached
	if cachedPrice == 0 {
		cachedPrice = c.PriceIn
	}
	cost := (float64(u.input+u.cacheWrite)*c.PriceIn + float64(u.cached)*cachedPrice + float64(u.output)*c.PriceOut) / 1e6
	_ = e.st.AddUsage(store.Usage{ProjectID: t.ProjectID, ThreadID: t.ID, ModelID: m.ID,
		Input: u.input, Output: u.output, Cached: u.cached, CacheWrite: u.cacheWrite, Cost: cost})
}

// Usage sums usage per project and model since local midnight days-1 days ago (days=1 is
// today).
func (e *Engine) Usage(days int) ([]store.Usage, error) {
	y, mo, d := time.Now().Date()
	since := time.Date(y, mo, d-(days-1), 0, 0, 0, 0, time.Local)
	rows, err := e.st.UsageSince(since.UnixMilli())
	if rows == nil {
		rows = []store.Usage{}
	}
	return rows, err
}

// rateLimited tells the chat its provider is limiting requests (OpenCode retries by itself);
// at most once a minute per chat.
func (e *Engine) rateLimited(t *store.Thread, pv *store.Provider, retryAfter string) {
	rt := e.liveRuntime(t.ID)
	if rt == nil {
		return
	}
	rt.mu.Lock()
	quiet := time.Since(rt.lastLimit) < time.Minute
	if !quiet {
		rt.lastLimit = time.Now()
	}
	rt.mu.Unlock()
	if quiet {
		return
	}
	secs, _ := strconv.Atoi(retryAfter)
	e.Emit(t.ProjectID, t.ID, "rate_limited", map[string]any{"provider": pv.Name, "retry_after": secs}, false)
}
