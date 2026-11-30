package core

import (
	"context"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"switchboard/internal/store"
)

// GitHub: draft <-> ready through GraphQL with the request's node id; close and reopen
// through REST; a merged request and a no-op say so.
func TestSetPRStateGitHub(t *testing.T) {
	var draft = true
	state, merged := "open", false
	var calls []string
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		b, _ := io.ReadAll(r.Body)
		calls = append(calls, r.Method+" "+r.URL.Path+" "+string(b))
		w.Header().Set("Content-Type", "application/json")
		switch {
		case r.Method == "GET" && r.URL.Path == "/repos/me/app/pulls/7":
			out, _ := json.Marshal(map[string]any{"node_id": "PR_x7", "state": state, "draft": draft, "merged": merged, "html_url": "https://github.com/me/app/pull/7"})
			_, _ = w.Write(out)
		case r.Method == "POST" && r.URL.Path == "/graphql":
			var q struct {
				Query     string         `json:"query"`
				Variables map[string]any `json:"variables"`
			}
			_ = json.Unmarshal(b, &q)
			if q.Variables["id"] != "PR_x7" {
				_, _ = w.Write([]byte(`{"errors":[{"message":"Could not resolve to a node"}]}`))
				return
			}
			draft = strings.Contains(q.Query, "convertPullRequestToDraft")
			_, _ = w.Write([]byte(`{"data":{}}`))
		case r.Method == "PATCH" && r.URL.Path == "/repos/me/app/pulls/7":
			var in struct{ State string }
			_ = json.Unmarshal(b, &in)
			state = in.State
			_, _ = w.Write([]byte(`{}`))
		default:
			w.WriteHeader(404)
		}
	}))
	defer srv.Close()
	base := srv.URL + "/repos/me/app"
	ctx := context.Background()
	h := ghHeaders("tok", "token")
	if out, err := githubSetPRState(ctx, base, h, 7, "ready"); err != nil || draft || !strings.Contains(out, "ready for review") {
		t.Fatalf("ready: %v %q draft=%v", err, out, draft)
	}
	if out, err := githubSetPRState(ctx, base, h, 7, "ready"); err != nil || !strings.Contains(out, "already") {
		t.Errorf("ready twice: %v %q", err, out)
	}
	if _, err := githubSetPRState(ctx, base, h, 7, "draft"); err != nil || !draft {
		t.Errorf("draft: %v draft=%v", err, draft)
	}
	if _, err := githubSetPRState(ctx, base, h, 7, "closed"); err != nil || state != "closed" {
		t.Errorf("close: %v %s", err, state)
	}
	if _, err := githubSetPRState(ctx, base, h, 7, "ready"); err == nil || !strings.Contains(err.Error(), "reopen it first") {
		t.Errorf("ready while closed: %v", err)
	}
	if _, err := githubSetPRState(ctx, base, h, 7, "open"); err != nil || state != "open" {
		t.Errorf("reopen: %v %s", err, state)
	}
	merged = true
	n := len(calls)
	if _, err := githubSetPRState(ctx, base, h, 7, "closed"); err == nil || !strings.Contains(err.Error(), "merged") || len(calls) != n+1 {
		t.Errorf("merged: %v, %d calls", err, len(calls)-n)
	}
	if got := githubGraphQL("https://api.github.com/repos/me/app"); got != "https://api.github.com/graphql" {
		t.Errorf("graphql url: %s", got)
	}
}

