// Offline whole-lot census (docs/013, package C0 = docs/007 P0): for each lot of a save, what a whole-lot page would
// hold, what points out of it, and who points in. Reads copies only; no game run.
//   node tools/lot-census.ts <save.sims3 folder | .nhd | .world> [...] [--out game-copy/census] [--drop <regex>]
//        [--holder-drop <regex>] [--pin-inbound 25] [--top 8]
//   node tools/lot-census.ts --self-check        synthetic fixtures, no game data
// Output per save: <out>/<name>-lots.csv (one row per lot), -classes.csv (class family totals), -holders.csv
// (inbound holders), -shared.csv (shared owned records per class); a summary goes to stdout. A .world file gives
// counts, bytes and pin classes only (its object records carry no script index).
// Three arms per save: no list, static list (--drop, default STATIC_DEFAULT), static list without Sim objects.
//
// Inputs, both inside the save's .nhd package:
// - script stream, resource 0x06B981ED ("OBJS"): header (version, tag, class count, record count, class table offset,
//   record offset table, resource key table), records in index order. A record is a type byte and a body; object
//   bodies follow the field list of their class table entry. References are 1-based record indices.
// - lot object list, resource 0x4D1A5589, instance = lot id: found by scanning for object record heads (id, version
//   10, component hash list); the count is checked against the head scan of the same resource.
// A lot's script objects come from its group record (`ScriptCore.ScriptObjectGroup`: lot id, then a data record with
// the object list and the id list).
//
// Cut rules (docs/007 section 3): the walk from a lot's objects stops at any other script object with an id (object
// token), at `SimDescription` (description token), at `Household` (household token) and at drop-list classes (null
// token). `Lot` is already written as a bare lot id by EA's own formatter. Everything else reached is owned by the page.
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, readFileSync, readdirSync, statSync, writeFileSync } from 'node:fs';
import { basename, join } from 'node:path';
import { parseArgs } from 'node:util';
import { parseLot, readResources, type Res } from './world-stitch.ts';

export const OBJS = 0x06b981ed, LOT_OBJECTS = 0x4d1a5589;

// ---- script stream ----------------------------------------------------------------------------------------------
export type TypeNode = { name: string; args?: TypeNode[] };
export type Cls = { type: TypeNode; name: string; fields: { name: string; code: number }[] | null };
export type Stream = {
  n: number; classes: Cls[]; off: Uint32Array; end: Uint32Array; cls: Int32Array; code: Uint8Array;
  refStart: Uint32Array; refs: Int32Array; opaque: Uint8Array; lotRefs: Map<number, bigint[]>; buf: Buffer;
  u64: (rec: number, at: number) => bigint; str: (rec: number) => string | null;
};
const PRIM_SIZE: Record<number, number> = { 2: 1, 3: 1, 4: 2, 5: 8, 6: 16, 7: 8, 8: 2, 9: 4, 10: 8, 11: 1, 12: 4, 13: 2, 14: 4, 15: 8 };
const PRIM_NAME: Record<string, number> = { 'System.Boolean': 2, 'System.Byte': 3, 'System.Char': 4, 'System.DateTime': 5, 'System.Decimal': 6, 'System.Double': 7,
  'System.Int16': 8, 'System.Int32': 9, 'System.Int64': 10, 'System.SByte': 11, 'System.Single': 12, 'System.UInt16': 13, 'System.UInt32': 14, 'System.UInt64': 15 };
const typeName = (t: TypeNode): string => t.args ? `${t.name}<${t.args.map(typeName).join(',')}>` : t.name;
class Bad extends Error {}

