---
name: design-canvas
description: Design a UI (landing page, app screen, mockup) as an artboard canvas artifact — numbered regions the user clicks and annotates, feedback flows back to chat for revision
arguments: 'what to design, e.g. "landing page for X" or "settings screen"'
---

# Design a UI on a canvas

When the user asks for **UI design** — a landing page, an app screen, a mockup, "show me three
directions" — don't just write a page: build a **design canvas**, one `html` artifact where the
designs sit at real size on a pan-and-zoom canvas, split into **numbered regions** the user
clicks to annotate. The user reviews visually and sends region ids and notes back; you revise.
The `html-artifact` skill's sandbox rules apply to this page too (no network, no `eval`, no
storage, at most 2 MB). Notes the user added after `/design-canvas` come first.

## 1. The contract the page keeps

- **One page, all artboards.** Each direction or screen is a
  `<section class="artboard" data-artboard="A" data-title="A — editorial">` with its own
  `<style>`: at runtime every artboard's content moves into a **shadow root**, so one
  artboard's CSS can never leak into another's.
- **Artboards are fixed design widths** (desktop 1200–1440 px, mobile 390 px) shown inside a
  `.shot` frame scaled down with `transform: scale()`. The sandbox window is not the artboard:
  inside artboards, **no vw/vh, no media queries, no `position:fixed`** — use
  `container-type: inline-size` with `@container` queries on the artboard itself.
- **Numbered regions are the contract with the user.** Mark every reviewable unit with
  `data-region="A1"` (artboard letter + region number): the hero, the nav, the card grid, a
  button. The ids show as badges, get quoted in chat, and **stay stable across revisions** —
  never renumber what exists.
- **The chrome follows the app theme** (`--sb-*` variables with fallbacks, opted in with
  `<meta name="switchboard-theme" content="app">`); **artboards carry the design's own
  colours** — that is the point of a design.
- **Interaction (the review loop):** drag pans; two fingers pinch-zoom (the page handles touch
  itself; `touch-action:none` suppresses the host's built-in zoom); wheel and ctrl+wheel (a
  trackpad pinch arrives as ctrl+wheel) zoom; click toggles a region's selection; Shift+drag
  box-selects. A narrow screen (phone, narrow panel) opens on the first artboard; a resize
  re-fits to what the tabs last selected. The Feedback panel lists selected regions as chips
  with a note input, and the **payload** is a selectable `<pre>` the user copies into chat —
  or just quotes the ids.
- **No clipboard JS.** The desktop sandbox runs `javascriptCanAccessClipboard:false`;
  `execCommand('copy')` without a trusted gesture returns false and `navigator.clipboard` is
  denied (measured 2026-12-04 — project memory `notes/canvas-m0.md`). The payload must be plain
  selectable text (`user-select:text`) and live **outside** the `touch-action:none` viewport, so
  selection and copy work natively on desktop (verified) and on Android (the sandbox suppresses neither; not device-verified).
- **End with a self-check.** A small structural assertion function (`window.__sbCheck`, result
  in a hidden `#check`) that verifies: artboards and regions exist, no external resources, the
  payload is selectable and outside the viewport, and no artboard CSS uses vw/vh or
  `position:fixed`. Before telling the user the canvas is ready, make sure it reports PASS. The
  user is the visual reviewer; you are the structural one.

## 2. Shadow DOM traps

The template below handles these; if you rewrite the page, don't regress them:

- Region ids live **inside** shadow roots: `document.getElementById`, `:target` and document
  `querySelector` cannot see them. Collect them at boot by walking each `shadowRoot` (the
  template keeps a `regionEls` list).
- Selection and badge CSS must be **injected into every shadow root** (the template's
  `BASE_CSS`): page-level rules do not cross the boundary. The same goes for the template's own
  `.shot`/`.frame` rules (clipping, `transform-origin: 0 0`) — in page CSS they silently do
  nothing and the scaled frame spills onto the neighbouring artboard (a bug that shipped once;
  the self-check now asserts both land inside the shadow root). Boot wiring hugs each `.shot`
  to its scaled design's height, so thumbnails carry no dead band.
