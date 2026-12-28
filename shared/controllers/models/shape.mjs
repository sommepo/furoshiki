// Shapes for the controllers' models: outlines made solid, and the maps that shade them.
import {MeshoptSimplifier as MS} from 'meshoptimizer/meshopt_simplifier.module.js';
await MS.ready;

/** The maps' grids: slopes at W by H, the buttons' heights at twice that. Model units, x to the right, y up, z to the eye. */
export const W = 184, H = 120, STEP = .06;

export const cross = (a, b, c) => {
  const u = b.map((x, k) => x - a[k]), v = c.map((x, k) => x - a[k]);
  return [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]];
};
export const unit = n => { const l = Math.hypot(...n) || 1; return n.map(x => x / l); };

/** Triangles ([[x, y, z] * 3]) seen from the front, on a grid: the highest z of each cell, -9 where there is none. */
export function heights(triangles, w, h, step) {
  const z = new Float32Array(w * h).fill(-9);
  for (const t of triangles) {
    const [a, b, c] = t.map(p => [p[0] / step + w / 2, p[1] / step + h / 2, p[2]]);
    const d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
    if (Math.abs(d) < 1e-9) continue;
    const from = k => Math.max(0, Math.ceil(Math.min(a[k], b[k], c[k]))), to = (k, m) => Math.min(m - 1, Math.floor(Math.max(a[k], b[k], c[k])));
    for (let y = from(1); y <= to(1, h); y++) for (let x = from(0); x <= to(0, w); x++) {
      const u = ((b[1] - c[1]) * (x - c[0]) + (c[0] - b[0]) * (y - c[1])) / d, v = ((c[1] - a[1]) * (x - c[0]) + (a[0] - c[0]) * (y - c[1])) / d;
      if (u >= -1e-6 && v >= -1e-6 && u + v <= 1 + 1e-6) z[y * w + x] = Math.max(z[y * w + x], u * a[2] + v * b[2] + (1 - u - v) * c[2]);
    }
  }
  return z;
}

function blur(a, w, h) {
  const o = new Float32Array(a.length);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    let t = 0;
    for (const [p, q, k] of [[0, 0, 4], [1, 0, 2], [-1, 0, 2], [0, 1, 2], [0, -1, 2], [1, 1, 1], [1, -1, 1], [-1, 1, 1], [-1, -1, 1]])
      t += k * a[Math.min(h - 1, Math.max(0, y + q)) * w + Math.min(w - 1, Math.max(0, x + p))];
    o[y * w + x] = t / 16;
  }
  return o;
}

/** The case's front as a smooth surface: wells and lettering closed, then blurred. Its slope and its height for each cell. */
export function surface(z, {close = .1, soft = 8} = {}) {
  const R = Math.round(close / STEP), disc = [];
  for (let y = -R; y <= R; y++) for (let x = -R; x <= R; x++) if (x * x + y * y <= R * R) disc.push([x, y]);
  const morph = (src, big) => {
    const o = new Float32Array(src);
    for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
      let m = src[y * W + x];
      for (const [p, q] of disc) {
        const a = x + p, b = y + q;
        if (a < 0 || b < 0 || a >= W || b >= H) continue;
        const v = src[b * W + a];
        if (v < -8 && !big) continue;
        m = big ? Math.max(m, v) : Math.min(m, v);
      }
      o[y * W + x] = m;
    }
    return o;
  };
  const inside = z.map(v => v > -8 ? 1 : 0), shut = morph(morph(z, true), false);
  let h = z.map((v, i) => inside[i] ? Math.max(v, shut[i]) : 0), w = Float32Array.from(inside);
  for (let n = 0; n < soft; n++) { h = blur(h, W, H); w = blur(w, W, H); }
  h = h.map((v, i) => w[i] > 1e-4 ? v / w[i] : 0);
  const slope = new Float32Array(W * H * 2);
  for (let y = 1; y < H - 1; y++) for (let x = 1; x < W - 1; x++) {
    const i = y * W + x, gx = (h[i + 1] - h[i - 1]) / (2 * STEP), gy = (h[i + W] - h[i - W]) / (2 * STEP), l = Math.hypot(gx, gy, 1);
    slope[i * 2] = -gx / l; slope[i * 2 + 1] = -gy / l;
  }
  return {slope, height: h};
}