export function parseStream(o: Buffer): Stream {
  const version = o.readInt32LE(0);
  if (version < 1280 || version >= 1536 || o.readInt32LE(4) !== 1397375567) throw new Error(`script stream version ${version} or tag not supported`);
  const nCls = o.readInt32LE(8), n = o.readInt32LE(12), clsTab = o.readInt32LE(16), offTab = o.readInt32LE(20);
  let p = 0, lim = o.length;
  const need = (k: number) => { if (p + k > lim) throw new Bad('overrun'); };
  const u8 = () => { need(1); return o[p++]; };
  const i32 = () => { need(4); p += 4; return o.readInt32LE(p - 4); };
  const cuint = () => { let v = 0, b; do { b = u8(); v = (v << 7) | (b & 0x7f); } while (b & 0x80); return v >>> 0; };
  const cint = () => { let v = 0, m = -1, b; do { b = u8(); v = (v << 7) | (b & 0x7f); m <<= 7; } while (b & 0x80); m >>= 1; return (v + m) ^ m; };
  const str = () => { let len = 0, sh = 0, b; do { b = u8(); len |= (b & 0x7f) << sh; sh += 7; } while (b & 0x80); need(len); p += len; return o.toString('utf8', p - len, p); }; // .NET length prefix: low group first

  const typeAt = (): TypeNode => {
    const b = u8();
    if (b === 0) return { name: str() };
    if (b === 1) return { name: typeName(typeAt()) + '*' };
    if (b === 2) return { name: typeName(typeAt()) + '&' };
    if (b === 3) return { name: typeName(typeAt()) + '[]' };
    if (b === 4) return { name: str() + '+<>' };
    if ((b & 0xf0) === 0x10) return { name: `${typeName(typeAt())}[${','.repeat(b & 0xf)}]` };
    if ((b & 0xf0) === 0x20) { const def = typeAt(), args: TypeNode[] = []; for (let i = 0; i <= (b & 0xf); i++) args.push(typeAt()); return { name: def.name, args }; }
    throw new Error(`class table: type tag ${b} at ${p - 1}`);
  };
  p = clsTab; lim = o.length;
  const classes: Cls[] = [];
  for (let i = 0; i < nCls; i++) {
    const type = typeAt(), nf = cint();
    const fields = nf < 0 ? null : Array.from({ length: nf }, () => ({ name: str(), code: u8() }));
    classes.push({ type, name: typeName(type), fields });
  }
  const off = new Uint32Array(n), end = new Uint32Array(n);
  for (let i = 0; i < n; i++) off[i] = o.readUInt32LE(offTab + 4 * i);
  const order = [...off.keys()].sort((a, b) => off[a] - off[b]);
  order.forEach((r, k) => { end[r] = k + 1 < n ? off[order[k + 1]] : offTab; });

  const cls = new Int32Array(n).fill(-1), code = new Uint8Array(n), opaque = new Uint8Array(n), refStart = new Uint32Array(n + 1);
  const lotRefs = new Map<number, bigint[]>();
  let out: number[] = [], lots: bigint[] = [];
  const all: number[][] = new Array(n);
  const ref = () => { const v = i32(); if (v < 0 || v > n) throw new Bad('reference out of range'); if (v) out.push(v - 1); };
  const clsAt = (ci: number) => { const c = classes[ci]; if (!c) throw new Bad('class index'); return c; };
  // The code of a value written by static type (dictionary keys and values): 1 = reference.
  const staticCodes = (t: TypeNode): number[] => {
    const nm = typeName(t);
    if (PRIM_NAME[nm]) return [PRIM_NAME[nm]];
    if (nm === 'Sims3.SimIFace.ResourceKey') return [25];
    if (nm === 'System.Type') return [26];
    if (nm === 'System.String' || nm === 'System.Object' || t.args || nm.endsWith(']')) return [1];
    return [1, 23]; // a class (reference) or an enum; the record length decides
  };
  const value = (c: number, want?: string): void => {
    switch (c) {
      case 0: return;
      case 1: return ref();
      case 16: { const k = clsAt(i32()); return body(k, false); }
      case 17: throw new Bad('inline array');
      case 18: clsAt(cuint()); return;
      case 26: { const v = cuint(); if (v) clsAt(v - 1); return; }
      case 19: case 22: { const len = c === 22 ? cuint() : brokenInt(); const stop = p + len; need(len); const save = [out.length, lots.length];
        try { const l0 = lim; lim = stop; try { value(16); } finally { lim = l0; } if (p !== stop) throw new Bad('protected length'); }
        catch (e) { if (!(e instanceof Bad)) throw e; out.length = save[0]; lots.length = save[1]; cur.opaque = 1; }
        p = stop; return; }
      case 20: { clsAt(cint()); cur.opaque = 1; p = lim; return; } // group marshaler token: body format belongs to the marshaler
      case 21: case 23: { const k = clsAt(c === 23 ? cint() : brokenInt()); if (want && k.name !== want) throw new Bad('enum class'); const t = u8(); if (!PRIM_SIZE[t]) throw new Bad('enum base'); need(PRIM_SIZE[t]); p += PRIM_SIZE[t]; return; }
      case 24: { if (!i32()) return; p -= 4; ref(); ref(); ref(); ref(); return; } // method: declaring type, name, parameter types, generic arguments
      case 25: i32(); return;
      default: if (!PRIM_SIZE[c]) throw new Bad(`type code ${c}`); need(PRIM_SIZE[c]); p += PRIM_SIZE[c];
    }
  };
  const brokenInt = () => { let v = 0, m = -1; for (;;) { const b = u8(); v = (v << 7) | (b & 0x7f); m <<= 7; if (!(b & 0x80)) break; p += 3; } m >>= 1; return (v + m) ^ m; };
  const elemType = (): [number, string?] => {
    const c = u8();
    if (c === 16) { clsAt(i32()); return [1]; }
    if (c === 17) { elemType(); return [1]; }
    if (c === 23) return [23, clsAt(cint()).name];
    if (c === 21) return [21, clsAt(brokenInt()).name];
    if (PRIM_SIZE[c] || c === 18 || c === 26 || c === 25) return [c];
    throw new Bad(`array element code ${c}`);
  };
  const cur = { opaque: 0 };
  // Bodies EA writes through a formatter instead of a field list (ScriptCore formatters and IPersistable classes).
  const custom = (k: Cls): boolean => {
    const nm = k.type.name, g = k.type.args;
    if (nm === 'System.String') { str(); return true; }
    if (g && /^System\.Collections\.Generic\.(List|Queue|Stack)`1$/.test(nm) || nm === 'System.Collections.ArrayList') { ref(); return true; }
    if (nm === 'System.Collections.Hashtable') { for (let c = cuint(); c > 0; c--) { ref(); ref(); } return true; }
    if (g && /^System\.Collections\.Generic\.(Dictionary|SortedList)`2$/.test(nm)) {
      const start = p, base = out.length;
      for (const kc of staticCodes(g[0])) for (const vc of staticCodes(g[1])) {
        p = start; out.length = base;
        try { for (let c = cuint(); c > 0; c--) { value(kc, typeName(g[0])); value(vc, typeName(g[1])); } if (p === lim) return true; } catch (e) { if (!(e instanceof Bad)) throw e; }
      }
      throw new Bad('dictionary body');
    }
    if (nm === 'ScriptCore.ScriptObjectGroup') { need(8); p += 8; ref(); return true; }
    if (nm === 'Sims3.Gameplay.Core.Lot' || nm === 'Sims3.Gameplay.Core.WorldLot') { need(8); lots.push(o.readBigUInt64LE(p)); p += 8; return true; }
    if (nm === 'Sims3.SimIFace.PersistStatic' || nm === 'Sims3.Gameplay.Socializing.STCData') { ref(); return true; }
    if (nm === 'Sims3.SimIFace.PersistStatic+PersistVariable') { ref(); str(); ref(); return true; }
    if (nm === 'Sims3.Gameplay.Utilities.AlarmManager') { if (lim - p < 4) throw new Bad('alarm manager'); p = lim - 4; ref(); return true; } // counters, then the timer list reference
    if (nm === 'Sims3.Gameplay.Socializing.SocialRule') { p += 2; str(); str(); p += 5; str(); return true; }
    return false;
  };
  const body = (k: Cls, top: boolean): void => {
    if (custom(k)) return;
    if (k.fields?.length) { for (const f of k.fields) value(f.code); return; }
    if (!top) { if (k.fields === null) throw new Bad('inline body of a class without a field list'); return; } // empty struct
    if (p === lim) return;
    // Unknown formatter body. Delegates fit "count, then (target, method) pairs"; anything else is counted as opaque.
    const start = p, base = out.length;
    try { const c = cuint(); if (c > 0 && p + 8 * c === lim) { for (let i = 0; i < c; i++) { ref(); ref(); } return; } } catch (e) { if (!(e instanceof Bad)) throw e; }
    p = start; out.length = base;
    if (lim - p === 8) { try { ref(); ref(); return; } catch (e) { if (!(e instanceof Bad)) throw e; p = start; out.length = base; } } // single-cast delegate
    cur.opaque = 1; p = lim;
  };
  for (let r = 0; r < n; r++) {
    p = off[r]; lim = end[r]; out = []; lots = []; cur.opaque = 0;
    try {
      const c = u8(); code[r] = c;
      if (c === 16) { const ci = i32(); cls[r] = ci; body(clsAt(ci), true); }
      else if (c === 17) {
        const len = i32(), [ec, want] = elemType();
        if (PRIM_SIZE[ec] && ![2, 4, 5, 6].includes(ec)) { need(len * PRIM_SIZE[ec]); p += len * PRIM_SIZE[ec]; }
        else for (let i = 0; i < len; i++) value(ec, want);
      } else if (c === 20) { cls[r] = cint(); cur.opaque = 1; p = lim; }
      else value(c);
      if (p !== lim) throw new Bad(`record ${r}: ${lim - p} bytes left`);
    } catch (e) { if (!(e instanceof Bad)) throw e; out = []; lots = []; cur.opaque = 2; }
    opaque[r] = cur.opaque; all[r] = out;
    if (lots.length) lotRefs.set(r, lots);
  }
  let total = 0;
  for (let r = 0; r < n; r++) { refStart[r] = total; total += all[r].length; }
  refStart[n] = total;
  const refs = new Int32Array(total);
  for (let r = 0; r < n; r++) refs.set(all[r], refStart[r]);
  return { n, classes, off, end, cls, code, refStart, refs, opaque, lotRefs, buf: o,
    u64: (rec, at) => o.readBigUInt64LE(off[rec] + at),
    str: rec => { if (code[rec] !== 16 || classes[cls[rec]]?.name !== 'System.String') return null; p = off[rec] + 5; lim = end[rec]; return str(); } };
}
export const className = (s: Stream, r: number): string => s.code[r] === 16 || s.code[r] === 20 ? s.classes[s.cls[r]].name : s.code[r] === 17 ? '<array>' : s.code[r] === 24 ? '<method>' : `<boxed ${s.code[r]}>`;


