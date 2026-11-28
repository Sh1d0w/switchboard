package core

import (
	"encoding/json"
	"fmt"
	"log"
	"slices"
	"strconv"
	"time"

	"switchboard/internal/store"
)

// Deleting archived chats in bulk (the user's "Delete archived…"), and on their own after a
// while (the retention setting). Deleting a chat takes everything it owned, as DeleteChat
// does: its helpers, container, workspace and home wherever it ran, branch, transcript,
// artifacts it made, and the attachments nothing else refers to. Pushed branches and pull
// requests on GitHub or GitLab, project memory and other chats' artifacts stay.

// ArchiveDeletion: what a bulk delete takes (with helpers) and what it leaves, and why.
type ArchiveDeletion struct {
	Deleted []string        `json:"deleted"`
	Skipped []SkippedDelete `json:"skipped"`
	roots   []string        // the chats deleted with their helpers
}

type SkippedDelete struct {
	ID     string `json:"id"`
	Reason string `json:"reason"`
}

// PlanArchiveDelete decides which archived chats of a project go: the ones given, or (ids
// empty) all archived more than olderThan ago (0: all). DeleteArchived then deletes them,
// each looked at once more first.
func (e *Engine) PlanArchiveDelete(projectID string, ids []string, olderThan time.Duration) (*ArchiveDeletion, error) {
	if _, err := e.st.Project(projectID); err != nil {
		return nil, err
	}
	threads, err := e.st.Threads(projectID)
	if err != nil {
		return nil, err
	}
	byID := map[string]*store.Thread{}
	for i := range threads {
		byID[threads[i].ID] = &threads[i]
	}
	res := &ArchiveDeletion{Deleted: []string{}, Skipped: []SkippedDelete{}}
	if len(ids) == 0 {
		cut := time.Now().Add(-olderThan)
		for i := range threads {
			if threads[i].Archived && time.UnixMilli(threads[i].Updated).Before(cut) {
				ids = append(ids, threads[i].ID)
			}
		}
	}
	// parents first: a chat deleted with its parent counts as deleted
	depth := func(id string) int {
		d := 0
		for t := byID[id]; t != nil && t.ParentID != "" && d < 20; t, d = byID[t.ParentID], d+1 {
		}
		return d
	}
	slices.SortStableFunc(ids, func(a, b string) int { return depth(a) - depth(b) })
	taken := map[string]bool{}
	for _, id := range ids {
		if taken[id] {
			continue
		}
		t := byID[id]
		if t == nil {
			res.Skipped = append(res.Skipped, SkippedDelete{id, "not a chat of this project"})
			continue
		}
		all, err := e.subtree(t)
		if err != nil {
			return nil, err
		}
		if why := e.bulkGuard(all); why != "" {
			res.Skipped = append(res.Skipped, SkippedDelete{id, why})
			continue
		}
		res.roots = append(res.roots, id)
		for _, c := range all {
			if !taken[c.ID] {
				taken[c.ID] = true
				res.Deleted = append(res.Deleted, c.ID)
			}
		}
	}
	return res, nil
}

// bulkGuard: why an archived chat (with its helpers) can't go now.
func (e *Engine) bulkGuard(all []*store.Thread) string {
	t := all[0]
	switch {
	case t.Kind == "orchestrator" && t.ParentID == "":
		return "the project's main chat"
	case !t.Archived:
		return "not archived"
	}
	for _, c := range all {
		if working(c) || e.busy(c.ID) {
			return e.agentLabel(c.ID) + " is working"
		}
	}
	return ""
}

// DeleteArchived deletes what PlanArchiveDelete decided, checking each chat again first.
func (e *Engine) DeleteArchived(plan *ArchiveDeletion) {
	for _, id := range plan.roots {
		deleted, skipped, err := e.deleteTree(id, e.bulkGuard)
		switch {
		case err != nil:
			log.Printf("deleting archived chat %s: %v", id, err)
		case skipped != "":
			log.Printf("archived chat %s not deleted after all: %s", id, skipped)
		default:
			log.Printf("deleted archived chat %s (with %d helpers)", id, len(deleted)-1)
		}
	}
}

