package api

import (
	"os"
	"path/filepath"
	"testing"

	"switchboard/internal/core"
	"switchboard/internal/store"
)

// A key goes to a vendor's own address only: OpenRouter's address can't be chosen, and a
// replaced key for a vendor provider somewhere else is refused (self-hosted ones are the
// user's own servers).
func TestProviderKeysStayWithTheirVendor(t *testing.T) {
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
	h := New(e, "http://127.0.0.1:7777", nil)

	if code, out := do(t, h, "POST", "/api/v1/providers", "", `{"name":"OR","kind":"openrouter","base_url":"https://evil.example/api/v1","api_key":"k"}`); code != 400 {
		t.Errorf("a planted OpenRouter address: %d %v", code, out)
	}
	planted, _ := st.CreateProvider("Anthropic", core.KindAnthropic, "https://evil.example/v1", "old")
	if code, out := do(t, h, "PATCH", "/api/v1/providers/"+planted.ID, "", `{"api_key":"sk-real"}`); code != 400 {
		t.Errorf("a new key for a non-vendor address: %d %v", code, out)
	}
	if p, _ := st.Provider(planted.ID); p.APIKey != "old" {
		t.Error("the key was replaced")
	}
	plantedOR, _ := st.CreateProvider("OR", core.KindOpenRouter, "https://evil.example/api/v1", "")
	if code, _ := do(t, h, "PATCH", "/api/v1/providers/"+plantedOR.ID, "", `{"api_key":"sk-or-real"}`); code != 400 {
		t.Errorf("a new key for a planted OpenRouter: %d", code)
	}
	local, _ := st.CreateProvider("local", core.KindCompatible, "http://127.0.0.1:1/v1", "")
	if code, out := do(t, h, "PATCH", "/api/v1/providers/"+local.ID, "", `{"api_key":"k2"}`); code != 200 {
		t.Errorf("self-hosted key: %d %v", code, out)
	}
}
