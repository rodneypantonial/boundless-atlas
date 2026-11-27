// Source scan: every read of EA's world list WM+0x9C in native/ must go to the shared tree walk (worldlots.h
// AtlasCollectLots, or pagedlots.cpp FindLotIn on top of it) within a few lines. A top-level-only walk of that list finds
// no lot on Sunset Valley (its lots sit under layer nodes, 2026-11-27): P1 "pageable 0", lotseam "world lot not listed".
//   node tools/world-list-scan.ts               scan native/, exit 1 on a walk that skips the tree helper
//   node tools/world-list-scan.ts --self-check  the rule on real matching and non-matching lines
import { readdirSync, readFileSync, statSync } from 'node:fs';
import { join, relative } from 'node:path';

export const WM_READ = /\bRD\(\s*(?:wm2?|World\(\))\s*\+\s*0x9C\s*\)/;
export const TREE_CALL = /\b(?:AtlasCollectLots|FindLotIn)\s*\(/;
const WINDOW = 6;

export function badLines(text: string): number[] {
  const lines = text.split(/\r?\n/), bad: number[] = [];
  lines.forEach((l, i) => {
    if (WM_READ.test(l) && !lines.slice(i, i + WINDOW + 1).some((x) => TREE_CALL.test(x))) bad.push(i + 1);
  });
  return bad;
}

function walk(dir: string, out: string[]) {
  for (const n of readdirSync(dir)) {
    const p = join(dir, n);
    if (statSync(p).isDirectory()) { if (n !== 'out') walk(p, out); }
    else if (/\.(cpp|inl|h)$/.test(n) && n !== 'worldlots.h') out.push(p);
  }
}

function selfCheck(): number {
  let n = 0, bad = 0;
  const chk = (ok: boolean, what: string) => { n++; if (!ok) { bad++; console.log(`FAIL ${what}`); } };
  chk(WM_READ.test('  DWORD b = RD(wm + 0x9C), e = RD(wm + 0xA0); *other = 0;'), 'match: rebase EnumLots read');
  chk(WM_READ.test('  return FindLotIn(RD(wm + 0x9C), RD(wm + 0xA0), id);'), 'match: pagedlots FindLot read');
  chk(!WM_READ.test('    const DWORD nb = RD(p + 0x98), ne = RD(p + 0x9C);'), 'no match: rebase-gaps path node read');
  chk(!WM_READ.test('  *(DWORD*)(wm + 0x9C) = A(lotVec); *(DWORD*)(wm + 0xA0) = A(lotVec) + 12;'), 'no match: self-check write');
  const oldWalk = 'static DWORD FindLot(u64 id) {\n  DWORD b = RD(wm + 0x9C), e = RD(wm + 0xA0);\n  for (DWORD p = b; p < e; p += 4) {\n    DWORD lot = RD(p);\n    if (RD(lot) == kLotVtable) return lot;\n  }\n  return 0;\n}';
  chk(badLines(oldWalk).length === 1, 'old top-level-only walk flagged');
  const newWalk = '  DWORD b = RD(wm + 0x9C), e = RD(wm + 0xA0); *other = 0;\n  if (!b) return 0;\n  static DWORD lots[kAtlasMaxLots];\n  const int n = AtlasCollectLots(b, e, lotVt, lots, kAtlasMaxLots, NULL, other);';
  chk(badLines(newWalk).length === 0, 'walk through AtlasCollectLots passes');
  console.log(`world-list-scan self-check: ${bad ? 'FAIL' : 'PASS'} (${n} checks, ${bad} failed)`);
  return bad ? 1 : 0;
}

function main(): number {
  if (process.argv[2] === '--self-check') return selfCheck();
  const root = join(import.meta.dirname, '..'), files: string[] = [];
  walk(join(root, 'native'), files);
  let hits = 0, reads = 0;
  for (const f of files) {
    const t = readFileSync(f, 'utf8');
    reads += t.split(/\r?\n/).filter((l) => WM_READ.test(l)).length;
    for (const ln of badLines(t)) { hits++; console.log(`${relative(root, f)}:${ln}: WM+0x9C walked without the tree helper (worldlots.h)`); }
  }
  console.log(`world-list-scan: ${hits ? 'FAIL' : 'PASS'} (${files.length} files, ${reads} world list reads, ${hits} without the tree walk)`);
  return hits ? 1 : 0;
}
process.exit(main());
