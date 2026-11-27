# 047. Create a World at 8192 m: the creator path, CAW limits, regions workflow, hard stops (2026-11-26)

Question (coordinator, 2026-11-26): the 8192 m world rules are built, but how a creator actually builds, edits,
saves and exports an 8192 m world, or a set of regions, in Create a World (CAW) was never designed in depth
(~60% confidence before this pass). Four parts: CAW's own limits and allocations at 8192 m; which of our in-game
fixes CAW would need and whether they hook CAW the same way; the region workflow (one region at a time, neighbours
as stand-ins, export, stitch and build); hard stops and packages.

Static only. No CAW run and no game run (a game chain ran until about 07:45 PHT; the CAW runner refuses to start
beside TS3W, docs/009 §10). No Ghidra run. Sources: capstone (the small `pe.py` helper of the s3 CAW copy plus two
scratch scripts, not committed) on the CAW copy in sims3-modernization `game-copy/caw/` (`Sims3Common.dll`, image
base `0x10000000`, same files as Atlas `caw-copy/`, docs/032 §3) and on Steam 1.67 `game-copy/bin/TS3W.exe` for
the twin sites; the local CAW managed decompile in the same folder (read only, nothing quoted); Atlas docs 002,
004, 005, 008, 009, 010, 017, 019, 022 (§3.4, §4.1, §5, §9), 025, 026 (§9.3), 030, 032, 037 and 044 (branches
`research/hard-stops-engine-1126`, `feature/terrain-tile-pager-1126`), 041 (branch
`design/far-terrain-standins-1126`); tools `world-regions.ts`, `world-stitch.ts`, `world-empty.ts`,
`native/caw-b7/cawb7.cpp`.

Tags: **[verified]** = read in the disassembly or the decompile in this pass; **[verified NNN]** = verified in that
doc, not re-read; **[community]**; **[inferred]**; **[open]** = not settled, test named.

## 0. Verdict

**The creator path for 8192 m is regions, not one 8192 m CAW session.** A creator edits one 2048 m region file at a
time in stock CAW (every EA cap holds with room, docs/022 §0), with neighbours shown as baked stand-ins, and our
tools check, repair, route, pack and stitch the set. A 4096 m "seam window" (one region plus 1024 m of each
neighbour) covers seam work and still sits inside every CAW cap. A whole 8192 m world in one CAW session is possible
only as a terrain-only view with our patches and with terrain undo cut, and is not needed for the path.

New in this pass:

1. **CAW's terrain undo copies the whole heightmap twice per sculpt stroke** and keeps up to 10 strokes for player
   builds: 20 x N x N x 2 bytes, 2.68 GB at 8192 m, 671 MB at 4096 m, 168 MB at 2048 m (§1.2) [verified]. This
   alone stops sculpting a whole 8192 m world in stock CAW, and it is a large unmeasured share of the 4096 m budget.
2. **CAW carries the game's terrain optimizer copy** (N x N x 4, 268.5 MB contiguous at 8192 m), with the same object
   layout as the game's, kept allocated and re-run on every terrain update (§1.3) [verified].
3. **CAW's routing build writes the same 14-bit portal chunk field as the game** (all three game writers and two of
   the game readers have byte-identical twins in `Sims3Common.dll`, §1.4) [verified]. CAW cannot build an 8192 m
   routing graph without CAW twins of the docs/010 reader hooks; G-095 and G-012 close as "same field, same wrap".
4. **Player export merges in process** through the engine's native package tool, not through an external process
   (§1.5) [verified].

| Rank | Hard stop | Kills | Chance | Verdict | Confidence |
|---|---|---|---|---|---|
| 1 | Terrain undo: 2 full heightmap copies per stroke, 10 kept (§1.2) | sculpting a whole 8192 m world in one CAW | certain in stock CAW | **stop for the one-session path; not for regions** (2048 m: 168 MB). A `UndoLimit` switch makes the one-session view possible | high [verified] |
| 2 | Block routing at 8192 m cannot come from CAW (§1.4) | one 8192 m EA world (block mode) built from regions | ~40% that the tool join of §3.5 needs more than a chunk remap | **open design item**; switch mode unaffected | medium |
| 3 | Layer object transforms `0x4D1A5589` undecoded (G-184) | trees, rocks, effects of every region but the main one in a block | certain until decoded | **known gap, 1-2 h static**; switch mode unaffected | high |
| 4 | Whole-world address space: 134 + 268.5 MB contiguous blocks, chunk meshes up to 543 MB, PNG import 134 MB (§1.6) | a filled 8192 m CAW session | ~80% for a filled world, ~30% for terrain only | **not the path**; terrain-only view at most | medium [inferred totals] |
| 5 | Set-wide paint palette at most 256 layers in a block (1-byte layer index, docs/005) | block worlds whose regions together use more than 256 textures | low | **world rule** in `check` | high |

