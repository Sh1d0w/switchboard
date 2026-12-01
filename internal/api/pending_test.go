package api

import (
	"encoding/json"
	"net/http/httptest"
	"os"
	"path/filepath"
	"testing"

	"switchboard/internal/core"
	"switchboard/internal/store"
)

// GET /projects/{id}/pending-spawns lists the project's spawns refused at the agent limit.
func TestPendingSpawnsEndpoint(t *testing.T) {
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
	p := &store.Project{Name: "p"}
	_ = st.CreateProject(p)
	if _, err := st.AddPendingSpawn(&store.PendingSpawn{ProjectID: p.ID, ThreadID: "t_lead", Role: "reviewer", Task: "Review it"}, 5); err != nil {
		t.Fatal(err)
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest("GET", "/api/v1/projects/"+p.ID+"/pending-spawns", nil))
	var out []store.PendingSpawn
	if rec.Code != 200 || json.Unmarshal(rec.Body.Bytes(), &out) != nil || len(out) != 1 || out[0].Role != "reviewer" || out[0].ThreadID != "t_lead" {
		t.Fatalf("%d %s", rec.Code, rec.Body)
	}
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest("GET", "/api/v1/projects/nope/pending-spawns", nil))
	if rec.Code != 404 {
		t.Errorf("an unknown project: %d", rec.Code)
	}
}
