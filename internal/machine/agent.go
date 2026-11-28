// Package machine is the agent that makes a computer one of a Switchboard control plane's
// machines: it runs the chats the control plane places on it, in Docker, exactly as the
// control plane runs its own. It dials the control plane (HTTPS over the tailnet, with its
// machine token), long-polls for commands, and serves each chat's three sockets: the model
// and control APIs are forwarded to the control plane (which keeps the keys, the chat logic
// and the repositories), and the egress proxy runs here with the policy it was sent.
//
// Everything the control plane sends is checked before it touches the disk or Docker.
package machine

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"runtime"
	"strings"
	"sync"
	"time"

	"switchboard/internal/core"
	"switchboard/internal/store"
)

type Agent struct {
	Server  string // the control plane, e.g. https://box.tailnet.ts.net
	Token   string
	DataDir string // repositories, chat workspaces
	RunDir  string // sockets, secrets (tmpfs, short path)

	client    *http.Client
	images    *core.ImageBuilder
	runnerDir string
	identity  string // the machine-id file all chat containers here share
	uid, gid  int

	mu     sync.Mutex
	id     string           // this machine's id (persisted: it labels the containers)
	chats  map[string]*chat // running here, by thread id
	locks  sync.Map         // "chat:<id>" / "project:<id>" -> *sync.Mutex
	cpTips sync.Map         // project/repo -> the control plane's branch tips at the last sync
	pushed sync.Map         // thread/repo -> the branch tip last sent to the control plane
}

var (
	// ErrRemoved: the control plane no longer knows this machine; the service should stop.
	ErrRemoved  = errors.New("this machine was removed from the pool (its token no longer works)")
	errOutdated = errors.New("outdated")
	idRe        = regexp.MustCompile(`^[A-Za-z0-9_]{3,40}$`)
	envNameRe   = regexp.MustCompile(`^[A-Za-z_][A-Za-z0-9_]{0,127}$`)
)

func validID(s string) bool { return idRe.MatchString(s) }

func validName(s string) bool {
	return s != "" && len(s) < 100 && s[0] != '.' && !strings.ContainsAny(s, "/\\ \x00") && !strings.Contains(s, "..")
}

// Run connects and serves until ctx ends, reconnecting as needed.
func (a *Agent) Run(ctx context.Context) error {
	a.Server = strings.TrimRight(a.Server, "/")
	if a.Server == "" || !strings.HasPrefix(a.Token, "sbm_") {
		return fmt.Errorf("set SB_SERVER and SB_TOKEN (a machine token from Settings > Machines)")
	}
	a.client = &http.Client{Transport: &http.Transport{Proxy: nil, IdleConnTimeout: 90 * time.Second}}
	a.chats = map[string]*chat{}
	a.uid, a.gid = os.Getuid(), os.Getgid()
	_ = os.RemoveAll(a.spool()) // bundles left by a crash
	for _, d := range []string{a.DataDir, a.RunDir, a.spool()} {
		if err := os.MkdirAll(d, 0o700); err != nil {
			return err
		}
	}
	runnerDir, imagesDir, err := core.WriteAssets(filepath.Join(a.DataDir, "assets"))
	if err != nil {
		return err
	}
	a.runnerDir = runnerDir
	if a.identity, err = core.HostIdentity(a.DataDir); err != nil {
		return err
	}
	a.images = &core.ImageBuilder{ImagesDir: imagesDir, WorkDir: filepath.Join(a.DataDir, "build"), SecretDir: filepath.Join(a.RunDir, "b")}
	if b, err := os.ReadFile(filepath.Join(a.DataDir, "id")); err == nil && validID(strings.TrimSpace(string(b))) {
		a.id = strings.TrimSpace(string(b))
	}
	for ctx.Err() == nil {
		err := a.session(ctx)
		switch {
		case errors.Is(err, errOutdated):
			if err := a.update(ctx); err != nil {
				log.Printf("update: %v", err)
				sleep(ctx, 5*time.Minute)
			}
			continue
		case errors.Is(err, ErrRemoved):
			return err
		case err != nil && ctx.Err() == nil:
			log.Printf("control plane: %v (reconnecting)", err)
			sleep(ctx, 5*time.Second)
		}
	}
	return nil
}

