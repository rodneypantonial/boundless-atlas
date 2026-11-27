// Puts the whole lots the stitcher carried (world-stitch.ts step 8, files res/<type>-<group>-<instance>.bin) into a CAW save
// as Lots/<world>_<lot id>.lot packages, the form CAW writes itself (docs/063 §8). Run it between a CAW save of the terrain
// and the CAW open that rebuilds routing. A lot is every res file whose instance holds a lot record 0xD063545B; layer files
// in the same folder are left alone. Existing .lot files of the same name are replaced.
//
// Usage: node tools/world-lots-inject.ts <name>.world <carry dir>   (the folder that holds res/)
//        node tools/world-lots-inject.ts --self-check
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const dbpf = await import(pathToFileURL(join(S3M, 'tools', 'dbpf.ts')).href);
const T_LOT = 0xd063545b;
type R = { type: number; group: number; instance: bigint; data: Buffer };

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
  mkdirSync(dir, { recursive: true });
  let n = 0;
  for (const [id, rs] of lots) { writeFileSync(join(dir, `${name}_${id.toString(16).padStart(16, '0')}.lot`), dbpf.writePackage(rs)); n += rs.length; }
  return [`${lots.length} lot packages (${n} resources) written to ${dir}`];
}

async function selfCheck() {
  const d = mkdtempSync(join(tmpdir(), 'lots-inject-'));
  try {
    mkdirSync(join(d, 'res'));
    const put = (t: number, g: number, i: bigint, s: string) => writeFileSync(join(d, 'res', `${t.toString(16).toUpperCase().padStart(8, '0')}-${g.toString(16).toUpperCase().padStart(8, '0')}-${i.toString(16).toUpperCase().padStart(16, '0')}.bin`), s);
    put(T_LOT, 0, 0xabcn, 'lot'); put(0x00b2d882, 7, 0xabcn, 'img'); put(0x4d1a5589, 0, 0xdefn, 'layer objects'); writeFileSync(join(d, 'res', '9063660E.bin'), 'roads');
    const w = join(d, 'W.world'), log = inject(w, d);
    assert.match(log[0], /^1 lot packages \(2 resources\)/);
    const files = readdirSync(join(d, 'W', 'Lots')); assert.deepEqual(files, ['W_0000000000000abc.lot']);
    const back = (await import(pathToFileURL(join(S3M, 'tools', 'world-gen.ts')).href)).readWorld(readFileSync(join(d, 'W', 'Lots', files[0]))).res as R[];
    assert.deepEqual(back.map((r: R) => r.type).sort(), [0x00b2d882, T_LOT]);
    assert.throws(() => inject(w, join(d, 'nowhere')), /ENOENT/);
    assert.ok(existsSync(join(d, 'W', 'Lots')));
  } finally { rmSync(d, { recursive: true, force: true }); }
  console.log('world-lots-inject self-check OK');
}

if (process.argv[1] && resolve(process.argv[1]) === resolve(import.meta.filename)) {
  const a = process.argv.slice(2);
  if (a.includes('--self-check')) await selfCheck();
  else if (a.length === 2) for (const l of inject(resolve(a[0]), resolve(a[1]))) console.log(l);
  else { console.error('usage: <name>.world <carry dir> | --self-check'); process.exit(2); }
}
