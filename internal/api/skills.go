package api

import (
	"fmt"
	"net/http"
	"switchboard/internal/auth"

	"switchboard/internal/core"
)

// skillRoutes: a project's skills, its own and the system ones (marked by source).
//
//	GET    /api/v1/projects/{id}/skills          list, without instructions
//	GET    /api/v1/projects/{id}/skills/{name}   one with its instructions (?source=system|project)
//	PUT    /api/v1/projects/{id}/skills/{name}   {description, arguments, body, base_version?} or {content}: create or replace the project's
//	DELETE /api/v1/projects/{id}/skills/{name}   the project's (a system skill it replaced comes back)
func (a *API) skillRoutes(h route) {
	h("GET /api/v1/projects/{id}/skills", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		xs, err := a.e.Skills(r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, nonNil(xs))
		return nil
	})
	h("GET /api/v1/projects/{id}/skills/{name}", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		s, err := a.e.Skill(r.PathValue("id"), r.PathValue("name"), r.URL.Query().Get("source"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, s)
		return nil
	})
	h("PUT /api/v1/projects/{id}/skills/{name}", auth.Maintainer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		var req struct {
			Description string `json:"description"`
			Arguments   string `json:"arguments"`
			Body        string `json:"body"`
			Content     string `json:"content"` // or the whole file: frontmatter and instructions
			// the version the editor started from ("" for a new skill): a save over a change made
			// meanwhile is refused (409); absent, the save replaces whatever is there
			BaseVersion *string `json:"base_version"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		sk := core.Skill{Name: r.PathValue("name"), Description: req.Description, Arguments: req.Arguments, Body: req.Body}
		if req.Content != "" {
			parsed, err := core.ParseSkill(req.Content)
			if err != nil {
				return err
			}
			if parsed.Name != sk.Name {
				return fmt.Errorf("the file names the skill %q, not %q", parsed.Name, sk.Name)
			}
			sk = *parsed
		}
		created, err := a.e.SaveSkillAt(r.PathValue("id"), "", sk, "", req.BaseVersion)
		if err != nil {
			return err
		}
		writeJSON(w, 200, map[string]any{"ok": true, "created": created})
		return nil
	})
	h("DELETE /api/v1/projects/{id}/skills/{name}", auth.Maintainer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		return ok(w, a.e.DeleteSkill(r.PathValue("id"), r.PathValue("name")))
	})
}
