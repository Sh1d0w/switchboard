package store

// ExportFilter picks the chats an export holds: those active in [From, To] (unix ms: made
// before its end, active after its start), in one of Projects and having used one of Models
// (its current model, or any it made a request with). An empty list means all.
type ExportFilter struct {
	From     int64    `json:"from"`
	To       int64    `json:"to"`
	Projects []string `json:"projects,omitempty"`
	Models   []string `json:"models,omitempty"`
}

// ExportChat is one chat an export holds: the chat, every model it used, how many of its
// events a transcript shows, and when it was last active (its newest event, or its own last
// change when that's later).
type ExportChat struct {
	Thread
	Models     []string `json:"models"`
	Events     int      `json:"events"`
	LastActive int64    `json:"last_active"`
}

// TranscriptEvents are the event types an export's transcript shows (core/export.go); only
// they are counted.
var TranscriptEvents = []string{"user_message", "assistant_text", "reasoning", "tool_call", "agent_message",
	"error", "warning", "rate_limited", "egress_blocked", "handoff", "context_compacted", "run_started",
	"run_finished", "subagent_started", "subagent_finished", "advice"}

// colIn is "col IN (?,…)" for vals, its values appended to args.
func colIn(col string, vals []string, args *[]any) string {
	q, a := inList(vals)
	*args = append(*args, a...)
	return col + " IN " + q
}

// ExportChats lists the chats the filter picks, oldest first, with the models each used and
// how many events it has.
func (s *Store) ExportChats(f ExportFilter) ([]ExportChat, error) {
	// (a chat's row isn't touched by every event: its newest event counts too)
	q := `SELECT ` + threadCols + ` FROM threads WHERE created<=? AND (updated>=? OR EXISTS (SELECT 1 FROM events e WHERE e.thread_id=threads.id AND e.ts>=?))`
	args := []any{f.To, f.From, f.From}
	if len(f.Projects) > 0 {
		q += ` AND ` + colIn("project_id", f.Projects, &args)
	}
	if len(f.Models) > 0 {
		q += ` AND (` + colIn("model_id", f.Models, &args) +
			` OR EXISTS (SELECT 1 FROM usage u WHERE u.thread_id=threads.id AND ` + colIn("u.model_id", f.Models, &args) + `))`
	}
	rows, err := s.db.Query(q+` ORDER BY created`, args...)
	if err != nil {
		return nil, err
	}
	var out []ExportChat
	for rows.Next() {
		t, err := scanThread(rows)
		if err != nil {
			rows.Close()
			return nil, err
		}
		out = append(out, ExportChat{Thread: *t})
	}
	rows.Close()
	if err := rows.Err(); err != nil {
		return nil, err
	}
	for i := range out {
		c := &out[i]
		var args []any
		in := colIn("type", TranscriptEvents, &args)
		if err := s.db.QueryRow(`SELECT COUNT(*) FROM events WHERE thread_id=? AND `+in, append([]any{c.ID}, args...)...).Scan(&c.Events); err != nil {
			return nil, err
		}
		if err := s.db.QueryRow(`SELECT COALESCE(MAX(ts), 0) FROM events WHERE thread_id=?`, c.ID).Scan(&c.LastActive); err != nil {
			return nil, err
		}
		c.LastActive = max(c.LastActive, c.Updated)
		c.Models = []string{}
		if c.ModelID != "" {
			c.Models = append(c.Models, c.ModelID)
		}
		mr, err := s.db.Query(`SELECT DISTINCT model_id FROM usage WHERE thread_id=? AND model_id!='' ORDER BY model_id`, c.ID)
		if err != nil {
			return nil, err
		}
		for mr.Next() {
			var m string
			if err := mr.Scan(&m); err != nil {
				mr.Close()
				return nil, err
			}
			if m != c.ModelID {
				c.Models = append(c.Models, m)
			}
		}
		mr.Close()
	}
	return out, nil
}
