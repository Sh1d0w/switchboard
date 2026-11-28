package api

import (
	_ "embed"
	"net/http"
	"os"
	"strings"
)

//go:embed assets/install-machine.sh
var installScript []byte

// machineRoutes: the pool as the app manages it (adding and removing machines mints and
// revokes access, so only the owner can), and what a new machine downloads.
func (a *API) machineRoutes(h func(pattern string, fn func(w http.ResponseWriter, r *http.Request) error), root *http.ServeMux) {
	h("GET /api/v1/machines", func(w http.ResponseWriter, r *http.Request) error {
		ms, err := a.e.Machines()
		if err != nil {
			return err
		}
		writeJSON(w, 200, ms)
		return nil
	})
	h("POST /api/v1/machines", func(w http.ResponseWriter, r *http.Request) error {
		if !isOwner(r) {
			return errOwnerOnly
		}
		var req struct {
			Name     string   `json:"name"`
			Labels   []string `json:"labels"`
			Capacity int      `json:"capacity"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		req.Name = strings.TrimSpace(req.Name)
		if req.Name == "" || len(req.Name) > 60 {
			return errMachineName
		}
		m, token, err := a.e.CreateMachine(req.Name, req.Labels, req.Capacity)
		if err != nil {
			return err
		}
		// the token is shown once; only its hash is kept
		writeJSON(w, 201, map[string]any{"machine": m, "token": token,
			"install": "curl -fsSL " + a.base + "/machine/install.sh | sh -s -- " + a.base, "server": a.base})
		return nil
	})
	h("PATCH /api/v1/machines/{id}", func(w http.ResponseWriter, r *http.Request) error {
		if !isOwner(r) {
			return errOwnerOnly
		}
		m, err := a.st.Machine(r.PathValue("id"))
		if err != nil {
			return err
		}
		var req struct {
			Name     *string   `json:"name"`
			Labels   *[]string `json:"labels"`
			Capacity *int      `json:"capacity"`
			State    *string   `json:"state"`
		}
		if err := decode(r, &req); err != nil {
			return err
		}
		if req.Name != nil {
			if n := strings.TrimSpace(*req.Name); n != "" && len(n) <= 60 {
				m.Name = n
			}
		}
		if req.Labels != nil {
			m.Labels = *req.Labels
		}
		if req.Capacity != nil {
			m.Capacity = *req.Capacity
		}
		if req.State != nil {
			m.State = *req.State
		}
		if err := a.e.UpdateMachine(m); err != nil {
			return err
		}
		a.e.Emit("", "", "machines", nil, true)
		writeJSON(w, 200, m)
		return nil
	})
	h("DELETE /api/v1/machines/{id}", func(w http.ResponseWriter, r *http.Request) error {
		if !isOwner(r) {
			return errOwnerOnly
		}
		// ?force=1: now, without waiting for its chats (its token stops working at once)
		if err := a.e.RemoveMachine(r.PathValue("id"), r.URL.Query().Get("force") == "1"); err != nil {
			return err
		}
		a.e.Emit("", "", "machines", nil, true)
		return ok(w, nil)
	})

	// what a new machine fetches: the script (public; it asks for the token) and this binary
	root.HandleFunc("GET /machine/install.sh", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/x-shellscript; charset=utf-8")
		_, _ = w.Write(installScript)
	})
	root.HandleFunc("GET /machine/v1/binary", func(w http.ResponseWriter, r *http.Request) {
		tok, _ := strings.CutPrefix(r.Header.Get("Authorization"), "Bearer ")
		if _, err := a.st.MachineByToken(tok); tok == "" || err != nil {
			http.Error(w, "unknown machine", http.StatusUnauthorized)
			return
		}
		exe, err := os.Executable()
		if err != nil {
			http.Error(w, err.Error(), http.StatusInternalServerError)
			return
		}
		w.Header().Set("Content-Type", "application/octet-stream")
		http.ServeFile(w, r, exe)
	})
	root.Handle("/machine/v1/", a.e.MachineAPI())
}

var errMachineName = &apiError{"give the machine a name (up to 60 characters)"}

type apiError struct{ msg string }

func (e *apiError) Error() string { return e.msg }
