// Robustness loop for the grid stitcher (docs/065 §6): synthetic world sets on grids from 1 x 1 and 1 x N up to 8 x 8
// and non-square, through the pure pipeline (layout search, stitch heights and lot census, road merge, seam-road plan),
// with invariants checked on every case. Offline, no game data except --regress.
//   node tools/stitch-grid-test.ts [--count 40] [--seed 1]      synthetic cases (seed, seed + 1, ...)
//   node tools/stitch-grid-test.ts --mutants [--seed 1]         every mutation must make an invariant fail
//   node tools/stitch-grid-test.ts --regress <carry dir> --worlds <dir>
//        the 2 x 2 output again from the source worlds named in <carry dir>/report.txt, compared file by file
// Invariants: slots never overlap and cover the square; every lot inside the bounds and in exactly one slot, its own
// world's; seam pairs symmetric and complete (stitch and seam-roads agree); at most two road connectors and two walk
// corridors per seam; no road or corridor across a water seam; lot ids unique and a repeated world refused; the same
// seed gives the same search, heightmap and census; the census lists every placed world's lots once; the size bound.
import { existsSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { parseArgs } from 'node:util';
import { carry, landShare, loadWorld, lotPoints, mergeRoads, seamsOf, seaShifts, slotsOf, stitch, type GridShape, type Lot, type Roads, type World } from './world-stitch.ts';
import { boundLine, engineBound, formatLayout, gridModel, rng, seaFill, searchLayouts } from './stitch-grid.ts';
import { plan, seamsOf as roadSeams, type GridInfo } from './seam-roads.ts';

const SHAPES: [number, number][] = [[1, 1], [1, 2], [1, 3], [1, 5], [3, 1], [2, 2], [2, 3], [3, 2], [3, 3], [4, 4], [2, 5], [5, 3], [6, 6], [8, 8], [4, 7]];
type Kind = 'island' | 'land' | 'coast';

// One synthetic world: an island (sea at every edge), land (dry at every edge) or a coast (sea on one side); 2-5 lots
// on dry ground; dead-end roads from the middle towards each dry edge, and sometimes a piece past an edge.
function synthWorld(rand: () => number, name: string, S: number, kind: Kind, ids: Set<bigint>): { w: World; roads: Roads } {
  const sea = 2 + Math.round(rand() * 180) / 10, n = S + 1, h = new Float32Array(n * n), side = Math.floor(rand() * 4), ph = rand() * 6;
  for (let z = 0; z < n; z++) for (let x = 0; x < n; x++) {
    const u = x / S, v = z / S, wave = 4 * Math.sin(u * 7 + ph) * Math.cos(v * 5 - ph);
    let t: number;
    if (kind === 'island') t = sea - 6 + 40 * Math.max(0, 1 - (Math.hypot(u - 0.5, v - 0.5) / 0.32) ** 2) + Math.max(0, wave) * (Math.hypot(u - 0.5, v - 0.5) < 0.3 ? 1 : 0);
    else if (kind === 'land') t = sea + 12 + wave + 8 * u;
    else { const d = [u, 1 - u, v, 1 - v][side]; t = d < 0.35 ? sea - 5 : sea + 10 + wave * Math.min(1, (d - 0.35) * 8); }
    h[z * n + x] = Math.max(0, t);
  }
  const at = (x: number, z: number) => h[Math.round(z) * n + Math.round(x)];
  const lots: Lot[] = [];
  for (let k = 0, tries = 0, want = 2 + Math.floor(rand() * 4); lots.length < want && tries < 400; tries++) {
    const sx = 8 + Math.floor(rand() * 12), sz = 8 + Math.floor(rand() * 12), x = 4 + Math.floor(rand() * (S - sx - 8)), z = 4 + Math.floor(rand() * (S - sz - 8));
    if ([[x, z], [x + sx, z], [x, z + sz], [x + sx, z + sz]].some(([a, b]) => at(a, b) < sea + 1)) continue;
    let id: bigint; do id = (BigInt(Math.floor(rand() * 2 ** 32)) << 32n) | BigInt(Math.floor(rand() * 2 ** 32)); while (id === 0n || ids.has(id));
    ids.add(id); lots.push({ name: `${name}-lot${k++}`, x, y: at(x, z), z, rot: 0, sx, sz, id });
  }
  const piece = (a: [number, number], b: [number, number]) => ({ pts: [0, 1 / 3, 2 / 3, 1].flatMap(t => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t]), kind: 1, b: 0, links: [] });
  const c = S / 2, ends: [number, number][] = [[30, c], [S - 30, c], [c, 30], [c, S - 30]];
  const pieces = ends.filter(e => at(...e) > sea + 1 && at(c, c) > sea + 1).map(e => piece([c, c], e));
  if (rand() < 0.3) { const e = [[-20, c], [S + 20, c], [c, -20], [c, S + 20]][Math.floor(rand() * 4)] as [number, number]; pieces.push(piece([c, c], e)); } // past an edge
  return { w: { name, size: S, sea, h, lots, badLots: 0, res: [] }, roads: { nodes: [[], []], pieces: [pieces, []], refs: [], types: [] } };
}

