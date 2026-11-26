// Step 1 of the stitched-world route (docs/004 §3.2): join the heightmaps of four equal-size worlds into one 2 x 2
// heightmap PNG for Create a World, and list the source lots at their new positions. Reads world packages or
// Sims3Packs from an ignored folder; the outputs hold creator / EA terrain and stay outside git.
//
// File facts used [verified on 5 worlds, docs/004 §3.1]:
//   Sims3Pack: "TS3Pack" within the first 8 bytes, u16, u32 XML length, XML part list, then the parts
//   0x90624C1B: u32 size x / z in metres at +10 / +14
//   0x2AD195F2: u32 w, u32 h (size + 1), f32 scale, f32, u32, u16 samples row by row (row = z, column = x);
//     height in metres = sample x scale
//   0xD063545B (one per lot, versions 45 and 69): u16 version, 24 bytes, three strings (u32 count + UTF-16; the first
//     is the lot name), f32 x, y, z, f32 rotation (radians), u32 size x, u32 size z
// Not known: where the sea level is stored (docs/004 Q4), so --sea is given per world.
//
// Usage: node tools/world-stitch.ts info <world>...
//        node tools/world-stitch.ts layout --sea a,b,c,d <w1> <w2> <w3> <w4>
//        node tools/world-stitch.ts stitch --out <dir> --sea a,b,c,d [--layout i,j,k,l] [--seam 96] [--max-height 300]
//          <w1> <w2> <w3> <w4>
//        node tools/world-stitch.ts --self-check        synthetic heightmaps, no game data
// --layout lists the world index (0..3) for the quadrants (0,0), (1,0), (0,1), (1,1) as (column x, row z).
import assert from 'node:assert/strict';
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { join, basename } from 'node:path';
import { parseArgs } from 'node:util';
import { deflateSync, inflateSync, crc32 } from 'node:zlib';

const T_LAYER = 0x90624c1b, T_HEIGHT = 0x2ad195f2, T_LOT = 0xd063545b;
const PART_RE = /<PackagedFile>[\s\S]*?<Length>(\d+)<\/Length>\s*<Offset>(\d+)<\/Offset>[\s\S]*?<\/PackagedFile>/g;

