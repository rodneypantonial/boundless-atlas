// Region files of an Atlas world set (docs/022 §3-§5): split a block into 2048 m region world files plus the set
// manifest, repair seams before load, and the modded-load check. Run through tools/world-stitch.ts:
//   node tools/world-stitch.ts split <block.world> --set <Set> --root <root> [--sea 0] [--game-worlds <dir>]   root = Documents\Electronic Arts\The Sims 3
//     --staging: root is a staging folder of the same layout that the game never reads (not its user folder): written while the game runs
// split and repair refuse while TS3W / TS3 / CAW / AtlasCawHost runs. repair finds save use by scanning Saves\*.sims3 for
// <world>_0x<hex>.nhd; when it cannot tell, it does not re-key lot ids unless --no-save-uses-set.
//   node tools/world-stitch.ts repair <manifest> [--band 96] [--slope 0.5] [--save-uses-set | --no-save-uses-set] [--game-worlds <dir>]
//   node tools/world-stitch.ts check <manifest> [--json] [--game-worlds <dir>] [--layout <hex>]   exit 1 when a region is closed or the set refused
// split --layout-hash <hex> writes the stitch's grid.json layoutHash into the manifest; check --layout <hex> refuses the set when
// its manifest holds another layout hash or none (docs/065 §7.4).
// Layout (docs/027 §2, NAMES below): <root>\InstalledWorlds\<Set>.world (main), <Set>_rXX_ZZ.world (regions);
// <root>\ts3native\atlas\sets\<Set>\<Set>.atlas.json. A set breaking docs/027 rules 1, 7-11 is refused.
//   node tools/world-stitch.ts split|repair|check --self-check                 synthetic worlds, no game data
//
// split cuts what is decoded (docs/004 §3.7): heights, bounds, paint header cells, paint and mask tiles, roads, terrain
// cell keys, the 4 m grid (block-free form only), lots with every resource under their id (lot record position made
// local), layer lot lists. Routing R is written empty (CAW rebuilds it; every region starts routing "stale").
// Not cut, carried whole into every region: resources of undecoded types (e.g. 0x00B2D882 textures).
// Layer object data (0x4D1A5589, 0x04A4D951, 0x05ED1226) stays in the main region only: a layer's records hold indices
// into its own key table, so they cannot be cut into regions without a key-table remap (tools/world-objects.ts; not built).
// The split log counts the layer objects that lie outside the main square.
// Lot object lists (0x4D1A5589 under the lot id) move with their lot (transforms decoded, docs/047 CW-5). Other lot
// sub-resources are copied as stored: any world position inside them is not moved [not decoded; a CAW open proves it].
// Region outputs hold the source world's creator / EA data: keep them out of git.
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { closeSync, existsSync, mkdirSync, mkdtempSync, openSync, readdirSync, readFileSync, readSync, realpathSync, renameSync, rmSync, statSync, symlinkSync, utimesSync, writeFileSync } from 'node:fs';
import { homedir, tmpdir } from 'node:os';
import { basename, dirname, isAbsolute, join, relative, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { parseObjectList, rootsXZ, shiftObjectList } from './world-objects.ts';
import { layoutDiffers, lotPoints, parseBlend, parseLayerHeader, parseLayerObjects, parseLot, parseRoads, parseWtxt, unpackSims3Pack, writeBlend, writeRoads as wsWriteRoads, type BlendMap, type Lot, type Roads, type Tile } from './world-stitch.ts';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const load = (f: string) => import(pathToFileURL(join(S3M, 'tools', f)).href);
const wg = await load('world-gen.ts'), dbpf = await load('dbpf.ts'), rt = await load('rtdata-decode.ts');
const T = wg.T as Record<string, number>;

// ---- Names and paths: the only place they are spelled. Rules: docs/027 §2 (Apex launcher and restart host).
// <root> = Documents\Electronic Arts\The Sims 3. World files at InstalledWorlds top level (rule 7); the main world
// is <Set>.world with no "_" (rule 8); manifest, proxies and src under ts3native\atlas\sets\<set>\ (rule 11).
const pad2 = (n: number) => String(n).padStart(2, '0');
export const NAMES = {
  worldsDir: (root: string) => join(root, 'InstalledWorlds'),
  setDir: (root: string, set: string) => join(root, 'ts3native', 'atlas', 'sets', set),
  rootOfManifest: (manifestFile: string) => resolve(dirname(manifestFile), '..', '..', '..', '..'),
  manifest: (set: string) => `${set}.atlas.json`,
  region: (set: string, x: number, z: number) => (x === 0 && z === 0 ? `${set}.world` : `${set}_r${pad2(x)}_${pad2(z)}.world`),
  regionRe: /^(.+)_r(\d{2,})_(\d{2,})\.world$/i, // set, grid x, grid z
  setRe: /^[A-Za-z0-9][A-Za-z0-9-]{0,47}$/,        // part of every file name: no "_" (main world), no '"'
  copySuffixRe: /\(\d+\)\.world$/i,                 // "(k)" copies made on a name collision (docs/027 rule 8)
  setDirRe: /[\\/]ts3native[\\/]atlas[\\/]sets[\\/]([^\\/]+)[\\/]([^\\/]+)\.atlas\.json$/i, // set folder, manifest set
  savesDir: (root: string) => join(root, 'Saves'),
  nhdRe: /^(.+)_0x[0-9a-f]{8}\.nhd$/i,              // <world>_0x<8 hex>.nhd in a .sims3 folder (docs/027 rule 1)
  busyRe: /^(TS3W|TS3|CAW|AtlasCawHost)\.exe$/i,    // the game, CAW and our CAW host: no writes while one runs
  tmp: (f: string, stage: string) => join(stage, `${basename(f)}.${process.pid}.tmp`),
  // CAW region path (docs/047 §3.2, tools/caw/region-chain.ts): neighbours' far stand-ins sit in their own CAW layer
  standinLayer: 'AtlasStandIns',
  standinObjRe: /^AtlasStandIn:/,                   // instance name of a placed stand-in object
  standinsDir: (setDir: string) => join(setDir, 'standins'),
  standinName: (set: string, x: number, z: number, rev: number) => `${set}-r${pad2(x)}_${pad2(z)}-rev${rev}`, // one bake per region rev
  standinNameRe: /^(.+)-r(\d{2,})_(\d{2,})-rev(\d+)$/,
  sessionDir: (setDir: string, x: number, z: number) => join(setDir, 'caw', `r${pad2(x)}_${pad2(z)}`), // CAW opens and saves the region here
  backupDir: (setDir: string) => join(setDir, 'backup'),
};
// docs/027 rules 9 and 10, docs/022 §3.2 paint limits; the self-checks lower some to run on small synthetic worlds.
export const RULES = { mainM: 2048, maxEntries: 200000, maxBytes: 4 * 1024 ** 3, maxLayers: 256, maxTiles: 65536 };
export const TEST = { processes: undefined as string[] | undefined }; // self-checks: a fixed process list
export const FORMAT_VERSION = 1, TOOL_VERSION = 'world-regions 0.3.0';
export const GRID_M = 2048;
const GATE_ON_SEAM = 0.05, GATE_PAIR = 1, LOT_MOVE = 0.05;

const T_LOT = 0xd063545b, T_LAYERHDR = 0x03d86ea4, T_LAYEROBJ = 0x04a4d951, T_OBJDATA = 0x4d1a5589, T_ROAD = 0x9063660e;
const hex = (n: number | bigint, w = 16) => '0x' + n.toString(16).toUpperCase().padStart(w, '0');
export const sha = (...b: (Buffer | string)[]) => { const h = createHash('sha256'); for (const x of b) h.update(x); return h.digest('hex'); };
const isUnder = (f: string, dir: string) => { const r = relative(resolve(dir), resolve(f)); return !!r && !r.startsWith('..') && !isAbsolute(r); };
const isMainAt = (e: { x: number; z: number }) => e.x === 0 && e.z === 0; // the main world is grid (0, 0); the manifest flag is not trusted
// Write staged in `stage` (the set folder, same volume), then one rename. Never into a save folder or the game's
// Worlds folder (`forbid`). The rename is retried on EPERM / EBUSY / EACCES: the AV scanner holds new files briefly.
export function put(f: string, data: Buffer | string, stage: string, forbid: (string | undefined)[] = []) {
  const abs = resolve(f);
  if (abs.split(/[\\/]/).some(s => /^saves$/i.test(s) || /\.sims3$/i.test(s))) throw new Error(`refusing to write ${abs}: under Saves or a .sims3 folder (docs/027 rule 1)`);
  for (const d of forbid) if (d && isUnder(abs, d)) throw new Error(`refusing to write ${abs}: inside ${d} (the game's Worlds folder; docs/027 rule 7)`);
  mkdirSync(stage, { recursive: true });
  const tmp = NAMES.tmp(abs, stage); writeFileSync(tmp, data);
  for (let i = 0; ; i++) {
    try { renameSync(tmp, abs); return; } catch (e) {
      if (!['EPERM', 'EBUSY', 'EACCES'].includes((e as NodeJS.ErrnoException).code ?? '') || i >= 9) { rmSync(tmp, { force: true }); throw e; }
      Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 100 * (i + 1));
    }
  }
}
// Names of running processes; undefined when they cannot be listed.
function processList(): string[] | undefined {
  try {
    return process.platform === 'win32'
      ? execFileSync('tasklist', ['/FO', 'CSV', '/NH'], { encoding: 'utf8', timeout: 15000 }).split(/\r?\n/).map(l => l.match(/^"([^"]+)"/)?.[1] ?? '').filter(Boolean)
      : execFileSync('ps', ['-A', '-o', 'comm='], { encoding: 'utf8', timeout: 15000 }).split('\n').map(l => basename(l.trim())).filter(Boolean);
  } catch { return undefined; }
}
// Refuse while the game or CAW runs (they hold and rewrite world files). `list` is injected by the self-checks.
export function refuseIfBusy(list: string[] | undefined = processList()) {
  if (!list) throw new Error('cannot list running processes: refusing (the game or CAW may be running)');
  const busy = list.filter(p => NAMES.busyRe.test(p));
  if (busy.length) throw new Error(`refusing while ${[...new Set(busy)].join(', ')} runs`);
}
// Does a save use the set: Saves\*.sims3\<world>_0x<hex>.nhd naming one of the set's worlds. undefined = cannot tell.
export function scanSaves(root: string, worlds: string[]): { uses: boolean | undefined; why: string } {
  const dir = NAMES.savesDir(root), names = new Set(worlds.map(w => w.replace(/\.world$/i, '').toLowerCase()));
  if (!existsSync(dir)) return { uses: undefined, why: `no Saves folder at ${dir}` };
  try {
    for (const s of readdirSync(dir).filter(x => /\.sims3$/i.test(x)))
      for (const f of readdirSync(join(dir, s))) { const m = f.match(NAMES.nhdRe); if (m && names.has(m[1].toLowerCase())) return { uses: true, why: `${s} holds ${f}` }; }
  } catch (e) { return { uses: undefined, why: `Saves not readable: ${(e as Error).message}` }; }
  return { uses: false, why: 'no save names a world of the set' };
}

// ---- Manifest (docs/022 §3.2)
export type Side = 'xMin' | 'xMax' | 'zMin' | 'zMax';
const SIDES: Side[] = ['xMin', 'xMax', 'zMin', 'zMax'];
export type Gate = { offsetM: number; kind: string; junction: number };
export type Edge = { h: string; paint: string; gates: string };
export type RegionEntry = { x: number; z: number; file: string; main: boolean; rev: number; bytes: number; mtimeMs: number; sha256: string;
  edges: Record<Side, Edge>; lotIds: string[]; objectIds: string[]; idsHash: string; paletteHash: string; routing: 'stale' | 'built'; closed?: string; pending?: boolean };
export type SeamGate = { offsetM: number; kind: string; junctionOwner: number; junctionOther: number };
export type Seam = { a: [number, number]; b: [number, number]; axis: 'x' | 'z'; owner: [number, number]; gates: SeamGate[] };
export type Manifest = { set: string; formatVersion: number; toolVersion: string; gridM: number; heightScale: number; maxHeightM: number; seaLevelM: number;
  saveUsesSet: boolean; regions: RegionEntry[]; seams: Seam[]; palette: { key: string; layer: number }[]; blocks: unknown[]; ids: { lots: number; objects: number; hash: string };
  layoutHash?: string }; // world-stitch.ts layoutHash of the stitch the set was split from (grid.json); absent before 2026-12-04

// ---- One region (or source) world in memory
type LotRec = Lot & { id: bigint };
type World = { res: any[]; get: (t: number, i?: bigint, g?: number) => any; body: (r: any) => Buffer };
export type RegionData = { w: World; S: number; origin: [number, number]; scale: number; hdr: Buffer; hs: Uint16Array; maxH: number; keys: string[];
  blend?: BlendMap; roads?: Roads; lots: LotRec[]; objectIds: bigint[] };
export const need = (w: World, type: number) => { const r = w.get(type); if (!r) throw new Error(`no 0x${type.toString(16).toUpperCase()} instance 1`); return r; };
export const setBody = (r: any, data: Buffer) => { r.data = data; delete r.memSize; delete r.raw; };

export function readRegion(buf: Buffer): RegionData {
  if (buf.toString('latin1', 0, 4) !== 'DBPF') buf = unpackSims3Pack(buf);
  const w: World = wg.readWorld(buf), layer = w.body(need(w, T.layer)), S = wg.worldSize(layer);
  const hm = w.body(need(w, T.height)), n = S + 1;
  if (hm.readUInt32LE(0) !== n || hm.readUInt32LE(4) !== n || hm.length !== 20 + n * n * 2) throw new Error(`heightmap does not match a ${S} m world`);
  const hs = new Uint16Array(n * n); for (let i = 0; i < hs.length; i++) hs[i] = hm.readUInt16LE(20 + i * 2);
  const wt = parseWtxt(w.body(need(w, T.wtxt))), blendR = w.get(T.blend), roadR = w.get(T_ROAD);
  const lots = w.res.filter(r => r.type === T_LOT).map(r => ({ ...parseLot(w.body(r)), id: r.instance as bigint }));
  const objectIds = w.res.filter(r => r.type === T_LAYEROBJ).flatMap(r => parseLayerObjects(w.body(r)).map(o => o.id));
  return { w, S, origin: [layer.readFloatLE(2), layer.readFloatLE(6)], scale: hm.readFloatLE(8), hdr: Buffer.from(hm.subarray(0, 20)), hs, maxH: wt.maxHeight,
    keys: wt.layers.map(l => l.key), blend: blendR && parseBlend(w.body(blendR), T.blend), roads: roadR && parseRoads(w.body(roadR)), lots, objectIds };
}

