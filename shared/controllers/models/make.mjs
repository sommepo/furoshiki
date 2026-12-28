// Makes pads.bin: every controller's model, as both programs draw it. See README.md.
//   node make.mjs FOLDER   (it has the .glb files that README.md lists)
import fs from 'fs';
import {W, H, STEP, cross, unit, heights, surface, rise} from './shape.mjs';
import {PADS} from './pads.mjs';

const move = (parts, f) => { for (const p of Object.values(parts)) { p.all = p.all.map(t => t.map(f)); p.less = p.less.map(t => t.map(f)); } };

/** What a part is to the programs: 0 a round thing, 1 the case, 2 a button's flat face, 3 a shoulder button, 4 the case of a flat handheld. */
const kind = (id, name) => /^(body|grip|plate)$/.test(name) ? (/^(psp|vita)$/.test(id) ? 4 : 1) : /^([lr]3|stick|neck|lid|hinge|screen9)$/.test(name) ? 0 : /^[lr][12]$/.test(name) ? 3 : 2;

function pack(id, parts, map, back) {
  const names = Object.keys(parts).filter(n => parts[n].less.length).sort((a, b) => (b === 'body') - (a === 'body'));
  // All in one frame, about ten units wide.
  const verts = [], seen = new Map(), idx = [], head = [];
  for (const name of names) {
    const first = idx.length, {less} = parts[name], round = new Map(), key = p => p.map(x => Math.round(x * 1000)).join();
    for (const t of less) { const n = cross(...t); for (const p of t) (round.get(key(p)) ?? round.set(key(p), []).get(key(p))).push(n); }
    const lo = [9e9, 9e9, 9e9], hi = [-9e9, -9e9, -9e9];
    for (const t of less) {
      const f = unit(cross(...t));
      if (!cross(...t).some(x => Math.abs(x) > 1e-9)) continue;
      for (const p of t) {
        let n = [0, 0, 0];
        for (const q of round.get(key(p))) { const u = unit(q); if (u[0] * f[0] + u[1] * f[1] + u[2] * f[2] > .6) n = n.map((x, k) => x + q[k]); }
        // Small steps in the front of a ready-made case are no part of its shape.
        n = name === 'body' && map.front?.(...back.to(p[0], p[1]), p[2] / back.scale) ? [0, 0, 1] : unit(n);
        p.forEach((x, k) => { lo[k] = Math.min(lo[k], x); hi[k] = Math.max(hi[k], x); });
        const v = [...p.map(x => Math.round(x * 3000)), ...n.map(x => Math.round(x * 127))], k = v.join();
        if (!seen.has(k)) { seen.set(k, verts.length); verts.push(v); }
        idx.push(seen.get(k));
      }
    }
    head.push({name, kind: kind(id, name), first, count: idx.length - first, lo, hi});
  }
  if (verts.length > 65535) throw new Error(id + ' has too many points');
  let z = heights(parts.body.all, W, H, STEP);
  if (map.level) z = z.map((v, i) => v < -8 ? v : back.scale * map.level(...back.to((i % W - W / 2) * STEP, (Math.floor(i / W) - H / 2) * STEP), v / back.scale));
  const {slope, height} = surface(z, map);
  const up = rise(names.filter(n => !/^(body|grip|plate|screen\d*|lid|hinge|[lr][12])$/.test(n)).flatMap(n => parts[n].less));
  const text = (s, n) => { const b = Buffer.alloc(n); b.write(s); return b; };
  const i16 = a => Buffer.from(Int16Array.from(a, x => Math.round(x)).buffer), u32 = a => Buffer.from(Uint32Array.from(a).buffer);
  const body = Buffer.concat([
    ...head.map(p => Buffer.concat([text(p.name, 12), u32([p.kind, p.first, p.count]), i16([...p.lo, ...p.hi].map(x => x * 3000))])),
    i16(verts.flatMap(v => v.slice(0, 3))), Buffer.from(Int8Array.from(verts.flatMap(v => v.slice(3))).buffer), Buffer.from(Uint16Array.from(idx).buffer),
    Buffer.from(Int8Array.from(slope, x => Math.round(x * 127)).buffer), Buffer.from(Int8Array.from(height, x => Math.round(Math.max(-2, Math.min(2, x)) * 63)).buffer),
    Buffer.from(Uint8Array.from(up, x => Math.round(Math.min(2.5, x) * 100))),
  ]);
  console.log(id.padEnd(11), String(idx.length / 3).padStart(6), 'triangles', String(verts.length).padStart(6), 'points', (body.length / 1024).toFixed(0).padStart(5), 'KB ', names.join(' '));
  return Buffer.concat([text(id, 12), u32([head.length, verts.length, idx.length, body.length]), body]);
}

const blocks = Object.entries(PADS).map(([id, make]) => {
  const {parts, map, tall = 6.4} = make(process.argv[2]);
  // To one frame: the middle of the picture at 0, 0 and no part outside 10 by `tall`.
  const p = Object.values(parts).flatMap(q => q.less).flat(), lo = [0, 1].map(k => p.reduce((m, v) => Math.min(m, v[k]), 9e9)), hi = [0, 1].map(k => p.reduce((m, v) => Math.max(m, v[k]), -9e9));
  const scale = Math.min(10 / (hi[0] - lo[0]), tall / (hi[1] - lo[1])), mid = lo.map((x, k) => (x + hi[k]) / 2);
  move(parts, v => [(v[0] - mid[0]) * scale, (v[1] - mid[1]) * scale, v[2] * scale]);
  return pack(id, parts, map, {scale, to: (x, y) => [x / scale + mid[0], y / scale + mid[1]]});
});
const file = Buffer.concat([Buffer.from('FPAD'), Buffer.from(Uint32Array.from([1, blocks.length]).buffer), ...blocks]);
fs.writeFileSync(new URL('../pads.bin', import.meta.url), file);
console.log('pads.bin', (file.length / 1024).toFixed(0), 'KB');
