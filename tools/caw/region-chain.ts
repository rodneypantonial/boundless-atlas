// CAW region path (docs/047 §3.1 steps 1 and 4, package CW-2): open one region of an Atlas set in Create a World with its
// neighbours' far stand-ins (docs/041) in a layer of their own, and the chain after the creator saves it.
//   node tools/caw/region-chain.ts open <manifest> --region X,Z [--undo-limit N] [--test] [--bake] [--run]
//       Refuses a region check closes (run repair first) and a session whose last CAW save was not through post-save yet.
//       Copies the region into its session folder (<set>\caw\rXX_ZZ\), lists each neighbour's stand-in (fresh, stale, missing;
//       --bake runs tools/standin-bake.ts when that tool is in this checkout) and writes the CAW job: open the copy, layer
//       AtlasStandIns, every fresh stand-in placed at its neighbour's tile centre (outside the 0..grid square), then CAW stays
//       open for the creator (interactive). --test: the CW-2 CAW job instead (screenshot, clear the layer, save a test copy,
//       close). --run starts it through caw-run.ts (one CAW at a time, never beside the game); without it the command is printed.
//   node tools/caw/region-chain.ts post-save <manifest> --region X,Z [--saved <CAW save .world>] [--allow-no-lots] [--band 96] [--slope 0.5] [--dry-run]
//       After the creator's save: the stand-in layer file moved out of the save (refused when it holds the creator's lots or
//       objects), the save packed (world-pack.ts), no stand-in trace left in the result, the installed region backed up and
//       replaced, the region marked edited (rev + 1, routing stale), repair of the set, then one CAW routing job for every region
//       whose routing is stale (2048 m regions: 4,096 chunks, exact) and the stand-ins to rebake (their rev moved).
//   node tools/caw/region-chain.ts finish <manifest> --routed <routing job folder> [--allow-no-lots] [--bake] [--dry-run]
//       Each routed-<file> of that job packed, checked, installed (backup first) and restamped routing built (refused when its seam
//       rows moved); then the stand-ins that are not fresh.
//   node tools/caw/region-chain.ts --self-check      synthetic set: open job, post-save, finish, refusals; no CAW, no game
// Writes refuse while TS3W / TS3 / CAW / AtlasCawHost runs (world-regions.ts refuseIfBusy). Paths: world-regions.ts NAMES.
// Region files, saves and stand-ins hold the creator's or EA's data: they stay out of git (they live under Documents).
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, dirname, join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { pathToFileURL } from 'node:url';
import { NAMES, RULES, TEST, checkSet, edgesOf, findWorld, freshSet, readManifest, readRegion, repair, restampRegion, refuseIfBusy, standinTraces, type Manifest, type RegionEntry } from '../world-regions.ts';
import { parseLayerHeader, parseLayerObjects } from '../world-stitch.ts';
import { pack } from '../world-pack.ts';
import { stepsTsv, validateJob } from './caw-run.ts';
import { ROOT } from './caw-setup.ts';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', '..', 'sims-3-modernization'));
const load = (f: string) => import(pathToFileURL(join(S3M, 'tools', f)).href);
const wg = await load('world-gen.ts'), dbpf = await load('dbpf.ts');
const BAKE = join(ROOT, 'tools', 'standin-bake.ts');
const T_LAYERHDR = 0x03d86ea4, T_LAYEROBJ = 0x04a4d951;

type Region = { x: number; z: number };
const stamp = () => new Date().toISOString().replace(/[-:]/g, '').replace(/\..*/, '').replace('T', '-');
const stem = (file: string) => file.replace(/\.world$/i, '');
const find = (m: Manifest, x: number, z: number) => { const e = m.regions.find(r => r.x === x && r.z === z); if (!e) throw new Error(`no region ${x},${z} in set ${m.set}`); return e; };
export const parseRegion = (s: string | undefined): Region => { const m = /^(\d+),(\d+)$/.exec(s ?? ''); if (!m) throw new Error('--region X,Z (grid numbers, e.g. 1,0)'); return { x: +m[1], z: +m[2] }; };

