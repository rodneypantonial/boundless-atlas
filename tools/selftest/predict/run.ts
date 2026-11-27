// Offline self-check of the predictive streaming core (mods/atlas/src/PredictCore.cs, docs/050 PS-1, PS-2, PS-5, PS-6):
// TTV, ETA, view test, route epochs and cancellation, priority order, horizon, budget, hurry, log limiter.
//   node tools/selftest/predict/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'predict-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'PredictTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'PredictCore.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
