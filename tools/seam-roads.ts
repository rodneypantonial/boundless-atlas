// Seam roads (docs/065 GS-6 / GS-7, first version): lay a stitched set's roads again in Create a World and join the
// worlds across their seams with roads, or with walkable corridors where no road fits. Offline: reads a carry folder
// (world-stitch.ts stitch --out), writes a carved heightmap, a plan report and a CAW job; CAW lays the junctions and
// roads (host ops `junction` and `road`) and rebuilds routing.
//   node tools/seam-roads.ts plan <carry> --sea <m> --out <dir> [--template <job.json>] [--id <job id>] [--max-height 300] [--gates]
//   [--walk-fill-max <m>] [--allow-split]
// --walk-fill-max: rule C2's fill limit for S4 walk corridors on this run (default 20 m); road connectors keep 20 m.
// Rule T1 fails closed: a source world's road or sidewalk network split by the re-lay, or a world reached by boat only,
// exits 1 with only the report written; --allow-split writes the heightmap and job anyway (the report keeps the failures).
// --gates (world sets, docs/067): every road connector crosses its seam once and is cut there into two roads that meet at a
// junction exactly on the seam line, so world-stitch split pairs that junction as a gate; a corridor crossing twice is refused.
// The carry folder's grid.json (world-stitch.ts carry) gives the grid: every inner seam of a cols x rows grid of slots
// is planned, and R1 leaves out a road piece past its own world's edge. A carry folder without it is a 2 x 2 grid.
//   node tools/seam-roads.ts check <job.json | .world> [--grid n]   gate check (G1): every gate road on a CAW port, one per side,
//                                                no road across a seam; on a saved world also each seam's dry walk link. Exit 1 on
//                                                a problem or no gate
//   node tools/seam-roads.ts --self-check        synthetic terrain and network; no game data
// Why the whole network: the stitch carries the merged road resource (res/9063660E.bin), but the CAW job makes a new
// world from the PNG and the lot injector adds lots only, so without this the stitched world has no roads at all
// (docs/004 §5: "Roads in step 1: none carried over. Roads are laid in CAW along the old alignments").
// Not kept by the re-lay: road textures (CAW's default set), junction shapes (CAW's default intersection). Bridge chains
// over water are laid like any chain and counted in the report (whether CAW makes the bridge is checked in CAW).
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { parseArgs } from 'node:util';
import { inflateSync } from 'node:zlib';
import { lotPoints, parseRoads, png16, writeRoads, type Lot, type Roads } from './world-stitch.ts';
import { HALF, SNAP_M, curvePts, fair, portsOf, roadProblems } from './caw/road-geom.ts';

