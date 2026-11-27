// Seam window of an Atlas world set (docs/047 CW-3, §3.3): one region plus half a region of each of its eight
// neighbours as one CAW world (2048 m regions: a 4096 m window, the region at 1024..3072 m), edited in CAW, merged back.
//   node tools/world-stitch.ts window cut <set>.atlas.json --centre x,z --out <dir>\<Name>.world [--game-worlds <dir>]
//   node tools/world-stitch.ts window merge <set>.atlas.json <edited>.world [--window <sidecar>] [--no-repair] [--game-worlds <dir>]
//   node tools/world-stitch.ts window --self-check                    synthetic sets, no game data
//   node tools/world-stitch.ts window --real <block 4096 m .world>    split + cut + merge round trip on a copy (temp root)
// cut writes the window world and <Name>.world.window.json (what came from where, the source hashes, per-part views).
// merge reads a CAW save (<Name>.world plus <Name>\Layers, Lots: packed in memory as tools/world-pack.ts does) or a
// packed world, and writes back only what changed, then runs repair (seams, ids, restamp) unless --no-repair.
//
// What the window carries (block coordinates = the set as one grid; window = block - origin):
//   heights, paint tiles and the mask, paint header cells, the 4 m grid (block-free form), 256 m terrain cell keys and
//   bodies, lots wholly inside the window with every resource under their id (record and object list moved), roads
//   (pieces wholly inside one part; a gate junction pair on a seam becomes one junction), layer headers (lot lists,
//   union by instance), the centre region's layers whole (object list moved: tools/world-objects.ts) and its other
//   resources. Not carried: neighbours' layer objects (a layer cannot be cut without remapping its key table) and lots
//   or road pieces crossing the window edge ("frozen": kept in their region, a new lot over a frozen one is refused).
//   Parts with no region (set edge) are filled from the centre's nearest samples.
// merge refuses (nothing written) on: a source region changed since the cut, any edit in a fill part or in the main
// world (no tool writes it; edit it in CAW directly), a lot crossing a seam or over a frozen lot, a new lot id used
// elsewhere in the set, a road piece crossing a seam (end it in a junction on the seam), a changed or new object outside
// the centre region, a centre layer missing from the save, a paint palette that is not the region's palette extended at
// the end, a window of another size, scale or origin. Edits in the border bands are written into the neighbours (repair
// input); seams inside the window stay equal by construction.
// Like split, the outputs hold the source world's creator / EA data: keep them out of git.
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, dirname, join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { parseBlend, parseLayerHeader, parseLot, parseRoads, parseWtxt, writeBlend, writeRoads, mergeRoads, type BlendMap, type Lot, type Roads, type Tile } from './world-stitch.ts';
import { LAYER_TYPES, T_OBJLIST, parseObjectList, rootsXZ, shiftObjectList, isRoot, placed, synthObjectList, type ObjRec } from './world-objects.ts';
import * as wr from './world-regions.ts';
import { pack } from './world-pack.ts';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const load = (f: string) => import(pathToFileURL(join(S3M, 'tools', f)).href);
const wg = await load('world-gen.ts'), dbpf = await load('dbpf.ts'), rt = await load('rtdata-decode.ts');
const T = wg.T as Record<string, number>;
const T_LOT = 0xd063545b, T_LAYERHDR = 0x03d86ea4, T_ROAD = 0x9063660e;
export const WINDOW_FORMAT = 1, WINDOW_TOOL = 'world-window 0.1.0';
const E = 1e-3, MOVE = 1e-3;
const hex = (n: number | bigint, w = 16) => '0x' + n.toString(16).toUpperCase().padStart(w, '0');

// ---- geometry
type Rect = [number, number, number, number]; // x0, z0, x1, z1 (block metres)
export type Part = { rx: number; rz: number; exists: boolean; main: boolean; file?: string; rect: Rect; sha256?: string; views?: Record<string, string> };
export type Sidecar = { formatVersion: number; toolVersion: string; set: string; centre: [number, number]; gridM: number; windowM: number; origin: [number, number];
  heightScale: number; maxHeightM: number; parts: Part[]; lots: { id: string; home: [number, number] }[]; frozenLots: { id: string; box: number[] }[];
  frozenPieces: number; centreLayers: string[]; hiddenObjects: number; windowSha256: string };
export function partsOf(m: wr.Manifest, cx: number, cz: number): { parts: Part[]; X0: number; Z0: number; W: number } {
  const G = m.gridM, B = G / 2, W = 2 * G, X0 = cx * G - B, Z0 = cz * G - B, parts: Part[] = [];
  for (let dz = -1; dz <= 1; dz++) for (let dx = -1; dx <= 1; dx++) {
    const rx = cx + dx, rz = cz + dz, e = m.regions.find(r => r.x === rx && r.z === rz);
    parts.push({ rx, rz, exists: !!e, main: rx === 0 && rz === 0, file: e?.file, rect: [Math.max(X0, rx * G), Math.max(Z0, rz * G), Math.min(X0 + W, (rx + 1) * G), Math.min(Z0 + W, (rz + 1) * G)] });
  }
  return { parts, X0, Z0, W };
}
const inRect = (x: number, z: number, r: Rect, e = E) => x >= r[0] - e && x <= r[2] + e && z >= r[1] - e && z <= r[3] + e;
const inHalf = (x: number, z: number, r: Rect) => x >= r[0] && x < r[2] && z >= r[1] && z < r[3];
// the part a sample belongs to: closed rects, so a seam sample is in two parts; the existing one, low side first
const samplePart = (parts: Part[], bx: number, bz: number) => parts.find(p => p.exists && inRect(bx, bz, p.rect, 0));
const cellPart = (parts: Part[], bx: number, bz: number) => parts.find(p => inHalf(bx, bz, p.rect));
const boxOf = (l: Lot) => wr.lotBox(l);
const overlap = (a: number[], b: number[]) => Math.min(a[1], b[1]) - Math.max(a[0], b[0]) > E && Math.min(a[3], b[3]) - Math.max(a[2], b[2]) > E;

// ---- roads: crop to a rect, union with gate junctions joined
const recs = (r: Roads) => [r.nodes[0], r.nodes[1], r.pieces[0], r.pieces[1]] as any[][];
function subset(r: Roads, keep: (id: number) => boolean, redirect = new Map<number, number>()): Roads {
  const all = recs(r), ids: number[][] = []; let n = 0;
  const newId = new Map<number, number>();
  all.forEach((l, k) => { ids[k] = l.map(() => ++n); });
  let m = 0; all.forEach((_, k) => ids[k].forEach(id => { if (keep(id)) newId.set(id, ++m); }));
  const links = (ls: { slot: number; id: number; flag: number }[]) => {
    const out: typeof ls = [];
    for (const l of ls) { const t = newId.get(redirect.get(l.id) ?? l.id); if (t === undefined || out.some(o => o.id === t && o.slot === l.slot)) continue;
      if (out.some(o => o.slot === l.slot)) throw new Error(`road junction: two links on port ${l.slot} after joining a gate pair`); out.push({ ...l, id: t }); }
    return out;
  };
  const pick = (k: number) => all[k].filter((_, i) => newId.has(ids[k][i])).map(v => ({ ...v, links: links(v.links) }));
  return { nodes: [pick(0), pick(1)], pieces: [pick(2), pick(3)], refs: r.refs.filter(x => newId.has(x.id)).map(x => ({ ...x, id: newId.get(x.id)! })), types: r.types };
}
const pieceIds = (r: Roads) => { const b = r.nodes[0].length + r.nodes[1].length; return [...r.pieces[0], ...r.pieces[1]].map((p, i) => ({ p, id: b + i + 1 })); };
const nodeIds = (r: Roads) => [...r.nodes[0].map((v, i) => ({ v, id: i + 1, list: 0 })), ...r.nodes[1].map((v, i) => ({ v, id: r.nodes[0].length + i + 1, list: 1 }))];
const pts = (p: { pts: number[] }) => [0, 2, 4, 6].map(q => [p.pts[q], p.pts[q + 1]] as [number, number]);
// pieces wholly inside `rect`, their junctions, lone junctions inside it; the rest dropped (same frame as r)
export function cropRoads(r: Roads, rect: Rect): { roads: Roads; partial: number[][] } {
  const keep = new Set<number>(), partial: number[][] = [];
  for (const { p, id } of pieceIds(r)) {
    const q = pts(p), inside = q.filter(([x, z]) => inRect(x, z, rect)).length;
    if (inside === 4) keep.add(id); else if (inside || overlap([Math.min(...q.map(v => v[0])), Math.max(...q.map(v => v[0])), Math.min(...q.map(v => v[1])), Math.max(...q.map(v => v[1]))], [rect[0], rect[2], rect[1], rect[3]])) partial.push(q.flat());
  }
  for (const { v, id } of nodeIds(r)) {
    const linked = v.links.filter((l: any) => l.id > r.nodes[0].length + r.nodes[1].length);
    if (linked.some((l: any) => keep.has(l.id)) || (!linked.length && inRect(v.x, v.z, rect))) keep.add(id);
  }
  return { roads: subset(r, id => keep.has(id)), partial };
}
const moveRoads = (r: Roads, dx: number, dz: number): Roads => mergeRoads([{ roads: r, dx, dz }]);
// one network from several in one frame: road types by content, junctions of one list at the same point joined
export function unionRoads(parts: Roads[]): Roads {
  const m = mergeRoads(parts.map(roads => ({ roads, dx: 0, dz: 0 })));
  const typeKey = m.types.map(t => t.toString('hex')), first = new Map<string, number>(), types: Buffer[] = [], tmap = new Map<number, number>();
  typeKey.forEach((k, i) => { if (!first.has(k)) { first.set(k, types.length); types.push(m.types[i]); } tmap.set(i + 1, first.get(k)! + 1); });
  const kind = (v: number) => (v & 0xffff ? ((v & ~0xffff) | tmap.get(v & 0xffff)!) >>> 0 : v);
  for (const l of recs(m)) for (const v of l) v.kind = kind(v.kind);
  m.types = types;
  const redirect = new Map<number, number>(), at = new Map<string, number>(), drop = new Set<number>();
  const ns = nodeIds(m);
  for (const { v, id, list } of ns) {
    const k = `${list}:${Math.round(v.x * 1000)}:${Math.round(v.z * 1000)}`, keepId = at.get(k);
    if (keepId === undefined) { at.set(k, id); continue; }
    ns[keepId - 1].v.links.push(...v.links); redirect.set(id, keepId); drop.add(id);
  }
  return subset(m, id => !drop.has(id), redirect);
}
// order-free digest of a network (a CAW save may renumber it)
const roadsView = (r: Roads) => wr.sha(JSON.stringify([...nodeIds(r).map(({ v, list }) => `n${list}:${v.x.toFixed(2)}:${v.z.toFixed(2)}:${v.a.toFixed(3)}:${v.links.length}`).sort(),
  ...pieceIds(r).map(({ p }) => `p:${p.pts.map((x: number) => x.toFixed(2)).join(':')}:${p.b}:${typeName(r, p.kind)}`).sort()])).slice(0, 32);
