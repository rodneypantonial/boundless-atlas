// G-629 (docs/022 §8.8.21): do the game's effect resources name any message id that has a handler on EA's main message
// server? The ids come from TS3W.exe (Steam 1.67) at run time: the imm32 of the 44 constant AddHandler pushes and the 13
// id tables of §8.8.20. The effect resources (Swarm, type 0xEA5118B0) are read from the install's packages, read-only.
// Swarm stores the Distribute stop id big-endian (the reader 0x8CE180 reads +0x124 with 0x4DD700, flag 0 = byte swap).
// A hit is any occurrence at any offset, big- or little-endian, of one of the ids in an effect resource body: a superset
// of the Distribute stop ids, so 0 hits closes the question. Prints counts only; no EA data written.
//   node tools/fx-message-scan.ts <TS3W.exe> <game root or .package>... [--json]
//   node tools/fx-message-scan.ts --self-check
import assert from 'node:assert/strict';
import { openSync, readSync, closeSync, readFileSync, readdirSync, statSync } from 'node:fs';
import { join } from 'node:path';

export const TYPE_EFFECT = 0xea5118b0;
const PUSH_SITES = [0x58e1a2, 0x5ed33e, 0x688b58, 0x6935b2, 0x6b1afe, 0x6cbe38, 0x6de99c, 0x6de9e2, 0x6e0eda, 0x6f4696, 0x7037d6, 0x709ad8,
  0x714890, 0x720e2e, 0x76b7a3, 0x7e451d, 0x7f1eac, 0x7f2257, 0x8467dd, 0x8650c9, 0x8675b6, 0x8a6db0, 0x916f39, 0x96c1f7, 0x9dc2db, 0x9e254c,
  0x9e2f3a, 0x9ee79b, 0xa83662, 0xaa182e, 0xaacb6e, 0xc0fd44, 0xc20284, 0xc33f7b, 0xc34097, 0xc654a8, 0xd6d6b4, 0xec5582, 0xec5895, 0xec5a25,
  0xec6075, 0xec632e, 0xec6392, 0xec6dac];
const TABLES: [number, number][] = [[0x105fba8, 9], [0x1060e10, 0x11], [0x1063960, 0x12], [0x10680d4, 4], [0x1068fc8, 0x1c], [0x1069c50, 2],
  [0x106b380, 0x17], [0x106ea3c, 5], [0x10709bc, 7], [0x1072470, 0xb], [0x1076f58, 5], [0x1077ab8, 0x12], [0x107a1e0, 8]];

// file offset of a virtual address in a 32-bit PE image
export function peReader(exe: Buffer) {
  const pe = exe.readUInt32LE(0x3c), n = exe.readUInt16LE(pe + 6), opt = pe + 24, base = exe.readUInt32LE(opt + 28), secs = opt + exe.readUInt16LE(pe + 20);
  const off = (va: number) => {
    for (let i = 0; i < n; i++) {
      const s = secs + 40 * i, v = base + exe.readUInt32LE(s + 12), size = Math.max(exe.readUInt32LE(s + 8), exe.readUInt32LE(s + 16));
      if (va >= v && va < v + size) return exe.readUInt32LE(s + 20) + va - v;
    }
    throw new Error(`va 0x${va.toString(16)} not mapped`);
  };
  return { u8: (va: number) => exe[off(va)], u32: (va: number) => exe.readUInt32LE(off(va)) };
}
export function engineIds(exe: Buffer): Set<number> {
  const r = peReader(exe), ids = new Set<number>();
  for (const a of PUSH_SITES) { if (r.u8(a) !== 0x68) throw new Error(`no push imm32 at 0x${a.toString(16)}: not Steam 1.67`); ids.add(r.u32(a + 1)); }
  for (const [t, c] of TABLES) for (let i = 0; i < c; i++) ids.add(r.u32(t + 4 * i));
  return ids;
}

