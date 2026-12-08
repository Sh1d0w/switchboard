package core

import (
	"context"
	"maps"
	"sync"
	"time"

	"switchboard/internal/store"
)

// A chat's start, step by step, for the apps: a start can take minutes (the project's image
// built again after it changed, sent to the registry, downloaded by the chat's machine) and
// "starting" alone looks stuck. The current step goes out as an ephemeral "start_phase" event
// and with GET /api/v1/threads/{id} ("start"); it ends when the chat leaves "starting".
//
// The steps, in order:
//
//	machine    waiting for the chat's machine to come online
//	image      the project's image: checked, built when it changed (a build already under way waits)
//	sending    the image into the control plane's registry, for the chat's machine
//	repos      the project's repositories fetched
//	pulling    the machine downloads the image (done/total: its layers)
//	workspace  the workspace made ready and the container started
//	agent      the container is up; the agent starts in it
const (
	PhaseMachine   = "machine"
	PhaseImage     = "image"
	PhaseSending   = "sending"
	PhaseRepos     = "repos"
	PhasePulling   = "pulling"
	PhaseWorkspace = "workspace"
	PhaseAgent     = "agent"
)

// StartPhase is where a chat's start is.
type StartPhase struct {
	Phase   string `json:"phase"`             // one of the Phase* steps ("" once the start ended)
	Since   int64  `json:"since"`             // when this step began (ms)
	Began   int64  `json:"began"`             // when the start began (ms)
	Remote  bool   `json:"remote"`            // on another machine (its image is sent and downloaded)
	Machine string `json:"machine,omitempty"` // that machine's name
	Built   bool   `json:"built,omitempty"`   // the image is being built (not only checked)
	Done    int    `json:"done,omitempty"`    // pulling: layers downloaded
	Total   int    `json:"total,omitempty"`   // pulling: layers in all (0: not known yet)
	// ImageBuilt: this start built the project's image (or waited for its build)
	ImageBuilt bool `json:"image_built,omitempty"`
	// Took: what each finished step took (ms), by step
	Took map[string]int64 `json:"took,omitempty"`
}

// clone copies a start's record (its Took is its own).
func (s *StartPhase) clone() *StartPhase {
	c := *s
	c.Took = maps.Clone(s.Took)
	return &c
}

// startPhases holds the starts under way, by thread id.
type startPhases struct {
	mu sync.Mutex
	m  map[string]*StartPhase
}

// StartPhaseOf is the start under way for a chat, if any.
func (e *Engine) StartPhaseOf(threadID string) *StartPhase {
	e.phases.mu.Lock()
	defer e.phases.mu.Unlock()
	if s := e.phases.m[threadID]; s != nil {
		return s.clone()
	}
	return nil
}

// setStartPhase moves a chat's start to a step (and tells the apps); edit, when given, sets
// the step's details. A step it is already at only changes its details.
func (e *Engine) setStartPhase(threadID, phase string, edit func(*StartPhase)) {
	t, err := e.st.Thread(threadID)
	if err != nil || t.Status != "starting" {
		return
	}
	now := time.Now().UnixMilli()
	e.phases.mu.Lock()
	if e.phases.m == nil {
		e.phases.m = map[string]*StartPhase{}
	}
	s := e.phases.m[threadID]
	if s == nil {
		s = &StartPhase{Began: now}
		if t.MachineID != "" && t.MachineID != store.LocalMachine {
			s.Remote = true
			if m, err := e.st.Machine(t.MachineID); err == nil {
				s.Machine = m.Name
			}
		}
		e.phases.m[threadID] = s
	}
	if s.Phase != phase {
		if s.Phase != "" {
			if s.Took == nil {
				s.Took = map[string]int64{}
			}
			s.Took[s.Phase] += now - s.Since
		}
		s.Phase, s.Since, s.Built, s.Done, s.Total = phase, now, false, 0, 0
	}
	if edit != nil {
		edit(s)
	}
	if s.Built {
		s.ImageBuilt = true
	}
	c := s.clone()
	e.phases.mu.Unlock()
	e.Emit(t.ProjectID, t.ID, "start_phase", c, true)
}

// placedStart starts a chat's record afresh once it has a machine (where it waits for one
// is the only step before that).
func (e *Engine) placedStart(t *store.Thread) {
	e.phases.mu.Lock()
	if s := e.phases.m[t.ID]; s != nil {
		s.Remote, s.Machine = false, ""
		if t.MachineID != "" && t.MachineID != store.LocalMachine {
			s.Remote = true
			if m, err := e.st.Machine(t.MachineID); err == nil {
				s.Machine = m.Name
			}
		}
	}
	e.phases.mu.Unlock()
}

// endStartPhase: the chat left "starting" (started, failed, stopped).
func (e *Engine) endStartPhase(t *store.Thread) {
	e.phases.mu.Lock()
	_, had := e.phases.m[t.ID]
	delete(e.phases.m, t.ID)
	e.phases.mu.Unlock()
	if had {
		e.Emit(t.ProjectID, t.ID, "start_phase", StartPhase{}, true)
	}
}

// phaseKey carries a start's step reporter into the image code (a build or a push it does
// for a chat's start shows as that start's step).
type phaseKey struct{}

type phaseFunc func(phase string, edit func(*StartPhase))

func withStartPhase(ctx context.Context, f phaseFunc) context.Context {
	return context.WithValue(ctx, phaseKey{}, f)
}

// reportPhase tells the start in ctx (if any) its step.
func reportPhase(ctx context.Context, phase string, edit func(*StartPhase)) {
	if f, ok := ctx.Value(phaseKey{}).(phaseFunc); ok && f != nil {
		f(phase, edit)
	}
}

// building marks the image step as a build (or a wait for one under way).
func building(s *StartPhase) { s.Built = true }
