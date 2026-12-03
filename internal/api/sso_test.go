package api

import (
	"context"
	"crypto/hmac"
	"crypto/rand"
	"crypto/rsa"
	"crypto/sha256"
	"crypto/x509"
	"encoding/base64"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"net/url"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/go-jose/go-jose/v4"

	"switchboard/internal/auth"
	"switchboard/internal/store"
)

// fakeIdP is an OIDC provider: discovery, keys, and a token endpoint that answers the codes
// a test hands it with the ID token it was told to sign.
type fakeIdP struct {
	t     *testing.T
	srv   *httptest.Server
	key   *rsa.PrivateKey
	mu    sync.Mutex
	codes map[string]codeGrant
	// what the next refresh answers: "" a new ID token, or an OAuth error code
	refresh string
}

type codeGrant struct {
	claims    map[string]any
	challenge string
	raw       string // an ID token to send as is (forged ones)
}

func newFakeIdP(t *testing.T) *fakeIdP {
	key, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		t.Fatal(err)
	}
	f := &fakeIdP{t: t, key: key, codes: map[string]codeGrant{}}
	mux := http.NewServeMux()
	mux.HandleFunc("GET /.well-known/openid-configuration", func(w http.ResponseWriter, r *http.Request) {
		_ = json.NewEncoder(w).Encode(map[string]any{"issuer": f.srv.URL, "authorization_endpoint": f.srv.URL + "/authorize",
			"token_endpoint": f.srv.URL + "/token", "jwks_uri": f.srv.URL + "/keys", "id_token_signing_alg_values_supported": []string{"RS256"},
			"code_challenge_methods_supported": []string{"S256"}})
	})
	mux.HandleFunc("GET /keys", func(w http.ResponseWriter, r *http.Request) {
		_ = json.NewEncoder(w).Encode(jose.JSONWebKeySet{Keys: []jose.JSONWebKey{{Key: &key.PublicKey, KeyID: "k1", Algorithm: "RS256", Use: "sig"}}})
	})
	mux.HandleFunc("POST /token", func(w http.ResponseWriter, r *http.Request) {
		_ = r.ParseForm()
		w.Header().Set("Content-Type", "application/json")
		f.mu.Lock()
		defer f.mu.Unlock()
		if r.Form.Get("grant_type") == "refresh_token" {
			if f.refresh != "" {
				w.WriteHeader(400)
				_ = json.NewEncoder(w).Encode(map[string]string{"error": f.refresh})
				return
			}
			_ = json.NewEncoder(w).Encode(map[string]any{"access_token": "at", "token_type": "Bearer", "refresh_token": "rt2"})
			return
		}
		g, ok := f.codes[r.Form.Get("code")]
		delete(f.codes, r.Form.Get("code"))
		if !ok || auth.Challenge(r.Form.Get("code_verifier")) != g.challenge {
			w.WriteHeader(400)
			_ = json.NewEncoder(w).Encode(map[string]string{"error": "invalid_grant"})
			return
		}
		idt := g.raw
		if idt == "" {
			idt = f.sign(g.claims)
		}
		_ = json.NewEncoder(w).Encode(map[string]any{"access_token": "at", "token_type": "Bearer", "id_token": idt, "refresh_token": "rt1"})
	})
	f.srv = httptest.NewServer(mux)
	t.Cleanup(f.srv.Close)
	return f
}

func (f *fakeIdP) sign(claims map[string]any) string {
	sig, err := jose.NewSigner(jose.SigningKey{Algorithm: jose.RS256, Key: f.key}, (&jose.SignerOptions{}).WithHeader("kid", "k1"))
	if err != nil {
		f.t.Fatal(err)
	}
	b, _ := json.Marshal(claims)
	obj, err := sig.Sign(b)
	if err != nil {
		f.t.Fatal(err)
	}
	s, _ := obj.CompactSerialize()
	return s
}

