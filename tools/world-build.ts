// Builds the Atlas 4096 m test world (AtlasCawStitchedWN2_4096.world) on your own machine from the source worlds you
// own or download. The world file holds EA and community content, so it is never shipped or committed (docs/release).
//   node tools/world-build.ts check  [--sources <dir>] [--sims3 <dir>]       sources and tools found? (reads only)
//   node tools/world-build.ts stitch [--sources <dir>] [--sims3 <dir>]       step 1 only: stitch + carry, report checks (minutes)
//   node tools/world-build.ts build  [--name <world name>] [--sources <dir>] [--sims3 <dir>] [--caw <CAW install>] [--install] [--force]
//                                                                           everything; CAW runs for about 1.5-2 h (save 7 min, routing up to 90 min)
//   node tools/world-build.ts --self-check                                  names, report checks, move-aside rule; no game data
// Layout = the WN2 world (docs/063): Isla Paradiso Bridges (0,1), France (1,1), Great Sunset Valley (1,0), Setra (0,0), i.e.
// world-stitch --layout 3,2,0,1 on [Isla, France, GSV, Setra], seam 96, max height 300, sea levels read from the files.
// Steps: stitch -> CAW copy + 4096 size patch + host (caw-setup, once) -> CAW job stitched-4096-wn2 (terrain from the PNG, our 459 lots
// injected, sea, routing rebuild, save) -> our injected lot files moved aside (CAW's own files win per lot id) -> world-pack pack
// -> optional install into <Documents>\Electronic Arts\The Sims 3\InstalledWorlds. Needs the sims3-modernization checkout beside this
// repo (S3M_ROOT), Node >= 22.18, Windows (CAW is a Windows tool), Create a World installed, and a quiet machine (no game running).
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { copyFileSync, existsSync, mkdirSync, readdirSync, renameSync, statSync } from 'node:fs';
import { homedir } from 'node:os';
import { join, resolve } from 'node:path';
import { parseArgs } from 'node:util';

const ROOT = resolve(import.meta.dirname, '..');
const NODE = process.execPath;
export const WORLD_NAME = 'AtlasCawStitchedWN2_4096';
export const JOB = 'stitched-4096-wn2', CAW_WORLD = 'Stitched4096W';
export const EXPECT = { lots: 459, coastLots: 44 }; // docs/063 WN2: 461 lot ids, 2 seam drops, coast gate 44 of 44
export const LAYOUT = '3,2,0,1'; // indices into SOURCES: Setra (0,0), Great Sunset Valley (1,0), Isla Paradiso (0,1), France (1,1)

// Order matters: it is the argument order of world-stitch. `file` matches a file name in the sources folder.
export const SOURCES = [
  { id: 'isla', name: 'Isla Paradiso Bridges', file: /isla.?paradiso/i, kind: 'community', origin: 'Isla Paradiso - Bridges - WA (skzmyg; EA island world with routing fixes), https://modthesims.info/d/700495' },
  { id: 'france', name: 'France', file: /^france\.world$/i, kind: 'EA', origin: 'EA World Adventures (EP1): <The Sims 3>\\EP1\\GameData\\Shared\\NonPackaged\\Worlds\\France.world, found by --sims3 or the Steam folder' },
  { id: 'gsv', name: 'Great Sunset Valley', file: /great.?sunset/i, kind: 'community', origin: 'Great Sunset Valley 1.1 (xXSpejderpigenXx; modified Sunset Valley), https://modthesims.info/d/693640' },
  { id: 'setra', name: 'Setra', file: /^setra/i, kind: 'community', origin: 'Setra (Pyronium3; nine-part RAR, needs 7-Zip), https://modthesims.info/download.php?t=468182' },
] as const;

export function matchSource(files: string[], s: (typeof SOURCES)[number]): string | undefined {
  const ok = files.filter(f => /\.(world|sims3pack)$/i.test(f) && s.file.test(f));
  return ok.find(f => /\.world$/i.test(f)) ?? ok[0]; // an extracted .world beats a Sims3Pack
}
// The stitch report lines that prove the layout reproduced WN2.
export function checkReport(report: string): string[] {
  const bad: string[] = [];
  const lots = /lots: keep (\d+)/.exec(report)?.[1], coast = /coast gate: (\d+) coast lots keep their height/.exec(report)?.[1];
  if (+(lots ?? -1) !== EXPECT.lots) bad.push(`lots kept ${lots ?? 'not found'}, WN2 has ${EXPECT.lots}`);
  if (+(coast ?? -1) !== EXPECT.coastLots) bad.push(`coast gate ${coast ?? 'not found'} lots, WN2 has ${EXPECT.coastLots}`);
  if (/coast gate: FAIL/i.test(report)) bad.push('coast gate failed');
  return bad;
}
// Our injected lots are `<world>_<hex lot id>.lot`; CAW's own rewrite is `<lot name>_<hex>.lot` (docs/063 WN2 pack).
export const isInjected = (f: string) => new RegExp(`^${CAW_WORLD}_[0-9a-f]+\\.lot$`, 'i').test(f);

