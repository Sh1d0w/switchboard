package core

import (
	"encoding/json"
	"fmt"
	"path"
	"regexp"
	"strings"
	"sync"
	"unicode/utf8"

	"switchboard/internal/store"
)

// The run ledger: what a helper ran after it last changed a file, read from its tool calls
// since its task came. A report carries it to the parent as the run line, a field of the mail
// of Switchboard's own that the parent reads before the agent's frame (formatMail) and the
// apps show above the report; a report on changed files with nothing run since, or with a
// check failing last, is refused once per change (verifyGate). Small models say "verified" on
// a compile, or on nothing; the line says what was actually run.
//
// What changes a file: a tool call after which the work tree's fingerprint differs from the
// one before it (the runner sends it with the call: runner/tree.ts), unless the files that
// changed are only documentation or build output, or the command only ran a formatter. Files
// in /tmp, /work/.scratch or ignored by git aren't in the fingerprint; a commit doesn't change
// it. The call that changed it is the change, not a run, even when it ran tests after the edit
// on the same line. Without a fingerprint (an older runner, or a work tree too big to
// fingerprint in time) the change is guessed from the call: an edit tool, or a shell command
// that writes (classifyShell), as before. What runs: a shell command that changed nothing
// and isn't only reads (git, ls, cat, grep, find, sed -n…), housekeeping or formatters.
// The watchdog (progress.go) takes its "changed a file" from the same changeOf.

// toolStep is a finished tool call as the runner reports it (tool_call event).
type toolStep struct {
	Title, Kind, Status, Input, Output string
	Exit                               *int     `json:"exit"` // a shell command's (nil: not known, or it was stopped)
	TimedOut                           bool     `json:"timed_out"`
	Tree                               string   `json:"tree"`         // the work tree's fingerprint after it ("" none)
	TreeChanged                        []string `json:"tree_changed"` // the files that changed it ("repo/path"; capped)
	TreeMore                           int      `json:"tree_more"`    // ... and how many more (or it couldn't tell)
}

// noFiles: tool calls that change no file (OpenCode's kinds; Switchboard's own tools work on
// the server). The runner sends no fingerprint after them.
var noFiles = setOf("read", "search", "fetch", "think")

func changesNoFiles(s toolStep) bool {
	return noFiles[s.Kind] || strings.HasPrefix(s.Title, "switchboard_")
}

// nextTree is the work tree's known fingerprint after a call: its own; unknown after a call
// that may have changed files and came without one (tree_skipped), so the next fingerprint
// isn't compared with one from before it (which would blame the next call for its change).
func nextTree(known string, s toolStep) string {
	switch {
	case s.Tree != "":
		return s.Tree
	case changesNoFiles(s):
		return known
	}
	return ""
}

// workChange is whether a call changed the work: the one definition, for the ledger and the
// watchdog.
type workChange struct {
	changed  bool
	measured bool        // the fingerprint says so (else it was guessed from the call)
	sh       *shellClass // a shell command's reading
}

// changeOf: did this call change the work? known is the work tree's fingerprint before it
// ("" not known).
func changeOf(known string, s toolStep) workChange {
	var c workChange
	if s.Kind == "execute" {
		sh := classifyShell(s.Title, argOf(s.Input, "workdir", "cwd"))
		c.sh = &sh
	}
	switch {
	case s.Tree != "" && known != "":
		c.measured = true
		c.changed = s.Tree != known && codeChanged(s.TreeChanged, s.TreeMore) && (c.sh == nil || (!c.sh.formatOnly && !c.sh.movesOnly))
	case changesNoFiles(s):
		c.measured = s.Tree != ""
	case s.Status != "completed":
	case c.sh != nil:
		c.changed = c.sh.writes
	case parseInput(s.Input).isEdit(s.Kind):
		c.changed = changesCode(editPath(s.Title, s.Input))
	}
	return c
}

// codeChanged: the files that changed the fingerprint are more than documentation and build
// output (or the runner couldn't say which).
func codeChanged(paths []string, more int) bool {
	if more > 0 || len(paths) == 0 {
		return true
	}
	for _, p := range paths {
		if !docFile.MatchString(p) && !notCode.MatchString(p) {
			return true
		}
	}
	return false
}

type ledgerRun struct {
	Step     int
	Cmd      string
	Exit     *int // nil: not known (an older runner, or the command was stopped)
	TimedOut bool
	Failed   bool   // the tool call itself failed (stopped, refused): no verdict on the check
	Own      bool   // the exit is the check's own: nothing comes after it on the line
	AndAfter bool   // only "&& …" comes after it: an exit 0 is still the whole chain's success
	After    string // what comes right after it on the line: | || ; & && ("" nothing)
}