// One decision per seam, in this order. Printed in the report so every connector can be traced to its rule.
export const RULES = [
  'L1 layout first: stitch with a layout where every world meets another on a land seam (world-stitch.ts layout without --prefer-water); worlds that meet only on water are reached by boat only, which T1 refuses',
  'S1 water seam: a sea slot on a side, or a side whose seam band (20-150 m in) is under 15% land, gets no road and no corridor; the shared sea joins the worlds by boat only (Island Paradise boats and water taxi [community-reported; check in game])',
  'S2 road seam: both sides have a road end (a dead-end road or a junction with a free port) within 600 m (then 1000 m) of the seam: up to 2 road connectors',
  'S3 spacing: the second connector crosses the seam at least max(400 m, a quarter of the seam) from the first and uses other road ends',
  'S4 walk seam: no road connector fits (no ends on a side, or every pair refused): if the seam is already walkable in 2 places 400 m apart, nothing is made; otherwise up to 2 walk corridors',
  'C1 grade: roads at most 10% (cars on EA road pieces), walk corridors at most 30%; the profile is grade-limited from both ends',
  'C2 cut and fill: a corridor cuts through a mountain (45-degree banks) up to 45 m deep and fills up to 20 m (walk corridors: --walk-fill-max on the run, default 20 m); a deeper one is refused and the next pair is tried (no tunnels, no bridges)',
  'C3 water: a road never runs under sea + 1.5 m; it may fill water up to 2 m deep (a short causeway), deeper water is impassable',
  'C4 lots: never through a lot or within 15 m of one; terrain under a lot (and 3 m around it) is never changed',
  'C5 roads: never across another road, except within 40 m of the corridor ends',
  'C6 width: road corridor 10 m each side of the centre line (road and sidewalks), walk corridor 4 m',
  'R1 re-lay: every source junction, then every chain, bridge chains over water included (laid like any chain; CAW\'s road tool makes a bridge where a road spans water [community-reported; check in CAW]); left out: chains past their own world\'s edge (past the stitched edge when the carry has no grid.json)',
  'R2 CAW shape: a road is laid along its curve (the handles of a source piece are never path points) every 12 m, and a bend CAW would refuse (its surface overlapping itself: tighter than the 6 m half width, or a hairpin where a corridor leaves a dead end backwards) is smoothed until every piece passes tools/caw/road-geom.ts; the plan refuses a job with a piece that does not',
  'G1 gates (--gates): a junction centred on the seam point, turned along the crossing; the road of each side ends on the port facing it (6 m out, CAW snaps within 1 m) with snap: end; a crossing more than 60 degrees off square is refused; S4 walk corridors run from dry land to dry land (150-600 m out) and the report says whether dry land is linked',
  'T1 travel: per source world, the road and sidewalk places (junctions and road ends) its network joined stay joined after the re-lay (laid chains plus connectors); each seam pair is road (the joined road network links the two worlds), walk (an S4 dry walk link) or boat-only; every world must reach every other by road or on foot. A failure exits 1 and writes only the report, unless --allow-split',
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
export type Chain = { list: 0 | 1; pts: V2[]; knots: V2[][]; a: Term; b: Term; bridge: boolean; piece: number }; // piece: one of its pieces (index in its list); knots: each piece's 4 knots, in laying order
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
    const a = term(i, port), pts: V2[] = [], knots: V2[][] = []; let cur = i, enter = port, bridge = false, b: Term;
    for (;;) {
      seen[cur] = 1; bridge ||= bridges.has(cur + 1 + pieceBase);
      knots.push(ptsOf(cur, enter));
      for (const p of ptsOf(cur, enter)) { const l = pts[pts.length - 1]; if (!l || Math.hypot(p[0] - l[0], p[1] - l[1]) > 0.5) pts.push(p); }
      const exit = 1 - enter, l = link(cur, exit), q = l ? pieceOf(l.id) : -1;
      if (q < 0 || seen[q]) { b = term(cur, exit); break; }
      cur = q; enter = l!.flag;
    }
    out.push({ list, pts, knots, a, b, bridge, piece: s });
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
export type Seam = { name: string; axis: 'x' | 'z'; at: number; from: number; to: number; sea?: boolean; slots: [V2, V2] }; // sea: a side is a sea slot; slots: [c, r] of side A, side B
// grid.json of a carry folder (world-stitch.ts carry); world null = a sea slot; pieces[list] = [first, end) of the slot's
// pieces in the merged list; layoutHash: world-stitch.ts layoutHash of the slots (carried into the report and the job note)
export type GridInfo = { cols: number; rows: number; slotM: number; layoutHash?: string; slots: { c: number; r: number; world: string | null; pieces: number[][] | null }[] };
export const grid2 = (n: number): GridInfo => ({ cols: 2, rows: 2, slotM: n / 2, slots: [[0, 0], [1, 0], [0, 1], [1, 1]].map(([c, r]) => ({ c, r, world: '?', pieces: null })) });
// x lines row by row, then z lines (the 2 x 2 order: x = S over rows 0 and 1, then z = S over columns 0 and 1)
export const seamsOf = (G: GridInfo): Seam[] => {
  const S = G.slotM, out: Seam[] = [], sea = (c: number, r: number) => G.slots.find(x => x.c === c && x.r === r)?.world === null;
  for (let r = 0; r < G.rows; r++) for (let c = 1; c < G.cols; c++) out.push({ name: `x=${c * S}, z ${r * S}..${(r + 1) * S}`, axis: 'x', at: c * S, from: r * S, to: (r + 1) * S, sea: sea(c - 1, r) || sea(c, r), slots: [[c - 1, r], [c, r]] });
  for (let r = 1; r < G.rows; r++) for (let c = 0; c < G.cols; c++) out.push({ name: `z=${r * S}, x ${c * S}..${(c + 1) * S}`, axis: 'z', at: r * S, from: c * S, to: (c + 1) * S, sea: sea(c, r - 1) || sea(c, r), slots: [[c, r - 1], [c, r]] });
  return out;
};
const across = (s: Seam, p: V2) => (s.axis === 'x' ? p[0] : p[1]) - s.at; // < 0: side A
const along = (s: Seam, p: V2) => s.axis === 'x' ? p[1] : p[0];
const pt = (s: Seam, u: number, off: number): V2 => s.axis === 'x' ? [s.at + off, u] : [u, s.at + off];
// Where a path crosses a seam line: the point exactly on the line, between pts[k - 1] and pts[k]. A point on the line counts
// as side B, so a path touching the line once is one cut. Used by --gates (world-regions.ts split: a junction on the seam is
// a gate, a road piece across the seam refuses the split).
export function seamCuts(pts: V2[], seams: Seam[]): { k: number; p: V2; seam: string }[] {
  const out: { k: number; p: V2; seam: string }[] = [];
  for (let k = 1; k < pts.length; k++) for (const s of seams) {
    const da = across(s, pts[k - 1]), db = across(s, pts[k]);
    if ((da < 0) === (db < 0)) continue;
    const t = da / (da - db), u = along(s, pts[k - 1]) + (along(s, pts[k]) - along(s, pts[k - 1])) * t;
    if (u >= s.from && u <= s.to) out.push({ k, p: pt(s, u, 0), seam: s.name });
  }
  return out;
}
// Cut a connector at its one seam crossing into a gate: a junction centred on the seam point, turned along the crossing leg, and
// two roads, each ending on the port that faces its side (slot 3 behind the junction for side A, slot 1 ahead for side B), so
// CAW snaps both (road-geom.ts portsOf / SNAP_M: a road ended at the centre is 6 m from every port and never snaps). Path
// points within the junction or 2 m past its port are dropped so the last leg is no sliver and comes in along the port normal.
export function gateRoads(p: V2[], cut: { k: number; p: V2 }) {
  const r2 = (v: number) => +v.toFixed(2), c: V2 = [r2(cut.p[0]), r2(cut.p[1])];
  const dx = p[cut.k][0] - p[cut.k - 1][0], dz = p[cut.k][1] - p[cut.k - 1][1], rot = +Math.atan2(dx, dz).toFixed(5);
  const P = portsOf(c[0], c[1], rot).map(q => [r2(q.p[0]), r2(q.p[1])] as V2), far = (q: V2) => Math.hypot(q[0] - c[0], q[1] - c[1]) >= HALF.road + 2;
  return { centre: c, rot, a: [...p.slice(0, cut.k).filter((q, i) => i === 0 || far(q)), P[3]], b: [...p.slice(cut.k).filter((q, i, a) => i === a.length - 1 || far(q)).reverse(), P[1]] };
}
// Share of a crossing leg's direction across the seam (1 = square to the line): under GATE_SQUARE a gate's ports sit too
// close to the line (6 m x this) and its junction lies along the seam; such a connector is refused.
export const GATE_SQUARE = 0.5;
export const squareness = (s: Seam, a: V2, b: V2) => { const d = [b[0] - a[0], b[1] - a[1]], l = Math.hypot(d[0], d[1]) || 1; return Math.abs(s.axis === 'x' ? d[0] : d[1]) / l; };

// Does dry walkable land link the two sides of a seam? Flood over cells of `cell` m in a band `reach` + 200 m either side: dry =
// above sea + 0.5 m, a step between cells at most 0.45 m per metre (the S4 test's slope). A link = one dry component that reaches
// `reach` m into both sides; returns the seam offsets (along the line) where such components touch it.
export function dryLinks(h: (x: number, z: number) => number, sea: number, s: Seam, reach = 300, cell = 2): number[] {
  const band = reach + 200, A = Math.floor(2 * band / cell) + 1, U = Math.floor((s.to - s.from) / cell) + 1, N = A * U;
  const at = (i: number, k: number) => pt(s, s.from + k * cell, -band + i * cell), H = new Float32Array(N);
  for (let k = 0; k < U; k++) for (let i = 0; i < A; i++) { const q = at(i, k); H[k * A + i] = h(q[0], q[1]); }
  const comp = new Int32Array(N).fill(-1), mid = Math.round(band / cell), deep = Math.floor(reach / cell), out: number[] = [];
  for (let s0 = 0, id = 0; s0 < N; s0++) {
    if (comp[s0] >= 0 || !(H[s0] > sea + 0.5)) continue;
    const st = [s0], seamAt: number[] = []; comp[s0] = id; let lo = s0 % A, hi = lo;
    while (st.length) {
      const c = st.pop()!, i = c % A, k = (c / A) | 0; lo = Math.min(lo, i); hi = Math.max(hi, i); if (i === mid) seamAt.push(s.from + k * cell);
      for (const [di, dk] of [[1, 0], [-1, 0], [0, 1], [0, -1]]) {
        const a = i + di, b = k + dk; if (a < 0 || b < 0 || a >= A || b >= U) continue;
        const d = b * A + a; if (comp[d] >= 0 || !(H[d] > sea + 0.5) || Math.abs(H[d] - H[c]) / cell > 0.45) continue;
        comp[d] = id; st.push(d);
      }
    }
    if (lo <= mid - deep && hi >= mid + deep) out.push(...seamAt);
    id++;
  }
  return out.sort((x, y) => x - y);
}

export function plan(g: Grid, roads: Roads, lots: Lot[], sea: number, grid: GridInfo = grid2(g.n), gates = false, walkFillMax = WALK.maxFill) {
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
  const S = grid.slotM, near1 = (m: number) => Math.min(m, S), lines = seamsOf(grid), walkLink = new Set<string>(); // seams that dry land links (T1 walk)
  for (const s of lines) {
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
        const nCut = gates ? seamCuts(c.pts, lines).length : 1;
        if (nCut !== 1) { refused.push(`crosses seam lines ${nCut} times (a gate needs exactly 1)`); continue; }
        const k1 = gates ? seamCuts(c.pts, lines)[0].k : 0;
        if (gates && squareness(s, c.pts[k1 - 1], c.pts[k1]) < GATE_SQUARE) { refused.push(`crosses the seam at more than ${(Math.acos(GATE_SQUARE) * 180 / Math.PI).toFixed(0)} degrees from square (the gate's ports would lie on the line)`); continue; }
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
    if (spread) { walkLink.add(s.name); report.push(`seam ${s.name}: S4 already walkable at ${ok.length} of ${Math.floor((s.to - s.from - 80) / 16)} checks (${ok[0]}..${ok[ok.length - 1]} m), nothing made${refused.length ? `; road pairs refused: ${refused.slice(0, 4).join('; ')}` : ''}`); continue; }
    let walks = 0;
    // a corridor runs from dry land to dry land: each end at the first point from 150 m out (to 600 m) with 32 m of dry land
    // beyond it; ends in the sea made dry dikes that link nothing (AtlasSlide4096 x=2048 south seam, 2026-12-04)
    const dryEnd = (u: number, side: number) => { for (let off = near1(150); off <= near1(600); off += 8) if ([0, 8, 16, 24, 32].every(e => hAt(g, ...pt(s, u, side * Math.min(off + e, S - 1))) > sea + 0.5)) return pt(s, u, side * off); return null; };
    for (const u of [s.from + (s.to - s.from) * 0.3, s.from + (s.to - s.from) * 0.7]) {
      const ea = dryEnd(u, -1), eb = dryEnd(u, 1);
      if (!ea || !eb) { report.push(`seam ${s.name}: S4 walk corridor at ${u.toFixed(0)} m refused: no dry land within ${near1(600)} m on side ${ea ? 'B' : 'A'}`); continue; }
      const c = corridor(g, m, ea, eb, { ...WALK, maxFill: walkFillMax, sea });
      if (typeof c === 'string') { report.push(`seam ${s.name}: S4 walk corridor at ${u.toFixed(0)} m refused: ${c}`); continue; }
      carve(g, m.keep, c, WALK.half); walks++;
      report.push(`seam ${s.name}: S4 walk corridor at ${u.toFixed(0)} m: ${c.len.toFixed(0)} m, grade max ${(100 * c.maxGrade).toFixed(0)}%, cut max ${c.maxCut.toFixed(1)} m, fill max ${c.maxFill.toFixed(1)} m`);
    }
    if (!walks) report.push(`seam ${s.name}: no road and no walk corridor: this seam is closed`);
    else { const at = dryLinks((x, z) => hAt(g, x, z), sea, s); if (at.length) walkLink.add(s.name); report.push(`seam ${s.name}: S4 dry walk link after carving: ${at.length ? `yes, at ${at[0]}..${at[at.length - 1]} m` : 'NO (the corridors link no dry land on both sides)'}`); }
  }
  // CAW ops: every junction first, then every chain (a connector joins its chains into one road)
  for (const list of [0, 1] as const) roads.nodes[list].forEach(nd => { if (nd.links.length) ops.push({ op: 'junction', x: +nd.x.toFixed(2), z: +nd.z.toFixed(2), rot: +nd.a.toFixed(5), sidewalk: list ? '1' : '0', timeoutS: 60 }); });
  const path = (p: V2[]) => p.map(q => `${q[0].toFixed(2)},${q[1].toFixed(2)}`).join(';');
  // a chain along its curve, ending at its end `endLast` (R2)
  const oriented = (ci: number, endLast: 'a' | 'b') => { const c = curvePts(rc[ci].knots, HALF.road); return endLast === 'b' ? c : c.reverse(); };
  const faired = (p: V2[], half: number) => fair(p, half).pts;
  const joined = new Set<number>(); let bridges = 0, off = 0, crossing = 0;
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
    if (!gates) { ops.push({ op: 'road', path: path(faired(p, HALF.road)), seg: 32, timeoutS: 300, note: `connector ${k.seam}` }); continue; }
    const cuts = seamCuts(p, lines);
    if (cuts.length !== 1) throw new Error(`connector ${k.seam}: the joined road crosses seam lines ${cuts.length} times`);
    const gr = gateRoads(p, cuts[0]), [ra, rb] = [gr.a, gr.b].map(h => faired(h, HALF.road)); // each half ends on its port, on its side
    ops.push({ op: 'junction', x: gr.centre[0], z: gr.centre[1], rot: gr.rot, sidewalk: '0', timeoutS: 60, note: `gate ${cuts[0].seam}` },
      { op: 'road', path: path(ra), seg: 32, timeoutS: 300, snap: 'end', note: `connector ${k.seam}, gate side A` },
      { op: 'road', path: path(rb), seg: 32, timeoutS: 300, snap: 'end', note: `connector ${k.seam}, gate side B` });
    report.push(`gate ${cuts[0].seam}: junction at ${gr.centre[0].toFixed(2)}, ${gr.centre[1].toFixed(2)} rot ${gr.rot} (connector ${k.seam}); roads end on its ports ${ra.at(-1)!.map(v => v.toFixed(2))} / ${rb.at(-1)!.map(v => v.toFixed(2))}`);
  }
  const laid = new Set<number>(), why = new Map<number, string>(); // index in all: laid (alone or in a connector), or why not
  all.forEach((c, i) => {
    if (i < rc.length && joined.has(i)) { laid.add(i); return; }
    if (outside(c)) { off++; why.set(i, 'past its world\'s edge'); return; }
    if (gates && seamCuts(c.pts, lines).length) { crossing++; why.set(i, 'across a seam line'); return; } // a piece across a seam refuses the split
    if (c.bridge && c.pts.some(q => hAt(g, q[0], q[1]) < sea + 0.5)) bridges++; // laid as any chain (R1)
    const half = c.list ? HALF.footpath : HALF.road;
    if (c.pts.length >= 2) { ops.push({ op: 'road', path: path(faired(curvePts(c.knots, half), half)), seg: 32, timeoutS: 300, ...(c.list ? { sidewalk: '1' } : {}) }); laid.add(i); }
    else why.set(i, 'under 0.5 m long');
  });
  // R2: every road step as the host lays it (path rounded to 0.01 m) must pass CAW's test, so the job never stops halfway
  const refused = roadProblems([{ steps: ops }]);
  if (refused.length) throw new Error(`R2: ${refused.length} road step(s) CAW would refuse: ${refused.slice(0, 5).join('; ')}`);
  // G1: every gate road ends on a port CAW snaps, one on each side; no road crosses a seam line
  const gp = gates ? gateProblems(ops, lines).problems : [];
  if (gp.length) throw new Error(`G1: ${gp.length} gate problem(s): ${gp.slice(0, 5).join('; ')}`);
  // T1: places = chain ends (a junction, or a chain's own dead end); before = every source chain, after = the laid chains
  // plus the connectors. A laid chain's ends snap back to their junctions in CAW (host Snap), so it joins them as before.
  const uf = () => { const p = new Map<string, string>(), f = (v: string): string => { for (let q; (q = p.get(v)) !== undefined && q !== v; v = q) p.set(v, p.get(q) ?? q); return v; }; return { f, u: (a: string, b: string) => { p.set(f(a), f(b)); } }; };
  const vx = (i: number, e: 'a' | 'b') => { const t = all[i][e]; return t.kind === 'junction' ? `j${all[i].list}:${t.node}` : `d${i}${e}`; };
  const endV = (e: End) => 'chain' in e.ref ? vx(e.ref.chain, e.ref.end) : `j0:${e.ref.node}`;
  const B = uf(), A = uf();
  all.forEach((_, i) => B.u(vx(i, 'a'), vx(i, 'b')));
  for (const i of laid) A.u(vx(i, 'a'), vx(i, 'b'));
  for (const k of connectors) A.u(endV(k.a), endV(k.b));
  const slotAt = (p: V2) => `${Math.min(grid.cols - 1, Math.max(0, Math.floor(p[0] / S)))},${Math.min(grid.rows - 1, Math.max(0, Math.floor(p[1] / S)))}`;
  const chainSlot = (c: Chain) => { const sl = slotOf(c); return sl ? `${sl.c},${sl.r}` : slotAt(c.pts[0]); };
  const worldAt = (k: string) => `${grid.slots.find(x => `${x.c},${x.r}` === k)?.world ?? '(sea)'} (${k})`;
  const splits: string[] = [], parts = new Map<string, { i: number; after: Set<string> }>();
  for (const i of laid) for (const e of ['a', 'b'] as const) { const v = vx(i, e), b = B.f(v), x = parts.get(b) ?? { i, after: new Set<string>() }; x.after.add(A.f(v)); parts.set(b, x); }
  for (const [b, x] of parts) if (x.after.size > 1) {
    const out = [...why].filter(([i]) => B.f(vx(i, 'a')) === b).map(([i, w]) => `chain at ${all[i].pts[0].map(v => v.toFixed(0))} (${w})`);
    splits.push(`${worldAt(chainSlot(all[x.i]))}: ${all[x.i].list ? 'sidewalk' : 'road'} network in ${x.after.size} parts where it was one; left out: ${out.slice(0, 3).join(', ') || 'none'}`);
  }
  // seam pairs: road when one joined road component reaches both worlds, else walk when dry land links the seam, else boat-only
  const reach = new Map<string, Set<string>>(), mark = (v: string, k: string) => { const r = A.f(v); (reach.get(r) ?? reach.set(r, new Set()).get(r)!).add(k); };
  for (const i of laid) if (!all[i].list) mark(vx(i, 'a'), chainSlot(all[i]));
  for (const k of connectors) for (const e of [k.a, k.b]) mark(endV(e), slotAt([e.x, e.z]));
  const pairs = lines.filter(s => !s.sea).map(s => {
    const [a, b] = s.slots.map(q => q.join()), road = [...reach.values()].some(r => r.has(a) && r.has(b));
    return { seam: s.name, a, b, kind: road ? 'road' : walkLink.has(s.name) ? 'walk' : 'boat-only' };
  });
  const W = uf(), groups = new Map<string, string[]>();
  for (const p of pairs) if (p.kind !== 'boat-only') W.u(p.a, p.b);
  for (const x of grid.slots) if (x.world !== null) { const k = `${x.c},${x.r}`, r = W.f(k); groups.set(r, [...(groups.get(r) ?? []), k]); }
  if (groups.size > 1) splits.push(`cross-world travel boat-only between ${[...groups.values()].map(gr => gr.map(worldAt).join(' + ')).join(' | ')}`);
  report.push(...pairs.map(p => `pair ${worldAt(p.a)} | ${worldAt(p.b)} across ${p.seam}: ${p.kind}`),
    `T1 travel: ${splits.length ? `FAIL, ${splits.length} problem(s)` : 'PASS'}: ${laid.size} of ${all.length} chains laid, ${pairs.length} seam pairs, ${groups.size} land-linked group(s) of worlds`, ...splits.map(x => '  ' + x));
  report.unshift(`network: ${rc.length} road chains, ${sc.length} sidewalk chains, ${roads.nodes[0].length} + ${roads.nodes[1].length} junctions; road ends near no junction or with a free port: ${ends.length}; bridge chains over water laid: ${bridges}; chains past the world's edge left out: ${off}${gates ? `; chains across a seam line left out: ${crossing}` : ''}`,
    `connectors: ${connectors.length}; CAW ops: ${ops.filter(o => o.op === 'junction').length} junction, ${ops.filter(o => o.op === 'road').length} road`, 'rules:');
  return { report, ops, connectors, gates: gates ? connectors.length : 0, pairs, splits };
}