// RefPack (EA QFS) decompression as used by DBPF 2.0 resources.
function refpack(src: Buffer): Buffer {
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

// Bodies of every resource of the wanted types in a DBPF 2.0 package.
function readResources(pkg: Buffer, types: number[]): { type: number; instance: bigint; body: Buffer }[] {
  if (pkg.toString('latin1', 0, 4) !== 'DBPF') throw new Error('not a DBPF package');
  const count = pkg.readUInt32LE(36);
  let p = pkg.readUInt32LE(64);
  const flags = pkg.readUInt32LE(p); p += 4;
  const cType = flags & 1 ? pkg.readUInt32LE((p += 4) - 4) : 0;
  const cGroup = flags & 2 ? pkg.readUInt32LE((p += 4) - 4) : 0;
  const cHi = flags & 4 ? pkg.readUInt32LE((p += 4) - 4) : 0;
  const out = [];
  for (let i = 0; i < count; i++) {
    const type = flags & 1 ? cType : pkg.readUInt32LE((p += 4) - 4);
    if (!(flags & 2)) p += 4; void cGroup;
    const hi = flags & 4 ? cHi : pkg.readUInt32LE((p += 4) - 4);
    const lo = pkg.readUInt32LE(p), offset = pkg.readUInt32LE(p + 4), fileSize = pkg.readUInt32LE(p + 8) & 0x7fffffff, compressed = pkg.readUInt16LE(p + 16);
    p += 20;
    if (!types.includes(type)) continue;
    const data = pkg.subarray(offset, offset + fileSize);
    if (compressed !== 0 && compressed !== 0xffff) throw new Error(`entry 0x${type.toString(16)} has compression 0x${compressed.toString(16)}`);
    out.push({ type, instance: (BigInt(hi) << 32n) | BigInt(lo), body: compressed === 0xffff ? refpack(data) : data });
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

export type Lot = { name: string; x: number; y: number; z: number; rot: number; sx: number; sz: number };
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

export type World = { name: string; size: number; h: Float32Array; lots: Lot[]; badLots: number }; // h: (size + 1)^2 metres, row = z
export function loadWorld(file: string): World {
  let buf = readFileSync(file);
  if (buf.toString('latin1', 0, 4) !== 'DBPF') buf = unpackSims3Pack(buf);
  const res = readResources(buf, [T_LAYER, T_HEIGHT, T_LOT]);
  const layer = res.find(r => r.type === T_LAYER)?.body, hm = res.find(r => r.type === T_HEIGHT)?.body;
  if (!layer || !hm) throw new Error(`${file}: no bounds or heightmap resource`);
  const size = layer.readUInt32LE(10), w = hm.readUInt32LE(0), scale = hm.readFloatLE(8);
  if (layer.readUInt32LE(14) !== size || w !== size + 1 || hm.readUInt32LE(4) !== w || hm.length !== 20 + w * w * 2) throw new Error(`${file}: not a square world with a size + 1 heightmap`);
  const h = new Float32Array(w * w);
  for (let i = 0; i < h.length; i++) h[i] = hm.readUInt16LE(20 + i * 2) * scale;
  const lots: Lot[] = []; let badLots = 0;
  for (const r of res) if (r.type === T_LOT) { try { const l = parseLot(r.body); if (l.x < 0 || l.x > size || l.z < 0 || l.z > size) throw new Error('outside'); lots.push(l); } catch { badLots++; } }
  return { name: basename(file).replace(/\.(sims3pack|world|package)$/i, ''), size, h, lots, badLots };
}

const QUADS = [[0, 0], [1, 0], [0, 1], [1, 1]]; // (column x, row z) per layout slot
// Inner seams as [slot A, slot B, axis]: A's max edge meets B's min edge on that axis.
const SEAMS: [number, number, 'x' | 'z'][] = [[0, 1, 'x'], [2, 3, 'x'], [0, 2, 'z'], [1, 3, 'z']];
export const permutations = (n: number[]): number[][] => n.length <= 1 ? [n] : n.flatMap((v, i) => permutations([...n.slice(0, i), ...n.slice(i + 1)]).map(p => [v, ...p]));

function edge(w: World, shift: number, axis: 'x' | 'z', max: boolean): Float32Array {
  const n = w.size + 1, e = new Float32Array(n), k = max ? w.size : 0;
  for (let i = 0; i < n; i++) e[i] = (axis === 'x' ? w.h[i * n + k] : w.h[k * n + i]) + shift;
  return e;
}
export type SeamStat = { seam: string; mean: number; p95: number; max: number };
export function seamStats(worlds: World[], shifts: number[], layout: number[]): { score: number; seams: SeamStat[] } {
  const seams = SEAMS.map(([a, b, axis]) => {
    const ea = edge(worlds[layout[a]], shifts[layout[a]], axis, true), eb = edge(worlds[layout[b]], shifts[layout[b]], axis, false);
    const d = Float32Array.from(ea, (v, i) => Math.abs(v - eb[i])).sort();
    return { seam: `${worlds[layout[a]].name} ${axis}Max | ${worlds[layout[b]].name} ${axis}0`, mean: d.reduce((s, v) => s + v, 0) / d.length, p95: d[Math.floor(d.length * 0.95)], max: d[d.length - 1] };
  });
  return { score: seams.reduce((s, v) => s + v.mean, 0) / seams.length, seams };
}
export function rankLayouts(worlds: World[], shifts: number[]) {
  return permutations([0, 1, 2, 3]).map(layout => ({ layout, ...seamStats(worlds, shifts, layout) })).sort((a, b) => a.score - b.score);
}

// Vertical shift per world so every sea level lands on the highest one (no height goes below zero).
export const seaShifts = (sea: number[]) => sea.map(s => Math.max(...sea) - s);

// Stitched heights, (2 x size + 1)^2 metres. Each quadrant keeps its own seam samples while blending ("wide" grid of
// 2 x (size + 1) per side); both copies of a seam sample end on their mean, then the copies collapse into one.
export function stitchHeights(worlds: World[], shifts: number[], layout: number[], band: number): { h: Float32Array; n: number; steepest: number } {
  const S = worlds[0].size, q = S + 1, W = 2 * q, wide = new Float32Array(W * W);
  band = Math.min(band, S);
  QUADS.forEach(([c, r], slot) => {
    const w = worlds[layout[slot]], sh = shifts[layout[slot]];
    for (let z = 0; z < q; z++) for (let x = 0; x < q; x++) wide[(r * q + z) * W + c * q + x] = w.h[z * q + x] + sh;
  });
  const fall = (d: number) => { const t = d / band; return 1 - t * t * (3 - 2 * t); }; // 1 at the seam, 0 at the band edge
  const blend = (at: (line: number, pos: number) => number) => {
    for (let line = 0; line < W; line++) {
      const a = wide[at(line, q - 1)], b = wide[at(line, q)], m = (a + b) / 2;
      for (let d = 0; d < band; d++) { wide[at(line, q - 1 - d)] += (m - a) * fall(d); wide[at(line, q + d)] += (m - b) * fall(d); }
    }
  };
  blend((z, x) => z * W + x); // x seam: the two middle columns, every row
  blend((x, z) => z * W + x); // z seam: the two middle rows, every column
  const n = 2 * S + 1, h = new Float32Array(n * n), src = (i: number) => (i <= S ? i : i + 1);
  for (let z = 0; z < n; z++) for (let x = 0; x < n; x++) h[z * n + x] = wide[src(z) * W + src(x)];
  let steepest = 0; // largest height step between neighbours inside the bands, metres per metre
  for (let z = 0; z < n; z++) for (let x = Math.max(1, S - band); x <= Math.min(n - 1, S + band); x++) steepest = Math.max(steepest, Math.abs(h[z * n + x] - h[z * n + x - 1]), Math.abs(h[x * n + z] - h[(x - 1) * n + z]));
  return { h, n, steepest };
}

// 16-bit grey PNG (filter 0 on every row).
export function png16(px: Uint16Array, w: number, h: number): Buffer {
  const raw = Buffer.alloc(h * (1 + w * 2));
  for (let y = 0; y < h; y++) for (let x = 0, o = y * (1 + w * 2) + 1; x < w; x++, o += 2) raw.writeUInt16BE(px[y * w + x], o);
  const chunk = (type: string, data: Buffer) => { const b = Buffer.alloc(12 + data.length); b.writeUInt32BE(data.length, 0); b.write(type, 4, 'latin1'); data.copy(b, 8); b.writeUInt32BE(crc32(b.subarray(4, 8 + data.length)), 8 + data.length); return b; };
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4); ihdr[8] = 16; // colour type 0, no interlace
  return Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), chunk('IHDR', ihdr), chunk('IDAT', deflateSync(raw, { level: 6 })), chunk('IEND', Buffer.alloc(0))]);
}