// verdict: "pass", "fail" or "" (can't tell: no exit, or a pipe or list after it).
func (r ledgerRun) verdict() string {
	switch {
	case r.TimedOut:
		return "fail"
	case r.Failed || r.Exit == nil:
		return ""
	case *r.Exit == 0 && (r.Own || r.AndAfter):
		return "pass"
	case *r.Exit != 0 && r.Own:
		return "fail"
	}
	return ""
}

type runLedger struct {
	Since      int64  // the task's arrival (event id)
	Steps      int    // tool calls since
	ChangeStep int    // the last file change (0: none in this task)
	ChangeID   int64  // its event id
	ChangeCmd  string // the shell command that made it ("" an edit tool)
	Runs       []ledgerRun
	tree       string // the work tree's latest fingerprint
}

// taskStart is the event id of the helper's current task's arrival (0: none seen).
func (e *Engine) taskStart(t *store.Thread) int64 {
	var since int64
	if evs, err := e.st.RecentEvents(t.ID, []string{"agent_message"}, 200); err == nil {
		for _, ev := range evs {
			var p struct{ Kind, To string }
			if json.Unmarshal(ev.Payload, &p) == nil && p.Kind == "task" && p.To == t.ID {
				since = ev.ID
			}
		}
	}
	return since
}

// ledgerOf reads a helper's tool calls since its task came (and the work tree's fingerprint
// before: the turns' starts carry it too).
func (e *Engine) ledgerOf(t *store.Thread) runLedger {
	led := runLedger{Since: e.taskStart(t)}
	evs, err := e.st.RecentEvents(t.ID, []string{"tool_call", "run_started"}, 2000)
	if err != nil {
		return led
	}
	for _, ev := range evs {
		var s toolStep
		if json.Unmarshal(ev.Payload, &s) != nil {
			continue
		}
		if ev.Type == "run_started" || ev.ID <= led.Since {
			if s.Tree != "" {
				led.tree = s.Tree
			}
			continue
		}
		led.Steps++
		led.add(s, ev.ID)
	}
	return led
}

// add takes one tool call (event id) into the ledger (step led.Steps).
func (led *runLedger) add(s toolStep, id int64) {
	c := changeOf(led.tree, s)
	led.tree = nextTree(led.tree, s)
	if c.changed {
		led.ChangeStep, led.ChangeID, led.Runs, led.ChangeCmd = led.Steps, id, nil, ""
		if c.sh != nil {
			led.ChangeCmd = s.Title
		}
		// (measured: the call that changed the files is the change. Guessed: a run after the
		// write on the same line checks it; one before it checks nothing of it)
		if c.measured || c.sh == nil || !c.sh.runAfterWrite {
			return
		}
	}
	if c.sh != nil && c.sh.runs {
		led.Runs = append(led.Runs, ledgerRun{Step: led.Steps, Cmd: s.Title, Exit: s.Exit, TimedOut: s.TimedOut,
			Failed: s.Status == "failed", Own: c.sh.own, AndAfter: c.sh.andAfter, After: c.sh.after})
	}
}

// editPath is the file an edit tool changed: its filePath, else its title (OpenCode titles an
// edit with the file's path).
func editPath(title, input string) string {
	if p := argOf(input, "filePath", "file_path", "path"); p != "" {
		return p
	}
	return title
}

var argPatterns sync.Map // name → its pattern (argOf)

// argOf is the first of these string arguments in a tool call's input, found by a pattern:
// the runner cuts a long input short, past where JSON could parse it.
func argOf(input string, names ...string) string {
	for _, n := range names {
		re, ok := argPatterns.Load(n)
		if !ok {
			re, _ = argPatterns.LoadOrStore(n, regexp.MustCompile(`"`+regexp.QuoteMeta(n)+`"\s*:\s*"((?:[^"\\]|\\.)*)"`))
		}
		if m := re.(*regexp.Regexp).FindStringSubmatch(input); m != nil {
			var s string
			if json.Unmarshal([]byte(`"`+m[1]+`"`), &s) == nil && s != "" {
				return s
			}
		}
	}
	return ""
}

// docFile: documentation (and pictures), whose change needs no run: by its extension wherever
// it is, or a project's notice files. Not build or dependency files (CMakeLists.txt,
// requirements.txt), nor code in a docs folder.
var docFile = regexp.MustCompile(`(?i)\.(md|mdx|markdown|rst|adoc|asciidoc|png|jpe?g|gif|webp)$|(^|/)(CHANGELOG|LICENSE|LICENCE|NOTICE|AUTHORS|CONTRIBUTORS)(\.(md|txt|rst))?$`)

