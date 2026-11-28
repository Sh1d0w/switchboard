package core

import (
	"bytes"
	"encoding/json"
	"io"
	"strings"
	"sync"
	"time"
)

// tokenUsage is one model response's tokens: input not served from cache, cache reads,
// cache writes, and output (reasoning included).
type tokenUsage struct {
	input, cached, cacheWrite, output int64
}

// meter passes a model response through unchanged while reading the vendor's usage report
// from it: the JSON body, or the events of a stream (taking the largest value each field
// reaches, since vendors repeat or grow it event by event). done gets the total when the
// body ends.
type meter struct {
	io.ReadCloser
	sse      bool
	overflow bool // a body too large to read the usage from
	// captureText keeps the text the model wrote (a compaction's summary) in text.
	captureText bool
	text        strings.Builder
	line, body  bytes.Buffer
	raw         tokenUsage // as the vendor counts
	done        func(tokenUsage, timing)
	once        sync.Once
	t           timing
	clock       func() time.Time // time.Now when nil (tests set it)
}

// timing is when a stream's request started and its first and last output tokens arrived
// (text, reasoning or a tool call: not the role chunk a server may send before prefill),
// and how many events carried output, to count tokens by when a vendor reports no usage.
type timing struct {
	start, first, last time.Time
	chunks             int64
}

const meterBodyCap = 4 << 20

func (m *meter) Read(p []byte) (int, error) {
	n, err := m.ReadCloser.Read(p)
	m.feed(p[:n])
	if err == io.EOF {
		m.finish()
	}
	return n, err
}

func (m *meter) Close() error {
	m.finish()
	return m.ReadCloser.Close()
}

func (m *meter) feed(b []byte) {
	if !m.sse {
		if m.overflow || m.body.Len()+len(b) > meterBodyCap {
			m.overflow = true
			m.body.Reset()
			return
		}
		m.body.Write(b)
		return
	}
	for len(b) > 0 {
		i := bytes.IndexByte(b, '\n')
		if i < 0 {
			if m.line.Len()+len(b) <= meterBodyCap {
				m.line.Write(b)
			}
			return
		}
		m.line.Write(b[:i])
		m.event(m.line.Bytes())
		m.line.Reset()
		b = b[i+1:]
	}
}

func (m *meter) event(line []byte) {
	if data, ok := bytes.CutPrefix(bytes.TrimSpace(line), []byte("data:")); ok {
		m.parse(data)
	}
}

func (m *meter) parse(b []byte) {
	var v any
	if json.Unmarshal(b, &v) == nil {
		m.walk(v)
		if m.captureText && m.text.Len() < 256<<10 {
			m.text.WriteString(modelText(v, m.sse))
		}
		if m.sse && hasOutput(v) {
			now := m.now()
			if m.t.first.IsZero() {
				m.t.first = now
			}
			m.t.last = now
			m.t.chunks++
		}
	}
}

func (m *meter) now() time.Time {
	if m.clock != nil {
		return m.clock()
	}
	return time.Now()
}

// hasOutput is whether a stream event carries tokens the model wrote: text, reasoning or a
// tool call's arguments, in any of the vendors' formats.
func hasOutput(v any) bool {
	x, _ := v.(map[string]any)
	list := func(v any) []any { l, _ := v.([]any); return l }
	obj := func(v any) map[string]any { o, _ := v.(map[string]any); return o }
	for _, c := range list(x["choices"]) { // OpenAI-style chat completions
		d := obj(obj(c)["delta"])
		for _, k := range []string{"content", "reasoning_content", "reasoning", "refusal"} {
			if s, _ := d[k].(string); s != "" {
				return true
			}
		}
		if len(list(d["tool_calls"])) > 0 {
			return true
		}
	}
	for _, c := range list(x["candidates"]) { // Google
		if len(list(obj(obj(c)["content"])["parts"])) > 0 {
			return true
		}
	}
	typ, _ := x["type"].(string)
	return typ == "content_block_delta" || // Anthropic
		strings.HasPrefix(typ, "response.") && strings.HasSuffix(typ, ".delta") // OpenAI Responses
}

