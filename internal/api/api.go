// Package api is the client-facing HTTP API: REST for commands and one SSE stream for
// events. There are no accounts or client tokens: the server listens on 127.0.0.1 and is
// reached from other devices through the user's mesh (tailscale serve, or a listener on a
// mesh interface), and everything that reaches it may use it. HostGuard refuses unknown host
// names (DNS rebinding) and guard refuses changes sent by web pages. Pool machines are the
// exception: their /machine/ routes need the machine's token.
package api

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"html"
	"io"
	"log"
	"net/http"
	"net/url"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"switchboard/internal/auth"
	"sync"
	"time"

	"switchboard/internal/core"
	"switchboard/internal/store"
)

type API struct {
	e      *core.Engine
	st     *store.Store
	base   string // e.g. http://127.0.0.1:7777, for browser redirects
	up     *updater
	net    *Network    // how it's reached (network.go)
	routes []routeSpec // every client route and what it needs, in registration order
	acc    accounts    // sign-in state (accounts.go)
	flows  flows       // identity-provider sign-ins under way (sso.go)
	ssoMu  sync.Mutex  // the IdP client, kept while its settings stay the same (sso.go)
	ssoKey string
	ssoIdP *auth.IdP
}

type handler = func(w http.ResponseWriter, r *http.Request) error

// route registers a client route with what it needs (NewWithNetwork).
type route = func(pattern string, perm auth.Perm, fn handler)

type routeSpec struct {
	Pattern string
	Perm    auth.Perm
}

// audit records a served call in the audit log: the route and its ids, never what was sent.
func (a *API) audit(r *http.Request, pattern string, perm auth.Perm, p *auth.Principal, sw *statusWriter) {
	e := store.AuditEntry{ActorID: p.UserID, ActorName: p.Name, Action: pattern, Target: r.URL.Path, Status: sw.status()}
	if perm.On == auth.Project {
		e.ProjectID = r.PathValue("id")
	}
	if err := a.st.AddAudit(e); err != nil {
		log.Printf("audit log: %v", err)
	}
}

// conflict is an error answered 409.
type conflict string

func (c conflict) Error() string        { return string(c) }
func (c conflict) Is(target error) bool { return target == store.ErrConflict }

func itoa(n int) string { return strconv.Itoa(n) }

// statusWriter remembers the status a handler answered with.
type statusWriter struct {
	http.ResponseWriter
	code int
}

func (s *statusWriter) WriteHeader(code int) {
	if s.code == 0 {
		s.code = code
	}
	s.ResponseWriter.WriteHeader(code)
}

func (s *statusWriter) Write(b []byte) (int, error) {
	if s.code == 0 {
		s.code = http.StatusOK
	}
	return s.ResponseWriter.Write(b)
}

func (s *statusWriter) Unwrap() http.ResponseWriter { return s.ResponseWriter }

func (s *statusWriter) status() int {
	if s.code == 0 {
		return http.StatusOK
	}
	return s.code
}

// New serves the API with today's flags: one base URL.
func New(e *core.Engine, base string, restart func()) http.Handler {
	return NewWithNetwork(e, &Network{PublicURLs: []string{base}}, restart)
}

// NewWithNetwork serves the API. restart, when given, restarts the server into what's
// installed (an update); nil when it can't.
func NewWithNetwork(e *core.Engine, n *Network, restart func()) http.Handler {
	_, h := build(e, n, restart)
	return h
}

