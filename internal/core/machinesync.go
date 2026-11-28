package core

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"time"

	"switchboard/internal/store"
)

// Repositories with chats on machines: this control plane's copies stay the source of
// truth. Before a turn a machine fetches the project's branches it lacks (a bundle, plus the
// list of branch tips); after a turn it sends its chat's branch back. As everywhere, host git
// never runs in an agent-writable repository: bundles are made and applied by git in a
// network-less container that sees only the project's repositories.

var refNameRe = regexp.MustCompile(`^refs/heads/[A-Za-z0-9][A-Za-z0-9._/-]{0,199}$`)

func (e *Engine) projectRepo(p *store.Project, name string) (store.Repo, error) {
	for _, r := range ProjectRepos(p) {
		if r.Name == name {
			return r, nil
		}
	}
	return store.Repo{}, fmt.Errorf("no repository %q in this project", name)
}

// serveBundle answers a machine's fetch: the branch tips (X-Sb-Refs), the default branch
// (X-Sb-Default, upstream only), and a bundle of the commits it lacks (empty when none).
func (e *Engine) serveBundle(w http.ResponseWriter, r *http.Request, p *store.Project, repo string, haves []string, upstream bool) {
	if _, err := e.projectRepo(p, repo); err != nil {
		http.Error(w, err.Error(), http.StatusNotFound)
		return
	}
	var known []string
	for _, h := range haves {
		if shaRe.MatchString(h) && len(known) < 2000 {
			known = append(known, h)
		}
	}
	ctx, cancel := context.WithTimeout(r.Context(), 10*time.Minute)
	defer cancel()
	out, err := os.MkdirTemp(e.cfg.RunDir, "bundle-")
	if err != nil {
		http.Error(w, err.Error(), http.StatusInternalServerError)
		return
	}
	defer os.RemoveAll(out)
	var refs map[string]string
	def := ""
	if upstream {
		refs, def, err = e.upstreamBundle(ctx, p, repo, known, filepath.Join(out, "x.bundle"))
	} else {
		refs, err = e.mirrorBundle(ctx, p, repo, known, out)
	}
	if err != nil {
		http.Error(w, err.Error(), http.StatusInternalServerError)
		return
	}
	rj, _ := json.Marshal(refs)
	w.Header().Set("X-Sb-Refs", string(rj))
	w.Header().Set("X-Sb-Default", def)
	w.Header().Set("Content-Type", "application/octet-stream")
	f, err := os.Open(filepath.Join(out, "x.bundle"))
	if err != nil { // nothing new
		w.WriteHeader(http.StatusOK)
		return
	}
	defer f.Close()
	if fi, err := f.Stat(); err == nil && fi.Mode().IsRegular() {
		_, _ = io.Copy(w, f)
	}
}

// upstreamBundle: the host-only upstream copy (never written by agents), read by host git.
func (e *Engine) upstreamBundle(ctx context.Context, p *store.Project, repo string, known []string, file string) (map[string]string, string, error) {
	dir := e.upstreamPath(p.ID, repo)
	refs := map[string]string{}
	if !exists(dir) {
		return refs, "", nil
	}
	list, err := gitEnvCtx(ctx, dir, nil, "for-each-ref", "--format=%(objectname) %(refname)", "refs/heads")
	if err != nil {
		return nil, "", err
	}
	for _, l := range strings.Split(list, "\n") {
		if sha, ref, ok := strings.Cut(l, " "); ok && shaRe.MatchString(sha) && refNameRe.MatchString(ref) {
			refs[ref] = sha
		}
	}
	args := []string{"bundle", "create", file, "--branches"}
	if len(known) > 0 {
		args = append(args, "--not")
		for _, k := range known {
			if _, err := git(dir, "cat-file", "-e", k+"^{commit}"); err == nil {
				args = append(args, k)
			}
		}
	}
	if out, err := gitEnvCtx(ctx, dir, nil, args...); err != nil && !strings.Contains(out+err.Error(), "empty bundle") {
		return nil, "", err
	}
	return refs, defaultBranch(dir), nil
}

