// Every controller's shape, about ten units wide, its front towards +z: from a ready-made model, or
// from an outline measured on photographs (README.md has the sources).
import {load} from './glb.mjs';
import {circle, extrude, turned, solid, fewer, divide, silhouette, curve, rounded, box, hull} from './shape.mjs';

const ramp = (a, b, x) => { const t = Math.max(0, Math.min(1, (x - a) / (b - a))); return t * t * (3 - 2 * t); };

/** The parts of one controller. `add` joins to a part that is there. */
class Parts {
  constructor(face) { this.face = face; this.all = {}; }
  add(name, triangles, whole = triangles) { const p = this.all[name] ??= {all: [], less: []}; p.all.push(...whole); p.less.push(...triangles); return this; }
  button(name, line, x, y, up = .16) { const z = this.face(x, y); return this.add(name, extrude(line, z - .25, z + up, .035)); }
  round(name, x, y, r, up) { return this.button(name, circle(x, y, r), x, y, up); }
  /** The four round buttons: their middles as north, east, south, west. */
  four(at, r, up) { ['north', 'east', 'south', 'west'].forEach((n, i) => this.round(n, ...at[i], r, up)); return this; }
  /** A sheet that lies on the face: a screen, a touchpad. */
  sheet(name, line, x, y, up = .04) { const z = this.face(x, y); return this.add(name, extrude(line, z - .2, z + up, .015)); }
  /** A stick: its neck and its cap with a shallow hollow. */
  stick(name, x, y, r, tall) {
    const z = this.face(x, y), top = z + tall;
    this.add(name, turned(x, y, [[r * .5, top - .24], [r * .95, top - .18], [r, top - .11], [r * .97, top - .03], [r * .88, top], [r * .72, top - .01], [r * .3, top - .03], [0, top - .035]]));
    if (tall > .25) this.add('neck', turned(x, y, [[r * .74, z - .2], [r * .62, z + .08], [r * .45, top - .12]]));
    return this;
  }
  /** One cross: its middle belongs to no direction. */
  cross(x, y, reach, half, up = .2) {
    const z = this.face(x, y), r = half * .28;
    this.add('cross', extrude(box(x, y, half * 2, half * 2, 0), z - .25, z + up, .001));
    ['up', 'left', 'down', 'right'].forEach((n, i) => {
      const c = [1, 0, -1, 0][i], s = [0, 1, 0, -1][i], q = [0, 1, 2, 3].map(k => k * Math.PI / 6);
      const line = [[-half, half - .001], [half, half - .001], ...q.map(a => [half - r + r * Math.cos(a), reach - r + r * Math.sin(a)]), ...q.map(a => [r - half - r * Math.sin(a), reach - r + r * Math.cos(a)])];
      this.add(n, extrude(line.map(([u, v]) => [x + u * c - v * s, y + u * s + v * c]), z - .25, z + up, .03));
    });
    return this;
  }
  /** Sony's four direction buttons, each pointing at the middle. */
  arrows(x, y, reach, half, up = .14) {
    const z = this.face(x, y), gap = reach * .2;
    ['up', 'left', 'down', 'right'].forEach((n, i) => {
      const c = [1, 0, -1, 0][i], s = [0, 1, 0, -1][i];
      this.add(n, extrude(rounded([[0, gap], [half, gap + half * .9], [half, reach], [-half, reach], [-half, gap + half * .9]], half * .22, 3).map(([u, v]) => [x + u * c - v * s, y + u * s + v * c]), z - .25, z + up, .03));
    });
    return this;
  }
}

