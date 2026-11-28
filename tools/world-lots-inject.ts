// Puts the whole lots the stitcher carried (world-stitch.ts step 8, files res/<type>-<group>-<instance>.bin) into a CAW save
// as Lots/<world>_<lot id>.lot packages, the form CAW writes itself (docs/063 §8), and registers them in the lot index.
// Run it between a CAW save of the terrain and the CAW open that rebuilds routing, or before tools/world-pack.ts for the game.
// A lot is every res file whose instance holds a lot record 0xD063545B; carried layer files in the same folder are left alone.
// Existing .lot files of the same name are replaced.
//
// Lot index (docs/063 §12): the world's lot list is the entry list of the layer headers 0x03D86EA4: u16 4, u32 name
// length, UTF-16 name, u32 n, n x (u64 id, u32 kind), kind 1 = lot, 2 = nested layer. The game and CAW read it in
// 0xAAA190 and make each entry with 0xC64420 [verified, decompile]; a .lot package that no layer header names is never
// loaded (CAW reopened 461 such files with lots=0, docs/063 §11). The injector writes the lot ids into the save's own
// layer (Layers/<world>_<id>.layer, the one that is not GlobalLayer_*), as CAW does for the lots it places.
//
// Usage: node tools/world-lots-inject.ts <name>.world <carry dir>   (the folder that holds res/)
//        node tools/world-lots-inject.ts roundtrip <world>...       every layer header decoded + encoded byte for byte; the
//                                                                 lot entries equal the lot records of the package
//        node tools/world-lots-inject.ts --self-check
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const dbpf = await import(pathToFileURL(join(S3M, 'tools', 'dbpf.ts')).href);
const wg = await import(pathToFileURL(join(S3M, 'tools', 'world-gen.ts')).href);
const T_LOT = 0xd063545b, T_LAYERHDR = 0x03d86ea4, KIND_LOT = 1;
type R = { type: number; group: number; instance: bigint; data: Buffer; memSize?: number };
export type LayerHeader = { name: string; entries: { id: bigint; kind: number }[] };

export function parseLayerHeader(b: Buffer): LayerHeader {
  if (b.length < 10 || b.readUInt16LE(0) !== 4) throw new Error('layer header version is not 4');
  const len = b.readUInt32LE(2), at = 6 + 2 * len;
  if (len > 4096 || at + 4 > b.length) throw new Error(`layer header name of ${len} characters`);
  const n = b.readUInt32LE(at);
  if (at + 4 + 12 * n !== b.length) throw new Error(`layer header: ${n} entries do not fill ${b.length} bytes`);
  const entries = Array.from({ length: n }, (_, i) => ({ id: b.readBigUInt64LE(at + 4 + 12 * i), kind: b.readUInt32LE(at + 12 + 12 * i) }));
  return { name: b.subarray(6, at).toString('utf16le'), entries };
}
export function encodeLayerHeader(h: LayerHeader): Buffer {
  const name = Buffer.from(h.name, 'utf16le'), out = Buffer.alloc(10 + name.length + 12 * h.entries.length);
  out.writeUInt16LE(4, 0); out.writeUInt32LE(h.name.length, 2); name.copy(out, 6);
  let o = 6 + name.length; out.writeUInt32LE(h.entries.length, o); o += 4;
  for (const e of h.entries) { out.writeBigUInt64LE(e.id, o); out.writeUInt32LE(e.kind, o + 8); o += 12; }
  return out;
}

