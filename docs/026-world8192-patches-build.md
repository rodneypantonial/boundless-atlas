# 026. 8192 m in-memory patches built into atlas.asi (2026-11-26)

Build + static, **no game run** (other jobs had the game). Builds docs/008 B1-B3 as designed in docs/010 and
docs/019 §2.2. Read with capstone on our Steam 1.67 `TS3W.exe` copy (link stamp `0x52DEC247`, image size
`0xE5A000`, base `0x400000`). EA 1.69 and the retail 1.67 exe are not mapped: the module stands down there. No
decompiled code or EA bytes are quoted. sims3-modernization is "the mod"; its docs are "mod docs/NN".

Tags: **[verified]** = read in the disassembly or compared with the exe file in this pass; **[verified NNN]** =
verified in that doc; **[inferred]**.

## 0. Result

- `atlas.asi` 0.2.1-w8192 (0.2.0 plus the rule-review fixes of §10) has a new section `[World8192]` with three switches, each **off by default**:
  `Routing`, `PaintIndex`, `PhysicsRoot`. Source: `native/atlas/world8192.cpp` (new), `atlas.cpp` (physics switch,
  shared log).
- 14 code sites + 1 data address. All 14 sites compare equal to the exe file, with the bytes before each site
  [verified, §2]. On the retail 1.67 exe all 14 differ, so the byte check alone already refuses it.
- Self-check: 210 checks, 0 failed, run by `rundll32 atlas.asi,AtlasSelfCheck8192` (§5). It runs every stub, not
  only the math, and checks that the routing stubs keep xmm0-7 and the x87 state.
- Paint saves: the savers run only for `LoadSaveManager.SaveWorld`, which writes the world file in CAW's
  edit-in-game mode, never the `.sims3` player save [verified, §3.3]. A guard keeps version 3 for a player save
  anyway.
- Conflicts: one, routing site R7 against the mod's `[EaCrashFixes] PortalFlagRefs` (on in the mod's current
  ini). Atlas stands down at R7 when that switch is on (§4).
- Two corrections to earlier docs (§3.2): the paint index is built from two bytes at **two** places, not one, and
  the second reader does branch on the version.
- Not proven by anything here: that the game runs with the hooks in place. The first job of the queue (§6) is that
  proof and needs no large world.
- Added later the same day (§9): the generator writes paint format version 4 and the paint header's cell records,
  and the strip world `AtlasStrip_8192.world` is built from them (two lots and 3,973 waypoints above chunk 16,383,
  262,144 paint tiles). Job 4 of the queue loads it. Offline checks only, no game run.

## 1. Switches

`atlas.ini`, section `[World8192]`. Steam 1.67 only (link stamp and image size checked before any site is read).

| Switch | What it does | On a world up to 4096 m |
|---|---|---|
| `Routing=1` | seven reader hooks: the 14-bit chunk of a lot portal's waypoint reference (portal `+0x4C`) is rebuilt to the full chunk from the stored bits and the portal's own position (docs/010 §2.1) | the stub returns the stored 14 bits, as vanilla (graph of 16,384 chunks or fewer: early return, no counter) |
| `PaintIndex=1` | paint format version 4 with a 4-byte tile index: both readers, the header check's upper bound, both savers' tag, the saver's per-tile write | a version-3 map is read as vanilla; a map of 65,536 tiles or fewer is written as version 3 |
| `PhysicsRoot=1` | the data write of the physics root `0xFEFBCC`, 4096.0 to 8192.0 (same code as `[WorldSize] PhysicsRootM=8192`, which wins when both are set) | 8 m leaves instead of 4 m; no other change |

- All-or-nothing per switch: every site of a switch must match before the first is written. Exception: R7 (§4).
- Log, `atlas.log`: one line per site, `w8192 <switch> <site> 0x<address>: installed (N bytes, expected bytes
  matched, read back ok)` or `skipped (<reason>)`, then `w8192 <switch>: N of M sites installed`. A switch that is
  off logs `w8192 <switch>: off (<switch>=0)`. Another exe: one `w8192: SKIP not TS3W.exe Steam 1.67 ...` line.
- Counters, one line every 15 s when a value moved: `w8192 counters: routing graph W x H chunks, rebuilt N (above
  16383: M), fallback K; paint wide tiles read ..., read fails ..., tags written v3 .. v4 .., wide tiles written
  ..; wide maps kept at v3: small graph .., player save ..`. The first 8 routing fallbacks each get a line with the
  portal's reference and position.
- Household Sims: no exemption is needed. Nothing is capped, skipped, delayed or faked; the game reads the chunk
  and the tile the world file means. On worlds up to 4096 m every stub returns the vanilla value by construction.

## 2. Sites, as verified

"Before" = bytes in front of the site that the module also compares, so a look-alike instruction elsewhere cannot
pass. Every site starts on an instruction boundary and replaces whole instructions [verified]. `tools` check:
the site table of the source was compared with the exe file by script (14 of 14 match on Steam 1.67, 0 of 14 on
retail 1.67).

### 2.1 Routing (docs/010 §3)

