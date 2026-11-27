// Strip pack of an Atlas world set (docs/022 §8.8.16): the source data the live rebase R-9 needs to build the entered
// strip of a one-way slide, in one read-only package the game registers at world load ([Rebase] StripPack).
//   node tools/strip-pack.ts pack <Set>.atlas.json [--out <file>] [--game-worlds <dir>]
//   node tools/strip-pack.ts --self-check                       synthetic set, no game data
// Contents:
//   1 terrain cell resources of every region but the main one (the main world's own cells are loaded with it):
//     0x033B2B66, 0xAE39399F and 0xE1BC019F, re-keyed from region-local instances (world-regions.ts split) to the set's
//     global frame: low 32 bits (z << 16) + x in metres from the main world's origin, high bits (LOD flag) kept, and the
//     key copy at 0x033B2B66 body +20 rewritten. That is the key EA asks for at 0xC2EDF2 / site B once R-7 maps the
//     cell to its source (docs/022 §8.8.15). Keys past 0xFF00 m refuse (the R-9 gate's range).
//   2 the grid half sources of every region, main included: paint header 0x9063660D, blend maps 0x3D8632D0 / 0x05DA8AF6
//     and the 4 m grid 0x06DC847E, instance 1 re-keyed to (0x41544C53 << 32) | (z << 16) | x (region grid x, z), so they
//     never answer EA's own instance-1 lookups (no shadowing of the loaded world).
// Refuses unless every region shares one height quantisation: 0x2AD195F2 scale (+8) and paint header max height (+18)
// equal across the set (cell bodies hold heights quantised per world; docs/004 §3.7, I-022-56). Refuses while the game
// or CAW runs (the game holds the package open while registered). The output holds the world creator's data: keep it
// out of git.
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { findWorld, NAMES, put, readManifest, readRegion, refuseIfBusy, RULES, split, synthWorld, TEST } from './world-regions.ts';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const load = (f: string) => import(pathToFileURL(join(S3M, 'tools', f)).href);
const wg = await load('world-gen.ts'), dbpf = await load('dbpf.ts');
const T = wg.T as Record<string, number>;

export const T_GEO2 = 0xe1bc019f, GRID_HI = 0x41544c53n, MAX_KEY = 0xff00;
export const CELL_TYPES = [T.cellA, T.cellB, T_GEO2], GRID_TYPES = [T.wtxt, T.blend, T.blend0, T.grid4];
export const gridInstance = (rx: number, rz: number) => (GRID_HI << 32n) | BigInt(((rz << 16) | rx) >>> 0);
export const stripName = (set: string) => `${set}.strip.package`;

type Res = { type: number; group: number; instance: bigint; data: Buffer; memSize?: number };
export type PackResult = { out: Buffer; log: string[]; cells: number; grids: number };

export function pack(manifestFile: string, o: { gameWorlds?: string } = {}): PackResult {
  const m = readManifest(manifestFile), g = m.gridM, log: string[] = [], res: Res[] = [], quant = new Map<string, string[]>();
  let cells = 0, grids = 0;
  for (const e of [...m.regions].sort((a, b) => a.z - b.z || a.x - b.x)) {
    const f = findWorld(manifestFile, e.file, o.gameWorlds);
    if (f.bad.length) throw new Error(f.bad.join('; '));
    if (!existsSync(f.path)) throw new Error(`${e.file}: file missing`);
    const d = readRegion(readFileSync(f.path)), w = d.w;
    if (d.S !== g || d.origin[0] || d.origin[1]) throw new Error(`${e.file}: size ${d.S} m / origin ${d.origin}, the set is ${g} m at 0, 0`);
    const q = `scale ${d.scale} max height ${d.maxH} m`; quant.set(q, [...(quant.get(q) ?? []), e.file]);
    for (const r of w.res as Res[]) {
      if (GRID_TYPES.includes(r.type) && r.instance === 1n) { res.push({ ...r, instance: gridInstance(e.x, e.z) }); grids++; continue; }
      if (!CELL_TYPES.includes(r.type) || (e.x === 0 && e.z === 0)) continue;
      const lo = Number(r.instance & 0xffffffffn), lx = lo & 0xffff, lz = lo >>> 16, x = e.x * g + lx, z = e.z * g + lz;
      if (lx >= g || lz >= g) throw new Error(`${e.file}: cell 0x${r.type.toString(16)} key ${lx}, ${lz} outside the ${g} m region`);
      if (x > MAX_KEY || z > MAX_KEY) throw new Error(`${e.file}: cell at global ${x}, ${z} past ${MAX_KEY} m (the R-9 source range)`);
      const nlo = ((z << 16) | x) >>> 0, inst = (r.instance >> 32n << 32n) | BigInt(nlo);
      if (r.type === T.cellA) {
        const b = Buffer.from(w.body(r));
        if (b.length < 24 || b.readUInt32LE(20) !== lo) throw new Error(`${e.file}: 0x033B2B66 ${lx}, ${lz} does not repeat its key at body +20`);
        b.writeUInt32LE(nlo, 20); res.push({ type: r.type, group: r.group, instance: inst, data: b });
      } else res.push({ ...r, instance: inst });
      cells++;
    }
  }
  if (quant.size !== 1) throw new Error(`height quantisation differs across the set: ${[...quant].map(([q, f]) => `${q} (${f.join(', ')})`).join('; ')}`);
  const keys = new Set<string>();
  for (const r of res) { const k = `${r.type}:${r.group}:${r.instance}`; if (keys.has(k)) throw new Error(`key 0x${r.type.toString(16)} ${r.instance.toString(16)} twice`); keys.add(k); }
  const out = dbpf.writePackage(res);
  log.push(`${m.set}: ${m.regions.length} regions, ${cells} cell resources re-keyed to global instances, ${grids} grid sources, one quantisation (${[...quant.keys()][0]})`);
  log.push(`${stripName(m.set)}: ${res.length} resources, ${(out.length / 1048576).toFixed(1)} MB, sha256 ${createHash('sha256').update(out).digest('hex').slice(0, 16)}`);
  return { out, log, cells, grids };
}

