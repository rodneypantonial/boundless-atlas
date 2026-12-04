// Stitched-world route (docs/004, docs/065 §6). Step 1 (§3.2): join the heightmaps of equal-size worlds on a grid (2 x 2 by default)
// into one heightmap PNG for Create a World, and list the source lots at their new positions. Step 2 (§3.7): carry terrain
// paint, roads, cell keys, bounds, lot ids and layer object lists across as merged resource bodies and tables.
// Reads world packages or Sims3Packs from an ignored folder as data only; the outputs hold creator / EA content and
// stay outside git. Routing is never merged: Create a World rebuilds it.
//
// File facts used [verified on 5 worlds, docs/004 §3.1]:
//   Sims3Pack: "TS3Pack" within the first 8 bytes, u16, u32 XML length, XML part list, then the parts
//   0x90624C1B: u32 size x / z in metres at +10 / +14
//   0x2AD195F2: u32 w, u32 h (size + 1), f32 scale, f32, u32, u16 samples row by row (row = z, column = x);
//     height in metres = sample x scale
//   0xD063545B (one per lot, versions 45 and 69): u16 version, 24 bytes, three strings (u32 count + UTF-16; the first
//     is the lot name), f32 x, y, z, f32 rotation (radians), u32 size x, u32 size z
//   the lot position is the corner the rectangle grows from: x = lot.x + u cos r + v sin r, z = lot.z - u sin r + v cos r
//     for u in 0..size x, v in 0..size z; the lot id is the resource instance
//   Step 2 formats (0x3D8632D0, 0x05DA8AF6, 0x9063660D, 0x9063660E, 0x03D86EA4, 0x04A4D951): at their parsers below
// Sea level per world: read from its sea record 0xB074ACE6 (docs/063); --sea a,b,c,d overrides.
//
// Usage: node tools/world-stitch.ts info <world>...
//        node tools/world-stitch.ts layout [--grid CxR] [--sea a,b,...] [--prefer-water] [--repeat 1] [--seed 1] [--top 5]
//          [--write <layout.json>] [--ini <atlas.ini>] <world>...
//        node tools/world-stitch.ts stitch --out <dir> [--grid CxR] [--sea a,b,...] [--layout i,j,-,k | --layout-file <layout.json>]
//          [--seam 96] [--max-height 300] [--slope 0.5] [--smooth 16] [--no-carry] [--ini <atlas.ini>] <world>...
//        node tools/world-stitch.ts split|repair|check ...   region files of a world set (docs/022 §3-§5): tools/world-regions.ts
//        node tools/world-stitch.ts window cut|merge ...    seam window of a set (docs/047 CW-3): tools/world-window.ts
//        node tools/world-stitch.ts --self-check        synthetic fixtures, no game data (also runs the region self-checks)
// --slope caps the slope the seam blend adds (m per m; the band widens where the mismatch is large), --smooth is the
// radius in metres of the mean taken along the seam line. stitch also runs step 2 unless --no-carry is given.
// --layout lists one world index per slot of the grid, row by row ((0,0), (1,0), ... as (column x, row z)); - = a sea slot.
// --grid defaults to 2x2 for four worlds, else the smallest square that holds them; a non-square grid is padded to a
// square with sea slots (GridShape). layout searches the grid (tools/stitch-grid.ts: exhaustive for small sets, seeded
// annealing above) and prints the top layouts with their score terms; --write keeps the best for stitch --layout-file.
// Both check the stitched size against the bound the --ini switches allow (default native/atlas/atlas.ini); stitch
// writes nothing past it. A world in two slots is refused (docs/065 Q-065-4); --repeat allows it in layout only.
import assert from 'node:assert/strict';
import { existsSync, readFileSync, writeFileSync, mkdirSync, renameSync } from 'node:fs';
import { join, basename } from 'node:path';
import { parseArgs } from 'node:util';
import { deflateSync, inflateSync, crc32 } from 'node:zlib';
import { createHash } from 'node:crypto';
import { formatLayout, gridModel, seaFill, searchLayouts, squareGrid } from './stitch-grid.ts';
import { LAYER_TYPES, T_OBJLIST, T_REFS, LOT_LOCAL_TYPES, T_LOTROUTING, T_LOTPOINTS, shiftObjectList, synthObjectList, parseObjectList, translateLot, lotPosAt, type LotRes } from './world-objects.ts';

const T_LAYER = 0x90624c1b, T_HEIGHT = 0x2ad195f2, T_LOT = 0xd063545b;
const T_BOUNDS2 = 0x06ce4804, T_BLEND = 0x3d8632d0, T_MASK = 0x05da8af6, T_WTXT = 0x9063660d;
export const T_ROAD = 0x9063660e;
const T_CELL = 0x033b2b66, T_CELL2 = 0xae39399f, T_LAYERHDR = 0x03d86ea4, T_LAYEROBJ = 0x04a4d951;
// A lot's stored imposter: eight keys with instance = lot id (docs/021 §2, `Lot/ImpostorKeyList`): three models 0x01661233
// (lot, ponds, holiday lights) and five images 0x00B2D882. Without them the game retries the imposter every frame.
const T_IMPMODEL = 0x01661233, T_IMPIMAGE = 0x00b2d882;
export const IMPOSTER_KEYS: [number, number][] = [[T_IMPMODEL, 0x00b0c507], [T_IMPMODEL, 0x001da7e9], [T_IMPMODEL, 0x001064ca],
  [T_IMPIMAGE, 0x00b0c507], [T_IMPIMAGE, 0x007e7555], [T_IMPIMAGE, 0x001da7e9], [T_IMPIMAGE, 0x00bc1e4c], [T_IMPIMAGE, 0x00bc1e54]];
const LOT_STEP = new Set<number>([T_LOT, T_OBJLIST, T_LOTROUTING, T_LOTPOINTS, ...LOT_LOCAL_TYPES]); // every type of a whole lot (step 8)
const STEP2_TYPES = [...new Set([T_BOUNDS2, T_BLEND, T_MASK, T_WTXT, T_ROAD, T_CELL, T_CELL2, T_LAYERHDR, T_LAYEROBJ, T_OBJLIST, T_REFS, T_IMPMODEL, T_IMPIMAGE, ...LOT_LOCAL_TYPES, T_LOTROUTING, T_LOTPOINTS])];
const hex = (n: number | bigint, w = 8) => '0x' + n.toString(16).toUpperCase().padStart(w, '0');
const PART_RE = /<PackagedFile>[\s\S]*?<Length>(\d+)<\/Length>\s*<Offset>(\d+)<\/Offset>[\s\S]*?<\/PackagedFile>/g;

// RefPack (EA QFS) decompression as used by DBPF 2.0 resources.
export function refpack(src: Buffer): Buffer {
  let p = 0;
  const flags = src[p++];
  if (src[p++] !== 0xfb) throw new Error('not RefPack');
  const sizeBytes = flags & 0x80 ? 4 : 3;
  if (flags & 0x01) p += sizeBytes;
  let size = 0;
  for (let i = 0; i < sizeBytes; i++) size = size * 256 + src[p++];
  const out = Buffer.alloc(size);
  let o = 0;
  for (;;) {
    const b0 = src[p++];
    let plain: number, copy = 0, off = 0;
    if (b0 < 0x80) { const b1 = src[p++]; plain = b0 & 3; copy = ((b0 & 0x1c) >> 2) + 3; off = ((b0 & 0x60) << 3) + b1 + 1; }
    else if (b0 < 0xc0) { const b1 = src[p++], b2 = src[p++]; plain = b1 >> 6; copy = (b0 & 0x3f) + 4; off = ((b1 & 0x3f) << 8) + b2 + 1; }
    else if (b0 < 0xe0) { const b1 = src[p++], b2 = src[p++], b3 = src[p++]; plain = b0 & 3; copy = ((b0 & 0x0c) << 6) + b3 + 5; off = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1; }
    else if (b0 < 0xfc) plain = ((b0 & 0x1f) << 2) + 4;
    else { plain = b0 & 3; src.copy(out, o, p, p + plain); o += plain; break; }
    src.copy(out, o, p, p + plain); o += plain; p += plain;
    for (let i = 0; i < copy; i++, o++) out[o] = out[o - off]; // byte-wise: ranges may overlap
  }
  if (o !== size) throw new Error(`RefPack size mismatch ${o} != ${size}`);
  return out;
}

// Every resource of the wanted types in a DBPF 2.0 package; a body is unpacked when first read.
export type Res = { type: number; group: number; instance: bigint; readonly body: Buffer };
export function readResources(pkg: Buffer, types: number[] | null): Res[] { // null: every type
  if (pkg.toString('latin1', 0, 4) !== 'DBPF') throw new Error('not a DBPF package');
  const count = pkg.readUInt32LE(36);
  let p = pkg.readUInt32LE(64);
  const flags = pkg.readUInt32LE(p); p += 4;
  const cType = flags & 1 ? pkg.readUInt32LE((p += 4) - 4) : 0;
  const cGroup = flags & 2 ? pkg.readUInt32LE((p += 4) - 4) : 0;
  const cHi = flags & 4 ? pkg.readUInt32LE((p += 4) - 4) : 0;
  const out: Res[] = [];
  for (let i = 0; i < count; i++) {
    const type = flags & 1 ? cType : pkg.readUInt32LE((p += 4) - 4);
    const group = flags & 2 ? cGroup : pkg.readUInt32LE((p += 4) - 4);
    const hi = flags & 4 ? cHi : pkg.readUInt32LE((p += 4) - 4);
    const lo = pkg.readUInt32LE(p), offset = pkg.readUInt32LE(p + 4), fileSize = pkg.readUInt32LE(p + 8) & 0x7fffffff, compressed = pkg.readUInt16LE(p + 16);
    p += 20;
    if (types && !types.includes(type)) continue;
    const data = pkg.subarray(offset, offset + fileSize);
    if (compressed !== 0 && compressed !== 0xffff) throw new Error(`entry 0x${type.toString(16)} has compression 0x${compressed.toString(16)}`);
    let body: Buffer | undefined;
    out.push({ type, group, instance: (BigInt(hi) << 32n) | BigInt(lo), get body() { return body ??= compressed === 0xffff ? refpack(data) : data; } });
  }
  return out;
}

// The world package inside a Sims3Pack: the largest packaged part.
export function unpackSims3Pack(buf: Buffer): Buffer {
  const m0 = buf.indexOf('TS3Pack');
  if (m0 < 0 || m0 > 8) throw new Error('not a Sims3Pack');
  const xmlLen = buf.readUInt32LE(m0 + 9), base = m0 + 13 + xmlLen;
  const parts = [...buf.toString('utf8', m0 + 13, base).matchAll(PART_RE)].map(m => ({ len: +m[1], off: +m[2] }));
  if (!parts.length) throw new Error('Sims3Pack lists no parts');
  const big = parts.sort((a, b) => b.len - a.len)[0];
  return buf.subarray(base + big.off, base + big.off + big.len);
}

export type Lot = { name: string; x: number; y: number; z: number; rot: number; sx: number; sz: number; id?: bigint };
// A copy of the lot record with its first string (the name) set; CAW saves no lot with a blank name (docs/063 §13: 279 of 461).
export function setLotName(b: Buffer, name: string): Buffer {
  const n = b.readUInt32LE(26), s = Buffer.from(name, 'utf16le'), len = Buffer.alloc(4); len.writeUInt32LE(name.length);
  if (n > 512) throw new Error(`lot record: string 0 length ${n}`);
  return Buffer.concat([b.subarray(0, 26), len, s, b.subarray(30 + 2 * n)]);
}
export function parseLot(b: Buffer): Lot {
  let o = 26, name = '';
  for (let i = 0; i < 3; i++) {
    const n = b.readUInt32LE(o);
    if (n > 512) throw new Error(`lot record: string ${i} length ${n}`);
    if (i === 0) name = b.toString('utf16le', o + 4, o + 4 + n * 2);
    o += 4 + n * 2;
  }
  const lot = { name, x: b.readFloatLE(o), y: b.readFloatLE(o + 4), z: b.readFloatLE(o + 8), rot: b.readFloatLE(o + 12), sx: b.readUInt32LE(o + 16), sz: b.readUInt32LE(o + 20) };
  if (!(lot.sx >= 1 && lot.sx <= 64 && lot.sz >= 1 && lot.sz <= 64 && Number.isFinite(lot.x + lot.y + lot.z + lot.rot))) throw new Error(`lot record not as decoded (size ${lot.sx} x ${lot.sz})`);
  return lot;
}

export type World = { name: string; size: number; sea: number; h: Float32Array; lots: Lot[]; badLots: number; res: Res[] }; // h: (size + 1)^2 metres, row = z
// Sea record 0xB074ACE6: u16 version, f32 sea level (docs/063 beach check; the CAW host's GetSeaLevel agrees: Great Sunset Valley 28.07).
export const T_SEA = 0xb074ace6;
export const seaLevelOf = (b: Buffer) => b.readFloatLE(2);
export function loadWorld(file: string): World {
  let buf = readFileSync(file);
  if (buf.toString('latin1', 0, 4) !== 'DBPF') buf = unpackSims3Pack(buf);
  const res = readResources(buf, [T_LAYER, T_HEIGHT, T_LOT, T_SEA, ...STEP2_TYPES]);
  const seaRec = res.find(r => r.type === T_SEA)?.body;
  const layer = res.find(r => r.type === T_LAYER)?.body, hm = res.find(r => r.type === T_HEIGHT)?.body;
  if (!layer || !hm) throw new Error(`${file}: no bounds or heightmap resource`);
  const size = layer.readUInt32LE(10), w = hm.readUInt32LE(0), scale = hm.readFloatLE(8);
  if (layer.readUInt32LE(14) !== size || w !== size + 1 || hm.readUInt32LE(4) !== w || hm.length !== 20 + w * w * 2) throw new Error(`${file}: not a square world with a size + 1 heightmap`);
  const h = new Float32Array(w * w);
  for (let i = 0; i < h.length; i++) h[i] = hm.readUInt16LE(20 + i * 2) * scale;
  const lots: Lot[] = []; let badLots = 0;
  for (const r of res) if (r.type === T_LOT) { try { const l = { ...parseLot(r.body), id: r.instance }; if (l.x < 0 || l.x > size || l.z < 0 || l.z > size) throw new Error('outside'); lots.push(l); } catch { badLots++; } }
  return { name: basename(file).replace(/\.(sims3pack|world|package)$/i, ''), size, sea: seaRec ? seaLevelOf(seaRec) : NaN, h, lots, badLots, res };
}

// A grid of equal slots (docs/065 §6). A layout lists one world index per slot, row by row; -1 = an empty slot (sea
// floor). The stitched world is always square: EA's routing encoder takes a chunk's z from c div h, so a non-square
// world gets wrong references (tools/seam-band.ts, s3 docs/99 §1.2); a cols x rows grid is padded to the larger side.
export type GridShape = { cols: number; rows: number };
export const G2: GridShape = { cols: 2, rows: 2 };
export const slotsOf = (g: GridShape): [number, number][] => Array.from({ length: g.cols * g.rows }, (_, i) => [i % g.cols, Math.floor(i / g.cols)]); // (column x, row z)
// Inner seams as [slot A, slot B, axis]: A's max edge meets B's min edge on that axis; x seams row by row, then z seams.
export const seamsOf = (g: GridShape): [number, number, 'x' | 'z'][] => [
  ...slotsOf(g).flatMap(([c], i): [number, number, 'x'][] => (c + 1 < g.cols ? [[i, i + 1, 'x']] : [])),
  ...slotsOf(g).flatMap(([, r], i): [number, number, 'z'][] => (r + 1 < g.rows ? [[i, i + g.cols, 'z']] : []))];
