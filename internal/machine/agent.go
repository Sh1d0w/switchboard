// Package machine is the agent that makes a computer one of a Switchboard control plane's
// machines: it runs the chats the control plane places on it, in Docker, exactly as the
// control plane runs its own. It dials the control plane (HTTPS over the tailnet, with its
// machine token), long-polls for commands, and serves each chat's three sockets: the model
// and control APIs are forwarded to the control plane (which keeps the keys, the chat logic
// and the repositories), and the egress proxy runs here with the policy it was sent.
package machine

import (
	"bytes"
	"context"
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"net/http/httputil"
	"net/url"
	"os"
	"path/filepath"
	"runtime"
	"slices"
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

	id        string // this machine's id, from hello
	client    *http.Client
	images    *core.ImageBuilder
	runnerDir string
	identity  string // the machine-id file all chat containers here share
	uid, gid  int

	mu       sync.Mutex
	chats    map[string]*chat
	cpTips   sync.Map // project/repo -> the control plane's branch tips at the last sync
	pushed   sync.Map // thread/repo -> the branch tip last sent to the control plane
	projLock sync.Map // project -> *sync.Mutex (syncs)
}

type chat struct {
	spec    core.ChatSpec
	mu      sync.Mutex
	policy  core.NetPolicy
	servers []*http.Server
}

var errOutdated = errors.New("outdated")