// RefPack (EA QFS), as DBPF 2.0 compresses resources
export function refpack(src: Buffer): Buffer {
  let p = 0; const flags = src[p++];
  if (src[p++] !== 0xfb) throw new Error('not RefPack');
  const sb = flags & 0x80 ? 4 : 3; if (flags & 1) p += sb;
  let size = 0; for (let i = 0; i < sb; i++) size = size * 256 + src[p++];
  const out = Buffer.alloc(size); let o = 0;
  for (;;) {
    const b0 = src[p++]; let plain: number, copy = 0, off = 0;
    if (b0 < 0x80) { const b1 = src[p++]; plain = b0 & 3; copy = ((b0 & 0x1c) >> 2) + 3; off = ((b0 & 0x60) << 3) + b1 + 1; }
    else if (b0 < 0xc0) { const b1 = src[p++], b2 = src[p++]; plain = b1 >> 6; copy = (b0 & 0x3f) + 4; off = ((b1 & 0x3f) << 8) + b2 + 1; }
    else if (b0 < 0xe0) { const b1 = src[p++], b2 = src[p++], b3 = src[p++]; plain = b0 & 3; copy = ((b0 & 0x0c) << 6) + b3 + 5; off = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1; }
    else if (b0 < 0xfc) plain = ((b0 & 0x1f) << 2) + 4;
    else { plain = b0 & 3; src.copy(out, o, p, p + plain); o += plain; break; }
    src.copy(out, o, p, p + plain); o += plain; p += plain;
    for (let i = 0; i < copy; i++, o++) out[o] = out[o - off];
  }
  if (o !== size) throw new Error('RefPack size mismatch');
  return out;
}

type Entry = { type: number; inst: bigint; offset: number; fileSize: number; compressed: number };
export function readIndex(idx: Buffer, count: number): Entry[] {
  let p = 0; const flags = idx.readUInt32LE(p); p += 4;
  const cT = flags & 1 ? idx.readUInt32LE((p += 4) - 4) : 0; if (flags & 2) p += 4; const cH = flags & 4 ? idx.readUInt32LE((p += 4) - 4) : 0;
  const out: Entry[] = [];
  for (let i = 0; i < count; i++) {
    const type = flags & 1 ? cT : idx.readUInt32LE((p += 4) - 4); if (!(flags & 2)) p += 4;
    const hi = flags & 4 ? cH : idx.readUInt32LE((p += 4) - 4);
    out.push({ type, inst: (BigInt(hi) << 32n) | BigInt(idx.readUInt32LE(p)), offset: idx.readUInt32LE(p + 4), fileSize: idx.readUInt32LE(p + 8) & 0x7fffffff, compressed: idx.readUInt16LE(p + 16) });
    p += 20;
  }
  return out;
}
// every effect resource body of one package: header + index + those bodies only (install packages are GBs)
export function effectBodies(file: string): { inst: bigint; body: Buffer }[] {
  const fd = openSync(file, 'r');
  try {
    const read = (pos: number, len: number) => { const b = Buffer.alloc(len); readSync(fd, b, 0, len, pos); return b; };
    const h = read(0, 96);
    if (h.toString('latin1', 0, 4) !== 'DBPF' || !h.readUInt32LE(36)) return [];
    return readIndex(read(h.readUInt32LE(64), h.readUInt32LE(44)), h.readUInt32LE(36)).filter((e) => e.type === TYPE_EFFECT).map((e) => {
      const raw = read(e.offset, e.fileSize);
      return { inst: e.inst, body: e.compressed === 0xffff ? refpack(raw) : raw };
    });
  } finally { closeSync(fd); }
}
export function hits(body: Buffer, ids: Set<number>): { off: number; id: number }[] {
  const out: { off: number; id: number }[] = [];
  for (let i = 0; i + 4 <= body.length; i++) for (const v of [body.readUInt32BE(i), body.readUInt32LE(i)]) if (ids.has(v)) out.push({ off: i, id: v });
  return out;
}
function packages(root: string): string[] {
  if (root.toLowerCase().endsWith('.package')) return [root];
  const out: string[] = [];
  const walk = (d: string, depth: number) => {
    for (const n of readdirSync(d)) {
      const f = join(d, n); let s; try { s = statSync(f); } catch { continue; }
      if (s.isDirectory() && depth < 6 && !/^(Saves|Caches|Thumbnails|Support)$/i.test(n)) walk(f, depth + 1);
      else if (/^(Full|Delta)Build.*\.package$/i.test(n)) out.push(f);
    }
  };
  walk(root, 0);
  return out.sort();
}

