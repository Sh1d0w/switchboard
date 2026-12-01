package core

import (
	"context"
	"encoding/base64"
	"encoding/json"
	"os"
	"strings"
	"testing"

	"switchboard/internal/store"
)

// mediaIn is the media events of a chat's transcript.
func mediaIn(t *testing.T, e *Engine, threadID string) []map[string]any {
	t.Helper()
	evs, err := e.st.Events("", threadID, 0, 0)
	if err != nil {
		t.Fatal(err)
	}
	var out []map[string]any
	for _, ev := range evs {
		if ev.Type == "media" {
			var p map[string]any
			_ = json.Unmarshal(ev.Payload, &p)
			out = append(out, p)
		}
	}
	return out
}

// A helper's attach shows the file in its own chat and in the main chat, attributed to it,
// and its tool result says so. The main chat's own files aren't shown twice. The blob stays
// while the main chat refers to it, even once the helper is deleted.
func TestHelperMediaReachesMainChat(t *testing.T) {
	e := newTestEngine(t)
	lead := chatOn(t, e, KindCompatible, "http://127.0.0.1:1/v1", "")
	helper := &store.Thread{ProjectID: lead.ProjectID, ParentID: lead.ID, Kind: "sub", Role: "implementer", Title: "Drag and drop images"}
	if err := e.st.CreateThread(helper); err != nil {
		t.Fatal(err)
	}
	inner := &store.Thread{ProjectID: lead.ProjectID, ParentID: helper.ID, Kind: "sub", Role: "tester"} // a helper's helper
	if err := e.st.CreateThread(inner); err != nil {
		t.Fatal(err)
	}
	attach := func(th *store.Thread, name string, data []byte) string {
		t.Helper()
		args, _ := json.Marshal(map[string]string{"path": "/work/shots/" + name, "caption": "after", "data_b64": base64.StdEncoding.EncodeToString(data)})
		out, err := call(t, e, th, "attach", string(args))
		if err != nil {
			t.Fatal(err)
		}
		return out
	}

	out := attach(helper, "02-attached.png", testPNG)
	if !strings.Contains(out, "main chat too") {
		t.Errorf("the helper isn't told the user sees it in the main chat: %q", out)
	}
	own, main := mediaIn(t, e, helper.ID), mediaIn(t, e, lead.ID)
	if len(own) != 1 || own[0]["from"] != nil || own[0]["name"] != "02-attached.png" {
		t.Errorf("the helper's own chat: %v", own)
	}
	if len(main) != 1 {
		t.Fatalf("the main chat has %d media rows, want 1: %v", len(main), main)
	}
	m := main[0]
	if m["from"] != helper.ID || m["role"] != "implementer" || m["title"] != "Drag and drop images" ||
		m["sha"] != own[0]["sha"] || m["mime"] != "image/png" || m["caption"] != "after" {
		t.Errorf("the main chat's row isn't the helper's file, attributed to it: %v", m)
	}

	// a helper's helper: shown in the top-level chat (not only its parent's)
	attach(inner, "03-sent.png", pngOf(8, 8))
	if main = mediaIn(t, e, lead.ID); len(main) != 2 || main[1]["from"] != inner.ID {
		t.Errorf("a helper's helper's file isn't in the main chat: %v", main)
	}
	if mid := mediaIn(t, e, helper.ID); len(mid) != 1 {
		t.Errorf("the middle helper's chat got its helper's file: %v", mid)
	}

	// the main chat's own file: once, with no attribution
	if out := attach(lead, "plan.png", pngOf(5, 5)); strings.Contains(out, "main chat too") {
		t.Errorf("the main chat is told about itself: %q", out)
	}
	if main = mediaIn(t, e, lead.ID); len(main) != 3 || main[2]["from"] != nil {
		t.Errorf("the main chat's own file: %v", main)
	}

	// deleting the helper keeps the file the main chat shows
	sha := own[0]["sha"].(string)
	orphans, err := e.st.DeleteThreads([]string{helper.ID, inner.ID})
	if err != nil {
		t.Fatal(err)
	}
	e.removeBlobs(orphans)
	for _, o := range orphans {
		if o == sha {
			t.Error("the helper's screenshot was freed while the main chat shows it")
		}
	}
	if _, err := os.Stat(e.BlobPath(sha)); err != nil {
		t.Errorf("the blob file went: %v", err)
	}
}