const QUADS = slotsOf(G2), SEAMS = seamsOf(G2); // the 2 x 2 grid: [[0, 0], [1, 0], [0, 1], [1, 1]]; [[0, 1, x], [2, 3, x], [0, 2, z], [1, 3, z]]
export const permutations = (n: number[]): number[][] => n.length <= 1 ? [n] : n.flatMap((v, i) => permutations([...n.slice(0, i), ...n.slice(i + 1)]).map(p => [v, ...p]));

export function edge(w: World, shift: number, axis: 'x' | 'z', max: boolean): Float32Array {
  const n = w.size + 1, e = new Float32Array(n), k = max ? w.size : 0;
  for (let i = 0; i < n; i++) e[i] = (axis === 'x' ? w.h[i * n + k] : w.h[k * n + i]) + shift;
  return e;
}
// Share of land (above the world's sea + 0.5 m) in the band 20-150 m in from one edge. Under 15% on either side makes
// the seam a water seam: the shared sea joins the two worlds and no road is needed (tools/seam-roads.ts rule S1).
export function landShare(w: World, axis: 'x' | 'z', max: boolean): number {
  if (!Number.isFinite(w.sea)) return 1;
  const n = w.size + 1; let k = 0, t = 0;
  for (let d = 20; d <= Math.min(150, w.size); d += 10) {
    const c = max ? w.size - d : d;
    for (let i = 0; i < n; i += 8) { t++; if ((axis === 'x' ? w.h[i * n + c] : w.h[c * n + i]) > w.sea + 0.5) k++; }
  }
  return k / t;
}
export type SeamStat = { seam: string; mean: number; p95: number; max: number; land: [number, number] };
// An empty slot (-1) is sea floor at `fill` m with no land; a seam between two empty slots is left out.
export function seamStats(worlds: World[], shifts: number[], layout: number[], grid = G2, fill = 0): { score: number; landSeams: number; seams: SeamStat[] } {
  const n = worlds[0].size + 1, side = (s: number, axis: 'x' | 'z', max: boolean) => layout[s] < 0 ? new Float32Array(n).fill(fill) : edge(worlds[layout[s]], shifts[layout[s]], axis, max);
  const name = (s: number) => layout[s] < 0 ? '(sea)' : worlds[layout[s]].name, share = (s: number, axis: 'x' | 'z', max: boolean) => layout[s] < 0 ? 0 : landShare(worlds[layout[s]], axis, max);
  const seams = seamsOf(grid).filter(([a, b]) => layout[a] >= 0 || layout[b] >= 0).map(([a, b, axis]) => {
    const ea = side(a, axis, true), eb = side(b, axis, false);
    const d = Float32Array.from(ea, (v, i) => Math.abs(v - eb[i])).sort();
    const land: [number, number] = [share(a, axis, true), share(b, axis, false)];
    return { seam: `${name(a)} ${axis}Max | ${name(b)} ${axis}0`, mean: d.reduce((s, v) => s + v, 0) / d.length, p95: d[Math.floor(d.length * 0.95)], max: d[d.length - 1], land };
  });
  return { score: seams.reduce((s, v) => s + v.mean, 0) / Math.max(1, seams.length), landSeams: seams.filter(s => Math.min(...s.land) >= 0.15).length, seams };
}
// preferWater: fewest land seams first (worlds meet on their water sides, islands joined by the sea), then mismatch
export function rankLayouts(worlds: World[], shifts: number[], preferWater = false) {
  return permutations([0, 1, 2, 3]).map(layout => ({ layout, ...seamStats(worlds, shifts, layout) }))
    .sort((a, b) => (preferWater ? a.landSeams - b.landSeams : 0) || a.score - b.score);
}

// Vertical shift per world so every sea level lands on the highest one (no height goes below zero).
export const seaShifts = (sea: number[]) => sea.map(s => Math.max(...sea) - s);

// Stitched heights, (2 x size + 1)^2 metres. Each quadrant keeps its own seam samples while blending ("wide" grid of
// 2 x (size + 1) per side); both copies of a seam sample end on their mean, then the copies collapse into one.
// Seam rules beyond the plain mean (all off by default):
//   sea: where the lower edge is under this level the seam takes the lower edge instead of the mean (full weight from
//     2 m under), so a sea floor is not pulled up into a shelf next to a hill; the hill side runs down to it instead
//   smooth: the seam height is a running mean over this many metres each way along the seam line, so one side's
//     small relief is not printed onto the other side as stripes
//   slope: the band of a line widens until the slope the blend adds stays under this (smoothstep peak = 1.5 x
//     difference / band), up to half a quadrant
export type SeamOpts = { sea?: number; smooth?: number; slope?: number };
// A grid (square, see GridShape): every inner seam line is blended the same way, x lines first, then z lines; the bands
// of two lines never meet (each side reaches at most half a slot). An empty slot (-1) is flat at `fill` m.
export function stitchHeights(worlds: World[], shifts: number[], layout: number[], band: number, opts: SeamOpts = {}, grid = G2, fill = 0): { h: Float32Array; n: number; steepest: number; reach: number } {
  if (grid.cols !== grid.rows || layout.length !== grid.cols * grid.rows) throw new Error(`stitchHeights: square grid and one slot each expected (${grid.cols} x ${grid.rows}, ${layout.length} slots)`);
  const S = worlds[0].size, q = S + 1, G = grid.cols, W = G * q, wide = new Float32Array(W * W);
  const { sea = -Infinity, smooth = 0, slope = Infinity } = opts;
  band = Math.min(band, S);
  slotsOf(grid).forEach(([c, r], slot) => {
    const w = layout[slot] < 0 ? undefined : worlds[layout[slot]], sh = w ? shifts[layout[slot]] : 0;
    for (let z = 0; z < q; z++) for (let x = 0; x < q; x++) wide[(r * q + z) * W + c * q + x] = w ? w.h[z * q + x] + sh : fill;
  });
  const fall = (t: number) => 1 - t * t * (3 - 2 * t); // 1 at the seam, 0 at the band edge
  let reach = band;
  const blend = (at: (line: number, pos: number) => number, k: number) => { // seam line between slot k - 1 and slot k
    const tgt = new Float64Array(W), sum = new Float64Array(W + 1), e0 = k * q - 1;
    for (let line = 0; line < W; line++) {
      const a = wide[at(line, e0)], b = wide[at(line, e0 + 1)], lo = Math.min(a, b), t = Math.min(1, Math.max(0, (sea - lo) / 2));
      tgt[line] = (a + b) / 2 * (1 - t) + lo * t; sum[line + 1] = sum[line] + tgt[line];
    }
    for (let line = 0; line < W; line++) {
      const i0 = Math.max(0, line - smooth), i1 = Math.min(W, line + smooth + 1), m = (sum[i1] - sum[i0]) / (i1 - i0);
      for (const [edge, dir] of [[e0, -1], [e0 + 1, 1]]) {
        const diff = m - wide[at(line, edge)], B = Math.min(S >> 1, Math.max(band, Math.ceil(1.5 * Math.abs(diff) / slope)));
        if (B > reach) reach = B;
        for (let d = 0; d < B; d++) wide[at(line, edge + dir * d)] += diff * fall(d / B);
      }
    }
  };
  for (let k = 1; k < G; k++) blend((z, x) => z * W + x, k); // x seams: the two columns either side of each line, every row
  for (let k = 1; k < G; k++) blend((x, z) => z * W + x, k); // z seams: the two rows either side of each line, every column
  const n = G * S + 1, h = new Float32Array(n * n), src = (i: number) => { const c = i ? Math.ceil(i / S) - 1 : 0; return c * q + i - c * S; };
  // with smooth > 0 the two copies of an x-seam sample can differ a little after the z pass; the first copy is kept
  for (let z = 0; z < n; z++) for (let x = 0; x < n; x++) h[z * n + x] = wide[src(z) * W + src(x)];
  let steepest = 0; // largest height step between neighbours inside the bands, metres per metre
  for (let k = 1; k < G; k++) for (let z = 0; z < n; z++) for (let x = Math.max(1, k * S - reach); x <= Math.min(n - 1, k * S + reach); x++) steepest = Math.max(steepest, Math.abs(h[z * n + x] - h[z * n + x - 1]), Math.abs(h[x * n + z] - h[(x - 1) * n + z]));
  return { h, n, steepest, reach };
}

// Height step across each half of the two seam lines, measured d metres either side (the CAW harness `seam` step
// measures the same way, docs/009 §5).
// S: the slot size (every line k x S, 0 < k, each slot's stretch of it); default the 2 x 2 grid's.
export function seamSteps(h: Float32Array, n: number, d: number, S = (n - 1) / 2): { seam: string; max: number; at: number; mean: number }[] {
  const out = [], G = (n - 1) / S;
  for (const axis of ['z', 'x'] as const) for (let k = 1; k < G; k++) for (let half = 0; half < G; half++) {
    let max = 0, at = 0, sum = 0; const L = k * S;
    for (let i = half * S; i < half * S + S; i++) {
      const v = Math.abs(axis === 'z' ? h[(L + d) * n + i] - h[(L - d) * n + i] : h[i * n + L + d] - h[i * n + L - d]);
      sum += v; if (v > max) { max = v; at = i; }
    }
    out.push({ seam: `${axis} = ${L}, ${axis === 'z' ? 'x' : 'z'} ${half * S}..${half * S + S}`, max, at, mean: sum / S });
  }
  return out;
}

// 16-bit grey PNG (filter 0 on every row).
export function png16(px: Uint16Array, w: number, h: number): Buffer {
  const raw = Buffer.alloc(h * (1 + w * 2));
  for (let y = 0; y < h; y++) for (let x = 0, o = y * (1 + w * 2) + 1; x < w; x++, o += 2) raw.writeUInt16BE(px[y * w + x], o);
  const chunk = (type: string, data: Buffer) => { const b = Buffer.alloc(12 + data.length); b.writeUInt32BE(data.length, 0); b.write(type, 4, 'latin1'); data.copy(b, 8); b.writeUInt32BE(crc32(b.subarray(4, 8 + data.length)), 8 + data.length); return b; };
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4); ihdr[8] = 16; // colour type 0, no interlace
  return Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), chunk('IHDR', ihdr), chunk('IDAT', deflateSync(raw, { level: 6 })), chunk('IEND', Buffer.alloc(0))]);
}

// Points of a lot's rectangle every `step` metres, corners included, in the lot's own world. The position is the
// corner the rectangle grows from and the rotation turns x towards -z [verified: under this reading 367 of 463 lots
// of four worlds lie on terrain that is flat at the lot height to 95% or more; the next best reading reaches 239].
export function lotPoints(l: Lot, step = 2): [number, number][] {
  const c = Math.cos(l.rot), s = Math.sin(l.rot), out: [number, number][] = [];
  for (let u = 0; u <= l.sx; u = u < l.sx ? Math.min(l.sx, u + step) : u + 1) for (let v = 0; v <= l.sz; v = v < l.sz ? Math.min(l.sz, v + step) : v + 1) out.push([l.x + u * c + v * s, l.z - u * s + v * c]);
  return out;
}
// Share of a lot's points whose terrain is within 0.15 m of the lot height.
export function lotFlat(w: World, l: Lot): number {
  const n = w.size + 1, pts = lotPoints(l);
  return pts.filter(([x, z]) => x >= 0 && z >= 0 && x <= w.size && z <= w.size && Math.abs(w.h[Math.round(z) * n + Math.round(x)] - l.y) < 0.15).length / pts.length;
}

// Coast gate: a kept lot that touches its source sea (lowest terrain under it within `margin` of the sea record, or a
// beach / sand / cay name) must keep its height above the water in the stitched world within `tol` m. It catches a
// lift that does not match the sea step (docs/063 beach check: Isla Paradiso lifted 9 m, sea up 1.6 m -> beaches inland).
// A world with no sea record (sea NaN) is skipped.
export const COAST_NAME = /beach|sand|cay|shore|pier|dock|cove/i;
export function coastGate(worlds: World[], layout: number[], stitchedSea: number, h: Float32Array, n: number, keep: Set<bigint>, margin = 0.5, tol = 1, grid = G2) {
  const S = worlds[0].size, q = S + 1, checked: string[] = [], failed: string[] = [];
  slotsOf(grid).forEach(([c, r], slot) => {
    const w = worlds[layout[slot]];
    if (!w || !Number.isFinite(w.sea)) return;
    for (const l of w.lots) {
      if (l.id === undefined || !keep.has(l.id)) continue;
      const pts = lotPoints(l).map(([x, z]) => [Math.min(S, Math.max(0, Math.round(x))), Math.min(S, Math.max(0, Math.round(z)))]);
      const src = Math.min(...pts.map(([x, z]) => w.h[z * q + x])) - w.sea;
      if (src > margin && !COAST_NAME.test(l.name)) continue;
      const out = Math.min(...pts.map(([x, z]) => h[(z + r * S) * n + x + c * S])) - stitchedSea;
      const row = `${hex(l.id, 16)} ${l.name || '(blank)'} (${w.name}): ${src.toFixed(2)} -> ${out.toFixed(2)} m above the sea`;
      checked.push(row); if (Math.abs(out - src) > tol) failed.push(row);
    }
  });
  return { checked, failed };
}

