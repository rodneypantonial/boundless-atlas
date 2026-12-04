# 066. Pixels: 64 m load cells inside the 512 m squares, receding fog, and far-sim rings (2026-12-02)

Design 2026-12-02; packages built offline on branch `feature/pixels-1202`, no game run (§7). It builds on docs/029
(rings, fog, imposter pager), 044 (terrain pager), 049 (windows), 050 (staged streaming), 060 (far machine, branch
`design/far-state-machine-1127`) and 064 (route squares). Tags:
**[verified NNN]** = shown in that doc; **[community]** = public reports about other games, not checked online this
pass; **[inferred]** = reasoned here.

## 0. Short answer

- **Two grains, one hierarchy.** The 512 m square stays the unit of every budget: memory headroom, routing tiles,
  CPU share, the imposter pager. A new **pixel** of 64 m (64 per square, 4,096 on a 4096 m world) is the unit of
  *state and order*: what is loaded, in what order it loads, which far tier a Sim in it gets. 64 m is not new: the
  paint pager and the object queue already key on 64 m squares, and window edges already keep one 64 m square of
  hysteresis [verified 044, 049, 050 S1/S4].
- **Pixels change the order and the waste, not the price.** A lot is still the atomic load (Lot_Load, sync renderer
  create on main) [verified 050 S3]. A pixel never loads half a lot: a lot belongs to the pixel of its centre, and
  its tier is the nearest tier of any pixel it covers.
- **Receding fog.** On the switch from map view to live mode, pixels load in rings out from the camera target, and
  EA's fog distance follows the loaded radius outward (docs/029 `Fog=1` writes those inputs). In map view nothing new
  loads, nothing unloads, and EA's imposters show the rest, as today [verified 029].
- **Sim rings in pixels.** One scope test, ring distance in pixels from the viewer set, picks the docs/060 tier:
  Live, then Parked, then Desc, then Stored or Generated (the state machines). Household Sims, the selected Sim and
  unknown scope are always Live [verified 060 §0].
- **What other games teach** (§4): keep sim distance and render distance separate (Minecraft 1.18), draw the map
  from a cache rather than live (Factorio), never freeze the far world (Minecraft chunk edges, Skyrim's unloaded
  NPCs), and calibrate the far model against the live one (X4's out-of-sector combat).

## 1. Grains

| Grain | Size | Count at 4096 m | Owns | Exists today |
|---|---|---|---|---|
| Pixel | 64 m | 4,096 | load state, load order, fog frontier, far tier | as the paint and object queue key [verified 044, 050] |
| Cell | 256 m | 256 | window centre moves | [verified 049 §4] |
| Square | 512 m | 64 | memory budget, routing tile, CPU share, imposter pager, ring geometry of docs/029 | [verified 029, 064] |

- The grains nest by powers of two, so a pixel's square is `pixel >> 3` on each axis [inferred].
- **Why 64 m and not smaller:** a TS3 lot is up to 64 m on a side [community], so a smaller pixel only splits lots.
  It would add bookkeeping and give no finer load. **Why not 128 m:** the order would be coarser, and nothing already
  keys on 128 m except the D3 render estimate [verified 050 S5].
- A pixel record is a few bytes: state, tier, last-seen tick, lot list offset. That is under 100 KB at 4096 m and
  under 400 KB at 8192 m. It sits in our own allocation, never in the Mono heap [inferred].

## 2. Receding fog: map view and back to live

### 2.1 Map view (no change to EA's view)

- Loading **holds** while the map is open: no new page-ins, no demotions. docs/029 already lifts the pager in map
  view, and EA shows every imposter [verified 029 §1].
- Routing stays as docs/064 sets it: no tile turns on because the camera panned. The pan stall came from route ICs on
  the stitched graph, not from rendering [verified 064 §2.2].
- Optional marker: pixels never loaded this session can carry Island Paradise's hidden-island cloud effect (docs/029
  `EdgeClouds`), up to `MaxClouds`. It tells the player "not seen yet", Factorio-chart style. It does not hide work,
  because nothing loads in map view [inferred].

### 2.2 Back to live

