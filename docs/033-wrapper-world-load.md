# 033. World loads in the wrapper: can the restart host make a region switch faster? (2026-11-26)

Rodney's question (2026-11-26): "If we make the wrapper (Apex's 64-bit `ts3wrap.exe` restart host plus our Atlas
OOP plugin) do the world loads in between regions, will that improve the experience?"

Design only. No game run, no build. Read for this doc: Atlas docs/022 (§0, §7, §8.8.6, §9, §10), docs/023 (§0-§4,
§9.10), docs/025 (all, and the branch §9.2 numbers carried in docs/030 C-085), docs/027 (§0, §1.1); s3 docs/39 §7 and
§10 (`[LoadProf]`), the six `[LoadProf]` logs `probe-out/queue/load-profile-2026-10-19-*-ts3native.log` of s3, s3
docs/94 §9.1 (load order), docs/38 §5 (lot lifecycle), docs/15 "Where the save time goes", docs/19, docs/305, docs/360.
Capstone on `game-copy/bin/TS3W.exe` (Steam 1.67) for the prologues of the timer sites in §5. EA 1.69 not checked.

Tags: **[measured]** = in a log or result read in this pass; **[measured NNN]** / **[verified NNN]** = from that doc,
not re-checked; **[verified]** = checked in the exe in this pass; **[inferred]** = estimate.

## 0. Verdict

- **No, not for EA's world switch. Gain about 1-4% of the switch on this machine (0.2-1.5 s of 36-43 s), more only
  on a cold, slow disk** [inferred from measured phases, §1-§3]. The switch is sim-thread and main-thread work the
  host cannot touch: the source save (~31%), lot and object instantiation (~26%), the script post-load (~13%) and
  a pre-load block of managed setup (~20%). File I/O and decompression, the only parts a 64-bit process can do
  ahead, are under 5% on a warm file cache. The six measured loads show no cold-versus-warm gap (§1.2).
- **Not for memory during the switch either, beyond what docs/305 already moves.** The one load buffer that can
  live outside the game is EA's raw packed-stream copy (`0x72D385`, 16-36 MB of load-time cores [measured 305]);
  that is the s3 / Apex `resread` service, not an Atlas feature. Everything else a load builds is read by EA code
  through raw pointers (docs/025 §0).
- **Where the host does improve the experience: around crossings that are not switches.**
  1. **Window mode (docs/022 §8):** the 20-40 MB of column data a worker stages seconds before a slide
     (docs/022 §8.8.6) can wait in the host instead of the game: 20-40 MB less address space at the worst moment,
     30-60 ms of worker copy at the slide [inferred, §3.3].
  2. **Block mode:** the store's `Prepare` already pre-stages page-ins by time to view (docs/025 §4.3, A6). Nothing
     new.
  3. **Switch mode:** the read-ahead package S-1 (docs/022 §9) moves into the host as one op (`Warm`): the
     destination files are read into the Windows file cache with no game memory and no game thread. Cheap
     (30-60 min), worth it for slow disks, near zero on this NVMe.
- **(b) restart into the target region is worse:** save, exit, cold launch to the menu, load: about 80-90 s
  against 36-43 s, and it bypasses EA's travel import (§4). It stays what Apex already uses it for: the
  low-memory restart.
- **The real switch-time lever is in process and is already on the plan:** load regions **born paged**
  (docs/012 O7): `LoadLots` scales with objects created, so a region whose far lots stay paged at load skips most
  of its 10 s (§4 (c)).
- **Measure first: WL-0 (§5),** an extension of s3's `[LoadProf]` over a real EA travel with a cold arm. It
  settles the I/O and decode share before anything is built. Kill criterion: I/O plus decode under 10% of the
  switch warm and under 20% cold means no load feature in the host beyond `Warm`.

## 1. EA's world switch, phase by phase

### 1.1 What a switch is