// Run connects and serves until ctx ends, reconnecting as needed.
func (a *Agent) Run(ctx context.Context) error {
	a.Server = strings.TrimRight(a.Server, "/")
	if a.Server == "" || !strings.HasPrefix(a.Token, "sbm_") {
		return fmt.Errorf("set SB_SERVER and SB_TOKEN (a machine token from Settings > Machines)")
	}
	a.client = &http.Client{Transport: &http.Transport{Proxy: nil, ResponseHeaderTimeout: 0, IdleConnTimeout: 90 * time.Second}}
	a.chats = map[string]*chat{}
	a.uid, a.gid = os.Getuid(), os.Getgid()
	for _, d := range []string{a.DataDir, a.RunDir} {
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
	for ctx.Err() == nil {
		err := a.session(ctx)
		if errors.Is(err, errOutdated) {
			return a.update(ctx)
		}
		if err != nil && ctx.Err() == nil {
			log.Printf("control plane: %v (reconnecting)", err)
			select {
			case <-ctx.Done():
			case <-time.After(5 * time.Second):
			}
		}
	}
	return nil
}

// session says hello, re-attaches the chats still running here, and serves commands.
func (a *Agent) session(ctx context.Context) error {
	running, err := core.RunningChats(ctx, a.hostLabel())
	if err != nil {
		return fmt.Errorf("docker: %v", err)
	}
	host, _ := os.Hostname()
	info := store.MachineInfo{Hostname: host, OS: runtime.GOOS, Arch: runtime.GOARCH, CPUs: runtime.NumCPU(), MemoryMB: memoryMB(), Version: core.Version}
	var hello struct {
		MachineID string `json:"machine_id"`
		Name      string `json:"name"`
	}
	status, body, err := a.post(ctx, "/machine/v1/hello", map[string]any{"info": info, "running": keys(running)}, &hello)
	if status == http.StatusConflict {
		log.Printf("control plane: %s", strings.TrimSpace(string(body)))
		return errOutdated
	}
	if err != nil {
		return err
	}
	first := a.id == ""
	a.id = hello.MachineID
	if first {
		log.Printf("connected to %s as %q (%s)", a.Server, hello.Name, a.id)
		if running, err = core.RunningChats(ctx, a.hostLabel()); err != nil {
			return err
		}
	}
	a.reattach(running)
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

func (a *Agent) hostLabel() string {
	if a.id == "" {
		return "machine:unknown"
	}
	return "machine:" + a.id
}

// handle runs one command and reports its result.
func (a *Agent) handle(ctx context.Context, c core.MachineCommand) {
	var res any
	var err error
	switch c.Type {
	case "start":
		var spec core.ChatSpec
		if err = json.Unmarshal(c.Payload, &spec); err == nil {
			err = a.start(ctx, &spec)
		}
	case "stop":
		var p struct {
			ThreadID string `json:"thread_id"`
		}
		if err = json.Unmarshal(c.Payload, &p); err == nil {
			a.stop(p.ThreadID)
		}
	case "config":
		var p struct {
			ThreadID string            `json:"thread_id"`
			Files    map[string]string `json:"files"`
		}
		if err = json.Unmarshal(c.Payload, &p); err == nil {
			err = core.WriteConfigFiles(a.paths(p.ThreadID, "").Cfg, p.Files)
		}
	case "memory":
		var p struct {
			ProjectID string `json:"project_id"`
		}
		if err = json.Unmarshal(c.Payload, &p); err == nil {
			err = a.syncMemory(ctx, p.ProjectID)
		}
	case "policy":
		var p struct {
			ProjectID string         `json:"project_id"`
			Policy    core.NetPolicy `json:"policy"`
		}
		if err = json.Unmarshal(c.Payload, &p); err == nil {
			a.mu.Lock()
			for _, ch := range a.chats {
				if ch.spec.ProjectID == p.ProjectID {
					ch.mu.Lock()
					ch.policy = p.Policy
					ch.mu.Unlock()
				}
			}
			a.mu.Unlock()
		}
	default:
		err = fmt.Errorf("unknown command %q", c.Type)
	}
	out := map[string]any{"ok": err == nil}
	if err != nil {
		out["error"] = err.Error()
		log.Printf("%s: %v", c.Type, err)
	}
	if res != nil {
		out["result"] = res
	}
	rctx, cancel := context.WithTimeout(ctx, 30*time.Second)
	defer cancel()
	_, _, _ = a.post(rctx, "/machine/v1/results/"+c.ID, out, nil)
}

// ---------- chats ----------

func (a *Agent) paths(threadID, projectID string) core.ChatPaths {
	td := filepath.Join(a.DataDir, "threads", threadID)
	pd := filepath.Join(a.DataDir, "projects", projectID)
	return core.ChatPaths{Work: filepath.Join(td, "work"), Home: filepath.Join(td, "home"), Cfg: filepath.Join(td, "cfg"),
		Sock: filepath.Join(a.RunDir, "t", threadID), Runner: a.runnerDir, Memory: filepath.Join(pd, "memory"),
		Repos: filepath.Join(pd, "repos"), Upstream: filepath.Join(pd, "upstream"),
		Secrets: filepath.Join(a.RunDir, "s", threadID), EnvFile: filepath.Join(a.RunDir, "s", threadID+".env"),
		Identity: a.identity}
}

func (a *Agent) start(ctx context.Context, spec *core.ChatSpec) error {
	if !validID(spec.ThreadID) || !validID(spec.ProjectID) {
		return fmt.Errorf("bad chat")
	}
	ctx, cancel := context.WithTimeout(ctx, 30*time.Minute)
	defer cancel()
	logs := a.buildLog(spec.ProjectID)
	img, err := a.images.Project(ctx, spec.Image, logs.add)
	logs.flush()
	if err != nil {
		return err
	}
	if err := a.syncProject(ctx, spec.ProjectID, spec.Repos, nil); err != nil {
		return err
	}
	if err := a.syncMemory(ctx, spec.ProjectID); err != nil {
		return err
	}
	paths := a.paths(spec.ThreadID, spec.ProjectID)
	if err := core.WriteChatFiles(spec, paths); err != nil {
		return err
	}
	defer os.Remove(paths.EnvFile)
	a.stop(spec.ThreadID)
	if err := a.serve(spec); err != nil {
		return err
	}
	if _, err := core.Docker(ctx, core.ContainerArgs(spec, paths, a.hostLabel(), img.Tag, a.uid, a.gid)...); err != nil {
		a.stop(spec.ThreadID)
		return err
	}
	return a.saveSpec(spec)
}

// stop removes a chat's container and sockets (its workspace stays).
func (a *Agent) stop(threadID string) {
	if !validID(threadID) {
		return
	}
	_, _ = core.Docker(context.Background(), "rm", "-f", core.ContainerName(threadID))
	a.mu.Lock()
	ch := a.chats[threadID]
	delete(a.chats, threadID)
	a.mu.Unlock()
	if ch != nil {
		for _, s := range ch.servers {
			s.Close()
		}
	}
	p := a.paths(threadID, "")
	_ = os.RemoveAll(p.Sock)
	_ = os.RemoveAll(p.Secrets)
	_ = os.Remove(filepath.Join(a.RunDir, "specs", threadID+".json"))
}

// The spec of each running chat is kept (on the tmpfs run dir) so its sockets come back
// when the agent restarts while the container keeps running.
func (a *Agent) saveSpec(spec *core.ChatSpec) error {
	dir := filepath.Join(a.RunDir, "specs")
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return err
	}
	b, _ := json.Marshal(spec)
	return os.WriteFile(filepath.Join(dir, spec.ThreadID+".json"), b, 0o600)
}

func (a *Agent) reattach(running map[string]bool) {
	for id := range running {
		a.mu.Lock()
		_, live := a.chats[id]
		a.mu.Unlock()
		if live {
			continue
		}
		b, err := os.ReadFile(filepath.Join(a.RunDir, "specs", id+".json"))
		var spec core.ChatSpec
		if err != nil || json.Unmarshal(b, &spec) != nil {
			a.stop(id) // nothing to serve it with
			continue
		}
		if err := a.serve(&spec); err != nil {
			log.Printf("reattach %s: %v", id, err)
		}
	}
}

// serve opens a chat's three sockets.
func (a *Agent) serve(spec *core.ChatSpec) error {
	ch := &chat{spec: *spec, policy: spec.Policy}
	dir := a.paths(spec.ThreadID, spec.ProjectID).Sock
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return err
	}
	base := a.Server + "/machine/v1/t/" + spec.ThreadID
	target, _ := url.Parse(base + "/gw")
	gw := &httputil.ReverseProxy{
		Rewrite: func(pr *httputil.ProxyRequest) {
			pr.Out.URL.Scheme, pr.Out.URL.Host = target.Scheme, target.Host
			pr.Out.URL.Path = target.Path + pr.In.URL.Path
			pr.Out.URL.RawPath = ""
			pr.Out.Host = target.Host
			pr.Out.Header.Set("Authorization", "Bearer "+a.Token)
		},
		Transport:     a.client.Transport,
		FlushInterval: -1,
	}
	egress := core.NewEgressProxy(func() (core.NetPolicy, error) {
		ch.mu.Lock()
		defer ch.mu.Unlock()
		return ch.policy, nil
	}, func(host, reason string) {
		ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
		defer cancel()
		_, _, _ = a.post(ctx, "/machine/v1/t/"+spec.ThreadID+"/egress", map[string]string{"host": host, "reason": reason}, nil)
	})
	for name, h := range map[string]http.Handler{"gw.sock": gw, "ctl.sock": a.ctl(spec), "egress.sock": egress} {
		path := filepath.Join(dir, name)
		_ = os.Remove(path)
		ln, err := net.Listen("unix", path)
		if err != nil {
			for _, s := range ch.servers {
				s.Close()
			}
			return err
		}
		_ = os.Chmod(path, 0o600)
		srv := &http.Server{Handler: h, ReadHeaderTimeout: 30 * time.Second}
		ch.servers = append(ch.servers, srv)
		go func() { _ = srv.Serve(ln) }()
	}
	a.mu.Lock()
	a.chats[spec.ThreadID] = ch
	a.mu.Unlock()
	return nil
}

