package core

import (
	"context"
	"encoding/json"
	"fmt"
	"net/http"
	"net/url"
	"regexp"
	"strings"

	"github.com/anthropics/anthropic-sdk-go/v2"
	"github.com/anthropics/anthropic-sdk-go/v2/option"

	"switchboard/internal/store"
)

// A provider kind: how OpenCode in the container talks to it (through the gateway, which
// adds the key), which API paths the gateway forwards, and how Switchboard itself lists
// models and makes the short calls it needs (model tests, helper titles).
type providerKind struct {
	npm     string // OpenCode's provider package (bundled in OpenCode)
	baseURL string // default; the stored base URL includes the API version path
	prefix  string // the version path OpenCode sends, e.g. "/v1"
	// what the gateway forwards, as "METHOD /path" after the prefix: inference (POST) and
	// model lists (GET) only, so a chat can't reach a vendor's file, batch, fine-tuning or
	// admin APIs with the user's key
	routes *regexp.Regexp
	auth   func(h http.Header, key string)
	// whether the vendor's input token count includes the cached part
	inputIncludesCached bool
}

const (
	KindCompatible = "openai-compatible"
	KindAnthropic  = "anthropic"
	KindOpenAI     = "openai"
	KindGoogle     = "google"
)

var kinds = map[string]providerKind{
	KindCompatible: {
		npm: "@ai-sdk/openai-compatible", prefix: "/v1",
		routes: regexp.MustCompile(`^(POST /(chat/completions|completions|responses)|GET /models(/[^/]+)?)$`),
		auth:   bearer, inputIncludesCached: true,
	},
	KindOpenAI: {
		npm: "@ai-sdk/openai", baseURL: "https://api.openai.com/v1", prefix: "/v1",
		routes: regexp.MustCompile(`^(POST /(responses|chat/completions)|GET /models(/[^/]+)?)$`),
		auth:   bearer, inputIncludesCached: true,
	},
	KindAnthropic: {
		npm: "@ai-sdk/anthropic", baseURL: "https://api.anthropic.com/v1", prefix: "/v1",
		routes: regexp.MustCompile(`^(POST /messages(/count_tokens)?|GET /models(/[^/]+)?)$`),
		auth:   func(h http.Header, key string) { h.Set("x-api-key", key) },
	},
	KindGoogle: {
		npm: "@ai-sdk/google", baseURL: "https://generativelanguage.googleapis.com/v1beta", prefix: "/v1beta",
		routes: regexp.MustCompile(`^(POST /models/[A-Za-z0-9._-]+:(generateContent|streamGenerateContent|countTokens)|GET /models(/[A-Za-z0-9._-]+)?)$`),
		auth:   func(h http.Header, key string) { h.Set("x-goog-api-key", key) }, inputIncludesCached: true,
	},
}

// What a request from a container may carry to a vendor: the SDKs' content headers, and
// query parameters for paging and streaming. Everything else (credentials of any kind,
// method overrides, organisation or project selectors) is dropped.
var (
	forwardHeaders = []string{"Content-Type", "Accept", "User-Agent", "Anthropic-Version", "Openai-Beta"}
	forwardQuery   = []string{"alt", "beta", "pageSize", "pageToken", "limit", "after_id", "before_id"}
)

// forwardableHeaders builds the headers sent upstream. Anthropic beta features (some run
// tools on Anthropic's side, such as web fetch) are passed only for projects with full
// internet access.
func forwardableHeaders(in http.Header, openNetwork bool) http.Header {
	out := http.Header{}
	for _, k := range forwardHeaders {
		if v := in.Values(k); len(v) > 0 {
			out[k] = v
		}
	}
	for k, v := range in {
		if strings.HasPrefix(k, "X-Stainless-") {
			out[k] = v
		}
	}
	if v := in.Values("Anthropic-Beta"); len(v) > 0 && openNetwork {
		out["Anthropic-Beta"] = v
	}
	return out
}

func bearer(h http.Header, key string) { h.Set("Authorization", "Bearer "+key) }

func kindOf(pv *store.Provider) providerKind {
	if k, ok := kinds[pv.Kind]; ok {
		return k
	}
	return kinds[KindCompatible]
}

