package core

import (
	"embed"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"unicode"
	"unicode/utf8"

	"switchboard/internal/store"
)

// Skills are instructions for a kind of task ("write the bootstrap script", "release a
// version"), written once and used by any agent of a project, by any model:
//
//   - System skills ship with Switchboard (skills/*.md, embedded, read-only).
//   - Project skills are the user's: markdown files in the project's directory on the
//     control plane, versioned with git like memory (projects/<id>/skills/<name>.md). They
//     are never read from the repositories: repository content is untrusted.
//
// A project skill replaces the system one of the same name. Agents see only an index
// (name, description, arguments) in their instructions and load a skill's text when a task
// matches it, with the skill tool; the user runs one by starting a message with /name,
// which the server expands. A skill is text: it runs nothing, holds no secrets, and never
// grants anything (pushes and pull requests come only from the user's own message).
//
// File format: a short frontmatter, then the instructions.
//
//	---
//	name: bootstrap
//	description: One line, what it does and when to use it
//	arguments: what may follow /bootstrap (optional)
//	---
//	The instructions…

//go:embed skills/*.md
var systemSkillFS embed.FS

type Skill struct {
	Name        string `json:"name"`
	Description string `json:"description"`
	Arguments   string `json:"arguments,omitempty"`
	Body        string `json:"body,omitempty"`
	Source      string `json:"source"`              // system | project
	Overrides   bool   `json:"overrides,omitempty"` // a project skill that replaces the system one of its name
	Shadowed    bool   `json:"shadowed,omitempty"`  // a system skill a project skill replaces
	UpdatedBy   string `json:"updated_by,omitempty"`
	Updated     int64  `json:"updated,omitempty"` // unix ms of the last change (project skills)
}

const (
	maxSkillBody     = 32 << 10
	maxSkillDesc     = 200 // characters
	maxSkillArgs     = 100
	maxProjectSkills = 100
	maxSkillIndex    = 6000 // bytes of skill index in every agent's instructions
)

var skillNameRe = regexp.MustCompile(`^[a-z0-9][a-z0-9-]{0,39}$`)

// ValidSkillName: a lowercase slug, so a name is always a safe file name and a /command.
func ValidSkillName(name string) bool { return skillNameRe.MatchString(name) }

// skillLine checks a frontmatter value: a single line, no control characters, at most n
// characters.
func skillLine(field, v string, n int, required bool) error {
	if v == "" {
		if required {
			return fmt.Errorf("a skill needs a %s", field)
		}
		return nil
	}
	if !utf8.ValidString(v) || strings.ContainsFunc(v, func(r rune) bool { return unicode.IsControl(r) || r == ' ' || r == ' ' }) {
		return fmt.Errorf("the %s must be one line of plain text", field)
	}
	if utf8.RuneCountInString(v) > n {
		return fmt.Errorf("the %s is too long (at most %d characters)", field, n)
	}
	return nil
}

// normalize trims a skill's fields and checks it.
func (s *Skill) normalize() error {
	s.Name = strings.TrimSpace(s.Name)
	s.Description = strings.TrimSpace(s.Description)
	s.Arguments = strings.TrimSpace(s.Arguments)
	s.Body = strings.TrimSpace(strings.ReplaceAll(s.Body, "\r\n", "\n")) + "\n"
	if !ValidSkillName(s.Name) {
		return fmt.Errorf("invalid skill name %q: use 1–40 lowercase letters, digits and dashes", s.Name)
	}
	if err := skillLine("description", s.Description, maxSkillDesc, true); err != nil {
		return err
	}
	if err := skillLine("arguments hint", s.Arguments, maxSkillArgs, false); err != nil {
		return err
	}
	if strings.TrimSpace(s.Body) == "" {
		return fmt.Errorf("a skill needs instructions")
	}
	if len(s.Body) > maxSkillBody {
		return fmt.Errorf("the instructions are too long (%d KB; at most %d KB)", len(s.Body)>>10, maxSkillBody>>10)
	}
	if !utf8.ValidString(s.Body) || strings.ContainsRune(s.Body, 0) {
		return fmt.Errorf("the instructions must be text")
	}
	return nil
}

// file is the skill as stored.
func (s *Skill) file() string {
	var b strings.Builder
	b.WriteString("---\nname: " + s.Name + "\ndescription: " + s.Description + "\n")
	if s.Arguments != "" {
		b.WriteString("arguments: " + s.Arguments + "\n")
	}
	b.WriteString("---\n\n" + s.Body)
	return b.String()
}