type Check = { name: string; ok: boolean; detail: string };
type Row = { world: string; slot: string; x: number; z: number; sx: number; sz: number; rot: number; status: string; id: string };
const parseRows = (csv: string): Row[] => csv.trim().split(/\r?\n/).slice(1).map(l => [...l.matchAll(/"((?:[^"]|"")*)"/g)].map(m => m[1]))
  .map(f => ({ world: f[0], slot: f[1], x: +f[3], z: +f[5], rot: +f[6], sx: +f[7], sz: +f[8], status: f[9], id: f[10] }));

export const MUTANTS = ['overlap', 'lot-slot', 'seam-drop', 'roads-3', 'road-water', 'dup-id', 'nondet', 'census'] as const;
// One case: build, run, check. mutate breaks one output on purpose (the matching invariant must fail).
function runCase(seed: number, mutate?: string): { label: string; checks: Check[]; water: boolean; ms: number } {
  const t0 = Date.now(), rand = rng(seed * 7919 + 17), [cols, rows] = SHAPES[Math.floor(rand() * SHAPES.length)], grid: GridShape = { cols, rows };
  const slots = cols * rows, S = slots > 16 ? 64 : slots > 4 ? 128 : [128, 256][Math.floor(rand() * 2)];
  const count = Math.max(1, slots - 1 + Math.floor(rand() * 4)), ids = new Set<bigint>(), kinds: Kind[] = ['island', 'land', 'coast'];
  const made = Array.from({ length: count }, (_, i) => synthWorld(rand, `W${i}`, S, kinds[Math.floor(rand() * 3)], ids));
  const worlds = made.map(m => m.w), roads = made.map(m => m.roads), sea = worlds.map(w => w.sea), shifts = seaShifts(sea), top = Math.max(...sea);
  const label = `seed ${seed}: ${cols} x ${rows}, ${count} worlds of ${S} m`, checks: Check[] = [];
  const check = (name: string, ok: boolean, detail = '') => checks.push({ name, ok, detail });
  // search, twice: deterministic
  const model = gridModel(worlds, shifts, grid, seaFill(worlds, shifts, top), roads), so = { seed, top: 3, weights: { land: 1000, edge: 1 }, restarts: 3, iters: 50 * Math.max(slots, count) };
  const s1 = searchLayouts(model, so), s2 = searchLayouts(gridModel(worlds, shifts, grid, seaFill(worlds, shifts, top), roads), so);
  check('search deterministic', JSON.stringify(s1.top) === JSON.stringify(s2.top), s1.mode);
  const layout = s1.top[0].layout;
  // stitch, twice
  const r = stitch(worlds, sea, layout, 16, 400, { slope: 0.5, smooth: 4 }, grid), r2 = stitch(worlds, sea, layout, 16, 400, { slope: 0.5, smooth: 4 }, grid);
  const png2 = Buffer.from(r2.png); if (mutate === 'nondet') png2[png2.length >> 1] ^= 1;
  check('stitch deterministic', r.png.equals(png2) && r.lotsCsv === r2.lotsCsv);
  const G = r.grid.cols, side = r.side, sl = slotsOf(r.grid), names = worlds.map(w => w.name);
  check('square grid of the larger side', G === Math.max(cols, rows) && side === G * S && r.layout.length === G * G);
  check('size bound (vanilla 4096 m)', boundLine(side, grid, S, engineBound('')).ok === side <= 4096);
  // (a) slots: no overlap, the square covered
  const rects = sl.map(([c, rr]) => [c * S, rr * S, (c + 1) * S, (rr + 1) * S]);
  if (mutate === 'overlap' && rects.length > 1) rects[1] = [rects[1][0] - 1, rects[1][1], rects[1][2] - 1, rects[1][3]];
  let overlap = 0, area = 0;
  rects.forEach((a, i) => { area += (a[2] - a[0]) * (a[3] - a[1]); for (let j = i + 1; j < rects.length; j++) { const b = rects[j]; if (a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3]) overlap++; } });
  check('slots never overlap and cover the square', overlap === 0 && area === side * side, `${overlap} overlaps, area ${area} of ${side * side}`);
  // (b) lots: inside the bounds, in exactly one slot, their own world's
  const rowsAll = parseRows(r.lotsCsv);
  if (mutate === 'lot-slot' && rowsAll.length) rowsAll[0].x += S;
  let badLot = 0;
  for (const l of rowsAll) {
    const pts = lotPoints({ name: '', x: l.x, y: 0, z: l.z, rot: l.rot, sx: l.sx, sz: l.sz }), cx = l.x + l.sx / 2, cz = l.z + l.sz / 2;
    const home = r.layout.indexOf(names.indexOf(l.world)), [hc, hr] = sl[home] ?? [-1, -1];
    const inSlots = rects.filter(([x0, z0, x1, z1]) => cx >= x0 && cz >= z0 && (cx < x1 || x1 === side) && (cz < z1 || z1 === side)).length;
    const inHome = home >= 0 && `${hc}-${hr}` === l.slot && pts.every(([x, z]) => x >= hc * S - 1e-6 && z >= hr * S - 1e-6 && x <= (hc + 1) * S + 1e-6 && z <= (hr + 1) * S + 1e-6);
    if (inSlots !== 1 || !inHome || pts.some(([x, z]) => x < 0 || z < 0 || x > side || z > side)) badLot++;
  }
  check('lots inside the bounds, in one slot, their own world\'s', badLot === 0, `${badLot} of ${rowsAll.length}`);
  const placed = r.layout.filter(w => w >= 0), want = placed.reduce((s, w) => s + worlds[w].lots.length, 0);
  const listed = rowsAll.length - (mutate === 'census' ? 1 : 0);
  check('census lists every placed world\'s lots once', listed === want && r.counts.keep + r.counts.seam + r.counts.high === rowsAll.length, `${listed} rows, ${want} lots placed`);
  // (c) seams: pairs of neighbours, each once; seam-roads plans the same seams
  const pairs = seamsOf(r.grid); if (mutate === 'seam-drop' && pairs.length) pairs.pop();
  const keyOf = (a: number, b: number) => `${Math.min(a, b)}-${Math.max(a, b)}`, got = new Map<string, number>();
  let wrongAxis = 0;
  for (const [a, b, axis] of pairs) { got.set(keyOf(a, b), (got.get(keyOf(a, b)) ?? 0) + 1); const dc = sl[b][0] - sl[a][0], dr = sl[b][1] - sl[a][1]; if (!((axis === 'x' && dc === 1 && dr === 0) || (axis === 'z' && dc === 0 && dr === 1))) wrongAxis++; }
  let missing = 0;
  sl.forEach(([c, rr], i) => { if (c + 1 < G && got.get(keyOf(i, i + 1)) !== 1) missing++; if (rr + 1 < G && got.get(keyOf(i, i + G)) !== 1) missing++; });
  const pieceRanges: number[][][] = [], parts: { roads: Roads; dx: number; dz: number }[] = [], cur = [0, 0];
  r.layout.forEach((w, s) => { if (w < 0) return; parts.push({ roads: roads[w], dx: sl[s][0] * S, dz: sl[s][1] * S }); pieceRanges[s] = [0, 1].map(k => [cur[k], cur[k] += roads[w].pieces[k].length]); });
  const gi: GridInfo = { cols: G, rows: G, slotM: S, slots: sl.map(([c, rr], s) => ({ c, r: rr, world: r.layout[s] < 0 ? null : names[r.layout[s]], pieces: pieceRanges[s] ?? null })) };
  const rs = roadSeams(gi), seamName = (a: number, b: number) => rs.find(s => s.axis === (sl[b][0] > sl[a][0] ? 'x' : 'z') && s.at === (sl[b][0] > sl[a][0] ? sl[b][0] : sl[b][1]) * S && s.from === (sl[b][0] > sl[a][0] ? sl[a][1] : sl[a][0]) * S)?.name;
  check('seam pairs symmetric and complete; seam-roads plans the same seams', missing === 0 && wrongAxis === 0 && got.size === pairs.length && rs.length === pairs.length && pairs.every(([a, b]) => seamName(a, b) !== undefined),
    `${missing} missing, ${wrongAxis} wrong axis, ${pairs.length} pairs, ${rs.length} road seams`);
  // (d, e) roads: the plan on the stitched heights (PNG side, as seam-roads main reads it)
  const h = new Float32Array(side * side); for (let z = 0; z < side; z++) for (let x = 0; x < side; x++) h[z * side + x] = r.h[z * r.n + x];
  const kept: Lot[] = rowsAll.filter(l => l.status === 'keep').map(l => ({ name: '', x: l.x, y: 0, z: l.z, rot: l.rot, sx: l.sx, sz: l.sz }));
  const p = plan({ n: side, h, maxH: 400 }, mergeRoads(parts), kept, top, gi);
  const per = new Map<string, { road: number; walk: number }>(), bump = (s: string, k: 'road' | 'walk') => { const v = per.get(s) ?? { road: 0, walk: 0 }; v[k]++; per.set(s, v); };
  p.connectors.forEach(c => bump(c.seam, 'road'));
  for (const line of p.report) { const m = /^seam (.+?): S4 walk corridor at \d+ m: /.exec(line); if (m) bump(m[1], 'walk'); }
  const waterSeams = pairs.filter(([a, b, axis]) => r.layout[a] < 0 || r.layout[b] < 0 || landShare(worlds[r.layout[a]], axis, true) < 0.05 || landShare(worlds[r.layout[b]], axis, false) < 0.05).map(([a, b]) => seamName(a, b)!);
  if (mutate === 'roads-3' && rs.length) for (let k = 0; k < 3; k++) bump(rs[0].name, 'road');
  if (mutate === 'road-water' && waterSeams.length) bump(waterSeams[0], 'road');
  check('at most two road connectors and two walk corridors per seam', [...per.values()].every(v => v.road <= 2 && v.walk <= 2), JSON.stringify([...per]));
  // also physically: no connector's centre line crosses a water seam's segment over water (a corridor may cut the
  // corner of a sea slot where the two seam blends leave a few metres of shore; that is land, not a crossing)
  const seen: string[] = []; let onLand = 0;
  const crosses = p.connectors.filter(c => rs.filter(s => waterSeams.includes(s.name)).some(s => c.corr.pts.some((q, k) => {
    if (!k) return false; const a = c.corr.pts[k - 1], i = s.axis === 'x' ? 0 : 1, u = (q[1 - i] + a[1 - i]) / 2;
    if (!((a[i] - s.at) * (q[i] - s.at) < 0 && u >= s.from && u <= s.to)) return false;
    const hq = Math.min(h[Math.round(a[1]) * side + Math.round(a[0])], h[Math.round(q[1]) * side + Math.round(q[0])]);
    if (hq >= top + 0.5) { onLand++; return false; }
    seen.push(`${c.seam} crosses ${s.name} at ${q[0].toFixed(0)},${q[1].toFixed(0)} h ${hq.toFixed(1)} (sea ${top.toFixed(1)})`);
    return true;
  }))).length;
  check('no road or corridor across a water seam', waterSeams.every(s => !per.has(s)) && crosses === 0,
    `${waterSeams.length} water seams, ${crosses} connectors crossing one over water, ${onLand} crossings on shore${seen.length ? ': ' + seen.slice(0, 3).join('; ') : ''}`);
  // (f) ids
  const idList = rowsAll.map(l => l.id).filter(Boolean); if (mutate === 'dup-id' && idList.length > 1) idList[1] = idList[0];
  check('lot ids unique', new Set(idList).size === idList.length, `${idList.length} ids`);
  if (placed.length && r.layout.length > 1) {
    const rep = layout.slice(), w0 = layout.find(x => x >= 0)!, free = rep.findIndex(v => v !== w0);
    if (free >= 0) { rep[free] = w0; let refused = false; try { stitch(worlds, sea, rep, 16, 400, {}, grid); } catch (e) { refused = /same world twice/.test(String(e)); } check('a repeated world is refused', refused); }
  }
  return { label: `${label}, layout ${formatLayout(layout)} (${s1.mode.split(' ')[0]}), connectors ${p.connectors.length}`, checks, water: waterSeams.length > 0, ms: Date.now() - t0 };
}

