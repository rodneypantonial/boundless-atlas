// Packs a world as Create a World saves it into one .world package the game can list and load from InstalledWorlds
// (docs/017 §1). A CAW save is <name>.world (terrain, routing, paint: CAW-made at the world's size) plus the folder
// <name>\ with Layers\*.layer and Lots\*.lot, one package each. CAW's own export merges exactly these packages, adds
// its config tables and World.ini, deletes every resource of type 0x0477BD6A and wraps the result as a Sims3Pack
// (docs/002 §3 [verified, decompile]). This tool does the merge and the delete, nothing else: no config tables, no
// World.ini, no 0x06CE4804, no Sims3Pack. Whether the game needs one of those for a new game is [inferred: no] until
// the first load job (the lot-free CAW-form template of docs/014 run 2 passed the native load without them).
// Resource bodies are copied as stored (still compressed). The output holds the world creator's data: keep it out of git.
//
// Refuses: a resource key present twice with different bytes; a save with no lot (a world with no lots does not leave
// the loading screen, docs/014 §3.1) unless --allow-no-lots.
//
// Usage: node tools/world-pack.ts pack <name>.world <out>.world [--allow-no-lots]
//        node tools/world-pack.ts --self-check
// The sims3-modernization checkout (tools/world-gen.ts, tools/dbpf.ts) is found through S3M_ROOT, default
// ../sims-3-modernization next to this repo.
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const load = (f: string) => import(pathToFileURL(join(S3M, 'tools', f)).href);
const wg = await load('world-gen.ts'), dbpf = await load('dbpf.ts');

const T_EXPORT_DROP = 0x0477bd6a; // deleted by CAW's export
type Res = { type: number; group: number; instance: bigint; data: Buffer; memSize?: number };
const key = (r: Res) => `${r.type.toString(16).padStart(8, '0')}:${r.group.toString(16).padStart(8, '0')}:${r.instance.toString(16).padStart(16, '0')}`;
const parts = (dir: string, ext: string) => (existsSync(dir) ? readdirSync(dir).filter(f => f.toLowerCase().endsWith(ext)).sort().map(f => join(dir, f)) : []);

export function pack(worldFile: string, allowNoLots = false): { out: Buffer; log: string[] } {
  const folder = worldFile.replace(/\.world$/i, '');
  const layers = parts(join(folder, 'Layers'), '.layer'), lots = parts(join(folder, 'Lots'), '.lot');
  if (!lots.length && !allowNoLots) throw new Error(`no .lot file under ${join(folder, 'Lots')}: a world with no lots does not leave the loading screen (--allow-no-lots to pack it anyway)`);
  const seen = new Map<string, Res>(), res: Res[] = [];
  let dropped = 0, same = 0;
  for (const f of [worldFile, ...layers, ...lots]) for (const r of wg.readWorld(readFileSync(f)).res as Res[]) {
    if (r.type === T_EXPORT_DROP) { dropped++; continue; }
    const k = key(r), old = seen.get(k);
    if (old) { if (!old.data.equals(r.data)) throw new Error(`resource ${k} is in two packages with different bytes (second: ${f})`); same++; continue; }
    seen.set(k, r); res.push(r);
  }
  const out = dbpf.writePackage(res);
  return { out, log: [`${layers.length} layer and ${lots.length} lot packages merged into the world: ${res.length} resources, ${(out.length / 1048576).toFixed(1)} MB`, `${dropped} resource(s) of type 0x0477BD6A dropped, ${same} identical duplicate(s) skipped`] };
}

function selfCheck() {
  const d = mkdtempSync(join(tmpdir(), 'world-pack-'));
  try {
    const r = (type: number, instance: bigint, s: string, group = 0): Res => ({ type, group, instance, data: Buffer.from(s) });
    const w = join(d, 'W.world');
    writeFileSync(w, dbpf.writePackage([r(0x90624c1b, 1n, 'bounds'), r(T_EXPORT_DROP, 1n, ''), r(0x2ad195f2, 1n, 'height')]));
    assert.throws(() => pack(w), /no \.lot file/);
    assert.equal((wg.readWorld(pack(w, true).out).res as Res[]).length, 2);
    mkdirSync(join(d, 'W', 'Layers'), { recursive: true }); mkdirSync(join(d, 'W', 'Lots'));
    writeFileSync(join(d, 'W', 'Layers', 'a.layer'), dbpf.writePackage([r(0x03d86ea4, 5n, 'layer'), r(0x2ad195f2, 1n, 'height')])); // same key, same bytes
    writeFileSync(join(d, 'W', 'Lots', 'b.lot'), dbpf.writePackage([r(0xd063545b, 7n, 'lot'), r(0x77, 7n, 'x', 3)]));
    writeFileSync(join(d, 'W', 'Lots', 'notes.txt'), 'ignored');
    const p = pack(w), got = (wg.readWorld(p.out).res as Res[]).map(key);
    assert.deepEqual(got, ['90624c1b:00000000:0000000000000001', '2ad195f2:00000000:0000000000000001', '03d86ea4:00000000:0000000000000005', 'd063545b:00000000:0000000000000007', '00000077:00000003:0000000000000007']);
    assert.match(p.log[1], /^1 resource\(s\) of type 0x0477BD6A dropped, 1 identical/);
    writeFileSync(join(d, 'W', 'Lots', 'c.lot'), dbpf.writePackage([r(0xd063545b, 7n, 'other')]));
    assert.throws(() => pack(w), /two packages with different bytes/);
  } finally { rmSync(d, { recursive: true, force: true }); }
  console.log('world-pack self-check OK');
}

if (process.argv[1] && resolve(process.argv[1]) === resolve(import.meta.filename)) {
  const a = process.argv.slice(2), flags = a.filter(x => x.startsWith('--')), [cmd, src, dst] = a.filter(x => !x.startsWith('--'));
  if (flags.includes('--self-check')) selfCheck();
  else if (cmd === 'pack' && src && dst) {
    const { out, log } = pack(resolve(src), flags.includes('--allow-no-lots'));
    writeFileSync(resolve(dst), out); for (const l of log) console.log(l);
  } else { console.error('usage: pack <name>.world <out>.world [--allow-no-lots] | --self-check'); process.exit(2); }
}
