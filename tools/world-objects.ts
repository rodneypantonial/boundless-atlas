// Object lists of a world (docs/047 CW-5, docs/063): resource 0x4D1A5589, one per layer (instance = layer id, trees
// and decor) and one per lot (instance = lot id). Decoded far enough to move objects and lots; encoded back from the
// decoded fields plus the undecoded component bytes, byte for byte (`roundtrip`). The records hold u16 indices into
// the resource key table of the same instance (0x05ED1226 "REFS", group 0xF0B54D, docs/020 V-020-2), so a record
// cannot move to another list without a key-table remap (not built; a list moves whole).
//
// Layout [verified on file, 8 worlds, docs/063 §2; field names partly community, docs/063 §1]:
//   u32 20, u32 1, u32 0x02DC343F, u32 K, K x 12 bytes, u32 M, M x (u32 type, u32 c, c x 12 bytes), then the lot block
//   (32 bytes): f32 x, y, z, heading (= the lot record 0xD063545B of the same instance; zeros in a layer list),
//   u32 absolute offset of the "NOBJ" tag, u32 bytes from that tag to the end, i32 flag (-1; 0 seen in two lists),
//   u32 object section length (the u32 count + the records); then count records back to back, then a gap block
//   (component table, not decoded) up to "NOBJ", then the NOBJ block (not decoded).
//   EA writes it in Lot_SaveObjectGroup 0xC6F520, one record per object through Object_SaveRecord 0x939220.
//   Record: u64 object id, u32 10, u32 n, n x u32 component hash, 3 x u16 key-table index, then the components in a
//   fixed order. The first hash is 0x54CB7EBB (transform) when the object has one: f32 x, y, z (world metres, y up),
//   f32 qx, qy, qz, qw (unit), u64 parent object id (0 = a root placed in the world; else the position is local to the
//   parent's slot). A root at (-20000, -20000, -20000) is not placed (inventory / hidden) and never moves.
//   Tree component 0xC602CD31 (after transform, script 0x23177498, physics 0x1A8FEB14): u16, u32, u32 n, n x (f32 m[16]
//   row-major, row 3 = world x, y, z, 1; f32 scale). Its instance positions are world space and move with the root.
// Not decoded: the other components; none holds a world position (scan of 8 worlds, docs/063 §3).
//
// Usage: node tools/world-objects.ts scan <world>...        per list: records, roots, children, not placed, trees
//        node tools/world-objects.ts roundtrip <world>...   decode + encode every list byte-identical; translate every
//                                                           lot and back; leak scan of the moved lot
//        node tools/world-objects.ts --self-check
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { basename } from 'node:path';

export const T_OBJLIST = 0x4d1a5589, T_REFS = 0x05ed1226, T_LAYERHDR = 0x03d86ea4, T_LAYEROBJ = 0x04a4d951;
export const T_LOT = 0xd063545b, T_LOTROUTING = 0x046a7235, T_LOTPOINTS = 0x0dc1e525;
export const TRANSFORM = 0x54cb7ebb, NOT_PLACED = -20000;
const LOCATION = 0x461922c8, MODEL = 0x2954e734, ANIMATION = 0xee17c6ad, SCRIPT = 0x23177498, PHYSICS = 0x1a8feb14, TREE = 0xc602cd31;
// The four resources of one layer under the layer's instance: header (name, lots), object id list, object list, key table.
export const LAYER_TYPES = [T_LAYERHDR, T_LAYEROBJ, T_OBJLIST, T_REFS];
// Per-lot resource types (instance = lot id) seen in 8 worlds that hold no world x / z (docs/063 §3): copied unchanged
// when a lot moves. The lot record and the object list move; lot routing 0x046A7235 is dropped (docs/063 §4).
export const LOT_LOCAL_TYPES = new Set([0x00b2d882, 0x01661233, 0x01c06880, 0x048a166d, 0x04a09283, 0x04ee6abb, 0x04f66bcc, 0x04f7bda7,
  0x05512255, 0x0553ead4, 0x0563919e, 0x05e4faf7, 0x05ed1226, 0x05ff3549, 0x05ff6ba4, 0x060e1826, 0x06393f5d, 0x065b8b38, 0x06dc847e,
  0x07cd07ec, 0x089132e8, 0x092e36ea, 0x0a0ce7a9, 0x0a29d05f, 0x0a388c4f, 0x0f3f5476, 0x0f56f7e8, 0x11e32896, 0x312e7545,
  0x913381f2, 0xb125533a, 0xb1422971, 0xd84e7fc5, 0xd84e7fc6, 0xf12e5e12]);

