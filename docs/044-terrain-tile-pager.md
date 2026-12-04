# 044. Terrain tile pager: census, approach, packages (2026-11-26)

See also docs/071 (layered tile page-out: lots and Sims leave the tile first).

Rodney (2026-11-26): build the terrain tile pager and try to move it out of process; use another thread if
performance is a concern. Goal: EA's per-world terrain arrays (height samples, optimizer copy, and paint / blend
layers if they are the same kind) no longer need one contiguous in-process block for the whole live area. Only
tiles near the camera and the Sims stay resident; the rest lives in the out-of-process store (docs/025), fetched on
demand and prefetched by a worker thread.

Read for this doc: docs/040 (HS-1 sites, branch `research/hard-stops-engine-1126`), docs/041 §4-5 (tile pager
reserve), docs/025 (OOP store, protocol 2), docs/039 §2 (memory), docs/043 (per-square terrain costs, branch
`research/bare-squares-1126`), docs/015 §1-2 (paint and height reader census), sims3-modernization ("s3") docs/360
(optimizer copy lifetime). New disassembly this pass: capstone on Steam 1.67 `game-copy/bin/TS3W.exe` (s3 game
copy), every function of the optimizer class `0xC87C00..0xC88C00` and its outside callers. No Ghidra run (a game
chain was running), no game run.

Tags: **[verified]** read in this pass; **[verified NNN]** verified in that doc, not re-read; **[inferred]**;
**[open]**.

## 0. Verdict

- **The three arrays are not the same kind, and only one of them is a contiguous block in play.**
  - **Height samples** (N x N x 2, 134.3 MB at 8192 m) and the **optimizer copy** (N x N x 4, 268.5 MB) are *not
    allocated in plain live play*: the game loads every world in on-demand mode (load mode 1) and builds both only
    for Build mode terrain edits, Edit Town, bulldoze, saves with dirty terrain and the water grid build
    [verified s3 360 §2]. They are HS-1's transient contiguous peaks (docs/037, 040), not resident floor.
  - **Paint / blend layers** are resident in play, but they are not one block: one 32-bit table entry per 16 m
    tile per layer plus a separate 256-byte heap block per non-uniform tile [verified 015 §1.1]. They cost
    address space by count, not by contiguity. They are the largest *resident* terrain item at 8192 m (12-26 KB
    per 64 m square, about 200-420 MB at 8192 m [inferred 043 from 037]; docs/015 §4 estimated about 140 MB).
- **Chosen for the optimizer copy: (d) + (a).** The out-of-process host owns the whole copy and runs its
  whole-map consumers (the copy itself, the error pass, the threshold search); the game keeps only a tile cache
  for the two per-chunk loads of the chunk mesh build, filled from the host by a worker thread, with a
  synchronous fetch on a miss. The 268.5 MB block and its single contiguous request disappear; the game holds the
  tile budget (16 MB default, allocated in 1 MB pieces) and nothing contiguous above 1 MB. Exactness comes from a port of EA's whole-map
  functions proven bit-identical against EA's own bytes in an emulator (TP-1), and from redirecting two loads
  without touching EA's recursion code.
- **Kill criteria checked:**
  - Both per-chunk hot loads can be redirected exactly: each is a three-instruction `row table -> row 0 ->
    [row0 + idx*4]` sequence with the index in a register and dead scratch registers after it (§2.3) [verified].
    **Go.**
  - **The threshold search `0xC88B30` would break (a) alone:** it runs the triangle recursion over *every* chunk up
    to 16 times (a binary search on the error threshold, §2.2), so through a tile cache it pages the whole copy up
    to 16 times per call. That is why the whole-map consumers move to the host and only the per-chunk reads stay
    in process. With that split, no whole-map reader remains in the game. **Go.**
  - Per-access cost in the game: one integer division (or a reciprocal multiply), a table lookup and a tag check
    on a hit, against vanilla's stride-N random reads into a 268 MB array that miss the CPU cache on most
    accesses [inferred]. Chunk builds run only in the edit-mode states above, never in plain play. **Go**; T-3
    measures it.
- **Height samples (134.3 MB on demand): (a), a later package (TP-5).** About 12 hook sites plus height-field
  shapes that keep raw pointers into the array (s3 360 O1) and two s3 detours on the same path (`[HeightCache]`,
  `[TerrainGrave]`). After TP-1..TP-4 the HS-1 peak is 134.3 MB in one block instead of 402.8 MB in two.
- **Paint: tile pager of docs/015 §1.4 (TP-6), the in-play lever.** Read-only after load, four read entries,
  pages by distance. This is where "only tiles near the camera stay resident" buys address space in plain play.
- **Not chosen:** (b) a reserved, uncommitted flat range with a guard-page handler still reserves the whole
  268.5 MB range, and address space is the constraint, not commit: **no gain** unless the range is also smaller,
  which is (c). (c) A smaller live window with re-basing is already the design for region worlds: switch mode
  (one 2048 m region: 8.4 + 16.8 MB) and window mode (2 x 2 regions: 33.6 + 67.1 MB) (docs/022, 041 §5). It does
  nothing for a single 8192 m EA world (the strip world, block mode), which is what this pager is for.

## 1. Census: every reader and writer of each array

Columns: pattern (row-major scan, random point, region box), thread, how it can be redirected, cost.

### 1.1 Optimizer copy (N x N x 4: low word height, high word error) [verified this pass unless marked]

Object at `builder+0x68`: `+0x00` row-pointer table (row 0 = the block), `+0x04` threshold word, `+0x08` N,
`+0x0C` k (N = 2^k + 1), `+0x10` levels, `+0x14` output index vector (or null), `+0x18` / `+0x1C` counters,
`+0x20` chunks per side, `+0x24` chunk number, `+0x28` / `+0x2C` chunk origin, `+0x30` height scale (float),
`+0x34` byte.

