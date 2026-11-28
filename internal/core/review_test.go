package core

import (
	"encoding/json"
	"errors"
	"strings"
	"testing"

	"switchboard/internal/store"
)

const shaA = "1111111111111111111111111111111111111111"
const shaB = "2222222222222222222222222222222222222222"

type reviewFix struct {
	e                   *Engine
	p                   *store.Project
	lead, helper, other *store.Thread
}

// A project with a coordinator, one of its helpers (with a branch) and another chat.
func reviewFixture(t *testing.T) *reviewFix {
	t.Helper()
	e := newTestEngine(t)
	p := &store.Project{Name: "p", Repos: []store.Repo{{Name: "app"}, {Name: "web"}}}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	f := &reviewFix{e: e, p: p}
	f.lead = &store.Thread{ProjectID: p.ID, Kind: "orchestrator", Title: "lead", Status: "idle"}
	if err := e.st.CreateThread(f.lead); err != nil {
		t.Fatal(err)
	}
	f.helper = &store.Thread{ProjectID: p.ID, ParentID: f.lead.ID, Kind: "sub", Role: "backend", Status: "idle"}
	if err := e.st.CreateThread(f.helper); err != nil {
		t.Fatal(err)
	}
	_ = e.st.SetThreadField(f.helper.ID, "branch", "sb/"+f.helper.ID)
	f.helper, _ = e.st.Thread(f.helper.ID)
	f.other = &store.Thread{ProjectID: p.ID, ParentID: f.lead.ID, Kind: "sub", Role: "tester", Status: "idle"}
	if err := e.st.CreateThread(f.other); err != nil {
		t.Fatal(err)
	}
	return f
}

func in(path string, start, end int, snippet, body string) ReviewInput {
	return ReviewInput{Repo: "app", Path: path, Side: "new", LineStart: start, LineEnd: end, Commit: shaA, Snippet: snippet, Body: body}
}

func takeAll(t *testing.T, e *Engine, threadID string) []store.Mail {
	t.Helper()
	ms, err := e.st.TakeMail(threadID, 50, true)
	if err != nil {
		t.Fatal(err)
	}
	return ms
}

func TestReviewInputValidation(t *testing.T) {
	f := reviewFixture(t)
	ok := in("api/server.go", 10, 12, "a\nb\nc", "Rename this")
	for name, mut := range map[string]func(*ReviewInput){
		"unknown repo":  func(r *ReviewInput) { r.Repo = "nope" },
		"empty path":    func(r *ReviewInput) { r.Path = "" },
		"long path":     func(r *ReviewInput) { r.Path = strings.Repeat("a", maxReviewPath+1) },
		"control path":  func(r *ReviewInput) { r.Path = "a\nb.go" },
		"absolute path": func(r *ReviewInput) { r.Path = "/etc/passwd" },
		"side":          func(r *ReviewInput) { r.Side = "both" },
		"line zero":     func(r *ReviewInput) { r.LineStart = 0 },
		"reversed":      func(r *ReviewInput) { r.LineStart, r.LineEnd = 12, 10 },
		"huge line":     func(r *ReviewInput) { r.LineStart, r.LineEnd = maxReviewLine+1, maxReviewLine+1 },
		"long span":     func(r *ReviewInput) { r.LineEnd = r.LineStart + maxReviewSpan },
		"commit":        func(r *ReviewInput) { r.Commit = "HEAD" },
		"empty body":    func(r *ReviewInput) { r.Body = "  \n" },
		"body 16 KB":    func(r *ReviewInput) { r.Body = strings.Repeat("x", maxReviewBody+1) },
		"snippet":       func(r *ReviewInput) { r.Snippet = strings.Repeat("x", maxReviewSnippet+1) },
	} {
		bad := ok
		mut(&bad)
		if _, err := f.e.AddReviewDraft(f.helper.ID, bad); err == nil {
			t.Errorf("%s: accepted", name)
		}
	}
	if _, err := f.e.AddReviewDraft(f.helper.ID, ok); err != nil {
		t.Fatal(err)
	}
	edge := ok
	edge.Body = strings.Repeat("x", maxReviewBody)
	if _, err := f.e.AddReviewDraft(f.helper.ID, edge); err != nil {
		t.Fatalf("a 16 KB comment: %v", err)
	}
}

