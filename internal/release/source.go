package release

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"os/exec"
	"strings"
	"sync"
	"time"
)

// Where releases come from: GitHub releases of Sh1d0w/switchboard-core (DESIGN section 8).
// While the repository is private an anonymous download answers 404, so each file is tried:
//
//  1. at its public URL, without a token: https://github.com/<repo>/releases/download/v<V>/<file>
//     (works the day the repository is public; then step 2 never runs);
//  2. on a 404, through the API with a token: GET /repos/<repo>/releases/tags/v<V>, the asset's
//     url, GET it with Accept: application/octet-stream; GitHub answers with a redirect to a
//     signed storage URL, which is fetched in a new request WITHOUT the token. The token is the
//     first of SB_GITHUB_TOKEN, GH_TOKEN and `gh auth token`; it is sent to the API host only,
//     never to a server, a target or a log.
//
// (3, a file the user picks, is `--from DIR`: Fetcher.Dir.) Whatever the path, the file must
// match the signed manifest: the source is not trusted.

// Repo is the GitHub repository releases come from.
const Repo = "Sh1d0w/switchboard-core"

// TestURLEnv names a test-only setting: a local server that mimics GitHub, used instead of
// github.com and api.github.com (web paths as GitHub's, the API under /api). With it, only
// SB_GITHUB_TOKEN is read for the token (never GH_TOKEN or `gh`, which are the user's real
// ones). Signatures are checked exactly as always. docs/RELEASING.md, "A dry run".
const TestURLEnv = "SB_RELEASE_TEST_URL"

// Source downloads a release's files.
type Source struct {
	Repo string // owner/name
	Web  string // https://github.com
	API  string // https://api.github.com
	// Token returns the token for step 2 ("" none); called once, only after a 404.
	Token func() string
	HTTP  *http.Client
	test  bool // SB_RELEASE_TEST_URL: only SB_GITHUB_TOKEN is read

	mu       sync.Mutex
	token    *string
	releases map[string]*ghRelease // by tag ("" = latest)
}

// NewSource is the real source, or the test server named by SB_RELEASE_TEST_URL (getenv).
func NewSource(getenv func(string) string) (*Source, error) {
	s := &Source{Repo: Repo, Web: "https://github.com", API: "https://api.github.com",
		HTTP: &http.Client{Transport: &http.Transport{
			Proxy: http.ProxyFromEnvironment, TLSHandshakeTimeout: 15 * time.Second, ResponseHeaderTimeout: 60 * time.Second,
		}}}
	if t := getenv(TestURLEnv); t != "" {
		u, err := url.Parse(t)
		if err != nil || (u.Scheme != "http" && u.Scheme != "https") || u.Host == "" {
			return nil, fmt.Errorf("%s=%q isn't an http(s) URL", TestURLEnv, t)
		}
		base := strings.TrimRight(t, "/")
		s.Web, s.API = base, base+"/api"
		s.Token = func() string { return getenv("SB_GITHUB_TOKEN") }
		s.test = true
		return s, nil
	}
	s.Token = func() string { return userToken(getenv) }
	return s, nil
}

// userToken is the first of SB_GITHUB_TOKEN, GH_TOKEN and `gh auth token`.
func userToken(getenv func(string) string) string {
	for _, k := range []string{"SB_GITHUB_TOKEN", "GH_TOKEN"} {
		if v := strings.TrimSpace(getenv(k)); v != "" {
			return v
		}
	}
	if _, err := exec.LookPath("gh"); err != nil {
		return ""
	}
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	out, err := exec.CommandContext(ctx, "gh", "auth", "token", "--hostname", "github.com").Output()
	if err != nil {
		return ""
	}
	return strings.TrimSpace(string(out))
}

func (s *Source) getToken() string {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.token == nil {
		t := ""
		if s.Token != nil {
			t = s.Token()
		}
		s.token = &t
	}
	return *s.token
}

// errNotFound is a file the source doesn't have.
var errNotFound = errors.New("not found")

