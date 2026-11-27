// LR-9 cut module (docs/046 §4.5, §6): region routing graphs -> 512 m routing tiles for the host store, and the same
// tiles re-keyed into one joined block graph (docs/047 CW-4). One code path: the block is made by entering every tile
// of the cut, so the offline join and the store format are proven by the same self-check.
//
// Steps (one `cut` run):
//  1. Read each region's own graph R (CAW RebuildRoutingData of that region alone; a .world package or a raw RTData
//     resource file) and each square seam window build (docs/046 §4.7.2: 4096 m windows, w = h; non-square refused).
//  2. Bands: every window bands the sides of every region it reaches past (the region's edge on that side lies inside
//     the window with at least --kmax chunks beyond it, along the whole side). Per (window, region) job the band width
//     k comes from tools/seam-band.ts chooseBand (the ring rule). A job with no clean ring is reported and not used.
//  3. Assembly: each region chunk takes, in order of preference, the band chunk of the job whose window holds that chunk
//     farthest from the window's own edge, else the region's own chunk. References are relative, records copy as they
//     are (docs/046 §4.5).
//  4. Gate (exact, per reference): every reference of the assembled block must land inside the block on an existing
//     waypoint, and on the same chunk content its own build had there (the reference's source build holds an identical
//     chunk at the target). A failed reference fails the run; nothing is written. Per region seam the crossing
//     references are counted; a seam with none is reported as walled.
//  5. Cut the block into 16 x 16-chunk tiles (format below), enter them all into an empty graph of the block's size,
//     check it equals the assembled block record for record, then write tiles.lrts and block.rtdata.
//
// Tile format "LRT1" (docs/022 §8.9.1; the game packer native/atlas/longroute.cpp and the host atlas-oop/longroute.inl
// use the same layout), little endian:
//   header 32 B: u32 magic 0x3154524C, u16 version 1, u16 side 16, i32 tx, i32 tz (world tile = 512 m square),
//                u32 epoch, u32 recBytes, u32 links, u32 hash (FNV-1a 32 over every byte after the header)
//   chunk table 256 x 6 B (local chunk lz * 16 + lx): u32 offset into the record area, u16 count
//   record area: per chunk EA's in-memory chunk block: u16 count, u16 recOff[count] (from the chunk start), records
//                (+0 n, +1 flags, +2 surface, +3 bx, +4 bz, +5 u16 ref[n], u8 edge[n] when flags & 0x40)
//   seam links, 12 B each, every reference that leaves the tile (it also stays in its record):
//                u8 local chunk, u8 slot, u16 local wp, i8 tdx, i8 tdz (target tile, -1..1), u8 target local chunk,
//                u8 edge byte (0 without 0x40), u16 target wp, u16 the original reference
// Store "LRS1": u32 magic 0x3153524C, u32 version 1, u32 tile count, u32 0, then per tile u32 size + the tile.
// Surface bytes: a version-1 input has none; tiles get rtdata-decode's rule (fixed types, else 0). No cost mode reads
// it [verified s3 docs/99 §1.2]; LR-3's enter may recompute it with EA's 0x66CB90 rule.
//
// Usage: node tools/lr-cut.ts cut <manifest.json> --out <dir> [--kmin 3] [--kmax 16] [--epoch 1]
//          manifest: { "regions": [{ "rx": 0, "rz": 0, "graph": "<path .world or .rtdata>" }, ...],
//                      "windows": [{ "graph": "<path>", "x0": <block chunk x>, "z0": <block chunk z> }, ...],
//                      "tile0": [tx, tz] }   (tile0: world tile of block chunk (0, 0), default [0, 0])
//          relative paths are taken from the manifest's folder. Writes <dir>/tiles.lrts, <dir>/block.rtdata (RTData
//          in the inputs' version: 12-byte head, offset table, records) and <dir>/lr-cut.json (bands, links, checks).
//        node tools/lr-cut.ts fixture <out.lrts>   a 2048 m walk grid store for native/atlas/test-longroute
//        node tools/lr-cut.ts --self-check
// Reads EA-built graphs as data; the outputs hold EA-built routing data and stay outside git (game-copy/ or caw-copy/).
import assert from 'node:assert/strict';
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { join, resolve, dirname } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { tmpdir } from 'node:os';
import { mkdtempSync, rmSync } from 'node:fs';
import { chooseBand } from './seam-band.ts';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const rt = await import(pathToFileURL(join(S3M, 'tools', 'rtdata-decode.ts')).href);