func TestReviewDraftsSendAsOneUserMessage(t *testing.T) {
	f := reviewFixture(t)
	e := f.e
	d1, err := e.AddReviewDraft(f.helper.ID, in("api/server.go", 41, 42, "func Serve() {\n\tlisten()", "Call it Start, and handle the error."))
	if err != nil {
		t.Fatal(err)
	}
	if _, err := e.AddReviewDraft(f.helper.ID, ReviewInput{Repo: "web", Path: "src/App.tsx", Side: "old", LineStart: 7, LineEnd: 7, Commit: shaA,
		Snippet: "const x = 1 // ```", Body: "Why was this removed?"}); err != nil {
		t.Fatal(err)
	}
	if err := e.EditReviewDraft(f.helper.ID, d1.ID, "Call it Start, and return the error."); err != nil {
		t.Fatal(err)
	}
	if err := e.EditReviewDraft(f.other.ID, d1.ID, "x"); !errors.Is(err, store.ErrNotFound) {
		t.Fatalf("another chat edited the draft: %v", err)
	}
	// nothing reached the agent yet
	if n, _ := e.st.PendingMail(f.helper.ID); n != 0 {
		t.Fatalf("drafts were delivered: %d", n)
	}

	id, cs, err := e.SendReview(f.helper.ID, "Nice start. A few things:", store.Grant{Push: true},
		[]ReviewInput{in("README.md", 3, 3, "Hello", "Typo: hello")}, true)
	if err != nil {
		t.Fatal(err)
	}
	if len(cs) != 3 || !strings.HasPrefix(id, "rv_") {
		t.Fatalf("sent %d comments, review %q", len(cs), id)
	}
	for _, c := range cs {
		if c.State != store.ReviewOpen || c.ReviewID != id {
			t.Fatalf("comment after send: %+v", c)
		}
	}
	if n, _ := e.st.CountReviewDrafts(f.helper.ID); n != 0 {
		t.Fatalf("%d drafts left", n)
	}

	// one message, in the user's own words, with the grant they gave
	ms := takeAll(t, e, f.helper.ID)
	if len(ms) != 1 || ms[0].FromThread != "user" || ms[0].Kind != "user" {
		t.Fatalf("mail: %+v", ms)
	}
	g, err := e.st.ConfirmMail(f.helper.ID, []int64{ms[0].ID})
	if err != nil || !g.Push || !g.User {
		t.Fatalf("the review's turn: %+v %v", g, err)
	}
	body := ms[0].Body
	for _, want := range []string{
		"Code review", "left 3 comments", "Nice start. A few things:",
		"`api/server.go`, lines 41-42 (comment " + cs[0].ID + ")", "```go\nfunc Serve() {\n\tlisten()\n```", "Call it Start, and return the error.",
		"`src/App.tsx`, line 7 of the base (removed by your changes)", "````tsx\nconst x = 1 // ```\n````", // a fence the snippet can't close
		"`README.md`, line 3", "Typo: hello",
		"Address each comment, amend and commit, and reply per comment with what you did; ask if something is unclear.",
		"switchboard_review_reply(comment_id, text, resolved)",
	} {
		if !strings.Contains(body, want) {
			t.Errorf("the delivered review lacks %q:\n%s", want, body)
		}
	}

	// the transcript shows it as a review (structured), not the text the agent reads
	evs, _ := e.st.RecentEvents(f.helper.ID, []string{"user_message"}, 5)
	if len(evs) != 1 {
		t.Fatalf("events: %d", len(evs))
	}
	var p struct {
		Text   string `json:"text"`
		Review struct {
			ID       string           `json:"id"`
			Comments []map[string]any `json:"comments"`
		} `json:"review"`
	}
	_ = json.Unmarshal(evs[0].Payload, &p)
	if p.Text != "Nice start. A few things:" || p.Review.ID != id || len(p.Review.Comments) != 3 || p.Review.Comments[0]["path"] != "api/server.go" {
		t.Fatalf("event: %s", evs[0].Payload)
	}

	// the coordinator hears one line, not the code
	lm := takeAll(t, e, f.lead.ID)
	if len(lm) != 1 || lm[0].Kind != "system" {
		t.Fatalf("coordinator mail: %+v", lm)
	}
	sum := lm[0].Body
	if !strings.Contains(sum, "sent 3 review comments to your helper "+f.helper.ID+" (backend) on `api/server.go`, `src/App.tsx`, `README.md`") ||
		strings.Contains(sum, "Serve") || strings.Contains(sum, "Typo") || strings.Contains(sum, "\n") {
		t.Fatalf("relay summary: %q", sum)
	}
	if g, _ := e.st.ConfirmMail(f.lead.ID, []int64{lm[0].ID}); g.Push || g.User {
		t.Fatalf("the relay carried the user's permission: %+v", g)
	}
	if rel, _ := e.st.RecentEvents(f.helper.ID, []string{"relayed"}, 5); len(rel) != 1 {
		t.Fatalf("relayed events: %d", len(rel))
	}
}

