package core

import (
	"encoding/json"
	"fmt"
	"log"
	"path"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"unicode/utf8"

	"switchboard/internal/store"
)

// Code review on a chat's diff: the user comments on lines in the Changes panel, collects
// comments into a review (or sends one at once), and the review reaches the chat's agent as
// one message in the user's own words. The agent answers each comment with review_reply;
// the user can resolve, reopen and reply in a comment's thread. Comments follow their code
// when the branch moves, or become outdated when it's gone.

const (
	maxReviewBody     = 16 << 10 // a comment, reply or a review's overall message
	maxReviewComments = 50       // per review, and drafts per chat
	maxReviewPath     = 512
	maxReviewSnippet  = 8 << 10
	maxReviewSpan     = 500 // lines one comment covers
	maxReviewLine     = 10_000_000
	reviewNearby      = 80 // how far (lines) a comment's code may move and still be followed
)

// ReviewInput is a new comment, as the app sends it.
type ReviewInput struct {
	Repo      string `json:"repo"`
	Path      string `json:"path"`
	Side      string `json:"side"` // new | old
	LineStart int    `json:"line_start"`
	LineEnd   int    `json:"line_end"`
	Commit    string `json:"commit"`
	Snippet   string `json:"snippet"`
	Body      string `json:"body"`
}

// checkReviewText bounds a body the user wrote.
func checkReviewText(what, s string, required bool) error {
	if required && strings.TrimSpace(s) == "" {
		return fmt.Errorf("the %s is empty", what)
	}
	if len(s) > maxReviewBody {
		return fmt.Errorf("the %s is too long (max %d KB)", what, maxReviewBody>>10)
	}
	if !utf8.ValidString(s) {
		return fmt.Errorf("the %s isn't valid text", what)
	}
	return nil
}

func (e *Engine) checkReviewInput(p *store.Project, in ReviewInput) error {
	known := false
	for _, r := range ProjectRepos(p) {
		known = known || r.Name == in.Repo
	}
	if !known {
		return fmt.Errorf("no repository %q in this project", in.Repo)
	}
	if in.Path == "" || len(in.Path) > maxReviewPath || !utf8.ValidString(in.Path) || strings.ContainsFunc(in.Path, isControl) ||
		strings.HasPrefix(in.Path, "/") {
		return fmt.Errorf("invalid file path (at most %d characters)", maxReviewPath)
	}
	if in.Side != "new" && in.Side != "old" {
		return fmt.Errorf("side is new or old")
	}
	if in.LineStart < 1 || in.LineEnd < in.LineStart || in.LineEnd > maxReviewLine {
		return fmt.Errorf("invalid line range %d-%d", in.LineStart, in.LineEnd)
	}
	if in.LineEnd-in.LineStart >= maxReviewSpan {
		return fmt.Errorf("a comment covers at most %d lines", maxReviewSpan)
	}
	if !shaRe.MatchString(in.Commit) {
		return fmt.Errorf("invalid commit")
	}
	if len(in.Snippet) > maxReviewSnippet || !utf8.ValidString(in.Snippet) {
		return fmt.Errorf("the code excerpt is too long (max %d KB)", maxReviewSnippet>>10)
	}
	return checkReviewText("comment", in.Body, true)
}

func isControl(r rune) bool { return r < 0x20 || r == 0x7f || (r >= 0x80 && r < 0xa0) }

func (in ReviewInput) comment(threadID, state string) *store.ReviewComment {
	return &store.ReviewComment{ThreadID: threadID, Repo: in.Repo, Path: in.Path, Side: in.Side, LineStart: in.LineStart,
		LineEnd: in.LineEnd, Commit: in.Commit, Snippet: in.Snippet, Body: in.Body, State: state}
}

// reviewThread is the chat, its project, and a check that it can be reviewed.
func (e *Engine) reviewThread(threadID string) (*store.Thread, *store.Project, error) {
	t, err := e.st.Thread(threadID)
	if err != nil {
		return nil, nil, err
	}
	p, err := e.st.Project(t.ProjectID)
	if err != nil {
		return nil, nil, err
	}
	return t, p, nil
}

// ReviewComments lists a chat's review comments (drafts too), each with its replies.
func (e *Engine) ReviewComments(threadID string) ([]store.ReviewComment, error) {
	if _, err := e.st.Thread(threadID); err != nil {
		return nil, err
	}
	cs, err := e.st.ReviewComments(threadID)
	if cs == nil {
		cs = []store.ReviewComment{}
	}
	return cs, err
}

