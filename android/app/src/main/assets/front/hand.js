// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What a handheld's second display has of its own: the bar with the places, the game in hand with
// its keys, the game held in play, and the Statistics page's controls. It is made here, on the first
// display's page, in elements that page keeps out of sight; below.js copies them to the second
// display with the rest. Loaded after front.js.

'use strict';

const Hand = {
  /** The summary shown whole, for the game it was opened on. */
  whole: '',
  readings: new Map(),

  /** What was read of a game here, looked up once until the library is read again. */
  reading(game) {
    if (!Hand.readings.has(game.id)) {
      let found = {};
      try { found = JSON.parse(host.reading?.(game.id) || '{}'); } catch (e) { /* none */ }
      Hand.readings.set(game.id, found);
    }
    return Hand.readings.get(game.id);
  },

  draw() {
    if (!Below.on()) return;
    const current = page(), row = current.rows[chosenIndex()];
    put('handbar', bar(current));
    $('handbar').classList.toggle('many', places().length > 4);
    put('handplay', playing(row));
    $('handplay').hidden = !$('handplay').childElementCount;
    const back = current.groups ? (state.pane === 'rows' ? current.groups.find(one => one.key === current.group)?.title : '') : current.line;
    put('handhead', back ? `<button type="button" data-do="back" aria-label="Back">${ARROW}</button><h1>${esc(back)}</h1>` : '');
    $('handhead').hidden = !back;
    if (current.shelf) put('hand', game(current, row));
    else if (current.view === 'stats' && put('hand', statistics())) wireTumbler($('hand'));
    letters(current);
  },
};
window.Hand = Hand;

