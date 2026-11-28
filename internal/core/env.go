package core

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"log"
	"net"
	"net/url"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"sync"
	"time"

	"switchboard/internal/store"
)

// docker runs the docker CLI and returns trimmed stdout.
func docker(ctx context.Context, args ...string) (string, error) {
	cmd := exec.CommandContext(ctx, "docker", args...)
	var out, errb bytes.Buffer
	cmd.Stdout, cmd.Stderr = &out, &errb
	if err := cmd.Run(); err != nil {
		return strings.TrimSpace(out.String()), fmt.Errorf("docker %s: %v: %s", args[0], err, strings.TrimSpace(errb.String()))
	}
	return strings.TrimSpace(out.String()), nil
}

func git(dir string, args ...string) (string, error) { return gitEnv(dir, nil, args...) }

// gitEnv runs git non-interactively: the daemon has no terminal, so SSH must neither prompt
// for passphrases (BatchMode) nor for unknown host keys (accept-new: trust on first use,
// still refusing a key that changed). extra adds environment, e.g. per-command credentials
// passed as GIT_CONFIG_* so tokens never appear in process arguments.
func gitEnv(dir string, extra []string, args ...string) (string, error) {
	return gitEnvCtx(context.Background(), dir, extra, args...)
}

// gitEnvCtx is gitEnv bounded by ctx as well as an overall 10 minutes (a hung remote must
// not hold locks forever).
func gitEnvCtx(ctx context.Context, dir string, extra []string, args ...string) (string, error) {
	ctx, cancel := context.WithTimeout(ctx, 10*time.Minute)
	defer cancel()
	cmd := exec.CommandContext(ctx, "git", args...)
	cmd.WaitDelay = 5 * time.Second
	cmd.Dir = dir
	cmd.Env = append(os.Environ(), "GIT_TERMINAL_PROMPT=0", "SSH_ASKPASS=", "GIT_ASKPASS=",
		"GIT_AUTHOR_NAME=Switchboard", "GIT_AUTHOR_EMAIL=switchboard@localhost",
		"GIT_COMMITTER_NAME=Switchboard", "GIT_COMMITTER_EMAIL=switchboard@localhost")
	if ssh := sshCommand(); ssh != "" {
		cmd.Env = append(cmd.Env, "GIT_SSH_COMMAND="+ssh)
	}
	cmd.Env = append(cmd.Env, extra...)
	out, err := cmd.CombinedOutput()
	if err != nil {
		return string(out), fmt.Errorf("git %s: %v: %s", strings.Join(args, " "), err, strings.TrimSpace(string(out)))
	}
	return strings.TrimSpace(string(out)), nil
}

// sshCommand keeps the user's own SSH setup (GIT_SSH_COMMAND or core.sshCommand) and only
// adds the non-interactive options when there is none.
var sshCommand = sync.OnceValue(func() string {
	if os.Getenv("GIT_SSH_COMMAND") != "" {
		return ""
	}
	if out, err := exec.Command("git", "config", "--global", "--get", "core.sshCommand").Output(); err == nil && strings.TrimSpace(string(out)) != "" {
		return ""
	}
	return "ssh -o BatchMode=yes -o StrictHostKeyChecking=accept-new"
})

// redactURL removes credentials from a URL before it is shown or logged.
func redactURL(raw string) string {
	if u, err := url.Parse(raw); err == nil && u.User != nil {
		u.User = nil
		return u.String()
	}
	return raw
}

// ---------- images ----------

func imageID(ctx context.Context, ref string) string {
	id, err := docker(ctx, "image", "inspect", "--format", "{{.Id}}", ref)
	if err != nil {
		return ""
	}
	return id
}

// EnsureBaseImage builds the base image from images/base if needed.
func (e *Engine) EnsureBaseImage(ctx context.Context, logf func(string)) (tag, id string, err error) {
	return e.images.Base(ctx, logf)
}