// NormalizeProvider checks a new provider's kind and fills in the vendor's URL.
func NormalizeProvider(kind, baseURL, key string) (string, string, error) {
	if kind == "" {
		kind = KindCompatible
	}
	k, ok := kinds[kind]
	if !ok {
		return "", "", fmt.Errorf("unknown provider kind %q", kind)
	}
	if baseURL == "" {
		baseURL = k.baseURL
	}
	u, err := url.Parse(baseURL)
	if err != nil || (u.Scheme != "http" && u.Scheme != "https") || u.Host == "" {
		return "", "", fmt.Errorf("an http(s) base URL is required, e.g. http://localhost:8000/v1")
	}
	if kind != KindCompatible && key == "" {
		return "", "", fmt.Errorf("an API key is required for %s", kind)
	}
	if kind != KindCompatible && !strings.HasSuffix(strings.TrimRight(u.Path, "/"), k.prefix) {
		return "", "", fmt.Errorf("a %s base URL ends in %s, like %s", kind, k.prefix, k.baseURL)
	}
	return kind, strings.TrimRight(baseURL, "/"), nil
}

// ---------- Switchboard's own calls ----------

// listModels returns the provider's models with what the vendor says about them.
func listModels(ctx context.Context, pv *store.Provider) ([]string, map[string]store.Caps, error) {
	yes := true
	caps := map[string]store.Caps{}
	var names []string
	switch pv.Kind {
	case KindAnthropic:
		c := anthropicClient(pv)
		iter := c.Models.ListAutoPaging(ctx, anthropic.ModelListParams{})
		for iter.Next() {
			m := iter.Current()
			if m.Lifecycle == "retired" {
				continue
			}
			vision, thinking := m.Capabilities.ImageInput.Supported, m.Capabilities.Thinking.Supported
			names = append(names, m.ID)
			caps[m.ID] = store.Caps{Tools: &yes, Vision: &vision, Reason: &thinking, Context: int(m.MaxInputTokens)}
		}
		if err := iter.Err(); err != nil {
			return nil, nil, err
		}
	case KindGoogle:
		b, err := providerRequest(ctx, pv, "GET", "/models?pageSize=1000", nil)
		if err != nil {
			return nil, nil, err
		}
		var r struct {
			Models []struct {
				Name    string   `json:"name"`
				Input   int      `json:"inputTokenLimit"`
				Methods []string `json:"supportedGenerationMethods"`
			} `json:"models"`
		}
		if err := json.Unmarshal(b, &r); err != nil {
			return nil, nil, err
		}
		for _, m := range r.Models {
			id := strings.TrimPrefix(m.Name, "models/")
			if !strings.HasPrefix(id, "gemini") || !contains(m.Methods, "generateContent") {
				continue
			}
			names = append(names, id)
			caps[id] = store.Caps{Tools: &yes, Vision: &yes, Context: m.Input}
		}
	default: // OpenAI and compatible endpoints: GET /models
		b, err := providerRequest(ctx, pv, "GET", "/models", nil)
		if err != nil {
			return nil, nil, err
		}
		var r struct {
			Data []struct {
				ID          string `json:"id"`
				MaxModelLen int    `json:"max_model_len"`
				Context     int    `json:"context_length"`
			} `json:"data"`
		}
		if err := json.Unmarshal(b, &r); err != nil {
			return nil, nil, fmt.Errorf("endpoint did not return an OpenAI-style model list: %v", err)
		}
		for _, m := range r.Data {
			if pv.Kind == KindOpenAI && !openAIChatModel(m.ID) {
				continue
			}
			names = append(names, m.ID)
			caps[m.ID] = store.Caps{Context: max(m.MaxModelLen, m.Context)}
		}
	}
	return names, caps, nil
}

// OpenAI's list includes embedding, audio, image, search and research models; keep the ones
// an agent can work with (fine-tuned ones included).
func openAIChatModel(id string) bool {
	for _, not := range []string{"embedding", "audio", "tts", "whisper", "image", "dall-e", "moderation",
		"realtime", "transcribe", "instruct", "search", "deep-research", "babbage", "davinci"} {
		if strings.Contains(id, not) {
			return false
		}
	}
	for _, p := range []string{"gpt-", "o1", "o3", "o4", "o5", "codex", "chatgpt-", "ft:"} {
		if strings.HasPrefix(id, p) {
			return true
		}
	}
	return false
}

func contains(xs []string, x string) bool {
	for _, v := range xs {
		if v == x {
			return true
		}
	}
	return false
}

