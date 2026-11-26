# 003. WS-0a: large test world design sheet, stage A 2048 m (2026-11-26)

**Status: ACCEPTED by Rodney 2026-11-26 (answers in §7, first build = §4.4).** Nothing is built yet. Package WS-0a of sims3-modernization docs/340 §6.6 / §8
(home moved to this repo). Inputs: docs/002 §5.1 (stage A recipe), sims3-modernization docs/340 (bands, state machines,
measurement plan), docs/322 (band probe and measured band load), docs/332 §2.6 (WS packages).

Tags: **[verified]** read in our docs or code; **[measured]**; **[inferred]**; **[community]** (CAW and game behaviour
known from players, to be checked in the first build steps). Every number in §1-§2 is a **proposal** unless tagged.

The world's working name is **Atlas Proving Ground** (`AtlasPG`). The world, its Sims3Pack and its saves stay outside
git; only this sheet, scripts and results are committed. All buildings and households come from the game's own
library bins on Rodney's install; no EA asset is copied into the repo.

## 0. Short answer

- One 2048 x 2048 m world, stock CAW, no patch. Flat land, sea along the south edge (22% of the map), one north-south
  ridge that splits a west district from an east district.
- A **home lot at (448, 448)** with four straight avenues. Lots sit in fixed slots along the avenues so that every
  band edge of docs/340 §3.2 (150, 200, ~300, 450 m) has lots a known distance on each side of it. A dense **Midtown**
  fills 516-951 m, a **Far town** east of the ridge and a **harbour** fill 1056-1700 m.
- **152 lots** (115 residential incl. 6 houseboat, 37 community incl. 12 rabbit-hole lots and 2 ports), 4 more
  optional.
- Two populations on the same world: **P1** 38 households (~120 Sims, Bridgeport-like) and **P2** 110 households
  (~350 Sims, the "4x world" load of docs/322).
- Hand build estimate: **~4.7 h in CAW + ~1.9 h in game** = 6.6 h, above the 3-6 h budget. §4.3 lists cuts that bring
  it to ~5.1 h. **Accepted: the cut build first (§4.4), 130 lots, population by script starting at ~70
  households, base game plus 8 allowed packs (§1.5).**
- **The 4096 m world is built on the stitched base of docs/004** (Rodney 2026-11-26). `AtlasPG` stays the 2048 m
  hand-built flat option, and this sheet's requirements and tests apply to both (§8).

## 1. Layout

### 1.1 Coordinates

- Metres. `x` grows east, `z` grows south, origin at the north-west corner; heightmap pixel (column, row) = (x, z)
  [inferred from docs/002 §2.1: min = 0, size = pixel size; build step 1 checks it with the ridge and the sea].
- Map cells for talking: columns A-H west to east, rows 1-8 north to south, 256 m each. A1 = x 0-256, z 0-256.
- A 64 m margin along every edge stays empty (no road, no lot) [community: the map edge is not usable].
- **Anchor X0 = (448, 448)**, the centre of the home lot, cell B2. Ring distances are from X0.
- Band distance in the mod is measured to the nearest viewer point: camera target, camera position and every
  household Sim (docs/322 §1) [verified]. With the camera on X0 and the household at home, a household Sim can stand
  up to 28 m from X0, so a lot can read up to 28 m nearer than its nominal distance, never farther. The slot table
  below shows both numbers.

### 1.2 Terrain (heightmap made by an agent, §5)

| Feature | Where | Shape |
|---|---|---|
| Land | everything else | one flat height, a few metres above sea level (value set after question 5) |
| Sea | z >= 1600, full width (448 m deep, 22% of the map) | shore slope over z 1600-1632, then a flat sea floor deep enough for boats [community: boats need depth] |
| Ridge | x 1152-1280, z 192-1376 | crest 32 m wide at +40 m, flanks 48 m wide each (about 40 degrees), painted non-routable for Sims in CAW |
| Pass | through the ridge at z 744-792 | cut flat to land height, carries the connector road |
| Inlet (optional, for the bridge) | x 1184-1248, z 1424-1600 | sea arm that the coast road crosses |
| Island (optional) | x 1536-1792, z 1792-1984 | flat, 2 lots, reachable by boat only |

