// Atlas reflection never invokes a method that ts3fixes swaps. A swap gives the method the hook's class, and Mono's
// MethodInfo.Invoke (PropertyInfo.GetValue / SetValue too) then throws TargetException "Unable to invoke an invalid target"
// (P1 seed on ScriptCore.ReferenceHashtable.Add, EA 1.69 2026-11-27). A delegate bound to the method runs the swapped body
// like EA's own callers (ts3fixes docs/508 egg-spot-check). Reads mods/atlas/src/*.cs; no build, no game.
//   node tools/swap-target-check.ts                  check the sources against docs/data/ts3fixes-swap-targets.txt
//   node tools/swap-target-check.ts --refresh <csv>  rewrite the list from sims3-modernization docs/data/swap-stack-audit.csv
//   node tools/swap-target-check.ts --self-check     the rules on synthetic snippets
// Rules, per GetMethod("N") / GetProperty("N") lookup (property N = get_N, set_N):
//   - the receiver resolves (typeof(T), or a Type variable set from typeof / FindType / GetType("...")) to a listed T::N, or
//     it does not resolve and N is a listed method name: the line must say "swap-safe:" (bound as a delegate, why it is
//     safe) or "not-swapped:" (the real type, checked not to be a listed target: Invoke allowed);
//   - a flagged lookup assigned to a variable: that variable is never used with .Invoke( / .GetValue( / .SetValue(.
// shortcut: a regex scan of one file at a time (no C# parser); a lookup built across helpers is missed. Upgrade if one slips.
import { readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const SRC = join(root, 'mods', 'atlas', 'src');
const LIST = join(root, 'docs', 'data', 'ts3fixes-swap-targets.txt');

export type Hit = { file: string; line: number; what: string; ok: boolean; why: string };

const short = (t: string) => t.split('.').pop()!;

export function loadList(text: string): Set<string> {
  return new Set(text.split(/\r?\n/).map((l) => l.trim()).filter((l) => l && !l.startsWith('#')));
}

export function fromCsv(csv: string): string[] {
  const rows = csv.split(/\r?\n/).slice(1).filter(Boolean);
  return [...new Set(rows.map((r) => { const c = r.split(','); return short(c[1]) + '::' + c[2]; }))].sort();
}

function resolveVar(text: string, v: string, before: number): string | null {
  const re = new RegExp(`\\b${v}\\s*=\\s*(?:typeof\\(([\\w.]+)\\)|\\w*FindType\\("([\\w.+]+)"\\)|[\\w.]*GetType\\("([\\w.+]+)"\\))`, 'g');
  let last: string | null = null;
  for (const m of text.slice(0, before).matchAll(re)) last = m[1] || m[2] || m[3];
  return last ? short(last) : null;
}

export function scan(file: string, text: string, list: Set<string>): Hit[] {
  text = text.replace(/\r\n/g, '\n');
  const names = new Set([...list].map((p) => p.split('::')[1]));
  const lines = text.split('\n');
  const out: Hit[] = [];
  let off = 0;
  lines.forEach((l, i) => {
    const lookup = /(typeof\(([\w.]+)\)|([A-Za-z_]\w*)(?:\.GetType\(\))?)\.(GetMethod|GetProperty)\("(\w+)"/g;
    for (const m of l.matchAll(lookup)) {
      const n = m[5];
      const ms = m[4] === 'GetProperty' ? ['get_' + n, 'set_' + n] : [n];
      const isGetType = !m[2] && m[1].endsWith('.GetType()');
      const ty = m[2] ? short(m[2]) : isGetType ? null : resolveVar(text, m[3], off + (m.index ?? 0));
      const listed = ty ? ms.some((x) => list.has(ty + '::' + x)) : ms.some((x) => names.has(x));
      if (!listed) continue;
      const what = (ty ?? '(' + m[1] + ')') + '::' + n;
      if (/not-swapped:/.test(l)) { out.push({ file, line: i + 1, what, ok: true, why: 'ok (not-swapped note)' }); continue; }
      const safe = /swap-safe:/.test(l);
      const v = /(?:^|[\s,(])([A-Za-z_]\w*)\s*=\s*[^=;]*$/.exec(l.slice(0, m.index))?.[1];
      const used = v ? new RegExp(`\\b${v}\\s*\\.\\s*(Invoke|GetValue|SetValue)\\(`).test(text) : false;
      out.push({ file, line: i + 1, what, ok: safe && !used,
        why: !safe ? 'swap target lookup without a "swap-safe:" note' : used ? `${v} is used with Invoke / GetValue / SetValue` : 'ok' });
    }
    off += l.length + 1;
  });
  return out;
}

function selfCheck() {
  const list = loadList('# c\nReferenceHashtable::Add\nRole::CreateRole\nFoo::get_Bar\n');
  const s = (t: string) => scan('x.cs', t, list);
  assert.equal(s('MethodInfo m = typeof(Role).GetMethod("CreateRole");').length, 1);
  assert.equal(s('MethodInfo m = typeof(Role).GetMethod("CreateRole");')[0].ok, false);
  assert.equal(s('MethodInfo m = typeof(Role).GetMethod("CreateRole"); // swap-safe: delegate\nF f = (F)Delegate.CreateDelegate(typeof(F), m);')[0].ok, true);
  assert.equal(s('MethodInfo m = typeof(Role).GetMethod("CreateRole"); // swap-safe: x\nm.Invoke(null, a);')[0].ok, false, 'invoke after a safe note');
  assert.equal(s('MethodInfo add = visited.GetType().GetMethod("Add", F);').length, 1, 'unresolved receiver, listed name');
  assert.equal(s('MethodInfo r = typeof(List<int>).GetMethod("Remove");').length, 0, 'name not listed');
  assert.equal(s('MethodInfo r = typeof(Other).GetMethod("Add");').length, 0, 'resolved, not listed');
  assert.equal(s('Type t = FindType("ScriptCore.ReferenceHashtable");\nMethodInfo a = t.GetMethod("Add");').length, 1, 'variable via FindType');
  assert.equal(s('PropertyInfo p = typeof(Foo).GetProperty("Bar");\nobject o = p.GetValue(x, null);')[0].ok, false, 'property getter');
  assert.equal(s('MethodInfo a = q.GetMethod("Add"); // not-swapped: q is PriorityQueue\nobject r = a.Invoke(q, x);')[0].ok, true, 'not-swapped note');
  assert.deepEqual(fromCsv('hook,target,method\nH.A,ScriptCore.ReferenceHashtable,Add,x\nH.B,Role,CreateRole,y\nH.C,Role,CreateRole,z\n'),
    ['ReferenceHashtable::Add', 'Role::CreateRole']);
  console.log('swap-target-check self-check: PASS (11 checks)');
}

const argv = process.argv.slice(2);
if (argv[0] === '--self-check') selfCheck();
else if (argv[0] === '--refresh') {
  const rows = fromCsv(readFileSync(argv[1], 'utf8'));
  writeFileSync(LIST, '# ts3fixes method swaps (Type::Method, type = last namespace segment): Atlas reflection never invokes these\n'
    + '# (tools/swap-target-check.ts). Refresh: node tools/swap-target-check.ts --refresh <sims3-modernization>/docs/data/swap-stack-audit.csv\n'
    + rows.join('\n') + '\n');
  console.log(`swap-target-check: ${rows.length} targets written`);
} else {
  const list = loadList(readFileSync(LIST, 'utf8'));
  const hits = readdirSync(SRC).filter((f) => f.endsWith('.cs')).sort().flatMap((f) => scan(f, readFileSync(join(SRC, f), 'utf8'), list));
  for (const h of hits) console.log(`${h.ok ? 'ok  ' : 'FAIL'} ${h.file}:${h.line} ${h.what}: ${h.why}`);
  const bad = hits.filter((h) => !h.ok).length;
  console.log(`swap-target-check: ${bad ? 'FAIL' : 'PASS'} (${list.size} targets, ${hits.length} lookups on them, ${bad} bad)`);
  process.exitCode = bad ? 1 : 0;
}