1. The camera target's pixel and every pixel holding a household Sim load first. They are the docs/050 TTV-0 set.
2. Then rings out from the camera target, nearest first, within the per-frame slice docs/050 already uses for S4.
   The reach is born's own (`FarM` + one pixel, review 2026-12-04): the fill reorders what born would load anyway.
   A wider reach waits for the 512 m square budget (G-066-7).
3. EA's fog end follows the **loaded radius**: the largest radius whose pixels are all published (S4p), measured from
   the camera position (the eye), not from its target. The fog start is 512 m inside it. Only lots born would load
   now count as unloaded: inside the reach and not backed off. The end is never nearer than the docs/029 start
   (1536 m) unless the camera target's own pixel is still loading, and never nearer than the docs/029 defaults
   (1536 / 2048 m) once everything is in [inferred; inputs verified 029 §2; review 2026-12-04, §7.6].
4. A pixel that loads but is then not needed is kept, not dropped. Under pressure the 512 m square budget demotes by
   least recently viewed. The camera-jump replay measured 0.0 s mean wait for keep against 15.3 s for always-demote
   [verified 050 §13.4, synthetic].

- **Limit:** EA has one fog distance around the camera, not a fog per pixel. The frontier is therefore a circle: the
  nearest unloaded pixel in any direction sets it. Clouds can mark a few frontier pixels, but no more than
  `MaxClouds` [inferred].
- **Limit:** pixels hold script objects resident, or parked under docs/060. The Boehm heap never returns memory
  [verified 050 §13.3 from 045], so a pixel that churns Sim or object creation grows the heap and frees nothing.
  Pixel demotion pages only render data, terrain and our own allocations.

## 3. Far-sim rings in pixels

Ring distance = Chebyshev distance in pixels from the nearest viewer point. Viewer points come from docs/029: the
camera target, every active household Sim, the selected Sim, every Sim of unknown scope. For the rings only, the
points those Sims are going to count too: the end of the route each is on, and the end of a route the crossing gate
holds at the edge (docs/022 §8.8.29 `CrossGate`, the wait of docs/046 H-2). A destination is then R0 before the Sim
arrives, so its NPCs go live unseen (review 2026-12-04, §7.6). Hysteresis is one pixel each way, as the window edges
have [verified 049].

| Ring (pixels) | Distance | Tier (docs/060) | What runs |
|---|---|---|---|
| R0: 0-6 | up to ~400 m | Live | EA, untouched; the far-Sim live radius 300-450 m [verified 049] |
| R1: 7-9 | ~450-600 m | Parked | Sim object kept, scheduler asleep, alarms held; go-live is cheap [verified 060 §1.2] |
| R2: rest of the windows | window | Desc | description only; travel by the baked graph's times (LR-8), no EA routing [verified 064 §6.6] |
| R3: beyond every window | - | Stored / Generated | state machine `F(seed, snapshot, inputs, t)`, evaluated only when observed [verified 060 §0] |

- **One test replaces seven.** docs/060 §0 counts seven Atlas pieces, each with its own distance test. The ring test
  is that single scope test. FM-6, the bridge to sims-3-modernization, reads the tier from the pixel table.
- **Household rule:** a household Sim's pixel is always R0. A trip moves R0 with the Sim, so the destination pixels
  stage ahead of time (docs/050 predictor, docs/046 H-2 window hold) [verified 050, 046].
- **The R1 band exists to hide the go-live cost.** A Desc Sim that walks into R0 would create its Sim object in view.
  R1 holds Parked objects, so crossing into R0 only wakes them [inferred from 060 §4.3 order].
- **Live stays inside born-loaded lots (review 2026-12-04; the lot-based test wins).** R0 is a Chebyshev square: at
  `R0=6` it reaches 384-448 m along an axis and up to ~630 m across the diagonal. Born loads a lot only within `FarM`
  (250 m, Euclidean) of the camera or a household Sim. So an R0 pixel can hold a born lot that is still empty. The
  rule for PX-5: a far Sim in R0 is Live only when neither the lot it stands on nor the lot its route ends on is a
  born lot still empty; else it stays Parked until the page-in (`PxSimTier` in `pixelcore.h`). The other option,
  `R0` no larger than `FarM`, would cut `R0` to 1 (181 m across the diagonal), under the 300-450 m live radius
  of docs/049, so it loses. Household, selected and unknown-scope Sims never take the test: always Live.

## 4. Other games: what went right and what went wrong [community]

