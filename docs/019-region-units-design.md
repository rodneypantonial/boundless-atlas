# 019. Regions as units: 512 m squares with detail rings, region-local indices, proxies, crossing (2026-11-26)

Rodney's idea (2026-11-26): go around EA's format caps by treating each region as its own unit. Each region has
its own index spaces (routing chunks, paint tiles, physics root, float precision); a Sim or object that crosses is
instantiated in the other region; regions with none of the player's Sims are not instantiated and their contents
are simple objects (low-poly proxies, simulated as data by the far-Sim and far-object machines).

Added the same day and now the **target model** (§T): a grid of 512 x 512 m squares around the viewer, detail
stepping down in rings with fog over the far ones, and squares stepping up one level at a time ahead of arrival.
Since docs/023 §5 (same day) the near levels use 128 m cells inside those squares; §0, §T and §H carry the sizes.

Design only. No game run, no code. Two new reads of our Steam 1.67 `TS3W.exe` copy: the paint index site (§2.2,
capstone) and a string scan for fog and distance names (§T.3); everything else is built from docs/006, 008, 010-016 and sims3-modernization ("s3") docs/44, 99,
320, 344, 345, 350, 355. No EA bytes or decompiled code are quoted. EA 1.69 not checked.

Tags: **[verified]** = read in the disassembly in this pass; **[verified NNN]** = verified in that doc, not re-read
here; **[measured NNN]**; **[inferred]**.

## 0. Verdict

