// Offline self-check of the P1 seed's Add shape rule (mods/atlas/src/SeedBindCore.cs): EA's own Add, the ts3fixes-swapped
// Add (DeclaringType reads as Ts3Fixes.Fixes+RefTableHook) and the refusals. The swap itself (a Mono method header copy)
// cannot be reproduced on the desktop CLR, so this checks the rule, not the call; the in-game page-out job proves the call.
//   node tools/selftest/seedbind/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'seedbind-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'SeedBindTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'SeedBindCore.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
