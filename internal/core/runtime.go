package core

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"log"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"time"

	"switchboard/internal/store"
)

// Command is something the runner should do (delivered by long-poll on ctl.sock).
type Command struct {
	Type    string  `json:"type"`               // prompt | cancel | restart | reload (new config, same session)
	Text    string  `json:"text,omitempty"`     // prompt text
	Preface string  `json:"preface,omitempty"`  // restart: handoff brief prepended to the next prompt
	MailIDs []int64 `json:"mail_ids,omitempty"` // prompt: mailbox ids to confirm in run_started
}

// threadRT is the live side of a chat: its three unix sockets and wake-up signal.
type threadRT struct {
	id        string
	mu        sync.Mutex
	ch        chan struct{} // closed and replaced on every signal (broadcast)
	control   []Command
	cancelGen int // bumped by Stop; blocking tools return when it changes
	servers   []*http.Server
	busy      bool
	lastWork  time.Time // last prompt start/finish
	lastLimit time.Time // last rate-limit notice shown
	startMu   sync.Mutex
}

func (rt *threadRT) wait() <-chan struct{} {
	rt.mu.Lock()
	defer rt.mu.Unlock()
	return rt.ch
}

func (rt *threadRT) signal() {
	rt.mu.Lock()
	close(rt.ch)
	rt.ch = make(chan struct{})
	rt.mu.Unlock()
}

func (rt *threadRT) push(c Command) {
	rt.mu.Lock()
	rt.control = append(rt.control, c)
	if c.Type == "cancel" {
		rt.cancelGen++
	}
	rt.mu.Unlock()
	rt.signal()
}

// pushOnce queues a command unless the same kind is already waiting.
func (rt *threadRT) pushOnce(c Command) {
	rt.mu.Lock()
	for _, q := range rt.control {
		if q.Type == c.Type {
			rt.mu.Unlock()
			return
		}
	}
	rt.mu.Unlock()
	rt.push(c)
}

func (rt *threadRT) popControl() (Command, bool) {
	rt.mu.Lock()
	defer rt.mu.Unlock()
	if len(rt.control) == 0 {
		return Command{}, false
	}
	c := rt.control[0]
	rt.control = rt.control[1:]
	return c, true
}

func (rt *threadRT) generation() int {
	rt.mu.Lock()
	defer rt.mu.Unlock()
	return rt.cancelGen
}

func containerName(threadID string) string { return "sb-" + threadID }

// runtime returns (creating if needed) the socket servers for a chat.
func (e *Engine) runtime(threadID string) (*threadRT, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if rt, ok := e.rts[threadID]; ok {
		return rt, nil
	}
	dir := e.sockDir(threadID)
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return nil, err
	}
	rt := &threadRT{id: threadID, ch: make(chan struct{}), lastWork: time.Now()}
	handlers := map[string]http.Handler{
		"gw.sock":     newGateway(e, threadID),
		"ctl.sock":    e.ctlHandler(rt),
		"egress.sock": newEgressProxy(e, threadID),
	}
	for name, h := range handlers {
		path := filepath.Join(dir, name)
		_ = os.Remove(path)
		ln, err := net.Listen("unix", path)
		if err != nil {
			for _, s := range rt.servers {
				s.Close()
			}
			return nil, fmt.Errorf("listen %s: %w", path, err)
		}
		_ = os.Chmod(path, 0o600)
		srv := &http.Server{Handler: h, ReadHeaderTimeout: 30 * time.Second}
		rt.servers = append(rt.servers, srv)
		go func() {
			if err := srv.Serve(ln); err != nil && !errors.Is(err, http.ErrServerClosed) {
				log.Printf("socket %s: %v", path, err)
			}
		}()
	}
	e.rts[threadID] = rt
	return rt, nil
}

func (e *Engine) liveRuntime(threadID string) *threadRT {
	e.mu.Lock()
	defer e.mu.Unlock()
	return e.rts[threadID]
}

