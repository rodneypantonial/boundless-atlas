# 010. Routing past 4096 m: the portal reference field, and the paint header check (2026-11-26)

Static pass that docs/008 asked for (B3, 2 h) plus its B2 question. No game run, no code. Read with capstone on
our Steam 1.67 `TS3W.exe` copy (image base `0x400000`, linear sweep of `.text`, then pattern scans over the
listing). EA 1.69 not checked. No decompiled code or EA bytes are quoted. sims3-modernization docs are cited as
"mod docs/NN".

Tags: **[verified]** = read in the disassembly in this pass; **[verified NN]** = verified in that doc, not
re-read; **[inferred]**.

## 0. Verdict

- **B3: option (a), in a smaller form than docs/008 planned: seven reader hooks, nothing else.** The writers stay
  as they are, the flag byte does not move, nothing new is stored, no file or save format changes. Each reader
  rebuilds the full chunk number from the 14 stored bits and the world position the same record already holds.
- Option (a) as docs/008 wrote it (move the flag byte, widen at every site) is **rejected**: about 30 sites, over
  the stop criterion of ~15, and the field is saved to a stream.
- Option (b), 64 m chunks, is **rejected**: 45 constant references (not 31), a shared constant, a second constant
  with 58 more references, and it breaks two format limits.
- Option (c), one graph per region, stays the answer **above 8192 m** only. It is not needed for 8192 m.
- **B2: vanilla refuses an unknown version cleanly, but only when the version is in the second byte of the tag.**
  The saver mirrors the reader; the index bytes are written by `0xC22770`, not by `0xC22A70`.

## 1. What the field is (corrects docs/008 §0)

- The 32-bit field at `+0x4C` is not in the planner's search node. It is in the **lot portal record** (class
  vtable `0xFED048`, 0x80 bytes, constructors `0x64EEF0` and `0x64EF70`) [verified; layout verified mod docs/92
  §2.1]. It links a lot-edge portal to its world waypoint.
- Layout [verified]: bits 0-13 chunk, bits 14-23 waypoint, bits 24-27 a 4-bit edge code, bit 28 and bit 30 two
  flags, bit 29 "blocked", bit 31 not touched by any site found. Both constructors write 0.
- The same record holds the portal's **world position** at `+0x50` (x) and `+0x54` (z): the lot-local point
  `+0x14 / +0x18`, moved 0.3 m by the edge code, turned into world space. Written at `0x621565`, `0x63A721`,
  `0x832ED2`; read as world x / z by the exit gather at `0x655194` [verified].
- The writer in `0x621110` takes a waypoint only when it lies within 0.2 m of the portal point on each axis
  (constant `0xFAA20C`) [verified constant and compare; "per axis" inferred].
- Everything downstream of the readers is 16-bit chunk + 16-bit waypoint [verified here at all seven readers;
  verified mod docs/99 for the planner], so 65,536 chunks = 8192 m is the next limit, as docs/008 says.

### 1.1 Every site that packs or unpacks the field

docs/008 listed 7. There are 10 [verified, scan for the 14-bit mask, the shift by 14 and the 10-bit mask moved
up by 14 over all of `.text`; the three other hits of the mask, `0x431DC5`, `0x47A417`, `0x8CE2E5`, are not
routing code].

| # | Site | Function | Kind | Portal pointer at the mask instruction |
|---|---|---|---|---|
| W1 | `0x6213E9..0x621422` | `0x621110` | writer (masks chunk to 14 bits) | - |
| W2 | `0x82CE61..0x82CE7D` | `0x82CC30` | writer, **new** | - |
| W3 | `0x832DE0..0x832E00` | `0x832890` | writer, **new** | - |
| R1 | `0x63DC60` (5 bytes) | `0x63DBC0` | reader, 16-bit | list slot: pointer at `ebx`, index `ebp` |
| R2 | `0x654E83` (6 bytes) | `0x654CC0` | reader, 32-bit | `edi` |
| R3 | `0x655514` (5 bytes) | `0x6552D0` | reader, 16-bit | `ebx` |
| R4 | `0x65C47C` (5 bytes) | `0x65BC20` | reader, 16-bit | pointer at `esi` |
| R5 | `0x65C786` (5 bytes) | `0x65BC20` | reader, 16-bit | pointer at `edi` |
| R6 | `0x65CA9B` (5 bytes) | `0x65BC20` | reader, 16-bit | `eax` |
| R7 | `0x82A1D4` (6 bytes) | `0x82A190` | reader, 32-bit, **new** | pointer at `edi` |

