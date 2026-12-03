package main

import (
	"bufio"
	"bytes"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"time"

	"golang.org/x/term"
)

// ---------- signing in ----------

// sbctl signs in like the apps: `sbctl login` asks for the name, password and second factor
// and keeps the session (a "cli" session, ended by `sbctl logout`) in a file only this user
// can read, per server. SB_TOKEN, when set, is used instead (a personal access token for a
// script or CI, made with `sbctl token create`).

func tokensFile() string {
	dir, err := os.UserConfigDir()
	if err != nil {
		dir = filepath.Join(os.Getenv("HOME"), ".config")
	}
	return filepath.Join(dir, "switchboard", "sbctl-sessions.json")
}

func savedTokens() map[string]string {
	m := map[string]string{}
	if b, err := os.ReadFile(tokensFile()); err == nil {
		_ = json.Unmarshal(b, &m)
	}
	return m
}

func saveToken(tok string) error {
	m := savedTokens()
	if tok == "" {
		delete(m, base)
	} else {
		m[base] = tok
	}
	path := tokensFile()
	if err := os.MkdirAll(filepath.Dir(path), 0o700); err != nil {
		return err
	}
	b, _ := json.MarshalIndent(m, "", "  ")
	tmp := path + ".tmp"
	if err := os.WriteFile(tmp, b, 0o600); err != nil {
		return err
	}
	return os.Rename(tmp, path)
}

// token is what requests carry: SB_TOKEN, or this server's saved session.
func token() string {
	if t := os.Getenv("SB_TOKEN"); t != "" {
		return t
	}
	return savedTokens()[base]
}

// authTransport adds the token to every request to the server.
type authTransport struct{ next http.RoundTripper }

func (t authTransport) RoundTrip(r *http.Request) (*http.Response, error) {
	if tok := token(); tok != "" && r.Header.Get("Authorization") == "" && strings.HasPrefix(r.URL.String(), base) {
		r = r.Clone(r.Context())
		r.Header.Set("Authorization", "Bearer "+tok)
	}
	return t.next.RoundTrip(r)
}

func init() { http.DefaultTransport = authTransport{http.DefaultTransport} }

var stdin = bufio.NewReader(os.Stdin)

func ask(prompt string) string {
	fmt.Fprint(os.Stderr, prompt)
	s, _ := stdin.ReadString('\n')
	return strings.TrimSpace(s)
}

func askSecret(prompt string) string {
	fmt.Fprint(os.Stderr, prompt)
	if term.IsTerminal(int(os.Stdin.Fd())) {
		b, _ := term.ReadPassword(int(os.Stdin.Fd()))
		fmt.Fprintln(os.Stderr)
		return string(b)
	}
	return ask("")
}

// post sends a request and returns the answer and status, without treating 4xx as an error.
func post(path string, body any) (int, map[string]any, error) {
	b, _ := json.Marshal(body)
	req, _ := http.NewRequest("POST", base+"/api/v1"+path, bytes.NewReader(b))
	req.Header.Set("Content-Type", "application/json")
	resp, err := (&http.Client{Timeout: time.Minute}).Do(req)
	if err != nil {
		return 0, nil, fmt.Errorf("cannot reach switchboardd at %s: %v", base, err)
	}
	defer resp.Body.Close()
	raw, _ := io.ReadAll(resp.Body)
	var out map[string]any
	_ = json.Unmarshal(raw, &out)
	return resp.StatusCode, out, nil
}

func errOf(out map[string]any, code int) error {
	if msg, _ := out["error"].(string); msg != "" {
		return errors.New(msg)
	}
	return fmt.Errorf("HTTP %d", code)
}

func hostname() string {
	h, _ := os.Hostname()
	return "sbctl on " + h
}

func loginCmd(args []string) error {
	fs := flag.NewFlagSet("login", flag.ContinueOnError)
	name := fs.String("name", "", "the name you sign in with")
	parse(fs, args)
	var health map[string]any
	if err := call("GET", "/health", nil, &health); err != nil {
		return err
	}
	switch health["auth"] {
	case "setup", "off":
		return errors.New("this server has no admin yet: claim it with `sbctl claim`")
	}
	if *name == "" {
		*name = ask("Name: ")
	}
	body := map[string]any{"name": *name, "password": askSecret("Password: "), "device": map[string]string{"name": hostname(), "kind": "cli"}}
	for {
		code, out, err := post("/auth/login", body)
		if err != nil {
			return err
		}
		if code == 401 && out["totp"] == true && body["totp"] == nil {
			body["totp"] = ask("Code from your authenticator app: ")
			continue
		}
		if code != 200 {
			return errOf(out, code)
		}
		if err := saveToken(out["token"].(string)); err != nil {
			return err
		}
		fmt.Printf("Signed in to %s as %s.\n", base, *name)
		return afterSignIn(out)
	}
}

