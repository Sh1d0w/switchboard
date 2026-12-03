package api

import (
	"context"
	"crypto/subtle"
	"errors"
	"log"
	"net/http"
	"strings"
	"sync"
	"time"

	"switchboard/internal/auth"
	"switchboard/internal/store"
)

// ---------- signing in with the identity provider ----------

// An app starts a sign-in (POST /auth/oidc/start with its redirect and PKCE challenge), the
// person signs in at the IdP in the browser, the IdP redirects to the app, and the app hands
// the code and verifier to the server (POST /auth/oidc/finish), which exchanges them and
// checks the ID token. The same flow re-authenticates (prompt=login, max_age=0), links a
// local account to the IdP, and tests the settings before they go live.

const (
	flowLife  = 10 * time.Minute // to sign in at the IdP
	maxFlows  = 500              // sign-ins under way at once (pre-auth memory stays bounded)
	reauthAge = 5 * time.Minute  // a re-auth's IdP sign-in must be this fresh
)

// Purposes of a sign-in flow.
const (
	flowLogin  = "login"
	flowReauth = "reauth"
	flowLink   = "link"
	flowTest   = "test"
)

type flow struct {
	purpose   string
	redirect  string
	challenge string
	nonce     string
	sessionID string // reauth: the session it re-authenticates
	userID    string // reauth, link, test: who started it
	started   time.Time
	idp       *auth.IdP // test: the settings being tried (saved, not live yet)
}

type flows struct {
	mu sync.Mutex
	m  map[string]*flow // by state
}

func (f *flows) add(fl *flow) (string, error) {
	f.mu.Lock()
	defer f.mu.Unlock()
	if f.m == nil {
		f.m = map[string]*flow{}
	}
	now := time.Now()
	for k, x := range f.m {
		if now.Sub(x.started) > flowLife {
			delete(f.m, k)
		}
	}
	if len(f.m) >= maxFlows {
		return "", &slowDown{time.Minute}
	}
	state, _ := auth.NewToken("")
	fl.started = now
	f.m[state] = fl
	return state, nil
}

// take ends a flow (used once, whatever happens next).
func (f *flows) take(state string) *flow {
	f.mu.Lock()
	defer f.mu.Unlock()
	fl, ok := f.m[state]
	delete(f.m, state)
	if !ok || time.Since(fl.started) > flowLife {
		return nil
	}
	return fl
}

// idp is the live identity provider (nil when SSO is off).
func (a *API) idp() (*auth.IdP, *store.SSOConfig) {
	c, secret, err := a.st.SSO()
	if err != nil || c == nil || !c.Enabled {
		return nil, c
	}
	return a.idpFor(c, secret), c
}

// idpFor is a client for these settings, reused while they stay the same (it caches the
// IdP's discovery document and keys).
func (a *API) idpFor(c *store.SSOConfig, secret string) *auth.IdP {
	key := c.Issuer + "\x00" + c.ClientID + "\x00" + secret + "\x00" + c.GroupsClaim
	a.ssoMu.Lock()
	defer a.ssoMu.Unlock()
	if a.ssoKey != key {
		a.ssoKey = key
		a.ssoIdP = &auth.IdP{Issuer: c.Issuer, ClientID: c.ClientID, ClientSecret: secret, GroupsClaim: c.GroupsClaim}
	}
	return a.ssoIdP
}

// ssoInfo is what /health and whoami say about SSO (nil when it's off).
func (a *API) ssoInfo() map[string]string {
	c, _, err := a.st.SSO()
	if err != nil || c == nil || !c.Enabled {
		return nil
	}
	label := c.Label
	if label == "" {
		label = "Single sign-on"
	}
	return map[string]string{"label": label, "issuer": c.Issuer, "client_id": c.ClientID,
		"redirect_desktop": auth.RedirectLoopback, "redirect_android": auth.RedirectAndroid}
}

type startReq struct {
	Redirect      string `json:"redirect"`
	CodeChallenge string `json:"code_challenge"`
}

func (s startReq) check() error {
	if !auth.ValidRedirect(s.Redirect) {
		return errors.New("redirect: " + auth.RedirectLoopback + " or " + auth.RedirectAndroid)
	}
	if len(s.CodeChallenge) != 43 {
		return errors.New("code_challenge: the PKCE S256 challenge of the verifier")
	}
	return nil
}

