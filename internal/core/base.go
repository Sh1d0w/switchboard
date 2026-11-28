package core

import (
	"context"
	"fmt"
	"log"
	"os"
	"strings"
	"time"

	"switchboard/internal/store"
)

// The project's base: with a lean orchestrator there's no coordinator's branch to build on,
// so each repository's mirror keeps a branch, sb/main, that the orchestrator's helpers start
// from. It's made from the default branch's head when first needed, and only ever moves
// forward: the orchestrator accepts a helper's verified work (accept), which fast-forwards it.
// Git runs in throwaway containers, as for every other change to the agent-writable mirrors.

const mainBranch = "sb/main"

// leanNow: a lean chat that runs lean already. An orchestrator from before still has its
// checkout until its container is next started (goLean), and works the old way until then.
func (e *Engine) leanNow(t *store.Thread) bool {
	return leanChat(t) && (t.Branch == "" || e.st.Setting("lean:"+t.ID) == "1")
}

// passOn is the permission a lean coordinator passes on to a helper it starts or messages:
// the user's, for the turn the user's message gave it. A helper still uses it only for its
// own branch (gitAction).
func (e *Engine) passOn(from *store.Thread) store.Grant {
	if !leanChat(from) {
		return store.Grant{}
	}
	return e.st.Grant(from.ID)
}

// baseScript works on sb/main in one repository's mirror. Modes:
//
//	ensure            make it from the default head if it's missing ($2: upstream's default
//	                  branch, fetched from the read-only upstream copy; "": the mirror's HEAD)
//	check | move <ref> fast-forward it to <ref>: FF, SAME, NOT_FF or NO_BRANCH (check only says)
//	adopt <ref>       move it to <ref> when that fast-forwards it or it's missing; else KEPT
const baseScript = `set -e
repo="$1"; mode="$2"; arg="$3"
cd "/sb/repos/$repo.git"
G="` + gitSafe + `"
old=$($G rev-parse -q --verify refs/heads/sb/main^{commit} || true)
if [ "$mode" = ensure ]; then
  [ -n "$old" ] && exit 0
  if [ -n "$arg" ] && [ -d "/up/$repo.git" ]; then
    $G fetch -q --no-tags "/up/$repo.git" "refs/heads/$arg"
    start=$($G rev-parse -q --verify FETCH_HEAD^{commit})
  else
    start=$($G rev-parse -q --verify HEAD^{commit})
  fi
  $G update-ref refs/heads/sb/main "$start" "" 2>/dev/null || $G rev-parse -q --verify refs/heads/sb/main >/dev/null
  exit 0
fi
new=$($G rev-parse -q --verify "$arg^{commit}" || true)
[ -n "$new" ] || { echo NO_BRANCH; exit 0; }
if [ "$new" = "$old" ]; then echo SAME; exit 0; fi
if [ -n "$old" ] && ! $G merge-base --is-ancestor "$old" "$new"; then
  [ "$mode" = adopt ] && echo KEPT || echo NOT_FF; exit 0
fi
if [ -z "$old" ] && [ "$mode" != adopt ]; then echo NO_BASE; exit 0; fi
[ "$mode" = check ] && { echo FF; exit 0; }
$G update-ref refs/heads/sb/main "$new" "$old"
echo MOVED`

// onBase runs baseScript on one repository's mirror (as the user, no network).
func (e *Engine) onBase(ctx context.Context, p *store.Project, repo string, args ...string) (string, error) {
	image, _, err := e.EnsureBaseImage(ctx, func(string) {})
	if err != nil {
		return "", err
	}
	if err := os.MkdirAll(e.upstreamDir(p.ID), 0o700); err != nil { // (mounted: Docker would make it as root)
		return "", err
	}
	out, err := GitContainer(ctx, image, e.cfg.UID, e.cfg.GID, e.reposDir(p.ID), true, e.upstreamDir(p.ID), "/up:ro",
		baseScript, append([]string{repo}, args...)...)
	return strings.TrimSpace(out), err
}

// ensureBase makes sure every repository has sb/main (helpers of the orchestrator start from
// it). Called with the mirrors made and upstream fetched.
func (e *Engine) ensureBase(ctx context.Context, p *store.Project) error {
	l := e.lock("base:" + p.ID)
	l.Lock()
	defer l.Unlock()
	for _, r := range ProjectRepos(p) {
		def := r.Branch
		if r.URL != "" && def == "" {
			def = defaultBranch(e.upstreamPath(p.ID, r.Name))
		}
		if !branchNameRe.MatchString(def) {
			def = "" // (unknown: the mirror's HEAD)
		}
		if _, err := e.onBase(ctx, p, r.Name, "ensure", def); err != nil {
			return fmt.Errorf("%s: making the project's base: %v", r.Name, err)
		}
	}
	return nil
}

