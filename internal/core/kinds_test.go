package core

import (
	"context"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"switchboard/internal/store"
)

// A stub vendor API that records what reached it.
type seen struct {
	path, query string
	header      http.Header
}

func stubVendor(t *testing.T, reply string) (*httptest.Server, *[]seen) {
	t.Helper()
	var got []seen
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		got = append(got, seen{r.URL.Path, r.URL.RawQuery, r.Header.Clone()})
		w.Header().Set("Content-Type", "application/json")
		_, _ = w.Write([]byte(reply))
	}))
	t.Cleanup(srv.Close)
	return srv, &got
}

func chatOn(t *testing.T, e *Engine, kind, baseURL, key string) *store.Thread {
	t.Helper()
	pv, err := e.st.CreateProvider("vendor", kind, baseURL, key)
	if err != nil {
		t.Fatal(err)
	}
	if err := e.st.SyncModels(pv.ID, []string{"m1"}, nil); err != nil {
		t.Fatal(err)
	}
	p := &store.Project{Name: "p", DefaultModel: pv.ID + "/m1"}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	th := &store.Thread{ProjectID: p.ID, Kind: "orchestrator", ModelID: pv.ID + "/m1"}
	if err := e.st.CreateThread(th); err != nil {
		t.Fatal(err)
	}
	return th
}

func TestGatewayPerKind(t *testing.T) {
	cases := []struct {
		kind, prefix, okPath, keyHeader, keyValue string
	}{
		{KindAnthropic, "/v1", "/v1/messages", "X-Api-Key", "sk-real"},
		{KindOpenAI, "/v1", "/v1/responses", "Authorization", "Bearer sk-real"},
		{KindGoogle, "/v1beta", "/v1beta/models/gemini-x:streamGenerateContent", "X-Goog-Api-Key", "sk-real"},
		{KindCompatible, "/v1", "/v1/chat/completions", "Authorization", "Bearer sk-real"},
	}
	for _, c := range cases {
		t.Run(c.kind, func(t *testing.T) {
			e := newTestEngine(t)
			srv, got := stubVendor(t, `{}`)
			th := chatOn(t, e, c.kind, srv.URL+c.prefix, "sk-real")
			gw := &gateway{e: e, threadID: th.ID}

			// inference: our key only, whatever the container sent
			req := httptest.NewRequest("POST", c.okPath+"?alt=sse&key=stolen", strings.NewReader(`{}`))
			req.Header.Set("Authorization", "Bearer from-container")
			req.Header.Set("X-Api-Key", "from-container")
			req.Header.Set("X-Goog-Api-Key", "from-container")
			rec := httptest.NewRecorder()
			gw.ServeHTTP(rec, req)
			if rec.Code != 200 || len(*got) != 1 {
				t.Fatalf("forward: %d, %d requests", rec.Code, len(*got))
			}
			s := (*got)[0]
			if s.path != c.prefix+strings.TrimPrefix(c.okPath, c.prefix) {
				t.Errorf("path %q", s.path)
			}
			if s.header.Get(c.keyHeader) != c.keyValue {
				t.Errorf("%s = %q", c.keyHeader, s.header.Get(c.keyHeader))
			}
			for _, h := range []string{"Authorization", "X-Api-Key", "X-Goog-Api-Key"} {
				if h != c.keyHeader && s.header.Get(h) != "" {
					t.Errorf("%s leaked: %q", h, s.header.Get(h))
				}
			}
			if strings.Contains(s.query, "stolen") || !strings.Contains(s.query, "alt=sse") {
				t.Errorf("query %q", s.query)
			}

			// anything but inference and model lists is refused, with or without tricks
			for _, p := range []string{c.prefix + "/files", c.prefix + "/batches", c.prefix + "/models/../files",
				c.prefix + "/organizations/x", "/admin", c.prefix + "/messages/batches"} {
				rec := httptest.NewRecorder()
				gw.ServeHTTP(rec, httptest.NewRequest("GET", p, nil))
				if rec.Code != http.StatusNotFound {
					t.Errorf("%s: %d", p, rec.Code)
				}
			}
			if len(*got) != 1 {
				t.Errorf("refused paths reached the vendor: %d requests", len(*got))
			}
		})
	}
}

