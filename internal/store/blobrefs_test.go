package store

import (
	"crypto/sha256"
	"database/sql"
	"encoding/hex"
	"encoding/json"
	"io"
	"os"
	"path/filepath"
	"slices"
	"testing"
)

// legacyOrphans is how unreferencedBlobs decided before blob_refs: a scan of every row's
// text for the sha. Kept as the oracle the new lookup must agree with. It changes nothing.
func legacyOrphans(tx *sql.Tx, shas []string) []string {
	var out []string
	for _, sha := range shas {
		var one int
		if !ValidBlobSHA(sha) || tx.QueryRow(`SELECT 1 FROM blobs WHERE sha=?`, sha).Scan(&one) != nil {
			continue
		}
		like := "%" + sha + "%"
		if tx.QueryRow(`SELECT 1 FROM uploads WHERE sha=? LIMIT 1`, sha).Scan(&one) == nil ||
			tx.QueryRow(`SELECT 1 FROM events WHERE payload LIKE ? LIMIT 1`, like).Scan(&one) == nil ||
			tx.QueryRow(`SELECT 1 FROM artifact_versions WHERE content LIKE ? LIMIT 1`, like).Scan(&one) == nil ||
			tx.QueryRow(`SELECT 1 FROM mailbox WHERE body LIKE ? OR attachments LIKE ? LIMIT 1`, like, like).Scan(&one) == nil ||
			tx.QueryRow(`SELECT 1 FROM inbox WHERE body LIKE ? LIMIT 1`, like).Scan(&one) == nil {
			continue
		}
		out = append(out, sha)
	}
	slices.Sort(out)
	return out
}

// orphans is what unreferencedBlobs decides now, without keeping its changes.
func orphans(t *testing.T, s *Store, shas []string) []string {
	t.Helper()
	tx, err := s.db.Begin()
	if err != nil {
		t.Fatal(err)
	}
	defer tx.Rollback()
	out, err := unreferencedBlobs(tx, shas)
	if err != nil {
		t.Fatal(err)
	}
	slices.Sort(out)
	return out
}

func agree(t *testing.T, s *Store, shas []string, when string) []string {
	t.Helper()
	tx, err := s.db.Begin()
	if err != nil {
		t.Fatal(err)
	}
	want := legacyOrphans(tx, shas)
	tx.Rollback()
	got := orphans(t, s, shas)
	if !slices.Equal(got, want) {
		t.Fatalf("%s: blob_refs says %v can go, the full scan says %v", when, got, want)
	}
	return got
}

func blobSHA(name string) string {
	h := sha256.Sum256([]byte(name))
	return hex.EncodeToString(h[:])
}

type seeded struct {
	s               *Store
	p1, p2          *Project
	t1, t2, t3      *Thread
	shas            []string
	inEvent, inTwo  string // mentioned by an event of t1; by events of t1 and t3 (another project)
	inArtifact      string // only in an artifact version of t1
	inMail, inInbox string // only in a waiting message to t1; only in a question of t1
	unsent, sent    string // uploaded to t2 and not sent; sent with a message of t2
	unused          string // stored, mentioned nowhere
	mailAttachment  string // in a message's attachments
}