func (e *Engine) dropRuntime(threadID string) {
	e.mu.Lock()
	rt := e.rts[threadID]
	delete(e.rts, threadID)
	e.mu.Unlock()
	if rt != nil {
		for _, s := range rt.servers {
			s.Close()
		}
		rt.signal()
	}
	_ = os.RemoveAll(e.sockDir(threadID))
}

func (e *Engine) setStatus(t *store.Thread, status string) {
	if t.Status == status {
		return
	}
	t.Status = status
	_ = e.st.SetThreadStatus(t.ID, status)
	e.Emit(t.ProjectID, t.ID, "status", map[string]string{"status": status}, false)
}

// ensureRunning makes sure the chat's container is up. Safe to call concurrently.
func (e *Engine) ensureRunning(threadID string) {
	rt, err := e.runtime(threadID)
	if err != nil {
		e.fail(threadID, err)
		return
	}
	rt.startMu.Lock()
	defer rt.startMu.Unlock()
	if state, _ := docker(context.Background(), "inspect", "--format", "{{.State.Status}}", containerName(threadID)); state == "running" {
		return
	}
	if err := e.startContainer(threadID); err != nil {
		e.fail(threadID, err)
	}
}

func (e *Engine) fail(threadID string, err error) {
	log.Printf("chat %s: %v", threadID, err)
	t, terr := e.st.Thread(threadID)
	if terr != nil {
		return
	}
	e.Emit(t.ProjectID, t.ID, "error", map[string]string{"message": err.Error()}, false)
	e.setStatus(t, "error")
}

// repoSpec is what the runner needs to prepare /work inside the container.
type repoSpec struct {
	Name     string `json:"name"`
	Base     string `json:"base,omitempty"`     // parent's branch to start from (helpers)
	Upstream bool   `json:"upstream,omitempty"` // a read-only upstream copy is mounted
}

