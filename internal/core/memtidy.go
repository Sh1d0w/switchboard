package core

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"log"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"time"

	"switchboard/internal/store"
)

// The memory tidy ("gardener"): a helper under the project's main chat, with a fixed task
// (prompts/memory-tidy.md), that merges duplicate entries, checks facts against the
// repositories, moves detail into notes and keeps MEMORY.md short. Rules (the user's
// decisions) are never dropped: doubts about one go to the user as a question. Every change
// goes through the memory tools, so it's a commit by the helper, and the whole tidy can be
// reverted at once (MemoryRevert).
//
// It starts on the project's timetable (weekly by default, or monthly, or never), on its own
// when MEMORY.md grows past tidyAutoSize or after tidyAutoWrites writes (at most once a
// day), and when the user asks. It runs on the project's housekeeping model (default: the
// project's model). When it reports, the main chat gets a memory_tidied line, and the helper
// is marked done (its container and files freed).

const (
	tidyBudget     = 6000             // bytes MEMORY.md is kept under
	tidyAutoSize   = 8000             // a MEMORY.md this big starts a tidy...
	tidyAutoWrites = 20               // ...as do this many writes since the last one
	tidyDebounce   = 24 * time.Hour   // automatic tidies: at most one a day
	tidyStale      = 12 * time.Hour   // a tidy not finished by then no longer blocks the next
	tidyRetryAfter = 10 * time.Minute // after an automatic start failed (too many helpers busy)

	tidyScheduleKey = "memory_tidy_schedule:" // + project: off | weekly | monthly ("": weekly)
	tidyModelKey    = "memory_tidy_model:"    // + project: model id ("": the project's default)
	tidyStateKey    = "memory_tidy:"          // + project: tidyState
	tidyRunKey      = "memory_tidy_run:"      // + chat: tidyRun (the chat is a memory tidy)
)

// when each timetable comes round (the server's local time)
var tidyCron = map[string]string{"weekly": "30 3 * * 0", "monthly": "30 3 1 * *"}

type tidyState struct {
	Since   int64  `json:"since,omitempty"`   // the timetable counts from here (first seen or changed)
	Ran     int64  `json:"ran,omitempty"`     // the last tidy started
	Checked int64  `json:"checked,omitempty"` // the timetable last came round (a tidy ran or wasn't needed)
	Writes  int    `json:"writes,omitempty"`  // memory writes since the last tidy started
	Head    string `json:"head,omitempty"`    // memory's commit when the last tidy finished
	Active  string `json:"active,omitempty"`  // the tidy at work
}

type tidyRun struct {
	Base     string `json:"base"`    // memory's commit when it started (or last reported)
	Started  int64  `json:"started"` // real time (not e.now): its questions are counted by their events
	Trigger  string `json:"trigger"`
	Reported bool   `json:"reported,omitempty"`
}

func (e *Engine) now() time.Time {
	if e.clock != nil {
		return e.clock()
	}
	return time.Now()
}

func (e *Engine) tidyState(projectID string) tidyState {
	var s tidyState
	_ = json.Unmarshal([]byte(e.st.Setting(tidyStateKey+projectID)), &s)
	return s
}

// updateTidyState changes a project's tidy state under its lock.
func (e *Engine) updateTidyState(projectID string, f func(*tidyState)) tidyState {
	l := e.lock("tidy:" + projectID)
	l.Lock()
	defer l.Unlock()
	s := e.tidyState(projectID)
	f(&s)
	b, _ := json.Marshal(s)
	_ = e.st.SetSetting(tidyStateKey+projectID, string(b))
	return s
}

func (e *Engine) tidyRunOf(threadID string) *tidyRun {
	raw := e.st.Setting(tidyRunKey + threadID)
	if raw == "" {
		return nil
	}
	var r tidyRun
	if json.Unmarshal([]byte(raw), &r) != nil {
		return nil
	}
	return &r
}

func (e *Engine) setTidyRun(threadID string, r *tidyRun) {
	b, _ := json.Marshal(r)
	_ = e.st.SetSetting(tidyRunKey+threadID, string(b))
}

// tidyInstructions are a memory tidy's role, added to its system prompt (agentcfg.go): it
// may be woken again later with only the answer to a question, its session gone.
func tidyInstructions() string {
	return strings.ReplaceAll(prompt("memory-tidy"), "{{BUDGET}}", strconv.Itoa(tidyBudget))
}