// claims are a valid ID token's for a sign-in started with nonce.
func (f *fakeIdP) claims(sub, nonce string, extra map[string]any) map[string]any {
	c := map[string]any{"iss": f.srv.URL, "aud": "switchboard", "sub": sub, "nonce": nonce, "iat": time.Now().Unix(),
		"exp": time.Now().Add(time.Hour).Unix(), "auth_time": time.Now().Unix()}
	for k, v := range extra {
		c[k] = v
	}
	return c
}

// flow starts a sign-in with start (a route and token), and returns its state and nonce and
// the verifier the app keeps.
func startSSO(t *testing.T, h http.Handler, path, tok string, body map[string]any) (state, nonce, verifier, challenge string) {
	t.Helper()
	verifier, _ = auth.NewToken("")
	verifier = strings.Repeat("v", 10) + verifier
	challenge = auth.Challenge(verifier)
	if body == nil {
		body = map[string]any{}
	}
	body["redirect"], body["code_challenge"] = auth.RedirectLoopback, challenge
	c, out := call(t, h, "POST", path, tok, body)
	if c != 200 {
		t.Fatalf("%s: %d %v", path, c, out)
	}
	u, _ := url.Parse(out["url"].(string))
	q := u.Query()
	if q.Get("code_challenge") != challenge || q.Get("redirect_uri") != auth.RedirectLoopback || q.Get("state") != out["state"] {
		t.Fatalf("authorize URL: %s", u)
	}
	return q.Get("state"), q.Get("nonce"), verifier, challenge
}

func (f *fakeIdP) grant(code string, g codeGrant) {
	f.mu.Lock()
	f.codes[code] = g
	f.mu.Unlock()
}

