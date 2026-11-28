# 064. Route graph by squares: what is designed, and the map-view pan stall (2026-11-28)

Static only: doc reads in this repo and in sims3-modernization ("s3"), no new disassembly (the REA session timed out
this pass, so every native claim below cites an earlier verified read), no run, no build. Tags: [verified] = read in
the disassembly, decompile or code by the cited doc; [inferred] = reasoned, not read.

Question (Rodney): does the Atlas plan split the route graph into squares and disable the squares no household is on?
Context: s3 docs/367 §1d (branch `feature/atlas-pan-stutter-1128`): panning the map view on the stitched 4096 m world
(docs/004) freezes the sim thread 2-6 s inside single route-engine ICs (`RouteManager_AddPrivateFootprint` /
`RemovePrivateFootprint` from boat dynamic footprints, `Route_GetOption`, `Route_SetAGS`,
`RouteManager_RoutingBlockerCheck2d`); Sunset Valley alone shows none.

## 0. Answers

1. **Designed: yes, as 512 m routing tiles, not 64 m squares. Built: only the offline and host halves.** docs/046 §3.1
   and §4.4 (LR-2 leave = compact the tile out of EA's live graph R, LR-3 enter = re-key it back under `world+0x918`
   with the route worker drained); which tiles are live follows the windows of docs/049 (one window per household
   location plus the camera window; household Sims always inside a window, H-2 pins a window for a household route).
   docs/049 §0 and §4.2: the 64 m squares are content only, "terrain stays on 256 m cells and routing on 512 m tiles".
   Built 2026-11-27 (docs/046 §4.8): LR-9 cut module, LR-4 host tile graph, LR-2 pack and send, LR-5 far-goal guard.
   **Not built:** the P3 compaction, LR-3 live enter/leave, LR-6/7 leg drivers. So in game today the whole stitched
   4096 m graph is live, and no tile is ever disabled [verified: package table docs/046 §6].
2. **The stall is most likely a lock wait, not a scan** [inferred, strong]: all four stalling ICs take the routing lock
   `world+0x918` (§2.2), and one of them (`Route_GetOption`) does no graph work at all. A route-worker job holding the
   lock for seconds on the big graph explains every frame; a footprint scan explains only the boat frames.
3. Design sketch for the missing live half: §3. Rodney's recollection is right in shape, and the plan keys tiles by
   window, which is a superset of "squares with a household Sim".
4. **Tiles would shorten the stall only indirectly and late** (§4). Ordered by how soon they help: s3's quick boat
   footprint cap removes the most frequent waiter, not the holder; a per-job cap on worker jobs that hold `+0x918`
   (s3 docs/134 §10) removes the holder for all four ICs; tiles shrink the graph those jobs search.

## 1. Prior Atlas design, by doc

| Doc | What it says about splitting routing | State |
|---|---|---|
| 046 §3.1 | two levels: a tile graph in the 64-bit host (entrances per 512 m tile, per-mode graphs) and legs planned by EA's own planner inside the live window | LR-4 built (host), LR-6 not |
| 046 §4.4 | enter steps: records into R, seam links from the P3 stash, water grid and shoreline keys, lot portals `W+0xA0`, closed-list table `0x6735C0` + clear `W+0xC0`, bounds scan + flood `0x66CE10`, notify s3 clones (`[RouteSnap]` DISCARD); leave = reverse plus compaction | LR-3 not built |
| 046 §3.4, H-2 | household, selected and unknown-scope Sims: routes inside a window untouched; a cross-window household route pins the window; never faked | decided 11-26 |
| 049 §2, §4.2 | windows 512 / 1024 / 2048 m per household location, camera window; routing tiles cover each window's bounding box; sim-only locations keep routing tiles within 350 m of household lots (fact §3.5 spawn reach) | design |
| 050 §4 | predictive stage S2 "routing tile" ahead of content; LR-3 enter is one atomic sim step with the route worker parked (HS-PS, G-646 cost unknown) | design + planner built |
| 019 §T | 512 m region squares, detail levels D0-D3 around viewer points; routing is not a separate level there | design |
| 010 | 14-bit chunk field in the lot portal record (`+0x4C`); per-region graphs and 64 m chunks rejected for 8192 m | static |
| 057 | houseboats crossing tiles; hull dynamic footprint goes through EA's toggle (`BoatRoutingComponent.cs:104-131`) | design |
| 004 | the stitched world's routing is never merged: CAW rebuilds one global graph for the 4096 m result | built (the test world) |

