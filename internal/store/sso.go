package store

import (
	"database/sql"
	"encoding/json"
	"errors"
	"slices"
	"strings"
)

// ---------- the identity provider, and the accounts linked to it ----------

// One OIDC identity provider per server (sso_config, one row). An account is linked to the
// IdP by issuer and subject (user_sso), never by email, so a renamed address doesn't move
// it. The IdP refresh token is sealed and used for the daily check; the client secret, when
// there is one, is sealed too.

const ssoSchema = `
CREATE TABLE IF NOT EXISTS sso_config(id INTEGER PRIMARY KEY CHECK(id=1), config TEXT NOT NULL, client_secret TEXT NOT NULL DEFAULT '');
CREATE TABLE IF NOT EXISTS user_sso(
  user_id TEXT PRIMARY KEY, subject TEXT NOT NULL UNIQUE, email TEXT NOT NULL DEFAULT '', refresh TEXT NOT NULL DEFAULT '',
  checked INTEGER NOT NULL DEFAULT 0, linked INTEGER NOT NULL);
`

// GroupRole: people in an IdP group get a role in a project.
type GroupRole struct {
	Group     string `json:"group"`
	ProjectID string `json:"project_id"`
	Role      string `json:"role"`
}

type SSOConfig struct {
	Enabled     bool        `json:"enabled"`
	Issuer      string      `json:"issuer"`
	ClientID    string      `json:"client_id"`
	Label       string      `json:"label"`        // the sign-in button: "Acme SSO"
	GroupsClaim string      `json:"groups_claim"` // "groups" when empty
	AdminGroups []string    `json:"admin_groups"` // people in these are admins (empty: admin is set by hand)
	Projects    []GroupRole `json:"projects"`
	LinkByEmail bool        `json:"link_by_email"` // first sign-in links to the account named by a verified email
	Recheck     bool        `json:"recheck"`       // check with the IdP daily; disable people it no longer knows
	TestedAt    int64       `json:"tested_at"`     // when a test sign-in last passed with these settings
	HasSecret   bool        `json:"has_secret"`
}

// SSO is the identity provider's settings and client secret (nil when none is set).
func (s *Store) SSO() (*SSOConfig, string, error) {
	var raw, sealed string
	err := s.db.QueryRow(`SELECT config, client_secret FROM sso_config WHERE id=1`).Scan(&raw, &sealed)
	if errors.Is(err, sql.ErrNoRows) {
		return nil, "", nil
	}
	if err != nil {
		return nil, "", err
	}
	var c SSOConfig
	if err := json.Unmarshal([]byte(raw), &c); err != nil {
		return nil, "", err
	}
	secret, err := s.unseal("sso_config.client_secret/1", sealed)
	if err != nil {
		return nil, "", err
	}
	c.HasSecret = secret != ""
	return &c, secret, nil
}

// SetSSO saves the settings; secret nil keeps the stored one.
func (s *Store) SetSSO(c SSOConfig, secret *string) error {
	for _, g := range c.Projects {
		if !ValidRole(g.Role) || g.Group == "" || g.ProjectID == "" {
			return errors.New("a group mapping is a group, a project and a role (viewer, member, maintainer)")
		}
	}
	c.HasSecret = false
	raw, _ := json.Marshal(c)
	s.mu.Lock()
	defer s.mu.Unlock()
	if secret == nil {
		_, err := s.db.Exec(`INSERT INTO sso_config(id,config) VALUES(1,?) ON CONFLICT(id) DO UPDATE SET config=excluded.config`, string(raw))
		return err
	}
	_, err := s.db.Exec(`INSERT INTO sso_config(id,config,client_secret) VALUES(1,?,?) ON CONFLICT(id) DO UPDATE SET config=excluded.config, client_secret=excluded.client_secret`,
		string(raw), s.seal("sso_config.client_secret/1", *secret))
	return err
}

// SSOLink is an account's link to the IdP.
type SSOLink struct {
	UserID  string `json:"user_id"`
	Subject string `json:"subject"`
	Email   string `json:"email"`
	Checked int64  `json:"checked"`
	Linked  int64  `json:"linked"`
	refresh string
}

func (l *SSOLink) Refresh() string { return l.refresh }

func (s *Store) scanLink(row interface{ Scan(...any) error }) (*SSOLink, error) {
	var l SSOLink
	var sealed string
	err := row.Scan(&l.UserID, &l.Subject, &l.Email, &sealed, &l.Checked, &l.Linked)
	if errors.Is(err, sql.ErrNoRows) {
		return nil, ErrNotFound
	}
	if err != nil {
		return nil, err
	}
	if l.refresh, err = s.unseal("user_sso.refresh/"+l.UserID, sealed); err != nil {
		return nil, err
	}
	return &l, nil
}

const linkCols = `user_id, subject, email, refresh, checked, linked`

// LinkBySubject is the account linked to an IdP identity.
func (s *Store) LinkBySubject(subject string) (*SSOLink, error) {
	return s.scanLink(s.db.QueryRow(`SELECT `+linkCols+` FROM user_sso WHERE subject=?`, subject))
}

