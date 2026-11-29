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
		case r.Method == "GET" && r.URL.Path == "/repos/me/app":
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
