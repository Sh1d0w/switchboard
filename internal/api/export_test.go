package api

import (
	"archive/zip"
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"switchboard/internal/core"
	"switchboard/internal/store"
)

// The export: a zip of transcripts and a manifest, for the chats active in the range, in the
// projects and with the models asked for (a model counts when the chat made a request with it,
// not only when it's the chat's model now). The preview counts the same chats.
func TestExport(t *testing.T) {
	dir := t.TempDir()
	st, err := store.Open(filepath.Join(dir, "db"))
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { st.Close() })
	e, err := core.New(core.Config{DataDir: dir, RunDir: filepath.Join(dir, "run"), UID: os.Getuid(), GID: os.Getgid()}, st)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(e.Close)
	h := New(e, "https://box.example.ts.net", nil)

	pa, pb := &store.Project{Name: "Alpha Site"}, &store.Project{Name: "Beta"}
	for _, p := range []*store.Project{pa, pb} {
		if err := st.CreateProject(p); err != nil {
			t.Fatal(err)
		}
	}
	if err := st.PutSecret(pa.ID, "TOKEN", "sk-live-0123456789", "env"); err != nil {
		t.Fatal(err)
	}
	// (a title a model wrote, with a secret in it: masked in the heading, the manifest and the path)
	local := &store.Thread{ProjectID: pa.ID, Kind: "chat", Title: "Fix the `parser`/lexer! sk-live-0123456789", ModelID: "pv_1/claude"}
	other := &store.Thread{ProjectID: pb.ID, Kind: "chat", Title: "Other", ModelID: "pv_1/claude"}
	for _, x := range []*store.Thread{local, other} {
		if err := st.CreateThread(x); err != nil {
			t.Fatal(err)
		}
	}
	// the local chat used a local model for a while (a request with it)
	if err := st.AddUsage(store.Usage{ProjectID: pa.ID, ThreadID: local.ID, ModelID: "pv_2/qwen3-coder", Input: 10, Output: 5}); err != nil {
		t.Fatal(err)
	}
	add := func(th *store.Thread, typ string, p any) {
		b, _ := json.Marshal(p)
		if err := st.AppendEvent(&store.Event{ProjectID: th.ProjectID, ThreadID: th.ID, Type: typ, Payload: b}); err != nil {
			t.Fatal(err)
		}
	}
	add(local, "user_message", map[string]any{"text": "Why does it crash?"})
	add(local, "run_started", map[string]any{"mail_ids": []int{1}})
	add(local, "reasoning", map[string]any{"text": "Look at the lexer first."})
	add(local, "tool_call", map[string]any{"id": "c1", "title": "read lexer.go", "kind": "read", "status": "failed",
		"input": `{"path":"lexer.go"}`, "output": "has ```fences``` inside"})
	add(local, "handoff", map[string]any{"from": "pv_1/claude", "to": "pv_2/qwen3-coder", "reason": "user"})
	add(local, "error", map[string]any{"message": "tool call JSON did not parse"})
	add(local, "context_compacted", map[string]any{"from": 120000, "limit": 128000, "summary": "so far"})
	add(local, "assistant_text", map[string]any{"text": "It was the lexer."})
	add(local, "run_finished", map[string]any{"stop_reason": "end_turn"})
	add(local, "assistant_delta", map[string]any{"text": "never shown"}) // (not a kind a transcript holds, nor counted)
	add(local, "status", map[string]any{"status": "idle"})
	add(other, "user_message", map[string]any{"text": "hello"})

	now := time.Now().UnixMilli()
	rng := fmt.Sprintf("from=%d&to=%d", now-3600_000, now+3600_000)

	// preview
	code, r := do(t, h, "GET", "/api/v1/export/preview?"+rng, "", "")
	if code != 200 || r["chats"] != float64(2) || r["events"] != float64(10) {
		t.Fatalf("preview all: %d %v", code, r)
	}
	if ms := fmt.Sprint(r["models"]); ms != "[map[chats:2 id:pv_1/claude] map[chats:1 id:pv_2/qwen3-coder]]" {
		t.Errorf("preview models: %v", ms)
	}
	code, r = do(t, h, "GET", "/api/v1/export/preview?"+rng+"&model=pv_2/qwen3-coder", "", "")
	if code != 200 || r["chats"] != float64(1) || r["events"] != float64(9) || len(r["projects"].([]any)) != 2 {
		t.Errorf("preview by model: %d %v", code, r)
	}
	code, r = do(t, h, "GET", "/api/v1/export/preview?"+rng+"&project="+pb.ID, "", "")
	if code != 200 || r["chats"] != float64(1) || r["events"] != float64(1) {
		t.Errorf("preview by project: %d %v", code, r)
	}
	code, r = do(t, h, "GET", "/api/v1/export/preview?from=0&to=1000", "", "")
	if code != 200 || r["chats"] != float64(0) {
		t.Errorf("preview out of range: %d %v", code, r)
	}
	for _, bad := range []string{"", "from=5&to=1", "from=x&to=1"} {
		if code, _ := do(t, h, "GET", "/api/v1/export?"+bad, "", ""); code != 400 {
			t.Errorf("export ?%s: %d, want 400", bad, code)
		}
	}

	// the zip, by model
	req := httptest.NewRequest("GET", "/api/v1/export?"+rng+"&model=pv_2/qwen3-coder", nil)
	req.Header.Set("Accept-Encoding", "gzip") // (a zip isn't compressed again)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != 200 || rec.Header().Get("Content-Type") != "application/zip" || rec.Header().Get("Content-Encoding") != "" ||
		!strings.HasPrefix(rec.Header().Get("Content-Disposition"), `attachment; filename="switchboard-export-`) {
		t.Fatalf("export: %d %v", rec.Code, rec.Header())
	}
	zr, err := zip.NewReader(bytes.NewReader(rec.Body.Bytes()), int64(rec.Body.Len()))
	if err != nil {
		t.Fatal(err)
	}
	files := map[string]string{}
	for _, f := range zr.File {
		rc, _ := f.Open()
		b, _ := io.ReadAll(rc)
		rc.Close()
		files[f.Name] = string(b)
	}
	day := time.UnixMilli(local.Created).UTC().Format("2006-01-02")
	path := "chats/alpha-site/" + day + "-fix-the-parser-lexer-" + local.ID + "/transcript.md" // (••• slugs to nothing)
	md, ok := files[path]
	if !ok || len(files) != 2 {
		t.Fatalf("files: %v", keys(files))
	}
	for _, want := range []string{
		"# Fix the `parser`/lexer! •••",
		"- **Models used:** `pv_1/claude`, `pv_2/qwen3-coder`",
		"### User · ", "Why does it crash?",
		"<details><summary>Reasoning · ", "Look at the lexer first.",
		"✗ Tool: read lexer.go (read, failed)", "\"path\": \"lexer.go\"", "````text\nhas ```fences``` inside\n````",
		"**Model changed:** `pv_1/claude` → `pv_2/qwen3-coder`",
		"**Error:** tool call JSON did not parse",
		"**Context compacted** (was 120000 tokens, limit 128000)",
		"### Assistant · ", "It was the lexer.",
		"Turn finished: end_turn",
	} {
		if !strings.Contains(md, want) {
			t.Errorf("transcript lacks %q:\n%s", want, md)
		}
	}
	if strings.Contains(md, "never shown") {
		t.Errorf("a delta made it into the transcript")
	}
	for name, body := range files {
		if strings.Contains(name, "sk-live") || strings.Contains(body, "sk-live") {
			t.Errorf("the secret is in %s", name)
		}
	}
	for _, leak := range []string{"session_id", "machine_id", "disk", "done_by", "branch"} {
		if strings.Contains(files["manifest.json"], `"`+leak+`"`) {
			t.Errorf("manifest has %s", leak)
		}
	}
	var m core.ExportManifest
	if err := json.Unmarshal([]byte(files["manifest.json"]), &m); err != nil || len(m.Chats) != 1 || m.Chats[0].ID != local.ID ||
		m.Chats[0].Path != path || m.Chats[0].Events != 9 || m.Chats[0].Project != "Alpha Site" {
		t.Errorf("manifest: %v %s", err, files["manifest.json"])
	}
}

