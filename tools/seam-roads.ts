// Seam roads (docs/065 GS-6 / GS-7, first version): lay a stitched set's roads again in Create a World and join the
// worlds across their seams with roads, or with walkable corridors where no road fits. Offline: reads a carry folder
// (world-stitch.ts stitch --out), writes a carved heightmap, a plan report and a CAW job; CAW lays the junctions and
// roads (host ops `junction` and `road`) and rebuilds routing.
//   node tools/seam-roads.ts plan <carry> --sea <m> --out <dir> [--template <job.json>] [--id <job id>] [--max-height 300]
// The carry folder's grid.json (world-stitch.ts carry) gives the grid: every inner seam of a cols x rows grid of slots
// is planned, and R1 leaves out a road piece past its own world's edge. A carry folder without it is a 2 x 2 grid.
//   node tools/seam-roads.ts --self-check        synthetic terrain and network; no game data
// Why the whole network: the stitch carries the merged road resource (res/9063660E.bin), but the CAW job makes a new
// world from the PNG and the lot injector adds lots only, so without this the stitched world has no roads at all
// (docs/004 §5: "Roads in step 1: none carried over. Roads are laid in CAW along the old alignments").
// Not kept by the re-lay: road textures (CAW's default set), junction shapes (CAW's default intersection), bridges
// (a chain with a bridge reference over water is left out and reported).
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { parseArgs } from 'node:util';
import { inflateSync } from 'node:zlib';
import { lotPoints, parseRoads, png16, type Lot, type Roads } from './world-stitch.ts';

// One decision per seam, in this order. Printed in the report so every connector can be traced to its rule.
export const RULES = [
  'L1 layout first: stitch with the layout that has the fewest land seams (world-stitch.ts layout --prefer-water), so worlds meet on their water sides as islands; land seams only where no all-water layout exists',
  'S1 water seam: a sea slot on a side, or a side whose seam band (20-150 m in) is under 15% land, gets no road and no corridor; the shared sea joins the worlds (Island Paradise boats and water taxi [community-reported; check in game])',
  'S2 road seam: both sides have a road end (a dead-end road or a junction with a free port) within 600 m (then 1000 m) of the seam: up to 2 road connectors',
  'S3 spacing: the second connector crosses the seam at least max(400 m, a quarter of the seam) from the first and uses other road ends',
  'S4 walk seam: no road connector fits (no ends on a side, or every pair refused): if the seam is already walkable in 2 places 400 m apart, nothing is made; otherwise up to 2 walk corridors',
  'C1 grade: roads at most 10% (cars on EA road pieces), walk corridors at most 30%; the profile is grade-limited from both ends',
  'C2 cut and fill: a corridor cuts through a mountain (45-degree banks) up to 45 m deep and fills up to 20 m; a deeper one is refused and the next pair is tried (no tunnels, no bridges)',
  'C3 water: a road never runs under sea + 1.5 m; it may fill water up to 2 m deep (a short causeway), deeper water is impassable',
  'C4 lots: never through a lot or within 15 m of one; terrain under a lot (and 3 m around it) is never changed',
  'C5 roads: never across another road, except within 40 m of the corridor ends',
  'C6 width: road corridor 10 m each side of the centre line (road and sidewalks), walk corridor 4 m',
  'R1 re-lay: every source junction, then every chain; left out: bridge chains with a knot over water (the road op lays no bridge) and chains past their own world\'s edge (past the stitched edge when the carry has no grid.json)',
];

type V2 = [number, number];
export type Grid = { n: number; h: Float32Array; maxH: number }; // n x n samples, 1 m apart, h[z * n + x] in metres
type Mask = { cell: number; w: number; d: Uint8Array }; // 1 = blocked (lot or road), 2 = near a lot

// --- heightmap -------------------------------------------------------------------------------------------------------
export function readPng16(b: Buffer): { w: number; h: number; px: Uint16Array } {
  if (b.subarray(0, 8).toString('hex') !== '89504e470d0a1a0a') throw new Error('not a PNG');
  let o = 8, w = 0, h = 0; const idat: Buffer[] = [];
  while (o < b.length) {
    const n = b.readUInt32BE(o), t = b.toString('latin1', o + 4, o + 8), d = b.subarray(o + 8, o + 8 + n);
    if (t === 'IHDR') { w = d.readUInt32BE(0); h = d.readUInt32BE(4); if (d[8] !== 16 || d[9] !== 0) throw new Error('16-bit grey PNG expected'); }
    else if (t === 'IDAT') idat.push(d);
    o += 12 + n;
  }
  const raw = inflateSync(Buffer.concat(idat)), row = 1 + 2 * w, px = new Uint16Array(w * h);
  for (let y = 0; y < h; y++) {
    if (raw[y * row] !== 0) throw new Error('PNG row filter other than 0 (world-stitch writes filter 0)');
    for (let x = 0; x < w; x++) px[y * w + x] = raw.readUInt16BE(y * row + 1 + 2 * x);
  }
  return { w, h, px };
}
const gridFrom = (px: Uint16Array, n: number, maxH: number): Grid => ({ n, maxH, h: Float32Array.from(px, v => v / 65535 * maxH) });
const toPx = (g: Grid) => Uint16Array.from(g.h, v => Math.round(Math.min(Math.max(v, 0), g.maxH) / g.maxH * 65535));
export function hAt(g: Grid, x: number, z: number): number {
  const fx = Math.min(Math.max(x, 0), g.n - 1.001), fz = Math.min(Math.max(z, 0), g.n - 1.001), x0 = fx | 0, z0 = fz | 0, tx = fx - x0, tz = fz - z0, i = z0 * g.n + x0;
  return (g.h[i] * (1 - tx) + g.h[i + 1] * tx) * (1 - tz) + (g.h[i + g.n] * (1 - tx) + g.h[i + g.n + 1] * tx) * tz;
}

