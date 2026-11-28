package store

import (
	"database/sql"
	"regexp"
	"strings"
)

// Deleting chats and projects: everything stored about them goes, in one transaction. Usage
// rows stay (they're what was spent). Blobs are returned for the engine to remove from disk
// once nothing else refers to them.

var shaRefRe = regexp.MustCompile(`[0-9a-f]{64}`)

// DeleteThreads removes chats and all they own: transcript, mail, todos, grants, inbox
// items, artifacts, uploads. It returns the blobs they referred to (attachments and images
// in their transcripts, artifacts and uploads) that nothing left refers to (the caller
// removes their files).
func (s *Store) DeleteThreads(ids []string) (orphanBlobs []string, err error) {
	if len(ids) == 0 {
		return nil, nil
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.Begin()
	if err != nil {
		return nil, err
	}
	defer tx.Rollback()
	in, args := inList(ids)
	uploads := hasTable(tx, "uploads")
	// blobs these chats refer to, checked again after they're gone
	candidates := map[string]bool{}
	sources := []string{
		`SELECT payload FROM events WHERE thread_id IN ` + in + ` AND payload LIKE '%sha%'`,
		`SELECT content FROM artifact_versions WHERE artifact_id IN (SELECT id FROM artifacts WHERE thread_id IN ` + in + `)`,
	}
	if uploads {
		sources = append(sources, `SELECT sha FROM uploads WHERE thread_id IN `+in)
	}
	for _, q := range sources {
		rows, err := tx.Query(q, args...)
		if err != nil {
			return nil, err
		}
		for rows.Next() {
			var p string
			if rows.Scan(&p) == nil {
				for _, sha := range shaRefRe.FindAllString(p, -1) {
					candidates[sha] = true
				}
			}
		}
		rows.Close()
	}
	gone := []string{
		`DELETE FROM events WHERE thread_id IN ` + in,
		`DELETE FROM mailbox WHERE thread_id IN ` + in,
		`DELETE FROM todos WHERE thread_id IN ` + in,
		`DELETE FROM grants WHERE thread_id IN ` + in,
		`DELETE FROM inbox WHERE thread_id IN ` + in,
		`DELETE FROM artifact_versions WHERE artifact_id IN (SELECT id FROM artifacts WHERE thread_id IN ` + in + `)`,
		`DELETE FROM artifacts WHERE thread_id IN ` + in,
		`DELETE FROM threads WHERE id IN ` + in,
	}
	if uploads {
		gone = append(gone, `DELETE FROM uploads WHERE thread_id IN `+in)
	}
	for _, q := range gone {
		if _, err := tx.Exec(q, args...); err != nil {
			return nil, err
		}
	}
	for _, id := range ids {
		if _, err := tx.Exec(`DELETE FROM settings WHERE key=?`, "fresh:"+id); err != nil {
			return nil, err
		}
	}
	for sha := range candidates {
		var one int
		err := tx.QueryRow(`SELECT 1 FROM blobs WHERE sha=?`, sha).Scan(&one)
		if err != nil {
			continue // not a blob (some other id)
		}
		if !referenced(tx, sha, uploads) {
			if _, err := tx.Exec(`DELETE FROM blobs WHERE sha=?`, sha); err != nil {
				return nil, err
			}
			orphanBlobs = append(orphanBlobs, sha)
		}
	}
	return orphanBlobs, tx.Commit()
}

// referenced: something that stays refers to a blob (a transcript, an artifact, a message
// waiting, a question, an upload).
func referenced(tx *sql.Tx, sha string, uploads bool) bool {
	like := "%" + sha + "%"
	qs := []string{
		`SELECT 1 FROM events WHERE payload LIKE ? LIMIT 1`,
		`SELECT 1 FROM artifact_versions WHERE content LIKE ? LIMIT 1`,
		`SELECT 1 FROM mailbox WHERE body LIKE ? LIMIT 1`,
		`SELECT 1 FROM inbox WHERE body LIKE ? LIMIT 1`,
	}
	args := []any{like, like, like, like}
	if uploads {
		qs, args = append(qs, `SELECT 1 FROM uploads WHERE sha=? LIMIT 1`), append(args, sha)
	}
	for i, q := range qs {
		var one int
		if err := tx.QueryRow(q, args[i]).Scan(&one); err != sql.ErrNoRows {
			return true // (an error: keep it, to be safe)
		}
	}
	return false
}

// hasTable: a table that another part of Switchboard may not have made yet.
func hasTable(tx *sql.Tx, name string) bool {
	var one int
	return tx.QueryRow(`SELECT 1 FROM sqlite_master WHERE type='table' AND name=?`, name).Scan(&one) == nil
}

// DeleteProject removes a project and everything in it (its chats with DeleteThreads
// first). It returns the project's blobs (the caller removes their files).
func (s *Store) DeleteProject(id string) (blobs []string, err error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.Begin()
	if err != nil {
		return nil, err
	}
	defer tx.Rollback()
	rows, err := tx.Query(`SELECT sha FROM blobs WHERE project_id=?`, id)
	if err != nil {
		return nil, err
	}
	var owned []string
	for rows.Next() {
		var sha string
		if rows.Scan(&sha) == nil {
			owned = append(owned, sha)
		}
	}
	rows.Close()
	// a file is stored once, under the project that sent it first: one other projects use
	// stays (no longer owned by any)
	uploads := hasTable(tx, "uploads")
	for _, sha := range owned {
		var one int
		if tx.QueryRow(`SELECT 1 FROM events WHERE project_id!=? AND payload LIKE ? LIMIT 1`, id, "%"+sha+"%").Scan(&one) == nil ||
			tx.QueryRow(`SELECT 1 FROM artifact_versions v JOIN artifacts a ON a.id=v.artifact_id WHERE a.project_id!=? AND v.content LIKE ? LIMIT 1`, id, "%"+sha+"%").Scan(&one) == nil ||
			(uploads && tx.QueryRow(`SELECT 1 FROM uploads u JOIN threads t ON t.id=u.thread_id WHERE t.project_id!=? AND u.sha=? LIMIT 1`, id, sha).Scan(&one) == nil) {
			if _, err := tx.Exec(`UPDATE blobs SET project_id='' WHERE sha=?`, sha); err != nil {
				return nil, err
			}
			continue
		}
		blobs = append(blobs, sha)
	}
	if uploads {
		if _, err := tx.Exec(`DELETE FROM uploads WHERE thread_id IN (SELECT id FROM threads WHERE project_id=?)`, id); err != nil {
			return nil, err
		}
	}
	for _, q := range []string{
		// chats made after the caller listed them (whose own rows DeleteThreads didn't see)
		`DELETE FROM mailbox WHERE thread_id IN (SELECT id FROM threads WHERE project_id=?)`,
		`DELETE FROM todos WHERE thread_id IN (SELECT id FROM threads WHERE project_id=?)`,
		`DELETE FROM grants WHERE thread_id IN (SELECT id FROM threads WHERE project_id=?)`,
		`DELETE FROM threads WHERE project_id=?`,
		`DELETE FROM events WHERE project_id=?`,
		`DELETE FROM inbox WHERE project_id=?`,
		`DELETE FROM artifact_versions WHERE artifact_id IN (SELECT id FROM artifacts WHERE project_id=?)`,
		`DELETE FROM artifacts WHERE project_id=?`,
		`DELETE FROM blobs WHERE project_id=?`,
		`DELETE FROM secrets WHERE project_id=?`,
		`DELETE FROM schedules WHERE project_id=?`,
		`DELETE FROM memory_fts WHERE project_id=?`,
		`DELETE FROM projects WHERE id=?`,
	} {
		if _, err := tx.Exec(q, id); err != nil {
			return nil, err
		}
	}
	// embeddings no project's memory uses any more
	if _, err := tx.Exec(`DELETE FROM memory_vectors WHERE hash NOT IN (SELECT hash FROM memory_fts)`); err != nil {
		return nil, err
	}
	return blobs, tx.Commit()
}

func inList(ids []string) (string, []any) {
	args := make([]any, len(ids))
	for i, id := range ids {
		args[i] = id
	}
	return "(" + strings.TrimSuffix(strings.Repeat("?,", len(ids)), ",") + ")", args
}