// changesCode: a change to this file counts (not documentation, not a scratch file outside
// the repositories; an unknown path counts).
func changesCode(p string) bool {
	p = strings.TrimSpace(p)
	if p == "" {
		return true
	}
	return !scratchFile(p) && !docFile.MatchString(p)
}

// ---- shell commands ----

type shellClass struct {
	writes, runs  bool
	runAfterWrite bool   // the last run comes after the last write on the line
	own, andAfter bool   // of the last run: nothing after it; only && after it
	after         string // of the last run: the operator right after it
	formatOnly    bool   // it runs formatters and nothing else that writes or runs
	movesOnly     bool   // it only moves the checkout to other commits (git checkout <ref>, switch, pull)
}

type shellSeg struct {
	text, body string // body: a heredoc's lines
	op         string // what follows it: && || | ; & or "" (end)
}

// splitShell cuts a command line into simple commands at && || | ; & and newlines (outside
// quotes), with each one's heredoc body. Rough, as it only has to tell runs from reads.
func splitShell(cmd string) []shellSeg {
	var segs []shellSeg
	var cur strings.Builder
	var heredocs []string // delimiters waiting for the line's end
	var body strings.Builder
	push := func(op string) {
		if s := strings.TrimSpace(cur.String()); s != "" || body.Len() > 0 {
			segs = append(segs, shellSeg{text: s, body: body.String(), op: op})
		} else if op != "" && len(segs) > 0 && segs[len(segs)-1].op == "" {
			segs[len(segs)-1].op = op
		}
		cur.Reset()
		body.Reset()
	}
	var quote byte
	for i := 0; i < len(cmd); i++ {
		c := cmd[i]
		if quote != 0 {
			cur.WriteByte(c)
			if c == '\\' && quote == '"' && i+1 < len(cmd) {
				i++
				cur.WriteByte(cmd[i])
			} else if c == quote {
				quote = 0
			}
			continue
		}
		switch {
		case c == '\'' || c == '"':
			quote = c
			cur.WriteByte(c)
		case c == '\\' && i+1 < len(cmd):
			if cmd[i+1] != '\n' {
				cur.WriteByte(c)
				cur.WriteByte(cmd[i+1])
			}
			i++
		case c == '<' && strings.HasPrefix(cmd[i:], "<<") && !strings.HasPrefix(cmd[i:], "<<<"):
			j := i + 2
			if j < len(cmd) && cmd[j] == '-' {
				j++
			}
			for j < len(cmd) && (cmd[j] == ' ' || cmd[j] == '\t') {
				j++
			}
			k := j
			for k < len(cmd) && !strings.ContainsRune(" \t\n;&|<>()", rune(cmd[k])) {
				k++
			}
			if d := strings.Trim(cmd[j:k], `'"`); d != "" {
				heredocs = append(heredocs, d)
			}
			cur.WriteString(cmd[i:k])
			i = k - 1
		case c == '\n':
			// heredoc bodies follow the line they were opened on
			for _, d := range heredocs {
				for i+1 < len(cmd) {
					end := strings.IndexByte(cmd[i+1:], '\n')
					line := cmd[i+1:]
					if end >= 0 {
						line = cmd[i+1 : i+1+end]
					}
					if end < 0 {
						i = len(cmd) - 1
					} else {
						i += end + 1
					}
					if strings.TrimSpace(line) == d {
						break
					}
					body.WriteString(line)
					body.WriteByte('\n')
				}
			}
			heredocs = nil
			push(";")
		case c == '&' && strings.HasPrefix(cmd[i:], "&&"):
			push("&&")
			i++
		case c == '|' && strings.HasPrefix(cmd[i:], "||"):
			push("||")
			i++
		case c == '|':
			push("|")
		case c == ';':
			push(";")
		case c == '&' && (i+1 >= len(cmd) || cmd[i+1] != '>') && (i == 0 || cmd[i-1] != '>'):
			push("&")
		default:
			cur.WriteByte(c)
		}
	}
	push("")
	if len(segs) > 0 { // (a trailing newline or ; is no list)
		segs[len(segs)-1].op = ""
	}
	return segs
}

// shellFields splits a simple command into words (quotes removed).
func shellFields(s string) []string {
	var out []string
	var cur strings.Builder
	in := false
	var quote byte
	for i := 0; i < len(s); i++ {
		c := s[i]
		switch {
		case quote != 0:
			if c == quote {
				quote = 0
			} else {
				cur.WriteByte(c)
			}
		case c == '\'' || c == '"':
			quote, in = c, true
		case c == ' ' || c == '\t' || c == '\n':
			if in {
				out = append(out, cur.String())
				cur.Reset()
				in = false
			}
		default:
			cur.WriteByte(c)
			in = true
		}
	}
	if in {
		out = append(out, cur.String())
	}
	return out
}

