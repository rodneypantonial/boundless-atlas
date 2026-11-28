# 065. A general world stitcher with routing between worlds (2026-11-28)

Design only: no build, no game run, no CAW run. Rodney's goal (2026-11-28): "a stitcher that can generally work for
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
- V-065-2: merged road and sidewalk networks stay unconnected across seams (`mergeRoads`, line 539).
- V-065-3: the build script hardcodes the four WN2 sources, layout `3,2,0,1`, seam 96, max height 300, 459 / 44.
- I-065-1: Setra is cut off by sea between the quadrants after the shared-sea lift (docs/063).
- I-065-2: CAW-made connectors get CAW's sidewalks and lane data; injected ones do not.
- Q-065-1: lot type values for base camp, tomb and travel-only lots in `0xD063545B`.
- Q-065-2: default policy for destination lots (Rodney).
- Q-065-3: does CAW's routing rebuild already connect walkable terrain across a seam band without a road (G-517)?
