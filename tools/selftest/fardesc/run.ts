// Offline self-check of the far description store's pure parts (mods/atlas/src/FarDescCore.cs and the site rule files
// mods/atlas/src/FarDescRules*.cs, docs/045 MH-0..MH-9): facet rows, the superset filter, the rejection draw's exact
// odds (C-045-6), the related set and far groups, the record frame, the move gate, the closed forms, the class (b) site
// rules per group. The exe runs twice: both runs must print the same result.
// Pin-rule fingerprint: the class (b) sites FarDescSites.kProven (and the townie, career and demographic swaps) rely on
// the pin rules (regions between "pin-rules begin" and "pin-rules end" in FarDesc.cs and FarDescCore.cs). Their hash,
// comments and whitespace left out, must equal FarDescSites.kPinRulesHash: a changed rule fails here until the sites
// are re-reviewed against it and the constant is updated (docs/045 §8.2).
//   node tools/selftest/fardesc/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdirSync, readdirSync, readFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const SRC = join(ROOT, 'mods', 'atlas', 'src');

// regions between the markers, line comments dropped, whitespace collapsed
export function pinRules(texts: string[]): string {
  const parts: string[] = [];
  for (const t of texts) {
    const re = /\/\/ pin-rules begin[^\n]*\n([\s\S]*?)\/\/ pin-rules end/g;
    for (let m; (m = re.exec(t));) parts.push(m[1].replace(/\/\/[^\n]*/g, '').replace(/\s+/g, ' ').trim());
  }
  return createHash('sha256').update(parts.join('\n')).digest('hex').slice(0, 16) + ':' + parts.length;
}

let fails = 0;
// self-test of the fingerprint itself: comments and spacing do not count, code does
{
  const a = pinRules(['x // pin-rules begin (a)\n if (h.LotHome != null) return 1; // why\n // pin-rules end']);
  const b = pinRules(['y // pin-rules begin (b)\n   if (h.LotHome != null)   return 1;\n// pin-rules end']);
  const c = pinRules(['// pin-rules begin\n if (h.LotHome == null) return 1;\n // pin-rules end']);
  if (a !== b || a === c || !a.endsWith(':1')) { console.error('pin-rule fingerprint self-test: FAIL'); fails++; }
}
const got = pinRules([readFileSync(join(SRC, 'FarDesc.cs'), 'utf8'), readFileSync(join(SRC, 'FarDescCore.cs'), 'utf8')]);
const want = /kPinRulesHash\s*=\s*"([^"]+)"/.exec(readFileSync(join(SRC, 'FarDescSites.cs'), 'utf8'))?.[1];
if (got !== want) {
  console.error(`pin rules: FAIL (hash ${got}, FarDescSites.kPinRulesHash ${want}): a pin rule changed; re-review kProven and every swapped site, then update the constant`);
  fails++;
} else console.log(`pin rules: PASS (${got})`);

const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'fardesc-test.exe');
const tests = readdirSync(import.meta.dirname).filter(f => f.endsWith('.cs')).map(f => join(import.meta.dirname, f));
const rules = readdirSync(SRC).filter(f => /^FarDescRules.*\.cs$/.test(f)).map(f => join(SRC, f));
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  ...tests, join(SRC, 'FarDescCore.cs'), ...rules], { stdio: 'inherit' });
const a = spawnSync(exe, [], { encoding: 'utf8' }), b = spawnSync(exe, [], { encoding: 'utf8' });
process.stdout.write(a.stdout);
if (a.stdout !== b.stdout || a.status !== b.status) { console.error('fardesc selftest: FAIL (two runs differ)'); process.exit(1); }
process.exit(fails ? 1 : a.status ?? 1);