// ---- gate check (offline): every gate and seam crossing ends on a port CAW snaps (road-geom.ts portsOf / SNAP_M)
const onSeam = (ss: Seam[], x: number, z: number) => ss.find(s => Math.abs((s.axis === 'x' ? x : z) - s.at) <= 0.05 && (s.axis === 'x' ? z : x) >= s.from && (s.axis === 'x' ? z : x) <= s.to);
export const gridN = (S: number, n: number): GridInfo => ({ cols: n, rows: n, slotM: S / n, slots: Array.from({ length: n * n }, (_, i) => ({ c: i % n, r: Math.floor(i / n), world: '?', pieces: null })) });
// A planned CAW job's steps: a road may not cross a seam line (split refuses it); a gate = a junction on a seam line (a junction
// op, or a road's junction start|end, made at that end turned along the road); each gate needs, on each side of the line, one
// road ending within SNAP_M of a port on that side, coming in along the port's normal, with that end required to snap (snap or
// junction start|end|both). A road ending inside a gate but off its ports never joins it.
export function gateProblems(steps: Record<string, unknown>[], ss: Seam[]): { gates: number; problems: string[] } {
  const bad: string[] = [], roads: { n: number; p: V2[]; must: string }[] = [], gates: { n: number; c: V2; rot: number; fp: boolean; seam: Seam }[] = [];
  steps.forEach((st, i) => {
    if (st.op === 'junction') { const s = onSeam(ss, Number(st.x), Number(st.z)); if (s) gates.push({ n: i + 1, c: [Number(st.x), Number(st.z)], rot: Number(st.rot ?? 0), fp: st.sidewalk === '1', seam: s }); }
    if (st.op !== 'road' || typeof st.path !== 'string') return;
    const p = st.path.split(';').map(q => q.split(',').map(Number) as V2), j = String(st.junction ?? '');
    roads.push({ n: i + 1, p, must: String(st.snap ?? j) });
    for (const [want, e, f] of [['start', p[0], p[1]], ['end', p[p.length - 1], p[p.length - 2]]] as const) if (j === want || j === 'both') {
      const s = onSeam(ss, e[0], e[1]); if (s) gates.push({ n: i + 1, c: e, rot: Number(st.junctionRot ?? Math.atan2(e[0] - f[0], e[1] - f[1])), fp: st.sidewalk === '1', seam: s });
    }
    for (const c of seamCuts(p, ss)) bad.push(`step ${i + 1} (road): touches or crosses seam ${c.seam} at ${c.p.map(v => v.toFixed(2))} (split refuses a piece across a seam; end it on a gate port)`);
  });
  for (const g of gates) {
    const P = portsOf(g.c[0], g.c[1], g.rot, g.fp), sides = new Set<number>(), where = `gate ${g.seam.name} at ${g.c.map(v => v.toFixed(2))} (step ${g.n})`;
    for (const r of roads) for (const [end, e, f] of [['start', r.p[0], r.p[1]], ['end', r.p[r.p.length - 1], r.p[r.p.length - 2]]] as const) {
      const dc = Math.hypot(e[0] - g.c[0], e[1] - g.c[1]); if (dc > HALF.road + SNAP_M) continue;
      const k = P.findIndex(q => Math.hypot(e[0] - q.p[0], e[1] - q.p[1]) <= SNAP_M);
      if (k < 0) { bad.push(`${where}: step ${r.n} (road) ${end} ends ${dc.toFixed(2)} m from the centre, on no port (CAW snaps within ${SNAP_M} m of a port, ports ${HALF.road} m out)`); continue; }
      if (r.must !== end && r.must !== 'both') bad.push(`${where}: step ${r.n} (road) ${end} is on port ${k} but not required to snap (snap: ${end})`);
      const l = Math.hypot(e[0] - f[0], e[1] - f[1]) || 1, inward = ((e[0] - f[0]) * -P[k].n[0] + (e[1] - f[1]) * -P[k].n[1]) / l;
      if (inward < 0.5) bad.push(`${where}: step ${r.n} (road) ${end} comes into port ${k} ${(Math.acos(Math.max(-1, Math.min(1, inward))) * 180 / Math.PI).toFixed(0)} degrees off its normal`);
      const side = Math.sign((g.seam.axis === 'x' ? P[k].p[0] : P[k].p[1]) - g.seam.at);
      if (side) sides.add(side); else bad.push(`${where}: port ${k} lies on the seam line`);
    }
    if (sides.size < 2) bad.push(`${where}: ${sides.size ? 'one side' : 'no side'} has a road on a port (a gate needs one on each side)`);
  }
  return { gates: gates.length, problems: bad };
}
// The same on a saved world's road network: each junction on a seam line needs linked pieces on both sides, each ending on a
// port of it (the AtlasSlide4096 10:38 world: gate at 3169.22, 2048 with no links).
export function worldGateProblems(r: Roads, ss: Seam[]): { gates: number; problems: string[] } {
  const bad: string[] = [], pieces = [...r.pieces[0], ...r.pieces[1]], base = r.nodes[0].length + r.nodes[1].length; let gates = 0;
  r.nodes.forEach((list, li) => list.forEach(nd => {
    const s = onSeam(ss, nd.x, nd.z); if (!s) return; gates++;
    const P = portsOf(nd.x, nd.z, nd.a, li === 1), sides = new Set<number>(), where = `gate ${s.name} at ${nd.x.toFixed(2)}, ${nd.z.toFixed(2)}`;
    for (const l of nd.links) {
      const pc = pieces[l.id - base - 1]; if (!pc) continue;
      const e = [[pc.pts[0], pc.pts[1]], [pc.pts[6], pc.pts[7]]].sort((a, b) => Math.hypot(a[0] - nd.x, a[1] - nd.z) - Math.hypot(b[0] - nd.x, b[1] - nd.z))[0];
      const k = P.findIndex(q => Math.hypot(e[0] - q.p[0], e[1] - q.p[1]) <= 0.05);
      if (k < 0) { bad.push(`${where}: linked piece ${l.id} ends off its ports`); continue; }
      sides.add(Math.sign((s.axis === 'x' ? P[k].p[0] : P[k].p[1]) - s.at));
    }
    if (sides.size < 2) bad.push(`${where}: ${nd.links.length} link(s), ${sides.size ? 'one side' : 'no side'} joined (a gate needs a road on each side)`);
  }));
  pieces.forEach((pc, i) => { const p: V2[] = [[pc.pts[0], pc.pts[1]], [pc.pts[6], pc.pts[7]]]; const c = seamCuts(p, ss).find(x => !gatesNear(r, x.p)); if (c) bad.push(`road piece ${base + i + 1} at ${p[0].map(v => v.toFixed(1))} crosses seam ${c.seam}`); });
  return { gates, problems: bad };
}
const gatesNear = (r: Roads, p: V2) => r.nodes.some(l => l.some(nd => Math.hypot(nd.x - p[0], nd.z - p[1]) <= HALF.road + SNAP_M));