All three writers mask the chunk to 14 bits before the merge, so a chunk above 16,383 is cut cleanly and never
runs into the waypoint bits [verified]. No site compares or hashes the packed value; the hash keys the same
functions build (`0x82CE3E`, `0x832BDA`) use the 16-bit form `chunk << 16 | waypoint` [verified].

### 1.2 Users of the flag byte (why moving it is too large)

[verified, scan for loads of `+0x4C` followed by a high-bit mask or shift, and for byte access at `+0x4F`, in
`0x5F0000..0x6A0000` and `0x7F0000..0x840000`]

| Function | Sites | Bits |
|---|---|---|
| `0x621110` | `0x621434`, `0x621460`, `0x6214D1`, `0x6214DB`, `0x6214FA`, `0x621501` | 24-27, 28, 29, 30 |
| `0x625650` | `0x6256A4` | 24-27 |
| `0x63A1C0` | `0x63A287`, `0x63A63E`, `0x63A6AB`, `0x63A6BE`, `0x63A866`, `0x63A89D`, `0x63A90A` | 24-27, 28, 29, 30 |
| `0x654CC0` | `0x654E67`, `0x65513D`, `0x65515C` | 29, 28, 30 |
| `0x82B590` | `0x82B7CA` | 29 |
| `0x832890` | `0x832E31`, `0x832E48`, `0x832E53`, `0x832E65`, `0x832E75` | 24-27, 28, 30, 29 |

23 flag sites + 10 pack sites = 33. Seven of the eight flag bits are in use, so the chunk cannot grow in place
either (15 bits would give 8192 x 4096 m only).

### 1.3 The field is saved

The portal record has a stream writer (the field is read for it at `0x64EC52`, position at `0x64EC6B` /
`0x64EC8A`, flag word `+0x58` at `0x64EC12`) and a stream reader `0x64F590` (called from `0x62C920`; reads the
field at `0x64FA41` and the position after it when the record version is 4 or more, else writes 0)
[verified]. Which resource holds that stream is [inferred: the lot's routing data, world file and save]. So any
design that changes the field's layout or keeps extra bits in the record changes a saved format. The chosen
design changes neither.

## 2. Option by option

### 2.1 (a) Widen: chosen, as "rebuild on read"

For a portal, the linked waypoint is next to the portal's own world position (§1). The stored 14 bits are the
true chunk modulo 16,384, and 16,384 chunks is 64 rows of a 256-wide grid, i.e. 2048 m. So the true chunk is the
one value that matches the stored bits and lies within 8,191 chunks of the portal's own chunk:

```
p    = floor((z - originZ) / 32) * w + floor((x - originX) / 32)      // portal's own chunk
full = p + (((stored - p + 8192) & 16383) - 8192)
```

- Exact whenever the waypoint is less than 31 rows (about 1000 m) from the portal [by construction]. The writer
  W1 allows 0.2 m; W2 and W3 take the waypoint from the lot's edge list (`0x651DA0`) [verified call; distance
  inferred].
- `full` outside `0 .. w*h-1`, or a portal position of (0, 0) with a non-zero reference: keep the vanilla value
  and count it.
- Worlds with `w*h <= 16384` (all EA worlds, everything up to 4096 m): the patch is not installed at all.

