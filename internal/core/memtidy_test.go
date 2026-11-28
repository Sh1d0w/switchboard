package core

import (
	"context"
	"encoding/json"
	"errors"
	"strings"
	"sync"
	"testing"
	"time"

	"switchboard/internal/store"
)

// tidyEnv: a project with two models and memory, on a clock the test moves. Its chats ask
// for a label no machine has, so the helpers a tidy starts never run a container (settle).
type tidyEnv struct {
	e          *Engine
	p          *store.Project
	big, small string
	mu         sync.Mutex
	now        time.Time
}

func newTidyEnv(t *testing.T) *tidyEnv {
	t.Helper()
	x := &tidyEnv{e: newTestEngine(t), now: time.Date(2026, 11, 2, 12, 0, 0, 0, time.Local)} // a Monday
	x.e.clock = func() time.Time { x.mu.Lock(); defer x.mu.Unlock(); return x.now }
	pv, err := x.e.st.CreateProvider("local", KindCompatible, "http://127.0.0.1:9/v1", "")
	if err != nil {
		t.Fatal(err)
	}
	_ = x.e.st.SyncModels(pv.ID, []string{"big", "small"}, nil)
	x.big, x.small = pv.ID+"/big", pv.ID+"/small"
	x.p = &store.Project{Name: "tidy", DefaultModel: x.big, MachineLabels: []string{"nowhere"}}
	if err := x.e.st.CreateProject(x.p); err != nil {
		t.Fatal(err)
	}
	if err := x.e.MemoryWrite(x.p.ID, "", "MEMORY.md", memBase, "seed"); err != nil {
		t.Fatal(err)
	}
	return x
}

func (x *tidyEnv) advance(d time.Duration) { x.mu.Lock(); x.now = x.now.Add(d); x.mu.Unlock() }

// active waits for the project's tidy to start (or not), and settles it.
func (x *tidyEnv) active(t *testing.T, want bool) *store.Thread {
	t.Helper()
	for i := 0; i < 100; i++ {
		if id := x.e.tidyState(x.p.ID).Active; (id != "") == want {
			if !want {
				return nil
			}
			return x.settle(t, id)
		}
		time.Sleep(10 * time.Millisecond)
	}
	t.Fatalf("tidy running: want %v", want)
	return nil
}

// settle waits for a helper's start to fail (no machine has its label), then makes it look
// like a helper waiting for its turn (idle, its task still to take).
func (x *tidyEnv) settle(t *testing.T, id string) *store.Thread {
	t.Helper()
	for i := 0; i < 200; i++ {
		th, err := x.e.st.Thread(id)
		if err != nil {
			t.Fatal(err)
		}
		if th.Status == "error" {
			x.e.setStatus(th, "idle")
			th, _ = x.e.st.Thread(id)
			return th
		}
		time.Sleep(10 * time.Millisecond)
	}
	t.Fatalf("helper %s never settled", id)
	return nil
}

func (x *tidyEnv) lastTidied(t *testing.T, mainID string) TidyResult {
	t.Helper()
	evs, err := x.e.st.RecentEvents(mainID, []string{"memory_tidied"}, 1)
	if err != nil || len(evs) == 0 {
		t.Fatalf("no memory_tidied line: %v", err)
	}
	var r TidyResult
	_ = json.Unmarshal(evs[0].Payload, &r)
	return r
}