type Waypoint = { edges: number; flags: number; type: number; blocked: boolean; edgeBytes: boolean; surface: number | null; bx: number; bz: number; refs: number[]; edgeByte: number[] };
type Graph = { version: number; w: number; h: number; chunks: Waypoint[][] };
type Side = 'E' | 'W' | 'N' | 'S';
export const SIDE = 16, TILE_MAGIC = 0x3154524c, STORE_MAGIC = 0x3153524c, HEAD = 32, LINK = 12;
const REACH = 2;

const refDx = (r: number) => ((r >> 10) & 7) - 3, refDz = (r: number) => (r >> 13) - 3;

export function fnv32(b: Buffer, from = 0): number {
  let h = 0x811c9dc5;
  for (let i = from; i < b.length; i++) h = Math.imul(h ^ b[i], 0x01000193) >>> 0;
  return h >>> 0;
}

// Graph file bytes as parse() reads them (12-byte head, offsets, records), in the graph's own version.
export function encodeGraph(g: Graph): Buffer {
  const im = rt.memoryImage(g, g.version), head = Buffer.alloc(12);
  head.writeUInt32LE(g.version, 0); head.writeUInt32LE(g.w, 4); head.writeUInt32LE(g.h, 8);
  return Buffer.concat([head, im.offsets, im.raw]);
}
const loadGraph = (p: string): Graph => rt.parse(/\.rtdata$/i.test(p) ? readFileSync(p) : rt.loadFromPackage(p));

// ---- tiles ----
export type Link = { lc: number; slot: number; lwp: number; tdx: number; tdz: number; tlc: number; edge: number; twp: number; orig: number };
export type Tile = { tx: number; tz: number; chunks: Waypoint[][] };

export function tileLinks(t: Tile): Link[] {
  const out: Link[] = [];
  t.chunks.forEach((ch, lc) => ch.forEach((wp, lwp) => wp.refs.forEach((r, slot) => {
    const x = (lc % SIDE) + refDx(r), z = Math.floor(lc / SIDE) + refDz(r);
    if (x >= 0 && z >= 0 && x < SIDE && z < SIDE) return;
    const tdx = Math.floor(x / SIDE), tdz = Math.floor(z / SIDE);
    out.push({ lc, slot, lwp, tdx, tdz, tlc: (z - tdz * SIDE) * SIDE + (x - tdx * SIDE), edge: wp.edgeBytes ? wp.edgeByte[slot] : 0, twp: r & 0x3ff, orig: r });
  })));
  return out;
}

export function packTile(t: Tile, epoch: number): Buffer {
  const im = rt.memoryImage({ version: 2, w: SIDE, h: SIDE, chunks: t.chunks }, 2), links = tileLinks(t);
  const table = Buffer.alloc(SIDE * SIDE * 6), lk = Buffer.alloc(links.length * LINK), head = Buffer.alloc(HEAD);
  t.chunks.forEach((ch, c) => { table.writeUInt32LE(im.offsets.readUInt32LE(c * 4), c * 6); table.writeUInt16LE(ch.length, c * 6 + 4); });
  links.forEach((l, i) => {
    const o = i * LINK;
    lk[o] = l.lc; lk[o + 1] = l.slot; lk.writeUInt16LE(l.lwp, o + 2); lk.writeInt8(l.tdx, o + 4); lk.writeInt8(l.tdz, o + 5);
    lk[o + 6] = l.tlc; lk[o + 7] = l.edge; lk.writeUInt16LE(l.twp, o + 8); lk.writeUInt16LE(l.orig, o + 10);
  });
  head.writeUInt32LE(TILE_MAGIC, 0); head.writeUInt16LE(1, 4); head.writeUInt16LE(SIDE, 6); head.writeInt32LE(t.tx, 8); head.writeInt32LE(t.tz, 12);
  head.writeUInt32LE(epoch >>> 0, 16); head.writeUInt32LE(im.raw.length, 20); head.writeUInt32LE(links.length, 24);
  const b = Buffer.concat([head, table, im.raw, lk]);
  b.writeUInt32LE(fnv32(b, HEAD), 28);
  return b;
}

