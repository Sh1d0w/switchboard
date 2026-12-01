// The work tree's fingerprint: what Switchboard reads to tell which tool calls changed the
// repositories' files (the report's run line, the progress watchdog). Guessing it from shell
// commands misread them both ways (a quoted ">" taken for a redirect, sys.stdout.write for a
// file write, a git merge run with -C missed), so after a tool call that may touch files the
// runner asks git: per repository, `git add -A` into an index of the runner's own (outside the
// work tree; a copy of the repository's index the first time, for its stat cache) and `git
// write-tree`. That is the exact content of tracked and untracked files git doesn't ignore:
// a commit doesn't change it, a file under /tmp, /work/.scratch or in .gitignore isn't in it,
// and only files whose stat changed are read again. When it changed, the paths that did come
// with it (git diff-tree), so the server can leave out documentation and build output.
//
// It is capped (CAP_MS for all repositories): past that the call gets `tree_skipped` with
// the reason instead, and after OFF_AFTER of those in a row the runner stops fingerprinting
// for the session (`tree_skipped` on every call says so); the server then falls back to
// reading the commands. Measured (TestWorkTreeBench): on a clone of Switchboard (~800 files)
// 7 ms with nothing changed, 10 ms after an edit; on 30,000 files 24 and 41 ms.
import { execFile } from "node:child_process";
import crypto from "node:crypto";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";

export const CAP_MS = 1000;
const OFF_AFTER = 2;
const MAX_PATHS = 100;

export type Repo = { name: string; dir: string };
export type TreeState = { tree?: string; tree_changed?: string[]; tree_more?: number; tree_skipped?: string };

function git(args: string[], cwd: string, timeout: number, index?: string): Promise<string> {
  const env = index ? { ...process.env, GIT_INDEX_FILE: index } : process.env;
  return new Promise((resolve, reject) =>
    execFile("git", ["-c", "core.fsmonitor=false", ...args], { cwd, env, timeout: Math.max(1, timeout), maxBuffer: 4 << 20 }, (err, stdout, stderr) =>
      err ? reject(Object.assign(new Error(String(stderr || err.message).trim()), { killed: (err as any).killed })) : resolve(stdout.trim()),
    ),
  );
}

export class WorkTree {
  private prev = new Map<string, string>(); // repository → its last tree
  private slow = 0; // fingerprints over the cap in a row
  private off = ""; // why fingerprinting stopped for the session
  private queue: Promise<unknown> = Promise.resolve();
  private repos: () => Repo[];
  private tmp: string;
  private cap: number;

  constructor(repos: () => Repo[], tmp = path.join(os.tmpdir(), `sb-tree-${process.pid}`), cap = CAP_MS) {
    this.repos = repos;
    this.tmp = tmp;
    this.cap = cap;
  }

  // fingerprint, one at a time (calls that finish together would share the indexes)
  fingerprint(): Promise<TreeState> {
    const p = this.queue.then(() => this.compute());
    this.queue = p.catch(() => {});
    return p;
  }

  private async compute(): Promise<TreeState> {
    if (this.off) return { tree_skipped: this.off };
    const start = Date.now();
    const lines: string[] = [];
    const changed: string[] = [];
    let more = 0;
    try {
      fs.mkdirSync(this.tmp, { recursive: true, mode: 0o700 });
      for (const r of this.repos()) {
        if (!fs.existsSync(path.join(r.dir, ".git"))) continue;
        const left = () => this.cap - (Date.now() - start);
        const index = path.join(this.tmp, `${r.name}.index`);
        fs.rmSync(index + ".lock", { force: true }); // (left by a run that was cut off)
        if (!fs.existsSync(index)) {
          try {
            fs.copyFileSync(path.join(r.dir, ".git", "index"), index);
          } catch {} // (none yet: everything is read once)
        }
        await git(["add", "-A", "--ignore-errors", "--", "."], r.dir, left(), index).catch((e) => {
          if (e.killed) throw e; // (--ignore-errors: an unreadable file is left out, the rest goes on)
        });
        const tree = await git(["write-tree"], r.dir, left(), index);
        const before = this.prev.get(r.name);
        if (before && before !== tree) {
          const names = await git(["diff-tree", "-r", "--name-only", "--no-renames", before, tree], r.dir, left()).catch((e) => {
            if (e.killed) throw e;
            return "";
          });
          for (const n of names.split("\n")) {
            if (!n) continue;
            if (changed.length < MAX_PATHS) changed.push(`${r.name}/${n}`);
            else more++;
          }
          if (!names) more++; // (couldn't tell which: counts as a change of code)
        }
        this.prev.set(r.name, tree);
        lines.push(`${r.name} ${tree}`);
      }
    } catch (e: any) {
      this.prev.clear(); // (what's known may be stale now: the next one says nothing of what changed)
      const why = e?.killed ? `the work tree's fingerprint took over ${this.cap} ms` : `git failed: ${String(e?.message ?? e).slice(0, 200)}`;
      if (e?.killed && ++this.slow >= OFF_AFTER) this.off = `${why} ${OFF_AFTER} times; off for this session`;
      return { tree_skipped: why };
    }
    this.slow = 0;
    if (!lines.length) return {};
    const out: TreeState = { tree: crypto.createHash("sha256").update(lines.join("\n")).digest("hex").slice(0, 24) };
    if (changed.length) out.tree_changed = changed;
    if (more) out.tree_more = more;
    return out;
  }
}

// Tool calls that can't change files (OpenCode's kinds; Switchboard's own tools work on the
// server): no fingerprint after them.
const NO_FILES = new Set(["read", "search", "fetch", "think"]);
export function mayTouchFiles(kind: unknown, title: unknown): boolean {
  return !NO_FILES.has(String(kind ?? "")) && !/^switchboard_/.test(String(title ?? ""));
}
