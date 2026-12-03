// Grid layouts for the world stitcher (docs/065 §6): any cols x rows grid of equal slots, sea slots, the engine's world
// size bound, and a layout search that scores every candidate with named terms. Pure: no file reads except the ini text
// the caller passes. Used by tools/world-stitch.ts (layout, stitch) and tools/stitch-grid-test.ts.
//
// Score of a layout (lower is better), every term printed:
//   mismatch   mean |height difference| along the inner seams that touch a world (both edges after the sea lift; a sea
//              slot is flat at the fill height), metres
//   landSeams  seams with land on both sides (land share 20-150 m in from each edge 15% or more, landShare): each needs
//              road connectors (tools/seam-roads.ts S2: up to two); a sea slot side is never land
//   edgeIn     source road pieces past a world's edge that fall on a neighbouring world (tools/seam-roads.ts R1 leaves
//              them out; the Obsidian Falls bridge case)
//   total      mismatch + land x landSeams + edge x edgeIn (weights: `layout` uses land = 1000 with --prefer-water, else
//              0, and edge = 1 m per piece; the stitch report ranks by mismatch alone)
// Rotation and mirroring are not searched: the stitcher cannot rotate a world (docs/065 GS-3 is not built).
import { edge, landShare, parseRoads, permutations, seamsOf, slotsOf, T_ROAD, type GridShape, type Roads, type World } from './world-stitch.ts';

export const parseGrid = (s: string): GridShape => {
  const m = /^(\d+)x(\d+)$/i.exec(s.trim());
  if (!m || +m[1] < 1 || +m[2] < 1) throw new Error(`--grid needs <cols>x<rows>, e.g. 4x4, got ${s}`);
  return { cols: +m[1], rows: +m[2] };
};
// "1,3,-,0": one world index per slot, row by row; - = a sea slot
export const parseLayout = (s: string): number[] => s.split(',').map(v => (v.trim() === '-' ? -1 : Number(v)));
export const formatLayout = (l: number[]): string => l.map(v => (v < 0 ? '-' : String(v))).join(',');

// A cols x rows layout on the square grid of the larger side (GridShape in world-stitch.ts); added slots are sea.
export function squareGrid(grid: GridShape, layout: number[]): { grid: GridShape; layout: number[]; padded: boolean; active: number[] } {
  const s = Math.max(grid.cols, grid.rows), active = slotsOf(grid).map(([c, r]) => r * s + c);
  if (layout.length !== grid.cols * grid.rows) throw new Error(`layout of ${layout.length} slots for a ${grid.cols} x ${grid.rows} grid`);
  const out = new Array<number>(s * s).fill(-1);
  active.forEach((i, k) => { out[i] = layout[k]; });
  return { grid: { cols: s, rows: s }, layout: out, padded: s !== grid.cols || s !== grid.rows, active };
}

// Height of a sea slot: the deepest sea floor of the set after the sea lift, and at least 10 m under the stitched sea:
// deeper than the 2 m a seam-roads causeway may fill (C3) and the 2 m where the seam blend takes the sea floor whole.
export function seaFill(worlds: World[], shifts: number[], top: number): number {
  let low = Infinity;
  worlds.forEach((w, i) => { for (const v of w.h) if (v + shifts[i] < low) low = v + shifts[i]; });
  return Math.max(0, Math.min(top - 10, low));
}

