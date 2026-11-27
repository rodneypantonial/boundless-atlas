// Looks pool package for seed-only far Sims, phase P2 (sims-3-modernization docs/361 §3.1; docs/048 §2). After a bake
// run (atlas.ini [Regions] SeedLooksBake=1, harness call Atlas.SeedLooks.Bake, then an EA save of the scratch game), this
// copies the baked outfits out of that save into one package under our keys, with the index the game reads:
//   node tools/looks-pool.ts build --log <atlas.log> --save <save folder or package>... --out <name>.looks.package [--pg 1]
//   node tools/looks-pool.ts --self-check
// Keys: instance = FNV (SeedCore.Fnv, two bytes per UTF-16 unit) of "atlas:looks:pg<pg>:b<bucket>:<index>:<cat>", same
// type and group as the baked outfit; the index is a text resource (type 0x0333406C) at "atlas:looks:pg<pg>:index". Only
// the last bake block of the log counts. An entry whose Everyday outfit is not in the save is dropped and the bucket's
// indices stay dense; a category is in the pool only when every entry of the bucket has it. The output holds EA-made
// outfit data: it lives in the creator's Mods folder and game-copy, never in git.
import assert from 'node:assert/strict';
import { mkdtempSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { readResources } from './world-stitch.ts';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const BUCKETS = 14, CATS = 5, TYPE_XML = 0x0333406c, INDEX_VERSION = 1, MAX_PER_BUCKET = 512;
const BASIS = 0xcbf29ce484222325n, PRIME = 0x100000001b3n, MASK = (1n << 64n) - 1n;

export function fnv(s: string, h = BASIS): bigint {
  for (let i = 0; i < s.length; i++) {
    const c = s.charCodeAt(i);
    h = ((h ^ BigInt(c & 0xff)) * PRIME) & MASK;
    h = ((h ^ BigInt(c >> 8)) * PRIME) & MASK;
  }
  return h;
}
export const poolInstance = (pg: number, b: number, i: number, c: number) => fnv(`atlas:looks:pg${pg}:b${b}:${i}:${c}`);
export const indexInstance = (pg: number) => fnv(`atlas:looks:pg${pg}:index`);

type Key = { type: number; group: number; instance: bigint };
export type Bake = Map<string, Key>; // "b:i:c" -> baked outfit key

const LINE = /atlas:seed looks bake b=(\d+) i=(\d+) cat=(\d+) key=([0-9a-f]{8}):([0-9a-f]{8}):([0-9a-f]{16})\s*$/;
const DONE = /atlas:seed looks bake done /;

// the last block of bake lines (the lines before the last done line, after the done line before it)
export function parseBake(log: string): Bake {
  const lines = log.split(/\r?\n/);
  const done = lines.flatMap((l, i) => DONE.test(l) ? [i] : []);
  if (!done.length) throw new Error('no "looks bake done" line in the log: the bake did not finish');
  const from = done.length > 1 ? done[done.length - 2] + 1 : 0, to = done[done.length - 1];
  const bake: Bake = new Map();
  for (const l of lines.slice(from, to)) {
    const m = LINE.exec(l);
    if (!m) continue;
    const [b, i, c] = [+m[1], +m[2], +m[3]];
    if (b >= BUCKETS || c >= CATS || i >= MAX_PER_BUCKET) throw new Error(`bake line out of range: ${l.trim()}`);
    bake.set(`${b}:${i}:${c}`, { type: parseInt(m[4], 16), group: parseInt(m[5], 16), instance: BigInt('0x' + m[6]) });
  }
  if (!bake.size) throw new Error('the last bake block holds no outfit line');
  return bake;
}

const keyStr = (k: Key) => `${k.type}:${k.group}:${k.instance}`;

export function build(bake: Bake, packages: Buffer[], pg: number): { pkg: { type: number; group: number; instance: bigint; data: Buffer }[]; index: string; log: string[] } {
  const keys = [...bake.values()];
  const type = keys[0].type, group = keys[0].group;
  if (keys.some(k => k.type !== type || k.group !== group)) throw new Error('baked outfits differ in type or group: refused (the index names one of each)');
  const found = new Map<string, Buffer>();
  for (const p of packages) for (const r of readResources(p, [type])) if (r.group === group) found.set(keyStr(r), r.body);
  const out: { type: number; group: number; instance: bigint; data: Buffer }[] = [];
  const log: string[] = [];
  let index = `atlas-looks ${INDEX_VERSION} pg=${pg} type=${type.toString(16).padStart(8, '0')} group=${group.toString(16).padStart(8, '0')}\n`;
  for (let b = 0; b < BUCKETS; b++) {
    const baked = [...new Set([...bake.keys()].filter(k => k.startsWith(`${b}:`)).map(k => +k.split(':')[1]))].sort((x, y) => x - y);
    const entries: Buffer[][] = [];
    let dropped = 0;
    for (const i of baked) {
      const cats: Buffer[] = [];
      for (let c = 0; c < CATS; c++) { const k = bake.get(`${b}:${i}:${c}`); const d = k && found.get(keyStr(k)); if (d) cats[c] = d; }
      if (!cats[0]) { dropped++; continue; } // no Everyday outfit in the save: the entry cannot be created
      entries.push(cats);
    }
    let mask = entries.length ? (1 << CATS) - 1 : 0;
    for (const e of entries) for (let c = 0; c < CATS; c++) if (!e[c]) mask &= ~(1 << c);
    entries.forEach((e, i) => { for (let c = 0; c < CATS; c++) if (mask & (1 << c)) out.push({ type, group, instance: poolInstance(pg, b, i, c), data: e[c] }); });
    index += `b${b} ${entries.length} ${mask}\n`;
    log.push(`b${b}: ${entries.length} entries, categories mask ${mask}${dropped ? `, ${dropped} dropped (Everyday outfit not in the save)` : ''}`);
  }
  out.push({ type: TYPE_XML, group: 0, instance: indexInstance(pg), data: Buffer.from(index, 'ascii') });
  return { pkg: out, index, log };
}

function packagesOf(paths: string[]): Buffer[] {
  const files = paths.flatMap(p => statSync(p).isDirectory() ? readdirSync(p).filter(f => /\.(nhd|package|dbc)$/i.test(f)).map(f => join(p, f)) : [p]);
  return files.map(f => readFileSync(f)).filter(b => b.toString('latin1', 0, 4) === 'DBPF');
}

async function writer() { return (await import(pathToFileURL(join(S3M, 'tools', 'dbpf.ts')).href)).writePackage as (r: object[]) => Buffer; }

async function selfCheck() {
  // golden instances shared with tools/selftest/seedsims (SeedRules.PoolInstance / IndexInstance)
  assert.equal(poolInstance(1, 3, 7, 0).toString(16).padStart(16, '0'), '09d39d2bb54aaf70');
  assert.equal(indexInstance(1).toString(16).padStart(16, '0'), '2c1e61e524b42380');
  const writePackage = await writer();
  const T = 0x025ed6f4, G = 0;
  const res: object[] = [], lines: string[] = ['atlas:seed looks bake b=0 i=0 cat=0 key=00000000:00000000:0000000000000001', 'atlas:seed looks bake done perSlot=1 sims=1 fail=0: old block'];
  let inst = 100n;
  for (let b = 0; b < BUCKETS; b++) for (let i = 0; i < 3; i++) for (let c = 0; c < (b < 4 ? 1 : CATS); c++) {
    const k = inst++;
    lines.push(`2026-11-27 12:00:00 atlas:seed looks bake b=${b} i=${i} cat=${c} key=${T.toString(16).padStart(8, '0')}:${'0'.repeat(8)}:${k.toString(16).padStart(16, '0')}`);
    if (!(b === 5 && i === 1 && c === 0) && !(b === 6 && i === 2 && c === 3)) res.push({ type: T, group: G, instance: k, data: Buffer.from(`outfit ${b} ${i} ${c}`) });
  }
  lines.push('atlas:seed looks bake done perSlot=3 sims=42 fail=0: save the game now');
  const save = writePackage(res), bake = parseBake(lines.join('\r\n'));
  assert.equal(bake.size, 4 * 3 + 10 * 3 * 5, 'only the last block');
  const r = build(bake, [save], 1);
  const idx = r.index.split('\n');
  assert.equal(idx[0], 'atlas-looks 1 pg=1 type=025ed6f4 group=00000000');
  assert.equal(idx[1], 'b0 3 1', 'baby: Everyday only');
  assert.equal(idx[6], 'b5 2 31', 'entry without Everyday dropped, indices dense');
  assert.equal(idx[7], 'b6 3 23', 'a category one entry lacks leaves the bucket (Swimwear = bit 3)');
  const tmp = mkdtempSync(join(tmpdir(), 'atlas-looks-'));
  try {
    const f = join(tmp, 'Test.looks.package');
    writeFileSync(f, writePackage(r.pkg));
    const back = readResources(readFileSync(f), [T, TYPE_XML]);
    const by = new Map(back.map(x => [x.instance, x.body.toString()]));
    assert.equal(by.get(poolInstance(1, 5, 1, 0)), 'outfit 5 2 0', 'b5 index 1 is baked entry 2');
    assert.equal(by.get(indexInstance(1)), r.index);
    assert.equal(by.has(poolInstance(1, 6, 0, 3)), false, 'dropped category not written');
    assert.equal(back.length, 4 * 3 + 15 + 2 * 5 + 3 * 4 + 7 * 15 + 1, 'outfits by bucket and mask, plus the index');
  } finally { rmSync(tmp, { recursive: true, force: true }); }
  assert.throws(() => parseBake('atlas:seed looks bake b=0 i=0 cat=0 key=00000000:00000000:0000000000000001\n'), /did not finish/);
  assert.throws(() => build(new Map([['0:0:0', { type: 1, group: 0, instance: 1n }], ['0:0:1', { type: 2, group: 0, instance: 2n }]]), [save], 1), /differ in type/);
  console.log('looks-pool self-check OK');
}

async function main() {
  const a = process.argv.slice(2);
  if (a[0] === '--self-check') return selfCheck();
  const opt = (n: string) => { const i = a.indexOf(n); return i >= 0 ? a[i + 1] : undefined; };
  const saves: string[] = [];
  for (let i = 0; i < a.length; i++) if (a[i] === '--save') saves.push(a[i + 1]);
  const log = opt('--log'), out = opt('--out'), pg = +(opt('--pg') ?? 1);
  if (a[0] !== 'build' || !log || !out || !saves.length) {
    console.error('usage: node tools/looks-pool.ts build --log <atlas.log> --save <save folder or package>... --out <name>.looks.package [--pg 1] | --self-check');
    process.exit(2);
  }
  const r = build(parseBake(readFileSync(log, 'latin1')), packagesOf(saves), pg);
  writeFileSync(out, (await writer())(r.pkg));
  for (const l of r.log) console.log(l);
  console.log(`wrote ${out}: ${r.pkg.length - 1} outfits + index (hash of the index text is logged by the game at load)`);
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) await main();