| Site | Bytes | Replaced | Portal at the site | Result register | What follows [verified] |
|---|---|---|---|---|---|
| R1 `0x63DC60` | 5 (+3 before) | the 16-bit mask of `cx` | list at `ebx`, index `ebp` | `cx` | a mask of `edx` sets the flags again before any branch |
| R2 `0x654E83` | 6 (+2) | the 32-bit mask of `ecx` | `edi` | `ecx` | two loads, then an add |
| R3 `0x655514` | 5 (+3) | mask of `cx` | `ebx` | `cx` | a 16-bit store, then a shift |
| R4 `0x65C47C` | 5 (+3) | mask of `cx` | pointer at `esi` | `cx` | a mask of `eax` |
| R5 `0x65C786` | 5 (+3) | mask of `cx` | pointer at `edi` | `cx` | a store, then a shift |
| R6 `0x65CA9B` | 5 (+3) | mask of `dx` | `eax` | `dx` | a store, a load, then a shift |
| R7 `0x82A1D4` | 6 (+2) | mask of `edx` | pointer at `edi` | `edx` | a load, then an add |

- Each site is one instruction; the patch is a 5-byte call (plus one no-op at the 6-byte sites). No branch can
  land inside it.
- The flags the replaced mask set are dead at all seven sites (last column), so the stub does not rebuild them.
- Stubs keep the general registers with `pushad` / `popad` and write the result into the saved copy of the result
  register, 16 bits wide at the 16-bit sites (the upper half keeps what it had, as with the vanilla mask). The C
  code runs inside `RouteSafe`, which keeps the SSE and x87 state: `fxsave` into a 16-byte aligned 512-byte slot on
  the calling thread's stack, `fninit` and the default MXCSR for the C code, `fxrstor` after. Needed: `xmm0` is live
  across R2 (loaded at `0x654E32`, compared at `0x654F98` on the `je 0x654F93` path) and the function of R4-R6
  mixes x87 and SSE code [verified]. 0.2.0 saved only the general registers (rule review, §10).
- Graph of the site: a routing graph is `{ width, height, chunk table, base }` in chunks. R2 and R5 hold it in
  `edx` (`[[esp+0x20]+0x10]`, loaded by the game just before the site), R4 in `edi - 0x14`, R6 at
  `[[site esp+0x28]+0x10]` (two cdecl arguments of `0x6564D0` are still pushed there), R7 is the routing world's own
  graph at `esi + 0x54` (it reads the table at `esi + 0x5C`). Width at `+0`, table at `+8` [verified: the search
  at `0x654B0E` multiplies by `[graph]` and reads `[graph+8]`; R2 and R5 read table and base at `+8` / `+0xC`];
  height at `+4` [inferred: the routing world's `+0x58` beside `+0x54`]. R1 and R3 have no graph pointer at hand and
  use the routing world's.
- Inputs of the rebuild, read on every call: routing world (R1, R3, or a NULL site graph) = the pointer the game's
  own getter returns (`0x8292D0` jumps to `0x836200`, which loads the global `0x11D9128` [verified]); graph width
  and height = routing world
  `+0x54`, `+0x58` [verified mod docs/91; consistent with R7, which reads the chunk table at `+0x5C`]; world
  origin = world manager (`0x11ECBC4`) `+0xB4`, `+0xB8` [verified mod docs/91]; portal position `+0x50`, `+0x54`
  [verified, read as floats at `0x655194`].
- Fallback to the stored 14 bits, counted and logged: position (0, 0) with a reference, portal outside the graph,
  rebuilt chunk outside the graph, a graph of more than 65,536 chunks, no world manager, a NaN.
- **Difference from docs/010 §3:** the hooks are installed at start, not "only when the loaded graph has more
  than 16,384 chunks". The graph is loaded long after the module, and writing code while game threads run is
  worse than a stub that returns the vanilla value on small graphs. The effect on small worlds is the same.

### 2.2 Paint

| Site | Bytes | Replaced | Function | Calling facts read [verified] |
|---|---|---|---|---|
| reader 1 index `0xC23BD4` | 15 | the four instructions that join the two index bytes | loader `0xC238E0` (`ret 4`, one caller `0xC29E57`) | at the site: index bytes at stack `+0x12`, `+0x13`; file tag `+0x2C`; stream context `+0x44` (stream `+8`, ok byte `+0x14`); `ecx`, `edx` reloaded after the site; next instruction is the compare with the tile count |
| reader 2 index `0xC23F4A` | 15 | the same four instructions | second reader `0xC23CB0` (`ret 8`, one caller `0xC29D86`) | index bytes `+0x12`, `+0x13`; tag `+0x20`; context `+0x40`; `ecx`, `edx` reloaded after |
| header bound `0xC21A85` | 6 | the compare with "magic + version 3", as a data change to version 4 | header check `0xC21A20` (`ret 0xC`, two callers: both readers) | lower bound and byte-order handling untouched |
| saver 1 tag `0xC22A9B` | 5 (+1) | the push of the version-3 tag | saver `0xC22A70` | map object in `edi`, tile count at `+0x18`; flags dead after |
| saver 2 tag `0xC22C54` | 5 (+1) | the same push | saver `0xC22C30` | map object in `esi` |
| saver flag write 1 `0xC228DC` | 5 (+3) | the call that writes the flag byte 1 | per-layer writer `0xC22770` (two callers: both savers) | callee `0x4DDA90` is cdecl (stream, value), returns 1 = ok; tile index in `esi` |
| saver flag write 2 `0xC22905` | 5 (+3) | the call that writes the flag byte 0 | same | same |

- No branch targets inside either 15-byte reader range [verified, scan of both functions].
- The tag slot is written only by the header check and never again in either reader [verified, every stack
  reference near the slot read with its push depth].
- Extra bytes are read with the game's own one-byte read `0x5FE380` (thiscall on the stream context, one
  argument, `ret 4` [verified]), which also records a failed read in the context as every other read does.
