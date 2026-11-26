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
//   chunks up to index 16,383.
// --strip-lots: removes every resource whose instance is the id of a lot record (0xD063545B) first.
// Refuses: a template with lot records (without --strip-lots), a template whose origin is not (0, 0), sizes over 8192 m
// (R chunk index is 16-bit on the file side) or not a multiple of 256 m.
//
// Usage: node tools/world-empty.ts build <template.world> <out.world> --size 2048|4096|8192 [--height-pct 75] [--strip-lots] [--thin] [--uniform-grid]
//          [--keep height,r,grid4]   bisect aid: leave those template parts as they are (same size only; rules not checked)
//        node tools/world-empty.ts check <file.world> --size N     exit 1 when a P0 world rule fails
//        node tools/world-empty.ts --self-check                     synthetic template, no game data
import assert from 'node:assert/strict';
import { readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { parseArgs } from 'node:util';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const load = (f: string) => import(pathToFileURL(join(S3M, 'tools', f)).href);
const wg = await load('world-gen.ts'), rt = await load('rtdata-decode.ts'), dbpf = await load('dbpf.ts');
const T = wg.T as Record<string, number>;
const LOT = 0xd063545b, CELL = 256, CHUNK = 32, MAX_SIZE = 8192;

// keep (bisect aid for a load failure, same size as the template only): template parts left as they are, of height, r, grid4
export function build(pkg: Buffer, to: number, heightPct = 75, keep: string[] = [], stripLots = false, thin = false, uniformGrid = false): { out: Buffer; log: string[] } {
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
  const wt = need(T.wtxt), wb = Buffer.from(world.body(wt)); wb.writeUInt32LE(to, 6); wb.writeUInt32LE(to, 10); set(wt, wb);
  for (const type of [T.cellA, T.cellB]) { const add = wg.cloneCells(world, type, from, to); world.res.push(...add); if (add.length) log.push(`0x${type.toString(16).toUpperCase()} +${add.length} cloned cells`); }
  return { out: dbpf.writePackage(world.res), log };
}

// The P0 world rules (docs/008 §1 "World file rules", docs/006 §1): failed rules as text, empty = pass.
// thin: lots, hills and waypoints are allowed, but only in chunks the 14-bit planner field can name (index <= 16,383, docs/008 §0).
export function check(pkg: Buffer, size: number, thin = false): string[] {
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
  if (thin ? top > 16383 : wps) bad.push(thin ? `R has waypoints in chunk ${top}, above 16,383` : `R has ${wps} waypoints, want 0`);
  const lots = w.res.filter((x: any) => x.type === LOT).length;
  if (lots && !thin) bad.push(`${lots} lot records`);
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
  const stripped = wg.readWorld(build(withLot, 512, 75, [], true).out);
  assert.deepEqual(stripped.res.filter((r: any) => r.type === 0x77 || r.type === LOT).map((r: any) => r.instance), [6n], 'lot 5 and its resource gone, instance 6 kept');
  console.log('world-empty self-check OK');
}

if (process.argv[1]?.endsWith('world-empty.ts')) {
  const { values, positionals: [cmd, a, b] } = parseArgs({ allowPositionals: true, options: { size: { type: 'string' }, 'height-pct': { type: 'string', default: '75' }, keep: { type: 'string', default: '' }, 'strip-lots': { type: 'boolean' }, thin: { type: 'boolean' }, 'uniform-grid': { type: 'boolean' }, 'self-check': { type: 'boolean' } } });
  if (values['self-check'] || !cmd) selfCheck();
  else if (cmd === 'build' && a && b && values.size) {
    const r = build(readFileSync(a), Number(values.size), Number(values['height-pct']), values.keep ? values.keep.split(',') : [], values['strip-lots'], values.thin, values['uniform-grid']);
    writeFileSync(b, r.out);
    const bad = values.keep ? [] : check(r.out, Number(values.size), values.thin);
    for (const l of [...r.log, `wrote ${b} (${(r.out.length / 1048576).toFixed(1)} MB)`, ...wg.check(r.out), bad.length ? `RULES FAIL: ${bad.join('; ')}` : 'rules OK']) console.log(l);
    if (bad.length) process.exit(1);
  } else if (cmd === 'check' && a && values.size) {
    const bad = check(readFileSync(a), Number(values.size), values.thin);
    console.log(bad.length ? `RULES FAIL: ${bad.join('; ')}` : 'rules OK'); if (bad.length) process.exit(1);
  } else { console.error('usage: build <template.world> <out.world> --size N [--height-pct 75] [--strip-lots] [--thin] [--uniform-grid] | check <file.world> --size N | --self-check'); process.exit(2); }
}