export function unpackTile(b: Buffer): Tile & { epoch: number; links: Link[] } {
  if (b.length < HEAD + SIDE * SIDE * 6 || b.readUInt32LE(0) !== TILE_MAGIC || b.readUInt16LE(4) !== 1 || b.readUInt16LE(6) !== SIDE) throw new Error('not an LRT1 tile');
  const rec = b.readUInt32LE(20), nl = b.readUInt32LE(24), tab = HEAD, area = tab + SIDE * SIDE * 6;
  if (area + rec + nl * LINK !== b.length) throw new Error('tile size differs from its header');
  if (fnv32(b, HEAD) !== b.readUInt32LE(28)) throw new Error('tile hash differs');
  const offs = Buffer.alloc(SIDE * SIDE * 4);
  for (let c = 0; c < SIDE * SIDE; c++) {
    const o = b.readUInt32LE(tab + c * 6);
    if (o + 2 > rec || b.readUInt16LE(area + o) !== b.readUInt16LE(tab + c * 6 + 4)) throw new Error(`tile chunk ${c}: table and record area disagree`);
    offs.writeUInt32LE(o, c * 4);
  }
  const h = Buffer.alloc(12); h.writeUInt32LE(2, 0); h.writeUInt32LE(SIDE, 4); h.writeUInt32LE(SIDE, 8);
  const g: Graph = rt.parse(Buffer.concat([h, offs, b.subarray(area, area + rec)]));
  const links: Link[] = [];
  for (let i = 0, o = area + rec; i < nl; i++, o += LINK)
    links.push({ lc: b[o], slot: b[o + 1], lwp: b.readUInt16LE(o + 2), tdx: b.readInt8(o + 4), tdz: b.readInt8(o + 5), tlc: b[o + 6], edge: b[o + 7], twp: b.readUInt16LE(o + 8), orig: b.readUInt16LE(o + 10) });
  return { tx: b.readInt32LE(8), tz: b.readInt32LE(12), epoch: b.readUInt32LE(16), chunks: g.chunks, links };
}

export function packStore(tiles: Buffer[]): Buffer {
  const h = Buffer.alloc(16); h.writeUInt32LE(STORE_MAGIC, 0); h.writeUInt32LE(1, 4); h.writeUInt32LE(tiles.length, 8);
  return Buffer.concat([h, ...tiles.flatMap(t => { const s = Buffer.alloc(4); s.writeUInt32LE(t.length); return [s, t]; })]);
}
export function unpackStore(b: Buffer): Buffer[] {
  if (b.readUInt32LE(0) !== STORE_MAGIC || b.readUInt32LE(4) !== 1) throw new Error('not an LRS1 store');
  const out: Buffer[] = [];
  for (let i = 0, o = 16; i < b.readUInt32LE(8); i++) { const n = b.readUInt32LE(o); out.push(b.subarray(o + 4, o + 4 + n)); o += 4 + n; }
  return out;
}

// The cut and the enter: the one code path of both outputs (and of the in-game enter, LR-3, which mirrors enterTiles).
export function cutTiles(g: Graph, tile0: [number, number] = [0, 0]): Tile[] {
  if (g.w % SIDE || g.h % SIDE) throw new Error(`graph ${g.w}x${g.h} is not whole tiles of ${SIDE} chunks`);
  const out: Tile[] = [];
  for (let tz = 0; tz < g.h / SIDE; tz++) for (let tx = 0; tx < g.w / SIDE; tx++) {
    const chunks: Waypoint[][] = [];
    for (let lz = 0; lz < SIDE; lz++) for (let lx = 0; lx < SIDE; lx++) chunks.push(g.chunks[(tz * SIDE + lz) * g.w + tx * SIDE + lx]);
    out.push({ tx: tile0[0] + tx, tz: tile0[1] + tz, chunks });
  }
  return out;
}
export function enterTiles(tiles: Tile[], w: number, h: number, version: number, tile0: [number, number] = [0, 0]): Graph {
  const chunks: Waypoint[][] = Array.from({ length: w * h }, () => []);
  for (const t of tiles) {
    const x0 = (t.tx - tile0[0]) * SIDE, z0 = (t.tz - tile0[1]) * SIDE;
    if (x0 < 0 || z0 < 0 || x0 + SIDE > w || z0 + SIDE > h) throw new Error(`tile ${t.tx},${t.tz} lies outside the ${w}x${h} graph`);
    t.chunks.forEach((ch, lc) => { chunks[(z0 + Math.floor(lc / SIDE)) * w + x0 + (lc % SIDE)] = ch; });
  }
  return { version, w, h, chunks };
}