// Samples of one side, in order of the coordinate along it.
export function edgeRow(d: RegionData, side: Side): Uint16Array {
  const n = d.S + 1, k = side.endsWith('Max') ? d.S : 0, out = new Uint16Array(n);
  for (let i = 0; i < n; i++) out[i] = side[0] === 'x' ? d.hs[i * n + k] : d.hs[k * n + i];
  return out;
}
const typeName = (r: Roads, kind: number) => { const t = r.types[(kind & 0xffff) - 1]; return t ? t.toString('utf16le', 4, 4 + 2 * t.readUInt32LE(0)) : ''; };
// Road junctions lying on a side: the gates of that side (docs/022 §3.3).
export function gatesOf(d: RegionData, side: Side): Gate[] {
  if (!d.roads) return [];
  const at = side.endsWith('Max') ? d.S : 0, perp = side[0] === 'x' ? 'x' : 'z', along = perp === 'x' ? 'z' : 'x';
  return d.roads.nodes[0].map((nd, i) => ({ nd, i })).filter(({ nd }) => Math.abs(nd[perp] - at) <= GATE_ON_SEAM)
    .map(({ nd, i }) => ({ offsetM: nd[along], kind: typeName(d.roads!, nd.kind), junction: i + 1 })).sort((a, b) => a.offsetM - b.offsetM);
}
function paintEdge(d: RegionData, side: Side): string {
  if (!d.blend) return '';
  const Tn = d.S / 16, k = side.endsWith('Max') ? Tn - 1 : 0, h = createHash('sha256');
  d.blend.layers.forEach((l, li) => { for (let i = 0; i < Tn; i++) { const idx = side[0] === 'x' ? i * Tn + k : k * Tn + i, t = l.get(idx); if (t !== undefined) h.update(`${li}:${i}:`).update(typeof t === 'number' ? String(t) : t); } });
  return h.digest('hex').slice(0, 32);
}
export function edgesOf(d: RegionData): Record<Side, Edge> {
  return Object.fromEntries(SIDES.map(s => {
    const r = edgeRow(d, s);
    return [s, { h: sha(Buffer.from(r.buffer, r.byteOffset, r.byteLength)).slice(0, 32), paint: paintEdge(d, s), gates: sha(JSON.stringify(gatesOf(d, s).map(g => [g.offsetM, g.kind]))).slice(0, 32) }];
  })) as Record<Side, Edge>;
}
const idList = (ids: bigint[]) => ids.map(i => hex(i)).sort();
export function stampRegion(file: string, d: RegionData, x: number, z: number, prev?: Partial<RegionEntry>): RegionEntry {
  const st = statSync(file), lotIds = idList(d.lots.map(l => l.id)), objectIds = idList(d.objectIds);
  return { x, z, file: file.split(/[\\/]/).pop()!, main: x === 0 && z === 0, rev: prev?.rev ?? 1, bytes: st.size, mtimeMs: st.mtimeMs, sha256: sha(readFileSync(file)),
    edges: edgesOf(d), lotIds, objectIds, idsHash: sha([...lotIds, ...objectIds].join()).slice(0, 32), paletteHash: sha(d.keys.join()).slice(0, 32), routing: prev?.routing ?? 'stale' };
}
// Seams of a grid: the low side owns (docs/022 §4.3); gates paired at equal offsets and kinds.
function seamsOf(entries: RegionEntry[], data: Map<string, RegionData>): Seam[] {
  const at = new Map(entries.map(e => [`${e.x},${e.z}`, e])), out: Seam[] = [];
  for (const e of entries) for (const axis of ['x', 'z'] as const) {
    const b = at.get(axis === 'x' ? `${e.x + 1},${e.z}` : `${e.x},${e.z + 1}`); if (!b) continue;
    const da = data.get(`${e.x},${e.z}`), db = data.get(`${b.x},${b.z}`), gates: SeamGate[] = [];
    if (da && db) { const go = gatesOf(da, `${axis}Max`), gb = gatesOf(db, `${axis}Min`);
      for (const g of go) { const m = gb.find(o => o.kind === g.kind && Math.abs(o.offsetM - g.offsetM) <= 1e-3); if (m) gates.push({ offsetM: g.offsetM, kind: g.kind, junctionOwner: g.junction, junctionOther: m.junction }); } }
    out.push({ a: [e.x, e.z], b: [b.x, b.z], axis, owner: [e.x, e.z], gates });
  }
  return out;
}
function setIds(entries: RegionEntry[]) {
  const all = entries.flatMap(e => [...e.lotIds, ...e.objectIds]).sort();
  return { lots: entries.reduce((s, e) => s + e.lotIds.length, 0), objects: entries.reduce((s, e) => s + e.objectIds.length, 0), hash: sha(all.join()).slice(0, 32) };
}
export const writeManifest = (file: string, m: Manifest) => put(file, JSON.stringify(m, null, 1) + '\n', dirname(file));
export const readManifest = (file: string): Manifest => {
  const m = JSON.parse(readFileSync(file, 'utf8')) as Manifest;
  if (m.formatVersion !== FORMAT_VERSION || !Array.isArray(m.regions) || !m.regions.some(isMainAt)) throw new Error(`${file}: not a format ${FORMAT_VERSION} Atlas manifest with a main region`);
  return m;
};

// Traces of the CAW stand-in layer in a world (layer named NAMES.standinLayer, objects named AtlasStandIn:...): a region file
// must carry none (docs/047 §3.2: the layer is a view, removed before packing). Text per trace; empty = clean.
export function standinTraces(w: World): string[] {
  const out: string[] = [];
  for (const r of w.res) {
    if (r.type === T_LAYERHDR) { try { const h = parseLayerHeader(w.body(r)); if (h.name === NAMES.standinLayer) out.push(`layer "${h.name}" (${h.lots.length} lots)`); } catch { /* not ours to judge here */ } }
    else if (r.type === T_LAYEROBJ) { try { const n = parseLayerObjects(w.body(r)).filter(o => NAMES.standinObjRe.test(o.name)).length; if (n) out.push(`${n} stand-in object(s) in layer ${hex(r.instance)}`); } catch { /* idem */ } }
  }
  return out;
}

// tools/caw/region-chain.ts (docs/047 CW-2): 'edited' = the creator saved a new version of the region (rev + 1, routing stale;
// hashes stay old so check logs drift until repair restamps); 'routed' = the region's CAW routing job is in: restamp with routing
// built, refused when the seam rows moved (a routing save must not change heights).
export function restampRegion(manifestFile: string, x: number, z: number, how: 'edited' | 'routed', gameWorlds?: string): RegionEntry {
  const m = readManifest(manifestFile), i = m.regions.findIndex(e => e.x === x && e.z === z);
  if (i < 0) throw new Error(`no region ${x},${z} in ${manifestFile}`);
  const e = m.regions[i];
  if (how === 'edited') m.regions[i] = { ...e, rev: e.rev + 1, routing: 'stale' };
  else {
    const f = findWorld(manifestFile, e.file, gameWorlds).path, s = stampRegion(f, readRegion(readFileSync(f)), x, z, { rev: e.rev, routing: 'built' });
    const moved = SIDES.filter(k => s.edges[k].h !== e.edges[k].h);
    if (moved.length) throw new Error(`${e.file}: seam rows ${moved.join(', ')} changed since the manifest stamp: run repair before marking routing built`);
    m.regions[i] = s; m.ids = setIds(m.regions);
  }
  writeManifest(manifestFile, m);
  return m.regions[i];
}

// ---- docs/027 §2 rules a set must pass (failed rules as text; empty = pass). split and repair refuse, check refuses the set.
export function pathRules(manifestFile: string, set: string): string[] {
  const bad: string[] = [], p = resolve(manifestFile), mm = p.match(NAMES.setDirRe), segs = p.split(/[\\/]/);
  if (!mm || mm[1] !== set || mm[2] !== set) bad.push(`manifest not at ts3native\\atlas\\sets\\${set}\\${NAMES.manifest(set)} (docs/027 rule 11)`);
  if (segs.some(x => /\.sims3$/i.test(x))) bad.push('manifest inside a .sims3 save folder (docs/027 rule 1)');
  if (segs.some(x => /^(mods|saves)$/i.test(x))) bad.push('manifest under Mods or Saves (docs/027 rule 11)');
  return bad;
}
export function nameRules(m: Manifest): string[] {
  const bad: string[] = [], seen = new Set<string>();
  if (!NAMES.setRe.test(m.set)) bad.push(`set name "${m.set}" does not match ${NAMES.setRe} (docs/027 rule 8)`);
  for (const e of m.regions) {
    if (e.file.includes('"') || NAMES.copySuffixRe.test(e.file)) bad.push(`${e.file}: a '"' or a (k) copy suffix (docs/027 rule 8)`);
    if (!!e.main !== isMainAt(e)) bad.push(`${e.file}: main flag ${e.main} at grid ${e.x}, ${e.z}; the main world is grid 0, 0`);
    if (isMainAt(e) && e.file.includes('_')) bad.push(`${e.file}: the main world name has a "_" (docs/027 rule 8)`);
    else if (e.file !== NAMES.region(m.set, e.x, e.z)) bad.push(`${e.file}: want ${NAMES.region(m.set, e.x, e.z)}`);
    if (seen.has(e.file.toLowerCase())) bad.push(`${e.file}: listed twice`); seen.add(e.file.toLowerCase());
  }
  return bad;
}
export function fileRules(file: string, main: boolean): string[] {
  const bad: string[] = [], name = file.split(/[\\/]/).pop(), st = statSync(file), h = Buffer.alloc(40), fd = openSync(file, 'r');
  try { readSync(fd, h, 0, 40, 0); } finally { closeSync(fd); }
  if (st.size >= RULES.maxBytes) bad.push(`${name}: ${st.size} bytes, limit ${RULES.maxBytes} (docs/027 rule 9)`);
  if (h.toString('latin1', 0, 4) === 'DBPF' && h.readUInt32LE(36) >= RULES.maxEntries) bad.push(`${name}: ${h.readUInt32LE(36)} index entries, limit ${RULES.maxEntries} (docs/027 rule 9)`);
  if (main) {
    const w: World = wg.readWorld(readFileSync(file)), S = w.body(need(w, T.layer)).readUInt32LE(10);
    if (S !== RULES.mainM) bad.push(`${name}: main world ${S} m, must stay ${RULES.mainM} m (docs/027 rule 10)`);
    for (const t of [T.blend, T.blend0]) { const r = w.get(t); if (r && w.body(r).readUInt32LE(0) !== 0xa5ff0300) bad.push(`${name}: paint ${hex(t, 8)} is not version 3 (docs/027 rule 10)`); }
  }
  return bad;
}
// A world by file name: InstalledWorlds top level first, then the game's Worlds folder (docs/027 rule 7).
export function findWorld(manifestFile: string, name: string, gameWorlds?: string): { path: string; bad: string[] } {
  const a = join(NAMES.worldsDir(NAMES.rootOfManifest(manifestFile)), name), b = gameWorlds ? join(gameWorlds, name) : '';
  const ha = existsSync(a), hb = !!b && existsSync(b);
  if (ha && hb && sha(readFileSync(a)) !== sha(readFileSync(b))) return { path: a, bad: [`${name}: in both world folders with different contents (docs/027 rule 8)`] };
  return { path: ha || !hb ? a : b, bad: [] };
}
export function setRules(manifestFile: string, m: Manifest, gameWorlds?: string): string[] {
  const bad = [...pathRules(manifestFile, m.set), ...nameRules(m)];
  for (const e of m.regions) { const w = findWorld(manifestFile, e.file, gameWorlds); bad.push(...w.bad); if (existsSync(w.path)) bad.push(...fileRules(w.path, isMainAt(e))); }
  return bad;
}

