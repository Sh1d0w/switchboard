package store

import (
	"database/sql"
	"fmt"
	"strconv"
	"strings"
)

// ---------- which rows refer to which blobs ----------

// A blob (an attachment, an agent's image) is stored once, by content, and goes when nothing
// refers to it any more. Rows refer to blobs by mentioning their sha in text: an event's
// payload, a mailbox message, an artifact version, an inbox item. blob_refs records each
// mention when the row is written, so "does anything still refer to this blob?" is a lookup,
// not a scan of every transcript. Uploads name their blob in a column and are asked directly.
//
// A ref only says "this row mentioned the blob": whether the row is still there is checked
// when it matters (liveRef), so a row deleted anywhere, by any path, stops keeping its blobs
// without having to forget its refs. Rows written without refs (by an older build run on the
// same database) are found when the store opens (healBlobRefs).

const blobRefsSchema = `
CREATE TABLE IF NOT EXISTS blob_refs(
  sha TEXT NOT NULL, kind TEXT NOT NULL, ref TEXT NOT NULL,
  project_id TEXT NOT NULL DEFAULT '', thread_id TEXT NOT NULL DEFAULT '',
  PRIMARY KEY(sha, kind, ref));
CREATE INDEX IF NOT EXISTS blob_refs_thread ON blob_refs(thread_id);
CREATE INDEX IF NOT EXISTS uploads_sha ON uploads(sha);
`

// What a ref names, and how to tell the row is still there.
const (
	refEvent    = "event"    // ref: the event's id
	refMailbox  = "mailbox"  // ref: the message's id
	refArtifact = "artifact" // ref: "<artifact id>/<version>"
	refInbox    = "inbox"    // ref: the item's id
)

var refRowQuery = map[string]string{
	refEvent:    `SELECT 1 FROM events WHERE id=?`,
	refMailbox:  `SELECT 1 FROM mailbox WHERE id=?`,
	refArtifact: `SELECT 1 FROM artifact_versions WHERE artifact_id=? AND version=?`,
	refInbox:    `SELECT 1 FROM inbox WHERE id=?`,
}

type execer interface {
	Exec(query string, args ...any) (sql.Result, error)
}

type querier interface {
	execer
	Query(query string, args ...any) (*sql.Rows, error)
	QueryRow(query string, args ...any) *sql.Row
}

// addRefs records the blobs texts mention, for one row.
func addRefs(x execer, kind, ref, projectID, threadID string, texts ...string) error {
	seen := map[string]bool{}
	for _, t := range texts {
		for _, sha := range shaRefRe.FindAllString(t, -1) {
			if seen[sha] {
				continue
			}
			seen[sha] = true
			if _, err := x.Exec(`INSERT OR IGNORE INTO blob_refs(sha,kind,ref,project_id,thread_id) VALUES(?,?,?,?,?)`,
				sha, kind, ref, projectID, threadID); err != nil {
				return fmt.Errorf("blob refs: %w", err)
			}
		}
	}
	return nil
}

// threadProject is a chat's project ("" when it's gone).
func threadProject(q querier, threadID string) string {
	var p string
	_ = q.QueryRow(`SELECT project_id FROM threads WHERE id=?`, threadID).Scan(&p)
	return p
}

// liveRef says whether a row still there refers to sha, from any project but notProject
// (all of them when it's ""). Refs whose rows are gone are removed on the way.
func liveRef(q querier, sha, notProject string) (bool, error) {
	rows, err := q.Query(`SELECT kind, ref FROM blob_refs WHERE sha=? AND (?='' OR project_id!=?)`, sha, notProject, notProject)
	if err != nil {
		return false, err
	}
	type kr struct{ kind, ref string }
	var refs []kr
	for rows.Next() {
		var r kr
		if err := rows.Scan(&r.kind, &r.ref); err != nil {
			rows.Close()
			return false, err
		}
		refs = append(refs, r)
	}
	rows.Close()
	if err := rows.Err(); err != nil {
		return false, err
	}
	for _, r := range refs {
		query, ok := refRowQuery[r.kind]
		if !ok {
			return true, nil // a kind this build doesn't know: keep the blob
		}
		args := []any{r.ref}
		if r.kind == refArtifact {
			i := strings.LastIndexByte(r.ref, '/')
			v, err := strconv.Atoi(r.ref[i+1:])
			if i < 0 || err != nil {
				return true, nil // not readable: keep the blob
			}
			args = []any{r.ref[:i], v}
		}
		var one int
		switch err := q.QueryRow(query, args...).Scan(&one); err {
		case nil:
			return true, nil
		case sql.ErrNoRows:
			if _, err := q.Exec(`DELETE FROM blob_refs WHERE sha=? AND kind=? AND ref=?`, sha, r.kind, r.ref); err != nil {
				return false, err
			}
		default:
			return false, err
		}
	}
	return false, nil
}