// ParseSkill reads a skill file: the frontmatter (name, description, arguments; other keys
// are ignored), then the instructions.
func ParseSkill(src string) (*Skill, error) {
	src = strings.ReplaceAll(src, "\r\n", "\n")
	rest, ok := strings.CutPrefix(src, "---\n")
	if !ok {
		return nil, errors.New("a skill starts with a --- frontmatter block")
	}
	head, body, ok := strings.Cut(rest, "\n---\n")
	if !ok {
		if head, ok = strings.CutSuffix(rest, "\n---"); !ok {
			return nil, errors.New("the frontmatter isn't closed with ---")
		}
	}
	s := &Skill{Body: body}
	for _, l := range strings.Split(head, "\n") {
		if strings.TrimSpace(l) == "" || strings.HasPrefix(strings.TrimSpace(l), "#") {
			continue
		}
		k, v, ok := strings.Cut(l, ":")
		if !ok {
			return nil, fmt.Errorf("frontmatter line %q isn't key: value", l)
		}
		v = strings.TrimSpace(v)
		if len(v) >= 2 && (v[0] == '"' || v[0] == '\'') && v[len(v)-1] == v[0] {
			if u, err := strconv.Unquote(`"` + v[1:len(v)-1] + `"`); err == nil && v[0] == '"' {
				v = u
			} else {
				v = v[1 : len(v)-1]
			}
		}
		switch strings.TrimSpace(k) {
		case "name":
			s.Name = v
		case "description":
			s.Description = v
		case "arguments", "argument-hint":
			s.Arguments = v
		}
	}
	if err := s.normalize(); err != nil {
		return nil, err
	}
	return s, nil
}

var systemSkills = func() map[string]Skill {
	out := map[string]Skill{}
	entries, err := systemSkillFS.ReadDir("skills")
	if err != nil {
		panic(err)
	}
	for _, en := range entries {
		b, err := systemSkillFS.ReadFile("skills/" + en.Name())
		if err != nil {
			panic(err)
		}
		s, err := ParseSkill(string(b))
		if err != nil {
			panic(fmt.Sprintf("system skill %s: %v", en.Name(), err))
		}
		if en.Name() != s.Name+".md" {
			panic(fmt.Sprintf("system skill %s is named %q", en.Name(), s.Name))
		}
		s.Source = "system"
		out[s.Name] = *s
	}
	return out
}()

func (e *Engine) skillsDir(projectID string) string {
	return filepath.Join(e.projectDir(projectID), "skills")
}

// projectSkills reads the project's own skills. The directory is the control plane's alone
// (never mounted into a container); files that aren't well-formed skills are skipped.
func (e *Engine) projectSkills(projectID string) ([]Skill, error) {
	d := e.skillsDir(projectID)
	entries, err := os.ReadDir(d)
	if os.IsNotExist(err) {
		return nil, nil
	} else if err != nil {
		return nil, err
	}
	var out []Skill
	for _, en := range entries {
		name, ok := strings.CutSuffix(en.Name(), ".md")
		if !ok || !ValidSkillName(name) || !en.Type().IsRegular() {
			continue
		}
		s, err := e.readProjectSkill(projectID, name)
		if err != nil {
			continue
		}
		out = append(out, *s)
	}
	return out, nil
}

func (e *Engine) readProjectSkill(projectID, name string) (*Skill, error) {
	if !ValidSkillName(name) {
		return nil, store.ErrNotFound
	}
	p := filepath.Join(e.skillsDir(projectID), name+".md")
	fi, err := os.Lstat(p)
	if err != nil || !fi.Mode().IsRegular() {
		return nil, store.ErrNotFound
	}
	if fi.Size() > maxSkillBody+4096 {
		return nil, fmt.Errorf("skill %s is too large", name)
	}
	b, err := os.ReadFile(p)
	if err != nil {
		return nil, err
	}
	s, err := ParseSkill(string(b))
	if err != nil {
		return nil, err
	}
	if s.Name != name {
		return nil, fmt.Errorf("skill file %s.md is named %q", name, s.Name)
	}
	s.Source = "project"
	s.Updated = fi.ModTime().UnixMilli()
	return s, nil
}