// The container scripts: export a project mirror's branches a machine lacks, and import a
// chat's branch sent by a machine. A hostile repository config can't make git run anything
// or reach anywhere (no network, protocols off except reading the bundle file).
const (
	gitSafe = `git -c protocol.allow=never -c protocol.file.allow=always -c core.fsmonitor= -c core.hooksPath=/dev/null -c transfer.fsckObjects=true`

	exportBranchesScript = `set -e
repo="$1"; shift
cd "/sb/repos/$repo.git" 2>/dev/null || exit 0
G="` + gitSafe + `"
$G for-each-ref --format='%(objectname) %(refname)' refs/heads
not=""
for s in "$@"; do $G cat-file -e "$s^{commit}" 2>/dev/null && not="$not $s" || true; done
if [ -n "$not" ]; then set -- --not $not; else set --; fi
$G bundle create /out/x.bundle --branches "$@" 2>/tmp/err || grep -q "empty bundle" /tmp/err`

	importBranchScript = `set -e
repo="$1"; ref="$2"; tip="$3"
cd "/sb/repos/$repo.git"
G="` + gitSafe + `"
if [ -s /in/x.bundle ]; then
  $G bundle verify -q /in/x.bundle >/dev/null 2>&1 || { echo "BAD_BUNDLE" >&2; exit 3; }
  $G fetch -q --no-write-fetch-head /in/x.bundle "+$ref:$ref"
fi
$G cat-file -e "$tip^{commit}" 2>/dev/null || { echo "NO_COMMIT" >&2; exit 4; }
$G update-ref "$ref" "$tip"`
)

func (e *Engine) mirrorBundle(ctx context.Context, p *store.Project, repo string, known []string, out string) (map[string]string, error) {
	image, _, err := e.EnsureBaseImage(ctx, func(string) {})
	if err != nil {
		return nil, err
	}
	args := []string{"run", "--rm", "--pull=never", "--network", "none", "--user", fmt.Sprintf("%d:%d", e.cfg.UID, e.cfg.GID),
		"--cap-drop", "ALL", "--security-opt", "no-new-privileges", "--pids-limit", "256", "--memory", "1g",
		"--label", "switchboard=1", "-e", "HOME=/tmp", "-v", e.reposDir(p.ID) + ":/sb/repos:ro", "-v", out + ":/out",
		image, "sh", "-c", exportBranchesScript, "sh", repo}
	res, err := docker(ctx, append(args, known...)...)
	if err != nil {
		return nil, fmt.Errorf("couldn't read %s: %v", repo, err)
	}
	refs := map[string]string{}
	for _, l := range strings.Split(res, "\n") {
		if sha, ref, ok := strings.Cut(strings.TrimSpace(l), " "); ok && shaRe.MatchString(sha) && refNameRe.MatchString(ref) {
			refs[ref] = sha
		}
	}
	// only a regular file written by the export is passed on
	if fi, err := os.Lstat(filepath.Join(out, "x.bundle")); err == nil && !fi.Mode().IsRegular() {
		_ = os.Remove(filepath.Join(out, "x.bundle"))
	}
	return refs, nil
}

