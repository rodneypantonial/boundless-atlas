// CAW test job runner (docs/009): starts the COPY of Create a World under AtlasCawHost.exe, feeds it scripted steps,
// watches the host log (steps, memory, dialogs, hang) and prints one verdict.
//   node tools/caw/caw-run.ts tools/caw/jobs/<job>.json [--dry-run] [--var name=value] [--beside-game]
//     (without --beside-game the runner refuses to start while TS3W.exe / TS3.exe is running)
//   node tools/caw/caw-run.ts --self-check        log parser (real host lines), job validation, verdicts, PNG writer; no CAW
// Job file:
//   { id, note?, readyTimeoutS?: 300, timeoutMin?: 30 (per CAW start), dismiss?: "<regex over dialog title + text>", cawArgs?: ["-l:en-US"], closeTimeoutS?: 60 (CAW exit after the close step; past it the host dumps and ends CAW, FAIL, later runs still run),
//     heightmaps?: [{ file, size, level?: 10652 }]     flat 16-bit grayscale PNGs written to the job folder before the first start
//     copyWorlds?: ["Sunset Valley_Lite"]              worlds copied from the CAW copy's UserToolData/Worlds into the job folder
//     copyFiles?: ["${regions}/Set.world"]             files or folders (variables expanded) copied into the job folder by name
//     b7?: { SizeList?, PaintIndex?, PhysicsRoot?, Verbose?: 0|1, UndoLimit?: strokes (0 off), UndoAboveM?: m (2048) }   load the CAW patch DLL (docs/032, node tools/caw/caw-b7.ts build)
//                                                      in every run with these switches; its log (runN-caw-b7.log) is judged too.
//                                                      The host loads it after the engine DLL and calls AtlasCawInit (harness path)
//     playerPath?: true                                with b7: the player path instead. The runner copies the CAW copy to
//                                                      <out>\caw-player (never into caw-copy), puts the DLL there as winmm.dll
//                                                      with atlascaw.ini beside it and runs from there: the loader maps it as the
//                                                      engine DLL's winmm before the engine's init, as for a player. Its log
//                                                      (atlascaw.log beside it) must say "init from first winmm call". Quiet machine
//     runs: [{ steps: [{ op, ...args, timeoutS?, expect?: { key: value } }] }]   one CAW start per run; a `close` step is added when missing
//     interactive?: true                               one run, no close step: after the steps CAW stays open for the creator and
//                                                      the run lasts until CAW exits (or timeoutMin). tools/caw/region-chain.ts open
//     expect?: { files?: [{ path, minBytes? }], maxPeakVirtMB?: n } }
//   Steps (AtlasCawHost.cs): new {image, heightScale?} | open {path} | save {path?} | info | layer (add a layer and make it active; lots need one) | lot {x, z, w?, h?, rot?, type?}
//     | undo {undoLimit?: -1..100, strokes?: 0..200} (terrain undo memory, docs/047 CW-1: limitNative = the native heightmap's
//       limit read back, deltaMB = private memory the strokes added) | sea {level} | camera {x, y, z, tx, ty, tz} | quadrants {step?} (heights per world quadrant) | seam {axis, at, from?, to?, d?}
//     | call {target: world|form|terrain, method, a0?, a1?...} | wait {s} | screenshot {path} | close
//     | road {path: "x,z;x,z;...", seg?: 32, junction?: start|end|both, junctionRot?, sidewalk?: 0|1} (CAW's road tool path;
//       detail pieces, joined, snapped, roads, junctions) | routing {force?} (Rebuild Routing Data; a save also rebuilds when routing is
//       dirty; refused on a world over 4096 m, docs/047 §1.4) | layer {name?} | packages {dir} (register a folder of .package files)
//     | standin {instance: OBJK hex, group?, x, z, y?, name?} (docs/041 far stand-in placed by CAW's object creator; posX/posZ read
//       back) | standin-clear {layer} (delete that layer by name; removed=1, or absent=1)
//   ${out} = the job folder (probe-out/caw/<id>-<stamp>/), ${caw} = the CAW copy, ${modernization} = the sims3-modernization
//   checkout (TS3_MODERNIZATION, default: the folder beside this repo); more with --var name=value. step.expect compares key=value pairs of the step's result.
// Verdicts: PASS; FAIL = CAW misbehaved (failed step, unexpected dialog, hang, crash, missed expectation); VOID = the harness
// could not measure (bad job, copy not valid, host missing, another CAW running, host never started). Exit code 0 / 1 / 2.
// Fail fast: an unexpected dialog, a step timeout or a failed step stops the run; whatever was started is killed with its tree.
// One CAW at a time: CAW itself holds a single-instance mutex, and the runner refuses to start beside a running one.
import { execFileSync, spawn } from 'node:child_process';
import { cpSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { join, resolve, sep } from 'node:path';
import { crc32, deflateSync, inflateSync } from 'node:zlib';
import { COPY, HOST_EXE, ROOT, buildHost, copyProblem, sha256 } from './caw-setup.ts';
import { B7_DLL, b7Ini, b7Judge, b7Problems } from './caw-b7.ts';

type Step = { op: string; timeoutS?: number; expect?: Record<string, string | number>; [k: string]: unknown };
type Job = {
  id: string; note?: string; readyTimeoutS?: number; timeoutMin?: number; dismiss?: string; cawArgs?: string[]; closeTimeoutS?: number; memVerdict?: boolean;
  heightmaps?: { file: string; size: number; level?: number }[]; copyWorlds?: string[]; copyFiles?: string[]; b7?: Record<string, number>; playerPath?: boolean; interactive?: boolean;
  runs: { steps: Step[]; before?: string[] }[]; // before: a command (argv, ${vars} expanded) run to completion before that CAW start, e.g. the lot injection between a save and the reopen expect?: { files?: { path: string; minBytes?: number }[]; maxPeakVirtMB?: number };
};
type Line = { at: string; kind: string; what: string; kv: Record<string, string> };
type RunLog = {
  started: boolean; readyMs: number | null; exitCode: number | null;
  steps: { n: number; op: string; ok: boolean | null; ms: number | null; detail: string }[];
  dialogs: { title: string; text: string; action: string; step: number }[];
  hang: { n: number; dump: string } | null; exceptions: string[]; crashes: string[];
  closeHang: { afterS: number; dump: string; at: string; game: boolean } | null;
  closeHelped: number; // times the host had to cancel the engine's blocked pipe listener to let CAW exit (docs/009 §10) // CAW's shutdown did not return after the close step; the host ended the process
  peak: { privMB: number; virtMB: number; wsMB: number };
stepMem: Record<number, { op: string; commitMB: number; freeMaxMBmin: number; privMB: number }>;
addr: { maxAppMB: number; highMB: number; freeTotalMBmin: number }; // address space: top of the user range, highest address in use, least total free (host mem lines)
};

const OPS: Record<string, string[]> = { new: ['image'], open: ['path'], save: [], info: [], layer: [], lot: ['x', 'z'], lots: ['csv'], road: ['path'], junction: ['x', 'z'], routing: [], call: ['target', 'method'], sea: ['level'], camera: ['x', 'y', 'z', 'tx', 'ty', 'tz'], quadrants: [], seam: ['axis', 'at'], undo: [], packages: ['dir'], standin: ['instance', 'x', 'z'], 'standin-clear': ['layer'], wait: ['s'], screenshot: ['path'], close: [] };

// ---- host log (pure) ----

// `<time> <kind> <what> key=value key="quoted \"value\""`
export function parseLine(line: string): Line | null {
  const m = /^(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}) (\w+) (\w+)((?: \w+=(?:"(?:[^"\\]|\\.)*"|[^\s"]*))*)\s*$/.exec(line);
  if (!m) return null;
  const kv: Record<string, string> = {};
  for (const p of m[4].matchAll(/ (\w+)=(?:"((?:[^"\\]|\\.)*)"|([^\s"]*))/g))
    kv[p[1]] = p[2] !== undefined ? p[2].replace(/\\(.)/g, (_, c) => (c === 'n' ? '\n' : c)) : p[3];
  return { at: m[1], kind: m[2], what: m[3], kv };
}

// key=value pairs inside a step's detail text ("sizeX=4096 sizeZ=4096 lots=0 ... file=C:\x y.world": the last value may hold spaces)
export function detailKv(detail: string): Record<string, string> {
  const out: Record<string, string> = {};
  const keys = [...detail.matchAll(/(?:^| )(\w+)=/g)];
  keys.forEach((k, i) => { const from = k.index! + k[0].length; out[k[1]] = detail.slice(from, i + 1 < keys.length ? keys[i + 1].index : undefined).trim(); });
  return out;
}

