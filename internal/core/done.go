package core

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"switchboard/internal/store"
)

// Done: the user (or the agent that ran a job, once the user confirmed it was delivered)
// says a chat is finished. Its disk is freed at once rather than after finishedAfter, with
// its finished helpers: see cleanup.go for what stays. Nothing is freed while a workspace
// holds work its published branch doesn't (or while Switchboard can't tell), and a chat in
// the middle of a turn is freed only after that turn ends and its branch is published.

// ErrMainChat: the project's orchestrator stays.
var ErrMainChat = errors.New("the project's main chat can't be marked done")

// DoneRefusal is why a chat can't be marked done now; Uncommitted lists unsaved work.
type DoneRefusal struct {
	Reason      string        `json:"error"`
	Uncommitted []Uncommitted `json:"uncommitted,omitempty"`
}

func (r *DoneRefusal) Error() string { return r.Reason }

// Uncommitted is work in one repository of a chat's workspace that would be lost.
type Uncommitted struct {
	Chat  string   `json:"chat"`
	Repo  string   `json:"repo"`
	Files []string `json:"files"` // git status lines ("M app.go", "?? notes.txt") and unpublished commits
}

// DoneResult: chats freed now, and chats freed once their current turn ends.
type DoneResult struct {
	Done  []string `json:"done"`
	Later []string `json:"later"`
}

type doneRequest struct {
	By      string `json:"by"`
	Discard bool   `json:"discard,omitempty"`
}

func doneKey(id string) string { return "done:" + id }

// keepKey marks a chat whose Done was refused after its turn: its workspace stays (the
// sweep and machines' clean-up leave it alone) until it's brought back or marked done again.
func keepKey(id string) string { return "keep:" + id }

// freedKey marks an archived chat whose disk was freed after the check (so the sweep
// doesn't ask its machine again, and the machine may drop its copy).
func freedKey(id string) string { return "freed:" + id }

// free reclaims a finished chat that was checked (or the user discarded its work).
func (e *Engine) free(t *store.Thread) {
	e.reclaim(t)
	_ = e.st.SetSetting(keepKey(t.ID), "")
	_ = e.st.SetSetting(freedKey(t.ID), "1")
}

// keepWork keeps a finished chat's workspace (unsaved work in it) and says why, once: on
// the chat, its parent, and the agent that asked for Done.
func (e *Engine) keepWork(t *store.Thread, why string, also ...string) {
	_ = e.st.SetSetting(keepKey(t.ID), "1")
	e.Emit(t.ProjectID, t.ID, "error", map[string]string{"message": why}, false)
	shown := map[string]bool{t.ID: true}
	for _, id := range append([]string{t.ParentID}, also...) {
		if id == "" || id == "user" || shown[id] {
			continue
		}
		shown[id] = true
		if x, err := e.st.Thread(id); err == nil {
			e.Emit(x.ProjectID, x.ID, "error", map[string]string{"message": e.agentLabel(t.ID) + ": " + why}, false)
		}
	}
}

// holdsWork: a chat's workspace must stay for now, even though it's archived.
func (e *Engine) holdsWork(id string) bool {
	return e.st.Setting(keepKey(id)) != "" || e.doneRequest(id) != nil
}

func (e *Engine) doneRequest(id string) *doneRequest {
	var r doneRequest
	if json.Unmarshal([]byte(e.st.Setting(doneKey(id))), &r) != nil || r.By == "" {
		return nil
	}
	return &r
}

// clearDone forgets a chat's done mark and request (it's back at work).
func (e *Engine) clearDone(t *store.Thread) {
	for _, k := range []string{doneKey(t.ID), keepKey(t.ID), freedKey(t.ID)} {
		if e.st.Setting(k) != "" {
			_ = e.st.SetSetting(k, "")
		}
	}
	if t.DoneBy != "" {
		_ = e.st.SetThreadField(t.ID, "done_by", "")
		t.DoneBy = ""
	}
}

