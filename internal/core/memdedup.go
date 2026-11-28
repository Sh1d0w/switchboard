package core

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

// The duplicate check: when an agent adds lines to MEMORY.md (memory_edit or memory_write),
// each new line is compared with the entries already there. A near-duplicate isn't saved:
// the agent is told which entry it resembles, to update that one instead (or, for one of the
// user's rules, to ask the user), or to pass force when it's genuinely different. A new notes
// file is checked the same way against the other notes' titles. The user's own edits (the
// app) are never checked.
//
// Lines are compared as sets of stemmed words, without dates, list markers and common
// words, by Jaccard similarity (and containment, for a line restating part of another). Two
// lines that differ in a negation, a number or a name-like token (a path, a command, a
// version) are never duplicates: that difference is the point. No model is asked.

const (
	dupJaccard   = 0.7 // shared words / all words: a reworded or reordered line
	dupContained = 0.5 // ... at least this, when one line's words all occur in the other
)

// DuplicateError: what an agent wanted to save is too close to an entry already there.
type DuplicateError struct {
	Path     string // the file holding the similar entry
	Line     int    // its line in that file (1-based; 0 for a note's title; -1: both are new)
	Existing string // the entry, verbatim (usable as memory_edit's old)
	New      string
	Rule     bool // the entry is one of the user's rules
}

func (d *DuplicateError) Error() string {
	switch {
	case d.Line < 0:
		return fmt.Sprintf("Not saved: two of the lines you're adding say nearly the same:\n%s\n%s\n"+
			"Keep one (merge them); if they're genuinely different, call again with force: true.", d.Existing, d.New)
	case d.Line == 0:
		return fmt.Sprintf("Not saved: %s already covers this topic (%q). Add to it with memory_edit instead; "+
			"if this is genuinely a different topic, call again with force: true.", d.Path, d.Existing)
	case d.Rule:
		return fmt.Sprintf("Not saved: %q looks like the user's rule in %s (line %d):\n%s\n"+
			"Rules are the user's decisions: ask the user (switchboard_ask_user) before changing it. "+
			"If yours is genuinely a different point, call again with force: true.", d.New, d.Path, d.Line, d.Existing)
	}
	return fmt.Sprintf("Not saved: %q is very like an entry already in %s (line %d):\n%s\n"+
		"If it updates that entry, change it with memory_edit (old: that line, new: the updated line). "+
		"If it's genuinely different, call again with force: true.", d.New, d.Path, d.Line, d.Existing)
}

var (
	isoDate    = regexp.MustCompile(`\b\d{4}-\d{2}-\d{2}(?:[T ]\d{2}:\d{2}(?::\d{2})?)?\b`)
	listMarker = regexp.MustCompile(`^\s*(?:[-*+]|\d+[.)])\s+(?:\[[ xX]\]\s+)?`)
)

// common words that say nothing about what an entry is about
var memStopWords = map[string]bool{}

// words that turn a line's meaning around: lines differing in one aren't duplicates
var negations = map[string]bool{"not": true, "no": true, "never": true, "don't": true, "dont": true, "avoid": true,
	"avoids": true, "without": true, "nor": true, "isn't": true, "doesn't": true, "can't": true, "won't": true, "shouldn't": true}

func init() {
	for _, w := range strings.Fields(`a an the and or but if of to in on at by for from with into onto as is are was were be been
		being it its this that these those there here we our us you your they their them i me my he she his her so then than
		which who whom what when where while how all any each every both some such via per about over under also just only
		can could should would will shall may might must do does did done has have had having up out more most very`) {
		memStopWords[w] = true
	}
}