// --- road network: chains of pieces between junctions or dead ends ---------------------------------------------------
export type Term = { kind: 'junction'; node: number } | { kind: 'dead' };
export type Chain = { list: 0 | 1; pts: V2[]; a: Term; b: Term; bridge: boolean; piece: number }; // piece: one of its pieces (index in its list)
export function chains(r: Roads, list: 0 | 1): Chain[] {
  const n0 = r.nodes[0].length, n1 = r.nodes[1].length, p0 = r.pieces[0].length;
  const nodeBase = list ? n0 : 0, pieceBase = n0 + n1 + (list ? p0 : 0), J = r.nodes[list], P = r.pieces[list];
  const pieceOf = (id: number) => { const i = id - 1 - pieceBase; return i >= 0 && i < P.length ? i : -1; };
  const nodeOf = (id: number) => { const i = id - 1 - nodeBase; return i >= 0 && i < J.length ? i : -1; };
  const bridges = new Set(r.refs.map(x => x.id));
  const link = (i: number, port: number) => P[i].links.find(l => l.slot === port);
  const term = (i: number, port: number): Term => { const l = link(i, port), j = l ? nodeOf(l.id) : -1; return j >= 0 ? { kind: 'junction', node: j } : { kind: 'dead' }; };
  const ptsOf = (i: number, enter: number): V2[] => { const q = P[i].pts, v: V2[] = [[q[0], q[1]], [q[2], q[3]], [q[4], q[5]], [q[6], q[7]]]; return enter ? v.reverse() : v; };
  const seen = new Uint8Array(P.length), out: Chain[] = [];
  for (let s = 0; s < P.length; s++) {
    if (seen[s]) continue;
    let i = s, port = 0; const guard = new Set([s]);
    for (;;) { const l = link(i, port), q = l ? pieceOf(l.id) : -1; if (q < 0 || guard.has(q) || seen[q]) break; guard.add(q); i = q; port = 1 - l!.flag; }
    const a = term(i, port), pts: V2[] = []; let cur = i, enter = port, bridge = false, b: Term;
    for (;;) {
      seen[cur] = 1; bridge ||= bridges.has(cur + 1 + pieceBase);
      for (const p of ptsOf(cur, enter)) { const l = pts[pts.length - 1]; if (!l || Math.hypot(p[0] - l[0], p[1] - l[1]) > 0.5) pts.push(p); }
      const exit = 1 - enter, l = link(cur, exit), q = l ? pieceOf(l.id) : -1;
      if (q < 0 || seen[q]) { b = term(cur, exit); break; }
      cur = q; enter = l!.flag;
    }
    out.push({ list, pts, a, b, bridge, piece: s });
  }
  return out;
}

// --- masks: lots and roads on a coarse grid ---------------------------------------------------------------------------
export function masks(n: number, lots: Lot[], roadPts: V2[][], cell = 4): Mask & { keep: Uint8Array } {
  const w = Math.ceil(n / cell), d = new Uint8Array(w * w), keep = new Uint8Array(n * n); // keep: 1 m pixels never carved
  const stamp = (x: number, z: number, r: number, v: number) => {
    const cx = x / cell, cz = z / cell, rc = r / cell;
    for (let j = Math.max(0, Math.floor(cz - rc)); j <= Math.min(w - 1, Math.ceil(cz + rc)); j++)
      for (let i = Math.max(0, Math.floor(cx - rc)); i <= Math.min(w - 1, Math.ceil(cx + rc)); i++)
        if (Math.hypot(i - cx, j - cz) <= rc && d[j * w + i] !== 1) d[j * w + i] = v;
  };
  for (const l of lots) for (const [x, z] of lotPoints(l, 2)) {
    stamp(x, z, 40, 2);
    for (let j = Math.max(0, Math.round(z) - 3); j <= Math.min(n - 1, Math.round(z) + 3); j++)
      for (let i = Math.max(0, Math.round(x) - 3); i <= Math.min(n - 1, Math.round(x) + 3); i++) keep[j * n + i] = 1;
  }
  for (const l of lots) for (const [x, z] of lotPoints(l, 2)) stamp(x, z, 15, 1);
  for (const pts of roadPts) for (let k = 1; k < pts.length; k++) {
    const [ax, az] = pts[k - 1], [bx, bz] = pts[k], len = Math.hypot(bx - ax, bz - az), m = Math.max(1, Math.ceil(len / 2));
    for (let t = 0; t <= m; t++) stamp(ax + (bx - ax) * t / m, az + (bz - az) * t / m, 8, 1);
  }
  return { cell, w, d, keep };
}

