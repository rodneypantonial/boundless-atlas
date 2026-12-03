# 034. EA app 1.69 site map for every Atlas native site (2026-11-26, redone 2026-11-27 on the decrypted EA image, last 9 rows verified 2026-12-03)

Static, tables only. **No game run, no build, no code wired.** Atlas runs on Steam 1.67 only today: every feature SKIPs
on any other link stamp (`kHostStamp 0x52DEC247` / `kHostSize 0xE5A000`, checked per file in world8192, pagedlots,
rings, rebase, freeze, oop, physrebuild, fardesc, houseboat, seedsims, atlas core). This doc maps each TS3W.exe address
Atlas uses to the EA app 1.69.47 `TS3.exe` and says how sure each row is. The editions rule (Steam 1.67 + EA 1.69)
needs it before any Atlas feature can run on the EA laptop.

Tags: **[verified]** = read in the images or tables named here; **[inferred]**. No decompiled code and no EA bytes are
quoted; the tables hold addresses, our own Steam shape bytes (the bytes Atlas source already checks) and evidence text.

The 2026-11-26 version had no EA image on this machine and inferred 64 rows from neighbour deltas, 63 not found. This
version reads the decrypted image directly. Three of the old inferred values were wrong (`0x4E41F0`, `0x742A50`,
`0x742A56`), which is why no neighbour-delta guess may be patched.

## 0. Result

