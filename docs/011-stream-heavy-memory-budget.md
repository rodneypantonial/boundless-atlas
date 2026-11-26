# 011. Memory budget for 4096 m and 8192 m worlds: stream only what is heavy (2026-11-26)

Doc work only: no game run, no build, no new disassembly. Every number is taken or derived from an existing doc;
the source is named per row. "s3 docs/N" = sims3-modernization `docs/N`; plain "docs/N" = this repo.

Tags: **[measured]** = number measured in the named doc on a 2048 m EA world; **[verified]** = size read in the
disassembly or file format in the named doc; **[inferred]** = derived here by scaling, or an estimate with no
measurement behind it (marked "unmeasured" where that is the case).

Rodney's rule (2026-11-26): do not stream everything. Stream only what holds a lot of memory. Anything that is hard
to stream and costs little stays instantiated (resident). Rank by memory saved against difficulty.

## 0. Decision

> **Overruled by Rodney 2026-11-26 for 8192 m:** he rejected the content budget below. A filled 8192 m world
> (sixteen towns' worth) **stays a goal**; the path is docs/012 (resident set of one to two towns, far lots
> paged with the world born paged, far Sims, paint out of the process; no imposter cap, see M1 below). The 4096 m decision, the
> table of §2 and the rule "stream only what is heavy" stand. The 8192 m bullet, §3.2 and the docs/007 and
> docs/008 lines of §5 are kept as written and no longer hold for 8192 m.

> **M1 result 2026-11-26 (s3 docs/344 §9):** target (1) below has no mechanism. `0x5C32E2` is the untagged main-heap
> `Malloc` helper, not an imposter cache: nothing to cap or evict. The 150-300 MB (4096 m) and 750-1,500 MB (sixteen
> towns) counted for S1 are not available; see the added rows of §3.1. Row 1 keeps its size estimate.

