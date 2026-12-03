package main

import (
	"encoding/json"
	"log/syslog"

	"switchboard/internal/store"
)

// sendAuditToSyslog also writes every audit entry to the system log (facility auth, tag
// switchboard), one JSON object per line, for a SIEM to collect. The database keeps its copy.
func sendAuditToSyslog(st *store.Store) error {
	w, err := syslog.New(syslog.LOG_AUTH|syslog.LOG_INFO, "switchboard")
	if err != nil {
		return err
	}
	st.SendAuditTo(func(a store.AuditEntry) {
		b, _ := json.Marshal(map[string]any{"ts": a.TS, "actor_id": a.ActorID, "actor": a.ActorName, "action": a.Action,
			"target": a.Target, "project_id": a.ProjectID, "status": a.Status})
		_ = w.Info(string(b))
	})
	return nil
}
