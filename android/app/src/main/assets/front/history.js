// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Recorded reading, listed to be looked through and deleted: a period's games or days (the Statistics page's
// Characters, or everything from Settings, Statistics, which shows a graph first), a game's days and sessions, or one
// day's games (a dot of the year). The rows come from the app (ReadingHistory.kt). Loaded after front.js,
// whose host, state and helpers it uses.

'use strict';

(() => {
  const GROUP = 0, OTHER = 2, GAME = 3, DAY = 4;
  // `views`: the lists open, the last one shown. `undo`: what was deleted since Statistics or this page was opened.
  const own = {open: false, views: [], data: {rows: []}, at: 0, whole: false, ask: null, yes: false, said: false, undo: [], byFinger: false};
  const view = () => own.views[own.views.length - 1];
  const listed = () => view().kind === 'games' || view().kind === 'days';
  const graphed = () => view().kind === 'graph';
  const monthText = key => new Date(key + '-01T12:00:00').toLocaleDateString('en-GB', {month: 'long', year: 'numeric'});
  const keptBy = () => { try { return localStorage.getItem('history-by') === 'days' ? 'days' : 'games'; } catch (e) { return 'games'; } };

  const dayText = key => {
    const date = new Date(key + 'T12:00:00'), now = new Date();
    const said = `${date.getDate()} ${MONTHS[date.getMonth()]}${date.getFullYear() === now.getFullYear() ? '' : ' ' + date.getFullYear()}`;
    return key === dayKey(now) ? 'Today · ' + said : said;
  };
  const clock = ms => { const at = new Date(ms); return `${two(at.getHours())}:${two(at.getMinutes())}`; };
  const times = row => `${clock(row.started)} – ${clock(row.last)}`;
  const count = (n, one, more) => `${number(n)} ${n === 1 ? one : more}`;
  const pace = row => row.ms > 0 && row.chars > 0 ? compact(Math.round(row.chars / (row.ms / 3.6e6))) + ' / H' : '—';

  /** Everything of this device that is listed, as one row to delete; null on the list of games. */
  function whole() {
    const rows = own.data.rows.filter(row => row.kind === 1);
    if (listed() || graphed() || !rows.length) return null;
    return {kind: view().kind === 'day' ? GROUP : GAME, key: view().key, title: own.data.title, day: view().key, whole: true,
      own: rows.flatMap(row => row.own), ownChars: rows.reduce((sum, row) => sum + row.ownChars, 0), others: own.data.rows.some(row => row.others)};
  }

  function read() {
    own.data = JSON.parse(host.readingHistory(view().kind, view().key || '', view().from || ''));
    if (graphed() && !own.data.rows.some(column => column.chars > 0)) own.data.rows = [];
    own.at = Math.max(0, Math.min(own.at, own.data.rows.length - 1));
    own.whole = own.whole && !!whole();
  }

  function show(first) {
    Object.assign(own, {open: true, views: [first], at: 0, whole: false, ask: null, said: false});
    read();
    land();
    $('history').hidden = false;
    draw();
  }

  function close() {
    own.open = false;
    $('history').hidden = true;
    if (page()?.view !== 'stats') own.undo = [];
    rebuild();
  }

  function back() {
    if (own.ask) { own.ask = null; draw(); return; }
    if (own.views.length < 2) {
      if (view().all && !graphed()) listBy('graph'); else close();
      return;
    }
    const left = own.views.pop();
    own.at = 0;
    own.whole = false;
    own.said = false;
    read();
    const at = own.data.rows.findIndex(row => row.key === left.key);
    if (at >= 0) own.at = at; else land();
    draw();
  }

  /** The graph starts at the last month or day with reading, a list at its top. */
  function land() {
    own.at = 0;
    if (graphed()) own.data.rows.forEach((column, i) => { if (column.chars > 0) own.at = i; });
  }

  function openColumn(i) {
    const column = own.data.rows[i];
    if (!(column?.chars > 0)) return;
    own.views.push(view().key ? {kind: 'day', key: column.key} : {kind: 'graph', key: column.key});
    own.whole = false;
    own.said = false;
    read();
    land();
    draw();
  }

  /** The graph, or the list by game or by date. */
  function listBy(kind) {
    if (own.ask || (view().kind === kind && !view().key)) return;
    own.views.length = 1;
    view().kind = kind;
    if (kind !== 'graph') try { localStorage.setItem('history-by', kind); } catch (e) { /* this time */ }
    own.said = false;
    read();
    land();
    draw();
  }

  function openRow(row) {
    own.views.push({kind: row.kind === DAY ? 'day' : 'game', key: row.key, from: view().from});
    own.at = 0;
    own.whole = false;
    own.said = false;
    read();
    draw();
  }

  function ask(row) {
    if (!row || !row.own.length) return;
    own.ask = row;
    own.yes = false;
    draw();
  }

  function changed() {
    // The page behind counts again; a list with nothing left goes back to the one before it.
    Front.reload();
    read();
    while (!own.data.rows.length && own.views.length > 1) { own.views.pop(); own.at = 0; read(); }
    draw();
  }

  function remove() {
    const row = own.ask;
    own.ask = null;
    own.undo.push({id: host.deleteReading(JSON.stringify(row.own)), chars: row.ownChars});
    own.said = true;
    changed();
  }

  function undo() {
    const last = own.undo.pop();
    if (!last) return;
    host.undoReading(last.id);
    own.said = false;
    changed();
  }

  /** What the question names: a game, a day, a day's game, or a session. */
  function asked(row) {
    const day = dayText(row.day || row.key).split(' · ').pop();
    if (row.kind === GAME) return [`Delete ${number(row.ownChars)} characters for ${row.title || row.key}?`, row.others || listed()];
    const what = row.whole || row.kind === DAY || (row.kind === GROUP && view().kind === 'game') ? day : row.kind === GROUP ? `${row.title || row.key}, ${day}` : `${day}, ${times(row)}`;
    return [`Delete ${number(row.ownChars)} characters from ${what}?`, row.others];
  }

  /** The columns of dots, the one in hand in the accent colour, and what was read in it under them. */
  function drawGraph(rows) {
    const box = $('history-graph'), months = !view().key, was = box.querySelector('.hcols')?.scrollLeft;
    const same = box.dataset.month === (view().key || '') && was !== undefined;
    box.dataset.month = view().key || '';
    box.textContent = '';
    const put = (into, kind, name, text) => { const one = document.createElement(kind); one.className = name; if (text !== undefined) one.textContent = text; into.append(one); return one; };
    const plot = put(box, 'div', 'hplot'), axis = put(plot, 'div', 'haxis');
    for (let tick = 3; tick > 0; tick--) put(axis, 'span', '', compact(own.data.top * tick / 3)).style.top = `${(100 - tick * 100 / 3).toFixed(2)}%`;
    const cols = put(plot, 'div', 'hcols' + (months ? ' months' : ''));
    rows.forEach((column, i) => {
      const one = put(cols, 'button', (i === own.at ? 'on' : '') + (same ? '' : ' new'));
      one.type = 'button';
      const day = new Date((months ? column.key + '-01' : column.key) + 'T12:00:00');
      put(one, 'i', '').style.setProperty('--lit', column.dots / own.data.tall);
      const label = put(one, 'span', '', months ? MONTHS[day.getMonth()] : String(day.getDate()));
      if (months && (i === 0 || day.getMonth() === 0)) put(label, 'small', '', String(day.getFullYear()));
      one.setAttribute('aria-label', `${months ? monthText(column.key) : dayText(column.key)}, ${number(column.chars)} characters`);
      // A finger can miss a narrow column: the first tap takes it in hand, the next opens it.
      one.onclick = () => { if (own.at === i) openColumn(i); else { own.at = i; draw(); } };
    });
    const column = rows[own.at], about = put(box, 'div', 'habout'), left = put(about, 'div', '');
    put(left, 'h3', '', months ? monthText(column.key) : dayText(column.key));
    put(left, 'p', '', column.chars > 0 ? `${number(column.chars)} characters · ${hoursText(column.ms).toLowerCase()}` + (months ? ` · ${count(column.days, 'day', 'days')}` : '') : 'No reading');
    if (column.chars > 0) { const open = put(left, 'button', '', months ? 'Show days' : 'Show sessions'); open.type = 'button'; open.onclick = () => openColumn(own.at); }
    const games = put(about, 'ol', '');
    for (const game of column.games.slice(0, 3)) {
      const one = put(games, 'li', '');
      put(one, 'span', '', game.title);
      put(one, 'b', '', number(game.chars));
      put(one, 'i', '').style.width = `${(game.chars / column.games[0].chars * 100).toFixed(1)}%`;
    }
    spaceDots();
    cols.scrollLeft = same ? was : cols.scrollWidth;
    const on = cols.children[own.at];
    if (on.offsetLeft < cols.scrollLeft) cols.scrollLeft = on.offsetLeft;
    else if (on.offsetLeft + on.offsetWidth > cols.scrollLeft + cols.clientWidth) cols.scrollLeft = on.offsetLeft + on.offsetWidth - cols.clientWidth;
  }

  /** The dots stand as far apart across as they do up and down. */
  function spaceDots() {
    const column = document.querySelector('.hcols i');
    if (column?.offsetHeight) $('history-graph').style.setProperty('--dot', `${(column.offsetHeight / own.data.tall).toFixed(2)}px`);
  }
  addEventListener('resize', spaceDots);

  function draw() {
    const now = view(), rows = own.data.rows, all = whole(), graph = graphed();
    const chars = rows.filter(row => row.kind !== GROUP).reduce((sum, row) => sum + row.chars, 0);
    const ms = rows.filter(row => row.kind !== GROUP).reduce((sum, row) => sum + row.ms, 0);
    const sessions = rows.filter(row => row.kind === 1).length;
    $('history-back').textContent = own.views.length > 1 || (now.all && !graph) ? '‹ Back' : 'Close';
    $('history-title').textContent = graph && now.key ? monthText(now.key) : graph || listed() ? `Reading · ${now.name}` : now.kind === 'day' ? dayText(now.key) : own.data.title || now.key;
    $('history-title').classList.toggle('name', now.kind === 'game');
    // A day read on other devices alone has no sessions here.
    $('history-sum').textContent = [`${number(chars)} characters`, hoursText(ms).toLowerCase(),
      graph ? count(rows.reduce((sum, column) => sum + column.days, 0), 'day', 'days') : now.kind === 'games' ? count(rows.length, 'game', 'games') : now.kind === 'game' || now.kind === 'days' ? count(own.data.days, 'day', 'days') : sessions ? count(sessions, 'session', 'sessions') : ''].filter(Boolean).join(' · ');
    $('history-by').hidden = !listed() && !graph;
    for (const by of $('history-by').children) {
      by.hidden = by.dataset.by === 'graph' && !own.views[0].all;
      by.textContent = {graph: 'Graph', games: 'By game', days: 'By date'}[by.dataset.by];
      by.classList.toggle('on', by.dataset.by === now.kind);
      by.setAttribute('aria-pressed', by.dataset.by === now.kind);
    }
    const button = $('history-all');
    button.hidden = !all;
    button.textContent = now.kind === 'day' ? 'Delete day' : 'Delete stats';
    button.classList.toggle('on', own.whole && !own.ask);

    const list = $('history-rows');
    list.textContent = '';
    list.hidden = graph && rows.length > 0;
    $('history-graph').hidden = !list.hidden;
    if (list.hidden) drawGraph(rows);
    else rows.forEach((row, i) => {
      const item = document.createElement('li');
      item.className = [row.under ? 'under' : '', row.kind === OTHER ? 'other' : '', i === own.at && !own.whole && !own.ask ? 'on' : ''].join(' ');
      const part = (name, text) => { const one = document.createElement('span'); one.className = name; one.textContent = text; item.append(one); return one; };
      const byGame = row.kind === GAME || now.kind === 'day';
      const name = part('history-name' + (byGame && !row.under ? ' title' : ''), row.under ? times(row) : byGame ? row.title || row.key : dayText(row.key));
      if (row.kind === DAY) {
        const names = document.createElement('small');
        names.className = 'names';
        names.textContent = row.title;
        name.append(names);
      } else if (!row.under && row.kind !== GROUP && row.kind !== GAME) {
        const aside = document.createElement('small');
        aside.textContent = row.kind === OTHER ? 'Another device' : times(row);
        name.append(aside);
      }
      part('history-chars', number(row.chars));
      part('history-time', hoursText(row.ms).toLowerCase());
      part('history-pace' + (row.fast ? ' fast' : ''), pace(row));
      if (row.own.length) {
        const gone = document.createElement('button');
        gone.type = 'button';
        gone.textContent = 'Delete';
        gone.onclick = event => { event.stopPropagation(); own.at = i; own.whole = false; ask(row); };
        item.append(gone);
      } else part('history-none', '');
      item.onclick = () => {
        if (own.ask) return;
        own.at = i;
        own.whole = false;
        if (row.kind >= GAME) openRow(row); else draw();
      };
      list.append(item);
    });
    if (!rows.length) {
      const none = document.createElement('li');
      none.className = 'none';
      none.textContent = 'No reading recorded';
      list.append(none);
    }
    if (document.body.classList.contains('pad')) list.children[own.at]?.scrollIntoView({block: 'nearest'});

    const foot = $('history-foot');
    foot.textContent = '';
    const put = (kind, text) => { const one = document.createElement(kind); one.textContent = text; foot.append(one); return one; };
    const key = (text, act, on) => { const one = put('button', text); one.type = 'button'; one.classList.toggle('on', !!on); one.onclick = act; };
    foot.classList.toggle('asking', !!own.ask);
    if (own.ask) {
      const [question, others] = asked(own.ask);
      const text = put('p', question), note = document.createElement('small');
      note.textContent = others ? 'Text stays in the backlog. Reading from other devices is kept.' : 'Text stays in the backlog.';
      text.append(note);
      key('Cancel', () => { own.ask = null; draw(); }, !own.yes);
      key('Delete', remove, own.yes);
    } else if (own.said && own.undo.length) {
      put('p', `Deleted ${number(own.undo[own.undo.length - 1].chars)} characters`);
      key('Undo', undo, false);
    }
  }

  function key(name) {
    if (own.ask) {
      if (name === 'ArrowLeft' || name === 'ArrowRight') own.yes = name === 'ArrowRight';
      else if (name === 'Enter' || name === 'Play') { if (own.yes) { remove(); return; } own.ask = null; }
      else if (name === 'Escape') own.ask = null;
      draw();
      return;
    }
    const rows = own.data.rows;
    if (graphed()) {
      const by = {ArrowLeft: -1, ArrowRight: 1}[name];
      if (by) own.at = Math.max(0, Math.min(rows.length - 1, own.at + by));
      else if (name === 'PageDown') { listBy('games'); return; }
      else if (name === 'Enter' || name === 'Play') { openColumn(own.at); return; }
      else if (name === 'Other') { undo(); return; }
      else if (name === 'Escape') { back(); return; }
      else return;
      draw();
      return;
    }
    if (name === 'ArrowUp') { if (own.at > 0) own.at--; else own.whole = !!whole(); }
    else if (name === 'ArrowDown') { if (own.whole) own.whole = false; else own.at = Math.min(rows.length - 1, own.at + 1); }
    else if (listed() && (name === 'PageUp' || name === 'PageDown')) { listBy(name === 'PageDown' ? 'days' : view().all && view().kind === 'games' ? 'graph' : 'games'); return; }
    else if (name === 'PageUp' || name === 'PageDown') { own.whole = false; own.at = Math.max(0, Math.min(rows.length - 1, own.at + (name === 'PageUp' ? -5 : 5))); }
    else if (name === 'Enter' || name === 'Play') {
      const row = rows[own.at];
      if (own.whole) ask(whole());
      else if (row?.kind >= GAME) openRow(row);
      else ask(row);
      return;
    } else if (name === 'Other') { undo(); return; }
    else if (name === 'Escape') { back(); return; }
    draw();
  }

  $('history-back').onclick = back;
  $('history-all').onclick = () => ask(whole());
  for (const by of $('history-by').children) by.onclick = () => listBy(by.dataset.by);

  window.HistoryScreen = {
    get open() { return own.open; },
    /** The games or days of a period of the Statistics page, by its name and first day. */
    period: (name, from) => show({kind: keptBy(), name, from}),
    day: day => show({kind: 'day', key: day}),
    /** Everything recorded (Settings, Statistics, Manage statistics). */
    all: () => show({kind: 'graph', key: '', name: PERIODS[3], from: '', all: true}),
    /** The kept deletions were all put back: none is left to undo. */
    forget() { own.undo = []; },
    key,
  };
})();
