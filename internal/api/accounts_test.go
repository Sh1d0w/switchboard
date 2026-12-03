package api

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"switchboard/internal/auth"
	"switchboard/internal/core"
	"switchboard/internal/store"
)

// asAdmin makes the server's first admin (with a second factor, freshly re-authenticated)
// and sends every request through h with their session, unless it carries its own
// Authorization. The tests of other features run as this admin.
func asAdmin(t *testing.T, e *core.Engine, h http.Handler) http.Handler {
	t.Helper()
	return asAdminNamed(t, e.Store(), h, store.NewID("admin-"))
}

func asAdminNamed(t *testing.T, st *store.Store, h http.Handler, name string) http.Handler {
	t.Helper()
	tok := adminSession(t, st, name)
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Header.Get("Authorization") == "" {
			r.Header.Set("Authorization", "Bearer "+tok)
		}
		h.ServeHTTP(w, r)
	})
}

var testHash = sync1(func() string { return auth.HashPassword("a long test password") })

// sync1 runs f once (hashing is slow; tests make many admins).
func sync1(f func() string) func() string {
	var v string
	return func() string {
		if v == "" {
			v = f()
		}
		return v
	}
}

func adminSession(t *testing.T, st *store.Store, name string) string {
	t.Helper()
	u := &store.User{Name: name, Admin: true}
	var err error
	if !st.HasUsers() {
		err = st.ClaimServer(u, testHash())
	} else {
		err = st.CreateUser(u, testHash())
	}
	if err != nil {
		t.Fatal(err)
	}
	if err := st.SetTOTP(u.ID, auth.NewTOTPSecret(), 0); err != nil {
		t.Fatal(err)
	}
	tok, hash := auth.NewToken(auth.SessionPrefix)
	s, err := st.CreateSession(u.ID, store.SessionDesktop, "test", hash)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := st.MarkReauth(s.ID); err != nil {
		t.Fatal(err)
	}
	return tok
}

func plainAPI(t *testing.T) (*API, http.Handler, *core.Engine) {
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
	t.Cleanup(e.Close)
	a, h := build(e, &Network{PublicURLs: []string{"http://127.0.0.1:7777"}}, nil)
	return a, h, e
}

func call(t *testing.T, h http.Handler, method, path, token string, body any) (int, map[string]any) {
	t.Helper()
	b, _ := json.Marshal(body)
	if body == nil {
		b = nil
	}
	return do(t, h, method, path, token, string(b))
}