Not in any doc: tiles keyed on "household Sim on it" alone, or a per-square split of the **footprint store** (the
obstacle side, §2.1). docs/049 §4.2 lists world-lot objects as needing their own per-square paging (G-569).

## 2. EA's route graph at the native level (Steam 1.67)

### 2.1 Pieces [verified in the cited docs]

- **World graph R** (resource `0x05CD4BB3`, 32 m chunks; docs/004 §3.1, docs/002): waypoint records per chunk, a dense
  chunk table (empty chunks allowed, docs/049 §4.2), chunk id 16 bits so one graph ends at 8192 m (docs/046 §0,
  `0x6565A1`). A* is point-to-point with a Euclidean heuristic (s3 docs/99 §2.4); its closed-list offset table
  `0x6735C0` is built once (docs/046 §4.3 H-1), the per-chunk obstacle-ring cache `W+0xC0` fills lazily (`0x6580F0`).
  Search cost grows with the waypoints the A* expands, so with the graph it can reach, not with the world area as such.
- **Per-lot routing** (`0x046A7235`): not read this pass. Lot portals and lot-edge entries sit in `W+0xA0`
  (docs/046 §4.4) [verified 046]; the resource's layout is open (Q-064-1).
- **Footprint / obstacle store** (path planner `P = [world+0x95C]`): per-lot quadtrees (`LotQuadTree_Insert 0x666C50`),
  footprint map M, and the water grid `P+0xDC` that marks footprint outlines per quadtree cell (s3 docs/84 §2,
  docs/100, docs/156 rows `0x636BF0`, `0x670510`). Insert `PathPlanner_AddFootprint 0x6376D0`; remove by key
  `LotRouting_RemoveObjectFootprints 0x635700`, whose lot id 0 takes the all-lots branch [verified decompile, s3
  docs/89 §D-X].
- **Lock**: one recursive routing lock `world+0x918` serialises the sim thread and s3's async route worker (s3 docs/60,
  docs/670).

### 2.2 The four stalling ICs [verified in the cited s3 docs]

| IC | Path | Takes `+0x918` |
|---|---|---|
| `RouteManager_AddPrivateFootprint` | `0x75DCF0` -> `0x831BA0`; acquire `0x831BEF`, key `0x831BF4`; removes the old key-0x19 footprint via `0x635700` (lot 0 when the object has none and `flag` = boat), allocates a 0x48 footprint, inserts via `0x6376D0` or parks in the lock-key map | yes (s3 docs/89 §15.2) |
| `RouteManager_RemovePrivateFootprint` | `0x754610` -> `RemoveFootprintLocked 0x82A0C0` (key `0x82A0F6`) -> `0x635700` | yes (s3 docs/89 §14) |
| `Route_SetAGS` | -> `RouteFollow_EditPathForRoute 0x85FF30` -> `RouteFollow_EditPath 0x85F5A0` -> `0x82F0B0` (key `0x85F6CB`) | yes (s3 docs/670 §8.1) |
| `RouteManager_RoutingBlockerCheck2d` | `0x74E110` -> `RoutingWorld_BlockerCheck2d 0x82E340`, gate 0 `0x62EF7A` | yes (s3 docs/670 §12.2, docs/116) |
| `Route_GetOption` | with `[RouteAsync]` on this is s3's `GetOptionHook`: the READY poll that serves the worker's proxied requests and starts jobs (s3 docs/60 §2.1, docs/134) | through what it serves [inferred] |