func (e *Engine) startContainer(threadID string) error {
	ctx, cancel := context.WithTimeout(context.Background(), 30*time.Minute)
	defer cancel()
	t, err := e.st.Thread(threadID)
	if err != nil {
		return err
	}
	p, err := e.st.Project(t.ProjectID)
	if err != nil {
		return err
	}
	e.setStatus(t, "starting")
	image, err := e.EnsureProjectImage(ctx, p.ID, false)
	if err != nil {
		return err
	}
	if err := e.ensureMirrors(p); err != nil {
		return err
	}
	e.refreshUpstream(ctx, p) // new chats start from the latest upstream commits
	if t.Branch == "" {
		t.Branch = "sb/" + t.ID
		if err := e.st.SetThreadField(t.ID, "branch", t.Branch); err != nil {
			return err
		}
	}
	if err := e.ensureMemory(p.ID); err != nil {
		return err
	}
	if err := e.writeAgentConfig(p, t); err != nil {
		return err
	}
	td := e.threadDir(t.ID)
	for _, d := range []string{"work", "home"} {
		if err := os.MkdirAll(filepath.Join(td, d), 0o700); err != nil {
			return err
		}
	}
	cfg := e.cfgDir(t.ID)
	hookPath := filepath.Join(cfg, "start.sh")
	if strings.TrimSpace(p.StartHook) != "" {
		if err := os.WriteFile(hookPath, []byte("#!/usr/bin/env bash\nset -euo pipefail\n"+p.StartHook+"\n"), 0o755); err != nil {
			return err
		}
	} else {
		_ = os.Remove(hookPath)
	}
	// Start-only secrets: files on tmpfs, deleted by the runner before the agent starts.
	secDir := filepath.Join(e.cfg.RunDir, "s", t.ID)
	_ = os.RemoveAll(secDir)
	if err := os.MkdirAll(secDir, 0o700); err != nil {
		return err
	}
	secs, _ := e.st.Secrets(p.ID)
	var envLines []string
	for k, v := range p.Env {
		envLines = append(envLines, k+"="+v)
	}
	for _, s := range secs {
		switch s.Scope {
		case "chat":
			envLines = append(envLines, s.Name+"="+s.Value)
		case "start":
			if err := os.WriteFile(filepath.Join(secDir, s.Name), []byte(s.Value), 0o600); err != nil {
				return err
			}
		}
	}
	var repos []repoSpec
	base := e.parentBranch(t)
	for _, r := range ProjectRepos(p) {
		repos = append(repos, repoSpec{Name: r.Name, Base: base, Upstream: r.URL != "" && exists(e.upstreamPath(p.ID, r.Name))})
	}
	if err := os.MkdirAll(e.upstreamDir(p.ID), 0o700); err != nil {
		return err
	}
	reposJSON, _ := json.Marshal(repos)
	envLines = append(envLines, "HOME=/home/sb", "SB_THREAD="+t.ID, "SB_KIND="+t.Kind,
		"SB_BRANCH="+t.Branch, "SB_REPOS="+string(reposJSON))
	if p.Network != "none" {
		for _, k := range []string{"HTTP_PROXY", "HTTPS_PROXY", "http_proxy", "https_proxy"} {
			envLines = append(envLines, k+"=http://127.0.0.1:3128")
		}
		envLines = append(envLines, "NO_PROXY=127.0.0.1,localhost", "no_proxy=127.0.0.1,localhost")
	}
	for _, l := range envLines {
		if strings.ContainsAny(l, "\n\r") {
			return fmt.Errorf("environment values cannot contain newlines (%s)", strings.SplitN(l, "=", 2)[0])
		}
	}
	envFile := filepath.Join(e.cfg.RunDir, "s", t.ID+".env")
	if err := os.WriteFile(envFile, []byte(strings.Join(envLines, "\n")+"\n"), 0o600); err != nil {
		return err
	}
	defer os.Remove(envFile)
	if _, err := e.runtime(t.ID); err != nil {
		return err
	}
	_ = e.st.RequeueMail(t.ID) // anything handed to a previous runner was not confirmed
	name := containerName(t.ID)
	_, _ = docker(ctx, "rm", "-f", name)
	args := []string{"run", "-d", "--pull=never", "--name", name, "--init",
		"--label", "switchboard=1", "--label", "switchboard.thread=" + t.ID, "--label", "switchboard.project=" + p.ID,
		"--network", "none", "--user", fmt.Sprintf("%d:%d", e.cfg.UID, e.cfg.GID),
		"--cap-drop", "ALL", "--security-opt", "no-new-privileges",
		"--pids-limit", "2048", "--memory", "8g", "--cpus", "4",
		"--env-file", envFile,
		"-v", filepath.Join(td, "work") + ":/work",
		"-v", filepath.Join(td, "home") + ":/home/sb",
		"-v", filepath.Join(cfg, "opencode.json") + ":/home/sb/.config/opencode/opencode.json:ro",
		"-v", filepath.Join(cfg, "AGENTS.md") + ":/home/sb/.config/opencode/AGENTS.md:ro",
		"-v", cfg + ":/sb/cfg:ro",
		"-v", e.sockDir(t.ID) + ":/sb/sock",
		"-v", e.cfg.RunnerDir + ":/sb/runner:ro",
		"-v", e.memoryDir(p.ID) + ":/sb/memory:ro",
		"-v", e.reposDir(p.ID) + ":/sb/repos",
		"-v", e.upstreamDir(p.ID) + ":/sb/upstream:ro",
		"-v", secDir + ":/sb/secrets",
		"-w", "/work", image, "node", "/sb/runner/main.ts"}
	if _, err := docker(ctx, args...); err != nil {
		return err
	}
	e.Emit(p.ID, t.ID, "container", map[string]string{"state": "started", "image": image}, false)
	return nil
}

// StopContainer removes a chat's container. Workspace, home and history are kept.
func (e *Engine) StopContainer(threadID string) {
	_, _ = docker(context.Background(), "rm", "-f", containerName(threadID))
	e.dropRuntime(threadID)
	_ = e.st.RequeueMail(threadID)
	e.st.EndGrant(threadID)
	_ = os.RemoveAll(filepath.Join(e.cfg.RunDir, "s", threadID))
}