type V3 = [number, number, number];
export type ObjRec = { at: number; end: number; id: bigint; t: number | null; pos: V3; quat: [number, number, number, number]; parent: bigint; trees: { at: number; pos: V3 }[] };
export type ObjList = { raw: Buffer; blockAt: number; lot: [number, number, number, number]; flag: number; count: number; recsAt: number; sectionEnd: number; nobjAt: number; recs: ObjRec[] };
const ROOT = 0n;
export const isRoot = (r: ObjRec) => r.parent === ROOT;
export const placed = (r: ObjRec) => r.t !== null && !(r.pos[0] === NOT_PLACED && r.pos[1] === NOT_PLACED && r.pos[2] === NOT_PLACED);
export const isLotList = (l: ObjList) => l.lot.some(v => v !== 0); // layer lists hold zeros there [verified, 135 layer lists]

// Offset of the tree instance count in a record, walking the fixed component order; null when the record has no tree.
function treeAt(b: Buffer, at: number, end: number, hs: number[], t: number, parent: bigint): number | null {
  if (!hs.includes(TREE)) return null;
  const bad = (why: string) => { throw new Error(`object list: record at ${at}: tree component ${why}`); };
  if (hs.includes(MODEL) || hs.includes(ANIMATION) || !hs.includes(LOCATION)) bad('after a model, animation or no location (walk not decoded)');
  let p = t + 36 + (parent !== 0n ? 6 : 0);
  if (hs.includes(SCRIPT)) { if (p + 8 > end || b.readUInt32LE(p) !== 6) bad('script block not version 6'); const n = b.readUInt32LE(p + 4); if ((n && n < 8) || n > 256) bad(`script name length ${n}`); p += 8 + n + 9; }
  if (hs.includes(PHYSICS)) p += 1;
  return p + 6;
}

