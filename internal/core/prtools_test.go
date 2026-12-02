package core

import (
	"context"
	"encoding/base64"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"switchboard/internal/store"
)

func TestUpdatePRAndUploadGitHub(t *testing.T) {
	var patched map[string]any
	var uploadQuery, uploadAuth string
	var uploaded []byte
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		b, _ := io.ReadAll(r.Body)
		switch {
		case r.Method == "PATCH" && r.URL.Path == "/repos/me/app/pulls/7":
			_ = json.Unmarshal(b, &patched)
			_, _ = w.Write([]byte(`{"html_url":"https://github.com/me/app/pull/7"}`))
		case r.Method == "GET" && (r.URL.Path == "/repos/me/app" || r.URL.Path == "/repos/me/other"):
			_, _ = w.Write([]byte(`{"id":4242}`))
		case r.Method == "POST" && r.URL.Path == "/user-attachments/assets":
			uploadQuery, uploadAuth, uploaded = r.URL.RawQuery, r.Header.Get("Authorization"), b
			w.WriteHeader(201)
			_, _ = w.Write([]byte(`{"url":"https://github.com/user-attachments/assets/abc-123"}`))
		default:
			w.WriteHeader(404)
		}
	}))
	defer srv.Close()
	oldAPI, oldUp := githubAPI, githubUploads
	githubAPI, githubUploads = srv.URL, srv.URL
	defer func() { githubAPI, githubUploads = oldAPI, oldUp }()
	ctx := context.Background()
	h := ghHeaders("tok", "token")

	out, err := githubUpdatePR(ctx, srv.URL+"/repos/me/app", h, 7, "", "new body")
	if err != nil || !strings.Contains(out, "pull/7") {
		t.Fatalf("update: %v %q", err, out)
	}
	if patched["body"] != "new body" || patched["title"] != nil || patched["state"] != nil {
		t.Fatalf("patch body: %v", patched)
	}

	name, data, err := imageUpload("/work/.scratch/My Shot!.png", base64.StdEncoding.EncodeToString([]byte("PNG")))
	if err != nil || !strings.HasSuffix(name, "-My-Shot.png") {
		t.Fatalf("imageUpload: %v %q", err, name)
	}
	out, err = githubUploadImage(ctx, "me", "app", h, name, data)
	if err != nil || !strings.Contains(out, "![") || !strings.Contains(out, "(https://github.com/user-attachments/assets/abc-123)") {
		t.Fatalf("upload: %v %q", err, out)
	}
	if string(uploaded) != "PNG" || uploadAuth == "" || !strings.Contains(uploadQuery, "repository_id=4242") || !strings.Contains(uploadQuery, "content_type=image%2Fpng") {
		t.Fatalf("upload request: %q %q %q", uploadQuery, uploadAuth, uploaded)
	}
	// refused (an app token, say): a clear error, nothing else tried
	githubUploads = srv.URL + "/nope"
	if _, err := githubUploadImage(ctx, "me", "app", h, name, data); err == nil || !strings.Contains(err.Error(), "refused") {
		t.Fatalf("refusal: %v", err)
	}
	// refused for good (404): later uploads to that repository fail at once, without a request;
	// another repository still tries
	e := newTestEngine(t)
	if _, err := e.uploadGitHub(ctx, "me", "app", "tok", h, name, data); err == nil || !strings.Contains(err.Error(), "HTTP 404") {
		t.Fatalf("first refusal: %v", err)
	}
	githubUploads = srv.URL // (it would work now: it isn't asked)
	uploaded = nil
	if _, err := e.uploadGitHub(ctx, "Me", "App", "tok", h, name, data); err == nil || !strings.Contains(err.Error(), "don't try again") || uploaded != nil {
		t.Fatalf("second try: %v (uploaded %q)", err, uploaded)
	}
	if out, err := e.uploadGitHub(ctx, "me", "other", "tok", h, name, data); err != nil || !strings.Contains(out, "![") {
		t.Fatalf("another repository: %v %q", err, out)
	}
	if out, err := e.uploadGitHub(ctx, "me", "app", "new-token", h, name, data); err != nil || !strings.Contains(out, "![") {
		t.Fatalf("another token (GitHub reconnected): %v %q", err, out)
	}
	// a rate limit or a bad file isn't remembered
	if (&uploadRefusal{code: 403}).permanent() || (&uploadRefusal{code: 422}).permanent() || strings.Contains((&uploadRefusal{code: 502}).Error(), "don't try again") {
		t.Fatal("a passing refusal taken for good")
	}
}

