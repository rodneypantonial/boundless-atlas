# 065. A general world stitcher with routing between worlds (2026-11-28)

Design 2026-11-28; grid stitcher built offline 2026-12-02 (§6), no game run, no CAW run. Rodney's goal (2026-11-28): "a stitcher that can generally work for
any world and also add routing between worlds". Read: `tools/world-stitch.ts`, `world-lots-inject.ts`,
`world-pack.ts`, `world-build.ts` on `release/atlas-4096-rc1` (`0a48877`), docs/063, docs/004, docs/032, docs/064.
Tags: [verified] = read in our code or a cited run; [inferred] = reasoned; [design] = proposal, not built.

## 0. Short answer

- **Hardcoded today:** exactly four worlds of one size in a 2 x 2 grid; the build script names the four WN2 sources,
  their layout `3,2,0,1`, seam 96 m, max height 300 m and the expected counts (459 lots, 44 coast lots). No rotation,
  no flip, no world-type policy, no EP check (§1.1).
- **Seams today:** terrain heights are blended in a band (smoothstep, sea-floor rule, slope cap); road and sidewalk
  networks are merged but **stay unconnected**; CAW rebuilds one global routing graph, so walking across a seam works
  where the blended terrain is dry and walkable. `lot:` plans across quadrants pass; the Setra quadrant is unreachable
  on foot, with water between the quadrants the first suspect (§1.2).
- **Packages** (§4): GS-1..GS-9, **27-44 h** plus 4-6 CAW jobs and 3-4 game jobs; generic layout and auto-detect
  first, then seam terrain and roads, then validation; Setra is the first test case.

- **Built 2026-12-02 (§6):** any cols x rows grid (non-square padded to a square with sea slots), sea slots, any
  number of equal-size worlds, a seeded layout search with named score terms, the size bound from `atlas.ini`, and
  an invariant test loop. The 2 x 2 output is byte for byte the old one. Repeats, unequal sizes and rotation are
  refused or not built.

## 1. Current state

### 1.1 What is specific to the four worlds or the 2 x 2 grid [verified, code read]

| Item | Where | Hardcoded |
|---|---|---|
| World count | `world-stitch.ts` `stitch()` (line 286) | throws unless exactly 4 worlds and 4 sea levels |
| Grid | `QUADS` and `SEAMS` (lines 152-154) | 2 x 2 slots, four inner seams; `--layout` is a permutation of 0..3; `rankLayouts` tries all 24 |
| Size | `stitch()` line 288; `readWorld` line 145 | every world the same square size (heightmap size + 1); output 2 x size |
| Offsets | step 3 roads (line 632), lots, paint | quadrant (column, row) x size; no free placement |
| Sea level | `seaShifts` (line 177), `--sea a,b,c,d` | read per world from `0xB074ACE6` (good), then every world lifted to the highest sea (no per-world drop) |
| Sources | `world-build.ts` `SOURCES` (lines 30-33) | Isla Paradiso Bridges, France (EA EP1 path), Great Sunset Valley, Setra; file-name regexes; Setra as a RAR set |
| Layout and knobs | `world-build.ts` lines 26, 84 | `LAYOUT = '3,2,0,1'`, `--seam 96`, `--max-height 300` |
| Expected counts | `world-build.ts` `EXPECT` | 459 lots, 44 coast lots (WN2 only) |
| Rotation / flip | none | worlds keep their orientation |
| World types | none | France (a World Adventures destination) is treated like a home world; base camps, tombs and travel lot types get no policy [inferred: kept as plain lots] |
| EP dependency | none | not detected; France is found under the EP1 install path only |

Generic already [verified]: DBPF and Sims3Pack reading, sea level from the file, the lot record and object-list
moves (docs/063), coast gate, seam statistics, road resource parse / write with 16-bit limits, the lot injector and
packer (no world names in `world-lots-inject.ts` or `world-pack.ts`).

### 1.2 Seams today

