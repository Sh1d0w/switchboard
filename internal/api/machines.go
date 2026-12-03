package api

import (
	_ "embed"
	"errors"
	"net/http"
	"os"
	"strings"
	"switchboard/internal/auth"

	"switchboard/internal/core"
)

//go:embed assets/install-machine.sh
var installScript []byte

// machineRoutes: the pool as the app manages it (adding and removing machines mints and
// revokes access, so only the owner can), and what a new machine downloads.
func (a *API) machineRoutes(h route, root *http.ServeMux) {
	h("GET /api/v1/machines", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		ms, err := a.e.Machines()
		if err != nil {
			return err
		}
		writeJSON(w, 200, ms)
		return nil
	})
	h("POST /api/v1/machines", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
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
		writeJSON(w, 201, machineCreated(a, m, token))
		return nil
	})
	h("PATCH /api/v1/machines/{id}", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		m, err := a.st.Machine(r.PathValue("id"))
		if err != nil {
			return err
		}
		var req struct {
			Name     *string   `json:"name"`
			Labels   *[]string `json:"labels"`
			Capacity *int      `json:"capacity"`
			State    *string   `json:"state"`
			Price    *float64  `json:"price"` // per hour; 0: costs nothing extra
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
		if req.Price != nil {
			m.Price = *req.Price
		}
		if err := a.e.UpdateMachine(m); err != nil {
			return err
		}
		a.e.Emit("", "", "machines", nil, true)
		writeJSON(w, 200, m)
		return nil
	})
	// a live snapshot: CPU, memory, disks, Docker and host facts (the app polls it while open)
	h("GET /api/v1/machines/{id}/usage", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		u, err := a.e.MachineUsage(r.Context(), r.PathValue("id"))
		if errors.Is(err, core.ErrUsageUnavailable) {
			writeJSON(w, http.StatusServiceUnavailable, map[string]string{"error": err.Error()})
			return nil
		}
		if err != nil {
			return err
		}
		writeJSON(w, 200, u)
		return nil
	})
	// A new token for a machine (one that may have leaked): the old one stops working at once,
	// and the machine's chats pause until it runs the install command again with the new one.
	h("POST /api/v1/machines/{id}/token", auth.ServerAdmin.Reauth(), func(w http.ResponseWriter, r *http.Request) error {
		token, err := a.st.NewMachineToken(r.PathValue("id"))
		if err != nil {
			return err
		}
		m, err := a.st.Machine(r.PathValue("id"))
		if err != nil {
			return err
		}
		a.e.Emit("", "", "machines", nil, true)
		writeJSON(w, 200, machineCreated(a, m, token))
		return nil
	})
	h("DELETE /api/v1/machines/{id}", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		// ?force=1: now, without waiting for its chats (its token stops working at once)
		removed, err := a.e.RemoveMachine(r.PathValue("id"), r.URL.Query().Get("force") == "1")
		if err != nil {
			return err
		}
		a.e.Emit("", "", "machines", nil, true)
		writeJSON(w, 200, map[string]bool{"removed": removed})
		return nil
	})

	// what a new machine fetches: the script (public; it asks for the token) and this binary
	root.HandleFunc("GET /machine/install.sh", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/x-shellscript; charset=utf-8")
		_, _ = w.Write(installScript)
	})
	root.HandleFunc("GET /machine/v1/binary", func(w http.ResponseWriter, r *http.Request) {
		tok, _ := strings.CutPrefix(r.Header.Get("Authorization"), "Bearer ")
		if _, err := a.st.MachineByToken(tok); tok == "" || err != nil {
			if err != nil && strings.HasPrefix(tok, "sbm_") && a.e.Empty() { // a new server, perhaps about to be restored
				http.Error(w, "this control plane is new and doesn't know any machines yet", http.StatusServiceUnavailable)
				return
			}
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