Confidence for the creator path after this pass: **~75% for the region path in switch mode** (stock CAW per region,
tools built, only CAW jobs missing), **~55% for building the 8192 m block from regions** (routing join and object
transforms open), **~30% for a whole 8192 m CAW session**, which the path does not need.

## 1. CAW at 8192 m: limits and allocations

### 1.1 Process and limits already known

| Item | 8192 m | Tag |
|---|---|---|
| Process | `CAW.exe` 32-bit .NET 2.0, LAA set: 4 GB address space, the same ceiling as `TS3W.exe` (no 64-bit build exists) | [verified 002] |
| Size gate | managed size list 256..2048, bypassed by the harness `new` step or by the B7 `SizeList` switch | [verified 009, 032] |
| Heightmap allocation `0x10069BC0` | w x h x 2 in one block, 32-bit signed product, no limit below 32,768 samples per side; 134.3 MB at 8193 x 8193 | [verified 005] |
| Paint tile index | 2 bytes, silent wrap past 65,536 tiles (4096 m); B7 `PaintIndex` writes format v4 | [verified 005], B7 built not run [verified 032] |
| Physics root | 4096.0f at `0x10ABF334`; B7 `PhysicsRoot` writes 8192 | [verified 032] |
| Lot size, lot count | 64 x 64 max; no count limit, 64-bit ids | [verified 002, 005] |
| Layers | at most 256 paint layers per world (1-byte index) | [verified 005] |
| Measured | 4096 m empty world, 4 paint layers, no sculpting: peak private 733-795 MB, peak address space 1.45-1.49 GB | [verified 009] |

### 1.2 Terrain undo: two full heightmap copies per stroke [verified]

- The sculpt brush command calls `BackupCurrentHeightData` before the stroke and `BackupUpdatedHeightData` after it
  (managed `SculptingBrushCmd` -> `WorldTerrain` -> exports `WorldTerrainWrap_BackupCurrentHeightData 0x109953C0`,
  `..._BackupUpdatedHeightData 0x109953E0`).
- `0x1006AE60` (current) allocates one undo element (tag "World/HeightMap/UndoData/newElement"), then a buffer of
  `[map+0x18] x [map+0x14] x 2` bytes, the full sample grid, and copies the whole heightmap `[map+0x38]` into it.
  `0x10068B50` (updated) does the same into the element's second slot. So each stroke holds **two full copies**.
- Before a new element, `0x1006AE60` frees the oldest elements while the count would pass the limit at `[map+0x3C]`;
  a negative limit means no pruning (`RemoveUndoStackLimit`). The element is still allocated with limit 0, so a
  stroke always needs at least two copies while it runs.
- The editor sets the limit through `WorldTerrainWrap_SetUndoStackLimit 0x10995460`: **10 for player builds, 3
  otherwise** (main form, user-builder flag).

| World | One copy | One stroke (2 copies) | Limit 10 (player CAW) | Limit 1 |
|---|---:|---:|---:|---:|
| 2048 m (2049²) | 8.4 MB | 16.8 MB | 168 MB | 16.8 MB |
| 4096 m (4097²) | 33.6 MB | 67.1 MB | 671 MB | 67.1 MB |
| 8192 m (8193²) | 134.3 MB | 268.5 MB | **2,685 MB** | 268.5 MB |

The 4096 m harness run (1.45-1.49 GB) did no sculpting, so ten strokes at 4096 m would add up to 671 MB to it
[inferred]. This also gives a likely cause for the community report that large worlds crash CAW on memory (docs/002
§4) [inferred, not measured]. Paint undo keeps its own stack (tags "TerrainBlendMap/UndoData/..."); its size per
stroke is not read [open].

### 1.3 Optimizer copy [verified]

- `0x1025CF60` is CAW's optimizer init: k from the side length (N = 2^k + 1), a row-pointer table (tag
  "Terrain/Optimizer/VerticesPtr", N x 4) and one block of N x N x 4 bytes ("Terrain/Optimizer/Vertices"). Fields
  `+0x00` rows, `+0x08` N, `+0x0C` k, `+0x30` height scale, `+0x34` byte: the same layout as the game's class in
  docs/044 §1.1.
- It frees and reallocates only when N changes, so the block stays allocated between uses.
- Called from `0x101F42C0` (object at builder `+0x68`, as in the game) and `0x101F5080`. `0x101F42C0` is reached from
  the world-level loader `0x10235B80` (it also calls the paint loader `0x101FA0F0`), from `0x10259010`, which
  `WorldTerrainWrap_Update` calls, and from `0x10259CC0` on the terrain create path. So CAW builds the copy at
  create and load and re-runs it on terrain updates [verified call sites; "on every sculpt frame" is inferred from
  the export name].