| Game | What they did | Result | Rule for us |
|---|---|---|---|
| Minecraft (Java 1.18) | split "simulation distance" from render distance | players see far without paying to simulate it | rings (§3) are not render rings; fog and imposters are separate |
| Minecraft chunk edges | entities and redstone stop at unloaded chunks | farms break, mobs stall at the edge | the far world never freezes: R2/R3 keep a clock (060 §1.4) |
| Skyrim | 5 x 5 loaded cells, prebuilt distant LOD; NPCs in unloaded cells run a coarse schedule | far land always visible; NPCs go missing, get stuck, quests break on bad handoff | handoff at R1 is to a defined state with a position on a known path, never "teleport and hope" |
| X4 / X3 | out-of-sector combat resolved by simpler rules | far results differ from near results; players exploit it | fit far transition rates to live logs; a game job compares far and live statistics (PX-6) |
| SimCity (2013) | agent sim everywhere, small plots, cities in a region exchange by server | agents take the nearest, not the best; it does not scale; region sync broke | no per-agent sim past R1; regions exchange by deterministic records, not live sync |
| Cities: Skylines | full agent sim; stuck agents despawn | despawn hides failures; with despawn off, the gridlock is real | never delete a stuck far Sim; log it (a TS3 Sim is persistent) |
| Cities: Skylines II | shipped without enough LOD | high render cost at launch | imposters and stand-ins (S0) before any bigger world |
| Factorio | map view drawn from a charted cache; radar charts chunk by chunk | map view is cheap and honest about what is known | map view loads nothing (§2.1); "not seen yet" is a marker |
| RimWorld / Mount & Blade | world map parties and caravans are state machines; a full map only where the player is | scales; clean handoff on arrival | R3 as state machines; cap live areas (a split household = several R0 discs, docs/049 windows) |
| RimWorld, Dwarf Fortress | many fully simulated maps or units | frame rate falls with live count ("FPS death") | cap the R0 pixel count; over the cap, the oldest-viewed disc goes to Parked |
| The Sims 3 + NRaas StoryProgression | off-screen Sims driven by rules | town changes without full sim; whole-town autonomy still lags | rules for R3; EA autonomy only in R0 |
| The Sims 4 | small loaded lots; no story progression at launch | cheap, but the world felt static | far Sims must progress (R2/R3 run), not just pause |
| Star Citizen (entity streaming) | streaming persistent items and entities | long-running item-loss and stuck-entity bugs | far state is save data: sidecar files, atomic writes, a reload check per package (060 §3) |

Our own record points the same way:

- Keep beats demote [verified 050 §13.4].
- The script heap never shrinks [verified 045].
- The map-view stall was routing, not render [verified 064].
- A stitched world must be checked for input oddities. Today's find: two Obsidian Falls bridge pieces lie past its
  world edge, one 525 m out, and `tools/seam-roads.ts` now leaves them out.

## 5. Packages (all default off, each with an automated check and a game job)

| Id | What | Check | Game job |
|---|---|---|---|
| PX-1 | pixel table from lot positions at world load (lot -> centre pixel, pixel -> lots) | self-check on a synthetic lot list; counts match `lots.csv` | load the stitched world, log the table summary |
| PX-2 | ring evaluator: viewer set, Chebyshev rings, one-pixel hysteresis, every 30 ticks like the pager | replay of recorded viewer tracks: no flapping | 60 min natural, ring log |
| PX-3 | progressive fill and receding fog on map-to-live | order test (nearest first, TTV-0 first) | map round trips; time to fully loaded, fog log |
| PX-4 | map view hold (no loads, no demotions) and the optional "not seen" clouds | unit test of the hold | pan the map 2 min; no page-in lines, no route stall |
| PX-5 | ring to docs/060 tier through FM-6; household Sims and unknown scope pinned to R0; Live only inside born-loaded lots (§3) | scope test against 060's census | 60 min with far Sims in R1-R3; no household Sim ever leaves Live |
| PX-6 | calibration: live transition counts per state, compared with the far model's | statistics script | two 60 min runs, far against live |

Order: PX-1, PX-2, PX-4, PX-3, PX-5, PX-6. PX-4 comes before PX-3 because holding in map view is the cheaper win and
removes a stall source. PX-5 waits for docs/060's FM-6 bridge. Build state 2026-12-02: PX-1, PX-2, PX-4, PX-3 built
offline (§7.1-7.4); PX-5 and PX-6 blocked (§7.5).

