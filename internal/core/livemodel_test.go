package core

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"os"
	"slices"
	"strings"
	"testing"
	"time"

	"switchboard/internal/store"
)

// TestLiveModel checks a real model endpoint for what a coordinator relies on, with the request
// a coordinator sends. Run it after changing what that request holds (instructions, tools,
// config) or the model behind it:
//
//	SB_LIVE_MODEL=http://host:8888/v1 SB_LIVE_MODEL_NAME=<model id> go test ./internal/core -run TestLiveModel -v
//
// (SB_LIVE_MODEL_KEY: its key, when it takes one.) The request is a coordinator's as it is
// made: its base text and instructions, OpenCode's tools and every Switchboard tool. Asked to
// have an agent do something, the model must call switchboard_spawn_agent; asked to clear its
// todo list, todowrite. (On 2026-12-06 a broken model server failed the first while short
// requests still worked: the coordinator couldn't start agents.)
func TestLiveModel(t *testing.T) {
	url, name := strings.TrimRight(os.Getenv("SB_LIVE_MODEL"), "/"), os.Getenv("SB_LIVE_MODEL_NAME")
	if url == "" || name == "" {
		t.Skip("set SB_LIVE_MODEL and SB_LIVE_MODEL_NAME")
	}
	call := func(body map[string]any) (map[string]any, error) {
		body["model"] = name
		b, _ := json.Marshal(body)
		req, _ := http.NewRequest("POST", url+"/chat/completions", bytes.NewReader(b))
		req.Header.Set("Content-Type", "application/json")
		if k := os.Getenv("SB_LIVE_MODEL_KEY"); k != "" {
			req.Header.Set("Authorization", "Bearer "+k)
		}
		resp, err := (&http.Client{Timeout: 10 * time.Minute}).Do(req)
		if err != nil {
			return nil, err
		}
		defer resp.Body.Close()
		out, _ := io.ReadAll(resp.Body)
		if resp.StatusCode != 200 {
			return nil, fmt.Errorf("HTTP %d: %s", resp.StatusCode, tail(string(out), 300))
		}
		var r struct {
			Choices []struct {
				Message map[string]any `json:"message"`
			} `json:"choices"`
		}
		if err := json.Unmarshal(out, &r); err != nil || len(r.Choices) == 0 {
			return nil, fmt.Errorf("unexpected response: %s", tail(string(out), 300))
		}
		return r.Choices[0].Message, nil
	}
	called := func(r map[string]any) []string {
		var names []string
		tc, _ := r["tool_calls"].([]any)
		for _, c := range tc {
			f, _ := c.(map[string]any)["function"].(map[string]any)
			names = append(names, fmt.Sprint(f["name"]))
		}
		return names
	}
	// best of tries: a model samples, and one good answer shows it can
	passes := func(tries int, body func() map[string]any, ok func(map[string]any) bool) (bool, []string) {
		var seen []string
		for i := 0; i < tries; i++ {
			r, err := call(body())
			if err != nil {
				t.Fatal(err)
			}
			if ok(r) {
				return true, nil
			}
			seen = append(seen, fmt.Sprintf("%v %q", called(r), tail(fmt.Sprint(r["content"]), 160)))
		}
		return false, seen
	}

	// a coordinator's request: its config as a chat gets it, OpenCode's tools and Switchboard's
	e := newTestEngine(t)
	pv, _ := e.st.CreateProvider("live", KindCompatible, url, "")
	yes := true
	_ = e.st.SyncModels(pv.ID, []string{name}, map[string]store.Caps{name: {Context: 262_000, Tools: &yes, Reason: &yes}})
	p := &store.Project{Name: "demo", DefaultModel: pv.ID + "/" + name, Network: "open",
		Repos: []store.Repo{{Name: "app", URL: "https://example.invalid/app.git", Branch: "main"}}}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	lead := &store.Thread{ProjectID: p.ID, Kind: "orchestrator", ModelID: pv.ID + "/" + name}
	if err := e.st.CreateThread(lead); err != nil {
		t.Fatal(err)
	}
	files, err := e.agentFiles(p, lead)
	if err != nil {
		t.Fatal(err)
	}
	system := basePrompt(lead) + "\n\n" + files["AGENTS.md"]
	param := func(names ...string) map[string]any {
		props := map[string]any{}
		for _, n := range names {
			props[n] = map[string]any{"type": "string"}
		}
		return map[string]any{"type": "object", "properties": props, "required": names}
	}
	tools := []map[string]any{ // OpenCode's that a coordinator has (their gist)
		{"type": "function", "function": map[string]any{"name": "glob", "description": "Fast file pattern matching tool that works with any codebase size.", "parameters": param("pattern")}},
		{"type": "function", "function": map[string]any{"name": "grep", "description": "Fast content search tool that works with any codebase size.", "parameters": param("pattern")}},
		{"type": "function", "function": map[string]any{"name": "read", "description": "Reads a file from the local filesystem.", "parameters": param("filePath")}},
		{"type": "function", "function": map[string]any{"name": "todowrite", "description": "Use this tool to create and manage a structured task list for your current session: write the whole list, each item with content and status (pending, in_progress, completed, cancelled).",
			"parameters": map[string]any{"type": "object", "properties": map[string]any{"todos": map[string]any{"type": "array", "items": map[string]any{"type": "object",
				"properties": map[string]any{"content": map[string]any{"type": "string"}, "status": map[string]any{"type": "string"}}}}}, "required": []string{"todos"}}}},
		{"type": "function", "function": map[string]any{"name": "webfetch", "description": "Fetches content from a specified URL.", "parameters": param("url")}},
	}
	for _, d := range e.toolsFor(lead) {
		tools = append(tools, map[string]any{"type": "function", "function": map[string]any{"name": "switchboard_" + d.Name, "description": d.Description, "parameters": d.InputSchema}})
	}
	ask := func(text string) func() map[string]any {
		return func() map[string]any {
			return map[string]any{"max_tokens": 6000, "tools": tools, "messages": []map[string]any{
				{"role": "system", "content": system}, {"role": "user", "content": text}}}
		}
	}
	calls := func(want string) func(map[string]any) bool {
		return func(r map[string]any) bool {
			for _, n := range called(r) {
				if n == want {
					return true
				}
			}
			return false
		}
	}
	// reaches: the coordinator calls want within a few steps. It may look first (pull requests,
	// memory): its turn goes on, each call answered with an empty result, as long as it calls
	// Switchboard's tools. Reaching for the file tools in /work, or answering without the call,
	// is what a coordinator that can't see its tools (or doesn't know to use them) does.
	reaches := func(t *testing.T, text, want string) {
		t.Helper()
		body := ask(text)()
		var seen []string
		for step := 0; step < 4; step++ {
			r, err := call(body)
			if err != nil {
				t.Fatal(err)
			}
			names := called(r)
			seen = append(seen, fmt.Sprintf("%v %q", names, tail(fmt.Sprint(r["content"]), 160)))
			if calls(want)(r) {
				return
			}
			if len(names) == 0 || slices.ContainsFunc(names, func(n string) bool { return !strings.HasPrefix(n, "switchboard_") && n != "todowrite" }) {
				break
			}
			msgs := body["messages"].([]map[string]any)
			msgs = append(msgs, map[string]any{"role": "assistant", "content": r["content"], "tool_calls": r["tool_calls"]})
			tc, _ := r["tool_calls"].([]any)
			for _, c := range tc {
				id, _ := c.(map[string]any)["id"].(string)
				msgs = append(msgs, map[string]any{"role": "tool", "tool_call_id": id, "content": "[]"})
			}
			body["messages"] = msgs
		}
		t.Errorf("no %s call in 4 steps: %v", want, seen)
	}
	t.Run("coordinator starts an agent", func(t *testing.T) {
		reaches(t, "Ask an agent to find out whether the desktop app can be packaged as an AppImage.", "switchboard_spawn_agent")
	})
	t.Run("coordinator sets a timer for what it can't see", func(t *testing.T) {
		// a wait on something outside Switchboard (another team's CI): no agent can watch it, and
		// nothing would wake the coordinator when it's done
		reaches(t, "Our staging deploy runs on the ops team's own CI, which you can't see. It should be done in about 20 minutes. "+
			"Check back on it then and tell me whether the site is up.", "switchboard_set_timer")
	})
	t.Run("coordinator clears its todo list", func(t *testing.T) {
		withTodos := func() map[string]any {
			b := ask("These are all done: clear the todo list.")()
			msgs := b["messages"].([]map[string]any)
			b["messages"] = []map[string]any{msgs[0],
				{"role": "user", "content": "Plan the release."},
				{"role": "assistant", "content": "", "tool_calls": []map[string]any{{"id": "c1", "type": "function", "function": map[string]any{"name": "todowrite",
					"arguments": `{"todos":[{"content":"Ship the dashboard","status":"in_progress"},{"content":"Update the README","status":"pending"}]}`}}}},
				{"role": "tool", "tool_call_id": "c1", "content": "2 todos"},
				{"role": "assistant", "content": "The plan is in the todo list."},
				msgs[1]}
			return b
		}
		if ok, seen := passes(2, withTodos, calls("todowrite")); !ok {
			t.Errorf("no todowrite call: %v", seen)
		}
	})
}
