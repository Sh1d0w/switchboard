package runner

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"sync"
	"testing"
)

// bin/git, as an agent's shell finds it: in a consult agent (SB_GUEST) reading passes and what
// stages, commits, stashes, resets, switches or rewrites is refused (aliases by what they run);
// elsewhere writers take one lock per repository, so two at once both land.
func TestGitWrapper(t *testing.T) {
	if _, err := os.Stat("/usr/bin/git"); err != nil {
		t.Skip("no /usr/bin/git")
	}
	if _, err := exec.LookPath("flock"); err != nil {
		t.Skip("no flock")
	}
	wrapper, _ := filepath.Abs("bin/git")
	dir := t.TempDir()
	runIn := func(at string, env []string, args ...string) (string, error) {
		cmd := exec.Command(wrapper, args...)
		cmd.Dir = at
		cmd.Env = append(append(os.Environ(), "GIT_AUTHOR_NAME=t", "GIT_AUTHOR_EMAIL=t@t", "GIT_COMMITTER_NAME=t", "GIT_COMMITTER_EMAIL=t@t"), env...)
		out, err := cmd.CombinedOutput()
		return string(out), err
	}
	run := func(env []string, args ...string) (string, error) { return runIn(dir, env, args...) }
	refused := func(out string) bool {
		return strings.Contains(out, "is refused") && strings.Contains(out, "consult agent")
	}
	for _, c := range [][]string{{"init", "-q", "-b", "main"}, {"config", "alias.ci", "commit"}, {"config", "alias.sh", "!echo hi"},
		{"config", "alias.st", "status"}, {"config", "alias.deep", "ci2"}, {"config", "alias.ci2", "-c core.quotepath=off commit"}, {"config", "alias.add", "status"},
		{"config", "alias.loop1", "loop2"}, {"config", "alias.loop2", "loop1"}} {
		if out, err := run(nil, c...); err != nil {
			t.Fatalf("%v: %v %s", c, err, out)
		}
	}
	_ = os.WriteFile(filepath.Join(dir, "f"), []byte("a\n"), 0o644)
	if out, err := run(nil, "add", "f"); err != nil {
		t.Fatal(err, out)
	}
	if out, err := run(nil, "commit", "-qm", "init"); err != nil {
		t.Fatal(err, out)
	}
	_ = os.WriteFile(filepath.Join(dir, "f"), []byte("a\nb\n"), 0o644)

	guest := []string{"SB_GUEST=tc1", "SB_WORK_DIR=" + dir} // (the workspace: /work in a container)
	for _, c := range []string{"status --short", "diff --stat", "log --oneline", "show HEAD", "branch", "branch -a", "branch --show-current", "tag -l", "blame f", "rev-parse HEAD",
		"st", "config core.bare", "config --get-regexp alias", "config -l", "stash list", "remote -v", "worktree list", "reflog -n 1",
		"symbolic-ref --short HEAD", "-C . status", "--no-pager log -1", "apply --stat /dev/null", "--version",
		"branch -v", "branch -vv", "tag -v nope", "fetch --dry-run", "submodule status", "submodule", "fsck"} {
		if out, _ := run(guest, strings.Fields(c)...); refused(out) { // (git's own errors aren't refusals)
			t.Errorf("a consult's %q was refused: %s", c, out)
		}
	}
	for _, c := range []string{"add f", "commit -am x", "stash", "checkout -- f", "switch -c x", "restore f", "reset --hard", "branch newb", "branch -D main",
		"tag v1", "tag -a v1 -m x", "apply --index /dev/null", "ci -m x", "sh", "push", "pull", "clean -fd", "rebase main", "merge main", "cherry-pick HEAD", "rm f", "mv f g",
		// the review's bypasses: a command's other name, a -c alias, nested aliases (with options of their own), an alias named as a command,
		// checkout-index, changing settings (a hooks path the chat's own commits would run)
		"stage f", "-c alias.z=add z f", "deep -m x", "loop1", "checkout-index -a -f", "config core.hooksPath /tmp/h",
		"config --unset core.bare", "config --add x.y 1", "config set x.y 1", "-c core.x=1 update-index --refresh", "update-ref refs/heads/x HEAD", "fetch",
		"symbolic-ref HEAD refs/heads/x", "reflog expire --all", "worktree add ../w", "remote add o /tmp", "notes add -m x", "gc", "branch --set-upstream-to origin/main"} {
		out, err := run(guest, strings.Fields(c)...)
		if err == nil || !refused(out) {
			t.Errorf("a consult's %q: %v %s", c, err, out)
		}
	}
	// a read-ish command's writing form says the workspace's git is read-only (not "uncommitted")
	for _, c := range []string{"fetch", "branch newb", "submodule update", "fsck --lost-found", "config x.y 1"} {
		if out, _ := run(guest, strings.Fields(c)...); !strings.Contains(out, "read-only in the workspace") {
			t.Errorf("a consult's %q: %s", c, out)
		}
	}
	// an alias whose own words start with options (given with -c)
	if out, err := run(guest, "-c", "alias.z=-c x.y=1 add", "z", "f"); err == nil || !strings.Contains(out, "refused for a consult agent") {
		t.Errorf("a consult's -c alias with options: %v %s", err, out)
	}
	// a consult's git ignores SB_GIT_LOCKED (the pass for a locked git's children)
	if out, err := run(append(guest, "SB_GIT_LOCKED=1"), "add", "f"); err == nil || !strings.Contains(out, "refused for a consult agent") {
		t.Errorf("SB_GIT_LOCKED let a consult stage: %v %s", err, out)
	}
	if out, _ := run(nil, "diff", "--stat"); !strings.Contains(out, "1 file changed") {
		t.Errorf("the refusals changed the work tree: %s", out)
	}
	if out, _ := run(nil, "diff", "--cached", "--stat"); strings.TrimSpace(out) != "" {
		t.Errorf("the refusals staged: %s", out)
	}
	if out, _ := run(nil, "config", "--get", "core.hooksPath"); strings.TrimSpace(out) != "" {
		t.Errorf("a consult changed a setting: %s", out)
	}

	// outside the workspace a consult's git is its own: a test's temporary repository, a clone
	tmp := t.TempDir()
	for _, c := range [][]string{{"init", "-q", "own"}, {"-C", "own", "commit", "-q", "--allow-empty", "-m", "x"}, {"clone", "-q", dir, "copy"},
		{"-C", "copy", "switch", "-q", "-c", "b"}, {"-C", "copy", "config", "x.y", "1"}} {
		if out, err := runIn(tmp, guest, c...); err != nil || refused(out) {
			t.Errorf("a consult's %v outside the workspace: %v %s", c, err, out)
		}
	}
	_ = os.WriteFile(filepath.Join(tmp, "own", "o"), []byte("o\n"), 0o644)
	if out, err := runIn(filepath.Join(tmp, "own"), guest, "add", "o"); err != nil {
		t.Errorf("a consult's add in its own repository: %v %s", err, out)
	} else if out, err := runIn(filepath.Join(tmp, "own"), guest, "commit", "-qm", "o"); err != nil {
		t.Errorf("a consult's commit in its own repository: %v %s", err, out)
	}
	// ...but the workspace's repository, however it's named from there, stays read-only
	other := filepath.Join(tmp, "own")
	for _, c := range []struct {
		env  []string
		args []string
	}{
		{nil, []string{"-C", dir, "add", "f"}},
		{[]string{"GIT_DIR=" + filepath.Join(dir, ".git")}, []string{"add", "f"}},
		{nil, []string{"--git-dir=" + filepath.Join(dir, ".git"), "--work-tree=.", "add", "o"}},
		{nil, []string{"--git-dir", filepath.Join(dir, ".git"), "commit", "-qm", "x"}},
		{[]string{"GIT_WORK_TREE=" + dir}, []string{"checkout", "-f"}},
		{[]string{"GIT_INDEX_FILE=" + filepath.Join(dir, ".git", "index")}, []string{"add", "o"}},
		{nil, []string{"init", filepath.Join(dir, "sub")}},
		{nil, []string{"clone", "-q", other, filepath.Join(dir, "c")}},
		{nil, []string{"init", "--separate-git-dir", filepath.Join(dir, "sep"), "x2"}},
		{nil, []string{"-C", dir, "init"}},
	} {
		out, err := runIn(other, append(append([]string{}, guest...), c.env...), c.args...)
		if err == nil || !refused(out) {
			t.Errorf("a consult's %v %v from outside the workspace: %v %s", c.env, c.args, err, out)
		}
	}
	// a repository of its own whose work tree it set to the workspace (git ignores a -c one)
	if out, err := runIn(tmp, guest, "init", "-q", "own2"); err != nil {
		t.Fatal(err, out)
	}
	if out, err := runIn(filepath.Join(tmp, "own2"), guest, "config", "core.worktree", dir); err != nil {
		t.Fatal(err, out)
	}
	if out, err := runIn(filepath.Join(tmp, "own2"), guest, "checkout", "-f"); err == nil || !refused(out) {
		t.Errorf("a consult's checkout into the workspace through core.worktree: %v %s", err, out)
	}
	// N1: from a shell in the workspace, init and clone into a directory elsewhere are its own;
	// without a directory they'd write in the workspace
	for _, c := range [][]string{{"clone", "-q", dir, filepath.Join(tmp, "fromwork")}, {"init", "-q", filepath.Join(tmp, "initfromwork")}} {
		if out, err := runIn(dir, guest, c...); err != nil || refused(out) {
			t.Errorf("a consult's %v from the workspace: %v %s", c, err, out)
		}
	}
	for _, c := range [][]string{{"init", "-q"}, {"clone", "-q", other}, {"clone", "-q", other + "/"}} {
		if out, err := runIn(dir, guest, c...); err == nil || !refused(out) {
			t.Errorf("a consult's %v writing in the workspace: %v %s", c, err, out)
		}
	}
	// N2: a push from a clone elsewhere into the workspace's repository is refused, however the
	// destination is named; a push to a repository elsewhere works
	copyDir := filepath.Join(tmp, "copy")
	for _, c := range [][]string{{"push", "-q", "origin", "HEAD:refs/heads/pushed1"}, {"push", "-q", dir, "HEAD:refs/heads/pushed2"},
		{"push", "-q", "file://" + dir, "HEAD:refs/heads/pushed3"}, {"push", "-q", "--repo=" + dir, "HEAD:refs/heads/pushed4"}, {"push", "-q", "-u", "origin", "HEAD:refs/heads/pushed5"}} {
		if out, err := runIn(copyDir, guest, c...); err == nil || !refused(out) {
			t.Errorf("a consult's %v into the workspace: %v %s", c, err, out)
		}
	}
	if out, err := runIn(tmp, guest, "init", "-q", "--bare", "bare.git"); err != nil {
		t.Fatal(err, out)
	}
	if out, err := runIn(copyDir, guest, "push", "-q", filepath.Join(tmp, "bare.git"), "HEAD:refs/heads/out"); err != nil || refused(out) {
		t.Errorf("a consult's push elsewhere: %v %s", err, out)
	}
	if out, _ := run(nil, "branch", "--list", "pushed*"); strings.TrimSpace(out) != "" {
		t.Errorf("pushed into the workspace: %s", out)
	}
	// N3: a global option's value isn't taken for the command (--attr-source <tree>)
	if out, err := run(guest, "--attr-source", "status", "add", "f"); err == nil || !refused(out) {
		t.Errorf("--attr-source let a consult stage: %v %s", err, out)
	}
	for _, p := range []string{"sub", "c", "sep", "own"} {
		if _, err := os.Stat(filepath.Join(dir, p)); err == nil {
			t.Errorf("%s was made in the workspace", p)
		}
	}
	if out, _ := run(nil, "diff", "--cached", "--stat"); strings.TrimSpace(out) != "" {
		t.Errorf("staged from outside: %s", out)
	}

	// a writer that waits too long for the lock is refused, saying why (not a silent exit 1)
	hold := exec.Command("flock", "-o", filepath.Join(dir, ".git", "sb-git.lock"), "sleep", "30") // (-o: flock alone holds it, so killing it frees it)
	if err := hold.Start(); err != nil {
		t.Fatal(err)
	}
	quick := filepath.Join(t.TempDir(), "git")
	_ = os.WriteFile(quick, []byte(strings.Replace(mustRead(t, wrapper), "-w 300", "-w 1", 1)), 0o755)
	cmd := exec.Command(quick, "commit", "-qm", "x", "--allow-empty")
	cmd.Dir = dir
	cmd.Env = append(os.Environ(), "GIT_AUTHOR_NAME=t", "GIT_AUTHOR_EMAIL=t@t", "GIT_COMMITTER_NAME=t", "GIT_COMMITTER_EMAIL=t@t")
	out, err := cmd.CombinedOutput()
	_ = hold.Process.Kill()
	_ = hold.Wait()
	if err == nil || !strings.Contains(string(out), "has held this repository") {
		t.Errorf("a writer kept waiting for the lock: %v %s", err, out)
	}

	// the lock is flock's alone (-o): a hook's background job doesn't keep holding it
	hooks := filepath.Join(dir, ".git", "hooks")
	_ = os.MkdirAll(hooks, 0o755)
	_ = os.WriteFile(filepath.Join(hooks, "post-commit"), []byte("#!/bin/sh\nsleep 31 >/dev/null 2>&1 </dev/null &\n"), 0o755)
	t.Cleanup(func() { _ = exec.Command("pkill", "-f", "^sleep 31$").Run() })
	quickRun := func(args ...string) (string, error) {
		cmd := exec.Command(quick, args...)
		cmd.Dir = dir
		cmd.Env = append(os.Environ(), "GIT_AUTHOR_NAME=t", "GIT_AUTHOR_EMAIL=t@t", "GIT_COMMITTER_NAME=t", "GIT_COMMITTER_EMAIL=t@t")
		out, err := cmd.CombinedOutput()
		return string(out), err
	}
	if out, err := quickRun("commit", "-qm", "hooked", "--allow-empty"); err != nil {
		t.Fatalf("the hooked commit: %v %s", err, out)
	}
	if out, err := quickRun("commit", "-qm", "after", "--allow-empty"); err != nil {
		t.Errorf("the hook's job held the lock: %v %s", err, out)
	}
	_ = os.Remove(filepath.Join(hooks, "post-commit"))
	_ = exec.Command("pkill", "-f", "^sleep 31$").Run()

	// two writers at once, outside a consult: both commits land
	_ = os.WriteFile(filepath.Join(dir, "g"), []byte("g\n"), 0o644)
	var wg sync.WaitGroup
	errs := make([]string, 2)
	for i, f := range []string{"f", "g"} {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for j := 0; j < 5; j++ {
				_ = os.WriteFile(filepath.Join(dir, f), []byte(strings.Repeat("x", j+2)+"\n"), 0o644)
				if out, err := run(nil, "add", f); err != nil {
					errs[i] += out
				}
				if out, err := run(nil, "commit", "-qm", f, "--", f); err != nil {
					errs[i] += out
				}
			}
		}()
	}
	wg.Wait()
	if errs[0] != "" || errs[1] != "" {
		t.Errorf("concurrent writers: %q", errs)
	}
	if out, _ := run(nil, "rev-list", "--count", "HEAD"); strings.TrimSpace(out) != "13" {
		t.Errorf("commits: %s", out)
	}
	if _, err := os.Stat(filepath.Join(dir, ".git", "sb-git.lock")); err != nil {
		t.Errorf("no lock file: %v", err)
	}
}