func build(e *core.Engine, n *Network, restart func()) (*API, http.Handler) {
	a := &API{e: e, st: e.Store(), base: n.Primary(), net: n, up: &updater{dir: filepath.Join(e.DataDir(), "update"), restart: restart}}
	mux := http.NewServeMux()
	// Every client route is registered here, with what it needs: the check runs before the
	// handler, which finds the caller with auth.From(r.Context()).
	h := func(pattern string, perm auth.Perm, fn handler) {
		a.routes = append(a.routes, routeSpec{pattern, perm})
		mux.HandleFunc(pattern, func(w http.ResponseWriter, r *http.Request) {
			p, why := a.principal(r, pattern)
			if p != nil && p.ReadOnly && r.Method != http.MethodGet && r.Method != http.MethodHead {
				writeJSON(w, http.StatusForbidden, map[string]string{"error": "this access token is read-only"})
				return
			}
			switch auth.Check(p, perm, a.roleIn(r, perm, p), time.Now()) {
			case auth.NeedSignIn:
				writeJSON(w, http.StatusUnauthorized, map[string]any{"error": string(why), "signin": true})
				return
			case auth.Deny:
				if p.NeedsTOTP {
					writeJSON(w, http.StatusForbidden, map[string]any{"error": "set up a second factor first: admins need one (My account)", "totp_setup": true})
					return
				}
				if p.Token && (perm.Own || perm.Fresh) {
					writeJSON(w, http.StatusForbidden, map[string]string{"error": "an access token can't do this: use the app"})
					return
				}
				writeJSON(w, http.StatusForbidden, map[string]string{"error": "you don't have permission for this"})
				return
			case auth.NeedReauth:
				writeJSON(w, http.StatusForbidden, map[string]any{"error": "confirm it's you to continue", "reauth": true})
				return
			}
			r = r.WithContext(auth.With(r.Context(), p))
			if perm.Audited(r.Method) {
				sw := &statusWriter{ResponseWriter: w}
				defer a.audit(r, pattern, perm, p, sw)
				w = sw
			}
			if err := fn(w, r); err != nil {
				code := http.StatusBadRequest
				switch {
				case errors.Is(err, store.ErrNotFound):
					code = http.StatusNotFound
				case errors.Is(err, store.ErrConflict):
					code = http.StatusConflict
				case errors.As(err, new(forbidden)):
					code = http.StatusForbidden
				}
				if sd := (*slowDown)(nil); errors.As(err, &sd) {
					writeSlowDown(w, sd)
					return
				}
				writeJSON(w, code, map[string]string{"error": err.Error()})
			}
		})
	}
	// Open, so an app can tell what it reached before signing in. The rest is for those signed in.
	h("GET /api/v1/whoami", auth.Public, func(w http.ResponseWriter, r *http.Request) error {
		out := map[string]any{"version": core.Build, "api": core.APIVersion, "auth": a.mode()}
		p, _ := a.principal(r, "GET /api/v1/whoami")
		if p == nil {
			writeJSON(w, 200, out)
			return nil
		}
		for k, v := range a.up.info() { // the server's version, and whether it can update itself
			out[k] = v
		}
		out["url"] = a.base
		out["network"] = a.net.Summary() // read-only: it changes only from the server's shell
		if !p.Legacy {
			if u, err := a.st.User(p.UserID); err == nil {
				out["user"] = a.userView(u)
			}
			roles, _ := a.st.Roles(p.UserID) // project id → viewer | member | maintainer (admins: every role, everywhere)
			out["roles"] = roles
			out["project_creators"] = a.projectCreators()
			out["paused"] = a.e.Paused() // the kill switch: model calls are refused
			out["relock_minutes"] = a.st.SessionLimits().RelockMinutes
			out["restore_review"] = p.Admin && a.restoreReview()
		}
		writeJSON(w, 200, out)
		return nil
	})
	a.accountRoutes(h)
	a.memberRoutes(h)
	a.ssoRoutes(h)
	a.budgetRoutes(h)
	a.updateRoutes(h)
	a.webSearchRoutes(h)
	a.backupRoutes(h)
	h("GET /api/v1/audit", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		q := r.URL.Query()
		before, _ := strconv.ParseInt(q.Get("before"), 10, 64)
		limit, _ := strconv.Atoi(q.Get("limit"))
		l, err := a.st.Audit(store.AuditFilter{ProjectID: q.Get("project"), ActorID: q.Get("actor"), Before: before, Limit: limit})
		if err != nil {
			return err
		}
		writeJSON(w, 200, l)
		return nil
	})
	h("GET /api/v1/health", auth.Public, func(w http.ResponseWriter, r *http.Request) error {
		out := map[string]any{"ok": true, "mode": "local", "version": core.Build, "api": core.APIVersion, "time": time.Now().UTC(), "auth": a.mode()}
		if out["auth"] != modeRequired {
			a.setupCode() // (a new one when it ran out: the file stays current for the apps that read it)
		}
		if sso := a.ssoInfo(); sso != nil {
			out["sso"] = sso // (the sign-in button, and what an app needs to start one)
		}
		writeJSON(w, 200, out)
		return nil
	})
	// providers & models
	h("GET /api/v1/providers", auth.ServerAdmin, a.listProviders)
	h("POST /api/v1/providers", auth.ServerAdmin, a.createProvider)
	h("DELETE /api/v1/providers/{id}", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.st.DeleteProvider(r.PathValue("id")))
	})
	h("POST /api/v1/providers/{id}/refresh", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		ms, err := a.e.RefreshModels(r.Context(), r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, ms)
		return nil
	})
	// A provider's new name, service tier (OpenRouter) or key (a pasted replacement): any of
	// them, all checked before any is applied.
	h("PATCH /api/v1/providers/{id}", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			APIKey      *string `json:"api_key"`
			Name        *string `json:"name"`
			ServiceTier *string `json:"service_tier"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if req.APIKey == nil && req.Name == nil && req.ServiceTier == nil {
			return fmt.Errorf("nothing to change: send name, service_tier or api_key")
		}
		p, err := a.st.Provider(r.PathValue("id"))
		if err != nil {
			return err
		}
		key := ""
		if req.APIKey != nil {
			if key = strings.TrimSpace(*req.APIKey); key == "" {
				return fmt.Errorf("an API key is required")
			}
		}
		var name string
		if req.Name != nil {
			if name, err = core.ProviderName(*req.Name); err != nil {
				return err
			}
		}
		if req.ServiceTier != nil {
			if err := core.CheckServiceTier(p, *req.ServiceTier); err != nil {
				return err
			}
		}
		if key != "" {
			if err := core.CheckProviderKey(r.Context(), p, key); err != nil {
				return err
			}
		}
		if req.Name != nil && name != p.Name {
			if err := a.st.RenameProvider(p.ID, name); err != nil {
				return err
			}
		}
		if req.ServiceTier != nil {
			if err := a.st.SetProviderTier(p.ID, *req.ServiceTier); err != nil {
				return err
			}
		}
		if key != "" {
			if err := a.st.SetProviderKey(p.ID, key); err != nil {
				return err
			}
		}
		if p, err = a.st.Provider(p.ID); err != nil {
			return err
		}
		a.e.Emit("", "", "provider", p, true) // (every app's model lists and mentions show the name)
		var models []store.Model
		if key != "" {
			models, _ = a.e.RefreshModels(r.Context(), p.ID)
		} else {
			models = a.e.ProviderModels(p.ID)
		}
		writeJSON(w, 200, map[string]any{"provider": p, "models": nonNil(models)})
		return nil
	})
	// A curated provider's whole catalog (OpenRouter), and which of it the user enabled.
	h("GET /api/v1/providers/{id}/catalog", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		cat, err := a.e.Catalog(r.Context(), r.PathValue("id"), r.URL.Query().Get("fresh") == "1")
		if err != nil {
			return err
		}
		writeJSON(w, 200, cat)
		return nil
	})
	h("PUT /api/v1/providers/{id}/models", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Enabled []string `json:"enabled"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		ms, err := a.e.SetEnabledModels(r.Context(), r.PathValue("id"), req.Enabled)
		if err != nil {
			return err
		}
		writeJSON(w, 200, nonNil(ms))
		return nil
	})
	h("GET /api/v1/providers/{id}/account", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		acc, err := a.e.OpenRouterAccount(r.Context(), r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, acc)
		return nil
	})
	// Connecting an OpenRouter account: the app listens on a loopback port of its own and
	// asks for the sign-in page (the PKCE verifier stays here); the browser brings the
	// code back to the app, which hands it over with the state to finish.
	h("POST /api/v1/openrouter/auth", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			CallbackURL string `json:"callback_url"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		u, nonce, callback, err := a.e.StartOpenRouterAuth(req.CallbackURL)
		if err != nil {
			return err
		}
		writeJSON(w, 200, map[string]string{"url": u, "state": nonce, "callback_url": callback})
		return nil
	})
	h("DELETE /api/v1/openrouter/auth/{state}", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		a.e.CancelOpenRouterAuth(r.PathValue("state"))
		return ok(w, nil)
	})
	h("POST /api/v1/openrouter/connect", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			State      string `json:"state"`
			Code       string `json:"code"`
			ProviderID string `json:"provider_id"` // reconnecting: replace this provider's key
			Name       string `json:"name"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		p, err := a.e.CompleteOpenRouterAuth(r.Context(), req.State, req.Code, req.ProviderID, req.Name)
		if err != nil {
			return err
		}
		models, err := a.e.RefreshModels(r.Context(), p.ID)
		resp := map[string]any{"provider": p, "models": nonNil(models)}
		if err != nil {
			resp["warning"] = "connected, but could not list models: " + err.Error()
		}
		writeJSON(w, 201, resp)
		return nil
	})
	// What a model name ("opus 5.5") resolves to, by the rules spawn_agent uses.
	h("GET /api/v1/models/resolve", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		m, err := a.e.ResolveModel(r.URL.Query().Get("q"), r.URL.Query().Get("prefer"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, m)
		return nil
	})
	h("GET /api/v1/models", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		ms, err := a.st.Models()
		if err != nil {
			return err
		}
		writeJSON(w, 200, nonNil(ms))
		return nil
	})
	// The user's prices for a model (USD per million tokens), for the usage report.
	h("PATCH /api/v1/models/{id...}", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		// Prices (USD per million tokens) and/or the context size, whichever are sent.
		var req struct {
			PriceIn     *float64 `json:"price_in"`
			PriceOut    *float64 `json:"price_out"`
			PriceCached *float64 `json:"price_cached"`
			Context     *int     `json:"context"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		m, err := a.st.Model(r.PathValue("id"))
		if err != nil {
			return err
		}
		// everything is checked before anything is saved
		price := func(v *float64, cur float64) (float64, error) {
			if v == nil {
				return cur, nil
			}
			if *v < 0 || *v > 10000 {
				return 0, fmt.Errorf("prices are USD per million tokens, from 0 to 10000")
			}
			return *v, nil
		}
		in, err1 := price(req.PriceIn, m.Caps.PriceIn)
		out, err2 := price(req.PriceOut, m.Caps.PriceOut)
		cached, err3 := price(req.PriceCached, m.Caps.PriceCached)
		if err := errors.Join(err1, err2, err3); err != nil {
			return err
		}
		if req.Context != nil && *req.Context != 0 && (*req.Context < 4096 || *req.Context > 10_000_000) {
			return fmt.Errorf("a context size is between 4096 and 10,000,000 tokens (0 uses what the endpoint reports)")
		}
		if req.PriceIn != nil || req.PriceOut != nil || req.PriceCached != nil {
			if err := a.st.SetModelPrices(m.ID, in, out, cached); err != nil {
				return err
			}
		}
		if req.Context != nil && *req.Context != m.Caps.ContextUser {
			if err := a.st.SetModelContext(m.ID, *req.Context); err != nil {
				return err
			}
			// running chats on this provider get the new size (their config lists all its models)
			a.e.ReloadAgents(func(t *store.Thread) bool { return strings.HasPrefix(t.ModelID, m.ProviderID+"/") })
		}
		return ok(w, nil)
	})
	h("POST /api/v1/models/test", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			ID string `json:"id"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		m, err := a.e.TestModel(r.Context(), req.ID)
		if err != nil {
			return err
		}
		writeJSON(w, 200, m)
		return nil
	})
	// projects
	h("GET /api/v1/projects", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		ps, err := a.st.Projects()
		if err != nil {
			return err
		}
		writeJSON(w, 200, nonNil(only(a, r, ps, func(p store.Project) string { return p.ID })))
		return nil
	})
	// Admins create projects; so does everyone when an admin allows it (they become the new
	// project's maintainer).
	h("POST /api/v1/projects", auth.SignedIn.Logged(), func(w http.ResponseWriter, r *http.Request) error {
		p := auth.From(r.Context())
		if p.Admin || p.Legacy {
			return a.createProject(w, r)
		}
		if a.projectCreators() != "everyone" {
			return forbidden("only admins create projects on this server")
		}
		return a.createProject(w, r)
	})
	h("GET /api/v1/projects/{id}", auth.Viewer.On(auth.Project), a.getProject)
	// a chat's model requests one by one (input, cached, output…), oldest first: what each
	// request cost, and whether the prompt cache held (?limit=, default 500, at most 5000)
	h("GET /api/v1/threads/{id}/usage", auth.Viewer.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Thread(r.PathValue("id")); err != nil {
			return err
		}
		limit, _ := strconv.Atoi(r.URL.Query().Get("limit"))
		if limit <= 0 {
			limit = 500
		}
		rows, err := a.st.ThreadUsage(r.PathValue("id"), min(limit, 5000))
		if err != nil {
			return err
		}
		writeJSON(w, 200, rows)
		return nil
	})
	// the pull and merge requests its helpers opened, newest first: the open ones and the latest
	// closed or merged (core/pulls.go); ?chat= for every one of a chat's
	h("GET /api/v1/projects/{id}/pulls", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		var prs []store.PullRequest
		var err error
		if r.URL.Query().Get("refresh") == "1" && r.URL.Query().Get("chat") == "" {
			prs, err = a.e.RefreshPulls(r.Context(), r.PathValue("id"))
		} else {
			prs, err = a.e.PullRequests(r.PathValue("id"), r.URL.Query().Get("chat"))
		}
		if err != nil {
			return err
		}
		writeJSON(w, 200, prs)
		return nil
	})
	h("PATCH /api/v1/projects/{id}", auth.Maintainer.On(auth.Project), a.patchProject)
	// deleting removes everything the project or chat made, everywhere (cleanup.go)
	// (in the background: stopping containers and removing files can take a while; the apps
	// hear of it through project_deleted / thread_deleted)
	h("DELETE /api/v1/projects/{id}", auth.Maintainer.On(auth.Project).Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		go a.e.DeleteProjectLogged(r.PathValue("id"))
		return ok(w, nil)
	})
	h("DELETE /api/v1/threads/{id}", auth.Member.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		t, err := a.st.Thread(r.PathValue("id"))
		if err != nil {
			return err
		}
		if t.Kind == "orchestrator" && t.ParentID == "" { // (it goes with its project)
			return core.ErrDeleteMain
		}
		go a.e.DeleteChatLogged(r.PathValue("id"))
		return ok(w, nil)
	})
	h("POST /api/v1/projects/{id}/build", auth.Maintainer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		id := r.PathValue("id")
		if _, err := a.st.Project(id); err != nil {
			return err
		}
		force := r.URL.Query().Get("force") == "1"
		if !force && a.e.ImageUpToDate(r.Context(), id) {
			writeJSON(w, 200, map[string]string{"status": "ready"})
			return nil
		}
		go func() {
			ctx, cancel := context.WithTimeout(context.Background(), time.Hour)
			defer cancel()
			_, _ = a.e.EnsureProjectImage(ctx, id, force)
		}()
		writeJSON(w, 202, map[string]string{"status": "building"})
		return nil
	})
	h("PUT /api/v1/projects/{id}/secrets/{name}", auth.Maintainer.On(auth.Project), a.putSecret)
	// the project's package caches (Go, npm, pip, uv, Composer, Bundler) on this server,
	// emptied: its chats download again (core/caches.go)
	h("DELETE /api/v1/projects/{id}/cache", auth.Maintainer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.e.ClearProjectCache(r.PathValue("id")))
	})
	h("DELETE /api/v1/projects/{id}/secrets/{name}", auth.Maintainer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		defer a.e.InvalidateSecrets(r.PathValue("id"))
		return ok(w, a.st.DeleteSecret(r.PathValue("id"), r.PathValue("name")))
	})
	h("GET /api/v1/projects/{id}/threads", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		ts, err := a.st.Threads(r.PathValue("id"))
		if err != nil {
			return err
		}
		for i := range ts {
			ts[i].Pending, _ = a.st.PendingMail(ts[i].ID)
		}
		writeJSON(w, 200, nonNil(ts))
		return nil
	})
	h("POST /api/v1/projects/{id}/threads", auth.Member.On(auth.Project), a.createThread)
	// spawns the coordinator asked for and the agent limit refused, still pending (core/state.go),
	// oldest first: the coordinator starts or drops them, and the user may drop one from an app
	// (open like other deletes: access-decisions.md)
	h("GET /api/v1/pending-spawns", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		ps, err := a.st.AllPendingSpawns()
		if err != nil {
			return err
		}
		writeJSON(w, 200, only(a, r, ps, func(x store.PendingSpawn) string { return x.ProjectID }))
		return nil
	})
	h("DELETE /api/v1/pending-spawns/{id}", auth.Member.On(auth.Spawn), func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.e.DropPendingSpawn(r.PathValue("id"), r.URL.Query().Get("reason")))
	})
	h("GET /api/v1/projects/{id}/pending-spawns", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		ps, err := a.st.ProjectPendingSpawns(r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, ps)
		return nil
	})
	h("GET /api/v1/projects/{id}/memory", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		files, err := a.e.MemoryList(r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, nonNil(files))
		return nil
	})
	h("GET /api/v1/projects/{id}/memory/{path...}", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		c, err := a.e.MemoryRead(r.PathValue("id"), r.PathValue("path"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, map[string]string{"path": r.PathValue("path"), "content": c})
		return nil
	})
	h("PUT /api/v1/projects/{id}/memory/{path...}", auth.Maintainer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		var req struct {
			Content string `json:"content"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		return ok(w, a.e.MemoryWrite(r.PathValue("id"), "", r.PathValue("path"), req.Content, "edited by user"))
	})
	h("GET /api/v1/projects/{id}/memory-search", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		hits, err := a.e.MemorySearch(r.Context(), r.PathValue("id"), r.URL.Query().Get("q"), 20)
		if err != nil {
			return err
		}
		writeJSON(w, 200, hits)
		return nil
	})
	// how memory is searched: keyword (always) plus an optional embedding model
	h("GET /api/v1/memory-search", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		st, err := a.e.MemorySearchStatus()
		if err != nil {
			return err
		}
		writeJSON(w, 200, st)
		return nil
	})
	h("PUT /api/v1/memory-search", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			EmbeddingModel string `json:"embedding_model"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		return ok(w, a.e.SetEmbeddingModel(r.Context(), req.EmbeddingModel))
	})
	h("DELETE /api/v1/projects/{id}/memory/{path...}", auth.Maintainer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		if _, err := a.st.Project(r.PathValue("id")); err != nil {
			return err
		}
		return ok(w, a.e.MemoryDelete(r.PathValue("id"), r.PathValue("path")))
	})
	a.memoryTidyRoutes(h) // memtidy.go
	a.automationRoutes(h) // (and the schedules routes from before, as aliases)
	a.artifactRoutes(h)   // list, search and delete
	a.reviewRoutes(h)     // code review comments on a chat's diff
	a.exportRoutes(h)     // chats as JSON Lines (export.go)
	// All chats of all projects (the sidebar), with their undelivered-message counts.
	h("GET /api/v1/threads", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		ts, err := a.st.Threads("")
		if err != nil {
			return err
		}
		ts = only(a, r, ts, func(t store.Thread) string { return t.ProjectID })
		pending, err := a.st.PendingMailCounts()
		if err != nil {
			return err
		}
		for i := range ts {
			ts[i].Pending = pending[ts[i].ID]
		}
		writeJSON(w, 200, nonNil(ts))
		return nil
	})
	h("GET /api/v1/usage", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		days, _ := strconv.Atoi(r.URL.Query().Get("days"))
		if days <= 0 || days > 366 {
			days = 30
		}
		u, err := a.e.Usage(days)
		if err != nil {
			return err
		}
		writeJSON(w, 200, only(a, r, u, func(x store.Usage) string { return x.ProjectID }))
		return nil
	})
	h("GET /api/v1/last_event", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		id, err := a.st.LastEventID("")
		if err != nil {
			return err
		}
		writeJSON(w, 200, map[string]int64{"id": id})
		return nil
	})
	h("GET /api/v1/projects/{id}/last_event", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		id, err := a.st.LastEventID(r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, map[string]int64{"id": id})
		return nil
	})
	h("GET /api/v1/projects/{id}/events", auth.Viewer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		since, _ := strconv.ParseInt(r.URL.Query().Get("since"), 10, 64)
		evs, err := a.st.Events(r.PathValue("id"), "", since, 5000)
		if err != nil {
			return err
		}
		writeJSON(w, 200, nonNil(evs))
		return nil
	})
	// threads
	h("GET /api/v1/threads/{id}/changes", auth.Viewer.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		c, err := a.e.Changes(r.Context(), r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, c)
		return nil
	})
	h("GET /api/v1/threads/{id}", auth.Viewer.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		t, err := a.st.Thread(r.PathValue("id"))
		if err != nil {
			return err
		}
		todos, _ := a.st.Todos(t.ID)
		resp := map[string]any{"thread": t, "todos": todos}
		if s, ok := a.e.Stats(t.ID); ok {
			resp["stats"] = s
		}
		if pl := a.e.Placement(t.ID); pl != nil { // why it runs where it does
			resp["placement"] = pl
		}
		writeJSON(w, 200, resp)
		return nil
	})
	h("PATCH /api/v1/threads/{id}", auth.Member.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			ModelID  *string `json:"model_id"`
			Title    *string `json:"title"`
			Archived *bool   `json:"archived"`
			Effort   *string `json:"effort"` // a level the chat's (new) model takes; "" clears
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		id := r.PathValue("id")
		if req.Effort != nil { // checked against the model it will have, before anything changes
			model := ""
			if req.ModelID != nil {
				model = *req.ModelID
			} else if t, err := a.st.Thread(id); err == nil {
				model = t.ModelID
			} else {
				return err
			}
			if err := a.e.CheckEffort(model, *req.Effort); err != nil {
				return err
			}
			if err := a.mayUseEffort(a.st.ProjectOf("thread", id), *req.Effort); err != nil {
				return err
			}
		}
		if req.Title != nil {
			if err := a.st.SetThreadField(id, "title", strings.TrimSpace(*req.Title)); err != nil {
				return err
			}
		}
		if req.ModelID != nil {
			if err := a.mayUseModel(r, a.st.ProjectOf("thread", id), *req.ModelID); err != nil {
				return err
			}
			if err := a.e.SetModel(id, *req.ModelID); err != nil {
				return err
			}
		}
		if req.Effort != nil {
			if err := a.e.SetEffort(id, *req.Effort); err != nil {
				return err
			}
		}
		if req.Archived != nil {
			if err := a.e.SetArchived(id, *req.Archived); err != nil {
				return err
			}
		}
		t, err := a.st.Thread(id)
		if err != nil {
			return err
		}
		writeJSON(w, 200, t)
		return nil
	})
	// ?since=N: the events after N, oldest first, at most 5000 a page. ?last=N: the newest N
	// instead (with &before=ID, the newest N before that id), still oldest first: the apps
	// open a chat at its end and read further back as it's scrolled up.
	h("GET /api/v1/threads/{id}/events", auth.Viewer.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		q := r.URL.Query()
		var evs []store.Event
		var err error
		if last, _ := strconv.Atoi(q.Get("last")); last > 0 {
			before, _ := strconv.ParseInt(q.Get("before"), 10, 64)
			evs, err = a.st.LastEvents(r.PathValue("id"), before, last)
		} else {
			since, _ := strconv.ParseInt(q.Get("since"), 10, 64)
			evs, err = a.st.Events("", r.PathValue("id"), since, 5000)
		}
		if err != nil {
			return err
		}
		if q.Get("lean") == "1" {
			leanEvents(evs)
		}
		writeJSON(w, 200, nonNil(evs))
		return nil
	})
	h("POST /api/v1/threads/{id}/messages", auth.Member.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Text        string             `json:"text"`
			Grant       store.Grant        `json:"grant"`
			Attachments []store.Attachment `json:"attachments"` // sha and name; the rest is the server's
			Mentions    []core.Mention     `json:"mentions"`    // models picked with @ (mentions.go)
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if err := a.mayGrant(r, a.st.ProjectOf("thread", r.PathValue("id")), req.Grant); err != nil {
			return err
		}
		if err := a.actsFor(r, r.PathValue("id")); err != nil {
			return err
		}
		return ok(w, a.e.PostUserMessageWith(r.PathValue("id"), req.Text, req.Grant, req.Attachments, req.Mentions))
	})
	// A file removed from the message being written: gone from the server at once.
	h("DELETE /api/v1/threads/{id}/attachments/{sha}", auth.Member.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.e.DropAttachment(r.PathValue("id"), r.PathValue("sha")))
	})
	// A file to send with a message: the raw bytes, ?name= the file's name. The answer is
	// the ref to send ({sha, name, mime, size}); the type is sniffed from the bytes.
	h("POST /api/v1/threads/{id}/attachments", auth.Member.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		data, err := io.ReadAll(http.MaxBytesReader(w, r.Body, core.MaxAttachmentSize))
		if tooBig := (*http.MaxBytesError)(nil); errors.As(err, &tooBig) {
			writeJSON(w, http.StatusRequestEntityTooLarge, map[string]string{"error": fmt.Sprintf("file too large (max %d MB)", core.MaxAttachmentSize>>20)})
			return nil
		} else if err != nil {
			return err
		}
		att, err := a.e.UploadAttachment(r.PathValue("id"), r.URL.Query().Get("name"), data)
		if err != nil {
			return err
		}
		writeJSON(w, 201, att)
		return nil
	})
	h("POST /api/v1/threads/{id}/stop", auth.Member.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		return ok(w, a.e.Stop(r.PathValue("id"), r.URL.Query().Get("tree") == "1"))
	})
	// The composer's /compact and /clear: summarise the chat's context now, or start its
	// agent's next turn from a fresh session (the transcript stays). 202: under way, or
	// after_turn when the chat is at work (it happens when the turn ends). 409: nothing to
	// compact. The chat shows context_compacted / context_cleared when it's done.
	h("POST /api/v1/threads/{id}/compact", auth.Member.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		res, err := a.e.CompactContext(r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, http.StatusAccepted, res)
		return nil
	})
	h("POST /api/v1/threads/{id}/clear", auth.Member.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		res, err := a.e.ClearContext(r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, http.StatusAccepted, res)
		return nil
	})
	// Done: archive the chat and its helpers and free their disk. 409 when it can't be done
	// now (a helper still working, unsaved work: listed in "uncommitted"); ?discard=1 frees
	// workspaces with unsaved work anyway.
	// Delete archived chats (with their helpers): the ones given, or all archived more than
	// older_than_days ago (0: all). It answers what goes and what stays (and why) at once;
	// the deleting itself runs on, and the apps hear thread_deleted.
	h("POST /api/v1/projects/{id}/archive/delete", auth.Maintainer.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			IDs       []string `json:"ids"`
			OlderThan *int     `json:"older_than_days"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if len(req.IDs) == 0 && (req.OlderThan == nil || *req.OlderThan < 0) {
			return fmt.Errorf("give ids, or older_than_days")
		}
		if req.OlderThan != nil && *req.OlderThan > 36500 {
			return fmt.Errorf("older_than_days: at most 36500")
		}
		older := 0
		if req.OlderThan != nil {
			older = *req.OlderThan
		}
		plan, err := a.e.PlanArchiveDelete(r.PathValue("id"), req.IDs, time.Duration(older)*24*time.Hour)
		if err != nil {
			return err
		}
		go a.e.DeleteArchived(plan)
		writeJSON(w, 200, plan)
		return nil
	})
	// Archived chats are deleted on their own this many days after they were archived or
	// last active (0: never).
	// The server's default advisor model ("" for none); a project can choose another or none.
	h("GET /api/v1/settings/advisor", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		writeJSON(w, 200, map[string]string{"model": a.e.AdvisorModel()})
		return nil
	})
	h("PUT /api/v1/settings/advisor", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Model string `json:"model"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		before := a.e.AdvisorModel()
		if err := a.e.SetAdvisorModel(strings.TrimSpace(req.Model)); err != nil {
			return err
		}
		if a.e.AdvisorModel() != before { // chats of projects on the server's default learn of it
			a.e.ReloadAgents(func(t *store.Thread) bool {
				p, err := a.st.Project(t.ProjectID)
				return err == nil && p.Advisor == ""
			})
		}
		a.e.Emit("", "", "advisor", map[string]string{"model": a.e.AdvisorModel()}, true) // (every app's settings follow)
		writeJSON(w, 200, map[string]string{"model": a.e.AdvisorModel()})
		return nil
	})
	h("GET /api/v1/settings/retention", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		writeJSON(w, 200, map[string]int{"days": a.e.RetentionDays()})
		return nil
	})
	// The repository policy: where local repositories may live, and the user's own git
	// servers (core/repopolicy.go). PUT replaces the lists it's given (a list left out stays)
	// and answers both as saved.
	h("GET /api/v1/settings/repositories", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		writeJSON(w, 200, a.e.RepoPolicy())
		return nil
	})
	h("PUT /api/v1/settings/repositories", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			LocalFolders *[]string `json:"local_folders"`
			PrivateHosts *[]string `json:"private_hosts"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		pol := a.e.RepoPolicy()
		if req.LocalFolders != nil {
			pol.LocalFolders = *req.LocalFolders
		}
		if req.PrivateHosts != nil {
			pol.PrivateHosts = *req.PrivateHosts
		}
		saved, err := a.e.SetRepoPolicy(pol)
		if err != nil {
			return err
		}
		writeJSON(w, 200, saved)
		return nil
	})
	h("PUT /api/v1/settings/retention", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Days int `json:"days"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		return ok(w, a.e.SetRetentionDays(req.Days))
	})
	h("POST /api/v1/threads/{id}/done", auth.Member.On(auth.Thread), func(w http.ResponseWriter, r *http.Request) error {
		res, err := a.e.MarkDone(r.Context(), r.PathValue("id"), "user", r.URL.Query().Get("discard") == "1")
		var refusal *core.DoneRefusal
		if errors.As(err, &refusal) {
			writeJSON(w, http.StatusConflict, refusal)
			return nil
		}
		if err != nil {
			return err
		}
		writeJSON(w, 200, res)
		return nil
	})
	// artifacts
	h("GET /api/v1/artifacts/{id}", auth.Viewer.On(auth.Artifact), func(w http.ResponseWriter, r *http.Request) error {
		v, _ := strconv.Atoi(r.URL.Query().Get("version"))
		ar, err := a.st.Artifact(r.PathValue("id"), v)
		if err != nil {
			return err
		}
		writeJSON(w, 200, ar)
		return nil
	})
	h("PUT /api/v1/artifacts/{id}", auth.Member.On(auth.Artifact), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Content     string `json:"content"`
			BaseVersion int    `json:"base_version"`
			Title       string `json:"title"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		ar, err := a.st.UpdateArtifact(r.PathValue("id"), req.BaseVersion, req.Content, "user", req.Title)
		if err != nil {
			return err
		}
		a.e.Emit(ar.ProjectID, ar.ThreadID, "artifact", map[string]any{"id": ar.ID, "title": ar.Title, "kind": ar.Kind, "version": ar.Version, "action": "updated", "by": "user"}, false)
		writeJSON(w, 200, ar)
		return nil
	})
	// inbox
	h("GET /api/v1/inbox", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		items, err := a.st.Inbox(r.URL.Query().Get("all") != "1")
		if err != nil {
			return err
		}
		writeJSON(w, 200, nonNil(only(a, r, items, func(x store.InboxItem) string { return x.ProjectID })))
		return nil
	})
	// a push or PR approval's staged commit, as approving publishes it (read on the host)
	h("GET /api/v1/inbox/{id}/diff", auth.Viewer.On(auth.Inbox), func(w http.ResponseWriter, r *http.Request) error {
		d, err := a.e.ApprovalDiff(r.Context(), r.PathValue("id"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, d)
		return nil
	})
	h("POST /api/v1/inbox/{id}/answer", auth.Member.On(auth.Inbox), func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Text   string `json:"text"`
			Always bool   `json:"always"` // a connected tool's call: approve and always allow that tool
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		// an approval (a push, a pull request, a skill, an automation, a tool call) is for a
		// maintainer; questions and notices for anyone who works in the project
		it, err := a.st.InboxItem(r.PathValue("id"))
		if err != nil {
			return err
		}
		if it.Kind == "approval" || askedPR(it) {
			if err := a.mayIn(r, it.ProjectID, auth.Maintainer); err != nil {
				return err
			}
		}
		if it.ThreadID != "" { // (the turn it resumes runs for whoever answered)
			if err := a.actsFor(r, it.ThreadID); err != nil {
				return err
			}
		}
		if err := a.e.AnswerInboxAlways(r.PathValue("id"), req.Text, req.Always); err != nil {
			return err
		}
		if p := auth.From(r.Context()); it.Kind == "approval" && p != nil && p.UserID != "" {
			// an agent's automation proposal, approved: it runs for whoever approved it
			if err := a.st.OwnApproved(it.ThreadID, p.UserID); err != nil {
				return err
			}
		}
		return ok(w, nil)
	})
	// blobs
	h("GET /api/v1/blobs/{sha}", auth.Viewer.On(auth.Blob), func(w http.ResponseWriter, r *http.Request) error {
		b, err := a.st.Blob(r.PathValue("sha"))
		if err != nil {
			return err
		}
		f, err := os.Open(a.e.BlobPath(b.SHA))
		if err != nil {
			return store.ErrNotFound
		}
		defer f.Close()
		w.Header().Set("Content-Type", b.Mime)
		w.Header().Set("Content-Security-Policy", "default-src 'none'; sandbox")
		w.Header().Set("X-Content-Type-Options", "nosniff")
		w.Header().Set("Cache-Control", "private, max-age=31536000, immutable")
		http.ServeContent(w, r, b.Name, time.Time{}, f) // supports Range for video seeking
		return nil
	})
	h("GET /api/v1/presets", auth.SignedIn, func(w http.ResponseWriter, r *http.Request) error {
		writeJSON(w, 200, core.Presets)
		return nil
	})
	h("GET /api/v1/stream", auth.SignedIn, a.stream)
	// connections (GitHub / GitLab)
	h("GET /api/v1/connections", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		v, err := a.e.ConnectionViews(r.Context())
		if err != nil {
			return err
		}
		writeJSON(w, 200, v)
		return nil
	})
	h("POST /api/v1/connections/gitlab", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Name    string `json:"name"`
			BaseURL string `json:"base_url"`
			Token   string `json:"token"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		c, err := a.e.ConnectGitLab(r.Context(), req.Name, req.BaseURL, req.Token)
		if err != nil {
			return err
		}
		a.e.Emit("", "", "connection", map[string]string{"id": c.ID, "kind": "gitlab"}, true)
		writeJSON(w, 201, a.e.ConnectionView(r.Context(), *c))
		return nil
	})
	h("POST /api/v1/connections/github", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		// The user's browser finishes the setup on github.com; see connectRoutes.
		var req struct {
			Name string `json:"name"`
		}
		if err := decode(r, &req); err != nil { // older clients send no body
			return err
		}
		name, err := a.e.GitHubSetupName(req.Name)
		if err != nil {
			return err
		}
		writeJSON(w, 200, map[string]string{"url": a.base + "/connect/github/start?state=" + a.e.NewGitHubSetup(name)})
		return nil
	})
	h("POST /api/v1/connections/github/token", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		var req struct {
			Name  string `json:"name"`
			Token string `json:"token"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		c, err := a.e.ConnectGitHubToken(r.Context(), req.Name, req.Token)
		if err != nil {
			return err
		}
		a.e.Emit("", "", "connection", map[string]string{"id": c.ID, "kind": "github"}, true)
		writeJSON(w, 201, a.e.ConnectionView(r.Context(), *c))
		return nil
	})
	h("PATCH /api/v1/connections/{id}", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		// {name}: rename; {token}: replace a personal access token (same account); or both.
		var req struct {
			Name  *string `json:"name"`
			Token *string `json:"token"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if req.Name == nil && req.Token == nil {
			return errors.New("send a name or a token")
		}
		// both or neither: the token is checked, then name and token change together
		c, err := a.e.UpdateConnection(r.Context(), r.PathValue("id"), req.Name, req.Token)
		if err != nil {
			return err
		}
		a.e.Emit("", "", "connection", map[string]string{"id": c.ID, "kind": c.Kind}, true)
		writeJSON(w, 200, a.e.ConnectionView(r.Context(), *c))
		return nil
	})
	h("GET /api/v1/connections/{id}/repos", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		repos, err := a.e.Repos(r.Context(), r.PathValue("id"), r.URL.Query().Get("q"))
		if err != nil {
			return err
		}
		writeJSON(w, 200, nonNil(repos))
		return nil
	})
	h("DELETE /api/v1/connections/{id}", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		a.e.ForgetConnection(r.PathValue("id"))
		return ok(w, a.st.DeleteConnection(r.PathValue("id")))
	})
	// The project's one main chat: its orchestrator (created on first use).
	h("POST /api/v1/projects/{id}/main", auth.Member.On(auth.Project), func(w http.ResponseWriter, r *http.Request) error {
		t, err := a.e.MainThread(r.PathValue("id"))
		if err != nil {
			return err
		}
		a.e.WarmUp(t) // the project was opened: its next message shouldn't wait
		writeJSON(w, 200, t)
		return nil
	})
	if a.mode() != modeRequired {
		a.setupCode() // logged, and in <data>/setup-code
	}
	root := http.NewServeMux()
	a.connectRoutes(root)
	a.machineRoutes(h, root)
	a.skillRoutes(h)
	a.mcpRoutes(h) // connected tools (mcp.go)
	root.Handle("/", a.guard(gzipJSON(mux)))
	return a, root
}

