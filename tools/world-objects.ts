// Object lists of a world (docs/047 CW-5, gap G-184): resource 0x4D1A5589, one per layer (instance = layer id, trees
// and decor) and one per lot (instance = lot id). Decoded far enough to move objects: the record heads and each record's
// transform. Bodies are patched in place, never re-serialised: the records hold u16 indices into the resource key table
// of the same instance (0x05ED1226 "REFS", group 0xF0B54D, docs/020 V-020-2) and component data that is not decoded,
// so a record cannot move to another list without a key-table remap (not built; a list moves whole).
//
// Layout [verified on file, Setra + Great Sunset Valley (MTS copies) and our CAW worlds, docs/047 §8.2]:
//   u32 20, u32 1, u32 0x02DC343F, u32 K, K x 12 bytes, u32 M, M x (u32 type, u32 c, c x 12 bytes), 32 bytes
//   (the lot's position and more in a lot list), u32 count, then count records back to back, then a trailer
//   (component table, "NOBJ" block). EA writes it in Lot_SaveObjectGroup 0xC6F520, one record per object through
//   Object_SaveRecord 0x939220 [verified decompile, s3 docs/25 row e].
//   Record: u64 object id, u32 10, u32 n, n x u32 component hash, 3 x u16 key-table index, then the components; the
//   first component is 0x54CB7EBB (transform) when the object has one (a few records hold one other component only): f32 x, y, z (world metres, y up), f32 qx, qy, qz, qw (unit),
//   u64 parent object id (0 = a root placed in the world; else the position is local to the parent's slot).
//   A root at (-20000, -20000, -20000) is not placed in the world (inventory / hidden) and never moves.
// Not decoded: the other components. Any world position held there (footprints, light or effect anchors) is not moved
// [inferred: CAW and the game rebuild them from the transform; a CAW reopen of a moved list proves it, docs/047 §8.4].
//
// Usage: node tools/world-objects.ts scan <world>...   per list: records, roots, children, not placed, refused lists
//        node tools/world-objects.ts --self-check
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { basename } from 'node:path';

export const T_OBJLIST = 0x4d1a5589, T_REFS = 0x05ed1226, T_LAYERHDR = 0x03d86ea4, T_LAYEROBJ = 0x04a4d951;
export const TRANSFORM = 0x54cb7ebb, NOT_PLACED = -20000;
// The four resources of one layer under the layer's instance: header (name, lots), object id list, object list, key table.
export const LAYER_TYPES = [T_LAYERHDR, T_LAYEROBJ, T_OBJLIST, T_REFS];

export type ObjRec = { at: number; id: bigint; t: number | null; pos: [number, number, number]; quat: [number, number, number, number]; parent: bigint };
export type ObjList = { count: number; recsAt: number; recs: ObjRec[] };
const ROOT = 0n;
export const isRoot = (r: ObjRec) => r.parent === ROOT;
export const placed = (r: ObjRec) => r.t !== null && !(r.pos[0] === NOT_PLACED && r.pos[1] === NOT_PLACED && r.pos[2] === NOT_PLACED);

