package core

import (
	"context"
	"encoding/json"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"

	"switchboard/internal/store"
)

// leanProject: a project with a remote repository, a bootstrap, a start hook and secrets of
// every scope, its orchestrator, a helper of it and a helper of that helper.
func leanProject(t *testing.T) (e *Engine, p *store.Project, orch, helper, sub *store.Thread) {
	t.Helper()
	e = newTestEngine(t)
	orch = chatOn(t, e, KindCompatible, "http://127.0.0.1:1/v1", "")
	p, _ = e.st.Project(orch.ProjectID)
	p.Repos = []store.Repo{{Name: "api", URL: "https://example.invalid/me/api.git", Branch: "trunk"}}
	p.Bootstrap, p.StartHook = "apt-get install -y golang-go", "echo started"
	if err := e.st.UpdateProject(p); err != nil {
		t.Fatal(err)
	}
	// (an existing project's orchestrator has a branch from before it was lean)
	if err := e.st.SetThreadField(orch.ID, "branch", "sb/"+orch.ID); err != nil {
		t.Fatal(err)
	}
	orch, _ = e.st.Thread(orch.ID)
	for name, scope := range map[string]string{"CHAT_S": "chat", "START_S": "start", "BUILD_S": "build"} {
		_ = e.st.PutSecret(p.ID, name, "value-of-"+name, scope)
	}
	helper = &store.Thread{ProjectID: p.ID, ParentID: orch.ID, Kind: "sub", ModelID: orch.ModelID, Branch: "sb/helper"}
	if err := e.st.CreateThread(helper); err != nil {
		t.Fatal(err)
	}
	sub = &store.Thread{ProjectID: p.ID, ParentID: helper.ID, Kind: "sub", ModelID: orch.ModelID}
	if err := e.st.CreateThread(sub); err != nil {
		t.Fatal(err)
	}
	return e, p, orch, helper, sub
}

func specRepos(t *testing.T, spec *ChatSpec) []repoSpec {
	t.Helper()
	for _, kv := range spec.Env {
		if v, ok := strings.CutPrefix(kv, "SB_REPOS="); ok {
			var repos []repoSpec
			if err := json.Unmarshal([]byte(v), &repos); err != nil || repos == nil {
				t.Fatalf("SB_REPOS=%s (the runner needs a list)", v)
			}
			return repos
		}
	}
	t.Fatal("no SB_REPOS")
	return nil
}

func TestOrchestratorIsLean(t *testing.T) {
	e, p, orch, _, _ := leanProject(t)
	spec, err := e.chatSpec(orch, p)
	if err != nil {
		t.Fatal(err)
	}
	if spec.Image.Bootstrap != "" || len(spec.Image.BuildSecrets) != 0 {
		t.Errorf("the orchestrator runs on the base image, got %+v", spec.Image)
	}
	if len(spec.Repos) != 0 || len(specRepos(t, spec)) != 0 {
		t.Errorf("the orchestrator has no checkout, got %v", spec.Repos)
	}
	if len(spec.StartSecrets) != 0 || spec.Config["start.sh"] != "" {
		t.Errorf("the start hook (and its secrets) set up the project's image: %v %q", spec.StartSecrets, spec.Config["start.sh"])
	}
	if !slices.Contains(spec.Env, "CHAT_S=value-of-CHAT_S") {
		t.Error("chat secrets still reach the orchestrator")
	}
	args := strings.Join(containerArgs(spec, ChatPaths{Repos: "/R", Upstream: "/U", Memory: "/M"}, "h", "img", 1, 1), " ")
	if strings.Contains(args, "/sb/repos") || strings.Contains(args, "/sb/upstream") || !strings.Contains(args, "/M:/sb/memory:ro") {
		t.Errorf("mounts: %s", args)
	}
	agents := spec.Config["AGENTS.md"]
	if !strings.Contains(agents, "You have no checkout") || !strings.Contains(agents, "`api` (default branch `trunk`)") ||
		strings.Contains(agents, "/work/api") || strings.Contains(agents, "{{") {
		t.Errorf("orchestrator prompt:\n%s", agents)
	}

	// Nothing is fetched or cloned before it starts: no mirror, no upstream copy (the
	// repository's address doesn't even resolve), but memory is there.
	if err := e.prepareProject(context.Background(), orch, p); err != nil {
		t.Fatal(err)
	}
	if exists(e.reposDir(p.ID)) || exists(e.upstreamDir(p.ID)) {
		t.Error("preparing the orchestrator touched the repositories")
	}
	if !exists(filepath.Join(e.memoryDir(p.ID), "MEMORY.md")) {
		t.Error("the orchestrator's memory isn't ready")
	}
	if out, err := e.gitAction(context.Background(), orch, "open_pull_request", map[string]string{"title": "x"}); err == nil || !strings.Contains(err.Error(), "helper") {
		t.Errorf("an orchestrator's push or PR must point to a helper, got %q %v", out, err)
	}
	if ch, err := e.Changes(context.Background(), orch.ID); err != nil || len(ch) != 0 {
		t.Errorf("changes of a chat without a checkout: %v %v", ch, err)
	}
}