func TestReviewLimits(t *testing.T) {
	f := reviewFixture(t)
	many := make([]ReviewInput, maxReviewComments+1)
	for i := range many {
		many[i] = in("a.go", i+1, i+1, "x", "fix")
	}
	if _, _, err := f.e.SendReview(f.helper.ID, "", store.Grant{}, many, false); err == nil {
		t.Fatal("51 comments sent")
	}
	if _, _, err := f.e.SendReview(f.helper.ID, "", store.Grant{}, nil, true); err == nil {
		t.Fatal("an empty review sent")
	}
	if _, _, err := f.e.SendReview(f.helper.ID, strings.Repeat("x", maxReviewBody+1), store.Grant{}, many[:1], false); err == nil {
		t.Fatal("an overall message over 16 KB sent")
	}
	for i := 0; i < maxReviewComments; i++ {
		if _, err := f.e.AddReviewDraft(f.helper.ID, many[i]); err != nil {
			t.Fatal(err)
		}
	}
	if _, err := f.e.AddReviewDraft(f.helper.ID, many[0]); err == nil {
		t.Fatal("a 51st draft saved")
	}
	if _, _, err := f.e.SendReview(f.helper.ID, "", store.Grant{}, many[:1], true); err == nil {
		t.Fatal("50 drafts and one more sent")
	}
	if n, _ := f.e.st.CountReviewDrafts(f.helper.ID); n != maxReviewComments {
		t.Fatalf("a refused review changed the drafts: %d", n)
	}
	if n, err := f.e.DiscardReview(f.helper.ID); err != nil || n != maxReviewComments {
		t.Fatalf("discard: %d %v", n, err)
	}
	if n, _ := f.e.st.PendingMail(f.helper.ID); n != 0 {
		t.Fatalf("a refused review was delivered")
	}
}

func TestReviewReplyTool(t *testing.T) {
	f := reviewFixture(t)
	e := f.e
	for _, th := range []*store.Thread{f.lead, f.helper} { // offered to every chat
		found := false
		for _, d := range e.toolsFor(th) {
			found = found || d.Name == "review_reply"
		}
		if !found {
			t.Fatalf("review_reply not offered to %s", th.Kind)
		}
	}
	_, cs, err := e.SendReview(f.helper.ID, "", store.Grant{}, []ReviewInput{in("a.go", 3, 3, "x := 1", "Why 1?"), in("b.go", 5, 6, "y\nz", "Drop this")}, false)
	if err != nil {
		t.Fatal(err)
	}
	draft, _ := e.AddReviewDraft(f.helper.ID, in("c.go", 1, 1, "p", "later"))

	out, err := tool(t, e, f.helper, "review_reply", map[string]any{"comment_id": cs[0].ID, "text": "It's the default; documented it in a comment."})
	if err != nil || !strings.Contains(out, "stays open") {
		t.Fatalf("reply: %q %v", out, err)
	}
	out, err = tool(t, e, f.helper, "review_reply", map[string]any{"comment_id": cs[1].ID, "text": "Removed in 3f2a1b0.", "resolved": "true"})
	if err != nil || !strings.Contains(out, "resolved") {
		t.Fatalf("reply resolved: %q %v", out, err)
	}
	for name, args := range map[string]map[string]any{
		"another chat's comment": {"comment_id": cs[0].ID, "text": "hi"},
	} {
		if _, err := tool(t, e, f.other, "review_reply", args); err == nil {
			t.Fatalf("%s: accepted", name)
		}
	}
	for name, args := range map[string]map[string]any{
		"a draft":       {"comment_id": draft.ID, "text": "hi"},
		"no comment":    {"comment_id": "rc_nope", "text": "hi"},
		"empty text":    {"comment_id": cs[0].ID, "text": " "},
		"text too long": {"comment_id": cs[0].ID, "text": strings.Repeat("x", maxReviewBody+1)},
	} {
		if _, err := tool(t, e, f.helper, "review_reply", args); err == nil {
			t.Fatalf("%s: accepted", name)
		}
	}
	got, _ := e.ReviewComments(f.helper.ID)
	states := map[string]string{}
	for _, c := range got {
		states[c.ID] = c.State
		if c.ID == cs[0].ID && (len(c.Replies) != 1 || c.Replies[0].Author != "agent" || !strings.Contains(c.Replies[0].Body, "default")) {
			t.Fatalf("thread: %+v", c.Replies)
		}
	}
	if states[cs[0].ID] != store.ReviewReplied || states[cs[1].ID] != store.ReviewResolved || states[draft.ID] != store.ReviewDraft {
		t.Fatalf("states: %v", states)
	}
	evs, _ := e.st.RecentEvents(f.helper.ID, []string{"review_reply"}, 5)
	if len(evs) != 2 || !strings.Contains(string(evs[1].Payload), `"resolved":true`) || !strings.Contains(string(evs[1].Payload), `"path":"b.go"`) {
		t.Fatalf("reply events: %d %s", len(evs), evs[len(evs)-1].Payload)
	}

	// the user resolves, reopens and answers in the thread
	if err := e.SetReviewState(f.helper.ID, cs[0].ID, "resolved"); err != nil {
		t.Fatal(err)
	}
	if err := e.SetReviewState(f.helper.ID, draft.ID, "resolved"); err == nil {
		t.Fatal("resolved a draft")
	}
	if err := e.SetReviewState(f.helper.ID, cs[0].ID, "outdated"); err == nil {
		t.Fatal("set any state")
	}
	takeAll(t, e, f.helper.ID) // (the review)
	takeAll(t, e, f.lead.ID)
	if _, err := e.ReplyToReviewComment(f.helper.ID, cs[0].ID, "Rather make it a constant.", store.Grant{}); err != nil {
		t.Fatal(err)
	}
	c, _ := e.st.ReviewComment(cs[0].ID)
	if c.State != store.ReviewOpen || len(c.Replies) != 2 || c.Replies[1].Author != "user" {
		t.Fatalf("after the user's reply: %+v", c)
	}
	ms := takeAll(t, e, f.helper.ID)
	if len(ms) != 1 || ms[0].Kind != "user" || !strings.Contains(ms[0].Body, "Reply on my review comment "+cs[0].ID) ||
		!strings.Contains(ms[0].Body, "> Why 1?") || !strings.Contains(ms[0].Body, "Rather make it a constant.") ||
		!strings.Contains(ms[0].Body, "switchboard_review_reply") {
		t.Fatalf("reply mail: %+v", ms)
	}
	lm := takeAll(t, e, f.lead.ID)
	if len(lm) != 1 || !strings.Contains(lm[0].Body, "replied on a review comment") || strings.Contains(lm[0].Body, "constant") {
		t.Fatalf("reply relay: %+v", lm)
	}
}

