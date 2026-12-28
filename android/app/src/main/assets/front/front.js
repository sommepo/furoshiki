// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Furoshiki's page on a phone. What it shows comes from HomeActivity (window.FuroshikiHost): the
// games the last look through the folders found, what was read of them, the screens of the
// reader. In a plain browser a made-up host stands in, for looking at the page.

'use strict';

// A console's short name, and the colour of its spines' band (colour and type only, nothing of a
// console maker's: the desktop's SpineStyleOf).
const LOOKS = {
  'Nintendo Switch': ['Switch', '#c8323c'],
  'Nintendo 3DS': ['3DS', '#b03a48'],
  'Nintendo DS': ['DS', '#7a8a99'],
  'PlayStation': ['PS1', '#8c8c96'],
  'PlayStation Portable': ['PSP', '#3d5a8c'],
  'PlayStation Vita': ['PS Vita', '#3f6fb0'],
  'PlayStation 2': ['PS2', '#2f4f7a'],
  'Dreamcast': ['Dreamcast', '#d9752b'],
  'Sega Saturn': ['Saturn', '#4a5a78'],
  'NEC PC-98': ['PC-98', '#5a6472', 'PC-98'],
  'PC': ['PC', '#3a4466'],
  'System 4': ['System 4', '#3a4466'],
  'BGI': ['BGI', '#3a4466'],
  'Lucifen': ['Lucifen', '#3a4466'],
  'KiriKiri': ['KiriKiri', '#3a4466'],
  'NScripter': ['NScripter', '#3a4466'],
  'CatSystem2': ['CatSystem2', '#3a4466'],
  'Siglus': ['Siglus', '#3a4466'],
  // External app titles (launched via companion OCR): system key remains "Another app"
  // (AppTitles.SYSTEM); the third element is the display label shown in the UI.
  'Another app': ['Other apps', '#5d6b5a', 'Other apps'],
  // GameNative games have their own shelf separate from generic external apps.
  'GameNative': ['GameNative', '#4a6b7a', 'GameNative'],
};

/**
 * What each console is called, by its key (Console.kt's; Places.NAMES in Kotlin has the same): on
 * a tab or in a short place, then in a sentence. Never the key itself ("PSVITA", "NDS") nor a
 * shortening of ours ("DC", "Vita").
 */
const CONSOLE_NAMES = {
  psp: ['PSP', 'PSP'], dc: ['Dreamcast', 'Dreamcast'], '3ds': ['3DS', 'Nintendo 3DS'], nds: ['DS', 'Nintendo DS'],
  ps1: ['PS1', 'PlayStation'], ps2: ['PS2', 'PlayStation 2'], psvita: ['PS Vita', 'PS Vita'], switch: ['Switch', 'Nintendo Switch'],
  system4: ['System 4', 'System 4'], bgi: ['BGI', 'BGI'], lucifen: ['Lucifen', 'Lucifen'],
  kirikiri: ['KiriKiri', 'KiriKiri'], nscripter: ['NScripter', 'NScripter'], catsystem2: ['CatSystem2', 'CatSystem2'], siglus: ['Siglus', 'Siglus'],
  saturn: ['Saturn', 'Sega Saturn'], pc98: ['PC-98', 'PC-98'],
};
/**
 * The cores that play a PC game engine's games (Places.ENGINES in Kotlin): each engine has its
 * own place in the game lists ("System 4", "BGI").
 */
const ENGINES = {system4: 'System 4', bgi: 'BGI', lucifen: 'Lucifen', kirikiri: 'KiriKiri', nscripter: 'NScripter', catsystem2: 'CatSystem2', siglus: 'Siglus'};
/** The core that plays each PC engine's games, as its line and case say it. */
const CORES = {system4: 'xsystem4', bgi: 'openbgi', lucifen: 'lucifen', kirikiri: 'kirikiri', nscripter: 'nscripter', catsystem2: 'catsystem2', siglus: 'siglus'};
/** A console's name on a tab: by its key, else by its system's name, else what its emulator calls it. */
const tabName = (key, system, short) => CONSOLE_NAMES[key]?.[0] || LOOKS[system]?.[0] || short || system || '';
/** A console's name in a sentence or a header. */
const fullName = (key, system) => CONSOLE_NAMES[key]?.[1] || LOOKS[system]?.[2] || system || '';
/** The colour of a console's band on a spine. */
const bandOf = game => (LOOKS[game.system] || LOOKS[fullName(game.console, game.system)] || [])[1] || '';

const made_up = {
  asset(path) {
    const request = new XMLHttpRequest();
    request.open('GET', path, false);
    request.send();
    return request.responseText;
  },
  assetData(path) {
    const request = new XMLHttpRequest();
    request.open('GET', path, false);
    request.overrideMimeType('text/plain; charset=x-user-defined');
    request.send();
    return btoa(Array.from(request.responseText, c => String.fromCharCode(c.charCodeAt(0) & 255)).join(''));
  },
  themes: () => JSON.stringify(['kon.json', 'mono.json', 'paper.json', 'solarized.json']),
  icon: () => '30 Solarized',
  pickIcon() { say('Choose an icon'); },
  // "#…,noaccess" shows the library before file access is allowed; "#…,empty" a library with no games.
  hasAccess: () => !location.hash.includes('noaccess'),
  askAccess() {},
  games: () => JSON.stringify(location.hash.includes('empty') || location.hash.includes('noaccess') ? [] : [
    {id: 'ULJM05887', title: 'STEINS;GATE', path: '/g/sg.iso', console: 'psp', system: 'PlayStation Portable', script: true, chars: 184220, activeMs: 25400000, last: '2026-11-01'},
    {id: 'ULJS00219', title: '428 〜封鎖された渋谷で〜', path: '/g/428.iso', console: 'psp', system: 'PlayStation Portable', script: true, chars: 40212, activeMs: 7400000, last: '2026-10-28'},
    {id: 'ULJM05821', title: 'CHAOS;HEAD らぶChu☆Chu!', path: '/g/ch.iso', console: 'psp', system: 'PlayStation Portable', script: true},
    // Sample entries testing filename cleanup, non-standard IDs, and console display names.
    {id: 'SLUS-20395', title: 'CHULIP (USA) (1)', path: '/g/chulip.iso', console: 'ps2', system: 'PlayStation 2', script: false},
    {id: 'PCSG00488', title: 'Sora no Kiseki FC Evolution (Japan) [!]', path: '/g/sora', console: 'psvita', system: 'PlayStation Vita', script: false},
    {id: 'T-1234', title: 'July', path: '/g/july.gdi', console: 'dc', system: 'Dreamcast', script: true},
    {id: 'APP-PARANORMASIGHT', title: 'PARANORMASIGHT_ THE SEVEN MYSTERIES OF HONJO', path: 'app:app.gamenative/a#1', console: 'app', system: 'Another app', via: 'GameNative', chars: 5120, activeMs: 1900000, last: '2026-11-18'},
  ]),
  // "#…,missing": supported games that are not in the library are shown too.
  showsMissing: () => made_up.missingOn ?? location.hash.includes('missing'), showMissing(on) { made_up.missingOn = on; },
  missing: () => JSON.stringify(!made_up.showsMissing() ? [] : [['SLPS-25918', 'アマガミ', 'ps2', 'PlayStation 2'], ['ULJM05821X', 'グリザイアの果実', 'psp', 'PSP'],
    ['SCPS-10131', 'アコンカグア', 'ps1', 'PlayStation'], ['SLPM-66302', 'CLANNAD', 'ps2', 'PlayStation 2']]
    .map(([id, title, console, system]) => ({id, title, console, system, path: `missing://${console}/${id}`, script: true, missing: true}))),
  ocrSet: () => JSON.stringify(['PCSG00488']),
  setupSteps: () => JSON.stringify(['folders', 'cores', 'dictionaries', 'anki', 'marks', 'gamenative']),
  // "#…,hasdict": a dictionary is installed (the setup's dictionary step is then done by itself).
  hasDictionary: () => location.hash.includes('hasdict'),
  // "#…,nobios": the PS2 has no BIOS and the Vita's firmware is still zipped.
  bios: () => JSON.stringify(location.hash.includes('nobios') ? {
    ps2: 'No PlayStation 2 BIOS found. Put your BIOS file (about 4 MB, usually a .bin file) in Games/BIOS/PS2.',
    psvita: 'The PS Vita firmware in Games/BIOS/Vita is still zipped. Unzip it there: the firmware file itself is needed (PSP2UPDAT.PUP or PSVUPDAT.PUP).',
  } : {}),
  gameTypes: () => JSON.stringify([{name: 'PSP', types: ['iso', 'cso', 'chd', 'pbp', 'elf', 'prx']}, {name: 'Dreamcast', types: ['chd', 'cdi', 'gdi', 'cue', 'iso']},
    {name: 'PS1', types: ['cue', 'bin', 'img', 'iso', 'chd', 'ecm', 'mds', 'pbp', 'm3u', 'exe', 'psexe']}, {name: 'DS', types: ['nds']}]),
  hasGameNative: () => true,
  hasController: () => location.hash.includes('pad'),
  version: () => '0.5.9',
  addTitle(name, activity, label) { say('Add game from ' + label); },
  stats: () => JSON.stringify({
    today: {chars: 1186, activeMs: 620000, text: '1,186字 · 6,910/h · 10m'},
    total: {chars: 224432, activeMs: 32800000, text: '224,432字 · 24,630/h · 9h 06m'},
    days: Array.from({length: 30}, (_, i) => ({day: 'd' + i, chars: 500 + (i * 7919) % 4000})),
    games: [{id: 'ULJM05887', title: 'STEINS;GATE', chars: 184220, activeMs: 25400000, text: '184,220字 · 7h 03m'},
      {id: 'APP-EVER17', title: 'ever 17 (Japan)', chars: 900, activeMs: 400000, text: '900字 · 6m'}],
    daysRead: 212,
    // A year of days for the Statistics page, the newest first.
    year: Array.from({length: 380}, (_, i) => { const d = new Date(); d.setDate(d.getDate() - i); const v = (i * 7919 + 13) % 23;
      return {day: `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`, chars: v < 5 || i > 330 ? 0 : 900 + v * 430, ms: v < 5 || i > 330 ? 0 : 600000 + v * 90000}; }),
  }),
  // Three games' sessions, one of them skipped through, for the pages of recorded reading (history.js).
  readingHistory(view, key, from) {
    const gone = made_up.goneReading ||= [];
    const day = back => { const d = new Date(); d.setDate(d.getDate() - back); return `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`; };
    const titles = {ULJM05887: 'STEINS;GATE', ULJS00219: '428 〜封鎖された渋谷で〜', PCSG00488: '空の軌跡FC Evolution'};
    const all = [];
    Object.keys(titles).forEach((game, g) => { for (let i = 0; i < 9 - g * 3; i++) for (let s = 0; s <= (i + g) % 2; s++) {
      const start = new Date(day(i * 2) + 'T' + String(9 + s * 9).padStart(2, '0') + ':12:00').getTime();
      all.push({day: day(i * 2), game, session: g * 100 + i * 2 + s, started: start, last: start + 2.7e6, chars: i === 1 && s ? 91200 : 2100 + i * 731, ms: 1.2e6 + i * 2e5});
    } });
    all.push({day: day(2), game: 'ULJM05887', session: 0, started: 0, last: 0, chars: 3120, ms: 1.5e6, other: true});
    if (view === 'graph') {
      const length = key ? 10 : 7, now = new Date(), start = key ? new Date(key + '-01T12:00:00') : new Date(now.getFullYear(), now.getMonth() - 13, 1, 12);
      // Earlier months too, for a graph with something to show.
      for (let i = 1; i < 13; i++) for (let d = 0; d < 9; d++) all.push({day: day(i * 29 + d * 3), game: Object.keys(titles)[(i + d) % 3], chars: 900 + (i * 7919 + d * 104729) % 9000, ms: 2e6});
      const columns = [];
      for (const at = start; key ? at.getMonth() === Number(key.slice(5)) - 1 : at <= now; key ? at.setDate(at.getDate() + 1) : at.setMonth(at.getMonth() + 1)) columns.push(`${at.getFullYear()}-${String(at.getMonth() + 1).padStart(2, '0')}-${String(at.getDate()).padStart(2, '0')}`.slice(0, length));
      const rows = columns.map(by => { const of = all.filter(one => one.day.slice(0, length) === by && !gone.flat(1).includes(one.session)), sum = list => list.reduce((s, one) => s + one.chars, 0);
        return {key: by, chars: sum(of), ms: of.reduce((s, one) => s + one.ms, 0), days: new Set(of.map(one => one.day)).size,
          games: Object.keys(titles).map(game => ({title: titles[game], chars: sum(of.filter(one => one.game === game))})).filter(one => one.chars).sort((a, b) => b.chars - a.chars)}; });
      const top = Math.ceil(Math.max(...rows.map(one => one.chars)) / 3e4) * 3e4;
      return JSON.stringify({top, tall: 30, rows: rows.map(one => ({...one, dots: one.chars ? Math.max(1, Math.round(one.chars / top * 30)) : 0}))});
    }
    const some = all.filter(one => !gone.flat(1).includes(one.session) && one.day >= from && (view === 'games' || view === 'days' || (view === 'game' ? one.game : one.day) === key))
      .sort((a, b) => a.day < b.day ? 1 : a.day > b.day ? -1 : 0);
    const groups = new Map();
    for (const one of some) { const by = view === 'game' || view === 'days' ? one.day : one.game; groups.set(by, [...(groups.get(by) || []), one]); }
    const row = (kind, by, under, of) => ({kind, key: by, title: titles[by] || '', under, chars: of.reduce((sum, one) => sum + one.chars, 0), ms: of.reduce((sum, one) => sum + one.ms, 0),
      fast: of.some(one => one.chars > 9e4), ownChars: of.filter(one => !one.other).reduce((sum, one) => sum + one.chars, 0), others: of.some(one => one.other),
      day: of[0].day, started: of[0].started, last: of[0].last, own: of.filter(one => !one.other).map(one => [one.session, one.day])});
    const rows = [];
    for (const [by, of] of groups) {
      if (view === 'games') { rows.push(row(3, by, false, of)); continue; }
      if (view === 'days') { rows.push({...row(4, by, false, of), title: [...new Set(of.map(one => titles[one.game]))].join(', ')}); continue; }
      const mine = of.filter(one => !one.other), other = of.filter(one => one.other);
      const alone = view === 'game' && mine.length === 1;
      if (mine.length && !alone) rows.push(row(0, by, false, mine));
      for (const one of mine) rows.push(row(1, by, !alone, [one]));
      if (other.length) rows.push(row(2, by, false, other));
    }
    if (view === 'games') rows.sort((a, b) => b.chars - a.chars);
    return JSON.stringify({rows, title: titles[key] || '', days: new Set(some.map(one => one.day)).size});
  },
  deleteReading(records) { made_up.goneReading.push(JSON.parse(records).map(one => one[0])); return made_up.goneReading.length; },
  undoReading() { made_up.goneReading.pop(); }, restoreReading() { made_up.goneReading.length = 0; },
  deletedReading: () => (made_up.goneReading || []).flat().length * 2100,
  statsFolder: () => JSON.stringify({path: '/storage/emulated/0/Furoshiki/Stats', devices: 2, access: true}),
  askStatsFolder() { say('Statistics folder'); },
  goal: kind => { try { return Number(localStorage.getItem('goal-' + kind) ?? {daily: 9000, yearly: 3000000}[kind] ?? 0); } catch (e) { return 0; } },
  setGoal(kind, value) { try { localStorage.setItem('goal-' + kind, String(value)); } catch (e) { /* this run */ } },
  folders: () => JSON.stringify(location.hash.includes('empty') ? [] : ['/storage/emulated/0/Games', '/storage/1A2B-3C4D/Games/PSP']),
  allGames: () => true, setAllGames() {},
  // The build's own records where the page was laid out with them, else two made up.
  titles() {
    const request = new XMLHttpRequest();
    request.open('GET', 'titles.json', false);
    try { request.send(); } catch (e) { return made_up.someTitles(); }
    return request.status === 200 ? request.responseText : made_up.someTitles();
  },
  someTitles: () => JSON.stringify({
    ULJM05887: {key: 'steins-gate', title: 'STEINS;GATE', english: 'STEINS;GATE', jiten: 283, jiten_difficulty: 2.9, jiten_words: 281963, tracker_title: '', guide: 'steins-gate', more: 7,
      people: [{name: '岡部 倫太郎', romaji: 'Okabe Rintarou'}, {name: '牧瀬 紅莉栖', romaji: 'Makise Kurisu'}, {name: '椎名 まゆり', romaji: 'Shiina Mayuri'}]},
    ULJS00219: {key: '428-shibuya', title: '428 〜封鎖された渋谷で〜', english: '428: Shibuya Scramble', jiten: 127014, jiten_difficulty: 2.58, jiten_words: 248290, tracker_title: '', guide: '', people: [], more: 0},
  }),
  tracker: () => location.hash.includes('untracked') ? '' : JSON.stringify({at: Date.now(), jiten: {283: {read: 138093, total: 695712, unique: 16181, speed: 9000,
    sessions: 26, difficulty: 2.93, coverage: 84.23, hours: 15.35, last: '2026-11-10'}}, title: {}}),
  trackerAddress: () => 'https://tracker.example:8788',
  askTrackerAddress() { say('Type the study tracker\'s address'); },
  reading: () => JSON.stringify({days: Array.from({length: 30}, (_, i) => ({day: 'd' + i, chars: (i * 7919) % 4000})), lines: 2140}),
  openLog(game) { say('Backlog of ' + game); },
  haptics: () => true, setHaptics() {}, hasVibrator: () => true,
  reducedMotion: () => localStorage.getItem('reduced-motion') === '1', setReducedMotion(on) { localStorage.setItem('reduced-motion', on ? '1' : '0'); },
  settingsIndex: () => JSON.stringify([{section: 'TEXT_PANEL', page: 'Text panel', key: 'reader_furigana', title: 'Furigana'},
    {section: 'POPUP', page: 'Popup', key: 'reader_screen_text', title: 'Tap to look up'},
    {section: 'POPUP', page: 'Popup', key: 'reader_popup_theme', title: 'Style'}, {section: 'CARDS', page: 'Anki', key: 'reader_open_anki', title: 'Anki setup'},
    {section: 'READING_CLOCK', page: 'Reading clock', key: 'reader_idle_seconds', title: 'Idle timeout'},
    {section: 'SOURCES', page: 'Text output', key: 'reader_clipboard_auto', title: 'Copy lines to clipboard'}]),
  openSetting(section, key) { say('Open ' + section + ' at ' + key); },
  twoScreens: () => location.hash.includes('two'),
  // "#kon,0,home" shows the page as a device's home screen has it.
  homeScreen: () => location.hash.includes('home') || location.hash.startsWith('#lower') ? 'on' : 'off',
  setHomeScreen(on) { say(on ? 'Home screen on' : 'Home screen off'); },
  // "#…,core:psp" and the like: what a native page asked this one to open.
  opening: () => { const asked = made_up.asked ? '' : /open:([\w-]+)/.exec(location.hash)?.[1]; made_up.asked = true; return asked ? JSON.stringify({what: asked}) : ''; },
  searchWords() { try { return made_up.asset('search_words.json'); } catch (e) { return '{}'; } },
  recommended: () => JSON.stringify([{file: 'jmdict.zip', name: 'JMdict', mb: 15, kind: 'Words', on: true}, {file: 'kanjidic.zip', name: 'KANJIDIC', mb: 1, kind: 'Kanji', on: true},
    {file: 'jiten.zip', name: 'Jiten', mb: 8, kind: 'Frequency', on: true}]),
  achievementsUser: () => location.hash.includes('player') ? 'player' : '', achievementsLogin() { say('RetroAchievements'); },
  achievementsHardcore: () => false, setAchievementsHardcore() {},
  toolbar: () => true, setToolbar() {}, padLayout: () => 'auto', setPadLayout() {},
  padMarks: () => made_up.marks || '', setPadMarks(marks) { made_up.marks = marks; },
  padMarksExample: () => JSON.stringify({system: 'PS2', console: {marks: ['×', '○', '□', '△'], keys: {}}, own: {marks: ['A', 'B', 'X', 'Y'], keys: {}}, names: {}}),
  playing: () => location.hash.includes('playing') ? JSON.stringify({path: '/g/sg.iso', console: 'psp', game: 'ULJM05887'}) : '',
  status: () => JSON.stringify({battery: 87, charging: true, wifi: true, online: true, volume: 60, brightness: 70, dim: true,
    storage: [{name: 'Device', free: 81e9, total: 256e9}, {name: 'Card', free: 310e9, total: 512e9}]}),
  volume: () => 60, brightness: () => 70, home() {},
  apps: () => JSON.stringify([{label: 'AnkiDroid', package: 'com.ichi2.anki', activity: 'a'}, {label: 'Calendar', package: 'com.android.calendar', activity: 'a'},
    {label: 'Firefox', package: 'org.mozilla.firefox', activity: 'a'}, {label: 'GameNative', package: 'app.gamenative', activity: 'a'},
    {label: 'Minecraft', package: 'com.mojang.minecraftpe', activity: 'a', game: true},
    {label: 'Syncthing-Fork', package: 'com.github.catfriend1.syncthingandroid', activity: 'a'}, {label: 'Tailscale', package: 'com.tailscale.ipn', activity: 'a'}]),
  openApp(name) { say('Open ' + name); }, system(what) { say('Android: ' + what); },
  remote(what) { say(what); },
  services: () => JSON.stringify({tracker: 'x', furochibi: 'x', guides: 'x'}), askServices() {},
  wide: () => JSON.stringify({value: 'off', choices: ['off', '21:9', '32:9'], consoles: ['Switch']}), setWide() {},
  labels: () => JSON.stringify(location.hash.includes('renamed') ? {'Settings/Theme': 'Colours', 'Page/Settings': 'Options'} : {}),
  askLabel(key) { say('Rename ' + key); }, setLabel() {}, copyLabels() {},
  // `#…,published` shows a published build's Update row (GitHub's releases) in place of the dev line's.
  update: () => location.hash.includes('published') ? '' : JSON.stringify({mine: '0.3.0', version: '0.3.1', url: 'x', newer: true}), openUpdate() {},
  release: () => JSON.stringify({mine: '0.2.5', version: '0.2.6', newer: true, checked: 1}), checkRelease() {}, installRelease() {}, shareLog() {},
  consoles: () => JSON.stringify([{key: 'psp', short: 'PSP', system: 'PlayStation Portable'}, {key: 'ps2', short: 'PS2', system: 'PlayStation 2'},
    {key: 'psvita', short: 'VITA', system: 'PlayStation Vita'}, {key: 'dc', short: 'DC', system: 'Dreamcast'}, {key: 'nds', short: 'NDS', system: 'Nintendo DS'}]),
  layer: (console, game) => JSON.stringify([
    {key: 'picture.resolution', label: 'Internal resolution', kind: 1, value: '2', shown: '2×', set: !!console, from: console ? '' : 'Per console', low: 1, high: 8, step: 1, choices: []},
    {key: 'sound.volume', label: 'Volume', kind: 1, value: '100', shown: '100', set: false, from: 'All consoles', low: 0, high: 100, step: 1, choices: []},
    {key: 'picture.aspect', label: 'Aspect ratio', kind: 2, value: 'auto', shown: 'auto', set: false, from: game ? 'Console setting' : 'Default', choices: ['auto', '4:3', '16:9', 'stretch']},
    {key: 'picture.vsync', label: 'Vertical sync', kind: 0, value: '1', shown: 'On', set: false, from: 'Default', choices: []},
    {key: 'picture.frame_limit', label: 'Limit frame rate', kind: 0, value: '1', shown: 'On', set: false, from: 'Default', choices: []},
  ]),
  setSetting() {},
  openScripts(console) { say('Scripts of ' + console); },
  addFolder() { say('Choose a folder'); }, removeFolder() {}, play(path) { say('Play ' + path); }, open(what) { say('Open ' + what); },
  // The box art window's sources (BoxArt.kt), made up: pictures drawn here, a sleeve from "a file".
  artSources: () => JSON.stringify({vndb: true, collections: true, screenscraper: false, account: ''}),
  setArtSource() {}, askScreenScraper() { say('ScreenScraper account'); },
  boxArtList(key, id, path, title, name) {
    const search = (made_up.search = (made_up.search || 0) + 1);
    const art = (colour, w, h, label) => 'data:image/svg+xml,' + encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" width="${w}" height="${h}"><rect width="100%" height="100%" fill="${colour}"/><rect y="0" width="100%" height="${h / 10}" fill="#111"/><text x="50%" y="55%" font-size="${w / 8}" text-anchor="middle" fill="#fff" font-family="sans-serif">${label}</text></svg>`);
    setTimeout(() => ['ScreenScraper', 'VNDB', 'Collections'].forEach(source => BoxArt.state(search, source, source === 'ScreenScraper' ? 'Off' : 'Searching')));
    setTimeout(() => {
      [['#2b5ca8', 'Limited edition', 'JA · 2009 · 500×710'], ['#a83a2b', 'Standard edition', 'JA · 2009 · 500×712'], ['#2ba86a', 'Best price', 'JA · 2011 · 351×500']]
        .forEach(([colour, label, meta], rank) => BoxArt.found(search, {source: 'VNDB', label, meta, url: art(colour, 500, 710, label.split(' ')[0]), rank}));
      BoxArt.state(search, 'VNDB', '3 found');
    }, 200);
    setTimeout(() => {
      BoxArt.found(search, {source: 'PS2 cover collection', label: "By the game's ID", meta: '', url: art('#6c4ab0', 600, 846, 'Disc ID'), rank: 0});
      BoxArt.state(search, 'Collections', '1 found');
    }, 350);
    return search;
  },
  boxArtKeep(key, id, source) { setTimeout(() => BoxArt.kept(source.startsWith('data:') ? source : 'covers/' + id + '.chosen.jpg'), 200); },
  boxArtWeb(query) { say('Browser: ' + query); },
  boxArtPaste: () => '',
  boxArtFile() {
    const sleeve = 'data:image/svg+xml,' + encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" width="1400" height="1000"><rect width="700" height="1000" fill="#333"/><rect x="700" width="40" height="1000" fill="#888"/><rect x="740" width="660" height="1000" fill="#2b5ca8"/><text x="1070" y="520" font-size="90" text-anchor="middle" fill="#fff" font-family="sans-serif">FRONT</text></svg>');
    setTimeout(() => BoxArt.picture(sleeve, 'file'), 100);
  },
  // A scan as the app tells it: two consoles looked through, then over.
  scan() { Front.scanning('PSP · 1 of 2'); setTimeout(() => Front.scanning('PS Vita · 2 of 2'), 300); setTimeout(() => Front.scanning(''), 600); },
};

const host = window.FuroshikiHost || made_up;
const $ = id => document.getElementById(id);

const state = {
  themes: {},
  theme: 'kon',
  // What is behind the page: 'off', 'tea' (cycle all six) or one flavour key (tea.js).
  background: 'off',
  games: [],
  // Games with a published script that are not in the library (Settings › Library), each with `missing`.
  missing: [],
  stats: null,
  pages: [],
  page: 0,
  chosen: {},
  // Whose settings the Consoles page shows: all consoles, one, or one game.
  scope: {console: '', game: '', name: 'All consoles', tag: 'All'},
  // The last game chosen on a console's page: "Only this game" among the choices.
  lastGame: null,
  picking: null,
  // The shelf's order: keys in priority, "last,title" (a "!" after one turns it round), the desktop's shelf/sort.
  order: 'last',
  // The game in play behind the page ({path, console, game}), where the page is the home screen.
  playing: null,
  // The device: battery, network, volume, brightness (host.status).
  status: null,
  // The title records by game ID (host.titles): English names, people, box pictures.
  titles: {},
  // What the study tracker said last (host.tracker), or null.
  tracker: null,
  // The title in hand as a page of its own, over its shelf.
  stage: false,
};

// ---- The theme: the desktop's shelf themes (home/shelf), six colours as the page's variables ----

