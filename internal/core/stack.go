package core

import (
	"context"
	"encoding/json"
	"fmt"
	"path"
	"path/filepath"
	"regexp"
	"slices"
	"sort"
	"strconv"
	"strings"
	"time"
)

// Stack detection: what a project's repositories are built with, read from their files with
// fixed rules (no model), and a bootstrap script that installs it on the base image
// (stackscript.go). Files are read from the host-only upstream copy of each repository
// (never the agent-writable mirror), on its default branch: the root and two levels of
// directories below it, for monorepos.

// Stack is one toolchain a repository needs.
type Stack struct {
	Kind     string   `json:"kind"`               // go, node, python, rust, jvm, ruby, php, dotnet, cpp, qt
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
	Repos   []RepoScan `json:"repos"`
	Stacks  []Stack    `json:"stacks"`
	Notes   []string   `json:"notes"`
	Script  string     `json:"script"`  // "" when nothing was recognised
	Current string     `json:"current"` // the saved bootstrap script
	Differs bool       `json:"differs"` // the saved script doesn't contain Script yet
}

// RepoScan says what was read of one repository.
type RepoScan struct {
	Name   string `json:"name"`
	Branch string `json:"branch,omitempty"`
	Commit string `json:"commit,omitempty"`
	Error  string `json:"error,omitempty"`
}

// DetectStack reads the project's repositories and proposes a bootstrap script.
func (e *Engine) DetectStack(ctx context.Context, projectID string) (*StackReport, error) {
	p, err := e.st.Project(projectID)
	if err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(ctx, 50*time.Second)
	defer cancel()
	e.refreshUpstream(ctx, p) // the latest commits; failures show as the project's warnings
	rep := &StackReport{Repos: []RepoScan{}, Stacks: []Stack{}, Notes: []string{}, Current: p.Bootstrap}
	for _, r := range ProjectRepos(p) {
		scan := RepoScan{Name: r.Name}
		up := e.upstreamPath(p.ID, r.Name)
		branch := r.Branch
		if r.URL != "" && branch == "" {
			branch = defaultBranch(up)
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
			commit, _ = git(up, "rev-parse", "-q", "--verify", "refs/heads/"+branch+"^{commit}")
			if !shaRe.MatchString(commit) {
				scan.Error, commit = "Branch "+branch+" has no commits.", ""
			}
		}
		if commit != "" {
			tree, err := readGitTree(up, commit)
			if err != nil {
				scan.Error = "Couldn't read its files."
			} else {
				scan.Branch, scan.Commit = branch, commit
				st, notes := detectStacks(r.Name, tree)
				rep.Stacks = append(rep.Stacks, st...)
				rep.Notes = append(rep.Notes, notes...)
			}
		}
		rep.Repos = append(rep.Repos, scan)
	}
	script, notes := bootstrapScript(rep.Stacks)
	rep.Script = script
	rep.Notes = append(rep.Notes, notes...)
	rep.Differs = script != "" && !strings.Contains(p.Bootstrap, strings.TrimSpace(script))
	return rep, nil
}

// ---------- reading a repository ----------

// repoFiles is a repository's files at one commit.
type repoFiles interface {
	Paths() []string         // slash-separated
	Read(path string) string // "" when missing or too big
}

const (
	maxScanDepth = 2         // directories below the root that are looked at (apps/web/package.json)
	maxScanFile  = 256 << 10 // bigger files aren't read (lockfiles only count by name)
)

type gitTree struct {
	dir, commit string
	sizes       map[string]int64
}

func readGitTree(dir, commit string) (*gitTree, error) {
	out, err := git(dir, "ls-tree", "-r", "-l", "-z", commit)
	if err != nil {
		return nil, err
	}
	t := &gitTree{dir: dir, commit: commit, sizes: map[string]int64{}}
	for _, rec := range strings.Split(out, "\x00") {
		meta, p, ok := strings.Cut(rec, "\t")
		f := strings.Fields(meta) // mode type object size
		if !ok || len(f) != 4 || f[1] != "blob" || f[0] == "120000" || strings.Count(p, "/") > maxScanDepth {
			continue
		}
		size, _ := strconv.ParseInt(f[3], 10, 64)
		t.sizes[p] = size
	}
	return t, nil
}