// connectRoutes serve the browser side of the GitHub App setup. GitHub sends the browser
// here, so they sit outside the web-page guard; each step is authorised by a single-use
// random state instead.
func (a *API) connectRoutes(mux *http.ServeMux) {
	page := func(w http.ResponseWriter, title, body string) {
		w.Header().Set("Content-Type", "text/html; charset=utf-8")
		w.Header().Set("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; form-action https://github.com; script-src 'unsafe-inline'")
		fmt.Fprintf(w, `<!doctype html><meta charset="utf-8"><title>%s</title><body style="font:16px system-ui;background:#1a1b26;color:#c0caf5;display:grid;place-items:center;height:90vh"><div style="max-width:520px;text-align:center"><h2>%s</h2>%s</div>`, html.EscapeString(title), html.EscapeString(title), body)
	}
	mux.HandleFunc("GET /connect/github/start", func(w http.ResponseWriter, r *http.Request) {
		name, valid := a.e.TakeGitHubState(r.URL.Query().Get("state"))
		if !valid {
			page(w, "Link expired", "<p>Start again from Switchboard's settings.</p>")
			return
		}
		next := a.e.NewGitHubSetup(name) // the callback step gets its own state
		manifest, _ := json.Marshal(core.GitHubManifest(a.base))
		page(w, "Creating your Switchboard GitHub App…", fmt.Sprintf(`<p>GitHub will ask you to confirm. The app is private to your account.</p>
<form id="f" method="post" action="https://github.com/settings/apps/new?state=%s"><input type="hidden" name="manifest" value="%s"><button>Continue to GitHub</button></form>
<script>document.getElementById("f").submit()</script>`, url.QueryEscape(next), html.EscapeString(string(manifest))))
	})
	mux.HandleFunc("GET /connect/github/callback", func(w http.ResponseWriter, r *http.Request) {
		name, valid := a.e.TakeGitHubState(r.URL.Query().Get("state"))
		if !valid {
			page(w, "Link expired", "<p>Start again from Switchboard's settings.</p>")
			return
		}
		c, slug, err := a.e.CompleteGitHubApp(r.Context(), r.URL.Query().Get("code"), name)
		if err != nil {
			page(w, "GitHub setup failed", "<p>"+html.EscapeString(err.Error())+"</p>")
			return
		}
		a.e.Emit("", "", "connection", map[string]string{"id": c.ID, "kind": "github"}, true)
		http.Redirect(w, r, "https://github.com/apps/"+url.PathEscape(slug)+"/installations/new", http.StatusFound)
	})
	mux.HandleFunc("GET /connect/github/installed", func(w http.ResponseWriter, r *http.Request) {
		// Installing (or changing repositories) on github.com lands here. Nothing is recorded:
		// installations are read live from GitHub with the app's key, so this only refreshes.
		a.e.ForgetConnection("")
		a.e.Emit("", "", "connection", map[string]string{"kind": "github"}, true)
		page(w, "GitHub is connected", "<p>You can close this tab. Your repositories are now available in Switchboard.</p>")
	})
}

