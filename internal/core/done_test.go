package core

import (
	"context"
	"database/sql"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"

	"switchboard/internal/store"
)

// doneTree: the project's main chat, a helper with its own helper, and a sibling helper;
// the helpers have workspaces here. Workspaces are clean unless the test says otherwise.
type doneTree struct {
	e                         *Engine
	p                         *store.Project
	main, helper, grand, sibl *store.Thread
	mu                        sync.Mutex
	ws                        map[string][]RepoStatus
	errs                      map[string]error // the check fails (its machine is offline)
	checked                   []string
}

func newDoneTree(t *testing.T) *doneTree {
	t.Helper()
	e := newTestEngine(t)
	d := &doneTree{e: e, ws: map[string][]RepoStatus{}, errs: map[string]error{}}
	d.p = &store.Project{Name: "demo", Repos: []store.Repo{{Name: "app"}}}
	if err := e.st.CreateProject(d.p); err != nil {
		t.Fatal(err)
	}
	mk := func(parent *store.Thread, kind string) *store.Thread {
		th := &store.Thread{ProjectID: d.p.ID, Kind: kind, MachineID: store.LocalMachine}
		if parent != nil {
			th.ParentID = parent.ID
		}
		if err := e.st.CreateThread(th); err != nil {
			t.Fatal(err)
		}
		th.Branch = "sb/" + th.ID
		_ = e.st.SetThreadField(th.ID, "branch", th.Branch)
		if err := os.MkdirAll(filepath.Join(e.threadDir(th.ID), "work", "app"), 0o700); err != nil {
			t.Fatal(err)
		}
		return th
	}
	d.main = mk(nil, "orchestrator")
	d.helper = mk(d.main, "sub")
	d.grand = mk(d.helper, "sub")
	d.sibl = mk(d.main, "sub")
	e.checkWorkspace = func(_ context.Context, th *store.Thread) ([]RepoStatus, error) {
		d.mu.Lock()
		defer d.mu.Unlock()
		d.checked = append(d.checked, th.ID)
		if err := d.errs[th.ID]; err != nil {
			return nil, err
		}
		return d.ws[th.ID], nil
	}
	return d
}

func (d *doneTree) setWS(id string, r ...RepoStatus) {
	d.mu.Lock()
	d.ws[id] = r
	d.mu.Unlock()
}

func (d *doneTree) thread(t *testing.T, id string) *store.Thread {
	t.Helper()
	th, err := d.e.st.Thread(id)
	if err != nil {
		t.Fatal(err)
	}
	return th
}

// busy gives a chat a live runtime in the middle of a turn.
func (d *doneTree) busy(id string) *threadRT {
	rt := &threadRT{id: id, ch: make(chan struct{}), machine: store.LocalMachine, busy: true, started: time.Now()}
	rt.ctl = d.e.ctlHandler(rt)
	d.e.mu.Lock()
	d.e.rts[id] = rt
	d.e.mu.Unlock()
	return rt
}

func runFinished(t *testing.T, rt *threadRT) {
	t.Helper()
	req := httptest.NewRequest("POST", "/events", strings.NewReader(`[{"type":"run_finished","payload":{"stop_reason":"end_turn"}}]`))
	rec := httptest.NewRecorder()
	rt.ctl.ServeHTTP(rec, req)
	if rec.Code != http.StatusNoContent {
		t.Fatalf("run_finished: %d", rec.Code)
	}
}

func eventually(t *testing.T, what string, ok func() bool) {
	t.Helper()
	for end := time.Now().Add(5 * time.Second); time.Now().Before(end); time.Sleep(20 * time.Millisecond) {
		if ok() {
			return
		}
	}
	t.Fatalf("timed out waiting for: %s", what)
}

func chatDoneEvents(t *testing.T, e *Engine, threadID string) []map[string]string {
	t.Helper()
	evs, err := e.st.RecentEvents(threadID, []string{"chat_done"}, 50)
	if err != nil {
		t.Fatal(err)
	}
	var out []map[string]string
	for _, ev := range evs {
		var p map[string]string
		_ = json.Unmarshal(ev.Payload, &p)
		out = append(out, p)
	}
	return out
}

func hasEvent(evs []map[string]string, chat, by string) bool {
	for _, p := range evs {
		if p["chat"] == chat && p["by"] == by {
			return true
		}
	}
	return false
}

