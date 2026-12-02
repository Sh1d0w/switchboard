package core

// The user's word mid-turn, unanswered. A message the user sends while a chat works reaches it
// with a tool's result (/interject: ctl.go), marked as theirs and asking for a line back before
// the next call. A model deep in a turn can still let it pass: then, after replyWaitCalls more
// calls without a word to the user, Switchboard says so once, with the next tool result.

import (
	"encoding/json"
	"fmt"
	"strings"

	"switchboard/internal/store"
)

const replyWaitCalls = 3 // tool calls after the user's message with no text from the chat (the first carried it)

// replyWait is a turn's bookkeeping (in loopState): the user's latest unanswered message.
type replyWait struct {
	text  string // its first line ("" nothing waiting)
	calls int    // tool calls since it was handed over
}

// userInterjected: the user's message was handed over in this turn (/interject).
func (rt *threadRT) userInterjected(mails []store.Mail) {
	for i := len(mails) - 1; i >= 0; i-- {
		if mails[i].Kind == "user" {
			first, _, _ := strings.Cut(strings.TrimSpace(mails[i].Body), "\n")
			rt.mu.Lock()
			rt.loop.reply = replyWait{text: clip(first, 120)}
			rt.mu.Unlock()
			return
		}
	}
}

// watchReply follows the turn after the user's message: a word to the user clears it; calls
// without one count, and past replyWaitCalls the chat is told once.
func (e *Engine) watchReply(rt *threadRT, typ string, payload json.RawMessage) {
	if rt == nil {
		return
	}
	rt.mu.Lock()
	defer rt.mu.Unlock()
	w := &rt.loop.reply
	if w.text == "" {
		return
	}
	switch typ {
	case "assistant_text":
		*w = replyWait{}
	case "tool_call":
		var p struct{ Status string }
		if json.Unmarshal(payload, &p) != nil || (p.Status != "completed" && p.Status != "failed") {
			return
		}
		if w.calls++; w.calls < replyWaitCalls {
			return
		}
		rt.loop.nudge = joinNotes(rt.loop.nudge, fmt.Sprintf("[Switchboard] The user wrote to you %d tool calls ago (%q) and "+
			"you haven't answered. Reply to them now, in a line or two of text in this chat, before your next tool call: answer "+
			"it, or say what you'll do about it.", w.calls, w.text))
		*w = replyWait{}
	}
}