- **Filled 4096 m world (four towns' worth): two targets are enough.** (1) keep the lot imposter and unnamed EA
  cores at their 2048 m level, (2) keep far residents as `SimDescription` only. Together 220-473 MB of 510-1,247 MB
  steady growth [inferred]. **All objects stay resident at 4096 m**, so the paged-lot save path of docs/007 is not
  needed there and its build packages are parked.
- **8192 m world: caps, not streaming.** A world filled like 16 towns grows 2.5-5.8 GB and does not fit with any
  small set; it is dropped as a goal (**overruled, see docs/012**). The 8192 m target is a **content budget of two to three towns' worth**
  (world check tool), the same two targets, and a **paint layer cap** (three full layers). Height samples, water
  grid and routing stay resident (213 MB). Terrain paging is dropped.
- **Reserve, only if a measurement misses the margin:** paging of the heavy object families (far decor and far
  furniture on an allow-list), 55-125 MB at four towns' worth. Portals, rabbit holes, urnstones, vehicles, markers
  and inventories stay resident in every case, which removes two of the four boundary token kinds of docs/007 §3.
- **Resident, no work:** height samples, water grid, routing graph and per-lot routing data, portals and special
  objects, `SimDescription`s and households, alarms, lot shells, scene tree, physics, audio, resource caches.
- First step is a measurement, not a build: a static read of the imposter block (§4 M1) and the offline object
  census (docs/007 P0), then the first filled 4096 m load when the test world exists.

## 1. Budget

Baseline: a 2048 m EA world on Apex + bridge with our mods has 1,500-1,700 MB largest free block after 10 minutes
[measured, s3 docs/320 §4.2], so about 2.4-2.6 GB of the 4 GB is in use. Session loss is 100-250 MB, a heavy-CC
jump 160-220 MB [measured, same].

**Margin used here: largest free block of 800 MB or more after 10 minutes** (the same line as docs/008 P4), and
400 MB or more at the low point of a save. That leaves **+700 MB of steady growth** over a 2048 m EA world, taken
from the low end of the baseline.

One rule decides what a saving is worth: the managed heap (Boehm) is never returned to the process [verified, s3
docs/198]. Destroying managed objects during play gives back **no** address space; it only delays the next 32 MB
heap step. A target with a managed share must act **at load** (the Sim or object is never created) to count in
full. The native share comes back at once.

## 2. Table

"Towns" = content like one EA world: about 150 lots, 11k objects [measured, s3 docs/333], 66-97 instantiated Sims
[measured, s3 docs/333]. Columns: 2048 m = one town; 4096 m = four towns; 8192 m = sixteen towns (the case that
does not fit; §3.2 gives the capped case). MB are totals, not growth.

| # | Consumer | 2048 m | 4096 m | 8192 m | Tag and source | Difficulty | Mechanism |
|---|---|---|---|---|---|---|---|
| 1 | Main EA heap cores charged to untagged callers (`0x5C32E2` = return address in the main-heap `Malloc` helper `0x5C32D0`, **not imposters**; EASTL `0x626C9A`). Measured owner behind the helper: the lot message pool, 20-26 MB, 99% free after the load | 80-112 | 230-412 | 830-1,612 | [measured] 2048, s3 docs/215 #3c; site read 2026-11-26 [verified], s3 docs/344 §9; growth [inferred] s3 docs/320 §4.3; pool part 80-104 at four towns, 320-415 at sixteen [inferred] | **read (M1): no imposter cache at this address.** The row is 3-5 cores of 16 MB that the main heap adds at world load; it follows content loaded, not lots shown | **no cap to build.** `[LotPool] Trim` (s3 docs/541, built, off) hands the pool's free cores back to the heap: 78-102 MB at four towns, 315-410 at sixteen [inferred], reused by later requests, no address space back at once; the rest of the row has no mechanism |
| 2 | Animation clip cores | 48-112 | 78-212 | 198-612 | [measured] 2048, s3 docs/215 #3b; growth [inferred] s3 docs/320 §4.3 | medium: follows the Sims that exist | **lazy** through row 3 |
| 3 | Sim objects (0.15 MB each) | 10-15 | 40-58 | 160-233 | [measured] per Sim, s3 docs/66 M11; counts [measured]; scaling [inferred] | medium: EA already runs residents without a Sim object (`Sim.Placeholder`, s3 docs/349, eight rules); household and selected Sims exempt | **lazy**: far residents as `SimDescription` only (s3 docs/344 L2 Sims, docs/324 T4), not created at load |
| 4 | CAS geometry and outfit data bound to Sims | 26-50 | 36-80 | 76-200 | [measured] 2048, s3 docs/215 #12; growth [inferred] | medium: released with the Sim object [inferred] | **lazy** through row 3 |
| 5 | Objects, furniture and appliances (interactions, components, slots; ~45% of object bytes) | 10-22 | 40-90 | 160-360 | [inferred] 2-4.5 KB per object, s3 docs/344 §5; family share unmeasured | **hard**: save round-trip (one script index space per save, `ScriptComponent_LoadFromStream` `0x950280` queues id and index), direct managed references, world-wide queries | **resident**; reserve target R1 (page, allow-list) |
| 6 | Objects, leaf decor, plants, rugs, fences, clutter (~40% of bytes) | 9-20 | 35-80 | 140-320 | as row 5 | **hard**, the easiest of the object rows: no fields of their own, nothing refers to them (s3 docs/344 §6.3) | **resident**; reserve target R1 |
| 7 | Objects, routing portals (doors, stairs, elevators, gates; ~9%) | 2-4.5 | 8-18 | 32-72 | as row 5 | **blocked**: routing data is loaded before the objects and refers to them (s3 docs/105); a house must stay enterable | **resident** |
| 8 | Objects, rabbit holes, urnstones, vehicles, markers, inventories (~6%) | 1.5-3 | 6-12 | 24-48 | as row 5 | **blocked**: carry Sims, dead Sims or world state; inbound references | **resident** |
| 9 | `SimDescription`s, households, relationships, genealogy | 5-20 | 20-80 | 80-320 | [inferred], unmeasured | **blocked**: every description-driven system reads them (s3 docs/349 §2); EA's far state *is* the description | **resident**; population part of the content cap |
| 10 | Rest of the managed heap growth (lot and venue script objects, situations, 32 MB step rounding) | in base | +50-150 | +250-750 | [inferred]: remainder of s3 docs/320 §4.3 Boehm +150-400 | blocked: one object graph | **resident**; content cap |
| 11 | Alarms | < 1 | < 2 | < 8 | [inferred], unmeasured | easy to hold (s3 docs/346), nothing to save | **resident** |
| 12 | Lot shells (`World/Lot` 0x4C0 bytes each) and world tree records (0x50 bytes each) | 1-4 | 4-16 | 16-64 | [verified] sizes, s3 docs/190 #28; counts [inferred] | hard: lot table, routing and scripts hold them | **resident** |
| 13 | Routing per-lot data (lot quadtrees, footprint rows, portal records) | 20-33 | 80-132 | 320-528 | [inferred]: our replay clone of it is 20-33 MB [measured, s3 docs/66 §7]; overlaps the native side data of rows 5-8 by an unknown part | **blocked**: the sim reads it every tick; portal record saved with a 14-bit chunk (docs/010) | **resident**; shrinks with R1 for paged objects only |
| 14 | Routing graph R | < 1 | 3 | 12 | [inferred] docs/006 §3 | - | **resident** |
| 15 | Height samples (2 bytes each) (corrected 2026-11-26: heights and the optimizer copy are loaded on demand and freed on unload; docs/012 §8 (s3 docs/360), docs/015 §7) | 8.4 | 33.6 | 134 | [verified] formula, docs/005; in-game copy may be larger | hard: one allocation, read by terrain, physics, routing | **resident** |
| 16 | Water grid G (~16 bytes per 4 m cell) | 4 | 17 | 67 | [inferred] docs/006 §3 | hard: built once from the world | **resident** |
| 17 | Paint layers (4 / 16 / 64 MB per full layer; 4-8 layers assumed) (corrected 2026-11-26: the stitched 4096 m map has 46 layers; docs/018) | 16-32 | 64-128 | 256-512 | per layer [verified] docs/005, docs/006; layer count [inferred] | paging hard (new format, docs/008 B2); a layer limit is a world file rule | **cap**: at most three full layers at 8192 m (192 MB) |
| 18 | Scene graph and quadtree | 5-15 | 6-20 | 8-30 | [inferred], unmeasured; EA streaming already drops scene nodes of inactive lots (s3 docs/344 §1) | - | **resident** (EA already streams) |
| 19 | Physics (terrain height-field shapes, kd-trees, object shapes) | 5-20 | 10-80 | 20-320 | [inferred], unmeasured (s3 docs/190 #28) | unknown | **resident** unless M2 shows the high end |
| 20 | Model and texture resource caches (ResourceCache in use, compositor textures inside) | 360-400 | 360-500 | 360-500 | [measured] 2048, s3 docs/66 §3.3; bound by camera and active lots [inferred] | Apex's area; EA already evicts | **resident** |
| 21 | Audio binary cache | 7-15 | 7-15 | 7-15 | [measured] 2048, s3 docs/215 #13 | bounded by EA's own cap | **resident** |
| 22 | Fixed owners (module images, Mono native heap, stacks, allocator arenas, string tables, package indexes, managed heap outside the world rows) | ~1,100-1,400 | same | same | [measured] s3 docs/320 §4.1 | not world-size | - |
| 23 | Save-time transient (pagefile view 86.8 MB, script stream, writer tables) | 100-107 | 180-357 | 500-1,357 | [measured] 2048, s3 docs/215 #9, docs/123; growth [inferred] s3 docs/320 §4.3 | medium: follows the record count | content cap; R1 lowers it by about a third (docs/007 §9) |

Sums over a 2048 m EA world, rows 1-21 (steady) [inferred]: **4096 m +510-1,247 MB; 8192 m +2,532-5,825 MB.**
Row 23 comes on top during a save: +80-250 MB and +400-1,250 MB. Cross-check: s3 docs/320 §4.3 estimated
+460-1,350 MB for a 4x world from the owner side.

The family shares of rows 5-8 and every "unmeasured" row are estimates. Rows 1, 5-8 and 19 are replaced by
numbers from §4.

## 3. The smallest set

Ranked by MB saved at four towns' worth against difficulty:

| Rank | Target | Rows | Saved, 4096 m filled | Saved, 8192 m filled | Difficulty | In the set |
|---|---|---|---|---|---|---|
| S1 | ~~Imposter and unnamed-core cap~~ **not a build** (M1, s3 docs/344 §9). What is left of it: `[LotPool] Trim`, already built | 1 | 0 from a cap; 78-102 reusable inside the heap [inferred] | 0 from a cap; 315-410 reusable [inferred] | none (exists, off by default) | **no**; pool peak measured at M2 |
| S2 | Far residents as `SimDescription` only, from load | 2, 3, 4 | 70-173 | 350-868 | medium (EA path exists) | **yes** |
| S3 | Content budget in the world check: lots, objects, residents | 5-13, 23 | - | about 900-2,600 (16 towns down to 2-3) | easy (a rule, no hook) | **yes, 8192 m** |
| S4 | Paint layer cap, three full layers | 17 | - | 64-320 | easy (a rule) | **yes, 8192 m** |
| R1 | Page far furniture and decor (allow-list; docs/007 reduced) | 5, 6, part of 13, 23 | 55-125 | 235-530 | hard | reserve |
| - | Terrain paging (height, water, paint by 2048 m page) | 15-17 | 0 | 110-150 beside S4 | hard, no design | **dropped** |
| - | Page portals, special objects, inventories | 7, 8 | 10-23 | 52-112 | blocked | **dropped** |
| - | Lot shell paging | 12 | 3-12 | 15-60 | hard | **dropped** |
| - | Per-lot routing data out of memory | 13 | 60-100 | 300-500 | blocked | **dropped** |

S2 is counted at the full growth of its rows: the Sims near the household in a larger world are about one town's
worth, which is the 2048 m column [inferred].

### 3.1 Filled 4096 m

| | Steady growth over 2048 m | Largest free block after 10 min |
|---|---|---|
| Nothing streamed | +510-1,247 MB | 250-1,190 MB |
| S1 + S2 | **+290-774 MB** | **730-1,410 MB** |
| S1 + S2 + R1 | +235-649 MB | 850-1,465 MB |
| S2 only (S1 is not a build, M1) | +440-1,074 MB | 430-1,260 MB |
| S2 + R1 (same) | +385-949 MB | 550-1,315 MB |

S1 + S2 meets the +700 MB line except at the very top of the range (774). The save adds 80-250 MB for its
duration; worst case 480 MB free at the save low point, above the 400 MB line. R1 is built only if the first
filled 4096 m run measures under 800 MB free with S1 and S2 on.

After M1 the S1 rows above do not hold. S2 alone meets the +700 MB line only in the lower half of the range, so R1
is likely needed if row 1 grows as estimated; M2 on the first filled 4096 m load decides [inferred].

> Re-check 2026-11-26, docs/012 §3.3: R1 pages objects after load, so it returns none of row 1 and none of the
> managed share. If M2 misses the line, the 4096 m plan needs whole-lot paging with the world born paged
> (docs/012 part C: +232-722 MB at two towns resident), not R1. `[LotPool] Trim` goes on for every large-world run.

### 3.2 8192 m

> Overruled 2026-11-26: the content budget is not the 8192 m target. See docs/012 §3.

Sixteen towns with S1 + S2 still grow 1,432-3,457 MB: no fit. With the content budget, terrain at full size
(rows 14-16 resident: 213 MB), paint capped to three layers and S1 + S2:

| Content budget | Steady growth over 2048 m | Fits +700 |
|---|---|---|
| 2 towns' worth (300 lots, 22k objects, ~130-190 instantiable residents) | **+437-582 MB** | yes |
| 3 towns' worth | +503-795 MB | at the middle of the range |
| 4 towns' worth | +570-1,007 MB | only at the low end, or with R1 (-55-125) |

The budget starts at two towns' worth and is raised when a run shows free memory. An 8192 m world is then large
and thin: about one eighth as dense as an EA town. Density, not area, is what the 32-bit address space limits.

## 4. Measurements that replace the estimates (before any build)

| # | What | How | Cost |
|---|---|---|---|
| M1 | Row 1: what `0x5C32E2` allocates for, who frees it, whether it is bound by lots shown or lots loaded. **Done 2026-11-26, s3 docs/344 §9:** untagged main-heap `Malloc` helper; pool cores and heap cores are never freed before exit; bound by content loaded | static read of its callers in sims3-modernization (gap G3 of s3 docs/215) | done |
| M2 | Rows 1, 13, 19 by owner on a large world | `[MemDiag] AllocSitesOwners` (s3 docs/190 §5.6) on the first filled 4096 m load | 1 job, waits for the test world |
| M3 | Rows 5-8 per class: bytes, clean-cut share, inbound holders | docs/007 P0 census, offline over existing saves | 2-3 h, no game |
| M4 | Rows 2-4: what a far resident without a Sim object frees | sims3-modernization far-Sim memory A/B (its docs/340 FS / LZ-8 rows) | part of that plan |
| M5 | Row 23: how the save view scales | `diag: mem` low point over one save on the 4096 m world | same job as M2 |

## 5. What changes in the plans

- **docs/007 (paged lots):** verdict for 4096 m changes from "go, behind proofs" to **reserve (R1)**. P0 stays as
  measurement M3. P1-P6 and P5b (21-34 h of agent work, 15+ jobs, the save matrix) are parked until §3.1's
  trigger. If it is built, it pages only the two heavy families on an allow-list; every class with an inbound
  holder or a shared owned record stays resident instead of getting a token. Token kinds needed: `object` (the
  `Lot` and same-lot residents) and `null`; `description` and `household` tokens are dropped, because allow-list
  classes hold neither. Shell and imposter paging (P7) and the offline page writer (B5) are dropped.
- **docs/008 B6:** "a filled 8192 m world needs paged lots and far Sims" is replaced by §3.2: content budget,
  S1, S2, paint cap. Terrain paging is dropped. P5 becomes "S1 + S2 on, content budget raised step by step";
  P6 "all quarters filled" is dropped as a goal. (Overruled 2026-11-26: docs/012 brings P6 back and makes
  docs/007 a need at 8192 m.)
- **sims3-modernization docs/344, docs/340:** the object L2 pilot (Z0-Z3) and packages LZ-2 .. LZ-7 and LZ-9 are
  parked; L2 Sims stays "go, first" and must hold from load; LZ-1 (probe) and LZ-8 (memory A/B) stay. New there:
  M1.

## 6. Claims

| Id | Claim | Tag | Check |
|---|---|---|---|
| C-011-1 | A filled 4096 m world grows 510-1,247 MB steady over a 2048 m EA world | inferred (row sum; cross-check s3 docs/320 §4.3) | M2 |
| C-011-2 | The imposter and unnamed cores grow with lots loaded and can be capped | **half disproved by M1**: no imposter cache and no cap site (s3 docs/344 §9, verified); growth with content loaded stays inferred | M2 |
| C-011-3 | Far residents as descriptions only save 70-173 MB at four towns | inferred | M4 |
| C-011-4 | Object bytes split about 45 / 40 / 9 / 6% over furniture, leaf decor, portals, special | inferred, unmeasured | M3 |
| C-011-5 | Per-lot routing data is about the size of our clone of it (20-33 MB per town) | inferred | M2 |
| C-011-6 | Allow-list classes of R1 need no `description` or `household` token | inferred from the s3 docs/344 §6.3 leaf conditions; furniture not checked | M3 |
| C-011-7 | An 8192 m world with two towns' worth of content grows 437-582 MB | inferred | docs/008 P4 run |

## 7. Open

1. M1 is done: S1 is not a build (s3 docs/344 §9). Open instead: the lot message pool peak on a filled 4096 m world (M2).
2. Paint layer count of real worlds is assumed (4-8); read it from the four stitched worlds (docs/004). (corrected 2026-11-26: docs/018: 46 layers on the stitched world, at most 9 per 16 m tile)
3. Physics and scene rows have no measurement at any size.
4. Whether furniture can join the R1 allow-list (C-011-6) or only leaf decor: M3.
5. The save pagefile view (86.8 MB today) may scale with the world file, not the record count: M5.