func TestMarkDoneFreesAtOnceWithHelpers(t *testing.T) {
	d := newDoneTree(t)
	res, err := d.e.MarkDone(context.Background(), d.helper.ID, "user", false)
	if err != nil {
		t.Fatal(err)
	}
	if len(res.Done) != 2 || len(res.Later) != 0 {
		t.Fatalf("result %+v, want the helper and its helper done now", res)
	}
	for _, id := range []string{d.helper.ID, d.grand.ID} {
		th := d.thread(t, id)
		if !th.Archived || th.DoneBy != "user" || th.Status != "done" {
			t.Errorf("%s: archived=%v done_by=%q status=%s", id, th.Archived, th.DoneBy, th.Status)
		}
		if exists(d.e.threadDir(id)) {
			t.Errorf("%s: workspace not freed at once", id)
		}
	}
	if !hasEvent(chatDoneEvents(t, d.e, d.helper.ID), d.helper.ID, "user") || !hasEvent(chatDoneEvents(t, d.e, d.main.ID), d.helper.ID, "user") {
		t.Error("chat_done not shown on the chat and its parent")
	}
	if !hasEvent(chatDoneEvents(t, d.e, d.grand.ID), d.grand.ID, "user") || !hasEvent(chatDoneEvents(t, d.e, d.helper.ID), d.grand.ID, "user") {
		t.Error("the helper's helper: chat_done not shown on it and its parent")
	}
	if th := d.thread(t, d.sibl.ID); th.Archived || !exists(d.e.threadDir(th.ID)) {
		t.Error("a sibling was touched")
	}
	// A message brings it back like any archived chat: no longer done.
	if err := d.e.SetArchived(d.helper.ID, false); err != nil {
		t.Fatal(err)
	}
	if th := d.thread(t, d.helper.ID); th.Archived || th.DoneBy != "" || d.e.doneRequest(th.ID) != nil {
		t.Errorf("brought back: archived=%v done_by=%q", th.Archived, th.DoneBy)
	}
}

func TestMarkDoneRefusals(t *testing.T) {
	d := newDoneTree(t)
	if _, err := d.e.MarkDone(context.Background(), d.main.ID, "user", false); !errors.Is(err, ErrMainChat) {
		t.Errorf("main chat: %v", err)
	}
	_ = d.e.st.SetThreadStatus(d.grand.ID, "running")
	var ref *DoneRefusal
	if _, err := d.e.MarkDone(context.Background(), d.helper.ID, "user", false); !errors.As(err, &ref) || !strings.Contains(err.Error(), "still working") {
		t.Errorf("a working helper: %v", err)
	}
	_ = d.e.st.SetThreadStatus(d.grand.ID, "idle")

	d.setWS(d.grand.ID, RepoStatus{Repo: "app", Files: []string{"M main.go", "?? notes.txt"}})
	_, err := d.e.MarkDone(context.Background(), d.helper.ID, "user", false)
	if !errors.As(err, &ref) || len(ref.Uncommitted) != 1 || ref.Uncommitted[0].Chat != d.grand.ID || ref.Uncommitted[0].Repo != "app" ||
		strings.Join(ref.Uncommitted[0].Files, ",") != "M main.go,?? notes.txt" || !strings.Contains(err.Error(), "isn't committed") {
		t.Fatalf("uncommitted work: %v %+v", err, ref)
	}
	for _, id := range []string{d.helper.ID, d.grand.ID} {
		if th := d.thread(t, id); th.Archived || th.DoneBy != "" || !exists(d.e.threadDir(id)) {
			t.Errorf("%s changed although marking done was refused", id)
		}
	}
	// The user chose to discard it.
	if _, err := d.e.MarkDone(context.Background(), d.helper.ID, "user", true); err != nil {
		t.Fatal(err)
	}
	if exists(d.e.threadDir(d.grand.ID)) || d.thread(t, d.grand.ID).DoneBy != "user" {
		t.Error("discard didn't free it")
	}
}