## 6. Open questions

- G-066-1: the cost of one `Lot_Load` on main decides how many pixels per frame PX-3 can publish (docs/050 S3: cost
  unknown).
- G-066-2: whether EA's fog end can move every 30 ticks without visible pumping. docs/029 writes it only when it
  differs; PX-3 needs a rate limit.
- G-066-3: whether R1 Parked Sims cost enough memory to make the R1 width a budget question (unmeasured, docs/050 S6).
- G-066-4 (PX-4 build): the hold lets a page-in through in map view when a household, selected or unknown-scope Sim
  needs the lot (the household rule wins over "map view loads nothing"). Open: whether such a page-in in map view
  ever stalls the pan, and whether it should wait for the map to close when the Sim is not about to arrive.
- G-066-5 (PX-3 build): G-066-1 is a tunable only: `[Pixels] FillLots=1` lot per second in Born's own slot, not a
  per-frame slice. Measure one fill page-in at the map close before raising it.
- G-066-6 (PX-3 build): G-066-2 is a tunable only: `FogStepM=64` m per 30-tick update outward, inward at once.
  Whether either direction pumps visibly is a look job.
- G-066-7 (PX-3 build): the fill applies no memory or retention gate of its own: it loads the born lots docs/036
  would load anyway when the camera comes near, and keeps them (keep beats demote, §2.2 item 4). The 512 m square
  budget that demotes by least recently viewed is not built. Until it is, the reach stays at born's (`FarM` + one
  pixel, review 2026-12-04); the reach is a square of pixels, so its corner pixels lie up to 1.4 x farther than
  born's circle (open: cut the corners, or leave them to the budget).
- G-066-8 (PX-4 build): in the hold the imposter pager still lifts as docs/029 does in map view (EA shows every
  imposter); the terrain, paint and height pagers still serve EA's own reads. Whether either costs a stall during a
  2 min pan is the PX-4 game job.
- G-066-9 (PX-4 build): "seen" for the marker = a pixel within `R0` pixels of a viewer point in live mode this
  session, a proxy for "loaded and looked at"; it is not saved, so every load starts unseen.
- G-066-10 (PX-3 build): the fill orders from `CameraController.GetTarget()` as the map closes; whether that is the
  map's look-at point or the live camera's last target is not verified [inferred: the same controller].
