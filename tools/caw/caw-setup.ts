// Prepares and checks the CAW copy the harness runs (docs/009). Works only on the copy in caw-copy/ (ignored by git),
// never on <CAW install>. Windows-only in effect (CAW is a Windows tool), but nothing here needs a shell.
//   node tools/caw/caw-setup.ts check                 copy vs tools/caw/caw-manifest.json, size-list state, host state
//   node tools/caw/caw-setup.ts copy --from "<CAW install>"   make caw-copy/ (refuses when it exists)
//   node tools/caw/caw-setup.ts manifest              write the manifest from a stock copy (after a CAW update)
//   node tools/caw/caw-setup.ts patch [--size 4096] [--replace 1792]   4-byte size-list edit in caw-copy/CAW.exe (docs/005 §6 route B)
//   node tools/caw/caw-setup.ts unpatch               put the stock size list back (sha256 read back against the manifest)
//   node tools/caw/caw-setup.ts host                  build caw-copy/AtlasCawHost.exe from tools/caw/host/AtlasCawHost.cs
//   node tools/caw/caw-setup.ts --self-check          size-list reader and patcher, manifest diff; no CAW files needed
// The hosted driver (caw-run.ts) does not need the size patch: it skips the New World dialog. The patch is for UI use
// of the copy (a person, or the UI-automation fallback).
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { copyFileSync, cpSync, existsSync, readFileSync, readdirSync, statSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

export const ROOT = resolve(import.meta.dirname, '..', '..');
export const COPY = process.env.CAW_COPY ?? join(ROOT, 'caw-copy');
export const HOST_EXE = 'AtlasCawHost.exe';
const HOST_SRC = join(import.meta.dirname, 'host', 'AtlasCawHost.cs');
const MANIFEST = join(import.meta.dirname, 'caw-manifest.json');

// docs/005 V-005-9: the New World size list is one block of eight 32-bit values at this file offset of CAW.exe
export const SIZE_LIST_OFFSET = 0x16e70;
export const STOCK_SIZES = [256, 512, 768, 1024, 1280, 1536, 1792, 2048];

export const sha256 = (b: Buffer | string) => createHash('sha256').update(b).digest('hex');

export type SizeList = { state: 'stock' | 'patched' | 'unknown'; sizes: number[] };

// 'patched' = exactly one entry differs from stock and is a multiple of 256 (terrain chunks, docs/005 §6); anything else is unknown
export function readSizeList(exe: Buffer): SizeList {
  if (exe.length < SIZE_LIST_OFFSET + 32) return { state: 'unknown', sizes: [] };
  const sizes = STOCK_SIZES.map((_, i) => exe.readUInt32LE(SIZE_LIST_OFFSET + i * 4));
  const diff = sizes.filter((s, i) => s !== STOCK_SIZES[i]);
  if (!diff.length) return { state: 'stock', sizes };
  if (diff.length === 1 && diff[0] > 0 && diff[0] % 256 === 0 && diff[0] <= 4096) return { state: 'patched', sizes };
  return { state: 'unknown', sizes };
}

// Returns a patched copy of the buffer; throws unless the list is stock (or already holds this exact patch).
export function patchSizeList(exe: Buffer, size: number, replace: number): Buffer {
  if (size % 256 || size <= 0 || size > 4096) throw new Error(`size ${size}: must be a multiple of 256, at most 4096 (paint tile index, docs/005 §3)`);
  const i = STOCK_SIZES.indexOf(replace);
  if (i < 0 || replace === 2048) throw new Error(`replace ${replace}: must be a stock size other than 2048`);
  const cur = readSizeList(exe);
  if (cur.state === 'patched' && cur.sizes[i] === size) return exe; // idempotent
  if (cur.state !== 'stock') throw new Error(`size list is ${cur.state} (${cur.sizes.join(',')}): unpatch first, or this is another CAW build`);
  const out = Buffer.from(exe);
  out.writeUInt32LE(size, SIZE_LIST_OFFSET + i * 4);
  return out;
}

export function unpatchSizeList(exe: Buffer): Buffer {
  const cur = readSizeList(exe);
  if (cur.state === 'stock') return exe;
  if (cur.state !== 'patched') throw new Error(`size list is unknown (${cur.sizes.join(',')}): not ours to revert`);
  const out = Buffer.from(exe);
  STOCK_SIZES.forEach((s, i) => out.writeUInt32LE(s, SIZE_LIST_OFFSET + i * 4));
  return out;
}

type Manifest = { note: string; files: Record<string, string> };

// The code and config files beside CAW.exe (not the 270 MB of resources): what decides how the tool behaves.
const manifestFiles = (dir: string) => readdirSync(dir).filter(f => /\.(exe|dll|config|xml|ini|cfg|txt)$/i.test(f) && !f.startsWith('AtlasCawHost') && statSync(join(dir, f)).isFile()).sort();

export function diffManifest(want: Record<string, string>, have: Record<string, string>): string[] {
  const out: string[] = [];
  for (const f of Object.keys(want)) if (!(f in have)) out.push(`missing: ${f}`); else if (have[f] !== want[f]) out.push(`changed: ${f}`);
  for (const f of Object.keys(have)) if (!(f in want)) out.push(`extra: ${f}`);
  return out;
}

function hashCopy(): Record<string, string> {
  const exe = readFileSync(join(COPY, 'CAW.exe'));
  const files: Record<string, string> = {};
  // CAW.exe is hashed in its stock form, so a size-patched copy still matches the manifest
  for (const f of manifestFiles(COPY)) files[f] = sha256(f === 'CAW.exe' ? unpatchSizeList(exe) : readFileSync(join(COPY, f)));
  return files;
}

const hostStamp = () => sha256(readFileSync(HOST_SRC)).slice(0, 16);
const stampFile = () => join(COPY, 'AtlasCawHost.stamp');
export const hostCurrent = () => existsSync(join(COPY, HOST_EXE)) && existsSync(stampFile()) && readFileSync(stampFile(), 'utf8').trim() === hostStamp();

// IMAGE_FILE_LARGE_ADDRESS_AWARE (0x20) in the PE characteristics; csc 3.5 has no switch for it. Returns the old flags.
export function setLargeAddressAware(file: string): number {
  const b = readFileSync(file), pe = b.readUInt32LE(0x3c);
  if (b.readUInt32LE(pe) !== 0x4550) throw new Error(`${file}: no PE header`); // 'PE' + two zero bytes
  const old = b.readUInt16LE(pe + 22); b.writeUInt16LE(old | 0x20, pe + 22); writeFileSync(file, b); return old;
}

export function buildHost(): string {
  if (hostCurrent()) return 'host: up to date';
  // .NET Framework 3.5 compiler: C# 3 for CLR 2, the runtime CAW.exe is built for. It ships with the .NET 3.5 Windows feature CAW needs anyway.
  const csc = join(process.env.WINDIR ?? 'C:\\Windows', 'Microsoft.NET', 'Framework', 'v3.5', 'csc.exe');
  if (!existsSync(csc)) throw new Error(`${csc} not found: enable the Windows feature ".NET Framework 3.5"`);
  execFileSync(csc, ['-nologo', '-platform:x86', '-target:winexe', '-optimize+', `-out:${join(COPY, HOST_EXE)}`, '-r:System.Windows.Forms.dll', '-r:System.Drawing.dll', HOST_SRC], { timeout: 120000, stdio: ['ignore', 'pipe', 'pipe'] });
  setLargeAddressAware(join(COPY, HOST_EXE)); // CAW runs inside the host process: its header, not CAW.exe's, sets the 4 GB user range (docs/063 §13)
  // same app config as CAW.exe: it carries the `bin` probing path and the user-settings section CAW reads
  copyFileSync(join(COPY, 'CAW.exe.config'), join(COPY, `${HOST_EXE}.config`));
  writeFileSync(stampFile(), hostStamp() + '\n');
  return `host: built ${join(COPY, HOST_EXE)}`;
}

// What caw-run.ts asks before a job: '' when the copy can be run, else why not.
export function copyProblem(): string {
  if (!existsSync(join(COPY, 'CAW.exe'))) return `no CAW copy at ${COPY}: node tools/caw/caw-setup.ts copy --from "<CAW install>"`;
  if (!existsSync(MANIFEST)) return 'no tools/caw/caw-manifest.json';
  let have: Record<string, string>;
  try { have = hashCopy(); } catch (e) { return `CAW.exe: ${(e as Error).message}`; }
  const d = diffManifest((JSON.parse(readFileSync(MANIFEST, 'utf8')) as Manifest).files, have);
  return d.length ? `CAW copy differs from the manifest: ${d.join('; ')}` : '';
}

function selfCheck(): void {
  let fails = 0;
  const t = (name: string, ok: boolean) => { if (!ok) { fails++; console.log(`FAIL ${name}`); } };
  const stock = Buffer.alloc(SIZE_LIST_OFFSET + 64, 0xab);
  STOCK_SIZES.forEach((s, i) => stock.writeUInt32LE(s, SIZE_LIST_OFFSET + i * 4));
  t('stock read', readSizeList(stock).state === 'stock');
  // the bytes our copy holds at 0x16E88 (1792, little endian), read 2026-11-26
  t('real bytes of 1792', stock.subarray(0x16e88, 0x16e8c).equals(Buffer.from([0x00, 0x07, 0x00, 0x00])));
  const p = patchSizeList(stock, 4096, 1792);
  t('patched bytes', p.subarray(0x16e88, 0x16e8c).equals(Buffer.from([0x00, 0x10, 0x00, 0x00])));
  t('patch changes 4 bytes at most', [...p].filter((b, i) => b !== stock[i]).length === 1 && p.length === stock.length);
  t('patched read', readSizeList(p).state === 'patched' && readSizeList(p).sizes.includes(4096) && readSizeList(p).sizes.includes(2048));
  t('patch idempotent', patchSizeList(p, 4096, 1792) === p);
  t('unpatch restores', unpatchSizeList(p).equals(stock) && unpatchSizeList(stock) === stock);
  t('stock buffer untouched', readSizeList(stock).state === 'stock');
  const throws = (f: () => unknown) => { try { f(); return false; } catch { return true; } };
  t('refuse non-256 size', throws(() => patchSizeList(stock, 4000, 1792)));
  t('refuse above 4096', throws(() => patchSizeList(stock, 8192, 1792)));
  t('refuse replacing 2048', throws(() => patchSizeList(stock, 4096, 2048)));
  t('refuse second different patch', throws(() => patchSizeList(p, 3072, 1536)));
  const other = Buffer.from(stock); other.writeUInt32LE(7, SIZE_LIST_OFFSET);
  t('other build is unknown', readSizeList(other).state === 'unknown' && throws(() => patchSizeList(other, 4096, 1792)) && throws(() => unpatchSizeList(other)));
  t('short file is unknown', readSizeList(Buffer.alloc(10)).state === 'unknown');
  const d = diffManifest({ a: '1', b: '2', c: '3' }, { a: '1', b: 'x', d: '4' });
  t('manifest diff', d.join('|') === 'changed: b|missing: c|extra: d' && diffManifest({ a: '1' }, { a: '1' }).length === 0);
  console.log(fails ? `self-check: ${fails} FAILED` : 'self-check: ok (caw-setup)');
  process.exit(fails ? 1 : 0);
}

function main(): void {
  const [cmd, ...rest] = process.argv.slice(2);
  const opt = (name: string, def?: string) => { const i = rest.indexOf(`--${name}`); return i >= 0 ? rest[i + 1] : def; };
  const exePath = join(COPY, 'CAW.exe');
  switch (cmd) {
    case '--self-check': return selfCheck();
    case 'copy': {
      const from = opt('from');
      if (!from || !existsSync(join(from, 'CAW.exe'))) throw new Error('copy --from "<CAW install>": folder with CAW.exe');
      if (existsSync(COPY)) throw new Error(`${COPY} exists: remove it yourself first if you want a fresh copy`);
      cpSync(from, COPY, { recursive: true });
      console.log(`copied to ${COPY}; ${copyProblem() || 'matches the manifest'}`);
      return;
    }
    case 'manifest': {
      if (readSizeList(readFileSync(exePath)).state === 'unknown') throw new Error('CAW.exe size list is unknown: not writing a manifest from it');
      const m: Manifest = { note: 'sha256 of the code and config files of our CAW copy (CAW.exe in its stock form); caw-setup.ts check', files: hashCopy() };
      writeFileSync(MANIFEST, JSON.stringify(m, null, 2) + '\n');
      console.log(`wrote ${MANIFEST} (${Object.keys(m.files).length} files)`);
      return;
    }
    case 'patch': {
      const size = Number(opt('size', '4096')), replace = Number(opt('replace', '1792'));
      const before = readFileSync(exePath), after = patchSizeList(before, size, replace);
      if (after !== before) writeFileSync(exePath, after);
      console.log(`size list: ${readSizeList(readFileSync(exePath)).sizes.join(',')}${after === before ? ' (already patched)' : ''}`);
      return;
    }
    case 'unpatch': {
      const before = readFileSync(exePath), after = unpatchSizeList(before);
      if (after !== before) writeFileSync(exePath, after);
      console.log(`size list: ${readSizeList(readFileSync(exePath)).sizes.join(',')}; ${copyProblem() || 'copy matches the manifest'}`);
      return;
    }
    case 'host': console.log(buildHost()); return;
    case 'check': {
      const why = copyProblem();
      console.log(why ? `copy: ${why}` : `copy: ok (${COPY})`);
      if (existsSync(exePath)) { const s = readSizeList(readFileSync(exePath)); console.log(`size list: ${s.state} (${s.sizes.join(',')})`); }
      console.log(`host: ${hostCurrent() ? 'up to date' : 'missing or older than its source (caw-setup.ts host)'}`);
      process.exit(why ? 1 : 0);
    }
    default: console.log('usage: node tools/caw/caw-setup.ts check | copy --from <dir> | manifest | patch [--size n] [--replace n] | unpatch | host | --self-check'); process.exit(cmd ? 1 : 0);
  }
}

if (process.argv[1] && resolve(process.argv[1]) === import.meta.filename) main();
