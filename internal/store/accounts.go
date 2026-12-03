package store

import (
	"database/sql"
	"encoding/json"
	"errors"
	"strings"
	"time"
)

// ---------- accounts: people, their sessions, tokens and invitations ----------

// Passwords are Argon2id hashes (internal/auth); TOTP secrets are sealed like the other
// credentials. Sessions, personal tokens and invitations are stored as SHA-256 hashes of
// the token only: nothing here signs anyone in.

const accountsSchema = `
CREATE TABLE IF NOT EXISTS users(
  id TEXT PRIMARY KEY, name TEXT NOT NULL UNIQUE COLLATE NOCASE, display TEXT NOT NULL DEFAULT '',
  password TEXT NOT NULL DEFAULT '', admin INTEGER NOT NULL DEFAULT 0, disabled INTEGER NOT NULL DEFAULT 0,
  totp TEXT NOT NULL DEFAULT '', totp_step INTEGER NOT NULL DEFAULT 0,
  created INTEGER NOT NULL, last_seen INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS sessions(
  id TEXT PRIMARY KEY, hash TEXT NOT NULL UNIQUE, user_id TEXT NOT NULL, kind TEXT NOT NULL, device TEXT NOT NULL DEFAULT '',
  created INTEGER NOT NULL, expires INTEGER NOT NULL, last_used INTEGER NOT NULL DEFAULT 0, reauth_at INTEGER NOT NULL DEFAULT 0);
CREATE INDEX IF NOT EXISTS sessions_user ON sessions(user_id);
CREATE TABLE IF NOT EXISTS access_tokens(
  id TEXT PRIMARY KEY, hash TEXT NOT NULL UNIQUE, user_id TEXT NOT NULL, name TEXT NOT NULL,
  read_only INTEGER NOT NULL DEFAULT 0, created INTEGER NOT NULL, expires INTEGER NOT NULL, last_used INTEGER NOT NULL DEFAULT 0);
CREATE INDEX IF NOT EXISTS access_tokens_user ON access_tokens(user_id);
CREATE TABLE IF NOT EXISTS invites(
  id TEXT PRIMARY KEY, hash TEXT NOT NULL UNIQUE, admin INTEGER NOT NULL DEFAULT 0, display TEXT NOT NULL DEFAULT '',
  user_id TEXT NOT NULL DEFAULT '', created_by TEXT NOT NULL DEFAULT '', created INTEGER NOT NULL, expires INTEGER NOT NULL);
`

// ErrLastAdmin: the change would leave no active admin.
var ErrLastAdmin = errors.New("this is the last active admin: make someone else an admin first")

// ErrUserTaken: someone already signs in with that name. It reads as a conflict (409).
type errUserTaken struct{}

func (errUserTaken) Error() string     { return "someone already signs in with that name" }
func (errUserTaken) Is(err error) bool { return err == ErrConflict }

var ErrUserTaken error = errUserTaken{}

// User is a person who signs in. Password and TOTP stay inside the store.
type User struct {
	ID       string `json:"id"`
	Name     string `json:"name"` // what they sign in with
	Display  string `json:"display"`
	Admin    bool   `json:"admin"`
	Disabled bool   `json:"disabled"`
	TOTP     bool   `json:"totp"` // a second factor is set up
	Created  int64  `json:"created"`
	LastSeen int64  `json:"last_seen"`

	password string
}

// Password is the user's stored hash ("" when none).
func (u *User) Password() string { return u.password }

const userCols = `id,name,display,password,admin,disabled,totp!='',created,last_seen`

func scanUser(sc interface{ Scan(...any) error }) (*User, error) {
	var u User
	var admin, disabled, totp int
	err := sc.Scan(&u.ID, &u.Name, &u.Display, &u.password, &admin, &disabled, &totp, &u.Created, &u.LastSeen)
	if errors.Is(err, sql.ErrNoRows) {
		return nil, ErrNotFound
	}
	if err != nil {
		return nil, err
	}
	u.Admin, u.Disabled, u.TOTP = admin == 1, disabled == 1, totp == 1
	return &u, nil
}

// HasUsers says whether anyone has an account.
func (s *Store) HasUsers() bool {
	var one int
	return s.db.QueryRow(`SELECT 1 FROM users LIMIT 1`).Scan(&one) == nil
}