var generatedTag = regexp.MustCompile(`^[0-9a-f]{12}$`)

// pruneImages removes the older images Switchboard built for one repository (a project's
// previous bootstraps, previous base images), keeping keep. Only tags Switchboard generates
// are touched, and an image a container still uses stays (docker refuses to remove it).
func pruneImages(repo, keep string) {
	ctx, cancel := context.WithTimeout(context.Background(), 2*time.Minute)
	defer cancel()
	out, err := docker(ctx, "images", "--filter", "reference="+repo+":*", "--format", "{{.Repository}}:{{.Tag}}")
	if err != nil {
		return
	}
	for _, ref := range strings.Fields(out) {
		r, tag, ok := strings.Cut(ref, ":")
		if !ok || r != repo || ref == keep || !generatedTag.MatchString(tag) {
			continue
		}
		if _, err := docker(ctx, "rmi", ref); err == nil {
			log.Printf("removed old image %s", ref)
		}
	}
}

// ImageUpToDate reports whether the project's image for its current bootstrap exists.
func (e *Engine) ImageUpToDate(ctx context.Context, projectID string) bool {
	p, err := e.st.Project(projectID)
	if err != nil || p.Image == "" || p.BuildStatus != "ready" {
		return false
	}
	baseTag, baseID, err := e.EnsureBaseImage(ctx, func(string) {})
	if err != nil {
		return false
	}
	if strings.TrimSpace(p.Bootstrap) == "" {
		return p.Image == baseTag
	}
	secs, _ := e.st.Secrets(p.ID)
	var names []string
	for _, s := range secs {
		if s.Scope == "build" {
			names = append(names, s.Name)
		}
	}
	return p.ImageHash == projectImageHash(baseID, p.Bootstrap, names) && imageID(ctx, p.Image) != ""
}

// EnsureProjectImage returns the image for a project on this machine, building it if
// the bootstrap text (or base image) changed, and records it on the project.
func (e *Engine) EnsureProjectImage(ctx context.Context, projectID string, force bool) (string, error) {
	p, err := e.st.Project(projectID)
	if err != nil {
		return "", err
	}
	secs, _ := e.st.Secrets(p.ID)
	build := map[string]string{}
	for _, s := range secs {
		if s.Scope == "build" {
			build[s.Name] = s.Value
		}
	}
	var logBuf bytes.Buffer
	building := false
	res, err := e.images.Project(ctx, ImageRequest{ProjectID: p.ID, Bootstrap: p.Bootstrap, BuildSecrets: build, Force: force},
		func(line string) {
			if !building {
				building = true
				p.BuildStatus = "building"
				_ = e.st.UpdateProject(p)
				e.Emit(p.ID, "", "build", map[string]string{"status": "building"}, false)
			}
			logBuf.WriteString(line + "\n")
			e.Emit(projectID, "", "build_log", map[string]string{"text": line}, true)
		})
	p, perr := e.st.Project(projectID)
	if perr != nil {
		return "", perr
	}
	if building {
		p.BuildLog = e.maskText(p.ID, tail(logBuf.String(), 20000))
	}
	if err != nil {
		p.BuildStatus = "failed"
		_ = e.st.UpdateProject(p)
		e.Emit(projectID, "", "build", map[string]string{"status": "failed", "error": err.Error()}, false)
		return "", err
	}
	e.markWarm(store.LocalMachine, p)
	if building || p.Image != res.Tag || p.BuildStatus != "ready" {
		p.Image, p.ImageHash, p.BuildStatus = res.Tag, res.Hash, "ready"
		_ = e.st.UpdateProject(p)
	}
	if building {
		e.Emit(projectID, "", "build", map[string]any{"status": "ready", "hash": res.Hash, "image": res.Tag, "seconds": int(res.Took.Seconds())}, false)
	}
	return res.Tag, nil
}

type lineWriter struct {
	buf []byte
	fn  func(string)
}

