# 015. T0: who reads paint and heights after load, and does lot routing data leave with the lot (2026-11-26)

Package T0 of docs/012 (part E, reserve R-b, claim C-012-2). Static analysis only, on our own copy of `TS3W.exe`
(Steam 1.67, image base `0x400000`): Ghidra headless decompile and reference lists over a private copy of the
sims3-modernization project, plus capstone for three call lists. No game run, no code, no hook built. EA 1.69 was
not read. No decompiled code or EA bytes are quoted.

Tags: **[verified]** = read in the decompile, disassembly or reference list of our copy in this pass;
**[verified s3 N]** = verified in sims3-modernization docs/N, not re-read; **[verified file]** = counted in world
files (docs/004); **[inferred]**.

## 0. Verdicts

| Question | Verdict |
|---|---|
| Paint: render-side only (O10) | **No.** There is no upload that ends the CPU's use. The terrain chunk builder reads the CPU layers again on every chunk rebuild (camera move, lot change), on the main thread [verified]. |
| Paint: windowed section (O9) | **Not in that form.** Paint is not one buffer: each layer is a table of one 32-bit entry per 16 m tile, and each non-uniform tile is its own 256-byte heap block [verified]. What works instead is a **tile pager** (§1.4): the blocks are read-only after load and every access goes through nine functions of one class [verified]. Worth it at 8192 m only. |
| Paint: surface type, footsteps, routing cost | Do **not** read paint layers in play. They read a separate terrain type map built or loaded at world load (`TerrainData+0xA8` set) [verified]. Routing reads the world-builder mask (layer 0 of a second vector), which is small and stays resident [verified]. |
| Heights behind a window (O12 / R-b) | **Feasible on paper, hard, 8192 m only.** One allocation, read through 8 raw-pointer sites, 3 accessors and one virtual sample function [verified]. About 12 hook sites; 100-125 MB at 8192 m, at most 25 MB at 4096 m [inferred]. Stays a reserve. |
| New: second height copy | The terrain mesh optimizer keeps **its own full-map copy at 4 bytes per sample**: 67 MB at 4096 m, 268 MB at 8192 m, in one allocation [verified sizes and copy; lifetime partly inferred, §2.3]. Not in any budget table so far. Larger than the height array itself. (corrected 2026-11-26: not allocated at world load, only in edit modes, Edit Town, bulldoze and dirty saves, freed by `0xC638E0`; §7, s3 docs/360) |
| Per-lot routing data leaves with the lot (C-012-2) | **Only if the pager asks for it.** The free path exists and frees the whole lot entry [verified], but only the bulldoze path reaches it. World-side lot removal, lot unload and lot streaming do not [verified]. |

## 1. Paint

### 1.1 Layout in memory [verified]

- Class with vtable `0x1076334`, constructor `0xC226E0`, held by terrain data (`[[WM+0x54]+0x0C]`, s3 docs/94).
  Fields: `+0x08` / `+0x0C` width and height in metres, `+0x10` / `+0x14` tiles per row and rows, `+0x18` tile
  count (`0xC23880`).
- Three vectors of layers: `+0x1C` paint layers (tag `LayerMaps`), `+0x2C` world-builder layers (the mask
  0x05DA8AF6 is layer 0), `+0x3C` brush layers (tool use). `+0x5C` update callbacks, `+0x78` undo stack.
- One layer = `{block table, count}` (8 bytes, `0xC22DD0`, `0xC234B0`). The block table has one 32-bit entry
  **per tile of the whole map** (`0xC22670`, tag `LayerBlockMap`): a value below 0x100 is a uniform weight for
  the tile, anything else points to a 256-byte block (one weight per metre) from the main heap helper
  (`0xC21BC0`, loader `0xC21C70`).
- Cost per layer: 4 bytes x tile count for the table (64 KB at 2048 m, 256 KB at 4096 m, **1.05 MB at 8192 m**)
  plus 256 bytes per non-uniform tile. A uniform tile costs nothing more.

### 1.2 Every CPU reader

Block tables are dereferenced in nine functions and nowhere else in the class range `0xC21900..0xC24000`; all
callers from outside were listed [verified, reference list of all 37 functions]. A reader outside the class that
walks the vectors by hand was not searched for across the whole image [inferred none].