func TestTidySpawnAndReport(t *testing.T) {
	x := newTidyEnv(t)
	e := x.e
	if err := e.SetMemoryTidySettings(x.p.ID, "weekly", x.small); err != nil {
		t.Fatal(err)
	}
	child, err := e.StartMemoryTidy(x.p.ID, "manual")
	if err != nil {
		t.Fatal(err)
	}
	child = x.settle(t, child.ID)
	main, _ := e.MainThread(x.p.ID)
	if child.Kind != "sub" || child.Role != "memory" || child.ModelID != x.small || child.ParentID != main.ID || child.Title != "Memory tidy · Nov 2" {
		t.Errorf("helper %+v", child)
	}
	r := e.tidyRunOf(child.ID)
	head, _ := git(e.memoryDir(x.p.ID), "rev-parse", "HEAD")
	if r == nil || r.Trigger != "manual" || r.Base != head {
		t.Errorf("run %+v", r)
	}
	mail, _ := e.st.PendingMail(child.ID)
	if mail != 1 {
		t.Errorf("task mail: %d", mail)
	}
	has := func(th *store.Thread, tool string) bool {
		for _, d := range e.toolsFor(th) {
			if d.Name == tool {
				return true
			}
		}
		return false
	}
	if !has(child, "memory_delete") || has(main, "memory_delete") {
		t.Error("memory_delete is the tidy's alone")
	}
	// its role is in its instructions (a restart with only an answer still knows it)
	m, _ := e.st.Model(child.ModelID)
	if pre := e.renderPreamble(x.p, child, m); !strings.Contains(pre, "You are this project's memory tidy") || !strings.Contains(pre, "6000 bytes") {
		t.Error("the tidy's instructions aren't in its preamble")
	}
	if pre := e.renderPreamble(x.p, main, m); strings.Contains(pre, "memory tidy") {
		t.Error("the main chat got the tidy's instructions")
	}
	if _, err := e.StartMemoryTidy(x.p.ID, "manual"); err == nil || !strings.Contains(err.Error(), "already running") {
		t.Errorf("a second tidy: %v", err)
	}

	// it works: a merge and a stale note, then reports
	_ = e.st.DropMail(child.ID) // (it took its task)
	_ = e.MemoryWrite(x.p.ID, "", "notes/old.md", "# Old\n", "user note")
	if err := e.AgentMemoryEdit(x.p.ID, child.ID, "MEMORY.md", "- The API listens on port 8080 (2026-11-05)", "", "tidy: stale", false); err != nil {
		t.Fatal(err)
	}
	if _, err := e.callTool(context.Background(), nil, child, "memory_delete", json.RawMessage(`{"path":"notes/old.md","reason":"nothing points to it"}`)); err != nil {
		t.Fatal(err)
	}
	if _, err := e.callTool(context.Background(), nil, main, "memory_delete", json.RawMessage(`{"path":"notes/x.md","reason":"x"}`)); err == nil {
		t.Error("the main chat deleted memory")
	}
	out, err := e.callTool(context.Background(), nil, child, "report", json.RawMessage(`{"result":"Removed the stale port.\nTidy: merged 0, removed 2, moved 0, questions 0"}`))
	if err != nil || !strings.HasPrefix(out, "Report delivered") {
		t.Fatalf("report: %q %v", out, err)
	}
	res := x.lastTidied(t, main.ID)
	after, _ := git(e.memoryDir(x.p.ID), "rev-parse", "HEAD")
	if res.Child != child.ID || res.Merged != 0 || res.Removed != 2 || res.Moved != 0 || res.Questions != 0 || res.Changes != 2 ||
		len(res.Commits) != 2 || res.Before != head || res.After != after {
		t.Errorf("result %+v", res)
	}
	if n, _ := e.st.PendingMail(main.ID); n != 0 {
		t.Error("the report woke the main chat's agent")
	}
	if cur, _ := e.st.Thread(child.ID); cur.DoneBy != child.ID || !cur.Archived || cur.Disk != diskFreed {
		t.Errorf("not marked done: by %q archived %v disk %q", cur.DoneBy, cur.Archived, cur.Disk)
	}
	if e.activeTidy(x.p.ID, e.tidyState(x.p.ID)) != "" {
		t.Error("still running")
	}
	e.tidyTurnEnded(child.ID, "end_turn") // its turn ends after the report: nothing more
	if evs, _ := e.st.RecentEvents(main.ID, []string{"chat_done", "memory_tidied"}, 10); len(evs) != 2 {
		t.Errorf("%d done/tidied events, want one of each", len(evs))
	}
	// the housekeeping model unset: the project's model
	_ = e.SetMemoryTidySettings(x.p.ID, "weekly", "")
	if next, err := e.StartMemoryTidy(x.p.ID, "manual"); err != nil || next.ModelID != x.big {
		t.Errorf("default model: %v %v", next, err)
	}
}