// ---- engine bound ----------------------------------------------------------------------------------------------------
const iniValue = (ini: string, section: string, key: string): string | undefined => {
  let inSec = false;
  for (const raw of ini.split(/\r?\n/)) {
    const line = raw.trim();
    if (line.startsWith('[')) { inSec = line.toLowerCase() === `[${section.toLowerCase()}]`; continue; }
    const m = inSec ? /^([^;=]+)=(.*)$/.exec(line) : null;
    if (m && m[1].trim().toLowerCase() === key.toLowerCase()) return m[2].trim();
  }
  return undefined;
};
// The largest world the game loads with the switches of this atlas.ini (docs/006 §5, docs/010, docs/026):
//   vanilla: the lot portal's routing chunk field holds 14 bits = 16,384 chunks of 32 m = 128 x 128 chunks = 4096 m, and
//     the paint tile index 16 bits = 65,536 tiles of 16 m = 256 x 256 = 4096 m;
//   [World8192] Routing=1 and PaintIndex=1, physics root 8192 ([World8192] PhysicsRoot=1 or [WorldSize] PhysicsRootM
//     8192 or more): every other form of the portal reference stays 16-bit = 65,536 chunks = 256 x 32 m = 8192 m
//     (native/atlas/world8192.cpp, the n > 65536 test). Built, never run in the game (docs/026).
export function engineBound(ini: string): { maxM: number; why: string } {
  const on = (s: string, k: string) => Number(iniValue(ini, s, k) ?? 0);
  const root = Math.max(on('World8192', 'PhysicsRoot') === 1 ? 8192 : 0, on('WorldSize', 'PhysicsRootM'));
  if (on('World8192', 'Routing') === 1 && on('World8192', 'PaintIndex') === 1 && root >= 8192)
    return { maxM: 256 * 32, why: '[World8192] Routing, PaintIndex and an 8192 m physics root are on: 16-bit portal references, 256 x 256 chunks of 32 m' };
  return { maxM: 128 * 32, why: 'vanilla: 14-bit routing chunk field (128 x 128 chunks of 32 m) and 16-bit paint tile index (256 x 256 tiles of 16 m)' };
}
// One line: within the bound, or what it needs (smaller source worlds, or the World8192 path up to 8192 m).
export function boundLine(sideM: number, grid: GridShape, slotM: number, bound: { maxM: number; why: string }): { ok: boolean; line: string } {
  const g = Math.max(grid.cols, grid.rows);
  if (sideM <= bound.maxM) return { ok: true, line: `world size ${sideM} m within the supported ${bound.maxM} m (${bound.why})` };
  const fit = (m: number) => [2048, 1024, 512, 256].find(s => s * g <= m); // EA's world sizes
  const small = fit(bound.maxM), w8 = bound.maxM < 8192 && sideM <= 8192;
  return { ok: false, line: `EXCEEDS the supported world size: ${g} x ${g} slots of ${slotM} m = ${sideM} m > ${bound.maxM} m (${bound.why}). Needs: ` +
    [small ? `source worlds of ${small} m or less (${g} x ${small} = ${g * small} m)` : `a grid of at most ${Math.floor(bound.maxM / 256)} slots a side even at 256 m`,
      w8 ? 'or the World8192 path ([World8192] Routing=1, PaintIndex=1, PhysicsRoot=1 in atlas.ini; built, not run in the game, docs/026)' : '',
      sideM > 8192 ? `nothing loads past 8192 m today${fit(8192) ? ` (with World8192: worlds of ${fit(8192)} m or less)` : ''}` : ''].filter(Boolean).join(', ') };
}

// ---- model and score ---------------------------------------------------------------------------------------------------
// Sides: 0 x0, 1 xMax, 2 z0, 3 zMax.
const SIDES: ['x' | 'z', boolean][] = [['x', false], ['x', true], ['z', false], ['z', true]];
export type Weights = { land: number; edge: number };
export type Model = { grid: GridShape; sq: GridShape; active: number[]; seams: [number, number, 'x' | 'z'][]; n: number; fill: number;
  names: string[]; edges: Float32Array[][]; land: number[][]; out: number[][]; memo: Map<number, number> };
