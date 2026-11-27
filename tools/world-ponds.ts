// Pond test world (docs/030 G-625, G-626, docs/059 D-039): an 8192 m generated world with ponds past 2048 m, a pond
// across a 256 m sea tile / 2048 m region seam, a pond within 1 m of a tile edge and a sea coast past 2048 m, so the
// pond surface and the routing water grid can be proved in the moved window. Generated Atlas test world only.
//
// Pond record 0x707CA200 (instance = pond index 0..n-1; group 0). Layout read from the loader 0xB63340 and its readers
// 0xB62650 / 0xB62000 / 0xB5DA80 / 0x7D9760 [verified, Ghidra on the Steam 1.67 copy, 2026-11-27]; every EA pond record
// we have (Bridgeport 6, Isla Paradiso 1) parses to its last byte [verified, `parse` below]:
//   u16 version, f32 water height, s32 rect x0 z0 x1 z1 (world metres), version >= 5: f32 seed x z
//   u32 geometry version g; g > 1: u32 vertex count (a multiple of 3), per vertex s16 x, s16 z, s16 a, s16 w, u8 x 3
//     (world position = x / w, z / w; EA writes w = 4; a and the bytes not decoded [inferred: shading data])
//   g > 2: u32 node count, per node f32 rect x0 z0 x1 z1, u8 x 3, u32, u32 x 4 (child or neighbour indices);
//     u32 row count, per row u32 n + n u32 (the cell lookup over the rect: indices only)
// Pond count: layer 0x90624C1B u32 at +18 (Isla Paradiso 1, Sunset Valley 0, Bridgeport 6) [inferred-strong: 3 of 3
// worlds, the loop at 0xC6AEB0 runs to a count it gets from its caller, not read further].
//
// A moved pond is the EA source pond shifted by whole metres: rect, seed, vertices (x += dx * w) and node rects move,
// indices stay, the water height and the terrain under the rect move by one height offset, so the stored surface and
// lookup still match the terrain they were built on (EA's rebuild 0xB61E50 reads that terrain, G-625). Around the
// rect a 16 m ramp joins the copied terrain to the world's flat height. The sea level is lowered so no pond terrain is
// under it; a coast basin below the sea level past 2048 m gives sea tiles with vertices there.
//
// Usage: node tools/world-ponds.ts build <base 8192 m world> <pond source world> <out.world> [--source-pond 3]
//          base: AtlasStrip_8192.world (docs/026 §9.3); source: an EA world with ponds (Bridgeport.world pond 3)
//        node tools/world-ponds.ts check <out.world>     reads the world back: exit 1 when a pond or the coast is not in it
//        node tools/world-ponds.ts --self-check           synthetic worlds, no game data
import assert from 'node:assert/strict';
import { readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { parseArgs } from 'node:util';
import { pondWarnings, T_POND, T_SEA } from './world-empty.ts';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const load = (f: string) => import(pathToFileURL(join(S3M, 'tools', f)).href);
const wg = await load('world-gen.ts'), dbpf = await load('dbpf.ts');
const T = wg.T as Record<string, number>;
const RAMP = 16, LAYER_PONDS = 18, SHORT_MAX = 8191.5;

export type Pond = {
  version: number; water: number; rect: number[]; seed: number[]; geom: number;
  verts: { x: number; z: number; a: number; w: number; rest: Buffer }[];
  nodes: { rect: number[]; b: Buffer; u: number; links: number[] }[] | null; rows: number[][];
};
export function parsePond(b: Buffer): Pond {
  let o = 0;
  const need = (n: number) => { if (o + n > b.length) throw new Error(`pond record ends at ${b.length}, wants ${o + n}`); };
  const u16 = () => { need(2); const v = b.readUInt16LE(o); o += 2; return v; }, s16 = () => { need(2); const v = b.readInt16LE(o); o += 2; return v; };
  const u32 = () => { need(4); const v = b.readUInt32LE(o); o += 4; return v; }, s32 = () => { need(4); const v = b.readInt32LE(o); o += 4; return v; };
  const f32 = () => { need(4); const v = b.readFloatLE(o); o += 4; return v; }, raw = (n: number) => { need(n); const v = Buffer.from(b.subarray(o, o + n)); o += n; return v; };
  const version = u16(), water = f32(), rect = [s32(), s32(), s32(), s32()], seed = version >= 5 ? [f32(), f32()] : [];
  const geom = u32(), verts: Pond['verts'] = [], rows: number[][] = [];
  let nodes: Pond['nodes'] = null;
  if (geom > 1) {
    const n = u32(); if (n % 3) throw new Error(`pond vertex count ${n} is not a multiple of 3`);
    for (let i = 0; i < n; i++) verts.push({ x: s16(), z: s16(), a: s16(), w: s16(), rest: raw(3) });
  }
  if (geom > 2) {
    const n = u32(); if (n > 1 << 20) throw new Error(`pond with ${n} nodes`);
    nodes = [];
    for (let i = 0; i < n; i++) nodes.push({ rect: [f32(), f32(), f32(), f32()], b: raw(3), u: u32(), links: [u32(), u32(), u32(), u32()] });
    const r = u32(); if (r > 1 << 16) throw new Error(`pond with ${r} lookup rows`);
    for (let i = 0; i < r; i++) { const k = u32(); rows.push(Array.from({ length: k }, () => u32())); }
  }
  if (o !== b.length) throw new Error(`pond record: ${b.length - o} bytes after the last field`);
  return { version, water, rect, seed, geom, verts, nodes, rows };
}
export function writePond(p: Pond): Buffer {
  const out: Buffer[] = [], put = (n: number, f: (b: Buffer) => void) => { const b = Buffer.alloc(n); f(b); out.push(b); };
  put(2, b => b.writeUInt16LE(p.version)); put(4, b => b.writeFloatLE(p.water)); for (const v of p.rect) put(4, b => b.writeInt32LE(v));
  if (p.version >= 5) for (const v of p.seed) put(4, b => b.writeFloatLE(v));
  put(4, b => b.writeUInt32LE(p.geom));
  if (p.geom > 1) { put(4, b => b.writeUInt32LE(p.verts.length)); for (const v of p.verts) { put(8, b => { b.writeInt16LE(v.x); b.writeInt16LE(v.z, 2); b.writeInt16LE(v.a, 4); b.writeInt16LE(v.w, 6); }); out.push(v.rest); } }
  if (p.geom > 2) {
    const nodes = p.nodes ?? [];
    put(4, b => b.writeUInt32LE(nodes.length));
    for (const n of nodes) { for (const v of n.rect) put(4, b => b.writeFloatLE(v)); out.push(n.b); put(4, b => b.writeUInt32LE(n.u)); for (const v of n.links) put(4, b => b.writeUInt32LE(v)); }
    put(4, b => b.writeUInt32LE(p.rows.length)); for (const r of p.rows) { put(4, b => b.writeUInt32LE(r.length)); for (const v of r) put(4, b => b.writeUInt32LE(v)); }
  }
  return Buffer.concat(out);
}
// world-space extent of the water vertices: [x0, z0, x1, z1]
export const vertBox = (p: Pond) => p.verts.reduce((m, v) => [Math.min(m[0], v.x / v.w), Math.min(m[1], v.z / v.w), Math.max(m[2], v.x / v.w), Math.max(m[3], v.z / v.w)], [Infinity, Infinity, -Infinity, -Infinity]);
// whole-metre shift; dy moves the water height. Refuses a vertex that would not fit its signed short.
export function shiftPond(p: Pond, dx: number, dz: number, dy: number): Pond {
  if (!Number.isInteger(dx) || !Number.isInteger(dz)) throw new Error('pond shift must be whole metres');
  const fit = (v: number) => { if (v < -32768 || v > 32767) throw new Error(`pond vertex ${v} outside the signed short`); return v; };
  return {
    ...p, water: Math.fround(p.water + dy), rect: p.rect.map((v, i) => v + (i % 2 ? dz : dx)), seed: p.seed.map((v, i) => v + (i ? dz : dx)),
    verts: p.verts.map(v => ({ ...v, x: fit(v.x + dx * v.w), z: fit(v.z + dz * v.w) })),
    nodes: p.nodes && p.nodes.map(n => ({ ...n, rect: n.rect.map((v, i) => v + (i % 2 ? dz : dx)) })),
  };
}

// The test layout (8192 m, docs/030 G-625 / G-626). at = where the source rect's (x0, z0) corner goes.
// Window [0, 2048)^2 at load; slides (-256, 0) then (0, -256) bring x and z up to 2304 m into it.
export type Place = { name: string; at: [number, number]; why: string };
export const LAYOUT: Place[] = [
  { name: 'corner', at: [2096, 2112], why: 'fully past 2048 m on both axes (enters after both slides)' },
  { name: 'seam', at: [2008, 1100], why: 'water across x = 2048 m (256 m sea tile seam, 2048 m region seam, window edge at load)' },
  { name: 'edge', at: [2243, 600], why: 'water ends 1 m before the tile edge x = 2304 m (rect crosses it)' },
  { name: 'far', at: [6000, 6000], why: 'far past the window (stays outside it; whole-world load in range)' },
];
// coast basin past 2048 m: below the sea level inside, a ramp to the flat height at the outer box
export const COAST = { box: [2112, 1408, 2560, 1920], ramp: 32, floor: 2 };
export const SEA_LEVEL = 5;

type World = ReturnType<typeof wg.readWorld>;
const set = (r: any, data: Buffer) => { r.data = data; delete r.memSize; delete r.raw; };
function heights(w: World) {
  const r = w.get(T.height); if (!r) throw new Error('no heightmap');
  const b = Buffer.from(w.body(r) as Buffer), n = b.readUInt32LE(0), scale = b.readFloatLE(8);
  if (b.length !== 20 + n * b.readUInt32LE(4) * 2) throw new Error('heightmap size');
  return { r, b, n, scale, get: (x: number, z: number) => b.readUInt16LE(20 + 2 * (z * n + x)) * scale, raw: (x: number, z: number) => b.readUInt16LE(20 + 2 * (z * n + x)),
    put: (x: number, z: number, m: number) => b.writeUInt16LE(Math.max(0, Math.min(65535, Math.round(m / scale))), 20 + 2 * (z * n + x)) };
}

export function build(base: Buffer, source: Buffer, sourcePond = 3, layout = LAYOUT, coast = COAST, sea = SEA_LEVEL): { out: Buffer; log: string[] } {
  const w = wg.readWorld(base), src = wg.readWorld(source), log: string[] = [];
  if (w.res.some((r: any) => r.type === T_POND)) throw new Error('base world already has pond records');
  const pr = src.res.find((r: any) => r.type === T_POND && r.instance === BigInt(sourcePond)); if (!pr) throw new Error(`source has no pond ${sourcePond}`);
  const p = parsePond(src.body(pr) as Buffer), sh = heights(src), h = heights(w);
  const [rx0, rz0, rx1, rz1] = p.rect, flat = h.get(0, 0);
  const rim = Math.max(...[...Array(rx1 - rx0 + 1).keys()].flatMap(i => [sh.get(rx0 + i, rz0), sh.get(rx0 + i, rz1)]), ...[...Array(rz1 - rz0 + 1).keys()].flatMap(i => [sh.get(rx0, rz0 + i), sh.get(rx1, rz0 + i)]));
  const dy = flat - rim; let low = Infinity;
  for (let z = rz0; z <= rz1; z++) for (let x = rx0; x <= rx1; x++) low = Math.min(low, sh.get(x, z) + dy);
  if (low <= sea + 1) throw new Error(`pond terrain reaches ${low.toFixed(2)} m, not above the sea level ${sea} m + 1`);
  log.push(`source pond ${sourcePond}: rect (${p.rect.join(', ')}), water ${p.water.toFixed(2)} m, ${p.verts.length} vertices, ${p.nodes?.length ?? 0} nodes; height offset ${dy.toFixed(2)} m (rim ${rim.toFixed(2)} -> flat ${flat.toFixed(2)})`);
  const ponds: Pond[] = [];
  for (const [i, pl] of layout.entries()) {
    const dx = pl.at[0] - rx0, dz = pl.at[1] - rz0, q = shiftPond(p, dx, dz, dy);
    if (q.rect[0] - RAMP < 0 || q.rect[1] - RAMP < 0 || q.rect[2] + RAMP >= h.n || q.rect[3] + RAMP >= h.n) throw new Error(`pond ${pl.name} outside the world`);
    // ramp first, then the copied rect on top
    for (let z = q.rect[1] - RAMP; z <= q.rect[3] + RAMP; z++) for (let x = q.rect[0] - RAMP; x <= q.rect[2] + RAMP; x++) {
      const cx = Math.max(q.rect[0], Math.min(q.rect[2], x)), cz = Math.max(q.rect[1], Math.min(q.rect[3], z)), d = Math.max(Math.abs(x - cx), Math.abs(z - cz));
      const edge = sh.get(cx - dx, cz - dz) + dy; h.put(x, z, d ? edge + (flat - edge) * d / RAMP : edge);
    }
    ponds.push(q);
    w.res.push({ type: T_POND, group: 0, instance: BigInt(i), data: writePond(q) });
    const vb = vertBox(q);
    log.push(`pond ${i} ${pl.name}: rect (${q.rect.join(', ')}), seed (${q.seed.join(', ')}), water x ${vb[0]}..${vb[2]} z ${vb[1]}..${vb[3]}, height ${q.water.toFixed(3)} m: ${pl.why}`);
  }
  const [cx0, cz0, cx1, cz1] = coast.box;
  for (let z = cz0; z <= cz1; z++) for (let x = cx0; x <= cx1; x++) {
    const d = Math.min(x - cx0, cx1 - x, z - cz0, cz1 - z);
    h.put(x, z, d >= coast.ramp ? coast.floor : flat + (coast.floor - flat) * d / coast.ramp);
  }
  log.push(`coast basin x ${cx0}..${cx1} z ${cz0}..${cz1}: floor ${coast.floor} m, ${coast.ramp} m ramp to ${flat.toFixed(2)} m`);
  set(h.r, h.b);
  const layer = w.get(T.layer), lb = Buffer.from(w.body(layer) as Buffer); lb.writeUInt32LE(layout.length, LAYER_PONDS); set(layer, lb);
  const sr = w.res.find((r: any) => r.type === T_SEA); if (!sr) throw new Error('base world has no sea record');
  const sb = Buffer.from(w.body(sr) as Buffer); const was = sb.readFloatLE(2); sb.writeFloatLE(sea, 2); set(sr, sb);
  log.push(`layer pond count ${layout.length}; sea level ${was} -> ${sea} m`);
  return { out: dbpf.writePackage(w.res), log };
}

// Reads the written world back. Failed rules as text, empty = pass. expect: the ponds the build placed (from the source).
export function check(pkg: Buffer, source?: Buffer, sourcePond = 3, layout = LAYOUT, coast = COAST, sea = SEA_LEVEL): { bad: string[]; lines: string[] } {
  const w = wg.readWorld(pkg), bad: string[] = [], lines: string[] = [], h = heights(w);
  const recs = w.res.filter((r: any) => r.type === T_POND).sort((a: any, b: any) => Number(a.instance - b.instance));
  const lb = w.body(w.get(T.layer)) as Buffer;
  if (lb.readUInt32LE(LAYER_PONDS) !== recs.length) bad.push(`layer pond count ${lb.readUInt32LE(LAYER_PONDS)}, records ${recs.length}`);
  if (recs.length !== layout.length) bad.push(`${recs.length} pond records, want ${layout.length}`);
  const sp = source ? parsePond(wg.readWorld(source).body(wg.readWorld(source).res.find((r: any) => r.type === T_POND && r.instance === BigInt(sourcePond))) as Buffer) : null;
  const flat = h.get(0, 0);
  recs.forEach((r: any, i: number) => {
    if (r.instance !== BigInt(i) || r.group !== 0) bad.push(`pond record ${i}: instance ${r.instance} group ${r.group}`);
    let p: Pond; try { p = parsePond(w.body(r) as Buffer); } catch (e) { bad.push(`pond ${i}: ${(e as Error).message}`); return; }
    const pl = layout[i], vb = vertBox(p);
    if (pl && (p.rect[0] !== pl.at[0] || p.rect[1] !== pl.at[1])) bad.push(`pond ${i} ${pl.name}: rect corner (${p.rect[0]}, ${p.rect[1]}), want (${pl.at[0]}, ${pl.at[1]})`);
    if (vb[0] < p.rect[0] || vb[1] < p.rect[1] || vb[2] > p.rect[2] || vb[3] > p.rect[3]) bad.push(`pond ${i}: water outside its rect`);
    if (p.seed.length && (p.seed[0] < p.rect[0] || p.seed[0] > p.rect[2] || p.seed[1] < p.rect[1] || p.seed[1] > p.rect[3])) bad.push(`pond ${i}: seed outside its rect`);
    if (p.nodes?.some(n => n.rect[0] < p.rect[0] || n.rect[1] < p.rect[1] || n.rect[2] > p.rect[2] || n.rect[3] > p.rect[3])) bad.push(`pond ${i}: a node outside its rect`);
    if (Math.max(...p.rect, ...p.seed, vb[2], vb[3]) > SHORT_MAX) bad.push(`pond ${i}: past ${SHORT_MAX} m`);
    if (sp) {
      const dx = p.rect[0] - sp.rect[0], dz = p.rect[1] - sp.rect[1], dy = p.water - sp.water;
      const want = writePond(shiftPond(sp, dx, dz, dy));
      if (!want.equals(w.body(r) as Buffer)) bad.push(`pond ${i}: record is not the source pond moved by (${dx}, ${dz})`);
      // the terrain offset, read at the rect corner, must be the water height offset (one vertical move)
      const ss = heights(wg.readWorld(source!)), dt = h.get(p.rect[0], p.rect[1]) - ss.get(sp.rect[0], sp.rect[1]); let worst = 0;
      if (Math.abs(dt - dy) > 2 * Math.max(h.scale, ss.scale)) bad.push(`pond ${i}: water height moved by ${dy.toFixed(3)} m, terrain by ${dt.toFixed(3)} m`);
      for (let z = p.rect[1]; z <= p.rect[3]; z++) for (let x = p.rect[0]; x <= p.rect[2]; x++) worst = Math.max(worst, Math.abs(h.get(x, z) - (ss.get(x - dx, z - dz) + dt)));
      if (worst > 2 * h.scale) bad.push(`pond ${i}: terrain under the rect differs from the source by ${worst.toFixed(4)} m`);
    }
    // water height above the terrain somewhere under the water, and the terrain above the sea level
    let wet = 0, under = 0;
    for (let z = Math.ceil(vb[1]); z <= Math.floor(vb[3]); z++) for (let x = Math.ceil(vb[0]); x <= Math.floor(vb[2]); x++) { const t = h.get(x, z); if (t < p.water) wet++; if (t <= sea) under++; }
    if (!wet) bad.push(`pond ${i}: water height ${p.water} m is under the terrain everywhere`);
    if (under) bad.push(`pond ${i}: ${under} samples at or below the sea level`);
    lines.push(`pond ${i}${pl ? ' ' + pl.name : ''}: rect (${p.rect.join(', ')}), seed (${p.seed.join(', ')}), water x ${vb[0]}..${vb[2]} z ${vb[1]}..${vb[3]}, height ${p.water.toFixed(3)} m, ${p.verts.length} vertices, ${wet} wet samples`);
  });
  const sr = w.res.find((r: any) => r.type === T_SEA), level = sr ? (w.body(sr) as Buffer).readFloatLE(2) : NaN;
  if (level !== sea) bad.push(`sea level ${level}, want ${sea}`);
  const [cx0, cz0, cx1, cz1] = coast.box, mx = (cx0 + cx1) >> 1, mz = (cz0 + cz1) >> 1;
  if (!(h.get(mx, mz) < level)) bad.push(`coast basin centre (${mx}, ${mz}) at ${h.get(mx, mz)} m, not below the sea level`);
  if (Math.abs(h.get(cx0 - 1, mz) - flat) > h.scale) bad.push('coast basin leaks past its box');
  lines.push(`sea level ${level} m; coast basin centre (${mx}, ${mz}) at ${h.get(mx, mz).toFixed(2)} m; flat ${flat.toFixed(2)} m`);
  bad.push(...pondWarnings(pkg));
  return { bad, lines };
}

function selfCheck() {
  let n = 0; const ok = (c: boolean, m: string) => { assert.ok(c, m); n++; };
  // synthetic source pond: 3 vertices, 2 nodes, 2 rows; and a 1024 m base world with a sea record
  const src: Pond = { version: 5, water: 40, rect: [100, 200, 180, 280], seed: [140, 240], geom: 3,
    verts: [[120, 220], [160, 220], [140, 260]].map(([x, z], i) => ({ x: x * 4, z: z * 4, a: 100 * i - 7, w: 4, rest: Buffer.from([1, 2, 3 + i]) })),
    nodes: [{ rect: [100, 200, 140, 240], b: Buffer.from([0, 0, 0]), u: 0, links: [1, 2, 3, 4] }, { rect: [140.5, 240, 180, 280], b: Buffer.from([1, 0, 1]), u: 1, links: [-1 >>> 0, 0, 0, 0] }],
    rows: [[0, 9], [26, 39, 7]] };
  const rec = writePond(src);
  ok(parsePond(rec).verts.length === 3 && writePond(parsePond(rec)).equals(rec), 'round trip: parse then write gives the same bytes');
  assert.throws(() => parsePond(rec.subarray(0, rec.length - 1)), /ends at/); n++;
  assert.throws(() => parsePond(Buffer.concat([rec, Buffer.alloc(1)])), /1 bytes after/); n++;
  const v4 = writePond({ ...src, version: 4, seed: [], geom: 2, nodes: null, rows: [] });
  ok(parsePond(v4).seed.length === 0 && parsePond(v4).nodes === null, 'version 4: no seed; geometry 2: vertices only');
  const s = shiftPond(src, 1000, -50, 2.5);
  ok(s.rect.join() === '1100,150,1180,230' && s.seed.join() === '1140,190' && s.water === 42.5, 'shift: rect, seed and water height');
  ok(s.verts[0].x === 1120 * 4 && s.verts[0].z === 170 * 4 && s.verts[0].a === src.verts[0].a && s.nodes![1].rect.join() === '1140.5,190,1180,230' && s.nodes![0].links.join() === '1,2,3,4', 'shift: vertices x w, node rects; a, links kept');
  assert.throws(() => shiftPond(src, 0.5, 0, 0), /whole metres/); n++;
  assert.throws(() => shiftPond(src, 8100, 0, 0), /signed short/); n++;
  const S = 1024, mk = (h0: number) => { const hm = Buffer.alloc(20 + (S + 1) ** 2 * 2); hm.writeUInt32LE(S + 1, 0); hm.writeUInt32LE(S + 1, 4); hm.writeFloatLE(1 / 512, 8); hm.writeFloatLE(1, 12); hm.writeUInt32LE(1, 16); for (let i = 0; i < (S + 1) ** 2; i++) hm.writeUInt16LE(h0, 20 + 2 * i); return hm; };
  const lay = Buffer.alloc(39); lay.writeUInt16LE(14, 0); lay.writeUInt32LE(S, 10); lay.writeUInt32LE(S, 14);
  const sea = Buffer.alloc(16); sea.writeUInt16LE(4, 0); sea.writeFloatLE(10, 2);
  const srcHm = mk(0), srcPkgHm = Buffer.from(srcHm); const sn = S + 1;
  for (let z = 0; z <= S; z++) for (let x = 0; x <= S; x++) srcPkgHm.writeUInt16LE(Math.round((36 + ((x - 140) ** 2 + (z - 240) ** 2) / 400) * 512) & 0xffff, 20 + 2 * (z * sn + x));
  const srcPkg = dbpf.writePackage([{ type: T.layer, group: 0, instance: 1n, data: lay }, { type: T.height, group: 0, instance: 1n, data: srcPkgHm }, { type: T_POND, group: 0, instance: 3n, data: rec }]);
  const base = dbpf.writePackage([{ type: T.layer, group: 0, instance: 1n, data: lay }, { type: T.height, group: 0, instance: 1n, data: mk(30 * 512) }, { type: T_SEA, group: 0, instance: 1n, data: sea }]);
  const layout: Place[] = [{ name: 'a', at: [600, 600], why: 't' }, { name: 'b', at: [312, 700], why: 't' }], coast = { box: [800, 100, 1000, 400], ramp: 20, floor: 2 };
  const r = build(base, srcPkg, 3, layout, coast, 5), c = check(r.out, srcPkg, 3, layout, coast, 5);
  ok(c.bad.length === 0, `build then check: pass (${c.bad.join('; ')})`);
  ok(c.lines.length === 3 && /^pond 0 a: rect \(600, 600, 680, 680\), seed \(640, 640\)/.test(c.lines[0]) && /^pond 1 b: rect \(312, 700, 392, 780\)/.test(c.lines[1]), 'check lines name each pond by place');
  const rw = wg.readWorld(r.out);
  ok((rw.body(rw.get(T.layer)) as Buffer).readUInt32LE(18) === 2 && (rw.body(rw.res.find((x: any) => x.type === T_SEA)) as Buffer).readFloatLE(2) === 5, 'layer pond count 2, sea level 5');
  // mutations: each must be caught by check
  const mutate = (f: (res: any[], m: World) => void) => { const m = wg.readWorld(r.out); f(m.res, m); return check(dbpf.writePackage(m.res), srcPkg, 3, layout, coast, 5).bad; };
  const pondOf = (res: any[], i: number) => res.find(x => x.type === T_POND && x.instance === BigInt(i));
  ok(mutate((res, m) => { const p = pondOf(res, 0), b = Buffer.from(m.body(p)); b.writeFloatLE(41, 2); set(p, b); }).some(l => /pond 0: water height moved by/.test(l)), 'mutation: water height changed is caught');
  ok(mutate((res, m) => { const p = pondOf(res, 1), q = parsePond(m.body(p)); q.verts[0].x += 4; set(p, writePond(q)); }).some(l => /pond 1: record is not/.test(l)), 'mutation: one vertex moved is caught');
  ok(mutate(res => { res.splice(res.indexOf(pondOf(res, 1)), 1); }).some(l => /layer pond count 2, records 1/.test(l)), 'mutation: a missing pond is caught');
  ok(mutate((res, m) => { const L = res.find(x => x.type === T.layer), b = Buffer.from(m.body(L)); b.writeUInt32LE(5, 18); set(L, b); }).some(l => /layer pond count 5/.test(l)), 'mutation: wrong layer count is caught');
  ok(mutate((res, m) => { const sr = res.find(x => x.type === T_SEA), b = Buffer.from(m.body(sr)); b.writeFloatLE(10, 2); set(sr, b); }).some(l => /sea level 10/.test(l)), 'mutation: sea level not lowered is caught');
  ok(mutate((res, m) => { const H = res.find(x => x.type === T.height), b = Buffer.from(m.body(H)); b.writeUInt16LE(30 * 512, 20 + 2 * (250 * sn + 900)); set(H, b); }).some(l => /coast basin centre/.test(l)), 'mutation: coast basin filled is caught');
  ok(mutate((res, m) => { const H = res.find(x => x.type === T.height), b = Buffer.from(m.body(H)); b.writeUInt16LE(0, 20 + 2 * (640 * sn + 640)); set(H, b); }).some(l => /pond 0: terrain under the rect differs/.test(l)), 'mutation: terrain under a pond changed is caught');
  ok(check(r.out, srcPkg, 3, [layout[1], layout[0]], coast, 5).bad.some(l => /rect corner/.test(l)), 'mutation: ponds in the wrong place are caught');
  assert.throws(() => build(r.out, srcPkg, 3, layout, coast, 5), /already has pond/); n++;
  assert.throws(() => build(base, srcPkg, 3, layout, coast, 25), /not above the sea level/); n++;
  assert.throws(() => build(base, srcPkg, 3, [{ name: 'x', at: [1000, 10], why: '' }], coast, 5), /outside the world/); n++;
  ok(LAYOUT.every(p => p.at.every(v => v + 80 < SHORT_MAX)) && LAYOUT.filter(p => p.at[0] > 2048 && p.at[1] > 2048).length >= 1, 'layout: a pond fully past 2048 m on both axes, all inside the short range');
  console.log(`world-ponds self-check OK (${n} checks)`);
}

if (process.argv[1]?.endsWith('world-ponds.ts')) {
  const { values, positionals: [cmd, a, b, c] } = parseArgs({ allowPositionals: true, options: { 'source-pond': { type: 'string', default: '3' }, source: { type: 'string' }, 'self-check': { type: 'boolean' } } });
  const sp = Number(values['source-pond']);
  if (values['self-check'] || !cmd) selfCheck();
  else if (cmd === 'build' && a && b && c) {
    const src = readFileSync(b), r = build(readFileSync(a), src, sp); writeFileSync(c, r.out);
    const k = check(r.out, src, sp);
    for (const l of [...r.log, `wrote ${c} (${(r.out.length / 1048576).toFixed(1)} MB)`, ...k.lines, k.bad.length ? `CHECK FAIL: ${k.bad.join('; ')}` : 'check OK']) console.log(l);
    if (k.bad.length) process.exit(1);
  } else if (cmd === 'check' && a) {
    const k = check(readFileSync(a), values.source ? readFileSync(values.source) : undefined, sp);
    for (const l of [...k.lines, k.bad.length ? `CHECK FAIL: ${k.bad.join('; ')}` : 'check OK']) console.log(l);
    if (k.bad.length) process.exit(1);
  } else { console.log('usage: node tools/world-ponds.ts build <base.world> <source.world> <out.world> [--source-pond 3] | check <file.world> [--source <source.world>] | --self-check'); process.exit(2); }
}
