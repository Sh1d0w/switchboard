package core

import (
	"bufio"
	"bytes"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path"
	"path/filepath"
	"regexp"
	"slices"
	"sort"
	"strconv"
	"strings"
	"sync"
	"time"
)

// Stack detection: what a project's repositories are built with, read from their files with
// fixed rules (no model), and a bootstrap script that installs it on the base image
// (stackscript.go). Files are read from the host-only upstream copy of each repository
// (never the agent-writable mirror), on its default branch: the root and two levels of
// directories below it, for monorepos. All of it is bounded: one git process per
// repository, a cap on directories, entries, files per stack and bytes read.

// Stack is one toolchain a repository needs.
type Stack struct {
	Kind     string   `json:"kind"`               // go, node, python, rust, jvm, ruby, php, cpp, qt
	Name     string   `json:"name"`               // what the chip says, e.g. "Go 1.24.3" or "Node 20 · pnpm 9"
	Version  string   `json:"version,omitempty"`  // the version the image gets
	Tools    []string `json:"tools,omitempty"`    // package managers and build tools, e.g. pnpm@9.1.0, gradle
	Packages []string `json:"packages,omitempty"` // Debian packages it adds
	Repo     string   `json:"repo"`
	Evidence []string `json:"evidence"` // the files it was read from, e.g. web/package.json
	Notes    []string `json:"notes,omitempty"`

	want       string   // what to install beyond the base image ("": the base image's, or the latest)
	exts       []string // php: extensions composer.json requires
	components []string // rust: rustup components the toolchain file asks for
	cmakeMin   string   // cpp: the newest cmake_minimum_required
}

// StackReport is what Detect from repos shows: the stacks, and a script that sets them up.
type StackReport struct {
	Repos  []RepoScan `json:"repos"`
	Stacks []Stack    `json:"stacks"`
	Notes  []string   `json:"notes"`
	Script string     `json:"script"` // "" when nothing was recognised
}

// RepoScan says what was read of one repository.
type RepoScan struct {
	Name   string `json:"name"`
	Branch string `json:"branch,omitempty"`
	Commit string `json:"commit,omitempty"`
	Error  string `json:"error,omitempty"`
}

const (
	maxScanDepth   = 2         // directories below the root that are looked at (apps/web/package.json)
	maxScanDirs    = 200       // directories read per repository
	maxTreeEntries = 2000      // entries looked at per directory
	maxPerKind     = 50        // files one detector reads
	maxScanFile    = 256 << 10 // bigger files aren't read (lockfiles only count by name)
	maxScanBytes   = 8 << 20   // read per repository, all files together
	maxNotes       = 12
	maxNoteLen     = 240
)

// One detection per project at a time; callers meanwhile share its result.
type stackFlight struct {
	done chan struct{}
	rep  *StackReport
	err  error
}

var (
	stackFlightsMu sync.Mutex
	stackFlights   = map[string]*stackFlight{}
)

// DetectStack reads the project's repositories and proposes a bootstrap script.
func (e *Engine) DetectStack(ctx context.Context, projectID string) (*StackReport, error) {
	stackFlightsMu.Lock()
	if f, ok := stackFlights[projectID]; ok {
		stackFlightsMu.Unlock()
		select {
		case <-f.done:
			return f.rep, f.err
		case <-ctx.Done():
			return nil, ctx.Err()
		}
	}
	f := &stackFlight{done: make(chan struct{})}
	stackFlights[projectID] = f
	stackFlightsMu.Unlock()
	defer func() {
		stackFlightsMu.Lock()
		delete(stackFlights, projectID)
		stackFlightsMu.Unlock()
		close(f.done)
	}()
	f.rep, f.err = e.detectStack(ctx, projectID)
	return f.rep, f.err
}

func (e *Engine) detectStack(ctx context.Context, projectID string) (*StackReport, error) {
	p, err := e.st.Project(projectID)
	if err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(ctx, 50*time.Second)
	defer cancel()
	e.refreshUpstream(ctx, p) // the latest commits; failures show as the project's warnings
	rep := &StackReport{Repos: []RepoScan{}, Stacks: []Stack{}, Notes: []string{}}
	for _, r := range ProjectRepos(p) {
		scan := RepoScan{Name: r.Name}
		up := e.upstreamPath(p.ID, r.Name)
		branch := r.Branch
		if r.URL != "" && branch == "" && exists(filepath.Join(up, "HEAD")) {
			branch, _ = gitEnvCtx(ctx, up, nil, "symbolic-ref", "--short", "HEAD")
		}
		commit := ""
		switch {
		case r.URL == "":
			scan.Error = "A new repository: nothing to read yet."
		case !exists(filepath.Join(up, "HEAD")):
			scan.Error = "Couldn't fetch it yet."
		case !branchNameRe.MatchString(branch) || strings.Contains(branch, ".."):
			scan.Error = "No default branch."
		default:
			commit, _ = gitEnvCtx(ctx, up, nil, "rev-parse", "-q", "--verify", "refs/heads/"+branch+"^{commit}")
			if !shaRe.MatchString(commit) {
				scan.Error, commit = "Branch "+branch+" has no commits.", ""
			}
		}
		if commit != "" {
			tree, err := readGitTree(ctx, up, commit)
			if err != nil {
				scan.Error = "Couldn't read its files."
			} else {
				scan.Branch, scan.Commit = branch, commit
				st, notes := detectStacks(r.Name, tree)
				tree.Close()
				rep.Stacks = append(rep.Stacks, st...)
				rep.Notes = append(rep.Notes, notes...)
			}
		}
		rep.Repos = append(rep.Repos, scan)
	}
	if err := ctx.Err(); err != nil {
		return nil, fmt.Errorf("reading the repositories took too long: %w", err)
	}
	script, notes := bootstrapScript(rep.Stacks)
	rep.Script = script
	rep.Notes = capNotes(append(rep.Notes, notes...))
	return rep, nil
}

// capNotes keeps a readable number of distinct, short notes.
func capNotes(notes []string) []string {
	out := []string{}
	for _, n := range notes {
		if r := []rune(n); len(r) > maxNoteLen {
			n = string(r[:maxNoteLen-1]) + "…"
		}
		if !slices.Contains(out, n) && len(out) < maxNotes {
			out = append(out, n)
		}
	}
	return out
}

// ---------- reading a repository ----------

// repoFiles is a repository's files at one commit.
type repoFiles interface {
	Paths() []string         // slash-separated
	Read(path string) string // "" when missing or too big
}