- **Terrain** [verified, `stitchHeights` lines 179-222]: both sides of a seam end on their mean in a band (default
  96 m, widened until the added slope stays under `--slope`), with a running mean along the seam (`--smooth`); where
  the lower edge is under the sea the seam takes the lower edge, so sea floor is not pulled up into a shelf. Lots
  whose terrain moved are dropped (`drop-seam`, 2 in WN2), lots above `--max-height` too.
- **Roads and sidewalks** [verified, `mergeRoads` line 539]: "One network from several ... Networks stay
  unconnected." Positions move by the quadrant offset; ids and road types are renumbered; no connector piece is added.
- **Routing** [verified, docs/004 §3.3]: never merged; CAW rebuilds `0x05CD4BB3` for the whole 4096 m world, so the
  world graph is one triangulation across seams.
- **Pedestrian routes across seams:** possible where the blended band is dry land, because walking plans need no road
  [inferred, docs/063 run g]. Run g: point plans across quadrants succeed (x 2987, z 1217 to 42_vacant at x 437,
  z 2968) [verified, docs/063]; `lot:` routes to lots in other quadrants passed (coordinator's fact, this pass).
  **Setra (0, 0) is unreachable on foot**: its lot centre answers `FailedBecauseNoDestinationSpecified`, (800, 800)
  `FailedBecauseNoPathToDestination`; the straight line from the Sim runs 833 m below the 29 m sea in the PNG, so
  water between the quadrants is the first suspect [inferred, docs/063]. Setra's own sea is 10 m; the lift to the
  shared 29 m sea floods its low land [inferred from docs/063 sea table].
- **Cars** cannot cross a seam: no road connects [inferred from the unconnected networks]. **Boats**: one water body
  where the sea joins across the seam [inferred].

## 2. Generic stitcher (design)

### 2.1 Layout file

A JSON layout, one entry per source world [design]:

```
{ "size": 4096 | "auto", "sea": "max" | <m>, "worlds": [
  { "file": "...", "at": [x, z], "rot": 0 | 90 | 180 | 270, "flip": "none" | "x" | "z",
    "type": "home" | "destination" | "auto", "policy": { "basecamp": "convert", "tomb": "drop", ... } } ],
  "seam": { "band": 96, "slope": 0.5, "smooth": 16 }, "connect": "auto" | [ ... ] }
```

- **Any N worlds, any grid or free placement**: worlds are axis-aligned rectangles at metre offsets; the output size is
  the bounding square rounded up to the next valid world size (docs/006, 4096; 8192 with the docs/008 patches).
  Unfilled area is sea floor or flat filler terrain. Seams are found as shared or close edges between rectangles,
  not from a fixed table [design].
- **Auto-detect** from each file: size (`0x90624C1B`), heightmap (`0x2AD195F2`), sea (`0xB074ACE6`), lot list
  (`0x03D86EA4` + `0xD063545B`), roads (`0x9063660E`), paint (`0x9063660D`) [verified readers exist]. Unequal sizes
  are allowed; only the outer square must be valid [design].
- **Rotation / flip** (90-degree steps): heightmap and paint transpose; lot record position and rotation `+r`; object
  lists through the same transform as `translateLot` (docs/063) plus heading; road points rotate [design]. Feasible
  for whole lots because their contents are lot-local (docs/063) [inferred]; world-lot objects need their heading
  turned too. Arbitrary angles are out (paint and height grids are axis-aligned).
- **Sea level per world:** keep "lift to the highest sea" but warn per world how much land it floods (area below the
  new sea that was above the old one); option `sea: <m>` with a per-world lower cut instead of a lift [design].

### 2.2 Placement validation

| Check | Rule | Exists |
|---|---|---|
| Overlap | rectangles may touch, never overlap | no |
| Height mismatch at seams | `seamStats` mean / p95 / max per seam; refuse over a limit unless `--force` | yes (2 x 2 only) |
| Coast gate | coast lots keep height above water within 1 m | yes (`coastGate`) |
| Flooded land | land newly under the shared sea, per world | no |
| Lot drops | lots moved by the blend or above max height listed | yes |
| 16-bit limits | road records, link ids, chunk ids | yes (roads), docs/010 (chunks) |

### 2.3 World types and lot policy

- Types: EA home, community home, EA destination (World Adventures: France, Egypt, China; Monte Vista is a home world
  with a travel feel [inferred]), community destination [design].
- Detect: destination worlds by their lot types (base camp, tomb, travel-only types) and known world names
  [inferred: lot type values from the lot record, to read in GS-2].
- Per-type policy per lot type: keep, convert (base camp to community or residential), drop. Default: tombs and
  tomb objects dropped (their puzzle state and adventure scripts assume a destination world), base camps converted
  to a residential or community lot, travel-only lot types dropped [design, defaults to check with Rodney].

### 2.4 EP dependency and data rules

- **EP detection:** scan object lists and lot contents for resource keys and catalogue groups that belong to an EP or
  SP; report missing packs against the user's install ("needs World Adventures, Island Paradise") before CAW runs
  [design]. Data source: the user's own install manifests (game-copy rule), never a shipped list of EA keys [design].
- **No EA data shipped:** unchanged rule; the user builds from their own install and downloads (`world-build.ts`
  model) [verified, docs/release].

## 3. Cross-world routing (design)

### 3.1 (a) Terrain seam

- Height band as today, plus: a **cliff rule** (where the mismatch needs a slope over the walkable limit, keep a cliff
  and mark the seam segment non-walkable rather than make an unroutable ramp) and a **water-edge rule** (a seam
  segment where one side is sea becomes coast on both sides; no land bridge is made) [design].
- A **land-bridge option** for a named seam segment: raise a strip to dry land for a footpath or road connector
  (the Setra fix candidate) [design].

### 3.2 (b) Road network

- **Find road ends:** junctions and piece endpoints in list 1 / 3 of each source's `0x9063660E` within N m (start
  64 m) of a seam edge, with direction [design; parser exists, verified].
