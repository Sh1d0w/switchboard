// switchboardd is the Switchboard control plane. With --local (the only mode so far)
// it is also the machine daemon for this computer and binds to 127.0.0.1.
package main

import (
	"context"
	"crypto/rand"
	"encoding/hex"
	"errors"
	"flag"
	"log"
	"net"
	"net/http"
	"net/url"
	"os"
	"os/signal"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"

	"switchboard/internal/api"
	"switchboard/internal/core"
	"switchboard/internal/store"
)

func main() {
	home, _ := os.UserHomeDir()
	dataDefault := filepath.Join(home, ".local", "share", "switchboard")
	if x := os.Getenv("XDG_DATA_HOME"); x != "" {
		dataDefault = filepath.Join(x, "switchboard")
	}
	runDefault := filepath.Join(os.TempDir(), "switchboard-"+strconv.Itoa(os.Getuid()))
	if x := os.Getenv("XDG_RUNTIME_DIR"); x != "" {
		runDefault = filepath.Join(x, "switchboard")
	}
	exe, _ := os.Executable()
	repoDefault := guessRepoRoot(exe)

	addr := flag.String("addr", "127.0.0.1:7777", "listen address (loopback only; use tailscale serve for other devices)")
	public := flag.String("public-url", "", "the address other devices and browsers use, e.g. https://box.tailnet.ts.net (default http://<addr>)")
	data := flag.String("data", dataDefault, "data directory")
	run := flag.String("run", runDefault, "runtime directory for sockets (tmpfs, short path)")
	repo := flag.String("repo", repoDefault, "Switchboard source checkout (runner/ and images/)")
	idle := flag.Duration("idle-stop", 30*time.Minute, "stop chat containers idle this long")
	flag.Parse()

	// Local mode is the only mode so far: control plane and machine daemon in one process.
	if host, _, err := net.SplitHostPort(*addr); err != nil || !(host == "127.0.0.1" || host == "localhost" || host == "::1") {
		log.Fatal("switchboardd listens on loopback only (e.g. 127.0.0.1:7777); for other devices put tailscale serve in front")
	}
	base := "http://" + *addr
	if *public != "" {
		u, err := url.Parse(*public)
		if err != nil || (u.Scheme != "http" && u.Scheme != "https") || u.Host == "" || u.Path != "" && u.Path != "/" {
			log.Fatal("-public-url must be a base URL like https://box.tailnet.ts.net")
		}
		base = strings.TrimRight(*public, "/")
	}
	if _, err := os.Stat(filepath.Join(*repo, "runner", "main.ts")); err != nil {
		log.Fatalf("runner not found under %s (set --repo to the Switchboard checkout)", *repo)
	}
	if err := os.MkdirAll(*data, 0o700); err != nil {
		log.Fatal(err)
	}
	if len(filepath.Join(*run, "t", "t0123456789", "egress.sock")) > 100 {
		log.Fatalf("runtime dir %q is too long for unix sockets; pass a shorter --run", *run)
	}
	token, err := loadToken(filepath.Join(*data, "token"))
	if err != nil {
		log.Fatal(err)
	}
	st, err := store.Open(filepath.Join(*data, "switchboard.db"))
	if err != nil {
		log.Fatal(err)
	}
	defer st.Close()
	// Keys and secrets are encrypted with a key kept outside the database file.
	vaultKey, err := store.LoadVaultKey(filepath.Join(*data, "vault.key"))
	if err != nil {
		log.Fatal(err)
	}
	if err := st.UseVaultKey(vaultKey); err != nil {
		log.Fatal(err)
	}
	eng, err := core.New(core.Config{
		DataDir: *data, RunDir: *run,
		RunnerDir: filepath.Join(*repo, "runner"), ImagesDir: filepath.Join(*repo, "images"),
		UID: os.Getuid(), GID: os.Getgid(),
	}, st)
	if err != nil {
		log.Fatal(err)
	}
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	eng.Restore()
	go eng.Reconcile(ctx, *idle)
	go eng.RunSchedules(ctx)
	go func() { // build the base image early so the first chat starts fast
		bctx, cancel := context.WithTimeout(ctx, 30*time.Minute)
		defer cancel()
		if _, _, err := eng.EnsureBaseImage(bctx, func(s string) { log.Print(strings.TrimSpace(tailLines(s, 3))) }); err != nil {
			log.Printf("base image: %v", err)
		}
	}()

	srv := &http.Server{Addr: *addr, Handler: api.New(eng, token, base), ReadHeaderTimeout: 10 * time.Second}
	go func() {
		<-ctx.Done()
		sctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
		defer cancel()
		_ = srv.Shutdown(sctx)
	}()
	log.Printf("switchboard listening on http://%s (data %s, token in %s)", *addr, *data, filepath.Join(*data, "token"))
	if err := srv.ListenAndServe(); err != nil && !errors.Is(err, http.ErrServerClosed) {
		log.Fatal(err)
	}
	log.Print("stopped (chat containers keep running and reconnect on next start)")
}

func loadToken(path string) (string, error) {
	if b, err := os.ReadFile(path); err == nil && len(strings.TrimSpace(string(b))) >= 32 {
		return strings.TrimSpace(string(b)), nil
	}
	b := make([]byte, 32)
	if _, err := rand.Read(b); err != nil {
		return "", err
	}
	tok := hex.EncodeToString(b)
	return tok, os.WriteFile(path, []byte(tok+"\n"), 0o600)
}

// guessRepoRoot finds the checkout containing runner/main.ts near the binary or cwd.
func guessRepoRoot(exe string) string {
	cands := []string{}
	if wd, err := os.Getwd(); err == nil {
		cands = append(cands, wd)
	}
	if exe != "" {
		d := filepath.Dir(exe)
		cands = append(cands, d, filepath.Dir(d))
	}
	for _, c := range cands {
		if _, err := os.Stat(filepath.Join(c, "runner", "main.ts")); err == nil {
			return c
		}
	}
	return "."
}

func tailLines(s string, n int) string {
	lines := strings.Split(strings.TrimSpace(s), "\n")
	if len(lines) > n {
		lines = lines[len(lines)-n:]
	}
	return strings.Join(lines, "\n")
}