function readLots(csv: string): Lot[] {
  const rows = csv.trim().split(/\r?\n/).slice(1).map(l => [...l.matchAll(/"((?:[^"]|"")*)"/g)].map(x => x[1]));
  return rows.filter(r => r[9] === 'keep').map(r => ({ name: r[2], x: +r[3], y: +r[4], z: +r[5], rot: +r[6], sx: +r[7], sz: +r[8] }));
}

// check <job.json | .world> [--grid n]: the gate check on a planned job (its steps; size from its info expect) or a saved world
// (its road network, plus per seam whether dry walkable land links the sides). Exit 1 on a problem or no gate at all.
async function checkCli(file: string | undefined, gridArg = '2') {
  if (!file) throw new Error('usage: check <job.json | .world> [--grid n]');
  const n = +gridArg; let res: { gates: number; problems: string[] }, info: string[] = [];
  if (/\.json$/i.test(file)) {
    const job = JSON.parse(readFileSync(file, 'utf8')), S = Number(job.runs.flatMap((r: { steps: Record<string, any>[] }) => r.steps).find((s: Record<string, any>) => s.op === 'info' && s.expect?.sizeX)?.expect.sizeX);
    if (!(S > 0)) throw new Error(`${file}: no info step with expect.sizeX (the world size)`);
    const ss = seamsOf(gridN(S, n)), all = job.runs.map((r: { steps: Record<string, unknown>[] }) => gateProblems(r.steps, ss));
    res = { gates: all.reduce((a: number, r: { gates: number }) => a + r.gates, 0), problems: all.flatMap((r: { problems: string[] }, i: number) => r.problems.map(p => `run ${i + 1} ${p}`)) };
  } else {
    const wr = await import('./world-regions.ts'), ws = await import('./world-stitch.ts');
    const d = wr.readRegion(readFileSync(file)), ss = seamsOf(gridN(d.S, n)), seaR = d.w.get(ws.T_SEA), sea = seaR ? ws.seaLevelOf(d.w.body(seaR)) : NaN, N1 = d.S + 1;
    res = d.roads ? worldGateProblems(d.roads, ss) : { gates: 0, problems: [] };
    const h = (x: number, z: number) => d.hs[Math.min(d.S, Math.max(0, Math.round(z))) * N1 + Math.min(d.S, Math.max(0, Math.round(x)))] * d.scale;
    for (const s of ss) { const at = dryLinks(h, sea, s); info.push(`seam ${s.name}: dry walk link ${at.length ? `at ${at[0]}..${at[at.length - 1]} m (${at.length} of ${Math.floor((s.to - s.from) / 2) + 1} line cells)` : 'none'} (sea ${sea.toFixed(2)} m)`); }
  }
  console.log([...info, `gates: ${res.gates}, problems: ${res.problems.length}`, ...res.problems.map(p => '  ' + p)].join('\n'));
  if (res.problems.length || !res.gates) process.exitCode = 1;
}