// ctl forwards the runner's control API as resumable calls. Before a turn starts the
// project's branches are synced from the control plane; when a turn ends, the chat's branch
// goes back to it before the control plane hears that the turn finished.
func (a *Agent) ctl(spec *core.ChatSpec) http.Handler {
	own := "refs/heads/" + spec.Branch
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		body, err := io.ReadAll(http.MaxBytesReader(w, r.Body, 100<<20))
		if err != nil {
			http.Error(w, "too large", http.StatusRequestEntityTooLarge)
			return
		}
		// The control plane reads the chat's branch for its tools (push_branch, report) and
		// once the turn ends (changes, merges by the orchestrator): send it first.
		isTool := r.URL.Path == "/tool"
		if isTool || (r.URL.Path == "/events" && bytes.Contains(body, []byte(`"run_finished"`))) {
			if err := a.pushBranch(r.Context(), spec); err != nil {
				log.Printf("chat %s: sending its branch: %v", spec.ThreadID, err)
			}
		}
		id := make([]byte, 12)
		_, _ = rand.Read(id)
		call := map[string]any{"id": hex.EncodeToString(id), "method": r.Method, "path": r.URL.RequestURI(),
			"content_type": r.Header.Get("Content-Type"), "body": body}
		var res struct {
			Status      int    `json:"status"`
			ContentType string `json:"content_type"`
			Body        []byte `json:"body"`
		}
		for tries := 0; ; tries++ {
			ctx, cancel := context.WithTimeout(r.Context(), 40*time.Second)
			status, _, err := a.post(ctx, "/machine/v1/t/"+spec.ThreadID+"/call", call, &res)
			cancel()
			if r.Context().Err() != nil {
				return
			}
			if err == nil && status == http.StatusOK {
				break
			}
			if err == nil && status == http.StatusAccepted {
				continue // still running there: ask again
			}
			if tries > 20 {
				http.Error(w, "control plane unreachable", http.StatusBadGateway)
				return
			}
			time.Sleep(3 * time.Second)
		}
		// Other chats' work (a helper's branch to merge) arrives with prompts and messages.
		if (r.URL.Path == "/next" && bytes.Contains(res.Body, []byte(`"type":"prompt"`))) ||
			(isTool && bytes.Contains(body, []byte(`"wait_for_messages"`))) {
			if err := a.syncProject(r.Context(), spec.ProjectID, spec.Repos, []string{own}); err != nil {
				log.Printf("chat %s: syncing before the turn: %v", spec.ThreadID, err)
			}
		}
		if res.ContentType != "" {
			w.Header().Set("Content-Type", res.ContentType)
		}
		w.WriteHeader(res.Status)
		_, _ = w.Write(res.Body)
	})
}