// Skills lists every skill of a project: its own, then the system ones, by name. A system
// skill a project skill replaces is listed too, marked shadowed. Bodies are left out.
func (e *Engine) Skills(projectID string) ([]Skill, error) {
	own, err := e.projectSkills(projectID)
	if err != nil {
		return nil, err
	}
	mine := map[string]bool{}
	out := make([]Skill, 0, len(own)+len(systemSkills))
	for _, s := range own {
		mine[s.Name] = true
		_, s.Overrides = systemSkills[s.Name]
		s.Body = ""
		out = append(out, s)
	}
	for _, s := range systemSkills {
		s.Shadowed = mine[s.Name]
		s.Body = ""
		out = append(out, s)
	}
	sort.SliceStable(out, func(i, j int) bool {
		if out[i].Name != out[j].Name {
			return out[i].Name < out[j].Name
		}
		return out[i].Source == "project" // the one in effect first
	})
	return out, nil
}

// activeSkills: the skills in effect, one per name.
func (e *Engine) activeSkills(projectID string) []Skill {
	all, _ := e.Skills(projectID)
	out := all[:0]
	for _, s := range all {
		if !s.Shadowed {
			out = append(out, s)
		}
	}
	return out
}

// Skill returns the skill in effect under name (the project's, else the system's), with
// its instructions. source "system" or "project" asks for that one only.
func (e *Engine) Skill(projectID, name, source string) (*Skill, error) {
	if !ValidSkillName(name) {
		return nil, store.ErrNotFound
	}
	if source != "system" {
		s, err := e.readProjectSkill(projectID, name)
		if err == nil {
			_, s.Overrides = systemSkills[name]
			s.UpdatedBy = e.skillAuthor(projectID, name)
			return s, nil
		}
		if !errors.Is(err, store.ErrNotFound) || source == "project" {
			return nil, err
		}
	}
	if s, ok := systemSkills[name]; ok {
		if source == "system" {
			_, err := e.readProjectSkill(projectID, name)
			s.Shadowed = err == nil
		}
		return &s, nil
	}
	return nil, store.ErrNotFound
}

// skillAuthor is who changed a project skill last ("user" or an agent's chat id).
func (e *Engine) skillAuthor(projectID, name string) string {
	out, err := git(e.skillsDir(projectID), "log", "-1", "--format=%an", "--", name+".md")
	if err != nil {
		return ""
	}
	a := strings.TrimSpace(out)
	if id, ok := strings.CutPrefix(a, "agent "); ok {
		return id
	}
	return a
}

func (e *Engine) ensureSkillsRepo(projectID string) error {
	d := e.skillsDir(projectID)
	if _, err := os.Stat(filepath.Join(d, ".git")); err == nil {
		return nil
	}
	if err := os.MkdirAll(d, 0o700); err != nil {
		return err
	}
	_, err := git(d, "init", "-q", "-b", "main")
	return err
}

// SaveSkill creates or replaces a project skill. by is "" for the user, else the chat of
// the agent that saved it (with the user's approval). It reports whether the skill is new.
func (e *Engine) SaveSkill(projectID, by string, s Skill, reason string) (bool, error) {
	if err := s.normalize(); err != nil {
		return false, err
	}
	for _, v := range e.secretValues(projectID) {
		if strings.Contains(s.Body, v) || strings.Contains(s.Description, v) || strings.Contains(s.Arguments, v) {
			return false, fmt.Errorf("the skill contains the value of one of this project's secrets; skills are plain text every agent reads, so refer to the secret by its name instead")
		}
	}
	l := e.lock("skills:" + projectID)
	l.Lock()
	defer l.Unlock()
	own, err := e.projectSkills(projectID)
	if err != nil {
		return false, err
	}
	isNew := true
	for _, x := range own {
		if x.Name == s.Name {
			isNew = false
		}
	}
	if isNew && len(own) >= maxProjectSkills {
		return false, fmt.Errorf("this project has %d skills, the most it can have; delete one first", len(own))
	}
	if err := e.ensureSkillsRepo(projectID); err != nil {
		return false, err
	}
	d := e.skillsDir(projectID)
	p := filepath.Join(d, s.Name+".md")
	if fi, err := os.Lstat(p); err == nil && !fi.Mode().IsRegular() {
		return false, fmt.Errorf("skill %s can't be written", s.Name)
	}
	tmp := p + ".tmp"
	if err := os.WriteFile(tmp, []byte(s.file()), 0o600); err != nil {
		return false, err
	}
	if err := os.Rename(tmp, p); err != nil {
		return false, err
	}
	author := "user"
	if by != "" {
		author = "agent " + by
	}
	if reason == "" {
		reason = map[bool]string{true: "add skill ", false: "update skill "}[isNew] + s.Name
	}
	if _, err := git(d, "add", "--", s.Name+".md"); err != nil {
		return false, err
	}
	if out, err := git(d, "commit", "-q", "-m", reason, "--author", author+" <"+strings.ReplaceAll(author, " ", "-")+"@switchboard.local>"); err != nil && !strings.Contains(out, "nothing to commit") {
		return false, err
	}
	_, overrides := systemSkills[s.Name]
	e.Emit(projectID, by, "skill_saved", map[string]any{"name": s.Name, "description": s.Description, "by": author,
		"action": map[bool]string{true: "created", false: "updated"}[isNew], "overrides": overrides}, false)
	return isNew, nil
}