// redirects are a simple command's output redirection targets ("> f", ">> f", "2> f", "&> f";
// not 2>&1), read outside quotes: `echo ">>> done"` and `grep ">= 3" x.go` redirect nothing.
func redirects(s string) []string {
	var out []string
	var quote byte
	for i := 0; i < len(s); i++ {
		c := s[i]
		switch {
		case quote != 0:
			if c == '\\' && quote == '"' {
				i++
			} else if c == quote {
				quote = 0
			}
			continue
		case c == '\\':
			i++
			continue
		case c == '\'' || c == '"':
			quote = c
			continue
		case c != '>' || (i > 0 && (s[i-1] == '-' || s[i-1] == '=')):
			continue
		}
		j := i + 1
		if j < len(s) && (s[j] == '>' || s[j] == '|') {
			j++
		}
		for j < len(s) && (s[j] == ' ' || s[j] == '\t') {
			j++
		}
		w := shellFields(wordAt(s[j:]))
		i = j - 1
		if len(w) == 1 && !strings.HasPrefix(w[0], "&") {
			out = append(out, w[0])
		}
	}
	return out
}

// wordAt is the shell word at the start of s (quotes kept).
func wordAt(s string) string {
	var quote byte
	for i := 0; i < len(s); i++ {
		c := s[i]
		switch {
		case quote != 0:
			if c == quote {
				quote = 0
			}
		case c == '\'' || c == '"':
			quote = c
		case strings.IndexByte(" \t\n;&|<>()", c) >= 0:
			return s[:i]
		}
	}
	return s
}

var (
	// reads: commands that look at things (not a check, not a change); also housekeeping
	readCmds = setOf("git", "ls", "cat", "grep", "egrep", "fgrep", "rg", "ag", "ack", "find", "fd", "head", "tail", "sed", "awk", "wc",
		"echo", "printf", "pwd", "which", "type", "file", "stat", "tree", "less", "more", "true", "false", ":", "sort", "uniq",
		"cut", "tr", "jq", "yq", "diff", "cmp", "du", "df", "date", "sleep", "nl", "basename", "dirname", "realpath", "readlink",
		"test", "[", "[[", "xxd", "od", "hexdump", "column", "whoami", "id", "uname", "hostname", "ps", "pgrep", "history", "man", "env",
		"mkdir", "touch", "chmod", "ln", "rmdir", "mktemp", "rm", "cd", "pushd", "popd", "export", "source", ".", "set", "unset", "alias",
		"clear", "exit", "return", "wait", "kill", "pkill", "killall", "ss", "netstat", "lsof", "free", "nproc", "top", "strings", "base64",
		"sha256sum", "md5sum", "tac", "rev", "fold", "fmt", "paste", "join", "comm", "expand", "seq", "yes", "tput", "locale",
		"for", "done", "fi", "case", "esac", "function", "gh")
	// formatters: they change files, never behaviour (no run, and a change they make doesn't count)
	formatCmds = setOf("gofmt", "goimports", "prettier", "black", "isort", "rustfmt", "clang-format", "ktlint", "shfmt", "qmlformat")
	// keywords before a command, which is what counts (for's own words are reads)
	shellKeywords = setOf("do", "then", "else", "elif", "if", "while", "until", "!")
	// wrappers: the command they run is what counts (command -v is a read: see classifySeg)
	wrapperCmds = setOf("sudo", "time", "nice", "nohup", "timeout", "env", "xvfb-run", "exec", "stdbuf", "unbuffer", "command")
	// interpreters whose inline script may write files
	scriptCmds = setOf("python", "python3", "node", "perl", "ruby", "bun", "deno")
	// git subcommands that change the work tree's files (a fast-forward too: the work changes)
	gitWrites = setOf("apply", "am", "merge", "cherry-pick", "rebase", "pull", "revert", "mv", "rm", "checkout", "restore", "switch", "reset")
	// git's options that take a value before the subcommand
	gitValueOpts = setOf("-C", "-c", "--git-dir", "--work-tree", "--namespace", "--exec-path")
	scriptWrite  = regexp.MustCompile(`\.write\(|write_text\(|write_bytes\(|writeFileSync|writeFile\(|appendFileSync|open\([^)]*["'][wax]b?\+?["']|os\.replace|os\.rename|shutil\.(copy|move)|renameSync`)
	// writes to the terminal, which aren't files
	stdWrite    = regexp.MustCompile(`\b(sys\.|process\.)?std(out|err)\.write\(`)
	inlineFlag  = regexp.MustCompile(`^-[a-zA-Z]*[ceE]$`)
	perlInPlace = regexp.MustCompile(`^-[a-zA-Z]*i`)
	// not code: build output, logs, archives (pictures are docFile)
	notCode = regexp.MustCompile(`(?i)\.(ico|bmp|mp4|webm|log|out|o|a|so|class|jar|apk|aab|zip|tar|gz|tgz|pyc|prof|cov|lcov)$`)
)