const mirrored = half => [...half, ...half.filter(p => p[0] > 0).reverse().map(([x, ...rest]) => [-x, ...rest])];
const lists = (model, pieces) => pieces.flatMap(p => p.t.map(t => t.map(i => model.points[i])));
function ps2(folder) {
  const model = load(folder + '/ps2.glb', {turn: [90, 0]}), V = model.points, pieces = model.pieces, near = (p, x, y, r = .15) => Math.hypot(p.c[0] - x, p.c[1] - y) < r;
  const big = pieces.reduce((a, b) => a.t.length > b.t.length ? a : b);
  // The model is of a later pad: its lettering and its middle button go under a level face, and so do the round buttons, made anew.
  const level = 1.24, middle = t => [0, 1, 2].map(k => (V[t[0]][k] + V[t[1]][k] + V[t[2]][k]) / 3);
  const at = [[2.99, 1.54], [3.78, .75], [2.99, -.04], [2.2, .75]];
  const whole = big.t.filter(t => { const [x, y, z] = middle(t); return !(z > .85 && at.some(([a, b]) => Math.hypot(x - a, y - b) < .4)); });
  for (const i of new Set(whole.flat())) { const p = V[i]; 
    const x = Math.abs(p[0]);
    if (x < 2.05 && p[1] > -.5 && p[1] < 1.95 || Math.hypot(x - 1.54, p[1] + .7) < .95) p[2] = Math.min(p[2], 1.2);
    if (at.some(([a, b]) => Math.hypot(p[0] - a, p[1] - b) < .6)) p[2] = Math.min(p[2], level);
  }
  const parts = new Parts((x, y) => Math.abs(x) < 2.3 ? 1.2 : level);
  const case_ = whole.map(t => t.map(i => V[i]));
  parts.add('body', fewer(V, whole, 9000), case_);
  for (const [x, y] of at) parts.add('body', extrude(circle(x, y, .44), .6, level - .02, .01));
  for (const x of [-1.54, 1.54]) parts.add('body', extrude(circle(x, -.7, .75), .5, 1.19, .01));
  parts.four(at, .385, .16);
  const top = p => p.t.flat().map(i => V[i]);
  for (const [n, x, y] of [['up', -2.99, 1.26], ['down', -2.99, .25], ['left', -3.49, .76], ['right', -2.49, .76]]) parts.add(n, extrude(hull(top(pieces.find(p => near(p, x, y)))), 1, 1.42, .04));
  for (const [n, x] of [['select', -.89], ['start', .91]]) parts.add(n, extrude(hull(top(pieces.find(p => near(p, x, .74)))), 1, 1.31, .03));
  parts.add('detail', extrude(box(0, .16, .44, .17, .03), 1, 1.27, .02));
  parts.stick('l3', -1.54, -.7, .62, .62).stick('r3', 1.54, -.7, .62, .62);
  for (const p of pieces) if (p.c[1] > 2.5 && p.s[0] > 1) parts.add((p.c[0] < 0 ? 'l' : 'r') + (p.c[2] > 0 ? 1 : 2), fewer(V, p.t, 700));
  return {parts: parts.all, map: {close: .55, soft: 14, front: (x, y, z) => z > .85 || Math.abs(x) < 2.3 && y > 1.6 && z > .35, level: (x, y, z) => Math.hypot(Math.abs(x) - 1.54, y + .7) < .98 ? level : Math.min(z, level)}};
}

/** A strip along the rim of a flat case, over its corner: the PSP's clear shoulder buttons. */
function strip(line, s, from, to, out, half) {
  const edge = line.filter(p => p[1] > 0 && p[0] * s > 0).map(p => [p[0] * s, p[1]]).sort((a, b) => Math.atan2(b[1], b[0]) - Math.atan2(a[1], a[0])).filter(p => p[0] >= from && p[1] >= to);
  const rings = edge.map((p, i) => { const a = edge[Math.max(0, i - 2)], b = edge[Math.min(edge.length - 1, i + 2)], l = Math.hypot(b[0] - a[0], b[1] - a[1]), n = [-(b[1] - a[1]) / l, (b[0] - a[0]) / l]; return [[-.3, -half], [out - .06, -half], [out, -half + .08], [out, half - .1], [out - .08, half], [-.3, half]].map(([o, z]) => [(p[0] + n[0] * o) * s, p[1] + n[1] * o, z]); });
  const t = []; for (let i = 0; i + 1 < rings.length; i++) for (let k = 0; k < 6; k++) { const j = (k + 1) % 6; t.push([rings[i][k], rings[i + 1][k], rings[i][j]], [rings[i][j], rings[i + 1][k], rings[i + 1][j]]); }
  for (const [r, e] of [[rings[0], 0], [rings.at(-1), 1]]) for (let k = 1; k < 5; k++) t.push(e ? [r[0], r[k + 1], r[k]] : [r[0], r[k], r[k + 1]]);
  return s < 0 ? t : t.map(([a, b, c]) => [a, c, b]);
}