// Repeats are refused: a world in two slots would carry its lot, object and resource ids twice, and object ids inside
// object lists cannot be re-keyed safely without knowing every reference to them (docs/065 Q-065-4).
export function checkLayout(layout: number[], worlds: number, slots: number): void {
  if (layout.length !== slots) throw new Error(`--layout needs ${slots} slots (one world index or - for sea per slot), got ${layout.length}`);
  const at = new Map<number, number>();
  layout.forEach((w, s) => {
    if (w === -1) return;
    if (!Number.isInteger(w) || w < 0 || w >= worlds) throw new Error(`--layout slot ${s}: ${w} is not a world index 0..${worlds - 1} or -`);
    if (at.has(w)) throw new Error(`--layout: world ${w} in slots ${at.get(w)} and ${s}: the same world twice would repeat its lot, object and instance ids; re-keying them is not built (docs/065 Q-065-4)`);
    at.set(w, s);
  });
  if (!at.size) throw new Error('--layout places no world');
}
// grid: cols x rows slots (default 2 x 2); a non-square grid is padded to a square with sea slots (GridShape).
export function stitch(worlds: World[], sea: number[], layout: number[] | undefined, band: number, maxHeight: number, opts: SeamOpts = {}, grid = G2) {
  if (sea.length !== worlds.length) throw new Error('one sea level per world');
  const S = worlds[0].size;
  if (worlds.some(w => w.size !== S)) throw new Error(`world sizes differ: ${worlds.map(w => w.size).join(', ')}`);
  const g2 = grid.cols === 2 && grid.rows === 2 && worlds.length === 4, shifts = seaShifts(sea), fill = seaFill(worlds, shifts, Math.max(...sea));
  const ranked = g2 ? rankLayouts(worlds, shifts) : searchLayouts(gridModel(worlds, shifts, grid, fill), { top: 5 }).top.map(c => ({ layout: c.layout, score: c.mismatch }));
  layout ??= ranked[0].layout;
  checkLayout(layout, worlds.length, grid.cols * grid.rows);
  const sq = squareGrid(grid, layout); layout = sq.layout;
  const { h, n, steepest, reach } = stitchHeights(worlds, shifts, layout, band, { sea: Math.max(...sea), ...opts }, sq.grid, fill);
  const side = sq.grid.cols * S, px = new Uint16Array(side * side); let clamped = 0, top = 0; // the PNG drops the last row and column
  for (let z = 0; z < side; z++) for (let x = 0; x < side; x++) {
    const v = h[z * n + x]; if (v > top) top = v; if (v > maxHeight) clamped++;
    px[z * side + x] = Math.round(Math.min(Math.max(v, 0), maxHeight) / maxHeight * 65535);
  }
  // x / z are the lot's corner (lotPoints); a lot is dropped when the blend moved the terrain under it
  const rows = ['world,quadrant,name,x,y,z,rotation,size_x,size_z,status,id'];
  const counts = { keep: 0, seam: 0, high: 0 }, q = S + 1, keepIds = new Set<bigint>();
  slotsOf(sq.grid).forEach(([c, r], slot) => {
    if (layout![slot] < 0) return;
    const w = worlds[layout![slot]], sh = shifts[layout![slot]];
    for (const l of w.lots) {
      const moved = { ...l, x: l.x + c * S, z: l.z + r * S, y: l.y + sh };
      const changed = lotPoints(l).some(([x, z]) => {
        const lx = Math.min(S, Math.max(0, Math.round(x))), lz = Math.min(S, Math.max(0, Math.round(z)));
        return Math.abs(h[(lz + r * S) * n + lx + c * S] - (w.h[lz * q + lx] + sh)) > 0.05;
      });
      const status = changed ? 'drop-seam' : moved.y > maxHeight ? 'drop-high' : 'keep';
      if (status === 'keep' && l.id !== undefined) keepIds.add(l.id);
      counts[status === 'keep' ? 'keep' : status === 'drop-seam' ? 'seam' : 'high']++;
      rows.push([w.name, `${c}-${r}`, l.name, moved.x.toFixed(2), moved.y.toFixed(2), moved.z.toFixed(2), l.rot.toFixed(4), l.sx, l.sz, status, l.id === undefined ? '' : hex(l.id, 16)].map(v => `"${String(v).replace(/"/g, '""')}"`).join(','));
    }
  });
  const coast = coastGate(worlds, layout, Math.max(...sea), h, n, keepIds, 0.5, 1, sq.grid);
  if (coast.failed.length) throw new Error(`coast gate: ${coast.failed.length} of ${coast.checked.length} coast lots moved more than 1 m against the water (sea levels: pass none, or --sea equal to the files):\n  ${coast.failed.join('\n  ')}`);
  const stats = seamStats(worlds, shifts, layout, sq.grid, fill);
  const placed = layout.filter(w => w >= 0).length, unused = worlds.filter((_, i) => !layout!.includes(i)).map(w => w.name);
  const what = g2 && placed === 4 ? `four ${S} m worlds` : `${grid.cols} x ${grid.rows} slots of ${S} m${sq.padded ? `, padded to ${sq.grid.cols} x ${sq.grid.rows}` : ''}: ${placed} worlds, ${layout.length - placed} sea slot${layout.length - placed === 1 ? "" : "s"} at ${fill.toFixed(2)} m`;
  const report = [
    `size ${side} m (${what}), seam band ${band} m each side (widest used ${reach} m), max height ${maxHeight} m, sea level ${Math.max(...sea)} m`,
    `seam rules: sea floor kept under ${Math.max(...sea)} m, mean along the seam +-${opts.smooth ?? 0} m, added slope capped at ${opts.slope ?? Infinity} m per m`,
    `layout ${slotsOf(sq.grid).map(([c, r], s) => `(${c},${r}) ${layout![s] < 0 ? '(sea)' : worlds[layout![s]].name}`).join(' | ')}`,
    ...(unused.length ? [`not placed: ${unused.join(', ')}`] : []),
    ...worlds.map((w, i) => `  ${w.name}: sea ${sea[i]} m, shift +${shifts[i].toFixed(2)} m, lots ${w.lots.length}${w.badLots ? ` (${w.badLots} records not read)` : ''}`),
    `seam mismatch before blending, mean ${stats.score.toFixed(2)} m:`,
    ...stats.seams.map(s => `  ${s.seam}: mean ${s.mean.toFixed(2)} p95 ${s.p95.toFixed(2)} max ${s.max.toFixed(2)} m`),
    `steepest step inside the bands after blending: ${steepest.toFixed(2)} m per m`,
    `height step 16 m either side of the seam lines after blending:`,
    ...seamSteps(h, n, Math.min(16, S >> 2), S).map(s => `  ${s.seam}: max ${s.max.toFixed(1)} m at ${s.at}, mean ${s.mean.toFixed(1)} m`),
    `highest point ${top.toFixed(1)} m; samples clamped at ${maxHeight} m: ${clamped} (${(100 * clamped / px.length).toFixed(2)}%)`,
    `coast gate: ${coast.checked.length} coast lots keep their height above the water within 1 m (source sea record vs stitched sea ${Math.max(...sea).toFixed(2)} m)`,
    `lots: keep ${counts.keep}, dropped because the blend moved their terrain ${counts.seam}, dropped above max height ${counts.high}`,
    g2 ? `layouts ranked (mean seam mismatch, m): ${ranked.slice(0, 5).map(r => `${r.layout.join('')}=${r.score.toFixed(2)}`).join(' ')} ... worst ${ranked[ranked.length - 1].score.toFixed(2)}`
      : `layouts searched (mean seam mismatch, m; tools/world-stitch.ts layout for the full score): ${ranked.slice(0, 5).map(r => `${formatLayout(r.layout)}=${r.score.toFixed(2)}`).join(' ')}`,
  ];
  return { png: png16(px, side, side), px, side, lotsCsv: rows.join('\n') + '\n', report, layout, grid: sq.grid, fill, counts, h, n, keep: keepIds };
}

// ---------------------------------------------------------------------------------------------------------------
// Step 2 (docs/004 §3.7): decode and carry across. Every reader checks counts and lengths: the inputs are downloads.

class Rd {
  o = 0; b: Buffer;
  constructor(b: Buffer) { this.b = b; }
  u8() { return this.b.readUInt8(this.o++); }
  u16() { return this.b.readUInt16LE((this.o += 2) - 2); }
  u32() { return this.b.readUInt32LE((this.o += 4) - 4); }
  u64() { return this.b.readBigUInt64LE((this.o += 8) - 8); }
  f32() { return this.b.readFloatLE((this.o += 4) - 4); }
  bytes(n: number) { if (n < 0 || this.o + n > this.b.length) throw new RangeError(`${n} bytes wanted at ${this.o} of ${this.b.length}`); return this.b.subarray(this.o, this.o += n); }
  str() { const n = this.u32(); if (n > 4096) throw new RangeError(`string of ${n} characters at ${this.o - 4}`); return this.bytes(n * 2).toString('utf16le'); }
  end() { if (this.o !== this.b.length) throw new Error(`${this.b.length - this.o} bytes left over at ${this.o}`); }
}
const u16b = (...v: number[]) => { const b = Buffer.alloc(v.length * 2); v.forEach((x, i) => b.writeUInt16LE(x, i * 2)); return b; };
const u32b = (...v: number[]) => { const b = Buffer.alloc(v.length * 4); v.forEach((x, i) => b.writeUInt32LE(x >>> 0, i * 4)); return b; };
const f32b = (...v: number[]) => { const b = Buffer.alloc(v.length * 4); v.forEach((x, i) => b.writeFloatLE(x, i * 4)); return b; };
const u64b = (v: bigint) => { const b = Buffer.alloc(8); b.writeBigUInt64LE(v); return b; };
const strb = (s: string) => Buffer.concat([u32b(s.length), Buffer.from(s, 'utf16le')]);

// Paint (blend) map 0x3D8632D0, one record per paint layer, and the mask 0x05DA8AF6, one record with the values
// 0 / 128 / 255 [verified: 4 worlds and 1 CAW save parse to the last byte and write back byte for byte]:
//   u32 0xA5FF0300, u32 w, u32 h, u32 16, u32 16, u32 records (0x3D8632D0: the same count once more), then per record
//   u32 size of the rest of the record, u32 tiles, u8 record number, per tile: index high byte, index low byte,
//   flag, then one value for the whole tile (flag 1) or 256 values (flag 0; one per metre, row = z, column = x);
//   zero bytes up to a multiple of 4. Tile index = (z / 16) x tiles per row + (x / 16); a missing tile is empty.
// Version 4 (ours, docs/026 §3.1; the game reads it only with atlas.asi [World8192] PaintIndex=1): tag 0xA5FF0400 and
//   per tile two more index bytes after the flag: index high byte, low byte, flag, bits 16-23, bits 24-31, then the
//   values. Written only for a map of more than 65,536 tiles, as the patched saver does; smaller maps stay version 3.
// paintIdx / tagWide / saveTagFor are the reader and saver math of native/atlas/world8192.cpp, line for line.
export const paintIdx = (hi: number, lo: number, e0: number, e1: number) => e1 * 0x1000000 + (e0 << 16 | hi << 8 | lo);
export const tagWide = (tag: number) => tag >>> 16 === 0xa5ff && (tag >>> 8 & 0xff) === 4; // lowest byte ignored, as EA's check
export const saveTagFor = (tiles: number) => (tiles > 65536 ? 0xa5ff0400 : 0xa5ff0300);
export type Tile = number | Buffer;
export type BlendMap = { w: number; h: number; layers: Map<number, Tile>[] };
export function parseBlend(b: Buffer, type: number): BlendMap {
  const r = new Rd(b);
  const tag = r.u32(), wide = tagWide(tag);
  if (tag !== 0xa5ff0300 && !wide) throw new Error('blend map tag');
  const w = r.u32(), h = r.u32(), tiles = Math.ceil(w / 16) * Math.ceil(h / 16);
  if (r.u32() !== 16 || r.u32() !== 16) throw new Error('blend map tile size is not 16');
  const n = r.u32();
  if (n > 256 || (!wide && tiles > 65536) || (type === T_BLEND && r.u32() !== n)) throw new Error(`blend map header: ${n} records, ${tiles} tiles`);
  const layers: Map<number, Tile>[] = [];
  for (let i = 0; i < n; i++) {
    const size = r.u32(), start = r.o, count = r.u32(), m = new Map<number, Tile>();
    if (r.u8() !== i || count > tiles) throw new Error(`blend record ${i}: number or tile count`);
    for (let k = 0; k < count; k++) {
      const hi = r.u8(), lo = r.u8(), flag = r.u8(), idx = wide ? paintIdx(hi, lo, r.u8(), r.u8()) : paintIdx(hi, lo, 0, 0);
      if (idx >= tiles || flag > 1 || m.has(idx)) throw new Error(`blend record ${i}: tile ${idx} flag ${flag}`);
      m.set(idx, flag ? r.u8() : r.bytes(256));
    }
    if (r.o - start !== size) throw new Error(`blend record ${i}: size field`);
    r.o = Math.min(b.length, (r.o + 3) & ~3);
    layers.push(m);
  }
  r.end();
  return { w, h, layers };
}
export function writeBlend(m: BlendMap, type: number): Buffer {
  const wide = tagWide(saveTagFor(Math.ceil(m.w / 16) * Math.ceil(m.h / 16))), x = wide ? 2 : 0; // x: extra index bytes per tile
  const parts = [u32b(wide ? 0xa5ff0400 : 0xa5ff0300, m.w, m.h, 16, 16, m.layers.length, ...(type === T_BLEND ? [m.layers.length] : []))];
  m.layers.forEach((layer, i) => {
    const tiles = [...layer].sort((a, b) => a[0] - b[0]);
    const size = 5 + tiles.reduce((s, [, t]) => s + (typeof t === 'number' ? 4 : 259) + x, 0), rec = Buffer.alloc((4 + size + 3) & ~3);
    rec.writeUInt32LE(size, 0); rec.writeUInt32LE(tiles.length, 4); rec[8] = i;
    let o = 9;
    for (const [idx, t] of tiles) {
      rec[o] = idx >>> 8 & 255; rec[o + 1] = idx & 255; rec[o + 2] = typeof t === 'number' ? 1 : 0;
      if (wide) { rec[o + 3] = idx >>> 16 & 255; rec[o + 4] = idx >>> 24; }
      if (typeof t === 'number') { rec[o + 3 + x] = t; o += 4 + x; } else { t.copy(rec, o + 3 + x); o += 259 + x; }
    }
    parts.push(rec);
  });
  return Buffer.concat(parts);
}
// A map grown to a square of `to` metres, the old map in the origin corner (tile rows re-numbered to the new row length).
// fill: every tile that layer does not have becomes one whole-tile value (CAW paints the base layer on every tile).
export function growBlend(m: BlendMap, to: number, fill?: { layer: number; value: number }): BlendMap {
  const T = m.w / 16, T2 = to / 16;
  if (m.w !== m.h || m.w % 16 || to % 16 || to < m.w) throw new Error(`paint map ${m.w} x ${m.h} cannot grow to ${to}`);
  const layers = m.layers.map(l => new Map<number, Tile>([...l].map(([idx, t]) => [Math.floor(idx / T) * T2 + idx % T, t])));
  if (fill) { const l = layers[fill.layer]; if (!l) throw new Error(`paint map has no layer ${fill.layer}`); for (let i = 0; i < T2 * T2; i++) if (!l.has(i)) l.set(i, fill.value); }
  return { w: to, h: to, layers };
}
// Tile index in the joined map: row-major with the joined row length (docs/005 §7 item 3).
export const moveTile = (idx: number, T: number, c: number, r: number, cols = 2) => (Math.floor(idx / T) + r * T) * cols * T + idx % T + c * T;
// Joined map of a cols x cols grid; layerMaps[i][l] = joined record of world i's record l; quads[i] = (column, row) of world i.
export function mergeBlend(maps: BlendMap[], layerMaps: number[][], quads: number[][], records: number, cols = 2): BlendMap {
  const S = maps[0].w, T = S / 16;
  if (maps.some(m => m.w !== S || m.h !== S) || S % 16) throw new Error('blend maps differ in size or are not a multiple of 16 m');
  // above 65,536 tiles (4096 m joined) writeBlend picks version 4 (docs/026 §3.1)
  if (records > 256) throw new Error(`${records} paint layers; the layer number is one byte`);
  const layers = Array.from({ length: records }, () => new Map<number, Tile>());
  maps.forEach((m, i) => m.layers.forEach((layer, l) => { for (const [idx, t] of layer) layers[layerMaps[i][l]].set(moveTile(idx, T, quads[i][0], quads[i][1], cols), t); }));
  return { w: cols * S, h: cols * S, layers };
}

