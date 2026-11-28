package core

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"time"
)

// The duplicate check: when an agent adds lines to MEMORY.md (memory_edit or memory_write),
// each new line is compared with the entries already there. A near-duplicate isn't saved:
// the agent is told which entry it resembles, to update that one instead (or to pass
// force when it's genuinely different). A new notes file is checked the same way against
// the other notes' titles. The user's own edits (the app) are never checked.
//
// Lines are compared as sets of stemmed words, without dates, list markers and common
// words, by Jaccard similarity (and containment, for a line restating part of another);
// with an embedding model, also by cosine similarity. No language model is asked.

const (
	dupJaccard   = 0.7  // shared words / all words: a reworded or reordered line
	dupContained = 0.5  // ... at least this, when one line's words all occur in the other
	dupCosine    = 0.92 // embeddings, when a model is set (not tuned against a real model yet)
	dupCosineMin = 0.2  // ... with at least this much word overlap
	dupEmbedWait = 2 * time.Second
)

// DuplicateError: what an agent wanted to save is too close to an entry already there.
type DuplicateError struct {
	Path     string // the file holding the similar entry
	Line     int    // its line in that file (1-based; 0 for a note's title)
	Existing string // the entry, verbatim (usable as memory_edit's old)
	New      string
}

func (d *DuplicateError) Error() string {
	if d.Line < 0 {
		return fmt.Sprintf("Not saved: two of the lines you're adding say nearly the same:\n%s\n%s\n"+
			"Keep one (merge them); if they're genuinely different, call again with force: true.", d.Existing, d.New)
	}
	if d.Line == 0 {
		return fmt.Sprintf("Not saved: %s already covers this topic (%q). Add to it with memory_edit instead; "+
			"if this is genuinely a different topic, call again with force: true.", d.Path, d.Existing)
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
var stopWords = map[string]bool{}

func init() {
	for _, w := range strings.Fields(`a an the and or but if of to in on at by for from with without into onto as is are was were be been
		being it its this that these those there here we our us you your they their them i me my he she his her so then than
		which who whom what when where while how all any each every both some such via per about over under also just only
		can could should would will shall may might must do does did done has have had having up out more most very`) {
		stopWords[w] = true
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
		if len(w) < 2 || stopWords[w] || len(w) > 64 {
			continue
		}
		out[stem(w)] = true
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

// similarWords: two entries say the same thing in (nearly) the same words.
func similarWords(a, b map[string]bool) bool {
	if len(a) < 2 || len(b) < 2 {
		return false // too short to judge ("- See notes/x.md")
	}
	j, c := wordOverlap(a, b)
	return j >= dupJaccard || (c == 1 && j >= dupContained)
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
// one it keeps (or of another it adds). cur is the file as it is; vecs may be nil.
func findDuplicate(rel, cur, next string, vecs map[string][]float32) *DuplicateError {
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
	type cand struct {
		text  string
		words map[string]bool
		added bool
	}
	var seen []cand
	for _, k := range kept {
		seen = append(seen, cand{k, entryWords(k), false})
	}
	for _, a := range added {
		aw := entryWords(a)
		for _, c := range seen {
			if !similarWords(aw, c.words) && !similarVectors(vecs, a, c.text, aw, c.words) {
				continue
			}
			d := &DuplicateError{Path: rel, Line: -1, Existing: c.text, New: a} // -1: both are new
			if !c.added {
				d.Line = max(lineOf(c.text), 1)
			}
			return d
		}
		seen = append(seen, cand{a, aw, true})
	}
	return nil
}

func similarVectors(vecs map[string][]float32, a, b string, aw, bw map[string]bool) bool {
	va, vb := vecs[entryText(a)], vecs[entryText(b)]
	if len(va) == 0 || len(va) != len(vb) {
		return false
	}
	j, _ := wordOverlap(aw, bw)
	return dot(va, vb) >= dupCosine && j >= dupCosineMin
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

// findDuplicateNote: a new notes file whose title matches another note's.
func (e *Engine) findDuplicateNote(projectID, rel, content string) *DuplicateError {
	_, words := noteTitle(rel, content)
	if len(words) == 0 {
		return nil
	}
	files, err := e.MemoryList(projectID)
	if err != nil {
		return nil
	}
	for _, f := range files {
		if f == "MEMORY.md" || f == memRel(rel) {
			continue
		}
		b, err := os.ReadFile(filepath.Join(e.memoryDir(projectID), f))
		if err != nil {
			continue
		}
		title, other := noteTitle(f, string(b))
		j, _ := wordOverlap(words, other)
		if j >= dupJaccard {
			return &DuplicateError{Path: f, Existing: title, New: rel}
		}
	}
	return nil
}

// embedEntries returns vectors for the entries (by entryText) when an embedding model is
// set, from the cache or one short request; nil when there's no model or it's slow.
func (e *Engine) embedEntries(entries []string) map[string][]float32 {
	m, pv := e.embeddingModel()
	if m == nil || len(entries) == 0 {
		return nil
	}
	out := map[string][]float32{}
	var todo []string
	for _, l := range entries {
		t := entryText(l)
		if t == "" || out[t] != nil {
			continue
		}
		if v, ok := e.lineVecs.Load(m.ID + "\x00" + t); ok {
			out[t] = v.([]float32)
		} else if len(todo) < 256 {
			todo = append(todo, t)
		}
	}
	down := "\x00down:" + m.ID // the model failed lately: words alone for a while, at once
	if v, ok := e.lineVecs.Load(down); len(todo) > 0 && ok && time.Now().Before(v.(time.Time)) {
		return out
	}
	if len(todo) > 0 {
		ctx, cancel := context.WithTimeout(context.Background(), dupEmbedWait)
		defer cancel()
		vs, err := embedTexts(ctx, pv, m.Name, todo)
		if err != nil {
			e.lineVecs.Store(down, time.Now().Add(2*time.Minute))
			return out // words alone
		}
		if e.lineVecCount.Add(int64(len(todo))) > 20000 { // a bound on what's kept: start over
			e.lineVecs.Clear()
			e.lineVecCount.Store(int64(len(todo)))
		}
		for i, t := range todo {
			out[t] = vs[i]
			e.lineVecs.Store(m.ID+"\x00"+t, vs[i])
		}
	}
	return out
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

// checkMemoryWrite is the duplicate check of an agent's write: cur is the file now
// (existed: it's there), next what it would be.
func (e *Engine) checkMemoryWrite(projectID, rel, cur, next string, existed bool, vecs map[string][]float32) error {
	if memRel(rel) == indexFile {
		if d := findDuplicate(indexFile, cur, next, vecs); d != nil {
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