- Hit-testing under `transform: scale()` must use `getBoundingClientRect()` (viewport
  coordinates), never `offsetLeft`/`offsetTop`.
- To find which region a click landed on, walk `e.composedPath()` (the template does this on the
  viewport's `pointerdown`).

## 3. Running the review loop

1. `switchboard_artifact_create` (kind `html`): one to three artboards covering the directions,
   each with numbered regions. Clear title, linked as `[Title](artifact:<id>)`, and one line for
   the user: click regions (Shift+drag for a box), add notes, copy the payload back — or quote
   ids like "A2, B1".
2. Feedback arrives as payload text or bare ids in chat. Revise with
   `switchboard_artifact_update` (it replaces the whole content): keep the ids stable, apply the
   notes region by region, re-run the structural sweep of section 5.
3. Iterate until the user approves a direction. Record the approval where it outlives the chat —
   the version and the chosen artboard in the artifact title (e.g. `Landing page — approved v3 ·
   B`) or a note in the plan artifact — then ask what next: implement it in the repo (a separate
   code change with its own pull request, per the repo's rules) or keep polishing the canvas. The
   artifact stays the living spec.
4. "The header in A is too tall" in plain chat is feedback too — no payload needed.

## 4. Template

A reference template, verified by the M0 experiments of 2026-12-04: it renders, its self-check
passes, and the whole loop — trusted click on a shadow region, selection chip, note into the
payload, jump-to-region, pan/zoom — was exercised with synthesized input. Start from it: replace
the three example artboards with the real design, keep the chrome, the shadow-root wiring, the
feedback panel and the self-check.

```html
<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="switchboard-theme" content="app">
<title>Design canvas — Acme landing page</title>
<style>
  /* Page chrome only. Artboard CSS lives inside each artboard (shadow root).
     No vw/vh, no media queries, no position:fixed anywhere: the sandbox window
     is not the artboard. */
  * { box-sizing: border-box; }
  html, body { height: 100%; margin: 0; }
  body {
    display: flex; flex-direction: column; overflow: hidden;
    font: 13px/1.45 var(--sb-font, system-ui, sans-serif);
    background: var(--sb-bg, #1a1b26); color: var(--sb-text, #c0caf5);
  }
  #bar {
    display: flex; align-items: center; gap: 6px; flex-wrap: wrap;
    padding: 6px 10px; border-bottom: 1px solid var(--sb-line, #292e42);
    background: var(--sb-surface, #1f2335);
  }
  #bar .title { font-weight: 600; color: var(--sb-strong, #a9b1d6); margin-right: 8px; }
  #bar button {
    font: inherit; padding: 3px 10px; cursor: pointer; color: var(--sb-text, #c0caf5);
    background: transparent; border: 1px solid var(--sb-line, #292e42); border-radius: 6px;
  }
  #bar button[aria-pressed="true"], #bar button:hover { border-color: var(--sb-accent, #7aa2f7); color: var(--sb-strong, #a9b1d6); }
  #bar .spacer { flex: 1; }
  #viewport { position: relative; flex: 1; overflow: hidden; touch-action: none; cursor: grab; }
  #viewport.panning { cursor: grabbing; }
  #world { position: absolute; top: 0; left: 0; display: flex; gap: 28px; padding: 28px; align-items: flex-start; transform-origin: 0 0; }
  .artboard { flex: none; }
  /* A viewport frame: a fixed-width design scaled to fit. The wrapper carries the
     scaled size (transform does not change layout), the frame the design width.
     The .shot/.frame rules below live in BASE_CSS, not here: artboard content is
     moved into each artboard's shadow root and page CSS does not reach inside it
     (skill §2) — without overflow:hidden and a 0 0 origin the scaled frame spills
     over the neighbouring artboard. */
  #marquee { position: absolute; display: none; border: 1px dashed var(--sb-accent, #7aa2f7); background: rgba(122, 162, 247, .12); pointer-events: none; }
  #fb {
    display: none; flex-direction: column; gap: 6px; max-height: 42%;
    padding: 8px 10px; border-top: 1px solid var(--sb-line, #292e42); background: var(--sb-surface, #1f2335);
  }
  #fb.open { display: flex; }
  #fb .hint { color: var(--sb-muted, #565f89); }
  #chips { display: flex; flex-wrap: wrap; gap: 6px; }
  #chips .chip {
    display: inline-flex; align-items: center; gap: 4px; padding: 2px 4px 2px 8px;
    border: 1px solid var(--sb-accent, #7aa2f7); border-radius: 6px; background: var(--sb-accent-soft, rgba(122,162,247,.14));
  }
  #chips .chip b { cursor: pointer; color: var(--sb-strong, #a9b1d6); }
  #chips .chip input {
    font: inherit; width: 15em; color: inherit; background: transparent;
    border: 0; border-bottom: 1px solid var(--sb-line, #292e42); outline: 0;
  }
  #chips .chip .x { cursor: pointer; border: 0; background: none; color: var(--sb-muted, #565f89); padding: 0 4px; }
  /* The feedback payload: SELECTABLE text the user copies with the native
     selection (desktop context menu / Android long-press). Never inside
     #viewport (touch-action:none) and never user-select:none. */
  #payload {
    margin: 0; padding: 6px 8px; overflow: auto; white-space: pre-wrap; user-select: text; -webkit-user-select: text;
    font-family: var(--sb-mono, ui-monospace, monospace); font-size: 12px;
    color: var(--sb-strong, #a9b1d6); background: var(--sb-bg, #1a1b26);
    border: 1px solid var(--sb-line, #292e42); border-radius: 6px;
  }
  #fb .row { display: flex; gap: 8px; align-items: center; }
  #check { display: none; }
</style>
</head>
<body>
<div id="bar">
  <span class="title">Acme landing page</span>
  <span id="tabs"></span>
  <span class="spacer"></span>
  <button id="zoomOut" title="Zoom out">−</button>
  <button id="zoomIn" title="Zoom in">+</button>
  <button id="fitAll" title="Fit all artboards">Fit</button>
  <button id="fbToggle" aria-pressed="false" title="Feedback panel">Feedback</button>
</div>
<div id="viewport">
  <div id="world">
    <section class="artboard" data-artboard="A" data-title="A — editorial">
      <style>
        /* Artboard CSS: scoped to this shadow root. container-type on .ab makes
           @container queries resolve against the artboard, not the window.
           No vw/vh, no media queries, no position:fixed in here. */
        .ab { container-type: inline-size; container-name: ab; width: 1200px; padding: 32px; background: #fff; color: #1a1a2e; font: 15px/1.5 Georgia, serif; }
        .ab h1 { font-size: 44px; margin: 0 0 8px; }
        .ab .lede { font-size: 18px; color: #444; max-width: 34em; }
        .ab .cards { display: grid; gap: 20px; margin-top: 28px; grid-template-columns: 1fr; }
        @container ab (min-width: 700px) { .ab .cards { grid-template-columns: 1fr 1fr 1fr; } }
        .ab .card { border: 1px solid #ddd; border-radius: 10px; padding: 18px; }
        .ab .card h3 { margin: 0 0 6px; font-size: 17px; }
        .ab .cta { display: inline-block; margin-top: 20px; padding: 10px 22px; background: #1a1a2e; color: #fff; border-radius: 8px; text-decoration: none; }
      </style>
      <div class="shot" style="width:660px;height:460px">
        <div class="frame" style="width:1200px;transform:scale(0.55)">
          <div class="ab">
            <div data-region="A1">
              <h1>Ship designs, not specs.</h1>
              <p class="lede">Acme turns your brief into a living canvas your team can review, annotate and approve.</p>
            </div>
            <div data-region="A2"><a class="cta" href="#a2">Start a design</a></div>
            <div class="cards" data-region="A3">
              <div class="card"><h3>Artboards</h3><p>Every direction side by side, numbered for precise feedback.</p></div>
              <div class="card"><h3>Review</h3><p>Select a region, add a note, send it back to the designer.</p></div>
              <div class="card"><h3>Approve</h3><p>Pin the version you chose and hand it to implementation.</p></div>
            </div>
          </div>
        </div>
      </div>
    </section>

    <section class="artboard" data-artboard="B" data-title="B — compact dashboard">
      <style>
        .ab { container-type: inline-size; width: 1200px; padding: 24px; background: #f6f7fb; color: #222; font: 14px/1.45 system-ui, sans-serif; }
        .ab .top { display: flex; align-items: center; gap: 12px; padding: 10px 14px; background: #fff; border: 1px solid #e3e5ef; border-radius: 10px; }
        .ab .top .logo { width: 26px; height: 26px; border-radius: 6px; background: #4c6ef5; }
        .ab .top nav { margin-left: auto; display: flex; gap: 14px; color: #555; }
        .ab .grid { display: grid; gap: 16px; margin-top: 16px; grid-template-columns: 1fr; }
        @container (min-width: 700px) { .ab .grid { grid-template-columns: 2fr 1fr; } }
        .ab .panel { background: #fff; border: 1px solid #e3e5ef; border-radius: 10px; padding: 16px; }
        .ab .panel h3 { margin: 0 0 10px; font-size: 15px; }
        .ab .bars { display: flex; align-items: flex-end; gap: 6px; height: 90px; }
        .ab .bars i { flex: 1; background: #4c6ef5; border-radius: 3px 3px 0 0; }
        .ab .list { margin: 0; padding: 0; list-style: none; }
        .ab .list li { padding: 7px 0; border-bottom: 1px solid #eef0f6; }
      </style>
      <div class="shot" style="width:660px;height:460px">
        <div class="frame" style="width:1200px;transform:scale(0.55)">
          <div class="ab">
            <div class="top" data-region="B1">
              <div class="logo"></div><b>Acme</b>
              <nav><span>Overview</span><span>Designs</span><span>Team</span></nav>
            </div>
            <div class="grid">
              <div class="panel" data-region="B2">
                <h3>Reviews this week</h3>
                <div class="bars"><i style="height:40%"></i><i style="height:65%"></i><i style="height:50%"></i><i style="height:85%"></i><i style="height:70%"></i><i style="height:95%"></i><i style="height:60%"></i></div>
              </div>
              <div class="panel" data-region="B3">
                <h3>Recent</h3>
                <ul class="list"><li>Landing page — v3</li><li>Pricing — v1</li><li>Onboarding — v7</li></ul>
              </div>
            </div>
          </div>
        </div>
      </div>
    </section>

    <section class="artboard" data-artboard="C" data-title="C — mobile first">
      <style>
        .ab { container-type: inline-size; width: 390px; padding: 20px; background: #101418; color: #e8edf2; font: 15px/1.5 system-ui, sans-serif; }
        .ab h1 { font-size: 26px; margin: 12px 0 6px; }
        .ab p { color: #9aa7b4; }
        .ab .btn { display: block; text-align: center; padding: 12px; margin-top: 18px; background: #3b82f6; color: #fff; border-radius: 10px; text-decoration: none; font-weight: 600; }
        .ab .tiles { display: grid; gap: 10px; margin-top: 18px; grid-template-columns: 1fr 1fr; }
        .ab .tile { background: #1b222b; border-radius: 10px; padding: 12px; }
      </style>
      <div class="shot" style="width:392px;height:560px">
        <div class="frame" style="width:390px">
          <div class="ab">
            <svg data-region="C1" width="34" height="34" viewBox="0 0 34 34"><rect width="34" height="34" rx="8" fill="#3b82f6"/><path d="M9 22 L17 10 L25 22 Z" fill="#fff"/></svg>
            <div data-region="C2">
              <h1>Design on the go.</h1>
              <p>Review artboards, pick regions, send notes — all from your phone.</p>
            </div>
            <a class="btn" data-region="C3" href="#c3">Open canvas</a>
            <div class="tiles" data-region="C4">
              <div class="tile"><b>3</b> directions</div>
              <div class="tile"><b>12</b> notes</div>
            </div>
          </div>
        </div>
      </div>
    </section>
  </div>
  <div id="marquee"></div>
</div>
<div id="fb">
  <div class="row">
    <span class="hint">Select regions on the canvas (click; Shift+drag for a box), type notes, then select the block below and copy it into the chat (Ctrl/Cmd+C) — or just quote the region ids.</span>
  </div>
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
  var boards = [], regionEls = [], selected = [], notes = {};

  // --- artboard isolation: every artboard's content moves into its own shadow
  // root, so its CSS cannot leak into the others. Region ids live inside the
  // shadow roots: document-level getElementById/querySelector cannot see them;
  // everything below walks shadowRoot explicitly.
  var BASE_CSS =
    ':host{display:block}' +
    /* design content is authored border-box: with content-box a padded .ab is
       wider than its frame and its right edge gets clipped by the shot */
    '*,*::before,*::after{box-sizing:border-box}' +
    '.shot{position:relative;overflow:hidden;border:1px solid var(--sb-line,#292e42);border-radius:8px;background:var(--sb-surface-2,#232840)}' +
    '.shot>.frame{transform-origin:0 0}' +
    '[data-region]{position:relative}' +
    '[data-region]::after{content:attr(data-region);position:absolute;top:-9px;left:-9px;z-index:9;' +
    'font:600 10px/1 system-ui,sans-serif;padding:3px 5px;border-radius:8px;' +
    'background:#7aa2f7;color:#10131f;pointer-events:none}' +
    '[data-region].sb-sel{outline:3px solid #7aa2f7;outline-offset:3px}' +
    '[data-region].sb-sel::after{background:#22c55e}';
  Array.prototype.forEach.call(document.querySelectorAll('.artboard'), function (ab, i) {
    var sr = ab.attachShadow({ mode: 'open' });
    var base = document.createElement('style');
    base.textContent = BASE_CSS;
    sr.appendChild(base);
    while (ab.firstChild) sr.appendChild(ab.firstChild); // artboard <style> + content move in together
    var entry = { id: ab.getAttribute('data-artboard'), title: ab.getAttribute('data-title') || ab.getAttribute('data-artboard'), el: ab, index: i };
    boards.push(entry);
    Array.prototype.forEach.call(sr.querySelectorAll('[data-region]'), function (r) {
      regionEls.push({ id: r.getAttribute('data-region'), el: r, board: entry.id });
    });
    var t = document.createElement('button');
    t.textContent = entry.id;
    t.title = entry.title;
    t.addEventListener('click', function () { nav(entry.id); });
    tabs.appendChild(t);
    // hug the shot to the scaled design (the inline height is a placeholder):
    // the frame's rect carries its own scale; the world transform is still
    // identity here, boot's fit() runs after this loop
    var fr = sr.querySelector('.shot .frame');
    if (fr) fr.parentNode.style.height = Math.ceil(fr.getBoundingClientRect().height) + 'px';
  });

  // --- view transform (pan/zoom). Hit-testing under the scale always uses
  // getBoundingClientRect, never offsetLeft/offsetTop.
  var view = { x: 20, y: 20, k: 1 };
  var fitMode = 'all'; // what a resize re-fits to: 'all' or an artboard id
  function apply() { world.style.transform = 'translate(' + view.x + 'px,' + view.y + 'px) scale(' + view.k + ')'; }
  function clampK(k) { return Math.max(0.1, Math.min(4, k)); }
  function zoomAt(px, py, f) {
    var k2 = clampK(view.k * f);
    view.x = px - (px - view.x) * (k2 / view.k);
    view.y = py - (py - view.y) * (k2 / view.k);
    view.k = k2;
    apply();
  }
  function fitAll() {
    var r = vp.getBoundingClientRect();
    var w = world.scrollWidth, h = world.scrollHeight;
    if (!w || !h) return;
    view.k = clampK(Math.min((r.width - 20) / w, (r.height - 20) / h, 1));
    view.x = (r.width - w * view.k) / 2;
    view.y = Math.max(10, (r.height - h * view.k) / 2);
    apply();
  }
  function fitBoard(id) {
    var b = null;
    for (var i = 0; i < boards.length; i++) if (boards[i].id.toLowerCase() === String(id).toLowerCase()) b = boards[i];
    if (!b) { nav('all'); return; }
    var r = vp.getBoundingClientRect(), br = b.el.getBoundingClientRect();
    // br reflects the current transform; convert the board's box to world coords
    var wx = (br.left - r.left - view.x) / view.k, wy = (br.top - r.top - view.y) / view.k;
    var ww = br.width / view.k, wh = br.height / view.k;
    view.k = clampK(Math.min((r.width - 40) / ww, (r.height - 40) / wh, 1.5));
    view.x = (r.width - ww * view.k) / 2 - wx * view.k;
    view.y = (r.height - wh * view.k) / 2 - wy * view.k;
    apply();
  }
  function nav(id) {
    fitMode = !id || id === 'all' ? 'all' : id;
    if (!id || id === 'all') fitAll(); else fitBoard(id);
    try { history.replaceState(null, '', id && id !== 'all' ? '#' + id : '#'); } catch (e) {}
    var btns = tabs.children;
    for (var i = 0; i < btns.length; i++) btns[i].setAttribute('aria-pressed', String(btns[i].textContent.toLowerCase() === String(id).toLowerCase()));
  }
  function jumpToRegion(rid) {
    for (var i = 0; i < regionEls.length; i++) {
      if (regionEls[i].id === rid) {
        var r = vp.getBoundingClientRect(), rr = regionEls[i].el.getBoundingClientRect();
        view.x += (r.left + r.width / 2) - (rr.left + rr.width / 2);
        view.y += (r.top + r.height / 2) - (rr.top + rr.height / 2);
        apply();
        return true;
      }
    }
    return false;
  }

  // --- selection + feedback payload (L2). The payload is a selectable <pre>:
  // copying works through the native selection, no clipboard JS required.
  function setSelected(r, on) {
    var i = selected.indexOf(r.id);
    if (on && i < 0) selected.push(r.id);
    if (!on && i >= 0) selected.splice(i, 1);
    r.el.classList.toggle('sb-sel', on);
  }
  function renderFeedback() {
    chips.textContent = '';
    selected.forEach(function (rid) {
      var chip = document.createElement('span');
      chip.className = 'chip';
      var b = document.createElement('b');
      b.textContent = rid;
      b.title = 'Jump to ' + rid;
      b.addEventListener('click', function () { jumpToRegion(rid); });
      var inp = document.createElement('input');
      inp.placeholder = 'note for ' + rid + '…';
      inp.value = notes[rid] || '';
      inp.addEventListener('input', function () { notes[rid] = inp.value; renderPayload(); });
      var x = document.createElement('button');
      x.className = 'x';
      x.textContent = '×';
      x.title = 'Deselect';
      x.addEventListener('click', function () { setSelected(findRegion(rid), false); renderFeedback(); });
      chip.appendChild(b); chip.appendChild(inp); chip.appendChild(x);
      chips.appendChild(chip);
    });
    renderPayload();
  }
  function renderPayload() {
    var lines = [];
    selected.forEach(function (rid) { lines.push(rid + (notes[rid] ? ': ' + notes[rid] : '')); });
    payload.textContent = lines.length ? 'Feedback on the design canvas:\n' + lines.join('\n') + '\n\n(quote these ids in the chat)' : 'No regions selected yet.';
  }
  function findRegion(rid) {
    for (var i = 0; i < regionEls.length; i++) if (regionEls[i].id === rid) return regionEls[i];
    return null;
  }

  // --- pointer interaction: drag pans, two fingers pinch-zoom, click toggles a
  // region, Shift+drag box-selects, wheel (and trackpad pinch, which arrives as
  // ctrl+wheel) zooms. touch-action:none on #viewport plus preventDefault keeps
  // the host's own zoom out of the way.
  var ptr = null;   // one finger / mouse: pan, click, box-select
  var pinch = null; // two fingers: {d0, k0, wx, wy}; (wx, wy) is the world point
                    // under the midpoint at the start, kept under the midpoint
  var pts = {};     // every active pointer's position, by pointerId
  vp.addEventListener('wheel', function (e) {
    e.preventDefault();
    var r = vp.getBoundingClientRect();
    var f = Math.exp(-e.deltaY * (e.ctrlKey ? 0.01 : 0.0022));
    zoomAt(e.clientX - r.left, e.clientY - r.top, f);
  }, { passive: false });
  function startPinch() {
    var ids = Object.keys(pts), a = pts[ids[0]], b = pts[ids[1]];
    var r = vp.getBoundingClientRect();
    var mx = (a.x + b.x) / 2 - r.left, my = (a.y + b.y) / 2 - r.top;
    pinch = {
      d0: Math.max(1, Math.hypot(a.x - b.x, a.y - b.y)),
      k0: view.k,
      wx: (mx - view.x) / view.k,
      wy: (my - view.y) / view.k
    };
    ptr = null; // a pinch is never a click or a pan
    marquee.style.display = 'none';
    vp.classList.remove('panning');
  }
  vp.addEventListener('pointerdown', function (e) {
    if (e.button !== 0 && e.pointerType === 'mouse') return;
    vp.setPointerCapture(e.pointerId);
    pts[e.pointerId] = { x: e.clientX, y: e.clientY };
    if (pinch || Object.keys(pts).length > 1) { startPinch(); return; }
    var path = e.composedPath();
    var region = null;
    for (var i = 0; i < path.length; i++) {
      var n = path[i];
      if (n && n.getAttribute && n.getAttribute('data-region')) { region = findRegion(n.getAttribute('data-region')); break; }
    }
    ptr = { id: e.pointerId, x0: e.clientX, y0: e.clientY, x: view.x, y: view.y, region: region, box: e.shiftKey, moved: false };
    if (ptr.box) { marquee.style.display = 'block'; sizeMarquee(e.clientX, e.clientY, e.clientX, e.clientY); }
  });
  vp.addEventListener('pointermove', function (e) {
    if (pts[e.pointerId]) { pts[e.pointerId].x = e.clientX; pts[e.pointerId].y = e.clientY; }
    if (pinch) {
      var ids = Object.keys(pts);
      if (ids.length < 2) return;
      var a = pts[ids[0]], b = pts[ids[1]];
      var r = vp.getBoundingClientRect();
      var mx = (a.x + b.x) / 2 - r.left, my = (a.y + b.y) / 2 - r.top;
      var d = Math.max(1, Math.hypot(a.x - b.x, a.y - b.y));
      var k2 = clampK(pinch.k0 * d / pinch.d0);
      view.k = k2;
      view.x = mx - pinch.wx * k2;
      view.y = my - pinch.wy * k2;
      apply();
      return;
    }
    if (!ptr || e.pointerId !== ptr.id) return;
    var dx = e.clientX - ptr.x0, dy = e.clientY - ptr.y0;
    if (Math.abs(dx) > 3 || Math.abs(dy) > 3) ptr.moved = true;
    if (ptr.box && ptr.moved) { sizeMarquee(ptr.x0, ptr.y0, e.clientX, e.clientY); return; }
    if (!ptr.region || ptr.moved) {
      vp.classList.add('panning');
      view.x = ptr.x + dx; view.y = ptr.y + dy;
      apply();
    }
  });
  vp.addEventListener('pointerup', function (e) {
    delete pts[e.pointerId];
    if (pinch) { if (Object.keys(pts).length < 2) pinch = null; return; }
    if (!ptr || e.pointerId !== ptr.id) return;
    marquee.style.display = 'none';
    if (ptr.box && ptr.moved) {
      var r = vp.getBoundingClientRect();
      var x1 = Math.min(ptr.x0, e.clientX) - r.left, x2 = Math.max(ptr.x0, e.clientX) - r.left;
      var y1 = Math.min(ptr.y0, e.clientY) - r.top, y2 = Math.max(ptr.y0, e.clientY) - r.top;
      regionEls.forEach(function (reg) {
        var rr = reg.el.getBoundingClientRect();
        var hit = rr.left - r.left < x2 && rr.right - r.left > x1 && rr.top - r.top < y2 && rr.bottom - r.top > y1;
        setSelected(reg, hit);
      });
    } else if (!ptr.moved && ptr.region) {
      setSelected(ptr.region, selected.indexOf(ptr.region.id) < 0);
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

  // --- chrome wiring
  document.getElementById('zoomIn').addEventListener('click', function () { var r = vp.getBoundingClientRect(); zoomAt(r.width / 2, r.height / 2, 1.25); });
  document.getElementById('zoomOut').addEventListener('click', function () { var r = vp.getBoundingClientRect(); zoomAt(r.width / 2, r.height / 2, 0.8); });
  document.getElementById('fitAll').addEventListener('click', function () { nav('all'); });
  var fbToggle = document.getElementById('fbToggle');
  fbToggle.addEventListener('click', function () {
    var open = fb.classList.toggle('open');
    fbToggle.setAttribute('aria-pressed', String(open));
  });
  // No Copy button: the desktop sandbox runs with javascriptCanAccessClipboard:false
  // and M0 experiment 5c could not demonstrate a scripted copy there with a trusted
  // gesture, so the payload below is plain selectable text (user-select:text) and the
  // user copies it natively. Do not re-add a clipboard-API button without re-running
  // that experiment.

  // --- boot: hash routing (#a, #b, …), fit, initial payload
  renderFeedback();
  apply();
  var h = (location.hash || '').replace('#', '');
  // a narrow screen (a phone, a narrow panel) can't show the whole world
  // legibly: open on the first artboard instead of fitting all of them
  if (h) nav(h);
  else if (boards.length && vp.getBoundingClientRect().width < 640) nav(boards[0].id);
  else fitAll();
  window.addEventListener('resize', function () {
    if (ptr || pinch) return;
    if (fitMode === 'all') fitAll(); else fitBoard(fitMode);
  });

  // --- structural self-check (the user is the visual reviewer; agents verify
  // structure). Results land in #check and window.__sbCheck.
  window.__sbCheck = function () {
    var fails = [];
    function ok(cond, msg) { if (!cond) fails.push(msg); }
    ok(boards.length >= 1, 'no artboards');
    ok(regionEls.length >= 1, 'no numbered regions');
    ok(!document.querySelector('iframe'), 'iframe present (frame-src is none)');
    ok(!document.querySelector('script[src],link[rel=stylesheet],img[src^="http"]'), 'external resource reference');
    var ps = getComputedStyle(payload);
    ok(ps.userSelect === 'text' || ps.webkitUserSelect === 'text', 'payload not selectable');
    ok(!vp.contains(payload), 'payload inside the touch-action:none viewport');
    boards.forEach(function (b) {
      ok(!!b.el.shadowRoot, 'shadow root missing on ' + b.id);
      var sh = b.el.shadowRoot.querySelector('.shot');
      if (sh) {
        // page CSS does not cross the shadow root: if these ever move back out,
        // the scaled frame spills over the neighbouring artboard again
        ok(getComputedStyle(sh).overflow === 'hidden', 'artboard ' + b.id + ': .shot not clipping inside the shadow root');
        var fr = sh.querySelector('.frame');
        ok(fr && getComputedStyle(fr).transformOrigin.indexOf('0px') === 0, 'artboard ' + b.id + ': .frame transform-origin lost inside the shadow root');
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

- The self-check reports PASS; the page stays under 2 MB (the template is ~23 KB; your artboard
  content adds to it).
- The `html-artifact` sweep: no `http`, `src=`, `import`, `localStorage`, `sessionStorage`,
  `eval`, `new Function`, `webgl` — gone or harmless (an artboard's `href="#…"` links are
  harmless: links never navigate in the sandbox).
- Every artboard has at least one numbered region; ids are unique across the page.
- The chrome has theme fallbacks and reads correctly in light and dark (artboards keep their own
  colours; check their edges against `--sb-bg`).
- Tell the user in one line how to use it, and link the artifact as `[Title](artifact:<id>)`.