// --- corridor: least-cost path, grade-limited profile, carve ----------------------------------------------------------
export type End = { x: number; z: number; dx: number; dz: number; ref: { chain: number; end: 'a' | 'b' } | { node: number } };
export type Corr = { pts: V2[]; prof: number[]; len: number; maxGrade: number; maxCut: number; maxFill: number; cutM3: number; fillM3: number };
type Opt = { grade: number; half: number; sea: number; maxCut: number; maxFill: number; road: boolean };
export const ROAD: Omit<Opt, 'sea'> = { grade: 0.10, half: 10, maxCut: 45, maxFill: 20, road: true };
export const WALK: Omit<Opt, 'sea'> = { grade: 0.30, half: 4, maxCut: 45, maxFill: 20, road: false };

export function corridor(g: Grid, m: Mask, a: V2, b: V2, o: Opt): Corr | string {
  const C = m.cell, pad = 400, x0 = Math.max(0, Math.floor((Math.min(a[0], b[0]) - pad) / C)), z0 = Math.max(0, Math.floor((Math.min(a[1], b[1]) - pad) / C));
  const x1 = Math.min(m.w - 1, Math.ceil((Math.max(a[0], b[0]) + pad) / C)), z1 = Math.min(m.w - 1, Math.ceil((Math.max(a[1], b[1]) + pad) / C));
  const W = x1 - x0 + 1, H = z1 - z0 + 1, N = W * H, ha = hAt(g, a[0], a[1]), hb = hAt(g, b[0], b[1]), env = Math.max(ha, hb) + 10;
  const ch = new Float32Array(N);
  for (let j = 0; j < H; j++) for (let i = 0; i < W; i++) ch[j * W + i] = hAt(g, (x0 + i) * C, (z0 + j) * C);
  const cellOf = (p: V2) => Math.min(H - 1, Math.max(0, Math.round(p[1] / C) - z0)) * W + Math.min(W - 1, Math.max(0, Math.round(p[0] / C) - x0));
  const s = cellOf(a), t = cellOf(b), ti = t % W, tj = (t / W) | 0, si = s % W, sj = (s / W) | 0;
  const nearEnd = (i: number, j: number) => Math.hypot(i - si, j - sj) * C < 40 || Math.hypot(i - ti, j - tj) * C < 40;
  const g2 = new Float64Array(N).fill(Infinity), from = new Int32Array(N).fill(-1), done = new Uint8Array(N);
  const heap: number[] = [], key: number[] = [];
  const push = (v: number, k: number) => { heap.push(v); key.push(k); let c = heap.length - 1; while (c) { const p = (c - 1) >> 1; if (key[p] <= key[c]) break; [heap[p], heap[c]] = [heap[c], heap[p]]; [key[p], key[c]] = [key[c], key[p]]; c = p; } };
  const pop = () => { const v = heap[0], lv = heap.pop()!, lk = key.pop()!; if (heap.length) { heap[0] = lv; key[0] = lk; let c = 0; for (;;) { const l = 2 * c + 1, r = l + 1; let m2 = c; if (l < heap.length && key[l] < key[m2]) m2 = l; if (r < heap.length && key[r] < key[m2]) m2 = r; if (m2 === c) break; [heap[m2], heap[c]] = [heap[c], heap[m2]]; [key[m2], key[c]] = [key[c], key[m2]]; c = m2; } } return v; };
  g2[s] = 0; push(s, 0);
  const D = [[1, 0], [-1, 0], [0, 1], [0, -1], [1, 1], [1, -1], [-1, 1], [-1, -1]];
  while (heap.length) {
    const u = pop(); if (done[u]) continue; done[u] = 1; if (u === t) break;
    const ui = u % W, uj = (u / W) | 0;
    for (const [di, dj] of D) {
      const i = ui + di, j = uj + dj; if (i < 0 || j < 0 || i >= W || j >= H) continue;
      const v = j * W + i; if (done[v]) continue;
      const md = m.d[(z0 + j) * m.w + x0 + i], end = nearEnd(i, j);
      if (md === 1 && !end) continue;
      const d = C * Math.hypot(di, dj), hv = ch[v], sl = Math.abs(hv - ch[u]) / d, depth = o.sea + 1.5 - hv;
      if (o.road && depth > 2) continue;
      // steeper than the grade costs heavily, so a big height difference winds along the contours (switchbacks) instead
      // of a straight trench
      let c = d * (1 + 30 * sl * sl + 150 * Math.max(0, sl - o.grade)) + d * 0.2 * Math.max(0, hv - env) + (md === 2 && !end ? d * 3 : 0) + (depth > 0 ? d * (o.road ? 20 : 8) : 0);
      c += g2[u];
      if (c < g2[v]) { g2[v] = c; from[v] = u; push(v, c + C * Math.hypot(i - ti, j - tj)); }
    }
  }
  if (!done[t]) return 'no path (lots, roads or water block it)';
  const raw: V2[] = []; for (let v = t; v >= 0; v = from[v]) raw.push([(x0 + v % W) * C, (z0 + ((v / W) | 0)) * C]);
  raw.reverse(); raw[0] = [a[0], a[1]]; raw[raw.length - 1] = [b[0], b[1]];
  // smooth the cell staircase (ends fixed), then resample every 4 m
  let sm = raw;
  for (let it = 0; it < 4; it++) sm = sm.map((p, k) => k === 0 || k === sm.length - 1 ? p : [(sm[k - 1][0] + 2 * p[0] + sm[k + 1][0]) / 4, (sm[k - 1][1] + 2 * p[1] + sm[k + 1][1]) / 4] as V2);
  const pts: V2[] = [sm[0]]; let carry = 0;
  for (let k = 1; k < sm.length; k++) {
    const [ax, az] = sm[k - 1], [bx, bz] = sm[k], l = Math.hypot(bx - ax, bz - az); let u = 4 - carry;
    while (u <= l) { pts.push([ax + (bx - ax) * u / l, az + (bz - az) * u / l]); u += 4; }
    carry = l - (u - 4);
  }
  if (Math.hypot(pts[pts.length - 1][0] - b[0], pts[pts.length - 1][1] - b[1]) > 0.5) pts.push([b[0], b[1]]);
  const ds = pts.map((p, k) => k ? Math.hypot(p[0] - pts[k - 1][0], p[1] - pts[k - 1][1]) : 0), len = ds.reduce((x, y) => x + y, 0);
  const terr = pts.map(p => hAt(g, p[0], p[1]));
  const prof = terr.map((_, k) => { let s2 = 0, c2 = 0; for (let q = Math.max(0, k - 5); q <= Math.min(terr.length - 1, k + 5); q++) { s2 += terr[q]; c2++; } return Math.max(s2 / c2, o.sea + 1.5); });
  prof[0] = terr[0]; prof[prof.length - 1] = terr[terr.length - 1];
  for (let k = 1; k < prof.length - 1; k++) prof[k] = Math.min(Math.max(prof[k], prof[k - 1] - o.grade * ds[k]), prof[k - 1] + o.grade * ds[k]);
  for (let k = prof.length - 2; k > 0; k--) prof[k] = Math.min(Math.max(prof[k], prof[k + 1] - o.grade * ds[k + 1]), prof[k + 1] + o.grade * ds[k + 1]);
  let maxGrade = 0, maxCut = 0, maxFill = 0, cutM3 = 0, fillM3 = 0;
  for (let k = 0; k < pts.length; k++) {
    if (k) maxGrade = Math.max(maxGrade, Math.abs(prof[k] - prof[k - 1]) / Math.max(ds[k], 1e-6));
    const dlt = terr[k] - prof[k]; maxCut = Math.max(maxCut, dlt); maxFill = Math.max(maxFill, -dlt);
    const vol = Math.abs(dlt) * (2 * o.half + Math.abs(dlt)) * (ds[k] || 0); if (dlt > 0) cutM3 += vol; else fillM3 += vol;
  }
  const c: Corr = { pts, prof, len, maxGrade, maxCut, maxFill, cutM3, fillM3 };
  if (maxCut > o.maxCut) return `cut ${maxCut.toFixed(0)} m deep (limit ${o.maxCut})`;
  if (maxFill > o.maxFill) return `fill ${maxFill.toFixed(0)} m high (limit ${o.maxFill})`;
  if (maxGrade > o.grade * 1.5) return `ends ${Math.abs(ha - hb).toFixed(0)} m apart in height over ${len.toFixed(0)} m: grade ${(100 * maxGrade).toFixed(0)}%`;
  return c;
}

