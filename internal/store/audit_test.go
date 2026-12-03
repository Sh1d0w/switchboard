package store

import (
	"testing"
	"time"
)

func TestAuditLog(t *testing.T) {
	s := testStore(t)
	old := time.Now().Add(-AuditKeep - time.Hour).UnixMilli()
	for _, e := range []AuditEntry{
		{TS: old, ActorName: "admin", Action: "DELETE /api/v1/projects/{id}", Target: "/api/v1/projects/p0", ProjectID: "p0", Status: 200},
		{ActorID: "u1", ActorName: "mara", Action: "PUT /api/v1/projects/{id}/secrets/{name}", Target: "/api/v1/projects/p1/secrets/T", ProjectID: "p1", Status: 200},
		{ActorID: "u2", ActorName: "dev", Action: "POST /api/v1/backup/run", Target: "/api/v1/backup/run", Status: 202},
	} {
		if err := s.AddAudit(e); err != nil {
			t.Fatal(err)
		}
	}
	all, err := s.Audit(AuditFilter{})
	if err != nil || len(all) != 3 || all[0].ActorName != "dev" || all[2].ActorName != "admin" {
		t.Fatalf("newest first: %+v %v", all, err)
	}
	if l, _ := s.Audit(AuditFilter{ProjectID: "p1"}); len(l) != 1 || l[0].ActorID != "u1" {
		t.Fatalf("by project: %+v", l)
	}
	if l, _ := s.Audit(AuditFilter{ActorID: "u2"}); len(l) != 1 || l[0].Status != 202 {
		t.Fatalf("by actor: %+v", l)
	}
	if l, _ := s.Audit(AuditFilter{Before: all[0].ID, Limit: 1}); len(l) != 1 || l[0].ID != all[1].ID {
		t.Fatalf("paging: %+v", l)
	}
	if err := s.PruneAudit(); err != nil {
		t.Fatal(err)
	}
	if l, _ := s.Audit(AuditFilter{}); len(l) != 2 {
		t.Fatalf("pruned %d rows, want the one past AuditKeep", 3-len(l))
	}
}