// gitObjects reads objects through one `git cat-file --batch-command`. Only object ids are
// ever written to it, so no path from the repository reaches its command line or stdin.
type gitObjects struct {
	cmd *exec.Cmd
	in  io.WriteCloser
	out *bufio.Reader
}

func openGitObjects(ctx context.Context, dir string) (*gitObjects, error) {
	cmd := exec.CommandContext(ctx, "git", "cat-file", "--batch-command")
	cmd.Dir = dir
	cmd.Env = append(os.Environ(), "GIT_TERMINAL_PROMPT=0")
	cmd.WaitDelay = time.Second
	in, err := cmd.StdinPipe()
	if err != nil {
		return nil, err
	}
	out, err := cmd.StdoutPipe()
	if err != nil {
		return nil, err
	}
	if err := cmd.Start(); err != nil {
		return nil, err
	}
	return &gitObjects{cmd: cmd, in: in, out: bufio.NewReader(out)}, nil
}

func (g *gitObjects) Close() {
	_ = g.in.Close()
	_ = g.cmd.Wait()
}

// info is an object's type and size ("" when it's missing).
func (g *gitObjects) info(rev string) (string, int64, error) {
	if _, err := fmt.Fprintf(g.in, "info %s\n", rev); err != nil {
		return "", 0, err
	}
	line, err := g.out.ReadString('\n')
	if err != nil {
		return "", 0, err
	}
	f := strings.Fields(line)
	if len(f) == 2 && f[1] == "missing" {
		return "", 0, nil
	}
	if len(f) != 3 {
		return "", 0, fmt.Errorf("cat-file: %q", line)
	}
	size, err := strconv.ParseInt(f[2], 10, 64)
	return f[1], size, err
}

func (g *gitObjects) contents(rev string, size int64) ([]byte, error) {
	if _, err := fmt.Fprintf(g.in, "contents %s\n", rev); err != nil {
		return nil, err
	}
	if _, err := g.out.ReadString('\n'); err != nil { // the header, as for info
		return nil, err
	}
	buf := make([]byte, size+1) // and a newline
	if _, err := io.ReadFull(g.out, buf); err != nil {
		return nil, err
	}
	return buf[:size], nil
}

type gitTree struct {
	objs   *gitObjects
	blobs  map[string]string // path → object id
	cache  map[string]string
	budget int64
}

// readGitTree lists a commit's files, the root first and two levels of directories below.
func readGitTree(ctx context.Context, dir, commit string) (*gitTree, error) {
	objs, err := openGitObjects(ctx, dir)
	if err != nil {
		return nil, err
	}
	t := &gitTree{objs: objs, blobs: map[string]string{}, cache: map[string]string{}, budget: maxScanBytes}
	type todo struct {
		path, rev string
		depth     int
	}
	queue := []todo{{"", commit + "^{tree}", 0}}
	for dirs := 0; len(queue) > 0 && dirs < maxScanDirs; dirs++ {
		d := queue[0]
		queue = queue[1:]
		typ, size, err := objs.info(d.rev)
		if err != nil {
			objs.Close()
			return nil, err
		}
		if typ != "tree" || size > maxScanFile {
			continue
		}
		body, err := objs.contents(d.rev, size)
		if err != nil {
			objs.Close()
			return nil, err
		}
		for _, e := range parseTree(body, len(commit)/2) {
			p := path.Join(d.path, e.name)
			switch {
			case e.mode == "40000" && d.depth < maxScanDepth && !skipDir(e.name):
				queue = append(queue, todo{p, e.oid, d.depth + 1})
			case e.mode == "100644" || e.mode == "100755":
				t.blobs[p] = e.oid
			}
		}
	}
	return t, nil
}

type treeEntry struct{ mode, name, oid string }

// parseTree reads a git tree object: "<mode> <name>\0<id>" repeated (at most maxTreeEntries).
func parseTree(b []byte, idLen int) []treeEntry {
	var out []treeEntry
	for len(b) > 0 && len(out) < maxTreeEntries {
		sp := bytes.IndexByte(b, ' ')
		nul := bytes.IndexByte(b, 0)
		if sp < 0 || nul < sp || len(b) < nul+1+idLen {
			break
		}
		out = append(out, treeEntry{string(b[:sp]), string(b[sp+1 : nul]), fmt.Sprintf("%x", b[nul+1:nul+1+idLen])})
		b = b[nul+1+idLen:]
	}
	return out
}

func (t *gitTree) Close() { t.objs.Close() }

func (t *gitTree) Paths() []string {
	out := make([]string, 0, len(t.blobs))
	for p := range t.blobs {
		out = append(out, p)
	}
	return out
}

func (t *gitTree) Read(p string) string {
	if s, ok := t.cache[p]; ok {
		return s
	}
	oid, ok := t.blobs[p]
	if !ok {
		return ""
	}
	t.cache[p] = ""
	typ, size, err := t.objs.info(oid)
	if err != nil || typ != "blob" || size > maxScanFile || size > t.budget {
		return ""
	}
	b, err := t.objs.contents(oid, size)
	if err != nil {
		return ""
	}
	t.budget -= size
	t.cache[p] = string(b)
	return t.cache[p]
}

// skipDirs hold code that isn't the project's own build.
var skipDirs = map[string]bool{"node_modules": true, "vendor": true, "third_party": true, "testdata": true,
	"fixtures": true, "examples": true, "example": true, "docs": true, "dist": true, "build": true, "target": true}

func skipDir(name string) bool { return skipDirs[name] || strings.HasPrefix(name, ".") }

// scanPaths keeps the files detection looks at, the root's first.
func scanPaths(all []string) []string {
	var out []string
	for _, p := range all {
		parts := strings.Split(p, "/")
		if len(parts) > maxScanDepth+1 || slices.ContainsFunc(parts[:len(parts)-1], skipDir) {
			continue
		}
		out = append(out, p)
	}
	sort.Slice(out, func(i, j int) bool {
		di, dj := strings.Count(out[i], "/"), strings.Count(out[j], "/")
		if di != dj {
			return di < dj
		}
		return out[i] < out[j]
	})
	return out
}

// ---------- detection ----------

