// Live comparison of R-9 (docs/022 §8.8.16): the entered strip a one-way slide builds must equal the same cells of the
// world loaded at the shifted origin, structure by structure. Both atlas.log files carry one line per structure:
//   atlas:rebase R-9 hash <who> <structure> cells <n>: <8 hex>
// <who> is "strip" (window world, the slide's strip build or its dry run from the strip pack) or "ref" (the reference
// world, 'rebase striphash'); positions are in the window frame on both sides, keys in the set's global frame.
//   node tools/strip-compare.ts <window atlas.log> <reference atlas.log> [--json]   exit 1 on any difference or gap
//   node tools/strip-compare.ts --self-check
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

export const LINE = /^atlas:rebase R-9 hash (strip|ref) ([a-z][a-z0-9-]*) cells (\d+): ([0-9A-F]{8})$/;
export const STRUCTURES = ['cells', 'descriptors', 'shapes', 'keys', 'paint', 'type-map', 'blend', 'roads', 'ponds'];
// roads and ponds (F22): their count may be 0 (a strip with no road or pond); the terrain structures must hash cells
export const MAY_BE_EMPTY = new Set(['roads', 'ponds']);
type Row = { cells: number; hash: string };

export function rows(text: string, who: 'strip' | 'ref'): Map<string, Row> {
  const m = new Map<string, Row>();
  for (const l of text.split(/\r?\n/)) { const x = l.match(LINE); if (x && x[1] === who) m.set(x[2], { cells: Number(x[3]), hash: x[4] }); }   // the last run wins
  return m;
}
export function compare(win: string, ref: string) {
  const a = rows(win, 'strip'), b = rows(ref, 'ref'), out: { structure: string; result: 'equal' | 'DIFFER' | 'missing'; strip?: Row; ref?: Row }[] = [];
  for (const s of STRUCTURES) {
    const x = a.get(s), y = b.get(s);
    out.push({ structure: s, result: !x || !y ? 'missing' : x.cells === y.cells && x.hash === y.hash ? 'equal' : 'DIFFER', strip: x, ref: y });
  }
  return { ok: out.every(r => r.result === 'equal') && out.every(r => MAY_BE_EMPTY.has(r.structure) || r.strip!.cells > 0), rows: out };
}

function selfCheck() {
  const L = (who: string, s: string, n: number, h: string) => `atlas:rebase R-9 hash ${who} ${s} cells ${n}: ${h}`;
  for (const [l, hit] of [[L('strip', 'type-map', 8, '0A1B2C3D'), true], [L('ref', 'cells', 8, '0a1b2c3d'), false], [L('strip', 'cells', 8, '0A1B2C3'), false], ['x ' + L('ref', 'cells', 8, '0A1B2C3D'), false]] as const)
    assert.equal(LINE.test(l), hit, l);
  const all = (who: string, f = (s: string) => '0000000' + (STRUCTURES.indexOf(s) + 1)) => STRUCTURES.map(s => L(who, s, 8, f(s))).join('\n');
  assert.equal(compare(all('strip'), all('ref')).ok, true, 'same hashes pass');
  assert.equal(compare(all('strip'), all('ref', s => (s === 'blend' ? 'FFFFFFFF' : '0000000' + (STRUCTURES.indexOf(s) + 1)))).rows.find(r => r.structure === 'blend')!.result, 'DIFFER');
  assert.equal(compare(all('strip'), all('ref').split('\n').slice(1).join('\n')).ok, false, 'a missing structure fails');
  assert.equal(compare(all('strip') + '\n' + L('strip', 'cells', 8, 'FFFFFFFF'), all('ref')).ok, false, 'the last run of a structure counts');
  assert.equal(compare(all('strip').replace(/cells 8/g, 'cells 0'), all('ref').replace(/cells 8/g, 'cells 0')).ok, false, 'zero cells is not a comparison');
  const noRoads = (t: string) => t.replace(/(roads|ponds) cells 8/g, '$1 cells 0');
  assert.equal(compare(noRoads(all('strip')), noRoads(all('ref'))).ok, true, 'a strip with no roads or ponds compares');
  assert.equal(compare(all('strip'), all('ref', s => (s === 'roads' ? 'FFFFFFFF' : '0000000' + (STRUCTURES.indexOf(s) + 1)))).ok, false, 'a road that differs fails');
  console.log('strip-compare self-check OK');
}

if (import.meta.main) {
  const a = process.argv.slice(2);
  if (a.includes('--self-check')) selfCheck();
  else {
    if (a.length < 2) throw new Error('usage: <window atlas.log> <reference atlas.log> [--json] | --self-check');
    const r = compare(readFileSync(a[0], 'utf8'), readFileSync(a[1], 'utf8'));
    if (a.includes('--json')) console.log(JSON.stringify(r, null, 1));
    else for (const x of r.rows) console.log(`${x.structure}: ${x.result}${x.strip ? ` strip ${x.strip.cells} ${x.strip.hash}` : ''}${x.ref ? ` ref ${x.ref.cells} ${x.ref.hash}` : ''}`);
    console.log(r.ok ? 'RESULT equal: the strip build equals the world loaded at the shifted origin' : 'RESULT DIFFER');
    if (!r.ok) process.exitCode = 1;
  }
}
