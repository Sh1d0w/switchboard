package api

import (
	"flag"
	"fmt"
	"go/ast"
	"go/parser"
	"go/token"
	"net/http"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"testing"
	"time"

	"switchboard/internal/auth"
	"switchboard/internal/core"
	"switchboard/internal/store"
)

var updateRoutes = flag.Bool("update-routes", false, "rewrite testdata/routes.txt from the registered routes")

func testAPI(t *testing.T) (*API, http.Handler) {
	t.Helper()
	dir := t.TempDir()
	st, err := store.Open(filepath.Join(dir, "db"))
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { st.Close() })
	e, err := core.New(core.Config{DataDir: dir, RunDir: filepath.Join(dir, "run"), UID: os.Getuid(), GID: os.Getgid()}, st)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(e.Close)
	// a server from before accounts (something on it, nobody signed up): accounts are off,
	// and every caller is the legacy admin
	if _, err := st.CreateProvider("p", "openai-compatible", "http://127.0.0.1:1/v1", ""); err != nil {
		t.Fatal(err)
	}
	return build(e, &Network{PublicURLs: []string{"http://127.0.0.1:7777"}}, nil)
}

// TestRoutePermissions keeps every client route's permission in one reviewed table,
// testdata/routes.txt: a route added, removed or given another permission changes it.
// Regenerate with: go test ./internal/api -run TestRoutePermissions -update-routes
func TestRoutePermissions(t *testing.T) {
	a, _ := testAPI(t)
	seen := map[string]bool{}
	var lines []string
	for _, r := range a.routes {
		if seen[r.Pattern] {
			t.Errorf("%s registered twice", r.Pattern)
		}
		seen[r.Pattern] = true
		method, path, _ := strings.Cut(r.Pattern, " ")
		line := fmt.Sprintf("%-52s %-6s %s", path, method, r.Perm)
		if r.Perm.Audited(method) {
			line += ", audited"
		}
		lines = append(lines, line)
	}
	sort.Strings(lines)
	got := "# Every client route and what it needs (internal/auth). Generated: see routes_test.go.\n" + strings.Join(lines, "\n") + "\n"
	file := filepath.Join("testdata", "routes.txt")
	if *updateRoutes {
		if err := os.WriteFile(file, []byte(got), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	want, err := os.ReadFile(file)
	if err != nil {
		t.Fatal(err)
	}
	if string(want) != got {
		t.Errorf("routes changed: review the permissions, then rerun with -update-routes\n%s", lineDiff(string(want), got))
	}
}

func lineDiff(want, got string) string {
	in := func(s string) map[string]bool {
		m := map[string]bool{}
		for _, l := range strings.Split(s, "\n") {
			m[l] = true
		}
		return m
	}
	w, g := in(want), in(got)
	var out []string
	for l := range w {
		if !g[l] {
			out = append(out, "- "+l)
		}
	}
	for l := range g {
		if !w[l] {
			out = append(out, "+ "+l)
		}
	}
	sort.Strings(out)
	return strings.Join(out, "\n")
}

// Only these functions may register handlers on a mux directly: the route wrapper itself,
// and the routes that authenticate on their own (GitHub's browser callback by single-use
// state, machines by their token).
var directHandlers = map[string]bool{"build": true, "connectRoutes": true, "machineRoutes": true,
	"breakGlass": true} // (break-glass is served on the 0600 admin socket only, never the network)

// TestNoRouteBypassesTheCheck fails on a handler registered anywhere but through the route
// wrapper, so a new route can't skip its permission.
func TestNoRouteBypassesTheCheck(t *testing.T) {
	fset := token.NewFileSet()
	files, err := filepath.Glob("*.go")
	if err != nil {
		t.Fatal(err)
	}
	for _, name := range files {
		if strings.HasSuffix(name, "_test.go") {
			continue
		}
		f, err := parser.ParseFile(fset, name, nil, 0)
		if err != nil {
			t.Fatal(err)
		}
		for _, d := range f.Decls {
			fn, ok := d.(*ast.FuncDecl)
			if !ok || fn.Body == nil {
				continue
			}
			ast.Inspect(fn.Body, func(n ast.Node) bool {
				call, ok := n.(*ast.CallExpr)
				if !ok {
					return true
				}
				sel, ok := call.Fun.(*ast.SelectorExpr)
				if ok && (sel.Sel.Name == "Handle" || sel.Sel.Name == "HandleFunc") && !directHandlers[fn.Name.Name] {
					t.Errorf("%s: %s registers a handler directly: register it with h and a permission", fset.Position(call.Pos()), fn.Name.Name)
				}
				return true
			})
		}
	}
}

// With no accounts, every caller is the legacy admin: nothing that worked before is refused.
func TestLegacyAdminReachesEveryRoute(t *testing.T) {
	a, h := testAPI(t)
	for _, r := range a.routes {
		if d := auth.Check(auth.LegacyAdmin, r.Perm, nil, time.Now()); d != auth.Allow {
			t.Errorf("%s (%s): refused (%d)", r.Pattern, r.Perm, d)
		}
	}
	// and through the wrapper, for real
	if code, _ := do(t, h, "GET", "/api/v1/projects", "", ""); code != 200 {
		t.Fatalf("listing projects: %d", code)
	}
}

// Changes that need a maintainer or an admin are recorded with the route and its ids, never
// with what was sent; reads aren't.
func TestAuditRecordsChangesNotValues(t *testing.T) {
	a, h := testAPI(t)
	code, p := do(t, h, "POST", "/api/v1/projects", "", `{"name":"demo"}`)
	if code != 200 && code != 201 {
		t.Fatalf("project: %d %v", code, p)
	}
	id := p["id"].(string)
	if code, out := do(t, h, "PUT", "/api/v1/projects/"+id+"/secrets/API_TOKEN", "", `{"value":"hunter2-very-secret","scope":"chat"}`); code >= 300 {
		t.Fatalf("secret: %d %v", code, out)
	}
	do(t, h, "GET", "/api/v1/projects/"+id, "", "")
	l, err := a.st.Audit(store.AuditFilter{})
	if err != nil {
		t.Fatal(err)
	}
	if len(l) != 2 {
		t.Fatalf("want the project and the secret, got %+v", l)
	}
	sec := l[0]
	if sec.Action != "PUT /api/v1/projects/{id}/secrets/{name}" || sec.Target != "/api/v1/projects/"+id+"/secrets/API_TOKEN" ||
		sec.ProjectID != id || sec.ActorName != "admin" || sec.Status != 200 {
		t.Fatalf("secret entry: %+v", sec)
	}
	if strings.Contains(fmt.Sprintf("%+v", l), "hunter2") {
		t.Fatal("a secret's value reached the audit log")
	}
	if code, _ := do(t, h, "GET", "/api/v1/audit?project="+id, "", ""); code != 200 {
		t.Fatalf("reading the audit log: %d", code)
	}
}