- G-066-11 (review 2026-12-04): EA's fog distance is taken as measured from the camera position
  (`CameraController.GetPosition`) [inferred, not read in EA's fog code]. A look job with the camera pulled far back
  settles it.
- G-066-12 (review 2026-12-04): "the window hold" is read as the crossing gate's hold of a household-scope route
  (`Fog.Hold`, `[Rings] CrossGate=1`): its end point is a ring viewer. Without `CrossGate` only the route a Sim is on
  gives a point. Whether the slide refusal for a household Sim in the dropped column (docs/022 §8.5) needs a viewer
  point of its own is open.
- G-066-13 (review 2026-12-04): after a window shift the table is built again from `Lot.GetCenterPosition`; whether
  every lot reports its shifted centre by the next pager update (30 ticks) is not verified in game. "Seen" marks are
  dropped by the shift, so `MapClouds` shows visited pixels as unseen again after a slide.

## 7. Build status (branch `feature/pixels-1202`, 2026-12-02; offline checks only, no game run; review changes 2026-12-04 in §7.6)

Code: the pure core `native/atlas/pixelcore.h` (no EA types, no Windows calls), wired into `native/atlas/rings.cpp`
(the `rings` internal-call group) and the script half `mods/atlas/src/Rings.cs`. Section `[Pixels]` in `atlas.ini`,
every switch 0. Offline check: `native\atlas\test-pixels\build.cmd [--lots <lots.csv>]`. The same synthetic checks
run at boot as `atlas:pixels self-check`; a FAIL keeps every Pixels switch off and names the first failed check
(`tools/selfcheck-standdown-check.ts` audits the site). The rest of rings is unaffected by a pixel FAIL.

### 7.1 PX-1 pixel table: built

- **Switch** `[Pixels] Table=1` (rings `Tick` bit 16). At world load the script half feeds every non-world lot's
  centre (`Lot.GetCenterPosition`, whole metres, the pager's lot walk) through `RingsNative.PxLot`; `PxBuild` then
  reads the world bounds `WM+0xB4..+0xC0` [verified 021 §8] at that moment and builds the grid (min floored, max
  ceiled to 64 m), lot -> centre pixel (sorted by id, binary search) and pixel -> lots (offset list). A centre outside
  the bounds (the houseboat strip past the far z edge, docs/057) is counted `outside` and sits in no pixel; id 0 and
  duplicate ids are skipped and counted. Freed at world start and quit. Rings version 3, script build `rings-4`.
- **Log:** `atlas:pixels start Table=..`, `atlas:pixels self-check PASS (n checks)`, `atlas:pixels table
  pixels=WxH bounds .. lots= inside= outside= skipped= busy= most= kb=`, or `atlas:pixels table FAILED rc=..`.
- **Check:** `native\atlas\test-pixels\build.cmd --lots ..\build\carry\lots.csv` from the repo root (the
  stitcher's census of the 4096 m test set, kept beside the repo): synthetic 10 checks and census 5 checks, PASS. Census: 491 rows, 489 kept
  (2 `drop-seam`), 64 x 64 pixels, 489 inside, 0 outside, 0 skipped, 352 pixels hold a lot, at most 4 lots in one
  pixel, 27 KB [verified offline]. The census gives corners; the test takes centres with the stitcher's rotation
  reading (`tools/world-stitch.ts`, docs/004) [inferred from a verified reading].
- **Untested in game:** the bounds read at the moment of the build, `GetCenterPosition` against the census centre,
  the build time at world load, the summary line on the stitched world (game job: load it, read the line).
- **Review 2026-12-04 (§7.6):** the table is built again after a window shift.

### 7.2 PX-2 ring evaluator: built

- **Switch** `[Pixels] Rings=1` (builds the table too; Tick bit 32), tiers `R0=6`, `R1=9`, `R2=0` (pixels; `R2=0` =
  no R3: one EA world is one window until the docs/049 windows set it; a bad set falls back to 6 / 9 / 0). The
  script half's pager update (every 30 sim ticks, `Rings.PagerUpdate`) now also runs for Rings alone; it feeds the
  same viewer points (camera target, active-household Sims, selected Sim, unknown-scope Sims, houseboat shown points)
  and skips the lot walk and exemptions when the imposter pager is off. Native `PxCommit` rates every pixel by its
  Chebyshev distance to the nearest viewer pixel, with one pixel of hysteresis (a tier steps up at once and steps
  down only past its edge + 1 pixel, docs/049 §4.4). Rated only with the pager reason `ok`; map view, saves, travel,
  not-live and no household keep the last tiers (no demotion on a lifted update). Viewer list full (64): every pixel
  R0. Viewer pixels are R0 by construction, so household, selected and unknown-scope Sims never leave R0 [inferred
  from the rule; PX-5 reads the tiers]. Rings version 4, script build `rings-5`.
- **Log:** `atlas:pixels rings update= viewers= R0= R1= R2= R3= changes= flaps=` on a change (first 20, then counted;
  every update with `[Rings] Verbose=1`); the rings summary line (5 min, world quit) carries `pixels WxH rings
  updates= changes= flaps= R0..R3`. `flaps` = a pixel back to its old tier on the next update.
- **Check:** `native\atlas\test-pixels\build.cmd`: 9 synthetic checks (tier edges, hysteresis both edges, first
  rating, oscillation across one pixel edge = one change per edge pixel, jump and back counted as flaps, viewer
  pixels R0, overflow all R0) and a replay of six deterministic synthetic tracks on a 4096 m grid (walk 1,500
  updates, drive 600 with and without R3, edge oscillation 300, camera jitter with three random-walking Sims 600,
  camera pan 400): every pixel's tier checked each update against a breadth-first Chebyshev distance
  (`TierOf(d - 1) <= tier <= TierOf(d)`), every viewer pixel R0, 0 flaps on every track; PASS. No recorded viewer
  tracks exist (the docs/050 M-1 replay is synthetic too). Mutation: demoting without the extra pixel fails 6 checks
  (both edges, the oscillation, and the edge, jitter and pan tracks flap).
- **Untested in game:** the cost of the update (pixels x viewers: 4,096 x up to 64 at 4096 m, about 16,000 x 64 at
  8192 m; a distance transform if it shows in the tick), the ring log over 60 min of natural play (game job), and
  whether the houseboat shown points need their own rule.
- **Review 2026-12-04 (§7.6):** route ends and held routes of household-scope Sims are ring viewers too (`goals=` in
  the rings line).

### 7.3 PX-4 map view hold and the "not seen" marker: built

- **Switch** `[Pixels] MapHold=1` (Tick bit 64). The script half's rings task reads
  `CameraController.IsMapViewModeEnabled()` every sim tick and reports each change at once (`RingsNative.PxView`), so
  the hold does not wait for the 30-tick pager update. While it is on: `Born.Tick` starts no `camera near` page-in and
  takes nothing from the docs/050 planner's queue (`Predict.Next` is not called), both through `Rings.PxAsk`; the
  PX-3 fill waits (§7.4); the pager's commit adds no veto (it lifts as in map view today, so EA shows every imposter
  as docs/029 does) and PX-2 keeps the last tiers. Page-ins for a household, selected or unknown-scope Sim
  (`HouseholdRefusal`, `HurryReason`, a Sim on the lot) still run: the household rule wins over "map view loads
  nothing" [design choice, §6 G-066-4]. A held ask takes nothing from a queue, so queued work runs in its order
  when the map closes. The terrain, paint and height pagers keep serving EA's own reads (their prefetch already
  stops: the pager update feeds no viewer point in map view [verified in code, rings.cpp `Begin`]).
- **Switch** `[Pixels] MapClouds=1` (optional marker, Tick bit 128). In live mode with the reason `ok`, every pixel
  within `R0` pixels of a viewer point is marked seen for the session (the table's own allocation, freed at world
  start). In map view the script half places Island Paradise's cloud effect (EdgeClouds' effect name, needs that
  pack) on the pixels that hold a lot and were never seen, nearest the camera target first (ring order), at most
  `[Rings] MaxClouds`; placed again when the camera changes 512 m square; cleared when the map closes, at a save
  and at world quit, as EdgeClouds. A marker only: nothing loads.