### 2.3 Why one call takes seconds on the stitched graph

| Cause | Fits | Against | Tag |
|---|---|---|---|
| **Lock held by a route-worker job** | all four ICs wait on `+0x918`; s3 docs/134 §10 already found worker jobs hold `+0x918` with no cap (SyncCapMs caps only sim-thread plans) and the sim waits out the job at its next `+0x918` user; a boat or long NPC route over one 4096 m graph (four towns of water joined, docs/004) can expand far more waypoints than on Sunset Valley | the docs/367 record has no lock-wait field yet | inferred, strong |
| Linear scan inside the footprint call | boats with no lot hit the all-lots branch of `0x635700` (461 lots stitched vs one town); the water grid marks outlines per cell | linear in lots, not seconds by itself [inferred]; does not explain `Route_GetOption` or `Route_SetAGS` | inferred, weak |
| Rebuild of a whole region | none of the four bodies rebuilds a graph region (s3 docs/89 §15.2: direct callees fire no event, reach no managed code) | - | rejected [verified 89] |

Discriminator, cheap: s3 docs/367 plan step 1 (lock wait and holder in the taskstall record). Wait ~ stall = lock;
wait ~ 0 = in-call cost.

## 3. Design sketch: live half of the tiles (if Rodney wants it sooner than docs/046's order)

Unit: docs/046's 512 m tile (the cut module LR-9 and host store LR-4 already speak it); 64 m is too fine for R (16
chunks per tile edge is the smallest unit whose seam links stay a short list) [inferred].

- **Live set** = tiles touched by any household window, the selected Sim's window, the camera window, plus a one-tile
  ring; a Sim of unknown scope counts as household; a household Sim's planned route pins every tile on it (H-2).
- **Disable** = docs/046 §4.4 leave: compact the tile's records out of R, stash seam links, drop its footprints from
  the lot quadtrees and water grid (world-lot objects need G-569 first), then the closed-list and `W+0xC0` resets.
  **Enable** = §4.4 enter, one atomic step with the route worker drained (docs/050 G-646 cost unknown).
- **Obstacle store split** (new, smaller first step): footprints already live per lot; a disabled tile's world-lot
  footprints (boats, street objects) move to a per-tile side list, so `0x635700`'s all-lots branch and the water grid
  only see live tiles [inferred].

What breaks, and the answer:

| Case | Problem | Answer |
|---|---|---|
| NPC route crossing a dead tile | EA plans into a hole | LR-5 guard (built) refuses far goals; LR-6/7 legs through the host graph; off-screen NPCs handed to far-sim (docs/060) |
| Long routes (docs/046) | goal inside the closest-waypoint band snaps to the edge (I-046-2) | intercept at `0x7606E0`; leg goals >= 3 chunks inside |
| Boats | water routes span towns; hull footprint toggles | boat legs on the water-mode host graph; dynamic footprint through EA's toggle on enter (docs/057 HB-3) |
| Household Sims | none may see a dead tile | live set rule above; route pins; selected Sim at the edge = world switch (H-2) |
| Saves | dead tiles' state | tiles are static data rebuilt from the world file; no route state saved (G-502) |

Cost (Claude with agents; game jobs separate): P3 compaction port 3-6 h; LR-3 enter/leave 5-8 h; obstacle side
list 2-4 h; LR-6 walk legs 7-11 h; LR-7 cars and boats 7-11 h; total 24-40 h plus 5-7 Atlas test-world game jobs.

## 4. Against the stall and the s3 boat-footprint cap

- **Boat footprint cap (s3, building):** removes the most frequent waiter; if §2.3 row 1 holds, the sim then waits at
  the next `+0x918` user (`Route_SetAGS`, the blocker check), so the freeze moves rather than goes [inferred]. Keep it
  for the all-lots scan case, household and selected-Sim boats exempt.
- **Per-job cap on worker jobs holding `+0x918`** (s3, not built: docs/134 §10 names the gap): fixes all four ICs at
  once, for unseen NPC jobs only. This is the fix to test first [inferred].