// ---- pure: neighbours, stand-in names, keys and placement
export const neighbours = (m: Manifest, x: number, z: number) => m.regions.filter(e => (e.x !== x || e.z !== z) && Math.abs(e.x - x) <= 1 && Math.abs(e.z - z) <= 1);
// the stand-in's edge that faces the open region (standin-bake.ts --live-edge); a diagonal neighbour uses its x edge
export const liveEdge = (dx: number, dz: number) => (dx > 0 ? '-x' : dx < 0 ? '+x' : dz > 0 ? '-z' : '+z');
// the bake's model is anchor-local at the tile centre (standin-bake.ts header), so the object goes to the neighbour's centre in
// the open region's metres: outside 0..grid on at least one axis
export const anchor = (n: Region, at: Region, grid: number): [number, number] => [(n.x - at.x) * grid + grid / 2, (n.z - at.z) * grid + grid / 2];
// must equal standin-bake.ts ids(name).objk (checked by the self-check when that tool is in this checkout)
export const standinObjk = (name: string): bigint => dbpf.fnv64(`atlas:standin:${name}:objk`);
export type StandinState = { x: number; z: number; name: string; file: string; state: 'fresh' | 'stale' | 'missing'; older: string[] };
export function standinState(setDir: string, set: string, e: RegionEntry): StandinState {
  const name = NAMES.standinName(set, e.x, e.z, e.rev), dir = NAMES.standinsDir(setDir), file = join(dir, `${name}.package`);
  const older = existsSync(dir) ? readdirSync(dir).filter(f => { const m = NAMES.standinNameRe.exec(stem(f.replace(/\.package$/i, '.world'))); return !!m && m[1] === set && +m[2] === e.x && +m[3] === e.z && +m[4] !== e.rev; }) : [];
  return { x: e.x, z: e.z, name, file, state: existsSync(file) ? 'fresh' : older.length ? 'stale' : 'missing', older };
}
const bakeArgs = (src: string, s: StandinState, at: Region | null) =>
  [BAKE, 'bake', src, '--out', s.file, '--name', s.name, ...(at ? [`--live-edge=${liveEdge(s.x - at.x, s.z - at.z)}`] : [])];
function bake(mf: string, s: StandinState, e: RegionEntry, at: Region | null, log: string[]) {
  const args = bakeArgs(findWorld(mf, e.file).path, s, at);
  if (!existsSync(BAKE)) { log.push(`  bake ${s.name}: tools/standin-bake.ts is not in this checkout (docs/041 FT-1/FT-2 branch): node ${args.join(' ')}`); return; }
  mkdirSync(dirname(s.file), { recursive: true });
  execFileSync(process.execPath, args, { stdio: 'inherit', timeout: 300000 });
  log.push(`  baked ${s.name}`);
}