func setOf(xs ...string) map[string]bool {
	m := make(map[string]bool, len(xs))
	for _, x := range xs {
		m[x] = true
	}
	return m
}

// scratchDir: a directory outside the repositories, whose files are no part of the work:
// /tmp, a home, a hidden directory under /work (.scratch), anything else outside /work.
func scratchDir(d string) bool {
	d = strings.Trim(d, `'"`)
	if strings.HasPrefix(d, "$TMPDIR") || strings.HasPrefix(d, "${TMPDIR") || strings.HasPrefix(d, "~") || strings.HasPrefix(d, "$HOME") {
		return true
	}
	if !strings.HasPrefix(d, "/") {
		return false
	}
	d = path.Clean(d)
	return !(d == "/work" || strings.HasPrefix(d, "/work/")) || strings.HasPrefix(d, "/work/.")
}

// scratchFile: a file in a scratch directory, or right in /work (the repositories are its
// directories).
func scratchFile(p string) bool {
	if !strings.HasPrefix(p, "/") {
		return scratchDir(p)
	}
	d := path.Dir(path.Clean(p))
	return d == "/work" || scratchDir(d)
}

// writesTo: a write to path p (from directory cwd, "" when not known) changes the work.
func writesTo(cwd, p string) bool {
	p = strings.Trim(p, `'"`)
	if p == "" || strings.HasPrefix(p, "&") || strings.HasPrefix(p, "/dev/") {
		return false
	}
	if !strings.HasPrefix(p, "/") && !strings.HasPrefix(p, "$") && !strings.HasPrefix(p, "~") && cwd != "" {
		p = path.Join(cwd, p)
	}
	return changesCode(p) && !notCode.MatchString(p)
}

type segClass struct{ writes, runs, format, moves bool }

