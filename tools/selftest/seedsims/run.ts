// Offline self-check of seed-only far Sims P1-P4 (mods/atlas/src/SeedCore.cs, SeedRules.cs, sims-3-modernization docs/361):
// the mix, G's golden vectors and determinism, the closed form in time, the sidecar round trip, version / pg bumps, repair
// decisions; P2-P4: looks pool keys and index, the evict test, far test, shadow pick, save gate, relationship audit,
// virtual lookup.
// The exe runs twice: two processes must print the same result (no state, no clock, no random source in G).
//   node tools/selftest/seedsims/run.ts [--print]
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync, spawnSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'seedsims-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'SeedTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'SeedCore.cs'),
  join(ROOT, 'mods', 'atlas', 'src', 'SeedRules.cs')], { stdio: 'inherit' });
const args = process.argv.includes('--print') ? ['--print'] : [];
const a = spawnSync(exe, args, { encoding: 'utf8' }), b = spawnSync(exe, args, { encoding: 'utf8' });
process.stdout.write(a.stdout);
if (a.stdout !== b.stdout || a.status !== b.status) { console.error('seedsims selftest: FAIL (two runs differ)'); process.exit(1); }
process.exit(a.status ?? 1);