// The whole SSO life: settings, a test sign-in, turning it on, signing in (a new account
// with its groups' roles), re-auth through the IdP, and the daily check.
func TestSSO(t *testing.T) {
	a, h, e := plainAPI(t)
	st := e.Store()
	admin := adminSession(t, st, "boss")
	f := newFakeIdP(t)
	p := &store.Project{Name: "web"}
	_ = st.CreateProject(p)
	cfg := map[string]any{"issuer": f.srv.URL, "client_id": "switchboard", "label": "Acme SSO", "recheck": true,
		"admin_groups": []string{"sb-admins"}, "projects": []map[string]string{{"group": "web-devs", "project_id": p.ID, "role": "maintainer"}}}
	if c, out := call(t, h, "PUT", "/api/v1/settings/sso", admin, cfg); c != 200 {
		t.Fatalf("save %d %v", c, out)
	}
	cfg["enabled"] = true
	if c, _ := call(t, h, "PUT", "/api/v1/settings/sso", admin, cfg); c != 409 {
		t.Fatalf("turned on without a test: %d", c)
	}
	if c, _ := call(t, h, "POST", "/api/v1/auth/oidc/start", "", map[string]any{"redirect": auth.RedirectLoopback, "code_challenge": strings.Repeat("a", 43)}); c != 409 {
		t.Fatalf("a sign-in started while SSO is off: %d", c)
	}

	// the test sign-in: changes nothing, marks the settings tested, shows the mapping
	state, nonce, verifier, challenge := startSSO(t, h, "/api/v1/settings/sso/test", admin, nil)
	f.grant("t1", codeGrant{claims: f.claims("boss-at-idp", nonce, map[string]any{"groups": []string{"web-devs"}}), challenge: challenge})
	c, out := call(t, h, "POST", "/api/v1/auth/oidc/finish", "", map[string]any{"state": state, "code": "t1", "code_verifier": verifier})
	if c != 200 || out["projects"].(map[string]any)[p.ID] != "maintainer" {
		t.Fatalf("test sign-in %d %v", c, out)
	}
	if c, out := call(t, h, "PUT", "/api/v1/settings/sso", admin, cfg); c != 200 {
		t.Fatalf("turn on after the test: %d %v", c, out)
	}
	if _, out := call(t, h, "GET", "/api/v1/health", "", nil); out["sso"] == nil {
		t.Fatalf("health doesn't say SSO is on: %v", out)
	}

	// a first sign-in makes the account, with what its groups give
	state, nonce, verifier, challenge = startSSO(t, h, "/api/v1/auth/oidc/start", "", nil)
	f.grant("c1", codeGrant{claims: f.claims("ana-sub", nonce, map[string]any{"preferred_username": "ana", "name": "Ana",
		"email": "ana@acme.test", "email_verified": true, "groups": []string{"web-devs", "sb-admins"}}), challenge: challenge})
	c, out = call(t, h, "POST", "/api/v1/auth/oidc/finish", "", map[string]any{"state": state, "code": "c1", "code_verifier": verifier,
		"device": map[string]string{"name": "laptop", "kind": "desktop"}})
	if c != 200 {
		t.Fatalf("sign-in %d %v", c, out)
	}
	ana := out["token"].(string)
	user := out["user"].(map[string]any)
	if user["name"] != "ana" || user["admin"] != true || user["totp_required"] != false || user["sso"] != true {
		t.Fatalf("the new account: %v", user)
	}
	anaID := user["id"].(string)
	if st.Role(p.ID, anaID) != store.RoleMaintainer {
		t.Fatal("the group's project role wasn't applied")
	}
	// an SSO admin has admin powers (the IdP is their second factor) and no password to guess
	if c, _ := call(t, h, "GET", "/api/v1/users", ana, nil); c != 200 {
		t.Fatalf("an SSO admin's admin powers: %d", c)
	}
	if c, _ := call(t, h, "POST", "/api/v1/auth/login", "", map[string]any{"name": "ana", "password": ""}); c != 401 {
		t.Fatalf("password sign-in to an SSO account: %d", c)
	}
	// the same state twice: refused
	if c, _ := call(t, h, "POST", "/api/v1/auth/oidc/finish", "", map[string]any{"state": state, "code": "c1", "code_verifier": verifier}); c != 401 {
		t.Fatalf("a sign-in finished twice: %d", c)
	}

	// re-auth through the IdP: fresh, and the same IdP account
	state, nonce, verifier, challenge = startSSO(t, h, "/api/v1/me/oidc/start", ana, map[string]any{"purpose": "reauth"})
	f.grant("r1", codeGrant{claims: f.claims("someone-else", nonce, nil), challenge: challenge})
	if c, _ := call(t, h, "POST", "/api/v1/auth/oidc/finish", "", map[string]any{"state": state, "code": "r1", "code_verifier": verifier}); c != 401 {
		t.Fatalf("re-auth as another IdP account: %d", c)
	}
	state, nonce, verifier, challenge = startSSO(t, h, "/api/v1/me/oidc/start", ana, map[string]any{"purpose": "reauth"})
	f.grant("r2", codeGrant{claims: f.claims("ana-sub", nonce, map[string]any{"auth_time": time.Now().Add(-time.Hour).Unix()}), challenge: challenge})
	if c, _ := call(t, h, "POST", "/api/v1/auth/oidc/finish", "", map[string]any{"state": state, "code": "r2", "code_verifier": verifier}); c != 401 {
		t.Fatalf("re-auth with an old IdP sign-in: %d", c)
	}
	state, nonce, verifier, challenge = startSSO(t, h, "/api/v1/me/oidc/start", ana, map[string]any{"purpose": "reauth"})
	f.grant("r3", codeGrant{claims: f.claims("ana-sub", nonce, nil), challenge: challenge})
	if c, out := call(t, h, "POST", "/api/v1/auth/oidc/finish", "", map[string]any{"state": state, "code": "r3", "code_verifier": verifier}); c != 200 || out["reauth_until"] == nil {
		t.Fatalf("re-auth %d %v", c, out)
	}

	// the daily check: the IdP still knows her (nothing changes), then it doesn't (disabled)
	a.recheckOnce(context.Background(), time.Now().Add(25*time.Hour))
	if u, _ := st.User(anaID); u.Disabled {
		t.Fatal("disabled while the IdP still knows her")
	}
	f.mu.Lock()
	f.refresh = "temporarily_unavailable"
	f.mu.Unlock()
	a.recheckOnce(context.Background(), time.Now().Add(50*time.Hour))
	if u, _ := st.User(anaID); u.Disabled {
		t.Fatal("disabled because the IdP had a bad moment")
	}
	f.mu.Lock()
	f.refresh = "invalid_grant"
	f.mu.Unlock()
	a.recheckOnce(context.Background(), time.Now().Add(75*time.Hour))
	if u, _ := st.User(anaID); !u.Disabled {
		t.Fatal("still enabled after the IdP refused her")
	}
	if c, _ := call(t, h, "GET", "/api/v1/whoami", ana, nil); c != 200 {
		t.Fatal("whoami")
	}
	if c, _ := call(t, h, "GET", "/api/v1/projects", ana, nil); c != 401 {
		t.Fatalf("a disabled SSO account's session still works: %d", c)
	}
}