// stem strips common English endings, so "tests", "tested" and "testing" compare equal.
// (Rough on purpose: it only has to map a word's forms to the same key.)
func stem(w string) string {
	if len(w) <= 3 {
		return strings.TrimSuffix(w, "e")
	}
	switch {
	case strings.HasSuffix(w, "ies") && len(w) > 4:
		w = w[:len(w)-3] + "y"
	case strings.HasSuffix(w, "sses"):
		w = w[:len(w)-2]
	case strings.HasSuffix(w, "s") && !strings.HasSuffix(w, "ss") && !strings.HasSuffix(w, "us") && !strings.HasSuffix(w, "is"):
		w = w[:len(w)-1]
	}
	for _, suf := range []string{"ingly", "edly", "ing", "ed", "ly"} {
		if strings.HasSuffix(w, suf) && len(w)-len(suf) >= 2 {
			w = w[:len(w)-len(suf)]
			if n := len(w); n >= 3 && w[n-1] == w[n-2] && !strings.ContainsRune("lsz", rune(w[n-1])) {
				w = w[:n-1] // running → run
			}
			break
		}
	}
	if len(w) >= 3 {
		w = strings.TrimSuffix(w, "e") // use, used, using → us
	}
	return w
}

// entryText is a line without its list marker, emphasis and dates: what it says.
func entryText(line string) string {
	s := listMarker.ReplaceAllString(line, "")
	s = isoDate.ReplaceAllString(s, "")
	s = strings.NewReplacer("**", "", "__", "", "`", "").Replace(s)
	s = strings.TrimSpace(s)
	for _, empty := range []string{"()", "[]", "( )", "—", "-", ":"} { // a date's leftovers
		s = strings.TrimSpace(strings.TrimSuffix(s, empty))
	}
	return s
}

func entryWords(line string) map[string]bool {
	out := map[string]bool{}
	for _, w := range splitWords(entryText(line)) {
		if len(w) < 2 || memStopWords[w] || len(w) > 64 {
			continue
		}
		out[stem(w)] = true
	}
	return out
}

// pointTokens are a line's words as written (lower case, outer punctuation trimmed, dates
// and list marker gone) that carry its point exactly: negations, numbers and name-like
// tokens (with digits, -, _, ., /: paths, versions, ports). Code in backticks is compared
// separately (codeSpans).
func pointTokens(line string) map[string]bool {
	out := map[string]bool{}
	s := isoDate.ReplaceAllString(listMarker.ReplaceAllString(line, ""), "")
	for _, f := range strings.Fields(strings.ToLower(s)) {
		f = strings.Trim(f, "`*_\"'()[]{},;:!?")
		f = strings.TrimSuffix(f, ".")
		if f == "" {
			continue
		}
		if negations[f] || strings.ContainsAny(f, "0123456789-_./") {
			out[f] = true
		}
	}
	return out
}

func wordOverlap(a, b map[string]bool) (jaccard, contained float64) {
	if len(a) == 0 || len(b) == 0 {
		return 0, 0
	}
	shared := 0
	for w := range a {
		if b[w] {
			shared++
		}
	}
	return float64(shared) / float64(len(a)+len(b)-shared), float64(shared) / float64(min(len(a), len(b)))
}

// similarEntries: two entries say the same thing in (nearly) the same words, and don't
// differ in a negation, a number or a name.
func similarEntries(a, b string) bool {
	aw, bw := entryWords(a), entryWords(b)
	if len(aw) < 2 || len(bw) < 2 {
		return false // too short to judge ("- See notes/x.md")
	}
	j, c := wordOverlap(aw, bw)
	if j < dupJaccard && !(c == 1 && j >= dupContained) {
		return false
	}
	ap, bp := pointTokens(a), pointTokens(b)
	for t := range ap {
		if !bp[t] {
			return false
		}
	}
	for t := range bp {
		if !ap[t] {
			return false
		}
	}
	// a command or name in backticks must be in the other line too (with or without them)
	at, bt := plainText(a), plainText(b)
	for _, s := range codeSpans(a) {
		if !strings.Contains(bt, s) {
			return false
		}
	}
	for _, s := range codeSpans(b) {
		if !strings.Contains(at, s) {
			return false
		}
	}
	return true
}

var codeSpan = regexp.MustCompile("`([^`]+)`")

// codeSpans are a line's `code` spans, lower case, spaces collapsed.
func codeSpans(line string) []string {
	var out []string
	for _, m := range codeSpan.FindAllStringSubmatch(line, -1) {
		if s := strings.Join(strings.Fields(strings.ToLower(m[1])), " "); s != "" {
			out = append(out, s)
		}
	}
	return out
}

// plainText is a line in lower case without backticks, spaces collapsed.
func plainText(line string) string {
	return strings.Join(strings.Fields(strings.ToLower(strings.ReplaceAll(line, "`", ""))), " ")
}