// Smallest distance from a lot's rectangle to the lines x = S or z = S. The record does not say whether the position
// is a corner or the centre, so both readings are tried and the nearer one counts.
export function lotSeamDistance(l: Lot, S: number): number {
  const c = Math.cos(l.rot), s = Math.sin(l.rot); let best = Infinity;
  for (const [ox, oz] of [[0, 0], [-l.sx / 2, -l.sz / 2]]) for (const [u, v] of [[0, 0], [l.sx, 0], [0, l.sz], [l.sx, l.sz]]) {
    const dx = ox + u, dz = oz + v, x = l.x + dx * c + dz * s, z = l.z - dx * s + dz * c;
    best = Math.min(best, Math.abs(x - S), Math.abs(z - S));
  }
  return best;
}

export function stitch(worlds: World[], sea: number[], layout: number[] | undefined, band: number, maxHeight: number) {
  if (worlds.length !== 4 || sea.length !== 4) throw new Error('need four worlds and four sea levels');
  const S = worlds[0].size;
  if (worlds.some(w => w.size !== S)) throw new Error(`world sizes differ: ${worlds.map(w => w.size).join(', ')}`);
  const shifts = seaShifts(sea), ranked = rankLayouts(worlds, shifts);
  layout ??= ranked[0].layout;
  if ([...layout].sort().join() !== '0,1,2,3') throw new Error('--layout needs each of 0,1,2,3 once');
  const { h, n, steepest } = stitchHeights(worlds, shifts, layout, band);
  const side = 2 * S, px = new Uint16Array(side * side); let clamped = 0, top = 0; // the PNG drops the last row and column
  for (let z = 0; z < side; z++) for (let x = 0; x < side; x++) {
    const v = h[z * n + x]; if (v > top) top = v; if (v > maxHeight) clamped++;
    px[z * side + x] = Math.round(Math.min(Math.max(v, 0), maxHeight) / maxHeight * 65535);
  }
  const rows = ['world,quadrant,name,x,y,z,rotation,size_x,size_z,status'];
  const counts = { keep: 0, seam: 0, high: 0 };
  QUADS.forEach(([c, r], slot) => {
    const w = worlds[layout![slot]], sh = shifts[layout![slot]];
    for (const l of w.lots) {
      const moved = { ...l, x: l.x + c * S, z: l.z + r * S, y: l.y + sh };
      const status = lotSeamDistance(moved, S) < band || Math.min(Math.abs(moved.x - S), Math.abs(moved.z - S)) < band ? 'drop-seam' : moved.y > maxHeight ? 'drop-high' : 'keep';
      counts[status === 'keep' ? 'keep' : status === 'drop-seam' ? 'seam' : 'high']++;
      rows.push([w.name, `${c}-${r}`, l.name, moved.x.toFixed(2), moved.y.toFixed(2), moved.z.toFixed(2), l.rot.toFixed(4), l.sx, l.sz, status].map(v => `"${String(v).replace(/"/g, '""')}"`).join(','));
    }
  });
  const stats = seamStats(worlds, shifts, layout);
  const report = [
    `size ${side} m (four ${S} m worlds), seam band ${band} m each side, max height ${maxHeight} m, sea level ${Math.max(...sea)} m`,
    `layout (0,0) ${worlds[layout[0]].name} | (1,0) ${worlds[layout[1]].name} | (0,1) ${worlds[layout[2]].name} | (1,1) ${worlds[layout[3]].name}`,
    ...worlds.map((w, i) => `  ${w.name}: sea ${sea[i]} m, shift +${shifts[i].toFixed(2)} m, lots ${w.lots.length}${w.badLots ? ` (${w.badLots} records not read)` : ''}`),
    `seam mismatch before blending, mean ${stats.score.toFixed(2)} m:`,
    ...stats.seams.map(s => `  ${s.seam}: mean ${s.mean.toFixed(2)} p95 ${s.p95.toFixed(2)} max ${s.max.toFixed(2)} m`),
    `steepest step inside the bands after blending: ${steepest.toFixed(2)} m per m`,
    `highest point ${top.toFixed(1)} m; samples clamped at ${maxHeight} m: ${clamped} (${(100 * clamped / px.length).toFixed(2)}%)`,
    `lots: keep ${counts.keep}, dropped near a seam ${counts.seam}, dropped above max height ${counts.high}`,
    `layouts ranked (mean seam mismatch, m): ${ranked.slice(0, 5).map(r => `${r.layout.join('')}=${r.score.toFixed(2)}`).join(' ')} ... worst ${ranked[23].score.toFixed(2)}`,
  ];
  return { png: png16(px, side, side), px, side, lotsCsv: rows.join('\n') + '\n', report, layout, counts };
}