function psp(folder) {
  const model = load(folder + '/psp.glb', {turn: [45, 0], width: 29}), V = model.points, pieces = model.pieces.filter(p => p.s[0] < 20);
  const main = pieces.filter(p => p.s[0] > 10), dy = main.reduce((t, p) => t + p.c[1], 0) / main.length;
  const place = t => t.map(([x, y, z]) => [x + .01, y - dy, z]), outline = silhouette(place(lists(model, main).flat()).reduce((o, p, i) => (i % 3 ? o.at(-1).push(p) : o.push([p]), o), [])), n = outline.length;
  // Its lower edge has the same step at each side; the model's left one is hidden by a cover.
  const line = outline.map((p, i) => { const q = outline[(n / 2 - i + n) % n]; return p[0] < 0 && p[1] < 0 ? [-q[0], q[1]] : p; });
  const parts = new Parts(() => .34), body = solid(line, {half: .34, round: .26, step: .06});
  parts.add('body', body.less, body.all);
  parts.sheet('screen', box(0, .15, 5.87, 3.3, .02), 0, 0);
  parts.four([[4.07, .88], [4.76, .23], [4.11, -.45], [3.42, .2]], .28, .1).arrows(-4.03, .22, .79, .245, .1);
  parts.stick('stick', -3.95, -1.3, .32, .1);
  let details = 0; for (const p of pieces) if (p.s[0] < .56 && p.c[1] < 0) { const l = hull(place(p.t.flat().map(i => V[i]))), x = p.c[0]; parts.button(x > 2.5 ? 'start' : x > 2 ? 'select' : 'detail' + (details++ || ''), l, 0, 0, .05); }
  for (const s of [-1, 1]) parts.add(s < 0 ? 'l1' : 'r1', strip(line, s, 3.05, 1, .1, .27));
  return {parts: parts.all, map: {close: .1, soft: 8}};
}

function vita(folder) {
  // Turned until the model's own face looks forward.
  const unit = v => v.map(x => x / Math.hypot(...v)), dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2], Z = unit([-.182, .105, .978]), e = [6.01, -.04, 1.12], X = unit(e.map((v, i) => v - dot(e, Z) * Z[i])), Y = [Z[1] * X[2] - Z[2] * X[1], Z[2] * X[0] - Z[0] * X[2], Z[0] * X[1] - Z[1] * X[0]];
  const model = load(folder + '/vita.glb', {facing: [X, Y, Z]}), V = model.points;
  const half = silhouette(lists(model, model.pieces.filter(p => p.s[0] > 1.4))), n = half.length;
  // Its two sides are the same.
  const line = half.map((p, i) => { const q = half[(n / 2 - i + n) % n]; return [(p[0] - q[0]) / 2, (p[1] + q[1]) / 2]; });
  const parts = new Parts(() => .34), body = solid(line, {half: .34, round: .3, step: .06});
  parts.add('body', body.less, body.all);
  parts.sheet('screen', box(0, 0, 6.1, 3.46, .02), 0, 0);
  parts.four([[4.09, 1.14], [4.54, .72], [4.09, .29], [3.62, .72]], .21, .1).arrows(-4.03, .72, .52, .165, .1);
  parts.stick('stick', -3.8, -.42, .35, .3).stick('stick', 3.8, -.42, .35, .3);
  parts.round('select', 3.62, -1.22, .12, .05).round('start', 4.02, -1.22, .12, .05).round('detail', -3.82, -1.22, .14, .04);
  for (const s of [-1, 1]) parts.add(s < 0 ? 'l1' : 'r1', strip(line, s, 3.05, 1.2, .05, .27));
  return {parts: parts.all, map: {close: .1, soft: 8}};
}