| # | Reader (class function) | Vector | Outside callers | When it runs | Thread |
|---|---|---|---|---|---|
| P1 | Rect copy `0xC220B0` through `0xC22360` | paint | `0xC24850` (via `0xC80740` from `0xC825F0` and `0xC817E0`), `0xC285E0` (via `0xC296E0`), `0xC24720` (via `0xC24800` from `0xC825F0`), `0xC26440` (indirect, caller not found) | **Play.** Chunk material and texture build: `WorldTerrain_Update` `0xC845C0` on chunk LOD change, forced update after a lot change (`0xC60CF0`), world init | main [verified s3 38] |
| P2 | Layers present in a rect `0xC23580` through `0xC23800` | paint | `0xC817E0`, `0xC29670`, `0xC274A0`, `0xC85D80` (chunk build), `0xC2CE90` and `0xC2AEF0` (terrain part of the save, `0xC6BCC0`) | **Play** (chunk build) and every save | main; sim for the save |
| P3 | Triangle test `0xC223E0` through `0xC22EF0` (read only: true when a weight in the triangle is under a threshold) | paint | `0xC2F1A0` (chunk build, from `0xC834F0` and `0xC30ED0`), `0xC2CE90` (lot change `0xC817E0` from `0xADA620` / `0xAF7130`; save `0xC6BCC0`) | **Play** (chunk build, lot change) and every save | main; sim |
| P4 | Point read `0xC21AE0` through `0xC21FF0` | paint | `0xC2B580` (only while `TerrainData+0xA8` is clear), `0xC2C0D0` (builds the type map) | **Load only**, §1.3 | - |
| P5 | Point read `0xC21AE0` through `0xC22050` | world-builder | `0xC6BAB0`, `0xC6BBC0` (layer 0, weight against 0.5 / 1.0): route planner goal step `0x6583E0`, water grid `0x66FD00` / `0x6729D0`, `0x674250`, `0x811D30`, `0x8125D0`, `0x8135F0`, `IC_World_IsCameraRoutableImpl` | **Play**, random points | sim |
| P6 | Rect copy `0xC22390`, presence `0xC23820` | world-builder | `0xC24720`, `0xC825F0` | chunk build | main |
| P7 | Tile writer `0xC22770` in the savers `0xC22A70`, `0xC22C30` | both | `0xC2C740` only, from `0xC6B090` <- `0xC6CC40` <- `0x742E50` | **"Save World" user tool only** (its strings are the `World/LoadSave/SaveWorld*` set). Not in the path of a normal save | - |
| P8 | Loaders `0xC238E0` (paint), `0xC23CB0` (mask) | both | `0xC29DB0`, `0xC29CE0`: world load `0xC2ECA0`, type map fallback `0xC2C4D0`, **reload job `0xC62AC0`** | load; reload posted by `0xC63840` (bulldoze path `0xB04AF0`, `IC_World_LoadHeightMapRelatedDataImpl`, terrain part of the save `0xC6BCC0`) [verified callers; whether the save posts it every time is unread] | render job |
| P9 | Free `0xC21B60` | all | class teardown `0xC23270`, `0xC22D70` (drops world-builder layer 1 in `0xC825F0`) | reload, unload | - |

Writers: the only code that stores into a block or a table entry is `0xC21BC0` / `0xC21C20`, both called only
from the tile reader `0xC21C70`, which is called only from the two loaders [verified]. **Paint is read-only
after load in the game.**

### 1.3 Surface type, footsteps and routing do not read paint [verified]

- `World_SurfaceTypeAtPoint` `0xC6C0C0` (callers: footstep audio `0x8693E0`, `IC_World_GetTerrainSurfaceTypeImpl`,
  `IC_World_GetFloorSurfaceTypeImpl`, placement `0xC79BB0`, waypoint surface class `0x66CB90`, `0x8369A0`,
  `0xB10AB0`) ends in `0xC2B580`.
- `0xC2B580` tests `TerrainData+0xA8` first. When set it returns one byte from the terrain type map
  (`0xC2A1F0`: 4 m cells, refined to 1 m where a cell is mixed; two planes at `TerrainData+0x74` and `+0x84`).
  Paint layers are read only when the flag is clear.
- The flag is set at world load by `0xC2C4D0`: either after reading resource 0x06DC847E, or after `0xC2C0D0`
  computes the map from the paint layers (P4). No clear of the flag was found in the terrain range. That it is
  set in every world before live mode is [inferred] from those two paths.