// ---- bands and assembly ----
type Region = { rx: number; rz: number; g: Graph };
type Win = { g: Graph; x0: number; z0: number; name: string };
type Job = { region: number; win: number; sides: Side[]; k: number; tried: [number, number][] };

// Sides of region r (block chunk rect) that window w reaches past along the whole side, with kmax chunks beyond.
function reachedSides(rx0: number, rz0: number, n: number, w: Win, kmax: number): Side[] {
  const inX = (a: number, b: number) => a >= w.x0 && b <= w.x0 + w.g.w, inZ = (a: number, b: number) => a >= w.z0 && b <= w.z0 + w.g.h;
  const s: Side[] = [];
  if (inZ(rz0, rz0 + n) && inX(rx0 + n - kmax, rx0 + n + kmax)) s.push('E');
  if (inZ(rz0, rz0 + n) && inX(rx0 - kmax, rx0 + kmax)) s.push('W');
  if (inX(rx0, rx0 + n) && inZ(rz0 + n - kmax, rz0 + n + kmax)) s.push('N');
  if (inX(rx0, rx0 + n) && inZ(rz0 - kmax, rz0 + kmax)) s.push('S');
  return s;
}
const distTo = (s: Side, n: number, cx: number, cz: number) => (s === 'E' ? n - 1 - cx : s === 'W' ? cx : s === 'N' ? n - 1 - cz : cz);