A region switch in switch mode is EA's travel (docs/022 §7.1): scene draw off and loading screen, household export,
**the source world is saved** (`SaveTravel`, the same native save as every save: `0xAB1030` through `0x742A95`
[verified s3 353]), `TravelDeparture` tears the world down (`WorldManager_Shutdown 0xC6B780`, step 1 of
`WorldManager_LoadWorld 0xC6CF80` [verified s3 94 §9.1]), the managed `LoadGame` path loads the destination
(`IC_LoadSaveManager_LoadGame_Impl 0x742AC0` -> `WorldManager_LoadWorld` [verified s3 38 §5]), then
`ImportTravellingHousehold`. docs/19 adds that every transition runs a full save and builds a MiniSim for every Sim
of the world left [verified s3 19].

### 1.2 Measured load phases (s3 `[LoadProf]`, 2026-10-19)

Six fresh loads, Bridgeport, Isla Paradiso and Sunset Valley spring saves, two each, `[LoadProf]` alone, DXVK-era
baseline (before the Apex baseline of 11-13), i7-11800H with NVMe [measured, s3 docs/39 §10.1 and the six logs]:

| Job | Harness load | Window (LoadWorld to event 7) | `LoadWorld` | `LoadLots` | World init (main) | `World_PostLoadInit` (main) | Routing in window (water grid) | Window minus `LoadWorld` |
|---|---|---|---|---|---|---|---|---|
| bp-1 | 26 s | 17.54 s | 12.04 s | 10.46 s | 0.094 s | 0.260 s | 1.085 s (1.070) | 5.51 s |
| bp-2 | 25 s | 16.84 s | 11.76 s | 10.22 s | 0.071 s | 0.254 s | 1.080 s (1.066) | 5.07 s |
| ip-1 | 24 s | 15.84 s | 11.43 s | 9.75 s | 0.130 s | 0.367 s | 1.108 s (0.921) | 4.41 s |
| ip-2 | 24 s | 16.74 s | 11.45 s | 9.77 s | 0.098 s | 0.371 s | 1.134 s (0.945) | 5.29 s |
| sv-1 | 24 s | 15.76 s | 11.39 s | 9.85 s | 0.113 s | 0.251 s | 0.989 s (0.972) | 4.36 s |
| sv-2 | 25 s | 17.18 s | 11.61 s | 10.08 s | 0.091 s | 0.261 s | 0.989 s (0.971) | 5.58 s |

- `LoadLots` (`0xC678D0`, sim, per lot `Lot_Load 0xACF520`) is **85-88% of `LoadWorld`**. Per object: 9.7-10.5 s
  over 11,132-11,948 objects in 82-119 lots (docs/013 census) = about 0.85 ms per object, 85-120 ms per lot
  [measured / arithmetic]. That is above docs/023 §4's 20-80 ms per ordinary page-in because a world-load lot also
  creates its renderer (`Lot_CreateRenderer 0xAB4A20`, posted to main, sim waits, s3 docs/38 §5) and adds every
  object to the scene inline (`Lot_LoadObjectLayer 0xACE0D0`).
- **Terrain is cheap at load:** world init 0.07-0.13 s and the forced terrain update in `World_PostLoadInit`
  0.25-0.37 s. The game loads terrain in on-demand mode; the optimizer height copy is not built (s3 docs/360).
- **Routing** is 1.0-1.1 s, 85-99% of it one call, `WaterGrid_BuildFromWorld 0x82A030` at step 7.
- **Window minus `LoadWorld` (4.4-5.6 s)** is the script side until world event 7: the per-object `PostLoad`
  (`OnLoad`, `PlaceObjectOnLot`, `OnStartup`, docs/023 §1 step 8) and every `OnWorldLoadFinished` handler.
- **Harness load minus window (7.3-8.5 s)** is everything before `LoadWorld`: the managed `LoadGame` setup, the
  save package open and its script records, and harness overhead. Its split is **not measured**.
- **Run 1 against run 2 (warm file cache): -0.7 to +1.4 s (run 2 minus run 1), no direction.** I/O is not what bounds a load on this
  machine once the files were read before [measured]. A true cold start (after a reboot) was not measured.

### 1.3 Phase table of a full switch

One switch between two filled 2048 m regions, taken as one EA world each (the measured worlds are 2048 m class).
Middle total about 39 s.

