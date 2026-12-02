package core

import (
	"bytes"
	"context"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"image"
	"image/color"
	"image/png"
	"io"
	"net/http"
	"strings"
	"time"
	"unicode"

	"switchboard/internal/store"
)

// Redirects aren't followed: the next host would get the provider's key.
var httpClient = &http.Client{Timeout: 120 * time.Second, CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }}

// longClient is for a completion that may take minutes (the advisor, thinking first): only
// its context ends it.
var longClient = &http.Client{CheckRedirect: httpClient.CheckRedirect}

type longCallKey struct{}

// longCall marks a context whose provider requests may run until the context ends.
func longCall(ctx context.Context) context.Context {
	return context.WithValue(ctx, longCallKey{}, true)
}

func clientFor(ctx context.Context) *http.Client {
	if ctx.Value(longCallKey{}) != nil {
		return longClient
	}
	return httpClient
}

func providerRequest(ctx context.Context, pv *store.Provider, method, path string, body any) ([]byte, error) {
	var rd io.Reader
	if body != nil {
		b, _ := json.Marshal(body)
		rd = bytes.NewReader(b)
	}
	req, err := http.NewRequestWithContext(ctx, method, pv.BaseURL+path, rd)
	if err != nil {
		return nil, err
	}
	req.Header.Set("Content-Type", "application/json")
	k := kindOf(pv)
	if k.headers != nil {
		k.headers(req.Header)
	}
	if pv.APIKey != "" {
		k.auth(req.Header, pv.APIKey)
	}
	resp, err := clientFor(ctx).Do(req)
	if err != nil {
		return nil, err
	}
	defer resp.Body.Close()
	b, err := io.ReadAll(io.LimitReader(resp.Body, 8<<20))
	if err != nil {
		return nil, err
	}
	if resp.StatusCode >= 300 {
		return b, &httpError{Status: resp.StatusCode, Msg: fmt.Sprintf("%s %s: HTTP %d: %s", method, path, resp.StatusCode, strings.TrimSpace(string(tail(string(b), 300))))}
	}
	return b, nil
}

// ProviderName is a provider's name as given (trimmed), or why it can't be one. Names are
// unique too (the store refuses a taken one).
func ProviderName(name string) (string, error) {
	name = strings.TrimSpace(name)
	if name == "" {
		return "", fmt.Errorf("a name is required")
	}
	if strings.IndexFunc(name, unicode.IsControl) >= 0 || strings.Contains(name, "`") {
		return "", fmt.Errorf("a name is one line of text, without backticks") // (it reaches agents' instructions)
	}
	if n := len([]rune(name)); n > 60 {
		return "", fmt.Errorf("a name is at most 60 characters (this one has %d)", n)
	}
	return name, nil
}

// Service tiers a provider's requests may name: OpenRouter's, except ultrafast (select
// OpenAI models only). "" sends none (the workspace's default).
var serviceTiers = map[string]bool{"": true, "default": true, "flex": true, "priority": true}

// CheckServiceTier: the tier exists, and the provider is OpenRouter (no other kind has one).
func CheckServiceTier(pv *store.Provider, tier string) error {
	if pv.Kind != KindOpenRouter {
		return fmt.Errorf("only OpenRouter connections have a service tier")
	}
	if !serviceTiers[tier] {
		return fmt.Errorf("service_tier must be \"\" (OpenRouter's default), \"default\", \"flex\" or \"priority\"")
	}
	return nil
}

// ProviderModels lists a provider's models as stored (none when it fails).
func (e *Engine) ProviderModels(providerID string) []store.Model {
	ms, _ := e.providerModels(providerID)
	return ms
}

// RefreshModels reads the provider's model list and syncs the model table.
func (e *Engine) RefreshModels(ctx context.Context, providerID string) ([]store.Model, error) {
	pv, err := e.st.Provider(providerID)
	if err != nil {
		return nil, err
	}
	names, caps, err := listModels(ctx, pv)
	if err != nil {
		return nil, err
	}
	if pv.Kind == KindOpenRouter { // only the models the user enabled (and the vendor still has)
		listed := map[string]bool{}
		for _, n := range names {
			listed[n] = true
		}
		names = names[:0]
		cur, err := e.providerModels(pv.ID)
		if err != nil {
			return nil, err
		}
		for _, m := range cur {
			if listed[m.Name] {
				names = append(names, m.Name)
			}
		}
	}
	if err := e.st.SyncModels(pv.ID, names, caps); err != nil {
		return nil, err
	}
	all, err := e.st.Models()
	if err != nil {
		return nil, err
	}
	var out []store.Model
	for _, m := range all {
		if m.ProviderID == pv.ID {
			out = append(out, m)
		}
	}
	return out, nil
}