// ---- open
export type OpenOpts = { undoLimit?: number; test?: boolean; bake?: boolean; processes?: string[] };
export function openRegion(mf: string, at: Region, o: OpenOpts = {}) {
  const m = readManifest(mf), e = find(m, at.x, at.z), setDir = dirname(mf), log: string[] = [], G = m.gridM;
  const c = checkSet(mf), r = c.regions.find(q => q.x === at.x && q.z === at.z);
  if (c.refused) throw new Error(`set refused by check (docs/027): ${c.setErrors.join('; ')}`);
  if (r?.result === 'closed') throw new Error(`${e.file} is closed (${r.reasons.join('; ')}): run world-stitch.ts repair first`);
  const session = NAMES.sessionDir(setDir, at.x, at.z), copy = join(session, e.file);
  if (existsSync(join(session, stem(e.file)))) throw new Error(`${join(session, stem(e.file))} holds a CAW save that post-save has not taken yet: run post-save first (or move that folder away)`);
  refuseIfBusy(o.processes ?? TEST.processes); // writes into the set folder; CAW may hold the session copy open
  mkdirSync(session, { recursive: true });
  copyFileSync(findWorld(mf, e.file).path, copy);
  log.push(`${e.file} rev ${e.rev}: copied to ${copy}`);
  const states = neighbours(m, at.x, at.z).map(n => {
    let s = standinState(setDir, m.set, n);
    if (s.state !== 'fresh' && o.bake) { bake(mf, s, n, at, log); s = standinState(setDir, m.set, n); }
    log.push(`  neighbour ${n.file} rev ${n.rev}: stand-in ${s.state}${s.state === 'fresh' ? '' : ` (bake: node ${bakeArgs(findWorld(mf, n.file).path, s, at).join(' ')})`}`);
    return s;
  });
  const fresh = states.filter(s => s.state === 'fresh');
  if (!fresh.length) log.push('  no fresh stand-in: CAW opens the region alone (the creator works blind past the seams; repair still makes them match)');
  const steps: Record<string, unknown>[] = [
    { op: 'open', path: copy, timeoutS: 1800 }, { op: 'info', expect: { sizeX: G, sizeZ: G } },
    ...(o.undoLimit !== undefined ? [{ op: 'undo', undoLimit: o.undoLimit }] : []),
    ...(fresh.length ? [{ op: 'packages', dir: NAMES.standinsDir(setDir) }, { op: 'layer', name: NAMES.standinLayer },
      ...fresh.map(s => { const [x, z] = anchor(s, at, G); return { op: 'standin', instance: '0x' + standinObjk(s.name).toString(16).toUpperCase().padStart(16, '0'), x, z, name: `AtlasStandIn:${s.name}` }; })] : []),
    ...(o.test ? [{ op: 'wait', s: 5 }, { op: 'screenshot', path: '${out}/standins.png' }, { op: 'standin-clear', layer: NAMES.standinLayer, expect: { removed: fresh.length ? 1 : 0 } },
      { op: 'save', path: '${out}/test-' + e.file, timeoutS: 1800 }, { op: 'close' }] : []),
  ];
  const job = {
    id: `${o.test ? 'standin-test' : 'region-open'}-${m.set}-r${String(at.x).padStart(2, '0')}_${String(at.z).padStart(2, '0')}`,
    note: o.test ? `docs/047 CW-2 CAW job (I-047-3): region ${e.file} with ${fresh.length} neighbour stand-in(s) placed outside its square; judged by the placement read-back (posX/posZ), the picture, the layer delete and the save. Quiet machine.`
      : `docs/047 §3.1 step 1: region ${e.file} for the creator, neighbours as stand-ins in layer ${NAMES.standinLayer}. Save in CAW (File > Save, same path), close CAW, then: node tools/caw/region-chain.ts post-save ${mf} --region ${at.x},${at.z}`,
    readyTimeoutS: 300, timeoutMin: o.test ? 45 : 720, ...(o.test ? {} : { interactive: true }), runs: [{ steps }],
    ...(o.test ? { expect: { files: [{ path: '${out}/test-' + e.file, minBytes: 100000 }], maxPeakVirtMB: 3800 } } : {}),
  };
  const bad = validateJob(job as never); if (bad.length) throw new Error(`internal: the job does not validate: ${bad.join('; ')}`);
  const jobFile = join(session, o.test ? 'standin-test-job.json' : 'open-job.json');
  writeFileSync(jobFile, JSON.stringify(job, null, 1) + '\n');
  log.push(`job ${jobFile}: ${steps.length} steps${o.test ? '' : ', interactive'}; run: node tools/caw/caw-run.ts ${jobFile}`);
  return { job, jobFile, session, copy, states, log };
}

// ---- post-save
type LayerFile = { file: string; traces: string[]; creatorContent: string[] };
function layerFiles(saved: string): LayerFile[] {
  const dir = join(saved.replace(/\.world$/i, ''), 'Layers');
  return (existsSync(dir) ? readdirSync(dir).filter(f => /\.layer$/i.test(f)) : []).map(f => {
    const w = wg.readWorld(readFileSync(join(dir, f))), traces = standinTraces(w), creatorContent: string[] = [];
    if (traces.length) for (const r of w.res) {
      const b = w.body(r);
      if (r.type === T_LAYERHDR && parseLayerHeader(b).lots.length) creatorContent.push('lots');
      if (r.type === T_LAYEROBJ) { const other = parseLayerObjects(b).map(x => x.name).filter(n => !NAMES.standinObjRe.test(n)); if (other.length) creatorContent.push(`objects ${other.slice(0, 3).join(', ')}`); }
    }
    return { file: join(dir, f), traces, creatorContent };
  });
}

