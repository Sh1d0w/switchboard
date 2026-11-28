package core

import (
	"context"
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"log"
	"slices"
	"strings"
	"sync"
	"time"

	"switchboard/internal/store"
)

// Machines: chats run on this machine ("local") or on others in the pool. A machine runs
// `switchboardd machine`, dials this control plane over HTTPS with its token, and long-polls
// for commands (start a chat, stop it, refresh its config…). Everything a chat talks to stays
// here: its control and model APIs are forwarded by the machine, which only runs the
// container and the egress proxy (with the policy sent to it). Repositories live here too:
// a machine syncs a project's branches before each turn and sends the chat's branch back
// after it (machinesync.go).

const (
	machineOffline = 45 * time.Second // no poll for this long: offline
	pollWait       = 20 * time.Second // a held poll or call returns by then; the machine asks again
)

// MachineCommand is work for a machine.
type MachineCommand struct {
	ID      string          `json:"id"`
	Type    string          `json:"type"` // start | stop | config | memory | policy
	Payload json.RawMessage `json:"payload"`
}

type commandResult struct {
	OK     bool            `json:"ok"`
	Error  string          `json:"error,omitempty"`
	Result json.RawMessage `json:"result,omitempty"`
}

// machineConn is what the control plane knows of a connected machine.
type machineConn struct {
	mu       sync.Mutex
	queue    []MachineCommand
	notify   chan struct{}
	waiters  map[string]chan commandResult
	running  map[string]bool // chat containers it reported running
	lastPoll time.Time
}

func (e *Engine) conn(machineID string) *machineConn {
	v, _ := e.machineConns.LoadOrStore(machineID, &machineConn{notify: make(chan struct{}, 1), waiters: map[string]chan commandResult{}, running: map[string]bool{}})
	return v.(*machineConn)
}

func (c *machineConn) online() bool {
	c.mu.Lock()
	defer c.mu.Unlock()
	return time.Since(c.lastPoll) < machineOffline
}

func (c *machineConn) isRunning(threadID string) bool {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.running[threadID]
}

// command sends work to a machine and, unless ctx is nil, waits for its result.
func (e *Engine) command(ctx context.Context, machineID, typ string, payload any) (json.RawMessage, error) {
	b, err := json.Marshal(payload)
	if err != nil {
		return nil, err
	}
	id := make([]byte, 8)
	_, _ = rand.Read(id)
	cmd := MachineCommand{ID: hex.EncodeToString(id), Type: typ, Payload: b}
	c := e.conn(machineID)
	var wait chan commandResult
	c.mu.Lock()
	c.queue = append(c.queue, cmd)
	if ctx != nil {
		wait = make(chan commandResult, 1)
		c.waiters[cmd.ID] = wait
	}
	c.mu.Unlock()
	select {
	case c.notify <- struct{}{}:
	default:
	}
	if ctx == nil {
		return nil, nil
	}
	defer func() {
		c.mu.Lock()
		delete(c.waiters, cmd.ID)
		c.mu.Unlock()
	}()
	select {
	case r := <-wait:
		if !r.OK {
			return nil, errors.New(r.Error)
		}
		return r.Result, nil
	case <-ctx.Done():
		return nil, fmt.Errorf("the machine didn't answer: %w", ctx.Err())
	}
}

// ---------- the pool ----------

// MachineView is a machine as the app shows it.
type MachineView struct {
	store.Machine
	Online   bool `json:"online"`
	Running  int  `json:"running"`  // chat containers running there
	Removing bool `json:"removing"` // drained, then removed once its chats are done
}

// ensureLocalMachine makes this computer a member of the pool (New calls it), so it can be
// given a capacity and labels, or drained, like the others.
func (e *Engine) ensureLocalMachine() error {
	if _, err := e.st.Machine(store.LocalMachine); err == nil {
		return nil
	}
	return e.st.CreateLocalMachine(max(4, e.cfg.MaxActive))
}

func (e *Engine) Machines() ([]MachineView, error) {
	ms, err := e.st.Machines()
	if err != nil {
		return nil, err
	}
	out := make([]MachineView, 0, len(ms))
	for _, m := range ms {
		out = append(out, MachineView{Machine: m, Online: e.machineOnline(m.ID), Running: e.machineLoad(m.ID),
			Removing: e.st.Setting("remove_machine:"+m.ID) == "1"})
	}
	return out, nil
}

func (e *Engine) machineOnline(id string) bool {
	return id == store.LocalMachine || e.conn(id).online()
}

// machineLoad counts the chats live on a machine (running or starting).
func (e *Engine) machineLoad(id string) int {
	e.mu.Lock()
	defer e.mu.Unlock()
	n := 0
	for _, rt := range e.rts {
		if rt.machine == id {
			n++
		}
	}
	return n
}

// placeChat picks the machine a chat's container starts on: where it ran before if that
// machine can still take it, otherwise the least loaded (relative to its capacity) of the
// active, online machines that have the project's labels.
func (e *Engine) placeChat(t *store.Thread, p *store.Project) (string, error) {
	ms, err := e.st.Machines()
	if err != nil {
		return "", err
	}
	eligible := func(m store.Machine) bool {
		if m.State != "active" || !e.machineOnline(m.ID) {
			return false
		}
		for _, l := range p.MachineLabels {
			if !slices.Contains(m.Labels, l) {
				return false
			}
		}
		return true
	}
	best, bestScore := "", 0.0
	for _, m := range ms {
		if !eligible(m) {
			continue
		}
		if m.ID == t.MachineID { // stay where its home directory (agent session) is
			return m.ID, nil
		}
		score := float64(e.machineLoad(m.ID)) / float64(max(1, m.Capacity))
		if best == "" || score < bestScore || (score == bestScore && m.ID == store.LocalMachine) {
			best, bestScore = m.ID, score
		}
	}
	if best == "" {
		if len(p.MachineLabels) > 0 {
			return "", fmt.Errorf("no online machine has the labels this project needs (%v)", p.MachineLabels)
		}
		return "", fmt.Errorf("no machine is available to run this chat")
	}
	return best, nil
}

