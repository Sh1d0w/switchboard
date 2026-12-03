package api

import (
	"bufio"
	"context"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"switchboard/internal/auth"
	"switchboard/internal/store"
)

// userSession makes a person who isn't an admin and signs them in.
func userSession(t *testing.T, st *store.Store, name string) (string, *store.User) {
	t.Helper()
	u := &store.User{Name: name}
	if err := st.CreateUser(u, testHash()); err != nil {
		t.Fatal(err)
	}
	tok, hash := auth.NewToken(auth.SessionPrefix)
	if _, err := st.CreateSession(u.ID, store.SessionDesktop, "test", hash); err != nil {
		t.Fatal(err)
	}
	return tok, u
}

func getList(t *testing.T, h http.Handler, path, token string) []map[string]any {
	t.Helper()
	req := httptest.NewRequest("GET", path, nil)
	req.Header.Set("Authorization", "Bearer "+token)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != 200 {
		t.Fatalf("%s: %d %s", path, rec.Code, rec.Body)
	}
	var out []map[string]any
	if err := json.Unmarshal(rec.Body.Bytes(), &out); err != nil {
		t.Fatalf("%s: %v", path, err)
	}
	return out
}

func idsOf(l []map[string]any, key string) []string {
	var out []string
	for _, x := range l {
		out = append(out, x[key].(string))
	}
	return out
}

// Someone who isn't an admin sees and does only what their role in each project allows.
func TestProjectRoles(t *testing.T) {
	_, h, e := plainAPI(t)
	st := e.Store()
	admin := adminSession(t, st, "boss")
	tok, dev := userSession(t, st, "dev")
	mine, other := &store.Project{Name: "mine"}, &store.Project{Name: "other"}
	for _, p := range []*store.Project{mine, other} {
		if err := st.CreateProject(p); err != nil {
			t.Fatal(err)
		}
	}
	myChat, otherChat := &store.Thread{ProjectID: mine.ID, Kind: "chat"}, &store.Thread{ProjectID: other.ID, Kind: "chat"}
	for _, th := range []*store.Thread{myChat, otherChat} {
		if err := st.CreateThread(th); err != nil {
			t.Fatal(err)
		}
	}

	// no membership: nothing
	if l := getList(t, h, "/api/v1/projects", tok); len(l) != 0 {
		t.Fatalf("a stranger sees projects: %v", idsOf(l, "id"))
	}
	if c, _ := call(t, h, "GET", "/api/v1/projects/"+mine.ID, tok, nil); c != 403 {
		t.Fatalf("a stranger opened a project: %d", c)
	}
	if c, _ := call(t, h, "POST", "/api/v1/projects", tok, map[string]any{"name": "x"}); c != 403 {
		t.Fatalf("a user created a project while only admins may: %d", c)
	}

	// a maintainer adds dev as a viewer: reads, can't write
	if c, out := call(t, h, "PUT", "/api/v1/projects/"+mine.ID+"/members/"+dev.ID, admin, map[string]any{"role": "viewer"}); c != 200 {
		t.Fatalf("add member %d %v", c, out)
	}
	if l := getList(t, h, "/api/v1/projects", tok); len(l) != 1 || l[0]["id"] != mine.ID {
		t.Fatalf("projects for a viewer: %v", idsOf(l, "id"))
	}
	if l := getList(t, h, "/api/v1/threads", tok); len(l) != 1 || l[0]["id"] != myChat.ID {
		t.Fatalf("chats for a viewer: %v", idsOf(l, "id"))
	}
	if c, _ := call(t, h, "GET", "/api/v1/threads/"+myChat.ID, tok, nil); c != 200 {
		t.Fatalf("a viewer can't read a chat of the project: %d", c)
	}
	if c, _ := call(t, h, "GET", "/api/v1/threads/"+otherChat.ID, tok, nil); c != 403 {
		t.Fatalf("a chat of another project: %d", c)
	}
	if c, _ := call(t, h, "PATCH", "/api/v1/threads/"+myChat.ID, tok, map[string]any{"title": "t"}); c != 403 {
		t.Fatalf("a viewer renamed a chat: %d", c)
	}
	if c, _ := call(t, h, "GET", "/api/v1/projects/"+mine.ID+"/members", tok, nil); c != 200 {
		t.Fatalf("members list for a viewer: %d", c)
	}

	// a member works in chats, but can't grant a push or answer an approval
	if c, _ := call(t, h, "PUT", "/api/v1/projects/"+mine.ID+"/members/"+dev.ID, admin, map[string]any{"role": "member"}); c != 200 {
		t.Fatal("role change")
	}
	if c, _ := call(t, h, "PATCH", "/api/v1/threads/"+myChat.ID, tok, map[string]any{"title": "t"}); c != 200 {
		t.Fatalf("a member can't rename a chat: %d", c)
	}
	if c, out := call(t, h, "POST", "/api/v1/threads/"+myChat.ID+"/messages", tok, map[string]any{"text": "push it", "grant": map[string]bool{"push": true}}); c != 403 {
		t.Fatalf("a member granted a push: %d %v", c, out)
	}
	if c, _ := call(t, h, "PUT", "/api/v1/projects/"+mine.ID+"/members/"+dev.ID, tok, map[string]any{"role": "maintainer"}); c != 403 {
		t.Fatalf("a member promoted themselves: %d", c)
	}
	approval := &store.InboxItem{ProjectID: mine.ID, ThreadID: myChat.ID, Kind: "approval", Body: `{"action":"push"}`}
	question := &store.InboxItem{ProjectID: mine.ID, ThreadID: myChat.ID, Kind: "question", Body: "which?"}
	foreign := &store.InboxItem{ProjectID: other.ID, ThreadID: otherChat.ID, Kind: "question", Body: "?"}
	for _, it := range []*store.InboxItem{approval, question, foreign} {
		if err := st.PutInbox(it); err != nil {
			t.Fatal(err)
		}
	}
	if l := getList(t, h, "/api/v1/inbox", tok); len(l) != 2 {
		t.Fatalf("inbox for a member: %v", idsOf(l, "id"))
	}
	if c, _ := call(t, h, "POST", "/api/v1/inbox/"+approval.ID+"/answer", tok, map[string]any{"text": "approve"}); c != 403 {
		t.Fatalf("a member answered an approval: %d", c)
	}
	if c, out := call(t, h, "POST", "/api/v1/inbox/"+question.ID+"/answer", tok, map[string]any{"text": "that one"}); c != 200 {
		t.Fatalf("a member can't answer a question: %d %v", c, out)
	}
	if c, _ := call(t, h, "POST", "/api/v1/inbox/"+foreign.ID+"/answer", tok, map[string]any{"text": "x"}); c != 403 {
		t.Fatalf("answered another project's question: %d", c)
	}
	// an automation names its project in the body: a maintainer's, not a member's
	auto := map[string]any{"project_id": mine.ID, "name": "nightly", "task": "t", "cron": "0 3 * * *", "mode": "chat"}
	if c, _ := call(t, h, "POST", "/api/v1/automations", tok, auto); c != 403 {
		t.Fatalf("a member made an automation: %d", c)
	}

	// removed: nothing again, at once
	if c, _ := call(t, h, "DELETE", "/api/v1/projects/"+mine.ID+"/members/"+dev.ID, admin, nil); c != 200 {
		t.Fatal("remove")
	}
	if l := getList(t, h, "/api/v1/threads", tok); len(l) != 0 {
		t.Fatalf("a removed member sees chats: %v", idsOf(l, "id"))
	}

	// admins may let everyone create projects; the creator maintains it
	if c, _ := call(t, h, "PUT", "/api/v1/settings/project-creators", admin, map[string]any{"who": "everyone"}); c != 200 {
		t.Fatal("project creators")
	}
	c, out := call(t, h, "POST", "/api/v1/projects", tok, map[string]any{"name": "devs"})
	if c != 201 && c != 200 {
		t.Fatalf("create project as a user: %d %v", c, out)
	}
	if role := st.Role(out["id"].(string), dev.ID); role != store.RoleMaintainer {
		t.Fatalf("the creator's role: %q", role)
	}
}

