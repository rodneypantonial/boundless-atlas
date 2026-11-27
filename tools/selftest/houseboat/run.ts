// Offline self-check of the houseboat guards' pure part (mods/atlas/src/HouseboatCore.cs, docs/057 §6 HB-0..HB-2), then
// mutation runs: each mutant of HouseboatCore.cs must compile and fail the check (a guard that refuses less, a lost
// unknown-scope case, the strip box or root test changed).
//   node tools/selftest/houseboat/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const test = join(import.meta.dirname, 'HouseboatTest.cs'), core = join(ROOT, 'mods', 'atlas', 'src', 'HouseboatCore.cs');

function build(exe: string, coreFile: string) {
  execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`, test, coreFile], { stdio: 'inherit' });
}
const exe = join(out, 'houseboat-test.exe');
build(exe, core);
execFileSync(exe, [], { stdio: 'inherit' });

// [from, to, what]: each `from` must occur exactly once in HouseboatCore.cs
const mutants: [string, string, string][] = [
  ['return value < 0 ? defaultOn : value != 0;', 'return value != 0;', 'unknown switch ignores the default'],
  ['if (!shownOn || !onHouseboatLot) return', 'if (!onHouseboatLot) return', 'ShownPos=0 ignored'],
  ['if (mapped) return new float[] { rx, rz, sx, sz };', 'if (mapped) return new float[] { sx, sz };', 'raw point dropped (refuses less)'],
  ['if (hullKnown) return new float[] { rx, rz, hx, hz };', 'if (hullKnown) return new float[] { rx, rz };', 'hull fallback lost'],
  ['unknown = true;', 'unknown = false;', 'unknown boat position not a hit'],
  ['if (!h.Known || !h.LotKnown', 'if (!h.LotKnown', 'unreadable hull counted NPC'],
  ['h.ActiveNull || h.HouseholdNull', 'h.ActiveNull', 'vacant hull counted NPC'],
  ['if (h.HouseholdActive || h.DriverExempt)', 'if (h.HouseholdActive)', 'household driver ignored'],
  ['return h.OnBoardExempt > 0;', 'return false;', 'household Sims on board ignored'],
  ['if (!dropped) return null;', 'if (!dropped || !household) return null;', 'NPC hull in the column allowed'],
  ['if (maxZ + depth > root || maxX > root)', 'if (maxZ > root || maxX > root)', 'strip depth left out of the root test'],
  ['maxZ + kSlotInset, maxZ + depth', 'maxZ, maxZ + depth', 'strip box z start'],
  ['if (!readOk) return kUnknown;', 'if (!readOk) return kSkip;', 'position throw skipped'],
  ['return household ? kHouseholdIn : kInColumn;', 'return kInColumn;', 'household in the column not named'],
  ['if (posUnknown > 0) return', 'if (posUnknown > 1) return', 'one unreadable Sim allowed'],
  ['if (anchors == null || anchors.Length < 2) return true;', 'if (anchors == null || anchors.Length < 2) return false;', 'no anchor pages everything'],
  ['if (Math.Sqrt(dx * dx + dz * dz) < far) return true;', 'if (Math.Sqrt(dx * dx + dz * dz) < far / 2) return true;', 'anchor reach shrunk'],
  ['i + 1 < anchors.Length; i += 2)', 'i + 1 < 2; i += 2)', 'only the first anchor used'],
];
const src = readFileSync(core, 'utf8');
let caught = 0;
for (const [i, [from, to, what]] of mutants.entries()) {
  if (src.split(from).length !== 2) throw new Error(`mutant ${i} (${what}): pattern not found exactly once`);
  const f = join(out, `HouseboatCore.m${i}.cs`), e = join(out, `houseboat-m${i}.exe`);
  writeFileSync(f, src.replace(from, to));
  build(e, f);
  let failed = false;
  try { execFileSync(e, [], { stdio: 'pipe' }); } catch { failed = true; }
  if (failed) caught++; else console.log(`MUTANT SURVIVED ${i}: ${what}`);
}
console.log(`houseboat mutations: ${caught}/${mutants.length} caught`);
if (caught !== mutants.length) process.exit(1);
