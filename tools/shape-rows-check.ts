// Shape rows against the game image, offline, no game: every Steam shape table row in native/atlas
// (`{ 0x00XXXXXX, n, { 0x.., ... }, "what" }`: kShape, kShapeGrid, kUhShape, the gap and physics site tables) must hold
// exactly the bytes it names at its address in TS3W.exe Steam 1.67. A row a few bytes off never matches in the game, so
// the piece it guards stays off by shape with no other sign (kShapeGrid 0x66F8E4 / 0x66F8F0 did that to GridKeys).
//   node tools/shape-rows-check.ts [TS3W.exe]   default $S3M_ROOT/game-copy/bin/TS3W.exe (S3M_ROOT default ../sims-3-modernization);
//                                               SKIP (exit 0) when the image is absent, FAIL (exit 1) on a wrong image or a row off
//   node tools/shape-rows-check.ts --self-check the parser and the compare on synthetic text and a fake image
// Reads the image only; prints addresses, never game bytes.
import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const STEAM_STAMP = 0x52DEC247;
export type Row = { file: string; line: number; a: number; n: number; b: number[]; what: string };

const ROW = /^\s*\{\s*0x([0-9A-Fa-f]{8}),\s*(\d+),\s*\{([^}]*)\},\s*(?:\w+,\s*)?"([^"]*)"\s*\}/;  // gap rows carry a mask before the name
export function parseRows(file: string, src: string): Row[] {
  const out: Row[] = [];
  src.split('\n').forEach((l, i) => {
    const m = ROW.exec(l); if (!m) return;
    const b = m[3].split(',').map((s) => s.trim()).filter(Boolean).map((s) => parseInt(s, 16));
    out.push({ file, line: i + 1, a: parseInt(m[1], 16), n: +m[2], b, what: m[4] });
  });
  return out;
}

export type Image = { stamp: number; read: (va: number, n: number) => Buffer | null };
export function peImage(f: Buffer): Image {
  const pe = f.readUInt32LE(0x3c), nsec = f.readUInt16LE(pe + 6), opt = f.readUInt16LE(pe + 20), base = f.readUInt32LE(pe + 52);
  const secs = Array.from({ length: nsec }, (_, i) => { const s = pe + 24 + opt + i * 40; return { vs: f.readUInt32LE(s + 8), va: f.readUInt32LE(s + 12), rs: f.readUInt32LE(s + 16), raw: f.readUInt32LE(s + 20) }; });
  return {
    stamp: f.readUInt32LE(pe + 8),
    read(va, n) {
      const r = va - base;
      for (const s of secs) if (r >= s.va && r + n <= s.va + Math.min(s.vs, s.rs)) return f.subarray(s.raw + r - s.va, s.raw + r - s.va + n);
      return null;
    },
  };
}

// a row is off when its bytes differ; `near` names where the same bytes sit within 16 bytes (the usual slip)
export function checkRow(img: Image, r: Row): string | null {
  if (r.b.length !== r.n) return `n ${r.n} but ${r.b.length} bytes listed`;
  const want = Buffer.from(r.b), at = img.read(r.a, r.n);
  if (!at) return 'address not in the image';
  if (at.equals(want)) return null;
  const near: string[] = [];
  for (let d = -16; d <= 16; d++) { const x = d && img.read(r.a + d, r.n); if (x && x.equals(want)) near.push(`0x${(r.a + d).toString(16).toUpperCase()}`); }
  return `bytes differ${near.length ? `; they sit at ${near.join(', ')}` : ''}`;
}

export function rowsOf(dir: string): Row[] {
  return readdirSync(dir).filter((f) => /\.(cpp|inl)$/.test(f)).sort().flatMap((f) => parseRows(f, readFileSync(join(dir, f), 'utf8')));
}

// TS3W.exe 1.67 bytes [verified 2026-11-27 on game-copy/bin/TS3W.exe: 0x66F8E2 89 54 24 10 8d 6a 30 74 17;
// 0x66F8ED 8d 49 00 39 48 10 ...; 0x66F8F0 39 48 10 72 07 8b e8 8b 40 04]
const SHORE_ANCHOR = [0x89, 0x54, 0x24, 0x10, 0x8D, 0x6A, 0x30, 0x74, 0x17];
const SHORE_LOOP = [0x39, 0x48, 0x10, 0x72, 0x07, 0x8B, 0xE8, 0x8B, 0x40, 0x04];