const steamCandidates = () => ['C:/Program Files (x86)/Steam', 'C:/Program Files/Steam', 'D:/SteamLibrary', 'D:/Steam', 'E:/SteamLibrary']
  .map(p => join(p, 'steamapps', 'common', 'The Sims 3'));
function france(sims3: string | undefined): string | undefined {
  const bases = [sims3, process.env.TS3_INSTALL, ...steamCandidates()].filter(Boolean) as string[];
  return bases.map(b => join(b, 'EP1', 'GameData', 'Shared', 'NonPackaged', 'Worlds', 'France.world')).find(existsSync);
}
function locate(srcDir: string, sims3?: string) {
  const files = existsSync(srcDir) ? readdirSync(srcDir) : [];
  return SOURCES.map(s => {
    const f = matchSource(files, s);
    return { s, path: f ? join(srcDir, f) : s.id === 'france' ? france(sims3) : undefined };
  });
}
const run = (script: string, args: string[], label: string) => {
  console.log(`[${new Date().toLocaleTimeString()}] ${label}: node tools/${script} ${args.join(' ')}`);
  return execFileSync(NODE, [join(ROOT, 'tools', script), ...args], { cwd: ROOT, stdio: ['ignore', 'pipe', 'inherit'], maxBuffer: 1 << 28 }).toString();
};

function check(srcDir: string, sims3?: string): boolean {
  const found = locate(srcDir, sims3);
  for (const { s, path } of found) console.log(`${path ? 'ok     ' : 'MISSING'} ${s.name} [${s.kind}]: ${path ?? s.origin}`);
  const s3m = resolve(process.env.S3M_ROOT ?? join(ROOT, '..', 'sims-3-modernization'));
  const s3mOk = existsSync(join(s3m, 'tools', 'dbpf.ts'));
  console.log(`${s3mOk ? 'ok     ' : 'MISSING'} sims3-modernization checkout: ${s3m}`);
  return found.every(f => f.path) && s3mOk;
}

function stitch(srcDir: string, sims3: string | undefined, work: string) {
  const found = locate(srcDir, sims3);
  const miss = found.filter(f => !f.path);
  if (miss.length) throw new Error(`missing sources (put them in ${srcDir}):\n` + miss.map(m => `  ${m.s.name}: ${m.s.origin}`).join('\n'));
  const carry = join(work, 'carry');
  const report = run('world-stitch.ts', ['stitch', '--out', carry, '--layout', LAYOUT, '--seam', '96', '--max-height', '300', ...found.map(f => f.path!)], 'stitch');
  const bad = checkReport(report);
  if (bad.length) throw new Error(`stitch does not match WN2 (docs/063): ${bad.join('; ')}. Different versions of the source worlds change lot counts.`);
  console.log(`stitch ok: ${EXPECT.lots} lots carried, coast gate ${EXPECT.coastLots} of ${EXPECT.coastLots}`);
  return carry;
}

