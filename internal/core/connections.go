package core

import (
	"bytes"
	"context"
	"crypto"
	"crypto/rand"
	"crypto/rsa"
	"crypto/sha256"
	"crypto/x509"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"encoding/pem"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"os"
	"sort"
	"strings"
	"sync"
	"time"

	"switchboard/internal/store"
)

// Git host connections. GitHub uses a private GitHub App created from the user's account
// via the manifest flow (one click), installed on the repositories the user picks; clones
// use short-lived installation tokens. GitLab uses a personal access token (gitlab.com or
// self-hosted). Credentials stay on the control plane and reach git only through
// GIT_CONFIG_* environment variables of a single command, never containers or argv.

type githubSecret struct {
	AppID int64  `json:"app_id"`
	Slug  string `json:"slug"`
	PEM   string `json:"pem"`
}

type gitlabSecret struct {
	Token string `json:"token"`
}

// RepoInfo is a repository offered by a connection's picker.
type RepoInfo struct {
	Name        string `json:"name"`      // suggested local name
	FullName    string `json:"full_name"` // owner/repo or group/project
	URL         string `json:"url"`       // HTTPS clone URL
	Private     bool   `json:"private"`
	Description string `json:"description,omitempty"`
}

var githubAPI = "https://api.github.com"

type connState struct {
	mu      sync.Mutex
	pending map[string]time.Time // GitHub setup states (single use)
	tokens  map[string]cachedToken
	repos   map[string]cachedRepos // connection id -> full repository list (picker)
	insts   map[string]cachedInsts // connection id -> GitHub installations
}

type cachedRepos struct {
	list    []RepoInfo
	fetched time.Time
}

type cachedInsts struct {
	ids     []int64
	fetched time.Time
}

type cachedToken struct {
	token   string
	expires time.Time
}

var conns = &connState{pending: map[string]time.Time{}, tokens: map[string]cachedToken{}, repos: map[string]cachedRepos{}, insts: map[string]cachedInsts{}}

// ForgetConnection drops cached tokens and lists (after a disconnect or a change on GitHub).
func (e *Engine) ForgetConnection(id string) {
	conns.mu.Lock()
	defer conns.mu.Unlock()
	delete(conns.repos, id)
	delete(conns.insts, id)
	if id == "" { // GitHub told us installations changed: forget all GitHub state
		conns.repos = map[string]cachedRepos{}
		conns.insts = map[string]cachedInsts{}
		conns.tokens = map[string]cachedToken{}
		return
	}
	for k := range conns.tokens {
		if strings.HasPrefix(k, id+":") {
			delete(conns.tokens, k)
		}
	}
}

// gitHostClient refuses cross-host redirects, so tokens in custom headers (GitLab's
// PRIVATE-TOKEN) are never forwarded to another host.
var gitHostClient = &http.Client{
	Timeout: 60 * time.Second,
	CheckRedirect: func(req *http.Request, via []*http.Request) error {
		if len(via) > 0 && req.URL.Host != via[0].URL.Host {
			return errors.New("refusing a redirect to another host")
		}
		return nil
	},
}

func randomState() string {
	b := make([]byte, 24)
	_, _ = rand.Read(b)
	return hex.EncodeToString(b)
}

// NewGitHubSetup returns a one-time state for the browser-based GitHub App setup.
func (e *Engine) NewGitHubSetup() string {
	conns.mu.Lock()
	defer conns.mu.Unlock()
	for s, t := range conns.pending {
		if time.Since(t) > 20*time.Minute {
			delete(conns.pending, s)
		}
	}
	s := randomState()
	conns.pending[s] = time.Now()
	return s
}

// TakeGitHubState validates and consumes a setup state.
func (e *Engine) TakeGitHubState(s string) bool {
	conns.mu.Lock()
	defer conns.mu.Unlock()
	t, ok := conns.pending[s]
	delete(conns.pending, s)
	return ok && time.Since(t) < 20*time.Minute
}

