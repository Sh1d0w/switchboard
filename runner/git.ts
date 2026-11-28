// Workspace git runs here, inside the container: mirrors and workspaces are
// agent-writable, so the host never runs git in them.
import { execFile } from "node:child_process";
import fs from "node:fs";
import path from "node:path";

const BRANCH = process.env.SB_BRANCH ?? "";
const REPOS: { name: string; base?: string }[] = JSON.parse(process.env.SB_REPOS || "[]");

function git(args: string[], cwd = "/work"): Promise<string> {
  return new Promise((resolve, reject) =>
    execFile("git", args, { cwd, timeout: 120_000, maxBuffer: 4 << 20 }, (err, stdout, stderr) =>
      err ? reject(new Error(`git ${args.join(" ")}: ${String(stderr || err.message).trim()}`)) : resolve(stdout.trim()),
    ),
  );
}

// Clone missing repos from the project mirrors and put each on the chat's branch.
// Helpers start from their parent's latest published branch.
export async function prepareWorkspace(): Promise<string[]> {
  const problems: string[] = [];
  for (const r of REPOS) {
    const dir = path.join("/work", r.name);
    try {
      if (!fs.existsSync(path.join(dir, ".git"))) {
        await git(["clone", "-q", "--", `/sb/repos/${r.name}.git`, dir]);
        let start = "HEAD";
        if (r.base) {
          try {
            await git(["rev-parse", "-q", "--verify", `origin/${r.base}`], dir);
            start = `origin/${r.base}`;
          } catch {}
        }
        await git(["checkout", "-q", "-B", BRANCH, start], dir);
        await git(["config", "user.name", `Switchboard agent ${process.env.SB_THREAD}`], dir);
        await git(["config", "user.email", `${process.env.SB_THREAD}@switchboard.local`], dir);
      }
    } catch (e: any) {
      problems.push(`${r.name}: ${e.message}`);
    }
  }
  return problems;
}

// Push the chat's committed work to its branch on the mirror, so other chats and
// helpers can fetch it. Uncommitted changes stay private to the chat.
export async function publishBranches(): Promise<void> {
  for (const r of REPOS) {
    const dir = path.join("/work", r.name);
    if (!fs.existsSync(path.join(dir, ".git"))) continue;
    try {
      await git(["rev-parse", "-q", "--verify", "HEAD"], dir);
      await git(["push", "-q", "origin", `+HEAD:refs/heads/${BRANCH}`], dir);
    } catch {}
  }
}
