package core

import (
	"context"
	"fmt"
	"strconv"
	"strings"
	"time"

	"switchboard/internal/store"
)

// RepoChanges is what a chat committed on its branch in one repository, compared with the
// point where the branch left the repository's default branch.
type RepoChanges struct {
	Repo      string       `json:"repo"`
	Branch    string       `json:"branch"`
	Head      string       `json:"head"` // the branch's tip commit (what review comments anchor to)
	Base      string       `json:"base"` // the default branch it is compared with
	Commits   []string     `json:"commits"`
	Files     []FileChange `json:"files"`
	Truncated bool         `json:"truncated"`
	Error     string       `json:"error,omitempty"` // e.g. nothing committed yet
	// How lines moved from each review comment's commit to Head: commit -> path -> the
	// changed ranges (git diff -U0 commit Head). A commit missing here couldn't be mapped.
	lineMaps map[string]map[string][]lineHunk
}

type FileChange struct {
	Path    string `json:"path"`
	Added   int    `json:"added"`   // -1 for binary files
	Removed int    `json:"removed"` // -1 for binary files
	Patch   string `json:"patch"`   // this file's part of the diff, from its first hunk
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
	if t.Branch == "" || !branchNameRe.MatchString(t.Branch) || strings.Contains(t.Branch, "..") || leanChat(t) {
		return []RepoChanges{}, nil // the chat hasn't started a container yet, or has no checkout
	}
	image, _, err := e.EnsureBaseImage(ctx, func(string) {})
	if err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(ctx, 60*time.Second)
	defer cancel()
	out := []RepoChanges{}
	only, _ := runRepos(t, p) // (a chat limited to some repositories has none in the others)
	comments, _ := e.st.ReviewComments(t.ID)
	for _, r := range ProjectRepos(p) {
		if only != nil && !only[r.Name] {
			continue
		}
		// The base is the default branch's commit in the host-only upstream copy, so an
		// agent moving the mirror's branches can't hide its changes. Without an upstream,
		// the mirror's default branch is all there is.
		base, baseSHA := r.Branch, ""
		if r.URL != "" {
			up := e.upstreamPath(p.ID, r.Name)
			if base == "" {
				base = defaultBranch(up)
			}
			if base != "" {
				baseSHA, _ = git(up, "rev-parse", "-q", "--verify", "refs/heads/"+base+"^{commit}")
			}
		}
		if base != "" && (!branchNameRe.MatchString(base) || strings.Contains(base, "..")) {
			base = ""
		}
		if !shaRe.MatchString(baseSHA) {
			baseSHA = ""
		}
		rc := RepoChanges{Repo: r.Name, Branch: t.Branch, Base: base, Commits: []string{}, Files: []FileChange{}}
		sep := "SB-" + store.NewID("") // a line an agent can't put into a commit or file
		res, err := docker(ctx, "run", "--rm", "--pull=never", "--network", "none", "--user", fmt.Sprintf("%d:%d", e.cfg.UID, e.cfg.GID),
			"--cap-drop", "ALL", "--security-opt", "no-new-privileges", "--pids-limit", "128", "--memory", "512m",
			"--label", "switchboard=1", "-e", "HOME=/tmp", "-v", e.reposDir(p.ID)+":/sb/repos:ro",
			image, "sh", "-c", changesScript, "sh", r.Name, "refs/heads/"+t.Branch, base, baseSHA, strconv.Itoa(maxPatch), sep,
			strings.Join(reviewCommits(comments, r.Name), " "))
		if err != nil {
			if strings.Contains(err.Error(), "NO_BRANCH") {
				rc.Error = "Nothing committed yet."
			} else {
				rc.Error = "Couldn't read the changes."
			}
			out = append(out, rc)
			continue
		}
		parseChanges(res, sep, &rc)
		out = append(out, rc)
	}
	e.reanchorReviews(t.ID, out) // review comments follow their code to the new tip
	return out, nil
}

