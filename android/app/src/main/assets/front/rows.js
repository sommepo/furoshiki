// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The rows of the pages that are lists (Settings, a core's settings, Apps, System), as rows.css
// draws them: a name, its value, and at the right the sign of what a tap does. The groups of
// Settings beside them where the page is wide enough, else a title line with the way back over
// them. Loaded before front.js, whose state and helpers it uses when it is called.

'use strict';

/**
 * What a row's `kind` puts at its right:
 *   'switch'  on or off (`on`)             'open'  opens another screen: a half arrow, as the way back there has
 *   'list'    opens a list of values       'nest'  opens its rows under it (`nest`: open or shut)
 *   'number'  a value between − and + (`number`: value, low, high, step, said, write)
 *   'box'     opens a small box over this page, with the sign of a list
 * Without a kind the row does something at once, or only says something.
 */
const SIGNS = {
  open: '<svg class="sign go" viewBox="0 0 28 10" aria-hidden="true"><path d="M0 8.8h26.3L18 1"/></svg>',
  list: '<svg class="sign down" viewBox="0 0 14 8" aria-hidden="true"><path d="M.6 1.2 7 6l6.4-4.8"/></svg>',
  find: '<svg class="sign" viewBox="0 0 16 16" aria-hidden="true"><circle cx="6.8" cy="6.8" r="4.6"/><path d="m10.3 10.3 4 4"/></svg>',
  undo: '<svg class="sign" viewBox="0 0 16 16" aria-hidden="true"><path d="M3 6.2h6.6a3.4 3.4 0 0 1 0 6.8H6M5.8 3 2.6 6.2l3.2 3.2"/></svg>',
};

/** Whichever of two colours (#rrggbb) is easier to see on a third; '' where one is missing. */
function clearerOn(ground, first, second) {
  const light = colour => {
    const parts = /^#(..)(..)(..)$/.exec(colour || '');
    if (!parts) return NaN;
    const [r, g, b] = parts.slice(1).map(part => parseInt(part, 16) / 255).map(one => one <= .03928 ? one / 12.92 : ((one + .055) / 1.055) ** 2.4);
    return .2126 * r + .7152 * g + .0722 * b;
  };
  const contrast = colour => { const [low, high] = [light(ground), light(colour)].sort((a, b) => a - b); return (high + .05) / (low + .05); };
  if (isNaN(contrast(first)) || isNaN(contrast(second))) return '';
  return contrast(first) >= contrast(second) ? first : second;
}

/** The switch: a square that stands at the left, and at the right on the accent when it is on. */
function squareSwitch(on) {
  const box = document.createElement('i');
  box.className = 'square-switch' + (on ? ' on' : '');
  return box;
}

/** A number without the noise of adding tenths. */
const tidy = value => Number(Number(value).toFixed(4));

/**
 * The value one step from `now`, never past `low` or `high`. From between two steps it goes to the
 * next one, so that none is skipped.
 */
function numberStep({low, high, step = 1}, now, up) {
  const from = (now - low) / step, near = Math.round(from), at = Math.abs(from - near) < 1e-6 ? near : from;
  const to = up ? Math.floor(at) + 1 : Math.ceil(at) - 1;
  return tidy(Math.min(high, Math.max(low, low + to * step)));
}

/** The allowed value nearest to what was typed, or null for something that is no number. */
function numberTyped({low, high, step = 1}, text) {
  const said = String(text).normalize('NFKC').replace(',', '.').match(/-?\d+(\.\d+)?/);
  if (!said) return null;
  const inside = Math.min(high, Math.max(low, Number(said[0])));
  return tidy(Math.min(high, low + Math.round((inside - low) / step) * step));
}

/** A tap calls `act` once; held, the button calls it again and again, faster after a while. `end` when it is let go. */
function holdToRepeat(button, act, end) {
  let timer = 0, times = 0;
  const again = () => { times++; act(); timer = setTimeout(again, times > 12 ? 40 : 90); };
  const stop = () => {
    clearTimeout(timer);
    timer = 0;
    if (times) end();
  };
  button.addEventListener('pointerdown', event => {
    if (event.button > 0) return;
    times = 0;
    timer = setTimeout(again, 420);
  });
  button.addEventListener('pointerup', stop);
  // Taken by the page's scrolling, or moved off: what was stepped so far is kept.
  for (const name of ['pointercancel', 'pointerleave']) button.addEventListener(name, () => { if (timer) stop(); });
  button.addEventListener('click', event => {
    event.stopPropagation();
    if (times) { times = 0; return; }
    act();
    end();
  });
  button.addEventListener('contextmenu', event => event.preventDefault());
}

/**
 * − value +. The value follows a held button by itself; it is written when the button is let go.
 * With `live` the number is told each step too, for a page with a preview, and `renew` gives a
 * stepper that stays the value kept elsewhere.
 */
