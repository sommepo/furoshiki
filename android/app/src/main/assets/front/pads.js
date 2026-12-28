// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The controllers of the mapping screen and the setup, drawn from shared/controllers/pads.bin with
// WebGL: clean lines over one light and one shadow tone, drifting a little, turned to the chosen
// button. shared/controllers/pad_model.cpp draws the same file by the same rules for the desktop;
// a rule changed here is changed there too. The marks on the buttons are painted over the picture.

'use strict';

const Pads = (() => {
  const W = 184, H = 120, STEP = .06, DISTANCE = 16.5, HALF_VIEW = .2309, LAMP = [-.435, .6023, .6692];
  const SHAPE = 400 / 260;   // a pad fits in a picture of this shape
  const WIDEST = 1000;       // points across; a larger picture is stretched
  const PLAIN = new Set(['body', 'cross', 'stick', 'lid', 'hinge']);
  let models = null; // by name: how to read each, then the model itself

  // ---- The file ----

  /** The controller [wanted], or null. Each is read when it is first shown: all at once would hold a weak phone. */
  function read(wanted) {
    if (!models) index();
    if (typeof models[wanted] === 'function') models[wanted] = models[wanted]();
    return models[wanted] || null;
  }
  function index() {
    models = {};
    let file;
    try { file = Uint8Array.from(atob(host.assetData('pads.bin')), c => c.charCodeAt(0)).buffer; } catch (error) { console.error(error); return; }
    const data = new DataView(file);
    let at = 12;
    const name = () => { let text = ''; for (let i = 0; i < 12; i++) { const c = data.getUint8(at + i); if (c) text += String.fromCharCode(c); } at += 12; return text; };
    for (let left = data.getUint32(8, true); left > 0; left--) {
      const id = name(), [parts, points, corners, bytes] = [0, 4, 8, 12].map(k => data.getUint32(at + k, true)), start = at + 16;
      at = start + bytes;
      models[id] = () => { at = start; return one(parts, points, corners); };
    }
    function one(parts, points, corners) {
      const model = {parts: [], corners};
      for (let p = 0; p < parts; p++) {
        const part = {name: name(), kind: data.getUint32(at, true), first: data.getUint32(at + 4, true), count: data.getUint32(at + 8, true), group: p + 1};
        const box = [0, 1, 2, 3, 4, 5].map(k => data.getInt16(at + 12 + k * 2, true) / 3000);
        part.lo = box.slice(0, 3); part.hi = box.slice(3);
        model.parts.push(part);
        at += 24;
      }
      const cross = model.parts.find(part => part.name === 'cross');
      if (cross) for (const part of model.parts) if (['up', 'down', 'left', 'right'].includes(part.name)) part.group = cross.group;
      const places = new Int16Array(file.slice(at, at += points * 6)), faces = new Int8Array(file.slice(at, at += points * 3));
      const order = new Uint16Array(file.slice(at, at += corners * 2));
      const slope = new Int8Array(file.slice(at, at += W * H * 2)), height = new Int8Array(file.slice(at, at += W * H));
      model.rise = new Uint8Array(file.slice(at, at += W * H * 4));
      model.map = new Uint8Array(W * H * 4);
      for (let i = 0; i < W * H; i++) {
        model.map[i * 4] = slope[i * 2] + 128; model.map[i * 4 + 1] = slope[i * 2 + 1] + 128; model.map[i * 4 + 2] = height[i] + 128; model.map[i * 4 + 3] = 255;
      }
      // Each part has points of its own: place, normal, place in its box, 1 over the box's half, and part, kind and group.
      const rows = [], index = new Uint16Array(corners);
      model.parts.forEach((part, p) => {
        const own = new Map(), half = part.lo.map((low, k) => Math.max(.01, (part.hi[k] - low) / 2));
        for (let c = part.first; c < part.first + part.count; c++) {
          const v = order[c];
          if (!own.has(v)) {
            own.set(v, rows.length / 15);
            const place = [0, 1, 2].map(k => places[v * 3 + k] / 3000);
            rows.push(...place, ...[0, 1, 2].map(k => faces[v * 3 + k] / 127), ...place.map((x, k) => (x - (part.lo[k] + part.hi[k]) / 2) / half[k]),
              ...half.map(x => 1 / x), p + 1, part.kind, part.group);
          }
          index[c] = own.get(v);
        }
      });
      model.points = new Float32Array(rows);
      model.index = index;
      model.lean = model.parts.some(part => part.name === 'lid') ? .3 : .8;
      return model;
    }
  }

  // ---- How it is held ----

  /** Round x, then y, then z: the rows of the turn. */
  function turned(x, y, z) {
    const a = Math.cos(x), b = Math.sin(x), c = Math.cos(y), d = Math.sin(y), e = Math.cos(z), f = Math.sin(z);
    return [[c * e, -c * f, d], [a * f + b * e * d, a * e - b * f * d, -b * c], [b * f - a * e * d, b * e + a * f * d, a * c]];
  }
  const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  const on = (r, v) => r.map(row => dot(row, v));
  const back = (r, v) => [0, 1, 2].map(k => r[0][k] * v[0] + r[1][k] * v[1] + r[2][k] * v[2]);

  function heldAt(pose) {
    const t = pose.t, go = pose.still ? 0 : 1;
    const r = turned(pose.lean + go * .045 * Math.sin(t * .9 + 1), pose.yaw + go * .07 * Math.sin(t * .7), go * .018 * Math.sin(t * .8 + 2));
    return {r, lift: go * .12 * Math.sin(t * 1.25) - (pose.lean - .1) * .75,
      // The lamp stays where it is while the pad drifts, and follows it to a chosen button.
      lamp: back(r, on(turned(pose.lean - .1, pose.yaw + .16, 0), LAMP))};
  }

  // ---- The picture ----

  const POINT = `attribute vec3 place, normal, inside, narrow; attribute vec3 what;
uniform mat3 turn; uniform vec3 view; varying vec3 p, n, q, half1; varying vec3 w;
void main() {
  vec3 s = turn * place; p = place; n = normal; q = inside; half1 = narrow; w = what;
  float far = ${DISTANCE.toFixed(1)} - s.z;
  // Depths from 8 to 24, so that the depth across a large triangle is right between its corners too.
  gl_Position = vec4(s.x * view.x, (s.y + view.z) * view.y, 2. * far - 24., far);
}`;
  // Which part each point is of, how light it is there (one hard edge between two tones), its group.
  const FACE = slopes => `${slopes ? '#extension GL_OES_standard_derivatives : enable\n' : ''}precision highp float;
uniform vec3 lamp; uniform sampler2D map, shade; varying vec3 p, n, q, half1; varying vec3 w;
float edge(float v, float middle, float least) {
  float soft = ${slopes ? 'clamp(max(abs(dFdx(v)), abs(dFdy(v))) * .8, least, .05)' : 'max(least, .01)'};
  return smoothstep(middle - soft, middle + soft, v);
}
void main() {
  vec3 m = normalize(n); float light = dot(m, lamp), dark = -1.;
  if (w.y > 2.5 && w.y < 3.5) light = dot(normalize(q * q * q * half1), lamp);
  else if (w.y > 1.5 && w.y < 2.5) { if (m.z > .35) light = lamp.z; }
  else if (w.y > .5) {
    float front = w.y > 3.5 ? 1. : max(smoothstep(.1, .4, m.z), smoothstep(-.3, -.1, m.z) * (1. - smoothstep(.55, .8, m.y)));
    vec2 at = vec2(p.x / ${(W * STEP).toFixed(3)}, p.y / ${(H * STEP).toFixed(3)}) + .5;
    vec2 a = (texture2D(map, at + ${`vec2(${(.5 / W).toFixed(6)}, ${(.5 / H).toFixed(6)})`}).xy * 255. - 128.) / 127.;
    light = mix(light, dot(vec3(a, sqrt(max(0., 1. - dot(a, a)))), lamp), front);
    if (front > 0.) dark = texture2D(shade, at + ${`vec2(${(.25 / W).toFixed(6)}, ${(.25 / H).toFixed(6)})`}).x * .24 - .12;
  }
  gl_FragColor = vec4(w.x / 255., edge(light, .44, .004) * (1. - edge(dark, 0., .002)), w.z / 255., 1.);
}`;
  const FLAT = 'attribute vec2 place; varying vec2 at; void main() { at = place * .5 + .5; gl_Position = vec4(place, 0., 1.); }';
  // How deep each cell of the case's front is in a button's shadow.
  const SHADE = `precision highp float; varying vec2 at; uniform vec3 lamp; uniform sampler2D map, rise;
void main() {
  float ground = (texture2D(map, at).z * 255. - 128.) / 63. + .03, most = -1.;
  if (lamp.z > .1) for (int k = 1; k <= 13; k++) {
    vec2 to = at + lamp.xy / lamp.z * .07 * float(k) / vec2(${(W * STEP).toFixed(3)}, ${(H * STEP).toFixed(3)});
    float high = texture2D(rise, to).x * 2.55;
    if (high > 0.) most = max(most, high - ground - .07 * float(k));
  }
  gl_FragColor = vec4(clamp(most, -.12, .12) / .24 + .5);
}`;
  // The tones, and a line along every edge between two groups: its thickness is the distance to the edge.
  const INK = `precision highp float; varying vec2 at; uniform sampler2D ids, colours; uniform vec2 one; uniform vec2 thick;
vec4 colour(float id, float row) { return texture2D(colours, vec2((id + .5) / 64., row)); }
void main() {
  vec2 middle = floor(at / one) + .0;
  vec4 sum = vec4(0.);
  for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++) {
    vec4 s = texture2D(ids, (middle + vec2(x, y) - .5) * one);
    float id = floor(s.x * 255. + .5);
    if (id > .5) sum += vec4(mix(colour(id, .5), colour(id, .125), s.y).rgb, 1.) * .25;
  }
  vec4 here = texture2D(ids, (middle + .5) * one);
  float mine = floor(here.x * 255. + .5), group = floor(here.z * 255. + .5), much = 0., whose = 0.;
  for (int y = -3; y <= 3; y++) for (int x = -3; x <= 3; x++) {
    vec2 to = vec2(x, y);
    vec4 s = texture2D(ids, (middle + .5 + to) * one);
    float id = floor(s.x * 255. + .5);
    if (abs(floor(s.z * 255. + .5) - group) < .5) continue;
    float a = clamp((id < .5 || mine < .5 ? thick.x : thick.y) + 1. - length(to), 0., 1.);
    if (a > much) { much = a; whose = id < .5 ? mine : mine < .5 ? id : max(id, mine); }
  }
  if (much > 0.) { vec4 line = colour(whose, .875); sum = mix(sum, vec4(line.rgb, 1.), much * line.a); }
  gl_FragColor = sum;
}`;

  /** Any colour of the page's as [r, g, b], over `under` where it is see-through. */
  const mixer = document.createElement('canvas').getContext('2d', {willReadFrequently: true});
  function colourOf(text, under) {
    mixer.canvas.width = mixer.canvas.height = 1;
    if (under) { mixer.fillStyle = `rgb(${under})`; mixer.fillRect(0, 0, 1, 1); }
    mixer.fillStyle = text;
    mixer.fillRect(0, 0, 1, 1);
    return [...mixer.getImageData(0, 0, 1, 1).data.slice(0, 3)];
  }
  const mixed = (a, b, by) => a.map((x, k) => Math.round(x + (b[k] - x) * by));
  const bright = c => .3 * c[0] + .59 * c[1] + .11 * c[2];

  function tones(ground, raised, ink) {
    return bright(ground) < bright(ink)
      ? {light: mixed(raised.map(x => Math.min(255, x * 1.6)), ink, .03), dark: mixed(raised, ink, .01)}
      : {light: raised, dark: mixed(raised, ink, .2)};
  }

  /**
   * A controller in `box`. `looks(id)` says how a button is now: {chosen, asked, given, lit}, and
   * `label(key)` what is written on it. It draws while the box can be seen, and ends with it.
   */
  function view(box, looks, label = key => key.label) {
    const canvas = document.createElement('canvas'), marks = document.createElement('canvas');
    canvas.className = 'pad-picture'; marks.className = 'pad-marks';
    box.classList.add('pad-view');
    box.append(canvas, marks);
    const paint = marks.getContext('2d');
    const pose = {lean: .1, yaw: -.16, t: 0, still: false};
    let gl = null, at = null, pad = null, model = null, asked = 0, last = 0, tight = 1, slow = 0, seats = [], page = {};

    function program(vertex, fragment, names) {
      const made = gl.createProgram();
      for (const [type, text] of [[gl.VERTEX_SHADER, vertex], [gl.FRAGMENT_SHADER, fragment]]) {
        const shader = gl.createShader(type);
        gl.shaderSource(shader, text);
        gl.compileShader(shader);
        if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS) && !gl.isContextLost()) throw new Error(gl.getShaderInfoLog(shader));
        gl.attachShader(made, shader);
      }
      names.forEach((name, k) => gl.bindAttribLocation(made, k, name));
      gl.linkProgram(made);
      const places = new Map();
      return {made, u: name => { if (!places.has(name)) places.set(name, gl.getUniformLocation(made, name)); return places.get(name); }};
    }
    function texture(filter) {
      const made = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, made);
      for (const [key, value] of [[gl.TEXTURE_MIN_FILTER, filter], [gl.TEXTURE_MAG_FILTER, filter], [gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE]]) gl.texParameteri(gl.TEXTURE_2D, key, value);
      return made;
    }
    function target(picture, width, height, depth) {
      gl.bindTexture(gl.TEXTURE_2D, picture);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, width, height, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
      const made = gl.createFramebuffer();
      gl.bindFramebuffer(gl.FRAMEBUFFER, made);
      gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, picture, 0);
      if (depth) {
        gl.bindRenderbuffer(gl.RENDERBUFFER, depth);
        gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_COMPONENT16, width, height);
        gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, depth);
      }
      return made;
    }

    function begin() {
      gl = canvas.getContext('webgl', {alpha: true, antialias: false, depth: false, premultipliedAlpha: true});
      if (!gl) return;
      const slopes = !!gl.getExtension('OES_standard_derivatives');
      at = {face: program(POINT, FACE(slopes), ['place', 'normal', 'inside', 'narrow', 'what']), shade: program(FLAT, SHADE, ['place']), ink: program(FLAT, INK, ['place']),
        points: gl.createBuffer(), index: gl.createBuffer(), sheet: gl.createBuffer(),
        map: texture(gl.LINEAR), rise: texture(gl.LINEAR), dark: texture(gl.LINEAR), ids: texture(gl.NEAREST), colours: texture(gl.NEAREST), depth: gl.createRenderbuffer(), width: 0, height: 0};
      at.darkTo = target(at.dark, W * 2, H * 2);
      gl.bindBuffer(gl.ARRAY_BUFFER, at.sheet);
      gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
      load();
    }
    function load() {
      if (!gl || !model) return;
      gl.bindBuffer(gl.ARRAY_BUFFER, at.points);
      gl.bufferData(gl.ARRAY_BUFFER, model.points, gl.STATIC_DRAW);
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, at.index);
      gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, model.index, gl.STATIC_DRAW);
      gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
      gl.bindTexture(gl.TEXTURE_2D, at.map);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, W, H, 0, gl.RGBA, gl.UNSIGNED_BYTE, model.map);
      gl.bindTexture(gl.TEXTURE_2D, at.rise);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.LUMINANCE, W * 2, H * 2, 0, gl.LUMINANCE, gl.UNSIGNED_BYTE, model.rise);
    }
    function use(unit, picture) {
      gl.activeTexture(gl.TEXTURE0 + unit);
      gl.bindTexture(gl.TEXTURE_2D, picture);
      return unit;
    }
    function sheet(where, width, height) {
      gl.bindFramebuffer(gl.FRAMEBUFFER, where);
      gl.viewport(0, 0, width, height);
      gl.disable(gl.DEPTH_TEST);
      gl.bindBuffer(gl.ARRAY_BUFFER, at.sheet);
      for (let k = 1; k < 5; k++) gl.disableVertexAttribArray(k);
      gl.enableVertexAttribArray(0);
      gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
    }

    function frame(now) {
      asked = 0;
      if (!canvas.isConnected) { end(); return; }
      if (!pad || !model || !gl || gl.isContextLost() || !box.clientWidth || !box.clientHeight) return; // drawn again by show()
      const elapsed = last ? Math.min(.1, (now - last) / 1000) : 1 / 60;
      // A device that cannot keep up gets a coarser picture, down to half.
      if (last) { slow = now - last > 28 ? slow + 1 : Math.max(0, slow - 1); if (slow > 24 && tight > .5) { tight *= .8; slow = 0; } }
      last = now;

      // The theme's colours, worked out again only when one is another.
      const style = getComputedStyle(box), words = ['--ground', '--raised', '--ink', '--accent'].map(name => style.getPropertyValue(name));
      if (words.join() !== page.words) {
        const [ground, raised, ink, accent] = words.reduce((made, word) => [...made, colourOf(word, made[0])], []);
        page = {words: words.join(), ground, ink, accent, plain: tones(ground, raised, ink), mono: style.getPropertyValue('--mono') || 'monospace'};
      }
      const {ink, accent, plain} = page;
      const known = new Set(pad.keys.map(key => key.id)), colours = new Uint8Array(64 * 4 * 4), now_ = {};
      let turnedFor = '', moving = false;
      model.parts.forEach((part, p) => {
        let {light, dark} = plain, line = ink, alpha = 1;
        if (!known.has(part.name)) alpha = PLAIN.has(part.name) ? 1 : .6;
        else {
          const look = now_[part.name] = looks(part.name) || {};
          if (look.lit) { light = mixed(light, ink, .8); dark = mixed(dark, ink, .64); }
          if (look.chosen) {
            const by = look.asked && !pose.still ? .55 + .45 * Math.cos(now / 160) : 1;
            light = mixed(plain.light, accent, by); dark = mixed(plain.dark, mixed(accent, [0, 0, 0], .24), by);
            moving = moving || !!look.asked;
            if (!turnedFor || part.kind === 3) turnedFor = part.name;
          }
          if (look.given) line = accent;
        }
        [[light, 255], [light, 255], [dark, 255], [line, alpha * 255]].forEach(([c, a], row) => colours.set([...c, a], (row * 64 + p + 1) * 4));
      });

      pose.still = reduceMotion();
      const shoulder = /^[lr][12]$/.test(turnedFor), k = pose.still ? 1 : 1 - Math.exp(-elapsed * 6);
      pose.lean += ((shoulder ? model.lean : .1) - pose.lean) * k;
      pose.yaw += ((shoulder ? turnedFor[0] === 'l' ? .22 : -.22 : -.16) - pose.yaw) * k;
      pose.t += elapsed;
      const {r, lift, lamp} = heldAt(pose);

      // The canvas in the screen's own points, the inner picture half as fine again.
      const dense = window.devicePixelRatio || 1, full = Math.max(1, Math.round(box.clientWidth * dense)), shrink = Math.min(1, WIDEST / full) * tight;
      const width = Math.max(8, Math.round(full * shrink)), height = Math.max(8, Math.round(box.clientHeight * dense * shrink));
      if (canvas.width !== width || canvas.height !== height) { canvas.width = width; canvas.height = height; }
      const fine = Math.min(1.5, 1240 / width), fw = Math.round(width * fine), fh = Math.round(height * fine);
      if (at.width !== fw || at.height !== fh) {
        if (at.idsTo) gl.deleteFramebuffer(at.idsTo);
        at.idsTo = target(at.ids, fw, fh, at.depth);
        at.width = fw; at.height = fh;
      }
      const fit = Math.min(1, width / height / SHAPE); // a tall box has the pad smaller, never cut

      gl.disable(gl.BLEND);
      gl.useProgram(at.shade.made);
      gl.uniform3fv(at.shade.u('lamp'), lamp);
      gl.uniform1i(at.shade.u('map'), use(0, at.map));
      gl.uniform1i(at.shade.u('rise'), use(1, at.rise));
      sheet(at.darkTo, W * 2, H * 2);

      gl.bindFramebuffer(gl.FRAMEBUFFER, at.idsTo);
      gl.viewport(0, 0, fw, fh);
      gl.enable(gl.DEPTH_TEST);
      gl.clearColor(0, 0, 0, 0);
      gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
      gl.useProgram(at.face.made);
      gl.uniformMatrix3fv(at.face.u('turn'), false, [0, 1, 2].flatMap(c => r.map(row => row[c])));
      gl.uniform3f(at.face.u('view'), fit * height / width / HALF_VIEW, fit / HALF_VIEW, lift);
      gl.uniform3fv(at.face.u('lamp'), lamp);
      gl.uniform1i(at.face.u('map'), use(0, at.map));
      gl.uniform1i(at.face.u('shade'), use(1, at.dark));
      gl.bindBuffer(gl.ARRAY_BUFFER, at.points);
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, at.index);
      for (let a = 0; a < 5; a++) { gl.enableVertexAttribArray(a); gl.vertexAttribPointer(a, 3, gl.FLOAT, false, 60, a * 12); }
      gl.drawElements(gl.TRIANGLES, model.corners, gl.UNSIGNED_SHORT, 0);

      use(1, at.colours);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 64, 4, 0, gl.RGBA, gl.UNSIGNED_BYTE, colours);
      gl.useProgram(at.ink.made);
      gl.uniform1i(at.ink.u('ids'), use(0, at.ids));
      gl.uniform1i(at.ink.u('colours'), 1);
      gl.uniform2f(at.ink.u('one'), 1 / fw, 1 / fh);
      const across = Math.min(fw, fh * SHAPE); // of the pad's own picture
      gl.uniform2f(at.ink.u('thick'), Math.min(2.6, Math.max(.7, 1.45 * across / 800)), Math.min(2.6, Math.max(.45, across / 800)));
      sheet(null, width, height);

      drawMarks({r, lift, fit, dense, now_, ...page});
      if (!pose.still || moving) ask();
    }

    function drawMarks({r, lift, fit, dense, now_, ground, ink, accent, mono}) {
      const width = Math.round(box.clientWidth * dense), height = Math.round(box.clientHeight * dense);
      if (marks.width !== width || marks.height !== height) { marks.width = width; marks.height = height; }
      paint.setTransform(1, 0, 0, 1, 0, 0);
      paint.clearRect(0, 0, width, height);
      const shown = v => { const p = on(r, v), k = height / 2 / HALF_VIEW / (DISTANCE - p[2]) * fit; return [width / 2 + p[0] * k, height / 2 - (p[1] + lift) * k]; };
      seats = [];
      for (const key of pad.keys) {
        const part = model.parts.find(one => one.name === key.id);
        if (!part) continue;
        const above = part.kind === 3;
        const middle = [(part.lo[0] + part.hi[0]) / 2, above ? part.hi[1] : (part.lo[1] + part.hi[1]) / 2, above ? (part.lo[2] + part.hi[2]) / 2 : part.hi[2]];
        const size = above ? 1 : Math.min(part.hi[0] - part.lo[0], part.hi[1] - part.lo[1]) / 2;
        const o = shown(middle), x = shown([middle[0] + size, middle[1], middle[2]]), y = shown(above ? [middle[0], middle[1], middle[2] + size] : [middle[0], middle[1] - size, middle[2]]);
        seats.push({id: key.id, x: o[0] / dense, y: o[1] / dense});
        const seat = on(r, middle), eye = [-seat[0], -seat[1], DISTANCE - seat[2]], facing = dot(on(r, above ? [0, 1, 0] : [0, 0, 1]), eye) / Math.hypot(...eye);
        const seen = Math.min(1, Math.max(0, (facing - .35) / .2));
        if (!seen || (!key.glyph && (key.quiet || !label(key)))) continue;
        const look = now_[key.id] || {};
        paint.setTransform(x[0] - o[0], x[1] - o[1], y[0] - o[0], y[1] - o[1], o[0], o[1]);
        paint.globalAlpha = seen;
        // Over the accent the ink, unless the theme's accent is as bright as its ink.
        const over = look.lit || (look.chosen && Math.abs(bright(accent) - bright(ink)) < 64);
        paint.fillStyle = paint.strokeStyle = `rgb(${over ? ground : ink})`;
        if (key.glyph) {
          paint.lineWidth = .13; paint.lineJoin = paint.lineCap = 'round';
          paint.stroke(new Path2D(key.glyph));
        } else {
          const em = key.size || .95;
          paint.scale(em / 100, em / 100); // a font's size in whole points, so that it does not jump
          paint.font = `500 100px ${mono}`;
          paint.textAlign = 'center'; paint.textBaseline = 'middle';
          paint.fillText(label(key), 0, 6);
        }
      }
      paint.globalAlpha = 1;
    }

    const ask = () => { if (!asked) asked = requestAnimationFrame(frame); };
    function end() {
      cancelAnimationFrame(asked);
      seen.disconnect();
      gl?.getExtension('WEBGL_lose_context')?.loseContext();
      gl = null;
    }
    canvas.addEventListener('webglcontextlost', event => { event.preventDefault(); });
    canvas.addEventListener('webglcontextrestored', () => { begin(); ask(); });
    const seen = new ResizeObserver(() => ask()); // also when the box is shown again
    seen.observe(box);
    try { begin(); } catch (error) { console.error(error); gl = null; }

    return {
      /** Draws `to` (a pad of controllers.json) from now on, or the same one with its new looks. */
      show(to) {
        if (to.model !== pad?.model) { model = read(to.model); load(); }
        if (!asked) last = 0;
        pad = to;
        ask();
      },
      /** The button nearest to a place in the window, if one is near. */
      keyAt(x, y) {
        const at_ = box.getBoundingClientRect();
        const near = seats.map(one => ({id: one.id, far: Math.hypot(one.x + at_.left - x, one.y + at_.top - y)})).sort((a, b) => a.far - b.far)[0];
        return near && near.far < Math.max(24, at_.width * .06) ? near.id : null;
      },
    };
  }

  return {view};
})();
