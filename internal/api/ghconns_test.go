package api

import (
	"net/http"
	"strings"
	"testing"
)

// Named GitHub App setups: old clients (no body) get a default, names are unique, renames
// are checked.
func TestGitHubConnectionRoutes(t *testing.T) {
	h := newTestAPI(t)
	code, out := do(t, h, "POST", "/api/v1/connections/github", "", "")
	if code != 200 || !strings.Contains(out["url"].(string), "/connect/github/start?state=") {
		t.Fatalf("no body: %d %v", code, out)
	}
	if code, out = do(t, h, "POST", "/api/v1/connections/github", "", `{"name":"Work"}`); code != 200 {
		t.Fatalf("named: %d %v", code, out)
	}
	if code, out = do(t, h, "POST", "/api/v1/connections/github", "", `{"name":"`+strings.Repeat("x", 61)+`"}`); code != http.StatusBadRequest {
		t.Fatalf("too long: %d %v", code, out)
	}
	if code, out = do(t, h, "POST", "/api/v1/connections/github/token", "", `{"name":"","token":"x"}`); code != http.StatusBadRequest {
		t.Fatalf("token without name: %d %v", code, out)
	}
	if code, out = do(t, h, "PATCH", "/api/v1/connections/cn_nope", "", `{"name":"A"}`); code != http.StatusNotFound {
		t.Fatalf("rename missing: %d %v", code, out)
	}
}
