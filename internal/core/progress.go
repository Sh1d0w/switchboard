package core

// The progress watchdog, beside the loop guard (loopguard.go): an agent can spend hundreds of
// calls getting nowhere without ever repeating a call exactly. A small model once made 478
// calls in one turn fixing a build: 91 greps for the same symbol, the same build twelve
// times, one sed edit applied and undone twice, 187 calls in a row without a word of
// reasoning, and 43% of its results the same as an earlier one; its tightest window of 20
// calls held 7 different ones, so the loop guard never fired and the user had to stop it.
// Matching calls loosely was tried before and failed (loopguard.go), so the watchdog doesn't
// compare calls at all. It counts, per turn:
//   - repeats: how many of the latest progressWindow results are the same as an earlier
//     result in the turn (the agent learnt nothing new from them);
//   - idle: calls since the agent last changed a file (an edit, or a command that writes
//     outside /tmp and wasn't run before) or read a file or page it hadn't read this turn;
//   - quiet: calls since its last reasoning or text;
//   - reverts: changes made again after they were undone (an edit made once more after its
//     old and new text were swapped, a sed substitution after its inverse, a file written
//     back to contents it had before), counted since the last real change. A single undo is
//     free: trying something and taking it back is ordinary work; so is a debug line put in
//     and taken out again between other edits.
// When they add up (stalled) it tells the agent once, with what it saw: write down your
// hypothesis and the one check that settles it, or say what blocks you. It never asks the
// advisor (the loop guard does, for loops, when the project has one). After a warning from
// either guard (when it's handed over) the evidence starts afresh; if it adds up again, the
// turn is stopped the way the loop guard stops it.
//
// The numbers come from replaying 130 real chats (56 on a small model, 68 frontier, 5 that
// changed model; TestProgressBacktest): no frontier turn that was getting somewhere came
// within 0.40 of a trigger, and the nearest healthy turn (a coordinator reading code for 80
// calls without a word) reached 0.88 of the quiet one. The five stuck turns were warned at
// 114 calls (the fixer above), 162, 171, 180 and 227, and stopped 40 to 200 calls later.
// Reading files with shell commands (cat, sed -n) doesn't count as a new read: the small
// model reads that way while it's stuck too, and the repeats tell the difference. The
// reverts can't be replayed from those logs (they keep no edit text); from what they show,
// the fixer's sed edits went back and forth at calls 168, 173, 197 and 204.

import (
	"crypto/sha256"
	"encoding/json"
	"fmt"
	"regexp"
	"strings"

	"switchboard/internal/store"
)

const (
	progressWindow       = 40  // the latest counted results compared with the turn's earlier ones
	progressRepeats      = 0.5 // stalled: this share of them repeats an earlier result,
	progressRepeatIdle   = 40  // ... and nothing changed for this many calls;
	progressQuietIdle    = 80  // or nothing changed for this many calls,
	progressQuiet        = 40  // ... the last this many without a word of reasoning,
	progressQuietRepeats = 0.2 // ... and this share of results repeating;
	progressReverts      = 2   // or this many changes were made again after they were undone,
	progressRevertIdle   = 20  // ... with nothing else changed for this many calls (a debug line put in and out isn't)
	stepNoteAt           = 150 // a turn this long is told so, once (the longest healthy turns seen took 153 and 161 calls)
	researchSearches     = 2   // web searches after which a report with no page opened is refused, once
)

// toolStep is a finished tool call as the runner reports it (tool_call event).
type toolStep struct{ Title, Kind, Status, Input, Output string }

// progress is a turn's watchdog bookkeeping (in loopState).
type progress struct {
	outs     map[[32]byte]bool     // this turn's results
	window   []bool                // the latest counted calls: did each one's result repeat an earlier one
	opened   map[string]bool       // files read and pages fetched this turn
	ran      map[[32]byte]bool     // commands that write, run this turn
	edits    map[[32]byte]bool     // edits made this turn (file, old text, new text)
	written  map[string][][32]byte // per file, the contents written to it this turn
	subs     map[string]bool       // sed substitutions made this turn ("old\x00new")
	idle     int                   // counted calls since the last change or new read
	quiet    int                   // counted calls since the last reasoning or text
	reverts  int                   // changes made again after they were undone, since the last real change
	reverted bool                  // the latest call was one of them

	searches, fetches int  // web searches and pages opened this turn (researchGate)
	gated             bool // a report was refused once for that
}

// stall is what the watchdog saw when it found a turn stalled.
type stall struct {
	idle, quiet, reverts int
	repeats              int    // repeated results among the latest progressWindow
	why                  string // "repeats", "quiet" or "reverts"
}