- Size: 16.8 MB at 2048 m, 67.1 MB at 4096 m, **268.5 MB at 8192 m**, one contiguous block.

Difference from the game: the game builds this copy only for terrain edits, Edit Town and similar (docs/044 §0,
from s3 docs/360); CAW is always in terrain-edit mode, so the copy is always there.

### 1.4 Routing build: same 14-bit portal field [verified]

A byte scan of `.text` for `and r32, 0x3FFF` next to a `+0x4C` operand finds six sites in `TS3W.exe` and six in
`Sims3Common.dll`, pairwise identical:

| Game site (docs/010) | CAW twin | Role |
|---|---|---|
| writer `0x6213E9` (mask at `0x621414`) | `0x10417BB4` | writer: chunk & 0x3FFF, shl 14, keeps the top byte, stores `+0x4C` |
| writer `0x82CE61` | `0x1061C3BD` | writer, same packing |
| writer `0x832DE0` | `0x10622495` | xor-merge writer |
| reader `0x654E83` | `0x1044A453` | reader R2-family: table index = low 14 bits |
| reader `0x82A1D4` | `0x10619944` | reader R7 |
| (`0x431DC5`, stream mask, not a portal) | `0x10867915` | same non-portal site |

So `WorldWrap_RebuildRoutingData 0x10996D40` at 8192 m would store portal chunks modulo 16,384, as the game does,
and CAW's own readers would then index the wrong chunk while CAW builds or draws the graph [inferred for the build;
the field and mask are verified]. The other five game readers of docs/010 were not matched by this scan (it needs
`+0x4C` within 24 bytes) [open]. Consequences: **never rebuild routing on an 8192 m world in CAW**; regions (2048 m,
4,096 chunks) and 4096 m windows (16,384 chunks, exact) are fine.

### 1.5 Export [verified]

Player CAW exports through `Sims3WorldPackagerCmd` in user mode: the batch lines (create, add, merge, compact,
delete) run in process through the native `PackageTool_*` exports of `Sims3Common.dll` (`PackageTool_Merge
0x10986D40`); only the non-player mode starts an external tool. So export memory adds to the open world in the same
4 GB. Whether the merge streams resource by resource is unread [inferred: peak about the largest resource twice,
268 MB at 8192 m for the heightmap].

### 1.6 Whole-world budget at 8192 m [inferred totals from verified sizes]

| Item | 4096 m | 8192 m | Contiguous? |
|---|---:|---:|---|
| Non-terrain base (4096 m measured minus its terrain) | ~1,200 MB | ~1,200 MB | no |
| Heightmap | 33.6 | 134.3 | yes |
| Optimizer copy | 67.1 | 268.5 | yes |
| Chunk meshes, if all resident (0.53 MB each; G-298) | 135 | 543 | per chunk |
| Paint, 4 layers, tables + worst-case mixed tiles | up to 68 | up to 273 | per tile |
| PNG source at import (freed after, docs/005) | 33.5 | 134.2 | yes, transient |
| Terrain undo, limit 10 / limit 1 | 671 / 67 | 2,685 / 268.5 | yes, two blocks per stroke |
| **Total, undo 10** | ~2.2 GB | **~5.1 GB** | |
| **Total, undo 1** | ~1.6 GB | **~2.7 GB** | |

An 8192 m session with undo 1 and no objects is under the ~3.9 GB line on paper, but needs four separate 134-268 MB
contiguous blocks in a 32-bit space that already holds the CLR, D3D9 and the engine; a filled world (objects, lots,
routing, export) does not fit with any margin. That is why the path below does not use one.

## 2. Our in-game fixes in CAW

| Fix | Needed for regions (2048 m) | 4096 m window | Whole 8192 m view | Hook route |
|---|---|---|---|---|
| W8192 B1 physics root | no | no (4096 is the cap) | yes | B7 `PhysicsRoot`, built [verified 032] |
| W8192 B2 paint index v4 | no | no (65,536 tiles fit exactly) | yes | B7 `PaintIndex` reuses `world8192.cpp` [verified 032] |
| W8192 B3 portal chunk | no | no (16,384 chunks fit) | yes, only if routing is rebuilt; better refused | CAW twins in §1.4; not built |
| Terrain undo cap | no (168 MB) | advised (671 MB -> 3 strokes 201 MB) | **required** | new: B7 switch `UndoLimit` clamps the value passed to `0x10995460`, or the harness calls `SetUndoStackLimit` by reflection |
| Tile pager (docs/044) | no | no | would help (268.5 MB block) | same class layout [verified §1.3], but CAW re-runs the optimizer on every terrain update and brushes write the heightmap directly, so an out-of-process copy sits on the sculpt path [inferred]. **Not worth it**: the region path never needs it |
| OOP store (docs/025) | no | no | no | CAW has no Sims, no paged lots, no save game |
| Rings, fog, imposter pager, rebase, freeze | no | no | no | game only |