Sites: every hex constant in the Steam image range in the code (comments and string literals stripped) of
`native/atlas/*.cpp|.h|.inl` on main `7ed0c75` (0.3.20), plus `0x7D9840` (an operand inside a rebase shape). 437 unique
addresses; the 11-26 set had 149 from the branches, all of which are on main now except `0x82A1D9` (only in a log string,
the end of ts3native's PortalFlagRefs window).

| Status | how | Rows |
|---|---|---|
| verified: unique masked byte match + caller / call-target / containing-function / vtable check agree | 1 | 408 (399 + the 9 of §8) |
| verified by xref only: bytes not unique (folded copies, tiny stubs, vtable slots) but unique callers, vtable slot patterns or the sole code reference name the address | 2 | 29 |
| inferred: unique byte match without an xref check, or one caller only | 4 | 0 (9 until 2026-12-03, §8) |
| unmatched | 0 | 0 |

Independent check: 52 rows are also in sims-3-modernization `native/ts3native/ts3addr-ea169.h` (its own `port-run.ts`
map of the same image); all 52 agree after this pass. Two rows where exe-addr-map's data xref disagreed with that table
were wrong in exe-addr-map and fixed by hand (`0xFEB970`, `0x11CDD00`, §2).

Per feature (verified / inferred; a site used by several features counts once for each):

| Feature (source) | Verified | Inferred | EA 1.69 |
|---|---|---|---|
| rebase (rebase.cpp, rebase-*.inl except sea) | 267 | 9 | ready once its shape checks run against EA shapes (§3); the 9 inferred rows all carry a shape check |
| rebase-sea (SeaRange / SeaLocal / R-9, rebase-sea*.inl) | 14 | 0 | ready |
| p1 paged lots + icalls (pagedlots.cpp) | 38 | 0 | ready |
| w8192 scene box, routing masks R1-R7, paint format (world8192.cpp) | 23 | 0 | ready; R7 keeps its ts3native PortalFlagRefs stand-down (`0x828F6F` on EA) |
| stream: height pager (heightpager.cpp) | 32 | 0 | ready |
| stream: terrain pager (terrainpager.cpp) | 7 | 0 | ready |
| stream: paint pager (paintpager.cpp) | 9 | 0 | ready |
| physics rebuild (physrebuild.cpp) | 25 | 0 | ready |
| loader A (loadera.inl) | 11 | 0 | ready |
| rings / fog / imposter / save guard (rings.cpp) | 19 | 0 | ready |
| born paged regions (born.inl) | 6 | 0 | ready |
| long route (longroute.cpp) | 4 | 0 | ready |
| houseboat (houseboat.cpp) | 3 | 0 | ready |
| oop / D2 (oop.cpp, atlas_oop.h, pagecore.h) | 2 | 0 | ready |
| core: config probe, physics root, icall registration (atlas.cpp) | 11 | 0 | ready |
| reader (streamreader.inl), far desc (fardesc.cpp), freeze, seed Sims, predict | no own TS3W address | - | gate on the stamp only; they use core's icall and script-host rows |

**Stand-downs on EA from this map: none.** Nothing is unmatched. The 9 inferred rows are all shape-checked rebase rows,
so a wrong one makes rebase SKIP, not crash.

## 1. Image and tools

- **EA image** [verified]: `probe-out/ts3-ea169-file.exe` of sims-3-modernization (15,421,440 bytes, 2026-11-02) is a
  decrypted dump: PE stamp `0x6707155C`, SizeOfImage `0xEB5000`, `.text` entropy 6.58 (plain code; the on-disk EA exe is
  8.00, encrypted by the `.ooa` stub). Anchors: `0x790330` starts `83 EC 20 53 55 56 57` (IC_World_WaitForDetailedLots);
  Steam GameClock pause-set `0x594300` maps to `0x594070` with callers and window calls agreeing. Copied to
  `game-copy/ea/TS3-1.69.47.exe` here (`game-copy/` is git-ignored; never commit it).
- **Steam image**: sims-3-modernization `game-copy/bin/TS3W.exe` (14,510,400 bytes). It has no `.reloc` data, so
  absolute operands are masked by value (dwords inside the image range).
- **Tools on this machine**: Ghidra 12.1.4 (`~/tools/ghidra_12.1.4_PUBLIC`) and JDK 25 exist; REA is not installed. Not
  needed here: the work is byte signatures plus xref checks in Node. sims-3-modernization `tools/exe-addr-map.ts`
  (masked windows that grow to uniqueness, call / data ref votes, vtable slot maps) did the first pass; scratch scripts
  (not committed: they read EA bytes) did the checks of §1.1. Nothing was installed.

### 1.1 Checks per row

1. exe-addr-map on all 437 sites: exact / masked unique, near (neighbour delta picks among candidates), ambiguous,
   missing; data rows from code refs (`xref`) with vote counts; vtables by slot vote.
2. Call targets in a ±64-byte window: every `E8` at the same offset in both images whose Steam target maps
   (second exe-addr-map run on the targets) to the EA target agrees; a mismatch counts only when the EA target's bytes also
   differ from the Steam target's (tiny getters and folded stubs exist in several copies).
3. Callers: every Steam `call` to a function-start site (up to 6) is mapped by its own window; the EA call there must hit
   the EA site. For mid-function sites the callers of the containing function must hit the EA function at the same offset.
4. Ambiguous / near rows: the address the mapped callers call, accepted only if all callers agree and the bytes are equal
   (absolute operands and call operands masked).
5. Data rows: the slot pattern of up to 4 neighbour words (mapped code pointers) searched in EA `.rdata` / `.data`; a
   single hit names the slot. Single-reference data: the sole code reference in each image, at a verified site, with the
   same value.
6. Cross-check with `ts3addr-ea169.h` (independent tool); repeated until the overrides stop changing (2 passes).

`how 1` needs a unique byte match plus at least one agreeing xref and no disagreeing one; `how 2` is xref-only (step 3-5
with two or more agreeing sources, or the sole-reference rule).

## 2. Rows worth knowing

- **Folded or moved functions** [verified]: `0x5044C0` (lot AddRef) -> `0x732B00`, `0x692720` -> `0xA77970` (13 vtable
  slots agree), `0xF1D820` (height getter) -> `0x7AA710`, `0x5FE380` (g_readByte) -> `0x57DDF0`, `0xC29CC0` (height
  shape dtor) -> `0xB94300` (slot 0 of the verified vtable `0x107690C` -> `0x10C12AC`). For `0xF1D820` and `0x5FE380` the
  first-pass byte match picked a different identical copy; the callers overruled it.
- **Wrong first-pass picks fixed by xref**: `0x6576D4` (G-519 free `ret 8`): exe-addr-map chose a duplicate at `0xA6D714`;
  the verified function `0x657650` -> `0x658860` puts it at `0x6588E4`. `0xFEB970` (footprint vtable): exe-addr-map xref
  said `0x1036DA8` (that is `0xFEB848`); one code ref and ts3native say `0x1036ED0`. `0x11CDD00` (config registry,
  config probe): exe-addr-map xref said `0x122DD34`; the EA getter `0x58AEA0` and setter `0x58AEB0` (call target of verified
  `0x58B597` -> `0x58ABA7`) read `0x1227D80`, as ts3native says.
- **Changed against the 11-26 inferred map**: `0x4E41F0` (aNewTagged) `0x4E4440` -> `0x4E4480`; rings save `0x742A50` /
  `0x742A56` `0x7438D0` / `0x7438D6` -> `0x7438C0` / `0x7438C6` (the `.data` table `0x11601E0` -> `0x11B5FD0`).
- **W8192 save format** (risky row class of the 11-26 map): header bound `0xC21A85`, saver tags `0xC22A9B` / `0xC22C54`,
  flag writes `0xC228DC` / `0xC22905`, readers `0xC23BD4` / `0xC23F4A`, fail targets: all verified now (window calls agree;
  deltas -0x1C50 for the savers, -0x1B40 for the readers).
- **Inferred (9)**: `0x6643FA` UH-2 footprint key, `0x682986` shape copy ctor, `0x807AA0` footprint dtor entry hook (one
  caller), `0x857236` rail body vtable store (near), `0x907AD9` UH-6 Ribbon vtable store, `0x971629` camera target,
  `0xABD3DA` remote call result byte, `0xABE43C` lot corners, `0xB605E0` pond ctor (one caller; also called by rebase-wr as
  a function pointer, after its shape check). All are rebase shape-table rows.

## 3. How Atlas resolves sites today, and the per-edition change

**Today** [verified, source]: fixed Steam 1.67 addresses as `static const` constants and site tables in each feature
file; each file compares the link stamp and SizeOfImage itself and SKIPs the whole feature on any other build; most patch
and hook sites check a Steam byte shape first (`Site` / `kShape` tables, `EntryHook(..., len, ...)`). No signatures, no
lookup table, nothing reads `sites-ea169.*` yet. **Wired 2026-11-27: docs/059** (one asi for both editions, gates, 8 operand rows added beside this map).

**Change** (design of the 11-26 version, unchanged in shape, now with a complete table):

1. `AtlasEdition()` in `atlas.cpp`: 1 = Steam 1.67 (`0x52DEC247`, `0xE5A000`), 2 = EA app 1.69.47 (`0x6707155C`,
   `0xEB5000` or `0xEB7000`, as ts3native `HostBuildOk`), 0 = anything else (all SKIP). Each feature asks it instead of
   comparing `kHostStamp` itself (11 files).
2. `AtlasAddr(steam)`: edition 1 returns it; edition 2 binary-searches `kAtlasEa169` (sorted by Steam address) and returns
   0 when `how == 0`. Sources keep Steam addresses (review stays against the Steam disassembly), as ts3native's `TS3A()`.
   Every site use goes through it: constants become `AtlasAddr(k...)` at install, call-target pointers are set at install
   instead of static initialisers (`g_planLocked`, `g_eaDtor`, the P1 function list), and vtable compares use the mapped
   value (born, rebase UH / FX lists, heightpager).
3. Whole-feature gate: resolve every site first; any 0, or `how 4` on a site without a shape check, stands the feature down
   with one log line naming the site and the edition. No partial installs.
4. **Shapes per edition**: shapes that hold absolute operands or rel32 calls differ on EA. Of the 49 shape rows the 11-26
   map carried, 39 equal the EA bytes as they are and 10 differ (GameClock pause set / clear, rings dirty / regen / show /
   save slot, loader A binds `0xD7EE2B` / `0xD7F82C` and `0xD7F35D`, `0x7D99F0`); the full shape tables were not compared
   one by one in this pass. Simplest rule: compare a shape with its absolute dwords and call operands passed through
   `AtlasAddr` (mask what the table cannot map), so no EA bytes enter the repo. A small generator can emit a per-edition
   shape column from the Steam tables plus `kAtlasEa169`.
5. Install time: EA `.text` is decrypted by the DRM stub at start-up; Atlas installs late (helper thread after the scene
   manager exists), as ts3native's EA build does [inferred: confirm in the first EA smoke].
6. Overlaps: R7 checks ts3native PortalFlagRefs at `0x828F6F` on EA; docs/031's rebase overlap list maps through the
   same table. Page files keep `linkStamp` so Steam pages refuse on EA (P1 `HeaderCheck`).

Effort [inferred]: steps 1-3 about 2-3 h of agent work (mechanical, 11 files, one self-check that `kAtlasEa169` is sorted
and every Steam constant in the sources has a row); step 4 about 1-2 h; then one EA laptop smoke per feature family.

## 4. Claims

- V-034-1 [verified]: the sims-3-modernization EA image is the decrypted 1.69.47 code (stamp, size, entropy, two anchors).
- V-034-2 [verified]: 428 of 437 Atlas sites (437 of 437 with §8) map to EA 1.69.47 with a unique byte match plus an agreeing xref, or with
  two or more independent xrefs; 52 of them also agree with ts3native's independent map.
- V-034-3 [verified, 2026-12-03, §8] (was I-034-1): the 9 `how 4` rows (§2) are right.
- I-034-2 [inferred]: the per-edition shape rule of §3.4 catches every operand difference (only 49 shapes compared).

## 5. Open questions

- CAW next to an EA app install: same CAW build? (assumed; CAW B7 RVAs are in CAW's own `Sims3Common.dll` and need no
  edition table.)
- `ATLAS_EA169_SIZE 0xEB7000` builds: same code as `0xEB5000` (ts3native accepts both) [inferred].

## 6. Table

Files: `native/atlas/sites-ea169.json` (every row: 1.67, 1.69, status, how, feature, label, section, evidence, Steam
shape where the 11-26 map had one, source file:line) and `native/atlas/sites-ea169.h` (`kAtlasEa169[]` = `{steam, ea,
how}` sorted by Steam address, 0 = unmatched). "ts3native agrees" = same pair in sims-3-modernization `ts3addr-ea169.h`.

| Feature | Site | 1.67 | 1.69 | Status (how) | Evidence |
|---|---|---|---|---|---|
| p1+rebase | aPkgCtor | `0x4A8F70` | `0x4A8EC0` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 6/6 agree |
| rebase | FindDatabase | `0x4AFDA0` | `0x4AFB10` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| w8192 | g_writeByte | `0x4DDA90` | `0x4DDC30` | verified (1) | exact unique, win 24; callers 6/6 agree |
| stream-height | kEaWrite | `0x4DDB00` | `0x4DDC80` | verified (1) | exact unique, win 24; callers 5/5 agree |
| rebase | aLockEnter | `0x4E16F0` | `0x4E18E0` | verified (1) | exact unique, win 24; callers 6/6 agree; ts3native agrees |
| rebase | aLockLeave | `0x4E17B0` | `0x4E19A0` | verified (1) | exact unique, win 24; callers 6/6 agree; ts3native agrees |
| stream-height+rebase+stream-terrain | kGetter | `0x4E3F70` | `0x4E41C0` | verified (2) | ambiguous by bytes; via 3 unique caller(s) whose call target is here, bytes equal; ts3native agrees |
| rebase | heap alloc (pond re-entry) | `0x4E3F90` | `0x4E41E0` | verified (1) | masked unique, win 48; calls in window 2/3 agree; callers 1/1 agree; ts3native agrees |
| rebase | Atlas/StripTD | `0x4E3FB0` | `0x4E4200` | verified (1) | exact unique, win 24; calls in window 1/2 agree; callers 3/3 agree |
| p1+rebase | aNew | `0x4E4170` | `0x4E43C0` | verified (1) | masked unique, win 24; calls in window 2/3 agree; callers 4/4 agree |
| p1 | aNewTagged | `0x4E41F0` | `0x4E4480` | verified (2) | ambiguous by bytes; via 4 unique caller(s) whose call target is here, bytes equal |
| rebase | heap free: null returns | `0x4E51B0` | `0x4E5410` | verified (1) | exact unique, win 24; callers 6/6 agree |
| stream-height | kGetter | `0x4E69D0` | `0x4E6C30` | verified (2) | near by bytes; via 6 unique caller(s) whose call target is here, bytes equal; ts3native agrees |
| born | born: skip list parsed, junk and comments left out | `0x4F3A21` | `0x4F3BF1` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| physics+rebase | aAddRef | `0x5044C0` | `0x732B00` | verified (1) | exact unique, win 24; callers 4/4 agree |
| core | kCfgReg | `0x58C380` | `0x58B990` | verified (1) | exact unique, win 24; calls in window 1/2 agree; callers 6/6 agree |
| rebase | UH-4 consume switch 0x593550: xchg [this+0xF8] | `0x593550` | `0x5932C0` | verified (1) | exact unique, win 24; callers 3/3 agree |
| rebase | UH-4 publish writes the write index +0x6C | `0x593633` | `0x5933A3` | verified (1) | exact unique, win 24; function 0x00593600 callers 1 agree |
| rebase | aPauseSet | `0x594300` | `0x594070` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 3/3 agree |
| rebase | pause bits clock+0x40 | `0x594314` | `0x594084` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| rebase | aPauseClear | `0x594330` | `0x5940A0` | verified (1) | masked unique, win 24; calls in window 5/5 agree; callers 4/4 agree |
| physics+rebase | frame count clock+0x4C | `0x594453` | `0x5941C3` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | transform bit global read | `0x5A9583` | `0x5A9C33` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| w8192 | g_readByte | `0x5FE380` | `0x57DDF0` | verified (2) | masked unique, win 48; calls in window 2/4 agree, 2 disagree; callers 0/6 agree, 6 disagree; byte match overruled: callers all call 0x0057DDF0, bytes equal |
| rebase | UH-3 entry rooms +0x90 | `0x6211B8` | `0x6221D8` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | rebase-uh.inl:834 | `0x627100` | `0x6284B0` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase | UH-1 lot hash next +0x190 | `0x627E2E` | `0x6291DE` | verified (1) | exact unique, win 24; function 0x00627E00 callers 4 agree |
| rebase | UH-1 internal node vtable 0xFEC0C0 | `0x628B8E` | `0x629F0E` | verified (1) | masked unique, win 24; calls in window 2/2 agree |
| w8192 | R1 | `0x63DC60` | `0x63F250` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | FindClosest block chunk key +0x28 | `0x652EB7` | `0x654507` | verified (1) | exact unique, win 24; function 0x00652D80 callers 1 agree |
| rebase | G-519 W init calls 0x6735C0(W+0x18; R, G) | `0x6540E9` | `0x6553C9` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| rebase | FindClosest object W+0xE0 (init call 0x654101) | `0x6540FB` | `0x6553DB` | verified (1) | masked unique, win 24; calls in window 5/5 agree |
| rebase | FindClosest gather empties candidates +0x30 / +0x34 | `0x65479F` | `0x655A3F` | verified (1) | exact unique, win 24; function 0x00654790 callers 1 agree |
| rebase | FindClosest gather clears flag 0x400 | `0x654A57` | `0x655CF7` | verified (1) | exact unique, win 24; function 0x00654790 callers 1 agree |
| rebase | locomotion manager global 0x11D9140 | `0x654D83` | `0x656023` | verified (1) | masked unique, win 24; calls in window 3/4 agree |
| w8192 | R2 | `0x654E83` | `0x656123` | verified (1) | exact unique, win 24; function 0x00654CC0 callers 2 agree |
| w8192 | R3 | `0x655514` | `0x6567B4` | verified (1) | exact unique, win 24; calls in window 1/2 agree |
| rebase | aClosedInit | `0x657650` | `0x658860` | verified (1) | exact unique, win 24; calls in window 1/2 agree; callers 2/2 agree; ts3native agrees |
| rebase | G-519 footprint node free ret 8 | `0x6576D4` | `0x6588E4` | verified (1) | function 0x657650 -> 0x658860 (verified, callers agree) + 0x84, bytes equal; the tool pick 0xA6D714 is a duplicate copy (its window call disagreed) |
| rebase | G-519 W reset: W+0xC4 = empty buckets 0x114C900 | `0x657F8D` | `0x65904D` | verified (1) | exact unique, win 24; function 0x00657EA0 callers 2 agree |
| rebase | G-519 W reset frees the old footprint nodes via 0x657650 | `0x658091` | `0x659151` | verified (1) | masked unique, win 24; calls in window 2/3 agree |
| w8192 | R4 | `0x65C47C` | `0x65D53C` | verified (1) | exact unique, win 24; function 0x0065BC20 callers 2 agree |
| w8192 | R5 | `0x65C786` | `0x65D846` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| w8192 | R6 | `0x65CA9B` | `0x65DB5B` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | UH-2 footprint hash key u64 +0 | `0x6643FA` | `0x66548A` | verified (1) | whole function identical with operands masked, sigmap unique (§8) |
| rebase | UH-1 tree vtable 0xFED994 | `0x66465E` | `0x6656EE` | verified (1) | exact unique, win 24; function 0x00664650 callers 1 agree |
| rebase | kSomPP | `0x66CE10` | `0x66E270` | verified (1) | exact unique, win 24; calls in window 2/3 agree; callers 2/2 agree |
| rebase | colour index, u32 per chunk | `0x66CE40` | `0x66E2A0` | verified (1) | exact unique, win 24; calls in window 0/1 agree; function 0x0066CE10 callers 2 agree |
| rebase | shoreline find: anchor G+0x30 | `0x66F8E2` | `0x670DE2` | verified (1) | exact unique, win 24; function 0x0066F8D0 callers 4 agree |
| rebase | shoreline find: key +0x10, left +4 | `0x66F8F0` | `0x670DF0` | verified (1) | exact unique, win 24; function 0x0066F8D0 callers 4 agree |
| rebase | G cell index z * width (+4) + x | `0x66FC44` | `0x671144` | verified (1) | exact unique, win 24; function 0x0066FB40 callers 1 agree |
| rebase | G-519 closed-list init body ret 8 | `0x6735BB` | `0x674B9B` | verified (1) | exact unique, win 24; calls in window 1/2 agree |
| rebase | aClosedInit | `0x6735C0` | `0x674BA0` | verified (1) | exact unique, win 24; calls in window 1/2 agree; callers 1/1 agree; ts3native agrees |
| physics | tree ctor: vtable 0xFEFB8C | `0x681776` | `0x682BC6` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| physics | tree ctor: inline levels at +0x2C | `0x681786` | `0x682BD6` | verified (1) | exact unique, win 24; function 0x00681770 callers 1 agree |
| physics | aReset | `0x6818F0` | `0x682D40` | verified (1) | exact unique, win 24; callers 2/2 agree |
| rebase | shape position +0x10 | `0x681922` | `0x682D72` | verified (1) | exact unique, win 24; function 0x006818F0 callers 2 agree |
| physics+rebase | insert: drop count +0x14 | `0x681962` | `0x682DB2` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| physics | insert: ret 4 | `0x68196D` | `0x682DBD` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| physics | insert: shape entry +0x48 | `0x68197B` | `0x682DCB` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| rebase | site: exact | `0x6819B0` | `0x682E00` | verified (1) | exact unique, win 48; calls in window 5/5 agree; ts3native agrees |
| physics | reinsert: ret 4 (one argument) | `0x6819C8` | `0x682E18` | verified (1) | exact unique, win 24; calls in window 4/4 agree |
| physics | aReset | `0x681A70` | `0x682EC0` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 1/1 agree |
| physics | reset: root node at tree+8 | `0x681A99` | `0x682EE9` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| physics | reset: level vector at tree+0x18 | `0x681AE4` | `0x682F34` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| physics+rebase | tree at realm +4 | `0x681E40` | `0x683290` | verified (2) | near by bytes; via 2 unique caller(s) whose call target is here, bytes equal |
| rebase | rebase-gaps.inl:84 | `0x682080` | `0x6834D0` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 3/3 agree; ts3native agrees |
| rebase | realm remove reads the index +0x38 | `0x68208E` | `0x6834DE` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| core+houseboat | kRootAddr | `0x682337` | `0x683787` | verified (1) | exact unique, win 48; calls in window 1/2 agree |
| rebase | rebase-gaps.inl:83 | `0x6823E0` | `0x683830` | verified (1) | exact unique, win 24; calls in window 0/1 agree; callers 2/2 agree; ts3native agrees |
| physics+rebase | realm shape vector +8 / +0xC | `0x6823EF` | `0x68383F` | verified (1) | exact unique, win 24; calls in window 1/2 agree |
| rebase | realm add stores the index +0x38 | `0x6823FF` | `0x68384F` | verified (1) | exact unique, win 24; calls in window 1/2 agree |
| rebase | SetUserData 0x682780 writes +0x40 / +0x44 | `0x682780` | `0x683BC0` | verified (1) | exact unique, win 24; held in vtable slot 0xFEFA48 -> 0x103AF8C (5/6 neighbour slots agree) |
| rebase | shape base ctor zeroes +0x40 / +0x44 | `0x682909` | `0x683D59` | verified (1) | exact unique, win 24; function 0x00682890 callers 6 agree |
| rebase | shape copy ctor copies +0x40 / +0x44 | `0x682986` | `0x683DB6` | verified (1) | whole function identical with operands masked, sigmap unique (§8) |
| physics+rebase | physics world global | `0x686A90` | `0x6880A0` | verified (1) | masked unique, win 24; calls in window 2/3 agree; callers 6/6 agree; ts3native agrees |
| rebase | physics add | `0x686ED0` | `0x6884D0` | verified (2) | near by bytes; via 6 unique caller(s) whose call target is here, bytes equal |
| rebase | physics add compares the current thread | `0x686EDA` | `0x6884DA` | verified (1) | exact unique, win 24; calls in window 3/4 agree |
| rebase | physics add's direct path: [world+8] 0x6823E0 | `0x686F42` | `0x688542` | verified (1) | masked unique, win 24; calls in window 3/4 agree |
| rebase | physics remove | `0x686F50` | `0x688550` | verified (1) | masked unique, win 24; calls in window 3/3 agree; callers 5/5 agree |
| rebase | physics remove's direct path: [world+8] 0x682080 | `0x686FBB` | `0x6885BB` | verified (1) | masked unique, win 24; calls in window 2/3 agree |
| physics+rebase | realm at physics world +8 | `0x68719C` | `0x68879C` | verified (1) | masked unique, win 24; calls in window 1/2 agree |
| physics+rebase | aRelease | `0x692720` | `0xA77970` | verified (1) | exact unique, win 24; 13 vtable slots holding it map to EA slots holding 0xA77970 with 2-3 neighbour slots agreeing |
| rebase | UH-4 consume skips while +0xF8 is set | `0x693796` | `0x694D06` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase | renderer getter | `0x6E8330` | `0x6E90F0` | verified (1) | exact unique, win 24; callers 6/6 agree |
| core | kSceneMgrPtr | `0x6E8340` | `0x6E9100` | verified (1) | masked unique, win 48; callers 2/2 agree |
| rebase | renderer remove | `0x6E84C0` | `0x6E9270` | verified (1) | masked unique, win 24; callers 6/6 agree |
| rebase | model writer compare entry | `0x6F51C0` | `0x6F5EF0` | verified (1) | exact unique, win 24; calls in window 0/1 agree; callers 1/1 agree |
| rebase | SceneNode_MarkDirty 0x6FAC70 | `0x6FAC70` | `0x6FB8D0` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 6/6 agree |
| rebase | scene model writer 0x6FCF50 (matrix arg) | `0x6FCF50` | `0x6FDBB0` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 4/4 agree |
| rebase | scene object manager global 0x11D1CF8 | `0x6FDE10` | `0x6FEA90` | verified (1) | masked unique, win 24; calls in window 1/1 agree; callers 6/6 agree |
| rebase | scene buckets at SOM+4 | `0x6FE3C0` | `0x6FF080` | verified (1) | masked unique, win 24; calls in window 2/2 agree |
| rebase | scene node at model+8 | `0x6FE3D9` | `0x6FF099` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase | UH-5 fog map buckets SOM+0x118C | `0x6FE8C0` | `0x6FF580` | verified (1) | exact unique, win 24; function 0x006FE890 callers 1 agree |
| rebase | UH-5 fog writer map SOM+0x1188 | `0x701F85` | `0x702C55` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| rebase | UH-6 EffectsManager global 0x11D2E50 | `0x720DBF` | `0x721ADF` | verified (1) | masked unique, win 24; calls in window 1/3 agree |
| rings | aSave | `0x742A50` | `0x7438C0` | verified (1) | masked unique, win 24; calls in window 2/2 agree |
| rings | stub asm immediate (push) | `0x742A56` | `0x7438C6` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| rebase | kWrPondVt | `0x742D00` | `0x743B70` | verified (1) | masked unique, win 24; calls in window 3/4 agree |
| rebase | UH-7 register takes R+8 with EA's lock 0x4E16F0 | `0x74E3A7` | `0x74F2E7` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| rebase | route unregister 0x74E410 | `0x74E410` | `0x74F350` | verified (1) | masked unique, win 24; calls in window 3/3 agree; callers 1/1 agree |
| rebase | UH-7 route list head +0x38 | `0x75377C` | `0x75467C` | verified (1) | masked unique, win 24; calls in window 1/2 agree |
| rebase | UH-7 RouteManager global 0x11D40C4 | `0x753819` | `0x754719` | verified (1) | masked unique, win 24; calls in window 2/3 agree |
| rebase | route dtor 0x75D640 | `0x75D640` | `0x75E600` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 1/1 agree |
| rebase | route dtor writes the route vtable | `0x75D651` | `0x75E611` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| longroute | kGuardSite | `0x760DE1` | `0x761DA1` | verified (1) | masked unique, win 24; calls in window 1/1 agree |
| rings | aSaveImpl | `0x7692B0` | `0x76A230` | verified (1) | masked unique, win 48; calls in window 1/1 agree; callers 6/6 agree |
| physics+rebase | clock 0x11CDD48 | `0x76B37F` | `0x76C26F` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| rings | regen call 0x784F74 | `0x784F74` | `0x786144` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| rebase | rebase-wr-check.inl:271 | `0x78F2B0` | `0x790440` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 6/6 agree; ts3native agrees |
| p1 | new id | `0x7CFC00` | `0x7D09A0` | verified (1) | masked unique, win 24; calls in window 2/2 agree; callers 6/6 agree |
| p1 | aReaderCtor | `0x7D3C30` | `0x7D3AC0` | verified (2) | ambiguous by bytes; via 2 unique caller(s) whose call target is here, bytes equal |
| p1 | aReaderDtor | `0x7D3C60` | `0x7D3AF0` | verified (2) | ambiguous by bytes; via 4 unique caller(s) whose call target is here, bytes equal |
| p1 | aWriterDtor | `0x7D3EC0` | `0x7D3D70` | verified (1) | masked unique, win 96; calls in window 1/2 agree; callers 3/3 agree |
| p1 | aWriterCtor | `0x7D3F70` | `0x7D3E20` | verified (1) | masked unique, win 24; calls in window 3/3 agree; callers 2/2 agree |
| p1 | aWriterInit | `0x7D4420` | `0x7D42D0` | verified (1) | exact unique, win 48; calls in window 1/2 agree; callers 2/2 agree |
| p1 | aTableDtor | `0x7D6660` | `0x7D65E0` | verified (1) | exact unique, win 24; calls in window 4/4 agree; callers 6/6 agree |
| p1 | aTableSave | `0x7D6710` | `0x7D6690` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 6/6 agree |
| p1 | aTableCtor | `0x7D69B0` | `0x7D6930` | verified (1) | masked unique, win 48; calls in window 1/1 agree; callers 6/6 agree |
| p1 | aTableLoad | `0x7D71C0` | `0x7D7140` | verified (1) | exact unique, win 48; calls in window 1/1 agree; callers 6/6 agree |
| p1+rebase | aCtxCtor | `0x7D76F0` | `0x7D7670` | verified (1) | exact unique, win 24; callers 6/6 agree |
| p1+rebase | aCtxDtor | `0x7D7760` | `0x7D76E0` | verified (1) | exact unique, win 24; callers 5/5 agree |
| p1 | pkg ctor | `0x7D8290` | `0x7D8210` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 4/4 agree |
| physics+rebase | aQuery | `0x7D9810` | `0x7D9790` | verified (1) | exact unique, win 24; calls in window 3/4 agree |
| rebase | dispatch: job fn 0x7D9840 | `0x7D9840` | `0x7D97C0` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| physics+rebase | aDispatch | `0x7D98C0` | `0x7D9840` | verified (1) | masked unique, win 24; calls in window 5/5 agree; callers 5/5 agree; ts3native agrees |
| rebase | dispatch: job fn 0x7D9840 | `0x7D994E` | `0x7D98CE` | verified (1) | masked unique, win 24; calls in window 4/5 agree |
| rebase | main thread id | `0x7D99D0` | `0x7D9950` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 6/6 agree |
| physics+rebase | sim thread id | `0x7D99F0` | `0x7D9970` | verified (1) | masked unique, win 96; callers 6/6 agree |
| rebase | rebase-uh.inl:886 | `0x807AA0` | `0x806D50` | verified (1) | whole function identical with operands masked, sigmap unique (§8) |
| rebase | footprint vt+0x6C 0x80E130 (lot count down) | `0x80E130` | `0x80D3E0` | verified (1) | exact unique, win 24; EA vtable slot 0x1036BC4 holds it |
| rebase | rebase-uh.inl:884 | `0x80EED0` | `0x80E1E0` | verified (1) | masked unique, win 24; calls in window 2/2 agree; callers 5/5 agree |
| rebase | UH-8 footprint base vtable 0x1020AE8 in the base ctor | `0x80EEE3` | `0x80E1F3` | verified (1) | masked unique, win 24; calls in window 2/2 agree |
| rebase | rebase-uh.inl:885 | `0x80F2F0` | `0x80E610` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 3/3 agree |
| rebase | 0x81A0E0 plain record, point 0 | `0x81A11B` | `0x8192CB` | verified (1) | exact unique, win 24; function 0x0081A0E0 callers 6 agree |
| rebase | 0xE99B65D5 re-tags the plain record | `0x81AC07` | `0x819DB7` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | 0x443F45CE record after the portal record | `0x81B168` | `0x81A318` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | segment record type to path +0xB0 | `0x81C194` | `0x81B344` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | segment record point to path +0xC0 | `0x81C1AF` | `0x81B35F` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | path copy ctor 0x81FA20 | `0x81FA20` | `0x81E980` | verified (1) | masked unique, win 48; calls in window 1/1 agree; callers 2/2 agree |
| rebase | path dtor 0x81FF60 | `0x81FF60` | `0x81EEC0` | verified (1) | exact unique, win 96; callers 2/2 agree |
| rebase | path ctor 0x8204B0 | `0x8204B0` | `0x81F410` | verified (1) | masked unique, win 96; calls in window 2/2 agree; callers 6/6 agree |
| rebase | routing lock +0x918, counter 0x1021CF0 | `0x829374` | `0x828134` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase | world planner W at routing world +0x960 | `0x829C0E` | `0x8289AE` | verified (1) | exact unique, win 24; function 0x00829C00 callers 6 agree |
| rebase | WaterGrid_BuildFromWorld 0x82A030 (thiscall routing world) | `0x82A030` | `0x828DD0` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 3/3 agree; ts3native agrees |
| w8192 | log text | `0x82A1CF` | `0x828F6F` | verified (1) | exact unique, win 24; calls in window 1/1 agree; ts3native agrees |
| w8192 | R7 | `0x82A1D4` | `0x828F74` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| longroute | g_planLocked | `0x82C6E0` | `0x82B3B0` | verified (1) | exact unique, win 24; calls in window 0/1 agree; callers 3/3 agree; ts3native agrees |
| rebase | graph at routing world +0x54 | `0x82F9A1` | `0x82E611` | verified (1) | exact unique, win 24; function 0x0082F910 callers 1 agree |
| rebase | build/buy exit tail: routing world +0x983 test before 0x82A030 | `0x8352E4` | `0x833F54` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| rebase | routing world global | `0x836200` | `0x834E70` | verified (1) | masked unique, win 48; calls in window 5/5 agree; ts3native agrees |
| rebase | locomotion body slot agent+0x30 | `0x839D75` | `0x838AA5` | verified (1) | exact unique, win 24; function 0x00839D60 callers 4 agree |
| rebase | rail track hash count +8, buckets +4 | `0x83CEA7` | `0x83BB17` | verified (1) | masked unique, win 48; calls in window 1/1 agree |
| rebase | locomotion agent list head +0x40 | `0x83CEF3` | `0x83BB63` | verified (1) | exact unique, win 24; function 0x0083CED0 callers 1 agree |
| rebase | locomotion agent link +0x40 | `0x83CF2C` | `0x83BB9C` | verified (1) | exact unique, win 24; calls in window 1/2 agree |
| rebase | stairs body vtable 0x1027390 | `0x854BB8` | `0x853858` | verified (1) | masked unique, win 48; calls in window 2/3 agree |
| rebase | rail body vtable 0x1027690 | `0x857236` | `0x855EF6` | verified (1) | whole function identical with operands masked, sigmap unique (§8) |
| rebase | rail body point +0x100 | `0x85761C` | `0x8562DC` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | Distribute stop message id +0x124 | `0x8CEAAF` | `0x8CF70F` | verified (1) | masked unique, win 24; calls in window 1/1 agree |
| rebase | Distribute stop: call 0x44C470, test eax | `0x8CEABC` | `0x8CF71C` | verified (1) | masked unique, win 24; calls in window 1/1 agree |
| rebase | UH-6 Particles interface vtable at +8 | `0x8FD2F8` | `0x8FDDF8` | verified (1) | masked unique, win 48; function 0x008FD2C0 callers 1 agree |
| rebase | UH-6 Particles live list sentinel +0x1C | `0x8FE234` | `0x8FED34` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | UH-6 Ribbon interface vtable at +4 | `0x907AD9` | `0x908569` | verified (1) | whole function identical with operands masked, sigmap unique (§8) |
| rebase | UH-6 Ribbon points +0x13C | `0x9086B1` | `0x9092E1` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| w8192 | kCawReadRva | `0x911800` | `0x9120E0` | verified (1) | exact unique, win 24; function 0x00911760 callers 1 agree |
| rebase | UH-6 world hash buckets mgr+0x368 | `0x9173CF` | `0x917BFF` | verified (1) | masked unique, win 48; calls in window 1/1 agree |
| rebase | UH-6 pending effect index vector +0x40 | `0x91A76A` | `0x91AE3A` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase | UH-6 live effect index vector +0x50 | `0x91BB16` | `0x91C1E6` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | UH-6 update recomputes a dirty effect 0x92E0C0 | `0x91BC0A` | `0x91C2DA` | verified (1) | masked unique, win 24; calls in window 1/1 agree |
| rebase | UH-6 Start keeps its argument at +0x3C | `0x92DA15` | `0x92DFE5` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | UH-6 effect components +0x220 / +0x224 | `0x92DA2D` | `0x92DFFD` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase | component mask +0x2C | `0x935770` | `0x935BE0` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 5/5 agree; ts3native agrees |
| rebase | components from +0x34 | `0x9357B3` | `0x935C23` | verified (1) | exact unique, win 24; function 0x00935770 callers 5 agree |
| p1 | aSetDtor | `0x936CE0` | `0x9370B0` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 1/1 agree |
| p1 | aSetMode | `0x936DB0` | `0x937180` | verified (1) | exact unique, win 24; callers 1/1 agree |
| p1 | aSetInit | `0x936EB0` | `0x937280` | verified (1) | masked unique, win 24; calls in window 1/1 agree; callers 4/4 agree |
| p1 | aSetFill | `0x9375A0` | `0x937970` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 3/3 agree |
| rebase | object service global | `0x938B50` | `0x938F10` | verified (1) | exact unique, win 24; callers 5/5 agree; ts3native agrees |
| rebase | id hash 0x409 buckets (push edi; mov edi, 0x409; div edi) | `0x93910C` | `0x9394CC` | verified (1) | exact unique, win 48; function 0x00938ED0 callers 3 agree |
| rebase | id hash chain +0x10 | `0x93912D` | `0x9394ED` | verified (1) | exact unique, win 24; function 0x00938ED0 callers 3 agree |
| p1 | new id | `0x939420` | `0x9397E0` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 6/6 agree; ts3native agrees |
| p1 | aScriptSaveBegin | `0x94ED90` | `0x94F4B0` | verified (1) | masked unique, win 48; calls in window 1/1 agree; callers 2/2 agree |
| p1 | script drain | `0x94EF80` | `0x94F6A0` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 2/2 agree |
| p1 | script-context vtable slot 3 compare | `0x94FB60` | `0x950240` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| p1 | script drain | `0x94FF00` | `0x9505E0` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 2/2 agree |
| p1 | script-context vtable slot 2 compare | `0x950240` | `0x950920` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| rebase | transform parent +0x30 | `0x958EEC` | `0x9595FC` | verified (1) | exact unique, win 24; calls in window 4/4 agree |
| rebase | transform position +0x20 | `0x958EFC` | `0x95960C` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase | camera main +0x94 | `0x96B489` | `0x96BA19` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | camera +0x98 | `0x96B4A2` | `0x96BA32` | verified (1) | exact unique, win 24; function 0x0096B440 callers 1 agree |
| rebase | camera edit +0xB0 | `0x96B551` | `0x96BAE1` | verified (1) | exact unique, win 24; function 0x0096B440 callers 1 agree |
| rebase | camera target +0x770 | `0x971629` | `0x971C69` | verified (1) | whole function identical with operands masked, sigmap unique (§8) |
| rebase | camera controller vtable | `0x973B62` | `0x9741E2` | verified (1) | masked unique, win 24; calls in window 5/5 agree |
| stream-height | kGetter | `0xAA8300` | `0xAA6DC0` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 1/1 agree |
| stream-height | heightpager.cpp:71 | `0xAA83BC` | `0xAA6E7C` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| stream-height | kGetter | `0xAA83D0` | `0xAA6E90` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 1/1 agree |
| stream-height | kGetter | `0xAA8410` | `0xAA6ED0` | verified (1) | masked unique, win 24; callers 1/1 agree |
| stream-height | heightpager.cpp:70 | `0xAA86FB` | `0xAA71BB` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| stream-height | heightpager.cpp:70 | `0xAA8717` | `0xAA71D7` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| stream-height | heightpager.cpp:71 | `0xAA87ED` | `0xAA72AD` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| rebase | UH-3 builders read lot+0x1A0 | `0xAB2C8E` | `0xAB185E` | verified (1) | exact unique, win 24; function 0x00AB2C50 callers 6 agree |
| rebase | UH-3 builders read lot+0x190 | `0xAB2D14` | `0xAB18E4` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rebase | rebase-uh.inl:833 | `0xAB2E30` | `0xAB1A00` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 6/6 agree |
| rebase | rebase-uh.inl:832 | `0xAB2F00` | `0xAB1AD0` | verified (2) | near by bytes; via 6 unique caller(s) whose call target is here, bytes equal |
| born+p1 | kBornSlot | `0xAB5130` | `0xAB3D00` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 2/2 agree |
| rebase | lot origin +0x190 | `0xAB854F` | `0xAB71BF` | verified (1) | exact unique, win 24; function 0x00AB8540 callers 6 agree |
| rebase | aLotMoved | `0xAB8CF0` | `0xAB7960` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 2/2 agree |
| rebase | lot matrix +0x1B0 | `0xAB8D02` | `0xAB7972` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| born | born.inl:543 | `0xABCDEF` | `0xABBBBF` | verified (1) | exact unique, win 24; function 0x00ABCB80 callers 6 agree |
| rebase | remote call result byte +8 | `0xABD3DA` | `0xABC1AA` | verified (1) | whole function identical with operands masked, sigmap unique (§8) |
| rebase | lot corners +0x134 | `0xABE43C` | `0xABD37C` | verified (1) | whole function identical with operands masked, sigmap unique (§8) |
| p1 | aLotToScene | `0xAC1130` | `0xAC07B0` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 1/1 agree; ts3native agrees |
| rings | aMarkDirty | `0xAC3680` | `0xAC2DD0` | verified (1) | exact unique, win 24; calls in window 4/4 agree; callers 1/1 agree |
| rings | stub asm immediate (push) | `0xAC368A` | `0xAC2DDA` | verified (1) | exact unique, win 24; calls in window 3/3 agree |
| rings | aImpFree | `0xAD9C00` | `0xAD92A0` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 4/4 agree |
| rings | aShow | `0xAD9F80` | `0xAD9620` | verified (1) | masked unique, win 24; calls in window 4/4 agree; callers 5/5 agree |
| rings | stub asm immediate (push) | `0xAD9F86` | `0xAD9626` | verified (1) | masked unique, win 24; calls in window 5/5 agree |
| rings | show call 0xAEB35A | `0xAEB35A` | `0xAE9D8A` | verified (1) | masked unique, win 24; calls in window 10/10 agree |
| rings | stub asm immediate (cmp) | `0xAEB35F` | `0xAE9D8F` | verified (1) | masked unique, win 24; calls in window 10/10 agree |
| rebase | pond ctor entry | `0xB605E0` | `0xB5ED40` | verified (1) | whole function identical with operands masked, sigmap unique (§8) |
| rebase-sea | rebase-sea-check.inl:70 | `0xB60A11` | `0xB5F171` | verified (1) | exact unique, win 24; function 0x00B60970 callers 6 agree |
| rebase-sea | rebase-sea-check.inl:70 | `0xB60B33` | `0xB5F293` | verified (1) | masked unique, win 24; calls in window 1/1 agree |
| rebase-sea+rebase | rebase-sea-check.inl:49 | `0xB61E50` | `0xB605B0` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 4/4 agree |
| rebase-sea | rebase-sea-check.inl:49 | `0xB62900` | `0xB61000` | verified (1) | exact unique, win 24; callers 6/6 agree |
| rebase | rebase-wr-check.inl:271 | `0xB63340` | `0xB61A40` | verified (1) | exact unique, win 24; calls in window 4/4 agree; callers 1/1 agree |
| rebase | intersection recompute (thiscall, ret) | `0xB71860` | `0xB70190` | verified (1) | exact unique, win 24; EA intersection and sticker vtable slots 0x10B976C / 0x10B97D4 hold it |
| rebase | spline recompute (thiscall, ret) | `0xB76020` | `0xB748C0` | verified (1) | exact unique, win 48; calls in window 1/1 agree |
| rebase | bridge recompute (thiscall, ret) | `0xB767C0` | `0xB75060` | verified (1) | exact unique, win 24; calls in window 5/5 agree |
| rebase | wr site: the RN teardown entry is listed | `0xB7E960` | `0xB7CDE0` | verified (1) | masked unique, win 24; calls in window 1/1 agree; callers 2/2 agree |
| rebase | road partition dirty byte +0xC | `0xB85078` | `0xB83578` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase-sea | sea range site: Sea_PostLoad calls Sea_UpdateBounds 0xC0BB60 | `0xC0BB60` | `0xC09EB0` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 1/1 agree |
| rebase-sea | sea range site: Sea_PostLoad calls Sea_UpdateBounds 0xC0BB60 | `0xC0DD43` | `0xC0C093` | verified (1) | exact unique, win 48; calls in window 4/4 agree |
| rebase-sea | sea range site: Sea_PostLoad calls Sea_UpdateBounds 0xC0BB60 | `0xC0DD48` | `0xC0C098` | verified (1) | exact unique, win 48; calls in window 4/4 agree |
| rebase-sea | rebase-sea-check.inl:49 | `0xC0E670` | `0xC0C9C0` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 1/1 agree |
| rebase-sea | sea tile rebuild: null rect test | `0xC0E679` | `0xC0C9C9` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase-sea | sea tile grid init call 0xB62900 | `0xC0E6E5` | `0xC0CA35` | verified (1) | masked unique, win 24; calls in window 2/2 agree |
| rebase-sea | rebase-sea-check.inl:49 | `0xC0E6EA` | `0xC0CA3A` | verified (1) | masked unique, win 48; calls in window 2/2 agree |
| rebase-sea | sea tile surface call 0xB61E50 | `0xC0E71E` | `0xC0CA6E` | verified (1) | masked unique, win 24; calls in window 2/2 agree |
| rebase-sea | rebase-sea-check.inl:49 | `0xC0E723` | `0xC0CA73` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| rings | fog near store 0xC12E7E | `0xC12E7E` | `0xC1118E` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rings | fog far store 0xC12E85 | `0xC12E85` | `0xC11195` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rings | fog near read 0xC1335F | `0xC1335F` | `0xC1166F` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| rings | fog far read 0xC13386 | `0xC13386` | `0xC11696` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| w8192 | header bound | `0xC21A85` | `0xC1FE35` | verified (1) | exact unique, win 24; function 0x00C21A20 callers 2 agree |
| stream-paint | paintpager.cpp:640 | `0xC21B60` | `0xC1FF10` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 6/6 agree |
| stream-paint | paintpager.cpp:642 | `0xC21BC0` | `0xC1FF70` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 1/1 agree |
| stream-paint | paintpager.cpp:641 | `0xC21C20` | `0xC1FFD0` | verified (1) | exact unique, win 24; calls in window 2/3 agree; callers 1/1 agree |
| stream-paint | paintpager.cpp:646 | `0xC21FF0` | `0xC203A0` | verified (1) | exact unique, win 24; calls in window 4/4 agree; callers 2/2 agree |
| stream-paint | paintpager.cpp:643 | `0xC22360` | `0xC20710` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 6/6 agree |
| w8192 | saver flag write 1 | `0xC228DC` | `0xC20C8C` | verified (1) | masked unique, win 24; calls in window 8/8 agree |
| w8192 | saver flag write 2 | `0xC22905` | `0xC20CB5` | verified (1) | masked unique, win 24; calls in window 7/7 agree |
| stream-paint | paintpager.cpp:647 | `0xC22A70` | `0xC20E20` | verified (1) | exact unique, win 24; calls in window 4/4 agree; callers 1/1 agree |
| w8192 | saver 1 tag | `0xC22A9B` | `0xC20E4B` | verified (1) | masked unique, win 24; calls in window 5/5 agree |
| w8192 | saver 2 tag | `0xC22C54` | `0xC21004` | verified (1) | masked unique, win 24; calls in window 5/5 agree |
| stream-paint | paintpager.cpp:645 | `0xC22EF0` | `0xC212A0` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 4/4 agree |
| stream-paint | paintpager.cpp:644 | `0xC23800` | `0xC21CC0` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 6/6 agree |
| stream-paint | paintpager.cpp:648 | `0xC238E0` | `0xC21DA0` | verified (1) | exact unique, win 24; calls in window 1/3 agree; callers 1/1 agree |
| w8192 | reader 1 index | `0xC23BD4` | `0xC22094` | verified (1) | exact unique, win 24; calls in window 4/4 agree |
| w8192 | g_paintFail1 | `0xC23C75` | `0xC22135` | verified (1) | exact unique, win 24; calls in window 4/4 agree |
| w8192 | reader 2 index | `0xC23F4A` | `0xC2240A` | verified (1) | exact unique, win 24; calls in window 4/4 agree |
| w8192 | g_paintFail1 | `0xC23FD1` | `0xC22491` | verified (1) | function 0x00C23CB0 callers 1 agree at the same offset, bytes equal; near: 4 candidates, neighbour delta picks one |
| stream-height | heightpager.cpp:62 | `0xC2422C` | `0xC226EC` | verified (1) | masked unique, win 48; calls in window 2/2 agree |
| stream-height | heightpager.cpp:63 | `0xC243A9` | `0xC22869` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| stream-height | heightpager.cpp:64 | `0xC245F7` | `0xC22AB7` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| stream-height | heightpager.cpp:62 | `0xC24F9C` | `0xC2345C` | verified (1) | masked unique, win 48; calls in window 3/4 agree |
| stream-height | heightpager.cpp:69 | `0xC251F7` | `0xC23697` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| stream-height | heightpager.cpp:66 | `0xC25C53` | `0xC24153` | verified (1) | masked unique, win 24; calls in window 2/3 agree |
| stream-height | heightpager.cpp:65 | `0xC2815C` | `0xC266BC` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| stream-height | kEaWrite | `0xC29B80` | `0xC280E0` | verified (1) | masked unique, win 24; calls in window 3/3 agree; callers 1/1 agree |
| stream-height | kEaWrite | `0xC29BC0` | `0xC28120` | verified (1) | exact unique, win 24; callers 1/1 agree |
| stream-height | kSlotSample | `0xC29C60` | `0xC281D0` | verified (1) | exact unique, win 24; held in vtable slot 0x1076934 -> 0x10C12D4 |
| stream-height | kSlotSample | `0xC29CC0` | `0xB94300` | verified (2) | 537 identical copies by bytes; slot 0 of the verified vtable 0x107690C -> 0x10C12AC holds it (EA linker folded it elsewhere); first 13 bytes equal |
| rebase | ok | `0xC29CE0` | `0xC28230` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 2/2 agree |
| rebase | ok | `0xC29DB0` | `0xC28300` | verified (1) | masked unique, win 48; calls in window 5/5 agree; callers 5/5 agree |
| stream-height | heightpager.cpp:67 | `0xC29F69` | `0xC284B9` | verified (1) | masked unique, win 24; calls in window 1/1 agree |
| rebase | shape clone | `0xC2A040` | `0xC28590` | verified (1) | exact unique, win 24; callers 3/3 agree |
| stream-height | kEaWrite | `0xC2A240` | `0xC28790` | verified (1) | masked unique, win 24; calls in window 0/1 agree; callers 1/1 agree |
| rebase | descriptor shape | `0xC2A840` | `0xC28D90` | verified (1) | exact unique, win 24; callers 3/3 agree; ts3native agrees |
| stream-height | heightpager.cpp:68 | `0xC2A9B8` | `0xC28F08` | verified (1) | masked unique, win 24; calls in window 2/2 agree |
| stream-height | heightpager.cpp:72 | `0xC2AA32` | `0xC28F82` | verified (1) | masked unique, win 24; calls in window 2/3 agree |
| stream-height | heightpager.cpp:72 | `0xC2AB18` | `0xC290A8` | verified (1) | masked unique, win 48; calls in window 4/4 agree |
| rebase | ok | `0xC2C4D0` | `0xC2A9B0` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 1/1 agree |
| rebase | rebase-strip-grid.inl:27 | `0xC2CCD0` | `0xC2B1B0` | verified (1) | exact unique, win 192; calls in window 1/1 agree; callers 1/1 agree |
| rebase | ok | `0xC2DC70` | `0xC2C150` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 1/1 agree |
| rebase | WorldManager_PostWaterGridDirty 0xC61FE0 (WM+0x1B4 test) | `0xC61FE0` | `0xC613B0` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 2/2 agree; ts3native agrees |
| rebase | rebase-wr-check.inl:271 | `0xC622D0` | `0xC61660` | verified (1) | masked unique, win 24; calls in window 5/5 agree; ts3native agrees |
| rebase | road network WM+0x5C | `0xC625CC` | `0xC6195C` | verified (1) | masked unique, win 24; calls in window 5/6 agree |
| rebase | world init ret 8 | `0xC6277A` | `0xC61B0A` | verified (1) | masked unique, win 24; calls in window 3/4 agree |
| stream-height | heightpager.cpp:73 | `0xC62C49` | `0xC61FD9` | verified (1) | masked unique, win 24; calls in window 5/5 agree |
| rebase | WM+0x46 set (0xC645F0) | `0xC645F0` | `0xC63A10` | verified (1) | exact unique, win 24; calls in window 3/3 agree; callers 3/3 agree |
| rebase | lot list WM+0x9C / +0xA0 | `0xC686CB` | `0xC67A4B` | verified (1) | exact unique, win 24; calls in window 4/4 agree |
| rebase | world origin z WM+0xB8 | `0xC68779` | `0xC67AF9` | verified (1) | exact unique, win 24; function 0x00C68680 callers 6 agree |
| rebase | lot index dirty WM+0x1CC | `0xC6888F` | `0xC67C0F` | verified (1) | masked unique, win 24; calls in window 1/2 agree |
| rebase | pond alloc tag 0x1079974, size 0x550 | `0xC6AF92` | `0xC6A312` | verified (1) | exact unique, win 24; calls in window 3/4 agree |
| rebase | H1b pond in edi (mov ecx, edi) | `0xC6AFC8` | `0xC6A348` | verified (1) | masked unique, win 24; calls in window 2/3 agree |
| rebase | wr site H1b: the call gets rel32 to the thunk | `0xC6AFCD` | `0xC6A34D` | verified (1) | masked unique, win 24; calls in window 1/2 agree |
| rebase | wr site H1b: the call gets rel32 to the thunk | `0xC6AFD2` | `0xC6A352` | verified (1) | masked unique, win 24; calls in window 1/2 agree |
| rebase | pond list WM+0x100 | `0xC6AFE6` | `0xC6A366` | verified (1) | exact unique, win 24; calls in window 1/2 agree |
| rebase | H1b false frees edi | `0xC6B032` | `0xC6A3B2` | verified (1) | masked unique, win 24; calls in window 3/4 agree |
| rebase | WM+0x46 test before the rebuild (0xC6BCCC) | `0xC6BCCA` | `0xC6B04A` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase | WM+0x46 clear (0xC6C072) | `0xC6C06F` | `0xC6B3EF` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| rebase | aLoadWorld | `0xC6CF80` | `0xC6C300` | verified (1) | exact unique, win 24; calls in window 4/4 agree; callers 2/2 agree; ts3native agrees |
| rebase | wr site H1: the push gets the thunk address | `0xC6D16E` | `0xC6C4EE` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase | H2 event 0x0A pushed | `0xC6D3E1` | `0xC6C761` | verified (1) | masked unique, win 24; calls in window 5/6 agree |
| rebase | H2 call of world event 0x78F2B0 | `0xC6D3E4` | `0xC6C764` | verified (1) | masked unique, win 24; calls in window 5/6 agree |
| rebase | rebase-wr-check.inl:271 | `0xC6D3E9` | `0xC6C769` | verified (1) | masked unique, win 24; calls in window 6/7 agree |
| rings | sky 0xC6D825 | `0xC6D825` | `0xC6CBA5` | verified (1) | masked unique, win 24; calls in window 7/8 agree |
| p1 | aLotSave | `0xC6F520` | `0xC6E890` | verified (1) | exact unique, win 24; calls in window 2/3 agree |
| born+p1 | aLotLoad | `0xC70320` | `0xC6F690` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| p1 | aLotNames | `0xC71740` | `0xC70A70` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 2/2 agree |
| rebase | C 0xB2D882 key in 0xC7ECE0 (package writer) | `0xC7ED34` | `0xC7E364` | verified (1) | exact unique, win 24; calls in window 4/4 agree |
| rebase | D 0xB2D882 key in 0xC7F750 | `0xC7F8CA` | `0xC7EF3A` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| rebase | E 0xB2D882 key in 0xC7F750 | `0xC7F997` | `0xC7F007` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| rebase | A 0xAE39399F key in 0xC80300 | `0xC8035E` | `0xC7F9CE` | verified (1) | exact unique, win 24; calls in window 1/2 agree |
| rebase | G 0xB2D882 key in 0xC825F0 | `0xC82762` | `0xC81DC2` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| rebase | H 0xB2D882 key from the cell centre in 0xC825F0 (R-8) | `0xC82E6B` | `0xC824CB` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| rebase | cell stream step | `0xC83D00` | `0xC83360` | verified (1) | exact unique, win 48; calls in window 2/2 agree; callers 3/3 agree |
| rebase | B 0xAE39399F key in 0xC83D00 | `0xC83D70` | `0xC833D0` | verified (1) | masked unique, win 24; calls in window 2/2 agree |
| rebase | F 0xB2D882 key in 0xC845C0 | `0xC8489D` | `0xC83EFD` | verified (1) | exact unique, win 24; calls in window 3/3 agree |
| rebase | frame update restream test | `0xC84AE0` | `0xC84140` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| rebase | cell dtor | `0xC85F10` | `0xC85560` | verified (1) | exact unique, win 24; calls in window 4/4 agree; callers 1/1 agree |
| rebase | cell ctor | `0xC86170` | `0xC857C0` | verified (1) | exact unique, win 24; calls in window 1/1 agree; callers 1/1 agree |
| stream-height | heightpager.cpp:69 | `0xC875AD` | `0xC86BFD` | verified (1) | masked unique, win 24; calls in window 1/1 agree |
| stream-terrain | terrainpager.cpp:564 | `0xC87C30` | `0xC87950` | verified (1) | exact unique, win 24; calls in window 2/2 agree; callers 1/1 agree |
| stream-terrain | terrainpager.cpp:562 | `0xC883E0` | `0xC87A30` | verified (1) | exact unique, win 24; calls in window 1/2 agree; callers 2/2 agree |
| stream-terrain | terrainpager.cpp:565 | `0xC885B9` | `0xC87D79` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| stream-terrain | terrainpager.cpp:566 | `0xC88806` | `0xC87FC6` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| stream-terrain | terrainpager.cpp:563 | `0xC88B30` | `0xC882F0` | verified (1) | exact unique, win 24; callers 4/4 agree |
| w8192 | kCawStamp | `0xCF9000` | `0xCF87F0` | verified (1) | exact unique, win 24; function 0x00CF8890 callers 1 agree |
| rebase | blocked find: key mod count +0x364, buckets +0x360 | `0xD38B08` | `0x665DB8` | verified (1) | function 0x00D38B00 callers 6 agree at the same offset, bytes equal; near: 27 candidates, neighbour delta picks one |
| rebase | blocked find: key +0, next +8 | `0xD38B1F` | `0x665DCF` | verified (1) | exact unique, win 24; function 0x00D38B00 callers 6 agree |
| rebase | rail track hash next +0x14 | `0xD4E575` | `0xB792C5` | verified (1) | exact unique, win 24; function 0x00D4E550 callers 4 agree |
| loaderA | 89 37 8B 4E 04 89 4F 04 8B 56 04 89 3A 89 7E 04 | `0xD78153` | `0xD783C3` | verified (1) | masked unique, win 24; calls in window 2/2 agree |
| loaderA | 8D 8E D0 0B 00 00 E8 FA 92 FF FF | `0xD7EE2B` | `0xD7F1EB` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| loaderA | 8D 48 08 A3 14 E5 1E 01 | `0xD7F35D` | `0xD7F71D` | verified (1) | exact unique, win 24; calls in window 2/2 agree |
| loaderA | 8D 8E D8 0B 00 00 E8 F9 88 FF FF | `0xD7F82C` | `0xD7FBEC` | verified (1) | masked unique, win 24; calls in window 3/3 agree |
| loaderA | 8B 43 20 85 C0 | `0xD80C26` | `0xD80FE6` | verified (1) | exact unique, win 24; function 0x00D80BC0 callers 2 agree |
| loaderA | C7 47 18 01 00 00 00 | `0xD80C60` | `0xD81020` | verified (1) | exact unique, win 24; calls in window 1/1 agree |
| loaderA | 83 F8 02 | `0xD80F3D` | `0xD812FD` | verified (1) | masked unique, win 24; calls in window 2/2 agree |
| loaderA | 83 F8 02 | `0xD810F1` | `0xD814B1` | verified (1) | exact unique, win 24; function 0x00D80BC0 callers 2 agree |
| loaderA | 83 F8 03 0F 85 86 FA FF FF | `0xD811EB` | `0xD815AB` | verified (1) | masked unique, win 24; calls in window 4/4 agree |
| loaderA | 8B CB E8 67 E1 FF FF | `0xD81CF5` | `0xD820B5` | verified (1) | exact unique, win 24; calls in window 7/7 agree |
| loaderA | 8B CB E8 67 E1 FF FF | `0xD81D12` | `0xD820D2` | verified (1) | masked unique, win 24; calls in window 7/7 agree |
| core | kLogHostStamp | `0xE82550` | `0xE82570` | verified (1) | masked unique, win 24; calls in window 6/6 agree; callers 6/6 agree; ts3native agrees |
| core | kBoxMovss | `0xEC9D23` | `0xEC9D03` | verified (1) | masked unique, win 24; calls in window 3/4 agree |
| core | kBoxMovss | `0xEC9D49` | `0xEC9D29` | verified (1) | masked unique, win 24; calls in window 1/2 agree |
| stream-height | kGetter | `0xF1D820` | `0x7AA710` | verified (2) | exact unique, win 24; callers 0/4 agree, 4 disagree; byte match overruled: callers all call 0x007AA710, bytes equal |
| rebase | camera glue +0x14 | `0xF20C20` | `0xA3D350` | verified (1) | exact unique, win 24; callers 6/6 agree |
| rebase | aClosedInit | `0xF98A58` | `0xFE2B70` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| p1+rebase | kLotVtable | `0xFB2600` | `0xFFC7A8` | verified (1) | data ref from 2 matched code window(s) |
| rebase | kResManP | `0xFB2DA0` | `0xFFCF18` | verified (1) | data ref from 2 matched code window(s); ts3native agrees |
| rebase-sea | rebase-sea-check.inl:70 | `0xFB2F6C` | `0xFFD0E4` | verified (1) | data ref from 3 matched code window(s) |
| rebase | rebase-gaps-check.inl:180 | `0xFEB5F8` | `0x1036B58` | verified (1) | data ref from 2 matched code window(s); ts3native agrees |
| rebase | footprint vtable +0x6C is 0x80E130 | `0xFEB664` | `0x1036BC4` | verified (2) | vtable 0xFEB5F8 -> 0x1036B58 (verified) slot 27; EA slot holds 0x80D3E0 = map of 0x80E130 |
| rebase | rebase-uh.inl:476 | `0xFEB720` | `0x1036C80` | verified (2) | code ref from a unique masked window; same +0x4B560 as the verified vtables 0xFEB5F8 / 0xFEB848; ts3native agrees (3 EA vtables share its slot pattern, so slots alone do not decide) |
| rebase | rebase-uh.inl:476 | `0xFEB848` | `0x1036DA8` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| rebase | rebase-uh.inl:476 | `0xFEB970` | `0x1036ED0` | verified (1) | code ref (one of 2 Steam refs maps by masked window) reads 0x1036ED0, same +0x4B560 as vtables 0xFEB5F8..0xFEBE38; ts3native agrees; exe-addr-map xref 0x1036DA8 was wrong (that is 0xFEB848) |
| rebase | rebase-uh.inl:476 | `0xFEBA98` | `0x1036FF8` | verified (1) | data ref from 2 matched code window(s); ts3native agrees |
| rebase | rebase-uh.inl:476 | `0xFEBBC0` | `0x1037120` | verified (1) | data ref from 2 matched code window(s); ts3native agrees |
| rebase | rebase-uh.inl:476 | `0xFEBD10` | `0x1037270` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| rebase | rebase-uh.inl:476 | `0xFEBE38` | `0x1037398` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| rebase | kUhTreeVt | `0xFEC0C0` | `0x1037610` | verified (1) | data ref from 2 matched code window(s) |
| rebase | kUhTreeVt | `0xFED994` | `0x1038EDC` | verified (1) | data ref from 2 matched code window(s) |
| rebase | descriptor shape vtable +0xC is SetUserData | `0xFEFA48` | `0x103AF8C` | verified (2) | vtable 0xFEFA3C -> 0x103AF80 slot 3: 5 of 6 neighbour slots map to the EA slots; slot value 0x682780 -> 0x683BC0 |
| physics | kPhysWorldPP | `0xFEFB8C` | `0x103B0CC` | verified (1) | data ref from 2 matched code window(s) |
| core+houseboat | kRootAddr | `0xFEFBCC` | `0x103B10C` | verified (2) | sole code ref in each image: operand of verified reader 0x682337 -> 0x683787 (+2), same float value 4096.0 |
| rebase | m | `0xFF97F8` | `0x1044D20` | verified (1) | data ref from 2 matched code window(s) |
| rebase | model vtable 0xFF97F8 +0x20 = 0x6F51C0 | `0xFF9818` | `0x1044D40` | verified (2) | model vtable 0xFF97F8 -> 0x1044D20 (41/41 slots, no shift) +0x20; slot holds 0x6F5EF0 = map of 0x6F51C0 |
| rebase | kUhArrayVt | `0xFF99D8` | `0x1044EE0` | verified (1) | data ref from 2 matched code window(s) |
| rebase | rebase-p3.inl:211 | `0x1000000` | `0x1000000` | verified (1) | data ref from 3 matched code window(s) |
| rebase | rebase-uh-check.inl:91 | `0x10041C8` | `0x104F780` | verified (1) | data ref from 2 matched code window(s) |
| rebase | uh7-goal-unknown | `0x100421C` | `0x104F7D4` | verified (1) | data ref from 1 matched code window(s); vtable slots agree (votes 3, no slot shift) |
| rebase | rebase-uh.inl:406 | `0x100423C` | `0x104F7F4` | verified (2) | vtable slot pattern: 8 of 9 neighbour slots map, one EA hit |
| rebase | uh7-goal-unknown | `0x100425C` | `0x104F814` | verified (1) | data ref from 3 matched code window(s) |
| rebase | rebase-gaps-check.inl:126 | `0x100429C` | `0x104F854` | verified (1) | data ref from 2 matched code window(s) |
| rebase | kUhRouteMgrPP | `0x10047CC` | `0x104FD84` | verified (1) | data ref from 3 matched code window(s) |
| rebase | rebase-uh.inl:476 | `0x1020AE8` | `0x106BB40` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| rebase | kLotVt | `0x1020C78` | `0x106BCD0` | verified (1) | data ref from 3 matched code window(s) |
| rebase | kGsPathVt | `0x10214D8` | `0x106C530` | verified (1) | data ref from 3 matched code window(s) |
| rebase | kLotVt | `0x1021CF0` | `0x106CD48` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| rebase | rebase.cpp:1411 | `0x1027000` | `0x1072068` | verified (2) | .rdata vtable words: 3 of 4 neighbour slots map (0x848470/0x848480/0x848740 -> 0x846E90/0x846EA0/0x847180), same offset |
| rebase | kVtRail | `0x1027390` | `0x10723F8` | verified (1) | data ref from 2 matched code window(s) |
| rebase | kVtRail | `0x1027690` | `0x10726F8` | verified (1) | data ref from 2 matched code window(s) |
| rebase | kFxParticles | `0x103B9D8` | `0x10869F0` | verified (1) | data ref from 2 matched code window(s) |
| rebase | rebase-uh.inl:696 | `0x103BF20` | `0x1086F38` | verified (1) | data ref from 1 matched code window(s); vtable slots agree (votes 3, no slot shift) |
| rebase | rebase-uh.inl:701 | `0x103C3D8` | `0x10873F0` | verified (1) | data ref from 2 matched code window(s) |
| rebase | rebase-uh.inl:700 | `0x103CD10` | `0x1087D28` | verified (1) | data ref from 2 matched code window(s) |
| rebase | rebase-uh.inl:699 | `0x103D2F8` | `0x1088328` | verified (1) | data ref from 2 matched code window(s) |
| rebase | rebase-uh.inl:696 | `0x103D428` | `0x1088458` | verified (2) | vtable slot pattern: 5 of 5 neighbour slots map, one EA hit (the +1 slot vote of exe-addr-map is the vtable start, not this slot) |
| rebase | rebase-uh-check.inl:43 | `0x103E150` | `0x1089180` | verified (1) | data ref from 2 matched code window(s) |
| rebase | rebase-uh.inl:696 | `0x103E408` | `0x1089438` | verified (1) | data ref from 2 matched code window(s) |
| rebase | kFxParticles | `0x103EDD0` | `0x1089DF0` | verified (1) | data ref from 2 matched code window(s) |
| rebase | kFxParticles | `0x103F9E8` | `0x108AA08` | verified (1) | data ref from 2 matched code window(s) |
| rebase | rebase-uh.inl:696 | `0x10405E0` | `0x108B600` | verified (1) | data ref from 1 matched code window(s); vtable slots agree (votes 8, no slot shift) |
| rebase | rebase-uh.inl:696 | `0x1040810` | `0x108B830` | verified (1) | data ref from 2 matched code window(s) |
| rebase | rebase-uh.inl:696 | `0x1040A88` | `0x108BAA8` | verified (1) | data ref from 1 matched code window(s); vtable slots agree (votes 3, no slot shift) |
| rebase | rebase-uh.inl:696 | `0x1040B58` | `0x108BB78` | verified (1) | data ref from 1 matched code window(s); vtable slots agree (votes 5, no slot shift) |
| rebase | kFxParticles | `0x1042528` | `0x108D550` | verified (1) | data ref from 1 matched code window(s); vtable slots agree (votes 38, no slot shift) |
| p1 | kLotVtable | `0x1043F8C` | `0x108EF9C` | verified (1) | data ref from 2 matched code window(s) |
| rebase | kVtLot | `0x1045CF8` | `0x1090D00` | verified (1) | data ref from 2 matched code window(s) |
| p1+rebase | kAtlasLayerVtable (world tree layer node, main 8101c3c) | `0x10641B0` | `0x10AEAA8` | verified (1) | data ref from 2 matched code windows; vtable slots 0-29 +0 (28/30 map, 23 votes); lot walk 0xC66700 -> 0xC65B70 exact |
| p1+rebase+rings | kLotVtable | `0x1065268` | `0x10AFB50` | verified (1) | data ref from 2 matched code window(s) |
| born | born: other lot class not skipped | `0x1065269` | `0x10AFB51` | verified (2) | self-test value only (lot vtable + 1), derived from 0x1065268 -> 0x10AFB50; not a hook site |
| born | kBornSlot | `0x106528C` | `0x10AFB74` | verified (2) | lot vtable 0x1065268 -> 0x10AFB50 slot 9: 7 of 7 slots map (slot 0 = 0x5044C0 -> 0x732B00) |
| rebase | kWrPondVt | `0x106DDF0` | `0x10B86C8` | verified (1) | data ref from 2 matched code window(s) |
| rebase | bridge vtable +0x44 = 0xB767C0 | `0x106EDEC` | `0x10B96C4` | verified (2) | bridge vtable 0x106EDA8 -> 0x10B9680 +0x44; 6 of 6 neighbour slots map, one EA hit; slot holds 0xB75060 = map of 0xB767C0 |
| rebase | intersection vtable +0x44 = 0xB71860 | `0x106EE8C` | `0x10B976C` | verified (2) | intersection vtable slot: 9 of 9 neighbour slots map, one EA hit; slot holds 0xB70190 |
| rebase | sticker vtable +0x44 = 0xB71860 | `0x106EEF4` | `0x10B97D4` | verified (2) | sticker vtable slot: 8 of 8 neighbour slots map (best of 3 hits, others 7), xref agrees; slot holds 0xB70190 |
| rebase | spline vtable +0x44 = 0xB76020 | `0x106EF6C` | `0x10B984C` | verified (2) | spline vtable 0x106EF28 -> 0x10B9808 +0x44; 9 of 9 slots map, one EA hit; slot holds 0xB748C0 = map of 0xB76020 |
| rebase | rebase-strip-grid-check.inl:45 | `0x1076334` | `0x10C0CD4` | verified (1) | data ref from 2 matched code window(s) |
| stream-height | kEaWrite | `0x107690C` | `0x10C12AC` | verified (1) | data ref from 2 matched code window(s) |
| stream-height | kSlotSample | `0x1076934` | `0x10C12D4` | verified (2) | vtable 0x107690C -> 0x10C12AC slot 10: 3 of 4 neighbour slots map; slot value 0xC29C60 -> 0xC281D0 |
| rebase | rebase-strip-grid-check.inl:14 | `0x1076B0C` | `0x10C14AC` | verified (1) | data ref from 2 matched code window(s) |
| rebase | rebase-wr.inl:742 | `0x1079974` | `0x10C4314` | verified (2) | sole code ref in each image: push operand of verified site 0xC6AF92 -> 0xC6A312 (+1), same 4-byte tag |
| stream-height+rebase | kSlotSample | `0x107A538` | `0x10B2D5C` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| rebase | kCellOwnerVt | `0x107A664` | `0x10C5010` | verified (1) | data ref from 2 matched code window(s) |
| rebase | rebase.cpp:1331 | `0x114C900` | `0x11A1900` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| rings | save slot 0x11601E0 | `0x11601E0` | `0x11B5FD0` | verified (2) | .data function table: 3 of 3 slots map (0x742A50 -> 0x7438C0, unique value in EA data) |
| stream-terrain | terrainpager.cpp:49 | `0x118454C` | `0x11DA42C` | verified (2) | sole code ref in each image (0xC87DD7 -> 0xC873F7 by masked window), same initial value |
| rebase | kResManP | `0x11C78D8` | `0x1221958` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| core | kCfgReg | `0x11CDD00` | `0x1227D80` | verified (1) | EA getter 0x58AEA0 and setter 0x58AEB0 read [0x1227D80]; the setter is the call target of verified site 0x58B597 -> 0x58ABA7; ts3native agrees; exe-addr-map xref 0x122DD34 was wrong |
| rebase | kUhTreeVt | `0x11CDD2C` | `0x1227DAC` | verified (1) | data ref from 3 matched code window(s) |
| physics+rebase | kPhysWorldPP | `0x11CDD48` | `0x1227DC8` | verified (1) | data ref from 3 matched code window(s) |
| core+physics+rebase | kPhysicsWorld | `0x11CF490` | `0x1229540` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| core+rebase | kSceneMgrPtr | `0x11D1860` | `0x122B910` | verified (1) | data ref from 3 matched code window(s) |
| rebase | kUhTreeVt | `0x11D1CF8` | `0x122BDA8` | verified (1) | data ref from 3 matched code window(s) |
| rebase | kUhFxMgrPP | `0x11D2E50` | `0x122CF00` | verified (1) | data ref from 3 matched code window(s) |
| rebase | kUhRouteMgrPP | `0x11D40C4` | `0x122E174` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| p1 | kWorldMgrPP | `0x11D8900` | `0x12329B0` | verified (1) | data ref from 2 matched code window(s) |
| rebase | kMainIdP | `0x11D8A88` | `0x1232B38` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| physics+rebase | kPhysWorldPP | `0x11D8A8C` | `0x1232B3C` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| longroute+oop+rebase+w8192 | kRoutingWorldPP | `0x11D9128` | `0x12331D8` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| rebase | kSomPP | `0x11D9140` | `0x12331F0` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| p1+rebase | kWorldMgrPP | `0x11DC350` | `0x12363F0` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| rebase | kObjSvcPP | `0x11E9158` | `0x12431F8` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| rebase | kCamSvcPP | `0x11E9400` | `0x12434A0` | verified (1) | data ref from 3 matched code window(s) |
| houseboat+longroute+oop+p1+rebase+rings+w8192 | kHbWmPtr | `0x11ECBC4` | `0x1246C54` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |
| core+p1 | kLogHostStamp | `0x11EE514` | `0x12485A4` | verified (1) | data ref from 3 matched code window(s); ts3native agrees |

## 8. The last 9 rows (2026-12-03, EA laptop, branch `ea169-sites-1203` = main 7cda5b3 + the port)

Static, no game run. The port merged onto current main: `node tools/ea169-port-check.ts --base main` PASS (44 files, 0 lost,
0 new address literals), so the 437 sites plus 8 operand rows plus the layer vtable (446) still cover every Atlas game address.

Each of the 9 `how 4` rows was proven by the method of sims-3-modernization docs/678 §10 [verified]:

1. `tools/sigmap.ts gen` (sims-3-modernization) on the Steam exe with the 9 sites: 9 unique signatures; `sigmap.ts match`
   against the EA memory image `probe-out/ts3-ea169.bin`: 9 unique, each at the EA address of the table.
2. The containing function (bounded by the `CC` padding before and after it) disassembled with dumpbin in both images; every
   6-8 digit hex operand outside the function masked, in-function branch targets compared as offsets: identical in all 9, the
   site at the same offset, same length and instruction count.
3. Direct `E8` / `E9` callers of the function start counted in both `.text` sections: equal counts.

| Steam site | EA site | Function Steam -> EA | Bytes / instructions | Site offset | Callers |
|---|---|---|---|---|---|
| `0x6643FA` UH-2 key | `0x66548A` | `0x664370` -> `0x665400` | 261 / 106 | +0x8A | 2 / 2 |
| `0x682986` shape copy ctor | `0x683DB6` | `0x682950` -> `0x683D80` | 89 / 30 | +0x36 | 6 / 6 |
| `0x807AA0` footprint dtor | `0x806D50` | `0x807AA0` -> `0x806D50` | 82 / 28 | +0 | 4 / 4 |
| `0x857236` rail body vtable store | `0x855EF6` | `0x857220` -> `0x855EE0` | 66 / 18 | +0x16 | 1 / 1 |
| `0x907AD9` UH-6 Ribbon vtable | `0x908569` | `0x907AA0` -> `0x908530` | 479 / 80 | +0x39 | 1 / 1 |
| `0x971629` camera target | `0x971C69` | `0x971620` -> `0x971C60` | 25 / 9 | +0x9 | 0 / 0 (called through a pointer) |
| `0xABD3DA` remote call result | `0xABC1AA` | `0xABD3C0` -> `0xABC190` | 59 / 26 | +0x1A | 0 / 0 (called through a pointer) |
| `0xABE43C` lot corners | `0xABD37C` | `0xABE150` -> `0xABD090` | 1170 / 293 | +0x2EC | 2 / 2 |
| `0xB605E0` pond ctor | `0xB5ED40` | `0xB605E0` -> `0xB5ED40` | 232 / 48 | +0 | 1 / 1 |

The first pass named other containing functions for `0x6643FA` (`0x664330`, whose callers disagreed), `0x682986`
(`0x682930`) and `0xABE43C` (`0xABE280`); the padding bounds above are the real starts (the callers of those starts agree).

The table now has no `how 4` row; `AtlasSelfCheckSites` tests the inferred-site gate rule with a stand-in row. Build of
`ea169-sites-1203` with the portable MSVC (`/W4 /WX` clean, page core `0x8185382E`): every rundll32 self-check keeps its
count (P1 32, w8192 218, config probe 17, houseboat 15, oop D2 11, D6 7, physics 14, ready 14 = main's 12 + its 2 new
`Registered(100+g)` checks, rings 41, scene box 13, sites 30, rebase 707 twice), and `AtlasSelfCheckEa169` on the decrypted
image: `24/24 gates pass, inferred sites covered 0/0`, runtime self-checks on EA 8/8, PASS (35 checks). No EA bytes are in
this repo: the compare ran from scratch scripts, only addresses and counts are written here.
