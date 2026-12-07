package api

import (
	"encoding/json"
	"fmt"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"switchboard/internal/core"
	"switchboard/internal/store"
)

func TestArtifactBrowseAndDelete(t *testing.T) {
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
	t.Cleanup(e.Close) // (before the store closes and the directory goes)
	h := New(e, "https://box.example.ts.net", nil)
	mk := func(project, kind, title, content string) string {
		a := &store.Artifact{ProjectID: project, ThreadID: "c", Kind: kind, Title: title, Content: content, Author: "c"}
		if err := st.CreateArtifact(a); err != nil {
			t.Fatal(err)
		}
		return a.ID
	}
	plan := mk("p1", "plan", "Rollout plan", "Ship the GATEWAY first")
	notes := mk("p1", "markdown", "Notes", "misc")
	spec := mk("p1", "markdown", "Spec", "gateway spec")
	foreign := mk("p2", "plan", "Other", "gateway")

	list := func(query string) ([]map[string]any, string) {
		t.Helper()
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, httptest.NewRequest("GET", "/api/v1/projects/p1/artifacts"+query, nil))
		if rec.Code != 200 {
			t.Fatalf("GET %s: %d %s", query, rec.Code, rec.Body)
		}
		var out []map[string]any
		if err := json.Unmarshal(rec.Body.Bytes(), &out); err != nil {
			t.Fatal(err)
		}
		return out, rec.Header().Get("X-Total-Count")
	}
	names := func(rows []map[string]any) string {
		var s []string
		for _, r := range rows {
			s = append(s, r["title"].(string))
		}
		return strings.Join(s, ",")
	}
	if rows, total := list(""); len(rows) != 3 || total != "3" || rows[0]["content"] != nil || rows[0]["versions"] != float64(1) || rows[0]["size"] == nil {
		t.Errorf("plain list (no content, with details): %v total %s", rows, total)
	}
	if rows, _ := list("?q=gateway&sort=title"); names(rows) != "Rollout plan,Spec" {
		t.Errorf("search: %s", names(rows))
	}
	for i := 0; i < 205; i++ { // a page is 200 unless asked otherwise
		mk("p3", "markdown", fmt.Sprintf("n%d", i), "x")
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest("GET", "/api/v1/projects/p3/artifacts", nil))
	var page []map[string]any
	_ = json.Unmarshal(rec.Body.Bytes(), &page)
	if len(page) != 200 || rec.Header().Get("X-Total-Count") != "205" {
		t.Errorf("default page: %d rows, total %s", len(page), rec.Header().Get("X-Total-Count"))
	}
	if rows, total := list("?kind=markdown&sort=title&order=desc&limit=1"); names(rows) != "Spec" || total != "2" {
		t.Errorf("kind+sort+limit: %s (total %s)", names(rows), total)
	}
	if code, _ := do(t, h, "GET", "/api/v1/projects/p1/artifacts?sort=nope", "", ""); code != 400 {
		t.Errorf("bad sort: %d", code)
	}

	// a plan comes with its page, read or saved by the user (the apps show the page again)
	if code, out := do(t, h, "GET", "/api/v1/artifacts/"+plan, "", ""); code != 200 || !strings.Contains(fmt.Sprint(out["page"]), "<html") {
		t.Errorf("GET a plan: %d page %.40v", code, out["page"])
	}
	if code, out := do(t, h, "PUT", "/api/v1/artifacts/"+plan, "", `{"content":"# Rollout\n\nEdited.","base_version":1}`); code != 200 || !strings.Contains(fmt.Sprint(out["page"]), "Edited.") {
		t.Errorf("PUT a plan: %d page %.40v", code, out["page"])
	}
	if _, out := do(t, h, "GET", "/api/v1/artifacts/"+notes, "", ""); out["page"] != nil {
		t.Error("a markdown artifact has a page")
	}

	// bulk delete is all or nothing within the project
	if code, _ := do(t, h, "POST", "/api/v1/projects/p1/artifacts/delete", "", `{"ids":["`+notes+`","`+foreign+`"]}`); code != 404 {
		t.Errorf("mixed batch: %d", code)
	}
	if rows, _ := list(""); len(rows) != 3 {
		t.Fatal("a refused batch deleted something")
	}
	if code, out := do(t, h, "POST", "/api/v1/projects/p1/artifacts/delete", "", `{"ids":["`+notes+`","`+spec+`"]}`); code != 200 || len(out["deleted"].([]any)) != 2 {
		t.Errorf("bulk delete: %d %v", code, out)
	}
	if code, _ := do(t, h, "DELETE", "/api/v1/artifacts/"+plan, "", ""); code != 200 {
		t.Errorf("delete: %d", code)
	}
	if code, _ := do(t, h, "GET", "/api/v1/artifacts/"+plan, "", ""); code != 404 {
		t.Errorf("deleted artifact still readable: %d", code)
	}
	if rows, _ := list(""); len(rows) != 0 {
		t.Errorf("left: %s", names(rows))
	}
	if _, err := st.Artifact(foreign, 0); err != nil {
		t.Error("another project's artifact was deleted")
	}
	// the browser deletes a whole page at once (more than an agent may)
	var many []string
	for i := 0; i < 150; i++ {
		many = append(many, `"`+mk("p1", "markdown", fmt.Sprintf("bulk %d", i), "x")+`"`)
	}
	if code, out := do(t, h, "POST", "/api/v1/projects/p1/artifacts/delete", "", `{"ids":[`+strings.Join(many, ",")+`]}`); code != 200 || len(out["deleted"].([]any)) != 150 {
		t.Errorf("bulk delete of 150: %d %v", code, out)
	}
	// the user's deletes are announced live but not kept (nor the deleted titles with them)
	evs, _ := st.Events("p1", "", 0, 0)
	for _, ev := range evs {
		if ev.Type == "artifacts_deleted" {
			t.Errorf("a user's delete was stored: %s", ev.Payload)
		}
	}
}