// ---- Cutting helpers
function cropWtxt(b: Buffer, x0: number, z0: number, g: number): Buffer {
  const p = parseWtxt(b), keep: Buffer[] = [];
  for (let o = p.cellsAt + 4, i = 0; i < p.cells.length; i++) {
    const size = b.readUInt32LE(o), rec = Buffer.from(b.subarray(o, o + 4 + size)), x = rec.readUInt32LE(4), z = rec.readUInt32LE(8);
    o += 4 + size;
    if (x < x0 || z < z0 || x >= x0 + g || z >= z0 + g) continue;
    rec.writeUInt32LE(x - x0, 4); rec.writeUInt32LE(z - z0, 8); rec.writeFloatLE(rec.readFloatLE(20) - x0, 20); rec.writeFloatLE(rec.readFloatLE(24) - z0, 24);
    keep.push(rec);
  }
  const head = Buffer.from(b.subarray(0, p.cellsAt + 4)); head.writeUInt32LE(g, 6); head.writeUInt32LE(g, 10); head.writeUInt32LE(keep.length, p.cellsAt);
  return Buffer.concat([head, ...keep]);
}
function cropBlend(m: BlendMap, x0: number, z0: number, g: number): BlendMap {
  const Ts = m.w / 16, Tg = g / 16, tx0 = x0 / 16, tz0 = z0 / 16;
  return { w: g, h: g, layers: m.layers.map(l => { const o = new Map<number, Tile>();
    for (const [idx, t] of l) { const tx = idx % Ts - tx0, tz = Math.floor(idx / Ts) - tz0; if (tx >= 0 && tz >= 0 && tx < Tg && tz < Tg) o.set(tz * Tg + tx, t); }
    return o; }) };
}
function cropGrid4(b: Buffer, from: number, x0: number, z0: number, g: number): Buffer {
  const cw = from / 4, nc = g / 4;
  if (b.readUInt32LE(0) !== 1 || b.readUInt32LE(4) !== from || b.readUInt32LE(8) !== from || b.readUInt32LE(12) !== 0 || b.length !== 16 + cw * cw * 5)
    throw new Error('0x06DC847E instance 1 is not the block-free form (16 + 5 bytes per 4 m cell); its block payload is not decoded');
  const out = Buffer.alloc(16 + nc * nc * 5); b.copy(out, 0, 0, 16); out.writeUInt32LE(g, 4); out.writeUInt32LE(g, 8);
  for (let z = 0; z < nc; z++) for (let x = 0; x < nc; x++) {
    const i = (z0 / 4 + z) * cw + x0 / 4 + x, j = z * nc + x;
    out.writeUInt32LE(b.readUInt32LE(16 + i * 4), 16 + j * 4); out[16 + nc * nc * 4 + j] = b[16 + cw * cw * 4 + i];
  }
  return out;
}
export const emptyR = (version: number, size: number): Buffer => {
  const c = size / 32, im = rt.memoryImage({ version, w: c, h: c, chunks: Array.from({ length: c * c }, () => []) }, version), h = Buffer.alloc(12);
  h.writeUInt32LE(version, 0); h.writeUInt32LE(c, 4); h.writeUInt32LE(c, 8);
  return Buffer.concat([h, im.offsets, im.raw]);
};
const lotPosAt = (b: Buffer) => { let o = 26; for (let i = 0; i < 3; i++) o += 4 + 2 * b.readUInt32LE(o); return o; };
export function moveLot(b: Buffer, dx: number, dz: number): Buffer { const o = lotPosAt(b), c = Buffer.from(b); c.writeFloatLE(b.readFloatLE(o) + dx, o); c.writeFloatLE(b.readFloatLE(o + 8) + dz, o + 8); return c; }
// Layer header 0x03D86EA4: u16 4, string, u32 n, n x (u64 lot id, u32). keep / map act on the lot ids.
export function editLayerHeader(b: Buffer, keep: (id: bigint) => boolean, map: (id: bigint) => bigint = i => i): Buffer {
  let o = 2; o += 4 + 2 * b.readUInt32LE(o);
  const n = b.readUInt32LE(o), ents: Buffer[] = [];
  for (let i = 0; i < n; i++) { const e = Buffer.from(b.subarray(o + 4 + i * 12, o + 16 + i * 12)), id = e.readBigUInt64LE(0); if (keep(id)) { e.writeBigUInt64LE(map(id)); ents.push(e); } }
  const cnt = Buffer.alloc(4); cnt.writeUInt32LE(ents.length);
  return Buffer.concat([b.subarray(0, o), cnt, ...ents]);
}
// Lot rectangle bounds in its own world.
export const lotBox = (l: Lot) => { const p = lotPoints(l, 64); return [Math.min(...p.map(q => q[0])), Math.max(...p.map(q => q[0])), Math.min(...p.map(q => q[1])), Math.max(...p.map(q => q[1]))]; };
const E = 1e-3;
// Region (column, row) of a lot; a lot may touch a seam, never cross one (docs/022 §3.3).
export function lotRegion(l: Lot, g: number): [number, number] {
  const [x0, x1, z0, z1] = lotBox(l), c = Math.floor((x0 + E) / g), r = Math.floor((z0 + E) / g);
  if (x1 > (c + 1) * g + E || z1 > (r + 1) * g + E) throw new Error(`lot "${l.name}" at ${l.x.toFixed(1)}, ${l.z.toFixed(1)} crosses a seam`);
  return [c, r];
}
// Roads of one region: pieces inside it (a piece crossing a seam is refused), junctions linked to them, ids renumbered.
// A junction on a seam lands in both regions: that pair is the gate.
function cropRoads(r: Roads, c: number, rr: number, g: number, pieceHome: Map<number, string>): Roads {
  const x0 = c * g, z0 = rr * g, inR = (x: number, z: number) => x >= x0 - E && x <= x0 + g + E && z >= z0 - E && z <= z0 + g + E, me = `${c},${rr}`;
  const lists = [r.nodes[0], r.nodes[1], r.pieces[0], r.pieces[1]], base = [0, 1, 2, 3].map(k => lists.slice(0, k).reduce((s, l) => s + l.length, 0));
  const keep = new Set<number>();
  [2, 3].forEach(k => lists[k].forEach((_, i) => { if (pieceHome.get(base[k] + i + 1) === me) keep.add(base[k] + i + 1); }));
  [0, 1].forEach(k => (lists[k] as Roads['nodes'][0]).forEach((nd, i) => {
    const id = base[k] + i + 1; if (!inR(nd.x, nd.z)) return;
    const linked = nd.links.filter(l => l.id > base[2]);
    if (linked.some(l => keep.has(l.id)) || (!linked.length && Math.floor((nd.x + E) / g) === c && Math.floor((nd.z + E) / g) === rr)) keep.add(id);
  }));
  const newId = new Map<number, number>(); [...keep].sort((a, b) => a - b).forEach((id, i) => newId.set(id, i + 1));
  const links = (l: Roads['nodes'][0][0]['links']) => l.filter(x => newId.has(x.id)).map(x => ({ ...x, id: newId.get(x.id)! }));
  const pick = <V>(k: number, f: (v: V) => V) => (lists[k] as V[]).map((v, i) => keep.has(base[k] + i + 1) ? f(v) : undefined).filter(v => v !== undefined) as V[];
  const node = (n: Roads['nodes'][0][0]) => ({ ...n, x: n.x - x0, z: n.z - z0, links: links(n.links) });
  const piece = (p: Roads['pieces'][0][0]) => ({ ...p, pts: p.pts.map((v, q) => v - (q % 2 ? z0 : x0)), links: links(p.links) });
  return { nodes: [pick(0, node), pick(1, node)], pieces: [pick(2, piece), pick(3, piece)], refs: r.refs.filter(x => newId.has(x.id)).map(x => ({ ...x, id: newId.get(x.id)! })), types: r.types };
}

// ---- split (docs/022 §3.4 step 2)
export type SplitOpts = { grid?: number; sea?: number; gameWorlds?: string; processes?: string[]; staging?: boolean; liveRoot?: string; layoutHash?: string };
// The game's own user folder (Documents\Electronic Arts\The Sims 3, or TS3_USER as the s3 harness): a staging split never writes there.
export const liveUserRoot = () => resolve(process.env.TS3_USER ?? join(homedir(), 'Documents', 'Electronic Arts', 'The Sims 3'));
// real path of p, or of its deepest existing ancestor plus the rest (junctions and symlinks followed)
const realish = (p: string): string => { const a = resolve(p); if (existsSync(a)) return realpathSync.native(a); const d = dirname(a); return d === a ? a : join(realish(d), basename(a)); };
// why a staging root is refused, or '' (review F1-F3: the live folder, anything under it, any "Electronic Arts\The Sims 3"
// path, which also catches a redirected Documents folder, and a game worlds folder the split would also write)
export function stagingProblem(root: string, live: string, gameWorlds?: string): string {
  if (gameWorlds) return '--staging writes only into its root: drop --game-worlds';
  const r = realish(root), l = realish(live), rel = relative(l.toLowerCase(), r.toLowerCase());
  if (!rel || (!rel.startsWith('..') && !isAbsolute(rel))) return `${root} is the game's user folder or inside it`;
  if (/[\\/]electronic arts[\\/]the sims 3([\\/]|$)/i.test(r)) return `${root} is under an "Electronic Arts\\The Sims 3" folder`;
  return '';
}
export function split(src: string, set: string, root: string, o: SplitOpts = {}): { manifest: Manifest; log: string[] } {
  const g = o.grid ?? GRID_M, log: string[] = [];
  if (!NAMES.setRe.test(set)) throw new Error(`set name "${set}" must match ${NAMES.setRe}`);
  if (g % 256) throw new Error(`grid ${g} m is not a multiple of 256 m`);
  if (g !== RULES.mainM) throw new Error(`grid ${g} m: the main world must stay ${RULES.mainM} m (docs/027 rule 10)`);
  const worldsDir = NAMES.worldsDir(root), setDir = NAMES.setDir(root, set), manifestFile = join(setDir, NAMES.manifest(set));
  const pre = pathRules(manifestFile, set); if (pre.length) throw new Error(pre.join('; '));
  // staging: a root the game never reads (the s3 harness installs it later with the game closed), so a running game is no reason to refuse
  if (o.staging) { const why = stagingProblem(root, o.liveRoot ?? liveUserRoot(), o.gameWorlds); if (why) throw new Error(`--staging: ${why}; stage elsewhere`); }
  else refuseIfBusy(o.processes ?? TEST.processes);
  const d = readRegion(readFileSync(src)), S = d.S, N = S / g, w = d.w;
  if (S % g) throw new Error(`world ${S} m is not a multiple of the ${g} m grid`);
  if (d.origin[0] !== 0 || d.origin[1] !== 0) throw new Error(`world origin ${d.origin}: must be 0, 0`);
  // docs/027 rule 8: never overwrite; every name new in both world folders, and no manifest of that set yet
  const targets = Array.from({ length: N * N }, (_, i) => NAMES.region(set, i % N, Math.floor(i / N)));
  const exists = [manifestFile, ...targets.flatMap(t => [join(worldsDir, t), ...(o.gameWorlds ? [join(o.gameWorlds, t)] : [])])].filter(p => existsSync(p));
  if (exists.length) throw new Error(`refusing to overwrite: ${exists.join(', ')} already exist (docs/027 rule 8)`);
  log.push(`split ${S} m into ${N} x ${N} regions of ${g} m; targets new; docs/027 path rules pass`);
  // lots and their resources
  const lotHome = new Map<bigint, [number, number]>(); for (const l of d.lots) lotHome.set(l.id, lotRegion(l, g));
  const layerInst = new Set<bigint>(w.res.filter(r => r.type === T_LAYERHDR).map(r => r.instance));
  // pieces: each to one region; one crossing a seam refuses the split
  const pieceHome = new Map<number, string>();
  if (d.roads) {
    const r = d.roads, base = r.nodes[0].length + r.nodes[1].length;
    [...r.pieces[0], ...r.pieces[1]].forEach((p, i) => {
      const xs = [p.pts[0], p.pts[2], p.pts[4], p.pts[6]], zs = [p.pts[1], p.pts[3], p.pts[5], p.pts[7]];
      const c = Math.floor((Math.min(...xs) + E) / g), rr = Math.floor((Math.min(...zs) + E) / g);
      if (Math.max(...xs) > (c + 1) * g + E || Math.max(...zs) > (rr + 1) * g + E) throw new Error(`road piece ${base + i + 1} at ${xs[0].toFixed(1)}, ${zs[0].toFixed(1)} crosses a seam: end it in a junction on the seam (a gate)`);
      pieceHome.set(base + i + 1, `${c},${rr}`);
    });
  }
  const isDone = new Set([T.layer, T.desc, T.height, T.R, T.cells, T.wtxt, T.blend, T.blend0, T.cellA, T.cellB, T_ROAD]);
  const whole = new Map<string, number>();
  mkdirSync(worldsDir, { recursive: true }); mkdirSync(setDir, { recursive: true });
  const entries: RegionEntry[] = [], data = new Map<string, RegionData>();
  for (let rr = 0; rr < N; rr++) for (let c = 0; c < N; c++) {
    const x0 = c * g, z0 = rr * g, main = c === 0 && rr === 0, res: any[] = [];
    const mk = (r: any, data: Buffer, instance = r.instance) => ({ type: r.type, group: r.group, instance, data });
    for (const r of w.res) {
      const t = r.type;
      if (t === T.layer) { const b = Buffer.from(w.body(r)); b.writeUInt32LE(g, 10); b.writeUInt32LE(g, 14); res.push(mk(r, b)); }
      else if (t === T.desc) { const b = Buffer.from(w.body(r)); b.writeUInt32LE(g, 28); b.writeUInt32LE(g, 32); res.push(mk(r, b)); }
      else if (t === T.height && r.instance === 1n) {
        const n = g + 1, b = Buffer.alloc(20 + n * n * 2); d.hdr.copy(b); b.writeUInt32LE(n, 0); b.writeUInt32LE(n, 4);
        for (let z = 0; z < n; z++) for (let x = 0; x < n; x++) b.writeUInt16LE(d.hs[(z0 + z) * (S + 1) + x0 + x], 20 + (z * n + x) * 2);
        res.push(mk(r, b));
      } else if (t === T.R && r.instance === 1n) res.push(mk(r, emptyR(rt.parse(w.body(r)).version, g)));
      else if (t === T.cells && r.instance === 1n) res.push(mk(r, wg.growCellList(w.body(r), g)));
      else if (t === T.grid4 && r.instance === 1n) res.push(mk(r, cropGrid4(w.body(r), S, x0, z0, g)));
      else if (t === T.wtxt && r.instance === 1n) res.push(mk(r, cropWtxt(w.body(r), x0, z0, g)));
      else if ((t === T.blend || t === T.blend0) && r.instance === 1n) res.push(mk(r, writeBlend(cropBlend(parseBlend(w.body(r), t), x0, z0, g), t)));
      else if (t === T_ROAD && r.instance === 1n) res.push(mk(r, wsWriteRoads(cropRoads(d.roads!, c, rr, g, pieceHome))));
      else if (t === T.cellA || t === T.cellB) {
        const lo = Number(r.instance & 0xffffffffn), x = lo & 0xffff, z = lo >>> 16;
        if (x < x0 || z < z0 || x >= x0 + g || z >= z0 + g) continue;
        const ni = (r.instance >> 32n << 32n) | BigInt((((z - z0) << 16) | (x - x0)) >>> 0), b = Buffer.from(w.body(r));
        if (t === T.cellA && b.length >= 24 && b.readUInt32LE(20) === lo) b.writeUInt32LE(Number(ni & 0xffffffffn), 20);
        res.push(mk(r, b, ni));
      } else if (lotHome.has(r.instance)) {
        const [lc, lr] = lotHome.get(r.instance)!; if (lc !== c || lr !== rr) continue;
        res.push(t === T_LOT ? mk(r, moveLot(w.body(r), -x0, -z0)) : t === T_OBJDATA && (x0 || z0) ? mk(r, shiftObjectList(w.body(r), -x0, 0, -z0).data) : r);
      } else if (layerInst.has(r.instance)) {
        if (t === T_LAYERHDR) res.push(mk(r, editLayerHeader(w.body(r), id => !lotHome.has(id) || lotHome.get(id)!.join() === `${c},${rr}`)));
        else if (main || (t !== T_OBJDATA && t !== T_LAYEROBJ)) res.push(r);
      } else if (!isDone.has(t) || r.instance !== 1n) { res.push(r); if (main) whole.set(hex(t, 8), (whole.get(hex(t, 8)) ?? 0) + 1); }
    }
    const file = join(worldsDir, NAMES.region(set, c, rr)), pkg = dbpf.writePackage(res);
    put(file, pkg, setDir, [o.gameWorlds]);
    const rd = readRegion(pkg); data.set(`${c},${rr}`, rd);
    entries.push(stampRegion(file, rd, c, rr));
    log.push(`${NAMES.region(set, c, rr)}: ${res.length} resources, ${(pkg.length / 1048576).toFixed(1)} MB, lots ${rd.lots.length}, road junctions ${rd.roads?.nodes[0].length ?? 0}`);
  }
  log.push(`carried whole into every region (not cut): ${[...whole].map(([k, v]) => `${k} x${v}`).join(', ') || 'none'}`);
  let undecoded = 0; const layerOut = w.res.filter(r => r.type === T_OBJDATA && layerInst.has(r.instance))
    .flatMap(r => { try { return rootsXZ(parseObjectList(w.body(r))); } catch { undecoded++; return []; } }).filter(o => o.x < 0 || o.z < 0 || o.x > g || o.z > g).length;
  log.push(`layer object data (0x4D1A5589, 0x04A4D951, 0x05ED1226) kept in the main region only (${layerOut} placed objects lie outside its square${undecoded ? `, ${undecoded} lists not decoded` : ''}); lot object lists moved with their lots; routing R written empty in every region (stale until the CAW routing job)`);
  const manifest: Manifest = { set, formatVersion: FORMAT_VERSION, toolVersion: TOOL_VERSION, gridM: g, heightScale: d.scale, maxHeightM: d.maxH, seaLevelM: o.sea ?? 0,
    saveUsesSet: false, regions: entries, seams: seamsOf(entries, data), palette: d.keys.map((key, layer) => ({ key, layer })), blocks: [], ids: setIds(entries), ...(o.layoutHash ? { layoutHash: o.layoutHash } : {}) };
  const bad = setRules(manifestFile, manifest); if (bad.length) throw new Error(`split output breaks docs/027: ${bad.join('; ')}`);
  writeManifest(manifestFile, manifest);
  log.push(`manifest ${NAMES.manifest(set)}: ${entries.length} regions, ${manifest.seams.length} seams, ${manifest.seams.reduce((s, x) => s + x.gates.length, 0)} gates, ${manifest.palette.length} palette layers, ${manifest.ids.lots} lots`);
  return { manifest, log };
}