func (w *lineWriter) Write(b []byte) (int, error) {
	w.buf = append(w.buf, b...)
	for {
		i := bytes.IndexByte(w.buf, '\n')
		if i < 0 {
			break
		}
		w.fn(string(w.buf[:i]))
		w.buf = w.buf[i+1:]
	}
	return len(b), nil
}

func (w *lineWriter) Flush() {
	if len(w.buf) > 0 {
		w.fn(string(w.buf))
		w.buf = nil
	}
}

func tail(s string, n int) string {
	if len(s) <= n {
		return s
	}
	return s[len(s)-n:]
}

// ---------- repo mirrors & workspaces ----------
//
// Each project repo has a bare mirror at projects/<id>/repos/<name>.git, mounted into
// containers at /sb/repos/<name>.git and used as `origin`. The host only ever creates a
// mirror (cloning the user's URL with the user's own credentials, before any agent can
// touch it). Everything else — cloning into /work/<name>, checking out sb/<chat-id>,
// publishing the branch — runs inside the chat's container, because the mirrors and
// workspaces are agent-writable and host git there would run agent-planted hooks/config.

// (never starting with a dot: /work/.opencode, .claude, .agents… are read as configuration)
var repoNameRe = regexp.MustCompile(`^[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}$`)

// ProjectRepos returns the project's repos, or one implicit repo named after the project.
func ProjectRepos(p *store.Project) []store.Repo {
	if len(p.Repos) > 0 {
		return p.Repos
	}
	return []store.Repo{{Name: slug(p.Name)}}
}

// ValidateRepos checks names are unique and path-safe, and that URLs carry no credentials
// (those belong in a connection; a URL is stored and shown in places).
func ValidateRepos(repos []store.Repo) error {
	seen := map[string]bool{}
	for _, r := range repos {
		if u, err := url.Parse(r.URL); err == nil && u.User != nil && u.Scheme != "" && u.Scheme != "ssh" {
			if _, hasPass := u.User.Password(); hasPass || u.Scheme == "https" || u.Scheme == "http" {
				return fmt.Errorf("repository %q: remove the credentials from the URL and connect GitHub/GitLab in Settings → Git instead", r.Name)
			}
		}
		if !repoNameRe.MatchString(r.Name) || r.Name == "." || r.Name == ".." {
			return fmt.Errorf("invalid repo name %q (letters, digits, . _ - only, not starting with a dot)", r.Name)
		}
		if "/work/"+r.Name == AttachmentsDir {
			return fmt.Errorf("the repo name %q is reserved (the user's attachments go there)", r.Name)
		}
		if seen[r.Name] {
			return fmt.Errorf("duplicate repo name %q", r.Name)
		}
		seen[r.Name] = true
	}
	return nil
}

// RemoteRepoURL: a repository on a Git host (https, http, ssh or user@host:path), not a
// path on this computer (file://, /path, ../path), which the host would read with its own
// access.
func RemoteRepoURL(raw string) bool {
	if strings.Contains(raw, "://") { // a URL: only these schemes, and only if it parses cleanly
		u, err := url.Parse(raw)
		ok := strings.HasPrefix(raw, "https://") || strings.HasPrefix(raw, "http://") || strings.HasPrefix(raw, "ssh://")
		return ok && err == nil && u.Host != "" && !strings.ContainsAny(u.Host, "%[]")
	}
	host, path, ok := strings.Cut(raw, ":") // scp-like: [user@]host:path
	// (not git's transport::address form, which can run commands)
	return ok && host != "" && path != "" && !strings.HasPrefix(path, ":") && !strings.ContainsAny(host, "/\\ ") && !strings.HasPrefix(raw, "-")
}