// modelText is the text a model wrote in one response (or, streaming, one event), in any
// of the vendors' formats.
func modelText(v any, delta bool) string {
	x, _ := v.(map[string]any)
	var out strings.Builder
	str := func(v any) { s, _ := v.(string); out.WriteString(s) }
	list := func(v any) []any { l, _ := v.([]any); return l }
	obj := func(v any) map[string]any { o, _ := v.(map[string]any); return o }
	for _, c := range list(x["choices"]) { // OpenAI-style chat completions
		if delta {
			str(obj(obj(c)["delta"])["content"])
		} else {
			str(obj(obj(c)["message"])["content"])
		}
	}
	for _, c := range list(x["candidates"]) { // Google
		for _, p := range list(obj(obj(c)["content"])["parts"]) {
			str(obj(p)["text"])
		}
	}
	switch x["type"] {
	case "content_block_delta": // Anthropic stream
		str(obj(x["delta"])["text"])
	case "response.output_text.delta": // OpenAI Responses stream
		str(x["delta"])
	}
	if !delta {
		for _, b := range list(x["content"]) { // Anthropic message
			str(obj(b)["text"])
		}
		for _, o := range list(x["output"]) { // OpenAI Responses
			for _, c := range list(obj(o)["content"]) {
				str(obj(c)["text"])
			}
		}
	}
	return out.String()
}

// walk reads the usage objects where vendors put them: at the top ("usage", Google's
// "usageMetadata"), or in "message" (Anthropic's message_start) or "response" (OpenAI
// Responses events). Not deeper: a model's own output could contain a "usage" key.
func (m *meter) walk(v any) {
	x, ok := v.(map[string]any)
	if !ok {
		return
	}
	for _, k := range []string{"usage", "usageMetadata"} {
		if u, ok := x[k].(map[string]any); ok {
			m.take(u)
		}
	}
	for _, k := range []string{"message", "response"} {
		if inner, ok := x[k].(map[string]any); ok {
			if u, ok := inner["usage"].(map[string]any); ok {
				m.take(u)
			}
		}
	}
}

func num(v any) int64 {
	f, _ := v.(float64)
	if f < 0 || f > 1e12 {
		return 0
	}
	return int64(f)
}

func (m *meter) take(u map[string]any) {
	up := func(dst *int64, v int64) { *dst = max(*dst, v) }
	sub := func(k, f string) any { d, _ := u[k].(map[string]any); return d[f] }
	// Anthropic, OpenAI Responses
	up(&m.raw.input, num(u["input_tokens"]))
	up(&m.raw.output, num(u["output_tokens"]))
	up(&m.raw.cached, num(u["cache_read_input_tokens"]))
	up(&m.raw.cacheWrite, num(u["cache_creation_input_tokens"]))
	up(&m.raw.cached, num(sub("input_tokens_details", "cached_tokens")))
	// OpenAI Chat Completions and compatible servers
	up(&m.raw.input, num(u["prompt_tokens"]))
	up(&m.raw.output, num(u["completion_tokens"]))
	up(&m.raw.cached, num(sub("prompt_tokens_details", "cached_tokens")))
	// Google
	up(&m.raw.input, num(u["promptTokenCount"]))
	up(&m.raw.output, num(u["candidatesTokenCount"])+num(u["thoughtsTokenCount"]))
	up(&m.raw.cached, num(u["cachedContentTokenCount"]))
}

func (m *meter) finish() {
	m.once.Do(func() {
		if m.sse {
			m.event(m.line.Bytes())
		} else if !m.overflow {
			m.parse(m.body.Bytes())
		}
		m.done(m.raw, m.t)
	})
}

// normalise makes a vendor's count of input exclude cache reads, as Anthropic counts.
func (u tokenUsage) normalise(inputIncludesCached bool) tokenUsage {
	if inputIncludesCached {
		u.input = max(0, u.input-u.cached)
	}
	return u
}
