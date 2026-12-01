package core

import (
	"encoding/json"
	"slices"

	"switchboard/internal/store"
)

// The composer's actions on a chat's context (the apps' /compact and /clear):
//
//   - Compact summarises the conversation now, the same compaction OpenCode does on its own
//     as the context fills: the runner sends the agent a prompt that is only "/compact",
//     which OpenCode's ACP agent takes for its built-in command (session.summarize). It runs
//     as a turn of its own (run_started/run_finished with compact: true), so the apps show
//     the chat working; it runs to its end (Stop marks the chat stopped: runner/main.ts
//     watchControl). The gateway reports it as context_compacted.
//   - Clear starts the agent's next turn from a fresh session: the system prompt (project
//     memory, skills, role) and nothing of the conversation. The transcript stays (it is the
//     record) with a context_cleared line where the agent's context begins again, and the
//     handoff brief (a model switch, a session that can't be restored) starts there too.
//     The branch, workspace, todos, artifacts and memory are untouched.
//
// A chat at work does either when its turn ends (the runner holds the command until then):
// cutting the turn short would lose its work, and messages sent meanwhile come after it.

const (
	contextCleared = "context_cleared"
	handoffLead    = "[Switchboard handoff]"
)

// composerActions are the apps' built-in /commands: a skill can't take their names (the
// composer runs the action for them).
var composerActions = []string{"compact", "clear"}

// ContextAction is what the apps hear back: whether it waits for the turn to end.
type ContextAction struct {
	AfterTurn bool `json:"after_turn"`
}

// CompactContext asks the chat's agent to compact its context now (after its turn, if it
// is at work). A chat whose agent isn't running is started for it.
func (e *Engine) CompactContext(threadID string) (ContextAction, error) {
	t, err := e.st.Thread(threadID)
	if err != nil {
		return ContextAction{}, err
	}
	if t.SessionID == "" && e.liveRuntime(t.ID) == nil {
		return ContextAction{}, conflict("Nothing to compact yet: the agent has no conversation.")
	}
	if s, ok := e.Stats(t.ID); ok && s.cleared { // (OpenCode would summarise an empty conversation)
		return ContextAction{}, conflict("Nothing to compact: the context was just cleared.")
	}
	if t.DoneBy != "" || t.Archived { // (its container and workspace may be freed: not brought back for this)
		return ContextAction{}, conflict("Nothing to compact: the chat is done or archived.")
	}
	rt := e.queueControl(t.ID, Command{Type: "compact"}, true)
	// started when it isn't running (a runtime can outlive its container until the next sweep)
	e.wake(t.ID)
	if rt == nil {
		return ContextAction{}, nil
	}
	if rt.isOld() { // (an older runner doesn't know the command: renewed first, runnerrenew.go)
		e.renewForControl(rt)
	}
	return ContextAction{AfterTurn: rt.isBusy()}, nil
}

// ClearContext frees the chat's context: its agent's next turn starts a fresh session.
func (e *Engine) ClearContext(threadID string) (ContextAction, error) {
	t, err := e.st.Thread(threadID)
	if err != nil {
		return ContextAction{}, err
	}
	// what would carry the conversation on: the session to resume, and a handoff brief
	// still waiting to be read (a model switch while the agent wasn't running)
	if err := e.st.SetThreadField(t.ID, "session_id", ""); err != nil {
		return ContextAction{}, err
	}
	_ = e.st.DropSystemMail(t.ID, handoffLead)
	// Nothing runs it (or its container is gone, and the sweep drops its runtime): the next
	// start is a fresh session already. Else the runner says when it's done (contextWasCleared).
	var rt *threadRT
	if live := e.liveRuntime(t.ID); live != nil && e.containerRunning(live) {
		rt = e.queueControl(t.ID, Command{Type: "clear"}, false)
	}
	if rt == nil {
		e.contextWasCleared(t)
		return ContextAction{}, nil
	}
	if rt.isOld() {
		e.renewForControl(rt)
	}
	return ContextAction{AfterTurn: rt.isBusy()}, nil
}

// contextWasCleared marks the transcript where the agent's context begins again, and empties
// the context gauge.
func (e *Engine) contextWasCleared(t *store.Thread) {
	e.statsMu.Lock()
	s, had := e.stats[t.ID]
	s.Context, s.Output, s.cleared = 0, 0, true // (until the agent's next step: modelStats)
	e.stats[t.ID] = s
	e.statsMu.Unlock()
	e.Emit(t.ProjectID, t.ID, contextCleared, map[string]any{}, false)
	if had {
		e.Emit(t.ProjectID, t.ID, "chat_stats", s, true)
	}
}

// queueControl gives a command to the chat's runtime, or (keep) keeps it for the runtime its
// next start makes (nil: there is none). Under e.mu, so a runtime dropped meanwhile hands it
// on (dropRuntime). One of a kind waits at a time.
func (e *Engine) queueControl(threadID string, c Command, keep bool) *threadRT {
	e.mu.Lock()
	defer e.mu.Unlock()
	rt := e.rts[threadID]
	if rt != nil {
		rt.pushOnce(c)
	} else if keep {
		e.keepQueued(threadID, c)
	}
	return rt
}

// keepQueued keeps a command for the chat's next runtime (under e.mu).
func (e *Engine) keepQueued(threadID string, c Command) {
	if e.queued == nil {
		e.queued = map[string][]Command{}
	}
	if !slices.ContainsFunc(e.queued[threadID], func(q Command) bool { return q.Type == c.Type }) {
		e.queued[threadID] = append(e.queued[threadID], c)
	}
}

// conflictError is a 409 that says only why (store.ErrConflict's own words are a storage
// matter's).
type conflictError string

func (c conflictError) Error() string { return string(c) }
func (c conflictError) Unwrap() error { return store.ErrConflict }

func conflict(msg string) error { return conflictError(msg) }

// runnerState is a runner event's state.
func runnerState(payload []byte) string {
	var p struct {
		State string `json:"state"`
	}
	_ = json.Unmarshal(payload, &p)
	return p.State
}

// newControl: commands an older runner ignores (it would take them from the queue and do
// nothing). They wait for the runner that knows them.
func newControl(c Command) bool { return c.Type == "compact" || c.Type == "clear" }

func (rt *threadRT) isOld() bool {
	rt.mu.Lock()
	defer rt.mu.Unlock()
	return rt.oldRunner
}

func (rt *threadRT) isBusy() bool {
	rt.mu.Lock()
	defer rt.mu.Unlock()
	return rt.busy || rt.compacting
}

// hasNewControl: a command waits that an older runner doesn't know.
func (rt *threadRT) hasNewControl() bool {
	rt.mu.Lock()
	defer rt.mu.Unlock()
	return slices.ContainsFunc(rt.control, newControl)
}