// HasData says whether the server holds anything people made: a server like that, without
// accounts, was upgraded from before them.
func (s *Store) HasData() bool {
	var one int
	return s.db.QueryRow(`SELECT 1 FROM projects UNION ALL SELECT 1 FROM providers UNION ALL SELECT 1 FROM threads LIMIT 1`).Scan(&one) == nil
}

// CreateUser adds a user with a password hash (internal/auth).
func (s *Store) CreateUser(u *User, passwordHash string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	return createUser(s.db, u, passwordHash)
}

func createUser(x execer, u *User, passwordHash string) error {
	u.ID, u.Created = NewID("us_"), now()
	u.Name = strings.TrimSpace(u.Name)
	_, err := x.Exec(`INSERT INTO users(id,name,display,password,admin,created) VALUES(?,?,?,?,?,?)`,
		u.ID, u.Name, strings.TrimSpace(u.Display), passwordHash, b2i(u.Admin), u.Created)
	if err != nil && strings.Contains(err.Error(), "UNIQUE") {
		return ErrUserTaken
	}
	u.password = passwordHash
	return err
}

func (s *Store) User(id string) (*User, error) {
	return scanUser(s.db.QueryRow(`SELECT `+userCols+` FROM users WHERE id=?`, id))
}

func (s *Store) UserByName(name string) (*User, error) {
	return scanUser(s.db.QueryRow(`SELECT `+userCols+` FROM users WHERE name=?`, strings.TrimSpace(name)))
}

// Users lists everyone, admins first, then by name.
func (s *Store) Users() ([]User, error) {
	rows, err := s.db.Query(`SELECT ` + userCols + ` FROM users ORDER BY admin DESC, name COLLATE NOCASE`)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []User{}
	for rows.Next() {
		u, err := scanUser(rows)
		if err != nil {
			return nil, err
		}
		out = append(out, *u)
	}
	return out, rows.Err()
}

// otherActiveAdmin says whether an active admin other than id exists.
func otherActiveAdmin(q querier, id string) bool {
	var one int
	return q.QueryRow(`SELECT 1 FROM users WHERE admin=1 AND disabled=0 AND id!=? LIMIT 1`, id).Scan(&one) == nil
}

// UserChange is what an admin changes about someone; nil fields stay.
type UserChange struct {
	Admin    *bool   `json:"admin"`
	Disabled *bool   `json:"disabled"`
	Display  *string `json:"display"`
}

// UpdateUser applies a change. The last active admin can't lose admin or be disabled.
// Disabling someone ends their sessions and tokens.
func (s *Store) UpdateUser(id string, c UserChange) (*User, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.Begin()
	if err != nil {
		return nil, err
	}
	defer tx.Rollback()
	u, err := scanUser(tx.QueryRow(`SELECT `+userCols+` FROM users WHERE id=?`, id))
	if err != nil {
		return nil, err
	}
	losesAdmin := u.Admin && !u.Disabled && (c.Admin != nil && !*c.Admin || c.Disabled != nil && *c.Disabled)
	if losesAdmin && !otherActiveAdmin(tx, id) {
		return nil, ErrLastAdmin
	}
	if c.Admin != nil {
		u.Admin = *c.Admin
	}
	if c.Disabled != nil {
		u.Disabled = *c.Disabled
	}
	if c.Display != nil {
		u.Display = strings.TrimSpace(*c.Display)
	}
	if _, err := tx.Exec(`UPDATE users SET admin=?, disabled=?, display=? WHERE id=?`, b2i(u.Admin), b2i(u.Disabled), u.Display, id); err != nil {
		return nil, err
	}
	if u.Disabled {
		if err := revokeUser(tx, id, ""); err != nil {
			return nil, err
		}
	}
	return u, tx.Commit()
}

// DeleteUser removes someone with their sessions, tokens and pending password resets. The
// last active admin can't be deleted. What they did stays, under their id.
func (s *Store) DeleteUser(id string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.Begin()
	if err != nil {
		return err
	}
	defer tx.Rollback()
	u, err := scanUser(tx.QueryRow(`SELECT `+userCols+` FROM users WHERE id=?`, id))
	if err != nil {
		return err
	}
	if u.Admin && !u.Disabled && !otherActiveAdmin(tx, id) {
		return ErrLastAdmin
	}
	if err := revokeUser(tx, id, ""); err != nil {
		return err
	}
	if _, err := tx.Exec(`DELETE FROM invites WHERE user_id=?`, id); err != nil {
		return err
	}
	if _, err := tx.Exec(`DELETE FROM project_members WHERE user_id=?`, id); err != nil {
		return err
	}
	if _, err := tx.Exec(`DELETE FROM budgets WHERE scope='user' AND target=?`, id); err != nil {
		return err
	}
	if _, err := tx.Exec(`DELETE FROM user_sso WHERE user_id=?`, id); err != nil {
		return err
	}
	membersRev.Add(1)
	if _, err := tx.Exec(`DELETE FROM users WHERE id=?`, id); err != nil {
		return err
	}
	return tx.Commit()
}

