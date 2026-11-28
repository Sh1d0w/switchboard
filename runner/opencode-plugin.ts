// An OpenCode plugin (loaded from the agent config): after each tool call, the messages
// that arrived for this chat while it works (from the user, or other agents) are handed over
// with the tool's result, so a busy agent hears them now rather than when its turn ends.
import http from "node:http";

type Interjection = { text: string; files: unknown[] };

// The server marks the messages delivered when it answers: once it has, the answer is
// read to the end (no timeout cuts it short), so a message is never lost on the way.
function interject(): Promise<Interjection> {
  const none = { text: "", files: [] };
  return new Promise((resolve) => {
    const req = http.request({ socketPath: "/sb/sock/ctl.sock", path: "/interject", method: "POST", timeout: 5000 }, (res) => {
      req.setTimeout(0);
      const chunks: Buffer[] = [];
      res.on("data", (c: Buffer) => chunks.push(c));
      res.on("end", () => {
        try {
          const r = res.statusCode === 200 ? JSON.parse(Buffer.concat(chunks).toString()) : null;
          resolve(r?.text ? { text: String(r.text), files: Array.isArray(r.files) ? r.files : [] } : none);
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

export const SwitchboardMessages = async () => ({
  "tool.execute.after": async (_input: unknown, output: { output?: unknown }) => {
    // Messages are taken (and marked delivered) only when this result can carry them;
    // otherwise they wait for the next step, or the next turn.
    if (!output || typeof output.output !== "string") return;
    const { text, files } = await interject();
    if (text) output.output += text + (await save(files));
  },
});