function selfCheck() {
  RULES.mainM = 256; TEST.processes = [];
  const tmp = mkdtempSync(join(tmpdir(), 'atlas-strip-'));
  try {
    const src = join(tmp, 'block.world');
    writeFileSync(src, synthWorld({ size: 768, h: (x, z) => 10 + x / 100 }));
    split(src, 'Syn', tmp, { grid: 256 });
    const mark = (x: number, z: number, b0: number) => {   // tag one region's cell body so a swapped x / z key shows
      const f = join(NAMES.worldsDir(tmp), NAMES.region('Syn', x, z)), ww = wg.readWorld(readFileSync(f)), r = ww.get(T.cellA, 0n, 1);
      const b = Buffer.from(ww.body(r)); b[0] = b0; r.data = b; delete r.memSize; delete r.raw; writeFileSync(f, dbpf.writePackage(ww.res));
    };
    mark(2, 1, 0x21); mark(1, 2, 0x12);
    const mf = join(NAMES.setDir(tmp, 'Syn'), 'Syn.atlas.json'), p = pack(mf), w = wg.readWorld(p.out);
    assert.equal(p.cells, 8 * 2, 'eight regions with 0x033B2B66 and one 0xAE39399F (LOD flag set) each');
    assert.equal(p.grids, 9 * 4, 'every region gives four grid sources');
    const a = w.get(T.cellA, BigInt((256 << 16) | 512), 1);   // region (2, 1), local (0, 0)
    assert.ok(a, 'cell of region (2, 1) under its global key'); assert.equal(w.body(a).readUInt32LE(20), (256 << 16) | 512, 'body +20 rewritten');
    assert.equal(w.body(a)[0], 0x21, 'x 512, z 256 holds the body of region (2, 1), not (1, 2)');
    assert.ok(w.get(T.cellB, (1n << 48n) | BigInt((512 << 16) | 768 - 256), 1), 'LOD flag kept above the global key');
    assert.ok(!w.res.some((r: Res) => CELL_TYPES.includes(r.type) && Number(r.instance & 0xffffffffn) === 0), 'no main-world cell (it is loaded with the world)');
    assert.ok(!w.res.some((r: Res) => r.instance === 1n), 'no instance-1 resource: EA\'s own lookups never see the pack');
    assert.ok(w.get(T.wtxt, gridInstance(0, 0)) && w.get(T.grid4, gridInstance(2, 2)) && w.get(T.blend, gridInstance(1, 2)), 'grid sources keyed by region');
    // refusal: one region with another height scale
    const f = join(NAMES.worldsDir(tmp), NAMES.region('Syn', 1, 1)), ww = wg.readWorld(readFileSync(f)), hr = ww.get(T.height);
    const hb = Buffer.from(ww.body(hr)); hb.writeFloatLE(1 / 32, 8); hr.data = hb; delete hr.memSize; delete hr.raw;
    writeFileSync(f, dbpf.writePackage(ww.res));
    assert.throws(() => pack(mf), /height quantisation differs across the set: .*Syn_r01_01\.world/);
    // mutation guard: the key formula must place z in the high half
    assert.notEqual(((256 << 16) | 512) >>> 0, ((512 << 16) | 256) >>> 0);
  } finally { rmSync(tmp, { recursive: true, force: true }); RULES.mainM = 2048; TEST.processes = undefined; }
  console.log('strip-pack self-check OK');
}

function main() {
  const args = process.argv.slice(2), val = (n: string) => { const i = args.indexOf(`--${n}`); return i >= 0 ? args[i + 1] : undefined; };
  if (args.includes('--self-check')) return selfCheck();
  if (args[0] !== 'pack' || !args[1]) throw new Error('usage: pack <Set>.atlas.json [--out <file>] [--game-worlds <dir>] | --self-check');
  refuseIfBusy();
  const mf = resolve(args[1]), m = readManifest(mf), out = resolve(val('out') ?? join(dirname(mf), stripName(m.set)));
  const r = pack(mf, { gameWorlds: val('game-worlds') });
  put(out, r.out, dirname(out)); r.log.forEach(l => console.log(l)); console.log(`written ${out}`);
}
if (import.meta.main) main();
