// design_kit: the app's real design, for a design canvas (answered in the container, like
// wait_for). A canvas drawn from memory looks like a mockup: a CSS-bar logo, grey squares for
// icons, a guessed font. Without html it surveys a repository: framework, styling, tokens,
// fonts, logos, icon set, components to copy. With html (a canvas source the agent wrote) it
// builds the design into it: the repository's own CSS compiled for the classes the artboards
// use (Tailwind v4 or v3, else the app's stylesheets), its fonts as data: URLs, and every
// <i data-icon="name"> and <img data-asset="path"> replaced by the real icon or file.
import fs from "node:fs";
import path from "node:path";
import { pathToFileURL } from "node:url";
import { createRequire } from "node:module";

const WORK = process.env.SB_WORK_DIR || "/work"; // (tests point it elsewhere)
const SKIP = new Set(["node_modules", ".git", ".next", "dist", "build", "out", "vendor", "storage", ".astro", ".svelte-kit", "coverage", ".turbo", ".cache", "target"]);
const MAX_ASSET = 400 << 10;
const MAX_FONTS = 900 << 10;

type Result = { text: string; isError: boolean };

function walk(dir: string, depth: number, out: string[], max = 4000) {
  if (depth < 0 || out.length >= max) return;
  let ents: fs.Dirent[] = [];
  try {
    ents = fs.readdirSync(dir, { withFileTypes: true });
  } catch {
    return;
  }
  for (const e of ents) {
    if (out.length >= max) return;
    const p = path.join(dir, e.name);
    if (e.isDirectory()) {
      if (!SKIP.has(e.name) && !e.name.startsWith(".")) walk(p, depth - 1, out, max);
    } else out.push(p);
  }
}

function readJSON(p: string): any {
  try {
    return JSON.parse(fs.readFileSync(p, "utf8"));
  } catch {
    return null;
  }
}

function repoDir(repo: unknown): string | Result {
  const dirs = fs
    .readdirSync(WORK, { withFileTypes: true })
    .filter((d) => !d.name.startsWith(".") && (d.isDirectory() || (d.isSymbolicLink() && fs.statSync(path.join(WORK, d.name), { throwIfNoEntry: false })?.isDirectory())))
    .map((d) => d.name);
  const r = String(repo ?? "").trim();
  if (!r) {
    if (dirs.length === 1) return path.join(WORK, dirs[0]);
    return { text: `Name the repository: repo is one of ${dirs.join(", ")} (a folder of ${WORK}).`, isError: true };
  }
  const p = path.join(WORK, r.replace(/^\/work(\/|$)/, "").replace(/^\/+/, "") || "."); // (/work/x and x alike)
  if (!path.resolve(p).startsWith(WORK + "/")) return { text: `repo is a folder of ${WORK}: ${dirs.join(", ")}.`, isError: true };
  if (!fs.existsSync(p)) return { text: `No ${p}. Repositories here: ${dirs.join(", ")}.`, isError: true };
  return p;
}

// the package.json that owns the styles (a monorepo's app, else the root)
function pkgDirs(root: string): string[] {
  const files: string[] = [];
  walk(root, 3, files);
  return files.filter((f) => path.basename(f) === "package.json").map((f) => path.dirname(f)).sort((a, b) => a.length - b.length);
}

function deps(dir: string): Record<string, string> {
  const p = readJSON(path.join(dir, "package.json")) ?? {};
  return { ...(p.dependencies ?? {}), ...(p.devDependencies ?? {}) };
}

function cssFiles(root: string): string[] {
  const files: string[] = [];
  walk(root, 6, files);
  return files.filter((f) => /\.(css|scss|pcss|postcss)$/.test(f));
}