// Open downloads one file of release version ("" or "latest": the latest release) and returns
// its body and size (-1 unknown). The caller checks it against the signed manifest.
func (s *Source) Open(ctx context.Context, version, name string) (io.ReadCloser, int64, error) {
	tag := ""
	if version != "" && version != "latest" {
		if !IsRelease(version) {
			return nil, 0, fmt.Errorf("%q isn't a release version", version)
		}
		tag = "v" + version
	}
	if !assetName.MatchString(name) {
		return nil, 0, fmt.Errorf("%q isn't a release file's name", name)
	}
	public := s.Web + "/" + s.Repo + "/releases/latest/download/" + name
	if tag != "" {
		public = s.Web + "/" + s.Repo + "/releases/download/" + tag + "/" + name
	}
	body, size, err := s.get(ctx, public, "", "")
	if !errors.Is(err, errNotFound) {
		return body, size, err
	}
	tok := s.getToken()
	what := "release " + version
	if tag == "" {
		what = "the latest release"
	}
	if tok == "" && s.test {
		return nil, 0, fmt.Errorf("%s of %s has no public %s on the test source: set SB_GITHUB_TOKEN (with %s, the only token read)", what, s.Repo, name, TestURLEnv)
	}
	if tok == "" {
		return nil, 0, fmt.Errorf("%s of %s has no public %s (the repository is private, or there is no such release): "+
			"set SB_GITHUB_TOKEN or GH_TOKEN to a token that can read it, or sign in with `gh auth login`; "+
			"or download the release's files yourself and pass --from DIR", what, s.Repo, name)
	}
	rel, err := s.release(ctx, tag, tok)
	if err != nil {
		return nil, 0, err
	}
	for _, a := range rel.Assets {
		if a.Name == name {
			return s.asset(ctx, a.URL, tok)
		}
	}
	return nil, 0, fmt.Errorf("%s (%s) has no file %s", what, rel.TagName, name)
}

type ghRelease struct {
	TagName string `json:"tag_name"`
	Assets  []struct {
		Name string `json:"name"`
		URL  string `json:"url"`
		Size int64  `json:"size"`
	} `json:"assets"`
}

// release asks the API for a release (tag "" = the latest), once per Source.
func (s *Source) release(ctx context.Context, tag, tok string) (*ghRelease, error) {
	s.mu.Lock()
	if r := s.releases[tag]; r != nil {
		s.mu.Unlock()
		return r, nil
	}
	s.mu.Unlock()
	u := s.API + "/repos/" + s.Repo + "/releases/latest"
	if tag != "" {
		u = s.API + "/repos/" + s.Repo + "/releases/tags/" + url.PathEscape(tag)
	}
	body, _, err := s.get(ctx, u, tok, "application/vnd.github+json")
	if errors.Is(err, errNotFound) {
		if tag == "" {
			return nil, fmt.Errorf("%s has no release yet (or the token can't read the repository)", s.Repo)
		}
		return nil, fmt.Errorf("%s has no release %s (or the token can't read the repository)", s.Repo, tag)
	}
	if err != nil {
		return nil, err
	}
	defer body.Close()
	var r ghRelease
	if err := json.NewDecoder(io.LimitReader(body, 4<<20)).Decode(&r); err != nil {
		return nil, fmt.Errorf("GitHub's answer about %s isn't a release: %v", s.Repo, err)
	}
	s.mu.Lock()
	if s.releases == nil {
		s.releases = map[string]*ghRelease{}
	}
	s.releases[tag] = &r
	s.mu.Unlock()
	return &r, nil
}