function loadThemes() {
  for (const file of JSON.parse(host.themes())) {
    try {
      state.themes[file.replace('.json', '')] = JSON.parse(host.asset('themes/' + file));
    } catch (error) {
      console.error(error);
    }
  }
  // Kon unless another was chosen (a look of the page before this one is no longer one).
  if (!state.themes[state.theme]) state.theme = Object.keys(state.themes)[0];
  try {
    const order = localStorage.getItem('order');
    if (order && orderKeys(order).length) state.order = order;
  } catch (e) { /* no storage here */ }
  try {
    const kept = localStorage.getItem('look');
    if (kept && state.themes[kept]) state.theme = kept;
    const bg = localStorage.getItem('background') || 'off';
    const validBg = bg === 'off' || bg === 'tea' || Tea.FLAVOURS.some(one => one.key === bg);
    state.background = validBg ? bg : 'off';
  } catch (e) { /* no storage here: the first theme */ }
}

/** The background drawn with the theme in use: the tea check is Paper's, off on any other. */
const backgroundShown = () => state.theme === 'paper' ? state.background : 'off';

function applyTheme() {
  const theme = state.themes[state.theme] || {};
  if (state.themes[state.theme]) host.keepTheme?.(state.theme);
  const root = document.documentElement.style;
  for (const key of ['ground', 'raised', 'ink', 'muted', 'accent', 'rule']) {
    if (theme[key]) root.setProperty('--' + key, theme[key]);
  }
  // The ink over the ground, as a colour of its own: a WebView without color-mix draws it too.
  const ink = /^#(..)(..)(..)$/.exec(theme.ink || '');
  const over = share => ink ? `rgba(${ink.slice(1).map(part => parseInt(part, 16)).join(', ')}, ${share})` : 'rgba(128, 128, 128, .12)';
  root.setProperty('--tint', over(.07));
  root.setProperty('--press', over(.14));
  root.setProperty('--thumb', clearerOn(theme.accent, theme.ink, theme.ground) || 'var(--ink)');
  window.Neo?.onTheme?.();
  fit();
  Tea.show(backgroundShown(), () => !page()?.shelf || state.stage || !!window.Neo?.heroOpen?.());
}

/** True when running on the secondary display (index.html#lower), which mirrors the selected item and actions from the primary display (see Lower below). */
const LOWER = location.hash.startsWith('#lower');

/**
 * Computes the UI scale factor (--s, relative to the 1280x720 desktop baseline) and layout mode
 * classes: wide (landscape phones/handhelds >= 1.7 aspect: side-by-side detail and list), square
 * (open foldables and landscape tablets up to 16:10: detail card above full-width shelf), tall
 * (portrait phones and closed foldables), and dual-screen (top screen shelf-only, bottom screen
 * shows details and touch actions).
 */
/** Available UI text sizes, persisted in localStorage and synced to the secondary display. */
const TEXT_SIZES = [['Small', .9], ['Normal', 1.1], ['Large', 1.3], ['Extra large', 1.5]];
function textSizeIndex() {
  if (LOWER && window.lowerTextSize !== undefined) return window.lowerTextSize;
  let kept = 1;
  try { const said = localStorage.getItem('text-size'); if (said !== null) kept = Number(said); } catch (e) { /* normal */ }
  return kept >= 0 && kept < TEXT_SIZES.length ? kept : 1;
}
const textSize = () => TEXT_SIZES[textSizeIndex()][1];
function setTextSize(index) {
  const next = Math.max(0, Math.min(TEXT_SIZES.length - 1, index));
  try { localStorage.setItem('text-size', String(next)); } catch (e) { /* this run */ }
  fit();
  rebuild();
}

function fit() {
  const width = innerWidth, height = innerHeight, shape = width / height;
  const body = document.body.classList;
  body.toggle('lower', LOWER);
  body.toggle('two', !LOWER && !!host.twoScreens?.());
  body.toggle('square', shape >= .8 && shape < 1.7);
  body.toggle('tall', shape < .8);
  let scale;
  if (LOWER) scale = Math.min(width / 600, height / 520);
  else if (shape >= 1.7) {
    scale = Math.min(height / 720, width / 1180);
    // A phone on its side: text as large as when it is held upright, the page scrolling instead.
    if (height < 440) scale = Math.max(scale, Math.min(height / 560, width / 1180 * 1.3));
  } else if (shape >= .8) scale = Math.min(width / 860, height / 760);
  else scale = width / 560;
  // A list page's rows are a finger's size on every screen: only the text size changes them.
  document.documentElement.style.setProperty('--t', (textSize() / 1.1).toFixed(3));
  // Apply the Display text size setting, plus a 12% boost on dual-screen primary displays.
  scale *= textSize() * (!LOWER && host.twoScreens?.() ? 1.12 : 1);
  document.documentElement.style.setProperty('--s', Math.max(.45, Math.min(scale, 2.6)).toFixed(3) + 'px');
}

/** Formats a date as YYYY/MM/DD (or YYYY/MM/DD HH:MM with time). */
const two = n => String(n).padStart(2, '0');
const ymd = date => `${date.getFullYear()}/${two(date.getMonth() + 1)}/${two(date.getDate())}`;
const ymdTime = date => `${ymd(date)} ${two(date.getHours())}:${two(date.getMinutes())}`;
/** A place in a list as "01 / 73". */
const counter = (at, count) => `${two(at)} / ${two(count)}`;

function tick() {
  const now = new Date();
  const time = now.getHours() + ':' + String(now.getMinutes()).padStart(2, '0');
  $('clock').textContent = time;
  const version = $('build-version');
  if (version && !version.textContent) version.textContent = appVersion();
  if (LOWER) {
    $('away-clock').textContent = time;
    $('away-date').textContent = ymd(now);
    // The shown page's own clock: its markup is made again only when the choice changes.
    const shown = document.querySelector('#lowpage .lclock');
    if (shown) shown.textContent = time;
  }
}

// ---- The device, where Furoshiki is its home screen: said in the head, set on the System page ----

const percent = n => n >= 0 ? n + '%' : 'Not set';

/** The battery and the network as the head says them. */
function statusWords(status) {
  if (!status) return '';
  // A phone's header has one line: the battery alone (the system's own bar has the rest).
  if (document.body.classList.contains('tall')) return status.battery >= 0 ? status.battery + '%' : '';
  return [
    status.wifi ? 'Wi-Fi' : status.online ? 'Online' : 'No network',
    status.battery >= 0 ? status.battery + '%' + (status.charging ? ' charging' : '') : '',
  ].filter(Boolean).join(' · ');
}

function readStatus() {
  // The battery and the network in the head, as the home screen or not.
  try { state.status = host.status ? JSON.parse(host.status()) : null; } catch (error) { console.error(error); }
  $('status').textContent = statusWords(state.status);
}

// ---- Figures ----

const number = n => (n || 0).toLocaleString('en-US');
/** A number with what it counts: "1 session", "1,200 characters". */
const counted = (n, one) => `${number(n)} ${one}${n === 1 ? '' : 's'}`;

function playTime(ms) {
  const minutes = Math.floor((ms || 0) / 60000);
  return minutes < 60 ? minutes + 'm' : Math.floor(minutes / 60) + 'h ' + String(minutes % 60).padStart(2, '0') + 'm';
}

// ---- What a title is: its record, and whose figures are shown ----

const recordOf = game => state.titles[game.id] || null;
const hasJapanese = text => /[\u3040-\u30ff\u3400-\u9fff]/.test(text || '');
/**
 * Text that may be Japanese (a game's name, a person's) put in an element: the page is English
 * (lang="en"), and what is Japanese says so, for a screen reader's voice and the glyphs' forms.
 */
function putText(element, text) {
  element.textContent = text || '';
  if (hasJapanese(text)) element.lang = 'ja'; else element.removeAttribute('lang');
}
const dayText = day => day ? day.replace(/-/g, '/') : 'Not yet';

/**
 * A title taken from a file's name, as it is shown (the file is never renamed): the dump's tags at
 * its end go ("CHULIP (USA) (1)", "Game (Japan) [!]"), and the "_ " a file name has in the place
 * of ": " comes back ("PARANORMASIGHT_ THE SEVEN MYSTERIES"). A disc's number stays.
 */
const DUMP_TAG = /^(USA|Japan|Europe|World|Asia|Korea|China|Taiwan|Hong Kong|Australia|Brazil|Canada|France|Germany|Italy|Spain|Netherlands|Sweden|Russia|UK|NTSC(-[UJ])?|PAL|En|Ja|Fr|De|Es|It|Nl|Pt|Sv|Ko|Zh|Ru|Rev ?[0-9A-Z.]+|v?[0-9][0-9.]*|Beta ?[0-9]*|Demo|Proto(type)?|Unl|Alt ?[0-9]*|Sample)$/i;
function cleanTitle(title) {
  let text = String(title || '');
  for (;;) {
    // Square brackets at the end always; round ones only where every part is a dump's tag
    // (a game script's "作り話 (A Made-up Game)" is a name). TitleText.kt has the same rule.
    const square = /\s*\[[^\[\]]*\]\s*$/.exec(text);
    const round = /\s*\(([^()]*)\)\s*$/.exec(text);
    let cut;
    if (square) cut = text.slice(0, square.index);
    else if (round && round[1].split(',').every(part => DUMP_TAG.test(part.trim()))) cut = text.slice(0, round.index);
    else break;
    if (!cut.trim()) break;
    text = cut;
  }
  return text.replace(/_ /g, ': ').replace(/\s{2,}/g, ' ').trim() || String(title || '');
}

/**
 * Settings › Library › Game titles: prefer English (default) or native Japanese titles in the
 * library, persisted in localStorage under 'titles' (matching desktop library/titles).
 */
let titlesJapanese = null;
const japaneseTitles = () => {
  if (titlesJapanese === null) {
    try { titlesJapanese = localStorage.getItem('titles') === 'japanese'; } catch (e) { titlesJapanese = false; }
  }
  return titlesJapanese;
};
function setJapaneseTitles(on) {
  titlesJapanese = !!on;
  try { localStorage.setItem('titles', on ? 'japanese' : 'english'); } catch (e) { /* this run */ }
}

/**
 * What the shelf calls a game: its record's English name, else its own title tidied (the desktop's
 * ShelfTitleOf). With Japanese first: its record's own title, else its own title where that is
 * Japanese, else as before.
 */
const shelfName = game => {
  const record = recordOf(game);
  if (japaneseTitles()) {
    if (record?.title) return record.title;
    if (hasJapanese(game.title)) return cleanTitle(game.title);
  }
  return record?.english || cleanTitle(game.title);
};
/** The game's other name, for the line under the first: its own under its English one, or the other way round. */
const otherName = game => {
  const record = recordOf(game);
  const other = japaneseTitles() ? (record?.english || '') : (record?.english ? cleanTitle(game.title) : '');
  return other && other !== shelfName(game) ? other : '';
};

/** Returns the game's disc/title ID for display, hiding internal "APP-" prefixes. */
const shownId = game => /^APP-/i.test(String(game?.id || '')) ? '' : String(game?.id || '');

/** How a game's text is read, in words: its mark on the spine says the same. */
const READ_BY = {script: 'Game script', ocr: 'OCR', unset: 'No script'};
const READ_ICONS = {
  // Furoshiki's ふ, its icon's four shards (home/icon/furoshiki.svg).
  script: '<svg viewBox="50 60 418 386" fill="currentColor"><polygon points="170,72 316,96 330,150 184,126"/><polygon points="204,174 272,174 366,272 366,322 264,434 176,434 292,314 292,284"/><polygon points="104,282 168,282 124,412 60,412"/><polygon points="378,252 438,252 458,384 398,384"/></svg>',
  ocr: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.6"><circle cx="6.5" cy="14" r="3.6"/><circle cx="17.5" cy="14" r="3.6"/><path d="M10.1 14h3.8M2.9 14 4.4 8M21.1 14 19.6 8"/></svg>',
  unset: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linejoin="miter"><path d="M7 4h7l4 4v12H7z M14 4v4h4"/><path d="M4 22 21 2" stroke-width="2.4"/></svg>',
};
/** How a game is read, as an icon (Furoshiki's ふ, spectacles, a struck page), with its words for a reader of the screen. */
function readMark(read, cls) {
  const mark = document.createElement('i');
  mark.className = (cls || 'mark') + ' ' + read;
  mark.title = 'Text source: ' + READ_BY[read];
  mark.setAttribute('aria-label', mark.title);
  mark.innerHTML = READ_ICONS[read] || READ_ICONS.unset;
  return mark;
}

/** When a game's saved-and-quit state was written, as the page writes days and times (2026/12/10 01:59). */
function stateText(ms) {
  const d = new Date(ms), two = n => String(n).padStart(2, '0');
  return `${d.getFullYear()}/${two(d.getMonth() + 1)}/${two(d.getDate())} ${two(d.getHours())}:${two(d.getMinutes())}`;
}
/** A game whose next start offers the state it was saved and quit in: a mark, with its words for a reader of the screen. */
function stateMark(game, cls) {
  const mark = document.createElement('i');
  mark.className = (cls || 'mark') + ' state';
  mark.title = 'Saved state, ' + stateText(game.state);
  mark.setAttribute('aria-label', mark.title);
  mark.innerHTML = '<svg viewBox="0 0 24 24" fill="currentColor"><path d="M6 3h12v18l-6-4.5L6 21z"/></svg>';
  return mark;
}

// ---- Jiten: the shelf's difficulty badge and word count (home/src/jiten.cpp is the desktop's) ----

/** Jiten's bands, as its site names them by the whole part of the difficulty, and their colours. */
const JITEN_BANDS = [['Beginner', '#859900'], ['Easy', '#859900'], ['Average', '#2aa198'], ['Hard', '#b58900'], ['Expert', '#cb4b16'], ['Insane', '#dc322f']];

/** A game's title on Jiten from its record: {difficulty, words}, {none: true} when looked for and not found, else null. */
function jitenOf(game) {
  return null;
}
const jitenBand = difficulty => JITEN_BANDS[Math.max(0, Math.min(5, Math.floor(Math.max(0, Math.min(5, difficulty)))))];
/** "Average 2.9", as Jiten's site says it ("Average (2.9/5)"). */
const jitenBadge = difficulty => jitenBand(difficulty)[0] + ' ' + Math.max(0, Math.min(5, difficulty)).toFixed(1);
const jitenWords = words => counted(words, 'word');

/** The study tracker's figures of a game's title (by its Jiten deck, else the tracker's own title), or null. */
function trackedOf(game) {
  const record = recordOf(game), kept = state.tracker;
  if (!record || !kept) return null;
  return (record.jiten && kept.jiten?.[record.jiten]) || (record.tracker_title && kept.title?.[record.tracker_title]) || null;
}

/** The later of the two last days: the tracker counts every device's reading. */
const lastDay = game => [trackedOf(game)?.last || '', game.last || ''].sort().pop();
const readOf = game => trackedOf(game)?.read ?? (game.chars || 0);
const timeOf = game => { const tracked = trackedOf(game); return tracked?.hours > 0 ? tracked.hours * 3.6e6 : game.activeMs || 0; };

/** The open spine's figures: the tracker's where it has the title, else this device's own. */
function gameFigures(game) {
  const tracked = trackedOf(game);
  if (!tracked) {
    return [['Characters', number(game.chars)], ['Play time', playTime(game.activeMs)], ['Last read', dayText(game.last)]];
  }
  const share = tracked.total > 0 ? ` · ${Math.round(100 * tracked.read / tracked.total)}%` : '';
  return [['Characters', number(tracked.read) + share], ['Play time', playTime(timeOf(game))], ['Last read', dayText(lastDay(game))]];
}

// ---- The pages along the foot ----

function makePages() {
  const pages = [];
  const consoles = new Map();
  // The games that are not in the library stand beside those that are, on their consoles' shelves.
  const all = state.games.concat(state.missing);
  for (const game of all) {
    if (!consoles.has(game.system)) consoles.set(game.system, []);
    consoles.get(game.system).push(game);
  }
  // Every title on one shelf first, then each console's (the desktop's floors).
  if (!state.games.length) pages.push(libraryWithoutGames());
  if (consoles.size > 1) pages.push({key: 'console:*', tab: 'All games', head: 'Library', sub: 'All games', shelf: true, rows: gameRows(all)});
  for (const [system, games] of consoles) {
    const key = games[0]?.console, short = games[0]?.short;
    pages.push({key: 'console:' + system, tab: tabName(key, system, short), head: 'Library', sub: fullName(key, system), shelf: true, rows: gameRows(games)});
  }
  pages.push(statisticsPage());
  pages.push(consolesPage());
  // The device's home screen has the device's own pages too.
  if (host.homeScreen?.() === 'on') pages.push(appsPage(), systemPage());
  pages.push(settingsPage());
  // Apply any saved custom label overrides (program/labels.json); the Developer settings page
  // itself is not exposed on Android.
  if (host.labels) applyLabels(pages);
  state.pages = pages;
  if (state.page >= pages.length) state.page = 0;
}

// The orders a shelf may stand in (the Settings page's row), last read at first.
const ORDERS = {
  last: ['Last read', (a, b) => lastDay(b).localeCompare(lastDay(a))],
  title: ['Title', () => 0],
  console: ['Console', (a, b) => (a.system || '').localeCompare(b.system || '')],
  chars: ['Characters read', (a, b) => readOf(b) - readOf(a)],
  time: ['Play time', (a, b) => timeOf(b) - timeOf(a)],
  progress: ['Progress', (a, b) => shareOf(b) - shareOf(a)],
  length: ['Length', (a, b) => (trackedOf(b)?.total || 0) - (trackedOf(a)?.total || 0)],
};
/** How far through a title the tracker says it is, 0 to 1; a title it does not have goes after those it has. */
const shareOf = game => { const tracked = trackedOf(game); return tracked?.total > 0 ? tracked.read / tracked.total : -1; };

/** The order's keys as `[key, turned]`, those that are none of ours left out. */
function orderKeys(order = state.order) {
  return String(order).split(',').map(one => [one.replace('!', ''), one.endsWith('!')]).filter(([key]) => ORDERS[key]);
}

/** The order said: "Last read, then Title". */
const orderText = () => orderKeys().map(([key, turned]) => ORDERS[key][0] + (turned ? ' ↑' : '')).join(', then ') || ORDERS.last[0];

/** The shelf's order chosen: a key is added after the others, a second tap turns it round, a third takes it off. */
function pickOrder() {
  const keys = Object.keys(ORDERS);
  const chosen = orderKeys();
  const labels = ['Done', ...keys.map(key => {
    const at = chosen.findIndex(([one]) => one === key);
    return at < 0 ? ORDERS[key][0] : `${at + 1} · ${ORDERS[key][0]}${chosen[at][1] ? ' · Reversed' : ''}`;
  })];
  pick('Sort by', labels, 0, at => {
    if (at === 0) return;
    const key = keys[at - 1];
    const index = chosen.findIndex(([one]) => one === key);
    if (index < 0) chosen.push([key, false]);
    else if (!chosen[index][1]) chosen[index][1] = true;
    else chosen.splice(index, 1);
    state.order = chosen.map(([one, turned]) => one + (turned ? '!' : '')).join(',') || 'last';
    try { localStorage.setItem('order', state.order); } catch (e) { /* for this run alone */ }
    rebuild();
    pickOrder();
  }, '', {cancel: false});
}

/** A cover chosen in the box art window (BoxArt.kt), which comes before a built-in one. */
const chosenCover = game => /\.chosen(\.\d+)?\.jpg$/.test(game.cover || '') ? game.cover : '';

/** A game as the box art window takes it (boxart.js). */
const boxArtGame = game => ({id: game.id, console: game.console, path: game.path || '', title: shelfName(game),
  cover: chosenCover(game) || recordOf(game)?.cover || game.cover || ''});

/** A game the box art window takes: a console's, or a title another app plays (its Steam and VNDB art). */
const takesBoxArt = game => !!(game && (CONSOLE_NAMES[game.console] || game.console === 'app'));

/** The library's games of the consoles that show no cover, and with `every` every other one after them. */
function boxArtRun(every) {
  const games = (state.games || []).filter(takesBoxArt);
  const missing = games.filter(game => !boxArtGame(game).cover);
  return every ? missing.concat(games.filter(game => boxArtGame(game).cover)) : missing;
}

/** The box art window for a row's game. */
function openArtOf(row) {
  if (takesBoxArt(row?.game) && window.BoxArt) BoxArt.open(boxArtGame(row.game));
}

/** Settings › Library › Set box art: the games without a cover, or every game, one by one. */
function setBoxArt() {
  const start = every => {
    const run = boxArtRun(every).map(boxArtGame);
    if (!run.length) { say('The library has no games'); return; }
    BoxArt.open(run[0], run, 0);
  };
  const missing = boxArtRun(false).length;
  if (!missing) { start(true); return; }
  pick('Set box art', [missing === 1 ? 'Missing box art (1)' : `Missing box art (${missing})`, 'All games'], 0, at => start(at === 1), '', {acts: true});
}

/** Said of a game on storage that is not connected, or not readable yet (ScanService.UNAVAILABLE). */
const UNAVAILABLE = 'This game\'s storage is not available';

/** Said of a game with a published script that the library does not have. */
const NOT_IN_LIBRARY = 'Not in library';

/** Settings › Library with its game folders open. */
function openGameFolders() {
  setStage(false);
  goTo(state.pages.findIndex(one => one.key === 'settings'));
  state.nest = state.foundRow = 'folders';
  openSettingsGroup('library', 'folders');
  state.pane = 'rows';
  draw();
}

function gameRows(games) {
  const chosen = orderKeys();
  const by = (a, b) => {
    for (const [key, turned] of chosen) {
      const way = ORDERS[key][1](a, b);
      if (way) return turned ? -way : way;
    }
    return 0;
  };
  // Those not in the library after those in it, whatever the order.
  const sorted = games.slice().sort((a, b) => !!a.missing - !!b.missing || by(a, b) || shelfName(a).localeCompare(shelfName(b), 'ja'));
  // Reading method badge per game: script (checkmark), configured OCR area (glasses), or
  // unconfigured OCR (question mark).
  let ocrSet = new Set();
  try { ocrSet = new Set(JSON.parse(host.ocrSet?.() || '[]')); } catch (e) { /* none */ }
  const readBy = game => game.script === true ? 'script' : ocrSet.has(String(game.id).toUpperCase()) ? 'ocr' : 'unset';
  return sorted.map(game => ({
    read: readBy(game),
    // Its English name, as the desktop's shelf sets it; its own name under it where that is another.
    title: shelfName(game),
    // A console without its BIOS: said here, before the game is started (host.bios, Bios.kt), in
    // the place of the game's own name under its English one.
    about: (game.unavailable && UNAVAILABLE) || state.bios?.[game.console] || otherName(game),
    need: !!game.unavailable || !!state.bios?.[game.console],
    side: [lastDay(game) ? dayText(lastDay(game)) : '', timeOf(game) ? playTime(timeOf(game)) : ''].filter(Boolean).join('\n'),
    file: shownId(game),
    // Its box's front where the build has it (its console's own), else what the device found.
    cover: chosenCover(game) || recordOf(game)?.cover || game.cover,
    // Its box's spine: built in, else found (VNDB, ScreenScraper), else drawn in its console's look
    // (Spines.kt, as the desktop draws one).
    // One chosen in the box art window comes before the built-in one.
    spine: (/\.chosen(\.\d+)?\.jpg$/.test(game.spine || '') ? game.spine : '') || recordOf(game)?.spine || game.spine || game.drawn || '',
    band: bandOf(game),
    // How its text is read, in words: the tick, the glasses and the "?" on its spine say no more.
    figures: [...gameFigures(game), ['Text source', READ_BY[readBy(game)]]],
    // Whose figures they are, said in the card's first line.
    from: trackedOf(game) ? 'Study tracker' : game.chars ? 'This device' : '',
    far: shareOf(game),
    // Start (never played), Continue (played before); Resume only for the game held behind the home screen.
    go: state.playing?.path === game.path ? 'Resume' : readOf(game) > 0 || timeOf(game) > 0 ? 'Continue' : 'Start',
    act() { play(game); },
    // A second tap on the spine in hand, or A: the title as a page of its own.
    open() { setStage(true); },
    id: game.path,
    game,
    pin() { host.pin?.(game.path, game.console, game.id, shelfName(game)); say('Adding to the Home screen'); },
    also: 'Game settings',
    alsoAct() {
      // Where B comes back to: this title, on its page if that was open.
      const from = {page: state.page, id: game.path, hero: !!window.Neo?.heroOpen?.(), stage: state.stage};
      setScope({console: game.console, game: game.id, name: shelfName(game), tag: 'Game', ...coreOf(game.console)});
      goTo(state.pages.findIndex(one => one.key === 'consoles'));
      state.backTo = from;
      setInList(true);
    },
    // A title another app plays: which app, and a way off the shelf instead of a console's settings.
    ...(game.console === 'app' ? (state.playing?.path === game.path && host.quitPlaying ? {
      // In play: the clean way out, the companion ended (another app's game has no menu of ours).
      about: 'Plays in ' + (game.via || 'another app'),
      also: 'Quit game',
      alsoAct() { host.quitPlaying(); say('Quitting ' + shelfName(game) + '…'); },
    } : {
      about: 'Plays in ' + (game.via || 'another app'),
      also: 'Remove from library',
      alsoAct() {
        ask('Remove ' + shelfName(game) + ' from library?', '', 'Remove', () => host.forgetTitle?.(game.id));
      },
    }) : {}),
    // Not in the library: nothing to play or set, only where its file can be put.
    ...(game.missing ? {
      about: NOT_IN_LIBRARY, need: false, side: NOT_IN_LIBRARY, from: '', figures: [['Text source', READ_BY.script]],
      go: 'Game folders', act() { openGameFolders(); }, pin: undefined, also: undefined, alsoAct: undefined,
    } : {}),
  }));
}

/**
 * Add game, as on the desktop: first how the game is read, in the order of the shelf's marks
 * (a Furoshiki script, then OCR), then where it is.
 */
function addGame() {
  let pc = false;
  try { pc = JSON.parse(host.consoles()).some(core => ENGINES[core.key]); } catch (e) { /* none */ }
  const ways = [[pc ? 'Game script · Console and PC' : 'Game script · Console', addScripted]];
  if (host.addTitle) ways.push(['OCR · Another app or unscripted game', addByOcr]);
  ways.push(['Refresh library', () => scanForGames()]);
  pick('Add game', ways.map(one => one[0]), 0, at => ways[at]?.[1](), '', {acts: true});
}

/** Door A: a folder of games, or one of the PC games a Furoshiki script reads (its folder). */
function addScripted() {
  // Called on host itself: the page's bridge refuses a method taken off its object.
  const chooseFolder = () => host.addFolderToCheck ? host.addFolderToCheck() : host.addFolder();
  let pc = [];
  try { pc = JSON.parse(host.pcGames?.() || '[]'); } catch (error) { console.error(error); }
  const name = game => recordOf({id: game.id, title: game.title})?.english || game.title;
  // PC games are named only where a PC core's scripts are offered, as in addGame.
  let pcCore = false;
  try { pcCore = JSON.parse(host.consoles()).some(core => ENGINES[core.key]); } catch (e) { /* none */ }
  const labels = [pcCore ? 'Game folder · Consoles and PC' : 'Game folder · Consoles'];
  if (pc.length) labels.push({head: 'Supported PC games'}, ...pc.map(game => name(game) + (game.inLibrary ? ' · In library' : '')));
  pick('Where are the games?', labels, 0, at => {
    const game = pc[at - 2];
    if (at === 0 || (game && !game.inLibrary)) chooseFolder();
    else if (game) {
      // Already in the library: shown on the shelf.
      const shelved = (state.games || []).find(one => (one.id || '').toUpperCase() === game.id.toUpperCase());
      if (shelved) showOnShelf(shelved);
      else say(name(game) + ' is in the library');
    }
  }, '', {acts: true});
}

/** Door C: another app's game (read as its companion), or a game on the shelf that no script reads. */
function addByOcr() {
  const unread = (state.games || []).filter(game => game.console !== 'app' && game.script !== true);
  const ways = [['Game from another app', addTitle]];
  if (unread.length) ways.push(['Console game without a script', () => {
    pick('Which game?', unread.map(game => shelfName(game) + ' · ' + tabName(game.console, game.system)), 0, at => {
      const game = unread[at];
      if (!game) return;
      play(game);
    }, '', {acts: true});
  }]);
  pick('What kind of game?', ways.map(one => one[0]), 0, at => ways[at]?.[1](), '', {acts: true});
}