- **Recommended: two levels.**
  - **Level 1 = option (a), one EA world up to 8192 m, with the region as the unit of residency, paging,
    authoring and sidecar files, not of coordinates.** This is the docs/012 path (paged lots, far Sims, far
    objects) with a region key added. It is seamless: no loading screen at a region edge.
  - **Level 2 = option (b), EA's world switch between such worlds**, with neighbours drawn as baked proxy
    objects. It is the only route past 8192 m, and it is already plan B of docs/012 (O8). It has a loading screen.
  - **Option (c), a floating origin, is not needed below 8192 m and is a design of its own past it.** Nothing
    needs it below 16 km for precision (f32 step 1 mm), and a rebase at a load is option (b) with local
    coordinates. **Corrected 2026-11-26 (Rodney): a live rebase is in scope, since we patch in memory. The
    design is docs/022 §8** (sliding window in the top binade, shift by 2048 m, tables permuted, transforms and
    managed vectors shifted in place). It is the seamless route past 8192 m; option (b) stays its fallback.
  - **Storage and run modes (docs/022, Rodney's Q6):** one 2048 m world file per region with the main world at
    grid (0, 0) and a manifest; the same files serve the switch mode (b), the block mode (a) and the window mode.
- **Region-local indices pay off in one place only, and that place is already designed that way**: the docs/010
  portal hooks rebuild a chunk from 14 stored bits relative to the portal's own position. Paint gains nothing
  from a region-local index (§2.2). The physics root is one data write. Float precision is not a cap.
- **What really bounds one EA world is not an index width in a file but the single routing graph and a few
  whole-world allocations**: the 16-bit chunk forms inside the planner (8192 m, the hard one), the water grid,
  the per-layer paint tables, and the height array with its optimizer copy whenever the game loads them (edit
  modes and saves with dirty terrain, s3 docs/360: 403 MB at 8192 m, 1.6 GB at 16 km). A region-local index
  cannot split a search or an allocation. So one EA world ends at 8192 m, and "each region is its own unit" in the full sense means
  "each region is its own EA world", which is level 2.
- **Scale:** level 1 = 8192 m (64 km², 16 towns' worth), seamless, with one to two towns' worth of lot contents
  resident (docs/012 §3). Level 2 = any number of such worlds (or of smaller ones), each crossing a world load.
- **Target model (§T): four detail levels around every viewer point** (the camera and each household Sim), in
  two unit sizes since docs/023 §5 (2026-11-26): **128 m cells for the near levels** (full within 640-768 m of the
  point, reduced in the next 256 m and along the lead segment) and **512 m squares for the far levels**
  (imposters out to 2-2.5 km, terrain only under fog beyond). A lot belongs to the cell that holds its centre.
  It is level 1 with a finer unit and fits option (a) only: the steps need one coordinate space, resident
  terrain and one routing graph. One standing viewer cluster is 137-308 MB of lot content, less than the
  192-432 MB an EA town holds today [inferred]; each further cluster far away costs the same again, so ring
  sizes come from measured free memory and shrink from the outside in, never inside a household Sim's own cells.
- **First step: static check S1** (§7), the display path of stored lot imposters: does a lot shell draw its
  stored imposter when its objects are not loaded, and what one shown imposter costs. It decides how the
  imposter ring, map view and paged regions look.
- **Rodney's answers (2026-11-26).** Q1: a split household is allowed at the world-switch level; the Sims left
  behind are frozen as in EA's travel, exact and never faked (§4.3). Q7, the hard limit for a spread household
  (§H): EA allows 10 members (8 humans, 6 pets at most). A 3 x 3 block of 128 m cells each is 54-152 MB, less than the 16
  squares a vanilla town holds, so the full spread **fits at the minimum** everywhere; 5 x 5 cells each fits on
  4096 m and at the middle of the ranges on 8192 m; a full D3 ring each does not fit. Under the block there is a harder
  floor (the Sim's lot and targets, 10-50 MB for ten Sims) that always fits.
- **Out-of-process store (docs/025, Rodney 2026-11-26):** the page path runs through an Atlas plugin in Apex's
  64-bit restart host. It takes 1-30 MB of the page manager and page-in queue out of the game [inferred]; the
  budgets of §T and §H do not change otherwise. Atlas stands down as a whole when that host is missing.

## T. Target model: 512 m squares, detail rings, progressive preload

Rodney 2026-11-26. This is the fog-of-war streaming goal of s3 docs/320 §5 and §7 with a fixed unit and explicit
levels. All numbers are [inferred] from docs/011 §2 and docs/012 §3.1 at even density (a town = 16 squares, about
9 lots, 700 objects and 4-6 Sim objects per square); a downtown square is several times the average, so the
scheduler budgets in bytes and lots, not in squares.

**Two unit sizes (2026-11-26, docs/023 §5).** Rodney asked whether 512 m is too big to load fast. As a step it
is: a built-up square is 0.8 s of sim-thread time and a centre square several seconds, all committed at once.
The near levels D2 and D3 now use **128 m cells** (16 per square); the far levels D0 and D1 keep the **512 m
square**, whose steps carry no sim-thread work. A lot belongs to the cell that holds its centre (the largest lot
is 64 m, so it reaches at most 45 m into a neighbour). A square is at least D1 when any of its cells is D2 or
D3. The cell size does not change the cost of a lot or the lots per second for a given reach; it makes each
step-up small (0.6-1.9 lots) and stops the D3 reach from rounding up to whole squares. Content per cell is the
per-square rate below divided by 16: D3 0.75-1.7 MB, D2 0.44-1.0 MB.

### T.1 Levels and rings

**Viewer points:** the camera target and every household Sim, selected Sim and Sim of unknown scope (the viewer
points of s3 docs/355 §2.1). A square's level is the highest level any viewer point asks for. Distance is counted
in squares (ring 0 = the point's own square).

| Level | Square holds | Built from | Content MB per square | Simulation |
|---|---|---|---|---|
| **D0** terrain only, under fog | terrain cells of the whole world (heights only while the game has them loaded, s3 docs/360), lowest terrain LOD, lot shells (resident, not drawn), Sims and lots as records | world load | 0 on top of the terrain floor | far-Sim and far-object machines, evaluated on demand |
| **D1** imposter | D0 + paint tiles of the square (tile pager) + stored lot imposters shown | paint sidecar, world / save package | paint about 0.6; imposters unmeasured (S1) | as D0 |
| **D2** reduced | D1 + lot contents paged in: objects exist, per-lot routing data exists, lots are `FarParked` or `FarLight`, EA's lot streaming keeps their scene nodes out until the camera asks | lot pages through lot vtable `+0x24` (docs/016) | 7-16 (rows 1, 5-8, 10, 13: 115-253 per town) | objects do not tick; no NPC Sim objects |
| **D3** full | D2 + lots `Live`, NPC Sims of the square gone live | far-object go-near, far-Sim go-live (s3 docs/350 §9.2, docs/355 §4) | 12-27 (D2 + rows 2-4: 84-177 per town) | EA's own, vanilla |

| Ring from a viewer point | Unit | Reach from the point | Level | Units | MB |
|---|---|---|---|---|---|
| cells 0-5 | 128 m cell | 640-768 m | D3 | 121 cells (1.98 km²) | 91-204 |
| cells 6-7, plus up to 4 more cells along the lead segment of a moving point | 128 m cell | 896-1,024 m standing | D2 | 104 cells standing (1.70 km²) | 46-104 |
| squares 0-4 that hold no D2 or D3 cell | 512 m square | 2,048-2,560 m (corrected 2026-11-26: the D1 ring ends at 2,304 m; docs/021 §8) | D1 | up to 81 squares less the near ones | paint about 0.6 per square, imposters 1.9-3.7 per square (docs/021) |
| squares 5 and out | 512 m square | - | D0, fog complete from square ring 5 | the rest (256 squares at 8192 m) | 0 |

Before docs/023 the near rings were whole squares (D3 = 9 squares, D2 = 16 squares, 220-499 MB for one viewer).

- Cell rings 0-5 cover the far-Sim live radius with its ring (450 m + 175 m, s3 docs/324, docs/355 §0) from any
  place in the centre cell, so the far-Sim boundary keeps working inside D3 and never meets a D2 cell.
- **Under the ceiling.** A 2048 m EA world holds 16 squares at D3: 192-432 MB by the same rates, already in
  today's baseline. One standing viewer cluster is 137-308 MB, so **55-124 MB less** than today. On top comes the
  terrain floor of the world (+233-607 MB at 8192 m, docs/012, lower if s3 docs/360 holds live; much less at
  4096 m) and the page manager (+10-30 MB). Against the docs/012 line (+700 MB growth keeps 800 MB free) one
  cluster fits at 8192 m except at the top of the floor range, and with room at 4096 m.
- **A second cluster far away** (household split, or the camera away from the household) adds the same
  137-308 MB. Two clusters at the middle (445 MB) are about what the old model needed for one. The rings are
  still not constants: the scheduler sizes them from the largest free block after load and during play
  (docs/012 §3.1 "K is not a constant") and shrinks in this order: D2 cells of points with no camera, D2 cells
  of the camera, D1 squares (paint and imposters), the D3 cells of the camera down to rings 0-1, the D3 cells of
  household Sims that are not selected down to the 3 x 3 block of §H. **Never below that** (§T.5).

### T.2 Progressive preload

A square moves one level at a time: D0 to D1 (data and paint), D1 to D2 (lots and objects), D2 to D3 (live).
"Shells" is not a step in one EA world: every lot shell is resident from the world load (docs/012 §4); it is a
real step only at level 2 of §0.

- **Time to view (TTV)** per square and viewer point = (distance from the point's lead segment to the square's
  ring border) / closing speed. The lead segment is the one of s3 docs/355 §2.3, with a longer lead per level
  because a square is slower to raise than a Sim: start values D0 to D1 at 60 s, D1 to D2 at 30 s, D2 to D3 at
  10 s [inferred; calibrated by RG-2]. A route of a household Sim adds its destination square at TTV 0 before the
  route is planned (s3 docs/320 §7.4). The queue is ordered by TTV, as the go-live queue is (s3 docs/355 §2.6).
- **Step down** only after the square has been one ring outside its level for the dwell time, and never during a
  save, travel, Edit Town or a reset (s3 docs/320 §7.2). The 512 m of slack plus the dwell is what stops a square
  from flapping, the same construction as s3 docs/355 §2.5.

| Step | Off the game threads (worker) | Sim or main thread | Expected stall per step |
|---|---|---|---|
| D0 to D1 | read and decode the square's paint tiles; read imposter resources if S1 allows it | block-table entries set under the pager lock; terrain chunk rebuilds are EA's and happen anyway (main) | none new [inferred] |
| D1 to D2 | read the lot page, decompress, check ids against live objects (docs/016 §4 step 6), order lots by TTV | per lot: lot vtable `+0x24` `0xC70320` (begin, create, bind, post-load, end) (corrected 2026-11-26: gameplay init `PostLoad` runs in the next simulate pass, not in the call; docs/023 §1) on the sim thread; scene add when EA's streaming asks (EA's own pump) | **the lot is the unit**: 20-100 ms of sim-thread time for an ordinary lot, 0.3-1 s for a very large one [inferred]. One lot per slice, slices spaced by a frame budget. The render thread keeps drawing; the player sees the clock stall, not a frozen camera |
| D2 to D3 | evaluate the far-object model for the lot (pure function, s3 docs/350 §7.1); evaluate far Sims | apply through EA setters, release `FarHold`; Sim go-live at `GoLiveOpsPerFrame` per sim frame | a few ms per lot and per Sim [inferred]; budgeted already (contract line 7) |
| any step down | write the page (docs/007), after the sim-thread save cycle of docs/016 §3 | per lot: `0x94ED90`, lot vtable `+0x28`, `0xAB1EB0(lot, 0)` for the routing node (docs/015 §3), object destroy through EA | as D1 to D2, never urgent |

In the D1 to D2, D2 to D3 and step-down rows the unit that steps is the 128 m cell (0.6 lots at even density,
1.1 built-up, 1.9 in a centre); the D0 to D1 row steps 512 m squares. Step-down needs two cells of slack plus
the dwell, since a car leaves a cell in 7.5 s. docs/023 has the page-in steps, their threads and the estimate
per lot (ordinary 20-80 ms, dense 95-455 ms, unsliced; our own staged loader 15-57 ms in pieces of one object).

A car heading into fresh ground raises a strip of cells about 1.5 km wide per 128 m: about 27 lots per 512 m
driven, in 25-35 s: the 1-2 lots per second of §4.1, the same as with whole squares but in 6-11 lots per
border instead of 27-45. If RG-2 shows the lot
step cannot hold that under the slice budget, the D2 lead grows (rings 2-3 at D2, more memory) or cars see
imposters for a few seconds after arrival. Household results do not change either way: the destination square of
a household route is raised before the route is planned.

### T.3 Fog, blur and the camera

What the fog has to do: hide that rings 5 and out have no lots, and soften the D1 ring. It is visual only and
tied to camera distance; it never lowers the simulation level of a square (§T.5).

- **EA has distance fog** [verified names, readers not traced]: `FogParams`, `Terrain/FogMaterialDef`,
  `Renderer/mRegionalFogMap`, a `terrainLightFog` shader variant, a `noFog` switch, weather fog parameter sets,
  `World_ObjectSetFogAreaEffect`, and a far clip (`CameraFarClip`, `farClip`). Worlds set fog colour and
  distances in their sky and weather tuning [community]. So on EA's own renderer, fog from about 1.5 km to full
  at 2.5 km is a tuning change in the world file plus, if it must follow the ring sizes at run time, one write to
  the fog parameters [inferred]. No new rendering.
- **Blur:** the only blur names are screen filters (`ScreenFilterBlurX` / `Y`, `blur1d`) and the ambient
  occlusion solver. Nothing suggests a depth-based blur [inferred from names]. A distance blur is new rendering.
- **On the test baseline the bridge draws the frame.** A path-traced renderer does not run EA's fog shaders
  [inferred]; whether Apex maps EA's fog state to its own volumetrics is not known here. Apex owns rendering. We
  build nothing there: RG-F reads what EA sends and runs one look job, then we propose "distance fog with start
  and end from two numbers the game side supplies" (and distance blur if wanted), with the screenshots as proof.
  Until then the fog is EA's own, which is enough for the native path and for judging ring sizes.
- **Camera.** The live camera's far views come from a low pitch at maximum zoom; fog covers those. **Map view**
  (`Camera_EnableMapViewMode`, its own clip distances `0x96C273`, s3 docs/320 §1.2 [verified 320]) shows the
  whole world and turns on the imposter mode (`world+0xD8`, s3 docs/44 §6): there the fog must be off and every
  lot shows its stored imposter with no step-up. That needs S1 to hold and one shown imposter to be cheap: at
  8192 m it is about 2,400 lots. If it does not hold, map view at 8192 m shows imposters inside the D1 rings and
  lot markers beyond. (corrected 2026-11-26: map view sets only `WM+0xDA`; `WM+0xD8` comes only from the fly-through camera and two script calls; docs/021 §6) **Edit Town** works on resident squares; an action on a far lot raises its square first
  and waits (s3 docs/320 §7.6 "page everything in first" cannot hold at 8192 m). Which actions may wait is open
  (§8 item 8).

### T.4 What it means for the options

- **(a):** the squares are level 1 with a 512 m unit instead of a 2048 m one. Every step relies on what only one
  EA world has: one coordinate space, terrain and routing graph resident, shells resident, per-lot paging. The
  finer unit is a gain: the resident set follows the viewers (9 + 16 squares) instead of whole towns.
- **(b):** cannot step. A world load is all or nothing, and another world's lots cannot be raised one at a time
  into this one. What (b) keeps from this model is the look: its baked proxies are a D0 / D1 picture of the
  neighbour under the same fog. A world switch is then the one step the model cannot make seamless.
- **(c):** unchanged, dropped.
- So the 512 m model **favours (a)** and makes (b) the outer level only, as §0 says.

### T.5 Edge cases

| Case | Rule |
|---|---|
| Camera jump (map view click on a far lot, follow, Tab camera) | Jump rule of s3 docs/355 §2.7. The target lot's square goes to the head of the queue at TTV 0 and is raised straight through the levels, target lot first (under 1 s for the lot [inferred]); the 3 x 3 follows at 1-2 lots per second, 40-80 s to complete [inferred]. No loading screen: the camera arrives over imposters and lots fill in, as EA's own lot streaming fills a lot (floors and walls first). NPC restores at the target use the out-of-view rule. |
| Household Sim sent far (taxi, teleport, a route across the map) | Destination 3 x 3 is raised to D3 before the route is planned; the wait is before the plan, the route is vanilla. Squares along the way rise by the Sim's lead segment. |
| Travel (EA's world switch, vacation, university) | No step during travel. Before EA's travel save: pending steps are dropped, D2 and D3 lots are saved or paged by the rule of §8 item 9, far machines flush their snapshots (s3 docs/345 §9.4). After the return load every square starts at D0 or D1 and the rings are rebuilt, viewer points first. |
| Household Sims in two (or eight) distant squares | Each household Sim is a viewer point: its 3 x 3 block of cells is D3, always. **A cell holding a household, selected or unknown-scope Sim, its lot, or a target of its route or alarms is never below D3 and is never a shrink candidate.** Fog is by camera distance and is only drawn; the camera looking at a far household Sim sees its squares in full because the camera is then a viewer point there too. Memory: eight Sims in eight distant places with full D3 rings are 968 cells, 3.8 towns, which does not fit. The rule per Sim and the numbers are §H: a 3 x 3 block of cells fits for all ten members, and the hard floor under it (the Sim's lot and targets) is never dropped. |
| Save during a preload | The sim-thread part of a step is one lot and returns before a save can start (the save runs on the same thread), so a save never sees half a lot [inferred]. Queue entries and worker buffers are not state: they are dropped and rebuilt. The save holds the lots that are resident at that moment; the write-ahead manifest (docs/007 §6) records level and stamp per lot, so a load restores resident lots from the `.sims3` and everything else from pages. No step runs between the manifest write and the end of EA's save. |
| Pause, CAS, Build / Buy, menus | No D2 to D3 step and no machine work (s3 docs/345 §11). D0 to D2 steps may go on while paused only if they change no sim state; first build: they stop too. |
| Mod missing, or pages missing | As docs/007: far lots load unfurnished; logged; clean-up on load. |

## H. Hard limit: a household spread over distant squares (Rodney's Q7, answered 2026-11-26)

Question: with one 512 m square per Sim, what is the hard limit for a household whose Sims all stand far apart?
Recomputed 2026-11-26 for the 128 m near cells of docs/023 §5; the per-Sim unit is now a block of cells.

### H.1 Inputs

- **Household cap** [verified, decompiled `Household.CanAddSpeciesToHousehold`]: 10 members in all, at most 8
  humans and at most 6 pets. Pets are household Sims for our rule, so the worst case is **10 viewer points**
  (8 humans + 2 pets), or 11 when the camera looks at a place with none of them. Mods that lift the cap (NRaas)
  lift this number with it.
- **Content at even density** (§T.1) [inferred]: per 512 m square D3 12-27 MB (low and high rate), D2 7-16 MB; per 128 m cell D3 0.75-1.7 MB (1.22 in the middle), D2 0.44-1.0 MB. One lot
  with its share of everything: 0.8-1.7 MB (115-253 MB per town of about 150 lots).
- **Free address space today** [measured, s3 docs/320 §4.2]: largest free block 1,531-1,676 MB after 10 minutes
  on EA worlds, Apex + bridge, our mods on. That number already contains one town of content, i.e. 16 squares at
  D3 (192-432 MB by the rates above).
- **Line to hold:** 800 MB largest free block (docs/012), so +700 MB of growth over today.
- **Floor of the bigger world** [inferred]: 8192 m +233-607 MB (docs/012 §3.1; s3 docs/360 may lower it);
  4096 m about +24-92 MB (docs/011 rows 12, 14, 16, 18, 19, heights not counted). Page manager +10-30 MB. (corrected 2026-11-26: with the out-of-process store about +3-7 MB; docs/025 §5)

Content budget for D3 squares: **B = 700 - floor - page manager + the town already counted.**

| World | B low | B middle | B high | In average cells (1.22 MB) at the middle |
|---|---|---|---|---|
| 4096 m | 770 | 934 | 1,098 | 766 |
| 8192 m | 255 | 572 | 1,089 | 469 |

### H.2 The three cases

MB of D3 content, low rate - high rate. "8" = eight humans, "10" = the EA maximum with pets.

| Case | Cells per Sim | Cells (8 / 10) | MB, 8 points | MB, 10 points | 4096 m (B 770-1,098) | 8192 m (B 255-1,089) |
|---|---|---|---|---|---|---|
| 1. Minimum: 3 x 3 cells (every lot within 128 m whole) | 9 | 72 / 90 | 54-122 | 68-152 | fits everywhere | **fits everywhere**, the worst corner included (152 against 255) |
| 2. 5 x 5 cells (256 m around the Sim) | 25 | 200 / 250 | 150-338 | 188-422 | fits everywhere | fits at the middle (305 against 572); fails only with the floor at its high end and dense cells |
| 3. Full D3 ring, cells 0-5 | 121 | 968 / 1,210 | 726-1,636 | 908-2,045 | 8 points fit at the low rate only | **does not fit** |

With whole squares the same three cases were 96-270 MB (own square), 384-1,080 MB (four squares) and
864-2,430 MB (3 x 3 squares); the minimum failed in the worst corner at 8192 m.

For comparison, the game today holds 16 squares (256 cells) at D3 on every EA world. Cases 1 and 2 are **less**
content than a vanilla town.

### H.3 Answers

- **Does a full spread fit at the minimum?** Yes. 8 or 10 blocks of 3 x 3 cells are 54-152 MB, under what one
  town holds today. **Budget per Sim with 10 points, at the middle:** 8192 m 57 MB = 47 average cells, cell
  rings 0-3 (7 x 7, 448-576 m around the Sim); 4096 m 93 MB = 76 cells, rings 0-3 to 0-4 (9 x 9). With 8
  points: 72 MB = 59 cells and 117 MB = 96 cells, rings 0-3 and 0-4.
- **At what density does it break?** Per viewer point the allowance is B / points. With 10 points: 8192 m
  26 / 57 / 109 MB (low / middle / high B), 4096 m 77 / 93 / 110 MB. A 3 x 3 block is 6.8-15 MB at average
  density, so at the middle it may be **4-8 times the average density** on 8192 m and 6-14 times on 4096 m
  before case 1 breaks. At average density it never breaks, the high end of the 8192 m floor included.
- **Is there a harder floor under the square?** Yes, and it is what the household rule really needs: the lot the
  Sim is on, the lots it routes to or has alarms on, and the pinned lots (docs/012 §4). That is 1-3 lots,
  1-5 MB per Sim, 10-50 MB for ten. It always fits. The block of cells is a quality level above it (live
  neighbours within sight), not the rule. So **there is no spread that forces us to touch a household Sim**; the
  worst outcome is a household Sim whose street beyond 128 m is at D2 (objects there, parked) instead of D3.
- **Rule per Sim, grow and shrink in this order** (the scheduler recomputes B from the largest free block at
  load and when it changes by more than 50 MB):
  1. Hard floor for every household, selected and unknown-scope Sim: its lot, route and alarm targets, pinned
     lots. Never dropped, not counted against B.
  2. A 3 x 3 block of 128 m cells at D3 for each (the largest lot is 64 m, docs/002, so every lot within
     128 m of the Sim is whole): 9 cells. Under pressure it can drop to the own cell plus the neighbour cells
     within 64 m (1-4 cells), which is the hard floor's lots again.
  3. Cell rings 0-5 for the selected Sim and the camera.
  4. Cell rings 0-3, then 0-5, for the other household Sims, nearest to the camera first.
  5. D2 cells for the camera, then for the Sims; D1 squares last (paint and imposters).
  Shrinking runs 5 to 2. A step below 2 is taken only when the block is under the line anyway; it is logged
  (`ringFloor` counter) and the cells come back first.
- **To measure before these numbers are trusted:** (a) the largest free block after load on the big world itself
  with one town resident (docs/008 P0 gives the floor; docs/012 F1 the filled case); (b) MB per lot and per
  square from a real page-out (docs/007 P1 memory line, docs/012 M2), split dense against suburban, because the
  12-27 MB rate is an even-density estimate from docs/011; (c) the lot pool and main-heap core behaviour when
  squares are raised in bursts (s3 docs/344 §9: cores are never returned, so ten scattered squares raised one
  after another may hold more than their sum). None of these needs a new tool: `[MemDiag]` largest-free lines
  and the P1 probe cover them.

## 1. The three options

Two units. **Square** = 512 x 512 m (2 x 2 terrain cells), the unit of detail and paging at run time (§T).
**Region** = 2048 m (16 squares, one shipped town's worth; s3 docs/320 §7.2), the unit of authoring, bake sets and
base page packs. Both ids come from the 256 m cell scheme. Where the text below says region for residency, read
"the squares of the active rings".

- **(a) One EA world, regions inside it.** World bounds, terrain and the routing graph cover the full extent and
  are fixed at load (s3 docs/320 §7.7 item 2 [verified 320]). Lot contents and Sim objects exist only for the
  active set of regions. The format caps are lifted by the docs/008 / 010 patches.
- **(b) One region (or one block of regions) is the EA world; the others are separate world files.** Each world
  has local coordinates from (0, 0), so every EA cap fits with no patch at 4096 m or below. Neighbours are static
  proxy objects outside the world bounds. Crossing is EA's world switch.
- **(c) Floating origin.** One world whose coordinates are re-centred when the active region changes.

### 1.1 Why (c) is not used below 8192 m (a live rebase needs the design of docs/022 §8)

**Correction 2026-11-26.** The second point below ended in "not feasible live". That was a missing design, not a
limit of the exe: detours, data writes and our own replacements are all available. docs/022 §8 gives the design:
a census of position holders with a method for each (permute grid tables at a 2048 m step, shift transforms and
managed vectors in place), a window in [4096, 8192) where every shift is exact in f32, a scan of the vacated
range as the list of holders this section said does not exist, and a veto for positions in the locals of
household Sims' yielded tasks. The points below stand as the reasons why (c) is not the first choice.

- Positions are f32 everywhere and no fixed-point world coordinate exists (docs/006 rows 13-15 [verified 006
  grep, inferred "everywhere"]): the step is 0.5 mm at 8192 m and 1 mm at 16 km. There is nothing to win below
  16 km.
- A live re-centre has to move every native transform, the physics tree, the routing graph and its saved portal
  positions, the water grid, the terrain cells and every managed field that holds a `Vector3`. The routing graph
  has no origin of its own: chunk positions are world origin + chunk corner, and the cost functions omit the
  origin altogether (s3 docs/99 §27, §352 [verified 99]; "agree only when the origin is 0" [inferred there]).
  There is no ready list of position holders to walk. [inferred; corrected: needs the design of docs/022 §8,
  which builds that list by a scan]
- A re-centre at a world load is free (each world file is authored at (0, 0), docs/006 world rule) and is
  exactly option (b).

### 1.2 Subsystems that assume one global world

| Subsystem | Fact | (a) one world, regions inside | (b) region = EA world |
|---|---|---|---|
| World bounds 0x90624C1B | u32 metres, no compare, cached at load (docs/006 row 1 [verified 006]) | full extent, fixed at load | per world, <= 4096 m, nothing to do |
| Terrain heights 0x2AD195F2 | one allocation, 8 raw-pointer sites; optimizer keeps a second copy at 4 bytes per sample (docs/015 §2 [verified 015]) | loaded on demand, not at world load, and freed by the game's own unload (s3 docs/360 [static there, live probe pending]): a peak in Build mode, Edit Town and saves with dirty terrain, not a floor. The peak is 101 MB at 4096 m, 403 MB at 8192 m, 1.6 GB at 16 km, so past 8192 m terrain edit modes need height tiles (~12 sites, docs/015 §2.4) or are refused [inferred] | one region's: 25 MB at 2048 m |
| Terrain cells, WTXT 0x9063660D | grid from the header, key good to 65,535 m (docs/006 row 10, docs/017 [verified]) | grown with the world, resident | per world |
| Paint 0x3D8632D0 | file index u16; in memory one 32-bit table entry per tile per layer (docs/015 §1.1 [verified 015]) | §2.2: wide index (docs/008 B2), tile pager, layer count rule | fits |
| World-builder layers (mask 0x05DA8AF6) | layer 0 read by routing at random points, small (docs/015 §1.3 [verified 015]) | resident | per world |
| Scene quadtree | ini key `SceneQuadTree`, never sized from the world (docs/006 row 4 [verified 006]) | ini line per size | default; proxies outside the box pile into edge nodes [inferred from 006 row 4] |
| Physics tree | root 4096.0f, box [0, root], shapes outside are dropped (docs/006 row 2 [verified 006]; write proven in game, docs/014 [measured 014]) | data write to the next power of two; depth stays 11, leaves double per doubling | fits; proxy objects outside [0, 4096] get no physics shape, which is wanted |
| Routing graph R | one graph object in the routing world, no region id anywhere; planner references 16-bit chunk + 16-bit waypoint (docs/010 §2.3 [verified s3 99]) | resident whole. 4096 m: none. 8192 m: seven reader hooks (docs/010). Above: no (§2.1) | fits; no path exists across worlds |
| Water / footprint grid G | one allocation sized at load, all lot footprints rasterised in at load (s3 docs/100 [verified 320]) | resident: 17 / 67 / 268 MB at 4096 / 8192 / 16,384 m [inferred 006 §3] | per world |
| Per-lot routing data | lot table, freed only through `0xAB1EB0` (docs/015 §3 [verified 015]) | leaves with a paged lot if the pager calls it | per world |
| Lot manager, lot shells, lot hash grid | lists hold every `Lot`; hash key 16 + 16 bits of cells (docs/006 rows 8-9 [verified 006]) | all shells resident, contents paged (docs/012 §4) | per world; other regions' lots are unknown to the game |
| Camera bounds | checks read `WM+0xB4..+0xC4`; clamp routine not found (docs/006 row 12) (corrected 2026-11-26: clamp found in `0x976FC0`, bounds inset 50 m; docs/021 §8) | follows the bounds | **the camera cannot fly into a neighbour**: the clamp must be found and widened, or the proxies are scenery only |
| Lot imposters | built by the game into the world package and the save package, per lot (s3 docs/44 §6 [verified 44]); textures are D3D resources (s3 docs/344 §9.2 [verified 344]) | EA's own, if S1 holds (§3) | of this world only; neighbours need baked proxies |
| Save | one `<world>.nhd` per world in the save folder, `TravelDB.package` for Sims in transit (s3 docs/15 [verified 15]) | one `.nhd` with resident lots + page files in the sidecar root (docs/007) | one `.nhd` per region world: EA's own format, no sidecar for lots |

## 2. Region-local indices in one EA world (option (a))

### 2.1 Routing chunks

- docs/010's rebuild-on-read **is** a region-local index: the 14 stored bits are the chunk modulo 16,384, i.e.
  the position inside a 2048 m deep band, and the reader hook picks the band from the portal's own world
  position. It needs no writer, format or save change [verified 010 for the sites; exactness by construction].
- It cannot be generalised past 8192 m. Behind the seven readers every form is 16-bit chunk + 16-bit waypoint:
  planner node references, the per-chunk closed set of the A\* (`0x673500`), the lot-edge hash keys
  (docs/010 §1, §2.3 [verified s3 99]). These are not records with a position next to them; they are the working
  set of the search. A region id would have to enter at least the 26 functions that take the graph, plus a search
  above the A\* for paths that cross a region edge. That is a second planner (docs/010 §2.3).
- A sliding 8192 m routing window over a larger world is no way out: the graph is anchored at the world origin
  (§1.1), so moving the window is moving the origin, and portal references are saved (docs/010 §1.3).
- **Verdict:** one EA world routes up to 8192 m, with the docs/010 hooks. [verified parts, inferred whole]

### 2.2 Paint tiles

Read in this pass [verified]: at `0xC23BD4..0xC23BE1` the loader `0xC238E0` builds the tile index from two bytes
into a 32-bit register, compares it with the tile count `[this+0x18]` at `0xC23BE3`, and passes it as a 32-bit
argument to the block loader `0xC21C70` (`0xC23BF7..0xC23C05`). `0xC238E0` has one caller (`0xC29E57`). So only the
file is 16-bit; everything after those 15 bytes is 32-bit, and one stub there can turn any file index into a full
one.

- A region-local index needs the stub to know the region of each record. That is new information in the file,
  the same cost as the wide index of docs/008 B2 (version 4, docs/010 §6).
- Mapping layers to regions (each region brings its own layers) costs one whole-map table per layer: 1.05 MB per
  layer at 8192 m, so 16 regions x 12 layers = 201 MB of tables (docs/015 §1.1, §4 [verified sizes]). Region-local
  tables would need the nine reader functions changed, not the loader.
- **Verdict:** no gain over docs/008 B2. Keep the wide index, written by the stitcher. The region enters paint
  only as the key of the tile pager's sidecar (docs/015 §1.4) and as the layer count rule (64 layers at most).

### 2.3 Physics root and float precision

- Physics: no region form needed. One data write (docs/014). At 16,384 m the leaves are four times the size of
  today's, a cost question for s3, not a cap [inferred].
- Float: not a cap below 16 km (§1.1). Render jitter on close-ups at 8 km from the origin is possible in
  principle (view math in f32) and is checked by one far-corner screenshot in the docs/008 P0 job [inferred].

### 2.4 What "not instantiated" means in (a)

Rodney's rule maps onto work that exists:

| Rule | Mechanism | Where |
|---|---|---|
| Regions with a household, selected or unknown-scope Sim are fully live | never-far list and pinned lots; the active set of s3 docs/320 §7.2 | s3 docs/345 §10, docs/350 §4.3, docs/012 §4 |
| Other regions: no Sim objects | far-Sim machine: state is a pure function of (seed, snapshot, inputs, t), no object | s3 docs/345 |
| Other regions: no lot contents | paged lots, world born paged | docs/007, 012 §4, 016 |
| Their objects are data | far-object machine: `FarParked` lot, evaluated once at go-near | s3 docs/350 |
| They are still drawn | terrain LOD by camera distance (s3 docs/320 §5.1), lot shell + stored imposter (S1) | EA's own |

New in this doc: the **region is the key**. One manifest line, one page folder, one paint and height tile set, one
base page pack (docs/012 §4 bake set) and one far-model due-queue slice per region; page-in is ordered by region
and time to view (s3 docs/355 §2.6). No world-size constant appears (AGENTS rule).

## 3. Proxies for regions that are not instantiated

What EA has:

- **Terrain LOD:** `WorldTerrain_Update 0xC845C0` picks a chunk LOD by camera distance (s3 docs/320 §5.1
  [verified 320]). In (a) the far terrain is drawn by EA from the resident height array; no proxy is needed.
- **Lot imposters:** a low-detail model and texture per lot, built by the game on the main thread and written
  into the world package (`Lot_RebuildWorldImposter 0xAB2A90`) and into the save package on every save
  (`Lot_BuildImposter 0xAE0540`) (s3 docs/44 §6 [verified 44]). The show mode is one world flag (`world+0xD8`).
  For a lot that is not active the builder works from the lot's object id list, so **building** needs the
  objects; whether **showing** a stored imposter needs them is not read. That is S1.
- **`AllowImpostorUnload`:** a config key, true only at the lowest draw distance; no reader found at its storage
  offset in 1.67 (s3 docs/344 §9.4 [verified key and store, inferred dead]). Not a lever until a reader is found. (corrected 2026-11-26: reader `imposter+0x26` in `0xAD9F80` / `0xADA2B0`, a load-mode switch; docs/021 §5)
- **Distant terrain:** large scenery objects placed outside the playable area in the world layer [community].
  They are ordinary objects: no routing, no lot, drawn by the normal scene path.

Per option:

| | (a) | (b) |
|---|---|---|
| Far terrain | EA's LOD, nothing to build | a baked mesh per neighbour region, placed outside the bounds as a distant-terrain object |
| Far lots | lot shell + stored imposter, if S1 holds. The bake of docs/012 §4 already loads every lot once, so it also produces the imposter [inferred]. If S1 fails: page-in keeps a lot's imposter by pinning the shell's render node, or far lots show bare ground | baked into the neighbour's proxy mesh (lot blocks from the imposter models [format unread], or flat-shaded boxes from lot bounds and height as the fallback) |
| Sims, cars, effects | none drawn (far-Sim machine has no object) | none |
| Owner of the bake | the game itself | new Atlas tool: decimated heights + paint composited to one texture + lot blocks, written as an object package |
| Rendering | D3D9 calls as today, so the Apex bridge draws them like any object | same; no Apex change |
| Memory per proxy region, in the game process | 0 new for terrain; per shown imposter unmeasured (s3 docs/344 §9.6 item 4) | 2048 m at a 16 m grid: 16,641 vertices and 32,768 triangles, about 0.7 MB; lot blocks 1-3 MB; texture 2048 x 2048 DXT1 2.7 MB, on the render side with the bridge. About 2-6 MB per region, 16-50 MB for eight neighbours [inferred] |

Apex is asked only if we want proxies with no game-side bytes at all (meshes injected in the 64-bit bridge) or a
cheaper path-traced LOD for them. That is an Apex-area experiment with proof first, and neither level needs it.

## 4. Crossing

### 4.1 Level 1 (option (a)): seamless

The graph R, terrain and all lot shells are resident, so a route across a region edge is a vanilla route. Nothing
is handed off for a household Sim; the world around it is paged in ahead.

| Who crosses | Protocol | Source |
|---|---|---|
| Household or selected Sim, walking or driving | Before the route is planned: the destination lot and the lots of the destination region inside the live ring are paged in (wait before the plan, never during the route). While moving: regions on the lead segment of the Sim join the active set; their lots page in by time to view. The Sim never changes state. | s3 docs/320 §7.4, docs/355 §2.3, §2.6, docs/007 prefetch |
| Camera | Shells and imposters are always there. Lots page in when the camera's lead segment reaches them, as near detection does for Sims. A jump (map view, follow) uses the jump rule: load first, out-of-view rule for restores. | s3 docs/355 §2.2, §2.7 |
| NPC leaving the active set | Go-far at a safe point on the Sim's own task (standing, no carry, empty queue); from then on it is `FarTransit` and has a computed place. It is not walked across the edge. | s3 docs/355 §3.1, docs/345 §6.3 |
| NPC entering | Go-live contract, 8 lines: the lot is live first, EA placement, out of view, budget per frame. | s3 docs/355 §4 |
| Object carried by a household Sim | Stays live with the Sim; inventory travels with the Sim (docs/013 condition 2). Putting it down needs a live lot, which the Sim's presence pins. | docs/013, docs/016 §5 |
| Object carried by an NPC | Never crosses in hand: a carry blocks go-far (contract line 6). Inventory contents are data on the description. | s3 docs/355 §4 |
| Vehicle | A car in use is a pinned class (docs/012 §4). A parked car belongs to its lot's page. | docs/012 |

Preload at the edge: lot pages of the next region ordered by time to view; the region's paint tiles and (8192 m
only) height tiles; clips and textures come through EA's resource system as today.

Latency [inferred, no page-in has run yet]: a household car crosses a 2048 m region in roughly 100-140 s and a
camera at 50 m/s (s3 docs/355 §0) in 41 s. A region holds 60-150 lots, of which the ring needs about a third. So
the pager must sustain about **1-2 lots per second without a visible hitch**, sliced per frame. The docs/007 P1
probe measures ms per lot; that number decides whether level 1 is seamless in a car or needs a slower page ring
with imposters standing in longer. Walking Sims are never the problem.

### 4.2 Level 2 (option (b)): a world load

- Crossing = EA's travel switch: pack the travelling Sims, save the source world's `.nhd`, load the destination
  world, place the Sims at the edge they came through (s3 docs/15, docs/324 §5.1 [verified parts]; any world as a
  destination [community, NRaas Traveler]).
- The source world's far state is one snapshot per Sim and lot (the park snapshots of s3 docs/345 §9.1 and
  docs/350 §9.1) plus the leave time. On return the machines evaluate once at the new time. Because the state is
  a pure function of (seed, snapshot, inputs, t), a world that is not loaded costs nothing. This needs the
  machines to run from sidecar records with no `SimDescription` in memory, which they do not do today (§8 Q3).
- Not seamless. A thin 2048 m world loads in 43 s [measured 014]; a filled one is longer [inferred, unmeasured on
  the Apex baseline]. Kill line 90 s (docs/012 O8).
- Objects cross only in an inventory (EA's travel rule).

### 4.3 Split household at the world switch (Rodney 2026-11-26: allowed)

Household Sims may be in different region worlds. The ones not in the loaded world are frozen as EA's travel
freezes the Sims at home.

- **What freezes.** The whole world they stand in, not only the Sims: its `.nhd` is written by EA's travel save
  and nothing in it advances while it is not loaded. Clock, needs, queues, alarms, relationships, the lots and
  the NPCs around the frozen Sims all stay as saved. This is the only form that keeps a frozen household Sim
  exact: if the far machines advanced that world's NPCs and lots, the household Sim would wake in a world that
  moved without it.
- **So a world is in one of three states:** loaded; frozen (it holds at least one household, selected or
  unknown-scope Sim: EA's save is the whole truth, **no far machine runs on it**, no catch-up at return); far
  (no such Sim in it: the machines evaluate it at the next load, §4.2).
- **Household rules.** A frozen household Sim has no far record and sits in `Excluded` (s3 docs/345 §10); no
  model, no drift, no motive curve, no computed place. `[Experimental] HouseholdToo` does not apply. On load EA
  restores it from its own save, bit for bit what a vanilla travel return gives.
- **Clocks.** Each world keeps its own clock, as EA's travel does [community]. A Sim that spends three days in
  world B returns to a world A that stands where it was left. That is vanilla travel behaviour and is kept; a
  shared clock would need the frozen Sims to age without being simulated, which is a fake.
- **What the player sees.** Frozen household Sims stay in the household panel, greyed and not selectable, with
  the name of their region. Choosing one offers "switch to this region": a world switch (loading screen) that
  freezes the current world and loads theirs. From a neighbour's proxy they are not drawn.
- **New against EA's travel** [inferred, RG-3 must show both]: (1) a switch that carries no Sim, to take control
  of the ones already there; EA's return always brings the travellers home; (2) leaving a traveller in a world
  that is then frozen with it; EA keeps travellers in the travel save, not in the destination's `.nhd`
  [inferred from the `TravelDB.package` role, s3 docs/15]. If EA's path cannot do either, the fallback is
  Rodney's earlier option: the household present crosses together.
- **Sidecar.** One line per world: state (frozen or far), leave time, household Sim ids in it. No Sim data.
- **No-mod load (Rodney 2026-11-26, s3 docs/361 §2.4).** "If world is loaded without the mod, we should move sims
  back to main world." So a left-behind Sim's EA record is **not** in the frozen world's `.nhd`: at the switch it
  is written as a member of its household on the home lot of the main world, with EA's travel-return path, and
  only its placement (region world, lot, position, leave time) is kept by us, in a placement file. This removes
  point (2) of "New against EA" above and replaces it with: run EA's return for one Sim, and hold that member out
  of the main world while the placement stands (s3 docs/361 S3, Q7). The frozen world still holds its lots and
  NPCs as saved. If S3 fails, the fallback is unchanged: the household crosses together.
- **Frozen and exact (Rodney's Q7 decision 2026-11-26, docs/022 §6; replaces the paragraph above where they
  differ).** The left-behind Sim is frozen: no aging, needs or other change until fetched. Method: two records,
  one truth. The Sim **stays live in the frozen region's `.nhd`** (EA's own freeze of a world that is not
  loaded; point (2) of "New against EA" is back and RG-3 must show it). The main world keeps EA's own home copy
  of the traveller [verified docs/022 fact 3], which the mod holds still while the main world runs and which a
  no-mod load shows on the home lot. EA's travel return is **not** run for the Sim at the switch: its export
  runs before the travel save and would change the truth. EA's Free Vacation and boarding-school states are not
  reusable as the freeze (both keep aging). First check F0, hold census F0b (docs/022 §11).

## 5. Caps beaten, per option

| Cap | (a) one world, region-keyed | (b) region worlds | (c) | docs/012 plan |
|---|---|---|---|---|
| Routing 14-bit portal field (4096 m) | beaten: docs/010 hooks | not met (world <= 4096 m) | - | same as (a) |
| Routing 16-bit chunk forms (8192 m) | **not beaten** | not met | not beaten | not addressed (ends at 8192 m) |
| Paint u16 index | beaten: wide index (docs/008 B2); region-local gives nothing | not met | - | same as (a) |
| Physics root | beaten: data write | not met | - | same |
| Float precision | not a cap below 16 km | never an issue | the only thing it addresses | - |
| Memory: lot contents, Sims | beaten: active regions only (docs/012 budget, +248-949 MB at one town resident [inferred 012]) | beaten outright: one world resident | - | same as (a) |
| Memory: terrain floor | **not beaten**: G, paint tables, terrain cells, scene and physics; +233-607 MB at 8192 m [inferred 012, before s3 docs/360 took the height rows out of the live floor; re-check owed there], about four times that at 16 km, plus the height peak in edit modes | beaten | - | open range, kill 1 |
| Filled 8192 m | yes, if docs/012 kills 1, 2 and 6 do not fire | yes, as 4-16 worlds with loading screens | - | yes |
| 16 km and beyond | no | **yes, unbounded in count** | no | no |
| Seamless | yes | no | - | yes |

docs/012 is option (a) without the name. This doc adds to it: the region key (§2.4), the proxy answer (§3), the
edge latency target (§4.1), and the statement that its plan B (O8) is also the only way past 8192 m, so O8 is
worth one cheap probe even if plan A holds.

## 6. Feasibility

| Option | Verdict | Tag | Biggest blockers | Kill criteria |
|---|---|---|---|---|
| (a) to 4096 m | go; no cap patch, far Sims and paged lots only if memory asks (docs/012 §3.3) | caps [verified 006]; memory [inferred] | filled-world memory | docs/011 / 012 |
| (a) to 8192 m | go behind proofs, as docs/012 | hooks [verified 010, static]; page-in [verified 016, static]; memory [inferred] | terrain floor (docs/008 P0); lot page-in during play (docs/007 P1); edge latency (§4.1) | docs/012 §6, plus: page-in cannot hold 1 lot/s under a 10 ms slice with imposters covering the gap; S1 fails and far lots as bare ground are refused |
| (a) past 8192 m | **no** | [inferred] from [verified 010, 015] | second planner (the one hard blocker); paged G; height tiles for edit modes | reopen only if someone needs one seamless world above 8192 m and takes the s3 docs/676 world search as the region-level planner |
| (b) | feasible, medium; **not seamless** | save and travel paths [verified s3 15, 324]; the rest [inferred] | loading screen; EA travel rules (trip length, home world frozen); camera clamp for looking across; proxy bake; far machines from sidecar records | switch over 90 s; EA travel cannot take a region world as destination with the household whole; proxy seam visibly wrong on three edges |
| (c) | dropped | [inferred] | no rebase path; no need | - |

## 7. Packages

Effort is wall-clock for Claude with agents; game jobs listed apart. Existing packages keep their owners and
numbers; only the RG lines are new.

| # | Package | Reuses | Effort | Jobs | Stop |
|---|---|---|---|---|---|
| **S1** | **Static: stored lot imposter display path.** Resource type and reader of the imposter in the world and save package; whether the draw needs the lot's objects or only the shell (`lot+0x364`, `lot+0x298`, `world+0xD8`); readers of `AllowImpostorUnload` | s3 docs/44 §6 symbols, ts3-static-re | 1-2 h | 0 | - |
| RG-1 | Square and region keys in the page manifest (docs/007 §6), the stitcher's `lots.csv` and the bake sets; the ring scheduler of §T.2 as the pager's policy (levels D0-D3 per square, time to view, budget from the largest free block, shrink order, household floor), with a self-test on recorded viewer tracks | docs/007 P2-P3, s3 docs/355 §2 | 4-6 h on top of P2-P3 | 0 | - |
| RG-F | Fog: static read of the `FogParams` readers and where the distances come from; one look job on the Apex baseline with EA fog distances pulled in to 1.5 km (does the bridge show EA's fog at all); then the proposal to Apex if it does not | ts3-static-re, apex-run | 1-2 h | 1 | - |
| RG-2 | Edge latency line in the docs/007 P1 probe: ms per lot paged in, largest frame, and one screenshot of a paged-out lot from 300 m (imposter or bare) | P1 probe | 30 min on top of P1 | P1's own | page-in over 0.5 s per lot and not sliceable |
| - | docs/008 P0 rerun, docs/010 J1-J5, docs/007 P1-P6, docs/012 BK1-BK3, s3 FS / FO packages | as planned | as planned | as planned | as planned |
| RG-3 | Level 2 probe, only when docs/012 kill 1, 2 or 6 fires or a world above 8192 m is wanted: two region worlds in one save, EA travel between them with the household whole; time the switch on the Apex baseline | EA travel, `tools/world-pack.ts` | 4-6 h | 2 | over 90 s, or travel refuses the world |
| RG-4 | Proxy bake tool (level 2): heights to a decimated mesh, paint to one texture, lot blocks, as an object package; one neighbour placed outside the bounds | docs/004 stitcher readers | 6-10 h | 1 look job | after RG-3 only |
| RG-5 | Far machines from sidecar records for a world that is not loaded (design first, in s3) | s3 docs/345, 350, 343 | 3-5 h design | 0 | after RG-3 only |

Order: S1 now (no game, no dependency), RG-F's static half beside it. RG-1 and RG-2 ride on docs/007 P1-P3. RG-3 to RG-5 wait for a trigger.

## 8. Open

1. ~~Q1~~ answered 2026-11-26: split allowed, frozen as in EA's travel; design in §4.3. Left for RG-3: whether
   EA's travel path can switch with no Sim and can leave a traveller in a frozen world.
2. S1 (above).
3. Whether the far machines can evaluate from a sidecar snapshot alone, with no `SimDescription` or lot shell in
   memory (level 2 only; EA holds Sims of other worlds as `MiniSimDescription`, s3 docs/324 §5.1).
4. The camera clamp routine is still not found (docs/006 Open 2). Level 2 needs it to look across an edge.
5. Lots per second at page-in (RG-2) and the load time of a filled region world (RG-3).
6. The imposter model format, if RG-4 is to reuse EA's imposters instead of boxes.
7. ~~Q7~~ answered in §H: the full spread fits at the minimum and a harder floor (lot and targets) always fits;
   the three measurements of §H.3 replace the estimates.
8. Edit Town and map view on a world that is not resident (§T.3): which Edit Town actions may wait for a page-in.
9. D2 lots at save time: saved as parked lots with their park stamp, or written back as pages (docs/007 P4 with
   s3 docs/350 §9.4, where `FlushAtSave=0` is reserved for this).
10. Whether lot vtable `+0x24` can be sliced inside one lot; today the hitch unit is the lot (§T.2).
11. Population of regions that are not instantiated: s3 docs/361 (2026-11-26) designs it as seed-only Sims. A far
    region's residents are `G(region seed, lot, sim time)` with no record in the `.sims3`, the sidecar or memory;
    a household becomes a normal EA household once anything outside the generator touches it. It covers point 3
    for generated Sims and docs/012 open 2, costs nothing in budget B (§H), and is free to freeze (§4.3). Open
    there: static checks S1 and S3, and two questions for Rodney (Q6 no-mod path of one 8192 m world, Q7 aging
    of a left-behind Sim).

## 9. Claims

| Id | Claim | Tag | Check |
|---|---|---|---|
| V-019-1 | The paint loader's tile index is 16-bit only in the 15 bytes at `0xC23BD4..0xC23BE2`; the compare at `0xC23BE3` and the argument to `0xC21C70` are 32-bit; `0xC238E0` has one caller, `0xC29E57` (corrected 2026-11-26: two functions join the index: `0xC238E0` at `0xC23BD4` and `0xC23CB0` at `0xC23F4A`; docs/026 §3.2) | verified | - |
| I-019-1 | A region-local paint index costs the same as the wide index and more table memory when layers are per region | inferred from V-019-1 and docs/015 §1.1 | - |
| I-019-2 | One EA world cannot route past 8192 m without a second planner | inferred from docs/010 §2.3 | - |
| I-019-3 | A live floating origin is not feasible in the closed exe (corrected 2026-11-26: live rebase is designed; docs/019 §1.1 correction, docs/022 §8) | inferred | - |
| I-019-4 | A lot shell shows its stored imposter with no objects loaded | inferred | S1 |
| I-019-5 | A proxy region costs 2-6 MB in the game process | inferred, arithmetic | RG-4 |
| I-019-6 | The pager must hold 1-2 lots per second for a seamless car crossing | inferred (speeds not measured) | RG-2 |
| I-019-7 | EA's world switch can serve as a region crossing in under 90 s | inferred (docs/012 C-012-7) | RG-3 |
| V-019-2 | The exe carries fog and distance names: `FogParams`, `Terrain/FogMaterialDef`, `Renderer/mRegionalFogMap`, `terrainLightFog`, `noFog`, `CameraFarClip`, `farClip`, `lodDistances`, `ScreenFilterBlurX` / `Y`, `World_ObjectSetFogAreaEffect`, `Camera_EnableMapViewMode`, `World_SetMapViewActiveLotMode` | verified (string scan; readers not traced) | RG-F |
| I-019-8 | One viewer cluster (9 squares D3, 16 squares D2) holds 220-499 MB of content, +28-67 MB over a resident town (corrected 2026-11-26: 137-308 MB with 128 m cells; docs/023 §5) | inferred from docs/011 rows 2-8, 10, 13 and docs/012 §3.1, even density assumed | docs/012 M2, F1 |
| I-019-9 | A step from D1 to D2 stalls the sim thread 20-100 ms per ordinary lot (corrected 2026-11-26: 20-80 ms, middle 45; docs/023 §4) | inferred, nothing measured | RG-2 |
| I-019-10 | EA's distance fog is not drawn by the path-traced bridge | inferred | RG-F |
| V-019-3 | A household holds at most 10 members, at most 8 humans and at most 6 pets | verified (decompiled `Household.CanAddSpeciesToHousehold`) | - |
| I-019-11 | Ten blocks of 3 x 3 cells (128 m) at D3 are 68-152 MB and fit on 4096 m and 8192 m everywhere (before docs/023: ten own 512 m squares, 120-270 MB, failing at the high floor with dense squares on 8192 m) | inferred (rates of docs/011, floor of docs/012, free block measured in s3 docs/320 §4.2) | §H.3 measurements |
| I-019-12 | A world holding a frozen household Sim must be frozen as a whole for that Sim to stay exact | inferred | RG-3 |

## 10. Method

Capstone over the mapped image for §2.2 (one range disassembly, one call scan) and a printable-string scan for
§T.3; the scripts lived in the session scratch folder. Ghidra was not started.
