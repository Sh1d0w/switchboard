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
	// paths the gateway forwards (after the prefix): inference and model lists only, so a
	// chat can't reach a vendor's file, batch or admin APIs with the user's key
	paths *regexp.Regexp
	auth  func(h http.Header, key string)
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
		paths: regexp.MustCompile(`^/(chat/completions|completions|responses|models(/[^/]+)?)$`),
		auth:  bearer,
	},
	KindOpenAI: {
		npm: "@ai-sdk/openai", baseURL: "https://api.openai.com/v1", prefix: "/v1",
		paths: regexp.MustCompile(`^/(responses|chat/completions|models(/[^/]+)?)$`),
		auth:  bearer,
	},
	KindAnthropic: {
		npm: "@ai-sdk/anthropic", baseURL: "https://api.anthropic.com/v1", prefix: "/v1",
		paths: regexp.MustCompile(`^/(messages|messages/count_tokens|models(/[^/]+)?)$`),
		auth:  func(h http.Header, key string) { h.Set("x-api-key", key) },
	},
	KindGoogle: {
		npm: "@ai-sdk/google", baseURL: "https://generativelanguage.googleapis.com/v1beta", prefix: "/v1beta",
		paths: regexp.MustCompile(`^/models(/[A-Za-z0-9._-]+(:(generateContent|streamGenerateContent|countTokens))?)?$`),
		auth:  func(h http.Header, key string) { h.Set("x-goog-api-key", key) },
	},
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
	return kind, strings.TrimRight(baseURL, "/"), nil
}

// stripAuth removes every credential a request from a container could carry.
func stripAuth(h http.Header) {
	for _, k := range []string{"Authorization", "X-Api-Key", "X-Goog-Api-Key", "Proxy-Authorization", "Cookie"} {
		h.Del(k)
	}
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
			vision := m.Capabilities.ImageInput.Supported
			names = append(names, m.ID)
			caps[m.ID] = store.Caps{Tools: &yes, Vision: &vision, Reason: &yes, Context: int(m.MaxInputTokens)}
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

// OpenAI's list includes embedding, audio and image models; keep the chat ones.
func openAIChatModel(id string) bool {
	if strings.Contains(id, "embedding") || strings.Contains(id, "audio") || strings.Contains(id, "tts") ||
		strings.Contains(id, "whisper") || strings.Contains(id, "image") || strings.Contains(id, "dall-e") ||
		strings.Contains(id, "moderation") || strings.Contains(id, "realtime") || strings.Contains(id, "transcribe") {
		return false
	}
	return strings.HasPrefix(id, "gpt-") || strings.HasPrefix(id, "o") || strings.HasPrefix(id, "codex")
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
	default:
		body := map[string]any{
			"model":    model,
			"messages": []map[string]string{{"role": "system", "content": system}, {"role": "user", "content": user}},
		}
		if pv.Kind == KindOpenAI {
			body["max_completion_tokens"] = 1024
		} else {
			body["max_tokens"] = 600 // local reasoning models think first
		}
		b, err := providerRequest(ctx, pv, "POST", "/chat/completions", body)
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
	return anthropic.NewClient(option.WithAPIKey(pv.APIKey), option.WithBaseURL(strings.TrimSuffix(pv.BaseURL, "/v1")+"/"),
		option.WithHTTPClient(httpClient), option.WithMaxRetries(1))
}