| # | Site | Role | Pattern | Thread | Redirect | Cost |
|---|---|---|---|---|---|---|
| O1 | `0xC883E0` (callers `0xC2424A`, `0xC24FBA`) | sizes N, frees on resize (`0xC88437` / `0xC8843F`), allocates row table (`0xC8847A`) and **block (`0xC884A5`)**, builds row pointers, calls O2 | whole map | caller's: world init / update gate / load job (s3 360 §2; O3 there open) | **replace function** (detour at entry, `thiscall`, `ret 0x10`) | upload of the height rows to the host (134 MB in 256 KB calls, about 0.1 s [inferred from 025 §9.1]) + host build |
| O2 | `0xC88330` | copies `count` x `count` samples (stride from arg 2) into the low words, pads each row to N with its last sample, copies row `count - 1` into rows `count..N-1` (`memcpy` `0xF7E8A6`), calls O3 | row-major scan, writes | same | moves into the host with O1 (port, TP-1) | host |
| O3 | `0xC87C60` | error pass: clears every high word (`0xC87C90..0xC87C9E`), local midpoint errors per row, then (only when byte `[0x118454C]` is set) a max-propagation over k levels | whole map, multi-level | same | moves into the host (port, TP-1); the flag byte is read in the game and sent | host |
| O4 | `0xC88590` load at **`0xC885B9..0xC885C2`** | triangle recursion: error word of the midpoint `(l + r) / 2`, compared with `[+0x04]`; pushes indices into `[+0x14]` when set | region box (one chunk) | chunk build (`0xC26810` from `0xC84090` / `0xC274A0`) | **redirect the load**: 9 bytes `mov edx,[esi]` / `mov ecx,[edx]` / `mov dx,[ecx+edi*4+2]` -> `call` stub + 4 `nop`; in `edi` = index, `esi` = this; out `dx`; `ecx`, `edx` dead after (next use `0xC885B0` / `0xC885DE` / `0xC885FE` reload them) | stub per access |
| O5 | `0xC88690` load at **`0xC88806..0xC8880E`** | vertex heights: low word of each collected index, times `[+0x30]` | region box (the same chunk's vertices) | chunk build | **redirect the load**: 8 bytes `mov ecx,[eax]` / `mov edx,[ecx]` / `movzx ecx,word [edx+ebx*4]` -> `call` stub + 3 `nop`; in `ebx` = index, `eax` = this (kept, read at `0xC88817`); out `ecx`; `edx` dead; `xmm0` live across (stub must keep XMM) | stub per access |
| O6 | `0xC888F0` | chunk corners from `[+0x20]`, `[+0x24]`, N; four calls of O4 | index arithmetic only, no copy access | chunk build, threshold search | none needed | - |
| O7 | `0xC889C0` (one caller `0xC2698B`) | triangle list of one chunk: O6 twice (count, then fill `[+0x14]`), clears `[+0x14]`, then O5 | drives O4 / O5 | chunk build | none needed | - |
| O8 | `0xC88AB0` (one caller, O9) | runs O6 over **every chunk**, sums counts, stops early past a per-chunk cap | **whole map** | threshold search | moves into the host with O9 | - |
| O9 | **`0xC88B30`** (callers `0xC242CB`, `0xC24322`, `0xC24364`, `0xC24F39`) | binary search (at most 16 rounds) for the error threshold that fits a triangle budget; returns it as float; leaves `[+0x04]`, `[+0x10]`, `[+0x18]`, `[+0x1C]`, `[+0x20]`, `[+0x24]`, `[+0x28]`, `[+0x2C]` set | **whole map, up to 16 times** | after each copy build, update `0xC85182` / `0xC851D2`, rebuild `0xC605F0` [verified s3 360] | **replace function**; host runs the port and returns the threshold and the field values | one call |
| O10 | `0xC87C30` (callers `0xC24197` jmp from unload `0xC24190`, `0xC2585E` teardown) | frees block (`0xC87C3F`) and row table (`0xC87C47`), zeroes N | - | unload job | **replace function**: our sentinel -> drop our state and tell the host; else original | - |
| O11 | `0xC87C10` (caller `0xC260D0`), `0xC87C00` (caller `0xC2682C`) | constructor zeroing / a sub-object init at `+0x08` of another object | no copy access | - | none | - |
| O12 | `0xC26810` | reads `optimizer+8` (N) at `0xC268D1` only; the other `+0x68` uses in it are a vtable slot of another object (`0xC26CF4`) | - | chunk build | none (N stays real) | - |
| O13 | `0xC24260`, `0xC24330` | test the optimizer pointer, call O9 | - | - | none | - |

- Outside callers into `0xC87C00..0xC88C00` (rel32 scan of `.text`): exactly the list above plus `0xC88BF0`, a
  different function after the class (callers `0xB603CA`, `0xC0B0CA`, `0xC88FC4`) [verified]. No immediate
  reference to any class function. A reader that walks the row table by hand outside the class was not searched
  across the whole image [inferred none; s3 360 §3 found none on the camera, routing and save paths].
- So after the patches, **the copy's slots are read in the game only at O4 and O5**, and both read inside the
  chunk box of `[+0x20]` / `[+0x24]` [verified O6 arithmetic: corners at `(cs*cx, cs*cz)` with
  `cs = (N - 1) / chunks`, midpoints only between them].

### 1.2 Height samples (N x N x 2, on demand) [verified 015 §2.2 / s3 360 unless marked]

| # | Reader | Pattern | Thread | Redirect | Note |
|---|---|---|---|---|---|
| H1 | height-field cell shapes `0xC2A840` (callers `0xC2EECB`, `0xC8334A`, `0xC84460` [verified]): base + cell offset + stride, sampled through `0xC29C60` (vtable slot `0x1076934`); clone `0xC2AAF0` | random point inside a cell | sim (rays: routing, script height, camera, picking) | virtual slot + clone | shapes keep raw pointers, freed array not swapped (s3 360 O1); s3 detours `0xC2A570`, `0xC2A840` |
| H2 | bilinear `0xC29EE0` | random point (4 samples); the water build sweeps the whole map | sim / load | replace function | |
| H3 | height-field chunk mesh `0xC24380` | region box (every second sample of a cell) | main | getter call site + stride | |
| H4 | normal / light maps `0xC245D0`, `0xC28140`, `0xC25C30` | region box | main | getter call sites | |
| H5 | accessors `0xAA83D0` (kd-tree builder `0xC87420`), `0xAA8410` | 1 / 4 samples, chunk-local | main | replace functions | |
| H6 | optimizer copy (O1 above) | row-major, whole map | - | **solved by TP-3**: the upload reads it once | |
| H7 | water grid's private height map `0xC2A370` (`0x672B19`), released at `0x673222` | whole map, transient | load / rebuild | own package (TP-7) | 134.3 MB more at 8192 m |
| H8 | saver `0xAA8360` | whole array | "Save World" tool only | none needed in the game | |
| H9 | loader `0xAA8640` alloc `0xAA86FB` (null-checked), free `0xAA87ED` | whole array | load job | load into tiles | |

### 1.3 Paint and blend layers (resident) [verified 015 §1.2]

Nine reader functions P1-P9 of one class: rect copies `0xC22360` / `0xC22390`, presence `0xC23800` /
`0xC23820`, triangle test `0xC22EF0`, point reads `0xC21FF0` / `0xC22050`, savers, loaders, free. Writers only in
the loaders: read-only after load. Thread: main (chunk build), sim (save, lot change, P5 routing points). Pattern:
region boxes near the camera (P1-P3, P6), random points (P5, world-builder vector, small, stays resident).

### 1.4 Other terrain users named in the request

| Item | What it is | Array? | Verdict |
|---|---|---|---|
| Cell builders `0xC8035E`, `0xC83D70` | inside the stored-data path `0xC83D00` (callers `0xC84AF2`, `0xC84F84`, `0xC852B1`): build a resource key from the cell's x / y (`[esi+4]`, `[esi+8]`), type `0xAE39399F`, and load it through the resource manager (`0xC7EDB0`, `0x4AFD20`) [verified] | no: per-cell resources, cached by EA's resource cache | not part of this pager; residency is G-481 (docs/043) |
| Water | H7 (transient second height map), water grid `0x6729D0` | yes, transient | TP-7 |
| Routing | route planner reads heights through H1 rays only when the map is loaded; otherwise stored kd-tree shapes [inferred s3 360 §8] | no in play | exactness check in TP-4 |
| Picking | terrain rays `0xC2A570`, `0xC2A6D0` -> H1 | no in play | exactness check in TP-4 |
| Paint load | loaders P8 (`0xC238E0`, `0xC23CB0`), reload job `0xC62AC0` | per-tile blocks | TP-6 |

## 2. The approach in detail

### 2.1 Address-space math (8192 m; per 64 m square from docs/043)

| Item | Per 64 m square | 8192 m vanilla | With TP-1..TP-4 | With TP-5 | With TP-6 |
|---|---|---|---|---|---|
| Optimizer copy (HS-1 paths only) | 16 KB | **268.5 MB, one block** | tile budget, default 16 MB in 1 MB pieces; nothing larger | same | same |
| Height samples (HS-1 paths only) | 8 KB | 134.3 MB, one block | 134.3 MB, one block | tile budget 8-34 MB [inferred 015 §2.4] | same |
| Water build second map (transient) | 8 KB | 134.3 MB | 134.3 MB | 134.3 MB (TP-7) | same |
| Paint / blend (resident) | 12-26 KB | 200-420 MB [inferred 043] | same | same | resident set near the camera, about 11-29 MB per 2048 m of view [inferred 043] |
| **HS-1 peak, two blocks** | | **402.8 MB** (537 with water) | **150 MB** (284 with water) | **24-50 MB** + water | |
| Largest single request | | 268.5 MB | 134.3 MB | 134.3 MB (water) until TP-7 | |

- Against docs/039 §2.2: the 8192 m content budget is 262-1,112 MB and the save low point has about a 400 MB
  margin. TP-1..TP-4 take 252 MB off every HS-1 moment, including the dirty-terrain save, which is the peak to plan
  for (s3 360 §8).
- The channel view is 2 MB and already mapped when any Apex service is on (docs/025 §4.1); the host memory
  (268.5 MB plus a copy of the heights, 134 MB) is 64-bit and outside the constraint.

### 2.2 Why the threshold search must leave the game

`0xC88B30` sets `[+0x20]` = chunks per side and searches `[+0x04]` between 0 and 0xFFFF; each round calls
`0xC88AB0`, which runs `0xC888F0` (four recursions of O4) for every chunk (`(N / chunks)^2` iterations at
`0xC88ACB`) and stops early when a chunk passes the cap (argument 3). At low thresholds the recursion touches most
midpoints. Through a 16 MB tile cache that is the whole 268.5 MB pulled up to 16 times per call: seconds of IPC on
the calling thread. In the host it is the same code over a flat 64-bit array.

### 2.3 Redirected loads (exact by construction)

The game keeps running EA's own O6 / O7 recursion and vertex code; only the two loads change. The stub returns the
same 16-bit word the vanilla load would return, given a tile cache filled with the host's copy, so the triangle
lists and vertex heights are identical if and only if the host's copy is identical. That one condition is what
TP-1 proves: the host port of O2 + O3 (and O8 / O9) against EA's bytes run in an emulator on synthetic height maps.

Stub contract: O4 in `edi`, out `dx`, may clobber `ecx` / `edx`, keeps everything else and the flags are dead
(`cmp` follows). O5 in `ebx`, out `ecx` zero-extended, may clobber `edx`, keeps `eax` and **all XMM registers**
(`xmm0` is live across the site).

### 2.4 Tile cache and threads

- Tile = 64 x 64 slots x 4 bytes = 16 KB, key `(tz, tx)`; lookup table `(N / 64 + 1)^2` entries (66 KB at
  8192 m). Fixed pool of slots allocated once per build (budget / 16 KB, in 1 MB pieces), so eviction reuses memory and nothing
  big is allocated during play.
- Hit path (lock-free): table entry -> slot, read the word, re-check the slot's tag; a mismatch (evicted and
  refilled meanwhile) goes to the slow path. Writers clear the tag before refilling and set it after (x86 store
  order).
- Miss: synchronous fetch from the host on the calling thread (counter `tpMiss`, latency histogram), insert,
  evict least recently used.
- Prefetch worker: driven by the camera position and the selected / household Sims' positions (read on the main
  thread into a small shared ring), it fetches the tiles of the chunks around them in batches (16 tiles per
  256 KB call).