// afterSignIn: an admin without a second factor sets one up now.
func afterSignIn(out map[string]any) error {
	u, _ := out["user"].(map[string]any)
	if u["totp_required"] != true {
		return nil
	}
	fmt.Println("Admins need a second factor. Add this to your authenticator app:")
	return totpSetup()
}

func totpSetup() error {
	var start map[string]any
	if err := call("POST", "/me/totp/start", nil, &start); err != nil {
		return err
	}
	fmt.Printf("\n  %s\n\n  (or type the key: %s)\n\n", start["uri"], start["secret"])
	for tries := 0; tries < 3; tries++ {
		code := ask("Code from the app: ")
		if err := call("POST", "/me/totp", map[string]string{"code": code}, nil); err != nil {
			fmt.Fprintln(os.Stderr, err)
			continue
		}
		fmt.Println("Second factor set up.")
		return nil
	}
	return errors.New("the second factor isn't set up: run `sbctl totp setup` to try again")
}

func claimCmd(args []string) error {
	fs := flag.NewFlagSet("claim", flag.ContinueOnError)
	name := fs.String("name", "", "the admin's sign-in name")
	codeFile := fs.String("code-file", "", "read the setup code from this file (e.g. ~/.local/share/switchboard/setup-code)")
	parse(fs, args)
	code := ""
	if *codeFile != "" {
		b, err := os.ReadFile(*codeFile)
		if err != nil {
			return err
		}
		code = strings.TrimSpace(string(b))
	} else {
		code = ask("Setup code (in the server's log, and in setup-code in its data directory): ")
	}
	if *name == "" {
		*name = ask("Admin name to sign in with: ")
	}
	pw := askSecret("Password (12 characters or more): ")
	if askSecret("Again: ") != pw {
		return errors.New("the passwords differ")
	}
	c, out, err := post("/auth/claim", map[string]any{"setup_code": code, "name": *name, "password": pw, "device": map[string]string{"name": hostname(), "kind": "cli"}})
	if err != nil {
		return err
	}
	if c != 200 {
		return errOf(out, c)
	}
	if err := saveToken(out["token"].(string)); err != nil {
		return err
	}
	fmt.Printf("Claimed %s: you're its admin, %s.\n", base, *name)
	return afterSignIn(out)
}

func logoutCmd() error {
	if token() == "" {
		fmt.Println("Not signed in.")
		return nil
	}
	if os.Getenv("SB_TOKEN") == "" {
		_, _, _ = post("/auth/logout", nil)
	}
	if err := saveToken(""); err != nil {
		return err
	}
	fmt.Println("Signed out.")
	return nil
}

func whoamiCmd() error {
	var out map[string]any
	if err := call("GET", "/whoami", nil, &out); err != nil {
		return err
	}
	u, _ := out["user"].(map[string]any)
	switch {
	case out["auth"] != "required":
		fmt.Printf("%s: accounts are %v\n", base, out["auth"])
	case u == nil:
		fmt.Printf("%s: not signed in (sbctl login)\n", base)
	default:
		role := "user"
		if u["admin"] == true {
			role = "admin"
		}
		fmt.Printf("%s: %v (%s)\n", base, u["name"], role)
	}
	return nil
}

func tokenCmd(args []string) error {
	if len(args) == 0 {
		return errors.New("usage: sbctl token create <name> --days N [--read-only] | list | rm <id>")
	}
	switch args[0] {
	case "create":
		fs := flag.NewFlagSet("token create", flag.ContinueOnError)
		days := fs.Int("days", 30, "how long it works")
		ro := fs.Bool("read-only", false, "only reads")
		pos := parse(fs, args[1:])
		if err := need(pos, 1, "token create <name> --days N [--read-only]"); err != nil {
			return err
		}
		var out map[string]any
		if err := call("POST", "/me/tokens", map[string]any{"name": pos[0], "days": *days, "read_only": *ro}, &out); err != nil {
			return err
		}
		fmt.Printf("%v\n\nShown once. Use it as SB_TOKEN; revoke it with `sbctl token rm`.\n", out["token"])
		return nil
	case "list":
		var l []map[string]any
		if err := call("GET", "/me/tokens", nil, &l); err != nil {
			return err
		}
		for _, t := range l {
			exp := time.UnixMilli(int64(t["expires"].(float64))).Format("2006-01-02")
			fmt.Printf("%v  %v  expires %s  read-only %v\n", t["id"], t["name"], exp, t["read_only"])
		}
		return nil
	case "rm":
		if err := need(args[1:], 1, "token rm <id>"); err != nil {
			return err
		}
		return call("DELETE", "/me/tokens/"+args[1], nil, nil)
	}
	return fmt.Errorf("unknown token command %q", args[0])
}