// ---------- repositories and memory ----------

func (a *Agent) projectLock(pid string) *sync.Mutex {
	v, _ := a.projLock.LoadOrStore(pid, &sync.Mutex{})
	return v.(*sync.Mutex)
}

func (a *Agent) baseImage(ctx context.Context) (string, error) {
	tag, _, err := a.images.Base(ctx, func(string) {})
	return tag, err
}

// syncProject brings this machine's copies of a project's repositories (and the read-only
// upstream copies) up to the control plane's, except the branches in skip.
func (a *Agent) syncProject(ctx context.Context, pid string, repos, skip []string) error {
	l := a.projectLock(pid)
	l.Lock()
	defer l.Unlock()
	image, err := a.baseImage(ctx)
	if err != nil {
		return err
	}
	pd := filepath.Join(a.DataDir, "projects", pid)
	for _, repo := range repos {
		if !validName(repo) {
			return fmt.Errorf("bad repository name %q", repo)
		}
		mirror := filepath.Join(pd, "repos")
		if err := os.MkdirAll(mirror, 0o700); err != nil {
			return err
		}
		in, err := os.MkdirTemp(a.RunDir, "sync-")
		if err != nil {
			return err
		}
		local := readRefs(filepath.Join(mirror, repo+".git"))
		refs, err := a.fetchBundle(ctx, "/machine/v1/p/"+pid+"/repos/"+repo+"/bundle", tipsOf(local), filepath.Join(in, "x.bundle"))
		if err == nil && !changed(refs, local, skip) {
			var tips []string
			for _, sha := range refs {
				tips = append(tips, sha)
			}
			a.cpTips.Store(pid+"/"+repo, tips)
		} else if err == nil {
			var lines []string
			for ref, sha := range refs {
				lines = append(lines, sha+" "+ref)
			}
			_ = os.WriteFile(filepath.Join(in, "refs"), []byte(strings.Join(lines, "\n")+"\n"), 0o600)
			_ = os.WriteFile(filepath.Join(in, "skip"), []byte(strings.Join(skip, "\n")+"\n"), 0o600)
			_, err = core.GitContainer(ctx, image, a.uid, a.gid, mirror, true, in, "/in:ro", core.MachineImportScript(), repo)
			var tips []string
			for _, sha := range refs {
				tips = append(tips, sha)
			}
			a.cpTips.Store(pid+"/"+repo, tips)
		}
		os.RemoveAll(in)
		if err != nil {
			return fmt.Errorf("%s: %v", repo, err)
		}
		if err := a.syncUpstream(ctx, pid, repo); err != nil {
			return fmt.Errorf("%s upstream: %v", repo, err)
		}
	}
	return nil
}