// AddReviewDraft saves a comment for the review being written.
func (e *Engine) AddReviewDraft(threadID string, in ReviewInput) (*store.ReviewComment, error) {
	t, p, err := e.reviewThread(threadID)
	if err != nil {
		return nil, err
	}
	if err := e.checkReviewInput(p, in); err != nil {
		return nil, err
	}
	if n, err := e.st.CountReviewDrafts(t.ID); err != nil {
		return nil, err
	} else if n >= maxReviewComments {
		return nil, fmt.Errorf("a review has at most %d comments: send this one first", maxReviewComments)
	}
	c := in.comment(t.ID, store.ReviewDraft)
	if err := e.st.PutReviewComments([]*store.ReviewComment{c}); err != nil {
		return nil, err
	}
	e.Emit(t.ProjectID, t.ID, "review_changed", map[string]string{"comment": c.ID}, true)
	return c, nil
}

// reviewComment is one of the chat's comments (a comment id from another chat is unknown).
func (e *Engine) reviewComment(threadID, id string) (*store.ReviewComment, error) {
	c, err := e.st.ReviewComment(id)
	if err != nil {
		return nil, err
	}
	if c.ThreadID != threadID {
		return nil, store.ErrNotFound
	}
	return c, nil
}

// EditReviewDraft changes an unsent comment's text.
func (e *Engine) EditReviewDraft(threadID, id, body string) error {
	if _, err := e.reviewComment(threadID, id); err != nil {
		return err
	}
	if err := checkReviewText("comment", body, true); err != nil {
		return err
	}
	return e.st.SetReviewDraftBody(id, body)
}

// DeleteReviewDraft deletes an unsent comment; DiscardReview all of them.
func (e *Engine) DeleteReviewDraft(threadID, id string) error {
	c, err := e.reviewComment(threadID, id)
	if err != nil {
		return err
	}
	if c.State != store.ReviewDraft {
		return fmt.Errorf("only a comment not sent yet can be deleted")
	}
	return e.st.DeleteReviewDraft(id)
}

func (e *Engine) DiscardReview(threadID string) (int, error) {
	if _, err := e.st.Thread(threadID); err != nil {
		return 0, err
	}
	return e.st.DeleteReviewDrafts(threadID)
}

// SetReviewState resolves or reopens a sent comment (the agent isn't told).
func (e *Engine) SetReviewState(threadID, id, state string) error {
	if state != store.ReviewResolved && state != store.ReviewOpen {
		return fmt.Errorf("state is resolved or open")
	}
	c, err := e.reviewComment(threadID, id)
	if err != nil {
		return err
	}
	if c.State == store.ReviewDraft {
		return fmt.Errorf("that comment hasn't been sent yet")
	}
	if err := e.st.SetReviewState(id, state); err != nil {
		return err
	}
	t, _ := e.st.Thread(threadID)
	e.Emit(t.ProjectID, t.ID, "review_changed", map[string]string{"comment": id, "state": state}, true)
	return nil
}

