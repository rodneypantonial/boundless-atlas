// Offline self-check of the registration-complete wait (mods/atlas/src/ReadyCore.cs, docs/031 §16.2): which Ready bit a
// group needs, the held-group table (as atlas.cpp), probe pacing and the in-world timeout (TickCount wrap included).
//   node tools/selftest/ready/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'ready-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'ReadyTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'ReadyCore.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