var (
	// a shell command that writes files (matched on the whole input; a write it misses only
	// makes the watchdog later, never earlier)
	writesFiles = regexp.MustCompile(`(^|[;&|(]\s*|\s)(sed\s+(-[a-zA-Z]+\s+)*-[a-zA-Z]*i|perl\s+-[a-zA-Z]*i|tee|cp|mv|rm|mkdir|touch|install|ln|patch|truncate|unzip)\s` +
		`|\bgit\s+(apply|checkout|restore|reset|stash|commit|am|cherry-pick|merge|rebase|mv|rm|switch|revert)\b` +
		`|\b(gofmt|goimports)\s+(-\w+\s+)*-w\b|\b(prettier|eslint|ruff|black|dart\s+format|dart\s+fix|cargo\s+fmt)\b` +
		`|\.write\(|write_text\(|writeFileSync|open\([^)]*['"][wa]b?['"]` +
		`|\b(npm|pnpm|yarn|bun)\s+(i|install|add|remove)\b|\bgo\s+(mod|get|generate)\b|\bpub\s+(add|remove|upgrade|get)\b|\btar\s+-?[a-zA-Z]*x`)
	// an output redirection: "> file", ">> file" (not 2>&1, not -> or =>)
	redirect = regexp.MustCompile(`(^|[^-=<>&0-9])>>?\s*([^\s;&|)]+)`)
	// a command that only touches scratch space
	scratchPath = regexp.MustCompile(`(^|[\s;&|(>'"=])/(var/)?tmp(/|\s|$)`)
	// a command that opens a web page
	fetchCmd = regexp.MustCompile(`\b(curl|wget|lynx|w3m)\b[^|;&]*https?://`)
)

// writes says whether a shell command changes files outside scratch space.
func writes(cmd string) bool {
	if scratchPath.MatchString(cmd) && !strings.Contains(cmd, "/work") {
		return false
	}
	if writesFiles.MatchString(cmd) {
		return true
	}
	for _, m := range redirect.FindAllStringSubmatch(cmd, -1) {
		if to := m[2]; !strings.HasPrefix(to, "&") && to != "/dev/null" {
			return true
		}
	}
	return false
}

// sedSubs are the substitutions in a sed command ("old\x00new"), for spotting one undone.
func sedSubs(cmd string) []string {
	var out []string
	for i := 0; i+2 < len(cmd); i++ {
		if cmd[i] != 's' || (i > 0 && !strings.ContainsRune(`'" ;{`, rune(cmd[i-1]))) {
			continue
		}
		d := cmd[i+1]
		if !strings.ContainsRune(`/|#,:@!`, rune(d)) {
			continue
		}
		var parts []string
		var cur []byte
		j := i + 2
		for ; j < len(cmd) && len(parts) < 2; j++ {
			switch {
			case cmd[j] == '\\' && j+1 < len(cmd):
				cur = append(cur, cmd[j], cmd[j+1])
				j++
			case cmd[j] == d:
				parts, cur = append(parts, string(cur)), nil
			default:
				cur = append(cur, cmd[j])
			}
		}
		if len(parts) == 2 && parts[0] != "" {
			out = append(out, parts[0]+"\x00"+parts[1])
			i = j - 1
		}
	}
	return out
}

func hashOf(parts ...string) [32]byte { return sha256.Sum256([]byte(strings.Join(parts, "\x00"))) }

func firstOf(xs ...string) string {
	for _, x := range xs {
		if x != "" {
			return x
		}
	}
	return ""
}

// toolInput is what the watchdog reads of a call's input (OpenCode's tools: bash, read, edit,
// write, multiedit, patch, webfetch). The runner clips it at 2000 characters: clipped, it
// doesn't parse, and only the raw text is left (ok false).
type toolInput struct {
	Command   string     `json:"command"`
	FilePath  string     `json:"filePath"`
	OldString string     `json:"oldString"`
	NewString string     `json:"newString"`
	Content   *string    `json:"content"`
	Edits     []editPair `json:"edits"`
	PatchText string     `json:"patchText"`
	URL       string     `json:"url"`
	raw       string
	ok        bool
}

type editPair struct {
	OldString string `json:"oldString"`
	NewString string `json:"newString"`
}

func parseInput(raw string) toolInput {
	var in toolInput
	in.ok = json.Unmarshal([]byte(raw), &in) == nil
	in.raw = raw
	return in
}

// isEdit: a file edit (OpenCode often reports such tools as "other": the input tells).
func (in toolInput) isEdit(kind string) bool {
	if !in.ok {
		return kind == "edit" || strings.Contains(in.raw, `"oldString"`) || strings.Contains(in.raw, `"patchText"`) ||
			(strings.Contains(in.raw, `"filePath"`) && strings.Contains(in.raw, `"content"`))
	}
	return kind == "edit" || in.PatchText != "" ||
		(in.FilePath != "" && (in.OldString != "" || in.NewString != "" || in.Content != nil || len(in.Edits) > 0))
}