// Accept makes a helper's published work the project's base: sb/main fast-forwards to its
// branch, in every repository where it has one. Nothing moves unless all of them can.
func (e *Engine) Accept(ctx context.Context, lead *store.Thread, chatID string) (string, error) {
	h, err := e.st.Thread(chatID)
	if err != nil || h.ProjectID != lead.ProjectID || h.ID == lead.ID {
		return "", fmt.Errorf("no helper %q in this project", chatID)
	}
	if h.Branch == "" || h.Branch == mainBranch || !ValidRef("refs/heads/"+h.Branch) {
		return "", fmt.Errorf("%s has no branch yet", h.ID)
	}
	p, err := e.st.Project(lead.ProjectID)
	if err != nil {
		return "", err
	}
	if err := e.ensureMirrors(p); err != nil {
		return "", err
	}
	if err := e.ensureBase(ctx, p); err != nil {
		return "", err
	}
	l := e.lock("base:" + p.ID)
	l.Lock()
	defer l.Unlock()
	ref := "refs/heads/" + h.Branch
	var moving, notFF []string
	for _, r := range ProjectRepos(p) {
		out, err := e.onBase(ctx, p, r.Name, "check", ref)
		switch {
		case err != nil:
			return "", fmt.Errorf("%s: %v", r.Name, err)
		case out == "FF":
			moving = append(moving, r.Name)
		case out == "NOT_FF":
			notFF = append(notFF, r.Name)
		case out == "NO_BASE":
			return "", fmt.Errorf("%s has no base branch (%s)", r.Name, mainBranch)
		}
	}
	if len(notFF) > 0 {
		return "", fmt.Errorf("%s's branch %s doesn't contain the current base (%s) in %s, so accepting it would drop accepted work. Have an integrator helper (it starts from %s) merge %s, verify, and accept the integrator's branch instead",
			h.ID, h.Branch, mainBranch, strings.Join(notFF, ", "), mainBranch, h.Branch)
	}
	if len(moving) == 0 {
		return fmt.Sprintf("Nothing to accept: %s has no commits beyond the base (%s).", h.Branch, mainBranch), nil
	}
	for _, repo := range moving {
		if out, err := e.onBase(ctx, p, repo, "move", ref); err != nil || out != "MOVED" {
			return "", fmt.Errorf("%s: the base moved meanwhile or couldn't be updated (%s %v); try again", repo, out, err)
		}
	}
	return fmt.Sprintf("Accepted: %s is now the project's base (%s) in %s. New helpers start from it.", h.Branch, mainBranch, strings.Join(moving, ", ")), nil
}

// goLean runs once, when an orchestrator first starts lean. One from before had a branch with
// its merged work: that becomes the project's base when it can (it fast-forwards sb/main, or
// there's none yet), and the orchestrator is told, once, how things work now.
func (e *Engine) goLean(ctx context.Context, t *store.Thread, p *store.Project) {
	if e.st.Setting("lean:"+t.ID) == "1" {
		return
	}
	failed := false // (then it's tried again on the next start)
	defer func() {
		if !failed {
			_ = e.st.SetSetting("lean:"+t.ID, "1")
		}
	}()
	if t.Branch == "" || !ValidRef("refs/heads/"+t.Branch) || !exists(e.reposDir(p.ID)) {
		return
	}
	ctx, cancel := context.WithTimeout(ctx, 5*time.Minute)
	defer cancel()
	l := e.lock("base:" + p.ID)
	l.Lock()
	defer l.Unlock()
	var based, kept []string
	for _, r := range ProjectRepos(p) {
		out, err := e.onBase(ctx, p, r.Name, "adopt", "refs/heads/"+t.Branch)
		switch {
		case err != nil:
			log.Printf("chat %s: making its branch the project's base in %s: %v", t.ID, r.Name, err)
			failed = true
		case out == "MOVED" || out == "SAME":
			based = append(based, r.Name)
		case out == "KEPT":
			kept = append(kept, r.Name)
		}
	}
	if failed || len(based)+len(kept) == 0 { // (the note comes once, with the hand-over done)
		return
	}
	note := "[Switchboard] This chat no longer has a checkout or a branch of its own: you coordinate, and helpers do all the code work, integration included."
	if len(based) > 0 {
		note += fmt.Sprintf(" Your earlier committed work (branch `%s`) is now the project's base, `%s`, in %s: new helpers start from it.", t.Branch, mainBranch, strings.Join(based, ", "))
	}
	if len(kept) > 0 {
		note += fmt.Sprintf(" In %s your earlier work stays on branch `%s` (it would need a merge to become the base): name that branch in a helper's task to build on it, or have an integrator merge it and accept the result.", strings.Join(kept, ", "), t.Branch)
	}
	_ = e.st.PutMail(&store.Mail{ThreadID: t.ID, FromThread: "system", Kind: "system", Body: note})
}