export function parseObjectList(b: Buffer): ObjList {
  const need = (o: number, k: number) => { if (o + k > b.length) throw new Error(`object list: ${b.length} bytes, needs ${o + k}`); };
  need(0, 16);
  if (b.readUInt32LE(0) !== 20 || b.readUInt32LE(4) !== 1 || b.readUInt32LE(8) !== 0x02dc343f) throw new Error(`object list: header ${b.readUInt32LE(0)}, ${b.readUInt32LE(4)}, 0x${b.readUInt32LE(8).toString(16)} is not version 20 / 1 / 0x2DC343F`);
  let p = 12; const K = b.readUInt32LE(p); p += 4 + K * 12; need(p, 4);
  const M = b.readUInt32LE(p); p += 4;
  if (K > 65536 || M > 64) throw new Error(`object list: ${K} keys, ${M} key groups`);
  for (let m = 0; m < M; m++) { need(p, 8); p += 8 + b.readUInt32LE(p + 4) * 12; }
  const blockAt = p; p += 32; need(p, 4);
  const lot: ObjList['lot'] = [0, 4, 8, 12].map(o => b.readFloatLE(blockAt + o)) as ObjList['lot'];
  const nobjAt = b.readUInt32LE(blockAt + 16), tailLen = b.readUInt32LE(blockAt + 20), flag = b.readInt32LE(blockAt + 24), sectionLen = b.readUInt32LE(blockAt + 28);
  const count = b.readUInt32LE(p), recsAt = p + 4, sectionEnd = p + sectionLen;
  if (count > 1 << 20) throw new Error(`object list: ${count} records`);
  if (b.toString('latin1', nobjAt, nobjAt + 4) !== 'NOBJ' || nobjAt + tailLen !== b.length || sectionEnd > nobjAt || sectionLen < 4) throw new Error(`object list: lot block (NOBJ at ${nobjAt}, tail ${tailLen}, section ${sectionLen}) does not match ${b.length} bytes`);
  // record heads: id, 10, n, n component hashes. Pass 1 takes the heads that start with the transform (a strong
  // pattern) and learns the component hashes; pass 2 takes every head made only of known hashes. The first head is right
  // after the count and the heads must number `count` exactly, so a chance match inside a record is refused.
  const hashes = (q: number, known?: Set<number>) => {
    if (q + 20 > sectionEnd || b.readUInt32LE(q + 8) !== 10 || b.readBigUInt64LE(q) === 0n) return null;
    const n = b.readUInt32LE(q + 12); if (n < 1 || n > 40 || q + 16 + 4 * n + 6 > sectionEnd) return null;
    const hs = Array.from({ length: n }, (_, i) => b.readUInt32LE(q + 16 + 4 * i));
    if (!hs.every(h => h > 0xffff) || new Set(hs).size !== n) return null;
    return (known ? hs.every(h => known.has(h)) : hs[0] === TRANSFORM && q + 16 + 4 * n + 42 <= sectionEnd) ? hs : null;
  };
  const known = new Set<number>();
  for (let q = recsAt; q + 20 <= sectionEnd; q++) { const hs = hashes(q); if (hs) { hs.forEach(h => known.add(h)); q += 15 + 4 * hs.length; } }
  const heads: { at: number; hs: number[] }[] = [];
  if (count) {
    if (!hashes(recsAt, known)) throw new Error(`object list: no record head right after the count at ${recsAt}`);
    for (let q = recsAt; q + 20 <= sectionEnd; q++) { const hs = hashes(q, known); if (hs) { heads.push({ at: q, hs }); q += 15 + 4 * hs.length; } }
  }
  if (heads.length !== count) throw new Error(`object list: ${heads.length} record heads for a count of ${count}`);
  const recs = heads.map(({ at, hs }, i) => {
    const id = b.readBigUInt64LE(at), end = i + 1 < heads.length ? heads[i + 1].at : sectionEnd;
    if (hs[0] !== TRANSFORM) {
      if (hs.includes(TRANSFORM)) throw new Error(`object list: record ${id.toString(16)} at ${at}: transform is not its first component (data offset not decoded)`);
      if (hs.includes(TREE)) throw new Error(`object list: record ${id.toString(16)} at ${at}: tree without a transform`);
      return { at, end, id, t: null, pos: [NaN, NaN, NaN], quat: [0, 0, 0, 1], parent: 0n, trees: [] } as ObjRec; // nothing to move
    }
    const t = at + 16 + 4 * hs.length + 6, f = (k: number) => b.readFloatLE(t + 4 * k);
    const r: ObjRec = { at, end, id, t, pos: [f(0), f(1), f(2)], quat: [f(3), f(4), f(5), f(6)], parent: b.readBigUInt64LE(t + 28), trees: [] };
    // 1e-2: creator files hold rotations a little off unit (0.9990 seen in Great Sunset Valley)
    if (!r.pos.every(Number.isFinite) || Math.abs(Math.hypot(...r.quat) - 1) > 1e-2) throw new Error(`object list: record ${r.id.toString(16)} at ${at}: transform (${r.pos.join(', ')} / ${r.quat.join(', ')}) is not a position and a unit rotation`);
    const ta = treeAt(b, at, end, hs, t, r.parent);
    if (ta !== null) {
      const n = ta + 4 <= end ? b.readUInt32LE(ta) : -1;
      if (n < 0 || n > 65536 || ta + 4 + 68 * n > end) throw new Error(`object list: record ${id.toString(16)} at ${at}: tree instance count ${n} does not fit`);
      for (let k = 0; k < n; k++) {
        const m = ta + 4 + 68 * k, v = (j: number) => b.readFloatLE(m + 4 * j);
        if (v(3) !== 0 || v(7) !== 0 || v(11) !== 0 || v(15) !== 1 || ![v(12), v(13), v(14), v(16)].every(Number.isFinite)) throw new Error(`object list: record ${id.toString(16)}: tree instance ${k} is not a row-major matrix with row 3 = (x, y, z, 1)`);
        r.trees.push({ at: m + 48, pos: [v(12), v(13), v(14)] });
      }
    }
    return r;
  });
  return { raw: b, blockAt, lot, flag, count, recsAt, sectionEnd, nobjAt, recs };
}

// Writes the list from its decoded fields; undecoded bytes (key tables, other components, gap, NOBJ block) are copied.
// Records may be dropped (the offsets are recomputed); a dropped record's key-table entries stay (harmless, unused).
export function encodeObjectList(l: ObjList): Buffer {
  const b = l.raw;
  const recs = l.recs.map(r => {
    const o = Buffer.from(b.subarray(r.at, r.end)), w = (at: number, v: number[]) => v.forEach((x, i) => o.writeFloatLE(x, at - r.at + 4 * i));
    if (r.t !== null) { w(r.t, [...r.pos, ...r.quat]); o.writeBigUInt64LE(r.parent, r.t - r.at + 28); }
    for (const tr of r.trees) w(tr.at, tr.pos);
    return o;
  });
  const gap = b.subarray(l.sectionEnd, l.nobjAt), tail = b.subarray(l.nobjAt);
  const sectionLen = 4 + recs.reduce((s, r) => s + r.length, 0), blk = Buffer.alloc(36);
  l.lot.forEach((v, i) => blk.writeFloatLE(v, 4 * i));
  blk.writeUInt32LE(l.blockAt + 32 + sectionLen + gap.length, 16); blk.writeUInt32LE(tail.length, 20); blk.writeInt32LE(l.flag, 24); blk.writeUInt32LE(sectionLen, 28); blk.writeUInt32LE(recs.length, 32);
  return Buffer.concat([b.subarray(0, l.blockAt), blk, ...recs, gap, tail]);
}