func TestReanchor(t *testing.T) {
	patch := "@@ -1,3 +1,4 @@\n package a\n-func Old() {}\n+func New() {\n+\treturn\n+}\n \n@@ -20,2 +21,3 @@ func x\n ctx\n+added\n tail"
	old, new := patchSides(patch)
	if new[2] != "func New() {" || new[4] != "}" || new[5] != "" || old[2] != "func Old() {}" || new[22] != "added" || old[21] != "tail" || new[23] != "tail" {
		t.Fatalf("sides: old %v new %v", old, new)
	}
	c := &store.ReviewComment{Side: "new", LineStart: 2, LineEnd: 3, Snippet: "func New() {\n\treturn"}
	if s, e, ok := reanchor(c, patch); !ok || s != 2 || e != 3 {
		t.Fatalf("in place: %d %d %v", s, e, ok)
	}
	// three lines added above: it follows
	moved := "@@ -1,3 +1,7 @@\n package a\n+// one\n+// two\n+// three\n-func Old() {}\n+func New() {\n+\treturn \n+}\n"
	if s, e, ok := reanchor(c, moved); !ok || s != 5 || e != 6 {
		t.Fatalf("moved: %d %d %v", s, e, ok)
	}
	// changed: outdated
	if _, _, ok := reanchor(c, "@@ -1,3 +1,4 @@\n package a\n-func Old() {}\n+func New() error {\n+\treturn nil\n+}\n"); ok {
		t.Fatal("changed code still anchored")
	}
	// too far away to count as the same code
	far := "@@ -1,1 +1,200 @@\n package a\n" + strings.Repeat("+x\n", 150) + "+func New() {\n+\treturn\n"
	if _, _, ok := reanchor(c, far); ok {
		t.Fatal("followed code 150 lines away")
	}
	// the old side
	o := &store.ReviewComment{Side: "old", LineStart: 2, LineEnd: 2, Snippet: "func Old() {}"}
	if s, _, ok := reanchor(o, patch); !ok || s != 2 {
		t.Fatalf("old side: %d %v", s, ok)
	}
	// blank lines only stay put or go
	b := &store.ReviewComment{Side: "new", LineStart: 4, LineEnd: 4, Snippet: ""}
	if _, _, ok := reanchor(b, patch); ok {
		t.Fatal("a blank line that moved was followed")
	}
	b.LineStart, b.LineEnd = 5, 5
	if _, _, ok := reanchor(b, patch); !ok {
		t.Fatal("a blank line in place was lost")
	}
	if _, _, ok := reanchor(c, ""); ok {
		t.Fatal("anchored in a file no longer changed")
	}
}