- **Pair them:** across each seam, match ends by distance and heading; unmatched ends get a connector to the nearest
  road on the other side within a budget, or stay dead ends with a report line [design].
- **Make connectors:** two ways.
  1. **CAW (preferred):** the docs/032 harness `road` step uses CAW's own `CmdCreateRoadSpline` and
     `CmdConnectRoadPorts`; CAW then rebuilds routing with the connectors in place [verified the step is built,
     docs/032; no CAW run of it yet].
  2. **Injector fallback:** write connector pieces and junction links into the merged `0x9063660E` ourselves (the
     writer round-trips byte for byte, verified); risk: CAW's road meshes and lane data are not regenerated
     [inferred], so this is only for offline tests.

### 3.3 (c) Sidewalks and pedestrians

- Sidewalk pieces (lists 2 / 4) are paired like roads; a road connector made in CAW gets CAW's sidewalks [inferred].
- Where no road crosses, a **footpath connector** (a sidewalk-only piece or plain walkable terrain on the land
  bridge) keeps every quadrant reachable on foot [design].

### 3.4 (d) Cars and boats

- Cars use road edges only (mode 2 walls non-road edges, docs/046 §3.1), so every pair of quadrants needs at least one
  road connector, or cars there are local [design].
- Boats: one sea body after the stitch; check that sea routing has no wall at the seam (water grid and shoreline in
  the CAW rebuild) and that ports and docks keep their water access after the sea lift [design].

### 3.5 (e) Route tiles, corridors and baked routes (docs/064)

- Seam corridors stay live: every connector road, sidewalk and land bridge is marked as a corridor for §6.1 of
  docs/064, so static sparse tiles never switch a seam crossing off [design].
- The stitcher writes the corridor list and the seam portals next to the world (sidecar), which feeds the docs/064
  §6.2 bake (per-tile portals and costs) and LR-9 (docs/046) [design].

### 3.6 (f) Validation

- **Static reachability** (no game): on the CAW-built world, decode the routing graph enough to flood from each
  residential lot's entrance and check it reaches every community lot, per mode (walk, car, boat), and report the
  unreachable pairs [design; needs the waypoint positions inside `0x05CD4BB3`, which docs/004 lists as not decoded
  yet]. Fallback until then: a flood on the road network plus the walkable-terrain mask (slope and water) from the
  heightmap [design].