// GitLab: a draft is a title prefix; close and reopen are state events.
func TestSetMRStateGitLab(t *testing.T) {
	title, state := "Draft: Add caching", "opened"
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		switch {
		case r.Method == "GET" && strings.HasSuffix(r.URL.Path, "/merge_requests/5"):
			out, _ := json.Marshal(map[string]any{"title": title, "state": state, "draft": strings.HasPrefix(title, "Draft:"), "web_url": "https://gl.example/g/app/-/merge_requests/5"})
			_, _ = w.Write(out)
		case r.Method == "PUT" && strings.HasSuffix(r.URL.Path, "/merge_requests/5"):
			var in struct {
				Title      string `json:"title"`
				StateEvent string `json:"state_event"`
			}
			_ = json.NewDecoder(r.Body).Decode(&in)
			if in.Title != "" {
				title = in.Title
			}
			state = map[string]string{"close": "closed", "reopen": "opened", "": state}[in.StateEvent]
			_, _ = w.Write([]byte(`{}`))
		default:
			w.WriteHeader(404)
		}
	}))
	defer srv.Close()
	ctx := context.Background()
	h := map[string]string{"PRIVATE-TOKEN": "tok"}
	if _, err := gitlabSetMRState(ctx, srv.URL, h, 5, "ready"); err != nil || title != "Add caching" {
		t.Fatalf("ready: %v %q", err, title)
	}
	if _, err := gitlabSetMRState(ctx, srv.URL, h, 5, "draft"); err != nil || title != "Draft: Add caching" {
		t.Errorf("draft: %v %q", err, title)
	}
	if _, err := gitlabSetMRState(ctx, srv.URL, h, 5, "closed"); err != nil || state != "closed" {
		t.Errorf("close: %v %s", err, state)
	}
	if _, err := gitlabSetMRState(ctx, srv.URL, h, 5, "open"); err != nil || state != "opened" {
		t.Errorf("reopen: %v %s", err, state)
	}
	for _, tt := range []string{"[Draft] X", "(Draft) X", "WIP: X", "draft - X"} {
		if got := gitlabDraftPrefix.ReplaceAllString(tt, ""); got != "X" {
			t.Errorf("%q -> %q", tt, got)
		}
	}
}

// Back to draft is anyone's; ready, close and reopen need the user's say-so for the turn:
// their own words (a top-level chat) or the PR permission (passed on to an agent).
func TestSetPRStatePermission(t *testing.T) {
	e := newTestEngine(t)
	p := &store.Project{Name: "demo"}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	lead := &store.Thread{ProjectID: p.ID, Kind: "orchestrator"}
	_ = e.st.CreateThread(lead)
	agent := &store.Thread{ProjectID: p.ID, Kind: "sub", ParentID: lead.ID}
	_ = e.st.CreateThread(agent)
	for _, th := range []*store.Thread{lead, agent} {
		if err := e.prStateAllowed(th, "app", 7, "draft"); err != nil {
			t.Errorf("%s: draft refused: %v", th.Kind, err)
		}
		for _, s := range []string{"ready", "closed", "open"} {
			if err := e.prStateAllowed(th, "app", 7, s); err == nil || !strings.Contains(err.Error(), "only the user") {
				t.Errorf("%s: %s without the user: %v", th.Kind, s, err)
			}
		}
	}
	// the user writes to the coordinator: it may; the agent hears it only through a grant
	take := func(th *store.Thread, m *store.Mail) {
		t.Helper()
		if err := e.st.PutMail(m); err != nil {
			t.Fatal(err)
		}
		ms, _ := e.st.TakeMail(th.ID, 10, true)
		ids := make([]int64, len(ms))
		for i, x := range ms {
			ids[i] = x.ID
		}
		if _, err := e.st.ConfirmMail(th.ID, ids); err != nil { // (as the turn starts: run_started)
			t.Fatal(err)
		}
	}
	take(lead, &store.Mail{ThreadID: lead.ID, FromThread: "user", Kind: "user", Body: "mark #7 ready"})
	if err := e.prStateAllowed(lead, "app", 7, "ready"); err != nil {
		t.Errorf("the user's own turn: %v", err)
	}
	take(agent, &store.Mail{ThreadID: agent.ID, FromThread: lead.ID, Kind: "agent", Body: "mark it ready"})
	if err := e.prStateAllowed(agent, "app", 7, "ready"); err == nil {
		t.Error("an agent's turn without the grant")
	}
	e.st.EndGrant(agent.ID)
	take(agent, &store.Mail{ThreadID: agent.ID, FromThread: lead.ID, Kind: "agent", Body: "mark it ready", Grant: store.Grant{PR: true}, PassedOn: true}) // (as send_message passes it on)
	if err := e.prStateAllowed(agent, "app", 7, "ready"); err != nil {
		t.Errorf("an agent with the PR grant passed on: %v", err)
	}
}
