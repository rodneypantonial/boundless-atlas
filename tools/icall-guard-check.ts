// Every script-half call into an Atlas internal call stays behind Has(group): on TS3's Mono a missing internal call throws
// once and every later call jumps to address 0 (AtlasNative.cs, docs/031 §12), so a try/catch is no guard. The EIP 0 crash
// of 'rebase slidecheck' at [PagedLots] Probe=0 (2026-11-27, Rebase.SlideRefusal calling P1's Native.Version) was one such
// call. Reads mods/atlas/src/*.cs and the registration tables in native/atlas/*.cpp; no build, no game. tools/build-mod.ts
// refuses to build when this fails.
//   node tools/icall-guard-check.ts               check the sources
//   node tools/icall-guard-check.ts --self-check  the rules on synthetic snippets
// A call is guarded when (1) its method asks Has(k<group>) (or a group that implies it) before the call, or (2) its file is
// that group's home (kHome: the feature file whose entry points ask Has first) and the file asks Has(k<home>).
// Also fails: a call to an extern no native table registers, and an extern declared in C# that no table registers.
// shortcut: rule (2) trusts the home file's entry guards (a text scan, no call graph); upgrade to a call graph if a home
// file grows an entry point that skips its guard.
import { readFileSync, readdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');

// the feature file that owns each group: its entry points (Start, Boot, Install, task starts) ask Has before any call
export const kHome: Record<string, string[]> = {
  'Born.cs': ['kBorn'], 'FarDesc.cs': ['kFarDesc'], 'FarDock.cs': ['kHouseboat'], 'Freeze.cs': ['kFreeze'],
  'Houseboat.cs': ['kHouseboat'], 'LongRoute.cs': ['kLongRoute'], 'Oop.cs': ['kOop'], 'PagedLots.cs': ['kP1'],
  'Park.cs': ['kPlace'], 'Predict.cs': ['kStream'], 'ReaderGame.cs': ['kReader'], 'Rebase.cs': ['kRebase'],
  'Rings.cs': ['kRings'], 'SeedSims.cs': ['kSeed'],
};
// a group registered only after another one succeeded implies it: born, reader and stream are added after P1's
// "return 0" (pagedlots.cpp), place after freeze's (freeze.cpp)
export const kImplies: Record<string, string[]> = { kBorn: ['kP1'], kReader: ['kP1'], kStream: ['kP1'], kPlace: ['kFreeze'] };
const impliers = (g: string): string[] => [g, ...Object.keys(kImplies).filter(k => kImplies[k].includes(g))];

// "Class::Method" -> "k<Group>" from every AtlasIcall table and its AtlasIcallsAdd(kIcGroup<Group>, ..., table, ...)
export function nativeMap(cpp: string[]): Map<string, string> {
  const map = new Map<string, string>();
  for (const t of cpp) {
    const tables = new Map<string, string[]>();
    for (const m of t.matchAll(/const\s+AtlasIcall\s+(\w+)\[\]\s*=\s*\{([\s\S]*?)\};/g))
      tables.set(m[1], [...m[2].matchAll(/"Atlas\.(\w+)::(\w+)"/g)].map(x => `${x[1]}::${x[2]}`));
    for (const m of t.matchAll(/AtlasIcallsAdd\(kIcGroup(\w+),\s*"[^"]*",\s*(\w+)/g))
      for (const n of tables.get(m[2]) ?? []) map.set(n, 'k' + m[1]);
  }
  return map;
}

const strip = (l: string): string => l.replace(/"(?:[^"\\]|\\.)*"/g, '""').replace(/\/\/.*$/, '');
const header = /^\s*(?:(?:public|internal|private|protected|static|override|virtual|unsafe)\s+)+[\w<>\[\],. ]+\s+\w+\s*\([^)]*\)\s*(\{.*)?$/;
const hasRe = (g: string) => new RegExp(`\\bHas\\((?:AtlasNative\\.)?(?:${impliers(g).join('|')})\\)`);

export type Bad = { file: string; line: number; call: string; why: string };

export function scan(file: string, text: string, map: Map<string, string>): Bad[] {
  const lines = text.replace(/\r\n/g, '\n').split('\n').map(strip);
  const bad: Bad[] = [];
  const classes = new Set([...map.keys()].map(k => k.split('::')[0]));
  let cls = '';
  lines.forEach((l, i) => {
    const c = /\bclass\s+(\w+)/.exec(l); if (c) cls = c[1];
    const ext = /InternalCall\)\]\s*(?:(?:public|internal|private)\s+)?static\s+extern\s+[\w\[\]<>]+\s+(\w+)\s*\(/.exec(l);
    if (ext) { if (cls !== 'AtlasNative' && !map.has(`${cls}::${ext[1]}`)) bad.push({ file, line: i + 1, call: `${cls}::${ext[1]}`, why: 'extern registered by no native table' }); return; }
    for (const m of l.matchAll(/(?<![\w.])(\w*Native)\.([A-Z]\w*)\s*\(/g)) {
      if (m[1] === 'AtlasNative' || !classes.has(m[1])) continue;   // AtlasNative's own probes; Atlas.Native and others below
      const g = map.get(`${m[1]}::${m[2]}`);
      if (!g) { bad.push({ file, line: i + 1, call: `${m[1]}.${m[2]}`, why: 'calls an extern no native table registers' }); continue; }
      const re = hasRe(g);
      let ok = re.test(l.slice(0, m.index));
      for (let h = i - 1; !ok && h >= 0 && !header.test(lines[i]); h--) { if (re.test(lines[h])) ok = true; if (header.test(lines[h])) break; }
      if (!ok) ok = (kHome[file] ?? []).some(home => impliers(g).includes(home) && hasRe(home).test(lines.join('\n')));
      if (!ok) bad.push({ file, line: i + 1, call: `${m[1]}.${m[2]}`, why: `no Has(${impliers(g).join(' or ')}) before it in its method, and ${file} is not its home` });
    }
  });
  return bad;
}

function selfCheck(): void {
  const map = nativeMap([
    'static const AtlasIcall kIcs[] = { { "Atlas.Native::Version", 0 }, { "Atlas.Native::Micros", 0 } };\n  AtlasIcallsAdd(kIcGroupP1, "p1", kIcs, 2);\n' +
    'static const AtlasIcall kBornIcs[] = { { "Atlas.Native::BornCount", 0 } };\n  AtlasIcallsAdd(kIcGroupBorn, "born", kBornIcs, 1);',
    'static const AtlasIcall kIcs[] = { { "Atlas.RebaseNative::Version", 0 } };\n  if (!AtlasIcallsAdd(kIcGroupRebase, "rebase", kIcs, 1)) return 0;',
  ]);
  const m = (s: string) => `        static string A()\n        {\n${s}\n        }\n`;
  const cases: [string, string, number][] = [
    ['map', String(map.get('Native::BornCount') === 'kBorn' && map.get('RebaseNative::Version') === 'kRebase' ? 0 : 1), 0],
    ['Rebase.cs', m('            try { pv = Native.Version(); } catch (Exception) { }') + 'if (AtlasNative.Has(AtlasNative.kRebase)) {}', 1],   // the 11-27 crash
    ['Rebase.cs', m('            if (AtlasNative.Has(AtlasNative.kP1)) { try { pv = Native.Version(); } catch (Exception) { } }'), 0],
    ['Rebase.cs', m('            if (!AtlasNative.Has(AtlasNative.kP1)) return null;\n            int v = Native.Version();'), 0],
    ['Rebase.cs', m('            if (!AtlasNative.Has(AtlasNative.kBorn)) return null;\n            int v = Native.Micros();'), 0],    // born implies P1
    ['Rebase.cs', m('            if (AtlasNative.Has(AtlasNative.kP1)) return;') + m('            int v = Native.Version();'), 1],  // guard in another method
    ['Rebase.cs', '        static ulong S() { if (!AtlasNative.Has(AtlasNative.kP1)) return 0; return Native.Micros(); }', 0],
    ['Rebase.cs', '        static ulong S() { return Native.Micros(); }', 1],
    ['PagedLots.cs', m('            int v = Native.Version();') + '// Has(AtlasNative.kP1) in a comment only', 1],
    ['PagedLots.cs', m('            int v = Native.Version();') + m('            if (!AtlasNative.Has(AtlasNative.kP1)) return;'), 0],   // home file
    ['Predict.cs', m('            int n = Native.BornCount();') + m('            if (!AtlasNative.Has(AtlasNative.kStream)) return;'), 1], // stream does not imply born
    ['Rebase.cs', m('            if (AtlasNative.Has(AtlasNative.kRebase)) RebaseNative.Gone();'), 1],                     // unregistered extern
    ['Rebase.cs', '    public static class RebaseNative\n    {\n        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Gone();\n', 1],
    ['Rebase.cs', '    public static class RebaseNative\n    {\n        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Version();\n', 0],
  ];
  let fail = 0;
  cases.forEach(([f, t, want], k) => {
    const got = f === 'map' ? Number(t) : scan(f, t, map).length;
    if (got !== want) { fail++; console.log(`FAIL case ${k} (${f}): ${got} findings, want ${want}`); }
  });
  console.log(fail ? `icall-guard self-check: FAIL (${fail} of ${cases.length})` : `icall-guard self-check: PASS (${cases.length} cases)`);
  if (fail) process.exit(1);
}

export function checkSources(): Bad[] {
  const nd = join(root, 'native', 'atlas'), sd = join(root, 'mods', 'atlas', 'src');
  const map = nativeMap(readdirSync(nd).filter(f => f.endsWith('.cpp')).map(f => readFileSync(join(nd, f), 'utf8')));
  if (map.size < 50) return [{ file: 'native/atlas', line: 0, call: '', why: `only ${map.size} registered internal calls parsed (table format changed?)` }];
  return readdirSync(sd).filter(f => f.endsWith('.cs')).sort().flatMap(f => scan(f, readFileSync(join(sd, f), 'utf8'), map));
}

if (/icall-guard-check\.ts$/.test(process.argv[1] ?? '')) {
  if (process.argv.includes('--self-check')) selfCheck();
  else {
    const bad = checkSources();
    for (const b of bad) console.log(`FAIL mods/atlas/src/${b.file}:${b.line}: ${b.call}: ${b.why}`);
    console.log(bad.length ? `icall-guard: FAIL (${bad.length} unguarded)` : 'icall-guard: PASS (every internal call guarded)');
    if (bad.length) process.exit(1);
  }
}
