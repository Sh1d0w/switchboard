package core

// Editing a pull request's title/description and uploading images for its markdown, from the
// control plane (tokens never enter containers). Restricted to the chat's repositories, like
// the issue tools. Draft/ready state, base branch and merge are deliberately not reachable here.

import (
	"bytes"
	"context"
	"crypto/rand"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"mime/multipart"
	"net/http"
	"net/url"
	"path"
	"regexp"
	"strconv"
	"strings"
	"time"

	"switchboard/internal/store"
)

var prToolDefs = []ToolDef{
	{"update_pull_request", "Change the title and/or description of a pull request (GitHub) or merge request (GitLab) on one of your repositories. The body replaces the whole description: read it first if you only want to add to it. To show an image in it, upload_image first and paste the markdown it returns.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "number": map[string]any{"type": "integer", "description": "Pull request / merge request number"}, "title": str("Optional: new title"), "body": str("Optional: new description (markdown), replaces the old one")}, "number")},
	{"upload_image", "Upload an image from your workspace (png, jpg, gif, webp; max 10 MB; path under /work) so a pull request description or comment can show it inline. Returns markdown to paste into update_pull_request, open_pull_request or comment_pull_request. Never commit screenshots to your branch for this.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "path": str("Absolute path under /work")}, "path")},
}

func init() { allTools = append(allTools, prToolDefs...) }

// The branch GitHub images are committed to: GitHub has no public API for PR attachments.
var prAssetsBranch = "switchboard-assets"

const maxPRImage = 10 << 20

var imageExts = map[string]string{".png": "image/png", ".jpg": "image/jpeg", ".jpeg": "image/jpeg", ".gif": "image/gif", ".webp": "image/webp"}

var unsafeName = regexp.MustCompile(`[^A-Za-z0-9._-]+`)

func (e *Engine) prTool(ctx context.Context, t *store.Thread, name string, a map[string]any) (string, error) {
	s := func(k string) string { v, _ := a[k].(string); return strings.TrimSpace(v) }
	var num int
	switch v := a["number"].(type) {
	case float64:
		num = int(v)
	case int:
		num = v
	case string:
		num, _ = strconv.Atoi(strings.TrimSpace(v))
	}
	var fileName string
	var data []byte
	switch name {
	case "update_pull_request":
		if num <= 0 {
			return "", fmt.Errorf("number is required")
		}
		if s("title") == "" && s("body") == "" {
			return "", fmt.Errorf("title or body is required")
		}
	case "upload_image":
		var err error
		if fileName, data, err = imageUpload(s("path"), s("data_b64")); err != nil {
			return "", err
		}
	default:
		return "", fmt.Errorf("unknown tool %q", name)
	}
	_, r, err := e.issueRepoFor(t, s("repo"))
	if err != nil {
		return "", err
	}
	c, token, err := e.hostToken(ctx, r)
	if err != nil {
		return "", err
	}
	switch c.Kind {
	case "github":
		owner, repo, ok := githubOwnerRepo(r.URL)
		if !ok {
			return "", fmt.Errorf("not a GitHub repository URL: %s", r.URL)
		}
		h := ghHeaders(token, "token")
		if name == "update_pull_request" {
			return githubUpdatePR(ctx, fmt.Sprintf("%s/repos/%s/%s", githubAPI, owner, repo), h, num, s("title"), s("body"))
		}
		return githubUploadImage(ctx, owner, repo, h, fileName, data)
	case "gitlab":
		p, err := gitlabProjectPath(c.BaseURL, r.URL)
		if err != nil {
			return "", err
		}
		h := map[string]string{"PRIVATE-TOKEN": token}
		base := strings.TrimRight(c.BaseURL, "/") + "/api/v4/projects/" + url.PathEscape(p)
		if name == "update_pull_request" {
			return gitlabUpdateMR(ctx, base, h, num, s("title"), s("body"))
		}
		return gitlabUploadImage(ctx, base, h, fileName, data)
	}
	return "", fmt.Errorf("unsupported connection %q", c.Kind)
}

// imageUpload validates an upload's name and bytes and returns a safe file name.
func imageUpload(p, b64 string) (string, []byte, error) {
	ext := strings.ToLower(path.Ext(p))
	if _, ok := imageExts[ext]; !ok {
		return "", nil, fmt.Errorf("only png, jpg, gif and webp images can be uploaded")
	}
	data, err := base64.StdEncoding.DecodeString(b64)
	if err != nil || len(data) == 0 {
		return "", nil, fmt.Errorf("could not read %s", p)
	}
	if len(data) > maxPRImage {
		return "", nil, fmt.Errorf("image too large (max 10 MB)")
	}
	base := strings.Trim(unsafeName.ReplaceAllString(strings.TrimSuffix(path.Base(p), path.Ext(p)), "-"), "-.")
	if base == "" {
		base = "image"
	}
	if len(base) > 60 {
		base = base[:60]
	}
	rb := make([]byte, 4)
	_, _ = rand.Read(rb)
	return fmt.Sprintf("%s-%s-%s%s", time.Now().UTC().Format("20060102-150405"), hex.EncodeToString(rb), base, ext), data, nil
}

// ---------- GitHub ----------

func githubUpdatePR(ctx context.Context, base string, h map[string]string, num int, title, body string) (string, error) {
	in := map[string]any{}
	if title != "" {
		in["title"] = title
	}
	if body != "" {
		in["body"] = body
	}
	var pr struct {
		HTMLURL string `json:"html_url"`
	}
	if err := httpJSON(ctx, "PATCH", fmt.Sprintf("%s/pulls/%d", base, num), h, in, &pr); err != nil {
		return "", err
	}
	return fmt.Sprintf("Updated PR #%d: %s", num, pr.HTMLURL), nil
}

func githubUploadImage(ctx context.Context, owner, repo string, h map[string]string, name string, data []byte) (string, error) {
	base := fmt.Sprintf("%s/repos/%s/%s", githubAPI, owner, repo)
	branch := prAssetsBranch
	// Make sure the assets branch exists (from the default branch's head).
	if err := httpJSON(ctx, "GET", base+"/git/ref/heads/"+url.PathEscape(branch), h, nil, nil); err != nil {
		var info struct {
			DefaultBranch string `json:"default_branch"`
		}
		if err := httpJSON(ctx, "GET", base, h, nil, &info); err != nil {
			return "", err
		}
		var ref struct {
			Object struct {
				SHA string `json:"sha"`
			} `json:"object"`
		}
		if err := httpJSON(ctx, "GET", base+"/git/ref/heads/"+url.PathEscape(info.DefaultBranch), h, nil, &ref); err != nil {
			return "", err
		}
		if err := httpJSON(ctx, "POST", base+"/git/refs", h, map[string]any{"ref": "refs/heads/" + branch, "sha": ref.Object.SHA}, nil); err != nil &&
			!strings.Contains(err.Error(), "already exists") { // another agent made it meanwhile
			return "", fmt.Errorf("could not create the %s branch for images: %w", branch, err)
		}
	}
	p := "pr-assets/" + name
	in := map[string]any{"message": "Add PR image " + name + " [skip ci]", "content": base64.StdEncoding.EncodeToString(data), "branch": branch}
	if err := httpJSON(ctx, "PUT", base+"/contents/"+p, h, in, nil); err != nil {
		return "", fmt.Errorf("could not upload the image: %w", err)
	}
	// github.com/…/blob/…?raw=true (not raw.githubusercontent.com) so it renders for anyone who can
	// see a private repository.
	u := fmt.Sprintf("https://github.com/%s/%s/blob/%s/%s?raw=true", owner, repo, branch, p)
	return fmt.Sprintf("Uploaded. Paste this markdown into the pull request description or a comment:\n\n![%s](%s)", name, u), nil
}

// ---------- GitLab ----------

func gitlabUpdateMR(ctx context.Context, base string, h map[string]string, num int, title, body string) (string, error) {
	in := map[string]any{}
	if title != "" {
		in["title"] = title
	}
	if body != "" {
		in["description"] = body
	}
	var mr struct {
		WebURL string `json:"web_url"`
	}
	if err := httpJSON(ctx, "PUT", fmt.Sprintf("%s/merge_requests/%d", base, num), h, in, &mr); err != nil {
		return "", err
	}
	return fmt.Sprintf("Updated MR #%d: %s", num, mr.WebURL), nil
}

func gitlabUploadImage(ctx context.Context, base string, h map[string]string, name string, data []byte) (string, error) {
	var buf bytes.Buffer
	mw := multipart.NewWriter(&buf)
	fw, err := mw.CreateFormFile("file", name)
	if err != nil {
		return "", err
	}
	_, _ = fw.Write(data)
	_ = mw.Close()
	req, err := http.NewRequestWithContext(ctx, "POST", base+"/uploads", &buf)
	if err != nil {
		return "", err
	}
	req.Header.Set("Content-Type", mw.FormDataContentType())
	req.Header.Set("Accept", "application/json")
	for k, v := range h {
		req.Header.Set(k, v)
	}
	resp, err := gitHostClient.Do(req)
	if err != nil {
		return "", err
	}
	defer resp.Body.Close()
	b, _ := io.ReadAll(io.LimitReader(resp.Body, 1<<20))
	var out struct {
		Markdown string `json:"markdown"`
		Message  any    `json:"message"`
	}
	_ = json.Unmarshal(b, &out)
	if resp.StatusCode >= 300 || out.Markdown == "" {
		return "", fmt.Errorf("could not upload the image: HTTP %d %v", resp.StatusCode, out.Message)
	}
	return "Uploaded. Paste this markdown into the merge request description or a comment (it only works in this project):\n\n" + out.Markdown, nil
}