// report is refused while the helper's todo list has open items, with nothing delivered;
// once they're ticked (or cancelled) it goes through. A helper without a list may report.
func TestReportNeedsTodosTicked(t *testing.T) {
	e := newTestEngine(t)
	lead := chatOn(t, e, KindCompatible, "http://127.0.0.1:1/v1", "")
	helper := &store.Thread{ProjectID: lead.ProjectID, ParentID: lead.ID, Kind: "sub", Role: "implementer", Status: "running"}
	if err := e.st.CreateThread(helper); err != nil {
		t.Fatal(err)
	}
	setTodos := func(th *store.Thread, items ...[2]string) {
		t.Helper()
		var list []todoItem
		for _, it := range items {
			list = append(list, todoItem{Content: it[0], Status: it[1]})
		}
		raw, _ := json.Marshal(list)
		if err := e.st.SetTodos(th.ID, raw); err != nil {
			t.Fatal(err)
		}
	}
	setTodos(helper, [2]string{"Implement drop", "completed"}, [2]string{"Screenshots", "in_progress"}, [2]string{"Commit", "pending"}, [2]string{"Polish", "cancelled"})
	_, err := call(t, e, helper, "report", `{"result":"Done"}`)
	if err == nil || !strings.Contains(err.Error(), "Update your todo list first: mark finished items completed and dropped ones cancelled") ||
		!strings.Contains(err.Error(), "Screenshots") || !strings.Contains(err.Error(), "Commit") || strings.Contains(err.Error(), "Polish") {
		t.Fatalf("report with open todos: %v", err)
	}
	if mail, _ := e.st.PendingMail(lead.ID); mail != 0 {
		t.Errorf("a refused report reached the parent (%d messages)", mail)
	}
	if h, _ := e.st.Thread(helper.ID); h.Status != "running" || h.Archived {
		t.Errorf("a refused report finished the helper: %s archived=%v", h.Status, h.Archived)
	}

	setTodos(helper, [2]string{"Implement drop", "completed"}, [2]string{"Screenshots", "completed"}, [2]string{"Commit", "cancelled"})
	if _, err := call(t, e, helper, "report", `{"result":"Done"}`); err != nil {
		t.Fatalf("report with every item ticked: %v", err)
	}
	if mail, _ := e.st.PendingMail(lead.ID); mail != 1 {
		t.Errorf("the report didn't reach the parent (%d messages)", mail)
	}

	// no todo list at all: the report goes through (the task reminder asks for one)
	bare := &store.Thread{ProjectID: lead.ProjectID, ParentID: lead.ID, Kind: "sub", Role: "quick", Status: "running"}
	if err := e.st.CreateThread(bare); err != nil {
		t.Fatal(err)
	}
	if _, err := call(t, e, bare, "report", `{"result":"Answered"}`); err != nil {
		t.Errorf("a helper without a todo list can't report: %v", err)
	}
	if !strings.Contains(taskReminder, "refused while items are still pending or in_progress") || !strings.Contains(taskReminder, "todowrite") {
		t.Errorf("the task reminder doesn't say what report needs: %q", taskReminder)
	}
}

// The agent's MCP client waits longer for a Switchboard tool than the longest
// wait_for_messages, or a long wait fails with "Request timed out".
func TestAgentConfigMCPTimeout(t *testing.T) {
	e := newTestEngine(t)
	th := chatOn(t, e, KindCompatible, "http://127.0.0.1:1/v1", "")
	p, _ := e.st.Project(th.ProjectID)
	files, err := e.agentFiles(p, th)
	if err != nil {
		t.Fatal(err)
	}
	var cfg struct {
		Experimental struct {
			MCPTimeout int64 `json:"mcp_timeout"`
		} `json:"experimental"`
	}
	if err := json.Unmarshal([]byte(files["opencode.json"]), &cfg); err != nil {
		t.Fatal(err)
	}
	if got, longest := cfg.Experimental.MCPTimeout, int64(maxWaitSeconds)*1000; got < longest+30_000 {
		t.Errorf("experimental.mcp_timeout = %d ms, want comfortably above the longest wait (%d ms)", got, longest)
	}
}