- **Tiles (§3):** a smaller live R makes every job cheaper and keeps far boats out of the store, but they are 24-40 h
  away and only help when the camera and households are far apart; panning the camera moves the camera window, so a
  map-view pan would itself drive tile enters (one atomic step each) unless the map view is excluded from the camera
  window [inferred].

## 5. Claims and open questions

- V-064-1 [verified docs/046 §6, §4.8]: tile leave/enter (LR-2 compaction half, LR-3) is not built.
- V-064-2 [verified s3 docs/89, docs/670]: the four stalling ICs take `world+0x918` (GetOption through the hook).
- I-064-1 [inferred, then measured s3 docs/367 §1e, see §6.0]: the 2-6 s stalls are waits on a route-worker job, not
  work inside the ICs.
- I-064-2 [inferred]: boats with no lot pay the all-lots branch of `0x635700`, linear in lots.
- Q-064-4: lot-graph owner, holders and save path for unloading (§6.8).
- Q-064-1: layout of per-lot routing `0x046A7235`. Q-064-2: why the pan (not idle play) triggers the jobs: lot
  activation from the camera, or boats starting routes as the camera moves. Q-064-3: is `[RouteAsync]` on in the
  docs/367 build (the GetOption frame says yes) [inferred].

## 6. Rodney's design (2026-11-28): static sparse tiles, corridors, baked routes

Tags in this section: [design] = Rodney's decision, not built; [inferred] = reasoned, not read or measured.

### 6.0 Measured cause (s3 docs/367 §1e)

On the stitched 4096 m world the route worker holds `world+0x918` for up to 6.0 s (172.7 s in total over 4 min); the
sim thread waits up to 5.1 s; 11 stalls per minute. Sunset Valley's longest hold is 0.2 s [measured, s3 docs/367 §1e].
This confirms §2.3 row 1: the stall is the worker's job length on the large graph, so shrinking the graph the worker
searches is the direct lever [inferred].

### 6.1 Static sparse tiles

- Besides the window rule of §3 (LR-2 / LR-3), a tile with no lots that lies far from every lot and household Sim is
  **inactive by default**, whatever the windows say [design].
- **Corridors stay live:** tiles carrying roads, sidewalks and seam crossings keep their routing, so cross-quadrant
  travel, joggers and cars still work [design]. Corridor tiles come from the road network and seam bands the stitcher
  already knows (docs/032 roads, docs/046 §4.7 seam bands) [inferred].
- **Household exemption:** a tile with a household Sim on it, or on a household Sim's planned route, is always fully
  live; a Sim of unknown scope counts as household [design].
- Why it helps the stall: the worker's A* then cannot expand into the empty sea and wild land between the four towns,
  which is most of the stitched graph's extra size [inferred].

### 6.2 Baked routes (HPA*-style), at build time in the stitcher

- Per tile: entry / exit portals on its edges and the cost between each pair, which together make an abstract graph
  [design]. This is the docs/046 §3.1 host tile graph (LR-4, built) fed from the stitcher's cut (LR-9, built) instead
  of only at run time [inferred].
- A long NPC route plans on the abstract graph first, then runs EA's detailed search only inside the start and end
  tiles; the middle follows the baked legs [design]. The legs run through the docs/046 leg drivers (LR-6 walk, LR-7
  cars, service vehicles and boats) [design].
- **Coarse or baked routes are for NPCs, plus household long routes on Atlas worlds (§6.7).** Household local legs
  near start and end, and every nearby household route, use EA's full graph [design; superseded 2026-11-28 wording
  "NPCs only"].

### 6.7 Household long routes on the world planner (Rodney 2026-11-28): an exception to the household rule

- **Decision:** a household Sim's long or world-level route may use our world planner (the baked HPA* abstract graph of
  §6.2) to pick the corridor and the legs; the local legs near start and end, and all nearby routes, fall back to
  EA's planner [design].
