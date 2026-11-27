// Every script-half call into an Atlas internal call stays behind Has(group): on TS3's Mono a missing internal call throws
// once and every later call jumps to address 0 (AtlasNative.cs, docs/031 §12), so a try/catch is no guard. The EIP 0 crash
// of 'rebase slidecheck' at [PagedLots] Probe=0 (2026-11-27, Rebase.SlideRefusal calling P1's Native.Version) was one such
// call. Reads mods/atlas/src/*.cs and the registration tables in native/atlas/*.cpp; no build, no game. tools/build-mod.ts
// refuses to build when this fails.
//   node tools/icall-guard-check.ts               check the sources
//   node tools/icall-guard-check.ts --self-check  the rules on synthetic snippets
// A call is guarded when (1) its method asks Has(k<group>) (or a group that implies it) before the call, or (2) its method
// is proven guarded by its callers: its name has at least one reference in mods/atlas/src, every reference is a call, and
// each of those calls is guarded by (1) or (2) (recursively; a cycle, a delegate or event use of the name, or a call
// outside any method is no proof). No file-wide rule any more: until 2026-11-27 a "home file" that asked Has anywhere
// covered every call in it, and Rings.RegenAfterPageIn / SaveBlock / TestBlock called RingsNative unguarded (EIP 0 at EA
// page-in with rings not registered).
// Also fails: a call to an extern no native table registers, and an extern declared in C# that no table registers.
// shortcut: methods match by name only (same-named methods and overloads count as callers too, which only makes the proof
// stricter), and a Has() anywhere earlier in the method counts, even in an unrelated block; upgrade to a C# parser if
// that lets a call through.
import { readFileSync, readdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');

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

type Method = { file: string; name: string; cls: string; inst: boolean; start: number; end: number };
let classes = new Set<string>();  // every class declared in the scanned sources (scanAll)
type Src = { file: string; lines: string[]; methods: Method[] };

function parse(file: string, text: string): Src {
  const lines = text.replace(/\r\n/g, '\n').split('\n').map(strip);
  const methods: Method[] = [];
  let cls = '';
  lines.forEach((l, i) => {
    const c = /\bclass\s+(\w+)/.exec(l); if (c) cls = c[1];
    if (!header.test(l)) return;
    const n = /(\w+)\s*\([^()]*\)\s*(\{.*)?$/.exec(l);
    if (methods.length) methods[methods.length - 1].end = i - 1;
    methods.push({ file, name: n ? n[1] : '?', cls, inst: !/\bstatic\b/.test(l), start: i, end: lines.length - 1 });
  });
  return { file, lines, methods };
}

const methodAt = (s: Src, i: number): Method | undefined => s.methods.find(m => i >= m.start && i <= m.end);

// Has(g) earlier in the call's own method: on its line before the call, or between the header and it
function localGuard(s: Src, m: Method | undefined, i: number, col: number, re: RegExp): boolean {
  if (!m) return false;
  if (re.test(s.lines[i].slice(0, col))) return true;
  for (let h = i - 1; h >= m.start; h--) {
    if (re.test(s.lines[h])) return true;
    // string missing = AtlasNative.Missing(k); if (missing != null) ... return / throw  (Missing is null exactly when Has)
    if (h + 1 < i && re.test(s.lines[h].replace(/\bMissing\(/, 'Has(')) && /missing\s*!=\s*null\).*\b(return|throw)\b/.test(s.lines[h + 1])) return true;
  }
  return false;
}

// every reference to m's name is a call that is itself guarded, and there is at least one; or m is an instance method
// and every `new <its class>(` is guarded (an instance made only behind Has: a task's Simulate, a hook's callbacks)
function callerGuard(m: Method, g: string, all: Src[], stack: Set<Method>): boolean {
  if (stack.has(m)) return false;
  stack.add(m);
  try {
    if (m.inst && m.cls && sitesGuarded(new RegExp(`\\bnew\\s+${m.cls}\\s*\\(`, 'g'), g, all, stack)) return true;
    const re = hasRe(g), ref = new RegExp(`(?:(\\w+)\\s*\\.\\s*)?(?<![\\w])${m.name}\\b(\\s*\\()?`, 'g');
    let refs = 0;
    for (const s of all)
      for (let i = 0; i < s.lines.length; i++)
        for (const r of s.lines[i].matchAll(ref)) {
          if (s.methods.some(x => x.start === i && x.name === m.name)) continue;   // a header of that name
          const q = r[1];  // qualifier: another class's member is not a caller; bare names reach m only from its own file
          if (q ? q !== m.cls && q !== 'this' && (!m.inst || classes.has(q)) : s.file !== m.file) continue;
          refs++;
          if (!r[2]) return false;                                                    // delegate / event use: an entry point
          const c = methodAt(s, i);
          if (!c || !(localGuard(s, c, i, r.index ?? 0, re) || callerGuard(c, g, all, stack))) return false;
        }
    return refs > 0;
  } finally { stack.delete(m); }
}

function sitesGuarded(ref: RegExp, g: string, all: Src[], stack: Set<Method>): boolean {
  const re = hasRe(g);
  let refs = 0;
  for (const s of all)
    for (let i = 0; i < s.lines.length; i++)
      for (const r of s.lines[i].matchAll(ref)) {
        refs++;
        const c = methodAt(s, i);
        if (!c || !(localGuard(s, c, i, r.index ?? 0, re) || callerGuard(c, g, all, stack))) return false;
      }
  return refs > 0;
}

export function scanAll(files: [string, string][], map: Map<string, string>): Bad[] {
  const all = files.map(([f, t]) => parse(f, t));
  classes = new Set(all.flatMap(s => s.methods.map(m => m.cls)));
  const bad: Bad[] = [];
  const natives = new Set([...map.keys()].map(k => k.split('::')[0]));
  for (const s of all) {
    const file = s.file;
    let cls = '';
    s.lines.forEach((l, i) => {
      const c = /\bclass\s+(\w+)/.exec(l); if (c) cls = c[1];
      const ext = /InternalCall\)\]\s*(?:(?:public|internal|private)\s+)?static\s+extern\s+[\w\[\]<>]+\s+(\w+)\s*\(/.exec(l);
      if (ext) { if (cls !== 'AtlasNative' && !map.has(`${cls}::${ext[1]}`)) bad.push({ file, line: i + 1, call: `${cls}::${ext[1]}`, why: 'extern registered by no native table' }); return; }
      for (const m of l.matchAll(/(?<![\w.])(\w*Native)\.([A-Z]\w*)\s*\(/g)) {
        if (m[1] === 'AtlasNative' || !natives.has(m[1])) continue;   // AtlasNative's own probes; Atlas.Native and others below
        const g = map.get(`${m[1]}::${m[2]}`);
        if (!g) { bad.push({ file, line: i + 1, call: `${m[1]}.${m[2]}`, why: 'calls an extern no native table registers' }); continue; }
        const meth = methodAt(s, i);
        if (localGuard(s, meth, i, m.index ?? 0, hasRe(g)) || (meth && callerGuard(meth, g, all, new Set()))) continue;
        bad.push({ file, line: i + 1, call: `${m[1]}.${m[2]}`, why: `no Has(${impliers(g).join(' or ')}) before it in ${meth ? meth.name : 'its method'}, and not every caller of it is guarded` });
      }
    });
  }
  return bad;
}

export function scan(file: string, text: string, map: Map<string, string>): Bad[] { return scanAll([[file, text]], map); }

function selfCheck(): void {
  const map = nativeMap([
    'static const AtlasIcall kIcs[] = { { "Atlas.Native::Version", 0 }, { "Atlas.Native::Micros", 0 } };\n  AtlasIcallsAdd(kIcGroupP1, "p1", kIcs, 2);\n' +
    'static const AtlasIcall kBornIcs[] = { { "Atlas.Native::BornCount", 0 } };\n  AtlasIcallsAdd(kIcGroupBorn, "born", kBornIcs, 1);',
    'static const AtlasIcall kIcs[] = { { "Atlas.RebaseNative::Version", 0 } };\n  if (!AtlasIcallsAdd(kIcGroupRebase, "rebase", kIcs, 1)) return 0;',
    'static const AtlasIcall kIcs[] = { { "Atlas.RingsNative::Tick", 0 }, { "Atlas.RingsNative::RegenOwed", 0 } };\n  AtlasIcallsAdd(kIcGroupRings, "rings", kIcs, 2);',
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
    ['PagedLots.cs', m('            int v = Native.Version();') + m('            if (!AtlasNative.Has(AtlasNative.kP1)) return;'), 1],   // no home-file rule any more
    // the 11-27 EA page-in crash shape (old Rings.cs): Start asks Has, RegenAfterPageIn (called from PagedLots) does not
    ['Rings.cs', '    public class RingsTask\n    {\n        public static void Start()\n        {\n            if (!AtlasNative.Has(AtlasNative.kRings)) return;\n            int l = RingsNative.Tick();\n        }\n'
      + '        public static void RegenAfterPageIn(ulong lotId)\n        {\n            if (RingsNative.RegenOwed(lotId) == 0) return;\n        }\n', 1],
    ['Rebase.cs', m('            if (!AtlasNative.Has(AtlasNative.kP1)) return null;\n            B();') + '        static void B()\n        {\n            int v = Native.Version();\n        }\n', 0],  // caller guarded
    ['Rebase.cs', m('            B();') + '        static void B()\n        {\n            int v = Native.Version();\n        }\n', 1],                                        // caller not guarded
    ['Rebase.cs', m('            if (!AtlasNative.Has(AtlasNative.kP1)) return null;\n            B();\n            Hook h = B;') + '        static void B()\n        {\n            int v = Native.Version();\n        }\n', 1], // delegate use: entry
    ['Rebase.cs', m('            if (!AtlasNative.Has(AtlasNative.kP1)) return null;\n            T t = new T();') + '    class T\n    {\n        public override void Simulate()\n        {\n            int v = Native.Version();\n        }\n', 0],  // instance made behind Has
    ['Rebase.cs', m('            string missing = AtlasNative.Missing(AtlasNative.kP1);\n            if (missing != null) return missing;\n            int v = Native.Version();'), 0],   // Missing == null exactly when Has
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
  return scanAll(readdirSync(sd).filter(f => f.endsWith('.cs')).sort().map(f => [f, readFileSync(join(sd, f), 'utf8')] as [string, string]), map);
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
