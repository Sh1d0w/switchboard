package auth

import (
	"context"
	"crypto/sha256"
	"encoding/base64"
	"errors"
	"fmt"
	"net"
	"net/http"
	"net/netip"
	"net/url"
	"strings"
	"sync"
	"time"

	"github.com/coreos/go-oidc/v3/oidc"
	"golang.org/x/oauth2"
)

// ---------- signing in with an identity provider (OIDC) ----------

// One OIDC identity provider per server. The apps run the browser part (authorization code
// with PKCE, redirected to the app itself: a loopback port on the desktop and in sbctl, a
// private-use scheme on Android) and hand the code to the server, which exchanges it and
// checks the ID token: signature against the IdP's keys (RS256 or ES256 only), issuer,
// audience, expiry and nonce. The IdP never calls the server.

// Redirects the apps use: nothing else is accepted.
const (
	RedirectLoopback = "http://127.0.0.1:33418/callback" // desktop, sbctl
	RedirectAndroid  = "app.switchboard:/oidc"
)

// ValidRedirect says whether an app may ask the IdP to send the code there.
func ValidRedirect(r string) bool { return r == RedirectLoopback || r == RedirectAndroid }

// IdP is the connection to the identity provider.
type IdP struct {
	Issuer       string
	ClientID     string
	ClientSecret string // only when the IdP insists (a public client with PKCE needs none)
	GroupsClaim  string // the claim with the person's groups ("groups" by default)

	once     sync.Mutex
	provider *oidc.Provider
	client   *http.Client
}

// Claims is what the ID token says about the person.
type Claims struct {
	Subject       string   // the IdP's id for them (never reused): accounts link to issuer + this
	Email         string   //
	EmailVerified bool     //
	Name          string   // display name
	Username      string   // preferred_username
	Groups        []string //
	AuthTime      time.Time
}

// SubjectKey is how an account is linked to an IdP identity: issuer and subject.
func (c *Claims) SubjectKey(issuer string) string { return issuer + "|" + c.Subject }

// CheckIssuer: an issuer is an https URL, or http on this computer or the private network
// (an IdP on the mesh); never anything else.
func CheckIssuer(issuer string) error {
	u, err := url.Parse(issuer)
	if err != nil || u.Host == "" || u.User != nil || u.RawQuery != "" || u.Fragment != "" {
		return errors.New("the issuer is an https URL, like https://sso.example.com/realms/eng")
	}
	switch u.Scheme {
	case "https":
		return nil
	case "http":
		if privateHost(u.Hostname()) {
			return nil
		}
		return errors.New("an issuer on the internet needs https")
	}
	return errors.New("the issuer is an https URL")
}

func privateHost(h string) bool {
	if ip, err := netip.ParseAddr(h); err == nil {
		return ip.IsLoopback() || ip.IsPrivate() || netip.MustParsePrefix("100.64.0.0/10").Contains(ip.Unmap())
	}
	return h == "localhost" || strings.HasSuffix(h, ".ts.net") || strings.HasSuffix(h, ".internal") || strings.HasSuffix(h, ".local")
}

func (p *IdP) get(ctx context.Context) (*oidc.Provider, error) {
	p.once.Lock()
	defer p.once.Unlock()
	if p.provider != nil {
		return p.provider, nil
	}
	if err := CheckIssuer(p.Issuer); err != nil {
		return nil, err
	}
	if p.client == nil {
		p.client = &http.Client{Timeout: 15 * time.Second, Transport: &http.Transport{
			Proxy: http.ProxyFromEnvironment, DialContext: (&net.Dialer{Timeout: 10 * time.Second}).DialContext,
			TLSHandshakeTimeout: 10 * time.Second,
		}}
	}
	ctx = oidc.ClientContext(ctx, p.client)
	pr, err := oidc.NewProvider(ctx, p.Issuer) // (discovery: the document's issuer must be this one)
	if err != nil {
		return nil, fmt.Errorf("the identity provider's discovery document: %w", err)
	}
	p.provider = pr
	return pr, nil
}

func (p *IdP) config(pr *oidc.Provider, redirect string) *oauth2.Config {
	return &oauth2.Config{ClientID: p.ClientID, ClientSecret: p.ClientSecret, Endpoint: pr.Endpoint(), RedirectURL: redirect,
		Scopes: []string{oidc.ScopeOpenID, "profile", "email", oidc.ScopeOfflineAccess}}
}

// Check reaches the IdP and reads its discovery document (the wizard's first test).
func (p *IdP) Check(ctx context.Context) error {
	_, err := p.get(ctx)
	return err
}

