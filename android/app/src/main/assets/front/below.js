// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The second display of a handheld with two. The first display's page makes everything; the second
// runs the same document (index.html#lower) and shows a copy of the parts a finger needs: the game
// in hand, a page's rows, a list or a question that is open, a page that covers the window. A touch
// there is told to the first display's page, which gives it to the element the copy was made from.
//
// So a row, a list or a page added to the first display's page is on the second one too, with the
// same styles, and nothing is written for it here. What is only the second display's is in hand.js
// (the bar, the game in hand, the Statistics page's controls), made on the first display's page as well.
// Loaded after front.js and the pages, whose helpers it uses.

'use strict';

/** Pages that cover the window: whichever is not hidden is the second display's too. */
const COVERS = ['boxart', 'map', 'history', 'crt', 'popup-editor'];
/** Every part that may be copied, by its element's id. */
const COPIED = ['handbar', 'handplay', 'handhead', 'hand', 'groups', 'rows', 'letters', ...COVERS, 'pick', 'say'];
/** Not copied: the live preview of a page (the first display shows it large) and framed documents. */
const LEFT_OUT = '.side-view, iframe, canvas, video';
/** Body classes the second display takes over: how a controller is used, not the window's shape. */
const TAKEN = ['pad', 'in-rows', 'neo-light'];

// ---- The first display's page: what the second shows ----

const Below = {
  sent: '',
  asked: 0,
  /** When a finger last did something on the second display. */
  touched: -1e9,

  on: () => !LOWER && !!host.lower && document.body.classList.contains('two'),

  /** Whether what opens now was asked for on the second display. */
  asking: () => Below.on() && performance.now() - Below.touched < 2500,

  /** The pane of the page in sight: its name, its parts, and where it lies among the others. */
  pane() {
    const cover = COVERS.find(id => $(id) && !$(id).hidden);
    const current = page(), place = Math.max(places().findIndex(one => one.on), 0) * 10;
    if (cover) return {name: cover, id: cover, parts: [cover], order: place + 5};
    if (current.shelf || current.view === 'stats') return {name: 'hand', id: 'hand:' + (current.shelf ? 'shelf' : 'stats'), parts: ['hand'], order: place};
    if (current.groups && state.pane !== 'rows') return {name: 'groups', id: 'groups', parts: ['groups'], order: place};
    const inside = !!current.groups || !!current.line;
    return {name: 'rows', id: 'rows:' + current.key + ':' + (current.group || current.line || ''), parts: ['handhead', 'rows', 'letters'], order: place + (inside ? 1 : 0) + (current.key === 'consoles' ? 1 : 0)};
  },

  /** An element's content as text, with a mark in the place of what is not copied so that the places of the others hold. */
  content(element) {
    // What is typed in a field is not in its markup.
    for (const field of element.querySelectorAll('input')) if (field.getAttribute('value') !== field.value) field.setAttribute('value', field.value);
    if (!element.querySelector(LEFT_OUT)) return element.innerHTML;
    const copy = element.cloneNode(true);
    for (const one of copy.querySelectorAll(LEFT_OUT)) one.replaceWith(Object.assign(document.createElement('i'), {hidden: true}));
    return copy.innerHTML;
  },

  /** Asks for the second display to be drawn again, once for everything that changes in a frame. */
  draw() {
    if (Below.asked || !Below.on()) return;
    Below.asked = requestAnimationFrame(() => { Below.asked = 0; Below.send(); });
  },

  send() {
    if (!Below.on() || !state.pages?.length) return;
    const pane = Below.pane(), parts = {};
    for (const id of ['handbar', 'handplay', ...pane.parts, 'pick', 'say']) {
      const element = $(id);
      if (!element) continue;
      const hidden = element.hidden;
      parts[id] = {hidden, look: element.className, held: hidden ? '' : Below.content(element)};
    }
    // The theme's colours and everything else kept in the page's variables, but its own measures.
    const style = document.documentElement.style, colours = {};
    for (const name of style) if (name.startsWith('--') && !['--s', '--t', '--keyboard'].includes(name)) colours[name] = style.getPropertyValue(name);
    const playing = state.playing && state.games.find(one => one.path === state.playing.path);
    const text = JSON.stringify({
      pane: pane.name, id: pane.id, order: pane.order, parts, colours,
      size: textSizeIndex(), still: reduceMotion(), background: backgroundShown(),
      body: TAKEN.filter(name => document.body.classList.contains(name)),
      main: ['listed', 'shelf'].filter(name => $('main').classList.contains(name)),
      playing: playing ? shelfName(playing) : '',
    });
    if (text === Below.sent) return;
    Below.sent = text;
    host.lower(text);
  },

  /** Watches the parts: whatever changes them, the second display follows. */
  watch() {
    const seen = new MutationObserver(() => Below.draw());
    for (const id of COPIED) {
      const element = $(id);
      if (element) seen.observe(element, {attributes: true, childList: true, characterData: true, subtree: true});
    }
    seen.observe(document.documentElement, {attributes: true, attributeFilter: ['style', 'class']});
  },

  /** The element a copy was made from: its part's id, then its place among its parents' children. */
  find(at) {
    const [id, ...way] = at;
    let element = COPIED.includes(id) ? $(id) : null;
    for (const index of way) element = element?.children[index];
    return element || null;
  },

  /**
   * What a finger did on the copy: `on` the element, `did` the event, `said` the element's words as
   * the second display had them. A page that has changed since is not touched in the wrong place.
   */
  touch({on, did, x, y, wide, tall, value, key, said, tag}) {
    const element = Below.find(on);
    if (!element || element.tagName !== tag || (did === 'click' && wordsOf(element) !== said)) {
      if (did === 'click') { Below.sent = ''; Below.draw(); }
      return;
    }
    Below.touched = performance.now();
    const box = element.getBoundingClientRect();
    const where = {bubbles: true, cancelable: true, clientX: box.width ? box.left + x * box.width : x * wide, clientY: box.height ? box.top + y * box.height : y * tall};
    if (did === 'input') {
      element.value = value;
      element.dispatchEvent(new Event('input', {bubbles: true}));
    } else if (did === 'keydown') element.dispatchEvent(new KeyboardEvent('keydown', {key, bubbles: true, cancelable: true}));
    else if (did === 'blur') element.dispatchEvent(new FocusEvent('blur'));
    else if (did === 'click') element.dispatchEvent(new MouseEvent('click', where));
    else element.dispatchEvent(new PointerEvent(did, {...where, pointerId: 0, pointerType: 'touch', isPrimary: true}));
    Below.draw();
  },
};
window.Below = Below;