// syncUpstream refreshes the host-only upstream copy (never written by agents, so plain git
// on the host is fine here).
func (a *Agent) syncUpstream(ctx context.Context, pid, repo string) error {
	dir := filepath.Join(a.DataDir, "projects", pid, "upstream", repo+".git")
	tmp, err := os.MkdirTemp(a.RunDir, "up-")
	if err != nil {
		return err
	}
	defer os.RemoveAll(tmp)
	file := filepath.Join(tmp, "x.bundle")
	resp, refs, def, err := a.fetchBundleDefault(ctx, "/machine/v1/p/"+pid+"/repos/"+repo+"/upstream", tipsOf(readRefs(dir)), file)
	if err != nil {
		return err
	}
	_ = resp
	if len(refs) == 0 {
		return nil // no upstream (a local-only repository)
	}
	if _, err := os.Stat(dir); err != nil {
		if out, err := core.Git(ctx, "", "init", "-q", "--bare", dir); err != nil {
			return fmt.Errorf("%v: %s", err, out)
		}
	}
	if fi, err := os.Stat(file); err == nil && fi.Size() > 0 {
		if out, err := core.Git(ctx, dir, "-c", "transfer.fsckObjects=true", "fetch", "-q", "--no-write-fetch-head", file, "+refs/heads/*:refs/heads/*"); err != nil {
			return fmt.Errorf("%v: %s", err, out)
		}
	}
	for ref, sha := range refs {
		_, _ = core.Git(ctx, dir, "update-ref", ref, sha)
	}
	if def != "" {
		_, _ = core.Git(ctx, dir, "symbolic-ref", "HEAD", "refs/heads/"+def)
	}
	return nil
}

func (a *Agent) fetchBundle(ctx context.Context, path string, haves []string, file string) (map[string]string, error) {
	_, refs, _, err := a.fetchBundleDefault(ctx, path, haves, file)
	return refs, err
}