/**
 * Add game's folder, added and being looked through: its games as they are found, new or already
 * in the library, with the folder kept or taken back out. Shown again when a scan ends.
 */
function showFound() {
  const found = state.found;
  if (!found) return;
  const under = game => game.path && (game.path === found.folder || game.path.startsWith(found.folder.replace(/\/$/, '') + '/'));
  const games = (state.games || []).filter(under);
  const fresh = games.filter(game => !found.before.has(game.path));
  const lines = games.map(game => ({head: shelfName(game) + ' · ' + tabName(game.console, game.system)
    + (found.before.has(game.path) ? ' · In library' : ' · New') + (game.script === true ? '' : ' · No script')}));
  const keep = fresh.length === 0 ? 'Done' : fresh.length === 1 ? 'Add 1 game' : `Add ${fresh.length} games`;
  const choices = found.fresh ? [keep, 'Cancel'] : [keep];
  const note = (games.length ? '' : (document.getElementById('scan')?.textContent ? 'Scanning… ' : 'No games found. ')) + found.folder;
  pick('Games found', [...lines, ...choices], lines.length, at => {
    const choice = at - lines.length;
    if (choice === 1) host.takeFolderBack?.(found.folder);
    if (choice === 1) say('Folder not added');
    else if (fresh.length) say(fresh.length === 1 ? 'Added 1 game to the library' : `Added ${fresh.length} games to the library`);
    state.found = null;
  }, note, {cancel: false});
}

/** Starts a manual library scan; completion status is reported via Front.scanning. */
function scanForGames() {
  state.scanAsked = true;
  host.scan();
}

/**
 * Add game from another app: a game another app plays (GameNative, Winlator…). Furoshiki stands
 * on the second display beside it, reading the screen by OCR, as with a console's game that has no
 * game script. The apps Android itself marks as games first, the PC game apps at their head, then
 * every other app under "Other apps".
 */
function addTitle() {
  if (!host.addTitle) return;
  let apps = [];
  try { apps = JSON.parse(host.apps()); } catch (error) { console.error(error); }
  if (!apps.length) { say('No apps found'); return; }
  const pcGames = app => /gamenative|winlator|winnative|mobox|gamehub|steam/i.test(app.package + ' ' + app.label);
  const games = apps.filter(app => app.game || pcGames(app)).sort((a, b) => pcGames(b) - pcGames(a));
  const others = apps.filter(app => !games.includes(app));
  const listed = [...games, ...others];
  // A heading only where there are both kinds: the games need none.
  const labels = games.length && others.length
    ? [...games.map(app => app.label), {head: 'Other apps'}, ...others.map(app => app.label)] : listed.map(app => app.label);
  pick('Add game from another app', labels, 0, at => {
    const app = listed[at > games.length && games.length && others.length ? at - 1 : at];
    if (app) host.addTitle(app.package, app.activity, app.label);
  }, '', {acts: true});
}

/** The row that adds one. */
function addTitleRows() {
  if (!host.addTitle) return [];
  return [{
    title: 'Add game from another app', id: 'add-title', go: 'Add',
    about: 'For example GameNative',
    act() { addTitle(); },
  }];
}

/** Plays a game. Another in play behind the page (the home screen) is asked about first. */
function play(game) {
  state.fromGame = false;
  if (game.unavailable) {
    // Its card may be back since the page read the list.
    Front.reload();
    const now = state.games.find(one => one.path === game.path);
    if (!now || now.unavailable) { say(UNAVAILABLE); return; }
  }
  const playing = state.playing;
  if (!playing || playing.path === game.path) {
    host.play(game.path, game.console, game.id);
    return;
  }
  const other = state.games.find(one => one.path === playing.path);
  const running = other ? shelfName(other) : 'Another game';
  pick(running + ' is running', ['Resume ' + running, 'Quit and start ' + shelfName(game)], 0, at => {
    if (at === 0) host.play(playing.path, playing.console, playing.game);
    else host.play(game.path, game.console, game.id);
  }, '', {acts: true});
}

// ---- The device's own pages, while Furoshiki is its home screen ----

function appsPage() {
  let apps = [];
  try { apps = JSON.parse(host.apps()); } catch (error) { console.error(error); }
  const rows = apps.map(app => ({
    title: app.label, about: app.package, go: 'Open', kind: 'open', id: app.package + '/' + app.activity,
    act() { host.openApp(app.package, app.activity); },
    also: 'App info', alsoAct() { host.system('app:' + app.package); },
  }));
  if (!rows.length) rows.push({title: 'No apps', about: '', id: 'none'});
  return {key: 'apps', tab: 'Apps', head: 'Apps', sub: '', rows};
}

function systemPage() {
  const status = state.status || {};
  const size = bytes => (bytes / 1e9).toFixed(bytes < 1e10 ? 1 : 0) + ' GB';
  const open = (title, side, about, what, go = 'Open') => ({title, side, value: side, about, go, kind: 'open', act() { host.system(what); }, id: what});
  const dial = (title, key, about, screen, change) => ({
    title, side: percent(status[key]), value: percent(status[key]), about, go: 'More', kind: 'open', id: key,
    act() { host.system(screen); },
    step(direction) { change(direction); readStatus(); rebuild(); },
  });
  const rows = [
    dial('Volume', 'volume', '', 'sound', direction => host.volume(direction)),
    status.dim
      ? dial('Brightness', 'brightness', '', 'display', direction => host.brightness(direction))
      : {title: 'Brightness', side: percent(status.brightness), value: percent(status.brightness), about: 'Allow Furoshiki to change system settings', go: 'Allow', kind: 'open', act() { host.system('dim'); }, id: 'brightness'},
    open('Wi-Fi', status.wifi ? 'Connected' : 'Not connected', '', 'wifi'),
    open('Bluetooth', '', '', 'bluetooth'),
    open('Battery', percent(status.battery ?? -1) + (status.charging ? ' · Charging' : ''), '', 'battery'),
    ...(status.storage || []).map(one => ({
      ...open(one.name + ' storage', size(one.free) + ' free', size(one.total) + ' total', 'storage'), id: 'storage:' + one.name,
    })),
    open('Date & time', ymd(new Date()), '', 'date'),
    open('Notifications', '', '', 'notifications', 'Show'),
    open('Quick settings', '', '', 'quick', 'Show'),
    open('Android settings', '', '', 'android'),
  ];
  return {key: 'system', tab: 'System', head: 'System', sub: '', rows};
}

/** Formats the list of scanned locations: configured folders plus Games on internal storage and SD card. */
function lookedIn() {
  let folders = [];
  try { folders = JSON.parse(host.folders?.() || '[]'); } catch (e) { /* none */ }
  const own = folders.map(shortPath);
  return [...own, 'Games on internal storage and the SD card'].join(', ');
}

/**
 * A folder as a row says it: without the device's own root ("Games/PSP" for
 * /storage/emulated/0/Games/PSP), "SD card: Games/PSP" on a card, its last two parts where it is deep.
 */
function shortPath(path) {
  const text = String(path);
  const inside = /^\/storage\/emulated\/\d+\/?(.*)$/.exec(text) || /^\/sdcard\/?(.*)$/.exec(text);
  const card = inside ? null : /^\/storage\/[^/]+\/?(.*)$/.exec(text);
  const rest = (inside || card)?.[1] ?? text;
  const parts = rest.split('/').filter(Boolean);
  const shown = parts.slice(-2).join('/') || (card ? '' : 'Internal storage');
  return card ? ('SD card' + (shown ? ': ' + shown : '')) : shown;
}

/**
 * The kinds of file a scan takes as games, by console, as the emulators themselves say them
 * (host.gameTypes: each core's own list, which the scan goes by); '' before a first scan.
 */
function countedFiles() {
  let consoles = [];
  try { consoles = JSON.parse(host.gameTypes?.() || '[]'); } catch (e) { /* none */ }
  if (!consoles.length) return '';
  const dotted = types => types.map(type => type.startsWith('.') ? type : '.' + type).join(', ');
  return 'Files that count as games: ' + consoles.map(one => `${one.name} (${dotted(one.types)})`).join(' · ') + '.';
}

/** The consoles that have games but not their BIOS: what to do about each (host.bios). */
function biosNotes() {
  const have = new Set(state.games.map(game => game.console));
  return Object.keys(state.bios || {}).filter(key => have.has(key)).map(key => state.bios[key]);
}

/** Short explanation shown on the first-run file access prompt. */
const ABOUT_ACCESS = 'For game sources and BIOS';

function libraryWithoutGames() {
  const access = host.hasAccess();
  // Empty library: prompt to choose a games folder first and show which locations were scanned.
  const noneMessage = state.scanFoundNone
    ? ['No games found in ' + lookedIn() + '.', countedFiles(), 'Add the folder your games are in.'].filter(Boolean).join(' ')
    : '';
  const extra = [];
  if (access) {
    let offer = {};
    try { offer = JSON.parse(host.coresOffer?.() || '{}'); } catch (e) { /* ignore */ }
    if (offer.installed === 0 && host.open) {
      extra.push({title: 'Install cores', about: 'Emulators and engines for your games', go: 'Open', act() { host.open('cores'); }, id: 'cores-empty'});
    }
    if (host.hasDictionary && !host.hasDictionary() && host.open) {
      extra.push({title: 'Add dictionaries', about: 'JMdict, KANJIDIC and Jiten are free', go: 'Open', act() { host.open('dictionaries'); }, id: 'dicts-empty'});
    }
  }
  return {
    key: 'library', tab: 'Library', head: 'Library', sub: '', art: '', fill: 8,
    rows: access ? [{
      title: 'Add games folder',
      about: noneMessage || 'The folder your games are in',
      long: !!state.scanFoundNone,
      go: 'Add',
      act() { host.addFolder(); },
      id: 'add',
    }, {
      title: 'Refresh library',
      // After a scan that found nothing: said here too, where it stays, and where it looked.
      about: noneMessage || ('Looks in ' + lookedIn()),
      long: !!state.scanFoundNone,
      go: 'Scan',
      act() { scanForGames(); },
      id: 'scan',
    }, ...extra, ...addTitleRows()] : [{
      // The first screen of a new install: why it asks.
      title: 'Allow file access',
      about: ABOUT_ACCESS,
      go: 'Allow',
      act() { host.askAccess(); },
      id: 'access',
    }],
  };
}

/** A game of the statistics by the library's name for it, where the library has it; else its own title tidied. */
function statsName(counted) {
  const game = counted.id ? state.games.find(one => String(one.id) === String(counted.id)) : null;
  return shelfName(game || {id: counted.id, title: counted.title});
}

function statisticsPage() {
  const stats = state.stats || {today: {}, total: {}, days: [], games: []};
  const rows = [
    {title: 'Today', side: stats.today.text || '', file: '統計', figures: figuresOf(stats.today), id: 'today', bars: stats.days},
    {title: 'All games', side: stats.total.text || '', file: '統計', figures: figuresOf(stats.total), id: 'total', bars: stats.days},
    {title: 'Reading days', side: number(stats.daysRead), value: number(stats.daysRead), file: '統計', id: 'days', about: ''},
    {title: 'Games started', side: `${(stats.games || []).filter(game => game.chars > 0).length} of ${state.games.length}`,
      value: String((stats.games || []).filter(game => game.chars > 0).length), file: '統計', id: 'begun', about: ''},
    // The games by what was read of them, the most first.
    ...(stats.games || []).slice().sort((a, b) => (b.chars || 0) - (a.chars || 0))
      // Called what the library calls it (its record's name, its file's name tidied), by its ID.
      .map((game, i) => ({title: statsName(game), side: playTime(game.activeMs), file: '統計', figures: figuresOf(game), id: 'game' + i})),
    {title: 'Full statistics', about: 'Sessions, export', file: '統計', go: 'Open', act() { host.open('statistics'); }, id: 'open'},
  ];
  return {key: 'statistics', tab: 'Statistics', head: 'Statistics', sub: '', view: 'stats', rows};
}

const figuresOf = c => [['Characters', number(c.chars)], ['Play time', playTime(c.activeMs)]];

// ---- Statistics page (matching the desktop layout) ----
// Period selector sits at the top left (Week, Month, Year, All time); reading goals are edited
// with compact per-digit tumbler wheels.

const PERIODS = ['Week', 'Month', 'Year', 'All time'];
/** A goal's kind: what one step of its last wheel is, and how many wheels it has. */
const GOALS = {daily: [100, 3], weekly: [1000, 3], monthly: [1000, 4], yearly: [10000, 4]};
const PERIOD_GOAL = ['weekly', 'monthly', 'yearly', ''];
const goalOf = kind => { try { return Number(host.goal?.(kind)) || 0; } catch (e) { return 0; } };
const compact = n => n >= 1e6 ? (n / 1e6).toFixed(2) + 'M' : n >= 1e4 ? (n / 1e3).toFixed(n >= 1e5 ? 0 : 1).replace(/\.0$/, '') + 'K' : number(n);
const hoursText = ms => ((ms || 0) / 3.6e6).toFixed(ms >= 3.6e7 ? 0 : 1) + 'H';
const dayKey = date => `${date.getFullYear()}-${two(date.getMonth() + 1)}-${two(date.getDate())}`;
const MONTHS = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];

state.statsAt = {range: 2, focus: 0, open: '', kind: '', digits: [], wheel: 0};
try { const kept = localStorage.getItem('stats-range'); if (kept !== null && Number(kept) >= 0 && Number(kept) < 4) state.statsAt.range = Number(kept); } catch (e) { /* the year */ }

/** Every figure the page shows, from what the app counted (host.stats: `year` is a day a row, the newest first). */
function statsFigures() {
  const stats = state.stats || {};
  const total = stats.total || {}, today = stats.today || {};
  const byDay = new Map((stats.year || stats.days || []).map(one => [one.day, one]));
  const now = /^\d{4}-\d\d-\d\d$/.test(stats.day || '') ? new Date(stats.day + 'T12:00:00') : new Date();
  const todayKey = dayKey(now);
  // The last 53 weeks (26 on an upright phone), a column a week, Monday at the top; the last column is this week.
  const weeks = document.body.classList.contains('tall') ? 26 : 53;
  const monday = new Date(now); monday.setDate(now.getDate() - (now.getDay() + 6) % 7);
  const first = new Date(monday); first.setDate(monday.getDate() - (weeks - 1) * 7);
  const grid = [];
  for (let i = 0; i < weeks * 7; i++) {
    const date = new Date(first); date.setDate(first.getDate() + i);
    const key = dayKey(date), one = byDay.get(key);
    grid.push({key, date, chars: one?.chars || 0, ms: one?.ms || 0, later: key > todayKey});
  }
  const range = state.statsAt.range;
  // The period's first day.
  const from = [dayKey(monday), todayKey.slice(0, 7) + '-01', todayKey.slice(0, 4) + '-01-01', ''][range];
  const inPeriod = key => key >= from;
  let chars = 0, ms = 0, active = 0;
  for (const [key, one] of byDay) if (inPeriod(key) && key <= todayKey) { chars += one.chars || 0; ms += one.ms || 0; active += one.chars > 0 ? 1 : 0; }
  if (range === 3) { chars = total.chars || 0; ms = total.activeMs || 0; active = stats.daysRead || active; }
  // Days in a row, up to today (or yesterday while today has nothing yet).
  let streak = 0;
  const walk = new Date(now);
  if (!(byDay.get(todayKey)?.chars > 0)) walk.setDate(walk.getDate() - 1);
  while (byDay.get(dayKey(walk))?.chars > 0) { streak++; walk.setDate(walk.getDate() - 1); }
  const daily = goalOf('daily');
  const kind = PERIOD_GOAL[range];
  const own = kind ? goalOf(kind) : 0;
  const goal = own || (kind ? daily * [7, 30, 365][range] : 0);
  // The last thirty days' pace says when the next milestone comes.
  let month = 0;
  for (let i = 0; i < 30; i++) { const date = new Date(now); date.setDate(now.getDate() - i); month += byDay.get(dayKey(date))?.chars || 0; }
  const ladder = [5e5, 1e6, 2e6, 5e6, 8e6, 15e6, 30e6];
  const all = total.chars || 0;
  const next = ladder.find(step => step > all) || 0;
  let when = '';
  if (next && month > 0) {
    const date = new Date(now); date.setDate(now.getDate() + Math.ceil((next - all) / (month / 30)));
    when = `${date.getDate()} ${MONTHS[date.getMonth()]} ${date.getFullYear()}`;
  }
  // How far along the ladder: each step the same width, as the desktop's ruler.
  let along = 0;
  if (all > 0) {
    const at = ladder.findIndex(step => step > all);
    const upper = at < 0 ? ladder.length : at, low = upper > 0 ? ladder[upper - 1] : 0, high = ladder[upper] || low;
    along = Math.min(1, (upper + (high > low ? (all - low) / (high - low) : 0)) / ladder.length);
  }
  const peaks = [...byDay.values()].filter(one => one.chars > 0).sort((a, b) => b.chars - a.chars).slice(0, 3);
  // The chart under the year: the period in its parts (days of a week or month, months of a year).
  const parts = [];
  if (range <= 1) {
    const from = range === 0 ? new Date(monday) : new Date(now.getFullYear(), now.getMonth(), 1);
    const count = range === 0 ? 7 : new Date(now.getFullYear(), now.getMonth() + 1, 0).getDate();
    for (let i = 0; i < count; i++) {
      const date = new Date(from); date.setDate(from.getDate() + i);
      parts.push({label: range === 0 ? ['Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun'][i] : String(i + 1), chars: byDay.get(dayKey(date))?.chars || 0});
    }
  } else {
    const sums = new Map();
    for (const [key, one] of byDay) sums.set(key.slice(0, 7), (sums.get(key.slice(0, 7)) || 0) + (one.chars || 0));
    for (let i = 11; i >= 0; i--) {
      const date = new Date(now.getFullYear(), now.getMonth() - i, 1);
      parts.push({label: MONTHS[date.getMonth()], chars: sums.get(`${date.getFullYear()}-${two(date.getMonth() + 1)}`) || 0});
    }
  }
  return {
    range, from, chars, ms, active, goal, kind, daily, streak, grid, todayKey, peaks, parts, all, next, when, along, ladder,
    today: {chars: today.chars || 0, ms: today.activeMs || 0},
    daysRead: stats.daysRead || 0,
    titles: (stats.games || []).filter(game => game.chars > 0).length,
    perDay: active > 0 ? Math.round(chars / active) : 0,
    hoursDay: active > 0 ? ms / 3.6e6 / active : 0,
    speed: ms > 0 ? Math.round(chars / (ms / 3.6e6)) : 0,
  };
}

/** A goal's value as the wheels' digits, the largest first. */
function goalDigits(kind, value) {
  const [step, wheels] = GOALS[kind];
  return String(Math.max(0, Math.min(10 ** wheels - 1, Math.round(value / step)))).padStart(wheels, '0').split('').map(Number);
}
const goalValue = (kind, digits) => Number(digits.join('')) * GOALS[kind][0];

function openGoal(kind) {
  if (!GOALS[kind]) return;
  const at = state.statsAt;
  Object.assign(at, {open: 'goal', kind, digits: goalDigits(kind, goalOf(kind)), wheel: 1});
  at.wheel = Math.max(at.digits.findIndex(digit => digit > 0), 0);
  drawStats();
}
function turnWheel(wheel, by) {
  const at = state.statsAt;
  at.wheel = wheel;
  at.digits[wheel] = (at.digits[wheel] + by + 10) % 10;
  drawStats();
}
function closeGoal(keep) {
  const at = state.statsAt;
  if (keep) {
    try { host.setGoal?.(at.kind, goalValue(at.kind, at.digits)); } catch (e) { /* as it was */ }
    say(goalValue(at.kind, at.digits) > 0 ? 'Goal set' : 'Goal off');
  }
  at.open = '';
  drawStats();
}
function setRange(range) {
  state.statsAt.range = (range + PERIODS.length) % PERIODS.length;
  try { localStorage.setItem('stats-range', String(state.statsAt.range)); } catch (e) { /* this run */ }
  drawStats();
}

/** The wheels of the goal being set: a digit a wheel, the one above it larger, the fixed zeros after. */
function tumblerHtml() {
  const at = state.statsAt, [step] = GOALS[at.kind];
  const zeros = String(step).length - 1, count = at.digits.length + zeros;
  let wheels = '';
  at.digits.forEach((digit, i) => {
    if (i > 0 && (count - i) % 3 === 0) wheels += '<span class="tsep">,</span>';
    wheels += `<span class="tw${i === at.wheel ? ' on' : ''}" data-wheel="${i}"><button type="button" data-turn="1" aria-label="Higher">${(digit + 1) % 10}</button><b>${digit}</b><button type="button" data-turn="-1" aria-label="Lower">${(digit + 9) % 10}</button></span>`;
  });
  for (let i = 0; i < zeros; i++) {
    if ((zeros - i) % 3 === 0) wheels += '<span class="tsep">,</span>';
    wheels += '<span class="tw fixed"><b>0</b></span>';
  }
  return `<div class="tumbler"><div class="wheels">${wheels}</div><div class="tkeys"><button type="button" data-goal-keep>Save</button><button type="button" data-goal-cancel>Cancel</button></div></div>`;
}

function drawStats() {
  const box = $('stats');
  const shown = page()?.view === 'stats' && !LOWER;
  document.body.classList.toggle('stats', shown);
  if (!shown || !box) return;
  const f = statsFigures(), at = state.statsAt;
  const focus = which => state.inList && !at.open && at.focus === which ? ' focus' : '';
  const share = (n, of) => of > 0 ? Math.min(999, Math.round(n * 100 / of)) + '%' : '';
  const dots = (n, of) => {
    const lit = of > 0 ? Math.min(24, Math.round(24 * n / of)) : 0;
    return '<div class="sdots">' + Array.from({length: 24}, (_, i) => `<i class="${i < lit ? 'lit' : ''}"></i>`).join('') + '</div>';
  };
  const setting = kind => at.open === 'goal' && at.kind === kind;
  // A period's goal not set by itself follows the daily one, and says so by its figure.
  const goalShown = kind => kind === 'daily' ? f.daily : f.goal;
  const rung = n => n >= 1e6 ? n / 1e6 + 'M' : n / 1e3 + 'K';
  const goalKey = (kind, label, which) => kind
    ? `<button type="button" class="sgoal${focus(which)}" data-goal="${kind}">${label} ${goalShown(kind) > 0 ? compact(goalShown(kind)) : 'off'}</button>` : '<span></span>';
  const period = at.open === 'period'
    ? '<span class="drum open">' + PERIODS.map((name, i) => `<button type="button" class="${i === at.range ? 'on' : ''}" data-range="${i}">${name}</button>`).join('') + '</span>'
    : `<button type="button" class="drum${focus(0)}" data-period>${PERIODS[at.range]}</button>`;
  const level = one => one.later ? 'later' : one.chars <= 0 ? '' : f.daily > 0 && one.chars >= f.daily ? 'met' : one.chars >= (f.daily || 4000) / 2 ? 'much' : 'some';
  const months = [];
  f.grid.forEach((one, i) => { if (i % 7 === 0 && one.date.getDate() <= 7) months.push(`<span style="grid-column:${i / 7 + 1}">${MONTHS[one.date.getMonth()]}</span>`); });
  const most = Math.max(1, ...f.grid.map(one => one.chars));
  const spark = f.grid.filter(one => !one.later).map((one, i, list) => `${(i / Math.max(1, list.length - 1) * 100).toFixed(2)},${(100 - one.chars / most * 100).toFixed(1)}`).join(' ');
  const top = Math.max(1, ...f.parts.map(one => one.chars));
  const every = Math.ceil(f.parts.length / 12);
  const peak = f.peaks[0]?.chars || 1;
  const dayName = key => { const date = new Date(key + 'T12:00:00'); return `${date.getDate()} ${MONTHS[date.getMonth()]}`; };
  box.innerHTML = `
    <div class="stiles">
      <div class="stile${setting(f.kind) ? ' setting' : ''}">
        <div class="shead"><span>${period}<span class="scap">Characters</span></span><em>${share(f.chars, f.goal)}</em></div>
        ${setting(f.kind) ? tumblerHtml() : `<div class="snum${host.readingHistory ? ' open' : ''}${focus(3)}" data-history role="button" aria-label="Characters by game">${compact(f.chars)}<small>${hoursText(f.ms)}</small></div>${dots(f.chars, f.goal)}
        <div class="sfoot">${goalKey(f.kind, 'Goal', 1)}<span>${number(f.active)} active</span></div>`}
      </div>
      <div class="stile${setting('daily') ? ' setting' : ''}">
        <div class="shead"><span>Today</span><em>${share(f.today.chars, f.daily)}</em></div>
        ${setting('daily') ? tumblerHtml() : `<div class="snum">${number(f.today.chars)}<small>${hoursText(f.today.ms)}</small></div>${dots(f.today.chars, f.daily)}
        <div class="sfoot">${goalKey('daily', 'Daily goal', 2)}<span></span></div>`}
      </div>
      <div class="stile narrow">
        <div class="shead"><span>Streak</span><span>${number(f.daysRead)} ${f.daysRead === 1 ? 'day' : 'days'}</span></div>
        <div class="snum">${number(f.streak)}<small>${f.streak === 1 ? 'Day' : 'Days'}</small></div>
        <div class="sfoot bottom"><span>${number(f.titles)} ${f.titles === 1 ? 'title' : 'titles'}</span></div>
      </div>
      <div class="stile">
        <div class="shead"><span>Pace</span><span>Speed</span></div>
        <div class="snum">${number(f.perDay)}<small>/ D</small></div>
        <div class="sfoot bottom"><span>${f.hoursDay.toFixed(1)}H / day</span><span>${compact(f.speed)} / H</span></div>
      </div>
    </div>
    <div class="smile">
      <div><span class="scap">Milestone</span><b>${number(f.all)} ch</b></div>
      <div class="sruler"><i style="width:${(f.along * 100).toFixed(1)}%"></i>${f.ladder.map((step, i) => `<span class="${step === f.next ? 'next' : ''}" style="left:${((i + 1) / f.ladder.length * 100).toFixed(2)}%">${rung(step)}</span>`).join('')}</div>
      <div class="swhen"><b>${f.when || ''}</b><span class="scap">${f.next ? 'Next · ' + number(f.next) : ''}</span></div>
    </div>
    <div class="syear" style="--weeks:${f.grid.length / 7}">
      <div class="smonths">${months.join('')}</div>
      <div class="sgrid">${f.grid.map(one => `<i class="${level(one)}${one.key === f.todayKey ? ' now' : ''}"${one.chars > 0 && !one.later ? ` data-day="${one.key}"` : ''}></i>`).join('')}</div>
      <svg class="sspark" viewBox="0 0 100 100" preserveAspectRatio="none" aria-hidden="true"><polyline points="${spark}"/></svg>
    </div>
    <div class="slow">
      <div class="sarc">
        <div class="shead"><span>Characters</span><span>${PERIODS[at.range === 3 ? 2 : at.range]}</span></div>
        <div class="sbars">${f.parts.map(one => `<i style="height:${Math.max(2, one.chars / top * 100).toFixed(1)}%"></i>`).join('')}</div>
        <div class="slabels">${f.parts.map((one, i) => `<span>${i % every === 0 ? one.label : ''}</span>`).join('')}</div>
      </div>
      <div class="speak">
        <div class="shead"><span>Peak days</span><span>All time</span></div>
        ${f.peaks.map((one, i) => `<div class="sp"><div><span>${two(i + 1)} · ${dayName(one.day)}</span><span>${number(one.chars)} ch${one.ms ? ' · ' + hoursText(one.ms).toLowerCase() : ''}</span></div><i class="${i === 0 ? 'first' : ''}" style="width:${(one.chars / peak * 100).toFixed(1)}%"></i></div>`).join('') || '<p class="scap">No reading yet</p>'}
      </div>
    </div>`;
  // A finger: the period's word, a goal, the wheels.
  box.querySelector('[data-period]')?.addEventListener('click', () => { at.focus = 0; at.open = 'period'; setInList(true); drawStats(); });
  box.querySelectorAll('[data-range]').forEach(one => one.addEventListener('click', () => { at.open = ''; setRange(Number(one.dataset.range)); }));
  box.querySelectorAll('[data-goal]').forEach(one => one.addEventListener('click', () => { at.focus = one.dataset.goal === 'daily' ? 2 : 1; setInList(true); openGoal(one.dataset.goal); }));
  if (host.readingHistory) {
    box.querySelector('[data-history]')?.addEventListener('click', () => { at.focus = 3; setInList(true); HistoryScreen.period(PERIODS[at.range], f.from); });
    // The dots are small for a finger: the nearest day with reading in the column under it, or beside it.
    box.querySelector('.sgrid').addEventListener('click', event => {
      let best = null, near = 24;
      for (const one of box.querySelectorAll('.sgrid [data-day]')) {
        const r = one.getBoundingClientRect(), away = Math.hypot(event.clientX - (r.left + r.right) / 2, event.clientY - (r.top + r.bottom) / 2);
        if (away < near) { near = away; best = one; }
      }
      if (best) HistoryScreen.day(best.dataset.day);
    });
  }
  box.querySelector('[data-goal-keep]')?.addEventListener('click', () => closeGoal(true));
  // The second display shows the period and the wheels too, for a thumb.
  if (!LOWER && host.lower) mirror();
  box.querySelector('[data-goal-cancel]')?.addEventListener('click', () => closeGoal(false));
  box.querySelectorAll('.tw[data-wheel]').forEach(wheel => {
    const index = Number(wheel.dataset.wheel);
    wheel.querySelectorAll('[data-turn]').forEach(one => one.addEventListener('click', event => { event.stopPropagation(); turnWheel(index, Number(one.dataset.turn)); }));
    // A stroke down a wheel turns it: down brings the digit above (the larger) into the window.
    let from = null;
    wheel.addEventListener('pointerdown', event => { from = event.clientY; });
    wheel.addEventListener('pointerup', event => {
      if (from === null) return;
      const steps = Math.round((event.clientY - from) / (wheel.offsetHeight / 3));
      from = null;
      if (steps) turnWheel(index, steps);
      else if (event.target.tagName === 'B') { at.wheel = index; drawStats(); }
    });
  });
}