var (
	goLineRe       = map[string]*regexp.Regexp{"go": regexp.MustCompile(`(?m)^\s*go\s+(?:go)?([0-9][0-9.]*)\s*(?://.*)?$`), "toolchain": regexp.MustCompile(`(?m)^\s*toolchain\s+(?:go)?([0-9][0-9.]*)\s*(?://.*)?$`)}
	pnpmLockRe     = regexp.MustCompile(`(?m)^lockfileVersion:\s*'?([0-9.]+)`)
	sdkmanJavaRe   = regexp.MustCompile(`(?m)^\s*java\s*=\s*(\S+)`)
	javaMajorRe    = regexp.MustCompile(`(?:^|[^0-9.])(1\.[5-8]|[0-9]{1,2})(?:[^0-9]|$)`)
	gemfileRubyRe  = regexp.MustCompile(`(?m)^\s*ruby\s+["']([^"']+)["']`)
	lockRubyRe     = regexp.MustCompile(`(?m)^RUBY VERSION\s*\n\s+ruby ([0-9]+\.[0-9]+\.[0-9]+)`)
	lockBundlerRe  = regexp.MustCompile(`(?m)^BUNDLED WITH\s*\n\s+([0-9][0-9.]*)`)
	findPackageRe  = regexp.MustCompile(`(?i)find_package\s*\(\s*([A-Za-z0-9_+.-]+)`)
	cmakeMinRe     = regexp.MustCompile(`(?i)cmake_minimum_required\s*\(\s*VERSION\s+([0-9.]+)`)
	findQt6Re      = regexp.MustCompile(`(?is)find_package\s*\(\s*Qt6\b([^)]*)\)`)
	qt6TargetRe    = regexp.MustCompile(`\bQt6::([A-Za-z0-9]+)`)
	qtComponentRe  = regexp.MustCompile(`^[A-Z][A-Za-z0-9]+$`)
	qmakeQtRe      = regexp.MustCompile(`(?m)^\s*QT\s*[+*]?=\s*((?:[^\n\\]*\\\n)*[^\n]*)`)
	miseVersionRe  = regexp.MustCompile(`version\s*=\s*["']([^"']+)`)
	tomlStringRe   = regexp.MustCompile(`"([^"]*)"|'([^']*)'`)
	rustChannelRe  = regexp.MustCompile(`^(stable|beta|nightly|[0-9]+\.[0-9]+(\.[0-9]+)?)(-[0-9]{4}-[0-9]{2}-[0-9]{2})?$`)
	javaVersionRes = []*regexp.Regexp{
		regexp.MustCompile(`<(?:maven\.compiler\.(?:release|source|target)|java\.version|release)>\s*([0-9.]+)\s*<`),
		regexp.MustCompile(`JavaLanguageVersion\.of\(\s*([0-9]+)\s*\)`),
		regexp.MustCompile(`jvmToolchain\(\s*([0-9]+)\s*\)`),
		regexp.MustCompile(`(?:source|target)Compatibility\s*=\s*(?:JavaVersion\.VERSION_)?['"]?([0-9_.]+)`),
	}
)

type pin struct{ ver, file string }

type detector struct {
	f     repoFiles
	paths []string
	has   map[string]bool
	pins  map[string]pin // from .tool-versions / mise.toml, by kind (and pnpm, yarn, bun)
	notes []string
}

func detectStacks(repo string, f repoFiles) ([]Stack, []string) {
	d := &detector{f: f, paths: scanPaths(f.Paths()), has: map[string]bool{}, pins: map[string]pin{}}
	for _, p := range d.paths {
		d.has[p] = true
	}
	d.readToolPins()
	var out []Stack
	for _, fn := range []func() *Stack{d.golang, d.node, d.python, d.rust, d.jvm, d.ruby, d.php, d.cpp, d.qt} {
		if s := fn(); s != nil {
			s.Repo = repo
			slices.Sort(s.Evidence)
			s.Evidence = slices.Compact(s.Evidence)
			out = append(out, *s)
		}
	}
	notes := make([]string, 0, len(d.notes))
	for _, n := range d.notes {
		notes = append(notes, repo+": "+n)
	}
	return out, notes
}

// find returns the paths whose file name is one of names (root first, at most maxPerKind).
func (d *detector) find(names ...string) []string {
	return d.match(func(p string) bool { return slices.Contains(names, path.Base(p)) })
}

// findExt returns the paths with one of these extensions.
func (d *detector) findExt(exts ...string) []string {
	return d.match(func(p string) bool { return slices.Contains(exts, path.Ext(p)) })
}

func (d *detector) match(keep func(string) bool) []string {
	var out []string
	for _, p := range d.paths {
		if keep(p) {
			if out = append(out, p); len(out) == maxPerKind {
				break
			}
		}
	}
	return out
}

// near returns name in dir or the root, if it exists.
func (d *detector) near(dir, name string) string {
	for _, p := range []string{path.Join(dir, name), name} {
		if d.has[p] {
			return p
		}
	}
	return ""
}

var toolKinds = map[string]string{"golang": "go", "go": "go", "nodejs": "node", "node": "node", "python": "python",
	"ruby": "ruby", "java": "jvm", "rust": "rust", "php": "php", "pnpm": "pnpm", "yarn": "yarn", "bun": "bun"}

// readToolPins reads the root's .tool-versions (asdf) and mise.toml.
func (d *detector) readToolPins() {
	set := func(tool, ver, file string) {
		kind, ok := toolKinds[tool]
		if !ok {
			if safeWord(tool) {
				d.notes = append(d.notes, fmt.Sprintf("%s lists %s, which isn't set up automatically.", file, tool))
			}
			return
		}
		if kind == "jvm" {
			ver = javaMajor(ver)
		} else {
			ver = cleanVer(ver)
		}
		if _, dup := d.pins[kind]; !dup && ver != "" {
			d.pins[kind] = pin{ver, file}
		}
	}
	if d.has[".tool-versions"] {
		for _, line := range strings.Split(d.f.Read(".tool-versions"), "\n") {
			if f := strings.Fields(strings.SplitN(line, "#", 2)[0]); len(f) >= 2 {
				set(f[0], f[1], ".tool-versions")
			}
		}
	}
	for _, file := range []string{"mise.toml", ".mise.toml"} {
		if !d.has[file] {
			continue
		}
		vals, keys := tomlValues(d.f.Read(file))
		for _, k := range keys {
			tool, ok := strings.CutPrefix(k, "tools.")
			if !ok {
				continue
			}
			v := vals[k]
			if s := tomlStrings(v); len(s) > 0 { // ["20", "18"] or { version = "20" }
				v = s[0]
			}
			if m := miseVersionRe.FindStringSubmatch(vals[k]); m != nil {
				v = m[1]
			}
			set(tool, v, file)
		}
	}
}