// An automation runs for its owner, and stops starting once they can't run it.
func TestAutomationOwner(t *testing.T) {
	_, h, e := plainAPI(t)
	st := e.Store()
	admin := adminSession(t, st, "boss")
	tok, dev := userSession(t, st, "dev")
	p := &store.Project{Name: "p"}
	if err := st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	if err := st.SetMember(p.ID, dev.ID, store.RoleMaintainer, "manual", ""); err != nil {
		t.Fatal(err)
	}
	c, out := call(t, h, "POST", "/api/v1/automations", tok, map[string]any{"project_id": p.ID, "name": "nightly", "task": "t", "cron": "0 3 * * *", "mode": "chat"})
	if c != 201 {
		t.Fatalf("maintainer's automation: %d %v", c, out)
	}
	id := out["id"].(string)
	if st.AutomationOwner(id) != dev.ID {
		t.Fatalf("owner %q", st.AutomationOwner(id))
	}
	if why := st.MayRun(p.ID, dev.ID); why != "" {
		t.Fatal(why)
	}
	if err := st.SetMember(p.ID, dev.ID, store.RoleMember, "manual", ""); err != nil {
		t.Fatal(err)
	}
	if why := st.MayRun(p.ID, dev.ID); !strings.Contains(why, "no longer a maintainer") {
		t.Fatalf("a demoted owner may still run it: %q", why)
	}
	// offboarding: what they own, handed to someone else
	c, out = call(t, h, "GET", "/api/v1/users/"+dev.ID+"/footprint", admin, nil)
	if c != 200 || len(out["automations"].([]any)) != 1 {
		t.Fatalf("footprint %d %v", c, out)
	}
	boss, _ := st.UserByName("boss")
	if c, out := call(t, h, "POST", "/api/v1/users/"+dev.ID+"/transfer", admin, map[string]any{"to": boss.ID}); c != 200 || out["automations"] != float64(1) {
		t.Fatalf("transfer %d %v", c, out)
	}
	if st.AutomationOwner(id) != boss.ID {
		t.Fatal("not transferred")
	}
}