function info(w: World): string {
  const s = Float32Array.from(w.h).sort(), pc = (p: number) => s[Math.floor((s.length - 1) * p)].toFixed(2), ys = w.lots.map(l => l.y).sort((a, b) => a - b);
  return `${w.name}: ${w.size} m, heights min ${pc(0)} p10 ${pc(0.1)} p25 ${pc(0.25)} median ${pc(0.5)} max ${pc(1)} m; lots ${w.lots.length}${w.badLots ? ` (+${w.badLots} unread)` : ''}, lowest lot heights ${ys.slice(0, 6).map(v => v.toFixed(2)).join(' ')}`;
}

function synth(size: number, f: (x: number, z: number) => number, lots: Lot[] = []): World {
  const n = size + 1, h = new Float32Array(n * n);
  for (let z = 0; z < n; z++) for (let x = 0; x < n; x++) h[z * n + x] = f(x, z);
  return { name: 'w', size, h, lots, badLots: 0 };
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
  tail.writeUInt32LE(65, 16); assert.throws(() => parseLot(Buffer.concat([Buffer.alloc(26), str(''), str(''), str(''), tail])), /not as decoded/);

  assert.equal(permutations([0, 1, 2, 3]).length, 24);
  assert.deepEqual(seaShifts([5, 20, 0, 20]), [15, 0, 20, 0]);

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
  assert.ok(rows.includes('"w","1-1","near","30.00","30.00","30.00","0.0000","2","2","drop-high"'), rows.join('|'));
  assert.ok(rows.includes('"w","0-0","L0","2.00","0.00","2.00","0.0000","2","2","keep"'));
  assert.equal(lotSeamDistance({ name: '', x: 10, y: 0, z: 3, rot: 0, sx: 4, sz: 2 }, S), 2);
  assert.throws(() => stitch([...flat.slice(0, 3), synth(8, () => 0)], [0, 0, 0, 0], undefined, 4, 25), /sizes differ/);
  assert.throws(() => stitch(flat, [0, 0, 0, 0], [0, 0, 1, 2], 4, 25), /each of 0,1,2,3/);
  console.log('world-stitch self-check OK');
}

