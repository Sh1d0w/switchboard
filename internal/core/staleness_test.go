package core

import (
	"testing"
	"time"

	"switchboard/internal/store"
)

// A runtime of a chat that went terminal or archived is stopped and dropped.
func TestReconcileStalenessDropsTerminalAndArchived(t *testing.T) {
	fake := installFakeDocker(t)
	_ = fake
	e := newTestEngine(t)
	p := &store.Project{Name: "demo"}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	mk := func(status string, archived bool) *store.Thread {
		tg := &store.Thread{ProjectID: p.ID, Kind: "chat", Status: status}
		if err := e.st.CreateThread(tg); err != nil {
			t.Fatal(err)
		}
		if archived {
			if err := e.st.SetArchived(tg.ID, true); err != nil {
				t.Fatal(err)
			}
			tg.Archived = true
		}
		if status != "idle" {
			_ = e.st.SetThreadStatus(tg.ID, status)
		}
		return tg
	}
	cases := []struct {
		name     string
		status   string
		archived bool
	}{
		{"done", "done", false},
		{"error", "error", false},
		{"stopped", "stopped", false},
		{"archived idle", "idle", true},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			tg := mk(c.status, c.archived)
			rt := &threadRT{id: tg.ID, ch: make(chan struct{}), machine: store.LocalMachine, lastWork: time.Now()}
			e.mu.Lock()
			e.rts[tg.ID] = rt
			e.mu.Unlock()
			rts := map[string]*threadRT{tg.ID: rt}
			// a live container so machineLoad would count it before the sweep
			e.reconcileStaleness(rts, map[string]bool{tg.ID: true})
			if e.liveRuntime(tg.ID) != nil {
				t.Errorf("runtime survived the sweep")
			}
			if n := e.machineLoad(store.LocalMachine); n != 0 {
				t.Errorf("load %d after the sweep, want 0", n)
			}
		})
	}
}

// A runtime whose container is gone is stopped and dropped; a just-started runtime is kept.
func TestReconcileStalenessDropsGoneContainer(t *testing.T) {
	fake := installFakeDocker(t)
	_ = fake
	e := newTestEngine(t)
	p := &store.Project{Name: "demo"}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	tg := &store.Thread{ProjectID: p.ID, Kind: "chat", Status: "idle"}
	if err := e.st.CreateThread(tg); err != nil {
		t.Fatal(err)
	}
	rt := &threadRT{id: tg.ID, ch: make(chan struct{}), machine: store.LocalMachine, lastWork: time.Now()}
	e.mu.Lock()
	e.rts[tg.ID] = rt
	e.mu.Unlock()
	// container not running: dropped
	e.reconcileStaleness(map[string]*threadRT{tg.ID: rt}, map[string]bool{tg.ID: false})
	if e.liveRuntime(tg.ID) != nil {
		t.Error("runtime survived with its container gone")
	}
	// just started: kept
	tg2 := &store.Thread{ProjectID: p.ID, Kind: "chat", Status: "starting"}
	if err := e.st.CreateThread(tg2); err != nil {
		t.Fatal(err)
	}
	rt2 := &threadRT{id: tg2.ID, ch: make(chan struct{}), machine: store.LocalMachine, lastWork: time.Now(), started: time.Now()}
	e.mu.Lock()
	e.rts[tg2.ID] = rt2
	e.mu.Unlock()
	// simulate a remote machine's start that hasn't reported yet
	rt2.machine = "machine-1"
	e.reconcileStaleness(map[string]*threadRT{tg2.ID: rt2}, map[string]bool{tg2.ID: false})
	if e.liveRuntime(tg2.ID) == nil {
		t.Error("a just-started remote runtime was dropped")
	}
}

// A remote runtime missing from an online machine's report is dropped; an offline
// machine's runtime is kept.
func TestReconcileStalenessRemote(t *testing.T) {
	fake := installFakeDocker(t)
	_ = fake
	e := newTestEngine(t)
	p := &store.Project{Name: "demo"}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	machine := "machine-1"
	tg := &store.Thread{ProjectID: p.ID, Kind: "chat", Status: "idle"}
	if err := e.st.CreateThread(tg); err != nil {
		t.Fatal(err)
	}
	rt := &threadRT{id: tg.ID, ch: make(chan struct{}), machine: machine, lastWork: time.Now(), started: time.Now().Add(-time.Hour)}
	e.mu.Lock()
	e.rts[tg.ID] = rt
	e.mu.Unlock()
	// online machine that doesn't report the chat
	c := e.conn(machine)
	c.mu.Lock()
	c.lastPoll = time.Now()
	c.running = map[string]bool{}
	c.mu.Unlock()
	e.reconcileStaleness(map[string]*threadRT{tg.ID: rt}, nil)
	if e.liveRuntime(tg.ID) != nil {
		t.Error("runtime missing from an online machine's report survived")
	}
	// offline machine: kept
	tg2 := &store.Thread{ProjectID: p.ID, Kind: "chat", Status: "idle"}
	if err := e.st.CreateThread(tg2); err != nil {
		t.Fatal(err)
	}
	rt2 := &threadRT{id: tg2.ID, ch: make(chan struct{}), machine: machine, lastWork: time.Now(), started: time.Now().Add(-time.Hour)}
	e.mu.Lock()
	e.rts[tg2.ID] = rt2
	e.mu.Unlock()
	c.mu.Lock()
	c.lastPoll = time.Now().Add(-time.Hour) // offline
	c.running = map[string]bool{tg2.ID: true}
	c.mu.Unlock()
	e.reconcileStaleness(map[string]*threadRT{tg2.ID: rt2}, nil)
	if e.liveRuntime(tg2.ID) == nil {
		t.Error("runtime on an offline machine was dropped")
	}
}

// machineLoad excludes archived, done, errored and stopped chats.
func TestMachineLoadExcludesTerminalChats(t *testing.T) {
	e := newTestEngine(t)
	p := &store.Project{Name: "demo"}
	if err := e.st.CreateProject(p); err != nil {
		t.Fatal(err)
	}
	mk := func(status string, archived bool) *store.Thread {
		tg := &store.Thread{ProjectID: p.ID, Kind: "chat", Status: "idle"}
		if err := e.st.CreateThread(tg); err != nil {
			t.Fatal(err)
		}
		if archived {
			_ = e.st.SetArchived(tg.ID, true)
			tg.Archived = true
		}
		if status != "idle" {
			_ = e.st.SetThreadStatus(tg.ID, status)
			tg.Status = status
		}
		rt := &threadRT{id: tg.ID, ch: make(chan struct{}), machine: store.LocalMachine, lastWork: time.Now()}
		e.mu.Lock()
		e.rts[tg.ID] = rt
		e.mu.Unlock()
		return tg
	}
	live := mk("idle", false)
	done := mk("done", false)
	archived := mk("idle", true)
	errr := mk("error", false)
	stopped := mk("stopped", false)
	_ = live
	_ = done
	_ = archived
	_ = errr
	_ = stopped
	if n := e.machineLoad(store.LocalMachine); n != 1 {
		t.Errorf("machineLoad = %d, want 1", n)
	}
}