- **Log:** `atlas:pixels hold on (map view) ... holds=N`, `atlas:pixels hold off after N ms: held camera= speculative=
  fill= demote= (queued work resumes)`, `atlas:clouds not-seen placed n= of m square= cap=`; `holds=` in the rings
  summary. Rings version 5, script build `rings-6`.
- **Check:** `native\atlas\test-pixels\build.cmd`: 7 checks: ring enumeration (ring r = its 8 r pixels once), hold
  off runs every kind, hold on runs only the Sim's work, a scheduler over a queue (fill, camera, Sim, speculative,
  demotion) runs only the Sim's item during the hold and the other four in their order after it, seen square,
  unseen pixels nearest first and capped; PASS (49 checks in all).
- **Untested in game:** the map view flag as the player opens and closes the map (and in Edit Town or build mode,
  where Born pages everything in anyway), the 2 min map pan job (no page-in lines, no route stall), whether the
  cloud effect reads well at the map zoom, and the effect cost of placing up to 48 effects per camera square.

### 7.4 PX-3 progressive fill and receding fog: built

- **Switch** `[Pixels] Fill=1` (Tick bits 32 and 64), tunables `FillLots=1` (lots per second, 1..4; G-066-1 open,
  so the conservative 1 that Born already uses), `FillM=0` (a shorter reach in metres; 0 = born's reach, `FarM` + one
  pixel, and a larger value is cut to that: review 2026-12-04, §7.6; before it 0 meant the docs/029 fog end, `D1Rings` x
  `SquareM`), `FillMaxS=120` (give up), `FogStepM=64` (outward fog step per update, G-066-2 open).
- **Changed by the review of 2026-12-04 (§7.6):** the reach, what counts as pending, the fog floor, the fog measured
  from the eye, and no fill lot in a pause. The text below is the first build; §7.6 says what differs.