// Paint header (WTXT) 0x9063660D [verified: 4 worlds and 1 CAW save parse to the last byte]: u32 12, u16 0, u32 w, u32 h,
//   u32 1, u32 max height in metres, u32 layers, per layer: u32 type, u32 group, u64 instance of its texture and a
//   string (source path or name); u32 names, per name: u32, string; u32 cells, per 256 m cell: u32 size, u32 x, u32 z,
//   u32 256, u32 256, f32 centre x, f32 centre z, u32 n, n layer numbers (u8), u32 flag and, when the flag is set, a
//   block that is not decoded (it holds layer numbers again, so it blocks a joined header).
//   cellsAt = offset of the cell count; the records are the last block.
export type Wtxt = { version: number; w: number; h: number; maxHeight: number; layers: { key: string; name: string }[]; names: string[]; cells: { x: number; z: number; ids: number[]; extra: number }[]; cellsAt: number };
const VERSIONS = [11, 12]; // 11 = EA worlds, 12 = CAW worlds; 11 has no name list between the layers and the cells [verified: Sunset Valley parses to the last byte]
export function parseWtxt(b: Buffer): Wtxt {
  const r = new Rd(b);
  const version = r.u32();
  if (!VERSIONS.includes(version) || r.u16() !== 0) throw new Error(`paint header version is not ${VERSIONS.join(' or ')}`);
  const w = r.u32(), h = r.u32(), one = r.u32(), maxHeight = r.u32(), n = r.u32();
  if (one !== 1 || n > 256) throw new Error(`paint header: field ${one}, ${n} layers`);
  const layers = Array.from({ length: n }, () => ({ key: `${hex(r.u32())}:${hex(r.u32())}:${hex(r.u64(), 16)}`, name: r.str() }));
  const n2 = version === 11 ? 0 : r.u32(); if (n2 > 256) throw new Error(`paint header: ${n2} names`);
  const names = Array.from({ length: n2 }, () => (r.u32(), r.str()));
  const cellsAt = r.o, nc = r.u32(); if (nc > 65536) throw new Error(`paint header: ${nc} cells`);
  const cells = Array.from({ length: nc }, () => {
    const size = r.u32(), end = r.o + size, x = r.u32(), z = r.u32(); r.bytes(16);
    const ids = [...r.bytes(r.u32())], flag = r.u32();
    if (end > b.length || r.o > end || (flag === 0 && r.o !== end) || ids.some(i => i >= n)) throw new Error(`paint header: cell at ${x}, ${z}`);
    const extra = end - r.o; r.o = end;
    return { x, z, ids, extra };
  });
  r.end();
  return { version, w, h, maxHeight, layers, names, cells, cellsAt };
}
// docs/017 §2.4: the header grown to a square of `to` metres. Every 256 m cell without a record gets the record CAW
// writes for a flat cell (33 bytes: x, z, 256, 256, centre, one layer number, no block), so the game's cell table has
// no null entry. Returns the layer number used: the one most one-layer cells of the template use.
export function growWtxt(b: Buffer, to: number): { data: Buffer; added: number; id: number } {
  const p = parseWtxt(b), have = new Set(p.cells.map(c => `${c.x},${c.z}`)), count = new Map<number, number>(), add: Buffer[] = [];
  if (to % 256 || to < p.w || to < p.h) throw new Error(`paint header ${p.w} x ${p.h} cannot grow to ${to}`);
  for (const c of p.cells) if (c.ids.length === 1) count.set(c.ids[0], (count.get(c.ids[0]) ?? 0) + 1);
  const id = [...count].sort((x, y) => y[1] - x[1])[0]?.[0] ?? 0;
  if (id >= p.layers.length) throw new Error('paint header has no layer for the new cells');
  for (let z = 0; z < to; z += 256) for (let x = 0; x < to; x += 256) if (!have.has(`${x},${z}`))
    add.push(Buffer.concat([u32b(33, x, z, 256, 256), f32b(x + 128, z + 128), u32b(1), Buffer.from([id]), u32b(0)]));
  const data = Buffer.concat([b, ...add]);
  data.writeUInt32LE(to, 6); data.writeUInt32LE(to, 10); data.writeUInt32LE(p.cells.length + add.length, p.cellsAt);
  return { data, added: add.length, id };
}
// Failed rules as text: one record per 256 m cell of the size fields, each cell once (layer numbers: parseWtxt).
export function checkWtxt(b: Buffer): string[] {
  const p = parseWtxt(b), seen = new Set<string>(), bad: string[] = [], want = Math.ceil(p.w / 256) * Math.ceil(p.h / 256);
  if (p.cells.length !== want) bad.push(`paint header: ${p.cells.length} cell records, want ${want}`);
  for (const c of p.cells) { const k = `${c.x},${c.z}`; if (c.x % 256 || c.z % 256 || c.x >= p.w || c.z >= p.h || seen.has(k)) { bad.push(`paint header: cell ${k} twice, off the grid or outside`); break; } seen.add(k); }
  return bad;
}
// Joined layer list: a texture two worlds share becomes one layer when that keeps each world's own layer order
// (later layers are assumed to lie over earlier ones [inferred]); otherwise it is listed again.
export function mergeLayers(keys: string[][]): { merged: string[]; maps: number[][] } {
  const merged: string[] = [];
  const maps = keys.map(world => { let last = -1; return world.map(k => { const j = merged.indexOf(k, last + 1); return last = j >= 0 ? j : merged.push(k) - 1; }); });
  if (merged.length > 256) throw new Error(`${merged.length} paint layers after the merge; the limit is 256`);
  return { merged, maps };
}

// Road resource 0x9063660E [verified: 4 worlds parse to the last byte and write back byte for byte; every one of their
// 2,644 links is answered by the record it names; an empty CAW save is the 16 header bytes]:
//   u32 13, five u16 counts, then the five lists, then a u16 count and the road types.
//   lists 1 and 2 (road and sidewalk junctions): f32 x, f32 z, f32, u32 kind, u8 n, n links
//   lists 3 and 4 (road and sidewalk pieces): four points as f32 x, z (a curve from the first to the last), u32 kind,
//     u8, u8 n (0..2), n links
//   link: u8 slot, u16 id, u8 flag; an id is the 1-based position of a record in lists 1, 2, 3, 4 taken as one row
//   list 5: u32 id of a piece, u64 object id, u8 (bridges [inferred])
//   road type: string name and seven textures, each two resource keys (32 bytes), f32, f32 and two strings
//   kind: low 16 bits = 1-based road type, 0 = none [inferred: never above the type count]; the top byte is a flag;
//     100 and up = no road texture set, CAW's built-in road look [inferred: CAW saves with no texture set added give every
//     record one kind of 100 or more (100 in one run, 110 in the next of the same job) and 0 road types, docs/004 §3.7];
//     such a kind is kept as it is, never renumbered
// The game loader 0xB80E40 loops all of these counts as 16-bit values (docs/006 row 6).
export const ROAD_KIND_DEFAULT = 100;
// a kind that names one of the file's road types (low 16 bits 1..99); 0 and CAW's built-in kinds (>= 100) name none
export const roadTypeOf = (kind: number) => { const t = kind & 0xffff; return t < ROAD_KIND_DEFAULT ? t : 0; };
export type Link = { slot: number; id: number; flag: number };
export type RoadNode = { x: number; z: number; a: number; kind: number; links: Link[] };
export type RoadPiece = { pts: number[]; kind: number; b: number; links: Link[] };
export type Roads = { nodes: RoadNode[][]; pieces: RoadPiece[][]; refs: { id: number; obj: bigint; f: number }[]; types: Buffer[] };
export function parseRoads(b: Buffer): Roads {
  const r = new Rd(b);
  if (r.u32() !== 13) throw new Error('road resource version is not 13');
  const c = [r.u16(), r.u16(), r.u16(), r.u16(), r.u16()];
  const links = (max: number) => { const n = r.u8(); if (n > max) throw new Error(`road record with ${n} links at ${r.o}`); return Array.from({ length: n }, () => ({ slot: r.u8(), id: r.u16(), flag: r.u8() })); };
  const node = (): RoadNode => ({ x: r.f32(), z: r.f32(), a: r.f32(), kind: r.u32(), links: links(8) });
  const piece = (): RoadPiece => ({ pts: Array.from({ length: 8 }, () => r.f32()), kind: r.u32(), b: r.u8(), links: links(2) });
  const nodes = [Array.from({ length: c[0] }, node), Array.from({ length: c[1] }, node)];
  const pieces = [Array.from({ length: c[2] }, piece), Array.from({ length: c[3] }, piece)];
  const refs = Array.from({ length: c[4] }, () => ({ id: r.u32(), obj: r.u64(), f: r.u8() }));
  const types = Array.from({ length: r.u16() }, () => { const start = r.o; r.str(); for (let i = 0; i < 7; i++) { r.bytes(40); r.str(); r.str(); } return b.subarray(start, r.o); });
  r.end();
  const total = c[0] + c[1] + c[2] + c[3];
  for (const rec of [...nodes.flat(), ...pieces.flat()]) {
    if (roadTypeOf(rec.kind) > types.length) throw new Error(`road kind ${rec.kind} with ${types.length} road types`);
    for (const l of rec.links) if (l.id < 1 || l.id > total) throw new Error(`road link to ${l.id} of ${total}`);
  }
  return { nodes, pieces, refs, types };
}
export function writeRoads(r: Roads): Buffer {
  const counts = [r.nodes[0].length, r.nodes[1].length, r.pieces[0].length, r.pieces[1].length, r.refs.length, r.types.length];
  const names = ['road junctions', 'sidewalk junctions', 'road pieces', 'sidewalk pieces', 'bridge references', 'road types'];
  counts.forEach((n, i) => { if (n > 65535) throw new Error(`road resource: ${n} ${names[i]}; the game reads the count as 16 bits (limit 65,535)`); });
  if (counts[0] + counts[1] + counts[2] + counts[3] > 65535) throw new Error('road resource: more than 65,535 records; a link id is 16 bits');
  const links = (l: Link[]) => Buffer.concat([Buffer.from([l.length]), ...l.map(k => Buffer.from([k.slot, k.id & 255, k.id >> 8, k.flag]))]);
  return Buffer.concat([u32b(13), u16b(...counts.slice(0, 5)),
    ...r.nodes.flat().map(n => Buffer.concat([f32b(n.x, n.z, n.a), u32b(n.kind), links(n.links)])),
    ...r.pieces.flat().map(p => Buffer.concat([f32b(...p.pts), u32b(p.kind), Buffer.from([p.b]), links(p.links)])),
    ...r.refs.map(x => Buffer.concat([u32b(x.id), u64b(x.obj), Buffer.from([x.f])])), u16b(counts[5]), ...r.types]);
}
// One network from several: positions move by (dx, dz), ids and road types are renumbered. Networks stay unconnected.
export function mergeRoads(parts: { roads: Roads; dx: number; dz: number }[]): Roads {
  const lists = (r: Roads) => [r.nodes[0], r.nodes[1], r.pieces[0], r.pieces[1]];
  const out: Roads = { nodes: [[], []], pieces: [[], []], refs: [], types: [] };
  const listBase = [0, 1, 2, 3].map(k => parts.reduce((s, p) => s + [0, 1, 2, 3].slice(0, k).reduce((t, j) => t + lists(p.roads)[j].length, 0), 0)); // records of all worlds in the lists before k
  const before = [0, 0, 0, 0]; let typeBase = 0;
  for (const { roads, dx, dz } of parts) {
    const own = lists(roads).map(l => l.length), tb = typeBase;
    // new 1-based id of a record: lists before its list (all worlds) + its list's records of earlier worlds + its place
    const base = [0, 1, 2, 3].map(k => listBase[k] + before[k]);
    const id = (old: number) => { let k = 0, j = old - 1; while (k < 3 && j >= own[k]) j -= own[k++]; return base[k] + j + 1; };
    const kind = (v: number) => {
      if (!roadTypeOf(v)) return v >>> 0;
      if ((v & 0xffff) + tb >= ROAD_KIND_DEFAULT) throw new Error(`road types: type ${(v & 0xffff) + tb} after the merge reaches kind ${ROAD_KIND_DEFAULT} (CAW's no-texture-set kinds)`);
      return (v + tb) >>> 0;
    };
    const links = (l: Link[]) => l.map(x => ({ ...x, id: id(x.id) }));
    roads.nodes.forEach((list, i) => out.nodes[i].push(...list.map(n => ({ ...n, x: n.x + dx, z: n.z + dz, kind: kind(n.kind), links: links(n.links) }))));
    roads.pieces.forEach((list, i) => out.pieces[i].push(...list.map(p => ({ ...p, pts: p.pts.map((v, q) => v + (q % 2 ? dz : dx)), kind: kind(p.kind), links: links(p.links) }))));
    out.refs.push(...roads.refs.map(x => ({ ...x, id: id(x.id) })));
    out.types.push(...roads.types);
    own.forEach((n, k) => before[k] += n); typeBase += roads.types.length;
  }
  return out;
}

// Per-256 m terrain resources 0x033B2B66 and 0xAE39399F: the low 32 bits of the instance are z << 16 | x in metres
// (0x033B2B66 repeats them at body +20) [verified on 4 worlds]. The bodies hold heights quantised per world and are
// rebuilt by Create a World; only the key moves.
export const moveCellKey = (instance: bigint, dx: number, dz: number): bigint => {
  const lo = Number(instance & 0xffffffffn), x = (lo & 0xffff) + dx, z = (lo >>> 16) + dz;
  if (x > 0xffff || z > 0xffff) throw new Error(`terrain cell key past 65,535 m: ${x}, ${z}`);
  return (instance >> 32n << 32n) | BigInt(((z << 16) | x) >>> 0);
};

// Bounds 0x90624C1B (39 bytes): u16 version, f32 min x, f32 min z, u32 size x, u32 size z, 21 bytes not decoded.
// Second size copy 0x06CE4804 (36 bytes): size x / z at +28 / +32, the rest not decoded. [verified sizes; docs/006 row 1]
export function mergeBounds(bodies: Buffer[], second: (Buffer | undefined)[], slots = 2): { bounds: Buffer; second?: Buffer; size: number } {
  const size = bodies[0].readUInt32LE(10);
  for (const b of bodies) {
    if (b.length < 18 || b.readUInt16LE(0) !== bodies[0].readUInt16LE(0) || b.readUInt32LE(10) !== size || b.readUInt32LE(14) !== size) throw new Error('bounds resources differ in version or size');
    if (b.readFloatLE(2) !== 0 || b.readFloatLE(6) !== 0) throw new Error(`world origin is ${b.readFloatLE(2)}, ${b.readFloatLE(6)}, not 0, 0 (docs/006 row 2)`);
  }
  for (const s of second) if (s && (s.length < 36 || s.readUInt32LE(28) !== size || s.readUInt32LE(32) !== size)) throw new Error('0x06CE4804 does not carry the size of 0x90624C1B');
  const bounds = Buffer.from(bodies[0]); bounds.writeUInt32LE(slots * size, 10); bounds.writeUInt32LE(slots * size, 14);
  const s0 = second[0] && Buffer.from(second[0]); s0?.writeUInt32LE(slots * size, 28); s0?.writeUInt32LE(slots * size, 32);
  return { bounds, second: s0, size: slots * size };
}

// World layers [verified on 4 worlds]: 0x03D86EA4 = u16 4, string name, u32 n, n x (u64 lot id, u32); 0x04A4D951 under
// the same instance = u32 n, n x (u64 object id, string name). The object list itself (0x4D1A5589) and its key table
// (0x05ED1226): tools/world-objects.ts (transforms decoded, docs/047 CW-5).
export function parseLayerHeader(b: Buffer): { name: string; lots: bigint[] } {
  const r = new Rd(b); if (r.u16() !== 4) throw new Error('layer header version is not 4');
  const name = r.str(), n = r.u32(); if (n > 65536) throw new Error(`layer with ${n} lots`);
  const lots = Array.from({ length: n }, () => { const id = r.u64(); r.u32(); return id; });
  r.end(); return { name, lots };
}
export function parseLayerObjects(b: Buffer): { id: bigint; name: string }[] {
  const r = new Rd(b), n = r.u32(); if (n > 1 << 20) throw new Error(`layer with ${n} objects`);
  const out = Array.from({ length: n }, () => ({ id: r.u64(), name: r.str() }));
  r.end(); return out;
}