// importBranch takes a chat's branch from its machine: the bundle (if any new commits) is
// verified and fetched into this copy, and only the chat's own branch moves (to tip).
func (e *Engine) importBranch(ctx context.Context, t *store.Thread, repo, tip string, body io.Reader) error {
	p, err := e.st.Project(t.ProjectID)
	if err != nil {
		return err
	}
	if _, err := e.projectRepo(p, repo); err != nil {
		return err
	}
	if !shaRe.MatchString(tip) || !branchNameRe.MatchString(t.Branch) || strings.Contains(t.Branch, "..") {
		return fmt.Errorf("bad branch tip")
	}
	if err := e.ensureMirrors(p); err != nil {
		return err
	}
	in, err := os.MkdirTemp(e.cfg.RunDir, "import-")
	if err != nil {
		return err
	}
	defer os.RemoveAll(in)
	f, err := os.OpenFile(filepath.Join(in, "x.bundle"), os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
	if err != nil {
		return err
	}
	_, err = io.Copy(f, body)
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err != nil {
		return err
	}
	image, _, err := e.EnsureBaseImage(ctx, func(string) {})
	if err != nil {
		return err
	}
	ctx, cancel := context.WithTimeout(ctx, 10*time.Minute)
	defer cancel()
	l := e.lock("mirror:" + p.ID + "/" + repo)
	l.Lock()
	defer l.Unlock()
	_, err = docker(ctx, "run", "--rm", "--pull=never", "--network", "none", "--user", fmt.Sprintf("%d:%d", e.cfg.UID, e.cfg.GID),
		"--cap-drop", "ALL", "--security-opt", "no-new-privileges", "--pids-limit", "256", "--memory", "1g",
		"--label", "switchboard=1", "-e", "HOME=/tmp", "-v", e.reposDir(p.ID)+":/sb/repos", "-v", in+":/in:ro",
		image, "sh", "-c", importBranchScript, "sh", repo, "refs/heads/"+t.Branch, tip)
	if err != nil {
		if strings.Contains(err.Error(), "BAD_BUNDLE") {
			return fmt.Errorf("the machine sent a damaged bundle")
		}
		if strings.Contains(err.Error(), "NO_COMMIT") {
			return fmt.Errorf("the branch's commit is missing")
		}
		return fmt.Errorf("couldn't take the branch: %v", err)
	}
	return nil
}

// ---------- the machine side ----------

// The scripts a machine runs on its own copy of a project's repositories (agent-writable
// there too, so also in a network-less container).
const (
	// machineImportScript applies the control plane's branches: the bundle's commits, then
	// each branch tip it listed (/in/refs: "sha ref" lines), except the branches of chats
	// running there (/in/skip), which that machine owns while they run.
	machineImportScript = `set -e
repo="$1"
mkdir -p /sb/repos && cd /sb/repos
[ -d "$repo.git" ] || git init -q --bare "$repo.git"
cd "$repo.git"
G="` + gitSafe + `"
if [ -s /in/x.bundle ]; then
  $G bundle verify -q /in/x.bundle >/dev/null 2>&1 || { echo "BAD_BUNDLE" >&2; exit 3; }
  $G fetch -q --no-write-fetch-head /in/x.bundle '+refs/heads/*:refs/sb-sync/*'
fi
while read -r sha ref; do
  grep -qxF "$ref" /in/skip && continue
  $G cat-file -e "$sha^{commit}" 2>/dev/null && $G update-ref "$ref" "$sha" || true
done < /in/refs
$G for-each-ref --format='%(refname)' refs/sb-sync | while read -r r; do $G update-ref -d "$r"; done`

	// machineExportScript bundles a chat's branch for the control plane, leaving out the
	// commits it already has (the tips given), and prints the branch tip.
	machineExportScript = `set -e
repo="$1"; ref="$2"; shift 2
cd "/sb/repos/$repo.git" 2>/dev/null || { echo "NO_BRANCH" >&2; exit 3; }
G="` + gitSafe + `"
tip=$($G rev-parse -q --verify "$ref^{commit}") || { echo "NO_BRANCH" >&2; exit 3; }
echo "$tip"
not=""
for s in "$@"; do $G cat-file -e "$s^{commit}" 2>/dev/null && not="$not ^$s" || true; done
$G bundle create /out/x.bundle "$ref" $not 2>/tmp/err || grep -q "empty bundle" /tmp/err`
)

// GitContainer runs a script in a network-less container over a repositories directory
// (mounted read-write when rw), with dir mounted at /in (or /out). It returns stdout.
func GitContainer(ctx context.Context, image string, uid, gid int, reposDir string, rw bool, dir, mountAt, script string, args ...string) (string, error) {
	mode := ":ro"
	if rw {
		mode = ""
	}
	cmd := []string{"run", "--rm", "--pull=never", "--network", "none", "--user", fmt.Sprintf("%d:%d", uid, gid),
		"--cap-drop", "ALL", "--security-opt", "no-new-privileges", "--pids-limit", "256", "--memory", "1g",
		"--label", "switchboard=1", "-e", "HOME=/tmp", "-v", reposDir + ":/sb/repos" + mode, "-v", dir + ":" + mountAt,
		image, "sh", "-c", script, "sh"}
	return docker(ctx, append(cmd, args...)...)
}

// MachineImportScript and MachineExportScript are the machine's halves of the sync.
func MachineImportScript() string { return machineImportScript }
func MachineExportScript() string { return machineExportScript }
