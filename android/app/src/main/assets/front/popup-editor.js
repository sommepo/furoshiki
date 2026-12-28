// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The popup's editor (Settings, Popup, Popup editor): the dictionary popup as a game shows it, over a
// screenshot, with its style, font and colours beside it, for all consoles, a console or a game. The
// popup is its own page (shared/popup) in a frame. Every change is kept at once (PopupLayers.kt).
// Loaded after front.js and side.js, whose helpers it uses.

'use strict';

/** The popup's page in a frame, with what host.popupBase gives; `hears` is told what the page says. */
function popupFrame(base, hears) {
  const frame = document.createElement('iframe');
  const name = 'popupHears' + (popupFrame.made = (popupFrame.made || 0) + 1);
  window[name] = text => { const said = JSON.parse(text); setTimeout(() => hears(said)); };
  const before = `<base href="${new URL('../reader/popup/', location.href)}">` +
    `<script>window.readerAndroid = {post: text => parent.${name}(text)};</` + 'script>';
  frame.srcdoc = base.page.replace('<head>', '<head>' + before);
  return frame;
}

/** The stylesheets of a layer (host.popupState) on that page, those it does not have yet (`sent`). */
function dressPopup(page, sent, base, state) {
  for (const [id, css] of [['console', base.console], ['theme', state.theme], ['device', base.device], ['user', state.css]]) {
    if (sent[id] !== css) { page.setStyle(id, css); sent[id] = css; }
  }
}

/**
 * The popup as a game shows it, in `box`: its sample word in the user's own style, no wider than the
 * box. Returns the function that marks its buttons (host.padMarksExample's keys).
 */
function popupExample(box) {
  const base = JSON.parse(host.popupBase()), state = JSON.parse(host.popupState('', ''));
  const normal = state.look.width || 400;
  const sent = {};
  let ready = false, keys = {};
  const draw = () => {
    if (!ready || !frame.isConnected) return;
    const page = frame.contentWindow.Reader, wide = Math.min(normal * state.scale / 100, box.clientWidth);
    frame.style.width = wide + 'px';
    frame.contentDocument.documentElement.style.background = getComputedStyle($('pick-box')).backgroundColor;
    dressPopup(page, sent, base, state);
    page.show({entries: base.sample, corner: base.corner, duplicates: false, markUnknown: base.mark, scale: Math.floor(100 * wide / normal),
      look: {...state.look, fit: base.fits}, still: !!host.reducedMotion?.(), labels: base.labels, pad: true, keys, styles: base.dictionaries});
  };
  const frame = popupFrame(base, said => {
    if (said.type === 'ready') { ready = true; draw(); }
    else if (said.type === 'size') {
      const most = innerHeight * base.height / 100;
      const tall = base.fits ? Math.min(said.fit ?? said.height, most) : Math.min(said.height, Math.max(said.need || 0, most));
      frame.style.height = Math.min(Math.ceil(tall), box.clientHeight) + 'px';
    }
  });
  frame.className = 'popup-example';
  frame.tabIndex = -1;
  frame.setAttribute('aria-hidden', 'true');
  box.append(frame);
  let width = box.clientWidth;
  new ResizeObserver(() => { if (box.clientWidth !== width) { width = box.clientWidth; draw(); } }).observe(box);
  return now => { keys = now || {}; draw(); };
}