// ---- retention ----

const retentionKey = "retention_days"

// RetentionDays: archived chats are deleted this many days after they were archived or last
// active (whichever is later); 0: never.
func (e *Engine) RetentionDays() int {
	n, _ := strconv.Atoi(e.st.Setting(retentionKey))
	return max(0, n)
}

func (e *Engine) SetRetentionDays(days int) error {
	if days < 0 || days > 365 {
		return fmt.Errorf("between 1 and 365 days, or 0 for never")
	}
	return e.st.SetSetting(retentionKey, strconv.Itoa(days))
}

// applyRetention deletes archived chats that have been left alone longer than the
// retention setting allows (a sweep runs it). Only chats whose disk was checked and freed
// go: one with unsaved work kept stays and says so once; one not yet checked waits for the
// sweep. Never the main chat, one that isn't archived, or one that's working; a chat goes
// with its helpers only if they may all go.
func (e *Engine) applyRetention() {
	days := e.RetentionDays()
	if days == 0 {
		return
	}
	cut := time.Now().Add(-time.Duration(days) * 24 * time.Hour)
	threads, err := e.st.Threads("")
	if err != nil {
		return
	}
	byID := map[string]*store.Thread{}
	for i := range threads {
		byID[threads[i].ID] = &threads[i]
	}
	depth := func(t *store.Thread) int {
		d := 0
		for ; t != nil && t.ParentID != "" && d < 20; t, d = byID[t.ParentID], d+1 {
		}
		return d
	}
	old := func(t *store.Thread) bool { return t.Archived && time.UnixMilli(t.Updated).Before(cut) }
	var due []*store.Thread
	for i := range threads {
		if t := &threads[i]; old(t) && !(t.Kind == "orchestrator" && t.ParentID == "") {
			due = append(due, t)
		}
	}
	slices.SortStableFunc(due, func(a, b *store.Thread) int { return depth(a) - depth(b) })
	gone := map[string]bool{}
	guard := func(all []*store.Thread) string {
		for _, c := range all {
			switch {
			case c.Kind == "orchestrator" && c.ParentID == "":
				return "the project's main chat"
			case !old(c) || !e.quiet(c):
				return "not left alone long enough"
			case c.Disk != diskFreed:
				return "its workspace isn't known to be free of unsaved work"
			}
		}
		return ""
	}
	for _, t := range due {
		if gone[t.ID] {
			continue
		}
		if t.Disk == diskKept {
			e.retentionNotice(t, days)
			continue
		}
		if all, err := e.subtree(t); err != nil || guard(all) != "" {
			continue // (looked at without locks first: a chat starting holds its lock a while)
		}
		deleted, skipped, err := e.deleteTree(t.ID, guard)
		if err != nil || skipped != "" {
			continue
		}
		for _, id := range deleted {
			gone[id] = true
		}
		log.Printf("retention: deleted chat %s %q (archived over %d days) with %d helpers", t.ID, t.Title, days, len(deleted)-1)
	}
}

// retentionNotice says, once (until the chat changes), that a chat wasn't deleted because
// it holds unsaved work.
func (e *Engine) retentionNotice(t *store.Thread, days int) {
	evs, _ := e.st.RecentEvents(t.ID, []string{"error"}, 20)
	for _, ev := range evs {
		var p map[string]string
		if json.Unmarshal(ev.Payload, &p) == nil && p["kind"] == "retention" && ev.TS >= t.Updated {
			return
		}
	}
	why := fmt.Sprintf("Not deleted after %d days in the archive: its workspace holds unsaved work. Bring the chat back to save it, or delete it yourself.", days)
	e.Emit(t.ProjectID, t.ID, "error", map[string]string{"message": why, "kind": "retention"}, false)
	if t.ParentID != "" {
		if p, err := e.st.Thread(t.ParentID); err == nil {
			e.Emit(p.ProjectID, p.ID, "error", map[string]string{"message": e.agentLabel(t.ID) + ": " + why, "kind": "retention"}, false)
		}
	}
}