// guard: there are no accounts or tokens, since the server is reached on the user's mesh (or
// this computer) only, and everything that reaches it may use and manage it. Agents can't
// reach it: their containers have no network, and their proxy refuses local and mesh
// addresses. A web page in a browser could send it requests (though not read the answers), so
// one that changes something is refused when a page sent it (browsers mark those with Origin
// or Sec-Fetch-Site), unless it's one of the server's own pages. Reading stays open to
// navigations, like GitHub sending the browser back after connecting.
func (a *API) guard(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		changes := r.Method != http.MethodGet && r.Method != http.MethodHead
		site := r.Header.Get("Sec-Fetch-Site")
		if o := r.Header.Get("Origin"); changes && (o != "" && !a.ownOrigin(o) || site == "cross-site" || site == "same-site") {
			writeJSON(w, http.StatusForbidden, map[string]string{"error": "requests from web pages aren't accepted"})
			return
		}
		next.ServeHTTP(w, r)
	})
}

// ---------- handlers ----------

func (a *API) listProviders(w http.ResponseWriter, r *http.Request) error {
	ps, err := a.st.Providers()
	if err != nil {
		return err
	}
	writeJSON(w, 200, nonNil(ps))
	return nil
}

func (a *API) createProvider(w http.ResponseWriter, r *http.Request) error {
	var req struct {
		Name    string `json:"name"`
		Kind    string `json:"kind"`
		BaseURL string `json:"base_url"`
		APIKey  string `json:"api_key"`
	}
	err := decode(r, &req)
	if err != nil {
		return err
	}
	if req.Name, err = core.ProviderName(req.Name); err != nil {
		return err
	}
	kind, base, err := core.NormalizeProvider(req.Kind, strings.TrimSpace(req.BaseURL), strings.TrimSpace(req.APIKey))
	if err != nil {
		return err
	}
	if kind == core.KindOpenRouter { // (a new vendor provider may name its own address; this one can't)
		if err := core.CheckProviderKey(r.Context(), &store.Provider{Name: req.Name, Kind: kind, BaseURL: base}, strings.TrimSpace(req.APIKey)); err != nil {
			return err
		}
	}
	p, err := a.st.CreateProvider(req.Name, kind, base, strings.TrimSpace(req.APIKey))
	if err != nil {
		return err
	}
	models, err := a.e.RefreshModels(r.Context(), p.ID)
	resp := map[string]any{"provider": p, "models": nonNil(models)}
	if err != nil {
		resp["warning"] = "saved, but could not list models: " + err.Error()
	}
	writeJSON(w, 201, resp)
	return nil
}