// complete asks a model for a short answer (helper titles, model checks).
func complete(ctx context.Context, pv *store.Provider, model, system, user string) (string, error) {
	switch pv.Kind {
	case KindAnthropic:
		c := anthropicClient(pv)
		msg, err := c.Messages.New(ctx, anthropic.MessageNewParams{
			Model:     model,
			MaxTokens: 1024,
			System:    []anthropic.TextBlockParam{{Text: system}},
			Messages:  []anthropic.MessageParam{anthropic.NewUserMessage(anthropic.NewTextBlock(user))},
		})
		if err != nil {
			return "", err
		}
		var out strings.Builder
		for _, b := range msg.Content {
			if t, ok := b.AsAny().(anthropic.TextBlock); ok {
				out.WriteString(t.Text)
			}
		}
		return out.String(), nil
	case KindGoogle:
		b, err := providerRequest(ctx, pv, "POST", "/models/"+url.PathEscape(model)+":generateContent", map[string]any{
			"systemInstruction": map[string]any{"parts": []map[string]string{{"text": system}}},
			"contents":          []map[string]any{{"role": "user", "parts": []map[string]string{{"text": user}}}},
		})
		if err != nil {
			return "", err
		}
		var r struct {
			Candidates []struct {
				Content struct {
					Parts []struct {
						Text string `json:"text"`
					} `json:"parts"`
				} `json:"content"`
			} `json:"candidates"`
		}
		if json.Unmarshal(b, &r) != nil || len(r.Candidates) == 0 {
			return "", fmt.Errorf("unexpected response")
		}
		var out strings.Builder
		for _, p := range r.Candidates[0].Content.Parts {
			out.WriteString(p.Text)
		}
		return out.String(), nil
	case KindOpenAI: // the Responses API, which OpenCode uses for this kind too
		b, err := providerRequest(ctx, pv, "POST", "/responses", map[string]any{
			"model": model, "instructions": system, "input": user, "max_output_tokens": 1024,
		})
		if err != nil {
			return "", err
		}
		var r struct {
			Output []struct {
				Content []struct {
					Type string `json:"type"`
					Text string `json:"text"`
				} `json:"content"`
			} `json:"output"`
		}
		if json.Unmarshal(b, &r) != nil {
			return "", fmt.Errorf("unexpected response")
		}
		var out strings.Builder
		for _, o := range r.Output {
			for _, c := range o.Content {
				if c.Type == "output_text" {
					out.WriteString(c.Text)
				}
			}
		}
		return out.String(), nil
	default: // self-hosted OpenAI-compatible servers
		b, err := providerRequest(ctx, pv, "POST", "/chat/completions", map[string]any{
			"model":      model,
			"max_tokens": 600, // local reasoning models think first
			"messages":   []map[string]string{{"role": "system", "content": system}, {"role": "user", "content": user}},
		})
		if err != nil {
			return "", err
		}
		var r struct {
			Choices []struct {
				Message struct {
					Content string `json:"content"`
				} `json:"message"`
			} `json:"choices"`
		}
		if json.Unmarshal(b, &r) != nil || len(r.Choices) == 0 {
			return "", fmt.Errorf("unexpected response")
		}
		return r.Choices[0].Message.Content, nil
	}
}

func anthropicClient(pv *store.Provider) anthropic.Client {
	// Only the provider's own key and URL: nothing from the daemon's environment.
	return anthropic.NewClient(option.WithoutEnvironmentDefaults(), option.WithAPIKey(pv.APIKey),
		option.WithBaseURL(strings.TrimSuffix(pv.BaseURL, "/v1")+"/"), option.WithHTTPClient(httpClient), option.WithMaxRetries(1))
}

// checkRequest looks inside a model request from a container. It must name the chat's own
// model (so usage and costs are the chat's), and in projects without full internet it may
// not ask the vendor to run tools on its side (web search or fetch, code execution, remote
// MCP servers): those would reach the internet around the project's network policy.
func checkRequest(kind, suffix string, body []byte, model string, openNetwork bool) error {
	var req struct {
		Model      string           `json:"model"`
		Tools      []map[string]any `json:"tools"`
		MCPServers []any            `json:"mcp_servers"`
	}
	if len(body) > 0 && json.Unmarshal(body, &req) != nil {
		return fmt.Errorf("the request isn't JSON")
	}
	if kind == KindGoogle { // the model is in the path: /models/<name>:<method>
		if name, _, ok := strings.Cut(strings.TrimPrefix(suffix, "/models/"), ":"); ok {
			req.Model = name
		}
	}
	if req.Model != "" && req.Model != model {
		return fmt.Errorf("this chat uses %s, not %s", model, req.Model)
	}
	if openNetwork {
		return nil
	}
	if len(req.MCPServers) > 0 {
		return fmt.Errorf("remote MCP servers need a project with full internet access")
	}
	for _, t := range req.Tools {
		if kind == KindGoogle {
			for k := range t {
				if k != "functionDeclarations" && k != "function_declarations" {
					return fmt.Errorf("the vendor's %s tool needs a project with full internet access", k)
				}
			}
			continue
		}
		if typ, _ := t["type"].(string); typ != "" && typ != "function" && typ != "custom" {
			return fmt.Errorf("the vendor's %s tool needs a project with full internet access", typ)
		}
	}
	return nil
}
