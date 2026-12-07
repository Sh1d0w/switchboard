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
  const dirs = fs.readdirSync(WORK, { withFileTypes: true }).filter((d) => d.isDirectory() && !d.name.startsWith(".")).map((d) => d.name);
  const r = String(repo ?? "").trim();
  if (!r) {
    if (dirs.length === 1) return path.join(WORK, dirs[0]);
    return { text: `Name the repository: repo is one of ${dirs.join(", ")} (a folder of ${WORK}).`, isError: true };
  }
  const p = path.isAbsolute(r) ? r : path.join(WORK, r);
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
  lines.push(
    `- Icons: ${icons.length ? icons.join(", ") : "no icon package found; lucide names are used"}. Write <i data-icon="search" class="…"></i> with the name the code uses (lucide: kebab-case, e.g. "chevron-down" for ChevronDown); design_kit puts in the real SVG.`,
  );
  const comps = components(root);
  if (comps.length) lines.push(`- Components to copy markup from (read them, keep their class names and copy): ${comps.slice(0, 40).join(", ")}${comps.length > 40 ? ", …" : ""}`);
  lines.push(
    "",
    "Next: write the canvas source to a file (e.g. /work/.scratch/canvas.html): <meta name=\"switchboard-canvas\" content=\"1\">, a <title>, then one <section class=\"artboard\" …> per screen with the real markup, copy and classes. " +
      `Then call design_kit with repo and html set to that file: it builds the real CSS, fonts, icons and images into it. Then artifact_create with kind "html" and file set to it.`,
  );
  return { text: lines.join("\n"), isError: false };
}

// ---- building ------------------------------------------------------------------------