func (d *detector) golang() *Stack {
	mods := d.find("go.mod", "go.work")
	p := d.pins["go"]
	if len(mods) == 0 && p.ver == "" {
		return nil
	}
	s := &Stack{Kind: "go", Evidence: mods}
	for _, m := range mods {
		txt := d.f.Read(m)
		v := goDirective(txt, "toolchain")
		if v == "" {
			v = goDirective(txt, "go")
		}
		if verNewer(v, s.want) {
			s.want = v
		}
	}
	// before Go 1.21 the go line was only the language version: the latest Go builds it
	if s.want != "" && !verNewer(s.want, "1.20.99") {
		s.Notes = append(s.Notes, "go.mod says go "+s.want+", a language version from before Go 1.21: the latest Go builds it.")
		s.want = ""
	}
	if p.ver != "" {
		s.want = p.ver
		s.Evidence = append(s.Evidence, p.file)
	}
	s.Version = s.want
	s.Name = label("Go", or(s.want, "latest"))
	return s
}

func goDirective(modfile, key string) string {
	m := goLineRe[key].FindStringSubmatch(modfile)
	if m == nil {
		return ""
	}
	return cleanVer(m[1])
}

const baseNode = "24" // the base image's Node, which the runner needs

var nodeCodenames = map[string]string{"argon": "4", "boron": "6", "carbon": "8", "dubnium": "10", "erbium": "12",
	"fermium": "14", "gallium": "16", "hydrogen": "18", "iron": "20", "jod": "22", "krypton": "24"}

func (d *detector) node() *Stack {
	pkgs := d.find("package.json")
	p := d.pins["node"]
	if len(pkgs) == 0 && p.ver == "" {
		return nil
	}
	s := &Stack{Kind: "node", Evidence: slices.Clone(pkgs)}
	if p.file != "" {
		s.Evidence = append(s.Evidence, p.file)
	}
	engines := ""
	tools := map[string]string{} // pnpm, yarn, bun → version ("" any, "berry" Yarn 2+)
	setTool := func(name, ver string) {
		if _, ok := tools[name]; !ok || (tools[name] == "" && ver != "") {
			tools[name] = ver
		}
	}
	for _, name := range []string{"pnpm", "yarn", "bun"} {
		if tp, ok := d.pins[name]; ok {
			tools[name] = tp.ver
		}
	}
	for _, pj := range pkgs {
		dir := path.Dir(pj)
		var meta struct {
			Engines        map[string]any `json:"engines"`
			PackageManager string         `json:"packageManager"`
			Volta          map[string]any `json:"volta"`
		}
		_ = json.Unmarshal([]byte(d.f.Read(pj)), &meta)
		if v, _ := meta.Engines["node"].(string); engines == "" {
			engines = v
		}
		if v, _ := meta.Volta["node"].(string); p.ver == "" && cleanVer(v) != "" {
			p = pin{cleanVer(v), pj}
		}
		if name, ver, ok := strings.Cut(meta.PackageManager, "@"); ok && (name == "pnpm" || name == "yarn" || name == "bun") {
			ver, _, _ = strings.Cut(ver, "+") // pnpm@9.1.0+sha512.…
			setTool(name, cleanVer(ver))
		}
		for _, f := range []string{".nvmrc", ".node-version"} {
			if q := d.near(dir, f); q != "" && p.ver == "" {
				p = pin{nodeAlias(firstLine(d.f.Read(q))), q}
				s.Evidence = append(s.Evidence, q)
			}
		}
		if q := d.near(dir, "pnpm-lock.yaml"); q != "" {
			s.Evidence = append(s.Evidence, q)
			setTool("pnpm", pnpmFromLock(d.f.Read(q)))
		}
		if q := d.near(dir, "yarn.lock"); q != "" {
			s.Evidence = append(s.Evidence, q)
			if d.near(dir, ".yarnrc.yml") != "" {
				setTool("yarn", "berry")
			} else {
				setTool("yarn", "")
			}
		}
		for _, f := range []string{"bun.lock", "bun.lockb"} {
			if q := d.near(dir, f); q != "" {
				s.Evidence = append(s.Evidence, q)
				setTool("bun", "")
			}
		}
	}
	if p.ver != "" {
		if major(p.ver) != baseNode {
			s.want = p.ver
		}
	} else if engines != "" {
		want, ok := pick(engines, baseNode, []string{"22", "20", "18", "16"}, "npm")
		s.want = want
		if !ok {
			d.notes = append(d.notes, "no Node version matches engines.node "+quoteShort(engines)+"; Node 24 it is.")
		}
	}
	for _, name := range []string{"pnpm", "yarn", "bun"} {
		if v, ok := tools[name]; ok {
			s.Tools = append(s.Tools, tool(name, v))
		}
	}
	s.Version = or(s.want, baseNode)
	s.Name = label("Node", s.Version, s.Tools...)
	if s.want != "" {
		m := major(s.want)
		s.Notes = append(s.Notes, fmt.Sprintf("Node %s goes in /opt/node%s; `node` stays Node %s, which Switchboard's runner needs. Use /opt/node%s/bin/node, or put /opt/node%s/bin first in PATH.", m, m, baseNode, m, m))
	}
	return s
}

func nodeAlias(v string) string {
	v = strings.ToLower(strings.TrimSpace(v))
	if name, ok := strings.CutPrefix(v, "lts/"); ok {
		return nodeCodenames[name] // lts/* and unknown names: the base image's
	}
	return cleanVer(v) // node, stable, latest: ""
}

// pnpmFromLock: the pnpm that wrote a lockfile, from its version ("" for the current one).
func pnpmFromLock(lock string) string {
	m := pnpmLockRe.FindStringSubmatch(lock)
	if m == nil {
		return ""
	}
	switch major(m[1]) {
	case "5":
		return "7"
	case "6":
		return "8"
	}
	return ""
}

const basePython = "3.11" // Debian 12's