func (a *Agent) fetchBundleDefault(ctx context.Context, path string, haves []string, file string) (*http.Response, map[string]string, string, error) {
	q := url.Values{}
	for _, h := range haves {
		q.Add("have", h)
	}
	req, err := http.NewRequestWithContext(ctx, "GET", a.Server+path+"?"+q.Encode(), nil)
	if err != nil {
		return nil, nil, "", err
	}
	req.Header.Set("Authorization", "Bearer "+a.Token)
	resp, err := a.client.Do(req)
	if err != nil {
		return nil, nil, "", err
	}
	defer resp.Body.Close()
	if resp.StatusCode != 200 {
		b, _ := io.ReadAll(io.LimitReader(resp.Body, 4096))
		return nil, nil, "", fmt.Errorf("HTTP %d: %s", resp.StatusCode, strings.TrimSpace(string(b)))
	}
	refs := map[string]string{}
	if err := json.Unmarshal([]byte(resp.Header.Get("X-Sb-Refs")), &refs); err != nil {
		return nil, nil, "", fmt.Errorf("bad branch list")
	}
	f, err := os.OpenFile(file, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
	if err != nil {
		return nil, nil, "", err
	}
	_, err = io.Copy(f, resp.Body)
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	return resp, refs, resp.Header.Get("X-Sb-Default"), err
}

// pushBranch sends a chat's branch to the control plane after its turn.
func (a *Agent) pushBranch(ctx context.Context, spec *core.ChatSpec) error {
	l := a.projectLock(spec.ProjectID)
	l.Lock()
	defer l.Unlock()
	image, err := a.baseImage(ctx)
	if err != nil {
		return err
	}
	mirror := filepath.Join(a.DataDir, "projects", spec.ProjectID, "repos")
	ref := "refs/heads/" + spec.Branch
	for _, repo := range spec.Repos {
		key := spec.ThreadID + "/" + repo
		tip := readRefs(filepath.Join(mirror, repo+".git"))[ref]
		if last, ok := a.pushed.Load(key); tip == "" || (ok && last == tip) {
			continue // nothing (new) committed
		}
		out, err := os.MkdirTemp(a.RunDir, "push-")
		if err != nil {
			return err
		}
		var known []string
		if v, ok := a.cpTips.Load(spec.ProjectID + "/" + repo); ok {
			known = v.([]string)
		}
		res, err := core.GitContainer(ctx, image, a.uid, a.gid, mirror, false, out, "/out", core.MachineExportScript(), append([]string{repo, ref}, known...)...)
		if err != nil {
			os.RemoveAll(out)
			if strings.Contains(err.Error(), "NO_BRANCH") {
				continue // nothing committed in this repository yet
			}
			return err
		}
		tip = strings.TrimSpace(res)
		err = a.upload(ctx, "/machine/v1/t/"+spec.ThreadID+"/repos/"+repo+"/branch", tip, filepath.Join(out, "x.bundle"))
		os.RemoveAll(out)
		if err != nil {
			return err
		}
		a.pushed.Store(key, tip)
	}
	return nil
}

func (a *Agent) upload(ctx context.Context, path, tip, file string) error {
	var body io.Reader = http.NoBody
	if f, err := os.Open(file); err == nil {
		defer f.Close()
		body = f
	}
	req, err := http.NewRequestWithContext(ctx, "POST", a.Server+path, body)
	if err != nil {
		return err
	}
	req.Header.Set("Authorization", "Bearer "+a.Token)
	req.Header.Set("X-Sb-Tip", tip)
	resp, err := a.client.Do(req)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	if resp.StatusCode >= 300 {
		b, _ := io.ReadAll(io.LimitReader(resp.Body, 4096))
		return fmt.Errorf("HTTP %d: %s", resp.StatusCode, strings.TrimSpace(string(b)))
	}
	return nil
}

// syncMemory makes this machine's copy of a project's memory match the control plane's
// (in place: it is bind-mounted into running chats).
func (a *Agent) syncMemory(ctx context.Context, pid string) error {
	var files map[string]string
	if _, _, err := a.get(ctx, "/machine/v1/p/"+pid+"/memory", &files); err != nil {
		return err
	}
	dir := filepath.Join(a.DataDir, "projects", pid, "memory")
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return err
	}
	keep := map[string]bool{}
	for rel, content := range files {
		clean := filepath.Clean("/" + rel)[1:]
		if clean != rel || !strings.HasSuffix(rel, ".md") || strings.HasPrefix(rel, ".") {
			continue
		}
		p := filepath.Join(dir, rel)
		if err := os.MkdirAll(filepath.Dir(p), 0o700); err != nil {
			return err
		}
		if err := os.WriteFile(p, []byte(content), 0o644); err != nil {
			return err
		}
		keep[p] = true
	}
	return filepath.WalkDir(dir, func(p string, d os.DirEntry, err error) error {
		if err == nil && !d.IsDir() && !keep[p] {
			_ = os.Remove(p)
		}
		return nil
	})
}

