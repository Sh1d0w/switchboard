package core

import (
	"encoding/json"
	"fmt"
	"strings"
	"time"

	"switchboard/internal/store"
)

// teamStatus describes the helpers an agent started (and theirs): what each is doing right
// now, from what they report as they work (status, todo list, latest step). It answers "how
// is it going?" at once, without interrupting anyone.
func (e *Engine) teamStatus(t *store.Thread) (string, error) {
	var team []store.Thread
	queue := []string{t.ID}
	for len(queue) > 0 && len(team) < 50 {
		kids, err := e.st.Children(queue[0])
		if err != nil {
			return "", err
		}
		queue = queue[1:]
		for _, k := range kids {
			team = append(team, k)
			queue = append(queue, k.ID)
		}
	}
	if len(team) == 0 {
		return "You have no helpers.", nil
	}
	var b strings.Builder
	for _, h := range team {
		fmt.Fprintf(&b, "## %s (%s): %s, for %s", h.ID, firstNonEmpty(h.Role, h.Kind), h.Status, since(h.Updated))
		if h.ParentID != t.ID {
			fmt.Fprintf(&b, " (helper of %s)", h.ParentID)
		}
		b.WriteString("\n")
		if h.Title != "" {
			fmt.Fprintf(&b, "Task: %s\n", h.Title)
		}
		if raw, err := e.st.Todos(h.ID); err == nil && len(raw) > 2 {
			var items []struct{ Content, Status string }
			if json.Unmarshal(raw, &items) == nil && len(items) > 0 {
				done := 0
				for _, it := range items {
					if it.Status == "completed" {
						done++
					}
				}
				fmt.Fprintf(&b, "Todos (%d of %d done):\n", done, len(items))
				for _, it := range items {
					mark := map[string]string{"completed": "[x]", "in_progress": "[>]"}[it.Status]
					if mark == "" {
						mark = "[ ]"
					}
					fmt.Fprintf(&b, "  %s %s\n", mark, clip(it.Content, 160))
				}
			}
		}
		if evs, err := e.st.RecentEvents(h.ID, []string{"tool_call", "assistant_text", "report"}, 3); err == nil && len(evs) > 0 {
			b.WriteString("Latest:\n")
			for _, ev := range evs {
				var p map[string]any
				_ = json.Unmarshal(ev.Payload, &p)
				what := ""
				switch ev.Type {
				case "tool_call":
					what, _ = p["title"].(string)
					what = "ran: " + what
				case "assistant_text":
					what, _ = p["text"].(string)
					what = "said: " + what
				case "report":
					what, _ = p["result"].(string)
					what = "reported: " + what
				}
				fmt.Fprintf(&b, "  (%s ago) %s\n", since(ev.TS), clip(strings.Join(strings.Fields(what), " "), 200))
			}
		}
		b.WriteString("\n")
	}
	b.WriteString("To tell a helper something, or ask it, use switchboard_send_message: it reaches it after its current step, even mid-task.")
	return b.String(), nil
}

func since(ms int64) string {
	d := time.Since(time.UnixMilli(ms))
	switch {
	case d < time.Minute:
		return fmt.Sprintf("%ds", int(d.Seconds()))
	case d < time.Hour:
		return fmt.Sprintf("%dm", int(d.Minutes()))
	}
	return fmt.Sprintf("%dh%dm", int(d.Hours()), int(d.Minutes())%60)
}

func firstNonEmpty(s ...string) string {
	for _, x := range s {
		if x != "" {
			return x
		}
	}
	return ""
}