// isTidy: the chat is a memory tidy (only those may delete memory files).
func (e *Engine) isTidy(t *store.Thread) bool { return t.Kind == "sub" && e.tidyRunOf(t.ID) != nil }

// activeTidy is the project's tidy at work ("" when none).
func (e *Engine) activeTidy(projectID string, s tidyState) string {
	if s.Active == "" || e.now().Sub(time.UnixMilli(s.Ran)) > tidyStale {
		return ""
	}
	t, err := e.st.Thread(s.Active)
	if err != nil || t.DoneBy != "" || t.Status == "error" || t.Status == "stopped" {
		return "" // finished, or failed (it didn't start, was stopped, or its agent failed)
	}
	if n, _ := e.st.PendingMail(t.ID); n == 0 && !working(t) && !e.busy(t.ID) {
		return "" // no turn under way or to come (one that ended unseen: a restart)
	}
	return t.ID
}

// ---------- settings ----------

// TidySettings is a project's memory tidy, as the app shows it.
type TidySettings struct {
	Schedule string `json:"schedule"` // off | weekly | monthly
	Model    string `json:"model"`    // "": the project's default model
	LastRun  int64  `json:"last_run,omitempty"`
	NextRun  int64  `json:"next_run,omitempty"`
	Writes   int    `json:"writes"` // since the last tidy
	Running  string `json:"running,omitempty"`
}

func (e *Engine) tidySchedule(projectID string) string {
	if s := e.st.Setting(tidyScheduleKey + projectID); s != "" {
		return s
	}
	return "weekly"
}

func (e *Engine) MemoryTidySettings(projectID string) (TidySettings, error) {
	if _, err := e.st.Project(projectID); err != nil {
		return TidySettings{}, err
	}
	s := e.tidyState(projectID)
	out := TidySettings{Schedule: e.tidySchedule(projectID), Model: e.st.Setting(tidyModelKey + projectID),
		LastRun: s.Ran, Writes: s.Writes, Running: e.activeTidy(projectID, s)}
	if spec, ok := tidyCron[out.Schedule]; ok {
		c, _ := parseCron(spec)
		from := max(s.Since, s.Ran, s.Checked)
		if from == 0 {
			from = e.now().UnixMilli()
		}
		out.NextRun = c.next(time.UnixMilli(from)).UnixMilli()
	}
	return out, nil
}

// SetMemoryTidySettings sets a project's timetable (off, weekly, monthly) and housekeeping
// model ("" for the project's default).
func (e *Engine) SetMemoryTidySettings(projectID, schedule, model string) error {
	if _, err := e.st.Project(projectID); err != nil {
		return err
	}
	if _, ok := tidyCron[schedule]; !ok && schedule != "off" {
		return fmt.Errorf("the memory tidy runs weekly, monthly or off, not %q", schedule)
	}
	if model != "" {
		if _, err := e.st.Model(model); err != nil {
			return fmt.Errorf("unknown model %q", model)
		}
	}
	if schedule != e.tidySchedule(projectID) {
		e.updateTidyState(projectID, func(s *tidyState) { s.Since = e.now().UnixMilli() })
	}
	if err := e.st.SetSetting(tidyScheduleKey+projectID, schedule); err != nil {
		return err
	}
	return e.st.SetSetting(tidyModelKey+projectID, model)
}

// tidyModel is the model a project's tidy runs on: its housekeeping model, or its default
// model ("" when neither can run an agent).
func (e *Engine) tidyModel(p *store.Project) string {
	for _, id := range []string{e.st.Setting(tidyModelKey + p.ID), p.DefaultModel} {
		if id == "" {
			continue
		}
		m, err := e.st.Model(id)
		if err != nil {
			continue
		}
		if _, err := e.st.Provider(m.ProviderID); err != nil || (m.Caps.Tools != nil && !*m.Caps.Tools) {
			continue
		}
		return id
	}
	return ""
}

// ---------- starting ----------

// ErrNoTidyModel: the project has no model a tidy could run on.
var ErrNoTidyModel = errors.New("the project has no model to tidy its memory with: pick a default or housekeeping model in its settings")

