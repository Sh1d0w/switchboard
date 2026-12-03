package api

import (
	"encoding/json"
	"errors"
	"net/http"
	"slices"

	"switchboard/internal/auth"
	"switchboard/internal/store"
)

// ---------- project roles: who may do what in which project ----------

// A user reaches a project only as its member (viewer, member, maintainer); admins have
// every role everywhere. A route's {id} names the resource, and its project decides
// (auth.On). Lists that span projects show the caller's projects only.

func levelOf(role string) auth.Level {
	switch role {
	case store.RoleViewer:
		return auth.Viewer
	case store.RoleMember:
		return auth.Member
	case store.RoleMaintainer:
		return auth.Maintainer
	}
	return auth.Open
}

var resourceKind = map[auth.On]string{auth.Thread: "thread", auth.Artifact: "artifact", auth.Inbox: "inbox",
	auth.Automation: "automation", auth.Schedule: "automation", auth.Spawn: "spawn"}

// roleIn is the caller's role in the project the route's resource belongs to, asked only
// when it matters (admins never need it).
func (a *API) roleIn(r *http.Request, perm auth.Perm, p *auth.Principal) func() auth.Level {
	if p == nil || p.Admin || p.Legacy {
		return nil
	}
	return func() auth.Level {
		switch perm.On {
		case auth.Project:
			return levelOf(a.st.Role(r.PathValue("id"), p.UserID))
		case auth.Blob: // shared by content: readable through any project of the caller's that uses it
			best := auth.Open
			for _, pid := range a.st.BlobProjects(r.PathValue("sha")) {
				best = max(best, levelOf(a.st.Role(pid, p.UserID)))
			}
			return best
		case auth.Body:
			// the project is in the request body: the handler checks it (mayIn) before it
			// does anything
			return perm.Level
		}
		if kind, ok := resourceKind[perm.On]; ok {
			return levelOf(a.st.Role(a.st.ProjectOf(kind, r.PathValue("id")), p.UserID))
		}
		return auth.Open
	}
}

// forbidden is answered 403.
type forbidden string

func (f forbidden) Error() string { return string(f) }

// mayIn checks that the caller has at least lvl in a project (for the routes whose project
// is in the body, and for what a body asks that needs more than the route does).
func (a *API) mayIn(r *http.Request, projectID string, lvl auth.Level) error {
	p := auth.From(r.Context())
	if p == nil {
		return forbidden("sign in to this server")
	}
	if p.Admin || p.Legacy {
		return nil
	}
	if levelOf(a.st.Role(projectID, p.UserID)) >= lvl {
		return nil
	}
	if lvl == auth.Maintainer {
		return forbidden("only a maintainer of this project can do this")
	}
	return forbidden("you don't have permission for this")
}

// askedPR: a question whose Yes lets the agent take a pull request out of draft or merge it
// (core.Ask.PR): a maintainer's to answer, like an approval.
func askedPR(it *store.InboxItem) bool {
	if it.Kind != "question" || len(it.Ask) == 0 {
		return false
	}
	var ask struct {
		PR json.RawMessage `json:"pull_request"`
	}
	return json.Unmarshal(it.Ask, &ask) == nil && len(ask.PR) > 0 && string(ask.PR) != "null"
}

// mayGrant: a push or pull-request grant on a message needs a maintainer.
func (a *API) mayGrant(r *http.Request, projectID string, g store.Grant) error {
	if !g.Push && !g.PR {
		return nil
	}
	return a.mayIn(r, projectID, auth.Maintainer)
}

// own makes the caller the owner of an automation they made, restored or saved: it runs for
// them from now on (store.MayRun).
func (a *API) own(r *http.Request, automationID string) error {
	p := auth.From(r.Context())
	if p == nil || p.UserID == "" {
		return nil
	}
	return a.st.SetAutomationOwner(automationID, p.UserID)
}

// visible says which projects the caller may see, for lists that span projects. Rows
// without a project (server-wide) are for admins.
func (a *API) visible(r *http.Request) func(projectID string) bool {
	return a.visibleTo(auth.From(r.Context()))
}

func (a *API) visibleTo(p *auth.Principal) func(projectID string) bool {
	if p != nil && (p.Admin || p.Legacy) {
		return func(string) bool { return true }
	}
	roles := map[string]string{}
	if p != nil {
		roles, _ = a.st.Roles(p.UserID)
	}
	return func(pid string) bool { return pid != "" && roles[pid] != "" }
}

// only keeps the items of xs whose project the caller may see.
func only[T any](a *API, r *http.Request, xs []T, project func(T) string) []T {
	see := a.visible(r)
	return slices.DeleteFunc(xs, func(x T) bool { return !see(project(x)) })
}

func (a *API) memberRoutes(h route) {
	h("GET /api/v1/projects/{id}/members", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		l, err := a.st.Members(r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, l)
		return nil
	})
	h("PUT /api/v1/projects/{id}/members/{uid}", auth.Maintainer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Role string `json:"role"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		u, err := a.st.User(r.PathValue("uid"))
		if err != nil {
			return err
		}
		if u.Disabled {
			return errors.New("enable this person first")
		}
		return ok(w, a.st.SetMember(r.PathValue("id"), u.ID, req.Role, "manual", auth.From(r.Context()).UserID))
	})
	h("DELETE /api/v1/projects/{id}/members/{uid}", auth.Maintainer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.st.RemoveMember(r.PathValue("id"), r.PathValue("uid")))
	})
	// Offboarding: what someone is a member of and which automations run for them, and
	// handing those automations to someone else.
	h("GET /api/v1/users/{id}/footprint", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		roles, err := a.st.Roles(r.PathValue("id"))
		if err != nil {
			return err
		}
		autos, err := a.st.OwnedAutomations(r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, map[string]any{"projects": roles, "automations": autos})
		return nil
	})
	h("POST /api/v1/users/{id}/transfer", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			To string `json:"to"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		to, err := a.st.User(req.To)
		if err != nil {
			return err
		}
		if to.Disabled {
			return errors.New("they're disabled: pick someone who can sign in")
		}
		n, err := a.st.TransferAutomations(r.PathValue("id"), to.ID)
		if err != nil {
			return err
		}
		writeJSON(w, 200, map[string]any{"automations": n})
		return nil
	})
	// Who can be added to a project: names only, for maintainers to pick from.
	h("GET /api/v1/users/directory", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		l, err := a.st.Users()
		if err != nil {
			return err
		}
		out := []map[string]string{}
		for _, u := range l {
			if !u.Disabled {
				out = append(out, map[string]string{"id": u.ID, "name": u.Name, "display": u.Display})
			}
		}
		writeJSON(w, 200, out)
		return nil
	})
	// Who may create projects: admins only (the default), or everyone (who becomes the new
	// project's maintainer).
	h("GET /api/v1/settings/project-creators", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		writeJSON(w, 200, map[string]string{"who": a.projectCreators()})
		return nil
	})
	h("PUT /api/v1/settings/project-creators", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Who string `json:"who"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if req.Who != "admins" && req.Who != "everyone" {
			return errors.New(`who: "admins" or "everyone"`)
		}
		return ok(w, a.st.SetSetting("project_creators", req.Who))
	})
}

func (a *API) projectCreators() string {
	if a.st.Setting("project_creators") == "everyone" {
		return "everyone"
	}
	return "admins"
}