| # | Phase | Time | Share | Where it runs | Source |
|---|---|---|---|---|---|
| S | **Source save**: script serialization ~6.3 s, native world write ~4-4.5 s, RefPack compression ~0.6 s, disk write and flush ~0.8 s | 11.1-13.2 s | ~31% | sim (two sync hops to main) | [measured s3 15, BP 35 MB save] |
| T | **Teardown** of the source world (`0xC6B780`: every lot, the routing world, the script world) | 1-3 s | 3-8% | sim, terrain parts on main | [inferred; not measured] |
| P | **Pre-load**: `LoadGame` setup, save package open, world-level script records | 7.3-8.5 s | ~20% | sim | [measured as a lump; split inferred] |
| 1 | **File I/O** of the load (world package, `.nhd`, packs) | 0.1-1 s warm; seconds cold on SATA, 5-20 s on a hard disk | 0.3-3% warm | caller thread, synchronous `GetResource 0x4B0480` under `g_ResourceLock 0xFB2CD0` and `g_PackedFileLock 0xFB24F8` | [inferred from the absent cold/warm gap; s3 39 locks verified] |
| 2 | **Decompress** (RefPack, `0x4EB3B0` through `0x72C980`) | 0.3-1 s | 1-3% | same, inside `OpenRecord 0x72D470` | [inferred: bytes per load not measured] |
| 3 | **Parse**: DBPF indexes (`0x4AD020`), resource factories, the managed `PersistReader` of each lot's stream | in P and in 6 | - | sim; managed read = script VM | [verified s3 39, docs/023 §1] |
| 4 | **Terrain and paint build** (world init, forced terrain update) | 0.32-0.50 s | ~1% | main, sim waits | [measured] |
| 5 | **Routing build** (water grid; lot quadtrees 11-14 ms; R load 4 ms) | 0.99-1.13 s | ~3% | sim (R load on main) | [measured] |
| 6 | **Lot and object instantiate** (`LoadLots`: lot load, renderer create on main, object create, bind, scene add) | 9.7-10.5 s | ~26% | sim; renderer create on main, sim waits | [measured] |
| 7 | **Script init and PostLoad** (to world event 7) | 4.4-5.6 s | ~13% | sim (script VM) | [measured as window minus `LoadWorld`] |
| 8 | **Render resources** (models and textures behind the scene add) | overlaps the end of the load and the first seconds of play | not on the measured path | AsyncLoader I/O and job threads, finalize in 5 ms slices (`0x7297C0`); pixels in Apex's 64-bit bridge | [verified s3 39 §1.4, s3 278] |
| | **Sum** | **about 36-43 s** | | | |

Phases 1 and 2 sit inside P and 6: they are part of those lumps, not added to them.

## 2. Phase by phase: can the host do it ahead?

| # | Phase | Host ahead of time? | Why, with the site |
|---|---|---|---|
| S | Source save | **no** | C# serialization on the sim thread (`LoadSaveManager.SaveGame`, Mono) and EA's native world write; the game is the only writer of saves and pages (docs/025 §6.4). The 1.5 s a worker could take (compression, write, flush) needs our own DBPF writer (s3 docs/15: poor value) |
| T | Teardown | **no** | destroys the one world, routing world, lot manager and script world; one of each exists (docs/022 §7.1) |
| P | Pre-load | **only its I/O** | the managed `LoadGame` runs in the game's script VM; the host can warm the file cache for the save package |
| 1 | File I/O | **yes: `Warm`** | plain reads of `InstalledWorlds\<set>_rXX_ZZ.world`, the save's `<world>.nhd`, region sidecars, page files. The host reads them with low I/O priority and drops the bytes; the Windows file cache keeps them in 64-bit RAM. The game's own reads then hit the cache. No transport, no game memory, no hook |
| 2 | Decompress | **yes, through `resread`, but no gain in time** | `resread` (s3 docs/305, service 1) decodes `PackedStream` records in the host and the game copies the result into its own buffer (`0x72D385` Raw never exists in the game). Real channel cost about 1.5 ms per MB (docs/030 C-085: 1.7-1.8 ms per 1.1 MB) against an in-process RefPack decode of about 2-3 ms per MB [inferred]. A decode cached ahead in the host saves the difference, a few hundred ms per load at most. The gain is the 16-36 MB of Raw cores, not time |
| 3 | Parse | **no** | DBPF index objects and resource factory output are game heap objects reached by pointer; `PersistReader` is managed (docs/023 §2: a pre-parse cannot build script objects) |
| 4 | Terrain and paint | **decode yes, install no; not worth it** | heights, paint tiles and cells are installed into the one terrain object on the main thread (`0xAA8640`, `0xC2DC70`, docs/022 §7.1). The host could pre-build them in the final layout for a copy, but the whole phase is 0.3-0.5 s and the copy would need loader hooks on raw-pointer owners |
| 5 | Routing | **in theory: the water grid** | `WaterGrid_BuildFromWorld 0x82A030` (~1 s) is a function of terrain and water only. A prebuilt grid in the final layout could be copied in. But a disk cache in process does the same without a host, and s3 docs/39 §10 parked it ("neither planned"). The rest (quadtrees, footprints) is per object at create time |
| 6 | Lots and objects | **no** | sim thread: object service map without a lock, script VM, `lot+0xD0`; `Lot_CreateRenderer` on main. The host can only pre-read and verify page bytes (docs/025 W1). In a world load the lots come from the world package and the `.nhd`, not from Atlas pages |
| 7 | Script init, PostLoad | **no** | managed `OnLoad` / `OnStartup` per object, mod handlers; one script VM |
| 8 | Render resources | **not ours** | the 64-bit bridge already holds the pixels; AsyncLoader decodes on its own job threads. Apex owns this (docs/025 §1 row "imposter textures") |

