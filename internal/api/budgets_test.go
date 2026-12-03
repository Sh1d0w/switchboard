package api

import (
	"net/http/httptest"
	"strings"
	"testing"

	"switchboard/internal/core"
	"switchboard/internal/store"
)

// A restricted model is picked only by maintainers; a project's list limits everyone; a
// message makes its sender who the turn runs for.
func TestModelAccess(t *testing.T) {
	_, h, e := plainAPI(t)
	st := e.Store()
	admin := adminSession(t, st, "boss")
	tok, dev := userSession(t, st, "dev")
	yes := true
	pv, _ := st.CreateProvider("vendor", core.KindOpenAI, "https://api.openai.com/v1", "k")
	_ = st.SyncModels(pv.ID, []string{"big", "small"}, map[string]store.Caps{"big": {Tools: &yes}, "small": {Tools: &yes}})
	big, small := pv.ID+"/big", pv.ID+"/small"
	p := &store.Project{Name: "p", DefaultModel: small}
	if err := st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	_ = st.SetMember(p.ID, dev.ID, store.RoleMember, "manual", "")
	if c, _ := call(t, h, "PUT", "/api/v1/models/restricted", admin, map[string]any{"model_id": big, "restricted": true}); c != 200 {
		t.Fatal("restrict")
	}
	if c, out := call(t, h, "POST", "/api/v1/projects/"+p.ID+"/threads", tok, map[string]any{"model_id": big, "kind": "chat"}); c != 403 {
		t.Fatalf("a member picked a restricted model: %d %v", c, out)
	}
	c, out := call(t, h, "POST", "/api/v1/projects/"+p.ID+"/threads", tok, map[string]any{"model_id": small, "kind": "chat"})
	if c != 201 {
		t.Fatalf("a member's chat: %d %v", c, out)
	}
	if actor := st.ThreadActor(out["id"].(string)); actor != dev.ID {
		t.Fatalf("the chat runs for %q", actor)
	}
	_ = st.SetMember(p.ID, dev.ID, store.RoleMaintainer, "manual", "")
	if c, out := call(t, h, "POST", "/api/v1/projects/"+p.ID+"/threads", tok, map[string]any{"model_id": big, "kind": "chat"}); c != 201 {
		t.Fatalf("a maintainer can't pick a restricted model: %d %v", c, out)
	}
	if c, _ := call(t, h, "PUT", "/api/v1/projects/"+p.ID+"/models", tok, map[string]any{"models": []string{small}}); c != 403 {
		t.Fatalf("a maintainer set the model list: %d", c)
	}
	if c, out := call(t, h, "PUT", "/api/v1/projects/"+p.ID+"/models", admin, map[string]any{"models": []string{small}, "effort_cap": "medium"}); c != 200 {
		t.Fatalf("model list %d %v", c, out)
	}
	if c, _ := call(t, h, "POST", "/api/v1/projects/"+p.ID+"/threads", admin, map[string]any{"model_id": big, "kind": "chat"}); c != 403 {
		t.Fatalf("a model off the project's list: %d", c)
	}
	// budgets: set, read by the project, and reported
	if c, out := call(t, h, "PUT", "/api/v1/budgets", admin, map[string]any{"scope": "project", "target": p.ID, "soft_usd": 10, "hard_usd": 20}); c != 200 {
		t.Fatalf("budget %d %v", c, out)
	}
	if c, out := call(t, h, "GET", "/api/v1/projects/"+p.ID+"/budget", tok, nil); c != 200 || out["budget"] == nil {
		t.Fatalf("project budget for a maintainer: %d %v", c, out)
	}
	if c, _ := call(t, h, "PUT", "/api/v1/budgets", tok, map[string]any{"scope": "project", "target": p.ID, "hard_usd": 1000}); c != 403 {
		t.Fatalf("a maintainer raised the budget: %d", c)
	}
	req := httptest.NewRequest("GET", "/api/v1/usage/report?format=csv", nil)
	req.Header.Set("Authorization", "Bearer "+admin)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != 200 || !strings.HasPrefix(rec.Body.String(), "month,user,project,model") {
		t.Fatalf("usage CSV %d %q", rec.Code, rec.Body.String())
	}
	if c, _ := call(t, h, "PUT", "/api/v1/settings/pause", admin, map[string]any{"paused": true}); c != 200 || !e.Paused() {
		t.Fatal("kill switch")
	}
	if _, out := call(t, h, "GET", "/api/v1/whoami", tok, nil); out["paused"] != true {
		t.Fatalf("whoami doesn't say paused: %v", out)
	}
}