// A new server answers nothing but the open routes until it's claimed with its setup code;
// the claim makes the admin, who must set up a second factor before using admin powers.
func TestClaimAndSignIn(t *testing.T) {
	a, h, e := plainAPI(t)
	if c, out := call(t, h, "GET", "/api/v1/health", "", nil); c != 200 || out["auth"] != "setup" {
		t.Fatalf("health %d %v", c, out)
	}
	if c, out := call(t, h, "GET", "/api/v1/whoami", "", nil); c != 200 || out["url"] != nil || out["version"] == nil {
		t.Fatalf("whoami before sign-in shows more than the version: %v", out)
	}
	if c, _ := call(t, h, "GET", "/api/v1/projects", "", nil); c != 401 {
		t.Fatalf("projects on an unclaimed server: %d", c)
	}
	code, err := os.ReadFile(filepath.Join(e.DataDir(), "setup-code"))
	if err != nil {
		t.Fatal(err)
	}
	if fi, _ := os.Stat(filepath.Join(e.DataDir(), "setup-code")); fi.Mode().Perm() != 0o600 {
		t.Fatalf("setup-code mode %v", fi.Mode())
	}
	claim := map[string]any{"setup_code": "WRONG-CODE", "name": "mara", "password": "a long enough passphrase", "device": map[string]string{"name": "laptop", "kind": "desktop"}}
	if c, _ := call(t, h, "POST", "/api/v1/auth/claim", "", claim); c != 401 {
		t.Fatalf("claim with a wrong code: %d", c)
	}
	claim["setup_code"] = strings.ToLower(strings.TrimSpace(string(code)))
	c, out := call(t, h, "POST", "/api/v1/auth/claim", "", claim)
	if c != 200 || out["token"] == nil {
		t.Fatalf("claim: %d %v", c, out)
	}
	tok := out["token"].(string)
	if _, err := os.Stat(filepath.Join(e.DataDir(), "setup-code")); !os.IsNotExist(err) {
		t.Fatal("setup-code left behind after the claim")
	}
	if c, _ := call(t, h, "POST", "/api/v1/auth/claim", "", claim); c != 409 {
		t.Fatalf("a second claim: %d", c)
	}
	// admin powers wait for the second factor
	if c, out := call(t, h, "GET", "/api/v1/providers", tok, nil); c != 403 || out["totp_setup"] != true {
		t.Fatalf("admin without TOTP: %d %v", c, out)
	}
	c, out = call(t, h, "POST", "/api/v1/me/totp/start", tok, nil)
	if c != 200 {
		t.Fatalf("totp start %d %v", c, out)
	}
	secret := out["secret"].(string)
	if c, _ := call(t, h, "POST", "/api/v1/me/totp", tok, map[string]string{"code": "000000"}); c != 400 {
		t.Fatalf("a wrong code set up TOTP: %d", c)
	}
	if c, out := call(t, h, "POST", "/api/v1/me/totp", tok, map[string]string{"code": totpNow(secret, 0)}); c != 200 {
		t.Fatalf("totp confirm %d %v", c, out)
	}
	if c, _ := call(t, h, "GET", "/api/v1/providers", tok, nil); c != 200 {
		t.Fatalf("admin with TOTP: %d", c)
	}
	// sign in elsewhere: the second factor is asked for, and a code works once
	login := map[string]any{"name": "MARA", "password": "a long enough passphrase", "device": map[string]string{"name": "phone", "kind": "phone"}}
	if c, out := call(t, h, "POST", "/api/v1/auth/login", "", login); c != 401 || out["totp"] != true {
		t.Fatalf("login without the code: %d %v", c, out)
	}
	login["totp"] = totpNow(secret, 1) // (the next step: the claim's code used this one)
	c, out = call(t, h, "POST", "/api/v1/auth/login", "", login)
	if c != 200 {
		t.Fatalf("login %d %v", c, out)
	}
	phone := out["token"].(string)
	if c, _ := call(t, h, "POST", "/api/v1/auth/login", "", login); c != 401 {
		t.Fatal("a TOTP code worked twice")
	}
	if c, out := call(t, h, "GET", "/api/v1/whoami", phone, nil); c != 200 || out["user"].(map[string]any)["name"] != "mara" {
		t.Fatalf("whoami %v", out)
	}
	// sign out: that session ends, the other stays
	if c, _ := call(t, h, "POST", "/api/v1/auth/logout", phone, nil); c != 200 {
		t.Fatal("logout")
	}
	if c, _ := call(t, h, "GET", "/api/v1/projects", phone, nil); c != 401 {
		t.Fatal("a signed-out session still works")
	}
	if c, _ := call(t, h, "GET", "/api/v1/projects", tok, nil); c != 200 {
		t.Fatal("signing out on the phone ended the laptop's session")
	}
	_ = a
}

func totpNow(secret string, ahead int64) string {
	return auth.TOTPCode(secret, time.Now().Add(time.Duration(ahead)*30*time.Second))
}

// Wrong passwords slow the next tries down, for that name; the right one still works for
// others.
func TestLoginSlowsDown(t *testing.T) {
	_, h, e := plainAPI(t)
	adminSession(t, e.Store(), "mara")
	bad := map[string]any{"name": "mara", "password": "wrong wrong wrong"}
	codes := []int{}
	for i := 0; i < 5; i++ {
		c, _ := call(t, h, "POST", "/api/v1/auth/login", "", bad)
		codes = append(codes, c)
	}
	if codes[0] != 401 || codes[4] != 429 {
		t.Fatalf("codes %v: want 401s then 429", codes)
	}
	rec := httptest.NewRecorder()
	req := httptest.NewRequest("POST", "/api/v1/auth/login", strings.NewReader(`{"name":"mara","password":"x"}`))
	h.ServeHTTP(rec, req)
	if rec.Header().Get("Retry-After") == "" {
		t.Fatal("no Retry-After")
	}
	if c, _ := call(t, h, "POST", "/api/v1/auth/login", "", map[string]any{"name": "nobody", "password": "wrong wrong wrong"}); c != 401 {
		t.Fatalf("another name was slowed down too: %d", c)
	}
}

