// Installs the Atlas region store plugin into Apex Radiance's restart host (docs/025 §6.1: the install step writes the
// Apex settings Atlas needs; the gate in atlas.asi only reads them).
//   node tools/atlas-oop-install.ts --bin <The Sims 3\Game\Bin> [--dll <atlas-oop.dll>] [--toml <ApexRadiance.toml>] [--dry-run]
//   node tools/atlas-oop-install.ts --bin <...> --uninstall [--toml <...>] [--dry-run]
//   node tools/atlas-oop-install.ts --self-check
// What it does: copies atlas-oop.dll next to ts3wrap.exe (the host loads plugins from its own folder only), and in
// ApexRadiance.toml sets [ui] restart_host = true and adds "atlas-oop.dll" to [oop] plugins. Only those two keys are
// touched: every other line, comment, order and line end stays as it was. Before the first write, a backup
// <toml>.atlas-bak (only when none is there: the first one is the user's own file). What the install changed is
// recorded in <toml>.atlas-install.json; --uninstall reverts exactly that and nothing else (a restart_host that was
// already on stays on, a plugins line that was there stays, a dll that was replaced comes back), then drops the record.
// Shapes it does not edit are refused, never guessed: quoted keys or table names, [[ui]] / [[oop]] arrays of tables,
// root dotted keys or inline tables for ui / oop, a multi-line plugins array, any multi-line array with "[" inside.
// Defaults: --dll native/atlas-oop/out/atlas-oop.dll; --toml <Documents>\Electronic Arts\The Sims 3\Apex Radiance\
// ApexRadiance.toml (TS3_USER overrides the Sims 3 user folder, as the sims3-modernization harness does).
// Cross-platform (paths only; the game itself runs on Windows).
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { copyFileSync, existsSync, mkdtempSync, readFileSync, renameSync, rmSync, writeFileSync, mkdirSync } from 'node:fs';
import { homedir, tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';

export const PLUGIN = 'atlas-oop.dll';
const ROOT = resolve(import.meta.dirname, '..');

// What an install changed in the toml, so an uninstall reverts exactly that.
export type TomlRecord = { uiTable?: boolean; restartHost?: { was: string | null }; oopTable?: boolean; pluginsLine?: boolean; plugin?: boolean };
export type Record_ = { toml: TomlRecord; dll?: { sha: string; prev: boolean } };

type Lines = { lines: string[]; eol: string };
const split = (text: string): Lines => {
  const lines = text.length ? text.split(/\r?\n/) : [];
  if (lines.length && lines[lines.length - 1] === '') lines.pop();
  return { lines, eol: text.includes('\r\n') ? '\r\n' : '\n' };
};
const join_ = (l: Lines) => (l.lines.length ? l.lines.join(l.eol) + l.eol : '');

// Throws on every shape this tool does not edit.
function refuseShapes(lines: string[]) {
  let depth = 0;  // open "[" of a value array across lines
  for (const raw of lines) {
    const l = raw.replace(/"(?:[^"\\]|\\.)*"|'[^']*'/g, '""').replace(/#.*/, '');  // strings and comments out
    const bad = (why: string) => { throw new Error(`unsupported toml shape (${why}): "${raw.trim()}" (edit by hand)`); };
    if (depth > 0) {
      if (l.includes('[')) bad('multi-line array with "[" inside');
      depth += (l.match(/\[/g) ?? []).length - (l.match(/\]/g) ?? []).length;
      continue;
    }
    if (/^\s*\[\[/.test(raw)) { if (/^\s*\[\[\s*(ui|oop)\s*\]\]/.test(raw)) bad('array of tables'); continue; }
    if (/^\s*\[\s*["']/.test(raw)) bad('quoted table name');
    if (/^\s*\[/.test(raw)) continue;  // a table header
    if (/^\s*["']/.test(raw)) bad('quoted key');
    if (/^\s*(ui|oop)\.\w+\s*=/.test(raw) || /^\s*(ui|oop)\s*=\s*\{/.test(raw)) bad('dotted key or inline table');
    const eq = l.indexOf('=');
    if (eq >= 0) depth = Math.max(0, (l.slice(eq).match(/\[/g) ?? []).length - (l.slice(eq).match(/\]/g) ?? []).length);
  }
}

function findTable(lines: string[], name: string) {
  const start = lines.findIndex(l => new RegExp(`^\\s*\\[\\s*${name}\\s*\\]\\s*(#.*)?$`).test(l));
  if (start < 0) return null;
  let end = start + 1;
  while (end < lines.length && !/^\s*\[/.test(lines[end])) end++;
  return { start, end };
}
function keyLine(lines: string[], t: { start: number; end: number }, key: string) {
  for (let i = t.start + 1; i < t.end; i++) if (new RegExp(`^\\s*${key}\\s*=`).test(lines[i])) return i;
  return -1;
}
const PLUGINS = /^(\s*plugins\s*=\s*)\[(.*)\](\s*(#.*)?)$/;
function parsePlugins(line: string) {
  const m = PLUGINS.exec(line);
  if (!m) throw new Error(`[oop] plugins is not a one-line array: "${line.trim()}" (edit by hand)`);
  const names = m[2].split(',').map(s => s.trim()).filter(Boolean).map(s => {
    const q = /^"([^"\\]*)"$|^'([^']*)'$/.exec(s);
    if (!q) throw new Error(`[oop] plugins entry ${s} is not a plain string (edit by hand)`);
    return q[1] ?? q[2];
  });
  return { m, names };
}

// Pure: the toml text with our two keys set, and the record of what changed.
export function editToml(text: string): { text: string; changes: string[]; record: TomlRecord } {
  const l = split(text), lines = l.lines, changes: string[] = [], record: TomlRecord = {};
  refuseShapes(lines);
  const ensure = (name: string) => {
    let t = findTable(lines, name);
    if (t) return { t, added: false };
    if (lines.length && lines[lines.length - 1].trim() !== '') lines.push('');
    lines.push(`[${name}]`);
    t = { start: lines.length - 1, end: lines.length };
    return { t, added: true };
  };
  const ui = ensure('ui');
  if (ui.added) record.uiTable = true;
  const i = keyLine(lines, ui.t, 'restart_host');
  if (i < 0) { lines.splice(ui.t.start + 1, 0, 'restart_host = true'); changes.push('[ui] restart_host = true (added)'); record.restartHost = { was: null }; }
  else if (!/^\s*restart_host\s*=\s*true\s*(#.*)?$/.test(lines[i])) {
    record.restartHost = { was: lines[i] };
    lines[i] = lines[i].replace(/=\s*[^#]*?(\s*#.*)?$/, (_m, c) => `= true${c ?? ''}`);
    changes.push('[ui] restart_host = true (was off)');
  }
  const oop = ensure('oop');
  if (oop.added) record.oopTable = true;
  const p = keyLine(lines, oop.t, 'plugins');
  if (p < 0) { lines.splice(oop.t.start + 1, 0, `plugins = ["${PLUGIN}"]`); changes.push(`[oop] plugins = ["${PLUGIN}"] (added)`); record.pluginsLine = true; }
  else {
    const { m, names } = parsePlugins(lines[p]);
    if (!names.some(n => n.toLowerCase() === PLUGIN)) {
      if (names.length >= 8) throw new Error('[oop] plugins already lists 8 plugins, the most the Apex host takes');
      lines[p] = `${m[1]}[${[...names, PLUGIN].map(n => `"${n}"`).join(', ')}]${m[3]}`;
      changes.push(`[oop] plugins: ${PLUGIN} added`);
      record.plugin = true;
    }
  }
  return { text: join_(l), changes, record };
}

// Pure: undoes exactly what the record says, on the current text (other edits made since stay).
export function revertToml(text: string, r: TomlRecord): { text: string; changes: string[] } {
  const l = split(text), lines = l.lines, changes: string[] = [];
  refuseShapes(lines);
  const oop = findTable(lines, 'oop');
  if (oop && (r.plugin || r.pluginsLine)) {
    const p = keyLine(lines, oop, 'plugins');
    if (p >= 0) {
      const { m, names } = parsePlugins(lines[p]);
      const rest = names.filter(n => n.toLowerCase() !== PLUGIN);
      if (r.pluginsLine && !rest.length) { lines.splice(p, 1); changes.push('[oop] plugins line removed (added by the install)'); }
      else if (rest.length !== names.length) { lines[p] = `${m[1]}[${rest.map(n => `"${n}"`).join(', ')}]${m[3]}`; changes.push(`[oop] plugins: ${PLUGIN} removed`); }
    }
  }
  const dropEmptyTable = (name: string) => {
    const t = findTable(lines, name);
    if (!t || lines.slice(t.start + 1, t.end).some(x => x.trim())) return;
    lines.splice(t.start, t.end - t.start);
    if (t.start > 0 && t.start === lines.length && !lines[t.start - 1].trim()) lines.splice(t.start - 1, 1);  // the blank line the install put before it
    changes.push(`[${name}] table removed (added by the install, now empty)`);
  };
  if (r.oopTable) dropEmptyTable('oop');
  const ui = findTable(lines, 'ui');
  if (ui && r.restartHost) {
    const i = keyLine(lines, ui, 'restart_host');
    if (i >= 0 && r.restartHost.was === null) { lines.splice(i, 1); changes.push('[ui] restart_host removed (added by the install)'); }
    else if (i >= 0) { lines[i] = r.restartHost.was; changes.push('[ui] restart_host put back as it was'); }
  }
  if (r.uiTable) dropEmptyTable('ui');
  return { text: join_(l), changes };
}

const sha = (p: string) => createHash('sha256').update(readFileSync(p)).digest('hex');
const writeChecked = (path: string, text: string) => {
  writeFileSync(path + '.atlas-tmp', text);
  renameSync(path + '.atlas-tmp', path);
  if (readFileSync(path, 'utf8') !== text) throw new Error(`${path}: read-back differs after the write`);
};

export function install(o: { bin: string; dll: string; toml: string; dryRun: boolean; uninstall: boolean }): string[] {
  const out: string[] = [];
  const say = (s: string) => { out.push(s); };
  if (!existsSync(join(o.bin, 'ts3wrap.exe'))) throw new Error(`no ts3wrap.exe in ${o.bin}: install Apex Radiance with its restart host (plugin host, Apex PR #158) first`);
  const target = join(o.bin, PLUGIN), prev = target + '.atlas-prev', recPath = o.toml + '.atlas-install.json';
  const act = o.dryRun ? 'would' : 'did';
  const before = existsSync(o.toml) ? readFileSync(o.toml, 'utf8') : '';
  if (o.uninstall) {
    if (!existsSync(recPath)) throw new Error(`no install record ${recPath}: nothing to revert (edit by hand)`);
    const rec = JSON.parse(readFileSync(recPath, 'utf8')) as Record_;
    if (rec.dll) {
      if (existsSync(target) && sha(target) !== rec.dll.sha) say(`${target} is not the installed build any more: left as it is`);
      else if (rec.dll.prev && existsSync(prev)) { if (!o.dryRun) renameSync(prev, target); say(`${act} put back the earlier ${PLUGIN}`); }
      else if (existsSync(target)) { if (!o.dryRun) rmSync(target); say(`${act} remove ${target}`); }
    }
    const { text, changes } = revertToml(before, rec.toml);
    for (const c of changes) say(`${act} revert ${c} in ${o.toml}`);
    if (!o.dryRun) {
      if (changes.length) writeChecked(o.toml, text);
      rmSync(recPath);
      say(`${recPath}: removed`);
    }
    return out;
  }
  if (!existsSync(o.dll)) throw new Error(`no ${o.dll}: build it (native/atlas-oop/build.cmd) or pass --dll`);
  const old: Record_ | null = existsSync(recPath) ? JSON.parse(readFileSync(recPath, 'utf8')) : null;
  const rec: Record_ = { toml: { ...(old?.toml ?? {}) }, dll: old?.dll };
  const { text, changes, record } = editToml(before);
  Object.assign(rec.toml, record);  // a second install adds to the first record, never forgets what the first changed
  if (existsSync(target) && sha(target) === sha(o.dll)) say(`${target} already this build (sha256 ${sha(o.dll).slice(0, 12)})`);
  else {
    const keepPrev = existsSync(target) && !rec.dll;  // someone else's dll: kept to put back at uninstall
    if (!o.dryRun) { if (keepPrev) copyFileSync(target, prev); copyFileSync(o.dll, target); }
    say(`${act} copy ${o.dll} -> ${target} (sha256 ${sha(o.dll).slice(0, 12)})${keepPrev ? `, earlier one kept as ${prev}` : ''}`);
    rec.dll = { sha: sha(o.dll), prev: keepPrev || !!rec.dll?.prev };
  }
  if (!changes.length) say(`${o.toml}: already set`);
  for (const c of changes) say(`${act} set ${c} in ${o.toml}`);
  if (!o.dryRun) {
    mkdirSync(dirname(o.toml), { recursive: true });
    if (before && !existsSync(o.toml + '.atlas-bak')) { writeFileSync(o.toml + '.atlas-bak', before); say(`backup ${o.toml}.atlas-bak`); }
    if (changes.length) writeChecked(o.toml, text);
    writeFileSync(recPath, JSON.stringify(rec, null, 1) + '\n');
    say(`${o.toml}: written and read back; record ${recPath}`);
  }
  return out;
}

function selfCheck() {
  // edits only our keys, keeps comments, order and CRLF; the record says what changed
  const a = editToml('# Apex\r\n[ui]\r\ndeveloper_mode = false\r\n\r\n[patches.Mimalloc]\r\nenabled = true\r\n');
  assert.equal(a.text, '# Apex\r\n[ui]\r\nrestart_host = true\r\ndeveloper_mode = false\r\n\r\n[patches.Mimalloc]\r\nenabled = true\r\n\r\n[oop]\r\nplugins = ["atlas-oop.dll"]\r\n');
  assert.deepEqual(a.record, { restartHost: { was: null }, oopTable: true, pluginsLine: true });
  assert.equal(revertToml(a.text, a.record).text, '# Apex\r\n[ui]\r\ndeveloper_mode = false\r\n\r\n[patches.Mimalloc]\r\nenabled = true\r\n');  // exact
  assert.deepEqual(editToml(a.text).changes, []);  // idempotent
  const b = editToml('[ui]\nrestart_host = false # off\n[oop]\nplugins = ["other.dll"]\n[x]\nplugins = []\n');
  assert.equal(b.text, '[ui]\nrestart_host = true # off\n[oop]\nplugins = ["other.dll", "atlas-oop.dll"]\n[x]\nplugins = []\n');
  assert.equal(revertToml(b.text, b.record).text, '[ui]\nrestart_host = false # off\n[oop]\nplugins = ["other.dll"]\n[x]\nplugins = []\n');
  // restart_host already on and the plugin already listed: nothing recorded, so an uninstall changes nothing
  const c = editToml('[ui]\nrestart_host = true\n[oop]\nplugins = [\'Atlas-OOP.dll\']\n');
  assert.deepEqual(c.changes, []); assert.deepEqual(c.record, {});
  assert.equal(revertToml(c.text, c.record).text, c.text);
  assert.equal(editToml('').text, '[ui]\nrestart_host = true\n\n[oop]\nplugins = ["atlas-oop.dll"]\n');
  assert.equal(revertToml(editToml('').text, editToml('').record).text, '');
  assert.throws(() => editToml('[oop]\nplugins = [\n "a.dll",\n]\n'), /one-line array/);
  assert.throws(() => editToml('[oop]\nx = [\n  [1, 2],\n]\nplugins = []\n'), /multi-line array with "\[" inside/);
  assert.throws(() => editToml('ui.restart_host = false\n'), /dotted key/);
  assert.throws(() => editToml('[ui]\n"restart_host" = false\n'), /quoted key/);
  assert.throws(() => editToml('["oop"]\nplugins = []\n'), /quoted table name/);
  assert.throws(() => editToml('[[oop]]\nplugins = []\n'), /array of tables/);
  assert.throws(() => editToml('[oop]\nplugins = ["1","2","3","4","5","6","7","8"]\n'), /8 plugins/);
  assert.equal(editToml('[a]\nx = [ "[not a header]" ]\n[ui]\nrestart_host=true\n[oop]\nplugins = []\n').text,
    '[a]\nx = [ "[not a header]" ]\n[ui]\nrestart_host=true\n[oop]\nplugins = ["atlas-oop.dll"]\n');  // "[" in a string is fine
  // a full round in a temp folder: dry run writes nothing, install, again (no change), uninstall back to the start
  const tmp = mkdtempSync(join(tmpdir(), 'atlas-oop-install-'));
  try {
    const bin = join(tmp, 'Bin'), dll = join(tmp, 'atlas-oop.dll'), toml = join(tmp, 'Apex Radiance', 'ApexRadiance.toml');
    mkdirSync(bin); mkdirSync(dirname(toml));
    const start = '[ui]\nrestart_host = false\n';
    writeFileSync(join(bin, 'ts3wrap.exe'), 'host'); writeFileSync(dll, 'plugin'); writeFileSync(join(bin, PLUGIN), 'older'); writeFileSync(toml, start);
    const o = { bin, dll, toml, dryRun: true, uninstall: false };
    assert.ok(install(o).some(l => l.startsWith('would copy')));
    assert.ok(readFileSync(join(bin, PLUGIN), 'utf8') === 'older' && readFileSync(toml, 'utf8') === start && !existsSync(toml + '.atlas-bak') && !existsSync(toml + '.atlas-install.json'));
    install({ ...o, dryRun: false });
    assert.equal(readFileSync(join(bin, PLUGIN), 'utf8'), 'plugin');
    assert.equal(readFileSync(toml, 'utf8'), '[ui]\nrestart_host = true\n\n[oop]\nplugins = ["atlas-oop.dll"]\n');
    assert.equal(readFileSync(toml + '.atlas-bak', 'utf8'), start);
    writeFileSync(toml + '.atlas-bak', 'the user\'s first file');  // a later install never overwrites the backup
    assert.deepEqual(install({ ...o, dryRun: false }).filter(l => l.startsWith('did')), []);
    assert.equal(readFileSync(toml + '.atlas-bak', 'utf8'), 'the user\'s first file');
    install({ ...o, dryRun: false, uninstall: true });
    assert.equal(readFileSync(join(bin, PLUGIN), 'utf8'), 'older');  // the replaced dll is back
    assert.equal(readFileSync(toml, 'utf8'), start);                  // exactly as before the install
    assert.ok(!existsSync(toml + '.atlas-install.json'));
    assert.throws(() => install({ ...o, dryRun: false, uninstall: true }), /no install record/);
    rmSync(join(bin, 'ts3wrap.exe'));
    assert.throws(() => install(o), /no ts3wrap\.exe/);
  } finally { rmSync(tmp, { recursive: true, force: true }); }
  console.log('atlas-oop-install self-check: PASS');
}

if (process.argv[1]?.endsWith('atlas-oop-install.ts')) {
  const args = process.argv.slice(2);
  const opt = (k: string) => { const i = args.indexOf(k); return i >= 0 ? args[i + 1] : undefined; };
  try {
    if (args.includes('--self-check')) selfCheck();
    else {
      const bin = opt('--bin');
      if (!bin) throw new Error('usage: node tools/atlas-oop-install.ts --bin <Game\\Bin> [--dll <file>] [--toml <file>] [--dry-run] [--uninstall] | --self-check');
      const user = process.env.TS3_USER ?? join(homedir(), 'Documents', 'Electronic Arts', 'The Sims 3');
      for (const l of install({ bin: resolve(bin), dll: resolve(opt('--dll') ?? join(ROOT, 'native', 'atlas-oop', 'out', PLUGIN)),
        toml: resolve(opt('--toml') ?? join(user, 'Apex Radiance', 'ApexRadiance.toml')), dryRun: args.includes('--dry-run'), uninstall: args.includes('--uninstall') })) console.log(l);
    }
  } catch (e) { console.error(`atlas-oop-install: ${(e as Error).message}`); process.exit(1); }
}
