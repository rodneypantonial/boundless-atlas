// Writes native/atlas/sites-ea169.h from native/atlas/sites-ea169.json (docs/034 §6, docs/059): {steam, ea, how, feature
// mask} sorted by the Steam address. Addresses only, no EA bytes.
//   node tools/ea169-sites.ts            write the header
//   node tools/ea169-sites.ts --check    fail when the header is not what the json gives
//   node tools/ea169-sites.ts --self-check
import { readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const jsonPath = join(root, 'native/atlas/sites-ea169.json');
const hPath = join(root, 'native/atlas/sites-ea169.h');
const opPath = join(root, 'native/atlas/sites-ea169-operands.json');
// the map's rows plus the operand rows (docs/059 §3); a Steam address in both is refused
const load = () => { const j = JSON.parse(readFileSync(jsonPath, 'utf8')); const o = JSON.parse(readFileSync(opPath, 'utf8')); const seen = new Set(j.sites.map((r: Row) => parseInt(r.steam, 16))); for (const r of o.sites) { if (seen.has(parseInt(r.steam, 16))) throw new Error('operand row ' + r.steam + ' is a site already'); } return { generated: j.generated, sites: [...j.sites, ...o.sites] }; };

// Bit per json feature tag; native/atlas/atlas_sites.h kAtlasTag* has the same numbers.
export const TAGS = ['p1', 'rebase', 'w8192', 'stream-height', 'stream-terrain', 'born', 'physics', 'core', 'houseboat', 'rings',
  'longroute', 'rebase-sea', 'stream-paint', 'loaderA', 'oop'];

const lf = (t: string) => t.split('\r\n').join('\n');
type Row = { steam: string; ea169: string; how: number; feature: string; label: string };

export function render(j: { generated: string; sites: Row[] }): string {
  const rows = [...j.sites].sort((a, b) => parseInt(a.steam, 16) - parseInt(b.steam, 16));
  const hex = (v: string) => '0x' + parseInt(v, 16).toString(16).toUpperCase().padStart(8, '0');
  const lines = rows.map((r) => {
    let mask = 0;
    for (const t of r.feature.split('+')) { const i = TAGS.indexOf(t); if (i < 0) throw new Error(`unknown feature tag ${t} at ${r.steam}`); mask |= 1 << i; }
    const label = r.label.replace(/\*\//g, '* /').replace(/[\r\n]/g, ' ');
    return `    {${hex(r.steam)}, ${r.how ? hex(r.ea169) : '0x00000000'}, ${r.how}, 0x${mask.toString(16).toUpperCase().padStart(4, '0')}},  // ${r.feature}: ${label}`;
  });
  return [
    `// Generated ${j.generated} from native/atlas/sites-ea169.json by tools/ea169-sites.ts (docs/034 §6, docs/059): Atlas TS3W.exe`,
    '// sites, Steam 1.67 -> EA app 1.69.47. Addresses only, no EA bytes. how: 0 unmatched (feature must stand down),',
    '// 1 verified (unique masked byte match + caller / call-target / vtable check agree), 2 verified by xref only (bytes not',
    '// unique; unique callers or vtable slots name it), 4 inferred (unique byte match, no xref check, or one caller only).',
    "// Only how 1-2 may be used without a shape check on the EA image; 4 needs the feature's shape check to pass on EA first.",
    '// mask: bit per json feature tag (atlas_sites.h kAtlasTag*). Read by sites.cpp only (AtlasAddr, the gates).',
    '#pragma once',
    '#define ATLAS_EA169_PE 0x6707155C',
    '#define ATLAS_EA169_SIZE 0x00EB5000   // EA testers also run 0x00EB7000 (grown .ooa stub, same code)',
    'struct AtlasSitePair { unsigned long steam, ea; unsigned char how; unsigned short mask; };',
    'static const AtlasSitePair kAtlasEa169[] = {',
    ...lines,
    '};',
    `static const int kAtlasEa169Count = ${rows.length};`,
    '',
  ].join('\n');
}

function selfCheck(): void {
  let n = 0, bad = 0;
  const ck = (ok: boolean, what: string) => { n++; if (!ok) { bad++; console.log(`FAIL ${what}`); } };
  const j = { generated: 'x', sites: [
    { steam: '0x00500000', ea169: '0x00501000', how: 1, feature: 'rebase', label: 'b' },
    { steam: '0x00400010', ea169: '0x00400020', how: 4, feature: 'p1+rings', label: 'a */ x' },
    { steam: '0x00600000', ea169: 'null', how: 0, feature: 'core', label: 'c' },
  ] };
  const h = render(j as never);
  ck(h.indexOf('0x00400010') < h.indexOf('0x00500000'), 'rows sorted by the Steam address');
  ck(h.includes('{0x00400010, 0x00400020, 4, 0x0201}'), 'mask p1 | rings');
  ck(h.includes('{0x00600000, 0x00000000, 0, 0x0080}'), 'unmatched row has ea 0');
  ck(!h.includes('a */ x'), 'comment terminator in a label is broken up');
  ck(h.includes('kAtlasEa169Count = 3;'), 'count');
  let threw = false; try { render({ generated: 'x', sites: [{ steam: '0x1', ea169: '0x1', how: 1, feature: 'nope', label: '' }] }); } catch { threw = true; }
  ck(threw, 'unknown tag refused');
  const real = load();
  const seen = new Set<number>();
  for (const r of real.sites) { const s = parseInt(r.steam, 16); ck(!seen.has(s), `unique ${r.steam}`); seen.add(s); }
  ck(lf(readFileSync(hPath, 'utf8')) === render(real), 'sites-ea169.h is what the json gives');
  console.log(`ea169-sites self-check: ${bad ? 'FAIL' : 'PASS'} (${n} checks, ${bad} failed)`);
  process.exit(bad ? 1 : 0);
}

const arg = process.argv[2];
if (arg === '--self-check') selfCheck();
else {
  const out = render(load());
  if (arg === '--check') { const ok = lf(readFileSync(hPath, 'utf8')) === out; console.log(ok ? 'sites-ea169.h up to date' : 'sites-ea169.h differs from the json: run node tools/ea169-sites.ts'); process.exit(ok ? 0 : 1); }
  writeFileSync(hPath, out);
  console.log(`wrote ${hPath}`);
}