function install(mf: string, e: RegionEntry, data: Buffer, log: string[]) {
  const target = findWorld(mf, e.file).path, bdir = NAMES.backupDir(dirname(mf));
  mkdirSync(bdir, { recursive: true });
  if (existsSync(target)) { const b = join(bdir, `${stem(e.file)}.${stamp()}.world`); copyFileSync(target, b); log.push(`  backup ${b}`); }
  const tmp = `${target}.${process.pid}.tmp`; writeFileSync(tmp, data); renameSync(tmp, target); // readers never see half a file
  log.push(`  installed ${target} (${(data.length / 1048576).toFixed(1)} MB)`);
}
function packChecked(src: string, allowNoLots: boolean, log: string[]): Buffer {
  const p = pack(src, allowNoLots); log.push(...p.log.map(l => `  pack: ${l}`));
  const left = standinTraces(wg.readWorld(p.out));
  if (left.length) throw new Error(`the packed ${basename(src)} still carries stand-in traces (${left.join('; ')}): not installed. Remove the ${NAMES.standinLayer} layer in CAW and save again`);
  return p.out;
}
function routingJob(mf: string, m: Manifest, stale: RegionEntry[]) {
  const job = {
    id: `region-routing-${m.set}`,
    note: `docs/047 §3.4 per-region routing (2048 m: 4,096 chunks, exact): each stale region opened in stock CAW, routing rebuilt, saved as a CAW source world. Then: node tools/caw/region-chain.ts finish ${mf} --routed <this job's folder>. Quiet machine, about 5 min per region.`,
    readyTimeoutS: 300, timeoutMin: 100,
    copyFiles: stale.map(e => findWorld(mf, e.file).path.replaceAll('\\', '/')),
    runs: stale.map(e => ({ steps: [{ op: 'open', path: '${out}/' + e.file, timeoutS: 1800 }, { op: 'info', expect: { sizeX: m.gridM, sizeZ: m.gridM } },
      { op: 'routing', timeoutS: 1800, expect: { dirtyAfter: 0 } }, { op: 'save', path: '${out}/routed-' + e.file, timeoutS: 1800 }, { op: 'close' }] })),
    expect: { files: stale.map(e => ({ path: '${out}/routed-' + e.file, minBytes: 100000 })), maxPeakVirtMB: 3800 },
  };
  const bad = validateJob(job as never); if (bad.length) throw new Error(`internal: routing job does not validate: ${bad.join('; ')}`);
  return job;
}

