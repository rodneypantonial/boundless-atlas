// Stage an Atlas build into the s3 repo's game-copy/<name>: copy atlas.asi, atlas.package, atlas.ini, drop intermediates, self-check, print sha256.
//   node tools/stage-build.ts <name> [--from <atlas worktree>] [--to <dir under a game-copy folder>] [--no-asi] [--no-package] [--no-selfcheck]
//   node tools/stage-build.ts --self-check     path-safety refusals and the copy list, on temp dirs
// Replaces the inline bash (cd, rm on $VAR/*.obj, $(...)) that Claude Code's Bash check blocks with a permission prompt.
// Target default: <s3 root>/game-copy/<name> (S3M_ROOT, else ../sims-3-modernization), where the harness queues pin builds. Deletes only files named *.obj *.lib *.exp directly inside the resolved target.
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, unlinkSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, parse, resolve, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert';

export type Opts = { name?: string; from?: string; to?: string; asi: boolean; pkg: boolean; selfcheck: boolean };
export const JUNK = /\.(obj|lib|exp)$/i;

export function parseArgs(argv: string[]): Opts {
  const o: Opts = { asi: true, pkg: true, selfcheck: true };
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    const val = () => { if (i + 1 >= argv.length) throw new Error(`${a} needs a value`); return argv[++i]; };
    if (a === '--from') o.from = val();
    else if (a === '--to') o.to = val();
    else if (a === '--no-asi') o.asi = false;
    else if (a === '--no-package') o.pkg = false;
    else if (a === '--no-selfcheck') o.selfcheck = false;
    else if (a.startsWith('--')) throw new Error(`unknown option ${a}`);
    else if (o.name === undefined) o.name = a;
    else throw new Error(`unexpected argument ${a}`);
  }
  return o;
}

// Throws unless `target` is a non-root folder strictly below a path segment named game-copy.
export function checkTarget(target: string): string {
  if (!target || !target.trim()) throw new Error('target is empty');
  const t = resolve(target);
  const { root } = parse(t);
  if (t === root) throw new Error(`refusing drive/filesystem root ${t}`);
  const parts = t.slice(root.length).split(sep).filter(Boolean);
  const gc = parts.findIndex(p => p.toLowerCase() === 'game-copy');
  if (gc < 0) throw new Error(`target ${t} is not under a game-copy folder`);
  if (gc === parts.length - 1) throw new Error(`target ${t} is the game-copy folder itself, give a build folder inside it`);
  return t;
}

// Same rule as tools/world-build.ts: S3M_ROOT, else ../sims-3-modernization next to the Atlas root. Throws if missing.
export function s3Root(atlasRoot: string, env: NodeJS.ProcessEnv = process.env): string {
  const r = resolve(env.S3M_ROOT ?? join(atlasRoot, '..', 'sims-3-modernization'));
  if (!existsSync(r)) throw new Error(`s3 repo not found at ${r}: set S3M_ROOT or clone sims-3-modernization next to this repo, or pass --to`);
  return r;
}

export function targetFor(o: Opts, atlasRoot: string, env: NodeJS.ProcessEnv = process.env): string {
  if (o.to) return checkTarget(o.to);
  if (!o.name) throw new Error('give a build <name> or --to <dir>');
  if (!/^[w.-]+$/.test(o.name) || o.name === '.' || o.name === '..') throw new Error(`bad build name ${o.name} (letters, digits, . _ - only)`);
  return checkTarget(join(s3Root(atlasRoot, env), 'game-copy', o.name));
}

export function copyList(from: string, o: Opts): [string, string][] {
  const l: [string, string][] = [];
  if (o.asi) l.push([join(from, 'native', 'atlas', 'out', 'atlas.asi'), 'atlas.asi']);
  if (o.pkg) l.push([join(from, 'mods', 'atlas', 'out', 'atlas.package'), 'atlas.package']);
  l.push([join(from, 'native', 'atlas', 'atlas.ini'), 'atlas.ini']);
  return l;
}

export function stage(o: Opts, from: string, target: string): string[] {
  const list = copyList(from, o);
  const missing = list.filter(([s]) => !existsSync(s)).map(([s]) => s);
  if (missing.length) throw new Error(`missing build output: ${missing.join(', ')}`);
  mkdirSync(target, { recursive: true });
  for (const [s, d] of list) copyFileSync(s, join(target, d));
  const removed: string[] = [];
  for (const e of readdirSync(target, { withFileTypes: true })) {
    if (e.isFile() && JUNK.test(e.name)) { unlinkSync(join(target, e.name)); removed.push(e.name); }
  }
  return removed;
}

const sha = (f: string) => createHash('sha256').update(readFileSync(f)).digest('hex');