/** A key on the Statistics page; false where the page has no use for it (the rail's keys, L and R). */
function statsKey(name) {
  const at = state.statsAt;
  if (at.open === 'goal') {
    if (name === 'ArrowLeft' || name === 'ArrowRight') { at.wheel = Math.max(0, Math.min(at.digits.length - 1, at.wheel + (name === 'ArrowLeft' ? -1 : 1))); drawStats(); }
    else if (name === 'ArrowUp' || name === 'ArrowDown') turnWheel(at.wheel, name === 'ArrowUp' ? 1 : -1);
    else if (name === 'Enter' || name === 'Play') closeGoal(true);
    else if (name === 'Escape') closeGoal(false);
    return true;
  }
  if (at.open === 'period') {
    if (name === 'ArrowUp' || name === 'ArrowDown') setRange(at.range + (name === 'ArrowUp' ? -1 : 1));
    else if (name === 'Enter' || name === 'Escape' || name === 'ArrowLeft' || name === 'ArrowRight') { at.open = ''; drawStats(); }
    return true;
  }
  if (!state.inList) return false;
  if (name === 'PageUp' || name === 'PageDown') return false;
  // The period, its figure (the games it was read in), its goal, the daily goal.
  const order = [0, ...(host.readingHistory ? [3] : []), ...(PERIOD_GOAL[at.range] ? [1] : []), 2];
  const here = Math.max(order.indexOf(at.focus), 0);
  // B is the page's way back (Front.key), as on any other page.
  if (name === 'Escape') return false;
  if (name === 'ArrowLeft') at.focus = order[Math.max(0, here - 1)];
  else if (name === 'ArrowRight') at.focus = order[Math.min(order.length - 1, here + 1)];
  else if (name === 'Enter') {
    if (order[here] === 0) at.open = 'period';
    else if (order[here] === 3) { HistoryScreen.period(PERIODS[at.range], statsFigures().from); return true; }
    else { openGoal(order[here] === 1 ? PERIOD_GOAL[at.range] : 'daily'); return true; }
  }
  drawStats();
  return true;
}


// ---- The Consoles page: the settings in their layers, as the desktop's ----

function setScope(scope) {
  state.scope = scope;
  state.consoleGroup = null;
  delete state.chosen.consoles;
  rebuild();
}

/** The layer under every core's own (the Cores screen's Core settings). */
const EVERY_CORE = {console: '', game: '', name: 'Core settings', tag: 'All', defaults: true};

/**
 * A core's options (Settings › Cores › a core, CoresActivity): the console's settings with the
 * core above them, where a change goes chosen between every core, this core and its last game.
 */
function openCoreOptions(console) {
  if (!console) {
    state.fromCores = true;
    setScope({...EVERY_CORE});
    goTo(state.pages.findIndex(page => page.key === 'consoles'));
    setInList(true);
    return true;
  }
  let one = null;
  try { one = JSON.parse(host.consoles()).find(core => core.key === console); } catch (e) { /* none */ }
  if (!one) return false;
  state.fromCores = true;
  const core = coreOf(console);
  setScope({console, game: '', name: core.system, tag: core.short, ...core});
  goTo(state.pages.findIndex(page => page.key === 'consoles'));
  setInList(true);
  return true;
}

/** A scope's core and its system, for a console whose core is here; nothing for one that is not. */
function coreOf(console) {
  let one = null;
  try { one = JSON.parse(host.consoles()).find(core => core.key === console); } catch (e) { /* none */ }
  return one ? {core: console, system: coreSystem(one), short: tabName(one.key, one.system, one.short)} : {};
}

/** What a core plays, as the Cores screen says it: "PlayStation 2", "System 4". */
function coreSystem(one) {
  return ENGINES[one.key] || (CONSOLE_NAMES[one.key]?.[1] || one.system || one.short || one.key);
}

function pickScope() {
  const consoles = JSON.parse(host.consoles());
  const choices = [{label: 'All consoles', scope: {console: '', game: '', name: 'All consoles', tag: 'All'}}];
  for (const one of consoles) {
    const short = tabName(one.key, one.system, one.short);
    choices.push({label: short, scope: {console: one.key, game: '', name: short, tag: short}});
  }
  const game = state.lastGame;
  if (game && !game.missing) {
    choices.push({label: shelfName(game), scope: {console: game.console, game: game.id, name: shelfName(game), tag: 'Game'}});
  }
  const now = choices.findIndex(one => one.scope.console === state.scope.console && one.scope.game === state.scope.game);
  pick('Settings for', choices.map(one => one.label), Math.max(now, 0), at => setScope(choices[at].scope));
}

function settingRow(setting) {
  const {console, game} = state.scope;
  const write = value => {
    host.setSetting(setting.key, String(value), console, game);
    rebuild();
    // A core is given its settings as a game starts: said while one is in play. A card's deck and
    // tags are read as the card is made.
    if (state.playing && setting.kind !== 3) say('Applies next time the game starts');
  };
  const row = {
    title: setting.label, side: setting.shown, about: setting.from || (game ? 'This game' : state.scope.name), value: setting.shown, id: setting.key,
    ...(setting.kind === 3 ? {kind: 'box', go: 'Change', act() { host.askAnki(setting.key, console, game, state.scope.name); }}
      : setting.kind === 0 ? switchOf(setting.value === '1', on => write(on ? '1' : '0'))
      : setting.kind === 2 ? listOf(setting.label, setting.labels || setting.choices, setting.choices.indexOf(setting.value), at => write(setting.choices[at]), setting.choices.indexOf(setting.default))
      : numberOf({value: setting.value, low: setting.low, high: setting.high, step: setting.step || 1, write,
        // As the app says the value it has now, with another number in it: "80%", "2×".
        said: value => Number(value) === Number(setting.value) ? setting.shown
          : setting.shown.includes(setting.value) ? setting.shown.replace(setting.value, value) : String(value)})),
  };
  if (setting.set) {
    row.also = game ? 'Use console setting' : 'Reset to default';
    row.undo = true;
    row.alsoAct = () => write('');
  }
  if (setting.key === state.foundRow) row.found = true;
  return row;
}

function consolesPage() {
  const scope = state.scope;
  // A core's options (Settings › Cores) are the core's layer, or every core's (Core settings),
  // with no row to choose it; elsewhere the first row chooses the layer.
  const coreMode = Boolean(scope.core || scope.defaults);
  const rows = coreMode ? [] : [{
    title: 'Settings for', side: scope.name, about: '', value: scope.tag, go: 'Choose', kind: 'list', act: pickScope, id: 'scope',
  }];
  let settings = [];
  try {
    settings = JSON.parse(host.layer(scope.console, scope.game));
  } catch (error) {
    console.error(error);
  }
  // A console's settings by kind (cores/setting_groups.json, the desktop's alike): those in no group,
  // then a row for each group, which opens in place with its settings set in under it.
  const groups = consoleGroups(settings);
  const grouped = new Set(groups.flatMap(group => group.inside));
  if (scope.console && !scope.game) {
    const bios = biosRow(scope.console);
    if (bios) rows.push(bios);
  }
  // A console's GPU drivers go under its renderer, or first of all where the core has one renderer only.
  const driversAfter = settings.some(setting => setting.key === 'picture.renderer') ? 'picture.renderer' : '';
  if (!driversAfter) rows.push(...driverRows());
  for (const setting of settings.filter(setting => !grouped.has(setting))) {
    rows.push(settingRow(setting));
    if (setting.key === driversAfter) rows.push(...driverRows());
  }
  for (const group of groups) {
    const open = group.name === state.consoleGroup;
    const changed = group.inside.filter(setting => setting.set).length;
    rows.push({
      title: group.name, side: changed ? `${changed} changed` : '', value: group.inside.length === 1 ? '1 setting' : `${group.inside.length} settings`,
      kind: 'nest', nest: open ? 'open' : 'shut', about: '', go: open ? 'Close' : 'Open', id: 'console-group:' + group.name,
      act() { open ? closeConsoleGroup() : openConsoleGroup(group.name); },
      step(direction) { if ((direction > 0) !== open) this.act(); },
    });
    if (open) {
      rows.push(...group.inside.map((setting, at) => ({...settingRow(setting), nest: at === group.inside.length - 1 ? 'last' : 'child'})));
    }
  }
  // The core's own screen: its install, update, licences and games (CoresActivity).
  if (scope.core) {
    rows.push({title: 'Core details', about: 'Update, licences and games', go: 'Open', kind: 'open', id: 'core-details',
      act() { host.open('core:' + scope.core); }});
  }
  // A game from a game folder: off the shelf, its files kept (adding its folder again brings it back).
  const removable = scope.game && !coreMode && host.removeGame
    ? state.games.find(one => one.id === scope.game && one.console === scope.console && one.console !== 'app' && one.path) : null;
  if (removable) {
    rows.push({title: 'Remove from library', about: '', go: 'Remove', id: 'remove-game',
      act() {
        ask('Remove ' + shelfName(removable) + ' from library?', "Game files won't be deleted.", 'Remove', () => {
          host.removeGame(removable.path);
          const short = tabName(removable.console, removable.system);
          setScope({console: removable.console, game: '', name: short, tag: short});
          say('Removed ' + shelfName(removable) + ' from the library');
        });
      }});
  }
  // Everything set in this layer, but not where its cards go.
  const own = settings.filter(setting => setting.set && setting.kind !== 3);
  rows.push(resetRow(scope.defaults ? 'Core settings' : scope.name, [...own.map(setting => setting.key), ...driverKeys()].map(key => () => host.setSetting(key, '', scope.console, scope.game)),
    scope.game ? "This game will use its console's settings again." : undefined));
  // Whose settings these are, in the header: a core's (with its game's), every core's, a game's
  // ("Game settings" on its card comes here), a console's, or all.
  const head = scope.defaults ? 'Settings · Core settings'
    : scope.core ? 'Cores · ' + scope.system + (scope.game ? ' · ' + scope.name : '')
    : scope.game ? 'Game settings · ' + scope.name : scope.console ? 'Consoles · ' + scope.name : 'Consoles';
  return {key: 'consoles', tab: 'Consoles', head, line: scope.defaults ? 'Core settings' : scope.game ? scope.name : scope.system || scope.name, name: 'Consoles', sub: '', hidden: true, rows: rows.map(row => ({file: '本体', ...row}))};
}

/** The groups of a console's settings, in the table's order. */
function consoleGroups(settings) {
  if (!state.groupOrder) {
    try {
      state.groupOrder = JSON.parse(host.asset('setting_groups.json')).groups.map(group => group.name);
    } catch (error) {
      state.groupOrder = [];
    }
  }
  return state.groupOrder.map(name => ({name, inside: settings.filter(setting => setting.group === name)}))
    .filter(group => group.inside.length > 0);
}

function openConsoleGroup(name) {
  state.consoleGroup = name;
  state.chosen.consoles = 'console-group:' + name;
  setInList(true);
  rebuild();
}

function closeConsoleGroup() {
  const was = state.consoleGroup;
  state.consoleGroup = null;
  state.chosen.consoles = 'console-group:' + was;
  rebuild();
}

/**
 * Where a console's BIOS (firmware, keys) is taken from: a folder chosen for it, or the first
 * BIOS/<console> folder found in the game folders. Nothing for a console that needs none.
 */
function biosRow(key) {
  let bios = null;
  try { bios = JSON.parse(host.biosFolder?.(key) || 'null'); } catch (error) { console.error(error); }
  if (!bios) return null;
  const value = bios.state === 'present' ? 'Found' : bios.state === 'zipped' ? 'Zipped' : 'Not found';
  const options = [{label: 'Choose folder…', act() { host.chooseBiosFolder(key); }}];
  if (bios.chosen) {
    options.push({label: 'Look in game folders', act() { host.forgetBiosFolder(key); Front.reload(); }});
  }
  return {
    title: bios.name, side: value === 'Found' ? shortPath(bios.folder) : value, value, id: 'bios-folder', go: 'Choose', kind: 'list',
    about: bios.problem || bios.folder,
    act() { pick(bios.name, options.map(option => option.label), 0, chosen => options[chosen].act(), bios.problem || bios.folder || '', {acts: true}); },
  };
}

/** The GPU drivers the user installs, as the app has them for the game or the console the page is on; null where the core takes none. */
function gpuDrivers() {
  const {console: key, game} = state.scope;
  try { return JSON.parse((key && host.gpuDrivers?.(key, game)) || 'null'); } catch (error) { console.error(error); return null; }
}

/** The GPU driver of a console or of one of its games, and a Mesa driver's options on the console's page. */
function driverRows() {
  const drivers = gpuDrivers();
  if (!drivers) return [];
  const {console: key, game} = state.scope;
  const nameOf = id => drivers.installed.find(one => one.id === id)?.name || 'System driver';
  const write = value => host.setSetting(key + '.gpu_driver', value, key, game);
  const row = {
    title: 'GPU driver', side: nameOf(drivers.using), value: nameOf(drivers.using), id: 'console-gpu-driver', go: 'Choose', kind: 'list',
    about: drivers.vulkan || drivers.using === 'system' ? drivers.gpu : 'Needs the Vulkan renderer',
    act() {
      const options = [];
      if (game) options.push({label: `Use console setting (${drivers.shared || 'System driver'})`, id: '', act() { write(''); Front.reload(); }});
      for (const one of drivers.installed) options.push({label: one.name, id: one.id, act() { write(one.id); Front.driverInstalled(one.name, key, game); }});
      options.push({label: 'System driver', id: 'system', act() { write('system'); Front.reload(); }});
      if (drivers.sources.length) options.push({label: 'Download driver', act() { pickDriverSource(drivers); }});
      options.push({label: 'Install from file', act() { host.importDriver(key, game); }});
      if (drivers.installed.length) options.push({label: 'Delete driver', act() { deleteDriver(drivers); }});
      const now = game && !drivers.chosen ? '' : drivers.using;
      pick('GPU driver', options.map(option => option.label), options.findIndex(option => option.id === now), at => options[at].act(), drivers.gpu);
    },
  };
  if (game ? drivers.chosen : drivers.chosen && drivers.chosen !== 'system') {
    Object.assign(row, {also: game ? 'Use console setting' : 'Reset to default', undo: true, alsoAct() { write(''); Front.reload(); }});
  }
  if (game || !drivers.installed.length || !/adreno/i.test(drivers.gpu)) return [row];
  return [row, {
    title: 'Turnip UBWC hint', side: drivers.hint ? 'On' : 'Off', value: drivers.hint ? 'On' : 'Off', id: 'turnip-hint',
    about: 'Fixes visual glitches with newer Turnip drivers on Snapdragon 8 Gen 2',
    ...switchOf(drivers.hint, on => { host.setSetting(key + '.turnip_ubwc_hint', on ? '1' : '', key, ''); rebuild(); }),
  }, {
    title: 'Driver variables', side: drivers.variables || 'None', value: drivers.variables || 'None', id: 'driver-variables',
    about: 'For Turnip and other Mesa drivers', kind: 'box', go: 'Change', act() { host.askDriverVariables(key); },
  }];
}

/** The driver settings that are set for the game or the console the page is on. */
function driverKeys() {
  const drivers = gpuDrivers();
  if (!drivers) return [];
  const key = state.scope.console;
  return [drivers.chosen && key + '.gpu_driver', !state.scope.game && drivers.hint && key + '.turnip_ubwc_hint',
    !state.scope.game && drivers.variables && key + '.driver_variables'].filter(Boolean);
}

/** The projects that have drivers for this GPU, the recommended one first; then the drivers of the one chosen. */
function pickDriverSource(drivers) {
  const named = one => one.name + (one.id === drivers.recommended ? ' (recommended)' : '');
  pick('Download driver', drivers.sources.map(named), 0, at => {
    say('Looking for drivers…');
    state.driverSource = drivers.sources[at];
    state.driverFor = {console: state.scope.console, game: state.scope.game};
    host.findDrivers(drivers.sources[at].id);
  }, drivers.gpu, {acts: true});
}

function deleteDriver(drivers) {
  pick('Delete driver', drivers.installed.map(one => one.name), 0, at => {
    const one = drivers.installed[at];
    ask(`Delete ${one.name}?`, '', 'Delete', () => { host.deleteDriver(one.id); Front.reload(); });
  }, '', {acts: true});
}


// ---- A choice among values, over the page ----

/**
 * First-run and incremental onboarding sequence: game folders, dictionaries, optional Anki,
 * and GameNative Frontend Sync (when GameNative is installed). Available steps come from
 * host.setupSteps and completed steps are stored in localStorage so newly introduced steps
 * prompt existing installs on update. Dismissing with Back defers the step to the next launch;
 * returning from a folder picker or sub-screen continues via Front.reload.
 */
const SETUP_NAMES = {folders: 'Game folders', cores: 'Cores', dictionaries: 'Dictionaries', anki: 'Anki', marks: 'Controller', gamenative: 'GameNative'};
function setupSteps() {
  try { return JSON.parse(host.setupSteps?.() || '["folders"]').filter(step => SETUP_NAMES[step]); } catch (e) { return ['folders']; }
}
function setupDone() {
  let done = [];
  if (!window.FuroshikiHost) {
    const from = /setup:(\w+)/.exec(location.hash);
    return from ? setupSteps().slice(0, Math.max(setupSteps().indexOf(from[1]), 0)) : [];
  }
  try {
    done = JSON.parse(localStorage.getItem('setup-done') || 'null');
    if (!done) {
      // The setup before this one kept a number: 1 once the folders were asked, 2 once GameNative was.
      const before = Number(localStorage.getItem('setup-step') || 0);
      done = [...(before >= 1 ? ['folders'] : []), ...(before >= 2 ? ['gamenative'] : [])];
    }
  } catch (e) { return null; }
  return done;
}
function runSetup() {
  // Without file access too: the dictionary and Anki steps need none, and the games step asks for it.
  if (LOWER || state.picking || !host.addFolder) return;
  // In a plain browser only when asked for ("#…,setup", "#…,setup:anki" for a later step).
  if (!window.FuroshikiHost && !location.hash.includes('setup')) return;
  const done = setupDone();
  // Asked only where the whole setup was gone through: a copy set up before keeps the controller's marks.
  const steps = setupSteps().filter(one => one !== 'marks' || !window.FuroshikiHost || localStorage.getItem('setup-marks') || !done?.length);
  // No storage: nothing can be kept, so nothing is asked (it would be asked for ever).
  if (!done) return;
  // A step passed by itself in this run (a dictionary is installed) is not looked at again,
  // also where nothing can be kept.
  const step = steps.find(one => !done.includes(one) && !state.setupPassed?.includes(one));
  // A step put away with Back is asked again at the next start, not at the next scan's news.
  if (!step || state.setupAsked === step) return;
  state.setupAsked = step;
  const stepName = step === 'folders' && !host.hasAccess?.() ? 'File access' : SETUP_NAMES[step];
  const title = `Setup · ${steps.indexOf(step) + 1} of ${steps.length} · ${stepName}`;
  const next = () => {
    try {
      if (!done.length) localStorage.setItem('setup-marks', '1');
      localStorage.setItem('setup-done', JSON.stringify([...done, step]));
    } catch (e) { /* this run */ }
  };
  if (step === 'folders' && !host.hasAccess?.()) {
    // File access not yet granted: explain why it is needed and allow skipping.
    pick(title, ['Allow file access', 'Skip'], 0, at => {
      // Returning from Android's permission screen reloads the page and re-evaluates this step.
      if (at === 0) { state.setupAsked = null; host.askAccess(); return; }
      next();
      setTimeout(runSetup, 350);
    }, 'Allow file access so Furoshiki can find your games and BIOS files. You can skip this and allow it later from the Library. Only needed if you play games inside Furoshiki.', {cancel: false});
  } else if (step === 'folders') {
    // Supports adding multiple folders (e.g. separate per-console folders, since Android's picker
    // blocks selecting an SD card root): re-prompts with the added folders until Done.
    const folders = JSON.parse(host.folders?.() || '[]');
    const adding = !!state.setupAdding;
    const labels = adding ? ['Add another folder…', 'Done']
      : ['Add games folder…', folders.length ? 'Keep my folders' : 'Use the Games folder', 'Skip'];
    // Show only the folders added so far and any missing BIOS notices (updated via setupNote).
    state.setupNote = () => [
      adding ? folders.map(shortPath).join('\n') : (!folders.length ? 'Looks in Games/ automatically (e.g. Games/PSP, Games/PS2).' : ''),
      ...biosNotes(),
    ].filter(Boolean).join('\n\n');
    pick(title, labels, adding ? 1 : 0, at => {
      state.setupNote = null;
      if (at === 0) { state.setupAdding = true; state.setupAsked = null; host.addFolder(); return; }
      next();
      // A scan already under way (file access was just given) is not asked for twice: its news is said.
      if (!adding && at === 1) { if ($('scan').textContent) state.scanAsked = true; else scanForGames(); }
      setTimeout(runSetup, 350);
    }, state.setupNote(), {cancel: false});
  } else if (step === 'cores') {
    showCoreStep(title, next);
  } else if (step === 'dictionaries') {
    // Done once a dictionary is installed, or when it is skipped: not by opening the screen.
    if (host.hasDictionary?.()) {
      next();
      state.setupPassed = [...(state.setupPassed || []), step];
      state.setupAsked = null;
      setTimeout(runSetup, 50);
      return;
    }
    let offered = [];
    try { offered = JSON.parse(host.recommended?.() || '[]'); } catch (e) { /* its own screen offers them */ }
    const ticks = offered.map(one => ({tick: !!one.on, name: one.name + ' · ' + one.kind, side: one.mb + ' MB'}));
    const labels = [...ticks, '', 'Import your own…', 'Skip'];
    const get = ticks.length;
    const name = () => {
      const chosen = offered.filter((one, at) => ticks[at].tick);
      labels[get] = chosen.length ? `Download ${chosen.length} (${chosen.reduce((sum, one) => sum + one.mb, 0)} MB)` : 'Choose dictionaries…';
    };
    name();
    pick(title, labels, get, at => {
      if (at === get + 2) { next(); setTimeout(runSetup, 350); return; }
      // Its screen comes over the page (or on the second display). Once it is left the page is
      // read again: with a dictionary installed the setup goes on, without one this is asked again.
      state.setupAsked = null;
      const files = offered.filter((one, index) => ticks[index].tick).map(one => one.file).join(',');
      host.open(at === get && files ? 'dictionaries:recommended:' + files : 'dictionaries');
    }, 'Add a dictionary to look up words. These are free.', {cancel: false, flip(at) { ticks[at].tick = !ticks[at].tick; name(); }});
  } else if (step === 'anki') {
    pick(title, ['Set up Anki…', 'Skip'], 0, at => {
      next();
      if (at === 0) host.open('anki'); else setTimeout(runSetup, 350);
    }, 'Optional. Needs AnkiDroid (or AnkiConnect on your network).', {cancel: false});
  } else if (step === 'marks') {
    showMarksStep(title, next);
  } else {
    pick(title, ['Add GameNative folder…', 'Skip'], 0, at => {
      next();
      if (at === 0) host.addFolder();
    }, 'To list your GameNative games here and start them directly: in GameNative, open Settings › Interface › Frontend Sync, turn it on and choose a folder (a new one such as Games/GameNative). Then add that same folder here.', {cancel: false});
  }
}

/** Which button marks games show: the user's popup marked as the answer in hand has it, its card button lit on the controller. */
function showMarksStep(title, next) {
  let example = {};
  try { example = JSON.parse(host.padMarksExample?.() || '{}'); } catch (e) { /* the rows without marks */ }
  const chosen = host.padMarks?.() === 'controller' ? 1 : 0;
  const answers = [{name: "The console's buttons", ...example.console}, {name: 'The buttons on this controller', ...example.own}];
  let mark = () => {};
  pick(title, answers, chosen, at => {
    host.setPadMarks?.(at === 0 ? 'console' : 'controller');
    next();
    setTimeout(runSetup, 350);
  }, 'Which buttons should games show?\nMenus always show the buttons on this controller.', {cancel: false, first: 0, moved: at => mark(answers[at]?.keys)});
  const drawing = Object.assign(document.createElement('div'), {className: 'marks-example'});
  const caption = Object.assign(document.createElement('small'), {textContent: `Example: ${example.system || 'PS2'} game`});
  const popup = document.createElement('div'), picture = document.createElement('div');
  drawing.append(caption, popup, picture);
  $('pick-note').append(drawing);
  padDrawing(picture, example.names || {}, 'north');
  try { mark = popupExample(popup); } catch (e) { console.error(e); popup.remove(); }
  mark(answers[chosen].keys);
}

// Only the active Cores picker listens for new results. A completed or dismissed
// step stays closed. Keep the selected action when a download row appears above it.
function showCoreStep(title, next, focus) {
  let offer = {};
  try { offer = JSON.parse(host.coresOffer?.() || '{}'); } catch (e) { /* manual choice still works */ }
  const needed = Array.isArray(offer.needed) ? offer.needed : [];
  const loading = offer.fetched === false || offer.scanning;
  if (!loading && offer.installed > 0 && !needed.length && !offer.offline) {
    next();
    // Passed by itself in this run: not looked at again, also where nothing can be kept (as the
    // dictionaries step), or it would be asked for ever.
    state.setupPassed = [...(state.setupPassed || []), 'cores'];
    state.setupAsked = null;
    setTimeout(runSetup, 50);
    return;
  }
  const total = offer.totalBytes || 0;
  const actions = ['choose', 'skip'];
  const labels = ['Choose cores…', 'Not now'];
  let note = 'Install cores for the systems you play, or add them later in Settings › Cores.';
  if (needed.length && total > 0) {
    const size = Math.max(1, Math.round(total / (1 << 20)));
    const what = needed.length === 1 ? needed[0].system : needed.length + ' cores';
    actions.unshift('get');
    labels.unshift('Get ' + what + ' · ' + size + ' MB');
    note = needed.map(c => c.system).filter(Boolean).join(', ');
  } else if (offer.offline) {
    note = "Couldn't load the core list. You can install cores later in Settings › Cores.";
    labels[0] = 'Open cores…';
    labels[1] = 'Continue';
    focus ||= 'skip';
  } else if (loading) {
    note = offer.scanning ? 'Looking for games…' : 'Checking for cores…';
  }
  pick(title, labels, Math.max(0, actions.indexOf(focus)), at => {
    if (actions[at] === 'skip') { next(); setTimeout(runSetup, 350); return; }
    state.setupAsked = null;
    if (actions[at] === 'get' && host.installCores) host.installCores(needed.map(c => c.id).join(','));
    else host.open('cores');
  }, note, {cancel: false});
  state.picking.refreshCores = () => {
    const selected = actions[state.picking.at];
    closePick();
    showCoreStep(title, next, selected);
  };
}