// session says hello, re-attaches the chats still running here, and serves commands. What
// runs here is reported with every poll, which is where the control plane reconciles.
func (a *Agent) session(ctx context.Context) error {
	host, _ := os.Hostname()
	info := store.MachineInfo{Hostname: host, OS: runtime.GOOS, Arch: runtime.GOARCH, CPUs: runtime.NumCPU(), MemoryMB: memoryMB(), Version: core.Version}
	var hello struct {
		MachineID string `json:"machine_id"`
		Name      string `json:"name"`
	}
	status, body, err := a.post(ctx, "/machine/v1/hello", map[string]any{"info": info}, &hello)
	if status == http.StatusConflict {
		log.Printf("control plane: %s", strings.TrimSpace(string(body)))
		return errOutdated
	}
	if err != nil {
		return err
	}
	if !validID(hello.MachineID) {
		return fmt.Errorf("bad hello")
	}
	if a.machineID() != hello.MachineID {
		a.mu.Lock()
		a.id = hello.MachineID
		a.mu.Unlock()
		if err := os.WriteFile(filepath.Join(a.DataDir, "id"), []byte(hello.MachineID+"\n"), 0o600); err != nil {
			return err
		}
	}
	log.Printf("connected to %s as %q (%s)", a.Server, hello.Name, hello.MachineID)
	running, err := core.RunningChats(ctx, a.hostLabel())
	if err != nil {
		return fmt.Errorf("docker: %v", err)
	}
	a.reattach(ctx, running)
	for ctx.Err() == nil {
		running, err := core.RunningChats(ctx, a.hostLabel())
		if err != nil {
			return fmt.Errorf("docker: %v", err)
		}
		var cmds []core.MachineCommand
		pctx, cancel := context.WithTimeout(ctx, 40*time.Second)
		_, _, err = a.post(pctx, "/machine/v1/poll", map[string]any{"running": keys(running)}, &cmds)
		cancel()
		if err != nil {
			return err
		}
		for _, c := range cmds {
			go a.handle(ctx, c)
		}
	}
	return nil
}

func (a *Agent) machineID() string {
	a.mu.Lock()
	defer a.mu.Unlock()
	return a.id
}

// hostLabel marks this machine's containers (a control plane may share the Docker).
func (a *Agent) hostLabel() string { return "machine:" + a.machineID() }

func (a *Agent) lock(key string) *sync.Mutex {
	v, _ := a.locks.LoadOrStore(key, &sync.Mutex{})
	return v.(*sync.Mutex)
}

