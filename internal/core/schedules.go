package core

import (
	"context"
	"fmt"
	"log"
	"strings"
	"time"

	"switchboard/internal/store"
)

// Scheduled runs: each schedule starts a helper under its project's main chat with the
// schedule's task. The helper works like any other (its own container and branch), reports
// back to the main chat and is archived when done.

// SaveSchedule checks and stores a schedule.
func (e *Engine) SaveSchedule(x *store.Schedule) error {
	x.Name, x.Task, x.Cron = strings.TrimSpace(x.Name), strings.TrimSpace(x.Task), strings.Join(strings.Fields(x.Cron), " ")
	if x.Name == "" || x.Task == "" {
		return fmt.Errorf("a schedule needs a name and a task")
	}
	c, err := parseCron(x.Cron)
	if err != nil {
		return err
	}
	if c.next(time.Now()).IsZero() {
		return fmt.Errorf("%q never comes round (within five years)", x.Cron)
	}
	if _, err := e.st.Project(x.ProjectID); err != nil {
		return err
	}
	return e.st.PutSchedule(x)
}

// Schedules lists a project's schedules with their next run.
func (e *Engine) Schedules(projectID string) ([]store.Schedule, error) {
	xs, err := e.st.Schedules(projectID)
	if err != nil {
		return nil, err
	}
	for i := range xs {
		if c, err := parseCron(xs[i].Cron); err == nil && xs[i].Enabled {
			xs[i].Next = c.next(time.Now()).UnixMilli()
		}
	}
	return xs, nil
}

// RunSchedule starts a schedule's helper now.
func (e *Engine) RunSchedule(id string) (*store.Thread, error) {
	x, err := e.st.Schedule(id)
	if err != nil {
		return nil, err
	}
	main, err := e.MainThread(x.ProjectID)
	if err == nil {
		var child *store.Thread
		if child, err = e.Spawn(main, "scheduled", x.Task, ""); err == nil {
			title := clip(x.Name+" · "+time.Now().Format("Jan 2 15:04"), 60)
			if ok, _ := e.st.SetTitleIf(child.ID, child.Title, plainTitle(title)); ok {
				if cur, err := e.st.Thread(child.ID); err == nil {
					e.Emit(cur.ProjectID, cur.ID, "thread", cur, false)
				}
			}
			e.Emit(main.ProjectID, main.ID, "schedule_ran", map[string]string{"schedule": x.Name, "child": child.ID}, false)
			_ = e.st.ScheduleRan(x.ID, time.Now().UnixMilli(), child.ID)
			return child, nil
		}
	}
	if err.Error() != x.LastError { // tried again until it starts; said once
		log.Printf("schedule %s (%s): %v", x.ID, x.Name, err)
		_ = e.st.ScheduleFailed(x.ID, err.Error())
	}
	e.scheduleRetry.Store(x.ID, time.Now().Add(5*time.Minute))
	return nil, err
}

// RunSchedules starts due schedules until ctx ends. A schedule that came due while the
// daemon was off runs once when it starts, not once per missed time.
func (e *Engine) RunSchedules(ctx context.Context) {
	tick := time.NewTicker(20 * time.Second)
	defer tick.Stop()
	for {
		xs, err := e.st.Schedules("")
		if err == nil {
			now := time.Now()
			for _, x := range xs {
				c, err := parseCron(x.Cron)
				if err != nil || !x.Enabled {
					continue
				}
				from := time.UnixMilli(max(x.LastRun, x.Created, x.Since))
				if v, ok := e.scheduleRetry.Load(x.ID); ok && now.Before(v.(time.Time)) {
					continue // a failed start is tried again every 5 minutes
				}
				if due := c.next(from); !due.IsZero() && !due.After(now) {
					_, _ = e.RunSchedule(x.ID)
				}
			}
		}
		select {
		case <-ctx.Done():
			return
		case <-tick.C:
		}
	}
}
