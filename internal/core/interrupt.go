package core

import "switchboard/internal/store"

// Queued messages and Send now (CHAT-014).
//
// A message the user sends while the agent works waits until the agent's current step ends:
// the plugin hands it over with the next tool result (/interject), or wait_for_messages
// returns with it, or it starts the next turn. Until then the apps show its bubble "Queued":
// the user_message event carries `queued` when the chat was busy, the chat record lists the
// events still waiting (Thread.Queued) and `interjected` names the ones the agent took.
//
// Send now (Interrupt) doesn't wait for the step: the turn is cancelled (as Stop's cancel, so
// the running command is ended and the work so far stays), nothing more is handed over in
// it, and the waiting messages start the next turn at once. The interrupted turn's end says
// nothing to the coordinator (it didn't end silently: the user redirected it).

// userEvents: the user_message events of the user's own messages among mails.
func userEvents(mails []store.Mail) []int64 {
	var out []int64
	for _, m := range mails {
		if m.Kind == "user" && m.FromThread == "user" && m.EventID > 0 {
			out = append(out, m.EventID)
		}
	}
	return out
}

func (rt *threadRT) isInterrupting() bool {
	rt.mu.Lock()
	defer rt.mu.Unlock()
	return rt.interrupting
}

// endInterrupt is the interrupted turn's end: whether the user's Send now ended it. A cancel
// the runner never took (the turn ended first) goes, so it can't end the turn the messages start.
func (rt *threadRT) endInterrupt() bool {
	rt.mu.Lock()
	was := rt.interrupting
	rt.interrupting = false
	rt.mu.Unlock()
	if was {
		rt.dropControl("cancel")
	}
	return was
}

// Interrupt is Send now: the chat's turn is cancelled so the user's queued messages start the
// next one at once. It does nothing (false) when the chat isn't in a turn or has none of the
// user's messages waiting (they were taken meanwhile: the agent has them already).
func (e *Engine) Interrupt(threadID string) (bool, error) {
	t, err := e.st.Thread(threadID)
	if err != nil {
		return false, err
	}
	rt := e.liveRuntime(t.ID)
	if rt == nil {
		return false, nil
	}
	queued, err := e.st.QueuedEvents(t.ID)
	if err != nil {
		return false, err
	}
	rt.mu.Lock()
	ok := rt.busy && !rt.compacting && !rt.interrupting && len(queued[t.ID]) > 0
	if ok {
		rt.interrupting = true // nothing more is handed over in this turn (/interject, wait_for_messages)
	}
	rt.mu.Unlock()
	if !ok {
		return false, nil
	}
	rt.push(Command{Type: "cancel"}) // not Stop: the work and the messages stay
	e.Emit(t.ProjectID, t.ID, "interrupted", map[string]any{"by": "user", "events": queued[t.ID]}, false)
	return true, nil
}