func runningContainers(ctx context.Context) (map[string]bool, error) {
	out, err := docker(ctx, "ps", "--filter", "label=switchboard=1", "--format", `{{.Label "switchboard.thread"}}`)
	if err != nil {
		return nil, err
	}
	running := map[string]bool{}
	for _, id := range strings.Fields(out) {
		running[id] = true
	}
	return running, nil
}

// Restore re-attaches sockets for containers that survived a daemon restart.
func (e *Engine) Restore() {
	e.expireOrphanedPermissions()
	running, err := runningContainers(context.Background())
	if err != nil {
		log.Printf("restore: %v", err)
		return
	}
	threads, _ := e.st.Threads("")
	for _, t := range threads {
		if running[t.ID] {
			if _, err := e.runtime(t.ID); err != nil {
				log.Printf("restore %s: %v", t.ID, err)
			}
		} else if t.Status == "running" || t.Status == "starting" || t.Status == "idle" {
			_ = e.st.RequeueMail(t.ID)
			e.setStatus(&t, "stopped")
		}
	}
}

// Reconcile runs forever: notices dead containers and stops idle ones.
func (e *Engine) Reconcile(ctx context.Context, idleStop time.Duration) {
	tick := time.NewTicker(15 * time.Second)
	defer tick.Stop()
	for {
		select {
		case <-ctx.Done():
			return
		case <-tick.C:
		}
		running, err := runningContainers(ctx)
		if err != nil {
			continue
		}
		e.mu.Lock()
		rts := make(map[string]*threadRT, len(e.rts))
		for id, rt := range e.rts {
			rts[id] = rt
		}
		e.mu.Unlock()
		for id, rt := range rts {
			e.reconcileOne(id, rt, running[id], idleStop)
		}
	}
}

func (e *Engine) reconcileOne(id string, rt *threadRT, running bool, idleStop time.Duration) {
	if !rt.startMu.TryLock() { // a start is in progress; look again next tick
		return
	}
	defer rt.startMu.Unlock()
	t, err := e.st.Thread(id)
	if err != nil {
		return
	}
	if !running {
		if t.Status == "running" || t.Status == "idle" || t.Status == "starting" {
			e.Emit(t.ProjectID, t.ID, "container", map[string]string{"state": "exited"}, false)
			e.setStatus(t, "stopped")
		}
		e.dropRuntime(id)
		_ = e.st.RequeueMail(id)
		return
	}
	rt.mu.Lock()
	idleFor, busy := time.Since(rt.lastWork), rt.busy
	rt.mu.Unlock()
	pending, _ := e.st.PendingMail(id)
	if busy || pending > 0 {
		return
	}
	if (t.Status == "done" && idleFor > 2*time.Minute) || idleFor > idleStop {
		e.StopContainer(id)
		e.Emit(t.ProjectID, t.ID, "container", map[string]string{"state": "paused", "reason": "idle"}, false)
		if t.Status != "done" {
			e.setStatus(t, "stopped")
		}
	}
}

// ---------- user-facing operations ----------

// PostUserMessage appends the user's message and wakes (or starts) the chat. grant is the
// permission the message itself gives (e.g. "push it and open a PR").
func (e *Engine) PostUserMessage(threadID, text string, grant store.Grant) error {
	t, err := e.st.Thread(threadID)
	if err != nil {
		return err
	}
	if strings.TrimSpace(text) == "" {
		return fmt.Errorf("empty message")
	}
	e.Emit(t.ProjectID, t.ID, "user_message", map[string]any{"text": text, "grant": grant}, false)
	if err := e.st.PutMail(&store.Mail{ThreadID: t.ID, FromThread: "user", Kind: "user", Body: text, Grant: grant}); err != nil {
		return err
	}
	if t.Status == "stopped" || t.Status == "done" || t.Status == "error" {
		e.setStatus(t, "idle")
	}
	_ = e.SetArchived(t.ID, false)
	e.wake(t.ID)
	return nil
}

// wake signals a live runtime and starts the container if needed.
func (e *Engine) wake(threadID string) {
	if rt := e.liveRuntime(threadID); rt != nil {
		rt.signal()
	}
	go e.ensureRunning(threadID)
}