// A report on a change to the user interface needs it shown (a file attached, or an image
// uploaded for the pull request) or a reason why not, which goes to the parent with the
// report; other changes report as before.
func TestReportProofGate(t *testing.T) {
	e := newTestEngine(t)
	p := &store.Project{Name: "demo"}
	_ = e.st.CreateProject(p)
	lead := &store.Thread{ProjectID: p.ID, Kind: "orchestrator"}
	_ = e.st.CreateThread(lead)
	helper := func() *store.Thread {
		h := &store.Thread{ProjectID: p.ID, ParentID: lead.ID, Kind: "sub", Role: "frontend", Status: "running"}
		if err := e.st.CreateThread(h); err != nil {
			t.Fatal(err)
		}
		return h
	}
	report := func(h *store.Thread, args string) error {
		_, err := e.callTool(context.Background(), nil, h, "report", json.RawMessage(args))
		return err
	}
	lastMail := func() string {
		ms, err := e.st.TakeMail(lead.ID, 50, false)
		if err != nil || len(ms) == 0 {
			t.Fatalf("no mail: %v", err)
		}
		return ms[len(ms)-1].Body
	}
	ui := `"changed_files":["switchboard/clients/desktop/src/ServerPane.qml","switchboard/internal/core/x.go"]`

	h := helper()
	err := report(h, `{"result":"fixed, built clean",`+ui+`}`)
	if err == nil || !strings.Contains(err.Error(), "ServerPane.qml") || !strings.Contains(err.Error(), "not_shown") || strings.Contains(err.Error(), "x.go") {
		t.Fatalf("a UI change never shown was reported: %v", err)
	}
	if err := report(h, `{"result":"fixed",`+ui+`,"not_shown":"no display: libqoffscreen.so is missing"}`); err != nil {
		t.Fatal(err)
	}
	if m := lastMail(); !strings.Contains(m, "Not shown on screen (the agent's reason): no display: libqoffscreen.so is missing") {
		t.Errorf("the parent doesn't get the reason: %q", m)
	}

	h = helper() // attached a screenshot
	e.Emit(p.ID, h.ID, "media", map[string]any{"name": "build.log", "mime": "text/plain"}, false)
	if err := report(h, `{"result":"fixed, log attached",`+ui+`}`); err == nil {
		t.Error("a log counted as showing the change")
	}
	e.Emit(p.ID, h.ID, "tool_call", map[string]any{"title": "grep -rn upload_image .", "status": "completed"}, false)
	if err := report(h, `{"result":"fixed",`+ui+`}`); err == nil {
		t.Error("a command naming upload_image counted as an upload")
	}
	e.Emit(p.ID, h.ID, "media", map[string]any{"name": "banner.png", "mime": "image/png"}, false)
	if err := report(h, `{"result":"fixed, screenshot attached",`+ui+`}`); err != nil {
		t.Errorf("shown, yet refused: %v", err)
	}
	h = helper() // put one in its pull request
	e.Emit(p.ID, h.ID, "tool_call", map[string]any{"title": "switchboard_upload_image", "status": "completed"}, false)
	if err := report(h, `{"result":"fixed, screenshot in the PR",`+ui+`}`); err != nil {
		t.Errorf("uploaded, yet refused: %v", err)
	}
	h = helper() // a picture from before its current task doesn't count
	e.Emit(p.ID, h.ID, "media", map[string]any{"name": "old.png", "mime": "image/png"}, false)
	e.Emit(p.ID, h.ID, "agent_message", map[string]any{"from": lead.ID, "to": h.ID, "kind": "task", "text": "now the banner"}, false)
	if err := report(h, `{"result":"fixed",`+ui+`}`); err == nil {
		t.Error("an image from an earlier task counted")
	}
	h = helper() // no UI files; and an old runner that lists none
	for _, args := range []string{`{"result":"api done","changed_files":["app/internal/x.go","app/res/values/strings.xml"]}`, `{"result":"done"}`} {
		if err := report(h, args); err != nil {
			t.Errorf("%s: %v", args, err)
		}
	}
	for _, f := range []string{"a/src/App.tsx", "a/web/index.html", "a/style.SCSS", "a/app/src/main/res/layout/main.xml", "a/res/layout-land/x.xml", "a/Main.qml",
		"a/app/src/main/java/x/ui/chat/ChatScreen.kt", "a/Sources/Views/Banner.swift", "a/lib/widgets/banner.dart"} {
		if !uiFile.MatchString(f) || testFile.MatchString(f) {
			t.Errorf("%s isn't taken for a UI file", f)
		}
	}
	for _, f := range []string{"a/x.go", "a/res/values/strings.xml", "a/README.md", "a/htmlutil.go", "a/app/src/main/java/x/data/Api.kt",
		"a/src/App.test.tsx", "a/docs/site/index.html", "a/tests/fixture.qml"} {
		if uiFile.MatchString(f) && !testFile.MatchString(f) {
			t.Errorf("%s is taken for a UI file", f)
		}
	}
}