func TestTidyEndsWithoutReport(t *testing.T) {
	x := newTidyEnv(t)
	e := x.e
	child, err := e.StartMemoryTidy(x.p.ID, "manual")
	if err != nil {
		t.Fatal(err)
	}
	child = x.settle(t, child.ID)
	_ = e.st.DropMail(child.ID)
	if err := e.AgentMemoryEdit(x.p.ID, child.ID, "MEMORY.md", "- The API listens on port 8080 (2026-11-05)", "- The API listens on port 9090 (2026-11-02)", "tidy: port", false); err != nil {
		t.Fatal(err)
	}
	e.Emit(x.p.ID, child.ID, "question", map[string]string{"id": "ib_1", "text": "Keep the rule?"}, false)
	e.tidyTurnEnded(child.ID, "end_turn")
	main, _ := e.MainThread(x.p.ID)
	res := x.lastTidied(t, main.ID)
	if res.Changes != 1 || res.Merged != -1 || res.Questions != 1 {
		t.Errorf("result %+v", res)
	}
	if cur, _ := e.st.Thread(child.ID); cur.DoneBy != child.ID {
		t.Errorf("not marked done: %+v", cur)
	}
	// a turn that changed nothing more (the user kept the rule) says nothing more, and is done
	_ = e.SetArchived(child.ID, false) // (an answer brings it back)
	e.tidyTurnEnded(child.ID, "end_turn")
	if evs, _ := e.st.RecentEvents(main.ID, []string{"memory_tidied"}, 5); len(evs) != 1 {
		t.Errorf("%d lines", len(evs))
	}
	if cur, _ := e.st.Thread(child.ID); cur.DoneBy != child.ID {
		t.Errorf("a quiet round not marked done: %+v", cur)
	}
}

// A tidy whose turn failed (or was stopped) isn't a tidy: no line unless it changed memory,
// not marked done (to be looked at), no longer blocking the next, which still comes as due.
func TestTidyFailedTurn(t *testing.T) {
	x := newTidyEnv(t)
	e := x.e
	child, err := e.StartMemoryTidy(x.p.ID, "manual")
	if err != nil {
		t.Fatal(err)
	}
	child = x.settle(t, child.ID)
	_ = e.st.DropMail(child.ID)
	headBefore := e.tidyState(x.p.ID).Head
	e.tidyTurnEnded(child.ID, "error")
	main, _ := e.MainThread(x.p.ID)
	if evs, _ := e.st.RecentEvents(main.ID, []string{"memory_tidied"}, 5); len(evs) != 0 {
		t.Errorf("a failed tidy said it tidied: %d lines", len(evs))
	}
	if cur, _ := e.st.Thread(child.ID); cur.DoneBy != "" {
		t.Error("a failed tidy was freed")
	}
	s := e.tidyState(x.p.ID)
	if s.Active != "" || s.Head != headBefore {
		t.Errorf("state %+v", s)
	}
	if next, err := e.StartMemoryTidy(x.p.ID, "manual"); err != nil || next.ID == child.ID {
		t.Errorf("another tidy: %v", err)
	}
}