const typeName = (r: Roads, kind: number) => { const t = r.types[(kind & 0xffff) - 1]; return t ? t.toString('utf16le', 4, 4 + 2 * t.readUInt32LE(0)) : ''; };

// ---- region and window access
type RD = wr.RegionData & { file?: string };
const readRD = (f: string): RD => ({ ...wr.readRegion(readFileSync(f)), file: f });
const tilesOf = (d: RD, t: number): BlendMap | undefined => { const r = d.w.get(t); return r ? parseBlend(d.w.body(r), t) : undefined; };
function wtxtCells(b: Buffer): { head: Buffer; cells: Map<string, Buffer> } {
  const p = parseWtxt(b), cells = new Map<string, Buffer>();
  for (let o = p.cellsAt + 4, i = 0; i < p.cells.length; i++) { const size = b.readUInt32LE(o), rec = Buffer.from(b.subarray(o, o + 4 + size)); cells.set(`${rec.readUInt32LE(4)},${rec.readUInt32LE(8)}`, rec); o += 4 + size; }
  return { head: Buffer.from(b.subarray(0, p.cellsAt)), cells };
}
const moveCellRec = (rec: Buffer, dx: number, dz: number) => { const c = Buffer.from(rec); c.writeUInt32LE(rec.readUInt32LE(4) + dx, 4); c.writeUInt32LE(rec.readUInt32LE(8) + dz, 8); c.writeFloatLE(rec.readFloatLE(20) + dx, 20); c.writeFloatLE(rec.readFloatLE(24) + dz, 24); return c; };
function writeWtxt(head: Buffer, size: number, cells: Buffer[]): Buffer { const h = Buffer.from(head); h.writeUInt32LE(size, 6); h.writeUInt32LE(size, 10); const n = Buffer.alloc(4); n.writeUInt32LE(cells.length); return Buffer.concat([h, n, ...cells]); }
function grid4Of(d: RD): Buffer | undefined {
  const r = d.w.get(T.grid4); if (!r) return undefined; const b = d.w.body(r), S = d.S;
  if (b.readUInt32LE(0) !== 1 || b.readUInt32LE(4) !== S || b.readUInt32LE(8) !== S || b.readUInt32LE(12) !== 0 || b.length !== 16 + (S / 4) ** 2 * 5) throw new Error(`${basename(d.file ?? 'window')}: 0x06DC847E instance 1 is not the block-free form; its block payload is not decoded`);
  return b;
}
const lotsWithRes = (d: RD) => new Map(d.lots.map(l => [l.id, d.w.res.filter((r: any) => r.instance === l.id)]));
const layerInst = (d: RD) => new Set<bigint>(d.w.res.filter((r: any) => r.type === T_LAYERHDR).map((r: any) => r.instance));
const handled = new Set([T.layer, T.desc, T.height, T.R, T.cells, T.wtxt, T.blend, T.blend0, T.cellA, T.cellB, T_ROAD]);
// resources carried whole with the centre: everything not decoded above (grid instance 1 is decoded, others carried)
const otherRes = (d: RD) => { const lots = new Set(d.lots.map(l => l.id)), layers = layerInst(d);
  return d.w.res.filter((r: any) => !lots.has(r.instance) && !layers.has(r.instance) && !(handled.has(r.type) && (r.instance === 1n || r.type === T.cellA || r.type === T.cellB)) && !(r.type === T.grid4 && r.instance === 1n)); };
const resDigest = (d: RD, rs: any[]) => wr.sha(rs.map(r => `${r.type}:${r.group}:${r.instance}:${wr.sha(d.w.body(r))}`).sort().join()).slice(0, 32);
const keysPrefix = (a: string[], b: string[]) => a.length <= b.length && a.every((k, i) => k === b[i]);

// ---- per-part views of a window world: what merge compares (primary data only; derived data is never a refusal)
function views(win: RD, p: Part, X0: number, Z0: number, G: number): Record<string, string> {
  const W = win.S, n = W + 1, r = p.rect, h: number[] = [];
  for (let bz = r[1]; bz <= r[3]; bz++) for (let bx = r[0]; bx <= r[2]; bx++) h.push(win.hs[(bz - Z0) * n + bx - X0]);
  const tiles = (m?: BlendMap) => m ? m.layers.map((l, li) => [...l].filter(([idx]) => inHalf(X0 + (idx % (W / 16)) * 16 + 8, Z0 + Math.floor(idx / (W / 16)) * 16 + 8, r)).map(([idx, t]) => `${li}:${idx}:${typeof t === 'number' ? t : wr.sha(t).slice(0, 16)}`)).flat().join() : '';
  const lots = win.lots.map(l => ({ l, b: { ...l, x: l.x + X0, z: l.z + Z0 } })).filter(({ b }) => { const c = boxOf(b), cx = (c[0] + c[1]) / 2, cz = (c[2] + c[3]) / 2; return inHalf(cx, cz, r); });
  const lotRes = lotsWithRes(win);
  return {
    h: wr.sha(Buffer.from(Uint16Array.from(h).buffer)).slice(0, 32),
    paint: wr.sha(tiles(win.blend), '|', tiles(tilesOf(win, T.blend0))).slice(0, 32), // by layer index: a texture added elsewhere changes no part
    roads: win.roads ? roadsView(moveRoads(cropRoads(win.roads, [r[0] - X0, r[1] - Z0, r[2] - X0, r[3] - Z0]).roads, 0, 0)) : '',
    lotsShape: wr.sha(lots.map(({ l }) => `${hex(l.id)}:${l.x.toFixed(2)}:${l.z.toFixed(2)}:${l.rot.toFixed(3)}:${l.sx}:${l.sz}:${l.name}`).sort().join()).slice(0, 32),
    lots: wr.sha(lots.map(({ l }) => resDigest(win, lotRes.get(l.id)!)).sort().join()).slice(0, 32),
  };
}

