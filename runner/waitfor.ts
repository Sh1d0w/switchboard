// wait_for: waiting in the container for what an agent would otherwise sleep for. In the live
// server's logs agents made 261 `sleep` calls (4.3 hours): a fixed sleep overshoots (one slept
// 230 s for a build that failed after 86 s) and holds back the user's messages, which reach a
// busy agent only when a tool call ends. This returns as soon as a log line matches, a port
// accepts connections or a process ends, when a log's writer has ended without the line, when
// a message arrives for the agent (the plugin then hands it over with the result), or at the
// timeout, with the log's last lines.

import fs from "node:fs";
import net from "node:net";

export type WaitArgs = { file?: unknown; pattern?: unknown; ignore_case?: unknown; port?: unknown; pid?: unknown; timeout_seconds?: unknown };
export type WaitResult = { text: string; isError: boolean };

const MAX_SECONDS = 280; // (under the agent's 300 s timeout for a Switchboard tool)
const TICK_MS = 1000;
const MAIL_EVERY = 5; // ticks between asking whether a message waits
// A log that hasn't grown for this many ticks, and that nothing has open for writing, is done:
// the job writing it ended (on 2026-12-07 agents waited out 280 s timeouts on logs that already
// ended in "Success", or in an "ERROR:" their pattern's case missed).
const QUIET_TICKS = 3;

// writing: some process in this container has file open for writing (its /proc fd links,
// and the open flags in fdinfo). null: /proc can't tell (no /proc, or the file isn't there).
export function writing(file: string): boolean | null {
  let real: string;
  try {
    real = fs.realpathSync(file);
  } catch {
    return null;
  }
  let pids: string[];
  try {
    pids = fs.readdirSync("/proc").filter((d) => /^\d+$/.test(d));
  } catch {
    return null;
  }
  for (const pid of pids) {
    let fds: string[];
    try {
      fds = fs.readdirSync(`/proc/${pid}/fd`);
    } catch {
      continue; // (gone, or not ours to read)
    }
    for (const fd of fds) {
      try {
        if (fs.readlinkSync(`/proc/${pid}/fd/${fd}`) !== real) continue;
        const m = /^flags:\s*([0-7]+)/m.exec(fs.readFileSync(`/proc/${pid}/fdinfo/${fd}`, "utf8"));
        if (!m || (parseInt(m[1], 8) & 3) !== 0) return true; // (O_WRONLY or O_RDWR; unknown counts as writing)
      } catch {}
    }
  }
  return false;
}

function lastLines(file: string, n: number): string {
  try {
    const fd = fs.openSync(file, "r");
    try {
      const size = fs.fstatSync(fd).size;
      const len = Math.min(size, 16_384);
      const buf = Buffer.alloc(len);
      fs.readSync(fd, buf, 0, len, size - len);
      // (progress bars redraw with \r: each redraw a line; every line, and the whole, kept short:
      // the agent pays for this text on every wait_for)
      const lines = buf.toString("utf8").split(/\r?\n|\r/).filter((l) => l.trim() !== "").slice(-n);
      const out = lines.map((l) => (l.length > 300 ? l.slice(0, 300) + "…" : l)).join("\n");
      return out.length > 2000 ? "…" + out.slice(-2000) : out;
    } finally {
      fs.closeSync(fd);
    }
  } catch {
    return "";
  }
}

// portOpen: the port answers on IPv4 or IPv6 loopback (a server on "localhost" may take either).
async function portOpen(port: number): Promise<boolean> {
  return (await portOpenOn("127.0.0.1", port)) || (await portOpenOn("::1", port));
}

function portOpenOn(host: string, port: number): Promise<boolean> {
  return new Promise((resolve) => {
    const s = net.connect({ host, port });
    const done = (ok: boolean) => {
      s.destroy();
      resolve(ok);
    };
    s.setTimeout(800, () => done(false));
    s.once("connect", () => done(true));
    s.once("error", () => done(false));
  });
}

function alive(pid: number): boolean {
  try {
    process.kill(pid, 0);
    return true;
  } catch (e: any) {
    return e?.code === "EPERM"; // (another user's process: there, but not ours to signal)
  }
}

