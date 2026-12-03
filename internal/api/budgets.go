package api

import (
	"encoding/csv"
	"errors"
	"fmt"
	"net/http"
	"strconv"
	"time"

	"switchboard/internal/auth"
	"switchboard/internal/core"
	"switchboard/internal/store"
)

// ---------- budgets, model access and the kill switch ----------

// mayUseModel: the project may use the model, and a restricted one is picked only by a
// maintainer (or an admin).
func (a *API) mayUseModel(r *http.Request, projectID, modelID string) error {
	if modelID == "" {
		return nil
	}
	if err := a.e.ModelAllowed(projectID, modelID); err != nil {
		return forbidden(err.Error())
	}
	if a.st.Restricted(modelID) {
		if err := a.mayIn(r, projectID, auth.Maintainer); err != nil {
			return forbidden("only a maintainer of this project picks a restricted model")
		}
	}
	return nil
}

// mayUseEffort: within the project's effort cap.
func (a *API) mayUseEffort(projectID, level string) error {
	cap := a.st.Policy(projectID).EffortCap
	if level == "" || cap == "" || core.EffortRank(level) <= core.EffortRank(cap) {
		return nil
	}
	return forbidden(fmt.Sprintf("this project caps effort at %s", cap))
}

// actsFor records who started a chat's turn: it runs with their budget (store.ThreadActor).
func (a *API) actsFor(r *http.Request, threadID string) error {
	p := auth.From(r.Context())
	if p == nil || p.UserID == "" {
		return nil
	}
	return a.st.SetThreadActor(threadID, p.UserID)
}

type budgetView struct {
	store.Budget
	Spent store.Spent `json:"spent"`
	Hard  float64     `json:"hard"` // this month's hard limit, top-up included
}

func (a *API) budgetView(b store.Budget) budgetView {
	return budgetView{Budget: b, Spent: a.e.Spent(b.Scope, b.Target), Hard: b.Hard(store.Month(time.Now()))}
}

// monthRange is the month named by ?month=2026-12 (this month by default), as ms.
func monthRange(r *http.Request) (int64, int64, string, error) {
	t := time.Now()
	if m := r.URL.Query().Get("month"); m != "" {
		var err error
		if t, err = time.ParseInLocation("2006-01", m, time.Local); err != nil {
			return 0, 0, "", errors.New("month: YYYY-MM")
		}
	}
	start := store.MonthStart(t)
	end := store.MonthStart(time.UnixMilli(start).AddDate(0, 1, 0))
	return start, end, store.Month(t), nil
}