// ---- repair (docs/022 §5.2)
export type RepairOpts = { band?: number; slope?: number; saveUsesSet?: boolean; noSaveUsesSet?: boolean; gameWorlds?: string; processes?: string[]; crashAfterWrites?: number };
export function repair(manifestFile: string, o: RepairOpts = {}): { manifest: Manifest; log: string[]; written: string[]; refused: Record<string, string> } {
  const band = o.band ?? 96, slope = o.slope ?? 0.5, m = readManifest(manifestFile), log: string[] = [], refused: Record<string, string> = {};
  const setDir = dirname(manifestFile), root = NAMES.rootOfManifest(manifestFile);
  refuseIfBusy(o.processes ?? TEST.processes);
  const pre = setRules(manifestFile, m, o.gameWorlds); if (pre.length) throw new Error(`set breaks docs/027, nothing repaired: ${pre.join('; ')}`);
  log.push('docs/027 set rules: pass');
  let saveUnknown: string | undefined;
  // does a save use the set: the flag, then the manifest (sticky), then a scan of Saves\*.sims3
  if (o.saveUsesSet) { m.saveUsesSet = true; log.push('save use: set by --save-uses-set'); }
  else if (m.saveUsesSet) log.push('save use: yes (manifest)');
  else { const s = scanSaves(root, m.regions.map(e => e.file));
    if (s.uses) { m.saveUsesSet = true; log.push(`save use: yes, ${s.why}`); } else if (s.uses === false) log.push(`save use: no, ${s.why}`);
    else log.push(`save use: unknown (${s.why})${o.noSaveUsesSet ? ', --no-save-uses-set given: treated as no' : '; lot ids will not be re-keyed'}`);
    if (s.uses === undefined && !o.noSaveUsesSet) saveUnknown = s.why; }
  const key = (e: { x: number; z: number }) => `${e.x},${e.z}`, data = new Map<string, RegionData>(), changed = new Map<string, Set<'h' | 'roads' | 'ids'>>();
  const order = [...m.regions].sort((a, b) => a.x + a.z - b.x - b.z || a.z - b.z), wasPending = new Set(m.regions.filter(e => e.pending).map(key));
  if (wasPending.size) log.push(`an earlier repair stopped mid-write: ${[...wasPending].join(' ')} pending, their routing stays stale`);
  const refuse = (e: RegionEntry, why: string) => { refused[key(e)] = why; data.delete(key(e)); log.push(`REFUSED ${e.file}: ${why}; region left closed`); };
  for (const e of order) {
    const f = findWorld(manifestFile, e.file, o.gameWorlds).path;
    if (!existsSync(f)) { refuse(e, 'file missing'); continue; }
    let d: RegionData; try { d = readRegion(readFileSync(f)); } catch (err) { refuse(e, `unreadable: ${(err as Error).message}`); continue; }
    if (d.S !== m.gridM || d.origin[0] || d.origin[1]) { refuse(e, `size ${d.S} m / origin ${d.origin} differs from the set (${m.gridM} m, 0, 0)`); continue; }
    if (d.scale !== m.heightScale || d.maxH !== m.maxHeightM) { refuse(e, `height scale ${d.scale} / max height ${d.maxH} m differ from the set (${m.heightScale}, ${m.maxHeightM} m)`); continue; }
    if (d.keys.length > RULES.maxLayers || (d.S / 16) ** 2 > RULES.maxTiles) { refuse(e, `paint ${d.keys.length} layers / ${(d.S / 16) ** 2} tiles over the limits (${RULES.maxLayers}, ${RULES.maxTiles})`); continue; }
    data.set(key(e), d); changed.set(key(e), new Set());
  }
  if (refused['0,0']) throw new Error(`main region refused (${refused['0,0']}): nothing to repair against`);
  log.push(`read ${data.size} of ${m.regions.length} regions`);
  // 1. ids set-wide, before any height work: a lot clash is re-keyed in the later region while no save uses the set
  const seen = new Map<string, string>();
  for (const e of order) {
    const d = data.get(key(e)); if (!d) continue;
    const obj = d.objectIds.map(i => hex(i)).find(i => seen.has(i));
    if (obj) { refuse(e, `object id ${obj} also in ${seen.get(obj)} (object data not decoded: no re-key)`); continue; }
    const clash = d.lots.filter(l => seen.has(hex(l.id)));
    if (clash.length && m.saveUsesSet) { refuse(e, `lot id ${hex(clash[0].id)} also in ${seen.get(hex(clash[0].id))} and a save uses the set`); continue; }
    if (clash.length && saveUnknown) { refuse(e, `lot id ${hex(clash[0].id)} also in ${seen.get(hex(clash[0].id))}; save use unknown (${saveUnknown}), pass --no-save-uses-set to re-key`); continue; }
    for (const l of clash) {
      let nid = dbpf.fnv64(`${m.set}:${e.x}:${e.z}:${hex(l.id)}`) as bigint; while (seen.has(hex(nid)) || d.lots.some(x => x.id === nid)) nid = dbpf.fnv64(hex(nid));
      const old = l.id; for (const r of d.w.res) if (r.instance === old) r.instance = nid;
      for (const r of d.w.res) if (r.type === T_LAYERHDR) setBody(r, editLayerHeader(d.w.body(r), () => true, id => (id === old ? nid : id)));
      log.push(`${e.file}: lot id ${hex(old)} clashed with ${seen.get(hex(old))}: re-keyed to ${hex(nid)}`); l.id = nid; changed.get(key(e))!.add('ids');
    }
    for (const i of [...d.lots.map(l => hex(l.id)), ...d.objectIds.map(x => hex(x))]) seen.set(i, e.file);
  }
  log.push(`ids: ${seen.size} lot and object ids checked set-wide`);
  // 2. seam heights: owner rows copied, the non-owner blended (band, slope cap), the band stops at a lot
  const fall = (t: number) => 1 - t * t * (3 - 2 * t);
  for (const e of order) {
    const d = data.get(key(e)); if (!d || isMainAt(e)) continue;
    const n = d.S + 1, S = d.S, delta = new Float64Array(n * n), stamps: [Side, Uint16Array][] = [];
    for (const side of ['xMin', 'zMin'] as Side[]) {
      const oe = side === 'xMin' ? `${e.x - 1},${e.z}` : `${e.x},${e.z - 1}`, od = data.get(oe);
      if (!m.regions.some(r => key(r) === oe)) continue;
      if (!od) { log.push(`${e.file} ${side}: owner ${oe} closed, seam left as is`); continue; }
      const own = edgeRow(od, side === 'xMin' ? 'xMax' : 'zMax'), mine = edgeRow(d, side); stamps.push([side, own]);
      const idx = (line: number, dd: number) => (side === 'xMin' ? line * n + dd : dd * n + line), limit = new Array<number>(n).fill(S >> 1);
      for (const l of d.lots) for (const [px, pz] of lotPoints(l)) { const line = Math.round(side === 'xMin' ? pz : px), dep = Math.floor(side === 'xMin' ? px : pz); for (let k = line - 1; k <= line + 1; k++) if (k >= 0 && k < n) limit[k] = Math.min(limit[k], Math.max(0, dep)); }
      for (let line = 0; line < n; line++) {
        const diff = (own[line] - mine[line]) * d.scale; if (!diff) continue;
        const B = Math.min(limit[line], S >> 1, Math.max(band, Math.ceil(1.5 * Math.abs(diff) / slope)));
        for (let dd = 0; dd < B; dd++) delta[idx(line, dd)] += diff * fall(dd / B);
      }
    }
    if (!stamps.length) continue;
    const before = Uint16Array.from(d.hs);
    for (let i = 0; i < delta.length; i++) if (delta[i]) d.hs[i] = Math.min(65535, Math.max(0, d.hs[i] + Math.round(delta[i] / d.scale)));
    for (const [side, own] of stamps) for (let line = 0; line < n; line++) d.hs[side === 'xMin' ? line * n : line] = own[line];
    let worst = 0, worstLot = '';
    for (const l of d.lots) for (const [px, pz] of lotPoints(l)) { const i = Math.min(S, Math.max(0, Math.round(pz))) * n + Math.min(S, Math.max(0, Math.round(px))), mv = Math.abs(d.hs[i] - before[i]) * d.scale; if (mv > worst) { worst = mv; worstLot = l.name; } }
    if (worst > LOT_MOVE) { refuse(e, `the seam blend would move terrain under lot "${worstLot}" by ${worst.toFixed(2)} m (limit ${LOT_MOVE} m)`); continue; }
    if (d.hs.some((v, i) => v !== before[i])) { changed.get(key(e))!.add('h'); log.push(`${e.file}: seam heights moved to the owner (${d.hs.reduce((s, v, i) => s + (v !== before[i] ? 1 : 0), 0)} samples)`); }
  }
  // 3. gates: pair road ends within 1 m, snap the non-owner's end; an end with no partner closes the gate (logged)
  for (const e of order) {
    const d = data.get(key(e)); if (!d || isMainAt(e)) continue;
    for (const side of ['xMin', 'zMin'] as Side[]) {
      const od = data.get(side === 'xMin' ? `${e.x - 1},${e.z}` : `${e.x},${e.z - 1}`); if (!od) continue;
      const own = gatesOf(od, side === 'xMin' ? 'xMax' : 'zMax'), mine = gatesOf(d, side), used = new Set<number>();
      for (const g of own) {
        const m2 = mine.filter(x => !used.has(x.junction) && x.kind === g.kind && Math.abs(x.offsetM - g.offsetM) <= GATE_PAIR).sort((a, b) => Math.abs(a.offsetM - g.offsetM) - Math.abs(b.offsetM - g.offsetM))[0];
        if (!m2) { log.push(`${e.file} ${side}: gate at ${g.offsetM.toFixed(2)} m (${g.kind}) has no partner: closed`); continue; }
        used.add(m2.junction);
        const nd = d.roads!.nodes[0][m2.junction - 1], nx = side === 'xMin' ? 0 : g.offsetM, nz = side === 'xMin' ? g.offsetM : 0;
        if (nd.x === nx && nd.z === nz) continue;
        for (const p of [...d.roads!.pieces[0], ...d.roads!.pieces[1]]) for (let q = 0; q < 8; q += 2) if (Math.abs(p.pts[q] - nd.x) < 0.01 && Math.abs(p.pts[q + 1] - nd.z) < 0.01) { p.pts[q] = nx; p.pts[q + 1] = nz; }
        log.push(`${e.file} ${side}: gate snapped ${m2.offsetM.toFixed(2)} -> ${g.offsetM.toFixed(2)} m`);
        nd.x = nx; nd.z = nz; changed.get(key(e))!.add('roads');
      }
      for (const x of mine) if (!used.has(x.junction)) log.push(`${e.file} ${side}: road end at ${x.offsetM.toFixed(2)} m (${x.kind}) has no partner: gate closed`);
    }
  }
  // 4. palette: set-wide union, new keys appended (logged)
  for (const e of order) { const d = data.get(key(e)); if (!d) continue; for (const k of d.keys) if (!m.palette.some(p => p.key === k)) { m.palette.push({ key: k, layer: m.palette.length }); log.push(`${e.file}: texture ${k} added to the palette as layer ${m.palette.length - 1}`); } }
  if (m.palette.length > RULES.maxLayers) log.push(`palette ${m.palette.length} layers: over ${RULES.maxLayers}, a block of these regions cannot be built`);
  // 5. write: manifest first with the touched regions pending, then the regions (never the main world, never under
  //    Saves or in the game's Worlds folder), then the final manifest. A rerun after a crash sees pending.
  const written: string[] = [], touched = m.regions.filter(e => changed.get(key(e))?.size);
  if (touched.length) { for (const e of touched) e.pending = true; writeManifest(manifestFile, m); log.push(`manifest: ${touched.map(e => e.file).join(', ')} marked pending before writing`); }
  const mainFile = NAMES.region(m.set, 0, 0);
  m.regions = m.regions.map(e => {
    const d = data.get(key(e)); if (!d) return { ...e, closed: refused[key(e)] ?? e.closed };
    const ch = changed.get(key(e))!, f = findWorld(manifestFile, e.file, o.gameWorlds).path;
    if (ch.size) {
      if (isMainAt(e) || e.file.toLowerCase() === mainFile.toLowerCase()) throw new Error(`internal: repair would write the main world ${e.file}`);
      if (o.crashAfterWrites !== undefined && written.length >= o.crashAfterWrites) throw new Error('self-check: simulated crash mid-write');
      const n = d.S + 1, hb = Buffer.alloc(20 + n * n * 2); d.hdr.copy(hb); for (let i = 0; i < d.hs.length; i++) hb.writeUInt16LE(d.hs[i], 20 + i * 2);
      setBody(need(d.w, T.height), hb);
      if (ch.has('roads')) setBody(need(d.w, T_ROAD), wsWriteRoads(d.roads!));
      put(f, dbpf.writePackage(d.w.res), setDir, [o.gameWorlds]); written.push(e.file); log.push(`${e.file}: written`);
    }
    const stale = ch.has('h') || ch.has('roads') || wasPending.has(key(e));
    const s = stampRegion(f, d, e.x, e.z, { rev: e.rev + (ch.size || wasPending.has(key(e)) ? 1 : 0), routing: stale ? 'stale' : e.routing });
    if (ch.size || wasPending.has(key(e))) log.push(`${e.file}: rev ${s.rev}, routing ${s.routing}${stale ? ' (CAW routing job)' : ''}`);
    return s;
  });
  m.seams = seamsOf(m.regions.filter(e => data.has(key(e))), data).concat(m.seams.filter(s => !data.has(s.a.join()) || !data.has(s.b.join())));
  m.ids = setIds(m.regions); m.toolVersion = TOOL_VERSION;
  if (m.blocks.length) log.push(`${m.blocks.length} block(s) listed: rebuild of blocks and proxies is not built yet`);
  writeManifest(manifestFile, m); log.push(`manifest restamped: ${written.length} written, ${Object.keys(refused).length} refused`);
  return { manifest: m, log, written, refused };
}

