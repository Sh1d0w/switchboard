package api

import (
	"context"
	"errors"
	"net/http"
	"time"

	"switchboard/internal/auth"
	"switchboard/internal/core"
	"switchboard/internal/store"
)

// ---------- break-glass: account recovery from the server's own shell ----------

// `switchboardd admin …` talks to the running server over a unix socket in the runtime
// directory that only the server's own user can open (the server holds the data directory,
// so a second process can't open the database). A shell as that user can read every file of
// the server anyway; this is what it needs when every admin is locked out. Each use is
// written to the audit log as "break-glass".

// Server is the API with the break-glass handler beside it.
type Server struct {
	http.Handler              // the API, for the network
	Admin        http.Handler // break-glass, for the 0600 socket only
}

// Options are how the server is run.
type Options struct {
	// Managed: an enterprise deployment updated by its package or image, never from the
	// apps (the apps hide their update offer)
	Managed bool
}

// NewServer serves the API and its break-glass handler.
func NewServer(e *core.Engine, n *Network, restart func(), o Options) *Server {
	a, h := build(e, n, restart)
	a.up.managed = o.Managed
	go a.ssoRecheck(context.Background()) // (the daily check with the identity provider)
	return &Server{Handler: h, Admin: a.breakGlass()}
}

func (a *API) breakGlass() http.Handler {
	mux := http.NewServeMux()
	audit := func(action, target string) {
		_ = a.st.AddAudit(store.AuditEntry{ActorName: "break-glass", Action: action, Target: target, Status: 200})
	}
	byName := func(r *http.Request) (*store.User, error) {
		var req struct {
			Name string `json:"name"`
		}
		if err := decode(r, &req); err != nil {
			return nil, err
		}
		return a.st.UserByName(req.Name)
	}
	serve := func(pattern string, fn handler) {
		mux.HandleFunc(pattern, func(w http.ResponseWriter, r *http.Request) {
			if err := fn(w, r); err != nil {
				code := http.StatusBadRequest
				if errors.Is(err, store.ErrNotFound) {
					code = http.StatusNotFound
				}
				writeJSON(w, code, map[string]string{"error": err.Error()})
			}
		})
	}
	serve("GET /users", func(w http.ResponseWriter, r *http.Request) error {
		l, err := a.st.Users()
		if err != nil {
			return err
		}
		writeJSON(w, 200, map[string]any{"mode": a.mode(), "users": l})
		return nil
	})
	// A one-time code to set a new password with, in the app (Sign in → Use a reset code).
	serve("POST /reset-password", func(w http.ResponseWriter, r *http.Request) error {
		u, err := byName(r)
		if err != nil {
			return err
		}
		code, hash := auth.NewToken(auth.InvitePrefix)
		in := &store.Invite{UserID: u.ID, CreatedBy: "break-glass", Expires: time.Now().Add(resetLife).UnixMilli()}
		if err := a.st.CreateInvite(in, hash); err != nil {
			return err
		}
		audit("breakglass.reset_password", u.Name)
		writeJSON(w, 200, map[string]any{"code": code, "name": u.Name, "expires": in.Expires})
		return nil
	})
	serve("POST /reset-totp", func(w http.ResponseWriter, r *http.Request) error {
		u, err := byName(r)
		if err != nil {
			return err
		}
		if err := a.st.SetTOTP(u.ID, "", 0); err != nil {
			return err
		}
		audit("breakglass.reset_totp", u.Name)
		return ok(w, nil)
	})
	// Enabled again, and an admin (the way back when every admin was disabled).
	serve("POST /make-admin", func(w http.ResponseWriter, r *http.Request) error {
		u, err := byName(r)
		if err != nil {
			return err
		}
		yes, no := true, false
		if _, err := a.st.UpdateUser(u.ID, store.UserChange{Admin: &yes, Disabled: &no}); err != nil {
			return err
		}
		audit("breakglass.make_admin", u.Name)
		return ok(w, nil)
	})
	serve("POST /setup-code", func(w http.ResponseWriter, r *http.Request) error {
		code, err := a.IssueSetupCode()
		if err != nil {
			return err
		}
		audit("breakglass.setup_code", "")
		writeJSON(w, 200, map[string]any{"code": code, "file": a.setupCodeFile()})
		return nil
	})
	return mux
}
