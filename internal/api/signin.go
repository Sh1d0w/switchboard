package api

import (
	"errors"
	"net/http"
	"strings"
	"time"

	"switchboard/internal/auth"
	"switchboard/internal/store"
)

// ---------- signing in, the caller's own account, and people (admins) ----------

const (
	inviteLife = 7 * 24 * time.Hour
	resetLife  = 24 * time.Hour
	totpIssuer = "Switchboard"
	totpSetup  = 10 * time.Minute // to scan the code and type one from the app
)

// device is the app a session is for.
type device struct {
	Name string `json:"name"` // e.g. "Mara's laptop"
	Kind string `json:"kind"` // desktop | phone | cli
}

func (d device) kind() string {
	switch d.Kind {
	case store.SessionPhone, store.SessionCLI:
		return d.Kind
	}
	return store.SessionDesktop
}

// userView is a user as the apps see them.
func (a *API) userView(u *store.User) map[string]any {
	_, err := a.st.LinkOf(u.ID)
	sso := err == nil
	return map[string]any{"id": u.ID, "name": u.Name, "display": u.Display, "admin": u.Admin, "disabled": u.Disabled,
		"totp": u.TOTP, "totp_required": u.Admin && !a.secondFactor(u), "sso": sso, "password": u.Password() != "",
		"created": u.Created, "last_seen": u.LastSeen}
}

// secondFactor: the account has one. A local password needs TOTP; an account that signs
// in only through the identity provider has the IdP's own (its MFA and device rules).
func (a *API) secondFactor(u *store.User) bool {
	if u.TOTP {
		return true
	}
	if u.Password() != "" {
		return false
	}
	_, err := a.st.LinkOf(u.ID)
	return err == nil
}

// authEvent records a sign-in event (they don't go through the route audit: most are open
// routes, and failures matter as much as successes).
func (a *API) authEvent(r *http.Request, action string, u *store.User, name string, status int) {
	e := store.AuditEntry{Action: action, Target: name, Status: status}
	if u != nil {
		e.ActorID, e.ActorName = u.ID, u.Name
	}
	_ = a.st.AddAudit(e)
}

// newSession signs u in on a device, as just authenticated (a sign-in counts as re-auth).
func (a *API) newSession(w http.ResponseWriter, r *http.Request, u *store.User, d device, action string) error {
	tok, hash := auth.NewToken(auth.SessionPrefix)
	s, err := a.st.CreateSession(u.ID, d.kind(), d.Name, hash)
	if err != nil {
		return err
	}
	if _, err := a.st.MarkReauth(s.ID); err != nil {
		return err
	}
	a.authEvent(r, action, u, d.Name, 200)
	writeJSON(w, 200, map[string]any{"token": tok, "expires": s.Expires, "session": s.ID, "user": a.userView(u)})
	return nil
}

// checkSecondFactor checks a user's TOTP code, when they have one. need says the app should
// ask for it.
func (a *API) checkSecondFactor(u *store.User, code string) (need bool, err error) {
	if !u.TOTP {
		return false, nil
	}
	if strings.TrimSpace(code) == "" {
		return true, errors.New("enter the code from your authenticator app")
	}
	secret, last, err := a.st.TOTP(u.ID)
	if err != nil {
		return false, err
	}
	step, ok := auth.CheckTOTP(secret, code, time.Now(), last)
	if !ok || !a.st.UseTOTPStep(u.ID, step) {
		return true, errors.New("that code didn't work: use the newest one from your authenticator app")
	}
	return false, nil
}

