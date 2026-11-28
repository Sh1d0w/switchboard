package core

import (
	"context"
	"log"
)

// Chat containers keep running across a restart of the control plane (or a machine agent),
// an upgrade included, and are adopted when it's back. Each is labelled with the runner it
// was started with (switchboard.runner = RunnerVersion). One that runs an older runner is
// restarted, with this runner, when its chat is next given work while idle: its runner asks
// for work (ctl.go's /next) and mail waits, so the container is replaced before the mail is
// handed over. Nothing runs in it then; the agent session resumes in the new container.

func (rt *threadRT) setOldRunner(old bool) {
	rt.mu.Lock()
	rt.oldRunner = old
	if !old {
		rt.renewing = false
	}
	rt.mu.Unlock()
}

// renewDue: the container runs an older runner and its restart is under way (startChat then
// replaces it although it runs).
func (rt *threadRT) renewDue() bool {
	rt.mu.Lock()
	defer rt.mu.Unlock()
	return rt.oldRunner && rt.renewing
}

// renewRunner is asked by an idle runner's request for work: when it is an older runner and
// mail waits, the container is restarted (once at a time) and the mail is left for the new
// runner (true).
func (e *Engine) renewRunner(rt *threadRT) bool {
	rt.mu.Lock()
	old, already := rt.oldRunner, rt.renewing
	rt.mu.Unlock()
	if !old {
		return false
	}
	if n, _ := e.st.PendingMail(rt.id); n == 0 {
		return false
	}
	if !already {
		rt.mu.Lock()
		rt.renewing = true
		rt.mu.Unlock()
		log.Printf("chat %s: its container runs an older runner; restarting it for its next message", rt.id)
		e.goBG(func() {
			e.startChat(rt.id, false)
			rt.mu.Lock() // (a start under way elsewhere took it, or it failed: the next request tries again)
			rt.renewing = false
			rt.mu.Unlock()
		})
	}
	return true
}

// renewedRunner: the chat's container was just started, with this runner.
func (e *Engine) renewedRunner(threadID string) {
	if rt := e.liveRuntime(threadID); rt != nil {
		rt.setOldRunner(false)
	}
}

// localChats is this control plane's running chat containers, and which of them run an
// older runner.
func (e *Engine) localChats(ctx context.Context) (running, old map[string]bool, err error) {
	return chatsRunning(ctx, e.hostLabel(), e.cfg.DataDir)
}

// chatsRunning is host's running chat containers (runningChats), and which of them run an
// older runner than this build's.
func chatsRunning(ctx context.Context, host, dataDir string) (running, old map[string]bool, err error) {
	boxes, err := hostChats(ctx, host, dataDir, false)
	if err != nil {
		return nil, nil, err
	}
	running, old = map[string]bool{}, map[string]bool{}
	for _, b := range boxes {
		running[b.Thread] = true
		if b.Runner != RunnerVersion {
			old[b.Thread] = true
		}
	}
	return running, old, nil
}

// ChatsRunning is chatsRunning, for the machine agent (it reports the older runners).
func ChatsRunning(ctx context.Context, host, dataDir string) (running, old map[string]bool, err error) {
	return chatsRunning(ctx, host, dataDir)
}

// machineRunners takes a machine's report of which of its chats run an older runner.
func (e *Engine) machineRunners(machineID string, running, old []string) {
	isOld := map[string]bool{}
	for _, id := range old {
		isOld[id] = true
	}
	for _, id := range running {
		if rt := e.liveRuntime(id); rt != nil && rt.machine == machineID {
			rt.setOldRunner(isOld[id])
		}
	}
}