// Road pieces past each edge of a world (any of the piece's points outside 0..size on that side).
export function edgePieces(r: Roads | undefined, size: number): number[] {
  const out = [0, 0, 0, 0];
  for (const list of r?.pieces ?? []) for (const p of list) {
    const xs = p.pts.filter((_, i) => i % 2 === 0), zs = p.pts.filter((_, i) => i % 2 === 1);
    if (xs.some(v => v < 0)) out[0]++; if (xs.some(v => v > size)) out[1]++; if (zs.some(v => v < 0)) out[2]++; if (zs.some(v => v > size)) out[3]++;
  }
  return out;
}
export function gridModel(worlds: World[], shifts: number[], grid: GridShape, fill: number, roads?: (Roads | undefined)[]): Model {
  const sq = squareGrid(grid, new Array(grid.cols * grid.rows).fill(-1));
  const roadsOf = (w: World, i: number) => roads ? roads[i] : (() => { const b = w.res.find(x => x.type === T_ROAD)?.body; return b && parseRoads(b); })();
  return { grid, sq: sq.grid, active: sq.active, seams: seamsOf(sq.grid), n: worlds[0].size + 1, fill, names: worlds.map(w => w.name),
    edges: worlds.map((w, i) => SIDES.map(([a, max]) => edge(w, shifts[i], a, max))),
    land: worlds.map(w => SIDES.map(([a, max]) => landShare(w, a, max))),
    out: worlds.map((w, i) => edgePieces(roadsOf(w, i), w.size)), memo: new Map() };
}
function mismatch(m: Model, a: number, b: number, axis: 'x' | 'z'): number {
  const k = ((a + 1) * (m.names.length + 1) + b + 1) * 2 + (axis === 'x' ? 0 : 1), hit = m.memo.get(k);
  if (hit !== undefined) return hit;
  const ea = a < 0 ? undefined : m.edges[a][axis === 'x' ? 1 : 3], eb = b < 0 ? undefined : m.edges[b][axis === 'x' ? 0 : 2];
  let s = 0;
  for (let i = 0; i < m.n; i++) s += Math.abs((ea ? ea[i] : m.fill) - (eb ? eb[i] : m.fill));
  m.memo.set(k, s / m.n);
  return s / m.n;
}
export type Scored = { layout: number[]; total: number; mismatch: number; landSeams: number; waterSeams: number; edgeIn: number };
// layout: one world (or -1) per slot of the user's grid, row by row
export function scoreLayout(m: Model, layout: number[], w: Weights): Scored {
  const sl = new Array<number>(m.sq.cols * m.sq.rows).fill(-1);
  m.active.forEach((i, k) => { sl[i] = layout[k]; });
  let sum = 0, count = 0, landSeams = 0, waterSeams = 0, edgeIn = 0;
  for (const [A, B, axis] of m.seams) {
    const a = sl[A], b = sl[B];
    if (a < 0 && b < 0) continue;
    sum += mismatch(m, a, b, axis); count++;
    const hi = axis === 'x' ? 1 : 3, lo = axis === 'x' ? 0 : 2;
    if (a >= 0 && b >= 0 && Math.min(m.land[a][hi], m.land[b][lo]) >= 0.15) landSeams++; else waterSeams++;
    if (a >= 0 && b >= 0) edgeIn += m.out[a][hi] + m.out[b][lo];
  }
  const mm = sum / Math.max(1, count);
  return { layout: layout.slice(), total: mm + w.land * landSeams + w.edge * edgeIn, mismatch: mm, landSeams, waterSeams, edgeIn };
}