/** How high the buttons stand, for the shadows they throw; softened a little so that a shadow's edge is smooth. */
export const rise = triangles => blur(blur(heights(triangles, W * 2, H * 2, STEP / 2).map(v => Math.max(v, 0)), W * 2, H * 2), W * 2, H * 2);

export const circle = (x, y, r, n = 40) => Array.from({length: n}, (_, i) => [x + r * Math.cos(i * 2 * Math.PI / n), y + r * Math.sin(i * 2 * Math.PI / n)]);

/** A convex outline stood up from z0 to z1, its rim rounded by `bevel` (both rims with `both`). */
export function extrude(line, z0, z1, bevel = .04, both = false) {
  const c = [0, 1].map(k => line.reduce((t, p) => t + p[k], 0) / line.length);
  const size = Math.min(...line.map(p => Math.hypot(p[0] - c[0], p[1] - c[1])));
  const ring = (g, z) => line.map(p => { const f = 1 - Math.min(.9, g / size); return [c[0] + (p[0] - c[0]) * f, c[1] + (p[1] - c[1]) * f, z]; });
  const rim = [0, 1, 2, 3].map(k => k * Math.PI / 6).map(a => [bevel * (1 - Math.cos(a)), bevel * Math.sin(a)]);
  const rings = [...(both ? [...rim].reverse().map(([g, s]) => ring(g, z0 + bevel - s)) : [ring(0, z0)]), ...rim.map(([g, s]) => ring(g, z1 - bevel + s))];
  const out = [], n = line.length;
  for (let r = 0; r + 1 < rings.length; r++) for (let i = 0; i < n; i++) { const [a, b] = [rings[r], rings[r + 1]], j = (i + 1) % n; out.push([a[i], a[j], b[j]], [a[i], b[j], b[i]]); }
  const top = rings.at(-1), low = rings[0];
  for (let i = 0; i < n; i++) { const j = (i + 1) % n; out.push([[...c, z1], top[i], top[j]]); if (both) out.push([[...c, z0], low[j], low[i]]); }
  return out;
}

/** A shape turned round the z axis: `profile` is [radius, z] from the outside in. */
export function turned(x, y, profile, n = 40) {
  const out = [], ring = ([r, z]) => circle(x, y, r, n).map(p => [...p, z]);
  for (let k = 0; k + 1 < profile.length; k++) {
    const a = ring(profile[k]), b = ring(profile[k + 1]);
    for (let i = 0; i < n; i++) { const j = (i + 1) % n; out.push([a[i], a[j], b[j]], [a[i], b[j], b[i]]); }
  }
  return out;
}

