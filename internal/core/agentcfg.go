package core

import (
	"embed"
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"strings"

	"switchboard/internal/store"
)

//go:embed prompts/*.md
var promptFS embed.FS

func prompt(name string) string {
	b, err := promptFS.ReadFile("prompts/" + name + ".md")
	if err != nil {
		panic(err)
	}
	return string(b)
}

const maxMemoryPreamble = 12000 // bytes of MEMORY.md injected into every agent

// cfgDir holds files the host writes for a chat. It is never mounted writable into the
// container (the agent-writable home is), so host writes cannot be redirected by symlinks.
func (e *Engine) cfgDir(threadID string) string { return filepath.Join(e.threadDir(threadID), "cfg") }

// writeAgentConfig writes the per-chat OpenCode config and AGENTS.md (role prompt +
// memory preamble). They are bind-mounted read-only over ~/.config/opencode/ files.
// outputLimit is the room kept for a reply: a quarter of the context, at most 32k tokens.
func outputLimit(context int) int { return min(32768, context/4) }

// Working context: agents use their model's whole window and compact at compactAt of it.
// The coordinator's conversation is long-lived and it only plans and delegates, so its
// window is capped: every request carries the whole conversation (and, on a self-hosted
// model whose prompt cache another chat evicted, it's recomputed in full).
const (
	coordinatorContext = 64_000
	coordinatorOutput  = 8_192
	compactAt          = 85 // percent of the working context
)

func workingContext(t *store.Thread, window int) int {
	if leanChat(t) {
		return min(window, coordinatorContext)
	}
	return window
}

// compactReserve is what OpenCode keeps free of the working context: compaction starts at
// compactAt of it, or earlier when a reply's room (output) needs more (a small window).
func compactReserve(context, output int) int {
	return max(context*(100-compactAt)/100, output)
}

// chatPermissions: OpenCode's tools as the chat may use them. The coordinator has no checkout
// and delegates all work, so it neither runs commands nor edits files (when it did, their
// output filled its context for good).
func chatPermissions(t *store.Thread, perm string) map[string]string {
	if leanChat(t) {
		return map[string]string{"edit": "deny", "bash": "deny", "webfetch": "allow", "skill": "deny"}
	}
	return map[string]string{"edit": perm, "bash": perm, "webfetch": "allow", "skill": "deny"}
}

// writeAgentConfig writes a chat's agent config into its cfg dir on this machine.
func (e *Engine) writeAgentConfig(p *store.Project, t *store.Thread) error {
	files, err := e.agentFiles(p, t)
	if err != nil {
		return err
	}
	return writeConfigFiles(e.cfgDir(t.ID), files)
}

// writeConfigFiles writes cfg files, in place: file bind mounts pin the inode.
func writeConfigFiles(dir string, files map[string]string) error {
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return err
	}
	for name, content := range files {
		if strings.ContainsAny(name, "/\\") || name == "" || name[0] == '.' {
			return fmt.Errorf("bad config file name %q", name)
		}
		path := filepath.Join(dir, name)
		if name == "start.sh" && content == "" {
			_ = os.Remove(path)
			continue
		}
		mode := os.FileMode(0o644)
		if name == "start.sh" {
			mode = 0o755
		}
		if err := os.WriteFile(path, []byte(content), mode); err != nil {
			return err
		}
		if err := os.Chmod(path, mode); err != nil {
			return err
		}
	}
	return nil
}