export function assemble(regions: Region[], wins: Win[], kmin = 3, kmax = 16) {
  const n = regions[0].g.w;
  for (const r of regions) if (r.g.w !== n || r.g.h !== n) throw new Error(`regions differ in size or are not square (${r.g.w}x${r.g.h})`);
  for (const w of wins) if (w.g.w !== w.g.h) throw new Error(`window ${w.name} is ${w.g.w}x${w.g.h}: square windows only (EA's encoder 0x810720)`);
  const rxs = regions.map(r => r.rx), rzs = regions.map(r => r.rz);
  const nx = Math.max(...rxs) + 1, nz = Math.max(...rzs) + 1, W = nx * n, H = nz * n;
  if (Math.min(...rxs) < 0 || Math.min(...rzs) < 0) throw new Error('region positions start at 0');
  const at = new Map<string, number>();
  regions.forEach((r, i) => { const key = `${r.rx},${r.rz}`; if (at.has(key)) throw new Error(`two regions at ${key}`); at.set(key, i); });
  const has = (rx: number, rz: number) => at.has(`${rx},${rz}`);
  for (const w of wins) if (w.x0 < 0 || w.z0 < 0 || w.x0 + w.g.w > W || w.z0 + w.g.h > H) throw new Error(`window ${w.name} reaches past the block: windows lie inside the block`);
  // jobs: per window and region, the sides with a neighbour that the window reaches past
  const jobs: Job[] = [], failed: Job[] = [];
  regions.forEach((r, ri) => wins.forEach((w, wi) => {
    const nb: Record<Side, [number, number]> = { E: [1, 0], W: [-1, 0], N: [0, 1], S: [0, -1] };
    const sides = reachedSides(r.rx * n, r.rz * n, n, w, kmax).filter(s => has(r.rx + nb[s][0], r.rz + nb[s][1]));
    if (!sides.length) return;
    const c = chooseBand(r.g, w.g, r.rx * n - w.x0, r.rz * n - w.z0, sides, kmin, kmax);
    (c.k > 0 ? jobs : failed).push({ region: ri, win: wi, sides, k: c.k, tried: c.tried });
  }));
  // assembly; src[c] = -1 region's own build, else the window index
  const chunks: Waypoint[][] = new Array(W * H).fill(null).map(() => []), src = new Int32Array(W * H).fill(-2);
  regions.forEach((r, ri) => {
    for (let cz = 0; cz < n; cz++) for (let cx = 0; cx < n; cx++) {
      const bx = r.rx * n + cx, bz = r.rz * n + cz;
      let best = -1, bestD = -1;
      for (const j of jobs) {
        if (j.region !== ri || !j.sides.some(s => distTo(s, n, cx, cz) < j.k)) continue;
        const w = wins[j.win], d = Math.min(bx - w.x0, w.x0 + w.g.w - 1 - bx, bz - w.z0, w.z0 + w.g.h - 1 - bz);
        if (d > bestD) bestD = d, best = j.win;
      }
      chunks[bz * W + bx] = best < 0 ? r.g.chunks[cz * n + cx] : wins[best].g.chunks[(bz - wins[best].z0) * wins[best].g.w + bx - wins[best].x0];
      src[bz * W + bx] = best;
    }
  });
  const block: Graph = { version: regions[0].g.version, w: W, h: H, chunks };
  // gate: every reference lands inside the block, on a waypoint, and on what its own build had there
  const chunkOf = (s: number, ownerRegion: number, bx: number, bz: number): Waypoint[][] | Waypoint[] | null => {
    if (s >= 0) { const w = wins[s]; const x = bx - w.x0, z = bz - w.z0; return x >= 0 && z >= 0 && x < w.g.w && z < w.g.h ? w.g.chunks[z * w.g.w + x] : null; }
    const r = regions[ownerRegion], x = bx - r.rx * n, z = bz - r.rz * n;
    return x >= 0 && z >= 0 && x < n && z < n ? r.g.chunks[z * n + x] : null;
  };
  const key = (ch: unknown) => JSON.stringify(ch);
  const bad: string[] = [], seam = new Map<string, number>();
  const regionOf = (bx: number, bz: number) => at.get(`${Math.floor(bx / n)},${Math.floor(bz / n)}`) ?? -1;
  for (let bz = 0; bz < H; bz++) for (let bx = 0; bx < W; bx++) {
    const ch = chunks[bz * W + bx], s = src[bz * W + bx], owner = regionOf(bx, bz);
    ch.forEach((wp, i) => wp.refs.forEach(r => {
      const tx = bx + refDx(r), tz = bz + refDz(r), twp = r & 0x3ff;
      const where = `chunk ${bx},${bz} wp ${i} -> ${tx},${tz} wp ${twp}`;
      if (tx < 0 || tz < 0 || tx >= W || tz >= H) { bad.push(`${where}: leaves the block`); return; }
      const t = chunks[tz * W + tx];
      if (twp >= t.length) { bad.push(`${where}: no such waypoint (${t.length} in the chunk)`); return; }
      const want = chunkOf(s, owner, tx, tz);
      if (want !== t && (want === null || key(want) !== key(t))) bad.push(`${where}: its build (${s < 0 ? 'region alone' : wins[s].name}) ${want === null ? 'has no such chunk' : 'differs there'}`);
      const ro = regionOf(tx, tz);
      if (ro !== owner) { const k = `${Math.min(owner, ro)}-${Math.max(owner, ro)}`; seam.set(k, (seam.get(k) ?? 0) + 1); }
    }));
  }
  const seams: { a: string; b: string; refs: number }[] = [];
  regions.forEach((r, i) => regions.forEach((q, j) => {
    if (j <= i || Math.abs(r.rx - q.rx) + Math.abs(r.rz - q.rz) !== 1) return;
    seams.push({ a: `${r.rx},${r.rz}`, b: `${q.rx},${q.rz}`, refs: seam.get(`${i}-${j}`) ?? 0 });
  }));
  return { block, jobs, failed, bad, seams, empty: regions.length < nx * nz ? nx * nz - regions.length : 0 };
}

export function cutAndJoin(block: Graph, tile0: [number, number], epoch: number) {
  const tiles = cutTiles(block, tile0), packed = tiles.map(t => packTile(t, epoch));
  const back = enterTiles(packed.map(unpackTile), block.w, block.h, block.version, tile0);
  const a = encodeGraph(block), b = encodeGraph(back);
  if (!a.equals(b)) throw new Error('cut and re-enter differ from the assembled block');
  return { tiles: packed, joined: b, links: packed.reduce((s, t) => s + t.readUInt32LE(24), 0) };
}