- Note for docs/014: its crash site `0xC2C1B5` is inside `0xC2C0D0`, the fallback that walks every 1 m point and
  the per-cell layer list (`cell+0x3C`). A world with resource 0x06DC847E of the right size does not take it
  [inferred].

### 1.4 What can leave, and how

- **Release after upload: no.** P1-P3 need the blocks again whenever a chunk is rebuilt. The owner is the class
  itself (blocks are freed in `0xC21B60` only).
- **One section with windowed views: no.** There is no buffer to map; there are roughly 150,000 separate
  256-byte blocks at 4096 m (§4).
- **Tile pager (new form of E1): yes on paper.** Since the blocks are immutable and every access enters through
  `0xC22360`, `0xC23800`, `0xC22EF0`, `0xC21FF0` (paint vector) and the loader / free / saver, a pager can:
  record tile offsets instead of reading blocks in `0xC21C70`; fill the blocks of the requested rect before the
  original of P1-P3 runs; free blocks not touched for some seconds and put the entry back to "absent". Source:
  a decoded sidecar of resource 0x3D8632D0 (the resource itself may be compressed in the package [unread]).
  Steady resident set is near zero, since the readers are chunk builds near the camera.
- The world-builder vector (P5, P6) stays resident: read at random points by routing, and small (§4).
- Block tables stay (one per layer, whole map each). At 8192 m they cost more than the blocks once the layer
  count is high (§4): the cheap answer is a **layer count rule** for the world file, not a hook.
- Thread: P1-P3 run on the main thread and, for the save and lot changes, on the sim thread; the reload swaps the
  whole object on a render job with no lock (s3 docs/94 §9.4). The pager needs its own lock and must treat a
  reload as "drop everything".

## 2. Heights

### 2.1 Layout [verified]

- Height map object (100 bytes, tag `Terrain/TerrainData/HeightMap`, constructor `0xAA85D0`), at
  `TerrainData+0x08`: `+0x14` / `+0x18` width and height in samples, `+0x08` height scale, `+0x0C` sample
  spacing, `+0x38` the samples: **one allocation of width x height x 2 bytes** from the main heap helper
  (`0xAA8640`, loader `0xC2A290`). 33.6 MB at 4096 m, 134 MB at 8192 m.
- The file read is one call for the whole array (`0xAA8300`). Lower LODs in the file are skipped.

### 2.2 Every reader

Base pointer getter is a generic one (`0xF1D820`, returns `+0x38`); all of its call sites in the terrain ranges
`0xC24000..0xC30000` and `0xC7E000..0xC89000` and the height map class `0xAA8300..0xAA8770` were listed
[verified]. The other 30-odd call sites of the getter belong to render classes with their own `+0x38`
[inferred from their function names; not read one by one].

| # | Reader | Site | What it reads | When | Pattern |
|---|---|---|---|---|---|
| H1 | Cell collision shape in height-field mode: `0xC2A840` gives the shape base + cell offset, the row stride and 257 x 257; all reads go through the shape's sample function `0xC29C60` (vtable `0x107690C`, slot at `0x1076934`); clone `0xC2AAF0` copies the pointer | getter at `0xC2A9B8` | one sample per call, inside the cell | **Play**: every terrain ray (`0xC2A570`, `0xC2A6D0`) into a cell whose chunk is in height-field LOD: route planner, script height queries, camera, weather | random within cells that hold live Sims or the camera; frequent (terrain rays in kd-tree form are ~1.8% of sim samples, s3 docs/33; the height-field share is unmeasured) |
| H2 | Bilinear height at a point `0xC29EE0` | `0xC29F69` | 4 samples | water grid build `0x6729D0` (load, rare rebuilds), lot terrain setup `0xAB73A0` (from `0xAC23E0`), `0xB77B00` (from `0xB7A280`) | random; `0x6729D0` sweeps the whole world |
| H3 | Height-field chunk mesh `0xC24380` | `0xC243A9` | every second sample of one cell | chunk build (`0xC83200` from `0xC845C0`) | local to the camera rings, main |
| H4 | Normal and light map builders `0xC245D0`, `0xC28140` (callers `0xC292B0`, `0xC246E0`), packed normal map `0xC25C30` | `0xC245F7`, `0xC2815C`, `0xC25C53` | a rect | chunk build | local, main |
| H5 | Accessors: sample `0xAA83D0` (kd-tree builder `0xC87420` from `0xC26810`), bilinear `0xAA8410` (`0xC250E0` from `0xC845C0`) | - | 1 / 4 samples | chunk build | local, main |
| H6 | Optimizer copy, §2.3 | `0xC2422C`, `0xC24F9C` | **the whole array**, row by row | world init, terrain updates with a dirty rect, reload | whole map |
| H7 | Second loader `0xC2A370` | `0x672B19` | loads a **second full height map** for the water grid build `0x6729D0` | load and each water grid rebuild | whole map; release not read [inferred transient] |
| H8 | Saver `0xAA8360` | - | whole array in one write | "Save World" user tool only (same path as P7) | - |
| H9 | Reload `0xC2A290` | `0xC62B39`, `0xC6D63C` | replaces the object | reload job (P8 triggers) | - |

