// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The CRT filter's page (Settings, Display, CRT filter): a picture drawn live through the games' own
// shader over most of the window, the settings beside it. The rows come from the table the native
// side has (shared/reader/core/crt.cpp); every change is kept at once. Loaded after front.js, whose
// host, state and helpers it uses.

'use strict';

(() => {
  const crt = {open: false, table: [], values: {}, rows: [], at: 0, adjust: false, menus: false, dragging: false, shots: false, nsfw: false, loading: false, failed: false};
  const SCREEN = 'screen';
  let canvas = null, gl = null, at = null, plain = null, asked = 0, failed = false;

  const param = key => crt.table.find(one => one.key === key);
  const screen = () => Math.round(crt.values[SCREEN] || 0);
  const parse = text => Object.fromEntries(String(text || '').split(';').map(one => one.split('=')).filter(one => one.length === 2)
    .map(one => [one[0], Number(one[1])]));

  // ---- The rows ----

  function rowsNow() {
    const shown = crt.table.filter(one => one.screens.includes(screen()));
    const rows = shown.filter(one => !one.adjust).map(one => ({key: one.key, title: one.name, param: one}));
    const shots = crt.shots ? [{key: 'another', title: 'New screenshot'}, {key: 'nsfw', title: 'Allow NSFW', box: true}] : [];
    if (screen() === 0) return [...rows, ...shots];
    rows.push({key: 'menus', title: 'Show in menus'}, {key: 'adjust', title: 'Adjust'});
    if (crt.adjust) rows.push(...shown.filter(one => one.adjust).map(one => ({key: one.key, title: one.name, param: one, inside: true})));
    if (crt.table.some(one => one.key !== SCREEN && Math.abs(crt.values[one.key] - one.first) > .0005)) {
      rows.push({key: 'reset', title: 'Reset to defaults'});
    }
    return [...rows, ...shots];
  }

  const said = row => row.key === 'menus' ? (crt.menus ? 'On' : 'Off')
    : row.key === 'adjust' ? (crt.adjust ? '▴' : '▾')
    : row.key === 'another' ? (crt.loading ? 'Loading…' : crt.failed ? "Couldn't load" : '')
      : !row.param ? ''
        : row.param.kind === 'choice' ? row.param.choices[Math.round(crt.values[row.key] - row.param.low)]
          : row.param.kind === 'toggle' ? (crt.values[row.key] >= .5 ? 'On' : 'Off')
            : row.param.low < 0 ? (crt.values[row.key] > .0005 ? '+' : '') + Math.round(crt.values[row.key] * 100)
              : Math.round(crt.values[row.key] * 100) + '%';

  function set(key, value, keep = true) {
    crt.values = parse(host.setCrt(`${key}=${value.toFixed(3)}`, keep));
    draw();
  }

  function setMenus(on) {
    crt.menus = on;
    host.setCrtInMenus(on);
    draw();
  }

  function setNsfw(on) {
    crt.nsfw = on;
    // A screenshot that is no longer allowed goes at once, and a safe one is looked for.
    if (host.setCrtNsfw(on)) { keepPicture(null); host.crtPicture(); }
    draw();
  }

  function another() {
    if (crt.loading) return;
    crt.loading = true;
    crt.failed = false;
    host.crtAnother();
    draw();
  }

  function slide(row, share, keep) {
    const one = row.param, steps = Math.round((one.high - one.low) / one.step);
    set(row.key, one.low + Math.round(Math.max(0, Math.min(1, share)) * steps) * one.step, keep);
  }

  /** Left and right on the row in hand. */
  function step(by) {
    const row = crt.rows[crt.at];
    if (row.key === 'menus') setMenus(!crt.menus);
    else if (row.key === 'nsfw') setNsfw(!crt.nsfw);
    else if (row.key === 'another') another();
    else if (row.key === 'adjust') { crt.adjust = by > 0; draw(); }
    else if (!row.param) return;
    else if (row.param.kind === 'slider') {
      const one = row.param, on = (Math.round((crt.values[row.key] - one.low) / one.step) + by) * one.step + one.low;
      set(row.key, Math.max(one.low, Math.min(one.high, on)));
    } else {
      const count = Math.round(row.param.high - row.param.low) + 1;
      set(row.key, row.param.low + (Math.round(crt.values[row.key] - row.param.low) + by + count) % count);
    }
  }

  /** A, or a tap on the row. */
  function take() {
    const row = crt.rows[crt.at];
    if (row.key === 'menus') setMenus(!crt.menus);
    else if (row.key === 'nsfw') setNsfw(!crt.nsfw);
    else if (row.key === 'another') another();
    else if (row.key === 'adjust') { crt.adjust = !crt.adjust; draw(); }
    else if (row.key === 'reset') {
      crt.values = parse(host.setCrt(crt.table.filter(one => one.key !== SCREEN).map(one => `${one.key}=${one.first.toFixed(3)}`).join(';'), true));
      draw();
    } else if (row.param.kind === 'choice') {
      pick(row.title, row.param.choices, Math.round(crt.values[row.key] - row.param.low), one => set(row.key, row.param.low + one));
    } else if (row.param.kind === 'toggle') set(row.key, crt.values[row.key] >= .5 ? 0 : 1);
  }

  function draw() {
    const held = crt.rows[crt.at]?.key;
    crt.rows = rowsNow();
    const still = crt.rows.findIndex(row => row.key === held);
    crt.at = still >= 0 ? still : Math.min(crt.at, crt.rows.length - 1);
    const list = $('crt-rows');
    // The rows are made once and changed in place, so that a finger on a slider keeps it.
    if (list.children.length !== crt.rows.length || [...list.children].some((item, i) => item.dataset.key !== crt.rows[i].key)) {
      list.textContent = '';
      crt.rows.forEach((row, i) => list.append(made(row, i)));
    }
    crt.rows.forEach((row, i) => {
      const item = list.children[i];
      item.classList.toggle('on', i === crt.at);
      item.querySelector('.crt-value').textContent = said(row);
      if (row.box) item.setAttribute('aria-checked', crt.nsfw);
      const one = row.param;
      if (one?.kind === 'slider') item.querySelector('.crt-line i').style.width = (crt.values[row.key] - one.low) / (one.high - one.low) * 100 + '%';
    });
    list.children[crt.at]?.scrollIntoView({block: 'nearest'});
    picture();
  }

  function made(row, i) {
    const item = document.createElement('li');
    item.dataset.key = row.key;
    item.classList.toggle('inside', !!row.inside);
    item.setAttribute('role', row.box ? 'checkbox' : 'button');
    const name = document.createElement('span'), value = document.createElement('span');
    name.className = 'crt-name';
    name.textContent = row.title;
    value.className = row.box ? 'crt-value crt-box' : 'crt-value';
    item.append(name, value);
    if (row.param?.kind !== 'slider') {
      item.onclick = () => { crt.at = i; draw(); take(); };
      return item;
    }
    const line = document.createElement('span');
    line.className = 'crt-line';
    line.append(document.createElement('i'));
    item.append(line);
    const follow = (event, keep) => {
      const box = line.getBoundingClientRect();
      slide(row, (event.clientX - box.left) / box.width, keep);
    };
    line.onpointerdown = event => { crt.at = i; crt.dragging = true; line.setPointerCapture(event.pointerId); follow(event, false); };
    line.onpointermove = event => { if (crt.dragging) follow(event, false); };
    line.onpointerup = event => { crt.dragging = false; follow(event, true); };
    line.onpointercancel = () => { crt.dragging = false; set(row.key, crt.values[row.key]); };
    item.onclick = event => { if (!line.contains(event.target)) { crt.at = i; draw(); } };
    return item;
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

  function keepPicture(address, lines, square) {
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
      gl.uniform4fv(at, new Float32Array(host.crtPack(shown.width, shown.height, width, height, shown.lines).split(',').map(Number)));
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
    crt.values = parse(host.crtValues());
    crt.menus = !!host.crtInMenus();
    crt.shots = !!host.crtScreenshots?.();
    crt.nsfw = !!host.crtNsfw?.();
    crt.failed = false;
    crt.adjust = false;
    crt.at = 0;
    crt.rows = [];
    crt.open = true;
    $('crt').hidden = false;
    document.fonts.load('700 27px Text', '今日').catch(() => {}).then(() => {
      if (!crt.open) return;
      if (!gl && !prepare()) { failed = true; close(); say("Couldn't open the CRT filter"); return; }
      draw();
      place();
      host.crtPicture?.();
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
    /** What the settings row says: the kind of screen. */
    name() {
      try {
        if (!crt.table.length) crt.table = JSON.parse(host.crtTable?.() || '[]');
        return param(SCREEN)?.choices[Math.round(parse(host.crtValues()).screen || 0)] || '';
      } catch (e) { return ''; }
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
