---
name: design-canvas
description: Design a UI (landing page, app screen, mockup) as an artboard canvas artifact — numbered regions the user clicks and annotates, feedback flows back to chat for revision
arguments: 'what to design, e.g. "landing page for X" or "settings screen"'
---

# Design a UI on a canvas

When the user asks for **UI design** (a landing page, an app screen, a mockup, "show me three
directions"), don't just write a page: build a **design canvas**, one `html` artifact where the
designs sit at real size on a pan-and-zoom canvas, split into **numbered regions** the user picks
to comment on. The user reviews visually and sends you notes per region; you revise. The
`html-artifact` skill's sandbox rules apply here too (no network, no `eval`, no storage, at most
2 MB). Notes the user added after `/design-canvas` come first.

## 1. The contract the page keeps

- **One page, all artboards.** Each direction or screen is a
  `<section class="artboard" data-artboard="A" data-title="A · editorial">` with its own
  `<style>`: at runtime every artboard's content moves into a **shadow root**, so one
  artboard's CSS can never leak into another's.
- **Artboards are fixed design widths** (desktop 1200–1440 px, mobile 390 px) inside a `.shot`
  frame scaled down with `transform: scale()`. The sandbox window is not the artboard: inside
  artboards, **no vw/vh, no media queries, no `position:fixed`**; use
  `container-type: inline-size` with `@container` queries on the artboard itself.
- **Numbered regions are the contract with the user.** Mark every reviewable unit with
  `data-region="A1"` (artboard letter + number) and a short `data-label="Hero"`: the hero, the
  nav, the card grid, a button. The ids show as badges, are quoted in chat, and **stay stable
  across revisions**: never renumber what exists.
- **The chrome follows the app theme** (`--sb-*` variables with fallbacks, opted in with
  `<meta name="switchboard-theme" content="app">`, corners from `--sb-radius`); **artboards
  carry the design's own colours**, which is the point of a design.
- **The app hosts the feedback.** The page announces itself and reports the selection to the
  app with `console.info('sb-canvas ' + JSON)` lines (`{"t":"ready","v":1,"boards":[…]}`, then
  `{"t":"sel","regions":[{"id","board","label"}]}` on every change), and exposes
  `window.sbCanvas` (`hosted`, `focus`, `select`, `deselect`, `clear`) for the app to call. The
  app shows its own Feedback panel beside the canvas, where the user writes a note per region and
  sends them to your chat in one message. The page never sends anything itself. Keep the bridge
  exactly as the template has it.
- **A fallback without the app.** Until the app calls `hosted()`, the page's own Feedback panel
  works: notes per region and a **payload** the user copies with the native selection. No
  clipboard JS: the desktop sandbox runs `javascriptCanAccessClipboard:false`, so the payload is
  plain selectable text (`user-select:text`) outside the `touch-action:none` viewport.
- **Interaction:** drag pans; two fingers pinch-zoom (`touch-action:none` keeps the host's own
  zoom out); wheel and ctrl+wheel zoom; a click toggles a region; Shift+drag box-selects. A narrow
  screen opens on the first artboard; a resize re-fits to what the tabs last selected.
- **End with the self-check** (`window.__sbCheck`, result in a hidden `#check`): artboards and
  regions exist, ids are unique and like `A1`, the bridge is there, nothing external, the payload
  is selectable and outside the viewport, no vw/vh or `position:fixed` in artboards. Before
  telling the user the canvas is ready, make sure it reports PASS.

## 2. Shadow DOM traps

The template handles these; if you rewrite the page, don't regress them:

- Region ids live **inside** shadow roots: `document.getElementById`, `:target` and document
  `querySelector` can't see them. The template collects them at boot (`regionEls`).
- Badge, selection and `.shot`/`.frame` CSS must be **injected into every shadow root**
  (`BASE_CSS`): page-level rules don't cross the boundary, and without `overflow:hidden` and a
  `0 0` origin the scaled frame spills onto the next artboard (a bug that shipped once).