func (d *detector) python() *Stack {
	ev := d.match(func(p string) bool {
		b := path.Base(p)
		return slices.Contains([]string{"pyproject.toml", "setup.py", "setup.cfg", "Pipfile", "uv.lock", "poetry.lock", "pdm.lock", ".python-version"}, b) ||
			(strings.HasPrefix(b, "requirements") && strings.HasSuffix(b, ".txt"))
	})
	p := d.pins["python"]
	if len(ev) == 0 && p.ver == "" {
		return nil
	}
	s := &Stack{Kind: "python", Evidence: ev}
	if p.file != "" {
		s.Evidence = append(s.Evidence, p.file)
	}
	spec := ""
	tools := map[string]bool{}
	for _, f := range ev {
		switch path.Base(f) {
		case ".python-version":
			if p.ver == "" {
				p = pin{cleanVer(firstLine(d.f.Read(f))), f}
			}
		case "uv.lock":
			tools["uv"] = true
		case "poetry.lock":
			tools["poetry"] = true
		case "pdm.lock":
			tools["pdm"] = true
		case "Pipfile":
			tools["pipenv"] = true
			vals, _ := tomlValues(d.f.Read(f))
			if v := cleanVer(or(vals["requires.python_full_version"], vals["requires.python_version"])); p.ver == "" && v != "" {
				p = pin{v, f}
			}
		case "pyproject.toml":
			vals, keys := tomlValues(d.f.Read(f))
			if spec == "" {
				spec = or(vals["project.requires-python"], vals["tool.poetry.dependencies.python"])
			}
			for _, k := range keys {
				for _, t := range []string{"uv", "poetry", "pdm"} {
					tools[t] = tools[t] || strings.HasPrefix(k, "tool."+t+".")
				}
			}
		}
	}
	if p.ver != "" {
		s.want = pythonVersion(p.ver)
		if s.want == "" && majorMinor(p.ver) != basePython && strings.Contains(p.ver, ".") {
			d.notes = append(d.notes, p.file+" asks for Python "+p.ver+", which uv doesn't install; Python 3.11 it is.")
		}
	} else if spec != "" {
		want, ok := pick(spec, basePython, []string{"3.12", "3.13", "3.10", "3.9", "3.8", "3.14"}, "pep")
		s.want = want
		if !ok {
			d.notes = append(d.notes, "no Python version matches requires-python "+quoteShort(spec)+"; Python 3.11 it is.")
		}
	}
	s.Tools = []string{"uv"}
	for _, t := range []string{"poetry", "pdm", "pipenv"} {
		if tools[t] {
			s.Tools = append(s.Tools, t)
		}
	}
	s.Version = or(s.want, basePython)
	s.Name = label("Python", s.Version, s.Tools[1:]...)
	return s
}

// pythonVersion: a pin uv can install beside the base image's ("" for the base's own, a
// bare major, or anything before 3.8).
func pythonVersion(v string) string {
	pv := parseVer(v)
	if pv.n < 2 || pv.p[0] != 3 || pv.p[1] < 8 || majorMinor(v) == basePython {
		return ""
	}
	return v
}

func (d *detector) rust() *Stack {
	cargo := d.find("Cargo.toml")
	p := d.pins["rust"]
	if len(cargo) == 0 && p.ver == "" {
		return nil
	}
	s := &Stack{Kind: "rust", Evidence: cargo}
	if p.ver != "" {
		s.want = p.ver
		s.Evidence = append(s.Evidence, p.file)
	}
	for _, f := range d.find("rust-toolchain.toml", "rust-toolchain") {
		txt := d.f.Read(f)
		channel := firstLine(txt)
		vals, _ := tomlValues(txt)
		if strings.Contains(txt, "[toolchain]") {
			channel = vals["toolchain.channel"]
		}
		if s.want == "" && rustChannelRe.MatchString(channel) {
			s.want = channel
			s.Evidence = append(s.Evidence, f)
		}
		for _, c := range tomlStrings(vals["toolchain.components"]) {
			if safeWord(c) && !slices.Contains(s.components, c) {
				s.components = append(s.components, c)
			}
		}
	}
	s.Version = or(s.want, "stable")
	s.Name = label("Rust", s.Version)
	return s
}

func (d *detector) jvm() *Stack {
	maven := d.find("pom.xml")
	gradle := d.find("build.gradle", "build.gradle.kts", "settings.gradle", "settings.gradle.kts")
	p := d.pins["jvm"]
	if len(maven) == 0 && len(gradle) == 0 && p.ver == "" {
		return nil
	}
	s := &Stack{Kind: "jvm", Evidence: append(slices.Clone(maven), gradle...)}
	if p.file != "" {
		s.Evidence = append(s.Evidence, p.file)
	}
	for _, f := range []string{".java-version", ".sdkmanrc"} {
		if d.has[f] && p.ver == "" {
			txt := d.f.Read(f)
			if f == ".sdkmanrc" {
				m := sdkmanJavaRe.FindStringSubmatch(txt)
				if m == nil {
					continue
				}
				txt = m[1]
			}
			if v := javaMajor(firstLine(txt)); v != "" {
				p = pin{v, f}
				s.Evidence = append(s.Evidence, f)
			}
		}
	}
	kotlin, found := false, ""
	for _, f := range s.Evidence {
		txt := d.f.Read(f)
		kotlin = kotlin || strings.Contains(txt, "kotlin")
		for _, re := range javaVersionRes {
			for _, m := range re.FindAllStringSubmatch(txt, -1) {
				if v := javaMajor(strings.ReplaceAll(m[1], "_", ".")); verNewer(v, found) {
					found = v
				}
			}
		}
	}
	asked := or(p.ver, found, "21")
	s.want = adoptiumJDK(asked)
	if s.want != asked {
		s.Notes = append(s.Notes, "Java "+asked+" isn't packaged for Debian 12 by Adoptium: the image gets Java "+s.want+".")
	}
	for _, b := range maven {
		if d.near(path.Dir(b), "mvnw") == "" && !slices.Contains(s.Tools, "maven") {
			s.Tools = append(s.Tools, "maven")
		}
	}
	for _, b := range gradle {
		if d.near(path.Dir(b), "gradlew") == "" && !slices.Contains(s.Tools, "gradle") {
			s.Tools = append(s.Tools, "gradle")
		}
	}
	var shown []string
	if len(maven) > 0 {
		shown = append(shown, "maven")
	}
	if len(gradle) > 0 {
		shown = append(shown, "gradle")
	}
	s.Version = s.want
	s.Name = label("Java", s.want, shown...)
	if kotlin {
		s.Name = label("Kotlin · JDK", s.want, shown...)
	}
	return s
}

// javaMajor: "21", "1.8", "temurin-21.0.2+13.0.LTS", "17.0.9-tem" → the major version.
func javaMajor(v string) string {
	m := javaMajorRe.FindStringSubmatch(v)
	if m == nil {
		return ""
	}
	n, _ := strconv.Atoi(strings.TrimPrefix(m[1], "1."))
	if n < 8 || n > 40 {
		return ""
	}
	return strconv.Itoa(n)
}

// adoptiumJDK: the nearest JDK at or above major that Adoptium's Debian 12 repository has
// (8, 11, 17, and 20 onwards).
func adoptiumJDK(major string) string {
	n, _ := strconv.Atoi(major)
	for _, have := range []int{8, 11, 17, 20} {
		if n <= have {
			return strconv.Itoa(have)
		}
	}
	return major
}