function classTokens(html: string): string[] {
  const set = new Set<string>();
  for (const m of html.matchAll(/\bclass(?:Name)?\s*=\s*("([^"]*)"|'([^']*)')/g)) for (const c of (m[2] ?? m[3] ?? "").split(/\s+/)) if (c) set.add(c);
  return [...set];
}

async function compileTailwind(root: string, entry: { file: string; v: 3 | 4 }, html: string, notes: string[]): Promise<string> {
  const req = createRequire(entry.file);
  const candidates = classTokens(html);
  if (entry.v === 4) {
    let mod: any;
    try {
      mod = await import(pathToFileURL(req.resolve("@tailwindcss/node")).href);
    } catch {
      notes.push("couldn't load @tailwindcss/node from the repository (install its dependencies first)");
      return "";
    }
    const src = fs.readFileSync(entry.file, "utf8");
    const compiler = await mod.compile(src, { base: path.dirname(entry.file), from: entry.file, onDependency() {} });
    notes.push(`Tailwind v4: ${candidates.length} class names compiled`);
    return compiler.build(candidates);
  }
  try {
    const postcss = (await import(pathToFileURL(req.resolve("postcss")).href)).default;
    const tw = (await import(pathToFileURL(req.resolve("tailwindcss")).href)).default;
    let config: any = {};
    for (const n of ["tailwind.config.js", "tailwind.config.cjs", "tailwind.config.mjs", "tailwind.config.ts"]) {
      const p = path.join(root, n);
      if (fs.existsSync(p) && !n.endsWith(".ts")) {
        config = (await import(pathToFileURL(p).href)).default ?? {};
        break;
      }
    }
    const r = await postcss([tw({ ...config, content: [{ raw: html, extension: "html" }] })]).process(fs.readFileSync(entry.file, "utf8"), { from: entry.file });
    notes.push(`Tailwind v3: compiled for ${candidates.length} class names`);
    return r.css;
  } catch (e: any) {
    notes.push(`couldn't compile Tailwind v3 (${e?.message ?? e})`);
    return "";
  }
}

function dataURL(file: string): string {
  const ext = path.extname(file).slice(1).toLowerCase();
  const mime =
    ({ svg: "image/svg+xml", png: "image/png", jpg: "image/jpeg", jpeg: "image/jpeg", webp: "image/webp", gif: "image/gif", woff2: "font/woff2", woff: "font/woff", ttf: "font/ttf", otf: "font/otf" } as Record<string, string>)[ext] ??
    "application/octet-stream";
  return `data:${mime};base64,${fs.readFileSync(file).toString("base64")}`;
}

// @font-face rules with their files as data: URLs (latin and variable subsets first)
function fonts(root: string, css: string, notes: string[]): string {
  let budget = MAX_FONTS;
  const out: string[] = [];
  const faces: { rule: string; base: string }[] = [];
  for (const d of pkgDirs(root)) {
    for (const k of Object.keys(deps(d)).filter((k) => k.startsWith("@fontsource"))) {
      const dir = path.join(d, "node_modules", k);
      const idx = ["index.css", "latin.css", "400.css"].map((n) => path.join(dir, n)).find((p) => fs.existsSync(p));
      if (idx) for (const m of fs.readFileSync(idx, "utf8").matchAll(/@font-face\s*\{[^}]*\}/g)) faces.push({ rule: m[0], base: path.dirname(idx) });
    }
  }
  for (const m of css.matchAll(/@font-face\s*\{[^}]*\}/g)) faces.push({ rule: m[0], base: root });
  const kept: string[] = [];
  for (const f of faces) {
    if (/unicode-range/.test(f.rule) && !/U\+0000-00FF/i.test(f.rule)) continue; // (latin only)
    let ok = true;
    const rule = f.rule.replace(/url\(\s*["']?([^"')]+?)["']?\s*\)\s*format\(\s*["']?([\w-]+)["']?\s*\)/g, (all, u, fmt) => {
      if (/^data:/.test(u)) return all;
      const cands = [path.resolve(f.base, u), path.join(root, "public", u), path.join(root, u.replace(/^\//, ""))];
      const file = cands.find((c) => fs.existsSync(c));
      if (!file || !/woff2?$/.test(file)) {
        ok = ok && !!file;
        return file ? `url(${dataURL(file)}) format("${fmt}")` : all;
      }
      const size = fs.statSync(file).size;
      if (size > budget) {
        ok = false;
        return all;
      }
      budget -= size;
      return `url(${dataURL(file)}) format("${fmt}")`;
    });
    if (ok && !/url\(\s*["']?(?!data:)/.test(rule)) {
      out.push(rule);
      const fam = rule.match(/font-family:\s*["']?([^;"']+)/);
      if (fam && !kept.includes(fam[1])) kept.push(fam[1]);
    }
  }
  if (kept.length) notes.push(`fonts embedded: ${kept.join(", ")}`);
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

function inlineIcons(root: string, html: string, notes: string[]): string {
  const dirs = pkgDirs(root);
  for (const d of fs.readdirSync(WORK, { withFileTypes: true })) if (d.isDirectory() && !d.name.startsWith(".")) dirs.push(...pkgDirs(path.join(WORK, d.name)).slice(0, 3));
  const done: string[] = [], missing: string[] = [];
  const out = html.replace(/<i\b([^>]*)\bdata-icon\s*=\s*["']([^"']+)["']([^>]*)>\s*<\/i>/g, (all, a, name, b) => {
    const svg = (name.startsWith("tabler:") ? tablerSVG(dirs, name) : lucideSVG(dirs, name)) ?? tablerSVG(dirs, name);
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

async function build(root: string, file: string): Promise<Result> {
  let html = "";
  try {
    html = fs.readFileSync(file, "utf8");
  } catch {
    return { text: `Can't read ${file}: write the canvas source there first.`, isError: true };
  }
  const notes: string[] = [];
  const entry = tailwindEntry(root);
  let css = "";
  if (entry) css = await compileTailwind(root, entry, html, notes).catch((e: any) => (notes.push(`Tailwind failed: ${e?.message ?? e}`), ""));
  if (!css) {
    const files = appCSS(root).filter((f) => !/\.(scss|pcss)$/.test(f));
    let total = 0;
    for (const f of files) {
      const s = fs.readFileSync(f, "utf8");
      if (/@import\s+["']tailwindcss|@tailwind\b|@apply\b/.test(s) || total + s.length > 600 << 10) continue;
      css += `/* ${path.relative(root, f)} */\n${s}\n`;
      total += s.length;
    }
    if (css) notes.push(`stylesheets as they are: ${(total / 1024).toFixed(0)} KB`);
  }
  const fontCSS = fonts(root, css, notes);
  css = fontCSS + "\n" + css.replace(/@font-face\s*\{[^}]*\}/g, "");
  html = inlineIcons(root, html, notes);
  html = inlineAssets(root, html, notes);
  const style = `<style id="design">\n${css}\n</style>`;
  if (/<style[^>]*\bid=["']design["'][^>]*>[\s\S]*?<\/style>/.test(html)) html = html.replace(/<style[^>]*\bid=["']design["'][^>]*>[\s\S]*?<\/style>/, () => style);
  else if (/<\/head>/i.test(html)) html = html.replace(/<\/head>/i, () => style + "\n</head>");
  else html = style + "\n" + html;
  if (!/<meta\s+name=["']switchboard-canvas["']/.test(html)) html = html.replace(/<head[^>]*>/i, (h) => h + '\n<meta name="switchboard-canvas" content="1">');
  fs.writeFileSync(file, html);
  const kb = (Buffer.byteLength(html) / 1024).toFixed(0);
  return {
    text: `Built ${file} (${kb} KB): ${notes.join("; ") || "nothing to add"}.\nNext: artifact_create with kind "html" and file "${file}" (or artifact_update with file). Run design_kit again after you change the artboards: it rebuilds the CSS for the classes they use.`,
    isError: false,
  };
}

export async function designKit(args: Record<string, unknown>): Promise<Result> {
  const root = repoDir(args.repo);
  if (typeof root !== "string") return root;
  const html = String(args.html ?? "").trim();
  if (!html) return survey(root);
  const file = path.isAbsolute(html) ? html : path.join(WORK, html);
  if (!file.startsWith(WORK + "/")) return { text: `html must be a file under ${WORK}.`, isError: true };
  return build(root, file);
}
