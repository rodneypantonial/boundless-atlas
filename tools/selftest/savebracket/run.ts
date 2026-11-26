// Offline self-check of mods/atlas/src/SaveBracket.cs (v2 gates, handler order, travel saves, Status) against stub
// game types (SaveBracketTest.cs); no game DLLs needed.
//   node tools/selftest/savebracket/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'savebracket-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'SaveBracketTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'SaveBracket.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