function main() {
  const { values: o, positionals: [cmd, carryDir] } = parseArgs({ allowPositionals: true, options: {
    'self-check': { type: 'boolean' }, sea: { type: 'string' }, out: { type: 'string' }, template: { type: 'string' }, id: { type: 'string' }, 'max-height': { type: 'string', default: '300' }, gates: { type: 'boolean' }, 'walk-fill-max': { type: 'string', default: String(WALK.maxFill) }, grid: { type: 'string', default: '2' }, 'allow-split': { type: 'boolean' } } });
  if (o['self-check']) return selfCheck();
  if (cmd === 'check') return checkCli(carryDir, o.grid);
  if (cmd !== 'plan' || !carryDir || !o.sea || !o.out) throw new Error('usage: plan <carry> --sea <m> --out <dir> [--template <job.json>] [--id <job id>] [--gates] [--walk-fill-max <m>] [--allow-split] | --self-check');
  const walkFill = +o['walk-fill-max']!; if (!(walkFill > 0 && walkFill <= 45)) throw new Error(`--walk-fill-max ${o['walk-fill-max']}: 0 < m <= 45 expected`);
  const gf = join(carryDir, 'grid.json'), gj = existsSync(gf) ? JSON.parse(readFileSync(gf, 'utf8')) as GridInfo & { sideM: number } : undefined;
  const sea = +o.sea, maxH = +o['max-height']!, png = readPng16(readFileSync(join(carryDir, `stitched-${gj?.sideM ?? 4096}.png`)));
  if (png.w !== png.h) throw new Error('square heightmap expected');
  const g = gridFrom(png.px, png.w, maxH), roads = parseRoads(readFileSync(join(carryDir, 'res', '9063660E.bin'))), lots = readLots(readFileSync(join(carryDir, 'lots.csv'), 'utf8'));
  const before = Float32Array.from(g.h), r = plan(g, roads, lots, sea, gj ?? grid2(g.n), !!o.gates, walkFill);
  let moved = 0, under = 0; const keep = masks(g.n, lots, []).keep;
  for (let i = 0; i < g.h.length; i++) if (g.h[i] !== before[i]) { moved++; if (keep[i]) under++; }
  assert.equal(under, 0, 'terrain under a lot changed');
  mkdirSync(o.out, { recursive: true });
  if (gj?.layoutHash) r.report.push(`layout hash ${gj.layoutHash} (grid.json)`);
  if (r.splits.length && !o['allow-split']) { // T1 fails closed: no heightmap, no job
    writeFileSync(join(o.out, 'seam-roads-report.txt'), r.report.join('\n') + '\n'); console.log(r.report.join('\n'));
    throw new Error(`T1: ${r.splits.length} travel problem(s), only ${join(o.out, 'seam-roads-report.txt')} written (--allow-split writes the heightmap and job anyway): ${r.splits.slice(0, 3).join('; ')}`);
  }
  if (r.splits.length) r.report.push(`T1: ${r.splits.length} travel problem(s) allowed by --allow-split`);
  const outPng = join(o.out, `stitched-${g.n}-roads.png`);
  writeFileSync(outPng, png16(toPx(g), g.n, g.n));
  r.report.push(`terrain: ${moved} samples changed (${(100 * moved / g.h.length).toFixed(2)}%), none under a lot; heightmap ${outPng}`);
  if (o.template) {
    const job = JSON.parse(readFileSync(o.template, 'utf8'));
    job.id = o.id ?? `${job.id}-roads`;
    job.note = `${job.note ?? ''} Roads: tools/seam-roads.ts (re-laid network + seam connectors), carved heightmap ${outPng}${gj?.layoutHash ? `, layout hash ${gj.layoutHash}` : ''}.`;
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
  // --walk-fill-max: a walk corridor over a narrow 38 m deep trench along x = 512 fills about 25 m: the default 20 m refuses it, 30 m takes it
  const trench: Grid = { n, h: new Float32Array(n * n).map((_, i) => 60 - 38 * Math.exp(-((((i % n) - 512) / 6) ** 2))), maxH: 300 };
  const wf20 = corridor(trench, masks(n, [], []), [362, 500], [662, 500], { ...WALK, sea: 2 });
  const wf30 = corridor(trench, masks(n, [], []), [362, 500], [662, 500], { ...WALK, maxFill: 30, sea: 2 });
  assert.ok(typeof wf20 === 'string' && /^fill/.test(wf20), `default walk fill limit did not refuse: ${typeof wf20 === 'string' ? wf20 : wf20.maxFill}`);
  assert.ok(typeof wf30 !== 'string' && wf30.maxFill > 20 && wf30.maxFill <= 30, String(typeof wf30 === 'string' ? wf30 : wf30.maxFill));
  // --gates: two dead-end roads either side of the x = 512 seam on flat land; the connector is cut into two roads meeting at
  // a junction exactly on the seam, no road leg crosses it
  const flat: Grid = { n, h: new Float32Array(n * n).fill(20), maxH: 300 }, P1 = (a: V2, b: V2) => P(a, b, []);
  const two: Roads = { nodes: [[], []], pieces: [[P1([300, 700], [440, 700]), P1([580, 700], [720, 700])], []], refs: [], types: [] };
  const gp = plan(flat, two, [], 2, grid2(n), true), rd = gp.ops.filter(o => o.op === 'road') as { path: string; junction?: string }[];
  const pts = (r: { path: string }) => r.path.split(';').map(q => q.split(',').map(Number) as V2);
  assert.equal(gp.gates, 1, gp.report.join(' | '));
  assert.equal(rd.length, 2, JSON.stringify(rd));
  // the gate junction (laid before its roads) sits on the seam, turned along the crossing (+x: rot 90 degrees); road A ends on
  // its port 3 (6 m back, side A), road B on port 1 (6 m ahead, side B); both must snap
  const gj = gp.ops.find(o => o.op === 'junction' && o.x === 512) as { z: number; rot: number } | undefined;
  assert.ok(gj && gj.z === 700 && Math.abs(gj.rot - Math.PI / 2) < 1e-4 && gp.ops.indexOf(gj as never) < gp.ops.indexOf(rd[0] as never), JSON.stringify(gj));
  assert.deepEqual(rd.map(r => (r as { snap?: string }).snap), ['end', 'end']);
  const ea = pts(rd[0]).at(-1)!, eb = pts(rd[1]).at(-1)!;
  assert.ok(ea[0] === 506 && eb[0] === 518 && ea[1] === 700 && eb[1] === 700, `gate ends ${ea} / ${eb}`);
  assert.deepEqual(gateProblems(gp.ops, seamsOf(grid2(n))), { gates: 1, problems: [] });
  const L0s = () => seamsOf(grid2(n)), L0 = L0s()[0];
  // a saved gate: junction on the seam with both pieces linked on its ports passes; unlinked (the 10:38 world) fails
  const gw = (links: { slot: number; id: number; flag: number }[]): Roads => ({ nodes: [[{ x: 512, z: 700, a: Math.PI / 2, kind: 100, links }], []],
    pieces: [[P([400, 700], [506, 700], [{ slot: 0, id: 1, flag: 0 }]), P([600, 700], [518, 700], [{ slot: 0, id: 1, flag: 0 }])], []], refs: [], types: [] });
  assert.deepEqual(worldGateProblems(gw([{ slot: 3, id: 2, flag: 0 }, { slot: 1, id: 3, flag: 0 }]), L0s()), { gates: 1, problems: [] });
  assert.match(worldGateProblems(gw([]), L0s()).problems.join(), /0 link\(s\), no side joined/);
  // the old plan (road ends at the junction centre) is flagged
  assert.ok(gateProblems([{ op: 'road', path: '400,700;512,700', junction: 'end' }, { op: 'road', path: '600,700;512,700' }], L0s()).problems.some(x => /on no port/.test(x)));
  // a crossing 70 degrees off square is refused (its ports would lie 2 m off the line)
  assert.ok(squareness(L0, [500, 700], [512, 733]) < GATE_SQUARE && squareness(L0, [500, 700], [512, 710]) >= GATE_SQUARE);
  // dry links: flat dry land links the x = 512 seam; a 100 m sea channel along it does not
  assert.ok(dryLinks(() => 20, 2, L0).length > 0);
  assert.deepEqual(dryLinks((x) => Math.abs(x - 512) < 50 ? 0 : 20, 2, L0), []);
  for (const r of rd) { const xs = pts(r).map(q => q[0]); assert.ok(xs.every(x => x <= 512) || xs.every(x => x >= 512), `road crosses the seam: ${r.path}`); }
  assert.equal(plan({ ...flat, h: new Float32Array(n * n).fill(20) }, two, [], 2, grid2(n)).ops.filter(o => o.op === 'road').length, 1, 'without --gates one road');
  // a path on the line counts once; a wiggle across twice is two cuts; the far side of a seam's range is no cut
  const L = seamsOf(grid2(n));
  assert.equal(seamCuts([[500, 700], [512, 700], [530, 700]], L).length, 1);
  assert.equal(seamCuts([[500, 700], [520, 700], [505, 710], [530, 720]], L).length, 3);
  assert.deepEqual(seamCuts([[500, 600], [524, 600]], L).map(c => c.p), [[512, 600]]);
  const gr = gateRoads([[400, 600], [511, 600], [524, 600], [600, 600]], { k: 2, p: [512, 600] });
  assert.deepEqual([gr.centre, gr.rot, gr.a, gr.b], [[512, 600], 1.5708, [[400, 600], [506, 600]], [[600, 600], [524, 600], [518, 600]]]);
  assert.deepEqual(gp.splits, []);
  // R1: a bridge chain over a water channel (x 210-290) is laid, not left out
  const wet: Grid = { n, h: new Float32Array(n * n).map((_, i) => Math.abs((i % n) - 250) < 40 ? 0 : 20), maxH: 300 };
  const br: Roads = { nodes: [[], []], pieces: [[P([150, 300], [350, 300], [])], []], refs: [{ id: 1, obj: 9n, f: 1 }], types: [] };
  const bp = plan(wet, br, [], 2, grid2(n));
  assert.ok(chains(br, 0)[0].bridge && bp.ops.filter(o => o.op === 'road').length === 1 && bp.report.some(l => /bridge chains over water laid: 1;/.test(l)) && !bp.splits.length, bp.report.join(' | '));
  // T1 pairs on a 2 x 2 grid whose slot (1,1) is sea: one road connector on x = 512 north, z = 512 west walkable, the two seams
  // of (1,1) water, so (1,1) is reached by boat only
  const isl: Grid = { n, h: new Float32Array(n * n).map((_, i) => (i % n) >= 512 && i / n >= 512 ? 0 : 20), maxH: 300 };
  const pp = plan(isl, { nodes: [[], []], pieces: [[P1([300, 250], [440, 250]), P1([580, 250], [720, 250])], []], refs: [], types: [] }, [], 2, grid2(n));
  assert.deepEqual(pp.pairs.map(p => `${p.a}|${p.b} ${p.kind}`), ['0,0|1,0 road', '0,1|1,1 boat-only', '0,0|0,1 walk', '1,0|1,1 boat-only'], pp.report.join(' | '));
  assert.ok(pp.splits.length === 1 && /boat-only between .*\| \? \(1,1\)$/.test(pp.splits[0]), pp.splits.join(' | '));
  // T1 split through the CLI: junctions J1 (200, 100) and J2 (300, 100) of world A are joined by a chain that leaves A's square
  // (R1 leaves it out), so A's road network falls in two; exit 1 and only the report, then --allow-split writes the job
  const Lk = (slot: number, id: number, flag = 0) => ({ slot, id, flag }), Jn = (x: number, links: ReturnType<typeof Lk>[]) => ({ x, z: 100, a: 0, kind: 0, links }); // kind 0: no road type record needed
  const sp: Roads = { nodes: [[Jn(200, [Lk(0, 3, 1), Lk(1, 4)]), Jn(300, [Lk(0, 4, 1), Lk(1, 5)])], []], refs: [], types: [],
    pieces: [[P([100, 100], [200, 100], [Lk(1, 1)]), { pts: [200, 100, 230, -30, 270, -30, 300, 100], kind: 1, b: 0, links: [Lk(0, 1), Lk(1, 2)] }, P([300, 100], [400, 100], [Lk(0, 2)])], []] };
  for (const q of sp.pieces[0]) q.kind = 0;
  const tmp = mkdtempSync(join(tmpdir(), 'seam-roads-')), cli = (...a: string[]) => spawnSync(process.execPath, [import.meta.filename, 'plan', tmp, '--sea', '2', '--out', join(tmp, 'out'), ...a], { encoding: 'utf8' });
  try {
    mkdirSync(join(tmp, 'res'));
    writeFileSync(join(tmp, 'stitched-1024.png'), png16(toPx({ n, h: new Float32Array(n * n).fill(20), maxH: 300 }), n, n)); writeFileSync(join(tmp, 'res', '9063660E.bin'), writeRoads(sp)); writeFileSync(join(tmp, 'lots.csv'), '"a"\n');
    writeFileSync(join(tmp, 'grid.json'), JSON.stringify({ cols: 2, rows: 2, slotM: 512, sideM: 1024, layoutHash: '0123456789abcdef', slots: [[0, 0, 'A', 3], [1, 0, 'B', 3], [0, 1, 'C', 3], [1, 1, 'D', 3]].map(([c, r, world, a], k) => ({ c, r, world, pieces: [[k ? 3 : 0, a], [0, 0]] })) }));
    const r1 = cli();
    assert.ok(r1.status === 1 && /T1: 1 travel problem.*A \(0,0\): road network in 2 parts where it was one; left out: chain at 200,100 \(past its world's edge\)/.test(r1.stderr) && !existsSync(join(tmp, 'out', 'stitched-1024-roads.png')), r1.stderr);
    const r2 = cli('--allow-split'), rep = readFileSync(join(tmp, 'out', 'seam-roads-report.txt'), 'utf8');
    assert.ok(r2.status === 0 && existsSync(join(tmp, 'out', 'stitched-1024-roads.png')) && /T1: 1 travel problem\(s\) allowed by --allow-split/.test(rep) && rep.includes('layout hash 0123456789abcdef (grid.json)'), r2.stderr + rep);
  } finally { rmSync(tmp, { recursive: true, force: true }); }
  console.log(`seam-roads self-check: PASS (chains, PNG, corridor ${cc.len.toFixed(0)} m over the saddle at z ${crest[1].toFixed(0)}, grade ${(100 * cc.maxGrade).toFixed(1)}%, cut ${cc.maxCut.toFixed(1)} m, ${ch} samples carved, lot kept; wall refused: ${steep}; walk fill ${(wf30 as Corr).maxFill.toFixed(1)} m: 20 m refuses, 30 m takes it; gate at ${ea}; bridge chain laid; T1 pairs road / walk / boat-only, split exits 1, --allow-split writes)`);
}

if (import.meta.main) { try { await main(); } catch (e) { console.error(String((e as Error).message ?? e)); process.exitCode = 1; } }