// ---- self-check ----
function selfCheck() {
  let n = 0;
  const ref = (wp: number, dx: number, dz: number) => wp | ((dx + 3) << 10) | ((dz + 3) << 13);
  // a grid graph: one waypoint per chunk at its centre, references to the 4 neighbours inside the build; salt changes
  // the flags of chunks in a rect (a "different build there")
  const grid = (w: number, salt?: (cx: number, cz: number) => number): Graph => ({
    version: 1, w, h: w, chunks: Array.from({ length: w * w }, (_, c) => {
      const cx = c % w, cz = Math.floor(c / w), refs: number[] = [];
      for (const [dx, dz] of [[1, 0], [-1, 0], [0, 1], [0, -1]]) if (cx + dx >= 0 && cz + dz >= 0 && cx + dx < w && cz + dz < w) refs.push(ref(0, dx, dz));
      return [{ edges: refs.length, flags: 0x50 | (salt ? salt(cx, cz) : 0), type: 0x10, blocked: false, edgeBytes: true, surface: null, bx: 128, bz: 128, refs, edgeByte: refs.map(() => 7) }];
    }),
  });
  // window builds are the block's own grid: equal to each region alone except next to the region's edges (refs)
  const sub = (g: Graph, x0: number, z0: number, w: number): Graph => {
    const big = grid(g.w);
    return { version: 1, w, h: w, chunks: Array.from({ length: w * w }, (_, c) => big.chunks[(z0 + Math.floor(c / w)) * g.w + x0 + (c % w)]) };
  };
  // 1. tile round trip: pack, hash, unpack, links
  const g32 = grid(32);
  const t = cutTiles(g32, [5, -2]);
  assert.equal(t.length, 4); n++;
  assert.deepEqual([t[3].tx, t[3].tz], [6, -1]); n++;
  const p = packTile(t[0], 7), u = unpackTile(p);
  assert.equal(u.epoch, 7); n++;
  assert.equal(u.links.length, 32); n++;                                       // 16 east + 16 north references leave tile (5,-2)
  assert.ok(u.links.every(l => (l.tdx === 1 && l.tdz === 0 && l.tlc % SIDE === 0) || (l.tdz === 1 && l.tdx === 0 && l.tlc < SIDE))); n++;
  const bad = Buffer.from(p); bad[HEAD + 6 * 256 + 3] ^= 1;
  assert.throws(() => unpackTile(bad), /hash/); n++;                           // a flipped record byte fails the hash
  const g2 = enterTiles(t.map(x => unpackTile(packTile(x, 1))), 32, 32, 1, [5, -2]);
  assert.ok(encodeGraph(g2).equals(encodeGraph(g32))); n++;                    // cut, pack, unpack, enter = byte-equal graph
  assert.throws(() => enterTiles(t, 16, 16, 1, [5, -2]), /outside/); n++;
  assert.equal(unpackStore(packStore([p, p])).length, 2); n++;
  // 2. a 2 x 2 block of 32-chunk regions, one 64-chunk window: the band joins every seam
  const W = 64, block = grid(W);
  const win: Win = { g: sub(block, 0, 0, W), x0: 0, z0: 0, name: 'w' };
  const regs4: Region[] = [0, 1].flatMap(rz => [0, 1].map(rx => ({ rx, rz, g: grid(32) })));
  let a = assemble(regs4, [win], 3, 8);
  assert.equal(a.failed.length, 0); n++;
  assert.equal(a.jobs.length, 4); n++;                                         // the window bands both inner sides of each region
  assert.ok(a.jobs.every(j => j.k === 3 && j.sides.length === 2)); n++;
  assert.deepEqual(a.bad, []); n++;
  assert.deepEqual(a.seams.map(s => s.refs), [64, 64, 64, 64]); n++;            // 32 crossing references each way per seam
  assert.ok(encodeGraph(a.block).equals(encodeGraph(block))); n++;            // the joined block equals the one-build block
  const cj = cutAndJoin(a.block, [0, 0], 1);
  assert.equal(cj.tiles.length, 16); n++;
  assert.ok(cj.joined.equals(encodeGraph(block))); n++;
  // 3. no window: every seam walled, nothing bad (region-alone builds hold no reference past their edge)
  a = assemble(regs4, [], 3, 8);
  assert.deepEqual(a.seams.map(s => s.refs), [0, 0, 0, 0]); n++;
  assert.deepEqual(a.bad, []); n++;
  // 4. a window build that differs on the seam ring: k grows past the difference
  const winD: Win = { g: grid(W, (cx, cz) => (cx >= 27 && cx < 37 && cz >= 4 && cz <= 20 ? 0x20 : 0)), x0: 0, z0: 0, name: 'wd' };
  a = assemble(regs4, [winD], 3, 8);
  assert.deepEqual(a.jobs.map(j => j.k), [7, 7, 3, 3]); n++;                   // d 0..4 from the seam differ: the ring of k 7 is d 5..8
  assert.deepEqual(a.bad, []); n++;
  // 5. a band that cannot close (window differs everywhere): job failed, the region keeps its own chunks, refs gated
  const winX: Win = { g: grid(W, () => 0x20), x0: 0, z0: 0, name: 'wx' };
  a = assemble(regs4, [winX], 3, 6);
  assert.equal(a.jobs.length, 0); n++;
  assert.equal(a.failed.length, 4); n++;
  // 6. the gate: a region-alone build with a reference past its edge (G-504 says EA never makes one) is refused
  const regsC: Region[] = regs4.map(r => ({ ...r, g: { ...r.g, chunks: [...r.g.chunks] } }));
  const e = regsC[0].g.chunks[5 * 32 + 31][0];
  regsC[0].g.chunks[5 * 32 + 31] = [{ ...e, edges: e.edges + 1, refs: [...e.refs, ref(0, 1, 0)], edgeByte: [...e.edgeByte, 7] }];
  a = assemble(regsC, [], 3, 8);
  assert.equal(a.bad.length, 1); n++;
  assert.match(a.bad[0], /region alone\) has no such chunk/); n++;
  // 7. non-square window refused, window outside the block refused
  assert.throws(() => assemble(regs4, [{ g: { version: 1, w: 64, h: 32, chunks: [] }, x0: 0, z0: 0, name: 'ns' }]), /square/); n++;
  assert.throws(() => assemble(regs4, [{ g: grid(64), x0: 8, z0: 0, name: 'out' }]), /past the block/); n++;
  // 8. the cut command end to end on files: 4 region graphs and the window as raw RTData files, a manifest
  const tmp = mkdtempSync(join(tmpdir(), 'lr-cut-'));
  try {
    regs4.forEach(r => writeFileSync(join(tmp, `r${r.rx}${r.rz}.rtdata`), encodeGraph(r.g)));
    writeFileSync(join(tmp, 'win.rtdata'), encodeGraph(win.g));
    writeFileSync(join(tmp, 'm.json'), JSON.stringify({ regions: regs4.map(r => ({ rx: r.rx, rz: r.rz, graph: `r${r.rx}${r.rz}.rtdata` })), windows: [{ graph: 'win.rtdata', x0: 0, z0: 0 }], tile0: [10, 20] }));
    assert.equal(runCut(join(tmp, 'm.json'), join(tmp, 'out'), 3, 8, 1, () => {}), true); n++;
    const st = unpackStore(readFileSync(join(tmp, 'out', 'tiles.lrts')));
    assert.equal(st.length, 16); n++;
    assert.deepEqual([unpackTile(st[15]).tx, unpackTile(st[15]).tz], [13, 23]); n++;
    assert.ok(readFileSync(join(tmp, 'out', 'block.rtdata')).equals(encodeGraph(block))); n++;
  } finally { rmSync(tmp, { recursive: true, force: true }); }
  console.log(`lr-cut self-check: PASS (${n} checks)`);
}