function stepper(number, name) {
  const box = document.createElement('span');
  box.className = 'stepper';
  const button = (sign, label) => Object.assign(document.createElement('button'), {type: 'button', textContent: sign, ariaLabel: label + ' ' + name, tabIndex: -1});
  const less = button('−', 'Decrease'), more = button('+', 'Increase');
  const value = document.createElement('span');
  value.className = 'stepper-value';
  let now = Number(number.value);
  const show = () => {
    value.textContent = number.said(now);
    less.classList.toggle('end', now <= number.low);
    more.classList.toggle('end', now >= number.high);
  };
  const by = up => () => { now = numberStep(number, now, up); show(); number.live?.(now); };
  const keep = () => { if (number.live || now !== Number(number.value)) number.write(now); };
  holdToRepeat(less, by(false), keep);
  holdToRepeat(more, by(true), keep);
  value.onclick = event => { event.stopPropagation(); typeNumber(value, number, now); };
  box.append(less, value, more);
  box.renew = next => { number.value = next; now = Number(next); if (!value.querySelector('input')) show(); };
  show();
  return box;
}

/** The number typed in its place: Enter or leaving it keeps the nearest one allowed, Escape the old one. */
function typeNumber(place, number, now) {
  const field = document.createElement('input');
  field.type = 'text';
  field.inputMode = Number.isInteger(number.step || 1) ? 'numeric' : 'decimal';
  field.value = String(now);
  field.enterKeyHint = 'done';
  let done = false;
  const end = keep => {
    if (done) return;
    done = true;
    state.typing = null;
    const typed = keep ? numberTyped(number, field.value) : null;
    field.remove();
    place.textContent = number.said(typed ?? now);
    if (typed !== null && typed !== Number(number.value)) number.write(typed);
  };
  state.typing = {keep: () => end(true), leave: () => end(false)};
  field.onblur = () => end(true);
  field.onclick = event => event.stopPropagation();
  field.onkeydown = event => {
    event.stopPropagation();
    if (event.key === 'Enter') end(true);
    if (event.key === 'Escape') end(false);
  };
  place.textContent = '';
  place.append(field);
  takeFocus(field, true);
}

/** A row of a list page. */
function listRow(row, index, on) {
  const item = document.createElement('li');
  item.className = 'row set' + (on ? ' on' : '') + (row.kind ? ' ' + row.kind : '') + (row.idle ? ' idle' : '') + (row.section ? ' section' : '')
    + (row.nest === 'child' || row.nest === 'last' ? ' inside' : '') + (row.found ? ' found' : '');
  item.setAttribute('role', row.kind === 'switch' ? 'switch' : row.act ? 'button' : 'listitem');
  if (row.kind === 'switch') item.setAttribute('aria-checked', String(!!row.on));
  if (row.kind === 'nest') item.setAttribute('aria-expanded', String(row.nest === 'open'));
  if (row.idle) item.setAttribute('aria-disabled', 'true');
  const name = document.createElement('span');
  name.className = 'name';
  // A long compound may be broken between its parts and nowhere else: RetroAchievements.
  putText(name, (row.title || '').replace(/\S{13,}/g, word => word.replace(/([a-z])([A-Z])/g, '$1\u200b$2')));
  if (row.section) name.dataset.name = name.textContent;
  // The first row of a part has the part's name over it.
  if (row.head) {
    item.classList.add('headed');
    item.append(Object.assign(document.createElement('em'), {textContent: row.head}));
  }
  if (row.icon !== undefined) {
    const icon = document.createElement('i');
    icon.className = 'icon';
    if (row.icon) icon.append(Object.assign(document.createElement('img'), {src: pictureSource(row.icon), alt: '', loading: 'lazy'}));
    item.append(icon);
  }
  item.append(name);
  // Only a value that was changed has this: its way back to what it was before.
  if (row.undo && !row.idle) {
    const undo = Object.assign(document.createElement('button'), {type: 'button', className: 'undo', innerHTML: SIGNS.undo, tabIndex: -1});
    undo.setAttribute('aria-label', row.also + ': ' + row.title);
    undo.onclick = event => { event.stopPropagation(); row.alsoAct(); };
    item.append(undo);
  }
  const said = row.kind === 'switch' && (row.side === 'On' || row.side === 'Off') || row.kind === 'number' ? '' : row.side || '';
  const side = document.createElement('span');
  side.className = 'side';
  side.textContent = said.split('\n').join(' · ');
  item.append(side);
  if (row.also && !row.undo) {
    const also = Object.assign(document.createElement('button'), {type: 'button', className: 'also', textContent: row.also, tabIndex: -1});
    also.onclick = event => { event.stopPropagation(); row.alsoAct(); };
    item.append(also);
  }
  if (row.kind === 'switch') item.append(squareSwitch(row.on));
  else if (row.kind === 'number') item.append(stepper(row.number, row.title));
  else if (row.kind) item.insertAdjacentHTML('beforeend', SIGNS[row.kind === 'open' ? 'open' : row.kind === 'find' ? 'find' : 'list']);
  item.onclick = () => row.tap ? row.tap() : choose(index, true);
  return item;
}