const csv = (rows: (string | number)[][]) => rows.map(r => r.map(v => `"${String(v).replace(/"/g, '""')}"`).join(',')).join('\n') + '\n';
// Layout hash of a stitched set (Rodney's review 2026-12-04: tie a save to the stitched layout): grid, slot size and the
// world in each slot (row by row, null = sea) only, so the same layout always hashes the same and moving, swapping or
// dropping a world changes it. World contents are not in it (the save sidecars already key the world file's size and time).
export const layoutHash = (cols: number, rows: number, slotM: number, worlds: (string | null)[]) =>
  createHash('sha256').update(JSON.stringify(['atlas-layout', 1, cols, rows, slotM, worlds])).digest('hex').slice(0, 16);
// A load check: undefined when nothing is expected or the hashes are equal, else why (a missing hash refuses: fail safe).
export const layoutDiffers = (want: string | undefined, have: string | undefined) =>
  !want || want === have ? undefined : have ? `layout hash ${have} differs from the expected ${want} (stitched with another layout)` : `no layout hash (stitched before layout hashes), expected ${want}`;
// Step 2 on the loaded worlds in a given layout of a square grid (stitch() returns both; -1 = a sea slot, nothing carried).
// Each item is tried on its own; a failure is reported as blocked. grid.json: the slots and each slot's road piece
// ranges in the merged road resource, for tools/seam-roads.ts.
export function carry(worlds: World[], layout: number[], shifts: number[] = worlds.map(() => 0), keep?: Set<bigint>, grid = G2): { files: Record<string, Buffer | string>; report: string[] } {
  const S = worlds[0].size, files: Record<string, Buffer | string> = {}, report: string[] = [], slots = slotsOf(grid);
  checkLayout(layout, worlds.length, slots.length);
  const order = layout.flatMap((wi, slot) => (wi < 0 ? [] : [{ w: worlds[wi], c: slots[slot][0], r: slots[slot][1], slot }])); // worlds in slot order
  const pieceRanges: number[][][] = [];
  const one = (w: World, type: number) => { const r = w.res.filter(x => x.type === type); if (r.length !== 1) throw new Error(`${w.name}: ${r.length} resources of type ${hex(type)}`); return r[0].body; };
  const step = (name: string, f: () => void) => { try { f(); } catch (e) { report.push(`${name}: BLOCKED: ${(e as Error).message}`); } };

  step('1 paint', () => {
    const wt = order.map(o => parseWtxt(one(o.w, T_WTXT))), maps = order.map(o => parseBlend(one(o.w, T_BLEND), T_BLEND));
    order.forEach((o, i) => { if (maps[i].layers.length !== wt[i].layers.length || maps[i].w !== S) throw new Error(`${o.w.name}: paint map and header disagree`); });
    const exact = order.every((o, i) => writeBlend(maps[i], T_BLEND).equals(one(o.w, T_BLEND)));
    const { merged, maps: lm } = mergeLayers(wt.map(w => w.layers.map(l => l.key)));
    const quads = order.map(o => [o.c, o.r]), joined = mergeBlend(maps, lm, quads, merged.length, grid.cols);
    files['res/3D8632D0.bin'] = writeBlend(joined, T_BLEND);
    const rows: (string | number)[][] = [['layer', 'texture_key', 'world', 'source_layer', 'source_name', 'tiles']];
    order.forEach((o, i) => wt[i].layers.forEach((l, k) => rows.push([lm[i][k], l.key, o.w.name, k, wt[i].names[k] ?? l.name, maps[i].layers[k].size])));
    files['paint-layers.csv'] = csv([rows[0], ...rows.slice(1).sort((a, b) => +a[0] - +b[0])]);
    const masks = order.map(o => parseBlend(one(o.w, T_MASK), T_MASK));
    files['res/05DA8AF6.bin'] = writeBlend(mergeBlend(masks, masks.map(() => [0]), quads, 1, grid.cols), T_MASK);
    const opaque = wt.map(w => w.cells.filter(c => c.extra).length);
    report.push(`1 paint: ${wt.map(w => w.layers.length).join(' + ')} layers -> ${merged.length} (limit 256); ${joined.layers.reduce((s, l) => s + l.size, 0)} tiles in ${joined.w / 16} x ${joined.h / 16} (index limit 65,536); source maps write back byte for byte: ${exact ? 'yes' : 'NO'}`,
      `  max height in the paint headers: ${wt.map(w => w.maxHeight).join(', ')} m; mask 0x05DA8AF6 joined (${masks.map(m => m.layers[0].size).join(' + ')} tiles)`,
      `  joined paint header 0x9063660D: BLOCKED, ${opaque.join(' + ')} of ${wt.map(w => w.cells.length).join(' + ')} cell records carry a block that is not decoded`);
  });
  step('2 lots', () => {
    const seen = new Map<bigint, string>(), dup: string[] = [];
    for (const { w } of order) for (const l of w.lots) { if (l.id === undefined) continue; if (seen.has(l.id)) dup.push(`${hex(l.id, 16)} (${seen.get(l.id)}, ${w.name})`); seen.set(l.id, w.name); }
    report.push(`2 lots: ${seen.size} ids, duplicates ${dup.length}${dup.length ? ': ' + dup.slice(0, 5).join('; ') : ''}; position = corner, flat to 95% or more under that reading: ${order.map(o => `${o.w.lots.filter(l => lotFlat(o.w, l) >= 0.95).length}/${o.w.lots.length}`).join(', ')}`);
  });
  step('3 roads', () => {
    const src = order.map(o => parseRoads(one(o.w, T_ROAD)));
    const exact = order.every((o, i) => writeRoads(src[i]).equals(one(o.w, T_ROAD)));
    const m = mergeRoads(src.map((roads, i) => ({ roads, dx: order[i].c * S, dz: order[i].r * S })));
    const at = [0, 0]; // pieces of each part follow the earlier parts' pieces in lists 0 and 1 (mergeRoads)
    src.forEach(r => pieceRanges.push([0, 1].map(k => [at[k], at[k] += r.pieces[k].length])));
    files['res/9063660E.bin'] = writeRoads(m);
    parseRoads(files['res/9063660E.bin'] as Buffer);
    report.push(`3 roads: junctions ${m.nodes[0].length} road + ${m.nodes[1].length} sidewalk, pieces ${m.pieces[0].length} road + ${m.pieces[1].length} sidewalk, bridge references ${m.refs.length}, road types ${m.types.length}; every count under 65,536; source resources write back byte for byte: ${exact ? 'yes' : 'NO'}`);
  });
  step('4 terrain cells', () => {
    const rows: (string | number)[][] = [['world', 'type', 'group', 'instance', 'new_instance']], keys = new Set<string>();
    let bodyOk = 0, cells = 0;
    for (const o of order) for (const type of [T_CELL, T_CELL2]) {
      const rs = o.w.res.filter(x => x.type === type);
      if (rs.length % ((S / 256) ** 2) || !rs.length) throw new Error(`${o.w.name}: ${rs.length} resources of type ${hex(type)} for ${(S / 256) ** 2} cells`);
      for (const x of rs) {
        const lo = Number(x.instance & 0xffffffffn);
        if ((lo & 0xff) || ((lo >>> 16) & 0xff) || (lo & 0xffff) >= S || (lo >>> 16) >= S) throw new Error(`${o.w.name}: ${hex(type)} key ${hex(x.instance, 16)} is not a 256 m cell origin`);
        const moved = moveCellKey(x.instance, o.c * S, o.r * S), k = `${type}:${x.group}:${moved}`;
        if (keys.has(k)) throw new Error(`terrain cell key ${hex(moved, 16)} twice`);
        keys.add(k); rows.push([o.w.name, hex(type), hex(x.group), hex(x.instance, 16), hex(moved, 16)]);
        if (type === T_CELL) { cells++; if (x.body.length >= 24 && x.body.readUInt32LE(20) === lo) bodyOk++; }
      }
    }
    files['cells.csv'] = csv(rows);
    report.push(`4 terrain cells: ${rows.length - 1} keys moved (${cells} cells), none twice; 0x033B2B66 repeats its key at body +20 in ${bodyOk} of ${cells}; bodies are not carried (Create a World rebuilds them)`);
  });
  step('5 bounds', () => {
    const m = mergeBounds(order.map(o => one(o.w, T_LAYER)), order.map(o => o.w.res.find(x => x.type === T_BOUNDS2)?.body), grid.cols);
    files['res/90624C1B.bin'] = m.bounds; if (m.second) files['res/06CE4804.bin'] = m.second;
    report.push(`5 bounds: origin 0, 0 in all ${order.length === 4 ? 'four' : order.length}; joined size ${m.size} m written to 0x90624C1B${m.second ? ' and 0x06CE4804' : ' (no 0x06CE4804 in the first world)'}; the fields that are not decoded are copied from ${order[0].w.name}`);
  });
  // Each layer moves whole (header, id list, object list, key table under the layer instance): its placed roots shift by
  // the quadrant and the sea shift, children follow (tools/world-objects.ts). A layer instance met twice is re-keyed in the
  // later world [inferred: nothing else names a layer instance]. Lot object lists move with the lots (not carried here).
  step('6 layer objects', () => {
    const rows: (string | number)[][] = [['world', 'layer', 'object_id', 'name']], seen = new Map<bigint, string>(), inst = new Set<bigint>(), rekeyed: string[] = [];
    let dup = 0, layers = 0, lots = 0, moved = 0, children = 0, notPlaced = 0;
    for (const { w, c, r } of order) for (const hdr of w.res.filter(x => x.type === T_LAYERHDR)) {
      const h = parseLayerHeader(hdr.body), objs = w.res.find(x => x.type === T_LAYEROBJ && x.instance === hdr.instance);
      layers++; lots += h.lots.length;
      for (const ob of objs ? parseLayerObjects(objs.body) : []) { if (seen.has(ob.id) && seen.get(ob.id) !== w.name) dup++; seen.set(ob.id, w.name); rows.push([w.name, h.name, hex(ob.id, 16), ob.name]); }
      let ni = hdr.instance;
      if (inst.has(ni)) { ni = BigInt('0x' + createHash('sha256').update(`atlas:layer:${w.name}:${hex(hdr.instance, 16)}`).digest('hex').slice(0, 16)); rekeyed.push(`${w.name} ${hex(hdr.instance, 16)} -> ${hex(ni, 16)}`); }
      inst.add(ni);
      for (const t of LAYER_TYPES) for (const x of w.res.filter(y => y.type === t && y.instance === hdr.instance)) {
        let body = x.body;
        if (t === T_OBJLIST) { const s = shiftObjectList(body, c * S, shifts[worlds.indexOf(w)] ?? 0, r * S); body = s.data; moved += s.moved; children += s.children; notPlaced += s.notPlaced; }
        files[`res/${hex(t).slice(2)}-${hex(x.group).slice(2)}-${hex(ni, 16).slice(2)}.bin`] = body;
      }
    }
    files['objects.csv'] = csv(rows);
    report.push(`6 layer objects: ${layers} layers, ${rows.length - 1} objects listed, ${lots} lot entries; object ids shared by two worlds: ${dup}; transforms carried: ${moved} placed roots moved, ${children} children kept local, ${notPlaced} not placed; layer instances re-keyed: ${rekeyed.length}${rekeyed.length ? ' (' + rekeyed.slice(0, 4).join('; ') + ')' : ''}`);
  });
  // Lot ids are kept across the stitch (step 2 checks they are unique), so the instance stays the lot id; a key a later
  // world repeats is skipped and counted. Written as res/<type>-<group>-<lot id>.bin like the layer files.
  step('7 imposters', () => {
    const want = new Set(IMPOSTER_KEYS.map(([t, g]) => `${t}:${g}`)), seen = new Set<string>();
    let lots = 0, withModel = 0, keys = 0, clash = 0;
    for (const { w } of order) {
      const ids = new Set(w.lots.map(l => l.id).filter(i => i !== undefined));
      lots += ids.size;
      for (const x of w.res) {
        if (!want.has(`${x.type}:${x.group}`) || !ids.has(x.instance)) continue;
        const name = `res/${hex(x.type).slice(2)}-${hex(x.group).slice(2)}-${hex(x.instance, 16).slice(2)}.bin`;
        if (seen.has(name)) { clash++; continue; }
        seen.add(name); files[name] = x.body; keys++;
        if (x.type === T_IMPMODEL && x.group === 0x00b0c507) withModel++;
      }
    }
    report.push(`7 imposters: ${keys} keys for ${lots} lots (instance = lot id), lot model present for ${withModel}; keys a later world repeats, skipped: ${clash}`);
  });
  // Whole lots (docs/063 §8): every lot-local resource of a kept lot moves with translateLot (quadrant offset, sea lift); the
  // lot id and imposters stay, routing 0x046A7235 is dropped (the loader accepts it missing, V-063-6; CAW rebuilds it).
  // keep undefined: every lot with an id. A type outside the lot-local list is not read, so it is not carried.
  step('8 lots whole', () => {
    let lots = 0, resN = 0, objs = 0, routing = 0, skipped = 0, named = 0;
    for (const { w, c, r } of order) {
      const dy = shifts[worlds.indexOf(w)] ?? 0, by = new Map<bigint, LotRes[]>();
      for (const x of w.res) if (LOT_STEP.has(x.type)) { const a = by.get(x.instance) ?? []; a.push({ type: x.type, group: x.group, instance: x.instance, data: x.body }); by.set(x.instance, a); }
      for (const l of w.lots) {
        const rs = l.id === undefined || (keep && !keep.has(l.id)) ? [] : by.get(l.id) ?? [];
        if (!rs.some(x => x.type === T_LOT)) { skipped++; continue; }
        const t = translateLot(rs, c * S, dy, r * S);
        if (rs.find(x => x.type === T_LOT)!.data.readUInt32LE(26) === 0) { const x = t.res.find(x => x.type === T_LOT)!; x.data = setLotName(x.data, `${w.name} ${hex(l.id!, 16).slice(-6)}`); named++; } // source world's name + id tail
        for (const x of t.res) files[`res/${hex(x.type).slice(2)}-${hex(x.group).slice(2)}-${hex(x.instance, 16).slice(2)}.bin`] = x.data;
        lots++; resN += t.res.length; routing += t.dropped.length; objs += t.objects?.moved ?? 0;
      }
    }
    report.push(`8 lots whole: ${lots} lots, ${resN} resources moved (quadrant offset + sea lift), ${objs} placed roots moved, ${routing} lot routing dropped, lots not carried (blend dropped them or no lot record): ${skipped}, blank lot names set: ${named}`);
  });
  report.push('routing: not merged; Create a World rebuilds it');
  const gs = slots.map(([c, r], s) => { const k = order.findIndex(o => o.slot === s); return { c, r, world: k < 0 ? null : order[k].w.name, pieces: k < 0 ? null : pieceRanges[k] ?? null }; });
  files['grid.json'] = JSON.stringify({ cols: grid.cols, rows: grid.rows, slotM: S, sideM: grid.cols * S, layoutHash: layoutHash(grid.cols, grid.rows, S, gs.map(x => x.world)), slots: gs }, null, 1) + '\n';
  return { files, report };
}

