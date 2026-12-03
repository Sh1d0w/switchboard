package api

import (
	"errors"
	"fmt"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	"switchboard/internal/auth"
	"switchboard/internal/store"
)

// ---------- accounts: who is calling, and signing in ----------

// The server is in one of three modes (GET /health "auth"):
//
//   - setup: nobody has an account and there's nothing on the server. Only health, the
//     version part of whoami, claiming the server and restoring a backup answer, the last two
//     with the one-time setup code.
//   - off: nobody has an account, but the server holds data: it was upgraded from before
//     accounts (or restored from such a backup). Anyone who reaches it is the admin, as
//     before, and it can be claimed with the setup code.
//   - required: once claimed. Every route but the open ones needs a token.
//
// A server that went required never leaves it: the last admin can't be removed.
const (
	modeSetup    = "setup"
	modeOff      = "off"
	modeRequired = "required"
)

// setupCodeLife: how long a setup code works. A new one replaces it when it runs out.
const setupCodeLife = time.Hour

type accounts struct {
	// the mode once it's off or required: neither changes but by claiming (off → required),
	// or by a restore, which restarts the server
	known atomic.Value

	mu      sync.Mutex
	code    string // the setup code while the server is unclaimed
	codeExp time.Time
	totp    map[string]pendingTOTP // second factors being set up, by user

	lim limiter
}

type pendingTOTP struct {
	secret string
	exp    time.Time
}

func (a *API) mode() string {
	if m, _ := a.acc.known.Load().(string); m != "" {
		return m
	}
	switch {
	case a.st.HasUsers() || a.st.Setting("auth_mode") == modeRequired:
		a.acc.known.Store(modeRequired)
		return modeRequired
	case a.st.HasData():
		a.acc.known.Store(modeOff)
		return modeOff
	}
	return modeSetup // (asked again each time: the next answer may be the claim's)
}

func (a *API) setupCodeFile() string { return filepath.Join(a.e.DataDir(), "setup-code") }

// setupCode is the current setup code, made (written to <data>/setup-code and logged) when
// there's none or it ran out. "" once the server is claimed.
func (a *API) setupCode() string {
	if a.mode() == modeRequired {
		return ""
	}
	a.acc.mu.Lock()
	defer a.acc.mu.Unlock()
	if a.acc.code != "" && time.Now().Before(a.acc.codeExp) {
		return a.acc.code
	}
	return a.newSetupCodeLocked()
}

func (a *API) newSetupCodeLocked() string {
	a.acc.code, a.acc.codeExp = auth.NewSetupCode(), time.Now().Add(setupCodeLife)
	path := a.setupCodeFile()
	tmp := path + ".tmp"
	if err := os.WriteFile(tmp, []byte(a.acc.code+"\n"), 0o600); err == nil {
		err = os.Rename(tmp, path)
		if err != nil {
			log.Printf("setup code: %v", err)
		}
	} else {
		log.Printf("setup code: %v", err)
	}
	log.Printf("this server has no admin yet: claim it with the setup code %s (also in %s; it works for an hour, then a new one replaces it)", a.acc.code, path)
	return a.acc.code
}

// IssueSetupCode makes a new setup code at once (switchboardd admin issue-setup-code).
func (a *API) IssueSetupCode() (string, error) {
	if a.mode() == modeRequired {
		return "", errors.New("this server has been claimed: reset a password instead (switchboardd admin reset-password)")
	}
	a.acc.mu.Lock()
	defer a.acc.mu.Unlock()
	return a.newSetupCodeLocked(), nil
}

// checkSetupCode accepts the setup code once; a wrong one counts towards the slowdown.
func (a *API) checkSetupCode(code string) error {
	if wait := a.acc.lim.wait("#setup"); wait > 0 {
		return &slowDown{wait}
	}
	cur := a.setupCode()
	if cur == "" || !auth.SameCode(cur, code) {
		a.acc.lim.fail("#setup")
		return errors.New("that setup code isn't right (it's in the server's log and in setup-code in its data directory)")
	}
	a.acc.lim.ok("#setup")
	return nil
}

func (a *API) dropSetupCode() {
	a.acc.mu.Lock()
	a.acc.code = ""
	a.acc.mu.Unlock()
	_ = os.Remove(a.setupCodeFile())
}

// restoreReview: a restored server lets only admins in until one has reviewed people and
// machines (store.PrepareRestored sets it).
func (a *API) restoreReview() bool { return a.st.Setting("restore_review") == "1" }

// setupRoutes: what a setup code opens on an unclaimed, empty server: restoring a backup
// (the desktop's first run). Everything else waits for the claim.
var setupRoutes = map[string]bool{
	"GET /api/v1/backup": true, "POST /api/v1/restore/list": true, "POST /api/v1/restore": true, "GET /api/v1/restore": true,
}

// signInProblem says why a request has no principal, for the 401.
type signInProblem string