No store through the base pointer was found in H1-H9: script terrain edits (`IC_World_LotSetTerrainHeightImpl`
`0x7897D0`) change the lot's own height grid at `lot+0x290` (`0xCB0860`, `0xAB2B80`) [verified]. That nothing
else writes world samples in the game is [inferred].

Cells near the camera carry a kd-tree shape built from a copy (s3 docs/38), so H1 reads the shared array only for
cells in height-field LOD: that is every cell away from the camera, including cells where household Sims are.

### 2.3 The optimizer copy [verified unless marked]

- `0xC24220` and `0xC24F90` pass the base pointer, stride and width - 1 to `0xC883E0` on the optimizer object at
  `builder+0x68`. It picks N = 2^k + 1 covering the map and allocates **N x N x 4 bytes** (tag
  `Terrain/Optimizer/Vertices`) plus N row pointers; `0xC88330` copies every height sample into it.
- Sizes: 2049^2 x 4 = 16.8 MB (2048 m), 4097^2 x 4 = **67.1 MB** (4096 m), 8193^2 x 4 = **268.5 MB** (8192 m), one
  block each.
- Callers of the copy: world init (`0xC85323`), `WorldTerrain_Update` (`0xC84C04`, behind a flag and dirty-rect
  test that was not read through), reload job (`0xC62BAF`), `0xC27CF0`.
- Free sites: the resize inside `0xC883E0`, the builder teardown `0xC25850`, and `0xC24190`, called only from a
  second job (`0xC62BF0`) that `0xC63840` posts after the reload job. So the copy made at world init stays until
  the next terrain reload [inferred: no other free found], and comes back with the next dirty update.
- At 8192 m this is a single 268 MB request in a 32-bit process, on top of the 134 MB array. Row 15 of docs/011
  ("in-game copy may be larger") is this.

### 2.4 Windowed view: feasibility

- A mapped view of the whole array saves nothing: the scarce resource is address space, and base + row x stride
  arithmetic needs the full span.
- A window therefore means **per-cell tiles** (257 x 257 x 2 = 132 KB per 256 m cell; 16 cells = one 1024 m
  block, so "4 x 512 m tiles" is 16 cells = 2.1 MB) and giving each reader a base and stride for the tile it is
  about to read. H1, H3, H4 and H5 each work inside one cell and take both values from calls, so call-site
  hooks can do it; H2 is a point read. Hook points: loader `0xAA8640` (no big allocation), the eight getter call
  sites above with their stride calls (`0xAA8550`), `0xAA83D0`, `0xAA8410`, `0xC29EE0`, the shape sample slot
  `0x1076934` (tile fault for cells that are not resident), `0xC2AAF0`, `0xC2A370`, `0xAA8360`, and H6.
- Resident set: cells under the camera rings in height-field LOD plus cells with live Sims; 64-256 cells =
  8.5-34 MB [inferred]. A fault on the sim thread is a 132 KB read from a sidecar.
- Blockers: H6 wants the whole map (must be solved first, §2.3); H7 loads its own copy; sims3-modernization
  already detours `0xC2A570` and `0xC2A840` (`[HeightCache]`, `[TerrainGrave]`, s3 docs/68), so the shape hook
  must be built with those. S3SS and S3PP were not checked for the other sites.
- Verdict: about 12 sites, new tile store, two threads. 100-125 MB at 8192 m; not worth building at 4096 m.

## 3. Per-lot routing data

- The data sits in the lot planner's lot table, one node per lot id (s3 docs/60). Freeing a lot's node is
  `0x62E420`: it releases the per-level objects (`node+0x54`, `+0x64`), destroys the per-level quadtrees
  (`+0x84`, through `0x664BA0` / `0x665A50`), then `0x62DDB0` unlinks the node, runs its destructor `0x62B930`
  (two maps, the vector at `+0x90`, two refcounted objects at `+0x84` / `+0x88`, three more containers) and
  frees it [verified].
