// Builds the Atlas script mod (mods/atlas/src) into mods/atlas/out/atlas.package: one script assembly plus the tuning
// resource that makes the game run Atlas.Instantiator.
//   node tools/build-mod.ts
// Uses the sims3-modernization checkout for the package writer and the local reference assemblies (S3M_ROOT, default
// ../sims-3-modernization; TS3_REF_DIR overrides the reference folder). Nothing of EA's is copied into this repo.
// Windows-only by nature: it needs the .NET Framework C# compiler (csc.exe, C# 5); TS3_CSC names another compiler.
import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const ROOT = resolve(import.meta.dirname, '..');
const S3M = resolve(process.env.S3M_ROOT ?? join(ROOT, '..', 'sims-3-modernization'));
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const REF_DIR = process.env.TS3_REF_DIR ?? join(S3M, 'game-copy', 'assemblies');
const REFS = ['mscorlib', 'System', 'ScriptCore', 'SimIFace', 'Sims3GameplaySystems', 'Sims3GameplayObjects', 'UI', 'Sims3StoreObjects'];
const ASSEMBLY = 'AtlasMod', INSTANTIATOR = 'Atlas.Instantiator', TYPE_XML = 0x0333406c;

const missing = REFS.filter(r => !existsSync(join(REF_DIR, `${r}.dll`)));
if (missing.length) { console.error(`missing game DLLs in ${REF_DIR}: ${missing.join(', ')}`); process.exit(1); }
const { TYPE_S3SA, fnv64, s3saEncode, writePackage } = await import(pathToFileURL(join(S3M, 'tools', 'dbpf.ts')).href);
const { deterministicDll } = await import(pathToFileURL(join(S3M, 'tools', 'harness', 'deterministic-dll.ts')).href);

const src = join(ROOT, 'mods', 'atlas', 'src'), out = join(ROOT, 'mods', 'atlas', 'out');
mkdirSync(out, { recursive: true });
const dll = join(out, `${ASSEMBLY}.dll`);
// Script half build id: the first 8 hex of sha256 over the sources (name + LF-normalised text, sorted), compiled in as
// Atlas.BuildId.Pkg and logged as "atlas:script pkg=<id>", so a log names the package it ran.
const csFiles = readdirSync(src).filter(f => f.endsWith('.cs')).sort();
// EA's TuningControl.TuneAssemblies skips an assembly without [assembly: Tunable]: no tuning, no Instantiator, no script
// half (docs/052 §4.3). shortcut: a source grep, not a read of the built DLL's attribute table; upgrade if it ever moves.
if (!csFiles.some(f => /^\[assembly:\s*Tunable\]/m.test(readFileSync(join(src, f), 'utf8')))) {
  console.error('no [assembly: Tunable] in mods/atlas/src: the game would never tune AtlasMod or run Atlas.Instantiator');
  process.exit(1);
}
// a script-half call into an internal call its group may not have registered jumps to address 0 on its second call (EIP 0
// crash 2026-11-27, Rebase.SlideRefusal at Probe=0): every call must ask Has(group) first (tools/icall-guard-check.ts)
{
  const { checkSources } = await import(pathToFileURL(join(ROOT, 'tools', 'icall-guard-check.ts')).href);
  const bad = checkSources();
  if (bad.length) {
    for (const b of bad.slice(0, 10)) console.error(`unguarded internal call mods/atlas/src/${b.file}:${b.line}: ${b.call}: ${b.why}`);
    console.error(`refusing to build: ${bad.length} unguarded internal call(s) (node tools/icall-guard-check.ts)`);
    process.exit(1);
  }
}
const h = createHash('sha256');
for (const f of csFiles) h.update(f + '\n' + readFileSync(join(src, f), 'utf8').replace(/\r\n/g, '\n') + '\n');
const PKG_ID = h.digest('hex').slice(0, 8);
const idFile = join(out, 'BuildId.g.cs');
writeFileSync(idFile, `namespace Atlas { public static class BuildId { public const string Pkg = "${PKG_ID}"; } }\n`);
execFileSync(CSC, ['/nologo', '/nostdlib+', '/noconfig', '/target:library', '/optimize+', '/langversion:5', '/warn:4', '/warnaserror+',
  `/out:${dll}`, ...REFS.map(r => `/reference:${join(REF_DIR, `${r}.dll`)}`),
  ...csFiles.map(f => join(src, f)), idFile], { stdio: 'inherit' });
writeFileSync(dll, deterministicDll(readFileSync(dll)));
const pkg = writePackage([
  { type: TYPE_S3SA, group: 0, instance: fnv64(ASSEMBLY), data: s3saEncode(readFileSync(dll)) },
  { type: TYPE_XML, group: 0, instance: fnv64(INSTANTIATOR), data: Buffer.from(
    '<?xml version="1.0" encoding="utf-8"?>\n<base>\n  <Current_Tuning>\n    <kInstantiator value="True" />\n  </Current_Tuning>\n</base>\n', 'utf8') },
]);
writeFileSync(join(out, 'atlas.package'), pkg);
console.log(`built ${join(out, 'atlas.package')} (${pkg.length} bytes, assembly ${readFileSync(dll).length} bytes, pkg=${PKG_ID})`);
