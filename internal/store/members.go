package store

import (
	"database/sql"
	"errors"
	"sync/atomic"
)

// ---------- project members: who may do what in a project ----------

// A user has no access to a project until they're a member: a viewer reads, a member works
// in its chats, a maintainer runs it. Admins have every role in every project without being
// members. Memberships an identity provider's groups give (source "idp") are re-applied at
// every sign-in; those added by hand ("manual") stay until removed.

const membersSchema = `
CREATE TABLE IF NOT EXISTS project_members(
  project_id TEXT NOT NULL, user_id TEXT NOT NULL, role TEXT NOT NULL, source TEXT NOT NULL DEFAULT 'manual',
  added_by TEXT NOT NULL DEFAULT '', created INTEGER NOT NULL, PRIMARY KEY(project_id, user_id));
CREATE INDEX IF NOT EXISTS project_members_user ON project_members(user_id);
`

// Project roles, lowest first.
const (
	RoleViewer     = "viewer"
	RoleMember     = "member"
	RoleMaintainer = "maintainer"
)

// ValidRole says whether r is a project role.
func ValidRole(r string) bool { return r == RoleViewer || r == RoleMember || r == RoleMaintainer }

type Member struct {
	ProjectID string `json:"project_id"`
	UserID    string `json:"user_id"`
	Name      string `json:"name"`
	Display   string `json:"display"`
	Role      string `json:"role"`
	Source    string `json:"source"`
	AddedBy   string `json:"added_by"`
	Created   int64  `json:"created"`
}

// membersRev changes whenever a membership does, so what a stream may show is read again.
var membersRev atomic.Int64

// MembersRev is the membership revision: anything cached about memberships is stale once it
// changes.
func (s *Store) MembersRev() int64 { return membersRev.Load() }

// Role is a user's role in a project ("" when not a member).
func (s *Store) Role(projectID, userID string) string {
	var r string
	_ = s.db.QueryRow(`SELECT role FROM project_members WHERE project_id=? AND user_id=?`, projectID, userID).Scan(&r)
	return r
}

// Roles maps the projects a user is a member of to their role there.
func (s *Store) Roles(userID string) (map[string]string, error) {
	rows, err := s.db.Query(`SELECT project_id, role FROM project_members WHERE user_id=?`, userID)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := map[string]string{}
	for rows.Next() {
		var p, r string
		if err := rows.Scan(&p, &r); err != nil {
			return nil, err
		}
		out[p] = r
	}
	return out, rows.Err()
}

// Members lists a project's members, maintainers first.
func (s *Store) Members(projectID string) ([]Member, error) {
	rows, err := s.db.Query(`SELECT m.project_id, m.user_id, u.name, u.display, m.role, m.source, m.added_by, m.created
		FROM project_members m JOIN users u ON u.id=m.user_id WHERE m.project_id=?
		ORDER BY CASE m.role WHEN 'maintainer' THEN 0 WHEN 'member' THEN 1 ELSE 2 END, u.name COLLATE NOCASE`, projectID)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []Member{}
	for rows.Next() {
		var m Member
		if err := rows.Scan(&m.ProjectID, &m.UserID, &m.Name, &m.Display, &m.Role, &m.Source, &m.AddedBy, &m.Created); err != nil {
			return nil, err
		}
		out = append(out, m)
	}
	return out, rows.Err()
}