// ---- check (docs/022 §5.1): size and time, then hash, then edge hashes. Never refuses the main world.
export type CheckResult = { x: number; z: number; file: string; result: 'ok' | 'drift-logged' | 'closed'; reasons: string[]; now?: { sha256: string; edges: Record<Side, Edge> } };
// o.layout: the layout hash the set must have (grid.json of its stitch); any other or none refuses the set (fail safe).
export function checkSet(manifestFile: string, o: { gameWorlds?: string; layout?: string } = {}): { mainOnly: boolean; refused: boolean; setErrors: string[]; regions: CheckResult[]; note?: string; notes: string[] } {
  let m: Manifest; try { m = readManifest(manifestFile); } catch (err) { return { mainOnly: true, refused: false, setErrors: [], regions: [], note: `manifest missing or unreadable: ${(err as Error).message}`, notes: [] }; }
  const key = (e: { x: number; z: number }) => `${e.x},${e.z}`;
  const out = new Map<string, CheckResult>(), now = new Map<string, { e: RegionEntry; d: RegionData }>();
  for (const e of m.regions) {
    const f = findWorld(manifestFile, e.file, o.gameWorlds).path, r: CheckResult = { x: e.x, z: e.z, file: e.file, result: 'ok', reasons: [] }; out.set(key(e), r);
    if (e.closed) { r.result = 'closed'; r.reasons.push(`repair refused: ${e.closed}`); }
    if (e.pending && !isMainAt(e)) { r.result = 'closed'; r.reasons.push('repair stopped mid-write: rerun repair'); }
    if (!existsSync(f)) { r.result = 'closed'; r.reasons.push('file missing'); continue; }
    const st = statSync(f); if (st.size === e.bytes && st.mtimeMs === e.mtimeMs) continue;
    const buf = readFileSync(f), h = sha(buf); if (h === e.sha256) { r.reasons.push('time changed, contents equal'); continue; }
    let d: RegionData; try { d = readRegion(buf); } catch (err) { r.result = 'closed'; r.reasons.push(`unreadable: ${(err as Error).message}`); continue; }
    if (d.S !== m.gridM || d.scale !== m.heightScale || d.maxH !== m.maxHeightM || d.origin[0] || d.origin[1]) { r.result = 'closed'; r.reasons.push(`size ${d.S} m / scale ${d.scale} / max height ${d.maxH} m / origin differ from the set`); }
    const c = { ...e, sha256: h, edges: edgesOf(d), lotIds: idList(d.lots.map(l => l.id)), objectIds: idList(d.objectIds) };
    now.set(key(e), { e: c, d });
    if (r.result !== 'closed') { r.result = 'drift-logged'; r.reasons.push('file changed'); }
    r.now = { sha256: h, edges: c.edges };
  }
  const cur = (e: RegionEntry) => now.get(key(e))?.e ?? e, byKey = new Map(m.regions.map(e => [key(e), e]));
  // an unequal seam closes its non-owner side: the owner is the low side, so the main world is never closed
  const close = (k: string, why: string) => { const r = out.get(k)!; if (isMainAt(byKey.get(k)!)) { r.reasons.push(`not closed (main): ${why}`); return; } r.result = 'closed'; r.reasons.push(why); };
  for (const s of m.seams) {
    const a = byKey.get(s.a.join()), b = byKey.get(s.b.join()); if (!a || !b || (!now.has(key(a)) && !now.has(key(b)))) continue;
    const other = key(a) === s.owner.join() ? b : a, sa = `${s.axis}Max` as Side, sb = `${s.axis}Min` as Side, name = `${key(a)}|${key(b)}`;
    if (cur(a).edges[sa].h !== cur(b).edges[sb].h) close(key(other), `seam ${name} differs in height`);
    for (const [e, side] of [[a, sa], [b, sb]] as const) {
      const d = now.get(key(e))?.d; if (!d) continue;
      const gs = gatesOf(d, side);
      for (const g of s.gates) if (!gs.some(x => x.kind === g.kind && Math.abs(x.offsetM - g.offsetM) <= 0.01)) close(key(other), `gate at ${g.offsetM.toFixed(2)} m on seam ${name} lost its pair`);
    }
  }
  for (const [k, { e: c }] of now) for (const o of m.regions) {
    if (key(o) === k) continue;
    const ids = new Set([...cur(o).lotIds, ...cur(o).objectIds]), hit = [...c.lotIds, ...c.objectIds].find(i => ids.has(i));
    if (hit) close(isMainAt(c) ? key(o) : k, `id ${hit} also in ${isMainAt(c) ? c.file : o.file}`);
  }
  // creator rules (docs/047 CW-6). Per region, on the files read above (changed since their stamp): no lot leaves the square
  // (a lot never crosses a seam, docs/022 §4), no CAW stand-in layer left in (docs/047 §3.2). Set-wide: the paint palette fits
  // one EA world's 1-byte layer index when a block is listed (H-6), region size fits CAW's routing build (H-3).
  const notes: string[] = [], creatorErrors: string[] = [];
  for (const [k, { d }] of now) {
    const out = d.lots.find(l => lotPoints(l).some(([px, pz]) => px < 0 || pz < 0 || px > d.S || pz > d.S));
    if (out) close(k, `lot "${out.name}" leaves the ${d.S} m square (a lot never crosses a seam, docs/022 §4)`);
    const tr = standinTraces(d.w); if (tr.length) close(k, `CAW stand-in layer left in the region (${tr.join('; ')}): tools/caw/region-chain.ts post-save strips it`);
  }
  const keys = new Set([...m.palette.map(p => p.key), ...[...now.values()].flatMap(x => x.d.keys)]);
  if (keys.size > RULES.maxLayers) (m.blocks.length ? creatorErrors : notes).push(`${keys.size} distinct paint textures across the set, over ${RULES.maxLayers}: no block (one EA world) of these regions can be built (1-byte layer index, docs/005; docs/047 H-6)`);
  if (m.gridM > 4096) creatorErrors.push(`regions of ${m.gridM} m: CAW cannot rebuild their routing (the 14-bit portal chunk wraps past 4096 m, docs/047 §1.4)`);
  const stale = m.regions.filter(e => e.routing === 'stale').map(e => e.file);
  if (stale.length) notes.push(`routing stale in ${stale.join(', ')}: run the CAW routing job (tools/caw/region-chain.ts post-save writes it)`);
  // a set that breaks docs/027 is refused: every region closed (the main world still loads, it is never refused)
  const lw = layoutDiffers(o.layout, m.layoutHash), setErrors = [...setRules(manifestFile, m, o.gameWorlds), ...creatorErrors, ...(lw ? [lw] : [])];
  if (setErrors.length) for (const e of m.regions) { const r = out.get(key(e))!; if (isMainAt(e)) r.reasons.push('set refused (docs/027)'); else { r.result = 'closed'; r.reasons.push('set refused (docs/027)'); } }
  return { mainOnly: false, refused: setErrors.length > 0, setErrors, regions: [...out.values()], notes };
}

// ---- self-checks: synthetic worlds only
const u32b = (...v: number[]) => { const b = Buffer.alloc(v.length * 4); v.forEach((x, i) => b.writeUInt32LE(x >>> 0, i * 4)); return b; };
const f32b = (...v: number[]) => { const b = Buffer.alloc(v.length * 4); v.forEach((x, i) => b.writeFloatLE(x, i * 4)); return b; };
const u64b = (v: bigint) => { const b = Buffer.alloc(8); b.writeBigUInt64LE(v); return b; };
const strb = (s: string) => Buffer.concat([u32b(s.length), Buffer.from(s, 'utf16le')]);
type SynthLot = { name: string; x: number; z: number; sx: number; sz: number; id: bigint };
type SynthOpts = { size: number; h?: (x: number, z: number) => number; lots?: SynthLot[]; roads?: Roads; keys?: bigint[]; objects?: bigint[]; origin?: [number, number]; layerName?: string; objectName?: string };
const SCALE = 1 / 64; // 1/64 m per sample: exact in f32
export function synthWorld(o: SynthOpts): Buffer {
  const S = o.size, n = S + 1, res: any[] = [], r = (type: number, data: Buffer, instance = 1n, group = 0) => res.push({ type, group, instance, data });
  const bnd = Buffer.alloc(39); bnd.writeUInt16LE(14); bnd.writeFloatLE(o.origin?.[0] ?? 0, 2); bnd.writeFloatLE(o.origin?.[1] ?? 0, 6); bnd.writeUInt32LE(S, 10); bnd.writeUInt32LE(S, 14); r(T.layer, bnd);
  const hm = Buffer.alloc(20 + n * n * 2); hm.writeUInt32LE(n, 0); hm.writeUInt32LE(n, 4); hm.writeFloatLE(SCALE, 8); hm.writeFloatLE(1, 12); hm.writeUInt32LE(1, 16);
  for (let z = 0; z < n; z++) for (let x = 0; x < n; x++) hm.writeUInt16LE(Math.round((o.h?.(x, z) ?? 10) / SCALE), 20 + (z * n + x) * 2);
  r(T.height, hm);
  const keys = o.keys ?? [5n, 6n], cells: Buffer[] = [];
  for (let z = 0; z < S; z += 256) for (let x = 0; x < S; x += 256) cells.push(Buffer.concat([u32b(33, x, z, 256, 256), f32b(x + 128, z + 128), u32b(1), Buffer.from([0]), u32b(0)]));
  r(T.wtxt, Buffer.concat([u32b(12), Buffer.alloc(2), u32b(S, S, 1, 300, keys.length), ...keys.map(k => Buffer.concat([u32b(0x00b2d882, 0), u64b(k), strb('t' + k)])), u32b(0), u32b(cells.length), ...cells]));
  const Tn = S / 16, base = new Map<number, Tile>(); for (let i = 0; i < Tn * Tn; i++) base.set(i, 255);
  r(T.blend, writeBlend({ w: S, h: S, layers: [base, new Map<number, Tile>([[Tn * 3 + Tn - 1, Buffer.alloc(256, 9)], [Tn * 3 + Tn / 2, 40]]), ...keys.slice(2).map(() => new Map<number, Tile>([[0, 1]]))] }, T.blend));
  r(T.blend0, writeBlend({ w: S, h: S, layers: [new Map<number, Tile>([[0, 128]])] }, T.blend0));
  r(T_ROAD, wsWriteRoads(o.roads ?? { nodes: [[], []], pieces: [[], []], refs: [], types: [] }));
  r(T.R, emptyR(2, S)); r(T.cells, Buffer.concat([u32b(2, 0, (S / 256) ** 2), Buffer.alloc((S / 256) ** 2 * 8), Buffer.alloc(8)]));
  const g4 = Buffer.alloc(16 + (S / 4) ** 2 * 5); g4.writeUInt32LE(1); g4.writeUInt32LE(S, 4); g4.writeUInt32LE(S, 8); for (let i = 0; i < (S / 4) ** 2; i++) g4.writeUInt32LE(0x80000000 + (i % 7), 16 + i * 4); r(T.grid4, g4);
  for (let z = 0; z < S; z += 256) for (let x = 0; x < S; x += 256) { const lo = ((z << 16) | x) >>> 0; r(T.cellA, Buffer.concat([Buffer.alloc(20), u32b(lo)]), BigInt(lo), 1); r(T.cellB, Buffer.alloc(4), (1n << 48n) | BigInt(lo), 1); }
  const lots = o.lots ?? [];
  for (const l of lots) { r(T_LOT, Buffer.concat([Buffer.alloc(26), strb(l.name), strb(''), strb(''), f32b(l.x, 10, l.z, 0), u32b(l.sx, l.sz)]), l.id); r(0x0563919e, Buffer.from('lotpart'), l.id); }
  const L = 0x77n; r(T_LAYERHDR, Buffer.concat([Buffer.from([4, 0]), strb(o.layerName ?? 'Lay'), u32b(lots.length), ...lots.map(l => Buffer.concat([u64b(l.id), u32b(1)]))]), L);
  r(T_LAYEROBJ, Buffer.concat([u32b((o.objects ?? [900n]).length), ...(o.objects ?? [900n]).map(i => Buffer.concat([u64b(i), strb(o.objectName ?? 'obj')]))]), L);
  r(T_OBJDATA, Buffer.from('objdata'), L); r(0x0498da7e, Buffer.from('world-level'), 1n, 1);
  return dbpf.writePackage(res);
}
const rtype = (name: string) => Buffer.concat([strb(name), ...Array.from({ length: 7 }, () => Buffer.concat([Buffer.alloc(40), strb(''), strb('')]))]);
// Synthetic road: junction J on the x seam at (S/2, zj), piece P1 west of it, piece P2 east; plus a lone junction east.
const seamRoad = (S: number, zj: number, crossing = false): Roads => ({
  nodes: [[{ x: S / 2, z: zj, a: 0, kind: 1, links: [{ slot: 0, id: 3, flag: 0 }, { slot: 1, id: 4, flag: 0 }] }, { x: S / 2 + 100, z: zj, a: 0, kind: 1, links: [{ slot: 0, id: 4, flag: 0 }] }], []],
  pieces: [[{ pts: crossing ? [S / 2 - 40, zj, S / 2 - 10, zj, S / 2 + 10, zj, S / 2 + 40, zj] : [S / 2 - 40, zj, S / 2 - 30, zj, S / 2 - 10, zj, S / 2, zj], kind: 1, b: 0, links: [{ slot: 0, id: 1, flag: 0 }] },
    { pts: [S / 2, zj, S / 2 + 30, zj, S / 2 + 60, zj, S / 2 + 100, zj], kind: 1, b: 0, links: [{ slot: 0, id: 1, flag: 0 }, { slot: 1, id: 2, flag: 0 }] }], []],
  refs: [{ id: 4, obj: 5n, f: 0 }], types: [rtype('asphalt')] });