function closePick() {
  state.picking = null;
  state.setupNote = null;
  $('pick').hidden = true;
  $('pick-note').querySelector('iframe')?.remove();
}

/** A row that only shuts the list, under rows that each do something. */
function cancelRow() {
  const item = document.createElement('li');
  item.textContent = 'Cancel';
  item.className = 'cancel';
  item.setAttribute('role', 'button');
  item.onclick = closePick;
  return item;
}

function drawPick() {
  const list = $('pick-rows'), keys = $('pick-keys');
  list.textContent = '';
  keys.textContent = '';
  const picking = state.picking;
  picking.labels.forEach((label, index) => {
    const item = document.createElement(picking.keys ? 'button' : 'li');
    if (label && label.head) {
      // A heading among the rows ("Other apps"): never chosen.
      item.textContent = label.head;
      item.className = 'head';
    } else {
      if (label && label.tick !== undefined) {
        // A row that is in or out, with what it is at its right: it stays open.
        const name = document.createElement('span'), side = document.createElement('small');
        name.textContent = label.name;
        side.textContent = label.side || '';
        item.className = 'tick';
        item.setAttribute('role', 'checkbox');
        item.setAttribute('aria-checked', String(label.tick));
        item.append(name, side, squareSwitch(label.tick));
      } else {
        const name = document.createElement('span');
        putText(name, label?.name ?? label);
        item.append(name);
        if (label?.marks) {
          item.classList.add('marked');
          item.append(Object.assign(document.createElement('span'), {className: 'marks', textContent: label.marks.join('  ')}));
        }
        if (index === picking.first) item.append(Object.assign(document.createElement('small'), {textContent: 'Default'}));
        item.setAttribute('role', 'button');
      }
      item.classList.toggle('on', index === picking.at);
      item.classList.toggle('now', index === picking.now);
      if (picking.keys && index === 0) item.classList.add('strong');
      item.onclick = () => {
        if (label && label.tick !== undefined) { picking.at = index; picking.flip(index); drawPick(); return; }
        const chosen = state.picking.chosen;
        closePick();
        chosen(index);
      };
    }
    (picking.keys ? keys : list).append(item);
  });
  if (picking.cancel) {
    const item = cancelRow();
    if (picking.at === picking.labels.length) item.classList.add('on');
    list.append(item);
  }
  list.children[picking.at]?.scrollIntoView({block: 'nearest'});
  picking.moved?.(picking.at);
}

/**
 * The panel over the page: `labels` (a string a row, `{head}` a heading, `{tick, name, side}` a row
 * that is in or out), the row marked at first, what a choice does, a note above the rows.
 * Values to choose from are listed alone, the one in use marked. `acts`: rows that each do
 * something, which end with a Cancel row; `cancel: false` says that their own rows have one.
 */
function pick(title, labels, at, chosen, note, options = {}) {
  let first = Math.max(at, 0);
  while (labels[first]?.head && first < labels.length - 1) first++;
  const acts = !!options.acts || options.cancel === false;
  state.picking = {labels, at: first, now: acts ? -1 : at, chosen, cancel: acts && options.cancel !== false, keys: !!options.keys, flip: options.flip, moved: options.moved, first: options.first ?? -1};
  $('pick').classList.toggle('acts', acts);
  // Few answers stay in view and the text over them scrolls; a long list scrolls itself.
  $('pick').classList.toggle('few', labels.length <= 3);
  $('pick-title').textContent = title;
  $('pick-note').textContent = note || '';
  $('pick').hidden = false;
  drawPick();
}

/** A question: `yes` does it, Cancel (in hand at first) does not. */
function ask(title, note, yes, act) {
  pick(title, [yes, 'Cancel'], 1, at => { if (at === 0) act(); }, note, {cancel: false, keys: true});
}

/** A key on the choice list that is up: up and down move, Enter chooses, Escape shuts it. */
function pickKey(name) {
  const picking = state.picking;
  if (!picking) return;
  if (picking.keys && (name === 'ArrowLeft' || name === 'ArrowRight')) name = name === 'ArrowLeft' ? 'ArrowDown' : 'ArrowUp';
  if (name === 'Escape' || picking.search) {
    if (name === 'Escape') closePick();
    else if (name === 'ArrowUp' || name === 'ArrowDown') picking.move(name === 'ArrowUp' ? -1 : 1);
    else if (name === 'Enter' || name === 'Play') picking.take(picking.found[picking.at]);
  } else if (name === 'ArrowUp' || name === 'ArrowDown') {
    const by = name === 'ArrowUp' ? -1 : 1;
    const last = picking.labels.length - (picking.cancel ? 0 : 1);
    let next = picking.at + by;
    while (picking.labels[next]?.head) next += by;
    if (next >= 0 && next <= last) {
      picking.at = next;
      drawPick();
    }
  } else if (name === 'Enter' || name === 'Play') {
    if (picking.labels[picking.at]?.tick !== undefined) { picking.flip(picking.at); drawPick(); return; }
    closePick();
    if (picking.at < picking.labels.length) picking.chosen(picking.at);
  }
}

/** A game chosen on its console's shelf, that shelf shown. */
function showOnShelf(game) {
  const at = state.pages.findIndex(one => one.key === 'console:' + game.system);
  if (at < 0) return;
  state.chosen[state.pages[at].key] = game.path;
  state.lastGame = game;
  goTo(at);
}

/** Words in the form they are compared in: full and half width, capitals, and the two kana alike. */
const searchWords = text => String(text || '').normalize('NFKC').toLowerCase()
  .replace(/[\u30a1-\u30f6]/g, kana => String.fromCharCode(kana.charCodeAt(0) - 0x60));

/**
 * A list looked through by typing: `find` gives the rows for what is typed ({label, act}, the best
 * first). A controller goes along them with up and down while the line keeps what was typed.
 */
function searchList(title, hint, find) {
  $('pick').classList.remove('acts', 'few');
  $('pick-title').textContent = title;
  $('pick-note').textContent = '';
  $('pick-keys').textContent = '';
  const list = $('pick-rows');
  list.textContent = '';
  const line = document.createElement('li');
  line.className = 'field';
  const field = document.createElement('input');
  field.type = 'search';
  field.placeholder = hint;
  const shut = Object.assign(document.createElement('button'), {type: 'button', innerHTML: '<svg class="sign" viewBox="0 0 12 12" aria-hidden="true"><path d="m2 2 8 8M10 2l-8 8"/></svg>'});
  shut.setAttribute('aria-label', 'Close');
  shut.onclick = closePick;
  line.append(field, shut);
  list.append(line);
  const search = state.picking = {
    search: true, found: [], at: 0,
    move(by) {
      search.at = Math.max(0, Math.min(search.found.length - 1, search.at + by));
      search.mark();
    },
    mark() {
      search.found.forEach((one, index) => one.item.classList.toggle('on', index === search.at));
      search.found[search.at]?.item.scrollIntoView({block: 'nearest'});
    },
    take(one) {
      if (!one) return;
      field.blur();
      closePick();
      one.act();
    },
  };
  field.oninput = () => {
    while (list.children.length > 1) list.lastChild.remove();
    const wanted = searchWords(field.value).trim();
    search.at = 0;
    search.found = wanted ? find(wanted) : [];
    for (const one of search.found) {
      const item = one.item = document.createElement('li');
      item.setAttribute('role', 'button');
      const name = document.createElement('span'), side = document.createElement('small');
      putText(name, one.label);
      side.textContent = one.where || '';
      item.append(name, side);
      item.onclick = () => search.take(one);
      list.append(item);
    }
    if (wanted && !search.found.length) list.append(Object.assign(document.createElement('li'), {className: 'none', textContent: 'No results'}));
    list.scrollTop = 0;
    search.mark();
  };
  $('pick').hidden = false;
  field.focus();
}

/** A title looked for by any of its names: every word typed is somewhere in them. */
function findTitle() {
  const all = state.games.concat(state.missing).map(game => {
    const record = recordOf(game);
    return {
      label: shelfName(game), where: tabName(game.console, game.system, game.short) + (game.missing ? ' · ' + NOT_IN_LIBRARY : ''),
      names: [shelfName(game), game.title, record?.english, record?.title].filter(Boolean).map(searchWords),
      act() { showOnShelf(game); },
    };
  });
  searchList('Search games', 'Game name', wanted => {
    const words = wanted.split(/\s+/);
    const holds = all.filter(one => words.every(word => one.names.some(name => name.includes(word))));
    const begins = holds.filter(one => one.names.some(name => name.startsWith(wanted)));
    return [...begins, ...holds.filter(one => !begins.includes(one))];
  });
}

function servicesText() {
  try { return Object.keys(JSON.parse(host.services() || '{}')).join(' · '); } catch (e) { return ''; }
}

/** Widescreen: one row for every console whose core has a wide picture (the desktop's WideStep). */
function wideRow() {
  let wide = null;
  try { wide = JSON.parse(host.wide?.() || 'null'); } catch (e) { /* none */ }
  if (!wide || !wide.choices?.length) return [];
  return [{
    title: 'Widescreen', id: 'wide', about: wide.consoles.join(', '), first: () => host.setWide('off'),
    ...listOf('Widescreen', wide.choices.map(value => value === 'off' ? 'Off' : value), wide.choices.indexOf(wide.value), at => { host.setWide(wide.choices[at]); rebuild(); }, wide.choices.indexOf('off')),
  }];
}

/**
 * Update: a dev build against the one the home server's Files page offers (host.update, dev only);
 * a published build against the latest release on GitHub (host.release, Updater.kt), installed here.
 */
function updateRow() {
  let update = null;
  try { update = JSON.parse(host.update?.() || 'null'); } catch (e) { /* none */ }
  if (!update) return releaseRow();
  const said = !update.version ? 'Not checked yet' : update.newer ? update.version + ' available' : 'Up to date';
  return [{
    title: 'Check for updates', id: 'update', side: said, value: update.newer ? update.version : said, go: update.newer ? 'Download' : 'Check now',
    about: '',
    act() { if (update.newer) host.openUpdate(update.url); else { host.askServices(); say('Checking for updates…'); } },
  }];
}

function releaseRow() {
  let release = null;
  try { release = JSON.parse(host.release?.() || 'null'); } catch (e) { /* none */ }
  if (!release) return [];
  const said = release.newer ? release.version + ' available' : release.checked ? 'Up to date' : 'Not checked yet';
  return [{
    title: 'Check for updates', id: 'update', side: said, value: release.newer ? release.version : said, go: release.newer ? 'Install' : 'Check now',
    about: '',
    act() {
      if (release.newer) { host.installRelease(); say('Downloading update…'); } else { host.checkRelease(); say('Checking for updates…'); }
    },
  }];
}

// ---- The Developer page: what a row is called (the desktop's, program/labels.json) ----

const labels = () => { try { return JSON.parse(host.labels?.() || '{}'); } catch (e) { return {}; } };

function developerPage() {
  const renaming = !!state.renaming;
  const count = Object.keys(labels()).length;
  const rows = [
    {
      title: 'Rename labels', id: 'rename', side: renaming ? 'On' : 'Off', value: renaming ? 'On' : 'Off', go: renaming ? 'Turn off' : 'Turn on',
      about: '',
      act() { state.renaming = !renaming; rebuild(); },
    },
    {
      title: 'Copy labels', id: 'copy', side: count ? count + ' renamed' : 'None', go: 'Copy',
      about: '',
      act() { host.copyLabels(); say('Copied'); },
    },
    {
      title: 'Reset labels', id: 'clear', go: 'Reset', about: '',
      act() { host.setLabel('', ''); rebuild(); },
    },
    ...(renaming ? state.pages.filter(one => !one.shelf).map(one => ({
      title: 'Page: ' + (one.name || one.head), id: 'page:' + one.key, go: 'Rename', about: '',
      act() { host.askLabel('Page/' + (one.name || one.head), one.head); },
    })) : []),
  ];
  return {key: 'developer', tab: 'Developer', head: 'Developer', sub: '', rows: rows.map(row => ({file: '開発', ...row}))};
}

/**
 * Maps current row titles to their previous built-in titles so custom labels saved under earlier
 * "Page/Title" keys continue to match; newly saved overrides use the current keys.
 */
const FORMER_TITLES = {
  'Refresh library': 'Scan for games',
  'Allow file access': 'Allow access to your games',
  'Add game from another app': 'Add game',
  'Reading days': 'Days with reading',
  'Games started': 'Games begun',
  'Full statistics': 'History',
  'Date & time': 'Date and time',
  'No apps': 'No other apps',
  'Shortcut buttons': 'Buttons in a game',
  'CRT filter': 'CRT picture',
  'Search settings': 'Find a setting',
  'Home server': 'Home server services',
  'Search games': 'Find a title',
  'Sort by': 'Shelf order',
  'Show games': 'Games shown',
  'Add game folder…': 'Add games folder',
  'Reading stats over the game': 'Statistics in game',
};

/** Applies custom page and row label overrides, or switches rows to rename actions in rename mode. */
function applyLabels(pages) {
  const mine = labels();
  for (const one of pages) {
    if (one.shelf) continue;
    one.name = one.name || one.head;
    const called = mine['Page/' + one.name];
    if (called) one.head = one.tab = called;
    if (one.key === 'developer') continue;
    for (const row of one.rows) {
      const key = one.name + '/' + row.title;
      const former = FORMER_TITLES[row.title];
      if (former && !mine[key] && mine[one.name + '/' + former]) mine[key] = mine[one.name + '/' + former];
      if (state.renaming) {
        const now = mine[key] || row.title;
        row.go = 'Rename';
        row.act = () => host.askLabel(key, now);
        delete row.step;
      }
      if (mine[key]) row.title = mine[key];
    }
  }
}

/** A setting that is on or off: a tap turns it the other way, as left and right do. */
function switchOf(on, set) {
  const flip = () => { set(!on); rebuild(); };
  return {kind: 'switch', on, side: on ? 'On' : 'Off', value: on ? 'On' : 'Off', go: on ? 'Turn off' : 'Turn on', act: flip, step: flip};
}

/** The row of one, and with `first` (on or off at first) what "Reset this page" does. */
function switchRow(title, id, on, set, first) {
  return {title, id, about: '', ...switchOf(on, set), ...(first === undefined ? {} : {first: () => set(first)})};
}

/** A setting with values to choose from: a tap lists them, left and right go along them. `first`: the one it has at first. */
function listOf(title, names, now, take, first = -1) {
  return {
    kind: 'list', side: names[now] || '', value: names[now] || '', go: 'Change',
    act() { pick(title, names, now, take, '', {first}); },
    step(direction) { take((Math.max(now, 0) + direction + names.length) % names.length); },
  };
}

/** A number the page keeps for the app (the Steam Controller's pads). */
function numberRow(title, id, value, low, high, step, write) {
  return {title, id, about: '', ...numberOf({value, low, high, step, said: number => Number(number).toFixed(1) + '×', write(number) { write(String(number)); rebuild(); }})};
}

/**
 * Controls beside the controller screen and Haptics: the toolbar over a game (the second display's
 * keys, or the drawer along the foot), the letters of the controller's buttons where there is a
 * controller, and the Steam Controller's pads while one is plugged in (the desktop's rows).
 */
function controlRows() {
  const rows = [];
  if (host.toolbar) rows.push(switchRow('Toolbar', 'toolbar', host.toolbar(), on => host.setToolbar(on), true));
  if (host.padLayout && host.hasController?.()) {
    const layouts = [['auto', 'Automatic'], ['xbox', 'Xbox'], ['nintendo', 'Nintendo'], ['playstation', 'PlayStation']];
    const now = Math.max(layouts.findIndex(one => one[0] === host.padLayout()), 0);
    rows.push({title: 'Controller layout', id: 'pad-layout', about: '', first: () => host.setPadLayout('auto'),
      ...listOf('Controller layout', layouts.map(one => one[1]), now, at => { host.setPadLayout(layouts[at][0]); rebuild(); }, layouts.findIndex(one => one[0] === 'auto'))});
  }
  if (host.padMarks) {
    const marks = ['console', 'controller'], now = host.padMarks() === 'console' ? 0 : 1;
    rows.push({title: 'Buttons shown in games', id: 'pad-marks', about: '', first: () => host.setPadMarks('controller'),
      ...listOf('Buttons shown in games', ['Console', 'Controller'], now, at => { host.setPadMarks(marks[at]); rebuild(); }, 1)});
  }
  let steam = null;
  try { steam = JSON.parse(host.steamPads?.() || 'null'); } catch (e) { /* none */ }
  if (steam?.attached && steam.allowed === false) {
    rows.push({title: 'Allow Steam Controller', id: 'steam-allow', about: '', go: 'Allow', act() { host.allowSteam(); }});
  }
  if (steam?.attached) {
    for (const one of steam.rows) {
      const write = value => host.setSteamPad(one.key, value);
      rows.push(one.switch ? switchRow(one.label, 'steam-' + one.key, one.value !== 0, on => write(on ? '1' : '0'))
        : numberRow(one.label, 'steam-' + one.key, one.value, one.low, one.high, one.step, write));
    }
  }
  return rows;
}

/** Box art source toggles matching the desktop Library settings (ArtSources): VNDB, public collections, and ScreenScraper. */
function artRows() {
  let art = null;
  try { art = JSON.parse(host.artSources?.() || 'null'); } catch (e) { /* none */ }
  if (!art) return [];
  const missing = boxArtRun(false).length;
  return [
    {title: 'Set box art', id: 'art-set', go: 'Open', kind: missing ? 'box' : 'open', side: missing ? `${missing} missing` : '', value: missing ? `${missing} missing` : '', about: '', act() { setBoxArt(); }},
    switchRow('Box art from VNDB', 'art-vndb', art.vndb, on => host.setArtSource('vndb', on)),
    switchRow('Box art from public collections', 'art-collections', art.collections !== false, on => host.setArtSource('collections', on)),
    switchRow('Box art from ScreenScraper', 'art-ss', art.screenscraper, on => host.setArtSource('screenscraper', on)),
    {title: 'ScreenScraper account', id: 'art-ss-account', go: 'Edit', kind: 'box', side: art.account || 'Not set', value: art.account ? 'Set' : 'Not set', about: '', act() { host.askScreenScraper(); }},
  ];
}

/** The game folders by name, each with its way out of the library, and the row that adds one. */
function folderRows(folders) {
  return [...folders.map(folder => ({
    title: shortPath(folder), side: '', value: '', about: folder, go: 'Remove', id: folder, also: 'Remove',
    alsoAct() {
      ask('Remove ' + shortPath(folder) + ' from library?', folder + '\nGames stay on your device.', 'Remove', () => { host.removeFolder(folder); Front.reload(); });
    },
    act() { this.alsoAct(); },
  })), {title: 'Add game folder…', about: '', go: 'Add', id: 'add', act() { host.addFolder(); }}];
}

/** A row of Settings that opens its own rows under it, one such row open at a time. */
function nestRows(id, title, side, inside) {
  const open = state.nest === id;
  const row = {
    title, id, side, value: side, about: '', kind: 'nest', nest: open ? 'open' : 'shut', go: open ? 'Close' : 'Open',
    act() { state.nest = open ? null : id; state.chosen.settings = id; makeSettingsAgain(); },
    step(direction) { if ((direction > 0) !== open) this.act(); },
  };
  return [row, ...(open ? inside.map((one, at) => ({...one, nest: at === inside.length - 1 ? 'last' : 'child', in: id})) : [])];
}

/** The first start's steps from the first again (Settings › About › Setup). */
function runSetupAgain() {
  try {
    localStorage.removeItem('setup-done');
    localStorage.removeItem('setup-step');
    localStorage.removeItem('setup-marks');
  } catch (e) { /* nothing kept, nothing to clear */ }
  state.setupAsked = null;
  state.setupAdding = false;
  state.setupPassed = [];
  runSetup();
}

function settingsPage() {
  const open = (title, about, what) => ({title, about, go: 'Open', kind: 'open', act() { host.open(what); }, id: what});
  const folders = JSON.parse(host.folders());
  const home = host.homeScreen?.();
  // Chosen here but not yet in Android: the tap asks Android, or takes it back.
  const homeRow = home ? [{
    title: 'Home screen', id: 'home', about: '', ...switchOf(home !== 'off', on => host.setHomeScreen(on)),
    ...(home === 'waiting' ? {side: 'Not set in Android', value: 'Choose', go: 'Choose', step: undefined, act() {
      pick('Home screen', ['Set in Android', 'Turn off'], 0, at => { if (at === 0) host.system('home'); else { host.setHomeScreen(false); rebuild(); } }, '', {acts: true});
    }} : {}),
  }] : [];
  // Where each line goes besides the popup: clipboard, and on the dev line the text server.
  let sources = [open('Text output', 'Clipboard', 'settings:SOURCES')];
  const user = host.achievementsUser?.() || '';
  const themes = Object.keys(state.themes).sort((a, b) => state.themes[a].order - state.themes[b].order);
  const setTheme = key => {
    state.theme = key;
    try { localStorage.setItem('look', state.theme); } catch (e) { /* for this run alone */ }
    applyTheme();
    rebuild();
  };
  const backgrounds = [{key: 'off', name: 'Off'}, {key: 'tea', name: 'Tea check (cycle)'}, ...Tea.FLAVOURS];
  const setBackground = key => {
    state.background = key;
    try { localStorage.setItem('background', key); } catch (e) { /* for this run alone */ }
    applyTheme();
    rebuild();
  };
  const setOrder = order => {
    state.order = order;
    try { localStorage.setItem('order', order); } catch (e) { /* for this run alone */ }
  };
  const rows = [
    // Library, in the desktop's order.
    {title: 'Add game', about: '', go: 'Add', kind: 'list', id: 'add-title', act() { addGame(); }},
    {title: 'Sort by', side: orderText(), value: ORDERS[orderKeys()[0]?.[0] || 'last'][0], go: 'Change', kind: 'list', id: 'order', about: '', act: pickOrder, first: () => setOrder('last')},
    ...(window.Neo ? [{
      title: 'Library layout', id: 'library-layout', about: '', first: () => window.Neo.setLayout('shelf-neo'),
      ...listOf('Library layout', window.Neo.layouts.map(one => one.label), window.Neo.layouts.findIndex(one => one.key === window.Neo.layout()), at => window.Neo.setLayout(window.Neo.layouts[at].key), window.Neo.layouts.findIndex(one => one.key === 'shelf-neo')),
    }] : []),
    {
      title: 'Game titles', id: 'titles', about: '', first: () => setJapaneseTitles(false),
      ...listOf('Game titles', ['English first', 'Japanese first'], japaneseTitles() ? 1 : 0, at => { setJapaneseTitles(at === 1); rebuild(); }, 0),
    },
    {
      title: 'Show games', id: 'all', about: '', first: () => host.setAllGames?.(true),
      ...listOf('Show games', ['All games', 'Scripted only'], host.allGames?.() ? 0 : 1, at => { host.setAllGames?.(at === 0); rebuild(); }, 0),
    },
    ...(host.showMissing ? [switchRow('Supported games not in library', 'missing', host.showsMissing(), on => { host.showMissing(on); Front.reload(); }, false)] : []),
    ...nestRows('folders', 'Game folders', String(folders.length || ''), folderRows(folders)),
    ...(host.artSources ? nestRows('art', 'Box art', '', artRows()) : []),
    {title: 'Refresh library', about: '', go: 'Scan', act() { scanForGames(); }, id: 'scan'},
    // The magnifier in the library's foot is a finger's: a controller finds a game from here.
    ...(document.body.classList.contains('pad') ? [{title: 'Search games', about: '', go: 'Search', kind: 'find', id: 'find', act() { findTitle(); }}] : []),
    // Display.
    {
      title: 'Theme', id: 'look', about: '', first: () => setTheme(state.themes.kon ? 'kon' : themes[0]),
      ...listOf('Theme', themes.map(key => state.themes[key].name), themes.indexOf(state.theme), at => setTheme(themes[at]), themes.indexOf('kon')),
    },
    // The tea check is Paper's alone, and the only background there is here.
    ...(state.theme === 'paper' ? [{
      title: 'Background', id: 'background', about: '', first: () => setBackground('off'),
      ...listOf('Background', backgrounds.map(one => one.name), Math.max(0, backgrounds.findIndex(one => one.key === state.background)), at => setBackground(backgrounds[at].key), 0),
    }] : []),
    {title: 'Icon', side: iconName(), about: '', value: iconName(), go: 'Change', kind: 'list', act() { host.pickIcon(); }, id: 'icon'},
    {
      title: 'Menu text size', id: 'text-size', about: '', first: () => setTextSize(1),
      ...listOf('Menu text size', TEXT_SIZES.map(one => one[0]), textSizeIndex(), setTextSize, 1),
      step(direction) { setTextSize(textSizeIndex() + direction); },
    },
    ...(host.setReducedMotion ? [switchRow('Reduce motion', 'reduce-motion', host.reducedMotion(), on => { host.setReducedMotion(on); applyMotion(); }, false)] : []),
    // The reading layer's pages (ReaderSettingsActivity), each in the group it belongs to.
    open('Text panel', 'Furigana, text size, position', 'settings:TEXT_PANEL'),
    ...wideRow(),
    (() => {
      const now = window.CrtScreen?.name() || '';
      return {title: 'CRT filter', id: 'crt', side: now, value: now, about: '', go: 'Open', kind: 'open', act() { window.CrtScreen?.show(); }};
    })(),
    ...homeRow,
    open('Popup', 'Popup editor, looking up words, definitions', 'settings:POPUP'),
    open('Dictionaries', 'Yomitan dictionaries', 'dictionaries'),
    open('Anki', 'Anki, screenshot, audio', 'settings:CARDS'),
    // What each button does, for all consoles or each (map.js), plus touch, pointer, and Lookup mode settings.
    {title: 'Button mapping', about: 'Game buttons, shortcuts', go: 'Open', kind: 'open', act() { openMap(); }, id: 'controller'},
    open('Touch & pointer', 'On-screen buttons, Lookup mode', 'settings:CONTROLLER'),
    ...(host.haptics && host.hasVibrator?.() ? [switchRow('Haptics', 'haptics', host.haptics(), on => host.setHaptics(on), true)] : []),
    ...controlRows(),
    // The search itself, not the page it is on: the row does what it says.
    {title: 'Search settings', about: '', go: 'Search', kind: 'find', act() { findSetting(); }, id: 'settings'},
    // Statistics: reading clock, in-game stats, shared stats folder, and study tracker.
    open('Reading clock', 'Pause, idle timeout', 'settings:READING_CLOCK'),
    open('Reading stats over the game', 'Style, period, daily goal, size', 'settings:STATS_LINE'),
    // The folder each device writes its reading to and reads every other device's from (SharedStats.kt).
    ...(host.statsFolder ? [(() => {
      let folder = {};
      try { folder = JSON.parse(host.statsFolder()); } catch (e) { /* none */ }
      const devices = folder.devices || 0;
      return {title: 'Statistics folder', id: 'stats-folder', go: 'Edit', kind: 'box',
        side: !folder.access ? 'Needs access to all files' : shortPath(folder.path || '') + (devices ? ` · ${devices} other device${devices === 1 ? '' : 's'}` : ''),
        value: shortPath(folder.path || ''), about: devices ? `${devices} other device${devices === 1 ? '' : 's'}` : 'No other devices yet',
        act() { host.askStatsFolder(); }};
    })()] : []),
    ...(host.readingHistory ? [{title: 'Manage statistics', id: 'stats-manage', go: 'Open', kind: 'open', about: '', act() { HistoryScreen.all(); }}] : []),
    ...((deleted => deleted > 0 ? [{title: 'Restore deleted statistics', id: 'stats-restore', go: 'Restore', about: '', side: number(deleted) + ' characters', value: number(deleted), act() {
      ask(`Restore ${number(deleted)} characters?`, '', 'Restore', () => { host.restoreReading(); HistoryScreen.forget(); Front.reload(); });
    }}] : [])(host.deletedReading?.() || 0)),
    ...(host.trackerAddress ? [{
      title: 'Study tracker', id: 'tracker', go: 'Edit', kind: 'box', value: state.tracker ? 'On' : 'Off', about: host.trackerAddress() || '',
      side: state.tracker ? 'Last synced ' + ymdTime(new Date(state.tracker.at)) : host.trackerAddress() ? 'Not connected' : 'Not set',
      act() { host.askTrackerAddress(); },
    }] : []),
    // Integrations: sync, home server, RetroAchievements, and text output.
    ...(host.saveSync?.() ? [open('Save sync', '', 'settings:SAVE_SYNC')] : []),
    ...(host.services ? [{
      title: 'Home server', id: 'services', go: 'Refresh', side: servicesText() || 'Not connected', value: servicesText() ? 'Connected' : 'Not connected',
      about: '',
      act() { host.askServices(); say('Checking home server…'); },
    }] : []),
    {
      title: 'RetroAchievements', side: user || 'Not logged in', value: user || 'Off',
      // Logged in: the same box logs out.
      about: '', go: user ? 'Account' : 'Log in', kind: 'box', id: 'achievements',
      act() { host.achievementsLogin?.(); },
    },
    // Hardcore mode: no savestates, cheats or slow motion, as RetroAchievements asks (handed to the core at a game's start).
    ...(host.achievementsHardcore ? [{...switchRow('Hardcore mode', 'hardcore', host.achievementsHardcore(), on => host.setAchievementsHardcore(on), false), idle: !user}] : []),
    ...sources,
    // About: version, updates, logs, licences, and setup.
    {title: 'Version', id: 'version', side: appVersion(), value: appVersion(), about: ''},
    ...updateRow(),
    ...(host.shareLog ? [{title: 'Share log', id: 'share-log', go: 'Share', about: '', act() { host.shareLog(); say('Preparing the log. It includes game titles, folder paths and Anki deck names'); }}] : []),
    {title: 'Open-source licences', id: 'licences', go: 'Open', kind: 'open', about: '', act() { host.open('licences'); }},
    // The first start's steps again (folders, dictionaries, Anki), as the desktop's Setup.
    {title: 'Setup', id: 'setup', go: 'Start', kind: 'open', about: '', act() { runSetupAgain(); }},
    // Every console's games in one list (GameScriptsActivity), its consoles a filter there, as the
    // desktop's page.
    {title: 'Game scripts', about: 'Scripts, names and box art for each game', go: 'Open', kind: 'open', id: 'scripts', act() { host.openScripts(''); }},
    // Save states, the games' saves and save sync (SavesActivity), as the desktop's Saves page.
    open('Saves', '', 'saves'),
    // Every core built in, installed or offered for download (CoresActivity), as the desktop's page.
    open('Cores', '', 'cores'),
    // The games set up for OCR and the OCR engines, with meikiocr's download (OcrActivity).
    open('OCR', '', 'ocr'),
  ];
  return groupedSettings(rows.map(row => ({file: '設定', ...row})));
}