export function parseObjectList(b: Buffer): ObjList {
  const need = (o: number, k: number) => { if (o + k > b.length) throw new Error(`object list: ${b.length} bytes, needs ${o + k}`); };
  need(0, 16);
  if (b.readUInt32LE(0) !== 20 || b.readUInt32LE(4) !== 1 || b.readUInt32LE(8) !== 0x02dc343f) throw new Error(`object list: header ${b.readUInt32LE(0)}, ${b.readUInt32LE(4)}, 0x${b.readUInt32LE(8).toString(16)} is not version 20 / 1 / 0x2DC343F`);
  let p = 12; const K = b.readUInt32LE(p); p += 4 + K * 12; need(p, 4);
  const M = b.readUInt32LE(p); p += 4;
  if (K > 65536 || M > 64) throw new Error(`object list: ${K} keys, ${M} key groups`);
  for (let m = 0; m < M; m++) { need(p, 8); p += 8 + b.readUInt32LE(p + 4) * 12; }
  p += 32; need(p, 4);
  const count = b.readUInt32LE(p), recsAt = p + 4;
  if (count > 1 << 20) throw new Error(`object list: ${count} records`);
  // record heads: id, 10, n, n component hashes. Pass 1 takes the heads that start with the transform (a strong
  // pattern) and learns the component hashes; pass 2 takes every head made only of known hashes. The first head is right
  // after the count and the heads must number `count` exactly, so a chance match inside a record is refused.
  const hashes = (q: number, known?: Set<number>) => {
    if (q + 20 > b.length || b.readUInt32LE(q + 8) !== 10 || b.readBigUInt64LE(q) === 0n) return null;
    const n = b.readUInt32LE(q + 12); if (n < 1 || n > 40 || q + 16 + 4 * n + 6 > b.length) return null;
    const hs = Array.from({ length: n }, (_, i) => b.readUInt32LE(q + 16 + 4 * i));
    if (!hs.every(h => h > 0xffff) || new Set(hs).size !== n) return null;
    return (known ? hs.every(h => known.has(h)) : hs[0] === TRANSFORM && q + 16 + 4 * n + 42 <= b.length) ? hs : null;
  };
  const known = new Set<number>();
  for (let q = recsAt; q + 20 <= b.length; q++) { const hs = hashes(q); if (hs) { hs.forEach(h => known.add(h)); q += 15 + 4 * hs.length; } }
  const heads: { at: number; hs: number[] }[] = [];
  if (count) {
    if (!hashes(recsAt, known)) throw new Error(`object list: no record head right after the count at ${recsAt}`);
    for (let q = recsAt; q + 20 <= b.length; q++) { const hs = hashes(q, known); if (hs) { heads.push({ at: q, hs }); q += 15 + 4 * hs.length; } }
  }
  if (heads.length !== count) throw new Error(`object list: ${heads.length} record heads for a count of ${count}`);
  const recs = heads.map(({ at, hs }) => {
    const id = b.readBigUInt64LE(at);
    if (hs[0] !== TRANSFORM) {
      if (hs.includes(TRANSFORM)) throw new Error(`object list: record ${id.toString(16)} at ${at}: transform is not its first component (data offset not decoded)`);
      return { at, id, t: null, pos: [NaN, NaN, NaN], quat: [0, 0, 0, 1], parent: 0n } as ObjRec; // no transform: nothing to move
    }
    const t = at + 16 + 4 * hs.length + 6, f = (k: number) => b.readFloatLE(t + 4 * k);
    const r: ObjRec = { at, id, t, pos: [f(0), f(1), f(2)], quat: [f(3), f(4), f(5), f(6)], parent: b.readBigUInt64LE(t + 28) };
    // 1e-2: creator files hold rotations a little off unit (0.9990 seen in Great Sunset Valley)
    if (!r.pos.every(Number.isFinite) || Math.abs(Math.hypot(...r.quat) - 1) > 1e-2) throw new Error(`object list: record ${r.id.toString(16)} at ${at}: transform (${r.pos.join(', ')} / ${r.quat.join(', ')}) is not a position and a unit rotation`);
    return r;
  });
  return { count, recsAt, recs };
}

// Moves every placed root by (dx, dy, dz); children follow their parent. Returns a patched copy.
export function shiftObjectList(b: Buffer, dx: number, dy: number, dz: number): { data: Buffer; moved: number; children: number; notPlaced: number } {
  const l = parseObjectList(b), out = Buffer.from(b);
  let moved = 0, children = 0, notPlaced = 0;
  for (const r of l.recs) {
    if (!isRoot(r)) { children++; continue; }
    if (!placed(r) || r.t === null) { notPlaced++; continue; }
    out.writeFloatLE(r.pos[0] + dx, r.t); out.writeFloatLE(r.pos[1] + dy, r.t + 4); out.writeFloatLE(r.pos[2] + dz, r.t + 8); moved++;
  }
  return { data: out, moved, children, notPlaced };
}
// Placed roots of a list with their (x, z); children resolve to their root's position (null when the parent is not in
// this list: a child of an object of another list, e.g. on a lot).
export function rootsXZ(l: ObjList): { id: bigint; x: number; z: number; root: boolean }[] {
  const byId = new Map(l.recs.map(r => [r.id, r]));
  const top = (r: ObjRec) => { for (let i = 0; i < 64 && !isRoot(r); i++) { const p = byId.get(r.parent); if (!p) return null; r = p; } return isRoot(r) ? r : null; };
  return l.recs.flatMap(r => { const t = top(r); return t && placed(t) ? [{ id: r.id, x: t.pos[0], z: t.pos[2], root: t === r }] : []; });
}

