package store

import (
	"database/sql"
	"encoding/json"
	"errors"
	"time"
)

// ---------- budgets, model access, and who a turn runs for ----------

// A budget limits a month's spend for the whole server, a project or a person: a soft limit
// in USD warns, a hard limit in USD or tokens refuses the next model call (free self-hosted
// models cost $0, so only a token limit caps them). An admin can top a budget up for the
// rest of the month. A project's policy picks which models its chats may use, caps their
// reasoning effort, and can keep it to self-hosted models. A restricted model is picked
// only by a project's maintainers and admins.

const budgetsSchema = `
CREATE TABLE IF NOT EXISTS budgets(
  scope TEXT NOT NULL, target TEXT NOT NULL DEFAULT '', soft_usd REAL NOT NULL DEFAULT 0, hard_usd REAL NOT NULL DEFAULT 0,
  tokens INTEGER NOT NULL DEFAULT 0, topup_usd REAL NOT NULL DEFAULT 0, topup_month TEXT NOT NULL DEFAULT '',
  updated INTEGER NOT NULL, PRIMARY KEY(scope, target));
CREATE TABLE IF NOT EXISTS project_policy(
  project_id TEXT PRIMARY KEY, models TEXT NOT NULL DEFAULT '[]', effort_cap TEXT NOT NULL DEFAULT '',
  local_only INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS restricted_models(model_id TEXT PRIMARY KEY);
`

// Budget scopes.
const (
	ScopeServer  = "server"
	ScopeProject = "project"
	ScopeUser    = "user"
)

type Budget struct {
	Scope      string  `json:"scope"`
	Target     string  `json:"target"` // the project or user ("" for the server)
	SoftUSD    float64 `json:"soft_usd"`
	HardUSD    float64 `json:"hard_usd"`
	Tokens     int64   `json:"tokens"`
	TopupUSD   float64 `json:"topup_usd"`   // added to the hard limit for TopupMonth only
	TopupMonth string  `json:"topup_month"` // "2026-12"
	Updated    int64   `json:"updated"`
}

// Month is the budget month t falls in, in the server's time zone.
func Month(t time.Time) string { return t.Format("2006-01") }

// MonthStart is when month m began (ms).
func MonthStart(t time.Time) int64 {
	y, mo, _ := t.Date()
	return time.Date(y, mo, 1, 0, 0, 0, 0, t.Location()).UnixMilli()
}

// Hard is the hard limit in USD this month, top-up included (0: none).
func (b *Budget) Hard(month string) float64 {
	if b.HardUSD == 0 {
		return 0
	}
	if b.TopupMonth == month {
		return b.HardUSD + b.TopupUSD
	}
	return b.HardUSD
}

func validScope(scope, target string) error {
	switch {
	case scope == ScopeServer && target == "":
		return nil
	case (scope == ScopeProject || scope == ScopeUser) && target != "":
		return nil
	}
	return errors.New(`a budget is for the "server", or a "project" or "user" (with its id as target)`)
}

func (s *Store) Budgets() ([]Budget, error) {
	rows, err := s.db.Query(`SELECT scope,target,soft_usd,hard_usd,tokens,topup_usd,topup_month,updated FROM budgets ORDER BY scope, target`)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []Budget{}
	for rows.Next() {
		var b Budget
		if err := rows.Scan(&b.Scope, &b.Target, &b.SoftUSD, &b.HardUSD, &b.Tokens, &b.TopupUSD, &b.TopupMonth, &b.Updated); err != nil {
			return nil, err
		}
		out = append(out, b)
	}
	return out, rows.Err()
}

// Budget is one budget (nil when there's none).
func (s *Store) Budget(scope, target string) *Budget {
	b := Budget{Scope: scope, Target: target}
	err := s.db.QueryRow(`SELECT soft_usd,hard_usd,tokens,topup_usd,topup_month,updated FROM budgets WHERE scope=? AND target=?`, scope, target).
		Scan(&b.SoftUSD, &b.HardUSD, &b.Tokens, &b.TopupUSD, &b.TopupMonth, &b.Updated)
	if err != nil {
		return nil
	}
	return &b
}