// With accounts required, every route but the open ones refuses a request without a token,
// or with a made-up one.
func TestEveryRouteNeedsSignIn(t *testing.T) {
	a, h, e := plainAPI(t)
	adminSession(t, e.Store(), "mara")
	for _, rt := range a.routes {
		method, path, _ := strings.Cut(rt.Pattern, " ")
		path = strings.NewReplacer("{id}", "x1", "{id...}", "x1/y", "{sha}", strings.Repeat("a", 64), "{name}", "n", "{path...}", "a.md",
			"{server}", "s", "{state}", "st", "{file}", "f", "{sid}", "s1", "{tid}", "t1", "{uid}", "u1", "{iid}", "i1").Replace(path)
		for _, tok := range []string{"", "sbs_madeup", "sbp_madeup", "Basic x"} {
			req := httptest.NewRequest(method, path, strings.NewReader("{}"))
			if tok != "" {
				req.Header.Set("Authorization", "Bearer "+tok)
			}
			rec := httptest.NewRecorder()
			h.ServeHTTP(rec, req)
			if rt.Perm.Level == auth.Open {
				continue
			}
			if rec.Code != 401 {
				t.Errorf("%s with %q: %d, want 401", rt.Pattern, tok, rec.Code)
			}
		}
	}
	// outside the route table: the machine API needs a machine token (GitHub's setup pages
	// are single-use states of their own)
	for _, p := range []string{"/machine/v1/poll"} {
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, httptest.NewRequest("GET", p, nil))
		if rec.Code == 200 {
			t.Errorf("%s answered 200 without credentials", p)
		}
	}
}

// A personal token works for the API but can't manage the account, re-authenticate or do
// what needs it; a read-only one only reads.
func TestPersonalTokens(t *testing.T) {
	_, h, e := plainAPI(t)
	tok := adminSession(t, e.Store(), "mara")
	c, out := call(t, h, "POST", "/api/v1/me/tokens", tok, map[string]any{"name": "ci", "days": 30})
	if c != 200 {
		t.Fatalf("create token %d %v", c, out)
	}
	pat := out["token"].(string)
	if !strings.HasPrefix(pat, "sbp_") {
		t.Fatalf("token %q", pat)
	}
	if c, _ := call(t, h, "GET", "/api/v1/providers", pat, nil); c != 200 {
		t.Fatalf("token can't read: %d", c)
	}
	for _, x := range []struct{ method, path string }{
		{"POST", "/api/v1/me/tokens"}, {"PUT", "/api/v1/me/password"}, {"POST", "/api/v1/auth/reauth"},
		{"GET", "/api/v1/me/sessions"}, {"POST", "/api/v1/me/totp/start"}, {"POST", "/api/v1/users/invites"},
		{"GET", "/api/v1/export"},
	} {
		if c, _ := call(t, h, x.method, x.path, pat, map[string]any{"name": "x", "days": 1}); c != 403 {
			t.Errorf("a personal token reached %s %s: %d", x.method, x.path, c)
		}
	}
	if c, _ := call(t, h, "POST", "/api/v1/me/tokens", tok, map[string]any{"name": "too long", "days": 400}); c != 400 {
		t.Fatalf("a token past the maximum: %d", c)
	}
	_, out = call(t, h, "POST", "/api/v1/me/tokens", tok, map[string]any{"name": "ro", "days": 1, "read_only": true})
	ro := out["token"].(string)
	if c, _ := call(t, h, "GET", "/api/v1/projects", ro, nil); c != 200 {
		t.Fatal("read-only token can't read")
	}
	if c, _ := call(t, h, "POST", "/api/v1/projects", ro, map[string]any{"name": "p"}); c != 403 {
		t.Fatalf("read-only token wrote: %d", c)
	}
}