// AuthURL is where the app sends the browser. fresh asks the IdP to sign the person in
// again now (re-auth: prompt=login, max_age=0).
func (p *IdP) AuthURL(ctx context.Context, redirect, state, nonce, challenge string, fresh bool) (string, error) {
	pr, err := p.get(ctx)
	if err != nil {
		return "", err
	}
	opts := []oauth2.AuthCodeOption{oidc.Nonce(nonce), oauth2.SetAuthURLParam("code_challenge", challenge),
		oauth2.SetAuthURLParam("code_challenge_method", "S256")}
	if fresh {
		opts = append(opts, oauth2.SetAuthURLParam("prompt", "login"), oauth2.SetAuthURLParam("max_age", "0"))
	}
	return p.config(pr, redirect).AuthCodeURL(state, opts...), nil
}

// Exchange trades the app's code for tokens and checks the ID token. It returns the
// person's claims and the refresh token ("" when the IdP gave none).
func (p *IdP) Exchange(ctx context.Context, redirect, code, verifier, nonce string) (*Claims, string, error) {
	pr, err := p.get(ctx)
	if err != nil {
		return nil, "", err
	}
	ctx = oidc.ClientContext(ctx, p.client)
	tok, err := p.config(pr, redirect).Exchange(ctx, code, oauth2.VerifierOption(verifier))
	if err != nil {
		return nil, "", fmt.Errorf("the identity provider refused the sign-in: %w", err)
	}
	c, err := p.verify(ctx, pr, tok, nonce)
	if err != nil {
		return nil, "", err
	}
	return c, tok.RefreshToken, nil
}

// ErrRevoked: the IdP no longer accepts the refresh token (the person left or was blocked).
var ErrRevoked = errors.New("the identity provider no longer accepts this sign-in")

// Refresh is the daily check: it uses the refresh token, and returns the claims of a new ID
// token (nil when the IdP sent none) and the refresh token to keep. ErrRevoked means the IdP
// said no; any other error is the IdP being unreachable, which changes nothing.
func (p *IdP) Refresh(ctx context.Context, refresh string) (*Claims, string, error) {
	pr, err := p.get(ctx)
	if err != nil {
		return nil, "", err
	}
	ctx = oidc.ClientContext(ctx, p.client)
	tok, err := p.config(pr, "").TokenSource(ctx, &oauth2.Token{RefreshToken: refresh}).Token()
	if err != nil {
		var re *oauth2.RetrieveError
		if errors.As(err, &re) && (re.ErrorCode == "invalid_grant" || re.ErrorCode == "unauthorized_client") {
			return nil, "", ErrRevoked
		}
		return nil, "", err
	}
	next := tok.RefreshToken
	if next == "" {
		next = refresh
	}
	if _, ok := tok.Extra("id_token").(string); !ok {
		return nil, next, nil
	}
	c, err := p.verify(ctx, pr, tok, "")
	if err != nil {
		return nil, next, err
	}
	return c, next, nil
}

func (p *IdP) verify(ctx context.Context, pr *oidc.Provider, tok *oauth2.Token, nonce string) (*Claims, error) {
	raw, ok := tok.Extra("id_token").(string)
	if !ok {
		return nil, errors.New("the identity provider sent no ID token")
	}
	v := pr.Verifier(&oidc.Config{ClientID: p.ClientID, SupportedSigningAlgs: []string{oidc.RS256, oidc.ES256}})
	idt, err := v.Verify(ctx, raw) // signature, issuer, audience, expiry
	if err != nil {
		return nil, fmt.Errorf("the ID token didn't check out: %w", err)
	}
	if nonce != "" && idt.Nonce != nonce {
		return nil, errors.New("the ID token is for another sign-in (nonce)")
	}
	var cl map[string]any
	if err := idt.Claims(&cl); err != nil {
		return nil, err
	}
	c := &Claims{Subject: idt.Subject}
	c.Email, _ = cl["email"].(string)
	c.EmailVerified, _ = cl["email_verified"].(bool)
	c.Name, _ = cl["name"].(string)
	c.Username, _ = cl["preferred_username"].(string)
	if at, ok := cl["auth_time"].(float64); ok {
		c.AuthTime = time.Unix(int64(at), 0)
	}
	claim := p.GroupsClaim
	if claim == "" {
		claim = "groups"
	}
	switch g := cl[claim].(type) {
	case []any:
		for _, x := range g {
			if s, ok := x.(string); ok {
				c.Groups = append(c.Groups, s)
			}
		}
	case string:
		c.Groups = []string{g}
	}
	return c, nil
}

// Challenge is the PKCE S256 challenge of a verifier.
func Challenge(verifier string) string {
	sum := sha256.Sum256([]byte(verifier))
	return base64.RawURLEncoding.EncodeToString(sum[:])
}
