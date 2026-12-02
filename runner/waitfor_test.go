package runner

import (
	"encoding/json"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// wait_for (waitfor.ts), run by Node: a log line written later, a port that opens later, a
// process that ends, a timeout with the log's last lines, a message that ends the wait, and
// arguments it refuses.
func TestWaitFor(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	dir := t.TempDir()
	log := filepath.Join(dir, "build.log")
	script := `
import fs from "node:fs";
import net from "node:net";
import { spawn } from "node:child_process";
import { waitFor } from "./waitfor.ts";
const log = ` + "`" + log + "`" + `;
const no = async () => false;
const out = {};
fs.writeFileSync(log, "> Task :compile\n");
setTimeout(() => fs.appendFileSync(log, "> Task :test\nBUILD SUCCESSFUL in 3s\n"), 1500);
out.file = await waitFor({ file: log, pattern: "BUILD (SUCCESSFUL|FAILED)", timeout_seconds: 10 }, no);
const srv = net.createServer();
setTimeout(() => srv.listen(0, "127.0.0.1"), 1200);
await new Promise((r) => setTimeout(r, 1300));
out.port = await waitFor({ port: srv.address().port, timeout_seconds: 10 }, no);
srv.close();
const p = spawn("sleep", ["1.5"]);
out.pid = await waitFor({ pid: p.pid, timeout_seconds: 10 }, no);
out.timeout = await waitFor({ file: log, pattern: "never-there", timeout_seconds: 2 }, no);
out.mail = await waitFor({ file: log, pattern: "never-there", timeout_seconds: 60 }, async () => true);
out.none = await waitFor({}, no);
out.two = await waitFor({ port: 80, pid: 5 }, no);
out.nopattern = await waitFor({ file: log }, no);
out.badre = await waitFor({ file: log, pattern: "(" }, no);
console.log(JSON.stringify(out));
`
	cmd := exec.Command(node, "--experimental-strip-types", "--no-warnings", "--input-type=module", "-e", script)
	cmd.Dir = "."
	raw, err := cmd.CombinedOutput()
	if err != nil {
		t.Fatalf("%v: %s", err, raw)
	}
	var out map[string]struct {
		Text    string
		IsError bool
	}
	if err := json.Unmarshal(raw, &out); err != nil {
		t.Fatalf("%v: %s", err, raw)
	}
	check := func(k string, isErr bool, want ...string) {
		t.Helper()
		r := out[k]
		if r.IsError != isErr {
			t.Errorf("%s: error=%v: %s", k, r.IsError, r.Text)
		}
		for _, w := range want {
			if !strings.Contains(r.Text, w) {
				t.Errorf("%s: no %q in %q", k, w, r.Text)
			}
		}
	}
	check("file", false, "Matched after ", "s: BUILD SUCCESSFUL in 3s", "Last lines of", "> Task :test")
	check("port", false, "accepts connections")
	check("pid", false, "has ended")
	check("timeout", false, "Timed out after 2s: no line matching /never-there/", "BUILD SUCCESSFUL in 3s")
	check("mail", false, "Stopped waiting after", "a message arrived for you")
	check("none", true, "exactly one of")
	check("two", true, "exactly one of")
	check("nopattern", true, "needs a pattern")
	check("badre", true, "isn't a regular expression")
	if strings.Contains(out["mail"].Text, "after 60") {
		t.Error("the message didn't end the wait early")
	}
}