function build(o: { name?: string; sources: string; sims3?: string; caw?: string; install: boolean; force: boolean }) {
  const name = o.name ?? WORLD_NAME, work = join(ROOT, 'game-copy', 'world-build'), out = join(work, `${name}.world`);
  mkdirSync(work, { recursive: true });
  if (existsSync(out) && !o.force) throw new Error(`${out} exists: use --force to rebuild`);
  const carry = stitch(o.sources, o.sims3, work);
  // CAW copy, once: never touches the install. caw-setup refuses to copy over an existing copy.
  const cawCopy = join(ROOT, 'caw-copy');
  if (!existsSync(cawCopy)) {
    if (!o.caw) throw new Error('no caw-copy/ yet: pass --caw "<Create a World install folder>"');
    run('caw/caw-setup.ts', ['copy', '--from', o.caw], 'CAW copy');
  }
  run('caw/caw-setup.ts', ['patch', '--size', '4096'], 'CAW size patch');
  run('caw/caw-setup.ts', ['host'], 'CAW host');
  console.log(`[${new Date().toLocaleTimeString()}] CAW job ${JOB}: about 1.5-2 h, do not touch the CAW window`);
  const verdict = run('caw/caw-run.ts', [join('tools', 'caw', 'jobs', `${JOB}.json`), '--var', `carry=${carry}`], 'CAW job');
  if (!/^PASS: /m.test(verdict)) throw new Error(`CAW job did not pass:\n${verdict.split('\n').slice(-6).join('\n')}`);
  const base = join(ROOT, 'probe-out', 'caw');
  const jobDir = readdirSync(base).filter(d => d.startsWith(`${JOB}-`)).sort().map(d => join(base, d)).pop()!;
  // CAW rewrote every lot under its own name; our injected copies would be duplicates of the same ids.
  const lots = join(jobDir, CAW_WORLD, 'Lots'), aside = join(jobDir, 'ours-replaced');
  mkdirSync(aside, { recursive: true });
  for (const f of readdirSync(lots).filter(isInjected)) renameSync(join(lots, f), join(aside, f));
  const left = readdirSync(lots).filter(f => /\.lot$/i.test(f)).length;
  if (left !== EXPECT.lots) throw new Error(`${left} lot files after CAW, expected ${EXPECT.lots}`);
  run('world-pack.ts', ['pack', join(jobDir, `${CAW_WORLD}.world`), out], 'pack');
  console.log(`built ${out} (${(statSync(out).size / 1048576).toFixed(0)} MB), ${left} lots`);
  if (o.install) {
    const dest = join(process.env.TS3_USER ?? join(homedir(), 'Documents', 'Electronic Arts', 'The Sims 3'), 'InstalledWorlds');
    mkdirSync(dest, { recursive: true });
    if (existsSync(join(dest, `${name}.world`)) && !o.force) throw new Error('already installed: use --force');
    copyFileSync(out, join(dest, `${name}.world`));
    console.log(`installed to ${dest}`);
  }
}

function selfCheck() {
  const files = ['Isla Paradiso Bridges.Sims3Pack', 'Isla Paradiso Bridges.world', 'France.world', 'GreatSunsetValley1.1.zip', 'Great Sunset Valley.Sims3Pack', 'SetrabyPyronium3.part01.rar', 'Setra.Sims3Pack'];
  assert.equal(matchSource(files, SOURCES[0]), 'Isla Paradiso Bridges.world');
  assert.equal(matchSource(files, SOURCES[1]), 'France.world');
  assert.equal(matchSource(files, SOURCES[2]), 'Great Sunset Valley.Sims3Pack'); // the zip is not a source
  assert.equal(matchSource(files, SOURCES[3]), 'Setra.Sims3Pack'); // the RAR part is not a source
  assert.equal(matchSource(['France.txt'], SOURCES[1]), undefined);
  assert.equal(SOURCES.length, 4);
  assert.deepEqual(LAYOUT.split(',').map(i => SOURCES[+i].id), ['setra', 'gsv', 'isla', 'france']); // (0,0) (1,0) (0,1) (1,1)
  const ok = 'lots: keep 459, dropped because the blend moved their terrain 2, dropped above max height 0\ncoast gate: 44 coast lots keep their height above the water within 1 m';
  assert.deepEqual(checkReport(ok), []);
  assert.equal(checkReport(ok.replace('keep 459', 'keep 458')).length, 1);
  assert.equal(checkReport('nothing').length, 2);
  assert.ok(isInjected('Stitched4096W_08f300519ec0e440.lot') && !isInjected('100RueDesRoses_Owna_b1280029a446cbb0.lot') && !isInjected('Stitched4096W_x.layer'));
  console.log('world-build self-check: PASS');
}

if (import.meta.main) {
  const { values: o, positionals: [cmd] } = parseArgs({ allowPositionals: true, options: {
    'self-check': { type: 'boolean' }, sources: { type: 'string', default: join(ROOT, 'game-copy', 'world-sources') }, sims3: { type: 'string' },
    caw: { type: 'string' }, name: { type: 'string' }, install: { type: 'boolean' }, force: { type: 'boolean' } } });
  try {
    if (o['self-check']) selfCheck();
    else if (cmd === 'check') process.exitCode = check(o.sources!, o.sims3) ? 0 : 1;
    else if (cmd === 'stitch') { mkdirSync(join(ROOT, 'game-copy', 'world-build'), { recursive: true }); stitch(o.sources!, o.sims3, join(ROOT, 'game-copy', 'world-build')); }
    else if (cmd === 'build') build({ name: o.name, sources: o.sources!, sims3: o.sims3, caw: o.caw, install: !!o.install, force: !!o.force });
    else throw new Error('usage: check | stitch | build | --self-check (see the file header)');
  } catch (e) { console.error(String((e as Error).message ?? e)); process.exitCode = 1; }
}