// GitHubManifest is posted by the user's browser to github.com to create the app.
func GitHubManifest(base string) map[string]any {
	host, _ := os.Hostname()
	if len(host) > 12 { // GitHub App names are limited to 34 characters
		host = host[:12]
	}
	return map[string]any{
		"name":         fmt.Sprintf("Switchboard %s %s", host, randomState()[:4]),
		"url":          "https://github.com",
		"redirect_url": base + "/connect/github/callback",
		"setup_url":    base + "/connect/github/installed",
		"public":       false,
		"hook_attributes": map[string]any{
			"url": base + "/connect/github/hook", "active": false,
		},
		// Read-only until Switchboard pushes branches or opens pull requests itself.
		"default_permissions": map[string]string{"contents": "read", "metadata": "read"},
		"setup_on_update":     true,
	}
}

func httpJSON(ctx context.Context, method, u string, headers map[string]string, body any, out any) error {
	var rd io.Reader
	if body != nil {
		b, _ := json.Marshal(body)
		rd = bytes.NewReader(b)
	}
	req, err := http.NewRequestWithContext(ctx, method, u, rd)
	if err != nil {
		return err
	}
	req.Header.Set("Accept", "application/json")
	if body != nil {
		req.Header.Set("Content-Type", "application/json")
	}
	for k, v := range headers {
		req.Header.Set(k, v)
	}
	resp, err := gitHostClient.Do(req)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	b, _ := io.ReadAll(io.LimitReader(resp.Body, 8<<20))
	if resp.StatusCode >= 300 {
		// Only the API's own error message, never raw bodies (no reading arbitrary pages).
		var e struct {
			Message string `json:"message"`
			Error   string `json:"error"`
		}
		_ = json.Unmarshal(b, &e)
		host := u
		if pu, err := url.Parse(u); err == nil {
			host = pu.Host
		}
		return fmt.Errorf("%s answered HTTP %d %s", host, resp.StatusCode, strings.TrimSpace(e.Message+" "+e.Error))
	}
	if out != nil {
		return json.Unmarshal(b, out)
	}
	return nil
}

// CompleteGitHubApp exchanges the manifest code for the new app's credentials.
func (e *Engine) CompleteGitHubApp(ctx context.Context, code string) (*store.Connection, string, error) {
	var r struct {
		ID    int64  `json:"id"`
		Slug  string `json:"slug"`
		Name  string `json:"name"`
		PEM   string `json:"pem"`
		Owner struct {
			Login string `json:"login"`
		} `json:"owner"`
	}
	if err := httpJSON(ctx, "POST", githubAPI+"/app-manifests/"+url.PathEscape(code)+"/conversions", nil, nil, &r); err != nil {
		return nil, "", err
	}
	sec, _ := json.Marshal(githubSecret{AppID: r.ID, Slug: r.Slug, PEM: r.PEM})
	c := &store.Connection{Kind: "github", Name: "GitHub", BaseURL: "https://github.com", Account: r.Owner.Login, Secret: sec}
	if err := e.st.PutConnection(c); err != nil {
		return nil, "", err
	}
	return c, r.Slug, nil
}

func githubAppJWT(sec githubSecret) (string, error) {
	block, _ := pem.Decode([]byte(sec.PEM))
	if block == nil {
		return "", errors.New("GitHub App key is not PEM")
	}
	key, err := x509.ParsePKCS1PrivateKey(block.Bytes)
	if err != nil {
		k8, err2 := x509.ParsePKCS8PrivateKey(block.Bytes)
		if err2 != nil {
			return "", err
		}
		var ok bool
		if key, ok = k8.(*rsa.PrivateKey); !ok {
			return "", errors.New("GitHub App key is not RSA")
		}
	}
	enc := base64.RawURLEncoding
	now := time.Now().Unix()
	header := enc.EncodeToString([]byte(`{"alg":"RS256","typ":"JWT"}`))
	claims, _ := json.Marshal(map[string]int64{"iat": now - 60, "exp": now + 540, "iss": sec.AppID})
	signing := header + "." + enc.EncodeToString(claims)
	sum := sha256.Sum256([]byte(signing))
	sig, err := rsa.SignPKCS1v15(rand.Reader, key, crypto.SHA256, sum[:])
	if err != nil {
		return "", err
	}
	return signing + "." + enc.EncodeToString(sig), nil
}