**Hooking CAW the same way** [verified for the mechanism, live load open]: the game mod is `atlas.asi` in
`TS3W.exe` (fixed image base). In CAW the engine is a DLL, so the hooks live in `native/caw-b7` (`winmm.dll`
proxy, loaded as an import of `Sims3Common.dll`), find their sites as module base + RVA with the link stamp and
image size checked, and reuse the game code (`World8192InstallCaw`). The managed side has no player hook; the
harness host (`AtlasCawHost`) reaches CAW's managed objects by reflection. The B7 DLL passed its offline self-check
but has never loaded in a live CAW (G-103, G-025).

## 3. The region workflow

### 3.1 What a creator does

| Step | Creator | Tool | State |
|---|---|---|---|
| 0. Plan | picks the set size (2 x 2 = 4096 m, 4 x 4 = 8192 m) and the main region | `world-stitch.ts split` of a blank block, or the generator per region | split built [verified 022 §5.3] |
| 1. Open a region | opens `<Set>_rXX_ZZ` in CAW through our launcher (harness host) | harness `region-open`: open, insert neighbour stand-ins (§3.2), set the undo limit | **new** (CW-2) |
| 2. Edit | sculpts, paints, places lots, roads, objects inside the 2048 m square | stock CAW; lots cannot leave the square (lot bounds `0x1023EDD0`, docs/002) so no seam veto is needed here | stock |
| 3. Seam work (only when needed) | edits a 4096 m window: the region plus 1024 m of each neighbour (§3.3) | `world-regions.ts window cut` / `window merge` | **new** (CW-3) |
| 4. Save | CAW save | harness post-save: drop the stand-ins, `repair`, routing (CAW, per region), pack, restamp the manifest, mark neighbours' stand-ins stale and rebake them | repair, pack built; routing job written (`mr2-regions`), not run; post-save step **new** |
| 5. Play test | Edit in Game, or the game with the set | switch mode works per region with no patch (`atlas.asi` only for the set features); block needs the W8192 patches | docs/022 §0 |
| 6. Publish | the set: region `.world` files plus the manifest | `world-stitch.ts check`; CAW's own export per region for a Sims3Pack | check built; export step not built (G-302) |

A creator who opens a region in stock CAW without our launcher still works: the modded load and `check` close a
region whose seams no longer match, and `repair` fixes it (docs/022 §4.1, §5.1).

### 3.2 Neighbours as stand-ins inside CAW

- **What:** the docs/041 far-terrain stand-ins (EA-style distant-terrain objects: decimated terrain, albedo from
  paint, roads and lots, a seam border strip) baked offline from each neighbour's file. The same objects the game
  shows in switch mode, so one bake serves both [inferred from 041 §0].
- **How in CAW:** the harness places them with CAW's own object creator command (the `BaseGameObjectCreatorCommand`
  family) into a separate layer, anchored inside the square with geometry outside it, and removes that layer before
  the region is packed. No decode of the layer object format is needed for this [inferred]. Whether CAW draws and
  keeps an object whose model runs kilometres outside the square, and whether its physics root (4096 at 2048 m)
  drops its shape, is open: one CAW job (§5 CW-2).
- **Fallback:** without stand-ins the creator works blind past the seam; `repair` still makes the seams match.
- **Seams stay exact through `repair`, not through the stand-ins**: a stand-in is a view; the seam rows are made
  equal by `world-stitch.ts repair` (band 96 m, slope limit, docs/022 §5.2).

### 3.3 The 4096 m seam window

For roads across a seam, coast lines, a ridge that runs through two regions:

- `window cut --centre rx,rz` writes one 4096 m CAW world from the centre region and the 1024 m border of each of
  its eight neighbours (heights, paint, lots inside the window, roads, layer lists). 1024 m is a multiple of the
  256 m chunk and 16 m paint tile, so chunk and tile keys re-map without resampling [inferred from docs/005 §1 key
  forms].
- Every CAW cap holds at 4096 m: paint index 65,536 tiles exactly, routing 16,384 chunks exactly, physics root
  4096 m [verified 005, 006]. Memory: 1.45-1.49 GB measured empty plus undo (cap at 3: +201 MB) [inferred].
- `window merge` writes the centre back and takes edits in the border bands as repair input for the neighbours,
  refusing a lot whose rectangle crosses a seam (the docs/022 veto, checked from the lot table) and a road piece
  that crosses a seam without a junction on it (docs/032 gate rule).