func TestTidyTriggers(t *testing.T) {
	t.Run("size, debounced to once a day", func(t *testing.T) {
		x := newTidyEnv(t)
		big := memBase + strings.Repeat("- filler entry number padding words\n", 250)
		_ = x.e.MemoryWrite(x.p.ID, "", "MEMORY.md", big, "big")
		child := x.active(t, true)
		if r := x.e.tidyRunOf(child.ID); r.Trigger != "size" {
			t.Errorf("trigger %q", r.Trigger)
		}
		x.e.finishTidy(child, "", false)
		x.active(t, false)
		_ = x.e.MemoryWrite(x.p.ID, "", "MEMORY.md", big+"- one more\n", "bigger")
		time.Sleep(50 * time.Millisecond)
		x.active(t, false) // within a day of the last
		x.advance(25 * time.Hour)
		_ = x.e.MemoryWrite(x.p.ID, "", "MEMORY.md", big+"- two more\n", "bigger")
		if next := x.active(t, true); next.ID == child.ID {
			t.Error("same tidy")
		}
	})
	t.Run("writes, not the tidy's own", func(t *testing.T) {
		x := newTidyEnv(t)
		for i := 0; i < tidyAutoWrites-2; i++ { // (the seed was one)
			_ = x.e.MemoryWrite(x.p.ID, "", "notes/n.md", strings.Repeat("x", i+1), "w")
		}
		time.Sleep(50 * time.Millisecond)
		x.active(t, false)
		_ = x.e.MemoryWrite(x.p.ID, "", "notes/n.md", "last", "w")
		child := x.active(t, true)
		if r := x.e.tidyRunOf(child.ID); r.Trigger != "writes" {
			t.Errorf("trigger %q", r.Trigger)
		}
		for i := 0; i < 3; i++ {
			_ = x.e.AgentMemoryWrite(x.p.ID, child.ID, "notes/n.md", strings.Repeat("y", i+1), "tidy", true)
		}
		_ = x.e.MemoryWrite(x.p.ID, "", "notes/n.md", "user", "w")
		if s := x.e.tidyState(x.p.ID); s.Writes != 1 {
			t.Errorf("writes counted: %d", s.Writes)
		}
	})
	t.Run("no model: quietly nothing", func(t *testing.T) {
		x := newTidyEnv(t)
		x.p.DefaultModel = ""
		_ = x.e.st.UpdateProject(x.p)
		if _, err := x.e.StartMemoryTidy(x.p.ID, "manual"); !errors.Is(err, ErrNoTidyModel) {
			t.Errorf("manual: %v", err)
		}
		x.e.autoTidy(x.p.ID, "size")
		x.active(t, false)
	})
}

func TestTidySchedule(t *testing.T) {
	x := newTidyEnv(t)
	e := x.e
	if s, _ := e.MemoryTidySettings(x.p.ID); s.Schedule != "weekly" {
		t.Errorf("default %q", s.Schedule)
	}
	e.tidySchedules() // first seen: counts from now, nothing runs
	x.active(t, false)
	if s, _ := e.MemoryTidySettings(x.p.ID); time.UnixMilli(s.NextRun).Weekday() != time.Sunday {
		t.Errorf("next run %v", time.UnixMilli(s.NextRun))
	}
	x.advance(5 * 24 * time.Hour) // Saturday
	e.tidySchedules()
	x.active(t, false)
	x.advance(2 * 24 * time.Hour) // Monday: Sunday's came round
	e.tidySchedules()
	child := x.active(t, true)
	if r := e.tidyRunOf(child.ID); r.Trigger != "schedule" {
		t.Errorf("trigger %q", r.Trigger)
	}
	e.finishTidy(child, "", false)
	// a week on, memory unchanged since: skipped
	x.advance(7 * 24 * time.Hour)
	e.tidySchedules()
	x.active(t, false)
	if s := e.tidyState(x.p.ID); s.Checked != x.e.now().UnixMilli() {
		t.Errorf("skip not noted: %+v", s)
	}
	// off: never, whatever changes
	if err := e.SetMemoryTidySettings(x.p.ID, "off", ""); err != nil {
		t.Fatal(err)
	}
	_ = e.MemoryWrite(x.p.ID, "", "notes/new.md", "# New\n", "w")
	x.advance(30 * 24 * time.Hour)
	e.tidySchedules()
	x.active(t, false)
	// monthly: from when it was chosen, on the 1st
	if err := e.SetMemoryTidySettings(x.p.ID, "monthly", ""); err != nil {
		t.Fatal(err)
	}
	if s, _ := e.MemoryTidySettings(x.p.ID); time.UnixMilli(s.NextRun).Day() != 1 {
		t.Errorf("monthly next %v", time.UnixMilli(s.NextRun))
	}
	x.advance(10 * 24 * time.Hour)
	e.tidySchedules()
	x.active(t, false)
	x.advance(25 * 24 * time.Hour)
	e.tidySchedules()
	x.active(t, true)
	if err := e.SetMemoryTidySettings(x.p.ID, "hourly", ""); err == nil {
		t.Error("bad timetable accepted")
	}
}