// The corridor into the heightmap: centre strip at the profile, 45-degree banks to the terrain, lot pixels untouched.
export function carve(g: Grid, keep: Uint8Array, c: Corr, half: number): number {
  const reach = half + Math.ceil(Math.max(c.maxCut, c.maxFill)) + 2, n = g.n;
  const xs = c.pts.map(p => p[0]), zs = c.pts.map(p => p[1]);
  const bx0 = Math.max(0, Math.floor(Math.min(...xs) - reach)), bz0 = Math.max(0, Math.floor(Math.min(...zs) - reach));
  const bx1 = Math.min(n - 1, Math.ceil(Math.max(...xs) + reach)), bz1 = Math.min(n - 1, Math.ceil(Math.max(...zs) + reach)), BW = bx1 - bx0 + 1;
  const dist = new Float32Array(BW * (bz1 - bz0 + 1)).fill(Infinity), tgt = new Float32Array(dist.length);
  for (let k = 1; k < c.pts.length; k++) {
    const [ax, az] = c.pts[k - 1], [cx, cz] = c.pts[k], m = Math.max(1, Math.ceil(Math.hypot(cx - ax, cz - az)));
    for (let q = 0; q <= m; q++) {
      const px = ax + (cx - ax) * q / m, pz = az + (cz - az) * q / m, pv = c.prof[k - 1] + (c.prof[k] - c.prof[k - 1]) * q / m;
      for (let z = Math.max(bz0, Math.floor(pz - reach)); z <= Math.min(bz1, Math.ceil(pz + reach)); z++)
        for (let x = Math.max(bx0, Math.floor(px - reach)); x <= Math.min(bx1, Math.ceil(px + reach)); x++) {
          const d = Math.hypot(x - px, z - pz), i = (z - bz0) * BW + x - bx0; if (d < dist[i]) { dist[i] = d; tgt[i] = pv; }
        }
    }
  }
  let changed = 0;
  for (let z = bz0; z <= bz1; z++) for (let x = bx0; x <= bx1; x++) {
    const i = (z - bz0) * BW + x - bx0, d = dist[i]; if (d > reach || keep[z * n + x]) continue;
    const t = g.h[z * n + x], e = Math.max(0, d - half), v = tgt[i] + Math.min(Math.max(t - tgt[i], -e), e);
    if (Math.abs(v - t) > 0.01) { g.h[z * n + x] = v; changed++; }
  }
  return changed;
}