// StartMemoryTidy starts a project's memory tidy now. trigger says why (manual, schedule,
// size, writes); only one runs at a time.
func (e *Engine) StartMemoryTidy(projectID, trigger string) (*store.Thread, error) {
	p, err := e.st.Project(projectID)
	if err != nil {
		return nil, err
	}
	model := e.tidyModel(p)
	if model == "" {
		return nil, ErrNoTidyModel
	}
	l := e.lock("tidy-start:" + projectID)
	l.Lock()
	defer l.Unlock()
	if id := e.activeTidy(projectID, e.tidyState(projectID)); id != "" {
		return nil, fmt.Errorf("a memory tidy is already running (%s)", id)
	}
	if err := e.ensureMemory(projectID); err != nil {
		return nil, err
	}
	base, err := git(e.memoryDir(projectID), "rev-parse", "HEAD")
	if err != nil {
		return nil, err
	}
	main, err := e.MainThread(projectID)
	if err != nil {
		return nil, err
	}
	mem, _ := e.MemoryRead(projectID, indexFile)
	why := map[string]string{
		"manual":   "the user asked for it",
		"schedule": "it's the project's regular tidy",
		"size":     "MEMORY.md has grown past " + strconv.Itoa(tidyAutoSize) + " bytes",
		"writes":   "memory was changed " + strconv.Itoa(tidyAutoWrites) + " times since the last tidy",
	}[trigger]
	// the instructions are in its system prompt (tidyInstructions), so they survive restarts
	task := fmt.Sprintf("Tidy the project's memory now: %s. Today is %s; MEMORY.md is %d bytes (keep it under %d). "+
		"Follow \"You are this project's memory tidy\" in your instructions: read all memory, merge duplicates, check the "+
		"facts against /work, ask before changing any rule, change memory only, and end with switchboard_report whose last line is "+
		"\"Tidy: merged N, removed N, moved N, questions N\".", why, e.now().Format("2006-01-02"), len(mem), tidyBudget)
	child, err := e.spawn(main, "memory", task, model, store.Grant{})
	if err != nil {
		return nil, err
	}
	now := e.now()
	e.setTidyRun(child.ID, &tidyRun{Base: base, Started: time.Now().UnixMilli(), Trigger: trigger})
	if ok, _ := e.st.SetTitleIf(child.ID, child.Title, "Memory tidy · "+now.Format("Jan 2")); ok {
		if cur, err := e.st.Thread(child.ID); err == nil {
			child = cur
			e.Emit(cur.ProjectID, cur.ID, "thread", cur, false)
		}
	}
	e.updateTidyState(projectID, func(s *tidyState) {
		s.Ran, s.Writes, s.Active = now.UnixMilli(), 0, child.ID
		if s.Since == 0 {
			s.Since = s.Ran
		}
	})
	e.tidyRetry.Delete(projectID)
	return child, nil
}

// autoTidy starts a tidy that wasn't asked for, quietly: nothing happens without a model,
// while one runs, within a day of the last, or (for a while) after a failed start.
func (e *Engine) autoTidy(projectID, trigger string) {
	if v, ok := e.tidyRetry.Load(projectID); ok && e.now().Before(v.(time.Time)) {
		return
	}
	s := e.tidyState(projectID)
	if e.activeTidy(projectID, s) != "" || (s.Ran > 0 && e.now().Sub(time.UnixMilli(s.Ran)) < tidyDebounce) {
		return
	}
	if _, err := e.StartMemoryTidy(projectID, trigger); err != nil {
		e.tidyRetry.Store(projectID, e.now().Add(tidyRetryAfter))
		if !errors.Is(err, ErrNoTidyModel) && !errors.Is(err, store.ErrNotFound) {
			log.Printf("memory tidy of %s (%s): %v", projectID, trigger, err)
		}
	}
}

// memoryWritten counts a memory write (called under the memory lock) and starts a tidy
// when memory has grown or changed a lot. The tidy's own writes don't count.
func (e *Engine) memoryWritten(projectID, threadID string) {
	if threadID != "" && e.tidyRunOf(threadID) != nil {
		return
	}
	s := e.updateTidyState(projectID, func(s *tidyState) { s.Writes++ })
	trigger := ""
	if fi, err := os.Stat(filepath.Join(e.memoryDir(projectID), indexFile)); err == nil && fi.Size() > tidyAutoSize {
		trigger = "size"
	} else if s.Writes >= tidyAutoWrites {
		trigger = "writes"
	}
	if trigger != "" && (s.Ran == 0 || e.now().Sub(time.UnixMilli(s.Ran)) >= tidyDebounce) { // (checked again there)
		go e.autoTidy(projectID, trigger)
	}
}