// The 2 x 2 output again from the worlds the report names, compared with the files on disk.
function regress(dir: string, worldsDir: string): Check[] {
  const rep = readFileSync(join(dir, 'report.txt'), 'utf8'), checks: Check[] = [];
  const names = [...rep.matchAll(/^ {2}(.+): sea [\d.]+ m, shift/gm)].map(m => m[1]);
  const slotNames = /^layout (.+)$/m.exec(rep)![1].split(' | ').map(s => s.replace(/^\(\d+,\d+\) /, ''));
  const num = (re: RegExp) => +re.exec(rep)![1];
  const file = (n: string) => ['.world', '.Sims3Pack', '.sims3pack'].map(e => join(worldsDir, n + e)).find(existsSync);
  const worlds = names.map(n => { const f = file(n); if (!f) throw new Error(`${n}: not in ${worldsDir}`); return loadWorld(f); });
  const layout = slotNames.map(n => names.indexOf(n));
  const r = stitch(worlds, worlds.map(w => w.sea), layout, num(/seam band (\d+) m/), num(/max height (\d+) m/), { slope: num(/capped at ([\d.]+) m per m/), smooth: num(/along the seam \+-(\d+) m/) });
  const same = (name: string, data: Buffer | string) => { const f = join(dir, name); return existsSync(f) && readFileSync(f).equals(Buffer.isBuffer(data) ? data : Buffer.from(data)); };
  const rows = parseRows(r.lotsCsv);
  check2(checks, 'heightmap PNG byte for byte', same(`stitched-${r.side}.png`, r.png));
  check2(checks, 'lots.csv byte for byte', same('lots.csv', r.lotsCsv), `${rows.length} rows, keep ${r.counts.keep}`);
  check2(checks, 'report.txt byte for byte', same('report.txt', r.report.join('\n') + '\n'));
  const c = carry(worlds, r.layout, seaShifts(worlds.map(w => w.sea)), r.keep, r.grid);
  let equal = 0, differ: string[] = [];
  for (const [name, data] of Object.entries(c.files)) { if (name === 'grid.json') continue; if (same(name, data)) equal++; else differ.push(name); }
  check2(checks, 'carry files byte for byte (grid.json is new)', differ.length === 0, `${equal} equal, ${differ.length} differ${differ.length ? ': ' + differ.slice(0, 5).join(', ') : ''}`);
  check2(checks, 'carry-report.txt byte for byte', same('carry-report.txt', c.report.join('\n') + '\n'));
  check2(checks, 'census 491 rows, 489 kept', rows.length === 491 && r.counts.keep === 489, `${rows.length} rows, ${r.counts.keep} kept`);
  return checks;
}
const check2 = (a: Check[], name: string, ok: boolean, detail = '') => a.push({ name, ok, detail });