const ARROW = '<svg viewBox="0 0 28 10" aria-hidden="true"><path d="M28 8.8H1.7L10 1"/></svg>';
const DOWN = '<svg class="sign down" viewBox="0 0 14 8" aria-hidden="true"><path d="M.6 1.2 7 6l6.4-4.8"/></svg>';
const esc = text => String(text ?? '').replace(/[&<>"]/g, c => ({'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;'})[c]);
const japanese = text => hasJapanese(text) ? ' lang="ja"' : '';

/** Written only when it changes, as every writing is copied to the second display; true where it did. */
function put(id, html) {
  const element = $(id);
  if (element._held === html) return false;
  element._held = html;
  element.innerHTML = html;
  return true;
}

/** The places, as the rail has them; the library's own is the console in hand and opens the list of them. */
function bar(current) {
  const shelf = inLibrary(current);
  return places().map((place, index) => {
    if (index > 0) return `<button type="button" class="${place.on ? 'on' : ''}" data-do="place" data-to="${place.at}">${esc(place.name)}</button>`;
    if (!shelf) return `<button type="button" data-do="place" data-to="${place.at}">Library</button>`;
    const count = current.rows.filter(row => row.game && !row.game.missing).length;
    return `<button type="button" class="on here" data-do="consoles"><b>${esc(current.shelf ? current.tab : 'Library')}</b>${count ? `<small>${count}</small>` : ''}${DOWN}</button>`;
  }).join('') + (searchHere(current) ? `<button type="button" class="find" data-do="find" aria-label="${searchHere(current)[0]}">${SIGNS.find}</button>` : '');
}

/** What the magnifier looks through on this page: [its name, what it opens]. */
function searchHere(current) {
  if (current.key === 'settings' || current.key === 'consoles') return ['Search settings', findSetting];
  if (current.key === 'apps') return ['Search apps', findApp];
  return state.games.length + state.missing.length ? ['Search games', findTitle] : null;
}

/** The game held in play, on every page but the one that shows it. */
function playing(row) {
  const held = state.playing && state.games.find(one => one.path === state.playing.path);
  if (!held || (page().shelf && row?.id === held.path)) return '';
  return `<span>Now playing</span><b${japanese(shelfName(held))}>${esc(shelfName(held))}</b>
    <button type="button" class="strong" data-do="resume">Resume</button>${host.quitPlaying ? '<button type="button" data-do="quit">Quit</button>' : ''}`;
}

/** The game in hand: its cover and what is known of it, Start or Continue, its other keys. */
function game(current, row) {
  if (!row?.game) return '';
  const facts = Neo.facts(row), kept = row.game.missing ? {} : Hand.reading(row.game);
  const held = state.playing?.path === row.game.path, jiten = jitenOf(row.game);
  const figures = row.game.missing || !facts.started ? []
    : [['Characters', facts.readShort], ['Play time', facts.hoursText || '0m'], ['Last read', dayText(lastDay(row.game))]];
  const whole = Hand.whole === row.id && !!facts.summary, focus = window.Neo?.heroFocus?.() || '';
  const key = (what, words, name = what) => `<button type="button" class="${focus === name ? 'focus' : ''}" data-do="${what}">${esc(words)}</button>`;
  return `<div class="hcard${whole ? ' whole' : ''}${row.game.missing ? ' missing' : ''}" data-key="${esc(row.id)}" data-at="${chosenIndex()}">
      <button type="button" class="hcover" data-do="open" aria-label="Box art">${row.cover ? `<img src="${esc(pictureSource(row.cover))}" alt="" decoding="sync">` : `<span${japanese(row.title)}>${esc(row.title)}</span>`}</button>
      <div class="htext">
        <div class="hwhere"><span>${esc([row.file, held ? 'Now playing' : READ_BY[row.read]].filter(Boolean).join(' · '))}</span>${jiten && !jiten.none ? `<i style="--jiten:${jitenBand(jiten.difficulty)[1]}">${esc(jitenBadge(jiten.difficulty))}</i>` : ''}</div>
        <h1${japanese(row.title)}>${esc(row.title)}</h1>
        ${row.need || row.game.missing ? `<div class="hneed">${esc(row.about)}</div>` : facts.jpSub ? `<div class="hown" lang="ja">${esc(facts.jpSub)}</div>` : row.about ? `<div class="hown"${japanese(row.about)}>${esc(row.about)}</div>` : ''}
        ${figures.length ? `<dl class="hfig">${figures.map(([label, value]) => `<div><dt>${label}</dt><dd>${esc(value)}</dd></div>`).join('')}</dl>` : ''}
        ${facts.pct >= 0 ? `<div class="far"><i style="width:${facts.pct}%"></i></div>` : ''}
        ${facts.summary ? `<button type="button" class="hsum" data-do="whole" aria-expanded="${whole}"><span${facts.japanese ? ' lang="ja"' : ''}>${esc(facts.summary)}</span></button>` : '<div class="hsum"><span></span></div>'}
        ${facts.summary && facts.japanese && whole ? '<div class="hcredit">Wikipedia · CC BY-SA 4.0</div>' : ''}
        ${kept.last ? `<p class="hlast" lang="ja">${esc(kept.last)}</p>` : ''}
      </div>
    </div>
    <button type="button" class="hgo${focus === 'go' ? ' focus' : ''}" data-do="go"><b>${esc(row.go || 'Start')}</b>${row.game.state > 0 && !held ? `<span>Saved state · ${esc(stateText(row.game.state))}</span>` : ''}</button>
    <div class="hkeys">
      ${kept.lines > 0 ? key('backlog', 'Backlog') : ''}
      ${row.alsoAct && !(held && row.also === 'Quit game') ? key('also', row.also || 'Game settings') : ''}
      ${takesBoxArt(row.game) && !held ? key('art', 'Box art') : ''}
      ${held && host.quitPlaying ? key('quit', 'Quit game') : ''}
    </div>`;
}

/** The Statistics page's controls, larger than on the page above: the period, the goals and their wheels. */
function statistics() {
  const at = state.statsAt, open = at.open === 'goal';
  const kinds = [['daily', 'Daily'], ['weekly', 'Weekly'], ['monthly', 'Monthly'], ['yearly', 'Yearly']];
  const f = statsFigures();
  return `<h2>Period</h2>
    <div class="hseg">${PERIODS.map((name, i) => `<button type="button" class="${i === at.range ? 'on' : ''}" data-do="range" data-to="${i}">${name}</button>`).join('')}</div>
    <h2>Goals</h2>
    <div class="hseg goals">${kinds.map(([kind, name]) => `<button type="button" class="${open && at.kind === kind ? 'on' : ''}" data-do="goal" data-to="${kind}">${name}<small>${goalOf(kind) > 0 ? number(goalOf(kind)) : 'Off'}</small></button>`).join('')}</div>
    ${open ? tumblerHtml() : `<dl class="hday">
      <div><dt>${PERIODS[at.range]}</dt><dd>${number(f.chars)}<small>${hoursText(f.ms)}</small></dd></div>
      <div><dt>Today</dt><dd>${number(f.today.chars)}<small>${hoursText(f.today.ms)}</small></dd></div></dl>
      ${host.readingHistory ? '<div class="hkeys"><button type="button" data-do="history">Characters by game</button></div>' : ''}`}`;
}

/** The first letters of a long list, down its right side: a tap goes to them. */
function letters(current) {
  put('letters', current.letters ? letterKeys(current.rows) : '');
  $('letters').hidden = !$('letters').childElementCount;
}

function letterKeys(rows) {
  return rows.map((row, index) => row.letter ? `<button type="button" data-do="letter" data-row="${index}">${esc(row.letter)}</button>` : '').join('');
}

/** The consoles as a list, with how many games each has; the ways to add a game under them. */
function pickConsole() {
  const shelves = state.pages.map((one, index) => ({one, index})).filter(({one}) => one.shelf);
  const labels = shelves.map(({one}) => ({name: one.tab, side: String(one.rows.filter(row => row.game && !row.game.missing).length)}));
  pick('Consoles', [...labels, {name: 'Add game', after: true}], shelves.findIndex(({index}) => index === state.page), at => {
    if (shelves[at]) goTo(shelves[at].index);
    else addGame();
  });
}

const HAND_DOES = {
  consoles: pickConsole,
  place: to => goTo(Number(to)),
  find: () => searchHere(page())?.[1](),
  back: () => page().groups ? holdGroup(page().group) : Front.back(),
  resume: () => host.play(state.playing.path, state.playing.console, state.playing.game),
  quit: quitGame,
  open: () => openArtOf(page().rows[chosenIndex()]),
  whole: () => { const row = page().rows[chosenIndex()]; Hand.whole = Hand.whole === row.id ? '' : row.id; },
  go: () => page().rows[chosenIndex()]?.act?.(),
  also: () => page().rows[chosenIndex()]?.alsoAct?.(),
  art: () => openArtOf(page().rows[chosenIndex()]),
  backlog: () => host.openLog?.(page().rows[chosenIndex()]?.game?.id || ''),
  range: to => { state.statsAt.open = ''; setRange(Number(to)); },
  goal: to => { setInList(true); state.statsAt.focus = to === 'daily' ? 2 : 1; openGoal(to); },
  history: () => HistoryScreen.period(PERIODS[state.statsAt.range], statsFigures().from),
  letter: () => {},
};

/** The game held in play, ended as its own menu's Quit does; asked first. */
function quitGame() {
  const held = state.games.find(one => one.path === state.playing?.path);
  if (!held) return;
  ask('Quit ' + shelfName(held) + '?', held.console === 'app' ? '' : 'Your place will be saved.', 'Quit game', () => { host.quitPlaying(); say('Quitting ' + shelfName(held) + '…'); });
}

if (!LOWER) {
  for (const id of ['handbar', 'handplay', 'handhead', 'hand', 'letters']) {
    $(id).addEventListener('click', event => {
      const key = event.target.closest('[data-do]');
      if (!key) return;
      if (id === 'letters') $('rows').children[Number(key.dataset.row)]?.scrollIntoView({block: 'start'});
      HAND_DOES[key.dataset.do]?.(key.dataset.to);
      Hand.draw();
    });
  }
}