// RunMemoryTidies starts each project's memory tidy when its timetable comes round, until
// ctx ends (its own sweep: independent of the user's scheduled runs).
func (e *Engine) RunMemoryTidies(ctx context.Context) {
	tick := time.NewTicker(time.Minute)
	defer tick.Stop()
	for {
		e.tidySchedules()
		select {
		case <-ctx.Done():
			return
		case <-tick.C:
		}
	}
}

// tidySchedules starts the tidies whose timetable came round (RunMemoryTidies). One that
// isn't needed (memory unchanged since the last tidy, or empty) is skipped.
func (e *Engine) tidySchedules() {
	ps, err := e.st.Projects()
	if err != nil {
		return
	}
	now := e.now()
	for _, p := range ps {
		spec, ok := tidyCron[e.tidySchedule(p.ID)]
		if !ok {
			continue
		}
		s := e.tidyState(p.ID)
		if s.Since == 0 { // first seen (a new project, or one from before): count from now
			e.updateTidyState(p.ID, func(s *tidyState) {
				if s.Since == 0 {
					s.Since = now.UnixMilli()
				}
			})
			continue
		}
		c, _ := parseCron(spec)
		if due := c.next(time.UnixMilli(max(s.Since, s.Ran, s.Checked))); due.IsZero() || due.After(now) {
			continue
		}
		if !e.memoryNeedsTidy(p.ID, s) {
			e.updateTidyState(p.ID, func(s *tidyState) { s.Checked = now.UnixMilli() })
			continue
		}
		if v, ok := e.tidyRetry.Load(p.ID); ok && now.Before(v.(time.Time)) {
			continue
		}
		if _, err := e.StartMemoryTidy(p.ID, "schedule"); err != nil {
			if errors.Is(err, ErrNoTidyModel) { // nothing to run it on: skipped until next time
				e.updateTidyState(p.ID, func(s *tidyState) { s.Checked = now.UnixMilli() })
				continue
			}
			e.tidyRetry.Store(p.ID, now.Add(tidyRetryAfter))
			log.Printf("memory tidy of %s (schedule): %v", p.ID, err)
		}
	}
}

// memoryNeedsTidy: memory holds entries, and changed since the last tidy (none at work).
func (e *Engine) memoryNeedsTidy(projectID string, s tidyState) bool {
	if e.activeTidy(projectID, s) != "" || (s.Ran > 0 && e.now().Sub(time.UnixMilli(s.Ran)) < tidyDebounce) {
		return false
	}
	files, err := e.MemoryList(projectID)
	if err != nil {
		return false
	}
	mem, _ := e.MemoryRead(projectID, indexFile)
	if len(files) <= 1 && len(entryLines(mem)) == 0 {
		return false
	}
	head, err := git(e.memoryDir(projectID), "rev-parse", "HEAD")
	return err == nil && head != s.Head
}

// ---------- finishing ----------

// TidyResult is what a tidy did, as its memory_tidied line shows it. Counts the report
// doesn't give are -1.
type TidyResult struct {
	Child     string   `json:"child"`
	Merged    int      `json:"merged"`
	Removed   int      `json:"removed"`
	Moved     int      `json:"moved"`
	Questions int      `json:"questions"`
	Changes   int      `json:"changes"` // memory commits it made
	Commits   []string `json:"commits"` // newest first
	Before    string   `json:"before"`
	After     string   `json:"after"`
	Summary   string   `json:"summary,omitempty"`
}

var tidyCount = map[string]*regexp.Regexp{
	"merged":  regexp.MustCompile(`(?i)\bmerged\W{0,3}(\d+)`),
	"removed": regexp.MustCompile(`(?i)\bremoved\W{0,3}(\d+)`),
	"moved":   regexp.MustCompile(`(?i)\bmoved\W{0,3}(\d+)`),
}

// tidyCounts reads the report's last "Tidy: merged N, removed N, moved N, questions N"
// line (or, failing that, the same words anywhere in it). Questions are counted, not read.
func tidyCounts(report string) map[string]int {
	text := report
	lines := strings.Split(strings.TrimSpace(report), "\n")
	for i := len(lines) - 1; i >= 0; i-- {
		if strings.HasPrefix(strings.ToLower(strings.TrimLeft(lines[i], "*_ ")), "tidy:") {
			text = lines[i]
			break
		}
	}
	out := map[string]int{}
	for k, re := range tidyCount {
		out[k] = -1
		if m := re.FindStringSubmatch(text); m != nil {
			out[k], _ = strconv.Atoi(m[1])
		}
	}
	return out
}