type projectReq struct {
	Name         *string            `json:"name"`
	Repos        *[]store.Repo      `json:"repos"`
	Bootstrap    *string            `json:"bootstrap"`
	StartHook    *string            `json:"start_hook"`
	Env          *map[string]string `json:"env"`
	DefaultModel *string            `json:"default_model"`
	Network      *string            `json:"network"`
	Allow        *[]string          `json:"allow"`
	Permission   *string            `json:"permission"`
	// chats run only on machines with all of these labels
	MachineLabels *[]string `json:"machine_labels"`
	FallbackModel *string   `json:"fallback_model"`
	// the advisor its chats consult: "" the server's default, "off" none, or a model id
	Advisor *string `json:"advisor"`
	// its chats' reasoning effort when they set none (for models that take it); "" the model's
	DefaultEffort *string `json:"default_effort"`
	// the model agents start on when none is named; "" the model of the chat that starts them
	DefaultAgentModel *string `json:"default_agent_model"`
}

func (req projectReq) apply(p *store.Project, st *store.Store) error {
	if req.Name != nil {
		p.Name = strings.TrimSpace(*req.Name)
	}
	if req.Repos != nil {
		if err := core.ValidateRepos(*req.Repos); err != nil {
			return err
		}
		p.Repos = *req.Repos
	}
	if req.Bootstrap != nil {
		p.Bootstrap = *req.Bootstrap
	}
	if req.StartHook != nil {
		p.StartHook = *req.StartHook
	}
	if req.Env != nil {
		for k := range *req.Env {
			if !envNameOK(k) {
				return fmt.Errorf("invalid variable name %q", k)
			}
		}
		p.Env = *req.Env
	}
	if req.DefaultModel != nil {
		if *req.DefaultModel != "" {
			if _, err := st.Model(*req.DefaultModel); err != nil {
				return fmt.Errorf("unknown model %q", *req.DefaultModel)
			}
		}
		p.DefaultModel = *req.DefaultModel
	}
	if req.Network != nil {
		switch *req.Network {
		case "open", "restricted", "none":
			p.Network = *req.Network
		default:
			return fmt.Errorf("network must be open, restricted or none")
		}
	}
	if req.Permission != nil {
		if *req.Permission != "auto" && *req.Permission != "ask" {
			return fmt.Errorf("permission must be auto or ask")
		}
		p.Permission = *req.Permission
	}
	if req.Allow != nil {
		p.Allow = *req.Allow
	}
	if req.MachineLabels != nil {
		p.MachineLabels = core.CleanLabels(*req.MachineLabels)
	}
	if req.FallbackModel != nil {
		if *req.FallbackModel != "" {
			if _, err := st.Model(*req.FallbackModel); err != nil {
				return fmt.Errorf("unknown fallback model %q", *req.FallbackModel)
			}
		}
		p.FallbackModel = *req.FallbackModel
	}
	if req.DefaultAgentModel != nil {
		v := strings.TrimSpace(*req.DefaultAgentModel)
		if v != "" {
			m, err := st.Model(v)
			if err != nil {
				return fmt.Errorf("unknown agent model %q", v)
			}
			if !core.CanRunAgents(*m) {
				return fmt.Errorf("%s can't run agents (it doesn't use tools, or is an embedding model)", m.Name)
			}
		}
		p.DefaultAgentModel = v
	}
	if req.Advisor != nil {
		v := strings.TrimSpace(*req.Advisor)
		if v != "" && v != "off" {
			if _, err := st.Model(v); err != nil {
				return fmt.Errorf("unknown advisor model %q (use a model id, \"off\", or empty for the server's default)", v)
			}
		}
		p.Advisor = v
	}
	if req.DefaultEffort != nil {
		if err := core.ValidEffortLevel(*req.DefaultEffort); err != nil {
			return err
		}
		p.DefaultEffort = *req.DefaultEffort
	}
	if p.Name == "" {
		return fmt.Errorf("name is required")
	}
	return nil
}