/** What a row of kind 'number' does: left and right a step, A or a tap types it. */
function numberOf(number) {
  return {
    kind: 'number', number, side: number.said(Number(number.value)), value: number.said(Number(number.value)), go: 'Change',
    act() { const place = document.querySelector('#rows .row.on .stepper-value'); if (place) typeNumber(place, number, Number(number.value)); },
    step(direction) {
      const next = numberStep(number, Number(number.value), direction > 0);
      if (next !== Number(number.value)) number.write(next);
    },
  };
}

// ---- The page around the rows ----

/** Whether this page is a list of rows, without the card beside or over them. */
const isListPage = one => !!one && !one.shelf && one.key !== 'library' && one.view !== 'stats';

/** Room for the groups beside their rows: everything but a phone held upright. A second display has one of the two at a time (below.js). */
const twoColumns = () => !document.body.classList.contains('lower') && !document.body.classList.contains('tall');

/** The groups at the left, and the title line, as the page shown needs them. */
function drawPageHead(current) {
  const list = isListPage(current), groups = $('groups'), line = $('pageline');
  $('main').classList.toggle('listed', list);
  $('main').classList.toggle('split', list && !!current.groups);
  groups.hidden = !current.groups;
  line.hidden = !list || !!current.groups || !current.line;
  if (!line.hidden) $('page-name').textContent = current.line;
  if (!current.groups) { groups.textContent = ''; return; }
  const scrolled = groups.scrollTop;
  groups.textContent = '';
  document.body.classList.toggle('in-rows', state.pane === 'rows');
  for (const group of current.groups) {
    const item = document.createElement('li');
    item.className = 'group' + (group.key === current.group ? ' on' : '') + (group.key === current.hold ? ' hold' : '') + (group.sign ? ' ' + group.sign : '');
    item.setAttribute('role', 'button');
    if (group.key === current.group) item.setAttribute('aria-current', 'true');
    const name = document.createElement('span');
    name.className = 'name';
    putText(name, group.title);
    name.dataset.name = name.textContent;
    item.append(name);
    // On the second display, which has one column, every group opens there (.further, below.css).
    item.insertAdjacentHTML('beforeend', group.sign ? SIGNS[group.sign] : SIGNS.open.replace('sign go', 'sign go further'));
    item.onclick = () => { state.pane = Below.asking() && !group.act ? 'rows' : 'groups'; group.act ? group.act() : openSettingsGroup(group.key); };
    groups.append(item);
  }
  groups.scrollTop = scrolled;
  groups.querySelector(document.body.classList.contains('pad') ? '.hold' : '.on')?.scrollIntoView({block: 'nearest'});
}

/** The controller in two columns: along the groups, into one's rows with right or A, back with B or left. */
function splitKey(name, current) {
  if (state.pane === 'rows') {
    const row = current.rows[chosenIndex()];
    if (name === 'Escape' || (name === 'ArrowLeft' && !row?.step)) { holdGroup(current.group); return true; }
    return false;
  }
  const at = Math.max(current.groups.findIndex(group => group.key === current.hold), 0);
  const group = current.groups[at];
  if (name === 'ArrowUp' || name === 'ArrowDown') {
    const next = current.groups[at + (name === 'ArrowUp' ? -1 : 1)];
    if (next) holdGroup(next.key);
  } else if (name === 'ArrowRight' || name === 'Enter') {
    if (group.act) group.act();
    else { state.pane = 'rows'; draw(); }
  } else return name === 'ArrowLeft' || name === 'Other' || name === 'Play';
  return true;
}

/** The controller on a group: its rows show beside it at once. */
function holdGroup(key) {
  state.pane = 'groups';
  state.groupHeld = key;
  if (SETTING_GROUPS.some(group => group.key === key)) state.splitGroup = key;
  makeSettingsAgain();
}

/** The Settings page alone made again: the shelves stay as they are. */
function makeSettingsAgain() {
  const at = state.pages.findIndex(one => one.key === 'settings');
  const made = [settingsPage()];
  if (host.labels) applyLabels(made);
  state.pages[at] = made[0];
  draw();
}

// ---- Reset this page ----

/** The last row of a settings page: its settings as they were at first, asked before it is done. */
function resetRow(name, resets, note = 'All settings on this page will be reset to default.') {
  return {
    title: 'Reset this page', id: 'reset-page', about: '', go: 'Reset',
    idle: !resets.length,
    act() {
      ask(`Reset ${name}?`, note, 'Reset', () => {
        for (const reset of resets) reset();
        rebuild();
        say(name + ' reset');
      });
    },
  };
}