// revokeUser ends a user's sessions (but keep) and personal tokens.
func revokeUser(x execer, id, keep string) error {
	if _, err := x.Exec(`DELETE FROM sessions WHERE user_id=? AND id!=?`, id, keep); err != nil {
		return err
	}
	_, err := x.Exec(`DELETE FROM access_tokens WHERE user_id=?`, id)
	return err
}

// SetPassword stores a new password hash and ends the user's other sessions (keep stays: the
// one that changed it). Personal tokens stay: they were made on purpose, with an expiry.
func (s *Store) SetPassword(id, hash, keep string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.Begin()
	if err != nil {
		return err
	}
	defer tx.Rollback()
	res, err := tx.Exec(`UPDATE users SET password=? WHERE id=?`, hash, id)
	if err != nil {
		return err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		return ErrNotFound
	}
	if _, err := tx.Exec(`DELETE FROM sessions WHERE user_id=? AND id!=?`, id, keep); err != nil {
		return err
	}
	return tx.Commit()
}

// SetTOTP stores a user's TOTP secret ("" removes it) and the step of the code that proved it.
func (s *Store) SetTOTP(id, secret string, step int64) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.Exec(`UPDATE users SET totp=?, totp_step=? WHERE id=?`, s.seal("users.totp/"+id, secret), step, id)
	if err != nil {
		return err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		return ErrNotFound
	}
	return nil
}

// TOTP is a user's TOTP secret ("" when none) and the step of the last code they used.
func (s *Store) TOTP(id string) (secret string, last int64, err error) {
	var sealed string
	if err := s.db.QueryRow(`SELECT totp, totp_step FROM users WHERE id=?`, id).Scan(&sealed, &last); err != nil {
		if errors.Is(err, sql.ErrNoRows) {
			return "", 0, ErrNotFound
		}
		return "", 0, err
	}
	secret, err = s.unseal("users.totp/"+id, sealed)
	return secret, last, err
}

// UseTOTPStep records that a code of this step was used; false when it (or a later one)
// already was, so a code can't be replayed.
func (s *Store) UseTOTPStep(id string, step int64) bool {
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.Exec(`UPDATE users SET totp_step=? WHERE id=? AND totp_step<?`, step, id, step)
	if err != nil {
		return false
	}
	n, _ := res.RowsAffected()
	return n == 1
}

// ---------- sessions ----------

// Session kinds, which decide how long one lasts (SessionLimits).
const (
	SessionDesktop = "desktop"
	SessionPhone   = "phone"
	SessionCLI     = "cli"
)

type Session struct {
	ID       string `json:"id"`
	UserID   string `json:"-"`
	Kind     string `json:"kind"`
	Device   string `json:"device"`
	Created  int64  `json:"created"`
	Expires  int64  `json:"expires"`
	LastUsed int64  `json:"last_used"`
	ReauthAt int64  `json:"-"`
	Current  bool   `json:"current,omitempty"`
	cap      int64  // absolute end past any renewal (0: none)
}

// SessionLimits are the admin's settings for how long sign-ins last.
type SessionLimits struct {
	DesktopDays   int `json:"desktop_days"`   // absolute
	PhoneDays     int `json:"phone_days"`     // since last use
	PhoneMaxDays  int `json:"phone_max_days"` // absolute, however often it's used
	RelockMinutes int `json:"relock_minutes"` // the phone asks for biometrics again after this long away
	TokenDays     int `json:"token_days"`     // the longest a personal token may last
}

var DefaultSessionLimits = SessionLimits{DesktopDays: 14, PhoneDays: 30, PhoneMaxDays: 90, RelockMinutes: 5, TokenDays: 90}

