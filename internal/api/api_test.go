package api

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"switchboard/internal/core"
	"switchboard/internal/store"
)

func newTestAPI(t *testing.T) http.Handler {
	t.Helper()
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
	return New(e, "owner-token", "https://box.example.ts.net")
}

func do(t *testing.T, h http.Handler, method, path, token, body string) (int, map[string]any) {
	t.Helper()
	req := httptest.NewRequest(method, path, strings.NewReader(body))
	if token != "" {
		req.Header.Set("Authorization", "Bearer "+token)
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	var out map[string]any
	_ = json.Unmarshal(rec.Body.Bytes(), &out)
	return rec.Code, out
}

func TestDevices(t *testing.T) {
	h := newTestAPI(t)
	if code, _ := do(t, h, "GET", "/api/v1/projects", "", ""); code != 401 {
		t.Fatalf("no token: %d", code)
	}
	code, r := do(t, h, "POST", "/api/v1/devices", "owner-token", `{"name":"phone"}`)
	if code != 201 || r["url"] != "https://box.example.ts.net" {
		t.Fatalf("add device: %d %v", code, r)
	}
	tok := r["token"].(string)
	id := r["device"].(map[string]any)["id"].(string)

	if code, _ := do(t, h, "GET", "/api/v1/projects", tok, ""); code != 200 {
		t.Errorf("device token can't use the API: %d", code)
	}
	if code, r := do(t, h, "GET", "/api/v1/whoami", tok, ""); code != 200 || r["owner"] != false {
		t.Errorf("whoami: %d %v", code, r)
	}
	if code, _ := do(t, h, "POST", "/api/v1/devices", tok, `{"name":"more"}`); code == 201 {
		t.Error("a device minted another device")
	}
	if code, _ := do(t, h, "DELETE", "/api/v1/devices/"+id, tok, ""); code == 200 {
		t.Error("a device revoked a device")
	}
	if code, _ := do(t, h, "GET", "/api/v1/projects", tok+"x", ""); code != 401 {
		t.Errorf("wrong token accepted: %d", code)
	}
	if code, _ := do(t, h, "DELETE", "/api/v1/devices/"+id, "owner-token", ""); code != 200 {
		t.Errorf("revoke: %d", code)
	}
	if code, _ := do(t, h, "GET", "/api/v1/projects", tok, ""); code != 401 {
		t.Errorf("revoked token still works: %d", code)
	}
}

func TestHostGuard(t *testing.T) {
	h := HostGuard(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {}), "https://box.example.org")
	for host, want := range map[string]int{"127.0.0.1:7777": 200, "localhost:7777": 200, "[::1]:7777": 200,
		"box.example.org": 200, "box.tail1234.ts.net": 200, "100.101.102.103:7777": 200, "evil.example.com:7777": 421, "attacker.test": 421} {
		req := httptest.NewRequest("GET", "/api/v1/health", nil)
		req.Host = host
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, req)
		if rec.Code != want {
			t.Errorf("Host %s: %d, want %d", host, rec.Code, want)
		}
	}
}

// The app a server was set up from gets an admin token: it manages the server like the owner,
// and setting up again from the same computer replaces its earlier token.
func TestAdminDevice(t *testing.T) {
	h := newTestAPI(t)
	_, old := do(t, h, "POST", "/api/v1/devices", "owner-token", `{"name":"laptop"}`)
	_, r := do(t, h, "POST", "/api/v1/devices", "owner-token", `{"name":"laptop","admin":true,"replace":true}`)
	admin := r["token"].(string)
	if code, _ := do(t, h, "GET", "/api/v1/projects", old["token"].(string), ""); code != 401 {
		t.Errorf("the replaced token still works: %d", code)
	}
	if code, r := do(t, h, "GET", "/api/v1/whoami", admin, ""); code != 200 || r["owner"] != true {
		t.Errorf("whoami for an admin: %d %v", code, r)
	}
	code, r := do(t, h, "POST", "/api/v1/devices", admin, `{"name":"phone"}`)
	if code != 201 {
		t.Fatalf("an admin couldn't add a device: %d %v", code, r)
	}
	if code, _ := do(t, h, "POST", "/api/v1/machines", r["token"].(string), `{"name":"m1"}`); code == 201 {
		t.Error("a regular device added a machine")
	}
	if code, r := do(t, h, "POST", "/api/v1/machines", admin, `{"name":"m1"}`); code != 201 {
		t.Errorf("an admin couldn't add a machine: %d %v", code, r)
	}
}