/** The New Nintendo 3DS, by the sizes of a model of it: the lower half flat, the upper one opened back. */
function n3ds() {
  const lower = box(0, -2.55, 9.95, 5.1, .75), parts = new Parts(() => .3), body = solid(lower, {half: .3, round: .16, step: .06});
  parts.add('body', body.less, body.all);
  parts.sheet('screen', box(0, -2.42, 4.87, 3.67, .06), 0, 0);
  parts.stick('stick', -3.84, -1.48, .58, .2).cross(-3.84, -3.28, .65, .22, .1);
  parts.four([[3.85, -1.54], [4.42, -2.07], [3.86, -2.61], [3.3, -2.07]], .255, .12);
  parts.round('start', 3.21, -3.76, .155, .05).round('select', 3.21, -4.34, .155, .05).round('detail', 3.24, -.9, .19, .1);
  parts.button('detail1', box(0, -4.73, .67, .27, .13), 0, 0, .04);
  // Open as it clicks into place: the lid's top edge comes towards the eye.
  const tilt = 25 * Math.PI / 180, open = ([x, y, z]) => [x, .34 + y * Math.cos(tilt) - z * Math.sin(tilt), -.1 + y * Math.sin(tilt) + z * Math.cos(tilt)];
  parts.add('lid', extrude(box(0, 2.55, 9.95, 4.9, .8), -.2, .16, .08, true).map(t => t.map(open)));
  parts.add('screen9', extrude(box(0, 2.42, 6.5, 3.85, .06), .1, .19, .015).map(t => t.map(open)));
  const bar = [], n = 16, at = (x, i) => { const a = i * 2 * Math.PI / n; return [x, .13 + .26 * Math.cos(a), .02 + .26 * Math.sin(a)]; };
  for (let i = 0; i < n; i++) { const w = 3.95; bar.push([at(-w, i), at(-w, i + 1), at(w, i + 1)], [at(-w, i), at(w, i + 1), at(w, i)], [[-w, .13, .02], at(-w, i + 1), at(-w, i)], [[w, .13, .02], at(w, i), at(w, i + 1)]); }
  parts.add('hinge', bar);
  for (const s of [-1, 1]) parts.add(s < 0 ? 'l1' : 'r1', extrude(box(s * 4.3, -.2, 1.35, .86, .3), -.27, .2, .08, true));
  return {parts: parts.all, map: {close: .1, soft: 8}, tall: 5.8};
}

/** A case with grips from its outline: they bend away from the eye outside a round face at each side. */
function gripped(line, {half = .72, round = .62, bend = .5, face: [fx, fy, fr]}) {
  const middle = (x, y) => -bend * ramp(.6, 2, Math.abs(x)) * ramp(0, 1.4, fy - y) * Math.max(0, Math.hypot(Math.abs(x) - fx, y - fy) - fr) ** 1.3;
  const parts = new Parts((x, y) => half + middle(x, y)), body = solid(line, {half, round, middle, step: .07});
  return [parts.add('body', body.less, body.all), body];
}
/** `side` is the distance to a line, below 0 on its other side. Moves what is on one side of a line of the case into a part of its own, so that the seam is drawn. */
function seam(parts, name, side) {
  const body = parts.all.body;
  // Small triangles near the line, so that a round one is smooth. An edge is halved for both of its triangles, which leaves no gaps.
  let triangles = body.less, more = true;
  const long = (a, b) => { const l = Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); return l > .16 && Math.min(Math.abs(side(a[0], a[1])), Math.abs(side(b[0], b[1]))) < l; };
  const half = (a, b) => a.map((x, k) => (x + b[k]) / 2);
  while (more) {
    more = false;
    triangles = triangles.flatMap(t => {
      const cut = [0, 1, 2].filter(i => long(t[i], t[(i + 1) % 3]));
      if (!cut.length) return [t];
      more = true;
      const first = cut.length === 2 ? 3 - cut[0] - cut[1] : cut[0], [a, b, c] = [0, 1, 2].map(i => t[(first + i) % 3]);
      if (cut.length === 1) { const m = half(a, b); return [[a, m, c], [m, b, c]]; }
      const m = half(b, c), n = half(c, a);
      if (cut.length === 2) return [[a, b, m], [a, m, n], [n, m, c]];
      const o = half(a, b); return [[a, o, n], [o, b, m], [n, m, c], [o, m, n]];
    });
  }
  const [cut, rest] = divide(triangles, side);
  body.less = rest; parts.add(name, cut, []);
}