- **In game:** one route sample per seam and mode (walk lot-to-lot both ways, drive, boat where water joins), with the
  ts3agent `go_here` form (`Lot.GetCenterPosition()`, docs/063) [design].

### 3.7 (g) First test case: Setra

- Expected cause: the shared sea floods the land between Setra and its neighbours [inferred, docs/063].
- Steps: flooded-land report for Setra; a land bridge or road connector on the shortest Setra seam; CAW rebuild;
  static reachability; one walk and one drive sample from Great Sunset Valley into Setra [design].

## 4. Packages

Wall clock for Claude with agents; CAW and game jobs separate.

| Package | Work | Hours | Jobs |
|---|---|---|---|
| GS-1 | layout file, N worlds, free placement, unequal sizes, seam finding, output size rule; `world-build` reads a layout instead of `SOURCES` / `LAYOUT` | 4-6 | 0 |
| GS-2 | auto-detect report (size, sea, lots, roads, lot types, flooded land) and placement validation | 3-5 | 0 |
| GS-3 | rotation and flip (heights, paint, lots, object headings, roads) with byte-exact round trips at 0 degrees | 4-7 | 1 CAW |
| GS-4 | world-type detection and lot policy (keep / convert / drop) | 2-4 | 0 |
| GS-5 | EP / SP dependency scan from the user's install, missing-pack report | 2-3 | 0 |
| GS-6 | seam terrain rules: cliff, water edge, land bridge | 2-4 | 0 |
| GS-7 | road and sidewalk end finding and pairing; connectors through the CAW `road` step (docs/032) | 5-8 | 2 CAW |
| GS-8 | corridor and seam-portal sidecar for docs/064 | 1-2 | 0 |
| GS-9 | validation: static reachability (road + terrain mask first, graph decode later), in-game seam samples | 4-5 | 1-2 CAW + 3-4 game |
| **total** | | **27-44** | **4-6 CAW, 3-4 game** |

**Order:** GS-1 and GS-2 first (they make every other package testable on any set), then GS-6 and GS-7 with Setra as
the case (§3.7), then GS-9, then GS-3, GS-4, GS-5, GS-8. GS-3 is the riskiest and least needed for WN2.

**Dependencies on CAW automation:** GS-7 and GS-9 need the docs/032 `road` and `routing` steps to run headless on a
4096 m save (not yet run in CAW); every rebuild costs one CAW job of up to 1.5-2 h (save 7 min, routing up to 90 min,
`world-build.ts`) [verified, build script]. The static reachability on the real graph needs the `0x05CD4BB3`
waypoint decode (docs/004 §3.1 "positions inside not", G-517) [verified gap].

## 5. Claims and open questions

- V-065-1: the stitcher accepts exactly four equal-size worlds in a 2 x 2 grid (`world-stitch.ts` 286-288).
  Superseded 2026-12-02 by §6 (any grid of equal-size worlds).
- V-065-2: merged road and sidewalk networks stay unconnected across seams (`mergeRoads`, line 539).
- V-065-3: the build script hardcodes the four WN2 sources, layout `3,2,0,1`, seam 96, max height 300, 459 / 44.
- I-065-1: Setra is cut off by sea between the quadrants after the shared-sea lift (docs/063).
- I-065-2: CAW-made connectors get CAW's sidewalks and lane data; injected ones do not.
- Q-065-1: lot type values for base camp, tomb and travel-only lots in `0xD063545B`.
- Q-065-2: default policy for destination lots (Rodney).
- Q-065-3: does CAW's routing rebuild already connect walkable terrain across a seam band without a road (G-517)?
- V-065-4: on `build/carry` and `build/carry-w` the grid stitcher writes the old 2 x 2 output byte for byte
  (`stitch-grid-test.ts --regress`, §6.4).
- Q-065-4: re-keying a repeated world: new lot, object and instance ids, and every reference to an object id inside
  object lists. Until that is known, a world in two slots is refused.
