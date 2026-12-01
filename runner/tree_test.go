package runner

import (
	"encoding/json"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// WorkTree (tree.ts), run by Node as the runner is, on a real repository: what changes the
// fingerprint (an edit, a new file, a file put back) and what doesn't (a commit, ignored and
// scratch files, a file written outside the repository), with the paths that changed.
func TestWorkTree(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	dir := t.TempDir()
	repo := filepath.Join(dir, "app")
	sh := func(script string) {
		t.Helper()
		c := exec.Command("sh", "-c", script)
		c.Dir = repo
		c.Env = append(os.Environ(), "GIT_AUTHOR_NAME=t", "GIT_AUTHOR_EMAIL=t@t", "GIT_COMMITTER_NAME=t", "GIT_COMMITTER_EMAIL=t@t")
		if out, err := c.CombinedOutput(); err != nil {
			t.Fatalf("%s: %v: %s", script, err, out)
		}
	}
	_ = os.MkdirAll(repo, 0o755)
	sh("git init -q && printf 'x.go\\n' > /dev/null && printf 'build/\\n' > .gitignore && printf 'package x\\n' > x.go && mkdir docs && printf '# a\\n' > docs/a.md && git add -A && git commit -qm init")

	// each step: a shell command, then a fingerprint (the script reads the steps from stdin)
	steps := []string{
		"true",                              // 0 baseline
		"true",                              // 1 nothing changed
		"printf 'package x // b\\n' > x.go", // 2 an edit
		"mkdir -p build && echo bin > build/out && echo s > ../scratch.txt", // 3 ignored, and outside: no change
		"git add -A && git commit -qm edit",                                 // 4 a commit: no change
		"echo new > y.go",                                                   // 5 a new file
		"rm y.go && printf 'package x\\n' > x.go",                           // 6 both put back as they were (tree of step 1)
		"echo doc >> docs/a.md",                                             // 7 only docs
	}
	script := `
import { WorkTree } from "./tree.ts";
import { execSync } from "node:child_process";
const [repo, tmp, steps] = [process.argv[1], process.argv[2], JSON.parse(process.argv[3])];
const wt = new WorkTree(() => [{ name: "app", dir: repo }], tmp);
const out = [];
for (const s of steps) {
  execSync(s, { cwd: repo, env: { ...process.env, GIT_AUTHOR_NAME: "t", GIT_AUTHOR_EMAIL: "t@t", GIT_COMMITTER_NAME: "t", GIT_COMMITTER_EMAIL: "t@t" } });
  const t0 = performance.now();
  const r = await wt.fingerprint();
  r.ms = Math.round(performance.now() - t0);
  out.push(r);
}
console.log(JSON.stringify(out));
`
	stepsJSON, _ := json.Marshal(steps)
	cmd := exec.Command(node, "--experimental-strip-types", "--no-warnings", "--input-type=module", "-e", script, repo, filepath.Join(dir, "tmp"), string(stepsJSON))
	cmd.Dir = "."
	out, err := cmd.CombinedOutput()
	if err != nil {
		t.Fatalf("%v: %s", err, out)
	}
	var got []struct {
		Tree    string   `json:"tree"`
		Changed []string `json:"tree_changed"`
		Skipped string   `json:"tree_skipped"`
		MS      int      `json:"ms"`
	}
	if err := json.Unmarshal(out, &got); err != nil || len(got) != len(steps) {
		t.Fatalf("%v: %s", err, out)
	}
	for i, g := range got {
		if g.Tree == "" || g.Skipped != "" {
			t.Fatalf("step %d: no fingerprint: %+v", i, g)
		}
		t.Logf("step %d %-60q %s %v %d ms", i, steps[i], g.Tree, g.Changed, g.MS)
	}
	same := func(a, b int) bool { return got[a].Tree == got[b].Tree }
	if !same(0, 1) || same(1, 2) || !same(2, 3) || !same(3, 4) || same(4, 5) || !same(6, 1) || same(6, 7) {
		t.Errorf("fingerprints: %+v", got)
	}
	if strings.Join(got[2].Changed, ",") != "app/x.go" || strings.Join(got[5].Changed, ",") != "app/y.go" ||
		strings.Join(got[6].Changed, ",") != "app/x.go,app/y.go" || strings.Join(got[7].Changed, ",") != "app/docs/a.md" || got[1].Changed != nil {
		t.Errorf("changed paths: %+v", got)
	}
	if _, err := os.Stat(filepath.Join(repo, ".git", "index.lock")); err == nil {
		t.Error("the repository's index is locked")
	}
	// (nothing staged in the repository's own index: x.go differs from the commit of step 4)
	if b, _ := exec.Command("git", "-C", repo, "status", "--porcelain").Output(); string(b) != " M docs/a.md\n M x.go\n" {
		t.Errorf("the repository's own index changed: %q", b)
	}
}

// TestWorkTreeBench measures the fingerprint on a real repository (SB_TREE_BENCH: a clone to
// change; it is left changed): cold, warm, after an edit, with new files.
func TestWorkTreeBench(t *testing.T) {
	repo := os.Getenv("SB_TREE_BENCH")
	node, err := exec.LookPath("node")
	if repo == "" || err != nil {
		t.Skip("SB_TREE_BENCH (a clone of a repository) not set, or no node")
	}
	script := `
import { WorkTree } from "./tree.ts";
import fs from "node:fs";
const [repo, tmp] = [process.argv[1], process.argv[2]];
const wt = new WorkTree(() => [{ name: "r", dir: repo }], tmp);
const time = async (what, f) => { f?.(); const t0 = performance.now(); const r = await wt.fingerprint(); console.log(what.padEnd(36), (performance.now() - t0).toFixed(1).padStart(7), "ms", r.tree_skipped ?? "", (r.tree_changed ?? []).length, "paths"); };
await time("first (copies the index)");
for (let i = 0; i < 3; i++) await time("nothing changed");
const files = fs.readdirSync(repo).filter((f) => f.endsWith(".md") || f.endsWith(".go"));
await time("one file edited", () => fs.appendFileSync(repo + "/" + (files[0] ?? "README.md"), "\nx\n"));
await time("nothing changed");
await time("20 new untracked files", () => { for (let i = 0; i < 20; i++) fs.writeFileSync(repo + "/new" + i + ".txt", "n" + i); });
await time("nothing changed");
await time("a 5 MB new file", () => fs.writeFileSync(repo + "/big.bin", Buffer.alloc(5 << 20, 7)));
await time("nothing changed");
`
	cmd := exec.Command(node, "--experimental-strip-types", "--no-warnings", "--input-type=module", "-e", script, repo, t.TempDir())
	cmd.Dir = "."
	out, err := cmd.CombinedOutput()
	if err != nil {
		t.Fatalf("%v: %s", err, out)
	}
	t.Logf("\n%s", out)
}

// Past its time cap a fingerprint is skipped, with the reason; after two in a row the runner
// stops trying for the session, and says so on every call.
func TestWorkTreeCap(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	repo := t.TempDir()
	setup := exec.Command("sh", "-c", "git init -q && for i in $(seq 1 300); do echo $i > f$i.go; done")
	setup.Dir = repo
	if out, err := setup.CombinedOutput(); err != nil {
		t.Fatalf("%v: %s", err, out)
	}
	script := `
import { WorkTree, mayTouchFiles } from "./tree.ts";
const wt = new WorkTree(() => [{ name: "app", dir: process.argv[1] }], process.argv[2], 1);
const out = [];
for (let i = 0; i < 3; i++) out.push((await wt.fingerprint()).tree_skipped ?? "");
out.push(mayTouchFiles("execute", "go test"), mayTouchFiles("other", "x"), mayTouchFiles("read", "x.go"), mayTouchFiles("other", "switchboard_report"));
console.log(JSON.stringify(out));
`
	cmd := exec.Command(node, "--experimental-strip-types", "--no-warnings", "--input-type=module", "-e", script, repo, t.TempDir())
	cmd.Dir = "."
	out, err := cmd.CombinedOutput()
	if err != nil {
		t.Fatalf("%v: %s", err, out)
	}
	var got []any
	if err := json.Unmarshal(out, &got); err != nil || len(got) != 7 {
		t.Fatalf("%v: %s", err, out)
	}
	if got[0] != "the work tree's fingerprint took over 1 ms" || got[1] != got[0] || !strings.HasSuffix(got[2].(string), "2 times; off for this session") {
		t.Errorf("skipped: %q", got[:3])
	}
	if got[3] != true || got[4] != true || got[5] != false || got[6] != false {
		t.Errorf("mayTouchFiles: %v", got[3:])
	}
}