// Stop interrupts a chat (and optionally all its descendants) and drops queued mail.
func (e *Engine) Stop(threadID string, tree bool) error {
	t, err := e.st.Thread(threadID)
	if err != nil {
		return err
	}
	_ = e.st.DropMail(t.ID)
	e.st.EndGrant(t.ID)
	e.denyPermissions(t.ID)
	if rt := e.liveRuntime(t.ID); rt != nil {
		rt.push(Command{Type: "cancel"})
	}
	e.setStatus(t, "stopped")
	if tree {
		kids, _ := e.st.Children(t.ID)
		for _, k := range kids {
			_ = e.Stop(k.ID, true)
		}
	}
	return nil
}

// SetModel switches a chat to another model. The workspace stays; the agent session
// restarts with a handoff brief made from the recent transcript.
func (e *Engine) SetModel(threadID, modelID string) error {
	t, err := e.st.Thread(threadID)
	if err != nil {
		return err
	}
	if _, err := e.st.Model(modelID); err != nil {
		return fmt.Errorf("unknown model %q", modelID)
	}
	if t.ModelID == modelID {
		return nil
	}
	old := t.ModelID
	if err := e.st.SetThreadField(t.ID, "model_id", modelID); err != nil {
		return err
	}
	_ = e.st.SetThreadField(t.ID, "session_id", "")
	brief := e.handoffBrief(t.ID)
	e.Emit(t.ProjectID, t.ID, "handoff", map[string]string{"from": old, "to": modelID}, false)
	if rt := e.liveRuntime(t.ID); rt != nil {
		t.ModelID = modelID
		p, err := e.st.Project(t.ProjectID)
		if err != nil {
			return err
		}
		if err := e.writeAgentConfig(p, t); err != nil {
			return err
		}
		rt.push(Command{Type: "restart", Preface: brief})
	} else if brief != "" {
		_ = e.st.PutMail(&store.Mail{ThreadID: t.ID, FromThread: "system", Kind: "system", Body: brief})
	}
	return nil
}

func (e *Engine) handoffBrief(threadID string) string {
	evs, err := e.st.RecentEvents(threadID, []string{"user_message", "assistant_text", "agent_message"}, 16)
	if err != nil || len(evs) == 0 {
		return ""
	}
	var lines []string
	for _, ev := range evs {
		var p map[string]string
		_ = json.Unmarshal(ev.Payload, &p)
		switch ev.Type {
		case "user_message":
			lines = append(lines, "USER: "+p["text"])
		case "assistant_text":
			lines = append(lines, "ASSISTANT: "+p["text"])
		case "agent_message":
			lines = append(lines, "AGENT "+p["from"]+": "+p["text"])
		}
	}
	b := strings.Join(lines, "\n\n")
	if len(b) > 16000 {
		b = b[len(b)-16000:]
	}
	return "[Switchboard handoff] This chat was moved to you from another model. Your files and branch are unchanged. Recent conversation:\n\n" + b + "\n\n[End of handoff. Continue from here.]"
}

// ReloadAgents rewrites the agent config of every running chat that matches and has its
// agent restart on it, keeping the conversation (after the current turn, if one runs).
// Settings that live in the config, like a model's context size or the project's
// permission mode, take effect this way without waiting for a new container.
func (e *Engine) ReloadAgents(match func(*store.Thread) bool) {
	e.mu.Lock()
	ids := make([]string, 0, len(e.rts))
	for id := range e.rts {
		ids = append(ids, id)
	}
	e.mu.Unlock()
	for _, id := range ids {
		t, err := e.st.Thread(id)
		if err != nil || !match(t) {
			continue
		}
		p, err := e.st.Project(t.ProjectID)
		if err != nil {
			continue
		}
		if err := e.writeAgentConfig(p, t); err != nil {
			log.Printf("reload %s: %v", id, err)
			continue
		}
		if rt := e.liveRuntime(id); rt != nil {
			rt.pushOnce(Command{Type: "reload"})
		}
	}
}