// Invitations make admins (for now); the last admin can't be removed; disabling someone
// ends their sessions; a reset code sets a new password and ends their sessions.
func TestPeople(t *testing.T) {
	_, h, e := plainAPI(t)
	st := e.Store()
	tok := adminSession(t, st, "mara")
	marta, _ := st.UserByName("mara")
	if c, _ := call(t, h, "DELETE", "/api/v1/users/"+marta.ID, tok, nil); c != 409 {
		t.Fatalf("deleting the last active admin: %d", c)
	}
	if c, _ := call(t, h, "PATCH", "/api/v1/users/"+marta.ID, tok, map[string]any{"disabled": true}); c != 409 {
		t.Fatalf("disabling the last active admin: %d", c)
	}
	c, out := call(t, h, "POST", "/api/v1/users/invites", tok, map[string]any{"display": "Dev", "admin": true})
	if c != 200 {
		t.Fatalf("invite %d %v", c, out)
	}
	code := out["code"].(string)
	accept := map[string]any{"code": code, "name": "dev", "password": "dev's long password"}
	c, out = call(t, h, "POST", "/api/v1/auth/accept", "", accept)
	if c != 200 || out["user"].(map[string]any)["admin"] != true {
		t.Fatalf("accept %d %v", c, out)
	}
	devTok := out["token"].(string)
	if c, _ := call(t, h, "POST", "/api/v1/auth/accept", "", accept); c != 401 {
		t.Fatalf("an invitation worked twice: %d", c)
	}
	dev, _ := st.UserByName("dev")
	// dev has no second factor yet: no admin powers
	if c, _ := call(t, h, "GET", "/api/v1/users", devTok, nil); c != 403 {
		t.Fatalf("admin without TOTP listed users: %d", c)
	}
	if c, _ := call(t, h, "PATCH", "/api/v1/users/"+dev.ID, tok, map[string]any{"disabled": true}); c != 200 {
		t.Fatal("disable")
	}
	if c, _ := call(t, h, "GET", "/api/v1/whoami", devTok, nil); c != 200 {
		t.Fatal("whoami")
	}
	if c, _ := call(t, h, "POST", "/api/v1/me/totp/start", devTok, nil); c != 401 {
		t.Fatalf("a disabled user's session still works: %d", c)
	}
	// a reset code
	c, out = call(t, h, "POST", "/api/v1/users/"+marta.ID+"/reset-password", tok, nil)
	if c != 200 {
		t.Fatalf("reset %d %v", c, out)
	}
	if c, out := call(t, h, "POST", "/api/v1/auth/accept", "", map[string]any{"code": out["code"], "password": "a brand new passphrase"}); c != 200 || out["name"] != "mara" {
		t.Fatalf("reset accept %d %v", c, out)
	}
	if c, _ := call(t, h, "GET", "/api/v1/users", tok, nil); c != 401 {
		t.Fatal("a password reset left the old sessions working")
	}
}

// Routes that hand over the server need a recent re-authentication.
func TestReauth(t *testing.T) {
	_, h, e := plainAPI(t)
	st := e.Store()
	adminSession(t, st, "mara")
	u, _ := st.UserByName("mara")
	// a session without a recent re-auth
	tok, hash := auth.NewToken(auth.SessionPrefix)
	if _, err := st.CreateSession(u.ID, store.SessionDesktop, "old", hash); err != nil {
		t.Fatal(err)
	}
	if c, out := call(t, h, "POST", "/api/v1/users/invites", tok, map[string]any{"admin": true}); c != 403 || out["reauth"] != true {
		t.Fatalf("stale re-auth: %d %v", c, out)
	}
	secret, _, _ := st.TOTP(u.ID)
	if c, _ := call(t, h, "POST", "/api/v1/auth/reauth", tok, map[string]any{"password": "wrong password!!"}); c != 401 {
		t.Fatal("re-auth with a wrong password")
	}
	if c, out := call(t, h, "POST", "/api/v1/auth/reauth", tok, map[string]any{"password": "a long test password", "totp": totpNow(secret, 0)}); c != 200 {
		t.Fatalf("reauth %d %v", c, out)
	}
	if c, _ := call(t, h, "POST", "/api/v1/users/invites", tok, map[string]any{"admin": true}); c != 200 {
		t.Fatal("fresh re-auth refused")
	}
}