// --- the plan ---------------------------------------------------------------------------------------------------------
type Seam = { name: string; axis: 'x' | 'z'; at: number; from: number; to: number; sea?: boolean }; // sea: a side is a sea slot
// grid.json of a carry folder (world-stitch.ts carry); world null = a sea slot; pieces[list] = [first, end) of the slot's
// pieces in the merged list
export type GridInfo = { cols: number; rows: number; slotM: number; slots: { c: number; r: number; world: string | null; pieces: number[][] | null }[] };
export const grid2 = (n: number): GridInfo => ({ cols: 2, rows: 2, slotM: n / 2, slots: [[0, 0], [1, 0], [0, 1], [1, 1]].map(([c, r]) => ({ c, r, world: '?', pieces: null })) });
// x lines row by row, then z lines (the 2 x 2 order: x = S over rows 0 and 1, then z = S over columns 0 and 1)
export const seamsOf = (G: GridInfo): Seam[] => {
  const S = G.slotM, out: Seam[] = [], sea = (c: number, r: number) => G.slots.find(x => x.c === c && x.r === r)?.world === null;
  for (let r = 0; r < G.rows; r++) for (let c = 1; c < G.cols; c++) out.push({ name: `x=${c * S}, z ${r * S}..${(r + 1) * S}`, axis: 'x', at: c * S, from: r * S, to: (r + 1) * S, sea: sea(c - 1, r) || sea(c, r) });
  for (let r = 1; r < G.rows; r++) for (let c = 0; c < G.cols; c++) out.push({ name: `z=${r * S}, x ${c * S}..${(c + 1) * S}`, axis: 'z', at: r * S, from: c * S, to: (c + 1) * S, sea: sea(c, r - 1) || sea(c, r) });
  return out;
};
const across = (s: Seam, p: V2) => (s.axis === 'x' ? p[0] : p[1]) - s.at; // < 0: side A
const along = (s: Seam, p: V2) => s.axis === 'x' ? p[1] : p[0];
const pt = (s: Seam, u: number, off: number): V2 => s.axis === 'x' ? [s.at + off, u] : [u, s.at + off];