// classifySeg says whether one simple command writes files, runs something or formats; cwd
// follows its cd.
func classifySeg(seg shellSeg, cwd *string) segClass {
	f := shellFields(seg.text)
	for len(f) > 0 && (shellKeywords[f[0]] || strings.Trim(f[0], "({") == "") { // "do go test", "if ! make"
		f = f[1:]
	}
	for len(f) > 0 && strings.Contains(f[0], "=") && !strings.HasPrefix(f[0], "=") { // FOO=bar cmd
		f = f[1:]
	}
	for len(f) > 0 && wrapperCmds[path.Base(f[0])] {
		w := path.Base(f[0])
		if w == "command" && len(f) > 1 && (f[1] == "-v" || f[1] == "-V") { // (command -v go: where it is)
			return segClass{}
		}
		f = f[1:]
		for len(f) > 0 && (strings.HasPrefix(f[0], "-") || (w == "timeout" && f[0] != "" && f[0][0] >= '0' && f[0][0] <= '9') ||
			(w == "env" && strings.Contains(f[0], "="))) {
			f = f[1:]
		}
	}
	for len(f) > 0 && strings.Trim(f[0], "({") == "" { // a group's ( or {
		f = f[1:]
	}
	if len(f) == 0 {
		return segClass{}
	}
	prog := strings.TrimLeft(f[0], "({")
	head := path.Base(prog)
	args := f[1:]
	if strings.Contains(prog, "/") && !strings.HasPrefix(prog, "/usr/") && !strings.HasPrefix(prog, "/bin/") {
		return segClass{runs: true} // a program of the project's (./test, bin/check): a run
	}
	if head == "cd" || head == "pushd" {
		switch {
		case len(args) == 0 || strings.HasPrefix(args[0], "~"):
			*cwd = "/home"
		case strings.HasPrefix(args[0], "/") || strings.HasPrefix(args[0], "$"):
			*cwd = args[0]
		case *cwd != "":
			*cwd = path.Join(*cwd, args[0])
		}
		return segClass{}
	}
	at := func(p string) bool { return writesTo(*cwd, p) }
	inScratch := *cwd != "" && scratchDir(*cwd) // (git and scripts there touch no repository of the chat's)
	redirect := false
	for _, t := range redirects(seg.text) {
		redirect = redirect || at(t)
	}
	paths := func() []string { // the arguments that aren't flags or redirects
		var ps []string
		for i := 0; i < len(args); i++ {
			a := args[i]
			if strings.HasPrefix(a, "-") || strings.ContainsAny(a, "<>") {
				if a == ">" || a == ">>" || a == "2>" {
					i++
				}
				continue
			}
			ps = append(ps, a)
		}
		return ps
	}
	anyWrite := func(ps []string) bool {
		for _, p := range ps {
			if at(p) {
				return true
			}
		}
		return false
	}
	script := seg.text + "\n" + seg.body
	switch {
	case head == "git":
		sub, i := "", 0
		for ; i < len(args); i++ {
			a := args[i]
			if gitValueOpts[a] && i+1 < len(args) {
				if a == "-C" {
					inScratch = scratchDir(args[i+1]) || (!strings.HasPrefix(args[i+1], "/") && inScratch)
				}
				i++
				continue
			}
			if !strings.HasPrefix(a, "-") {
				sub = a
				break
			}
		}
		rest := args[min(i+1, len(args)):]
		w := gitWrites[sub] || (sub == "stash" && len(rest) > 0 && (rest[0] == "pop" || rest[0] == "apply"))
		switch {
		case sub == "reset" && !containsString(rest, "--hard") && !containsString(rest, "--merge") && !containsString(rest, "--keep"):
			w = false // (only the index moves)
		case (sub == "checkout" || sub == "switch") && (containsString(rest, "-b") || containsString(rest, "-c")):
			w = false // (a new branch where it stands: the same files)
		case sub == "pull" || ((sub == "checkout" || sub == "switch") && !containsString(rest, "--") && len(nonFlags(rest)) == 1):
			// to someone else's commits (a reviewer checking out the branch it reviews): the
			// files change, but not by the agent's own hand. (checkout -- <file> and a merge do count.)
			return segClass{moves: !inScratch}
		}
		return segClass{writes: w && !inScratch}
	case head == "sed" || head == "perl":
		for _, a := range args {
			if (head == "sed" && strings.HasPrefix(a, "-i")) || (head == "perl" && perlInPlace.MatchString(a)) || a == "--in-place" {
				ps := paths()
				if len(ps) < 2 {
					return segClass{writes: !inScratch}
				}
				return segClass{writes: anyWrite(ps[1:])} // (the first is the expression)
			}
		}
		if head == "sed" {
			return segClass{writes: redirect}
		}
		if hasInline(args) || seg.body != "" {
			return segClass{writes: scriptEdits(script, *cwd), runs: !scriptWrites(script)}
		}
		return segClass{runs: true}
	case head == "awk" || head == "gawk":
		return segClass{writes: redirect || (containsString(args, "-i") && containsString(args, "inplace") && !inScratch)}
	case head == "tee":
		return segClass{writes: anyWrite(paths())}
	case head == "cp" || head == "mv" || head == "install" || head == "rsync":
		ps := paths()
		return segClass{writes: len(ps) > 0 && at(ps[len(ps)-1])}
	case head == "patch":
		return segClass{writes: !inScratch}
	case formatCmds[head], head == "go" && len(args) > 0 && args[0] == "fmt", head == "cargo" && len(args) > 0 && args[0] == "fmt",
		head == "ruff" && len(args) > 0 && args[0] == "format", head == "dart" && len(args) > 0 && args[0] == "format",
		(head == "npx" || head == "bunx") && len(args) > 0 && args[0] == "prettier":
		return segClass{format: true}
	case head == "go" && len(args) > 0 && setOf("doc", "env", "list", "version", "mod", "help", "get", "clean")[args[0]]:
		return segClass{}
	case (head == "npx" || head == "bunx") && len(args) > 0 && args[0] == "eslint" && containsString(args, "--fix"):
		return segClass{format: true}
	case scriptCmds[head] && (hasInline(args) || seg.body != "" || containsString(args, "-")):
		if scriptWrites(script) {
			return segClass{writes: scriptEdits(script, *cwd)} // a script that edits files (small models edit this way)
		}
		return segClass{runs: true}
	case readCmds[head]:
		return segClass{writes: redirect}
	}
	return segClass{runs: true, writes: redirect}
}

// scriptWrites: an inline script writes files (not to the terminal: sys.stdout.write).
func scriptWrites(script string) bool {
	return scriptWrite.MatchString(stdWrite.ReplaceAllString(script, ""))
}

// scriptEdits: an inline script that writes files changes the work, unless the files it names
// are all documentation or scratch (or it runs in a scratch directory).
var quotedPath = regexp.MustCompile(`["']([^"'\s{}()<>|;]+\.[A-Za-z][A-Za-z0-9]{0,9})["']`)

func scriptEdits(script, cwd string) bool {
	if !scriptWrites(script) || (cwd != "" && scratchDir(cwd)) {
		return false
	}
	named := quotedPath.FindAllStringSubmatch(script, -1)
	for _, m := range named {
		if writesTo(cwd, m[1]) {
			return true
		}
	}
	return len(named) == 0
}

func hasInline(args []string) bool {
	for _, a := range args {
		if inlineFlag.MatchString(a) {
			return true
		}
	}
	return false
}

