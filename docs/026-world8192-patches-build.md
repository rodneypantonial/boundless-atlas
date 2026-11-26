# 026. 8192 m in-memory patches built into atlas.asi (2026-11-26)

Build + static, **no game run** (other jobs had the game). Builds docs/008 B1-B3 as designed in docs/010 and
docs/019 §2.2. Read with capstone on our Steam 1.67 `TS3W.exe` copy (link stamp `0x52DEC247`, image size
`0xE5A000`, base `0x400000`). EA 1.69 and the retail 1.67 exe are not mapped: the module stands down there. No
decompiled code or EA bytes are quoted. sims3-modernization is "the mod"; its docs are "mod docs/NN".

Tags: **[verified]** = read in the disassembly or compared with the exe file in this pass; **[verified NNN]** =
verified in that doc; **[inferred]**.

## 0. Result

- `atlas.asi` 0.2.0-w8192 has a new section `[World8192]` with three switches, each **off by default**:
  `Routing`, `PaintIndex`, `PhysicsRoot`. Source: `native/atlas/world8192.cpp` (new), `atlas.cpp` (physics switch,
  shared log).
- 14 code sites + 1 data address. All 14 sites compare equal to the exe file, with the bytes before each site
  [verified, §2]. On the retail 1.67 exe all 14 differ, so the byte check alone already refuses it.
- Self-check: 163 checks, 0 failed, run by `rundll32 atlas.asi,AtlasSelfCheck8192` (§5). It runs every stub, not
  only the math.
- Conflicts: one, routing site R7 against the mod's `[EaCrashFixes] PortalFlagRefs` (on in the mod's current
  ini). Atlas stands down at R7 when that switch is on (§4).
- Two corrections to earlier docs (§3.2): the paint index is built from two bytes at **two** places, not one, and
  the second reader does branch on the version.