/**
 * Search settings: every setting by its name, wherever it is. The page's own rows (each group's,
 * and the Consoles page's), and every row of the reading layer's pages (host.settingsIndex:
 * Popup, Cards, Controller, Text panel, Reading stats, Reading clock, Lines to other apps). A row found is opened where it is: a page's own is done
 * as its key does, another's opens its page at it.
 */
function findSetting() {
  // Navigate to the selected Settings row, opening its parent group if needed.
  const showRow = (group, id, nest) => {
    goTo(state.pages.findIndex(one => one.key === 'settings'));
    state.nest = nest || null;
    state.foundRow = id;
    if (group) { openSettingsGroup(group, id); state.pane = 'rows'; draw(); return; }
    state.chosen.settings = id;
    makeSettingsAgain();
  };
  // The page's own rows, by what they are called now, each with the group it is in.
  const own = [];
  const before = [state.settingsGroup, state.splitGroup, state.nest];
  for (const nest of [null, 'folders', 'art']) {
    state.nest = nest;
    for (const group of settingsPage().every) {
      if (!group.inside.length) continue;
      const alone = group.inside.length === 1;
      if (!nest) own.push({id: 'group:' + group.key, title: group.title, where: 'Settings', act: alone ? group.inside[0].act : () => showRow(group.key, group.inside[0].id)});
      for (const row of group.inside) {
        if (alone || !row.act || row.id === 'reset-page' || own.some(one => one.id === row.id)) continue;
        own.push({id: row.id, title: row.title, where: 'Settings · ' + group.title, act() { showRow(group.key, row.id, row.in); }});
      }
    }
  }
  [state.settingsGroup, state.splitGroup, state.nest] = before;
  // The settings every core has, then each core's own.
  const coreRow = (scope, setting, where) => ({
    id: 'consoles:' + scope.console + ':' + setting.key, title: setting.label, where,
    act() {
      openCoreOptions(scope.console);
      state.consoleGroup = setting.group || null;
      state.chosen.consoles = state.foundRow = setting.key;
      rebuild();
    },
  });
  const layer = key => { try { return JSON.parse(host.layer(key, '')); } catch (e) { return []; } };
  const common = layer('');
  own.push(...common.map(setting => coreRow({console: ''}, setting, 'Core settings')));
  let cores = [];
  try { cores = JSON.parse(host.consoles()); } catch (e) { /* none */ }
  for (const core of cores) {
    own.push(...layer(core.key).filter(setting => setting.kind !== 3 && !common.some(one => one.key === setting.key))
      .map(setting => coreRow({console: core.key}, setting, 'Cores · ' + coreSystem(core))));
  }
  let theirs = [];
  try { theirs = JSON.parse(host.settingsIndex?.() || '[]'); } catch (e) { /* the page's own alone */ }
  let more = {};
  try { more = JSON.parse(host.searchWords?.() || '{}'); } catch (e) { /* names alone */ }
  const all = [...own, ...theirs.map(one => ({title: one.title, where: one.page, act() { host.openSetting(one.section, one.key); }}))]
    .map(one => ({label: one.title, where: one.where, act: one.act,
      name: searchWords(one.title), other: searchWords(more[one.title.toLowerCase()]), place: searchWords(one.where)}));

  searchList('Search settings', 'Setting name', wanted => {
    const typed = wanted.split(/\s+/);
    const begins = text => { const words = text.split(/[^\p{L}\p{N}]+/u); return typed.every(word => words.some(one => one.startsWith(word))); };
    // By its name, then by other words for it, then by any part of its name or place.
    const rank = one => begins(one.name) ? 0 : begins(one.other) || begins(one.name + ' ' + one.other) ? 1
      : typed.every(word => (one.name + ' ' + one.place).includes(word)) ? 2 : 3;
    return [0, 1, 2].flatMap(at => all.filter(one => rank(one) === at));
  });
}

/** The icon's name without its number ("Solarized", not "30 Solarized"). */
const iconName = () => String(host.icon?.() || '').replace(/^\d+\s+/, '');

/** This app's version, for About. */
function appVersion() {
  try { return host.version?.() || JSON.parse(host.release?.() || host.update?.() || '{}').mine || ''; } catch (e) { return ''; }
}

/**
 * Categorized Settings structure matching the desktop sections and order, with Dictionaries and
 * Game scripts directly on the top-level Settings page (omitting desktop-only Keys). The groups
 * stand beside their rows where there is room (rows.js, twoColumns), else a group opens as a page
 * of its own; single-item groups open their target directly without an extra submenu.
 */
const SETTING_GROUPS = [
  {key: 'library', title: 'Library', ids: ['add-title', 'order', 'library-layout', 'titles', 'all', 'missing', 'folders', 'art', 'scan', 'find']},
  {key: 'dictionaries', title: 'Dictionaries', ids: ['dictionaries']},
  {key: 'scripts', title: 'Game scripts', ids: ['scripts']},
  {key: 'cores', title: 'Cores', ids: ['cores']},
  {key: 'saves', title: 'Saves', ids: ['saves']},
  {key: 'ocr', title: 'OCR', ids: ['ocr']},
  {key: 'popup', title: 'Popup', ids: ['settings:POPUP']},
  {key: 'anki', title: 'Anki', ids: ['settings:CARDS']},
  {key: 'controls', title: 'Controls', ids: ['controller', 'settings:CONTROLLER', 'haptics', 'toolbar', 'pad-layout', 'pad-marks', 'steam-allow', 'steam-sensitivity', 'steam-acceleration',
    'steam-scroll', 'steam-trackball', 'steam-haptics', 'steam-tick_strength', 'steam-click_strength']},
  {key: 'display', title: 'Display', ids: ['look', 'background', 'icon', 'text-size', 'reduce-motion', 'settings:TEXT_PANEL', 'wide', 'crt', 'home']},
  {key: 'statistics', title: 'Statistics', ids: ['settings:READING_CLOCK', 'settings:STATS_LINE', 'stats-manage', 'stats-restore', 'stats-folder', 'tracker']},
  {key: 'integrations', title: 'Integrations', ids: ['settings:SAVE_SYNC', 'services', 'achievements', 'hardcore', 'settings:SOURCES']},
  {key: 'about', title: 'About', ids: ['version', 'update', 'share-log', 'licences', 'setup']},
];

function groupedSettings(rows) {
  const groupOf = row => row.in ? groupOf({id: row.in}) : SETTING_GROUPS.find(group => group.ids.includes(row.id))?.key || (row.id === 'settings' ? '' : 'library');
  const every = SETTING_GROUPS.map(group => {
    const inside = rows.filter(row => groupOf(row) === group.key);
    const resets = inside.map(row => row.first).filter(Boolean);
    // Box art's switches are on their own rows, open or not.
    if (group.key === 'library' && host.artSources) resets.push(() => { host.setArtSource('vndb', true); host.setArtSource('collections', true); host.setArtSource('screenscraper', false); });
    return {...group, inside: resets.length ? [...inside, {...resetRow(group.title, resets, group.key === 'library' ? 'All settings on this page will be reset to default. Your game folders and box art are kept.' : undefined), file: '設定'}] : inside};
  }).filter(group => group.inside.length);
  for (const group of every) for (const row of group.inside) if (row.id === state.foundRow) row.found = true;
  const search = rows.find(row => row.id === 'settings');
  if (twoColumns()) {
    const many = every.filter(group => group.inside.length > 1);
    const shown = every.find(group => group.key === state.splitGroup) || many[0];
    const held = state.groupHeld === 'settings' ? 'settings' : shown.key;
    return {key: 'settings', tab: 'Settings', name: 'Settings · ' + shown.title, head: 'Settings · ' + shown.title, sub: '', every, group: shown.key, hold: held,
      groups: [{key: 'settings', title: search.title, sign: 'find', act: search.act},
        ...every.map(group => group.inside.length > 1 ? {key: group.key, title: group.title}
          : {key: group.key, title: group.title, sign: 'open', act: group.inside[0].act})],
      rows: shown.inside};
  }
  const open = every.find(group => group.key === state.settingsGroup);
  if (open && open.inside.length > 1) {
    return {key: 'settings', tab: 'Settings', head: 'Settings · ' + open.title, line: open.title, sub: '', every, rows: open.inside};
  }
  // One row: the group is that row, under the group's name, with what the row says and does.
  const groups = every.map(group => group.inside.length === 1 ? {...group.inside[0], title: group.title, id: 'group:' + group.key, section: true} : {
    title: group.title, id: 'group:' + group.key, section: true, file: '設定', go: 'Open', kind: 'open', side: '', about: '',
    act() { openSettingsGroup(group.key, group.inside[0]?.id); },
  });
  return {key: 'settings', tab: 'Settings', head: 'Settings', sub: '', every, rows: [search, ...groups]};
}

function openSettingsGroup(key, first) {
  if (twoColumns()) {
    const other = state.splitGroup !== key;
    state.splitGroup = state.groupHeld = key;
    if (first) state.chosen.settings = first;
    if (other && !state.foundRow) state.nest = null;
    state.arriving = other;
  } else {
    state.settingsGroup = key;
    state.chosen.settings = first;
    state.arriving = true;
  }
  setInList(true);
  makeSettingsAgain();
  if (!state.foundRow) $('list').scrollTop = 0;
}

function closeSettingsGroup() {
  const was = state.settingsGroup;
  state.settingsGroup = null;
  state.nest = null;
  state.chosen.settings = 'group:' + was;
  state.arriving = true;
  rebuild();
}

/** Shuts the rows that are open under a row of Settings; false when none are. */
function closeNest() {
  if (!state.nest || page().key !== 'settings') return false;
  state.chosen.settings = state.nest;
  state.nest = null;
  makeSettingsAgain();
  return true;
}

// ---- Drawing ----

const page = () => state.pages[state.page];

function showCover(path) {
  const art = $('art'), cover = $('cover');
  art.classList.toggle('boxed', !!path);
  $('card').classList.toggle('boxed', !!path);
  if (!path) {
    cover.removeAttribute('src');
    cover.classList.remove('ready');
    return;
  }
  const source = pictureSource(path);
  if (cover.getAttribute('src') !== source) {
    // Another picture: unseen until it is read, then it fades in.
    cover.classList.remove('ready');
    cover.onload = () => cover.classList.add('ready');
    cover.onerror = () => { cover.classList.remove('ready'); art.classList.remove('boxed'); $('card').classList.remove('boxed'); };
    cover.src = source;
  }
}

/** A picture's address: a file on the device by its path, or one the build carries (covers/…, spines/…). */
const pictureSource = path => path.startsWith('/') ? 'file://' + path.split('/').map(encodeURIComponent).join('/') : path;

/** Sets whether controller focus is inside the active list page (true) or on the left rail (false). */
function setInList(on) {
  state.inList = !!on;
  if (!LOWER) document.body.classList.toggle('rail', !on && !page()?.shelf);
}

function chosenIndex() {
  const current = page();
  const id = state.chosen[current.key];
  const at = current.rows.findIndex(row => row.id === id);
  return at >= 0 ? at : 0;
}

/** A page of the library: a shelf, or the page an empty library has in their place. */
const inLibrary = one => !!one?.shelf || one?.key === 'library';

/**
 * Builds the top-level navigation items for the left vertical rail (matching Furochibi's layout):
 * Library (all shelves) followed by each non-hidden page. Consoles lives under Settings.
 */
function places() {
  const current = page();
  const shelf = state.pages.findIndex(one => one.key === state.lastShelf);
  const list = [{name: 'Library', at: shelf >= 0 ? shelf : Math.max(state.pages.findIndex(inLibrary), 0), on: inLibrary(current)}];
  state.pages.forEach((one, index) => {
    if (inLibrary(one) || one.hidden) return;
    list.push({name: one.tab, at: index, on: index === state.page || (!!current?.hidden && one.key === 'settings')});
  });
  return list;
}

/**
 * Spring-animated ink indicator behind the active rail tab (matching Furochibi's Shell.kt
 * stretchTo): the leading edge advances quickly while the trailing edge follows more slowly,
 * creating a stretch-and-settle motion driven by Compose-style damping ratio and stiffness.
 */
const railMark = {lead: null, tail: null, toLead: 0, toTail: 0, speedLead: 0, speedTail: 0, kLead: 0, kTail: 0, zLead: 0, zTail: 0, frame: 0, at: -1};
const SPRING_QUICK = [.78, 620], SPRING_SLOW = [.86, 260];

function stepRailMark(time) {
  const m = railMark;
  const box = $('railmark');
  if (!box) { m.frame = 0; return; }
  const dt = Math.min(.034, Math.max(.001, (time - (m.last || time)) / 1000 || .016));
  m.last = time;
  const step = (x, v, to, k, z) => {
    // Semi-implicit Euler: the acceleration of a mass of 1 on a spring with damping.
    const a = -k * (x - to) - 2 * z * Math.sqrt(k) * v;
    v += a * dt;
    return [x + v * dt, v];
  };
  [m.lead, m.speedLead] = step(m.lead, m.speedLead, m.toLead, m.kLead, m.zLead);
  [m.tail, m.speedTail] = step(m.tail, m.speedTail, m.toTail, m.kTail, m.zTail);
  const resting = Math.abs(m.lead - m.toLead) < .3 && Math.abs(m.tail - m.toTail) < .3 &&
    Math.abs(m.speedLead) < 2 && Math.abs(m.speedTail) < 2;
  if (resting) { m.lead = m.toLead; m.tail = m.toTail; }
  box.style.top = m.lead + 'px';
  box.style.height = Math.max(0, m.tail - m.lead) + 'px';
  m.frame = resting ? 0 : requestAnimationFrame(stepRailMark);
}

/** The mark to the place shown: at once the first time, else on its springs. */
function moveRailMark(button, index) {
  const m = railMark;
  const box = $('railmark');
  if (!box || !button) { if (box) box.style.height = '0px'; return; }
  const top = button.offsetTop, bottom = top + button.offsetHeight;
  if (m.lead === null || reduceMotion()) {
    m.lead = m.toLead = top; m.tail = m.toTail = bottom; m.at = index;
    box.style.top = top + 'px';
    box.style.height = (bottom - top) + 'px';
    return;
  }
  if (top === m.toLead && bottom === m.toTail) return;
  const forward = top > m.toLead;
  [m.zLead, m.kLead] = forward ? SPRING_SLOW : SPRING_QUICK;
  [m.zTail, m.kTail] = forward ? SPRING_QUICK : SPRING_SLOW;
  m.toLead = top; m.toTail = bottom;
  if (!m.frame) { m.last = 0; m.frame = requestAnimationFrame(stepRailMark); }
}

/** The mark at the place shown at once, after the rail's own layout changed. */
function resetRailMark() {
  railMark.lead = null;
  const buttons = Array.from($('rail')?.querySelectorAll('button') || []);
  if (railMark.at >= 0) requestAnimationFrame(() => moveRailMark(buttons[railMark.at], railMark.at));
}
// A new size (the device turned, the second display).
window.addEventListener('resize', resetRailMark);

/** How much smaller the rail's words must be for all of them to fit in `room`, each with `gap` to spare. */
function railScale(words, room, gap) {
  const length = words.reduce((sum, one) => sum + one, 0);
  return length ? Math.max(.5, Math.min(1, (room - gap * words.length) / length)) : 1;
}

/**
 * Keeps the rail's words inside their tabs on a short screen or with large system text. The tabs
 * are equal while every word fits its own; otherwise (`tight`) each gets height by its word's
 * length, and the words shrink only when all of them together are still too long.
 */
const RAIL_GAP = 10;
function fitRail() {
  const rail = $('rail');
  const buttons = Array.from(rail?.querySelectorAll('button') || []);
  if (!buttons.length || !rail.offsetHeight) return;
  rail.classList.remove('tight');
  rail.style.removeProperty('--fit');
  rail.style.removeProperty('--squeeze');
  const words = buttons.map(button => button.firstChild.offsetHeight);
  const heights = buttons.map(button => button.clientHeight);
  if (words.some((word, i) => word + RAIL_GAP > heights[i])) {
    rail.classList.add('tight');
    const scale = railScale(words, heights.reduce((sum, one) => sum + one, 0), RAIL_GAP);
    if (scale < 1) rail.style.setProperty('--fit', scale.toFixed(3));
    // The web view draws no font under 8px, times the system's text size: what is still too long
    // for its tab is drawn smaller instead.
    const left = Math.min(...buttons.map(button => (button.clientHeight - RAIL_GAP / 2) / button.firstChild.offsetHeight));
    if (left < 1) rail.style.setProperty('--squeeze', Math.max(.5, left).toFixed(3));
  }
  resetRailMark();
}
// The rail's height, and the L and R marks that come with a controller and take some of it.
const railSize = window.ResizeObserver ? new ResizeObserver(fitRail) : null;

/** Whether nothing is to glide or turn: the system asks for it, or *Reduce motion* is on. The styles go by the class `still`. */
function reduceMotion() {
  return document.documentElement.classList.contains('still');
}
function applyMotion() {
  const system = !!window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  document.documentElement.classList.toggle('still', system || !!(LOWER ? window.lowerStill : host.reducedMotion?.()));
}
applyMotion();

function drawRail() {
  const rail = $('rail');
  if (!rail || LOWER) return;
  const list = places();
  const names = list.map(place => place.name).join('|');
  // Built again only when the places change, so that the mark can go from one to the next.
  if (rail.dataset.places !== names) {
    rail.dataset.places = names;
    rail.textContent = '';
    const mark = letter => Object.assign(document.createElement('span'), {className: 'lr', textContent: letter});
    rail.append(Object.assign(document.createElement('i'), {id: 'railmark'}));
    rail.append(mark('R ▲'));
    list.forEach(() => {
      const button = document.createElement('button');
      button.type = 'button';
      button.append(document.createElement('b'));
      rail.append(button);
    });
    rail.append(mark('L ▼'));
    railMark.lead = null;
    railSize?.disconnect();
    [rail, rail.querySelector('.lr')].forEach(one => railSize?.observe(one));
    // The words are measured again once their font is there.
    document.fonts?.ready.then(fitRail);
  }
  const buttons = Array.from(rail.querySelectorAll('button'));
  let shown = -1;
  list.forEach((place, i) => {
    const button = buttons[i];
    button.className = place.on ? 'on' : '';
    button.setAttribute('aria-current', place.on ? 'page' : 'false');
    button.firstChild.textContent = place.name;
    button.onclick = () => goTo(place.at);
    if (place.on) shown = i;
  });
  // Another place: its page comes in as Furochibi's does (Turns.place), a fade with the page
  // settling from a touch further away.
  if (railMark.at >= 0 && shown >= 0 && shown !== railMark.at && !reduceMotion()) {
    const sheet = $('sheet');
    if (sheet) {
      // Restarting a fade that still runs needs a layout in between; the usual case (it has
      // ended and its class is off) adds it without laying the page out at the start of the change.
      if (sheet.classList.contains('placein')) {
        sheet.classList.remove('placein');
        void sheet.offsetWidth;
      }
      sheet.classList.add('placein');
      sheet.addEventListener('animationend', () => sheet.classList.remove('placein'), {once: true});
    }
  }
  railMark.at = shown;
  requestAnimationFrame(() => moveRailMark(buttons[shown], shown));
}

/**
 * Maps shoulder buttons to rail navigation: R (PageDown) moves up and L (PageUp) moves down,
 * matching the R ▲ and L ▼ indicators at the ends of the rail.
 */
const railStep = name => name === 'PageDown' ? -1 : 1;

/** Moves to the next (+1) or previous (-1) console's shelf, round from the last to the first. */
function stepShelf(by) {
  const shelves = state.pages.map((one, index) => index).filter(index => inLibrary(state.pages[index]));
  if (shelves.length < 2) return;
  const at = Math.max(0, shelves.indexOf(state.page));
  goTo(shelves[(at + by + shelves.length) % shelves.length]);
}

/** Moves to the next (+1) or previous (-1) rail destination with wrap-around. */
function goPlace(by) {
  const list = places();
  const at = Math.max(list.findIndex(one => one.on), 0);
  goTo(list[(at + by + list.length) % list.length].at);
}

/**
 * Renders the active console heading with previous/next neighbours on the primary screen of
 * dual-display devices for left/right console switching. Single-screen layouts use bottom tabs.
 */
function drawConsoleHead() {
  const box = $('conhead');
  if (!box) return;
  const shown = !LOWER && document.body.classList.contains('two') && inLibrary(page());
  box.hidden = !shown;
  if (!shown) return;
  const shelves = state.pages.map((one, index) => ({one, index})).filter(({one}) => inLibrary(one));
  const at = shelves.findIndex(({index}) => index === state.page);
  // Round from the last console to the first, as the keys go (stepShelf).
  const before = shelves.length > 1 ? shelves[(at - 1 + shelves.length) % shelves.length] : null;
  const after = shelves.length > 1 ? shelves[(at + 1) % shelves.length] : null;
  const current = page();
  const count = current.rows?.filter(row => row.game && !row.game.missing).length || 0;
  box.innerHTML = `<button type="button" class="cn before"${before ? '' : ' disabled'}><span class="key">←</span><span>${before ? before.one.tab : ''}</span></button>
    <div class="cname"><b>${current.tab}</b><span>${current.sub && current.sub !== current.tab ? current.sub + ' · ' : ''}${count} game${count === 1 ? '' : 's'}</span></div>
    <button type="button" class="cn after"${after ? '' : ' disabled'}><span>${after ? after.one.tab : ''}</span><span class="key">→</span></button>
    <div class="pips">${shelves.map((_, i) => `<i class="${i === at ? 'on' : ''}"></i>`).join('')}</div>`;
  if (before) box.querySelector('.before').onclick = () => goTo(before.index);
  if (after) box.querySelector('.after').onclick = () => goTo(after.index);
}

function drawFoot() {
  drawRail();
  drawConsoleHead();
  const tabs = $('tabs');
  tabs.textContent = '';
  // The foot is the library's: its shelves as words. A page of the rail has none.
  document.body.classList.toggle('nofoot', !inLibrary(page()));
  state.pages.forEach((one, index) => {
    if (!inLibrary(one)) return;
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = one.tab;
    button.className = index === state.page ? 'on' : '';
    button.onclick = () => goTo(index);
    tabs.append(button);
  });
  // The chosen tab in sight once the page is drawn, and again once the type is loaded, which makes
  // the tabs wider. Not at once: here, before the rest of the page is made again, both laid the
  // whole page out a first time (asking whether the type is loaded works out the page's style),
  // which a change of page then paid twice. A page without the foot has nothing to bring into sight.
  if (!inLibrary(page())) return;
  const inSight = () => tabs.querySelector('.on')?.scrollIntoView({inline: 'center', block: 'nearest'});
  requestAnimationFrame(() => {
    inSight();
    document.fonts?.ready.then(inSight);
  });
}

function drawRows() {
  const current = page();
  const list = $('rows');
  list.textContent = '';
  $('main').classList.toggle('shelf', !!current.shelf);
  const chosen = chosenIndex(), draws = isListPage(current) ? listRow : rowElement;
  drawPageHead(current);
  current.rows.forEach((row, index) => {
    const item = draws(row, index, index === chosen);
    // A page that has just come: its rows arrive one after the other, the first dozen or so.
    if (state.arriving) {
      item.classList.add('arrive');
      item.style.animationDelay = Math.min(index, 16) * 16 + 'ms';
    }
    list.append(item);
    if (index === chosen) openSpine(item, row);
  });
  state.arriving = false;
}

/** The mark on another row of the list as it stands: the rows are not made again. */
function moveCursor(index) {
  const rows = $('rows').children;
  const next = rows[index];
  if (!next) return false;
  for (const row of rows) row.classList.toggle('on', row === next);
  openSpine(next, page().rows[index]);
  return true;
}

/**
 * The spine in hand opens: its box's front beside it, as tall as the shelf and as wide as its own
 * shape makes it, the spines after it gliding aside (the desktop's open spine). Drawn where the
 * shelf has the whole display (two displays: the title's words and keys are on the second).
 */
function openSpine(item, row) {
  // .plate is hidden in the current studio-case shelf layout; skip decoding unused covers.
  return;
}

/** Plays an element's arriving again (the card's and the page's fades). */
function fresh(element, name) {
  // Restarting a running animation needs a layout in between; the class is taken off once it has
  // played, so that the usual case (it is not on) adds it without laying out the page first.
  if (element.classList.contains(name)) {
    element.classList.remove(name);
    void element.offsetWidth;
  }
  element.classList.add(name);
  clearTimeout(element._fresh?.[name]);
  (element._fresh ||= {})[name] = setTimeout(() => element.classList.remove(name), 700);
}