- Q-065-5: unequal world sizes: a grid of unequal slots, or a smaller world inside a slot padded with sea. Refused
  today.

## 6. Build status: grid stitcher (2026-12-02)

Built offline on branch `feature/stitch-grid-1202` (off `feature/pixels-1202`). No CAW run, no game run, no download.
Code: `tools/world-stitch.ts` (grid, layout, carry), `tools/stitch-grid.ts` (new: grid helpers, size bound, layout
search), `tools/seam-roads.ts` (`grid.json`, per-world R1, sea-slot seams), `tools/stitch-grid-test.ts` (new:
invariant loop). This covers part of GS-1 (N worlds on a grid, layout file, output size rule); free placement,
unequal sizes and `world-build.ts` reading a layout are not built.

### 6.1 What changed

- **Grid.** `--grid CxR` takes any cols x rows. `--layout` lists one world index per slot, row by row; `-` is a sea
  slot. Any number of worlds works, fewer or more than the slots: the search leaves worlds out when there are more
  worlds than slots, and the report lists them as "not placed". Default grid: 2 x 2 for four worlds, else the smallest
  square that holds them. Seams, seam blend, steepest step, coast gate, census, paint, roads, cell keys, bounds and
  lots loop over the grid's slots [verified, code and §6.4].
- **Square output.** A non-square grid is padded to a square of its larger side with sea slots. EA's routing encoder
  takes a chunk's z from c div h, so a non-square world gets wrong references (`tools/seam-band.ts`, s3 docs/99 §1.2)
  [verified earlier, cited]. A 3 x 2 grid of 2048 m slots stitches 6144 x 6144 m.
- **Sea slots** are flat at the deepest sea floor of the set after the sea lift, and at least 10 m under the stitched
  sea: deeper than the 2 m a seam-roads causeway may fill [design].
- **Sizes are read at use.** The slot size is the worlds' own size. Unequal sizes are refused ("world sizes differ",
  Q-065-5).
- **Repeats are refused.** The same world in two slots would repeat its lot, object and instance ids, and object ids
  inside object lists cannot be re-keyed safely without knowing every reference to them (Q-065-4). `stitch` and
  `carry` refuse; `layout --repeat N` allows repeats for planning only and prints that stitch refuses them.
- **Rotation and mirror** are not built (GS-3) and so not searched.
- **Engine bound** from the ini the stitcher is given (`--ini`, default `native/atlas/atlas.ini`):
  - vanilla 4096 m: 14-bit routing chunk field (128 x 128 chunks of 32 m) and 16-bit paint tile index (256 x 256
    tiles of 16 m) (docs/008, docs/010);
  - 8192 m with `[World8192] Routing=1`, `PaintIndex=1` and an 8192 m physics root (`PhysicsRoot=1`, or
    `[WorldSize] PhysicsRootM` of 8192 or more): built, never run in the game (docs/026);
  - nothing loads past 8192 m.

  The shipped ini has every switch 0, so the default bound is 4096 m. `layout` prints the bound line and what a set
  needs to fit; `stitch` writes nothing past the bound.
- **CAW job chain.**
  1. `layout --write <file>` writes `{grid, layout, worlds, seed, weights, score, bound}`.
  2. `stitch --layout-file <file>` reads it; the worlds must be passed in the same order.
  3. carry writes `grid.json`: cols, rows, slot and side size, and each slot's world and road / sidewalk piece ranges
     (since 2026-12-04 also `layoutHash`, §7.4).
  4. `seam-roads plan` reads `grid.json`: it plans every inner seam, R1 leaves out a piece past its own world's edge,
     a seam with a sea slot gets nothing, it reads `stitched-<side>.png`, and the template's info step expects the
     stitched side. A carry without `grid.json` is a 2 x 2 grid, as before. It writes the CAW job.

  `world-build.ts` still names the WN2 sources and layout (rest of GS-1).
- **seam-roads distances.** These values were set for 2048 m worlds: end search 600 / 1000 m, along-seam slack
  200 m, land band and walk corridor 150 m. On smaller slots they are capped at the slot (the slack at a quarter
  slot). At 2048 m nothing changes [verified: on `build/carry` and `build/carry-w` the carved PNG and the CAW ops are
  the same as before]. The capped values are [inferred], and only synthetic worlds use them.