- A short read of the two extra bytes takes the reader's own read-fail exit, as EA's check right before the site
  does for the three vanilla bytes: the stub tests the context's ok byte (`+0x58` / `+0x54` on the stack), drops its
  return address and jumps to `0xC23C75` (reader 1) or `0xC23FD1` (reader 2), both reached by EA's `je` at the
  site's stack depth; they free the buffer and return false [verified]. The site check includes that compare and
  `je` (11 bytes before each reader site), so the offset and exit address are the file's. 0.2.0 returned index
  `0xFFFFFFFF` and dropped only the tile (rule review, §10).
- The saver's wide decision is made once, at the tag (tile count above 65,536), kept per thread and used by the
  per-tile writes of that save, so tag and records cannot disagree.

### 2.3 Physics

Unchanged code from P0 (docs/014: the write was seen in a game log there). Guards: the one reader's operand at
`0x682339` must be `0xFEFBCC` and the value must be 4096.0 [both verified against the file]; read-back logged.
`0x10ABF334` is the same constant in CAW's `Sims3Common.dll`: another process, not reachable from `atlas.asi`
(CAW proxy, docs/008 B7).

## 3. Paint: the wide format, and two corrections

### 3.1 Format version 4 (defined here; the CAW mirror and the generator must write the same)

- Tag: EA's magic with **4** in the version byte (second-lowest byte), lowest byte free as before (docs/010 §6).
- Per tile record: index high byte, index low byte, flag byte (all three as version 3), **then index bits 16-23,
  then bits 24-31**, then the block data as version 3.
- Why the two bytes sit after the flag byte: both readers have read all three vanilla bytes when they build the
  index, so one stub at that point covers it; the saver's flag-byte call is the matching point on the write side.
  A contiguous 4-byte index would need the two byte reads hooked as well, four more sites.
- A game without the switch refuses a version-4 map at the header check [verified 010]. With the switch on, a
  version-3 map is read exactly as before.
- Everything after the index is 32-bit already [verified 019]; the tile count is 32-bit [verified 006].

### 3.2 Corrections

- **docs/019 V-019-1, docs/006 row 3:** the index is joined from two bytes in **two** functions: loader `0xC238E0`
  at `0xC23BD4` and the second reader `0xC23CB0` at `0xC23F4A`, same four instructions. docs/010 left the second
  reader's body unread; it is read now.
- **docs/010 §6 "neither loader branches on the version":** the second reader does. It takes the version from the
  tag's low word and has two branches, below 2 and below 3 (`0xC23CFE`, `0xC23D4C`). Version 4 takes the "3 or
  more" path, so the layout it reads is the version-3 one plus our two bytes. The first loader has no branch.
- The second reader is called from a function that looks its resource up by another type id than the world
  paint map; which resource that is was not traced [inferred: a per-save or per-lot paint map of the same class].

### 3.3 Where a version-4 map is saved (rule review, 2026-11-26)

Traced with capstone on our Steam 1.67 copy [verified, call and pointer scan of the whole image]:

| Step | Address | What |
|---|---|---|
| savers | `0xC22A70`, `0xC22C30` | one caller each, `0xC2C7B2` / `0xC2C812`, both in `0xC2C740` |
| `0xC2C740` | one caller `0xC6B1B6` | in `0xC6B090` (thiscall on the world manager; arguments: the destination package, a key) |
| `0xC6B090` | one caller `0xC6CDD8` | first stores the package name at world manager `+0xF0` (`0xC6B0D1`), then saves the paint map (`0xC6B1B6`), the routing world (`0x8293D0`) and more into that package |
| `0xC6CC40` | one caller `0x742E96` | opens a package (`World/WorldFile`) at the path it is given; refuses with "Can't save in build\buy without launching game via World Builder" in one mode |
| `0x742E50` | one caller `0x743030` | path = world manager `+0xF0` (getter `0xC60CB0`): the world file the game was started on; result texts `World/LoadSave/SaveWorld*` |
| `0x743020` | set at `0x7435D0` in `0x743470` | callback of the save-world process |
| `0x743680` | native method table entry `0x11601F8` | `ScriptCore.LoadSaveManager::LoadSaveManager_SaveWorld` |

