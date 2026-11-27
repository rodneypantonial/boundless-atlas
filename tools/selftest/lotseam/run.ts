// Offline self-check of the lot footprint test (mods/atlas/src/LotFootprint.cs, docs/058 §4, G-662, G-666): four corners
// of the integer box as native LotCornerAny, int box rounding, the 256 m cells a lot belongs to, distance to the rectangle.
//   node tools/selftest/lotseam/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'lotseam-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'LotSeamTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'LotFootprint.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