func (e *Engine) busy(id string) bool {
	rt := e.liveRuntime(id)
	if rt == nil {
		return false
	}
	rt.mu.Lock()
	defer rt.mu.Unlock()
	return rt.busy
}

func working(t *store.Thread) bool { return t.Status == "running" || t.Status == "starting" }

// MarkDone marks a chat and its helpers done. by is "user" or the id of the agent's chat
// (itself, or an ancestor: the tool checks). discard (the user's choice) frees workspaces
// even with unsaved work in them.
func (e *Engine) MarkDone(ctx context.Context, id, by string, discard bool) (*DoneResult, error) {
	t, err := e.st.Thread(id)
	if err != nil {
		return nil, err
	}
	if t.Kind == "orchestrator" && t.ParentID == "" {
		return nil, ErrMainChat
	}
	all := []*store.Thread{t}
	for i := 0; i < len(all); i++ {
		kids, err := e.st.Children(all[i].ID)
		if err != nil {
			return nil, err
		}
		for k := range kids {
			all = append(all, &kids[k])
		}
	}
	var now, later []*store.Thread
	for _, c := range all {
		if c.DoneBy != "" {
			continue // already done
		}
		if working(c) && !(c == t && (by == "user" || by == t.ID)) {
			return nil, &DoneRefusal{Reason: fmt.Sprintf("%s is still working: wait for it to finish (or stop it) first", e.agentLabel(c.ID))}
		}
		if e.busy(c.ID) { // in a turn: its branch is published when the turn ends
			later = append(later, c)
		} else {
			now = append(now, c)
		}
	}
	if len(now)+len(later) == 0 {
		return &DoneResult{Done: []string{}, Later: []string{}}, nil
	}
	check := now
	if by == t.ID && e.busy(t.ID) { // an agent marking itself has just published: tell it now
		check = append(append([]*store.Thread{}, now...), t)
	}
	unlock := e.lockStarts(now) // nothing starts them between the check and freeing them
	defer func() {
		unlock()
		for _, c := range now { // a message that came meanwhile found them locked
			if n, _ := e.st.PendingMail(c.ID); n > 0 {
				e.wake(c.ID)
			}
		}
	}()
	if !discard {
		var work []Uncommitted
		for _, c := range check {
			w, err := e.unsaved(ctx, c)
			if err != nil {
				return nil, &DoneRefusal{Reason: fmt.Sprintf("Can't check %s for unsaved work: %v", e.agentLabel(c.ID), err)}
			}
			work = append(work, w...)
		}
		if len(work) > 0 {
			return nil, &DoneRefusal{Reason: unsavedReason(work), Uncommitted: work}
		}
	}
	req, _ := json.Marshal(doneRequest{By: by, Discard: discard})
	res := &DoneResult{Done: []string{}, Later: []string{}}
	for _, c := range append(later, now...) {
		if err := e.st.SetSetting(doneKey(c.ID), string(req)); err != nil {
			return nil, err
		}
		if err := e.SetArchived(c.ID, true); err != nil {
			return nil, err
		}
	}
	for _, c := range later { // freed by finishDone when the turn ends (run_finished)
		res.Later = append(res.Later, c.ID)
		if c == t && by == "user" && working(c) {
			if rt := e.liveRuntime(c.ID); rt != nil {
				rt.push(Command{Type: "cancel"}) // not Stop: the runner still publishes, and mail stays
			}
		}
	}
	for _, c := range now {
		if e.completeDone(ctx, c.ID, false) {
			res.Done = append(res.Done, c.ID)
		} else {
			res.Later = append(res.Later, c.ID) // started a turn meanwhile
		}
	}
	return res, nil
}

// finishDone frees a chat whose done request waited for its turn to end.
func (e *Engine) finishDone(id string) {
	if e.doneRequest(id) == nil {
		return
	}
	l := e.lock("start:" + id)
	l.Lock()
	freed := false
	defer func() {
		if n, _ := e.st.PendingMail(id); freed && n > 0 {
			e.wake(id)
		}
	}()
	defer l.Unlock()
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Minute)
	defer cancel()
	freed = e.completeDone(ctx, id, true)
}