Compared with storing two more bits (in the unused bits 3-15 of the flag word `+0x58` [verified: only bits 0-2
are written, at `0x637B83..0x637B9E`, `0x64F077`, `0x64F9D1`, `0x64F9EE`]): storing needs the 3 writers, the 7
readers and puts mod data in a saved field (§1.3). Kept as the fallback if test job J2 fails.

### 2.2 (b) 64 m chunks: no

- Constant references [verified]: 32.0 at `0x1020C78` is referenced 25 times in `0x620000..0x680000` (docs/008
  count) **plus 2** in the world-side builder (`0x8101DB`, `0x8139F7`); 1 / 32 at `0xFA1BA4` 6 times there
  **plus 12** in `0x80FBA0..0x832B01`. Total 45 in 26 functions.
- Both constants are shared: 8 and 3 more references outside routing. A data write is out; all 45 operands
  would have to be re-pointed.
- All 25 references in the planner sit next to the 0.125 m step constant `0xFE8278` (117 references, 58
  in routing): the waypoint's place in its chunk is one byte per axis in 0.125 m steps = 32 m at most
  [verified mod docs/99]. 64 m chunks need a 0.25 m step: 58 more operand sites and half the position
  precision.
- A chunk of four times the area passes the 10-bit waypoint index: EA worlds reach 382 waypoints in one 32 m
  chunk [verified mod docs/99], so 1,024 per 64 m chunk is too few in a town.
- Chunk math done with shifts or integer 32 was not searched; the count above is a lower bound.

### 2.3 (c) One graph per 4096 m region: not for 8192 m

- There is one graph object, embedded in the routing world (mod docs/91 row 1), and no region id anywhere: the
  planner's references are 16-bit chunk + 16-bit waypoint, the A\* closed set is one table per chunk built for
  that one graph (`0x673500`), the lot-edge hash keys are `chunk << 16 | waypoint` [verified mod docs/99].
- Regions would have to be selected in every function that takes the graph (at least the 26 of §2.2), and a path
  across a region edge needs a search above the A\*. That is a second planner, not a patch.
- It becomes necessary above 8192 m, where the 16-bit chunk forms end. It then belongs with region streaming
  (docs/008 P5) and with the mod's own world search (mod docs/676), not here.

## 3. Patch list for the winner (Atlas ASI, in memory only)

Switch `[Atlas] RoutePortalRef=0|1`, default 0. Installed only when the loaded graph has more than 16,384
chunks. Seven patches, each replaces **one whole instruction** (the 14-bit mask of the chunk) with a call to a
stub, padded with one no-op where the instruction is 6 bytes:

| Site | Bytes replaced | Stub result | Portal taken from |
|---|---|---|---|
| R1 `0x63DC60` | 5 | low 16 bits of `ecx` = full chunk | the list slot (`ebx` list, `ebp` index) |
| R2 `0x654E83` | 6 | `ecx` = full chunk | `edi` |
| R3 `0x655514` | 5 | low 16 bits of `ecx` | `ebx` |
| R4 `0x65C47C` | 5 | low 16 bits of `ecx` | the pointer at `esi` |
| R5 `0x65C786` | 5 | low 16 bits of `ecx` | the pointer at `edi` |
| R6 `0x65CA9B` | 5 | low 16 bits of `edx` | `eax` |
| R7 `0x82A1D4` | 6 | `edx` = full chunk | the pointer at `edi` |

- At every site the register that holds the portal is still live at the mask instruction, and the instruction
  after the mask does not use the flags it set [verified at all seven].
- The stub keeps every other register, reads the portal's `+0x4C`, `+0x50`, `+0x54`, the graph width and height
  and the world origin, and applies §2.1. It allocates nothing and takes no lock; it runs wherever the reader
  runs (the planner, under the routing lock the game already holds) [inferred for the lock].
- A call replaces an instruction start only, so a branch to that address still lands on a whole instruction. No
  branch into the middle is possible.