func TestHelpersBranchBase(t *testing.T) {
	e, p, _, helper, sub := leanProject(t)
	// The orchestrator's helper starts from the default branch's head (the runner falls
	// back to upstream/HEAD, else the mirror's HEAD, when there's no base).
	spec, err := e.chatSpec(helper, p)
	if err != nil {
		t.Fatal(err)
	}
	if r := specRepos(t, spec); len(r) != 1 || r[0] != (repoSpec{Name: "api", Upstream: true}) {
		t.Errorf("orchestrator's helper repos: %+v", r)
	}
	if spec.Image.Bootstrap == "" || spec.StartSecrets["START_S"] == "" || spec.Config["start.sh"] == "" {
		t.Error("helpers run on the project's image, with its start hook")
	}
	if a := spec.Config["AGENTS.md"]; !strings.Contains(a, "starts from the default branch's latest commit") || !strings.Contains(a, "`/work/api`") {
		t.Errorf("helper prompt:\n%s", a)
	}
	// A helper's helper starts from its parent's latest committed work, as before.
	spec, err = e.chatSpec(sub, p)
	if err != nil {
		t.Fatal(err)
	}
	if r := specRepos(t, spec); len(r) != 1 || r[0].Base != helper.Branch {
		t.Errorf("helper's helper repos: %+v", r)
	}
	if a := spec.Config["AGENTS.md"]; !strings.Contains(a, "starts from your parent's latest committed work") {
		t.Errorf("helper's helper prompt:\n%s", a)
	}
}

func TestSetAsideCheckouts(t *testing.T) {
	work := filepath.Join(t.TempDir(), "work")
	outside := t.TempDir()
	for _, d := range []string{"work/api/.git", "work/notes"} {
		if err := os.MkdirAll(filepath.Join(filepath.Dir(work), d), 0o700); err != nil {
			t.Fatal(err)
		}
	}
	_ = os.MkdirAll(filepath.Join(outside, ".git"), 0o700)
	_ = os.Symlink(outside, filepath.Join(work, "link"))
	_ = os.WriteFile(filepath.Join(work, "shot.png"), []byte("x"), 0o600)
	if err := setAsideCheckouts(work); err != nil {
		t.Fatal(err)
	}
	if !exists(filepath.Join(work+"-before-lean", "api", ".git")) || exists(filepath.Join(work, "api")) {
		t.Error("the old checkout wasn't set aside")
	}
	for _, kept := range []string{"notes", "link", "shot.png"} {
		if _, err := os.Lstat(filepath.Join(work, kept)); err != nil {
			t.Errorf("%s was moved", kept)
		}
	}
	// Once: later starts leave the workspace alone.
	_ = os.MkdirAll(filepath.Join(work, "web", ".git"), 0o700)
	if err := setAsideCheckouts(work); err != nil || !exists(filepath.Join(work, "web")) {
		t.Errorf("set aside again: %v", err)
	}
}

func TestLeanOrchestratorStaysWarm(t *testing.T) {
	e, _, orch, helper, _ := leanProject(t)
	idle := func(th *store.Thread) *threadRT {
		_ = e.st.SetThreadStatus(th.ID, "idle")
		rt := &threadRT{id: th.ID, ch: make(chan struct{}), machine: store.LocalMachine, lastWork: time.Now().Add(-2 * time.Hour)}
		e.mu.Lock()
		e.rts[th.ID] = rt
		e.mu.Unlock()
		return rt
	}
	status := func(th *store.Thread) string { x, _ := e.st.Thread(th.ID); return x.Status }
	e.startedLean(orch)
	e.startedLean(helper) // (not lean: no effect)
	e.reconcileOne(orch.ID, idle(orch), true, 30*time.Minute)
	e.reconcileOne(helper.ID, idle(helper), true, 30*time.Minute)
	if status(orch) != "idle" || e.liveRuntime(orch.ID) == nil {
		t.Error("an orchestrator started lean was stopped after 2 idle hours")
	}
	if status(helper) != "stopped" {
		t.Error("an idle helper keeps running")
	}
	e.reconcileOne(orch.ID, idle(orch), true, 0) // its machine is leaving the pool
	if status(orch) != "stopped" {
		t.Error("a leaving machine's orchestrator keeps running")
	}
	// One that's running from before orchestrators were lean stops when idle, to come back lean.
	_ = e.st.SetSetting("lean:"+orch.ID, "")
	e.reconcileOne(orch.ID, idle(orch), true, 30*time.Minute)
	if status(orch) != "stopped" {
		t.Error("an orchestrator from before keeps its old container")
	}
}
