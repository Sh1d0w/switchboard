// An OpenCode plugin (loaded from the agent config): after each tool call, the messages
// that arrived for this chat while it works (from the user, or other agents) are handed over
// with the tool's result, so a busy agent hears them now rather than when its turn ends.
import http from "node:http";
import { exitLine } from "./toolcall.ts";

// workspace: the advisor (asked by the loop guard) waits for the workspace's changes
type Interjection = { text: string; files: unknown[]; workspace: boolean };

// The server marks the messages delivered when it answers: once it has, the answer is
// read to the end (no timeout cuts it short), so a message is never lost on the way.
function interject(): Promise<Interjection> {
  const none = { text: "", files: [], workspace: false };
  return new Promise((resolve) => {
    const req = http.request({ socketPath: "/sb/sock/ctl.sock", path: "/interject", method: "POST", timeout: 5000 }, (res) => {
      req.setTimeout(0);
      const chunks: Buffer[] = [];
      res.on("data", (c: Buffer) => chunks.push(c));
      res.on("end", () => {
        try {
          const r = res.statusCode === 200 ? JSON.parse(Buffer.concat(chunks).toString()) : null;
          resolve({
            text: r?.text ? String(r.text) : "",
            files: r?.text && Array.isArray(r.files) ? r.files : [],
            workspace: r?.workspace === true,
          });
        } catch {
          resolve(none);
        }
      });
      res.on("error", () => resolve(none));
    });
    req.on("error", () => resolve(none));
    req.on("timeout", () => {
      req.destroy();
      resolve(none);
    });
    req.end();
  });
}

// The workspace's uncommitted changes, for the advisor (sent in the background: the agent
// isn't held up, and the advisor goes without them if this fails).
async function sendWorkspace(): Promise<void> {
  try {
    const { workspaceChanges } = await import("./git.ts");
    const { ctl } = await import("./ctl.ts");
    const text = await workspaceChanges().catch((e: any) => `(couldn't read: ${e?.message ?? e})`);
    await ctl("POST", "/workspace", { text });
  } catch {}
}

// The user's attachments land in /work before the agent reads about them. Saving them can
// fail; the messages still go through, with a note.
async function save(files: unknown[]): Promise<string> {
  if (files.length === 0) return "";
  try {
    const { saveFiles } = await import("./ctl.ts");
    return await saveFiles(files as any);
  } catch (e: any) {
    return `\n\n[The attached files could not be saved: ${e?.message ?? e}]`;
  }
}

// What the shell fixes changed (shellfix.ts), by call, said with that call's result.
const fixed = new Map<string, string[]>();

export const SwitchboardMessages = async () => ({
  "tool.execute.before": async (input: { tool?: unknown; callID?: string } | undefined, output: { args?: any }) => {
    // (without a call id the note couldn't be said: then nothing is changed)
    if (input?.tool !== "bash" || !input.callID || typeof output?.args?.command !== "string") return;
    try {
      const { fixShell, checkSyntax } = await import("./shellfix.ts");
      const r = fixShell(output.args.command);
      if (r.command === output.args.command || !(await checkSyntax(r.command))) return; // (a rewrite bash doesn't read: the command as written)
      output.args.command = r.command;
      if (fixed.size > 200) fixed.clear(); // (calls whose result never came: denied, aborted)
      if (r.notes.length) fixed.set(input.callID, r.notes);
    } catch {} // (a fix that fails leaves the command as the agent wrote it)
  },
  "tool.execute.after": async (input: { tool?: unknown; callID?: string } | undefined, output: { output?: unknown; metadata?: any }) => {
    const notes = input?.callID ? fixed.get(input.callID) : undefined;
    if (input?.callID) fixed.delete(input.callID);
    // Messages are taken (and marked delivered) only when this result can carry them;
    // otherwise they wait for the next step, or the next turn.
    if (!output || typeof output.output !== "string") return;
    if (notes) output.output += "\n\n" + notes.join("\n");
    // A failed shell command says so: the model reads only its output, not its exit code.
    output.output += exitLine(input?.tool, output.metadata);
    const { text, files, workspace } = await interject();
    if (workspace) void sendWorkspace();
    if (text) output.output += text + (await save(files));
  },
});