func ghHeaders(token, kind string) map[string]string {
	return map[string]string{"Authorization": kind + " " + token, "X-GitHub-Api-Version": "2022-11-28", "Accept": "application/vnd.github+json"}
}

// installations lists the app's current installations (cached briefly). Nothing is stored:
// uninstalling or suspending on GitHub simply removes it from this list.
func (e *Engine) installations(ctx context.Context, connID string, sec githubSecret) ([]int64, error) {
	conns.mu.Lock()
	if c, ok := conns.insts[connID]; ok && time.Since(c.fetched) < 30*time.Second {
		conns.mu.Unlock()
		return c.ids, nil
	}
	conns.mu.Unlock()
	jwt, err := githubAppJWT(sec)
	if err != nil {
		return nil, err
	}
	var list []struct {
		ID          int64  `json:"id"`
		SuspendedAt string `json:"suspended_at"`
	}
	if err := httpJSON(ctx, "GET", githubAPI+"/app/installations?per_page=100", ghHeaders(jwt, "Bearer"), nil, &list); err != nil {
		return nil, err
	}
	var ids []int64
	for _, i := range list {
		if i.SuspendedAt == "" {
			ids = append(ids, i.ID)
		}
	}
	conns.mu.Lock()
	conns.insts[connID] = cachedInsts{ids, time.Now()}
	conns.mu.Unlock()
	return ids, nil
}

func (e *Engine) installationToken(ctx context.Context, sec githubSecret, id int64) (string, error) {
	key := fmt.Sprintf("%d:%d", sec.AppID, id)
	conns.mu.Lock()
	if t, ok := conns.tokens[key]; ok && time.Until(t.expires) > 5*time.Minute {
		conns.mu.Unlock()
		return t.token, nil
	}
	conns.mu.Unlock()
	jwt, err := githubAppJWT(sec)
	if err != nil {
		return "", err
	}
	var r struct {
		Token     string    `json:"token"`
		ExpiresAt time.Time `json:"expires_at"`
	}
	if err := httpJSON(ctx, "POST", fmt.Sprintf("%s/app/installations/%d/access_tokens", githubAPI, id), ghHeaders(jwt, "Bearer"), nil, &r); err != nil {
		return "", err
	}
	conns.mu.Lock()
	conns.tokens[key] = cachedToken{r.Token, r.ExpiresAt}
	conns.mu.Unlock()
	return r.Token, nil
}

// ConnectGitLab validates a token and stores the connection.
func (e *Engine) ConnectGitLab(ctx context.Context, baseURL, token string) (*store.Connection, error) {
	baseURL = strings.TrimRight(strings.TrimSpace(baseURL), "/")
	if baseURL == "" {
		baseURL = "https://gitlab.com"
	}
	if pu, err := url.Parse(baseURL); err != nil || pu.Scheme != "https" || pu.Host == "" {
		return nil, errors.New("the GitLab address must start with https://")
	}
	var u struct {
		Username string `json:"username"`
	}
	if err := httpJSON(ctx, "GET", baseURL+"/api/v4/user", map[string]string{"PRIVATE-TOKEN": token}, nil, &u); err != nil {
		return nil, fmt.Errorf("GitLab rejected the token: %w", err)
	}
	sec, _ := json.Marshal(gitlabSecret{Token: token})
	c := &store.Connection{Kind: "gitlab", Name: "GitLab", BaseURL: baseURL, Account: u.Username, Secret: sec}
	return c, e.st.PutConnection(c)
}

// Repos lists the repositories a connection can reach, filtered by q. The full list is
// fetched once and cached for a minute, so typing in the picker doesn't refetch it.
func (e *Engine) Repos(ctx context.Context, connID, q string) ([]RepoInfo, error) {
	c, err := e.st.Connection(connID)
	if err != nil {
		return nil, err
	}
	conns.mu.Lock()
	cached, ok := conns.repos[connID]
	conns.mu.Unlock()
	all := cached.list
	if !ok || time.Since(cached.fetched) > time.Minute {
		if all, err = e.fetchRepos(ctx, c); err != nil {
			return nil, err
		}
		conns.mu.Lock()
		conns.repos[connID] = cachedRepos{all, time.Now()}
		conns.mu.Unlock()
	}
	q = strings.ToLower(strings.TrimSpace(q))
	out := make([]RepoInfo, 0, len(all))
	for _, r := range all {
		if q == "" || strings.Contains(strings.ToLower(r.FullName+" "+r.Description), q) {
			out = append(out, r)
		}
	}
	return out, nil
}