// the app's own stylesheets: those under its source folders (not an old export or the docs'),
// else all of them
function appCSS(root: string): string[] {
  const all = cssFiles(root);
  const app = all.filter((f) => /^(src|app|styles?|resources|assets|css|static|public\/css)\//.test(path.relative(root, f)));
  return app.length ? app : all;
}

// the stylesheet Tailwind starts from, if any
function tailwindEntry(root: string): { file: string; v: 3 | 4 } | null {
  for (const f of cssFiles(root)) {
    let s = "";
    try {
      s = fs.readFileSync(f, "utf8");
    } catch {
      continue;
    }
    if (/@import\s+["']tailwindcss["']/.test(s)) return { file: f, v: 4 };
    if (/@tailwind\s+(base|components|utilities)/.test(s)) return { file: f, v: 3 };
  }
  return null;
}

// the design's tokens: Tailwind's entry and the stylesheets it imports first (the app's own),
// else the app's stylesheets under its source folders
function tokens(root: string): { name: string; value: string }[] {
  const out: { name: string; value: string }[] = [];
  const seen = new Set<string>();
  const entry = tailwindEntry(root);
  let files: string[] = [];
  if (entry) {
    files.push(entry.file);
    for (const m of fs.readFileSync(entry.file, "utf8").matchAll(/@import\s+["'](\.{1,2}\/[^"']+)["']/g)) files.push(path.resolve(path.dirname(entry.file), m[1]));
  }
  if (!files.length) files = appCSS(root);
  for (const f of files.slice(0, 60)) {
    let s = "";
    try {
      s = fs.readFileSync(f, "utf8");
    } catch {
      continue;
    }
    for (const m of s.matchAll(/(--[\w-]+)\s*:\s*([^;{}]+);/g)) {
      const name = m[1], value = m[2].trim().replace(/\s+/g, " ");
      if (seen.has(name) || /^--tw-/.test(name) || value.length > 120) continue;
      seen.add(name);
      out.push({ name, value });
    }
  }
  return out;
}

function logos(root: string): { file: string; size: number }[] {
  const files: string[] = [];
  walk(root, 6, files);
  const pub = /^(public|static|assets|src|app|resources|images|img)\//;
  const all = files.filter((f) => /\.(svg|png|webp|jpe?g)$/i.test(f) && /(logo|brand|wordmark|logotype)/i.test(path.relative(root, f)));
  const preferred = all.filter((f) => pub.test(path.relative(root, f)));
  return (preferred.length ? preferred : all)
    .filter((f) => !/\/logos\//i.test(f) || /\/brand\//i.test(f)) // (a "logos" folder is usually customers')
    .map((f) => ({ file: f, size: fs.statSync(f).size }))
    .filter((x) => x.size <= MAX_ASSET)
    .sort((a, b) => score(b.file) - score(a.file))
    .slice(0, 8);
  function score(f: string) {
    return (/\.svg$/i.test(f) ? 2 : 0) + (/brand/i.test(f) ? 2 : 0) + (/\/logo\.\w+$/i.test(f) ? 3 : 0) + (/dark|white|inverse/i.test(f) ? -1 : 0);
  }
}

const ICON_LIBS: [string, string][] = [
  ["lucide-react", "lucide"], ["lucide-vue-next", "lucide"], ["lucide-svelte", "lucide"], ["lucide", "lucide"], ["lucide-static", "lucide"],
  ["@tabler/icons-react", "tabler"], ["@tabler/icons", "tabler"], ["@heroicons/react", "heroicons"], ["@phosphor-icons/react", "phosphor"],
  ["react-icons", "react-icons"], ["@mdi/js", "mdi"], ["@iconify/react", "iconify"],
];

// the app's own icon code: an Icon component, an icons map, an icon font's stylesheet
function iconFiles(root: string): string[] {
  const files: string[] = [];
  walk(root, 6, files);
  return files
    .map((f) => path.relative(root, f))
    .filter((f) => /(^|\/)([\w-]*Icons?|icons?|icon-?set|sprite)\.(tsx|jsx|ts|js|vue|svelte|astro|svg|css)$/i.test(f) && !/\.(test|spec|stories)\./.test(f))
    .slice(0, 8);
}

function components(root: string): string[] {
  const files: string[] = [];
  walk(root, 6, files);
  return files
    .filter((f) => /\/(components?|ui|atoms|molecules|layouts?)\//i.test(f) && /\.(tsx|jsx|vue|svelte|astro|blade\.php)$/.test(f))
    .map((f) => path.relative(root, f))
    .slice(0, 60);
}

function survey(root: string): Result {
  const lines: string[] = [`Design kit for ${root}:`];
  const pkgs = pkgDirs(root);
  const all: Record<string, string> = {};
  for (const d of pkgs) Object.assign(all, deps(d));
  const fw = ["next", "astro", "nuxt", "@sveltejs/kit", "vue", "react", "@angular/core", "solid-js"].filter((k) => all[k]);
  lines.push(`- Framework: ${fw.join(", ") || (fs.existsSync(path.join(root, "artisan")) ? "Laravel (Blade)" : "not found in package.json")}`);
  const tw = tailwindEntry(root);
  lines.push(
    tw
      ? `- Styling: Tailwind v${tw.v}, from ${path.relative(root, tw.file)}. Copy the real class names from the components: design_kit compiles exactly those.`
      : `- Styling: no Tailwind; the app's stylesheets (${appCSS(root).slice(0, 6).map((f) => path.relative(root, f)).join(", ") || "none found"}) go in as they are.`,
  );
  const nm = pkgs.some((d) => fs.existsSync(path.join(d, "node_modules")));
  if (!nm && Object.keys(all).length) lines.push(`- node_modules is missing: run the install (npm ci, pnpm i…) in the repository first, or the CSS can't be compiled and the fonts and icons aren't there.`);
  const tk = tokens(root);
  const colors = tk.filter((t) => /^(#[0-9a-f]{3,8}\b|rgb|hsl|oklch|oklab|color\()/i.test(t.value) || /color|bg|brand|primary|accent/i.test(t.name));
  const fonts = tk.filter((t) => /font/i.test(t.name) && !/size|weight|feature/i.test(t.name));
  const radii = tk.filter((t) => /radius|rounded/i.test(t.name));
  if (colors.length) lines.push(`- Colours (${colors.length}): ${colors.slice(0, 40).map((t) => `${t.name}: ${t.value}`).join("; ")}${colors.length > 40 ? "; …" : ""}`);
  if (fonts.length) lines.push(`- Fonts: ${fonts.slice(0, 8).map((t) => `${t.name}: ${t.value}`).join("; ")}`);
  const fontPkgs = Object.keys(all).filter((k) => k.startsWith("@fontsource"));
  if (fontPkgs.length) lines.push(`- Font files: ${fontPkgs.join(", ")} (design_kit embeds them)`);
  if (radii.length) lines.push(`- Radii: ${radii.slice(0, 8).map((t) => `${t.name}: ${t.value}`).join("; ")}`);
  const lg = logos(root);
  lines.push(
    lg.length
      ? `- Logos: ${lg.map((l) => `${path.relative(root, l.file)} (${(l.size / 1024).toFixed(1)} KB)`).join(", ")}. Use one as <img data-asset="${path.relative(root, lg[0].file)}" alt="…" style="height:32px">.`
      : `- Logos: none found by name (look in public/, static/ or assets/; any image works as <img data-asset="path/in/repo" alt="…">).`,
  );
  const icons = ICON_LIBS.filter(([k]) => all[k]).map(([k, s]) => `${k} (${s})`);
  const own = iconFiles(root);
  if (icons.length)
    lines.push(
      `- Icons: ${icons.join(", ")}. Write <i data-icon="chevron-down" class="…"></i> with the name the code imports in kebab-case (ChevronDown is "chevron-down"; @mdi/js mdiAccount is "mdi:account"; tabler: "tabler:bell"): design_kit puts in the real SVG.`,
    );
  else
    lines.push(
      `- Icons: no icon package, so data-icon won't work here: the app draws its own${own.length ? ` (${own.join(", ")})` : ""}. Read that and copy the <svg> it renders (or its icon-font markup) into the artboard.`,
    );
  if (own.length && icons.length) lines.push(`- The app's own icon files: ${own.join(", ")}`);
  const comps = components(root);
  if (comps.length) lines.push(`- Components to copy markup from (read them, keep their class names and copy): ${comps.slice(0, 40).join(", ")}${comps.length > 40 ? ", …" : ""}`);
  lines.push(
    "",
    "Next: write the canvas source to a file (e.g. /work/.scratch/canvas.html): <meta name=\"switchboard-canvas\" content=\"1\">, a <title>, then one <section class=\"artboard\" …> per screen with the real markup, copy and classes. " +
      `Then call design_kit with repo and html set to that file: it builds the real CSS, fonts, icons and images into a copy beside it (canvas.built.html). Then artifact_create with kind "html" and file set to the built copy.`,
  );
  return { text: lines.join("\n"), isError: false };
}

// ---- building ------------------------------------------------------------------------

function classTokens(html: string): string[] {
  const set = new Set<string>();
  for (const m of html.matchAll(/\bclass(?:Name)?\s*=\s*("([^"]*)"|'([^']*)')/g)) for (const c of (m[2] ?? m[3] ?? "").split(/\s+/)) if (c) set.add(c);
  return [...set];
}

// Tailwind runs in a child process: it loads the repository's code (its config and plugins),
// which must not hang or crash the runner
const COMPILE_TIMEOUT = 120_000;

async function compileTailwind(root: string, entry: { file: string; v: 3 | 4 }, html: string): Promise<{ css: string; note: string }> {
  const { spawn } = await import("node:child_process");
  const candidates = classTokens(html);
  const job = JSON.stringify({ root, entry, html, candidates });
  const out = await new Promise<{ code: number | null; stdout: string; stderr: string }>((resolve) => {
    const p = spawn(process.execPath, ["--experimental-strip-types", "--no-warnings", import.meta.filename, "__compile"], { cwd: path.dirname(entry.file), stdio: ["pipe", "pipe", "pipe"] });
    const so: Buffer[] = [], se: Buffer[] = [];
    p.stdout.on("data", (b) => so.push(b));
    p.stderr.on("data", (b) => se.push(b));
    const timer = setTimeout(() => p.kill("SIGKILL"), COMPILE_TIMEOUT);
    p.on("close", (code) => {
      clearTimeout(timer);
      resolve({ code, stdout: Buffer.concat(so).toString("utf8"), stderr: Buffer.concat(se).toString("utf8") });
    });
    p.on("error", (e) => resolve({ code: -1, stdout: "", stderr: String(e) }));
    p.stdin.end(job);
  });
  if (out.code !== 0) {
    const why = out.code === null ? `it ran over ${COMPILE_TIMEOUT / 1000} s` : out.stderr.trim().split("\n").slice(-6).join("\n") || `exit ${out.code}`;
    throw new Error(why);
  }
  return { css: out.stdout, note: `Tailwind v${entry.v}: compiled for ${candidates.length} class names` };
}

// the child: compiles and writes the CSS to stdout
async function compileChild() {
  const chunks: Buffer[] = [];
  for await (const c of process.stdin) chunks.push(c as Buffer);
  const { root, entry, html, candidates } = JSON.parse(Buffer.concat(chunks).toString("utf8"));
  const req = createRequire(entry.file);
  const load = async (name: string) => {
    try {
      return await import(pathToFileURL(req.resolve(name)).href);
    } catch {
      throw new Error(`can't load ${name} from the repository: install its dependencies first (npm ci, pnpm i…)`);
    }
  };
  if (entry.v === 4) {
    const mod = await load("@tailwindcss/node");
    const compiler = await mod.compile(fs.readFileSync(entry.file, "utf8"), { base: path.dirname(entry.file), from: entry.file, onDependency() {} });
    process.stdout.write(compiler.build(candidates));
    return;
  }
  const postcss = (await load("postcss")).default;
  const tw = (await load("tailwindcss")).default;
  let config: any = null;
  for (const n of ["tailwind.config.js", "tailwind.config.cjs", "tailwind.config.mjs", "tailwind.config.ts", "tailwind.config.mts", "tailwind.config.cts"]) {
    const p = path.join(root, n);
    if (!fs.existsSync(p)) continue;
    try {
      const m = await import(pathToFileURL(p).href);
      config = m.default ?? m;
    } catch (e: any) {
      throw new Error(`can't load ${n} (${e?.message ?? e})`);
    }
    break;
  }
  if (!config) throw new Error("Tailwind v3 without a tailwind.config file: put the design's CSS in <style id=\"design\"> yourself");
  const r = await postcss([tw({ ...config, content: [{ raw: html, extension: "html" }] })]).process(fs.readFileSync(entry.file, "utf8"), { from: entry.file });
  process.stdout.write(r.css);
}

function dataURL(file: string): string {
  const ext = path.extname(file).slice(1).toLowerCase();
  const mime =
    ({ svg: "image/svg+xml", png: "image/png", jpg: "image/jpeg", jpeg: "image/jpeg", webp: "image/webp", gif: "image/gif", avif: "image/avif", woff2: "font/woff2", woff: "font/woff", ttf: "font/ttf", otf: "font/otf" } as Record<string, string>)[ext] ??
    "application/octet-stream";
  return `data:${mime};base64,${fs.readFileSync(file).toString("base64")}`;
}

const GENERIC_FONTS = new Set(["sans-serif", "serif", "monospace", "system-ui", "ui-sans-serif", "ui-serif", "ui-monospace", "cursive", "fantasy", "inherit", "initial", "-apple-system", "blinkmacsystemfont", "segoe ui", "roboto", "helvetica", "helvetica neue", "arial", "apple color emoji", "segoe ui emoji", "segoe ui symbol", "noto color emoji", "inter var", "sfmono-regular", "sf mono", "menlo", "monaco", "consolas", "liberation mono", "courier new", "courier", "dejavu sans mono", "georgia", "times new roman", "times", "cambria"]);

// next/font: the families a layout loads from Google (and the CSS variable it names), and
// local font files
function nextFonts(root: string): { google: { family: string; variable?: string }[]; local: { file: string; family: string; variable?: string }[] } {
  const files: string[] = [];
  walk(root, 6, files);
  const google: { family: string; variable?: string }[] = [], local: { file: string; family: string; variable?: string }[] = [];
  for (const f of files.filter((f) => /\.(tsx|jsx|ts|js)$/.test(f))) {
    let s = "";
    try {
      if (fs.statSync(f).size > 200 << 10) continue;
      s = fs.readFileSync(f, "utf8");
    } catch {
      continue;
    }
    if (!/next\/font\//.test(s)) continue;
    const g = s.match(/import\s*\{([^}]*)\}\s*from\s*["']next\/font\/google["']/);
    if (g)
      for (const name of g[1].split(",").map((x) => x.trim().split(/\s+as\s+/)[0]).filter(Boolean)) {
        const call = s.match(new RegExp(`\\b${name}\\s*\\(\\s*\\{([\\s\\S]*?)\\}\\s*\\)`));
        const variable = call?.[1].match(/variable\s*:\s*["']([^"']+)["']/)?.[1];
        google.push({ family: name.replace(/_/g, " "), variable });
      }
    for (const m of s.matchAll(/\b(\w+)\s*\(\s*\{([\s\S]*?)\}\s*\)/g)) {
      if (!/\bsrc\s*:/.test(m[2]) || !/next\/font\/local/.test(s)) continue;
      const variable = m[2].match(/variable\s*:\s*["']([^"']+)["']/)?.[1];
      for (const sm of m[2].matchAll(/["']([^"']+\.(?:woff2?|ttf|otf))["']/g)) local.push({ file: path.resolve(path.dirname(f), sm[1]), family: variable?.replace(/^--(font-)?/, "") ?? m[1], variable });
    }
  }
  return { google, local };
}

// the families the CSS asks for first (in font-family and --font-* values)
function wantedFamilies(css: string): string[] {
  const out: string[] = [];
  for (const m of css.matchAll(/(?:font-family|--font(?:-(?!weight|size|feature|variation|stretch|style|smoothing|optical)[\w-]+)?)\s*:\s*([^;{}]+)/g)) {
    for (const part of m[1].split(",")) {
      // (a var() with a fallback: the fallback's families count)
      const fam = part.trim().replace(/^var\(\s*--[\w-]+\s*\)?/, "").replace(/^[\s"']+|[\s"')]+$/g, "").replace(/\s+variable$/i, "");
      if (!fam || !/^[a-z][\w -]*$/i.test(fam) || /emoji|symbol/i.test(fam) || GENERIC_FONTS.has(fam.toLowerCase())) continue;
      if (!out.includes(fam)) out.push(fam);
      break; // (the first real family of each list)
    }
  }
  return out.slice(0, 6);
}

const GOOGLE_FONTS = process.env.SB_GOOGLE_FONTS || "https://fonts.googleapis.com"; // (tests point it elsewhere)

// a family from Google Fonts (what next/font itself fetches at build time): its latin faces
async function googleFont(family: string, budget: { left: number }): Promise<string | null> {
  const ua = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0 Safari/537.36";
  const q = family.trim().replace(/\s+/g, "+");
  let css = "";
  for (const spec of [`${q}:wght@100..900`, `${q}:wght@400;500;600;700`, q]) {
    try {
      const r = await fetch(`${GOOGLE_FONTS}/css2?family=${spec}&display=swap`, { headers: { "user-agent": ua }, signal: AbortSignal.timeout(10_000) });
      if (r.ok) {
        css = await r.text();
        break;
      }
    } catch {
      return null;
    }
  }
  if (!css) return null;
  const faces: string[] = [];
  for (const m of css.matchAll(/\/\*\s*([\w-]+)\s*\*\/\s*(@font-face\s*\{[^}]*\})/g)) {
    if (m[1] !== "latin") continue;
    const url = m[2].match(/url\(([^)]+)\)/)?.[1];
    if (!url) continue;
    try {
      const r = await fetch(url, { signal: AbortSignal.timeout(15_000) });
      const b = Buffer.from(await r.arrayBuffer());
      if (!r.ok || b.length > budget.left) continue;
      budget.left -= b.length;
      faces.push(m[2].replace(/url\([^)]+\)/, `url(data:font/woff2;base64,${b.toString("base64")})`));
    } catch {
      continue;
    }
  }
  return faces.length ? faces.join("\n") : null;
}

// @font-face rules with their files as data: URLs: the repository's font packages and
// stylesheets, next/font's local files, and what's still missing from Google Fonts
async function fonts(root: string, css: string, cssBase: string, notes: string[]): Promise<string> {
  const budget = { left: MAX_FONTS };
  const out: string[] = [];
  const faces: { rule: string; base: string }[] = [];
  for (const d of pkgDirs(root)) {
    for (const k of Object.keys(deps(d)).filter((k) => k.startsWith("@fontsource"))) {
      const dir = path.join(d, "node_modules", k);
      const idx = ["index.css", "latin.css", "400.css"].map((n) => path.join(dir, n)).find((p) => fs.existsSync(p));
      if (idx) for (const m of fs.readFileSync(idx, "utf8").matchAll(/@font-face\s*\{[^}]*\}/g)) faces.push({ rule: m[0], base: path.dirname(idx) });
    }
  }
  for (const m of css.matchAll(/@font-face\s*\{[^}]*\}/g)) faces.push({ rule: m[0], base: cssBase });
  const kept: string[] = [];
  const famOf = (rule: string) => rule.match(/font-family:\s*["']?([^;"']+)/)?.[1].trim();
  for (const f of faces) {
    if (/unicode-range/.test(f.rule) && !/U\+0000-00FF/i.test(f.rule)) continue; // (latin only)
    let ok = true;
    const rule = f.rule.replace(/url\(\s*["']?([^"')]+?)["']?\s*\)(\s*format\(\s*["']?([\w-]+)["']?\s*\))?/g, (all, u, fmtAll) => {
      if (/^data:/.test(u)) return all;
      const rel = u.replace(/[?#].*$/, "");
      const cands = [path.resolve(f.base, rel), path.join(root, "public", rel), path.join(root, rel.replace(/^\//, ""))];
      const file = cands.find((c) => fs.existsSync(c) && fs.statSync(c).isFile());
      const size = file ? fs.statSync(file).size : 0;
      if (!file || size > budget.left) {
        ok = false;
        return all;
      }
      budget.left -= size;
      return `url(${dataURL(file)})${fmtAll ?? ""}`;
    });
    if (ok) {
      out.push(rule);
      const fam = famOf(rule);
      if (fam && !kept.includes(fam)) kept.push(fam);
    }
  }
  // next/font: local files, and the CSS variable each font sets
  const nf = nextFonts(root);
  const vars: string[] = [];
  for (const l of nf.local) {
    if (!fs.existsSync(l.file) || fs.statSync(l.file).size > budget.left) continue;
    budget.left -= fs.statSync(l.file).size;
    out.push(`@font-face { font-family: "${l.family}"; src: url(${dataURL(l.file)}); font-display: swap; }`);
    if (!kept.includes(l.family)) kept.push(l.family);
    if (l.variable) vars.push(`${l.variable}: "${l.family}"`);
  }
  const want = [...nf.google.map((g) => g.family), ...wantedFamilies(css)];
  for (const g of nf.google) if (g.variable) vars.push(`${g.variable}: "${g.family}"`);
  const missing: string[] = [];
  for (const fam of [...new Set(want)]) {
    if (kept.some((k) => k.toLowerCase().replace(/ variable$/, "") === fam.toLowerCase().replace(/ variable$/, ""))) continue;
    const faces = await googleFont(fam, budget);
    if (faces) {
      out.push(faces);
      kept.push(fam);
    } else missing.push(fam);
  }
  if (vars.length) out.push(`:root { ${vars.join("; ")}; }`);
  if (kept.length) notes.push(`fonts embedded: ${kept.join(", ")}`);
  if (missing.length) notes.push(`fonts NOT found: ${missing.join(", ")} (not in the repository, its packages or Google Fonts; the artboards fall back to the next font in the stack)`);
  return out.join("\n");
}

function lucideSVG(dirs: string[], name: string): string | null {
  const kebab = name.replace(/^lucide:/, "").replace(/([a-z0-9])([A-Z])/g, "$1-$2").toLowerCase();
  for (const d of dirs) {
    const stat = path.join(d, "node_modules", "lucide-static", "icons", kebab + ".svg");
    if (fs.existsSync(stat)) return fs.readFileSync(stat, "utf8");
    for (const pkg of ["lucide-react", "lucide-vue-next", "lucide-svelte", "lucide"]) {
      for (const sub of ["dist/esm/icons", "dist/esm/icons/"]) {
        const f = path.join(d, "node_modules", pkg, sub, kebab + ".js");
        if (!fs.existsSync(f)) continue;
        const src = fs.readFileSync(f, "utf8");
        const nodes = [...src.matchAll(/\[\s*"(\w+)"\s*,\s*\{([^}]*)\}\s*\]/g)].map((m) => {
          const attrs = [...m[2].matchAll(/(\w+)\s*:\s*"([^"]*)"/g)].filter((a) => a[1] !== "key").map((a) => `${a[1].replace(/[A-Z]/g, (c) => "-" + c.toLowerCase())}="${a[2]}"`);
          return `<${m[1]} ${attrs.join(" ")}/>`;
        });
        if (nodes.length)
          return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">${nodes.join("")}</svg>`;
      }
    }
  }
  return null;
}

function tablerSVG(dirs: string[], name: string): string | null {
  const n = name.replace(/^tabler:/, "");
  for (const d of dirs) {
    const f = path.join(d, "node_modules", "@tabler", "icons", "icons", "outline", n + ".svg");
    if (fs.existsSync(f)) return fs.readFileSync(f, "utf8");
  }
  return null;
}

// @mdi/js: export var mdiAccount = "M12,4A4…"
function mdiSVG(dirs: string[], name: string): string | null {
  const n = name.replace(/^mdi[:-]/, "");
  const id = "mdi" + n.replace(/(^|-)([a-z0-9])/g, (_, __, c) => c.toUpperCase());
  for (const d of dirs) {
    const f = path.join(d, "node_modules", "@mdi", "js", "mdi.js");
    if (!fs.existsSync(f)) continue;
    const m = fs.readFileSync(f, "utf8").match(new RegExp(`\\b${id}\\s*=\\s*"([^"]+)"`));
    if (m) return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="currentColor"><path d="${m[1]}"/></svg>`;
  }
  return null;
}

function inlineIcons(root: string, html: string, notes: string[]): string {
  const dirs = pkgDirs(root);
  for (const d of fs.readdirSync(WORK, { withFileTypes: true })) if (d.isDirectory() && !d.name.startsWith(".")) dirs.push(...pkgDirs(path.join(WORK, d.name)).slice(0, 3));
  const done: string[] = [], missing: string[] = [];
  const out = html.replace(/<i\b([^>]*)\bdata-icon\s*=\s*["']([^"']+)["']([^>]*)>\s*<\/i>/g, (all, a, name, b) => {
    const svg = /^mdi[:-]/.test(name) ? mdiSVG(dirs, name) : name.startsWith("tabler:") ? tablerSVG(dirs, name) : (lucideSVG(dirs, name) ?? tablerSVG(dirs, name) ?? mdiSVG(dirs, name));
    if (!svg) {
      missing.push(name);
      return all;
    }
    done.push(name);
    const attrs = (a + " " + b).replace(/\s+/g, " ").trim();
    const cls = attrs.match(/\bclass\s*=\s*("[^"]*"|'[^']*')/);
    const style = attrs.match(/\bstyle\s*=\s*("[^"]*"|'[^']*')/);
    return svg
      .replace(/<\?xml[^>]*>|<!--[\s\S]*?-->/g, "")
      .replace(/\s(width|height|class)="[^"]*"/g, "")
      .replace(/<svg\b/, `<svg aria-hidden="true" width="1em" height="1em"${cls ? " class=" + cls[1] : ""}${style ? " style=" + style[1] : ""}`)
      .trim();
  });
  if (done.length) notes.push(`icons: ${[...new Set(done)].join(", ")}`);
  if (missing.length)
    notes.push(
      `icons NOT found: ${[...new Set(missing)].join(", ")} (with an icon package, use the name the code imports, in kebab-case; ` +
        `without one, the app draws its icons itself: copy that <svg> from its component into the artboard)`,
    );
  return out;
}

function inlineAssets(root: string, html: string, notes: string[]): string {
  const done: string[] = [], missing: string[] = [];
  const out = html.replace(/\bdata-asset\s*=\s*["']([^"']+)["']/g, (all, p) => {
    const cands = [path.isAbsolute(p) ? p : path.join(root, p), path.join(root, "public", p), path.join(WORK, p)];
    const file = cands.find((c) => fs.existsSync(c) && fs.statSync(c).isFile());
    if (!file || fs.statSync(file).size > MAX_ASSET) {
      missing.push(p + (file ? " (over 400 KB)" : ""));
      return all;
    }
    done.push(p);
    return `src="${dataURL(file)}"`;
  });
  if (done.length) notes.push(`images: ${done.join(", ")}`);
  if (missing.length) notes.push(`images NOT found: ${missing.join(", ")}`);
  return out;
}

// the built copy of a source: canvas.html (or the folder canvas/) → canvas.built.html
export function builtPath(file: string): string {
  return file.replace(/\/+$/, "").replace(/(\.html?)?$/i, ".built.html");
}

// A source written as a folder, one file per artboard or two (A.html, B.html…, in name order):
// no single write has to hold the whole canvas, and a revision rewrites one file. A file may
// hold a <title> and the <style id="design"> too.
function joinFolder(dir: string, notes: string[]): string | null {
  const files = fs.readdirSync(dir).filter((n) => /\.html?$/i.test(n) && !/\.built\.html$/i.test(n)).sort();
  if (!files.length) return null;
  let title = "", design = "";
  const parts: string[] = [];
  for (const n of files) {
    let s = fs.readFileSync(path.join(dir, n), "utf8");
    const t = s.match(/<title>([\s\S]*?)<\/title>/i);
    if (t && !title) title = t[1].trim();
    const d = s.match(/<style[^>]*\bid=["']design["'][^>]*>[\s\S]*?<\/style>/i);
    if (d && !design) design = d[0];
    s = s.replace(/<!doctype[^>]*>|<\/?(html|head|body)\b[^>]*>|<meta\b[^>]*>|<title>[\s\S]*?<\/title>|<style[^>]*\bid=["']design["'][^>]*>[\s\S]*?<\/style>/gi, "");
    // a file is one artboard: one left open would swallow the next file's (small models drop the
    // last </section>), so it's closed at the file's end
    const bare = s.replace(/<!--[\s\S]*?-->/g, "");
    const open = (bare.match(/<section\b/gi) || []).length - (bare.match(/<\/section\s*>/gi) || []).length;
    if (open > 0) {
      s = s.trimEnd() + "\n" + "</section>".repeat(open);
      notes.push(`${n} left ${open === 1 ? "a <section>" : open + " <section>s"} open: closed at its end (check the file ends its artboard)`);
    }
    parts.push(`<!-- ${n} -->\n${s.trim()}`);
  }
  return `<!doctype html>\n<html>\n<head>\n<meta name="switchboard-canvas" content="1">\n<title>${title || path.basename(dir)}</title>\n${design}\n</head>\n<body>\n${parts.join("\n\n")}\n</body>\n</html>\n`;
}

async function build(root: string, file: string): Promise<Result> {
  if (/\.built\.html$/i.test(file)) return { text: `${file} is a built copy: give the source you write (${file.replace(/\.built\.html$/i, ".html")}).`, isError: true };
  let html = "";
  const folderNotes: string[] = [];
  try {
    if (fs.statSync(file).isDirectory()) {
      const joined = joinFolder(file, folderNotes);
      if (!joined) return { text: `${file} has no .html files: write one per artboard (A.html, B.html…).`, isError: true };
      html = joined;
    } else html = fs.readFileSync(file, "utf8");
  } catch {
    return { text: `Can't read ${file}: write the canvas source there first.`, isError: true };
  }
  const notes: string[] = [...folderNotes];
  const entry = tailwindEntry(root);
  let css = "";
  let cssBase = root;
  if (entry) {
    try {
      const r = await compileTailwind(root, entry, html);
      css = r.css;
      cssBase = path.dirname(entry.file);
      notes.push(r.note);
    } catch (e: any) {
      return {
        text:
          `Couldn't compile the repository's Tailwind CSS (${path.relative(root, entry.file)}): ${e?.message ?? e}\n` +
          `Fix that (usually: install the dependencies), or write the design's CSS yourself in <style id="design"> in the source and save it without design_kit.`,
        isError: true,
      };
    }
  } else {
    let total = 0;
    for (const f of appCSS(root).filter((f) => !/\.(scss|pcss)$/.test(f))) {
      const s = fs.readFileSync(f, "utf8");
      if (/@apply\b/.test(s) || total + s.length > 600 << 10) continue;
      css += `/* ${path.relative(root, f)} */\n${s}\n`;
      total += s.length;
    }
    if (css) notes.push(`stylesheets as they are: ${(total / 1024).toFixed(0)} KB`);
    else notes.push("no stylesheets found: the design's CSS is yours to write in <style id=\"design\">");
  }
  const fontCSS = await fonts(root, css, cssBase, notes);
  css = fontCSS + "\n" + css.replace(/@font-face\s*\{[^}]*\}/g, "");
  html = inlineIcons(root, html, notes);
  html = inlineAssets(root, html, notes);
  const style = `<style id="design">\n${css}\n</style>`;
  if (/<style[^>]*\bid=["']design["'][^>]*>[\s\S]*?<\/style>/.test(html)) html = html.replace(/<style[^>]*\bid=["']design["'][^>]*>[\s\S]*?<\/style>/, () => style);
  else if (/<\/head>/i.test(html)) html = html.replace(/<\/head>/i, () => style + "\n</head>");
  else html = style + "\n" + html;
  if (!/<meta\s+name=["']switchboard-canvas["']/.test(html)) html = html.replace(/<head[^>]*>/i, (h) => h + '\n<meta name="switchboard-canvas" content="1">');
  const out = builtPath(file);
  fs.writeFileSync(out, html);
  const kb = (Buffer.byteLength(html) / 1024).toFixed(0);
  return {
    text:
      `Built ${out} (${kb} KB) from ${file}: ${notes.join("; ")}.\n` +
      `Next: artifact_create with kind "html" and file "${out}" (or artifact_update with file). To change the design, edit ${fs.statSync(file).isDirectory() ? "the artboard's file in " : ""}${file} (not the built copy) and call design_kit again.`,
    isError: false,
  };
}

export async function designKit(args: Record<string, unknown>): Promise<Result> {
  const root = repoDir(args.repo);
  if (typeof root !== "string") return root;
  const html = String(args.html ?? "").trim();
  if (!html) return survey(root);
  const file = path.resolve(WORK, html.replace(/^\/work(\/|$)/, "")); // (/work/x is under WORK)
  if (!file.startsWith(WORK + "/")) return { text: `html must be a file under ${WORK}.`, isError: true };
  return build(root, file);
}

if (process.argv[2] === "__compile" && process.argv[1] === import.meta.filename) {
  compileChild().catch((e: any) => {
    process.stderr.write(String(e?.message ?? e) + "\n");
    process.exit(1);
  });
}