export function plan(g: Grid, roads: Roads, lots: Lot[], sea: number, grid: GridInfo = grid2(g.n)) {
  const report: string[] = [...RULES.map(r => '  ' + r)], ops: Record<string, unknown>[] = [];
  const rc = chains(roads, 0), sc = chains(roads, 1), all = [...rc, ...sc];
  const m = masks(g.n, lots, all.map(c => c.pts));
  // road ends: dead chain ends and junctions with a free port
  const ends: End[] = [];
  rc.forEach((c, ci) => (['a', 'b'] as const).forEach(e => {
    if (c[e].kind !== 'dead' || c.bridge || c.pts.length < 2) return;
    const p = e === 'a' ? c.pts[0] : c.pts[c.pts.length - 1], q = e === 'a' ? c.pts[1] : c.pts[c.pts.length - 2], l = Math.hypot(p[0] - q[0], p[1] - q[1]) || 1;
    ends.push({ x: p[0], z: p[1], dx: (p[0] - q[0]) / l, dz: (p[1] - q[1]) / l, ref: { chain: ci, end: e } });
  }));
  roads.nodes[0].forEach((nd, ni) => {
    if (!nd.links.length || nd.links.length >= 4) return;
    let mx = 0, mz = 0; for (const c of rc) for (const e of ['a', 'b'] as const) { const t = c[e]; if (t.kind === 'junction' && t.node === ni) { const p = e === 'a' ? c.pts[0] : c.pts[c.pts.length - 1]; mx += p[0] - nd.x; mz += p[1] - nd.z; } }
    const l = Math.hypot(mx, mz) || 1; ends.push({ x: nd.x, z: nd.z, dx: -mx / l, dz: -mz / l, ref: { node: ni } });
  });
  const usedChain = new Set<number>(), usedNode = new Set<number>(), connectors: { corr: Corr; a: End; b: End; seam: string }[] = [];
  const key = (e: End) => 'chain' in e.ref ? `c${e.ref.chain}` : `n${e.ref.node}`;
  // the distances below were set for 2048 m worlds; on smaller slots they stop at the neighbouring slot (no change at 2048 m)
  const S = grid.slotM, near1 = (m: number) => Math.min(m, S);
  for (const s of seamsOf(grid)) {
    const land = (side: number) => { let k = 0, t = 0; for (let u = s.from + 8; u < s.to; u += 16) for (let off = 20; off <= Math.min(150, S - 20); off += 26) { const p = pt(s, u, side * off); t++; if (hAt(g, p[0], p[1]) > sea + 0.5) k++; } return k / t; };
    const la = land(-1), lb = land(1);
    if (s.sea) { report.push(`seam ${s.name}: S1 water seam (a sea slot), nothing made`); continue; }
    if (la < 0.15 || lb < 0.15) { report.push(`seam ${s.name}: S1 water seam (land ${(100 * la).toFixed(0)}% | ${(100 * lb).toFixed(0)}%), nothing made`); continue; }
    const made: { u: number; a: End; b: End }[] = [], refused: string[] = [];
    for (const R of [near1(600), near1(1000)]) {
      if (made.length) break;
      const near = (side: number) => ends.filter(e => { const d = across(s, [e.x, e.z]) * side, u = along(s, [e.x, e.z]); return d > 0 && d <= R && u >= s.from - Math.min(200, S / 4) && u < s.to + Math.min(200, S / 4); });
      const A = near(-1), B = near(1);
      if (!A.length || !B.length) continue;
      const pairs = A.flatMap(a => B.map(b => ({ a, b, d: Math.hypot(a.x - b.x, a.z - b.z) - 60 * (Math.max(0, a.dx * (s.axis === 'x' ? 1 : 0) + a.dz * (s.axis === 'z' ? 1 : 0)) + Math.max(0, -(b.dx * (s.axis === 'x' ? 1 : 0) + b.dz * (s.axis === 'z' ? 1 : 0)))) })))
        .filter(p => p.d < 1800 && !(('chain' in p.a.ref) && ('chain' in p.b.ref) && p.a.ref.chain === p.b.ref.chain)).sort((x, y) => x.d - y.d);
      const minGap = Math.max(400, (s.to - s.from) / 4);
      for (const p of pairs) {
        if (made.length >= 2) break;
        if ([p.a, p.b].some(e => made.some(x => key(x.a) === key(e) || key(x.b) === key(e)) || ('chain' in e.ref ? usedChain.has(e.ref.chain) : usedNode.has(e.ref.node)))) continue;
        const u = (along(s, [p.a.x, p.a.z]) + along(s, [p.b.x, p.b.z])) / 2;
        if (made.some(x => Math.abs(x.u - u) < minGap)) continue;
        if (refused.length > 12) break;
        const c = corridor(g, m, [p.a.x, p.a.z], [p.b.x, p.b.z], { ...ROAD, sea });
        if (typeof c === 'string') { refused.push(c); continue; }
        made.push({ u, a: p.a, b: p.b });
        connectors.push({ corr: c, a: p.a, b: p.b, seam: s.name });
        for (const e of [p.a, p.b]) if ('chain' in e.ref) usedChain.add(e.ref.chain); else usedNode.add(e.ref.node);
        carve(g, m.keep, c, ROAD.half);
        report.push(`seam ${s.name}: S2 road connector at ${u.toFixed(0)} m: ${c.len.toFixed(0)} m, grade max ${(100 * c.maxGrade).toFixed(1)}%, cut max ${c.maxCut.toFixed(1)} m, fill max ${c.maxFill.toFixed(1)} m, earth ${(c.cutM3 / 1000).toFixed(0)}k m3 cut / ${(c.fillM3 / 1000).toFixed(0)}k m3 fill`);
      }
    }
    if (made.length) { if (refused.length) report.push(`  refused pairs: ${refused.slice(0, 6).join('; ')}`); continue; }
    // S4: walkable already? a crossing every 16 m checked over +-80 m
    const ok: number[] = [];
    for (let u = s.from + 40; u < s.to - 40; u += 16) {
      let fine = true, prev = -1;
      for (let off = -80; off <= 80 && fine; off += 4) {
        const p = pt(s, u, off), h = hAt(g, p[0], p[1]);
        if (h < sea + 0.5 || m.d[Math.floor(p[1] / m.cell) * m.w + Math.floor(p[0] / m.cell)] === 1 || (prev >= 0 && Math.abs(h - prev) / 4 > 0.45)) fine = false;
        prev = h;
      }
      if (fine) ok.push(u);
    }
    const spread = ok.length && ok[ok.length - 1] - ok[0] >= 400;
    if (spread) { report.push(`seam ${s.name}: S4 already walkable at ${ok.length} of ${Math.floor((s.to - s.from - 80) / 16)} checks (${ok[0]}..${ok[ok.length - 1]} m), nothing made${refused.length ? `; road pairs refused: ${refused.slice(0, 4).join('; ')}` : ''}`); continue; }
    let walks = 0;
    for (const u of [s.from + (s.to - s.from) * 0.3, s.from + (s.to - s.from) * 0.7]) {
      const c = corridor(g, m, pt(s, u, -near1(150)), pt(s, u, near1(150)), { ...WALK, sea });
      if (typeof c === 'string') { report.push(`seam ${s.name}: S4 walk corridor at ${u.toFixed(0)} m refused: ${c}`); continue; }
      carve(g, m.keep, c, WALK.half); walks++;
      report.push(`seam ${s.name}: S4 walk corridor at ${u.toFixed(0)} m: ${c.len.toFixed(0)} m, grade max ${(100 * c.maxGrade).toFixed(0)}%, cut max ${c.maxCut.toFixed(1)} m, fill max ${c.maxFill.toFixed(1)} m`);
    }
    if (!walks) report.push(`seam ${s.name}: no road and no walk corridor: this seam is closed`);
  }
  // CAW ops: every junction first, then every chain (a connector joins its chains into one road)
  for (const list of [0, 1] as const) roads.nodes[list].forEach(nd => { if (nd.links.length) ops.push({ op: 'junction', x: +nd.x.toFixed(2), z: +nd.z.toFixed(2), rot: +nd.a.toFixed(5), sidewalk: list ? '1' : '0', timeoutS: 60 }); });
  const path = (p: V2[]) => p.map(q => `${q[0].toFixed(2)},${q[1].toFixed(2)}`).join(';');
  const oriented = (ci: number, endLast: 'a' | 'b') => endLast === 'b' ? rc[ci].pts : [...rc[ci].pts].reverse();
  const joined = new Set<number>(); let skipped = 0, off = 0;
  // a source piece past its world's edge (Obsidian Falls has two bridge pieces up to 525 m out) is not laid
  const slotOf = (c: Chain) => grid.slots.find(x => x.pieces && c.piece >= x.pieces[c.list][0] && c.piece < x.pieces[c.list][1]);
  const outside = (c: Chain) => {
    const sl = slotOf(c), x0 = sl ? sl.c * S : 0, z0 = sl ? sl.r * S : 0, x1 = sl ? x0 + S : g.n - 1, z1 = sl ? z0 + S : g.n - 1;
    return c.pts.some(q => q[0] < x0 || q[1] < z0 || q[0] > x1 || q[1] > z1);
  };
  for (const k of connectors) {
    const p: V2[] = [];
    if ('chain' in k.a.ref) { p.push(...oriented(k.a.ref.chain, k.a.ref.end)); joined.add(k.a.ref.chain); }
    p.push(...k.corr.pts.slice('chain' in k.a.ref ? 1 : 0));
    if ('chain' in k.b.ref) { const q = oriented(k.b.ref.chain, k.b.ref.end).reverse(); p.push(...q.slice(1)); joined.add(k.b.ref.chain); }
    ops.push({ op: 'road', path: path(p), seg: 32, timeoutS: 300, note: `connector ${k.seam}` });
  }
  all.forEach((c, i) => {
    if (i < rc.length && joined.has(i)) return;
    if (outside(c)) { off++; return; }
    if (c.bridge && c.pts.some(q => hAt(g, q[0], q[1]) < sea + 0.5)) { skipped++; return; }
    if (c.pts.length >= 2) ops.push({ op: 'road', path: path(c.pts), seg: 32, timeoutS: 300, ...(c.list ? { sidewalk: '1' } : {}) });
  });
  report.unshift(`network: ${rc.length} road chains, ${sc.length} sidewalk chains, ${roads.nodes[0].length} + ${roads.nodes[1].length} junctions; road ends near no junction or with a free port: ${ends.length}; bridge chains over water left out: ${skipped}; chains past the world's edge left out: ${off}`,
    `connectors: ${connectors.length}; CAW ops: ${ops.filter(o => o.op === 'junction').length} junction, ${ops.filter(o => o.op === 'road').length} road`, 'rules:');
  return { report, ops, connectors };
}