// ---- lot object list --------------------------------------------------------------------------------------------
// One entry per object: the record head (id, version 10, component count, component hashes) and, inside the record, the
// script component (class name, flag byte, index into the script stream). `bytes` runs to the next head.
export type LotObject = { id: bigint; at: number; bytes: number; cls: string; index: number };
type Head = { at: number; hashes: number[] };
const headsAt = (b: Buffer): Head[] => {
  const out: Head[] = [];
  for (let q = 0; q + 20 <= b.length; q++) {
    if (b[q + 8] !== 10 || b.readUInt32LE(q + 8) !== 10) continue;
    const n = b.readUInt32LE(q + 12);
    if (n < 1 || n > 40 || q + 16 + 4 * n > b.length || b.readUInt32LE(q + 4) === 0) continue;
    const hashes = Array.from({ length: n }, (_, i) => b.readUInt32LE(q + 16 + 4 * i));
    if (new Set(hashes).size === n && hashes.every(h => h > 0xffff)) out.push({ at: q, hashes });
  }
  return out;
};
const CLASS_NAME = /^[A-Za-z_][\w.+`]*\.[\w+`]+$/;
// classOf: class of a script record, used to confirm a script component; null for a world file (name pattern only).
export function scanLots(bodies: Buffer[], classOf: ((index: number) => string | null) | null): { objects: LotObject[]; head: number; unmatched: number }[] {
  const cand = bodies.map(headsAt), freq = new Map<number, number>();
  for (const c of cand) for (const h of c) for (const x of h.hashes) freq.set(x, (freq.get(x) ?? 0) + 1);
  const min = Math.min(3, Math.max(1, ...freq.values())); // a real component hash repeats; a chance match does not
  return bodies.map((b, k) => {
    const heads = cand[k].filter(h => h.hashes.every(x => freq.get(x)! >= min)).filter((h, i, a) => i === 0 || h.at >= a[i - 1].at + 16 + 4 * a[i - 1].hashes.length);
    const objects: LotObject[] = [];
    let unmatched = 0;
    heads.forEach((h, i) => {
      const end = i + 1 < heads.length ? heads[i + 1].at : b.length;
      let found: LotObject | undefined;
      for (let q = h.at + 16 + 4 * h.hashes.length; q + 10 < end && !found; q++) {
        const len = b.readUInt32LE(q);
        if (len < 3 || len > 300 || q + 4 + len + 5 > end || b[q + 4 + len] > 1) continue;
        const index = b.readInt32LE(q + 5 + len);
        const name = b.toString('latin1', q + 4, q + 4 + len);
        if (classOf ? classOf(index) === name : CLASS_NAME.test(name)) found = { id: b.readBigUInt64LE(h.at), at: h.at, bytes: end - h.at, cls: name, index: classOf ? index : -1 };
      }
      if (found) objects.push(found); else { unmatched++; objects.push({ id: b.readBigUInt64LE(h.at), at: h.at, bytes: end - h.at, cls: '?no script', index: -1 }); }
    });
    return { objects, head: heads.length ? heads[0].at : b.length, unmatched };
  });
}

// ---- census -----------------------------------------------------------------------------------------------------
const SIM = 'Sims3.Gameplay.Actors.Sim', INVENTORY = 'Sims3.Gameplay.Inventory', GROUP = 'ScriptCore.ScriptObjectGroup';
const DESCRIPTION = /^Sims3\.Gameplay\.(CAS\.SimDescription|MiniSimDescription|CAS\.SimDescriptionCore)$/, HOUSEHOLD = /^Sims3\.Gameplay\.CAS\.Household$/;
// Classes that make a lot a pinned candidate (docs/012 section 4, docs/011 row 8).
// Left out: vehicles ("in use" cannot be told offline, a parked car is furniture) and `WorldBuilderDataObject`
// (on 95 of 119 Isla Paradiso lots, so it must be a resident object inside a paged lot, not a reason to pin the lot).
export const PIN_CLASSES = /RabbitHole|Urnstone|Mausoleum|\.Subway/;
// A venue whose objects share a role record with an NPC's description and the role manager (bar, club door, piano).
export const ROLE_SHARED = /^Sims3\.Gameplay\.(Roles\.\w+|Skills\.Bartending\+Bartender)$/;
// A record that is safe to duplicate at page-in: immutable or compared by value.
const benign = (s: Stream, r: number) => s.code[r] !== 16 && s.code[r] !== 17 || /^System\.(String|Type|Reflection\.)/.test(className(s, r));
export const family = (cls: string): string => {
  const m = /^Sims3\.(Gameplay|Store)\.(?:Objects\.)?([A-Za-z0-9_]+)\.[^.]+/.exec(cls);
  return m ? (m[1] === 'Store' ? 'Store' : m[2]) : cls.split('.').slice(0, -1).join('.') || cls;
};
const NATIVE_ID = /^Sims3\.Gameplay\.Core\.(Lot|WorldLot|Terrain)$|^ScriptCore\.(Simulator|SACS)$/;
const KIND = ['object', 'description', 'household', 'null'] as const;
type Kinds = Record<typeof KIND[number], number>;
export type LotRow = {
  lot: string; name: string; world: boolean; objects: number; adopted: number; sims: number; nativeBytes: number; scriptBytes: number; scriptRecords: number; noScript: number;
  tokens: Kinds; tokenEdges: Kinds; lotIdRefs: number;
  inbound: number; inboundObjects: number; inboundAfterDrop: number; shared: number; sharedBytes: number; opaque: number;
  pinClasses: string[]; clean: boolean; pinned: boolean; pageable: boolean; topHolders: string;
};
export type Census = {
  rows: LotRow[]; families: Map<string, { objects: number; nativeBytes: number; scriptBytes: number }>;
  holders: Map<string, { edges: number; lots: Set<string> }>; shared: Map<string, { records: number; bytes: number; lots: Set<string> }>;
  parse: { records: number; failed: number; opaque: number; opaqueBytes: number; unmatched: number; streamBytes: number; adopted: number; simItems: number };
};
// drop: classes cut as a null token. holderDrop: inbound holders (matched on the holder key) that may lose or lazily
// resolve their reference. pinInbound: a lot with this many remaining inbound references is a pinned candidate.
export type Opts = { drop?: RegExp; holderDrop?: RegExp; pinInbound?: number };

