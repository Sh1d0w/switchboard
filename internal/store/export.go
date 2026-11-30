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

// ExportChat is one chat an export holds: the chat, every model it used and its event count.
type ExportChat struct {
	Thread
	Models []string `json:"models"`
	Events int      `json:"events"`
}

// colIn is "col IN (?,…)" for vals, its values appended to args.
func colIn(col string, vals []string, args *[]any) string {
	q, a := inList(vals)
	*args = append(*args, a...)
	return col + " IN " + q
}

// ExportChats lists the chats the filter picks, oldest first, with the models each used and
// how many events it has.
func (s *Store) ExportChats(f ExportFilter) ([]ExportChat, error) {
	q := `SELECT ` + threadCols + ` FROM threads WHERE created<=? AND updated>=?`
	args := []any{f.To, f.From}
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
		if err := s.db.QueryRow(`SELECT COUNT(*) FROM events WHERE thread_id=?`, c.ID).Scan(&c.Events); err != nil {
			return nil, err
		}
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
