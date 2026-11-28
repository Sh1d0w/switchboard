package core

import (
	"bytes"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"strings"
	"sync"
	"time"

	"switchboard/internal/store"
)

// MachineAPI serves /machine/v1/ to the machines in the pool. It takes only machine tokens
// (which work nowhere else), and a machine reaches only the chats placed on it and their
// projects.
func (e *Engine) MachineAPI() http.Handler {
	mux := http.NewServeMux()
	type handler func(w http.ResponseWriter, r *http.Request, m *store.Machine)
	auth := func(h handler) http.HandlerFunc {
		return func(w http.ResponseWriter, r *http.Request) {
			tok, _ := strings.CutPrefix(r.Header.Get("Authorization"), "Bearer ")
			m, err := e.st.MachineByToken(tok)
			if tok == "" || !strings.HasPrefix(tok, "sbm_") || err != nil {
				http.Error(w, "unknown machine (was it removed from the pool?)", http.StatusUnauthorized)
				return
			}
			h(w, r, m)
		}
	}
	// a chat placed on this machine
	chat := func(h func(w http.ResponseWriter, r *http.Request, m *store.Machine, t *store.Thread, rt *threadRT)) http.HandlerFunc {
		return auth(func(w http.ResponseWriter, r *http.Request, m *store.Machine) {
			t, err := e.st.Thread(r.PathValue("tid"))
			rt := e.liveRuntime(r.PathValue("tid"))
			if err != nil || rt == nil || rt.machine != m.ID || t.MachineID != m.ID {
				http.Error(w, "this chat doesn't run on this machine", http.StatusForbidden)
				return
			}
			h(w, r, m, t, rt)
		})
	}
	// a project with a chat on this machine
	project := func(h func(w http.ResponseWriter, r *http.Request, m *store.Machine, p *store.Project)) http.HandlerFunc {
		return auth(func(w http.ResponseWriter, r *http.Request, m *store.Machine) {
			p, err := e.st.Project(r.PathValue("pid"))
			if err != nil || !e.machineHasProject(m.ID, p.ID) {
				http.Error(w, "no chat of this project runs on this machine", http.StatusForbidden)
				return
			}
			h(w, r, m, p)
		})
	}

	mux.HandleFunc("POST /machine/v1/hello", auth(func(w http.ResponseWriter, r *http.Request, m *store.Machine) {
		var req struct {
			Info store.MachineInfo `json:"info"`
		}
		if err := json.NewDecoder(io.LimitReader(r.Body, 1<<20)).Decode(&req); err != nil {
			http.Error(w, "bad hello", http.StatusBadRequest)
			return
		}
		if req.Info.Version != Version {
			http.Error(w, fmt.Sprintf("this machine runs a different Switchboard (%s; the control plane runs %s)", req.Info.Version, Version), http.StatusConflict)
			return
		}
		_ = e.st.MachineSeen(m.ID, req.Info)
		// The agent (re)started: its chats' network policies may have changed meanwhile.
		sent := map[string]bool{}
		for _, id := range e.chatsOn(m.ID) {
			if t, err := e.st.Thread(id); err == nil && !sent[t.ProjectID] {
				if p, err := e.st.Project(t.ProjectID); err == nil {
					sent[p.ID] = true
					_ = e.command(nil, m.ID, "policy", policyPayload(p))
				}
			}
		}
		e.Emit("", "", "machines", nil, true)
		writeJSON(w, 200, map[string]any{"machine_id": m.ID, "name": m.Name})
	}))

	// The machine's long poll: it reports what runs there and gets its commands.
	mux.HandleFunc("POST /machine/v1/poll", auth(func(w http.ResponseWriter, r *http.Request, m *store.Machine) {
		var req struct {
			Running []string `json:"running"`
		}
		if err := json.NewDecoder(io.LimitReader(r.Body, 1<<20)).Decode(&req); err != nil {
			http.Error(w, "bad poll", http.StatusBadRequest)
			return
		}
		c := e.machinePolled(m.ID, req.Running)
		e.reconcileMachine(m, req.Running)
		deadline := time.NewTimer(pollWait)
		defer deadline.Stop()
		for {
			if q := c.take(); len(q) > 0 {
				writeJSON(w, 200, q)
				return
			}
			select {
			case <-c.notify:
			case <-deadline.C:
				writeJSON(w, 200, []MachineCommand{})
				return
			case <-r.Context().Done():
				return
			}
		}
	}))

	mux.HandleFunc("POST /machine/v1/results/{id}", auth(func(w http.ResponseWriter, r *http.Request, m *store.Machine) {
		var res commandResult
		if err := json.NewDecoder(io.LimitReader(r.Body, 8<<20)).Decode(&res); err != nil {
			http.Error(w, "bad result", http.StatusBadRequest)
			return
		}
		c := e.conn(m.ID)
		c.mu.Lock()
		ch := c.waiters[r.PathValue("id")]
		c.mu.Unlock()
		if ch != nil {
			select {
			case ch <- res:
			default:
			}
		}
		w.WriteHeader(http.StatusNoContent)
	}))

	// The runner's control API, forwarded by the machine as resumable calls.
	mux.HandleFunc("POST /machine/v1/t/{tid}/call", chat(func(w http.ResponseWriter, r *http.Request, m *store.Machine, t *store.Thread, rt *threadRT) {
		e.machineCall(w, r, m, rt)
	}))

	// The chat's model API (the gateway), streamed through.
	mux.HandleFunc("/machine/v1/t/{tid}/gw/", chat(func(w http.ResponseWriter, r *http.Request, m *store.Machine, t *store.Thread, rt *threadRT) {
		r2 := r.Clone(r.Context())
		r2.URL.Path = "/" + strings.TrimPrefix(r.URL.Path, "/machine/v1/t/"+t.ID+"/gw/")
		r2.URL.RawPath = ""
		r2.Header.Del("Authorization")
		rt.gw.ServeHTTP(w, r2)
	}))

	mux.HandleFunc("POST /machine/v1/t/{tid}/egress", chat(func(w http.ResponseWriter, r *http.Request, m *store.Machine, t *store.Thread, rt *threadRT) {
		var req struct{ Host, Reason string }
		if json.NewDecoder(io.LimitReader(r.Body, 64<<10)).Decode(&req) == nil {
			e.egressBlocked(t.ID, clip(req.Host, 255), clip(req.Reason, 500))
		}
		w.WriteHeader(http.StatusNoContent)
	}))

	// After a turn: the chat's branch, from the machine's copy into this one.
	mux.HandleFunc("POST /machine/v1/t/{tid}/repos/{repo}/branch", chat(func(w http.ResponseWriter, r *http.Request, m *store.Machine, t *store.Thread, rt *threadRT) {
		if err := e.importBranch(r.Context(), t, r.PathValue("repo"), r.Header.Get("X-Sb-Tip"), http.MaxBytesReader(w, r.Body, 2<<30)); err != nil {
			http.Error(w, err.Error(), http.StatusBadRequest)
			return
		}
		w.WriteHeader(http.StatusNoContent)
	}))

	// Before a turn: the project's branches the machine doesn't have yet.
	mux.HandleFunc("GET /machine/v1/p/{pid}/repos/{repo}/bundle", project(func(w http.ResponseWriter, r *http.Request, m *store.Machine, p *store.Project) {
		e.serveBundle(w, r, p, r.PathValue("repo"), r.URL.Query()["have"], false)
	}))
	mux.HandleFunc("GET /machine/v1/p/{pid}/repos/{repo}/upstream", project(func(w http.ResponseWriter, r *http.Request, m *store.Machine, p *store.Project) {
		e.serveBundle(w, r, p, r.PathValue("repo"), r.URL.Query()["have"], true)
	}))

	mux.HandleFunc("GET /machine/v1/p/{pid}/memory", project(func(w http.ResponseWriter, r *http.Request, m *store.Machine, p *store.Project) {
		files, err := e.MemoryList(p.ID)
		if err != nil {
			http.Error(w, err.Error(), http.StatusInternalServerError)
			return
		}
		out := map[string]string{}
		for _, f := range files {
			if c, err := e.MemoryRead(p.ID, f); err == nil {
				out[f] = c
			}
		}
		writeJSON(w, 200, out)
	}))

	mux.HandleFunc("POST /machine/v1/p/{pid}/log", project(func(w http.ResponseWriter, r *http.Request, m *store.Machine, p *store.Project) {
		var req struct {
			Lines []string `json:"lines"`
		}
		if json.NewDecoder(io.LimitReader(r.Body, 1<<20)).Decode(&req) == nil {
			for _, l := range req.Lines {
				e.Emit(p.ID, "", "build_log", map[string]string{"text": e.maskText(p.ID, clip(l, 4000))}, true)
			}
		}
		w.WriteHeader(http.StatusNoContent)
	}))
	return mux
}

