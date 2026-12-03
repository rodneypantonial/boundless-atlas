// Edition port checks (docs/059), offline, no game:
//   node tools/ea169-port-check.ts [--base <git ref>]   Steam values unchanged against the pre-port tree (default e9282c0)
//   node tools/ea169-port-check.ts --self-check          the scanner on synthetic text + regex cases of the new log lines
// Steam proof: every game address literal (0x400000..0x125A000) of the pre-port code is still in the code at least as
// often, and the code has no address literal that is neither in the old code nor a table row; so every Steam constant
// kept its value and only gained an ATLAS_A(...) around it (identity on Steam). Lists live-code literals with no
// ATLAS_A / gate / shape-table form around them for review (exit 0; review list only).
import { execFileSync } from 'node:child_process';
import { readFileSync, readdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const dir = 'native/atlas';
const skip = new Set(['sites-ea169.h', 'sites.cpp', 'atlas_sites.h']);

// comments and string / char literals blanked, line structure kept
export function strip(src: string): string {
  return src.replace(/\/\/[^\n]*|\/\*[\s\S]*?\*\/|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'/g, (m) => m.replace(/[^\n]/g, ' '));
}
const LIT = /\b0x0*([0-9A-Fa-f]{6,7})\b/g;
export function addrs(code: string): number[] {
  const out: number[] = [];
  for (const m of code.matchAll(LIT)) { const v = parseInt(m[1], 16); if (v >= 0x400000 && v < 0x125A000 && v !== 0xE5A000 && v !== 0xEB5000 && v !== 0xEB7000) out.push(v); }  // image sizes (Steam, EA), not addresses
  return out;
}
const count = (vs: number[]) => { const m = new Map<number, number>(); for (const v of vs) m.set(v, (m.get(v) ?? 0) + 1); return m; };
// a literal on a line that maps it or is a Steam shape / site table row or a gate call
const SAFE = /ATLAS_A\(|AtlasGate(Shape|Site)\(|AtlasShape(Cmp|Live)\(|^\s*\{\s*0x|#define\s+\w+\s+ATLAS_A/;

export function compare(base: Map<string, string>, now: Map<string, string>, table: Set<number>) {
  const b = count([...base.values()].flatMap((s) => addrs(strip(s)))), n = count([...now.values()].flatMap((s) => addrs(strip(s))));
  const lost: string[] = [], added: string[] = [];
  for (const [v, c] of b) if ((n.get(v) ?? 0) < c) lost.push(`0x${v.toString(16).toUpperCase()} ${c} -> ${n.get(v) ?? 0}`);
  for (const v of n.keys()) if (!b.has(v) && !table.has(v)) added.push(`0x${v.toString(16).toUpperCase()}`);
  return { lost, added };
}
export function unwrapped(name: string, src: string): string[] {
  const out: string[] = [];
  strip(src).split('\n').forEach((l, i) => { if (addrs(l).length && !SAFE.test(l)) out.push(`${name}:${i + 1}: ${l.trim().slice(0, 140)}`); });
  return out;
}

// New log lines (docs/059 §5) and their cases: [regex, lines that match, lines that must not]
export const LINES: [RegExp, string[], string[]][] = [
  [/^atlas: edition (Steam 1\.67|EA 1\.69), sites (\d+)\/(\d+) matched$/, ['atlas: edition Steam 1.67, sites 438/438 matched', 'atlas: edition EA 1.69, sites 438/438 matched'],
    ['atlas: edition EA 1.69, sites 438 matched', 'atlas: edition Steam 1.68, sites 1/1 matched']],
  [/^atlas: edition unknown \(link stamp 0x[0-9A-F]{8}, image size 0x[0-9A-F]{8}\), every feature stands down$/,
    ['atlas: edition unknown (link stamp 0xB91766EA, image size 0x00012000), every feature stands down'], ['atlas: edition unknown, every feature stands down']],
  [/^atlas: (.+) on EA 1\.69: sites (\d+)\/(\d+), shapes (\d+)\/(\d+) matched$/, ['atlas: rebase on EA 1.69: sites 276/276, shapes 92/92 matched', 'atlas: scene box on EA 1.69: sites 1/1, shapes 3/3 matched'],
    ['atlas: rebase stands down on EA 1.69: shape 0x00594300 (GameClock_SetPauseFlags) differs']],
  [/^atlas: (.+?) stands down on EA 1\.69: (shape|site) 0x[0-9A-F]{8} .+$/,
    ['atlas: rebase stands down on EA 1.69: shape 0x00594300 (GameClock_SetPauseFlags) differs', 'atlas: test stands down on EA 1.69: site 0x00401234 (nowhere) has no EA 1.69 address',
      'atlas: rebase stands down on EA 1.69: site 0x00ABD3DA (remote call result byte) is inferred and no passing shape covers it', 'atlas: rings stands down on EA 1.69: site 0x00742A50 has no EA 1.69 address'],
    ['atlas: rebase on EA 1.69: sites 276/276, shapes 92/92 matched']],
  [/^atlas:icalls (\S+) SKIP internal calls stood down on EA 1\.69: (\d+) internal calls not registered$/, ['atlas:icalls rebase SKIP internal calls stood down on EA 1.69: 11 internal calls not registered'], ['atlas:icalls rebase: 11 registered']],
  [/^scene box: SKIP movss shape differs on EA 1\.69$/, ['scene box: SKIP movss shape differs on EA 1.69'], ['scene box: off (SceneQuadTreeM=0)']],
  [/^ea169 offline check: (\d+)\/(\d+) gates pass, inferred sites covered (\d+)\/(\d+)$/, ['ea169 offline check: 25/25 gates pass, inferred sites covered 9/9'], ['ea169 offline check: PASS (40 checks, 0 failed)']],
  [/^ea169 offline check: (PASS|FAIL) \((\d+) checks, (\d+) failed\)$/, ['ea169 offline check: PASS (40 checks, 0 failed)'], ['ea169 offline check: SKIP no EA 1.69 image']],
  [/^ea169 offline check: SKIP no EA 1\.69 image/, ['ea169 offline check: SKIP no EA 1.69 image (game-copy\\ea\\TS3-1.69.47.exe; pass a path)'], ['ea169 offline check: PASS (1 checks, 0 failed)']],
  [/^sites self-check: (PASS|FAIL) \((\d+) checks, (\d+) failed\)$/, ['sites self-check: PASS (27 checks, 0 failed)'], ['sites self-check: FAIL EA: x']],
];

function selfCheck(): void {
  let n = 0, bad = 0;
  const ck = (ok: boolean, what: string) => { n++; if (!ok) { bad++; console.log(`FAIL ${what}`); } };
  ck(addrs(strip('a = 0x00594300; // 0x00FEFBCC\n s = "0x011CDD48"; b = 0x52DEC247; c = 0x3F800000; d = 0x1000;')).join() === String(0x594300), 'only code literals in the image range');
  ck(strip('x /* 0x00594300 \n */ y').split('\n').length === 2, 'line structure kept');
  const base = new Map([['f.cpp', 'static const DWORD k = 0x00594300; f(0x00594330);']]);
  ck(compare(base, new Map([['f.cpp', '#define k ATLAS_A(0x00594300)\n f(ATLAS_A(0x00594330)); g(0x00594330);']]), new Set()).lost.length === 0, 'wrapped and repeated: nothing lost');
  ck(compare(base, new Map([['f.cpp', '#define k ATLAS_A(0x00594301)\n f(ATLAS_A(0x00594330));']]), new Set()).lost.length === 1, 'a changed value is lost');
  ck(compare(base, new Map([['f.cpp', '#define k ATLAS_A(0x00594300)\n f(0x00594330); g(0x00600000);']]), new Set()).added.length === 1, 'a new literal off the table is flagged');
  ck(compare(base, new Map([['f.cpp', '#define k ATLAS_A(0x00594300)\n f(0x00594330); g(0x00600000);']]), new Set([0x600000])).added.length === 0, 'a table row literal is allowed');
  ck(unwrapped('f', 'x = RD(0x00FF99D8);\ny = ATLAS_A(0x00FF99D8);\n  { 0x007D98C0, 6, { 0x51 } },').length === 1, 'review list: only the bare use');
  for (const [re, yes, no] of LINES) {
    for (const l of yes) ck(re.test(l), `${re} matches ${l}`);
    for (const l of no) ck(!re.test(l), `${re} refuses ${l}`);
  }
  console.log(`ea169-port-check self-check: ${bad ? 'FAIL' : 'PASS'} (${n} checks, ${bad} failed)`);
  process.exit(bad ? 1 : 0);
}

function run(ref: string): void {
  const names = readdirSync(join(root, dir)).filter((f) => /\.(cpp|h|inl)$/.test(f) && !skip.has(f));
  const now = new Map(names.map((f) => [f, readFileSync(join(root, dir, f), 'utf8')]));
  const base = new Map<string, string>();
  for (const f of names) { try { base.set(f, execFileSync('git', ['-C', root, 'show', `${ref}:${dir}/${f}`], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] })); } catch { /* new file */ } }
  const table = new Set<number>();
  for (const m of readFileSync(join(root, dir, 'sites-ea169.h'), 'utf8').matchAll(/^\s*\{0x([0-9A-F]{8}),/gm)) table.add(parseInt(m[1], 16));
  const { lost, added } = compare(base, now, table);
  const review = [...now].flatMap(([f, s]) => unwrapped(f, s));
  for (const l of lost) console.log(`LOST ${l}`);
  for (const a of added) console.log(`NEW ${a} (not in the pre-port code, not a table row)`);
  console.log(`review (bare address literal on a line without ATLAS_A / gate / shape row; self-checks expected): ${review.length}`);
  if (process.argv.includes('--review')) for (const r of review) console.log('  ' + r);
  const ok = !lost.length && !added.length;
  console.log(`ea169-port-check vs ${ref}: ${ok ? 'PASS' : 'FAIL'} (${base.size} files, ${lost.length} lost, ${added.length} new)`);
  process.exit(ok ? 0 : 1);
}

const a = process.argv;
if (a.includes('--self-check')) selfCheck();
else run(a.includes('--base') ? a[a.indexOf('--base') + 1] : 'e9282c0');