const baseRuby = "3.1" // Debian 12's

func (d *detector) ruby() *Stack {
	gemfiles := d.find("Gemfile")
	p := d.pins["ruby"]
	if len(gemfiles) == 0 && p.ver == "" {
		return nil
	}
	s := &Stack{Kind: "ruby", Evidence: slices.Clone(gemfiles)}
	if p.file != "" {
		s.Evidence = append(s.Evidence, p.file)
	}
	spec, bundler := "", ""
	for _, g := range gemfiles {
		dir := path.Dir(g)
		if q := d.near(dir, ".ruby-version"); q != "" && p.ver == "" {
			p = pin{cleanVer(firstLine(d.f.Read(q))), q}
			s.Evidence = append(s.Evidence, q)
		}
		if m := gemfileRubyRe.FindStringSubmatch(d.f.Read(g)); m != nil && spec == "" {
			spec = m[1]
		}
		if q := d.near(dir, "Gemfile.lock"); q != "" {
			s.Evidence = append(s.Evidence, q)
			lock := d.f.Read(q)
			if m := lockRubyRe.FindStringSubmatch(lock); m != nil && p.ver == "" {
				p = pin{m[1], q}
			}
			if m := lockBundlerRe.FindStringSubmatch(lock); m != nil && bundler == "" {
				bundler = cleanVer(m[1])
			}
		}
	}
	if p.ver == "" {
		p.ver = cleanVer(spec) // ruby "3.3.0": a pin
	}
	asked := ""
	if p.ver != "" && majorMinor(p.ver) != baseRuby {
		asked = p.ver
	} else if p.ver == "" && spec != "" && !satisfies(spec, baseRuby, "gem") {
		asked = quoteShort(spec)
	}
	if asked != "" {
		s.Notes = append(s.Notes, "The project asks for Ruby "+asked+"; the image has Debian's Ruby 3.1. Install another with a version manager (rbenv, mise) if 3.1 won't do.")
	}
	s.Tools = []string{tool("bundler", bundler)}
	s.Version = baseRuby
	s.Name = label("Ruby", baseRuby)
	return s
}

const basePHP = "8.2" // Debian 12's

var phpExts = map[string]string{"mbstring": "mbstring", "xml": "xml", "dom": "xml", "simplexml": "xml", "xmlreader": "xml",
	"xmlwriter": "xml", "xsl": "xsl", "curl": "curl", "zip": "zip", "intl": "intl", "gd": "gd", "bcmath": "bcmath",
	"soap": "soap", "pdo_mysql": "mysql", "mysqli": "mysql", "pdo_pgsql": "pgsql", "pgsql": "pgsql", "pdo_sqlite": "sqlite3",
	"sqlite3": "sqlite3", "redis": "redis", "imagick": "imagick", "gmp": "gmp", "ldap": "ldap", "opcache": "opcache",
	"readline": "readline", "xdebug": "xdebug"}

func (d *detector) php() *Stack {
	files := d.find("composer.json")
	p := d.pins["php"]
	if len(files) == 0 && p.ver == "" {
		return nil
	}
	s := &Stack{Kind: "php", Evidence: files, Tools: []string{"composer"}}
	if p.file != "" {
		s.Evidence = append(s.Evidence, p.file)
	}
	spec := ""
	for _, f := range files {
		var c struct {
			Require    map[string]any `json:"require"`
			RequireDev map[string]any `json:"require-dev"`
			Config     struct {
				Platform map[string]any `json:"platform"`
			} `json:"config"`
		}
		_ = json.Unmarshal([]byte(d.f.Read(f)), &c)
		if v, _ := c.Config.Platform["php"].(string); p.ver == "" && cleanVer(v) != "" {
			p = pin{cleanVer(v), f}
		}
		if v, _ := c.Require["php"].(string); spec == "" {
			spec = v
		}
		for _, req := range []map[string]any{c.Require, c.RequireDev} {
			for name := range req {
				if ext, ok := phpExts[strings.ToLower(strings.TrimPrefix(name, "ext-"))]; ok && strings.HasPrefix(name, "ext-") && !slices.Contains(s.exts, ext) {
					s.exts = append(s.exts, ext)
				}
			}
		}
	}
	slices.Sort(s.exts)
	asked := ""
	if p.ver != "" && majorMinor(p.ver) != basePHP {
		asked = majorMinor(p.ver)
	} else if p.ver == "" && spec != "" && !satisfies(spec, basePHP, "composer") {
		asked = quoteShort(spec)
	}
	if asked != "" {
		s.Notes = append(s.Notes, "The project needs PHP "+asked+"; the base has 8.2.")
	}
	s.Version = basePHP
	s.Packages = phpPackages(s.exts)
	s.Name = label("PHP", basePHP, "composer")
	return s
}

func phpPackages(exts []string) []string {
	out := []string{"php" + basePHP + "-cli"}
	for _, e := range append([]string{"curl", "mbstring", "xml", "zip"}, exts...) {
		if p := "php" + basePHP + "-" + e; !slices.Contains(out, p) {
			out = append(out, p)
		}
	}
	slices.Sort(out)
	return out
}

// cLibs: Debian packages for libraries a CMake find_package names.
var cLibs = map[string][]string{"openssl": {"libssl-dev"}, "zlib": {"zlib1g-dev"}, "curl": {"libcurl4-openssl-dev"},
	"boost": {"libboost-all-dev"}, "sqlite3": {"libsqlite3-dev"}, "gtest": {"libgtest-dev"}, "googletest": {"libgtest-dev"},
	"fmt": {"libfmt-dev"}, "spdlog": {"libspdlog-dev"}, "nlohmann_json": {"nlohmann-json3-dev"},
	"protobuf": {"libprotobuf-dev", "protobuf-compiler"}, "sdl2": {"libsdl2-dev"}, "glfw3": {"libglfw3-dev"},
	"opengl": {"libgl-dev"}, "vulkan": {"libvulkan-dev"}, "pkgconfig": {"pkg-config"}, "eigen3": {"libeigen3-dev"},
	"opencv": {"libopencv-dev"}, "x11": {"libx11-dev"}, "gtk3": {"libgtk-3-dev"}, "postgresql": {"libpq-dev"}}

const baseCMake = "3.25" // Debian 12's

