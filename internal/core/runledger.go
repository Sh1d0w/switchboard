package core

import (
	"encoding/json"
	"fmt"
	"path"
	"regexp"
	"strings"
	"unicode/utf8"

	"switchboard/internal/store"
)

// The run ledger: what a helper ran after it last changed a file, read from its tool calls
// since its task came. The runner adds a shell command's exit code to its tool call
// (runner/toolcall.ts). A report carries the ledger to the parent as a line Switchboard
// writes ([Switchboard] …, which the agent's own text can't pass for), and a report on
// changed files with nothing run since, or with a check failing last, is refused once
// (verifyGate). Small models say "verified" on a compile, or on nothing; the line says what
// was actually run.
//
// What changes a file: an edit tool (kind edit), or a shell command that writes (a redirect
// from cat/echo, sed -i, tee, cp/mv/rm, git apply/checkout --/merge…, a python/node script
// that writes files). What runs: any other shell command but reads (git, ls, cat, grep, find,
// sed -n…) and formatters. Changes to documentation (and to scratch files outside /work)
// don't count: a helper that updates the docs after its tests needn't run them again.

type ledgerRun struct {
	Step     int
	Cmd      string
	Exit     *int // nil: not known (an older runner, or the command was stopped)
	TimedOut bool
	Failed   bool // the tool call itself failed (stopped, refused): no verdict on the check
	Own      bool // the exit is the check's own: nothing comes after it on the line
	AndAfter bool // only "&& …" comes after it: an exit 0 is still the whole chain's success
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
	Since      int64 // the task's arrival (event id)
	Steps      int   // tool calls since
	ChangeStep int   // the last file change (0: none in this task)
	Runs       []ledgerRun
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

// ledgerOf reads a helper's tool calls since its task came.
func (e *Engine) ledgerOf(t *store.Thread) runLedger {
	led := runLedger{Since: e.taskStart(t)}
	evs, err := e.st.RecentEvents(t.ID, []string{"tool_call"}, 2000)
	if err != nil {
		return led
	}
	for _, ev := range evs {
		if ev.ID <= led.Since {
			continue
		}
		var p struct {
			Title, Kind, Status, Input string
			Exit                       *int `json:"exit"`
			TimedOut                   bool `json:"timed_out"`
		}
		if json.Unmarshal(ev.Payload, &p) != nil {
			continue
		}
		led.Steps++
		led.add(p.Kind, p.Status, p.Title, p.Input, p.Exit, p.TimedOut)
	}
	return led
}

// add takes one tool call into the ledger (step led.Steps).
func (led *runLedger) add(kind, status, title, input string, exit *int, timedOut bool) {
	switch kind {
	case "edit":
		if status == "completed" && changesCode(editPath(title, input)) {
			led.ChangeStep, led.Runs = led.Steps, nil
		}
	case "execute":
		sh := classifyShell(title, argOf(input, "workdir", "cwd"))
		if sh.writes {
			led.ChangeStep, led.Runs = led.Steps, nil
			if !sh.runAfterWrite { // (a run before the write on the same line checks nothing of it)
				return
			}
		}
		if sh.runs {
			led.Runs = append(led.Runs, ledgerRun{Step: led.Steps, Cmd: title, Exit: exit, TimedOut: timedOut,
				Failed: status == "failed", Own: sh.own, AndAfter: sh.andAfter})
		}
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

// argOf is the first of these string arguments in a tool call's input, found by a pattern:
// the runner cuts a long input short, past where JSON could parse it.
func argOf(input string, names ...string) string {
	for _, n := range names {
		re := regexp.MustCompile(`"` + n + `"\s*:\s*"((?:[^"\\]|\\.)*)"`)
		if m := re.FindStringSubmatch(input); m != nil {
			var s string
			if json.Unmarshal([]byte(`"`+m[1]+`"`), &s) == nil && s != "" {
				return s
			}
		}
	}
	return ""
}

// docFile: documentation, whose change needs no run.
var docFile = regexp.MustCompile(`(?i)\.(md|mdx|markdown|txt|rst|adoc)$|(^|/)docs?/|(^|/)(CHANGELOG|LICENSE|NOTICE|AUTHORS)[^/]*$`)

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
	runAfterWrite bool // the last run comes after the last write on the line
	own, andAfter bool // of the last run: nothing after it; only && after it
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

var (
	// reads: commands that look at things (not a check, not a change); also housekeeping and
	// formatters (a formatter changes no behaviour)
	readCmds = setOf("git", "ls", "cat", "grep", "egrep", "fgrep", "rg", "ag", "ack", "find", "fd", "head", "tail", "sed", "awk", "wc",
		"echo", "printf", "pwd", "which", "type", "command", "file", "stat", "tree", "less", "more", "true", "false", ":", "sort", "uniq",
		"cut", "tr", "jq", "yq", "diff", "cmp", "du", "df", "date", "sleep", "nl", "basename", "dirname", "realpath", "readlink",
		"test", "[", "[[", "xxd", "od", "hexdump", "column", "whoami", "id", "uname", "hostname", "ps", "pgrep", "history", "man", "env",
		"mkdir", "touch", "chmod", "ln", "rmdir", "mktemp", "rm", "cd", "pushd", "popd", "export", "source", ".", "set", "unset", "alias",
		"clear", "exit", "return", "wait", "kill", "pkill", "killall", "ss", "netstat", "lsof", "free", "nproc", "top", "strings", "base64",
		"sha256sum", "md5sum", "tac", "rev", "fold", "fmt", "paste", "join", "comm", "expand", "seq", "yes", "tput", "locale",
		"for", "done", "fi", "case", "esac", "function",
		"gofmt", "goimports", "prettier", "black", "isort", "rustfmt", "clang-format", "ktlint", "shfmt", "qmlformat", "gh")
	// keywords before a command, which is what counts (for's own words are reads)
	shellKeywords = setOf("do", "then", "else", "elif", "if", "while", "until", "!")
	// wrappers: the command they run is what counts
	wrapperCmds = setOf("sudo", "time", "nice", "nohup", "timeout", "env", "xvfb-run", "exec", "stdbuf", "unbuffer", "command")
	// interpreters whose inline script may write files
	scriptCmds = setOf("python", "python3", "node", "perl", "ruby", "bun", "deno")
	// git subcommands that bring changes in (reverts: checkout --, restore, stash, reset, are no
	// new work; nor is a fast-forward)
	gitWrites   = setOf("apply", "am", "merge", "cherry-pick", "rebase", "pull", "revert", "mv", "rm")
	scriptWrite = regexp.MustCompile(`\.write\(|write_text\(|write_bytes\(|writeFileSync|writeFile\(|appendFileSync|open\([^)]*["'][wax]b?\+?["']|os\.replace|os\.rename|shutil\.(copy|move)|renameSync`)
	inlineFlag  = regexp.MustCompile(`^-[a-zA-Z]*[ceE]$`)
	perlInPlace = regexp.MustCompile(`^-[a-zA-Z]*i`)
	// not code: pictures, logs, build output
	notCode = regexp.MustCompile(`(?i)\.(png|jpe?g|gif|webp|bmp|ico|mp4|webm|log|out|o|a|so|class|jar|apk|zip|tar|gz)$`)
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

// classifySeg says whether one simple command writes files and whether it runs something;
// cwd follows its cd.
func classifySeg(seg shellSeg, cwd *string) (writes, runs bool) {
	f := shellFields(seg.text)
	for len(f) > 0 && (shellKeywords[f[0]] || strings.Trim(f[0], "({") == "") { // "do go test", "if ! make"
		f = f[1:]
	}
	for len(f) > 0 && strings.Contains(f[0], "=") && !strings.HasPrefix(f[0], "=") { // FOO=bar cmd
		f = f[1:]
	}
	for len(f) > 0 && wrapperCmds[path.Base(f[0])] {
		w := path.Base(f[0])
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
		return false, false
	}
	prog := strings.TrimLeft(f[0], "({")
	head := path.Base(prog)
	args := f[1:]
	if strings.Contains(prog, "/") && !strings.HasPrefix(prog, "/usr/") && !strings.HasPrefix(prog, "/bin/") {
		return false, true // a program of the project's (./test, bin/check): a run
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
		return false, false
	}
	at := func(p string) bool { return writesTo(*cwd, p) }
	inScratch := *cwd != "" && scratchDir(*cwd) // (git and scripts there touch no repository of the chat's)
	// stdout redirected into a file
	redirect := false
	for i, a := range args {
		for _, op := range []string{"&>>", "&>", "1>>", "1>", ">>", ">"} {
			if strings.HasPrefix(a, op) && !strings.HasPrefix(a, ">&") {
				target := strings.TrimPrefix(a, op)
				if target == "" && i+1 < len(args) {
					target = args[i+1]
				}
				redirect = redirect || at(target)
				break
			}
		}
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
		sub := ""
		for _, a := range args {
			if !strings.HasPrefix(a, "-") {
				sub = a
				break
			}
		}
		ff := containsString(args, "--ff-only")
		return gitWrites[sub] && !ff && !inScratch, false
	case head == "sed" || head == "perl":
		for _, a := range args {
			if (head == "sed" && strings.HasPrefix(a, "-i")) || (head == "perl" && perlInPlace.MatchString(a)) || a == "--in-place" {
				ps := paths()
				if len(ps) < 2 {
					return !inScratch, false
				}
				return anyWrite(ps[1:]), false // (the first is the expression)
			}
		}
		if head == "sed" {
			return redirect, false
		}
		if hasInline(args) || seg.body != "" {
			return scriptEdits(script, *cwd), !scriptWrite.MatchString(script)
		}
		return false, true
	case head == "awk" || head == "gawk":
		return redirect || (containsString(args, "-i") && containsString(args, "inplace") && !inScratch), false
	case head == "tee":
		return anyWrite(paths()), false
	case head == "cp" || head == "mv" || head == "install" || head == "rsync":
		ps := paths()
		return len(ps) > 0 && at(ps[len(ps)-1]), false
	case head == "patch":
		return !inScratch, false
	case head == "go" && len(args) > 0 && setOf("fmt", "doc", "env", "list", "version", "mod", "help", "get", "clean")[args[0]]:
		return false, false
	case head == "cargo" && len(args) > 0 && args[0] == "fmt", head == "ruff" && len(args) > 0 && args[0] == "format",
		(head == "npx" || head == "bunx") && len(args) > 0 && (args[0] == "prettier" || args[0] == "eslint" && containsString(args, "--fix")):
		return false, false
	case scriptCmds[head] && (hasInline(args) || seg.body != "" || containsString(args, "-")):
		if scriptWrite.MatchString(script) {
			return scriptEdits(script, *cwd), false // a script that edits files (small models edit this way)
		}
		return false, true
	case readCmds[head]:
		return redirect, false
	}
	return false, true
}

// scriptEdits: an inline script that writes files changes the work, unless the files it names
// are all documentation or scratch (or it runs in a scratch directory).
var quotedPath = regexp.MustCompile(`["']([^"'\s{}()<>|;]+\.[A-Za-z][A-Za-z0-9]{0,9})["']`)

func scriptEdits(script, cwd string) bool {
	if !scriptWrite.MatchString(script) || (cwd != "" && scratchDir(cwd)) {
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
	lastWrite, lastRun := -1, -1
	for i, s := range segs {
		w, r := classifySeg(s, &cwd)
		if w {
			c.writes, lastWrite = true, i
		}
		if r {
			c.runs, lastRun = true, i
		}
	}
	if lastRun >= 0 {
		c.runAfterWrite = lastRun > lastWrite
		c.own = lastRun == len(segs)-1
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

// shortCmd is a command as the header quotes it: one line (a script's first), without a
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
	case !r.Own:
		return fmt.Sprintf("exit %d of the whole line", *r.Exit)
	}
	return fmt.Sprintf("exit %d", *r.Exit)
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

// header is the line Switchboard puts before a report on files changed ("" when this task
// changed none); mask hides the project's secrets in the commands it quotes.
func (led runLedger) header(mask func(string) string) string {
	if led.ChangeStep == 0 {
		return ""
	}
	if len(led.Runs) == 0 {
		return fmt.Sprintf("[Switchboard] Nothing was run after the last file change (step %d of %d).", led.ChangeStep, led.Steps)
	}
	runs := latestByCmd(led.Runs)
	earlier := ""
	if len(runs) > 4 {
		earlier = fmt.Sprintf(" (and %d more before them)", len(runs)-4)
		runs = runs[len(runs)-4:]
	}
	var parts []string
	for _, r := range runs {
		parts = append(parts, fmt.Sprintf("`%s` (%s)", shortCmd(mask(r.Cmd)), r.result()))
	}
	return fmt.Sprintf("[Switchboard] After the last file change (step %d of %d): ran %s%s.", led.ChangeStep, led.Steps, strings.Join(parts, ", "), earlier)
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

// verifyGate refuses, once per task, the report of a helper whose branch has changes (the
// runner lists them) when it ran nothing after its last file change, or a check failed last.
// A reason in not_verified goes to the parent with the report instead (verifyNote). A helper
// that changed no file in this task isn't asked.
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
	if asked, ok := e.verifyAsked.Load(t.ID); ok && asked.(int64) == led.Since {
		return nil // asked once in this task: its report goes, the header says what was run
	}
	e.verifyAsked.Store(t.ID, led.Since)
	tail := " Run your checks again now (the build, the tests, the app: what shows this change works), look at the result, then report. " +
		"If you really can't run them here, call report again with not_verified saying exactly why (the error output, the missing tool): " +
		"your coordinator gets that with your report"
	if why == "nothing" {
		return fmt.Errorf("You changed files (step %d) after your last run of anything: nothing you ran since checks this change.%s", led.ChangeStep, tail)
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

// unframed: an agent's text in a report can't pass for Switchboard's own line.
func unframed(s string) string { return strings.ReplaceAll(s, "[Switchboard]", "[Switchboard?]") }