// entryLines are the lines of a memory file that hold entries (not headings, blank lines
// or code), trimmed.
func entryLines(text string) []string {
	var out []string
	fenced := false
	for _, l := range strings.Split(text, "\n") {
		t := strings.TrimSpace(l)
		if strings.HasPrefix(t, "```") || strings.HasPrefix(t, "~~~") {
			fenced = !fenced
			continue
		}
		if fenced || t == "" || headingLevel(t) > 0 {
			continue
		}
		out = append(out, t)
	}
	return out
}

// ruleLines are the entries under MEMORY.md's "## Rules" heading (the user's decisions);
// ok is false when there's no such heading.
func ruleLines(text string) (rules []string, ok bool) {
	rules, _, ok = indexEntries(text)
	return rules, ok
}

// indexEntries splits MEMORY.md's entries into the rules (under "## Rules") and the facts
// (every other entry: "## Facts", and anything outside a section); ok: there's a Rules
// heading.
func indexEntries(text string) (rules, facts []string, ok bool) {
	in, fenced := false, false
	for _, l := range strings.Split(text, "\n") {
		t := strings.TrimSpace(l)
		if strings.HasPrefix(t, "```") || strings.HasPrefix(t, "~~~") {
			fenced = !fenced
			continue
		}
		if lvl := headingLevel(t); lvl > 0 && !fenced {
			if lvl <= 2 {
				in = lvl == 2 && strings.EqualFold(strings.TrimSpace(t[lvl:]), "rules")
				ok = ok || in
			}
			continue
		}
		switch {
		case t == "" || fenced:
		case in:
			rules = append(rules, t)
		default:
			facts = append(facts, t)
		}
	}
	return rules, facts, ok
}

// addedEntries splits next's entries into those already in cur (kept) and new ones.
func addedEntries(cur, next string) (kept, added []string) {
	have := map[string]int{}
	for _, l := range entryLines(cur) {
		have[l]++
	}
	for _, l := range entryLines(next) {
		if have[l] > 0 {
			have[l]--
			kept = append(kept, l)
		} else {
			added = append(added, l)
		}
	}
	return kept, added
}

// findDuplicate: the first entry next adds to an index file that is a near-duplicate of
// one it keeps (or of another it adds). cur is the file as it is.
func findDuplicate(rel, cur, next string) *DuplicateError {
	kept, added := addedEntries(cur, next)
	if len(added) == 0 {
		return nil
	}
	curLines := strings.Split(cur, "\n")
	lineOf := func(entry string) int {
		for i, l := range curLines {
			if strings.TrimSpace(l) == entry {
				return i + 1
			}
		}
		return 0
	}
	rules, _ := ruleLines(cur)
	isRule := map[string]bool{}
	for _, r := range rules {
		isRule[r] = true
	}
	type cand struct {
		text  string
		added bool
	}
	var seen []cand
	for _, k := range kept {
		seen = append(seen, cand{k, false})
	}
	for _, a := range added {
		for _, c := range seen {
			if !similarEntries(a, c.text) {
				continue
			}
			d := &DuplicateError{Path: rel, Line: -1, Existing: c.text, New: a}
			if !c.added {
				d.Line, d.Rule = max(lineOf(c.text), 1), isRule[c.text]
			}
			return d
		}
		seen = append(seen, cand{a, true})
	}
	return nil
}

// noteTitle is what a notes file is about: its first heading or line, and its name.
func noteTitle(rel, text string) (string, map[string]bool) {
	title := ""
	for _, l := range strings.Split(text, "\n") {
		if l = strings.TrimSpace(strings.TrimLeft(l, "# ")); l != "" {
			title = l
			break
		}
	}
	words := entryWords(title)
	base := strings.TrimSuffix(filepath.Base(rel), ".md")
	for w := range entryWords(strings.NewReplacer("-", " ", "_", " ").Replace(base)) {
		words[w] = true
	}
	return title, words
}