- Host loss mid-build: the copy cannot be served, so the game stands down to vanilla: the original `0xC883E0` is
  called on the still-loaded height map (EA's own allocation), and the stubs switch to the vanilla row 0. This is
  vanilla behaviour, not an Atlas fallback path (docs/025 §6.1).

### 2.5 Household rule

The pager changes no Sim state and no result: every reader sees bit-identical values (§2.3), so household Sims see
vanilla terrain results. Prefetch priority is the only place Sims appear: household and selected Sims' positions
are prefetch sources, never skipped.

## 3. Packages and handoffs

Wall-clock for Claude with agents and Rodney's help. Game jobs listed separately.

| Package | Content | Effort | Game jobs | Depends on | Status |
|---|---|---|---|---|---|
| **TP-0** | this doc: census, approach, math | done | 0 | - | **done** |
| **TP-1** | exactness core: portable C++ port of O2, O3, O6/O4 (count mode), O8, O9 (`native/atlas/terrainopt.h`), and an emulator oracle that runs EA's own bytes from the game copy on synthetic height maps and compares every slot and every threshold | 1-2 h | 0 | - | see §5 |
| TP-2 | host side: tile store ops in `atlas-oop.dll` (protocol 3): `OptBegin` (N, k, count, flag, scale, generation), `OptPut` (rows), `OptBuild`, `OptTiles` (up to 16 tiles per call), `OptThreshold` (O9 arguments -> threshold + fields), `OptEnd`; counters in `Drain` | 45-60 min | 0 | TP-1 | |
| TP-3 | game side: `[Terrain] TilePager=0` in `atlas.ini`, detours O1 / O9 / O10, load patches O4 / O5, tile cache, prefetch worker, sync miss with counter, stand-down to vanilla on host loss, drop everything on unload and quit, light-key log lines, shape checks (N, k, chunk box), install through main's install gate (`tools/atlas-oop-install.ts`); offline self-check: synthetic maps through the stub path vs the flat array | 1.5-2 h | 0 | TP-2 | |
| TP-4 | queue on the s3 branch from `feature/atlas-main3-queues-1126`, dry-run only: 8192 m strip world and 2048 m world, pager on vs off, largest free block, misses, fetch latency, frame / tick p99, exactness compare (pick, routing, terrain height at fixed points, chunk triangle counts) | 30-45 min | 4-6 (when run) | TP-3 | |
| TP-5 | height samples in tiles (H1-H5, H9) | 3-5 h | 2-3 | TP-4 result; s3 360 O1 | **built** (§9.7), with the guard (§9.6); queue dry-run only |
| TP-6 | paint tile pager (docs/015 §1.4) | 3-4 h | 2-3 | sidecar of resource 0x3D8632D0 | **built** (§8.7), queue dry-run only |
| TP-7 | water grid second height map (H7): build from the host or tiles | 1-2 h | 1-2 | TP-5 | **done by TP-5** (§9.8): paged by the same sites |

**Handoff rule:** each package ends with a commit, a status line in §5 and the next package's first step. A new
agent resumes from §5.

## 4. Tests

- **Offline (TP-1, TP-3):** synthetic height maps (flat, ramp, random, ridge, spikes at tile seams, sizes
  `count` in {2, 3, 16, 17, 33, 100, 129, 257, 513}, flag byte 0 and 1): emulator(EA bytes) == port for every slot,
  and for O9 the threshold and every field; then the stub path through the tile cache == the flat array for every
  index, with a cache budget smaller than the map so eviction runs.
- **Game (TP-4, dry run only today):** T-1 8192 m strip: Edit Town entry and one bulldoze, pager off vs on:
  largest free block before / at the peak, `tpMiss`, fetch latency p50 / p99, frame p99 during the chunk rebuild;
  T-2 the same on the 2048 m world (no regression where HS-1 is harmless); T-3 exactness: chunk triangle counts per
  chunk and terrain heights / picks / route lengths at fixed points, on vs off.

## 5. Status and handoff

- 2026-11-26: TP-0 written.
- 2026-11-26: **TP-1 built.** `native/atlas/terrainopt.h` (our implementation of the copy, error pass, chunk
  recursion count and threshold search; shape check `k` 2..14, `count <= N`), `tools/selftest/terrainopt/`
  (`driver.cpp`, `build.cmd`, `oracle.py`). The oracle runs EA's own `0xC88330` (with `0xC87C60`) and `0xC88B30`
  from the Steam 1.67 game copy in Unicorn and compares: **108 / 108 cases bit-identical** (counts 5..513, six
  height patterns incl. full 16-bit random and spikes on 64-sample seams, flag 0 and 1, padded strides, chunk sizes
  4..256, budgets 10..2^30, caps 50 / 15000 / 35000; every slot and every field) [verified]. Mutation check: one
  flipped diagonal sign fails 20 / 96 [verified]. Run: `tools/selftest/terrainopt/build.cmd`, then
  `python oracle.py <TS3W.exe> out\driver.exe` (about 10 s). Chunk size the game passes: 256 at all four callers
  (`0xC242C5`, `0xC2431C`, `0xC2435E`, `0xC24F33`), per-chunk caps 15000 / 35000 [verified] (G-488 closed). Not covered:
  sizes above 513 (same code path, levels only deeper) [inferred exact]. Next: TP-2.
- 2026-11-26: **TP-2 built.** Protocol 3 (`atlas_oop.h`): ops 9-15 `TerBegin`, `TerPut`, `TerBuild`, `TerStatus`,
  `TerTiles` (up to 16 tiles of 64 x 64 x 4 bytes per call, zeros past the grid edge), `TerThreshold`, `TerEnd`;
  `native/atlas-oop/terrain.inl` (included by `plugin.cpp`): one copy at a time keyed by the game's generation,
  build and threshold search on a terrain thread of the plugin (both take about 1 s at 8192 m, longer than the
  client's 500 ms call timeout, so they are jobs the client polls), heights dropped after the build, Forget-all
  (world quit) and `TerEnd` free everything. Checks in `native/atlas-oop/test/unit.cpp`: N 513 rows in, every tile
  equal to `terrainopt.h`'s grid, threshold and every field equal, stale generation / missing rows / bad sizing /
  bad chunk size refused, End and Forget-all free (`hostMb` 0): **87 / 87 checks pass** [verified, unit.exe only;
  the Apex-host round trip of `run.ps1` needs an Apex checkout and was not run]. Host timing, synthetic rolling
  terrain, Release x64, this machine with a game chain running: N 2049 build 52 ms + threshold 57 ms; **N 8193
  build 879 ms + threshold 1,026 ms** [measured, noisy] (`driver.exe --bench <count>`). Next: TP-3 (game side).
- 2026-11-26: **stopped at the TP-2 / TP-3 boundary** (clean: TP-1 and TP-2 are committed, checked offline, and
  change nothing in the game; `atlas.asi` is untouched apart from the shared protocol header). TP-3 handoff below.

#### TP-3 handoff (game side, `native/atlas/terrainpager.cpp`, new; built into `atlas.asi`)

Start here: this section, §1.1, §2.3-2.4, `native/atlas/terrainopt.h`, `native/atlas-oop/terrain.inl`
(the ops), `native/atlas/oop.cpp` (`Call`, `HostLost`, the gate), `native/atlas/world8192.cpp` near line 364 (the
expected-bytes patch helper), `native/atlas/atlas.cpp` (`AtlasPatchesApply`: patches held until the store arms).

1. **Switch and gate.** `[Terrain] TilePager=0` in `atlas.ini`. It needs the region store armed (`[PagedLots]
   Oop=1`, docs/025 §6.1, no fallback): with the store off or stood down, one line `terrain pager: off (needs the
   region store)` and nothing is patched. Patches go in from `AtlasPatchesApply` (sim thread, world load start).
   Before writing, check s3 `node tools/hook-sites.ts --check` and Apex `origin/main` for the five sites (docs/040
   §3 found none in Apex 4.1.2; s3 360 §6 none in docs/68).
2. **Sites, expected bytes [verified this pass, Steam 1.67]:**
   - O1 `0xC883E0` `f3 0f 10 44 24 10` (`movss xmm0,[esp+0x10]`, 6 bytes) -> `jmp` to our replacement, 1 `nop`;
     trampoline for the stand-down = those 6 bytes + `jmp 0xC883E6`.
   - O9 `0xC88B30` `8b 44 24 08 81 ec d0 00 00 00` (10 bytes) -> `jmp`; trampoline 10 bytes + `jmp 0xC88B3A`.
   - O10 `0xC87C30` `53 56 8b f1 8b 06` (6 bytes) -> `jmp`; trampoline + `jmp 0xC87C36`. EA's version frees
     `[[esi]]` and `[esi]`, then zeroes `[+0x00]`, `[+0x14]`, `[+0x10]`, byte `[+0x34]`, `[+0x08]`; ours does the
     same field writes for our sentinel.
   - O4 `0xC885B9` `8b 16 8b 0a 66 8b 54 b9 02` (9 bytes) -> `call stubE` + 4 `nop`.
   - O5 `0xC88806` `8b 08 8b 11 0f b7 0c 9a` (8 bytes) -> `call stubH` + 3 `nop`.
3. **O1 replacement** (`__thiscall`, 4 args, `ret 0x10`): arg1 height pointer, arg2 row stride in bytes, arg3 =
   samples - 1, arg4 float scale. Do exactly EA's field writes: `[+0x30]` = scale, `[+0x0C]` = k (from
   `topt::size_for(arg3)`), count = arg3 + 1; if N changed, release the old copy (EA's or ours) and set `[+0x08]` = N.
   Shape check (`topt::shape_ok`, store armed, not host-lost), else jump to the trampoline (vanilla). Then: new
   generation; `TerBegin`; `TerPut` the rows (`count * 2` bytes each, from arg1 + z * arg2, 15 rows per call at
   8193); `TerBuild`; poll `TerStatus` every 5 ms until ready (host time about 0.9 s at 8192 m, TP-2; vanilla does
   the same work on this thread). `[+0x00]` = our sentinel row table: a 4-byte table whose entry 0 points at a
   `PAGE_NOACCESS` page, so a reader we missed faults at a known address instead of reading garbage (log it with
   the faulting EIP). Failure or timeout at any step: `TerEnd`, then the trampoline (EA's own allocation, from the
   still-loaded height map), and the stubs read the vanilla row 0 for this copy (counter `tpStandDown`).
4. **O9 replacement** (`__thiscall`, 3 args, `ret 0xC`, float in `st(0)`): vanilla object -> trampoline. The four
   callers push `edx` (15000 or 35000), then `0x100`, then `eax`, so arg1 = triangle budget (`eax`), arg2 = chunk
   size 256, arg3 = per-chunk cap 15000 / 35000 [verified `0xC242C1..0xC242CB` and the three others]. Ours:
   `TerThreshold` with a new seq, poll `TerStatus` until `thrSeq` matches (about 1 s at 8192 m), write `[+0x04]`
   (word), `[+0x10]`, `[+0x18]`, `[+0x1C]`, `[+0x20]`, `[+0x24]`, `[+0x28]`, `[+0x2C]` from `AoTerThr`, return
   `(float)thr`.
5. **Stubs** (naked asm). stubE: in `edi` index, `esi` this; out `dx`; keep `eax`, `ebx`, `ebp`, `esi`, `edi`;
   `ecx`, `edx`, flags free. stubH: in `ebx` index, `eax` this; out `ecx` zero-extended; keep `eax`, `ebx`, `esi`,
   `edi`, `ebp` and **every XMM register**; `edx` free. Vanilla object (row table not our sentinel): the original
   three loads. Ours: `z = idx / N`, `x = idx - z * N`, `slot = tbl[(z >> 6) * tw + (x >> 6)]`, read, re-check the
   slot tag; miss or tag change -> slow path (save all GPRs and XMM, call C).
6. **Cache** (§2.4): 1,024 slots x 16 KB = 16 MB (`[Terrain] TileBudgetMb=16`), `VirtualAlloc` in 1 MB pieces,
   tags in the seqlock order of §2.4, clock eviction on the reader's thread only. Lookup table `tw * tw` entries.
7. **Fetch.** Apex's channel has 8 slots claimed atomically; any thread may call, `Busy` only when all 8 are taken
   (`oop_channel.h` `OopCall`) [verified in the s3 Apex fork copy]. So the sync miss calls `TerTiles` directly on
   the reader's thread (one call, 16-256 KB, tens of us; counter `tpMiss`, latency histogram). A call over 500 ms
   is a host loss for every Apex service, which is why builds and searches are polled jobs. On the first miss in a
   chunk, fetch the whole chunk box (`[+0x28]` / `[+0x2C]` + 256 vertices = 5 x 5 tiles, two calls).
8. **Prefetch worker** (own thread): every 100 ms while a copy is live, the chunks around the camera and the
   selected / household Sims (positions read on the main thread into a small ring; rings.cpp reads the camera) ->
   tiles not resident -> `TerTiles` in batches of 16. Household Sims are prefetch sources, never skipped (§2.5).
9. **Leaks and reset:** O10, world quit (`OopWorldQuit`) and host loss drop the cache, the table and the sentinel
   and send `TerEnd` (the plugin also frees on Forget-all). Counters `tpTiles`, `tpMiss`, `tpHit` (sampled),
   `tpFetchUs` p50 / p99, `tpBuildMs`, `tpThrMs`, `tpStandDown`; light-key lines: on, build, threshold,
   stand-down, sentinel fault, quit.
10. **Offline self-check** (x86 test exe, like `native/atlas-oop/test`): synthetic maps -> `topt::build` as the
    fake host -> the cache with a budget smaller than the map -> stubE / stubH called through inline asm with the
    registers set, for every index of every chunk box, compared with the flat array; kept registers and XMM checked
    after each call; a second thread evicting meanwhile.
11. **Install:** protocol 3 means `atlas.asi` and `atlas-oop.dll` must come from the same build (Hello refuses a
    mismatch, D4); `tools/atlas-oop-install.ts` already installs both. Any other branch that touches
    `atlas_oop.h` must rebase onto the protocol 3 header.

Effort for TP-3: 1.5-2 h build plus the self-check; the TP-4 queue 30-45 min after it (§3).

- 2026-11-26 (second session): rebased onto Atlas main `d0be788` (internal-call fix, `AtlasNative.Groups`), clean.
  Versions bumped for protocol 3: `kAtlasOopPluginVersion` 2, `OOP_CLIENT_VERSION` 2, start-line `oop=2` (queues
  that read back `oop=1` must be repinned at merge), new start-line integer `tiles=1`.
- 2026-11-26: **TP-3 built.** `native/atlas/terrainpager.cpp` in `atlas.asi`, registered as install
  `terrain-pager` (`AtlasPatchRegister`: with `[PagedLots] Oop=1` it goes in only when the store's gate arms; with
  Oop=0 it logs `off: needs the region store` and patches nothing). `[Terrain] TilePager=0`, `TileBudgetMb=16`,
  `Verbose=0` in `atlas.ini`. As in the handoff, with these choices:
  - all five sites' bytes are compared before any write; loads are written first, entries last; a failed write
    restores every site;
  - O1 builds in the host on the calling thread (Begin retried up to 2 s while the host finishes an old search, rows
    15 per call, Build polled every 5 ms up to 30 s); an earlier EA block of the same object is freed with EA's
    delete `0x4E3F70`; only one object is ours at a time (a second one is served by EA's code, counted `vanilla`);
  - **rollback** (Begin / Put / Build / threshold / fetch failure, store not armed, or a box that will not stay
    resident): our side is dropped, `TerEnd` sent, `rows` and `N` cleared, then EA's own `0xC883E0` (trampoline) builds
    the copy in process from the saved height map arguments; the object is vanilla from then on and every site
    serves it through EA's code;
  - reads: shared SRW lock, table lookup, clock `used` bit; a miss fetches the whole chunk box (`[+0x28]`,
    `[+0x2C]`, `[+0x20]` as `0xC888F0` leaves them) on the reader's thread; tiles a reader asked for start `used`,
    prefetched ones not (first to go);
  - prefetch thread every 100 ms: chunk boxes around the rings' viewer points (`AtlasRingsViewers`, new in
    rings.cpp: camera target, household and selected Sims, square centres) and around the last 8 missed chunks,
    at most half the cache per pass; shortcut: 1 m per vertex;
  - sentinel: `[+0x00]` points at a table whose entry 0 is a 64 KB `PAGE_NOACCESS` range; a vectored handler logs
    `SENTINEL FAULT ... eip` (first 5) and counts it, then lets the fault go on as EA's null read would;
  - world quit (`AtlasOopWorldQuit` calls `AtlasTilePagerWorldQuit` first) and O10 drop the cache and send `TerEnd`;
  - log lines `atlas:tiles`: `on` / `off` / `SKIP`, `build gen G: N n count c flag f: upload U ms, host build H ms,
    total T ms`, `threshold ...` (first 5, or all with Verbose=1), `rollback ...`, `SENTINEL FAULT ...`, and
    `summary (why): hits, misses, tiles (prefetched), calls, evicted, fetch p50 / p99 / worst us, builds (upload,
    host build, total ms), thresholds (ms), rollbacks, vanilla copies, sentinel faults` at every drop.
  - **Self-check** `native/atlas/test-tiles/` (`build.cmd`, x86): fake store host and fake EA functions with EA's
    semantics, N 1025, cache 1 MB (64 slots against 289 tiles): every index of all 16 chunk boxes through both
    stubs with registers and `xmm0` / `xmm7` checked, a second reader thread meanwhile, threshold and every field,
    the sentinel fault, rollback on a failed fetch (values stay exact, then the vanilla object through the stubs and
    EA's threshold), rebuild then free, Begin refused (Edit Town keeps working on EA's copy), store not armed, shape
    refusal, world quit, trampoline and call encoding: **23 / 23 checks pass, 0 wrong words in about 2.2 M reads,
    0 register faults** [verified offline]. Not run in the game. `atlas.asi` builds clean with `/W4 /WX`.
  - Not done: Steam 1.67 only (EA 1.69 sites not mapped, docs/034); host-loss rollback reads the saved height
    pointer, valid while the copy exists because EA frees both in one unload job [inferred, s3 360 §4]; the
    `+0x34` byte can differ from vanilla after a failed first build (EA's resize clears it) [inferred harmless: no
    reader found in the class]. Next: TP-4 queue.
- 2026-11-26: **TP-4 queue prepared, dry-run only.** Threshold hash added (`10f9afe`): every `0xC88B30` result
  (arguments and every field it leaves) folds into an FNV-1a hash in call order, logged as `atlas:tiles threshold #n
  ... hash` and `atlas:tiles thresholds (why): N calls, hash H`; `[Terrain] TilePager=2` hooks only `0xC88B30` and
  keeps EA's copy in process (the off arm). Self-check 24/24, host path and EA path fold equal hashes. sims3-modernization
  branch `feature/atlas-tile-pager-queue-1126` (`3b40a6de9`, from `84a9850c6` plus the HS-1 queue commits): queue
  `atlas-tile-pager-1126`, repro `atlas-tp-strip-8192` (HS-1 T1a steps, mem marks `tp-*`, `AtlasNative.Groups` oop
  wait before the first `reflect_call`, optimizer field reads), jobs off (TilePager=2) then on (TilePager=1) on one
  pinned build `game-copy/atlas-tp1126/` (atlas.asi `35a122ae...`, atlas-oop.dll protocol 3 `a6cbaa3e...`, which the
  chain must put into Bin state apex-oop-atlas instead of the atlas-main5 dll). Read: equal hash and count = exact;
  big= at `tp-edittown` / `tp-bulldozed` about 250 MB higher on the on arm = the copy left the process.
- 2026-11-27: **TP-6 built** (paint pager, protocol 4, §8.7) and its queue pair added (§8.8). Next: TP-5 census (§9).
- 2026-11-27: **TP-5 census** (§9): H1 redirect is one vtable slot plus a shape side table; build only if TP-4's
  on arm still lacks room at `tp-edittown`; TP-7 may go first.
- 2026-11-27: **TP-5 built** (§9.7: section + bands, 17 call sites and 2 vtable slots, no host) with
  the EA fix `HeightShapeGuard` (§9.6); TP-7 is covered by it (§9.8). Offline: 96 / 96, oracle 1,000 / 1,000.
- 2026-11-27: branch rebased onto Atlas main 953ffc8 (0.3.13); the branch build is **0.3.14** (start line `... seed= born= tiles=1 paint=1 heights=1`), script half = main, mod set `atlas-main8`. After the rebase: test-tiles 24 / 24, test-paint 24 / 24, test-heights 96 / 96, `atlas.asi` and `atlas-oop.dll` clean.

## 6. Claims

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-044-1 | The copy's slots are read in the game only at `0xC885BD` (error word) and `0xC8880A` (height); written only by `0xC88330` and `0xC87C60` | disassembly of `0xC87C00..0xC88C00`; rel32 scan of all outside callers | verified (class range + callers); whole-image hand walk of the row table not excluded |
| V-044-2 | `0xC88B30` runs the triangle recursion over every chunk up to 16 times | `0xC88B70..0xC88BCF` (16-round loop), `0xC88AB0` chunk loop | verified |
| V-044-3 | Registers `ecx` / `edx` are dead after the O4 load; `edx` is dead after the O5 load and `eax` / `xmm0` are live | `0xC885B0..0xC885FE`, `0xC88806..0xC88847` | verified |
| V-044-4 | `0xC26810` reads only N from the optimizer | `0xC268CE..0xC268D1`; other `+0x68` uses are a vtable slot of another object | verified |
| V-044-5 | `0xC83D70` / `0xC8035E` are per-cell resource loads (type `0xAE39399F`), not array readers | `0xC83D50..0xC83DA2`, `0xC80330..0xC80364` | verified |
| I-044-1 | Neither the height map nor the copy exists in plain live play | s3 360 §2 (load mode 1) | verified there, not re-read |
| I-044-2 | The stub costs less per access than vanilla's cache misses | stride-N reads into a 268 MB array | inferred, T-1 |
| I-044-3 | The host build plus upload takes about as long as EA's in-process build | host build 879 ms and threshold 1,026 ms at N 8193 [measured, noisy]; upload about 0.1 s from 025 §9.1; EA's in-process time not measured | inferred, T-1 |
| V-044-6 | Our copy, error pass and threshold search equal EA's bit for bit on 108 synthetic cases up to N 513 | TP-1 oracle (EA bytes in Unicorn) | verified offline; sizes above 513 inferred |
| V-044-7 | Apex's channel lets any thread call; `Busy` only when all 8 slots are claimed; a timeout latches host loss | s3 Apex fork `oop_channel.h` `OopCall`, Atlas `oop.cpp` `Call` | verified (fork copy, not Apex `origin/main`) |
| V-044-8 | P2's core `0xC23580` and the saver core `0xC22770` free an all-zero block with EA's delete and set its entry to 0 | `0xC23703..0xC23728`, `0xC2282D..0xC22862` | verified |
| V-044-9 | The paint pager's footprints cover every block byte EA's P1-P4 read, and paged and resident maps give equal outputs | `paint_oracle.py`, 800 calls, EA bytes in Unicorn | verified offline (synthetic 512 m map) |
| V-044-10 | EA's P3 reads at most about 1 m outside the triangle's bounding box | brute force over the oracle's P3 calls: at most 0.50 m | verified on that sample |

## 7. Open

- G-486: thread of the load job and the chunk builds that reach O4 / O5 (s3 360 O3); the tile cache is built for
  more than one reader thread either way.
- G-487: value of the flag byte `[0x118454C]` in the game (the error pass's second phase); TP-1 covers both values.
- G-488: closed by TP-1: chunk size 256 vertices (32 chunks per side at 8192 m; a chunk box spans 5 x 5 tiles of 64).
- G-481 (docs/043): residency of the per-cell terrain resources.
- G-489 (TP-6): does EA's paint loader `0xC238E0` run after the store's gate arms (world load start, sim thread)? If it
  runs first, the map is loaded vanilla and nothing is paged that world (the on arm's `atlas:paint load gen` line
  decides; no fix built until it is known).
- G-490 (TP-6): how many P4 point reads the type map build `0xC2C0D0` makes at load (one per metre or per cell), and
  so how much the read-ahead has to cover.

## 8. TP-6 paint pager: phase 0 census (2026-11-26)

Static, Steam 1.67 game copy (Capstone over the nine class functions of docs/015 §1.2 and their callers). Verdict:
**exact-redirectable, go for the build**, with one condition (8.4, the allocator).

### 8.1 Data and every access [verified unless marked]

- A tile is 16 x 16 m. A layer is `{block table, count}`; entry `<= 0xFF` = uniform weight, else a pointer to a
  256-byte block (one byte per metre, row-major within the tile). Index `(z >> 4) * [obj+0x10] + (x >> 4)`
  (`0xC21AFE..0xC21B0E`). Paint vector `obj+0x1C`, world-builder (mask) `obj+0x2C`, brush `obj+0x3C`.
- Block entries are dereferenced in exactly these places, all inside the class (xrefs over the whole `.text`;
  **corrected in 8.7**: P2 and the saver also write entries):

| # | Entry (outside callers) | Core | Footprint, as the code computes it | Layers |
|---|---|---|---|---|
| P1 | `0xC22360` (6 calls: `0xC247D4`, `0xC2497F`, `0xC24A1F`, `0xC266CD`, `0xC26712`, `0xC2867A`), `ret 0x14` | `0xC220B0` (only from P1 and P6 `0xC22390`) | rect `a2 = {x0, z0, x1, z1}` metres: tiles `x0>>4 .. (x1-1)>>4`, `z0>>4 .. (z1-1)>>4` (`0xC22104..0xC22119`) | one, byte `a1` |
| P2 | `0xC23800` (6 calls: `0xC27A4D`, `0xC2969C`, `0xC2B27E`, `0xC2D1B2`, `0xC81915`, `0xC85DEC`; one data ref `0x11617F3`), `ret 8` | `0xC23580` (only from P2 and P6 `0xC23820`) | rect `a1`, same tile range (`0xC235B2..0xC235D5`), clipped per tile | **all** paint layers |
| P3 | `0xC22EF0` (4 calls: `0xC2D3CD`, `0xC2D3EF`, `0xC2F2C7`, `0xC2F2E8`) | `0xC223E0` (only from `0xC23152`, `0xC231C4`, `0xC2321E`, inside P3) | triangle of 3 vec4 at `[ebp+0xC]`, x and z times 65536 (`[0xFA9B9C]` = 65536.0) to 16.16 fixed; scanlines `(v - 0x8000) >> 16` / `+0xFFFF >> 16`, so every metre read lies within the triangle's bounding box widened by 1 m; clipped by a rect argument | one (byte at `[esp+0x40]` of the core) |
| P4 | `0xC21FF0` (`0xC2B6B6`, `0xC2C20C`), `ret 0x10` | `0xC21AE0` (only from P4 and P5 `0xC22050`) | one point `(a1, a2)`: tile `(a2>>4, a1>>4)` | one, byte `a3` |
| load | tile reader `0xC21C70` (only from loaders `0xC23C05` in `0xC238E0` paint, `0xC23F77` in `0xC23CB0` mask) | block alloc `0xC21BC0` (only `0xC21FC0`), entry set `0xC21C20` (only `0xC21FA4`) | writes one tile | the layer being loaded |
| free | `0xC21B60` (9 calls, class teardown and reload) | EA delete `0x4E5920` per block, `0x4E3F70` for the table | whole layer | one |

- No other function in the image calls the cores, and nothing outside the class takes a block pointer from a
  table [verified for direct calls; a hand-written walk of `obj+0x1C` elsewhere stays inferred I-015-1, the
  sentinel (8.3) turns it into a logged fault].
- Save path footprints: `0xC2D1B2` (in `0xC2CE90`) and `0xC2B27E` (in `0xC2AEF0`) build the rect from a
  `{x, z, w, h}` struct (`0xC2D170..0xC2D1AA`), a lot or cell box, not the whole map [inferred from the code
  shape; kill criterion 2.4 of docs/015 stays a measurement].

### 8.2 Why it is exact by construction

Every play reader names its footprint in its arguments before it touches a table, and the footprint is a rect or
a triangle in metres. The pager fills every non-uniform tile of the footprint (P2: of every paint layer; P3: the
bounding box widened by 1 m, a superset) with the exact 256 bytes EA loaded, then calls EA's own reader. The
reader runs unchanged on the same bytes, so its result is EA's; uniform tiles are never touched. Blocks are
immutable after load (docs/015 §1.2: the only writers are the load functions).

### 8.3 Design (TP-6 build)

- **Load:** hook `0xC21BC0` (block alloc) so blocks come from our own staging pieces (VirtualAlloc, 1 MB), tagged
  paint or mask by a thread-local set at the entries of the loaders `0xC238E0` / `0xC23CB0`. When the paint
  loader returns: upload every paint block to the host (new ops `kAoPaintPut`, keyed by object generation,
  layer, tile; bytes as loaded), set the entry to the sentinel `S` (a pointer into a 64 KB `PAGE_NOACCESS` range,
  `> 0xFF`), release the staging pieces. Mask and brush blocks stay in their pieces (about 11 MB at 8192 m).
  This keeps the 140 MB of blocks out of EA's general heap (8.4).
- **Free:** hook `0xC21B60` and `0xC21C20`: an entry that is `S` or points into our pieces is not passed to EA's
  delete; our cached slot is dropped; the host forgets that layer.
- **Readers:** detours at P1, P2, P3, P4 under one recursive critical section (main thread and the sim thread's
  save / lot change): compute the footprint as in 8.1, fill missing tiles from the cache or a sync fetch (one
  host call per footprint, tiles batched), write the slot pointer into the entry, call the original, return.
  Eviction (clock) only runs at the next fill, so a reader never sees a slot freed under it. A footprint larger
  than the budget gets overflow pieces released after the call (counted).
- **Prefetch** worker: footprints of the chunks around the rings' viewer points, as TP-3.
- **Rollback:** a lost host also loses its copy, so the commit step also writes the blocks once to a local
  sidecar file (temp folder, deleted on world quit). Any host failure: every paged entry is refilled from that
  file into our pieces (the vanilla resident state, outside EA's heap), the pager stays off for the session.
- Switch `[Terrain] PaintPager=0`, `PaintBudgetMb=8`; light-key log `atlas:paint`; counters as TP-3.
- **Household rule:** paint is terrain texture weight only; no Sim reads it (surface type uses the type map,
  docs/015 §1.3). Results are EA's by construction.

### 8.4 Condition and kill criteria

- EA's blocks come from the general heap `[0x11CB864]` (`0x4E69D0` / `0x4E5920`, the same heap as
  `operator delete 0x4E3F70`); freeing them after load would only return heap space, not address space. Hence the
  staging hook at the allocator (8.3), verified as the only allocator of blocks (`0xC21BC0` has one caller).
- Kill: a sentinel fault in play (a reader outside the nine); a chunk build waiting more than 2 ms on fetches
  (p99 of the fill time); the save's P2 / P3 pass touching most tiles each save; the paint loader not returning
  before the first reader (then the staging pieces are live during play).

### 8.5 Address-space math (8192 m)

Blocks about 140 MB (docs/015 §4) leave; the cache is 8 MB; tables stay (48 MB at 46 layers, the layer count
rule of docs/015 is the answer there). Net about 130 MB in plain play, every session, not only in edit modes.

### 8.6 TP-6 build handoff

Sites to check bytes at: `0xC22360`, `0xC23800`, `0xC22EF0`, `0xC21FF0` (entries, `jmp` to a C detour with
the same `__thiscall` contract and `ret` count: 0x14, 8, see P3's frame, 0x10), `0xC21BC0` (`ret 8`),
`0xC21C20` (`ret 8`), `0xC21B60` (`ret`), `0xC238E0` / `0xC23CB0` (wrap for the load tag and the commit).
Protocol: three ops in protocol 4 (`PaintPut`, `PaintGet` batched, `PaintForget`). Self-check: synthetic class
object with three layers in the fake host; EA's P1 / P2 / P4 bytes run in the TP-1 Unicorn oracle against the
paged and the resident object, byte-equal outputs; P3 through the footprint function against a brute-force
model of the scanline code over random triangles. Effort: about 3-4 h build plus 1 h self-check; one queue job
pair on the strip world (TP-4 shape) with `PaintPager` on vs off and a chunk-texture hash.

### 8.7 TP-6 built (2026-11-27)

Branch `feature/terrain-tile-pager-1126`. `native/atlas/paintpager.cpp` in `atlas.asi` (install `paint-pager`, through
the store's gate like TP-3), `native/atlas-oop/paint.inl` in `atlas-oop.dll`, protocol 4.

**Census corrections, found while building [verified this pass, Steam 1.67]:**

- P2's core is not read-only: when every byte of a block is zero and the rect covers the whole tile, it frees the
  block with EA's delete and sets the entry to 0 (`0xC23703..0xC23728`).
- The paint saver core `0xC22770` reads every block of a layer (a whole-layer reader) and drops all-zero blocks the
  same way (`0xC2282D..0xC22862`). Callers: `0xC22A70` (paint, `0xC22B9F`) and `0xC22C30` (mask, `0xC22D27`); `0xC22A70`
  only from `0xC2C7B2` in `0xC2C740` <- `0xC6B1B6` (in `0xC6B090`), the "Save World" tool [V-015-6].
- P3's layer index is not bounds-checked (`0xC223E3..0xC223EF`). P3 arguments: a1 layer byte, a2 triangle (3 x vec4,
  x at +0, z at +8), a3 threshold byte, a4 flag byte, a5 clip rect `{x0, z0, x1, z1}`, passed on by value.
- The paint loader is `__thiscall` with one argument (`ret 4`); it reaches the block allocator only through the tile
  reader `0xC21C70` (`0xC23C05`); the mask loader `0xC23CB0` reaches it through `0xC23F77`.

**What was built (handoff 8.3 / 8.6, with these choices):**

- Nine sites, bytes compared first, all or none: free `0xC21B60`, set `0xC21C20`, alloc `0xC21BC0` (first: our blocks
  never reach EA's delete), readers P1 `0xC22360`, P2 `0xC23800`, P3 `0xC22EF0`, P4 `0xC21FF0`, saver `0xC22A70`, loader
  `0xC238E0` (last). `[Terrain] PaintPager=2` hooks only the four readers and the loader (watch arm: hash only,
  nothing paged).
- **Load:** the loader wrapper holds the lock for the load; the blocks of that load come from our 1 MB pieces. On
  return: all-zero blocks become entry 0 (what P2 and the saver do to them anyway; the oracle shows every reader gives
  the same result), every other block goes to the host (`PaintPut`, 1,008 blocks per call) and to the sidecar (a temp
  file with `FILE_FLAG_DELETE_ON_CLOSE`), its entry becomes the sentinel, and the staging blocks are released.
- **Readers:** one recursive critical section. Footprint as EA computes it (rect: `sar 4`, index `tz * tw + tx`
  bounded by the table only; P2: every paint layer; P3: the triangle's box widened by 2 m, the whole layer when a
  coordinate is not finite or past 32,767 m; P4: one tile plus a read-ahead of up to 255 following tiles, at most a
  quarter of the cache). Misses are fetched with one `PaintGet` per 1,024 blocks into an 8 MB clock cache; blocks
  touched in the current outermost call are never evicted; a footprint larger than the cache gets overflow blocks,
  which go back to the sentinel when the call ends.
- **Rollback / refill:** from the cache, then the sidecar, into our pieces (outside EA's heap); no entry stays the
  sentinel (one left over would be set to 0 and logged `BUG`). A failed store call: refill, off for the session. A
  reload of the map, another map loading, world quit and "Save World": refill, paged again at the next load.
- **Free paths and leaks:** free and set put our entries to 0 before EA's code runs (cache slot dropped, held block
  counted down; a piece is released when its count reaches zero); when the last layer of the paged map is freed, the
  cache, the sidecar and the host's map go. World quit refills; the plugin's Forget-all also frees its paint map.
- Not built: the prefetch worker (TP-3 style) and paging of the mask / brush layers (they stay in EA's heap, about
  11 MB at 8192 m). The fill p99 in the queue decides whether prefetch is needed (kill criterion 2 ms).
- Light key log `atlas:paint`: `on` / `watch` / `off` / `SKIP`; `load gen G: L layers, B blocks paged out (MB), Z
  all-zero blocks dropped, upload + sidecar ms, cache MB`; `refill (why)`; `rollback (why)`; `SENTINEL FAULT ... eip`;
  `fetch of gen ... failed`; `BUG`; and at every drop `summary (why): hits, misses (read-ahead), fills, calls, fill
  p50 / p99 / worst us, evicted, overflow, commits, staged, EA allocs, rollbacks (refilled), sentinel faults`. With
  `[Terrain] PaintHash=1` also `hash (why): P1 n h, P2 n h, P3 n h, P4 n h` (per reader: the call count and the sum
  of per-call FNV-1a hashes over inputs and outputs, so call order does not matter; see 8.8), logged at every paint
  load (`hash (load)`), at every drop and every 60 s (`hash (periodic)`): the repros have no world quit.
- Versions: protocol 4, `kAtlasOopPluginVersion` 3, `OOP_CLIENT_VERSION` 3, start line `oop=3 ... tiles=1 paint=1`.

**Checks [verified offline]:**

- `native/atlas/test-paint/` (x86; the real host store `paint.inl` behind a fake channel; fake EA functions with
  EA's semantics; a 1000 x 760 m map with 3 layers and a 40-block cache): load and commit, 3,000 mixed reader calls
  with eviction, overflow, P3 with a NaN vertex, a second reader thread, the sentinel fault, a set over a paged entry,
  Save World, reload, world quit, teardown (every piece released), a failed fetch (rollback, off), store not armed,
  hash order independence: **24 / 24 checks, 0 wrong bytes in about 254,000 tile reads**.
- `tools/selftest/terrainopt/paint_oracle.py` (EA's own P1 / P2 / P3 / P4 bytes from the game copy in Unicorn; the
  table state for each call comes from `paint.exe` case mode, so it is our commit, cache and footprint code; a 512 m
  map, 3 layers, a 48-block cache): **800 / 800 calls give equal outputs on the paged and the resident map, no read of
  an absent block, and every block byte EA read lies in a filled tile**. Brute force over the P3 calls: EA read at
  most 0.50 m outside the triangle's box (14,704 block bytes; the pager widens by 2 m). Mutation (footprint one tile
  row short): self-check 6 fails, oracle 62 / 200 calls fail.
- `native/atlas-oop/test/unit.cpp`: the paint store (Put, Get bytes, replace, oversize, stale generation, missing key,
  a new generation drops the old map, Forget, Forget-all, generation 0): **99 / 99 checks**. One stale check of the
  plugin version from the TP-2 rebase was fixed (it now reads the constant).
- TP-3's `test-tiles`: still 24 / 24. `atlas.asi` builds clean with `/W4 /WX`.
- Not run in the game. Steam 1.67 only (EA 1.69 sites not mapped).

### 8.8 TP-6 queue (dry-run) and what to read

Two jobs on the TP-4 queue (§5): paint off (`PaintPager=2`, hashed) and paint on (`PaintPager=1`), the same strip
repro and the same build. Read: the `atlas:paint load gen` line (G-489: absent means the map loaded before the gate);
`big=` at `tp-loaded` / `tp-live` about 130 MB higher on the on arm means the blocks left; fill p99 under 2 ms; no
rollback or sentinel fault. Hash: equal P4 count and hash means the load-time reads are exact (the type map build is
deterministic). P1-P3 run from chunk builds whose call set depends on camera timing, so their counts can differ
between runs: equal count and hash means exact; unequal counts are inconclusive, not a failure.

## 9. TP-5 census: height samples in tiles (2026-11-27)

Static only (Steam 1.67, Capstone on the game copy, rel32 / vtable scans). Nothing run. Starting point s3 docs/360 O1.
TP-7 (water grid's second map) waits on this section.

### 9.1 When the array exists [verified in s3 360 §2, not re-read]

The game loads worlds in mode 1: the height map (`holder+0x08`, 134.3 MB at 8192 m) is loaded on demand only (edit
modes `0xC6D61B`, Edit Town / bulldoze / save `0xC63840`) and freed by the game's own unload (Buy exit, Edit Town
exit). In live play it is normally absent; the exception is the EA leak after Build mode terrain edits (s3 360 §4).
So TP-5's gain is in exactly the window where TP-4 measures the peak (`tp-edittown`, `tp-bulldozed`, the save): with
TP-3 the 268.5 MB optimizer copy is already out, and the height array is then the largest block left there.

### 9.2 The height-field shape (H1) [verified this pass unless marked]

- `0xC2A840` (`__thiscall` on the terrain data holder, `ret 0x14`: cell x, cell z, tree, a4, vec*): bounds-checks the
  cell against `holder+0xCC` / `+0xD0`, takes the cell record from `holder+0xBC`, releases the old shape at
  `cell+0x38` (`0xC2A891`). With a tree argument it builds a kd-tree shape (no height reads). With none it reads the
  stride (`0xAA8550` at `0xC2A9AA`) and base (`0xF1D820` at `0xC2A9B8`) of `holder+0x08` **without a null check**,
  allocates a 0xA0 shape and calls `0xC29B80(base + z0 * stride + x0 * 2, stride, 257, 257)`, then stores it at
  `cell+0x38` (`0xC2AA9A`).
- Shape fields: `+0x90` raw sample pointer, `+0x94` stride in bytes, `+0x98` / `+0x9C` width / height (257). The shape
  holds no reference on the array.
- Vtable `0x107690C`, 12 slots. Of the 12 slot functions only slot 10 (`0xC29C60`, at `0x1076934`) reads `+0x90..+0x9C`:
  it clamps (x, z) to the 257 x 257 window and returns one sample as a float splat (`ret 0xC`: out*, x, z). Slots 4 and
  7 (generic shape code `0x684E20`, `0x684810`) touch only stack slots at those offsets.
- Clone (slot 2, `0xC2AAF0`) allocates 0xA0 and runs `0xC2A240`, which sets the same vtable `0x107690C` and copies
  `+0x90..+0x9C` verbatim: clones hold the same raw pointer.
- Callers of `0xC2A840`: `0xC2EECB` (terrain data loader, tree argument from the stored shapes), `0xC8334A` (chunk
  build `0xC83200`, tree 0: the height-field path), `0xC84460` (inside the table function at `0xC842F0`, a tree
  argument from the caller) [call sites verified; which of the last two pass a tree at run time is inferred].
- `0xC83200` has one caller, `0xC84FCE` in the terrain update; its holder test `0xC2A540` returns "stored shape"
  when `holder+0x1C` (not loaded) is set. That the height-field branch only runs with the array loaded is
  [inferred]: `0xC2A9AA` would fault on a null map.

**s3 360 O1, answered in part:** shapes and their clones keep raw pointers into the array and nothing swaps them at
unload. Any height-field shape built in an edit mode that survives the game's unload reads freed memory on the next
ray into that cell [inferred: shape lifetime past the unload not read]. A slot 10 redirect (9.4) would make those
reads safe as a side effect.

### 9.3 Every other access [verified this pass]

- Base getter `0xF1D820` is generic (`mov eax, [ecx+0x38]; ret`), 57 call sites. The 8 in the terrain ranges are the
  H1-H6 sites of §1.2 (`0xC2422C`, `0xC243A9`, `0xC245F7`, `0xC24F9C`, `0xC25C53`, `0xC2815C`, `0xC29F69`, `0xC2A9B8`).
  The other 49: about 20 sampled contexts take `this` from unrelated objects (`+0x210` members, `0x444710` results,
  globals) [inferred: the rest not read]. The getter cannot be hooked; its terrain call sites can.
- Stride `0xAA8550`: exactly 5 callers, `0xC243B4`, `0xC24606`, `0xC25C5E`, `0xC28167`, `0xC2A9AA`.
- Accessors: `0xAA83D0` only from `0xC875AD` (kd-tree builder), `0xAA8410` only from `0xC251F7`; bilinear `0xC29EE0`
  from `0x672CAF` (water grid), `0xAB7489`, `0xB77B77`, `0xB77BE7`.
- Sample allocation `0xAA8640`: from `0xC2A330` (loader `0xC2A290`, callers `0xC2EFA2`, `0xC62B39`, `0xC6D63C`) and
  `0xC2A3EB` (water loader `0xC2A370`, caller `0x672B19`).
- Saver `0xAA8360`: only `0xC2C8C8` ("Save World", like the paint saver).

### 9.4 Design for a TP-5 build (not built)

- **Storage:** 257 x 257 per-cell tiles (132 KB, shared edge rows duplicated) in the host, as TP-6 does for paint:
  the loader `0xAA8640` gets a small stand-in, the file read goes into staging pieces and is uploaded per cell.
- **H1:** write one dword, vtable slot `0x1076934`, to our sampler. At creation (`0xC2A840` return) record the shape's
  cell from `(ptr - base) / stride` in a side table keyed by shape; clones (`0xC2A240`) inherit the entry. The sampler
  clamps like EA and reads from the tile cache. Exact by construction (one 16-bit sample, same clamp). Cost: one table
  lookup per sample on the ray path (the sim thread): needs a timing check against `[HeightCache]` (s3 docs/68, which
  detours `0xC2A570` / `0xC2A840`: build order with it is a precondition).
- **H3 / H4:** the 4 getter sites plus their stride sites inside one cell: hand them the tile's base and stride 514
  (each works inside one cell [015 §2.4, inferred per site]; a site that crosses a cell edge needs a rect fill into
  a scratch buffer instead).
- **H2 / H5:** replace `0xC29EE0`, `0xAA83D0`, `0xAA8410` (4 / 1 / 4 samples, any cell).
- **H6:** TP-3's copy build reads the array row by row: with tiles it becomes a streaming pass over the host's
  copy (or the host builds the optimizer copy from its own tiles: no game reads at all).
- **H8 / H9:** saver refills first (like TP-6); reload and unload drop tiles and side table.
- About 20 sites (2 alloc, 8 getter, 5 stride, 3 functions, vtable slot, clone, saver, free). Effort 3-5 h build plus
  an oracle like `paint_oracle.py` (EA's `0xC29C60`, `0xC29EE0`, `0xC24380` in Unicorn on tiled vs flat arrays).

### 9.5 Verdict

- **Gain:** 134.3 MB at 8192 m, only while the array is loaded (edit modes, save). 33.6 MB at 4096 m.
- **Order:** build TP-5 only if the TP-4 on arm (optimizer copy out) still shows `big=` at `tp-edittown` /
  `tp-bulldozed` too low for the next steps (large-world Edit Town, TP-7). The water grid's second map (H7, 134.3 MB,
  transient) is the same size and comes back at each water rebuild: if both are needed, TP-7 first is cheaper
  (one loader site and one sweep reader, 1-2 h) and reuses TP-5's tile store only for its source.
- **Risk:** the sampler redirect sits on the ray path of every terrain query in edit modes; s3's `[HeightCache]` and
  `[TerrainGrave]` hook the same functions.

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-044-11 | Of the height-field shape's 12 vtable slots only `0xC29C60` (slot 10) reads its sample pointer, stride and size | Capstone scan of every slot function, `0x107690C..0x1076938` | verified |
| V-044-12 | The shape clone `0xC2A240` copies the raw sample pointer and keeps vtable `0x107690C` | `0xC2A24E..0xC2A27E` | verified |
| V-044-13 | `0xAA8550` (stride) has exactly 5 call sites, `0xAA8640` (sample allocation) 2 | rel32 scan of `.text` | verified |
| I-044-4 | Height-field shapes can outlive the game's unload and then read freed memory (s3 360 O1) | 9.6: no swap or release on the unload path (verified); shapes alive at the unload in practice (inferred) | partly verified |
| V-044-14 | Height-field shapes are made only by `0xC29B80` (from `0xC2AA32`) and `0xC2A240` (clone); the map drop `0xC29BC0` has one caller, `0xC62C49` | vtable store scan, rel32 scan | verified |
| V-044-15 | None of the 30 `.rdata` references to `0xF1D820` can dispatch with a height map: its vtable `0x1064068` has only `0xAA87E0` | `0x1064068` read, map constructors `0xC2A2E7` / `0xC2A3A5` | verified |

G-491 (shape lifetime against the unload) and G-492 (which builders pass a null tree): answered in 9.6.

### 9.6 G-491 / G-492: shape lifetime and the EA use-after-free (2026-11-27) [verified this pass unless marked]

**Who builds height-field shapes.** The 0xA0 shape's vtable `0x107690C` is stored at exactly two places in `.text`:
`0xC29BA4` (constructor `0xC29B80`, one caller `0xC2AA32` in `0xC2A840`) and `0xC2A24E` (copy constructor `0xC2A240`, one
caller: the clone slot `0xC2AAF0`).

- `0xC8334A` (chunk build `0xC83200`, one caller `0xC84FCE`) pushes a literal 0 tree: always the height-field path.
- `0xC84460` is inside `0xC84090` (the chunk state 3 branch at `0xC84ED0`), which first builds a kd-tree from the
  optimizer copy (`0xC26810`) and passes it: a height-field shape there only when the tree allocation at `0xC840E6`
  fails (`0xC84291` stores the null).
- `0xC2EECB` (mode 1 terrain data loader) passes the stored per-cell tree.
- G-492 answer: the height-field traffic is `0xC83200`, chunk states other than 3, while `holder+0x1C` is 0 (the array
  loaded) [the state meaning is inferred; that `0xC2A9AA` / `0xC2A9B8` read `holder+0x08` without a null check is
  verified, so the branch cannot run with the array absent without faulting].

**Where a shape's pointer goes.** Right after building, `0xC83389` calls `0xC2A040`, which clones the cell's shape
(vtable slot 2) into the chunk at `chunk+0x70`; `0xC8339B` adds the clone to a physics collection (`0x686ED0`). So each
height-field chunk holds a clone with the same raw pointer, beside the cell's own shape at `cell+0x38`.

**Who releases them.** `cell+0x38`: `0xC2A891` (replaced on the next `0xC2A840` for that cell) and `0xC2CE12` (holder
teardown `0xC2CD90`, from `0xC2D4F0`). `chunk+0x70`: `0xC83374` (the next `0xC83200` for that chunk). Height-field shapes
are destroyed through slot 0 `0xC29CC0` (shared with three other vtables).

**What the unload frees.** The unload job `0xC62BF0` (posted by `0xC638E0`; callers `0x78706F` internal call,
`0xACE8BC`, `0xC6C0A8`) calls `0xC24190` (optimizer copy) and `0xC29BC0`, whose only caller is `0xC62C49`: it deletes the
height map object at `holder+0x08` through its virtual destructor (the samples go with it), zeroes `holder+0x08` and sets
`+0x1C` = 1, `+0x1D` = 0, `+0x20` = 0. Neither function walks cells or chunks.

**Verdict (EA bug, I-044-4 upgraded in part).** Every height-field shape and chunk clone alive at the unload keeps a
pointer into freed memory [verified: no swap, no release on the unload path]. A ray into such a cell after the unload
reads the freed block through `0xC29C60`: stale heights while the heap block is unused, garbage once it is reused,
and an access violation if the heap released the pages (a 134 MB block at 8192 m is a direct OS allocation, so the
pages go back at free [inferred from the size, heap policy not read]). Whether shapes are alive at the unload in
practice (chunks in height-field state at Buy exit or Edit Town exit) is [inferred likely: the unload rebuilds no
chunk, and chunks are rebuilt only when their state changes]; the guard's counters below measure it.

**Fix, `[Terrain] HeightShapeGuard` (separate from the pager, default 0, s3 rule "fix EA bugs too"):** count live
height-field shapes per height map (constructor `0xC29B80`, copy constructor `0xC2A240`, slot 0 of `0x107690C`); in
`0xC29BC0`, if the map still has shapes, do EA's field writes but park the map object instead of deleting it; delete it
when its last shape goes. Exact (EA's own data, freed later). Cost: the map's memory stays until those chunks are
rebuilt; the log line `atlas:hshape parked` / `freed` and the counters give the size and the time. Household rule: not
Sim state. A later port to ts3native for non-Atlas worlds is the s3 side's call (the bug is on every world).

**`0xF1D820` callers, all 57 [verified this pass]:** 8 terrain call sites (§9.3); 19 direct calls elsewhere, each read
(`this` from `+0x210` members, `+0x40`, `+0x5C`, `+0x60`, `+0x4F4`, `0x444710` results, `0x68EC50`, a global, or an
argument of `0x5C8390`); 30 absolute references in `.rdata`, all slots of other vtables. Height maps are constructed only
at `0xC2A2E7` (stored at `holder+0x08`) and `0xC2A3A5` (the water loader's own map), and the height map's vtable
`0x1064068` has one slot, its destructor `0xAA87E0`, so none of the 30 vtable slots can be reached with a height map
as `this`. The 19 direct calls take `this` from fields that never hold a holder's map [verified for the field reads
listed; the argument of `0x5C8390` (one caller `0x5C882E`) and `0x9DF713` (`[edi+0x3C]`) were followed one level only].

### 9.7 TP-5 and the guard built (2026-11-27)

`native/atlas/heightpager.cpp` in `atlas.asi` (install `height-pager`). No host and no protocol change: the samples are
read-only after the load, so a pagefile-backed section does what the host would (the scarce resource is address
space; the bytes sit in RAM or the page file). This replaces the host store of 9.4.

**What was built [verified offline unless marked]:**

- 17 call sites, each a `call rel32` whose target is compared before anything is written, plus two vtable dwords
  (slot 0 `0x107690C` destructor, slot 10 `0x1076934` sampler); all or none. Every site goes through one stub that saves
  the registers, eflags and XMM0-7, and a dispatcher that either answers as the getter would (`eax`), changes `ecx` and
  jumps on to EA's function, or returns with EA's `ret N`.
- **Load:** `0xAA86FB` (EA's allocation of `w x h x 2`) makes a section of `(h + 8) x stride` bytes (4 zero rows above and
  below) and returns S, a 64 KB no-access reservation; `0xAA8717` (EA's single file read) streams the file into the
  section 1 MB at a time through EA's own stream read (vtable `+0x30`) and swaps bytes as `0xAA8300` does. Maps under
  `[Terrain] HeightMinMb=32` (2048 m worlds) stay in EA's heap. No section or no S: that map stays in EA's heap.
- **Readers:** each getter site names its rows from the registers at the call: H3 `0xC243A9` the cell rect in `edi`
  (rows z0 .. z0 + h), H4 `0xC245F7` `[ebp+0x10]` / `[ebp+0x18]`, `0xC2815C` the caller's `[esp+0x48]` / `[esp+0x50]`, `0xC25C53`
  the rect in `ebx` (`+0xC` / `+0x14`), H2 `0xC29F69` the row in `ebx` and the next. The pager maps a band of whole rows
  (64-row steps, at least 336 rows, the site's rows plus 4 each side) and returns B' with B' + row x stride = that row.
  H5 `0xAA83D0` / `0xAA8410` (sites `0xC875AD`, `0xC251F7`) run on a per-thread copy of the map whose `+0x38` is B'. Each
  thread keeps its last two bands pinned (never evicted); a hit on them takes no lock (44 ns per point read through
  the dispatcher in the self-check). Views share `[Terrain] HeightViewMb=24`.
- **H1:** the shape base site `0xC2A9B8` returns S, so a shape holds S + its cell offset; the constructor site `0xC2AA32`
  and the clone site `0xC2AB18` record shape -> map; the sampler slot reads the sample at (offset, clamped x, z) from a
  band, with EA's clamp. Shapes of maps in EA's heap go to EA's `0xC29C60`.
- **H6:** the copy source sites `0xC2422C` / `0xC24F9C` return S when TP-3 (`TilePager=1`) runs: TP-3 reads the rows
  through `AtlasHeightRows`. When EA's own copy build runs (TP-3 off or falling back), the whole section is mapped for
  it (134 MB of address space for that build, as vanilla); if that fails the build faults at S (logged).
- **H8 / H9:** the saver site `0xAA83BC` writes band by band (the same byte stream); the map destructor's free site
  `0xAA87ED` closes the section, its views and S.
- **No leaks:** every section, view and shape entry goes with its map (self-check: none left).
- **Guard `[Terrain] HeightShapeGuard=1` (9.6):** shape -> map counts from the same constructor, clone and destructor
  sites; the map drop site `0xC62C49`: a map with shapes is parked (EA's field writes, no delete) and deleted with its
  last shape. With the pager on and the guard off, a sampler read on a map that was freed under its shapes returns 0
  and counts `refused` instead of reading freed memory.
- Logs `atlas:heights` (on / off / SKIP, `load gen`, view failures, refusals, sentinel faults, BUG, summary at world
  quit) and `atlas:hshape` (parked, freed, summary). Start line `heights=1`.

**Checks [verified offline]:**

- `native/atlas/test-heights/` (x86; fakes with EA's semantics): load from a big-endian stream, rows and whole view
  equal; 3,000 getter-site calls of every kind with random rects including the map edges, every row in the rect +- 4
  equal through B' under eviction (8 MB budget), and two threads at once; the copy source both ways; 2,000 calls of
  each accessor; sampler on shapes and clones of every cell, out-of-range coordinates included; the saver's byte stream
  equal to EA's; guard park, sampler on the parked map, delete with the last shape; refusal after a free without the
  guard; a small map stays vanilla; no view, section or shape left: **96 / 96**. Mutation (band margin 3 rows): fails.
- `tools/selftest/terrainopt/heights_oracle.py` (EA's bytes in Unicorn): **sampler 1,000 / 1,000 equal** to ours on the
  paged map; every height row EA's code read lies in the site's rows +- 4: H2 `0xC29EE0` 0 rows outside, H5 `0xAA83D0`
  0, `0xAA8410` 0, H4 inner readers `0xC320C0` 0, `0xC32250` 1, `0xC32480` 1 (neighbour rows).
- H3 `0xC24380` reads rows `[edi+4] .. [edi+4] + [edi+0xC]` (its loop, `0xC24453..0xC244E2`) [verified by reading, not
  run]. TP-3's paged-source path (`AtlasHeightRows` in its upload) is [not run offline]; the rows it reads are.
- `atlas.asi` builds clean with `/W4 /WX`; TP-3 `test-tiles` 24 / 24.

### 9.8 TP-7: the water grid's second height map (2026-11-27)

**Census [verified this pass]:** the water grid build `0x6729D0` (one caller, `0x6734B9`) loads its own map with
`0xC2A370` (`0x672B19`), which constructs it at `0xC2A3A5` and fills it through the same loader `0xAA8640` (`0xC2A3EB`).
The build reads that map only through the bilinear `0xC29EE0` (`0x672C95` passes it as the map argument, `0x672CAF`)
and releases it at `0x673216..0x673236` (reference count, then the virtual destructor `0xAA87E0`). s3's `watergrid.cpp`
calls `0xC29EE0` too, with the same map. [Other reads of the pointer in `0x6729D0`: none at the function's base stack
depth; the `lea` of `[esp+0x18]` at `0x673094..0x67310F` are other locals, inferred from the stack depth.]

**Build:** none beyond TP-5. With `HeightPager=1` the second map is paged by the same loader sites, read through the
H2 site and freed through the free site: the 134.3 MB transient block at 8192 m (33.6 MB at 4096 m) leaves EA's heap.
Exact by construction, including with unsaved edits: the build reads exactly the bytes EA loads (the saved height
resource), as vanilla does; building it from the host's copy or the main map's tiles would change that. Not built:
sharing one section between the main map and the water copy when both come from the same resource (both load the same
bytes; it would save the second file read, not address space).

**Risk G-493:** the water build sweeps the world with one `0xC29EE0` call per grid point, each through the stub and
dispatcher (about 44 ns in the self-check plus the stub). The queue's load-time compare decides.

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-044-16 | The height pager's sampler gives EA's `0xC29C60` result on a paged map | `heights_oracle.py`, 1,000 cases | verified offline |
| V-044-17 | EA's H2, H4 and H5 readers read no height row outside their site's rows +- 4 (worst 1) | `heights_oracle.py` read hooks | verified offline on that sample |
| V-044-18 | The water grid build reads its own height map only through `0xC29EE0` and frees it through the map destructor | `0x6729D0..0x673300` | verified (stack-depth caveat) |