// Moves the list by (dx, dy, dz): the lot block of a lot list, every placed root and its tree instances; children follow
// their parent (local positions), not-placed roots stay. Returns the encoded copy.
export function shiftObjectList(b: Buffer, dx: number, dy: number, dz: number) {
  const l = parseObjectList(b), d: V3 = [dx, dy, dz], add = (p: V3) => p.map((v, i) => v + d[i]) as V3;
  let moved = 0, children = 0, notPlaced = 0, trees = 0;
  if (isLotList(l)) l.lot = [l.lot[0] + dx, l.lot[1] + dy, l.lot[2] + dz, l.lot[3]];
  for (const r of l.recs) {
    if (!isRoot(r)) { children++; continue; } // a child's trees: none seen; refused below so it never stays behind
    if (!placed(r)) { notPlaced++; continue; }
    r.pos = add(r.pos); moved++;
    for (const tr of r.trees) { tr.pos = add(tr.pos); trees++; }
  }
  if (l.recs.some(r => !isRoot(r) && r.trees.length)) throw new Error('object list: a child record holds tree instances (not decoded)');
  return { data: encodeObjectList(l), moved, children, notPlaced, trees, lotList: isLotList(l) };
}
// Placed roots of a list with their (x, z); children resolve to their root's position (null when the parent is not in
// this list: a child of an object of another list, e.g. on a lot).
export function rootsXZ(l: ObjList): { id: bigint; x: number; z: number; root: boolean }[] {
  const byId = new Map(l.recs.map(r => [r.id, r]));
  const top = (r: ObjRec) => { for (let i = 0; i < 64 && !isRoot(r); i++) { const p = byId.get(r.parent); if (!p) return null; r = p; } return isRoot(r) ? r : null; };
  return l.recs.flatMap(r => { const t = top(r); return t && placed(t) ? [{ id: r.id, x: t.pos[0], z: t.pos[2], root: t === r }] : []; });
}

// ---- lots
// Lot record 0xD063545B: u16 version, 24 bytes, three strings (u32 n + UTF-16), then f32 x, y, z (corner), f32 rotation
// (docs/004 V-004-6, V-004-12; world-stitch.ts parseLot reads the same).
export function lotPosAt(b: Buffer): number { let o = 26; for (let i = 0; i < 3; i++) { const n = b.readUInt32LE(o); if (n > 512) throw new Error(`lot record: string ${i} length ${n}`); o += 4 + 2 * n; } if (o + 24 > b.length) throw new Error('lot record: short'); return o; }
export type LotRes = { type: number; group: number; instance: bigint; data: Buffer };
// Lot point list 0x0DC1E525 (saved by 0xB660F0 from the lot layer save 0xAC5E30; entry writer 0xB64910): u32 1, u32 n,
// n x 76 bytes: 5 x u32 (lot grid cell, level, ...), f32 height (absolute), 8 x u32, u64, f32 x, y, z (world).
// [verified: write order in 0xB64910; world x / z inside the lot and the height equal to y in 8 worlds]
export function shiftLotPoints(b: Buffer, dx: number, dy: number, dz: number): Buffer {
  const n = b.length >= 8 ? b.readUInt32LE(4) : -1;
  if (b.readUInt32LE(0) !== 1 || b.length !== 8 + 76 * n) throw new Error(`lot points: ${b.length} bytes is not version 1 with ${n} entries of 76`);
  const c = Buffer.from(b);
  for (let e = 8; e < b.length; e += 76) for (const [o, d] of [[20, dy], [64, dx], [68, dy], [72, dz]]) c.writeFloatLE(b.readFloatLE(e + o) + d, e + o);
  return c;
}
// Moves one lot (every resource under its instance) by (dx, dy, dz), rotation unchanged. Lot routing 0x046A7235 holds
// world-space footprint points that are not decoded and is dropped: the loader accepts a lot without it
// (RoutingWorld_LoadLotData 0x82CA10) and CAW's routing rebuild writes it again (docs/063 §4). A type not known to be
// lot-local is refused, so a pack's new position-bearing resource never moves half.
export function translateLot(res: LotRes[], dx: number, dy: number, dz: number): { res: LotRes[]; dropped: LotRes[]; objects: ReturnType<typeof shiftObjectList> | null } {
  const lots = res.filter(r => r.type === T_LOT);
  if (lots.length !== 1 || res.some(r => r.instance !== lots[0].instance)) throw new Error(`translateLot: needs one lot record and only its instance (${lots.length} lot records)`);
  const out: LotRes[] = [], dropped: LotRes[] = []; let objects: ReturnType<typeof shiftObjectList> | null = null;
  for (const r of res) {
    if (r.type === T_LOT) { const o = lotPosAt(r.data), c = Buffer.from(r.data), corner = [0, 4, 8].map((k, i) => r.data.readFloatLE(o + k) + [dx, dy, dz][i]) as V3; corner.forEach((v, i) => c.writeFloatLE(v, o + 4 * i)); out.push({ ...r, data: c }); }
    else if (r.type === T_OBJLIST) { objects = shiftObjectList(r.data, dx, dy, dz); out.push({ ...r, data: objects.data }); }
    else if (r.type === T_LOTROUTING) dropped.push(r);
    else if (r.type === T_LOTPOINTS) out.push({ ...r, data: shiftLotPoints(r.data, dx, dy, dz) });
    else if (LOT_LOCAL_TYPES.has(r.type)) out.push(r);
    else throw new Error(`translateLot: resource 0x${r.type.toString(16)}:0x${r.group.toString(16)} is not known to be lot-local`);
  }
  return { res: out, dropped, objects };
}