func mustRead(t *testing.T, p string) string {
	t.Helper()
	b, err := os.ReadFile(p)
	if err != nil {
		t.Fatal(err)
	}
	return string(b)
}

// guests.ts: headroom reads the cgroup (the working set: current less inactive_file), and the
// sweep kills what a consult left behind (tagged SB_GUEST=<id>), and nothing else.
func TestGuestHeadroomAndSweep(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	cg := t.TempDir()
	_ = os.WriteFile(filepath.Join(cg, "memory.max"), []byte("8589934592\n"), 0o644)
	_ = os.WriteFile(filepath.Join(cg, "memory.current"), []byte("7516192768\n"), 0o644)
	_ = os.WriteFile(filepath.Join(cg, "memory.stat"), []byte("anon 1\ninactive_file 536870912\nactive_file 2\n"), 0o644)
	script := `
import { spawn } from "node:child_process";
import fs from "node:fs";
import { headroom, sweep, cleanStale, MIN_HEADROOM, agentPath } from "./guests.ts";
const room = headroom(process.argv[1]);
const tagged = spawn("sleep", ["60"], { env: { ...process.env, SB_GUEST: "tsweep1" }, detached: true, stdio: "ignore" });
const other = spawn("sleep", ["60"], { env: { ...process.env, SB_GUEST: "tsweep10" }, detached: true, stdio: "ignore" });
await new Promise((r) => setTimeout(r, 200));
const n = sweep("tsweep1");
// a child started with a cleared environment (no tag) goes too: it's in the guest's session
const leader = spawn("sh", ["-c", "env -i sleep 60 & echo $!; wait"], { env: { ...process.env, SB_GUEST: "tsweep2" }, detached: true, stdio: ["ignore", "pipe", "ignore"] });
const child = Number(await new Promise((r) => leader.stdout.once("data", (d) => r(String(d).trim()))));
const n2 = sweep("tsweep2", "/proc", leader.pid);
await new Promise((r) => setTimeout(r, 200));
const alive = (p) => { try { process.kill(typeof p === "number" ? p : p.pid, 0); return true; } catch { return false; } };
const untagged = alive(child);
// files of a guest no process runs (its container died) go; a running one's stay
for (const id of ["tsweep1", "tsweep10"]) fs.mkdirSync(process.env.HOME + "/.sbg/" + id + "/data", { recursive: true });
const cleaned = cleanStale();
const kept = fs.readdirSync(process.env.HOME + "/.sbg").join(",");
const res = { gib: room / 1024 ** 3, refuse: room < MIN_HEADROOM, n, tagged: alive(tagged), other: alive(other), path: agentPath("/usr/bin").endsWith("/bin:/usr/bin"), cleaned, kept, n2, untagged, self: alive(process.pid) };
other.kill("SIGKILL");
console.log(JSON.stringify(res));
process.exit(0);
`
	cmd := exec.Command(node, "--experimental-strip-types", "--no-warnings", "--input-type=module", "-e", script, cg)
	cmd.Env = append(os.Environ(), "HOME="+t.TempDir())
	out, err := cmd.CombinedOutput()
	if err != nil {
		t.Fatalf("%v: %s", err, out)
	}
	// 8 GiB - (7 GiB - 0.5 GiB) = 1.5 GiB: just enough
	want := `{"gib":1.5,"refuse":false,"n":1,"tagged":false,"other":true,"path":true,"cleaned":1,"kept":"tsweep10","n2":2,"untagged":false,"self":true}`
	if got := strings.TrimSpace(string(out)); got != want {
		t.Errorf("got  %s\nwant %s", got, want)
	}
}