// LinkOf is a user's link (ErrNotFound when they sign in locally only).
func (s *Store) LinkOf(userID string) (*SSOLink, error) {
	return s.scanLink(s.db.QueryRow(`SELECT `+linkCols+` FROM user_sso WHERE user_id=?`, userID))
}

// Links lists every linked account, for the daily check.
func (s *Store) Links() ([]SSOLink, error) {
	rows, err := s.db.Query(`SELECT ` + linkCols + ` FROM user_sso ORDER BY checked`)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	var out []SSOLink
	for rows.Next() {
		l, err := s.scanLink(rows)
		if err != nil {
			return nil, err
		}
		out = append(out, *l)
	}
	return out, rows.Err()
}

// Link links a user to an IdP identity (ErrConflict when that identity is another
// account's), keeping the refresh token for the daily check.
func (s *Store) Link(userID, subject, email, refresh string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	var other string
	if s.db.QueryRow(`SELECT user_id FROM user_sso WHERE subject=?`, subject).Scan(&other) == nil && other != userID {
		return conflictErr("that sign-in is already linked to another account")
	}
	t := now()
	_, err := s.db.Exec(`INSERT INTO user_sso(user_id,subject,email,refresh,checked,linked) VALUES(?,?,?,?,?,?)
		ON CONFLICT(user_id) DO UPDATE SET subject=excluded.subject, email=excluded.email, refresh=excluded.refresh, checked=excluded.checked`,
		userID, subject, email, s.seal("user_sso.refresh/"+userID, refresh), t, t)
	return err
}

// Checked records a daily check that passed, with the refresh token to keep.
func (s *Store) Checked(userID, refresh string) error {
	_, err := s.db.Exec(`UPDATE user_sso SET checked=?, refresh=? WHERE user_id=?`, now(), s.seal("user_sso.refresh/"+userID, refresh), userID)
	return err
}

// Unlink takes a user's link to the IdP away (they sign in locally again, if they can).
func (s *Store) Unlink(userID string) error {
	_, err := s.db.Exec(`DELETE FROM user_sso WHERE user_id=?`, userID)
	return err
}

// SyncIdPRoles applies what a person's groups give them in projects: memberships that came
// from the IdP are set to these and removed when no group gives them any more. Memberships
// added by hand are never touched (a maintainer who changes an IdP membership makes it
// theirs).
func (s *Store) SyncIdPRoles(userID string, want map[string]string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.Begin()
	if err != nil {
		return err
	}
	defer tx.Rollback()
	rows, err := tx.Query(`SELECT project_id, role, source FROM project_members WHERE user_id=?`, userID)
	if err != nil {
		return err
	}
	have := map[string][2]string{}
	for rows.Next() {
		var p, r, src string
		if err := rows.Scan(&p, &r, &src); err != nil {
			rows.Close()
			return err
		}
		have[p] = [2]string{r, src}
	}
	rows.Close()
	for p, cur := range have {
		if _, ok := want[p]; !ok && cur[1] == "idp" {
			if _, err := tx.Exec(`DELETE FROM project_members WHERE project_id=? AND user_id=?`, p, userID); err != nil {
				return err
			}
		}
	}
	for p, role := range want {
		cur, ok := have[p]
		if ok && cur[1] != "idp" {
			continue // (added by hand: stays as it is)
		}
		if ok && cur[0] == role {
			continue
		}
		if _, err := tx.Exec(`INSERT INTO project_members(project_id,user_id,role,source,added_by,created)
			SELECT ?,?,?,'idp','',? WHERE EXISTS(SELECT 1 FROM projects WHERE id=?)
			ON CONFLICT(project_id,user_id) DO UPDATE SET role=excluded.role`, p, userID, role, now(), p); err != nil {
			return err
		}
	}
	membersRev.Add(1)
	return tx.Commit()
}

// RolesFromGroups is what a person's groups give them: admin (nil when admin isn't set by
// groups) and a role per project (the highest any group gives).
func (c *SSOConfig) RolesFromGroups(groups []string) (*bool, map[string]string) {
	var admin *bool
	if len(c.AdminGroups) > 0 {
		yes := slices.ContainsFunc(c.AdminGroups, func(g string) bool { return slices.Contains(groups, g) })
		admin = &yes
	}
	rank := map[string]int{RoleViewer: 1, RoleMember: 2, RoleMaintainer: 3}
	out := map[string]string{}
	for _, m := range c.Projects {
		if slices.Contains(groups, m.Group) && rank[m.Role] > rank[out[m.ProjectID]] {
			out[m.ProjectID] = m.Role
		}
	}
	return admin, out
}

// UniqueName is name, or name-2, name-3… when it's taken (for accounts the IdP creates).
func (s *Store) UniqueName(name string) string {
	name = strings.TrimSpace(name)
	try := name
	for i := 2; ; i++ {
		if _, err := s.UserByName(try); errors.Is(err, ErrNotFound) {
			return try
		}
		try = name + "-" + itoa(i)
	}
}

func itoa(i int) string {
	b := []byte{}
	for i > 0 {
		b = append([]byte{byte('0' + i%10)}, b...)
		i /= 10
	}
	return string(b)
}

// conflictErr reads as ErrConflict (409) with its own words.
type conflictErr string

func (c conflictErr) Error() string        { return string(c) }
func (c conflictErr) Is(target error) bool { return target == ErrConflict }
