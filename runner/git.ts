// Workspace git runs here, inside the container: mirrors and workspaces are
// agent-writable, so the host never runs git in them.
import { execFile } from "node:child_process";
import fs from "node:fs";
import path from "node:path";

const BRANCH = process.env.SB_BRANCH ?? "";
const REPOS: { name: string; base?: string; upstream?: boolean }[] = JSON.parse(process.env.SB_REPOS || "[]");

function git(args: string[], cwd = "/work"): Promise<string> {
  return new Promise((resolve, reject) =>
    execFile("git", args, { cwd, timeout: 120_000, maxBuffer: 4 << 20 }, (err, stdout, stderr) =>
      err ? reject(new Error(`git ${args.join(" ")}: ${String(stderr || err.message).trim()}`)) : resolve(stdout.trim()),
    ),
  );
}

async function verify(ref: string, dir: string): Promise<boolean> {
  try {
    await git(["rev-parse", "-q", "--verify", ref], dir);
    return true;
  } catch {
    return false;
  }
}

// Clone missing repos from the project mirrors and put each on the chat's branch. Repos with
// a real remote also get it as the read-only `upstream` remote. A chat whose branch is already
// published (reopened after its workspace was freed) continues from it; a new helper starts
// from its parent's latest published branch, everyone else from upstream's default branch.
export async function prepareWorkspace(): Promise<string[]> {
  const problems: string[] = [];
  for (const r of REPOS) {
    const dir = path.join("/work", r.name);
    try {
      if (!fs.existsSync(path.join(dir, ".git"))) {
        await git(["clone", "-q", "--", `/sb/repos/${r.name}.git`, dir]);
        await ensureUpstreamRemote(r, dir);
        let start = "HEAD";
        if (BRANCH && (await verify(`origin/${BRANCH}`, dir))) start = `origin/${BRANCH}`;
        else if (r.base && (await verify(`origin/${r.base}`, dir))) start = `origin/${r.base}`;
        else if (r.upstream && (await verify("upstream/HEAD", dir))) start = "upstream/HEAD";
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

// Adds (or repairs) the read-only `upstream` remote and fetches it, including which branch
// is the default (upstream/HEAD), so existing workspaces get it too.
async function ensureUpstreamRemote(r: { name: string; upstream?: boolean }, dir: string) {
  if (!r.upstream) return;
  const url = `/sb/upstream/${r.name}.git`;
  try {
    await git(["remote", "set-url", "upstream", url], dir);
  } catch {
    await git(["remote", "add", "upstream", url], dir);
  }
  await git(["fetch", "-q", "--prune", "upstream"], dir);
  try {
    await git(["remote", "set-head", "upstream", "-a"], dir);
  } catch {}
}

// Bring the read-only upstream copy up to date in each workspace (fast, local).
export async function fetchUpstream(): Promise<void> {
  for (const r of REPOS) {
    const dir = path.join("/work", r.name);
    if (!fs.existsSync(path.join(dir, ".git"))) continue;
    try {
      await ensureUpstreamRemote(r, dir);
    } catch {}
  }
}

// The repositories with changes to tracked files not yet committed (untracked files, often
// build output, don't count).
export async function uncommitted(): Promise<string[]> {
  const dirty: string[] = [];
  for (const r of REPOS) {
    const dir = path.join("/work", r.name);
    if (!fs.existsSync(path.join(dir, ".git"))) continue;
    try {
      if ((await git(["status", "--porcelain", "--untracked-files=no"], dir)) !== "") dirty.push(r.name);
    } catch {}
  }
  return dirty;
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