// Adds the lot ids to the save's own layer header (kept entries first, new lots after, none twice).
export function registerLots(worldFile: string, ids: bigint[]): string {
  const dir = join(worldFile.replace(/\.world$/i, ''), 'Layers');
  const own = (existsSync(dir) ? readdirSync(dir) : []).filter(f => /\.layer$/i.test(f) && !/^GlobalLayer_/i.test(f));
  if (own.length !== 1) throw new Error(`want exactly one layer other than GlobalLayer_* under ${dir}, found ${own.length}`);
  const f = join(dir, own[0]), w = wg.readWorld(readFileSync(f)), res = w.res as R[];
  const hdr = res.filter(r => r.type === T_LAYERHDR);
  if (hdr.length !== 1) throw new Error(`${own[0]} holds ${hdr.length} layer headers`);
  const h = parseLayerHeader(w.body(hdr[0])), have = new Set(h.entries.map(e => e.id));
  const add = ids.filter(id => !have.has(id)).map(id => ({ id, kind: KIND_LOT }));
  const out = res.map(r => (r === hdr[0] ? { type: r.type, group: r.group, instance: r.instance, data: encodeLayerHeader({ name: h.name, entries: [...h.entries, ...add] }) } : r));
  writeFileSync(f, dbpf.writePackage(out));
  return `lot index: ${add.length} lot(s) added to layer ${own[0]} (${h.entries.length + add.length} entries)`;
}

export function inject(worldFile: string, carryDir: string): string[] {
  const resDir = join(carryDir, 'res'), by = new Map<bigint, R[]>();
  for (const f of readdirSync(resDir)) {
    const m = /^([0-9A-F]{8})-([0-9A-F]{8})-([0-9A-F]{16})\.bin$/i.exec(f);
    if (!m) continue;
    const r = { type: parseInt(m[1], 16), group: parseInt(m[2], 16), instance: BigInt('0x' + m[3]), data: readFileSync(join(resDir, f)) };
    by.set(r.instance, [...(by.get(r.instance) ?? []), r]);
  }
  const lots = [...by].filter(([, rs]) => rs.some(r => r.type === T_LOT));
  if (!lots.length) throw new Error(`no lot record under ${resDir}`);
  const name = basename(worldFile).replace(/\.world$/i, ''), dir = join(worldFile.replace(/\.world$/i, ''), 'Lots');
  const index = registerLots(worldFile, lots.map(([id]) => id)); // first: refuses before any .lot is written
  mkdirSync(dir, { recursive: true });
  let n = 0;
  for (const [id, rs] of lots) { writeFileSync(join(dir, `${name}_${id.toString(16).padStart(16, '0')}.lot`), dbpf.writePackage(rs)); n += rs.length; }
  return [`${lots.length} lot packages (${n} resources) written to ${dir}`, index];
}

// Shipped / CAW worlds: every header encodes back byte for byte; lot entries (kind 1) = lot records; nothing else in kind.
function roundtrip(files: string[]) {
  let bad = 0;
  for (const f of files) {
    const w = wg.readWorld(readFileSync(f)), res = w.res as R[];
    const recs = new Set(res.filter(r => r.type === T_LOT).map(r => r.instance)), listed = new Set<bigint>(), kinds = new Map<number, number>();
    let same = 0, n = 0;
    for (const r of res.filter(r => r.type === T_LAYERHDR)) {
      const b = w.body(r), h = parseLayerHeader(b); n++;
      if (encodeLayerHeader(h).equals(b)) same++;
      for (const e of h.entries) { kinds.set(e.kind, (kinds.get(e.kind) ?? 0) + 1); if (e.kind === KIND_LOT) listed.add(e.id); }
    }
    const missing = [...recs].filter(id => !listed.has(id)).length, extra = [...listed].filter(id => !recs.has(id)).length;
    const ok = same === n && !missing && !extra;
    if (!ok) bad++;
    console.log(`${basename(f)}: ${same}/${n} layer headers byte-identical; lot records ${recs.size}, listed as kind 1 ${listed.size}, unlisted ${missing}, listed without record ${extra}; kinds ${[...kinds].map(([k, c]) => `${k}x${c}`).join(' ')} ${ok ? 'OK' : 'FAIL'}`);
  }
  if (bad) process.exitCode = 1;
}