// SetBudget sets a budget's limits (a top-up stays).
func (s *Store) SetBudget(b Budget) error {
	if err := validScope(b.Scope, b.Target); err != nil {
		return err
	}
	if b.SoftUSD < 0 || b.HardUSD < 0 || b.Tokens < 0 {
		return errors.New("limits can't be negative")
	}
	if b.HardUSD > 0 && b.SoftUSD > b.HardUSD {
		return errors.New("the soft limit is above the hard one")
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.Exec(`INSERT INTO budgets(scope,target,soft_usd,hard_usd,tokens,updated) VALUES(?,?,?,?,?,?)
		ON CONFLICT(scope,target) DO UPDATE SET soft_usd=excluded.soft_usd, hard_usd=excluded.hard_usd, tokens=excluded.tokens, updated=excluded.updated`,
		b.Scope, b.Target, b.SoftUSD, b.HardUSD, b.Tokens, now())
	return err
}

func (s *Store) DeleteBudget(scope, target string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.Exec(`DELETE FROM budgets WHERE scope=? AND target=?`, scope, target)
	return err
}

// TopUp raises a budget's hard limit by usd for the rest of month (top-ups in one month add
// up; a new month starts without).
func (s *Store) TopUp(scope, target string, usd float64, month string) error {
	if usd <= 0 {
		return errors.New("a top-up is a positive amount")
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.Exec(`UPDATE budgets SET topup_usd = CASE WHEN topup_month=? THEN topup_usd ELSE 0 END + ?, topup_month=?, updated=?
		WHERE scope=? AND target=? AND hard_usd>0`, month, usd, month, now(), scope, target)
	if err != nil {
		return err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		return errors.New("only a budget with a hard limit takes a top-up")
	}
	return nil
}

// Spent is what was spent in a scope since a time: USD and tokens (input, output and cache).
type Spent struct {
	USD    float64 `json:"usd"`
	Tokens int64   `json:"tokens"`
}

// SpentSince sums usage in a scope from since (ms) on.
func (s *Store) SpentSince(scope, target string, since int64) (Spent, error) {
	q := `SELECT COALESCE(SUM(cost),0), COALESCE(SUM(input+output+cached+cache_write),0) FROM usage WHERE ts>=?`
	args := []any{since}
	switch scope {
	case ScopeProject:
		q += ` AND project_id=?`
		args = append(args, target)
	case ScopeUser:
		q += ` AND user_id=?`
		args = append(args, target)
	}
	var sp Spent
	err := s.db.QueryRow(q, args...).Scan(&sp.USD, &sp.Tokens)
	return sp, err
}

// UsageReport sums usage from since to until (ms) per person, project and model, for
// chargeback.
type UsageLine struct {
	UserID    string  `json:"user_id"`
	UserName  string  `json:"user_name"`
	ProjectID string  `json:"project_id"`
	Project   string  `json:"project"`
	ModelID   string  `json:"model_id"`
	Requests  int64   `json:"requests"`
	Input     int64   `json:"input"`
	Output    int64   `json:"output"`
	Cached    int64   `json:"cached"`
	Cost      float64 `json:"cost"`
}

func (s *Store) UsageReport(since, until int64) ([]UsageLine, error) {
	rows, err := s.db.Query(`SELECT u.user_id, COALESCE(us.name,''), u.project_id, COALESCE(p.name,''), u.model_id,
		COUNT(*), SUM(u.input), SUM(u.output), SUM(u.cached), SUM(u.cost)
		FROM usage u LEFT JOIN users us ON us.id=u.user_id LEFT JOIN projects p ON p.id=u.project_id
		WHERE u.ts>=? AND u.ts<? GROUP BY u.user_id, u.project_id, u.model_id ORDER BY SUM(u.cost) DESC`, since, until)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []UsageLine{}
	for rows.Next() {
		var l UsageLine
		if err := rows.Scan(&l.UserID, &l.UserName, &l.ProjectID, &l.Project, &l.ModelID, &l.Requests, &l.Input, &l.Output, &l.Cached, &l.Cost); err != nil {
			return nil, err
		}
		out = append(out, l)
	}
	return out, rows.Err()
}

// ---------- model access ----------

type ProjectPolicy struct {
	Models    []string `json:"models"`     // the models its chats may use (empty: every enabled one)
	EffortCap string   `json:"effort_cap"` // the most effort a request may ask ("" no cap)
	LocalOnly bool     `json:"local_only"` // self-hosted models only
}

// Policy is a project's model policy (the zero policy when none is set).
func (s *Store) Policy(projectID string) ProjectPolicy {
	var p ProjectPolicy
	var models string
	var local int
	err := s.db.QueryRow(`SELECT models, effort_cap, local_only FROM project_policy WHERE project_id=?`, projectID).Scan(&models, &p.EffortCap, &local)
	if err == nil {
		_ = json.Unmarshal([]byte(models), &p.Models)
	}
	if p.Models == nil {
		p.Models = []string{}
	}
	p.LocalOnly = local == 1
	return p
}

func (s *Store) SetPolicy(projectID string, p ProjectPolicy) error {
	if p.Models == nil {
		p.Models = []string{}
	}
	b, _ := json.Marshal(p.Models)
	s.mu.Lock()
	defer s.mu.Unlock()
	var one int
	if err := s.db.QueryRow(`SELECT 1 FROM projects WHERE id=?`, projectID).Scan(&one); errors.Is(err, sql.ErrNoRows) {
		return ErrNotFound
	}
	_, err := s.db.Exec(`INSERT INTO project_policy(project_id,models,effort_cap,local_only) VALUES(?,?,?,?)
		ON CONFLICT(project_id) DO UPDATE SET models=excluded.models, effort_cap=excluded.effort_cap, local_only=excluded.local_only`,
		projectID, string(b), p.EffortCap, boolInt(p.LocalOnly))
	return err
}

func boolInt(b bool) int {
	if b {
		return 1
	}
	return 0
}

// Restricted says whether a model may be picked only by maintainers and admins.
func (s *Store) Restricted(modelID string) bool {
	var one int
	return s.db.QueryRow(`SELECT 1 FROM restricted_models WHERE model_id=?`, modelID).Scan(&one) == nil
}

// RestrictedModels lists the restricted models.
func (s *Store) RestrictedModels() ([]string, error) {
	rows, err := s.db.Query(`SELECT model_id FROM restricted_models ORDER BY model_id`)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []string{}
	for rows.Next() {
		var id string
		if err := rows.Scan(&id); err != nil {
			return nil, err
		}
		out = append(out, id)
	}
	return out, rows.Err()
}

func (s *Store) SetRestricted(modelID string, restricted bool) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	if !restricted {
		_, err := s.db.Exec(`DELETE FROM restricted_models WHERE model_id=?`, modelID)
		return err
	}
	var one int
	if err := s.db.QueryRow(`SELECT 1 FROM models WHERE id=?`, modelID).Scan(&one); errors.Is(err, sql.ErrNoRows) {
		return ErrNotFound
	}
	_, err := s.db.Exec(`INSERT OR IGNORE INTO restricted_models(model_id) VALUES(?)`, modelID)
	return err
}

// ---------- who a turn runs for ----------

// SetThreadActor records who started a chat's current turn: their role, budget and name
// apply to it (and to the helpers it starts).
func (s *Store) SetThreadActor(threadID, userID string) error {
	_, err := s.db.Exec(`UPDATE threads SET actor_id=? WHERE id=?`, userID, threadID)
	return err
}

// ThreadActor is who a chat's turn runs for: whoever last spoke in it, else whoever its
// parent chat runs for, else its automation's owner ("" for chats from before accounts).
func (s *Store) ThreadActor(threadID string) string {
	for range 8 { // (a chain of helpers is short; the bound keeps a bad row from looping)
		var actor, parent, automation string
		if s.db.QueryRow(`SELECT actor_id, parent_id, automation FROM threads WHERE id=?`, threadID).Scan(&actor, &parent, &automation) != nil {
			return ""
		}
		switch {
		case actor != "":
			return actor
		case parent != "":
			threadID = parent
		case automation != "":
			return s.AutomationOwner(automation)
		default:
			return ""
		}
	}
	return ""
}
