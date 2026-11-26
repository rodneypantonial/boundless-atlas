// Offline self-check of our script stream reader (mods/atlas/src/StreamReader.cs, docs/035 §5).
//   node tools/stream-reader-check.ts                      synthetic streams only (written from the format)
//   node tools/stream-reader-check.ts --save <folder> ...  also the recorded script stream of each save (.sims3 folder)
//        [--asi native/atlas/out/atlas.asi]               and the native half's RefPack decode of each (rundll32, 32-bit;
//                                                         only a build in native/atlas/out: its atlas.log is deleted)
// Compiles the reader with tools/stream-reader-test/StreamReaderTest.cs into a temp exe (.NET Framework csc, C# 5; no
// game DLL) and runs it. Recorded streams are unpacked from the save's .nhd into the temp folder, never into the repo.
// Windows-only by nature: the .NET Framework compiler; TS3_CSC names another compiler.
import { execFileSync } from 'node:child_process';
import { existsSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, dirname, join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { readResources } from './world-stitch.ts';

const ROOT = resolve(import.meta.dirname, '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const { values } = parseArgs({ options: { save: { type: 'string', multiple: true, default: [] }, asi: { type: 'string' } } });
// the native self-check lines (streamreader.inl SrSelfCheck), with their own self-test below
const RE_FILE = /code (-?\d+), (\d+) bytes, crc 0x([0-9A-F]{8})/, RE_PASS = / 0 failed: PASS$/;
const reCases: [RegExp, string, boolean][] = [
  [RE_FILE, 'atlas:reader self-check-file lot=0x0000000000000000 a.nhd: code 0, 8402032 bytes, crc 0x4E1C6EB8', true],
  [RE_FILE, 'atlas:reader self-check-file lot=0x0000000000000000 a.nhd: code -268435459, 0 bytes, crc 0x00000000', true],
  [RE_FILE, 'atlas:reader self-check-file lot=0x0000000000000000 a.nhd: code 0, 8402032 bytes, crc 0x4e1c6eb8', false],
  [RE_PASS, 'atlas:reader self-check lot=0x0000000000000000 4 checks, 0 failed: PASS', true],
  [RE_PASS, 'atlas:reader self-check lot=0x0000000000000000 4 checks, 10 failed: FAIL', false],
  [RE_PASS, 'atlas:reader self-check lot=0x0000000000000000 4 checks, 10 failed: PASS', false],
];
for (const [re, line, want] of reCases) if (re.test(line) !== want) { console.error(`regex self-test FAIL: ${re} on "${line}" should ${want ? '' : 'not '}match`); process.exit(2); }
const OUT = resolve(ROOT, 'native', 'atlas', 'out');
if (values.asi && dirname(resolve(values.asi as string)).toLowerCase() !== OUT.toLowerCase()) {
  console.error(`--asi must be a build in ${OUT} (the check deletes the atlas.log beside it)`); process.exit(2);
}
const crc32 = (b: Uint8Array) => { let c = 0xffffffff; for (const x of b) { c ^= x; for (let k = 0; k < 8; k++) c = (c >>> 1) ^ (0xedb88320 & -(c & 1)); } return (~c) >>> 0; };

const tmp = mkdtempSync(join(tmpdir(), 'stream-reader-'));
try {
  const exe = join(tmp, 'srtest.exe');
  execFileSync(CSC, ['/nologo', '/target:exe', '/optimize+', '/langversion:5', '/warn:4', '/warnaserror+', `/out:${exe}`,
    join(ROOT, 'mods', 'atlas', 'src', 'StreamReader.cs'), join(ROOT, 'tools', 'stream-reader-test', 'StreamReaderTest.cs')], { stdio: 'inherit', timeout: 120_000 });
  let failed = false;
  const run = (args: string[]) => {
    try { process.stdout.write(execFileSync(exe, args, { encoding: 'utf8', timeout: 600_000, maxBuffer: 1 << 24 })); }
    catch (e: any) { process.stdout.write(e.stdout ?? ''); failed = true; }
  };
  run([]);
  const files: string[] = [];
  for (const s of values.save as string[]) {
    const nhd = readdirSync(s).find(f => f.endsWith('.nhd'));
    if (!nhd) { console.log(`no .nhd in ${s}`); failed = true; continue; }
    for (const r of readResources(readFileSync(join(s, nhd)), [0x06b981ed])) {
      const f = join(tmp, `${files.length}-${nhd.replace(/\W+/g, '_')}.objs`);
      writeFileSync(f, r.body); files.push(f);
      if (values.asi) failed = !nativeDecode(resolve(values.asi), join(s, nhd), r.body) || failed;
    }
  }
  if (files.length) run(['real', ...files]);

  // the native half (streamreader.inl) decodes the same resource: size and CRC-32 must match ours
  function nativeDecode(asi: string, nhd: string, body: Buffer): boolean {
    const log = join(dirname(asi), 'atlas.log');
    if (existsSync(log)) rmSync(log); // atlas.cpp starts the file in each process; ours is the only writer here
    execFileSync('C:/Windows/SysWOW64/rundll32.exe',[`${asi},AtlasReaderSelfCheck`, nhd], { timeout: 120_000 });
    const lines = (existsSync(log) ? readFileSync(log, 'latin1') : '').split(/\r?\n/).filter(l => l.startsWith('atlas:reader self-check'));
    const m = RE_FILE.exec(lines.join('\n'));
    const want = crc32(body).toString(16).toUpperCase().padStart(8, '0');
    const ok = !!m && m[1] === '0' && +m[2] === body.length && m[3] === want && lines.some(l => RE_PASS.test(l));
    console.log(`native RefPack decode ${basename(nhd)}: ${m ? `code ${m[1]}, ${m[2]} bytes, crc 0x${m[3]}` : 'no line'} (node: ${body.length} bytes, crc 0x${want}) ${ok ? 'PASS' : 'FAIL'}`);
    return ok;
  }
  if (failed) process.exitCode = 1;
} finally { rmSync(tmp, { recursive: true, force: true }); }