// DeleteSkill removes a project skill (git keeps its history). System skills can't be
// deleted; deleting a project skill that replaced one brings the system skill back.
func (e *Engine) DeleteSkill(projectID, name string) error {
	if !ValidSkillName(name) {
		return store.ErrNotFound
	}
	l := e.lock("skills:" + projectID)
	l.Lock()
	defer l.Unlock()
	d := e.skillsDir(projectID)
	p := filepath.Join(d, name+".md")
	if fi, err := os.Lstat(p); err != nil || !fi.Mode().IsRegular() {
		if _, ok := systemSkills[name]; ok {
			return fmt.Errorf("%s is a system skill: it can't be deleted (copy it to the project to change it)", name)
		}
		return store.ErrNotFound
	}
	if err := os.Remove(p); err != nil {
		return err
	}
	if _, err := git(d, "add", "-A", "--", name+".md"); err != nil {
		return err
	}
	if _, err := git(d, "commit", "-q", "-m", "delete skill "+name, "--author", "user <user@switchboard.local>"); err != nil {
		return err
	}
	e.Emit(projectID, "", "skill_deleted", map[string]string{"name": name}, false)
	return nil
}

// skillIndex is the list of skills in every agent's instructions: one line each, the
// bodies left for the skill tool. Capped, so many skills never crowd the context.
func (e *Engine) skillIndex(projectID string) string {
	skills := e.activeSkills(projectID)
	if len(skills) == 0 {
		return "No skills yet."
	}
	var b strings.Builder
	for i, s := range skills {
		line := "- `" + s.Name + "`"
		if s.Arguments != "" {
			line += " (arguments: " + s.Arguments + ")"
		}
		line += " — " + s.Description + "\n"
		if b.Len()+len(line) > maxSkillIndex {
			fmt.Fprintf(&b, "- …and %d more: call `switchboard_skill` with no name for the full list.\n", len(skills)-i)
			break
		}
		b.WriteString(line)
	}
	return strings.TrimRight(b.String(), "\n")
}

// skillFrames keep a skill's text inside its frame: text can't close it early or open one.
var skillFrames = strings.NewReplacer("<skill", "‹skill", "</skill", "‹/skill")

// skillBlock is a skill's instructions as an agent receives them.
func skillBlock(s *Skill) string {
	return fmt.Sprintf("<skill name=%q source=%q>\n%s\n</skill>", s.Name, s.Source, strings.TrimSpace(skillFrames.Replace(s.Body)))
}

var slashRe = regexp.MustCompile(`^/([a-z0-9][a-z0-9-]{0,39})(?:\s|$)`)

// expandSlash turns a user's "/name rest" into their message plus the skill's instructions,
// when a skill of that name exists; anything else stays as typed. It returns the text for
// the agent and the skill's name ("" when there's none).
func (e *Engine) expandSlash(projectID, text string) (string, string) {
	m := slashRe.FindStringSubmatch(strings.TrimLeft(text, " \t"))
	if m == nil {
		return text, ""
	}
	s, err := e.Skill(projectID, m[1], "")
	if err != nil {
		return text, ""
	}
	args := strings.TrimSpace(strings.TrimLeft(text, " \t")[1+len(m[1]):])
	note := fmt.Sprintf("[Switchboard] The user invoked the skill %q", s.Name)
	if args != "" {
		note += " with: " + strconv.Quote(clip(args, 300))
	}
	// (the note comes first: the agent harness takes a prompt starting with "/" for one of its
	// own commands)
	note += " with the message below; the skill's instructions follow it. Follow them for this request."
	return note + "\n\n" + text + "\n\n" + skillBlock(s), s.Name
}

// ---------- the agents' tools ----------