// machinePolled records a sign of life and what runs on a machine.
func (e *Engine) machinePolled(id string, running []string) *machineConn {
	c := e.conn(id)
	c.mu.Lock()
	wasOnline := time.Since(c.lastPoll) < machineOffline
	c.lastPoll = time.Now()
	c.running = map[string]bool{}
	for _, t := range running {
		c.running[t] = true
	}
	c.mu.Unlock()
	if !wasOnline {
		e.Emit("", "", "machines", nil, true)
	}
	return c
}

// chatsOn lists the chats live on a machine.
func (e *Engine) chatsOn(machineID string) []string {
	e.mu.Lock()
	defer e.mu.Unlock()
	var ids []string
	for id, rt := range e.rts {
		if rt.machine == machineID {
			ids = append(ids, id)
		}
	}
	return ids
}

// machineHasProject tells whether a chat of the project lives on the machine.
func (e *Engine) machineHasProject(machineID, projectID string) bool {
	for _, id := range e.chatsOn(machineID) {
		if t, err := e.st.Thread(id); err == nil && t.ProjectID == projectID {
			return true
		}
	}
	return false
}

// ---------- resumable calls ----------

// A runner on a machine calls its control API through the machine, which may hold a
// request only so long. A call runs here in the background; the machine asks for its
// result until it has it (the same call id each time), so a lost answer is asked for again
// rather than the call run twice: results are kept for a minute. A call nobody asks about
// for a minute is cancelled, as is one the machine withdraws (the runner gave up on it).