- Before each write the ASI compares the bytes it expects and skips the site with a log line on a mismatch.
- **R7 is already patched by sims3-modernization**: its `[EaCrashFixes] PortalFlagRefs` replaces 11 bytes at
  `0x82A1CF` with a jump to its own stub, which decodes the reference with the 14-bit mask itself (mod docs/68,
  mod docs/67 §30.5). When that jump is present Atlas must leave R7 alone, and the mod's stub needs the same
  rebuild. Until it has it, R7 on an 8192 m world restores blocked flags on the wrong waypoint for portals
  above chunk 16,383 (the mod's stub range-checks the pair, so no out-of-range write).
- Not patched: W1-W3 (their mask is what keeps the low 14 bits), the flag sites, the stream reader and writer.
- The world file rule of docs/008 ("no waypoints above chunk 16,383") goes away with this switch on. Still
  needed: no waypoint in chunk 65,535 (the `0xFFFF` marker, [inferred] docs/008 §0).
- CAW: an unpatched CAW that cuts the chunk to 14 bits the same way writes a file this design reads correctly
  [inferred, docs/008 I-008-5 still unread].

Effort: stub + seven patches + self-test about 1-2 h; the mod-side change to its R7 stub about 30 min.

## 4. Risks

| Risk | Effect | Answer |
|---|---|---|
| A portal whose position is not set when its reference is (W2 does not write the position) | reference above chunk 16,383 read as vanilla, i.e. wrong chunk | counted by the stub; J2 measures it on EA worlds first |
| Stale references (mod docs/67 §30.5) | same wrong waypoint class as vanilla, in the congruent chunk | none needed; the mod's range check stays |
| Non-square graph: loader and search disagree on row / column (mod docs/99) | wrong `p` | 8192 m test worlds are square; the stub uses row x width + column like the search (`0x654B26`) |
| World origin not (0, 0) | wrong `p` if the origin is ignored | the stub subtracts the origin; docs/008 world rule keeps it (0, 0) |
| An eleventh pack site outside the scanned patterns (e.g. a copy of the whole word into another record) | that path keeps 14 bits | J3 routes through every reader; the scan covered all of `.text` for the mask and the shift |
| Both mods patch R7 | byte mismatch, site skipped | stand-down rule above |
| EA 1.69 | addresses differ | not checked; signature scan per site before an EA build |

## 5. Test jobs

| Job | What | Pass |
|---|---|---|
| J1 (offline, minutes) | self-test of the rebuild formula in the ASI test build and in a tool check: every chunk of a 256 x 256 grid, portal in the same chunk and in each of the 8 neighbours, plus the fallback cases | all equal |
| J2 (1 game job, EA world, ~10 min) | diag switch only, no patch: after load, for every portal with flag bit 1 log the distance between its position and its waypoint (decoded from the graph), the count with position (0, 0), and the largest chunk difference | largest distance far under 1000 m, no unset positions with a reference. A fail sends the design to the stored-bits fallback (§2.1) |
| J3 (8192 m strip world of docs/008 P3, 3-4 jobs) | one lot in each quarter; a Sim routed out of and into a lot above chunk 16,383, across x = 4096 and across z = 4096; routing fail-fast on; stub counters for rebuilt and fallback | routes complete, fallback count 0 |
| J4 (same world, 1 job) | build-mode edit of a lot above chunk 16,383, leave build mode, route; save, reload, route | as J3 |
| J5 (1 job) | J3 with the mod's `PortalFlagRefs` on | R7 skipped with the log line, no crash, routes complete |

## 6. B2: the paint header check and the saver

- **Header check `0xC21A20`** [verified]: reads 4 bytes; fails on a short read. Accepts the tag in either byte
  order (it swaps when the low 16 bits are the magic). Then the tag must be at least magic + version 1.0 and,
  **with its lowest byte masked off**, at most magic + version 3. So the second-lowest byte is the version
  (1, 2 or 3 pass) and **the lowest byte is ignored**.
- **Refusal is clean at the reader** [verified]: the check is the first thing the loader `0xC238E0` does; on a
  fail it returns false before it allocates or changes anything (`0xC2390E` to `0xC239DC`). Its caller
  `0xC29DB0` releases the stream and returns false (`0xC29E5C..0xC29E6F`); the next caller up tests the result
  (`0xC2C6BB`). What the world then looks like (unpainted terrain or a failed load) is [inferred, not traced:
  four more callers of `0xC29DB0`]; one game job with a version-4 map settles it.
- **Consequence for the wide format:** the new version must be 4 or more in the version byte. A marker in the
  lowest byte would be **accepted** by vanilla and read as narrow data. No tag value other than the two savers'
  version 3 and the three compares in the check exists in the exe, so neither loader branches on the version
  [verified by constant scan; a branch on a shifted byte is not excluded].
- **Saver `0xC22A70`** [verified]: writes the version-3 tag, width, height, 16, 16, the layer count and a
  count patched in at the end; the same header order the reader takes. It calls the per-layer writer
  **`0xC22770`**, and that is where the tile index goes out: high byte (index shifted right by 8, written as one
  byte, `0xC2289C..0xC228A4`), then low byte (`0xC228BA..0xC228BC`). Same order as the reader's two bytes
  (`0xC23B79`, `0xC23B95`, joined at `0xC23BD4`). There is **no range check on the save side**: an index above
  65,535 loses its top bits silently.
- A second saver `0xC22C30` (caller `0xC2C812`) writes the same tag and calls the same `0xC22770`
  (`0xC22D27`). A second reader `0xC23CB0` (caller `0xC29D86`) calls the same header check; its body is unread. (corrected 2026-11-26: read in docs/026 §3.2: second reader site `0xC23F4A`, branches on the version)
- **Patch sites for docs/008 P2, corrected:** reader index `0xC23BD4` (as before) and the read of the two
  bytes before it; saver index in `0xC22770` at `0xC2289C..0xC228BC` (covers both savers); tag constants at
  `0xC22A9B` and `0xC22C54`; the header check's upper bound at `0xC21A85` must admit the new version when the
  switch is on; `0xC23CB0` to be read before the build.

## 7. Claims

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-010-1 | Field `+0x4C` belongs to the lot portal record, 0x80 bytes, zeroed by both constructors | `0x64EEF0`, `0x64EF70`, allocation `0x62CA2C` | verified |
| V-010-2 | Ten pack / unpack sites (3 writers, 7 readers); no compare or hash of the packed value | §1.1 scan | verified |
| V-010-3 | Bits 24-30 are in use at 23 sites in 6 functions | §1.2 scan | verified |
| V-010-4 | The record, with this field, its position and its flag word, goes through a stream writer and reader | `0x64EC12..0x64EC8A`, `0x64F590` | verified |
| V-010-5 | Writers cut the chunk to 14 bits before the merge | W1-W3 | verified |
| V-010-6 | Readers only pass 16-bit or 32-bit chunk values on | R1-R7 | verified |
| V-010-7 | 45 references to the chunk-size constants in 26 routing functions; both constants shared outside routing | §2.2 scan | verified |
| V-010-8 | Paint header accepts versions 1-3 in the second byte, ignores the lowest byte, fails without side effects | `0xC21A20`, `0xC2390E`, `0xC239DC` | verified |
| V-010-9 | The paint tile index is written by `0xC22770` as high byte then low byte, with no range check; both savers use it | `0xC2289C..0xC228BC`, `0xC22B9F`, `0xC22D27` | verified |
| I-010-1 | A portal's waypoint is always within 1000 m of the portal's stored position | W1 tolerance verified; W2, W3 by design | inferred, check: J2 |
| I-010-2 | A portal with a reference always has its position set | W2 writes no position | inferred, check: J2 |
| I-010-3 | The stream of V-010-4 is in the world file and in saves | not traced | inferred |
| I-010-4 | A version-4 paint map leaves a vanilla game with unpainted terrain, not a failed load | callers above `0xC29DB0` not traced | inferred, check: one game job |
| I-010-5 | No pack site exists outside the scanned patterns | pattern scan, not data-flow | inferred, check: J3 |