// PublicRepoHost: a repository URL's host resolves to public addresses only (not this
// computer, its networks or the tailnet, which the server would reach with its own access).
func PublicRepoHost(ctx context.Context, raw string) bool {
	host := ""
	if u, err := url.Parse(raw); err == nil && strings.Contains(raw, "://") {
		host = u.Hostname()
	} else if h, _, ok := strings.Cut(raw, ":"); ok {
		host = h[strings.LastIndex(h, "@")+1:]
	}
	if host == "" {
		return false
	}
	ctx, cancel := context.WithTimeout(ctx, 5*time.Second)
	defer cancel()
	addrs, err := net.DefaultResolver.LookupNetIP(ctx, "ip", host)
	if err != nil || len(addrs) == 0 {
		return false
	}
	for _, a := range addrs {
		if !publicAddr(a) {
			return false
		}
	}
	return true
}

func slug(s string) string {
	var b strings.Builder
	for _, r := range strings.ToLower(s) {
		switch {
		case r >= 'a' && r <= 'z', r >= '0' && r <= '9':
			b.WriteRune(r)
		case b.Len() > 0 && !strings.HasSuffix(b.String(), "-"):
			b.WriteByte('-')
		}
	}
	out := strings.Trim(b.String(), "-")
	if out == "" {
		out = "repo"
	}
	if len(out) > 40 {
		out = out[:40]
	}
	return out
}

func (e *Engine) reposDir(projectID string) string {
	return filepath.Join(e.projectDir(projectID), "repos")
}

func (e *Engine) mirrorPath(projectID, name string) string {
	return filepath.Join(e.reposDir(projectID), name+".git")
}

// ensureMirrors creates the bare mirror chats share for every repo: a clone of the
// host-only upstream copy, or a fresh seeded repository. Agents can write the mirrors, so
// host git never runs in or under them: a mirror is built in a host-only staging directory
// and renamed into place, and one that's been damaged (no HEAD) is moved aside, never
// repaired in place (git there could run a planted hook).
func (e *Engine) ensureMirrors(p *store.Project) error {
	whole := func(m string) bool {
		fi, err := os.Lstat(m)
		hd, herr := os.Lstat(filepath.Join(m, "HEAD"))
		return err == nil && herr == nil && fi.IsDir() && hd.Mode().IsRegular()
	}
	missing := false
	for _, r := range ProjectRepos(p) {
		missing = missing || !whole(e.mirrorPath(p.ID, r.Name))
	}
	if !missing {
		return nil
	}
	l := e.lock("make-mirrors:" + p.ID) // a new project's first helpers start together
	l.Lock()
	defer l.Unlock()
	if err := os.MkdirAll(e.reposDir(p.ID), 0o700); err != nil {
		return err
	}
	for _, r := range ProjectRepos(p) {
		m := e.mirrorPath(p.ID, r.Name)
		if _, err := os.Lstat(m); err == nil {
			if whole(m) {
				continue
			}
			aside := fmt.Sprintf("%s.damaged-%d", m, time.Now().Unix())
			if err := os.Rename(m, aside); err != nil {
				return fmt.Errorf("the shared copy of %s is damaged: %v", r.Name, err)
			}
			log.Printf("project %s: the shared copy of %s was damaged; moved to %s and made again", p.ID, r.Name, aside)
			// the first damaged copy (it holds the branches from before) and the latest are kept;
			// an agent could make them at will
			if old, _ := filepath.Glob(m + ".damaged-*"); len(old) > 2 {
				slices.Sort(old)
				for _, d := range old[1 : len(old)-1] {
					_ = RemoveTree(d, e.images.BaseTag())
				}
			}
		}
		if err := e.buildMirror(p, r, m); err != nil {
			return err
		}
	}
	return nil
}

