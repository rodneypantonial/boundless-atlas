# 046. Long routes past the live window: what EA does today, a two-level planner, seam stitching (2026-11-26)

Static research only: no game run, no CAW run, no build. Closes the knowledge gap behind docs/022 §8.9 (branch
`feature/rebase-p3-1126`: 512 m routing tiles in the out-of-process store, ~185 KB per tile, 32-51 h). Read with
capstone on our Steam 1.67 `TS3W.exe` copy (image base `0x400000`), the sims3-modernization ("s3") routing docs
(s3 docs/11, 60, 94, 99, 141, 142, 676) and a grep of the local script decompile (`game-copy/analysis/decomp`, never
committed; methods are named and paraphrased, no code is quoted). EA 1.69 not checked.

Tags: **[verified]** = read in the disassembly or the decompile in this pass; **[verified NN]** = verified in that
doc, not re-read; **[inferred]** = reasoned from verified facts, with the test that settles it; **[community]** =
player or modder report. Claims are numbered V-046-n / I-046-n (§8); gaps are G-493..G-506 and G-519, G-532..G-536 (§9, docs/030).

## 0. Verdict

Decisions (Rodney 2026-11-26): **H-2 accepted** (a household Sim's cross-window route holds the window until it
arrives; selected Sim at the edge = world switch with loading screen; never faked). **G-502:** a save mid-trip
saves the Sim at its spot, EA re-plans at load, no leg state in `.sims3`.