// Forged and mismatched ID tokens, and sign-ins that don't match how they were started,
// are refused.
func TestSSORefusesForgeries(t *testing.T) {
	_, h, e := plainAPI(t)
	st := e.Store()
	admin := adminSession(t, st, "boss")
	f := newFakeIdP(t)
	_ = st.SetSSO(store.SSOConfig{Enabled: true, Issuer: f.srv.URL, ClientID: "switchboard", TestedAt: 1}, nil)
	_ = admin
	b64 := base64.RawURLEncoding.EncodeToString
	pub, _ := x509.MarshalPKIXPublicKey(&f.key.PublicKey)
	hsWithPublicKey := func(claims map[string]any) string {
		head, _ := json.Marshal(map[string]string{"alg": "HS256", "kid": "k1"})
		body, _ := json.Marshal(claims)
		in := b64(head) + "." + b64(body)
		m := hmac.New(sha256.New, pub)
		m.Write([]byte(in))
		return in + "." + b64(m.Sum(nil))
	}
	none := func(claims map[string]any) string {
		head, _ := json.Marshal(map[string]string{"alg": "none"})
		body, _ := json.Marshal(claims)
		return b64(head) + "." + b64(body) + "."
	}
	for name, tc := range map[string]func(nonce string) codeGrant{
		"wrong audience": func(n string) codeGrant { return codeGrant{claims: f.claims("x", n, map[string]any{"aud": "another-app"})} },
		"wrong issuer":   func(n string) codeGrant { return codeGrant{claims: f.claims("x", n, map[string]any{"iss": "https://evil.test"})} },
		"wrong nonce":    func(n string) codeGrant { return codeGrant{claims: f.claims("x", "not-"+n, nil)} },
		"expired":        func(n string) codeGrant { return codeGrant{claims: f.claims("x", n, map[string]any{"exp": time.Now().Add(-time.Hour).Unix()})} },
		"alg none":       func(n string) codeGrant { return codeGrant{raw: none(f.claims("x", n, nil))} },
		"HS256 with the public key": func(n string) codeGrant {
			return codeGrant{raw: hsWithPublicKey(f.claims("x", n, nil))}
		},
	} {
		state, nonce, verifier, challenge := startSSO(t, h, "/api/v1/auth/oidc/start", "", nil)
		g := tc(nonce)
		g.challenge = challenge
		f.grant("c", g)
		if c, out := call(t, h, "POST", "/api/v1/auth/oidc/finish", "", map[string]any{"state": state, "code": "c", "code_verifier": verifier}); c != 401 {
			t.Errorf("%s: %d %v", name, c, out)
		} else {
			t.Logf("%s: %v", name, out["error"])
		}
	}
	// a verifier that isn't the challenge's
	state, nonce, _, challenge := startSSO(t, h, "/api/v1/auth/oidc/start", "", nil)
	f.grant("c", codeGrant{claims: f.claims("x", nonce, nil), challenge: challenge})
	if c, _ := call(t, h, "POST", "/api/v1/auth/oidc/finish", "", map[string]any{"state": state, "code": "c", "code_verifier": "something-else-entirely-xxxxxxxxxxxxxxxxxxxx"}); c != 401 {
		t.Errorf("a wrong verifier: %d", c)
	}
	// a redirect the apps don't use
	if c, _ := call(t, h, "POST", "/api/v1/auth/oidc/start", "", map[string]any{"redirect": "https://evil.test/cb", "code_challenge": strings.Repeat("a", 43)}); c != 400 {
		t.Errorf("an arbitrary redirect: %d", c)
	}
	// an unverified email doesn't take over the account it names
	_ = st.SetSSO(store.SSOConfig{Enabled: true, Issuer: f.srv.URL, ClientID: "switchboard", TestedAt: 1, LinkByEmail: true}, nil)
	victim := &store.User{Name: "ceo@acme.test", Admin: true}
	_ = st.CreateUser(victim, testHash())
	state, nonce, verifier, challenge := startSSO(t, h, "/api/v1/auth/oidc/start", "", nil)
	f.grant("c", codeGrant{claims: f.claims("attacker", nonce, map[string]any{"email": "ceo@acme.test", "email_verified": false}), challenge: challenge})
	c, out := call(t, h, "POST", "/api/v1/auth/oidc/finish", "", map[string]any{"state": state, "code": "c", "code_verifier": verifier})
	if c != 200 || out["user"].(map[string]any)["id"] == victim.ID {
		t.Fatalf("an unverified email linked to an existing account: %d %v", c, out)
	}
	// a verified one does, when the admin allows it
	state, nonce, verifier, challenge = startSSO(t, h, "/api/v1/auth/oidc/start", "", nil)
	f.grant("c", codeGrant{claims: f.claims("ceo-sub", nonce, map[string]any{"email": "ceo@acme.test", "email_verified": true}), challenge: challenge})
	c, out = call(t, h, "POST", "/api/v1/auth/oidc/finish", "", map[string]any{"state": state, "code": "c", "code_verifier": verifier})
	if c != 200 || out["user"].(map[string]any)["id"] != victim.ID {
		t.Fatalf("a verified email didn't link: %d %v", c, out)
	}
}