// The event stream shows only the caller's projects, and stops showing one when they're
// removed from it.
func TestStreamOnlyShowsMyProjects(t *testing.T) {
	_, h, e := plainAPI(t)
	st := e.Store()
	adminSession(t, st, "boss")
	tok, dev := userSession(t, st, "dev")
	mine, other := &store.Project{Name: "mine"}, &store.Project{Name: "other"}
	for _, p := range []*store.Project{mine, other} {
		if err := st.CreateProject(p); err != nil {
			t.Fatal(err)
		}
	}
	if err := st.SetMember(mine.ID, dev.ID, store.RoleViewer, "manual", ""); err != nil {
		t.Fatal(err)
	}
	e.Emit(mine.ID, "", "test.mine", map[string]string{}, false)
	e.Emit(other.ID, "", "test.other", map[string]string{}, false)
	e.Emit("", "", "test.server", map[string]string{}, false)

	srv := httptest.NewServer(h)
	defer srv.Close()
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	req, _ := http.NewRequestWithContext(ctx, "GET", srv.URL+"/api/v1/stream", nil)
	req.Header.Set("Authorization", "Bearer "+tok)
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		t.Fatal(err)
	}
	defer resp.Body.Close()
	sc := bufio.NewScanner(resp.Body)
	var seen []string
	next := func(until string) {
		for sc.Scan() {
			line := sc.Text()
			if strings.HasPrefix(line, "data: ") {
				var ev store.Event
				if json.Unmarshal([]byte(line[6:]), &ev) == nil && ev.Type != "" {
					seen = append(seen, ev.Type)
					if ev.Type == until {
						return
					}
				}
			}
			if until == "ready" && strings.HasPrefix(line, "event: ready") {
				return
			}
		}
	}
	next("ready")
	if strings.Join(seen, ",") != "test.mine" {
		t.Fatalf("replayed %v", seen)
	}
	// live: the other project's event is skipped, and after removal so is mine
	e.Emit(other.ID, "", "test.other2", map[string]string{}, false)
	e.Emit(mine.ID, "", "test.mine2", map[string]string{}, false)
	next("test.mine2")
	if err := st.RemoveMember(mine.ID, dev.ID); err != nil {
		t.Fatal(err)
	}
	e.Emit(mine.ID, "", "test.mine3", map[string]string{}, false)
	e.Emit(mine.ID, "", "test.mine4", map[string]string{}, true) // ephemeral: also filtered
	cancel()
	next("")
	if strings.Join(seen, ",") != "test.mine,test.mine2" {
		t.Fatalf("stream showed %v", seen)
	}
}

// A stream ends when its sign-in does (here: signed out), at the next ping.
func TestStreamEndsWithItsSession(t *testing.T) {
	old := streamPing
	streamPing = 50 * time.Millisecond
	t.Cleanup(func() { streamPing = old })
	_, h, e := plainAPI(t)
	st := e.Store()
	adminSession(t, st, "boss")
	tok, _ := userSession(t, st, "dev")
	srv := httptest.NewServer(h)
	defer srv.Close()
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	req, _ := http.NewRequestWithContext(ctx, "GET", srv.URL+"/api/v1/stream", nil)
	req.Header.Set("Authorization", "Bearer "+tok)
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		t.Fatal(err)
	}
	defer resp.Body.Close()
	if c, _ := call(t, h, "POST", "/api/v1/auth/logout", tok, nil); c != 200 {
		t.Fatal("logout")
	}
	done := make(chan struct{})
	go func() { _, _ = io.Copy(io.Discard, resp.Body); close(done) }()
	select {
	case <-done:
	case <-ctx.Done():
		t.Fatal("the stream outlived its session")
	}
}

// A question whose Yes would let the agent merge a pull request is a maintainer's to answer.
func TestPRQuestionNeedsAMaintainer(t *testing.T) {
	_, h, e := plainAPI(t)
	st := e.Store()
	adminSession(t, st, "boss")
	tok, dev := userSession(t, st, "dev")
	p := &store.Project{Name: "p"}
	_ = st.CreateProject(p)
	th := &store.Thread{ProjectID: p.ID, Kind: "chat"}
	_ = st.CreateThread(th)
	_ = st.SetMember(p.ID, dev.ID, store.RoleMember, "manual", "")
	q := &store.InboxItem{ProjectID: p.ID, ThreadID: th.ID, Kind: "question", Body: "Merge #4?",
		Ask: json.RawMessage(`{"options":["Yes","No"],"pull_request":{"repo":"r","number":4,"action":"merge"}}`)}
	if err := st.PutInbox(q); err != nil {
		t.Fatal(err)
	}
	if c, _ := call(t, h, "POST", "/api/v1/inbox/"+q.ID+"/answer", tok, map[string]any{"text": "Yes"}); c != 403 {
		t.Fatalf("a member answered a pull-request question: %d", c)
	}
}