// SendReview sends the chat's agent a review: the comments given (sent at once) and, with
// drafts, every comment saved for the review. It is one message in the user's own words,
// with the permission the user gave it.
func (e *Engine) SendReview(threadID, body string, grant store.Grant, inline []ReviewInput, drafts bool) (string, []store.ReviewComment, error) {
	t, p, err := e.reviewThread(threadID)
	if err != nil {
		return "", nil, err
	}
	if err := checkReviewText("review message", body, false); err != nil {
		return "", nil, err
	}
	for _, in := range inline {
		if err := e.checkReviewInput(p, in); err != nil {
			return "", nil, err
		}
	}
	n := len(inline)
	if drafts {
		d, err := e.st.CountReviewDrafts(t.ID)
		if err != nil {
			return "", nil, err
		}
		n += d
	}
	if n == 0 {
		return "", nil, fmt.Errorf("a review needs at least one comment")
	}
	if n > maxReviewComments {
		return "", nil, fmt.Errorf("a review has at most %d comments", maxReviewComments)
	}
	reviewID := store.NewID("rv_")
	var sent []string
	if drafts {
		if sent, err = e.st.SendReviewDrafts(t.ID, reviewID); err != nil {
			return "", nil, err
		}
	}
	news := make([]*store.ReviewComment, len(inline))
	for i, in := range inline {
		news[i] = in.comment(t.ID, store.ReviewOpen)
		news[i].ReviewID = reviewID
	}
	if err := e.st.PutReviewComments(news); err != nil {
		_ = e.st.UnsendReview(t.ID, reviewID, sent)
		return "", nil, err
	}
	all, err := e.st.ReviewComments(t.ID)
	if err != nil {
		return "", nil, err
	}
	var cs []store.ReviewComment
	for _, c := range all {
		if c.ReviewID == reviewID {
			cs = append(cs, c)
		}
	}
	if len(cs) == 0 { // the drafts went meanwhile (discarded elsewhere)
		_ = e.st.UnsendReview(t.ID, reviewID, sent)
		return "", nil, fmt.Errorf("a review needs at least one comment")
	}
	card := make([]map[string]any, len(cs))
	for i, c := range cs {
		card[i] = map[string]any{"id": c.ID, "repo": c.Repo, "path": c.Path, "side": c.Side, "line_start": c.LineStart,
			"line_end": c.LineEnd, "body": c.Body, "snippet": excerpt(c.Snippet, 4)}
	}
	payload := map[string]any{"text": body, "grant": grant, "review": map[string]any{"id": reviewID, "comments": card}}
	if err := e.deliverUser(t, formatReview(t, body, cs), grant, payload); err != nil {
		_ = e.st.UnsendReview(t.ID, reviewID, sent)
		return "", nil, err
	}
	e.relaySummary(t, reviewSummary(e.agentLabel(t.ID), len(cs), reviewFiles(cs)))
	return reviewID, cs, nil
}

// ReplyToReviewComment adds the user's reply to a comment's thread and sends it to the
// agent, which answers on the comment again.
func (e *Engine) ReplyToReviewComment(threadID, id, body string, grant store.Grant) (*store.ReviewReply, error) {
	t, _, err := e.reviewThread(threadID)
	if err != nil {
		return nil, err
	}
	c, err := e.reviewComment(t.ID, id)
	if err != nil {
		return nil, err
	}
	if err := checkReviewText("reply", body, true); err != nil {
		return nil, err
	}
	r := &store.ReviewReply{CommentID: c.ID, Author: "user", Body: body}
	if err := e.st.AddReviewReply(r, store.ReviewOpen); err != nil {
		return nil, err
	}
	payload := map[string]any{"text": body, "grant": grant, "reply_to": map[string]any{"comment": c.ID, "repo": c.Repo, "path": c.Path,
		"side": c.Side, "line_start": c.LineStart, "line_end": c.LineEnd}}
	if err := e.deliverUser(t, formatReviewReply(c, body), grant, payload); err != nil {
		return nil, err
	}
	e.relaySummary(t, fmt.Sprintf("[Switchboard] The user replied on a review comment in the chat of your helper %s (on %s). That helper has the reply and is handling it; nothing to do unless it affects other work.",
		e.agentLabel(t.ID), cleanPath(c.Path)))
	return r, nil
}

// deliverUser sends the user's words to a chat the way PostUserMessage does: shown in the
// transcript (payload), queued as the user's own mail with their permission, and the chat
// woken. text is what the agent reads.
func (e *Engine) deliverUser(t *store.Thread, text string, grant store.Grant, payload map[string]any) error {
	e.Emit(t.ProjectID, t.ID, "user_message", payload, false)
	if err := e.st.PutMail(&store.Mail{ThreadID: t.ID, FromThread: "user", Kind: "user", Body: text, Grant: grant}); err != nil {
		return err
	}
	if t.Status == "stopped" || t.Status == "done" || t.Status == "error" {
		e.setStatus(t, "idle")
	}
	_ = e.SetArchived(t.ID, false)
	e.wake(t.ID)
	return nil
}