// tidyReported handles a tidy's report: instead of mail that would start a turn of the
// main chat's agent, the main chat gets a memory_tidied line, and the tidy is marked done.
// false: t isn't a tidy.
func (e *Engine) tidyReported(ctx context.Context, t *store.Thread, report string) bool {
	if !e.isTidy(t) {
		return false
	}
	e.finishTidy(t, report, false)
	e.setStatus(t, "done")
	// by itself, with its workspace's leftovers discarded: a tidy changes memory, never code
	// (whatever its checks left in /work, such as build output, is of no use)
	if _, err := e.MarkDone(ctx, t.ID, t.ID, true); err != nil {
		log.Printf("memory tidy %s: marking it done: %v", t.ID, err)
	}
	return true
}

// tidyTurnEnded finishes a tidy whose turn ended without a report (a model that forgot it),
// or that changed memory again after reporting (acting on the user's answer). stop is the
// turn's stop reason: one that failed or was cancelled shows what it changed, if anything,
// and stays (to be looked at), without counting as a tidy.
func (e *Engine) tidyTurnEnded(id, stop string) {
	t, err := e.st.Thread(id)
	if err != nil || !e.isTidy(t) || e.busy(id) || t.DoneBy != "" || doneRequestOf(t) != nil {
		return // (reported: already being marked done)
	}
	if n, _ := e.st.PendingMail(id); n > 0 {
		return // more to do: it starts another turn
	}
	failed := stop != "" && stop != "end_turn"
	if !e.finishTidy(t, "", failed) || failed {
		return
	}
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Minute)
	defer cancel()
	if _, err := e.MarkDone(ctx, id, id, true); err != nil {
		log.Printf("memory tidy %s: marking it done: %v", id, err)
	}
}

// tidyCommits are the memory commits a chat made since base, newest first.
func (e *Engine) tidyCommits(projectID, threadID, base string) []string {
	if !ValidSHA(base) || !validChatID(threadID) {
		return nil
	}
	out, err := git(e.memoryDir(projectID), "log", "--format=%H", "--fixed-strings", "--author=<agent-"+threadID+"@switchboard.local>", base+"..HEAD")
	if err != nil || out == "" {
		return nil
	}
	return strings.Fields(out)
}

var chatIDRe = regexp.MustCompile(`^[A-Za-z0-9_-]{1,64}$`)

func validChatID(id string) bool { return chatIDRe.MatchString(id) }

// finishTidy tells the main chat what a tidy did since it started or last reported, and
// whether it's still at work no more. A later round that changed nothing (the user kept a
// rule), and a failed turn that changed nothing, add no line. false: nothing to finish.
func (e *Engine) finishTidy(t *store.Thread, report string, failed bool) bool {
	l := e.lock("tidy-finish:" + t.ID)
	l.Lock()
	defer l.Unlock()
	r := e.tidyRunOf(t.ID)
	if r == nil {
		return false
	}
	head, _ := git(e.memoryDir(t.ProjectID), "rev-parse", "HEAD")
	commits := e.tidyCommits(t.ProjectID, t.ID, r.Base)
	questions := 0 // what it asked the user, counted (not as the report says)
	if evs, err := e.st.RecentEvents(t.ID, []string{"question"}, 100); err == nil {
		for _, ev := range evs {
			if ev.TS >= r.Started {
				questions++
			}
		}
	}
	quiet := len(commits) == 0 && questions == 0 && (failed || r.Reported)
	base := r.Base
	r.Base, r.Reported, r.Started = head, r.Reported || !failed, time.Now().UnixMilli() // (events carry real time)
	e.setTidyRun(t.ID, r)
	e.updateTidyState(t.ProjectID, func(s *tidyState) {
		if s.Active == t.ID {
			s.Active = ""
		}
		if !failed { // (a failed tidy doesn't stand for one: the next comes as due)
			s.Head = head
		}
	})
	if quiet || t.ParentID == "" {
		return true
	}
	counts := tidyCounts(report)
	res := TidyResult{Child: t.ID, Merged: counts["merged"], Removed: counts["removed"], Moved: counts["moved"], Questions: questions,
		Changes: len(commits), Commits: commits, Before: base, After: head, Summary: clip(strings.TrimSpace(report), 4000)}
	if res.Commits == nil {
		res.Commits = []string{}
	}
	e.Emit(t.ProjectID, t.ParentID, "memory_tidied", res, false)
	return true
}