func (e *Engine) fetchRepos(ctx context.Context, c *store.Connection) ([]RepoInfo, error) {
	var out []RepoInfo
	switch c.Kind {
	case "github":
		var sec githubSecret
		if err := json.Unmarshal(c.Secret, &sec); err != nil {
			return nil, err
		}
		ids, err := e.installations(ctx, c.ID, sec)
		if err != nil {
			return nil, err
		}
		if len(ids) == 0 {
			return nil, errors.New("the GitHub App is not installed on any repositories yet")
		}
		for _, inst := range ids {
			tok, err := e.installationToken(ctx, sec, inst)
			if err != nil {
				return nil, err
			}
			for page := 1; page <= 30; page++ {
				var r struct {
					Repositories []struct {
						Name        string `json:"name"`
						FullName    string `json:"full_name"`
						CloneURL    string `json:"clone_url"`
						Private     bool   `json:"private"`
						Description string `json:"description"`
					} `json:"repositories"`
				}
				if err := httpJSON(ctx, "GET", fmt.Sprintf("%s/installation/repositories?per_page=100&page=%d", githubAPI, page), ghHeaders(tok, "token"), nil, &r); err != nil {
					return nil, err
				}
				for _, x := range r.Repositories {
					out = append(out, RepoInfo{Name: x.Name, FullName: x.FullName, URL: x.CloneURL, Private: x.Private, Description: x.Description})
				}
				if len(r.Repositories) < 100 {
					break
				}
			}
		}
	case "gitlab":
		var sec gitlabSecret
		if err := json.Unmarshal(c.Secret, &sec); err != nil {
			return nil, err
		}
		for page := 1; page <= 10; page++ {
			v := url.Values{"membership": {"true"}, "simple": {"true"}, "per_page": {"100"}, "order_by": {"last_activity_at"}, "page": {fmt.Sprint(page)}}
			var r []struct {
				Path        string `json:"path"`
				FullPath    string `json:"path_with_namespace"`
				HTTPURL     string `json:"http_url_to_repo"`
				Visibility  string `json:"visibility"`
				Description string `json:"description"`
			}
			if err := httpJSON(ctx, "GET", c.BaseURL+"/api/v4/projects?"+v.Encode(), map[string]string{"PRIVATE-TOKEN": sec.Token}, nil, &r); err != nil {
				return nil, err
			}
			for _, x := range r {
				out = append(out, RepoInfo{Name: x.Path, FullName: x.FullPath, URL: x.HTTPURL, Private: x.Visibility != "public", Description: x.Description})
			}
			if len(r) < 100 {
				break
			}
		}
	}
	sort.SliceStable(out, func(i, j int) bool { return out[i].FullName < out[j].FullName })
	return out, nil
}