So the host can take phases 1 and 2, about 0.4-2 s of a 36-43 s switch on a warm cache. Everything above 90% of the
time is bound to the game's threads.

## 3. Expected gain

### 3.1 Switch time

| Case | Before | After (`Warm` + `resread` cached) | Gain | Tag |
|---|---|---|---|---|
| This machine, files read before (the measured case) | 36-43 s | 35.5-42.5 s | 0.2-1.5 s, 1-4% | [inferred] |
| Cold NVMe (first switch to a region this boot) | + 0.1-0.5 s of reads | as warm | 0.1-0.5 s more | [inferred] |
| SATA SSD, cold | + 0.5-1.5 s | as warm | up to ~3 s | [inferred] |
| Hard disk, cold | + 5-20 s | as warm, if `Warm` had 20-60 s of lead | 5-20 s: the only large case | [inferred] |

`Warm` needs lead time; a switch the player starts by clicking travel gets the seconds of the save (S, 11-13 s)
for free: the host reads while the game saves.

### 3.2 Memory during the switch (4 GB pressure, Error 12)

| Item | In the game today | With the host | Moved |
|---|---|---|---|
| Raw packed-stream buffers (`0x72D385`) | 16-36 MB of load-time cores [measured 305, without Apex] | 0 | 16-36 MB, by `resread` (s3 / Apex lane), already designed |
| Pre-read destination files | 0 (file cache, outside the process) | 0 | 0 |
| Decoded records, index, terrain, routing, objects | resident, pointer-read | same | 0 |
| Pages queued for page-in (block mode) | 3-27 MB | 1-3 MB | docs/025 §5, not a switch item |

Against the largest free block of 1,531-1,676 MB after 10 minutes [measured s3 320] that is 1-2%. Error 12 at a
switch comes from the destination's live set and fragmentation, which no host changes. Fragmentation is reset only
by a new process (option (b), §4).

### 3.3 Stutter while pre-loading

- `Warm` costs the game one call of a few microseconds; the host's reads compete only for the disk. No stutter
  [inferred; the host thread runs at low I/O and CPU priority].
- Bytes the game pulls from the host do so **inside** the loading screen (`resread`), at about 1.5 ms per MB on
  the calling thread; nothing crosses during play.
- **Window mode column data** (docs/022 §8.8.6: 20-40 MB per column, staged seconds ahead): held in the host,
  fetched by the Atlas worker at the slide, 20-40 MB x 1.5 ms = 30-60 ms of worker time, in 256 KB calls that each
  free their slot. The install of the data (heights strip, cells, routing chunks) stays on the sim and main threads
  as designed; only the staging memory leaves: **20-40 MB less at the slide** [inferred].

## 4. Alternatives

