// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

/*
 * The box art window, over the page with what is behind it softened, as the desktop's
 * (home/src/box_art_box.cpp). Two views:
 *  - Sources: every picture each enabled source has (BoxArt.kt), grouped by source; one is
 *    chosen and kept.
 *  - From your browser: an image search opened in the device's browser; a picture copied there,
 *    shared to Furoshiki or chosen from a file comes in, is framed to the console's case and kept.
 * A run (Set box art) goes through several games: a kept or skipped one brings the next.
 * Uses front.js's globals: host, CONSOLE_NAMES, pictureSource.
 */
(() => {
  const $b = id => document.getElementById(id);
  /** Each console's case front, width to height (the desktop's CaseAspect). */
  // A title another app plays takes Steam's library picture's shape.
  const CASE = {ps2: 135 / 190, psp: 101 / 172, psvita: 105 / 135, switch: 105 / 170, nds: 125 / 137, '3ds': 125 / 137, ps1: 1, dc: 1, app: 2 / 3};
  /** The sources a game's pictures come from (BoxArt.kt): another app's titles have Steam's and VNDB's. */
  const sourcesOf = game => game?.console === 'app' ? ['Steam', 'VNDB'] : ['ScreenScraper', 'VNDB', 'Collections'];
  let SOURCES = sourcesOf(null);

  const box = {
    open: false, game: null, run: null, at: 0, kept: 0, web: false, search: 0,
    shown: [], chosen: -1, picked: false, states: {},
    picture: '', pictureFrom: '', frame: null, natural: null, keeping: false, done: null, spine: false,
  };

  const esc = text => String(text ?? '').replace(/[&<>"]/g, c => ({'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;'}[c]));
  const consoleName = key => CONSOLE_NAMES[key]?.[0] || key || '';
  // The frame's shape: the case's front, or its spine (a narrow strip about a fourteenth of its height).
  const aspect = () => box.spine ? 1 / 14 : CASE[box.game?.console] || 135 / 190;

  function make() {
    if ($b('boxart')) return;
    const element = document.createElement('div');
    element.id = 'boxart';
    element.hidden = true;
    element.innerHTML = `
      <div id="boxart-panel" class="panel" role="dialog" aria-labelledby="boxart-title">
        <header id="boxart-head">
          <div><span id="boxart-step"></span><h2 id="boxart-title"></h2><span id="boxart-where"></span></div>
          <div class="boxart-keys"><button type="button" id="boxart-skip" hidden>Skip</button><button type="button" id="boxart-close">Close</button></div>
        </header>
        <div id="boxart-sources">
          <aside>
            <span class="boxart-caption">Current cover</span>
            <div id="boxart-now"><img alt=""><span>None</span></div>
            <label class="boxart-caption" for="boxart-name">Search for</label>
            <input id="boxart-name" type="search" enterkeyhint="search" autocomplete="off">
            <span class="boxart-caption">Sources</span>
            <ul id="boxart-states"></ul>
          </aside>
          <div id="boxart-found"></div>
        </div>
        <div id="boxart-web" hidden>
          <aside>
            <span class="boxart-caption">Frame</span>
            <div id="boxart-part"><button type="button" id="boxart-cover-part">Cover</button><button type="button" id="boxart-spine-part">Spine</button></div>
            <label class="boxart-caption" for="boxart-query">Search</label>
            <input id="boxart-query" type="search" enterkeyhint="go" autocomplete="off">
            <button type="button" id="boxart-browser">Open in browser</button>
            <p id="boxart-how">In the browser, copy a picture and come back, or share it to Furoshiki.</p>
            <button type="button" id="boxart-paste">Paste</button>
            <button type="button" id="boxart-file">Choose a file</button>
          </aside>
          <div id="boxart-picture"><div id="boxart-empty">No picture yet</div><img alt=""><i id="boxart-frame"></i></div>
        </div>
        <footer id="boxart-foot">
          <span id="boxart-pick"><span id="boxart-chosen"></span><span id="boxart-staged"></span></span>
          <button type="button" id="boxart-back" hidden>‹ Sources</button>
          <button type="button" id="boxart-spinefrom">Spine</button>
          <button type="button" id="boxart-toweb">Search the web</button>
          <button type="button" id="boxart-keep">Use this cover</button>
          <button type="button" id="boxart-save" class="primary">Save</button>
        </footer>
      </div>`;
    document.body.append(element);
    $b('boxart-close').onclick = () => close();
    $b('boxart-skip').onclick = () => advance();
    $b('boxart-keep').onclick = () => keep();
    $b('boxart-save').onclick = () => save();
    $b('boxart-toweb').onclick = () => showWeb(true);
    $b('boxart-spinefrom').onclick = () => spineFromChosen();
    $b('boxart-cover-part').onclick = () => setSpine(false);
    $b('boxart-spine-part').onclick = () => setSpine(true);
    $b('boxart-back').onclick = () => showWeb(false);
    $b('boxart-browser').onclick = () => host.boxArtWeb?.($b('boxart-query').value);
    $b('boxart-paste').onclick = () => paste(true);
    $b('boxart-file').onclick = () => host.boxArtFile?.();
    $b('boxart-name').addEventListener('keydown', event => {
      if (event.key === 'Enter') { event.preventDefault(); list($b('boxart-name').value.trim()); event.target.blur(); }
      event.stopPropagation();
    });
    $b('boxart-query').addEventListener('keydown', event => {
      if (event.key === 'Enter') { event.preventDefault(); host.boxArtWeb?.(event.target.value); }
      event.stopPropagation();
    });
    element.addEventListener('click', event => { if (event.target === element) close(); });
    frameByTouch($b('boxart-picture'));
    // Back from the browser: a picture copied there comes in by itself.
    document.addEventListener('visibilitychange', () => {
      if (!document.hidden && box.open && box.web) setTimeout(() => paste(false), 250);
    });
  }

  /** Opens the window for one game, or for a run through `run` from `at`. */
  function open(game, run, at = 0) {
    make();
    box.run = run || null;
    box.at = at;
    box.kept = 0;
    box.open = true;
    $b('boxart').hidden = false;
    document.body.classList.add('boxart-open');
    load(game);
    quietFields();
  }

  /** The search fields stay read-only until the user goes into one (a tap, or Enter from a controller), so a
      field the WebView focuses by itself as the window opens brings up no keyboard over it. */
  function quietFields() {
    for (const id of ['boxart-name', 'boxart-query']) {
      const field = $b(id);
      field.readOnly = true;
      if (!field.dataset.quiet) {
        field.dataset.quiet = '1';
        const wake = () => { field.readOnly = false; };
        field.addEventListener('pointerdown', wake);
        field.addEventListener('keydown', event => {
          if (!field.readOnly || event.key !== 'Enter') return;
          event.preventDefault();
          event.stopImmediatePropagation();
          wake();
          field.blur();
          field.focus();
        }, true);
      }
    }
    if (document.activeElement && $b('boxart').contains(document.activeElement)) document.activeElement.blur();
  }

  function load(game) {
    box.game = game;
    box.web = false;
    box.spine = false;
    box.shown = [];
    box.chosen = -1;
    box.picked = false;
    box.states = {};
    box.picture = '';
    box.frame = null;
    box.keeping = false;
    box.pending = {cover: null, spine: null};
    $b('boxart-step').textContent = box.run ? `Box art · ${box.at + 1} of ${box.run.length}` : 'Box art';
    $b('boxart-skip').hidden = !box.run;
    $b('boxart-title').textContent = game.title;
    $b('boxart-where').textContent = [consoleName(game.console), game.id && !game.id.startsWith('LINES-') ? game.id : ''].filter(Boolean).join(' · ');
    const now = $b('boxart-now');
    const img = now.querySelector('img');
    if (game.cover) {
      img.src = pictureSource(game.cover);
      now.classList.add('has');
    } else {
      img.removeAttribute('src');
      now.classList.remove('has');
    }
    $b('boxart-name').value = game.title;
    const japanese = /[぀-ヿ㐀-鿿]/.test(game.title);
    $b('boxart-query').value = `${game.title} ${consoleName(game.console)} ${japanese ? 'パッケージ' : 'box art'}`;
    showWeb(false);
    list('');
  }

  function list(name) {
    box.shown = [];
    box.chosen = -1;
    box.picked = false;
    box.states = {};
    SOURCES = sourcesOf(box.game);
    SOURCES.forEach(source => { box.states[source] = ''; });
    drawFound();
    const game = box.game;
    box.search = host.boxArtList ? host.boxArtList(game.console, game.id, game.path || '', game.title, name === game.title ? '' : name) : 0;
  }

  /** A picture a source has (BoxArt.kt): shown in its source's group, the best of each first. */
  function found(search, candidate) {
    if (!box.open || search !== box.search) return;
    box.shown.push(candidate);
    const order = source => { const at = SOURCES.indexOf(groupOf(source)); return at < 0 ? 9 : at; };
    box.shown.sort((a, b) => order(a.source) - order(b.source) || a.rank - b.rank);
    if (!box.picked) box.chosen = 0;
    drawFound();
  }

  const groupOf = source => SOURCES.includes(source) ? source : 'Collections';

  function state(search, source, said) {
    if (!box.open || search !== box.search) return;
    box.states[source] = said;
    drawStates();
    drawFound();
  }

  function drawStates() {
    const states = $b('boxart-states');
    states.textContent = '';
    for (const source of SOURCES) {
      const item = document.createElement('li');
      item.innerHTML = `<span>${source === 'Collections' ? 'Public collections' : source}</span><b>${esc(box.states[source] || '')}</b>`;
      states.append(item);
    }
  }

  function drawFound() {
    const area = $b('boxart-found');
    if (!area) return;
    area.textContent = '';
    let group = '';
    let grid = null;
    box.shown.forEach((one, index) => {
      const heading = one.source;
      if (heading !== group) {
        group = heading;
        const count = box.shown.filter(other => other.source === heading).length;
        const title = document.createElement('h3');
        title.textContent = `${heading} · ${count}`;
        area.append(title);
        grid = document.createElement('div');
        grid.className = 'boxart-grid';
        area.append(grid);
      }
      const cell = document.createElement('button');
      cell.type = 'button';
      cell.className = 'boxart-cell' + (index === box.chosen ? ' on' : '');
      cell.innerHTML = `<span class="boxart-thumb"><img alt="" loading="lazy"></span><span class="boxart-label">${esc(one.label)}</span><span class="boxart-meta">${esc(one.meta)}</span>`;
      const img = cell.querySelector('img');
      img.onload = () => {
        if (!one.meta) { one.meta = `${img.naturalWidth}×${img.naturalHeight}`; cell.querySelector('.boxart-meta').textContent = one.meta; }
      };
      img.onerror = () => {
        // An address a collection does not have: it goes from the list.
        const at = box.shown.indexOf(one);
        if (at < 0) return;
        box.shown.splice(at, 1);
        if (box.chosen === at) box.chosen = box.shown.length ? 0 : -1;
        else if (box.chosen > at) box.chosen--;
        drawFound();
      };
      img.src = one.url;
      cell.onclick = () => { box.chosen = index; box.picked = true; drawFound(); drawFoot(); };
      grid.append(cell);
    });
    if (!box.shown.length) {
      const searching = Object.values(box.states).some(said => said === 'Searching');
      const empty = document.createElement('p');
      empty.className = 'boxart-none';
      empty.textContent = searching ? 'Searching…' : 'No pictures found. Try another name, or search the web.';
      area.append(empty);
    }
    area.querySelector('.boxart-cell.on')?.scrollIntoView({block: 'nearest'});
    drawStates();
    drawFoot();
  }

  function drawFoot() {
    const chosen = box.shown[box.chosen];
    $b('boxart-chosen').textContent = box.web ? (box.picture ? (box.pictureFrom === 'shared' ? 'Shared image' : box.pictureFrom === 'file' ? 'Local file' : 'Pasted image') : '')
      : chosen ? `${chosen.label} from ${chosen.source}` : '';
    $b('boxart-keep').disabled = box.keeping || (box.web ? !box.picture : !chosen);
    $b('boxart-keep').textContent = box.web && box.spine ? 'Use this spine' : 'Use this cover';
    const p = box.pending || {};
    $b('boxart-staged').textContent = p.cover && p.spine ? 'Cover and spine chosen' : p.cover ? 'Cover chosen' : p.spine ? 'Spine chosen' : '';
    $b('boxart-save').disabled = box.keeping || !(p.cover || p.spine);
    $b('boxart-save').textContent = box.keeping ? 'Saving…' : 'Save';
    $b('boxart-back').hidden = !box.web;
    $b('boxart-toweb').hidden = box.web;
    $b('boxart-spinefrom').hidden = box.web;
    $b('boxart-spinefrom').disabled = !chosen;
    $b('boxart-cover-part').classList.toggle('on', !box.spine);
    $b('boxart-spine-part').classList.toggle('on', box.spine);
  }

  /** The browser view frames the spine or the cover, the frame fitted again. */
  function setSpine(on) {
    if (box.spine === on) return;
    box.spine = on;
    if (box.natural) { fitFrame(); drawPicture(); }
    drawFoot();
  }

  /** The chosen found picture, taken into the browser view to frame its spine. */
  function spineFromChosen() {
    const chosen = box.shown[box.chosen];
    if (!chosen) return;
    box.spine = true;
    picture(chosen.url, 'found');
  }

  function showWeb(on) {
    box.web = on;
    $b('boxart-sources').hidden = on;
    $b('boxart-web').hidden = !on;
    drawPicture();
    drawFoot();
  }

  /** A picture brought from the browser (pasted, shared or from a file): framed to the case. */
  function picture(path, from) {
    if (!box.open) {
      say?.('Open a game\'s box art screen first, then share the image');
      return;
    }
    box.picture = path;
    box.pictureFrom = from;
    box.frame = null;
    box.natural = null;
    if (!box.web) showWeb(true);
    const img = $b('boxart-picture').querySelector('img');
    img.onload = () => {
      box.natural = {w: img.naturalWidth, h: img.naturalHeight};
      fitFrame();
      drawPicture();
    };
    img.src = pictureSource(path);
    drawPicture();
    drawFoot();
  }

  function paste(asked) {
    const path = host.boxArtPaste?.() || '';
    if (path && path !== box.picture) picture(path, 'pasted');
    else if (asked && !path) said('No image on the clipboard. Long-press an image in the browser and choose Copy image.');
  }

  /** The largest frame of the case's shape in the picture, in its middle; a sleeve's front at its right. */
  function fitFrame() {
    const {w, h} = box.natural;
    const want = aspect(), own = w / h;
    if (Math.abs(own - want) / want < 0.04) { box.frame = {x: 0, y: 0, w: 1, h: 1}; return; }
    const fw = own > want ? h * want : w, fh = own > want ? h : w / want;
    // A wide sleeve: its front at the right, its spine in the middle.
    const x = !box.spine && own > want * 1.6 ? w - fw : (w - fw) / 2;
    box.frame = {x: x / w, y: (h - fh) / 2 / h, w: fw / w, h: fh / h};
  }

  /** The picture as large as its area lets it be, and the frame on it. */
  function drawPicture() {
    const area = $b('boxart-picture');
    if (!area) return;
    const img = area.querySelector('img'), frame = $b('boxart-frame');
    const has = !!(box.picture && box.natural);
    $b('boxart-empty').hidden = !!box.picture;
    img.hidden = !has;
    frame.hidden = !has;
    if (!has) return;
    const room = area.getBoundingClientRect();
    const scale = Math.min(room.width / box.natural.w, room.height / box.natural.h);
    const w = box.natural.w * scale, h = box.natural.h * scale;
    const left = (room.width - w) / 2, top = (room.height - h) / 2;
    Object.assign(img.style, {left: left + 'px', top: top + 'px', width: w + 'px', height: h + 'px'});
    const f = box.frame;
    Object.assign(frame.style, {left: left + f.x * w + 'px', top: top + f.y * h + 'px', width: f.w * w + 'px', height: f.h * h + 'px'});
    box.shown_scale = {left, top, w, h};
  }

  /** The frame kept inside the picture, at the case's shape: moved by (dx, dy), made `grow` times larger. */
  function moveFrame(dx, dy, grow = 1) {
    if (!box.frame || !box.natural) return;
    const f = box.frame;
    let w = f.w * grow, h = f.h * grow;
    // Never larger than the picture, at the same shape.
    const most = Math.min(1 / w, 1 / h, 1);
    if (most < 1) { w *= most; h *= most; }
    // A smaller frame stops at 12 pixels of the picture on its short side; a move is always taken,
    // as a spine's frame on a small picture is narrower than that from the start.
    if (grow < 1 && Math.min(w * box.natural.w, h * box.natural.h) < 12) return;
    const cx = f.x + f.w / 2 + dx, cy = f.y + f.h / 2 + dy;
    box.frame = {
      x: Math.min(Math.max(cx - w / 2, 0), 1 - w), y: Math.min(Math.max(cy - h / 2, 0), 1 - h), w, h,
    };
    drawPicture();
  }

  /** A finger drags the frame; two pinch it larger or smaller. */
  function frameByTouch(area) {
    let last = null, spread = 0;
    const points = new Map();
    const distance = () => { const [a, b] = [...points.values()]; return Math.hypot(a.x - b.x, a.y - b.y); };
    area.addEventListener('pointerdown', event => {
      if (!box.frame) return;
      // A finger on the second display has no pointer here to hold.
      try { area.setPointerCapture(event.pointerId); } catch (e) { /* told from below.js */ }
      points.set(event.pointerId, {x: event.clientX, y: event.clientY});
      last = {x: event.clientX, y: event.clientY};
      if (points.size === 2) spread = distance();
    });
    area.addEventListener('pointermove', event => {
      if (!points.has(event.pointerId) || !box.shown_scale) return;
      points.set(event.pointerId, {x: event.clientX, y: event.clientY});
      if (points.size === 2) {
        const now = distance();
        if (spread > 0) moveFrame(0, 0, now / spread);
        spread = now;
      } else if (last) {
        moveFrame((event.clientX - last.x) / box.shown_scale.w, (event.clientY - last.y) / box.shown_scale.h);
        last = {x: event.clientX, y: event.clientY};
      }
    });
    const up = event => { points.delete(event.pointerId); last = null; spread = points.size === 2 ? distance() : 0; };
    area.addEventListener('pointerup', up);
    area.addEventListener('pointercancel', up);
    area.addEventListener('wheel', event => { event.preventDefault(); moveFrame(0, 0, event.deltaY < 0 ? 1.05 : 1 / 1.05); }, {passive: false});
  }

  /** The cover or the spine in hand chosen; nothing is written until Save. */
  function keep() {
    if (box.keeping) return;
    const game = box.game;
    if (box.web) {
      if (!box.picture || !box.frame) return;
      const f = box.frame;
      box.pending[box.spine ? 'spine' : 'cover'] = {src: box.picture, x: f.x, y: f.y, w: f.w, h: f.h};
      // The cover may be wanted from the same picture next.
      if (box.spine) setSpine(false);
    } else {
      const chosen = box.shown[box.chosen];
      if (!chosen) return;
      box.pending.cover = {src: chosen.url, x: 0, y: 0, w: 1, h: 1};
    }
    drawFoot();
  }

  /** What was chosen written, the cover first and then the spine; then the next game, or the window goes. */
  function save() {
    if (box.keeping) return;
    const game = box.game, p = box.pending;
    const next = p.cover ? 'cover' : p.spine ? 'spine' : '';
    if (!next) return;
    const f = p[next];
    box.keeping = true;
    if (next === 'spine') host.boxArtKeepSpine?.(game.console, game.id, f.src, f.x, f.y, f.w, f.h);
    else host.boxArtKeep?.(game.console, game.id, f.src, f.x, f.y, f.w, f.h);
    drawFoot();
  }

  /** The cover or the spine kept (its path), or "" when it could not be. */
  function kept(path, spine = false) {
    box.keeping = false;
    if (!box.open) return;
    if (!path) {
      drawFoot();
      said(spine ? 'Couldn\'t save the spine. Check your connection and try again.' : 'Couldn\'t save the cover. Check your connection and try again.');
      return;
    }
    box.kept++;
    if (spine) { box.game.spine = path; box.pending.spine = null; }
    else { box.game.cover = path; box.pending.cover = null; }
    if (box.pending.cover || box.pending.spine) save();
    else advance();
  }

  /** The next game of a run; at its end, or alone, the window goes. */
  function advance() {
    if (box.run && box.at + 1 < box.run.length) {
      box.at++;
      load(box.run[box.at]);
      return;
    }
    close();
  }

  function close() {
    if (!box.open) return;
    box.open = false;
    box.search = -1;
    $b('boxart').hidden = true;
    document.body.classList.remove('boxart-open');
    const count = box.kept;
    box.run = null;
    if (count > 0) {
      window.Front?.reload?.();
      said(count === 1 ? 'Box art saved' : `Box art saved for ${count} games`);
    }
  }

  function said(text) {
    if (typeof say === 'function') say(text);
  }

  /** Arrows through the pictures by rows of the grid. */
  function moveChoice(dx, dy) {
    if (!box.shown.length) return;
    const cells = [...document.querySelectorAll('#boxart-found .boxart-cell')];
    const now = cells[box.chosen];
    if (!now) { box.chosen = 0; drawFound(); return; }
    if (dx) {
      box.chosen = Math.min(Math.max(box.chosen + dx, 0), cells.length - 1);
    } else {
      // The nearest picture above or below.
      const at = now.getBoundingClientRect();
      let best = -1, bestScore = Infinity;
      cells.forEach((cell, index) => {
        const r = cell.getBoundingClientRect();
        if (dy > 0 ? r.top <= at.top + 4 : r.top >= at.top - 4) return;
        const score = Math.abs(r.top - at.top) * 4 + Math.abs(r.left - at.left);
        if (score < bestScore) { bestScore = score; best = index; }
      });
      if (best >= 0) box.chosen = best;
    }
    box.picked = true;
    drawFound();
  }

  /** A key while the window is up (Front.key): every key is its own. */
  function key(name) {
    if (!box.open) return false;
    if (document.activeElement?.tagName === 'INPUT' && name !== 'Escape') return true;
    if (name === 'Escape') {
      if (document.activeElement?.tagName === 'INPUT') document.activeElement.blur();
      else if (box.web) showWeb(false);
      else close();
    } else if (name === 'Enter') {
      keep();
    } else if (name === 'Play') {
      save();
    } else if (name === 'Other') {
      showWeb(!box.web);
    } else if (name === 'Art') {
      // X: the frame between the cover and the spine; in a run's found pictures, the next game.
      if (box.web) setSpine(!box.spine);
      else if (box.run) advance();
      else spineFromChosen();
    } else if (name.startsWith('Arrow')) {
      const dx = name === 'ArrowLeft' ? -1 : name === 'ArrowRight' ? 1 : 0, dy = name === 'ArrowUp' ? -1 : name === 'ArrowDown' ? 1 : 0;
      if (box.web) moveFrame(dx * 0.02, dy * 0.02);
      else moveChoice(dx, dy);
    } else if (name === 'PageUp' || name === 'PageDown') {
      if (box.web) moveFrame(0, 0, name === 'PageDown' ? 1.05 : 1 / 1.05);
    }
    return true;
  }

  addEventListener('resize', () => { if (box.open && box.web) drawPicture(); });

  window.BoxArt = {
    open, close, key, found, state, kept, picture, said,
    get isOpen() { return box.open; },
  };
})();