function info(w: World): string {
  const s = Float32Array.from(w.h).sort(), pc = (p: number) => s[Math.floor((s.length - 1) * p)].toFixed(2), ys = w.lots.map(l => l.y).sort((a, b) => a - b);
  return `${w.name}: ${w.size} m, sea ${w.sea.toFixed(2)} m, heights min ${pc(0)} p10 ${pc(0.1)} p25 ${pc(0.25)} median ${pc(0.5)} max ${pc(1)} m; lots ${w.lots.length}${w.badLots ? ` (+${w.badLots} unread)` : ''}, lowest lot heights ${ys.slice(0, 6).map(v => v.toFixed(2)).join(' ')}`;
}

function synth(size: number, f: (x: number, z: number) => number, lots: Lot[] = []): World {
  const n = size + 1, h = new Float32Array(n * n);
  for (let z = 0; z < n; z++) for (let x = 0; x < n; x++) h[z * n + x] = f(x, z);
  return { name: 'w', size, sea: 0, h, lots, badLots: 0, res: [] };
}
function selfCheck() {
  // regex: Sims3Pack part list
  const xml = '<Sims3Package><PackagedFile><Name>a.package</Name><Length>12</Length><Offset>0</Offset><Crc>1</Crc></PackagedFile><PackagedFile>\n<Name>b.png</Name>\n<Length>3</Length>\n<Offset>12</Offset></PackagedFile></Sims3Package>';
  assert.deepEqual([...xml.matchAll(PART_RE)].map(m => [m[1], m[2]]), [['12', '0'], ['3', '12']]);
  assert.equal([...'<PackagedFile><Length>x</Length><Offset>1</Offset></PackagedFile>'.matchAll(PART_RE)].length, 0);
  assert.equal([...'<Length>5</Length><Offset>1</Offset>'.matchAll(PART_RE)].length, 0);
  const pack = Buffer.concat([Buffer.from([7, 0, 0, 0]), Buffer.from('TS3Pack'), Buffer.from([1, 1]), (() => { const b = Buffer.alloc(4); b.writeUInt32LE(Buffer.byteLength(xml)); return b; })(), Buffer.from(xml), Buffer.from('DBPF-payload'), Buffer.from('png')]);
  assert.equal(unpackSims3Pack(pack).toString(), 'DBPF-payload');
  assert.throws(() => unpackSims3Pack(Buffer.from('nothing here at all')), /not a Sims3Pack/);

  // lot record
  const str = (s: string) => { const b = Buffer.alloc(4 + s.length * 2); b.writeUInt32LE(s.length); b.write(s, 4, 'utf16le'); return b; };
  const tail = Buffer.alloc(24); tail.writeFloatLE(100.5, 0); tail.writeFloatLE(12, 4); tail.writeFloatLE(40, 8); tail.writeFloatLE(1.5, 12); tail.writeUInt32LE(30, 16); tail.writeUInt32LE(20, 20);
  const rec = Buffer.concat([Buffer.alloc(26, 7), str('Lot A'), str(''), str('x'), tail]);
  assert.deepEqual(parseLot(rec), { name: 'Lot A', x: 100.5, y: 12, z: 40, rot: 1.5, sx: 30, sz: 20 });
  assert.deepEqual(parseLot(setLotName(rec, 'Setra 37A500')), { name: 'Setra 37A500', x: 100.5, y: 12, z: 40, rot: 1.5, sx: 30, sz: 20 });
  assert.ok(setLotName(setLotName(rec, ''), 'Lot A').equals(rec));
  tail.writeUInt32LE(65, 16); assert.throws(() => parseLot(Buffer.concat([Buffer.alloc(26), str(''), str(''), str(''), tail])), /not as decoded/);

  assert.equal(permutations([0, 1, 2, 3]).length, 24);
  assert.deepEqual(seaShifts([5, 20, 0, 20]), [15, 0, 20, 0]);
  assert.equal(seaLevelOf(Buffer.from([4, 0, 0, 0, 0x20, 0x41])), 10); // the sea record world-empty.ts writes

  // layout: world 0 is high on its x-max edge only, world 1 high on its x0 edge only, 2 and 3 flat: 0 left of 1 wins
  const S = 16, ramp = (x: number) => (x / S) * 40;
  const ws = [synth(S, x => ramp(x)), synth(S, x => 40 - ramp(x)), synth(S, () => 0), synth(S, () => 0)];
  const ranked = rankLayouts(ws, [0, 0, 0, 0]);
  assert.ok(Math.abs(ranked[0].score - 10) < 1e-3, `best score ${ranked[0].score}`); // 0|1 seam exact; their flat-neighbour seams average 20 each; 2|3 exact
  assert.ok(ranked[0].layout.join('') === '0123' || ranked[0].layout.join('') === '2301', ranked[0].layout.join(''));
  assert.ok(ranked[23].score > ranked[0].score);

  // stitch: four flat worlds at 0 / 10 / 20 / 30 m, band 4
  const flat = [0, 10, 20, 30].map(v => synth(S, () => v, [{ name: `L${v}`, x: 2, y: v, z: 2, rot: 0, sx: 2, sz: 2 }, { name: 'near', x: 14, y: v, z: 14, rot: 0, sx: 2, sz: 2 }]));
  const { h, n, steepest } = stitchHeights(flat, [0, 0, 0, 0], [0, 1, 2, 3], 4);
  assert.equal(n, 2 * S + 1);
  const at = (x: number, z: number) => h[z * n + x];
  assert.equal(at(0, 0), 0); assert.equal(at(2 * S, 0), 10); assert.equal(at(0, 2 * S), 20); assert.equal(at(2 * S, 2 * S), 30); // corners untouched
  assert.equal(at(S - 4, 3), 0); assert.equal(at(S + 4, 3), 10);                 // outside the band: unchanged
  assert.equal(at(S, 3), 5); assert.equal(at(3, S), 10);                           // seam lines: mean of the two edges
  assert.equal(at(S, S), 15);                                                      // centre: mean of all four
  for (let x = 1; x < n; x++) assert.ok(at(x, 3) >= at(x - 1, 3) - 1e-4, 'monotonic across the x seam');
  assert.ok(steepest < 5 && steepest > 0, `steepest ${steepest}`);
  // equal worlds: the stitch changes nothing
  const same = stitchHeights([0, 1, 2, 3].map(() => synth(S, () => 7)), [0, 0, 0, 0], [3, 2, 1, 0], 8);
  assert.ok(same.h.every(v => v === 7) && same.steepest === 0);
  // sea shift lifts a whole quadrant
  const lifted = stitchHeights(flat, seaShifts([0, 10, 20, 30]), [0, 1, 2, 3], 4);
  assert.ok(lifted.h.every(v => Math.abs(v - 30) < 1e-4));

  // full run: PNG round trip, clamp, lot table
  const out = stitch(flat, [0, 0, 0, 0], [0, 1, 2, 3], 4, 25);
  assert.equal(out.side, 2 * S);
  const p = out.png; assert.equal(p.subarray(0, 8).toString('hex'), '89504e470d0a1a0a'); assert.equal(p.readUInt32BE(16), 2 * S); assert.equal(p[24], 16); assert.equal(p[25], 0);
  const idatLen = p.readUInt32BE(33), raw = inflateSync(p.subarray(41, 41 + idatLen));
  assert.equal(raw.length, 2 * S * (1 + 4 * S)); assert.equal(raw[0], 0);
  assert.equal(raw.readUInt16BE(1), 0); assert.equal(raw.readUInt16BE(1 + (2 * S - 1) * 2), Math.round(10 / 25 * 65535));
  assert.equal(out.px[(2 * S - 1) * 2 * S + 2 * S - 1], 65535);                 // 30 m clamped at 25 m
  assert.equal(crc32(p.subarray(12, 29)), p.readUInt32BE(29));
  assert.deepEqual(out.counts, { keep: 1, seam: 6, high: 1 }); // only (2, 2) in quadrant 0-0 and (30, 30) in 1-1 are 4 m clear of both seams
  const rows = out.lotsCsv.trim().split('\n'); assert.equal(rows.length, 9);
  assert.ok(rows.includes('"w","1-1","near","30.00","30.00","30.00","0.0000","2","2","drop-high",""'), rows.join('|'));
  assert.ok(rows.includes('"w","0-0","L0","2.00","0.00","2.00","0.0000","2","2","keep",""'));
  assert.throws(() => stitch([...flat.slice(0, 3), synth(8, () => 0)], [0, 0, 0, 0], undefined, 4, 25), /sizes differ/);
  assert.throws(() => stitch(flat, [0, 0, 0, 0], [0, 0, 1, 2], 4, 25), /world 0 in slots 0 and 1: the same world twice/);
  // coast gate: a shoreline lot (terrain 1..4 m under it, its sea at 2 m) keeps -1 m above the water when the lift
  // matches the sea step (sea levels from the files), and fails the stitch when a wrong --sea lifts it by 2 m more
  const shore = { ...synth(16, x => x), sea: 2 }; shore.lots = [{ name: 'Beach', x: 1, y: 1, z: 1, rot: 0, sx: 3, sz: 3, id: 7n }];
  const land = () => ({ ...synth(16, () => 9), sea: 5 }), coastWorlds = [shore, land(), land(), land()];
  const okCoast = stitch(coastWorlds, coastWorlds.map(w => w.sea), [0, 1, 2, 3], 2, 50);
  assert.ok(okCoast.keep.has(7n) && okCoast.report.some(l => /coast gate: 1 coast lots keep/.test(l)));
  assert.throws(() => stitch(coastWorlds, [0, 5, 5, 5], [0, 1, 2, 3], 2, 50), /coast gate: 1 of 1 .*0000000000000007 Beach .*-1\.00 -> 1\.00/s);
  const inland = { ...synth(16, () => 9), sea: 2 }; inland.lots = [{ name: 'house', x: 1, y: 9, z: 1, rot: 0, sx: 3, sz: 3, id: 8n }];
  assert.equal(coastGate([inland, land(), land(), land()], [0, 1, 2, 3], 5, inland.h, 17, new Set([8n])).checked.length, 0); // 7 m up: not a coast lot

  // lot rectangle: the position is a corner, a quarter turn sends the x side towards -z
  const pts = lotPoints({ name: '', x: 10, y: 0, z: 10, rot: Math.PI / 2, sx: 4, sz: 2 }).map(p => p.map(v => Math.round(v * 1e6) / 1e6));
  assert.deepEqual(pts, [[10, 10], [12, 10], [10, 8], [12, 8], [10, 6], [12, 6]]);
  assert.equal(lotFlat(synth(S, () => 5), { name: '', x: 2, y: 5, z: 2, rot: 0, sx: 4, sz: 4 }), 1);
  assert.equal(lotFlat(synth(S, () => 5), { name: '', x: 2, y: 6, z: 2, rot: 0, sx: 4, sz: 4 }), 0);

  // seam rules: slope cap, sea floor, mean along the seam
  const B = 64, big = [0, 10, 0, 10].map(v => synth(B, () => v)), id4 = [0, 1, 2, 3], zero = [0, 0, 0, 0];
  const capped = stitchHeights(big, zero, id4, 4, { slope: 0.5 });
  assert.equal(capped.reach, 15);                                                  // 1.5 x 5 m / 0.5
  assert.ok(capped.steepest <= 0.5 + 1e-3 && stitchHeights(big, zero, id4, 4).steepest > 1, `capped ${capped.steepest}`);
  assert.deepEqual(seamSteps(capped.h, capped.n, 16).map(s => Math.round(s.max)), [0, 0, 10, 10]);
  const floor = stitchHeights(big, zero, id4, 4, { sea: 5 }), fa = (x: number, z: number) => floor.h[z * floor.n + x];
  assert.equal(fa(B, 3), 0); assert.equal(fa(B - 2, 3), 0); assert.equal(fa(B + 4, 3), 10); // the sea floor side is untouched
  assert.ok(fa(B + 1, 3) > 0 && fa(B + 1, 3) < 10);
  const rough = [synth(B, (x, z) => (x === B ? (z % 2 ? 1 : -1) : 0)), synth(B, () => 0), synth(B, () => 0), synth(B, () => 0)];
  const stripes = (o: SeamOpts) => { const r = stitchHeights(rough, zero, id4, 8, o); return Math.abs(r.h[10 * r.n + B + 1] - r.h[11 * r.n + B + 1]); };
  assert.ok(stripes({}) > 0.5 && stripes({ smooth: 8 }) < 0.1, `stripes ${stripes({})} ${stripes({ smooth: 8 })}`);

  // paint map: write, read back, tile index in the joined map
  const rawT = Buffer.alloc(256, 7);
  const bm: BlendMap = { w: 32, h: 32, layers: [new Map<number, Tile>([[0, 255], [1, 255], [2, rawT], [3, 255]]), new Map<number, Tile>([[1, rawT]])] };
  const bb = writeBlend(bm, T_BLEND);
  assert.equal(bb.length % 4, 0); assert.equal(bb.readUInt32LE(0), 0xa5ff0300); assert.equal(bb.readUInt32LE(24), 2);
  assert.deepEqual(parseBlend(bb, T_BLEND), bm);
  assert.equal(bb.readUInt32LE(28), 5 + 3 * 4 + 259);                              // size field of the first record
  assert.equal(moveTile(1, 2, 1, 1), 11); assert.equal(moveTile(1, 2, 0, 0), 1); assert.equal(moveTile(128 * 128 - 1, 128, 1, 1), 65535);
  const joined = mergeBlend([bm, bm, bm, bm], [[0, 1], [0, 2], [3, 1], [0, 1]], QUADS, 4);
  assert.deepEqual([joined.w, ...joined.layers.map(l => l.size)], [64, 12, 3, 1, 4]);
  assert.equal(joined.layers[1].get(11), rawT); assert.equal(joined.layers[1].get(1), rawT); assert.equal(joined.layers[2].get(moveTile(1, 2, 1, 0)), rawT);
  assert.deepEqual(parseBlend(writeBlend(joined, T_BLEND), T_BLEND), joined);
  const badFlag = Buffer.from(bb); badFlag[28 + 9 + 2] = 2; assert.throws(() => parseBlend(badFlag, T_BLEND), /flag 2/);
  assert.throws(() => parseBlend(bb.subarray(0, bb.length - 8), T_BLEND), RangeError);
  // gap 11: a joined map above 65,536 tiles is written as version 4 and reads back
  const wide65 = mergeBlend([0, 1, 2, 3].map(() => ({ w: 2064, h: 2064, layers: [new Map<number, Tile>([[129 * 129 - 1, 255]])] })), [[0], [0], [0], [0]], QUADS, 1);
  const wide65B = writeBlend(wide65, T_BLEND);
  assert.equal(wide65B.readUInt32LE(0), 0xa5ff0400); assert.equal(wide65.layers[0].size, 4); assert.ok([...wide65.layers[0].keys()].some(i => i > 65535));
  assert.deepEqual(parseBlend(wide65B, T_BLEND), wide65);
  assert.throws(() => mergeBlend([bm], [[0, 1]], QUADS, 257), /257 paint layers/);
  const maskFix = writeBlend({ w: 256, h: 256, layers: [new Map<number, Tile>([[0, 128]])] }, T_MASK);
  assert.equal(maskFix.length, 40); assert.equal(parseBlend(maskFix, T_MASK).layers[0].get(0), 128);
  // paint format version 4 (docs/026 §3.1): the same vectors as the self-check of native/atlas/world8192.cpp
  assert.deepEqual([paintIdx(0xff, 0xff, 0, 0), paintIdx(0, 0, 1, 0), paintIdx(0xff, 0xff, 3, 0), paintIdx(0x34, 0x12, 0x56, 0x78)], [65535, 65536, 262143, 0x78563412]);
  assert.deepEqual([0xa5ff0400, 0xa5ff04c7, 0xa5ff0300, 0xa5ff0100, 0xa5ff0500, 0x12340400, 0xa5ff0304].map(tagWide), [true, true, false, false, false, false, false]);
  assert.deepEqual([65536, 65537, 262144, 0].map(saveTagFor), [0xa5ff0300, 0xa5ff0400, 0xa5ff0400, 0xa5ff0300]);
  for (let idx = 0; idx < 262144; idx += 4099) assert.equal(paintIdx(idx >> 8 & 255, idx & 255, idx >> 16 & 255, idx >>> 24), idx);
  const g3 = growBlend(bm, 4096), b3 = writeBlend(g3, T_BLEND);                     // 65,536 tiles: still version 3
  assert.equal(b3.readUInt32LE(0), 0xa5ff0300); assert.equal(b3.readUInt32LE(28), 5 + 3 * 4 + 259); assert.deepEqual(parseBlend(b3, T_BLEND), g3);
  assert.deepEqual([...g3.layers[0].keys()], [0, 1, 256, 257]);                    // 2 x 2 tiles re-numbered to rows of 256
  const wideMap: BlendMap = { w: 8192, h: 8192, layers: [new Map<number, Tile>([[0, 9], [65535, 10], [65536, 11], [0x30201, rawT], [262143, 12]]), new Map<number, Tile>([[0x12345, 200]])] };
  const b4 = writeBlend(wideMap, T_BLEND);
  assert.equal(b4.readUInt32LE(0), 0xa5ff0400); assert.equal(b4.length % 4, 0);
  assert.equal(b4.readUInt32LE(28), 5 + 4 * 6 + 261);                               // record 0: four whole-tile values, one tile of 256
  assert.deepEqual([...b4.subarray(37, 37 + 18)], [0, 0, 1, 0, 0, 9, 0xff, 0xff, 1, 0, 0, 10, 0, 0, 1, 1, 0, 11]); // high, low, flag, bits 16-23, bits 24-31, value
  assert.deepEqual([...b4.subarray(55, 60)], [0x02, 0x01, 0, 0x03, 0]); assert.ok(b4.subarray(60, 316).equals(rawT));
  // the game's loop with the stub of docs/026 §2.2: three vanilla bytes, then PaintRead takes two more when the tag is wide
  const port = (b: Buffer) => { let o = 28; const tag = b.readUInt32LE(0), out: [number, number, number][] = [];
    for (let rec = 0; rec < b.readUInt32LE(20); rec++) { const end = o + 4 + b.readUInt32LE(o); let n = b.readUInt32LE(o + 4); o += 9;
      while (n--) { const hi = b[o], lo = b[o + 1], flag = b[o + 2]; o += 3; let idx = paintIdx(hi, lo, 0, 0); if (tagWide(tag)) { idx = paintIdx(hi, lo, b[o], b[o + 1]); o += 2; } out.push([rec, idx, flag]); o += flag ? 1 : 256; }
      assert.equal(o, end); o = (o + 3) & ~3; }
    assert.equal(o, b.length); return out; };
  assert.deepEqual(port(b4), [[0, 0, 1], [0, 65535, 1], [0, 65536, 1], [0, 0x30201, 0], [0, 262143, 1], [1, 0x12345, 1]]);
  assert.deepEqual(port(b3).map(t => t[1]), [0, 1, 256, 257, 1]);
  assert.deepEqual(parseBlend(b4, T_BLEND), wideMap);
  const g4 = growBlend(bm, 8192, { layer: 1, value: 77 }), p4 = parseBlend(writeBlend(g4, T_BLEND), T_BLEND);
  assert.deepEqual(p4, g4); assert.equal(p4.layers[1].size, 262144); assert.deepEqual(p4.layers[1].get(1), rawT); assert.equal(p4.layers[1].get(262143), 77); assert.deepEqual([...p4.layers[0].keys()], [0, 1, 512, 513]);
  assert.throws(() => parseBlend(Buffer.concat([u32b(0xa5ff0300), b4.subarray(4)]), T_BLEND), /blend map header/); // a wide map under the version 3 tag
  assert.throws(() => growBlend(bm, 16), /cannot grow/);
  assert.deepEqual(mergeLayers([['a', 'b'], ['b', 'a'], ['c'], ['a', 'c']]), { merged: ['a', 'b', 'a', 'c'], maps: [[0, 1], [1, 2], [3], [0, 3]] });
  assert.throws(() => mergeLayers([0, 1, 2, 3].map(w => Array.from({ length: 65 }, (_, i) => `${w}-${i}`))), /limit is 256/);

  // paint header
  const wtxt = (keys: [number, bigint][], extra = false, v = 12) => {
    const cell = Buffer.concat([u32b(0, 0, 256, 256), f32b(128, 128), u32b(1), Buffer.from([0]), u32b(extra ? 1 : 0), Buffer.alloc(extra ? 5 : 0)]);
    return Buffer.concat([u32b(v), u16b(0), u32b(256, 256, 1, 300, keys.length), ...keys.map(([g, i]) => Buffer.concat([u32b(0x00b2d882, g), u64b(i), strb('t' + i)])),
      ...(v === 11 ? [] : [u32b(keys.length), ...keys.map((_, i) => Buffer.concat([u32b(0), strb('Layer' + i)]))]), u32b(1), u32b(cell.length), cell]);
  };
  const wt = parseWtxt(wtxt([[0, 5n], [8, 6n]], true));
  assert.deepEqual([wt.w, wt.maxHeight, wt.layers[1].key, wt.layers[1].name, wt.names[1]], [256, 300, '0x00B2D882:0x00000008:0x0000000000000006', 't6', 'Layer1']);
  assert.deepEqual(wt.cells, [{ x: 0, z: 0, ids: [0], extra: 5 }]);
  assert.throws(() => parseWtxt(wtxt([[0, 5n]]).subarray(0, 40)), RangeError);
  const gw = growWtxt(wtxt([[0, 5n], [8, 6n]], true), 768), gp = parseWtxt(gw.data);   // docs/017 §2.4
  assert.deepEqual([gw.added, gw.id, gp.w, gp.h, gp.cells.length], [8, 0, 768, 768, 9]); assert.deepEqual(checkWtxt(gw.data), []);
  assert.deepEqual(gp.cells[0], wt.cells[0]); assert.deepEqual(gp.cells[8], { x: 512, z: 512, ids: [0], extra: 0 });
  assert.equal(gw.data.readFloatLE(gw.data.length - 17), 640); assert.equal(gw.data.length, wtxt([[0, 5n], [8, 6n]], true).length + 8 * 37);
  assert.ok(checkWtxt(Buffer.concat([u32b(12), u16b(0), u32b(512, 512), wtxt([[0, 5n]]).subarray(14)])).some(l => /1 cell records, want 4/.test(l)), 'size fields alone leave null cells');
  assert.equal(growWtxt(gw.data, 768).added, 0); assert.throws(() => growWtxt(gw.data, 512), /cannot grow/);
  // version 11 (EA worlds, gap 10): no name list between the layers and the cells
  const w11 = wtxt([[0, 5n], [8, 6n]], true, 11), p11 = parseWtxt(w11), g11 = growWtxt(w11, 768);
  assert.deepEqual([p11.version, p11.layers.length, p11.names.length, p11.cells], [11, 2, 0, wt.cells]);
  assert.deepEqual(checkWtxt(g11.data), []); assert.equal(g11.added, 8); assert.equal(g11.data.readUInt32LE(0), 11);
  assert.deepEqual(parseWtxt(g11.data).cells[8], { x: 512, z: 512, ids: [0], extra: 0 });
  assert.throws(() => parseWtxt(wtxt([[0, 5n]], false, 13)), /version is not 11 or 12/);

  // roads: write, read back, join with new ids, the 16-bit limits
  const rtype = (name: string) => Buffer.concat([strb(name), ...Array.from({ length: 7 }, () => Buffer.concat([Buffer.alloc(40, 1), strb('a.dds'), strb('')]))]);
  const net: Roads = { nodes: [[{ x: 10, z: 20, a: 0.5, kind: 1, links: [{ slot: 0, id: 3, flag: 1 }] }], [{ x: 11, z: 21, a: 0, kind: 0, links: [{ slot: 2, id: 4, flag: 0 }] }]],
    pieces: [[{ pts: [10, 20, 12, 22, 14, 24, 16, 26], kind: 0x01000001, b: 0, links: [{ slot: 0, id: 1, flag: 0 }] }], [{ pts: [1, 2, 3, 4, 5, 6, 7, 8], kind: 0, b: 1, links: [{ slot: 1, id: 2, flag: 3 }] }]],
    refs: [{ id: 3, obj: 0x1122334455667788n, f: 0 }], types: [rtype('dirt')] };
  const rb = writeRoads(net);
  assert.deepEqual(parseRoads(rb), net);
  assert.equal(writeRoads({ nodes: [[], []], pieces: [[], []], refs: [], types: [] }).length, 16);
  const two = mergeRoads([{ roads: net, dx: 0, dz: 0 }, { roads: net, dx: 100, dz: 200 }]);
  assert.deepEqual([two.nodes[0][0].links[0].id, two.nodes[0][1].links[0].id, two.nodes[1][1].links[0].id, two.pieces[0][1].links[0].id, two.pieces[1][0].links[0].id], [5, 6, 8, 2, 3]);
  assert.deepEqual([two.nodes[0][1].x, two.nodes[0][1].z, two.pieces[0][1].pts[0], two.pieces[0][1].pts[7], two.pieces[0][1].kind, two.nodes[0][1].kind, two.nodes[1][1].kind], [110, 220, 110, 226, 0x01000002, 2, 0]);
  assert.deepEqual([two.refs.map(x => x.id), two.types.length], [[5, 6], 2]);
  assert.deepEqual(parseRoads(writeRoads(two)), two);
  // a CAW save with no road texture set: every record kind 100, 0 road types (AtlasSlide4096 roads job, 2026-12-04)
  const caw: Roads = { nodes: [[{ x: 1, z: 2, a: 0, kind: 100, links: [{ slot: 0, id: 3, flag: 1 }] }], [{ x: 3, z: 4, a: 0, kind: 100, links: [] }]],
    pieces: [[{ pts: [1, 2, 3, 4, 5, 6, 7, 8], kind: 100, b: 0, links: [{ slot: 0, id: 1, flag: 0 }] }], [{ pts: [1, 2, 3, 4, 5, 6, 7, 8], kind: 100, b: 0, links: [] }]], refs: [], types: [] };
  const cb = writeRoads(caw);
  assert.deepEqual(parseRoads(cb), caw); assert.ok(writeRoads(parseRoads(cb)).equals(cb));
  const cn = mergeRoads([{ roads: net, dx: 0, dz: 0 }, { roads: caw, dx: 0, dz: 0 }]);
  assert.deepEqual([cn.nodes[0][1].kind, cn.pieces[1][1].kind, cn.types.length], [100, 100, 1], 'kind 100 is not renumbered');
  // every CAW built-in kind (>= 100: 110 in the 13:13 run of the same job) parses, writes back and is never renumbered;
  // 1..99 above the type count is still refused
  for (const k of [101, 110, 0xffff, 0x0100006e]) {
    const kb = Buffer.from(cb); kb.writeUInt32LE(k, 26); const kr = parseRoads(kb);
    assert.ok(writeRoads(kr).equals(kb), `kind ${k} writes back`);
    assert.equal(mergeRoads([{ roads: net, dx: 0, dz: 0 }, { roads: kr, dx: 0, dz: 0 }]).nodes[0][1].kind, k, `kind ${k} is not renumbered`);
  }
  const k99 = Buffer.from(cb); k99.writeUInt32LE(99, 26); assert.throws(() => parseRoads(k99), /road kind 99 with 0 road types/);
  assert.deepEqual([0, 1, 99, 100, 110, 0x01000002, 0x0100006e].map(roadTypeOf), [0, 1, 99, 0, 0, 2, 0]);
  const badLink = Buffer.from(rb); badLink.writeUInt16LE(9, 32); assert.throws(() => parseRoads(badLink), /road link to 9 of 4/);
  const many: Roads = { nodes: [Array.from({ length: 16384 }, () => ({ x: 0, z: 0, a: 0, kind: 0, links: [] })), []], pieces: [[], []], refs: [], types: [] };
  assert.throws(() => writeRoads(mergeRoads(id4.map(() => ({ roads: many, dx: 0, dz: 0 })))), /65536 road junctions.*16 bits/);
  assert.equal(writeRoads(mergeRoads([0, 1, 2].map(() => ({ roads: many, dx: 0, dz: 0 })))).length, 16 + 3 * 16384 * 17);

  // cell keys, bounds, layers
  assert.equal(moveCellKey(0x0001000004000600n, 2048, 2048), 0x000100000c000e00n);
  assert.throws(() => moveCellKey(0n, 65536, 0), /65,535 m/);
  const bnd = (size: number, minX = 0) => { const b = Buffer.alloc(39); b.writeUInt16LE(14, 0); b.writeFloatLE(minX, 2); b.writeUInt32LE(size, 10); b.writeUInt32LE(size, 14); b[30] = 9; return b; };
  const snd = (size: number) => { const b = Buffer.alloc(36); b.writeUInt32LE(size, 28); b.writeUInt32LE(size, 32); return b; };
  const mb = mergeBounds(id4.map(() => bnd(256)), id4.map(() => snd(256)));
  assert.deepEqual([mb.size, mb.bounds.readUInt32LE(10), mb.bounds.readUInt32LE(14), mb.bounds[30], mb.second!.readUInt32LE(28)], [512, 512, 512, 9, 512]);
  assert.throws(() => mergeBounds([bnd(256, 5), bnd(256), bnd(256), bnd(256)], []), /origin is 5, 0/);
  assert.throws(() => mergeBounds([bnd(256), bnd(512), bnd(256), bnd(256)], []), /differ in version or size/);
  const lh = Buffer.concat([u16b(4), strb('Trees'), u32b(1), u64b(7n), u32b(1)]), lo = Buffer.concat([u32b(2), u64b(1n), strb('treeAsh'), u64b(2n), strb('')]);
  assert.deepEqual(parseLayerHeader(lh), { name: 'Trees', lots: [7n] });
  assert.deepEqual(parseLayerObjects(lo), [{ id: 1n, name: 'treeAsh' }, { id: 2n, name: '' }]);
  assert.throws(() => parseLayerObjects(Buffer.concat([lo, Buffer.alloc(1)])), /1 bytes left over/);

  // step 2 end to end on four synthetic 256 m worlds; worlds 0 and 3 share a lot id, world 2 has no road resource
  const res = (type: number, body: Buffer, instance = 1n): Res => ({ type, group: 0, instance, body });
  const cellBody = Buffer.alloc(24);
  const cw = (i: number): World => ({ ...synth(256, () => 5, [{ name: 'L', x: 20, y: 5, z: 20, rot: 0, sx: 10, sz: 10, id: BigInt(100 + (i === 3 ? 0 : i)) }]), name: 'w' + i, res: [
    res(T_LAYER, bnd(256)), res(T_BOUNDS2, snd(256)), res(T_WTXT, wtxt(i % 2 ? [[0, 5n], [0, 9n]] : [[0, 5n]])),
    res(T_BLEND, writeBlend({ w: 256, h: 256, layers: [new Map<number, Tile>([[0, 255], [255, rawT]]), ...(i % 2 ? [new Map<number, Tile>([[3, 9]])] : [])] }, T_BLEND)), res(T_MASK, maskFix),
    ...(i === 2 ? [] : [res(T_ROAD, rb)]), res(T_CELL, cellBody, 0n), res(T_CELL2, Buffer.alloc(4), 0n), res(T_CELL2, Buffer.alloc(4), 0x0001000000000000n),
    res(T_LAYERHDR, lh, 50n), res(T_LAYEROBJ, lo, 50n), res(T_OBJLIST, synthObjectList([{ id: 0x4646n + BigInt(i), pos: [10, 5, 20] }, { id: 0x4700n, pos: [0, 0, 1], parent: 0x4646n + BigInt(i) }]), 50n), res(T_REFS, Buffer.from('refs' + i), 50n),
    { type: T_IMPMODEL, group: 0x00b0c507, instance: BigInt(100 + (i === 3 ? 0 : i)), body: Buffer.from('lm' + i) }, { type: T_IMPIMAGE, group: 0x00bc1e4c, instance: BigInt(100 + (i === 3 ? 0 : i)), body: Buffer.from('im' + i) },
    { type: T_IMPIMAGE, group: 1, instance: 100n, body: Buffer.from('not imposter') }, { type: T_IMPMODEL, group: 0x00b0c507, instance: 999n, body: Buffer.from('no lot') }] });
  const cws = id4.map(cw), cr = carry(cws, id4), rep = cr.report.join('\n');
  assert.ok(rep.includes('7 imposters: 6 keys for 4 lots (instance = lot id), lot model present for 3; keys a later world repeats, skipped: 2'), rep);
  assert.equal((cr.files['res/01661233-00B0C507-0000000000000065.bin'] as Buffer).toString(), 'lm1');
  assert.equal(Object.keys(cr.files).filter(k => /^res\/(01661233|00B2D882)-/.test(k)).length, 6, 'only imposter groups on lot instances');
  const jb = parseBlend(cr.files['res/3D8632D0.bin'] as Buffer, T_BLEND);
  assert.deepEqual([jb.w, jb.layers.length, jb.layers[0].size, jb.layers[1].size], [512, 2, 8, 2]);
  assert.ok(Buffer.isBuffer(jb.layers[0].get(1023)) && jb.layers[1].get(3 + 16) === 9 && jb.layers[1].get(16 * 32 + 3 + 16) === 9);
  assert.equal(parseBlend(cr.files['res/05DA8AF6.bin'] as Buffer, T_MASK).layers[0].get(16 * 32 + 16), 128);
  assert.equal((cr.files['paint-layers.csv'] as string).trim().split('\n').length, 7);
  assert.ok(rep.includes('3 roads: BLOCKED: w2: 0 resources of type 0x9063660E') && !cr.files['res/9063660E.bin'], rep);
  assert.equal(cr.report.filter(l => l.includes('BLOCKED:')).length, 1);
  assert.ok(rep.includes('duplicates 1: 0x0000000000000064 (w0, w3)') && rep.includes('1/1, 1/1, 1/1, 1/1'), rep);
  const cellRows = (cr.files['cells.csv'] as string).trim().split('\n');
  assert.equal(cellRows.length, 13); assert.ok(cellRows.includes('"w3","0x033B2B66","0x00000000","0x0000000000000000","0x0000000001000100"'), cellRows.join('|'));
  assert.ok(cellRows.includes('"w1","0xAE39399F","0x00000000","0x0001000000000000","0x0001000000000100"'));
  assert.ok(rep.includes('repeats its key at body +20 in 4 of 4'));
  assert.equal((cr.files['res/90624C1B.bin'] as Buffer).readUInt32LE(10), 512); assert.equal((cr.files['res/06CE4804.bin'] as Buffer).readUInt32LE(32), 512);
  assert.ok(rep.includes('4 layers, 8 objects listed, 4 lot entries; object ids shared by two worlds: 6'), rep);
  assert.ok(rep.includes('transforms carried: 4 placed roots moved, 4 children kept local, 0 not placed; layer instances re-keyed: 3'), rep);
  const objFiles = Object.keys(cr.files).filter(k => k.startsWith('res/4D1A5589-')), refFiles = Object.keys(cr.files).filter(k => k.startsWith('res/05ED1226-'));
  assert.deepEqual([objFiles.length, refFiles.length, objFiles[0]], [4, 4, 'res/4D1A5589-00000000-0000000000000032.bin']);
  assert.deepEqual(objFiles.map(k => parseObjectList(cr.files[k] as Buffer).recs.map(x => [x.pos[0], x.pos[2]])), [[[10, 20], [0, 1]], [[266, 20], [0, 1]], [[10, 276], [0, 1]], [[266, 276], [0, 1]]]);
  // whole lots (step 8): lot 101 of w1 (slot x 1) gets its record, one lot-local image and routing; routing is dropped, the corner moves by the quadrant and the sea lift, the id stays
  { const lotRec = Buffer.alloc(70); lotRec.writeUInt16LE(45, 0); lotRec.writeFloatLE(20, 38); lotRec.writeFloatLE(5, 42); lotRec.writeFloatLE(20, 46);
    const cws8 = cws.map((w, i) => i !== 1 ? w : { ...w, res: [...w.res, { type: T_LOT, group: 0, instance: 101n, body: lotRec }, { type: 0x00b2d882, group: 7, instance: 101n, body: Buffer.from('img') }, { type: T_LOTROUTING, group: 0, instance: 101n, body: Buffer.from('route') }] });
    const w8 = carry(cws8, id4, [0, 2.5, 0, 0], new Set([101n])), r8 = w8.report.join('\n'), lf = w8.files['res/D063545B-00000000-0000000000000065.bin'] as Buffer;
    assert.ok(r8.includes('8 lots whole: 1 lots, 4 resources moved (quadrant offset + sea lift), 0 placed roots moved, 1 lot routing dropped'), r8);
    const lo = lotPosAt(lf); assert.deepEqual([lf.readFloatLE(lo), lf.readFloatLE(lo + 4), lf.readFloatLE(lo + 8)], [276, 7.5, 20]);
    assert.equal(lf.toString('utf16le', 30, 30 + 2 * lf.readUInt32LE(26)), 'w1 000065'); assert.ok(r8.includes('blank lot names set: 1'), r8); // blank name -> world + id tail
    assert.ok(w8.files['res/00B2D882-00000007-0000000000000065.bin'] && !Object.keys(w8.files).some(k => k.startsWith('res/046A7235-')));
    assert.ok(carry(cws8, id4, [0, 2.5, 0, 0], new Set()).report.join('\n').includes('8 lots whole: 0 lots')); }
  const raised = carry(cws, id4, [0, 2.5, 0, 0]); assert.equal(parseObjectList(raised.files[Object.keys(raised.files).filter(k => k.startsWith('res/4D1A5589-'))[1]] as Buffer).recs[0].pos[1], 7.5, 'sea shift lifts the roots');
  assert.equal((cr.files[refFiles[1]] as Buffer).toString(), 'refs1', 'key table carried as stored');
  cws[2] = cw(0);
  const cr2 = carry(cws, [3, 2, 1, 0]), jr = parseRoads(cr2.files['res/9063660E.bin'] as Buffer);
  assert.equal(cr2.report.filter(l => l.includes('BLOCKED:')).length, 0, cr2.report.join('\n'));
  assert.deepEqual([jr.nodes[0].length, jr.nodes[0][0].x, jr.nodes[0][1].x, jr.nodes[0][2].z, jr.nodes[0][3].x, jr.nodes[0][3].z], [4, 10, 266, 276, 266, 276]);
  // layout hash in grid.json: the same layout hashes the same, a swap or a sea slot changes it, the load check sees the change
  const gh = (c: { files: Record<string, Buffer | string> }) => JSON.parse(c.files['grid.json'] as string).layoutHash as string;
  const h1 = gh(cr2), h2 = gh(carry(cws, [3, 2, 1, 0])), h3 = gh(carry(cws, [2, 3, 1, 0])), h4 = gh(carry(cws, [3, 2, 1, -1]));
  assert.ok(/^[0-9a-f]{16}$/.test(h1) && h1 === h2 && h1 === layoutHash(2, 2, 256, [3, 2, 1, 0].map(i => cws[i].name)) && new Set([h1, h3, h4]).size === 3, `${h1} ${h2} ${h3} ${h4}`);
  assert.deepEqual([layoutDiffers(undefined, h3), layoutDiffers(h1, h1)], [undefined, undefined]);
  assert.match(layoutDiffers(h1, h3)!, new RegExp(`layout hash ${h3} differs from the expected ${h1}`)); assert.match(layoutDiffers(h1, undefined)!, /no layout hash/);
  console.log('world-stitch self-check OK');
}

