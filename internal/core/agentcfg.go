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

func (e *Engine) writeAgentConfig(p *store.Project, t *store.Thread) error {
	cfgDir := e.cfgDir(t.ID)
	if err := os.MkdirAll(cfgDir, 0o700); err != nil {
		return err
	}
	m, err := e.st.Model(t.ModelID)
	if err != nil {
		return fmt.Errorf("chat %s has no usable model (%q): add a provider and pick a model", t.ID, t.ModelID)
	}
	models, _ := e.st.Models()
	ocModels := map[string]any{}
	for _, x := range models {
		if x.ProviderID != m.ProviderID {
			continue
		}
		entry := map[string]any{"name": x.Name, "tool_call": x.Caps.Tools == nil || *x.Caps.Tools}
		if x.Caps.Reason != nil && *x.Caps.Reason {
			entry["reasoning"] = true
		}
		// Always a limit: OpenCode compacts the conversation only when it knows one (it
		// starts when context + the reply's room would pass it).
		ctx, _ := x.Caps.ContextLimit()
		entry["limit"] = map[string]int{"context": ctx, "output": outputLimit(ctx)}
		ocModels[x.Name] = entry
	}
	pv, err := e.st.Provider(m.ProviderID)
	if err != nil {
		return fmt.Errorf("chat %s: the model's provider was removed", t.ID)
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
		"permission":         map[string]string{"edit": perm, "bash": perm, "webfetch": "allow"},
		// summarise the conversation as it fills the context; old tool output is pruned first
		"compaction": map[string]bool{"auto": true, "prune": true},
	}
	b, _ := json.MarshalIndent(cfg, "", "  ")
	// Rewrite in place (not rename): file bind mounts pin the inode.
	if err := os.WriteFile(filepath.Join(cfgDir, "opencode.json"), b, 0o644); err != nil {
		return err
	}
	return os.WriteFile(filepath.Join(cfgDir, "AGENTS.md"), []byte(e.renderPreamble(p, t, m)), 0o644)
}

func (e *Engine) renderPreamble(p *store.Project, t *store.Thread, m *store.Model) string {
	role := map[string]string{"orchestrator": "the orchestrator", "sub": "a helper agent", "chat": "an assistant"}[t.Kind]
	if t.Role != "" && t.Kind == "sub" {
		role = "a helper agent (" + t.Role + ")"
	}
	var repos []string
	for _, r := range ProjectRepos(p) {
		repos = append(repos, "`/work/"+r.Name+"`")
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
		"{{MEMORY}}", strings.TrimSpace(mem), "{{OPEN_TODOS}}", todos,
		"{{MAX_ACTIVE}}", fmt.Sprint(e.cfg.MaxActive), "{{PARENT}}", t.ParentID, "{{ROLE_NAME}}", t.Role,
	)
	kind := t.Kind
	if kind == "" {
		kind = "chat"
	}
	if kind == "sub" {
		kind = "subagent"
	}
	return r.Replace(prompt("common") + "\n" + prompt(kind))
}