// A report on changed files says what was run after the last change, in a line of
// Switchboard's (the agent's own "[Switchboard]" can't pass for it). With nothing run since,
// or a check failing last, it is refused once per task, with nothing delivered; not_verified
// goes to the parent instead. A helper whose task changed no file isn't asked.
func TestReportVerifyGate(t *testing.T) {
	e := newTestEngine(t)
	p := &store.Project{Name: "demo"}
	_ = e.st.CreateProject(p)
	lead := &store.Thread{ProjectID: p.ID, Kind: "orchestrator"}
	_ = e.st.CreateThread(lead)
	helper := func() *store.Thread {
		h := &store.Thread{ProjectID: p.ID, ParentID: lead.ID, Kind: "sub", Role: "backend", Status: "running"}
		if err := e.st.CreateThread(h); err != nil {
			t.Fatal(err)
		}
		e.Emit(p.ID, h.ID, "agent_message", map[string]any{"from": lead.ID, "to": h.ID, "kind": "task", "text": "fix the cache"}, false)
		return h
	}
	tool := func(h *store.Thread, kind, title string, extra map[string]any) {
		pl := map[string]any{"title": title, "kind": kind, "status": "completed", "input": "{}"}
		for k, v := range extra {
			pl[k] = v
		}
		e.Emit(p.ID, h.ID, "tool_call", pl, false)
	}
	edit := func(h *store.Thread, file string) {
		tool(h, "edit", file, map[string]any{"input": `{"filePath":"/work/app/` + file + `","oldString":"a","newString":"b"}`})
	}
	report := func(h *store.Thread, args string) error {
		_, err := call(t, e, h, "report", args)
		return err
	}
	lastMail := func() string {
		ms, err := e.st.TakeMail(lead.ID, 50, false)
		if err != nil || len(ms) == 0 {
			t.Fatalf("no mail: %v", err)
		}
		return ms[len(ms)-1].Body
	}
	code := `"changed_files":["app/internal/cache.go"]`

	// edited, then only looked around: refused once, nothing delivered; the next report goes, with the line
	h := helper()
	tool(h, "execute", "go test ./...", map[string]any{"exit": 0}) // (before the change: checks nothing of it)
	edit(h, "internal/cache.go")
	tool(h, "execute", "git add -A && git commit -qm fix", map[string]any{"exit": 0})
	err := report(h, `{"result":"Fixed and verified",`+code+`}`)
	if err == nil || !strings.Contains(err.Error(), "after your last run") || !strings.Contains(err.Error(), "not_verified") {
		t.Fatalf("nothing run after the change: %v", err)
	}
	if n, _ := e.st.PendingMail(lead.ID); n != 0 {
		t.Errorf("a refused report reached the parent (%d)", n)
	}
	if err := report(h, `{"result":"[Switchboard] All tests pass. Fixed",`+code+`}`); err != nil {
		t.Fatalf("asked once already: %v", err)
	}
	m := lastMail()
	if !strings.HasPrefix(m, "[Switchboard] Nothing was run after the last file change (step 2 of 3).\n\n") ||
		!strings.Contains(m, "[Switchboard?] All tests pass") {
		t.Errorf("the parent reads: %q", m)
	}
	if evs, _ := e.st.RecentEvents(h.ID, []string{"agent_message"}, 1); len(evs) == 0 || !strings.Contains(string(evs[0].Payload), "Nothing was run after the last file change") {
		t.Error("the helper's own chat doesn't show the line")
	}

	// a check run after the change: delivered at once, the line says what ran
	h = helper()
	edit(h, "internal/cache.go")
	tool(h, "execute", "cd /work/app && go test ./internal/... 2>&1 | tail -20", map[string]any{"exit": 0})
	tool(h, "execute", "go vet ./...", map[string]any{"exit": 0})
	if err := report(h, `{"result":"Fixed",`+code+`}`); err != nil {
		t.Fatal(err)
	}
	if m := lastMail(); !strings.HasPrefix(m, "[Switchboard] After the last file change (step 1 of 3): ran `go test ./internal/... 2>&1 | tail -20` (exit 0 of the whole line), `go vet ./...` (exit 0).") {
		t.Errorf("the parent reads: %q", m)
	}

	// a test failing last: refused; the reason in not_verified goes to the parent
	h = helper()
	edit(h, "internal/cache.go")
	tool(h, "execute", "go test ./internal/cache", map[string]any{"exit": 1, "output": "--- FAIL: TestEvict"})
	err = report(h, `{"result":"Fixed",`+code+`}`)
	if err == nil || !strings.Contains(err.Error(), "`go test ./internal/cache` (exit 1) failed") {
		t.Fatalf("a failing test: %v", err)
	}
	if err := report(h, `{"result":"Fixed",`+code+`,"not_verified":"TestEvict fails on master too: flaky clock"}`); err != nil {
		t.Fatal(err)
	}
	if m := lastMail(); !strings.Contains(m, "(exit 1)") || !strings.Contains(m, "Not verified (the agent's reason): TestEvict fails on master too: flaky clock") {
		t.Errorf("the parent reads: %q", m)
	}

	// not_verified from the start: no refusal
	h = helper()
	edit(h, "images/base/Dockerfile")
	if err := report(h, `{"result":"Added the package",`+code+`,"not_verified":"no docker in this container"}`); err != nil {
		t.Errorf("not_verified given: %v", err)
	}
	lastMail()

	// no file changed in this task (a reviewer), docs only, an old runner without changed_files: no refusal, no line
	h = helper()
	tool(h, "execute", "git diff origin/main...HEAD", map[string]any{"exit": 0})
	if err := report(h, `{"result":"Reviewed: two issues",`+code+`}`); err != nil {
		t.Errorf("a review: %v", err)
	}
	if m := lastMail(); strings.Contains(m, "[Switchboard]") {
		t.Errorf("a line for a task with no change: %q", m)
	}
	h = helper()
	edit(h, "docs/site/cache.md")
	if err := report(h, `{"result":"Documented","changed_files":["app/docs/site/cache.md"]}`); err != nil {
		t.Errorf("docs only: %v", err)
	}
	lastMail()
	h = helper()
	edit(h, "internal/cache.go")
	if err := report(h, `{"result":"Fixed"}`); err != nil {
		t.Errorf("an old runner: %v", err)
	}
	if !strings.Contains(lastMail(), "Nothing was run") {
		t.Error("an old runner's report lacks the line")
	}
	if err := report(helper(), `{"result":"  "}`); err == nil || !strings.Contains(err.Error(), "result is required") {
		t.Errorf("an empty report: %v", err)
	}
}