Max height 100 in the New World dialog (docs/002 §2.1). Paint: 3 layers at most (grass base, sand at the shore, rock
on the ridge).

### 1.3 Roads

All roads with sidewalks (NPC walking routes). Coordinates are road centre lines; a road is taken as 16 m wide with
its sidewalks [inferred, check with the first stroke].

| ID | Road | From - to |
|---|---|---|
| R1 | Ring west | x = 112, z 112 - 1472 |
| R2 | Ring north | z = 112, x 112 - 1888 (passes north of the ridge) |
| R3 | Ring east | x = 1888, z 112 - 1472 (also the east edge of Far town) |
| R4 | Ring south = coast road | z = 1472, x 112 - 1888 (passes south of the ridge; crosses the inlet on the optional bridge) |
| R5 | Home loop | square around the home lot: x = 412 and 484, z = 412 and 484 |
| R6 | North avenue | x = 448, z 112 - 412 |
| R7 | West avenue | z = 448, x 112 - 412 |
| R8 | East avenue | z = 448, x 484 - 1088 |
| R9 | South avenue | x = 448, z 484 - 1472 |
| R10 | Ridge road | x = 1088, z 112 - 1472 (west foot of the ridge) |
| R11 | Connector | z = 768, x 1088 - 1504, through the pass: the only crossing between the ring's north and south legs |
| R12 | Midtown grid | x = 704, 832, 960 (z 896 - 1152) and z = 896, 1024, 1152 (x 704 - 1088); z = 896 runs on west to the South avenue |
| R13 | Far town grid | x = 1504, 1632, 1760 (z 384 - 896) and z = 384, 512, 640, 768, 896 (x 1504 - 1888) |

About 30 strokes and 44 intersections. Routes between the districts are long by construction: home to Far town centre
is ~1250 m in a straight line and ~1500 m by road through the pass, ~2600 m around by the coast.

### 1.4 Avenue slots (the rings)

Every avenue lot is 30 m along the road and 40 m deep, on both sides of the avenue, its road-side edge 8 m from the
road centre. A slot is named by its distance `d` along the avenue from X0. Distances computed, not measured:

| Slot d | Nearest point of the lot | Farthest corner | Nearest with a household Sim 28 m out | Band (docs/340 §3.2) | Avenues |
|---:|---:|---:|---:|---|---|
| 90 | 75 | 115 | 47 | Near (< 150) | N W E S |
| 125 | 110 | 148 | 82 | Near (< 150) | N W E S |
| 175 | 160 | 196 | 132 | 150-200 with the camera on X0; mixed with Sims at the home lot edge | N W E S |
| 245 | 230 | 264 | 202 | 200-450, far lot | N W E S |
| 280 | 265 | 299 | 237 | 200-450, just inside a 300 m calibrated edge | N W E S |
| 335 | 320 | 353 | 292 | 200-450, outside a 300 m calibrated edge | E S |
| 370 | 355 | 388 | 327 | 200-450 | E S |
| 405 | 390 | 423 | 362 | 200-450, last before the T3 edge | E S |
| 495 | 480 | 512 | 452 | T3 (> 450), first after the edge | E S |
| 530 | 515 | 547 | 487 | T3 | E S |
| 565 | 550 | 582 | 522 | T3 | E S |
| 600 | 585 | 617 | 557 | T3 | E S |
| 670, 705 | 655 | 722 | 627 | T3, spare (empty) | S only |

- The 150-200 m band is 50 m wide and cannot hold a whole lot once household Sims move around the home lot. It is
  covered by slot 175 for the camera-only case and by Sim positions (the band probe is per Sim, not per lot).
- Lot position on the map: North avenue lot centres at (448 +/- 28, 448 - d); South (448 +/- 28, 448 + d); West
  (448 - d, 448 +/- 28); East (448 + d, 448 +/- 28).
