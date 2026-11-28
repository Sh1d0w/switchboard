package store

import (
	"path/filepath"
	"testing"
)

// Messages handed over mid-turn are delivered (not handed out again), and permission one
// of them gives joins the turn's.
func TestInterjectMail(t *testing.T) {
	s, err := Open(filepath.Join(t.TempDir(), "db"))
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	first := &Mail{ThreadID: "t1", FromThread: "user", Kind: "user", Body: "start", Grant: Grant{PR: true}}
	if err := s.PutMail(first); err != nil {
		t.Fatal(err)
	}
	if _, err := s.TakeMail("t1", 10, true); err != nil {
		t.Fatal(err)
	}
	if _, err := s.ConfirmMail("t1", []int64{first.ID}); err != nil { // the turn starts with a PR grant
		t.Fatal(err)
	}
	for _, m := range []*Mail{
		{ThreadID: "t1", FromThread: "user", Kind: "user", Body: "and push it", Grant: Grant{Push: true}},
		{ThreadID: "t1", FromThread: "t2", Kind: "agent", Body: "how far along?"},
	} {
		if err := s.PutMail(m); err != nil {
			t.Fatal(err)
		}
	}
	got, err := s.InterjectMail("t1", 10)
	if err != nil || len(got) != 2 {
		t.Fatalf("InterjectMail = %v, %v", got, err)
	}
	if g := s.Grant("t1"); !g.Push || !g.PR {
		t.Fatalf("grant = %+v, want push and pr", g)
	}
	if again, _ := s.InterjectMail("t1", 10); len(again) != 0 {
		t.Fatal("messages were handed over twice")
	}
	if n, _ := s.PendingMail("t1"); n != 0 {
		t.Fatalf("%d messages still pending", n)
	}
}

// A mid-task grant doesn't bring back permission that already expired.
func TestInterjectGrantExpired(t *testing.T) {
	s, err := Open(filepath.Join(t.TempDir(), "db"))
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	if _, err := s.db.Exec(`INSERT INTO grants(thread_id,push,pr,active,created) VALUES('t1',1,0,1,?)`, now()-grantTTL.Milliseconds()-1000); err != nil {
		t.Fatal(err)
	}
	if err := s.PutMail(&Mail{ThreadID: "t1", FromThread: "user", Kind: "user", Body: "open a PR", Grant: Grant{PR: true}}); err != nil {
		t.Fatal(err)
	}
	if _, err := s.InterjectMail("t1", 10); err != nil {
		t.Fatal(err)
	}
	if g := s.Grant("t1"); g.Push || !g.PR {
		t.Fatalf("grant = %+v, want pr only", g)
	}
}