func (t *gitTree) Paths() []string {
	out := make([]string, 0, len(t.sizes))
	for p := range t.sizes {
		out = append(out, p)
	}
	return out
}

func (t *gitTree) Read(p string) string {
	if size, ok := t.sizes[p]; !ok || size > maxScanFile {
		return ""
	}
	out, err := git(t.dir, "cat-file", "blob", t.commit+":"+p)
	if err != nil {
		return ""
	}
	return out
}

// skipDirs hold code that isn't the project's own build.
var skipDirs = map[string]bool{"node_modules": true, "vendor": true, "third_party": true, "testdata": true,
	"fixtures": true, "examples": true, "example": true, "docs": true, "dist": true, "build": true, "target": true}

// scanPaths keeps the files detection looks at, the root's first.
func scanPaths(all []string) []string {
	var out []string
	for _, p := range all {
		parts := strings.Split(p, "/")
		if len(parts) > maxScanDepth+1 {
			continue
		}
		ok := true
		for _, d := range parts[:len(parts)-1] {
			if skipDirs[d] || strings.HasPrefix(d, ".") {
				ok = false
				break
			}
		}
		if ok {
			out = append(out, p)
		}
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
	for _, fn := range []func() *Stack{d.golang, d.node, d.python, d.rust, d.jvm, d.ruby, d.php, d.dotnet, d.cpp, d.qt} {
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

// find returns the paths whose file name is one of names (root first).
func (d *detector) find(names ...string) []string {
	var out []string
	for _, p := range d.paths {
		if slices.Contains(names, path.Base(p)) {
			out = append(out, p)
		}
	}
	return out
}

// findExt returns the paths with one of these extensions.
func (d *detector) findExt(exts ...string) []string {
	var out []string
	for _, p := range d.paths {
		if slices.Contains(exts, path.Ext(p)) {
			out = append(out, p)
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
	"ruby": "ruby", "java": "jvm", "rust": "rust", "php": "php", "dotnet": "dotnet", "dotnet-core": "dotnet",
	"pnpm": "pnpm", "yarn": "yarn", "bun": "bun"}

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
			if m := regexp.MustCompile(`version\s*=\s*["']([^"']+)`).FindStringSubmatch(vals[k]); m != nil {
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
	m := regexp.MustCompile(`(?m)^\s*` + key + `\s+(?:go)?([0-9][0-9.]*)\s*(?://.*)?$`).FindStringSubmatch(modfile)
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
	tools := map[string]string{} // pnpm, yarn, bun → version ("" any)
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
		want, ok := pick(engines, baseNode, []string{"22", "20", "18", "16"})
		s.want = want
		if !ok {
			d.notes = append(d.notes, "no Node version matches engines.node "+strconv.Quote(engines)+"; Node 24 it is.")
		}
	}
	for _, name := range []string{"pnpm", "yarn", "bun"} {
		if v, ok := tools[name]; ok {
			if name == "yarn" && v == "berry" {
				v = ""
				s.Tools = append(s.Tools, "yarn@berry")
				continue
			}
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
	m := regexp.MustCompile(`(?m)^lockfileVersion:\s*'?([0-9.]+)`).FindStringSubmatch(lock)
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
	var ev []string
	for _, p := range d.paths {
		b := path.Base(p)
		if slices.Contains([]string{"pyproject.toml", "setup.py", "setup.cfg", "Pipfile", "uv.lock", "poetry.lock", "pdm.lock", ".python-version"}, b) ||
			(strings.HasPrefix(b, "requirements") && strings.HasSuffix(b, ".txt")) {
			ev = append(ev, p)
		}
	}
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
			vals, _ := tomlValues(d.f.Read(f))
			if spec == "" {
				spec = or(vals["project.requires-python"], vals["tool.poetry.dependencies.python"])
			}
			for _, t := range []string{"uv", "poetry", "pdm"} {
				for k := range vals {
					if strings.HasPrefix(k, "tool."+t+".") {
						tools[t] = true
					}
				}
			}
		}
	}
	if p.ver != "" {
		if majorMinor(p.ver) != basePython {
			s.want = p.ver
		}
	} else if spec != "" {
		want, ok := pick(spec, basePython, []string{"3.12", "3.13", "3.10", "3.9", "3.8", "3.14"})
		s.want = want
		if !ok {
			d.notes = append(d.notes, "no Python version matches requires-python "+strconv.Quote(spec)+"; Python 3.11 it is.")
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

var rustChannelRe = regexp.MustCompile(`^(stable|beta|nightly|[0-9]+\.[0-9]+(\.[0-9]+)?)(-[0-9]{4}-[0-9]{2}-[0-9]{2})?$`)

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
				m := regexp.MustCompile(`(?m)^\s*java\s*=\s*(\S+)`).FindStringSubmatch(txt)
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
	pats := []*regexp.Regexp{
		regexp.MustCompile(`<(?:maven\.compiler\.(?:release|source|target)|java\.version|release)>\s*([0-9.]+)\s*<`),
		regexp.MustCompile(`JavaLanguageVersion\.of\(\s*([0-9]+)\s*\)`),
		regexp.MustCompile(`jvmToolchain\(\s*([0-9]+)\s*\)`),
		regexp.MustCompile(`(?:source|target)Compatibility\s*=\s*(?:JavaVersion\.VERSION_)?['"]?([0-9_.]+)`),
	}
	for _, f := range s.Evidence {
		txt := d.f.Read(f)
		kotlin = kotlin || strings.Contains(txt, "kotlin")
		for _, re := range pats {
			for _, m := range re.FindAllStringSubmatch(txt, -1) {
				if v := javaMajor(strings.ReplaceAll(m[1], "_", ".")); verNewer(v, found) {
					found = v
				}
			}
		}
	}
	s.want = or(p.ver, found, "21")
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
	m := regexp.MustCompile(`(?:^|[^0-9.])(1\.[5-8]|[0-9]{1,2})(?:[^0-9]|$)`).FindStringSubmatch(v)
	if m == nil {
		return ""
	}
	n, _ := strconv.Atoi(strings.TrimPrefix(m[1], "1."))
	if n < 8 || n > 40 {
		return ""
	}
	return strconv.Itoa(n)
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
		if m := regexp.MustCompile(`(?m)^\s*ruby\s+["']([^"']+)["']`).FindStringSubmatch(d.f.Read(g)); m != nil && spec == "" {
			spec = m[1]
		}
		if q := d.near(dir, "Gemfile.lock"); q != "" {
			s.Evidence = append(s.Evidence, q)
			lock := d.f.Read(q)
			if m := regexp.MustCompile(`(?m)^RUBY VERSION\s*\n\s+ruby ([0-9]+\.[0-9]+\.[0-9]+)`).FindStringSubmatch(lock); m != nil && p.ver == "" {
				p = pin{m[1], q}
			}
			if m := regexp.MustCompile(`(?m)^BUNDLED WITH\s*\n\s+([0-9][0-9.]*)`).FindStringSubmatch(lock); m != nil && bundler == "" {
				bundler = cleanVer(m[1])
			}
		}
	}
	if p.ver == "" && cleanVer(spec) != "" { // ruby "3.3.0": a pin
		p.ver = cleanVer(spec)
	}
	if p.ver != "" {
		if majorMinor(p.ver) != baseRuby {
			s.want = p.ver
		}
	} else if spec != "" {
		want, ok := pick(spec, baseRuby, []string{"3.3", "3.4", "3.2", "3.0", "2.7"})
		s.want = want
		if !ok {
			d.notes = append(d.notes, "no Ruby version matches "+strconv.Quote(spec)+"; Ruby 3.1 it is.")
		}
	}
	s.Tools = []string{tool("bundler", bundler)}
	s.Version = or(s.want, baseRuby)
	s.Name = label("Ruby", s.Version)
	if s.want != "" {
		s.Notes = append(s.Notes, "Ruby "+s.want+" is built from source with ruby-build: the first build takes a few minutes.")
	}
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
	if p.ver != "" {
		if mm := majorMinor(p.ver); mm != basePHP && strings.Contains(mm, ".") {
			s.want = mm
		}
	} else if spec != "" {
		want, ok := pick(spec, basePHP, []string{"8.3", "8.4", "8.1", "8.0", "7.4"})
		s.want = want
		if !ok {
			d.notes = append(d.notes, "no PHP version matches "+strconv.Quote(spec)+"; PHP 8.2 it is.")
		}
	}
	s.Version = or(s.want, basePHP)
	s.Packages = phpPackages(s.Version, s.exts)
	s.Name = label("PHP", s.Version, "composer")
	return s
}

func phpPackages(ver string, exts []string) []string {
	out := []string{"php" + ver + "-cli"}
	for _, e := range append([]string{"curl", "mbstring", "xml", "zip"}, exts...) {
		if p := "php" + ver + "-" + e; !slices.Contains(out, p) {
			out = append(out, p)
		}
	}
	slices.Sort(out)
	return out
}

func (d *detector) dotnet() *Stack {
	projects := d.findExt(".csproj", ".fsproj", ".vbproj", ".sln")
	extra := d.find("global.json", "Directory.Build.props")
	p := d.pins["dotnet"]
	if len(projects) == 0 && p.ver == "" {
		return nil
	}
	s := &Stack{Kind: "dotnet", Evidence: append(slices.Clone(projects), extra...)}
	if p.file != "" {
		s.Evidence = append(s.Evidence, p.file)
	}
	if d.has["global.json"] && p.ver == "" {
		var g struct {
			SDK struct {
				Version string `json:"version"`
			} `json:"sdk"`
		}
		_ = json.Unmarshal([]byte(d.f.Read("global.json")), &g)
		if v := cleanVer(g.SDK.Version); strings.Count(v, ".") == 2 {
			p = pin{v, "global.json"}
		}
	}
	channel := ""
	tfm := regexp.MustCompile(`<TargetFrameworks?>([^<]+)<`)
	for _, f := range s.Evidence {
		for _, m := range tfm.FindAllStringSubmatch(d.f.Read(f), -1) {
			for _, t := range strings.Split(m[1], ";") {
				if v, ok := strings.CutPrefix(strings.TrimSpace(t), "net"); ok {
					v = strings.TrimPrefix(v, "coreapp")
					if strings.Count(v, ".") == 1 && cleanVer(v) != "" && verNewer(v, channel) {
						channel = v
					}
				}
			}
		}
	}
	s.want = or(p.ver, channel)
	s.Version = or(s.want, "LTS")
	s.Name = label(".NET", s.Version)
	return s
}

// cLibs: Debian packages for libraries a CMake find_package or a Meson dependency names.
var cLibs = map[string][]string{"openssl": {"libssl-dev"}, "zlib": {"zlib1g-dev"}, "curl": {"libcurl4-openssl-dev"},
	"libcurl": {"libcurl4-openssl-dev"}, "boost": {"libboost-all-dev"}, "sqlite3": {"libsqlite3-dev"}, "gtest": {"libgtest-dev"},
	"googletest": {"libgtest-dev"}, "fmt": {"libfmt-dev"}, "spdlog": {"libspdlog-dev"}, "nlohmann_json": {"nlohmann-json3-dev"},
	"protobuf": {"libprotobuf-dev", "protobuf-compiler"}, "sdl2": {"libsdl2-dev"}, "glfw3": {"libglfw3-dev"}, "opengl": {"libgl-dev"},
	"gl": {"libgl-dev"}, "vulkan": {"libvulkan-dev"}, "pkgconfig": {"pkg-config"}, "eigen3": {"libeigen3-dev"},
	"opencv": {"libopencv-dev"}, "x11": {"libx11-dev"}, "gtk3": {"libgtk-3-dev"}, "gtk+-3.0": {"libgtk-3-dev"},
	"glib-2.0": {"libglib2.0-dev"}, "postgresql": {"libpq-dev"}, "libpq": {"libpq-dev"}}

const baseCMake = "3.25" // Debian 12's

func (d *detector) cpp() *Stack {
	cmake, meson, autoconf := d.find("CMakeLists.txt"), d.find("meson.build"), d.find("configure.ac")
	if len(cmake)+len(meson)+len(autoconf) == 0 {
		return nil
	}
	s := &Stack{Kind: "cpp", Evidence: slices.Concat(cmake, meson, autoconf)}
	pkgs := map[string]bool{"pkg-config": true}
	if len(cmake) > 0 {
		s.Tools = append(s.Tools, "cmake")
		pkgs["ninja-build"] = true
	}
	if len(meson) > 0 {
		s.Tools = append(s.Tools, "meson")
		pkgs["meson"], pkgs["ninja-build"] = true, true
	}
	if len(autoconf) > 0 {
		s.Tools = append(s.Tools, "autotools")
		pkgs["autoconf"], pkgs["automake"], pkgs["libtool"] = true, true, true
	}
	libRe := []*regexp.Regexp{
		regexp.MustCompile(`(?i)find_package\s*\(\s*([A-Za-z0-9_+.-]+)`),
		regexp.MustCompile(`dependency\s*\(\s*'([A-Za-z0-9_+.-]+)'`),
	}
	minRe := regexp.MustCompile(`(?i)cmake_minimum_required\s*\(\s*VERSION\s+([0-9.]+)`)
	for _, f := range s.Evidence {
		txt := d.f.Read(f)
		if m := minRe.FindStringSubmatch(txt); m != nil && verNewer(majorMinor(m[1]), s.cmakeMin) {
			s.cmakeMin = majorMinor(m[1])
		}
		for _, re := range libRe {
			for _, m := range re.FindAllStringSubmatch(txt, -1) {
				for _, p := range cLibs[strings.ToLower(m[1])] {
					pkgs[p] = true
				}
			}
		}
	}
	if len(cmake) > 0 {
		if verNewer(s.cmakeMin, baseCMake) {
			s.Notes = append(s.Notes, "CMake "+s.cmakeMin+" or newer comes from PyPI (Debian 12 has 3.25).")
		} else {
			pkgs["cmake"] = true
		}
	}
	s.Packages = sortedKeys(pkgs)
	s.Name = label("C/C++", "", s.Tools...)
	return s
}

// qtModules: Debian packages for Qt 6 modules (CMake component or qmake QT name, lowercased).
var qtModules = map[string][]string{
	"qml":            {"qt6-declarative-dev", "qml6-module-qtquick", "qml6-module-qtqml-workerscript"},
	"quick":          {"qt6-declarative-dev", "qml6-module-qtquick", "qml6-module-qtquick-window", "qml6-module-qtqml-workerscript"},
	"quickcontrols2": {"qt6-declarative-dev", "qml6-module-qtquick-controls", "qml6-module-qtquick-templates", "qml6-module-qtquick-layouts"},
	"quicklayouts":   {"qt6-declarative-dev", "qml6-module-qtquick-layouts"}, "quickwidgets": {"qt6-declarative-dev"},
	"quicktest": {"qt6-declarative-dev"}, "webenginequick": {"qt6-webengine-dev", "qml6-module-qtwebengine"},
	"webenginecore": {"qt6-webengine-dev"}, "webenginewidgets": {"qt6-webengine-dev"}, "webchannel": {"qt6-webchannel-dev"},
	"svg": {"qt6-svg-dev"}, "svgwidgets": {"qt6-svg-dev"}, "multimedia": {"qt6-multimedia-dev"},
	"multimediawidgets": {"qt6-multimedia-dev"}, "websockets": {"qt6-websockets-dev"},
	"linguisttools": {"qt6-l10n-tools", "qt6-tools-dev-tools"}, "tools": {"qt6-tools-dev"}, "uitools": {"qt6-tools-dev"},
	"designer": {"qt6-tools-dev"}, "help": {"qt6-tools-dev"}, "shadertools": {"qt6-shadertools-dev"},
	"core5compat": {"qt6-5compat-dev"}, "charts": {"qt6-charts-dev"}, "positioning": {"qt6-positioning-dev"},
	"serialport": {"qt6-serialport-dev"}, "waylandclient": {"qt6-wayland-dev"}, "waylandcompositor": {"qt6-wayland-dev"},
}

const baseQt = "6.4" // Debian 12's

func (d *detector) qt() *Stack {
	pros := d.findExt(".pro")
	modules := map[string]bool{}
	s := &Stack{Kind: "qt"}
	newer := false // than Debian's
	findQt := regexp.MustCompile(`(?is)find_package\s*\(\s*Qt6\b([^)]*)\)`)
	target := regexp.MustCompile(`\bQt6::([A-Za-z0-9]+)`)
	for _, f := range d.find("CMakeLists.txt") {
		txt := d.f.Read(f)
		found := false
		for _, m := range findQt.FindAllStringSubmatch(txt, -1) {
			found = true
			for _, w := range strings.Fields(m[1]) {
				if v := cleanVer(w); v != "" && verNewer(majorMinor(v), baseQt) && !newer {
					newer = true
					s.Notes = append(s.Notes, "The project asks for Qt "+v+"; Debian 12 has Qt 6.4.")
				} else if regexp.MustCompile(`^[A-Z][A-Za-z0-9]+$`).MatchString(w) && !slices.Contains([]string{"REQUIRED", "COMPONENTS", "OPTIONAL_COMPONENTS", "CONFIG", "QUIET"}, w) {
					modules[strings.ToLower(w)] = true
				}
			}
		}
		for _, m := range target.FindAllStringSubmatch(txt, -1) {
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
	qtLine := regexp.MustCompile(`(?m)^\s*QT\s*[+*]?=\s*((?:[^\n\\]*\\\n)*[^\n]*)`)
	for _, f := range pros {
		s.Evidence = append(s.Evidence, f)
		for _, m := range qtLine.FindAllStringSubmatch(d.f.Read(f), -1) {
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
	s.Version = "6.4"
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
// Specs are npm ranges ("^20 || >=22"), PEP 440 (">=3.10,<3.13"), Poetry ("^3.10"),
// Composer ("^8.1|^8.2") and RubyGems ("~> 3.2").
func satisfies(spec, have string) bool {
	h := parseVer(have)
	spec = strings.ReplaceAll(strings.ReplaceAll(spec, "||", "|"), "|", "||")
	for _, alt := range strings.Split(spec, "||") {
		if lo, hi, ok := strings.Cut(alt, " - "); ok {
			alt = ">=" + lo + " <=" + hi
		}
		all := true
		for _, m := range cmpRe.FindAllStringSubmatch(alt, -1) {
			if !matchVer(m[1], parseVer(m[2]), h) {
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
func pick(spec, base string, candidates []string) (string, bool) {
	if satisfies(spec, base) {
		return "", true
	}
	for _, c := range candidates {
		if satisfies(spec, c) {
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

var safeWordRe = regexp.MustCompile(`^[a-z0-9][a-z0-9._-]{0,40}$`)

func safeWord(s string) bool { return safeWordRe.MatchString(s) }

// tool: "pnpm@9.1.0", or "pnpm" when no version is asked for.
func tool(name, ver string) string {
	if ver == "" {
		return name
	}
	return name + "@" + ver
}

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

var toolNames = map[string]string{"cmake": "CMake", "meson": "Meson", "autotools": "Autotools", "maven": "Maven",
	"gradle": "Gradle", "composer": "Composer", "poetry": "Poetry", "pdm": "PDM", "pipenv": "Pipenv"}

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
	for _, m := range regexp.MustCompile(`"([^"]*)"|'([^']*)'`).FindAllStringSubmatch(v, -1) {
		out = append(out, m[1]+m[2])
	}
	return out
}