- The script side calls `LoadSaveManager.SaveWorld` only from the options save when `World.IsEditInGameFromWBMode()`
  is true (game started from CAW's "edit in game"); the normal save goes to `LoadSaveManager_SaveGame_Impl`
  (`0x742A50`, the `.sims3` save), which does not reach `0xC6CC40` [verified: `0xC6CC40` and `0xC6B090` have one
  call each and no pointer to them exists in the image].
- **Destination: the world file (`.world`) in CAW's edit-in-game save, never the `.sims3` player save** on EA's
  paths. A script mod that calls `LoadSaveManager.SaveWorld` in normal play would write the world file the game was
  started on [inferred: world manager `+0xF0` in normal play not read].
- Guard built (0.2.1): `SaveTag` writes version 3 when the name at world manager `+0xF0` (the destination package,
  stored by `0xC6B0D1` just before the savers run) contains `.sims3` or ends in `.nhd`, or is missing or unreadable.
  A second guard writes version 3 when the routing graph has 16,384 chunks or fewer. Both are counted (`wide maps
  kept at v3`). Version 3 of a map past 65,536 tiles keeps only the low 16 index bits, exactly as vanilla does:
  readable, lossy.
- Decision options (Rodney): (a) keep v4 for world files only, as built: a CAW-made 8192 m world saved in
  edit-in-game stays wide, a vanilla game refuses that world file at the header check (it cannot load such a world
  anyway); (b) never write v4 from the game, only from the Atlas generator / CAW mirror: the saver hooks go away and
  an edit-in-game save of a wide world truncates its paint indices; (c) write v4 into a sidecar next to the world
  file and v3 into the world file: vanilla-readable everywhere, needs a reader for the sidecar (more work, docs/008
  B7 territory). Recommendation: (a); the no-mod-data-in-saves rule is about player saves, which never get v4.

## 4. Conflicts

Checked: `node tools/hook-sites.ts --check` in the mod (exit 0; 2,519 addresses in the mod's native source), mod
docs/68 (2,865 addresses: the mod, S3SS, S3PP, others) and the two Apex site lists (750 addresses), each against
our 15 ranges with 32 bytes of margin on both sides.

| Site | Other owner | Result |
|---|---|---|
| R7 `0x82A1D4..0x82A1D9` | the mod, `[EaCrashFixes] PortalFlagRefs`: 11-byte jump at `0x82A1CF..0x82A1D9` | **overlap**. Atlas reads the mod's ini next to it; with `PortalFlagRefs=1` (the mod's current setting) it skips R7 with a log line, whichever module loads first. A jump already at `0x82A1CF` or other bytes at R7 also skip R7 only |
| all 14 other ranges | none within 32 bytes | no conflict with S3SS, S3PP, Apex or the mod |

- With `PortalFlagRefs=1` the mod's stub decodes the reference with the 14-bit mask itself. On an 8192 m world its
  blocked-flag restore then goes to the congruent chunk for a portal above chunk 16,383 (the mod range-checks the
  pair, so no stray write). The mod's stub needs the same rebuild: about 30 min, mod repo, not built here.
- The mod also detours the **entries** of two functions that hold our sites (`0x654CC0`, `0x65BC20`, 6 bytes at
  the entry, mod docs/68). Entries and our sites do not overlap. [inferred] those detours run the original body,
  so our stubs are reached; a mod path that replaces the body with its own code would decode 14 bits itself. No
  other 14-bit decode of this field exists in the mod's source [verified, grep].

## 5. Self-check

`rundll32 atlas.asi,AtlasSelfCheck8192` (32-bit rundll32); also run in the game process before any site is
written, and a failure installs nothing. 210 checks, 0 failed, on the built module 0.2.1 (p1 self-check of the same
binary: 29 of 29).

| Part | What runs |
|---|---|
| Rebuild formula (docs/010 J1) | every chunk of a 256 x 256 graph with the portal in the same chunk and each of its 8 neighbours (about 587,000 cases, one check); the last 14-bit chunk, the first one past it, the last chunk of 8192 m; a waypoint 31 rows away; a non-zero origin; an 8192 x 4096 m graph; 4096 m and 2048 m graphs return the vanilla bits |
| Fallbacks | position not set, portal left of and below the graph, rebuilt chunk negative, graph past 65,536 chunks, NaN |
| Paint math | index from four bytes, version byte test (only 4 in the second byte is wide), tag by tile count (65,536 stays version 3), saver split against reader join over the index range |
| Patch writer | on a buffer: match, write, pad, neighbours untouched, call target, no double install, a changed byte before the site refuses it, the header bound as a data write; a group of three sites whose third write fails is rolled back to the original bytes, and installs when no write fails |
| Routing stubs | all seven through a register harness with a stand-in routing world, world manager and site graph: result in the right register and width on an 8192 m graph, vanilla bits on a 4096 m graph, the site graph used over the routing world's (R2, R4-R7) and the routing world's at R1 / R3, a NULL site graph, every other register kept, **xmm0-7, three x87 values, the x87 status word, a game-like control word (24-bit precision) and MXCSR (round down) kept**, counters. Control: a call that clobbers `xmm2` and one x87 value is caught. Mutation: without the `fxrstor` 21 of these checks fail |
| Paint stubs | both reader stubs on a stand-in stack frame and stream: version 3, version 4, short read (lands on a stand-in for EA's read-fail exit at the site's stack depth); both tag stubs (pushed value, every register kept, stack balanced); the save guards (`.sims3` folder, `.nhd`, no name, a 4096 m graph, no routing world keep v3; a world file gets v4); the flag-byte wrapper (order of the bytes, wide only) |

Limit: the harness proves the stubs against the register and stack layout **as read in the disassembly**. A
misread layout passes the self-check and fails in the game; that is what job 1 of §6 is for.

## 6. Queue (mod repo, not run)

`tools/harness/queues/atlas-8192-patches-1126.json` on the mod branch `feature/atlas-8192-patches-1126` (based on
master). **Depends on `feature/atlas-p0-load-1126`** (the queue key `extraAsi`, the repro `atlas-p0-load-2048`):
merge that first. Dry-run passed on a throwaway merge of the two branches. The module is pinned by sha256
(`game-copy/atlas-w8192/atlas.asi`): 0.2.1, build of 19:23 PHT, sha256 `b23b108c...` (§10); 0.2.0 was `4a471120...`.

| Job | World | Proves | About |
|---|---|---|---|
| `atlas-8192-install-2048` | thin 2048 m (loads, docs/014) | self-check in the game process, 6 + 7 sites installed with read-back, R7 skipped with its reason, physics root 8192, the game alive for 2 min with every hook in place and vanilla results | 8 min |
| `atlas-8192-load-thinu-8192` | thin 8192 m with the uniform id grid (docs/017 §2.5) | load with all three switches; counters line with a 256 x 256 graph, rebuilt above 0, fallback 0 (docs/010 I-010-2 on real portals) | 15 min |
| `atlas-8192-load-thinu-8192-r7` | same | the same with the mod's `PortalFlagRefs=0`: 7 of 7 routing sites, Atlas owns R7 | 15 min |
| `atlas-8192-load-strip-8192` (added with §9, dry-run only) | strip world `AtlasStrip_8192.world` (§9.3) | with `PortalFlagRefs=0`: the version-4 paint map goes through the reader stub (wide tiles read above 0, largest index 262,143, no read fail); a routing result above chunk 16,383 with fallback 0, if a portal reader runs without a Sim (else not reached, §9.4) | 15 min |

- Job 1 can run as soon as the P0 branch is merged. Jobs 2 and 3 wait for an 8192 m world that loads at all
  (docs/014: the thin 8192 m world without the uniform grid crashed in the blend-layer pass).
- Forbidden in every job (`extraAsi.logForbid`, added to `queue.ts` on the P0 branch): `^w8192 routing: fallback`,
  `FAILED`, `\(PARTIAL\)`, `self-check: FAIL`, `READ-BACK DIFFERS`, `^w8192: SKIP`, each with regex cases. Every job
  also keeps the mod's `^OK   ea fix: PortalFlagRefs ` rule. Module 0.2.1 pinned by sha256 `b23b108c...` (§10).

## 7. Gaps and next steps

| # | Gap | Effect | Next | Effort |
|---|---|---|---|---|
| 1 | No game run | hooks unproven in the process | queue job 1 | 1 job, 8 min |
| 2 | ~~No world has a waypoint above chunk 16,383~~ **World built (§9.3), not loaded.** It has no road and no Sim, and its lots are in the origin 4096 m only | whether a portal reader runs at all in job 4 is open; no route across x = 4096 or z = 4096 | job 4; then a household in the lot at (500, 3500) and a route to (4000, 4000) (docs/010 J3); a world with a road and a lot in each 4096 m quarter needs CAW (§9.4) | 1 job, 15 min; J3 repro 30-45 min + 1-2 jobs |
| 3 | ~~Nothing writes a version-4 paint map~~ **The generator writes it (§9.1), checked offline against the reader math.** Not read by the game yet | a wrong reader stub shows as a failed load of job 4 | job 4 (every tile of the map is a wide read); then a paint query at four points | 1 job |
| 4 | Saver hooks unexercised; save path traced (§3.3: edit-in-game world save only) | a wrong saver hook would write a bad world file | a save / reload job on a wide map in CAW's edit-in-game mode | 1 job |
| 5 | Mod's R7 stub keeps 14 bits | wrong waypoint gets its blocked flag back, above chunk 16,383, with `PortalFlagRefs=1` | same rebuild in the mod's stub | 30 min, mod repo |
| 6 | CAW side (paint writer / reader, physics root `0x10ABF334`, size list) | CAW cannot write version 4 or pick past 4096 m | CAW proxy, docs/008 B7 | 3-5 h |
| 7 | Second reader's resource not identified (§3.2) | none for the patch; needed to say which data uses it | static, with gap 4 | with gap 4 |
| 8 | EA 1.69 | module stands down | signature scan per site before an EA build | not planned |
| 9 | One module carries both lanes | none: built from commit `6d7e0c8` (paged-lot probe) plus this lane, both self-checks pass in the one binary (p1 29 of 29, w8192 163 of 163 (corrected 2026-11-26: 210 of 210 on module 0.2.1, §0 and §5)); staged apart from the P1 pin, in `game-copy/atlas-w8192/` | re-pin when either lane changes the source | 5 min |
| 10 | ~~EA's version 11 paint header is not decoded~~ **Decoded (2026-11-26): version 11 is version 12 without the name list between the layers and the cell count; `parseWtxt` reads both [verified: Sunset Valley, 64 cells, parses to the last byte; `--grow-paint` and `--thin --uniform-grid` build from it, `check` rules OK]** | none | none | done |
| 11 | ~~`mergeBlend` refuses a joined map above 65,536 tiles~~ **Lifted (2026-11-26): `writeBlend` picks version 4 above that size; self-check joins four 2064 m maps (66,564 tiles) and reads the version-4 map back** | none | none | done |
| 12 | The strip world's version-4 map needs `PaintIndex=1` | a game without the switch refuses the map at the header check [verified 010]; what the world then looks like is docs/010 I-010-4 | none; the job sets the switch | - |

docs/008 items with no build: B4 (road list counts: world file check, built in the stitcher, docs/018), B5 (ini
line `SceneQuadTree=8192,512,8`, set by the queue), B6 (memory, docs/012), B7 (CAW).

## 8. Claims

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-026-1 | All 14 site byte patterns (with the bytes before each site) equal the Steam 1.67 exe file; none equals retail 1.67 | script compare of the source table with both files | verified |
| V-026-2 | The flags set by the seven replaced routing masks are not read before they are set again | disassembly after each site | verified |
| V-026-3 | The paint tile index is joined from two bytes at `0xC23BD4` and at `0xC23F4A`; no branch enters either range; `ecx` and `edx` are dead after both | both functions read | verified |
| V-026-4 | The second paint reader branches on the version (below 2, below 3) and treats 4 as 3 | `0xC23CFE`, `0xC23D4C` | verified |
| V-026-5 | The file tag stays in its stack slot for the whole of both readers | stack references with push depth | verified |
| V-026-6 | `0x5FE380` is thiscall with one argument (`ret 4`); `0x4DDA90` is cdecl (stream, value) | both bodies | verified |
| V-026-7 | The header check has exactly two callers, the per-layer writer exactly two | call scan of `.text` | verified |
| V-026-8 | Only R7 lies within 32 bytes of a site of the mod, S3SS, S3PP or Apex | §4 scan | verified |
| I-026-1 | The routing world global and the world manager origin are the ones the seven readers work on | mod docs/91, docs/99; not traced per reader | inferred, check: job 2 (fallback 0, rebuilt above 0) |
| I-026-2 | The saver's third byte is the flag byte the reader takes as its third read | same order, same count; block loader not read | inferred, check: gap 4 |
| I-026-3 | Both savers work on the map class whose tile count is at `+0x18` | saver 1 reads other fields of that layout; saver 2 by symmetry; checked in the rule review 2026-11-26 | verified (rule review) |
| I-026-4 | The mod's entry detours on `0x654CC0` and `0x65BC20` run the original body | mod docs/68 row; checked in the rule review 2026-11-26 | verified (rule review) |
| I-026-5 | A thread-local variable works in a module the ASI loader loads late | Windows Vista and later | inferred, check: job 1 loads the module |
| V-026-9 | The paint savers run only under `LoadSaveManager_SaveWorld` (edit-in-game world file), not under the `.sims3` save | §3.3 call chain, one caller per step, no pointer | verified |
| V-026-10 | `xmm0` is live across R2; the function of R4-R6 uses x87 and SSE | `0x654E32` / `0x654F98`; `0x65C75E`, `0x65C325` | verified |
| V-026-11 | Site graphs: R2 / R5 `edx`, R4 `edi - 0x14`, R6 `[[esp+0x28]+0x10]`, R7 `esi + 0x54`; width at `+0`, table at `+8` | §2.1 | verified (height at `+4` inferred) |
| V-026-12 | Read-fail exits `0xC23C75` / `0xC23FD1` are reached by the `je` right before each reader site, at the same stack depth | both functions | verified |

## 9. Generator: paint version 4, cell records, strip world (2026-11-26, later pass)

Tools only, **no game run and no CAW run**. Sources: `tools/world-stitch.ts` (paint and header code),
`tools/world-empty.ts` (switches and rules).

### 9.1 What was built

| Part | Where | What |
|---|---|---|
| Version-4 writer and reader | `writeBlend`, `parseBlend` | tag `0xA5FF0400` and two more index bytes after the flag byte when the map has more than 65,536 tiles; else version 3 as before. `paintIdx`, `tagWide`, `saveTagFor` are the three functions of `world8192.cpp`, ported line for line |
| Grown paint map | `growBlend` | template tiles keep their place in the origin corner (tile rows re-numbered to the new row length); the new cells' layer gets one whole-tile value on every other tile, as CAW paints its base layer. The mask `0x05DA8AF6` is re-numbered only |
| Cell records (docs/017 §2.4) | `growWtxt`, `checkWtxt` | one 33-byte record per 256 m cell that has none, with the layer most one-layer cells of the template use; rule: one record per cell, each cell once. Built here, not in the mod's `world-gen.ts`, because that tool stops at 4096 m |
| Switches | `world-empty.ts build` | `--grow-paint` = the two rows above; `--strip` = `--thin --uniform-grid --grow-paint` plus the strip rules. Without either switch the output is unchanged |
| Rules | `world-empty.ts check --strip` | a waypoint and a lot above chunk 16,383, none in chunk 65,535, complete cell records, paint map at the world size with the right version and a tile in every quarter |

Limits: paint headers of version 11 and 12 (gaps 10, 11 closed 2026-11-26); version 3 / version 12 output is unchanged (same sha256 as before for `AtlasCawFlat_4096.world`, `--thin --uniform-grid`).

### 9.2 Self-checks

| Check | Result |
|---|---|
| `node tools/world-stitch.ts --self-check` | OK. New: the index, tag and tile-count vectors of the module's own self-check (§5 "Paint math"); a version-4 map compared byte by byte with §3.1 (high, low, flag, bits 16-23, bits 24-31, value); the same map walked by a port of the game's loop with the stub (three vanilla bytes, two more when the tag is wide) and by `parseBlend`, both equal to what was written; a 4096 m map stays version 3; a wide map under the version-3 tag is refused; cell records grown and re-parsed |
| `node tools/world-empty.ts --self-check` | OK. New: without `--grow-paint` the paint map is the template's, byte for byte; with it the header has a record for every cell, tiles are re-numbered, the layer is filled, the mask is not; strip rules fail on a small world; a template without a version 12 header is refused |
| Old tool against new tool, same template and switches (`AtlasCawFlat_4096.world`, 4096 m, `--thin --uniform-grid`) | same sha256 |
| Version 3 re-write of real maps (Sunset Valley paint map and mask, CAW flat paint map) | byte-identical, 3 of 3 |
| `AtlasStrip_8192.world`, paint map walked with the port | tag `0xA5FF0400`, 1,572,940 bytes, the walk ends on the last byte; 262,144 tiles, 196,608 above index 65,535, largest 262,143, 65,536 per quarter; all 65,536 template tiles found at their new index |
| Same file, header and rules | 1,024 cell records for 1,024 cells; `check --size 8192 --strip`: rules OK; `check --thin` fails as it must (waypoints in chunk 32,639) |

### 9.3 The strip world

`game-copy/worlds/p0/AtlasStrip_8192.world` in the mod checkout (outside git), 161,800,602 bytes, sha256
`ca2fe15a...c03cdc74`. Built in 3 s:

`node tools/world-empty.ts build <p0>/AtlasCawFlat_4096.world <p0>/AtlasStrip_8192.world --size 8192 --strip`

- Template: the CAW-made flat 4096 m world (docs/009, docs/017): 4 empty lots, 6,998 waypoints, version 12 header.
- 256 x 256 chunk graph. 3,973 of the 6,998 waypoints are above chunk 16,383; top chunk 32,639.

| Lot | Chunk | Stored 14 bits | Waypoints within 100 m | Rebuilt exactly |
|---|---|---|---|---|
| 30 x 40 at (500, 500) | 3,855 | same | 270 | 270 |
| 30 x 40 at (3500, 500) | 3,949 | same | 287 | 287 |
| 30 x 40 at (500, 3500) | 27,919 | 11,535 | 289 | 289 |
| 64 x 64 at (4000, 4000) | 32,125 | 15,741 | 345 | 345 |

"Rebuilt exactly" = the formula of §2.1 with the lot's position as the portal position gives the waypoint's own
chunk from its low 14 bits.

### 9.4 What the strip world is not

- **No road.** The template has none (road resource of 16 bytes), the generator cannot lay one, and the CAW
  harness has no road step. Routing between the lots is over open terrain.
- **No Sim, empty lots.** Whether a portal reader runs at load without a Sim is not known (I-026-7). A counters
  line with "rebuilt 0" in job 4 is "not reached"; the routing proof then needs a household and a route.
- **Lots only in the origin 4096 m.** The generator keeps the template in the origin corner; it does not move
  lots. A lot in each quarter (docs/008 P3) needs a CAW-made 8192 m world (docs/017 §4.3) or four moved quarters.

### 9.5 The pond test world (2026-11-27, docs/030 G-625 / G-626, docs/059 D-039)

`tools/world-ponds.ts` (self-check 23/23, synthetic worlds) writes `AtlasPond_8192.world`: the strip world of §9.3
plus four copies of one EA pond (Bridgeport pond 3, 80 x 80 m rect, 192 vertices, 56 nodes), a coast basin and a
lower sea. Staged at `game-copy/worlds/p0/AtlasPond_8192.world` in the mod checkout (outside git), 162,147,066 bytes,
sha256 `a169797b50f32086c890eb9f3ecf3190d686ebb2492c32de6ed0543523896731`. Built in 3 s:

`node tools/world-ponds.ts build <p0>/AtlasStrip_8192.world <worlds>/Bridgeport.world <p0>/AtlasPond_8192.world`

| Pond (instance) | Rect x0, z0, x1, z1 (m) | Water x / z (m) | Case |
|---|---|---|---|
| 0 corner | 2096, 2112, 2176, 2192 | 2116..2156 / 2122..2172 | fully past 2048 m on both axes; in the window after slides (-256, 0) and (0, -256) |
| 1 seam | 2008, 1100, 2088, 1180 | 2028..2068 / 1110..1160 | water across x = 2048 m: 256 m sea tile seam, 2048 m region seam, window edge at load |
| 2 edge | 2243, 600, 2323, 680 | 2263..2303 / 610..660 | water ends 1 m before the tile edge x = 2304 m; the rect crosses it (edge ponds allowed, Rodney 2026-11-27) |
| 3 far | 6000, 6000, 6080, 6080 | 6020..6060 / 6010..6060 | stays outside every window of the queue; inside the short range for a whole load |

- Water height 14.378 m for all four (source 40.14 m minus 25.76 m); the terrain under each rect is the source terrain
  minus the same 25.76 m (rim 42.01 m to the flat 16.25 m), with a 16 m ramp to the flat height around the rect.
  Lowest pond terrain 9.84 m.
- Sea level 10 -> 5 m, so no pond terrain is under the sea. Coast basin x 2112..2560, z 1408..1920: floor 2 m, 32 m
  ramp, so sea tiles past 2048 m have vertices (the window after slide (-256, 0) holds x 2112..2304 of it).
- Layer 0x90624C1B pond count (u32 at +18) = 4.
- Checks on the written file: `world-ponds.ts check` (with `--source` the records are byte-equal to the source pond
  moved, the terrain under each rect within 2 height steps of the moved source) OK; `world-empty.ts check --size 8192
  --strip` rules OK (lots and waypoints of §9.3 untouched; no pond warning, the sea warning of G-681 as for every
  8192 m world); the same check on `AtlasStrip_8192.world` fails as it must (0 ponds, sea 10 m, no basin).
- Not decoded: the vertex field `a` and the three bytes after it are copied as they are (they move with a vertical
  shift of water and terrain together [inferred: shading data, I-026-9]). The CAW template's waypoints under the
  ponds and the basin stay (routing over water there is EA's business).
- The window set `AtlasPondSet` is staged offline: `world-stitch.ts split <world> --set AtlasPondSet --root <stage> --sea 5
  --staging` (new flag: a root of the same layout that the game never reads, refused when it is the game's user folder,
  or under it or under any `Electronic Arts\The Sims 3` folder (real paths, junctions followed), and no `--game-worlds`; so it runs while a game job runs)
  plus `strip-pack.ts pack`. Stage in the mod checkout:
  `game-copy/worlds/p0/sets/AtlasPondSet` (16 regions, 24 seams, 4 lots; every region carries the 4 pond records and the
  layer count; strip pack 2,880 resources, sha256 `cb55d207212f8531...`; `world-stitch.ts check`: 16 ok). The s3 queue
  `atlas-pond-world-1127` (branch `bugfix/atlas-pond-world-queue-1127`, job key `atlasSet`, dry run only) stages it when
  missing and installs it with the game closed, so no manual step.

## 10. Rule-review fixes, 0.2.1-w8192 (2026-11-26)

| Finding | Fix |
|---|---|
| MAJOR routing stubs saved only integer registers; `xmm0` live across R2, `RouteFull` clobbers `xmm0-2` on large graphs | `RouteSafe`: `fxsave` / `fninit` / default MXCSR / `fxrstor` around the C code, slot on the thread's stack; xmm and x87 checks in the harness (§5) |
| MAJOR the queue's counters rule passed on an early `fallback 0` line | `queue.ts` `extraAsi.logForbid` (P0 branch, with self-check); every W8192 job forbids fallback, `FAILED`, `(PARTIAL)`, `self-check: FAIL`, `READ-BACK DIFFERS`, `w8192: SKIP` |
| MAJOR v4 in saves | traced, §3.3: world file only; guard keeps v3 for a player save |
| minor | second save guard (routing graph of 16,384 chunks or fewer keeps v3); rollback of written sites on the first failed write; short read takes EA's read-fail exit; width / height from the site's own graph (R2, R4-R6, and R7); `PortalFlagRefs` rule in every job; I-026-3 / I-026-4 verified |

Built 2026-11-26 19:23 PHT from this commit's sources, 212,992 bytes, sha256
`b23b108c571235f4edcd508df3c43524c863a28ea2c39232571e5ddb3241b650`, staged at the mod's
`game-copy/atlas-w8192/atlas.asi`. Not run in the game.
| V-026-13 | The generator's version-4 map has the byte order of §3.1 and reads back tile for tile through a port of the reader math; a map of 65,536 tiles or fewer is written as version 3, byte for byte as before | §9.2 | verified (offline) |
| V-026-14 | In `AtlasStrip_8192.world` two lots and 3,973 waypoints are above chunk 16,383, and the rebuild formula gives the true chunk for every waypoint within 100 m of each lot | §9.3 | verified (offline, file) |
| I-026-6 | The game accepts the grown paint data: 768 added cell records with one layer and no block, and the base layer painted on every new tile | the shape CAW writes for a flat cell (docs/017 §2.3) | inferred, check: job 4 |
| I-026-7 | A portal reader (R1-R7) runs in a world with lots but no Sim | not traced | inferred, check: job 4 counters |
| V-026-15 | Pond record 0x707CA200 layout: u16 version, f32 water, s32 rect, (v >= 5) f32 seed; u32 geometry version; vertices (s16 x, z, a, w, 3 bytes; position = x / w); nodes (f32 rect, 3 bytes, u32, 4 u32); lookup rows (u32 n + n u32). All 7 EA ponds (Bridgeport 6, Isla Paradiso 1) parse to their last byte and write back byte-equal | loader 0xB63340 and readers 0xB62650 / 0xB62000 / 0xB5DA80 / 0x7D9760 (Ghidra, Steam 1.67), §9.5 | verified (static + file) |
| V-026-16 | `AtlasPond_8192.world` holds 4 pond records at the §9.5 rects with water 14.378 m, layer pond count 4, sea level 5 m and a coast basin below it | `world-ponds.ts check`, §9.5 | verified (offline, file) |
| I-026-8 | The layer 0x90624C1B u32 at +18 is the pond count the load loop 0xC6AEB0 runs to | Isla Paradiso 1, Sunset Valley 0, Bridgeport 6 (3 of 3); the loop's count comes from its caller, not traced | inferred-strong, check: the pond world loads 4 ponds |
| I-026-9 | Pond vertex field `a` and its 3 bytes stay valid when water and terrain move by the same height | not decoded | inferred, check: surface drawn as in Bridgeport; EA's rebuild (G-625) gives the same look |