- The 4096 m window opens through the harness (`new` skips the dialog) or with B7 `SizeList` for the dialog.

### 3.4 What the tools build from the set

| Output | Built from | State |
|---|---|---|
| Manifest `<Set>.atlas.json` (per region: hashes, edges, ids, palette hash, `rev`, routing state) | `split`, `repair` | built [verified 022 §5.3] |
| Per-region routing | CAW `RebuildRoutingData` per region (2048 m, 4,096 chunks, exact) | job written, not run (G-025) |
| Far stand-ins | docs/041 bake per region and `rev` | designed, not built |
| Switch mode set | the region files as they are | needs nothing more |
| Block (one EA world, 8192 m) | `world-stitch.ts stitch` from the manifest, main at the origin corner | stitch built for four worlds; joined paint header and object transforms blocked (docs/004 §3.7, G-184); routing not merged ("CAW rebuilds it") |

### 3.5 Block routing: the open part

`world-stitch.ts` leaves the routing graph to CAW, but at 8192 m CAW's writers wrap the portal field (§1.4) and the
whole world does not fit a CAW session with margin (§1.6). Options:

| Option | What | Risk |
|---|---|---|
| R-a (recommended first) | **tool join**: each region's graph (64 x 64 chunks of 32 m) re-mapped into the 256 x 256 block graph at `(rx x 64 + cx, rz x 64 + cz)`; portal fields keep the low 14 bits and the game's `[World8192] Routing` rebuilds the chunk from the portal position (docs/010, docs/026 §9.3 shows the rebuild is exact on the strip world). `world-empty.ts` already reads and re-maps the graph resource | whether links between waypoints in adjacent chunks are stored (then they must be added across seams) or found at load [open]; a Sim crossing a seam is the test |
| R-b | CAW builds the block's routing with B7 twins of the docs/010 reader hooks (two twins found in §1.4, five not yet) | needs the whole 8192 m world open in CAW (§1.6) |
| R-c | the game rebuilds routing on first load of a block | unread whether the game can rebuild a whole graph; likely a long load [inferred] |

## 4. Hard stops (detail)

| # | Stop | Where | Verdict | Next step |
|---|---|---|---|---|
| H-1 | Terrain undo 2 x N² x 2 bytes per stroke, limit 10 | `0x1006AE60`, `0x10068B50`, `0x10995460` [verified] | stop for whole-8192 sculpting in stock CAW; regions fine | B7 `UndoLimit`; measure at 4096 m |
| H-2 | Optimizer copy N² x 4, contiguous, kept | `0x1025CF60` [verified] | adds 268.5 MB at 8192 m | none for regions |
| H-3 | Portal chunk 14 bits in CAW's routing build | §1.4 [verified] | never rebuild routing on an 8192 m world in CAW | R-a join |
| H-4 | Object transforms `0x4D1A5589` undecoded | G-184 [verified 004] | block loses non-main regions' objects | static decode |
| H-5 | Whole-world address space | §1.6 [inferred] | no filled 8192 m CAW session | not on the path |
| H-6 | Palette at most 256 layers in a block | docs/005 [verified] | world rule | `check` refuses a set over 256 distinct paint keys for block mode |
| H-7 | Packed CAW saves load as a new game, lack layer map 0 | G-065, G-066 | blocks `world-pack.ts` output for players | CAW export step (G-302) or the packer fix |
| not a stop | heightmap size, lot count, lot ids, chunk grid, 64 m lot max | docs/002, 005 [verified] | - | - |

## 5. Packages

Wall-clock for Claude with agents and Rodney's help. CAW jobs need a quiet machine (no TS3W running); a CAW job is
about 5-15 min at 2048-4096 m and 30-60 min at 8192 m.