// relaySummary tells the project's coordinator, in one line, what the user did in a
// helper's chat (relayToCoordinator for things whose detail is the helper's: a review).
func (e *Engine) relaySummary(t *store.Thread, summary string) {
	if t.ParentID == "" {
		return
	}
	threads, err := e.st.Threads(t.ProjectID)
	if err != nil {
		return
	}
	for _, c := range threads {
		if c.Kind != "orchestrator" || c.ParentID != "" || c.ID == t.ID {
			continue
		}
		if err := e.st.PutMail(&store.Mail{ThreadID: c.ID, FromThread: t.ID, Kind: "system", Body: summary}); err != nil {
			log.Printf("relay to coordinator %s: %v", c.ID, err)
			return
		}
		e.Emit(t.ProjectID, t.ID, "relayed", map[string]string{"to": c.ID}, false)
		if c.Status == "stopped" || c.Status == "done" || c.Status == "error" {
			e.setStatus(&c, "idle")
		}
		e.wake(c.ID)
		return
	}
}

func reviewSummary(helper string, n int, files []string) string {
	what, them := "1 review comment", "it"
	if n != 1 {
		what, them = fmt.Sprintf("%d review comments", n), "them"
	}
	return fmt.Sprintf("[Switchboard] The user sent %s to your helper %s on %s. That helper has %s and is addressing %s; nothing to do unless it affects other work.",
		what, helper, strings.Join(files, ", "), them, them)
}

// reviewFiles names the files a review is on (a few; then how many more).
func reviewFiles(cs []store.ReviewComment) []string {
	var files []string
	for _, c := range cs {
		if p := cleanPath(c.Path); !slices.Contains(files, p) {
			files = append(files, p)
		}
	}
	if len(files) > 5 {
		files = append(files[:5], fmt.Sprintf("%d more files", len(files)-5))
	}
	return files
}

// cleanPath is a path as it is quoted to agents: one line, no backticks, bounded.
func cleanPath(p string) string {
	p = strings.Map(func(r rune) rune {
		if isControl(r) || r == '`' {
			return '_'
		}
		return r
	}, p)
	if len(p) > 200 {
		p = "…" + strings.ToValidUTF8(p[len(p)-200:], "")
	}
	return "`" + p + "`"
}

func lineRef(c *store.ReviewComment) string {
	ref := fmt.Sprintf("line %d", c.LineStart)
	if c.LineEnd > c.LineStart {
		ref = fmt.Sprintf("lines %d-%d", c.LineStart, c.LineEnd)
	}
	if c.Side == "old" {
		ref += " of the base (removed by your changes)"
	}
	return ref
}

// excerpt is the first lines of a snippet, each cut short, without control characters.
func excerpt(snippet string, maxLines int) string {
	lines := strings.Split(strings.TrimRight(snippet, "\n"), "\n")
	more := len(lines) - maxLines
	if more > 0 {
		lines = lines[:maxLines]
	}
	for i, l := range lines {
		l = strings.Map(func(r rune) rune {
			if isControl(r) && r != '\t' {
				return -1
			}
			return r
		}, l)
		if utf8.RuneCountInString(l) > 160 {
			l = string([]rune(l)[:160]) + "…"
		}
		lines[i] = l
	}
	if more > 0 {
		lines = append(lines, fmt.Sprintf("… (%d more lines)", more))
	}
	return strings.Join(lines, "\n")
}

var backticksRe = regexp.MustCompile("`+")

// fence quotes code in a Markdown block no backticks inside it can close.
func fence(code, lang string) string {
	n := 3
	for _, run := range backticksRe.FindAllString(code, -1) {
		n = max(n, len(run)+1)
	}
	f := strings.Repeat("`", n)
	return f + lang + "\n" + code + "\n" + f
}

var fenceLangs = map[string]string{".go": "go", ".ts": "ts", ".tsx": "tsx", ".js": "js", ".jsx": "jsx", ".py": "python", ".rs": "rust",
	".java": "java", ".kt": "kotlin", ".c": "c", ".h": "c", ".cpp": "cpp", ".hpp": "cpp", ".cs": "csharp", ".rb": "ruby", ".php": "php",
	".swift": "swift", ".sh": "sh", ".qml": "qml", ".md": "markdown", ".json": "json", ".yaml": "yaml", ".yml": "yaml", ".toml": "toml",
	".sql": "sql", ".html": "html", ".css": "css", ".scss": "scss", ".vue": "vue", ".svelte": "svelte", ".dart": "dart"}