// TestModel checks a model works. For a vendor's API one call is enough (the vendor's model
// list says what each model can do); a self-hosted endpoint is probed for tool calling,
// reasoning output and vision (with a known-answer image, because some endpoints accept
// images and silently drop them). A self-hosted model that reasons gets effort levels.
func (e *Engine) TestModel(ctx context.Context, modelID string) (*store.Model, error) {
	m, err := e.st.Model(modelID)
	if err != nil {
		return nil, err
	}
	pv, err := e.st.Provider(m.ProviderID)
	if err != nil {
		return nil, err
	}
	if pv.Kind != "" && pv.Kind != KindCompatible {
		ans, _, err := complete(ctx, pv, m.Name, "Answer with one word.", "Say OK.") // (a test, not a chat's: not metered)
		if err != nil {
			return nil, fmt.Errorf("model call failed: %v", err)
		}
		caps := m.Caps
		caps.Note = "answered: " + tail(strings.TrimSpace(ans), 40)
		if err := e.st.SetModelCaps(m.ID, caps); err != nil {
			return nil, err
		}
		return e.st.Model(m.ID)
	}
	type msg = map[string]any
	call := func(body msg) (msg, error) {
		body["model"] = m.Name
		b, err := providerRequest(ctx, pv, "POST", "/chat/completions", body)
		if err != nil {
			return nil, err
		}
		var r struct {
			Choices []struct {
				Message msg `json:"message"`
			} `json:"choices"`
		}
		if err := json.Unmarshal(b, &r); err != nil || len(r.Choices) == 0 {
			return nil, fmt.Errorf("unexpected response")
		}
		return r.Choices[0].Message, nil
	}
	caps := m.Caps
	var notes []string
	yes, no := true, false

	// 1. tool call
	tools := []msg{{"type": "function", "function": msg{"name": "read_file", "description": "Read a file",
		"parameters": msg{"type": "object", "properties": msg{"path": msg{"type": "string"}}, "required": []string{"path"}}}}}
	ok := 0
	for i := 0; i < 3; i++ {
		r, err := call(msg{"max_tokens": 1500, "tools": tools, "messages": []msg{
			{"role": "system", "content": "You are a coding agent. Use tools."},
			{"role": "user", "content": "What is in src/main.go? Look before answering."}}})
		if err != nil {
			return nil, fmt.Errorf("model call failed: %v", err)
		}
		if _, has := r["reasoning_content"]; has {
			caps.Reason = &yes
		} else if _, has := r["reasoning"]; has {
			caps.Reason = &yes
		}
		tc, _ := r["tool_calls"].([]any)
		if len(tc) > 0 {
			first, _ := tc[0].(msg)
			f, _ := first["function"].(msg)
			if f["name"] == "read_file" && strings.Contains(fmt.Sprint(f["arguments"]), "main.go") {
				ok++
			}
		}
	}
	caps.Tools = boolPtr(ok >= 2)
	notes = append(notes, fmt.Sprintf("tool calls %d/3", ok))

	// 2. vision: left half red, right half blue. Ask which colour is on the left.
	img := image.NewRGBA(image.Rect(0, 0, 128, 64))
	for y := 0; y < 64; y++ {
		for x := 0; x < 128; x++ {
			c := color.RGBA{220, 30, 30, 255}
			if x >= 64 {
				c = color.RGBA{30, 60, 220, 255}
			}
			img.Set(x, y, c)
		}
	}
	var pngBuf bytes.Buffer
	_ = png.Encode(&pngBuf, img)
	r, err := call(msg{"max_tokens": 1500, "messages": []msg{{"role": "user", "content": []msg{
		{"type": "text", "text": "This image has two halves. Answer with one word: what colour is the LEFT half?"},
		{"type": "image_url", "image_url": msg{"url": "data:image/png;base64," + base64.StdEncoding.EncodeToString(pngBuf.Bytes())}}}}}})
	if err != nil {
		caps.Vision = &no
		notes = append(notes, "vision: endpoint rejected images")
	} else {
		ans := strings.ToLower(fmt.Sprint(r["content"]))
		if strings.Contains(ans, "red") && !strings.Contains(ans, "blue") {
			caps.Vision = &yes
			notes = append(notes, "vision ok")
		} else {
			caps.Vision = &no
			notes = append(notes, "vision: wrong answer (images ignored)")
		}
	}
	caps.Note = strings.Join(notes, "; ")
	selfHostedCaps(&caps) // (a model that reasons takes an effort)
	if err := e.st.SetModelCaps(m.ID, caps); err != nil {
		return nil, err
	}
	return e.st.Model(m.ID)
}

func boolPtr(b bool) *bool { return &b }