| Package | Work | Build | Runs | Depends |
|---|---|---|---|---|
| CW-0 | run the written CAW jobs: `player-path-b7`, `strip-road-4096`, `stitched-4096-gates`, `mr2-regions` (G-025, G-103) | 30-45 min triage | 4 CAW jobs | quiet machine |
| CW-1 | B7 switch `UndoLimit` (clamp at `0x10995460` by world size, default 0) + harness `undoLimit` key; memory job at 4096 m with 20 strokes, limits 10 and 3 | 30-60 min | 2 CAW jobs | CW-0 player path |
| CW-2 | harness `region-open` / post-save chain: stand-in layer in and out, `repair`, routing, pack, restamp, neighbour rebake; one CAW job that places a far stand-in outside the square | 3-5 h | 3-4 CAW jobs | docs/041 bake packages, MR-2 |
| CW-3 | `window cut` / `window merge` in `world-regions.ts` with self-checks (seam lot, seam road, border edits to repair input) | 3-5 h | 2 CAW jobs | CW-0 |
| CW-4 | block routing join R-a: static read of the graph's link storage (1-2 h), join in `world-stitch.ts`, game job: a Sim routes across a seam on a 4096 m block, then 8192 m | 3-6 h | 2-3 game jobs | W8192 game patches merged, test world rule |
| CW-5 | object transform decode (G-184), carry in `split` / `stitch` | 3-4 h | 1 CAW reopen | - |
| CW-6 | creator rules in `check` (palette 256 for block mode, seam-crossing lots, id clashes) and a creator guide in the Atlas README | 1-2 h | 0 | CW-3 |
| CW-7 (optional, later) | whole 8192 m CAW view: B7 all on + `UndoLimit=1` + refuse `RebuildRoutingData` above 16,384 chunks; memory job. Kill: peak address space over 3.5 GB or largest free block under 300 MB | 1-2 h | 1-2 CAW jobs | CW-1 |

Core path CW-0..CW-6: **about 14-24 h of build plus 12-13 CAW jobs and 2-3 game jobs.** Switch-mode creation needs
only CW-0, CW-1, CW-2 and CW-6 (about 5-8 h plus 9-10 CAW jobs); block mode adds CW-3..CW-5.