func (a *API) startFlow(w http.ResponseWriter, r *http.Request, idp *auth.IdP, req startReq, fl *flow) error {
	if err := req.check(); err != nil {
		return err
	}
	nonce, _ := auth.NewToken("")
	fl.redirect, fl.challenge, fl.nonce = req.Redirect, req.CodeChallenge, nonce
	state, err := a.flows.add(fl)
	if err != nil {
		return err
	}
	ctx, cancel := context.WithTimeout(r.Context(), 20*time.Second)
	defer cancel()
	u, err := idp.AuthURL(ctx, req.Redirect, state, nonce, req.CodeChallenge, fl.purpose == flowReauth)
	if err != nil {
		a.flows.take(state)
		return err
	}
	writeJSON(w, 200, map[string]string{"url": u, "state": state})
	return nil
}

func (a *API) ssoRoutes(h route) {
	h("POST /api/v1/auth/oidc/start", auth.Public, func(w http.ResponseWriter, r *http.Request) error {
		var req startReq
		if err := decode(r, &req); err != nil {
			return err
		}
		idp, _ := a.idp()
		if idp == nil || a.mode() != modeRequired {
			return conflict("this server has no single sign-on")
		}
		return a.startFlow(w, r, idp, req, &flow{purpose: flowLogin})
	})
	// Re-authenticating, or linking this account to the IdP, through the IdP.
	h("POST /api/v1/me/oidc/start", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			startReq
			Purpose string `json:"purpose"` // reauth | link
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if req.Purpose != flowReauth && req.Purpose != flowLink {
			return errors.New(`purpose: "reauth" or "link"`)
		}
		idp, _ := a.idp()
		if idp == nil {
			return conflict("this server has no single sign-on")
		}
		p := auth.From(r.Context())
		return a.startFlow(w, r, idp, req.startReq, &flow{purpose: req.Purpose, sessionID: p.SessionID, userID: p.UserID})
	})
	h("POST /api/v1/auth/oidc/finish", auth.Public, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			State        string `json:"state"`
			Code         string `json:"code"`
			CodeVerifier string `json:"code_verifier"`
			Device       device `json:"device"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		fl := a.flows.take(req.State)
		if fl == nil {
			a.authEvent(r, "auth.sso.failed", nil, "unknown or expired sign-in", 401)
			writeJSON(w, 401, map[string]string{"error": "this sign-in expired or was already used: start again"})
			return nil
		}
		if subtle.ConstantTimeCompare([]byte(auth.Challenge(req.CodeVerifier)), []byte(fl.challenge)) != 1 {
			a.authEvent(r, "auth.sso.failed", nil, "PKCE verifier", 401)
			writeJSON(w, 401, map[string]string{"error": "this sign-in's verifier doesn't match: start again"})
			return nil
		}
		idp, cfg := a.idp()
		if fl.purpose == flowTest {
			idp = fl.idp
			cfg, _, _ = a.st.SSO()
		}
		if idp == nil || cfg == nil {
			return conflict("this server has no single sign-on")
		}
		ctx, cancel := context.WithTimeout(r.Context(), 30*time.Second)
		defer cancel()
		claims, refresh, err := idp.Exchange(ctx, fl.redirect, req.Code, req.CodeVerifier, fl.nonce)
		if err != nil {
			a.authEvent(r, "auth.sso.failed", nil, err.Error(), 401)
			writeJSON(w, 401, map[string]string{"error": err.Error()})
			return nil
		}
		subject := claims.SubjectKey(cfg.Issuer)
		switch fl.purpose {
		case flowTest:
			return a.finishTest(w, r, fl, cfg, claims)
		case flowReauth:
			return a.finishReauth(w, r, fl, subject, claims)
		case flowLink:
			if err := a.st.Link(fl.userID, subject, claims.Email, refresh); err != nil {
				return err
			}
			u, _ := a.st.User(fl.userID)
			a.authEvent(r, "auth.sso.linked", u, claims.Email, 200)
			return ok(w, nil)
		}
		return a.finishLogin(w, r, cfg, subject, claims, refresh, req.Device)
	})

	// The identity provider's settings (admins). Turning SSO on takes a passing test sign-in
	// with the same connection settings.
	h("GET /api/v1/settings/sso", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		c, _, err := a.st.SSO()
		if err != nil {
			return err
		}
		if c == nil {
			c = &store.SSOConfig{}
		}
		writeJSON(w, 200, map[string]any{"config": c, "redirects": []string{auth.RedirectLoopback, auth.RedirectAndroid}})
		return nil
	})
	h("PUT /api/v1/settings/sso", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			store.SSOConfig
			ClientSecret *string `json:"client_secret"` // nil keeps it; "" removes it
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		c := req.SSOConfig
		c.Issuer = strings.TrimRight(strings.TrimSpace(c.Issuer), "/")
		if c.Issuer != "" {
			if err := auth.CheckIssuer(c.Issuer); err != nil {
				return err
			}
		}
		cur, secret, err := a.st.SSO()
		if err != nil {
			return err
		}
		if cur == nil {
			cur = &store.SSOConfig{}
		}
		changed := cur.Issuer != c.Issuer || cur.ClientID != c.ClientID || cur.GroupsClaim != c.GroupsClaim ||
			(req.ClientSecret != nil && *req.ClientSecret != secret)
		c.TestedAt = cur.TestedAt
		if changed {
			c.TestedAt = 0 // (a test with the new connection first)
		}
		if c.Enabled && (c.Issuer == "" || c.ClientID == "") {
			return errors.New("set the issuer and client id first")
		}
		if c.Enabled && c.TestedAt == 0 {
			return conflict("run a test sign-in with these settings before turning single sign-on on")
		}
		for _, g := range c.Projects {
			if _, err := a.st.Project(g.ProjectID); err != nil {
				return errors.New("a group mapping names a project that doesn't exist: " + g.ProjectID)
			}
		}
		return ok(w, a.st.SetSSO(c, req.ClientSecret))
	})
	// A test sign-in with the saved settings, live or not: it changes nothing but marks them
	// tested, and says what the person's groups would give them.
	h("POST /api/v1/settings/sso/test", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req startReq
		if err := decode(r, &req); err != nil {
			return err
		}
		c, secret, err := a.st.SSO()
		if err != nil {
			return err
		}
		if c == nil || c.Issuer == "" || c.ClientID == "" {
			return errors.New("save the issuer and client id first")
		}
		idp := a.idpFor(c, secret)
		ctx, cancel := context.WithTimeout(r.Context(), 20*time.Second)
		defer cancel()
		if err := idp.Check(ctx); err != nil {
			return err
		}
		return a.startFlow(w, r, idp, req, &flow{purpose: flowTest, userID: auth.From(r.Context()).UserID, idp: idp})
	})
	// Unlinking an account from the IdP (it signs in locally again, if it has a password).
	h("POST /api/v1/users/{uid}/unlink-sso", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.st.Unlink(r.PathValue("uid")))
	})
}

func (a *API) finishTest(w http.ResponseWriter, r *http.Request, fl *flow, cfg *store.SSOConfig, c *auth.Claims) error {
	cfg.TestedAt = time.Now().UnixMilli()
	if err := a.st.SetSSO(*cfg, nil); err != nil {
		return err
	}
	admin, projects := cfg.RolesFromGroups(c.Groups)
	u, _ := a.st.User(fl.userID)
	a.authEvent(r, "auth.sso.tested", u, cfg.Issuer, 200)
	writeJSON(w, 200, map[string]any{"ok": true, "subject": c.Subject, "email": c.Email, "email_verified": c.EmailVerified,
		"name": c.Name, "username": c.Username, "groups": c.Groups, "admin": admin, "projects": projects})
	return nil
}

func (a *API) finishReauth(w http.ResponseWriter, r *http.Request, fl *flow, subject string, c *auth.Claims) error {
	link, err := a.st.LinkOf(fl.userID)
	u, _ := a.st.User(fl.userID)
	if err != nil || link.Subject != subject {
		a.authEvent(r, "auth.reauth.failed", u, "another IdP account", 401)
		writeJSON(w, 401, map[string]string{"error": "that's a different account at the identity provider"})
		return nil
	}
	if c.AuthTime.IsZero() || time.Since(c.AuthTime) > reauthAge {
		a.authEvent(r, "auth.reauth.failed", u, "IdP sign-in not fresh", 401)
		writeJSON(w, 401, map[string]string{"error": "the identity provider didn't ask you to sign in again: try again"})
		return nil
	}
	until, err := a.st.MarkReauth(fl.sessionID)
	if err != nil {
		return err
	}
	a.authEvent(r, "auth.reauth", u, "sso", 200)
	writeJSON(w, 200, map[string]int64{"reauth_until": until})
	return nil
}

// finishLogin signs a person in with the IdP's say-so: their linked account, an account a
// verified email links (when the admin allows it), or a new one. Their groups then set their
// roles.
func (a *API) finishLogin(w http.ResponseWriter, r *http.Request, cfg *store.SSOConfig, subject string, c *auth.Claims, refresh string, d device) error {
	refuse := func(u *store.User, why string, code int) error {
		a.authEvent(r, "auth.sso.failed", u, why, code)
		writeJSON(w, code, map[string]string{"error": why})
		return nil
	}
	var u *store.User
	if link, err := a.st.LinkBySubject(subject); err == nil {
		u, err = a.st.User(link.UserID)
		if err != nil {
			return err
		}
	} else if cfg.LinkByEmail && c.EmailVerified && c.Email != "" {
		if x, err := a.st.UserByName(c.Email); err == nil {
			if _, linked := a.st.LinkOf(x.ID); linked == nil {
				return refuse(x, "the account named "+c.Email+" is linked to another sign-in", 409)
			}
			u = x
		}
	}
	if u == nil { // a new account
		name := c.Username
		if name == "" || validName(name) != nil {
			name, _, _ = strings.Cut(c.Email, "@")
		}
		if name == "" || validName(name) != nil {
			name = "user"
		}
		u = &store.User{Name: a.st.UniqueName(name), Display: c.Name}
		if err := a.st.CreateUser(u, ""); err != nil {
			return err
		}
		a.authEvent(r, "auth.sso.created", u, c.Email, 200)
	}
	if u.Disabled {
		return refuse(u, "your account is disabled: ask an admin", 401)
	}
	if err := a.st.Link(u.ID, subject, c.Email, refresh); err != nil {
		return err
	}
	if err := a.applyGroups(cfg, u, c.Groups); err != nil {
		log.Printf("sso: groups for %s: %v", u.Name, err)
	}
	if u, _ = a.st.User(u.ID); a.restoreReview() && !u.Admin {
		return refuse(u, "this server was restored from a backup: an admin has to review who may sign in first", 403)
	}
	tok, hash := auth.NewToken(auth.SessionPrefix)
	s, err := a.st.CreateSession(u.ID, d.kind(), d.Name, hash)
	if err != nil {
		return err
	}
	if _, err := a.st.MarkReauth(s.ID); err != nil {
		return err
	}
	if refresh == "" && cfg.Recheck { // nothing to check with daily: the sign-in lasts a day
		until := time.Now().Add(24 * time.Hour).UnixMilli()
		_ = a.st.CapSession(s.ID, until)
		s.Expires = min(s.Expires, until)
	}
	a.authEvent(r, "auth.login", u, d.Name+" (sso)", 200)
	writeJSON(w, 200, map[string]any{"token": tok, "expires": s.Expires, "session": s.ID, "user": a.userView(u)})
	return nil
}

// applyGroups sets what a person's IdP groups give them. Losing admin is skipped when they're
// the last active admin (the server never ends up without one).
func (a *API) applyGroups(cfg *store.SSOConfig, u *store.User, groups []string) error {
	admin, projects := cfg.RolesFromGroups(groups)
	if admin != nil && *admin != u.Admin {
		if _, err := a.st.UpdateUser(u.ID, store.UserChange{Admin: admin}); err != nil && !errors.Is(err, store.ErrLastAdmin) {
			return err
		}
	}
	if len(cfg.Projects) == 0 {
		return nil
	}
	return a.st.SyncIdPRoles(u.ID, projects)
}

// ssoRecheck asks the IdP about every linked account once a day: one it no longer accepts
// is disabled (and loses its sessions); one it does gets its groups applied again. An IdP
// that can't be reached changes nothing.
func (a *API) ssoRecheck(ctx context.Context) {
	t := time.NewTicker(time.Hour)
	defer t.Stop()
	for {
		a.recheckOnce(ctx, time.Now())
		select {
		case <-ctx.Done():
			return
		case <-t.C:
		}
	}
}

func (a *API) recheckOnce(ctx context.Context, now time.Time) {
	idp, cfg := a.idp()
	if idp == nil || !cfg.Recheck {
		return
	}
	links, err := a.st.Links()
	if err != nil {
		log.Printf("sso check: %v", err)
		return
	}
	for _, l := range links {
		if now.Sub(time.UnixMilli(l.Checked)) < 24*time.Hour || l.Refresh() == "" {
			continue
		}
		u, err := a.st.User(l.UserID)
		if err != nil || u.Disabled {
			continue
		}
		cctx, cancel := context.WithTimeout(ctx, 30*time.Second)
		claims, next, err := idp.Refresh(cctx, l.Refresh())
		cancel()
		switch {
		case errors.Is(err, auth.ErrRevoked):
			yes := true
			if _, err := a.st.UpdateUser(u.ID, store.UserChange{Disabled: &yes}); err != nil {
				log.Printf("sso check: disabling %s: %v", u.Name, err) // (the last admin stays)
				continue
			}
			_ = a.st.AddAudit(store.AuditEntry{ActorName: "sso-check", Action: "auth.sso.disabled", Target: u.Name, Status: 200})
		case err != nil:
			log.Printf("sso check: %s: %v (unchanged)", u.Name, err)
		default:
			_ = a.st.Checked(u.ID, next)
			if claims != nil && claims.SubjectKey(cfg.Issuer) == l.Subject {
				if err := a.applyGroups(cfg, u, claims.Groups); err != nil {
					log.Printf("sso check: groups for %s: %v", u.Name, err)
				}
			}
		}
	}
}