### 6.2 Grid support (2048 m source worlds unless named)

| Grid | Side | Status |
|---|---|---|
| 2 x 2 | 4096 m | works. Byte for byte the old output on `build/carry` and `build/carry-w`: PNG, `lots.csv` (491 rows, 489 kept), report, 33,749 carry files. Three worlds and a sea slot: stitch, carry and seam-roads ran |
| 4 x 4 | 8192 m | computed and searched. Exceeds the vanilla bound, so stitch refuses. Inside the bound with the World8192 switches (never run in the game). Needs 16 distinct 2048 m worlds (6 here) |
| 6 x 6 | 12,288 m | computed and searched. Exceeds 8192 m, so nothing loads. Needs worlds of 512 m or less (vanilla) or 1024 m or less (World8192) |
| 8 x 8 | 16,384 m | as 6 x 6: 512 m worlds (vanilla, 4096 m) or 1024 m worlds (World8192, 8192 m) |
| N x M | max(N, M) x 2048 m | works, padded to a square with sea slots. 1 x 2 or 2 x 1 fits (4096 m). 3 x 2 (6144 m) fits only with World8192: stitch and carry ran on the six local worlds with a World8192 ini. Paint (version 4 wide index, 384 x 384 tiles), roads, cells and bounds carried. Lots BLOCKED by `world-objects.ts` ("a child record holds tree instances") in New Orleans or Simburbia [inferred which]: an object-list limit, not a grid one |
| any, synthetic 64-256 m worlds | up to 8 x 8 | the invariant loop passes (§6.4) |

### 6.3 Layout search

`node tools/world-stitch.ts layout [--grid CxR] [--prefer-water] [--repeat N] [--seed S] [--top K] [--write <file>] <world>...`

- **Bag.** Each world `repeat` times, padded with sea slots to the slot count.
- **Exhaustive** when the bag holds 8 items or fewer (8! = 40,320).
- **Annealing** otherwise, seeded (mulberry32): 12 restarts x 400 x bag-length moves. A move swaps a slot with any bag
  item, so worlds can drop out. The start temperature is the mean |delta| of 32 random moves; it cools to 1/1000.
- **Deterministic per seed:** the same seed gives the same top K [verified, §6.4].
- **Score terms,** printed per layout:
  - mismatch: mean |edge height difference| over the seams that touch a world, in metres;
  - land seams: x 1000 with `--prefer-water`, else 0;
  - water seams;
  - edge pieces on a neighbour: x 1 per piece;
  - total.

  The stitch report ranks by mismatch alone.
- **Run times** (CPUs 0-1):

  | Case | Search | Candidates |
  |---|---|---|
  | 2 x 2, exhaustive | 1 ms | 24 |
  | 4 x 4, six worlds | 45 ms | |
  | 8 x 8, six worlds | 83 ms | 54,664 |
  | 8 x 8, `--repeat 11` (66 items, every slot filled) | 557 ms (1.5 s wall with loading) | 264,510 |

  The synthetic 8 x 8 pipeline case (65 worlds, search, stitch twice, plan) takes about 5 s.

On the six local worlds no two worlds have land on facing edges: every top layout has 0 land seams.

### 6.4 Test loop

Commands:

- `node tools/stitch-grid-test.ts --count N --seed S`: synthetic cases;
- `--mutants`: every mutation must make an invariant fail;
- `--regress <carry dir> [--worlds <dir>]`: the 2 x 2 output again from the worlds named in the carry's report,
  compared file by file.

**Synthetic cases.**

- Worlds: island, land and coast worlds of 64-256 m, sea 2-20 m. Lots have unique random 64-bit ids. Roads are
  dead-end roads, plus pieces past an edge.
- Grids: 1x1, 1x2, 1x3, 1x5, 3x1, 2x2, 2x3, 3x2, 3x3, 4x4, 2x5, 5x3, 6x6, 8x8 and 4x7.
- World count: from one less than the slot count to two more.
- Pipeline: search twice, stitch twice, road merge with slot offsets, seam-roads plan.