func (a *API) budgetRoutes(h route) {
	// Every budget, with this month's spend (admins).
	h("GET /api/v1/budgets", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		bs, err := a.st.Budgets()
		if err != nil {
			return err
		}
		out := []budgetView{}
		for _, b := range bs {
			out = append(out, a.budgetView(b))
		}
		writeJSON(w, 200, map[string]any{"budgets": out, "server": a.e.Spent(store.ScopeServer, ""), "paused": a.e.Paused()})
		return nil
	})
	h("PUT /api/v1/budgets", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		var b store.Budget
		if err := decode(r, &b); err != nil {
			return err
		}
		if err := a.budgetTarget(b.Scope, b.Target); err != nil {
			return err
		}
		return ok(w, a.st.SetBudget(b))
	})
	h("DELETE /api/v1/budgets", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		q := r.URL.Query()
		return ok(w, a.st.DeleteBudget(q.Get("scope"), q.Get("target")))
	})
	// More for the rest of this month, on top of the hard limit.
	h("POST /api/v1/budgets/topup", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Scope  string  `json:"scope"`
			Target string  `json:"target"`
			USD    float64 `json:"usd"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		return ok(w, a.st.TopUp(req.Scope, req.Target, req.USD, store.Month(time.Now())))
	})
	// A project's budget, for everyone in it.
	h("GET /api/v1/projects/{id}/budget", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		id := r.PathValue("id")
		out := map[string]any{"spent": a.e.Spent(store.ScopeProject, id)}
		if b := a.st.Budget(store.ScopeProject, id); b != nil {
			out["budget"] = a.budgetView(*b)
		}
		writeJSON(w, 200, out)
		return nil
	})
	// The caller's own budget.
	h("GET /api/v1/me/budget", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		p := auth.From(r.Context())
		out := map[string]any{"spent": a.e.Spent(store.ScopeUser, p.UserID)}
		if b := a.st.Budget(store.ScopeUser, p.UserID); b != nil {
			out["budget"] = a.budgetView(*b)
		}
		writeJSON(w, 200, out)
		return nil
	})
	// Spend per person, project and model in a month, for chargeback (?format=csv).
	h("GET /api/v1/usage/report", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		from, to, month, err := monthRange(r)
		if err != nil {
			return err
		}
		lines, err := a.st.UsageReport(from, to)
		if err != nil {
			return err
		}
		if r.URL.Query().Get("format") != "csv" {
			writeJSON(w, 200, map[string]any{"month": month, "lines": lines})
			return nil
		}
		w.Header().Set("Content-Type", "text/csv; charset=utf-8")
		w.Header().Set("Content-Disposition", `attachment; filename="switchboard-usage-`+month+`.csv"`)
		cw := csv.NewWriter(w)
		_ = cw.Write([]string{"month", "user", "project", "model", "requests", "input_tokens", "output_tokens", "cached_tokens", "cost_usd"})
		for _, l := range lines {
			user := l.UserName
			if l.UserID == "" {
				user = "(before accounts, or not a person's)"
			}
			_ = cw.Write([]string{month, csvSafe(user), csvSafe(l.Project), csvSafe(l.ModelID), strconv.FormatInt(l.Requests, 10), strconv.FormatInt(l.Input, 10),
				strconv.FormatInt(l.Output, 10), strconv.FormatInt(l.Cached, 10), strconv.FormatFloat(l.Cost, 'f', 4, 64)})
		}
		cw.Flush()
		return cw.Error()
	})
	// The kill switch: every model call refused until an admin resumes.
	h("PUT /api/v1/settings/pause", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Paused bool `json:"paused"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		return ok(w, a.e.SetPaused(req.Paused))
	})
	// A project's model policy: maintainers see it, admins set it.
	h("GET /api/v1/projects/{id}/models", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		writeJSON(w, 200, a.st.Policy(r.PathValue("id")))
		return nil
	})
	h("PUT /api/v1/projects/{id}/models", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		var p store.ProjectPolicy
		if err := decode(r, &p); err != nil {
			return err
		}
		if p.EffortCap != "" {
			if err := core.ValidEffortLevel(p.EffortCap); err != nil {
				return err
			}
		}
		for _, id := range p.Models {
			if _, err := a.st.Model(id); err != nil {
				return fmt.Errorf("unknown model %q", id)
			}
		}
		return ok(w, a.st.SetPolicy(r.PathValue("id"), p))
	})
	h("GET /api/v1/models/restricted", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		l, err := a.st.RestrictedModels()
		if err != nil {
			return err
		}
		writeJSON(w, 200, l)
		return nil
	})
	// (the model in the body: model ids have a slash)
	h("PUT /api/v1/models/restricted", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			ModelID    string `json:"model_id"`
			Restricted bool   `json:"restricted"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		return ok(w, a.st.SetRestricted(req.ModelID, req.Restricted))
	})
}

// budgetTarget: the project or person a budget is for exists.
func (a *API) budgetTarget(scope, target string) error {
	switch scope {
	case store.ScopeProject:
		_, err := a.st.Project(target)
		return err
	case store.ScopeUser:
		_, err := a.st.User(target)
		return err
	}
	return nil
}

// csvSafe keeps a spreadsheet from reading a name as a formula.
func csvSafe(s string) string {
	if s != "" && (s[0] == '=' || s[0] == '+' || s[0] == '-' || s[0] == '@') {
		return "'" + s
	}
	return s
}