// ---- synthetic fixture (self-checks of this file, world-stitch, world-regions, world-window)
const u32 = (...v: number[]) => { const o = Buffer.alloc(4 * v.length); v.forEach((x, i) => o.writeUInt32LE(x >>> 0, 4 * i)); return o; };
const f32 = (...v: number[]) => { const o = Buffer.alloc(4 * v.length); v.forEach((x, i) => o.writeFloatLE(x, 4 * i)); return o; };
export type SynthObj = { id: bigint; pos: [number, number, number]; parent?: bigint; quat?: [number, number, number, number]; noTransform?: boolean; trees?: V3[] };
export function synthObjectList(objs: SynthObj[], lot: [number, number, number, number] = [0, 0, 0, 0]): Buffer {
  const rec = (o: SynthObj) => {
    const t = Buffer.alloc(6 + 28 + 8 + 9); t.writeUInt16LE(0, 0); t.writeUInt16LE(1, 2); t.writeUInt16LE(2, 4);
    [...o.pos, ...(o.quat ?? [0, 0, 0, 1])].forEach((v, i) => t.writeFloatLE(v, 6 + 4 * i)); t.writeBigUInt64LE(o.parent ?? 0n, 34); t.fill(7, 42);
    const id = Buffer.alloc(8); id.writeBigUInt64LE(o.id);
    if (o.noTransform) return Buffer.concat([id, u32(10, 1, 0x2954e734), Buffer.alloc(6), Buffer.alloc(9, 5)]);
    if (o.trees) { // transform, physics, tree, location: u16 x 3, 36, u8, u16, u32, u32 n, n x 68, 5 bytes of later components
      const ms = o.trees.map(p => f32(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, ...p, 1, 1.25));
      return Buffer.concat([id, u32(10, 4, TRANSFORM, PHYSICS, TREE, LOCATION), t.subarray(0, 42), Buffer.from([1, 9, 0]), u32(3, o.trees.length), ...ms, Buffer.alloc(5, 6)]);
    }
    return Buffer.concat([id, u32(10, 2, TRANSFORM, 0x2954e734), t]);
  };
  const head = Buffer.concat([u32(20, 1, 0x02dc343f, 1), Buffer.alloc(12, 3), u32(1, 0x736884f1, 0)]), recs = Buffer.concat(objs.map(rec));
  const gap = Buffer.from([1, 1, 16, 0]), tail = Buffer.concat([Buffer.from('NOBJ'), Buffer.alloc(24)]), sectionLen = 4 + recs.length;
  const blk = Buffer.concat([f32(...lot), u32(head.length + 32 + sectionLen + gap.length, tail.length, 0xffffffff, sectionLen)]);
  return Buffer.concat([head, blk, u32(objs.length), recs, gap, tail]);
}