function rowElement(row, index, on) {
  const item = document.createElement('li');
  item.className = 'row' + (on ? ' on' : '');
  item.setAttribute('role', 'button');
  const name = document.createElement('span');
  name.className = 'name';
  putText(name, row.title);
  const side = document.createElement('span');
  side.className = 'side' + (row.same ? ' same' : '');
  // Its parts each in their own span, a dot between: a phone on its side stacks them instead.
  (row.side || '').split('\n').forEach((part, at) => {
    if (at > 0) side.append(Object.assign(document.createElement('i'), {className: 'sep', textContent: ' · '}));
    side.append(Object.assign(document.createElement('span'), {textContent: part}));
  });
  // On a shelf: the console's colour at the spine's foot.
  const band = document.createElement('i');
  band.className = 'band';
  if (row.band) band.style.setProperty('--band', row.band);
  item.append(name, side, band);
  // In words on the game's card too (its "Read by" line): a finger never sees a title.
  if (row.read) item.append(readMark(row.read));
  if (row.game) {
    // Uniform per-console generated horizontal game cases (Iteration A: Authentic Studio Cases).
    const key = (row.game.console || 'other').toLowerCase();
    const shortCap = {
      psp: 'PSP', ps2: 'PS2', ps1: 'PS1', ds: 'DS', nds: 'DS', '3ds': '3DS',
      switch: 'SWI', swi: 'SWI', eden: 'SWI', dc: 'DC', dreamcast: 'DC',
      psvita: 'VITA', vita: 'VITA', app: 'APP',
    }[key] || tabName(row.game.console, row.game.system).slice(0, 4).toUpperCase();
    const box = document.createElement('span');
    box.className = 'gen-spine';
    box.dataset.console = key;
    // Its Jiten difficulty at a glance: a line of the badge's colour under the console's mark.
    const jiten = jitenOf(row.game);
    if (jiten && !jiten.none) {
      box.classList.add('jitened');
      box.style.setProperty('--jiten', jitenBand(jiten.difficulty)[1]);
    }
    const capL = document.createElement('span');
    capL.className = 'cap-l';
    capL.textContent = shortCap;
    const body = document.createElement('span');
    body.className = 'spine-body';
    putText(body, row.title);
    box.append(capL, body);
    const id = (row.game.id || '').trim();
    if (row.game.core) {
      // A PC game: the core that plays it at the case's foot, where a console's game has its ID.
      const capR = document.createElement('span');
      capR.className = 'cap-r';
      capR.textContent = row.game.core.toUpperCase();
      box.append(capR);
    } else if (id && id.length <= 12 && !/^(APP|HASH|FILE|CUSTOM)-/i.test(id)) {
      const capR = document.createElement('span');
      capR.className = 'cap-r';
      capR.textContent = id;
      box.append(capR);
    }
    item.classList.add('cased');
    item.append(box);
  }
  if (row.game?.missing) item.classList.add('missing');
  if (row.game && state.playing?.path === row.game.path) item.classList.add('playing');
  item.onclick = () => choose(index, true);
  return item;
}

function drawCard() {
  const current = page();
  const row = current.rows[chosenIndex()];
  // Where this is: the library's shelf of a console, or a page.
  const head = $('tab-text');
  head.textContent = '';
  const where = document.createElement('i');
  where.textContent = current.shelf ? 'Library · ' : 'Furoshiki · ';
  head.append(where, current.shelf ? current.sub : current.head);
  // The line over the title: the disc's or title's ID, where its figures come from, and whether it is in play.
  $('file').textContent = current.shelf
    ? [row?.file, row?.from, row?.game && state.playing?.path === row.game.path ? 'Now playing' : ''].filter(Boolean).join(' · ')
    : '';
  putText($('title'), row?.title || '');
  putText($('sub'), row?.about || '');
  $('sub').classList.toggle('long', !!row?.long);
  $('sub').classList.toggle('need', !!row?.need);
  drawJiten($('jiten'), current.shelf && row?.game ? jitenOf(row.game) : null);
  const figures = $('figures');
  figures.textContent = '';
  for (const [label, value] of row?.figures || []) {
    const term = document.createElement('dt');
    term.textContent = label;
    const definition = document.createElement('dd');
    definition.textContent = value;
    figures.append(term, definition);
  }
  $('value').textContent = current.shelf ? '' : row?.value || '';
  showFar($('far'), current.shelf ? row?.far : -1);
  const bars = $('bars');
  bars.textContent = '';
  const days = row?.bars;
  if (days && days.length) {
    const most = Math.max(...days.map(day => day.chars), 1);
    for (const day of days.slice().reverse()) {
      const bar = document.createElement('i');
      bar.style.height = Math.round(day.chars * 100 / most) + '%';
      bars.append(bar);
    }
  }
  const go = $('go');
  go.hidden = !row?.act;
  go.textContent = row?.go || '';
  const also = $('also');
  also.hidden = !row?.also;
  also.textContent = row?.also || '';
  $('pin').hidden = !row?.pin;
  // Last: the cover is fitted in the room the keys leave it.
  showCover(current.shelf ? row?.cover : '');
  $('cover').classList.toggle('missing', !!row?.game?.missing);
}

/** The card's Jiten line: the badge in its band's colour and the words; "Not on Jiten"; or nothing. */
function drawJiten(box, jiten) {
  box.textContent = '';
  box.hidden = !jiten;
  if (!jiten) return;
  if (jiten.none) {
    box.append(Object.assign(document.createElement('span'), {className: 'jiten-words', textContent: 'Not on Jiten'}));
    return;
  }
  const badge = Object.assign(document.createElement('span'), {className: 'jiten-badge', textContent: jitenBadge(jiten.difficulty)});
  badge.style.setProperty('--jiten', jitenBand(jiten.difficulty)[1]);
  box.append(badge, Object.assign(document.createElement('span'), {className: 'jiten-words', textContent: jitenWords(jiten.words)}));
}

/** How far through a title: a hairline filled to what was read, where the tracker knows its length. */
function showFar(line, share) {
  line.hidden = !(share >= 0);
  line.firstElementChild.style.width = Math.round(Math.max(0, Math.min(1, share || 0)) * 100) + '%';
}

// ---- The stage: the title in hand as a page of its own (the desktop's PaintStage) ----

function setStage(on) {
  const row = page().rows[chosenIndex()];
  state.stage = !!on && !!page().shelf && !!row?.game;
  drawStage();
  if (state.stage) fresh($('stage'), 'fresh-page');
}

function fact(label, value, from) {
  const line = document.createElement('div');
  line.className = 'fact';
  const term = document.createElement('dt');
  term.textContent = label;
  const said = document.createElement('dd');
  if (value instanceof Node) said.append(value); else said.textContent = value;
  line.append(term, said);
  if (from) {
    const whose = document.createElement('span');
    whose.className = 'from';
    whose.textContent = from;
    line.append(whose);
  }
  return line;
}

function drawStage() {
  document.body.classList.toggle('staged', state.stage);
  if (!state.stage) return;
  const current = page();
  const row = current.rows[chosenIndex()];
  const game = row?.game;
  if (!game) { state.stage = false; document.body.classList.remove('staged'); return; }
  const record = recordOf(game), tracked = trackedOf(game);
  $('stage-where').textContent = shownId(game) || '';
  const name = $('stage-name');
  putText(name, row.title);
  name.classList.toggle('latin', !hasJapanese(row.title));
  putText($('stage-own'), row.about || '');
  $('stage-own').classList.toggle('need', !!row.need);
  $('stage-go').textContent = row.go;
  // The second key says what it does for this game ("Game settings"; "Remove from library" for another app's).
  $('stage-settings').textContent = row.also || 'Game settings';
  $('stage-settings').hidden = !row.alsoAct;
  const day = lastDay(game);
  $('stage-last').textContent = game.missing ? '' : day ? 'Last read ' + dayText(day) : 'Not started';
  $('stage-pin').hidden = !row.pin;
  $('stage').classList.toggle('missing', !!game.missing);
  showFar($('stage-far'), shareOf(game));
  $('stage-log').hidden = true;

  const facts = $('stage-facts');
  facts.textContent = '';
  // A console's game says its console; another app's game its app.
  if (game.console === 'app') facts.append(fact('App', game.via || 'Another app'));
  else if (game.engine) facts.append(fact('System', game.system), fact('Core', game.core || game.engine));
  else facts.append(fact('Console', fullName(game.console, game.system)));
  facts.append(fact('Text source', READ_BY[row.read] || READ_BY.unset));
  if (game.state > 0) facts.append(fact('Saved state', stateText(game.state)));
  // Jiten's figures of the title, from its record; the tracker adds what this reader knows of it.
  const known = jitenOf(game);
  const jiten = known?.none ? ['Not on Jiten'] : known ? [jitenBadge(known.difficulty) + '/5', jitenWords(known.words)] : [];
  if (tracked) {
    facts.append(fact('Read', tracked.total > 0
      ? `${number(tracked.read)} of ${counted(tracked.total, 'character')} · ${Math.round(100 * tracked.read / tracked.total)}%`
      : counted(tracked.read, 'character'), 'Study tracker'));
    if (tracked.hours > 0) {
      facts.append(fact('Time', [playTime(tracked.hours * 3.6e6), tracked.speed > 0 ? number(tracked.speed) + '/h' : '',
        tracked.sessions > 0 ? counted(tracked.sessions, 'session') : ''].filter(Boolean).join(' · ')));
    }
    jiten.push(...[!known && tracked.difficulty > 0 ? 'Difficulty ' + tracked.difficulty.toFixed(2) : '', tracked.unique > 0 ? counted(tracked.unique, 'unique word') : '',
      tracked.coverage > 0 ? Math.round(tracked.coverage) + '% known' : ''].filter(Boolean));
  }
  if (jiten.length) facts.append(fact('Jiten', jiten.join(' · ')));
  if (game.chars > 0) {
    const hours = (game.activeMs || 0) / 3.6e6;
    const here = [counted(game.chars, 'character'), playTime(game.activeMs), hours > .05 ? number(Math.round(game.chars / hours)) + '/h' : ''].filter(Boolean).join(' · ');
    facts.append(fact(tracked ? 'This device' : 'Read', here, tracked ? '' : 'This device'));
  }
  const other = state.elsewhere?.[game.id];
  if (other && other.day > (game.last || '')) facts.append(fact('Last played on', `${other.device} · ${dayText(other.day)}`));
  // The guides are the dev line's: they come with the home server's services (host.services).
  if (record?.guide && host.services) facts.append(fact('Guide', record.guide.replace(/-/g, ' ')));
  let reading = {days: [], lines: 0};
  try { reading = JSON.parse(host.reading?.(game.id) || '{}'); } catch (error) { console.error(error); }
  if (reading.days?.length) {
    // What was read of it here on each of its last days, the oldest at the left: bars to scale.
    const most = Math.max(...reading.days.map(one => one.chars), 1);
    const bars = document.createElement('span');
    bars.className = 'days';
    for (const one of reading.days.slice().reverse()) {
      const bar = document.createElement('i');
      bar.style.height = Math.max(6, Math.round(one.chars * 100 / most)) + '%';
      bars.append(bar);
    }
    facts.append(fact('30 days', bars, `Best day ${number(most)}`));
  }
  if (reading.lines > 0) {
    facts.append(fact('Backlog', counted(reading.lines, 'line')));
    $('stage-log').hidden = false;
  }
  // Its people: as the game writes them, and how they are said.
  (record?.people || []).forEach((person, index, all) => {
    const who = document.createElement('span');
    who.className = 'person';
    const said = document.createElement('small');
    said.textContent = person.romaji;
    who.append(person.name, said);
    who.lang = 'ja';
    said.lang = 'en';
    facts.append(fact(index === 0 ? 'Names' : '', who, index === all.length - 1 && record.more > 0 ? `+ ${record.more} more` : ''));
  });

  const art = $('stage-art'), cover = $('stage-cover');
  art.classList.remove('boxed');
  // No cover: a button in its place opens the box art window; a tap on a cover does too.
  $('stage-findart').hidden = !!row.cover || !takesBoxArt(game);
  art.classList.toggle('missing', !row.cover && takesBoxArt(game));
  if (row.cover) {
    cover.onload = () => art.classList.add('boxed');
    cover.onerror = () => art.classList.remove('boxed');
    const source = pictureSource(row.cover);
    if (cover.getAttribute('src') !== source) cover.src = source; else if (cover.complete && cover.naturalWidth) art.classList.add('boxed');
  } else {
    cover.removeAttribute('src');
  }
}

function draw() {
  if (!LOWER) document.body.classList.toggle('rail', !state.inList && !page().shelf);
  drawFoot();
  drawRows();
  drawCard();
  drawStage();
  drawStats();
  window.Neo?.sync?.();
  mirror();
  if (listShown()) document.querySelector('.row.on')?.scrollIntoView({block: 'nearest', inline: 'nearest'});
}

/**
 * False where the list is out of sight: under a Neo shelf, and on Statistics, which hides the
 * page's main part (drawStats). Bringing its row into view would only lay out the page.
 */
function listShown() {
  const body = document.body.classList;
  return !(page().shelf && body.contains('neo-on')) && !body.contains('stats');
}

/**
 * What the second display's own pages need (Lower.page): the game in hand with its shelf's
 * neighbours, the Statistics page's period and goal, or the sections of Settings. Null for the
 * other pages, which keep the card.
 */
function lowerPlace(current, row) {
  if (inLibrary(current) && current.shelf) {
    const shelves = state.pages.map((one, index) => ({tab: one.tab, index, on: index === state.page})).filter(one => inLibrary(state.pages[one.index]));
    const at = shelves.findIndex(one => one.on);
    let reading = {};
    if (row?.game) { try { reading = JSON.parse(host.reading?.(row.game.id) || '{}'); } catch (e) { /* none */ } }
    const record = row?.game ? recordOf(row.game) : null;
    const round = shelves.length > 1;
    return {kind: 'library', before: round ? shelves[(at - 1 + shelves.length) % shelves.length] : null,
      after: round ? shelves[(at + 1) % shelves.length] : null, shelf: current.tab,
      // The game page's button in the controller's hand, marked here too.
      focus: window.Neo?.heroFocus?.() || '',
      title: row?.title || '', own: record?.title && record.title !== row?.title ? record.title : '',
      file: $('file').textContent, figures: row?.figures || [], far: row?.far ?? -1, cover: row?.cover || '',
      last: reading.last || '', days: (reading.days || []).slice(0, 14).reverse().map(one => one.chars),
      go: row?.go || '', also: row?.also || '', backlog: (reading.lines || 0) > 0};
  }
  if (current.view === 'stats') {
    const at = state.statsAt;
    return {kind: 'stats', range: at.range, periods: PERIODS, goal: at.open === 'goal' ? at.kind : '',
      digits: at.open === 'goal' ? at.digits : [], wheel: at.wheel, step: at.open === 'goal' ? GOALS[at.kind][0] : 0,
      goals: Object.fromEntries(Object.keys(GOALS).map(kind => [kind, goalOf(kind)]))};
  }
  // The Consoles page is one of the settings' groups: the same sections, Cores marked.
  if (current.key === 'settings' || current.key === 'consoles') {
    const open = current.key === 'consoles' ? 'cores' : state.settingsGroup || '';
    const groups = SETTING_GROUPS.map(group => {
      const row = open ? null : current.rows.find(one => one.id === 'group:' + group.key);
      return {key: group.key, title: group.title, side: row ? (row.value || row.side || '') : '', on: open === group.key};
    });
    return {kind: 'settings', groups, open};
  }
  return null;
}

/** What the second display's page shows: the row in hand, its keys, the shelves and pages. */
function mirror() {
  if (LOWER || !host.lower || !host.twoScreens?.()) return;
  const current = page();
  const row = current.rows[chosenIndex()];
  const theme = state.themes[state.theme] || {};
  host.lower(JSON.stringify({
    size: textSizeIndex(), still: !!host.reducedMotion?.(),
    background: backgroundShown(),
    theme: Object.fromEntries(['ground', 'raised', 'ink', 'muted', 'accent', 'rule'].map(key => [key, theme[key]])),
    head: current.shelf ? current.sub : current.head, shelf: !!current.shelf,
    file: $('file').textContent, title: row?.title || '', sub: row?.about || '', long: !!row?.long, need: !!row?.need, value: current.shelf ? '' : row?.value || '',
    figures: row?.figures || [], go: row?.act ? row.go || '' : '', also: row?.also || '', cover: current.shelf ? row?.cover || '' : '',
    tabs: state.pages.map(one => one.tab), shelves: state.pages.map(one => !!one.shelf), page: state.page, steps: !!row?.step,
    at: chosenIndex(), count: current.rows.length, far: current.shelf ? row?.far ?? -1 : -1,
    // A page of settings: its rows too, each a key for a finger on the second display.
    rows: current.shelf ? null : current.rows.map(one => ({title: one.title || '', value: one.value || ''})),
    place: lowerPlace(current, row), find: state.games.length + state.missing.length > 0,
  }));
}

function rebuild() {
  makePages();
  if (!LOWER) $('find-game').hidden = !(state.games.length + state.missing.length);
  draw();
  tick();
}

// ---- Going about ----

/** Back from a title's settings to the title, on its page if it was open there (alsoAct). */
function backToTitle() {
  const to = state.backTo;
  state.backTo = null;
  if (!to) return false;
  goTo(to.page);
  const at = page().rows.findIndex(row => row.id === to.id);
  if (at >= 0) choose(at, false);
  if (to.hero) window.Neo?.openTitle?.(to.id);
  else if (to.stage) setStage(true);
  return true;
}

/** Back from a core's settings to the Cores screen that opened them. */
function backToCores() {
  if (!state.fromCores) return false;
  state.fromCores = false;
  goTo(state.pages.findIndex(one => one.key === 'settings'));
  host.open('cores');
  return true;
}

function goTo(index) {
  const before = state.page;
  state.stage = false;
  // The controller works the page shown at once: the places change with L and R (or a tap on the
  // rail), never with up and down, as on the desktop.
  setInList(true);
  state.page = (index + state.pages.length) % state.pages.length;
  if (page()?.key !== 'consoles') {
    state.backTo = null;
    state.fromCores = false;
  }
  if (state.page !== before) {
    state.pane = 'groups';
    // Another page: what was open on the settings is shut.
    if (state.settingsGroup || state.nest) {
      state.settingsGroup = null;
      state.nest = null;
      makePages();
    }
  }
  if (page().shelf) state.lastShelf = page().key;
  if (state.page !== before) window.Neo?.onPageChange?.();
  state.arriving = state.page !== before;
  document.documentElement.style.setProperty('--dir', index >= before ? '1' : '-1');
  draw();
  if (listShown()) $('list').scrollTop = 0;
  if (listShown()) document.querySelector('.row.on')?.scrollIntoView({block: 'nearest'});
  if (state.page !== before) fresh($('main'), 'fresh-page');
}

/**
 * A row chosen. On a shelf a finger's first tap takes a game in hand and the second opens it; on
 * any other page one tap does what the row does. A controller goes along the rows and presses A.
 */
function choose(index, tapped) {
  const current = page();
  const row = current.rows[index];
  if (!row) return;
  if (tapped && !current.shelf) {
    state.chosen[current.key] = row.id;
    state.foundRow = null;
    state.pane = 'rows';
    moveCursor(index);
    if (!row.idle) (row.open || row.act)?.call(row);
    return;
  }
  if (tapped && index === chosenIndex() && state.chosen[current.key] === row.id) {
    // The spine in hand tapped again: its stage.
    (row.open || row.act)?.();
    return;
  }
  if (!current.shelf) { setInList(true); state.foundRow = null; }
  const moved = state.chosen[current.key] !== row.id && index !== chosenIndex();
  document.documentElement.style.setProperty('--dir', index >= chosenIndex() ? '1' : '-1');
  state.chosen[current.key] = row.id;
  if (row.game) state.lastGame = row.game;
  if (!moveCursor(index)) drawRows();
  drawCard();
  drawStage();
  mirror();
  if (moved) fresh($('card'), 'fresh-card');
  document.querySelector('.row.on')?.scrollIntoView({block: 'nearest', inline: 'nearest', behavior: 'smooth'});
}

function say(text) {
  const box = $('say');
  box.textContent = text;
  box.classList.add('on');
  clearTimeout(say.timer);
  say.timer = setTimeout(() => box.classList.remove('on'), 3000);
}

function swipes() {
  let start = null;
  const area = $('main');
  area.addEventListener('pointerdown', event => { start = [event.clientX, event.clientY]; });
  area.addEventListener('pointerup', event => {
    if (!start) return;
    const across = event.clientX - start[0], down = event.clientY - start[1];
    start = null;
    if (page().shelf || page().groups || page().line) return; // a shelf's spines scroll sideways themselves; a group of settings stays
    if (Math.abs(across) <= 70 || Math.abs(down) >= 50) return;
    // Along the rail's places: a page that is not on it (a core's settings) is never swiped to.
    const all = places(), next = all[all.findIndex(one => one.on) + (across < 0 ? 1 : -1)];
    if (next) goTo(next.at);
  });
}