// authenticate checks a name, password and second factor, slowed down after failures. It
// writes the refusal itself (nil user).
func (a *API) authenticate(w http.ResponseWriter, r *http.Request, name, password, code, action string) *store.User {
	key := "u:" + strings.ToLower(strings.TrimSpace(name))
	if wait := a.acc.lim.wait(key); wait > 0 {
		writeSlowDown(w, &slowDown{wait})
		return nil
	}
	u, err := a.st.UserByName(name)
	hash := ""
	if err == nil {
		hash = u.Password()
	}
	if !auth.CheckPassword(hash, password) || u.Disabled {
		a.acc.lim.fail(key)
		a.authEvent(r, action+".failed", u, name, 401)
		writeJSON(w, 401, map[string]string{"error": "wrong name or password"})
		return nil
	}
	if need, err := a.checkSecondFactor(u, code); err != nil {
		if code != "" {
			a.acc.lim.fail(key)
			a.authEvent(r, action+".failed", u, name, 401)
		}
		writeJSON(w, 401, map[string]any{"error": err.Error(), "totp": need})
		return nil
	}
	a.acc.lim.ok(key)
	return u
}

func (a *API) accountRoutes(h route) {
	// Claiming the server: the first admin, with the setup code.
	h("POST /api/v1/auth/claim", auth.Public, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			SetupCode string `json:"setup_code"`
			Name      string `json:"name"`
			Display   string `json:"display"`
			Password  string `json:"password"`
			Device    device `json:"device"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if a.mode() == modeRequired {
			return conflict("this server already has an admin: sign in instead")
		}
		if err := a.checkSetupCode(req.SetupCode); err != nil {
			var s *slowDown
			if errors.As(err, &s) {
				writeSlowDown(w, s)
				return nil
			}
			a.authEvent(r, "auth.claim.failed", nil, req.Name, 401)
			writeJSON(w, 401, map[string]string{"error": err.Error()})
			return nil
		}
		u := &store.User{Name: req.Name, Display: req.Display}
		if err := validName(u.Name); err != nil {
			return err
		}
		if p := auth.PasswordProblem(req.Password, req.Name); p != "" {
			return errors.New(p)
		}
		if err := a.st.ClaimServer(u, auth.HashPassword(req.Password)); err != nil {
			if errors.Is(err, store.ErrConflict) {
				return conflict("this server already has an admin: sign in instead")
			}
			return err
		}
		a.acc.known.Store(modeRequired)
		a.dropSetupCode()
		return a.newSession(w, r, u, req.Device, "auth.claim")
	})
	h("POST /api/v1/auth/login", auth.Public, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Name     string `json:"name"`
			Password string `json:"password"`
			TOTP     string `json:"totp"`
			Device   device `json:"device"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if a.mode() != modeRequired {
			return conflict("this server has no accounts yet: claim it first")
		}
		u := a.authenticate(w, r, req.Name, req.Password, req.TOTP, "auth.login")
		if u == nil {
			return nil
		}
		if a.restoreReview() && !u.Admin {
			writeJSON(w, 403, map[string]string{"error": "this server was restored from a backup: an admin has to review who may sign in first"})
			return nil
		}
		return a.newSession(w, r, u, req.Device, "auth.login")
	})
	// An invitation (a new account) or a password reset code.
	h("POST /api/v1/auth/accept", auth.Public, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Code     string `json:"code"`
			Name     string `json:"name"`
			Display  string `json:"display"`
			Password string `json:"password"`
			Device   device `json:"device"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if wait := a.acc.lim.wait("#invite"); wait > 0 {
			writeSlowDown(w, &slowDown{wait})
			return nil
		}
		hash := auth.HashToken(strings.TrimSpace(req.Code))
		reset := a.st.ResetFor(hash)
		name := req.Name
		if reset != "" {
			if u, err := a.st.User(reset); err == nil {
				name = u.Name
			}
		} else if err := validName(name); err != nil {
			return err
		}
		if p := auth.PasswordProblem(req.Password, name); p != "" {
			return errors.New(p)
		}
		u, err := a.st.AcceptInvite(hash, &store.User{Name: req.Name, Display: req.Display}, auth.HashPassword(req.Password))
		if errors.Is(err, store.ErrNotFound) {
			a.acc.lim.fail("#invite")
			writeJSON(w, 401, map[string]string{"error": "that code isn't valid (it may have been used, or run out): ask an admin for a new one"})
			return nil
		}
		if err != nil {
			return err
		}
		a.acc.lim.ok("#invite")
		if reset != "" { // a new password: sign in with it (and the second factor, if any)
			a.authEvent(r, "auth.password_reset", u, u.Name, 200)
			writeJSON(w, 200, map[string]any{"ok": true, "name": u.Name})
			return nil
		}
		return a.newSession(w, r, u, req.Device, "auth.accept")
	})
	h("POST /api/v1/auth/logout", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		p := auth.From(r.Context())
		if p.SessionID == "" {
			return ok(w, nil) // (the legacy caller has nothing to end)
		}
		err := a.st.DeleteSession(p.UserID, p.SessionID)
		if errors.Is(err, store.ErrNotFound) {
			err = nil
		}
		return ok(w, err)
	})
	// Proving it's you again, for the operations that hand over the server (Reauth).
	h("POST /api/v1/auth/reauth", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Password string `json:"password"`
			TOTP     string `json:"totp"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		p := auth.From(r.Context())
		if p.SetupCode {
			return conflict("this server has no accounts yet")
		}
		if u := a.authenticate(w, r, p.Name, req.Password, req.TOTP, "auth.reauth"); u == nil {
			return nil
		}
		at, err := a.st.MarkReauth(p.SessionID)
		if err != nil {
			return err
		}
		a.authEvent(r, "auth.reauth", &store.User{ID: p.UserID, Name: p.Name}, "", 200)
		writeJSON(w, 200, map[string]any{"reauth_until": at + auth.ReauthWindow.Milliseconds()})
		return nil
	})

	// ---------- my account ----------

	me := func(r *http.Request) (*auth.Principal, *store.User, error) {
		p := auth.From(r.Context())
		if p.SetupCode {
			return nil, nil, conflict("this server has no accounts yet: claim it first")
		}
		u, err := a.st.User(p.UserID)
		return p, u, err
	}
	h("GET /api/v1/me/sessions", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		p, _, err := me(r)
		if err != nil {
			return err
		}
		l, err := a.st.Sessions(p.UserID)
		if err != nil {
			return err
		}
		for i := range l {
			l[i].Current = l[i].ID == p.SessionID
		}
		writeJSON(w, 200, l)
		return nil
	})
	h("DELETE /api/v1/me/sessions/{sid}", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		p, _, err := me(r)
		if err != nil {
			return err
		}
		return ok(w, a.st.DeleteSession(p.UserID, r.PathValue("sid")))
	})
	h("PUT /api/v1/me/password", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Old string `json:"old"`
			New string `json:"new"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		p, u, err := me(r)
		if err != nil {
			return err
		}
		if pr := auth.PasswordProblem(req.New, u.Name); pr != "" {
			return errors.New(pr)
		}
		key := "u:" + strings.ToLower(u.Name)
		if wait := a.acc.lim.wait(key); wait > 0 {
			writeSlowDown(w, &slowDown{wait})
			return nil
		}
		if !auth.CheckPassword(u.Password(), req.Old) {
			a.acc.lim.fail(key)
			writeJSON(w, 401, map[string]string{"error": "your current password isn't right"})
			return nil
		}
		a.acc.lim.ok(key)
		if err := a.st.SetPassword(u.ID, auth.HashPassword(req.New), p.SessionID); err != nil {
			return err
		}
		a.authEvent(r, "auth.password_changed", u, "", 200)
		return ok(w, nil)
	})
	// Setting up a second factor: the server makes the secret, the app shows it as a QR code,
	// and it's kept once a code from the authenticator app proves it was scanned.
	h("POST /api/v1/me/totp/start", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		_, u, err := me(r)
		if err != nil {
			return err
		}
		if u.TOTP {
			return conflict("a second factor is already set up: remove it first to set up a new one")
		}
		secret := auth.NewTOTPSecret()
		a.acc.mu.Lock()
		if a.acc.totp == nil {
			a.acc.totp = map[string]pendingTOTP{}
		}
		a.acc.totp[u.ID] = pendingTOTP{secret, time.Now().Add(totpSetup)}
		a.acc.mu.Unlock()
		writeJSON(w, 200, map[string]any{"secret": secret, "uri": auth.TOTPURI(secret, u.Name, totpIssuer)})
		return nil
	})
	h("POST /api/v1/me/totp", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Code string `json:"code"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		_, u, err := me(r)
		if err != nil {
			return err
		}
		a.acc.mu.Lock()
		pend, found := a.acc.totp[u.ID]
		a.acc.mu.Unlock()
		if !found || time.Now().After(pend.exp) {
			return errors.New("start again: the code to scan ran out")
		}
		step, good := auth.CheckTOTP(pend.secret, req.Code, time.Now(), 0)
		if !good {
			return errors.New("that code didn't work: check the time on your phone and use the newest code")
		}
		if err := a.st.SetTOTP(u.ID, pend.secret, step); err != nil {
			return err
		}
		a.acc.mu.Lock()
		delete(a.acc.totp, u.ID)
		a.acc.mu.Unlock()
		a.authEvent(r, "auth.totp_added", u, "", 200)
		return ok(w, nil)
	})
	h("DELETE /api/v1/me/totp", auth.SignedIn.Account().Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		_, u, err := me(r)
		if err != nil {
			return err
		}
		if err := a.st.SetTOTP(u.ID, "", 0); err != nil {
			return err
		}
		a.authEvent(r, "auth.totp_removed", u, "", 200)
		return ok(w, nil)
	})
	h("GET /api/v1/me/tokens", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		p, _, err := me(r)
		if err != nil {
			return err
		}
		l, err := a.st.AccessTokens(p.UserID)
		if err != nil {
			return err
		}
		writeJSON(w, 200, l)
		return nil
	})
	h("POST /api/v1/me/tokens", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Name     string `json:"name"`
			Days     int    `json:"days"`
			ReadOnly bool   `json:"read_only"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		p, _, err := me(r)
		if err != nil {
			return err
		}
		maxDays := a.st.SessionLimits().TokenDays
		if req.Days < 1 || req.Days > maxDays {
			return errors.New("a token needs an expiry of 1 to " + itoa(maxDays) + " days")
		}
		if strings.TrimSpace(req.Name) == "" {
			return errors.New("name the token after what will use it")
		}
		tok, hash := auth.NewToken(auth.TokenPrefix)
		t := &store.AccessToken{UserID: p.UserID, Name: req.Name, ReadOnly: req.ReadOnly, Expires: time.Now().Add(time.Duration(req.Days) * 24 * time.Hour).UnixMilli()}
		if err := a.st.CreateAccessToken(t, hash); err != nil {
			return err
		}
		a.authEvent(r, "auth.token_created", &store.User{ID: p.UserID, Name: p.Name}, t.Name, 200)
		writeJSON(w, 200, map[string]any{"token": tok, "info": t})
		return nil
	})
	h("DELETE /api/v1/me/tokens/{tid}", auth.SignedIn.Account(), func(w http.ResponseWriter, r *http.Request) error {
		p, _, err := me(r)
		if err != nil {
			return err
		}
		return ok(w, a.st.DeleteAccessToken(p.UserID, r.PathValue("tid")))
	})

	// ---------- people (admins) ----------

	h("GET /api/v1/users", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		l, err := a.st.Users()
		if err != nil {
			return err
		}
		out := make([]map[string]any, len(l))
		for i := range l {
			out[i] = a.userView(&l[i])
		}
		writeJSON(w, 200, out)
		return nil
	})
	h("GET /api/v1/users/invites", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		l, err := a.st.Invites()
		if err != nil {
			return err
		}
		writeJSON(w, 200, l)
		return nil
	})
	h("POST /api/v1/users/invites", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Display string `json:"display"`
			Admin   bool   `json:"admin"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if a.mode() != modeRequired {
			return conflict("turn on accounts first: claim this server, then invite people")
		}
		code, hash := auth.NewToken(auth.InvitePrefix)
		in := &store.Invite{Admin: req.Admin, Display: req.Display, CreatedBy: auth.From(r.Context()).UserID, Expires: time.Now().Add(inviteLife).UnixMilli()}
		if err := a.st.CreateInvite(in, hash); err != nil {
			return err
		}
		writeJSON(w, 200, map[string]any{"code": code, "invite": in})
		return nil
	})
	h("DELETE /api/v1/users/invites/{iid}", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.st.DeleteInvite(r.PathValue("iid")))
	})
	h("PATCH /api/v1/users/{uid}", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		var c store.UserChange
		if err := decode(r, &c); err != nil {
			return err
		}
		u, err := a.st.UpdateUser(r.PathValue("uid"), c)
		if err != nil {
			return userErr(err)
		}
		writeJSON(w, 200, a.userView(u))
		return nil
	})
	h("DELETE /api/v1/users/{uid}", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, userErr(a.st.DeleteUser(r.PathValue("uid"))))
	})
	// A one-time code to set a new password with (Sign in → Use a reset code).
	h("POST /api/v1/users/{uid}/reset-password", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		u, err := a.st.User(r.PathValue("uid"))
		if err != nil {
			return err
		}
		code, hash := auth.NewToken(auth.InvitePrefix)
		in := &store.Invite{UserID: u.ID, CreatedBy: auth.From(r.Context()).UserID, Expires: time.Now().Add(resetLife).UnixMilli()}
		if err := a.st.CreateInvite(in, hash); err != nil {
			return err
		}
		writeJSON(w, 200, map[string]any{"code": code, "expires": in.Expires})
		return nil
	})
	h("POST /api/v1/users/{uid}/reset-totp", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.st.SetTOTP(r.PathValue("uid"), "", 0))
	})
	h("GET /api/v1/settings/sessions", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		writeJSON(w, 200, a.st.SessionLimits())
		return nil
	})
	h("PUT /api/v1/settings/sessions", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		var l store.SessionLimits
		if err := decode(r, &l); err != nil {
			return err
		}
		switch {
		case l.DesktopDays < 1 || l.DesktopDays > 90:
			return errors.New("desktop_days: 1 to 90")
		case l.PhoneDays < 1 || l.PhoneDays > 90 || l.PhoneMaxDays < l.PhoneDays || l.PhoneMaxDays > 365:
			return errors.New("phone_days: 1 to 90, and phone_max_days from phone_days to 365")
		case l.RelockMinutes < 0 || l.RelockMinutes > 24*60:
			return errors.New("relock_minutes: 0 to 1440")
		case l.TokenDays < 1 || l.TokenDays > 365:
			return errors.New("token_days: 1 to 365")
		}
		return ok(w, a.st.SetSessionLimits(l))
	})
	// After a restore: who and what came back with the backup, until an admin confirms.
	h("GET /api/v1/auth/restore-review", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		users, err := a.st.Users()
		if err != nil {
			return err
		}
		machines, err := a.st.Machines()
		if err != nil {
			return err
		}
		writeJSON(w, 200, map[string]any{"pending": a.restoreReview(), "users": users, "machines": machines})
		return nil
	})
	h("POST /api/v1/auth/restore-review/done", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.st.SetSetting("restore_review", ""))
	})
}

// userErr reads the last-admin refusal as a conflict.
func userErr(err error) error {
	if errors.Is(err, store.ErrLastAdmin) {
		return conflict(err.Error())
	}
	return err
}

// validName: what people sign in with: letters, digits and . _ - @, 2 to 64 of them.
func validName(n string) error {
	n = strings.TrimSpace(n)
	if len(n) < 2 || len(n) > 64 {
		return errors.New("a name to sign in with needs 2 to 64 characters")
	}
	for _, c := range n {
		if !(c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || strings.ContainsRune("._-@", c)) {
			return errors.New("a name to sign in with may use letters, digits and . _ - @")
		}
	}
	return nil
}