// ---- cut
export type CutOpts = { gameWorlds?: string; processes?: string[] };
export function cut(manifestFile: string, cx: number, cz: number, out: string, o: CutOpts = {}): { sidecar: Sidecar; log: string[] } {
  const m = wr.readManifest(manifestFile), G = m.gridM, log: string[] = [];
  wr.refuseIfBusy(o.processes ?? wr.TEST.processes);
  if (G % 512) throw new Error(`grid ${G} m: the window border (half a region) must be a multiple of the 256 m cell`);
  if (!m.regions.some(e => e.x === cx && e.z === cz)) throw new Error(`no region ${cx},${cz} in the set`);
  const side = out + '.window.json';
  for (const f of [out, side]) if (existsSync(f)) throw new Error(`refusing to overwrite ${f}`);
  const bad = wr.setRules(manifestFile, m, o.gameWorlds); if (bad.length) throw new Error(`set breaks docs/027: ${bad.join('; ')}`);
  const { parts, X0, Z0, W } = partsOf(m, cx, cz);
  const c = wr.checkSet(manifestFile, { gameWorlds: o.gameWorlds });
  const notOk = c.regions.filter(r => parts.some(p => p.exists && p.rx === r.x && p.rz === r.z) && r.result !== 'ok');
  if (notOk.length) throw new Error(`regions not in their stamped state: ${notOk.map(r => `${r.file} ${r.result} (${r.reasons.join('; ')})`).join(', ')}; run repair first`);
  const data = new Map<string, RD>();
  for (const p of parts.filter(q => q.exists)) {
    const f = wr.findWorld(manifestFile, p.file!, o.gameWorlds).path, d = readRD(f);
    if (d.S !== G || d.scale !== m.heightScale || d.maxH !== m.maxHeightM) throw new Error(`${p.file}: size, scale or max height differ from the set`);
    p.sha256 = wr.sha(readFileSync(f)); data.set(`${p.rx},${p.rz}`, d);
  }
  const at = (p: Part) => data.get(`${p.rx},${p.rz}`)!, centre = data.get(`${cx},${cz}`)!;
  const keys = [...data.values()].map(d => d.keys).sort((a, b) => b.length - a.length)[0];
  for (const [k, d] of data) if (!keysPrefix(d.keys, keys)) throw new Error(`region ${k}: paint palette is not a prefix of the longest one in the window (remap not built): run repair, or cut where the palettes agree`);
  const local = (p: Part, bx: number, bz: number) => [bx - p.rx * G, bz - p.rz * G];
  const fillAt = (bx: number, bz: number) => [Math.min(G, Math.max(0, bx - cx * G)), Math.min(G, Math.max(0, bz - cz * G))];
  const res: any[] = [], put = (type: number, data: Buffer, instance = 1n, group = 0) => res.push({ type, group, instance, data });
  const fromC = (t: number) => centre.w.get(t);
  // bounds, size copies, heights
  { const b = Buffer.from(centre.w.body(fromC(T.layer))); b.writeUInt32LE(W, 10); b.writeUInt32LE(W, 14); put(T.layer, b, fromC(T.layer).instance, fromC(T.layer).group); }
  if (fromC(T.desc)) { const r = fromC(T.desc), b = Buffer.from(centre.w.body(r)); b.writeUInt32LE(W, 28); b.writeUInt32LE(W, 32); put(T.desc, b, r.instance, r.group); }
  const n = W + 1, hb = Buffer.alloc(20 + n * n * 2); centre.hdr.copy(hb); hb.writeUInt32LE(n, 0); hb.writeUInt32LE(n, 4);
  let filled = 0;
  for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) {
    const bx = X0 + i, bz = Z0 + j, p = samplePart(parts, bx, bz), [lx, lz] = p ? local(p, bx, bz) : fillAt(bx, bz), d = p ? at(p) : centre;
    if (!p) filled++; hb.writeUInt16LE(d.hs[lz * (G + 1) + lx], 20 + (j * n + i) * 2);
  }
  put(T.height, hb, 1n, need(centre, T.height).group);
  // paint tiles, mask, paint header cells, 4 m grid, 256 m cells: by the part holding the cell centre (fill: the centre's nearest)
  const owner = (bx: number, bz: number, step: number) => { const p = cellPart(parts, bx, bz)!; if (p.exists) { const [lx, lz] = local(p, bx, bz); return { d: at(p), lx, lz }; } const [fx, fz] = fillAt(bx, bz); return { d: centre, lx: Math.min(G - step / 2, fx), lz: Math.min(G - step / 2, fz) }; };
  for (const t of [T.blend, T.blend0]) {
    const src = new Map([...data].map(([k, d]) => [k, tilesOf(d, t)])); if (!tilesOf(centre, t)) continue;
    const L = t === T.blend ? keys.length : 1, Tn = W / 16, Tg = G / 16, out: BlendMap = { w: W, h: W, layers: Array.from({ length: L }, () => new Map<number, Tile>()) };
    for (let tz = 0; tz < Tn; tz++) for (let tx = 0; tx < Tn; tx++) {
      const { d, lx, lz } = owner(X0 + tx * 16 + 8, Z0 + tz * 16 + 8, 16), m2 = src.get([...data].find(([, v]) => v === d)![0]);
      if (!m2) continue; const li = Math.floor(lz / 16) * Tg + Math.floor(lx / 16);
      m2.layers.forEach((l, k) => { const v = l.get(li); if (v !== undefined) out.layers[k].set(tz * Tn + tx, v); });
    }
    put(t, writeBlend(out, t), 1n, centre.w.get(t).group);
  }
  { const heads = [...data.values()].map(d => wtxtCells(d.w.body(need(d, T.wtxt)))), longest = [...data.values()].findIndex(d => d.keys === keys), cells: Buffer[] = [];
    const byD = new Map([...data.values()].map((d, i) => [d, heads[i]]));
    for (let z = 0; z < W; z += 256) for (let x = 0; x < W; x += 256) {
      const { d, lx, lz } = owner(X0 + x + 128, Z0 + z + 128, 256), cl = byD.get(d)!.cells, k = `${Math.floor(lx / 256) * 256},${Math.floor(lz / 256) * 256}`, rec = cl.get(k);
      if (rec) cells.push(moveCellRec(rec, x - Math.floor(lx / 256) * 256, z - Math.floor(lz / 256) * 256));
    }
    put(T.wtxt, writeWtxt(heads[longest].head, W, cells), 1n, need(centre, T.wtxt).group); }
  { const g4 = new Map([...data.values()].map(d => [d, grid4Of(d)])); if (g4.get(centre)) {
    const nc = W / 4, cg = G / 4, b = Buffer.alloc(16 + nc * nc * 5); g4.get(centre)!.copy(b, 0, 0, 16); b.writeUInt32LE(W, 4); b.writeUInt32LE(W, 8);
    for (let z = 0; z < nc; z++) for (let x = 0; x < nc; x++) { const { d, lx, lz } = owner(X0 + x * 4 + 2, Z0 + z * 4 + 2, 4), s = g4.get(d)!, i = Math.floor(lz / 4) * cg + Math.floor(lx / 4), j = z * nc + x;
      b.writeUInt32LE(s.readUInt32LE(16 + i * 4), 16 + j * 4); b[16 + nc * nc * 4 + j] = s[16 + cg * cg * 4 + i]; }
    put(T.grid4, b, 1n, centre.w.get(T.grid4).group); } }
  for (let z = 0; z < W; z += 256) for (let x = 0; x < W; x += 256) {
    const { d, lx, lz } = owner(X0 + x + 128, Z0 + z + 128, 256), lo = ((Math.floor(lz / 256) * 256) << 16 | Math.floor(lx / 256) * 256) >>> 0, nlo = ((z << 16) | x) >>> 0;
    for (const t of [T.cellA, T.cellB]) for (const r of d.w.res.filter((q: any) => q.type === t && Number(q.instance & 0xffffffffn) === lo)) {
      const b = Buffer.from(d.w.body(r)); if (t === T.cellA && b.length >= 24 && b.readUInt32LE(20) === lo) b.writeUInt32LE(nlo, 20);
      put(t, b, (r.instance >> 32n << 32n) | BigInt(nlo), r.group);
    }
  }
  put(T.cells, wg.growCellList(centre.w.body(need(centre, T.cells)), W), 1n, need(centre, T.cells).group);
  put(T.R, wr.emptyR(rt.parse(centre.w.body(need(centre, T.R))).version, W), 1n, need(centre, T.R).group);
  // lots wholly inside the window (record and object list moved), the rest of their region frozen
  const sc: Sidecar = { formatVersion: WINDOW_FORMAT, toolVersion: WINDOW_TOOL, set: m.set, centre: [cx, cz], gridM: G, windowM: W, origin: [X0, Z0], heightScale: m.heightScale, maxHeightM: m.maxHeightM,
    parts, lots: [], frozenLots: [], frozenPieces: 0, centreLayers: [], hiddenObjects: 0, windowSha256: '' };
  const win = [X0, Z0, X0 + W, Z0 + W] as Rect, lotIn = new Set<bigint>(), headers = new Map<bigint, { head: Buffer; ents: Buffer[] }>();
  for (const p of parts.filter(q => q.exists)) {
    const d = at(p), ox = p.rx * G - X0, oz = p.rz * G - Z0, lr = lotsWithRes(d);
    for (const l of d.lots) {
      const b = boxOf({ ...l, x: l.x + p.rx * G, z: l.z + p.rz * G }), inside = b[0] >= win[0] - E && b[1] <= win[2] + E && b[2] >= win[1] - E && b[3] <= win[3] + E;
      if (!inside) { if (overlap(b, [win[0], win[2], win[1], win[3]])) sc.frozenLots.push({ id: hex(l.id), box: b }); continue; }
      lotIn.add(l.id); sc.lots.push({ id: hex(l.id), home: [p.rx, p.rz] });
      for (const r of lr.get(l.id)!) res.push({ type: r.type, group: r.group, instance: r.instance, data: r.type === T_LOT ? wr.moveLot(d.w.body(r), ox, oz) : r.type === T_OBJLIST ? shiftObjectList(d.w.body(r), ox, 0, oz).data : d.w.body(r) });
    }
    for (const r of d.w.res.filter((q: any) => q.type === T_LAYERHDR)) {
      const b = d.w.body(r), h = parseLayerHeader(b), off = b.length - 4 - 12 * h.lots.length, e = headers.get(r.instance) ?? { head: Buffer.from(b.subarray(0, off)), ents: [] };
      for (let i = 0; i < h.lots.length; i++) if (lotIn.has(h.lots[i]) && sc.lots.find(x => x.id === hex(h.lots[i]))!.home.join() === `${p.rx},${p.rz}`) e.ents.push(Buffer.from(b.subarray(off + 4 + 12 * i, off + 16 + 12 * i)));
      headers.set(r.instance, e);
    }
  }
  // roads: each part's pieces wholly inside it; a gate pair on a seam joins into one junction
  const roadParts: Roads[] = [];
  for (const p of parts.filter(q => q.exists)) {
    const d = at(p); if (!d.roads) continue;
    const lr = [p.rect[0] - p.rx * G, p.rect[1] - p.rz * G, p.rect[2] - p.rx * G, p.rect[3] - p.rz * G] as Rect, cr = cropRoads(d.roads, lr);
    sc.frozenPieces += cr.partial.length; roadParts.push(moveRoads(cr.roads, p.rx * G - X0, p.rz * G - Z0));
  }
  put(T_ROAD, writeRoads(roadParts.length ? unionRoads(roadParts) : { nodes: [[], []], pieces: [[], []], refs: [], types: [] }), 1n, need(centre, T_ROAD).group);
  // the centre's layers whole (objects moved), its other resources; neighbours' layer objects are not shown
  const cl = layerInst(centre);
  for (const inst of cl) {
    sc.centreLayers.push(hex(inst));
    for (const t of LAYER_TYPES) for (const r of centre.w.res.filter((q: any) => q.type === t && q.instance === inst)) {
      if (t === T_LAYERHDR) continue;
      res.push({ type: t, group: r.group, instance: inst, data: t === T_OBJLIST ? shiftObjectList(centre.w.body(r), cx * G - X0, 0, cz * G - Z0).data : centre.w.body(r) });
    }
  }
  for (const [inst, e] of headers) { const cnt = Buffer.alloc(4); cnt.writeUInt32LE(e.ents.length); res.push({ type: T_LAYERHDR, group: 0, instance: inst, data: Buffer.concat([e.head, cnt, ...e.ents]) }); }
  for (const p of parts.filter(q => q.exists && !(q.rx === cx && q.rz === cz))) for (const r of at(p).w.res.filter((q: any) => q.type === T_OBJLIST && layerInst(at(p)).has(q.instance)))
    try { sc.hiddenObjects += rootsXZ(parseObjectList(at(p).w.body(r))).filter(x => inRect(x.x + p.rx * G, x.z + p.rz * G, win, 0)).length; } catch { /* not decoded: nothing shown either way */ }
  for (const r of otherRes(centre)) res.push({ type: r.type, group: r.group, instance: r.instance, data: centre.w.body(r) });
  const pkg = dbpf.writePackage(res), wd = readRD(writeTmp(pkg));
  for (const p of parts) p.views = views(wd, p, X0, Z0, G);
  sc.windowSha256 = wr.sha(pkg);
  mkdirSync(dirname(resolve(out)), { recursive: true });
  wr.put(out, pkg, dirname(resolve(out)), [o.gameWorlds]); wr.put(side, JSON.stringify(sc, null, 1) + '\n', dirname(resolve(out)), [o.gameWorlds]);
  log.push(`window ${W} m around region ${cx},${cz}: origin ${X0}, ${Z0} in the set; parts ${parts.filter(p => p.exists).length} of 9 (${filled} height samples filled from the centre at the set edge)`,
    `lots ${sc.lots.length} carried, ${sc.frozenLots.length} frozen at the window edge; road pieces ${pieceIds(wd.roads!).length} carried, ${sc.frozenPieces} frozen; centre layers ${sc.centreLayers.length} carried whole; neighbours' layer objects inside the window not shown: ${sc.hiddenObjects}`,
    `wrote ${out} (${(pkg.length / 1048576).toFixed(1)} MB) and ${basename(side)}`);
  return { sidecar: sc, log };
}
const need = (d: RD, t: number) => wr.need(d.w, t);
function writeTmp(b: Buffer) { const dir = mkdtempSync(join(tmpdir(), 'atlas-window-')), f = join(dir, 'w.world'); writeFileSync(f, b); return f; }