/** The common gamepad: its outline and its buttons measured on a model, whose shoulder buttons it has. */
function generic(folder) {
  const half = [[0, 3.12], [1.3, 3.12], [2.4, 3.02], [3.3, 2.75], [3.82, 2.25], [4.2, 1.3], [4.58, -.05], [4.86, -1.15], [4.99, -2], [4.9, -2.72], [4.53, -3.2], [4.05, -3.38], [3.62, -3.02], [3.05, -2.25], [2.45, -1.62], [1.8, -1.42], [0, -1.4]];
  const [parts] = gripped(curve(mirrored(half)), {half: .72, round: .62, bend: .3, face: [2.1, .6, 2.1]});
  parts.stick('l3', -2.51, 1.5, .6, .6).stick('r3', 1.29, .03, .6, .6).cross(-1.29, -.06, .76, .26, .18);
  parts.four([[2.52, 2.24], [3.2, 1.52], [2.52, .8], [1.84, 1.52]], .37, .16);
  parts.round('select', -.71, 1.53, .2, .07).round('start', .71, 1.53, .2, .07).round('detail', 0, 2.45, .34, .05);
  const model = load(folder + '/generic.glb', {turn: [0, -90]});
  for (const p of model.pieces) for (const [n, x, y] of [['1', 2.45, 2.96], ['2', 2.85, 2.72]]) if (p.t.length > 900 && Math.hypot(Math.abs(p.c[0]) - x, p.c[1] - y) < .06) parts.add((p.c[0] < 0 ? 'l' : 'r') + n, fewer(model.points, p.t, 700).map(t => t.map(([a, b, c]) => [a, b, n === '1' ? c - .12 : c])));
  return {parts: parts.all, map: {close: .1, soft: 14}};
}

/** From photographs, in their pixels: 85 to a unit. */
function dreamcast() {
  const at = ([x, y, c]) => [x / 85, (470 - y) / 85, c];
  const half = [[0, 25], [62, 28], [122, 42], [178, 68], [222, 101], [250, 131, 1], [304, 143], [350, 163], [384, 196], [406, 250], [419, 325], [423, 400], [421, 500], [411, 600], [396, 690], [374, 780], [344, 860], [313, 903], [298, 911], [285, 897], [271, 845], [257, 792], [243, 771], [208, 757], [130, 744], [0, 736]];
  const [parts] = gripped(curve(mirrored(half.map(at))), {half: .78, round: .5, bend: .16, face: [1.9, .8, 2.2]});
  const p = (x, y) => at([x, y]).slice(0, 2);
  // The grey plate round the opening for the memory card: straight sides, a round end.
  const [, top] = p(0, 298), wide = 150 / 85;
  seam(parts, 'plate', (x, y) => y > top ? wide - Math.abs(x) : wide - Math.hypot(x, y - top));
  parts.sheet('screen', box(...p(0, 252), 210 / 85, 194 / 85, .22), 0, 0, .03);
  parts.round('detail', ...p(-322, 290), .93, .05).stick('stick', ...p(-322, 290), .64, .5).cross(...p(-277, 477), .88, .31, .2);
  parts.four([[283, 269], [367, 342], [291, 414], [206, 342]].map(q => p(...q)), .39, .16);
  parts.button('start', rounded([p(-45, 676), p(45, 676), p(0, 592)], .1), ...p(0, 640), .1);
  for (const s of [-1, 1]) parts.add(s < 0 ? 'l2' : 'r2', extrude(rounded([[250, 280], [398, 280], [388, 215], [345, 178], [258, 160]].map(([x, y]) => p(x * s, y))[s < 0 ? 'reverse' : 'slice'](), .3), -1.3, -.35, .16, true));
  return {parts: parts.all, map: {close: .1, soft: 8}};
}