// Group sync leaves memberships added by hand alone, and takes away the ones it gave.
func TestIdPRolesSync(t *testing.T) {
	_, _, e := plainAPI(t)
	st := e.Store()
	u := &store.User{Name: "dev"}
	_ = st.CreateUser(u, testHash())
	a, b, c := &store.Project{Name: "a"}, &store.Project{Name: "b"}, &store.Project{Name: "c"}
	for _, p := range []*store.Project{a, b, c} {
		_ = st.CreateProject(p)
	}
	_ = st.SetMember(a.ID, u.ID, store.RoleViewer, "manual", "")
	if err := st.SyncIdPRoles(u.ID, map[string]string{a.ID: store.RoleMaintainer, b.ID: store.RoleMember}); err != nil {
		t.Fatal(err)
	}
	if st.Role(a.ID, u.ID) != store.RoleViewer || st.Role(b.ID, u.ID) != store.RoleMember {
		t.Fatalf("after sync: a=%s b=%s", st.Role(a.ID, u.ID), st.Role(b.ID, u.ID))
	}
	if err := st.SyncIdPRoles(u.ID, map[string]string{c.ID: store.RoleViewer}); err != nil {
		t.Fatal(err)
	}
	if st.Role(a.ID, u.ID) != store.RoleViewer || st.Role(b.ID, u.ID) != "" || st.Role(c.ID, u.ID) != store.RoleViewer {
		t.Fatalf("after the groups changed: a=%s b=%s c=%s", st.Role(a.ID, u.ID), st.Role(b.ID, u.ID), st.Role(c.ID, u.ID))
	}
}