| | (a) Host pre-stages while the player is in the current region | (b) Restart host relaunches the game into the target region | (c) In-process only (loader A / B, born-paged regions) |
|---|---|---|---|
| Mode | switch: `Warm` + `resread`; window: column staging; block: `Prepare` (exists) | switch only | block and window (loader A / B); switch (born paged) |
| Trigger | border approach (the docs/019 §T scheduler, the region manifest) or the travel click | save, exit, relaunch with `-worldFile` (docs/027 B5) | the pager |
| Switch time | 36-43 s -> 35.5-42.5 s warm; large gain only on cold slow disks | save 11-13 s + exit 2-5 s + launch to the main menu ~45 s (s3 docs/39 §7) + load 24-26 s = **about 82-89 s** [inferred] | born paged: `LoadLots` falls with objects created; with half the lots paged, about 5 s less [inferred, linear in objects]. Block / window: no switch at all |
| Memory | -16-36 MB transient (`resread`), -20-40 MB at a slide (window) | **fresh address space**: largest free block back to the start value | born paged: the region's far lots never take memory (docs/012 O7) |
| Correctness | no change to EA's travel | **breaks EA's travel**: the relaunch loads the save's current world (`1a5tf1l3.dat`); making it the target means editing the save outside EA's travel (no `ImportTravellingHousehold`, no MiniSim pass) or a travel save first and a second load; B5 picks the newest save by file time | as designed in docs/023 §9 and docs/007 |
| Dependencies | the host (mandatory for Atlas already, docs/025 §6.1) | the host plus a save rewrite | none new |
| Verdict | **yes, for `Warm` and window staging; small** | **no** as a crossing; keep as Apex's low-memory restart | **the real lever**: no switch in block / window, fewer objects in switch mode |

## 5. Plan

### 5.1 Measure before build: WL-0

Extend s3's `[LoadProf]` (`loadprof.cpp`, ts3native) with the switch sites, run alone (as its queue does):

| Site | Address | Prologue [verified, capstone, Steam 1.67] | Measures |
|---|---|---|---|
| Save entry (`LoadSaveManager_SaveGame_Impl`) | `0x742A50` | `push esi; call 0x7692B0` | phase S |
| `WorldManager_Shutdown` | `0xC6B780` | `sub esp,8; push ebx; push esi` | phase T |
| `IC_LoadSaveManager_LoadGame_Impl` | `0x742AC0` | `push esi; call 0x7692B0` | start of P (P = this to `0xC6CF80`) |
| `Lot_Load` | `0xACF520` | `push ebp; mov ebp,esp; and esp,-16` | per lot, inclusive |
| `Lot_LoadObjectLayer` | `0xACE0D0` | `sub esp,0x24; push esi` | objects and scene add |
| `Lot_CreateRenderer` | `0xAB4A20` | `push ebx; mov ebx,ecx; cmp [ebx+0x364],0` | main-thread renderer create |
| lot vtable `+0x24` object layer read | `0xC70320` | `push ebp; mov ebp,esp; and esp,-16` | create loop |
| `PackedStream` `OpenRecord` | `0x72D470` | `mov eax,[esp+0x10]; sub esp,0x1C` | calls, us, bytes raw and decoded (phases 1-2) |

Already timed: `0xC6CF80`, `0xC678D0`, `0xC622D0`, `0xC6AEB0`, `0x82A030`, event 7 at `0x769950`.

Jobs: an EA vacation round trip on Sunset Valley -> Champs Les Sims -> back (the `scen-travel` stand of s3 docs/168
keeps the profiler across the switch), two warm runs; one **cold arm**: the destination world and save copied to a
fresh name just before the job so no byte is in the file cache; one plain load of each world for the
comparison with §1.2. No 4096 m loads (standing rule): these are 2048 m-class EA worlds.

### 5.2 Packages

Effort = wall clock with agents; game jobs apart (a live job 8-15 min).

