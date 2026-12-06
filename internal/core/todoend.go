package core

// A chat whose turn ends with its todo list still open. The todo watch (todowatch.go) reminds
// mid-turn, and an agent can't report with open items (reportGate), but a plain chat has no
// report: on a live check inkling-2-mini got the mid-turn note, made two more calls, answered
// "Done." and left "Write and run test scripts" in progress and "Write risk summary" pending,
// both done; the user's plan panel showed the work unfinished for good. So when a plain
// chat's turn ends normally with open items, and it isn't waiting for the user (an open
// question, or its last words end in a question mark), Switchboard sends it one note: update
// the list, nothing else. Once per message of the user's: a chat that still leaves it open
// isn't asked again until the user writes.

import (
	"encoding/json"
	"fmt"
	"strings"
	"time"

	"switchboard/internal/store"
)

// todoEndSettle: how long a user message newer than the turn gets for its mail to be queued
// (SendMessage emits the event, then puts the mail).
var todoEndSettle = time.Second

func (e *Engine) todosLeftOpen(t *store.Thread, stopReason string) {
	// (not an automation's chat: its run is over and nobody watches it; not one the user
	// stopped or archived as the turn ended)
	if t.Kind != "chat" || stopReason != "end_turn" || e.isTidy(t) || t.DoneBy != "" || t.Automation != "" ||
		t.Archived || t.Status != "idle" {
		return
	}
	open := e.openTodoLines(t)
	if len(open) == 0 {
		return
	}
	if n, _ := e.st.PendingMail(t.ID); n > 0 { // (a new turn comes anyway)
		return
	}
	if qs, _ := e.st.OpenQuestions(t.ID); len(qs) > 0 {
		return
	}
	if e.hasTimers(t.ID) { // (it waits on its timer: the open items are what it waits for)
		return
	}
	var turn int64 // (this turn's start)
	if evs, _ := e.st.RecentEvents(t.ID, []string{"run_started"}, 1); len(evs) > 0 {
		turn = evs[len(evs)-1].ID
	}
	if evs, _ := e.st.RecentEvents(t.ID, []string{"assistant_text"}, 1); len(evs) > 0 && evs[len(evs)-1].ID > turn {
		var p struct{ Text string }
		if json.Unmarshal(evs[len(evs)-1].Payload, &p) == nil && strings.HasSuffix(strings.TrimSpace(p.Text), "?") {
			return // (it asked the user something: the open items wait for the answer)
		}
	}
	var userMsg int64
	if evs, _ := e.st.RecentEvents(t.ID, []string{"user_message"}, 1); len(evs) > 0 {
		userMsg = evs[len(evs)-1].ID
	}
	if userMsg > turn && turn > 0 && e.userMailComing(t.ID, turn) {
		return // (the user wrote as the turn ended: their message starts the next one)
	}
	if last, ok := e.todoEndAsked.Load(t.ID); ok && last.(int64) == userMsg {
		return
	}
	e.todoEndAsked.Store(t.ID, userMsg)
	body := fmt.Sprintf("[Switchboard] Your turn ended with your todo list still showing open items: %s. "+
		"The user sees that list as your progress. Update it now with your todo tool: mark what you finished completed and "+
		"what you dropped cancelled, and leave open only what's really still to do. Don't redo any work or repeat your answer: "+
		"just update the list (one short line to the user if something is really left).", strings.Join(open, "; "))
	if err := e.st.PutMail(&store.Mail{ThreadID: t.ID, FromThread: "system", Kind: "system", Body: body}); err == nil { // ("system": a context clear drops it)
		e.wake(t.ID)
	}
}

// userMailComing: a user message newer than this turn's start (turn) starts a turn of its
// own: its mail is waiting, or a new turn has begun. A message the agent was handed during
// the turn (/interject) leaves neither, and doesn't hold the check back. The event comes a
// moment before its mail, so this looks again after todoEndSettle.
func (e *Engine) userMailComing(threadID string, turn int64) bool {
	for i := 0; i < 2; i++ {
		if i > 0 {
			time.Sleep(todoEndSettle)
		}
		if n, _ := e.st.PendingMail(threadID); n > 0 {
			return true
		}
		if evs, _ := e.st.RecentEvents(threadID, []string{"run_started"}, 1); len(evs) > 0 && evs[len(evs)-1].ID > turn {
			return true
		}
	}
	return false
}

// openTodoLines: the open items, "«item» (in progress)", at most five.
func (e *Engine) openTodoLines(t *store.Thread) []string {
	var open []string
	for _, it := range e.todosOf(t) {
		switch it.Status {
		case "in_progress":
			open = append(open, fmt.Sprintf("%q (in progress)", clip(it.Content, 80)))
		case "pending":
			open = append(open, fmt.Sprintf("%q", clip(it.Content, 80)))
		}
	}
	if len(open) > 5 {
		open = append(open[:5], fmt.Sprintf("and %d more", len(open)-5))
	}
	return open
}
