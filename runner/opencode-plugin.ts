// An OpenCode plugin (loaded from the agent config): after each tool call, the messages
// that arrived for this chat while it works (from the user, or other agents) are handed over
// with the tool's result, so a busy agent hears them now rather than when its turn ends.
import http from "node:http";

function interject(): Promise<string> {
  return new Promise((resolve) => {
    const req = http.request({ socketPath: "/sb/sock/ctl.sock", path: "/interject", method: "POST", timeout: 5000 }, (res) => {
      const chunks: Buffer[] = [];
      res.on("data", (c: Buffer) => chunks.push(c));
      res.on("end", () => {
        try {
          resolve(res.statusCode === 200 ? (JSON.parse(Buffer.concat(chunks).toString()).text ?? "") : "");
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
    const text = await interject();
    if (text && output && typeof output.output === "string") output.output += text;
  },
});