- **Confidence in the design: medium.** The planner side is well mapped (s3 has spent ~20 docs on EA's router) and
  nothing in it needs a world-sized graph: EA's A* is a plain point-to-point search with a Euclidean heuristic, so
  "plan to a seam waypoint" is an ordinary vanilla call. What is weak is the live half: re-keying chunks under a
  running game (two new stale holders found here, §4.3) and the script-side leg driver (where EA's interactions
  decide "walk / drive / give up" on a single plan result, §2).
- **Hard stops: none found.** The 16-bit chunk id caps one live graph at 8192 m (docs/037 HS-2, `0x6565A1`), which
  the tile design accepts by construction. Two items are close to hard and become rules: (1) the A* closed-list
  offset table is built once per process and silently goes stale when a chunk's waypoint count grows (§4.3, H-1);
  (2) a household Sim whose route leaves the window cannot be served by EA's planner, so it must pin the window,
  never be faked (§3.4, H-2; accepted by Rodney 2026-11-26). Neither needs a code path EA lacks.
- **What EA does today with a goal outside the loaded graph** (§1): it cannot happen in vanilla (R is the whole
  world). In an Atlas window it fails cheaply and cleanly: no goal waypoint within the closest-waypoint band
  (about 100-200 m from the goal) gives planner code 5, script `FailedBecauseNoPathToDestination`, then EA's
  route-fail behaviour (balloon, retries, `PlanToLot` fallback). Inside the band the planner snaps to the window
  edge and appends a straight last segment into unloaded land [inferred]: that case must be intercepted.
- **Packages** (§6): 10 packages, **41-65 h** of Claude-with-agents time plus 7-9 game jobs and 1-2 CAW jobs, up
  from 32-51 h: the extra is the closed-list and chunk-cache re-init (H-1, §4.3), the s3 clone invalidation, the
  script-side leg driver being larger than docs/022 §8.9.3 assumed (§2), and the tile cut from per-region CAW
  graphs, shared with docs/047 CW-4 (§4.5: region seams carry no links, so a pure chunk re-map walls every seam).
- **Seams and the closest-waypoint cache** (§4.7, 2026-11-27): a region graph built alone holds no reference past
  its bounds (G-504 closed, verified in both binaries). EA's builder is not local: all waypoints go into one
  triangulation, so a fixed 3-chunk seam band is not safe; bands come from square 4096 m CAW windows (a 4096 x 2048
  pair build is corrupt, EA's encoder takes z from c div h) cut by a ring-equality rule, built as
  `tools/seam-band.ts` (G-505). The FindClosest cache `W+0xE0` keeps absolute chunk ids and raw record pointers
  across plans; a default-off invalidation after every chunk-table move is built (G-506). Both on branch
  `feature/lr-fc-invalidate-1127`. New G-519: the rebase Rt pass lacks the closed-list re-init and `W+0xC0` clear
  that a one-way slide needs.

## 1. EA's planner when the goal is not in the graph

Vanilla loads the whole world's waypoint graph R (`world+0x54`) at world load; every lot's portals and every
open-ground point has a waypoint within a few metres [verified s3 99]. So "goal outside the loaded graph" never
occurs in a stock game; it is new with the window. What the code does with it:

| Case (Atlas window) | What EA's code does | Tag |
|---|---|---|
| Goal point beyond the world extents (x or z >= `WM+0xBC/+0xC0`, or < 0) | the closest-waypoint gather `0x654790` steps over sample columns at 32 m (table `0xFED2A8`: -32 .. 160 m, shifted by -32 m per try, up to 3 tries) and **skips every sample < 0 or >= the world size** (`fcomi` at `0x654830`, `comiss [WM+0xBC]` at `0x654844`); samples are skipped, not clamped | verified |
| Goal inside the extents but in empty chunks (count 0: outside the live window, or a stashed tile) | the gather finds no candidate unless a live waypoint lies inside the sample band (about 100-200 m from the goal, from the table) | band [inferred from the constants; widening per try not fully read] |
| No goal waypoint (open-ground goal, one record) | `PathPlanner_PlanHierarchical 0x65E0D0`: `ClosestWaypoints_Find 0x65BB90` fails, cleanup, **return 5** (no route); no A* runs, so the failure is cheap | verified (decompile, `0x65FA1E` -> return 5) |
| Several goal records | one closest-waypoint try per record in score order; all fail -> 5 | verified s3 99 §2.8 |
| Goal waypoint found at the window edge (goal within the band) | A* to the edge waypoint, then a goal node (type 7) from it to the goal point: **a straight leg into unloaded land**; the routability test `0x659390` checks the candidate, not the leg's far end | flow verified s3 99 §2.8; the straight leg [inferred, test T-L1] |
| Goal inside a lot that is not live (paged, frozen, stashed) | `World_LotLookup` finds no live lot or the world lot -> open-ground case above; a live lot record with no live portal -> code 4 (no lot entry) | inferred from s3 99 §2.8 step 7 |
| Planner code -> job status -> script | 4 -> 7, 5 -> 8: both map to `FailedBecauseNoPathToDestination` (with blocker id and location from path `+0x160/+0x164`); 6 (no goal) -> `FailedBecauseNoDestinationSpecified` | verified s3 11 Q1 |
| Destination object at `OutOfWorld` / invalid | script `Route.IsDestObjectInvalid` returns `FailedBecausePlannerAborted` before any native call | verified (§2) |
| Amplifiers after the failure | `PathPlan_WithRetries 0x661B50` re-runs on 6, and once per distinct goal lot on 5 with > 2 goals; `RoutingJob 0x81C67A` runs a second plan with relaxed flags (`ReplanToFindObstacleWhenPathPlanFails` is set for every Sim route) | verified s3 11 Q1 |
| Cost | a goal with no waypoint costs a few gather passes per try; a goal whose waypoint exists but is unreachable floods the start's reachable part (s3 142: up to seconds) | verified s3 142 |

So the hook for long routes cannot be "let EA fail and react": the failure is cheap, but the script layer turns it
into a visible route fail (§2), and the band case produces a wrong path. The long-route decision has to be taken
before EA's planner sees the far goal.

Other native entries that plan without a script caller: `World_FindPlaceOnRoadOffScreen 0xC7BF70` calls
`Route_PlanLocked 0x82C6E0` twice [verified s3 11] (NPC car spawn points); it searches near the camera, so it stays
inside the window [inferred].

## 2. Script side: who asks for long routes and what they do on a failure

Grep of the local script decompile (Sims3GameplaySystems, ScriptCore, SimIFace); methods named, behaviour
paraphrased. Line numbers are left out on purpose (they belong to the local decompile only).

### 2.1 What the script does with a failed plan

| Where | Behaviour | Tag |
|---|---|---|
| `ScriptCore.Route.Plan` / `IsDestObjectInvalid` | destination object at `OutOfWorld`, invalid or origin -> `FailedBecausePlannerAborted` before any native call (the only writer of that result, matches s3 11) | verified |
| `SimRoutingComponent.DoRoute` | a failed plan runs the failure behaviour, exit reason `RouteFailed`, returns false; **no re-plan of a failed plan**; re-plans only when pushed mid-route or the goal is blocked by a Sim | verified |
| `DoRouteFailureBehavior`, `GetRouteFailPath*`, `Sim.PlayRouteFailure` | route-fail balloon and animation; with `ReplanToFindObstacleWhenPathPlanFails` (on by default) a route to the blocker first | verified |
| `GoHome.Run` (NPCs and household with a home lot) | three tries (`PlanRouteIntoLot`, `PlanToLot`, `PlanToLot` with water); then gives up; **no teleport** | verified |
| `Sim.GoToVirtualHomeInternal` | route toward the lot, then fade out and destroy; a failed route also fades out and destroys | verified |
| `Lot.TryTeleportAndReplan` (`RouteToDoor`, `RouteToMailbox`) | when the remaining route exceeds the caller's `maxRouteLength`, fade, teleport to that distance before the goal, re-plan; service cars, pizza, police use 30 m (`Service.kMaxDistanceToRouteFromServiceCarToLotWithoutTeleporting`) | verified |
| `ServiceSituation.RouteToLot.OnRouteFailed` | three retries then exit; `Immediate` places the worker on the lot | verified |
| `GoHereWithSituation.HandleGoHereFailure`, `MovingSituation`, `MovingWorldUtil` | fail behaviour `Teleport` or `RemoveFromWorld` | verified |
| `CarNpcManager.DriveFromPointToMatrixWithinTime`, `CarpoolManager` | an always-saved alarm teleports the car to its parking spot after the travel time; a failed drive teleports at once | verified |
| `Sim.AttemptToPutInSafeLocation` (reset) | `FindGoodLocation`, front door, home / current lot position | verified |
| unseen or low-LOD Sims | no script "teleport if off-screen" option; only fade priorities | verified (absence by grep) |

So a far goal that reaches EA's planner ends, for most callers, in a visible route fail and a cancelled
interaction; for a few callers in an EA teleport or destroy. Neither is acceptable for household Sims, and the
visible failure is wrong for everyone. The decision has to be taken before the plan.

### 2.2 Who asks for long routes

| Kind | Where | Fact | Tag |
|---|---|---|---|
| walk vs drive | `SimRoutingComponent.SetRouteOptions`; `Car.Startup` -> `Route.SetMinimumDistanceForCarTravel` (30 m, every world); `DriveToLotInServiceCar` lowers it to 10 m while planning | car planning is on for every Sim child or older; **the native planner picks walk or car per plan** | verified |
| community lots, dates, rabbit holes | `GoToCommunityLot`, `VisitCommunityLot`, `VisitLotWithDate`, `RabbitHole` | 50 % (`Lot.kChanceOfGoingToCommunityLotByCar`) turn car planning off: the Sim walks the whole way | verified |
| getting into the car | `GetInVehicleRouteAction.PerformAction`, `Sim.GetNpcVehicle` | car placed at the route's first point under a fade; NPC non-drivers get a taxi or a conjured car | verified |
| arriving NPC cars | `CarNpcManager.InitCarForLotRoute`, `World.FindPlaceOnRoadOffScreen` | start point = an off-screen road point at about travel time x car speed from the parking spot; no fixed edge spawn | verified |
| leaving NPC cars | `CarNpcManager.DriveAwayInNpcCar`, `DriveOffscreenAndRelease` | drive to an off-screen road point about 100 m away, then destroy car and driver | verified |
| carpool, school bus, taxi | `CarpoolManager`, `Vehicle.CreateTaxi` | start off-screen within the travel time; empty car drives off and is released | verified |
| NPC spawn on foot | `SimDescription.Instantiate(Lot)` / `InstantiateOffScreen`, `Service.GetPositionInRandomLot` | off-screen footpath point within 30 m then 200 m of the lot entry | verified |
| going home | `Sim.MakeSimGoHome` (~141 call sites) | home lot: `GoHome` routes the whole way (car, boat or foot); no home lot: `GoToVirtualHome` | verified |
| subway, hover train | `SimRoutingComponent.CheckAndUpdateRouteForStations` | stations when they save >= 10 m; skipped when start or end lot is the no-lot id | verified |
| work, school | rabbit-hole and carpool paths above | Sim fades out at the rabbit-hole entry | verified |
| move-in, story progression | `GameplayMovingModel.TryInstantiateSim`, `MovingSituation` | spawn off-screen at the home lot, or walk with fail behaviour `Teleport` | verified |
| bikes, horses | `Sim.GetBikeIfAvailable`; `GoHome` horse riders | exist; choice not traced | open (G-503) |

### 2.3 Route state that lives across ticks and saves

- **Routes and route-action queues are saved** (`ScriptCore.Route` with a native handle through
  `RouteHandleWrapper`, `RoutingComponent.mRouteActions`), and **every one is re-planned at world load**
  (`RoutingComponent.PostWorldLoad` -> `ForceRouteReplan`; `GetInVehicleRouteAction.OnLoad` re-plans as a car)
  [verified; the caller of `PostWorldLoad` not traced]. Long-lived route fields: `FollowRouteAction.mRoute`,
  `RouteContext.mActiveRoute`, `GetInVehicle*.mOriginalRoute`, `LeaderGoHereWith.mRouteToFollow`,
  `TravelUtil.mRoute`, `Houseboat.mCurrentRoute` and others [verified].
- Runtime re-plans of everything: `LotManager.ForceReplanOfAllSimRoutes` (options, edit town), and
  `OnBuildBuyExit` / `OnRoutingDataChanged` insert a re-plan action [verified].
- The `CarNpcManager` arrival alarms hold a target transform and are always saved [verified].
- No script-side chunk or waypoint id anywhere; positions only (agrees with docs/022 §8.2) [verified by grep].
- Bounds: `World.GetTerrainExtents` is the only bounds API; its one gameplay reader is
  `GameObject.ValidRoamingPathPoint` [verified]. `World.IsPositionOutside` means outdoors.

Consequences for the design:

1. **The leg loop sits in `DoRoute`, the plan decision in the plan funnels.** A far goal at `Route.Plan*` gets the
   first leg planned instead and the route is marked long (side table keyed by the route object, never a field in
   a saved type); `DoRoute` follows a marked route leg by leg and returns one result to the interaction. The
   interaction sees EA's success or EA's failure, nothing else.
2. **Saves mid-trip** (G-502, **decided by Rodney 2026-11-26, closed**): a save during a cross-window trip saves
   the Sim at its current spot, and the route is re-planned at load by EA's own behaviour
   (`RoutingComponent.PostWorldLoad` -> `ForceRouteReplan`). **No leg state goes into `.sims3`** and none into the
   sidecar. What that asks of the leg driver: the script `Route` keeps the caller's original (far) destination;
   only the native path holds the current leg, and the long-route marker lives in a runtime side table that is
   never saved. At load EA re-plans the saved route from the Sim's spot, that plan goes through the plan funnel,
   which sees a far goal and starts legs afresh [inferred, checked in LR-6]. Without Atlas the re-plan meets a far
   goal and fails as EA fails (route fail), which only matters if the dependency gate is bypassed (Atlas requires
   Apex + Modernization). Window-origin restore at load is still the open R-1 half of docs/022.
3. **NPC trips already have EA's off-screen exits**: `GoToVirtualHome`, `DriveAwayInNpcCar` (100 m off-screen),
   carpool and service-car timers. For a non-household NPC with a far destination these are where the hand-off to
   the far-sim machine goes (G-500); EA's own arrival alarms (travel time x speed) are the vanilla precedent for
   computing arrival instead of driving it.
4. **Walk vs drive stays EA's per-plan choice** for in-window legs. For the whole trip the leg driver needs one
   mode, decided once: car when the caller left car planning on and the tile-graph car cost wins, as EA's native
   choice would on one graph [inferred; G-501: read the native walk/car decision and `SetMinimumDistanceForCarTravel`].
5. **`GoHome` with a far home lot is the main caller** (routes the whole way, no fallback). Household: legs.
   Non-household: hand-off.

## 3. Two-level design

### 3.1 Levels

- **Tile graph (64-bit host, off the sim thread).** Nodes = tile entrances (border waypoint groups per side and
  component, docs/022 §8.9.1), edges = per-tile entrance distance tables plus seam links. One query: (tile, point)
  to (tile, point) under a travel mode (walk, car on byte-3 edges, boat) -> entrance list + cost. Separate graphs
  per mode, because EA's cost modes wall different edges (mode 2 car walls every non-byte-3 edge; s3 99 §10.1)
  [verified s3 99]. Built when a tile is cut; a far tile never changes (no build on far lots), so it is static data.
- **Legs (TS3W.exe, sim thread, EA's planner).** Each leg is one ordinary script plan to an open-ground point: the
  next entrance waypoint position that lies at least 3 chunks (96 m) inside the window edge, so the goal is never
  in the seam band where references are stashed (docs/022 §8.8.12 R-3). EA's heuristic is Euclidean and its A* has
  no world-size assumption [verified s3 99 §2.4], so a leg is exactly a vanilla call.

### 3.2 Where to hook

| Option | Site | For | Against | Pick |
|---|---|---|---|---|
| A. script funnel | the `Sims3.SimIFace.Route` plan funnels and `SimRoutingComponent.DoRoute` (all 648 direct callers go through 47 funnels, s3 141) | sees the interaction, the Sim, the route options and the result; can loop legs inside the same task; household test in managed code (`Fixes.HouseholdExempt` pattern) | Mono method swaps on hot methods (s3 has the swap machinery) | **yes: decision and leg loop** |
| B. native plan entry | `Route_PlanCommon 0x7606E0` / `Route_PlanLocked 0x82C6E0` goal points | catches every caller, including native ones | the script still believes the route ends at the far goal; arrival at a seam waypoint reads as "arrived" and the interaction proceeds at the wrong place | **only a guard**: a far goal that reached native code without the script decision is refused with `FailedBecauseNoDestinationSpecified` and counted (`lrUnrouted`), never sent to the band case of §1 |
| C. follow layer | `RouteFollow_A 0x846B70` / route action replans | none needed | too late: the plan already exists | no |

Leg loop (option A), per long request:

1. Destination test: goal point outside the live window, or goal lot not live -> long route. Everything else goes
   to EA untouched (the vanilla path; no planner call, no counter in the hot path beyond one bounds test).
2. Ask the host for the entrance list (async; the Sim waits in the interaction with EA's own idle, like a route
   job; the tile graph answers in microseconds-milliseconds [inferred]).
3. Plan leg k with EA (`PlanToPoint` with the entrance position, the Sim's own route options), follow it with EA's
   `DoRoute`, check the result. A failed leg asks the host for an alternative entrance once, then returns EA's
   failure to the caller exactly as EA reports it (route fail balloon and all). No fake, no teleport.
4. On arrival the window has slid (it follows the selected Sim, docs/022 §8.1) or has not; the next leg is planned
   from the live graph either way. The last leg is the vanilla request with the original goal, once the goal is
   live.

Cars: the leg goal is the road entrance nearest the next tile entrance (road splines are tile data re-keyed with the
tile, docs/022 §8.8.11), planned with the caller's car options (mode 2 / 3); the car stays one EA vehicle across
legs. Taxi, carpool and bus follow §2's split: the ones EA hides off-screen become far-sim state, the ones that
drive in view use the car legs.

### 3.3 Non-household Sims

- Inside the window, destination inside: EA unchanged plus s3's existing unseen-routing rules.
- Inside the window, destination outside: unseen and not household -> no legs. The Sim routes to the nearest exit
  point of the window (EA plan to an open-ground point near the edge, or EA's own off-screen exits of §2) and is
  handed to the far-sim state machine with an arrival time from the tile-graph cost (s3 docs/350 far-object model,
  Atlas far-sim lane). Seen -> legs as for household (no fade in view).
- Outside the window: never routed; state machine only; instantiated when they enter the window.

### 3.4 Household, selected and unknown-scope Sims

- **Inside-window routes are vanilla by construction**: no hook acts (step 1 only tests the goal), and the leg
  planner is EA's planner on EA's graph. Vanilla has no world larger than the window, so the routes that exist in
  vanilla are exactly the in-window ones. `[Experimental] HouseholdToo` changes nothing here.
- **Cross-window routes have no vanilla result.** The rule that applies is "never a teleport, fake, skip or cut":
  each leg is an EA plan followed by EA's follow code, failures are EA's failures.
- **H-2 (decided by Rodney 2026-11-26: accepted): a household Sim whose route leaves the window holds the window
  in place until it arrives; if the selected Sim reaches the edge meanwhile, it falls back to a world switch with
  a loading screen; never faked.** The slide code already
  refuses to drop a household Sim (docs/022 §8.5, P2 refusal). A household Sim walking or driving out of the
  window while the selected Sim stays makes the window unable to follow either way; the selected Sim reaching the
  edge then takes the switch-mode exit (EA's world switch with a loading screen, docs/022 §8.5, counter
  `slideVetoed`). How often it happens is measured, not a blocker (G-499). The trip is not frozen with its region
  and not faked.
- Unknown scope counts as household: a Sim the scope test cannot place gets legs (never the far-sim hand-off).

## 4. Seam stitching: chunk ids and who holds them

### 4.1 How a chunk id is formed

Chunk c = cz * w + cx over 32 m chunks; a waypoint ref is (c << 16 | wp) in planner nodes and map keys, and a
record's neighbour is relative (wp 10 bits, dx + 3, dz + 3; target c + dz * w + dx, no bounds check) [verified s3
99 §1.3, docs/022 V-022-61]. Records hold no absolute chunk, so a tile moves by rewriting the chunk offset table
only (docs/022 §8.9.1). Everything below holds an absolute c or a per-chunk derived value.

### 4.2 Census of holders

| Holder | Where | Lifetime | On enter / leave | Tag |
|---|---|---|---|---|
| R chunk offset table, record area | R `+0x08`, `+0x0C`, size `+0x10` | world | rewrite slots; record room per docs/022 §8.9.1 (a) / (b) | verified s3 99 |
| R colours: per-chunk first index, per-waypoint colour | R `+0x18..+0x24`, `+0x28..+0x34`, built flag `+0x14` | until the next flood `0x66CE10` | one flood after each enter (EA's own) | verified s3 99 |
| **A* closed-list offset table and bitset** | PathContainer (`W+0x18`): `+0x08` byte offset per chunk (`(count + 7) >> 3` bytes per chunk, prefix sum, first at `0x100`), bitset `+0x0C`, size `+0x04` | **built once**: `0x6735C0` -> `0x673500`, only caller `0x6540EE` in `PathPlannerWorld_Init 0x654060` (only caller `0x829FE3`); EA's whole-world rebuild `0x8349C0` (R `0x810720`, G `0x6734A0`) does **not** rebuild it | **re-run `0x6735C0` after every enter / leave, under the routing lock** (H-1) | verified (this pass) |
| **Per-chunk obstacle-ring cache** | `W+0xC0` EASTL hash, filled lazily per chunk from R by `0x6580F0` (callers `0x658754`, `0x6591D4`: closest-waypoint point and segment tests) | until W reset `0x657EA0` (callers `0x6583D0`, `0x82D17E`: routing teardown) | **clear on every enter / leave** (stale rings for a reused slot would make the closest-waypoint step test the old tile's outlines) | verified fill and reset sites; staleness [inferred, T-L3] |
| Lot-edge group hash | `W+0xA0`, key `chunk << 16 \| wp`, written only by `0x656120` (ApplyLotUpdate) and `0x656150` (LoadLotData) | per lot load | re-key the tile's lots' entries (or run EA's two writers for those lots again) | verified s3 94 (I-94-227) |
| Per-plan sets | `W+0xFC` (cleared per plan at `0x65FBD6`), `W+0x100` tried set, `W+0x128` / `+0x160` exit / entry vectors | one plan | none: no plan runs during a re-key (routing lock) | verified s3 94 / 99 |
| Water-link trees | G `+0x30` key `chunk << 16 \| wp`, G `+0x4C` by body | world | P3 `GridKeys` re-key; new tile: insert its shoreline links | verified docs/022 §8.8.12 |
| Blocked-node map | G `+0x360`, cell keys | world | P3 `GridKeys` | verified docs/022 §8.8.12 |
| Water grid cells, pass maps | G `+0x1C`, `+0x7B0`, `+0x7C0` (4 m cells) | world | block move per tile (docs/022 §8.2 row "water and footprint grid") | verified s3 676; move [inferred] |
| Lot portal records | packed ref, 14-bit chunk at `+0x4C`, position `+0x50 / +0x54`; saved to a stream | lot | none if the docs/010 reader hooks rebuild the chunk from the position (they do) and the lot sits at its slot's world position | verified docs/010; [inferred] for re-key |
| World-lot tree | routing world lot | world | in `kUnmapped` today (docs/022 §8.8.12) | open |
| Search nodes, candidates, path record converter | node `+0x08` u16 chunk, candidate `+0x16`, `0x656596` | one plan | none (routing lock) | verified docs/037 HS-2 |
| Finished paths (script `Route` peers) | path nodes hold positions, no chunk | route | none for re-key (positions shift with the window only) | verified docs/022 §8.2 |
| s3 ts3native: `[RouteEarlyOut]` car labels and memo | own union-find over R; memo keyed by a print of R (pointer, size, per-chunk counts, flags) | ours | memo: the print changes, so it self-invalidates [verified s3 142 §9.2]; labels: the live BFS check catches staleness | verified s3 142 |
| s3 `[RouteSnap]` clone / replay, `routehost` | a copy of R, W', P (s3 94, 194) | ours | **must get a DISCARD / SYNC from the re-key**: our re-key writes R outside the EA writers the replay hooks see | inferred (G-497) |

### 4.3 New findings that change docs/022 §8.9

- **H-1, closed-list table** [verified build site and caller chain, consequence inferred]: the A* bit for (c, wp)
  is `table[(c + 1) & 0xFFFF] * 8 + wp` (s3 142 §2.1). The table is a prefix sum of each chunk's count at the time
  of `PathPlannerWorld_Init`. A slot whose new tile has more waypoints than the old content makes the search alias
  bits of the next chunk (false "closed": a path is missed, not vanilla) and, in the last chunks, write past the
  bitset (heap corruption). docs/022 §8.9.1's "compact on leave, count 0" is safe on its own (fewer bits used);
  "re-key on enter" is not. Fix: call `0x6735C0` (thiscall, `ecx = W+0x18`, two stack args as at `0x6540E9`:
  `push ebp; push edi`) after every enter, under the routing lock, or size the table once for the maximum count
  per chunk (the per-search `memset` of the whole bitset at `0x6762FB` then costs 128 B per chunk = 8 MB per search
  at 65,536 chunks: rejected). The same latent issue exists in vanilla after `0x8349C0` if a rebuild changes counts
  (EA's world rebuild re-derives the same counts, so it never shows) [inferred].
- **W+0xC0 per-chunk ring cache**: lazily filled, cleared only at routing teardown. A reused slot must clear it.
- **No new chunk holder in finished routes, the script layer or saves beyond the portal field** (§2, docs/022
  §8.2 census, docs/010). The script side holds positions only.

### 4.4 Re-key order (enter), all under the routing lock `world+0x918` with the s3 route worker drained

1. Records into R (room per §8.9.1 (a) or (b)), offset table entries for the slot.
2. Seam links: restore through the P3 stash; links to non-live tiles stay out.
3. Water grid block, G shoreline and blocked keys for the tile.
4. Lot portal and lot-edge hash entries of the tile's lots (`W+0xA0`).
5. `0x6735C0` (closed-list table), clear `W+0xC0`.
6. Bounds scan (P3), then EA's flood `0x66CE10`.
7. Notify s3 clones (`[RouteSnap]` DISCARD) and the host (tile live, epoch).

Leave is the same in reverse: compact into the tile (docs/022 §8.9.1), stash cross-seam refs, counts to 0, then
steps 5-7.

### 4.5 Where tiles come from: per-region CAW graphs (with docs/047 CW-4)

docs/047 §1.4 (branch `research/caw-8192-path-1126`) found that CAW's routing build packs the same 14-bit portal
chunk field as the game, so CAW must never build routing for an 8192 m world. Regions (2048 m, 4,096 chunks) and
4096 m worlds (16,384 chunks) are exact in CAW. Its CW-4 "block routing join" (option R-a, docs/047 §3.5) and this
doc's tile store need the same thing: one region graph turned into pieces that join at seams. Plan: **one cut
module, two outputs.**

- **Input:** each region's own graph from CAW `RebuildRoutingData` (docs/047 §3.3 table: per-region routing, job
  `mr2-regions` written, not run).
- **Cut** (offline, in `tools/`, beside `world-stitch.ts`): region graph (64 x 64 chunks) -> 16 tiles of 16 x 16
  chunks with the docs/022 §8.9.1 format. Records copy byte for byte: neighbour references are relative (dx, dz in
  -3..3), so a reference inside the tile needs no change [verified s3 99 §1.3]. This answers docs/047 §3.5's open
  question for links *inside* a region: they are relative and survive a chunk re-map. A reference that crosses
  a tile edge inside the region goes into the seam link table; it is real EA data, built by CAW with both sides
  present.
- **Region seams have no links.** A region built alone has no waypoints past its edge, so its graph holds no
  reference across the edge (EA's decode has no bounds check, and stock worlds hold no such reference, s3 99
  §1.3) [verified for Sunset Valley; **verified in the builder code for CAW regions, §4.7.1**]. A pure chunk
  re-map (R-a as written) therefore gives a block graph with **every region seam walled**: a Sim cannot cross.
  That is the ~40 % risk docs/047 put on R-a, made concrete.
- **Seam bands from CAW window builds** (corrected 2026-11-27, §4.7.2): for each region seam, open the square
  4096 m seam window of docs/047 §3.3 (or the 4096 m 2 x 2 block at a corner) in CAW (fits the CAW caps,
  docs/047 §2) with routing rebuilt, and take from it the seam band plus every reference that crosses the seam.
  These replace the band in both regions' tiles. EA's builder then made every seam edge with its own rules;
  nothing is synthesised by our tool. **Not a 4096 x 2048 pair:** EA's encoder takes a chunk's z from c div h,
  so a non-square world gets wrong position bytes and references [verified, §4.7.2]. **Not a fixed 3-chunk
  band:** the builder has a global pass (one Delaunay triangulation of the whole world), so the band width is
  chosen per seam by the ring rule of §4.7.2 (`tools/seam-band.ts`, branch `feature/lr-fc-invalidate-1127`).
- **Output A, block (<= 8192 m, docs/047 CW-4):** re-key every tile into the 256 x 256 graph at
  (rx x 64 + cx, rz x 64 + cz) and restore all seam links: the same re-key as the in-game enter (§4.4 steps 1-2),
  run offline, so the block join and the live enter share one code path and one selftest. Portal fields keep the
  low 14 bits; the game's `[World8192] Routing` hooks rebuild the chunk from the portal position (docs/010).
- **Output B, unbounded:** the tiles go to the host store as they are; the entrance and distance tables
  (§3.1) are computed from the same tiles at cut time.
- **Not from the tool:** colours (EA's flood after load or enter), the A* closed-list table (H-1), G and the water
  grid (built by the game at load [verified s3 100] or moved per tile, §4.2). Option R-c of docs/047 (the game
  rebuilding the graph) exists as code: `0x8349C0` calls the builder `0x810720` and the water build `0x6734A0`
  [verified, this pass] from three sites (`0x835A27`, `0xC6BE53`, `0xC6CD02`); what source data it builds from in a
  shipped world is unread (s3 99 §1.9), so R-c stays a fallback.
- **Ids:** region graphs at 4,096 chunks and tiles at 256 chunks sit far below the 14-bit portal field and the
  16-bit chunk id; the wrap only matters in a joined block at 8192 m, where the docs/010 reader hooks handle it.

### 4.6 LR-1 results (static, 2026-11-26, capstone on Steam 1.67)

Scope as asked: the H-1 call contract, the `W+0xC0` clear, the world-lot tree keys, the native walk / car choice.
Record room (a) vs (b) is not part of this pass and stays in LR-1's remainder.

**1. H-1: closed-list re-init contract** [verified]
- Call: `0x6735C0` is `add ecx, 4; jmp 0x673500`, `ret 8`. Thiscall with `ecx = W + 0x18` (the PathContainer),
  two stack arguments pushed as at `0x6540E9`: `push G; push R` (`PathPlannerWorld_Init 0x654060` loads R from its
  third argument into `edi` and G from its fourth into `ebp`, stores them at `W+0x10` / `W+0x14`, then pushes
  `ebp`, `edi`). So the live call is `0x6735C0(ecx = W+0x18; R = [W+0x10], G = [W+0x14])`.
- Body `0x673500`: frees the old offset table (container `+0x08`) and bitset (`+0x0C`) through `0x4E3F70`,
  allocates a new table of (w x h + 1) dwords (tag `0xFEF6A4`, `0x4E3F90`), fills the prefix sums from R's offset
  table and per-chunk u16 counts, allocates the bitset (size kept at `+0x04`), stores R at `+0x00` (container
  `+4`, matching s3 I-94-224), zero-fills the bitset (`0xF7E8B8`). G is not read here.
- So the re-init is self-contained and re-entrant: old buffers freed, new ones sized from the live R. It must run
  where no search can hold the old pointers: under `world+0x918` with the s3 route worker drained (the A* takes
  `+0x08` / `+0x0C` at its entry, s3 142 §2.1). Cost: one pass over w x h chunk entries (65,536 at 8192 m) plus
  one zero-fill of the bitset (0x100 bytes plus about one byte per 8 waypoints, rounded up per chunk; tens of KB): microseconds to well
  under 1 ms [inferred from the loop shape; timed in T-L2].
- Our clones: s3 `[RouteSnap]` W' runs this init on its own container (s3 68 row "P4 private world planner"), so a
  clone remade after the DISCARD of G-497 is right by construction.

**2. `W+0xC0` clear** [verified idiom, inferred safety]
- The hash at `W+0xC0` (named "ObjectFootprints" by its allocator tag, s3 91 row 11; filled per chunk from R's type
  `0x0E` outline rings by `0x6580F0`, s3 I-99-26) has buckets `+0xC4`, count `+0xC8`, size `+0xCC`, rehash policy
  `+0xD0..+0xD8`.
- EA's W reset `0x657EA0` clears it by **swap with empty**: it moves the bucket pointer, count and size into a
  stack temporary, writes the shared empty array `0x114C900`, count 1, size 0 into W, re-sets the policy words
  (`0x657F43..0x657FDB`), and later destroys the temporary (`0x657650` on the stack copy at `0x658095`). The same
  reset also re-inits the container (`0x6741D0`) and releases the FindClosest object (`0x654110`), so the full
  reset is too broad for a tile enter.
- Our clear: the same swap-with-empty on `W+0xC0` only, then `0x657650` on the swapped-out copy, under the routing
  lock. The cache refills lazily on the next closest-waypoint test (EA's own behaviour after a world load).
- New, small: the FindClosest object `W+0xE0` ("FindClosestParams" list, s3 91) keeps cached search areas between
  plans; whether they hold waypoint references that outlive a re-key is unread (G-506). (Read 2026-11-27: they
  do, §4.7.3.)

**3. World-lot tree keys** [verified docs/022 §8.7.8 item 1; closes G-498]
- The routing world-lot quadtree (`LotQuadTree_SetBounds 0x6646F0`) stores **no coordinate and no chunk id**:
  nodes hold children by quadrant and leaves hold footprint entries with cell masks relative to the leaf; the cell
  comes from the walk path. Tile enter and leave change content, not place, so they go through EA's own footprint
  insert and remove as the tile's open-ground objects load and unload; nothing to re-key. Only a window slide
  moves it (docs/022 P on depth-d subtrees). Remove `kUnmapped` for this holder in the tile design.

**4. Native walk / car choice** [compares verified; meaning of the field inferred; partly closes G-501]
- Script `Route.SetMinimumDistanceForCarTravel` -> internal call `RouteManager_SetMinimumDistanceForCarTravel`
  `0x74B500` -> `0x82A590` writes the float to `world+0x968` and `W+0x8C` (the s3 116 `tune` finding).
- `EnablePlanningAsCar` turns travel mode 1 into 3 (pedestrian + car, s3 11 Q2): the A* searches walking and road
  edges together and chooses by cost. The minimum distance is read only in the street-run post pass `0x659BC0`
  (one caller `0x66196B`): at `0x65A44D` and `0x65A6A0` a run whose length field (`+0x1C` of a 32-byte run record)
  is below `W+0x8C` is not kept as a car run [compares verified; that `+0x1C` is the run length inferred].
- For legs: walk or car is EA's choice per leg, per road run, from the same options; a leg whose road run is under
  30 m walks it. The leg driver therefore picks the trip mode once (caller's options: car planning off = walk the
  whole way, as the 50 % community-lot walkers do; on = car legs with road entrances, §3.2) and passes the
  caller's options unchanged to every leg. Car legs end at road entrances, so a car leg never ends in a short
  road stub that EA would walk [inferred, T-L6].

### 4.7 Builder, seams and the FindClosest cache (static, 2026-11-27, capstone on Steam 1.67 and the CAW copy)

Scope: G-504, G-505, G-506. Capstone (the s3 CAW `pe.py` helper plus scratch scripts, not committed) on
`game-copy/bin/TS3W.exe` and `game-copy/caw/Sims3Common.dll`; no game or CAW run. Pass names below come from EA's
allocator tags; what each middle pass builds is [inferred] from those tags.

**Build pipeline** [verified call order]: `RoutingWorld_BuildWorldRoutingData 0x8349C0` builds a source graph S
(`WorldRoutingData`, on its stack; chunk vector `+0x2C` of 0x50-byte chunks, 32-byte waypoints, 8-byte edges, s3 99
§1.9) through `0x814380` (bounds from `WM+0xB4..+0xC0`, w = ceil(size / 32)), `0x8120A0` (streets), `0x812340`
(trails, "Routing/TempTrailVector"), `0x8135C0` -> `0x8125D0` (lot and footprint polygons, "Routing/poly"),
`0x8135F0` (open-ground waypoints, triangulation, edges), then encodes S into R with `0x810720` and builds G.

#### 4.7.1 G-504: no reference leaves a region built alone [verified, both binaries]

- **Encoder `0x810720`** (CAW twin `0x106006E0`, instruction for instruction): per source edge with its valid byte
  set, `dx = (t mod w) - (c mod w)`, `dz = (t div h) - (c div h)`, packed as `(dx + 3) << 10 & 0x1C00`,
  `(dz + 3) << 13 & 0xE000`, `wp & 0x3FF`. No range check and no clamp; position bytes are `(x - corner) * 8`
  truncated to a byte, also unclamped. It only encodes what S holds.
- **S holds only edges between its own waypoints**: the triangulation runs over the world's own sites (§4.7.2) and
  every edge goes through `0x811EC0`, which tests the segment (`0x80FF30`) and splits it at the midpoint with a new
  type-`0x11` waypoint until each piece is shorter than 64 m. So |dx|, |dz| <= 2 and the 3-bit fields never wrap.
  Road and trail edges join waypoints of the same pass [inferred; those passes were not read in full].
- **The only world-edge rule is placement**: open-ground samples within 1.6 m of the world bounds are skipped
  (`0x813A90..0x813AC8`: x or z below 1.6, or above `WM+0xBC` / `+0xC0` minus 1.6). Split points lie between two
  in-world waypoints, so they stay inside. The builder never clamps a reference because it never needs to.
- **One cross-edge influence, not a link**: the level-of-interest pre-pass (`0x813660..0x813730`) raises the
  interest of chunks c - 1, c + 1, c - w, c + w around every chunk that already holds waypoints, with an index range
  check only, so the first and last chunk of each row also mark the far end of the neighbouring row. It changes the
  waypoint density of the edge column only, inside any seam band [verified code; effect inferred].
- Verdict: a region graph built alone holds no reference past its bounds; R-a walls every seam (I-046-6 is now
  V-046-9). The LR-9 decode count stays as a cheap confirmation, not a gate. **G-504 closed.**

#### 4.7.2 G-505: EA's builder has one global pass; seam bands need a ring rule, not a fixed width

- **Placement is local** [verified code; tuning field meanings inferred]: per chunk, `0x8135F0` walks a staggered
  lattice: columns every 1.6 m from corner + 0.8, rows every 1.6 m from corner + 0.8 or + 0.05, alternating per
  column (20 columns per chunk, so the phase runs on across chunks). A sample becomes a type-`0x10` waypoint when it
  is valid (routable `0xC6BAB0`, no lot `0xC68990`, above water `0xC61670` vs `0xC6A250`, no road `0xC60E70`,
  outside the chunk's footprint polygons `0x7CD7E0` gathered by `0x813450` with a 1.6 m margin, no waypoint near it
  `0x80FA20`) and either the chunk's interest is high and the sample is on every fifth lattice point (8 m), or it
  hugs something (a footprint within 1 m, or one of the four 1 m probes invalid, `0x80FCB0`). Open land away from
  roads and lots gets no inner waypoints. Inputs: the chunk plus 1.6 m and its 4 neighbours' interest: <= 1 chunk.
  When the caller passes a chunk set and an old R exists, chunks outside the set copy their old `0x10` / `0x13`
  waypoints instead (`0x813770..0x81396A`) [verified branch; which callers pass a set is unread].
- **Edges come from one global triangulation** [verified code; that it is Delaunay is inferred from the tags
  "Routing/Triangulation", "Routing/siteList" and the edge-callback shape; the triangulation's own code under
  `0x8394F0` / `0x8395D0` was not read]: every
  waypoint of types `0x10`, 2, `0x15`, 3, 7, 9, `0xD` of the whole world is added as a site (`0x8394F0`, id
  `chunk << 16 | wp`), jittered by x + 1.1e-4 c + 1.7e-4 wp, z + 7e-5 c + 2.3e-4 wp (constants `0x1020E04..0x1020E10`,
  c = absolute chunk index, wp = waypoint index); `0x8395D0` runs it and calls `0x812FD0` per edge. The callback
  skips road pairs (7-7, 3 / 9 with 3 / 9; the road passes join those), sends lot-edge pairs and `0xE` pairs to
  their own tests (`0x80FE10`, `0x80FEA0`), and joins the rest through `0x811EC0`; an edge longer than 32 m with a
  type-`0x10` end first gets type-`0x10` points at 1/n and (n-1)/n, n = 1 + floor(len / 32) (`0x8101B0`).
- **Searched and not found**: whole-graph smoothing, hierarchy levels, global portal numbering (portals are lot data
  built at run time), chunk-count-dependent ids in R (absolute ids live only in S; R gets relative references).
  Colours are the game's flood at load. The triangulation is the one global pass.
- **What the global pass means** [inferred from the verified code]: an edge depends on every site inside the
  circumcircles of its two triangles. In the 8 m lattice or along obstacles that radius is a few metres (under one
  chunk); in open land with no inner waypoints a triangle spans the whole empty area, so no constant bounds it. Exact
  ties (co-circular sites, for example rectangles of road or lot-edge waypoints) are broken by the jitter, which
  depends on c: between a 64-chunk region and a 128-chunk window the relative jitter of two sites in neighbouring
  chunk rows changes (their c differ by w), and float rounding at larger coordinates is of the same order (2.4e-4 m
  at 2048-4096 m). The open-ground lattice itself is never co-circular (parallelograms with a 0.75 m shear), so it is
  robust. Split points take their index in callback order, so one different edge shifts the indices of later
  points in that chunk. **Dependency radius**: placement <= 1 chunk; edges: under 1 chunk in built-up or lattice
  land, unbounded in empty open land, plus tie flips anywhere. **A fixed 3-chunk band is not safe in general**; how
  often it fails is LR-9's compare.
- **Non-square trap** [verified, CAW twin identical]: the encoder takes a chunk's z from `c div h` (`0x810823`) and
  dz from `t div h - c div h` (`0x81094E..0x810964`; the s3 99 §1.2 quirk). With w = 2h every z offset and every dz
  is wrong, so **a 4096 x 2048 pair build is corrupt**. Windows must be square: the docs/047 §3.3 seam window,
  4096 x 4096 m, w = h = 128.
- **Fix (built): the ring rule**, `tools/seam-band.ts` on branch `feature/lr-fc-invalidate-1127` (commit `40e5bd1`).
  Cut at band width k: chunks closer than k to the seam from the window build, the rest from the region's own build.
  Accept k only when every chunk within 2 chunks (both axes) of the other side of the cut is equal record for record
  in both builds (count, order, flags, position bytes, relative references, edge bytes). Then every reference that
  crosses the cut lands on the same waypoint it had in its own build, and both sides are EA-made; differences deeper
  inside either side do not matter (each build is self-consistent). The smallest k from 3 to 16 (one 512 m tile)
  wins; none means a wider or re-centred window, never synthesis. Corners: the window covering the corner, both
  sides listed (band = union of the strips). Square graphs only. Self-check 13 checks; a mutation to reach 1 fails it.
  `choose <region>.world <window>.world --offset ox,oz --sides E[,N]` prints k and the ring mismatches per k.
- **Windows needed** [inferred]: a window centred on a region covers its 4 seams and 4 corners with 1024 m on the
  far side, enough for k <= 16; in checkerboard order, half the regions' windows cover every seam of a block
  (8 CAW window jobs for a 4 x 4 block of 2048 m regions; a 2 x 2 block at 4096 m is one exact build with no seam).
- **CAW twins** [verified, address-normalised instruction diff 0 lines]: encoder `0x106006E0`, waypoint and
  triangulation pass `0x106034E0`, edge callback `0x10602EC0`, join `0x10601DB0`, split count `0x10600120`; the jitter
  constants sit at `0x10AE52A4`. What holds for the game's builder holds for CAW's.

#### 4.7.3 G-506: the FindClosest cache holds absolute chunk ids and record pointers [verified]; invalidation built

- **Object** `F = W+0xE0` (init `0x652C50` from `0x654101`, `lea ecx, [esi + 0xE0]`): an EASTL list of nodes
  {next, prev, block}; the init appends 10 blocks ("Routing/FindClosestParams"). EA's reset `0x654110` (only from
  the W reset `0x657EA0`, routing teardown) frees blocks and candidate buffers and zeroes F's `+0x0C`, `+0x10`,
  `+0x14`, `+0x18` (P, W, world manager, R); after it the lookup returns 0 for every query until `0x652C50` runs
  again.
- **Lookup** `0x652D80` (only caller `0x65976B` in `0x6595B0`): a block matches on mode (flags & 7), the chunk index
  of the query point (`+0x28`, c = cz w + cx from the world origin, with a sub-chunk band 0 / 1 / 2 per axis at 10
  and 21 m, `+0x14` / `+0x1C`, and an offset table `0xFED1F8`), radii `+0x18` / `+0x20` at least the request and
  an extra argument `+0x24`. A hit moves the block to the front, overwrites its flags with the caller's (no `0x400`)
  and reuses its candidates as they are. A miss re-keys the least recently used block and sets `0x400`; then
  `0x6595B0` runs the gather `0x654790`, which empties the vector (`0x65479F`) and clears `0x400` (`0x654A57`).
- **Candidates** (32 bytes, `0x654B6B..0x654C9E`): `+0x0C` / `+0x10` world x, z (from the record's chunk corner, or
  the lot portal's `+0x50` / `+0x54` for lot-edge types via `0x650030`), `+0x14` waypoint, `+0x16` absolute chunk,
  `+0x18` a raw pointer to the R record, `+0x1C` type. **So yes:** after a tile enter into a reused slot, a window
  slide or any move of R's chunk table, a hit hands back another place's waypoints, or a pointer into a moved
  record area [holders verified; consequence inferred, T-L3].
- **Who uses the live cache** [verified call chain; threads inferred]: plans (`0x65E0D0`, under `world+0x918`) and
  the script check `World_ArePointsConnectedByLand 0x787240` -> `0x65DF90` -> `0x65BB90`, which takes the lock only
  inside the lot gather (s3 docs/670, row `0x62FB74`). So the invalidation must run where the sim thread is parked
  (the rebase gate parks it, as LR-3's enter must), not merely under the lock.
- **Minimal invalidation (built)**, branch `feature/lr-fc-invalidate-1127` (commit `cddec77`), switch
  `[Rebase] FindClosestReset=0` (default off): under `world+0x918`, walk F's list (cap 64 nodes) and give each block
  chunk key `0x7FFFFFFF` (no query computes it) and an empty candidate vector. Buffers stay; no EA call, no free. The
  next query misses, re-keys the LRU block and gathers fresh. EA's own reset `0x654110` is not reused: it disables the
  cache until `0x652C50` runs again with W, P and R (the s3 `[RouteSnap]` W' contract), a larger change for the same
  effect. Called after every Rt rotate and after the rollback's table copy; LR-3's tile enter and a one-way slide
  reuse it. In P1's dev round trip the sim thread is parked, so there it only proves the call. 5 new shape sites (52
  sites, 53 checks), self-check PASS 201 checks (was 195) in 32-bit `rundll32`, one log line for the first 4 marks
  and a count line per run, rebase version 3.
- **New, G-519** [verified by reading `RouteApply` and a grep of P1 and P3]: the rebase Rt pass rotates R's chunk
  table without re-running the closed-list init (H-1: per-index counts change under a rotation) or clearing
  `W+0xC0`. Harmless in the dev round trip (sim parked, tables restored before anything plans); a one-way slide
  and LR-3 need both, beside the FindClosest mark.

### 4.8 Build: LR-9, LR-2, LR-4, LR-5 (2026-11-27, branch `feature/long-route-build-1127`, no game run)

Built on Atlas main 0.3.15 plus this doc's research branch. Every part is off by default and checked offline only.

**LR-9, cut module** (`tools/lr-cut.ts`, self-check 31 checks; a mutation of the seam-link test fails it):
`cut <manifest.json> --out <dir>` reads each region's own graph and the square seam windows (`.world` or a raw RTData
file). A window bands every side of every region that it reaches past along the whole side with `--kmax` to spare
(`seam-band.ts` `chooseBand` per window and region). Each band chunk comes from the window that holds it farthest from
its own edge. Then **every reference** is gated: it must land inside the block, on an existing waypoint, on the chunk
its own build had there (exact, and stricter than the ring rule). A failed reference fails the run and only
`lr-cut.json` is written. Seams with no crossing reference are reported as walled. The block is cut into LRT1 tiles and
re-entered into an empty graph (the one code path of both outputs, compared byte for byte), then `tiles.lrts` (LRS1
store) and `block.rtdata` (in the inputs' RTData version) are written. `fixture <out.lrts>` writes a 2048 m walk grid
for the C++ checks. Format: header comment of `tools/lr-cut.ts` (docs/022 §8.9.1 without the layout hash). Connectivity,
entrances and distance tables are not stored: the host derives them from the records on every insert, so there is one
implementation. Version-1 inputs get the surface byte by rtdata-decode's rule (G-536).
Finding [inferred from the auto rule, G-532]: with one ring check per (window, region), a window that covers only part
of a region's neighbouring side makes that job fail at the region's corners. 4096 m windows aligned on region corners
(2 x 2 regions, one exact build with no seam inside) are the layout the rule handles cleanly. The first real LR-9 run
shows whether the checkerboard count of §4.7.2 holds.

**LR-4, host tile store and graph** (`native/atlas-oop/longroute.inl`, protocol 6):

| Op | Request -> answer |
|---|---|
| 28 `LrPut` | `AoLrPutIn` (tile, epoch, total, offset) + bytes -> `AoLrAck`; the tile goes in on its last piece, answered with its FNV-1a |
| 29 `LrLoad` | path of an `.lrts` under the page root -> nothing; read and built on the plugin's own thread, poll `LrStatus`; results of an older Load or of a world quit are dropped (generation) |
| 30 `LrStatus` | -> `AoLrStatus` (state, tiles, entrances per mode, load ms, refused, queries, worst query us, MB) |
| 31 `LrRoute` | `AoLrRouteIn` (mode walk / car, start and goal in world metres) -> `AoLrRouteOut` + `AoLrHop[]` (entrances in order) |
| 32 `LrDrop` | one tile, or arg 1: all |
| 33 `LrGet` | tile + offset -> `AoLrGetOut` + bytes (LR-3's enter reads a tile back) |

Every tile is checked byte by byte before it replaces an older copy: magic, sizes, hash, every chunk and record inside
its area, every in-tile reference on an existing waypoint. Graph per mode: walk = every edge byte but 0 into a waypoint
that is not blocked, at 10 x m; car = byte 3 only, at 1 x m (EA's modes 1 and 2 base factors; G-535). Entrances per
(side, component, 128 m segment), with the member nearest the mean standing for the group; one Dijkstra per entrance.
A seam edge is the real path entrance -> reference -> target entrance, so a route's cost is never below the true
shortest path on this metric. Route: Dijkstra in the start and goal tiles, then A* over entrances, at most 2,000,000
expansions. It runs synchronously on the host worker (300-370 us for 9 tiles in the self-check; measure on a full world
before LR-6 relies on it). World quit (`Forget` all) drops every tile.

**LR-2, pack and send** (`native/atlas/longroute.cpp`, `[LongRoute] Pack=0`, needs `[PagedLots] Oop=1`):
`AtlasLrLeave(cx0, cz0, tx, tz, epoch)` packs the 16 x 16 chunks of one slot from the live R (`[0x11D9128] + 0x54`;
`0x8292D0` -> `0x836200` is `mov eax, [0x11D9128]` [verified]). It first checks every chunk block and record against
R's area, copies them byte for byte, lists the references that leave the tile, sends the tile in pieces of the 256 KB
channel, and returns 1 only when the host's hash equals ours (docs/025 verify-before-drop). Caller: LR-3's leave, under
the routing lock with the sim thread parked. Nothing calls it before LR-3.

**LR-5, native guard** (`[LongRoute] Guard=0`): the call of `Route_PlanLocked 0x82C6E0` at `0x760DE1` inside
`Route_PlanCommon 0x7606E0` (`e8 fa b8 0c 00` [verified, Steam 1.67]) goes through `Guard`. ts3native detours
`0x82C6E0` at its entry, so the call site is free and that detour still runs. Arguments as in s3 docs/15 §2: 1 = route +
0xE0 (path list), 2 = starts, 3 = goals (64-byte points, x at +0, z at +8). When **every** goal of a plan lies outside
R's box (origin `WM+0xB4` / `+0xB8`, w x h chunks) or in a slot marked not live (`AtlasLrSlotLive`; 16 x 16 slots, the
16-bit chunk id limit), the plan is not searched. `Guard` returns 0 with the list empty, so `Route_PlanCommon` takes
EA's own early-out (mType 2 Failed, no blocker). Each refusal counts `lrUnrouted`; the first 5 are logged with the
follower id. **Deviation from §3.2:** EA's early-out is `Failed`, not `FailedBecauseNoDestinationSpecified`; both reach
the script as a failed plan (§2.1). **Household rule (F5, §4.9):** only a follower the script half named an NPC
(`AtlasLrNpcSet`) is refused; household, selected and unknown-scope Sims get EA's plan unchanged (`lrFarPassed`).
The script half fills that set (`LongRoute.cs`, G-654, §4.9). In-window plans pass with one bounds test per goal (no
slot test while every slot is live). Mixed plans pass to EA and count `lrMixed` (G-533). World quit marks every slot live again.

Checks: `native/atlas/test-longroute/build.cmd` runs x86 with the host .inl behind a fake channel and a fake EA-layout R
of 64 x 64 chunks (a wall with one gap, roads on every fourth row): PASS 68 checks (pack, hash, pieces, damaged and
out-of-order puts, read back, 9-tile routes equal to a full Dijkstra, car walls, drop, store load incl. the lr-cut
fixture, guard pass / refuse / mixed / NaN / world quit). A mutation of the slot test fails 6 checks. The x64
`native/atlas-oop/test` unit check loads the fixture through the real export (op 29), routes, Puts in 4 KB pieces and
checks the world quit: PASS 110. `atlas.asi` and `atlas-oop.dll` build clean (`/W4 /WX`).

**For the merge:** protocol 6, plugin version 5 and ops 28-33 assume the far description store keeps protocol 5,
plugin version 4 and ops 19-27 (`feature/far-desc-host-1127`). `atlas_oop.h` and `plugin.cpp` overlap with it (the
version lines, one comment line in the enum, one include and one dispatch line). `oop.cpp` `AtlasOopWorldQuit` gains one
call. The start line gains `lr=1` between `heights=` and `built`, so queue regexes that read `heights=1 built` need
`heights=1 lr=1 built` when repinned. `tools/seam-band.ts` now runs its CLI only when started directly (`lr-cut.ts`
imports it).

**Design check of the waiting packages** (no code; they wait for game proof of the rebase P3 seams):
- LR-3 (enter): reads the tile with op 33, re-keys the records into the slot (record room (a) or (b) is still open, LR-1
  remainder), restores seam links through the P3 stash, runs the 0.3.15 `RouteRedo` (closed-list init, `W+0xC0`) and
  the FindClosest reset, then calls `AtlasLrSlotLive(sx, sz, true)`. Leave = `AtlasLrLeave`, P3 compaction, then
  `AtlasLrSlotLive(.., false)`. Offline tiles carry rule surface bytes (G-536). Slot -> world tile needs the window
  origin in tiles (docs/022 R-1). Fits what is built.
- LR-6 (walk legs): asks op 31 from the script through a new internal call (not built). Hops are tile-border entrances
  in world metres, converted to the window frame by the window origin. A leg goal must sit 3 chunks inside the window,
  so LR-6 picks the last hop that does, else plans to the window-side entrance and waits for the slide. Legs are
  in-window plans, so the guard passes them; `lrUnrouted` > 0 in T-L5 means a far goal escaped the driver. The H-2 hold
  uses the slide's existing P2 refusal. Fits.
- LR-7 (car legs): the car graph (byte 3) is EA's mode-2 graph, so car entrances are road entrances. A car trip whose
  start or goal tile has no road waypoint answers `kLrNoWaypoint` and falls back to walking (decided in LR-7). Fits.
- LR-8 (far-Sim arrival): route cost / factor = metres along the corridor (walk 10, car 1); arrival = metres / EA's
  speed. The cost is an upper estimate of EA's own cost on one graph (G-535). Fits.

Queues: none written. Nothing here can be measured before LR-3 marks a slot not live. With every slot live, the guard
only meets goals that EA's own bounds test already rejects, and T-L1 needs a window smaller than the world.

### 4.9 Review fixes (2026-11-27, F5 F20)

- **F5, household rule [verified].** With `Guard=1` the guard refused every follower with only far goals, household
  and selected Sims included, while LR-6 (their leg driver) is not built: a selected Sim got `Failed` where vanilla
  gives the snapped route. Fix: the follower ObjectGuid is `Route_PlanLocked`'s arguments 9-10; the call site pushes
  `[esi+0x44]` then `[esi+0x40]` at `0x760D9F` / `0x760DA2` with `esi` = the route (`lea edi, [esi+0xE0]` is argument
  1 at `0x760DCA`) [verified bytes, capstone on Steam 1.67]; route+0x40 is the follower id (s3 docs/15, compare in
  `0x752620` verified, meaning inferred). The guard refuses only ids in `AtlasLrNpcSet`'s set (sorted, replaced as a
  whole, SRW lock; cleared at world quit); every other follower passes to EA unchanged (`lrFarPassed`). G-654.
- **F20, tiles in host memory [verified, partly].** No game-side read-back existed, so `AoLrGetOut.epoch` was never
  checked: `AtlasLrEnterRead(sx, sz)` (LR-3's enter) now reads a held tile back in pieces and checks every reply's
  epoch, size and hash against what was sent (per-slot record set by `AtlasLrLeave`), then the bytes against the hash.
  A mismatch, a missing tile or a host loss (oop.cpp latches it for the process; there is no host restart reconnect, so
  nothing to re-send to) drops the record (`lrTileLost`). Not done as asked: `g_notLive` is not cleared and nothing is
  re-sent. A compacted slot's R is gone from the game, so it must stay not live (the guard keeps its goals far), and the
  game keeps no copy to re-send. The lasting fix is host write-behind to disk (as the far description store). G-655.

- **G-654, the NPC set from the managed side (built, Guard=1 only).** `mods/atlas/src/LongRoute.cs` `LongRouteTask`
  (started at world load finished when `LongRouteNative.GuardOn()` says 1, halted at world quit) walks every
  instantiated `Sim` and adds the ObjectGuid of each one that `Rebase.HouseholdScope` (now `internal`, the shared rule:
  household, selected, destroyed, no description, no household or no active household count as household) rejects.
  It pushes through `LongRouteNative.NpcSet(ulong[], n)` (internal-call group 13; the native side checks the array's
  `max_length` and memory) on every tick whose signature (active household id and size, selected Sim) changed, and at
  least every 500 ms of real time. The native side treats a set older than 2 s as none, so a paused, stopped or faulted
  script half leaves every follower passing. Household joins are exact on EA's evented paths (round 3): the task
  listens to `Household.HouseholdSimsChanged` (`kSimAdded`) on the active household and to `kEventSimSelected` and
  `kHouseholdSelected` (re-binding the household listener). Each handler names the joined Sims (the selected Sim, the new
  active household's actors) through `LongRouteNative.HhJoin(ulong)` and pushes at once, synchronously inside EA's call
  [verified in the decompile: `Household.Add` fires `kSimAdded` after `OnHouseholdChanged`; `PlumbBob` sends both
  selection events inside `SelectActor`]. Native side: a 64-entry household delta; a follower in it passes for 2 s
  whatever the set says (`lrHhPassed`), so a push built before `Household.ActiveHousehold` (= `Sim.ActiveActor.Household`)
  settles cannot refuse it; pushes keep the delta, world quit clears it. Not evented: `AddSilent` / `AddTemporary` into
  the active household, only `GameStates` travel fix-up (during load, before the task starts) and
  `GameplayMovingModel` (the moving dialog) [inferred: no Sim routes then]; the per-tick signature (household size)
  catches them. Every other silent add targets an NPC, tourist, alien, mermaid, pet-pool or new household, which are
  NPC scope anyway. No native household read exists. LR-6 itself (legs) is still not built; the guard now refuses NPCs' all-far plans when
  `Guard=1`.
- **G-655, tiles on disk (built).** The host writes every tile it stores to `<page root>lr\host-<game pid>\<tx8><tz8>.lrt`
  (`.tmp` then a rename, no flush) before the Put ack says stored (reason 4 when the write fails: the slot stays live).
  World quit (Forget all) and Drop delete the files; Hello sweeps `host-<n>\` folders whose game process is gone. After
  a host loss `AtlasLrEnterRead` reads the file and checks tile, epoch, size and hash (`lrFileReads`); a missing or
  different file drops the record (`lrTileLost`). The game also deletes the folder's files at world quit when the host
  is lost. Not built: promotion to `save\`. Long-route tiles are session state: at load the window starts whole and far
  routing comes from the offline LRS1 store (LR-9), so nothing would read a saved tile, and the native side has no save
  key (far-desc gets it from the script half). It is registered in G-655 with that reason.

Checks (household delta, round 3): `test-longroute/build.cmd` PASS 102 (adds: a joined NPC passes while the set still
names it, the other NPC is still refused, a re-push keeps the delta, an expired entry lets the set decide, the ring
wraps, world quit clears the delta); `atlas.asi` and `build-mod.ts` build.

Checks (after G-654 / G-655): `test-longroute/build.cmd` PASS 95 (adds: stored = on disk, read after a host loss from the
file, a changed file and a missing file refused, Drop all deletes, no folder refuses the Put, stale folder swept,
`NpcSet` length and pointer checks, a stale set passes every follower, an empty push clears); x64 `atlas-oop` unit PASS
112 (a Put leaves the file under `lr\host-1234\`, world quit deletes it); `atlas.asi` `/W4 /WX` and `build-mod.ts` build.

Checks (F5 / F20): `native/atlas/test-longroute/build.cmd` PASS 81 checks (13 new: unknown and unnamed followers pass, a named NPC
is refused, world quit clears the set and the records; read-back whole, never sent, short buffer, another epoch, host
lost, no pack after a loss, tile dropped by the host). `atlas.asi` builds clean (`/W4 /WX`).

## 5. Hard stops

| Candidate | Result | Tag |
|---|---|---|
| 16-bit chunk id in planner nodes, map keys, path converter (`0x6565A1`) | caps one live graph at 8192 m; the window is at most that; **not a stop for tiles** | verified docs/037 |
| Planner needs the whole route in one graph | no: point-to-point A*, Euclidean heuristic, no world-size term; legs are vanilla calls | verified s3 99 |
| Closed-list table stale after re-key (H-1) | would corrupt memory; fixed by re-running EA's own init | verified site, consequence inferred |
| Household Sims leaving the window (H-2) | no EA path to route them out of the window; rule: pin the window, never fake | design rule |
| Script interactions that need the whole trip in one plan (e.g. a route cost used for scoring) | none: the script never limits distance or reads a route cost for scoring; it reacts to one plan result (§2) | verified by grep |
| Saved routes re-planned at load (§2.3) | not a stop: the saved route is the current in-window leg | verified |
| A* cost limits | none: no node, time or cost cap (s3 11 Q1); legs are short anyway | verified s3 11 |

## 6. Packages and estimates

Wall-clock for Claude with agents; game jobs listed separately (one job at a time on Atlas generated test worlds;
no realistic big-world judgments yet).

| Package | Work | Hours | Game jobs |
|---|---|---|---|
| LR-0 | census of R on Sunset Valley and an Atlas test world (waypoints per chunk, refs, seam links per 512 m tile); freeze the tile format; read the band width of `0x654790` per try | 2-3 | 1 (census dump) |
| LR-1 | static: record room (a) vs (b) (left); `0x6735C0` call contract, `W+0xC0` clear, world-lot tree keys, walk / car choice (**done 2026-11-26, §4.6**) | 3-5 (about 1 h left) | 0 |
| LR-2 | compact-on-leave into a tile, host protocol (put, verify-before-drop) (**pack and send built 2026-11-27, §4.8**; the compaction is P3's) | 4-6 | 0 (offline) |
| LR-3 | re-key-on-enter incl. §4.4 steps 3-7, `[RouteSnap]` discard | 5-8 | 1 (T-L2) |
| LR-4 | host tile graph: entrances, per-tile distance tables, per-mode graphs, query (**built 2026-11-27, §4.8**) | 4-6 | 0 (offline vs full A*) |
| LR-5 | native guard (option B): far goal refused + counter (**built 2026-11-27, §4.8**) | 1-2 | 0 |
| LR-6 | script leg driver for walking (decision, leg loop, failure pass-through, household test) | 7-11 | 2 (T-L4, T-L5) |
| LR-7 | car and service-vehicle legs, off-screen exits handed to far-sim | 7-11 | 2 (T-L6) |
| LR-8 | far-Sim arrival times from the tile graph into the far-sim state machine | 3-5 | 1 |
| LR-9 | (**built 2026-11-27, §4.8**) cut module (region graph -> tiles, seam links), seam bands from square CAW window builds cut by the ring rule (`tools/seam-band.ts`, built 2026-11-27), block output shared with docs/047 CW-4 (CW-4's join becomes this module's output A) | 3-5 | 0 (+1 CAW job per window: 8 for a 4 x 4 block, checkerboard, §4.7.2) |
| **total** | | **41-65** (was 32-51) | **7** (+2 reruns; +1 CAW job per seam window, 8 for a 4 x 4 block) |

Order: LR-0 and LR-1 first (static, no build), then LR-9 (it feeds LR-2/3/4 and docs/047 CW-4), then LR-2/3 with
LR-4 in parallel, then LR-5/6, then LR-7/8. CW-4 should not build its own join: one module, so the offline block
join and the live tile enter are proven by the same selftest.
LR-3 depends on the rebase P3 code (seam stash) running in game first.

## 7. Tests

- T-L1 (static + 1 job): goal 150 m past the window edge -> plan result and the last segment's end; confirms or
  refutes the band case of §1 (I-046-2).
- T-L2: enter a tile with more waypoints per chunk than the slot's last content; without `0x6735C0` a canary on the
  bitset end trips, with it no trip (H-1).
- T-L3: closest-waypoint queries next to a reused slot before and after the `W+0xC0` clear.
- T-L4: in-window household routes, leg driver on vs off: same waypoints and times (vanilla equality).
- T-L5: walk across 3 tiles with the window following; T-L6 car across 3 tiles; both end at the goal with no
  `lrUnrouted`.
- Offline: tile cut and re-insert byte-equal; 100 random enter / leave cycles with the bounds scan clean; tile
  graph on synthetic grids against a full A* (path found whenever one exists, cost within the measured bound).

## 8. Claims

| id | claim | where | tag |
|---|---|---|---|
| V-046-1 | the closest-waypoint gather `0x654790` skips samples below 0 or at / past the world size `WM+0xBC` (`0x654830`, `0x654844`); sample offsets are the 32 m table at `0xFED2A8` (-32 .. 160) minus 32 m per try, up to 3 tries (`+0x24 < 3` at `0x6547D5`) | capstone | verified |
| V-046-2 | an open-ground goal with no closest waypoint makes `0x65E0D0` return 5 without running the A* | decompile `0x65FA1E` | verified |
| V-046-3 | the A* closed-list init `0x6735C0` has one caller, `0x6540EE` in `PathPlannerWorld_Init 0x654060`, whose only caller is `0x829FE3`; the whole-world rebuild `0x8349C0` calls `0x810720` and `0x6734A0` but not it | E8 scan + capstone | verified |
| V-046-4 | `0x673500` sizes the closed bitset from R's w x h + 1 chunks and each chunk's u16 count, `(count + 7) >> 3` bytes per chunk, first offset `0x100` | capstone `0x673527..0x673595` | verified |
| V-046-5 | the per-chunk cache filler `0x6580F0` is called from `0x658754` and `0x6591D4`; the W reset `0x657EA0` from `0x6583D0` and `0x82D17E` | E8 scan | verified |
| I-046-1 | a goal 100-200 m outside the window snaps to an edge waypoint (band width per try not fully read) | §1 | inferred, LR-0 / T-L1 |
| I-046-2 | the planner then appends a straight goal leg into unloaded land | §1 | inferred, T-L1 |
| I-046-3 | a re-keyed slot with a larger count aliases closed bits and can write past the bitset | §4.3 | inferred, T-L2 |
| I-046-4 | stale `W+0xC0` rings change closest-waypoint answers in a reused slot | §4.3 | inferred, T-L3 |
| I-046-5 | `[RouteSnap]` replay does not see our R writes and keeps a stale clone | §4.2 | inferred, LR-3 |
| I-046-6 | a region graph built alone in CAW holds no reference across its edge, so a chunk re-map join walls every region seam | §4.5 | **verified 2026-11-27 (V-046-9)** |
| V-046-6 | `0x6735C0` = `add ecx,4; jmp 0x673500`, `ret 8`; called as `ecx = W+0x18`, args R and G (pushed G, R at `0x6540E9`); `0x673500` frees and re-allocates the table and bitset from the live R and zero-fills the bitset | capstone | verified |
| V-046-7 | the W reset clears `W+0xC0` by swap with the empty array `0x114C900` (count 1) and destroys the old copy through `0x657650` | capstone `0x657F43..0x657FDB`, `0x658095` | verified |
| V-046-8 | `MinimumDistanceForCarTravel` is written by `0x82A590` to `world+0x968` and `W+0x8C` and read in the street-run pass `0x659BC0` at `0x65A44D` and `0x65A6A0` (only `+0x8C` float reads in `0x620000..0x680000` besides `0x641360` on another object) | capstone scan | verified |
| I-046-8 | `+0x1C` of the street-run record is the run length; runs under the minimum are walked | §4.6 | inferred, T-L6 |
| I-046-7 | CAW's builder is local: a pair build's waypoints and edges away from the seam band equal the single-region build | §4.5 | **refuted as a general rule 2026-11-27**: one global triangulation (V-046-11); replaced by the ring rule (§4.7.2) |
| V-046-9 | the encoder `0x810720` packs `dx = t mod w - c mod w`, `dz = t div h - c div h` into 3-bit fields with no range check or clamp; every source edge joins two of the world's own waypoints and is split below 64 m (`0x811EC0`); open-ground samples skip 1.6 m at the world bounds (`0x813A90..0x813AC8`): a region built alone holds no reference past its bounds | capstone, TS3W and CAW | verified |
| V-046-10 | open-ground waypoints: staggered 1.6 m lattice per chunk, kept when on the 8 m sub-lattice of a high-interest chunk or next to an obstacle (1 m probes, footprints within 1 m); interest from the chunk's 4 neighbours with an x wrap at row ends | `0x8135F0`, `0x80FCB0` | verified (tuning field meanings inferred) |
| V-046-11 | all waypoints of types `0x10`, 2, `0x15`, 3, 7, 9, `0xD` of the world go into one triangulation with site jitter x + 1.1e-4 c + 1.7e-4 wp, z + 7e-5 c + 2.3e-4 wp; edges come from its callback `0x812FD0` | `0x813F63..0x81409C` | verified (Delaunay inferred) |
| V-046-12 | the encoder derives z from `c div h` and dz from `t div h`: non-square builds are wrong | `0x810823`, `0x81094E..0x810964` | verified |
| V-046-13 | CAW's encoder, waypoint pass, edge callback, join and split count are instruction twins of the game's (`0x106006E0`, `0x106034E0`, `0x10602EC0`, `0x10601DB0`, `0x10600120`) | normalised diff | verified |
| V-046-14 | FindClosest `W+0xE0`: 10 blocks keyed by mode, absolute chunk `+0x28`, sub-chunk bands, radii; a hit reuses 32-byte candidates holding world x, z, waypoint, absolute chunk and a raw R record pointer; only the teardown resets it | `0x652D80`, `0x6595B0`, `0x654790`, `0x654110` | verified |
| I-046-9 | a seam band's dependency radius is the circumradius of the local triangles: under one chunk in built-up land, unbounded in empty open land, plus tie flips anywhere between a region and a window build | §4.7.2 | inferred, LR-9 compare |
| I-046-10 | a stale FindClosest hit after a chunk-table move returns another place's waypoints | §4.7.3 | inferred, T-L3 |

## 9. Gaps (registered in docs/030)

G-493 band width of the closest-waypoint gather per try (LR-0); G-494 straight goal leg past the window edge
(T-L1); G-495 closed-list table re-init contract and cost (LR-1, T-L2); G-496 `W+0xC0` clear without a full W
reset (LR-1); G-497 `[RouteSnap]` / routehost discard on re-key (LR-3); G-498 world-lot tree keys (LR-1, was
`kUnmapped`); G-499 how often a household Sim's cross-window route pins the window (H-2, measurement only, not a blocker);
G-504 (**closed 2026-11-27**, §4.7.1) region seams walled by a re-map-only join; G-505 seam bands from CAW window
builds: the builder is not local, band width by the ring rule (**rule built**, LR-9 runs it on real windows, §4.7.2);
G-506 FindClosest cached areas across a re-key (**read and invalidation built**, T-L3 left, §4.7.3); G-519 rebase Rt
pass without the closed-list re-init and the `W+0xC0` clear (needed for a one-way slide and LR-3, §4.7.3); G-500 NPC hand-off at EA's off-screen exits (LR-7); G-501 native walk / car choice (LR-1); G-502 (closed by decision) save during a
cross-window trip (LR-6); G-503 bike and horse choice (LR-7); G-532..G-536 from the build (§4.8: band jobs at region corners, mixed plans past
the guard, store file cap, coarse cost factors, rule surface bytes in offline tiles).
