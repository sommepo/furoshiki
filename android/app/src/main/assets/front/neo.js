/* SPDX-FileCopyrightText: Furoshiki contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Neo library layouts (Shelf Neo, Stage Neo, Flow Neo) and jump-from-position 360-degree
 * 3D hero transition for Furoshiki Android (single-screen phone/fold and dual-screen AYN Thor). */

(() => {
  'use strict';

  const LAYOUTS = [
    {key: 'default', label: 'Default'},
    {key: 'shelf-neo', label: 'Shelf Neo'},
    {key: 'stage-neo', label: 'Stage Neo'},
    {key: 'flow-neo', label: 'Flow Neo'},
  ];

  const CASE_METRICS = {
    ps2: {hs: 1.00, plastic: '#141a26'},
    switch: {hs: 0.86, plastic: '#911616'},
    swi: {hs: 0.86, plastic: '#911616'},
    eden: {hs: 0.86, plastic: '#911616'},
    psp: {hs: 0.92, plastic: '#222a38'},
    ps1: {hs: 0.72, plastic: '#1c1e24'},
    dc: {hs: 0.74, plastic: '#242c3a'},
    dreamcast: {hs: 0.74, plastic: '#242c3a'},
    '3ds': {hs: 0.73, plastic: '#c8ced8'},
    ds: {hs: 0.74, plastic: '#282c34'},
    nds: {hs: 0.74, plastic: '#282c34'},
    psvita: {hs: 0.80, plastic: '#183a80'},
    vita: {hs: 0.80, plastic: '#183a80'},
  };

  // Monotonic cubic-bezier(0.16, 1.0, 0.3, 1.0) easing (no overshoot or springing).
  function neoEase(x) {
    if (reduceMotion()) return 1; // at once where it goes
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    let t = x;
    for (let i = 0; i < 5; i++) {
      const m = 1 - t;
      const bx = 3 * m * m * t * 0.16 + 3 * m * t * t * 0.30 + t * t * t;
      const db = 3 * m * m * 0.16 + 6 * m * t * 0.14 + 3 * t * t * 0.70;
      if (Math.abs(db) < 1e-6) break;
      t = Math.max(0, Math.min(1, t - (bx - x) / db));
    }
    const m = 1 - t;
    return 3 * m * m * t + 3 * m * t * t + t * t * t;
  }

  function consoleKeyOf(row) {
    return (row?.game?.console || 'other').toLowerCase();
  }

  function metricsOf(row) {
    return CASE_METRICS[consoleKeyOf(row)] || {hs: 0.90, plastic: '#1a2234'};
  }

  /** The game that is held in play behind the page. */
  function isHeld(row) {
    return typeof state !== 'undefined' && !!state.playing && state.playing.path === row.game.path;
  }

  function readLayout() {
    try {
      const saved = localStorage.getItem('library_layout');
      if (LAYOUTS.some(one => one.key === saved)) return saved;
    } catch (e) { /* storage unavailable */ }
    return 'shelf-neo';
  }

  function saveLayout(key) {
    try { localStorage.setItem('library_layout', key); } catch (e) { /* session only */ }
  }

  let lightGround = null;
  function isLightGround() {
    if (lightGround !== null) return lightGround;
    return (lightGround = readLightGround());
  }

  function readLightGround() {
    const hex = (getComputedStyle(document.documentElement).getPropertyValue('--ground') || '').trim();
    const m = hex.match(/^#([0-9a-f]{6})$/i);
    if (!m) return false;
    const n = parseInt(m[1], 16);
    const lum = (0.299 * ((n >> 16) & 255) + 0.587 * ((n >> 8) & 255) + 0.114 * (n & 255)) / 255;
    return lum > 0.56;
  }

  function isDual() {
    return document.body.classList.contains('two');
  }

  function isTall() {
    return document.body.classList.contains('tall');
  }

  const N = {
    layout: readLayout(),
    mounted: false,
    rafId: 0,
    lastMs: 0,
    pageKey: '',
    rowsSig: '',
    rows: [],
    // Shelf Neo state (active = -1 until user input on this shelf)
    active: -1,
    shelfItems: [],
    camX: 0,
    camTo: 0,
    dwellIdx: -1,
    dwellMs: 0,
    popVis: false,
    popAlpha: 0,
    popPhase: 0,
    // Stage Neo state
    stageIdx: 0,
    stageRows: [],
    scrollTimer: 0,
    // Flow Neo state
    flowIdx: 0,
    flowStep: 0,
    flowPos: 0,
    flowFrom: 0,
    flowStart: 0,
    flowCards: [],
    breathe: 0,
    // Full-screen 360-degree jump-from-position hero state
    fsOpen: false,
    fsIdx: -1,
    // The game page's button in the controller's hand: an index into heroKeys().
    fsFocus: 0,
    fsP: 0,
    fsFrom: 0,
    fsTarget: 0,
    fsStart: 0,
    fsOpening: true,
    fsBreathe: 0,
    fsTiltX: 0,
    fsTiltY: 0,
    fsDrag: null,
    flyFromX: 0,
    flyFromY: 0,
    flyFromScale: 0.72,
    flyFromYaw: -20,
    flyEl: null,
    // Cached DOM nodes
    root: null,
    conhead: null,
    hostEl: null,
    popupEl: null,
    overlayEl: null,
    heroStageEl: null,
    heroBoxEl: null,
    heroReflBoxEl: null,
    heroReflInnerEl: null,
    heroTicksEl: null,
  };

  function ensureDom() {
    if (N.mounted) return;
    N.mounted = true;

    const main = document.getElementById('main');
    if (!main) return;

    const root = document.createElement('div');
    root.id = 'neo-root';
    root.innerHTML = `
      <div class="neo-conhead" id="neo-conhead"></div>
      <div class="neo-stage-host" id="neo-stage-host"></div>
      <div class="neo-popup" id="neo-popup" role="button" aria-label="Open game details"></div>
    `;
    main.appendChild(root);

    const overlay = document.createElement('div');
    overlay.id = 'neo-hero-overlay';
    overlay.innerHTML = `
      <div id="neo-hero-bg"></div>
      <div id="neo-hero-stage">
        <div class="neo-hero-refl-clip" id="neo-hero-refl-clip">
          <div class="neo-hero-refl-inner" id="neo-hero-refl-inner">
            <div id="neo-hero-refl-box" style="width:100%;height:100%;position:relative;transform-style:preserve-3d;">
              <div class="neo-hero-spine"><img id="nhr-spine" alt=""></div>
              <div class="neo-hero-edge-r"></div>
              <div class="neo-hero-face neo-hero-back">FUROSHIKI</div>
              <div class="neo-hero-face neo-hero-front"><img id="nhr-cover" alt=""></div>
            </div>
          </div>
        </div>
        <div id="neo-hero-box">
          <div class="neo-hero-spine"><img id="nh-spine" alt=""></div>
          <div class="neo-hero-edge-r"></div>
          <div class="neo-hero-face neo-hero-back">FUROSHIKI</div>
          <div class="neo-hero-face neo-hero-front"><img id="nh-cover" alt=""><div class="neo-cover-fallback" id="nh-fallback" style="display:none;"></div></div>
        </div>
        <div class="neo-ticks" id="neo-hero-ticks"><i></i><i></i><i></i><i></i></div>
        <button type="button" class="boxart-on-box" id="neo-hero-findart" hidden>Find box art</button>
      </div>
      <div id="neo-hero-side">
        <div class="neo-hero-head">
          <span id="neo-hero-id"></span>
        </div>
        <div id="neo-hero-title"></div>
        <div id="neo-hero-jp"></div>
        <div id="neo-hero-jiten"></div>
        <div class="neo-hero-bar"><i id="neo-hero-bar-fill"></i></div>
        <div id="neo-hero-stats"></div>
        <div class="neo-hero-actions">
          <button type="button" class="neo-btn-primary" id="neo-hero-play">Start</button>
          <button type="button" class="neo-btn-sec" id="neo-hero-log" hidden>Backlog</button>
          <button type="button" class="neo-btn-sec" id="neo-hero-settings" hidden>Game settings</button>
        </div>
        <div id="neo-hero-summary" hidden></div>
        <div id="neo-hero-credit" hidden>Wikipedia · CC BY-SA 4.0</div>
        <button type="button" class="neo-hero-more" id="neo-hero-more" hidden>More</button>
        <button type="button" class="neo-hero-back-btn" id="neo-hero-back">‹ Library</button>
      </div>
    `;
    document.body.appendChild(overlay);

    N.root = root;
    N.conhead = document.getElementById('neo-conhead');
    N.hostEl = document.getElementById('neo-stage-host');
    N.popupEl = document.getElementById('neo-popup');
    N.overlayEl = overlay;
    N.heroStageEl = document.getElementById('neo-hero-stage');
    N.heroBoxEl = document.getElementById('neo-hero-box');
    N.heroReflBoxEl = document.getElementById('neo-hero-refl-box');
    N.heroReflInnerEl = document.getElementById('neo-hero-refl-inner');
    N.heroTicksEl = document.getElementById('neo-hero-ticks');

    N.popupEl.addEventListener('click', () => {
      if (N.active >= 0 && !N.fsOpen) openHero(N.active);
    });
    document.getElementById('neo-hero-back').addEventListener('click', () => closeHero());
    document.getElementById('neo-hero-more').addEventListener('click', () => setSummaryWhole(!summaryWhole()));
    if (typeof ResizeObserver === 'function') new ResizeObserver(measureMore).observe(document.getElementById('neo-hero-summary'));
    document.getElementById('neo-hero-play').addEventListener('click', () => {
      const row = N.rows[N.fsIdx];
      if (row?.act) row.act();
    });
    document.getElementById('neo-hero-log').addEventListener('click', () => {
      const row = N.rows[N.fsIdx];
      if (row?.game && typeof host !== 'undefined') host.openLog?.(row.game.id);
    });
    document.getElementById('neo-hero-settings').addEventListener('click', () => {
      const row = N.rows[N.fsIdx];
      if (row?.alsoAct) row.alsoAct();
    });
    overlay.addEventListener('click', e => {
      if (e.target === overlay) closeHero();
    });

    // Interactive touch drag & pointer tilt on the 3D hero box.
    N.heroStageEl.addEventListener('pointerdown', e => {
      N.fsDrag = {x: e.clientX, y: e.clientY, tx: N.fsTiltX, ty: N.fsTiltY};
    });
    // A tap on the box (not a drag that turns it): its box art window.
    N.heroStageEl.addEventListener('pointerup', e => {
      const drag = N.fsDrag;
      if (e.target.id === 'neo-hero-findart') return; // its own click opens it
      if (N.fsOpen && drag && Math.hypot(e.clientX - drag.x, e.clientY - drag.y) < 10) openArt(N.rows[N.fsIdx]);
    });
    document.getElementById('neo-hero-findart').addEventListener('click', () => openArt(N.rows[N.fsIdx]));
    window.addEventListener('pointermove', e => {
      if (!N.fsOpen) return;
      if (N.fsDrag) {
        N.fsTiltX = Math.max(-28, Math.min(28, N.fsDrag.tx + (e.clientX - N.fsDrag.x) * 0.28));
        N.fsTiltY = Math.max(-14, Math.min(14, N.fsDrag.ty - (e.clientY - N.fsDrag.y) * 0.22));
      } else if (e.pointerType === 'mouse') {
        const r = N.heroStageEl.getBoundingClientRect();
        if (r.width && e.clientX >= r.left - 40 && e.clientX <= r.right + 40 && e.clientY >= r.top - 40 && e.clientY <= r.bottom + 40) {
          N.fsTiltX = ((e.clientX - (r.left + r.width / 2)) / (r.width * 0.6)) * 13;
          N.fsTiltY = (((r.top + r.height / 2) - e.clientY) / (r.height * 0.6)) * 7;
        } else {
          N.fsTiltX *= 0.85;
          N.fsTiltY *= 0.85;
        }
      }
    });
    window.addEventListener('pointerup', () => { N.fsDrag = null; });
  }

  /** The box art window for a row's game (boxart.js). */
  function openArt(row) {
    if (typeof takesBoxArt !== 'function' || !takesBoxArt(row?.game) || !window.BoxArt) return;
    BoxArt.open(boxArtGame(row.game));
  }

  function isNeoActiveNow() {
    if (typeof LOWER !== 'undefined' && LOWER) return false;
    if (N.layout === 'default') return false;
    const cur = typeof page === 'function' ? page() : null;
    if (!cur || !cur.shelf || !cur.rows || !cur.rows.some(r => r.game)) return false;
    return true;
  }

  function syncSelectionToHost(idx) {
    const cur = typeof page === 'function' ? page() : null;
    const row = N.rows[idx];
    if (!cur || !row) return;
    if (typeof state !== 'undefined') {
      state.chosen[cur.key] = row.id;
      if (row.game) state.lastGame = row.game;
    }
    if (typeof drawCard === 'function') drawCard();
    if (typeof mirror === 'function') mirror();
  }

  // ---- The game page's buttons, for a controller ----

  /** The game page's buttons as they stand, in order: 'go', then 'backlog' and 'also' when shown. */
  function heroKeys() {
    const row = N.rows[N.fsIdx];
    const keys = ['go'];
    if (!document.getElementById('neo-hero-log')?.hidden) keys.push('backlog');
    if (row?.alsoAct) keys.push('also');
    if (!document.getElementById('neo-hero-more')?.hidden) keys.push('more');
    return keys;
  }

  /** Marks the button in hand, here and on the second display (Lower.page). */
  function showHeroFocus() {
    const keys = heroKeys();
    N.fsFocus = Math.max(0, Math.min(keys.length - 1, N.fsFocus));
    const ids = {go: 'neo-hero-play', backlog: 'neo-hero-log', also: 'neo-hero-settings', more: 'neo-hero-more'};
    for (const [key, id] of Object.entries(ids)) {
      document.getElementById(id)?.classList.toggle('pad-focus', N.fsOpen && keys[N.fsFocus] === key);
    }
    if (typeof mirror === 'function') mirror();
  }

  function pressHero() {
    const row = N.rows[N.fsIdx];
    const key = heroKeys()[N.fsFocus];
    if (key === 'backlog') { if (row?.game) host.openLog?.(row.game.id); }
    else if (key === 'more') setSummaryWhole(!summaryWhole());
    else if (key === 'also') row?.alsoAct?.();
    else row?.act?.();
  }

  // The game's summary is cut at a few lines; More shows it whole, scrolled in its own box, and
  // Less (or B) puts it back.
  function summaryWhole() {
    return !!document.getElementById('neo-hero-summary')?.classList.contains('whole');
  }
  function setSummaryWhole(on) {
    const sumEl = document.getElementById('neo-hero-summary');
    const more = document.getElementById('neo-hero-more');
    if (!sumEl || !more) return;
    sumEl.classList.toggle('whole', on);
    sumEl.scrollTop = 0;
    more.textContent = on ? 'Less' : 'More';
  }
  /**
   * More only where the summary does not fit in its lines. Measured once laid out, and again
   * whenever its box changes size (the game page is filled before it is shown).
   */
  function measureMore() {
    const sumEl = document.getElementById('neo-hero-summary');
    const more = document.getElementById('neo-hero-more');
    if (!sumEl || !more || summaryWhole()) return;
    const cut = !sumEl.hidden && sumEl.scrollHeight > sumEl.clientHeight + 1;
    if (more.hidden === cut) {
      more.hidden = !cut;
      showHeroFocus();
    }
  }
  function offerMore() {
    setSummaryWhole(false);
    const more = document.getElementById('neo-hero-more');
    if (more) more.hidden = true;
    requestAnimationFrame(measureMore);
  }

  function escHtml(s) {
    return String(s ?? '').replace(/[&<>"']/g, c => ({'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'}[c]));
  }

  function buildConhead() {
    if (!N.conhead || typeof state === 'undefined' || typeof inLibrary !== 'function') return;
    const shelves = state.pages.map((p, i) => ({tab: p.tab, index: i, count: p.rows.filter(r => r.game && !r.game.missing).length})).filter(s => inLibrary(state.pages[s.index]));
    const at = shelves.findIndex(s => s.index === state.page);
    if (at < 0) { N.conhead.innerHTML = ''; return; }
    const prev = shelves[(at - 1 + shelves.length) % shelves.length];
    const next = shelves[(at + 1) % shelves.length];
    const cur = shelves[at];
    N.conhead.innerHTML = `
      <button type="button" class="neo-conhead-side" id="neo-ch-prev">${shelves.length > 1 ? '<span class="neo-key">L2</span>‹ ' + escHtml(prev.tab) : ''}</button>
      <div class="neo-conhead-cur">${escHtml(cur.tab)}<small>${cur.count}</small></div>
      <button type="button" class="neo-conhead-side" id="neo-ch-next">${shelves.length > 1 ? escHtml(next.tab) + ' ›<span class="neo-key">R2</span>' : ''}</button>
    `;
    const pBtn = document.getElementById('neo-ch-prev');
    const nBtn = document.getElementById('neo-ch-next');
    if (pBtn && shelves.length > 1) pBtn.onclick = () => goTo(prev.index);
    if (nBtn && shelves.length > 1) nBtn.onclick = () => goTo(next.index);
  }

  function spineImgUrl(row) {
    return row?.spine ? pictureSource(row.spine) : '';
  }

  function coverImgUrl(row) {
    return row?.cover ? pictureSource(row.cover) : '';
  }

  function statsSummaryOf(row) {
    const game = row?.game;
    if (!game) return {pct: -1, readText: '', jitenText: '', jitenColor: '', jpSub: '', hoursText: ''};
    const tr = typeof trackedOf === 'function' ? trackedOf(game) : null;
    const rec = typeof recordOf === 'function' ? recordOf(game) : null;
    const read = tr ? tr.read : (game.chars || 0);
    const total = tr && tr.total > 0 ? tr.total : 0;
    const pct = total > 0 ? Math.max(0, Math.min(100, Math.round(100 * read / total))) : -1;
    const ms = tr && tr.hours > 0 ? tr.hours * 3.6e6 : (game.activeMs || 0);
    const hoursText = typeof playTime === 'function' ? playTime(ms) : '';
    const readText = read > 0 ? `${read.toLocaleString('en-US')} ch` : 'Not started';
    const known = typeof jitenOf === 'function' ? jitenOf(game) : null;
    let jitenText = '', jitenColor = '';
    if (known && !known.none && typeof jitenBadge === 'function' && typeof jitenBand === 'function') {
      jitenText = `Jiten ${jitenBadge(known.difficulty)}/5`;
      jitenColor = jitenBand(known.difficulty)[1];
    }
    const jpSub = rec?.title && rec.title !== row.title ? rec.title : '';
    // Its storage is away: said in place of what was read, as it cannot be started.
    if (game.unavailable) return {pct: -1, readText: UNAVAILABLE, jitenText, jitenColor, jpSub, hoursText: ''};
    if (game.missing) return {pct: -1, readText: NOT_IN_LIBRARY, jitenText, jitenColor, jpSub, hoursText: ''};
    return {pct, readText, jitenText, jitenColor, jpSub, hoursText};
  }

  /**
   * Everything a game's page says of it, for each place that shows one: the full page here, the panel
   * beside a short shelf, and the second display's card (hand.js).
   */
  function factsOf(row) {
    const st = statsSummaryOf(row), game = row.game;
    const gid = typeof shownId === 'function' ? shownId(game) : (game.id || '');
    const sys = typeof tabName === 'function' ? tabName(game.console, game.system) : '';
    const engine = game.engine && game.engine !== game.system ? ' · ' + game.engine : '';
    const started = !!st.readText && st.readText !== 'Not started';
    // The summary of its title record: with Japanese titles first the Japanese one where there is
    // one (Wikipedia's lead, credited as its licence asks).
    const rec = typeof recordOf === 'function' ? recordOf(game) : null;
    const japanese = typeof japaneseTitles === 'function' && japaneseTitles() && !!rec?.summary_ja;
    return {
      ...st, started, sys,
      where: `${sys}${engine}${gid ? ' · ' + gid : ''}`,
      readShort: st.readText.replace(/ ch$/, '') + (st.pct >= 0 ? ` · ${st.pct}%` : ''),
      statsText: started ? `${st.readText}${st.pct >= 0 ? ' (' + st.pct + '%)' : ''}${st.hoursText ? ' · ' + st.hoursText : ''}` : '',
      japanese, summary: (japanese ? rec.summary_ja : rec?.summary) || '',
    };
  }

  /** How the game is read, as front.js draws it on the default rows; with its words when `words`. */
  function readOf(row, words) {
    const read = row.read || 'unset';
    const span = document.createElement('span');
    span.className = 'neo-read ' + read;
    span.append(typeof readMark === 'function' ? readMark(read, 'neo-mark') : document.createElement('i'));
    if (words) span.append(document.createTextNode(READ_BY[read] || ''));
    // Saved and quit: its next start offers that state.
    if (row.game?.state > 0 && typeof stateMark === 'function') {
      span.append(stateMark(row.game, 'neo-mark'));
      if (words) span.append(document.createTextNode('Saved state'));
    }
    if (isHeld(row)) span.append(Object.assign(document.createElement('b'), {className: 'neo-held', textContent: words ? 'Now playing' : ''}));
    return span;
  }

  function renderPopupContent(idx) {
    const row = N.rows[idx];
    if (!row || !N.popupEl) return;
    const st = statsSummaryOf(row);
    const sys = typeof tabName === 'function' ? tabName(row.game.console, row.game.system) : (row.game.console || '');
    const id = typeof shownId === 'function' ? shownId(row.game) : (row.game.id || '');
    const fill = st.pct >= 0 ? st.pct : (row.game.chars > 0 ? Math.min(100, Math.max(8, Math.round(row.game.chars / 2500))) : 0);
    N.popupEl.innerHTML = `
      <div class="neo-popup-top">
        <span>${escHtml(sys)}${id ? ' · ' + escHtml(id) : ''}</span>
        ${st.jitenText ? `<span style="color:${escHtml(st.jitenColor)};">${escHtml(st.jitenText)}</span>` : ''}
      </div>
      <div class="neo-popup-title"></div>
      ${st.jpSub ? '<div class="neo-popup-sub"></div>' : ''}
      <div class="neo-popup-bar"><i style="width:${fill}%;"></i></div>
      <div class="neo-popup-foot">
        <span>${escHtml(st.readText)}${st.hoursText ? ' · ' + escHtml(st.hoursText) : ''}</span>
        <span>${st.pct >= 0 ? st.pct + '%' : 'Tap to open'}</span>
      </div>
    `;
    N.popupEl.querySelector('.neo-popup-title').textContent = row.title;
    N.popupEl.querySelector('.neo-popup-top span').append(readOf(row, false));
    if (st.jpSub) N.popupEl.querySelector('.neo-popup-sub').textContent = st.jpSub;
    N.popH = N.popupEl.offsetHeight || 90;
  }

  // ---- Layout 1: Shelf Neo ----
  const SHELF_ROW = 62;   // below a shelf's spines: its floor and reflection; above: the colour tag
  const SHELF_GAP = 4.5;  // between spines
  const SPINE = 0.095;    // a spine's width for its height
  // How long a chosen game takes to come out and the last one to go back: short, so that a
  // move answers as fast as the press and holding a direction runs along the shelf.
  const PULL_MS = 240;
  const BACK_MS = 280;

  /** Sets a style only when it changes: the frame loop then leaves a resting shelf untouched. */
  function put(el, prop, value) {
    const seen = el._neo || (el._neo = {});
    if (seen[prop] === value) return;
    seen[prop] = value;
    el.style[prop] = value;
  }

  function spineWidth(h) {
    return Math.round(Math.max(12, Math.min(64, h * SPINE)));
  }

  /**
   * The spines' height and how many shelves, so that the games fill the space they have: of the
   * one to three shelves on which every game fits (a pulled-out cover included), the one that
   * fills most of the height, with the tallest spines. When even short spines do not fit, as many shelves as leave spines at least
   * 260 high, which then scroll sideways. Room is kept above for the game's popup.
   */
  function shelfFit(n, W, H, above) {
    // A short screen (a phone on its side) keeps less room above and between shelves; a shelf
    // beside the game's panel keeps only room for the marks over its spines (no popup there).
    const short = !isDual() && innerHeight < 440;
    // With a second display the shelf has the whole of this one: no popup over it, and little room under it.
    const row = short ? 40 : SHELF_ROW;
    const head = above ?? (isDual() ? 28 : short ? 56 : 112);
    const room = Math.max(160, H - head - (isDual() ? 8 : 42));
    const most = 600;
    const width = (h, k) => k * (spineWidth(h) + SHELF_GAP) + h * 0.26;
    let best = null;
    for (let rows = 1; rows <= 3 && rows <= Math.max(1, n); rows++) {
      const per = Math.max(1, Math.ceil(n / rows));
      let h = Math.floor(Math.min(most, room / rows - row));
      while (h >= 150 && width(h, per) > W) h -= 4;
      if (h < 150) continue;
      // The layout that fills most of the height; between two that fill it alike, taller spines.
      const fills = Math.min(1, rows * (h + row) / room);
      if (!best || fills > best.fills + 0.06 || (fills > best.fills - 0.06 && h > best.h * 1.12)) best = {rows, per, h, fills, row, short};
    }
    if (best) return best;
    const rows = Math.max(1, Math.min(3, Math.floor(room / (260 + row))));
    return {rows, per: Math.max(1, Math.ceil(n / rows)), h: Math.max(145, Math.floor(Math.min(most, room / rows - row))), row, short};
  }

  // Shelves built before, by their games and pictures: going back to a page puts its shelf back
  // instead of building every case again (a long frame with many games).
  const shelfCache = new Map();
  const winSize = {w: innerWidth, h: innerHeight};
  addEventListener('resize', () => { winSize.w = innerWidth; winSize.h = innerHeight; });
  const SHELVES_KEPT = 4;

  function buildShelfNeo() {
    // The window's size tells whether a kept shelf still fits (kept from its resize events:
    // reading innerWidth here laid out the page).
    const w = winSize.w, hh = winSize.h;
    const key = N.rowsSig + '|' + (typeof state !== 'undefined' && state.playing?.path || '') + '|' + N.rows.map(r => spineImgUrl(r) + ' ' + coverImgUrl(r) + ' ' + statsSummaryOf(r).jitenColor).join('|');
    const kept = shelfCache.get(key);
    if (kept && kept.w === w && kept.h === hh) {
      shelfCache.delete(key);
      shelfCache.set(key, kept);
      N.hostEl.replaceChildren(kept.vp);
      N.side = kept.side;
      N.shelfPanel = kept.panel;
      N.shelfItems = kept.items;
      N.fit = kept.fit;
      N.hostW = kept.hostW;
      N.hostH = kept.hostH;
      N.camFresh = true;
      N.popVis = false;
      N.popAlpha = 0;
      for (const it of kept.items) {
        it.row = N.rows[it.idx];
        it.pull = it.from = it.to = 0;
        it.start = 0;
      }
      if (N.side || isDual()) pickShelf(shelfChosen());
      return;
    }
    N.hostEl.innerHTML = '';
    N.shelfItems = [];
    N.popVis = false;
    N.popAlpha = 0;

    const root = document.createElement('div');
    root.className = 'neo-shelf-root';
    const vp = document.createElement('div');
    vp.className = 'neo-shelf-vp';
    const track = document.createElement('div');
    track.className = 'neo-shelf-track';
    track.innerHTML = '<div class="neo-floor-line"></div>';
    vp.appendChild(track);
    root.appendChild(vp);
    N.hostEl.appendChild(root);

    // Read once here (a resize builds the shelf again): reading them in the frame loop after its
    // style writes made the page lay itself out on every frame.
    N.hostW = N.hostEl.clientWidth || 640;
    N.hostH = N.hostEl.clientHeight || 340;
    const hostH = Math.max(180, N.hostH);
    let hostW = Math.max(240, N.hostW - 36);
    let fit = shelfFit(N.rows.length, hostW, hostH);
    // Few games: one short row of spines would stand alone in the room. The shelf then takes the
    // left half and the chosen game is shown beside it, as the default layout shows the chosen
    // game above its rows.
    // On a tall screen (a folded phone) the game goes above the shelf instead.
    const rest = fit.per * (spineWidth(fit.h) + SHELF_GAP) + fit.h * 0.26;
    const tall = isTall();
    N.side = !isDual() && !fit.short && fit.rows === 1 && rest < hostW * (tall ? 1 : 0.55);
    N.shelfPanel = null;
    if (N.side) {
      root.classList.add('side');
      root.classList.toggle('tall', tall);
      if (tall) N.hostH = Math.round(N.hostH * 0.58);
      else N.hostW = Math.round(N.hostW / 2);
      hostW = Math.max(240, N.hostW - 36);
      fit = shelfFit(N.rows.length, hostW, Math.max(180, N.hostH), 40);
      N.shelfPanel = buildShelfPanel();
      root.appendChild(N.shelfPanel.el);
    }
    N.fit = fit;
    N.camFresh = true;
    const maxH = fit.h;
    track.style.height = (fit.rows * (maxH + fit.row)) + 'px';
    track.innerHTML = '';
    for (let r = 0; r < fit.rows; r++) {
      const line = document.createElement('div');
      line.className = 'neo-floor-line';
      line.style.bottom = (40 + r * (maxH + fit.row)) + 'px';
      track.appendChild(line);
    }

    N.rows.forEach((row, idx) => {
      const m = metricsOf(row);
      const h = Math.round(maxH * m.hs);
      const sw = spineWidth(h);
      const shelf = Math.floor(idx / fit.per);
      const cw = Math.round(h * 0.71);
      const sUrl = spineImgUrl(row);
      const cUrl = coverImgUrl(row);

      const slot = document.createElement('div');
      slot.className = 'neo-slot' + (row.game.missing ? ' missing' : '') + (isHeld(row) ? ' playing' : '');
      slot.style.width = sw + 'px';
      slot.style.height = h + 'px';
      slot.style.bottom = (42 + (fit.rows - 1 - shelf) * (maxH + fit.row)) + 'px';
      slot.dataset.idx = String(idx);

      const tag = document.createElement('div');
      tag.className = 'neo-num-tag';
      const st = statsSummaryOf(row);
      if (st.jitenColor) {
        tag.innerHTML = `<i style="width:10px;height:2px;background:${st.jitenColor};"></i>`;
      }
      tag.prepend(readOf(row, false));

      const makeFaces = () => {
        const b = document.createElement('div');
        b.className = 'neo-box3d';
        const sp = document.createElement('div');
        sp.className = 'neo-spine-face';
        if (sUrl) {
          const im = document.createElement('img');
          im.src = sUrl;
          im.alt = '';
          im.onerror = () => { sp.innerHTML = ''; const fb = document.createElement('span'); fb.className = 'neo-spine-fallback'; fb.textContent = row.title; sp.appendChild(fb); };
          sp.appendChild(im);
        } else {
          const fb = document.createElement('span');
          fb.className = 'neo-spine-fallback';
          fb.textContent = row.title;
          sp.appendChild(fb);
        }

        const cv = document.createElement('div');
        cv.className = 'neo-cover-face';
        cv.style.width = cw + 'px';
        if (cUrl) {
          const im = document.createElement('img');
          im.src = cUrl;
          im.alt = '';
          im.onload = () => {
            if (im.naturalWidth && im.naturalHeight) {
              const aspect = Math.max(0.56, Math.min(1.12, im.naturalWidth / im.naturalHeight));
              const newCw = Math.round(h * aspect);
              item.cw = newCw;
              item.cv.style.width = newCw + 'px';
              item.rcv.style.width = newCw + 'px';
            }
          };
          im.onerror = () => { cv.innerHTML = ''; const fb = document.createElement('div'); fb.className = 'neo-cover-fallback'; fb.textContent = row.title; cv.appendChild(fb); };
          cv.appendChild(im);
        } else {
          const fb = document.createElement('div');
          fb.className = 'neo-cover-fallback';
          fb.textContent = row.title;
          cv.appendChild(fb);
        }
        b.append(cv, sp);
        return {b, cv};
      };

      const item = {idx, row, shelf, sw, cw, h, slot, box: null, cv: null, rbox: null, rcv: null, pull: 0, from: 0, to: 0, start: 0, dur: 500, lx: 0, lw: sw};
      const mainF = makeFaces();
      const reflF = makeFaces();
      item.box = mainF.b;
      item.cv = mainF.cv;
      item.rbox = reflF.b;
      item.rcv = reflF.cv;

      const rc = document.createElement('div');
      rc.className = 'neo-refl-clip';
      const ri = document.createElement('div');
      ri.className = 'neo-refl-inner';
      ri.style.width = sw + 'px';
      ri.style.height = h + 'px';
      ri.style.top = (-h) + 'px';
      ri.appendChild(reflF.b);
      rc.appendChild(ri);

      slot.append(tag, rc, mainF.b);
      track.appendChild(slot);

      slot.addEventListener('pointerenter', e => {
        if (!N.fsOpen && e.pointerType === 'mouse') pickShelf(idx);
      });
      slot.addEventListener('click', () => {
        if (N.fsOpen) return;
        if (N.active === idx && item.pull > 0.25) openHero(idx, slot);
        else pickShelf(idx);
      });

      N.shelfItems.push(item);
    });

    // The covers are decoded ahead, one at a time in the pauses: decoding a full-size cover the
    // moment its spine first came out held that frame for over 100 ms on a mid-range phone.
    const covers = N.shelfItems.map(it => it.cv.querySelector('img')).filter(Boolean);
    const built = N.shelfItems;
    const warm = () => {
      const im = covers.shift();
      if (!im || N.shelfItems !== built) return;
      (im.decode ? im.decode() : Promise.resolve()).catch(() => {}).then(() => setTimeout(warm, 40));
    };
    setTimeout(warm, 400);
    // The popup is filled once while still hidden, so that its first showing does not also lay out
    // the first Japanese text of the page (loading its font).
    setTimeout(() => { if (N.shelfItems === built && built.length && !N.popVis) renderPopupContent(0); }, 300);
    shelfCache.set(key, {w, h: hh, vp: root, items: built, fit, hostW: N.hostW, hostH: N.hostH, side: N.side, panel: N.shelfPanel});
    // The game shown beside the shelf, or on the second display, is out of the row from the start.
    if (N.side || isDual()) pickShelf(shelfChosen());
    while (shelfCache.size > SHELVES_KEPT) shelfCache.delete(shelfCache.keys().next().value);

    // Touch-scrub smoothly across spines.
    vp.addEventListener('touchmove', e => {
      if (N.fsOpen || e.touches.length !== 1) return;
      const el = document.elementFromPoint(e.touches[0].clientX, e.touches[0].clientY);
      const sl = el && el.closest('.neo-slot');
      if (sl) {
        e.preventDefault();
        pickShelf(parseInt(sl.dataset.idx, 10));
      }
    }, {passive: false});
  }

  function pickShelf(idx) {
    if (idx < 0 || idx >= N.shelfItems.length || N.active === idx) return;
    const now = performance.now();
    if (N.active >= 0 && N.shelfItems[N.active]) {
      const prev = N.shelfItems[N.active];
      prev.from = prev.pull;
      prev.to = 0;
      prev.start = now;
      prev.dur = BACK_MS;
      prev.slot.classList.remove('held');
    }
    N.active = idx;
    const cur = N.shelfItems[idx];
    cur.slot.classList.add('held');
    cur.from = cur.pull;
    cur.to = 1;
    cur.start = now;
    cur.dur = PULL_MS;
    N.dwellIdx = idx;
    N.dwellMs = 0;
    N.popVis = false;
    syncSelectionToHost(idx);
    if (N.side) fillShelfPanel(idx);
  }

  /** The game the shelf opens on: the one chosen last, else the first. */
  function shelfChosen() {
    return typeof chosenIndex === 'function' ? Math.max(0, Math.min(N.rows.length - 1, chosenIndex())) : 0;
  }

  /** The chosen game beside a short shelf: its cover, figures, buttons and summary. */
  function buildShelfPanel() {
    const el = document.createElement('section');
    el.className = 'neo-shelf-panel';
    el.innerHTML = `
      <div class="neo-shelf-panel-top">
        <button type="button" class="neo-shelf-panel-cover" aria-label="Open game details"><img alt=""><div class="neo-cover-fallback"></div></button>
        <div class="neo-shelf-panel-head">
          <div class="neo-hero-head"><span class="neo-shelf-panel-id"></span></div>
          <div class="neo-shelf-panel-title"></div>
          <div class="neo-shelf-panel-jiten"></div>
          <div class="neo-shelf-panel-stats"></div>
        </div>
      </div>
      <div class="neo-hero-bar"><i></i></div>
      <div class="neo-hero-actions">
        <button type="button" class="neo-btn-primary neo-shelf-panel-go">Start</button>
        <button type="button" class="neo-btn-sec neo-shelf-panel-also" hidden>Game settings</button>
      </div>
      <div class="neo-shelf-panel-summary" hidden></div>
      <div class="neo-shelf-panel-credit" hidden>Wikipedia · CC BY-SA 4.0</div>`;
    const q = sel => el.querySelector(sel);
    const panel = {el, idx: -1, img: q('img'), fallback: q('.neo-cover-fallback'), id: q('.neo-shelf-panel-id'),
      title: q('.neo-shelf-panel-title'), jiten: q('.neo-shelf-panel-jiten'), stats: q('.neo-shelf-panel-stats'),
      bar: q('.neo-hero-bar > i'), go: q('.neo-shelf-panel-go'), also: q('.neo-shelf-panel-also'),
      summary: q('.neo-shelf-panel-summary'), credit: q('.neo-shelf-panel-credit')};
    q('.neo-shelf-panel-cover').addEventListener('click', () => { if (panel.idx >= 0 && !N.fsOpen) openHero(panel.idx, q('.neo-shelf-panel-cover')); });
    panel.go.addEventListener('click', () => { const row = N.rows[panel.idx]; if (row?.act) row.act(); });
    panel.also.addEventListener('click', () => { const row = N.rows[panel.idx]; if (row?.alsoAct) row.alsoAct(); });
    return panel;
  }

  function fillShelfPanel(idx) {
    const p = N.shelfPanel;
    const row = N.rows[idx];
    if (!p || !row) return;
    p.idx = idx;
    const cUrl = coverImgUrl(row);
    p.img.style.display = cUrl ? 'block' : 'none';
    if (cUrl && p.img.getAttribute('src') !== cUrl) p.img.src = cUrl;
    p.fallback.style.display = cUrl ? 'none' : 'flex';
    p.fallback.textContent = row.title;
    const st = factsOf(row);
    p.id.textContent = st.where;
    p.id.append(readOf(row, true));
    p.title.textContent = row.title;
    p.jiten.textContent = st.jitenText || '';
    p.jiten.style.color = st.jitenColor || '';
    p.jiten.hidden = !st.jitenText;
    p.el.classList.toggle('missing', !!row.game.missing);
    p.stats.textContent = st.statsText;
    p.stats.hidden = !st.started;
    p.bar.style.width = (st.pct >= 0 ? st.pct : 0) + '%';
    p.go.textContent = row.go || 'Start';
    p.also.hidden = !row.alsoAct;
    p.also.textContent = row.also || 'Game settings';
    const {summary, japanese} = st;
    p.summary.textContent = summary;
    p.summary.lang = japanese ? 'ja' : '';
    p.summary.hidden = !summary;
    p.credit.hidden = !(summary && japanese);
  }

  // ---- Layout 2: Stage Neo (quiet auto-hiding theme-matched scrollbar + breathing 3D hero) ----
  function buildStageNeo() {
    N.hostEl.innerHTML = '';
    N.stageRows = [];
    const chosen = typeof chosenIndex === 'function' ? Math.max(0, Math.min(N.rows.length - 1, chosenIndex())) : 0;
    N.stageIdx = chosen;

    const grid = document.createElement('div');
    grid.className = 'neo-stage-grid';

    const listWrap = document.createElement('div');
    listWrap.className = 'neo-stage-list-wrap';
    const scroller = document.createElement('div');
    scroller.className = 'neo-stage-scroll';
    const quietTrack = document.createElement('div');
    quietTrack.className = 'neo-quiet-track';
    const quietThumb = document.createElement('div');
    quietThumb.className = 'neo-quiet-thumb';
    quietTrack.appendChild(quietThumb);
    listWrap.append(scroller, quietTrack);

    const heroCol = document.createElement('div');
    heroCol.className = 'neo-stage-hero-col';

    const updateQuietThumb = () => {
      const sh = scroller.scrollHeight;
      const ch = scroller.clientHeight;
      if (sh <= ch + 2) {
        quietTrack.classList.remove('scrolling');
        return;
      }
      const trackH = quietTrack.clientHeight || Math.max(40, ch - 12);
      const thumbH = Math.max(24, Math.round((ch / sh) * trackH));
      const maxTop = Math.max(1, trackH - thumbH);
      const ratio = scroller.scrollTop / Math.max(1, sh - ch);
      quietThumb.style.height = thumbH + 'px';
      quietThumb.style.transform = `translate3d(0, ${Math.round(ratio * maxTop)}px, 0)`;
      quietTrack.classList.add('scrolling');
      clearTimeout(N.scrollTimer);
      N.scrollTimer = setTimeout(() => quietTrack.classList.remove('scrolling'), 650);
    };
    scroller.addEventListener('scroll', updateQuietThumb, {passive: true});

    const renderHero = () => {
      const row = N.rows[N.stageIdx];
      if (!row) { heroCol.innerHTML = ''; return; }
      const m = metricsOf(row);
      const maxH = isTall() ? 168 : Math.min(250, Math.max(170, (N.hostEl.clientHeight || 340) - 96));
      const h = Math.round(maxH * Math.min(1, m.hs + 0.04));
      const w = Math.round(h * 0.71);
      const cUrl = coverImgUrl(row);
      const sUrl = spineImgUrl(row);
      const st = statsSummaryOf(row);
      const sys = typeof tabName === 'function' ? tabName(row.game.console, row.game.system) : '';

      heroCol.innerHTML = `
        <div class="neo-stage-hero-anchor" id="neo-stage-hero-anchor" style="width:${w}px;height:${h}px;">
          <div class="neo-stage-hero-3d${row.game.missing ? ' missing' : ''}" id="neo-stage-hero-3d">
            <div class="neo-flow-spine" style="width:14px;">${sUrl ? `<img src="${sUrl}" alt="">` : ''}</div>
            <div class="neo-flow-front" style="background:${m.plastic};padding:2px 2px 2px 1px;">
              ${cUrl ? `<img id="neo-sh-img" src="${cUrl}" alt="" style="border-radius:2px 5px 5px 2px;">` : `<div class="neo-cover-fallback"></div>`}
            </div>
            ${cUrl ? `<div class="neo-flow-refl" style="opacity:var(--neo-refl);"><img src="${cUrl}" alt=""></div>` : ''}
          </div>
          <div class="neo-ticks"><i></i><i></i><i></i><i></i></div>
        </div>
        <div class="neo-stage-hero-caption">${escHtml(sys)}${st.pct >= 0 ? ' · ' + st.pct + '%' : ''}</div>
      `;
      const anchor = document.getElementById('neo-stage-hero-anchor');
      if (anchor) anchor.onclick = () => openHero(N.stageIdx, anchor);
      const img = document.getElementById('neo-sh-img');
      if (img) {
        img.onload = () => {
          if (img.naturalWidth && img.naturalHeight && anchor) {
            const asp = Math.max(0.56, Math.min(1.12, img.naturalWidth / img.naturalHeight));
            anchor.style.width = Math.round(h * asp) + 'px';
          }
        };
      } else {
        const fb = heroCol.querySelector('.neo-cover-fallback');
        if (fb) fb.textContent = row.title;
      }
    };

    N.rows.forEach((row, idx) => {
      const rowEl = document.createElement('div');
      rowEl.className = 'neo-stage-row' + (idx === N.stageIdx ? ' on' : '') + (row.game.missing ? ' missing' : '') + (isHeld(row) ? ' playing' : '');

      const laid = document.createElement('div');
      laid.className = 'neo-laid-spine';
      const sUrl = spineImgUrl(row);
      const sysLabel = typeof tabName === 'function' ? tabName(row.game.console, row.game.system) : (row.game.console || '');
      const makeLaidFallback = () => {
        const fb = document.createElement('div');
        fb.className = 'neo-laid-fallback';
        const b = document.createElement('b');
        b.textContent = sysLabel.toUpperCase();
        const span = document.createElement('span');
        span.textContent = row.title;
        fb.append(b, span);
        return fb;
      };
      if (sUrl) {
        const cv = document.createElement('canvas');
        const im = new Image();
        im.onload = () => {
          cv.width = 292; cv.height = 48;
          const ctx = cv.getContext('2d');
          ctx.translate(0, 48); ctx.rotate(-Math.PI / 2);
          ctx.drawImage(im, 0, 0, 48, 292);
        };
        im.onerror = () => {
          laid.innerHTML = '';
          laid.appendChild(makeLaidFallback());
        };
        im.src = sUrl;
        laid.appendChild(cv);
      } else {
        laid.appendChild(makeLaidFallback());
      }

      const meta = document.createElement('div');
      meta.className = 'neo-stage-meta';
      const st = statsSummaryOf(row);
      const sys = typeof tabName === 'function' ? tabName(row.game.console, row.game.system) : '';
      meta.innerHTML = `<div class="neo-stage-meta-title"></div><div class="neo-stage-meta-sub">${escHtml(sys)}${row.game.missing ? ' · ' + NOT_IN_LIBRARY : ''}${st.pct >= 0 ? ' · ' + st.pct + '%' : ''}${st.hoursText ? ' · ' + escHtml(st.hoursText) : ''}</div>`;
      meta.querySelector('.neo-stage-meta-title').textContent = row.title;
      meta.querySelector('.neo-stage-meta-sub').prepend(readOf(row, false));

      rowEl.append(laid, meta);
      const entry = {
        idx, rowEl, laid, meta,
        pull: idx === N.stageIdx ? 1 : 0,
        from: idx === N.stageIdx ? 1 : 0,
        to: idx === N.stageIdx ? 1 : 0,
        start: 0, dur: 500,
      };
      rowEl.onclick = () => {
        if (N.stageIdx === idx) openHero(idx, document.getElementById('neo-stage-hero-anchor'));
        else selectStageRow(idx, renderHero);
      };
      scroller.appendChild(rowEl);
      N.stageRows.push(entry);
    });

    N.renderStageHero = renderHero;
    renderHero();
    // Which comes first (the cover above the list on a tall screen) is the stylesheet's, so a
    // fold or turn that changes the page's shape can never leave them in the other shape's order.
    grid.append(listWrap, heroCol);
    N.hostEl.appendChild(grid);
  }

  function selectStageRow(idx, renderHeroFn) {
    if (idx < 0 || idx >= N.stageRows.length || idx === N.stageIdx) return;
    const now = performance.now();
    const prev = N.stageRows[N.stageIdx];
    if (prev) {
      prev.rowEl.classList.remove('on');
      prev.from = prev.pull; prev.to = 0; prev.start = now; prev.dur = BACK_MS;
    }
    N.stageIdx = idx;
    const cur = N.stageRows[idx];
    cur.rowEl.classList.add('on');
    cur.from = cur.pull; cur.to = 1; cur.start = now; cur.dur = PULL_MS;
    cur.rowEl.scrollIntoView({block: 'nearest', behavior: 'smooth'});
    if (renderHeroFn || N.renderStageHero) (renderHeroFn || N.renderStageHero)();
    syncSelectionToHost(idx);
  }

  // ---- Layout 3: Flow Neo (wide elevated 3D oval loop, NO drawn floor oval shape) ----
  function buildFlowNeo() {
    N.hostEl.innerHTML = '';
    N.flowCards = [];
    const n = N.rows.length;
    if (!n) return;

    const chosen = typeof chosenIndex === 'function' ? Math.max(0, Math.min(n - 1, chosenIndex())) : 0;
    N.flowIdx = chosen;
    N.flowStep = chosen;
    N.flowPos = chosen;
    N.flowFrom = chosen;
    N.flowStart = performance.now();

    const st = document.createElement('div');
    st.className = 'neo-flow-stage';
    const metaEl = document.createElement('div');
    metaEl.className = 'neo-flow-meta';
    metaEl.id = 'neo-flow-meta';
    st.appendChild(metaEl);
    N.hostEl.appendChild(st);

    const ch = Math.max(200, N.hostEl.clientHeight || 360);
    const baseH = Math.round(Math.max(125, Math.min(220, ch - (isTall() ? 220 : 140))));

    N.rows.forEach((row, idx) => {
      const m = metricsOf(row);
      const h = Math.round(baseH * m.hs);
      const w = Math.round(h * 0.71);
      const cUrl = coverImgUrl(row);
      const sUrl = spineImgUrl(row);

      const slot = document.createElement('div');
      slot.className = 'neo-flow-slot' + (row.game.missing ? ' missing' : '') + (isHeld(row) ? ' playing' : '');
      slot.style.width = w + 'px';
      slot.style.height = h + 'px';
      slot.style.marginLeft = (-w / 2) + 'px';

      const box = document.createElement('div');
      box.className = 'neo-flow-box';
      const sp = document.createElement('div');
      sp.className = 'neo-flow-spine';
      if (sUrl) sp.innerHTML = `<img src="${sUrl}" alt="">`;

      const fr = document.createElement('div');
      fr.className = 'neo-flow-front';
      fr.style.background = m.plastic;
      fr.style.padding = '2px 2px 2px 1px';
      if (cUrl) {
        const im = document.createElement('img');
        im.src = cUrl;
        im.alt = '';
        im.style.borderRadius = '2px 5px 5px 2px';
        im.onload = () => {
          if (im.naturalWidth && im.naturalHeight) {
            const asp = Math.max(0.56, Math.min(1.12, im.naturalWidth / im.naturalHeight));
            const nw = Math.round(h * asp);
            slot.style.width = nw + 'px';
            slot.style.marginLeft = (-nw / 2) + 'px';
          }
        };
        im.onerror = () => { fr.innerHTML = '<div class="neo-cover-fallback"></div>'; fr.querySelector('.neo-cover-fallback').textContent = row.title; };
        fr.appendChild(im);
      } else {
        const fb = document.createElement('div');
        fb.className = 'neo-cover-fallback';
        fb.textContent = row.title;
        fr.appendChild(fb);
      }

      const rf = document.createElement('div');
      rf.className = 'neo-flow-refl';
      if (cUrl) rf.innerHTML = `<img src="${cUrl}" alt="">`;
      const tk = document.createElement('div');
      tk.className = 'neo-ticks';
      tk.innerHTML = '<i></i><i></i><i></i><i></i>';

      box.append(sp, fr, rf);
      slot.append(box, tk);
      st.appendChild(slot);

      slot.onclick = () => {
        if (N.flowIdx === idx) openHero(idx, slot);
        else {
          let d = (idx - N.flowIdx) % n;
          if (d > n / 2) d -= n;
          if (d < -n / 2) d += n;
          stepFlow(d);
        }
      };

      N.flowCards.push({idx, row, slot, box, rf, tk});
    });

    updateFlowMeta();

    // Swipe left/right to orbit the wide oval endlessly.
    let sx = 0;
    st.addEventListener('touchstart', e => { if (e.touches.length === 1) sx = e.touches[0].clientX; }, {passive: true});
    st.addEventListener('touchend', e => {
      if (!e.changedTouches.length) return;
      const dx = e.changedTouches[0].clientX - sx;
      if (Math.abs(dx) > 26) stepFlow(dx < 0 ? 1 : -1);
    });
  }

  function updateFlowMeta() {
    const fm = document.getElementById('neo-flow-meta');
    const row = N.rows[N.flowIdx];
    if (!fm || !row) return;
    const st = statsSummaryOf(row);
    const sys = typeof tabName === 'function' ? tabName(row.game.console, row.game.system) : '';
    fm.innerHTML = `<div class="neo-flow-meta-title"></div><div class="neo-flow-meta-sub">${escHtml(sys)} · ${escHtml(st.readText)}${st.pct >= 0 ? ' · ' + st.pct + '%' : ''}${st.hoursText ? ' · ' + escHtml(st.hoursText) : ''}</div>`;
    fm.querySelector('.neo-flow-meta-title').textContent = row.title;
    fm.querySelector('.neo-flow-meta-sub').append(readOf(row, true));
  }

  /** The ring turned the short way round to the game [idx], if it is not that one already. */
  function flowTo(idx) {
    const n = N.flowCards.length;
    if (!n || idx < 0 || idx >= n || idx === N.flowIdx) return;
    let d = (idx - N.flowIdx) % n;
    if (d > n / 2) d -= n;
    if (d < -n / 2) d += n;
    stepFlow(d);
  }

  function stepFlow(d) {
    const n = N.flowCards.length;
    if (n <= 1) return;
    N.flowFrom = N.flowPos;
    N.flowStep += d;
    N.flowIdx = ((N.flowStep % n) + n) % n;
    N.flowStart = performance.now();
    updateFlowMeta();
    syncSelectionToHost(N.flowIdx);
  }

  // ---- Shared Jump-From-Position 360-Degree Full-Screen Hero ----
  function originElFor(idx) {
    if (N.layout === 'shelf-neo') return N.shelfItems[idx]?.slot || null;
    if (N.layout === 'stage-neo') return document.getElementById('neo-stage-hero-anchor');
    if (N.layout === 'flow-neo') return N.flowCards[idx]?.slot || null;
    return null;
  }

  function openHero(idx, sourceEl) {
    const row = N.rows[idx];
    if (!row) return;
    if (N.flyEl) { N.flyEl.style.opacity = ''; N.flyEl.style.pointerEvents = ''; }
    const origin = sourceEl || originElFor(idx);
    const m = metricsOf(row);
    const maxH = isTall() ? 245 : isDual() ? 275 : Math.min(340, Math.max(220, window.innerHeight - 150));
    const h = Math.round(maxH * Math.min(1, m.hs + 0.05));
    const w = Math.round(h * 0.71);

    N.heroStageEl.style.width = w + 'px';
    N.heroStageEl.style.height = h + 'px';
    N.heroStageEl.style.setProperty('--lip', m.plastic);
    N.heroStageEl.classList.toggle('missing', !!row.game.missing);
    N.heroReflInnerEl.style.height = h + 'px';
    N.heroReflInnerEl.style.top = (-h) + 'px';

    const cUrl = coverImgUrl(row);
    const sUrl = spineImgUrl(row);
    for (const id of ['nh-cover', 'nhr-cover']) {
      const im = document.getElementById(id);
      if (im) {
        im.src = cUrl || '';
        im.style.display = cUrl ? 'block' : 'none';
        if (id === 'nh-cover') {
          im.onload = () => {
            if (im.naturalWidth && im.naturalHeight) {
              const asp = Math.max(0.56, Math.min(1.12, im.naturalWidth / im.naturalHeight));
              N.heroStageEl.style.width = Math.round(h * asp) + 'px';
            }
          };
        }
      }
    }
    const nhFb = document.getElementById('nh-fallback');
    if (nhFb) {
      nhFb.textContent = row.title;
      nhFb.style.display = cUrl ? 'none' : 'flex';
    }
    const findArt = document.getElementById('neo-hero-findart');
    if (findArt) findArt.hidden = !!cUrl || typeof takesBoxArt !== 'function' || !takesBoxArt(row.game);
    // With the button on the box, the game's name moves up out of its way.
    N.heroStageEl?.classList.toggle('findable', !!findArt && !findArt.hidden);
    for (const id of ['nh-spine', 'nhr-spine']) {
      const im = document.getElementById(id);
      if (im) { im.src = sUrl || ''; im.style.display = sUrl ? 'block' : 'none'; }
    }

    // Populate single-screen hero metadata column (never truncating game title).
    const st = factsOf(row);
    const heroId = document.getElementById('neo-hero-id');
    heroId.textContent = st.where;
    heroId.append(readOf(row, true));
    document.getElementById('neo-hero-title').textContent = row.title;
    const jpEl = document.getElementById('neo-hero-jp');
    jpEl.textContent = st.jpSub;
    jpEl.style.display = st.jpSub ? 'block' : 'none';
    const jitEl = document.getElementById('neo-hero-jiten');
    jitEl.textContent = st.jitenText;
    jitEl.style.color = st.jitenColor || 'var(--muted)';
    jitEl.style.display = st.jitenText ? 'block' : 'none';
    const fill = st.pct >= 0 ? st.pct : (row.game.chars > 0 ? Math.min(100, Math.max(8, Math.round(row.game.chars / 2500))) : 0);
    document.getElementById('neo-hero-bar-fill').style.width = fill + '%';
    // Nothing read yet: no line at all (the Start button says as much).
    const statsEl = document.getElementById('neo-hero-stats');
    statsEl.textContent = st.statsText;
    statsEl.style.display = st.started ? '' : 'none';
    // What the game is about, where its title record has a summary (titles/summaries).
    const {summary, japanese} = st;
    const sumEl = document.getElementById('neo-hero-summary');
    sumEl.textContent = summary;
    sumEl.lang = japanese ? 'ja' : '';
    sumEl.hidden = !summary;
    document.getElementById('neo-hero-credit').hidden = !(summary && japanese);
    offerMore();
    document.getElementById('neo-hero-play').textContent = row.go || 'Start';

    let lines = 0;
    try { lines = JSON.parse(host.reading?.(row.game.id) || '{}').lines || 0; } catch (e) { /* none */ }
    const logBtn = document.getElementById('neo-hero-log');
    logBtn.hidden = !(lines > 0);
    const setBtn = document.getElementById('neo-hero-settings');
    setBtn.hidden = !row.alsoAct;
    setBtn.textContent = row.also || 'Game settings';

    // Show overlay briefly at opacity 0 to measure exact destination center before capturing delta.
    N.overlayEl.style.display = 'flex';
    N.heroStageEl.style.transform = '';
    const dst = N.heroStageEl.getBoundingClientRect();
    if (origin) {
      const src = origin.getBoundingClientRect();
      N.flyFromX = (src.left + src.width / 2) - (dst.left + dst.width / 2);
      N.flyFromY = (src.top + src.height / 2) - (dst.top + dst.height / 2);
      N.flyFromScale = Math.max(0.35, Math.min(1.05, src.height / Math.max(1, dst.height)));
      N.flyFromYaw = N.layout === 'shelf-neo' ? -20 : 12.5;
      N.flyEl = origin;
      origin.style.pointerEvents = 'none';
    } else {
      N.flyFromX = 0; N.flyFromY = 40; N.flyFromScale = 0.72; N.flyFromYaw = -20; N.flyEl = null;
    }

    // The ring of covers turns to the game whose page this is, so that the cover in front and the
    // title under it are the same game when the page shuts (L2 and R2 on the page, a game opened
    // from elsewhere).
    if (N.layout === 'flow-neo') flowTo(idx);
    N.fsIdx = idx;
    N.fsOpen = true;
    N.fsOpening = true;
    N.fsFrom = N.fsP;
    N.fsTarget = 1;
    N.fsStart = performance.now();
    N.fsBreathe = 0;
    N.fsTiltX = 0;
    N.fsTiltY = 0;
    N.popVis = false;
    N.overlayEl.classList.add('open');
    N.fsFocus = 0;
    syncSelectionToHost(idx);
    showHeroFocus();
  }

  function closeHero() {
    if (!N.fsOpen) return;
    N.fsOpen = false;
    N.fsOpening = false;
    N.fsFrom = N.fsP;
    N.fsTarget = 0;
    N.fsStart = performance.now();
    N.overlayEl.classList.remove('open');
    showHeroFocus();
  }

  // ---- Animation Loop ----
  function startLoop() {
    if (N.rafId) return;
    N.lastMs = performance.now();
    N.rafId = requestAnimationFrame(loop);
  }

  function stopLoop() {
    if (N.rafId) {
      cancelAnimationFrame(N.rafId);
      N.rafId = 0;
    }
    const sheet = document.getElementById('sheet');
    if (sheet) { sheet.style.filter = ''; sheet.style.transform = ''; }
    if (N.overlayEl) { N.overlayEl.style.display = 'none'; }
    if (N.flyEl) { N.flyEl.style.opacity = ''; N.flyEl.style.pointerEvents = ''; N.flyEl = null; }
  }

  function loop(now) {
    if (!isNeoActiveNow()) {
      stopLoop();
      return;
    }
    N.rafId = requestAnimationFrame(loop);
    const dt = Math.min(0.05, Math.max(0.001, (now - N.lastMs) / 1000));
    N.lastMs = now;
    N.breathe += dt * 1.85;

    // 1. Shelf Neo monotonic cubic peek + non-clipping projected widths + 0.25s centered popup.
    if (N.layout === 'shelf-neo' && N.shelfItems.length) {
      const gap = SHELF_GAP;
      const fit = N.fit || {rows: 1, per: N.shelfItems.length, h: 200, row: SHELF_ROW};
      const ends = new Array(fit.rows).fill(0);
      let base = 0;
      for (const it of N.shelfItems) {
        let cx = ends[it.shelf] || 0;
        it.pull = it.from + (it.to - it.from) * neoEase((now - it.start) / it.dur);
        const yaw = it.pull * 20;
        const rad = yaw * Math.PI / 180;
        const projW = it.sw * Math.cos(rad) * 1.03 + (it.pull > 0.005 ? it.cw * Math.sin(rad) * 1.07 + 6 : 0);
        it.lw = Math.max(it.sw, projW);
        it.lx = cx;
        ends[it.shelf] = cx + it.lw + gap;
      }
      for (let r = 0; r < fit.rows; r++) {
        const one = N.shelfItems.filter(it => it.shelf === r);
        base = Math.max(base, one.reduce((sum, it) => sum + it.sw + gap, 0) - gap);
      }
      const totW = Math.max(0, Math.max(...ends) - gap);
      const vpW = (N.hostW || 640) - 36;
      // Centred by the spines' resting width plus room for one pulled-out cover, so that a
      // spine coming out does not move the others to the side.
      const spare = vpW - base - fit.h * 0.26;
      const off = totW <= vpW && spare > 0 ? spare / 2 : 0;
      if (totW <= vpW) N.camTo = -off;
      else if (N.active >= 0 && N.shelfItems[N.active]) {
        // The camera holds still while the spine is in the middle of the shelf and pans only as
        // far as needed once it comes within 6% of either end (its cover counted pulled out).
        const a = N.shelfItems[N.active];
        const margin = Math.round(vpW * 0.06);
        const right = a.lx + a.sw + fit.h * 0.26;
        let to = N.camTo;
        if (a.lx - to < margin) to = a.lx - margin;
        else if (right - to > vpW - margin) to = right - (vpW - margin);
        N.camTo = Math.max(0, Math.min(totW - vpW, to));
      }
      if (N.active >= 0 && N.shelfItems[N.active] && N.popupEl) {
        // The popup over the chosen game's shelf: in the room above the top one, or over the
        // shelf above.
        const a = N.shelfItems[N.active];
        const top = (N.hostH || 340) - 28 - 42 - (fit.rows - 1 - a.shelf) * (fit.h + fit.row) - fit.h;
        put(N.popupEl, 'top', Math.max(6, Math.round(top - (fit.short ? 8 : 22) - (N.popH || 90))) + 'px');
      }
      // A shelf just built starts where it rests; after that the camera glides.
      if (N.camFresh) { N.camX = N.camTo; N.camFresh = false; }
      else if (Math.abs(N.camTo - N.camX) < 0.5) N.camX = N.camTo;
      else N.camX += (N.camTo - N.camX) * (reduceMotion() ? 1 : 1 - Math.exp(-dt * 18));

      for (const it of N.shelfItems) {
        const p = it.pull;
        const yaw = p * 20;
        put(it.slot, 'transform', `translate3d(${(it.lx - N.camX).toFixed(1)}px, 0, 0)`);
        put(it.slot, 'zIndex', String(10 + Math.round(p * 30)));
        const tf = `translate3d(0, ${(-p * 5).toFixed(1)}px, ${(p * 26).toFixed(1)}px) rotateY(${(-yaw).toFixed(2)}deg)`;
        put(it.box, 'transform', tf);
        put(it.rbox, 'transform', tf);
        const vis = p > 0.006 ? 'visible' : 'hidden';
        put(it.cv, 'visibility', vis);
        put(it.rcv, 'visibility', vis);
      }

      if (!isDual() && !N.side && N.active >= 0 && !N.fsOpen && N.dwellIdx === N.active) {
        N.dwellMs += dt * 1000;
        if (!N.popVis && N.dwellMs >= 90) {
          N.popVis = true;
          renderPopupContent(N.active);
        }
      }
      const pt = !isDual() && !N.side && N.popVis && !N.fsOpen ? 1 : 0;
      N.popAlpha += (pt - N.popAlpha) * (reduceMotion() ? 1 : 1 - Math.exp(-dt * (pt ? 22 : 26)));
      N.popupEl.classList.toggle('vis', N.popAlpha > 0.25);
      if (Math.abs(pt - N.popAlpha) < 0.004) N.popAlpha = pt;
      if (N.popAlpha > 0.005) {
        put(N.popupEl, 'opacity', N.popAlpha.toFixed(3));
        put(N.popupEl, 'transform', `translate3d(-50%, ${(-(1 - N.popAlpha) * 6).toFixed(1)}px, 0)`);
      } else {
        put(N.popupEl, 'opacity', '0');
      }
    } else if (N.popupEl) {
      put(N.popupEl, 'opacity', '0');
      N.popupEl.classList.remove('vis');
    }

    // 2. Stage Neo monotonic cubic spine pull-outs + breathing 3D hero.
    if (N.layout === 'stage-neo') {
      for (const r of N.stageRows) {
        r.pull = r.from + (r.to - r.from) * neoEase((now - r.start) / r.dur);
        const dx = (r.pull * 10).toFixed(2);
        r.laid.style.transform = `translate3d(${dx}px, 0, 0)`;
        r.meta.style.transform = `translate3d(${dx}px, 0, 0)`;
      }
      const sh3d = document.getElementById('neo-stage-hero-3d');
      if (sh3d && !N.fsOpen) {
        sh3d.style.transform = 'rotateY(13deg) rotateX(2deg)';
      }
    }

    // 3. Flow Neo wide elevated oval orbital carousel (no drawn floor oval).
    if (N.layout === 'flow-neo' && N.flowCards.length) {
      const n = N.flowCards.length;
      N.flowPos = N.flowFrom + (N.flowStep - N.flowFrom) * neoEase((now - N.flowStart) / 540);
      const by = 0;
      const byaw = 0;
      const sw = N.hostEl.clientWidth || 680;
      const cap = isTall() ? 10 : 16;
      const slots = Math.min(n, cap);
      const rx = sw * (isTall() ? 0.42 : 0.44);
      const rz = isTall() ? 130 : 180;
      const elev = isTall() ? 112 : 134;

      for (let i = 0; i < n; i++) {
        const c = N.flowCards[i];
        let d = (i - N.flowPos) % n;
        if (d > n / 2) d -= n;
        if (d < -n / 2) d += n;
        const ad = Math.abs(d);
        const maxA = slots / 2;
        if (n > cap && ad > maxA + 0.15) { c.slot.style.display = 'none'; continue; }
        c.slot.style.display = 'block';
        const th = n === 1 ? 0 : d * (Math.PI * 2 / slots);
        const sT = Math.sin(th), cT = Math.cos(th), fr = (cT + 1) * 0.5;
        const sc = 0.44 + 0.56 * Math.pow(fr, 0.9);
        let al = 0.46 + 0.54 * Math.pow(fr, 0.72);
        if (n > cap && ad > maxA - 0.85) al *= Math.max(0, (maxA + 0.1 - ad) / 0.95);
        // Not in the library: a translucent box, less so in front.
        if (c.row.game.missing) al *= 0.34 + 0.18 * fr;
        const isF = ad < 0.35;
        c.slot.style.zIndex = String(Math.round(400 + cT * 250));
        c.slot.style.opacity = al.toFixed(3);
        c.slot.style.transform = `translate3d(${(rx * sT).toFixed(1)}px, ${(-elev * (1 - cT) * 0.5 + (isF ? by : 0)).toFixed(1)}px, ${(rz * (cT - 1)).toFixed(1)}px) scale(${sc.toFixed(3)})`;
        c.box.style.transform = `rotateY(${(-sT * 50 + (isF ? 8 + byaw : 0)).toFixed(1)}deg)`;
        c.rf.style.opacity = fr > 0.38 ? (0.28 * Math.pow((fr - 0.38) / 0.62, 1.5)).toFixed(3) : '0';
        c.tk.style.display = (i === N.flowIdx && ad < 0.4) ? 'block' : 'none';
      }
    }

    // 4. Shared Jump-From-Position 360-degree 3D Hero Stage Overlay.
    const dur = N.fsOpening ? 800 : 420;
    N.fsP = N.fsFrom + (N.fsTarget - N.fsFrom) * neoEase((now - N.fsStart) / dur);
    const fp = Math.max(0, Math.min(1, N.fsP));
    const sheet = document.getElementById('sheet');
    const heroBg = document.getElementById('neo-hero-bg');
    const heroSide = document.getElementById('neo-hero-side');
    if (fp > 0.002) {
      if (sheet) {
        // Dimmed by the overlay's own backdrop and drawn back a little. A blur here was redrawn over
        // the whole screen on every frame, which phones with mid-range GPUs could not keep up with.
        sheet.style.transform = `scale(${(1 - 0.025 * fp).toFixed(4)})`;
      }
      N.overlayEl.style.display = 'flex';
      if (heroBg) heroBg.style.opacity = fp.toFixed(3);
      if (heroSide) heroSide.style.opacity = neoEase(Math.max(0, Math.min(1, (fp - 0.16) / 0.84))).toFixed(3);

      // Keep the flying 3D box at 100% opacity throughout flight and crossfade seamlessly into
      // the resting origin case only during the final 14% landing overlap (zero disappear/flash).
      const land = Math.max(0, Math.min(1, fp / 0.14));
      N.heroStageEl.style.opacity = land.toFixed(3);
      if (N.flyEl) N.flyEl.style.opacity = (1 - land).toFixed(3);

      // Once it has landed the box stays still and moves only as it is dragged: an endless sway
      // made every frame redraw the 3D box and its reflection.
      const bw = Math.max(0, (fp - 0.5) / 0.5);
      const by = 0;
      const yaw = (N.fsOpening ? (N.flyFromYaw + (372.5 - N.flyFromYaw) * fp) : (N.flyFromYaw + (12.5 - N.flyFromYaw) * fp)) +
        N.fsTiltX * bw;
      const pitch = 2.4 + N.fsTiltY * bw;

      // Fly along a smooth upward jump arc from the exact screen origin of the selected case!
      const arcLift = -28 * Math.sin(Math.PI * fp);
      const tx = N.flyFromX * (1 - fp);
      const ty = N.flyFromY * (1 - fp) + arcLift;
      const sc = N.flyFromScale + (1 - N.flyFromScale) * fp;
      N.heroStageEl.style.transform = `translate3d(${tx.toFixed(1)}px, ${ty.toFixed(1)}px, 0) scale(${sc.toFixed(4)})`;

      const btf = `translateY(${by.toFixed(2)}px) rotateY(${yaw.toFixed(2)}deg) rotateX(${pitch.toFixed(2)}deg)`;
      N.heroBoxEl.style.transform = btf;
      N.heroReflBoxEl.style.transform = btf;

      const reflClip = document.getElementById('neo-hero-refl-clip');
      if (reflClip) {
        const rland = Math.max(0, (fp - 0.42) / 0.58);
        reflClip.style.opacity = ((isLightGround() ? 0.22 : 0.36) * rland * rland).toFixed(3);
      }

      // Inward-locking corner brackets.
      const lock = neoEase(Math.max(0, Math.min(1, (fp - 0.34) / 0.66)));
      const out = (1 - lock) * 54;
      const dirs = [[-1, -1], [1, -1], [-1, 1], [1, 1]];
      N.heroTicksEl.querySelectorAll('i').forEach((el, k) => {
        el.style.opacity = Math.min(1, lock * 1.3).toFixed(3);
        el.style.transform = `translate3d(${(dirs[k][0] * out).toFixed(1)}px, ${(dirs[k][1] * out).toFixed(1)}px, 0)`;
      });
    } else {
      if (sheet) { sheet.style.filter = ''; sheet.style.transform = ''; }
      if (heroBg) heroBg.style.opacity = '0';
      if (heroSide) heroSide.style.opacity = '0';
      N.heroStageEl.style.opacity = '0';
      N.overlayEl.style.display = 'none';
      if (N.flyEl && !N.fsOpen) {
        N.flyEl.style.opacity = '';
        N.flyEl.style.pointerEvents = '';
        N.flyEl = null;
      }
    }
  }

  // ---- Public Hook Surface Called by front.js ----
  const Neo = {
    layouts: LAYOUTS,
    layout() { return N.layout; },
    label() { return (LAYOUTS.find(one => one.key === N.layout) || LAYOUTS[0]).label; },
    setLayout(key) {
      if (!LAYOUTS.some(one => one.key === key)) key = 'default';
      if (N.fsOpen) closeHero();
      N.layout = key;
      saveLayout(key);
      N.pageKey = '';
      N.rowsSig = '';
      N.active = -1;
      if (typeof rebuild === 'function') rebuild();
    },
    stepLayout(dir) {
      const idx = LAYOUTS.findIndex(one => one.key === N.layout);
      const next = LAYOUTS[(idx + dir + LAYOUTS.length) % LAYOUTS.length];
      Neo.setLayout(next.key);
    },
    onTheme() {
      lightGround = null;
      document.body.classList.toggle('neo-light', isLightGround());
    },
    onPageChange() {
      if (N.fsOpen) closeHero();
      // The shelf is kept while another page is shown (Statistics, Settings), and is made again
      // only when sync finds other games, another console or another layout: made again at every
      // return, each case, cover, spine and reflection was made, loaded and laid out anew in the
      // middle of the change. The game pulled out goes back, as on a shelf made again.
      const pulled = N.active >= 0 ? N.shelfItems[N.active] : null;
      if (pulled) {
        pulled.from = 0;
        pulled.to = 0;
        pulled.pull = 0;
      }
      N.active = -1;
      N.dwellIdx = -1;
      N.dwellMs = 0;
      N.popVis = false;
      N.popAlpha = 0;
    },
    sync() {
      ensureDom();
      // The theme's lightness stays known until the theme changes (onTheme): reading it here
      // styled the whole page on every page change.
      document.body.classList.toggle('neo-light', isLightGround());
      const on = isNeoActiveNow();
      document.body.classList.toggle('neo-on', on);
      if (!on) {
        if (N.fsOpen) closeHero();
        stopLoop();
        return;
      }
      const cur = page();
      const gameRows = cur.rows.filter(r => r.game);
      const ja = typeof japaneseTitles === 'function' && japaneseTitles() ? '1' : '0';
      const sig = `${N.layout}|${cur.key}|${isDual() ? '2' : '1'}|${isTall() ? 'T' : 'W'}|${ja}|${gameRows.map(r => `${r.id}:${r.read}:${r.title}:${r.cover || ''}:${r.spine || ''}:${r.go || ''}:${isHeld(r) ? 'p' : ''}:${r.game?.chars || 0}:${r.game?.activeMs || 0}:${r.game?.state || 0}:${r.game?.unavailable ? 1 : 0}${r.game?.missing ? 'm' : ''}`).join(',')}`;
      buildConhead();
      if (sig !== N.rowsSig) {
        const reopenId = N.fsOpen ? N.rows[N.fsIdx]?.id : null;
        if (N.fsOpen && !reopenId) closeHero();
        N.pageKey = cur.key;
        N.rowsSig = sig;
        N.rows = gameRows;
        N.active = -1;
        N.camX = 0;
        N.camTo = 0;
        if (N.layout === 'shelf-neo') buildShelfNeo();
        else if (N.layout === 'stage-neo') buildStageNeo();
        else if (N.layout === 'flow-neo') buildFlowNeo();
        if (reopenId) {
          const nextIdx = N.rows.findIndex(r => r.id === reopenId);
          if (nextIdx >= 0) openHero(nextIdx);
          else closeHero();
        }
      } else if (N.layout === 'shelf-neo' && N.active < 0 && (N.side || isDual())) {
        // Back from another page: the game shown beside the shelf is taken out of the row again.
        pickShelf(shelfChosen());
      }
      startLoop();
    },
    heroOpen() { return N.fsOpen; },
    /** The game page of the title [id] on the shelf in sight (back from its settings). */
    openTitle(id) {
      if (!isNeoActiveNow()) return false;
      const idx = N.rows.findIndex(row => row.id === id);
      if (idx < 0) return false;
      if (N.layout === 'shelf-neo') N.active = idx;
      else if (N.layout === 'stage-neo') N.stageIdx = idx;
      openHero(idx);
      return true;
    },
    /** The game page's button in the controller's hand ('go', 'backlog', 'also'), or '' with no game page open. */
    heroFocus() { return N.fsOpen && document.body.classList.contains('pad') ? heroKeys()[N.fsFocus] || '' : ''; },
    back() {
      if (N.fsOpen) {
        if (summaryWhole()) {
          setSummaryWhole(false);
          return true;
        }
        closeHero();
        return true;
      }
      return false;
    },
    /** What a game's page says of it (factsOf), for the second display's card. */
    facts: factsOf,
    /** Takes the game at [index] of the page's rows in hand, as the layout in use does; false where no Neo layout is. */
    take(index) {
      if (!isNeoActiveNow()) return false;
      // By its id: the page's rows are made again without the shelf being drawn again.
      const id = page().rows[index]?.id, idx = N.rows.findIndex(row => row.id === id);
      if (idx < 0) return false;
      if (N.fsOpen) openHero(idx);
      else if (N.layout === 'shelf-neo') pickShelf(idx);
      else if (N.layout === 'stage-neo') selectStageRow(idx);
      else flowTo(idx);
      return true;
    },
    key(name) {
      if (!isNeoActiveNow()) return false;
      if (typeof state !== 'undefined' && (state.picking || window.MapScreen?.open)) return false;

      // The game page: left and right go between its buttons, A presses the one in hand (Start
      // at first), B or up shuts it, L2 and R2 go to the game before or after.
      if (N.fsOpen) {
        // The summary shown whole: up and down scroll it, B puts it back as it fits.
        if (summaryWhole()) {
          const sumEl = document.getElementById('neo-hero-summary');
          if (name === 'Escape') { setSummaryWhole(false); showHeroFocus(); return true; }
          if (name === 'ArrowUp' || name === 'ArrowDown') {
            sumEl.scrollBy({top: (name === 'ArrowUp' ? -1 : 1) * sumEl.clientHeight * 0.6, behavior: 'smooth'});
            return true;
          }
        }
        if (name === 'Escape' || name === 'ArrowUp') { closeHero(); return true; }
        if (name === 'Enter') { pressHero(); return true; }
        if (name === 'Play') { N.rows[N.fsIdx]?.act?.(); return true; }
        if (name === 'Other') { N.rows[N.fsIdx]?.alsoAct?.(); return true; }
        if (name === 'Art') { openArt(N.rows[N.fsIdx]); return true; }
        if (name === 'ArrowLeft' || name === 'ArrowRight') {
          N.fsFocus += name === 'ArrowLeft' ? -1 : 1;
          showHeroFocus();
          return true;
        }
        if (name === 'TabLeft' || name === 'TabRight') {
          const next = (N.fsIdx + (name === 'TabLeft' ? -1 : 1) + N.rows.length) % N.rows.length;
          openHero(next);
          return true;
        }
        return true;
      }

      // The shelf: the d-pad moves the way the games lie. Spines in rows: left and right along a
      // row, up and down between rows, and down from the last row into the game's page. Covers in
      // a column (Stage Neo): up and down along them, left and right to another console, as the
      // console heading shows. A row of covers (Flow Neo): left and right along it, down into the
      // game's page. L2 and R2 change console in every layout (Front.key).
      if (N.layout === 'shelf-neo') {
        // Nothing pulled out yet: the first press pulls out the game in hand (the one the second
        // display shows), whichever way it goes.
        const inHand = () => Math.max(0, N.rows.findIndex(row => row.id === state.chosen[page().key]));
        if (name === 'ArrowRight' || name === 'ArrowLeft') {
          const d = name === 'ArrowRight' ? 1 : -1;
          if (N.active < 0) pickShelf(inHand());
          else pickShelf(Math.max(0, Math.min(N.rows.length - 1, N.active + d)));
          return true;
        }
        if (name === 'ArrowUp' || name === 'ArrowDown') {
          if (N.active < 0) { pickShelf(inHand()); return true; }
          const per = N.fit ? N.fit.per : N.rows.length;
          const shelf = Math.floor(N.active / per) + (name === 'ArrowDown' ? 1 : -1);
          if (shelf >= 0 && shelf * per < N.rows.length) pickShelf(Math.min(N.rows.length - 1, shelf * per + N.active % per));
          else if (name === 'ArrowDown') openHero(N.active);
          return true;
        }
        if (name === 'Enter') {
          if (N.active < 0) pickShelf(inHand());
          else openHero(N.active);
          return true;
        }
        return false;
      }

      if (N.layout === 'stage-neo') {
        if (name === 'ArrowDown' || name === 'ArrowUp') {
          const d = name === 'ArrowDown' ? 1 : -1;
          selectStageRow(Math.max(0, Math.min(N.rows.length - 1, N.stageIdx + d)));
          return true;
        }
        if (name === 'ArrowLeft' || name === 'ArrowRight') {
          stepShelf(name === 'ArrowRight' ? 1 : -1);
          return true;
        }
        if (name === 'Enter') { openHero(N.stageIdx); return true; }
        return false;
      }

      if (N.layout === 'flow-neo') {
        if (name === 'ArrowLeft' || name === 'ArrowRight') {
          stepFlow(name === 'ArrowRight' ? 1 : -1);
          return true;
        }
        if (name === 'ArrowDown' || name === 'Enter') { openHero(N.flowIdx); return true; }
        if (name === 'ArrowUp') return true;
        return false;
      }

      return false;
    },
  };

  window.Neo = Neo;
  window.addEventListener('resize', () => {
    if (isNeoActiveNow()) {
      // The page's shape classes and scale first: this listener can run before the page's own,
      // and the layouts are built for the shape they find.
      if (typeof fit === 'function') fit();
      N.rowsSig = '';
      Neo.sync();
    }
  });
})();
