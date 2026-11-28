// Switchboard MCP server (stdio), started by the agent harness for each session.
// Tool definitions and execution live in switchboardd; this only bridges them, plus
// reads files for `attach` (the daemon cannot see inside the container).
import fs from "node:fs";
import path from "node:path";
import readline from "node:readline";
import { ctl } from "./ctl.ts";
import { publishBranches, uncommitted } from "./git.ts";

const send = (msg: unknown) => process.stdout.write(JSON.stringify(msg) + "\n");
const reply = (id: unknown, result: unknown) => send({ jsonrpc: "2.0", id, result });
const fail = (id: unknown, code: number, message: string) => send({ jsonrpc: "2.0", id, error: { code, message } });

const MAX_ATTACH = 50 * 1024 * 1024;

function readAttachment(p: string): string {
  const real = fs.realpathSync(path.resolve("/work", p));
  if (real !== "/work" && !real.startsWith("/work/")) throw new Error("attach only works for files under /work");
  const st = fs.statSync(real);
  if (!st.isFile()) throw new Error(`${p} is not a file`);
  if (st.size > MAX_ATTACH) throw new Error("file too large (max 50 MB)");
  return fs.readFileSync(real).toString("base64");
}

async function handle(msg: any) {
  const { id, method, params } = msg;
  if (id === undefined) return; // notification
  try {
    switch (method) {
      case "initialize":
        return reply(id, {
          protocolVersion: params?.protocolVersion ?? "2025-06-18",
          capabilities: { tools: {} },
          serverInfo: { name: "switchboard", version: "0.1.0" },
        });
      case "ping":
        return reply(id, {});
      case "tools/list": {
        const r = await ctl("GET", "/tools");
        return reply(id, { tools: r.json ?? [] });
      }
      case "tools/call": {
        const name: string = params?.name;
        const args: Record<string, unknown> = { ...(params?.arguments ?? {}) };
        // Helpers start from, pushes/PRs carry, and a report points to our latest commits.
        if (name === "report") {
          // the parent merges what's committed: work left uncommitted would be lost to it
          const dirty = await uncommitted();
          if (dirty.length)
            return reply(id, {
              content: [{ type: "text", text: `Error: uncommitted changes in ${dirty.join(", ")}. Commit them first (your parent merges your branch), then report.` }],
              isError: true,
            });
        }
        if (["spawn_agent", "push_branch", "open_pull_request", "report"].includes(name)) await publishBranches();
        if (name === "attach") {
          try {
            args.data_b64 = readAttachment(String(args.path ?? ""));
          } catch (e: any) {
            return reply(id, { content: [{ type: "text", text: `Error: ${e.message}` }], isError: true });
          }
        }
        const r = await ctl("POST", "/tool", { name, args });
        const text = r.status === 200 ? String(r.json?.text ?? "") : `Error: HTTP ${r.status}`;
        return reply(id, { content: [{ type: "text", text }], isError: r.status !== 200 || !!r.json?.is_error });
      }
      default:
        return fail(id, -32601, `method not found: ${method}`);
    }
  } catch (e: any) {
    return fail(id, -32603, e?.message ?? String(e));
  }
}

const rl = readline.createInterface({ input: process.stdin });
rl.on("line", (line) => {
  if (!line.trim()) return;
  let msg: any;
  try {
    msg = JSON.parse(line);
  } catch {
    return;
  }
  void handle(msg);
});
rl.on("close", () => process.exit(0));