- No lot is wanted exactly on an edge: flap tests move the camera instead (§3, sheet S-4).

### 1.5 Lot list

| Zone | ID pattern | Count | Size | Type | Centre / distance from X0 |
|---|---|---:|---|---|---|
| Home | `H0` | 1 | 40 x 40 | residential, test household | (448, 448), 0 m |
| Avenues, near | `N/W/E/S-090, -125` both sides | 16 | 30 x 40 | residential | 75-148 m |
| Avenues, 150-200 | `*-175` | 8 | 30 x 40 | residential | 160-196 m |
| Avenues N and W, 200-300 | `N/W-245, -280` | 8 | 30 x 40 | **community, near set**: park, library, gym, pool, art gallery, hangout, small bar, second small park | 230-299 m |
| Avenues E and S, 200-450 | `E/S-245 .. -405` | 20 | 30 x 40 | residential | 230-423 m |
| Avenues E and S, T3 | `E/S-495 .. -600` | 16 | 30 x 40 | residential | 480-617 m |
| South avenue spares | `S-670, S-705` | 4 | 30 x 40 | residential, **left empty** (Edit Town and lot-add tests) | 655-722 m |
| Midtown MT1, MT2 | blocks (768, 960), (896, 960) | 8 | 40 x 40 | residential, high-rise / apartment shells | 516-760 m |
| Midtown MT3 | block (1024, 960) | 2 | 64 x 64 + 40 x 60 | rabbit holes: school; bookstore + spa | ~770 m |
| Midtown MT4 | block (768, 1088) | 4 | 40 x 40 | rabbit holes / shops: bistro, grocery, diner, business office | ~715 m |
| Midtown MT5 | block (896, 1088) | 2 | 64 x 64 + 40 x 60 | rabbit holes: hospital; city hall + police | ~780 m |
| Midtown MT6 | block (1024, 1088) | 4 | 40 x 40 | venues: bar, dance club, lounge, second lounge | 860-951 m |
| Far town, residential | 8 blocks of the 3 x 4 grid (centres x 1568 / 1696 / 1824, z 448 / 576 / 704 / 832) | 32 | 30 x 40, 4 per block | residential | 1056-1500 m |
| Far town, big rabbit holes | 2 blocks | 4 | 64 x 64 + 40 x 60 each | stadium + theatre; science lab + military or criminal warehouse | ~1250-1400 m |
| Far town, community | 2 blocks | 8 | 40 x 40 | park, graveyard (mausoleum), second grocery, second bar, second gym, art gallery, small park, subway | ~1250-1400 m |
| Remote | `RM1-4` on the east ring, z 1000-1400 | 4 | 30 x 40 | residential, "well beyond" | ~1550-1700 m |
| Harbour | `PW` West port (448, 1600), `PE` East port (1696, 1600) | 2 | per CAW's port lot rules | community, port | 1152 m, 1698 m |
| Harbour | `HB1-3` near PW, `HB4-6` near PE, on open water z ~1680 | 6 | a houseboat size CAW offers | residential, houseboat | 1240-1760 m |
| Harbour | beach (768, 1540), resort (1088, 1540), fishing park (1440, 1540) | 3 | 60 x 60, 64 x 64, 30 x 40 | community | 1138-1480 m |
| Optional | 2 dive lots at sea, 2 island lots | 4 | - | community / residential | > 1500 m |

Totals without the optional rows: **152 lots**, 115 residential (16 near, 8 at 150-200, 20 at 200-450, 28 at
450-1000 incl. 4 spares, 42 beyond 1000 m incl. 6 houseboats and the home lot not counted in a ring) and 37 community.

- A Midtown or Far town block is the 112 x 112 m inside of four grid streets; its lots face the streets.
- Rabbit holes are duplicated near and far only where a test needs it: the household's work and school are in Midtown
  (T3 from home), so every work day is a household trip into the far zone and back.