func (d *detector) cpp() *Stack {
	cmake := d.find("CMakeLists.txt")
	if len(cmake) == 0 {
		return nil
	}
	s := &Stack{Kind: "cpp", Evidence: cmake, Tools: []string{"cmake"}}
	pkgs := map[string]bool{"pkg-config": true, "ninja-build": true}
	for _, f := range cmake {
		txt := d.f.Read(f)
		if m := cmakeMinRe.FindStringSubmatch(txt); m != nil && verNewer(majorMinor(cleanVer(m[1])), s.cmakeMin) {
			s.cmakeMin = majorMinor(cleanVer(m[1]))
		}
		for _, m := range findPackageRe.FindAllStringSubmatch(txt, -1) {
			for _, p := range cLibs[strings.ToLower(m[1])] {
				pkgs[p] = true
			}
		}
	}
	if verNewer(s.cmakeMin, baseCMake) {
		s.Notes = append(s.Notes, "CMake "+s.cmakeMin+" or newer comes from PyPI (Debian 12 has 3.25).")
	} else {
		pkgs["cmake"] = true
	}
	s.Packages = sortedKeys(pkgs)
	s.Name = label("C/C++", "", s.Tools...)
	return s
}

// qtModules: Debian packages for Qt 6 modules (CMake component or qmake QT name, lowercased).
var qtModules = map[string][]string{
	"qml":               {"qt6-declarative-dev", "qml6-module-qtquick", "qml6-module-qtqml-workerscript"},
	"quick":             {"qt6-declarative-dev", "qml6-module-qtquick", "qml6-module-qtquick-window", "qml6-module-qtqml-workerscript"},
	"quickcontrols2":    {"qt6-declarative-dev", "qml6-module-qtquick-controls", "qml6-module-qtquick-templates", "qml6-module-qtquick-layouts"},
	"quicklayouts":      {"qt6-declarative-dev", "qml6-module-qtquick-layouts"},
	"quickwidgets":      {"qt6-declarative-dev"},
	"quicktest":         {"qt6-declarative-dev"},
	"webenginequick":    {"qt6-webengine-dev", "qml6-module-qtwebengine"},
	"webenginecore":     {"qt6-webengine-dev"},
	"webenginewidgets":  {"qt6-webengine-dev"},
	"webchannel":        {"qt6-webchannel-dev"},
	"svg":               {"qt6-svg-dev"},
	"svgwidgets":        {"qt6-svg-dev"},
	"multimedia":        {"qt6-multimedia-dev"},
	"multimediawidgets": {"qt6-multimedia-dev"},
	"websockets":        {"qt6-websockets-dev"},
	"linguisttools":     {"qt6-l10n-tools", "qt6-tools-dev-tools"},
	"tools":             {"qt6-tools-dev"},
	"uitools":           {"qt6-tools-dev"},
	"designer":          {"qt6-tools-dev"},
	"help":              {"qt6-tools-dev"},
	"shadertools":       {"qt6-shadertools-dev"},
	"core5compat":       {"qt6-5compat-dev"},
	"charts":            {"qt6-charts-dev"},
	"positioning":       {"qt6-positioning-dev"},
	"serialport":        {"qt6-serialport-dev"},
	"waylandclient":     {"qt6-wayland-dev"},
	"waylandcompositor": {"qt6-wayland-dev"},
}

const baseQt = "6.4" // Debian 12's

var qtFindWords = []string{"REQUIRED", "COMPONENTS", "OPTIONAL_COMPONENTS", "CONFIG", "QUIET"}

func (d *detector) qt() *Stack {
	pros := d.findExt(".pro")
	modules := map[string]bool{}
	s := &Stack{Kind: "qt"}
	newer := false // than Debian's
	for _, f := range d.find("CMakeLists.txt") {
		txt := d.f.Read(f)
		found := false
		for _, m := range findQt6Re.FindAllStringSubmatch(txt, -1) {
			found = true
			for _, w := range strings.Fields(m[1]) {
				if v := cleanVer(w); v != "" && verNewer(majorMinor(v), baseQt) && !newer {
					newer = true
					s.Notes = append(s.Notes, "The project asks for Qt "+v+"; Debian 12 has Qt 6.4.")
				} else if qtComponentRe.MatchString(w) && !slices.Contains(qtFindWords, w) {
					modules[strings.ToLower(w)] = true
				}
			}
		}
		for _, m := range qt6TargetRe.FindAllStringSubmatch(txt, -1) {
			found = true
			modules[strings.ToLower(m[1])] = true
		}
		if strings.Contains(txt, "qt_add_qml_module") {
			modules["quick"] = true
		}
		if found {
			s.Evidence = append(s.Evidence, f)
		}
	}
	for _, f := range pros {
		s.Evidence = append(s.Evidence, f)
		for _, m := range qmakeQtRe.FindAllStringSubmatch(d.f.Read(f), -1) {
			for _, w := range strings.Fields(strings.ReplaceAll(m[1], "\\", " ")) {
				modules[strings.ToLower(w)] = true
			}
		}
	}
	if len(s.Evidence) == 0 {
		return nil
	}
	pkgs := map[string]bool{"qt6-base-dev": true, "qt6-base-dev-tools": true}
	if len(pros) > 0 {
		pkgs["qmake6"] = true
		s.Tools = []string{"qmake"}
	}
	for m := range modules {
		for _, p := range qtModules[m] {
			pkgs[p] = true
		}
	}
	s.Packages = sortedKeys(pkgs)
	s.Version = baseQt
	s.Name = label("Qt", "6", s.Tools...)
	s.Notes = append(s.Notes, "Containers have no display: run Qt tests with QT_QPA_PLATFORM=offscreen.")
	return s
}

// ---------- versions ----------

var verRe = regexp.MustCompile(`^[0-9]+(\.[0-9]+){0,2}$`)

// cleanVer: a plain version ("20", "3.12", "1.24.3"), or "" for anything else, so only
// these ever reach a script.
func cleanVer(v string) string {
	v = strings.TrimSpace(v)
	for _, p := range []string{"v", "go", "ruby-", "python-", "node-", "php-"} {
		v = strings.TrimPrefix(v, p)
	}
	if !verRe.MatchString(v) {
		return ""
	}
	return v
}

func major(v string) string { m, _, _ := strings.Cut(v, "."); return m }

func majorMinor(v string) string {
	parts := strings.SplitN(v, ".", 3)
	if len(parts) < 2 {
		return v
	}
	return parts[0] + "." + parts[1]
}

type ver struct {
	p [3]int
	n int // how many parts were given
}

func parseVer(s string) ver {
	var v ver
	for _, part := range strings.Split(s, ".") {
		x, err := strconv.Atoi(part)
		if err != nil || v.n == 3 {
			break
		}
		v.p[v.n], v.n = x, v.n+1
	}
	return v
}

