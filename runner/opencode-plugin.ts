// An OpenCode plugin (loaded from the agent config): after each tool call, the messages
// that arrived for this chat while it works (from the user, or other agents) are handed over
// with the tool's result, so a busy agent hears them now rather than when its turn ends.
import http from "node:http";
import { saveFiles } from "./ctl.ts";

function interject(): Promise<string> {
  return new Promise((resolve) => {
    const req = http.request({ socketPath: "/sb/sock/ctl.sock", path: "/interject", method: "POST", timeout: 5000 }, (res) => {
      const chunks: Buffer[] = [];
      res.on("data", (c: Buffer) => chunks.push(c));
      res.on("end", async () => {
        try {
          if (res.statusCode !== 200) return resolve("");
          const r = JSON.parse(Buffer.concat(chunks).toString());
          // files the user attached land in /work before the agent reads about them
          resolve(r.text ? r.text + (await saveFiles(r.files)) : "");
        } catch {
          resolve("");
        }
      });
    });
    req.on("error", () => resolve(""));
    req.on("timeout", () => {
      req.destroy();
      resolve("");
    });
    req.end();
  });
}

export const SwitchboardMessages = async () => ({
  "tool.execute.after": async (_input: unknown, output: { output?: unknown }) => {
    // Messages are taken (and marked delivered) only when this result can carry them;
    // otherwise they wait for the next step, or the next turn.
    if (!output || typeof output.output !== "string") return;
    const text = await interject();
    if (text) output.output += text;
  },
});
