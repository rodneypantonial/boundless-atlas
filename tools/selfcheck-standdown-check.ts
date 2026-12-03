// Every runtime self-check gates its feature's install: a FAIL stands the feature down with one line naming the first
// failed check, and nothing is installed after it (G-684). Reads native/atlas/*.cpp|*.inl; no build, no game.
//   node tools/selfcheck-standdown-check.ts               check the sources
//   node tools/selfcheck-standdown-check.ts --self-check  the rules on synthetic snippets
// shortcut: a source scan of each call site and the two lines after it, not a run with an injected failure (the installs
// stop at their link-stamp check under rundll32 before they reach the self-check); upgrade if a site grows longer.
import { readFileSync, readdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const dir = join(root, 'native', 'atlas');

// the self-checks a feature runs at install time, and how many call sites each has outside its own export
export const kRuntime: Record<string, number> = { SceneBoxSelfCheck: 1, SelfCheck: 5, LaSelfCheck: 1, BornSelfCheck: 1, SrSelfCheck: 1, PxSelfCheck: 1 };

type Site = { file: string; line: number; fn: string; ok: boolean; why: string };

// A call site stands down when, on its line or the two after: a log line says "self-check" and either names the first
// failed check ("first:") or turns the feature off, and the code returns or switches the feature off on the fail branch.
export function scan(file: string, text: string): Site[] {
  const lines = text.replace(/\r\n/g, '\n').split('\n');
  const out: Site[] = [];
  const call = /(?<![A-Za-z0-9_])(SceneBoxSelfCheck|SelfCheck|LaSelfCheck|BornSelfCheck|SrSelfCheck|PxSelfCheck)\(/;
  lines.forEach((l, i) => {
    const m = call.exec(l);
    if (!m) return;
    if (/^\s*(static\s+)?(bool|int|void)\s+\w+\(/.test(l)) return;          // the definition or a forward declaration
    if (/CALLBACK/.test(l)) return;                                         // the rundll32 export
    let h = i; while (h > 0 && !/^\S.*\)\s*\{\s*$/.test(lines[h])) h--;
    if (/CALLBACK/.test(lines[h])) return;                                  // inside a multi-line export
    const w = lines.slice(i, i + 3).join('\n');
    const logs = /Log\("[^"]*self-check[^"]*(first: %s|OwnReader off)/.test(w);
    const stops = /\breturn\b|=\s*(false|0)\s*;|!self\s*\?/.test(w);
    out.push({ file, line: i + 1, fn: m[1], ok: logs && stops, why: !logs ? 'no stand-down line naming the failed check' : !stops ? 'no return or switch-off on a fail' : '' });
  });
  return out;
}

function check(): void {
  const sites: Site[] = [];
  for (const f of readdirSync(dir).filter((f) => /\.(cpp|inl)$/.test(f)).sort()) sites.push(...scan(f, readFileSync(join(dir, f), 'utf8')));
  let bad = 0;
  for (const s of sites) if (!s.ok) { bad++; console.log(`STANDS NOT DOWN ${s.file}:${s.line} ${s.fn}: ${s.why}`); }
  for (const [fn, want] of Object.entries(kRuntime)) {
    const n = sites.filter((s) => s.fn === fn).length;
    if (n !== want) { bad++; console.log(`COUNT ${fn}: ${n} call sites, expected ${want} (a new site: add it here and give it a stand-down)`); }
  }
  console.log(`selfcheck-standdown-check: ${bad ? 'FAIL' : 'PASS'} (${sites.length} sites, ${bad} bad)`);
  if (bad) process.exitCode = 1;
}

function selfCheck(): void {
  let n = 0, bad = 0;
  const ck = (ok: boolean, what: string) => { n++; if (!ok) { bad++; console.log(`FAIL ${what}`); } };
  const one = (src: string) => scan('x.cpp', src);
  ck(one('  if (!SelfCheck()) { Log("w8192: SKIP self-check failed (first: %s)", g_firstFail); return; }')[0]?.ok === true, 'return with a named stand-down passes');
  ck(one('  if (!SelfCheck()) { Log("SKIP self-check failed"); return 0; }')[0]?.ok === false, 'a stand-down line without the failed check fails');
  ck(one('  if (!SelfCheck()) Log("SKIP self-check failed (first: %s)", g_firstFail);\n  Install();')[0]?.ok === false, 'logging and installing anyway fails');
  ck(one('  SelfCheck();\n  Install();')[0]?.ok === false, 'an ignored result fails');
  ck(one('  int self = BornSelfCheck();\n  if (!self) Log("atlas:born SKIP self-check failed (first: %s)", f);\n  const char* why = !self ? "SKIP" : NULL;')[0]?.ok === true, 'born: the result gates the swap');
  ck(one('  if (g_own && SrSelfCheck(NULL)) { Log("atlas:reader self-check FAIL: OwnReader off"); g_own = 0; }')[0]?.ok === true, 'reader: switched off');
  ck(one('static bool SelfCheck() {').length === 0 && one('static int LaSelfCheck();').length === 0, 'definitions and declarations are not call sites');
  ck(one('extern "C" void CALLBACK AtlasRebaseSelfCheck(HWND, HINSTANCE, LPSTR, int) { SelfCheck(); }').length === 0, 'the rundll32 export is not a call site');
  ck(one('  SelfCheckP3();').length === 0, 'a nested part (SelfCheckP3) is not a call site');
  ck(one('extern "C" void CALLBACK AtlasRebaseSelfCheck(HWND, HINSTANCE, LPSTR, int) {\n  SelfCheck();\n  SelfCheck();\n}').length === 0, 'calls inside a multi-line export are not call sites');
  console.log(`selfcheck-standdown-check self-check: ${bad ? 'FAIL' : 'PASS'} (${n} checks, ${bad} failed)`);
  if (bad) process.exitCode = 1;
}

if (process.argv[2] === '--self-check') selfCheck(); else check();
