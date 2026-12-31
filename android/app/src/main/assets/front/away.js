// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The second display while another app is in front on the first and Furoshiki is the device's home
// app: the time, the game held in play, the pinned apps, the volume and the brightness, and every
// app as a list. It draws itself, as the first display's page may not be running then; its rows,
// lists and steppers are that page's own (rows.js, front.js). Loaded after front.js.

'use strict';

(() => {
  let time = '', date = '', all = false;

  /** The app's own rows (front.js, appRows), done from here. */
  function appList() {
    const list = document.createElement('ol');
    list.id = 'away-apps';
    const rows = appRows();
    rows.forEach((row, index) => list.append(listRow({...row, tap: row.act}, index, false)));
    const side = document.createElement('nav');
    side.className = 'letters';
    side.innerHTML = letterKeys(rows);
    side.onclick = event => {
      const key = event.target.closest('[data-row]');
      if (key) list.children[Number(key.dataset.row)]?.scrollIntoView({block: 'start'});
    };
    const both = document.createElement('div');
    both.id = 'away-list';
    both.append(list, side);
    return both;
  }

  function held() {
    let game = null;
    try { game = JSON.parse(host.playing?.() || 'null'); } catch (e) { /* none */ }
    if (!game) return null;
    const line = document.createElement('div'), name = document.createElement('b');
    line.id = 'away-game';
    putText(name, game.title || 'Game');
    const key = Object.assign(document.createElement('button'), {type: 'button', className: 'strong', textContent: 'Resume'});
    key.onclick = () => host.resume();
    line.append(name, key);
    return line;
  }

  function pinned() {
    const apps = window.appsPinned();
    if (!apps.length) return null;
    const row = document.createElement('div');
    row.id = 'away-pins';
    for (const app of apps.slice(0, 5)) {
      const key = Object.assign(document.createElement('button'), {type: 'button'}), name = document.createElement('span'), icon = document.createElement('i');
      icon.className = 'icon';
      if (app.icon) icon.append(Object.assign(document.createElement('img'), {src: pictureSource(app.icon), alt: ''}));
      putText(name, app.label);
      key.append(icon, name);
      key.onclick = () => openApp(app);
      let wait = 0, long = false;
      key.addEventListener('pointerdown', () => { long = false; wait = setTimeout(() => { long = true; appOptions(app); }, 500); });
      for (const end of ['pointerup', 'pointercancel', 'pointerleave']) key.addEventListener(end, () => clearTimeout(wait));
      key.addEventListener('click', event => { if (long) event.stopImmediatePropagation(); }, true);
      row.append(key);
    }
    return row;
  }

  function dial(name, value, steps, set) {
    const line = document.createElement('div');
    line.className = 'dial';
    line.append(Object.assign(document.createElement('span'), {textContent: name}), stepper(dialNumber(value, steps, set), name));
    return line;
  }

  function keys(list) {
    const row = document.createElement('div');
    row.className = 'hkeys';
    for (const [name, act] of list) {
      const key = Object.assign(document.createElement('button'), {type: 'button', textContent: name});
      key.onclick = act;
      row.append(key);
    }
    return row;
  }

  const Away = {
    tick(now, day) {
      time = now;
      date = day;
      if ($('away-clock')) { $('away-clock').textContent = now; $('away-date').textContent = day; }
    },
    /** Another app has just come in front: the first view, coming in. */
    open() {
      all = false;
      Away.draw();
      slideIn($('away'), 1);
    },
    draw() {
      const box = $('away');
      let status = {};
      try { status = JSON.parse(host.status()); } catch (error) { console.error(error); }
      const head = document.createElement('header');
      const scrolled = $('away-apps')?.scrollTop || 0;
      if (all) {
        const back = Object.assign(document.createElement('button'), {type: 'button', ariaLabel: 'Back', innerHTML: '<svg viewBox="0 0 28 10" aria-hidden="true"><path d="M28 8.8H1.7L10 1"/></svg>'});
        back.onclick = () => { all = false; Away.draw(); slideIn(box, -1); };
        const find = Object.assign(document.createElement('button'), {type: 'button', ariaLabel: 'Search apps', className: 'find', innerHTML: SIGNS.find});
        find.onclick = findApp;
        head.append(back, Object.assign(document.createElement('h1'), {textContent: 'Apps'}), find);
        box.replaceChildren(head, appList());
        $('away-apps').scrollTop = scrolled;
        return;
      }
      const clock = document.createElement('div');
      clock.id = 'away-time';
      clock.append(Object.assign(document.createElement('b'), {id: 'away-clock', textContent: time}), Object.assign(document.createElement('span'), {id: 'away-date', textContent: date}),
        Object.assign(document.createElement('span'), {id: 'away-status', textContent: statusWords(status)}));
      const parts = [clock, held(), pinned(),
        dial('Volume', status.volume, status.volumeSteps || 15, value => host.setVolume(value)),
        status.dim ? dial('Brightness', status.brightness, 20, value => host.setBrightness(value)) : null,
        keys([['Library', () => host.home()], ['All apps', () => { all = true; Away.draw(); slideIn(box, 1); }], ['Notifications', () => host.system('notifications')]])];
      box.replaceChildren(...parts.filter(Boolean));
    },
  };
  window.Away = Away;
})();