// ---- synthetic fixture (self-checks of this file, world-stitch, world-regions, world-window)
const u32 = (...v: number[]) => { const o = Buffer.alloc(4 * v.length); v.forEach((x, i) => o.writeUInt32LE(x >>> 0, 4 * i)); return o; };
export type SynthObj = { id: bigint; pos: [number, number, number]; parent?: bigint; quat?: [number, number, number, number]; noTransform?: boolean };
export function synthObjectList(objs: SynthObj[]): Buffer {
  const rec = (o: SynthObj) => {
    const t = Buffer.alloc(6 + 28 + 8 + 9); t.writeUInt16LE(0, 0); t.writeUInt16LE(1, 2); t.writeUInt16LE(2, 4);
    [...o.pos, ...(o.quat ?? [0, 0, 0, 1])].forEach((v, i) => t.writeFloatLE(v, 6 + 4 * i)); t.writeBigUInt64LE(o.parent ?? 0n, 34); t.fill(7, 42);
    const id = Buffer.alloc(8); id.writeBigUInt64LE(o.id);
    if (o.noTransform) return Buffer.concat([id, u32(10, 1, 0x2954e734), Buffer.alloc(6), Buffer.alloc(9, 5)]);
    return Buffer.concat([id, u32(10, 2, TRANSFORM, 0x2954e734), t]);
  };
  return Buffer.concat([u32(20, 1, 0x02dc343f, 1), Buffer.alloc(12, 3), u32(1, 0x736884f1, 0), Buffer.alloc(32), u32(objs.length), ...objs.map(rec), Buffer.from([1, 1, 16, 0]), Buffer.from('NOBJ'), Buffer.alloc(24)]);
}

