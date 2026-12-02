// How a shell command ended, from what OpenCode (1.19) reports of its bash tool: the tool's
// result carries metadata {output, exit, truncated}, exit being null when the command was
// stopped (it timed out, or was aborted); ACP passes that on as the update's rawOutput
// ({output, metadata}). The model only reads the output, without the exit code.

const SHELL = new Set(["bash", "shell"]);

// shellResult: what the runner adds to a finished shell tool call for Switchboard (the report's
// header and its gate read it). Nothing when OpenCode said nothing of the exit.
// stopped: the exit is null without the timeout's words (aborted, or OpenCode put it some other
// way): the server takes such a run as showing nothing, like a timeout.
export function shellResult(rawOutput: any): { exit?: number | null; timed_out?: boolean; stopped?: boolean } {
  const meta = rawOutput?.metadata;
  if (!meta || typeof meta !== "object" || !("exit" in meta)) return {};
  const exit = typeof meta.exit === "number" ? meta.exit : null;
  // (OpenCode says so in the output: "shell tool terminated command after exceeding timeout")
  if (exit === null && /terminated command after exceeding timeout/.test(String(rawOutput?.output ?? ""))) return { exit, timed_out: true };
  return exit === null ? { exit, stopped: true } : { exit };
}

// exitLine: the line the agent's plugin appends to a shell command's output when it failed,
// so the model sees the failure plainly (a passing command gets nothing).
export function exitLine(tool: unknown, metadata: any): string {
  if (!SHELL.has(String(tool ?? "").toLowerCase())) return "";
  const exit = metadata?.exit;
  return typeof exit === "number" && exit !== 0 ? `\n[exit ${exit}]` : "";
}
