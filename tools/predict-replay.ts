// M-1 offline replay of docs/050 §5.3: viewer tracks through the reactive page-in rule of Born.Tick and through the
// predictor (mods/atlas/src/PredictCore.cs), one loader, per second. Prints page-ins, waste, household misses and wait,
// camera misses and imposter time per policy. Built-in synthetic scenarios (drive, dense-drive, walk-queue, camera-pan) unless
// --tracks / --lots name recorded files (formats in tools/selftest/predict/Replay.cs).
//   node tools/predict-replay.ts [--check] [--dump <dir>] [--horizon <s>] [--tracks t.csv --lots l.csv]
// --check: exit 1 unless predict never has more household misses or wait, cuts the household wait in dense-drive and
// cuts the imposter time in every scenario. hh-wait and imposter are lot-seconds (one per needed lot not live per second).
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'predict-replay.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(ROOT, 'tools', 'selftest', 'predict', 'Replay.cs'), join(ROOT, 'mods', 'atlas', 'src', 'PredictCore.cs')], { stdio: 'inherit' });
execFileSync(exe, process.argv.slice(2), { stdio: 'inherit' });
