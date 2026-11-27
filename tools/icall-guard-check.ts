// Cross-group internal calls stay behind Has(group): on TS3's Mono a missing internal call throws once and every later
// call jumps to address 0 (AtlasNative.cs, docs/031 §12), so a try/catch is no guard. Rebase.cs calls P1's Native class
// (registered only at [PagedLots] Probe=1); each such call must sit in a method that asks Has(AtlasNative.kP1) before it.
// The EIP 0 crash of 'rebase slidecheck' at Probe=0 (2026-11-27, SlideRefusal) was that call without the ask.
//   node tools/icall-guard-check.ts               check the sources
//   node tools/icall-guard-check.ts --self-check  the rule on synthetic snippets
// shortcut: Rebase.cs only and a text scan back to the method header; upgrade when another file calls a foreign group.
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const files = ['mods/atlas/src/Rebase.cs'];

// P1's class is plain `Native` (PagedLots.cs); RebaseNative, AtlasNative, HouseboatNative are other classes
const call = /(?<![A-Za-z0-9_.])Native\.[A-Z]\w*\(/;
const header = /^\s*(public|internal|private|protected|static)\b[^=;]*\)\s*$/;
const guard = /Has\(AtlasNative\.kP1\)/;

export function scan(text: string): number[] {
  const lines = text.replace(/\r\n/g, '\n').split('\n');
  const bad: number[] = [];
  lines.forEach((l, i) => {
    const m = call.exec(l);
    if (!m) return;
    if (guard.test(l.slice(0, m.index))) return;
    let h = i - 1; while (h >= 0 && !header.test(lines[h])) h--;
    if (!lines.slice(Math.max(h, 0), i).some(x => guard.test(x))) bad.push(i + 1);
  });
  return bad;
}

function selfCheck(): void {
  const cases: [string, number][] = [
    ['        static string A()\n        {\n            try { pv = Native.Version(); } catch (Exception) { }\n', 1],
    ['        static string A()\n        {\n            if (AtlasNative.Has(AtlasNative.kP1)) { try { pv = Native.Version(); } catch (Exception) { } }\n', 0],
    ['        static string A()\n        {\n            if (!AtlasNative.Has(AtlasNative.kP1)) return null;\n            int v = Native.Version();\n', 0],
    ['        static string A()\n        {\n            int v = RebaseNative.Version() + AtlasNative.Groups();\n', 0],
    ['        static string A()\n        {\n            if (AtlasNative.Has(AtlasNative.kP1)) return;\n        }\n        static string B()\n        {\n            int v = Native.Version();\n', 1],
  ];
  let fail = 0;
  cases.forEach(([t, want], k) => { const got = scan(t).length; if (got !== want) { fail++; console.log(`FAIL case ${k}: ${got} unguarded, want ${want}`); } });
  console.log(fail ? `icall-guard self-check: FAIL (${fail} of ${cases.length})` : `icall-guard self-check: PASS (${cases.length} cases)`);
  if (fail) process.exit(1);
}

if (process.argv.includes('--self-check')) selfCheck();
else {
  let bad = 0;
  for (const f of files) for (const line of scan(readFileSync(join(root, f), 'utf8'))) { bad++; console.log(`FAIL ${f}:${line}: P1 Native call without Has(AtlasNative.kP1) before it`); }
  console.log(bad ? `icall-guard: FAIL (${bad} unguarded)` : `icall-guard: PASS (${files.length} file)`);
  if (bad) process.exit(1);
}
