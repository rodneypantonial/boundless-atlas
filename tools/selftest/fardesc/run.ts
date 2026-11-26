// Offline self-check of the far description store's pure parts (mods/atlas/src/FarDescCore.cs, docs/045 MH-0..MH-9):
// facet rows, the superset filter, the rejection draw's exact odds (C-045-6), the related set and far groups, the
// record frame, the move gate, the closed forms. The exe runs twice: both runs must print the same result.
//   node tools/selftest/fardesc/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync, spawnSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'fardesc-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'FarDescTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'FarDescCore.cs')], { stdio: 'inherit' });
const a = spawnSync(exe, [], { encoding: 'utf8' }), b = spawnSync(exe, [], { encoding: 'utf8' });
process.stdout.write(a.stdout);
if (a.stdout !== b.stdout || a.status !== b.status) { console.error('fardesc selftest: FAIL (two runs differ)'); process.exit(1); }
process.exit(a.status ?? 1);