export type PostOpts = { saved?: string; allowNoLots?: boolean; band?: number; slope?: number; dryRun?: boolean; processes?: string[] };
export function postSave(mf: string, at: Region, o: PostOpts = {}) {
  const log: string[] = [], m0 = readManifest(mf), e = find(m0, at.x, at.z), setDir = dirname(mf);
  const session = NAMES.sessionDir(setDir, at.x, at.z), saved = resolve(o.saved ?? join(session, e.file)), folder = saved.replace(/\.world$/i, '');
  if (!o.dryRun) refuseIfBusy(o.processes ?? TEST.processes);
  if (!existsSync(saved) || !existsSync(folder)) throw new Error(`no CAW save at ${saved} (a CAW save is <name>.world plus the folder <name>\\): did CAW save?`);
  // 1. the stand-in layer: one .layer file per layer; ours goes out whole, the creator's content never does
  const layers = layerFiles(saved), ours = layers.filter(l => l.traces.length);
  for (const l of ours) if (l.creatorContent.length) throw new Error(`${basename(l.file)}: the ${NAMES.standinLayer} layer holds the creator's ${l.creatorContent.join(' and ')}: move them to another layer in CAW, save, run post-save again`);
  const inMain = standinTraces(wg.readWorld(readFileSync(saved)));
  if (inMain.length) throw new Error(`${basename(saved)} itself carries stand-in traces (${inMain.join('; ')}): remove the layer in CAW and save again`);
  const removed = join(session, `removed-standins-${stamp()}`);
  log.push(ours.length ? `stand-in layer: ${ours.map(l => basename(l.file)).join(', ')} ${o.dryRun ? 'would move' : 'moved'} to ${removed}` : 'stand-in layer: none in the save (cleared in CAW, or opened without stand-ins)');
  if (o.dryRun) { log.push(`dry run: then pack ${saved}, install as ${findWorld(mf, e.file).path} (backup first), mark ${e.file} edited (rev ${e.rev + 1}, routing stale), repair the set, write the routing job, list stand-ins to rebake`); return { log, routingJobFile: null, rebake: [] as StandinState[] }; }
  if (ours.length) { mkdirSync(removed, { recursive: true }); for (const l of ours) renameSync(l.file, join(removed, basename(l.file))); }
  // 2. pack, check, install; 3. edited, repair
  install(mf, e, packChecked(saved, !!o.allowNoLots, log), log);
  const ed = restampRegion(mf, at.x, at.z, 'edited'); log.push(`${e.file}: rev ${ed.rev}, routing stale (edited in CAW)`);
  const r = repair(mf, { band: o.band, slope: o.slope, processes: o.processes });
  log.push(...r.log.map(l => `  repair: ${l}`));
  if (r.refused[`${at.x},${at.z}`]) throw new Error(`repair refused ${e.file}: ${r.refused[`${at.x},${at.z}`]} (the region stays closed; fix it in CAW and save again)`);
  // 4. routing for every stale region; 5. stand-ins whose rev moved
  const m = readManifest(mf), stale = m.regions.filter(x => x.routing === 'stale' && !x.closed);
  let routingJobFile: string | null = null;
  if (stale.length) {
    routingJobFile = join(setDir, 'caw', `routing-job-${stamp()}.json`);
    writeFileSync(routingJobFile, JSON.stringify(routingJob(mf, m, stale), null, 1) + '\n');
    log.push(`routing: ${stale.map(x => x.file).join(', ')} stale; CAW job ${routingJobFile} (node tools/caw/caw-run.ts ${routingJobFile}, then finish --routed <its folder>)`);
  }
  const rebake = m.regions.filter(x => x.rev !== m0.regions.find(y => y.x === x.x && y.z === x.z)?.rev).map(x => standinState(setDir, m.set, x)).filter(s => s.state !== 'fresh');
  for (const s of rebake) log.push(`stand-in ${s.name}: ${s.state}, rebake (node ${bakeArgs(findWorld(mf, NAMES.region(m.set, s.x, s.z)).path, s, null).join(' ')} --live-edge=<edge facing the region being edited>)`);
  return { log, routingJobFile, rebake };
}

// ---- finish
export type FinishOpts = { allowNoLots?: boolean; bake?: boolean; dryRun?: boolean; processes?: string[] };
export function finish(mf: string, routedDir: string, o: FinishOpts = {}) {
  const log: string[] = [], m = readManifest(mf), setDir = dirname(mf);
  if (!o.dryRun) refuseIfBusy(o.processes ?? TEST.processes);
  for (const e of m.regions.filter(x => x.routing === 'stale')) {
    const routed = join(routedDir, `routed-${e.file}`);
    if (!existsSync(routed)) { log.push(`${e.file}: no ${basename(routed)} in ${routedDir}: routing still stale`); continue; }
    if (o.dryRun) { log.push(`${e.file}: would pack ${routed}, install it (backup first) and mark routing built`); continue; }
    const out = packChecked(routed, !!o.allowNoLots, log), now = edgesOf(readRegion(out));
    const moved = (Object.keys(now) as (keyof typeof now)[]).filter(k => now[k].h !== e.edges[k].h);
    if (moved.length) throw new Error(`${basename(routed)}: seam rows ${moved.join(', ')} changed against the manifest: not installed (a routing save must not move heights; repair, then route again)`);
    install(mf, e, out, log);
    const s = restampRegion(mf, e.x, e.z, 'routed'); log.push(`${e.file}: rev ${s.rev}, routing ${s.routing}`);
  }
  const after = readManifest(mf), notFresh = after.regions.map(x => standinState(setDir, after.set, x)).filter(s => s.state !== 'fresh');
  for (const s of notFresh) {
    const e = find(after, s.x, s.z);
    if (o.bake && !o.dryRun) bake(mf, s, e, null, log);
    else log.push(`stand-in ${s.name}: ${s.state}`);
  }
  return { log, stale: after.regions.filter(x => x.routing === 'stale').map(x => x.file) };
}