function selfCheck(): number {
  let n = 0, bad = 0;
  const chk = (ok: boolean, what: string) => { n++; if (!ok) { bad++; console.log(`FAIL ${what}`); } };
  const rows = parseRows('t.cpp', [
    '  { 0x0066F8E2, 3, { 0x89, 0x54, 0x24 }, "row a" },',
    '  { 0x00400010, 2, { 0xAA, 0xBB }, "row b" },',
    '  // { 0x00400010, 2, { 0xAA, 0xBB }, "commented" },',
    '  { 0x00400020, 3, { 0x01, 0x02 }, "short list" },',
    '  { 0x00400030, 1, { 0x01 }, GS_READERS, "gap row with a mask" },',
    'static const DWORD x = 0x00400010;',
  ].join('\n'));
  chk(rows.length === 4 && rows[3].what === 'gap row with a mask', 'parser: four rows (mask row too), comment and plain literal skipped');
  chk(rows[0].a === 0x66F8E2 && rows[0].n === 3 && rows[0].b.join() === '137,84,36' && rows[0].line === 1, 'parser: fields of row a');
  // fake image: one section at VA 0x401000, raw 0x200, 0x100 bytes
  const f = Buffer.alloc(0x400); f.writeUInt32LE(0x40, 0x3c); f.writeUInt32LE(0x1234, 0x48); f.writeUInt16LE(1, 0x46); f.writeUInt16LE(0xE0, 0x54);
  f.writeUInt32LE(0x400000, 0x40 + 52); const s = 0x40 + 24 + 0xE0;
  f.writeUInt32LE(0x100, s + 8); f.writeUInt32LE(0x1000, s + 12); f.writeUInt32LE(0x100, s + 16); f.writeUInt32LE(0x200, s + 20);
  Buffer.from([0x89, 0x54, 0x24, 0x10]).copy(f, 0x200 + 0x20);   // bytes at VA 0x401020
  const img = peImage(f);
  chk(img.stamp === 0x1234, 'image: link stamp');
  const row = (a: number, b: number[]): Row => ({ file: 't', line: 1, a, n: b.length, b, what: 'x' });
  chk(checkRow(img, row(0x401020, [0x89, 0x54, 0x24, 0x10])) === null, 'row at its bytes passes');
  chk(checkRow(img, row(0x401022, [0x89, 0x54, 0x24, 0x10]))?.includes('sit at 0x401020') === true, 'row 2 bytes past fails and names the real address');
  chk(checkRow(img, row(0x401010, [0x55, 0x66]))?.startsWith('bytes differ') === true, 'row with other bytes fails');
  chk(checkRow(img, row(0x500000, [0x55])) === 'address not in the image', 'row outside every section fails');
  chk(checkRow(img, rows[2]) === 'n 3 but 2 bytes listed', 'row whose count disagrees fails');
  // the two kShapeGrid rows as they stood before the fix must fail on this shape: anchor 2 bytes past, loop head 3 past
  chk(checkRow(img, row(0x401022, [0x89, 0x54, 0x24, 0x10])) !== null, 'old-style offset row fails');
  // the source's two shoreline rows must name the bytes read from the 1.67 image (Steam and EA alike): anchor at 0x66F8E2,
  // loop head at 0x66F8F0 starting 39 48 10, never the 8D 49 00 alignment nop that sits at 0x66F8ED
  const shore = rowsOf(join(root, 'native', 'atlas')).filter((r) => r.what.startsWith('shoreline find'));
  chk(shore.length === 2, 'source: two shoreline rows');
  chk(shore.some((r) => r.a === 0x66F8E2 && Buffer.from(r.b).equals(Buffer.from(SHORE_ANCHOR))), 'source: anchor row 0x66F8E2 = 89 54 24 10 8D 6A 30 74 17');
  chk(shore.some((r) => r.a === 0x66F8F0 && Buffer.from(r.b).equals(Buffer.from(SHORE_LOOP))), 'source: loop row 0x66F8F0 = 39 48 10 72 07 8B E8 8B 40 04');
  console.log(`shape-rows-check self-check: ${bad ? 'FAIL' : 'PASS'} (${n} checks, ${bad} failed)`);
  return bad ? 1 : 0;
}

function main(): number {
  const args = process.argv.slice(2);
  if (args[0] === '--self-check') return selfCheck();
  const exe = args[0] ?? join(resolve(process.env.S3M_ROOT ?? join(root, '..', 'sims-3-modernization')), 'game-copy', 'bin', 'TS3W.exe');
  if (!existsSync(exe)) { console.log(`shape-rows-check: SKIP no TS3W.exe at ${args[0] ? exe : '$S3M_ROOT/game-copy/bin'}`); return 0; }
  const img = peImage(readFileSync(exe));
  if (img.stamp !== STEAM_STAMP) { console.log(`shape-rows-check: FAIL not Steam 1.67 (link stamp 0x${img.stamp.toString(16).toUpperCase()})`); return 1; }
  const rows = rowsOf(join(root, 'native', 'atlas'));
  let bad = 0;
  for (const r of rows) { const why = checkRow(img, r); if (why) { bad++; console.log(`OFF ${r.file}:${r.line} 0x${r.a.toString(16).toUpperCase()} "${r.what}": ${why}`); } }
  // the pinned shoreline bytes against the real image (G map sites 5/5 depends on both)
  for (const [a, b] of [[0x66F8E2, SHORE_ANCHOR], [0x66F8F0, SHORE_LOOP]] as const) if (!img.read(a, b.length)?.equals(Buffer.from(b))) { bad++; console.log(`OFF pinned shoreline 0x${a.toString(16).toUpperCase()}: image bytes differ`); }
  console.log(`shape-rows-check: ${bad ? 'FAIL' : 'PASS'} (${rows.length} rows, ${bad} off)`);
  return bad ? 1 : 0;
}
process.exitCode = main();