/** An element's words, enough of them to know it again. */
const wordsOf = element => element.textContent.trim().slice(0, 60);

/**
 * Puts the cursor in a field that has just come up. Asked for on the second display, the field there
 * takes it (and the keyboard) and this one follows what is typed.
 */
function takeFocus(field, all) {
  if (Below.asking()) {
    field.setAttribute('value', field.value);
    field.dataset.typing = all ? 'all' : 'end';
    Below.draw();
    return;
  }
  field.focus();
  if (all) field.select();
}

// ---- The second display's page ----

/** Makes the children of `at` those of `to`, keeping every element that is still the same one. */
function morph(at, to) {
  const now = [...at.childNodes], next = [...to.childNodes];
  next.forEach((one, index) => {
    const old = now[index];
    if (!old) { at.append(one); return; }
    if (old.nodeType !== one.nodeType || old.nodeName !== one.nodeName || (old.dataset?.key || '') !== (one.dataset?.key || '')) { old.replaceWith(one); return; }
    if (old.nodeType !== 1) { if (old.data !== one.data) old.data = one.data; return; }
    for (const {name} of [...old.attributes]) if (!one.hasAttribute(name)) old.removeAttribute(name);
    for (const {name, value} of one.attributes) if (old.getAttribute(name) !== value) old.setAttribute(name, value);
    if (old.nodeName === 'INPUT' && old !== document.activeElement && old.value !== (one.getAttribute('value') || '')) old.value = one.getAttribute('value') || '';
    // An SVG's drawing never changes on its own.
    if (old.namespaceURI === one.namespaceURI && old.nodeName !== 'svg' || old.innerHTML !== one.innerHTML) morph(old, one);
  });
  for (const old of now.slice(next.length)) old.remove();
}