function selfCheck() {
  const ids = new Set([0x038e3c0e, 0xfc6aa1fe]);
  const b = Buffer.alloc(16); b.writeUInt32LE(0xfc6aa1fe, 5); b.writeUInt32LE(0x12345678, 9); b.writeUInt32BE(0x038e3c0e, 12);
  assert.deepEqual(hits(b, ids), [{ off: 5, id: 0xfc6aa1fe }, { off: 12, id: 0x038e3c0e }]);
  assert.deepEqual(hits(Buffer.alloc(3), ids), []);
  // RefPack: one literal run "abcd" then a 4-byte copy at distance 4, then the stop byte
  const rp = Buffer.from([0x10, 0xfb, 0, 0, 8, 0xe0, 0x61, 0x62, 0x63, 0x64, 0x04, 0x03, 0xfc]);
  assert.equal(refpack(rp).toString('latin1'), 'abcdabcd');
  // index: no constant fields, one entry
  const idx = Buffer.alloc(4 + 32); idx.writeUInt32LE(0, 0); idx.writeUInt32LE(TYPE_EFFECT, 4); idx.writeUInt32LE(1, 12); idx.writeUInt32LE(2, 16);
  idx.writeUInt32LE(96, 20); idx.writeUInt32LE(0x80000010, 24); idx.writeUInt16LE(0xffff, 32);
  assert.deepEqual(readIndex(idx, 1), [{ type: TYPE_EFFECT, inst: (1n << 32n) | 2n, offset: 96, fileSize: 16, compressed: 0xffff }]);
  // PE reader on a one-section image
  const pe = Buffer.alloc(0x400); pe.writeUInt32LE(0x80, 0x3c); pe.writeUInt16LE(1, 0x86); pe.writeUInt16LE(0xe0, 0x94);
  const opt = 0x80 + 24; pe.writeUInt32LE(0x400000, opt + 28); const s = opt + 0xe0; pe.writeUInt32LE(0x100, s + 8); pe.writeUInt32LE(0x1000, s + 12); pe.writeUInt32LE(0x100, s + 16); pe.writeUInt32LE(0x200, s + 20);
  pe.writeUInt32LE(0xdeadbeef, 0x210);
  assert.equal(peReader(pe).u32(0x401010), 0xdeadbeef);
  assert.throws(() => peReader(pe).u32(0x500000));
  console.log('fx-message-scan self-check: PASS');
}

if (process.argv[1] && process.argv[1].endsWith('fx-message-scan.ts')) {
  const a = process.argv.slice(2);
  if (a[0] === '--self-check') selfCheck();
  else {
    const json = a.includes('--json'), args = a.filter((x) => x !== '--json');
    if (args.length < 2) { console.error('usage: node tools/fx-message-scan.ts <TS3W.exe> <game root or .package>... [--json]'); process.exit(2); }
    const ids = engineIds(readFileSync(args[0]));
    let nPkg = 0, nRes = 0, bytes = 0; const found: { pkg: string; inst: string; off: number; id: string }[] = [];
    for (const root of args.slice(1)) for (const f of packages(root)) {
      nPkg++;
      for (const r of effectBodies(f)) { nRes++; bytes += r.body.length; for (const h of hits(r.body, ids)) found.push({ pkg: f.split(/[\\/]/).slice(-4).join('/'), inst: r.inst.toString(16), off: h.off, id: h.id.toString(16) }); }
    }
    const sum = { ids: ids.size, packages: nPkg, effectResources: nRes, bytes, hits: found.length };
    if (json) console.log(JSON.stringify({ ...sum, found: found.slice(0, 200) }));
    else { console.log(`ids ${sum.ids}, packages ${nPkg}, effect resources ${nRes} (${bytes} bytes), hits ${found.length}`); for (const h of found.slice(0, 40)) console.log(`  ${h.pkg} inst ${h.inst} +0x${h.off.toString(16)} id 0x${h.id}`); }
    process.exit(found.length ? 1 : 0);
  }
}