export function selfCheck() {
  const objs: SynthObj[] = [{ id: 0x464d0001n, pos: [100.5, 12, 200.25] }, { id: 0x464d0002n, pos: [0, 0, 0.5], parent: 0x464d0001n }, { id: 0x464d0003n, pos: [NOT_PLACED, NOT_PLACED, NOT_PLACED] },
    { id: 0x464d0004n, pos: [3000, 40, 10], quat: [0, Math.SQRT1_2, 0, Math.SQRT1_2] }];
  const b = synthObjectList(objs), l = parseObjectList(b);
  assert.deepEqual(l.recs.map(r => [r.id, r.pos[0], r.parent]), [[0x464d0001n, 100.5, 0n], [0x464d0002n, 0, 0x464d0001n], [0x464d0003n, NOT_PLACED, 0n], [0x464d0004n, 3000, 0n]]);
  assert.deepEqual(rootsXZ(l).map(r => [r.id, r.x, r.z, r.root]), [[0x464d0001n, 100.5, 200.25, true], [0x464d0002n, 100.5, 200.25, false], [0x464d0004n, 3000, 10, true]]);
  const s = shiftObjectList(b, 2048, 1.5, -1024), m = parseObjectList(s.data);
  assert.deepEqual([s.moved, s.children, s.notPlaced], [2, 1, 1]);
  assert.deepEqual(m.recs.map(r => r.pos), [[2148.5, 13.5, -823.75], [0, 0, 0.5], [NOT_PLACED, NOT_PLACED, NOT_PLACED], [5048, 41.5, -1014]]);
  assert.deepEqual(m.recs[3].quat.map(v => Math.round(v * 1e6)), [0, 707107, 0, 707107]); // rotation untouched
  assert.equal(s.data.length, b.length); assert.ok(s.data.subarray(l.recs[1].at).subarray(0, 50).equals(b.subarray(l.recs[1].at).subarray(0, 50)), 'child bytes untouched');
  assert.ok(shiftObjectList(s.data, -2048, -1.5, 1024).data.equals(b), 'shift and shift back: same bytes (exact in f32 here)');
  assert.equal(parseObjectList(synthObjectList([])).recs.length, 0);
  // a record with no transform (one other, known component): kept, never moved
  const nt = synthObjectList([objs[0], { id: 0x464d0009n, pos: [0, 0, 0], noTransform: true }, objs[3]]), ntl = parseObjectList(nt);
  assert.deepEqual(ntl.recs.map(r => r.t === null), [false, true, false]); assert.deepEqual(shiftObjectList(nt, 1, 0, 0).moved, 2);
  const late = Buffer.from(nt), lr = ntl.recs[0]; late.writeUInt32LE(0x2954e734, lr.at + 16); late.writeUInt32LE(TRANSFORM, lr.at + 20);
  assert.throws(() => parseObjectList(late), /transform is not its first component/);
  // refusals: wrong count, a head pattern inside a record, a bad rotation, a foreign header
  const bad = Buffer.from(b); bad.writeUInt32LE(5, l.recsAt - 4); assert.throws(() => parseObjectList(bad), /4 record heads for a count of 5/);
  const fake = Buffer.from(synthObjectList([objs[0]])), f0 = parseObjectList(fake).recs[0]; fake.copy(fake, f0.t! + 42, f0.at, f0.at + 8); // an id-like run inside the record is no head
  assert.equal(parseObjectList(fake).recs.length, 1);
  const two = synthObjectList(objs.slice(0, 2)); two.writeUInt32LE(1, parseObjectList(two).recsAt - 4);
  assert.throws(() => parseObjectList(two), /2 record heads for a count of 1/); // a count that does not match: refused, not guessed
  const rot = Buffer.from(b); rot.writeFloatLE(0.5, l.recs[0].t! + 24); assert.throws(() => parseObjectList(rot), /not a position and a unit rotation/);
  const hdr = Buffer.from(b); hdr.writeUInt32LE(21, 0); assert.throws(() => parseObjectList(hdr), /is not version 20/);
  assert.throws(() => parseObjectList(b.subarray(0, 40)), /needs/);
  console.log('world-objects self-check OK');
}

async function scan(files: string[]) {
  const { readResources } = await import('./world-stitch.ts'); // not at the top: world-stitch.ts imports this file
  for (const f of files) {
    const all = readResources(readFileSync(f), [T_OBJLIST, T_LAYERHDR]), layers = new Set(all.filter(r => r.type === T_LAYERHDR).map(r => r.instance));
    const t = { layer: [0, 0, 0, 0, 0], lot: [0, 0, 0, 0, 0] }, refused: string[] = [];
    for (const r of all.filter(x => x.type === T_OBJLIST)) {
      const k = layers.has(r.instance) ? 'layer' : 'lot';
      try { const l = parseObjectList(r.body); t[k][0]++; t[k][1] += l.recs.length; for (const x of l.recs) t[k][!isRoot(x) ? 3 : placed(x) ? 2 : 4]++; }
      catch (e) { refused.push(`${r.instance.toString(16)}: ${(e as Error).message}`); }
    }
    const row = (k: 'layer' | 'lot') => `${t[k][0]} ${k} lists, ${t[k][1]} records (${t[k][2]} placed roots, ${t[k][3]} children, ${t[k][4]} not placed)`;
    console.log(`${basename(f)}: ${row('layer')}; ${row('lot')}; refused ${refused.length}${refused.length ? ': ' + refused.slice(0, 3).join('; ') : ''}`);
    if (refused.length) process.exitCode = 1;
  }
}
if (import.meta.main) { const [cmd, ...rest] = process.argv.slice(2); if (cmd === '--self-check') selfCheck(); else if (cmd === 'scan' && rest.length) await scan(rest); else { console.log('usage: scan <world>... | --self-check'); process.exitCode = 2; } }