(() => {
  const SIZE = {low: 60, high: 200, step: 5}, OPACITY = {low: 30, high: 100, step: 5};
  const WIDTH = 400, GAP = 6; // LookupLayer.kt has the same
  const COLOURS = [['ground', 'Background', 'grounds'], ['text', 'Text', 'texts'], ['highlight', 'Highlight', 'highlights']];
  const BUTTON = {BACK: 4, UP: 19, DOWN: 20, LEFT: 21, RIGHT: 22, A: 96, B: 97, L1: 102, R1: 103, L2: 104, R2: 105, R3: 107, START: 108};
  const none = {url: '', aspect: 16 / 9};
  const it = {open: false, base: null, targets: [], target: 0, state: null, rows: [], at: 1, custom: false,
    shot: none, words: [], word: -1, entries: null, note: '', shots: false, nsfw: false, loading: false, failed: false,
    trying: false, inside: false, opened: false, parts: {}, tall: 60};
  let frame = null, ready = false, sent = {}, asked = 0, sticks = [0, 0, 0], scrolling = 0, repeat = 0;

  const target = () => it.targets[it.target] || {name: 'All consoles', console: '', game: ''};
  const reader = () => ready ? frame.contentWindow.Reader : null;
  const style = () => it.state.styles.find(one => one.value === it.state.style) || it.state.styles[0];
  const colourAt = (key, list) => Math.max(0, list.findIndex(one => one.colour === (it.state.custom[key] || '')));

  function read() {
    it.state = JSON.parse(host.popupState(target().console, target().game));
  }

  /** Keeps one change on the layer in hand. */
  function set(what, value = '') {
    if (!host.setPopup(target().console, target().game, what, String(value))) say("Couldn't save popup settings");
    read();
    draw();
  }

  // ---- The rows ----

  function rowsNow() {
    const now = it.state, offered = now.offered, font = offered.fonts.find(one => one.id === (now.custom.font || '')) || offered.fonts[0];
    const number = (key, title, value, range) => ({key, title, kind: 'number', inside: true, number: {...range, value, said: shown => shown + '%'}});
    const rows = [
      {key: 'scope', title: 'Settings for', value: target().name, kind: 'list'},
      {key: 'style', title: 'Style', value: style().name + (style().changed ? ' · custom' : ''), kind: 'list'},
      {key: 'customise', title: 'Customise', kind: 'nest', open: it.custom},
    ];
    if (it.custom) {
      rows.push({key: 'font', title: 'Font', value: font.name, kind: 'list', inside: true}, number('scale', 'Text size', now.scale, SIZE));
      for (const [key, title, list] of COLOURS) {
        const at = colourAt(key, offered[list]);
        rows.push({key, title, value: offered[list][at].name, kind: 'colours', at, colours: offered[list].map(one => one.shown), inside: true});
      }
      rows.push(number('opacity', 'Opacity', now.opacity, OPACITY));
      if (Object.keys(now.custom).length) rows.push({key: 'reset', title: 'Reset ' + style().name, inside: true});
    }
    if (document.body.classList.contains('pad')) rows.push({key: 'try', title: 'Test with controller', kind: 'box', on: it.trying});
    if (now.own) rows.push({key: 'clear', title: target().game ? "Use the console's settings" : "Use all consoles' settings"});
    if (it.shots) {
      rows.push({key: 'another', title: 'New screenshot', value: it.loading ? 'Loading…' : it.failed ? "Couldn't load" : ''},
        {key: 'nsfw', title: 'Allow NSFW', kind: 'box', on: it.nsfw});
    }
    return rows;
  }

  const show = sideRows($('popup-rows'), {
    take(at) { if (it.trying) setTrying(false); it.at = at; draw(); take(); },
    number(at, value, keep) { it.at = at; change(it.rows[at].key, value, keep); },
    colour(at, index) { it.at = at; colour(it.rows[at].key, index); },
  });

  function draw() {
    const held = it.rows[it.at]?.key;
    it.rows = rowsNow();
    it.at = heldRow(it.rows, held, it.at);
    show(it.rows, it.at);
    popup();
  }

  function change(key, value, keep) {
    if (keep) { set(key, value); return; }
    it.state[key] = value;
    if (key === 'opacity') it.state.look.opacity = value;
    draw();
  }

  function colour(key, index) {
    const list = it.state.offered[COLOURS.find(one => one[0] === key)[2]];
    set(key, list[(index + list.length) % list.length].colour);
  }

  function aim(at) {
    it.target = at;
    it.loading = it.failed = false;
    read();
    draw();
    host.crtPicture(target().console);
  }

  function setNsfw(on) {
    it.nsfw = on;
    // A screenshot that is no longer allowed goes at once, and a safe one is looked for.
    if (host.setCrtNsfw(on)) { keepPicture(null); host.crtPicture(target().console); }
    draw();
  }

  function another() {
    if (it.loading) return;
    it.loading = true;
    it.failed = false;
    host.crtAnother(target().console);
    draw();
  }

  /** Left and right on the row in hand. */
  function step(by) {
    const row = it.rows[it.at], turned = (list, at) => list[(at + by + list.length) % list.length];
    if (row.key === 'scope') aim((it.target + by + it.targets.length) % it.targets.length);
    else if (row.key === 'style') set('style', turned(it.state.styles, it.state.styles.indexOf(style())).value);
    else if (row.key === 'customise') { it.custom = by > 0; draw(); }
    else if (row.key === 'font') {
      const fonts = it.state.offered.fonts;
      set('font', turned(fonts, fonts.findIndex(one => one.id === (it.state.custom.font || ''))).id);
    } else if (row.kind === 'number') {
      const next = numberStep(row.number, row.number.value, by > 0);
      if (next !== row.number.value) set(row.key, next);
    } else if (row.kind === 'colours') colour(row.key, row.at + by);
    else if (row.kind === 'box') take();
  }

  /** A, or a tap on the row. */
  function take() {
    const row = it.rows[it.at];
    if (row.key === 'scope') pick(row.title, it.targets.map(one => one.name), it.target, aim);
    else if (row.key === 'style') {
      pick(row.title, it.state.styles.map(one => one.name + (one.changed ? ' · custom' : '')), it.state.styles.indexOf(style()),
        at => set('style', it.state.styles[at].value));
    } else if (row.key === 'customise') { it.custom = !it.custom; draw(); }
    else if (row.key === 'font') {
      const fonts = it.state.offered.fonts;
      pick(row.title, fonts.map(one => one.name), fonts.findIndex(one => one.id === (it.state.custom.font || '')), at => set('font', fonts[at].id));
    } else if (row.key === 'reset' || row.key === 'clear') set(row.key);
    else if (row.kind === 'number') $('popup-rows').children[it.at]?.querySelector('.stepper-value')?.click();
    else if (row.key === 'try') setTrying(!it.trying);
    else if (row.key === 'another') another();
    else if (row.key === 'nsfw') setNsfw(!it.nsfw);
  }

  // ---- The screenshot and its words ----

  /** Where the picture stands in the view, as large as fits. */
  function pictureBox() {
    const room = $('popup-view').getBoundingClientRect(), width = Math.min(room.width, room.height * it.shot.aspect);
    return {left: (room.width - width) / 2, top: (room.height - width / it.shot.aspect) / 2, width, height: width / it.shot.aspect,
      room: {width: room.width, height: room.height}};
  }

  function keepPicture(address, lines, square, console = target().console) {
    if (console !== target().console) return; // another console was chosen meanwhile
    it.words = [];
    it.word = -1;
    it.entries = null;
    it.note = '';
    if (!address) { it.shot = none; place(); return; }
    const image = $('popup-shot');
    image.onload = () => {
      const shape = image.naturalWidth / image.naturalHeight;
      // A home console's pixels are not square: its picture is a television's.
      it.shot = {url: address, aspect: square || shape > 1.6 ? shape : 4 / 3};
      it.loading = false;
      if (!it.open) return;
      place();
      draw();
      host.findPopupWords(target().console, target().game);
    };
    image.src = address;
  }

  function choose(index) {
    it.word = index;
    it.entries = index < 0 ? null : JSON.parse(host.popupEntries(index));
    place();
  }

  /** The word that way: the next along the text, or the nearest one on another line. */
  function stepWord(across, down) {
    let next = -1;
    if (it.word < 0) next = 0;
    else if (across) next = it.word + across;
    else {
      const from = it.words[it.word], middle = box => [box[0] + box[2] / 2, box[1] + box[3] / 2];
      let best = 0;
      it.words.forEach((box, at) => {
        const along = (middle(box)[1] - middle(from)[1]) * down, far = along * 4 + Math.abs(middle(box)[0] - middle(from)[0]);
        if (along >= from[3] / 2 && (next < 0 || far < best)) { next = at; best = far; }
      });
    }
    if (next >= 0 && next < it.words.length) choose(next);
  }

  // ---- The popup ----

  /** The popup's page in a frame of its own; it says "ready" when its script has run. */
  function makeFrame() {
    ready = false;
    sent = {};
    frame = popupFrame(it.base, hear);
    frame.id = 'popup-frame';
    $('popup-view').insertBefore(frame, $('popup-note'));
  }

  function hear(said) {
    if (!it.open) return;
    if (said.type === 'ready') {
      ready = true;
      frame.contentDocument.documentElement.classList.add('blur-behind');
      popup();
    } else if (said.type === 'parts') it.parts = said;
    else if (said.type === 'opened') { it.opened = said.on; note(); }
    else if (said.type === 'size') {
      const height = $('popup-view').clientHeight * it.base.height / 100;
      it.tall = Math.ceil(it.base.fits ? Math.min(said.fit ?? said.height, height) : Math.min(said.height, Math.max(said.need || 0, height)));
      place(true);
    }
  }

  /** The picture, the marks of its words, and the popup beside the word in hand. */
  function place(sizeOnly) {
    if (!it.open) return;
    const box = pictureBox(), shot = $('popup-shot'), px = value => value + 'px';
    if (!sizeOnly) {
      shot.hidden = !it.shot.url;
      Object.assign(shot.style, {left: px(box.left), top: px(box.top), width: px(box.width), height: px(box.height)});
      $('popup-words').replaceChildren(...it.words.map((word, at) => {
        const mark = document.createElement('i');
        Object.assign(mark.style, {left: px(box.left + word[0] * box.width), top: px(box.top + word[1] * box.height),
          width: px(word[2] * box.width), height: px(word[3] * box.height)});
        mark.classList.toggle('now', at === it.word);
        mark.onclick = () => choose(at);
        return mark;
      }));
    }
    if (!frame || !it.state) return;
    // Without a word, where a line of text mostly stands.
    const word = it.words[it.word] || [.3, .74, .1, .04];
    const top = box.top + word[1] * box.height, foot = top + word[3] * box.height;
    const above = top - 2 * GAP, below = box.room.height - foot - 2 * GAP, up = it.tall <= above || above >= below;
    const width = Math.min(box.room.width - 2 * GAP, it.state.look.width || WIDTH), height = Math.max(40, Math.min(it.tall, up ? above : below));
    const left = Math.max(GAP, Math.min(box.left + word[0] * box.width - 10, box.room.width - width - GAP)), at = up ? top - GAP - height : foot + GAP;
    Object.assign(frame.style, {left: px(left), top: px(at), width: px(width), height: px(height)});
    if (!ready) return;
    // The picture behind it is in its page too: the popup is see-through, and blurs what it stands on.
    const root = frame.contentDocument.documentElement.style;
    root.background = it.shot.url ? `url("${it.shot.url}") ${box.left - left}px ${box.top - at}px / ${box.width}px ${box.height}px no-repeat` : 'none';
    if (!sizeOnly) popup();
  }

  /** The popup drawn with what is set, on the next frame. */
  function popup() {
    note();
    if (asked || !it.open) return;
    asked = requestAnimationFrame(() => {
      asked = 0;
      const page = reader(), now = it.state;
      if (!page || !it.open) return;
      dressPopup(page, sent, it.base, now);
      const model = {entries: it.entries || it.base.sample, corner: it.base.corner, duplicates: false, markUnknown: it.base.mark, scale: now.scale,
        look: {...now.look, fit: it.base.fits}, still: !!host.reducedMotion?.(), labels: it.base.labels, pad: it.trying, keys: it.base.keys};
      if (!sent.dictionaries) { model.styles = it.base.dictionaries; sent.dictionaries = true; }
      const text = JSON.stringify(model);
      if (text === sent.model) return; // a row in hand changed, nothing of the popup
      sent.model = text;
      it.parts = {};
      it.opened = false;
      page.show(JSON.parse(text));
    });
  }

  function note() {
    const keys = it.base?.keys || {}, enter = (it.inside ? `${keys.into}: back to text` : `${keys.into}: enter popup`);
    $('popup-note').textContent = it.note || (!it.trying ? '' : it.opened ? `${enter} · ${keys.back}: collapse`
      : it.inside ? enter : `${enter} · ${keys.back}: back to settings`);
  }

  // ---- With the controller, as in a game ----

  function setTrying(on) {
    it.trying = on;
    // Without words to go between, the popup has the buttons at once.
    it.inside = on && !it.words.length;
    clearInterval(repeat);
    sticks = [0, 0, 0];
    reader()?.stick(0, 0);
    reader()?.setInside(it.inside);
    host.tryPopup(on);
    $('popup-editor').classList.toggle('trying', on);
    if (on && it.word < 0 && it.words.length) choose(0);
    draw();
  }

  function pad(code, down) {
    const page = reader();
    if (!page) return;
    clearInterval(repeat);
    if (code === BUTTON.B) { if (down) page.morePress(); else page.moreRelease(); return; }
    if (!down) return;
    const ways = {[BUTTON.LEFT]: [-1, 0], [BUTTON.RIGHT]: [1, 0], [BUTTON.UP]: [0, -1], [BUTTON.DOWN]: [0, 1]};
    if (code === BUTTON.BACK) setTrying(false);
    else if (code === BUTTON.A) {
      if (it.opened) page.collapse();
      else if (it.inside && it.words.length) leaveOrEnter();
      else setTrying(false);
    } else if (code === BUTTON.R3) { if (it.words.length) leaveOrEnter(); }
    else if (ways[code]) {
      const [across, along] = ways[code];
      if (it.inside) { if (across) page.kanjiStep(across); else page.entry(along); return; }
      stepWord(across, along);
      const again = () => { if (it.trying && !it.inside) stepWord(across, along); };
      repeat = setTimeout(() => { repeat = setInterval(again, 170); }, 380);
    } else if (code === BUTTON.L1 || code === BUTTON.R1) {
      const by = code === BUTTON.L1 ? -1 : 1;
      if (by < 0 ? it.parts.before : it.parts.after) page.part(by);
      else if (it.inside) page.tab(by);
      else stepWord(by, 0);
    } else if (code === BUTTON.L2 || code === BUTTON.R2) page.tab(code === BUTTON.L2 ? -1 : 1);
    else if (code === BUTTON.START && it.inside) page.pick();
  }

  function leaveOrEnter() {
    it.inside = !it.inside;
    reader()?.stick(0, 0);
    reader()?.setInside(it.inside);
    note();
  }

  /** The sticks: one scrolls the popup, the other goes from word to word inside its meanings. */
  function stick(leftY, rightX, rightY) {
    sticks = [leftY, rightX, rightY];
    if (it.inside) reader()?.stick(rightX, rightY);
    if (!scrolling) scrolling = requestAnimationFrame(scroll);
  }

  function scroll() {
    const by = it.inside ? sticks[0] : sticks[2];
    scrolling = it.trying && Math.abs(by) >= .25 ? requestAnimationFrame(scroll) : 0;
    if (scrolling) reader()?.scrollBy(Math.trunc(by * Math.abs(by) * 26));
  }

  const mapPad = window.Front.pad;
  window.Front.pad = (code, down) => it.trying ? pad(Number(code), !!down) : mapPad?.(code, down);

  // ---- Opening, keys ----

  function open() {
    try {
      it.base = JSON.parse(host.popupBase());
      const all = JSON.parse(host.popupTargets());
      it.targets = all.targets;
      it.target = all.at;
      read();
    } catch (e) { console.error(e); say("Couldn't open the popup editor"); return; }
    it.shots = !!host.crtScreenshots?.();
    it.nsfw = !!host.crtNsfw?.();
    Object.assign(it, {open: true, at: 1, rows: [], custom: false, shot: none, words: [], word: -1, entries: null, note: '',
      loading: false, failed: false, trying: false, inside: false, opened: false, parts: {}, tall: 60});
    $('popup-editor').hidden = false;
    $('popup-editor').classList.remove('trying');
    makeFrame();
    draw();
    place();
    host.crtPicture(target().console);
    fresh($('popup-editor'), 'fresh-page');
  }

  function close() {
    if (it.trying) setTrying(false);
    it.open = ready = false;
    $('popup-editor').hidden = true;
    frame?.remove();
    frame = null;
    $('popup-shot').removeAttribute('src');
    rebuild();
    // Opened from the native Popup page: back to it.
    if (state.fromPopup) { state.fromPopup = false; host.open('settings:POPUP'); }
  }

  addEventListener('resize', () => requestAnimationFrame(() => place()));
  $('popup-back').onclick = close;

  window.PopupEditor = {
    get open() { return it.open; },
    show: open,
    picture: keepPicture,
    noPicture() { it.loading = false; it.failed = true; draw(); },
    /** The words of the screenshot: their boxes, the one to begin with, and why there are none. */
    words(boxes, best, why, console) {
      if (!it.open || console !== target().console) return;
      it.words = boxes;
      it.note = why;
      choose(best);
      note();
    },
    sticks: stick,
    key(name) {
      if (name === 'Escape' || name === 'Backspace') close();
      else if (name === 'ArrowUp' || name === 'ArrowDown') {
        it.at = Math.max(0, Math.min(it.rows.length - 1, it.at + (name === 'ArrowUp' ? -1 : 1)));
        draw();
      } else if (name === 'ArrowLeft' || name === 'ArrowRight') step(name === 'ArrowLeft' ? -1 : 1);
      else if (name === 'Enter') take();
    },
  };
})();