// CreateMachine adds a machine to the pool and returns the token it connects with.
func (e *Engine) CreateMachine(name string, labels []string, capacity int) (*store.Machine, string, error) {
	if capacity <= 0 {
		capacity = 4
	}
	return e.st.CreateMachine(name, CleanLabels(labels), capacity)
}

// CleanLabels normalises machine labels: lower case, trimmed, no duplicates, at most 20
// of up to 40 characters each.
func CleanLabels(labels []string) []string {
	out := []string{}
	for _, l := range labels {
		l = strings.ToLower(strings.TrimSpace(l))
		if l != "" && len(l) <= 40 && !slices.Contains(out, l) && len(out) < 20 {
			out = append(out, l)
		}
	}
	return out
}

// UpdateMachine changes a machine's name, labels, capacity or state (active | draining).
func (e *Engine) UpdateMachine(m *store.Machine) error {
	if m.State != "active" && m.State != "draining" {
		return fmt.Errorf("state is active or draining")
	}
	if m.Capacity < 1 || m.Capacity > 256 {
		return fmt.Errorf("capacity is 1 to 256 chats")
	}
	m.Labels = CleanLabels(m.Labels)
	if err := e.st.UpdateMachine(m); err != nil {
		return err
	}
	if m.State == "active" { // taking it back cancels a removal
		return e.st.SetSetting("remove_machine:"+m.ID, "")
	}
	return nil
}

// RemoveMachine drains a machine: it takes no new chats, its running turns finish, and it
// leaves the pool once nothing runs there (reapMachines). Its chats continue elsewhere
// with their next message; their work is already here.
func (e *Engine) RemoveMachine(id string) error {
	if id == store.LocalMachine {
		return fmt.Errorf("this machine can be drained but not removed")
	}
	m, err := e.st.Machine(id)
	if err != nil {
		return err
	}
	m.State = "draining"
	if err := e.st.UpdateMachine(m); err != nil {
		return err
	}
	return e.st.SetSetting("remove_machine:"+id, "1")
}

// reapMachines removes drained machines marked for removal once nothing runs on them.
func (e *Engine) reapMachines() {
	ms, err := e.st.Machines()
	if err != nil {
		return
	}
	for _, m := range ms {
		if m.State == "draining" && e.st.Setting("remove_machine:"+m.ID) == "1" && e.machineLoad(m.ID) == 0 {
			_ = e.st.DeleteMachine(m.ID)
			_ = e.st.SetSetting("remove_machine:"+m.ID, "")
			e.machineConns.Delete(m.ID)
			log.Printf("machine %s (%s) removed from the pool", m.ID, m.Name)
			e.Emit("", "", "machines", nil, true)
		}
	}
}

// ---------- chats on machines ----------

// startRemote starts a chat on another machine: it builds the image there if needed,
// syncs the repositories and memory from here, and runs the container.
func (e *Engine) startRemote(ctx context.Context, t *store.Thread, p *store.Project, spec *ChatSpec) error {
	if !e.machineOnline(t.MachineID) {
		return fmt.Errorf("its machine is offline")
	}
	if _, err := e.runtimeOn(t.ID, t.MachineID); err != nil {
		return err
	}
	if err := e.ensureMirrors(p); err != nil { // the source of truth the machine syncs from
		return err
	}
	e.refreshUpstream(ctx, p)
	if err := e.ensureMemory(p.ID); err != nil {
		return err
	}
	_ = e.st.RequeueMail(t.ID)
	if _, err := e.command(ctx, t.MachineID, "start", spec); err != nil {
		e.dropRuntime(t.ID)
		return err
	}
	c := e.conn(t.MachineID)
	c.mu.Lock()
	c.running[t.ID] = true // until its next poll says otherwise
	c.mu.Unlock()
	e.Emit(p.ID, t.ID, "container", map[string]string{"state": "started", "machine": t.MachineID}, false)
	return nil
}

// pushToMachines sends a command to every machine running a chat of the project.
func (e *Engine) pushToMachines(projectID, typ string, payload func(threadID string) any) {
	e.mu.Lock()
	var targets [][2]string
	for id, rt := range e.rts {
		if rt.machine != store.LocalMachine {
			targets = append(targets, [2]string{id, rt.machine})
		}
	}
	e.mu.Unlock()
	for _, x := range targets {
		if t, err := e.st.Thread(x[0]); err == nil && t.ProjectID == projectID {
			_, _ = e.command(nil, x[1], typ, payload(x[0]))
		}
	}
}

// memoryChanged refreshes the memory copy of machines running the project's chats.
func (e *Engine) memoryChanged(projectID string) {
	e.pushToMachines(projectID, "memory", func(string) any { return map[string]string{"project_id": projectID} })
}

// ProjectUpdated passes a project's new network policy to machines running its chats.
func (e *Engine) ProjectUpdated(p *store.Project) {
	e.pushToMachines(p.ID, "policy", func(string) any {
		return map[string]any{"project_id": p.ID, "policy": NetPolicy{Network: p.Network, Allow: p.Allow}}
	})
}