const Lower = {
  shown: null,
  /**
   * What the first display's page shows, and whether something else is in front there (another app):
   * then this is the clock, the game held and the device's keys (away.js).
   */
  tell(json, away) {
    if (json) Lower.show(json);
    const was = document.body.classList.contains('away');
    document.body.classList.toggle('away', !!away);
    if (away && !was) window.Away?.open();
    Lower.status();
  },
  status() {
    // The second display's page beside the shelf (a Presentation) has no device figures to give.
    if (host.status && document.body.classList.contains('away')) window.Away?.draw();
  },

  show(json) {
    const next = JSON.parse(json), before = Lower.shown;
    if (!next.parts) return;
    Lower.shown = next;
    if (window.lowerStill !== next.still) { window.lowerStill = next.still; applyMotion(); }
    if (window.lowerTextSize !== next.size) { window.lowerTextSize = next.size; fit(); }
    const root = document.documentElement.style;
    for (const [name, value] of Object.entries(next.colours)) root.setProperty(name, value);
    const look = next.background + next.colours['--ground'];
    if (look !== Lower.look) { Lower.look = look; Tea.show(next.background, () => true); }
    for (const name of TAKEN) document.body.classList.toggle(name, next.body.includes(name));
    for (const name of ['listed', 'shelf']) $('main').classList.toggle(name, next.main.includes(name));

    const turned = !before || before.id !== next.id;
    document.body.dataset.pane = next.pane;
    const sheetWas = !$('pick').hidden;
    for (const id of COPIED) {
      const part = next.parts[id];
      let element = $(id);
      // The box art window is made by its script the first time it opens.
      if (!element && part) { element = Object.assign(document.createElement('div'), {id}); document.body.append(element); }
      if (!element) continue;
      const hidden = !part || part.hidden;
      if (id === 'pick' && hidden) { if (sheetWas) sink(element); continue; }
      element.hidden = hidden;
      if (hidden) continue;
      if (element.className !== part.look) element.className = part.look;
      const made = document.createElement('template');
      made.innerHTML = part.held;
      const cardWas = id === 'hand' ? element.querySelector('.hcard')?.dataset.key : '';
      morph(element, made.content);
      if (id === 'hand') Lower.cardIn(element, cardWas, turned);
    }
    if (turned && before) {
      // Another page comes in from the side it lies on: further in from the right, back from the left.
      slideIn($('main'), next.order >= before.order ? 1 : -1);
      for (const id of COVERS) if (next.pane === id && before.pane !== id) slideIn($(id), 1);
      $('rows').scrollTop = 0;
      if (next.pane === 'groups') $('groups').querySelector('.on')?.scrollIntoView({block: 'nearest'});
    }
    // A controller's row in sight; a finger scrolls this display itself.
    if (next.body.includes('pad')) for (const id of ['pick-rows', 'rows', 'groups', 'crt-rows', 'popup-rows', 'map-rows']) $(id)?.querySelector('.on')?.scrollIntoView({block: 'nearest'});
    Lower.type();
    fitWords();
  },

  /** Another game in hand: its card comes in from the side it lies on. */
  cardIn(hand, was, turned) {
    const card = hand.querySelector('.hcard');
    if (!card || turned || !was || was === card.dataset.key) return;
    slideIn(card, Number(card.dataset.at) >= Number(Lower.cardAt ?? 0) ? 1 : -1);
    Lower.cardAt = card.dataset.at;
  },

  /** A field that has just come up here takes the cursor and the keyboard. */
  type() {
    const field = document.querySelector('[data-typing]');
    if (!field || field === Lower.field) { if (!field) Lower.field = null; return; }
    Lower.field = field;
    field.focus();
    if (field.dataset.typing === 'all') field.select();
    host.typing?.(true);
  },
};
window.Lower = Lower;

