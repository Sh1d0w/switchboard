package machine

import (
	"bufio"
	"context"
	"io"
	"regexp"
	"strings"
	"sync"
	"time"
)

// startProgress tells the control plane where a chat's start is on this machine (the image
// download, layer by layer, then the workspace), for the apps: a start that downloads a new
// image takes minutes. Reports go one at a time, at most one a second; only the latest counts.
type startProgress struct {
	a        *Agent
	threadID string
	mu       sync.Mutex
	next     *progressReport // the latest not sent yet
	sending  bool
	last     time.Time
}

type progressReport struct {
	ThreadID string `json:"thread_id"`
	Phase    string `json:"phase"` // "pulling" | "workspace"
	Done     int    `json:"done,omitempty"`
	Total    int    `json:"total,omitempty"`
}

type progressKey struct{}

func withProgress(ctx context.Context, p *startProgress) context.Context {
	return context.WithValue(ctx, progressKey{}, p)
}

func progressOf(ctx context.Context) *startProgress {
	p, _ := ctx.Value(progressKey{}).(*startProgress)
	return p
}

// report queues a step (nil-safe: starts only carry one).
func (p *startProgress) report(phase string, done, total int) {
	if p == nil {
		return
	}
	p.mu.Lock()
	defer p.mu.Unlock()
	p.next = &progressReport{ThreadID: p.threadID, Phase: phase, Done: done, Total: total}
	if !p.sending {
		p.sending = true
		go p.send()
	}
}

func (p *startProgress) send() {
	for {
		p.mu.Lock()
		if wait := time.Second - time.Since(p.last); wait > 0 {
			p.mu.Unlock()
			time.Sleep(wait)
			p.mu.Lock()
		}
		r := p.next
		p.next = nil
		if r == nil {
			p.sending = false
			p.mu.Unlock()
			return
		}
		p.last = time.Now()
		p.mu.Unlock()
		ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
		_, _, _ = p.a.post(ctx, "/machine/v1/start-progress", r, nil) // (a control plane from before has no such call: no matter)
		cancel()
	}
}

// pullLineRe: a layer's line in docker pull's plain output ("<id>: <status>").
var pullLineRe = regexp.MustCompile(`^([0-9a-f]{12}): (.+)$`)

// pullLayers follows docker pull's plain output, calling fn with the layers done and known.
// It returns the output's last lines (for an error).
func pullLayers(r io.Reader, fn func(done, total int)) string {
	seen, done := map[string]bool{}, map[string]bool{}
	var tail []string
	sc := bufio.NewScanner(r)
	sc.Buffer(make([]byte, 64<<10), 1<<20)
	for sc.Scan() {
		line := strings.TrimSpace(sc.Text())
		if line == "" {
			continue
		}
		if tail = append(tail, line); len(tail) > 5 {
			tail = tail[1:]
		}
		m := pullLineRe.FindStringSubmatch(line)
		if m == nil {
			continue
		}
		id, status := m[1], m[2]
		changed := !seen[id]
		seen[id] = true
		if (status == "Pull complete" || status == "Already exists") && !done[id] {
			done[id], changed = true, true
		}
		if changed {
			fn(len(done), len(seen))
		}
	}
	return strings.Join(tail, "\n")
}