// waitFor runs the wait; pending says whether a message waits for the agent.
export async function waitFor(args: WaitArgs, pending: () => Promise<boolean>, sleep = (ms: number) => new Promise((r) => setTimeout(r, ms))): Promise<WaitResult> {
  const file = typeof args.file === "string" && args.file.trim() ? args.file.trim() : "";
  const pattern = typeof args.pattern === "string" ? args.pattern : "";
  const ignoreCase = args.ignore_case === true;
  const port = Number.isInteger(args.port) ? (args.port as number) : 0;
  const pid = Number.isInteger(args.pid) ? (args.pid as number) : 0;
  const secs = Math.min(MAX_SECONDS, Math.max(1, Number.isInteger(args.timeout_seconds) ? (args.timeout_seconds as number) : 120));
  const kinds = [file ? 1 : 0, port ? 1 : 0, pid ? 1 : 0].reduce((a, b) => a + b, 0);
  if (kinds !== 1) return { text: "Error: give exactly one of file (with pattern), port or pid", isError: true };
  if (file && !pattern) return { text: "Error: file needs a pattern: the line to wait for (a regular expression)", isError: true };
  if (port && (port < 1 || port > 65535)) return { text: "Error: port must be 1 to 65535", isError: true };
  if (pid && (pid <= 1 || pid === process.pid)) return { text: "Error: not that process", isError: true };
  let re: RegExp | null = null;
  if (file) {
    try {
      re = new RegExp(pattern, ignoreCase ? "i" : "");
    } catch (e: any) {
      return { text: `Error: the pattern isn't a regular expression: ${e?.message ?? e}`, isError: true };
    }
  }
  if (file) {
    try {
      if (!fs.statSync(file).isFile()) return { text: `Error: ${file} isn't a regular file`, isError: true }; // (a FIFO would block)
    } catch {} // (not there yet: it may come)
  }
  const tail = () => (file ? `\n\nLast lines of ${file}:\n${lastLines(file, 15) || "(empty, or not there)"}` : "");
  // the log is read from its start (at most its last 16 MB): a build started with `> log`
  // wrote it afresh, and one that finished before the wait is found at once. A line that was
  // there before the wait started is said to be, with when the log last changed: the agent
  // knows whether its job started after that (a log written with >> holds earlier runs).
  let offset = 0;
  let before = 0; // the log's size when the wait started
  let changedAgo = 0; // seconds between the log's last change and the wait's start
  try {
    const st = fs.statSync(file);
    before = st.size;
    offset = Math.max(0, before - (16 << 20));
    changedAgo = Math.max(0, Math.round((Date.now() - st.mtimeMs) / 1000));
  } catch {}
  let quiet = 0; // ticks the log hasn't grown
  let carry = "";
  const t0 = Date.now();
  for (let tick = 0; ; tick++) {
    const took = Math.round((Date.now() - t0) / 1000);
    if (file) {
      try {
        const fd = fs.openSync(file, "r");
        try {
          const size = fs.fstatSync(fd).size;
          if (size < offset) [offset, carry, before] = [0, "", 0]; // (rewritten from the start)
          const len = Math.min(size - offset, 16 << 20);
          quiet = len > 0 ? 0 : quiet + 1;
          if (len > 0) {
            const buf = Buffer.alloc(len);
            fs.readSync(fd, buf, 0, len, offset);
            let pos = offset - Buffer.byteLength(carry); // (where the first line starts in the log)
            offset += len;
            const lines = (carry + buf.toString("utf8")).split("\n");
            carry = (lines.pop() ?? "").slice(-4096); // (a line without an end, kept short)
            for (const [i, l] of [...lines, carry].entries()) {
              const at = pos;
              pos += Buffer.byteLength(l) + 1;
              if (re!.test(l.replace(/\r$/, "").slice(0, 4096))) {
                const old =
                  at < before && i < lines.length
                    ? ` (already in the log when the wait started; the log last changed ${ago(changedAgo)} before: if your job started after that, this line is from an earlier run)`
                    : "";
                return { text: `Matched after ${took}s${old}: ${l.slice(0, 500)}${tail()}`, isError: false };
              }
            }
          }
        } finally {
          fs.closeSync(fd);
        }
      } catch {} // (not there yet)
      if (quiet >= QUIET_TICKS && writing(file) === false) {
        const hint = ignoreCase ? "" : " (the pattern is case-sensitive: ignore_case true matches ERROR and error alike)";
        return {
          text: `Stopped after ${took}s: nothing in this container has ${file} open for writing and it hasn't grown in ${QUIET_TICKS}s, so whatever wrote it has ended, without a line matching /${pattern}/${hint}. Its last lines show how it ended.${tail()}`,
          isError: false,
        };
      }
    }
    if (port && (await portOpen(port))) return { text: `Port ${port} accepts connections (after ${took}s).`, isError: false };
    if (pid && !alive(pid)) return { text: `Process ${pid} has ended (after ${took}s).`, isError: false };
    if (Date.now() - t0 >= secs * 1000) {
      const what = file ? `no line matching /${pattern}/ in ${file}` : port ? `port ${port} still closed` : `process ${pid} still running`;
      return { text: `Timed out after ${secs}s: ${what}. Call wait_for again to keep waiting, or look at what's wrong.${tail()}`, isError: false };
    }
    if (tick % MAIL_EVERY === MAIL_EVERY - 1 && (await pending().catch(() => false))) {
      return { text: `Stopped waiting after ${took}s: a message is waiting for you (it comes with this result or right after). Call wait_for again afterwards if you still need to.${tail()}`, isError: false };
    }
    await sleep(TICK_MS);
  }
}

function ago(secs: number): string {
  return secs < 120 ? `${secs}s` : secs < 7200 ? `${Math.round(secs / 60)} min` : `${Math.round(secs / 3600)} h`;
}
