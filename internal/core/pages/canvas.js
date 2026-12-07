
(function () {
  'use strict';
  var vp = document.getElementById('viewport'), world = document.getElementById('world');
  // A pan moves #pan (a pure translation, which the compositor applies without a new layout of
  // the page's layers), a zoom scales #world inside it.
  var pan = document.createElement('div');
  pan.id = 'pan';
  world.parentNode.insertBefore(pan, world);
  pan.appendChild(world);
  // The chrome after the artboards is found by its place (an app's markup may use these ids too),
  // else as the last element with its id: an artboard that left a tag open moves it elsewhere.
  function chrome(sel, id) {
    var el = document.querySelector(sel), all;
    if (el) return el;
    all = document.querySelectorAll('[id="' + id + '"]');
    return all.length ? all[all.length - 1] : null;
  }
  var marquee = chrome('#viewport > #marquee', 'marquee'), tabs = document.getElementById('tabs'), bar = document.getElementById('bar');
  var pick = document.getElementById('boardPick'), zoomEl = document.getElementById('zoom');
  var fb = chrome('body > #fb', 'fb'), chips = chrome('#fb > #chips', 'chips'), payload = chrome('#fb > #payload', 'payload');
  var boards = [], regionEls = [], selected = [], notes = {}, hosted = false;

  // Every artboard's content moves into its own shadow root, so its CSS can't leak, and
  // sits at its real width in a frame. Styles are layered per root, in order: the app's
  // design (#sb-design, shared by every artboard), the artboard's own <style>, then the
  // canvas's badges. Inside a shadow root :root, html and body match nothing, and
  // @font-face and @property only work at document level: the design is rewritten for
  // that (:root/html -> :host, body -> .sb-body) and those rules are hoisted.
  var BASE_CSS =
    ':host{display:block}*,*::before,*::after{box-sizing:border-box}' +
    '.sb-cap{display:flex;gap:8px;align-items:baseline;margin:0 0 10px;font:600 13px/1.3 var(--sb-font,system-ui,sans-serif);color:var(--sb-strong,#a9b1d6)}' +
    '.sb-cap .w{font:500 11px var(--sb-mono,ui-monospace,monospace);color:var(--sb-muted,#565f89)}' +
    '.sb-frame{container:sb/inline-size;--sb-dark:0;position:relative;overflow:clip;overflow-clip-margin:14px;background:#fff;border-radius:6px;box-shadow:0 0 0 1px rgba(0,0,0,.25),0 10px 30px rgba(0,0,0,.28)}' +
    '.sb-body{position:relative;min-height:100%}' +
    '[data-region]{position:relative}' +
    '[data-region]::after{content:attr(data-region);position:absolute;top:-10px;left:-10px;z-index:9;' +
    'font:600 11px/1 ui-monospace,monospace;padding:4px 6px;border-radius:min(var(--sb-radius,3px),3px);' +
    'background:var(--sb-accent,#7aa2f7);color:var(--sb-on-accent,#10131f);pointer-events:none}' +
    '[data-region].sb-sel{outline:3px solid var(--sb-accent,#7aa2f7);outline-offset:4px}' +
    '[data-region].sb-sel::after{background:var(--sb-bg,#1a1b26);color:var(--sb-accent,#7aa2f7);box-shadow:inset 0 0 0 2px var(--sb-accent,#7aa2f7)}' +
    '[data-region].sb-flash{outline:3px solid var(--sb-accent,#7aa2f7);outline-offset:10px;transition:outline-offset .4s}';
  var hoisted = '';
  function shadowCSS(css) {
    // (comments first: one could hide what follows it from the rewrites, or hold an "@import")
    css = css.replace(/\/\*[\s\S]*?\*\//g, '').replace(/@import[^;{}]*;/g, '')
      .replace(/@font-face\s*\{[^}]*\}/g, function (m) { hoisted += m + '\n'; return ''; })
      .replace(/@property\s+[\w-]+\s*\{[^}]*\}/g, function (m) { hoisted += m + '\n'; return ''; });
    // breakpoints and dark mode follow the artboard, not the window it's shown in
    css = css.replace(/@media([^{;]*)\{/g, function (m, q) {
      var c = q.replace(/\bonly\s+|\bscreen\s+and\s+|^\s*screen\s*$/g, '').trim();
      if (/^\(\s*prefers-color-scheme\s*:\s*dark\s*\)$/i.test(c)) return '@container sb style(--sb-dark: 1) {';
      if (/^\(\s*prefers-color-scheme\s*:\s*light\s*\)$/i.test(c)) return '@container sb style(--sb-dark: 0) {';
      if (c && /^(\(\s*(min-width|max-width|width)\b[^()]*\)|\(\s*[\d.]+(px|rem|em)\s*[<>]=?\s*width[^()]*\)|\s+|and)+$/i.test(c)) return '@container sb ' + c + ' {';
      return m;
    });
    // viewport units, in declarations' values only (never a selector: .min-h-\[100vh\]) and not
    // inside a url()
    css = css.replace(/([{;]\s*)([-\w]+\s*:)([^;{}]*)/g, function (m, pre, prop, val) {
      return pre + prop + val.replace(/(url\([^)]*\))|(-?\d*\.?\d+)(?:d|s|l)?v(h|w)\b/g, function (m2, url, n, a) { return url || 'calc(' + n + ' * var(--sb-v' + a + ') / 100)'; });
    });
    return css.replace(/(^|[,{}\s(])(:root|html|body)(?=[\s,{.:\[#>~+)]|$)/g, function (m, pre, sel) { return pre + (sel === 'body' ? '.sb-body' : ':host'); });
  }
  function sheet(css) {
    try { var sh = new CSSStyleSheet(); sh.replaceSync(css); return sh; } catch (e) { return null; }
  }
  var designEl = document.getElementById('sb-design');
  var designSheet = designEl ? sheet(shadowCSS(designEl.textContent)) : null, baseSheet = sheet(BASE_CSS);
  if (hoisted) { var hs = document.createElement('style'); hs.textContent = hoisted; document.head.appendChild(hs); }
  Array.prototype.forEach.call(document.querySelectorAll('.artboard'), function (ab) {
    var sr = ab.attachShadow({ mode: 'open' });
    var w = Math.max(240, Math.min(3840, parseInt(ab.getAttribute('data-width'), 10) || 1440));
    var own = [];
    Array.prototype.forEach.call(ab.querySelectorAll('style'), function (st) { own.push(st.textContent); st.parentNode.removeChild(st); });
    var ownSheet = own.length ? sheet(shadowCSS(own.join('\n'))) : null;
    sr.adoptedStyleSheets = [designSheet, ownSheet, baseSheet].filter(Boolean);
    var entry = { id: ab.getAttribute('data-artboard'), title: ab.getAttribute('data-title') || ab.getAttribute('data-artboard'), el: ab };
    var cap = document.createElement('div'); cap.className = 'sb-cap';
    var ct = document.createElement('span'); ct.textContent = entry.title;
    var cw = document.createElement('span'); cw.className = 'w'; cw.textContent = w + ' px';
    cap.appendChild(ct); cap.appendChild(cw);
    var frame = document.createElement('div'); frame.className = 'sb-frame'; frame.style.width = w + 'px';
    var h = parseInt(ab.getAttribute('data-height'), 10);
    if (h > 0) frame.style.minHeight = h + 'px';
    frame.style.setProperty('--sb-vw', w + 'px');
    frame.style.setProperty('--sb-vh', (h > 0 ? h : w <= 480 ? 844 : 900) + 'px');
    if ((ab.getAttribute('data-theme') || '').toLowerCase() === 'dark') { frame.style.setProperty('--sb-dark', '1'); frame.style.background = '#0b0d12'; }
    var body = document.createElement('div'); body.className = 'sb-body';
    while (ab.firstChild) body.appendChild(ab.firstChild);
    frame.appendChild(body);
    sr.appendChild(cap); sr.appendChild(frame);
    boards.push(entry);
    Array.prototype.forEach.call(sr.querySelectorAll('[data-region]'), function (r) {
      regionEls.push({ id: r.getAttribute('data-region'), el: r, board: entry.id });
    });
    var t = document.createElement('button');
    t.textContent = entry.id;
    t.title = entry.title;
    t.addEventListener('click', function () { nav(entry.id); });
    tabs.appendChild(t);
  });
  // tabs in letter order (the rows group artboards, so the page's order may differ), and the same
  // list with the titles in the picker that stands in for them when they don't fit
  Array.prototype.slice.call(tabs.children).sort(function (a, b) { return a.textContent < b.textContent ? -1 : 1; })
    .forEach(function (t) { tabs.appendChild(t); });
  function option(value, text) { var o = document.createElement('option'); o.value = value; o.textContent = text; pick.appendChild(o); }
  if (pick) {
    option('', 'All artboards');
    boards.slice().sort(function (a, b) { return a.id < b.id ? -1 : 1; }).forEach(function (b) {
      // (a title usually starts with its letter already: "A · Sign-up")
      var lead = b.title.slice(0, b.id.length + 1);
      option(b.id, lead.toLowerCase() === b.id.toLowerCase() + ' ' || b.title === b.id ? b.title : b.id + ' · ' + b.title);
    });
    // (once the view has moved, choosing the board it was on must go back there: a hidden copy of
    // its option is what's selected when the list opens, so any choice is a change, and the
    // closed picker still reads the board's name)
    var ghost = document.createElement('option');
    ghost.hidden = true; ghost.disabled = true; ghost.value = '\u0001';
    pick.insertBefore(ghost, pick.firstChild);
    pick.addEventListener('pointerdown', function () {
      var o = pick.selectedOptions[0];
      if (!fitted && o && o !== ghost) { ghost.textContent = o.textContent; ghost.selected = true; }
    });
    pick.addEventListener('change', function () { if (pick.selectedOptions[0] !== ghost) { nav(pick.value || 'all'); pick.blur(); } });
  }
  // The bar fits any width: finger-sized on a touch screen, icons only when narrow, and the
  // picker instead of the letters when the letters would overflow.
  function layoutBar() {
    var cl = document.body.classList;
    var touch = false;
    try { touch = window.matchMedia('(pointer: coarse)').matches; } catch (e) {}
    cl.toggle('touch', touch);
    cl.toggle('narrow', bar.clientWidth < 480);
    cl.remove('picker');
    if (pick && boards.length > 1 && tabs.scrollWidth > tabs.clientWidth + 1) cl.add('picker');
  }

  // View transform. Hit-testing under the scale uses getBoundingClientRect, never offsetLeft.
  // A gesture writes it once a frame (applySoon); everything that reads boxes writes it first
  // (apply). The world is its own compositor layer, drawn again when a zoom settles (sharpen).
  var view = { x: 20, y: 20, k: 1 }, fitMode = 'all', fitted = true, frame = 0, shownK = 0, rasterK = 1, sharpT = 0, zoomText = '';
  function apply() {
    if (frame) { cancelAnimationFrame(frame); frame = 0; }
    pan.style.transform = 'translate(' + view.x + 'px,' + view.y + 'px)';
    if (view.k !== shownK) {
      shownK = view.k;
      world.style.transform = 'scale(' + view.k + ')';
      var z = Math.round(view.k * 100) + '%';
      if (z !== zoomText) { zoomText = z; zoomEl.textContent = z; }
      clearTimeout(sharpT); sharpT = setTimeout(sharpen, 180);
    }
  }
  function applySoon() { if (!frame) frame = requestAnimationFrame(function () { frame = 0; apply(); }); }
  function sharpen() {
    if (ptr || pinch) { sharpT = setTimeout(sharpen, 180); return; }
    if (!booted || view.k === rasterK) return; // (no layers before the boot: see boot)
    rasterK = view.k;
    // (both hints off for a frame: while either stays, the old raster scale stays with it)
    pan.classList.remove('layer'); world.classList.remove('layer');
    requestAnimationFrame(function () { requestAnimationFrame(function () { pan.classList.add('layer'); world.classList.add('layer'); }); });
  }
  function clampK(k) { return Math.max(0.1, Math.min(4, k)); }
  function zoomAt(px, py, f, soon) {
    fitted = false;
    var k2 = clampK(view.k * f);
    view.x = px - (px - view.x) * (k2 / view.k);
    view.y = py - (py - view.y) * (k2 / view.k);
    view.k = k2;
    if (soon) applySoon(); else apply();
  }
  // the whole width, from the top: rows read at a size you can read, the rest a scroll away
  // (fitting everything in at once shrank a page of four artboards to a seventh)
  function fitAll() {
    var r = vp.getBoundingClientRect(), w = world.scrollWidth, h = world.scrollHeight;
    if (!w || !h || r.width < 40 || r.height < 40) return; // (no box yet: the size watch fits it later)
    view.k = clampK(Math.min((r.width - 40) / w, 1));
    // (wider than the screen even at the smallest zoom: from the left, where every row starts)
    view.x = w * view.k <= r.width - 20 ? (r.width - w * view.k) / 2 : 16;
    view.y = h * view.k <= r.height - 20 ? (r.height - h * view.k) / 2 : 16;
    apply();
  }
  function fitBoard(id) {
    var b = boards.filter(function (x) { return x.id.toLowerCase() === String(id).toLowerCase(); })[0];
    if (!b) { nav('all'); return; }
    apply();
    var r = vp.getBoundingClientRect(), br = b.el.getBoundingClientRect();
    if (r.width < 40 || r.height < 40) return;
    var tall = r.height > r.width * 1.2;
    var wx = (br.left - r.left - view.x) / view.k, wy = (br.top - r.top - view.y) / view.k;
    var ww = br.width / view.k, wh = br.height / view.k;
    // (a tall screen reads the board from the top, by its width; others see all of it)
    view.k = clampK(Math.min((r.width - 40) / ww, tall ? Infinity : (r.height - 40) / wh, 1.5));
    view.x = (r.width - ww * view.k) / 2 - wx * view.k;
    // centred; on a tall screen (a phone) from the top, under the bar, not afloat mid-screen
    view.y = (tall ? 16 : (r.height - wh * view.k) / 2) - wy * view.k;
    apply();
  }
  function nav(id) {
    fitMode = !id || id === 'all' ? 'all' : id;
    fitted = true;
    if (fitMode === 'all') fitAll(); else fitBoard(id);
    try { history.replaceState(null, '', fitMode === 'all' ? '#' : '#' + id); } catch (e) {}
    Array.prototype.forEach.call(tabs.children, function (b) { b.setAttribute('aria-pressed', String(b.textContent.toLowerCase() === String(id).toLowerCase())); });
    if (pick) {
      var on = fitMode === 'all' ? null : boards.filter(function (b) { return b.id.toLowerCase() === String(id).toLowerCase(); })[0];
      pick.value = on ? on.id : '';
    }
  }
  function findRegion(rid) {
    for (var i = 0; i < regionEls.length; i++) if (regionEls[i].id === rid) return regionEls[i];
    return null;
  }
  function jumpToRegion(rid) {
    var reg = findRegion(rid);
    if (!reg) return false;
    apply();
    fitted = false;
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
    hosted: function () { hosted = true; document.body.classList.add('hosted'); fb.classList.remove('open'); layoutBar(); return true; },
    focus: function (id) { return jumpToRegion(String(id)); },
    deselect: function (id) { var r = findRegion(String(id)); if (r) { setSelected(r, false); renderFeedback(); } },
    select: function (ids) { (ids || []).forEach(function (id) { var r = findRegion(String(id)); if (r) setSelected(r, true); }); renderFeedback(); },
    clear: function () { selected.slice().forEach(function (id) { setSelected(findRegion(id), false); }); notes = {}; renderFeedback(); }
  };

  // Pointer input: drag pans, two fingers pinch-zoom, a click toggles a region, Shift+drag
  // box-selects; the wheel scrolls (Shift+wheel sideways), Ctrl+wheel and a trackpad pinch
  // (which arrives as Ctrl+wheel) zoom, as in design tools.
  var ptr = null, pinch = null, pts = {};
  vp.addEventListener('wheel', function (e) {
    e.preventDefault();
    var r = vp.getBoundingClientRect();
    var unit = e.deltaMode === 1 ? 16 : e.deltaMode === 2 ? r.height : 1;
    if (e.ctrlKey || e.metaKey) { zoomAt(e.clientX - r.left, e.clientY - r.top, Math.exp(-e.deltaY * unit * 0.01), true); return; }
    var dx = e.deltaX * unit, dy = e.deltaY * unit;
    if (e.shiftKey && !dx) { dx = dy; dy = 0; }
    fitted = false;
    // (scrolling stops with the rows' edge in sight: it never loses the page)
    var w = world.scrollWidth * view.k, h = world.scrollHeight * view.k;
    view.x = Math.min(Math.max(view.x - dx, Math.min(16, r.width - w - 16)), Math.max(16, r.width - w - 16));
    view.y = Math.min(Math.max(view.y - dy, Math.min(16, r.height - h - 16)), Math.max(16, r.height - h - 16));
    applySoon();
  }, { passive: false });
  function startPinch() {
    var ids = Object.keys(pts), a = pts[ids[0]], b = pts[ids[1]], r = vp.getBoundingClientRect();
    var mx = (a.x + b.x) / 2 - r.left, my = (a.y + b.y) / 2 - r.top;
    pinch = { d0: Math.max(1, Math.hypot(a.x - b.x, a.y - b.y)), k0: view.k, wx: (mx - view.x) / view.k, wy: (my - view.y) / view.k, left: r.left, top: r.top };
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
      var a = pts[ids[0]], b = pts[ids[1]];
      var k2 = clampK(pinch.k0 * Math.max(1, Math.hypot(a.x - b.x, a.y - b.y)) / pinch.d0);
      view.k = k2;
      fitted = false;
      view.x = (a.x + b.x) / 2 - pinch.left - pinch.wx * k2;
      view.y = (a.y + b.y) / 2 - pinch.top - pinch.wy * k2;
      applySoon();
      return;
    }
    if (!ptr || e.pointerId !== ptr.id) return;
    var dx = e.clientX - ptr.x0, dy = e.clientY - ptr.y0;
    if (Math.abs(dx) > 3 || Math.abs(dy) > 3) ptr.moved = true;
    if (ptr.box && ptr.moved) { sizeMarquee(ptr.x0, ptr.y0, e.clientX, e.clientY); return; }
    if (!ptr.region || ptr.moved) { if (!ptr.panning) { ptr.panning = true; fitted = false; vp.classList.add('panning'); } view.x = ptr.x + dx; view.y = ptr.y + dy; applySoon(); }
  });
  vp.addEventListener('pointerup', function (e) {
    delete pts[e.pointerId];
    if (pinch) { if (Object.keys(pts).length < 2) { pinch = null; if (missed) refit(); } return; }
    if (!ptr || e.pointerId !== ptr.id) return;
    marquee.style.display = 'none';
    if (frame) apply();
    var picked = (ptr.box && ptr.moved) || (!ptr.moved && ptr.region);
    if (ptr.box && ptr.moved) {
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
    if (picked) renderFeedback(); // (a pan picks nothing: nothing to tell the app)
    if (missed) refit();
  });
  vp.addEventListener('pointercancel', function (e) {
    delete pts[e.pointerId];
    if (Object.keys(pts).length < 2) pinch = null;
    ptr = null; marquee.style.display = 'none'; vp.classList.remove('panning');
    if (missed && !pinch) refit(); // (Android cancels a touch on rotation: the new size still fits)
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

  // boot: #a, #b … opens that artboard; a narrow screen opens on the first one. A page without a
  // box yet (an app sizes it later) makes that choice once it has one.
  renderFeedback();
  layoutBar();
  apply();
  var booted = false, sized = '', missed = false;
  function boot() {
    var r = vp.getBoundingClientRect();
    if (r.width < 40 || r.height < 40) return;
    booted = true;
    var h = (location.hash || '').replace('#', '');
    if (h) nav(h);
    else if (boards.length && r.width < 640) nav(boards[0].id);
    else nav('all');
    // the layers from here, first drawn at the scale they open at (not before a late fit)
    rasterK = view.k;
    pan.classList.add('layer');
    world.classList.add('layer');
    sized = bodySize();
  }
  boot();
  // A new size fits again, unless the user has moved the view since. The viewport's own size is
  // watched, not only the window's: an app can give the page its height after it booted (the
  // Android WebView lays a page out against a zero-height box first) without any resize event.
  // The page's box is watched (the body: the feedback panel opening under the viewport is no new
  // size), and a size met mid-gesture is fitted when the gesture ends.
  function bodySize() { var r = document.body.getBoundingClientRect(); return Math.round(r.width) + 'x' + Math.round(r.height); }
  function refit() {
    layoutBar();
    if (!booted) { boot(); return; }
    var now = bodySize();
    if (now === sized) return;
    if (ptr || pinch) { missed = true; return; }
    missed = false;
    sized = now;
    if (fitted) { if (fitMode === 'all') fitAll(); else fitBoard(fitMode); }
  }
  window.addEventListener('resize', refit);
  if (window.ResizeObserver) new ResizeObserver(function () { requestAnimationFrame(refit); }).observe(document.body);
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
      ok(!!b.el.shadowRoot.querySelector('.sb-frame [data-region]'), 'artboard ' + b.id + ' has no region');
      var text = (b.el.shadowRoot.adoptedStyleSheets || []).map(function (x) { try { return [].map.call(x.cssRules, function (r) { return r.cssText; }).join(''); } catch (e) { return ''; } }).join('');
      ok(!/position:\s*fixed/.test(text.replace(/\.sb-[\w-]+\{[^}]*\}/g, '')), 'position:fixed inside artboard ' + b.id);
    });
    var total = document.documentElement.outerHTML.length;
    boards.forEach(function (b) { total += b.el.shadowRoot ? b.el.shadowRoot.innerHTML.length : 0; });
    ok(total < 2 * 1024 * 1024, 'over the 2 MB artifact cap');
    return fails;
  };
  var f = window.__sbCheck();
  chrome('body > #check', 'check').textContent = f.length ? 'FAIL: ' + f.join('; ') : 'PASS';
})();