// agentFiles is a chat's cfg dir: the agent's config, its instructions, and the project's
// start hook ("" when there is none).
func (e *Engine) agentFiles(p *store.Project, t *store.Thread) (map[string]string, error) {
	m, err := e.st.Model(t.ModelID)
	if err != nil {
		return nil, fmt.Errorf("chat %s has no usable model (%q): add a provider and pick a model", t.ID, t.ModelID)
	}
	models, _ := e.st.Models()
	ocModels := map[string]any{}
	chatContext, chatOutput := 0, 0 // the chat model's working context and reply room (compaction is set from them)
	for _, x := range models {
		if x.ProviderID != m.ProviderID {
			continue
		}
		entry := map[string]any{"name": x.Name, "tool_call": x.Caps.Tools == nil || *x.Caps.Tools}
		if x.Caps.Reason != nil && *x.Caps.Reason {
			entry["reasoning"] = true
		}
		// OpenCode passes images (the user's attachments, files it reads) only to models
		// whose input says so.
		if x.Caps.Vision != nil && *x.Caps.Vision {
			entry["attachment"] = true
			entry["modalities"] = map[string][]string{"input": {"text", "image"}, "output": {"text"}}
		}
		// Always a limit: OpenCode compacts the conversation only when it knows one (it
		// starts when context + the reply's room would pass it).
		ctx, _ := x.Caps.ContextLimit()
		limit := map[string]int{"context": ctx, "output": outputLimit(ctx)}
		if x.Name == m.Name { // the chat's model: compaction at compactAt of its working context
			ctx = workingContext(t, ctx)
			out := outputLimit(ctx)
			if leanChat(t) {
				out = min(out, coordinatorOutput) // (its replies are short: more room for the conversation)
			}
			// (with an input limit, OpenCode compacts at input - compaction.reserved)
			limit = map[string]int{"context": ctx, "input": ctx, "output": out}
			chatContext, chatOutput = ctx, out
		}
		entry["limit"] = limit
		ocModels[x.Name] = entry
	}
	pv, err := e.st.Provider(m.ProviderID)
	if err != nil {
		return nil, fmt.Errorf("chat %s: the model's provider was removed", t.ID)
	}
	k := kindOf(pv)
	// Auto: free inside the container (the container is the sandbox). Ask: commands and edits
	// wait for the user (askPermission); fetching follows the network policy either way.
	perm := "allow"
	if p.Permission == "ask" {
		perm = "ask"
	}
	cfg := map[string]any{
		"$schema": "https://opencode.ai/config.json",
		"provider": map[string]any{
			"sb": map[string]any{
				// the gateway (socket-forwarded to 127.0.0.1:4000) swaps in the real key
				"npm":  k.npm,
				"name": "Switchboard",
				// includeUsage: compatible servers then report tokens in streams (the gateway meters them)
				"options": map[string]any{"baseURL": "http://127.0.0.1:4000" + k.prefix, "apiKey": "switchboard", "includeUsage": true},
				"models":  ocModels,
			},
		},
		"model":              "sb/" + m.Name,
		"small_model":        "sb/" + m.Name,
		"disabled_providers": []string{"opencode"},
		"autoupdate":         false,
		"share":              "disabled",
		// skill: OpenCode's own skills come from files an agent can write (the workspace, its
		// home); Switchboard's skill tool serves the project's instead
		"permission": chatPermissions(t, perm),
		// summarise the conversation as it fills the context (at compactAt of it); old tool output
		// is pruned first
		"compaction": map[string]any{"auto": true, "prune": true, "reserved": compactReserve(chatContext, chatOutput)},
		// messages that arrive mid-turn are handed over after each tool call
		"plugin": []string{"/sb/runner/opencode-plugin.ts"},
		// how long a Switchboard tool may take (ms): longer than the longest wait_for_messages
		"experimental": map[string]any{"mcp_timeout": mcpRequestTimeout.Milliseconds()},
		// no session titles from OpenCode: Switchboard names chats itself, and on a self-hosted
		// model each one would be a request that evicts the chat's cached prompt
		"agent": map[string]any{"title": map[string]bool{"disable": true}},
	}
	if perm == "ask" { // formatters and language servers run the repositories' programs unasked
		cfg["formatter"], cfg["lsp"] = false, false
	}
	b, _ := json.MarshalIndent(cfg, "", "  ")
	hook := ""
	if strings.TrimSpace(p.StartHook) != "" && !leanChat(t) { // (it sets up the project's image)
		hook = "#!/usr/bin/env bash\nset -euo pipefail\n" + p.StartHook + "\n"
	}
	return map[string]string{"opencode.json": string(b), "AGENTS.md": e.renderPreamble(p, t, m), "start.sh": hook}, nil
}