export type LotInput = { id: bigint; body: Buffer; name?: string }; // name set = a real lot (has a lot record); unset = a world layer
export function census(lotBodies: LotInput[], s: Stream, opt: Opts = {}): Census {
  const n = s.n, names = Array.from({ length: n }, (_, r) => className(s, r));
  const size = (r: number) => s.end[r] - s.off[r];
  const scans = scanLots(lotBodies.map(l => l.body), n ? i => i >= 0 && i < n ? names[i] : null : null);
  // reverse edges
  const inStart = new Uint32Array(n + 1);
  for (const t of s.refs) inStart[t + 1]++;
  for (let r = 0; r < n; r++) inStart[r + 1] += inStart[r];
  const inRefs = new Int32Array(s.refs.length), fill = inStart.slice(0, n);
  for (let r = 0; r < n; r++) for (let e = s.refStart[r]; e < s.refStart[r + 1]; e++) inRefs[fill[s.refs[e]]++] = r;
  const container = /^<array>$|^System\.Collections\.|^<boxed/;
  const holderClass = (h: number): string => { let r = h; for (let d = 0; d < 4 && container.test(names[r]) && inStart[r + 1] > inStart[r]; d++) r = inRefs[inStart[r]]; return names[r]; };
  // A collection is named after its first holder (`<array>@Holder`), so the drop list can name shared tuning arrays.
  const dropName = (r: number) => container.test(names[r]) ? `${names[r]}@${holderClass(r)}` : names[r];
  // token kind per record: 1 object, 2 description, 3 household, 4 null (drop list), 5 EA singleton written as an id or as nothing
  const kind = new Uint8Array(n), objLot = new Int32Array(n).fill(-1);
  for (let r = 0; r < n; r++) kind[r] = s.code[r] === 20 ? 1 : DESCRIPTION.test(names[r]) ? 2 : HOUSEHOLD.test(names[r]) ? 3 : NATIVE_ID.test(names[r]) ? 5 : opt.drop?.test(dropName(r)) ? 4 : 0;
  scans.forEach((sc, L) => { for (const o of sc.objects) if (o.index >= 0) { kind[o.index] = 1; objLot[o.index] = L; } });
  // Inventory contents are saved in a group without a lot record. They follow their container: an object that reaches
  // an `Inventory` record owned by an object of lot L belongs to L's page; one held by a Sim belongs to the Sim.
  const members: LotObject[][] = scans.map(() => []);
  let adopted = 0, simItems = 0;
  const containerOf = (o: number): number => {
    const q = [o], seen = new Set(q);
    for (let h = 0; h < q.length && q.length < 400; h++) for (let e = s.refStart[q[h]]; e < s.refStart[q[h] + 1]; e++) {
      const t = s.refs[e];
      if (seen.has(t) || kind[t]) continue;
      seen.add(t); q.push(t);
      if (names[t] !== INVENTORY) continue;
      for (let f = s.refStart[t]; f < s.refStart[t + 1]; f++) { const c = s.refs[f]; if (kind[c] === 1 && c !== o && objLot[c] !== -1) return c; }
    }
    return -1;
  };
  const loose = scans.flatMap((sc, L) => lotBodies[L].name === undefined ? sc.objects.filter(o => o.index >= 0 && o.cls !== SIM).map(o => ({ o, L, c: containerOf(o.index) })) : []);
  const moved = new Map<LotObject, number>(); // object -> lot, or -2 for a Sim's inventory
  for (let again = true; again;) {
    again = false;
    for (const x of loose) {
      if (moved.has(x.o) || x.c < 0) continue;
      const to = names[x.c] === SIM ? -2 : objLot[x.c];
      if (to === -2 || (to >= 0 && lotBodies[to].name !== undefined)) { moved.set(x.o, to); objLot[x.o.index] = to; again = true; if (to === -2) simItems++; else adopted++; }
    }
  }
  scans.forEach((sc, L) => { for (const o of sc.objects) { const to = moved.get(o) ?? L; if (to >= 0) members[to].push(o); } });
  const groupOf = new Map<bigint, number>(); // the group record of each lot is owned by its page
  for (let r = 0; r < n; r++) if (names[r] === GROUP) groupOf.set(s.u64(r, 5), r);

  // First-come owner label of every record, used only to name the kind of an inbound holder.
  const FREE = -9, SIMS = -2, DESC = -3, HH = -4;
  const owner = new Int32Array(n).fill(FREE), stat = new Int32Array(n).fill(FREE), statNames: string[] = [];
  const spread = (roots: number[], label: number, arr: Int32Array) => {
    const q = roots.filter(r => arr[r] === FREE);
    for (const r of q) arr[r] = label;
    for (let h = 0; h < q.length; h++) for (let e = s.refStart[q[h]]; e < s.refStart[q[h] + 1]; e++) {
      const t = s.refs[e];
      if (arr[t] === FREE && !kind[t]) { arr[t] = label; q.push(t); }
    }
  };
  members.forEach((list, L) => { const g = groupOf.get(lotBodies[L].id); spread([...list.filter(o => o.index >= 0 && o.cls !== SIM).map(o => o.index), ...(g === undefined ? [] : [g])], L, owner); });
  const byName = (re: RegExp) => { const o: number[] = []; for (let r = 0; r < n; r++) if (re.test(names[r])) o.push(r); return o; };
  spread(byName(/^Sims3\.Gameplay\.Actors\.Sim$/), SIMS, owner);
  spread(byName(DESCRIPTION), DESC, owner);
  spread(byName(HOUSEHOLD), HH, owner);
  for (const v of byName(/^Sims3\.SimIFace\.PersistStatic\+PersistVariable$/)) { // body: declaring type, field name, value
    const rr = s.refs.subarray(s.refStart[v], s.refStart[v + 1]), at = s.off[v] + 9, len = s.buf[at];
    statNames.push(s.buf.toString('latin1', at + 1, at + 1 + len));
    if (rr.length) spread([rr[rr.length - 1]], statNames.length - 1, stat);
  }
  const holderKind = (h: number, L: number): string => {
    if (kind[h] === 1 && names[h] === SIM) return 'Sim';
    const o = owner[h];
    if (o >= 0) return o === L ? 'own lot' : lotBodies[o].name === undefined ? 'world layer' : 'other lot';
    return o === SIMS ? 'Sim' : o === DESC ? 'SimDescription' : o === HH ? 'Household' : `global ${stat[h] >= 0 ? statNames[stat[h]] : '(unnamed root)'}`;
  };

  const stamp = new Int32Array(n).fill(-1);
  const families: Census['families'] = new Map(), holders: Census['holders'] = new Map(), shared: Census['shared'] = new Map();
  const bump = <V>(m: Map<string, V>, k: string, init: () => V): V => { let v = m.get(k); if (!v) m.set(k, v = init()); return v; };
  const rows: LotRow[] = scans.map((sc, L) => {
    const id = '0x' + lotBodies[L].id.toString(16).toUpperCase().padStart(16, '0');
    const row: LotRow = { lot: id, name: lotBodies[L].name ?? '', world: lotBodies[L].name === undefined, objects: 0, sims: 0, adopted: 0, nativeBytes: lotBodies[L].body.length - [...moved.keys()].filter(o => sc.objects.includes(o)).reduce((t, o) => t + o.bytes, 0), scriptBytes: 0, scriptRecords: 0, noScript: sc.unmatched,
      tokens: { object: 0, description: 0, household: 0, null: 0 }, tokenEdges: { object: 0, description: 0, household: 0, null: 0 }, lotIdRefs: 0,
      inbound: 0, inboundObjects: 0, inboundAfterDrop: 0, shared: 0, sharedBytes: 0, opaque: 0, pinClasses: [], clean: false, pinned: false, pageable: false, topHolders: '' };
    const page: number[] = [], seenToken = new Set<number>();
    const walk = (root: number): number => { // script bytes first reached from this root
      if (stamp[root] === L) return 0;
      let bytes = 0; const q = [root]; stamp[root] = L;
      for (let h = 0; h < q.length; h++) {
        const r = q[h]; page.push(r); bytes += size(r);
        if (s.opaque[r]) row.opaque++;
        for (let e = s.refStart[r]; e < s.refStart[r + 1]; e++) {
          const t = s.refs[e];
          if (stamp[t] === L) continue;
          if (kind[t] && objLot[t] === L && names[t] !== SIM) continue; // another object of this page: its own root
          if (kind[t] === 5) { row.lotIdRefs++; continue; }
          if (kind[t]) { const k = KIND[kind[t] - 1]; row.tokenEdges[k]++; if (!seenToken.has(t)) { seenToken.add(t); row.tokens[k]++; } continue; }
          stamp[t] = L; q.push(t);
        }
      }
      return bytes;
    };
    const pins = new Set<string>();
    for (const o of members[L]) {
      if (o.cls === SIM) { row.sims++; continue; } // a Sim is never part of the page (object token)
      row.objects++;
      if (!sc.objects.includes(o)) { row.adopted++; row.nativeBytes += o.bytes; }
      const sb = o.index >= 0 ? walk(o.index) : 0;
      row.scriptBytes += sb;
      const f = bump(families, family(o.cls), () => ({ objects: 0, nativeBytes: 0, scriptBytes: 0 }));
      f.objects++; f.nativeBytes += o.bytes; f.scriptBytes += sb;
      if (PIN_CLASSES.test(o.cls)) pins.add(o.cls.split('.').pop()!);
    }
    const g = groupOf.get(lotBodies[L].id);
    if (g !== undefined) row.scriptBytes += walk(g);
    row.scriptRecords = page.length;
    // inbound side: a referrer outside the page that points at a page record
    const hold = new Map<string, number>(), held = new Set<number>();
    for (const t of page) for (let e = inStart[t]; e < inStart[t + 1]; e++) {
      const h = inRefs[e];
      if (stamp[h] === L) continue;
      const isObject = objLot[t] === L;
      if (!isObject && benign(s, t)) continue;
      const key = `${holderKind(h, L)} | ${holderClass(h)} -> ${isObject ? 'object' : 'owned'} ${names[t]}`;
      const dropped = opt.holderDrop?.test(key) ?? false;
      const hv = bump(holders, key, () => ({ edges: 0, lots: new Set<string>() })); hv.edges++; hv.lots.add(id);
      hold.set(key, (hold.get(key) ?? 0) + 1);
      if (isObject) { row.inbound++; held.add(t); if (!dropped) row.inboundAfterDrop++; }
      else if (!dropped) { if (ROLE_SHARED.test(names[t])) pins.add(`role:${names[t].split(/[.+]/).pop()}`); row.shared++; row.sharedBytes += size(t); const sv = bump(shared, dropName(t), () => ({ records: 0, bytes: 0, lots: new Set<string>() })); sv.records++; sv.bytes += size(t); sv.lots.add(id); }
    }
    row.inboundObjects = held.size;
    row.topHolders = [...hold].sort((a, b) => b[1] - a[1]).slice(0, 3).map(([k, v]) => `${v}x ${k}`).join('; ');
    row.pinClasses = [...pins].sort();
    row.clean = row.inboundAfterDrop === 0 && row.shared === 0;
    row.pinned = row.world || pins.size > 0 || row.inboundAfterDrop >= (opt.pinInbound ?? 25);
    row.pageable = row.clean && !row.pinned;
    return row;
  });
  let failed = 0, opaque = 0, opaqueBytes = 0;
  for (let r = 0; r < n; r++) if (s.opaque[r] === 2) failed++; else if (s.opaque[r]) { opaque++; opaqueBytes += size(r); }
  return { rows, families, holders, shared, parse: { records: n, failed, opaque, opaqueBytes, unmatched: scans.reduce((a, c) => a + c.unmatched, 0), streamBytes: s.buf.length, adopted, simItems } };
}