// handle runs one command and reports its result. Commands for one chat run one at a time.
func (a *Agent) handle(ctx context.Context, c core.MachineCommand) {
	var p struct {
		ThreadID  string            `json:"thread_id"`
		ProjectID string            `json:"project_id"`
		Files     map[string]string `json:"files"`
		Policy    core.NetPolicy    `json:"policy"`
	}
	err := json.Unmarshal(c.Payload, &p)
	if err == nil && c.Type != "start" {
		switch {
		case (c.Type == "stop" || c.Type == "forget" || c.Type == "config") && !validID(p.ThreadID):
			err = fmt.Errorf("bad chat id")
		case (c.Type == "memory" || c.Type == "policy") && !validID(p.ProjectID):
			err = fmt.Errorf("bad project id")
		}
	}
	if err == nil {
		switch c.Type {
		case "start":
			var spec core.ChatSpec
			if err = json.Unmarshal(c.Payload, &spec); err == nil {
				l := a.lock("chat:" + spec.ThreadID)
				l.Lock()
				err = a.start(ctx, &spec)
				l.Unlock()
			}
		case "stop", "forget":
			l := a.lock("chat:" + p.ThreadID)
			l.Lock()
			a.stop(p.ThreadID)
			if c.Type == "forget" { // the chat moved to another machine
				err = os.RemoveAll(filepath.Join(a.DataDir, "threads", p.ThreadID))
				a.pushed.Range(func(k, _ any) bool {
					if strings.HasPrefix(k.(string), p.ThreadID+"/") {
						a.pushed.Delete(k)
					}
					return true
				})
			}
			l.Unlock()
		case "config":
			l := a.lock("chat:" + p.ThreadID)
			l.Lock()
			err = core.WriteConfigFiles(a.paths(p.ThreadID, "").Cfg, p.Files)
			l.Unlock()
		case "memory":
			err = a.syncMemory(ctx, p.ProjectID)
		case "policy":
			a.setPolicy(p.ProjectID, p.Policy)
		default:
			err = fmt.Errorf("unknown command %q", c.Type)
		}
	}
	out := map[string]any{"ok": err == nil}
	if err != nil {
		out["error"] = err.Error()
		log.Printf("%s: %v", c.Type, err)
	}
	rctx, cancel := context.WithTimeout(ctx, 30*time.Second)
	defer cancel()
	_, _, _ = a.post(rctx, "/machine/v1/results/"+c.ID, out, nil)
}

// ---------- plumbing ----------

func (a *Agent) spool() string { return filepath.Join(a.DataDir, "tmp") }

func (a *Agent) post(ctx context.Context, path string, in, out any) (int, []byte, error) {
	b, _ := json.Marshal(in)
	return a.do(ctx, "POST", path, bytes.NewReader(b), out)
}

func (a *Agent) get(ctx context.Context, path string, out any) (int, []byte, error) {
	return a.do(ctx, "GET", path, nil, out)
}

func (a *Agent) do(ctx context.Context, method, path string, body io.Reader, out any) (int, []byte, error) {
	req, err := http.NewRequestWithContext(ctx, method, a.Server+path, body)
	if err != nil {
		return 0, nil, err
	}
	req.Header.Set("Authorization", "Bearer "+a.Token)
	req.Header.Set("Content-Type", "application/json")
	resp, err := a.client.Do(req)
	if err != nil {
		return 0, nil, err
	}
	defer resp.Body.Close()
	b, err := io.ReadAll(io.LimitReader(resp.Body, 256<<20))
	if err != nil {
		return resp.StatusCode, nil, err
	}
	switch {
	case resp.StatusCode == http.StatusUnauthorized:
		return resp.StatusCode, b, ErrRemoved
	case resp.StatusCode >= 300 && resp.StatusCode != http.StatusAccepted:
		return resp.StatusCode, b, fmt.Errorf("%s %s: HTTP %d: %s", method, path, resp.StatusCode, strings.TrimSpace(string(b)))
	}
	if out != nil && resp.StatusCode == 200 && len(b) > 0 {
		if err := json.Unmarshal(b, out); err != nil {
			return resp.StatusCode, b, err
		}
	}
	return resp.StatusCode, b, nil
}

func sleep(ctx context.Context, d time.Duration) {
	select {
	case <-ctx.Done():
	case <-time.After(d):
	}
}

func keys(m map[string]bool) []string {
	out := make([]string, 0, len(m))
	for k := range m {
		out = append(out, k)
	}
	return out
}

func memoryMB() int64 {
	b, err := os.ReadFile("/proc/meminfo")
	if err != nil {
		return 0
	}
	var kb int64
	for _, line := range strings.Split(string(b), "\n") {
		if strings.HasPrefix(line, "MemTotal:") {
			fmt.Sscanf(strings.TrimSpace(strings.TrimPrefix(line, "MemTotal:")), "%d", &kb)
		}
	}
	return kb / 1024
}
