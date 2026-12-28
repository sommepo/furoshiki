// Reads the shapes of a .glb file: its points without repeats, and its joined pieces.
import fs from 'fs';

/** `turn` is in degrees round x and then y, `width` the model's width afterwards, its middle at 0. A piece has its triangles `t` (indices), middle `c` and size `s`. */
export function load(file, {turn: [rx, ry] = [0, 0], width = 10, facing} = {}) {
  const b = fs.readFileSync(file), length = b.readUInt32LE(12), json = JSON.parse(b.toString('utf8', 20, 20 + length)), bin = b.subarray(28 + length);
  const times = (a, c) => { const o = Array(16).fill(0); for (let i = 0; i < 4; i++) for (let k = 0; k < 4; k++) for (let n = 0; n < 4; n++) o[k * 4 + i] += a[n * 4 + i] * c[k * 4 + n]; return o; };
  const numbers = i => {
    const a = json.accessors[i], v = json.bufferViews[a.bufferView], n = {SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4}[a.type], size = {5121: 1, 5123: 2, 5125: 4, 5126: 4}[a.componentType];
    const stride = v.byteStride || n * size, from = (v.byteOffset || 0) + (a.byteOffset || 0), o = [];
    for (let q = 0; q < a.count; q++) for (let k = 0; k < n; k++) { const p = from + q * stride + k * size; o.push(a.componentType === 5126 ? bin.readFloatLE(p) : size === 1 ? bin[p] : size === 2 ? bin.readUInt16LE(p) : bin.readUInt32LE(p)); }
    return o;
  };
  const P = [], I = [];
  const walk = (n, m) => {
    const d = json.nodes[n]; let l = d.matrix;
    if (!l) {
      const [t, [x, y, z, w], s] = [d.translation || [0, 0, 0], d.rotation || [0, 0, 0, 1], d.scale || [1, 1, 1]];
      l = [(1 - 2 * (y * y + z * z)) * s[0], 2 * (x * y + z * w) * s[0], 2 * (x * z - y * w) * s[0], 0, 2 * (x * y - z * w) * s[1], (1 - 2 * (x * x + z * z)) * s[1], 2 * (y * z + x * w) * s[1], 0, 2 * (x * z + y * w) * s[2], 2 * (y * z - x * w) * s[2], (1 - 2 * (x * x + y * y)) * s[2], 0, ...t, 1];
    }
    m = times(m, l);
    if (d.mesh != null) for (const p of json.meshes[d.mesh].primitives) {
      const v = numbers(p.attributes.POSITION), base = P.length;
      for (let i = 0; i < v.length; i += 3) P.push([0, 1, 2].map(k => m[k] * v[i] + m[k + 4] * v[i + 1] + m[k + 8] * v[i + 2] + m[k + 12]));
      for (const k of p.indices != null ? numbers(p.indices) : Array.from({length: v.length / 3}, (_, i) => i)) I.push(k + base);
    }
    for (const c of d.children || []) walk(c, m);
  };
  for (const n of json.scenes[json.scene || 0].nodes) walk(n, [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);
  const rad = Math.PI / 180, [cx, sx, cy, sy] = [Math.cos(rx * rad), Math.sin(rx * rad), Math.cos(ry * rad), Math.sin(ry * rad)];
  for (const p of P) { let [x, y, z] = p; [y, z] = [y * cx - z * sx, y * sx + z * cx]; [x, z] = [x * cy + z * sy, z * cy - x * sy]; p.splice(0, 3, x, y, z); }
  const box = points => points.reduce(([lo, hi], p) => { for (let k = 0; k < 3; k++) { if (p[k] < lo[k]) lo[k] = p[k]; if (p[k] > hi[k]) hi[k] = p[k]; } return [lo, hi]; }, [[1e9, 1e9, 1e9], [-1e9, -1e9, -1e9]]);
  const [lo, hi] = box(P), scale = width / (hi[0] - lo[0]), seen = new Map(), V = [], to = [];
  for (const p of P) { const q = p.map((x, k) => (x - (lo[k] + hi[k]) / 2) * scale), key = q.map(x => Math.round(x * 2000)).join(); if (!seen.has(key)) { seen.set(key, V.length); V.push(q); } to.push(seen.get(key)); }
  if (facing) for (const p of V) p.splice(0, 3, ...facing.map(a => a[0] * p[0] + a[1] * p[1] + a[2] * p[2]));
  const T = []; for (let i = 0; i < I.length; i += 3) { const t = [0, 1, 2].map(k => to[I[i + k]]); if (new Set(t).size === 3) T.push(t); }
  const up = V.map((_, i) => i), find = a => { while (up[a] !== a) a = up[a] = up[up[a]]; return a; };
  for (const t of T) { up[find(t[1])] = find(t[0]); up[find(t[2])] = find(t[0]); }
  const pieces = new Map(); for (const t of T) { const r = find(t[0]); (pieces.get(r) ?? pieces.set(r, []).get(r)).push(t); }
  return {points: V, pieces: [...pieces.values()].map(t => { const [lo, hi] = box(t.flat().map(i => V[i])); return {t, c: lo.map((x, k) => (x + hi[k]) / 2), s: lo.map((x, k) => hi[k] - x)}; })};
}