// ---- self-check: synthetic 2 x 2 set on a 256 m grid (world-regions.ts freshSet), no CAW, no game
async function selfCheck() {
  RULES.mainM = 256; TEST.processes = [];
  const tmp = mkdtempSync(join(tmpdir(), 'atlas-chain-'));
  try {
    // pure parts
    assert.deepEqual(parseRegion('1,0'), { x: 1, z: 0 }); assert.throws(() => parseRegion('1;0')); assert.throws(() => parseRegion(undefined));
    assert.deepEqual([liveEdge(1, 0), liveEdge(-1, 0), liveEdge(0, 1), liveEdge(0, -1), liveEdge(1, 1)], ['-x', '+x', '-z', '+z', '-x']);
    assert.deepEqual(anchor({ x: 0, z: 0 }, { x: 1, z: 0 }, 2048), [-1024, 1024]); assert.deepEqual(anchor({ x: 2, z: 1 }, { x: 1, z: 0 }, 2048), [3072, 3072]);
    assert.equal(NAMES.standinName('Syn', 1, 0, 3), 'Syn-r01_00-rev3');
    assert.deepEqual(NAMES.standinNameRe.exec('Syn-r01_00-rev3')?.slice(1), ['Syn', '01', '00', '3']); assert.equal(NAMES.standinNameRe.exec('Syn-r1_00-rev3'), null);
    assert.ok(NAMES.standinObjRe.test('AtlasStandIn:Syn-r01_00-rev3') && !NAMES.standinObjRe.test('AtlasStandIns') && !NAMES.standinObjRe.test('xAtlasStandIn:'));
    assert.equal(standinObjk('Syn-r01_00-rev3'), dbpf.fnv64('atlas:standin:syn-r01_00-rev3:objk'));
    if (existsSync(BAKE)) assert.equal(standinObjk('Syn-r01_00-rev3'), (await import(pathToFileURL(BAKE).href)).ids('Syn-r01_00-rev3').objk, 'stand-in key = standin-bake.ts ids().objk');
    // open: job validates, neighbours listed, a fresh stand-in placed at its tile centre outside the square
    const s = freshSet(tmp), setDir = dirname(s.mf);
    mkdirSync(NAMES.standinsDir(setDir), { recursive: true });
    writeFileSync(join(NAMES.standinsDir(setDir), `${NAMES.standinName('Syn', 0, 0, 1)}.package`), dbpf.writePackage([]));
    writeFileSync(join(NAMES.standinsDir(setDir), `${NAMES.standinName('Syn', 1, 1, 0)}.package`), dbpf.writePackage([])); // an older rev of (1,1)
    let o = openRegion(s.mf, { x: 1, z: 0 });
    assert.equal(o.states.length, 3);
    assert.deepEqual(o.states.map(x => `${x.x},${x.z}:${x.state}`).sort(), ['0,0:fresh', '0,1:missing', '1,1:stale']);
    const steps = o.job.runs[0].steps as Record<string, unknown>[];
    const placed = steps.filter(x => x.op === 'standin');
    assert.equal(placed.length, 1); assert.deepEqual([placed[0].x, placed[0].z], [-128, 128]); assert.equal(placed[0].name, 'AtlasStandIn:Syn-r00_00-rev1');
    assert.ok(steps.some(x => x.op === 'layer' && x.name === 'AtlasStandIns') && steps.some(x => x.op === 'packages'));
    assert.equal(o.job.interactive, true); assert.ok(!stepsTsv(steps as never, {}, true).includes('close'));
    assert.ok(existsSync(o.copy) && existsSync(o.jobFile));
    const t = openRegion(s.mf, { x: 1, z: 0 }, { test: true, undoLimit: 3 });
    assert.ok(t.job.runs[0].steps.at(-1)!.op === 'close' && t.job.runs[0].steps.some(x => x.op === 'standin-clear') && t.job.runs[0].steps.some(x => x.op === 'undo' && x.undoLimit === 3));
    // stale: (1,1) rev 1 in the manifest, a rev 0 bake on disk
    assert.equal(standinState(setDir, 'Syn', readManifest(s.mf).regions.find(x => x.x === 1 && x.z === 1)!).state, 'stale');
    // post-save refusals: no CAW save yet; busy
    assert.throws(() => postSave(s.mf, { x: 1, z: 0 }), /no CAW save/);
    // a CAW save: the session copy as <name>.world, plus <name>\Layers (creator layer + our stand-in layer) and Lots
    const save = (layerName: string, objName: string, lots = 0) => {
      const folder = join(o.session, 'Syn_r01_00'), L = join(folder, 'Layers'); mkdirSync(L, { recursive: true }); mkdirSync(join(folder, 'Lots'), { recursive: true });
      const strb = (x: string) => Buffer.concat([Buffer.from([x.length, 0, 0, 0]), Buffer.from(x, 'utf16le')]);
      const hdr = Buffer.concat([Buffer.from([4, 0]), strb(layerName), Buffer.from([lots, 0, 0, 0]), ...Array.from({ length: lots }, () => Buffer.alloc(12))]);
      const obj = Buffer.concat([Buffer.from([1, 0, 0, 0]), Buffer.alloc(8, 7), strb(objName)]);
      writeFileSync(join(L, `${layerName}.layer`), dbpf.writePackage([{ type: T_LAYERHDR, group: 0, instance: 0x99n, data: hdr }, { type: T_LAYEROBJ, group: 0, instance: 0x99n, data: obj }]));
      return folder;
    };
    let folder = save('AtlasStandIns', 'AtlasStandIn:Syn-r00_00-rev1', 1);
    assert.throws(() => postSave(s.mf, { x: 1, z: 0 }, { allowNoLots: true }), /holds the creator's lots/);
    rmSync(folder, { recursive: true }); folder = save('AtlasStandIns', 'Tree01');
    assert.throws(() => postSave(s.mf, { x: 1, z: 0 }, { allowNoLots: true }), /holds the creator's objects Tree01/);
    rmSync(folder, { recursive: true }); folder = save('AtlasStandIns', 'AtlasStandIn:Syn-r00_00-rev1');
    assert.throws(() => openRegion(s.mf, { x: 1, z: 0 }), /post-save has not taken/);
    assert.throws(() => postSave(s.mf, { x: 1, z: 0 }, { allowNoLots: true, processes: ['CAW.exe'] }), /refusing while CAW.exe runs/);
    const dry = postSave(s.mf, { x: 1, z: 0 }, { allowNoLots: true, dryRun: true });
    assert.ok(dry.log[0].includes('would move') && existsSync(join(folder, 'Layers', 'AtlasStandIns.layer')), 'dry run moves nothing');
    // the creator's save: post-save strips our layer, packs, installs, marks edited, repairs, writes the routing job
    const before = readManifest(s.mf);
    const p = postSave(s.mf, { x: 1, z: 0 }, { allowNoLots: true, band: 4 });
    assert.ok(!existsSync(join(folder, 'Layers', 'AtlasStandIns.layer')) && readdirSync(o.session).some(f => f.startsWith('removed-standins-')), 'stand-in layer moved out of the save');
    const inst = wg.readWorld(readFileSync(s.f(1, 0)));
    assert.deepEqual(standinTraces(inst), [], 'installed region carries no stand-in trace');
    const after = readManifest(s.mf), e10 = after.regions.find(x => x.x === 1 && x.z === 0)!;
    assert.equal(e10.rev, before.regions.find(x => x.x === 1 && x.z === 0)!.rev + 1); assert.equal(e10.routing, 'stale');
    assert.ok(readdirSync(NAMES.backupDir(setDir)).some(f => f.startsWith('Syn_r01_00.')), 'backup written');
    assert.ok(p.routingJobFile && existsSync(p.routingJobFile));
    const rj = JSON.parse(readFileSync(p.routingJobFile!, 'utf8'));
    assert.deepEqual(validateJob(rj), []); assert.ok(rj.runs.some((r: { steps: { op: string }[] }) => r.steps.some(x => x.op === 'routing')));
    assert.ok(p.rebake.some(x => x.x === 1 && x.z === 0 && x.name === `Syn-r01_00-rev${e10.rev}`), 'the edited region\'s stand-in is listed for rebake at its new rev');
    assert.equal(checkSet(s.mf).regions.find(x => x.x === 1 && x.z === 0)!.result, 'ok');
    // finish: a routed save per stale region (here the installed file as a CAW source save with an empty folder)
    const routedDir = join(tmp, 'routed'); mkdirSync(routedDir);
    const fin0 = finish(s.mf, routedDir, { allowNoLots: true });
    assert.ok(fin0.stale.length > 0 && fin0.log.some(l => l.includes('routing still stale')));
    for (const f of fin0.stale) { const x = findWorld(s.mf, f).path; copyFileSync(x, join(routedDir, `routed-${f}`)); mkdirSync(join(routedDir, `routed-${stem(f)}`)); }
    const fin = finish(s.mf, routedDir, { allowNoLots: true });
    assert.deepEqual(fin.stale, []); assert.ok(readManifest(s.mf).regions.every(x => x.routing === 'built'));
    assert.equal(checkSet(s.mf).regions.filter(x => x.result === 'closed').length, 0);
    // a routed save whose seam rows moved is refused (repair first)
    restampRegion(s.mf, 1, 0, 'edited'); // stale again
    const installed = findWorld(s.mf, 'Syn_r01_00.world').path, keep = readFileSync(installed);
    const w = wg.readWorld(keep), hm = w.res.find((r: { type: number }) => r.type === wg.T.height);
    const b = Buffer.from(w.body(hm)); b.writeUInt16LE(b.readUInt16LE(20) + 500, 20); hm.data = b; delete hm.memSize; delete hm.raw; // corner sample: on two seams
    writeFileSync(join(routedDir, 'routed-Syn_r01_00.world'), dbpf.writePackage(w.res));
    assert.throws(() => finish(s.mf, routedDir, { allowNoLots: true }), /seam rows .* changed against the manifest: not installed/);
    assert.ok(readFileSync(installed).equals(keep), 'nothing installed on a refusal');
  } finally { rmSync(tmp, { recursive: true, force: true }); }
  console.log('region-chain self-check: OK');
}

async function main() {
  const { values: v, positionals: [cmd, mfArg] } = parseArgs({ allowPositionals: true, options: {
    'self-check': { type: 'boolean' }, region: { type: 'string' }, 'undo-limit': { type: 'string' }, test: { type: 'boolean' }, bake: { type: 'boolean' }, run: { type: 'boolean' },
    saved: { type: 'string' }, 'allow-no-lots': { type: 'boolean' }, band: { type: 'string' }, slope: { type: 'string' }, 'dry-run': { type: 'boolean' }, routed: { type: 'string' } } });
  if (v['self-check']) return await selfCheck();
  if (!cmd || !mfArg || !['open', 'post-save', 'finish'].includes(cmd)) { console.log('usage: node tools/caw/region-chain.ts open|post-save|finish <manifest> ... | --self-check (see the file header)'); process.exit(2); }
  const mf = resolve(mfArg), num = (s: string | undefined) => (s === undefined ? undefined : Number(s));
  let log: string[];
  if (cmd === 'open') {
    const o = openRegion(mf, parseRegion(v.region), { undoLimit: num(v['undo-limit']), test: v.test, bake: v.bake }); log = o.log;
    log.forEach(l => console.log(l));
    if (v.run) execFileSync(process.execPath, [join(ROOT, 'tools', 'caw', 'caw-run.ts'), o.jobFile], { stdio: 'inherit' });
    return;
  }
  if (cmd === 'post-save') log = postSave(mf, parseRegion(v.region), { saved: v.saved, allowNoLots: v['allow-no-lots'], band: num(v.band), slope: num(v.slope), dryRun: v['dry-run'] }).log;
  else { if (!v.routed) throw new Error('finish needs --routed <routing job folder>'); log = finish(mf, resolve(v.routed), { allowNoLots: v['allow-no-lots'], bake: v.bake, dryRun: v['dry-run'] }).log; }
  log.forEach(l => console.log(l));
}
if (process.argv[1] && resolve(process.argv[1]) === resolve(import.meta.filename)) main().catch(e => { console.error(`region-chain: ${(e as Error).message}`); process.exitCode = 1; });