const Front = {
  coresChanged() { state.picking?.refreshCores?.(); },
  /** A line from the app, said along the foot. */
  said(text) { say(text); },
  /** What a source has for this GPU (HomeActivity.findDrivers), newest first; `list` is null where it could not be asked. */
  driverReleases(source, list, problem) {
    const from = state.driverSource;
    if (from?.id !== source || state.picking) return;
    if (!list) { say("Couldn't find drivers: " + problem); return; }
    if (!list.length) { say(`${from.name} has no drivers for this GPU`); return; }
    const {console: key, game} = state.driverFor;
    pick(from.name, list.map(one => one.name), 0, at => {
      say(`Downloading ${list[at].name}…`);
      host.fetchDriver(list[at].id, key, game);
    }, '', {acts: true});
  },
  /** A driver was chosen for `game` ("" for the console `key`). It is used by the Vulkan renderer only, which is offered where another is set. */
  driverInstalled(name, key, game) {
    Front.reload();
    say('GPU driver: ' + name);
    let vulkan = true;
    try { vulkan = JSON.parse(host.gpuDrivers(key, game)).vulkan; } catch (error) { console.error(error); }
    if (vulkan || state.picking) return;
    ask('Switch to the Vulkan renderer?', 'GPU drivers only work with Vulkan.', 'Switch', () => {
      host.setSetting('picture.renderer', 'vulkan', key, game);
      Front.reload();
    });
  },
  /** How much of the page's foot the keyboard covers, in the screen's pixels (0: it is away). */
  keyboard(pixels) {
    document.documentElement.style.setProperty('--keyboard', (pixels / devicePixelRatio).toFixed(1) + 'px');
    if (pixels) document.activeElement?.scrollIntoView({block: 'nearest'});
  },
  /** Reads everything the page shows again; `games` is the game list where it was just read. */
  reload(games) {
    try {
      state.gamesText = games || host.games();
      state.games = JSON.parse(state.gamesText);
      for (const game of state.games) if (game.console === 'app' && /gamenative/i.test(game.path + ' ' + (game.via || ''))) game.system = 'GameNative';
      // A PC engine's games are listed under their engine (a scan before this listed them as PC).
      for (const game of state.games) if (ENGINES[game.console]) { game.system = ENGINES[game.console]; game.engine = ENGINES[game.console]; game.core = CORES[game.console]; }
      state.missing = JSON.parse(host.missing?.() || '[]');
      for (const game of state.missing) {
        // Listed under what the library's own games of its console are.
        const like = state.games.find(one => one.console === game.console);
        if (ENGINES[game.console]) { game.system = game.engine = ENGINES[game.console]; game.core = CORES[game.console]; }
        else if (like) { game.system = like.system; game.short = like.short; }
      }
      state.stats = JSON.parse(host.stats());
      if (!Object.keys(state.titles).length) state.titles = JSON.parse(host.titles?.() || '{}');
      state.tracker = JSON.parse(host.tracker?.() || 'null');
      state.elsewhere = JSON.parse(host.elsewhere?.() || 'null');
      state.playing = JSON.parse(host.playing?.() || 'null');
    } catch (error) {
      console.error(error);
    }
    try { state.bios = JSON.parse(host.bios?.() || '{}'); } catch (error) { state.bios = {}; }
    // The setup's games step, open while a scan's news comes: its note says a missing BIOS at once.
    if (state.picking && state.setupNote) $('pick-note').textContent = state.setupNote();
    readStatus();
    setTimeout(runSetup, 600);
    rebuild();
    Front.opened();
  },
  /**
   * Refreshes the UI after a console scan pass only when the serialized game list actually
   * changed, avoiding unnecessary re-renders and menu jitter during background scans.
   */
  listed() {
    let text = '';
    try { text = host.games(); } catch (e) { /* as it was */ }
    if (text === state.gamesText) return;
    Front.reload(text);
  },
  /** A title just added (Add a title): on its shelf, in hand. */
  added(path) {
    Front.reload();
    const game = state.games.find(one => one.path === path);
    if (!game) return;
    const at = state.pages.findIndex(one => one.key === 'console:' + game.system);
    if (at < 0) return;
    state.chosen[state.pages[at].key] = game.path;
    goTo(at);
    say(shelfName(game) + ' added');
  },
  /**
   * What the game's menu asked for (HomeScreen.openFromGame): Settings, or the game's own settings
   * (the Consoles page for it). Back from there goes back to the game (back(), host.backToGame).
   */
  opened() {
    let asked = null;
    try { asked = JSON.parse(host.opening?.() || 'null'); } catch (e) { /* nothing asked */ }
    if (!asked) return;
    closePick();
    state.stage = false;
    state.fromGame = true;
    state.settingsGroup = null;
    if (asked.what === 'core') {
      state.fromGame = false;
      if (openCoreOptions(asked.console)) return;
    }
    // The rail and the Popup page of the native screens.
    if (asked.what === 'library' || asked.what === 'statistics') {
      state.fromGame = false;
      goTo(asked.what === 'statistics' ? state.pages.findIndex(one => one.key === 'statistics') : places()[0].at);
      return;
    }
    if (asked.what === 'popup-editor') {
      goTo(state.pages.findIndex(one => one.key === 'settings'));
      state.fromPopup = true;
      window.PopupEditor?.show();
      return;
    }
    if (asked.what === 'game' && asked.game) {
      const game = state.games.find(one => one.console === asked.console && one.id === asked.game);
      setScope({console: asked.console, game: asked.game, name: game ? shelfName(game) : asked.game, tag: 'Game', ...coreOf(asked.console)});
      goTo(state.pages.findIndex(one => one.key === 'consoles'));
    } else {
      goTo(state.pages.findIndex(one => one.key === 'settings'));
    }
  },
  /** The Home key with the page in front: the shelf, at the game in play or at its first. */
  home() {
    state.fromGame = false;
    state.fromCores = false;
    closePick();
    state.stage = false;
    const game = state.playing && state.games.find(one => one.path === state.playing.path);
    if (game) {
      const at = state.pages.findIndex(one => one.key === 'console:' + game.system);
      state.chosen[state.pages[at]?.key] = game.path;
      goTo(Math.max(at, 0));
    } else if (!page().shelf) {
      // No game in play: the shelf that was looked at last.
      goTo(Math.max(state.pages.findIndex(one => one.key === state.lastShelf), 0));
    }
  },
  /**
   * Android's Back: a list or box open over the page shuts first, then the page goes up one
   * level (a game's page to its shelf, a group of settings to Settings, a page to the library).
   * False from the top level: only there does Back leave the app (HomeActivity).
   */
  back() {
    if (state.typing) { state.typing.leave(); return true; }
    if (state.picking && window.sidePage?.()) { closePick(); return true; }
    if (window.sidePage?.()) { sidePage().key('Escape'); return true; }
    if (window.HistoryScreen?.open) { HistoryScreen.key('Escape'); return true; }
    if (window.MapScreen?.open) { MapScreen.key('Backspace'); return true; }
    if (window.BoxArt?.isOpen) { BoxArt.key('Escape'); return true; }
    if (state.picking) { closePick(); return true; }
    if (state.stage) { setStage(false); return true; }
    if (window.Neo?.back?.()) return true;
    if (closeNest()) return true;
    if (page().key === 'settings' && state.settingsGroup) { closeSettingsGroup(); return true; }
    if (page().key === 'consoles' && state.consoleGroup) { closeConsoleGroup(); return true; }
    if (page().key === 'consoles' && backToTitle()) return true;
    if (page().key === 'consoles' && backToCores()) return true;
    // Opened from a game's menu: Back goes back to the game, where it is still in play.
    if (state.fromGame) {
      state.fromGame = false;
      if (host.backToGame?.()) return true;
    }
    if (page().hidden) { goTo(state.pages.findIndex(one => one.key === 'settings')); return true; }
    if (!page().shelf) {
      const to = Math.max(state.pages.findIndex(one => one.key === state.lastShelf), 0);
      if (to === state.page) return false;
      goTo(to);
      return true;
    }
    return false;
  },
  /** Marks the automatic post-permission scan as user-initiated so its result toast is shown. */
  granted() { state.scanAsked = true; },
  /** Add game's folder was chosen and added: `{folder, fresh}` (fresh: not a game folder before). */
  found(info) {
    const before = new Set((state.games || []).filter(game => game.path && game.path.startsWith(info.folder)).map(game => game.path));
    state.found = {...info, before};
    setTimeout(showFound, 400);
  },
  /** Updates the scan progress banner ("PSP · 2 of 9"), or clears it when finished. */
  scanning(text) {
    const was = !!$('scan').textContent;
    $('scan').textContent = text ? 'Scanning · ' + text : '';
    // When a scan finishes, update the empty-library state and show a summary toast if the scan
    // was manually triggered (or triggered right after granting file access).
    if (was && !text) {
      setTimeout(() => {
        let games = [];
        try { games = JSON.parse(host.games()); } catch (e) { /* as it was */ }
        const none = games.length === 0;
        if (none && state.scanAsked) say('No games found. Add the folder your games are in.');
        else if (state.scanAsked) say(games.length === 1 ? '1 game in the library' : games.length + ' games in the library');
        state.scanAsked = false;
        if (none !== !!state.scanFoundNone) { state.scanFoundNone = none; rebuild(); }
        // Add game's folder, still being looked at: shown again with what the scan found.
        if (state.found && !$('pick').hidden && $('pick-title').textContent === 'Games found') {
          Front.reload();
          setTimeout(showFound, 300);
        } else if (!LOWER && !state.picking && host.coresOffer) {
          // If setup was skipped earlier and a later scan found games needing cores, offer them once.
          const done = setupDone();
          const setupFinished = Array.isArray(done) && !setupSteps().some(s => !done.includes(s));
          if (setupFinished) {
            let offer = {};
            try { offer = JSON.parse(host.coresOffer() || '{}'); } catch (e) { /* ignore */ }
            const needed = Array.isArray(offer.needed) ? offer.needed : [];
            const key = needed.map(c => c.id).sort().join(',');
            if (needed.length && offer.totalBytes > 0 && key !== state.offeredMissingCores) {
              state.offeredMissingCores = key;
              const size = Math.max(1, Math.round(offer.totalBytes / (1 << 20)));
              const what = needed.length === 1 ? needed[0].system : needed.length + ' cores';
              pick('Cores needed for your games', ['Get ' + what + ' · ' + size + ' MB', 'Choose cores…', 'Not now'], 0, at => {
                if (at === 0 && host.installCores) host.installCores(needed.map(c => c.id).join(','));
                else if (at === 1 && host.open) host.open('cores');
              }, needed.map(c => c.system).filter(Boolean).join(', '), {cancel: false});
            }
          }
        }
      }, 700);
    }
  },
  /** What a finger did on the second display's page. */
  remote(what) {
    const [kind, value] = String(what).split(':');
    const index = chosenIndex();
    if (kind === 'home') { Front.home(); return; }
    if (window.Neo?.remote?.(kind, value)) return;
    if (kind === 'go') page().rows[index]?.act?.();
    else if (kind === 'also') page().rows[index]?.alsoAct?.();
    else if (kind === 'add') addGame();
    else if (kind === 'find') findTitle();
    else if (kind === 'askalso') {
      // A long press on the title in hand (the second display): its second key, asked first.
      const row = page().rows[index];
      if (row?.alsoAct) ask(row.title, '', row.also, () => row.alsoAct());
    }
    else if (kind === 'tab') goTo(Number(value));
    else if (kind === 'pick') {
      // A row tapped on the second display: in hand, and done if it was in hand already.
      const to = Number(value);
      if (!page().shelf) choose(to, true);
      else if (to === index) (page().rows[to]?.open || page().rows[to]?.act)?.();
      else choose(to, false);
    }
    else if (kind === 'row') choose(Math.max(0, Math.min(page().rows.length - 1, index + Number(value))), false);
    else if (kind === 'step') page().rows[index]?.step?.(Number(value));
    // The second display's own pages (Lower.page).
    else if (kind === 'backlog') host.openLog?.(page().rows[index]?.game?.id || '');
    else if (kind === 'range') { state.statsAt.open = ''; setRange(Number(value)); }
    else if (kind === 'goal') { setInList(true); state.statsAt.focus = value === 'daily' ? 2 : 1; openGoal(value); }
    else if (kind === 'wheel') { const [wheel, by] = value.split('/').map(Number); turnWheel(wheel, by); }
    else if (kind === 'keep') closeGoal(true);
    else if (kind === 'cancel') closeGoal(false);
    else if (kind === 'section') {
      const at = state.pages.findIndex(one => one.key === 'settings');
      if (state.page !== at) goTo(at);
      // The groups again, this one in hand, before a screen of its own opens on the second display:
      // the first display keeps no group that was open before.
      state.settingsGroup = null;
      state.nest = null;
      state.chosen.settings = 'group:' + value;
      setInList(true);
      rebuild();
      const first = page().rows.find(one => one.id === 'group:' + value);
      if (first?.act) first.act();
      else { const group = SETTING_GROUPS.find(one => one.key === value); if (group) openSettingsGroup(value, null); }
    }
    else if (kind === 'find') findSetting();
  },
  key(name, byFinger) {
    // A number being typed has the keys.
    if (state.typing) {
      if (name === 'Enter' || name === 'Play') state.typing.keep();
      else if (name === 'Escape') state.typing.leave();
      return;
    }
    // A controller is in the hand: its hints (L, R, the buttons' letters) are shown from here on.
    if (!byFinger && !document.body.classList.contains('pad')) { document.body.classList.add('pad'); if (page().key === 'settings') makeSettingsAgain(); }
    // A list over the controller map (its combos) or a page with a preview comes first, then the page itself.
    if (state.picking && (window.MapScreen?.open || window.sidePage?.())) {
      pickKey(name);
      return;
    }
    if (window.sidePage?.()) {
      sidePage().key(name);
      return;
    }
    if (window.HistoryScreen?.open) {
      HistoryScreen.key(name);
      return;
    }
    if (window.MapScreen?.open) {
      MapScreen.key(name);
      return;
    }
    if (window.BoxArt?.key(name)) return;
    if (window.Neo?.key?.(name)) return;
    if (state.picking) {
      pickKey(name);
      return;
    }
    const current = page();
    const index = chosenIndex();
    if (name === 'TabLeft' || name === 'TabRight') {
      // L2 and R2: another console, in every layout; on a title's page, another title.
      const by = name === 'TabLeft' ? -1 : 1;
      if (state.stage) {
        const next = index + by;
        if (next >= 0 && next < current.rows.length) choose(next, false);
      } else if (inLibrary(current)) stepShelf(by);
      return;
    }
    if (name === 'Play') {
      // Start on a controller: the title in hand at once, from its shelf or its stage.
      current.rows[index]?.act?.();
      return;
    }
    if (state.stage) {
      // The stage's keys, as the desktop's: A plays, left and right another title, up or B the shelf, down the Log.
      const row = current.rows[index];
      if (name === 'Enter') row?.act?.();
      else if (name === 'Other') row?.alsoAct?.();
      else if (name === 'Art') openArtOf(row);
      else if (name === 'ArrowLeft' || name === 'ArrowRight') {
        const next = index + (name === 'ArrowLeft' ? -1 : 1);
        if (next >= 0 && next < current.rows.length) choose(next, false);
      } else if (name === 'ArrowUp' || name === 'Escape') setStage(false);
      else if (name === 'ArrowDown' && !$('stage-log').hidden) host.openLog?.(row.game.id);
      else if (name === 'PageUp' || name === 'PageDown') goPlace(railStep(name));
      return;
    }
    if (current.view === 'stats' && statsKey(name)) return;
    // The page shown always has the keys (the rail is changed with L and R).
    if (!current.shelf && !state.inList) setInList(true);
    if (current.key === 'consoles' && state.consoleGroup && name === 'Escape') {
      // B in a group of a console's settings: back to the console's page.
      closeConsoleGroup();
      return;
    }
    if (current.key === 'consoles' && name === 'Escape' && backToTitle()) return;
    if (current.key === 'consoles' && name === 'Escape' && backToCores()) return;
    if (name === 'Escape' && closeNest()) return;
    if (current.groups && splitKey(name, current)) return;
    if (current.key === 'settings' && state.settingsGroup && name === 'Escape') {
      // B in a group of settings: back to the groups.
      closeSettingsGroup();
      return;
    }
    if (!current.shelf && name === 'Escape') {
      // B on a page: the way back, as B on the rail was.
      if (host.homeScreen?.() === 'on') Front.home();
      else Front.back();
      return;
    }
    const step = current.rows[index]?.step;
    if (step && (name === 'ArrowLeft' || name === 'ArrowRight')) {
      if (!current.rows[index].idle) step.call(current.rows[index], name === 'ArrowLeft' ? -1 : 1);
      return;
    }
    if (current.shelf && (name === 'ArrowUp' || name === 'ArrowDown')) {
      // Option A editorial list: up and down move through titles, left and right switch console tabs.
      const next = index + (name === 'ArrowUp' ? -1 : 1);
      if (next >= 0 && next < current.rows.length) choose(next, false);
    } else if (current.shelf && (name === 'ArrowLeft' || name === 'ArrowRight')) {
      // Along the shelves only: the other places are the rail's (L and R).
      stepShelf(name === 'ArrowLeft' ? -1 : 1);
    } else if (name === 'ArrowUp' || name === 'ArrowDown') {
      const next = index + (name === 'ArrowUp' ? -1 : 1);
      if (next >= 0 && next < current.rows.length) choose(next, false);
    } else if (name === 'PageUp' || name === 'PageDown') {
      goPlace(railStep(name));
    } else if (name === 'Enter') {
      const row = current.rows[index];
      if (!row?.idle) (row?.open || row?.act)?.call(row);
    } else if (name === 'Other') {
      current.rows[index]?.alsoAct?.();
    } else if (name === 'Escape' && !current.shelf && host.homeScreen?.() === 'on') {
      // A console's way back: from any page to the shelf.
      Front.home();
    }
  },
};
window.Front = Front;

if (!LOWER) {
  addEventListener('keydown', event => Front.key(event.key));
  // A controller the device has or that is plugged in: its hints from the start.
  try { if (host.hasController?.()) document.body.classList.add('pad'); } catch (e) { /* none */ }
  addEventListener('resize', () => {
    const before = twoColumns();
    fit();
    tick();
    // Turned to the other shape: the group shown stays, beside the others or as a page of its own.
    if (twoColumns() !== before) {
      if (before) { if (page().key === 'settings') state.settingsGroup = state.splitGroup; }
      else { state.splitGroup = state.groupHeld = state.settingsGroup || state.splitGroup; state.settingsGroup = null; }
      rebuild();
    } else mirror();
  });
  $('page-back').onclick = () => Front.back();
}
if (!LOWER) {
  const inHand = () => page().rows[chosenIndex()];
  $('stage-back').onclick = () => setStage(false);
  $('stage-go').onclick = () => inHand()?.act?.();
  $('stage-settings').onclick = () => inHand()?.alsoAct?.();
  $('stage-pin').onclick = () => inHand()?.pin?.();
  $('stage-art').onclick = () => openArtOf(inHand());
  $('stage-log').onclick = () => host.openLog?.(inHand()?.game?.id || '');
  $('stage-before').onclick = () => Front.key('ArrowLeft', true);
  $('stage-after').onclick = () => Front.key('ArrowRight', true);
  $('pin').onclick = () => page().rows[chosenIndex()]?.pin?.();
  $('go').onclick = () => page().rows[chosenIndex()]?.act?.();
  $('also').onclick = () => page().rows[chosenIndex()]?.alsoAct?.();
  // One display: "+ Add game" at the end of the tabs (two displays have it on the second).
  $('add-game').hidden = false;
  $('add-game').onclick = () => addGame();
  $('find-game').onclick = findTitle;
}
$('pick').onclick = event => { if (event.target === $('pick') && !window.MapScreen?.leave()) closePick(); };

// ---- The second display's page: shown what the first tells it, its keys told back ----

const Lower = {
  /** What the first display's page shows, and whether it is in front: with anything else there
   *  (another app, a game that leaves this display alone) this is the clock and the device's keys. */
  tell(json, away) {
    if (json) Lower.show(json);
    document.body.classList.toggle('away', !!away);
    Lower.status();
  },
  status() {
    // The second display's page beside the shelf (a Presentation) has no device figures to give.
    if (!host.status) return;
    let status = null;
    try { status = JSON.parse(host.status()); } catch (error) { console.error(error); }
    if (!status) return;
    $('status').textContent = $('away-status').textContent = statusWords(status);
    $('away-volume').textContent = percent(status.volume);
    $('away-brightness').textContent = percent(status.brightness);
    $('away-dim').hidden = !status.dim;
  },
  show(json) {
    const shown = JSON.parse(json);
    if (window.lowerStill !== shown.still) { window.lowerStill = shown.still; applyMotion(); }
    if (shown.size !== undefined && shown.size !== window.lowerTextSize) {
      window.lowerTextSize = shown.size;
      fit();
    }
    // Another title or row on the first display: this card comes in from the side it lies on.
    const moved = Lower.was && (Lower.was.title !== shown.title || Lower.was.page !== shown.page);
    if (moved) {
      document.documentElement.style.setProperty('--dir', shown.page !== Lower.was.page || shown.at >= Lower.was.at ? '1' : '-1');
      fresh($('card'), 'fresh-card');
    }
    Lower.was = {title: shown.title, page: shown.page, at: shown.at};
    const root = document.documentElement.style;
    for (const [key, value] of Object.entries(shown.theme || {})) if (value) root.setProperty('--' + key, value);
    const look = (shown.background || 'off') + (shown.theme?.ground || '');
    if (look !== Lower.look) {
      Lower.look = look;
      Tea.show(shown.background || 'off', () => true);
    }
    $('main').classList.toggle('shelf', shown.shelf);
    const head = $('tab-text');
    head.textContent = '';
    const where = document.createElement('i');
    where.textContent = shown.shelf ? 'Library · ' : 'Furoshiki · ';
    head.append(where, shown.head);
    $('file').textContent = shown.file;
    putText($('title'), shown.title);
    putText($('sub'), shown.sub);
    $('sub').classList.toggle('long', !!shown.long);
    $('sub').classList.toggle('need', !!shown.need);
    $('value').textContent = '';
    $('card-text').dataset.value = shown.value || '';
    const figures = $('figures');
    figures.textContent = '';
    for (const [label, value] of shown.figures) {
      const term = document.createElement('dt');
      term.textContent = label;
      const definition = document.createElement('dd');
      definition.textContent = value;
      figures.append(term, definition);
    }
    showFar($('far'), shown.far ?? -1);
    const go = $('go');
    go.hidden = !shown.go;
    go.textContent = shown.go;
    const also = $('also');
    also.hidden = !shown.also;
    also.textContent = shown.also;
    // Before and after, for a finger: along the shelf, or a setting's value down and up.
    // Only a setting's value down and up: a title is chosen on the first display (or its tabs here).
    $('before').hidden = $('after').hidden = !shown.steps;
    $('before').dataset.what = shown.steps ? 'step:-1' : 'row:-1';
    $('after').dataset.what = shown.steps ? 'step:1' : 'row:1';
    showCover(shown.cover);
    // A page of settings: every row a key (a tap takes it in hand, another does it).
    const list = $('rows');
    const scrolled = list.scrollTop;
    list.textContent = '';
    document.body.classList.toggle('listed', !!shown.rows);
    (shown.rows || []).forEach((row, index) => {
      const item = document.createElement('li');
      item.className = 'lrow' + (index === shown.at ? ' on' : '');
      const name = document.createElement('span');
      name.textContent = row.title;
      const value = document.createElement('b');
      value.textContent = row.value;
      item.append(name, value);
      item.onclick = () => host.remote('pick:' + index);
      list.append(item);
    });
    list.scrollTop = scrolled;
    list.querySelector('.on')?.scrollIntoView({block: 'nearest'});
    const tabs = $('tabs');
    tabs.textContent = '';
    shown.tabs.forEach((label, index) => {
      if (index > 0 && shown.shelves && !shown.shelves[index] && shown.shelves[index - 1]) tabs.append(Object.assign(document.createElement('i'), {className: 'sep'}));
      const button = document.createElement('button');
      button.type = 'button';
      button.textContent = label;
      button.className = index === shown.page ? 'on' : '';
      button.onclick = () => host.remote('tab:' + index);
      tabs.append(button);
    });
    tabs.querySelector('.on')?.scrollIntoView({block: 'nearest'});
    // "+ Add game" asks which way first (a folder, another app's game, a scan): always offered.
    $('add-game').hidden = false;
    $('find-game').hidden = !shown.find;
    // Removing a title is kept behind a long press on it, not a key beside Continue.
    Lower.removeBehindPress = shown.shelf && /remove/i.test(shown.also || '');
    if (Lower.removeBehindPress) also.hidden = true;
    Lower.page(shown.place);
  },
  /**
   * Renders dedicated touch layouts on the secondary display: selected game card (cover, last
   * line, and action buttons), Statistics period selector and goal tumbler wheels, or Settings
   * section grid. Other pages use the mirrored card layout above.
   */
  page(place) {
    const box = $('lowpage');
    document.body.classList.toggle('lowpage', !!place);
    box.hidden = !place;
    if (!place) return;
    const esc = text => String(text ?? '').replace(/[&<>"]/g, c => ({'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;'})[c]);
    const head = `<header class="lhead"><span>${place.kind === 'library' ? esc(place.file) : place.kind === 'stats' ? 'Statistics' : 'Settings'}</span><span class="lclock">${esc($('clock').textContent)}</span></header>`;
    if (place.kind === 'library') {
      const most = Math.max(1, ...place.days);
      const days = place.days.length ? `<div class="ldays"><span>${place.days.length} ${place.days.length === 1 ? 'day' : 'days'}</span>${place.days.map(n => `<i class="${n <= 0 ? '' : n >= most ? 'hot' : 'on'}"></i>`).join('')}</div>` : '';
      box.innerHTML = `${head}
        <div class="lgame">
          ${place.cover ? `<img class="lcover" src="${esc(pictureSource(place.cover))}" alt="">` : ''}
          <div class="ltext">
            <h1>${esc(place.title)}</h1>${place.own ? `<div class="lown">${esc(place.own)}</div>` : ''}
            <dl class="lfig">${place.figures.map(([label, value]) => `<div><dt>${esc(label)}</dt><dd>${esc(value)}</dd></div>`).join('')}</dl>
            ${place.far >= 0 ? `<div class="lfar"><i style="width:${Math.round(place.far * 100)}%"></i></div>` : ''}
            ${place.last ? `<div class="llast"><span>Last line</span><p lang="ja">${esc(place.last)}</p></div>` : ''}
            ${days}
          </div>
        </div>
        <div class="lkeys">
          ${place.go ? `<button type="button" class="lgo${place.focus === 'go' ? ' focus' : ''}" data-r="go">${esc(place.go)}</button>` : ''}
          ${place.backlog ? `<button type="button"${place.focus === 'backlog' ? ' class="focus"' : ''} data-r="backlog">Backlog</button>` : ''}
          ${place.also ? `<button type="button"${place.focus === 'also' ? ' class="focus"' : ''} data-r="also">${esc(place.also)}</button>` : ''}
        </div>
        <nav class="lshelves">
          <button type="button" data-r="${place.before ? 'tab:' + place.before.index : ''}"${place.before ? '' : ' disabled'}>‹ ${esc(place.before?.tab || '')}</button>
          <b>${esc(place.shelf)}</b>
          <button type="button" data-r="${place.after ? 'tab:' + place.after.index : ''}"${place.after ? '' : ' disabled'}>${esc(place.after?.tab || '')} ›</button>
          <button type="button" class="ladd" data-r="add">+ Add game</button>
        </nav>`;
    } else if (place.kind === 'stats') {
      const kinds = [['daily', 'Daily'], ['weekly', 'Weekly'], ['monthly', 'Monthly'], ['yearly', 'Yearly']];
      let wheels = '';
      if (place.goal) {
        const zeros = String(place.step).length - 1, count = place.digits.length + zeros;
        place.digits.forEach((digit, i) => {
          if (i > 0 && (count - i) % 3 === 0) wheels += '<span class="lsep">,</span>';
          wheels += `<span class="lw${i === place.wheel ? ' on' : ''}"><button type="button" data-r="wheel:${i}/1">${(digit + 1) % 10}</button><b data-r="wheel:${i}/0">${digit}</b><button type="button" data-r="wheel:${i}/-1">${(digit + 9) % 10}</button></span>`;
        });
        for (let i = 0; i < zeros; i++) {
          if ((zeros - i) % 3 === 0) wheels += '<span class="lsep">,</span>';
          wheels += '<span class="lw fixed"><b>0</b></span>';
        }
      }
      box.innerHTML = `${head}
        <div class="lcap">Period</div>
        <div class="lgrid">${place.periods.map((name, i) => `<button type="button" class="${i === place.range ? 'on' : ''}" data-r="range:${i}">${esc(name)}</button>`).join('')}</div>
        <div class="lcap">Goal</div>
        <div class="lgrid">${kinds.map(([kind, name]) => `<button type="button" class="${place.goal === kind ? 'on' : ''}" data-r="goal:${kind}">${name}<small>${place.goals[kind] > 0 ? number(place.goals[kind]) : 'Off'}</small></button>`).join('')}</div>
        ${place.goal ? `<div class="lwheels">${wheels}</div>
        <div class="lkeys"><button type="button" class="lgo" data-r="keep">Save</button><button type="button" data-r="cancel">Cancel</button></div>` : ''}`;
    } else if (place.kind === 'settings') {
      box.innerHTML = `${head}
        <div class="lsections">${place.groups.map(group => `<button type="button" class="${group.on ? 'on' : ''}" data-r="section:${group.key}"><b>${esc(group.title)}</b><span>${esc(group.side)}</span></button>`).join('')}</div>
        <div class="lkeys"><button type="button" data-r="find">Search settings</button></div>`;
    }
    for (const key of box.querySelectorAll('[data-r]')) {
      const what = key.dataset.r;
      if (what && !what.endsWith('/0')) key.onclick = () => host.remote(what);
    }
  },
};
window.Lower = Lower;

if (LOWER) {
  fit();
  addEventListener('resize', fit);
  // On the second, as the first display's clock turns, so that both change together.
  (function onTheSecond() {
    tick();
    setTimeout(onTheSecond, 1000 - Date.now() % 1000 + 5);
  })();
  setInterval(Lower.status, 15000);
  $('away-home').onclick = () => host.home();
  for (const key of document.querySelectorAll('#away [data-dial]')) {
    key.onclick = () => {
      host[key.dataset.dial](Number(key.dataset.by));
      Lower.status();
    };
  }
  if (!window.FuroshikiHost) Lower.tell(null, location.hash.includes('away'));
  $('go').onclick = () => host.remote('go');
  $('also').onclick = () => host.remote('also');
  $('add-game').onclick = () => host.remote('add');
  $('find-game').onclick = () => host.remote('find');
  let pressed = 0;
  $('card').addEventListener('pointerdown', () => { pressed = setTimeout(() => { if (Lower.removeBehindPress) host.remote('askalso'); }, 650); });
  for (const end of ['pointerup', 'pointercancel', 'pointerleave']) $('card').addEventListener(end, () => clearTimeout(pressed));
  for (const id of ['before', 'after']) $(id).onclick = () => host.remote($(id).dataset.what);
  // In a plain browser: something to look at.
  if (!window.FuroshikiHost) {
    Lower.show(JSON.stringify({theme: {}, head: 'PSP', shelf: true, file: 'ULJM05887', title: 'STEINS;GATE', sub: '', value: '',
      figures: [['Characters', '184,220'], ['Play time', '7h 03m'], ['Last read', '2026/11/01'], ['Read by', 'Game script']], go: 'Continue', also: 'Game settings', cover: 'covers/steins-gate.psp.jpg', far: .2,
      tabs: ['PSP', 'PS2', 'Statistics', 'Consoles', 'Settings'], page: 0, steps: false, at: 0, count: 3,
      // "#lower,library", "#lower,stats", "#lower,settings": that page of the second display.
      place: location.hash.includes('library') ? {kind: 'library', before: {tab: 'All games', index: 0}, after: {tab: 'PS2', index: 2}, shelf: 'PSP',
        title: 'STEINS;GATE', own: '', file: 'ULJM05887', figures: [['Characters', '184,220'], ['Play time', '15h 21m'], ['Last read', '2026/11/10'], ['Read by', 'Game script']],
        far: .31, cover: 'covers/steins-gate.psp.jpg', last: '今日の天気は晴れ、ところにより一時雨。', days: [0, 0, 1200, 3000, 0, 900, 0, 0, 4000, 2500, 3100, 0, 5200, 6100],
        go: 'Continue', also: 'Game settings', backlog: true}
        : location.hash.includes('stats') ? {kind: 'stats', range: 2, periods: ['Week', 'Month', 'Year', 'All time'], goal: 'daily', digits: [0, 9, 0], wheel: 1, step: 100,
          goals: {daily: 9000, weekly: 0, monthly: 0, yearly: 3000000}}
        : location.hash.includes('settings') ? {kind: 'settings', open: 'popup', groups: ['Library', 'Dictionaries', 'Game scripts', 'Cores', 'Saves', 'OCR', 'Popup', 'Anki', 'Controls', 'Display', 'Statistics', 'Integrations', 'About']
          .map((title, i) => ({key: title === 'Popup' ? 'popup' : 'g' + i, title, side: ['68 games', '46 · 40 on', 'Game script', '8', '', '', 'Kon · 80%', 'AnkiDroid', 'Thor', 'Two screens', '', '', '0.7.39'][i], on: title === 'Popup'}))}
        : null}));
  }
} else {
loadThemes();
// In a plain browser "#look,page" shows that theme and page, for pictures of them.
const [look, startPage] = window.FuroshikiHost ? [] : location.hash.slice(1).split(',');
if (state.themes[look]) state.theme = look;
applyTheme();
document.fonts?.load('20px Machine');
document.fonts?.load('700 20px Text');
swipes();
Front.reload();
if (startPage) goTo(Number(startPage));
// In a plain browser "#look,page,stage" shows the title in hand as its page; "group:library" a
// group of the Settings page, "addgame" and "addapp" the two lists of Add game, "gamesettings"
// the settings of the game in hand.
if (!window.FuroshikiHost && location.hash.includes('stage')) setStage(true);
// "keys=Enter+ArrowRight" presses those keys once the page is drawn (pictures of a state a key leads to).
if (!window.FuroshikiHost) (location.hash.match(/keys=([\w+]+)/)?.[1] || '').split('+').filter(Boolean).forEach(name => Front.key(name));
if (!window.FuroshikiHost) {
  const group = /group:(\w+)/.exec(location.hash);
  if (group) openSettingsGroup(group[1]);
  if (location.hash.includes('addgame')) addGame();
  if (location.hash.includes('addapp')) addTitle();
  if (location.hash.includes('gamesettings')) page().rows[chosenIndex()]?.alsoAct?.();
  // "search:the" shows Search settings with that typed.
  const search = /search:(\w+)/.exec(location.hash);
  if (search) { findSetting(); const field = document.querySelector('#pick-rows input'); field.value = search[1]; field.oninput(); }
  if (location.hash.includes('nest:')) { state.nest = /nest:(\w+)/.exec(location.hash)[1]; makeSettingsAgain(); }
}
// The clock turns on the second, not somewhere within it.
(function onTheSecond() {
  tick();
  if (new Date().getSeconds() % 20 === 0) readStatus();
  setTimeout(onTheSecond, 1000 - Date.now() % 1000 + 5);
})();
}
