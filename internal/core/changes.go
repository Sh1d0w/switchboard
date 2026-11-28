package core

import (
	"context"
	"fmt"
	"strconv"
	"strings"
	"time"
)

// RepoChanges is what a chat committed on its branch in one repository, compared with the
// point where the branch left the repository's default branch.
type RepoChanges struct {
	Repo      string       `json:"repo"`
	Branch    string       `json:"branch"`
	Base      string       `json:"base"` // the default branch it is compared with
	Commits   []string     `json:"commits"`
	Files     []FileChange `json:"files"`
	Patch     string       `json:"patch"`
	Truncated bool         `json:"truncated"`
	Error     string       `json:"error,omitempty"` // e.g. nothing committed yet
}

type FileChange struct {
	Path    string `json:"path"`
	Added   int    `json:"added"`   // -1 for binary files
	Removed int    `json:"removed"` // -1 for binary files
}

const maxPatch = 512 << 10

// Changes reads a chat's branch in every repository of its project. Like the push export,
// git runs in a throwaway container with no network that sees the project's repositories
// read-only, so nothing an agent did to the mirror reaches host git. The output is only
// ever shown as text.
func (e *Engine) Changes(ctx context.Context, threadID string) ([]RepoChanges, error) {
	t, err := e.st.Thread(threadID)
	if err != nil {
		return nil, err
	}
	p, err := e.st.Project(t.ProjectID)
	if err != nil {
		return nil, err
	}
	if t.Branch == "" || !branchNameRe.MatchString(t.Branch) || strings.Contains(t.Branch, "..") {
		return []RepoChanges{}, nil // the chat hasn't started a container yet
	}
	image, _, err := e.EnsureBaseImage(ctx, func(string) {})
	if err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(ctx, 60*time.Second)
	defer cancel()
	out := []RepoChanges{}
	for _, r := range p.Repos {
		base := r.Branch
		if base == "" && r.URL != "" {
			base = defaultBranch(e.upstreamPath(p.ID, r.Name))
		}
		if base != "" && (!branchNameRe.MatchString(base) || strings.Contains(base, "..")) {
			base = ""
		}
		rc := RepoChanges{Repo: r.Name, Branch: t.Branch, Base: base, Commits: []string{}, Files: []FileChange{}}
		res, err := docker(ctx, "run", "--rm", "--network", "none", "--user", fmt.Sprintf("%d:%d", e.cfg.UID, e.cfg.GID),
			"--cap-drop", "ALL", "--security-opt", "no-new-privileges", "--pids-limit", "128", "--memory", "512m",
			"--label", "switchboard=1", "-e", "HOME=/tmp", "-v", e.reposDir(p.ID)+":/sb/repos:ro",
			image, "sh", "-c", changesScript, "sh", r.Name, "refs/heads/"+t.Branch, base, strconv.Itoa(maxPatch))
		if err != nil {
			if strings.Contains(err.Error(), "NO_BRANCH") {
				rc.Error = "Nothing committed yet."
			} else {
				rc.Error = "Couldn't read the changes."
			}
			out = append(out, rc)
			continue
		}
		parseChanges(res, &rc)
		out = append(out, rc)
	}
	return out, nil
}

// The script prints three sections (commits, numstat, patch) separated by \x1e lines.
const changesScript = `set -e
repo="$1"; ref="$2"; def="$3"; max="$4"
cd "/sb/repos/$repo.git" 2>/dev/null || { echo NO_BRANCH >&2; exit 3; }
G="git -c protocol.allow=never -c core.fsmonitor= -c core.hooksPath=/dev/null -c core.quotePath=false -c diff.external="
$G rev-parse -q --verify "$ref^{commit}" >/dev/null || { echo NO_BRANCH >&2; exit 3; }
[ -n "$def" ] || def=$($G symbolic-ref --short HEAD 2>/dev/null || true)
base=""
[ -n "$def" ] && base=$($G merge-base "$ref" "refs/heads/$def" 2>/dev/null || true)
[ -n "$base" ] || base=$($G hash-object -t tree /dev/null)
$G log --format='%h %s' -n 50 "$base..$ref" 2>/dev/null || $G log --format='%h %s' -n 50 "$ref"
printf '\036\n'
$G diff --no-ext-diff --no-textconv --numstat "$base" "$ref" | head -n 2000
printf '\036\n'
$G diff --no-ext-diff --no-textconv --no-color "$base" "$ref" | head -c "$max"`

func parseChanges(out string, rc *RepoChanges) {
	parts := strings.SplitN(out, "\x1e\n", 3)
	if len(parts) != 3 {
		rc.Error = "Couldn't read the changes."
		return
	}
	for _, l := range strings.Split(strings.TrimSpace(parts[0]), "\n") {
		if l != "" {
			rc.Commits = append(rc.Commits, l)
		}
	}
	for _, l := range strings.Split(strings.TrimSpace(parts[1]), "\n") {
		f := strings.SplitN(l, "\t", 3)
		if len(f) != 3 {
			continue
		}
		a, errA := strconv.Atoi(f[0])
		d, errD := strconv.Atoi(f[1])
		if errA != nil || errD != nil { // "-" for binary files
			a, d = -1, -1
		}
		rc.Files = append(rc.Files, FileChange{Path: f[2], Added: a, Removed: d})
	}
	rc.Patch = strings.ToValidUTF8(parts[2], "�")
	rc.Truncated = len(parts[2]) >= maxPatch
}
