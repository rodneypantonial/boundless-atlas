// Builds the Atlas 4096 m test world (AtlasCawStitchedWN2_4096.world) on your own machine from the source worlds you
// own or download. The world file holds EA and community content, so it is never shipped or committed (docs/release).
//   node tools/world-build.ts check  [--sources <dir>] [--sims3 <dir>]       sources and tools found? (reads only)
//   node tools/world-build.ts stitch [--sources <dir>] [--sims3 <dir>]       step 1 only: stitch + carry, report checks (minutes)
//   node tools/world-build.ts build  [--name <world name>] [--sources <dir>] [--sims3 <dir>] [--caw <CAW install>] [--install] [--force]
//                                                                           everything; CAW runs for about 1.5-2 h (save 7 min, routing up to 90 min)
//   node tools/world-build.ts slide-set --root <dir> [--staging] [--carry <dir>] [--work <dir>] [--run-caw]
//                                                                           the AtlasSlide4096 world set (docs/067); run it again after
//                                                                           each CAW job it prints: plan -> CAW roads -> pack -> split ->
//                                                                           CAW region routing -> finish -> strip-pack -> check
//                                                                           --run-caw: runs the CAW jobs too, unattended, to the check
//   node tools/world-build.ts --self-check                                  names, report checks, move-aside rule, slide-set order; no game data
// Layout = the WN2 world (docs/063): Isla Paradiso Bridges (0,1), France (1,1), Great Sunset Valley (1,0), Setra (0,0), i.e.
// world-stitch --layout 3,2,0,1 on [Isla, France, GSV, Setra], seam 96, max height 300, sea levels read from the files.
// Steps: stitch -> CAW copy + 4096 size patch + host (caw-setup, once) -> CAW job stitched-4096-wn2 (terrain from the PNG, our 459 lots
// injected, sea, routing rebuild, save) -> our injected lot files moved aside (CAW's own files win per lot id) -> world-pack pack
// -> optional install into <Documents>\Electronic Arts\The Sims 3\InstalledWorlds. Needs the sims3-modernization checkout beside this
// repo (S3M_ROOT), Node >= 22.18, Windows (CAW is a Windows tool), Create a World installed, and a quiet machine (no game running).
import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import { copyFileSync, existsSync, mkdirSync, readdirSync, readFileSync, renameSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { pathToFileURL } from 'node:url';
import { roadProblems } from './caw/road-geom.ts';
import { gateProblems, gridN, seamsOf, worldGateProblems } from './seam-roads.ts';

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
  const left = packJob(lastJobDir(JOB)!, out);
  if (o.install) {
    const dest = join(process.env.TS3_USER ?? join(homedir(), 'Documents', 'Electronic Arts', 'The Sims 3'), 'InstalledWorlds');
    mkdirSync(dest, { recursive: true });
    if (existsSync(join(dest, `${name}.world`)) && !o.force) throw new Error('already installed: use --force');
    copyFileSync(out, join(dest, `${name}.world`));
    console.log(`installed to ${dest}`);
  }
  return left;
}
// newest probe-out/caw/<job id>-<stamp> folder of a CAW job (caw-run.ts), or undefined
function lastJobDir(job: string): string | undefined {
  const base = join(ROOT, 'probe-out', 'caw');
  return existsSync(base) ? readdirSync(base).filter(d => new RegExp(`^${job}-\\d{8}-\\d{6}$`).test(d)).sort().map(d => join(base, d)).pop() : undefined;
}
const jobPassed = (dir: string | undefined) => !!dir && existsSync(join(dir, 'result.json')) && JSON.parse(readFileSync(join(dir, 'result.json'), 'utf8')).verdict === 'PASS';
function packJob(jobDir: string, out: string) {
  // CAW rewrote every lot under its own name; our injected copies would be duplicates of the same ids.
  const lots = join(jobDir, CAW_WORLD, 'Lots'), aside = join(jobDir, 'ours-replaced');
  mkdirSync(aside, { recursive: true });
  for (const f of readdirSync(lots).filter(isInjected)) renameSync(join(lots, f), join(aside, f));
  const left = readdirSync(lots).filter(f => /\.lot$/i.test(f)).length;
  if (left !== EXPECT.lots) throw new Error(`${left} lot files after CAW, expected ${EXPECT.lots}`);
  run('world-pack.ts', ['pack', join(jobDir, `${CAW_WORLD}.world`), out], 'pack');
  console.log(`built ${out} (${(statSync(out).size / 1048576).toFixed(0)} MB), ${left} lots`);
  return left;
}

