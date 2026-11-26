// Offline self-check of the frozen park's pure parts (mods/atlas/src/ParkCore.cs, docs/042): refusal order (selected
// and unknown scope never parked), safe point, hidden-flag defer rule, RG-3 placement file format and stale test.
//   node tools/selftest/park/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'park-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'ParkTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'ParkCore.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