function readLots(csv: string): Lot[] {
  const rows = csv.trim().split(/\r?\n/).slice(1).map(l => [...l.matchAll(/"((?:[^"]|"")*)"/g)].map(x => x[1]));
  return rows.filter(r => r[9] === 'keep').map(r => ({ name: r[2], x: +r[3], y: +r[4], z: +r[5], rot: +r[6], sx: +r[7], sz: +r[8] }));
}

function main() {
  const { values: o, positionals: [cmd, carryDir] } = parseArgs({ allowPositionals: true, options: {
    'self-check': { type: 'boolean' }, sea: { type: 'string' }, out: { type: 'string' }, template: { type: 'string' }, id: { type: 'string' }, 'max-height': { type: 'string', default: '300' } } });
  if (o['self-check']) return selfCheck();
  if (cmd !== 'plan' || !carryDir || !o.sea || !o.out) throw new Error('usage: plan <carry> --sea <m> --out <dir> [--template <job.json>] [--id <job id>] | --self-check');
  const gf = join(carryDir, 'grid.json'), gj = existsSync(gf) ? JSON.parse(readFileSync(gf, 'utf8')) as GridInfo & { sideM: number } : undefined;
  const sea = +o.sea, maxH = +o['max-height']!, png = readPng16(readFileSync(join(carryDir, `stitched-${gj?.sideM ?? 4096}.png`)));
  if (png.w !== png.h) throw new Error('square heightmap expected');
  const g = gridFrom(png.px, png.w, maxH), roads = parseRoads(readFileSync(join(carryDir, 'res', '9063660E.bin'))), lots = readLots(readFileSync(join(carryDir, 'lots.csv'), 'utf8'));
  const before = Float32Array.from(g.h), r = plan(g, roads, lots, sea, gj ?? grid2(g.n));
  let moved = 0, under = 0; const keep = masks(g.n, lots, []).keep;
  for (let i = 0; i < g.h.length; i++) if (g.h[i] !== before[i]) { moved++; if (keep[i]) under++; }
  assert.equal(under, 0, 'terrain under a lot changed');
  mkdirSync(o.out, { recursive: true });
  const outPng = join(o.out, `stitched-${g.n}-roads.png`);
  writeFileSync(outPng, png16(toPx(g), g.n, g.n));
  r.report.push(`terrain: ${moved} samples changed (${(100 * moved / g.h.length).toFixed(2)}%), none under a lot; heightmap ${outPng}`);
  if (o.template) {
    const job = JSON.parse(readFileSync(o.template, 'utf8'));
    job.id = o.id ?? `${job.id}-roads`;
    job.note = `${job.note ?? ''} Roads: tools/seam-roads.ts (re-laid network + seam connectors), carved heightmap ${outPng}.`;
    const newStep = job.runs[0].steps.find((s: { op: string }) => s.op === 'new'); if (!newStep) throw new Error('template run 1 has no new step');
    newStep.image = outPng.replace(/\\/g, '/');
    const info = job.runs[0].steps.find((s: { op: string; expect?: Record<string, number> }) => s.op === 'info' && s.expect);
    if (info) { info.expect.sizeX = g.n; info.expect.sizeZ = g.n; }
    const r2 = job.runs[1].steps, at = r2.findIndex((s: { op: string }) => s.op === 'sea');
    if (at < 0) throw new Error('template run 2 has no sea step');
    r2.splice(at, 0, ...r.ops, { op: 'info' });
    writeFileSync(join(o.out, `${job.id}.json`), JSON.stringify(job, null, 2) + '\n');
    r.report.push(`job ${join(o.out, job.id + '.json')}: ${r.ops.length} road and junction steps before the sea step`);
  }
  writeFileSync(join(o.out, 'seam-roads-report.txt'), r.report.join('\n') + '\n');
  console.log(r.report.join('\n'));
}