// classifyShell: what a command line does, in order (a write then a run: the run checks it);
// cwd is where it starts ("" when not known).
func classifyShell(cmd, cwd string) shellClass {
	var c shellClass
	segs := splitShell(cmd)
	lastWrite, lastRun, formats, moves := -1, -1, false, false
	for i, s := range segs {
		sc := classifySeg(s, &cwd)
		moves = moves || sc.moves
		if sc.writes {
			c.writes, lastWrite = true, i
		}
		if sc.runs {
			c.runs, lastRun = true, i
		}
		formats = formats || sc.format
	}
	c.formatOnly = formats && !c.writes && !c.runs
	c.movesOnly = moves && !c.writes && !c.runs
	if lastRun >= 0 {
		c.runAfterWrite = lastRun > lastWrite
		c.own = lastRun == len(segs)-1 || pipefailTail(segs, lastRun)
		c.after = segs[lastRun].op
		c.andAfter = !c.own
		for _, s := range segs[lastRun : len(segs)-1] {
			if s.op != "&&" {
				c.andAfter = false
			}
		}
	}
	return c
}

// ---- what the parent reads ----

// shortCmd is a command as the run line quotes it: one line (a script's first), without a
// leading cd, no backticks, clipped.
var leadingCd = regexp.MustCompile(`^(cd\s+\S+\s*(&&|;)\s*)+`)

func shortCmd(c string) string {
	c = strings.TrimSpace(c)
	more := false
	if i := strings.IndexByte(c, '\n'); i >= 0 {
		c, more = strings.TrimSpace(c[:i]), true
	}
	c = leadingCd.ReplaceAllString(c, "")
	c = strings.ReplaceAll(strings.Join(strings.Fields(c), " "), "`", "'")
	if utf8.RuneCountInString(c) > 80 {
		c, more = string([]rune(c)[:79]), true
	}
	if more {
		c += " …"
	}
	return c
}

func (r ledgerRun) result() string {
	switch {
	case r.TimedOut:
		return "timed out"
	case r.Failed && r.Exit == nil:
		return "didn't finish"
	case r.Exit == nil:
		return "exit unknown"
	case r.Own:
		return fmt.Sprintf("exit %d", *r.Exit)
	case r.AndAfter && *r.Exit == 0: // (a && chain that succeeded: every part did)
		return "exit 0"
	case r.After == "|":
		return "piped: its own result unknown"
	case r.AndAfter:
		return fmt.Sprintf("exit %d of the whole line", *r.Exit)
	}
	return "its own result unknown: more follows it on the line"
}

// latestByCmd: each command's latest run, in the order of those runs.
func latestByCmd(runs []ledgerRun) []ledgerRun {
	last := map[string]int{}
	for i, r := range runs {
		last[strings.TrimSpace(r.Cmd)] = i
	}
	var out []ledgerRun
	for i, r := range runs {
		if last[strings.TrimSpace(r.Cmd)] == i {
			out = append(out, r)
		}
	}
	return out
}

// quoted is an agent's command as Switchboard's own line quotes it: masked, one line, and
// unable to close a frame or pass for a line of Switchboard's.
func quoted(c string, mask func(string) string) string {
	return "`" + unframed(agentFrames.Replace(shortCmd(mask(c)))) + "`"
}

// runLine is the line Switchboard writes about a report on files changed ("" when this task
// changed none), without its "[Switchboard]" (the mail and the event carry it as their own
// field); mask hides the project's secrets in the commands it quotes.
func (led runLedger) runLine(mask func(string) string) string {
	if led.ChangeStep == 0 {
		return ""
	}
	if len(led.Runs) == 0 {
		by := ""
		if led.ChangeCmd != "" {
			by = ", by " + quoted(led.ChangeCmd, mask)
		}
		return fmt.Sprintf("Nothing was run after the last file change (step %d of %d%s).", led.ChangeStep, led.Steps, by)
	}
	runs := latestByCmd(led.Runs)
	earlier := ""
	if len(runs) > 4 {
		earlier = fmt.Sprintf(" (and %d more before them)", len(runs)-4)
		runs = runs[len(runs)-4:]
	}
	var parts []string
	for _, r := range runs {
		parts = append(parts, fmt.Sprintf("%s (%s)", quoted(r.Cmd, mask), r.result()))
	}
	return fmt.Sprintf("After the last file change (step %d of %d): ran %s%s.", led.ChangeStep, led.Steps, strings.Join(parts, ", "), earlier)
}