/** Any outline made a solid with round edges: `half` thick each way, its middle at `middle(x, y)`. */
export function solid(line, {half, round, middle = () => 0, step = .08}) {
  const lo = [0, 1].map(k => Math.min(...line.map(p => p[k])) - .3), hi = [0, 1].map(k => Math.max(...line.map(p => p[k])) + .3);
  const nx = Math.ceil((hi[0] - lo[0]) / step) + 1, ny = Math.ceil((hi[1] - lo[1]) / step) + 1, far = new Float32Array(nx * ny), mid = new Float32Array(nx * ny);
  for (let j = 0; j < ny; j++) for (let i = 0; i < nx; i++) {
    const x = lo[0] + i * step, y = lo[1] + j * step; let d = 1e9, inside = false;
    for (let k = 0; k < line.length; k++) {
      const [ax, ay] = line[k], [bx, by] = line[(k + 1) % line.length], ex = bx - ax, ey = by - ay, t = Math.max(0, Math.min(1, ((x - ax) * ex + (y - ay) * ey) / (ex * ex + ey * ey)));
      d = Math.min(d, Math.hypot(x - ax - t * ex, y - ay - t * ey));
      if (ay > y !== by > y && x < (y - ay) * ex / ey + ax) inside = !inside;
    }
    far[j * nx + i] = inside ? -d : d; mid[j * nx + i] = middle(x, y);
  }
  const z0 = Math.min(...mid) - half - .2, nz = Math.ceil((Math.max(...mid) + half + .2 - z0) / step) + 1;
  const f = new Float32Array(nx * ny * nz), at = (i, j, k) => k * nx * ny + j * nx + i;
  for (let k = 0; k < nz; k++) for (let i = 0; i < nx * ny; i++) {
    const a = far[i] + round, b = Math.abs(z0 + k * step - mid[i]) - half + round;
    f[k * nx * ny + i] = Math.hypot(Math.max(a, 0), Math.max(b, 0)) + Math.min(Math.max(a, b), 0) - round;
  }
  // Surface nets: a point in every cell the surface crosses, a face for every edge that it cuts.
  const id = new Int32Array(f.length).fill(-1), v = [], idx = [];
  for (let k = 0; k + 1 < nz; k++) for (let j = 0; j + 1 < ny; j++) for (let i = 0; i + 1 < nx; i++) {
    const s = [0, 0, 0]; let n = 0;
    const val = c => f[at(i + (c & 1), j + (c >> 1 & 1), k + (c >> 2))];
    for (let c = 0; c < 8; c++) for (const b of [1, 2, 4]) if (!(c & b)) { const p = val(c), q = val(c | b); if (p < 0 !== q < 0) { const t = p / (p - q); s[0] += (c & 1) + (b === 1 ? t : 0); s[1] += (c >> 1 & 1) + (b === 2 ? t : 0); s[2] += (c >> 2) + (b === 4 ? t : 0); n++; } }
    if (n) { id[at(i, j, k)] = v.length / 3; v.push(lo[0] + (i + s[0] / n) * step, lo[1] + (j + s[1] / n) * step, z0 + (k + s[2] / n) * step); }
  }
  for (let k = 1; k + 1 < nz; k++) for (let j = 1; j + 1 < ny; j++) for (let i = 1; i + 1 < nx; i++) {
    const p = f[at(i, j, k)] < 0;
    for (const [q, cells] of [[at(i + 1, j, k), [[0, -1, -1], [0, 0, -1], [0, 0, 0], [0, -1, 0]]], [at(i, j + 1, k), [[-1, 0, -1], [-1, 0, 0], [0, 0, 0], [0, 0, -1]]], [at(i, j, k + 1), [[-1, -1, 0], [0, -1, 0], [0, 0, 0], [-1, 0, 0]]]]) {
      if (p === f[q] < 0) continue;
      const e = cells.map(([a, b, c]) => id[at(i + a, j + b, k + c)]);
      if (p) idx.push(e[0], e[1], e[2], e[0], e[2], e[3]); else idx.push(e[0], e[2], e[1], e[0], e[3], e[2]);
    }
  }
  const points = Array.from({length: v.length / 3}, (_, i) => v.slice(i * 3, i * 3 + 3)), faces = [];
  for (let i = 0; i < idx.length; i += 3) faces.push(idx.slice(i, i + 3));
  return {all: faces.map(t => t.map(i => points[i])), less: fewer(points, faces, 3200, .0015)};
}

/** About `most` triangles that keep the shape of all `faces` (indices of `points`), within `far` of the whole's size. */
export function fewer(points, faces, most, far = .02) {
  const [few] = MS.simplify(new Uint32Array(faces.flat()), new Float32Array(points.flat()), 3, Math.min(most, faces.length) * 3, far, []);
  return Array.from({length: few.length / 3}, (_, i) => [0, 1, 2].map(k => points[few[i * 3 + k]]));
}

/** Triangles cut in two along the line where `side(x, y)` is 0: those where it is above, and the rest. */
export function divide(triangles, side) {
  const above = [], below = [];
  for (const t of triangles) {
    const s = t.map(p => side(p[0], p[1])), over = s.filter(v => v > 0).length;
    if (over === 3) { above.push(t); continue; }
    if (!over) { below.push(t); continue; }
    const k = s.findIndex(v => v > 0 === (over === 1)), [a, b, c] = [0, 1, 2].map(i => t[(k + i) % 3]), [u, v, w] = [0, 1, 2].map(i => s[(k + i) % 3]);
    const mix = (p, q, m, n) => p.map((x, i) => x + (q[i] - x) * m / (m - n)), ab = mix(a, b, u, v), ac = mix(a, c, u, w), [one, two] = over === 1 ? [above, below] : [below, above];
    one.push([a, ab, ac]); two.push([ab, b, c], [ab, c, ac]);
  }
  return [above, below];
}

