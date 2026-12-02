package runner

import (
	"encoding/json"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func fixShellAll(t *testing.T, cmds []string) []map[string]any {
	t.Helper()
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	in, _ := json.Marshal(cmds)
	script := `import { fixShell } from "./shellfix.ts";
const cmds = ` + string(in) + `;
console.log(JSON.stringify(cmds.map((c) => fixShell(c))));`
	cmd := exec.Command(node, "--experimental-strip-types", "--no-warnings", "--input-type=module", "-e", script)
	cmd.Dir = "."
	out, err := cmd.CombinedOutput()
	if err != nil {
		t.Fatalf("%v: %s", err, out)
	}
	var res []map[string]any
	if err := json.Unmarshal(out, &res); err != nil {
		t.Fatalf("%v: %s", err, out)
	}
	return res
}

// The commands agents wrote (from the live server's logs), and what runs instead.
func TestFixShell(t *testing.T) {
	cases := []struct{ in, want string }{
		// a backgrounded list whose last command writes to a file: grouped, detached
		{`cd /work/app && setsid nohup ./gradlew assembleDebug --console=plain > /work/.scratch/a.log 2>&1 < /dev/null & disown; sleep 3; echo started`,
			`( cd /work/app && setsid nohup ./gradlew assembleDebug --console=plain > /work/.scratch/a.log 2>&1 < /dev/null ) > /dev/null 2>&1 < /dev/null & disown; sleep 3; echo started`},
		{`PATH=~/jdk/bin:$PATH && nohup ./gradlew test > /work/.scratch/b.log 2>&1 &`,
			`( PATH=~/jdk/bin:$PATH && nohup ./gradlew test > /work/.scratch/b.log 2>&1 ) > /dev/null 2>&1 < /dev/null &`},
		{"echo hi; cd build && make -j4 >> make.log 2>&1 &\ntail -1 make.log",
			"echo hi; ( cd build && make -j4 >> make.log 2>&1 ) > /dev/null 2>&1 < /dev/null &\ntail -1 make.log"},
		{`cd srv && npm run dev &> /tmp/dev.log & sleep 5; curl -s localhost:3000`,
			`( cd srv && npm run dev &> /tmp/dev.log ) > /dev/null 2>&1 < /dev/null & sleep 5; curl -s localhost:3000`},
		// left alone: a single command, already grouped, output meant for the result, waited for, a pipeline, a here-document
		{`setsid nohup ./gradlew test > b.log 2>&1 < /dev/null &`, ""},
		{`(cd app && make > m.log 2>&1) > /dev/null 2>&1 &`, ""},
		{`cd app && go test ./... &`, ""},
		{`cd a && go test ./... > a.log & cd b && go test ./... > b.log & wait; cat a.log b.log`, ""},
		{`cd app && make 2>&1 | grep -v warn > m.log &`, ""},
		{"cd app && cat > x.sh <<'EOF'\nrun &\nEOF", ""},
		{`echo "a && b > c &"`, ""},
		{`go build ./... 2>&1 >/dev/null && echo ok`, ""},
		// left alone (from a review): output to /dev/stderr, loops and conditions, a substitution in double quotes
		{`cd x && make > /dev/stderr &`, ""},
		{`for i in 1 2; do a && b > log & done`, ""},
		{`if x; then cd a && b > log & fi`, ""},
		{`echo "$(echo "x; cd d && make > log &")"`, ""},
		// pkill / pgrep -f with a plain pattern: the first character in brackets, quoted
		{`pkill -f "GradleDaemon" ; sleep 1; echo done`, `pkill -f '[G]radleDaemon' ; sleep 1; echo done`},
		{`pkill -9 -f 'node server.js' || true`, `pkill -9 -f '[n]ode server.js' || true`},
		{`pgrep -af switchboardd | head`, `pgrep -af '[s]witchboardd' | head`},
		{`pkill -f -u sb qmlscene`, `pkill -f -u sb '[q]mlscene'`},
		{`pkill -f gradle`, `pkill -f '[g]radle'`},
		// a list whose last command sends only its standard output to the log: its errors join it
		{`cd . && npm run build > build.log &`, `( cd . && npm run build > build.log 2>&1 ) > /dev/null 2>&1 < /dev/null &`},
		{`cd . && make > m.log 2> err.log &`, `( cd . && make > m.log 2> err.log ) > /dev/null 2>&1 < /dev/null &`},
		// left alone: the pattern elsewhere in the command (brackets wouldn't help), options not
		// read here, a redirect after it, sudo, a pattern that brackets would widen
		{`pkill -9 -f switchboardd; sleep 1; ./bin/switchboardd > /tmp/s.log 2>&1 &`, ""},
		{`pkill -f server 2>/dev/null; echo ok`, ""},
		{`pkill -fu root server`, ""},
		{`pgrep -r R -f foo`, ""},
		{`pkill -A -f server`, ""},
		{`sudo pkill -f qmlscene`, ""},
		{`git commit -m "$(printf "a; pkill -f node")"`, ""},
		{`pkill -f 'x*server'`, ""},
		// unquoted, the shell expands it ($VAR, ${…}, $(…), globs, escapes): quoted, it wouldn't
		{`PORT=3000; pkill -f server-$PORT`, ""},
		{`pkill -f vite.*${APP}`, ""},
		{`pkill -f node-$(cat f)`, ""},
		{`pgrep -f gradle*`, ""},
		{`pkill -f a\.b`, ""},
		{`pkill -f "[G]radleDaemon"`, ""},
		{`pkill -f '^java'`, ""},
		{`pkill gradle`, ""},
		{`echo pkill -f foo`, ""},
	}
	var ins []string
	for _, c := range cases {
		ins = append(ins, c.in)
	}
	res := fixShellAll(t, ins)
	for i, c := range cases {
		got, _ := res[i]["command"].(string)
		notes, _ := res[i]["notes"].([]any)
		want := c.want
		if want == "" {
			want = c.in
			if len(notes) != 0 {
				t.Errorf("%q: notes %v", c.in, notes)
			}
		} else if len(notes) != 1 || !strings.Contains(notes[0].(string), "(Note: `") {
			t.Errorf("%q: notes %v", c.in, notes)
		}
		if got != want {
			t.Errorf("%q\n got  %q\n want %q", c.in, got, want)
		}
	}
}

// What the fixes are for, run the way the shell tool runs a command (bash -c, its output
// piped, waiting until the pipes close): the backgrounded list holds the call until the job
// ends, the fixed one returns at once with the job still running; pkill -f kills the shell,
// the fixed one doesn't.
func TestFixShellRuns(t *testing.T) {
	if testing.Short() {
		t.Skip("runs commands for seconds")
	}
	dir := t.TempDir()
	build := filepath.Join(dir, "build.sh")
	_ = os.WriteFile(build, []byte("#!/bin/bash\nsleep 3\necho built\n"), 0o755)
	_ = os.Mkdir(filepath.Join(dir, "d"), 0o755)
	run := func(cmd string) (string, time.Duration) {
		t0 := time.Now()
		out, _ := exec.Command("bash", "-c", cmd).Output() // (Output waits for the pipe to close, as the tool does)
		return string(out), time.Since(t0)
	}
	bg := "cd " + dir + "/d && setsid nohup " + build + " > " + dir + "/b.log 2>&1 < /dev/null & echo started"
	pk := "pkill -f sleeper77; echo after"
	sleeper := func() *exec.Cmd { // (started by an earlier command: its name isn't in this one)
		c := exec.Command("bash", "-c", "exec -a sleeper77 sleep 30")
		if err := c.Start(); err != nil {
			t.Fatal(err)
		}
		time.Sleep(200 * time.Millisecond)
		return c
	}
	res := fixShellAll(t, []string{bg, pk})
	if _, took := run(bg); took < 2500*time.Millisecond {
		t.Fatalf("the original returned in %v: no hang to fix", took)
	}
	out, took := run(res[0]["command"].(string))
	if took > time.Second || !strings.Contains(out, "started") {
		t.Fatalf("fixed: %q in %v", out, took)
	}
	time.Sleep(3500 * time.Millisecond)
	if b, _ := os.ReadFile(filepath.Join(dir, "b.log")); !strings.Contains(string(b), "built") {
		t.Fatalf("the detached job didn't finish: %q", b)
	}
	s1 := sleeper()
	defer func() { _ = s1.Process.Kill(); _, _ = s1.Process.Wait() }()
	if out, _ := run(pk); strings.Contains(out, "after") {
		t.Fatalf("pkill -f didn't kill its own shell here: %q", out)
	}
	s2 := sleeper()
	defer func() { _ = s2.Process.Kill() }()
	if out, _ := run(res[1]["command"].(string)); !strings.Contains(out, "after") {
		t.Fatalf("fixed pkill: %q", out)
	}
	if st, _ := s2.Process.Wait(); st == nil || st.Exited() { // (and it still killed what it was meant to: by a signal)
		t.Fatalf("the fixed pkill left the process running: %v", st)
	}
}

// A piped check whose pipelines all end in tail, tee or cat gets pipefail, without a note: its
// exit is then its own. Anything else stays as written.
func TestFixShellPipefail(t *testing.T) {
	const pf = "set -o pipefail; "
	cases := []struct{ in, want string }{
		{`cd /work/app && go test ./... 2>&1 | tail -20`, pf + `cd /work/app && go test ./... 2>&1 | tail -20`},
		{`  npm test |& tee /work/.scratch/t.log | tail -5`, pf + `npm test |& tee /work/.scratch/t.log | tail -5`},
		{`make 2>&1 | cat; echo finished`, pf + `make 2>&1 | cat; echo finished`},
		// left alone: head or grep (SIGPIPE, no match), a pipe it can't see whole, pipefail set, no pipe, a loop
		{`go test ./... | head -40`, ""},
		{`go test ./... 2>&1 | grep FAIL`, ""},
		{`yes | head -1 && go test ./... | tail`, ""},
		{`(yes | head -1) && go test ./... | tail`, ""},
		{`echo $(ls | head -1) | tail`, ""},
		{`set -o pipefail; go test | tail`, ""},
		{`set -e; grep x f | tail -1; go build`, ""},
		{`set -eu; go test | tail`, ""},
		{`go test ./...`, ""},
		{`grep -rn TODO . | tail -5 && go build ./...`, ""}, // (a grep that finds nothing would skip the build)
		{`go test ./... | tail -3 || echo failed`, ""},
		{`for d in a b; do go test ./$d | tail -3; done`, ""},
		{`echo "a | b" && go vet`, ""},
	}
	var ins []string
	for _, c := range cases {
		ins = append(ins, c.in)
	}
	res := fixShellAll(t, ins)
	for i, c := range cases {
		got, _ := res[i]["command"].(string)
		if notes, _ := res[i]["notes"].([]any); len(notes) != 0 {
			t.Errorf("%q: notes %v", c.in, notes)
		}
		want := c.want
		if want == "" {
			want = c.in
		}
		if got != want {
			t.Errorf("%q\n got  %q\n want %q", c.in, got, want)
		}
	}
	// run: the failing check's exit is its own now, and what follows a pipe with ; still runs
	res = fixShellAll(t, []string{`false | tail -1`, `false | tail -1; echo after`})
	for i, want := range []string{"exit 1:", "exit 0:after"} {
		cmd, _ := res[i]["command"].(string)
		out, err := exec.Command("bash", "-c", cmd).Output()
		code := 0
		if ee, ok := err.(*exec.ExitError); ok {
			code = ee.ExitCode()
		}
		if got := fmt.Sprintf("exit %d:%s", code, strings.TrimSpace(string(out))); got != want {
			t.Errorf("%q: %s, want %s", cmd, got, want)
		}
	}
}
