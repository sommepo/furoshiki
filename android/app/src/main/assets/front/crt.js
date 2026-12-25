// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The CRT filter's page (Settings, Display, CRT filter): a picture drawn live through the games' own
// shader over most of the window, the settings beside it. The rows come from the table the native
// side has (shared/reader/core/crt.cpp); every change is kept at once. Loaded after front.js and
// side.js, whose helpers it uses.

'use strict';

(() => {
  const crt = {open: false, table: [], targets: [], target: 0, own: false, values: {}, rows: [], at: 0, adjust: false, menus: false, shots: false, nsfw: false, loading: false, failed: false};
  const SCREEN = 'screen';
  let canvas = null, gl = null, at = null, plain = null, asked = 0, failed = false;

  const param = key => crt.table.find(one => one.key === key);
  const screen = () => Math.round(crt.values[SCREEN] || 0);
  const parse = text => Object.fromEntries(String(text || '').split(';').map(one => one.split('=')).filter(one => one.length === 2)
    .map(one => [one[0], Number(one[1])]));

  const join = values => Object.entries(values).map(([key, value]) => `${key}=${value.toFixed(3)}`).join(';');
  const target = () => crt.targets[crt.target] || {name: 'All consoles', console: '', game: ''};

  /** The values of the console or game in hand, read again. */
  function read() {
    const {console, game} = target();
    crt.values = parse(host.crtValues(console, game));
    crt.own = host.crtOwn(console, game);
  }

  // ---- The rows ----

  function rowsNow() {
    const shown = crt.table.filter(one => one.screens.includes(screen()));
    const rows = shown.filter(one => !one.adjust).map(one => ({key: one.key, title: one.name, param: one}));
    const all = !target().console;
    rows.unshift({key: 'scope', title: 'Settings for'});
    const changed = all ? crt.table.some(one => one.key !== SCREEN && Math.abs(crt.values[one.key] - one.first) > .0005) : crt.own;
    const reset = changed ? [{key: 'reset', title: all ? 'Reset to defaults' : target().game ? "Use the console's settings" : "Use all consoles' settings"}] : [];
    const shots = crt.shots ? [{key: 'another', title: 'New screenshot'}, {key: 'nsfw', title: 'Allow NSFW', box: true}] : [];
    if (screen() === 0) return [...rows, ...(all ? [] : reset), ...shots];
    if (all) rows.push({key: 'menus', title: 'Show in menus'});
    rows.push({key: 'adjust', title: 'Adjust'});
    if (crt.adjust) rows.push(...shown.filter(one => one.adjust).map(one => ({key: one.key, title: one.name, param: one, inside: true})));
    return [...rows, ...reset, ...shots];
  }

  const said = row => row.key === 'scope' ? target().name
    : row.key === 'another' ? (crt.loading ? 'Loading…' : crt.failed ? "Couldn't load" : '')
      : !row.param ? ''
        : row.param.kind === 'choice' ? row.param.choices[Math.round(crt.values[row.key] - row.param.low)]
          : '';

  /** A number as a person reads it: a percentage, or either side of nothing with its sign. */
  const numberOn = (one, value) => ({value: tidy(value * 100), low: tidy(one.low * 100), high: tidy(one.high * 100), step: tidy(one.step * 100),
    said: shown => one.low < 0 ? (shown > 0 ? '+' : '') + Math.round(shown) : Math.round(shown) + '%'});
  const kindOf = row => row.box || row.key === 'menus' || row.param?.kind === 'toggle' ? 'box' : row.param?.kind === 'slider' ? 'number'
    : row.key === 'adjust' ? 'nest' : row.key === 'scope' || row.param?.kind === 'choice' ? 'list' : undefined;

  function set(key, value, keep = true) {
    crt.values[key] = value;
    if (keep) store(join(crt.values));
    draw();
  }

  /** Kept on the layer in hand; an empty text takes the layer's own values out. */
  function store(text) {
    if (!host.setCrt(target().console, target().game, text)) say("Couldn't save the CRT filter");
    read();
  }

  function aim(at) {
    crt.target = at;
    crt.loading = crt.failed = false;
    read();
    draw();
    host.crtPicture(target().console);
  }

  function setMenus(on) {
    crt.menus = on;
    host.setCrtInMenus(on);
    draw();
  }

  function setNsfw(on) {
    crt.nsfw = on;
    // A screenshot that is no longer allowed goes at once, and a safe one is looked for.
    if (host.setCrtNsfw(on)) { keepPicture(null); host.crtPicture(target().console); }
    draw();
  }

  function another() {
    if (crt.loading) return;
    crt.loading = true;
    crt.failed = false;
    host.crtAnother(target().console);
    draw();
  }

  /** Left and right on the row in hand. */
  function step(by) {
    const row = crt.rows[crt.at];
    if (row.key === 'scope') aim((crt.target + by + crt.targets.length) % crt.targets.length);
    else if (row.key === 'menus') setMenus(!crt.menus);
    else if (row.key === 'nsfw') setNsfw(!crt.nsfw);
    else if (row.key === 'another') another();
    else if (row.key === 'adjust') { crt.adjust = by > 0; draw(); }
    else if (!row.param) return;
    else if (row.param.kind === 'slider') {
      const number = numberOn(row.param, crt.values[row.key]);
      set(row.key, numberStep(number, number.value, by > 0) / 100);
    } else {
      const count = Math.round(row.param.high - row.param.low) + 1;
      set(row.key, row.param.low + (Math.round(crt.values[row.key] - row.param.low) + by + count) % count);
    }
  }

  /** A, or a tap on the row. */
  function take() {
    const row = crt.rows[crt.at];
    if (row.param?.kind === 'slider') { $('crt-rows').children[crt.at]?.querySelector('.stepper-value')?.click(); return; }
    if (row.key === 'scope') pick(row.title, crt.targets.map(one => one.name), crt.target, aim);
    else if (row.key === 'menus') setMenus(!crt.menus);
    else if (row.key === 'nsfw') setNsfw(!crt.nsfw);
    else if (row.key === 'another') another();
    else if (row.key === 'adjust') { crt.adjust = !crt.adjust; draw(); }
    else if (row.key === 'reset') {
      // For all consoles, how the screen draws and not which one it is; else what is the layer's own.
      store(target().console ? '' : join({...Object.fromEntries(crt.table.map(one => [one.key, one.first])), screen: crt.values.screen}));
      draw();
    } else if (row.param.kind === 'choice') {
      pick(row.title, row.param.choices, Math.round(crt.values[row.key] - row.param.low), one => set(row.key, row.param.low + one), '', {first: Math.round(row.param.first - row.param.low)});
    } else if (row.param.kind === 'toggle') set(row.key, crt.values[row.key] >= .5 ? 0 : 1);
  }

  const show = sideRows($('crt-rows'), {
    take(at) { crt.at = at; draw(); take(); },
    number(at, value, keep) { crt.at = at; set(crt.rows[at].key, value / 100, keep); },
  });

  function draw() {
    const held = crt.rows[crt.at]?.key;
    crt.rows = rowsNow();
    crt.at = heldRow(crt.rows, held, crt.at);
    show(crt.rows.map(row => {
      const one = row.param;
      return {key: row.key, title: row.title, inside: row.inside, value: said(row), kind: kindOf(row), open: crt.adjust,
        on: row.box ? crt.nsfw : row.key === 'menus' ? crt.menus : crt.values[row.key] >= .5,
        number: one?.kind === 'slider' ? numberOn(one, crt.values[row.key]) : undefined};
    }), crt.at);
    picture();
  }

  // ---- The picture ----

  /** A television's colour bars, until a picture is here, as the desktop's page draws them. */
  function bars() {
    const out = document.createElement('canvas'), pen = out.getContext('2d');
    out.width = 640;
    out.height = 480;
    pen.fillStyle = '#101010';
    pen.fillRect(0, 0, 640, 480);
    for (const [colours, top, height] of [
      [['#bfbfbf', '#bfbf00', '#00bfbf', '#00bf00', '#bf00bf', '#bf0000', '#0000bf'], 0, 320],
      [['#0000bf', '#101010', '#bf00bf', '#101010', '#00bfbf', '#101010', '#bfbfbf'], 320, 40],
      [['#00214c', '#ebebeb', '#32006a', '#101010', '#101010', '#101010'], 360, 120]]) {
      colours.forEach((colour, i) => {
        const left = Math.floor(i * 640 / colours.length);
        pen.fillStyle = colour;
        pen.fillRect(left, top, Math.floor((i + 1) * 640 / colours.length) - left, height);
      });
    }
    return out;
  }

  /** The picture in hand: what is drawn, its size, its console's lines and its shape on the screen. */
  const none = () => ({image: bars(), width: 640, height: 480, lines: 480, aspect: 4 / 3});
  let shown = none();

  function upload() {
    if (gl) gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGB, gl.RGB, gl.UNSIGNED_BYTE, shown.image);
  }

  function keepPicture(address, lines, square, console = target().console) {
    if (console !== target().console) return; // another console was chosen meanwhile
    if (!address) { shown = none(); upload(); place(); return; }
    const image = new Image();
    image.onload = () => {
      const shape = image.naturalWidth / image.naturalHeight;
      // A home console's pixels are not square: its picture is a television's.
      shown = {image, width: image.naturalWidth, height: image.naturalHeight, lines, aspect: square || shape > 1.6 ? shape : 4 / 3};
      upload();
      place();
      crt.loading = false;
      if (crt.open) draw();
    };
    image.src = address;
  }

  function prepare() {
    canvas = $('crt-picture');
    gl = canvas.getContext('webgl', {antialias: false, alpha: false});
    if (!gl) return false;
    const part = (kind, text) => {
      const one = gl.createShader(kind);
      gl.shaderSource(one, text);
      gl.compileShader(one);
      if (!gl.getShaderParameter(one, gl.COMPILE_STATUS)) console.error('CRT filter: ' + gl.getShaderInfoLog(one));
      return one;
    };
    const program = gl.createProgram();
    gl.attachShader(program, part(gl.VERTEX_SHADER, 'attribute vec2 p; varying vec2 v; void main() { v = vec2(p.x, 1.0 - p.y); gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }'));
    gl.attachShader(program, part(gl.FRAGMENT_SHADER, 'precision highp float;\nprecision highp int;\n#define CRT_QUALITY 0\nuniform vec4 u[8];\nuniform sampler2D t;\nvarying vec2 v;\n' +
      '#define CRT_U(i) u[i]\n#define CRT_TEX(uv) texture2D(t, uv)\n' + host.crtShader().split('\n//----\n')[0] + '\nuniform float plain;\nvoid main() { gl_FragColor = vec4(plain > 0.5 ? texture2D(t, v).rgb : ReaderCrt(v), 1.0); }\n'));
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) return false;
    gl.useProgram(program);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]), gl.STATIC_DRAW);
    const corner = gl.getAttribLocation(program, 'p');
    gl.enableVertexAttribArray(corner);
    gl.vertexAttribPointer(corner, 2, gl.FLOAT, false, 0, 0);
    gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
    for (const [name, value] of [[gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE], [gl.TEXTURE_MIN_FILTER, gl.LINEAR], [gl.TEXTURE_MAG_FILTER, gl.LINEAR]]) {
      gl.texParameteri(gl.TEXTURE_2D, name, value);
    }
    at = gl.getUniformLocation(program, 'u[0]');
    plain = gl.getUniformLocation(program, 'plain');
    upload();
    canvas.addEventListener('webglcontextlost', event => { event.preventDefault(); gl = null; });
    canvas.addEventListener('webglcontextrestored', () => { if (prepare()) picture(); });
    return true;
  }

  /** The picture on its next frame; again and again only while something in it moves (Signal). */
  function picture() {
    if (asked || !gl || !crt.open) return;
    asked = requestAnimationFrame(() => {
      asked = 0;
      if (!gl || !crt.open) return;
      const box = canvas.getBoundingClientRect(), ratio = devicePixelRatio || 1;
      const width = Math.max(1, Math.round(box.width * ratio)), height = Math.max(1, Math.round(box.height * ratio));
      if (canvas.width !== width || canvas.height !== height) { canvas.width = width; canvas.height = height; }
      gl.viewport(0, 0, width, height);
      gl.uniform4fv(at, new Float32Array(host.crtPack(join(crt.values), shown.width, shown.height, width, height, shown.lines).split(',').map(Number)));
      gl.uniform1f(plain, screen() === 0 ? 1 : 0);
      gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
      if (screen() !== 0 && crt.values.signal >= .5 && param('signal')?.screens.includes(screen())) setTimeout(picture, 1000 / 30);
    });
  }

  /** The picture as large as its place allows, and the app told where it stands. */
  function place() {
    if (!crt.open) return;
    const room = $('crt-view').getBoundingClientRect(), width = Math.min(room.width, room.height * shown.aspect);
    const view = $('crt-picture');
    view.style.width = Math.floor(width) + 'px';
    view.style.height = Math.floor(width / shown.aspect) + 'px';
    const box = view.getBoundingClientRect(), ratio = devicePixelRatio || 1;
    host.crtClear(box.left * ratio, box.top * ratio, box.right * ratio, box.bottom * ratio);
    picture();
  }

  // ---- Opening, keys ----

  function open() {
    if (failed) { say("Couldn't open the CRT filter"); return; }
    try { crt.table = JSON.parse(host.crtTable?.() || '[]'); } catch (e) { crt.table = []; }
    if (!crt.table.length) { say("Couldn't open the CRT filter"); return; }
    try {
      const all = JSON.parse(host.crtTargets());
      crt.targets = all.targets;
      crt.target = all.at;
    } catch (e) { crt.targets = []; crt.target = 0; }
    read();
    crt.menus = !!host.crtInMenus();
    crt.shots = !!host.crtScreenshots?.();
    crt.nsfw = !!host.crtNsfw?.();
    crt.failed = false;
    crt.adjust = false;
    crt.at = 1;
    crt.rows = [];
    crt.open = true;
    $('crt').hidden = false;
    document.fonts.load('700 27px Text', '今日').catch(() => {}).then(() => {
      if (!crt.open) return;
      if (!gl && !prepare()) { failed = true; close(); say("Couldn't open the CRT filter"); return; }
      draw();
      place();
      host.crtPicture?.(target().console);
    });
    draw();
    fresh($('crt'), 'fresh-page');
  }

  function close() {
    crt.open = false;
    $('crt').hidden = true;
    host.crtClear(0, 0, 0, 0);
    rebuild();
  }

  addEventListener('resize', () => requestAnimationFrame(place));
  $('crt-back').onclick = close;

  window.CrtScreen = {
    get open() { return crt.open; },
    show: open,
    picture: keepPicture,
    noPicture() { crt.loading = false; crt.failed = true; if (crt.open) draw(); },
    /** What the settings row says: the kind of screen, or how many consoles have one. */
    name() {
      try { return host.crtSummary?.() || ''; } catch (e) { return ''; }
    },
    key(name) {
      if (name === 'Escape' || name === 'Backspace') close();
      else if (name === 'ArrowUp' || name === 'ArrowDown') {
        crt.at = Math.max(0, Math.min(crt.rows.length - 1, crt.at + (name === 'ArrowUp' ? -1 : 1)));
        draw();
      } else if (name === 'ArrowLeft' || name === 'ArrowRight') step(name === 'ArrowLeft' ? -1 : 1);
      else if (name === 'Enter') take();
    },
  };
})();