func TestAgentConfigKeepsKeysOut(t *testing.T) {
	e := newTestEngine(t)
	th := chatOn(t, e, KindAnthropic, "https://api.anthropic.com/v1", "sk-ant-secret")
	p, _ := e.st.Project(th.ProjectID)
	if err := e.writeAgentConfig(p, th); err != nil {
		t.Fatal(err)
	}
	b, err := os.ReadFile(filepath.Join(e.cfgDir(th.ID), "opencode.json"))
	if err != nil {
		t.Fatal(err)
	}
	if strings.Contains(string(b), "sk-ant-secret") {
		t.Fatal("API key written into the container's config")
	}
	var cfg struct {
		Provider map[string]struct {
			NPM     string `json:"npm"`
			Options struct {
				BaseURL string `json:"baseURL"`
			} `json:"options"`
		} `json:"provider"`
	}
	if err := json.Unmarshal(b, &cfg); err != nil {
		t.Fatal(err)
	}
	if sb := cfg.Provider["sb"]; sb.NPM != "@ai-sdk/anthropic" || sb.Options.BaseURL != "http://127.0.0.1:4000/v1" {
		t.Errorf("provider block %+v", sb)
	}
}

func TestCompleteAndListPerKind(t *testing.T) {
	ctx := context.Background()
	for kind, reply := range map[string]string{
		KindAnthropic:  `{"id":"m","type":"message","role":"assistant","model":"m1","content":[{"type":"text","text":"Fix login"}],"stop_reason":"end_turn","usage":{"input_tokens":1,"output_tokens":1}}`,
		KindGoogle:     `{"candidates":[{"content":{"parts":[{"text":"Fix login"}]}}]}`,
		KindOpenAI:     `{"choices":[{"message":{"content":"Fix login"}}]}`,
		KindCompatible: `{"choices":[{"message":{"content":"Fix login"}}]}`,
	} {
		srv, got := stubVendor(t, reply)
		prefix := "/v1"
		if kind == KindGoogle {
			prefix = "/v1beta"
		}
		pv := &store.Provider{Kind: kind, BaseURL: srv.URL + prefix, APIKey: "k"}
		ans, err := complete(ctx, pv, "m1", "sys", "task")
		if err != nil || ans != "Fix login" {
			t.Errorf("%s: %q %v", kind, ans, err)
		}
		if len(*got) != 1 {
			t.Errorf("%s: %d requests", kind, len(*got))
		}
	}

	srv, _ := stubVendor(t, `{"models":[{"name":"models/gemini-x","inputTokenLimit":1000,"supportedGenerationMethods":["generateContent"]},{"name":"models/embedding-1","supportedGenerationMethods":["embedContent"]}]}`)
	names, caps, err := listModels(ctx, &store.Provider{Kind: KindGoogle, BaseURL: srv.URL + "/v1beta", APIKey: "k"})
	if err != nil || len(names) != 1 || names[0] != "gemini-x" || caps["gemini-x"].Context != 1000 {
		t.Errorf("google models: %v %v %v", names, caps, err)
	}
}

func TestNormalizeProvider(t *testing.T) {
	if k, u, err := NormalizeProvider("anthropic", "", "sk"); err != nil || k != KindAnthropic || u != "https://api.anthropic.com/v1" {
		t.Errorf("anthropic: %s %s %v", k, u, err)
	}
	if _, _, err := NormalizeProvider("anthropic", "", ""); err == nil {
		t.Error("a vendor needs a key")
	}
	if _, _, err := NormalizeProvider("", "localhost:8000", ""); err == nil {
		t.Error("URL without scheme accepted")
	}
	if _, _, err := NormalizeProvider("bogus", "", "k"); err == nil {
		t.Error("unknown kind accepted")
	}
}

func TestUsageCost(t *testing.T) {
	e := newTestEngine(t)
	th := chatOn(t, e, KindAnthropic, "https://api.anthropic.com/v1", "k")
	if err := e.st.SetModelPrices(th.ModelID, 4, 20); err != nil {
		t.Fatal(err)
	}
	e.recordUsage(th, json.RawMessage(`{"stop_reason":"end_turn","usage":{"inputTokens":1000000,"outputTokens":500000,"cachedReadTokens":10}}`))
	e.recordUsage(th, json.RawMessage(`{"usage":{}}`)) // nothing used: not recorded
	u, err := e.Usage(30)
	if err != nil || len(u) != 1 {
		t.Fatalf("%v %v", u, err)
	}
	if u[0].Input != 1000000 || u[0].Output != 500000 || u[0].Cached != 10 || u[0].Turns != 1 || u[0].Cost != 14 {
		t.Errorf("usage %+v", u[0])
	}
	if m, _ := e.st.Model(th.ModelID); m.Tested != 0 {
		t.Error("setting prices marked the model tested")
	}
}
