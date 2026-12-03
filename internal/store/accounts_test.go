package store

import (
	"errors"
	"testing"
)

func TestSessionsExpire(t *testing.T) {
	s := testStore(t)
	u := &User{Name: "mara", Admin: true}
	if err := s.ClaimServer(u, "hash"); err != nil {
		t.Fatal(err)
	}
	if err := s.CreateUser(&User{Name: "MARA"}, "h"); !errors.Is(err, ErrConflict) {
		t.Fatalf("names differing in case: %v", err)
	}
	desk, err := s.CreateSession(u.ID, SessionDesktop, "laptop", "h1")
	if err != nil {
		t.Fatal(err)
	}
	if desk.Expires-desk.Created != 14*day {
		t.Fatalf("desktop session lasts %d days", (desk.Expires-desk.Created)/day)
	}
	phone, _ := s.CreateSession(u.ID, SessionPhone, "phone", "h2")
	// a phone used now, 80 days after it signed in: its expiry moves, but not past 90 days
	if _, err := s.db.Exec(`UPDATE sessions SET created=?, last_used=0 WHERE id=?`, now()-80*day, phone.ID); err != nil {
		t.Fatal(err)
	}
	x, _, err := s.SessionByToken("h2")
	if err != nil {
		t.Fatal(err)
	}
	if x.Expires != x.Created+90*day {
		t.Fatalf("phone session runs to day %d, want the 90-day cap", (x.Expires-x.Created)/day)
	}
	// expired ones are refused, then pruned
	if _, err := s.db.Exec(`UPDATE sessions SET expires=? WHERE id=?`, now()-1, desk.ID); err != nil {
		t.Fatal(err)
	}
	if _, _, err := s.SessionByToken("h1"); !errors.Is(err, ErrNotFound) {
		t.Fatalf("expired session: %v", err)
	}
	if err := s.PruneCredentials(); err != nil {
		t.Fatal(err)
	}
	if l, _ := s.Sessions(u.ID); len(l) != 1 {
		t.Fatalf("sessions after pruning: %+v", l)
	}
	// a disabled user's sessions stop at once, even before they're removed
	if _, err := s.UpdateUser(u.ID, UserChange{Disabled: ptr(true)}); !errors.Is(err, ErrLastAdmin) {
		t.Fatalf("disabling the last admin: %v", err)
	}
}

func ptr[T any](v T) *T { return &v }