**Invariants:**

- slots never overlap and cover the square;
- every lot is inside the bounds and in exactly one slot, its own world's;
- seam pairs are symmetric and complete, and seam-roads plans the same seams;
- at most two road connectors and two walk corridors per seam;
- no road or corridor on a water seam, and no connector crossing one over water;
- lot ids are unique, and a repeated world is refused;
- search, heightmap and census are deterministic;
- the census lists every placed world's lots once;
- the size bound.

The synthetic loop does not run carry, because synthetic worlds have no resources. Carry is covered by the regression
and the real runs in §6.2.

**Results** (2026-12-02):

- `--count 200 --seed 1`: PASS 2387 of 2387 checks in 200 cases (115 s);
- `--mutants`: 8 of 8 caught;
- `--regress ../build/carry` and `--regress ../build/carry-w`: 6 of 6 each.

**Found by the loop and fixed:**

- Seams next to a sea slot got road connectors through the 1 m deep fill. Sea slots now sit at least 10 m under the
  sea, and seam-roads skips a seam with a sea slot.
- seam-roads search distances were larger than small slots.

### 6.5 Real worlds a bigger set needs

Local worlds: six of 2048 m (Aspen Islands, Niua Simoa, New Orleans, Obsidian Falls, Simburbia, Triada) and Hammond
Island at 512 m.

- **4 x 4:** 10 more distinct 2048 m worlds and the World8192 path; or 16 worlds of 1024 m (none here) for the vanilla
  4096 m.
- **6 x 6:** 36 worlds of 1024 m or less (World8192, 6144 m), or of 512 m or less (vanilla).
- **8 x 8:** 64 worlds of 1024 m (World8192) or of 512 m (vanilla). Hammond Island is the only 512 m world here.

Unequal sizes are refused today (Q-065-5), so a mix of sizes does not help yet.

### 6.6 Limits

- Q-065-4 (repeats) and Q-065-5 (unequal sizes) block repeated or mixed-size sets.
- GS-3 is not built: no rotation or mirror.
- The 4 x 4 of 2048 m and every set over 4096 m rely on the World8192 switches, which have never run in the game.
- How CAW treats a large flat sea slot is not run.
- seam-roads distances on slots under 2048 m are [inferred].
- The region self-checks in `world-stitch.ts --self-check` fail on this machine: the sibling `sims-3-modernization`
  checkout is missing (`tools/world-gen.ts`). This predates this build; the stitch self-check passes.

## 7. Review fixes (Rodney's review of PRs #4 and #6, 2026-12-04)

Offline, branch `fix/seam-review-1204`. No CAW run, no game run.

### 7.1 Bridge chains are kept

- Before: R1 left out every road chain with a bridge reference and a knot over water, so a source world's bridges
  were missing after the re-lay [verified, code].
- Now: a bridge chain is laid like any other chain. The report line `bridge chains over water laid: N` counts them.
  Whether CAW makes a bridge where the laid road spans water is [community-reported]. A CAW run checks it (§7.3).
- Still left out: chains past their own world's edge, and with `--gates` chains across a seam line. Rule T1 (§7.2) now
  fails the plan when leaving one out splits a network.

### 7.2 Rule T1: travel check, fails closed

`seam-roads.ts plan` checks travel after the re-lay. A failure exits 1 and writes only `seam-roads-report.txt` (no
heightmap, no CAW job). `--allow-split` writes both anyway, and the report keeps the failures.

- **Places:** the ends of road chains, which are junctions or the chain's own dead ends. Road (list 0) and sidewalk
  (list 1) networks are checked separately.
- **Per source world:** before = every source chain. After = the laid chains plus the seam connectors. Two places
  that one source world's network joined before must still be joined after. Otherwise the report names the world,
  the network, the number of parts and up to three chains left out (with the reason).
- **Assumption:** a laid chain joins its junctions again, because the CAW host snaps each road end to a free port in
  snap range [inferred; a CAW run checks it].