// ---- slide-set: the AtlasSlide4096 world set for the sliding 4096 release (docs/067)
export const SLIDE = { set: 'AtlasSlide4096', job: 'slide-4096-roads', walkFillMax: 30 }; // walkFillMax: Rodney 2026-12-04, second land crossing for the sliding 4096 release set (x=2048 south seam)
export type SlideState = { job: boolean; cawPass: boolean; world: boolean; manifest: boolean; stale: number; routedPass: boolean; strip: boolean };
// The next step from what is on disk; caw-roads and caw-routing are CAW jobs the user runs (the command is printed).
export const slideStep = (s: SlideState) => !s.job ? 'plan' : !s.world && !s.cawPass ? 'caw-roads' : !s.world ? 'pack' : !s.manifest ? 'split'
  : s.stale && !s.routedPass ? 'caw-routing' : s.stale ? 'finish' : !s.strip ? 'strip' : 'check';
// --run-caw (Rodney 2026-12-04: the set build runs after the night's s3 chain, unattended, never beside a game run): waits until
// every s3 chain live at its start has ended and s3 track.ts shows no job, game or queue, then holds s3's chain-run.lock (the lock
// chain.ts takes before each queue) for the whole build, so no chain starts a game queue meanwhile; checks again before each CAW
// start (a game started by hand). shortcut: queue.ts started by hand ignores the lock; run it through chain.ts while this runs.
const S3M = resolve(process.env.S3M_ROOT ?? join(ROOT, '..', 'sims-3-modernization'));
const QDIR = process.env.TS3_QUEUE_DIR ? resolve(process.env.TS3_QUEUE_DIR) : join(S3M, 'probe-out', 'queue');
// s3 track.ts status text -> what is busy ('' = idle); the same reading as s3 chain.ts busyFrom
export const s3Busy = (status: string) => ['job', 'game', 'queues'].map(k => { const m = new RegExp(`^${k}:\\s+(.*)$`, 'm').exec(status); return !m ? `no "${k}:" line in track.ts status` : m[1].trim() !== '-' ? `${k} ${m[1].trim()}` : ''; }).filter(Boolean).join('; ');
const alive = (pid: number) => { try { process.kill(pid, 0); return true; } catch (e) { return (e as NodeJS.ErrnoException).code === 'EPERM'; } };
const liveChains = () => !existsSync(QDIR) ? [] : readdirSync(QDIR).filter(f => /^chain-.+\.json$/.test(f)).flatMap(f => {
  try { const c = JSON.parse(readFileSync(join(QDIR, f), 'utf8')); return !c.ended && !c.stopped && alive(c.pid) ? [String(c.name)] : []; } catch { return []; }
});
const takeLock = (d: string) => { // chain.ts protocol: a directory with the holder's pid; a dead holder's lock is taken over
  try { mkdirSync(d); } catch (e) {
    if ((e as NodeJS.ErrnoException).code !== 'EEXIST') throw e;
    try { const pid = Number(readFileSync(join(d, 'pid'), 'utf8').trim()); if (pid && alive(pid)) return false; } catch { return false; }
    rmSync(d, { recursive: true, force: true }); try { mkdirSync(d); } catch { return false; }
  }
  writeFileSync(join(d, 'pid'), String(process.pid)); return true;
};
async function waitQuiet(wr: { refuseIfBusy: () => void }, chainsBefore: string[] = []) {
  for (let n = 0; ; n++) {
    const chains = liveChains().filter(c => chainsBefore.includes(c)); let why = chains.length ? `chain(s) ${chains.join(', ')} still running` : '';
    if (!why) { const r = spawnSync(NODE, [join(S3M, 'tools', 'harness', 'track.ts'), 'status'], { cwd: S3M, encoding: 'utf8', windowsHide: true, timeout: 90000 }); why = r.status !== 0 ? `s3 track.ts status failed (${r.error?.message ?? `exit ${r.status}`})` : s3Busy(r.stdout); }
    if (!why) try { wr.refuseIfBusy(); } catch (e) { why = (e as Error).message; }
    if (!why) return;
    if (n % 20 === 0) console.log(`[${new Date().toLocaleTimeString()}] --run-caw waiting: ${why}`);
    await new Promise(r => setTimeout(r, 30000));
  }
}
async function slideSet(o: { root: string; staging: boolean; carry: string; work: string; runCaw?: boolean }) {
  const wr = await import(pathToFileURL(join(ROOT, 'tools', 'world-regions.ts')).href);
  if (o.runCaw) {
    const lock = join(QDIR, 'chain-run.lock'), before = liveChains();
    for (;;) { await waitQuiet(wr, before); if (takeLock(lock)) break; console.log('--run-caw: chain-run.lock held, waiting'); await new Promise(r => setTimeout(r, 30000)); }
    process.on('exit', () => { try { if (readFileSync(join(lock, 'pid'), 'utf8').trim() === String(process.pid)) rmSync(lock, { recursive: true, force: true }); } catch { /* gone */ } });
    console.log(`[${new Date().toLocaleTimeString()}] --run-caw: holding ${lock}`);
  } else if (!o.staging) wr.refuseIfBusy(); // every step writes; CAW or the game holds files open (a staging root the game never reads: split's own rule)
  const work = resolve(o.work), carry = resolve(o.carry), world = join(work, `${SLIDE.set}_4096.world`), jobFile = join(work, `${SLIDE.job}.json`);
  const mf = join(wr.NAMES.setDir(resolve(o.root), SLIDE.set), wr.NAMES.manifest(SLIDE.set)), routingId = `region-routing-${SLIDE.set}`;
  // the stitch's layout hash (grid.json, docs/065 §7.4): split writes it into the manifest, the last check refuses another
  const lh: string | undefined = existsSync(join(carry, 'grid.json')) ? JSON.parse(readFileSync(join(carry, 'grid.json'), 'utf8')).layoutHash : undefined;
  mkdirSync(work, { recursive: true });
  let finished = false, lastCaw = '';
  for (;;) {
    const m = existsSync(mf) ? wr.readManifest(mf) : undefined;
    // split never overwrites (docs/027 rule 8): a set split from an older world is moved aside by hand, never deleted here
    if (m && existsSync(world) && statSync(mf).mtimeMs < statSync(world).mtimeMs) throw new Error(`${mf} is older than ${world}: move the old set aside (its folder ${dirname(mf)} and ${wr.NAMES.worldsDir(resolve(o.root))}\${SLIDE.set}*.world), then run slide-set again`);
    const stale = m ? m.regions.filter((r: { routing: string; closed?: boolean }) => r.routing === 'stale' && !r.closed) : [];
    // a job from an older planner whose roads CAW would refuse (tools/caw/road-geom.ts) is planned again
    // ... or whose gate roads miss their junction's ports (seam-roads.ts G1; the 10:38 job of 2026-12-04 ended them at the centre)
    const jobOk = existsSync(jobFile) && ((j) => roadProblems(j.runs).length === 0 && j.runs.every((r: { steps: Record<string, unknown>[] }) => gateProblems(r.steps, seamsOf(gridN(4096, 2))).problems.length === 0))(JSON.parse(readFileSync(jobFile, 'utf8')));
    // only a roads run newer than the job counts: an older run laid an older plan (a re-planned job is run again)
    const cawDir = lastJobDir(SLIDE.job), cawNew = !!cawDir && jobOk && existsSync(join(cawDir, 'result.json')) && statSync(join(cawDir, 'result.json')).mtimeMs > statSync(jobFile).mtimeMs;
    const step = slideStep({ job: jobOk, cawPass: cawNew && jobPassed(cawDir), world: existsSync(world), manifest: !!m, stale: stale.length,
      // only a routing run after this split counts: an older run's routed-<file> copies are of an older set
      routedPass: !!m && jobPassed(lastJobDir(routingId)) && statSync(join(lastJobDir(routingId)!, 'result.json')).mtimeMs > statSync(mf).mtimeMs, strip: !!m && existsSync(join(dirname(mf), `${SLIDE.set}.strip.package`)) });
    console.log(`[${new Date().toLocaleTimeString()}] slide-set step: ${step}`);
    if (step === 'plan') {
      if (!existsSync(join(carry, 'lots.csv'))) throw new Error(`no stitch carry at ${carry}: run node tools/world-build.ts stitch first (or pass --carry)`);
      const sea = /sea level ([\d.]+) m/.exec(readFileSync(join(carry, 'report.txt'), 'utf8'))?.[1];
      if (!sea) throw new Error(`${join(carry, 'report.txt')}: no sea level line`);
      console.log(run('seam-roads.ts', ['plan', carry, '--sea', sea, '--out', work, '--template', join(ROOT, 'tools', 'caw', 'jobs', `${JOB}.json`), '--id', SLIDE.job, '--gates', '--walk-fill-max', String(SLIDE.walkFillMax)], 'seam roads'));
      // shortcut: 360 min is a guess for ~800 road/junction steps on top of the WN2 build (no timed road job yet); set it from the first run
      const job = JSON.parse(readFileSync(jobFile, 'utf8')); job.timeoutMin = 360; writeFileSync(jobFile, JSON.stringify(job, null, 2) + '\n');
    } else if (step === 'caw-roads' || step === 'caw-routing') {
      let f = jobFile, vars = ` --var carry=${carry}`, cawArgs = ['--var', `carry=${carry}`];
      if (step === 'caw-routing') {
        const rc = await import(pathToFileURL(join(ROOT, 'tools', 'caw', 'region-chain.ts')).href);
        f = join(work, `${routingId}.json`); vars = ''; cawArgs = [];
        writeFileSync(f, JSON.stringify(rc.routingJob(mf, m, stale), null, 1) + '\n');
      }
      if (o.runCaw) {
        if (step === lastCaw) throw new Error(`${step}: the CAW job ran but slide-set still asks for it (see probe-out/caw); stopping`);
        lastCaw = step; await waitQuiet(wr);
        console.log(`[${new Date().toLocaleTimeString()}] --run-caw: node tools/caw/caw-run.ts ${f}${vars}`);
        const r = spawnSync(NODE, [join(ROOT, 'tools', 'caw', 'caw-run.ts'), f, ...cawArgs], { cwd: ROOT, stdio: ['ignore', 'inherit', 'inherit'], windowsHide: true, timeout: 12 * 3600e3 });
        if (r.status !== 0) throw new Error(`caw-run ${f}: ${r.error?.message ?? `exit ${r.status}`}`);
        continue;
      }
      console.log(`CAW job ${f} (${step === 'caw-roads' ? 'terrain + lots + roads + whole-world routing, hours' : `${stale.length} regions, about 5 min each`}). Next, on a quiet machine:\n  node tools/caw/caw-run.ts ${f}${vars}\nthen run slide-set again.`);
      return;
    } else if (step === 'pack') packJob(lastJobDir(SLIDE.job)!, world);
    else if (step === 'split') {
      // gates first (split never overwrites, so a set split without its gate must be moved aside by hand): every seam junction joined on both sides
      const d = wr.readRegion(readFileSync(world)), g = d.roads ? worldGateProblems(d.roads, seamsOf(gridN(d.S, 2))) : { gates: 0, problems: [] };
      console.log(`gate check ${world}: ${g.gates} gate(s), ${g.problems.length} problem(s)`);
      if (!g.gates || g.problems.length) throw new Error(`gate check: ${g.gates ? g.problems.join('; ') : 'no junction on a seam'}; move ${world} aside and plan again (node tools/seam-roads.ts check <world> for detail)`);
      console.log(run('world-stitch.ts', ['split', world, '--set', SLIDE.set, '--root', resolve(o.root), ...(o.staging ? ['--staging'] : []), ...(lh ? ['--layout-hash', lh] : [])], 'split'));
      const gates = wr.readManifest(mf).seams.reduce((a: number, x: { gates: unknown[] }) => a + x.gates.length, 0);
      if (gates < 1) throw new Error(`split: ${mf} has 0 gates (the world had ${g.gates})`);
    }
    else if (step === 'finish') {
      if (finished) throw new Error(`regions still stale after finish: ${stale.map((r: { file: string }) => r.file).join(', ')}`);
      console.log(run('caw/region-chain.ts', ['finish', mf, '--routed', lastJobDir(routingId)!], 'finish')); finished = true;
    } else if (step === 'strip') console.log(run('strip-pack.ts', ['pack', mf], 'strip-pack'));
    else { console.log(run('world-stitch.ts', ['check', mf, ...(lh ? ['--layout', lh] : [])], 'check')); return; }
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
  // slide-set order: each state's next step, from nothing to the final check
  const st: SlideState = { job: false, cawPass: false, world: false, manifest: false, stale: 0, routedPass: false, strip: false };
  const seq = [{}, { job: true }, { cawPass: true }, { world: true }, { manifest: true, stale: 4 }, { routedPass: true }, { stale: 0 }, { strip: true }]
    .map(d => slideStep(Object.assign(st, d)));
  assert.deepEqual(seq, ['plan', 'caw-roads', 'pack', 'split', 'caw-routing', 'finish', 'strip', 'check']);
  assert.equal(slideStep({ ...st, world: true, cawPass: false }), 'check', 'a packed world does not need the roads job result again');
  assert.equal(slideStep({ ...st, stale: 1, routedPass: false }), 'caw-routing', 'a stale region after a new edit asks for routing again');
  // --run-caw reads s3 track.ts status like chain.ts busyFrom
  const ts = (j: string, g: string, q: string) => `job:      ${j}
game:     ${g}
queues:   ${q}
`;
  assert.equal(s3Busy(ts('-', '-', '-')), '');
  assert.equal(s3Busy(ts('-', 'TS3W.exe 4', 'a.json pid 9')), 'game TS3W.exe 4; queues a.json pid 9');
  assert.match(s3Busy('garbage'), /no "job:" line/);
  console.log('world-build self-check: PASS');
}

if (import.meta.main) {
  const { values: o, positionals: [cmd] } = parseArgs({ allowPositionals: true, options: {
    'self-check': { type: 'boolean' }, sources: { type: 'string', default: join(ROOT, 'game-copy', 'world-sources') }, sims3: { type: 'string' },
    caw: { type: 'string' }, name: { type: 'string' }, install: { type: 'boolean' }, force: { type: 'boolean' },
    root: { type: 'string' }, staging: { type: 'boolean' }, 'run-caw': { type: 'boolean' }, carry: { type: 'string', default: join(ROOT, 'game-copy', 'world-build', 'carry') },
    work: { type: 'string', default: join(ROOT, 'game-copy', 'slide-build') } } });
  try {
    if (o['self-check']) selfCheck();
    else if (cmd === 'check') process.exitCode = check(o.sources!, o.sims3) ? 0 : 1;
    else if (cmd === 'stitch') { mkdirSync(join(ROOT, 'game-copy', 'world-build'), { recursive: true }); stitch(o.sources!, o.sims3, join(ROOT, 'game-copy', 'world-build')); }
    else if (cmd === 'build') build({ name: o.name, sources: o.sources!, sims3: o.sims3, caw: o.caw, install: !!o.install, force: !!o.force });
    else if (cmd === 'slide-set') { if (!o.root) throw new Error('slide-set needs --root <Documents\\Electronic Arts\\The Sims 3, or a staging root with --staging>'); await slideSet({ root: o.root, staging: !!o.staging, runCaw: !!o['run-caw'], carry: o.carry!, work: o.work! }); }
    else throw new Error('usage: check | stitch | build | slide-set | --self-check (see the file header)');
  } catch (e) { console.error(String((e as Error).message ?? e)); process.exitCode = 1; }
}
