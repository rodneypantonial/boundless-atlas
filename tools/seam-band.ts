// Seam-band merge rule for region routing graphs (docs/046 §4.7, G-505; the rule LR-9's cut module and docs/047 CW-4 use).
// EA's routing builder is not local: every waypoint of the world goes into one Delaunay triangulation (0x8135F0 ->
// 0x8394F0 / 0x8395D0, edge callback 0x812FD0), whose site jitter depends on the absolute chunk index and the waypoint
// index, so a region built alone and the same region inside a larger CAW window can differ anywhere a triangle's
// circumcircle reaches across the seam, and at exact ties anywhere [verified code, extent inferred]. No fixed band
// width is safe. The rule therefore takes the band from the window build and the rest from the region's own build,
// and accepts a cut only where both builds agree on a full ring: every chunk on either side of the cut that a
// reference can reach across it (references span at most 2 chunks: EA splits edges of 64 m or more, 0x811EC0) must
// be equal record for record (count, order, flags, position bytes, relative references, edge bytes). Then every
// reference that crosses the cut lands on the same waypoint it had in its own build. The smallest such band wins.
//
// Window rule: square only. EA's encoder 0x810720 takes a chunk's z from c div h and the reference dz from
// t div h - c div h (s3 docs/99 §1.2, re-read 2026-11-27), so a non-square world (a 4096 x 2048 pair) gets wrong
// position bytes and references. Use the 4096 m seam window of docs/047 §3.3 (w = h = 128).
//
// Usage: node tools/seam-band.ts choose <region>.world <window>.world --offset ox,oz --sides E[,N,...] [--kmin 3] [--kmax 16]
//          ox, oz: where the region's chunk (0, 0) sits in the window, in chunks; sides: the region edges whose seam the
//          window covers (a corner window: two sides). Prints the band width k (chunks from the seam) or "none", and
//          the ring mismatch count per k tried.
//        node tools/seam-band.ts --self-check
// Read-only: it never writes a package. The sims3-modernization checkout (tools/rtdata-decode.ts) is found through
// S3M_ROOT, default ../sims-3-modernization next to this repo.
import assert from 'node:assert/strict';
import { join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const rt = await import(pathToFileURL(join(S3M, 'tools', 'rtdata-decode.ts')).href);

type Graph = { w: number; h: number; chunks: unknown[][] };
type Side = 'E' | 'W' | 'N' | 'S';
const REACH = 2; // chunks a reference can span (edges < 64 m, 32 m chunks)

// distance in chunks from the region's own edge on that side (x grows east, z grows north)
const dist = (s: Side, g: Graph, cx: number, cz: number) => (s === 'E' ? g.w - 1 - cx : s === 'W' ? cx : s === 'N' ? g.h - 1 - cz : cz);

export function check(region: Graph, win: Graph) {
  if (region.w !== region.h || win.w !== win.h) throw new Error(`square graphs only (region ${region.w}x${region.h}, window ${win.w}x${win.h}): EA's encoder 0x810720 is wrong for w != h`);
}

// Ring mismatches for band width k: chunks within REACH (both axes) of a chunk on the other side of the cut.
export function ringMismatches(region: Graph, win: Graph, ox: number, oz: number, sides: Side[], k: number): number {
  check(region, win);
  const inBand = (cx: number, cz: number) => sides.some(s => dist(s, region, cx, cz) < k);
  const key = (ch: unknown[]) => JSON.stringify(ch);
  let bad = 0;
  for (let cz = 0; cz < region.h; cz++) for (let cx = 0; cx < region.w; cx++) {
    const b = inBand(cx, cz);
    let edge = false;
    for (let dz = -REACH; dz <= REACH && !edge; dz++) for (let dx = -REACH; dx <= REACH && !edge; dx++) {
      const x = cx + dx, z = cz + dz;
      if (x >= 0 && z >= 0 && x < region.w && z < region.h && inBand(x, z) !== b) edge = true;
    }
    if (!edge) continue;
    const wx = cx + ox, wz = cz + oz;
    if (wx < 0 || wz < 0 || wx >= win.w || wz >= win.h) { bad++; continue; } // ring outside the window: cannot be checked
    if (key(region.chunks[cz * region.w + cx]) !== key(win.chunks[wz * win.w + wx])) bad++;
  }
  return bad;
}

export function chooseBand(region: Graph, win: Graph, ox: number, oz: number, sides: Side[], kMin = 3, kMax = 16) {
  const tried: [number, number][] = [];
  for (let k = kMin; k <= kMax; k++) {
    const m = ringMismatches(region, win, ox, oz, sides, k);
    tried.push([k, m]);
    if (m === 0) return { k, tried };
  }
  return { k: -1, tried };
}

// The region's chunks with the band (chunks closer than k to a listed seam) taken from the window; references are
// relative, so records copy as they are. References from the band across the seam stay: they are the seam links.
export function mergeBand(region: Graph, win: Graph, ox: number, oz: number, sides: Side[], k: number): unknown[][] {
  check(region, win);
  return region.chunks.map((ch, c) => {
    const cx = c % region.w, cz = Math.floor(c / region.w);
    return sides.some(s => dist(s, region, cx, cz) < k) ? win.chunks[(cz + oz) * win.w + cx + ox] : ch;
  });
}

function selfCheck() {
  let n = 0;
  const wp = (seed: number) => ({ edges: 1, flags: 0x50, type: 0x10, blocked: false, edgeBytes: true, surface: 1, bx: seed & 0xff, bz: (seed >> 8) & 0xff, refs: [seed & 0x3ff], edgeByte: [7] });
  const graph = (w: number, salt = 0): Graph => ({ w, h: w, chunks: Array.from({ length: w * w }, (_, c) => [wp(c * 7 + salt)]) });
  // region 16 x 16 inside a 32 x 32 window at (0, 8); the window agrees outside a seam strip on the east side
  const region = graph(16), win = graph(32, 99);
  for (let cz = 0; cz < 16; cz++) for (let cx = 0; cx < 16; cx++) win.chunks[(cz + 8) * 32 + cx] = region.chunks[cz * 16 + cx];
  const alter = (d: number) => { for (let cz = 0; cz < 16; cz++) win.chunks[(cz + 8) * 32 + 15 - d] = [wp(5000 + d * 100 + cz)]; };
  alter(0); alter(1);
  let r = chooseBand(region, win, 0, 8, ['E']);
  assert.equal(r.k, 4); n++;                                   // ring of k = 3 is d 1..4 (d 1 differs); k = 4: d 2..5 clean
  assert.deepEqual(r.tried[0], [3, 16 * 1]); n++;              // one full column of mismatches at k = 3
  alter(6);
  assert.equal(chooseBand(region, win, 0, 8, ['E']).k, 4); n++; // d 6 differs but lies past the ring of k = 4: region data there
  alter(5);
  r = chooseBand(region, win, 0, 8, ['E']);
  assert.equal(r.k, 9); n++;                                   // d 5 and 6 differ too: the first clean ring is d 7..10
  const merged = mergeBand(region, win, 0, 8, ['E'], r.k);
  assert.equal(merged[3 * 16 + 15], win.chunks[11 * 32 + 15]); n++;  // band chunk from the window
  assert.equal(merged[3 * 16 + 0], region.chunks[3 * 16 + 0]); n++;   // far chunk from the region
  // a single chunk differing deep inside does not matter when the ring is clean
  win.chunks[(4 + 8) * 32 + 2] = [wp(77777)];
  assert.equal(chooseBand(region, win, 0, 8, ['E']).k, 9); n++;
  // nothing agrees: no band
  const other = graph(32, 12345);
  assert.equal(chooseBand(region, other, 0, 8, ['E'], 3, 6).k, -1); n++;
  // ring outside the window counts as a mismatch (region placed half outside)
  const inside = graph(64); for (let cz = 0; cz < 16; cz++) for (let cx = 0; cx < 16; cx++) inside.chunks[(cz + 8) * 64 + cx + 48] = region.chunks[cz * 16 + cx];
  assert.equal(ringMismatches(region, inside, 48, 8, ['E'], 3), 0); n++;
  assert.equal(ringMismatches(region, inside, 50, 8, ['E'], 3), 16 * 4); n++;  // ring wx 61..64: three shifted columns differ, one is outside
  // corner: two sides, band = union of both strips
  const win2 = graph(32, 1);
  for (let cz = 0; cz < 16; cz++) for (let cx = 0; cx < 16; cx++) win2.chunks[cz * 32 + cx] = region.chunks[cz * 16 + cx];
  for (let i = 0; i < 16; i++) { win2.chunks[15 * 32 + i] = [wp(9000 + i)]; win2.chunks[i * 32 + 15] = [wp(9100 + i)]; }
  assert.equal(chooseBand(region, win2, 0, 0, ['E', 'N']).k, 3); n++;
  // non-square refused
  assert.throws(() => ringMismatches(region, { w: 32, h: 16, chunks: [] }, 0, 0, ['E'], 3), /square graphs only/); n++;
  // decoder round trip: a real rtdata image parses into the same chunk keys
  const d = rt.parse(Buffer.concat([Buffer.from(new Uint32Array([2, 1, 1, 0]).buffer), Buffer.from([1, 0, 4, 0, 1, 0x50, 9, 3, 4, 0, 0, 7])]));
  assert.equal(d.chunks[0][0].bx, 3); n++;
  console.log(`seam-band self-check: PASS (${n} checks)`);
}

// CLI only when run directly: tools/lr-cut.ts imports chooseBand from here.
const [cmd, ...a] = process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url) ? process.argv.slice(2) : ['--imported'];
if (cmd === '--imported') { /* imported as a module */ }
else if (cmd === '--self-check') selfCheck();
else if (cmd === 'choose') {
  const opt = (k: string, d?: string) => { const i = a.indexOf(k); return i >= 0 ? a[i + 1] : d; };
  const [ox, oz] = (opt('--offset') ?? '').split(',').map(Number);
  const sides = (opt('--sides') ?? '').split(',').filter(Boolean) as Side[];
  if (a.length < 2 || !Number.isInteger(ox) || !Number.isInteger(oz) || !sides.length || sides.some(s => !'EWNS'.includes(s)))
    throw new Error('usage: choose <region>.world <window>.world --offset ox,oz --sides E[,N] [--kmin 3] [--kmax 16]');
  const region = rt.parse(rt.loadFromPackage(a[0])), win = rt.parse(rt.loadFromPackage(a[1]));
  const r = chooseBand(region, win, ox, oz, sides, Number(opt('--kmin', '3')), Number(opt('--kmax', '16')));
  for (const [k, m] of r.tried) console.log(`k ${k}: ring mismatches ${m}`);
  console.log(r.k > 0 ? `band ${r.k} chunks` : 'band none (widen --kmax or use a larger window)');
} else throw new Error('usage: choose ... | --self-check (see the file header)');