| Package | What | Needs | Effort | Game jobs |
|---|---|---|---|---|
| **WL-0** (first) | `[LoadProf]` switch sites (§5.1), report columns for S, T, P, 1-2 bytes and time; queue with warm and cold arms | s3 ts3native, the travel stand | 1-2 h | 4-5 (about 1 h) |
| WL-1 | Atlas op 9 `Warm` in `atlas-oop.dll` (list of paths under `InstalledWorlds\` and the save folder, sequential read at low I/O priority, drop the bytes, count MB and ms); S-1 of docs/022 §9 calls it at the travel click and on border approach | A4 (built, docs/025 §9.2), WL-0 | 30-60 min | 2 (warm and cold switch) |
| WL-2 | `resread` on for Atlas sets in the switch tests (s3 docs/305 service, its own lane); compare `OpenRecord` time and the Raw cores with and without | s3 resread queue passed | 20-40 min | 2 |
| WL-3 | Window-mode column staging in the host: `Prepare` / `Fetch` with a column kind (heights strip, paint tiles, cells, routing chunks, pages) | RB-2 (docs/022 §9) | 2-3 h | rides on RB-4 jobs |
| WL-4 (conditional) | Water grid cache (in process or a host file, final layout, keyed by the world hash and terrain / water stamps) | WL-0 shows the grid at 1 s or more on region worlds | 2-4 h | 2-3 |
| (c) | Born-paged region load: docs/012 O7, docs/007; not new here | - | - | - |

### 5.3 Kill criteria

1. **K-WL-1 (WL-0):** I/O plus decode (`OpenRecord` inclusive plus the cold-minus-warm gap) under 10% of the
   switch warm and under 20% cold: no load feature in the host beyond `Warm`; WL-2 stays an s3 memory item, WL-4
   parks.
2. **K-WL-2 (WL-1):** `Warm` saves under 0.5 s on the cold arm and under 0.1 s warm: keep it only if its cost is
   nil (one call, no game-side counter above zero); else drop.
3. **K-WL-3 (WL-1 / WL-2):** any switch error, or any hitch above 50 ms during play that lines up with a `Warm`
   or `Prepare` call: off until explained.
4. **K-WL-4 (WL-3):** the staged column fetched from the host differs from the file read in process on any byte,
   or the slide takes longer with host staging than without: in-process staging stays.
5. Not a kill: a switch time gain of 1-4%. The answer to the question is already "small"; WL-1 is kept because it
   is cheap and helps slow disks.

## 6. Claims

| # | Claim | Tag | Check |
|---|---|---|---|
| M-033-1 | A world load is 24-26 s (harness), of which `LoadWorld` 11.4-12.0 s and `LoadLots` 9.7-10.5 s (85-88%) | measured (s3 `[LoadProf]` logs 2026-10-19) | - |
| M-033-2 | Terrain at load 0.32-0.50 s; routing 1.0-1.1 s, water grid 0.92-1.07 s | measured (same) | - |
| M-033-3 | No cold/warm gap between run 1 and run 2 (-0.7 to +1.4 s in the window) | measured (same); true cold not measured | WL-0 cold arm |
| V-033-1 | The eight WL-0 sites are function entries with the prologues of §5.1 | verified (capstone, Steam 1.67) | - |
| I-033-1 | A full region switch is 36-43 s, the source save ~31% | inferred (save measured on BP, teardown not measured) | WL-0 |
| I-033-2 | I/O plus decode is under 5% of a switch on a warm cache | inferred | WL-0 |
| I-033-3 | The host can shorten a switch by 0.2-1.5 s warm, up to 5-20 s on a cold hard disk | inferred | WL-0, WL-1 |
| I-033-4 | A restart into the target region takes 82-89 s | inferred (startup ~45 s from s3 docs/39 §7) | not planned |
| I-033-5 | Host staging of window columns saves 20-40 MB at a slide for 30-60 ms of worker copy | inferred (docs/022 §8.8.6, docs/030 C-085) | WL-3 |
| I-033-6 | The pre-load lump (7.3-8.5 s) is mostly managed `LoadGame` work, not I/O | inferred | WL-0 site `0x742AC0` |

## 7. Open

1. What the 7.3-8.5 s before `LoadWorld` holds (WL-0 splits it).
2. Bytes decoded per world load, and the AsyncLoader share against the synchronous `GetResource` path (s3 docs/305
   §1 "Open").
3. Whether a switch-mode region with born-paged lots keeps EA's travel import intact (docs/022 F0 covers the travel
   save, not a paged destination).
4. For Rodney: is a 1-4% switch gain worth WL-1 at all on the tester machines, or only as the slow-disk helper?