func (s *Store) SessionLimits() SessionLimits {
	l := DefaultSessionLimits
	if v := s.Setting("session_limits"); v != "" {
		_ = json.Unmarshal([]byte(v), &l)
	}
	return l
}

func (s *Store) SetSessionLimits(l SessionLimits) error {
	b, _ := json.Marshal(l)
	return s.SetSetting("session_limits", string(b))
}

const day = int64(24 * time.Hour / time.Millisecond)

// CreateSession signs a user in on a device. The token is returned once; only its hash is kept.
func (s *Store) CreateSession(userID, kind, device, tokenHash string) (*Session, error) {
	l := s.SessionLimits()
	t := now()
	x := &Session{ID: NewID("se_"), UserID: userID, Kind: kind, Device: strings.TrimSpace(device), Created: t, LastUsed: t}
	switch kind {
	case SessionPhone:
		x.Expires = t + int64(l.PhoneDays)*day
	default:
		x.Expires = t + int64(l.DesktopDays)*day
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if _, err := s.db.Exec(`INSERT INTO sessions(id,hash,user_id,kind,device,created,expires,last_used) VALUES(?,?,?,?,?,?,?,?)`,
		x.ID, tokenHash, userID, x.Kind, x.Device, x.Created, x.Expires, x.LastUsed); err != nil {
		return nil, err
	}
	_, _ = s.db.Exec(`UPDATE users SET last_seen=? WHERE id=?`, t, userID)
	return x, nil
}

// touchEvery: how stale last_used may get before a request writes it again.
const touchEvery = int64(time.Minute / time.Millisecond)

// SessionByToken finds a live session by its token's hash, with its user; ErrNotFound when
// there's none, it expired, or its user is disabled. A phone session's expiry moves on with
// use, up to its absolute limit.
func (s *Store) SessionByToken(hash string) (*Session, *User, error) {
	var x Session
	err := s.db.QueryRow(`SELECT id,user_id,kind,device,created,expires,last_used,reauth_at,cap FROM sessions WHERE hash=?`, hash).
		Scan(&x.ID, &x.UserID, &x.Kind, &x.Device, &x.Created, &x.Expires, &x.LastUsed, &x.ReauthAt, &x.cap)
	if errors.Is(err, sql.ErrNoRows) {
		return nil, nil, ErrNotFound
	}
	if err != nil {
		return nil, nil, err
	}
	t := now()
	if t >= x.Expires || (x.cap > 0 && t >= x.cap) {
		return nil, nil, ErrNotFound
	}
	u, err := s.User(x.UserID)
	if err != nil {
		return nil, nil, err
	}
	if u.Disabled {
		return nil, nil, ErrNotFound
	}
	if t-x.LastUsed > touchEvery {
		x.LastUsed = t
		if x.Kind == SessionPhone {
			l := s.SessionLimits()
			x.Expires = min(t+int64(l.PhoneDays)*day, x.Created+int64(l.PhoneMaxDays)*day)
			if x.cap > 0 {
				x.Expires = min(x.Expires, x.cap)
			}
		}
		s.mu.Lock()
		_, _ = s.db.Exec(`UPDATE sessions SET last_used=?, expires=? WHERE id=?`, x.LastUsed, x.Expires, x.ID)
		_, _ = s.db.Exec(`UPDATE users SET last_seen=? WHERE id=?`, t, x.UserID)
		s.mu.Unlock()
	}
	return &x, u, nil
}

// Sessions lists a user's live sessions, newest first.
func (s *Store) Sessions(userID string) ([]Session, error) {
	rows, err := s.db.Query(`SELECT id,kind,device,created,expires,last_used FROM sessions WHERE user_id=? AND expires>? ORDER BY created DESC`, userID, now())
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []Session{}
	for rows.Next() {
		var x Session
		if err := rows.Scan(&x.ID, &x.Kind, &x.Device, &x.Created, &x.Expires, &x.LastUsed); err != nil {
			return nil, err
		}
		out = append(out, x)
	}
	return out, rows.Err()
}

// DeleteSession ends one of a user's sessions.
func (s *Store) DeleteSession(userID, id string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.Exec(`DELETE FROM sessions WHERE id=? AND user_id=?`, id, userID)
	if err != nil {
		return err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		return ErrNotFound
	}
	return nil
}

// MarkReauth records that the session's user just proved who they are again.
func (s *Store) MarkReauth(id string) (int64, error) {
	t := now()
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.Exec(`UPDATE sessions SET reauth_at=? WHERE id=?`, t, id)
	return t, err
}

// ---------- personal access tokens ----------

type AccessToken struct {
	ID       string `json:"id"`
	UserID   string `json:"-"`
	Name     string `json:"name"`
	ReadOnly bool   `json:"read_only"`
	Created  int64  `json:"created"`
	Expires  int64  `json:"expires"`
	LastUsed int64  `json:"last_used"`
}

func (s *Store) CreateAccessToken(t *AccessToken, hash string) error {
	t.ID, t.Created = NewID("at_"), now()
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.Exec(`INSERT INTO access_tokens(id,hash,user_id,name,read_only,created,expires) VALUES(?,?,?,?,?,?,?)`,
		t.ID, hash, t.UserID, strings.TrimSpace(t.Name), b2i(t.ReadOnly), t.Created, t.Expires)
	return err
}

// AccessTokenByHash finds a live token with its user (ErrNotFound when expired, gone or
// the user is disabled).
func (s *Store) AccessTokenByHash(hash string) (*AccessToken, *User, error) {
	var t AccessToken
	var ro int
	err := s.db.QueryRow(`SELECT id,user_id,name,read_only,created,expires,last_used FROM access_tokens WHERE hash=?`, hash).
		Scan(&t.ID, &t.UserID, &t.Name, &ro, &t.Created, &t.Expires, &t.LastUsed)
	if errors.Is(err, sql.ErrNoRows) {
		return nil, nil, ErrNotFound
	}
	if err != nil {
		return nil, nil, err
	}
	t.ReadOnly = ro == 1
	n := now()
	if n >= t.Expires {
		return nil, nil, ErrNotFound
	}
	u, err := s.User(t.UserID)
	if err != nil {
		return nil, nil, err
	}
	if u.Disabled {
		return nil, nil, ErrNotFound
	}
	if n-t.LastUsed > touchEvery {
		s.mu.Lock()
		_, _ = s.db.Exec(`UPDATE access_tokens SET last_used=? WHERE id=?`, n, t.ID)
		s.mu.Unlock()
	}
	return &t, u, nil
}

func (s *Store) AccessTokens(userID string) ([]AccessToken, error) {
	rows, err := s.db.Query(`SELECT id,name,read_only,created,expires,last_used FROM access_tokens WHERE user_id=? ORDER BY created DESC`, userID)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []AccessToken{}
	for rows.Next() {
		var t AccessToken
		var ro int
		if err := rows.Scan(&t.ID, &t.Name, &ro, &t.Created, &t.Expires, &t.LastUsed); err != nil {
			return nil, err
		}
		t.ReadOnly = ro == 1
		out = append(out, t)
	}
	return out, rows.Err()
}

func (s *Store) DeleteAccessToken(userID, id string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.Exec(`DELETE FROM access_tokens WHERE id=? AND user_id=?`, id, userID)
	if err != nil {
		return err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		return ErrNotFound
	}
	return nil
}

// ---------- invitations and password resets ----------

// Invite lets someone create an account (UserID empty), or set a new password for an
// existing one (UserID set): single use, until it expires.
type Invite struct {
	ID        string `json:"id"`
	Admin     bool   `json:"admin"`
	Display   string `json:"display"`
	UserID    string `json:"user_id,omitempty"`
	CreatedBy string `json:"created_by"`
	Created   int64  `json:"created"`
	Expires   int64  `json:"expires"`
}

func (s *Store) CreateInvite(in *Invite, hash string) error {
	in.ID, in.Created = NewID("iv_"), now()
	s.mu.Lock()
	defer s.mu.Unlock()
	if in.UserID != "" { // one reset at a time
		if _, err := s.db.Exec(`DELETE FROM invites WHERE user_id=?`, in.UserID); err != nil {
			return err
		}
	}
	_, err := s.db.Exec(`INSERT INTO invites(id,hash,admin,display,user_id,created_by,created,expires) VALUES(?,?,?,?,?,?,?,?)`,
		in.ID, hash, b2i(in.Admin), strings.TrimSpace(in.Display), in.UserID, in.CreatedBy, in.Created, in.Expires)
	return err
}

// Invites lists pending invitations (not password resets).
func (s *Store) Invites() ([]Invite, error) {
	rows, err := s.db.Query(`SELECT id,admin,display,user_id,created_by,created,expires FROM invites WHERE user_id='' AND expires>? ORDER BY created DESC`, now())
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []Invite{}
	for rows.Next() {
		var in Invite
		var admin int
		if err := rows.Scan(&in.ID, &admin, &in.Display, &in.UserID, &in.CreatedBy, &in.Created, &in.Expires); err != nil {
			return nil, err
		}
		in.Admin = admin == 1
		out = append(out, in)
	}
	return out, rows.Err()
}

func (s *Store) DeleteInvite(id string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.Exec(`DELETE FROM invites WHERE id=?`, id)
	if err != nil {
		return err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		return ErrNotFound
	}
	return nil
}

// AcceptInvite uses an invitation: it creates the account (or, for a reset, sets the
// password and ends the user's sessions) and removes the invitation, all at once.
// ErrNotFound when the code is unknown, used or expired.
func (s *Store) AcceptInvite(hash string, u *User, passwordHash string) (*User, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.Begin()
	if err != nil {
		return nil, err
	}
	defer tx.Rollback()
	var in Invite
	var admin int
	err = tx.QueryRow(`SELECT id,admin,display,user_id,expires FROM invites WHERE hash=?`, hash).Scan(&in.ID, &admin, &in.Display, &in.UserID, &in.Expires)
	if errors.Is(err, sql.ErrNoRows) || err == nil && now() >= in.Expires {
		return nil, ErrNotFound
	}
	if err != nil {
		return nil, err
	}
	if _, err := tx.Exec(`DELETE FROM invites WHERE id=?`, in.ID); err != nil {
		return nil, err
	}
	if in.UserID != "" {
		if _, err := tx.Exec(`UPDATE users SET password=? WHERE id=?`, passwordHash, in.UserID); err != nil {
			return nil, err
		}
		if err := revokeUser(tx, in.UserID, ""); err != nil {
			return nil, err
		}
		got, err := scanUser(tx.QueryRow(`SELECT `+userCols+` FROM users WHERE id=?`, in.UserID))
		if err != nil {
			return nil, err
		}
		return got, tx.Commit()
	}
	u.Admin = admin == 1
	if u.Display == "" {
		u.Display = in.Display
	}
	if err := createUser(tx, u, passwordHash); err != nil {
		return nil, err
	}
	return u, tx.Commit()
}

// ResetFor says which user a pending reset code is for ("" when the code is an invitation
// or unknown), without using it.
func (s *Store) ResetFor(hash string) string {
	var id string
	_ = s.db.QueryRow(`SELECT user_id FROM invites WHERE hash=? AND expires>?`, hash, now()).Scan(&id)
	return id
}

// ---------- claiming the server, and a restore ----------

// ClaimServer creates the first admin, when there is no one yet; ErrConflict when someone
// claimed it first.
func (s *Store) ClaimServer(u *User, passwordHash string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.Begin()
	if err != nil {
		return err
	}
	defer tx.Rollback()
	var one int
	if tx.QueryRow(`SELECT 1 FROM users LIMIT 1`).Scan(&one) == nil {
		return ErrConflict
	}
	u.Admin = true
	if err := createUser(tx, u, passwordHash); err != nil {
		return err
	}
	if _, err := tx.Exec(`INSERT INTO settings(key,value) VALUES('auth_mode','required') ON CONFLICT(key) DO UPDATE SET value='required'`); err != nil {
		return err
	}
	// what was there before accounts runs for the admin who claimed the server
	if _, err := tx.Exec(`UPDATE schedules SET owner_id=? WHERE owner_id=''`, u.ID); err != nil {
		return err
	}
	return tx.Commit()
}

// PruneCredentials removes expired sessions, tokens and invitations.
func (s *Store) PruneCredentials() error {
	s.mu.Lock()
	defer s.mu.Unlock()
	t := now()
	for _, q := range []string{`DELETE FROM sessions WHERE expires<=?`, `DELETE FROM access_tokens WHERE expires<=?`, `DELETE FROM invites WHERE expires<=?`} {
		if _, err := s.db.Exec(q, t); err != nil {
			return err
		}
	}
	return nil
}

// CapSession sets a session's absolute end, past any renewal (ms).
func (s *Store) CapSession(id string, until int64) error {
	_, err := s.db.Exec(`UPDATE sessions SET cap=?, expires=MIN(expires, ?) WHERE id=?`, until, until, id)
	return err
}
