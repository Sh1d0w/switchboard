package store

import (
	"strings"
	"time"
)

// ---------- audit log: who did what, kept apart from the transcripts ----------

// Every change that needs a maintainer or an admin, every approval and every operation that
// needs re-authentication is recorded here (internal/api records them as they're served).
// Rows are only ever added and, past AuditKeep, pruned: nothing in the app edits them.
// Values sent with a request (secrets, keys) are never recorded, only the route and its ids.

const auditSchema = `
CREATE TABLE IF NOT EXISTS audit_log(
  id INTEGER PRIMARY KEY AUTOINCREMENT, ts INTEGER NOT NULL,
  actor_id TEXT NOT NULL DEFAULT '', actor_name TEXT NOT NULL DEFAULT '',
  action TEXT NOT NULL, target TEXT NOT NULL DEFAULT '', project_id TEXT NOT NULL DEFAULT '',
  status INTEGER NOT NULL DEFAULT 0);
CREATE INDEX IF NOT EXISTS audit_log_ts ON audit_log(ts);
CREATE INDEX IF NOT EXISTS audit_log_project ON audit_log(project_id, ts);
`

// AuditKeep is how long audit rows are kept.
const AuditKeep = 400 * 24 * time.Hour

// AuditEntry is one recorded action.
type AuditEntry struct {
	ID        int64  `json:"id"`
	TS        int64  `json:"ts"`
	ActorID   string `json:"actor_id"`   // the user; empty before accounts
	ActorName string `json:"actor_name"` // as it was then
	Action    string `json:"action"`     // e.g. "PUT /api/v1/projects/{id}/secrets/{name}"
	Target    string `json:"target"`     // e.g. "/api/v1/projects/p1/secrets/TOKEN"
	ProjectID string `json:"project_id,omitempty"`
	Status    int    `json:"status"` // the HTTP status it was answered with
}

// AddAudit records an action. TS defaults to now.
func (s *Store) AddAudit(a AuditEntry) error {
	if a.TS == 0 {
		a.TS = now()
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.Exec(`INSERT INTO audit_log(ts,actor_id,actor_name,action,target,project_id,status) VALUES(?,?,?,?,?,?,?)`,
		a.TS, a.ActorID, a.ActorName, a.Action, a.Target, a.ProjectID, a.Status)
	if sink := s.auditSink; sink != nil {
		sink(a)
	}
	return err
}

// SendAuditTo also hands every audit entry to sink as it's written (a SIEM, through syslog).
func (s *Store) SendAuditTo(sink func(AuditEntry)) { s.auditSink = sink }

// AuditFilter narrows Audit.
type AuditFilter struct {
	ProjectID string
	ActorID   string
	Before    int64 // only rows with a smaller id (paging, newest first)
	Limit     int   // at most this many, 1..500; default 100
}

// Audit lists recorded actions, newest first.
func (s *Store) Audit(f AuditFilter) ([]AuditEntry, error) {
	var where []string
	var args []any
	if f.ProjectID != "" {
		where, args = append(where, "project_id=?"), append(args, f.ProjectID)
	}
	if f.ActorID != "" {
		where, args = append(where, "actor_id=?"), append(args, f.ActorID)
	}
	if f.Before > 0 {
		where, args = append(where, "id<?"), append(args, f.Before)
	}
	if f.Limit <= 0 || f.Limit > 500 {
		f.Limit = 100
	}
	q := `SELECT id,ts,actor_id,actor_name,action,target,project_id,status FROM audit_log`
	if len(where) > 0 {
		q += ` WHERE ` + strings.Join(where, " AND ")
	}
	rows, err := s.db.Query(q+` ORDER BY id DESC LIMIT ?`, append(args, f.Limit)...)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []AuditEntry{}
	for rows.Next() {
		var a AuditEntry
		if err := rows.Scan(&a.ID, &a.TS, &a.ActorID, &a.ActorName, &a.Action, &a.Target, &a.ProjectID, &a.Status); err != nil {
			return nil, err
		}
		out = append(out, a)
	}
	return out, rows.Err()
}

// PruneAudit removes rows older than AuditKeep.
func (s *Store) PruneAudit() error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.Exec(`DELETE FROM audit_log WHERE ts < ?`, time.Now().Add(-AuditKeep).UnixMilli())
	return err
}