func envNameOK(k string) bool {
	if k == "" {
		return false
	}
	for i, c := range k {
		if !(c == '_' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (i > 0 && c >= '0' && c <= '9')) {
			return false
		}
	}
	return true
}

func (a *API) createProject(w http.ResponseWriter, r *http.Request) error {
	var req projectReq
	if err := decode(r, &req); err != nil {
		return err
	}
	p := &store.Project{Network: "open"}
	if err := req.apply(p, a.st); err != nil {
		return err
	}
	if err := a.e.ValidateRepoConns(p.Repos); err != nil {
		return err
	}
	if err := a.e.CheckNewRepos(r.Context(), p.Repos, nil); err != nil {
		return err
	}
	if p.DefaultModel == "" { // pick the first tool-capable model
		ms, _ := a.st.Models()
		for _, m := range ms {
			if m.Caps.Tools == nil || *m.Caps.Tools {
				p.DefaultModel = m.ID
				break
			}
		}
	}
	if err := a.st.CreateProject(p); err != nil {
		return err
	}
	if who := auth.From(r.Context()); who != nil && !who.Admin && !who.Legacy {
		// (someone allowed to create projects who isn't an admin: it's theirs to run)
		if err := a.st.SetMember(p.ID, who.UserID, store.RoleMaintainer, "manual", who.UserID); err != nil {
			return err
		}
	}
	a.e.Emit(p.ID, "", "project", p, false)
	if p.DefaultModel != "" {
		_, _ = a.e.MainThread(p.ID) // every project has one main chat
	}
	writeJSON(w, 201, p)
	return nil
}