// findDuplicateNote: a new notes file whose title matches another note's (titles of at
// least two meaningful words: "Testing" alone says too little to judge).
func (e *Engine) findDuplicateNote(projectID, rel, content string) *DuplicateError {
	_, words := noteTitle(rel, content)
	if len(words) < 2 {
		return nil
	}
	files, err := e.MemoryList(projectID)
	if err != nil {
		return nil
	}
	for _, f := range files {
		if f == indexFile || f == memRel(rel) {
			continue
		}
		b, err := os.ReadFile(filepath.Join(e.memoryDir(projectID), f))
		if err != nil {
			continue
		}
		title, other := noteTitle(f, string(b))
		if j, _ := wordOverlap(words, other); len(other) >= 2 && j >= dupJaccard {
			return &DuplicateError{Path: f, Existing: title, New: rel}
		}
	}
	return nil
}

const indexFile = "MEMORY.md"

// the memory tools' force argument: save even what looks like a duplicate
var forceArg = map[string]any{"type": "boolean", "description": "Save even though it looks like an existing entry (only when it's genuinely different)"}

func forced(args map[string]any) bool {
	switch v := args["force"].(type) {
	case bool:
		return v
	case string:
		return strings.EqualFold(strings.TrimSpace(v), "true")
	}
	return false
}

// memoryDeleteTool removes a notes file; only a memory tidy has it (toolsFor).
var memoryDeleteTool = ToolDef{"memory_delete", "Delete a notes file from project memory (not MEMORY.md). Git keeps its history.",
	obj(map[string]any{"path": str("Path of the notes file, e.g. notes/old-topic.md"), "reason": str("Why: e.g. nothing points to it and what it says is no longer true")}, "path", "reason")}

// checkMemoryWrite checks an agent's write: cur is the file now (existed: it's there), next
// what it would be. Nobody empties MEMORY.md; a memory tidy keeps every rule and fact
// (checkTidyRules, checkTidyFacts: even with force); and unless force, no near-duplicates.
func (e *Engine) checkMemoryWrite(t *tidyRun, projectID, threadID, rel, cur, next string, existed, force bool) error {
	index := memRel(rel) == indexFile
	if index && strings.TrimSpace(next) == "" {
		return fmt.Errorf("MEMORY.md can't be emptied: it's every agent's memory of this project. Change its entries with memory_edit")
	}
	if index && t != nil {
		if err := checkTidyRules(cur, next); err != nil {
			return err
		}
		if err := checkTidyFacts(cur, next, e.movedToNotes(projectID, threadID, t.Base)); err != nil {
			return err
		}
	}
	if force {
		return nil
	}
	if index {
		if d := findDuplicate(indexFile, cur, next); d != nil {
			return d
		}
		return nil
	}
	if !existed && strings.HasPrefix(memRel(rel), "notes/") {
		if d := e.findDuplicateNote(projectID, rel, next); d != nil {
			return d
		}
	}
	return nil
}

// checkTidyRules is what a memory tidy may do to MEMORY.md, whatever it asks for: the
// "## Rules" section keeps every distinct rule, word for word (only repeats of the same
// line may go), and gains none (changing a rule is the user's, through a question); and the
// file grows by at most a tenth (or tidyGrowth bytes, for a small one).
func checkTidyRules(cur, next string) error {
	was, had := ruleLines(cur)
	now, ok := ruleLines(next)
	if had && !ok {
		return fmt.Errorf("Not saved: MEMORY.md must keep its \"## Rules\" heading and the user's rules under it")
	}
	keep := map[string]bool{}
	for _, r := range was {
		keep[r] = true
	}
	have := map[string]bool{}
	for _, r := range now {
		if !keep[r] {
			return fmt.Errorf("Not saved: %q would be a new or changed line under \"## Rules\". Rules are the user's decisions: "+
				"you may only remove exact repeats of a rule. To change one, ask the user with switchboard_ask_user (rule, update_to)", cut(r, 200))
		}
		have[r] = true
	}
	for _, r := range was {
		if !have[r] {
			return fmt.Errorf("Not saved: it would drop the user's rule %q. Rules stay word for word: "+
				"to change or remove one, ask the user with switchboard_ask_user (rule, update_to)", cut(r, 200))
		}
	}
	if limit := len(cur) + max(len(cur)/10, tidyGrowth); len(next) > limit {
		return fmt.Errorf("Not saved: a tidy makes MEMORY.md shorter, and this would make it %d bytes (from %d). Move detail into notes/ instead", len(next), len(cur))
	}
	return nil
}