- Not proven by anything here: that the game runs with the hooks in place. The first job of the queue (§6) is that
  proof and needs no large world.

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
  ..`. The first 8 routing fallbacks each get a line with the portal's reference and position.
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
- Stubs save and restore all registers and write the result into the saved copy of the result register, 16 bits
  wide at the 16-bit sites (the upper half keeps what it had, as with the vanilla mask).
- Inputs of the rebuild, read on every call: routing world = the pointer the game's own getter returns (`0x8292D0`
  jumps to `0x836200`, which loads the global `0x11D9128` [verified]); graph width and height = routing world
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
- A short read returns index `0xFFFFFFFF`; the reader's own range check then drops the tile, as it does for any
  index past the tile count.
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
written, and a failure installs nothing. 163 checks, 0 failed, on the built module.

| Part | What runs |
|---|---|
| Rebuild formula (docs/010 J1) | every chunk of a 256 x 256 graph with the portal in the same chunk and each of its 8 neighbours (about 587,000 cases, one check); the last 14-bit chunk, the first one past it, the last chunk of 8192 m; a waypoint 31 rows away; a non-zero origin; an 8192 x 4096 m graph; 4096 m and 2048 m graphs return the vanilla bits |
| Fallbacks | position not set, portal left of and below the graph, rebuilt chunk negative, graph past 65,536 chunks, NaN |
| Paint math | index from four bytes, version byte test (only 4 in the second byte is wide), tag by tile count (65,536 stays version 3), saver split against reader join over the index range |
| Patch writer | on a buffer: match, write, pad, neighbours untouched, call target, no double install, a changed byte before the site refuses it, the header bound as a data write |
| Routing stubs | all seven through a register harness with a stand-in routing world and world manager: result in the right register and width on an 8192 m graph, vanilla bits on a 4096 m graph, every other register kept, counters |
| Paint stubs | both reader stubs on a stand-in stack frame and stream: version 3, version 4, short read; both tag stubs (pushed value, every register kept, stack balanced); the flag-byte wrapper (order of the bytes, wide only) |

Limit: the harness proves the stubs against the register and stack layout **as read in the disassembly**. A
misread layout passes the self-check and fails in the game; that is what job 1 of §6 is for.

## 6. Queue (mod repo, not run)

`tools/harness/queues/atlas-8192-patches-1126.json` on the mod branch `feature/atlas-8192-patches-1126` (based on
master). **Depends on `feature/atlas-p0-load-1126`** (the queue key `extraAsi`, the repro `atlas-p0-load-2048`):
merge that first. Dry-run passed on a throwaway merge of the two branches. The module is pinned by sha256
(`game-copy/atlas-w8192/atlas.asi`, build of 18:55 PHT, sha256 `4a471120...`).

| Job | World | Proves | About |
|---|---|---|---|
| `atlas-8192-install-2048` | thin 2048 m (loads, docs/014) | self-check in the game process, 6 + 7 sites installed with read-back, R7 skipped with its reason, physics root 8192, the game alive for 2 min with every hook in place and vanilla results | 8 min |
| `atlas-8192-load-thinu-8192` | thin 8192 m with the uniform id grid (docs/017 §2.5) | load with all three switches; counters line with a 256 x 256 graph, rebuilt above 0, fallback 0 (docs/010 I-010-2 on real portals) | 15 min |
| `atlas-8192-load-thinu-8192-r7` | same | the same with the mod's `PortalFlagRefs=0`: 7 of 7 routing sites, Atlas owns R7 | 15 min |

- Job 1 can run as soon as the P0 branch is merged. Jobs 2 and 3 wait for an 8192 m world that loads at all
  (docs/014: the thin 8192 m world without the uniform grid crashed in the blend-layer pass).
- Read by hand: no `w8192 routing: fallback` line, no `FAILED`, no `PARTIAL` (the `extraAsi` rules can require
  lines, not forbid them).

## 7. Gaps and next steps

| # | Gap | Effect | Next | Effort |
|---|---|---|---|---|
| 1 | No game run | hooks unproven in the process | queue job 1 | 1 job, 8 min |
| 2 | No world has a waypoint above chunk 16,383 | the rebuilt value is never above 14 bits in jobs 2-3 | strip world of docs/008 P3 (a lot in each quarter), docs/010 J3 / J4 | world work + 3-4 jobs |
| 3 | Nothing writes a version-4 paint map | the wide read path is not exercised | `tools/world-empty.ts` / the stitcher write version 4 per §3.1 with one marked tile per quadrant; then a paint query at four points | 1-2 h + 1 job |
| 4 | Saver hooks unexercised; when the game saves a paint map is not traced (callers `0xC2C7B2`, `0xC2C812`) | a wrong saver hook would write a bad map | static read of the two callers (30 min), then a save / reload job on a wide map | 30 min + 1 job |
| 5 | Mod's R7 stub keeps 14 bits | wrong waypoint gets its blocked flag back, above chunk 16,383, with `PortalFlagRefs=1` | same rebuild in the mod's stub | 30 min, mod repo |
| 6 | CAW side (paint writer / reader, physics root `0x10ABF334`, size list) | CAW cannot write version 4 or pick past 4096 m | CAW proxy, docs/008 B7 | 3-5 h |
| 7 | Second reader's resource not identified (§3.2) | none for the patch; needed to say which data uses it | static, with gap 4 | with gap 4 |
| 8 | EA 1.69 | module stands down | signature scan per site before an EA build | not planned |
| 9 | One module carries both lanes | none: built from commit `6d7e0c8` (paged-lot probe) plus this lane, both self-checks pass in the one binary (p1 29 of 29, w8192 163 of 163); staged apart from the P1 pin, in `game-copy/atlas-w8192/` | re-pin when either lane changes the source | 5 min |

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
| I-026-3 | Both savers work on the map class whose tile count is at `+0x18` | saver 1 reads other fields of that layout; saver 2 by symmetry | inferred, check: gap 4 |
| I-026-4 | The mod's entry detours on `0x654CC0` and `0x65BC20` run the original body | mod docs/68 row only | inferred, check: job 2 counters with the mod on |
| I-026-5 | A thread-local variable works in a module the ASI loader loads late | Windows Vista and later | inferred, check: job 1 loads the module |