// The script prints four sections (the tip, commits, numstat, patch), each after a line holding
// the separator, then one per review comment commit ($7, checked shas): how its lines moved
// to the tip ("map <sha>" and the hunk headers of git diff -U0), or "nomap <sha>". Renames
// show as a deletion and an addition, so every file has one path.
const changesScript = `set -e
repo="$1"; ref="$2"; def="$3"; basesha="$4"; max="$5"; sep="$6"; maps="$7"
cd "/sb/repos/$repo.git" 2>/dev/null || { echo NO_BRANCH >&2; exit 3; }
G="git -c protocol.allow=never -c core.fsmonitor= -c core.hooksPath=/dev/null -c core.quotePath=false -c diff.external="
$G rev-parse -q --verify "$ref^{commit}" >/dev/null || { echo NO_BRANCH >&2; exit 3; }
other=""
if [ -n "$basesha" ] && $G cat-file -e "$basesha^{commit}" 2>/dev/null; then other="$basesha"
else
  [ -n "$def" ] || def=$($G symbolic-ref --short HEAD 2>/dev/null || true)
  [ -n "$def" ] && other="refs/heads/$def"
fi
base=""
[ -n "$other" ] && base=$($G merge-base "$ref" "$other" 2>/dev/null || true)
[ -n "$base" ] || base=$($G hash-object -t tree /dev/null)
D="$G diff --no-ext-diff --no-textconv --no-renames"
echo "$sep"
$G rev-parse "$ref^{commit}"
echo "$sep"
{ $G log --format='%h %s' -n 50 "$base..$ref" 2>/dev/null || $G log --format='%h %s' -n 50 "$ref"; } | cut -c1-200
echo "$sep"
$D --numstat "$base" "$ref" | head -n 2000
echo "$sep"
$D --no-color "$base" "$ref" | head -c "$max"
echo
for c in $maps; do
  echo "$sep"
  if $G cat-file -e "$c^{commit}" 2>/dev/null; then
    echo "map $c"
    $D -U0 --no-color "$c" "$ref" | grep -E '^(--- |\+\+\+ |@@ )' | head -c "$max" || true
  else
    echo "nomap $c"
  fi
done
echo "$sep"`

// parseChanges reads the script's sections; the separator only counts as a whole line.
func parseChanges(out, sep string, rc *RepoChanges) {
	lines := strings.Split(out, "\n")
	var sections [][]string
	for _, l := range lines {
		if l == sep {
			sections = append(sections, nil)
		} else if len(sections) > 0 {
			sections[len(sections)-1] = append(sections[len(sections)-1], l)
		}
	}
	if len(sections) < 5 { // four sections, the line maps and the end marker
		rc.Error = "Couldn't read the changes."
		return
	}
	for _, m := range sections[4 : len(sections)-1] {
		if len(m) > 0 && strings.HasPrefix(m[0], "map ") && shaRe.MatchString(m[0][4:]) {
			if rc.lineMaps == nil {
				rc.lineMaps = map[string]map[string][]lineHunk{}
			}
			rc.lineMaps[m[0][4:]] = parseLineMap(m[1:])
		}
	}
	if len(sections[0]) > 0 && shaRe.MatchString(sections[0][0]) {
		rc.Head = sections[0][0]
	}
	sections = sections[1:]
	for _, l := range sections[0] {
		if l != "" {
			rc.Commits = append(rc.Commits, l)
		}
	}
	for _, l := range sections[1] {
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
	// The patch lists files in the same order as numstat: section i belongs to file i.
	patch := strings.Join(sections[2], "\n")
	rc.Truncated = len(patch) >= maxPatch
	var parts []string
	for _, p := range strings.Split("\n"+patch, "\ndiff --git ")[1:] {
		parts = append(parts, p)
	}
	for i := range rc.Files {
		if i >= len(parts) {
			break
		}
		body := parts[i]
		if at := strings.Index(body, "\n@@"); at >= 0 {
			body = body[at+1:]
		} else {
			body = "" // binary, or a mode change only
		}
		rc.Files[i].Patch = strings.ToValidUTF8(strings.TrimRight(body, "\n"), "\uFFFD")
	}
}