async function main() {
  const [first, ...rest] = process.argv.slice(2);
  if (['split', 'repair', 'check'].includes(first)) return (await import('./world-regions.ts')).regionsMain(first, rest);
  if (first === 'window') return (await import('./world-window.ts')).windowMain(rest);
  const { values: o, positionals: [cmd, ...files] } = parseArgs({ allowPositionals: true, options: {
    'self-check': { type: 'boolean' }, out: { type: 'string' }, sea: { type: 'string' }, layout: { type: 'string' },
    seam: { type: 'string', default: '96' }, 'max-height': { type: 'string', default: '300' },
    slope: { type: 'string', default: '0.5' }, smooth: { type: 'string', default: '16' }, 'no-carry': { type: 'boolean' }, 'prefer-water': { type: 'boolean' },
    grid: { type: 'string' }, 'layout-file': { type: 'string' }, write: { type: 'string' }, repeat: { type: 'string', default: '1' }, seed: { type: 'string', default: '1' },
    top: { type: 'string', default: '5' }, ini: { type: 'string', default: join(import.meta.dirname, '..', 'native', 'atlas', 'atlas.ini') } } });
  if (o['self-check']) { selfCheck(); const wr = await import('./world-regions.ts'); wr.selfCheckNames(); wr.selfCheckSplit(); wr.selfCheckRepair(); wr.selfCheckCheck(); (await import('./world-objects.ts')).selfCheck(); (await import('./world-window.ts')).selfCheck(); return; }
  const nums = (s: string | undefined, what: string) => { const a = (s ?? '').split(',').map(Number); if (a.length !== files.length || a.some(v => !Number.isFinite(v))) throw new Error(`${what} needs one number per world (${files.length})`); return a; };
  if (cmd === 'info') return files.forEach(f => console.log(info(loadWorld(f))));
  if (cmd !== 'layout' && cmd !== 'stitch') throw new Error('usage: info | layout | stitch | --self-check (see the file header)');
  if (!files.length) throw new Error('need world files');
  // Sea levels from the files; --sea only overrides. Estimates 20/23/29/9.5 put Isla Paradiso's coast 7.4 m above the water.
  const worlds = files.map(loadWorld), sea = o.sea ? nums(o.sea, '--sea') : worlds.map(w => w.sea);
  if (sea.some(v => !Number.isFinite(v))) throw new Error('a world has no sea record 0xB074ACE6: pass --sea');
  worlds.forEach((w, i) => { if (Math.abs(w.sea - sea[i]) > 0.5) console.warn(`${w.name}: --sea ${sea[i]} m, file ${w.sea.toFixed(2)} m: its coast moves ${(w.sea - sea[i]).toFixed(2)} m against the water`); });
  const sg = await import('./stitch-grid.ts'), S = worlds[0].size;
  if (worlds.some(w => w.size !== S)) throw new Error(`world sizes differ: ${worlds.map(w => `${w.name} ${w.size} m`).join(', ')}; a grid needs equal slots`);
  const file = o['layout-file'] ? JSON.parse(readFileSync(o['layout-file'], 'utf8')) as { grid: string; layout: string; worlds: string[] } : undefined;
  if (file && file.worlds.join('|') !== worlds.map(w => w.name).join('|')) throw new Error(`--layout-file lists the worlds ${file.worlds.join(', ')}; pass them in that order`);
  const g = o.grid ?? file?.grid, side = Math.ceil(Math.sqrt(worlds.length));
  const grid = g ? sg.parseGrid(g) : worlds.length === 4 ? G2 : { cols: side, rows: side };
  const bound = sg.engineBound(existsSync(o.ini!) ? readFileSync(o.ini!, 'utf8') : ''), sideM = Math.max(grid.cols, grid.rows) * S;
  const fits = sg.boundLine(sideM, grid, S, bound);
  if (cmd === 'layout') {
    const shifts = seaShifts(sea), m = sg.gridModel(worlds, shifts, grid, sg.seaFill(worlds, shifts, Math.max(...sea)));
    const weights = { land: o['prefer-water'] ? 1000 : 0, edge: 1 }, res = sg.searchLayouts(m, { top: +o.top!, seed: +o.seed!, repeat: +o.repeat!, weights });
    console.log(`grid ${grid.cols} x ${grid.rows}${grid.cols !== grid.rows ? ` (padded to a square of ${Math.max(grid.cols, grid.rows)} with sea slots)` : ''}, slots of ${S} m: ${fits.line}`);
    console.log(`search: ${res.mode}, ${res.evaluated} candidates scored in ${res.ms} ms; weights land ${weights.land}, edge ${weights.edge}; rotation and mirror not searched (the stitcher cannot rotate a world, docs/065 GS-3)`);
    res.top.forEach((c, i) => console.log(`${i + 1}. ${sg.describe(m, c)}`));
    if (+o.repeat! > 1 && res.top.some(c => new Set(c.layout.filter(v => v >= 0)).size < c.layout.filter(v => v >= 0).length)) console.log('repeats are for planning only: stitch refuses a world in two slots (docs/065 Q-065-4)');
    if (o.write) {
      writeFileSync(o.write, JSON.stringify({ grid: `${grid.cols}x${grid.rows}`, layout: sg.formatLayout(res.top[0].layout), worlds: worlds.map(w => w.name), seed: +o.seed!, weights,
        score: sg.describe(m, res.top[0]), bound: fits.line }, null, 1) + '\n');
      console.log(`wrote ${o.write} (stitch --layout-file ${o.write} with the same worlds in the same order)`);
    }
    return;
  }
  if (!o.out) throw new Error('stitch needs --out <dir>');
  if (!fits.ok) throw new Error(`${fits.line}\nnothing written (--ini ${o.ini} sets the bound)`);
  const slope = +o.slope!, smooth = +o.smooth!;
  if (!(slope > 0) || !(smooth >= 0) || !Number.isInteger(smooth)) throw new Error('--slope needs a number above 0, --smooth a whole number of metres');
  const layout = o.layout ? sg.parseLayout(o.layout) : file ? sg.parseLayout(file.layout) : undefined;
  const r = stitch(worlds, sea, layout, +o.seam!, +o['max-height']!, { slope, smooth }, grid);
  mkdirSync(join(o.out, 'res'), { recursive: true });
  // other tools read these files while we run: write beside, then rename
  const put = (name: string, data: Buffer | string) => { const f = join(o.out!, name); writeFileSync(f + '.tmp', data); renameSync(f + '.tmp', f); };
  put(`stitched-${r.side}.png`, r.png);
  put('lots.csv', r.lotsCsv);
  put('report.txt', r.report.join('\n') + '\n');
  console.log(r.report.join('\n'));
  if (o['no-carry']) return;
  const c = carry(worlds, r.layout, seaShifts(sea), r.keep, r.grid);
  for (const [name, data] of Object.entries(c.files)) put(name, data);
  put('carry-report.txt', c.report.join('\n') + '\n');
  console.log(c.report.join('\n'));
}
if (import.meta.main) main().catch(e => { console.error(e); process.exitCode = 1; }); // no top-level await: world-regions.ts imports this module back