func (e *Engine) buildMirror(p *store.Project, r store.Repo, m string) error {
	stage, err := os.MkdirTemp(e.spoolDir(), "mirror-")
	if err != nil {
		return err
	}
	defer os.RemoveAll(stage)
	built := filepath.Join(stage, "x.git")
	if r.URL != "" {
		// The mirror starts as a local copy of the host-only upstream cache. --no-hardlinks:
		// the mirror must not share files with it.
		l := e.lock("upstream:" + e.upstreamPath(p.ID, r.Name)) // (as refreshUpstream, which may clone it too)
		l.Lock()
		err := e.ensureUpstream(context.Background(), p, r)
		l.Unlock()
		if err != nil {
			return err
		}
		if _, err := git(stage, "clone", "--bare", "--quiet", "--no-hardlinks", "--", e.upstreamPath(p.ID, r.Name), built); err != nil {
			return err
		}
	} else if err := seedRepo(stage, built, r.Name); err != nil {
		return err
	}
	if err := os.Chmod(built, 0o700); err != nil {
		return err
	}
	return os.Rename(built, m) // fails if something took the name meanwhile
}

// seedRepo makes a bare repository with one commit at dst, working in stage (host-only).
func seedRepo(stage, dst, name string) error {
	if _, err := git(stage, "init", "--bare", "-q", "-b", "main", dst); err != nil {
		return err
	}
	seed := filepath.Join(stage, "seed")
	if _, err := git(stage, "init", "-q", "-b", "main", seed); err != nil {
		return err
	}
	if err := os.WriteFile(filepath.Join(seed, "README.md"), []byte("# "+name+"\n\nCreated by Switchboard.\n"), 0o644); err != nil {
		return err
	}
	if _, err := git(seed, "add", "-A"); err != nil {
		return err
	}
	if _, err := git(seed, "commit", "-q", "-m", "Initial commit"); err != nil {
		return err
	}
	_, err := git(seed, "push", "-q", dst, "main")
	return err
}

// parentBranch is the branch a helper starts from: its parent's latest committed work. A
// lean parent has none: its helpers start from the project's base, sb/main (base.go).
func (e *Engine) parentBranch(t *store.Thread) string {
	if t.ParentID == "" {
		return ""
	}
	p, err := e.st.Thread(t.ParentID)
	if err != nil {
		return ""
	}
	if e.leanNow(p) {
		return mainBranch
	}
	return p.Branch
}

// ---------- memory ----------

func (e *Engine) ensureMemory(projectID string) error {
	d := e.memoryDir(projectID)
	if _, err := os.Stat(filepath.Join(d, ".git")); err == nil {
		return nil
	}
	if err := os.MkdirAll(filepath.Join(d, "notes"), 0o700); err != nil {
		return err
	}
	_ = os.WriteFile(filepath.Join(d, "MEMORY.md"), []byte(memoryTemplate), 0o644)
	if _, err := git(d, "init", "-q", "-b", "main"); err != nil {
		return err
	}
	if _, err := git(d, "add", "-A"); err != nil {
		return err
	}
	_, err := git(d, "commit", "-q", "-m", "Initialise memory")
	return err
}

// memRel is a memory path as MemoryList reports it (cleaned, relative).
func memRel(rel string) string { return strings.TrimPrefix(filepath.Clean("/"+rel), "/") }

// safeMemPath resolves a memory path, refusing anything that escapes the memory dir.
func (e *Engine) safeMemPath(projectID, rel string) (string, error) {
	rel = strings.TrimPrefix(filepath.Clean("/"+rel), "/")
	if rel == "" || rel == "." || strings.HasPrefix(rel, ".git") {
		return "", fmt.Errorf("invalid memory path")
	}
	if !strings.HasSuffix(rel, ".md") {
		return "", fmt.Errorf("memory files must end in .md")
	}
	return filepath.Join(e.memoryDir(projectID), rel), nil
}

func (e *Engine) MemoryRead(projectID, rel string) (string, error) {
	if err := e.ensureMemory(projectID); err != nil {
		return "", err
	}
	p, err := e.safeMemPath(projectID, rel)
	if err != nil {
		return "", err
	}
	b, err := os.ReadFile(p)
	if os.IsNotExist(err) {
		return "", store.ErrNotFound
	}
	return string(b), err
}