- **Scope:** Atlas large worlds only. There EA's planner cannot route across off or unvisited tiles at all (§6.1,
  §6.6, docs/046 §1), so a long route has no vanilla result to match [design]. On vanilla-size worlds household
  routing stays pure EA [design].
- **Conditions** [design]:
  - the world planner only picks the corridor or legs; the Sim walks every leg with EA's own route and animations;
  - no teleports, skips or fakes;
  - the arrival time stays realistic, within normal walking (or driving) speed;
  - the selected-Sim and household safety guards stay (H-2 window pin, world switch at the edge, docs/046 §3.4).
- **Where it sits:** an exception to the household-untouched rule, specific to Atlas long routes. It is not under
  s3's `[Experimental] HouseholdToo` switch (s3 docs/271, default 0, realistic-only sites on vanilla worlds): it is
  **on by default on Atlas worlds**, because no vanilla path exists there to stay equal to [design]. On a world where
  EA could route the whole trip (vanilla size, or every tile on the way live), the household route stays EA's
  [inferred: the gate is "EA has no path", not world size alone].
- Effect on §6.5: BK-2 also serves household long routes through LR-6 / LR-7; the household test there becomes
  "nearby or EA-routable = EA; Atlas long route = legs" [inferred]; no extra package, +1-2 h for the gate and its
  tests.

### 6.3 Order

1. Window tiles (LR-2 compaction + LR-3) + static sparse tiles + corridors [design].
2. Then baking (abstract graph and leg use) [design].
3. Optional later, not needed now: a static measurement of the share of the stitched graph that lies in empty tiles,
   and the share of worker search time spent there [design].

### 6.4 Risks

| Risk | Effect | Answer |
|---|---|---|
| Route through an inactive tile | NPC plan fails or snaps to the tile edge (I-046-2) | LR-5 guard refuses; a leg through a corridor or a baked leg; household routes never see one (§6.1) [inferred] |
| Corridor gap (a road or path whose tile was marked inactive) | joggers and cars stranded or route-failing | corridors from the road and seam data, plus a build-time connectivity check per mode (walk, car, boat) [inferred] |
| Cars and boats | car mode walls non-road edges; boat routes cross open water | separate corridor sets per mode; open water tiles stay live for boat lanes or get baked boat legs (docs/057) [inferred] |
| Portal costs stale after a lot edit | baked legs too cheap or blocked | re-bake the touched tiles on save and in CAW; a lot edit marks its tiles dirty until then [design] |

### 6.5 Effort (Claude with agents; game jobs separate)

| Package | Work | Hours | Game jobs |
|---|---|---|---|
| SP-1 | static sparse-tile and corridor mark in the stitcher (lots, roads, sidewalks, seam bands, water lanes), per-mode connectivity check | 3-5 | 0 (offline) |
| SP-2 | inactive-by-default in game on top of LR-3 (needs P3 compaction 3-6 h + LR-3 5-8 h first), household / route pin exemption | 3-5 | 2 (stitched pan + cross-town NPC routes) |
| BK-1 | bake portals and costs per tile into the host store (extends LR-4 / LR-9), re-bake on save and CAW | 4-7 | 0 (offline vs full A*) |
| BK-2 | NPC long routes: abstract plan + detailed start / end search through LR-6 / LR-7 | counted in LR-6 / LR-7 (14-22 h) | 2-3 |
| **total** | SP-1 + SP-2 + BK-1, plus P3 + LR-3 (8-14 h); LR-6 / LR-7 as in docs/046 | **18-31 h** before the leg drivers | **4-5** |

### 6.6 Unvisited far tiles stay off (Rodney 2026-11-28)

- **Rule:** tiles farther out than the home lot's window that no household Sim has visited start route-disabled and
  stay so until a household Sim's trip or window reaches them (lazy activation) [design].
- **Rationale:** far Sims are deterministic far-model state machines (far-sim track: Dalexlol's FX-1 / FO / FS / FM;
  docs/060). Their movement is computed, not routed, so they never need EA routing out there [design].