// completeDone frees a chat with a done request, under its start lock. check: look for
// unsaved work first (MarkDone has just looked); if there is any, or it can't be looked
// at, the request is dropped and the chat stays archived with its workspace.
func (e *Engine) completeDone(ctx context.Context, id string, check bool) bool {
	t, err := e.st.Thread(id)
	req := e.doneRequest(id)
	if err != nil || req == nil {
		return false
	}
	if !t.Archived || e.busy(id) {
		return false // brought back, or a turn started: its run_finished comes back here
	}
	if n, _ := e.st.PendingMail(id); n > 0 {
		return false
	}
	if check && !req.Discard {
		work, err := e.unsaved(ctx, t)
		if err != nil || len(work) > 0 {
			_ = e.st.SetSetting(doneKey(id), "")
			why := "Not marked done: "
			if err != nil {
				why += "Switchboard can't check its workspace for unsaved work (" + err.Error() + ")."
			} else {
				why += unsavedReason(work)
			}
			e.keepWork(t, why+" The chat is archived with its workspace kept.", req.By)
			return false
		}
	}
	e.free(t)
	_ = e.st.SetSetting(doneKey(id), "")
	_ = e.st.SetThreadField(id, "done_by", req.By)
	t.DoneBy = req.By
	if !working(t) {
		e.setStatus(t, "done")
	}
	e.Emit(t.ProjectID, t.ID, "thread", t, false)
	payload := map[string]string{"chat": t.ID, "by": req.By}
	e.Emit(t.ProjectID, t.ID, "chat_done", payload, false)
	if t.ParentID != "" {
		e.Emit(t.ProjectID, t.ParentID, "chat_done", payload, false)
	}
	return true
}

func unsavedReason(work []Uncommitted) string {
	var parts []string
	for _, w := range work {
		files := w.Files
		if len(files) > 10 {
			files = append(files[:10:10], fmt.Sprintf("and %d more", len(w.Files)-10))
		}
		parts = append(parts, fmt.Sprintf("%s in %s: %s", w.Chat, w.Repo, strings.Join(files, ", ")))
	}
	return "There is work that isn't committed and published (" + strings.Join(parts, "; ") + "). Commit it (and end the turn so it's published) first."
}

// isDescendant: t is under ancestor (not ancestor itself).
func (e *Engine) isDescendant(t *store.Thread, ancestor string) bool {
	for cur, d := t, 0; cur.ParentID != "" && d < 20; d++ {
		if cur.ParentID == ancestor {
			return true
		}
		p, err := e.st.Thread(cur.ParentID)
		if err != nil {
			return false
		}
		cur = p
	}
	return false
}

// markDoneTool is switchboard_mark_done: an agent marks itself (helpers only) or one of
// its own descendants done.
func (e *Engine) markDoneTool(ctx context.Context, t *store.Thread, chat string) (string, error) {
	target := t
	if chat != "" && chat != t.ID {
		c, err := e.st.Thread(chat)
		if err != nil || !e.isDescendant(c, t.ID) {
			return "", fmt.Errorf("you can mark only yourself or your own helpers (and theirs) done; %q isn't one of them", chat)
		}
		target = c
	} else if t.Kind != "sub" {
		return "", fmt.Errorf("only a helper can mark itself done; give the id of one of your helpers as chat")
	}
	res, err := e.MarkDone(ctx, target.ID, t.ID, false)
	if err != nil {
		return "", err
	}
	if target == t {
		return "Marked done. Your workspace is freed once this turn ends (if all your work is committed and published by then). End your turn now.", nil
	}
	out := "Marked done."
	if len(res.Done) > 0 {
		out += " Freed: " + strings.Join(res.Done, ", ") + "."
	}
	if len(res.Later) > 0 {
		out += " Freed when their current turn ends: " + strings.Join(res.Later, ", ") + "."
	}
	return out, nil
}

