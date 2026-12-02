package runner

import (
	"os/exec"
	"strings"
	"testing"
)

// shellResult and exitLine (toolcall.ts), on what OpenCode 1.19.6 sends: a completed bash
// call's rawOutput is {output, metadata: {output, exit, truncated}} (exit null when stopped,
// with the timeout said in the output); the plugin's hook gets the same metadata.
func TestShellExit(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	script := `
import { shellResult, exitLine } from "./toolcall.ts";
const timeout = "(no output)\n\n<shell_metadata>\nshell tool terminated command after exceeding timeout 700 ms. If this command is expected to take longer and is not waiting for interactive input, retry with a larger timeout value in milliseconds.\n</shell_metadata>";
console.log(JSON.stringify([
  shellResult({ output: "hello\n", metadata: { output: "hello\n", exit: 3, truncated: false } }),
  shellResult({ output: "fine\n", metadata: { output: "fine\n", exit: 0, truncated: false } }),
  shellResult({ output: timeout, metadata: { output: timeout, exit: null, truncated: false } }),
  shellResult({ output: "User aborted the command", metadata: { exit: null } }),
  shellResult({ output: "x" }),
  shellResult(undefined),
  exitLine("bash", { exit: 3 }),
  exitLine("bash", { exit: 0 }),
  exitLine("bash", { exit: null }),
  exitLine("edit", { exit: 1 }),
  exitLine(undefined, undefined),
]));
`
	cmd := exec.Command(node, "--experimental-strip-types", "--no-warnings", "--input-type=module", "-e", script)
	cmd.Dir = "."
	out, err := cmd.CombinedOutput()
	if err != nil {
		t.Fatalf("%v: %s", err, out)
	}
	want := `[{"exit":3},{"exit":0},{"exit":null,"timed_out":true},{"exit":null,"stopped":true},{},{},"\n[exit 3]","","","",""]`
	if got := strings.TrimSpace(string(out)); got != want {
		t.Errorf("got  %s\nwant %s", got, want)
	}
}