func TestMarkDoneNeedsThePublishedBranch(t *testing.T) {
	d := newDoneTree(t)
	head, other := strings.Repeat("a", 40), strings.Repeat("b", 40)
	ref := filepath.Join(d.e.mirrorPath(d.p.ID, "app"), "refs", "heads", d.sibl.Branch)
	if err := os.MkdirAll(filepath.Dir(ref), 0o700); err != nil {
		t.Fatal(err)
	}
	_ = os.WriteFile(ref, []byte(other+"\n"), 0o600) // the publish didn't get here
	d.setWS(d.sibl.ID, RepoStatus{Repo: "app", Head: head, Files: []string{}})
	var refusal *DoneRefusal
	if _, err := d.e.MarkDone(context.Background(), d.sibl.ID, "user", false); !errors.As(err, &refusal) || !strings.Contains(err.Error(), "isn't published") {
		t.Fatalf("unpublished commit: %v", err)
	}
	_ = os.Remove(ref) // never reached Switchboard (a machine's publish failed)
	if _, err := d.e.MarkDone(context.Background(), d.sibl.ID, "user", false); !errors.As(err, &refusal) || !strings.Contains(err.Error(), "has no copy") {
		t.Fatalf("branch not on the control plane: %v", err)
	}
	d.setWS(d.sibl.ID, RepoStatus{Repo: "app", Head: head, Stashes: 1, Files: []string{}})
	if _, err := d.e.MarkDone(context.Background(), d.sibl.ID, "user", false); !errors.As(err, &refusal) || !strings.Contains(err.Error(), "stash") {
		t.Fatalf("a stash: %v", err)
	}
	_ = os.WriteFile(ref, []byte(head+"\n"), 0o600)
	d.setWS(d.sibl.ID, RepoStatus{Repo: "app", Head: head, Files: []string{}})
	if _, err := d.e.MarkDone(context.Background(), d.sibl.ID, "user", false); err != nil {
		t.Fatalf("published: %v", err)
	}
}

func TestMarkDoneToolAncestry(t *testing.T) {
	d := newDoneTree(t)
	ctx := context.Background()
	call := func(from *store.Thread, args string) (string, error) {
		return d.e.callTool(ctx, nil, d.thread(t, from.ID), "mark_done", json.RawMessage(args))
	}
	if _, err := call(d.sibl, `{"chat":"`+d.grand.ID+`"}`); err == nil {
		t.Error("a sibling's helper was marked done")
	}
	if _, err := call(d.grand, `{"chat":"`+d.helper.ID+`"}`); err == nil {
		t.Error("a helper marked its parent done")
	}
	if _, err := call(d.main, `{}`); err == nil {
		t.Error("the orchestrator marked itself done")
	}
	if _, err := call(d.main, `{"chat":"`+d.main.ID+`"}`); err == nil {
		t.Error("the orchestrator marked itself done by id")
	}
	if d.thread(t, d.grand.ID).Archived || d.thread(t, d.helper.ID).Archived {
		t.Fatal("refused calls changed something")
	}
	_ = d.e.st.SetThreadStatus(d.grand.ID, "running")
	if _, err := call(d.main, `{"chat":"`+d.grand.ID+`"}`); err == nil || !strings.Contains(err.Error(), "still working") {
		t.Errorf("a working descendant: %v", err)
	}
	_ = d.e.st.SetThreadStatus(d.grand.ID, "idle")
	out, err := call(d.main, `{"chat":"`+d.grand.ID+`"}`) // a grandchild is the orchestrator's too
	if err != nil || !strings.Contains(out, d.grand.ID) {
		t.Fatalf("own descendant: %q %v", out, err)
	}
	if th := d.thread(t, d.grand.ID); th.DoneBy != d.main.ID || exists(d.e.threadDir(th.ID)) {
		t.Errorf("done_by=%q", th.DoneBy)
	}
	if !hasEvent(chatDoneEvents(t, d.e, d.helper.ID), d.grand.ID, d.main.ID) {
		t.Error("chat_done (by the orchestrator) not on the parent")
	}
}

