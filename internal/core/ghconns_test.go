package core

import (
	"context"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"switchboard/internal/store"
)

// fakeGitHubPAT answers /user and /user/repos for the tokens it knows.
func fakeGitHubPAT(t *testing.T, expiry map[string]string) *httptest.Server {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		tok := strings.TrimPrefix(r.Header.Get("Authorization"), "Bearer ")
		exp, known := expiry[tok]
		if !known {
			w.WriteHeader(401)
			_, _ = w.Write([]byte(`{"message":"Bad credentials"}`))
			return
		}
		if exp != "" {
			w.Header().Set("github-authentication-token-expiration", exp)
		}
		switch r.URL.Path {
		case "/user":
			_, _ = w.Write([]byte(`{"login":"user-` + tok + `"}`))
		case "/user/repos":
			_, _ = w.Write([]byte(`[{"name":"app","full_name":"me/app","clone_url":"https://github.com/me/app.git","private":true}]`))
		default:
			w.WriteHeader(404)
		}
	}))
	old := githubAPI
	githubAPI = srv.URL
	t.Cleanup(func() { githubAPI = old; srv.Close() })
	return srv
}

func TestGitHubPATConnections(t *testing.T) {
	e := newTestEngine(t)
	ctx := context.Background()
	soon := time.Now().Add(3 * 24 * time.Hour).UTC().Format("2006-01-02 15:04:05 MST")
	fakeGitHubPAT(t, map[string]string{"work": "", "personal": soon})

	// A legacy App connection stored without a name keeps working and shows a default name.
	legacy := &store.Connection{Kind: "github", BaseURL: "https://github.com", Account: "old", Secret: json.RawMessage(`{"app_id":1,"slug":"s","pem":"x"}`)}
	if err := e.st.PutConnection(legacy); err != nil {
		t.Fatal(err)
	}

	work, err := e.ConnectGitHubToken(ctx, " Work ", "work")
	if err != nil || work.Name != "Work" || work.Account != "user-work" {
		t.Fatalf("connect work: %v %+v", err, work)
	}
	pers, err := e.ConnectGitHubToken(ctx, "Personal", "personal")
	if err != nil {
		t.Fatal(err)
	}
	if _, err := e.ConnectGitHubToken(ctx, "work", "personal"); err == nil || !strings.Contains(err.Error(), "already exists") {
		t.Fatalf("duplicate name (case-insensitive) must be refused: %v", err)
	}
	if _, err := e.ConnectGitHubToken(ctx, "github", "work"); err == nil {
		t.Fatal("the legacy row's default name must count as taken")
	}
	if _, err := e.ConnectGitHubToken(ctx, "  ", "work"); err == nil {
		t.Fatal("a name is required")
	}
	if _, err := e.ConnectGitHubToken(ctx, "Bad", "nope"); err == nil || !strings.Contains(err.Error(), "rejected") {
		t.Fatalf("bad token: %v", err)
	}

	// Each repo gets its own connection's token.
	for _, c := range []struct{ conn, want string }{{work.ID, "work"}, {pers.ID, "personal"}} {
		_, tok, err := e.hostToken(ctx, store.Repo{URL: "https://github.com/me/app", Conn: c.conn})
		if err != nil || tok != c.want {
			t.Fatalf("hostToken %s: %q %v", c.conn, tok, err)
		}
	}
	repos, err := e.Repos(ctx, pers.ID, "")
	if err != nil || len(repos) != 1 || repos[0].FullName != "me/app" {
		t.Fatalf("repos: %v %+v", err, repos)
	}

	// Rename: own name in another case is fine, another's name is not.
	if _, err := e.RenameConnection(work.ID, "WORK"); err != nil {
		t.Fatal(err)
	}
	if _, err := e.RenameConnection(work.ID, "personal"); err == nil {
		t.Fatal("rename onto another's name must be refused")
	}
	if _, err := e.RenameConnection("cn_missing", "x"); err == nil {
		t.Fatal("renaming a missing connection")
	}

	views, err := e.ConnectionViews(ctx)
	if err != nil || len(views) != 3 {
		t.Fatalf("views: %v %d", err, len(views))
	}
	byID := map[string]ConnectionView{}
	for _, v := range views {
		byID[v.ID] = v
	}
	if v := byID[legacy.ID]; v.Name != "GitHub" || v.Auth != "app" {
		t.Fatalf("legacy view: %+v", v)
	}
	if v := byID[work.ID]; v.Name != "WORK" || v.Auth != "pat" || !v.Ready || v.Expires != 0 || v.Expiry != "" {
		t.Fatalf("work view: %+v", v)
	}
	if v := byID[pers.ID]; v.Expires == 0 || v.Expiry != "soon" || !v.Ready {
		t.Fatalf("personal view: %+v", v)
	}
	b, _ := json.Marshal(views)
	if strings.Contains(string(b), `"token"`) || strings.Contains(string(b), `"pem"`) {
		t.Fatalf("a token leaked into the view: %s", b)
	}

	// An expired token: not ready, and hostToken explains.
	sec, _ := json.Marshal(githubSecret{Auth: "pat", Token: "personal", Expires: time.Now().Add(-time.Hour).Unix()})
	pers.Secret = sec
	if err := e.st.PutConnection(pers); err != nil {
		t.Fatal(err)
	}
	if _, _, err := e.hostToken(ctx, store.Repo{URL: "https://github.com/me/app", Conn: pers.ID}); err == nil || !strings.Contains(err.Error(), "expired") {
		t.Fatalf("expired: %v", err)
	}
	views, _ = e.ConnectionViews(ctx)
	for _, v := range views {
		if v.ID == pers.ID && (v.Ready || v.Expiry != "expired") {
			t.Fatalf("expired view: %+v", v)
		}
	}
}

func TestGitHubSetupNames(t *testing.T) {
	e := newTestEngine(t)
	n, err := e.GitHubSetupName("")
	if err != nil || n != "GitHub" {
		t.Fatalf("default: %q %v", n, err)
	}
	_ = e.st.PutConnection(&store.Connection{Kind: "github", Name: "GitHub", BaseURL: "https://github.com", Secret: json.RawMessage(`{}`)})
	if n, _ = e.GitHubSetupName(""); n != "GitHub 2" {
		t.Fatalf("second default: %q", n)
	}
	if _, err := e.GitHubSetupName("github"); err == nil {
		t.Fatal("taken name")
	}
	s := e.NewGitHubSetup("Work")
	if name, ok := e.TakeGitHubState(s); !ok || name != "Work" {
		t.Fatalf("state: %q %v", name, ok)
	}
	if _, ok := e.TakeGitHubState(s); ok {
		t.Fatal("state is single use")
	}
	perms := GitHubManifest("https://x")["default_permissions"].(map[string]string)
	if perms["issues"] != "write" {
		t.Fatalf("manifest lacks issues: %v", perms)
	}
}

func TestGitHubTokenExpiryHeader(t *testing.T) {
	if githubTokenExpiry("") != 0 {
		t.Fatal("absent")
	}
	want := time.Date(2026, 12, 31, 0, 0, 0, 0, time.UTC).Unix()
	for _, h := range []string{"2026-12-31 00:00:00 UTC", "2026-12-31 00:00:00 +0000"} {
		if got := githubTokenExpiry(h); got != want {
			t.Fatalf("%q: %d", h, got)
		}
	}
}