// asset downloads a release asset through the API. GitHub redirects it to a signed storage URL,
// which is fetched in a request of its own, without the token: the token goes to the API only.
func (s *Source) asset(ctx context.Context, assetURL, tok string) (io.ReadCloser, int64, error) {
	if !strings.HasPrefix(assetURL, s.API+"/") {
		return nil, 0, fmt.Errorf("GitHub named an asset outside its API (%s): not sending the token there", hostOf(assetURL))
	}
	req, err := http.NewRequestWithContext(ctx, "GET", assetURL, nil)
	if err != nil {
		return nil, 0, err
	}
	req.Header.Set("Authorization", "Bearer "+tok)
	req.Header.Set("Accept", "application/octet-stream")
	req.Header.Set("X-GitHub-Api-Version", "2022-11-28")
	noFollow := *s.HTTP
	noFollow.CheckRedirect = func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }
	resp, err := noFollow.Do(req)
	if err != nil {
		return nil, 0, fmt.Errorf("downloading from GitHub: %v", scrub(err, tok))
	}
	switch {
	case resp.StatusCode == http.StatusOK:
		return resp.Body, resp.ContentLength, nil
	case resp.StatusCode >= 300 && resp.StatusCode < 400:
		resp.Body.Close()
		loc, err := resp.Location()
		if err != nil {
			return nil, 0, fmt.Errorf("GitHub's redirect for the asset has no location")
		}
		return s.get(ctx, loc.String(), "", "") // a new request: no token
	}
	resp.Body.Close()
	return nil, 0, statusError(resp.StatusCode, "the asset")
}

// get GETs u (with the token when tok isn't ""); 404 is errNotFound.
func (s *Source) get(ctx context.Context, u, tok, accept string) (io.ReadCloser, int64, error) {
	req, err := http.NewRequestWithContext(ctx, "GET", u, nil)
	if err != nil {
		return nil, 0, err
	}
	if tok != "" {
		req.Header.Set("Authorization", "Bearer "+tok)
		req.Header.Set("X-GitHub-Api-Version", "2022-11-28")
	}
	if accept != "" {
		req.Header.Set("Accept", accept)
	}
	c := s.HTTP
	if tok != "" { // the token is never sent on to wherever a redirect points
		cc := *s.HTTP
		cc.CheckRedirect = func(r *http.Request, via []*http.Request) error {
			if r.URL.Host != via[0].URL.Host {
				return fmt.Errorf("redirected away from %s", via[0].URL.Host)
			}
			return nil
		}
		c = &cc
	}
	resp, err := c.Do(req)
	if err != nil {
		return nil, 0, fmt.Errorf("downloading from %s: %v", hostOf(u), scrub(err, tok))
	}
	if resp.StatusCode == http.StatusOK {
		return resp.Body, resp.ContentLength, nil
	}
	resp.Body.Close()
	if resp.StatusCode == http.StatusNotFound {
		return nil, 0, errNotFound
	}
	return nil, 0, statusError(resp.StatusCode, hostOf(u))
}

func statusError(code int, what string) error {
	switch code {
	case http.StatusUnauthorized, http.StatusForbidden:
		return fmt.Errorf("GitHub refused the token (HTTP %d for %s): it needs read access (Contents: read) to %s", code, what, Repo)
	}
	return fmt.Errorf("HTTP %d from %s", code, what)
}

func hostOf(u string) string {
	if p, err := url.Parse(u); err == nil && p.Host != "" {
		return p.Host
	}
	return "the release source"
}

// scrub keeps the token out of an error's text.
func scrub(err error, tok string) error {
	if tok == "" || !strings.Contains(err.Error(), tok) {
		return err
	}
	return errors.New(strings.ReplaceAll(err.Error(), tok, "<token>"))
}

// readSmall reads a small file of a release (the manifest, the signature) whole.
func readSmall(body io.ReadCloser, name string) ([]byte, error) {
	defer body.Close()
	var b bytes.Buffer
	n, err := io.Copy(&b, io.LimitReader(body, MaxUpdateSig+1))
	if err != nil {
		return nil, fmt.Errorf("downloading %s: %v", name, err)
	}
	if n > MaxUpdateSig {
		return nil, fmt.Errorf("%s is over %d KB: not a release's", name, MaxUpdateSig>>10)
	}
	return b.Bytes(), nil
}