// unverified is why the ledger doesn't show the change checked: nothing run since, or a
// check whose latest run failed ("" when it's fine, or no file changed).
func (led runLedger) unverified() string {
	if led.ChangeStep == 0 {
		return ""
	}
	if len(led.Runs) == 0 {
		return "nothing"
	}
	for _, r := range latestByCmd(led.Runs) {
		if r.verdict() == "fail" {
			return fmt.Sprintf("`%s` (%s)", shortCmd(r.Cmd), r.result())
		}
	}
	return ""
}

// verifyGate refuses the report of a helper whose branch has changes (the runner lists them)
// when it ran nothing after its last file change, or a check failed last: once per change (a
// report refused, then one after a new change, is refused again; follow-up work in the same
// helper counts as much as its first task). A reason in not_verified goes to the parent with
// the report instead (verifyNote). A helper that changed no file in this task isn't asked.
func (e *Engine) verifyGate(t *store.Thread, led runLedger, a map[string]any) error {
	files, _ := a["changed_files"].([]any)
	code := false
	for _, f := range files {
		if s, ok := f.(string); ok && changesCode(s) {
			code = true
		}
	}
	why := led.unverified()
	if !code || why == "" || verifyNote(a) != "" {
		return nil
	}
	if asked, ok := e.verifyAsked.Load(t.ID); ok && asked.(int64) == led.ChangeID {
		return nil // asked once about this change: its report goes, the run line says what was run
	}
	e.verifyAsked.Store(t.ID, led.ChangeID)
	tail := " Run your checks again now (the build, the tests, the app: what shows this change works), look at the result, then report. " +
		"If you really can't run them here, call report again with not_verified saying exactly why (the error output, the missing tool): " +
		"your coordinator gets that with your report"
	if why == "nothing" {
		by := ""
		if led.ChangeCmd != "" {
			by = ", `" + shortCmd(led.ChangeCmd) + "`"
		}
		return fmt.Errorf("You changed files (step %d%s) after your last run of anything: nothing you ran since checks this change. "+
			"(The call that changes files is the change, even when it runs tests too: run them again on their own.)%s", led.ChangeStep, by, tail)
	}
	if strings.HasSuffix(why, "(timed out)") { // (stopped by the shell tool's timeout: it says nothing about the change)
		return fmt.Errorf("Your last run of %s after your last file change: the shell tool stopped it before it finished, so it "+
			"shows neither a pass nor a failure. Run a narrower check (one package, one test: `go test -run Name ./pkg`, "+
			"`pytest path::test`) or give the shell tool a longer timeout.%s", why, tail)
	}
	return fmt.Errorf("Your last run of %s failed after your last file change, and it hasn't passed since. Fix it if it's yours.%s", why, tail)
}

// verifyNote is what the parent reads with a report whose agent says it couldn't verify it.
func verifyNote(a map[string]any) string {
	why, _ := a["not_verified"].(string)
	if why = strings.TrimSpace(why); why == "" {
		return ""
	}
	return "\n\nNot verified (the agent's reason): " + clip(why, 1500)
}

// unframed: an agent's text can't pass for Switchboard's own line: "[Switchboard" in any case
// and spacing ("[switchboard]", "[ Switchboard context refresh]") reads "(Switchboard".
var switchboardTag = regexp.MustCompile(`(?i)\[\s*switchboard`)

func unframed(s string) string { return switchboardTag.ReplaceAllString(s, "(Switchboard") }

// nonFlags: the arguments that aren't options.
func nonFlags(args []string) []string {
	var out []string
	for _, a := range args {
		if !strings.HasPrefix(a, "-") {
			out = append(out, a)
		}
	}
	return out
}

// pipefailSet: a "set -o pipefail" (or "set -euo pipefail", "set -o errexit -o pipefail").
var pipefailSet = regexp.MustCompile(`^\s*set\s+(?:-[A-Za-z]+\s+|[A-Za-z]+\s+)*-[A-Za-z]*o\s+pipefail\b`)

// pipefailTail: the run at i is piped to the end of the line, after a "set -o pipefail" earlier
// on it: the line's exit is then the check's own unless what it's piped to fails (tail, grep…).
// The prompts ask for it, so a piped check still says how it went.
func pipefailTail(segs []shellSeg, i int) bool {
	set := false
	for _, s := range segs[:i] {
		set = set || pipefailSet.MatchString(s.text)
	}
	if !set {
		return false
	}
	for _, s := range segs[i : len(segs)-1] {
		if s.op != "|" {
			return false
		}
	}
	// what it's piped to must pass whatever the check printed: tail, tee or cat (a grep that
	// finds nothing exits 1 on a passing check; head can cut the check off with SIGPIPE)
	for _, s := range segs[i+1:] {
		if f := strings.Fields(s.text); len(f) == 0 || (f[0] != "tail" && f[0] != "tee" && f[0] != "cat") {
			return false
		}
	}
	return true
}