// healBlobRefs records the refs of rows written since the last time the store opened (all
// of them the first time), then remembers how far it got. Rows this build writes record
// their own refs; this catches the rest. Events and messages are read past their highest id;
// artifact versions and inbox items, which have no growing id, from their newest time on.
func healBlobRefs(db *sql.DB) error {
	tx, err := db.Begin()
	if err != nil {
		return err
	}
	defer tx.Rollback()
	mark := func(key string) int64 {
		var v string
		_ = tx.QueryRow(`SELECT value FROM settings WHERE key=?`, key).Scan(&v)
		n, _ := strconv.ParseInt(v, 10, 64)
		return n
	}
	setMark := func(key string, n int64) error {
		_, err := tx.Exec(`INSERT INTO settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value`, key, strconv.FormatInt(n, 10))
		return err
	}
	scan := func(key, query string, row func(rows *sql.Rows) (int64, error)) error {
		from := mark(key)
		rows, err := tx.Query(query, from)
		if err != nil {
			return err
		}
		high := from
		for rows.Next() {
			n, err := row(rows)
			if err != nil {
				rows.Close()
				return err
			}
			high = max(high, n)
		}
		rows.Close()
		if err := rows.Err(); err != nil {
			return err
		}
		return setMark(key, high)
	}
	if err := scan("blob_refs:events", `SELECT id, project_id, thread_id, payload FROM events WHERE id>? AND payload GLOB '*[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]*' ORDER BY id`, func(r *sql.Rows) (int64, error) {
		var id int64
		var p, t, payload string
		if err := r.Scan(&id, &p, &t, &payload); err != nil {
			return 0, err
		}
		return id, addRefs(tx, refEvent, strconv.FormatInt(id, 10), p, t, payload)
	}); err != nil {
		return err
	}
	// (events without eight hex digits in a row mention no blob: they were read too)
	if _, err := tx.Exec(`UPDATE settings SET value=(SELECT COALESCE(MAX(id),0) FROM events) WHERE key='blob_refs:events'`); err != nil {
		return err
	}
	if err := scan("blob_refs:mailbox", `SELECT m.id, COALESCE(t.project_id,''), m.thread_id, m.body, m.attachments FROM mailbox m LEFT JOIN threads t ON t.id=m.thread_id WHERE m.id>? ORDER BY m.id`, func(r *sql.Rows) (int64, error) {
		var id int64
		var p, t, body, atts string
		if err := r.Scan(&id, &p, &t, &body, &atts); err != nil {
			return 0, err
		}
		return id, addRefs(tx, refMailbox, strconv.FormatInt(id, 10), p, t, body, atts)
	}); err != nil {
		return err
	}
	if err := scan("blob_refs:artifacts", `SELECT v.artifact_id, v.version, a.project_id, a.thread_id, v.content, v.ts FROM artifact_versions v JOIN artifacts a ON a.id=v.artifact_id WHERE v.ts>=?`, func(r *sql.Rows) (int64, error) {
		var id, p, t, content string
		var v int
		var ts int64
		if err := r.Scan(&id, &v, &p, &t, &content, &ts); err != nil {
			return 0, err
		}
		return ts, addRefs(tx, refArtifact, id+"/"+strconv.Itoa(v), p, t, content)
	}); err != nil {
		return err
	}
	if err := scan("blob_refs:inbox", `SELECT id, project_id, thread_id, body, created FROM inbox WHERE created>=?`, func(r *sql.Rows) (int64, error) {
		var id, p, t, body string
		var ts int64
		if err := r.Scan(&id, &p, &t, &body, &ts); err != nil {
			return 0, err
		}
		return ts, addRefs(tx, refInbox, id, p, t, body)
	}); err != nil {
		return err
	}
	return tx.Commit()
}