// fetched: a call that opened a web page (webfetch, or curl and the like on an address).
func fetched(s toolStep, in toolInput) bool {
	if s.Status != "completed" {
		return false
	}
	cmd := in.Command
	if !in.ok {
		cmd = in.raw
	}
	return s.Kind == "fetch" || strings.HasPrefix(in.URL, "http") || strings.HasPrefix(s.Title, "http://") ||
		strings.HasPrefix(s.Title, "https://") || fetchCmd.MatchString(cmd)
}

// research counts a call for the research gate (every call: waiting ones too).
func (p *progress) research(s toolStep) {
	if fetched(s, parseInput(s.Input)) {
		p.fetches++
	}
}

// observe takes a counted call into the turn's bookkeeping and says whether the turn is
// stalled, and how.
func (p *progress) observe(s toolStep) (stall, bool) {
	if p.outs == nil {
		p.outs, p.opened, p.ran, p.edits, p.written, p.subs =
			map[[32]byte]bool{}, map[string]bool{}, map[[32]byte]bool{}, map[[32]byte]bool{}, map[string][][32]byte{}, map[string]bool{}
	}
	p.quiet++
	in := parseInput(s.Input)
	moved, revert, edit := false, false, in.isEdit(s.Kind)
	switch {
	case s.Status != "completed":
	case edit:
		var undo bool
		revert, undo = p.edited(in)
		moved = !revert && !undo
	case strings.HasSuffix(s.Title, "send_message") || strings.HasSuffix(s.Title, "ask_user"):
		moved = true // telling someone where it stands is what a stalled agent should do
	case in.URL != "" || (s.Kind == "fetch" && in.Command == ""):
		moved = p.open("page\x00" + firstOf(in.URL, s.Title))
	case s.Kind == "read" || (in.ok && in.FilePath != ""):
		moved = p.open("file\x00" + firstOf(in.FilePath, s.Title))
	default:
		cmd := in.Command
		if !in.ok {
			cmd = in.raw
		}
		if cmd != "" && writes(cmd) {
			undo := false
			if strings.Contains(cmd, "sed") {
				for _, sub := range sedSubs(cmd) {
					old, nw, _ := strings.Cut(sub, "\x00")
					inverse := p.subs[nw+"\x00"+old]
					revert = revert || (inverse && p.subs[sub]) // made, undone, and made again
					undo = undo || inverse
					p.subs[sub] = true
				}
			}
			if h := hashOf(cmd); !p.ran[h] && !undo {
				p.ran[h], moved = true, true
			}
		}
	}
	p.reverted = revert
	if revert {
		p.reverts++
	}
	if moved {
		p.idle, p.reverts = 0, 0 // (back and forth counts only with nothing else changed in between)
	} else {
		p.idle++
	}
	if !moved && !edit { // (an edit's result is the same few words every time)
		h := hashOf(strings.TrimSpace(withoutNote(s.Output)))
		p.window = append(p.window, p.outs[h])
		p.outs[h] = true
		if n := len(p.window); n > progressWindow {
			p.window = p.window[n-progressWindow:]
		}
	}
	return p.stalled()
}

// edited records an edit. again: a change made earlier in the turn made once more (it was
// undone meanwhile, or it wouldn't apply), or a file written back to contents it had before;
// undo: an earlier change undone (the old and new text swapped), which alone is no harm.
func (p *progress) edited(in toolInput) (again, undo bool) {
	if !in.ok { // (clipped: only the same edit made again can be told)
		h := hashOf("raw", in.raw)
		again = p.edits[h]
		p.edits[h] = true
		return again, false
	}
	pairs := in.Edits
	if in.OldString != "" || in.NewString != "" {
		pairs = append(pairs, editPair{in.OldString, in.NewString})
	}
	for _, e := range pairs {
		if e.OldString == e.NewString {
			continue
		}
		fwd := hashOf(in.FilePath, e.OldString, e.NewString)
		again = again || p.edits[fwd]
		undo = undo || p.edits[hashOf(in.FilePath, e.NewString, e.OldString)]
		p.edits[fwd] = true
	}
	if in.Content != nil {
		h, before := hashOf(*in.Content), p.written[in.FilePath]
		for i, w := range before {
			if w == h && i < len(before)-1 { // (back to earlier contents, not the same write twice)
				again = true
			}
		}
		p.written[in.FilePath] = append(before, h)
	}
	if in.PatchText != "" {
		h := hashOf("patch", in.PatchText)
		again = again || p.edits[h]
		p.edits[h] = true
	}
	return again, undo && !again
}

