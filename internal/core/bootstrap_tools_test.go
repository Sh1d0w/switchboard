package core

import (
	"encoding/base64"
	"encoding/json"
	"strings"
	"testing"
	"time"

	"switchboard/internal/store"
)

func bootstrapInbox(t *testing.T, e *Engine) []store.InboxItem {
	t.Helper()
	items, _ := e.st.Inbox(true)
	var out []store.InboxItem
	for _, it := range items {
		if strings.Contains(it.Body, `"action":"bootstrap_save"`) {
			out = append(out, it)
		}
	}
	return out
}

// waitMail waits for the chat's next message from Switchboard that contains want.
func waitMail(t *testing.T, e *Engine, threadID, want string) string {
	t.Helper()
	deadline := time.Now().Add(20 * time.Second)
	var seen []string
	for time.Now().Before(deadline) {
		ms, _ := e.st.TakeMail(threadID, 20, false)
		for _, m := range ms {
			seen = append(seen, m.Body)
			if strings.Contains(m.Body, want) {
				return m.Body
			}
		}
		time.Sleep(50 * time.Millisecond)
	}
	t.Fatalf("no message with %q; got %q", want, seen)
	return ""
}

func TestBootstrapToolsProposeApproveAndBuild(t *testing.T) {
	installFakeDocker(t) // the approval rebuilds the image: never the real Docker
	e := newTestEngine(t)
	p := &store.Project{Name: "bs", Bootstrap: "apt-get update\napt-get install -y jq\n", Env: map[string]string{"JAVA_HOME": "/opt/jdk"}}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	_ = e.st.PutSecret(p.ID, "NPM_TOKEN", "super-secret-value", "build")
	th := &store.Thread{ProjectID: p.ID, Kind: "chat"}
	if err := e.st.CreateThread(th); err != nil {
		t.Fatal(err)
	}
	offered := map[string]bool{}
	for _, d := range e.toolsFor(th) {
		offered[d.Name] = true
	}
	if !offered["project_bootstrap"] || !offered["project_bootstrap_save"] {
		t.Fatal("bootstrap tools not offered")
	}

	// reading: the script, secret names (never values), variables, the masked log
	p.BuildLog = "step 1\nleaked super-secret-value here\nE: boom\n"
	p.BuildStatus = "failed"
	_ = e.st.UpdateProject(p)
	out, err := tool(t, e, th, "project_bootstrap", nil)
	if err != nil {
		t.Fatal(err)
	}
	for _, want := range []string{"apt-get install -y jq", "NPM_TOKEN", "JAVA_HOME", "E: boom", "last image build: failed"} {
		if !strings.Contains(out, want) {
			t.Errorf("read lacks %q:\n%s", want, out)
		}
	}
	if strings.Contains(out, "super-secret-value") {
		t.Errorf("secret value in the read:\n%s", out)
	}

	// proposing saves nothing; the card carries a diff and the build secrets' names
	next := "apt-get update\napt-get install -y jq ripgrep\n"
	if _, err := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": next, "reason": "add rg"}); err != nil {
		t.Fatal(err)
	}
	if q, _ := e.st.Project(p.ID); q.Bootstrap != p.Bootstrap {
		t.Fatal("saved before the user approved")
	}
	evs, _ := e.st.Events(p.ID, th.ID, 0, 100)
	var card map[string]any
	for _, ev := range evs {
		if ev.Type == "approval" {
			_ = json.Unmarshal(ev.Payload, &card)
		}
	}
	if card["action"] != "bootstrap_save" || card["op"] != "edit" || !strings.Contains(card["diff"].(string), "-apt-get install -y jq\n+apt-get install -y jq ripgrep\n") {
		t.Fatalf("card: %v", card)
	}
	if names, _ := card["build_secrets"].([]any); len(names) != 1 || names[0] != "NPM_TOKEN" {
		t.Errorf("build secrets on the card: %v", card["build_secrets"])
	}

	// a newer proposal replaces the waiting one
	if _, err := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": next + "rg --version\n", "reason": "verify rg"}); err != nil {
		t.Fatal(err)
	}
	items := bootstrapInbox(t, e)
	if len(items) != 1 || !strings.Contains(items[0].Body, "verify rg") {
		t.Fatalf("waiting proposals: %+v", items)
	}

	// approving builds the image first, then saves the script; the agent hears it as a note
	if err := e.AnswerInbox(items[0].ID, "approve"); err != nil {
		t.Fatal(err)
	}
	waitMail(t, e, th.ID, "[Approved by the user] Saved the bootstrap script")
	if q, _ := e.st.Project(p.ID); q.Bootstrap != next+"rg --version\n" || q.BuildStatus != "ready" || q.Image == "" {
		t.Fatalf("not saved: %+v", q)
	}

	// a proposal made against a script that changed since is not saved
	if _, err := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": "echo a\n", "reason": "r"}); err != nil {
		t.Fatal(err)
	}
	q, _ := e.st.Project(p.ID)
	q.Bootstrap = "echo user\n"
	_ = e.st.UpdateProject(q)
	items = bootstrapInbox(t, e)
	if err := e.AnswerInbox(items[0].ID, "approve"); err != nil {
		t.Fatal(err)
	}
	if q, _ := e.st.Project(p.ID); q.Bootstrap != "echo user\n" {
		t.Fatalf("stale proposal saved: %q", q.Bootstrap)
	}
	waitMail(t, e, th.ID, "changed after you proposed")

	// a new build secret since the proposal: the card didn't name it, so it's stale too
	if _, err := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": "echo b\n", "reason": "r"}); err != nil {
		t.Fatal(err)
	}
	_ = e.st.PutSecret(p.ID, "PIP_TOKEN", "another-secret-value", "build")
	e.InvalidateSecrets(p.ID)
	items = bootstrapInbox(t, e)
	_ = e.AnswerInbox(items[0].ID, "approve")
	waitMail(t, e, th.ID, "changed after you proposed")

	// a script that doesn't build is not saved; the agent gets this build's log, masked
	t.Setenv("FAKE_DOCKER_BUILD_FAIL", "#7 0.1 printing super-secret-value\n#7 0.2 "+base64.StdEncoding.EncodeToString([]byte("super-secret-value"))+"\n```\nE: Unable to locate package nope")
	if _, err := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": "apt-get install -y nope\n", "reason": "r"}); err != nil {
		t.Fatal(err)
	}
	items = bootstrapInbox(t, e)
	_ = e.AnswerInbox(items[0].ID, "approve")
	msg := waitMail(t, e, th.ID, "didn't build")
	if strings.Contains(msg, "super-secret-value") || strings.Contains(msg, "c3VwZXItc2VjcmV0LXZhbHVl") || !strings.Contains(msg, "Unable to locate package") {
		t.Errorf("failure message: %s", msg)
	}
	if strings.Contains(msg, "\n```") {
		t.Errorf("log can end its quote: %s", msg)
	}
	if q, _ := e.st.Project(p.ID); q.Bootstrap != "echo user\n" {
		t.Fatalf("a failing script was saved: %q", q.Bootstrap)
	}
	t.Setenv("FAKE_DOCKER_BUILD_FAIL", "")

	// a secret's value in the script is refused (the card would show it masked)
	if _, err := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": "echo super-secret-value\n", "reason": "r"}); err == nil {
		t.Error("a script with a secret's value was proposed")
	}
	if _, err := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": "echo \u202ehi\n", "reason": "r"}); err == nil {
		t.Error("a script with a bidi override was proposed")
	}

	// declining, and clearing needs clear=true
	if _, err := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": "", "reason": "r"}); err == nil {
		t.Error("empty script proposed without clear")
	}
	if _, err := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": "", "clear": true, "reason": "drop it"}); err != nil {
		t.Fatal(err)
	}
	items = bootstrapInbox(t, e)
	if err := e.AnswerInbox(items[0].ID, "deny"); err != nil {
		t.Fatal(err)
	}
	if q, _ := e.st.Project(p.ID); q.Bootstrap != "echo user\n" {
		t.Fatal("declined proposal saved")
	}
	waitMail(t, e, th.ID, "declined")
	if out, _ := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": "echo user", "reason": "r"}); !strings.Contains(out, "nothing to change") {
		t.Errorf("same script: %s", out)
	}
}