// Marked done during a turn: nothing is freed until the turn ended and the branch is
// published; a failed check then keeps everything.
func TestMarkDoneWaitsForTheTurn(t *testing.T) {
	d := newDoneTree(t)
	rt := d.busy(d.helper.ID)
	_ = d.e.st.SetThreadStatus(d.helper.ID, "running")
	out, err := d.e.callTool(context.Background(), rt, d.thread(t, d.helper.ID), "mark_done", nil)
	if err != nil || !strings.Contains(out, "End your turn") {
		t.Fatalf("%q %v", out, err)
	}
	h := d.thread(t, d.helper.ID)
	if !h.Archived || h.DoneBy != "" || !exists(d.e.threadDir(h.ID)) || d.e.doneRequest(h.ID) == nil {
		t.Fatalf("mid-turn: archived=%v done_by=%q workspace=%v", h.Archived, h.DoneBy, exists(d.e.threadDir(h.ID)))
	}
	if g := d.thread(t, d.grand.ID); g.DoneBy != d.helper.ID || exists(d.e.threadDir(g.ID)) {
		t.Error("its idle helper wasn't freed at once")
	}
	runFinished(t, rt)
	eventually(t, "freed after the turn", func() bool {
		th, _ := d.e.st.Thread(d.helper.ID)
		return th.DoneBy == d.helper.ID && !exists(d.e.threadDir(d.helper.ID))
	})
	if !hasEvent(chatDoneEvents(t, d.e, d.main.ID), d.helper.ID, d.helper.ID) {
		t.Error("chat_done not on the parent")
	}

	// Again with the sibling, whose turn ends with uncommitted work.
	rt = d.busy(d.sibl.ID)
	if _, err := d.e.callTool(context.Background(), rt, d.thread(t, d.sibl.ID), "mark_done", nil); err != nil {
		t.Fatal(err)
	}
	d.setWS(d.sibl.ID, RepoStatus{Repo: "app", Files: []string{"M late.go"}})
	runFinished(t, rt)
	eventually(t, "the request dropped", func() bool { return d.e.doneRequest(d.sibl.ID) == nil })
	s := d.thread(t, d.sibl.ID)
	if !s.Archived || s.DoneBy != "" || !exists(d.e.threadDir(s.ID)) {
		t.Errorf("after a failed check: archived=%v done_by=%q workspace=%v", s.Archived, s.DoneBy, exists(d.e.threadDir(s.ID)))
	}
	evs, _ := d.e.st.RecentEvents(s.ID, []string{"error"}, 5)
	if len(evs) == 0 || !strings.Contains(string(evs[0].Payload), "late.go") {
		t.Error("no error event explaining why")
	}
	// Archived and long idle, it would be swept: the kept workspace stays (here and on machines).
	d.age(t, s.ID)
	if !finished(d.thread(t, s.ID)) || !d.e.holdsWork(s.ID) {
		t.Fatal("test setup: should be finished and kept")
	}
	d.e.reclaimIfFinished(s.ID)
	if !exists(d.e.threadDir(s.ID)) {
		t.Error("the sweep freed a workspace Done refused to free")
	}
	_ = d.e.SetArchived(s.ID, false) // brought back: the usual rules again
	if d.e.holdsWork(s.ID) {
		t.Error("still kept after coming back")
	}
}

// age makes a chat look idle for long (finished, if archived).
func (d *doneTree) age(t *testing.T, id string) {
	t.Helper()
	db, err := sql.Open("sqlite", "file:"+filepath.Join(d.e.cfg.DataDir, "db"))
	if err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	if _, err := db.Exec(`UPDATE threads SET updated=0 WHERE id=?`, id); err != nil {
		t.Fatal(err)
	}
}

func (d *doneTree) checks(id string) int {
	d.mu.Lock()
	defer d.mu.Unlock()
	n := 0
	for _, c := range d.checked {
		if c == id {
			n++
		}
	}
	return n
}

func errorEvents(t *testing.T, e *Engine, threadID string) int {
	t.Helper()
	evs, err := e.st.RecentEvents(threadID, []string{"error"}, 50)
	if err != nil {
		t.Fatal(err)
	}
	return len(evs)
}

// The ten-minute sweep checks a finished chat like Done does: unsaved work keeps the
// workspace, said once on the chat and its parent, and it isn't asked again.
func TestSweepKeepsUnsavedWork(t *testing.T) {
	d := newDoneTree(t)
	s := d.sibl
	_ = d.e.SetArchived(s.ID, true) // a helper that reported
	d.setWS(s.ID, RepoStatus{Repo: "app", Files: []string{"?? results.csv"}})
	d.age(t, s.ID)
	d.e.reclaimIfFinished(s.ID)
	if !exists(d.e.threadDir(s.ID)) {
		t.Fatal("the sweep freed unsaved work")
	}
	if errorEvents(t, d.e, s.ID) != 1 || errorEvents(t, d.e, d.main.ID) != 1 {
		t.Fatalf("want one notice on the chat and one on its parent: %d, %d", errorEvents(t, d.e, s.ID), errorEvents(t, d.e, d.main.ID))
	}
	evs, _ := d.e.st.RecentEvents(s.ID, []string{"error"}, 1)
	if !strings.Contains(string(evs[0].Payload), "kept") || !strings.Contains(string(evs[0].Payload), "results.csv") {
		t.Errorf("notice: %s", evs[0].Payload)
	}
	if !d.e.machineKeeps(d.thread(t, s.ID)) {
		t.Error("its machine would drop the kept copy")
	}
	n := d.checks(s.ID)
	d.e.reclaimIfFinished(s.ID)
	if d.checks(s.ID) != n || errorEvents(t, d.e, s.ID) != 1 || !exists(d.e.threadDir(s.ID)) {
		t.Error("a kept chat was checked (or announced) again")
	}
	// Done with its work discarded frees it.
	if _, err := d.e.MarkDone(context.Background(), s.ID, "user", true); err != nil {
		t.Fatal(err)
	}
	if exists(d.e.threadDir(s.ID)) || d.e.holdsWork(s.ID) {
		t.Error("discarded, but still kept")
	}
}