func seed(t *testing.T) *seeded {
	t.Helper()
	s := testStore(t)
	d := &seeded{s: s}
	for _, n := range []string{"event", "two", "artifact", "mail", "inbox", "unsent", "sent", "unused", "att"} {
		d.shas = append(d.shas, blobSHA(n))
	}
	d.inEvent, d.inTwo, d.inArtifact, d.inMail, d.inInbox, d.unsent, d.sent, d.unused, d.mailAttachment =
		d.shas[0], d.shas[1], d.shas[2], d.shas[3], d.shas[4], d.shas[5], d.shas[6], d.shas[7], d.shas[8]
	d.p1, d.p2 = &Project{Name: "one"}, &Project{Name: "two"}
	for _, p := range []*Project{d.p1, d.p2} {
		if err := s.CreateProject(p); err != nil {
			t.Fatal(err)
		}
	}
	d.t1, d.t2, d.t3 = &Thread{ProjectID: d.p1.ID, Kind: "chat"}, &Thread{ProjectID: d.p1.ID, Kind: "chat"}, &Thread{ProjectID: d.p2.ID, Kind: "chat"}
	for _, th := range []*Thread{d.t1, d.t2, d.t3} {
		if err := s.CreateThread(th); err != nil {
			t.Fatal(err)
		}
	}
	for _, sha := range d.shas {
		if err := s.PutBlob(&Blob{SHA: sha, Mime: "image/png", Size: 1, Name: "x.png", ProjectID: d.p1.ID}); err != nil {
			t.Fatal(err)
		}
	}
	event := func(th *Thread, payload any) {
		b, _ := json.Marshal(payload)
		if err := s.AppendEvent(&Event{ProjectID: th.ProjectID, ThreadID: th.ID, Type: "user_message", Payload: b}); err != nil {
			t.Fatal(err)
		}
	}
	event(d.t1, map[string]any{"text": "look", "attachments": []map[string]string{{"sha": d.inEvent}, {"sha": d.inTwo}}})
	event(d.t3, map[string]any{"media": d.inTwo})
	event(d.t1, map[string]any{"text": "a sha that is no blob: " + blobSHA("nothing stored")})
	if err := s.CreateArtifact(&Artifact{ProjectID: d.p1.ID, ThreadID: d.t1.ID, Kind: "html", Title: "a", Content: `<img src="/api/v1/blobs/` + d.inArtifact + `">`, Author: "user"}); err != nil {
		t.Fatal(err)
	}
	if err := s.PutMail(&Mail{ThreadID: d.t1.ID, FromThread: "user", Kind: "user", Body: "see " + d.inMail, Attachments: []Attachment{{SHA: d.mailAttachment, Name: "a.png"}}}); err != nil {
		t.Fatal(err)
	}
	if err := s.PutInbox(&InboxItem{ProjectID: d.p1.ID, ThreadID: d.t1.ID, Kind: "question", Body: "is this right? " + d.inInbox}); err != nil {
		t.Fatal(err)
	}
	for _, sha := range []string{d.unsent, d.sent} {
		if err := s.PutBlobUpload(&Blob{SHA: sha, Mime: "image/png", Size: 1, Name: "u.png", ProjectID: d.p1.ID}, d.t2.ID, "u.png"); err != nil {
			t.Fatal(err)
		}
	}
	if err := s.MarkSent(d.t2.ID, []string{d.sent}); err != nil {
		t.Fatal(err)
	}
	return d
}

func TestBlobRefsAgreeWithTheFullScan(t *testing.T) {
	d := seed(t)
	s := d.s
	if got := agree(t, s, d.shas, "seeded"); !slices.Equal(got, []string{d.unused}) {
		t.Fatalf("only the unused blob may go, got %v", got)
	}
	// rows deleted behind blob_refs' back (as any deletion path might): their refs stop
	// counting, and the answer still matches the scan
	for _, q := range []string{
		`DELETE FROM events WHERE thread_id='` + d.t1.ID + `'`,
		`DELETE FROM mailbox WHERE thread_id='` + d.t1.ID + `'`,
		`DELETE FROM inbox WHERE thread_id='` + d.t1.ID + `'`,
		`DELETE FROM artifact_versions`,
		`DELETE FROM uploads WHERE sent=0`,
	} {
		if _, err := s.db.Exec(q); err != nil {
			t.Fatal(err)
		}
		agree(t, s, d.shas, q)
	}
}

