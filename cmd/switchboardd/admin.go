package main

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"text/tabwriter"
	"time"
)

// `switchboardd admin`: account recovery from the server's shell, through the running
// server's break-glass socket (internal/api/breakglass.go).

const adminSock = "admin.sock"

// serveAdmin listens on <run>/admin.sock, which only this user can open: the socket is
// 0600 inside the runtime directory, which is 0700 (checked, so it's never briefly open).
func serveAdmin(run string, h http.Handler) (func(), error) {
	path := filepath.Join(run, adminSock)
	if err := os.MkdirAll(run, 0o700); err != nil {
		return nil, err
	}
	if fi, err := os.Stat(run); err != nil || fi.Mode().Perm()&0o077 != 0 {
		return nil, fmt.Errorf("the runtime directory %s must be this user's only (0700) for the admin socket", run)
	}
	_ = os.Remove(path)
	ln, err := net.Listen("unix", path)
	if err != nil {
		return nil, err
	}
	if err := os.Chmod(path, 0o600); err != nil {
		ln.Close()
		return nil, err
	}
	srv := &http.Server{Handler: h, ReadHeaderTimeout: 10 * time.Second}
	go func() { _ = srv.Serve(ln) }()
	return func() { srv.Close(); _ = os.Remove(path) }, nil
}

const adminUsage = `usage: switchboardd admin [-run DIR] COMMAND

Account recovery, from the server's own shell (the server must be running):

  users                 list the people who can sign in
  reset-password NAME   print a one-time code to set a new password with
                        (in the app: Sign in → Use a reset code)
  reset-totp NAME       remove NAME's second factor (they set up a new one)
  make-admin NAME       enable NAME and make them an admin
  setup-code            print a new setup code (a server nobody has claimed yet)

Every use is written to the audit log.`

func runAdmin(args []string, runDefault string) error {
	fs := flag.NewFlagSet("admin", flag.ContinueOnError)
	run := fs.String("run", runDefault, "the server's runtime directory")
	fs.Usage = func() { fmt.Fprintln(os.Stderr, adminUsage) }
	if err := fs.Parse(args); err != nil {
		return err
	}
	cmd, rest := fs.Arg(0), fs.Args()
	if len(rest) > 0 {
		rest = rest[1:]
	}
	path := filepath.Join(*run, adminSock)
	c := &http.Client{Timeout: 30 * time.Second, Transport: &http.Transport{
		DialContext: func(ctx context.Context, _, _ string) (net.Conn, error) {
			return (&net.Dialer{}).DialContext(ctx, "unix", path)
		},
	}}
	send := func(method, route string, body any) (map[string]any, error) {
		var r io.Reader
		if body != nil {
			b, _ := json.Marshal(body)
			r = bytes.NewReader(b)
		}
		req, _ := http.NewRequest(method, "http://switchboard"+route, r)
		resp, err := c.Do(req)
		if err != nil {
			return nil, fmt.Errorf("can't reach the running server at %s (is it running, as this user? pass -run if it uses another runtime directory): %w", path, err)
		}
		defer resp.Body.Close()
		var out map[string]any
		_ = json.NewDecoder(resp.Body).Decode(&out)
		if resp.StatusCode != 200 {
			msg, _ := out["error"].(string)
			return nil, errors.New(msg)
		}
		return out, nil
	}
	needName := func() (map[string]string, error) {
		if len(rest) != 1 {
			return nil, fmt.Errorf("%s needs a name: switchboardd admin %s NAME", cmd, cmd)
		}
		return map[string]string{"name": rest[0]}, nil
	}
	switch cmd {
	case "users":
		out, err := send("GET", "/users", nil)
		if err != nil {
			return err
		}
		fmt.Printf("accounts: %v\n", out["mode"])
		tw := tabwriter.NewWriter(os.Stdout, 2, 4, 2, ' ', 0)
		fmt.Fprintln(tw, "NAME\tADMIN\tSECOND FACTOR\tDISABLED")
		users, _ := out["users"].([]any)
		for _, x := range users {
			u, _ := x.(map[string]any)
			fmt.Fprintf(tw, "%v\t%v\t%v\t%v\n", u["name"], u["admin"], u["totp"], u["disabled"])
		}
		return tw.Flush()
	case "reset-password":
		body, err := needName()
		if err != nil {
			return err
		}
		out, err := send("POST", "/reset-password", body)
		if err != nil {
			return err
		}
		fmt.Printf("Reset code for %v (works once, for 24 hours):\n\n  %v\n\nIn the app: Sign in → Use a reset code.\n", out["name"], out["code"])
		return nil
	case "reset-totp", "make-admin":
		body, err := needName()
		if err != nil {
			return err
		}
		if _, err := send("POST", "/"+cmd, body); err != nil {
			return err
		}
		fmt.Println("done")
		return nil
	case "setup-code":
		out, err := send("POST", "/setup-code", nil)
		if err != nil {
			return err
		}
		fmt.Printf("Setup code (works once, for an hour): %v\n(also in %v)\n", out["code"], out["file"])
		return nil
	}
	fs.Usage()
	return errors.New("unknown command")
}