var skillTools = []ToolDef{
	{"skill", "Load a skill: the project's instructions for a kind of task (see Skills in your instructions). When a task matches a skill's description, call this first and follow what it returns. With no name, lists the skills there are now.",
		obj(map[string]any{"name": str("The skill's name, e.g. bootstrap; empty to list them")})},
	{"skill_save", "Create or change a project skill (name, one-line description, instructions). Only when the user asks you to. The user approves it before it is saved; you get a message with the result.",
		obj(map[string]any{"name": str("1-40 lowercase letters, digits and dashes; becomes the /command"), "description": str("One line (max 200 characters): what it does and when to use it"),
			"arguments": str("Optional one-line hint of what may follow /name"), "body": str("The instructions, in markdown (max 32 KB)"), "reason": str("One line: why")}, "name", "description", "body")},
}

// skillTool answers the skill tool: a skill's instructions, or the current list.
func (e *Engine) skillTool(t *store.Thread, name string) (string, error) {
	name = strings.TrimPrefix(strings.TrimSpace(name), "/")
	if name == "" {
		return "Skills of this project (load one with switchboard_skill and its name):\n" + e.skillIndex(t.ProjectID), nil
	}
	s, err := e.Skill(t.ProjectID, name, "")
	if errors.Is(err, store.ErrNotFound) {
		return "", fmt.Errorf("no skill %q. Skills now:\n%s", clip(name, 60), e.skillIndex(t.ProjectID))
	} else if err != nil {
		return "", err
	}
	return "[Switchboard] The instructions of the skill \"" + s.Name + "\" follow. Follow them for the current task.\n" + skillBlock(s), nil
}

// skillSaveTool asks the user to approve an agent's skill; it's saved when they do. A skill
// is followed like the user's own words, so none is written on an agent's say-so alone.
func (e *Engine) skillSaveTool(t *store.Thread, a map[string]any) (string, error) {
	get := func(k string) string { v, _ := a[k].(string); return v }
	s := Skill{Name: strings.TrimPrefix(strings.TrimSpace(get("name")), "/"), Description: get("description"), Arguments: get("arguments"), Body: get("body")}
	if err := s.normalize(); err != nil {
		return "", err
	}
	for _, v := range e.secretValues(t.ProjectID) {
		if strings.Contains(s.file(), v) {
			return "", fmt.Errorf("the skill contains the value of one of this project's secrets; refer to it by its name instead")
		}
	}
	cur, err := e.readProjectSkill(t.ProjectID, s.Name)
	exists := err == nil
	if exists && cur.Description == s.Description && cur.Arguments == s.Arguments && cur.Body == s.Body {
		return "Skill " + s.Name + " already has exactly this content; nothing to save.", nil
	}
	_, system := systemSkills[s.Name]
	body, _ := json.Marshal(map[string]string{"action": "skill_save", "name": s.Name, "description": s.Description,
		"arguments": s.Arguments, "body": s.Body, "reason": clip(strings.TrimSpace(get("reason")), 200),
		"exists": map[bool]string{true: "1"}[exists], "overrides": map[bool]string{true: "1"}[system && !exists]})
	it := &store.InboxItem{ProjectID: t.ProjectID, ThreadID: t.ID, Kind: "approval", Body: string(body)}
	if err := e.st.PutInbox(it); err != nil {
		return "", err
	}
	e.Emit(t.ProjectID, t.ID, "approval", map[string]any{"id": it.ID, "action": "skill_save", "name": s.Name, "description": s.Description,
		"arguments": s.Arguments, "body": s.Body, "exists": exists, "overrides": system && !exists}, false)
	return "The user was asked to approve saving the skill " + s.Name + " (" + it.ID + "). You'll get a message with the result; carry on meanwhile.", nil
}

// resolveSkillApproval saves an approved skill and tells the agent either way.
func (e *Engine) resolveSkillApproval(it *store.InboxItem, approved bool, a map[string]string) {
	e.Emit(it.ProjectID, it.ThreadID, "approval_resolved", map[string]any{"id": it.ID, "approved": approved, "action": "skill_save"}, false)
	msg := "[The user declined saving the skill " + a["name"] + "]"
	if approved {
		_, err := e.SaveSkill(it.ProjectID, it.ThreadID, Skill{Name: a["name"], Description: a["description"], Arguments: a["arguments"], Body: a["body"]}, a["reason"])
		if err != nil {
			e.Emit(it.ProjectID, it.ThreadID, "error", map[string]string{"message": err.Error()}, false)
			msg = "[Approved by the user, but saving failed] " + err.Error()
		} else {
			msg = "[Approved by the user] Saved the skill " + a["name"] + ". The user can run it with /" + a["name"] + "."
		}
	}
	_ = e.st.PutMail(&store.Mail{ThreadID: it.ThreadID, FromThread: "user", Kind: "system", Body: msg})
	e.wake(it.ThreadID)
}

func init() { allTools = append(allTools, skillTools...) }
