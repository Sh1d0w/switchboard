package api

import (
	"fmt"
	"net/http/httptest"
	"strings"
	"testing"
)

// A machine's token can be replaced: the old one stops at once, the new one works, and the
// answer carries the install command to run again. It needs a fresh re-authentication.
func TestMachineTokenRotation(t *testing.T) {
	_, h := testAPI(t)
	c, out := do(t, h, "POST", "/api/v1/machines", "", `{"name":"box"}`)
	if c != 201 {
		t.Fatalf("machine: %d %v", c, out)
	}
	id := out["machine"].(map[string]any)["id"].(string)
	old := out["token"].(string)
	machineCalls := func(tok string) int {
		req := httptest.NewRequest("GET", "/machine/v1/binary", nil)
		req.Header.Set("Authorization", "Bearer "+tok)
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, req)
		return rec.Code
	}
	if c := machineCalls(old); c == 401 {
		t.Fatalf("the new machine's token refused")
	}
	c, out = do(t, h, "POST", "/api/v1/machines/"+id+"/token", "", "")
	if c != 200 || !strings.HasPrefix(out["token"].(string), "sbm_") || !strings.Contains(out["install"].(string), "/machine/install.sh") {
		t.Fatalf("rotation: %d %v", c, out)
	}
	if c := machineCalls(old); c != 401 {
		t.Fatalf("the old token still works: %d", c)
	}
	if c := machineCalls(out["token"].(string)); c == 401 {
		t.Fatalf("the new token refused")
	}
	if c, _ := do(t, h, "POST", "/api/v1/machines/local/token", "", ""); c < 400 {
		t.Fatalf("this machine got a token: %d", c)
	}
}

// Admins see what protects the server; metrics are Prometheus text; a managed server
// refuses in-app updates.
func TestSecuritySummaryAndMetrics(t *testing.T) {
	a, h := testAPI(t)
	c, out := do(t, h, "GET", "/api/v1/settings/security", "", "")
	if c != 200 || out["vault_key"] != "file" || out["mesh_tls"] != false || out["sso"] != false {
		t.Fatalf("security: %d %v", c, out)
	}
	if v := out["encrypted_volume"]; v != "yes" && v != "no" && v != "unknown" {
		t.Fatalf("encrypted_volume %v", v)
	}
	if adm := out["admins"].([]any); len(adm) != 1 || len(out["admins_without_second_factor"].([]any)) != 0 {
		t.Fatalf("admins %v", out)
	}
	req := httptest.NewRequest("GET", "/api/v1/metrics", nil)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	body := rec.Body.String()
	if rec.Code != 200 || !strings.Contains(body, `switchboard_users{state="active"} 1`) || !strings.Contains(body, "# TYPE switchboard_spend_month_usd gauge") {
		t.Fatalf("metrics: %d\n%s", rec.Code, body)
	}
	a.up.managed = true
	if _, out := do(t, h, "GET", "/api/v1/whoami", "", ""); out["managed"] != true || out["updatable"] != false {
		t.Fatalf("whoami on a managed server: %v", out)
	}
	if c, out := do(t, h, "POST", "/api/v1/server/update", "", `{"version":"x"}`); c < 400 || !strings.Contains(fmt.Sprint(out), "managed") {
		t.Fatalf("update on a managed server: %d %v", c, out)
	}
}
