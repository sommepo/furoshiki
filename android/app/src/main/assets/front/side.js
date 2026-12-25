// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A settings page with a preview over most of the window and its rows beside it: what the CRT
// filter's page (crt.js) and the popup's editor (popup-editor.js) have in common. Loaded after
// front.js, whose helpers it uses.

'use strict';

/**
 * The rows of such a page, in `list`. A row is {key, title, value, inside, kind}, where kind is
 * undefined (it does something at once), 'list' or 'nest' (`open`), 'number' (`number`: value, low,
 * high, step, said), 'box' (on) or 'colours' (colours, at). `on` has what a finger does: take(at) on
 * a row, number(at, value, keep) on a number, colour(at, index) on a swatch.
 * Returns the function that draws them, with the row in hand.
 */
function sideRows(list, on) {
  let rows = [];

  function made(row, at) {
    const item = document.createElement('li');
    item.dataset.key = row.key;
    item.dataset.kind = row.kind || '';
    item.classList.toggle('inside', !!row.inside);
    item.setAttribute('role', row.kind === 'box' ? 'switch' : 'button');
    const name = document.createElement('span'), value = document.createElement('span');
    name.className = 'side-name';
    name.textContent = row.title;
    value.className = 'side-value';
    item.append(name, value);
    if (row.kind === 'box') item.append(squareSwitch(row.on));
    if (row.kind === 'list' || row.kind === 'nest') item.insertAdjacentHTML('beforeend', SIGNS.list);
    if (row.kind === 'number') item.append(stepper({...row.number, live: value => on.number(at, value, false), write: value => on.number(at, value, true)}, row.title));
    if (row.kind === 'colours') {
      const line = document.createElement('span');
      line.className = 'side-colours';
      line.onclick = event => {
        const index = [...line.children].indexOf(event.target);
        if (index < 0) return;
        event.stopPropagation();
        on.colour(at, index);
      };
      item.append(line);
    }
    item.onclick = () => on.take(at);
    return item;
  }

  return (now, held) => {
    rows = now;
    // The rows are made once and changed in place, so that a finger on a slider keeps it.
    const same = list.children.length === rows.length &&
      rows.every((row, at) => list.children[at].dataset.key === row.key && list.children[at].dataset.kind === (row.kind || ''));
    if (!same) {
      list.textContent = '';
      rows.forEach((row, at) => list.append(made(row, at)));
    }
    rows.forEach((row, at) => {
      const item = list.children[at];
      item.classList.toggle('on', at === held);
      item.querySelector('.side-name').textContent = row.title;
      item.querySelector('.side-value').textContent = row.kind === 'box' || row.kind === 'number' ? '' : row.value || '';
      if (row.kind === 'box') {
        item.setAttribute('aria-checked', !!row.on);
        item.querySelector('.square-switch').classList.toggle('on', !!row.on);
      }
      if (row.kind === 'nest') item.setAttribute('aria-expanded', !!row.open);
      if (row.kind === 'number') item.querySelector('.stepper').renew(row.number.value);
      if (row.kind === 'colours') {
        const line = item.querySelector('.side-colours');
        while (line.children.length > row.colours.length) line.lastChild.remove();
        while (line.children.length < row.colours.length) line.append(document.createElement('i'));
        row.colours.forEach((colour, index) => {
          line.children[index].style.background = colour;
          line.children[index].classList.toggle('now', index === row.at);
        });
      }
    });
    list.children[held]?.scrollIntoView({block: 'nearest'});
  };
}

/** The row in hand after the rows changed: the same one where it is still there. */
function heldRow(rows, key, at) {
  const still = rows.findIndex(row => row.key === key);
  return still >= 0 ? still : Math.max(0, Math.min(at, rows.length - 1));
}

/** The page of this kind that is open, or undefined: it has the keys, and the screenshots looked for. */
window.sidePage = () => [window.CrtScreen, window.PopupEditor].find(one => one?.open);

window.Shots = {
  picture(...shot) { window.sidePage()?.picture(...shot); },
  none() { window.sidePage()?.noPicture(); },
};