func (a *API) getProject(w http.ResponseWriter, r *http.Request) error {
	p, err := a.st.Project(r.PathValue("id"))
	if err != nil {
		return err
	}
	secs, _ := a.st.Secrets(p.ID)
	// repo_problems: the repositories the repository policy doesn't allow (name → message);
	// the project's chats won't start until they're allowed or changed
	// mcp_hosts / mcp_reach: what its chats reach through Switchboard's connected tools (the
	// Network section says so)
	reach := a.e.McpHosts(p.ID)
	hosts := []string{}
	for _, x := range reach {
		hosts = append(hosts, x.Host)
	}
	writeJSON(w, 200, map[string]any{"project": p, "secrets": nonNil(secs), "repo_problems": a.e.RepoProblems(r.Context(), p),
		"mcp_hosts": hosts, "mcp_reach": reach})
	return nil
}

func (a *API) patchProject(w http.ResponseWriter, r *http.Request) error {
	var req projectReq
	if err := decode(r, &req); err != nil {
		return err
	}
	p, err := a.st.Project(r.PathValue("id"))
	if err != nil {
		return err
	}
	permission, advisor, agentModel := p.Permission, p.Advisor, p.DefaultAgentModel
	before := p.Repos
	if err := req.apply(p, a.st); err != nil {
		return err
	}
	for _, m := range []string{p.DefaultModel, p.DefaultAgentModel, p.Advisor, p.FallbackModel} {
		if _, err := a.st.Model(m); err != nil {
			continue // (not a model: none, or the advisor "off")
		}
		if err := a.mayUseModel(r, p.ID, m); err != nil {
			return err
		}
	}
	if err := a.mayUseEffort(p.ID, p.DefaultEffort); err != nil {
		return err
	}
	if err := a.e.ValidateRepoConns(p.Repos); err != nil {
		return err
	}
	if err := a.e.CheckNewRepos(r.Context(), p.Repos, before); err != nil {
		return err
	}
	if err := a.st.UpdateProject(p); err != nil {
		return err
	}
	a.e.Emit(p.ID, "", "project", p, false)
	a.e.ProjectUpdated(p)
	// running chats switch modes, or learn of their advisor (its tool and instructions), after
	// their current turn
	if p.Permission != permission || p.Advisor != advisor {
		a.e.ReloadAgents(func(t *store.Thread) bool { return t.ProjectID == p.ID })
	} else if p.DefaultAgentModel != agentModel { // (those that start agents: their models list names it)
		a.e.ReloadAgents(func(t *store.Thread) bool { return t.ProjectID == p.ID && a.e.CanSpawn(t) })
	}
	if req.Bootstrap != nil { // rebuild in the background; running chats keep their container
		go func() {
			ctx, cancel := context.WithTimeout(context.Background(), time.Hour)
			defer cancel()
			_, _ = a.e.EnsureProjectImage(ctx, p.ID, false)
		}()
	}
	writeJSON(w, 200, p)
	return nil
}