// ---- merge
export type MergeOpts = { sidecar?: string; repair?: boolean; gameWorlds?: string; processes?: string[] };
export function merge(manifestFile: string, edited: string, o: MergeOpts = {}): { written: string[]; log: string[] } {
  const sideFile = o.sidecar ?? edited + '.window.json', sc = JSON.parse(readFileSync(sideFile, 'utf8')) as Sidecar, m = wr.readManifest(manifestFile), log: string[] = [];
  if (sc.formatVersion !== WINDOW_FORMAT || sc.set !== m.set || sc.gridM !== m.gridM) throw new Error(`${sideFile}: not a format ${WINDOW_FORMAT} window of set ${m.set} at ${m.gridM} m`);
  wr.refuseIfBusy(o.processes ?? wr.TEST.processes);
  const bad = wr.setRules(manifestFile, m, o.gameWorlds); if (bad.length) throw new Error(`set breaks docs/027: ${bad.join('; ')}`);
  const G = sc.gridM, W = sc.windowM, [X0, Z0] = sc.origin, [cx, cz] = sc.centre, refuse: string[] = [];
  // the sources must be as cut
  const data = new Map<string, RD>(), files = new Map<string, string>();
  for (const p of sc.parts) {
    const e = m.regions.find(r => r.x === p.rx && r.z === p.rz);
    if (!!e !== p.exists) { refuse.push(`region ${p.rx},${p.rz} ${e ? 'added' : 'removed'} since the cut`); continue; }
    if (!e) continue;
    const f = wr.findWorld(manifestFile, e.file, o.gameWorlds).path;
    if (!existsSync(f) || wr.sha(readFileSync(f)) !== p.sha256) { refuse.push(`${e.file} changed since the cut: cut a new window`); continue; }
    data.set(`${p.rx},${p.rz}`, readRD(f)); files.set(`${p.rx},${p.rz}`, f);
  }
  if (refuse.length) throw new Error(`merge refused, nothing written: ${refuse.join('; ')}`);
  const buf = existsSync(join(dirname(edited), basename(edited).replace(/\.world$/i, ''))) ? pack(edited, true).out : readFileSync(edited), win: RD = { ...wr.readRegion(buf), file: edited };
  if (win.S !== W || win.origin[0] || win.origin[1] || win.scale !== sc.heightScale || win.maxH !== sc.maxHeightM) throw new Error(`merge refused, nothing written: the window is ${win.S} m / scale ${win.scale} / max height ${win.maxH} m / origin ${win.origin}, cut as ${W} m / ${sc.heightScale} / ${sc.maxHeightM} m / 0,0`);
  const key = (p: Part) => `${p.rx},${p.rz}`, isCentre = (p: Part) => p.rx === cx && p.rz === cz;
  // what changed, per part
  const changed = new Map<string, Set<string>>();
  for (const p of sc.parts) {
    const v = views(win, p, X0, Z0, G), ch = new Set(Object.keys(v).filter(k => v[k] !== p.views![k]));
    if (ch.has('lots')) ch.add('lotsShape');
    changed.set(key(p), ch);
    const primary = [...ch].filter(k => k !== 'lots'); // lot contents may be re-encoded by a CAW save; shape is what counts here
    if (!p.exists && ch.size) refuse.push(`edits in part ${key(p)} where the set has no region (${[...ch].join(', ')})`);
    else if (p.main && primary.length) refuse.push(`edits in the main world's part (${primary.join(', ')}): no tool writes the main world, edit it in CAW directly`);
  }
  // lots: home by the set grid, no seam crossing, not over a frozen lot, new ids unique in the set
  const cutLots = new Map(sc.lots.map(l => [l.id, l.home])), homes = new Map<bigint, string>(), elsewhere = new Set(m.regions.flatMap(e => e.lotIds));
  for (const id of cutLots.keys()) elsewhere.delete(id);
  for (const l of win.lots) {
    const b = { ...l, x: l.x + X0, z: l.z + Z0 };
    let home: [number, number]; try { home = wr.lotRegion(b, G); } catch (e) { refuse.push((e as Error).message); continue; }
    const p = sc.parts.find(q => q.rx === home[0] && q.rz === home[1]);
    if (!p?.exists) { refuse.push(`lot "${l.name}" lies where the set has no region`); continue; }
    const box = boxOf(b), fz = sc.frozenLots.find(f => overlap(box, f.box)); // lots never overlap: an overlap is a new or moved lot
    if (fz) refuse.push(`lot "${l.name}" overlaps lot ${fz.id}, frozen at the window edge`);
    if (!cutLots.has(hex(l.id)) && elsewhere.has(hex(l.id))) refuse.push(`new lot "${l.name}" has id ${hex(l.id)}, used elsewhere in the set`);
    const was = cutLots.get(hex(l.id)); if (was && was.join() !== home.join()) { changed.get(key(p))!.add('lotsShape'); changed.get(was.join())!.add('lotsShape'); }
    homes.set(l.id, key(p));
  }
  for (const [id, home] of cutLots) if (!win.lots.some(l => hex(l.id) === id)) changed.get(home.join())!.add('lotsShape'); // deleted in the window
  // roads: every piece inside one part
  if (win.roads) for (const { p: pc } of pieceIds(win.roads)) {
    const q = pts(pc).map(([x, z]) => [x + X0, z + Z0]);
    if (!sc.parts.some(p => q.every(([x, z]) => inRect(x, z, p.rect)))) refuse.push(`road piece at ${q[0][0].toFixed(1)}, ${q[0][1].toFixed(1)} crosses a seam: end it in a junction on the seam (a gate)`);
  }
  // objects: the centre's layers; a changed or new object stays inside the centre region
  const centreP = sc.parts.find(isCentre)!, centre = data.get(key(centreP))!, cRect: Rect = [cx * G - X0, cz * G - Z0, (cx + 1) * G - X0, (cz + 1) * G - Z0];
  const winLayers = new Map<bigint, any[]>();
  for (const inst of layerInst(win)) winLayers.set(inst, win.w.res.filter((r: any) => r.instance === inst && r.type !== T_LAYERHDR && LAYER_TYPES.includes(r.type)));
  let objChanged = false;
  for (const id of sc.centreLayers) if (!winLayers.has(BigInt(id))) refuse.push(`centre layer ${id} is missing from the save`);
  for (const [inst, rs] of winLayers) {
    const ol = rs.find(r => r.type === T_OBJLIST); if (!ol) continue;
    const before = new Map<bigint, ObjRec>(), orig = centre.w.res.find((r: any) => r.type === T_OBJLIST && r.instance === inst);
    if (orig) for (const r of parseObjectList(shiftObjectList(centre.w.body(orig), cx * G - X0, 0, cz * G - Z0).data).recs) before.set(r.id, r);
    let after; try { after = parseObjectList(win.w.body(ol)); } catch (e) { refuse.push(`layer ${hex(inst)}: ${(e as Error).message}`); continue; }
    const roots = new Map(rootsXZ(after).map(x => [x.id, x]));
    const same = (a: ObjRec, b?: ObjRec) => !!b && a.parent === b.parent && (a.t === null) === (b.t === null) && (a.t === null || (a.pos.every((v, i) => Math.abs(v - b.pos[i]) <= MOVE) && a.quat.every((v, i) => Math.abs(v - b.quat[i]) <= MOVE)));
    for (const r of after.recs) {
      if (same(r, before.get(r.id))) continue;
      objChanged = true; const at = roots.get(r.id);
      if (at && !inRect(at.x, at.z, cRect)) refuse.push(`object ${hex(r.id)} ${before.has(r.id) ? 'moved' : 'placed'} outside the centre region (at ${at.x.toFixed(1)}, ${at.z.toFixed(1)} in the window): objects of a neighbour are edited in its own window`);
    }
    if (after.recs.length !== before.size) objChanged = true;
  }
  if (objChanged) changed.get(key(centreP))!.add('objects');
  const winOther = otherRes(win); if (resDigest(win, winOther) !== resDigest(centre, otherRes(centre))) changed.get(key(centreP))!.add('other');
  if (centreP.main && changed.get(key(centreP))!.has('objects')) refuse.push('object edits in the main world: no tool writes it, edit it in CAW directly');
  // palette: the region's palette extended at the end
  for (const p of sc.parts.filter(q => q.exists && !q.main && changed.get(key(q))!.size)) if (!keysPrefix(data.get(key(p))!.keys, win.keys)) refuse.push(`${p.file}: the window's paint palette does not extend the region's (layers reordered or dropped; remap not built)`);
  if (refuse.length) throw new Error(`merge refused, nothing written: ${[...new Set(refuse)].join('; ')}`);

  // ---- write: the changed non-main parts, the manifest marked pending first (a crash leaves them closed for check)
  for (const p of sc.parts.filter(q => q.main && changed.get(key(q))!.has('lots'))) log.push(`lot contents changed in the main world's part: not written (no tool writes the main world)`);
  const todo = sc.parts.filter(p => p.exists && !p.main && changed.get(key(p))!.size);
  if (!todo.length) { log.push('nothing changed in the window: no region written'); return { written: [], log }; }
  const mm = wr.readManifest(manifestFile); for (const e of mm.regions) if (todo.some(p => p.rx === e.x && p.rz === e.z)) e.pending = true; wr.writeManifest(manifestFile, mm);
  const written: string[] = [];
  for (const p of todo) {
    const d = data.get(key(p))!, ch = changed.get(key(p))!, ox = p.rx * G - X0, oz = p.rz * G - Z0, lr: Rect = [p.rect[0] - p.rx * G, p.rect[1] - p.rz * G, p.rect[2] - p.rx * G, p.rect[3] - p.rz * G];
    const wRect: Rect = [p.rect[0] - X0, p.rect[1] - Z0, p.rect[2] - X0, p.rect[3] - Z0], n = G + 1, wn = W + 1;
    let res = [...d.w.res];
    const set = (t: number, body: Buffer) => { const r = res.find((x: any) => x.type === t && x.instance === 1n); if (r) { const c = { ...r }; wr.setBody(c, body); res[res.indexOf(r)] = c; } };
    if (ch.has('h')) {
      for (let z = lr[1]; z <= lr[3]; z++) for (let x = lr[0]; x <= lr[2]; x++) d.hs[z * n + x] = win.hs[(z + oz) * wn + x + ox]; // window = local + (ox, oz)
      const hb = Buffer.alloc(20 + n * n * 2); d.hdr.copy(hb); for (let i = 0; i < d.hs.length; i++) hb.writeUInt16LE(d.hs[i], 20 + i * 2); set(T.height, hb);
      // terrain cells and the 4 m grid follow the heights (CAW rebuilt them in the window)
      const g4w = grid4Of(win), g4r = grid4Of(d);
      if (g4w && g4r) { const b = Buffer.from(g4r), nc = G / 4, wc = W / 4;
        for (let z = lr[1] / 4; z < lr[3] / 4; z++) for (let x = lr[0] / 4; x < lr[2] / 4; x++) { const i = z * nc + x, j = (z + oz / 4) * wc + x + ox / 4; b.writeUInt32LE(g4w.readUInt32LE(16 + j * 4), 16 + i * 4); b[16 + nc * nc * 4 + i] = g4w[16 + wc * wc * 4 + j]; }
        set(T.grid4, b); }
      for (const t of [T.cellA, T.cellB]) res = res.map((r: any) => {
        if (r.type !== t) return r; const lo = Number(r.instance & 0xffffffffn), x = lo & 0xffff, z = lo >>> 16; if (!inHalf(x + 1, z + 1, lr)) return r;
        const wlo = (((z + oz) << 16) | (x + ox)) >>> 0, src = win.w.res.find((q: any) => q.type === t && Number(q.instance & 0xffffffffn) === wlo && q.instance >> 32n === r.instance >> 32n); if (!src) return r;
        const b = Buffer.from(win.w.body(src)); if (t === T.cellA && b.length >= 24 && b.readUInt32LE(20) === wlo) b.writeUInt32LE(lo, 20); const c = { ...r }; wr.setBody(c, b); return c;
      });
    }
    if (ch.has('paint') || ch.has('h')) {
      for (const t of [T.blend, T.blend0]) {
        const rm = tilesOf(d, t), wm = tilesOf(win, t); if (!rm || !wm) continue;
        const Tg = G / 16, Tw = W / 16; while (rm.layers.length < wm.layers.length) rm.layers.push(new Map());
        rm.layers.forEach((l, li) => { for (const idx of [...l.keys()]) if (inHalf((idx % Tg) * 16 + 8, Math.floor(idx / Tg) * 16 + 8, lr)) l.delete(idx);
          for (const [idx, v] of wm.layers[li] ?? []) { const x = (idx % Tw) * 16 - ox, z = Math.floor(idx / Tw) * 16 - oz; if (inHalf(x + 8, z + 8, lr)) l.set((z / 16) * Tg + x / 16, v); } });
        set(t, writeBlend(rm, t));
      }
      const rw = wtxtCells(d.w.body(need(d, T.wtxt))), ww = wtxtCells(win.w.body(need(win, T.wtxt))), cells: Buffer[] = [];
      for (const [k, rec] of rw.cells) { const [x, z] = k.split(',').map(Number); if (!inHalf(x + 1, z + 1, lr)) cells.push(rec); }
      for (const [k, rec] of ww.cells) { const [x, z] = k.split(',').map(Number); if (inHalf(x - ox + 1, z - oz + 1, lr)) cells.push(moveCellRec(rec, -ox, -oz)); }
      cells.sort((a, b) => a.readUInt32LE(8) - b.readUInt32LE(8) || a.readUInt32LE(4) - b.readUInt32LE(4));
      set(T.wtxt, writeWtxt(win.keys.length > d.keys.length ? ww.head : rw.head, G, cells));
    }
    if (ch.has('roads')) {
      const base = d.roads ?? { nodes: [[], []], pieces: [[], []], refs: [], types: [] }, inner = new Set(pieceIds(base).filter(({ p: pc }) => pts(pc).every(([x, z]) => inRect(x, z, lr))).map(x => x.id));
      const keepBase = new Set<number>();
      for (const { id } of pieceIds(base)) if (!inner.has(id)) keepBase.add(id);
      for (const { v, id } of nodeIds(base)) { const linked = v.links.filter((l: any) => keepBase.has(l.id)); if (linked.length || !inRect(v.x, v.z, lr)) keepBase.add(id); }
      const add = win.roads ? moveRoads(cropRoads(win.roads, wRect).roads, -ox, -oz) : { nodes: [[], []], pieces: [[], []], refs: [], types: [] } as Roads;
      set(T_ROAD, writeRoads(unionRoads([subset(base, id => keepBase.has(id)), add])));
    }
    if (ch.has('lotsShape') || ch.has('lots')) {
      const out = new Set(sc.lots.filter(l => l.home.join() === key(p)).map(l => BigInt(l.id))), inWin = win.lots.filter(l => homes.get(l.id) === key(p));
      for (const l of inWin) out.add(l.id);
      res = res.filter((r: any) => !out.has(r.instance));
      const wlr = lotsWithRes(win);
      for (const l of inWin) for (const r of wlr.get(l.id)!) res.push({ type: r.type, group: r.group, instance: r.instance, data: r.type === T_LOT ? wr.moveLot(win.w.body(r), -ox, -oz) : r.type === T_OBJLIST ? shiftObjectList(win.w.body(r), -ox, 0, -oz).data : win.w.body(r) });
      const added = new Set(inWin.map(l => l.id));
      for (const wh of win.w.res.filter((r: any) => r.type === T_LAYERHDR)) {
        const b = win.w.body(wh), h = parseLayerHeader(b), off = b.length - 4 - 12 * h.lots.length, ents: Buffer[] = [];
        for (let i = 0; i < h.lots.length; i++) if (added.has(h.lots[i])) ents.push(Buffer.from(b.subarray(off + 4 + 12 * i, off + 16 + 12 * i)));
        const rh = res.find((r: any) => r.type === T_LAYERHDR && r.instance === wh.instance);
        if (rh) { const rb = wr.editLayerHeader(d.w.body(rh), id => !out.has(id)), cnt = Buffer.alloc(4), hh = parseLayerHeader(rb); cnt.writeUInt32LE(hh.lots.length + ents.length);
          const c = { ...rh }; wr.setBody(c, Buffer.concat([rb.subarray(0, rb.length - 4 - 12 * hh.lots.length), cnt, rb.subarray(rb.length - 12 * hh.lots.length), ...ents])); res[res.indexOf(rh)] = c; }
        else if (ents.length) { const cnt = Buffer.alloc(4); cnt.writeUInt32LE(ents.length); res.push({ type: T_LAYERHDR, group: wh.group, instance: wh.instance, data: Buffer.concat([b.subarray(0, off), cnt, ...ents]) }); }
      }
      for (const rh of res.filter((r: any) => r.type === T_LAYERHDR && !win.w.res.some((q: any) => q.type === T_LAYERHDR && q.instance === r.instance))) { const i = res.indexOf(rh), c = { ...rh }; wr.setBody(c, wr.editLayerHeader(d.w.body(rh), id => !out.has(id))); res[i] = c; }
    }
    if (isCentre(p) && ch.has('objects')) {
      for (const [inst, rs] of winLayers) {
        res = res.filter((r: any) => !(r.instance === inst && r.type !== T_LAYERHDR && LAYER_TYPES.includes(r.type)));
        for (const r of rs) res.push({ type: r.type, group: r.group, instance: inst, data: r.type === T_OBJLIST ? shiftObjectList(win.w.body(r), -(cx * G - X0), 0, -(cz * G - Z0)).data : win.w.body(r) });
        if (!res.some((r: any) => r.type === T_LAYERHDR && r.instance === inst)) { const wh = win.w.res.find((r: any) => r.type === T_LAYERHDR && r.instance === inst); res.push({ type: T_LAYERHDR, group: wh.group, instance: inst, data: wr.editLayerHeader(win.w.body(wh), id => homes.get(id) === key(p)) }); }
      }
    }
    if (isCentre(p) && ch.has('other')) { const old = new Set(otherRes(d)); res = res.filter(r => !old.has(r)); for (const r of winOther) res.push({ type: r.type, group: r.group, instance: r.instance, data: win.w.body(r) }); }
    const f = files.get(key(p))!;
    if (p.main || basename(f).toLowerCase() === wr.NAMES.region(m.set, 0, 0).toLowerCase()) throw new Error(`internal: merge would write the main world ${p.file}`);
    wr.put(f, dbpf.writePackage(res), dirname(manifestFile), [o.gameWorlds]); written.push(p.file!);
    log.push(`${p.file}: written (${[...ch].sort().join(', ')})`);
  }
  if (o.repair !== false) { const r = wr.repair(manifestFile, { gameWorlds: o.gameWorlds, processes: o.processes ?? wr.TEST.processes }); log.push(...r.log.map(l => `repair: ${l}`)); }
  else log.push('repair not run (--no-repair): the written regions stay pending until it runs');
  return { written, log };
}