func TestReanchorReviewsOnTheChatsDiff(t *testing.T) {
	f := reviewFixture(t)
	e := f.e
	_, cs, err := e.SendReview(f.helper.ID, "", store.Grant{}, []ReviewInput{
		in("a.go", 2, 3, "func New() {\n\treturn", "moves"),
		in("a.go", 2, 2, "func New() {", "stays? no: changes below"),
		in("gone.go", 1, 1, "x", "file reverted"),
		{Repo: "web", Path: "w.ts", Side: "new", LineStart: 1, LineEnd: 1, Commit: shaA, Snippet: "w", Body: "other repo"},
	}, false)
	if err != nil {
		t.Fatal(err)
	}
	moved := "@@ -1,3 +1,6 @@\n package a\n+// one\n+// two\n-func Old() {}\n+func New() {\n+\treturn\n+}\n"
	changed := []RepoChanges{
		{Repo: "app", Head: shaB, Files: []FileChange{{Path: "a.go", Patch: moved}}},
		{Repo: "web", Error: "Couldn't read the changes."}, // nothing decided from it
	}
	e.reanchorReviews(f.helper.ID, changed)
	got := map[string]store.ReviewComment{}
	all, _ := e.ReviewComments(f.helper.ID)
	for _, c := range all {
		got[c.ID] = c
	}
	if c := got[cs[0].ID]; c.Outdated || c.LineStart != 4 || c.LineEnd != 5 || c.Commit != shaB {
		t.Fatalf("moved comment: %+v", c)
	}
	if c := got[cs[1].ID]; c.Outdated || c.LineStart != 4 || c.Commit != shaB {
		t.Fatalf("followed one-line comment: %+v", c)
	}
	if c := got[cs[2].ID]; !c.Outdated || c.LineStart != 1 || c.Commit != shaA {
		t.Fatalf("comment on a file no longer changed: %+v", c)
	}
	if c := got[cs[3].ID]; c.Outdated || c.Commit != shaA {
		t.Fatalf("comment in an unreadable repo: %+v", c)
	}
	// a diff cut short decides nothing about what it may have cut
	e.reanchorReviews(f.helper.ID, []RepoChanges{{Repo: "web", Head: shaB, Truncated: true}})
	if c, _ := e.st.ReviewComment(cs[3].ID); c.Outdated {
		t.Fatal("outdated by a truncated diff")
	}
	// outdated stays outdated, even when the code comes back
	e.reanchorReviews(f.helper.ID, []RepoChanges{{Repo: "app", Head: shaA, Files: []FileChange{{Path: "gone.go", Patch: "@@ -0,0 +1 @@\n+x"}}}})
	if c, _ := e.st.ReviewComment(cs[2].ID); !c.Outdated {
		t.Fatal("an outdated comment came back")
	}
}

func TestReviewGoesWithTheChat(t *testing.T) {
	f := reviewFixture(t)
	e := f.e
	_, cs, err := e.SendReview(f.helper.ID, "", store.Grant{}, []ReviewInput{in("a.go", 1, 1, "x", "y")}, false)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := tool(t, e, f.helper, "review_reply", map[string]any{"comment_id": cs[0].ID, "text": "done", "resolved": true}); err != nil {
		t.Fatal(err)
	}
	if _, err := e.AddReviewDraft(f.helper.ID, in("a.go", 2, 2, "x", "draft")); err != nil {
		t.Fatal(err)
	}
	keep, _ := e.AddReviewDraft(f.other.ID, in("b.go", 1, 1, "x", "other chat"))
	if _, err := e.st.DeleteThreads([]string{f.helper.ID}); err != nil {
		t.Fatal(err)
	}
	if left, _ := e.st.ReviewComments(f.helper.ID); len(left) != 0 {
		t.Fatalf("comments outlived their chat: %d", len(left))
	}
	if _, err := e.st.ReviewComment(keep.ID); err != nil {
		t.Fatalf("another chat's comment went too: %v", err)
	}
	if _, err := e.st.DeleteProject(f.p.ID); err != nil {
		t.Fatal(err)
	}
	if _, err := e.st.ReviewComment(keep.ID); !errors.Is(err, store.ErrNotFound) {
		t.Fatalf("a comment outlived its project: %v", err)
	}
}