export function readRun(text: string): RunLog {
  const r: RunLog = { started: false, readyMs: null, exitCode: null, steps: [], dialogs: [], hang: null, closeHang: null, closeHelped: 0, exceptions: [], crashes: [], peak: { privMB: 0, virtMB: 0, wsMB: 0 }, stepMem: {}, addr: { maxAppMB: 0, highMB: 0, freeTotalMBmin: Infinity } };
  for (const raw of text.split(/\r?\n/)) {
    const l = parseLine(raw);
    if (!l) continue;
    const k = l.kv, key = `${l.kind} ${l.what}`;
    if (key === 'host start') r.started = true;
    else if (key === 'host ready') r.readyMs = Number(k.ms);
    else if (key === 'host exit') r.exitCode = Number(k.code);
    else if (key === 'step begin') r.steps.push({ n: Number(k.n), op: k.op, ok: null, ms: null, detail: '' });
    else if (key === 'step end') { const s = r.steps.find(x => x.n === Number(k.n)); if (s) { s.ok = k.ok === '1'; s.ms = Number(k.ms); s.detail = k.detail ?? ''; } }
    else if (l.kind === 'dialog') r.dialogs.push({ title: k.title ?? '', text: k.text ?? '', action: k.action, step: Number(k.step) });
    else if (l.kind === 'closehelp') r.closeHelped++;
    else if (l.kind === 'hang' && l.what === 'close') r.closeHang = { afterS: Number(k.afterS), game: Number(k.game) > 0, dump: k.dump ?? '', at: (k.stack ?? '').split('\n').map(x => x.trim().replace(/^at /, '').replace(/\(.*$/, '')).filter(Boolean).slice(0, 3).join(' < ') };
    else if (l.kind === 'hang') r.hang = { n: Number(k.n), dump: k.dump ?? '' };
    else if (l.kind === 'crash') r.crashes.push(`access violation (${k.access} ${k.target}) at ${k.module}${k.ui === '1' ? '' : ' off the UI thread'}${k.step !== '0' ? ` in step ${k.step}` : ''}${k.dump ? `, dump ${k.dump}` : ''}`);
    else if (l.kind === 'exception') r.exceptions.push(`${l.what}: ${(k.text ?? '').split('\n')[0]}`);
    else if (l.kind === 'mem') {
      r.peak.privMB = Math.max(r.peak.privMB, Number(k.privMB)); r.peak.wsMB = Math.max(r.peak.wsMB, Number(k.wsMB));
      r.peak.virtMB = Math.max(r.peak.virtMB, Number(k.virtMB), Number(k.peakVirtMB));
      if (k.maxAppMB !== undefined) { r.addr.maxAppMB = Math.max(r.addr.maxAppMB, Number(k.maxAppMB)); r.addr.highMB = Math.max(r.addr.highMB, Number(k.highMB)); r.addr.freeTotalMBmin = Math.min(r.addr.freeTotalMBmin, Number(k.freeTotalMB)); }
      const n = Number(k.step);
      if (k.commitMB !== undefined && n > 0) { // attributed to the step that was running at the sample
        const m = r.stepMem[n] ??= { op: r.steps.find(x => x.n === n)?.op ?? '', commitMB: 0, freeMaxMBmin: Infinity, privMB: 0 };
        m.commitMB = Math.max(m.commitMB, Number(k.commitMB)); m.freeMaxMBmin = Math.min(m.freeMaxMBmin, Number(k.freeMaxMB)); m.privMB = Math.max(m.privMB, Number(k.privMB));
      }
    }
  }
  return r;
}

// Dialogs with a known cause. verdict VOID = the machine or the harness, not a CAW result; the hint says what to do.
export const KNOWN_DIALOGS: { id: string; re: RegExp; verdict: 'FAIL' | 'VOID'; hint: string }[] = [
  { id: 'game-data-not-found', re: /game data was not found/i, verdict: 'VOID', hint: 'the registry value HKLM\\SOFTWARE\\WOW6432Node\\Sims\\The Sims 3 "Install Dir" names a folder without GameData (game moved?): set TS3_GAME_DIR to the real game folder (the host then overrides it in its own process), or repair the game registration' },
  { id: 'game-not-installed', re: /installed (game|copy of The Sims 3)[^|]*not (be )?found|could not find[^|]*The Sims 3/i, verdict: 'VOID', hint: 'CAW found no installed game in the registry' },
  { id: 'already-running', re: /already running/i, verdict: 'VOID', hint: 'another CAW holds the single-instance mutex' },
  { id: 'layer-save-swap', re: /Error saving layer[\s\S]*Old version restored/i, verdict: 'FAIL', hint: 'the finished temp file could not be moved over the old .layer file (docs/005 §2): something holds the old file open' },
  { id: 'caw-crashed', re: /has experienced a failure[\s\S]*Exception/i, verdict: 'FAIL', hint: 'CAW caught an exception in its main loop; the text names it' },
];
export const knownDialog = (title: string, text: string) => KNOWN_DIALOGS.find(k => k.re.test(`${title}\n${text}`));

// why the watcher stops a run early ('' = keep going); pure
export function stopReason(r: RunLog, s: { alive: boolean; ageS: number; readyTimeoutS: number; timeoutS: number }): string {
  const d = r.dialogs.find(x => x.action === 'none');
  if (d) { const k = knownDialog(d.title, d.text); return `unexpected dialog${k ? ` [${k.id}]` : ''} "${d.title}": ${d.text.slice(0, 300)}${k ? ` -- ${k.hint}` : ''}`; }
  if (r.hang) return `step ${r.hang.n} passed its time limit (hang dump: ${r.hang.dump || 'none'})`;
  if (!s.alive) return '';
  if (r.readyMs === null && s.ageS > s.readyTimeoutS) return `CAW main window not up after ${s.readyTimeoutS} s`;
  if (s.ageS > s.timeoutS) return `run passed its ${Math.round(s.timeoutS / 60)} min limit`;
  return '';
}

// ---- job (pure) ----

export function validateJob(j: Job): string[] {
  const e: string[] = [];
  if (!j || typeof j.id !== 'string' || !/^[\w-]+$/.test(j.id)) e.push('id: letters, digits, - and _ only');
  if (!Array.isArray(j?.runs) || !j.runs.length) return [...e, 'runs: at least one'];
  j.runs.forEach((run, ri) => {
    if (!Array.isArray(run.steps) || !run.steps.length) return e.push(`run ${ri + 1}: no steps`);
    if (run.before !== undefined && (!Array.isArray(run.before) || !run.before.length || run.before.some(x => typeof x !== 'string'))) e.push(`run ${ri + 1}: before must be a command as a list of strings`);
    run.steps.forEach((s, si) => {
      const where = `run ${ri + 1} step ${si + 1}`;
      if (!(s.op in OPS)) return e.push(`${where}: unknown op "${s.op}"`);
      for (const need of OPS[s.op]) if (s[need] === undefined) e.push(`${where} (${s.op}): "${need}" missing`);
      if (s.op === 'close' && si !== run.steps.length - 1) e.push(`${where}: close must be the last step`);
      for (const [k, v] of Object.entries(s)) if (k !== 'expect' && /[\t\r\n]/.test(String(v))) e.push(`${where}: tab or newline in "${k}"`);
    });
  });
  for (const h of j.heightmaps ?? []) if (!h.file || !(h.size > 0) || h.size % 256) e.push(`heightmap ${h.file}: size must be a multiple of 256`);
  if (j.dismiss) try { new RegExp(j.dismiss); } catch { e.push('dismiss: not a regex'); }
  if (j.playerPath !== undefined && (j.playerPath !== true || !j.b7)) e.push('playerPath: true, and only with b7');
  if (j.interactive !== undefined && (j.interactive !== true || j.runs.length !== 1 || j.runs[0].steps?.some?.(s => s.op === 'close'))) e.push('interactive: true, one run, no close step');
  // docs/047 §1.4 (H-3): CAW's routing build keeps 14 bits of the portal chunk; never rebuild routing above 4096 m in CAW
  j.runs.forEach((run, ri) => {
    if (!Array.isArray(run.steps)) return;
    const big = Math.max(0, ...(j.heightmaps ?? []).filter(h => run.steps.some(s => s.op === 'new' && String(s.image).endsWith(h.file))).map(h => h.size),
      ...run.steps.filter(s => s.op === 'info').flatMap(s => [Number(s.expect?.sizeX ?? 0), Number(s.expect?.sizeZ ?? 0)]));
    if (big > 4096 && run.steps.some(s => s.op === 'routing' && s.force === undefined)) e.push(`run ${ri + 1}: routing on a ${big} m world (over 4096 m the portal chunk wraps, docs/047 §1.4)`);
  });
  e.push(...b7Problems(j.b7 ?? {}));
  j.runs.forEach((run, ri) => run.steps.forEach((s, si) => {
    if (s.op === 'road' && !/^-?[\d.]+,-?[\d.]+(;-?[\d.]+,-?[\d.]+)+$/.test(String(s.path))) e.push(`run ${ri + 1} step ${si + 1} (road): path "x,z;x,z;..." with two points at least`);
    const whole = (k: string, lo: number, hi: number) => s[k] !== undefined && !(Number.isInteger(s[k]) && (s[k] as number) >= lo && (s[k] as number) <= hi) && e.push(`run ${ri + 1} step ${si + 1} (${s.op}): ${k} must be a whole number ${lo}..${hi}`);
    if (s.op === 'undo') { whole('undoLimit', -1, 100); whole('strokes', 0, 200); }
    if (s.op === 'road' && s.junction !== undefined && !['start', 'end', 'both'].includes(String(s.junction))) e.push(`run ${ri + 1} step ${si + 1} (road): junction start|end|both`);
  }));
  return e;
}

// job files write paths with / (no JSON escapes); a value that names a variable is a path and gets the platform separator
const expand = (v: unknown, vars: Record<string, string>) => { const s = String(v); return s.includes('${') ? s.replace(/\$\{(\w+)\}/g, (m, k) => vars[k] ?? m).replaceAll('/', sep) : s; };

// the step file the host reads: op<TAB>key=value...; a close step is added when the run has none
// lots {csv, status?: "keep", flatten?: 1, type?}: one lot step per row of a stitcher lot table (tools/world-stitch.ts lots.csv:
// x, z = the corner, rotation in radians, size_x / size_z, y = the lifted source height, used as the flatten height). Pure.
export function lotsFromCsv(text: string, s: Step): Step[] {
  const cells = (l: string) => [...l.matchAll(/(?:^|,)("(?:[^"]|"")*"|[^,]*)/g)].map(m => m[1].replace(/^"|"$/g, '').replace(/""/g, '"'));
  const rows = text.trim().split(/\r?\n/).map(cells), head = rows.shift() ?? [];
  const col = (r: string[], n: string) => { const i = head.indexOf(n); if (i < 0) throw new Error(`lot table has no column ${n}`); return r[i]; };
  return rows.filter(r => col(r, 'status') === (s.status ?? 'keep')).map(r => ({ op: 'lot', x: +col(r, 'x'), z: +col(r, 'z'), w: +col(r, 'size_x'), h: +col(r, 'size_z'), rot: +col(r, 'rotation'), skipRefused: 1,
    ...(s.flatten ? { flatten: +col(r, 'y') } : {}), ...(s.type ? { type: s.type } : {}) }));
}

export function stepsTsv(steps: Step[], vars: Record<string, string>, interactive = false): string {
  const all = steps.at(-1)?.op === 'close' || interactive ? steps : [...steps, { op: 'close' }];
  return all.map(s => [s.op, ...Object.entries(s).filter(([k]) => k !== 'op' && k !== 'expect').map(([k, v]) => `${k}=${expand(v, vars)}`)].join('\t')).join('\n') + '\n';
}

// screenshot files that are byte-identical although they are different steps: the pictures are not of what the job did
// (a window on top of CAW with a screen copy, or a frozen viewport). hashes: path -> content hash. Pure.
export function sameShots(hashes: Record<string, string>): string[] {
  const by: Record<string, string[]> = {};
  for (const [path, h] of Object.entries(hashes)) (by[h] ??= []).push(path);
  return Object.values(by).filter(g => g.length > 1).map(g => `${g.length} screenshots are identical (${g.map(x => x.split(/[\\/]/).pop()).join(', ')}): not pictures of the steps`);
}

// Address-space verdict (caw-mem-4096): PASS < 3.0 GB committed and largest free block >= 256 MB; WARN 3.0-3.5 GB; FAIL above, or on an out-of-memory error.
export function memVerdict(peakCommitMB: number, minFreeMaxMB: number, oom: boolean): 'PASS' | 'WARN' | 'FAIL' {
  if (oom || peakCommitMB > 3584) return 'FAIL';
  return peakCommitMB >= 3072 || minFreeMaxMB < 256 ? 'WARN' : 'PASS';
}
export function memSummary(runs: { stepMem: RunLog['stepMem']; addr?: RunLog['addr']; exceptions: string[]; dialogs: { text: string }[] }[]) {
  const per = runs.flatMap((r, i) => Object.entries(r.stepMem).map(([n, m]) => ({ run: i + 1, step: Number(n), ...m })));
  const peakCommitMB = Math.max(0, ...per.map(m => m.commitMB)), minFreeMaxMB = Math.min(Infinity, ...per.map(m => m.freeMaxMBmin));
  const oom = runs.some(r => [...r.exceptions, ...r.dialogs.map(d => d.text)].some(x => /out of memory|OutOfMemory/i.test(x)));
  const worst = per.reduce((a, m) => (m.commitMB > (a?.commitMB ?? -1) ? m : a), undefined as (typeof per)[number] | undefined);
  const ad = runs.map(r => r.addr).filter((x): x is RunLog['addr'] => !!x && x.maxAppMB > 0), maxAppMB = Math.max(0, ...ad.map(x => x.maxAppMB)), highMB = Math.max(0, ...ad.map(x => x.highMB)), minFreeTotalMB = ad.length ? Math.min(...ad.map(x => x.freeTotalMBmin)) : null;
  // Large Address Aware is in effect when the process may use addresses above 2 GB (a 4 GB range on a 64-bit Windows)
  const laa = maxAppMB ? (maxAppMB > 2048 ? 'LAA in effect (user range ' + maxAppMB + ' MB)' : 'NOT Large Address Aware (user range ' + maxAppMB + ' MB)') : 'unknown';
  // no mem sample at all (11-28: the sampler threw past 2 GB) is no measurement, not a PASS
  return { verdict: per.length || oom ? memVerdict(peakCommitMB, minFreeMaxMB, oom) : 'VOID' as const, peakCommitMB, minFreeMaxMB, minFreeTotalMB, highMB, maxAppMB, laa, oom, fixFirst: worst ? `run ${worst.run} step ${worst.step} (${worst.op})` : null, perStep: per };
}

export function judge(job: Job, runs: (RunLog & { stopped: string; processExit: number | null; b7Log?: string; b7Fail?: string })[], files: { path: string; bytes: number | null; minBytes?: number }[]): { verdict: 'PASS' | 'FAIL' | 'VOID'; why: string[] } {
  const why: string[] = [];
  if (runs.some(r => !r.started)) return { verdict: 'VOID', why: ['the host never started (no "host start" line): harness or .NET problem, not a CAW result'] };
  for (const r of runs) for (const d of r.dialogs) if (d.action === 'none' && knownDialog(d.title, d.text)?.verdict === 'VOID') { const k = knownDialog(d.title, d.text)!; return { verdict: 'VOID', why: [`dialog [${k.id}] "${d.text.slice(0, 200)}": ${k.hint}`] }; }
  // the host could not load the patch DLL or find AtlasCawInit: nothing about CAW was tested
  const b7f = job.b7 && runs.find(r => r.b7Fail);
  if (b7f) return { verdict: 'VOID', why: [`the host could not load the patch DLL (${b7f.b7Fail!.slice(0, 300)}): harness or build problem, not a CAW result`] };
  runs.forEach((r, ri) => {
    const tag = `run ${ri + 1}`, want = job.runs[ri].steps;
    if (r.stopped) why.push(`${tag}: ${r.stopped}`);
    for (const x of r.exceptions) why.push(`${tag}: exception ${x}`);
    if ((r.stopped || r.exitCode !== 0) && r.crashes.length) why.push(`${tag}: ${r.crashes[0]}`);
    for (const s of r.steps) if (s.ok === false) why.push(`${tag} step ${s.n} (${s.op}) failed: ${s.detail.slice(0, 400)}`);
    const open = r.steps.find(s => s.ok === null);
    if (open && !r.stopped) why.push(`${tag} step ${open.n} (${open.op}) never ended`);
    if (r.closeHang) why.push(`${tag}: CAW did not exit within ${r.closeHang.afterS} s after the close step and was ended by the host (in ${r.closeHang.at || 'unknown'}; the game was ${r.closeHang.game ? '' : 'not '}running; dump ${r.closeHang.dump || 'none'}). Steps and saves before it stand; later runs still ran`);
    else if (r.exitCode === null && !r.stopped) why.push(`${tag}: CAW died without a clean exit (process exit code ${r.processExit === null ? 'unknown' : '0x' + (r.processExit >>> 0).toString(16)})`);
    else if (r.exitCode !== null && r.exitCode !== 0) why.push(`${tag}: CAW exit code ${r.exitCode}`);
    want.forEach((w, si) => {
      const got = r.steps.find(s => s.n === si + 1);
      if (!got) { if (!why.length) why.push(`${tag} step ${si + 1} (${w.op}) did not run`); return; }
      const kv = detailKv(got.detail);
      for (const [k, v] of Object.entries(w.expect ?? {})) if (kv[k] !== String(v)) why.push(`${tag} step ${si + 1} (${w.op}): expected ${k}=${v}, got ${kv[k] ?? 'nothing'}`);
    });
    if (job.expect?.maxPeakVirtMB && r.peak.virtMB > job.expect.maxPeakVirtMB) why.push(`${tag}: peak address space ${r.peak.virtMB} MB over ${job.expect.maxPeakVirtMB} MB`);
    if (job.b7 && r.started) for (const w of b7Judge(r.b7Log ?? '', job.b7)) why.push(`${tag}: ${w}`);
    if (job.playerPath && r.started && !/caw-b7 \S+ start: init from first winmm call/.test(r.b7Log ?? '')) why.push(`${tag}: patch DLL: not on the player path (no "init from first winmm call" start line)`);
  });
  for (const f of files) {
    const min = f.minBytes ?? 1;
    if (f.bytes === null) why.push(`file missing: ${f.path}`); else if (f.bytes < min) why.push(`file too small: ${f.path} (${f.bytes} < ${min} bytes)`);
  }
  return { verdict: why.length ? 'FAIL' : 'PASS', why };
}

// ---- flat heightmap PNG (16-bit grayscale, the format of CAW's own flat maps; level 10652 is their sample value) ----

export function flatPng16(size: number, level = 10652): Buffer {
  const row = Buffer.alloc(1 + size * 2); // filter byte 0, then big-endian samples
  for (let x = 0; x < size; x++) row.writeUInt16BE(level, 1 + x * 2);
  const raw = Buffer.alloc(row.length * size);
  for (let y = 0; y < size; y++) row.copy(raw, y * row.length);
  const chunk = (type: string, data: Buffer) => {
    const body = Buffer.concat([Buffer.from(type, 'latin1'), data]), out = Buffer.alloc(body.length + 8);
    out.writeUInt32BE(data.length, 0); body.copy(out, 4); out.writeUInt32BE(crc32(body), body.length + 4);
    return out;
  };
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(size, 0); ihdr.writeUInt32BE(size, 4); ihdr[8] = 16; // depth 16, colour type 0, no interlace
  return Buffer.concat([Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]), chunk('IHDR', ihdr), chunk('IDAT', deflateSync(raw, { level: 1 })), chunk('IEND', Buffer.alloc(0))]);
}