// ---------- plumbing ----------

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
		return resp.StatusCode, b, fmt.Errorf("the control plane doesn't know this machine (removed from the pool?)")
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

// buildLog batches image build output to the control plane (the project's build log).
type buildLog struct {
	a     *Agent
	pid   string
	lines []string
	last  time.Time
}

func (a *Agent) buildLog(pid string) *buildLog { return &buildLog{a: a, pid: pid} }

func (l *buildLog) add(line string) {
	l.lines = append(l.lines, line)
	if len(l.lines) >= 50 || time.Since(l.last) > time.Second {
		l.flush()
	}
}

func (l *buildLog) flush() {
	if len(l.lines) == 0 {
		return
	}
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	_, _, _ = l.a.post(ctx, "/machine/v1/p/"+l.pid+"/log", map[string]any{"lines": l.lines}, nil)
	l.lines, l.last = nil, time.Now()
}

// readRefs lists a repository's branches by reading its ref files (no git: the repository
// may be agent-written); anything odd is skipped. Loose refs win over packed ones.
func readRefs(dir string) map[string]string {
	refs := map[string]string{}
	ok := func(s string) bool { return len(s) == 40 && isHex(s) && len(refs) < 2000 }
	if b, err := os.ReadFile(filepath.Join(dir, "packed-refs")); err == nil && len(b) < 64<<20 {
		for _, line := range strings.Split(string(b), "\n") {
			if sha, ref, found := strings.Cut(strings.TrimSpace(line), " "); found && strings.HasPrefix(ref, "refs/heads/") && ok(sha) {
				refs[ref] = sha
			}
		}
	}
	heads := filepath.Join(dir, "refs", "heads")
	_ = filepath.WalkDir(heads, func(p string, d os.DirEntry, err error) error {
		if err != nil || d.Type()&os.ModeSymlink != 0 || d.IsDir() {
			return nil
		}
		if fi, err := d.Info(); err == nil && fi.Mode().IsRegular() && fi.Size() < 200 {
			b, _ := os.ReadFile(p)
			rel, _ := filepath.Rel(heads, p)
			if sha := strings.TrimSpace(string(b)); ok(sha) {
				refs["refs/heads/"+filepath.ToSlash(rel)] = sha
			}
		}
		return nil
	})
	return refs
}

func tipsOf(refs map[string]string) []string {
	seen := map[string]bool{}
	var tips []string
	for _, sha := range refs {
		if !seen[sha] {
			seen[sha] = true
			tips = append(tips, sha)
		}
	}
	return tips
}

// changed tells whether the control plane's branches differ from this copy's (except skip).
func changed(cp, local map[string]string, skip []string) bool {
	for ref, sha := range cp {
		if local[ref] != sha && !slices.Contains(skip, ref) {
			return true
		}
	}
	return false
}

func isHex(s string) bool {
	for _, c := range s {
		if !(c >= '0' && c <= '9' || c >= 'a' && c <= 'f') {
			return false
		}
	}
	return true
}

func validID(s string) bool {
	return len(s) > 2 && len(s) < 40 && isAlnum(strings.ReplaceAll(s, "_", ""))
}

func validName(s string) bool {
	return s != "" && len(s) < 100 && s[0] != '.' && !strings.ContainsAny(s, "/\\ ") && !strings.Contains(s, "..")
}

func isAlnum(s string) bool {
	for _, c := range s {
		if !(c >= '0' && c <= '9' || c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z') {
			return false
		}
	}
	return true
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