// ---- the cut command ----
export function runCut(manifest: string, out: string, kmin = 3, kmax = 16, epoch = 1, log = console.log): boolean {
  const base = dirname(resolve(manifest)), m = JSON.parse(readFileSync(manifest, 'utf8'));
  const regions: Region[] = m.regions.map((r: { rx: number; rz: number; graph: string }) => ({ rx: r.rx, rz: r.rz, g: loadGraph(resolve(base, r.graph)) }));
  const wins: Win[] = (m.windows ?? []).map((w: { graph: string; x0: number; z0: number }) => ({ g: loadGraph(resolve(base, w.graph)), x0: w.x0, z0: w.z0, name: w.graph }));
  const a = assemble(regions, wins, kmin, kmax);
  const rname = (i: number) => `${regions[i].rx},${regions[i].rz}`;
  const report = { jobs: a.jobs.map(j => ({ region: rname(j.region), window: wins[j.win].name, sides: j.sides.join(''), k: j.k, tried: j.tried })),
    failed: a.failed.map(j => ({ region: rname(j.region), window: wins[j.win].name, sides: j.sides.join(''), tried: j.tried })),
    seams: a.seams, badRefs: a.bad.length, badFirst: a.bad.slice(0, 20), emptyRegions: a.empty };
  mkdirSync(out, { recursive: true });
  for (const j of report.jobs) log(`band ${j.region} ${j.sides} from ${j.window}: ${j.k} chunks`);
  for (const j of report.failed) log(`band ${j.region} ${j.sides} from ${j.window}: none (widen --kmax or another window)`);
  for (const s of a.seams) log(`seam ${s.a} | ${s.b}: ${s.refs} crossing references${s.refs ? '' : ' (WALLED)'}`);
  if (a.bad.length) {
    writeFileSync(join(out, 'lr-cut.json'), JSON.stringify(report, null, 1));
    log(`FAIL: ${a.bad.length} references do not land on their own build's chunk (first: ${a.bad[0]}); nothing written but lr-cut.json`);
    return false;
  }
  const tile0 = (m.tile0 ?? [0, 0]) as [number, number], cj = cutAndJoin(a.block, tile0, epoch);
  writeFileSync(join(out, 'tiles.lrts'), packStore(cj.tiles));
  writeFileSync(join(out, 'block.rtdata'), cj.joined);
  writeFileSync(join(out, 'lr-cut.json'), JSON.stringify({ ...report, tiles: cj.tiles.length, links: cj.links, block: [a.block.w, a.block.h] }, null, 1));
  log(`cut: ${cj.tiles.length} tiles (${cj.links} seam links), block ${a.block.w}x${a.block.h} chunks, cut + enter byte-equal; written to ${out}`);
  return true;
}