// ---- search --------------------------------------------------------------------------------------------------------------
// Deterministic for a seed (mulberry32).
export function rng(seed: number): () => number {
  let a = seed >>> 0;
  return () => { a = (a + 0x6d2b79f5) >>> 0; let t = a; t = Math.imul(t ^ (t >>> 15), t | 1); t ^= t + Math.imul(t ^ (t >>> 7), t | 61); return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
}
export type SearchOpts = { top?: number; seed?: number; repeat?: number; weights?: Weights; restarts?: number; iters?: number; exhaustMax?: number };
// The bag: every world `repeat` times (repeats: for planning only, stitch refuses them), sea slots to fill the grid; a
// candidate is the first `slots` items of an order of the bag (so with more worlds than slots some stay out).
// Exhaustive while the bag has exhaustMax items or fewer (8! = 40,320 orders), else seeded annealing with restarts:
// a move swaps a slot's item with any other item of the bag (in or out of the grid).
export function searchLayouts(m: Model, o: SearchOpts = {}) {
  const K = o.top ?? 5, w = o.weights ?? { land: 0, edge: 0 }, A = m.active.length, t0 = Date.now();
  const bag: number[] = [];
  for (let i = 0; i < m.names.length; i++) for (let k = 0; k < (o.repeat ?? 1); k++) bag.push(i);
  while (bag.length < A) bag.push(-1);
  const best = new Map<string, Scored>(); let worst = Infinity, evaluated = 0;
  const keep = (s: Scored) => {
    if (best.size >= K && s.total >= worst) return;
    const key = formatLayout(s.layout); if (best.has(key)) return;
    best.set(key, s);
    if (best.size > K) { let wk = '', wv = -Infinity; for (const [k2, v] of best) if (v.total > wv || (v.total === wv && k2 > wk)) { wv = v.total; wk = k2; } best.delete(wk); }
    worst = best.size >= K ? Math.max(...[...best.values()].map(v => v.total)) : Infinity;
  };
  const evalAt = (st: number[]) => { evaluated++; return scoreLayout(m, st.slice(0, A), w); };
  let mode: string;
  if (bag.length <= (o.exhaustMax ?? 8)) {
    mode = 'exhaustive';
    const seen = new Set<string>();
    for (const p of permutations(bag.map((_, i) => i))) {
      const st = p.slice(0, A).map(i => bag[i]), key = formatLayout(st);
      if (seen.has(key)) continue;
      seen.add(key); keep(evalAt(st));
    }
  } else {
    const R = o.restarts ?? 12, I = o.iters ?? 400 * bag.length, rand = rng(o.seed ?? 1);
    mode = `annealed (seed ${o.seed ?? 1}, ${R} restarts x ${I} moves)`;
    for (let r = 0; r < R; r++) {
      const st = bag.slice();
      for (let i = st.length - 1; i > 0; i--) { const j = Math.floor(rand() * (i + 1)); [st[i], st[j]] = [st[j], st[i]]; }
      let cur = evalAt(st); keep(cur);
      let T = 0; // start temperature: mean |change| of 32 random moves
      for (let k = 0; k < 32; k++) { const i = Math.floor(rand() * A), j = Math.floor(rand() * st.length); [st[i], st[j]] = [st[j], st[i]]; T += Math.abs(evalAt(st).total - cur.total); [st[i], st[j]] = [st[j], st[i]]; }
      T = T / 32 || 1; const cool = Math.pow(1e-3, 1 / I);
      for (let it = 0; it < I; it++, T *= cool) {
        const i = Math.floor(rand() * A), j = Math.floor(rand() * st.length);
        if (st[i] === st[j]) continue;
        [st[i], st[j]] = [st[j], st[i]];
        const nx = evalAt(st), d = nx.total - cur.total;
        if (d <= 0 || rand() < Math.exp(-d / T)) { cur = nx; keep(nx); } else [st[i], st[j]] = [st[j], st[i]];
      }
    }
  }
  const top = [...best.entries()].sort((a, b) => a[1].total - b[1].total || (a[0] < b[0] ? -1 : 1)).map(e => e[1]);
  return { top, mode, evaluated, ms: Date.now() - t0 };
}
export const describe = (m: Model, s: Scored): string =>
  `${formatLayout(s.layout)}: total ${s.total.toFixed(2)} = mismatch ${s.mismatch.toFixed(2)} m, land seams ${s.landSeams}, water seams ${s.waterSeams}, edge pieces on a neighbour ${s.edgeIn}` +
  ` [${s.layout.map(v => (v < 0 ? '(sea)' : m.names[v])).join(' | ')}]`;