function main() {
  const { values: o } = parseArgs({ options: { count: { type: 'string', default: '40' }, seed: { type: 'string', default: '1' }, mutants: { type: 'boolean' },
    regress: { type: 'string' }, worlds: { type: 'string' }, verbose: { type: 'boolean' } } });
  const seed = +o.seed!;
  if (o.regress) {
    const cs = regress(o.regress, o.worlds ?? join(o.regress, '..', '..', 'worlds'));
    cs.forEach(c => console.log(`${c.ok ? 'PASS' : 'FAIL'} ${c.name}${c.detail ? ` (${c.detail})` : ''}`));
    const bad = cs.filter(c => !c.ok).length; console.log(`stitch-grid regress ${o.regress}: ${bad ? 'FAIL' : 'PASS'} ${cs.length - bad} of ${cs.length}`); if (bad) process.exitCode = 1; return;
  }
  // the 8 x 8 bound of real 2048 m worlds (no data needed)
  const big = boundLine(8 * 2048, { cols: 8, rows: 8 }, 2048, engineBound('')), w8 = boundLine(4 * 2048, { cols: 4, rows: 4 }, 2048, engineBound('[World8192]\nRouting=1\nPaintIndex=1\nPhysicsRoot=1\n'));
  if (big.ok || !/EXCEEDS/.test(big.line) || !w8.ok) { console.log(`FAIL size bound lines: ${big.line} / ${w8.line}`); process.exitCode = 1; return; }
  if (o.mutants) {
    let caught = 0;
    for (const m of MUTANTS) {
      let hit = '';
      for (let s = seed; s < seed + 40 && !hit; s++) {
        const base = runCase(s);
        if (base.checks.some(c => !c.ok)) continue; // a clean case first
        if (m === 'road-water' && !base.water) continue;
        const r = runCase(s, m), failed = r.checks.filter(c => !c.ok);
        if (failed.length) hit = `seed ${s}: ${failed.map(c => c.name).join('; ')}`;
      }
      console.log(`${hit ? 'CAUGHT' : 'MISSED'} ${m}${hit ? ': ' + hit : ''}`); if (hit) caught++;
    }
    console.log(`stitch-grid mutants: ${caught} of ${MUTANTS.length} caught`); if (caught !== MUTANTS.length) process.exitCode = 1; return;
  }
  let n = 0, bad = 0; const t0 = Date.now(), shapes = new Set<string>();
  for (let s = seed; s < seed + +o.count!; s++) {
    const r = runCase(s), failed = r.checks.filter(c => !c.ok);
    n += r.checks.length; bad += failed.length; shapes.add(r.label.split(':')[1].split(',')[0].trim());
    if (failed.length || o.verbose) console.log(`${failed.length ? 'FAIL' : 'ok  '} ${r.label} (${r.ms} ms)${failed.map(c => `\n  FAIL ${c.name}: ${c.detail}`).join('')}`);
  }
  console.log(`stitch-grid test: ${bad ? 'FAIL' : 'PASS'} ${n - bad} of ${n} checks in ${+o.count!} cases (seeds ${seed}..${seed + +o.count! - 1}; grids ${[...shapes].join(', ')}) in ${((Date.now() - t0) / 1000).toFixed(1)} s`);
  if (bad) process.exitCode = 1;
}
if (import.meta.main) main();