// ---- running ----

const sleep = (ms: number) => new Promise(r => setTimeout(r, ms));
const stamp = () => { const d = new Date(), p = (n: number) => String(n).padStart(2, '0'); return `${d.getFullYear()}${p(d.getMonth() + 1)}${p(d.getDate())}-${p(d.getHours())}${p(d.getMinutes())}${p(d.getSeconds())}`; };
const running = (names: RegExp) => { try { return names.test(execFileSync('tasklist', ['/FO', 'CSV', '/NH'], { timeout: 30000 }).toString().replace(/"/g, '')); } catch { return false; } };
const cawRunning = () => running(/^(CAW|AtlasCawHost)\.exe/im);
const gameRunning = () => running(/^TS3W?\.exe/im);
const killTree = (pid: number) => { try { execFileSync('taskkill', ['/T', '/F', '/PID', String(pid)], { timeout: 30000, stdio: 'ignore' }); } catch { /* already gone */ } };

// top-level entries of a folder with size and mtime: the game's user folder must look the same after a CAW run
function dirState(dir: string): Record<string, string> {
  const out: Record<string, string> = {};
  if (existsSync(dir)) for (const f of readdirSync(dir)) { try { const s = statSync(join(dir, f)); out[f] = `${s.size}:${Math.round(s.mtimeMs)}`; } catch { /* locked */ } }
  return out;
}

// crash files written since the run began: our hang dumps, Windows local dumps, and anything CAW leaves in its user folder
function newDumps(out: string, since: number): string[] {
  const dirs = [out, join(process.env.LOCALAPPDATA ?? '', 'CrashDumps'), join(homedir(), 'Documents', 'Electronic Arts', 'The Sims 3 Create A World Tool')];
  const found: string[] = [];
  for (const d of dirs) if (d && existsSync(d)) for (const f of readdirSync(d)) {
    if (!/\.(dmp|mdmp)$|^xcpt/i.test(f) || (d !== out && !/caw|xcpt/i.test(f))) continue;
    try { if (statSync(join(d, f)).mtimeMs >= since) found.push(join(d, f)); } catch { /* gone */ }
  }
  return found;
}

// The game folder the host is told (it answers the engine's "Install Dir" read with it when the registry one is stale, and
// supplies the "ExePath" value Steam registrations lack). The registry is only read (32-bit view), never written.
export function gameDirOverride(registryDir: string | null, registryDirExists: boolean, candidates: string[], exists: (p: string) => boolean): { dir: string; problem: string } {
  if (registryDir && registryDirExists) return { dir: registryDir, problem: '' };
  const dir = candidates.find(c => c && exists(join(c, 'GameData')));
  if (dir) return { dir, problem: '' };
  return { dir: '', problem: `the registry "Install Dir" (${registryDir ?? 'missing'}) is not a game folder and no other was found: set TS3_GAME_DIR` };
}

export const regValue = (out: string, name: string) => new RegExp('^\\s*' + name + '\\s+REG_SZ\\s+(.+?)\\s*$', 'm').exec(out)?.[1] ?? null;
function registryGame(): string {
  try { return execFileSync('reg', ['query', 'HKLM\\SOFTWARE\\WOW6432Node\\Sims\\The Sims 3'], { timeout: 30000, stdio: ['ignore', 'pipe', 'ignore'] }).toString(); } catch { return ''; }
}

// The engine maps the registry "Locale" through a table of names like en-US and crashes at start-up on a name it does not
// know (null read at Sims3Common.dll+0x92F747, first live runs 2026-11-26). Steam writes en_US. CAW's own -l: argument wins
// over the registry, so the runner passes the hyphen form when the registry has the underscore form.
export const localeArg = (registryLocale: string | null, cawArgs: string[]) =>
  registryLocale && registryLocale.includes('_') && !cawArgs.some(a => a.toLowerCase().startsWith('-l:')) ? [`-l:${registryLocale.replace('_', '-')}`] : [];

async function runOnce(job: Job, ri: number, out: string, vars: Record<string, string>, gameDir: string, extraArgs: string[]) {
  const script = join(out, `run${ri + 1}-steps.tsv`), log = join(out, `run${ri + 1}-host.log`);
  const cawDir = job.playerPath ? join(out, 'caw-player') : COPY, b7Log = job.playerPath ? join(cawDir, 'atlascaw.log') : join(out, `run${ri + 1}-caw-b7.log`);
  if (job.playerPath) rmSync(b7Log, { force: true });
  writeFileSync(script, stepsTsv(job.runs[ri].steps, vars, job.interactive));
  // host options go through the environment: the engine reads the command line itself (AtlasCawHost.cs Main)
  const env = { ...process.env, ATLAS_CAW_CLOSE_TIMEOUT_S: String(job.closeTimeoutS ?? 60), ATLAS_CAW_SCRIPT: script, ATLAS_CAW_LOG: log, ATLAS_CAW_DISMISS: job.dismiss ?? '', ATLAS_CAW_GAME_DIR: gameDir,
    ...(job.b7 && !job.playerPath ? { ATLAS_CAW_B7_DLL: B7_DLL, ATLAS_CAW_B7_INI: join(out, 'atlascaw.ini'), ATLAS_CAW_B7_LOG: b7Log } : {}) };
  const t0 = Date.now();
  const child = spawn(join(cawDir, HOST_EXE), [...(job.cawArgs ?? []), ...extraArgs], { cwd: cawDir, stdio: 'ignore', env });
  let processExit: number | null = null, alive = true, stopped = '', shown = 0, gameSeen = gameRunning(), tick = 0;
  child.on('exit', code => { alive = false; processExit = code; });
  child.on('error', e => { alive = false; stopped = `could not start the host: ${e.message}`; });
  const read = () => readRun(existsSync(log) ? readFileSync(log, 'utf8') : '');
  let r = read();
  try {
    while (alive) {
      await sleep(1000);
      if (++tick % 10 === 0 && !gameSeen) gameSeen = gameRunning(); // a game that started beside this run goes into the result
      r = read();
      for (const s of r.steps.slice(shown)) { if (s.ok === null) break; shown++; console.log(`  run ${ri + 1} step ${s.n} ${s.op}: ${s.ok ? 'ok' : 'FAILED'} ${s.ms} ms  ${s.detail.slice(0, 200)}`); }
      stopped = stopped || stopReason(r, { alive, ageS: (Date.now() - t0) / 1000, readyTimeoutS: job.readyTimeoutS ?? 300, timeoutS: (job.timeoutMin ?? 30) * 60 });
      if (stopped) break;
    }
  } finally {
    if (alive && child.pid) killTree(child.pid); // whatever we started never outlives the run
  }
  await sleep(500);
  r = read();
  const b7Text = existsSync(b7Log) ? readFileSync(b7Log, 'utf8') : '';
  if (job.playerPath) writeFileSync(join(out, `run${ri + 1}-caw-b7.log`), b7Text);
  const b7Fail = /^.* b7 fail .*$/m.exec(existsSync(log) ? readFileSync(log, 'utf8') : '')?.[0];
  return { ...r, b7Log: b7Text, b7Fail, stopped: stopped || stopReason(r, { alive: false, ageS: 0, readyTimeoutS: 0, timeoutS: 0 }), processExit, gameSeen, seconds: Math.round((Date.now() - t0) / 1000), log, dumps: newDumps(out, t0) };
}

async function main(): Promise<void> {
  const argv = process.argv.slice(2);
  if (argv.includes('--self-check')) return selfCheck();
  const file = argv.find((a, i) => !a.startsWith('--') && argv[i - 1] !== '--var');
  if (!file) { console.log('usage: node tools/caw/caw-run.ts <job.json> [--dry-run] | --self-check'); process.exit(2); }
  const voided = (why: string): never => { console.log(`VOID: ${why}`); process.exit(2); };
  let job: Job;
  try { job = JSON.parse(readFileSync(file, 'utf8')); } catch (e) { return voided(`job file: ${(e as Error).message}`); }
  const errors = validateJob(job);
  if (errors.length) voided(`job ${file}: ${errors.join('; ')}`);
  const out = join(ROOT, 'probe-out', 'caw', `${job.id}-${stamp()}`);
  const vars: Record<string, string> = { out, caw: COPY, modernization: process.env.TS3_MODERNIZATION ?? join(ROOT, '..', 'sims-3-modernization'), atlas: ROOT };
  vars.carry ??= join(vars.modernization, 'game-copy', 'worlds', 'stitched');
  argv.forEach((a, i) => { const m = argv[i - 1] === '--var' && /^(\w+)=(.*)$/.exec(a); if (m) vars[m[1]] = m[2]; });
  try { for (const run of job.runs) run.steps = run.steps.flatMap(s => s.op === 'lots' ? lotsFromCsv(readFileSync(expand(s.csv, vars), 'utf8'), s) : [s]); }
  catch (e) { voided(`lots step: ${(e as Error).message}`); }
  if (argv.includes('--dry-run')) {
    job.runs.forEach((run, i) => console.log(`run ${i + 1}${job.interactive ? ' (interactive: CAW stays open for the creator)' : ''}:\n${stepsTsv(run.steps, vars, job.interactive).replace(/\t/g, '  ')}`));
    const missing = (job.copyFiles ?? []).map(f => expand(f, vars)).filter(f => !existsSync(f));
    job.runs.forEach((run, i) => { if (run.before) console.log(`run ${i + 1} first runs: ${run.before.map(x => expand(x, vars)).join(' ')}`); });
    console.log(`dry run: job ok, copy: ${copyProblem() || 'ok'}${job.b7 ? `, b7 ${JSON.stringify(job.b7)}${job.playerPath ? ' on the player path (copy to <out>\\caw-player, DLL beside CAW.exe as winmm.dll)' : ''}: DLL ${existsSync(B7_DLL) ? 'built' : 'NOT BUILT (node tools/caw/caw-b7.ts build)'}` : ''}${job.copyFiles ? `, copyFiles: ${missing.length ? `MISSING ${missing.join(', ')}` : 'all present'}` : ''}`);
    return;
  }
  const bad = copyProblem();
  if (bad) voided(bad);
  if (job.b7 && !existsSync(B7_DLL)) voided(`job sets b7 but ${B7_DLL} is not built (node tools/caw/caw-b7.ts build)`);
  try { console.log(buildHost()); } catch (e) { voided(`host build: ${(e as Error).message}`); }
  if (cawRunning()) voided('a CAW or AtlasCawHost process is already running (one CAW at a time)');
  // CAW and the game share the game's user folder, and game test jobs must not get a second engine beside them
  if (gameRunning() && !argv.includes('--beside-game')) voided('the game (TS3W.exe / TS3.exe) is running: wait for it, or pass --beside-game');
  const regOut = registryGame(), reg = regValue(regOut, 'Install Dir'), locale = localeArg(regValue(regOut, 'Locale'), job.cawArgs ?? []);
  if (locale.length) console.log(`  WARN: registry Locale ${regValue(regOut, 'Locale')} is not a name the engine knows; starting CAW with ${locale[0]}`);
  const game = gameDirOverride(reg, !!reg && existsSync(join(reg, 'GameData')), [process.env.TS3_GAME_DIR ?? '', process.env.TS3_BIN ? resolve(process.env.TS3_BIN, '..', '..') : '', 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\The Sims 3'], existsSync);
  if (game.problem) voided(game.problem);
  if (game.dir !== reg) console.log(`  WARN: the registry game folder (${reg ?? 'missing'}) has no GameData; the host overrides it with ${game.dir} in its own process`);
  mkdirSync(out, { recursive: true });
  for (const h of job.heightmaps ?? []) writeFileSync(join(out, h.file), flatPng16(h.size, h.level));
  if (job.b7) writeFileSync(join(out, 'atlascaw.ini'), b7Ini(job.b7));
  if (job.playerPath) {
    // a player's folder: the whole CAW copy (with the host built above), the DLL beside CAW.exe as winmm.dll, its ini beside it
    const t = Date.now(), pd = join(out, 'caw-player');
    cpSync(COPY, pd, { recursive: true });
    cpSync(B7_DLL, join(pd, 'winmm.dll'));
    writeFileSync(join(pd, 'atlascaw.ini'), b7Ini(job.b7!));
    console.log(`  player path: CAW copied to ${pd} with winmm.dll beside CAW.exe (${Date.now() - t} ms)`);
  }
  for (const f of job.copyFiles ?? []) {
    const src = expand(f, vars);
    if (!existsSync(src)) voided(`copyFiles: ${src} not found`);
    cpSync(src, join(out, src.split(/[\\/]/).pop()!), { recursive: true });
  }
  for (const w of job.copyWorlds ?? []) {
    const src = join(COPY, 'UserToolData', 'Worlds');
    for (const f of [w, `${w}.world`, `${w}.settings`]) if (existsSync(join(src, f))) cpSync(join(src, f), join(out, f), { recursive: true });
    if (!existsSync(join(out, `${w}.world`))) voided(`world ${w} not in ${src}`);
  }
  const gameDir = join(homedir(), 'Documents', 'Electronic Arts', 'The Sims 3'), before = dirState(gameDir);
  console.log(`job ${job.id}: ${job.runs.length} CAW start(s), output ${out}`);
  const runs = [];
  for (let i = 0; i < job.runs.length; i++) {
    const pre = job.runs[i].before?.map(x => expand(x, vars));
    if (pre) { console.log(`  before run ${i + 1}: ${pre.join(' ')}`); try { execFileSync(pre[0], pre.slice(1), { stdio: 'inherit', timeout: 1800000 }); } catch (e) { console.log(`  before run ${i + 1} failed: ${(e as Error).message}`); break; } }
    const r = await runOnce(job, i, out, vars, game.dir, locale);
    runs.push(r);
    console.log(`  run ${i + 1}: ${r.seconds} s, ready ${r.readyMs ?? '-'} ms, peak private ${r.peak.privMB} MB, peak address space ${r.peak.virtMB} MB, dialogs ${r.dialogs.length}${r.gameSeen ? ', the game ran beside it' : ''}${r.closeHelped ? `, exit needed the pipe-listener cancel (${r.closeHelped}x)` : ''}${r.stopped ? `, stopped: ${r.stopped}` : ''}`);
    // fail fast: no reopen after a failed create. A close hang is not that: the steps passed and the host ended CAW, so the
    // next run (the reopen) still runs and shows whether the save is good.
    if (r.stopped || (r.exitCode !== 0 && !r.closeHang) || r.steps.some(s => !s.ok)) break;
  }
  const files = (job.expect?.files ?? []).map(f => { const p = expand(f.path, vars); return { path: p, minBytes: f.minBytes, bytes: existsSync(p) ? statSync(p).size : null }; });
  const ran = { ...job, runs: job.runs.slice(0, runs.length) };
  const v = runs.length < job.runs.length && !judge(ran, runs, []).why.length ? { verdict: 'FAIL' as const, why: ['not every run started'] } : judge(ran, runs, files);
  const shots: Record<string, string> = {};
  for (const run of job.runs) for (const st of run.steps) if (st.op === 'screenshot') { const sp = expand(st.path, vars); if (existsSync(sp)) shots[sp] = sha256(readFileSync(sp)); }
  const same = sameShots(shots);
  if (same.length && v.verdict !== 'VOID') { v.verdict = 'FAIL'; v.why.push(...same); }
  const after = dirState(gameDir);
  const gameUserDirChanged = [...new Set([...Object.keys(before), ...Object.keys(after)])].filter(k => before[k] !== after[k]);
  writeFileSync(join(out, 'result.json'), JSON.stringify({ job: job.id, file: resolve(file), at: new Date().toString(), verdict: v.verdict, why: v.why, mem: job.memVerdict ? memSummary(runs) : undefined, files, gameUserDirChanged, runs }, null, 2));
  if (gameUserDirChanged.length) console.log(`  WARN: the game's user folder changed during the job: ${gameUserDirChanged.join(', ')}`);
  for (const r of runs) for (const d of r.dumps) console.log(`  dump: ${d}`);
  for (const w of v.why) console.log(`  ${w}`);
  if (job.memVerdict) { const m = memSummary(runs); console.log(`MEM ${m.verdict}: peak committed ${m.peakCommitMB} MB, min largest free block ${m.minFreeMaxMB} MB, min total free ${m.minFreeTotalMB} MB, highest address in use ${m.highMB} MB, ${m.laa}${m.oom ? ", out of memory" : ""}${m.verdict === "PASS" ? "" : `, fix first: ${m.fixFirst}`}`); }
  console.log(`${v.verdict}: ${job.id} (${join(out, 'result.json')})`);
  process.exit(v.verdict === 'PASS' ? 0 : v.verdict === 'FAIL' ? 1 : 2);
}

function selfCheck(): void {
  let fails = 0;
  const t = (name: string, ok: boolean) => { if (!ok) { fails++; console.log(`FAIL ${name}`); } };
  t('memVerdict', memVerdict(2900, 300, false) === 'PASS' && memVerdict(2900, 200, false) === 'WARN' && memVerdict(3100, 900, false) === 'WARN' && memVerdict(3584, 900, false) === 'WARN' && memVerdict(3585, 900, false) === 'FAIL' && memVerdict(1000, 900, true) === 'FAIL');
  const mm = readRun(['2026-11-27T21:50:20.000 host start version=1', '2026-11-27T21:50:21.000 step begin n=2 op=save', '2026-11-27T21:50:22.000 mem sample privMB=800 virtMB=1500 peakVirtMB=1500 wsMB=700 commitMB=1400 reserveMB=90 freeMaxMB=400 step=2', '2026-11-27T21:50:23.000 mem sample privMB=828 virtMB=1500 peakVirtMB=1500 wsMB=700 commitMB=1450 reserveMB=90 freeMaxMB=380 step=2'].join('\n'));
  const ad = readRun(['2026-11-27T21:50:20.000 host start version=1', '2026-11-27T21:50:22.000 mem sample privMB=800 virtMB=1500 peakVirtMB=1500 wsMB=700 commitMB=1400 reserveMB=90 freeMaxMB=400 freeTotalMB=2300 highMB=3100 maxAppMB=4095 step=0', '2026-11-27T21:50:23.000 mem sample privMB=800 virtMB=1500 peakVirtMB=1500 wsMB=700 commitMB=1400 reserveMB=90 freeMaxMB=400 freeTotalMB=2100 highMB=3300 maxAppMB=4095 step=0'].join(String.fromCharCode(10)));
  t('addrSpace', memSummary([ad]).laa.startsWith('LAA in effect') && memSummary([ad]).highMB === 3300 && memSummary([ad]).minFreeTotalMB === 2100 && memSummary([mm]).laa === 'unknown' && memSummary([{ stepMem: {}, exceptions: [], dialogs: [] }]).verdict === 'VOID');
  t('stepMem', mm.stepMem[2].commitMB === 1450 && mm.stepMem[2].freeMaxMBmin === 380 && mm.stepMem[2].op === 'save' && memSummary([mm]).verdict === 'PASS');
  // REAL_LINES
  const real = [
    '2026-11-26T15:00:00.000 host start version=1 pid=1 steps=2 dir="C:\\\\x y\\\\"',
    // from the first live start, 2026-11-26 (stale registry game folder)
    '2026-11-26T15:38:20.654 dialog open class=#32770 title="The Sims 3 Create a World Tool \u2013 Beta has experienced a failure!" text="OK | The Sims 3 game data was not found.  The Sims 3 Create a World Tool \u2013 Beta may not function properly. | " action=none step=0',
    // from the first passing smoke run, 2026-11-26
    '2026-11-26T15:50:13.901 gamedir exepath value="C:\\\\Program Files (x86)\\\\Steam\\\\steamapps\\\\common\\\\The Sims 3\\\\Game\\\\Bin\\\\TS3.exe"',
    '2026-11-26T15:50:17.412 host ready ms=4990 title="The Sims 3 Create a World Tool \u2013 Beta"',
    '2026-11-26T15:50:17.660 step begin n=1 op=open',
    '2026-11-26T15:50:21.120 step end n=1 op=open ok=1 ms=3460 detail="sizeX=2048 sizeZ=2048 seaLevel=28.07357 centerH=42.89246 lots=0 modified=False file=C:\\\\o\\\\Sunset Valley_Lite.world"',
    '2026-11-26T15:50:22.004 mem sample privMB=547 virtMB=1269 peakVirtMB=1269 wsMB=512 step=0',
    '2026-11-26T15:48:08.933 crash av n=1 at=0x1092F747 module=Sims3Common.dll+0x92F747 access=read target=0x00000000 thread=27384 ui=1 step=0 dump="C:\\\\o\\\\crash-av1.dmp" stack="   at System.Environment.get_StackTrace()\\n   at Sims3.CSHost.App.App3D_InitApp3D(String pName)"',
    '2026-11-26T15:50:30.511 host exit code=0 stepsDone=5 steps=5',
  ];
  const rr = readRun(real.slice(2).join('\n'));
  t('real run lines', rr.readyMs === 4990 && rr.steps[0].ok === true && rr.steps[0].ms === 3460 && detailKv(rr.steps[0].detail).sizeX === '2048' && detailKv(rr.steps[0].detail).file === 'C:\\o\\Sunset Valley_Lite.world' && rr.peak.virtMB === 1269 && rr.exitCode === 0 && rr.crashes[0].startsWith('access violation (read 0x00000000) at Sims3Common.dll+0x92F747'));
  t('real lines parse', real.every(l => parseLine(l) !== null));
  const gd = parseLine(real[1])!;
  t('known dialog: game data not found', knownDialog(gd.kv.title, gd.kv.text)?.id === 'game-data-not-found' && knownDialog('x', 'Something else') === undefined);
  t('known dialog: layer save', knownDialog('Error', 'Error saving layer "A".\nOld version restored')?.verdict === 'FAIL' && knownDialog('CAW', 'The Sims 3 Create a World Tool is already running.')?.id === 'already-running');
  const gdRun = readRun(real.slice(0, 2).join('\n'));
  t('game data dialog stops the run with the hint', stopReason(gdRun, { alive: true, ageS: 3, readyTimeoutS: 300, timeoutS: 600 }).includes('[game-data-not-found]'));
  t('game data dialog is VOID', judge({ id: 'x', runs: [{ steps: [{ op: 'info' }] }] }, [{ ...gdRun, stopped: 'x', processExit: null }], []).verdict === 'VOID');
  // reg query output of this machine, 2026-11-26 (paths shortened)
  const regOut = 'HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Sims\\The Sims 3\r\n    SKU    REG_DWORD    0x7\r\n    DisplayName    REG_SZ    The Sims 3\r\n    Locale    REG_SZ    en_US\r\n    Install Dir    REG_SZ    D:\\Lib\\common\\The Sims 3\\\r\n';
  t('reg values', regValue(regOut, 'Install Dir') === 'D:\\Lib\\common\\The Sims 3\\' && regValue(regOut, 'Locale') === 'en_US' && regValue(regOut, 'ExePath') === null && regValue(regOut, 'SKU') === null);
  t('locale arg', localeArg('en_US', [])[0] === '-l:en-US' && localeArg('en-US', []).length === 0 && localeArg('en_US', ['-L:fr-FR']).length === 0 && localeArg(null, []).length === 0);
  const has = (ok: string[]) => (p: string) => ok.includes(p);
  t('game dir: registry fine', gameDirOverride('D:\\g', true, ['C:\\g'], has([join('C:\\g', 'GameData')])).dir === 'D:\\g');
  t('game dir: stale registry', gameDirOverride('D:\\g', false, ['', 'C:\\g'], has([join('C:\\g', 'GameData')])).dir === 'C:\\g');
  t('game dir: nothing found', gameDirOverride(null, false, ['C:\\g'], has([])).problem.includes('TS3_GAME_DIR'));
  t('quoted value', parseLine(real[0])!.kv.dir === 'C:\\x y\\');
  t('not a host line', parseLine('random text') === null && parseLine('') === null);
  const q = parseLine('2026-11-26T15:00:01.000 dialog open class=#32770 title="Error" text="Error saving layer \\"A\\"\\nOld version restored | OK | " action=none step=3')!;
  t('dialog line', q.kind === 'dialog' && q.kv.class === '#32770' && q.kv.text.includes('"A"\nOld version') && q.kv.action === 'none');
  t('empty value', parseLine('2026-11-26T15:00:01.000 step end n=1 op=info ok=1 ms=0 detail=')!.kv.detail === '');
  const kv = detailKv('layers=4 sizeX=4096 sizeZ=4096 lots=0 modified=True file=C:\\a b\\W.world');
  t('detail kv', kv.sizeX === '4096' && kv.lots === '0' && kv.file === 'C:\\a b\\W.world' && kv.layers === '4');
  const log = (lines: string[]) => lines.map(l => `2026-11-26T15:00:00.000 ${l}`).join('\r\n');
  const good = readRun(log(['host start version=1 pid=1 steps=2', 'mem sample privMB=300 virtMB=900 peakVirtMB=1000 wsMB=280 step=0', 'host ready ms=20000 title=CAW',
    'step begin n=1 op=info', 'step end n=1 op=info ok=1 ms=3 detail="sizeX=4096 sizeZ=4096 lots=0"', 'step begin n=2 op=close', 'step end n=2 op=close ok=1 ms=0 detail=', 'host exit code=0 stepsDone=2 steps=2']));
  t('readRun', good.started && good.readyMs === 20000 && good.exitCode === 0 && good.steps.length === 2 && good.steps[0].ok === true && good.peak.virtMB === 1000 && good.peak.privMB === 300);
  const job: Job = { id: 'x', runs: [{ steps: [{ op: 'info', expect: { sizeX: 4096 } }] }], expect: { maxPeakVirtMB: 3800 } };
  const run = (r: RunLog, stopped = '', processExit: number | null = 0) => [{ ...r, stopped, processExit }];
  t('PASS', judge(job, run(good), [{ path: 'a', bytes: 5 }]).verdict === 'PASS');
  t('FAIL on expectation', judge({ ...job, runs: [{ steps: [{ op: 'info', expect: { sizeX: 2048 } }] }] }, run(good), []).why[0].includes('expected sizeX=2048, got 4096'));
  t('FAIL on missing file', judge(job, run(good), [{ path: 'a', bytes: null }]).verdict === 'FAIL');
  t('FAIL on small file', judge(job, run(good), [{ path: 'a', bytes: 5, minBytes: 10 }]).verdict === 'FAIL');
  t('FAIL on memory', judge({ ...job, expect: { maxPeakVirtMB: 999 } }, run(good), []).verdict === 'FAIL');
  const dlg = readRun(log(['host start version=1 pid=1 steps=1', 'host ready ms=1 title=CAW', 'step begin n=1 op=save', 'dialog open class=#32770 title=Error text="Error saving layer" action=none step=1']));
  t('dialog stops the run', stopReason(dlg, { alive: true, ageS: 5, readyTimeoutS: 300, timeoutS: 600 }).startsWith('unexpected dialog "Error"'));
  t('dismissed dialog does not', stopReason(readRun(log(['host start version=1', 'dialog open class=#32770 title=Info text=ok action=closed step=0'])), { alive: true, ageS: 5, readyTimeoutS: 300, timeoutS: 600 }) === '');
  t('FAIL on dialog', judge({ id: 'x', runs: [{ steps: [{ op: 'save' }] }] }, run(dlg, 'unexpected dialog "Error": Error saving layer', null), []).verdict === 'FAIL');
  const hang = readRun(log(['host start version=1', 'host ready ms=1 title=CAW', 'step begin n=1 op=new', 'hang step n=1 afterS=600 dump="C:\\\\o\\\\hang-step1.dmp" dumpOk=1']));
  t('hang stops the run', hang.hang?.dump === 'C:\\o\\hang-step1.dmp' && stopReason(hang, { alive: true, ageS: 5, readyTimeoutS: 300, timeoutS: 600 }).includes('time limit'));
  t('not ready stops the run', stopReason(readRun(log(['host start version=1'])), { alive: true, ageS: 301, readyTimeoutS: 300, timeoutS: 600 }).includes('not up'));
  t('run limit stops the run', stopReason(good, { alive: true, ageS: 601, readyTimeoutS: 300, timeoutS: 600 }).includes('10 min limit'));
  const crash = readRun(log(['host start version=1', 'host ready ms=1 title=CAW', 'step begin n=1 op=info']));
  const cj = judge({ id: 'x', runs: [{ steps: [{ op: 'info' }] }] }, run(crash, '', 0xc0000005 | 0), []);
  t('FAIL on crash', cj.verdict === 'FAIL' && cj.why.some(w => w.includes('0xc0000005')) && cj.why.some(w => w.includes('never ended')));
  // from the stand-in pipe test, 2026-11-26: the engine's wake-up went to the other holder, the cancel freed the exit
  const helped = readRun(['2026-11-26T17:21:33.906 step end n=3 op=close ok=1 ms=0 detail=""', '2026-11-26T17:21:34.509 testpipe connected n=1 ok=1 closing=1',
    '2026-11-26T17:21:39.792 closehelp cancel try=1 threads=2 pendingS=5 pipes="gameserver=listening launcherserver=absent"', '2026-11-26T17:21:39.956 host exit code=0 stepsDone=3 steps=3'].join('\n'));
  t('close help counted, exit clean', helped.closeHelped === 1 && helped.exitCode === 0 && helped.closeHang === null);
  // from the reproduced hang, 2026-11-26 (stack shortened)
  const realHang = readRun('2026-11-26T17:14:06.535 hang close afterS=60 uiThread=42752 game=0 dump="C:\\\\o\\\\hang-close.dmp" stack="   at Sims3.CSHost.App.App3D_ShutdownApp3D()\\n   at Sims3.CSHost.App.Shutdown()\\n   at WorldBuilderCS.WorldBuilderMainForm.Shutdown(Boolean bPromptSave)\\n"');
  t('real close hang line', realHang.closeHang?.at === 'Sims3.CSHost.App.App3D_ShutdownApp3D < Sims3.CSHost.App.Shutdown < WorldBuilderCS.WorldBuilderMainForm.Shutdown' && realHang.closeHang.game === false);
  const ch = readRun(log(['host start version=1', 'host ready ms=1 title=CAW', 'step begin n=1 op=close', 'step end n=1 op=close ok=1 ms=0 detail=', 'hang close afterS=60 uiThread=5 dump="C:\\\\o\\\\hang-close.dmp" stack="   at Sims3.CSHost.App.App3D_Shutdown()\\n   at Sims3.CSHost.App.Shutdown()\\n   at WorldBuilderCS.WorldBuilderMainForm.Shutdown(Boolean bPromptSave)\\n   at X.Main(String[] args)"']));
  const chj = judge({ id: 'x', runs: [{ steps: [{ op: 'close' }] }] }, run(ch, '', 1), []);
  t('close hang parsed', ch.closeHang?.afterS === 60 && ch.closeHang.dump === 'C:\\o\\hang-close.dmp' && ch.closeHang.at.startsWith('Sims3.CSHost.App.App3D_Shutdown < Sims3.CSHost.App.Shutdown') && ch.hang === null);
  t('close hang is FAIL with one reason, not a crash', chj.verdict === 'FAIL' && chj.why.length === 1 && chj.why[0].includes('did not exit within 60 s'));
  t('close hang does not stop the run early', stopReason(ch, { alive: true, ageS: 5, readyTimeoutS: 300, timeoutS: 600 }) === '');
  t('identical screenshots', sameShots({ 'C:\\o\\q1.png': 'a', 'C:\\o\\q2.png': 'a', 'C:\\o\\q3.png': 'b' })[0] === '2 screenshots are identical (q1.png, q2.png): not pictures of the steps' && sameShots({ a: '1', b: '2' }).length === 0);
  t('VOID when the host never started', judge(job, run(readRun('')), []).verdict === 'VOID');
  t('FAIL on failed step', judge(job, run(readRun(log(['host start version=1', 'step begin n=1 op=info', 'step end n=1 op=info ok=0 ms=1 detail="world=none"', 'host exit code=0']))), []).why[0].includes('failed: world=none'));
  t('validate ok', validateJob(job).length === 0);
  t('validate errors', validateJob({ id: 'a b', runs: [{ steps: [{ op: 'nope' }, { op: 'close' }, { op: 'open' }, { op: 'lot', x: 1, z: 'a\tb' }] }], heightmaps: [{ file: 'f.png', size: 1000 }], dismiss: '(' }).length === 7);
  { const l = lotsFromCsv('world,x,y,z,rotation,size_x,size_z,status\n"a","1.5","40","2","0.5","20","30","keep"\r\n"b, c","3","9","4","0","64","64","drop-seam"\n', { op: 'lots', flatten: 1 });
    t('lots from csv', l.length === 1 && l[0].x === 1.5 && l[0].z === 2 && l[0].w === 20 && l[0].h === 30 && l[0].rot === 0.5 && l[0].flatten === 40
      && lotsFromCsv('x,status\n1,drop-high', { op: 'lots' }).length === 0); }
  t('validate no runs', validateJob({ id: 'a', runs: [] }).length === 1);
  t('validate road and b7', validateJob({ id: 'a', runs: [{ steps: [{ op: 'road', path: '10,20;30.5,40' }, { op: 'routing' }] }], b7: { PaintIndex: 1, SizeList: 0 } }).length === 0
    && validateJob({ id: 'a', runs: [{ steps: [{ op: 'road', path: '10,20' }, { op: 'road', path: '1,2;3,4', junction: 'middle' }] }], b7: { Paint: 1, SizeList: 2 } }).length === 4);
  const b7good = '2026-11-26T10:00:00.000 caw-b7 0.2.0-caw-b7 start: init from AtlasCawInit (harness path), process AtlasCawHost.exe, ini x, switches read back SizeList=0 PaintIndex=1 PhysicsRoot=0 Verbose=0, winmm forwards 193 of 193\n2026-11-26T10:00:00.010 w8192 caw PaintIndex: 7 of 7 sites installed';
  t('b7 host load failure is VOID', judge({ ...job, b7: { PaintIndex: 1 } }, [{ ...good, stopped: '', processExit: 0, b7Log: '', b7Fail: '2026-11-26T10:00:00.000 b7 fail path=x ms=1 error=126 init=0' }], []).verdict === 'VOID');
  t('validate playerPath', validateJob({ id: 'a', runs: [{ steps: [{ op: 'routing' }] }], b7: { PaintIndex: 1 }, playerPath: true }).length === 0
    && validateJob({ id: 'a', runs: [{ steps: [{ op: 'routing' }] }], playerPath: true }).length === 1);
  t('playerPath needs the first-winmm-call start line', judge({ ...job, b7: { PaintIndex: 1 }, playerPath: true }, [{ ...good, stopped: '', processExit: 0, b7Log: b7good }], []).why.some(w => w.includes('not on the player path'))
    && judge({ ...job, b7: { PaintIndex: 1 }, playerPath: true }, [{ ...good, stopped: '', processExit: 0, b7Log: b7good.replace('start: init from AtlasCawInit (harness path)', 'start: init from first winmm call (timeGetTime)') }], []).verdict === 'PASS');
  t('b7 judged per run', judge({ ...job, b7: { PaintIndex: 1 } }, [{ ...good, stopped: '', processExit: 0, b7Log: b7good }], []).verdict === 'PASS'
    && judge({ ...job, b7: { PaintIndex: 1 } }, [{ ...good, stopped: '', processExit: 0, b7Log: '' }], []).why[0] === 'run 1: patch DLL: no start line in its log (not loaded?)'
    && judge({ ...job, b7: { PaintIndex: 1, PhysicsRoot: 1 } }, [{ ...good, stopped: '', processExit: 0, b7Log: b7good }], []).why[0].includes('PhysicsRoot read back 0, job set 1'));
  t('validate undo', validateJob({ id: 'a', runs: [{ steps: [{ op: 'undo', undoLimit: 10, strokes: 20 }] }], b7: { UndoLimit: 3 } }).length === 0
    && validateJob({ id: 'a', runs: [{ steps: [{ op: 'undo', undoLimit: 1.5, strokes: 900 }] }], b7: { UndoLimit: -2 } }).length === 3);
  const undo = readRun(log(['host start version=1', 'host ready ms=1 title=CAW', 'step begin n=1 op=undo', 'step end n=1 op=undo ok=1 ms=900 detail="limitNative=3 samples=4097x4097 strokes=20 privBeforeMB=900 privAfterMB=1102 deltaMB=202 virtMB=1700 peakVirtMB=1710"']));
  t('undo detail', detailKv(undo.steps[0].detail).limitNative === '3' && detailKv(undo.steps[0].detail).deltaMB === '202' && detailKv(undo.steps[0].detail).samples === '4097x4097');
  t('validate interactive', validateJob({ id: 'a', interactive: true, runs: [{ steps: [{ op: 'open', path: 'x' }, { op: 'standin', instance: '0x1', x: -1024, z: 1024 }] }] }).length === 0
    && validateJob({ id: 'a', interactive: true, runs: [{ steps: [{ op: 'close' }] }, { steps: [{ op: 'info' }] }] }).length === 1
    && stepsTsv([{ op: 'info' }], {}, true) === 'info\n');
  t('validate routing size rule', !!validateJob({ id: 'a', heightmaps: [{ file: 'f8.png', size: 8192 }], runs: [{ steps: [{ op: 'new', image: '${out}/f8.png' }, { op: 'routing' }] }] })[0]?.includes('8192 m world')
    && validateJob({ id: 'a', runs: [{ steps: [{ op: 'open', path: 'x' }, { op: 'info', expect: { sizeX: 8192 } }, { op: 'routing' }] }] }).length === 1
    && validateJob({ id: 'a', runs: [{ steps: [{ op: 'open', path: 'x' }, { op: 'info', expect: { sizeX: 4096 } }, { op: 'routing' }] }] }).length === 0
    && validateJob({ id: 'a', runs: [{ steps: [{ op: 'open', path: 'x' }, { op: 'info', expect: { sizeX: 8192 } }, { op: 'routing', force: 1 }] }] }).length === 0);
  const placed = readRun(log(['host start version=1', 'host ready ms=1 title=CAW', 'step begin n=1 op=standin', 'step end n=1 op=standin ok=1 ms=12 detail="created=1 posX=-1024.0 posZ=1024.0 instance=0x00000000000000AB"']));
  t('standin detail', detailKv(placed.steps[0].detail).posX === '-1024.0' && detailKv(placed.steps[0].detail).instance === '0x00000000000000AB');
  const road = readRun(log(['host start version=1', 'host ready ms=1 title=CAW', 'step begin n=1 op=road', 'step end n=1 op=road ok=1 ms=40 detail="pieces=94 joined=93 junctionsMade=1 snapped=1 lengthM=3000 roads=94 junctions=1"']));
  t('road detail', detailKv(road.steps[0].detail).pieces === '94' && detailKv(road.steps[0].detail).junctions === '1');
  const tsv = stepsTsv([{ op: 'new', image: '${out}/f.png', timeoutS: 900, expect: { sizeX: 1 } }], { out: 'C:\\o' });
  t('steps tsv', tsv === 'new\timage=C:\\o' + sep + 'f.png\ttimeoutS=900\nclose\n' && stepsTsv([{ op: 'close' }], {}) === 'close\n');
  const png = flatPng16(32, 10652), idat = png.indexOf('IDAT');
  const raw = inflateSync(png.subarray(idat + 4, idat + 4 + png.readUInt32BE(idat - 4)));
  t('png header', png.readUInt32BE(16) === 32 && png.readUInt32BE(20) === 32 && png[24] === 16 && png[25] === 0 && png.subarray(1, 4).toString() === 'PNG');
  t('png samples', raw.length === 32 * 65 && raw[0] === 0 && raw.readUInt16BE(1) === 10652 && raw.readUInt16BE(raw.length - 2) === 10652);
  t('png crc', png.readUInt32BE(29) === crc32(png.subarray(12, 29)));
  for (const f of readdirSync(join(import.meta.dirname, 'jobs')).filter(x => x.endsWith('.json'))) {
    const e = validateJob(JSON.parse(readFileSync(join(import.meta.dirname, 'jobs', f), 'utf8')));
    t(`job file ${f}: ${e.join('; ')}`, e.length === 0);
  }
  console.log(fails ? `self-check: ${fails} FAILED` : 'self-check: ok (caw-run)');
  process.exit(fails ? 1 : 0);
}

if (process.argv[1] && resolve(process.argv[1]) === import.meta.filename) await main();