// gitCredentials returns environment for one git command that authenticates to the repo's
// host through its connection (an extra HTTP header scoped to that host).
func (e *Engine) gitCredentials(ctx context.Context, r store.Repo) ([]string, error) {
	if r.Conn == "" {
		return nil, nil
	}
	u, err := url.Parse(r.URL)
	if err != nil || u.Scheme != "https" {
		return nil, fmt.Errorf("repositories from a connection must use an https:// URL")
	}
	c, err := e.st.Connection(r.Conn)
	if err != nil { // disconnected and reconnected: use any connection for the same host
		if c = e.connectionForHost(u.Host); c == nil {
			return nil, fmt.Errorf("no Git connection for %s; connect it in Settings → Git", u.Host)
		}
	}
	if !connectionServes(c, u.Host) {
		return nil, fmt.Errorf("%s is not served by the %s connection", u.Host, c.Kind)
	}
	var user, token string
	switch c.Kind {
	case "github":
		var sec githubSecret
		if err := json.Unmarshal(c.Secret, &sec); err != nil {
			return nil, err
		}
		owner, repo, ok := githubOwnerRepo(r.URL)
		if !ok {
			return nil, fmt.Errorf("not a GitHub URL: %s", r.URL)
		}
		jwt, err := githubAppJWT(sec)
		if err != nil {
			return nil, err
		}
		var inst struct {
			ID int64 `json:"id"`
		}
		if err := httpJSON(ctx, "GET", fmt.Sprintf("%s/repos/%s/%s/installation", githubAPI, owner, repo), ghHeaders(jwt, "Bearer"), nil, &inst); err != nil {
			return nil, fmt.Errorf("the Switchboard GitHub App is not installed on %s/%s", owner, repo)
		}
		if token, err = e.installationToken(ctx, sec, inst.ID); err != nil {
			return nil, err
		}
		user = "x-access-token"
	case "gitlab":
		var sec gitlabSecret
		if err := json.Unmarshal(c.Secret, &sec); err != nil {
			return nil, err
		}
		user, token = "oauth2", sec.Token
	default:
		return nil, fmt.Errorf("unknown connection kind %q", c.Kind)
	}
	basic := base64.StdEncoding.EncodeToString([]byte(user + ":" + token))
	return []string{
		"GIT_CONFIG_COUNT=1",
		"GIT_CONFIG_KEY_0=http.https://" + u.Host + "/.extraheader",
		"GIT_CONFIG_VALUE_0=Authorization: Basic " + basic,
	}, nil
}

// connectionServes reports whether credentials of c may be sent to host. Tokens only ever
// go to the host they belong to.
func connectionServes(c *store.Connection, host string) bool {
	switch c.Kind {
	case "github":
		return host == "github.com"
	case "gitlab":
		bu, err := url.Parse(c.BaseURL)
		return err == nil && bu.Host == host
	}
	return false
}

func (e *Engine) connectionForHost(host string) *store.Connection {
	list, _ := e.st.Connections()
	for i := range list {
		if connectionServes(&list[i], host) {
			return &list[i]
		}
	}
	return nil
}

// ValidateRepoConns checks, when a project is saved, that each repository's connection
// exists and serves the repository's host.
func (e *Engine) ValidateRepoConns(repos []store.Repo) error {
	for _, r := range repos {
		if r.Conn == "" {
			continue
		}
		c, err := e.st.Connection(r.Conn)
		if err != nil {
			return fmt.Errorf("repository %s: its Git connection no longer exists", r.Name)
		}
		u, err := url.Parse(r.URL)
		if err != nil || u.Scheme != "https" || !connectionServes(c, u.Host) {
			return fmt.Errorf("repository %s: %s is not served by the %s connection", r.Name, r.URL, c.Kind)
		}
	}
	return nil
}

func githubOwnerRepo(raw string) (string, string, bool) {
	u, err := url.Parse(raw)
	if err != nil || u.Host != "github.com" {
		return "", "", false
	}
	parts := strings.Split(strings.Trim(strings.TrimSuffix(u.Path, ".git"), "/"), "/")
	if len(parts) != 2 {
		return "", "", false
	}
	return parts[0], parts[1], true
}

// ConnectionView is what clients see (no secrets).
type ConnectionView struct {
	store.Connection
	Ready    bool   `json:"ready"`
	Detail   string `json:"detail"`   // GitHub: choose repositories
	Settings string `json:"settings"` // GitHub: the app's page (to delete it)
}

func (e *Engine) ConnectionViews(ctx context.Context) ([]ConnectionView, error) {
	list, err := e.st.Connections()
	if err != nil {
		return nil, err
	}
	out := []ConnectionView{}
	for _, c := range list {
		v := ConnectionView{Connection: c, Ready: true}
		if c.Kind == "github" {
			var sec githubSecret
			_ = json.Unmarshal(c.Secret, &sec)
			ids, err := e.installations(ctx, c.ID, sec)
			v.Ready = err == nil && len(ids) > 0
			v.Detail = "https://github.com/apps/" + sec.Slug + "/installations/new"
			v.Settings = "https://github.com/settings/apps/" + sec.Slug + "/advanced"
		}
		out = append(out, v)
	}
	return out, nil
}