export function summarize(c: Census) {
  const lots = c.rows.filter(r => !r.world), bytes = (r: LotRow) => r.nativeBytes + r.scriptBytes, sum = (a: LotRow[]) => a.reduce((t, r) => t + bytes(r), 0);
  const pick = (f: (r: LotRow) => boolean) => { const a = lots.filter(f); return { lots: a.length, bytes: sum(a) }; };
  const free = pick(r => !r.pinned);
  return { lots: lots.length, objects: c.rows.reduce((t, r) => t + r.objects, 0), allBytes: sum(c.rows), lotBytes: sum(lots),
    clean: pick(r => r.clean), pinned: pick(r => r.pinned), unpinned: free, pageable: pick(r => r.pageable), cleanShareOfUnpinned: free.lots ? pick(r => r.pageable).lots / free.lots : 0 };
}

// ---- files, report ----------------------------------------------------------------------------------------------
// Shared records that are static data in the game (tuning objects, interaction definition singletons, per-class slot
// tables). Inferred from class names and from being shared by many lots; a page needs a "static" token for them.
export const STATIC_DEFAULT = /\+Tuning$|ReactionBroadcasterParams$|PlantDefinition$|\+Definition$|@.*\.(PetSurfaceData|SitData|FishingSpotData|Seat)$/;
const LOT_RECORD = 0xd063545b;
const emptyStream = (): Stream => ({ n: 0, classes: [], off: new Uint32Array(0), end: new Uint32Array(0), cls: new Int32Array(0), code: new Uint8Array(0), refStart: new Uint32Array(1),
  refs: new Int32Array(0), opaque: new Uint8Array(0), lotRefs: new Map(), buf: Buffer.alloc(0), u64: () => 0n, str: () => null });