// A chat on a machine that's offline isn't freed (its machine keeps the copy) and is checked
// again next time; once checked and freed, it's done with.
func TestSweepWaitsForAnOfflineMachine(t *testing.T) {
	d := newDoneTree(t)
	s := d.sibl
	_ = d.e.st.SetThreadMachine(s.ID, "m_remote")
	_ = os.RemoveAll(d.e.threadDir(s.ID)) // its workspace is on that machine
	_ = d.e.SetArchived(s.ID, true)
	d.age(t, s.ID)
	d.mu.Lock()
	d.errs[s.ID] = errors.New("its machine is offline")
	d.mu.Unlock()
	d.e.reclaimIfFinished(s.ID)
	if d.checks(s.ID) != 1 || d.e.holdsWork(s.ID) || errorEvents(t, d.e, s.ID) != 0 || !d.e.machineKeeps(d.thread(t, s.ID)) {
		t.Fatal("offline: should be left for next time, kept on its machine, without a notice")
	}
	d.mu.Lock()
	delete(d.errs, s.ID)
	d.mu.Unlock()
	d.e.reclaimIfFinished(s.ID)
	if d.checks(s.ID) != 2 || d.e.machineKeeps(d.thread(t, s.ID)) {
		t.Fatal("back online and clean: should be freed, and its machine may drop it")
	}
	d.e.reclaimIfFinished(s.ID)
	if d.checks(s.ID) != 2 {
		t.Error("a freed chat's machine was asked again")
	}
	_ = d.e.SetArchived(s.ID, false) // works again: a fresh workspace, checked again later
	if !d.e.machineKeeps(d.thread(t, s.ID)) {
		t.Error("brought back, but its machine would drop it")
	}
}

// A chat reopened after its workspace was freed continues from its own published branch
// (the runner's prepareWorkspace, run in the base image), not from its parent's.
func TestReopenedChatStartsFromItsBranch(t *testing.T) {
	needDocker(t)
	e := newTestEngine(t)
	image, _, err := e.EnsureBaseImage(context.Background(), func(string) {})
	if err != nil {
		t.Skip("no base image: ", err)
	}
	runner, _ := filepath.Abs("../../runner")
	repos := t.TempDir()
	if err := seedRepo(t.TempDir(), filepath.Join(repos, "app.git"), "app"); err != nil {
		t.Fatal(err)
	}
	seed := filepath.Join(t.TempDir(), "seed")
	mustGit(t, "", "clone", "-q", filepath.Join(repos, "app.git"), seed)
	for _, b := range []string{"sb/parent", "sb/x"} {
		mustGit(t, seed, "checkout", "-q", "-B", b, "origin/main")
		mustGit(t, seed, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "--allow-empty", "-m", "on "+b)
		mustGit(t, seed, "push", "-q", "origin", b)
	}
	tips := map[string]string{"sb/x": mustGit(t, seed, "rev-parse", "sb/x"), "sb/parent": mustGit(t, seed, "rev-parse", "sb/parent")}
	for branch, want := range map[string]string{"sb/x": tips["sb/x"], "sb/new": tips["sb/parent"]} {
		work := t.TempDir()
		_, err := docker(context.Background(), "run", "--rm", "--pull=never", "--network", "none", "--user", fmt.Sprintf("%d:%d", os.Getuid(), os.Getgid()),
			"-e", "HOME=/tmp", "-e", "SB_THREAD=x", "-e", "SB_BRANCH="+branch, "-e", `SB_REPOS=[{"name":"app","base":"sb/parent"}]`,
			"-v", repos+":/sb/repos", "-v", work+":/work", "-v", runner+":/sb/runner:ro", "-w", "/work", image,
			"node", "-e", `import("/sb/runner/git.ts").then(m => m.prepareWorkspace()).then(p => { if (p.length) { console.error(p); process.exit(1) } })`)
		if err != nil {
			t.Fatal(err)
		}
		if got := mustGit(t, filepath.Join(work, "app"), "rev-parse", "HEAD"); got != want {
			t.Errorf("%s starts at %s, want %s", branch, got, want)
		}
	}
}