const reviewInstructions = "Address each comment, amend and commit, and reply per comment with what you did; ask if something is unclear.\n" +
	"Commit the changes as new commits on your branch (don't rewrite commits already published: no `--amend` or rebase of them). " +
	"Then reply with `switchboard_review_reply(comment_id, text, resolved)` once per comment: what you changed and in which commit (or your answer or question), " +
	"with resolved true once the comment is fully addressed. The user sees each reply on the comment, in the diff."

// formatReview is the review as the agent reads it.
func formatReview(t *store.Thread, body string, cs []store.ReviewComment) string {
	var b strings.Builder
	what := "1 comment"
	if len(cs) != 1 {
		what = fmt.Sprintf("%d comments", len(cs))
	}
	fmt.Fprintf(&b, "Code review: I reviewed the changes on your branch %s and left %s.\n", t.Branch, what)
	if s := strings.TrimSpace(body); s != "" {
		b.WriteString("\n" + s + "\n")
	}
	for i, c := range cs {
		fmt.Fprintf(&b, "\n### %d. %s, %s (comment %s)\n", i+1, cleanPath(c.Path), lineRef(&c), c.ID)
		if strings.TrimSpace(c.Snippet) != "" {
			b.WriteString(fence(excerpt(c.Snippet, 12), fenceLangs[strings.ToLower(path.Ext(c.Path))]) + "\n")
		}
		b.WriteString(strings.TrimSpace(c.Body) + "\n")
	}
	b.WriteString("\n" + reviewInstructions)
	return b.String()
}

// formatReviewReply is the user's reply in a comment's thread as the agent reads it.
func formatReviewReply(c *store.ReviewComment, body string) string {
	quote := excerpt(strings.TrimSpace(c.Body), 6)
	quote = "> " + strings.ReplaceAll(quote, "\n", "\n> ")
	return fmt.Sprintf("Reply on my review comment %s (%s, %s), which said:\n%s\n\n%s\n\nAnswer on that comment with `switchboard_review_reply` (resolved true once it's addressed).",
		c.ID, cleanPath(c.Path), lineRef(c), quote, strings.TrimSpace(body))
}

// ---------- the agent's side ----------

var reviewReplyTool = ToolDef{"review_reply", "Answer one of the user's code review comments on your changes. The user sees your reply on the comment, in the diff and in the chat. Use it for every review comment you get: say what you changed (and commit it first) or answer the question; set resolved to true once the comment is fully addressed, false to ask something or explain why not.",
	obj(map[string]any{"comment_id": str("The comment's id (rc_…), from the review message"), "text": str("Your reply (markdown): what you did, or your question"),
		"resolved": map[string]any{"type": "boolean", "description": "true once the comment is fully addressed"}}, "comment_id", "text")}

func init() { allTools = append(allTools, reviewReplyTool) }

// reviewReply is the review_reply tool: the agent answers a comment on its own chat.
func (e *Engine) reviewReply(t *store.Thread, raw json.RawMessage) (string, error) {
	var a struct {
		CommentID string `json:"comment_id"`
		Text      string `json:"text"`
		Resolved  any    `json:"resolved"`
	}
	if err := json.Unmarshal(raw, &a); err != nil {
		return "", fmt.Errorf("bad arguments: %v", err)
	}
	resolved := false
	switch v := a.Resolved.(type) {
	case bool:
		resolved = v
	case string:
		resolved, _ = strconv.ParseBool(strings.TrimSpace(v))
	}
	c, err := e.reviewComment(t.ID, strings.TrimSpace(a.CommentID))
	if err != nil {
		return "", fmt.Errorf("no review comment %q on your changes", a.CommentID)
	}
	if c.State == store.ReviewDraft {
		return "", fmt.Errorf("no review comment %q on your changes", a.CommentID)
	}
	if err := checkReviewText("reply", a.Text, true); err != nil {
		return "", err
	}
	state := store.ReviewReplied
	if resolved {
		state = store.ReviewResolved
	}
	r := &store.ReviewReply{CommentID: c.ID, Author: "agent", Body: a.Text}
	if err := e.st.AddReviewReply(r, state); err != nil {
		return "", err
	}
	e.Emit(t.ProjectID, t.ID, "review_reply", map[string]any{"comment": c.ID, "reply": r.ID, "repo": c.Repo, "path": c.Path, "side": c.Side,
		"line_start": c.LineStart, "line_end": c.LineEnd, "text": a.Text, "resolved": resolved, "about": excerpt(c.Body, 2)}, false)
	if resolved {
		return fmt.Sprintf("Replied on %s %s and marked it resolved.", cleanPath(c.Path), lineRef(c)), nil
	}
	return fmt.Sprintf("Replied on %s %s; it stays open for the user.", cleanPath(c.Path), lineRef(c)), nil
}