// a new fact line replaces an old one when they share at least this much (stemmed words)
const factUpdate = 0.5

// checkTidyFacts is what a memory tidy may do to MEMORY.md's facts, whatever it asks for. A
// fact that was there may go only when:
//   - the same line, or one saying the same (a near-duplicate), stays; or
//   - a new line in the same write is an updated version of it (factUpdate of its words), and
//     a new line takes the place of several old ones only when those were near-duplicates of
//     each other; or
//   - moved(line, next): the tidy wrote it, in full, to a note this run, and next points to
//     that note.
//
// Anything else (dropping a fact, folding different facts into one) is refused.
func checkTidyFacts(cur, next string, moved func(line, next string) bool) error {
	_, was, _ := indexEntries(cur)
	_, now, _ := indexEntries(next)
	have := map[string]int{}
	for _, f := range was {
		have[f]++
	}
	var added []string
	for _, f := range now {
		if have[f] > 0 {
			have[f]--
		} else {
			added = append(added, f)
		}
	}
	gone := []string{}
	for _, f := range was {
		if have[f] > 0 {
			have[f]--
			gone = append(gone, f)
		}
	}
	replaces := map[string][]string{} // a new line -> the old ones it updates
	for _, g := range gone {
		if slicesContains(now, g) || anySimilar(g, now) {
			continue // (a) it stays, or a line saying the same does
		}
		best, score := "", 0.0
		for _, a := range added {
			if j, _ := wordOverlap(entryWords(g), entryWords(a)); j >= factUpdate && j > score {
				best, score = a, j
			}
		}
		if best != "" {
			replaces[best] = append(replaces[best], g) // (b) updated
			continue
		}
		if moved != nil && moved(g, next) {
			continue // (c) moved to a note
		}
		return fmt.Errorf("Not saved: facts can only be updated, not dropped: this edit removes %q. "+
			"Leave it, or replace it with a corrected version of the same fact", cut(g, 200))
	}
	for a, olds := range replaces {
		for i := range olds {
			for _, o := range olds[i+1:] {
				if !similarEntries(olds[i], o) {
					return fmt.Errorf("Not saved: facts can only be updated, not merged with different ones: %q would replace both %q and %q. "+
						"Keep them apart, or correct each one", cut(a, 160), cut(olds[i], 160), cut(o, 160))
				}
			}
		}
	}
	return nil
}

func slicesContains(xs []string, s string) bool {
	for _, x := range xs {
		if x == s {
			return true
		}
	}
	return false
}

func anySimilar(line string, others []string) bool {
	for _, o := range others {
		if o != line && similarEntries(line, o) {
			return true
		}
	}
	return false
}

// normNote is text as a note's content is compared with a fact moved into it: without
// formatting, dates and list markers, spaces collapsed, lower case.
func normNote(s string) string {
	var lines []string
	for _, l := range strings.Split(s, "\n") {
		if t := entryText(l); t != "" {
			lines = append(lines, t)
		}
	}
	return strings.ToLower(strings.Join(strings.Fields(strings.Join(lines, " ")), " "))
}

// movedToNotes: line is in full in a note the tidy wrote this run (since base), and next
// points to that note.
func (e *Engine) movedToNotes(projectID, threadID, base string) func(line, next string) bool {
	return func(line, next string) bool {
		if !ValidSHA(base) || !validChatID(threadID) {
			return false
		}
		out, err := git(e.memoryDir(projectID), "log", "--format=", "--name-only", "--fixed-strings",
			"--author=<agent-"+threadID+"@switchboard.local>", base+"..HEAD", "--", "notes")
		if err != nil {
			return false
		}
		want := normNote(line)
		if want == "" {
			return false
		}
		for _, f := range strings.Fields(out) {
			if !strings.HasPrefix(f, "notes/") || !strings.Contains(next, f) {
				continue
			}
			if b, err := os.ReadFile(filepath.Join(e.memoryDir(projectID), f)); err == nil && strings.Contains(normNote(string(b)), want) {
				return true
			}
		}
		return false
	}
}
