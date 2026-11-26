// Offline self-check of mods/atlas/src/RebaseWalk.cs (rebase P3 heap walk, docs/022 §8.8.12) on fake position types
// and holders (RebaseWalkTest.cs); no game DLLs needed.
//   node tools/selftest/rebasewalk/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'rebasewalk-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'RebaseWalkTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'RebaseWalk.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
