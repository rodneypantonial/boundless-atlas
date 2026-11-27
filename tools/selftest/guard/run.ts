// Offline self-check of the fail-closed rules for an unregistered group (mods/atlas/src/GuardCore.cs, G-686): the save
// gates (switch off: allow; on but not registered: refuse) and the BeginLoadObjects hook path (EA body, ours, refuse).
//   node tools/selftest/guard/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'guard-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'GuardTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'GuardCore.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