export function selfCheck() {
  const objs: SynthObj[] = [{ id: 0x464d0001n, pos: [100.5, 12, 200.25] }, { id: 0x464d0002n, pos: [0, 0, 0.5], parent: 0x464d0001n }, { id: 0x464d0003n, pos: [NOT_PLACED, NOT_PLACED, NOT_PLACED] },
    { id: 0x464d0004n, pos: [3000, 40, 10], quat: [0, Math.SQRT1_2, 0, Math.SQRT1_2] }];
  const b = synthObjectList(objs), l = parseObjectList(b);
  assert.ok(encodeObjectList(l).equals(b), 'decode + encode: same bytes');
  assert.deepEqual(l.recs.map(r => [r.id, r.pos[0], r.parent]), [[0x464d0001n, 100.5, 0n], [0x464d0002n, 0, 0x464d0001n], [0x464d0003n, NOT_PLACED, 0n], [0x464d0004n, 3000, 0n]]);
  assert.deepEqual(rootsXZ(l).map(r => [r.id, r.x, r.z, r.root]), [[0x464d0001n, 100.5, 200.25, true], [0x464d0002n, 100.5, 200.25, false], [0x464d0004n, 3000, 10, true]]);
  const s = shiftObjectList(b, 2048, 1.5, -1024), m = parseObjectList(s.data);
  assert.deepEqual([s.moved, s.children, s.notPlaced, s.lotList], [2, 1, 1, false]);
  assert.deepEqual(m.lot, [0, 0, 0, 0], 'a layer list keeps its zero lot block');
  assert.deepEqual(m.recs.map(r => r.pos), [[2148.5, 13.5, -823.75], [0, 0, 0.5], [NOT_PLACED, NOT_PLACED, NOT_PLACED], [5048, 41.5, -1014]]);
  assert.deepEqual(m.recs[3].quat.map(v => Math.round(v * 1e6)), [0, 707107, 0, 707107]); // rotation untouched
  assert.equal(s.data.length, b.length); assert.ok(s.data.subarray(l.recs[1].at).subarray(0, 50).equals(b.subarray(l.recs[1].at).subarray(0, 50)), 'child bytes untouched');
  assert.ok(shiftObjectList(s.data, -2048, -1.5, 1024).data.equals(b), 'shift and shift back: same bytes (exact in f32 here)');
  assert.equal(parseObjectList(synthObjectList([])).recs.length, 0);
  // a lot list: block moves; trees move with their root, instance by instance
  const lt = synthObjectList([objs[0], { id: 0x464d0010n, pos: [110, 12, 210], trees: [[111, 12, 211], [115.5, 12.5, 208]] }], [100, 12, 200, 1.5]), ll = parseObjectList(lt);
  assert.ok(encodeObjectList(ll).equals(lt));
  assert.deepEqual(ll.recs[1].trees.map(t => t.pos), [[111, 12, 211], [115.5, 12.5, 208]]);
  const ls = shiftObjectList(lt, 2048, 2, 4096), lm = parseObjectList(ls.data);
  assert.deepEqual([ls.moved, ls.trees, ls.lotList], [2, 2, true]); assert.deepEqual(lm.lot, [2148, 14, 4296, 1.5]);
  assert.deepEqual(lm.recs[1].trees.map(t => t.pos), [[2159, 14, 4307], [2163.5, 14.5, 4304]]);
  // drop a record: offsets recomputed, the list parses with one record less
  const dl = parseObjectList(lt); dl.recs.splice(0, 1); const dd = parseObjectList(encodeObjectList(dl));
  assert.deepEqual([dd.count, dd.recs[0].id, dd.raw.length], [1, 0x464d0010n, lt.length - (ll.recs[0].end - ll.recs[0].at)]);
  // a record with no transform (one other, known component): kept, never moved
  const nt = synthObjectList([objs[0], { id: 0x464d0009n, pos: [0, 0, 0], noTransform: true }, objs[3]]), ntl = parseObjectList(nt);
  assert.deepEqual(ntl.recs.map(r => r.t === null), [false, true, false]); assert.deepEqual(shiftObjectList(nt, 1, 0, 0).moved, 2);
  const late = Buffer.from(nt), lr = ntl.recs[0]; late.writeUInt32LE(0x2954e734, lr.at + 16); late.writeUInt32LE(TRANSFORM, lr.at + 20);
  assert.throws(() => parseObjectList(late), /transform is not its first component/);
  // refusals: wrong count, a head pattern inside a record, a bad rotation, a foreign header, a bad lot block, a bad tree
  const bad = Buffer.from(b); bad.writeUInt32LE(5, l.recsAt - 4); assert.throws(() => parseObjectList(bad), /4 record heads for a count of 5/);
  const fake = Buffer.from(synthObjectList([objs[0]])), f0 = parseObjectList(fake).recs[0]; fake.copy(fake, f0.t! + 36, f0.at, f0.at + 8); // an id-like run inside the record is no head
  assert.equal(parseObjectList(fake).recs.length, 1);
  const two = synthObjectList(objs.slice(0, 2)); two.writeUInt32LE(1, parseObjectList(two).recsAt - 4);
  assert.throws(() => parseObjectList(two), /2 record heads for a count of 1/); // a count that does not match: refused, not guessed
  const rot = Buffer.from(b); rot.writeFloatLE(0.5, l.recs[0].t! + 24); assert.throws(() => parseObjectList(rot), /not a position and a unit rotation/);
  const hdr = Buffer.from(b); hdr.writeUInt32LE(21, 0); assert.throws(() => parseObjectList(hdr), /is not version 20/);
  const nob = Buffer.from(b); nob.writeUInt32LE(b.readUInt32LE(l.blockAt + 16) + 1, l.blockAt + 16); assert.throws(() => parseObjectList(nob), /lot block/);
  const tb = Buffer.from(lt); tb.writeFloatLE(0.5, ll.recs[1].trees[0].at + 12); assert.throws(() => parseObjectList(tb), /not a row-major matrix/);
  assert.throws(() => parseObjectList(b.subarray(0, 40)), /needs|lot block/);
  // translateLot: record, list and block move together; routing dropped; unknown type refused
  const rec = Buffer.concat([Buffer.alloc(26), u32(1), Buffer.from('L', 'utf16le'), u32(0, 0), f32(100, 12, 200, 1.5), u32(30, 20)]), I = 0x77n;
  const lotRes: LotRes[] = [{ type: T_LOT, group: 0, instance: I, data: rec }, { type: T_OBJLIST, group: 0, instance: I, data: lt }, { type: T_LOTROUTING, group: 0, instance: I, data: Buffer.alloc(8) }, { type: 0x312e7545, group: 0x2e7b1a, instance: I, data: Buffer.alloc(44, 1) }];
  const tl = translateLot(lotRes, 2048, 2, 4096), nr = tl.res.find(r => r.type === T_LOT)!.data;
  assert.deepEqual([0, 4, 8, 12].map(o => nr.readFloatLE(lotPosAt(nr) + o)), [2148, 14, 4296, 1.5]);
  assert.deepEqual([tl.res.length, tl.dropped.map(r => r.type), tl.objects!.trees], [3, [T_LOTROUTING], 2]);
  assert.ok(tl.res.find(r => r.type === 0x312e7545)!.data === lotRes[3].data, 'lot-local resource copied unchanged');
  const back = translateLot(tl.res, -2048, -2, -4096); assert.ok(back.res.every((r, i) => r.data.equals([lotRes[0], lotRes[1], lotRes[3]][i].data)), 'translate and back: same bytes');
  assert.throws(() => translateLot([...lotRes, { type: 0x12345678, group: 0, instance: I, data: Buffer.alloc(4) }], 1, 0, 0), /not known to be lot-local/);
  assert.throws(() => translateLot([lotRes[0], { ...lotRes[3], instance: 1n }], 1, 0, 0), /only its instance/);
  console.log('world-objects self-check OK');
}