func keys(m map[string]string) []string {
	var out []string
	for k := range m {
		out = append(out, k)
	}
	return out
}

// An export that fails once its answer has begun cuts the connection: the client sees a
// failed download, never a complete-looking answer holding a broken zip.
func TestExportFailureCutsTheConnection(t *testing.T) {
	dir := t.TempDir()
	st, err := store.Open(filepath.Join(dir, "db"))
	if err != nil {
		t.Fatal(err)
	}
	e, err := core.New(core.Config{DataDir: dir, RunDir: filepath.Join(dir, "run"), UID: os.Getuid(), GID: os.Getgid()}, st)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(e.Close)
	srv := httptest.NewServer(New(e, "https://box.example.ts.net", nil))
	t.Cleanup(srv.Close)
	srv.Config.ErrorLog = log.New(io.Discard, "", 0) // (the abort is expected)
	st.Close()                                       // (every query fails from here)
	resp, err := http.Get(srv.URL + "/api/v1/export?from=0&to=" + fmt.Sprint(time.Now().UnixMilli()))
	if err == nil {
		_, err = io.ReadAll(resp.Body)
		resp.Body.Close()
	}
	if err == nil {
		t.Fatalf("the export failed, but the client got a whole answer (%d)", resp.StatusCode)
	}
}
