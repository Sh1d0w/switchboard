package core

import (
	"context"
	"crypto/rand"
	"crypto/rsa"
	"crypto/x509"
	"encoding/json"
	"encoding/pem"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"switchboard/internal/store"
)

// A repository's GitHub App installation is asked once an hour, not before every fetch;
// repositories fetched together share one new token; an installation that can't make a token
// any more (the app moved to another installation) is asked again.
func TestGitHubInstallationIsRemembered(t *testing.T) {
	e := newTestEngine(t)
	ctx := context.Background()
	key, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		t.Fatal(err)
	}
	pemKey := string(pem.EncodeToMemory(&pem.Block{Type: "RSA PRIVATE KEY", Bytes: x509.MarshalPKCS1PrivateKey(key)}))
	var lookups, mints atomic.Int32
	var mu sync.Mutex
	inst, gone := int64(7), int64(0) // the installation serving the repositories; one that no longer exists
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		mu.Lock()
		defer mu.Unlock()
		switch {
		case r.Method == "GET" && strings.HasSuffix(r.URL.Path, "/installation"):
			lookups.Add(1)
			fmt.Fprintf(w, `{"id":%d}`, inst)
		case r.Method == "POST" && strings.HasSuffix(r.URL.Path, "/access_tokens"):
			mints.Add(1)
			time.Sleep(50 * time.Millisecond) // (a token request takes a moment: others wait for it)
			var id int64
			fmt.Sscanf(r.URL.Path, "/app/installations/%d/access_tokens", &id)
			if id == gone {
				http.Error(w, `{"message":"Not Found"}`, 404)
				return
			}
			fmt.Fprintf(w, `{"token":"tok-%d","expires_at":%q}`, id, time.Now().Add(time.Hour).UTC().Format(time.RFC3339))
		default:
			http.NotFound(w, r)
		}
	}))
	t.Cleanup(srv.Close)
	t.Cleanup(SetGitHubAPIForTest(srv.URL))
	t.Cleanup(func() { e.ForgetConnection("") })
	e.ForgetConnection("")
	sec, _ := json.Marshal(githubSecret{AppID: 99, PEM: pemKey})
	c := &store.Connection{Kind: "github", Name: "App", BaseURL: "https://github.com", Secret: sec}
	if err := e.st.PutConnection(c); err != nil {
		t.Fatal(err)
	}
	repo := func(n string) store.Repo { return store.Repo{Name: n, URL: "https://github.com/me/" + n, Conn: c.ID} }
	token := func(n string) string {
		t.Helper()
		_, tok, err := e.hostToken(ctx, repo(n))
		if err != nil {
			t.Fatal(err)
		}
		return tok
	}

	// three repositories at once: each asked once, one token for all of them
	var wg sync.WaitGroup
	for _, n := range []string{"app", "api", "web"} {
		wg.Add(1)
		go func() { defer wg.Done(); token(n) }()
	}
	wg.Wait()
	if lookups.Load() != 3 || mints.Load() != 1 {
		t.Fatalf("lookups %d (want 3), token requests %d (want 1)", lookups.Load(), mints.Load())
	}
	// the next fetches: nothing asked
	for range 5 {
		if tok := token("app"); tok != "tok-7" {
			t.Fatalf("token %q", tok)
		}
	}
	if lookups.Load() != 3 || mints.Load() != 1 {
		t.Fatalf("again: lookups %d, token requests %d (want 3, 1)", lookups.Load(), mints.Load())
	}

	// the app moved to installation 8 and its token ran out: installation 7 refuses, 8 is asked for
	mu.Lock()
	inst, gone = 8, 7
	mu.Unlock()
	conns.mu.Lock()
	conns.tokens = map[string]cachedToken{}
	conns.mu.Unlock()
	if tok := token("app"); tok != "tok-8" {
		t.Fatalf("after the move: %q", tok)
	}
	if lookups.Load() != 4 {
		t.Fatalf("lookups after the move: %d, want 4", lookups.Load())
	}

	// GitHub says installations changed: everything is asked again
	e.ForgetConnection("")
	token("app")
	if lookups.Load() != 5 {
		t.Fatalf("lookups after a change on GitHub: %d, want 5", lookups.Load())
	}
}