// open records a file read or a page opened; true when it's new this turn.
func (p *progress) open(what string) bool {
	if p.opened[what] {
		return false
	}
	p.opened[what] = true
	return true
}

// stalled says whether the turn's latest calls add up to no progress.
func (p *progress) stalled() (stall, bool) {
	s := stall{idle: p.idle, quiet: p.quiet, reverts: p.reverts}
	for _, r := range p.window {
		if r {
			s.repeats++
		}
	}
	full := len(p.window) >= progressWindow
	share := float64(s.repeats) / progressWindow
	switch {
	case full && p.idle >= progressRepeatIdle && share >= progressRepeats:
		s.why = "repeats"
	case full && p.idle >= progressQuietIdle && p.quiet >= progressQuiet && share >= progressQuietRepeats:
		s.why = "quiet"
	case p.reverted && p.reverts >= progressReverts && p.idle >= progressRevertIdle: // (judged on the call that goes back)
		s.why = "reverts"
	default:
		return s, false
	}
	return s, true
}

// afresh starts the evidence over after a warning (from either guard): a stop needs new evidence.
func (p *progress) afresh() {
	p.window, p.quiet, p.reverts = nil, 0, 0
}

// what says what the watchdog saw, to the agent (you) or about it.
func (s stall) what(you bool) string {
	made, went := "it made", "it went back and forth on its edits"
	if you {
		made, went = "you've made", "you've gone back and forth on your edits"
	}
	var parts []string
	if s.why != "reverts" {
		parts = append(parts, fmt.Sprintf("%s %d tool calls without changing a file or reading a new one", made, s.idle))
	}
	if s.why == "repeats" || (s.why == "quiet" && s.repeats > 0) {
		parts = append(parts, fmt.Sprintf("%d of the last %d results were the same as earlier ones", s.repeats, progressWindow))
	}
	if s.why == "quiet" {
		parts = append(parts, fmt.Sprintf("the last %d came without a word of reasoning in between", s.quiet))
	}
	if s.why == "reverts" {
		parts = append(parts, fmt.Sprintf("%s: %d changes made again after they were undone", went, s.reverts))
	}
	if len(parts) == 1 {
		return parts[0]
	}
	return strings.Join(parts[:len(parts)-1], ", ") + ", and " + parts[len(parts)-1]
}

// stallWarning is the note a stalled agent gets with its next tool result.
func stallWarning(t *store.Thread, s stall) string {
	w := s.what(true)
	text := "[Switchboard] " + strings.ToUpper(w[:1]) + w[1:] + ". Stop and write down your current hypothesis and the one " +
		"check that would confirm or refute it, then make that check. If you're blocked, "
	if t.Kind == "sub" {
		text += "tell the agent that started you what blocks you (switchboard_send_message) instead of searching more"
	} else {
		text += "tell the user what blocks you, or ask them, instead of searching more"
	}
	return text + ". If this goes on, Switchboard will stop your turn."
}

// stepNote: a long turn is told so, once. It isn't a warning: nothing stops it but the limit.
func stepNote(t *store.Thread, counted int) string {
	text := fmt.Sprintf("[Switchboard] This turn has taken %d tool calls; Switchboard ends a turn at %d. If you're getting somewhere, "+
		"carry on, without widening the task. If not, write down where you stand and what you'd need, ", counted, maxStepsPerTurn)
	if t.Kind == "sub" {
		return text + "tell the agent that started you (switchboard_send_message), and end your turn."
	}
	return text + "tell the user, and end your turn."
}

// researchGate refuses, once a turn, a report or artifact written after web searches without
// a page opened: small models answer from the snippets (prices, figures, dates) and present
// them as facts. Saying so in the text lets it through at once.
func researchGate(rt *threadRT, content string) error {
	if rt == nil || strings.TrimSpace(content) == "" {
		return nil
	}
	rt.mu.Lock()
	defer rt.mu.Unlock()
	p := &rt.loop.prog
	if p.searches < researchSearches || p.fetches > 0 || p.gated {
		return nil
	}
	p.gated = true
	if low := strings.ToLower(content); strings.Contains(low, "unverified") {
		return nil
	}
	return fmt.Errorf("You searched %d times and opened no page. Open the sources for the facts you report (webfetch), "+
		"or say plainly in the report that they're unverified search snippets. Then call this again", p.searches)
}

// searched counts a web search for the research gate.
func (rt *threadRT) searched() {
	if rt == nil {
		return
	}
	rt.mu.Lock()
	rt.loop.prog.searches++
	rt.mu.Unlock()
}