// Marking itself done with uncommitted work is refused at once, with the files.
func TestMarkDoneSelfRefusesUncommitted(t *testing.T) {
	d := newDoneTree(t)
	rt := d.busy(d.sibl.ID)
	d.setWS(d.sibl.ID, RepoStatus{Repo: "app", Files: []string{"?? draft.md"}})
	_, err := d.e.callTool(context.Background(), rt, d.thread(t, d.sibl.ID), "mark_done", nil)
	if err == nil || !strings.Contains(err.Error(), "draft.md") {
		t.Fatalf("%v", err)
	}
	if th := d.thread(t, d.sibl.ID); th.Archived || d.e.doneRequest(th.ID) != nil {
		t.Error("refused, but marked")
	}
}

func TestParseWorkspace(t *testing.T) {
	sep := "SB-x"
	sha := strings.Repeat("c", 40)
	out := sep + " app\n" + sha + "\n1\n2\n M main.go\n?? new file.txt\n" + sep + " empty\n\n0\n0\n" + sep + "\n"
	got, err := parseWorkspace(out, sep)
	if err != nil || len(got) != 2 {
		t.Fatalf("%+v %v", got, err)
	}
	if a := got[0]; a.Repo != "app" || a.Head != sha || a.Others != 1 || a.Stashes != 2 || strings.Join(a.Files, "|") != "M main.go|?? new file.txt" {
		t.Errorf("%+v", a)
	}
	if b := got[1]; b.Repo != "empty" || b.Head != "" || len(b.Files) != 0 {
		t.Errorf("%+v", b)
	}
	if _, err := parseWorkspace(sep+" app\n"+sha+"\n", sep); err == nil {
		t.Error("cut-off output accepted")
	}
}

// The real check, in a container, on a real workspace.
func TestWorkspaceStatus(t *testing.T) {
	needDocker(t)
	e := newTestEngine(t)
	image, _, err := e.EnsureBaseImage(context.Background(), func(string) {})
	if err != nil {
		t.Skip("no base image: ", err)
	}
	mirror := filepath.Join(t.TempDir(), "app.git")
	mustGit(t, "", "init", "-q", "--bare", mirror)
	work := filepath.Join(t.TempDir(), "work")
	repo := filepath.Join(work, "app")
	mustGit(t, "", "clone", "-q", mirror, repo)
	mustGit(t, repo, "checkout", "-q", "-b", "sb/x")
	_ = os.WriteFile(filepath.Join(repo, ".gitignore"), []byte("node_modules/\n"), 0o644)
	mustGit(t, repo, "add", "-A")
	mustGit(t, repo, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", "one")
	mustGit(t, repo, "push", "-q", "origin", "sb/x")
	_ = os.MkdirAll(filepath.Join(repo, "node_modules"), 0o755)
	_ = os.WriteFile(filepath.Join(repo, "node_modules", "x.js"), []byte("x"), 0o644) // ignored: fine
	got, err := WorkspaceStatus(context.Background(), image, os.Getuid(), os.Getgid(), work)
	if err != nil || len(got) != 1 || got[0].Others != 0 || got[0].Stashes != 0 || len(got[0].Files) != 0 || !ValidSHA(got[0].Head) {
		t.Fatalf("clean: %+v %v", got, err)
	}
	_ = os.WriteFile(filepath.Join(repo, "notes.txt"), []byte("x"), 0o644)
	_ = os.WriteFile(filepath.Join(repo, ".gitignore"), []byte("node_modules/\nmore\n"), 0o644)
	mustGit(t, repo, "checkout", "-q", "-b", "side")
	mustGit(t, repo, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "--allow-empty", "-m", "two")
	mustGit(t, repo, "checkout", "-q", "sb/x")
	got, err = WorkspaceStatus(context.Background(), image, os.Getuid(), os.Getgid(), work)
	if err != nil || len(got) != 1 || got[0].Others != 1 || strings.Join(got[0].Files, "|") != "M .gitignore|?? notes.txt" {
		t.Fatalf("dirty: %+v %v", got, err)
	}
	if got, err := WorkspaceStatus(context.Background(), image, os.Getuid(), os.Getgid(), filepath.Join(work, "missing")); err != nil || got != nil {
		t.Errorf("no workspace: %+v %v", got, err)
	}
}