// unsaved lists what a chat's workspace holds that its published branch doesn't: changed
// and untracked files, a checked-out commit that isn't the tip of Switchboard's copy of
// its branch (the runner publishes HEAD after every turn and before mark_done, so this is
// a failed publish, here or from a machine), other local branches' commits, stashes.
func (e *Engine) unsaved(ctx context.Context, t *store.Thread) ([]Uncommitted, error) {
	check := e.checkWorkspace
	if check == nil {
		check = e.workspaceStatus
	}
	repos, err := check(ctx, t)
	if err != nil {
		return nil, err
	}
	var out []Uncommitted
	for _, r := range repos {
		why := append([]string{}, r.Files...)
		tip := ""
		if validRepoDir(r.Repo) && t.Branch != "" {
			tip = ReadRefs(e.mirrorPath(t.ProjectID, r.Repo))["refs/heads/"+t.Branch]
		}
		switch {
		case r.Head == "" || r.Head == tip:
		case tip == "":
			why = append(why, fmt.Sprintf("commit %s isn't published (Switchboard has no copy of %s)", short(r.Head), t.Branch))
		default:
			why = append(why, fmt.Sprintf("commit %s isn't published (Switchboard's copy of %s is at %s)", short(r.Head), t.Branch, short(tip)))
		}
		if r.Others > 0 {
			why = append(why, fmt.Sprintf("%d commit(s) on other local branches not published", r.Others))
		}
		if r.Stashes > 0 {
			why = append(why, fmt.Sprintf("%d stash(es)", r.Stashes))
		}
		if len(why) > 0 {
			out = append(out, Uncommitted{Chat: t.ID, Repo: r.Repo, Files: why})
		}
	}
	return out, nil
}

func short(sha string) string { return sha[:min(12, len(sha))] }

func validRepoDir(name string) bool {
	return name != "" && filepath.Base(name) == name && !strings.HasPrefix(name, ".")
}

// workspaceStatus reads a chat's workspace where it is: here, or on its machine. A machine
// that's offline can't be read, so the answer is an error, never a guess.
func (e *Engine) workspaceStatus(ctx context.Context, t *store.Thread) ([]RepoStatus, error) {
	switch m := e.homeMachine(t); m {
	case "":
		return nil, nil // never started: no workspace anywhere
	case store.LocalMachine:
		work := filepath.Join(e.threadDir(t.ID), "work")
		if !exists(work) {
			return nil, nil
		}
		image, _, err := e.EnsureBaseImage(ctx, func(string) {})
		if err != nil {
			return nil, err
		}
		return WorkspaceStatus(ctx, image, e.cfg.UID, e.cfg.GID, work)
	default:
		if _, err := e.st.Machine(m); errors.Is(err, store.ErrNotFound) {
			return nil, nil // the machine was removed, and its copies with it
		}
		if !e.machineOnline(m) {
			return nil, fmt.Errorf("its machine is offline")
		}
		ctx, cancel := context.WithTimeout(ctx, 2*time.Minute)
		defer cancel()
		data, err := e.commandData(ctx, m, "workspace", map[string]string{"thread_id": t.ID})
		if err != nil {
			return nil, err
		}
		var out []RepoStatus
		if err := json.Unmarshal(data, &out); err != nil {
			return nil, fmt.Errorf("its machine answered with something unexpected (update it?)")
		}
		return out, nil
	}
}

type workspaceCheck func(context.Context, *store.Thread) ([]RepoStatus, error)

// RepoStatus is one repository of a workspace, as git there sees it.
type RepoStatus struct {
	Repo    string   `json:"repo"`
	Head    string   `json:"head"`   // the checked-out commit ("" before the first)
	Others  int      `json:"others"` // commits on other local branches on no remote branch, nor in HEAD
	Stashes int      `json:"stashes"`
	Files   []string `json:"files"` // changed and untracked (not ignored) files, as git status shows them
}