func TestMemoryRevert(t *testing.T) {
	x := newTidyEnv(t)
	e := x.e
	pid := x.p.ID
	head, _ := git(e.memoryDir(pid), "rev-parse", "HEAD")
	_ = e.AgentMemoryEdit(pid, "th_tidy", "MEMORY.md", "- The API listens on port 8080 (2026-11-05)\n", "", "tidy: stale", true)
	_ = e.AgentMemoryWrite(pid, "th_tidy", "notes/build.md", "# Build\n\nmake app\n", "tidy: moved", true)
	commits := e.tidyCommits(pid, "th_tidy", head)
	if len(commits) != 2 {
		t.Fatalf("commits %v", commits)
	}
	_ = e.MemoryWrite(pid, "", "notes/user.md", "# Mine\n", "user") // a change since: kept
	if _, err := e.MemoryRevert(pid, []string{"nope"}); err == nil {
		t.Error("bad commit accepted")
	}
	if _, err := e.MemoryRevert(pid, []string{strings.Repeat("a", 40)}); err == nil {
		t.Error("unknown commit accepted")
	}
	if _, err := e.MemoryRevert(pid, []string{commits[1], commits[0]}); err != nil { // (any order)
		t.Fatal(err)
	}
	if cur, _ := e.MemoryRead(pid, "MEMORY.md"); cur != memBase {
		t.Errorf("not restored:\n%s", cur)
	}
	if _, err := e.MemoryRead(pid, "notes/build.md"); !errors.Is(err, store.ErrNotFound) {
		t.Error("the tidy's note stayed")
	}
	if _, err := e.MemoryRead(pid, "notes/user.md"); err != nil {
		t.Error("a later change was lost")
	}
	if hits, _ := e.MemorySearch(context.Background(), pid, "port 8080", 3); len(hits) == 0 {
		t.Error("not re-indexed")
	}
	head, _ = git(e.memoryDir(pid), "rev-parse", "HEAD")
	if e.tidyState(pid).Head != head {
		t.Error("the next tidy would redo what was undone")
	}
	// again: nothing left to undo, nothing committed, the line still learns it
	if after, err := e.MemoryRevert(pid, commits); err != nil || after != head {
		t.Errorf("revert twice: %v %v", after, err)
	}
	if evs, _ := e.st.RecentEvents("", []string{"memory_reverted"}, 5); len(evs) < 2 {
		t.Errorf("revert events: %d", len(evs))
	}
	// a later change to the same lines: nothing is reverted
	head, _ = git(e.memoryDir(pid), "rev-parse", "HEAD")
	_ = e.AgentMemoryEdit(pid, "th_t2", "MEMORY.md", "port 8080", "port 9090", "tidy", true)
	c2 := e.tidyCommits(pid, "th_t2", head)
	_ = e.MemoryEdit(pid, "", "MEMORY.md", "port 9090", "port 7070", "user")
	before, _ := e.MemoryRead(pid, "MEMORY.md")
	if _, err := e.MemoryRevert(pid, c2); err == nil || !strings.Contains(err.Error(), "same places") {
		t.Errorf("conflict: %v", err)
	}
	if cur, _ := e.MemoryRead(pid, "MEMORY.md"); cur != before {
		t.Error("memory changed by a failed revert")
	}
	if st, _ := git(e.memoryDir(pid), "status", "--porcelain"); st != "" {
		t.Errorf("left dirty: %s", st)
	}
}