/** From photographs, in their pixels: 105 to a unit. */
function pro() {
  const at = ([x, y, c]) => [x / 105, (474 - y) / 105, c], p = (x, y) => at([x, y]).slice(0, 2);
  const half = [[0, 104], [150, 104], [290, 107], [348, 116], [408, 152], [443, 215], [470, 320], [499, 440], [517, 555], [525, 665], [521, 750], [488, 818], [443, 844], [398, 830], [361, 775], [331, 705], [303, 645], [277, 612], [240, 601], [0, 600]];
  const [parts] = gripped(curve(mirrored(half.map(at))), {half: .72, round: .62, bend: .3, face: [2.6, .5, 1.95]});
  // The grips are pieces of their own.
  const [ax, ay] = p(470, 325), [bx, by] = p(272, 600);
  seam(parts, 'grip', (x, y) => ((by - ay) * (Math.abs(x) - ax) - (bx - ax) * (y - ay)) / Math.hypot(bx - ax, by - ay));
  parts.stick('l3', ...p(-301, 277), .6, .6).stick('r3', ...p(154, 425), .6, .6).cross(...p(-169, 434), .8, .275, .18);
  parts.four([[286, 214], [373, 287], [291, 356], [204, 285]].map(q => p(...q)), .38, .16);
  parts.round('select', ...p(-134, 206), .22, .08).round('start', ...p(137, 206), .22, .08);
  parts.button('detail', box(...p(-78, 284), .36, .36, .06), ...p(-78, 284), .06).round('detail1', ...p(78, 284), .25, .06);
  for (const s of [-1, 1]) {
    const turn = l => s < 0 ? l.map(([x, y]) => [-x, y]).reverse() : l;
    parts.add(s < 0 ? 'l1' : 'r1', extrude(turn(rounded([p(190, 170), p(440, 230), p(424, 150), p(375, 104), p(300, 88), p(190, 90)], .16)), -.42, .28, .14, true));
    parts.add(s < 0 ? 'l2' : 'r2', extrude(turn(rounded([p(215, 170), p(425, 230), p(408, 140), p(362, 92), p(300, 78), p(215, 80)], .2)), -1.25, -.5, .16, true));
  }
  return {parts: parts.all, map: {close: .1, soft: 8}};
}

/** From photographs, in millimetres: 16 to a unit. */
function steam() {
  const at = ([x, y, c]) => [x / 16, (52 - y) / 16, c], p = (x, y) => at([x, y]).slice(0, 2);
  const half = [[0, 0], [30, .1], [48, 1.2], [59.5, 5], [66.8, 13.5], [71.3, 30], [75, 50], [78, 68], [79.4, 83], [78.3, 96], [72.5, 105.5], [65, 109.5], [56, 107.5], [49.5, 101], [45.5, 92], [41.5, 84.5], [35, 80.2], [20, 79], [0, 78.8]];
  const [parts] = gripped(curve(mirrored(half.map(at))), {half: .72, round: .6, bend: .32, face: [2.2, .3, 2.6]});
  parts.stick('l3', ...p(-23.5, 21.5), .56, .6).stick('r3', ...p(23.5, 21.5), .56, .6).cross(...p(-49.8, 16.5), .7, .25, .18);
  parts.four([[50.2, 7.8], [59.2, 16.8], [50.2, 25.8], [41.2, 16.8]].map(q => p(...q)), .315, .16);
  parts.sheet('screen', box(...p(-31, 52.5), 2.16, 2.16, .44, -6), ...p(-31, 52.5)).sheet('screen1', box(...p(31, 52.5), 2.16, 2.16, .44, 6), ...p(31, 52.5));
  parts.button('select', box(...p(-31, 5.8), .62, .27, .13), ...p(-31, 5.8), .06).button('start', box(...p(31, 5.8), .62, .27, .13), ...p(31, 5.8), .06);
  parts.round('detail', ...p(0, 14.5), .34, .06).button('detail1', box(...p(0, 48), .84, .34, .16), ...p(0, 48), .06);
  for (const s of [-1, 1]) {
    const turn = l => s < 0 ? l.map(([x, y]) => [-x, y]).reverse() : l;
    parts.add(s < 0 ? 'l1' : 'r1', extrude(turn(rounded([p(28, 12), p(65, 20), p(63, 9), p(56, 1), p(46, -2), p(28, -2)], .16)), -.42, .28, .14, true));
    parts.add(s < 0 ? 'l2' : 'r2', extrude(turn(rounded([p(32, 12), p(63, 20), p(61, 7), p(54, -1), p(45, -3.6), p(32, -3.4)], .2)), -1.25, -.5, .16, true));
  }
  return {parts: parts.all, map: {close: .1, soft: 8}};
}

export const PADS = {dualshock2: ps2, psp, vita, generic, steam, pro, dreamcast, '3ds': n3ds};