// ---------- following the code ----------

// patchSides reads a file's unified diff (from its first hunk) into the lines each side
// shows: line number -> text, for the old file and the new one.
func patchSides(patch string) (old, new map[int]string) {
	old, new = map[int]string{}, map[int]string{}
	o, n := 0, 0
	for _, l := range strings.Split(patch, "\n") {
		if strings.HasPrefix(l, "@@") {
			o, n = hunkStart(l)
			continue
		}
		if o == 0 && n == 0 || l == "" {
			continue
		}
		switch l[0] {
		case ' ':
			old[o], new[n] = l[1:], l[1:]
			o++
			n++
		case '-':
			old[o] = l[1:]
			o++
		case '+':
			new[n] = l[1:]
			n++
		}
	}
	return old, new
}

var hunkRe = regexp.MustCompile(`^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@`)

// hunkStart is where a hunk's lines start in the old and new file (a hunk of an empty side
// starts at 0; its lines, if any, count from 1).
func hunkStart(h string) (int, int) {
	m := hunkRe.FindStringSubmatch(h)
	if m == nil {
		return 0, 0
	}
	o, _ := strconv.Atoi(m[1])
	n, _ := strconv.Atoi(m[3])
	return max(o, 1), max(n, 1)
}

// reanchor finds a comment's code in a file's current diff: where it is now (start, end),
// or ok false when it's gone. The code stays where it was if it's still there; otherwise the
// nearest place within reviewNearby lines where all its lines appear in a row. A comment on
// blank lines only is followed only in place.
func reanchor(c *store.ReviewComment, patch string) (start, end int, ok bool) {
	old, new := patchSides(patch)
	lines := new
	if c.Side == "old" {
		lines = old
	}
	want := strings.Split(c.Snippet, "\n")
	span := c.LineEnd - c.LineStart + 1
	if len(want) != span { // (an excerpt that doesn't match its range: compare what there is)
		want = want[:min(len(want), span)]
	}
	at := func(s int) bool {
		for i, w := range want {
			got, ok := lines[s+i]
			if !ok || strings.TrimRight(got, " \t\r") != strings.TrimRight(w, " \t\r") {
				return false
			}
		}
		return true
	}
	if at(c.LineStart) {
		return c.LineStart, c.LineEnd, true
	}
	if strings.TrimSpace(strings.Join(want, "")) == "" {
		return 0, 0, false
	}
	for d := 1; d <= reviewNearby; d++ {
		for _, s := range []int{c.LineStart - d, c.LineStart + d} {
			if s >= 1 && at(s) {
				return s, s + span - 1, true
			}
		}
	}
	return 0, 0, false
}

// reanchorReviews moves each comment on a chat's diff to where its code is now, and marks
// the ones whose code is gone outdated. Nothing is decided from a diff that couldn't be
// read, nor from one cut short (the file may be past the cut).
func (e *Engine) reanchorReviews(threadID string, repos []RepoChanges) {
	cs, err := e.st.ReviewComments(threadID)
	if err != nil || len(cs) == 0 {
		return
	}
	changed := false
	for _, rc := range repos {
		if rc.Error != "" || rc.Head == "" {
			continue
		}
		files := map[string]string{}
		for _, f := range rc.Files {
			files[f.Path] = f.Patch
		}
		for i := range cs {
			c := &cs[i]
			if c.Repo != rc.Repo || c.Outdated {
				continue
			}
			patch := files[c.Path] // ("" when the file isn't changed any more)
			if s, en, found := reanchor(c, patch); found {
				if s != c.LineStart || en != c.LineEnd || c.Commit != rc.Head {
					_ = e.st.MoveReviewComment(c.ID, s, en, rc.Head)
					changed = true
				}
			} else if !rc.Truncated {
				_ = e.st.MarkReviewOutdated(c.ID)
				changed = true
			}
		}
	}
	if changed {
		if t, err := e.st.Thread(threadID); err == nil {
			e.Emit(t.ProjectID, t.ID, "review_changed", map[string]string{"reanchored": "1"}, true)
		}
	}
}