func TestBootstrapSaveNotInAutomationRuns(t *testing.T) {
	e := newTestEngine(t)
	p := &store.Project{Name: "bs"}
	_ = e.st.CreateProject(p)
	th := &store.Thread{ProjectID: p.ID, Kind: "chat", Automation: "au_1"}
	_ = e.st.CreateThread(th)
	for _, d := range e.toolsFor(th) {
		if d.Name == "project_bootstrap_save" {
			t.Fatal("offered to an automation's run")
		}
	}
	if _, err := tool(t, e, th, "project_bootstrap_save", map[string]any{"script": "echo", "reason": "r"}); err == nil {
		t.Fatal("an automation's run proposed a script")
	}
	// nor an agent that run started
	sub := &store.Thread{ProjectID: p.ID, Kind: "sub", ParentID: th.ID}
	_ = e.st.CreateThread(sub)
	for _, d := range e.toolsFor(sub) {
		if d.Name == "project_bootstrap_save" {
			t.Fatal("offered to an automation run's agent")
		}
	}
}

func TestLineDiff(t *testing.T) {
	a := "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n"
	b := "1\n2\nthree\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n"
	got := lineDiff(a, b, 2)
	want := "@@ -1,5 +1,5 @@\n 1\n 2\n-3\n+three\n 4\n 5\n@@ -11,2 +11,3 @@\n 11\n 12\n+13\n"
	if got != want {
		t.Errorf("diff:\n%s\nwant:\n%s", got, want)
	}
	if got := lineDiff("", "a\nb\n", 3); got != "@@ -0,0 +1,2 @@\n+a\n+b\n" {
		t.Errorf("from empty: %q", got)
	}
	if got := lineDiff("a\nb\nc\n", "a\nc\n", 3); got != "@@ -1,3 +1,2 @@\n a\n-b\n c\n" {
		t.Errorf("deletion: %q", got)
	}
	// changes closer than twice the context share one hunk
	if got := lineDiff("1\n2\n3\n4\n5\n6\n", "x\n2\n3\n4\n5\ny\n", 2); got != "@@ -1,6 +1,6 @@\n-1\n+x\n 2\n 3\n 4\n 5\n-6\n+y\n" {
		t.Errorf("merged hunk: %q", got)
	}
	if got := lineDiff("a\n", "a\n", 3); got != "" {
		t.Errorf("same: %q", got)
	}
}