// ---------- revert ----------

// MemoryRevert undoes memory commits (a tidy's, newest first) with one new commit, keeping
// whatever else changed memory since. If a later change touched the same lines, nothing
// is reverted and the error says so.
func (e *Engine) MemoryRevert(projectID string, commits []string) (string, error) {
	if len(commits) == 0 {
		return "", fmt.Errorf("nothing to revert")
	}
	if len(commits) > 500 {
		return "", fmt.Errorf("too many commits")
	}
	for _, c := range commits {
		if !ValidSHA(c) {
			return "", fmt.Errorf("%q isn't a commit", cut(c, 50))
		}
	}
	if _, err := e.st.Project(projectID); err != nil {
		return "", err
	}
	l := e.lock("memory:" + projectID)
	l.Lock()
	defer l.Unlock()
	if err := e.ensureMemory(projectID); err != nil {
		return "", err
	}
	d := e.memoryDir(projectID)
	before, err := git(d, "rev-parse", "HEAD")
	if err != nil {
		return "", err
	}
	for _, c := range commits {
		if _, err := git(d, "merge-base", "--is-ancestor", c, "HEAD"); err != nil {
			return "", fmt.Errorf("%s isn't in this project's memory history", cut(c, 12))
		}
		if _, err := git(d, "rev-parse", "--verify", "-q", c+"^"); err != nil {
			return "", fmt.Errorf("%s started the memory: it can't be reverted", cut(c, 12))
		}
	}
	// newest first, whatever order they came in
	if sorted, err := git(d, append([]string{"rev-list", "--no-walk=sorted"}, commits...)...); err == nil && len(strings.Fields(sorted)) == len(commits) {
		commits = strings.Fields(sorted)
	}
	if _, err := git(d, append([]string{"revert", "--no-commit", "--no-edit"}, commits...)...); err != nil {
		_, _ = git(d, "revert", "--abort")
		_, _ = git(d, "reset", "-q", "--hard", before) // (the memory directory is the host's alone)
		return "", fmt.Errorf("memory changed in the same places since; revert by hand (the memory view's editor)")
	}
	msg := fmt.Sprintf("Revert %d memory change(s)", len(commits))
	after := before
	if _, err := git(d, "diff", "--cached", "--quiet"); err == nil { // nothing left to undo: done already
		_, _ = git(d, "reset", "-q", "--hard", before)
	} else {
		if _, err := git(d, "commit", "-q", "-m", msg, "--author", memAuthor("")); err != nil {
			_, _ = git(d, "reset", "-q", "--hard", before)
			return "", err
		}
		after, _ = git(d, "rev-parse", "HEAD")
		if changed, err := git(d, "diff", "-z", "--name-only", before, after); err == nil {
			for _, f := range strings.Split(changed, "\x00") {
				if f != "" {
					e.indexMemoryFile(projectID, f)
				}
			}
		}
		e.memoryChanged(projectID)
		e.Emit(projectID, "", "memory_write", map[string]string{"path": indexFile, "reason": msg, "by": "user"}, false)
	}
	// what was undone isn't done again by the next tidy (unless memory changes meanwhile)
	e.updateTidyState(projectID, func(s *tidyState) { s.Head = after })
	payload := map[string]any{"commits": commits, "commit": after}
	if main, err := e.mainThreadIfAny(projectID); err == nil {
		e.Emit(projectID, main.ID, "memory_reverted", payload, false)
	} else {
		e.Emit(projectID, "", "memory_reverted", payload, false)
	}
	return after, nil
}

// mainThreadIfAny is the project's main chat, without making one.
func (e *Engine) mainThreadIfAny(projectID string) (*store.Thread, error) {
	threads, err := e.st.Threads(projectID)
	if err != nil {
		return nil, err
	}
	for i := range threads {
		if threads[i].Kind == "orchestrator" && threads[i].ParentID == "" {
			return &threads[i], nil
		}
	}
	return nil, store.ErrNotFound
}