function selfCheck(): void {
  const t = mkdtempSync(join(tmpdir(), 'stage-build-'));
  try {
    for (const bad of [['--nope'], ['a', 'b'], ['--from']]) assert.throws(() => parseArgs(bad), bad.join(' '));
    const o = parseArgs(['n1', '--from', 'x', '--no-asi', '--no-selfcheck']);
    assert.deepStrictEqual([o.name, o.from, o.asi, o.pkg, o.selfcheck], ['n1', 'x', false, true, false]);
    // path-safety refusals
    for (const bad of ['', '   ', parse(t).root, t, join(t, 'other', 'x'), join(t, 'game-copy'), join(t, 'game-copy-x', 'a')])
      assert.throws(() => checkTarget(bad), JSON.stringify(bad));
    assert.throws(() => targetFor(parseArgs(['..']), t), 'name ..');
    assert.throws(() => targetFor(parseArgs(['a/b']), t), 'name with slash');
    assert.throws(() => targetFor(parseArgs([]), t), 'no name');
    const ok = join(t, 'game-copy', 'b1');
    assert.strictEqual(checkTarget(ok), ok);
    assert.strictEqual(checkTarget(join(t, 'game-copy', 'a', 'b')), join(t, 'game-copy', 'a', 'b'));
    // copy list and cleanup on a fake worktree
    const src = join(t, 'wt');
    for (const [rel, body] of [['native/atlas/out/atlas.asi', 'asi'], ['native/atlas/out/atlas.obj', 'obj'], ['mods/atlas/out/atlas.package', 'pkg'], ['native/atlas/atlas.ini', 'ini']]) {
      mkdirSync(dirname(join(src, rel)), { recursive: true }); writeFileSync(join(src, rel), body);
    }
    assert.deepStrictEqual(copyList(src, parseArgs(['x'])).map(c => c[1]), ['atlas.asi', 'atlas.package', 'atlas.ini']);
    assert.deepStrictEqual(copyList(src, parseArgs(['x', '--no-asi', '--no-package'])).map(c => c[1]), ['atlas.ini']);
    mkdirSync(ok, { recursive: true });
    for (const f of ['old.obj', 'old.LIB', 'old.exp', 'keep.log', 'keep.pdb']) writeFileSync(join(ok, f), 'x');
    mkdirSync(join(ok, 'sub.obj'));
    const removed = stage(parseArgs(['b1']), src, ok);
    assert.deepStrictEqual(removed.sort(), ['old.LIB', 'old.exp', 'old.obj']);
    assert.deepStrictEqual(readdirSync(ok).sort(), ['atlas.asi', 'atlas.ini', 'atlas.package', 'keep.log', 'keep.pdb', 'sub.obj']);
    assert.strictEqual(readFileSync(join(ok, 'atlas.asi'), 'utf8'), 'asi');
    rmSync(join(src, 'mods'), { recursive: true });
    assert.throws(() => stage(parseArgs(['b1']), src, ok), /missing build output/);
    console.log('stage-build: PASS (self-check)');
  } finally { rmSync(t, { recursive: true, force: true }); }
}

function main(argv: string[]): number {
  let o: Opts;
  try { o = parseArgs(argv); } catch (e: any) { console.error(e.message); return 2; }
  try {
    const from = resolve(o.from ?? join(dirname(fileURLToPath(import.meta.url)), '..'));
    if (!existsSync(from)) throw new Error(`--from ${from} does not exist`);
    const target = targetFor(o, join(dirname(fileURLToPath(import.meta.url)), '..'));
    const removed = stage(o, from, target);
    console.log(`staged ${target} (from ${from}); removed ${removed.length ? removed.join(' ') : 'nothing'}`);
    let bad = false;
    if (o.selfcheck && o.asi) {
      if (process.platform !== 'win32') console.log('self-check skipped: Windows only (rundll32)');
      else {
        try { execFileSync(process.execPath, [join(dirname(fileURLToPath(import.meta.url)), 'asi-selfcheck.ts'), target], { stdio: 'inherit', timeout: 600000 }); }
        catch { bad = true; console.log('SELF-CHECK FAILED'); }
      }
    }
    for (const f of ['atlas.asi', 'atlas.package']) { const p = join(target, f); if (existsSync(p)) console.log(`${sha(p)}  ${f}`); }
    return bad ? 1 : 0;
  } catch (e: any) { console.error(`stage-build: ${e.message}`); return 1; }
}

if (/stage-build\.ts$/.test(process.argv[1] ?? '')) {
  const argv = process.argv.slice(2);
  if (argv.includes('--self-check')) selfCheck();
  else if (!argv.length || argv.includes('--help') || argv.includes('-h')) {
    console.log('usage: node tools/stage-build.ts <name> [--from <atlas worktree>] [--to <dir under game-copy>] [--no-asi] [--no-package] [--no-selfcheck]\n  copies native/atlas/out/atlas.asi, mods/atlas/out/atlas.package, native/atlas/atlas.ini into <s3 root>/game-copy/<name> (S3M_ROOT, else ../sims-3-modernization),\n  removes *.obj *.lib *.exp there, runs tools/asi-selfcheck.ts (Windows), prints sha256 of asi and package. exit 0 ok, 1 failure, 2 bad arguments');
    process.exit(argv.length ? 0 : 2);
  } else process.exit(main(argv));
}