// WorkspaceStatus reads every repository in a workspace (work) with git in a throwaway
// container with no network that sees only that workspace, read-only: the workspace is
// agent-written, so host git never runs in it. Used here and by machines.
func WorkspaceStatus(ctx context.Context, image string, uid, gid int, work string) ([]RepoStatus, error) {
	if fi, err := os.Lstat(work); err != nil || !fi.IsDir() {
		return nil, nil
	}
	ctx, cancel := context.WithTimeout(ctx, 90*time.Second)
	defer cancel()
	sep := "SB-" + store.NewID("")
	out, err := docker(ctx, "run", "--rm", "--pull=never", "--network", "none", "--user", fmt.Sprintf("%d:%d", uid, gid),
		"--cap-drop", "ALL", "--security-opt", "no-new-privileges", "--pids-limit", "128", "--memory", "512m",
		"--label", "switchboard=1", "-e", "HOME=/tmp", "-e", "GIT_OPTIONAL_LOCKS=0", "-v", work+":/w:ro",
		image, "sh", "-c", workspaceScript, "sh", sep)
	if err != nil {
		return nil, err
	}
	return parseWorkspace(out, sep)
}

// Per repository: a separator line with its name, then HEAD, the commits of other local
// branches that are on no remote branch, the number of stashes, and git status. Any failure fails the whole check.
const workspaceScript = `set -e
sep="$1"
G="git -c core.fsmonitor= -c core.hooksPath=/dev/null -c core.quotePath=false -c core.untrackedCache=false -c protocol.allow=never -c safe.directory=*"
for d in /w/*/; do
  [ -e "$d.git" ] || continue
  cd "$d"
  echo "$sep $(basename "$d")"
  if h=$($G rev-parse -q --verify 'HEAD^{commit}' 2>/dev/null); then
    echo "$h"
    $G rev-list --count --branches --not --remotes HEAD
  else
    echo
    $G rev-list --count --branches --not --remotes
  fi
  $G stash list > /tmp/stash
  wc -l < /tmp/stash
  $G status --porcelain --untracked-files=all > /tmp/status
  head -n 500 /tmp/status
done
echo "$sep"`

func parseWorkspace(out, sep string) ([]RepoStatus, error) {
	lines := strings.Split(strings.TrimRight(out, "\n"), "\n")
	if len(lines) == 0 || lines[len(lines)-1] != sep {
		return nil, fmt.Errorf("couldn't read the workspace")
	}
	var repos []RepoStatus
	var cur []string
	flush := func() error {
		if cur == nil {
			return nil
		}
		if len(cur) < 4 {
			return fmt.Errorf("couldn't read the workspace")
		}
		r := RepoStatus{Repo: cur[0], Head: strings.TrimSpace(cur[1]), Files: []string{}}
		var err1, err2 error
		r.Others, err1 = strconv.Atoi(strings.TrimSpace(cur[2]))
		r.Stashes, err2 = strconv.Atoi(strings.TrimSpace(cur[3]))
		if err := errors.Join(err1, err2); err != nil || (r.Head != "" && !ValidSHA(r.Head)) {
			return fmt.Errorf("couldn't read the workspace")
		}
		for _, f := range cur[4:] {
			if f = strings.TrimSpace(f); f != "" {
				r.Files = append(r.Files, strings.ToValidUTF8(f, "�"))
			}
		}
		repos = append(repos, r)
		return nil
	}
	for _, l := range lines[:len(lines)-1] {
		if name, ok := strings.CutPrefix(l, sep+" "); ok {
			if err := flush(); err != nil {
				return nil, err
			}
			cur = []string{name}
		} else if cur != nil {
			cur = append(cur, l)
		}
	}
	if err := flush(); err != nil {
		return nil, err
	}
	return repos, nil
}