// Lot name: the first length-prefixed UTF-16 string of the lot record (same field `parseLot` of world-stitch.ts reads).
const lotName = (r: Res): string => { try { return parseLot(r.body).name; } catch { return '(lot)'; } };

export function loadSave(path: string): { name: string; lots: LotInput[]; stream: Stream; hasScript: boolean } {
  const file = statSync(path).isDirectory() ? join(path, readdirSync(path).find(f => f.endsWith('.nhd')) ?? '(no .nhd)') : path;
  const res = readResources(readFileSync(file), [OBJS, LOT_OBJECTS, LOT_RECORD]);
  const named = new Map(res.filter(r => r.type === LOT_RECORD).map(r => [r.instance, lotName(r)]));
  const lots = res.filter(r => r.type === LOT_OBJECTS).map(r => ({ id: r.instance, body: r.body, name: named.get(r.instance) }));
  const objs = file.endsWith('.world') ? undefined : res.find(r => r.type === OBJS); // a world file has no saved object indices
  return { name: basename(path).replace(/\.(sims3|nhd|world)$/, ''), lots, stream: objs ? parseStream(objs.body) : emptyStream(), hasScript: !!objs };
}

const csv = (rows: (string | number | boolean)[][]) => rows.map(r => r.map(v => typeof v === 'string' && /[",\n]/.test(v) ? `"${v.replace(/"/g, '""')}"` : String(v)).join(',')).join('\n') + '\n';
const pct = (a: number, b: number) => b ? (100 * a / b).toFixed(1) + '%' : '-';
const mb = (n: number) => (n / 1048576).toFixed(2);
const kindOf = (key: string) => key.split(' | ')[0].replace(/^global .*/, 'global');

// Arms: strict = no list; listed = static list; noSims = static list and no Sim objects (far Sims of docs/012 part B).
export const NO_SIMS = /^Sim \| /;
export function report(name: string, strict: Census, listed: Census, noSims: Census, top: number): { text: string; files: Record<string, string> } {
  const a = summarize(strict), b = summarize(listed), c = summarize(noSims), sum = (f: (r: LotRow) => number) => listed.rows.filter(r => !r.world).reduce((t, r) => t + f(r), 0);
  const kinds = new Map<string, { edges: number; lots: Set<string> }>();
  for (const [k, v] of listed.holders) if (k.includes('-> object')) { const e = kinds.get(kindOf(k)) ?? { edges: 0, lots: new Set<string>() }; e.edges += v.edges; v.lots.forEach(l => e.lots.add(l)); kinds.set(kindOf(k), e); }
  const pinned = listed.rows.filter(r => !r.world && r.pinned);
  const out = [
    `== ${name}: ${b.lots} lots, ${b.objects} objects, lot content ${mb(b.lotBytes)} MB (list + script), world layers ${mb(b.allBytes - b.lotBytes)} MB`,
    `   parse: ${listed.parse.records} script records, ${listed.parse.failed} failed, ${listed.parse.opaque} with an unread part (${listed.parse.opaqueBytes} bytes), ${listed.parse.unmatched} objects without a script record, ${listed.parse.adopted} inventory objects moved to their container's lot, ${listed.parse.simItems} to a Sim`,
    `   clean lots, no list:      ${a.clean.lots}/${a.lots} (${pct(a.clean.lots, a.lots)})`,
    `   clean lots, static list:  ${b.clean.lots}/${b.lots} (${pct(b.clean.lots, b.lots)}); of the ${b.unpinned.lots} not pinned: ${b.pageable.lots} (${pct(b.pageable.lots, b.unpinned.lots)})`,
    `   clean lots, list, no Sim objects: ${c.clean.lots}/${c.lots} (${pct(c.clean.lots, c.lots)}); of the ${c.unpinned.lots} not pinned: ${c.pageable.lots} (${pct(c.pageable.lots, c.unpinned.lots)})`,
    `   pinned candidates: ${b.pinned.lots} lots, ${mb(b.pinned.bytes)} MB`,
    `   pageable as whole lots: ${mb(b.pageable.bytes)} MB = ${pct(b.pageable.bytes, b.lotBytes)} of lot content (${pct(b.pageable.bytes, b.allBytes)} with world layers counted); no Sim objects: ${mb(c.pageable.bytes)} MB = ${pct(c.pageable.bytes, c.lotBytes)}`,
    `   boundary tokens over all lots (distinct targets / references): ${KIND.map(k => `${k} ${sum(r => r.tokens[k])} / ${sum(r => r.tokenEdges[k])}`).join(', ')}; lot ids written by EA ${sum(r => r.lotIdRefs)}`,
    `   inbound holders of lot objects by kind (references, lots): ${[...kinds].sort((x, y) => y[1].edges - x[1].edges).map(([k, v]) => `${k} ${v.edges}/${v.lots.size}`).join(', ') || 'none'}`,
    `   top holders: ${[...listed.holders].filter(([k]) => k.includes('-> object')).sort((x, y) => y[1].lots.size - x[1].lots.size || y[1].edges - x[1].edges).slice(0, top).map(([k, v]) => `\n     ${v.edges} refs, ${v.lots.size} lots: ${k}`).join('')}`,
    `   pinned: ${pinned.map(r => `${r.name} [${r.pinClasses.join('+') || `${r.inboundAfterDrop} inbound`}]`).join(', ')}`,
  ].join('\n');
  const files: Record<string, string> = {
    [`${name}-lots.csv`]: csv([['lot', 'name', 'world_layer', 'objects', 'inventory_objects', 'list_bytes', 'script_bytes', 'script_records', 'objects_without_script', 'tok_object', 'tok_description', 'tok_household', 'tok_null_or_static',
      'ref_object', 'ref_description', 'ref_household', 'ref_null_or_static', 'lot_id_refs', 'inbound_refs', 'inbound_objects', 'shared_owned', 'shared_owned_bytes', 'shared_owned_no_list', 'clean', 'clean_no_list', 'clean_no_sims', 'pinned', 'pageable', 'pageable_no_sims', 'pin_classes', 'top_holders'],
      ...listed.rows.map((r, i) => [r.lot, r.name, r.world, r.objects, r.adopted, r.nativeBytes, r.scriptBytes, r.scriptRecords, r.noScript, ...KIND.map(k => r.tokens[k]), ...KIND.map(k => r.tokenEdges[k]), r.lotIdRefs, r.inboundAfterDrop, r.inboundObjects,
        r.shared, r.sharedBytes, strict.rows[i].shared, r.clean, strict.rows[i].clean, noSims.rows[i].clean, r.pinned, r.pageable, noSims.rows[i].pageable, r.pinClasses.join(' '), r.topHolders])]),
    [`${name}-classes.csv`]: csv([['family', 'objects', 'list_bytes', 'script_bytes'], ...[...listed.families].sort((x, y) => y[1].nativeBytes + y[1].scriptBytes - x[1].nativeBytes - x[1].scriptBytes).map(([k, v]) => [k, v.objects, v.nativeBytes, v.scriptBytes])]),
    [`${name}-holders.csv`]: csv([['holder_kind', 'holder_class_to_target', 'refs', 'lots'], ...[...listed.holders].sort((x, y) => y[1].lots.size - x[1].lots.size || y[1].edges - x[1].edges).map(([k, v]) => [kindOf(k), k, v.edges, v.lots.size])]),
    [`${name}-shared.csv`]: csv([['class', 'refs_no_list', 'bytes_no_list', 'lots_no_list', 'on_static_list'], ...[...strict.shared].sort((x, y) => y[1].lots.size - x[1].lots.size || y[1].bytes - x[1].bytes).map(([k, v]) => [k, v.records, v.bytes, v.lots.size, STATIC_DEFAULT.test(k)])]),
  };
  return { text: out, files };
}

// ---- self-check on synthetic fixtures ----------------------------------------------------------------------------
function selfCheck() {
  // A stream writer for the fixture: just enough of the format to cover every branch the parser takes on real saves.
  const classes: { name: Buffer; fields: [string, number][] | null }[] = [], recs: Buffer[] = [];
  const u32 = (v: number) => { const b = Buffer.alloc(4); b.writeInt32LE(v | 0); return b; };
  const u64 = (v: bigint) => { const b = Buffer.alloc(8); b.writeBigUInt64LE(v); return b; };
  const lstr = (t: string) => { const d = Buffer.from(t, 'utf8'), l: number[] = []; let n = d.length; do { l.push((n & 0x7f) | (n > 0x7f ? 0x80 : 0)); n >>= 7; } while (n); return Buffer.concat([Buffer.from(l), d]); };
  const plain = (name: string) => Buffer.concat([Buffer.from([0]), lstr(name)]);
  const cls = (name: string | Buffer, fields: [string, number][] | null = []) => classes.push({ name: typeof name === 'string' ? plain(name) : name, fields }) - 1;
  const rec = (...parts: (Buffer | number)[]) => recs.push(Buffer.concat(parts.map(p => typeof p === 'number' ? u32(p) : p))) - 1;
  const obj = (c: number, ...parts: (Buffer | number)[]) => rec(Buffer.from([16]), c, ...parts);
  const ref = (r: number) => u32(r + 1);
  const cString = cls('System.String'), cList = cls(Buffer.concat([Buffer.from([0x20]), plain('System.Collections.Generic.List`1'), plain('System.Object')]));
  const cEnum = cls('Test.Mood', null);
  const cDict = cls(Buffer.concat([Buffer.from([0x21]), plain('System.Collections.Generic.Dictionary`2'), plain('Test.Mood'), plain('Test.Chair')]));
  const cGroup = cls('ScriptCore.ScriptObjectGroup'), cData = cls('ScriptCore.ScriptObjectGroupData', [['mObjects', 1]]);
  const cLot = cls('Sims3.Gameplay.Core.Lot'), cDesc = cls('Sims3.Gameplay.CAS.SimDescription', [['mHome', 1]]), cSim = cls('Sims3.Gameplay.Actors.Sim', [['mTarget', 1], ['mDesc', 1]]);
  const cTuning = cls('Test.Chair+Tuning', [['mValue', 9]]), cInv = cls('Sims3.Gameplay.Inventory', [['mOwner', 1]]), cVec = cls('Test.Vec', [['x', 12], ['y', 12]]);
  const cChair = cls('Test.Chair', [['mTuning', 1], ['mOwner', 1], ['mLot', 1], ['mMood', 23], ['mPos', 22], ['mName', 1], ['mMap', 1]]);
  const cShelf = cls('Test.Shelf', [['mInventory', 1]]), cBook = cls('Test.Book', [['mParent', 1]]), cLamp = cls('Test.Lamp', [['mNote', 1]]), cNote = cls('Test.Note', [['mText', 1]]);
  // record indices are fixed by order; forward references use the planned numbers
  const R = { tuning: 0, desc: 1, lotA: 2, chairA: 3, shelf: 4, inv: 5, book: 6, chairB: 7, lamp: 8, sim: 9, note: 10, name: 11, map: 12, groupA: 13, dataA: 14, listA: 15, arrA: 16, boxed: 17 };
  const vec = Buffer.concat([Buffer.from([12]), u32(cVec), Buffer.alloc(8)]); // protected struct: length, class, two floats
  const chair = (lot: number, map: number) => [ref(R.tuning), ref(R.desc), ref(lot), Buffer.from([cEnum, 9]), u32(2), vec, ref(R.name), map < 0 ? u32(0) : ref(map)];
  assert.equal(obj(cTuning, 7), R.tuning);
  obj(cDesc, ref(R.lotA));
  obj(cLot, u64(0xA1n));
  obj(cChair, ...chair(R.lotA, R.map));
  obj(cShelf, ref(R.inv));
  obj(cInv, ref(R.shelf));
  obj(cBook, ref(R.inv));
  obj(cChair, ...chair(R.lotA, -1));
  obj(cLamp, ref(R.note));
  obj(cSim, ref(R.lamp), ref(R.desc));
  obj(cNote, ref(R.name));
  obj(cString, lstr('x'.repeat(200))); // a length over 127 takes two prefix bytes, low group first
  obj(cDict, Buffer.from([1, cEnum, 9]), u32(1), ref(R.chairA)); // one entry: enum key, reference value
  obj(cGroup, u64(0xA1n), ref(R.dataA));
  obj(cData, ref(R.listA));
  obj(cList, ref(R.arrA));
  rec(Buffer.from([17]), 0, Buffer.from([16]), cString); // empty array of strings
  assert.equal(rec(Buffer.from([9]), 5), R.boxed);
  const clsTab = Buffer.concat(classes.map(c => Buffer.concat([c.name, c.fields === null ? Buffer.from([0x7f]) : Buffer.concat([Buffer.from([c.fields.length]), ...c.fields.map(([n, k]) => Buffer.concat([lstr(n), Buffer.from([k])]))])])));
  const body = Buffer.concat(recs), offs = Buffer.concat(recs.map((_, i) => u32(28 + recs.slice(0, i).reduce((t, b) => t + b.length, 0))));
  const stream = Buffer.concat([u32(1280), u32(1397375567), u32(classes.length), u32(recs.length), u32(28 + body.length + offs.length), u32(28 + body.length), u32(28 + body.length + offs.length + clsTab.length), body, offs, clsTab, u32(0)]);
  const s = parseStream(stream);
  assert.equal(s.n, recs.length);
  assert.deepEqual([...s.opaque], new Array(recs.length).fill(0), 'every fixture record is read to its last byte');
  assert.deepEqual([...s.refs.subarray(s.refStart[R.chairA], s.refStart[R.chairA + 1])], [R.tuning, R.desc, R.lotA, R.name, R.map]);
  assert.deepEqual([...s.refs.subarray(s.refStart[R.map], s.refStart[R.map + 1])], [R.chairA], 'dictionary: enum key, reference value');
  assert.equal(s.str(R.name)!.length, 200);
  assert.equal(className(s, R.map), 'System.Collections.Generic.Dictionary`2<Test.Mood,Test.Chair>');
  // a stream with one byte cut from a record must not parse that record
  const cut = Buffer.from(stream); cut.writeUInt32LE(cut.readUInt32LE(28 + body.length + 4 * R.chairA) + 1, 28 + body.length + 4 * R.chairA);
  assert.equal(parseStream(cut).opaque[R.chairA], 2);

  // lot object lists: head (id, 10, component hashes), filler, script component (name, flag, index)
  const lotBody = (objects: [bigint, string, number][]) => Buffer.concat([u32(20), u32(objects.length), ...objects.map(([id, name, index]) =>
    Buffer.concat([u64(id), u32(10), u32(2), u32(0x54cb7ebb), u32(0x2954e734), Buffer.alloc(7, 0xee), u32(name.length), Buffer.from(name, 'latin1'), Buffer.from([1]), u32(index), u32(-1), Buffer.alloc(5, 0xee)]))]);
  const lots: LotInput[] = [
    { id: 0xA1n, name: 'A', body: lotBody([[0x100000001n, 'Test.Chair', R.chairA], [0x100000002n, 'Test.Shelf', R.shelf], [0x100000009n, 'Test.Fence', -1]]) },
    { id: 0xB2n, name: 'B', body: lotBody([[0x100000003n, 'Test.Chair', R.chairB], [0x100000004n, 'Test.Lamp', R.lamp]]) },
    { id: 0xC3n, body: lotBody([[0x100000005n, 'Sims3.Gameplay.Actors.Sim', R.sim], [0x100000006n, 'Test.Book', R.book]]) },
  ];
  const strict = census(lots, s), listed = census(lots, s, { drop: STATIC_DEFAULT });
  const [a, b, w] = listed.rows;
  assert.equal(strict.parse.unmatched, 1, 'the fence has no script record');
  assert.deepEqual([a.objects, a.adopted, a.noScript, w.objects, w.sims], [4, 1, 1, 0, 1], 'the book follows its shelf into lot A');
  assert.deepEqual([a.tokens.description, a.tokens.null, a.lotIdRefs, a.tokens.object], [1, 1, 1, 0]);
  assert.equal(strict.rows[0].shared, 1, 'without the list the tuning record is shared with lot B');
  assert.ok(strict.shared.has('Test.Chair+Tuning') && !listed.shared.size);
  assert.deepEqual([strict.rows[0].clean, a.clean, a.pageable], [false, true, true]);
  assert.deepEqual([b.inboundAfterDrop, b.inboundObjects, b.clean, b.tokens.object], [1, 1, false, 0], 'the Sim holds the lamp');
  assert.ok([...listed.holders.keys()].some(k => k.startsWith('Sim | Sims3.Gameplay.Actors.Sim -> object Test.Lamp')));
  assert.equal(a.scriptBytes, [R.chairA, R.name, R.map, R.shelf, R.inv, R.book, R.groupA, R.dataA, R.listA, R.arrA].reduce((t, r) => t + recs[r].length, 0));
  assert.equal(family('Sims3.Gameplay.Objects.Plumbing.Sink'), 'Plumbing');
  assert.ok(PIN_CLASSES.test('Sims3.Gameplay.Objects.RabbitHoles.CityHall') && !PIN_CLASSES.test('Sims3.Gameplay.Objects.Vehicles.CarSedan'));
  // world file mode: names without a script stream
  const world = census(lots, emptyStream());
  assert.deepEqual(world.rows.map(r => r.objects), [3, 2, 1]);
  const noSims = census(lots, s, { drop: STATIC_DEFAULT, holderDrop: NO_SIMS });
  assert.ok(noSims.rows[1].clean && noSims.rows[1].pageable);
  const text = report('fixture', strict, listed, noSims, 3).text;
  assert.ok(text.includes('clean lots, static list:  1/2') && text.includes('no Sim objects: 2/2'));
  console.log('lot-census self-check OK');
}

function main() {
  const { values: o, positionals } = parseArgs({ allowPositionals: true, options: { 'self-check': { type: 'boolean' }, out: { type: 'string' }, drop: { type: 'string' },
    'holder-drop': { type: 'string' }, 'pin-inbound': { type: 'string' }, top: { type: 'string' } } });
  if (o['self-check']) return selfCheck();
  if (!positionals.length) throw new Error('usage: node tools/lot-census.ts <save.sims3 | .nhd | .world> [...] [--out dir] [--drop regex] [--holder-drop regex] [--pin-inbound n] [--top n] | --self-check');
  const out = o.out ?? join('game-copy', 'census');
  mkdirSync(out, { recursive: true });
  const drop = o.drop === undefined ? STATIC_DEFAULT : o.drop ? new RegExp(o.drop) : undefined;
  const opt: Opts = { holderDrop: o['holder-drop'] ? new RegExp(o['holder-drop']) : undefined, pinInbound: o['pin-inbound'] ? +o['pin-inbound'] : undefined };
  for (const path of positionals) {
    if (!existsSync(path)) throw new Error(`not found: ${path}`);
    const save = loadSave(path);
    const r = report(save.name + (save.hasScript ? '' : '-world'), census(save.lots, save.stream, opt), census(save.lots, save.stream, { ...opt, drop }), census(save.lots, save.stream, { ...opt, drop, holderDrop: opt.holderDrop ?? NO_SIMS }), +(o.top ?? 8));
    for (const [f, text] of Object.entries(r.files)) writeFileSync(join(out, f), text);
    // A world file has no saved script indices: only counts, bytes and pin classes mean anything.
    const text = save.hasScript ? r.text : r.text.split('\n   ').filter(l => !/^(clean lots|boundary tokens|inbound holders|top holders|parse:)/.test(l)).join('\n   ').replace('pageable as whole lots', 'not pinned (upper bound, no cut test)').replace(/; no Sim objects.*/, '');
    console.log(`${text}\n   csv: ${out}`);
  }
}
if (import.meta.main) main();