function main() {
  const { values: o, positionals: [cmd, ...files] } = parseArgs({ allowPositionals: true, options: {
    'self-check': { type: 'boolean' }, out: { type: 'string' }, sea: { type: 'string' }, layout: { type: 'string' },
    seam: { type: 'string', default: '96' }, 'max-height': { type: 'string', default: '300' } } });
  if (o['self-check']) return selfCheck();
  const nums = (s: string | undefined, what: string) => { const a = (s ?? '').split(',').map(Number); if (a.length !== 4 || a.some(v => !Number.isFinite(v))) throw new Error(`${what} needs four numbers`); return a; };
  if (cmd === 'info') return files.forEach(f => console.log(info(loadWorld(f))));
  if (cmd !== 'layout' && cmd !== 'stitch') throw new Error('usage: info | layout | stitch | --self-check (see the file header)');
  if (files.length !== 4) throw new Error('need four world files');
  const worlds = files.map(loadWorld), sea = nums(o.sea, '--sea');
  if (cmd === 'layout') {
    for (const r of rankLayouts(worlds, seaShifts(sea)).slice(0, 3)) console.log(`${r.layout.join(',')} mean ${r.score.toFixed(2)} m: ${r.seams.map(s => `${s.seam} ${s.mean.toFixed(1)}`).join('; ')}`);
    return;
  }
  if (!o.out) throw new Error('stitch needs --out <dir>');
  const r = stitch(worlds, sea, o.layout ? nums(o.layout, '--layout') : undefined, +o.seam!, +o['max-height']!);
  mkdirSync(o.out, { recursive: true });
  writeFileSync(join(o.out, `stitched-${r.side}.png`), r.png);
  writeFileSync(join(o.out, 'lots.csv'), r.lotsCsv);
  writeFileSync(join(o.out, 'report.txt'), r.report.join('\n') + '\n');
  console.log(r.report.join('\n'));
}
main();