async function selfCheck() {
  const d = mkdtempSync(join(tmpdir(), 'lots-inject-'));
  try {
    const h = { name: 'Stitched', entries: [{ id: 0x3cf400f5c65408d0n, kind: 1 }, { id: 5n, kind: 2 }] }, hb = encodeLayerHeader(h);
    assert.equal(hb.length, 2 + 4 + 16 + 4 + 24);
    assert.deepEqual(parseLayerHeader(hb), h);
    assert.deepEqual(parseLayerHeader(encodeLayerHeader({ name: '', entries: [] })), { name: '', entries: [] });
    assert.equal(encodeLayerHeader({ name: '', entries: [] }).toString('hex'), '04000000000000000000'); // CAW's empty layer, 10 bytes
    assert.throws(() => parseLayerHeader(Buffer.concat([hb, Buffer.alloc(1)])), /do not fill/);
    mkdirSync(join(d, 'res'));
    const put = (t: number, g: number, i: bigint, s: string) => writeFileSync(join(d, 'res', `${t.toString(16).toUpperCase().padStart(8, '0')}-${g.toString(16).toUpperCase().padStart(8, '0')}-${i.toString(16).toUpperCase().padStart(16, '0')}.bin`), s);
    put(T_LOT, 0, 0xabcn, 'lot'); put(0x00b2d882, 7, 0xabcn, 'img'); put(0x4d1a5589, 0, 0xdefn, 'layer objects'); writeFileSync(join(d, 'res', '9063660E.bin'), 'roads');
    const w = join(d, 'W.world');
    assert.throws(() => inject(w, d), /exactly one layer/); // no layer: refused, nothing written
    assert.ok(!existsSync(join(d, 'W', 'Lots')));
    mkdirSync(join(d, 'W', 'Layers'), { recursive: true });
    const lay = (f: string, hd: LayerHeader) => writeFileSync(join(d, 'W', 'Layers', f), dbpf.writePackage([{ type: T_LAYERHDR, group: 0, instance: 9n, data: encodeLayerHeader(hd) }, { type: 0x4d1a5589, group: 0, instance: 9n, data: Buffer.from('objs') }]));
    lay('GlobalLayer_1.layer', { name: 'GlobalLayer', entries: [] }); lay('W_9.layer', { name: '', entries: [{ id: 0x77n, kind: 1 }] });
    const log = inject(w, d);
    assert.match(log[0], /^1 lot packages \(2 resources\)/);
    assert.match(log[1], /1 lot\(s\) added to layer W_9\.layer \(2 entries\)/);
    const files = readdirSync(join(d, 'W', 'Lots')); assert.deepEqual(files, ['W_0000000000000abc.lot']);
    const back = wg.readWorld(readFileSync(join(d, 'W', 'Lots', files[0]))).res as R[];
    assert.deepEqual(back.map((r: R) => r.type).sort(), [0x00b2d882, T_LOT]);
    const lw = wg.readWorld(readFileSync(join(d, 'W', 'Layers', 'W_9.layer')));
    assert.deepEqual(parseLayerHeader(lw.body(lw.res[0])).entries, [{ id: 0x77n, kind: 1 }, { id: 0xabcn, kind: 1 }]);
    assert.equal(lw.body(lw.res[1]).toString(), 'objs');
    assert.match(inject(w, d)[1], /0 lot\(s\) added/); // a second run adds nothing twice
    assert.throws(() => inject(w, join(d, 'nowhere')), /ENOENT/);
  } finally { rmSync(d, { recursive: true, force: true }); }
  console.log('world-lots-inject self-check OK');
}

if (process.argv[1] && resolve(process.argv[1]) === resolve(import.meta.filename)) {
  const a = process.argv.slice(2);
  if (a.includes('--self-check')) await selfCheck();
  else if (a[0] === 'roundtrip' && a.length > 1) roundtrip(a.slice(1).map(f => resolve(f)));
  else if (a.length === 2) for (const l of inject(resolve(a[0]), resolve(a[1]))) console.log(l);
  else { console.error('usage: <name>.world <carry dir> | roundtrip <world>... | --self-check'); process.exit(2); }
}