// ---- self-checks: synthetic 3 x 3 and 2 x 2 sets of 512 m regions (window 1024 m, border 256 m)
const u32b = (...v: number[]) => { const b = Buffer.alloc(v.length * 4); v.forEach((x, i) => b.writeUInt32LE(x >>> 0, i * 4)); return b; };
const synthSet = (tmp: string, size: number, extra: Parameters<typeof wr.synthWorld>[0] = { size }, add: any[] = []) => {
  const src = join(tmp, `block${size}.world`), root = join(tmp, 'root' + Math.random().toString(36).slice(2, 7)), w = wg.readWorld(wr.synthWorld({ ...extra, size }));
  writeFileSync(src, dbpf.writePackage([...w.res, ...add])); wr.split(src, 'Syn', root, { grid: 512 }); mkdirSync(wr.NAMES.savesDir(root), { recursive: true });
  const mf = join(wr.NAMES.setDir(root, 'Syn'), 'Syn.atlas.json');
  return { root, mf, f: (x: number, z: number) => join(wr.NAMES.worldsDir(root), wr.NAMES.region('Syn', x, z)), out: join(root, 'win', 'SynWin.world') };
};
const edit = (f: string, fn: (d: RD) => void) => { const d = readRD(f); fn(d); const n = d.S + 1, hb = Buffer.alloc(20 + n * n * 2); d.hdr.copy(hb); for (let i = 0; i < d.hs.length; i++) hb.writeUInt16LE(d.hs[i], 20 + i * 2); wr.setBody(wr.need(d.w, T.height), hb); if (d.roads) wr.setBody(wr.need(d.w, T_ROAD), writeRoads(d.roads)); writeFileSync(f, dbpf.writePackage(d.w.res)); };
const SC = 1 / 64;
export function selfCheck() {
  Object.assign(wr.RULES, { mainM: 512 }); wr.TEST.processes = [];
  const tmp = mkdtempSync(join(tmpdir(), 'atlas-window-'));
  try {
    // a 3 x 3 set: lots inside the window, one crossing its edge, a road with a gate on the x seam 1|2 (block x 1024)
    const h = (x: number, z: number) => 10 + x / 200 + z / 300, J = 1024, zj = 700;
    const roads: Roads = { nodes: [[{ x: J, z: zj, a: 0, kind: 1, links: [{ slot: 0, id: 2, flag: 0 }, { slot: 2, id: 3, flag: 0 }] }], []],
      pieces: [[{ pts: [J - 100, zj, J - 60, zj, J - 30, zj, J, zj], kind: 1, b: 0, links: [{ slot: 1, id: 1, flag: 0 }] }, { pts: [J, zj, J + 30, zj, J + 60, zj, J + 100, zj], kind: 1, b: 0, links: [{ slot: 0, id: 1, flag: 0 }] }], []],
      refs: [], types: [Buffer.concat([u32b(7), Buffer.from('asphalt', 'utf16le'), ...Array.from({ length: 7 }, () => Buffer.concat([Buffer.alloc(40), u32b(0), u32b(0)]))])] };
    const lots = [{ name: 'In', x: 700, z: 700, sx: 30, sz: 30, id: 0x10n }, { name: 'Band', x: 1100, z: 600, sx: 20, sz: 20, id: 0x11n }, { name: 'Edge', x: 1270, z: 900, sx: 20, sz: 20, id: 0x12n }, { name: 'Out', x: 100, z: 100, sx: 20, sz: 20, id: 0x13n }];
    const s = synthSet(tmp, 1536, { size: 1536, h, lots, roads }, [{ type: T_OBJLIST, group: 0, instance: 0x11n, data: synthObjectList([{ id: 0x5000n, pos: [1105, 10, 605] }]) }]);
    // CW-5: give the centre region real layer objects and a lot an object list (split moved the lot's list with it)
    edit(s.f(1, 1), d => { d.w.res.push({ type: T_OBJLIST, group: 0, instance: 0x77n, data: synthObjectList([{ id: 0x4646n, pos: [100, 12, 200] }, { id: 0x4647n, pos: [0, 0, 1], parent: 0x4646n }, { id: 0x4648n, pos: [500, 12, 500] }]) }); });
    assert.deepEqual(parseObjectList(readRD(s.f(2, 1)).w.body(readRD(s.f(2, 1)).w.res.find((r: any) => r.type === T_OBJLIST && r.instance === 0x11n))).recs[0].pos, [1100 + 5 - 1024, 10, 600 + 5 - 512], 'split moved the lot object list with its lot');
    wr.repair(s.mf, { processes: [] });
    assert.deepEqual(wr.results(wr.checkSet(s.mf)), Object.fromEntries([0, 1, 2].flatMap(z => [0, 1, 2].map(x => [`${x},${z}`, 'ok']))));
    const c = cut(s.mf, 1, 1, s.out), sc = c.sidecar;
    assert.deepEqual([sc.origin, sc.windowM, sc.parts.length, sc.parts.filter(p => p.exists).length], [[256, 256], 1024, 9, 9]);
    const w = readRD(s.out);
    assert.equal(w.S, 1024); for (const [x, z] of [[0, 0], [256, 256], [1024, 1024], [512, 700], [768, 768]]) assert.equal(w.hs[z * 1025 + x], Math.round(h(x + 256, z + 256) / SC), `height ${x},${z}`);
    assert.deepEqual(w.lots.map(l => [l.name, l.x, l.z]).sort(), [['Band', 844, 344], ['In', 444, 444]]);
    assert.deepEqual(sc.frozenLots.map(f => f.id), [hex(0x12n)]); assert.match(c.log.join('\n'), /lots 2 carried, 1 frozen/);
    assert.deepEqual([w.roads!.nodes[0].length, w.roads!.pieces[0].length, w.roads!.nodes[0][0].links.map(l => [l.slot, l.id])], [1, 2, [[0, 2], [2, 3]]]); // gate pair joined into one junction
    const wo = parseObjectList(w.w.body(w.w.res.find((r: any) => r.type === T_OBJLIST && r.instance === 0x77n)));
    assert.deepEqual(wo.recs.map(r => [r.pos[0], r.pos[2]]), [[356, 456], [0, 1], [756, 756]], 'centre objects moved by the border');
    assert.deepEqual(parseObjectList(w.w.body(w.w.res.find((r: any) => r.type === T_OBJLIST && r.instance === 0x11n))).recs[0].pos, [1105 - 256, 10, 605 - 256], 'lot objects move with the lot');
    assert.throws(() => cut(s.mf, 1, 1, s.out), /refusing to overwrite/);
    // 1. unchanged: nothing written
    const before = [0, 1, 2].flatMap(z => [0, 1, 2].map(x => wr.sha(readFileSync(s.f(x, z)))));
    assert.deepEqual(merge(s.mf, s.out).written, []);
    assert.deepEqual([0, 1, 2].flatMap(z => [0, 1, 2].map(x => wr.sha(readFileSync(s.f(x, z))))), before);
    // 2. heights raised in the centre and in the east band, a lot moved inside the centre, an object moved: written back
    const edited = join(s.root, 'win', 'Edited.world'); writeFileSync(edited + '.window.json', readFileSync(s.out + '.window.json'));
    const ew = readRD(s.out);
    for (let z = 400; z <= 600; z++) for (let x = 400; x <= 900; x++) ew.hs[z * 1025 + x] += 2 / SC; // x 400..900 crosses the seam at window x 768
    { const lr = ew.w.res.find((r: any) => r.type === T_LOT && r.instance === 0x10n); wr.setBody(lr, wr.moveLot(ew.w.body(lr), 20, 0)); }
    { const r = ew.w.res.find((q: any) => q.type === T_OBJLIST && q.instance === 0x77n), b = Buffer.from(ew.w.body(r)), rec = parseObjectList(b).recs[2]; b.writeFloatLE(700, rec.t!); wr.setBody(r, b); }
    const save = (d: RD, f: string) => { const n = d.S + 1, hb = Buffer.alloc(20 + n * n * 2); d.hdr.copy(hb); for (let i = 0; i < d.hs.length; i++) hb.writeUInt16LE(d.hs[i], 20 + i * 2); wr.setBody(wr.need(d.w, T.height), hb); if (d.roads) wr.setBody(wr.need(d.w, T_ROAD), writeRoads(d.roads)); writeFileSync(f, dbpf.writePackage(d.w.res)); };
    save(ew, edited);
    const r2 = merge(s.mf, edited);
    assert.deepEqual(r2.written.sort(), ['Syn_r01_01.world', 'Syn_r02_01.world'], r2.log.join('\n'));
    const d11 = readRD(s.f(1, 1)), d21 = readRD(s.f(2, 1));
    assert.equal(d11.hs[(500 - 256) * 513 + 500 - 256] * SC, Math.round(h(756, 756) / SC) * SC + 2); assert.equal(d21.hs[(500 - 256) * 513 + 900 - 768] * SC, Math.round(h(1156, 756) / SC) * SC + 2);
    assert.deepEqual(wr.edgeRow(d11, 'xMax'), wr.edgeRow(d21, 'xMin'), 'seam rows equal');
    assert.deepEqual(d11.lots.map(l => [l.name, l.x, l.z]), [['In', 208, 188]]);
    assert.deepEqual(parseObjectList(d11.w.body(d11.w.res.find((r: any) => r.type === T_OBJLIST && r.instance === 0x77n))).recs.map(r => [r.pos[0], r.pos[2]]), [[100, 200], [0, 1], [444, 500]]);
    assert.deepEqual(d21.lots.map(l => l.name).sort(), ['Band', 'Edge'], 'untouched and frozen lots stay');
    assert.deepEqual(wr.results(wr.checkSet(s.mf)), Object.fromEntries([0, 1, 2].flatMap(z => [0, 1, 2].map(x => [`${x},${z}`, 'ok']))), 'set ok after merge + repair');
    assert.ok(r2.log.some(l => /repair: manifest restamped/.test(l)), r2.log.join('\n'));
    // 3. refusals (each from a fresh cut): stale source, seam lot, frozen overlap, seam road, object out of the centre, clash
    const fresh = () => { const o = join(s.root, 'win', `W${Math.random().toString(36).slice(2, 7)}.world`); cut(s.mf, 1, 1, o); return { o, d: readRD(o) }; };
    const refusedWith = (fn: (d: RD) => void, re: RegExp) => { const { o, d } = fresh(); fn(d); save(d, o); const shaAll = [0, 1, 2].map(x => wr.sha(readFileSync(s.f(x, 1)))); assert.throws(() => merge(s.mf, o), re); assert.deepEqual([0, 1, 2].map(x => wr.sha(readFileSync(s.f(x, 1)))), shaAll, 'refused merge wrote nothing'); };
    const addLot = (d: RD, name: string, x: number, z: number, id: bigint, sx = 20) => { const src = d.w.res.find((r: any) => r.type === T_LOT), b = Buffer.from(d.w.body(src)), o2 = b.length - 24;
      b.writeFloatLE(x, o2); b.writeFloatLE(z, o2 + 8); b.writeUInt32LE(sx, o2 + 16); const nb = Buffer.concat([b.subarray(0, 26), u32b(name.length), Buffer.from(name, 'utf16le'), b.subarray(30 + 2 * parseLot(b).name.length)]); d.w.res.push({ type: T_LOT, group: src.group, instance: id, data: nb }); };
    refusedWith(d => addLot(d, 'Seam', 760, 300, 0x900n), /lot "Seam" .* crosses a seam/);
    refusedWith(d => addLot(d, 'Over', 995, 640, 0x901n), /lot "Over" overlaps lot 0x0000000000000012, frozen/);
    refusedWith(d => addLot(d, 'Clash', 300, 300, 0x13n), /new lot "Clash" has id 0x0000000000000013, used elsewhere/);
    refusedWith(d => { d.roads!.pieces[0][1].pts = [760, 444, 780, 444, 800, 444, 820, 444]; }, /road piece at 1016\.0, 700\.0 crosses a seam/);
    refusedWith(d => { const r = d.w.res.find((q: any) => q.type === T_OBJLIST && q.instance === 0x77n), b = Buffer.from(d.w.body(r)); b.writeFloatLE(900, parseObjectList(b).recs[0].t!); wr.setBody(r, b); }, /object 0x0000000000004646 moved outside the centre region/);
    refusedWith(d => { d.w.res = d.w.res.filter((r: any) => !(r.type === T_OBJLIST && r.instance === 0x77n) && !(r.type === T_LAYERHDR && r.instance === 0x77n)); }, /centre layer 0x0000000000000077 is missing/);
    refusedWith(d => { for (let i = 0; i < 100; i++) d.hs[10 * 1025 + i] += 64; }, /edits in the main world's part \(h\)/);
    { const { o } = fresh(); edit(s.f(2, 1), d => { d.hs[5] += 1; }); assert.throws(() => merge(s.mf, o), /Syn_r02_01\.world changed since the cut/); wr.repair(s.mf, { processes: [] }); }
    assert.throws(() => merge(s.mf, edited, { processes: ['CAW.exe'] }), /refusing while CAW\.exe runs/);
    // 4. a 2 x 2 set, window at (1,1): five parts have no region and are filled; an edit there is refused
    const t2 = synthSet(tmp, 1024, { size: 1024, h }), c2 = cut(t2.mf, 1, 1, t2.out);
    assert.deepEqual([c2.sidecar.parts.filter(p => p.exists).length, c2.sidecar.origin], [4, [256, 256]]); assert.match(c2.log.join(), /height samples filled/);
    const w2 = readRD(t2.out); assert.equal(w2.hs[1024 * 1025 + 1024], w2.hs[768 * 1025 + 768], 'fill = the centre corner sample');
    for (let i = 900; i < 1000; i++) w2.hs[1000 * 1025 + i] += 64; save(w2, t2.out);
    assert.throws(() => merge(t2.mf, t2.out), /edits in part 2,2 where the set has no region/);
    assert.throws(() => cut(t2.mf, 3, 3, join(t2.root, 'x.world')), /no region 3,3/);
  } finally { rmSync(tmp, { recursive: true, force: true }); Object.assign(wr.RULES, { mainM: 2048 }); wr.TEST.processes = undefined; }
  console.log('window self-check OK');
}
// Real-file round trip: split a 4096 m block (copy) into a temp root, cut the window at (1,1), merge with no edit
// (nothing written), then raise 64 samples in the centre and merge (one region written, the set ok after repair).
export function realCheck(block: string) {
  const tmp = mkdtempSync(join(tmpdir(), 'atlas-window-real-')), t0 = Date.now();
  try {
    wr.TEST.processes = []; const root = join(tmp, 'root'); wr.split(resolve(block), 'Real', root); const mf = join(wr.NAMES.setDir(root, 'Real'), 'Real.atlas.json');
    const out = join(tmp, 'win', 'RealWin.world'), c = cut(mf, 1, 1, out); c.log.forEach(l => console.log(l));
    const m0 = merge(mf, out); console.log(`unchanged merge: ${m0.written.length} written`); assert.equal(m0.written.length, 0);
    const d = readRD(out); for (let z = 2000; z < 2008; z++) for (let x = 2000; x < 2008; x++) d.hs[z * 4097 + x] += 64;
    const n = d.S + 1, hb = Buffer.alloc(20 + n * n * 2); d.hdr.copy(hb); for (let i = 0; i < d.hs.length; i++) hb.writeUInt16LE(d.hs[i], 20 + i * 2); wr.setBody(wr.need(d.w, T.height), hb);
    const ed = join(tmp, 'win', 'RealEd.world'); writeFileSync(ed, dbpf.writePackage(d.w.res)); writeFileSync(ed + '.window.json', readFileSync(out + '.window.json'));
    const m1 = merge(mf, ed); console.log(`edited merge: ${m1.written.join(', ')}`); assert.deepEqual(m1.written, ['Real_r01_01.world']);
    const r = wr.checkSet(mf); assert.ok(r.regions.every(x => x.result === 'ok'), JSON.stringify(wr.results(r)));
    console.log(`real round trip OK (${((Date.now() - t0) / 1000).toFixed(0)} s, ${statSync(out).size} bytes window)`);
  } finally { rmSync(tmp, { recursive: true, force: true }); wr.TEST.processes = undefined; }
}

export function windowMain(args: string[]) {
  const val = (k: string) => { const i = args.indexOf(`--${k}`); return i >= 0 ? args[i + 1] : undefined; };
  if (args.includes('--self-check')) return selfCheck();
  if (val('real')) return realCheck(val('real')!);
  const [cmd, ...rest] = args, pos = rest.filter((a, i) => !a.startsWith('--') && !(i > 0 && rest[i - 1].startsWith('--') && rest[i - 1] !== '--no-repair'));
  if (cmd === 'cut') {
    const cs = (val('centre') ?? '').split(',').map(Number);
    if (pos.length !== 1 || cs.length !== 2 || !cs.every(Number.isInteger) || !val('out')) throw new Error('usage: window cut <set>.atlas.json --centre x,z --out <Name>.world');
    cut(resolve(pos[0]), cs[0], cs[1], resolve(val('out')!), { gameWorlds: val('game-worlds') }).log.forEach(l => console.log(l));
  } else if (cmd === 'merge') {
    if (pos.length !== 2) throw new Error('usage: window merge <set>.atlas.json <edited>.world [--window <sidecar>] [--no-repair]');
    const r = merge(resolve(pos[0]), resolve(pos[1]), { sidecar: val('window') && resolve(val('window')!), repair: !args.includes('--no-repair'), gameWorlds: val('game-worlds') });
    r.log.forEach(l => console.log(l)); console.log(`written ${r.written.length}: ${r.written.join(', ') || 'none'}`);
  } else throw new Error('usage: window cut | merge | --self-check | --real <block.world>');
}