type Res = { type: number; group: number; instance: bigint; readonly body: Buffer };
async function load(files: string[]) {
  const { readResources, unpackSims3Pack } = await import('./world-stitch.ts'); // not at the top: world-stitch.ts imports this file
  return files.map(f => { let buf = readFileSync(f); if (buf.toString('latin1', 0, 4) !== 'DBPF') buf = unpackSims3Pack(buf); return { f, all: readResources(buf, null) as Res[] }; });
}
async function scan(files: string[]) {
  for (const { f, all } of await load(files)) {
    const layers = new Set(all.filter(r => r.type === T_LAYERHDR).map(r => r.instance));
    const t = { layer: [0, 0, 0, 0, 0, 0], lot: [0, 0, 0, 0, 0, 0] }, refused: string[] = [];
    for (const r of all.filter(x => x.type === T_OBJLIST)) {
      const k = layers.has(r.instance) ? 'layer' : 'lot';
      try { const l = parseObjectList(r.body); t[k][0]++; t[k][1] += l.recs.length; for (const x of l.recs) { t[k][!isRoot(x) ? 3 : placed(x) ? 2 : 4]++; t[k][5] += x.trees.length; } }
      catch (e) { refused.push(`${r.instance.toString(16)}: ${(e as Error).message}`); }
    }
    const row = (k: 'layer' | 'lot') => `${t[k][0]} ${k} lists, ${t[k][1]} records (${t[k][2]} placed roots, ${t[k][3]} children, ${t[k][4]} not placed, ${t[k][5]} tree instances)`;
    console.log(`${basename(f)}: ${row('layer')}; ${row('lot')}; refused ${refused.length}${refused.length ? ': ' + refused.slice(0, 3).join('; ') : ''}`);
    if (refused.length) process.exitCode = 1;
  }
}
// World x / z of a lot still present after it moved: f32 pairs (x, z) or (x, ?, z) inside the old rectangle (+0.5 m).
function leaks(b: Buffer, lot: { x: number; z: number; rot: number; sx: number; sz: number }): number {
  const c = Math.cos(lot.rot), s = Math.sin(lot.rot), inside = (x: number, z: number) => { const dx = x - lot.x, dz = z - lot.z, u = dx * c - dz * s, v = dx * s + dz * c; return u >= -0.5 && v >= -0.5 && u <= lot.sx + 0.5 && v <= lot.sz + 0.5; };
  // every byte offset: object records are not 4-aligned
  let n = 0; for (let o = 0; o + 12 <= b.length; o++) { const x = b.readFloatLE(o); if (!(x > 100)) continue; if (inside(x, b.readFloatLE(o + 4)) || inside(x, b.readFloatLE(o + 8))) n++; }
  return n;
}
async function roundtrip(files: string[]) {
  const { parseLot } = await import('./world-stitch.ts');
  const D: V3 = [2048, 19.5, -1024];
  for (const { f, all } of await load(files)) {
    let lists = 0, same = 0, lotsN = 0, back = 0, trees = 0, dropped = 0, refused: string[] = [];
    const leak = new Map<string, number>();
    for (const r of all.filter(x => x.type === T_OBJLIST)) { lists++; try { if (encodeObjectList(parseObjectList(r.body)).equals(r.body)) same++; else refused.push(`${r.instance.toString(16)}: encode differs`); } catch (e) { refused.push(`${r.instance.toString(16)}: ${(e as Error).message}`); } }
    const byInst = new Map<bigint, LotRes[]>();
    for (const r of all) (byInst.get(r.instance) ?? byInst.set(r.instance, []).get(r.instance)!).push({ type: r.type, group: r.group, instance: r.instance, data: r.body });
    for (const [inst, rs] of byInst) {
      const rec = rs.find(r => r.type === T_LOT); if (!rec) continue; lotsN++;
      try {
        const lot = parseLot(rec.data), o = lotPosAt(rec.data);
        assert.deepEqual([rec.data.readFloatLE(o), rec.data.readFloatLE(o + 8)], [lot.x, lot.z]);
        const there = translateLot(rs, ...D), home = translateLot(there.res, -D[0], -D[1], -D[2]);
        trees += there.objects?.trees ?? 0; dropped += there.dropped.length;
        const kept = rs.filter(r => r.type !== T_LOTROUTING);
        // f32 (v + d) - d can be off in the last bit: moved fields may differ by under 1 mm, every other byte must match
        const close = (p: number[], q: number[]) => p.every((v, i) => Math.abs(v - q[i]) < 1e-3);
        const near = (a: Buffer, b: Buffer, type: number) => {
          if (a.equals(b)) return true;
          if (type === T_LOT) { const o = lotPosAt(b), c = Buffer.from(a); if (!close([0, 4, 8].map(k => a.readFloatLE(o + k)), [0, 4, 8].map(k => b.readFloatLE(o + k)))) return false; b.copy(c, o, o, o + 12); return c.equals(b); }
          if (type === T_LOTPOINTS) return a.length === b.length && Array.from({ length: a.length >> 2 }, (_, i) => a.readUInt32LE(4 * i) === b.readUInt32LE(4 * i) || Math.abs(a.readFloatLE(4 * i) - b.readFloatLE(4 * i)) < 1e-3).every(Boolean);
          if (type !== T_OBJLIST) return false;
          const la = parseObjectList(a), lb = parseObjectList(b);
          if (!close(la.lot, lb.lot)) return false; la.lot = lb.lot;
          for (const [i, r] of la.recs.entries()) { const s = lb.recs[i]; if (r.t !== null) { if (!close(r.pos, s.pos)) return false; r.pos = s.pos; } for (const [k, t] of r.trees.entries()) { if (!close(t.pos, s.trees[k].pos)) return false; t.pos = s.trees[k].pos; } }
          return encodeObjectList(la).equals(b);
        };
        if (home.res.length === kept.length && home.res.every((r, i) => near(r.data, kept[i].data, r.type))) back++; else refused.push(`${inst.toString(16)}: translate and back differs`);
        if (lot.x > 300 && lot.z > 300) for (const r of there.res) { const n = leaks(r.data, lot); if (n) { const k = `${r.type.toString(16)}:${r.group.toString(16)}`; leak.set(k, (leak.get(k) ?? 0) + n); } }
      } catch (e) { refused.push(`${inst.toString(16)}: ${(e as Error).message}`); }
    }
    const lk = [...leak].sort((a, b) => b[1] - a[1]).map(([k, n]) => `${k} ${n}`).join(', ') || 'none';
    console.log(`${basename(f)}: object lists ${same}/${lists} byte-identical; lots ${back}/${lotsN} translate (+${D.join(', ')}) and back; ${trees} tree instances moved, ${dropped} routing dropped; old-position f32 left after the move: ${lk}; refused ${refused.length}${refused.length ? ': ' + refused.slice(0, 3).join('; ') : ''}`);
    if (refused.length) process.exitCode = 1;
  }
}
if (import.meta.main) {
  const [cmd, ...rest] = process.argv.slice(2);
  // no top-level await: the dynamic import of world-stitch.ts (which imports this file) would wait on this module forever
  if (cmd === '--self-check') selfCheck(); else if (cmd === 'scan' && rest.length) void scan(rest); else if (cmd === 'roundtrip' && rest.length) void roundtrip(rest);
  else { console.log('usage: scan <world>... | roundtrip <world>... | --self-check'); process.exitCode = 2; }
}