// memoryTemplate starts a project's MEMORY.md with its two sections: rules (the user's
// decisions, which every agent follows) and facts. The prompt explains them; no prose here,
// so nothing generic turns up in memory search.
const memoryTemplate = "# Project memory\n\n## Rules\n\n## Facts\n"

func (e *Engine) MemoryWrite(projectID, threadID, rel, content, reason string) error {
	l := e.lock("memory:" + projectID) // parallel helpers would collide on git's index.lock
	l.Lock()
	defer l.Unlock()
	return e.memoryWriteLocked(projectID, threadID, rel, content, reason)
}

// MemoryEdit changes one memory file in place under the memory lock, so agents saving at
// the same time never overwrite each other's entries: old (which must occur exactly once)
// becomes new, or with old empty, new is appended as a line (creating the file).
// It isn't checked for duplicates (AgentMemoryEdit is).
func (e *Engine) MemoryEdit(projectID, threadID, rel, old, new, reason string) error {
	return e.AgentMemoryEdit(projectID, threadID, rel, old, new, reason, true)
}

// AgentMemoryWrite is an agent's memory_write: unless force, it's refused when it adds a
// near-duplicate of an entry (memdedup.go).
func (e *Engine) AgentMemoryWrite(projectID, threadID, rel, content, reason string, force bool) error {
	return e.agentMemoryChange(projectID, threadID, rel, reason, force, func(string) (string, error) { return content, nil })
}

// AgentMemoryEdit is an agent's memory_edit (see MemoryEdit), checked for duplicates
// unless force.
func (e *Engine) AgentMemoryEdit(projectID, threadID, rel, old, new, reason string, force bool) error {
	return e.agentMemoryChange(projectID, threadID, rel, reason, force, func(cur string) (string, error) {
		return applyMemoryEdit(rel, cur, old, new)
	})
}

func (e *Engine) agentMemoryChange(projectID, threadID, rel, reason string, force bool, change func(cur string) (string, error)) error {
	read := func() (string, bool, error) {
		cur, err := e.MemoryRead(projectID, rel)
		if errors.Is(err, store.ErrNotFound) {
			return "", false, nil
		}
		return cur, err == nil, err
	}
	var vecs map[string][]float32
	if !force && memRel(rel) == indexFile { // embeddings first, outside the lock (a request)
		if cur, _, err := read(); err == nil {
			if next, err := change(cur); err == nil {
				if kept, added := addedEntries(cur, next); len(added) > 0 {
					vecs = e.embedEntries(append(added, kept...))
				}
			}
		}
	}
	l := e.lock("memory:" + projectID)
	l.Lock()
	defer l.Unlock()
	cur, existed, err := read()
	if err != nil {
		return err
	}
	next, err := change(cur)
	if err != nil {
		return err
	}
	if !force {
		if err := e.checkMemoryWrite(projectID, rel, cur, next, existed, vecs); err != nil {
			return err
		}
	}
	return e.memoryWriteLocked(projectID, threadID, rel, next, reason)
}

// applyMemoryEdit is MemoryEdit's change to a file's text: old (exactly once) becomes new,
// or with old empty, new is appended as a line.
func applyMemoryEdit(rel, cur, old, new string) (string, error) {
	switch n := strings.Count(cur, old); {
	case old == "":
		if cur != "" && !strings.HasSuffix(cur, "\n") {
			cur += "\n"
		}
		return cur + strings.TrimRight(new, "\n") + "\n", nil
	case n == 0:
		return "", fmt.Errorf("the text to replace isn't in %s (read it again: it may have changed)", rel)
	case n > 1:
		return "", fmt.Errorf("the text to replace occurs %d times in %s: include more of the surrounding text", n, rel)
	default:
		i := strings.Index(cur, old)
		end := i + len(old)
		if new == "" && (i == 0 || cur[i-1] == '\n') && strings.HasPrefix(cur[end:], "\n") {
			end++ // a whole line removed: its line break goes too
		}
		return cur[:i] + new + cur[end:], nil
	}
}