- Rabbit-hole lot sizes follow the building: 64 x 64 for the three largest, 40 x 60 where two share a lot
  [community: check each building's footprint in the catalogue before drawing the lot].
- Deviation from docs/002 §5.1 ("30+ per ring"): the two near rings hold 16 and 8 lots. A real near load is small
  (Bridgeport: 2.7 + 8.7 walking Sims inside 150 m, docs/322 §3 [measured]) and the lots would not fit band-pure.
  Question 3.

- **Packs (question 7): base game plus 8 allowed packs:** Island Paradise, World Adventures, Ambitions, Generations, Seasons, University Life, Late Night, Pets.
  No lot type, building, object or spawner from any other pack (so no Showtime venue, no Supernatural or Into the
  Future lot). The lot lists above stay valid; Ambitions and University lots (fire station, junkyard, laundromat,
  consignment shop, coffeehouse) may replace a duplicate where a test wants them.
- **Check, not a fact:** the EA 1.69 laptop must have these 8 packs installed to load the world and its saves.
  Which packs it has is not verified; read its pack list before the first EA run (RC-3 of docs/340).

## 2. Populations

One world, two saves that differ only in households. Household size ~3.2 Sims on average, mixed ages, at least one
employed adult per household (rabbit-hole careers in Midtown and Far town) and children in a third of them (school).

| Ring | Residential lots | P1 households (Sims) | P2 households (Sims) |
|---|---:|---:|---:|
| Home `H0` | 1 | test household: 2 young adults + 1 teen | same |
| < 150 m | 16 | 4 (12) | 16 (~50) |
| 150-200 m | 8 | 3 (9) | 8 (~25) |
| 200-450 m | 20 | 8 (26) | 20 (~65) |
| 450-1000 m (avenues + Midtown) | 24 + 4 spare | 12 (40) | 24 (~78) |
| > 1000 m (Far town, remote, houseboats) | 42 | 11 (36), 2 of them on houseboats | 42 (~135), 6 on houseboats |
| **Total** | 115 | **38 (~123)** | **110 (~353)** |

- **P1 "realistic"**: about the resident count of a shipped city world, so results compare with the BP / IP / SV
  tables. Expected far load: most walking Sims land in 450-1000 m as in Bridgeport (46 of 74 there, docs/322 §3
  [measured]) because Midtown holds the work places and venues.
- **P2 "4x load"**: every residential lot but the spares is lived in. This is the load docs/322 §3 projects for a
  4x-area world (~1,100 ms/s of NPC time at ~4 ms/s per walking Sim) [inferred]: the vanilla arm is expected to fall
  behind real time, and that is the thing the far-Sim model has to fix. P2 is filled by script (§5), not by hand.
- **P2a, the first scripted population (question 6): ~70 households (~225 Sims)** on the cut build: 10 inside 150 m,
  5 at 150-200 m, 13 at 200-450 m, 16 at 450-1000 m, 26 beyond 1000 m (6 on houseboats). P1 and the full P2 follow
  by script once P2a runs.
- Service Sims, tourists, pets and wildlife come from EA on top; spawners sit near the far lots (docs/002 §5.1 step 5).
- Test household: adult A works at the hospital (Midtown), adult B at the stadium (Far town), the teen goes to school
  (Midtown). Each has at least one friend in every ring and one relative in Far town, so the "tied to the household =
  one tier nearer" rule (docs/340 §3.2) has cases in every band.
- EA story progression moves and adds households over time [community]. Default proposal: **on** in timing saves (as
  on the other worlds), **off** in the correctness saves where a job checks a named NPC household. Question 4.

## 3. Scenario sheets

Common to every sheet: baseline per AGENTS.md (sims3-modernization builds + Apex with its bridge, Bin state `apex`);
gates of docs/340 §0 and §7 on every run: `demotedHousehold`, `parkedHousehold`, `strippedHousehold`,
`driftHousehold`, `ownerConflict` = 0, script errors = 0; timing is in-load A/B, ABBA, 10 minutes per arm, smoke job
first, no agents during timing. Queues and jobs are written in sims3-modernization; this section is their input.

**Viewer anchors:** X0 home (448, 448); XM Midtown (896, 1024); XF Far town (1696, 640); XP West port (448, 1560).

**Camera tours:**

- T-stay: camera target on X0, no movement.
- T-sweep: camera target moves at a fixed speed X0 -> East avenue -> Ridge road -> connector -> XF and back (about
  1,700 m each way). Speeds 20 m/s and 60 m/s.
- T-jump: camera jumps X0 -> XF -> XM -> XP -> X0 with 30 s at each stop (the map-view click case).
- T-coast: XP -> along the coast road -> East port -> back, with houseboats in view.

| Sheet | For (docs/340) | Save / population | Camera and household | What to do | What to measure | Pass line |
|---|---|---|---|---|---|---|
| S-1 load | WS-0c | exported world, new game; then P1 | T-stay | install, start a new game, place the test household on H0, run 10 min at speed 1, save, quit, load the save, run 5 min | load times, private bytes and largest free block after load, script errors, lot and household count read back, one household Sim routed to XF and to PW | loads twice with no crash or hang; 0 script errors; every lot of §1.5 present and reachable by road (ports and houseboats by boat); ring report (§5) within 10 m of the slot table |
| S-2 band load | ME-1 on this world | P1, then P2 | T-stay, household at home | 10 min natural run, `[UnseenProbe] Bands=150,200,450,1000` | ms/s and Sims per band, by site (docs/322) | no pass line (baseline); expected shape: most NPC time beyond 450 m; P2 clearly above P1 |
| S-3 far-Sim proof | FS-20 | P1 and P2 | T-stay | A/B far-Sim state machine off / on, 3 jobs | ms/s per band, hitch p99 / p99.9 / max, `noSafePoint`, `goLiveFallback`, table sizes | gates 0; consistent gain in the > 450 m bands (3-5 ms/s rule, docs/340 §7); hitches not worse than off |
| S-4 go-live sweep | FS-11, FS-20 | P1 and P2 | T-sweep both speeds, then the camera held on each edge (150, 200, 300, 450 m from a named NPC home: slots 125 / 175 / 280 / 335 / 405 / 495) for 2 min | A/B off / on | hitch p99.9 and max during the sweep, `flap`, go-live queue depth, Sims live before they come into view | `flap` 0; no Sim seen in a far state; p99.9 and max not worse than off |
| S-5 go-live burst | FS-20 | P2 | T-jump | A/B off / on | hitch max at each jump, time until every Sim within 150 m is live, `goLiveFallback` | every near Sim live within the pre-expand budget; `goLiveFallback` 0; max not worse than off |
| S-6 household travel | FS-20 | P1 | camera follows the selected Sim | adult B drives home -> stadium (XF), stays 1 sim-hour, drives back; adult A walks to slot E-495 and back | the same as S-4, plus the Sims met on arrival | Sims at the destination are live on arrival with valid state (docs/340 §3.5 contract lines 1-6); household results equal the off arm |
| S-7 work and school day | FS proof, determinism | P1 | T-stay | one full weekday at speed 3: NPCs commute to Midtown and Far town rabbit holes | state counts per hour (`HomeIdle`, `Sleep`, `Commute`, `Work`, `School`, `Venue`), shift attendance vs the off arm, DT-2 replay hash | attendance equal to the off arm within the seeded tolerance the FS design sets; replay hash equal on two runs |
| S-8 far-object proof | FO-16 | P1 and P2 | T-stay, then T-jump | A/B far-lot machine off / on, 3 jobs; before the run, fridges stocked, plants planted and dishes left on named lots in each ring (the removable test layer of the world carries the fixed ones) | `[Diag] NonSimSplit` ms/s for lots and objects, object state at go-live on the named lots vs the off arm, `fireNearHousehold` | gates 0; object state on go-live equals the closed-form expectation; no household-facing timer late |
| S-9 lazy instantiation | LZ-8, FO-16 | P2 | T-stay 5 min, then T-jump twice | stages L1 (and L2 when RX-9 allows) off / on | private bytes, largest free block, managed heap, bytes per stripped lot, `lazyThrash`, hitch max on materialise | memory lower than off with nothing regressed; `lazyThrash` 0; same object ids after materialise |
| S-10 houseboats and ports | FS / FO correctness on water | P1 | T-coast; then household at home with the houseboats beyond 1000 m | one houseboat household sails PW -> PE; A/B off / on | boat route completes, houseboat lot and Sims go far and come back, script errors | route completes in both arms; no stuck boat; gates 0 |
| S-11 save round trip | WS-5 | P1 and P2 | T-stay | save matrix: save with far state on, reload with the mod removed, compare with the vanilla arm; sidecar missing, stale and other-version cases; memory and timing vs SV, 3 jobs | save-matrix diff, save and load time, memory peaks at save | `.sims3` equal to the vanilla arm; sidecar cases load clean |
| S-12 Edit Town and world trip | pause / gating, flush | P1 | from X0 | enter Edit Town, bulldoze nothing, place one library house on spare lot S-670, return; then one trip to another world and back | far state before and after, script errors, the new lot's ring from the ring report | no far-state work while in Edit Town or on the trip; the new lot gets a band; gates 0 |

Sheets S-3 to S-12 wait for their builds; S-1 and S-2 can run as soon as the world exists.

## 4. CAW build checklist (WS-0c, Rodney)

Stock CAW, no patch. Times are estimates from the stroke and lot counts above, not measured. Save after every step;
a **save point** is a copy of the whole world folder (`<name>.world` + `<name>\`) to a dated folder outside git,
because CAW keeps only 5 rotating backups (docs/002 §3) [verified].

### 4.1 In CAW

| # | Step | Min | Save point |
|---:|---|---:|---|
| 0 | (agent, before the session) heightmap PNG from this sheet, §5 item 1 | - | - |
| 1 | New World: the PNG, Lush, max height 100. Check that the ridge is in the east half and the sea in the south (confirms §1.1). Read the sea level and whether CAW shows cursor coordinates or a grid (question 5). | 10 | SP1 |
| 2 | Paint: sand along the shore, rock on the ridge (2 extra layers) | 15 | |
| 3 | Roads west: ring R1-R4, home loop R5, avenues R6-R9, Ridge road R10 | 35 | SP2 |
| 4 | Roads east and Midtown: connector R11 through the pass, grids R12 and R13, intersections | 45 | SP3 |
| 5 | Routing paint: Sim non-routable on both ridge flanks; camera limits along the map edge | 10 | |
| 6 | Lots west: H0, the 68 avenue slots, 4 spares. Set type and name (`E-495a` / `E-495b` for the two sides) as each is drawn | 50 | SP4 |
| 7 | Lots Midtown (20) and Far town (44), remote (4) | 45 | SP5 |
| 8 | Harbour: 2 ports, 6 houseboat lots, beach, resort, fishing park | 25 | SP6 |
| 9 | Global layer: sparse trees, spawners (fish at the shore, insects and gems near Far town). Second layer `test-objects` with a few objects on named lots for S-8 | 15 | |
| 10 | Rebuild routing, look at the routing overlay, fix unreachable lots | 15 | SP7 |
| 11 | Restart CAW, load the world once, File -> Export (docs/002 §4: export right after a fresh start). Install the Sims3Pack | 15 | keep the Sims3Pack with SP7 |
| | **CAW total** | **~280 (4.7 h)** | |

### 4.2 In the game

| # | Step | Min | Save |
|---:|---|---:|---|
| 12 | (agent) world file check and ring report on the export, §5 items 2-3 | - | - |
| 13 | New game on the world, look around with the camera tours by hand, save | 10 | `AtlasPG-empty` |
| 14 | Edit Town: library houses on the P1 residential lots (38), venues from the bin, rabbit-hole buildings on their 12 lots | 70 | `AtlasPG-built` |
| 15 | Households: test household on H0 (careers and school per §2), the 38 P1 households from the bin | 35 | `AtlasPG-P1` |
| | **Game total** | **~115 (1.9 h)** | |

Sheet S-1 is steps 13-15 plus the reload.

### 4.3 Cuts, in this order (all four: ~5.1 h)

| Cut | Saves (min) | Cost |
|---|---:|---|
| Far town 2 x 3 blocks instead of 3 x 4 (16 residential, 6 community) | ~30 | P2 beyond 1000 m drops to ~26 households |
| Step 14 for residential lots done by script later (§5 item 5); Rodney places only rabbit holes and venues | ~25 | S-2 waits for the script |
| Step 15: test household only; P1 by script | ~25 | same |
| No inlet, bridge, island, dive lots (already optional, not in the totals) | 0 | - |
| Midtown MT6 venues block left as empty community lots | ~10 | `Venue` state has fewer targets |

### 4.4 Accepted first build (Rodney 2026-11-26)

All four cuts of §4.3 apply; the optional parts (inlet, bridge, island, dive lots) come later.

- Far town is 2 x 3 blocks: grid x = 1504, 1632, 1760 and z = 384, 512, 640, 768 (the connector still meets it at
  z = 768); 16 residential lots, 1 big rabbit-hole block (stadium + theatre), 1 community block (4 lots). The second
  big rabbit-hole block (science lab + military or criminal warehouse) waits for the later session.
- **130 lots** (99 residential, 31 community), below the 150 target of docs/002 §5.1 until Far town is completed.
- Rodney places only the test household, the rabbit-hole buildings and the venues by hand; houses and NPC households
  come from the population script (§5 item 5), which therefore moves ahead of sheet S-2.
- Steps 14 and 15 shrink to ~45 min and ~10 min. Estimate: ~4.1 h CAW + ~1.0 h game = **~5.1 h**.

## 5. What an agent does (no hand work)

| # | Item | Where | Est | When |
|---:|---|---|---|---|
| 1 | Heightmap generator: 2048 x 2048 16-bit grey PNG from the §1.2 table (Node zlib, no dependency, self-check on a synthetic size). Parameters: land height, sea level, sea floor, ridge height | this repo, `tools/` | ~30 min | before step 1 |
| 2 | World file check of the export: `tools/world-gen.ts check` of sims3-modernization (size fields, routing refs) | exists | minutes | after step 11 |
| 3 | Ring report: lot id, type, size, centre, nearest and farthest distance to X0 / XM / XF / XP, band; compared with §1.4-1.5. From a harness dump of the loaded world's lots [inferred: simplest source], or from the world file once the lot record is decoded | sims3-modernization harness + this repo | ~45 min + 1 job | after step 13 |
| 4 | Scenario queues for S-1 .. S-12 (camera tours as harness jobs) | sims3-modernization | ~30 min per sheet, with its package | per package |
| 5 | Population scripts: place library houses on empty lots and fill households to P1 / P2 from templates, by ring [inferred feasible through EA's own lot and household calls from the harness; not built] | sims3-modernization harness | ~1-2 h + 2 jobs | after `AtlasPG-built` |
| 6 | Stage B, 4096 m (**superseded as the main route by the stitched base of docs/004, see §8; kept as fallback**): `world-gen.ts grow --size 4096` on the export (WS-0d); paint data (WS-3); copy the Far town blocks as template lots into the three new quadrants so that 1000-3000 m rings exist (WS-4a); routing edges and a playable save (WS-4b); then S-1, S-2, S-11 rerun (ME-2, WS-5) | this repo | per docs/332 §2.6 | after stage A measures |
| 7 | CAW harness (PLAN task 2): rebuild this world from the sheet as data, so a layout change does not cost Rodney another session | this repo | open (docs/002 §7.7) | later |

Stage A puts the home lot in the north-west on purpose: a 4096 m grow keeps the template in its original quadrant
(docs/002 §5.2), so the new land lies east and south, beyond today's far rings.

## 6. Claims

| ID | Claim | Verdict |
|---|---|---|
| V-003-1 | Slot distances of §1.4 and zone distances of §1.5 follow from the coordinates | verified (computed) |
| I-003-1 | Heightmap pixel (column, row) = world (x, z), origin north-west | inferred; build step 1 |
| I-003-2 | A road with sidewalks is ~16 m wide, so 30 x 40 lots 8 m from the centre line fit | inferred; first stroke |
| I-003-3 | P2 (~350 Sims) reproduces the docs/322 4x projection | inferred; sheet S-2 |
| I-003-4 | A harness script can place library lots and households | inferred; item 5 |
| C-003-1 | Map edge unusable; boats need water depth; port and houseboat lot rules; rabbit-hole footprints; story progression moves households | community; checked in steps 1, 8, 14 |

## 7. Questions: closed (Rodney 2026-11-26)

| # | Question | Answer |
|---:|---|---|
| 1 | Layout: home north-west at (448, 448), sea on the south edge only, one ridge | OK |
| 2 | Full build (~6.6 h) or the cut build | Cut build first (~5.1 h), §4.4 |
| 3 | Near rings of 16 and 8 lots instead of "30+ per ring" | Enough as drafted |
| 4 | Story progression | On in timing saves, off in correctness saves |
| 5 | CAW coordinate accuracy (cursor coordinates or grid) | Checked in build step 1; guide marks or coarser tolerances only if that check fails |
| 6 | Populations | By script, starting with ~70 households (P2a, §2) |
| 7 | Packs | Base game plus 8 allowed packs: Island Paradise, World Adventures, Ambitions, Generations, Seasons, University Life, Late Night, Pets. The EA 1.69 laptop needs the same 8 to load the world: to be checked, not verified |
| 8 | Inlet + bridge, island, dive lots | Later, not in the first build |
| 9 | Name | `AtlasPG` |

## 8. Two routes to the base world

**Chosen (Rodney 2026-11-26): the 4096 m world is built on the stitched base of `004-stitched-world-route.md`**
(four 2048 m Mod The Sims worlds joined into one). That replaces the generator grow of §5 item 6 as the way to
4096 m; `world-gen.ts grow` stays a fallback and a cap-test tool.

**`AtlasPG` at 2048 m stays as the hand-built flat option, and is still useful** for three things: (a) band-pure
lots at computed distances from one anchor, which worlds built for play do not give, so the edge, flap and go-live
sheets (S-4, S-5) have exact cases; (b) a 2048 m world that stock CAW and the game load today, so S-1 .. S-12 do
not wait for the 4096 m caps and the stitch tool; (c) a controlled pack list and population. Whether the ~5.1 h
hand build still runs before the stitched world, or only if the stitched base cannot give band-pure slots, is
Rodney's call once docs/004 has its first load result.

This sheet allows either base: the hand build of §4, or a stitched base that the same lots, populations and tests
are laid onto.

- **Route-independent (the requirements):** one viewer anchor with residential lots a known distance on both sides
  of the 150, 200, ~300 and 450 m edges (the slot table of §1.4 read as distances, not coordinates); a dense zone
  with the household's work and school at 500-950 m; a second district and water lots beyond 1000 m with one long
  road route between them; the lot counts and types of §1.5 / §4.4; the pack list; the populations of §2; the
  anchors, camera tours and sheets S-1 .. S-12 of §3, which name zones and slots, not map coordinates.
- **Hand-build only:** the coordinates of §1.1-§1.3, the zone positions in §1.5 and the CAW steps of §4.1.
- **On a stitched base:** X0 is picked on existing flat land that has ~620 m of straight road in two directions (or
  the avenues are added in CAW); Midtown, Far town and the harbour are mapped to existing districts by distance;
  seams between the source worlds should fall beyond 450 m from X0 so that no band edge crosses one. A stitched
  4096 m base also gives the 1000-3000 m rings that §5 item 6 otherwise gets from the generator.
- **The same acceptance for both:** the ring report (§5 item 3) measures every lot against the anchors and assigns
  its band, and sheet S-1 is the pass line. A base that passes S-1 with the required slots filled is a valid WS-0
  world, whichever route made it.
- Source worlds for a stitched base are other authors' work: they stay outside git like every world file, and their
  terms of use are that package's question, not this sheet's.