- Hit-testing under `transform: scale()` uses `getBoundingClientRect()`, never
  `offsetLeft`/`offsetTop`; the clicked region comes from walking `e.composedPath()`.

## 3. Running the review loop

1. `switchboard_artifact_create` (kind `html`): one to three artboards covering the directions,
   each with numbered, labelled regions. Link it as `[Title](artifact:<id>)` with one line for the
   user: pick regions on the canvas, write a note on each in the Feedback panel, and send.
2. Feedback arrives as one message: `Feedback on [Title](artifact:<id>) v3:` then a line per
   region (`A3: the note`, or a bare id), then anything else the user wrote. Revise with
   `switchboard_artifact_update` (it replaces the whole content): keep the ids stable, apply the
   notes region by region, re-run the checks of section 5.
3. Iterate until the user approves a direction. Record the approval where it outlives the chat:
   the version and the chosen artboard in the artifact title (e.g. `Landing page · approved v3 ·
   B`) or a note in the plan artifact. Then ask what next: implement it in the repo (a separate
   code change with its own pull request, per the repo's rules) or keep polishing. The artifact
   stays the living spec.
4. "The header in A is too tall" in plain chat is feedback too.

## 4. Template

A reference template: it renders, its self-check passes, and the review loop (a click on a shadow
region, the selection reaching the app's panel, a note sent back, focus on a region, pan and zoom)
was exercised in the desktop app. Start from it: replace the example artboards with the real
design, keep the chrome, the shadow-root wiring, the bridge, the fallback panel and the self-check.

```html
<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="switchboard-theme" content="app">
<title>Acme landing page</title>
<style>
  /* Page chrome only, in the app's theme. Artboard CSS lives inside each artboard
     (its shadow root). No vw/vh, media queries or position:fixed anywhere. */
  * { box-sizing: border-box; }
  html, body { height: 100%; margin: 0; }
  body {
    display: flex; flex-direction: column; overflow: hidden;
    font: 12px/1.4 var(--sb-font, system-ui, sans-serif);
    background: var(--sb-bg, #1a1b26); color: var(--sb-text, #c0caf5);
  }
  #bar { display: flex; align-items: center; gap: 2px; height: 34px; padding: 0 8px; border-bottom: 1px solid var(--sb-line, #292e42); }
  #bar button {
    display: inline-flex; align-items: center; gap: 6px; height: 24px; padding: 0 8px; cursor: pointer;
    font: inherit; color: var(--sb-muted, #565f89); background: transparent;
    border: 1px solid transparent; border-radius: min(var(--sb-radius, 4px), 4px);
  }
  #bar button:hover { color: var(--sb-strong, #a9b1d6); border-color: var(--sb-line, #292e42); }
  #bar button[aria-pressed="true"] { color: var(--sb-strong, #a9b1d6); background: var(--sb-accent-soft, rgba(122,162,247,.14)); }
  #bar svg { width: 14px; height: 14px; fill: none; stroke: currentColor; stroke-width: 2; stroke-linecap: round; stroke-linejoin: round; }
  #bar .sep { width: 1px; height: 16px; margin: 0 6px; background: var(--sb-line, #292e42); }
  #zoom { min-width: 40px; text-align: center; font-family: var(--sb-mono, ui-monospace, monospace); color: var(--sb-muted, #565f89); }
  .spacer { flex: 1; }
  #viewport { position: relative; flex: 1; overflow: hidden; touch-action: none; cursor: grab; }
  #viewport.panning { cursor: grabbing; }
  #world { position: absolute; top: 0; left: 0; display: flex; gap: 32px; padding: 32px; align-items: flex-start; transform-origin: 0 0; }
  .artboard { flex: none; }
  #marquee { position: absolute; display: none; border: 1px dashed var(--sb-accent, #7aa2f7); background: var(--sb-accent-soft, rgba(122,162,247,.12)); pointer-events: none; }
  /* The page's own feedback panel: used only when no app hosts the canvas (the app
     hides it and shows its own). The payload is SELECTABLE text, outside #viewport. */
  #fb { display: none; flex-direction: column; gap: 8px; max-height: 45%; overflow: auto; padding: 10px 12px; border-top: 1px solid var(--sb-line, #292e42); }
  #fb.open { display: flex; }
  .hosted #fb, .hosted #fbToggle, .hosted #fbSep { display: none !important; }
  #fb .hint { color: var(--sb-muted, #565f89); }
  #chips .row { display: flex; align-items: center; gap: 8px; padding: 4px 0; border-bottom: 1px solid var(--sb-line, #292e42); }
  #chips .id { cursor: pointer; padding: 1px 6px; font: 600 11px var(--sb-mono, ui-monospace, monospace); color: var(--sb-on-accent, #10131f); background: var(--sb-accent, #7aa2f7); border-radius: min(var(--sb-radius, 3px), 3px); }
  #chips input { flex: 1; font: inherit; color: var(--sb-strong, #a9b1d6); background: transparent; border: 0; outline: 0; }
  #chips .x { cursor: pointer; border: 0; background: none; color: var(--sb-muted, #565f89); }
  #payload {
    margin: 0; padding: 8px; white-space: pre-wrap; user-select: text; -webkit-user-select: text;
    font: 12px var(--sb-mono, ui-monospace, monospace); color: var(--sb-strong, #a9b1d6);
    background: var(--sb-surface, #1f2335); border: 1px solid var(--sb-line, #292e42); border-radius: min(var(--sb-radius, 4px), 4px);
  }
  #check { display: none; }
</style>
</head>
<body>
<div id="bar">
  <span id="tabs"></span>
  <span class="spacer"></span>
  <button id="zoomOut" title="Zoom out"><svg viewBox="0 0 24 24"><path d="M5 12h14"/></svg></button>
  <span id="zoom">100%</span>
  <button id="zoomIn" title="Zoom in"><svg viewBox="0 0 24 24"><path d="M5 12h14M12 5v14"/></svg></button>
  <button id="fitAll" title="Fit all artboards"><svg viewBox="0 0 24 24"><path d="M15 3h6v6M9 21H3v-6M21 3l-7 7M3 21l7-7"/></svg>Fit</button>
  <span class="sep" id="fbSep"></span>
  <button id="fbToggle" aria-pressed="false" title="Feedback"><svg viewBox="0 0 24 24"><path d="M21 15a2 2 0 0 1-2 2H7l-4 4V5a2 2 0 0 1 2-2h14a2 2 0 0 1 2 2z"/></svg>Feedback <b id="count"></b></button>
</div>
<div id="viewport">
  <div id="world">
    <section class="artboard" data-artboard="A" data-title="A · editorial">
      <style>
        /* scoped to this artboard; container-type makes @container resolve against it */
        .ab { container-type: inline-size; container-name: ab; width: 1200px; padding: 48px; background: #fff; color: #1a1a2e; font: 16px/1.5 Georgia, serif; }
        .ab h1 { font-size: 48px; margin: 0 0 8px; }
        .ab .cards { display: grid; gap: 20px; margin-top: 28px; grid-template-columns: 1fr; }
        @container ab (min-width: 700px) { .ab .cards { grid-template-columns: 1fr 1fr 1fr; } }
        .ab .card { border: 1px solid #ddd; border-radius: 10px; padding: 18px; }
        .ab .cta { display: inline-block; margin-top: 20px; padding: 10px 22px; background: #1a1a2e; color: #fff; border-radius: 8px; }
      </style>
      <div class="shot" style="width:600px;height:400px">
        <div class="frame" style="width:1200px;transform:scale(0.5)">
          <div class="ab">
            <div data-region="A1" data-label="Hero"><h1>Ship designs, not specs.</h1><p>Your brief, as a canvas your team can review.</p></div>
            <div data-region="A2" data-label="Call to action"><span class="cta">Start a design</span></div>
            <div class="cards" data-region="A3" data-label="Feature cards">
              <div class="card"><h3>Artboards</h3><p>Every direction side by side.</p></div>
              <div class="card"><h3>Review</h3><p>Pick a region, add a note.</p></div>
              <div class="card"><h3>Approve</h3><p>Pin the version you chose.</p></div>
            </div>
          </div>
        </div>
      </div>
    </section>
    <section class="artboard" data-artboard="B" data-title="B · mobile">
      <style>
        .ab { container-type: inline-size; width: 390px; padding: 24px; background: #101418; color: #e8edf2; font: 15px/1.5 system-ui, sans-serif; }
        .ab .btn { display: block; text-align: center; padding: 12px; margin-top: 18px; background: #3b82f6; color: #fff; border-radius: 10px; font-weight: 600; }
      </style>
      <div class="shot" style="width:390px;height:400px">
        <div class="frame" style="width:390px">
          <div class="ab">
            <div data-region="B1" data-label="Headline"><h1>Design on the go.</h1><p>Review artboards from your phone.</p></div>
            <span class="btn" data-region="B2" data-label="Open button">Open canvas</span>
          </div>
        </div>
      </div>
    </section>
  </div>
  <div id="marquee"></div>
</div>
<div id="fb">
  <span class="hint">Click regions (Shift+drag for several) and write a note on each. Then select the text below and paste it into the chat, or just quote the ids.</span>
  <div id="chips"></div>
  <pre id="payload" tabindex="0"></pre>
</div>
<pre id="check"></pre>
<script>
(function () {
  'use strict';
  var vp = document.getElementById('viewport'), world = document.getElementById('world');
  var marquee = document.getElementById('marquee'), tabs = document.getElementById('tabs');
  var fb = document.getElementById('fb'), chips = document.getElementById('chips'), payload = document.getElementById('payload');
  var boards = [], regionEls = [], selected = [], notes = {}, hosted = false;

  // Every artboard's content moves into its own shadow root, so its CSS can't leak.
  // Page-level CSS and getElementById don't reach inside: BASE_CSS goes into every
  // root, and regions are collected by walking each shadowRoot. Theme variables
  // (--sb-*) do inherit into shadow roots.
  var BASE_CSS =
    ':host{display:block}*,*::before,*::after{box-sizing:border-box}' +
    '.shot{position:relative;overflow:hidden;border:1px solid var(--sb-line,#292e42);border-radius:var(--sb-radius,0);background:var(--sb-surface,#1f2335)}' +
    '.shot>.frame{transform-origin:0 0}' +
    '[data-region]{position:relative}' +
    '[data-region]::after{content:attr(data-region);position:absolute;top:-10px;left:-10px;z-index:9;' +
    'font:600 11px/1 ui-monospace,monospace;padding:4px 6px;border-radius:min(var(--sb-radius,3px),3px);' +
    'background:var(--sb-accent,#7aa2f7);color:var(--sb-on-accent,#10131f);pointer-events:none}' +
    '[data-region].sb-sel{outline:3px solid var(--sb-accent,#7aa2f7);outline-offset:4px}' +
    '[data-region].sb-sel::after{background:var(--sb-bg,#1a1b26);color:var(--sb-accent,#7aa2f7);box-shadow:inset 0 0 0 2px var(--sb-accent,#7aa2f7)}' +
    '[data-region].sb-flash{outline:3px solid var(--sb-accent,#7aa2f7);outline-offset:10px;transition:outline-offset .4s}';
  Array.prototype.forEach.call(document.querySelectorAll('.artboard'), function (ab) {
    var sr = ab.attachShadow({ mode: 'open' });
    var base = document.createElement('style');
    base.textContent = BASE_CSS;
    sr.appendChild(base);
    while (ab.firstChild) sr.appendChild(ab.firstChild);
    var entry = { id: ab.getAttribute('data-artboard'), title: ab.getAttribute('data-title') || ab.getAttribute('data-artboard'), el: ab };
    boards.push(entry);
    Array.prototype.forEach.call(sr.querySelectorAll('[data-region]'), function (r) {
      regionEls.push({ id: r.getAttribute('data-region'), el: r, board: entry.id });
    });
    var t = document.createElement('button');
    t.textContent = entry.id;
    t.title = entry.title;
    t.addEventListener('click', function () { nav(entry.id); });
    tabs.appendChild(t);
    // hug the shot to the scaled design (its inline height is a placeholder)
    var fr = sr.querySelector('.shot .frame');
    if (fr) fr.parentNode.style.height = Math.ceil(fr.getBoundingClientRect().height) + 'px';
  });

  // View transform. Hit-testing under the scale uses getBoundingClientRect, never offsetLeft.
  var view = { x: 20, y: 20, k: 1 }, fitMode = 'all';
  function apply() {
    world.style.transform = 'translate(' + view.x + 'px,' + view.y + 'px) scale(' + view.k + ')';
    document.getElementById('zoom').textContent = Math.round(view.k * 100) + '%';
  }
  function clampK(k) { return Math.max(0.1, Math.min(4, k)); }
  function zoomAt(px, py, f) {
    var k2 = clampK(view.k * f);
    view.x = px - (px - view.x) * (k2 / view.k);
    view.y = py - (py - view.y) * (k2 / view.k);
    view.k = k2;
    apply();
  }
  function fitAll() {
    var r = vp.getBoundingClientRect(), w = world.scrollWidth, h = world.scrollHeight;
    if (!w || !h) return;
    view.k = clampK(Math.min((r.width - 20) / w, (r.height - 20) / h, 1));
    view.x = (r.width - w * view.k) / 2;
    view.y = Math.max(10, (r.height - h * view.k) / 2);
    apply();
  }
  function fitBoard(id) {
    var b = boards.filter(function (x) { return x.id.toLowerCase() === String(id).toLowerCase(); })[0];
    if (!b) { nav('all'); return; }
    var r = vp.getBoundingClientRect(), br = b.el.getBoundingClientRect();
    var wx = (br.left - r.left - view.x) / view.k, wy = (br.top - r.top - view.y) / view.k;
    var ww = br.width / view.k, wh = br.height / view.k;
    view.k = clampK(Math.min((r.width - 40) / ww, (r.height - 40) / wh, 1.5));
    view.x = (r.width - ww * view.k) / 2 - wx * view.k;
    view.y = (r.height - wh * view.k) / 2 - wy * view.k;
    apply();
  }
  function nav(id) {
    fitMode = !id || id === 'all' ? 'all' : id;
    if (fitMode === 'all') fitAll(); else fitBoard(id);
    try { history.replaceState(null, '', fitMode === 'all' ? '#' : '#' + id); } catch (e) {}
    Array.prototype.forEach.call(tabs.children, function (b) { b.setAttribute('aria-pressed', String(b.textContent.toLowerCase() === String(id).toLowerCase())); });
  }
  function findRegion(rid) {
    for (var i = 0; i < regionEls.length; i++) if (regionEls[i].id === rid) return regionEls[i];
    return null;
  }
  function jumpToRegion(rid) {
    var reg = findRegion(rid);
    if (!reg) return false;
    var r = vp.getBoundingClientRect(), rr = reg.el.getBoundingClientRect();
    view.x += (r.left + r.width / 2) - (rr.left + rr.width / 2);
    view.y += (r.top + r.height / 2) - (rr.top + rr.height / 2);
    apply();
    reg.el.classList.add('sb-flash');
    setTimeout(function () { reg.el.classList.remove('sb-flash'); }, 700);
    return true;
  }

  // The bridge to the app (the review loop). The page tells the app, one console line
  // each, that it is a canvas ("ready") and what is selected ("sel"); the app hosts the
  // feedback in its own panel and calls window.sbCanvas back. The page never sends a
  // message itself: the user writes and sends feedback in the app.
  function post(m) { try { console.info('sb-canvas ' + JSON.stringify(m)); } catch (e) {} }
  function labelOf(el) {
    var l = (el.getAttribute('data-label') || el.textContent || '').replace(/\s+/g, ' ').trim();
    return l.length > 60 ? l.slice(0, 59) + '…' : l;
  }
  function setSelected(r, on) {
    var i = selected.indexOf(r.id);
    if (on && i < 0) selected.push(r.id);
    if (!on && i >= 0) selected.splice(i, 1);
    r.el.classList.toggle('sb-sel', on);
  }
  function renderFeedback() {
    chips.textContent = '';
    selected.forEach(function (rid) {
      var row = document.createElement('div'); row.className = 'row';
      var b = document.createElement('span'); b.className = 'id'; b.textContent = rid;
      b.addEventListener('click', function () { jumpToRegion(rid); });
      var inp = document.createElement('input');
      inp.placeholder = 'Note for ' + rid;
      inp.value = notes[rid] || '';
      inp.addEventListener('input', function () { notes[rid] = inp.value; renderPayload(); });
      var x = document.createElement('button'); x.className = 'x'; x.textContent = '×'; x.title = 'Deselect';
      x.addEventListener('click', function () { setSelected(findRegion(rid), false); renderFeedback(); });
      row.appendChild(b); row.appendChild(inp); row.appendChild(x);
      chips.appendChild(row);
    });
    document.getElementById('count').textContent = selected.length || '';
    renderPayload();
    post({ t: 'sel', regions: selected.map(function (rid) { var r = findRegion(rid); return { id: rid, board: r.board, label: labelOf(r.el) }; }) });
  }
  function renderPayload() {
    payload.textContent = selected.length
      ? 'Feedback on the design canvas:\n' + selected.map(function (rid) { return rid + (notes[rid] ? ': ' + notes[rid] : ''); }).join('\n')
      : 'No regions selected yet.';
  }
  window.sbCanvas = {
    version: 1,
    hosted: function () { hosted = true; document.body.classList.add('hosted'); fb.classList.remove('open'); return true; },
    focus: function (id) { return jumpToRegion(String(id)); },
    deselect: function (id) { var r = findRegion(String(id)); if (r) { setSelected(r, false); renderFeedback(); } },
    select: function (ids) { (ids || []).forEach(function (id) { var r = findRegion(String(id)); if (r) setSelected(r, true); }); renderFeedback(); },
    clear: function () { selected.slice().forEach(function (id) { setSelected(findRegion(id), false); }); notes = {}; renderFeedback(); }
  };

  // Pointer input: drag pans, two fingers pinch-zoom, a click toggles a region, Shift+drag
  // box-selects, wheel and ctrl+wheel (a trackpad pinch) zoom.
  var ptr = null, pinch = null, pts = {};
  vp.addEventListener('wheel', function (e) {
    e.preventDefault();
    var r = vp.getBoundingClientRect();
    zoomAt(e.clientX - r.left, e.clientY - r.top, Math.exp(-e.deltaY * (e.ctrlKey ? 0.01 : 0.0022)));
  }, { passive: false });
  function startPinch() {
    var ids = Object.keys(pts), a = pts[ids[0]], b = pts[ids[1]], r = vp.getBoundingClientRect();
    var mx = (a.x + b.x) / 2 - r.left, my = (a.y + b.y) / 2 - r.top;
    pinch = { d0: Math.max(1, Math.hypot(a.x - b.x, a.y - b.y)), k0: view.k, wx: (mx - view.x) / view.k, wy: (my - view.y) / view.k };
    ptr = null; marquee.style.display = 'none'; vp.classList.remove('panning');
  }
  vp.addEventListener('pointerdown', function (e) {
    if (e.button !== 0 && e.pointerType === 'mouse') return;
    vp.setPointerCapture(e.pointerId);
    pts[e.pointerId] = { x: e.clientX, y: e.clientY };
    if (pinch || Object.keys(pts).length > 1) { startPinch(); return; }
    var path = e.composedPath(), region = null;
    for (var i = 0; i < path.length && !region; i++) {
      var n = path[i];
      if (n && n.getAttribute && n.getAttribute('data-region')) region = findRegion(n.getAttribute('data-region'));
    }
    ptr = { id: e.pointerId, x0: e.clientX, y0: e.clientY, x: view.x, y: view.y, region: region, box: e.shiftKey, moved: false };
    if (ptr.box) { marquee.style.display = 'block'; sizeMarquee(e.clientX, e.clientY, e.clientX, e.clientY); }
  });
  vp.addEventListener('pointermove', function (e) {
    if (pts[e.pointerId]) { pts[e.pointerId].x = e.clientX; pts[e.pointerId].y = e.clientY; }
    if (pinch) {
      var ids = Object.keys(pts);
      if (ids.length < 2) return;
      var a = pts[ids[0]], b = pts[ids[1]], r = vp.getBoundingClientRect();
      var k2 = clampK(pinch.k0 * Math.max(1, Math.hypot(a.x - b.x, a.y - b.y)) / pinch.d0);
      view.k = k2;
      view.x = (a.x + b.x) / 2 - r.left - pinch.wx * k2;
      view.y = (a.y + b.y) / 2 - r.top - pinch.wy * k2;
      apply();
      return;
    }
    if (!ptr || e.pointerId !== ptr.id) return;
    var dx = e.clientX - ptr.x0, dy = e.clientY - ptr.y0;
    if (Math.abs(dx) > 3 || Math.abs(dy) > 3) ptr.moved = true;
    if (ptr.box && ptr.moved) { sizeMarquee(ptr.x0, ptr.y0, e.clientX, e.clientY); return; }
    if (!ptr.region || ptr.moved) { vp.classList.add('panning'); view.x = ptr.x + dx; view.y = ptr.y + dy; apply(); }
  });
  vp.addEventListener('pointerup', function (e) {
    delete pts[e.pointerId];
    if (pinch) { if (Object.keys(pts).length < 2) pinch = null; return; }
    if (!ptr || e.pointerId !== ptr.id) return;
    marquee.style.display = 'none';
    if (ptr.box && ptr.moved) {
      var r = vp.getBoundingClientRect();
      var x1 = Math.min(ptr.x0, e.clientX), x2 = Math.max(ptr.x0, e.clientX), y1 = Math.min(ptr.y0, e.clientY), y2 = Math.max(ptr.y0, e.clientY);
      regionEls.forEach(function (reg) {
        var rr = reg.el.getBoundingClientRect();
        setSelected(reg, rr.left < x2 && rr.right > x1 && rr.top < y2 && rr.bottom > y1);
      });
    } else if (!ptr.moved && ptr.region) {
      setSelected(ptr.region, selected.indexOf(ptr.region.id) < 0);
      if (!hosted && selected.length === 1) { fb.classList.add('open'); document.getElementById('fbToggle').setAttribute('aria-pressed', 'true'); }
    }
    vp.classList.remove('panning');
    ptr = null;
    renderFeedback();
  });
  vp.addEventListener('pointercancel', function (e) {
    delete pts[e.pointerId];
    if (Object.keys(pts).length < 2) pinch = null;
    ptr = null; marquee.style.display = 'none'; vp.classList.remove('panning');
  });
  function sizeMarquee(x1, y1, x2, y2) {
    var r = vp.getBoundingClientRect();
    marquee.style.left = (Math.min(x1, x2) - r.left) + 'px';
    marquee.style.top = (Math.min(y1, y2) - r.top) + 'px';
    marquee.style.width = Math.abs(x2 - x1) + 'px';
    marquee.style.height = Math.abs(y2 - y1) + 'px';
  }

  document.getElementById('zoomIn').addEventListener('click', function () { var r = vp.getBoundingClientRect(); zoomAt(r.width / 2, r.height / 2, 1.25); });
  document.getElementById('zoomOut').addEventListener('click', function () { var r = vp.getBoundingClientRect(); zoomAt(r.width / 2, r.height / 2, 0.8); });
  document.getElementById('fitAll').addEventListener('click', function () { nav('all'); });
  document.getElementById('fbToggle').addEventListener('click', function () {
    this.setAttribute('aria-pressed', String(fb.classList.toggle('open')));
  });
  // (no Copy button: the sandbox has no clipboard JS; the payload is copied natively)

  // boot: #a, #b … opens that artboard; a narrow screen opens on the first one
  renderFeedback();
  apply();
  var h = (location.hash || '').replace('#', '');
  if (h) nav(h);
  else if (boards.length && vp.getBoundingClientRect().width < 640) nav(boards[0].id);
  else fitAll();
  window.addEventListener('resize', function () { if (!ptr && !pinch) { if (fitMode === 'all') fitAll(); else fitBoard(fitMode); } });
  post({ t: 'ready', v: 1, boards: boards.map(function (b) { return { id: b.id, title: b.title }; }) });

  // Structural self-check: the user is the visual reviewer, you are the structural one.
  window.__sbCheck = function () {
    var fails = [];
    function ok(c, m) { if (!c) fails.push(m); }
    ok(boards.length >= 1, 'no artboards');
    ok(regionEls.length >= 1, 'no numbered regions');
    ok(typeof window.sbCanvas.hosted === 'function', 'the app bridge (window.sbCanvas) is missing');
    ok(!document.querySelector('iframe'), 'iframe present');
    ok(!document.querySelector('script[src],link[rel=stylesheet],img[src^="http"]'), 'external resource');
    var ps = getComputedStyle(payload);
    ok(ps.userSelect === 'text' || ps.webkitUserSelect === 'text', 'payload not selectable');
    ok(!vp.contains(payload), 'payload inside the touch-action:none viewport');
    var seen = {};
    regionEls.forEach(function (r) { ok(!seen[r.id], 'duplicate region ' + r.id); seen[r.id] = 1; ok(/^[A-Z][0-9]{1,3}$/.test(r.id), 'region id ' + r.id + ' is not like A1'); });
    boards.forEach(function (b) {
      ok(!!b.el.shadowRoot, 'shadow root missing on ' + b.id);
      var sh = b.el.shadowRoot.querySelector('.shot');
      if (sh) {
        ok(getComputedStyle(sh).overflow === 'hidden', 'artboard ' + b.id + ': .shot not clipping');
        var fr = sh.querySelector('.frame');
        ok(fr && getComputedStyle(fr).transformOrigin.indexOf('0px') === 0, 'artboard ' + b.id + ': .frame transform-origin lost');
      }
      var css = b.el.shadowRoot.querySelector('style:last-of-type');
      var text = css ? css.textContent.replace(/\/\*[\s\S]*?\*\//g, '') : '';
      ok(css && !/\d(vw|vh)\b/.test(text), 'viewport units inside artboard ' + b.id);
      ok(css && !/position:\s*fixed/.test(text), 'position:fixed inside artboard ' + b.id);
    });
    var total = document.documentElement.outerHTML.length;
    boards.forEach(function (b) { total += b.el.shadowRoot ? b.el.shadowRoot.innerHTML.length : 0; });
    ok(total < 2 * 1024 * 1024, 'over the 2 MB artifact cap');
    return fails;
  };
  var f = window.__sbCheck();
  document.getElementById('check').textContent = f.length ? 'FAIL: ' + f.join('; ') : 'PASS';
})();
</script>
</body>
</html>
```

## 5. Before you save

- The self-check reports PASS; the page stays under 2 MB.
- The `html-artifact` sweep: no `http`, `src=`, `import`, `localStorage`, `sessionStorage`,
  `eval`, `new Function`, `webgl`, gone or harmless (an artboard's `href="#…"` links are harmless:
  links never navigate in the sandbox).
- Every artboard has at least one region; ids are unique across the page; every region has a
  `data-label`.
- The chrome reads correctly in light and dark (artboards keep their own colours; check their
  edges against `--sb-bg`).
- Tell the user in one line how to use it, and link the artifact as `[Title](artifact:<id>)`.