func (e *Engine) memoryWriteLocked(projectID, threadID, rel, content, reason string) error {
	if err := e.ensureMemory(projectID); err != nil {
		return err
	}
	p, err := e.safeMemPath(projectID, rel)
	if err != nil {
		return err
	}
	if err := os.MkdirAll(filepath.Dir(p), 0o700); err != nil {
		return err
	}
	if err := os.WriteFile(p, []byte(content), 0o644); err != nil {
		return err
	}
	e.indexMemoryFile(projectID, memRel(rel)) // searchable even if the git commit below fails
	e.memoryChanged(projectID)
	d := e.memoryDir(projectID)
	if _, err := git(d, "add", "-A"); err != nil {
		return err
	}
	if reason == "" {
		reason = "update " + rel
	}
	if out, err := git(d, "commit", "-q", "-m", reason, "--author", memAuthor(threadID)); err != nil && !strings.Contains(out, "nothing to commit") {
		return err
	}
	e.Emit(projectID, threadID, "memory_write", map[string]string{"path": rel, "reason": reason, "by": memBy(threadID)}, false)
	e.memoryWritten(projectID, threadID)
	return nil
}

// memBy is who changed memory, as events say it: "user" or "agent <chat id>".
func memBy(threadID string) string {
	if threadID == "" {
		return "user"
	}
	return "agent " + threadID
}

// memAuthor is a memory commit's author (memoryTidyCommits finds an agent's by it).
func memAuthor(threadID string) string {
	if threadID == "" {
		return "user <user@switchboard.local>"
	}
	return "agent " + threadID + " <agent-" + threadID + "@switchboard.local>"
}

// MemoryDelete removes a memory file (the user's editor); git keeps its history.
func (e *Engine) MemoryDelete(projectID, rel string) error {
	return e.memoryDelete(projectID, "", rel, "")
}

// memoryDelete removes a memory file for the user ("" threadID) or an agent (the memory
// tidy, which removes notes nothing points to).
func (e *Engine) memoryDelete(projectID, threadID, rel, reason string) error {
	l := e.lock("memory:" + projectID)
	l.Lock()
	defer l.Unlock()
	if err := e.ensureMemory(projectID); err != nil {
		return err
	}
	p, err := e.safeMemPath(projectID, rel)
	if err != nil {
		return err
	}
	if p == filepath.Join(e.memoryDir(projectID), "MEMORY.md") {
		return fmt.Errorf("MEMORY.md is the memory's index; edit it instead")
	}
	if err := os.Remove(p); err != nil {
		if os.IsNotExist(err) {
			return store.ErrNotFound
		}
		return err
	}
	e.indexMemoryFile(projectID, memRel(rel))
	e.memoryChanged(projectID)
	d := e.memoryDir(projectID)
	if _, err := git(d, "add", "-A"); err != nil {
		return err
	}
	msg := "delete " + rel
	if reason != "" {
		msg += ": " + reason
	}
	if _, err := git(d, "commit", "-q", "-m", msg, "--author", memAuthor(threadID)); err != nil {
		return err
	}
	e.Emit(projectID, threadID, "memory_write", map[string]string{"path": rel, "reason": "deleted", "by": memBy(threadID)}, false)
	e.memoryWritten(projectID, threadID)
	return nil
}

func (e *Engine) MemoryList(projectID string) ([]string, error) {
	if err := e.ensureMemory(projectID); err != nil {
		return nil, err
	}
	d := e.memoryDir(projectID)
	var out []string
	err := filepath.WalkDir(d, func(path string, de os.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if de.IsDir() && de.Name() == ".git" {
			return filepath.SkipDir
		}
		if !de.IsDir() && strings.HasSuffix(path, ".md") {
			rel, _ := filepath.Rel(d, path)
			out = append(out, rel)
		}
		return nil
	})
	return out, err
}
