package core

// Issues and pull requests on a project's repositories, from the control plane (tokens never
// enter containers): reads, creates, comments, labels, close/reopen and merge, over GitHub
// and GitLab. Restricted to the repositories the chat works on.

import (
	"context"
	"encoding/json"
	"fmt"
	"net/url"
	"strconv"
	"strings"

	"switchboard/internal/store"
)

var issueToolDefs = []ToolDef{
	{"read_issue", "Read an issue on one of your repositories: title, state, labels, body and URL.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "number": map[string]any{"type": "integer", "description": "Issue number"}}, "number")},
	{"list_issues", "List issues on one of your repositories.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "state": map[string]any{"type": "string", "enum": []string{"open", "closed", "all"}, "description": "Default open"}, "labels": str("Optional: comma separated labels to filter by"), "limit": map[string]any{"type": "integer", "description": "Max results (default 20, max 100)"}})},
	{"create_issue", "Create an issue on one of your repositories.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "title": str("Title"), "body": str("Description (markdown)"), "labels": str("Optional: comma separated labels")}, "title")},
	{"comment_issue", "Comment on an issue on one of your repositories.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "number": map[string]any{"type": "integer", "description": "Issue number"}, "body": str("Comment text (markdown)")}, "number", "body")},
	{"set_issue_state", "Close or reopen an issue on one of your repositories.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "number": map[string]any{"type": "integer", "description": "Issue number"}, "state": map[string]any{"type": "string", "enum": []string{"open", "closed"}}}, "number", "state")},
	{"set_issue_labels", "Add or remove labels on an issue on one of your repositories.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "number": map[string]any{"type": "integer", "description": "Issue number"}, "add": str("Optional: comma separated labels to add"), "remove": str("Optional: comma separated labels to remove")}, "number")},
	{"read_pull_request", "Read a pull request (GitHub) or merge request (GitLab) on one of your repositories: title, state, head/base branches, URL.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "number": map[string]any{"type": "integer", "description": "Pull request / merge request number"}}, "number")},
	{"list_pull_requests", "List pull requests (GitHub) or merge requests (GitLab) on one of your repositories.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "state": map[string]any{"type": "string", "enum": []string{"open", "closed", "merged", "all"}, "description": "Default open"}, "limit": map[string]any{"type": "integer", "description": "Max results (default 20, max 100)"}})},
	{"comment_pull_request", "Comment on a pull request (GitHub) or merge request (GitLab) on one of your repositories.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "number": map[string]any{"type": "integer", "description": "Pull request / merge request number"}, "body": str("Comment text (markdown)")}, "number", "body")},
	{"merge_pull_request", "Merge a pull request (GitHub) or merge request (GitLab) on one of your repositories. Irreversible: use only when asked. Optional sha: the expected head commit; the merge is refused if the branch moved.",
		obj(map[string]any{"repo": str("Repository name; optional if the project has one"), "number": map[string]any{"type": "integer", "description": "Pull request / merge request number"}, "method": map[string]any{"type": "string", "enum": []string{"merge", "squash", "rebase"}, "description": "Merge method (default merge)"}, "sha": str("Optional: expected head SHA; the merge is refused if the branch moved")}, "number")},
}

func init() { allTools = append(allTools, issueToolDefs...) }

func (e *Engine) issueRepoFor(t *store.Thread, repoName string) (*store.Project, store.Repo, error) {
	p, r, err := e.gitRepo(t, repoName)
	if err != nil {
		return nil, store.Repo{}, err
	}
	if t.Repos != nil && !containsString(t.Repos, r.Name) {
		return nil, store.Repo{}, fmt.Errorf("%s is not one of the repositories this chat works on (%s)", r.Name, strings.Join(t.Repos, ", "))
	}
	if r.Conn == "" {
		return nil, store.Repo{}, fmt.Errorf("%s is not connected to GitHub or GitLab (Settings → Git)", r.Name)
	}
	return p, r, nil
}

func containsString(xs []string, s string) bool {
	for _, x := range xs {
		if x == s {
			return true
		}
	}
	return false
}

func labelList(s string) []string {
	var out []string
	for _, p := range strings.Split(s, ",") {
		if p = strings.TrimSpace(p); p != "" {
			out = append(out, p)
		}
	}
	return out
}

func (e *Engine) issueTool(ctx context.Context, t *store.Thread, name string, a map[string]any) (string, error) {
	s := func(k string) string { v, _ := a[k].(string); return strings.TrimSpace(v) }
	n := func(k string) int {
		switch v := a[k].(type) {
		case float64:
			return int(v)
		case int:
			return v
		case string:
			i, _ := strconv.Atoi(strings.TrimSpace(v))
			return i
		}
		return 0
	}
	p, r, err := e.issueRepoFor(t, s("repo"))
	if err != nil {
		return "", err
	}
	c, token, err := e.hostToken(ctx, r)
	if err != nil {
		return "", err
	}
	switch c.Kind {
	case "github":
		out, err := e.issueGitHub(ctx, p, r, token, name, a, s, n)
		if statusOf(err) == 403 {
			err = fmt.Errorf("%w%s", err, githubIssuesHint(c))
		}
		return out, err
	case "gitlab":
		return e.issueGitLab(ctx, p, r, c.BaseURL, token, name, a, s, n)
	}
	return "", fmt.Errorf("unsupported connection %q", c.Kind)
}

// ---------- GitHub ----------

func (e *Engine) issueGitHub(ctx context.Context, p *store.Project, r store.Repo, token, name string, a map[string]any, s func(string) string, n func(string) int) (string, error) {
	owner, repo, ok := githubOwnerRepo(r.URL)
	if !ok {
		return "", fmt.Errorf("not a GitHub repository URL: %s", r.URL)
	}
	h := ghHeaders(token, "token")
	base := fmt.Sprintf("%s/repos/%s/%s", githubAPI, owner, repo)
	limit := func() int {
		l := n("limit")
		if l <= 0 {
			l = 20
		}
		if l > 100 {
			l = 100
		}
		return l
	}
	switch name {
	case "read_issue", "comment_issue", "set_issue_state", "set_issue_labels":
		num := n("number")
		if num <= 0 {
			return "", fmt.Errorf("number is required")
		}
		var iss struct {
			Number  int    `json:"number"`
			Title   string `json:"title"`
			State   string `json:"state"`
			Body    string `json:"body"`
			HTMLURL string `json:"html_url"`
			Labels  []struct {
				Name string `json:"name"`
			} `json:"labels"`
		}
		if err := httpJSON(ctx, "GET", fmt.Sprintf("%s/issues/%d", base, num), h, nil, &iss); err != nil {
			return "", err
		}
		switch name {
		case "read_issue":
			var ls []string
			for _, l := range iss.Labels {
				ls = append(ls, l.Name)
			}
			return fmt.Sprintf("#%d %s\nstate: %s\nlabels: %s\nurl: %s\n\n%s", iss.Number, iss.Title, iss.State, strings.Join(ls, ", "), iss.HTMLURL, clipKeep(iss.Body, 4000)), nil
		case "comment_issue":
			body := s("body")
			if body == "" {
				return "", fmt.Errorf("body is required")
			}
			var cm struct {
				HTMLURL string `json:"html_url"`
			}
			if err := httpJSON(ctx, "POST", fmt.Sprintf("%s/issues/%d/comments", base, num), h, map[string]any{"body": body}, &cm); err != nil {
				return "", err
			}
			return fmt.Sprintf("Commented on issue #%d: %s", num, cm.HTMLURL), nil
		case "set_issue_state":
			state := s("state")
			if state != "open" && state != "closed" {
				return "", fmt.Errorf("state must be open or closed")
			}
			if err := httpJSON(ctx, "PATCH", fmt.Sprintf("%s/issues/%d", base, num), h, map[string]any{"state": state}, nil); err != nil {
				return "", err
			}
			return fmt.Sprintf("Issue #%d is now %s: %s", num, state, iss.HTMLURL), nil
		case "set_issue_labels":
			add := labelList(s("add"))
			remove := labelList(s("remove"))
			if len(add) == 0 && len(remove) == 0 {
				return "", fmt.Errorf("add or remove is required")
			}
			set := map[string]bool{}
			for _, l := range iss.Labels {
				set[l.Name] = true
			}
			for _, l := range add {
				set[l] = true
			}
			for _, l := range remove {
				delete(set, l)
			}
			var final []string
			for l := range set {
				final = append(final, l)
			}
			if err := httpJSON(ctx, "PUT", fmt.Sprintf("%s/issues/%d/labels", base, num), h, map[string]any{"labels": final}, nil); err != nil {
				return "", err
			}
			return fmt.Sprintf("Labels on issue #%d: %s", num, strings.Join(final, ", ")), nil
		}
	case "list_issues":
		state := s("state")
		if state == "" {
			state = "open"
		}
		if state == "all" {
			state = "all"
		}
		q := url.Values{"state": {state}, "per_page": {"100"}}
		if ls := s("labels"); ls != "" {
			q.Set("labels", ls)
		}
		var list []struct {
			Number  int    `json:"number"`
			Title   string `json:"title"`
			State   string `json:"state"`
			HTMLURL string `json:"html_url"`
			Labels  []struct {
				Name string `json:"name"`
			} `json:"labels"`
			PullRequest *struct{} `json:"pull_request"`
		}
		if err := httpJSON(ctx, "GET", base+"/issues?"+q.Encode(), h, nil, &list); err != nil {
			return "", err
		}
		var lines []string
		for i, iss := range list {
			if i >= limit() {
				break
			}
			if iss.PullRequest != nil { // a PR is not an issue
				continue
			}
			var ls []string
			for _, l := range iss.Labels {
				ls = append(ls, l.Name)
			}
			lines = append(lines, fmt.Sprintf("#%d %s (%s) [%s] %s", iss.Number, iss.Title, iss.State, strings.Join(ls, ", "), iss.HTMLURL))
		}
		if len(lines) == 0 {
			return "No issues.", nil
		}
		return strings.Join(lines, "\n"), nil
	case "create_issue":
		title := s("title")
		if title == "" {
			return "", fmt.Errorf("title is required")
		}
		bodyIn := map[string]any{"title": title}
		if b := s("body"); b != "" {
			bodyIn["body"] = b
		}
		if ls := labelList(s("labels")); len(ls) > 0 {
			bodyIn["labels"] = ls
		}
		var iss struct {
			Number  int    `json:"number"`
			Title   string `json:"title"`
			HTMLURL string `json:"html_url"`
		}
		if err := httpJSON(ctx, "POST", base+"/issues", h, bodyIn, &iss); err != nil {
			return "", err
		}
		return fmt.Sprintf("Created issue #%d: %s", iss.Number, iss.HTMLURL), nil
	case "read_pull_request", "comment_pull_request", "merge_pull_request":
		num := n("number")
		if num <= 0 {
			return "", fmt.Errorf("number is required")
		}
		var pr struct {
			Number  int    `json:"number"`
			Title   string `json:"title"`
			State   string `json:"state"`
			Merged  bool   `json:"merged"`
			HTMLURL string `json:"html_url"`
			Head    struct {
				Ref string `json:"ref"`
				SHA string `json:"sha"`
			} `json:"head"`
			Base struct {
				Ref string `json:"ref"`
			} `json:"base"`
		}
		if err := httpJSON(ctx, "GET", fmt.Sprintf("%s/pulls/%d", base, num), h, nil, &pr); err != nil {
			return "", err
		}
		switch name {
		case "read_pull_request":
			state := pr.State
			if pr.Merged {
				state = "merged"
			}
			return fmt.Sprintf("#%d %s\nstate: %s\nhead: %s (%s) → base: %s\nurl: %s", pr.Number, pr.Title, state, pr.Head.Ref, pr.Head.SHA, pr.Base.Ref, pr.HTMLURL), nil
		case "comment_pull_request":
			body := s("body")
			if body == "" {
				return "", fmt.Errorf("body is required")
			}
			var cm struct {
				HTMLURL string `json:"html_url"`
			}
			if err := httpJSON(ctx, "POST", fmt.Sprintf("%s/issues/%d/comments", base, num), h, map[string]any{"body": body}, &cm); err != nil {
				return "", err
			}
			return fmt.Sprintf("Commented on PR #%d: %s", num, cm.HTMLURL), nil
		case "merge_pull_request":
			method := s("method")
			if method == "" {
				method = "merge"
			}
			switch method {
			case "merge", "squash", "rebase":
			default:
				return "", fmt.Errorf("method must be merge, squash or rebase")
			}
			if sha := s("sha"); sha != "" && sha != pr.Head.SHA {
				return "", fmt.Errorf("expected head %s but branch is at %s; refusing to merge", sha, pr.Head.SHA)
			}
			var m struct {
				Message string `json:"message"`
				Merged  bool   `json:"merged"`
			}
			if err := httpJSON(ctx, "PUT", fmt.Sprintf("%s/pulls/%d/merge", base, num), h, map[string]any{"merge_method": method, "sha": pr.Head.SHA}, &m); err != nil {
				return "", err
			}
			if !m.Merged {
				return "", fmt.Errorf("GitHub did not merge PR #%d: %s", num, m.Message)
			}
			return fmt.Sprintf("Merged PR #%d (%s): %s", num, method, pr.HTMLURL), nil
		}
	case "list_pull_requests":
		state := s("state")
		if state == "" {
			state = "open"
		}
		q := url.Values{"state": {state}, "per_page": {"100"}}
		var list []struct {
			Number  int    `json:"number"`
			Title   string `json:"title"`
			State   string `json:"state"`
			Merged  bool   `json:"merged"`
			HTMLURL string `json:"html_url"`
			Head    struct {
				Ref string `json:"ref"`
			} `json:"head"`
			Base struct {
				Ref string `json:"ref"`
			} `json:"base"`
		}
		if err := httpJSON(ctx, "GET", base+"/pulls?"+q.Encode(), h, nil, &list); err != nil {
			return "", err
		}
		var lines []string
		for i, pr := range list {
			if i >= limit() {
				break
			}
			state := pr.State
			if pr.Merged {
				state = "merged"
			}
			lines = append(lines, fmt.Sprintf("#%d %s (%s) %s → %s %s", pr.Number, pr.Title, state, pr.Head.Ref, pr.Base.Ref, pr.HTMLURL))
		}
		if len(lines) == 0 {
			return "No pull requests.", nil
		}
		return strings.Join(lines, "\n"), nil
	}
	return "", fmt.Errorf("unknown tool %q", name)
}

// ---------- GitLab ----------

func (e *Engine) issueGitLab(ctx context.Context, p *store.Project, r store.Repo, baseURL, token, name string, a map[string]any, s func(string) string, n func(string) int) (string, error) {
	path, err := gitlabProjectPath(baseURL, r.URL)
	if err != nil {
		return "", err
	}
	h := map[string]string{"PRIVATE-TOKEN": token}
	base := strings.TrimRight(baseURL, "/") + "/api/v4/projects/" + url.PathEscape(path)
	limit := func() int {
		l := n("limit")
		if l <= 0 {
			l = 20
		}
		if l > 100 {
			l = 100
		}
		return l
	}
	switch name {
	case "read_issue", "comment_issue", "set_issue_state", "set_issue_labels":
		num := n("number")
		if num <= 0 {
			return "", fmt.Errorf("number is required")
		}
		var iss struct {
			IID         int    `json:"iid"`
			Title       string `json:"title"`
			State       string `json:"state"`
			Description string `json:"description"`
			WebURL      string `json:"web_url"`
			Labels      []struct {
				Name string `json:"name"`
			} `json:"labels"`
		}
		if err := httpJSON(ctx, "GET", fmt.Sprintf("%s/issues/%d", base, num), h, nil, &iss); err != nil {
			return "", err
		}
		switch name {
		case "read_issue":
			var ls []string
			for _, l := range iss.Labels {
				ls = append(ls, l.Name)
			}
			return fmt.Sprintf("#%d %s\nstate: %s\nlabels: %s\nurl: %s\n\n%s", iss.IID, iss.Title, iss.State, strings.Join(ls, ", "), iss.WebURL, clipKeep(iss.Description, 4000)), nil
		case "comment_issue":
			body := s("body")
			if body == "" {
				return "", fmt.Errorf("body is required")
			}
			var note struct {
				ID int `json:"id"`
			}
			if err := httpJSON(ctx, "POST", fmt.Sprintf("%s/issues/%d/notes", base, num), h, map[string]any{"body": body, "private": false}, &note); err != nil {
				return "", err
			}
			return fmt.Sprintf("Commented on issue #%d (note %d): %s", num, note.ID, iss.WebURL), nil
		case "set_issue_state":
			state := s("state")
			if state != "open" && state != "closed" {
				return "", fmt.Errorf("state must be open or closed")
			}
			event := "close"
			if state == "open" {
				event = "reopen"
			}
			if err := httpJSON(ctx, "PUT", fmt.Sprintf("%s/issues/%d", base, num), h, map[string]any{"state_event": event}, nil); err != nil {
				return "", err
			}
			return fmt.Sprintf("Issue #%d is now %s: %s", num, state, iss.WebURL), nil
		case "set_issue_labels":
			add := labelList(s("add"))
			remove := labelList(s("remove"))
			if len(add) == 0 && len(remove) == 0 {
				return "", fmt.Errorf("add or remove is required")
			}
			if len(add) > 0 {
				if err := httpJSON(ctx, "POST", fmt.Sprintf("%s/issues/%d/labels", base, num), h, map[string]any{"labels": strings.Join(add, ",")}, nil); err != nil {
					return "", err
				}
			}
			if len(remove) > 0 {
				if err := httpJSON(ctx, "DELETE", fmt.Sprintf("%s/issues/%d/labels", base, num), h, map[string]any{"labels": strings.Join(remove, ",")}, nil); err != nil {
					return "", err
				}
			}
			return fmt.Sprintf("Labels on issue #%d updated", num), nil
		}
	case "list_issues":
		state := s("state")
		if state == "" {
			state = "opened"
		}
		if state == "open" {
			state = "opened"
		}
		q := url.Values{"state": {state}, "per_page": {"100"}}
		if ls := s("labels"); ls != "" {
			q.Set("labels", ls)
		}
		var list []struct {
			IID    int    `json:"iid"`
			Title  string `json:"title"`
			State  string `json:"state"`
			WebURL string `json:"web_url"`
			Labels []struct {
				Name string `json:"name"`
			} `json:"labels"`
		}
		if err := httpJSON(ctx, "GET", base+"/issues?"+q.Encode(), h, nil, &list); err != nil {
			return "", err
		}
		var lines []string
		for i, iss := range list {
			if i >= limit() {
				break
			}
			var ls []string
			for _, l := range iss.Labels {
				ls = append(ls, l.Name)
			}
			lines = append(lines, fmt.Sprintf("#%d %s (%s) [%s] %s", iss.IID, iss.Title, iss.State, strings.Join(ls, ", "), iss.WebURL))
		}
		if len(lines) == 0 {
			return "No issues.", nil
		}
		return strings.Join(lines, "\n"), nil
	case "create_issue":
		title := s("title")
		if title == "" {
			return "", fmt.Errorf("title is required")
		}
		bodyIn := map[string]any{"title": title}
		if b := s("body"); b != "" {
			bodyIn["description"] = b
		}
		if ls := labelList(s("labels")); len(ls) > 0 {
			bodyIn["labels"] = strings.Join(ls, ",")
		}
		var iss struct {
			IID    int    `json:"iid"`
			Title  string `json:"title"`
			WebURL string `json:"web_url"`
		}
		if err := httpJSON(ctx, "POST", base+"/issues", h, bodyIn, &iss); err != nil {
			return "", err
		}
		return fmt.Sprintf("Created issue #%d: %s", iss.IID, iss.WebURL), nil
	case "read_pull_request", "comment_pull_request", "merge_pull_request":
		num := n("number")
		if num <= 0 {
			return "", fmt.Errorf("number is required")
		}
		var mr struct {
			IID          int    `json:"iid"`
			Title        string `json:"title"`
			State        string `json:"state"`
			WebURL       string `json:"web_url"`
			SourceBranch string `json:"source_branch"`
			TargetBranch string `json:"target_branch"`
			SHA          string `json:"sha"`
		}
		if err := httpJSON(ctx, "GET", fmt.Sprintf("%s/merge_requests/%d", base, num), h, nil, &mr); err != nil {
			return "", err
		}
		switch name {
		case "read_pull_request":
			return fmt.Sprintf("#%d %s\nstate: %s\nhead: %s (%s) → base: %s\nurl: %s", mr.IID, mr.Title, mr.State, mr.SourceBranch, mr.SHA, mr.TargetBranch, mr.WebURL), nil
		case "comment_pull_request":
			body := s("body")
			if body == "" {
				return "", fmt.Errorf("body is required")
			}
			var note struct {
				ID int `json:"id"`
			}
			if err := httpJSON(ctx, "POST", fmt.Sprintf("%s/merge_requests/%d/notes", base, num), h, map[string]any{"body": body}, &note); err != nil {
				return "", err
			}
			return fmt.Sprintf("Commented on MR #%d (note %d): %s", num, note.ID, mr.WebURL), nil
		case "merge_pull_request":
			method := s("method")
			if method == "" {
				method = "merge"
			}
			var gtm string
			switch method {
			case "merge":
				gtm = "merge"
			case "squash":
				gtm = "squash"
			case "rebase":
				gtm = "rebase_merge"
			default:
				return "", fmt.Errorf("method must be merge, squash or rebase")
			}
			if sha := s("sha"); sha != "" && sha != mr.SHA {
				return "", fmt.Errorf("expected head %s but branch is at %s; refusing to merge", sha, mr.SHA)
			}
			var res struct {
				ID int `json:"id"`
			}
			if err := httpJSON(ctx, "PUT", fmt.Sprintf("%s/merge_requests/%d/merge", base, num), h, map[string]any{"merge_method": gtm}, &res); err != nil {
				return "", err
			}
			return fmt.Sprintf("Merged MR #%d (%s): %s", num, gtm, mr.WebURL), nil
		}
	case "list_pull_requests":
		state := s("state")
		if state == "" {
			state = "opened"
		}
		if state == "open" {
			state = "opened"
		}
		if state == "merged" {
			state = "merged"
		}
		q := url.Values{"state": {state}, "per_page": {"100"}}
		var list []struct {
			IID          int    `json:"iid"`
			Title        string `json:"title"`
			State        string `json:"state"`
			WebURL       string `json:"web_url"`
			SourceBranch string `json:"source_branch"`
			TargetBranch string `json:"target_branch"`
		}
		if err := httpJSON(ctx, "GET", base+"/merge_requests?"+q.Encode(), h, nil, &list); err != nil {
			return "", err
		}
		var lines []string
		for i, mr := range list {
			if i >= limit() {
				break
			}
			lines = append(lines, fmt.Sprintf("#%d %s (%s) %s → %s %s", mr.IID, mr.Title, mr.State, mr.SourceBranch, mr.TargetBranch, mr.WebURL))
		}
		if len(lines) == 0 {
			return "No merge requests.", nil
		}
		return strings.Join(lines, "\n"), nil
	}
	return "", fmt.Errorf("unknown tool %q", name)
}

// githubIssuesHint explains a 403 from the issues API: GitHub Apps created before the
// Issues permission was asked for must be granted it on the app's settings page (and the
// owner must accept the new permission on the installation); tokens need it added.
func githubIssuesHint(c *store.Connection) string {
	var sec githubSecret
	_ = json.Unmarshal(c.Secret, &sec)
	if sec.isPAT() {
		return " (the token needs the Issues read/write permission: edit it at https://github.com/settings/personal-access-tokens)"
	}
	return fmt.Sprintf(" (the GitHub App may lack the Issues permission: grant Issues read/write at https://github.com/settings/apps/%s/permissions, then accept the new permission on the installation)", sec.Slug)
}