type pendingCall struct {
	done    chan struct{}
	rec     *recorder
	cancel  context.CancelFunc
	abandon *time.Timer
}

func (e *Engine) machineCall(w http.ResponseWriter, r *http.Request, m *store.Machine, rt *threadRT) {
	var req struct {
		ID          string `json:"id"`
		Method      string `json:"method"`
		Path        string `json:"path"`
		ContentType string `json:"content_type"`
		Body        []byte `json:"body"`
		Cancel      bool   `json:"cancel"`
	}
	if err := json.NewDecoder(io.LimitReader(r.Body, 128<<20)).Decode(&req); err != nil || req.ID == "" || len(req.ID) > 64 {
		http.Error(w, "bad call", http.StatusBadRequest)
		return
	}
	key := m.ID + "/" + rt.id + "/" + req.ID
	if req.Cancel {
		if v, ok := e.calls.LoadAndDelete(key); ok {
			v.(*pendingCall).cancel()
		}
		w.WriteHeader(http.StatusNoContent)
		return
	}
	v, ok := e.calls.Load(key)
	if !ok {
		if !strings.HasPrefix(req.Path, "/") {
			http.Error(w, "bad call", http.StatusBadRequest)
			return
		}
		ctx, cancel := context.WithCancel(context.Background())
		in, err := http.NewRequestWithContext(ctx, req.Method, "http://runner"+req.Path, bytes.NewReader(req.Body))
		if err != nil {
			cancel()
			http.Error(w, "bad call", http.StatusBadRequest)
			return
		}
		if req.ContentType != "" {
			in.Header.Set("Content-Type", req.ContentType)
		}
		pc := &pendingCall{done: make(chan struct{}), rec: &recorder{header: http.Header{}, status: 200}, cancel: cancel}
		pc.abandon = time.AfterFunc(time.Minute, func() {
			log.Printf("machine %s: call %s %s abandoned", m.ID, req.Method, req.Path)
			cancel()
			e.calls.CompareAndDelete(key, pc)
		})
		if v, ok = e.calls.LoadOrStore(key, pc); !ok {
			v = pc
			go func() {
				rt.ctl.ServeHTTP(pc.rec, in)
				cancel()
				close(pc.done)
				// kept a minute for an answer that got lost on the way
				pc.abandon.Stop()
				time.AfterFunc(time.Minute, func() { e.calls.CompareAndDelete(key, pc) })
			}()
		} else { // the same call arrived twice at once
			pc.abandon.Stop()
			cancel()
		}
	}
	pc := v.(*pendingCall)
	select {
	case <-pc.done:
		pc.rec.mu.Lock()
		defer pc.rec.mu.Unlock()
		writeJSON(w, 200, map[string]any{"status": pc.rec.status, "content_type": pc.rec.header.Get("Content-Type"), "body": pc.rec.body.Bytes()})
		return
	default:
	}
	pc.abandon.Reset(time.Minute) // still wanted
	select {
	case <-pc.done:
		pc.rec.mu.Lock()
		defer pc.rec.mu.Unlock()
		writeJSON(w, 200, map[string]any{"status": pc.rec.status, "content_type": pc.rec.header.Get("Content-Type"), "body": pc.rec.body.Bytes()})
	case <-time.After(pollWait):
		w.WriteHeader(http.StatusAccepted) // ask again
	case <-r.Context().Done():
	}
}

// recorder keeps a handler's response for a resumable call.
type recorder struct {
	mu     sync.Mutex
	header http.Header
	status int
	body   bytes.Buffer
	wrote  bool
}

func (r *recorder) Header() http.Header { return r.header }
func (r *recorder) WriteHeader(code int) {
	r.mu.Lock()
	defer r.mu.Unlock()
	if !r.wrote {
		r.status, r.wrote = code, true
	}
}
func (r *recorder) Write(b []byte) (int, error) {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.wrote = true
	return r.body.Write(b)
}