// A server upgraded from before accounts (or restored from such a backup) starts in setup
// mode: nothing answers until it's claimed with its setup code, and then its data is all there.
// There's no way to run without accounts.
func TestUpgradedServerNeedsClaiming(t *testing.T) {
	_, h, e := plainAPI(t)
	pv, err := e.Store().CreateProvider("p", "openai-compatible", "http://x/v1", "")
	if err != nil {
		t.Fatal(err)
	}
	if c, out := call(t, h, "GET", "/api/v1/health", "", nil); out["auth"] != "setup" || c != 200 {
		t.Fatalf("health %v", out)
	}
	if c, _ := call(t, h, "GET", "/api/v1/providers", "", nil); c != 401 {
		t.Fatalf("an upgraded server answered without a sign-in: %d", c)
	}
	code, err := os.ReadFile(filepath.Join(e.DataDir(), "setup-code"))
	if err != nil {
		t.Fatal(err)
	}
	req := httptest.NewRequest("GET", "/api/v1/providers", nil)
	req.Header.Set("X-Setup-Code", strings.TrimSpace(string(code)))
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != 401 {
		t.Fatalf("the setup code opened a route it isn't for: %d", rec.Code)
	}
	claim := map[string]any{"setup_code": strings.TrimSpace(string(code)), "name": "mara", "password": "a long enough passphrase", "device": map[string]string{"name": "laptop", "kind": "desktop"}}
	c, out := call(t, h, "POST", "/api/v1/auth/claim", "", claim)
	if c != 200 || out["token"] == nil {
		t.Fatalf("claim: %d %v", c, out)
	}
	u, err := e.Store().UserByName("mara")
	if err != nil {
		t.Fatal(err)
	}
	if err := e.Store().SetTOTP(u.ID, auth.NewTOTPSecret(), 0); err != nil {
		t.Fatal(err)
	}
	if list := getList(t, h, "/api/v1/providers", out["token"].(string)); len(list) != 1 || list[0]["id"] != pv.ID {
		t.Fatalf("the upgraded server's data after the claim: %v", list)
	}
}

// Break-glass: from the server's shell, a reset code for a locked-out admin, a removed
// second factor, an admin made again; a setup code only while nobody has claimed it.
func TestBreakGlass(t *testing.T) {
	a, h, e := plainAPI(t)
	bg := a.breakGlass()
	if c, out := do(t, bg, "POST", "/setup-code", "", ""); c != 200 || out["code"] == nil {
		t.Fatalf("setup code on an unclaimed server: %d %v", c, out)
	}
	adminSession(t, e.Store(), "mara")
	if c, _ := do(t, bg, "POST", "/setup-code", "", ""); c != 400 {
		t.Fatalf("a setup code for a claimed server: %d", c)
	}
	c, out := do(t, bg, "POST", "/reset-password", "", `{"name":"mara"}`)
	if c != 200 {
		t.Fatalf("reset %d %v", c, out)
	}
	if c, _ := call(t, h, "POST", "/api/v1/auth/accept", "", map[string]any{"code": out["code"], "password": "back in after all"}); c != 200 {
		t.Fatalf("break-glass reset code refused: %d", c)
	}
	if c, _ := do(t, bg, "POST", "/reset-totp", "", `{"name":"mara"}`); c != 200 {
		t.Fatal("reset totp")
	}
	if u, _ := e.Store().UserByName("mara"); u.TOTP {
		t.Fatal("second factor still set")
	}
	if c, _ := do(t, bg, "POST", "/reset-password", "", `{"name":"nobody"}`); c != 404 {
		t.Fatal("unknown name")
	}
	l, _ := e.Store().Audit(store.AuditFilter{})
	n := 0
	for _, x := range l {
		if x.ActorName == "break-glass" {
			n++
		}
	}
	if n != 3 {
		t.Fatalf("break-glass audit rows: %d, want 3", n)
	}
}
