package core

// set_pull_request_state: a request's state between draft, ready for review, closed and open.
// Back to draft only takes it out of reviewers' way, so any chat may; ready for review, close
// and reopen are the user's call (their rule: an agent opens its work as a draft, and ready
// for review stays theirs), so they need the user's say-so for this turn: their own message,
// or the pull request permission they gave with it (passed on to an agent by its coordinator).

import (
	"context"
	"fmt"
	"net/url"
	"regexp"
	"strings"

	"switchboard/internal/store"
)

var setPRStateDef = ToolDef{"set_pull_request_state", "Change a pull request's (GitHub) or merge request's (GitLab) state on one of your repositories: " +
	"\"ready\" (out of draft, ready for review), \"draft\" (back to draft), \"closed\" (close it without merging) or \"open\" (reopen it). " +
	"Back to draft is always allowed. Ready, closed and open are the user's call: they work only when the user asked for it in this turn " +
	"(their own message, or the pull request permission they gave with it, passed on to you); otherwise ask the user first — " +
	"their Yes to an ask_user question with pull_request {number, action: \"ready\"} lets you mark that one request ready, once.",
	obj(map[string]any{"repo": str("Repository name; optional if the project has one"),
		"number": map[string]any{"type": "integer", "description": "Pull request / merge request number"},
		"state":  map[string]any{"type": "string", "enum": []string{"ready", "draft", "closed", "open"}}}, "number", "state")}

func init() { allTools = append(allTools, setPRStateDef) }

// prTurnAllowed: the user's say-so for this turn, for any request (their own message, or
// the pull request permission they gave with it, passed on to an agent by its coordinator).
func (e *Engine) prTurnAllowed(t *store.Thread) bool {
	g := e.automationGrant(t, e.st.Grant(t.ID))
	return g.PR || (g.User && t.Kind != "sub") // (an agent hears the user through its coordinator: the grant it passes on)
}

// prStateAllowed: back to draft always; the rest with the user's say-so for this turn, and
// ready for review also with their Yes to a question about this request.
func (e *Engine) prStateAllowed(t *store.Thread, repo string, num int, state string) error {
	if state == "draft" {
		return nil
	}
	if e.prTurnAllowed(t) {
		return nil
	}
	if state == "ready" && e.st.UseAskGrant(t.ID, repo, num, "ready") {
		return nil
	}
	what := map[string]string{"ready": "mark it ready for review", "closed": "close it", "open": "reopen it"}[state]
	err := fmt.Errorf("only the user can have you %s: ask them (ask_user, or your coordinator), and do it when they say so "+
		"(their message, or the pull request permission they give with it)", what)
	if state == "ready" {
		err = fmt.Errorf("%w.%s", err, askPRHint(repo, num, "ready"))
	}
	return err
}

func (e *Engine) setPRState(ctx context.Context, t *store.Thread, a map[string]any) (string, error) {
	s := func(k string) string { v, _ := a[k].(string); return strings.TrimSpace(v) }
	num := intArg(a["number"])
	state := s("state")
	if num <= 0 {
		return "", fmt.Errorf("number is required")
	}
	switch state {
	case "ready", "draft", "closed", "open":
	default:
		return "", fmt.Errorf("state must be ready, draft, closed or open")
	}
	_, r, err := e.issueRepoFor(t, s("repo"))
	if err != nil {
		return "", err
	}
	// (the repository is resolved first: a permission for one request is tied to its own)
	if err := e.prStateAllowed(t, r.Name, num, state); err != nil {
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
		return githubSetPRState(ctx, fmt.Sprintf("%s/repos/%s/%s", githubAPI, owner, repo), ghHeaders(token, "token"), num, state)
	case "gitlab":
		p, err := gitlabProjectPath(c.BaseURL, r.URL)
		if err != nil {
			return "", err
		}
		base := strings.TrimRight(c.BaseURL, "/") + "/api/v4/projects/" + url.PathEscape(p)
		return gitlabSetMRState(ctx, base, map[string]string{"PRIVATE-TOKEN": token}, num, state)
	}
	return "", fmt.Errorf("unsupported connection %q", c.Kind)
}

func intArg(v any) int {
	switch x := v.(type) {
	case float64:
		return int(x)
	case int:
		return x
	case string:
		var n int
		_, _ = fmt.Sscan(strings.TrimSpace(x), &n)
		return n
	}
	return 0
}