func (e *Engine) renderPreamble(p *store.Project, t *store.Thread, m *store.Model) string {
	role := map[string]string{"orchestrator": "the orchestrator", "sub": "a helper agent", "chat": "an assistant"}[t.Kind]
	if t.Role != "" && t.Kind == "sub" {
		role = "a helper agent (" + t.Role + ")"
	}
	lean, workspace := leanChat(t), "workspace"
	if lean {
		workspace = "workspace-lean"
	}
	var repos []string
	for _, r := range ProjectRepos(p) {
		if lean {
			repos = append(repos, e.repoWithBranch(p, r))
		} else {
			repos = append(repos, "`/work/"+r.Name+"`")
		}
	}
	start := "your parent's latest committed work"
	if t.ParentID != "" && e.parentBranch(t) == mainBranch {
		start = "the project's base, `origin/sb/main`: the work accepted so far. For newer work from the real remote, `git merge upstream/<default-branch>` (fetched every turn); another helper's work is on its branch, to merge when your task says so: `git fetch origin && git merge origin/sb/<id>`"
		var viaPR []string
		for _, r := range ProjectRepos(p) {
			if e.prBased(t, r) {
				viaPR = append(viaPR, r.Name)
			}
		}
		if len(viaPR) > 0 {
			start = "the latest commit of the repository's default branch (`upstream/HEAD`, as it was when you started) for " + strings.Join(viaPR, ", ") +
				": your work there goes out as a pull request into it, holding only your changes. " +
				"Another helper's work is on its branch, to merge only when your task says so: `git fetch origin && git merge origin/sb/<id>`. " +
				"(Repositories without a GitHub or GitLab connection start from the project's base, `origin/sb/main`.)"
		}
	}
	network := map[string]string{
		"open":       "public internet through Switchboard's proxy (HTTP_PROXY is set). Local network and tailnet addresses are blocked.",
		"restricted": "restricted to an allowlist (" + strings.Join(p.Allow, ", ") + "). Other hosts are refused by the proxy; if you need one, ask the user to add it.",
		"none":       "none. This project has no network access.",
	}[p.Network]
	vision := "- You cannot see images; if a user or tool gives you one, work from its file path and say so."
	if m.Caps.Vision != nil && *m.Caps.Vision {
		vision = "- You can see images the user shares."
	}
	mem, _ := e.MemoryRead(p.ID, "MEMORY.md")
	if len(mem) > maxMemoryPreamble {
		mem = mem[:maxMemoryPreamble] + "\n…(truncated; use memory_read for the rest)"
	}
	if files, err := e.MemoryList(p.ID); err == nil {
		var notes []string
		for _, f := range files {
			if f == "MEMORY.md" {
				continue
			}
			first := ""
			if b, err := os.ReadFile(filepath.Join(e.memoryDir(p.ID), f)); err == nil {
				for _, l := range strings.Split(string(b), "\n") {
					if l = strings.TrimSpace(strings.TrimLeft(l, "# ")); l != "" {
						first = l
						break
					}
				}
			}
			notes = append(notes, "- `"+f+"` — "+first)
		}
		if len(notes) > 0 {
			if len(notes) > 60 {
				notes = append(notes[:60], "- …(use memory_list)")
			}
			mem += "\n\nOther memory files (read with memory_read when relevant):\n" + strings.Join(notes, "\n")
		}
	}
	todos := ""
	if raw, err := e.st.Todos(t.ID); err == nil && len(raw) > 2 {
		todos = "## Your open todos\n\n" + string(raw)
	}
	r := strings.NewReplacer(
		"{{ROLE}}", role, "{{PROJECT}}", p.Name, "{{REPOS}}", strings.Join(repos, ", "),
		"{{BRANCH}}", t.Branch, "{{NETWORK}}", network, "{{VISION}}", vision,
		"{{MEMORY}}", strings.TrimSpace(mem), "{{OPEN_TODOS}}", todos, "{{SKILLS}}", e.skillIndex(p.ID),
		"{{MAX_ACTIVE}}", fmt.Sprint(e.cfg.MaxActive), "{{PARENT}}", t.ParentID, "{{ROLE_NAME}}", t.Role,
		"{{START}}", start, "{{MCP}}", e.mcpPreamble(p),
	)
	kind := t.Kind
	if kind == "" {
		kind = "chat"
	}
	if kind == "sub" {
		kind = "subagent"
	}
	common := strings.Replace(prompt("common"), "{{WORKSPACE}}\n", prompt(workspace), 1) // (before r: it has placeholders)
	out := r.Replace(common + "\n" + prompt(kind))
	for _, d := range e.toolsFor(t) { // an agent that can start helpers knows what it can give them
		if d.Name == "spawn_agent" {
			out = strings.TrimRight(out, "\n") + e.helperModelsSection(t.ModelID) + "\n"
		}
	}
	out = strings.TrimRight(out, "\n") + e.advisorSection(t) + "\n" // (only when it has one)
	// what changes as the project goes (skills, connected tools, memory, open todos) comes
	// last: a change there leaves the rest of the prompt, and its cache, as it was
	out = strings.TrimRight(out, "\n") + "\n\n" + strings.TrimSpace(r.Replace(prompt("context"))) + "\n"
	if e.isTidy(t) {                                                // a memory tidy's role (memtidy.go)
		out += "\n" + tidyInstructions()
	}
	return out
}

// repoWithBranch names a repository with its default branch, as the project gives it or the
// host-only upstream copy has it (never the agent-writable mirror). A new project's may not
// be known yet.
func (e *Engine) repoWithBranch(p *store.Project, r store.Repo) string {
	b, up := r.Branch, e.upstreamPath(p.ID, r.Name)
	if b == "" && r.URL != "" && exists(filepath.Join(up, "HEAD")) {
		b = defaultBranch(up)
	}
	if !branchNameRe.MatchString(b) {
		return "`" + r.Name + "`"
	}
	return "`" + r.Name + "` (default branch `" + b + "`)"
}
