// Workspace git runs here, inside the container: mirrors and workspaces are
// agent-writable, so the host never runs git in them.
import { execFile } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { ctl } from "./ctl.ts";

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

// The repositories with changes not yet committed: changed files, and new ones git doesn't
// ignore.
export async function uncommitted(): Promise<string[]> {
  const dirty: string[] = [];
  for (const r of REPOS) {
    const dir = path.join("/work", r.name);
    if (!fs.existsSync(path.join(dir, ".git"))) continue;
    try {
      if ((await git(["status", "--porcelain"], dir)) !== "") dirty.push(r.name);
    } catch {
      dirty.push(`${r.name} (git status failed)`); // (can't tell: not clean)
    }
  }
  return dirty;
}

// Push the chat's committed work to its branch on the mirror, so other chats and helpers
// can fetch it. Uncommitted changes stay private to the chat. Never forced: a published
// branch only moves forward (a rewrite, or a stale copy of the chat, would lose commits
// others may have built on). Returns what couldn't be published, and why.
export async function publishBranches(): Promise<string[]> {
  const problems: string[] = [];
  const tips: Record<string, string> = {};
  for (const r of REPOS) {
    const dir = path.join("/work", r.name);
    if (!fs.existsSync(path.join(dir, ".git"))) continue;
    try {
      await git(["rev-parse", "-q", "--verify", "HEAD"], dir);
    } catch {
      continue; // nothing committed yet
    }
    try {
      await git(["push", "-q", "origin", `HEAD:refs/heads/${BRANCH}`], dir);
      tips[r.name] = await git(["rev-parse", "HEAD"], dir);
    } catch (e: any) {
      problems.push(
        /rejected|non-fast-forward|fetch first/.test(e.message)
          ? `${r.name}: origin/${BRANCH} has commits your branch doesn't (rewritten history?). Merge them (git fetch origin && git merge origin/${BRANCH}) rather than rewriting published commits`
          : `${r.name}: ${e.message}`,
      );
    }
  }
  if (Object.keys(tips).length) {
    // Switchboard keeps what was published, and puts it back if another chat rewrites it
    try {
      await ctl("POST", "/published", { tips });
    } catch {}
  }
  return problems;
}