- **Per seam pair** (two worlds; a seam with a sea slot is no pair):
  - **road:** one component of the joined road network reaches both worlds;
  - **walk:** no road, but dry land links the seam (S4 "already walkable", or a walk corridor whose dry link is yes);
  - **boat-only:** neither.
- **Cross-world:** every placed world must reach every other by road or on foot. A world reached by boat only fails
  T1 (Rodney: cross-world travel must not be boat-only). Rules L1 and S1 now say so: L1 no longer recommends
  `layout --prefer-water`.
- **Effect on the release set [inferred]:** `world-build.ts slide-set` runs `plan` without `--allow-split`. docs/067
  §1.1 has one land crossing, two water seams and a closed seam, so its plan step now stops with T1 boat-only until
  a land link is made or `--allow-split` is chosen (open question).

Self-check (`node tools/seam-roads.ts --self-check`, synthetic):

- a bridge chain over a water channel is laid;
- on a 2 x 2 grid whose slot (1,1) is sea, the pairs are road, boat-only, walk and boat-only, and (1,1) fails as
  boat-only;
- through the CLI on a temporary carry folder, a junction pair joined by a chain past its world's edge exits 1 with
  only the report, and `--allow-split` writes the heightmap.

### 7.3 Runs that verify these items

- **Bridges:** a CAW `road` step along a source bridge chain over water. Then `seam-roads.ts check <world>` and a
  look at the saved road network: does CAW make a bridge piece, or a road on the sea floor?
- **T1 snap assumption:** the roads job of a set whose source worlds have junctions. Then count the components of
  the saved road network per source world and compare them with the plan's T1 line (no tool counts them yet).
- **Pair kinds in game:** one walk and one drive sample per road or walk pair (§3.6), and one boat trip per boat-only
  pair.
- **Layout hash (§7.4):** none for the tools half. The in-game check needs the hook below, then a game job: save on a
  set, re-split it from another layout, load the save, expect a refusal.

### 7.4 Layout hash: ties a set to its stitched layout

- **Hash:** `world-stitch.ts layoutHash`, 16 hex digits of the sha256 of the grid (cols, rows), the slot size and the
  world in each slot (row by row; null = sea slot). The same layout always gives the same hash; moving, swapping or
  dropping a world changes it. World contents are not hashed.
- **Written with the set:**
  - carry writes it into `grid.json` (`layoutHash`);
  - `seam-roads.ts plan` copies it into its report and the CAW job note;
  - `split --layout-hash <hex>` writes it into the set manifest `<Set>.atlas.json` (`layoutHash`);
  - `world-build.ts slide-set` passes the carry's hash to split.
- **Checked at load (tools):** `check <manifest> --layout <hex>` refuses the set when the manifest holds another hash
  or none (fail safe). `slide-set` passes it on its last check. Without `--layout` nothing changes (default off).
- **Self-checks:**
  - `world-stitch.ts --self-check`: the same layout gives the same hash, a swap or a sea slot gives another, and the
    load check names a mismatch or a missing hash;
  - the split self-check: split writes the hash, and check refuses another expected hash.
- **In game: not built.** The save side lives in other code:
  - born-paged per-save manifests (`born.inl`, header `atlas-born 1 guid ticks size time src`) key the world file's
    size and write time [verified, code];
  - the window map (`rebase-wr.inl` `WrWorldId`, only with `WindowRestore=1`) keys the set name and the main region's
    size and write time, and refuses a load with `wr-world-file-differs` [verified, code].

  A re-stitch writes a new world file, so both already refuse a save on another layout while they are on [inferred].
  The layout hash adds an identity that a CAW re-save of the same layout keeps.
- **Hook to build (owner's call):** behind a default-off switch, `born.inl` reads `"layoutHash"` from
  `<set dir>\<Set>.atlas.json` and writes it as `layout=<hex>` into its manifest header. This needs a format 2,
  because `src=` takes the rest of the line. At load it refuses when the set's hash differs, the way it treats a
  changed world file. The window map could carry the same field. Neither is built here: `born.inl` is in another
  lane's change set.
