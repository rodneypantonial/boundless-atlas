// Package P0 (docs/008 §4): an empty test world of a given square size from a lot-free template world.
// Flat terrain, origin (0, 0), WTXT size fields set to the world size, no lots, routing graph R with no waypoints.
// The output carries the template's EA / creator data (paint textures, road resource) and stays outside git.
//
// Built on the sims3-modernization generator (tools/world-gen.ts, tools/rtdata-decode.ts, tools/dbpf.ts): field
// positions and what each resource is are documented there (its docs/320 §1.2). That checkout is found through
// S3M_ROOT, default ../sims-3-modernization next to this repo.
//
// What it writes:
//   0x90624C1B / 0x06CE4804 (when present): size fields = --size
//   0x2AD195F2 heightmap: (size + 1)^2 samples, all the same value (the template's --height-pct percentile sample)
//   0x05CD4BB3 R: size / 32 chunks per side, every chunk empty (docs/008 "no waypoints above chunk 16,383" holds)
//   0x044735DD cell list
//   0x06DC847E instance 1 (4 m grid): removed. CAW source worlds carry it with a payload its u32 plane points into
//     (count at +12, not decoded); the shipped Sunset Valley has no such resource, so none is the known-good form
//     --uniform-grid writes it instead, all uniform: header (1, size, size, 0 block bytes), one 0x80000000 entry and one 0 byte
//     per 4 m cell (layout: docs/018 §4; CAW writes the same for an unpainted world). With it the game loads the id grids
//     and does not run the blend-layer pass 0xC2C0D0, which reads a null terrain cell in a grown world (docs/017 §2)
//     [inferred until one load job passes]
//   0x9063660D WTXT: size fields only (paint data not grown)
//   0x033B2B66 / 0xAE39399F per-256 m cells: template cells kept, new cells cloned from the smallest one
// What it leaves: paint maps 0x3D8632D0 / 0x05DA8AF6 at template size (EA format, so only the first 65,536 tiles
// can be named, docs/008 B2), the road resource and every other resource byte for byte.
// --thin: the fallback world when an empty one cannot be loaded (docs/010): the template keeps its lots, its terrain and its
//   waypoints in the origin quadrant; the grown area is flat and empty. Rules checked: sizes, origin, waypoints only in
//   chunks up to index 16,383. No lot footprint may cross a 2048 m region seam (G-663, the split's lotRegion rule).
// --grow-paint: the paint data grows with the world (without it the output is what this tool always wrote):
//   0x9063660D gets one cell record per new 256 m cell (docs/017 §2.4), so the game's terrain cell table has no null entry;
//   0x3D8632D0 / 0x05DA8AF6 are re-written at the world size, template tiles in the origin corner, the new cells' layer
//   painted on every other tile as CAW does. Above 65,536 tiles (4096 m) that is paint format version 4 (docs/026 §3.1),
//   which the game reads only with atlas.asi [World8192] PaintIndex=1; up to 65,536 tiles it stays EA's version 3.
//   Reads paint headers of version 11 (EA worlds) and 12 (CAW worlds).
// --strip: the routing test world of docs/010 J3 = --thin --uniform-grid --grow-paint, checked with the strip rules: a lot
//   and waypoints above chunk 16,383 (the 14-bit portal reference, atlas.asi [World8192] Routing=1), none in chunk 65,535.
//   A lot counts by its rotated footprint box (lotBox), not its corner (G-663).
//   The template must already have a lot past z = 2048 m, so a 4096 m CAW world grown to 8192 m.
// --strip-lots: removes every resource whose instance is the id of a lot record (0xD063545B) first.
// Refuses: a template with lot records (without --strip-lots), a template whose origin is not (0, 0), sizes over 8192 m
// (R chunk index is 16-bit on the file side) or not a multiple of 256 m.
//
// Usage: node tools/world-empty.ts build <template.world> <out.world> --size 2048|4096|8192 [--height-pct 75] [--strip-lots] [--thin] [--uniform-grid] [--grow-paint] [--strip]
//          [--keep height,r,grid4]   bisect aid: leave those template parts as they are (same size only; rules not checked)
//        node tools/world-empty.ts check <file.world> --size N [--thin] [--grow-paint] [--strip]     exit 1 when a P0 world rule fails
//        node tools/world-empty.ts --self-check                     synthetic template, no game data
import assert from 'node:assert/strict';
import { readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { parseArgs } from 'node:util';
import { checkWtxt, growBlend, growWtxt, parseBlend, parseLot, tagWide, writeBlend, type Lot } from './world-stitch.ts';
import { GRID_M, lotBox, lotRegion } from './world-regions.ts';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const load = (f: string) => import(pathToFileURL(join(S3M, 'tools', f)).href);
const wg = await load('world-gen.ts'), rt = await load('rtdata-decode.ts'), dbpf = await load('dbpf.ts');
const T = wg.T as Record<string, number>;
const LOT = 0xd063545b, CELL = 256, CHUNK = 32, MAX_SIZE = 8192;

// keep (bisect aid for a load failure, same size as the template only): template parts left as they are, of height, r, grid4
export function build(pkg: Buffer, to: number, heightPct = 75, keep: string[] = [], stripLots = false, thin = false, uniformGrid = false, growPaint = false): { out: Buffer; log: string[] } {
  const world = wg.readWorld(pkg), log: string[] = [];
  const need = (type: number) => { const r = world.get(type); if (!r) throw new Error(`template has no 0x${type.toString(16).toUpperCase()} instance 1`); return r; };
  const set = (r: any, data: Buffer) => { r.data = data; delete r.memSize; delete r.raw; };
  // a lot's resources all carry the lot id as their instance (Sunset Valley: 5,160 of 6,766 resources, 92 lots)
  const lotIds = new Set(world.res.filter((r: any) => r.type === LOT).map((r: any) => r.instance));
  if (lotIds.size && !stripLots && !thin) throw new Error(`template has ${lotIds.size} lot records (0xD063545B): use a lot-free template or --strip-lots`);
  if (lotIds.size && stripLots) { const n = world.res.length; world.res = world.res.filter((r: any) => !lotIds.has(r.instance)); log.push(`${lotIds.size} lots stripped: ${n - world.res.length} resources with a lot id as instance removed`); }
  const layer = need(T.layer), lb = Buffer.from(world.body(layer)), from = wg.worldSize(lb);
  if (lb.readFloatLE(2) !== 0 || lb.readFloatLE(6) !== 0) throw new Error(`template origin ${lb.readFloatLE(2)}, ${lb.readFloatLE(6)}: must be (0, 0) (physics tree, docs/006 row 2)`);
  if (to % CELL || to < from || to > MAX_SIZE) throw new Error(`--size ${to}: must be a multiple of ${CELL}, >= the template's ${from} and <= ${MAX_SIZE}`);
  if (keep.length && (to !== from || keep.some(k => !['height', 'r', 'grid4'].includes(k)))) throw new Error('--keep takes height, r, grid4 and needs --size = the template size');
  lb.writeUInt32LE(to, 10); lb.writeUInt32LE(to, 14); set(layer, lb);
  const desc = world.get(T.desc);
  if (desc) { const b = Buffer.from(world.body(desc)); b.writeUInt32LE(to, 28); b.writeUInt32LE(to, 32); set(desc, b); }

  // flat heightmap at one template sample
  const hm = need(T.height), hb = world.body(hm) as Buffer, w = hb.readUInt32LE(0), n = to + 1;
  if (w !== from + 1 || hb.length !== 20 + w * w * 2) throw new Error(`heightmap ${w} wide (${hb.length} bytes) does not match a ${from} m world`);
  const all = new Uint16Array(w * w); for (let i = 0; i < all.length; i++) all[i] = hb.readUInt16LE(20 + i * 2);
  const flat = all.sort()[Math.min(all.length - 1, Math.floor(all.length * heightPct / 100))];
  const out = Buffer.alloc(20 + n * n * 2); hb.copy(out, 0, 0, 20); out.writeUInt32LE(n, 0); out.writeUInt32LE(n, 4);
  new Uint16Array(out.buffer, out.byteOffset + 20, n * n).fill(flat); // 20 is even and Buffer.alloc is aligned; little-endian hosts only
  if (thin) { set(hm, wg.growHeightmap(hb, from, to, 'median')); log.push(`heightmap ${n} x ${n}: template in the origin quadrant, flat at its median elsewhere`); }
  else if (keep.includes('height')) log.push('heightmap kept'); else { set(hm, out); log.push(`heightmap ${n} x ${n}, flat at sample ${flat} (${(flat * hb.readFloatLE(8)).toFixed(1)} m, template p${heightPct})`); }

  const r = need(T.R), version = rt.parse(world.body(r)).version, c = to / CHUNK;
  const im = rt.memoryImage({ version, w: c, h: c, chunks: Array.from({ length: c * c }, () => []) }, version), rh = Buffer.alloc(12);
  rh.writeUInt32LE(version, 0); rh.writeUInt32LE(c, 4); rh.writeUInt32LE(c, 8);
  if (thin) { const g = wg.growR(world.body(r), to); set(r, g.data); log.push(`R ${c} x ${c} chunks, template waypoints kept in the origin quadrant`); }
  else if (keep.includes('r')) log.push('R kept'); else { set(r, Buffer.concat([rh, im.offsets, im.raw])); log.push(`R ${c} x ${c} chunks, 0 waypoints`); }

  const cl = need(T.cells); set(cl, wg.growCellList(world.body(cl), to));
  const g4 = world.get(T.grid4);
  if (g4 && keep.includes('grid4')) log.push('0x06DC847E instance 1 kept'); else if (g4) { world.res.splice(world.res.indexOf(g4), 1); log.push('0x06DC847E instance 1 removed'); }
  if (uniformGrid) {
    if (keep.includes('grid4')) throw new Error('--uniform-grid and --keep grid4 exclude each other');
    const cells = (to / 4) ** 2, g = Buffer.alloc(16 + cells * 5); // entries, then one uniform byte per cell (0 = first id); no blocks
    g.writeUInt32LE(1, 0); g.writeUInt32LE(to, 4); g.writeUInt32LE(to, 8);
    for (let i = 0; i < cells; i++) g.writeUInt32LE(0x80000000, 16 + i * 4);
    world.res.push({ type: T.grid4, group: 0, instance: 1n, data: g }); log.push(`0x06DC847E instance 1 written: ${to / 4} x ${to / 4} cells, all uniform`);
  }
  const wt = need(T.wtxt), wb = Buffer.from(world.body(wt)); wb.writeUInt32LE(to, 6); wb.writeUInt32LE(to, 10);
  if (!growPaint) set(wt, wb);
  else {
    const g = growWtxt(world.body(wt), to); set(wt, g.data); log.push(`0x9063660D +${g.added} cell records with layer ${g.id}: ${(to / CELL) ** 2} cells`);
    for (const type of [T.blend, T.blend0]) {
      const r = world.get(type); if (!r) continue;
      const m = parseBlend(world.body(r), type), n = new Map<number, number>();
      for (const t of m.layers[g.id]?.values() ?? []) if (typeof t === 'number') n.set(t, (n.get(t) ?? 0) + 1);
      const fill = type === T.blend ? { layer: g.id, value: [...n].sort((a, b) => b[1] - a[1])[0]?.[0] ?? 255 } : undefined; // the mask keeps "no tile = empty"
      const data = writeBlend(growBlend(m, to, fill), type); set(r, data);
      log.push(`0x${type.toString(16).toUpperCase().padStart(8, '0')} ${m.w} -> ${to} m, ${(to / 16) ** 2} tiles, format version ${data[1]}${fill ? `, layer ${fill.layer} filled with ${fill.value}` : ''}`);
    }
  }
  for (const type of [T.cellA, T.cellB]) { const add = wg.cloneCells(world, type, from, to); world.res.push(...add); if (add.length) log.push(`0x${type.toString(16).toUpperCase()} +${add.length} cloned cells`); }
  return { out: dbpf.writePackage(world.res), log };
}

// The P0 world rules (docs/008 §1 "World file rules", docs/006 §1): failed rules as text, empty = pass.
// thin: lots, hills and waypoints are allowed, but only in chunks the 14-bit planner field can name (index <= 16,383, docs/008 §0).
// paint: the rules of --grow-paint. strip: thin + paint, and the routing test needs a lot and waypoints above chunk 16,383.
export function check(pkg: Buffer, size: number, thin = false, o: { paint?: boolean; strip?: boolean } = {}): string[] {
  if (o.strip) thin = true;
  const w = wg.readWorld(pkg), bad: string[] = [], b = (type: number) => { const r = w.get(type); return r && (w.body(r) as Buffer); };
  const layer = b(T.layer), hm = b(T.height), r = b(T.R), wt = b(T.wtxt);
  if (!layer || !hm || !r || !wt) return ['layer, heightmap, R or WTXT missing'];
  if (layer.readFloatLE(2) !== 0 || layer.readFloatLE(6) !== 0) bad.push(`origin ${layer.readFloatLE(2)}, ${layer.readFloatLE(6)} is not (0, 0)`);
  if (layer.readUInt32LE(10) !== size || layer.readUInt32LE(14) !== size) bad.push(`layer size ${layer.readUInt32LE(10)} x ${layer.readUInt32LE(14)}, want ${size}`);
  if (wt.readUInt32LE(6) !== size || wt.readUInt32LE(10) !== size) bad.push(`WTXT size ${wt.readUInt32LE(6)} x ${wt.readUInt32LE(10)}, want ${size}`);
  if (hm.readUInt32LE(0) !== size + 1 || hm.readUInt32LE(4) !== size + 1 || hm.length !== 20 + (size + 1) ** 2 * 2) bad.push(`heightmap ${hm.readUInt32LE(0)} x ${hm.readUInt32LE(4)}, want ${size + 1}`);
  else if (!thin) { const first = hm.readUInt16LE(20); for (let i = 20; i < hm.length; i += 2) if (hm.readUInt16LE(i) !== first) { bad.push(`heightmap not flat at sample ${(i - 20) / 2}`); break; } }
  const d = rt.parse(r), wps = d.chunks.reduce((s: number, c: unknown[]) => s + c.length, 0);
  if (d.w !== size / CHUNK || d.h !== size / CHUNK) bad.push(`R ${d.w} x ${d.h} chunks, want ${size / CHUNK}`);
  const top = d.chunks.reduce((m: number, c: unknown[], i: number) => (c.length ? i : m), -1);
  if (o.strip) {
    if (top <= 16383) bad.push(`R has no waypoint above chunk 16,383 (top ${top})`);
    if (d.chunks[65535]?.length) bad.push('R has waypoints in chunk 65,535 (the 0xFFFF marker)');
  } else if (thin ? top > 16383 : wps) bad.push(thin ? `R has waypoints in chunk ${top}, above 16,383` : `R has ${wps} waypoints, want 0`);
  const lots = w.res.filter((x: any) => x.type === LOT).length;
  if (lots && !thin) bad.push(`${lots} lot records`);
  if (thin) bad.push(...lotRules(w.res.filter((x: any) => x.type === LOT).flatMap((x: any) => { try { return [parseLot(w.body(x))]; } catch { return []; } }), d.w, !!o.strip));
  if (o.paint || o.strip) {
    try { bad.push(...checkWtxt(wt)); } catch (e) { bad.push((e as Error).message); }
    const bm = b(T.blend), T2 = size / 16;
    if (!bm) bad.push('no paint map 0x3D8632D0');
    else try {
      const m = parseBlend(bm, T.blend), wide = tagWide(bm.readUInt32LE(0)), idx = m.layers.flatMap(l => [...l.keys()]);
      if (m.w !== size || m.h !== size) bad.push(`paint map ${m.w} x ${m.h}, want ${size}`);
      else if (wide !== T2 * T2 > 65536) bad.push(`paint map version ${bm[1]} for ${T2 * T2} tiles`);
      else for (const [qx, qz] of [[0, 0], [1, 0], [0, 1], [1, 1]]) if (!idx.some(i => (i % T2 >= T2 / 2 ? 1 : 0) === qx && (i >= T2 * T2 / 2 ? 1 : 0) === qz)) bad.push(`paint map has no tile in quarter ${qx}, ${qz}`);
    } catch (e) { bad.push(`paint map: ${(e as Error).message}`); }
  }
  return bad;
}

// Pond records (type 0x707CA200, instance = pond index; layout read from the loader 0xB63340 [inferred offsets]): u16
// version, f32 water height, s32 rect x0 z0 x1 z1 (world metres), from version 5 f32 seed x z. The surface writer
// 0xB60970 stores x and z as floor(v + 0.5) * 4 in a signed short [verified], so past 8191.5 m a vertex wraps (G-656).
// A whole-loaded world gets one warning per such pond and is not refused (Rodney 2026-11-27: edge ponds allowed; in
// window mode rebase keeps them in range).
export const T_POND = 0x707ca200;
export function pondWarnings(pkg: Buffer): string[] {
  const w = wg.readWorld(pkg), out: string[] = [];
  for (const r of w.res.filter((x: any) => x.type === T_POND)) {
    const b = w.body(r) as Buffer; if (b.length < 0x16) { out.push(`pond ${r.instance}: record of ${b.length} bytes not read`); continue; }
    const v = b.readUInt16LE(0), rect = [6, 10, 14, 18].map(o => b.readInt32LE(o)), seed = v >= 5 && b.length >= 0x1e ? [b.readFloatLE(0x16), b.readFloatLE(0x1a)] : [];
    const top = Math.max(...rect, ...seed);
    if (top > 8191.5) out.push(`pond outside short range: pond ${r.instance} rect (${rect[0]}, ${rect[1]})..(${rect[2]}, ${rect[3]}) reaches ${top} m, past 8191.5 m its surface vertices wrap (G-656)`);
  }
  return out;
}

// Sea (record 0xB074ACE6: only the sea level; EA lays the tiles out from the world bounds at every load [verified
// 0xC0BB60]): 256 m main tiles up to the world size and 4 horizon tiles 4000 m past each edge, same surface writer as
// ponds. One warning for a whole-loaded world whose main tiles (size >= 8191.5 m) or horizon tiles (size + 4000 m)
// pass 8191.5 m (G-681); not refused.
export const T_SEA = 0xb074ace6;
export function seaWarnings(pkg: Buffer): string[] {
  const w = wg.readWorld(pkg); if (!w.res.some((x: any) => x.type === T_SEA)) return [];
  const layer = w.get(T.layer), b = layer && (w.body(layer) as Buffer); if (!b) return [];
  const size = Math.max(b.readUInt32LE(10), b.readUInt32LE(14)), top = size + 4000;
  return top >= 8191.5 ? [`sea outside short range: world ${size} m, ${size >= 8191.5 ? 'main tiles reach ' + size + ' m and ' : ''}horizon tiles reach ${top} m (4000 m past the edge), past 8191.5 m their surface vertices wrap (G-681)`] : [];
}

// G-663 (docs/058 §1 row 27): lots by their rotated footprint box (lotBox), not by the corner they grow from. A lot counts
// as above chunk 16,383 when the highest routing chunk its footprint touches is (strip rule), and no lot may cross a
// region seam (GRID_M, the split's lotRegion rule). Unreadable lot records are skipped, as before.
export function lotRules(lots: Lot[], chunksW: number, strip: boolean, grid = GRID_M): string[] {
  const bad: string[] = [], E = 1e-3;
  let high = 0;
  for (const l of lots) {
    const [, x1, , z1] = lotBox(l);
    if (Math.floor((z1 - E) / CHUNK) * chunksW + Math.floor((x1 - E) / CHUNK) > 16383) high++;
    try { lotRegion(l, grid); } catch (e) { bad.push(`${(e as Error).message} (region seam at ${grid} m)`); }
  }
  if (strip && !high) bad.push('no lot above chunk 16,383');
  return bad;
}

function selfCheck() {
  const S = 512, res: any[] = [], add = (type: number, data: Buffer, instance = 1n) => res.push({ type, group: 0, instance, data });
  const layer = Buffer.alloc(39); layer.writeUInt16LE(14, 0); layer.writeUInt32LE(S, 10); layer.writeUInt32LE(S, 14); add(T.layer, layer);
  const hm = Buffer.alloc(20 + 513 * 513 * 2); hm.writeUInt32LE(513, 0); hm.writeUInt32LE(513, 4); hm.writeFloatLE(0.01, 8);
  for (let i = 0; i < 513 * 513; i++) hm.writeUInt16LE(i % 4 >= 2 ? 2000 : 100, 20 + i * 2); // p75 = 2000, first at index 2
  add(T.height, hm);
  // R 16 x 16 chunks, one waypoint in chunk 0 (count, 4 header bytes, no refs): must be gone in the output
  const chunk0 = Buffer.from([1, 0, 4, 0, 0, 0x42, 0x28, 10, 20]), empty = Buffer.from([0, 0]), off = Buffer.alloc(256 * 4);
  for (let i = 1; i < 256; i++) off.writeUInt32LE(chunk0.length + (i - 1) * 2, i * 4);
  const rh = Buffer.alloc(12); rh.writeUInt32LE(2, 0); rh.writeUInt32LE(16, 4); rh.writeUInt32LE(16, 8);
  add(T.R, Buffer.concat([rh, off, chunk0, ...Array.from({ length: 255 }, () => empty)]));
  const cl = Buffer.alloc(12 + 4 * 8 + 8); cl.writeUInt32LE(2, 0); cl.writeUInt32LE(4, 8); add(T.cells, cl);
  const n4 = 128 * 128, g4 = Buffer.alloc(16 + n4 * 5); g4.writeUInt32LE(1, 0); g4.writeUInt32LE(S, 4); g4.writeUInt32LE(S, 8);
  add(T.grid4, g4);
  const wt = Buffer.alloc(64); wt.writeUInt16LE(12, 0); wt.writeUInt32LE(S, 6); wt.writeUInt32LE(S, 10); add(T.wtxt, wt);
  add(0x12345678, Buffer.from('untouched'), 7n);
  const tpl = dbpf.writePackage(res);
  assert.equal(rt.parse(wg.readWorld(tpl).body(wg.readWorld(tpl).get(T.R))).chunks[0].length, 1, 'synthetic template has a waypoint');
  assert.ok(check(tpl, S).some(l => /waypoints/.test(l)) && check(tpl, S).some(l => /not flat/.test(l)), 'check flags the template');

  for (const to of [512, 1024]) {
    const { out } = build(tpl, to), w = wg.readWorld(out), body = (t: number, i = 1n) => w.body(w.get(t, i)) as Buffer;
    assert.deepEqual(check(out, to), [], `built ${to} passes the rules`);
    assert.equal(body(T.height).readUInt16LE(20 + 2 * (to + 1) * (to + 1) - 2), 2000, 'last sample is the flat value');
    assert.equal(body(T.height).readFloatLE(8), Math.fround(0.01), 'heightmap header kept');
    assert.equal(body(T.cells).readUInt32LE(8), (to / 256) ** 2);
    assert.equal(w.get(T.grid4), undefined, '4 m grid removed');
    assert.equal(body(0x12345678, 7n).toString(), 'untouched');
    assert.ok(check(out, to * 2).length >= 3, 'check fails on the wrong size');
  }
  assert.equal(rt.parse(wg.readWorld(build(tpl, 512, 75, ['r', 'height', 'grid4']).out).body(wg.readWorld(build(tpl, 512, 75, ['r']).out).get(T.R))).chunks[0].length, 1, 'keep r');
  assert.throws(() => build(tpl, 1024, 75, ['r']), /--keep/);
  assert.throws(() => build(tpl, 768 + 1), /multiple/); assert.throws(() => build(tpl, 256), />= the template/); assert.throws(() => build(tpl, 16384), /<= 8192/);
  const moved = Buffer.from(layer); moved.writeFloatLE(-64, 2);
  assert.throws(() => build(dbpf.writePackage([{ type: T.layer, group: 0, instance: 1n, data: moved }, ...res.slice(1)]), 512), /origin/);
  const withLot = dbpf.writePackage([...res, { type: LOT, group: 0, instance: 5n, data: Buffer.alloc(8) }, { type: 0x77, group: 3, instance: 5n, data: Buffer.alloc(4) }, { type: 0x77, group: 3, instance: 6n, data: Buffer.alloc(4) }]);
  assert.throws(() => build(withLot, 512), /lot records/);
  { const t = build(withLot, 1024, 75, [], false, true).out, tw = wg.readWorld(t);
    assert.deepEqual(check(t, 1024, true), [], 'thin world passes the thin rules'); assert.ok(check(t, 1024).length >= 3, 'and fails the empty-world rules');
    assert.equal(tw.res.filter((r: any) => r.type === LOT).length, 1, 'thin keeps the lot');
    assert.equal(rt.parse(tw.body(tw.get(T.R))).chunks[0].length, 1, 'thin keeps the template waypoint');
    assert.equal((tw.body(tw.get(T.height)) as Buffer).readUInt16LE(20 + 2 * 2), 2000, 'thin keeps template heights'); }
  { const u = wg.readWorld(build(tpl, 1024, 75, [], false, false, true).out), g = u.body(u.get(T.grid4)) as Buffer;
    assert.equal(g.length, 16 + 256 * 256 * 5); assert.deepEqual([g.readUInt32LE(0), g.readUInt32LE(4), g.readUInt32LE(8), g.readUInt32LE(12)], [1, 1024, 1024, 0]);
    assert.equal(g.readUInt32LE(16 + (256 * 256 - 1) * 4), 0x80000000); assert.equal(g[g.length - 1], 0);
    assert.equal(u.res.filter((r: any) => r.type === T.grid4 && r.instance === 1n).length, 1, 'one uniform grid, the template one replaced');
    assert.throws(() => build(tpl, 512, 75, ['grid4'], false, false, true), /exclude/); }
  { // --grow-paint: version 12 paint header with one cell record, paint map 512 m with two layers, mask
    const u32 = (...v: number[]) => { const x = Buffer.alloc(v.length * 4); v.forEach((n, i) => x.writeUInt32LE(n, i * 4)); return x; }, str = (t: string) => Buffer.concat([u32(t.length), Buffer.from(t, 'utf16le')]);
    const f32 = (...v: number[]) => { const x = Buffer.alloc(v.length * 4); v.forEach((n, i) => x.writeFloatLE(n, i * 4)); return x; };
    const cell = (x: number, z: number, id: number) => Buffer.concat([u32(33, x, z, 256, 256), f32(x + 128, z + 128), u32(1), Buffer.from([id]), u32(0)]);
    const lay = (i: number) => Buffer.concat([u32(0x00b2d882, 0), Buffer.alloc(8, i), str('t' + i)]);
    const w12 = Buffer.concat([u32(12), Buffer.alloc(2), u32(S, S, 1, 300, 2), lay(1), lay(2), u32(2), u32(0), str('a'), u32(0), str('b'), u32(3), cell(0, 0, 1), cell(256, 0, 1), cell(0, 256, 0)]); // cell 256, 256 has no record
    const raw = Buffer.alloc(256, 9), bmap = { w: S, h: S, layers: [new Map<number, any>([[0, 200]]), new Map<number, any>([[1, 60], [33, raw], [1023, 60]])] };
    const res2 = res.filter(r => r.type !== T.wtxt).concat([{ type: T.wtxt, group: 0, instance: 1n, data: w12 }, { type: T.blend, group: 0, instance: 1n, data: writeBlend(bmap, T.blend) }, { type: T.blend0, group: 0, instance: 1n, data: writeBlend({ w: S, h: S, layers: [new Map([[5, 128]])] }, T.blend0) }]);
    const tpl2 = dbpf.writePackage(res2), old = wg.readWorld(build(tpl2, 1024).out), g = wg.readWorld(build(tpl2, 1024, 75, [], false, false, false, true).out), gb = (t: number) => g.body(g.get(t)) as Buffer;
    assert.ok((old.body(old.get(T.blend)) as Buffer).equals(res2.at(-2)!.data), 'without --grow-paint the paint map is the template map, byte for byte');
    assert.ok(check(build(tpl2, 1024).out, 1024, false, { paint: true }).some(l => /3 cell records, want 16/.test(l)), 'size fields alone: null cells reported');
    assert.deepEqual(check(build(tpl2, 1024, 75, [], false, false, false, true).out, 1024, false, { paint: true }), [], 'grown paint passes its rules');
    assert.equal(gb(T.wtxt).length, w12.length + 13 * 37); assert.equal(gb(T.wtxt).readUInt32LE(6), 1024);
    const pm = parseBlend(gb(T.blend), T.blend), pk = parseBlend(gb(T.blend0), T.blend0);
    assert.equal(gb(T.blend).readUInt32LE(0), 0xa5ff0300, '4,096 tiles: version 3'); assert.deepEqual([pm.w, pm.layers[0].size, pm.layers[1].size], [1024, 1, 4096]);
    assert.deepEqual([pm.layers[1].get(1), pm.layers[1].get(65), pm.layers[1].get(31 * 64 + 31), pm.layers[1].get(4095), pm.layers[0].get(0)], [60, raw, 60, 60, 200], 'template tiles re-numbered, layer 1 filled with its usual value');
    assert.deepEqual([pk.w, [...pk.layers[0]]], [1024, [[5, 128]]], 'mask grown, not filled');
    assert.deepEqual(check(build(tpl2, 1024, 75, [], false, false, false, true).out, 1024, false, { strip: true }).filter(l => /16,383/.test(l)).length, 2, 'strip rules: a small world has no waypoint and no lot above chunk 16,383');
    assert.throws(() => build(tpl, 1024, 75, [], false, false, false, true), /paint header/, 'a template without a version 12 paint header is refused'); }
  { // G-663: lots by the footprint box. lot(x, z, rot, sx, sz); the corner is the point the rectangle grows from
    const lot = (name: string, x: number, z: number, rot: number, sx: number, sz: number): Lot => ({ name, x, y: 0, z, rot, sx, sz });
    const up = lot('up', 100, 2040, 0, 20, 64);   // corner in chunk row 63 (index <= 16,383), far edge z 2104 in row 65
    assert.ok(!lotRules([up], 256, true, 8192).some(l => /16,383/.test(l)), 'footprint reaching above chunk 16,383 counts (the corner alone does not)');
    assert.ok(lotRules([lot('low', 100, 100, 0, 20, 20)], 256, true, 8192).some(l => /no lot above chunk 16,383/.test(l)), 'a low lot does not count');
    assert.ok(lotRules([up], 256, true).some(l => /crosses a seam/.test(l)), 'the same lot crosses the 2048 m region seam');
    assert.deepEqual(lotRules([lot('touch', 2008, 100, 0, 40, 20)], 64, false), [], 'touching a region seam is allowed');
    assert.ok(lotRules([lot('over', 2030, 100, 0, 40, 20)], 64, false).some(l => /"over".*crosses a seam/.test(l)), 'a lot over x 2048 is refused');
    assert.ok(lotRules([lot('turned', 2000, 500, Math.PI / 4, 64, 64)], 64, false).some(l => /"turned".*crosses a seam/.test(l)), 'a turned lot whose corner is inside but whose footprint is over the seam is refused');
    assert.deepEqual(lotRules([lot('flip', 2047, 100, Math.PI, 20, 20)], 64, false), [], 'rotation pi: the corner is the max point, footprint x 2027..2047 stays');
    assert.ok(lotRules([lot('flipz', 100, 2050, Math.PI / 2, 10, 20)], 64, false).some(l => /"flipz".*crosses a seam/.test(l)), 'rotation pi/2: footprint z 2040..2050 from a corner past the seam is refused'); }
  const stripped = wg.readWorld(build(withLot, 512, 75, [], true).out);
  assert.deepEqual(stripped.res.filter((r: any) => r.type === 0x77 || r.type === LOT).map((r: any) => r.instance), [6n], 'lot 5 and its resource gone, instance 6 kept');
  { const pond = (x1: number, z1: number, inst: bigint) => { const b = Buffer.alloc(0x1e); b.writeUInt16LE(5, 0); [100, 100, x1, z1].forEach((v, i) => b.writeInt32LE(v, 6 + 4 * i)); b.writeFloatLE(150, 0x16); b.writeFloatLE(150, 0x1a); return { type: T_POND, group: 0, instance: inst, data: b }; };
    const pk = dbpf.writePackage([pond(8191, 200, 0n), pond(8192, 200, 1n), pond(300, 8200, 2n)]), wn = pondWarnings(pk);
    assert.equal(wn.length, 2, 'one warning per pond past 8191.5 m'); assert.match(wn[0], /^pond outside short range: pond 1 .*8192 m/); assert.match(wn[1], /pond 2 .*8200 m/);
    assert.deepEqual(pondWarnings(dbpf.writePackage([pond(8191, 8191, 0n)])), [], 'a pond reaching 8191 m: no warning'); }
  { const lay = (s: number) => { const b = Buffer.alloc(39); b.writeUInt16LE(14, 0); b.writeUInt32LE(s, 10); b.writeUInt32LE(s, 14); return { type: T.layer, group: 0, instance: 1n, data: b }; };
    const seaRec = { type: T_SEA, group: 0, instance: 0n, data: Buffer.from([4, 0, 0, 0, 0x20, 0x41]) };
    assert.deepEqual(seaWarnings(dbpf.writePackage([lay(4096), seaRec])), [], 'a 4096 m world: horizon tiles end at 8096 m, no warning');
    assert.match(seaWarnings(dbpf.writePackage([lay(8192), seaRec]))[0] ?? '', /^sea outside short range: world 8192 m, main tiles reach 8192 m and horizon tiles reach 12192 m/);
    assert.match(seaWarnings(dbpf.writePackage([lay(4608), seaRec]))[0] ?? '', /horizon tiles reach 8608 m/, 'a 4608 m world: horizon only');
    assert.deepEqual(seaWarnings(dbpf.writePackage([lay(8192)])), [], 'no sea record, no warning'); }
  console.log('world-empty self-check OK');
}

if (process.argv[1]?.endsWith('world-empty.ts')) {
  const { values, positionals: [cmd, a, b] } = parseArgs({ allowPositionals: true, options: { size: { type: 'string' }, 'height-pct': { type: 'string', default: '75' }, keep: { type: 'string', default: '' }, 'strip-lots': { type: 'boolean' }, thin: { type: 'boolean' }, 'uniform-grid': { type: 'boolean' }, 'grow-paint': { type: 'boolean' }, strip: { type: 'boolean' }, 'self-check': { type: 'boolean' } } });
  const strip = values.strip, thin = values.thin || strip, rules = { paint: values['grow-paint'], strip };
  if (values['self-check'] || !cmd) selfCheck();
  else if (cmd === 'build' && a && b && values.size) {
    const r = build(readFileSync(a), Number(values.size), Number(values['height-pct']), values.keep ? values.keep.split(',') : [], values['strip-lots'], thin, values['uniform-grid'] || strip, values['grow-paint'] || strip);
    writeFileSync(b, r.out);
    const bad = values.keep ? [] : check(r.out, Number(values.size), thin, rules);
    for (const l of [...r.log, `wrote ${b} (${(r.out.length / 1048576).toFixed(1)} MB)`, ...wg.check(r.out), ...pondWarnings(r.out), ...seaWarnings(r.out), bad.length ? `RULES FAIL: ${bad.join('; ')}` : 'rules OK']) console.log(l);
    if (bad.length) process.exit(1);
  } else if (cmd === 'check' && a && values.size) {
    const pk = readFileSync(a), bad = check(pk, Number(values.size), thin, rules);
    for (const l of [...pondWarnings(pk), ...seaWarnings(pk)]) console.log(l);
    console.log(bad.length ? `RULES FAIL: ${bad.join('; ')}` : 'rules OK'); if (bad.length) process.exit(1);
  } else { console.error('usage: build <template.world> <out.world> --size N [--height-pct 75] [--strip-lots] [--thin] [--uniform-grid] [--grow-paint] [--strip] | check <file.world> --size N [--thin] [--grow-paint] [--strip] | --self-check'); process.exit(2); }
}
