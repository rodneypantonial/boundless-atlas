// Run an ASI's rundll32 self-check export on a temp copy and print the log lines that matter.
//   node tools/asi-selfcheck.ts <atlas.asi or build folder>... [--export AtlasRebaseSelfCheck] [--timeout 180] [--grep "self-check: |run 3"]
//   node tools/asi-selfcheck.ts --self-check     argument parsing and failure detection on sample logs
// Replaces the inline bash loop (rm/cd/$(...)) that needed a permission prompt each time. Never touches the source folder.
// Exports of native/atlas (extern "C" void CALLBACK, run as rundll32 atlas.asi,<name>):
const EXPORTS = ['AtlasRebaseSelfCheck (default)', 'AtlasSelfCheck', 'AtlasSelfCheck8192', 'AtlasSelfCheckConfigProbe', 'AtlasSelfCheckHouseboat',
  'AtlasSelfCheckOopD2', 'AtlasSelfCheckOopD6', 'AtlasSelfCheckPhysics', 'AtlasSelfCheckReady', 'AtlasSelfCheckRings', 'AtlasSelfCheckSceneBox',
  'AtlasBornSelfCheck', 'AtlasLoaderASelfCheck', 'AtlasReaderSelfCheck', 'AtlasCawSelfCheck (CAW dll)'];
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { copyFileSync, existsSync, mkdtempSync, readFileSync, rmSync, statSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, join } from 'node:path';
import assert from 'node:assert';

export type Opts = { paths: string[]; exp: string; timeout: number; grep: RegExp };

export function parseArgs(argv: string[]): Opts {
  const o: Opts = { paths: [], exp: 'AtlasRebaseSelfCheck', timeout: 180, grep: /self-check: |run 3/ };
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    const val = () => { if (i + 1 >= argv.length) throw new Error(`${a} needs a value`); return argv[++i]; };
    if (a === '--export') o.exp = val();
    else if (a === '--timeout') { o.timeout = Number(val()); if (!(o.timeout > 0)) throw new Error('--timeout must be > 0'); }
    else if (a === '--grep') o.grep = new RegExp(val());
    else if (a.startsWith('--')) throw new Error(`unknown option ${a}`);
    else o.paths.push(a);
  }
  if (!/^\w+$/.test(o.exp)) throw new Error('--export must be a plain name');
  return o;
}

// A log reports a failure when a self-check line says FAIL, a stand-down line fired, or a count line has failed > 0.
export function failures(log: string): string[] {
  return log.split(/\r?\n/).filter(l => /self-check[^\n]*\bFAIL\b|SKIP self-check failed|\b[1-9]\d* failed\b/.test(l));
}

function resolveAsi(p: string): string {
  const f = statSync(p).isDirectory() ? join(p, 'atlas.asi') : p;
  if (!existsSync(f)) throw new Error(`no atlas.asi at ${f}`);
  return f;
}

function run(p: string, o: Opts): boolean {
  const src = resolveAsi(p);
  const dir = mkdtempSync(join(tmpdir(), 'asi-selfcheck-'));
  let bad = false;
  try {
    copyFileSync(src, join(dir, 'atlas.asi'));
    try {
      execFileSync('C:\\Windows\\SysWOW64\\rundll32.exe', [`atlas.asi,${o.exp}`], { cwd: dir, timeout: o.timeout * 1000, windowsHide: true, stdio: 'ignore' });
    } catch (e: any) {
      if (e.code === 'ETIMEDOUT' || e.signal) { console.log(`TIMEOUT after ${o.timeout}s`); bad = true; }
    }
    const name = basename(statSync(p).isDirectory() ? p : src);
    console.log(`== ${name} ${createHash('sha256').update(readFileSync(src)).digest('hex')}`);
    const lp = join(dir, 'atlas.log');
    if (!existsSync(lp)) { console.log('no atlas.log written'); return true; }
    const log = readFileSync(lp, 'latin1');
    console.log((log.split(/\r?\n/)[0] ?? '').slice(0, 110));
    for (const l of log.split(/\r?\n/)) if (o.grep.test(l)) console.log(l);
    const f = failures(log);
    if (f.length) { bad = true; console.log(`FAILED: ${f.length} failure line(s), first: ${f[0].slice(0, 160)}`); }
  } finally { rmSync(dir, { recursive: true, force: true }); }
  return bad;
}

function selfCheck(): void {
  const o = parseArgs(['a', 'b\\c', '--export', 'AtlasSelfCheck', '--timeout', '5', '--grep', 'x|y']);
  assert.deepStrictEqual(o.paths, ['a', 'b\\c']); assert.strictEqual(o.exp, 'AtlasSelfCheck');
  assert.strictEqual(o.timeout, 5); assert.ok(o.grep.test('y'));
  assert.strictEqual(parseArgs(['p']).exp, 'AtlasRebaseSelfCheck');
  for (const bad of [['--timeout'], ['--timeout', '0'], ['--nope'], ['--export', 'a b']]) assert.throws(() => parseArgs(bad), bad.join(' '));
  assert.strictEqual(failures('atlas:rings self-check PASS (12 checks, 0 failed)\nself-check: PASS 824 checks, 0 failed').length, 0);
  assert.strictEqual(failures('self-check: FAIL r9 unmapped').length, 1);
  assert.strictEqual(failures('atlas:loadA SKIP self-check failed (first: x)').length, 1);
  assert.strictEqual(failures('atlas:born self-check: FAIL (10 checks, 2 failed)').length, 1);
  assert.strictEqual(failures('atlas:ready self-check PASS (5 checks, 0 failed)\r\nrun 3 ok').length, 0);
  console.log('asi-selfcheck: PASS (self-check)');
}

if (/asi-selfcheck\.ts$/.test(process.argv[1] ?? '')) {
  const argv = process.argv.slice(2);
  if (argv.includes('--self-check') || argv.includes('--selftest')) selfCheck();
  else if (argv.includes('--help') || argv.includes('-h') || !argv.length) {
    console.log(`usage: node tools/asi-selfcheck.ts <atlas.asi or build folder>... [--export <name>] [--timeout <s>] [--grep <regex>]\n  defaults: --export AtlasRebaseSelfCheck --timeout 180 --grep "self-check: |run 3"\n  exports:\n    ${EXPORTS.join('\n    ')}\n  exit: 0 all pass, 1 a failure line or timeout, 2 not Windows or bad arguments`);
    process.exit(argv.length ? 0 : 2);
  } else {
    if (process.platform !== 'win32') { console.error('Windows only (rundll32)'); process.exit(2); }
    let o: Opts;
    try { o = parseArgs(argv); if (!o.paths.length) throw new Error('no asi path given'); } catch (e: any) { console.error(e.message); process.exit(2); }
    let bad = false;
    for (const p of o.paths) { try { if (run(p, o)) bad = true; } catch (e: any) { console.log(`ERROR ${p}: ${e.message}`); bad = true; } }
    process.exit(bad ? 1 : 0);
  }
}