- Callers of `0x62E420`: the lot data load and save helpers (`0x63C620`, `0x63C690`, `0x63C8E0`: reset before a
  reload) and `RoutingWorld_RemoveLot` `0x829D50` [verified].
- `0x829D50` (takes the routing lock, needs `world+0x974`) has one caller, `0xAB1EB0` (a lot method), which has
  two: `0xB04AF0` with flag 0 (bulldoze, houseboat delete, Edit Town `0xD42640`: the node is freed) and
  `0xA48CC0` with flag 1 (the node is freed and an empty one is created again by `0x630CF0`) [verified].
- **Not on the path:** `WorldManager_RemoveLot` `0xC65A20`, `WorldManager_DetachLot` `0xC65830`, `Lot_Unload`
  `0xAC01E0`, `Lot_dtor` `0xAC1EB0` [verified: none of them is a caller]. World shutdown tears the planner down
  as a whole. Lot streaming (`Lot_SetActive`) frees nothing (s3 docs/28).
- **Verdict for docs/007 / C-012-2:** true only if the pager's unload calls `0xAB1EB0(lot, 0)` before the world
  removal, as `0xB04AF0` does (`0xB04B7D`, then `0xC65A20` at `0xB04BC0`). `0xB04AF0` itself is not usable as
  the unload: it first posts the terrain reload `0xC63840` (whole height map and paint read again, plus the
  optimizer free) [verified call order].
- Left behind after the node is freed [inferred, not read]: the lot's edge waypoints in the world graph, its
  marks in the water grid and footprint maps, and anything a later `LotTable_GetOrInsert` `0x62EAB0` creates
  for a lot that is gone (it inserts a default node on a miss, s3 docs/18): callers that still name a paged lot
  would grow the table again.

## 4. Sizes and MB moved out [inferred unless marked]

Paint, from the four worlds joined in docs/004 (one 4096 m map, 46 layers, 235,978 tile records, 38.6 MB decoded
[verified file]): about 148,000 records carry a 256-byte block (from the file size), the rest are uniform.

| Item | 2048 m (one town) | 4096 m (4 towns) | 8192 m (16 towns) |
|---|---|---|---|
| Paint blocks | ~9.5 MB | ~38 MB | ~150 MB |
| Paint block tables (layers x tile count x 4) | 46 x 64 KB = 3 MB | 46 x 256 KB = 12 MB | 48 MB at 46 layers, 67 MB at 64, **268 MB at 256** |
| World-builder mask (45,226 tiles at 4096 m [verified file]) | <1 MB | ~3 MB | ~11 MB |
| Height samples [verified] | 8.4 MB | 33.6 MB | 134 MB |
| Optimizer copy [verified] | 16.8 MB | 67.1 MB | 268.5 MB |
| Second height map during a water grid build [verified size] | 8.4 MB | 33.6 MB | 134 MB, transient |

Docs/012 row 17 (paint +240-480 MB at 8192 m) becomes 200-420 MB with this split, and row 15 (heights 134 MB)
becomes 403 MB with the optimizer copy.

| Move | 4096 m | 8192 m | Work |
|---|---|---|---|
| Paint tile pager (§1.4) | ~35 MB | ~140 MB | medium: 4 read entries, loader, free, reload; sidecar |
| Layer count rule in the world check (64 layers at most) | 0 | up to 200 MB against 256 layers | easy (a rule) |
| Optimizer copy released after each build pass, or built per cell | 67 MB | 268 MB | open: the gate at `0xC84C04` and the readers `0xC87C60..0xC88B30` are unread; the game's own free is `0xC24190` |
| Height tiles (§2.4) | 0-25 MB | 100-125 MB | hard, after the optimizer |
| Per-lot routing data with the lot (§3) | 12.5-27 MB per town not resident [verified s3 91] | same | one call in the pager's unload |

## 5. Kill criteria

1. O10 (paint on the render side only): killed by P1-P3.
2. Paint pager: skip at 4096 m (35 MB). At 8192 m drop it if the P0 terrain floor leaves the 800 MB line without
   it; if a count hook shows block table reads outside the nine class functions; if a chunk build waits more
   than 2 ms on tile faults; or if the save's P2 / P3 pass touches most tiles on every save (then the pager
   only moves the cost to the save).
