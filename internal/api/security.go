package api

import (
	"fmt"
	"net/http"
	"strings"

	"switchboard/internal/auth"
	"switchboard/internal/core"
	"switchboard/internal/store"
)

// ---------- the server's security at a glance, and metrics ----------

func (a *API) securityRoutes(h route) {
	// What protects this server (admins): where the vault key is, whether the data is on an
	// encrypted volume, TLS on the mesh, single sign-on, and admins without a second factor.
	h("GET /api/v1/settings/security", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		users, err := a.st.Users()
		if err != nil {
			return err
		}
		var admins, weak []string
		for i := range users {
			u := &users[i]
			if u.Admin && !u.Disabled {
				admins = append(admins, u.Name)
				if !a.secondFactor(u) {
					weak = append(weak, u.Name)
				}
			}
		}
		c, _, _ := a.st.SSO()
		writeJSON(w, 200, map[string]any{
			"vault_key":                    a.e.KeySource(),
			"encrypted_volume":             core.EncryptedVolume(a.e.DataDir()),
			"mesh_tls":                     a.net.TLS,
			"managed":                      a.up.managed,
			"sso":                          c != nil && c.Enabled,
			"admins":                       admins,
			"admins_without_second_factor": nonNil(weak),
		})
		return nil
	})
	// Prometheus metrics (admins; scrape with a read-only personal token).
	h("GET /api/v1/metrics", auth.ServerAdmin, func(w http.ResponseWriter, r *http.Request) error {
		users, err := a.st.Users()
		if err != nil {
			return err
		}
		active, disabled := 0, 0
		for _, u := range users {
			if u.Disabled {
				disabled++
			} else {
				active++
			}
		}
		projects, _ := a.st.Projects()
		var b strings.Builder
		gauge := func(name, help string, v any, labels string) {
			fmt.Fprintf(&b, "# HELP %s %s\n# TYPE %s gauge\n%s%s %v\n", name, help, name, name, labels, v)
		}
		gauge("switchboard_users", "People who can sign in.", active, `{state="active"}`)
		fmt.Fprintf(&b, "switchboard_users{state=\"disabled\"} %d\n", disabled)
		gauge("switchboard_projects", "Projects.", len(projects), "")
		gauge("switchboard_live_chats", "Chats with a runtime now.", a.e.LiveChats(), "")
		gauge("switchboard_spend_month_usd", "Model spend this month, the whole server.", a.e.Spent(store.ScopeServer, "").USD, "")
		gauge("switchboard_spend_month_tokens", "Model tokens this month, the whole server.", a.e.Spent(store.ScopeServer, "").Tokens, "")
		paused := 0
		if a.e.Paused() {
			paused = 1
		}
		gauge("switchboard_paused", "1 while an admin has paused every agent.", paused, "")
		w.Header().Set("Content-Type", "text/plain; version=0.0.4; charset=utf-8")
		_, err = w.Write([]byte(b.String()))
		return err
	})
}