func TestDeletingChatsKeepsBlobsOthersUse(t *testing.T) {
	d := seed(t)
	gone, err := d.s.DeleteThreads([]string{d.t1.ID})
	if err != nil {
		t.Fatal(err)
	}
	slices.Sort(gone)
	want := []string{d.inEvent, d.inArtifact, d.inMail, d.inInbox, d.mailAttachment}
	slices.Sort(want)
	if !slices.Equal(gone, want) {
		t.Fatalf("deleting the chat freed %v, want %v (inTwo stays: another project's chat shows it)", gone, want)
	}
	if gone, _ = d.s.DeleteThreads([]string{d.t3.ID}); !slices.Equal(gone, []string{d.inTwo}) {
		t.Fatalf("the last chat showing it gone: freed %v, want %v", gone, []string{d.inTwo})
	}
	var n int
	_ = d.s.db.QueryRow(`SELECT COUNT(*) FROM blob_refs WHERE thread_id IN (?,?)`, d.t1.ID, d.t3.ID).Scan(&n)
	if n != 0 {
		t.Fatalf("%d refs of deleted chats left", n)
	}
}

func TestDeletingAProjectKeepsBlobsAnotherUses(t *testing.T) {
	d := seed(t)
	gone, err := d.s.DeleteProject(d.p1.ID)
	if err != nil {
		t.Fatal(err)
	}
	if slices.Contains(gone, d.inTwo) {
		t.Fatal("a blob the other project's chat shows was freed with the project")
	}
	b, err := d.s.Blob(d.inTwo)
	if err != nil || b.ProjectID != "" {
		t.Fatalf("kept blob %+v %v: want it owned by no project", b, err)
	}
	if !slices.Contains(gone, d.inEvent) || !slices.Contains(gone, d.unused) {
		t.Fatalf("the project's own blobs weren't freed: %v", gone)
	}
}

// Rows written without refs (an older build run on the same database) are found when the
// store opens again.
func TestBlobRefsHealOnOpen(t *testing.T) {
	path := filepath.Join(t.TempDir(), "db")
	s, err := Open(path)
	if err != nil {
		t.Fatal(err)
	}
	p := &Project{Name: "p"}
	_ = s.CreateProject(p)
	th := &Thread{ProjectID: p.ID, Kind: "chat"}
	_ = s.CreateThread(th)
	sha := blobSHA("old build")
	_ = s.PutBlob(&Blob{SHA: sha, Mime: "image/png", Size: 1, Name: "x", ProjectID: p.ID})
	// as an older build would write them: no refs
	if _, err := s.db.Exec(`INSERT INTO events(project_id,thread_id,type,payload,ts) VALUES(?,?,?,?,?)`, p.ID, th.ID, "user_message", `{"attachments":[{"sha":"`+sha+`"}]}`, now()); err != nil {
		t.Fatal(err)
	}
	if got := orphans(t, s, []string{sha}); len(got) != 1 {
		t.Fatal("test setup: the unrecorded event was seen without healing")
	}
	s.Close()
	if s, err = Open(path); err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	if got := agree(t, s, []string{sha}, "reopened"); len(got) != 0 {
		t.Fatalf("an event written by an older build no longer keeps its blob: %v", got)
	}
}

// SB_ORACLE_DB=<a copy of a real switchboard.db>: open it as this build would (migrating
// and healing it) and check blob_refs decides like the full scan for every stored blob.
// The file given is copied first and never changed.
func TestBlobRefsOnARealDatabase(t *testing.T) {
	src := os.Getenv("SB_ORACLE_DB")
	if src == "" {
		t.Skip("set SB_ORACLE_DB to a copy of a real switchboard.db")
	}
	dir := t.TempDir()
	dst := filepath.Join(dir, "switchboard.db")
	in, err := os.Open(src)
	if err != nil {
		t.Fatal(err)
	}
	out, _ := os.Create(dst)
	if _, err := io.Copy(out, in); err != nil {
		t.Fatal(err)
	}
	in.Close()
	out.Close()
	s, err := Open(dst)
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	var shas []string
	rows, _ := s.db.Query(`SELECT sha FROM blobs`)
	for rows.Next() {
		var sha string
		_ = rows.Scan(&sha)
		shas = append(shas, sha)
	}
	rows.Close()
	got := agree(t, s, shas, "real database")
	var refs int
	_ = s.db.QueryRow(`SELECT COUNT(*) FROM blob_refs`).Scan(&refs)
	t.Logf("%d blobs, %d refs, %d unreferenced (both ways)", len(shas), refs, len(got))
}