3. Optimizer: drop the "release" form if `0xC84C04` runs on most terrain updates (a 268 MB copy per update is a
   hitch); then only the per-cell form is left.
4. Height tiles: stay a reserve unless the floor after the optimizer and paint work is still above about 450 MB
   (docs/012 R-b). Killed if the shape sample hook costs more than 1% of sim time, or if any H4 reader crosses a
   cell edge by more than the one shared row.
5. Routing: C-012-2 fails if the memory line after `0xAB1EB0(lot, 0)` on a test lot does not drop by about the
   lot's share, or if the table grows back while the lot is paged out (§3 last point).

## 6. Claims

| Id | Claim | Tag |
|---|---|---|
| V-015-1 | A paint layer is a per-tile table of 32-bit entries, uniform value or pointer to a 256-byte block | verified: `0xC21AE0`, `0xC21BC0`, `0xC22670`, `0xC21B60` |
| V-015-2 | Paint blocks and tables are written only by the two loaders | verified: callers of `0xC21BC0`, `0xC21C20`, `0xC21C70` |
| V-015-3 | The chunk builder reads paint layers on the CPU during play (P1-P3) | verified: callers of `0xC22360`, `0xC23800`, `0xC22EF0` up to `0xC845C0` |
| V-015-4 | Surface type queries use the terrain type map when `TerrainData+0xA8` is set | verified: `0xC2B580`, `0xC2A1F0`, `0xC2C4D0`, `0xC2C0D0` |
| V-015-5 | Routing and camera checks read world-builder layer 0, not paint | verified: `0xC6BAB0`, `0xC6BBC0`, `0xC22050` |
| V-015-6 | Paint and height savers run only from the "Save World" tool | verified: `0xC2C740` <- `0xC6B090` <- `0xC6CC40` <- `0x742E50` |
| V-015-7 | Height samples are one width x height x 2 allocation | verified: `0xAA8640` |
| V-015-8 | The optimizer copies the whole height map into an N x N x 4 block | verified: `0xC24220`, `0xC883E0`, `0xC88330` |
| V-015-9 | The water grid build loads a second height map | verified: `0xC2A370` at `0x672B19`; release unread |
| V-015-10 | Height-field cell shapes read the shared array through `0xC29C60` | verified: `0xC2A840`, vtable `0x107690C` |
| V-015-11 | Only `0x829D50` frees a lot's routing node outside load / save, and only `0xB04AF0` and `0xA48CC0` reach it | verified: caller lists of `0x62E420`, `0x829D50`, `0xAB1EB0` |
| I-015-1 | No code outside the paint class walks the layer vectors | inferred; check: count hook at the nine functions against a read watch on one block table |
| I-015-2 | `TerrainData+0xA8` is set in every world before live mode | inferred from the two set paths |
| I-015-3 | The optimizer copy stays allocated between a world init and the next terrain reload (corrected 2026-11-26: see §7 (s3 docs/360 §2-3): not allocated at world load) | inferred from the free sites; check: one memory line after load at 2048 m (16.8 MB block with that tag) |
| I-015-4 | Nothing writes world height samples in the game | inferred; H1-H9 are reads |
| I-015-5 | MB of §4 for 8192 m (16 x one town, layer count 46-256) | inferred |

## 7. Open

Items 1 and 2 are answered in sims3-modernization docs/360 (2026-11-26, static): the game loads terrain in
on-demand mode, so the height map and the optimizer copy are **not** allocated at world load (I-015-3 does not
hold for the game); they appear in edit modes, Edit Town, bulldoze and saves with dirty terrain, the game's own
unload `0xC638E0` frees both, and Build mode exit never calls it. H1, H6 and the MB tables below §2.4 need a
re-read against that doc.

1. Answered (s3 docs/360 §2, §3): the gate at `0xC84C04` runs in live mode about 1 s after terrain edits stop,
   only while the height map is loaded; readers are the kd-tree chunk builder `0xC26810` and the threshold
   search `0xC88B30`.
2. Answered (s3 docs/360 §2): `0xC6BCC0` posts the load only when the terrain dirty byte `world+0x46` is set
   and the map is not loaded, and unloads again after.
3. Whether resource 0x3D8632D0 is stored compressed in world packages (decides sidecar or direct reads).
4. `0xC26440` (P1 caller reached only indirectly) and the brush layer vector `+0x3C` users.
5. S3SS / S3PP hook check for the sites of §1.4 and §2.4.