Gap rows: docs/030 G-510..G-518 (numbers after the long-route planner's G-503). This pass settles G-012 and G-095
as "same 14-bit field and wrap in CAW" (§1.4); routing for an 8192 m world comes from the R-a join, not from CAW.

## 6. Claims

| id | Claim | Tag |
|---|---|---|
| V-047-1 | Each sculpt stroke allocates two full heightmap copies (w x h x 2 each) at `0x1006AE60` / `0x10068B50` | verified |
| V-047-2 | The terrain undo limit is 10 in player CAW and 3 otherwise, set through `0x10995460`; a negative limit disables pruning | verified |
| V-047-3 | CAW's optimizer init `0x1025CF60` allocates N x N x 4 (N = 2^k + 1) with the game's field layout and keeps it until N changes | verified |
| V-047-4 | The optimizer is built from the world loader, the terrain create path and `WorldTerrainWrap_Update` | verified call sites; the owner of call site `0x109958A0` is named by the nearest export |
| V-047-5 | CAW's routing writers and two readers are byte twins of game sites `0x6213E9`, `0x82CE61`, `0x832DE0`, `0x654E83`, `0x82A1D4` (14-bit chunk in `+0x4C`) | verified |
| V-047-6 | Player export runs the package merge in process via `PackageTool_Merge` | verified |
| V-047-7 | B7 finds its sites as module base + RVA, so a rebased `Sims3Common.dll` does not break it | verified (source) |
| I-047-1 | Ten 4096 m strokes add up to 671 MB to the measured 1.45-1.49 GB | inferred |
| I-047-2 | A filled 8192 m CAW session does not fit in 4 GB; a terrain-only one with undo 1 may | inferred |
| I-047-3 | CAW keeps and draws a distant-terrain stand-in placed by its object creator outside the square | inferred, open (CW-2) |
| I-047-4 | Region graphs join into a block graph by chunk re-map alone | open (CW-4) |
| I-047-5 | The package merge peaks at about the largest resource twice | inferred |

## 7. As built: CW-1, CW-2, CW-6 (2026-11-27, branch `feature/caw-region-path-1126`)

Built and self-checked offline only. No CAW run, no game run, no `caw-b7.ts check` (it refuses while TS3W runs; a game
chain ran). Every CAW job below is dry-run only.

| Package | Built | Checked | Not yet |
|---|---|---|---|
| CW-1 | caw-b7 0.3.0 `[CawB7] UndoLimit=N` (0 = off), `UndoAboveM=2048`: the entry of `SetUndoStackLimit` (RVA `0x995460`, 8 bytes `8B 44 24 04 85 C0 74 23` checked, link stamp `0x52334CBE`, size `0xCF9000`) jumps to a hook that passes at most N on worlds above 2048 m or of unreadable size; first 6 bytes in a trampoline; one log line per call. Host op `undo {undoLimit?, strokes?}`: limit through CAW's managed call, stroke backups, `limitNative` read back from `[[[native+0x64]+8]+0x3C]`, private memory around the strokes. Jobs `undo-memory-4096-stock` / `-cap3` | DLL builds (`/W4 /WX`); caw-b7 / caw-run self-checks (switch read-back, install line, clamp line, numeric validation); host compiles | the DLL self-check case 7 (calls the patched function in the mapped image on fake objects); both CAW jobs |
| CW-2 | `tools/caw/region-chain.ts` `open` / `post-save` / `finish`; host ops `layer name=`, `packages`, `standin`, `standin-clear`; interactive jobs; `routing` refused above 4096 m (host and job validation); world-regions `standinTraces`, `restampRegion`, stand-in names | synthetic 2 x 2 set: open job, stand-in states (fresh, stale, missing), placement at `(-128, 128)` for the west neighbour, refusals (closed region, untaken save, creator lots or objects in our layer, busy process, moved seam rows on a routed save), strip + pack + install + edited + repair + routing job + finish | the CW-2 CAW job (`region-chain.ts open ... --test`); the stand-in bake (docs/041 tool on its own branch) |
| CW-6 | `checkSet` creator rules: lot outside its square closes the region, a stand-in layer left in closes it, palette over 256 refuses a set with a block listed (a note otherwise), regions over 4096 m refuse the set, stale routing noted; creator guide in the README | world-stitch `check --self-check` cases for each rule | window cut / merge (CW-3) |

Open, for the first CAW jobs [inferred until then]:

- O-1: `[map+0x14]` / `[map+0x18]` hold the sample counts (4097 at 4096 m): from the allocation `0x10069BC0`; the cap3 job
  expects `samples=4097x4097`.
- O-2: `InitializeScene` runs on the open path too (run 2 of the cap3 job expects `limitNative=3` with no step call).
- O-3: CAW finds an object in a package registered with `SharedInitialization.RegisterResourcePackages` and keeps it at a
  position outside the square (I-047-3); a created object lands in the active layer; a layer node deletes through
  `DeleteNodeTag` (its tag is an object manager).
- O-4: a CAW save keeps one `.layer` file per layer under `<name>\Layers\` and nothing of the layer in `<name>.world`
  (post-save refuses when the main file carries a trace, so a wrong guess stops the chain instead of shipping a stand-in).
- O-5: the stand-in OBJK key is `fnv64("atlas:standin:<name>:objk")` as `standin-bake.ts ids()`; the self-check compares
  when that tool is in the checkout.

## 8. As built: CW-3, CW-5 (2026-11-27, branch `feature/caw-window-objects-1127`)

Built and self-checked offline only. No CAW run, no game run; both CAW jobs below are dry-run only.

### 8.1 What was built

| Package | Built | Checked | Not yet |
|---|---|---|---|
| CW-5 | `tools/world-objects.ts`: object list `0x4D1A5589` decode (header, count, record heads, transform), `shiftObjectList` (placed roots move, children stay local, not-placed roots stay), `rootsXZ`, `scan`; world-stitch `carry` step 6 writes each layer whole (header, id list, object list moved by the quadrant and the sea shift, key table) as `res/<type>-<group>-<instance>.bin`, a layer instance met twice re-keyed; `split` moves lot object lists with their lot and logs the layer objects outside the main square | self-check (synthetic lists, refusals); `scan` of 9 worlds (§8.2); shift and shift back on every list of Setra and Sunset Valley: no byte outside the transforms changes, round-trip error at most 0.12 mm (f32) | a CAW reopen of a moved list (job `window-4096-roundtrip` run 2); layer objects in non-main regions after `split` (needs a key-table remap, §8.3) |
| CW-3 | `tools/world-window.ts` (`world-stitch.ts window cut` / `merge`): the 3 x 3 part layout, heights, paint and mask tiles, paint header cells, 4 m grid, 256 m cell keys and bodies, lots (record and object list moved), roads (a gate pair joined into one junction, split again on merge), layer headers, the centre's layers whole, the centre's other resources; sidecar `<name>.world.window.json` with source hashes and per-part views; merge reads a CAW save (packs `Layers` / `Lots` in memory as `world-pack.ts`) or a packed world, writes only changed non-main parts with the manifest marked pending first, then runs `repair` | self-check on synthetic 3 x 3 and 2 x 2 sets of 512 m regions: cut layout, gate join, frozen lot, centre and lot objects moved, unchanged merge writes nothing, edits across a seam written to both regions with equal seam rows and the set `ok` after repair; refusals: stale source, seam lot, lot over a frozen lot, lot id used elsewhere, seam road piece, object moved out of the centre, centre layer missing, main-world edit, fill-part edit, busy process. `--real` round trip on a split of `AtlasCawFlat_4096.world` (4 regions of 2048 m, window 4096 m, 183.7 MB): unchanged merge 0 written; 64 samples raised in the centre: `Real_r01_01.world` written, set `ok`; 10 s | both CAW jobs; a window over a set with real roads and layer objects (no 4096 m test block with both yet) |

CAW jobs (dry-run only): `window-4096-roundtrip` (open, save unedited, reopen in a new CAW start, save; then `window merge` must write nothing) and `window-4096-edit` (one lot in the centre, one in the east band; merge must write the centre and the east neighbour). Vars `--var window=<dir> --var name=<name>`.

### 8.2 Object list format [verified on file]

`scan` of the MTS copies Setra, Great Sunset Valley, Isla Paradiso Bridges, (Bigger) Builder's Island, the EA copies Sunset Valley, Isla Paradiso, Bridgeport and our `AtlasCawFlat_4096` / `AtlasCawStitched_4096`: every list parses (about 100,000 records; Setra 146 lists, 27,426 records) and the count matches the record heads found in every list.

- Header: u32 20, u32 1, u32 `0x02DC343F`, u32 K, K x 12 bytes, u32 M, M x (u32 type, u32 c, c x 12 bytes; seen: M = 1, type `0x736884F1`), 32 bytes (a lot list holds the lot's position there), u32 count. The records follow back to back, then a trailer (component table, `NOBJ` block).
- Record: u64 object id, u32 10, u32 n, n x u32 component hash, 3 x u16 index into the key table of the same instance (`0x05ED1226`, group `0xF0B54D`; indices up to 4,019 in Sunset Valley), then the components. The first component is the transform `0x54CB7EBB` whenever the record has one (Setra: all 27,426); a few records (Great Sunset Valley) hold one other component and no transform.
- Transform: f32 x, y, z (world metres, y up), f32 qx, qy, qz, qw, u64 parent object id. Parent 0 = a root in the world: Setra's placed layer roots lie within 1.5 m of the terrain in 1,261 of 1,533 (the rest stand on objects or water); a child holds a local offset and its parent's id. A root at (-20000, -20000, -20000) is not placed (Setra: 6,757 of its 8,476 layer records). Rotations are unit within 0.0011 in creator files (one at 0.9990 in Great Sunset Valley).
- Layer id lists `0x04A4D951` equal the object ids of the layer's list in 9 of 13 layers of Setra and 32 of 34 of Sunset Valley (the others differ; not read further).

### 8.3 Limits and decisions [inferred until the CAW jobs]

- **A layer moves whole.** Records name their resources through the key table of their own instance, and component data is not decoded (it may hold more key indices), so a record never moves to another list. Hence `split` keeps layer objects in the main region (logged, with the count outside its square); the window carries the centre's layers only, the neighbours' layer objects inside the window are not shown (counted in the cut log); a changed or new object must stay inside the centre (refused otherwise). A key-table remap would lift all three (G-537).
- **Other world positions in components** (footprints, effect or light anchors) are not moved; CAW and the game are expected to rebuild them from the transform (G-538). The roundtrip job's reopen is the first proof.
- **What merge compares:** heights, paint tiles by layer index, roads (order-free digest), lot shapes and lot contents per part. Derived data (paint header cells, the 4 m grid, terrain cell bodies) is never a refusal and is copied from the window with the heights. A CAW save that re-encodes primary data of an unedited part would show up as an edit: the roundtrip job tests that (G-539).
- **Frozen:** lots and road pieces crossing the window edge stay in their region; a new or moved lot over a frozen lot is refused; frozen road pieces are counted only (no overlap test, G-540).
- **The main world is never written:** a window centred on the main region can only feed edits in its bands (main-part edits refused); lot contents changed in the main part are logged, not written.
- **Palette:** cut needs every region's paint palette to be a prefix of the longest one in the window; merge needs the window's palette to extend each written region's. A reordered palette is refused (remap not built, G-541).
- **Edge of the set:** parts with no region are filled from the centre's nearest samples (heights, tiles, cells); any edit there is refused.
- Seam rows inside the window stay equal by construction; an edit at the window's outer edge can leave a step inside the neighbour, which is the creator's edit (not smoothed).

### 8.4 Claims

| id | Claim | Tag |
|---|---|---|
| V-047-8 | `0x4D1A5589` layout as §8.2 (header, count, record heads, transform first, parent id, not-placed sentinel) | verified (file, 9 worlds) |
| V-047-9 | Shifting the placed roots changes no byte outside the transforms; shift and shift back is within 0.12 mm | verified (file, 2 worlds) |
| V-047-10 | The three u16 after the component hashes index the key table of the same instance | verified decompile (`0x939220` writes three key indices through the writer's key table) + file (every list has a `0x05ED1226` of its instance) |
| I-047-6 | CAW reopens a window whose centre layers were moved by 1024 m with every object in place | inferred (job `window-4096-roundtrip`) |
| I-047-7 | A CAW save of an unedited window changes no primary data (heights, tiles, roads, lot shapes) | inferred (same job) |
| I-047-8 | Components hold no world position that must move with the transform | inferred |