func TestUpdateMRAndUploadGitLab(t *testing.T) {
	var putIn map[string]any
	var gotFile string
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		if r.Header.Get("PRIVATE-TOKEN") != "tok" {
			w.WriteHeader(401)
			return
		}
		switch {
		case r.Method == "PUT" && strings.HasSuffix(r.URL.Path, "/merge_requests/5"):
			b, _ := io.ReadAll(r.Body)
			_ = json.Unmarshal(b, &putIn)
			_, _ = w.Write([]byte(`{"web_url":"https://gl/me/app/-/merge_requests/5"}`))
		case r.Method == "POST" && strings.HasSuffix(r.URL.Path, "/uploads"):
			f, hdr, err := r.FormFile("file")
			if err != nil {
				w.WriteHeader(400)
				return
			}
			b, _ := io.ReadAll(f)
			gotFile = hdr.Filename + ":" + string(b)
			w.WriteHeader(201)
			_, _ = w.Write([]byte(`{"markdown":"![x](/uploads/s3cr3t/x.png)"}`))
		default:
			w.WriteHeader(404)
		}
	}))
	defer srv.Close()
	ctx := context.Background()
	h := map[string]string{"PRIVATE-TOKEN": "tok"}
	base := srv.URL + "/api/v4/projects/me%2Fapp"
	out, err := gitlabUpdateMR(ctx, base, h, 5, "T", "D")
	if err != nil || putIn["title"] != "T" || putIn["description"] != "D" || putIn["state_event"] != nil {
		t.Fatalf("update: %v %q %v", err, out, putIn)
	}
	out, err = gitlabUploadImage(ctx, base, h, "x.png", []byte("PNG"))
	if err != nil || !strings.Contains(out, "/uploads/s3cr3t/x.png") || gotFile != "x.png:PNG" {
		t.Fatalf("upload: %v %q %q", err, out, gotFile)
	}
}

func TestImageUploadValidation(t *testing.T) {
	if _, _, err := imageUpload("/work/a.svg", base64.StdEncoding.EncodeToString([]byte("x"))); err == nil {
		t.Fatal("svg accepted")
	}
	if _, _, err := imageUpload("/work/a.png", ""); err == nil {
		t.Fatal("empty accepted")
	}
	big := base64.StdEncoding.EncodeToString(make([]byte, maxPRImage+1))
	if _, _, err := imageUpload("/work/a.png", big); err == nil {
		t.Fatal("oversized accepted")
	}
}

// A pull request tool with no repository named takes the chat's only one, or the only one its
// branch has commits in (the runner says which: branch_repos); otherwise the error lists them.
func TestPRToolDefaultRepo(t *testing.T) {
	e := newTestEngine(t)
	p := &store.Project{Name: "demo", Repos: []store.Repo{{Name: "app", URL: "https://github.com/me/app"}, {Name: "web", URL: "https://github.com/me/web"}}}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	h := &store.Thread{ProjectID: p.ID, Kind: "chat"}
	_ = e.st.CreateThread(h)
	upd := func(th *store.Thread, extra string) string {
		_, err := call(t, e, th, "update_pull_request", `{"number":3,"title":"x"`+extra+`}`)
		if err == nil {
			t.Fatalf("%s: no error", extra)
		}
		return err.Error()
	}
	for extra, want := range map[string]string{
		``:                                     "say which repository with repo: this chat works on app, web",
		`,"branch_repos":["web"]`:              "web is not connected to GitHub or GitLab", // (taken: the tool goes on with it)
		`,"branch_repos":["app","web"]`:        "this chat works on app, web; your branch has commits in app, web",
		`,"branch_repos":[]`:                   "your branch has no commits of its own in any of them yet",
		`,"branch_repos":["elsewhere"]`:        "your branch has no commits of its own in any of them yet",
		`,"repo":"app","branch_repos":["web"]`: "app is not connected",
	} {
		if got := upd(h, extra); !strings.Contains(got, want) {
			t.Errorf("%s: %q, want %q", extra, got, want)
		}
	}
	one := &store.Thread{ProjectID: p.ID, Kind: "sub", Repos: []string{"web"}}
	_ = e.st.CreateThread(one)
	if got := upd(one, ``); !strings.Contains(got, "web is not connected") {
		t.Errorf("a chat on one repository: %q", got)
	}
	if _, err := findRepo(p, ""); err == nil || !strings.Contains(err.Error(), "say which repository with repo: this project has app, web") {
		t.Errorf("findRepo: %v", err)
	}
	// a request named by its number says nothing of its repository: in a chat on several,
	// repo is needed (the branch's hint doesn't pick it; nor does a coordinator get a guess);
	// in a chat on one, that one
	lead := &store.Thread{ProjectID: p.ID, Kind: "orchestrator"}
	_ = e.st.CreateThread(lead)
	for _, th := range []*store.Thread{h, lead} {
		for _, tool := range []string{"merge_pull_request", "comment_pull_request", "read_pull_request", "set_pull_request_state", "list_pull_requests"} {
			_, err := call(t, e, th, tool, `{"number":3,"body":"x","state":"closed","branch_repos":["web"]}`)
			if err == nil || !strings.Contains(err.Error(), "say which repository with repo: a request's number doesn't tell which, and this chat works on app, web") {
				t.Errorf("%s in a %s on two repositories: %v", tool, th.Kind, err)
			}
		}
	}
	if _, err := call(t, e, one, "merge_pull_request", `{"number":3}`); err == nil || !strings.Contains(err.Error(), "web is not connected") {
		t.Errorf("merge in a chat on one repository: %v", err)
	}
}