// ---- CLI (only when run directly) ----
const [cmd, ...args] = process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url) ? process.argv.slice(2) : ['--imported'];
if (cmd === '--imported') { /* imported as a module */ }
else if (cmd === '--self-check') selfCheck();
else if (cmd === 'fixture') {  // the C++ host check's input (native/atlas/test-longroute): a 64 x 64-chunk walk grid at tile0 (10, 20)
  if (!args[0]) throw new Error('usage: fixture <out.lrts>');
  const w = 64, ref = (dx: number, dz: number) => ((dx + 3) << 10) | ((dz + 3) << 13);
  const g: Graph = { version: 2, w, h: w, chunks: Array.from({ length: w * w }, (_, c) => {
    const cx = c % w, cz = Math.floor(c / w), refs = [[1, 0], [-1, 0], [0, 1], [0, -1]].filter(([dx, dz]) => cx + dx >= 0 && cz + dz >= 0 && cx + dx < w && cz + dz < w).map(([dx, dz]) => ref(dx, dz));
    return [{ edges: refs.length, flags: 0x50, type: 0x10, blocked: false, edgeBytes: true, surface: 0, bx: 128, bz: 128, refs, edgeByte: refs.map(() => 7) }];
  }) };
  writeFileSync(args[0], packStore(cutAndJoin(g, [10, 20], 1).tiles));
  console.log(`fixture: 16 tiles written to ${args[0]}`);
} else if (cmd === 'cut') {
  const opt = (k: string, d: string) => { const i = args.indexOf(k); return i >= 0 ? args[i + 1] : d; };
  if (!args[0] || !args.includes('--out')) throw new Error('usage: cut <manifest.json> --out <dir> [--kmin 3] [--kmax 16] [--epoch 1]');
  if (!runCut(args[0], opt('--out', ''), Number(opt('--kmin', '3')), Number(opt('--kmax', '16')), Number(opt('--epoch', '1')))) process.exit(1);
} else throw new Error('usage: cut <manifest.json> --out <dir> | --self-check (see the file header)');