// cmpVer compares the first k parts.
func cmpVer(a, b ver, k int) int {
	for i := 0; i < k; i++ {
		if a.p[i] != b.p[i] {
			if a.p[i] < b.p[i] {
				return -1
			}
			return 1
		}
	}
	return 0
}

// verNewer: a is a newer version than b ("" is the oldest).
func verNewer(a, b string) bool {
	if a == "" || parseVer(a).n == 0 {
		return false
	}
	if b == "" {
		return true
	}
	return cmpVer(parseVer(a), parseVer(b), 3) > 0
}

var cmpRe = regexp.MustCompile(`(\^|~>|~=|~|>=|<=|>|<|===|==|=|!=)?\s*v?(\*|[xX]|[0-9]+(?:\.(?:[0-9]+|[xX*]))*)(?:[-+][0-9A-Za-z.-]+)?`)

// satisfies: does version have (as precise as it's given, e.g. "24" or "3.11") fit spec?
// dialect is npm or pep (Poetry too), where ~1.2 lets only the patch rise, or composer
// or gem, where ~1.2 (Composer) and ~> 1.2 (RubyGems) let the last given part rise.
func satisfies(spec, have, dialect string) bool {
	h := parseVer(have)
	spec = strings.ReplaceAll(strings.ReplaceAll(spec, "||", "|"), "|", "||")
	for _, alt := range strings.Split(spec, "||") {
		if lo, hi, ok := strings.Cut(alt, " - "); ok {
			alt = ">=" + lo + " <=" + hi
		}
		all := true
		for _, m := range cmpRe.FindAllStringSubmatch(alt, -1) {
			op := m[1]
			if op == "~" && dialect == "composer" {
				op = "~="
			}
			if !matchVer(op, parseVer(m[2]), h) {
				all = false
				break
			}
		}
		if all {
			return true
		}
	}
	return false
}

func matchVer(op string, want, have ver) bool {
	k := min(want.n, have.n)
	c := cmpVer(have, want, k)
	switch op {
	case ">=":
		return c >= 0
	case ">":
		return c > 0 || (c == 0 && want.n > have.n)
	case "<=":
		return c <= 0
	case "<":
		return c < 0 || (c == 0 && want.n > have.n)
	case "!=":
		return c != 0 || want.n > have.n
	case "^":
		return have.p[0] == want.p[0] && c >= 0
	case "~":
		return cmpVer(have, want, min(want.n, 2, have.n)) == 0 && c >= 0
	case "~=", "~>":
		return cmpVer(have, want, min(max(want.n-1, 1), have.n)) == 0 && c >= 0
	}
	return c == 0 // =, ==, or none: the same version (20.x, 3.12.*)
}

// pick: "" when the base image's version fits spec, else the first candidate that does.
// ok is false when nothing fits (the base image's version is used).
func pick(spec, base string, candidates []string, dialect string) (string, bool) {
	if satisfies(spec, base, dialect) {
		return "", true
	}
	for _, c := range candidates {
		if satisfies(spec, c, dialect) {
			return c, true
		}
	}
	return "", false
}

// ---------- small helpers ----------

func firstLine(s string) string {
	for _, line := range strings.Split(s, "\n") {
		if line = strings.TrimSpace(line); line != "" && !strings.HasPrefix(line, "#") {
			return line
		}
	}
	return ""
}

func or(vals ...string) string {
	for _, v := range vals {
		if v != "" {
			return v
		}
	}
	return ""
}

// quoteShort quotes a value from a repository for a note, cut short.
func quoteShort(s string) string {
	if r := []rune(s); len(r) > 40 {
		s = string(r[:40]) + "…"
	}
	return strconv.Quote(s)
}

var safeWordRe = regexp.MustCompile(`^[a-z0-9][a-z0-9._-]{0,40}$`)

func safeWord(s string) bool { return safeWordRe.MatchString(s) }

// tool: "pnpm@9.1.0", or "pnpm" when no version is asked for.
func tool(name, ver string) string {
	if ver == "" {
		return name
	}
	return name + "@" + ver
}

var toolNames = map[string]string{"cmake": "CMake", "maven": "Maven", "gradle": "Gradle", "composer": "Composer",
	"poetry": "Poetry", "pdm": "PDM", "pipenv": "Pipenv"}

// label makes a chip's text: "Node 20 · pnpm 9.1.0".
func label(name, ver string, tools ...string) string {
	out := strings.TrimSpace(name + " " + ver)
	for _, t := range tools {
		n, v, _ := strings.Cut(t, "@")
		if v == "berry" {
			v = ""
		}
		out += " · " + strings.TrimSpace(or(toolNames[n], n)+" "+v)
	}
	return out
}

func sortedKeys(m map[string]bool) []string {
	out := make([]string, 0, len(m))
	for k := range m {
		out = append(out, k)
	}
	slices.Sort(out)
	return out
}

// tomlValues reads `key = value` lines of a TOML file by "section.key" (strings unquoted,
// arrays and inline tables raw): enough for the few keys detection needs. keys keeps their
// order.
func tomlValues(txt string) (map[string]string, []string) {
	vals := map[string]string{}
	var keys []string
	section, pending, val := "", "", ""
	for _, line := range strings.Split(txt, "\n") {
		line = strings.TrimSpace(line)
		if pending != "" { // a multi-line array
			val += " " + line
			if strings.Contains(line, "]") {
				vals[pending], keys, pending = val, append(keys, pending), ""
			}
			continue
		}
		if strings.HasPrefix(line, "[") && strings.HasSuffix(line, "]") {
			section = strings.Trim(line, "[] ")
			continue
		}
		k, v, ok := strings.Cut(line, "=")
		if !ok || strings.HasPrefix(line, "#") {
			continue
		}
		k = strings.Trim(strings.TrimSpace(k), `"'`)
		if section != "" {
			k = section + "." + k
		}
		v = strings.TrimSpace(v)
		switch {
		case strings.HasPrefix(v, `"`) || strings.HasPrefix(v, "'"):
			if s := tomlStrings(v); len(s) > 0 {
				v = s[0]
			}
		case strings.HasPrefix(v, "[") && !strings.Contains(v, "]"):
			pending, val = k, v
			continue
		default:
			v, _, _ = strings.Cut(v, " #")
		}
		vals[k] = v
		keys = append(keys, k)
	}
	return vals, keys
}

// tomlStrings: the quoted strings in a TOML value.
func tomlStrings(v string) []string {
	var out []string
	for _, m := range tomlStringRe.FindAllStringSubmatch(v, -1) {
		out = append(out, m[1]+m[2])
	}
	return out
}