- **Activation:** a household trip or long route (docs/046) to an unvisited tile turns on its tiles and the corridor
  ahead in stages before the Sim arrives (docs/050 stage S2 routing tile, leads from the predictor). The cost is an
  activation wait at the trip start when the predictor misses (docs/050 stutter model: 0 on a hit) [design].
- **Hand-off:** a far Sim entering a live window goes live at the window edge under the go-live rules (unseen only;
  docs/046, docs/049). A live NPC that leaves every window hands back to the far model [design].
- **Household rule:** household and unknown-scope Sims are never modeled instead of routed; their tiles are always
  live (§6.1) [design].
- **Interplay:** with the static sparse tiles (§6.1) and baked routes (§6.2), the baked abstract graph gives far-model
  travel times (LR-8) without turning any tile on [design].
- **Risks:**
  - First-visit hitch: the first trip into a never-visited area pays the whole enter sequence (docs/046 §4.4 steps,
    one atomic step per tile, G-646 cost unknown) [inferred]. Answer: predictive staging; fall back to a short
    activation wait, never a faked household route [design].
  - NPC services (carpool, mail, visitors) whose source is in an off tile and whose target is in a window: they spawn
    at the window edge instead of routing in from the source [design]. EA's spawn search reaches 346 m on footpaths
    (docs/049 §3.5), so the edge spawn must pick a live corridor point [inferred].
  - A household Sim's trip that turns around mid-way leaves activated tiles behind; they fall back under the window
    rule (§3), not the unvisited rule [inferred].
- **Effort** (Claude with agents; game jobs separate): visited-tile set and lazy-activation gate on top of SP-2 and
  LR-3, 2-4 h; staged activation through the docs/050 planner, 3-5 h; window-edge spawn for services, 3-5 h; far-model
  hand-off both ways, 2-4 h once the far-sim packages exist. Total **10-18 h** plus 2-3 game jobs on Atlas test worlds.
  **Depends on:** the far-sim packages (FX-1 / FO / FS / FM, Dalexlol), LR-3 and SP-2 (§6.5), and the docs/050
  predictor. Without the far model, NPCs out there would need routing and this rule cannot ship [inferred].

### 6.8 Unloading switched-off route tiles (Rodney 2026-11-28: "design it and add to plan")

**Measured** [verified, file index of `AtlasCawStitchedWN2_4096.world`, 779 MB uncompressed]:

| Resource | Entries | Uncompressed | Compressed |
|---|---|---|---|
| lot routing `0x046A7235` | 459 | 63.9 MB | 15.8 MB |
| world routing `0x05CD4BB3` | - | 2.2 MB | - |
| terrain paint `0x9063660D` | - | 3.6 MB | - |
| `0x0DC1E525` | - | about 0 | - |
| for scale: `0x00B2D882` / `0xB125533A` / object lists `0x4D1A5589` | - | 249 / 123 / 79 MB | - |

So the lot graphs, not the world graph, are the bulk of routing data on disk [verified, same index]. The live
in-memory graph is about 1.5-3x the file size, so about 100-200 MB at 4096 m and 0.5-1 GB at 8192 m [inferred,
unmeasured].

**Design** [design unless tagged]:

1. **Unit: the 512 m route tile** (§3). Unloading a tile frees its lots' routing graphs: through P1 lot paging where
   the lot is paged (docs/007, docs/016), through a routing-only unload where the lot stays resident. World-graph
   records inside the tile go too only if EA's world graph can be split per tile; docs/046 §4.4 leave (compaction into
   the tile, LR-2) suggests it can [inferred]; otherwise only lot graphs go. To verify statically before building
   (Q-064-4: the lot graph's owner, allocator tags and every holder of a lot-graph pointer).
2. **States: live -> switched off -> unloaded.** Switched off = in memory, not searched (LR-3, §6.1, §6.6). Unloaded
   = freed. A tile unloads only after it has been off for N minutes (start 5 min) and lies outside every window plus
   a margin of one tile (hysteresis). Reload comes before switch-on: the docs/050 predictor stages it ahead of a
   household trip (stage S2). Reload reads the tile from the world package, or from a host-side cache (docs/046
   LR-4 store) when the host has it.
3. **Corridors and the baked graph stay resident.** They are small (§6.1, §6.2) [inferred]; long routes and far-model
   travel times never need an unloaded tile.
4. **Household rule.** A tile with a household Sim on it, or on a household route (§6.7), is never unloaded; a Sim of
   unknown scope counts as household. Reload must finish before a household Sim enters; otherwise the trip waits at
   its start (realistic, no teleport, no fake).
5. **Safety.**
   - No leaks: drop on destroy, reset on world quit, size counters (tiles live / off / unloaded, bytes freed), queue
     check of the counters.
   - Live references into a freed graph are the main risk: pending route jobs, Sims holding path handles, the
     FindClosest cache `W+0xE0` and per-chunk cache `W+0xC0` (docs/046 §4.7.3, §4.3), lot portal entries `W+0xA0`.
     Cancel or drain them before freeing. Route jobs hold `world+0x918` (§2.2), so unload runs under that lock with
     the s3 route worker drained, like LR-3 enter [inferred].
   - Saves: no mod data in `.sims3`. An unloaded tile must save the same as a live one: lot routing is rebuilt from the
     world package, not saved per lot [inferred, to verify with the save path]; a sidecar only if the save writes it.
6. **Measurement plan (when built):** live routing bytes per tile from MemDiag and our counters, MB freed at 4096 m and
   8192 m, reload time per tile, and the sim-thread hitch on reload (p99 / max).
7. **Order:** after LR-3 (switch-off) and with or after P1 lot paging. Worth it at 8192 m and above; at 4096 m a small
   gain, about 2-5% of the 4 GB address space [inferred].
8. **Effort** (Claude with agents; game jobs separate): static pass Q-064-4 (lot-graph owner, holders, save path)
   2-3 h; unload / reload under `+0x918` with drain and cache resets 4-7 h; hysteresis, predictor hook and household
   gate 2-3 h; counters, MemDiag rows and selftests 1-2 h. Total **9-15 h** plus 2-3 game jobs on Atlas test worlds
   (4096 m stitched, then 8192 m).

## 7. References: existing libraries and games (checked online 2026-11-28)

"verified" = the source page or file was opened this pass; "unverified" = seen only in search listings or third-party
pages. Licenses only for code. Papers, blogs and talks are read and cite only.

### 7.1 Libraries and papers

| Item | URL | License | What it does / how it maps | Check |
|---|---|---|---|---|
| Recast/Detour | https://github.com/recastnavigation/recastnavigation | zlib | Tiled navmesh. `dtNavMesh::addTile` / `removeTile` add and remove tiles at run time (`Detour/Include/DetourNavMesh.h`); `DetourTileCache` streams tiles and stamps obstacles. Maps to the sparse tiles (§6.1) and window tiles (§3): a reference for tile-local data, seam links and run-time add/remove | verified (README, header) |
| HPA*: Botea, Müller, Schaeffer, "Near Optimal Hierarchical Path-Finding", J. Game Development 1(1), 2004 | https://webdocs.cs.ualberta.ca/~mmueller/ps/hpastar.pdf (now redirects to a 404); listing https://papersdb.cs.ualberta.ca/~papersdb/view_publication.php?pub_id=585 | paper | Clusters with entrances and precomputed crossing costs form an abstract graph; plan abstract, refine locally. This is the design of the baked routes (§6.2) | unverified (PDF 404, listing 502; citation from search listings) |
| `hierarchical_pathfinding` (Rust) | https://github.com/mich101mich/hierarchical_pathfinding | MIT | HPA* and hierarchical Dijkstra on grids, after the 2004 paper. A clean reference for the entrance and cost tables of §6.2 | verified (repo page) |
| Jump Point Search: Harabor, Grastien, "Online Graph Pruning for Pathfinding on Grid Maps", AAAI 2011 | https://ojs.aaai.org/index.php/AAAI/article/view/7994 | paper | Optimal pruning of symmetric paths on uniform-cost grids. It fits EA's waypoint graph poorly (not a uniform grid) [inferred]; at most useful for an offline per-tile cost bake on a 4 m grid | unverified (AAAI page blocked by a bot check; citation from search listings) |

### 7.2 Games and talks

| Item | URL | What it does / how it maps | Check |
|---|---|---|---|
| Factorio Friday Facts #317, "New pathfinding algorithm" (2019-10-18) | https://factorio.com/blog/post/fff-317 | Each 32 x 32 chunk is reduced to connected components, stored only for edge tiles, to make an abstract graph. A reverse, resumable A* on that graph gives the base A* its heuristic, and the base search still routes around real obstacles. **Our model for §6.2**: abstract per-tile components, exact EA search for the detail | verified |
| RimWorld regions (Tynan Sylvester, "Reachability at last", 2013) | https://ludeon.com/blog/2013/07/reachability-at-last | The map is flood-filled into walkable regions, and A* is skipped when start and goal regions differ, so it avoids costly failed searches. Maps to a cheap "no path" answer before the worker runs a doomed long search (the docs/367 pattern) [inferred] | verified |
| Nathan Sturtevant, sector abstraction for Dragon Age: Origins (AIIDE 2010 comparison paper; AIIDE 2007 talk slides) | https://www.cs.du.edu/~sturtevant/papers/sturtevant2010comparison.html ; https://webdocs.cs.ualberta.ca/~nathanst/aaai_tut2.pdf | Shipped a minimal-memory sector abstraction under tight memory, with an extra abstraction level and a post-mortem. Maps to the 32-bit memory budget of the baked graph | verified (paper page names DA:O and its abstraction); slides unverified |
| Supreme Commander 2 / Planetary Annihilation flow fields (Elijah Emerson, Game AI Pro ch. 23) | http://www.gameaipro.com/GameAIPro/GameAIPro_Chapter23_Crowd_Pathfinding_and_Steering_Using_Flow_Field_Tiles.pdf | Sector / portal high-level path plus cached flow-field tiles for hundreds to thousands of agents. Maps to NPC crowds and far-model travel: one field per goal tile shared by many NPCs [inferred]. EA's per-Sim planner stays for household Sims | verified (chapter opened; PA use from third-party pages, unverified) |
| Cities: Skylines pathfinding threads | https://colossalorder.fi/?p=1597 (CS2 diary) | Colossal Order says the original game runs pathfinding as its own workload beside the simulation, the main thread, audio and water. The page opened is the Cities: Skylines II traffic diary ("pathfinding and simulation take advantage of all the available processing power"). Maps to the s3 route worker off the sim thread | CS2 page verified; the original game's thread split unverified (forum quote only) |
| OpenTS3 | no public repository found; news: https://notebookcheck.net/The-Sims-3-may-get-biggest-upgrade-in-years-thanks-to-new-mod.1439056.0.html | 64-bit engine project for TS3 that keeps the original gameplay code, in development, no release date. Relevant if it replaces EA's router; contact planned (s3 handoff) | unverified (news only, no source) |

### 7.3 Usage (agreed with Rodney 2026-11-28)

- Write the HPA*-style baked routes ourselves, following Factorio's FFF-317 design (§6.2) [design].
- Use Recast/Detour's tile design as a reference; embed its code (zlib) only if that is cheaper than our own, judged
  by its 32-bit memory cost in TS3W.exe [design].
- Licenses: zlib and MIT code may be embedded with notice; papers and blogs are read and cite only [design].
- Household routes stay on EA's planner, except household long routes on Atlas worlds, whose corridor and legs come
  from our world planner while every leg is EA's route (§6.7) [design; updated 2026-11-28].