// principal is who a request acts for (nil: nobody, with why).
func (a *API) principal(r *http.Request, pattern string) (*auth.Principal, signInProblem) {
	switch a.mode() {
	case modeOff:
		return auth.LegacyAdmin, ""
	case modeSetup:
		if c := r.Header.Get("X-Setup-Code"); c != "" && setupRoutes[pattern] {
			if a.checkSetupCode(c) == nil {
				return auth.LegacyAdmin, ""
			}
			return nil, "that setup code isn't right"
		}
		return nil, "this server has no admin yet: claim it with its setup code"
	}
	tok, ok := strings.CutPrefix(r.Header.Get("Authorization"), "Bearer ")
	if !ok || tok == "" {
		return nil, "sign in to this server"
	}
	var p *auth.Principal
	var u *store.User
	switch {
	case strings.HasPrefix(tok, auth.SessionPrefix):
		s, user, err := a.st.SessionByToken(auth.HashToken(tok))
		if err != nil {
			return nil, "your sign-in has ended: sign in again"
		}
		u = user
		p = &auth.Principal{SessionID: s.ID}
		if s.ReauthAt > 0 {
			p.ReauthAt = time.UnixMilli(s.ReauthAt)
		}
	case strings.HasPrefix(tok, auth.TokenPrefix):
		t, user, err := a.st.AccessTokenByHash(auth.HashToken(tok))
		if err != nil {
			return nil, "this access token has expired or was revoked"
		}
		u = user
		p = &auth.Principal{Token: true, ReadOnly: t.ReadOnly}
	default:
		return nil, "sign in to this server"
	}
	p.UserID, p.Name = u.ID, u.Name
	// a local admin's powers need a second factor
	p.Admin = u.Admin && a.secondFactor(u)
	p.NeedsTOTP = u.Admin && !p.Admin
	if a.restoreReview() && !u.Admin {
		return nil, "this server was restored from a backup: an admin has to review who may sign in first"
	}
	return p, ""
}

// ---------- slowing down guessing ----------

// limiter slows down repeated failures, per account and for the whole server, never per
// address: behind tailscale serve or a tunnel every request comes from loopback. Failures
// make the next try wait longer instead of locking the account, which would let anyone lock
// a person out.
type limiter struct {
	mu     sync.Mutex
	names  map[string]*failures
	recent []time.Time // failures in the last minute, server-wide
}

type failures struct {
	n    int
	last time.Time
}

const (
	freeFailures  = 3                // per name, before any wait
	maxWait       = 15 * time.Minute // the longest a name waits
	serverPerMin  = 30               // server-wide failures a minute before everyone waits
	serverWait    = 10 * time.Second
	maxNamesKept  = 10000
	forgetFailure = 24 * time.Hour
)

// wait is how long a try for name must wait (0: go ahead). Checked before any hashing.
func (l *limiter) wait(name string) time.Duration {
	l.mu.Lock()
	defer l.mu.Unlock()
	now := time.Now()
	l.trim(now)
	if len(l.recent) >= serverPerMin {
		return serverWait
	}
	f := l.names[name]
	if f == nil || f.n < freeFailures {
		return 0
	}
	d := min(time.Second<<min(f.n-freeFailures, 20), maxWait)
	if w := f.last.Add(d).Sub(now); w > 0 {
		return w
	}
	return 0
}

func (l *limiter) trim(now time.Time) {
	i := 0
	for i < len(l.recent) && now.Sub(l.recent[i]) > time.Minute {
		i++
	}
	l.recent = l.recent[i:]
}

func (l *limiter) fail(name string) {
	l.mu.Lock()
	defer l.mu.Unlock()
	now := time.Now()
	l.recent = append(l.recent, now)
	if l.names == nil {
		l.names = map[string]*failures{}
	}
	if len(l.names) >= maxNamesKept { // bounded: forget the old ones, then everything
		for k, f := range l.names {
			if now.Sub(f.last) > forgetFailure {
				delete(l.names, k)
			}
		}
		if len(l.names) >= maxNamesKept {
			l.names = map[string]*failures{}
		}
	}
	f := l.names[name]
	if f == nil {
		f = &failures{}
		l.names[name] = f
	}
	f.n++
	f.last = now
}

func (l *limiter) ok(name string) {
	l.mu.Lock()
	defer l.mu.Unlock()
	delete(l.names, name)
}

// slowDown is answered 429 with how long to wait.
type slowDown struct{ wait time.Duration }

func (s *slowDown) Error() string {
	return fmt.Sprintf("too many tries: wait %s and try again", s.wait.Round(time.Second))
}

func writeSlowDown(w http.ResponseWriter, s *slowDown) {
	secs := int(s.wait.Seconds() + 0.999)
	w.Header().Set("Retry-After", fmt.Sprint(secs))
	writeJSON(w, http.StatusTooManyRequests, map[string]any{"error": s.Error(), "retry_after": secs})
}