func (a *API) putSecret(w http.ResponseWriter, r *http.Request) error {
	var req struct {
		Value string `json:"value"`
		Scope string `json:"scope"`
	}
	if err := decode(r, &req); err != nil {
		return err
	}
	name := r.PathValue("name")
	if !envNameOK(name) {
		return fmt.Errorf("invalid secret name %q", name)
	}
	switch req.Scope {
	case "":
		req.Scope = "chat"
	case "chat", "start", "build":
	default:
		return fmt.Errorf("scope must be chat, start or build")
	}
	if _, err := a.st.Project(r.PathValue("id")); err != nil {
		return err
	}
	defer a.e.InvalidateSecrets(r.PathValue("id"))
	return ok(w, a.st.PutSecret(r.PathValue("id"), name, req.Value, req.Scope))
}

func (a *API) createThread(w http.ResponseWriter, r *http.Request) error {
	var req struct {
		Title    string         `json:"title"`
		ModelID  string         `json:"model_id"`
		Kind     string         `json:"kind"` // orchestrator | chat
		Text     string         `json:"text"` // optional first message
		Grant    store.Grant    `json:"grant"`
		Mentions []core.Mention `json:"mentions"` // the first message's
	}
	if err := decode(r, &req); err != nil {
		return err
	}
	if err := a.mayGrant(r, r.PathValue("id"), req.Grant); err != nil {
		return err
	}
	p, err := a.st.Project(r.PathValue("id"))
	if err != nil {
		return err
	}
	if req.Kind == "" {
		req.Kind = "chat"
	}
	if req.Kind != "chat" && req.Kind != "orchestrator" {
		return fmt.Errorf("kind must be chat or orchestrator")
	}
	if req.ModelID == "" {
		req.ModelID = p.DefaultModel
	}
	if _, err := a.st.Model(req.ModelID); err != nil {
		return fmt.Errorf("pick a model (add a provider first): %q is unknown", req.ModelID)
	}
	if req.Title == "" {
		req.Title = map[string]string{"orchestrator": "Orchestrator", "chat": "New chat"}[req.Kind]
	}
	t := &store.Thread{ProjectID: p.ID, Kind: req.Kind, Title: req.Title, ModelID: req.ModelID}
	// (no chat is made for a bad first message; one that mentions a model starts on it, and
	// mentions without a token have the server write it into the text)
	switchTo, first, err := a.e.CheckMentions(t, req.Text, req.Mentions)
	if err != nil {
		return err
	}
	if switchTo != "" {
		t.ModelID = switchTo
	}
	if err := a.mayUseModel(r, p.ID, t.ModelID); err != nil {
		return err
	}
	if err := a.st.CreateThread(t); err != nil {
		return err
	}
	if err := a.actsFor(r, t.ID); err != nil {
		return err
	}
	a.e.Emit(p.ID, t.ID, "thread", t, false)
	if strings.TrimSpace(first) != "" {
		if err := a.e.PostUserMessageWith(t.ID, req.Text, req.Grant, nil, req.Mentions); err != nil {
			return err
		}
	}
	writeJSON(w, 201, t)
	return nil
}

// stream is the SSE event feed: replay stored events after ?since=, then live events
// (including ephemeral text deltas). Filter with ?project=.
// streamPing is how often a stream is pinged, and its sign-in checked again.
var streamPing = 20 * time.Second

func (a *API) stream(w http.ResponseWriter, r *http.Request) error {
	fl, okf := w.(http.Flusher)
	if !okf {
		return fmt.Errorf("streaming unsupported")
	}
	project := r.URL.Query().Get("project")
	since, _ := strconv.ParseInt(r.URL.Query().Get("since"), 10, 64)
	if v := r.Header.Get("Last-Event-ID"); v != "" {
		since, _ = strconv.ParseInt(v, 10, 64)
	}
	if project != "" {
		if err := a.mayIn(r, project, auth.Viewer); err != nil {
			return err
		}
	}
	// only the caller's projects (server-wide events: admins), read again when a membership
	// changes, so a removed member stops seeing a project at once
	who := auth.From(r.Context())
	see, rev := a.visibleTo(who), a.st.MembersRev()
	shown := func(ev *store.Event) bool {
		if n := a.st.MembersRev(); n != rev {
			see, rev = a.visibleTo(who), n
		}
		return see(ev.ProjectID)
	}
	sub := a.e.Hub().Subscribe(project)
	defer a.e.Hub().Unsubscribe(sub)
	w.Header().Set("Content-Type", "text/event-stream")
	w.Header().Set("Cache-Control", "no-cache")
	w.Header().Set("X-Accel-Buffering", "no")
	w.WriteHeader(200)
	send := func(ev *store.Event) {
		if !shown(ev) {
			return
		}
		b, _ := json.Marshal(ev)
		if ev.ID > 0 {
			fmt.Fprintf(w, "id: %d\n", ev.ID)
		}
		fmt.Fprintf(w, "data: %s\n\n", b)
	}
	last := since
	replay := func() bool { // stored events after `last`, in pages
		for {
			evs, err := a.st.Events(project, "", last, 1000)
			if err != nil {
				return false
			}
			for i := range evs {
				send(&evs[i])
				last = evs[i].ID
			}
			if len(evs) < 1000 {
				return true
			}
		}
	}
	if !replay() {
		return nil
	}
	fmt.Fprintf(w, "event: ready\ndata: {\"last\":%d}\n\n", last)
	fl.Flush()
	ping := time.NewTicker(streamPing)
	defer ping.Stop()
	for {
		select {
		case <-r.Context().Done():
			return nil
		case <-ping.C:
			// the sign-in is checked again: a stream ends with its session (signed out,
			// disabled, expired) and follows a change of admin rights
			p, why := a.principal(r, "GET /api/v1/stream")
			if why != "" {
				return nil
			}
			if p.Admin != who.Admin {
				who = p
				see = a.visibleTo(who)
			}
			io.WriteString(w, ": ping\n\n")
			fl.Flush()
		case ev := <-sub.C:
			if sub.TakeLagged() && !replay() {
				return nil
			}
			if ev.ID > 0 && ev.ID <= last {
				continue // already replayed
			}
			if ev.ID > 0 {
				last = ev.ID
			}
			send(ev)
			fl.Flush()
		}
	}
}

// ---------- helpers ----------

func decode(r *http.Request, v any) error {
	dec := json.NewDecoder(io.LimitReader(r.Body, 4<<20))
	if err := dec.Decode(v); err != nil && !errors.Is(err, io.EOF) {
		return fmt.Errorf("invalid JSON: %v", err)
	}
	return nil
}

func ok(w http.ResponseWriter, err error) error {
	if err != nil {
		return err
	}
	writeJSON(w, 200, map[string]bool{"ok": true})
	return nil
}

// leanEvents drops what the app's tidy view never shows from a chat's history: the output
// of tool calls and the text of reasoning (most of a chat's bytes). Everything else is as
// stored; the detailed view asks without lean.
func leanEvents(evs []store.Event) {
	for i := range evs {
		var drop string
		switch evs[i].Type {
		case "tool_call":
			drop = "output"
		case "reasoning":
			drop = "text"
		default:
			continue
		}
		var p map[string]json.RawMessage
		if json.Unmarshal(evs[i].Payload, &p) != nil {
			continue
		}
		if _, ok := p[drop]; !ok {
			continue
		}
		delete(p, drop)
		if b, err := json.Marshal(p); err == nil {
			evs[i].Payload = b
		}
	}
}

func writeJSON(w http.ResponseWriter, code int, v any) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(code)
	_ = json.NewEncoder(w).Encode(v)
}

func nonNil[T any](s []T) []T {
	if s == nil {
		return []T{}
	}
	return s
}