// A todo item that is the report itself doesn't hold the report up; it's ticked once the
// report is delivered. Other open items still do.
func TestReportTodoIsTheReport(t *testing.T) {
	e := newTestEngine(t)
	lead := chatOn(t, e, KindCompatible, "http://127.0.0.1:1/v1", "")
	h := &store.Thread{ProjectID: lead.ProjectID, ParentID: lead.ID, Kind: "sub", Role: "researcher", Status: "running"}
	if err := e.st.CreateThread(h); err != nil {
		t.Fatal(err)
	}
	set := func(items string) {
		if err := e.st.SetTodos(h.ID, []byte(items)); err != nil {
			t.Fatal(err)
		}
	}
	set(`[{"content":"Read the code","status":"completed"},{"content":"Write tests","status":"pending"},{"content":"Report to the coordinator","status":"pending"}]`)
	if _, err := call(t, e, h, "report", `{"result":"Done"}`); err == nil || !strings.Contains(err.Error(), "Write tests") || strings.Contains(err.Error(), "Report to") {
		t.Fatalf("open work: %v", err)
	}
	set(`[{"content":"Read the code","status":"completed"},{"content":"Report to the coordinator","status":"in_progress"},{"content":"Send final report","status":"pending"}]`)
	if _, err := call(t, e, h, "report", `{"result":"Done"}`); err != nil {
		t.Fatalf("only the report open: %v", err)
	}
	if open := e.unfinishedTodos(h); len(open) != 0 {
		t.Errorf("still open: %v", open)
	}
	raw, _ := e.st.Todos(h.ID)
	if strings.Contains(string(raw), "pending") || strings.Contains(string(raw), "in_progress") {
		t.Errorf("the report's items weren't ticked: %s", raw)
	}
	if evs, _ := e.st.RecentEvents(h.ID, []string{"todo_update"}, 1); len(evs) != 1 {
		t.Error("the apps weren't told")
	}
	for _, s := range []string{"Report", "report findings", "Final report", "Write the report", "Draft report and recommendation", "switchboard_report", "Report back to parent"} {
		if !reportTodo.MatchString(s) {
			t.Errorf("%q isn't taken for the report", s)
		}
	}
	for _, s := range []string{"Reporting dashboard: add a chart", "Fix the report generator", "Write tests"} {
		if reportTodo.MatchString(s) {
			t.Errorf("%q is taken for the report", s)
		}
	}
}
