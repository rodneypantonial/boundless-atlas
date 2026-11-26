// Offline self-check of the frozen-Sim hold's pure parts (mods/atlas/src/FreezeCore.cs): release rules R1-R3, stored-time
// shift, field list, P-d hide, decay pull-out, log limiter. With the local static-pass TSV (never committed: derived from
// the EA decompile) the field list is also compared row by row.
//   node tools/selftest/freeze/run.ts [folder with h3-fields.tsv, default ../sims-3-modernization/game-copy/atlas-data]
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const tsv = resolve(process.argv[2] ?? join(ROOT, '..', 'sims-3-modernization', 'game-copy', 'atlas-data'));
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'freeze-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'FreezeTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'FreezeCore.cs')], { stdio: 'inherit' });
execFileSync(exe, existsSync(tsv) ? [tsv] : [], { stdio: 'inherit' });