function selfCheck() {
  const n = 1024, h = new Float32Array(n * n);
  for (let z = 0; z < n; z++) for (let x = 0; x < n; x++) { // flat 20 m, a 120 m ridge along x = 512 with a saddle at z = 700
    const ridge = 100 * Math.exp(-(((x - 512) / 60) ** 2)) * (1 - 0.7 * Math.exp(-(((z - 700) / 90) ** 2)));
    h[z * n + x] = 20 + ridge;
  }
  const g: Grid = { n, h, maxH: 300 };
  // PNG round trip
  const back = readPng16(png16(toPx(g), n, n)); assert.equal(back.w, n); assert.ok(Math.abs(back.px[300 * n + 512] / 65535 * 300 - h[300 * n + 512]) < 0.01);
  // network: junction 0 with pieces 1 and 2; piece 2 links on to piece 3, which ends dead
  const P = (a: V2, b: V2, links: { slot: number; id: number; flag: number }[]) => ({ pts: [a[0], a[1], a[0] + (b[0] - a[0]) * 0.4, a[1] + (b[1] - a[1]) * 0.4, a[0] + (b[0] - a[0]) * 0.6, a[1] + (b[1] - a[1]) * 0.6, b[0], b[1]], kind: 1, b: 0, links });
  const roads: Roads = { nodes: [[{ x: 200, z: 300, a: 0, kind: 1, links: [{ slot: 0, id: 2, flag: 0 }, { slot: 1, id: 3, flag: 0 }] }], []],
    pieces: [[P([205, 300], [300, 300], [{ slot: 0, id: 1, flag: 0 }]), P([200, 305], [200, 400], [{ slot: 0, id: 1, flag: 1 }, { slot: 1, id: 4, flag: 0 }]), P([200, 400], [200, 500], [{ slot: 0, id: 3, flag: 1 }])], []], refs: [], types: [] };
  const cs = chains(roads, 0);
  assert.equal(cs.length, 2);
  const long = cs.find(c => c.pts.length > 4)!;
  assert.ok(long.a.kind === 'junction' && long.b.kind === 'dead' && long.pts[long.pts.length - 1][1] === 500, JSON.stringify(long));
  // corridor across the ridge: grade held, prefers the saddle, lot untouched
  const lot: Lot = { name: 'l', x: 600, y: 20, z: 400, rot: 0, sx: 40, sz: 40 };
  const m = masks(n, [lot], []);
  const c = corridor(g, m, [380, 650], [640, 760], { ...ROAD, sea: 2 });
  assert.ok(typeof c !== 'string', String(c));
  const cc = c as Corr;
  assert.ok(cc.maxGrade <= ROAD.grade + 1e-3, `grade ${cc.maxGrade}`);
  const crest = cc.pts.reduce((b2, p) => Math.abs(p[0] - 512) < Math.abs(b2[0] - 512) ? p : b2);
  assert.ok(Math.abs(crest[1] - 700) < 120, `crossed the ridge at z ${crest[1].toFixed(0)}, saddle at 700`);
  const lotPx = h[420 * n + 620], ch = carve(g, m.keep, cc, ROAD.half);
  assert.ok(ch > 0 && h[420 * n + 620] === lotPx, 'lot pixel changed or nothing carved');
  const top = hAt(g, crest[0], crest[1]), prof = cc.prof[cc.pts.indexOf(crest)];
  assert.ok(Math.abs(top - prof) < 0.5, `centre line ${top.toFixed(1)} vs profile ${prof.toFixed(1)}`);
  // a cut beyond the limit is refused
  const steep = corridor({ n, h: Float32Array.from(h, (v, i) => v + ((i % n) > 480 && (i % n) < 545 ? 200 : 0)), maxH: 600 }, masks(n, [], []), [380, 200], [640, 200], { ...ROAD, sea: 2 });
  assert.ok(typeof steep === 'string', 'a 200 m wall was not refused');
  console.log(`seam-roads self-check: PASS (chains, PNG, corridor ${cc.len.toFixed(0)} m over the saddle at z ${crest[1].toFixed(0)}, grade ${(100 * cc.maxGrade).toFixed(1)}%, cut ${cc.maxCut.toFixed(1)} m, ${ch} samples carved, lot kept; wall refused: ${steep})`);
}

if (import.meta.main) { try { main(); } catch (e) { console.error(String((e as Error).message ?? e)); process.exitCode = 1; } }
