// Offline constructor census of the stream reader (docs/035 §9): which saved classes pass SrCtorCensus, weighted by the
// records of recorded script streams, why the rest fail, and what the offline-only rules would change.
//   node tools/ctor-census.ts                                   self-test only (synthetic stream of test classes)
//   node tools/ctor-census.ts --dlls <dir> [--dll <file>]... [--save <.sims3 folder>]... [--csv <file>]
// --dlls: a folder of the game's script DLLs (Sims3GameplaySystems, Sims3GameplayObjects, Sims3Metadata, ScriptCore,
// SimIFace, UI, Sims3StoreObjects); --dll adds one more (a mod's extracted assembly). EA's mscorlib, System and
// System.Xml are passed but stay the runtime's own. Streams are unpacked into a temp folder, never into the repo.
// The census loads the DLLs into a .NET Framework process for their IL only (no game method is invoked).
// Windows-only by nature: the .NET Framework compiler; TS3_CSC names another compiler.
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { readResources } from './world-stitch.ts';

const ROOT = resolve(import.meta.dirname, '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const { values } = parseArgs({ options: {
  dlls: { type: 'string' }, dll: { type: 'string', multiple: true, default: [] },
  save: { type: 'string', multiple: true, default: [] }, csv: { type: 'string' },
} });

const tmp = mkdtempSync(join(tmpdir(), 'ctor-census-'));
try {
  const exe = join(tmp, 'ctorcensus.exe');
  execFileSync(CSC, ['/nologo', '/target:exe', '/optimize+', '/langversion:5', '/warn:4', '/warnaserror+', '/main:Atlas.Census.Program', '/platform:x86', `/out:${exe}`,
    join(ROOT, 'mods', 'atlas', 'src', 'StreamReader.cs'), join(ROOT, 'tools', 'stream-reader-test', 'StreamReaderTest.cs'),
    join(ROOT, 'tools', 'ctor-census', 'CtorCensus.cs')], { stdio: 'inherit', timeout: 120_000 });
  const run = (args: string[]) => {
    try { process.stdout.write(execFileSync(exe, args, { encoding: 'utf8', timeout: 1_800_000, maxBuffer: 1 << 26 })); return true; }
    catch (e: any) { process.stdout.write(e.stdout ?? ''); process.stderr.write(e.stderr ?? ''); return false; }
  };
  let ok = run(['self-test']);
  if (values.dlls || (values.dll as string[]).length) {
    const args: string[] = [];
    if (values.dlls) for (const f of readdirSync(values.dlls)) if (f.toLowerCase().endsWith('.dll')) args.push('--dll', join(values.dlls, f));
    for (const f of values.dll as string[]) args.push('--dll', resolve(f));
    for (const s of values.save as string[]) {
      const nhd = readdirSync(s).find((f) => f.endsWith('.nhd'));
      if (!nhd) { console.log(`no .nhd in ${s}`); ok = false; continue; }
      readResources(readFileSync(join(s, nhd)), [0x06b981ed]).forEach((r, i) => {
        const f = join(tmp, `${basename(s).replace(/\W+/g, '_')}-${i}.objs`);
        writeFileSync(f, r.body);
        args.push('--stream', `${basename(s)}${i ? `#${i}` : ''}=${f}`);
      });
    }
    if (values.csv) args.push('--csv', resolve(values.csv));
    ok = run(args) && ok;
  }
  if (!ok) process.exitCode = 1;
} finally { rmSync(tmp, { recursive: true, force: true }); }