/** The summary and the last line keep whole lines in the height the card leaves them; a short card has one line of the last. */
function fitWords() {
  for (const card of document.querySelectorAll('.hcard')) {
    const text = card.querySelector('.htext');
    card.classList.remove('tight');
    card.classList.toggle('tight', !card.classList.contains('whole') && text.scrollHeight > text.clientHeight + 1);
  }
  for (const words of document.querySelectorAll('.hcard:not(.whole) .hsum')) {
    const line = parseFloat(getComputedStyle(words).lineHeight) || 20;
    const lines = Math.floor((words.clientHeight + 2) / line);
    words.classList.toggle('none', lines < 1);
    words.firstElementChild.style.webkitLineClamp = String(Math.max(1, lines));
  }
}

if (!LOWER) {
  Below.watch();
} else {
  /** Which part an element is in, and its way there; null outside the parts. */
  const wayTo = element => {
    const way = [];
    for (let one = element; one && one !== document.body; one = one.parentElement) {
      if (COPIED.includes(one.id)) return [one.id, ...way];
      way.unshift([...one.parentElement.children].indexOf(one));
    }
    return null;
  };
  const told = (event, did, more = {}) => {
    if (document.body.classList.contains('away')) return;
    const element = event.target, on = element.nodeType === 1 ? wayTo(element) : null;
    if (!on) return;
    const box = element.getBoundingClientRect();
    host.remote('touch:' + JSON.stringify({on, did, tag: element.tagName, wide: Math.round(box.width), tall: Math.round(box.height),
      x: (event.clientX - box.left) / Math.max(1, box.width) || 0, y: (event.clientY - box.top) / Math.max(1, box.height) || 0, ...more}));
  };
  let start = null, swiped = false;
  addEventListener('pointerdown', event => {
    swiped = false;
    start = {x: event.clientX, y: event.clientY, card: !!event.target.closest?.('.hcard'), drags: getComputedStyle(event.target).touchAction === 'none', on: event.target};
    told(event, 'pointerdown');
  }, true);
  addEventListener('pointermove', event => { if (start?.drags) told({...pointOf(event), target: start.on}, 'pointermove'); }, true);
  addEventListener('pointerup', event => {
    const from = start;
    start = null;
    if (from?.card) {
      // Along the shelf: the card follows the finger to the next game, or the one before.
      const across = event.clientX - from.x;
      if (Math.abs(across) > 46 && Math.abs(across) > 1.6 * Math.abs(event.clientY - from.y)) {
        swiped = true;
        host.remote('along:' + (across < 0 ? 1 : -1));
      }
    }
    told(event, 'pointerup');
  }, true);
  addEventListener('pointercancel', event => { start = null; told(event, 'pointercancel'); }, true);
  addEventListener('click', event => {
    if (swiped) { swiped = false; event.stopPropagation(); return; }
    // A letter goes along the list here; the first display's list follows its own.
    const letter = event.target.closest?.('[data-row]');
    if (letter) $('rows').children[Number(letter.dataset.row)]?.scrollIntoView({block: 'start'});
    if (event.target.tagName !== 'INPUT') told(event, 'click', {said: wordsOf(event.target)});
  }, true);
  addEventListener('input', event => told(event, 'input', {value: event.target.value}), true);
  addEventListener('keydown', event => {
    if (event.target.tagName !== 'INPUT') return;
    if (event.key === 'Enter' || event.key === 'Escape') { told(event, 'keydown', {key: event.key}); event.target.blur(); }
  }, true);
  addEventListener('focusin', event => { if (event.target.tagName === 'INPUT') host.typing?.(true); });
  addEventListener('focusout', event => {
    if (event.target.tagName !== 'INPUT') return;
    host.typing?.(false);
    told(event, 'blur');
  });
  const pointOf = event => ({clientX: event.clientX, clientY: event.clientY});

  fit();
  addEventListener('resize', () => { fit(); fitWords(); });
  document.fonts?.ready.then(fitWords);
  (function onTheSecond() {
    tick();
    setTimeout(onTheSecond, 1000 - Date.now() % 1000 + 5);
  })();
  setInterval(Lower.status, 15000);
  // What the first display's page shows now: this one may have come after it was last told.
  host.remote?.('whole');
}