// githubSetPRState: draft and ready only through GraphQL (REST can't change it); close and
// reopen through REST.
func githubSetPRState(ctx context.Context, base string, h map[string]string, num int, state string) (string, error) {
	var pr struct {
		NodeID  string `json:"node_id"`
		State   string `json:"state"`
		Draft   bool   `json:"draft"`
		Merged  bool   `json:"merged"`
		HTMLURL string `json:"html_url"`
	}
	if err := httpJSON(ctx, "GET", fmt.Sprintf("%s/pulls/%d", base, num), h, nil, &pr); err != nil {
		return "", err
	}
	if pr.Merged {
		return "", fmt.Errorf("PR #%d is merged: its state can't change", num)
	}
	switch state {
	case "closed", "open":
		if pr.State == state {
			return fmt.Sprintf("PR #%d is %s already: %s", num, state, pr.HTMLURL), nil
		}
		if err := httpJSON(ctx, "PATCH", fmt.Sprintf("%s/pulls/%d", base, num), h, map[string]any{"state": state}, nil); err != nil {
			return "", err
		}
		return fmt.Sprintf("PR #%d is now %s: %s", num, map[string]string{"closed": "closed", "open": "open again"}[state], pr.HTMLURL), nil
	}
	if pr.State != "open" {
		return "", fmt.Errorf("PR #%d is closed: reopen it first", num)
	}
	if pr.Draft == (state == "draft") {
		return fmt.Sprintf("PR #%d is %s already: %s", num, map[bool]string{true: "a draft", false: "ready for review"}[pr.Draft], pr.HTMLURL), nil
	}
	mutation := "markPullRequestReadyForReview"
	if state == "draft" {
		mutation = "convertPullRequestToDraft"
	}
	var out struct {
		Errors []struct {
			Message string `json:"message"`
		} `json:"errors"`
	}
	q := map[string]any{"query": "mutation($id: ID!) { " + mutation + "(input: {pullRequestId: $id}) { pullRequest { isDraft } } }",
		"variables": map[string]any{"id": pr.NodeID}}
	if err := httpJSON(ctx, "POST", githubGraphQL(base), h, q, &out); err != nil {
		return "", err
	}
	if len(out.Errors) > 0 {
		return "", fmt.Errorf("GitHub refused: %s", out.Errors[0].Message)
	}
	if state == "draft" {
		return fmt.Sprintf("PR #%d is a draft again: %s", num, pr.HTMLURL), nil
	}
	return fmt.Sprintf("PR #%d is ready for review: %s", num, pr.HTMLURL), nil
}

// githubGraphQL is the GraphQL endpoint of the API a repository's REST base is on.
func githubGraphQL(repoBase string) string {
	if i := strings.Index(repoBase, "/repos/"); i >= 0 {
		return repoBase[:i] + "/graphql"
	}
	return githubAPI + "/graphql"
}

// A GitLab merge request is a draft by its title's prefix.
var gitlabDraftPrefix = regexp.MustCompile(`(?i)^\s*(\[draft\]|\(draft\)|draft:|draft\s+-|wip:|\[wip\])\s*`)

func gitlabSetMRState(ctx context.Context, base string, h map[string]string, num int, state string) (string, error) {
	var mr struct {
		Title  string `json:"title"`
		State  string `json:"state"` // opened, closed, merged, locked
		Draft  bool   `json:"draft"`
		WIP    bool   `json:"work_in_progress"`
		WebURL string `json:"web_url"`
	}
	u := fmt.Sprintf("%s/merge_requests/%d", base, num)
	if err := httpJSON(ctx, "GET", u, h, nil, &mr); err != nil {
		return "", err
	}
	if mr.State == "merged" {
		return "", fmt.Errorf("MR !%d is merged: its state can't change", num)
	}
	in := map[string]any{}
	switch state {
	case "closed":
		if mr.State == "closed" {
			return fmt.Sprintf("MR !%d is closed already: %s", num, mr.WebURL), nil
		}
		in["state_event"] = "close"
	case "open":
		if mr.State == "opened" {
			return fmt.Sprintf("MR !%d is open already: %s", num, mr.WebURL), nil
		}
		in["state_event"] = "reopen"
	default:
		if mr.State != "opened" {
			return "", fmt.Errorf("MR !%d is closed: reopen it first", num)
		}
		draft := mr.Draft || mr.WIP || gitlabDraftPrefix.MatchString(mr.Title)
		if draft == (state == "draft") {
			return fmt.Sprintf("MR !%d is %s already: %s", num, map[bool]string{true: "a draft", false: "ready"}[draft], mr.WebURL), nil
		}
		title := gitlabDraftPrefix.ReplaceAllString(mr.Title, "")
		if state == "draft" {
			title = "Draft: " + title
		}
		in["title"] = title
	}
	if err := httpJSON(ctx, "PUT", u, h, in, nil); err != nil {
		return "", err
	}
	return fmt.Sprintf("MR !%d is now %s: %s", num, map[string]string{"ready": "ready", "draft": "a draft", "closed": "closed", "open": "open again"}[state], mr.WebURL), nil
}