export const mutate = (f: string, fn: (w: World, d: RegionData) => void) => {
  const d = readRegion(readFileSync(f)); fn(d.w, d);
  const n = d.S + 1, hb = Buffer.alloc(20 + n * n * 2); d.hdr.copy(hb); for (let i = 0; i < d.hs.length; i++) hb.writeUInt16LE(d.hs[i], 20 + i * 2);
  setBody(need(d.w, T.height), hb); if (d.roads) setBody(need(d.w, T_ROAD), wsWriteRoads(d.roads));
  put(f, dbpf.writePackage(d.w.res), dirname(f));
};
export const results = (c: ReturnType<typeof checkSet>) => Object.fromEntries(c.regions.map(r => [`${r.x},${r.z}`, r.result]));

export function selfCheckNames() {
  assert.equal(NAMES.region('Atlas1', 1, 0), 'Atlas1_r01_00.world'); assert.equal(NAMES.region('Atlas1', 0, 0), 'Atlas1.world'); assert.equal(NAMES.manifest('Atlas1'), 'Atlas1.atlas.json');
  const cases: [string, string[] | null][] = [['Atlas1_r01_00.world', ['Atlas1', '01', '00']], ['my_set_r12_103.WORLD', ['my_set', '12', '103']], ['Atlas1_r1_00.world', null], ['Atlas1_r01_00.world.tmp', null], ['Atlas1.atlas.json', null]];
  for (const [s, want] of cases) assert.deepEqual(s.match(NAMES.regionRe)?.slice(1) ?? null, want, s);
  for (const [s, hit] of [['Atlas1 (2).world', true], ['Atlas1(13).WORLD', true], ['Atlas1.world', false], ['Atlas1_r01_00.world', false], ['A(x).world', false]] as const) assert.equal(NAMES.copySuffixRe.test(s), hit, s);
  const setDir = ['C:', 'U', 'Documents', 'Electronic Arts', 'The Sims 3', 'ts3native', 'atlas', 'sets', 'Atlas1', 'Atlas1.atlas.json'];
  assert.deepEqual(setDir.join('\\').match(NAMES.setDirRe)?.slice(1), ['Atlas1', 'Atlas1']); assert.deepEqual(setDir.join('/').match(NAMES.setDirRe)?.slice(1), ['Atlas1', 'Atlas1']);
  assert.equal('C:/x/ts3native/atlas/Atlas1/Atlas1.atlas.json'.match(NAMES.setDirRe), null);
  for (const [n, want] of [['Syn_r01_00_0x0000abcd.nhd', 'Syn_r01_00'], ['Syn_0xDEADBEEF.NHD', 'Syn'], ['Syn_0x123.nhd', null], ['Syn_0x0000abcd.nhd.bak', null], ['Meta.data', null]] as const) assert.equal(n.match(NAMES.nhdRe)?.[1] ?? null, want, n);
  for (const [p, hit] of [['TS3W.exe', true], ['ts3.EXE', true], ['CAW.exe', true], ['AtlasCawHost.exe', true], ['TS3Wrap.exe', false], ['ts3wrap.exe', false], ['NotCAW.exe', false]] as const) assert.equal(NAMES.busyRe.test(p), hit, p);
  assert.throws(() => refuseIfBusy(['explorer.exe', 'TS3W.exe']), /refusing while TS3W\.exe runs/); refuseIfBusy(['explorer.exe', 'TS3Wrap.exe']);
  // docs/027 path and name rules
  const root = resolve('/D/TS3'), good = join(NAMES.setDir(root, 'Atlas1'), 'Atlas1.atlas.json');
  assert.deepEqual(pathRules(good, 'Atlas1'), []); assert.equal(NAMES.rootOfManifest(good), root);
  assert.match(pathRules(join(root, 'Mods', 'Atlas1.atlas.json'), 'Atlas1').join(), /not at ts3native.*rule 11.*under Mods or Saves/);
  assert.match(pathRules(join(root, 'Saves', 'My.sims3', 'ts3native', 'atlas', 'sets', 'Atlas1', 'Atlas1.atlas.json'), 'Atlas1').join(), /inside a \.sims3 save folder.*under Mods or Saves/);
  assert.match(pathRules(join(NAMES.setDir(root, 'Other'), 'Atlas1.atlas.json'), 'Atlas1').join(), /not at ts3native/);
  const reg = (file: string, x: number, z: number) => ({ file, x, z, main: x === 0 && z === 0 }) as RegionEntry, nm = (set: string, ...r: RegionEntry[]) => nameRules({ set, regions: r } as Manifest);
  assert.deepEqual(nm('Atlas1', reg('Atlas1.world', 0, 0), reg('Atlas1_r01_00.world', 1, 0)), []);
  assert.match(nm('Atlas1', reg('Atlas1_r00_00.world', 0, 0)).join(), /main world name has a "_"/);
  assert.match(nm('Atlas1', reg('Atlas1 (2).world', 0, 0)).join(), /\(k\) copy suffix/);
  assert.match(nm('Atlas1', reg('Atlas1.world', 0, 0), reg('Atlas1_r01_00 (1).world', 1, 0)).join(), /copy suffix.*want Atlas1_r01_00\.world/);
  assert.match(nm('At"las', reg('At"las.world', 0, 0)).join(), /does not match.*'"'/);
  assert.match(nm('Atlas1', reg('Atlas1.world', 0, 0), reg('atlas1.WORLD', 1, 0)).join(), /listed twice/);
  for (const [s, ok] of [['Atlas1', true], ['a-b', true], ['a_b', false], ['a"b', false], ['-x', false], ['a b', false], ['a/b', false], ['', false], ['x'.repeat(49), false]] as const) assert.equal(NAMES.setRe.test(s), ok, s);
  console.log('names self-check OK');
}
export function selfCheckSplit() {
  RULES.mainM = 256; TEST.processes = []; // synthetic 256 m grid; no game or CAW running
  const tmp = mkdtempSync(join(tmpdir(), 'atlas-split-'));
  try {
    const S = 512, g = 256, src = join(tmp, 'block.world');
    const lots: SynthLot[] = [{ name: 'A', x: 20, z: 20, sx: 30, sz: 30, id: 0x100n }, { name: 'B', x: 256, z: 40, sx: 20, sz: 20, id: 0x200n }, { name: 'C', x: 300, z: 300, sx: 64, sz: 64, id: 0x300n }, { name: 'D', x: 236, z: 300, sx: 20, sz: 20, id: 0x400n }];
    writeFileSync(src, synthWorld({ size: S, h: (x, z) => 10 + x / 100 + z / 50, lots, roads: seamRoad(S, 100) }));
    { const busy = TEST.processes; TEST.processes = ['TS3W.exe'];
      assert.throws(() => split(src, 'Syn', join(tmp, 'stage-no'), { grid: g }), /refusing while TS3W\.exe runs/);
      assert.throws(() => split(src, 'Syn', join(tmp, 'live'), { grid: g, staging: true, liveRoot: join(tmp, 'live') }), /--staging: .* is the game's user folder/);
      assert.throws(() => split(src, 'Syn', join(tmp, 'live', 'stage'), { grid: g, staging: true, liveRoot: join(tmp, 'live') }), /user folder or inside it/);
      assert.throws(() => split(src, 'Syn', join(tmp, 'x'), { grid: g, staging: true, liveRoot: join(tmp, 'live'), gameWorlds: join(tmp, 'gw') }), /drop --game-worlds/);
      assert.throws(() => split(src, 'Syn', join(tmp, 'OneDrive', 'Electronic Arts', 'The Sims 3'), { grid: g, staging: true, liveRoot: join(tmp, 'live') }), /Electronic Arts\\The Sims 3/);
      mkdirSync(join(tmp, 'live'), { recursive: true }); let linked = true;
      try { symlinkSync(join(tmp, 'live'), join(tmp, 'jn'), 'junction'); } catch { linked = false; }   // no junction rights: case skipped
      if (linked) assert.throws(() => split(src, 'Syn', join(tmp, 'jn', 'sub'), { grid: g, staging: true, liveRoot: join(tmp, 'live') }), /user folder or inside it/);
      const st = split(src, 'Syn', join(tmp, 'stage'), { grid: g, staging: true, liveRoot: join(tmp, 'live') });
      assert.equal(st.manifest.regions.length, 4, 'staging: split while TS3W runs, into a root that is not the user folder');
      TEST.processes = busy; }
    const { manifest: m, log } = split(src, 'Syn', tmp, { grid: g, sea: 3, layoutHash: 'a'.repeat(16) }), wd = NAMES.worldsDir(tmp), mf = join(NAMES.setDir(tmp, 'Syn'), 'Syn.atlas.json');
    // layout hash (docs/065 §7.4): split writes it; check refuses the set when it expects another one, or one and there is none
    assert.equal(readManifest(mf).layoutHash, 'a'.repeat(16)); assert.deepEqual(checkSet(mf, { layout: 'a'.repeat(16) }).setErrors, []);
    assert.ok(checkSet(mf, { layout: 'b'.repeat(16) }).refused && /layout hash a{16} differs from the expected b{16}/.test(checkSet(mf, { layout: 'b'.repeat(16) }).setErrors.join()));
    assert.equal(m.regions.length, 4); assert.deepEqual(m.regions.map(r => r.file), ['Syn.world', 'Syn_r01_00.world', 'Syn_r00_01.world', 'Syn_r01_01.world']);
    assert.deepEqual([m.gridM, m.heightScale, m.maxHeightM, m.seaLevelM, m.palette.length], [256, SCALE, 300, 3, 2]);
    assert.deepEqual(m.seams.map(s => `${s.a}|${s.b}|${s.axis}|${s.owner}`), ['0,0|1,0|x|0,0', '0,0|0,1|z|0,0', '1,0|1,1|z|1,0', '0,1|1,1|x|0,1']);
    for (const s of m.seams) { const a = m.regions.find(r => r.x === s.a[0] && r.z === s.a[1])!, b = m.regions.find(r => r.x === s.b[0] && r.z === s.b[1])!; assert.equal(a.edges[`${s.axis}Max` as Side].h, b.edges[`${s.axis}Min` as Side].h, 'seam rows bit-equal'); }
    assert.deepEqual(m.seams[0].gates, [{ offsetM: 100, kind: 'asphalt', junctionOwner: 1, junctionOther: 1 }]);
    const r10 = readRegion(readFileSync(join(wd, 'Syn_r01_00.world'))), r00 = readRegion(readFileSync(join(wd, 'Syn.world')));
    assert.equal(r10.S, 256); assert.equal(r10.hs[5 * 257 + 0], Math.round((10 + 256 / 100 + 5 / 50) / SCALE));
    assert.deepEqual(r10.lots.map(l => [l.name, l.x, l.z]), [['B', 0, 40]]);                       // B touches the seam from the east: lands east, local x 0
    assert.deepEqual(r00.lots.map(l => l.name), ['A']); assert.deepEqual(readRegion(readFileSync(join(wd, 'Syn_r00_01.world'))).lots.map(l => [l.name, l.x, l.z]), [['D', 236, 44]]);
    assert.deepEqual([r10.roads!.nodes[0].length, r10.roads!.pieces[0].length, r10.roads!.refs.length, r10.roads!.pieces[0][0].links.map(l => l.id)], [2, 1, 1, [1, 2]]);
    assert.deepEqual([r00.roads!.nodes[0].length, r00.roads!.pieces[0].length, r00.roads!.nodes[0][0].links.map(l => l.id), r00.roads!.refs.length], [1, 1, [2], 0]);
    assert.deepEqual(r00.objectIds, [900n]); assert.deepEqual(r10.objectIds, []);
    const w10 = r10.w; assert.ok(w10.res.some(r => r.type === 0x0563919e && r.instance === 0x200n) && !w10.res.some(r => r.instance === 0x100n));
    assert.equal(w10.res.filter(r => r.type === T.cellA).length, 1); assert.equal(w10.body(w10.res.find(r => r.type === T.cellA)).readUInt32LE(20), 0);
    assert.equal(parseWtxt(w10.body(w10.get(T.wtxt))).cells[0].x, 0); const b10 = parseBlend(w10.body(w10.get(T.blend)), T.blend);
    assert.deepEqual([b10.w, b10.layers[0].size, Buffer.isBuffer(b10.layers[1].get(16 * 3 + 15)), b10.layers[1].get(16 * 3)], [256, 256, true, 40]); // tiles (31, 3) and (16, 3) of the block
    assert.equal(w10.body(w10.get(T.grid4)).readUInt32LE(4), 256); assert.equal(rt.parse(w10.body(w10.get(T.R))).w, 8);
    assert.ok(log.some(l => /0x0498DA7E x1/.test(l)), log.join('\n'));
    assert.deepEqual(results(checkSet(mf)), { '0,0': 'ok', '1,0': 'ok', '0,1': 'ok', '1,1': 'ok' });
    // refusals
    writeFileSync(src, synthWorld({ size: S, lots: [{ name: 'X', x: 240, z: 20, sx: 30, sz: 10, id: 1n }] })); assert.throws(() => split(src, 'Syn', join(tmp, 'x'), { grid: g }), /lot "X".*crosses a seam/);
    writeFileSync(src, synthWorld({ size: S, roads: seamRoad(S, 100, true) })); assert.throws(() => split(src, 'Syn', join(tmp, 'x'), { grid: g }), /road piece 3 .*crosses a seam/);
    writeFileSync(src, synthWorld({ size: 768 }));
    RULES.mainM = 512; assert.throws(() => split(src, 'Syn', join(tmp, 'x'), { grid: 512 }), /not a multiple of the 512 m grid/); RULES.mainM = 256;
    assert.throws(() => split(src, 'Syn', join(tmp, 'x'), { grid: 512 }), /must stay 256 m \(docs\/027 rule 10\)/);
    writeFileSync(src, synthWorld({ size: S, origin: [5, 0] })); assert.throws(() => split(src, 'Syn', join(tmp, 'x'), { grid: g }), /world origin 5,0: must be 0, 0/);
    writeFileSync(src, synthWorld({ size: S })); assert.throws(() => split(src, 'Syn', join(tmp, 'Saves', 'x'), { grid: g }), /under Mods or Saves/);
    assert.throws(() => split(src, 'Syn', tmp, { grid: g }), /refusing to overwrite: .*Syn\.atlas\.json.*Syn\.world.*already exist \(docs\/027 rule 8\)/);
    const gw = join(tmp, 'GameWorlds'); mkdirSync(gw); writeFileSync(join(gw, 'Syn_r01_01.world'), 'x');
    assert.throws(() => split(src, 'Syn', join(tmp, 'y'), { grid: g, gameWorlds: gw }), /refusing to overwrite: .*GameWorlds.Syn_r01_01\.world already exist/);
    assert.ok(!existsSync(join(tmp, 'y', 'InstalledWorlds')), 'refused split wrote nothing');
    assert.throws(() => split(src, 'Syn', join(tmp, 'z'), { grid: g, processes: ['CAW.exe'] }), /refusing while CAW\.exe runs/);
    assert.throws(() => split(src, 'bad name', join(tmp, 'x'), { grid: 256 }), /set name/); assert.throws(() => split(src, 'Syn_1', join(tmp, 'x'), { grid: 256 }), /set name/);
  } finally { rmSync(tmp, { recursive: true, force: true }); Object.assign(RULES, { mainM: 2048, maxEntries: 200000, maxBytes: 4 * 1024 ** 3, maxLayers: 256, maxTiles: 65536 }); TEST.processes = undefined; }
  console.log('split self-check OK');
}
export function freshSet(tmp: string, h: (x: number, z: number) => number = () => 10, extra: Partial<SynthOpts> = {}) {
  const src = join(tmp, 'block.world'), root = join(tmp, 'root' + Math.random().toString(36).slice(2, 7));
  writeFileSync(src, synthWorld({ size: 512, h, roads: seamRoad(512, 100), lots: [{ name: 'Near', x: 300, z: 300, sx: 20, sz: 20, id: 0x500n }], ...extra }));
  split(src, 'Syn', root, { grid: 256 }); const dir = NAMES.setDir(root, 'Syn'); mkdirSync(NAMES.savesDir(root), { recursive: true });
  return { root, dir, mf: join(dir, 'Syn.atlas.json'), f: (x: number, z: number) => join(NAMES.worldsDir(root), NAMES.region('Syn', x, z)) };
}
export function selfCheckRepair() {
  RULES.mainM = 256; TEST.processes = []; // synthetic 256 m grid; no game or CAW running
  const tmp = mkdtempSync(join(tmpdir(), 'atlas-repair-'));
  try {
    // 1. a non-owner region raised 5 m: check closes it; repair copies the owner rows, blends, the set checks ok
    let s = freshSet(tmp);
    mutate(s.f(1, 0), (_, d) => { for (let i = 0; i < d.hs.length; i++) d.hs[i] += 5 / SCALE; });
    assert.deepEqual(results(checkSet(s.mf)), { '0,0': 'ok', '1,0': 'closed', '0,1': 'ok', '1,1': 'closed' });
    const mainSha = sha(readFileSync(s.f(0, 0)));
    let r = repair(s.mf, { band: 4, slope: 0.5 });
    assert.deepEqual(r.written.sort(), ['Syn_r01_00.world', 'Syn_r01_01.world']); // owners first: (1,1) follows the repaired (1,0) in the same run
    assert.equal(sha(readFileSync(s.f(0, 0))), mainSha, 'main world never written');
    const d10 = readRegion(readFileSync(s.f(1, 0))), d00 = readRegion(readFileSync(s.f(0, 0)));
    assert.deepEqual(edgeRow(d10, 'xMin'), edgeRow(d00, 'xMax')); assert.equal(d10.hs[100 * 257 + 200] * SCALE, 15);
    assert.ok(Math.abs(d10.hs[100 * 257 + 1] * SCALE - 10) < 0.1 && d10.hs[100 * 257 + 14] * SCALE > 14.9, 'band: 15 m wide (1.5 x 5 / 0.5), smooth');
    const e10 = r.manifest.regions.find(e => e.x === 1 && e.z === 0)!; assert.deepEqual([e10.rev, e10.routing], [2, 'stale']);
    assert.deepEqual(results(checkSet(s.mf)), { '0,0': 'ok', '1,0': 'ok', '0,1': 'ok', '1,1': 'ok' });
    const d11 = readRegion(readFileSync(s.f(1, 1))), d01 = readRegion(readFileSync(s.f(0, 1)));
    assert.deepEqual(edgeRow(d11, 'xMin'), edgeRow(d01, 'xMax')); assert.deepEqual(edgeRow(d11, 'zMin'), edgeRow(readRegion(readFileSync(s.f(1, 0))), 'zMax')); // corner case
    assert.equal(repair(s.mf).written.length, 0, 'second run: nothing to do');
    // 2. the main world edited by hand: main drift-logged, its neighbours closed; repair moves the neighbours, not main
    s = freshSet(tmp);
    mutate(s.f(0, 0), (_, d) => { for (let z = 0; z < 256; z++) d.hs[z * 257 + 256] += 64; }); // x seam only, not the corner
    let c = results(checkSet(s.mf)); assert.deepEqual(c, { '0,0': 'drift-logged', '1,0': 'closed', '0,1': 'ok', '1,1': 'ok' });
    r = repair(s.mf, { band: 16 }); assert.deepEqual(r.written, ['Syn_r01_00.world']);
    assert.deepEqual(results(checkSet(s.mf)), { '0,0': 'ok', '1,0': 'ok', '0,1': 'ok', '1,1': 'ok' });
    // 3. refusal: a lot touching the seam would move (region (1,1) has lot "Near" at local 44..64; put one at the seam)
    s = freshSet(tmp, () => 10, { lots: [{ name: 'Edge', x: 256, z: 300, sx: 20, sz: 20, id: 0x600n }] });
    mutate(s.f(1, 1), (_, d) => { for (let i = 0; i < d.hs.length; i++) d.hs[i] += 1 / SCALE; });
    const before = sha(readFileSync(s.f(1, 1)));
    r = repair(s.mf); assert.match(r.refused['1,1'], /under lot "Edge" by 1\.00 m/); assert.equal(sha(readFileSync(s.f(1, 1))), before, 'refused region not written');
    assert.equal(checkSet(s.mf).regions.find(x => x.x === 1 && x.z === 1)!.result, 'closed');
    //    a lot 20 m from the seam: the band stops at it, nothing under it moves
    s = freshSet(tmp, () => 10, { lots: [{ name: 'Far', x: 276, z: 300, sx: 20, sz: 20, id: 0x700n }] });
    mutate(s.f(1, 1), (_, d) => { for (let i = 0; i < d.hs.length; i++) d.hs[i] += 1 / SCALE; });
    r = repair(s.mf, { band: 96 }); assert.deepEqual(r.refused, {}); const d = readRegion(readFileSync(s.f(1, 1)));
    assert.equal(d.hs[50 * 257 + 20] * SCALE, 11); assert.equal(d.hs[50 * 257 + 0] * SCALE, 10);
    // 4. refusal: size and scale differ from the set
    s = freshSet(tmp); writeFileSync(s.f(0, 1), synthWorld({ size: 512 }));
    r = repair(s.mf); assert.match(r.refused['0,1'], /size 512 m/); assert.equal(results(checkSet(s.mf))['0,1'], 'closed');
    // 5. gates: snapped within 1 m, closed past it; check closes a region whose gate lost its pair
    s = freshSet(tmp);
    mutate(s.f(1, 0), (_, d) => { d.roads!.nodes[0][0].z = 100.6; d.roads!.pieces[0][0].pts[1] = 100.6; });
    assert.match(checkSet(s.mf).regions.find(x => x.x === 1 && x.z === 0)!.reasons.join(), /gate at 100\.00 m .* lost its pair/);
    r = repair(s.mf); assert.ok(r.log.some(l => /gate snapped 100\.60 -> 100\.00 m/.test(l)), r.log.join('\n'));
    const g10 = readRegion(readFileSync(s.f(1, 0))); assert.deepEqual([g10.roads!.nodes[0][0].z, g10.roads!.pieces[0][0].pts[1]], [100, 100]);
    assert.equal(r.manifest.seams[0].gates.length, 1); assert.equal(results(checkSet(s.mf))['1,0'], 'ok');
    mutate(s.f(1, 0), (_, d) => { d.roads!.nodes[0][0].z = 103; });
    r = repair(s.mf); assert.ok(r.log.some(l => /gate at 100\.00 m \(asphalt\) has no partner: closed/.test(l)) && r.log.some(l => /road end at 103\.00 m .*gate closed/.test(l)), r.log.join('\n'));
    assert.equal(r.manifest.seams[0].gates.length, 0); assert.equal(results(checkSet(s.mf))['1,0'], 'ok', 'closed gate is not an error');
    // 6. ids: a lot id clash is re-keyed while no save uses the set, refused once one does
    s = freshSet(tmp, () => 10, { lots: [{ name: 'L1', x: 20, z: 20, sx: 10, sz: 10, id: 0x900n }, { name: 'L2', x: 300, z: 20, sx: 10, sz: 10, id: 0x901n }] });
    mutate(s.f(1, 0), w => { for (const r2 of w.res) if (r2.instance === 0x901n) r2.instance = 0x900n; });
    assert.equal(results(checkSet(s.mf))['1,0'], 'closed');
    r = repair(s.mf, { saveUsesSet: true }); assert.match(r.refused['1,0'], /lot id 0x0000000000000900 also in Syn\.world and a save uses the set/);
    const m2 = readManifest(s.mf); m2.saveUsesSet = false; m2.regions.forEach(e => delete e.closed); writeManifest(s.mf, m2);
    r = repair(s.mf); assert.ok(r.log.some(l => /lot id 0x0000000000000900 clashed .* re-keyed/.test(l)), r.log.join('\n'));
    const k10 = readRegion(readFileSync(s.f(1, 0))); assert.notEqual(k10.lots[0].id, 0x900n); assert.ok(k10.w.res.filter(x => x.instance === k10.lots[0].id).length === 2);
    assert.equal(results(checkSet(s.mf))['1,0'], 'ok');
    //    an object id clash cannot be re-keyed
    s = freshSet(tmp); mutate(s.f(0, 1), w => { w.res.push({ type: T_LAYEROBJ, group: 0, instance: 0x55n, data: Buffer.concat([u32b(1), u64b(900n), strb('dup')]) }); });
    assert.equal(results(checkSet(s.mf))['0,1'], 'closed'); assert.match(repair(s.mf).refused['0,1'], /object id 0x0000000000000384 also in Syn\.world/);
    // 7. palette: a region with a new texture: appended to the set palette
    s = freshSet(tmp); mutate(s.f(1, 1), w => { const r2 = need(w, T.wtxt), b = Buffer.from(w.body(r2)); b.writeBigUInt64LE(99n, 34); setBody(r2, b); }); // 34: first layer key's instance (u32 12, u16, u32 w, h, 1, max height, count, u32 type, u32 group)
    r = repair(s.mf); assert.ok(r.log.some(l => /texture 0x00B2D882:0x00000000:0x0000000000000063 added to the palette as layer 2/.test(l)), r.log.join('\n')); assert.equal(r.manifest.palette.length, 3);
    // the main world itself refused: repair stops
    s = freshSet(tmp); writeFileSync(s.f(0, 0), synthWorld({ size: 512 })); assert.throws(() => repair(s.mf), /set breaks docs\/027, nothing repaired: Syn\.world: main world 512 m, must stay 256 m/);
    // 8. review cases: missing, unreadable, scale alone, max height alone, paint limit, set rules, busy, main flag
    s = freshSet(tmp); rmSync(s.f(1, 1)); r = repair(s.mf); assert.equal(r.refused['1,1'], 'file missing'); assert.ok(r.log.some(l => /^REFUSED Syn_r01_01\.world: file missing; region left closed$/.test(l)), r.log.join('\n'));
    s = freshSet(tmp); writeFileSync(s.f(1, 0), 'not a package'); assert.match(repair(s.mf).refused['1,0'], /^unreadable: /);
    s = freshSet(tmp); mutate(s.f(1, 1), (_, d) => { d.hdr.writeFloatLE(SCALE * 2, 8); }); assert.match(repair(s.mf).refused['1,1'], /height scale 0\.03125 \/ max height 300 m differ/);
    s = freshSet(tmp); mutate(s.f(1, 1), w => { const r2 = need(w, T.wtxt), b = Buffer.from(w.body(r2)); b.writeUInt32LE(301, 18); setBody(r2, b); }); assert.match(repair(s.mf).refused['1,1'], /height scale 0\.015625 \/ max height 301 m differ/);
    s = freshSet(tmp); RULES.maxLayers = 1; assert.throws(() => repair(s.mf), /main region refused \(paint 2 layers \/ 256 tiles over the limits \(1, 65536\)\)/); RULES.maxLayers = 256;
    RULES.maxTiles = 100; assert.throws(() => repair(s.mf), /paint 2 layers \/ 256 tiles over the limits \(256, 100\)/); RULES.maxTiles = 65536;
    const shaBefore = sha(readFileSync(s.mf)); RULES.maxEntries = 10; assert.throws(() => repair(s.mf), /set breaks docs\/027, nothing repaired: .*index entries, limit 10/); RULES.maxEntries = 200000; assert.equal(sha(readFileSync(s.mf)), shaBefore, 'set refusal writes nothing');
    assert.throws(() => repair(s.mf, { processes: ['TS3W.exe'] }), /refusing while TS3W\.exe runs/);
    { const m3 = readManifest(s.mf); m3.regions[0].main = false; m3.regions[1].main = true; writeManifest(s.mf, m3); assert.throws(() => repair(s.mf), /Syn\.world: main flag false at grid 0, 0.*Syn_r01_00\.world: main flag true at grid 1, 0/); }
    //    a world found only in the game's Worlds folder is never written there
    s = freshSet(tmp); const gw = join(tmp, 'GW' + Math.random().toString(36).slice(2, 6)); mkdirSync(gw); renameSync(s.f(1, 0), join(gw, 'Syn_r01_00.world'));
    mutate(join(gw, 'Syn_r01_00.world'), (_, d) => { for (let i = 0; i < d.hs.length; i++) d.hs[i] += 64; });
    assert.throws(() => repair(s.mf, { gameWorlds: gw }), /refusing to write .*Syn_r01_00\.world: inside .*the game's Worlds folder/);
    // 9. save use: a save naming a world of the set makes it used (no re-key); no Saves folder = unknown, no re-key unless --no-save-uses-set
    const clashSet = () => { const c = freshSet(tmp, () => 10, { lots: [{ name: 'L1', x: 20, z: 20, sx: 10, sz: 10, id: 0x900n }, { name: 'L2', x: 300, z: 20, sx: 10, sz: 10, id: 0x901n }] });
      mutate(c.f(1, 0), w => { for (const r2 of w.res) if (r2.instance === 0x901n) r2.instance = 0x900n; }); return c; };
    s = clashSet(); mkdirSync(join(s.root, 'Saves', 'My.sims3')); writeFileSync(join(s.root, 'Saves', 'My.sims3', 'Syn_r01_00_0x0000abcd.nhd'), '');
    r = repair(s.mf); assert.ok(r.log.includes('save use: yes, My.sims3 holds Syn_r01_00_0x0000abcd.nhd'), r.log.join('\n')); assert.match(r.refused['1,0'], /a save uses the set/); assert.equal(readManifest(s.mf).saveUsesSet, true);
    s = clashSet(); rmSync(join(s.root, 'Saves'), { recursive: true });
    r = repair(s.mf); assert.match(r.refused['1,0'], /save use unknown \(no Saves folder at .*\), pass --no-save-uses-set to re-key/);
    r = repair(s.mf, { noSaveUsesSet: true }); assert.ok(r.log.some(l => /re-keyed/.test(l)) && !r.refused['1,0'], r.log.join('\n'));
    // 10. crash mid-write: the manifest marks the touched regions pending first; check closes them; a rerun finishes, routing stays stale
    s = freshSet(tmp); mutate(s.f(1, 0), (_, d) => { for (let i = 0; i < d.hs.length; i++) d.hs[i] += 5 / SCALE; });
    assert.throws(() => repair(s.mf, { band: 4, crashAfterWrites: 1 }), /simulated crash mid-write/);
    let mp = readManifest(s.mf); assert.deepEqual(mp.regions.filter(e => e.pending).map(e => e.file), ['Syn_r01_00.world', 'Syn_r01_01.world']);
    assert.match(checkSet(s.mf).regions[1].reasons.join(), /repair stopped mid-write/);
    r = repair(s.mf, { band: 4 }); assert.ok(r.log.some(l => /stopped mid-write: 1,0 1,1 pending/.test(l)), r.log.join('\n'));
    mp = readManifest(s.mf); assert.ok(mp.regions.every(e => !e.pending)); assert.deepEqual(mp.regions.map(e => [e.rev, e.routing]), [[1, 'stale'], [2, 'stale'], [1, 'stale'], [2, 'stale']]);
    assert.deepEqual(results(checkSet(s.mf)), { '0,0': 'ok', '1,0': 'ok', '0,1': 'ok', '1,1': 'ok' });
  } finally { rmSync(tmp, { recursive: true, force: true }); Object.assign(RULES, { mainM: 2048, maxEntries: 200000, maxBytes: 4 * 1024 ** 3, maxLayers: 256, maxTiles: 65536 }); TEST.processes = undefined; }
  console.log('repair self-check OK');
}
export function selfCheckCheck() {
  RULES.mainM = 256; TEST.processes = []; // synthetic 256 m grid; no game or CAW running
  const tmp = mkdtempSync(join(tmpdir(), 'atlas-check-'));
  try {
    const s = freshSet(tmp);
    assert.deepEqual(checkSet(join(s.dir, 'none.atlas.json')).mainOnly, true);
    writeFileSync(join(s.dir, 'bad.atlas.json'), '{"formatVersion":1,"regions":[]}'); assert.match(checkSet(join(s.dir, 'bad.atlas.json')).note!, /not a format 1/);
    // docs/027 rules: a violating set is refused, every region but the main world closed
    assert.deepEqual([checkSet(s.mf).refused, checkSet(s.mf).setErrors], [false, []]);
    const refusedBy = (re: RegExp, o: { gameWorlds?: string } = {}, mf = s.mf) => { const c = checkSet(mf, o); assert.ok(c.refused && re.test(c.setErrors.join("; ")), c.setErrors.join('\n')); return results(c); };
    RULES.maxEntries = 10; assert.deepEqual(refusedBy(/index entries, limit 10 \(docs\/027 rule 9\)/), { '0,0': 'ok', '1,0': 'closed', '0,1': 'closed', '1,1': 'closed' }); RULES.maxEntries = 200000;
    RULES.maxBytes = 1000; refusedBy(/bytes, limit 1000/); RULES.maxBytes = 4 * 1024 ** 3;
    RULES.mainM = 512; refusedBy(/Syn\.world: main world 256 m, must stay 512 m/); RULES.mainM = 256;
    mkdirSync(join(s.root, 'Mods'), { recursive: true }); writeFileSync(join(s.root, 'Mods', 'Syn.atlas.json'), readFileSync(s.mf)); refusedBy(/not at ts3native.*under Mods or Saves/, {}, join(s.root, 'Mods', 'Syn.atlas.json'));
    const gw = join(tmp, 'GameWorlds'); mkdirSync(gw);
    writeFileSync(join(gw, 'Syn_r01_01.world'), synthWorld({ size: 256 })); refusedBy(/Syn_r01_01\.world: in both world folders with different contents/, { gameWorlds: gw });
    writeFileSync(join(gw, 'Syn_r01_01.world'), readFileSync(s.f(1, 1))); assert.equal(checkSet(s.mf, { gameWorlds: gw }).refused, false, 'same file in both folders is fine');
    rmSync(join(gw, 'Syn_r01_01.world')); renameSync(s.f(1, 0), join(gw, 'Syn_r01_00.world'));
    assert.equal(results(checkSet(s.mf))['1,0'], 'closed'); assert.equal(results(checkSet(s.mf, { gameWorlds: gw }))['1,0'], 'ok', 'found in the game Worlds folder');
    renameSync(join(gw, 'Syn_r01_00.world'), s.f(1, 0));
    const s2 = freshSet(tmp); mutate(s2.f(0, 0), w => { const r = need(w, T.blend), b = Buffer.from(w.body(r)); b.writeUInt32LE(0xa5ff0400, 0); setBody(r, b); });
    refusedBy(/Syn\.world: paint 0x3D8632D0 is not version 3 \(docs\/027 rule 10\)/, {}, s2.mf);
    const t = new Date(Date.now() + 5000); utimesSync(s.f(1, 1), t, t);
    let c = checkSet(s.mf); assert.deepEqual(results(c), { '0,0': 'ok', '1,0': 'ok', '0,1': 'ok', '1,1': 'ok' }); assert.deepEqual(c.regions[3].reasons, ['time changed, contents equal']);
    // a change away from every seam: drift-logged, the new hashes returned for the sidecar
    mutate(s.f(1, 1), (_, d) => { d.hs[128 * 257 + 128] += 10; });
    c = checkSet(s.mf); assert.deepEqual(results(c), { '0,0': 'ok', '1,0': 'ok', '0,1': 'ok', '1,1': 'drift-logged' }); assert.ok(c.regions[3].now?.sha256);
    // a seam row changed on the owner side of (0,1)|(1,1): the non-owner (1,1) closes, (0,1) is drift-logged
    mutate(s.f(0, 1), (_, d) => { d.hs[10 * 257 + 256] += 1; });
    assert.deepEqual(results(checkSet(s.mf)), { '0,0': 'ok', '1,0': 'ok', '0,1': 'drift-logged', '1,1': 'closed' });
    rmSync(s.f(1, 0)); assert.deepEqual(checkSet(s.mf).regions[1].reasons, ['file missing']);
    // creator rules (docs/047 CW-6): a lot moved out of the square closes the region; a stand-in layer left in closes it;
    // a palette over the cap refuses the set only when a block is listed; regions over 4096 m are refused
    const s3 = freshSet(tmp, undefined, { layerName: 'AtlasStandIns' });
    assert.deepEqual(results(checkSet(s3.mf)), { '0,0': 'ok', '1,0': 'ok', '0,1': 'ok', '1,1': 'ok' }, 'unchanged files are not read');
    mutate(s3.f(1, 0), (_, d) => { d.hs[128 * 257 + 128] += 1; });
    c = checkSet(s3.mf); assert.equal(results(c)['1,0'], 'closed'); assert.match(c.regions[1].reasons.join(), /CAW stand-in layer left in the region \(layer "AtlasStandIns"/);
    mutate(s3.f(0, 0), (_, d) => { d.hs[128 * 257 + 128] += 1; }); assert.match(checkSet(s3.mf).regions[0].reasons.join(), /not closed \(main\): CAW stand-in layer/);
    const s4 = freshSet(tmp);
    mutate(s4.f(1, 1), w => { const r = w.res.find((x: any) => x.type === T_LOT); setBody(r, moveLot(w.body(r), -60, 0)); });
    c = checkSet(s4.mf); assert.equal(results(c)['1,1'], 'closed'); assert.match(c.regions[3].reasons.join(), /lot "Near" leaves the 256 m square/);
    assert.match(c.notes.join(), /routing stale in Syn\.world/);
    RULES.maxLayers = 1;
    c = checkSet(s4.mf); assert.ok(!c.refused && /2 distinct paint textures across the set, over 1/.test(c.notes.join()), 'switch mode: a note only');
    let m4 = readManifest(s4.mf); m4.blocks = [{}]; writeManifest(s4.mf, m4);
    c = checkSet(s4.mf); assert.ok(c.refused && /distinct paint textures/.test(c.setErrors.join()), 'a listed block: refused'); RULES.maxLayers = 256;
    m4 = readManifest(s4.mf); m4.blocks = []; m4.gridM = 8192; writeManifest(s4.mf, m4);
    assert.match(checkSet(s4.mf).setErrors.join(), /regions of 8192 m: CAW cannot rebuild their routing/);
    // a refused region stays closed even with matching files
    const m = readManifest(s.mf); m.regions[2].closed = 'test'; writeManifest(s.mf, m); assert.match(checkSet(s.mf).regions[2].reasons.join(), /repair refused: test/);
  } finally { rmSync(tmp, { recursive: true, force: true }); Object.assign(RULES, { mainM: 2048, maxEntries: 200000, maxBytes: 4 * 1024 ** 3, maxLayers: 256, maxTiles: 65536 }); TEST.processes = undefined; }
  console.log('check self-check OK');
}

export function regionsMain(cmd: string, args: string[]) {
  const flag = (n: string) => args.includes(`--${n}`), val = (n: string) => { const i = args.indexOf(`--${n}`); return i >= 0 ? args[i + 1] : undefined; };
  const pos = args.filter((a, i) => !a.startsWith('--') && !(i > 0 && args[i - 1].startsWith('--') && !['--self-check', '--json', '--save-uses-set', '--no-save-uses-set'].includes(args[i - 1])));
  if (flag('self-check')) { selfCheckNames(); ({ split: selfCheckSplit, repair: selfCheckRepair, check: selfCheckCheck } as Record<string, () => void>)[cmd](); return; }
  const num = (n: string, def: number) => { const v = val(n) === undefined ? def : Number(val(n)); if (!Number.isFinite(v)) throw new Error(`--${n} needs a number`); return v; };
  const hash = (n: string) => { const v = val(n); if (v !== undefined && !/^[0-9a-f]{16}$/.test(v)) throw new Error(`--${n} needs 16 hex digits (grid.json layoutHash)`); return v; };
  if (cmd === 'split') {
    if (pos.length !== 1 || !val('set') || !val('root')) throw new Error('usage: split <block.world> --set <name> --root <Documents\\Electronic Arts\\The Sims 3> [--sea 0] [--staging] [--layout-hash <hex>]');
    const { log } = split(resolve(pos[0]), val('set')!, resolve(val('root')!), { grid: num('grid', GRID_M), sea: num('sea', 0), gameWorlds: val('game-worlds'), staging: flag('staging'), layoutHash: hash('layout-hash') }); log.forEach(l => console.log(l));
  } else if (cmd === 'repair') {
    if (pos.length !== 1) throw new Error('usage: repair <set>.atlas.json [--band 96] [--slope 0.5] [--save-uses-set]');
    if (flag('save-uses-set') && flag('no-save-uses-set')) throw new Error('--save-uses-set and --no-save-uses-set exclude each other');
    const r = repair(resolve(pos[0]), { band: num('band', 96), slope: num('slope', 0.5), saveUsesSet: flag('save-uses-set'), noSaveUsesSet: flag('no-save-uses-set'), gameWorlds: val('game-worlds') });
    r.log.forEach(l => console.log(l)); console.log(`written ${r.written.length}: ${r.written.join(', ') || 'none'}; refused ${Object.keys(r.refused).length}`);
    if (Object.keys(r.refused).length) process.exitCode = 1;
  } else if (cmd === 'check') {
    if (pos.length !== 1) throw new Error('usage: check <set>.atlas.json [--json] [--layout <hex>]');
    const c = checkSet(resolve(pos[0]), { gameWorlds: val('game-worlds'), layout: hash('layout') });
    if (flag('json')) console.log(JSON.stringify(c, null, 1));
    else { if (c.mainOnly) console.log(`main world only: ${c.note}`); for (const b of c.setErrors) console.log(`SET REFUSED (docs/027, docs/047): ${b}`); for (const n of c.notes) console.log(`note: ${n}`); for (const r of c.regions) console.log(`${r.file}: ${r.result}${r.reasons.length ? ' (' + r.reasons.join('; ') + ')' : ''}`); }
    if (c.mainOnly || c.refused || c.regions.some(r => r.result === 'closed')) process.exitCode = 1;
  }
}