/** The outline of `triangles` seen from the front, by how far it is from the middle in every direction; small notches are closed. */
export function silhouette(triangles, count = 240) {
  const step = .02, w = 560, h = 400, z = heights(triangles, w, h, step), far = [];
  for (let i = 0; i < count; i++) {
    const a = i * 2 * Math.PI / count, c = Math.cos(a), s = Math.sin(a); let r = 5.59;
    for (; r > 0; r -= step / 2) { const x = Math.round(r * c / step + w / 2), y = Math.round(r * s / step + h / 2); if (x >= 0 && y >= 0 && x < w && y < h && z[y * w + x] > -8) break; }
    far.push(r);
  }
  const near = (i, n) => Array.from({length: 2 * n + 1}, (_, k) => far[(i + k - n + count) % count]);
  const middle = far.map((_, i) => near(i, 3).sort((a, b) => a - b)[3]);
  return middle.map((_, i) => { const r = (middle[(i + count - 1) % count] + 2 * middle[i] + middle[(i + 1) % count]) / 4, a = i * 2 * Math.PI / count; return [r * Math.cos(a), r * Math.sin(a)]; });
}

/** A smooth closed curve through `points`; one with a third value of 1 is a corner. */
export function curve(points, steps = 8) {
  const out = [], n = points.length, get = i => points[(i + n) % n];
  for (let i = 0; i < n; i++) {
    const [a, p, q, b] = [-1, 0, 1, 2].map(k => get(i + k)), t = (u, v, corner, one) => corner ? [(one[0]) / 3, (one[1]) / 3] : [(v[0] - u[0]) / 6, (v[1] - u[1]) / 6];
    const line = [q[0] - p[0], q[1] - p[1]], m = t(a, q, p[2], line), k = t(p, b, q[2], line), c1 = [p[0] + m[0], p[1] + m[1]], c2 = [q[0] - k[0], q[1] - k[1]];
    for (let e = 0; e < steps; e++) { const s = e / steps, r = 1 - s; out.push([0, 1].map(x => r * r * r * p[x] + 3 * r * r * s * c1[x] + 3 * r * s * s * c2[x] + s * s * s * q[x])); }
  }
  const area = out.reduce((s, p, i) => { const q = out[(i + 1) % out.length]; return s + p[0] * q[1] - q[0] * p[1]; }, 0);
  return area < 0 ? out.reverse() : out;
}

/** Straight sides with rounded corners, counter-clockwise. */
export function rounded(points, r, steps = 5) {
  const out = [], n = points.length;
  for (let i = 0; i < n; i++) {
    const p = points[i], to = q => { const d = [q[0] - p[0], q[1] - p[1]], l = Math.hypot(...d), k = Math.min(r, l / 2.02) / l; return [p[0] + d[0] * k, p[1] + d[1] * k]; }, a = to(points[(i + n - 1) % n]), b = to(points[(i + 1) % n]);
    for (let e = 0; e <= steps; e++) { const s = e / steps, u = 1 - s; out.push([0, 1].map(k => u * u * a[k] + 2 * u * s * p[k] + s * s * b[k])); }
  }
  return out;
}
export const box = (x, y, w, h, r, degrees = 0) => { const a = degrees * Math.PI / 180; return rounded([[-w / 2, -h / 2], [w / 2, -h / 2], [w / 2, h / 2], [-w / 2, h / 2]], r).map(([u, v]) => [x + u * Math.cos(a) - v * Math.sin(a), y + u * Math.sin(a) + v * Math.cos(a)]); };

/** The outline round `points` (convex), counter-clockwise. */
export function hull(points) {
  const p = points.map(q => [q[0], q[1]]).sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  const half = a => { const o = []; for (const q of a) { while (o.length > 1 && (o.at(-1)[0] - o.at(-2)[0]) * (q[1] - o.at(-2)[1]) - (o.at(-1)[1] - o.at(-2)[1]) * (q[0] - o.at(-2)[0]) <= 1e-6) o.pop(); o.push(q); } return o.slice(0, -1); };
  return [...half(p), ...half([...p].reverse())];
}