// SetMember adds a user to a project or changes their role.
func (s *Store) SetMember(projectID, userID, role, source, addedBy string) error {
	if !ValidRole(role) {
		return errors.New("a role is viewer, member or maintainer")
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	var one int
	if err := s.db.QueryRow(`SELECT 1 FROM projects WHERE id=?`, projectID).Scan(&one); errors.Is(err, sql.ErrNoRows) {
		return ErrNotFound
	}
	if err := s.db.QueryRow(`SELECT 1 FROM users WHERE id=?`, userID).Scan(&one); errors.Is(err, sql.ErrNoRows) {
		return ErrNotFound
	}
	_, err := s.db.Exec(`INSERT INTO project_members(project_id,user_id,role,source,added_by,created) VALUES(?,?,?,?,?,?)
		ON CONFLICT(project_id,user_id) DO UPDATE SET role=excluded.role, source=excluded.source`, projectID, userID, role, source, addedBy, now())
	membersRev.Add(1)
	return err
}

// RemoveMember takes a user out of a project.
func (s *Store) RemoveMember(projectID, userID string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.Exec(`DELETE FROM project_members WHERE project_id=? AND user_id=?`, projectID, userID)
	if err != nil {
		return err
	}
	membersRev.Add(1)
	if n, _ := res.RowsAffected(); n == 0 {
		return ErrNotFound
	}
	return nil
}

// ---------- which project a resource belongs to ----------

// ProjectOf says which project a resource belongs to ("" when it doesn't exist). kind is
// what a route's {id} names: thread, artifact, inbox, automation, spawn.
func (s *Store) ProjectOf(kind, id string) string {
	q := map[string]string{
		"thread":     `SELECT project_id FROM threads WHERE id=?`,
		"artifact":   `SELECT project_id FROM artifacts WHERE id=?`,
		"inbox":      `SELECT project_id FROM inbox WHERE id=?`,
		"automation": `SELECT project_id FROM schedules WHERE id=?`,
		"spawn":      `SELECT project_id FROM pending_spawns WHERE id=?`,
	}[kind]
	if q == "" {
		return ""
	}
	var p string
	_ = s.db.QueryRow(q, id).Scan(&p)
	return p
}

// BlobProjects lists the projects a blob is used in: the one that stored it, the chats it
// was uploaded to, and every row that mentions it (blob_refs).
func (s *Store) BlobProjects(sha string) []string {
	rows, err := s.db.Query(`SELECT project_id FROM blobs WHERE sha=?1 AND project_id!=''
		UNION SELECT t.project_id FROM uploads u JOIN threads t ON t.id=u.thread_id WHERE u.sha=?1
		UNION SELECT project_id FROM blob_refs WHERE sha=?1 AND project_id!=''`, sha)
	if err != nil {
		return nil
	}
	defer rows.Close()
	var out []string
	for rows.Next() {
		var p string
		if rows.Scan(&p) == nil {
			out = append(out, p)
		}
	}
	return out
}

// ---------- automation owners ----------

// An automation runs for its owner: whoever made it, approved an agent's proposal of it, or
// last changed it. It stops starting when they're disabled, removed, or no longer a
// maintainer of its project (automations from before accounts have no owner).

// SetAutomationOwner makes a user an automation's owner.
func (s *Store) SetAutomationOwner(id, userID string) error {
	_, err := s.db.Exec(`UPDATE schedules SET owner_id=? WHERE id=?`, userID, id)
	return err
}

// OwnApproved makes a user the owner of the automations an agent's chat proposed that
// have none yet (what the user just approved).
func (s *Store) OwnApproved(threadID, userID string) error {
	_, err := s.db.Exec(`UPDATE schedules SET owner_id=? WHERE created_by=? AND owner_id=''`, userID, threadID)
	return err
}

// AutomationOwner is an automation's owner ("" when it has none).
func (s *Store) AutomationOwner(id string) string {
	var o string
	_ = s.db.QueryRow(`SELECT owner_id FROM schedules WHERE id=?`, id).Scan(&o)
	return o
}

// MayRun says why a user can no longer run what needs a maintainer of a project ("" when
// they can).
func (s *Store) MayRun(projectID, userID string) string {
	u, err := s.User(userID)
	switch {
	case err != nil:
		return "its owner's account was removed"
	case u.Disabled:
		return "its owner's account is disabled"
	case u.Admin || s.Role(projectID, userID) == RoleMaintainer:
		return ""
	}
	return "its owner (" + u.Name + ") is no longer a maintainer of the project"
}

// TransferAutomations gives everything a user's automations run for to another user (when
// someone leaves). It says how many moved.
func (s *Store) TransferAutomations(from, to string) (int64, error) {
	res, err := s.db.Exec(`UPDATE schedules SET owner_id=? WHERE owner_id=?`, to, from)
	if err != nil {
		return 0, err
	}
	return res.RowsAffected()
}

// OwnedAutomations lists the automations a user owns (id and name), for offboarding.
func (s *Store) OwnedAutomations(userID string) ([]map[string]string, error) {
	rows, err := s.db.Query(`SELECT id, project_id, name FROM schedules WHERE owner_id=? ORDER BY name`, userID)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []map[string]string{}
	for rows.Next() {
		var id, p, n string
		if err := rows.Scan(&id, &p, &n); err != nil {
			return nil, err
		}
		out = append(out, map[string]string{"id": id, "project_id": p, "name": n})
	}
	return out, rows.Err()
}