- **What it does:** each time the map view closes (the PX-4 edge, so it needs no `MapHold`) a fill starts. The lots
  it loads are the born lots still empty (docs/036: the only lots that page in during play; `AtlasBornPending` in
  `born.inl` hands rings.cpp the pending ids, the one in flight included). Every pager update (30 sim ticks) it
  rebuilds the order: the TTV-0 set first (the camera target's pixel, then each other viewer point's pixel: household,
  selected and unknown-scope Sims and shown houseboats), then the rings out from the camera pixel, nearest first, up
  to the reach. `Born.Tick` (once per second) keeps its reasons in their order (household refusal, hurry, a Sim on
  the lot), then takes `FillLots` lots in fill order through `Rings.FillNext` (backed-off lots skipped, reason
  `pixels fill`), then the docs/050 speculative head; `camera near` page-ins wait while a fill runs, since the fill
  orders the camera's lots itself. Opening the map again cancels the fill (the PX-4 hold also stops it).
- **Fog** (only with `[Rings] Fog=1`): the end is the loaded radius = complete rings around the camera pixel x 64 m
  (at least one pixel, so EA's fog curve keeps a nonzero width), at most the docs/029 end; the start is the docs/029
  gap (512 m at the defaults) inside it, never below 0. It moves inward at once (an unloaded ring is never shown
  clear) and outward at most `FogStepM` per update. Once every ring is in, the end climbs back to the docs/029 end and
  the fill ends there, so the fog is never nearer than the docs/029 pair after a complete fill; at `FillMaxS` or a
  cancel it goes back to the pair at once. `FogTick` now writes the current want and keeps a copy of its own last
  write, so its own moves are not mistaken for an EA config re-read (EA's originals stay saved for the restore at
  quit; the restore compares with that last write).
- **Log:** `atlas:pixels fill start (map view closed) rings= FillLots= FogStepM= FillMaxS= fog ...`,
  `atlas:pixels fill update= pending= rings complete k of n fog s-e` (rate-limited), `atlas:pixels fill done |
  gave up (FillMaxS) | cancelled (map view) after N ms`, born `page-in ... why=pixels fill`; summary `moves=` (fog)
  and `fills=`. Rings version 6, script build `rings-7`.
- **Check:** `native\atlas\test-pixels\build.cmd`: 9 core checks (pending map, order with the camera and household
  pixels first then rings, loaded rings, fog target, fog step, first update, TTV-0 lots first, a small fill to the
  end) and a replay on a 4096 m world (300 lots, 123 pending, two household Sims far out, a 10-update hold in the
  middle), fixed and moving camera: TTV-0 lots before any ring lot, nearest first, fog end never past the loaded
  radius, never more than 64 m outward per update, start 512 m inside the end, the docs/029 pair at the end, nothing
  loads in the hold and the same lot is next after it, the fill ends. PASS (65 checks in all). Mutations: no outward
  rate limit fails 3 checks, household pixels dropped from the TTV-0 head fails 4.
- **Untested in game:** the map round trip job (time to fully loaded, fog log), whether the fog moving every 30 ticks
  pumps (G-066-2), the cost of one fill page-in per second at the map close (G-066-1), whether the camera target in
  map view is the map's look-at point (the fill orders from where the map leaves the camera; inferred), and the
  fill against Apex's fog writes on the bridge (docs/021).

### 7.5 PX-5 and PX-6: blocked, not built

- PX-5 (ring to docs/060 tier through FM-6) waits for docs/060's FM-6 bridge, which is not on this branch's base
  (docs/060 lives on `design/far-state-machine-1127`). PX-2's tiers are logged only until then. Its Live test is
  decided and in the core (§3, §7.6): `PxSimTier`, lot based.
- PX-6 (calibration of far transition rates against live) needs the far model and two 60 min game runs; no far
  model to compare is built.

### 7.6 Review changes 2026-12-04 (branch `fix/px-review-1204`; offline checks only, no game run)

The owner's static review of PR #5 (`docs/data/review-dalexlol-atlas-1203.md`, A-M1..A-M5, A-m2) asked for these
before any `[Pixels]` switch is turned on. Every switch stays 0. Rings version 8, script build `rings-8`.

| Review item | Change | Where | Check (`test-pixels\build.cmd`) |
|---|---|---|---|
| A-M5 fault mid-fill | the owner's fix, taken as is: a `PxCommit` fault ends the fill and puts the fog back | `rings.cpp` `IcCommit` | build |
| A-M1 fill reach | reach = `[PagedLots] FarM` + one pixel (4 rings at 250 m), not the 2048 m fog end; `FillM` only shortens it | `PxFillReach`; `rings.cpp` `PxFillBegin` | "PX-3 reach"; both replays: no lot past the reach loads |
| A-M2 (a) pending set | pending = lots born would load now: inside the reach, and not backed off (the script half feeds Born's backed-off lots each update) | `PxDropIds`, `PxLoadedRings`; `Born.BackedOffFeed`, `IcPxBackoff` | "PX-3 pending = what born would load now" |
| A-M2 (b) floor | the fog end is never nearer than the docs/029 start unless the camera target's own pixel is pending | `PxFogTarget` | "PX-3 fog floor"; the small fill; both replays |
| A-M2 (c) eye | loaded rings are counted around the camera position's pixel; only pixels inside the target's reach count | `PxLoadedRings`; `Rings.PixelViews`, `IcPxEye` | "PX-3 fog measured from the eye pixel" |
| A-M3 PX-5 Live | decided: the lot-based test (§3). A Sim in R0 on, or routing to, an empty born lot stays Parked | `PxSimTier` (PX-5 calls it; no caller yet) | "PX-5 Live only inside born-loaded lots" |
| A-M4 (1) viewer points | ring viewers also take the end of each household-scope Sim's route and of each route the crossing gate holds; rings only (not the pager, the strip pick, "seen" or the fill head) | `PxViewJoin`; `Rings.PixelViews`, `Fog.HeldGoals`, `IcPxGoal` | "PX-2 a household route destination is a ring viewer" |
| A-M4 (2) window shift | the table remembers the window shift it was built at; a new shift drops the table, tiers, seen marks and fill (fog back at the docs/029 pair) and the script half feeds the lots again within 30 ticks of the slide's end; nothing is rated on the stale table meanwhile | `PxFrameStale`; `IcPxStale`, `Rings.PixelsStale` | "PX-1 a window shift makes the table stale" |
| A-m2 pause | no fill lot while speculative work is not allowed (`Predict.Allowed`: paused, CAS, build, a rebase) | `PxFillLotsNow`; `Born.Tick`, `IcPxFillLots` | "PX-3 no fill lot while the game is paused" |

- **Check:** 70 checks PASS (60 before; the 5 census checks of `--lots` not run here). Mutations: each of these eight fails at least one check:
  floor removed, fog from the target, reach at the fog end, backed-off lots kept, no Live test, pause ignored, shift
  not seen, goals dropped. The replay now holds 3,000 lots (1,203 pending) with the reach at 4 rings: the fixed camera
  loads 24 lots (3 TTV-0) in 41 updates and leaves 1,179 past the reach.
- **Fog during a fill now:** camera target's pixel pending: the end sits at the loaded radius from the eye (64 m at
  least). Otherwise the end is the docs/029 start (1536 m, start 1024 m) until the reach is in, then it steps back
  to 2048 m. The 0-256 m fog of the first build is gone.
- **Not changed:** the fill's TTV-0 head (the standing viewers' pixels), the map view hold, the order inside the
  reach. A-m3 (a lot's tier is its centre pixel) and A-m9 (viewer 0 is the camera) are open.
- **Log:** `atlas:pixels rings ... viewers= goals=`, `atlas:pixels table stale: window shift (a, b) -> (c, d): ...`
  followed by a new `atlas:pixels table` line, `atlas:pixels fill cancelled (window shift)`.
- **Untested in game:** all of it. Game jobs, each on the stitched 4096 m world with `[PagedLots] Probe=1`,
  `BornPaged=1`: (1) `[Pixels] Fill=1`, `[Rings] Fog=1`, open and close the map away from home: read `fill start
  rings=4 (256 m)`, every `why=pixels fill` lot within 4 pixels of the camera's pixel, the fog pair in the `fill update`
  lines (1024-1536 unless the camera's pixel was pending), and that nothing loads while paused; (2) the same with
  the camera pulled far back, for G-066-11; (3) `[Pixels] Rings=1`, `[Rings] CrossGate=1`, send a household Sim
  across town: read `goals=` above 0 and the R0 count rising before arrival; (4) `[Rebase]` window mode with
  `[Pixels] Table=1`, one slide: read the `table stale` line and the new table summary (G-066-13).
