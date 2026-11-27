# 049. Multi-window: one live window per household location, sized by memory (2026-11-27)

Design study only: no game run, no CAW run, no build. Rodney's goal: **each place where household Sims are gets its
own live window; window size and render distance follow available memory; the more locations the household is
split across, the smaller each window; at most 5 split locations.** Two follow-ups from Rodney folded in: window
sizes as **tiers** (none / 512 / 1024 / 2048+ m) justified from EA's own numbers (§2), and each window built as a
**circle of 64 m squares** inside a square slot (§4).

Read: docs/022 (§8.1-8.9 window, slide, P1-P3, R-7, R-8 on `feature/rebase-terrain-slide-1127`), docs/046 (branch
`feature/long-route-build-1127`), docs/044, docs/037 (branch `research/hard-stops-engine-1126`), docs/039, docs/041
(branch `design/far-terrain-standins-1126`), docs/045 (branch `feature/far-desc-host-1127`), docs/036, docs/021,
docs/023, docs/028, docs/029, docs/019 §T, and sims3-modernization ("s3") docs/28, 143, 324, 355. Static checks of
this pass: the script decompile of the local game copy (`RabbitHole`, `InRabbitHolePosture`, `Autonomy`; methods
named and paraphrased, nothing quoted), `GraphicsRules.sgr` of the Steam 1.67 copy, and a lot-distance census of
three EA world files with `tools/world-stitch.ts loadWorld` (scratch script, not committed). EA 1.69 not checked.

Tags: **[verified]** = read in this pass; **[verified NNN]** = verified in that doc, not re-read; **[measured]** =
computed in this pass from game files; **[inferred]** = reasoned from verified facts, with the check that settles
it; **[community]** = player or modder report. Claims V-049-n / I-049-n (§12); gaps G-560..G-578 (§13, docs/030). MW-0 static pass 2026-11-27: §2.2, §3.2, §3.4, §3.5, §6.1, §10-13.

## 0. Verdict

- **Feasible as a design, on top of the single sliding window; not buildable before three dependencies land.**
  Every window is a *masked* slide of docs/022 §8: the same permute-and-shift passes, applied to one slot's rectangle
  instead of the whole world. The coordinate tricks that make the single window exact carry over unchanged if
  **every slot lives inside the top binade quadrant Q = [4096, 8192) x [4096, 8192)** of the 8192 m EA world: then
  any move between or inside slots, in any direction, by whole 256 m cells, is exact in f32 (§3.1). That one rule
  makes splits, merges and re-homing exact for household Sims, at the price of a fixed 4096 x 4096 m budget of slot
  area (16 x 16 terrain cells), which is what caps the number and size of windows, together with memory.
- **Dependencies (all already on the roadmap, none new):** (1) the R-9 strip builder, since one-way slides are
  refused today (docs/022 §8.8.14 hard stop); (2) a thin 8192 m game load that passes (G-002; docs/014 crash
  `0xC2C1B5`) plus its floor measured; (3) the long-route leg driver (docs/046 LR-3/6/7).
- **The three new hard-stop candidates are cleared statically (MW-0, 2026-11-27, §10):** (3) render isolation:
  every scene draw goes through two cull loops, so one rectangle test there (plus the same test in the sim-side
  on-screen helper) hides other slots exactly, with no sim state touched (§3.4); (4) cross-slot leakage is real
  but fixable: 9 world-wide list funnels take one `InSameSlot` predicate in six hook groups, with no household
  exemption needed (§3.5); quotas and "exists in the world" tests need per-slot tables (G-578); (5) the world-lot
  routing trees permute at any depth, so 256 m steps work (§6.1).
- **Tiers** (§2), each from EA numbers: **none** (Sim inside a rabbit hole: faded, parked at the rabbit hole
  object's position, dynamic footprint off; a lot-sized pocket, not a window); **512 m** (household Sims staying
  on one lot: lot <= 64 m plus EA's visitor spawn reach of 30-200 m); **1024 m** (short trips: home -> nearest
  community lot p90 238-617 m in three EA worlds); **2048 m+** (the camera window: far-Sim live radius 300-450 m
  plus 175 m ring plus the 350 m zoom, and the all-trips p90 690-900 m). 512 m is enough **only** for on-lot
  stays, and its edge costs a household Sim a grow-before-plan wait when a trip starts (§2.4). **Decided
  (Rodney):** 512 only under memory pressure, 1024 normally; the wait is accepted then.
- **Circle of 64 m squares: yes, for content only** (§4). It keeps 79-81% of a square's content (18.8-22.2% saved
  at 512-4096 m), has 29-30% fewer edge squares, and nothing in EA assumes square or contiguous lot sets (lot
  hash, lot scoring, autonomy and far-Sim reach are all per lot or radial). Terrain stays on 256 m cells and
  routing on 512 m tiles, the slot stays square. The hitch per step does not shrink (the atom is one lot, sliced
  by loader A), but small squares cut the per-step burst and the overshoot, and let loading follow a Sim's route
  corridor first.
- **Split over the cap** (§6.5; the 9th location since the cap of 8, G-584), **decided (Rodney 2026-11-27):** merge the two nearest locations when the merged window
  fits in 2048 m, else a world switch with EA's loading screen for the selected Sim's group (docs/022 switch
  mode). Refusing the trip with EA's route-fail is out: it fakes a failure for a household Sim.
- **Memory** (§9): at the docs/039 content budget middle (~690 MB) five windows fit as 2048 + 4 x 1024 only at the
  low-to-middle end of the rates; at the high end the controller drops secondaries to 512. At the floor's high
  end (budget ~260 MB) one or two windows fit. The floor is the deciding number and it is unmeasured.
- **Sim-only tier (Rodney 2026-11-27, §2.5):** only the camera window gets full detail; every other location keeps
  only what the simulation reads (kept lots, objects, footprints, routing, Sims, script state) at about 3-10 MB at
  rest (+5-12 MB on a trip) instead of 36-89 MB. Eight locations (one full) fit the middle budget at 193-510 MB.
  **Decided (Rodney 2026-11-27): the cap is 8** (one camera window, the rest sim-only as memory allows); a 9th
  takes merge-else-world-switch. Bound by slot area during trips, the live-set and go-live budget, and the Mono
  heap high-water. Shared random stream accepted (vanilla odds, G-580); EA story progression in household slots,
  far model elsewhere (G-579). A camera jump to a sim-only location waits about 0.5-2 s under a fade
  (up to ~10 s near dense lots).
- **Confidence: medium** for the whole (was medium-low); medium for the slot geometry and tiers, medium-high for
  render isolation (scene, effects, fog, rays) and the tree step (verified sites, game check pending), medium for
  leakage (picks and quotas census verified; one random stream for all slots makes household results vanilla in
  distribution, not draw for draw, G-580). HS-MW-1 (the 8192 floor) and HS-MW-2 (R-9) remain the deciding stops.
  **Packages** (§11): MW-1..MW-11, **64-98 h** plus 16-19 game jobs, after the dependencies; MW-10 alone 22-26 h
  and 5-6 jobs; MW-11 (sim-only tier) 6-10 h and 2-3 jobs, confidence medium-low on its memory numbers (render
  residue unmeasured, G-581).

## 1. Facts this design rests on

| # | Fact | Source | Tag |
|---|---|---|---|
| 1 | Live window in the top binade [4096, 8192): any shift by a whole multiple of the ulp grid that stays inside the binade is exact; a shift up across a binade boundary rounds by up to half an ulp (0.24 mm from [2048, 4096)) | docs/022 §8.1 | verified (f32 format) |
| 2 | Terrain tables move exactly on 256 m steps; round trips bit-identical; one-way refused until a strip builder exists (EA's dense slot grid, no empty cell) | docs/022 §8.8.14, V-022-71, I-022-53 | verified 022 |
| 3 | One live routing graph caps at 8192 m (u16 chunk ids); tiles of 512 m (16 x 16 chunks) in the out-of-process store, ~185 KB each | docs/037 HS-2, docs/022 §8.9.1 | verified 037 / inferred size |
| 4 | Waypoint references are relative steps of 3 bits (dx + 3, dz + 3): at most 3-4 chunks (96-128 m) away | docs/022 P3 R-3 | verified 022 |
| 5 | A goal with no waypoint in the closest-waypoint band (~100-200 m) fails with code 5; inside the band it snaps | docs/046 §0, §1 | verified 046 / band inferred |
| 6 | H-2: a household Sim's cross-window route holds the window; the selected Sim at the edge = world switch with loading screen; never faked. G-502: mid-trip save saves the Sim at its spot, EA re-plans at load | docs/046 §0 (Rodney 2026-11-26) | decision |
| 7 | Memory: growth line +700 MB (largest free block 800 MB after 10 min); floor that no paging removes +24-92 MB at 4096 m, **+233-607 MB at 8192 m** (never measured); content budget 777-1,121 MB (4096) / 262-1,112 MB (8192) | docs/039 §2.2 | inferred 039 |
| 8 | Boehm heap grows in 32 MB steps and is never returned; EA main-heap cores and the lot pool are never freed before exit | docs/039 §2.2 | verified s3 via 039 |
| 9 | Far clip `ClipPlaneDistances` Low `.., 200, 3000`, Medium `.., 1500, 3000`, High `.., 3000, 3000`; fog `FogDistances` Low `0, 10, 200, 3000`, Medium `0, 10, 1500, 3000`, High `10000, 10, 100000, 3000`; zoomed out past 200 m every setting draws to 3000 m with fog 10-3000 m; `AllowImpostorUnload` true only on Low | `GraphicsRules.sgr` option `DrawDistance`; docs/021 §7-8 | verified |
| 10 | Sim LOD distances per setting up to `25, 50, 100, 1000` m (`RenderSimLODDistances`); large trees `.., 3000, 3300` | `GraphicsRules.sgr` | verified |
| 11 | Camera: target clamped to world bounds inset 50 m (`0x978CA7`); zoom stops 2.5 / 7 / 30 / 350 m (700 m Isla Paradiso, 950 m Edit Town) | docs/021 §8 | verified 021 |
| 12 | Lot scoring `0xC6C290` / `0xC62D80` scores every lot by camera distance and keeps `Max Active Lots` inside `Lot LOD dist.` | s3 docs/28, docs/021 §1 | verified s3 |
| 13 | On-screen test for agents: frustum of 3x the model bounds, off beyond 100x that radius; s3 unseen reach `max(80, 2 |camY - targetY|)` | s3 docs/143 §1 | verified s3 |
| 14 | Far-Sim model: near when within `R_live` + 175 m ring; working far radius 300 m (Sunset Valley) to 450 m (Bridgeport, Isla Paradiso); a Sim never snaps in inside the frustum | s3 docs/355, 324 | verified s3 |
| 15 | Largest lot: 64 x 64 m (27 lots of the census at 64 on the long side; lot record size check 1..64) | `game-copy/census/*-lots.csv` names, `parseLot`, docs/002 | measured / verified |
| 16 | Visitors spawn off-screen within 30 m then 200 m of the lot entry; leaving NPC cars drive ~100 m off-screen; NPC cars start at about travel time x speed | docs/046 §2.2 | verified 046 |
| 17 | Local autonomy reads the current lot's commodity map plus inventory; meta autonomy picks from the Sim's known lots and the player's neighbours (world-wide lists); local reach constant 15 m, closest-lot threshold 20 m | `Autonomy` decompile | verified |
| 18 | Rabbit hole entry: the Sim is added to the use list, fades out (object kept), is moved to the rabbit hole's hide position (default: the rabbit hole object's own position), gets `InRabbitHolePosture`, and its dynamic routing footprint is disabled; the posture resets opacity on reset | `RabbitHole` enter path, `InRabbitHolePosture` | verified |
| 19 | Page-in: an ordinary lot 20-80 ms sim thread, a dense lot 95-455 ms; sliced by loader A to pieces of a few objects except one script stream read (4-20 ms ordinary, 20-150 dense); 1.3-5.3 ordinary lots per second at 2-4 ms per frame | docs/023 §0 | inferred 023 |
| 20 | Content rates: D3 0.75-1.7 MB per 128 m cell (46-103 MB/km²), D2 0.44-1.0 (28-61 MB/km²); D1 2.5-4.3 MB per 512 m square (9.5-16.4 MB/km²); one imposter 0.33-0.41 MB mean; EA never unloads an imposter | docs/019 §T, docs/021 §0 | inferred / measured 021 |
| 21 | Stand-ins: 11-14 MB for a full set (8 near + 16 far), 31-39 MB high detail | docs/041 §0 | inferred 041 |

**Lot distances in EA worlds** [measured, this pass; straight line between lot centres; community vs residential
split by lot-name pattern, so a heuristic]:

| World (2048 m) | Lots | Lot span | Home -> any community lot p50 / p90 / max | Home -> nearest community lot p50 / p90 / max |
|---|---|---|---|---|
| Sunset Valley | 92 | 1175 x 1043 m | 310 / 690 / 1358 m | 106 / 332 / 684 m |
| Bridgeport | 82 | 1270 x 945 m | 408 / 882 / 1292 m | 78 / 238 / 289 m |
| Isla Paradiso | 109 | 1773 x 1833 m | 485 / 900 / 1633 m | 164 / 617 / 1030 m |

Routes are longer than straight lines (roads, water); no route-length census exists (s3 docs/246 §175 proposes one).
Lot density 34-75 lots per km² of lot span.

## 2. Locations and tiers

### 2.1 What a location is

- A **household Sim**: every member of the active household, pets, babies and toddlers included; a Sim whose scope
  the test cannot place counts as household (`Fixes.HouseholdExempt` / `HhExempt` predicates; `HouseholdToo`
  changes nothing here, §8).
- A **location** = a cluster of household Sims, by single linkage with a distance threshold equal to the tier
  radius they need (§2.3). Two household Sims 300 m apart in a 1024 m tier are one location; 1,500 m apart are two.
- **Pockets** are not locations and do not count toward the 5: (a) a household Sim inside a rabbit hole (§2.2);
  (b) the home lot when no household Sim is there (Rodney: the home lot stays resident, never paged, household lots
  never skipped; surroundings shrink to the lot plus a margin, not rendered, fogged). A pocket needs EA
  coordinates, so it takes slot area (one to four 256 m cells), but no window content.

### 2.2 Rabbit holes: how EA holds the Sim [verified, decompile]

On entry the Sim is faded out with the object kept, placed at the rabbit hole's hide position (the rabbit hole
object's position unless a subclass overrides it), given the in-rabbit-hole posture, and its dynamic footprint is
switched off; the entry events fire and ambient sound starts only for a selectable Sim. So the Sim **stays a live
object at a real position on the rabbit hole lot**, its interaction (work, school, class) keeps running on the sim
thread with its motives and alarms, it is not in the routing obstacle set, and it does not route while inside.

**Exit (MW-0, managed side verified, G-566 narrowed):** `ExitRabbitHoleAndRouteAway` -> `AnimateExitRabbitHole`
picks a free or random exit slot (`GetExitSlot`), sets the Sim's position and facing to that door slot, fades it in,
leaves the use list, pops the posture, turns the dynamic footprint back on, then `RouteOutside` with the route
forced on the lot. So the exit needs only the rabbit hole's lot and its tile, as the pocket has. While inside,
managed code changes only opacity and the dynamic footprint, no physics call; whether the faded Sim keeps a physics
shape needs the native fade and physics component read (still open, small).

Consequence: "zero size" is right for content (no surroundings, no NPCs, no render), but the Sim's position and
its lot must exist in EA space. **Pocket = the rabbit hole's lot (lots are atoms, <= 64 m) plus the routing tile(s)
under it plus the terrain cells under them**, about 1-5 MB (§9). The exit (`ExitRabbitHole`) places the Sim at
the door and routes; the first leg plans on the pocket's tile at once (no wait), and the location grows to the 512
m or 1024 m tier while the Sim walks (§2.4). Known end times (career and school schedule, class length) start the
grow ahead of the exit.

### 2.3 Tiers and why each size

| Tier | When | Live content (circle diameter) | Why this size | Tag |
|---|---|---|---|---|
| none (pocket) | every household Sim of the location in a rabbit hole; or the empty home | the lot + its 512 m tile(s), no render | fact 18; lot <= 64 m (fact 15) | verified |
| **512 m** | household Sims stay on one lot (a visit, an event, at home) | radius 256 m around the lot centre | lot half-diagonal 45 m + EA's visitor spawn reach 200 m (fact 16) = 245 m < 256 m; one 512 m routing tile when the centre snaps to the tile grid; 2 x 2 terrain cells | verified inputs, inferred fit |
| **1024 m** | short trips | radius 512 m | covers home -> nearest community lot p90 in Sunset Valley (332 m) and Bridgeport (238 m), not Isla Paradiso (617 m); the off-screen car exit (~100 m) and spawn reach stay inside | measured / inferred |
| **2048 m+** | the selected Sim's location; everyone together | radius 1024 m, up to the whole Q (4096 m) when there is one location | camera window: far-Sim far radius 300-450 m + 175 m ring + up to 350 m zoom offset = 825-975 m < 1024 m (facts 11, 14); also all-trips p90 690-900 m from the centre | verified inputs, inferred sum |

Hysteresis per Rodney: a tier steps down only after the location has stayed inside the smaller tier for a dwell
(proposed 2 sim-hours for 1024 -> 512, 30 sim-minutes for 2048 -> 1024 when the camera left), and steps up at once.
Content edges have their own hysteresis of one 64 m square (§4.4); window centres move by 256 m cells with a margin
of at least one cell before a slide (§3.3).

### 2.4 The edge of the 512 tier: a household cost

A household Sim in a 512 m location that starts a trip to a goal outside the live circle needs the 1024 m tier
first. Planning a route through content that is not paged in is not vanilla (lots not paged have no routing data
and no footprints; a lot is out of reach until fully loaded, docs/023 §3.3). So the plan funnel (docs/046 option A)
**grows first, then plans**: a wait of the grow time, roughly the page-in of the added ring (1024 minus 512 circle,
~0.62 km², 21-46 lots at 34-75 per km²: 4-35 s at 1.3-5.3 lots per second) [inferred, fact 19]. That is a timing
change for a controlled Sim. Mitigations: grow when an interaction with a far target is queued (before the route
starts); keep secondaries at 1024 whenever memory allows and use 512 only under pressure; the counter
`mwGrowWaitMs` with a household share.

**Decided (Rodney 2026-11-27, G-568 closed):** the 512 m tier is used **only under memory pressure**; secondaries
run at 1024 m normally. In the pressure case the trip-start grow wait is accepted.

### 2.5 Sim-only tier for every non-camera location (Rodney 2026-11-27)

**Rule:** only the window the camera is on gets full detail; every other household location drops to a
low-detail **sim-only** tier. It keeps everything the simulation reads and drops render-only data. The 512 / 1024 /
2048 tiers of §2.3 then apply to the camera window only (and to a location the controller is upgrading).

**What a sim-only location keeps** [design; household rule below]:

| Kept | Reach | Why |
|---|---|---|
| Lots the household Sims are on, lots within EA's local autonomy reach of them (15 / 20 m, fact 17), and the lots of a planned trip's route corridor (128 m wide, in leg order, §4.3) | lot atoms | everything those Sims and the NPCs on those lots touch |
| Objects of those lots with their script state, footprints, slots, per-lot routing data, portals | same | sim reads them |
| Household Sims (always live) and NPC Sims on the kept lots (live) | same | vanilla interactions |
| Routing tiles, world-lot footprints and road network within 350 m of the household lots | 1-4 tiles of 512 m | EA's visitor and service spawn search reaches 346 m on footpaths (§3.5); arriving NPCs must route on EA's graph |
| Terrain heights and terrain collision cells under the kept tiles | cells | routing's vertical ray and placement read them (s3 docs/33) |

**What it drops:** scene models of its objects and Sims, terrain render meshes, imposters and stand-ins, effect
render models, and the outer content ring (no D2/D3 content beyond the kept lots). NPCs beyond the kept lots are far
machines (s3 docs/355), so `R_live` in a sim-only slot is the kept-lot set plus one 64 m square, not the 300-450 m of
the camera window; an NPC going live there does so out of every frustum.

**How the drop works with EA's own mechanics** [verified s3 48 unless tagged]: EA already takes the objects of an
inactive lot out of the scene (`Lot::SetActive 0xAC20E0` -> `Lot_AddLotObjectsToScene 0xAC1130` / remove `0xAB4C00`,
per object `Lot_UpdateObjectSceneNode 0xABFAC0`); the lot scoring I-patch (G-570) keeps every lot of a non-camera slot
inactive, which is exactly the vanilla state of a lot far from the camera. What EA does not drop by itself: Sims'
scene models (Sims draw to 1000 m), world-lot objects, terrain cell render meshes, effects. For those: skip the
object scene setup (`0x949EA0`, model create message `0xF33E398B`) for objects of a sim-only slot and replay it on
upgrade; take terrain cell meshes of the slot out through the cell loader (`0xC2DC70`) [inferred]; the imposter veto
`0xAD9F80`. The G-561 cull hook makes anything left over invisible anyway, so a missed drop costs memory, never
correctness. How much in-process memory a dropped scene model really frees on the bridge baseline (textures and
vertex buffers already live in the 64-bit process, docs/039 §2.1) is unmeasured (G-581).

**Household rule: what EA's simulation reads from render-side data** (each must stay or answer as vanilla):

| Sim-side reader | Render-side input | Handling | Tag |
|---|---|---|---|
| Physics body build `0x94E120` | the model's bounds | keep the model resource's bounds (header) for every kept object; drop meshes and textures only | verified reader (docs/041); bounds source per object inferred, G-582 |
| Agent on-screen byte (`0x954240`: 3 x model bounds radius vs camera frustum) and `IC_World_IsObjectOnScreen` | model bounds, camera | answers off screen through the slot test (§3.4); off screen is the vanilla state of any Sim the camera does not see | verified (s3 docs/143, §3.4) |
| Animation: clip playback, clip events (`TrackManager_OnEventSwitch 0x583AB0`), rig root | rig and clips | keep rig and clips; only the drawn pose (`0x9420E0`, main thread) goes, and EA already skips it for actors that fail its visibility test (`0x93F920` / `0x93EAF0`) | verified (s3 docs/22, 35) |
| Routing, placement, slots | footprints, slots, terrain collision | kept (object data, not render) | verified (s3 docs/33, 89) |
| Lot active state (camera lot scoring) | render-side activation | inactive is vanilla for an off-camera lot; sim readers of the scoring active flag not read | inferred, G-582 |
| Visual effects | `Swarm_*` ICs by object id; `HasEffectStarted`, registered callbacks | keep every effect object (script holds it); keep the Swarm instance of effects with a callback or a started check, or prove that they answer without a render model | inferred, G-583 |
| Audio, imposters, fog, stand-ins | - | not read by the sim | verified (§3.2, §3.4) |

With the kept list, a sim-only location is the vanilla "far from the camera" state applied to a whole location, so
household and selected Sims get vanilla results inside it (with the distribution caveat of G-580).

**Memory per sim-only location** [inferred from fact 20 rates; D3 46-103 MB/km² taken as an upper bound because it
includes render residue]: at rest, kept lots about 0.04 km² (the home lot plus its 64 m neighbours) 2-4 MB, routing
tiles 0.2-0.8 MB, household Sims 0.3-0.6 MB each, live NPCs on the kept lots 0-5 MB: **3-10 MB**. During a trip the
corridor adds about 0.1 km² for a p90 trip (700-900 m x 128 m): **+5-12 MB**, transient. A 1024 m secondary was
36-89 MB, a 512 m one 12-29 MB (§9).

**How many locations fit** (Rodney's example: a household split over 8 lots, one at full detail):

| Locations | Content MB (camera 2048 + sim-only) | Budget B (8192: 262 / ~690 / 1,112) | Slot cells (camera 81 + 9-16 each, trips stretch) |
|---|---|---|---|
| 5 | 172-440 + 4 x 3-10 = 184-480 | fits the middle; at 262 only at low rates | 117-145 |
| 8 | 172-440 + 7 x 3-10 = 193-510; three on trips +15-36 | fits the middle; at 262 the camera window drops to 1536 | 144-193 |
| 12 | 172-440 + 11 x 3-10 = 205-550 | middle yes; 262 no | 180-257 (at the 256-cell limit) |

**Can the cap of 5 rise? Yes. Decided (Rodney 2026-11-27, G-584 closed): the cap is 8 household locations**, one
full-detail camera window and the rest sim-only as memory allows; a 9th location takes the merge-else-world-switch
rule of §6.5. What binds, in order:
1. **Slot area** when several sim-only slots stretch for trips at once: a 900 m trip stretches a slot to about 4 x 6
   cells; 8 locations with three trips use about 170-200 of 256 cells; 12 do not fit with trips [inferred].
2. **Sim-thread cost of the live sets and far-Sim churn:** each location runs EA's full simulation for its household
   and the NPCs on its kept lots, and has its own near / far boundary; go-live ops (s3 `GoLiveOpsPerFrame`) are one
   shared budget. The total live set of 8 small locations stays below a vanilla town's, so ms/s stays in vanilla's
   range; churn grows with the number of boundaries [inferred, counters `mwGoLiveWaitMs` per slot].
3. **Mono (Boehm) heap high-water:** grows in 32 MB steps and is never returned (fact 8); page-in / out churn of
   corridors raises it over a session [inferred; G-572 stress run covers it].
4. **Camera-jump wait** (below) gets longer for locations with dense surroundings.
5. Not binding: the routing chunk cap (u16 chunk ids cover the whole 8192 m world, 65,536 chunks; Q uses 16,384)
   [verified 037 HS-2 via fact 3]. The split policy of §6.5 now applies at the 9th location.

**Camera jump to a sim-only location (upgrade in stages, docs/050).** Stage 1, under a short fade: lots of the slot
made reachable for the lot scoring, Sims' and world-lot objects' scene setup replayed, terrain meshes of the inner
cells, and the content within about 300 m of the camera target paged in in hurry mode (0.28 km², 10-21 lots;
ordinary lots 20-80 ms each on the sim thread, dense 95-455 ms, fact 19): **about 0.5-2 s typical, up to ~10 s
around dense lots** [inferred]. Stage 2, behind fog with no wait: the rest of the 2048 m tier, stand-ins and imposters
at the loader A budget, 0.5-3 min. The jump is a click, so docs/050's movement prediction does not cover it;
mitigations: keep the last camera location at full detail for the dwell of §2.3 (jump back = 0 s), and pre-upgrade
one likely next location (a Sim with a pending notification or a queued far interaction) when the budget allows.
Texture and model uploads on the bridge side are Apex's and not in these numbers.

**Package MW-11** (sim-only tier): scene setup skip and replay per slot, Sim and world-lot object handling, terrain
mesh drop, `R_live` per sim-only slot, effect keep rule, upgrade stages on the docs/050 queue, counters
(`mwSimOnlyMB`, `mwJumpWaitMs`, `mwGoLiveWaitMs`): **6-10 h, 2-3 game jobs** (memory per sim-only slot; camera
jump wait; an 8-location household on a generated world).

## 3. Slot layout

### 3.1 One quadrant, one cell grid

- EA world 8192 m (docs/008 / 026 patches). All slots in **Q = [4096, 8192)^2**, the same quadrant docs/022 §8.1
  uses for the single window. Inside Q every position has the same ulp (0.49 mm), so moving content from any slot
  to any other, or inside a slot, by a whole number of 256 m cells is exact both ways (fact 1). Slots outside Q
  (lower binades) were considered: they add five 2048 m blocks, but a move up into Q rounds, which would forbid
  re-homing a location into the big slot except at load. Rejected.
- Q is a **16 x 16 grid of 256 m terrain cells**. A slot is a rectangle of cells, allocated by a small 2D packer
  (skyline, first fit by area) and re-packed by exact moves behind fog when fragmentation blocks a grow.
- The rest of the 8192 m world ([0, 4096) on either axis) holds filler: dense terrain cells (EA needs every slot of
  its cell grid, fact 2) with flat low-detail meshes, no lots, no waypoints (empty chunks). Its cost is the floor.
- **Slot size for a tier** = routing bounding box + guard. With the window centre snapped to the Atlas 512 m tile
  grid, a 512 tier is 1 tile, 1024 is 2 x 2, 2048 is 4 x 4; unsnapped, 2048 touches up to 5 x 5 (§4.1 table). With
  a 256 m guard (§3.2) per side: 512 tier = 3 x 3 cells (768 m), 1024 = 5 x 5 (1280 m), 1536 = 7 x 7, 2048 = 9 x 9
  (2304 m), the whole Q for a single location.

| Configuration | Cells used of 256 | Fits |
|---|---|---|
| 1 location, 4096 m (whole Q, = docs/022 single window) | 256 | yes |
| 2048 + 4 x 1024 | 81 + 4 x 25 = 181 | yes |
| 2048 + 4 x 1536 | 81 + 196 = 277 | **no**: primary drops to 1536 (49 + 196 = 245) |
| 2048 + 2 x 2048 | 243 | yes |
| 2048 + 4 x 512 + 2 pockets | 81 + 36 + 2-8 | yes |

So geometry alone matches Rodney's rule: more splits, smaller windows; secondaries reach 2048 only with two or
fewer of them.

### 3.2 Guard bands: what must never look adjacent

Between the live content (and live waypoints) of two slots: **at least 256 m of empty chunks and filler cells.**

| Subsystem | Why it could join two slots | Rule | Tag |
|---|---|---|---|
| Routing references | relative steps of up to 3-4 chunks (fact 4) | guard >= 5 chunks; met by 8 | verified layout |
| Routing goal snapping | closest-waypoint band ~100-200 m (fact 5) | guard >= 200 m; met by 256 m; seam links restore only to a tile live **in the same slot** (a change to the P3 stash rule, which today restores when the target decodes live) | inferred |
| A* | expands only along references; empty chunks stop it | none beyond the above | verified 037 / s3 99 |
| Physics | shapes collide only when they overlap; segment rays (`PhysicsWorld_RayCastSegment 0x686FD0`) have caller-set ends (ray census below); routing's vertical ray (`0x686CC0`, only caller `0x6583E0`) is local | guard 256 m; clip rays to the slot of their start at `0x686FD0`; `CanSeeObject` across slots answers false (G-565) | verified census |
| Audio | a new sound event is dropped beyond 200 m (squared limit `[0x1043644]` = 40000 at `0x944390`) from the lot renderer camera point (`0x96B820`); the camera eye can sit over the guard at 350 m zoom, so another slot's emitters can come inside 200 m | drop events and park positions of emitters outside the camera slot at the same compare (`0x9442D0`) and the emitter position pass `0x9436A0` (G-564) | verified limit and site, eye reach inferred |
| Render, LOD | far clip 3000 m on every setting (fact 9): a camera at a slot edge sees content 256 m away | **render isolation** (§3.4): one cull hook in the two scene cull loops; fog alone would need fog end < 256 m | verified clip and cull funnel |
| Lot scoring | every lot scored by camera distance (fact 12): lots of a neighbouring slot can take `Max Active Lots` from far lots of the camera slot | score lots outside the camera slot as unreachable (I-patch on the distance `0xC62D80`, G-570) | verified site s3 |
| Spatial and world-wide queries | lots and objects of other slots exist in EA's lists with EA distances that mean nothing; the native road search's footpath ring reaches 346 m | `InSameSlot` filter in six hook groups (§3.5) | verified census |
| Camera | target clamp to world bounds inset 50 m (fact 11) | clamp to the camera slot's live rectangle instead (same site `0x978CA7`, G-571) | verified site |

**Ray census (G-565, closed statically, second MW-0 pass).** `0x686FD0` (from, to, type mask, out hit, flag) has
28 direct call sites in 19 functions [verified, capstone scan; the docs/33 note "through vtables" does not hold for
these]:

| Callers | Kind | Length | Slot effect | Handling |
|---|---|---|---|---|
| `IC_World_CanSeeSkyFromPosImpl 0x786C90` | vertical sky test | short | none | - |
| `World_CanSeeObject 0x789DD0` (2 sites) | line of sight between two objects | caller-set, any | across slots the ray crosses the empty guard and reports "can see" | answer false when the objects are in different slots (`InSameSlot`, MW-10) |
| `IC_World_PickWallAtWindowPoint 0x78BF20`, `IC_World_PickFloorAtWindowPoint 0x78C0F0` (2), the pick dispatcher `0x97FE00` -> `0x97F440` / `0x97F6C0` / `0x97F910` (6), build and buy tools `0xCCE990`..`0xCCF390` (7) | mouse picks from the camera | the far end the caller passes | can pick terrain or objects of another slot through a gap | clip to the camera slot |
| camera `0x964D70` (4 callers in the camera controller), `0x96BB40`, `0x96C480`, `0x974770` | camera collision and target rays | `0x964D70` uses 1000 m (`[0xF98970]`) | can hit another slot's terrain | clip to the camera slot |
| audio `0x86CF40` (2) | interior or occlusion query from the listener | short | none after the G-564 drop | - |
| `0x82AEC0` (from `0x831530`), `0x9E57E0` / `0x9E5940` | placement and tool queries | caller-set | local [inferred] | clip (free) |

One wrapper at the entry of `0x686FD0` that clips the segment (x and z) to the slot rectangle holding its start
covers all 28 sites; a ray inside one slot is unchanged, so it is exact. It is not enough for line of sight: a
clipped ray finds no blocker and would answer "visible", so `CanSeeObject` gets the explicit slot test.

### 3.3 Each window follows its own Sims

A window's centre moves by whole 256 m cells (terrain) and, for routing, by 512 m tile steps, with a margin of at
least one cell before a slide (the single-window trigger of docs/022 §8.1, 768 m from an edge with 512 m
hysteresis, scales with the tier: trigger at one cell inside the content edge, hysteresis one cell). A slide moves
only the slot's rectangle: a **masked slide** (§6.1). This relaxes H-2 for secondary windows: a household Sim
leaving its window moves that window when every household Sim of the location stays inside the new position;
otherwise the location splits (§6.2). H-2 holds as written for the case where no split is possible (6th split,
§6.5).

### 3.4 Render isolation (MW-0 static read, 2026-11-27)

Only the camera slot is drawn. The first draft listed four pieces (lot scoring, imposter veto, terrain cell
unregister, a scene cull test). The static read shows that **one cull test covers all scene drawing**, so the
other pieces stay only for memory and cost, not for isolation.

**The scene cull has one funnel** [verified, capstone call scan + Ghidra decompile, Steam 1.67]:

| Piece | Where | What it does | Tag |
|---|---|---|---|
| Scene add | `0x6E84B0` (62 call sites) -> `0x6E6480` | every scene model goes into the scene object vector `Scene+0x04..+0x08`; the callers include the lot renderer and imposter range `0xAD9B60`..`0xAE5000`, the road network `0xB7D7B0`, terrain cells (V-022-73) and the stilted foundations `0xC20D24` | verified call sites; kinds per caller inferred except terrain (verified 022) |
| Cull entry | `0x6E6530` (9 callers) and `0x6E6570` (3 callers: the main view `0x6F1C9F`, `0x6F2306`, the render-to-texture filter `0x6DFA39`) | choose the quadtree loop `0x6E4F90` (one caller) or the linear loop `0x6E5880` (one caller); all 12 callers (main view, shadow, reflection and lighting passes, thumbnails) pass through these two loops | verified |
| Node test | quadtree query `0x705CB0` -> box vs frustum `0x68BE30` at `0x705FA4` (6 planes, returns out / partial / in), node lists `0x7064E0` / `0x7065A0` | rejects whole quadtree cells | verified |
| Object test | in both loops: the object's flag word `model+0x40`, its world bound sphere `model+0x70` (x, y, z, r), per-part spheres (`part+0x20`) against the 8-lane plane test `0x68D130` (6 frustum planes from `0x68D9E0`, 24 callers; lanes 7-8 are padding) and box tests `0x68C780` / `0x68CCF0` / `0x68D200` | the only place each object is accepted into a render bin | verified |
| Layer mask | linear loop only: an object is skipped unless its `model+0x44` holds every bit of the query's required mask and one of its any-mask | a per-object render bit that EA already honours | verified in `0x6E5880`; the quadtree path was not seen testing it |

So the frustum has no spare plane for a slot (6 planes; the two extra SIMD lanes are padding; a slot needs four),
and EA has no region mask. **Cheapest exact hide: a cull hook, not flag flips.**

- **Hook (recommended):** in both loops, right after the object pointer is loaded (quadtree loop `0x6E5134`..
  `0x6E515A`, the linear loop's matching fetch), test the world bound sphere `model+0x70` against the camera
  slot's live rectangle grown by the sphere radius; outside = continue the loop. Optional second site: the node
  test call at `0x705FA4` rejects a quadtree cell wholly outside the rectangle, which removes the other slots'
  objects before the per-object work, so the hook is a net gain for the camera slot [inferred cost: 2-3 ns per object
  tested, at most ~0.1-0.4 ms per pass at 20-125 thousand objects on the linear path]. Main thread only, no sim
  state, nothing to keep in step when objects are created, moved or paged: it follows positions by itself.
  Because every pass goes through the same loops (which caller is shadow, reflection or lighting is inferred from
  docs/48 names), other slots also cast no shadow and add no light into the camera slot.
- **Flag flips (rejected):** EA's per-object hide (`World_ObjectSetHiddenFlags 0x78D360`, docs/028 §2) also has
  footprint bits (sim state) and is read by script; lot visibility does not reach imposters (docs/028 C-028-3);
  the `+0x44` layer bit is render-only but is not tested on the quadtree path and needs a write on every create,
  move, slot change and page-in. Each is per object and leaks the moment one writer is missed.
- **Sim-side "on screen" tests use the same plane test** and must get the same rectangle, or EA treats Sims of
  other slots inside the 3000 m frustum as on screen: `0x68D130` is also called by the camera visibility helper
  `0x980D50` (3 calls from `0x980E00`, which feeds the agent on-screen byte `agent+0xC8`, s3 docs/143),
  `IC_World_IsObjectOnScreenImpl 0x78AAB0` (`0x78ABD3`) and `0xC7BF70` (`0xC7C545`) [verified callers]. One rect
  test in `0x980D50` and the IC answers "off screen" for other slots, which is what the player sees. Household
  rule: on screen or off screen are both vanilla states that depend only on the camera, so this is exact; it also
  keeps the s3 far-Sim rule "never snap in inside the frustum" (docs/355) and s3's unseen reach honest, both of
  which must call the slot-aware test.
- **What stays per piece:** the lot scoring I-patch (G-570) and the imposter veto `0xAD9F80` are no longer needed
  to hide anything; they keep lots of other slots from taking `Max Active Lots` and imposter memory. Terrain cells of
  other slots stay registered (no unregister path needed); they are culled.
- **Effects and regional fog (G-577, closed statically, second MW-0 pass):**
  - *Effects* [verified]: a visual effect is a sim-side object (the `Swarm_*` ICs, e.g. `Swarm_SetPosAndOrient
    0x776930`, look it up by object id and write its transform component); its render side is a `Swarm/SceneModel`
    made per owner id by `0x71A640` and added with `0x6E84B0` (also from `0x719D40`, `0x71A080`, `0x71D730`, in the
    Swarm renderer range `0x719000`..`0x721000`). The first pass's guess that effects bypass the scene was wrong:
    `0x8C0000`..`0x910000` holds effect descriptions, not drawing. So per-object effects (fires, smoke, auras,
    effects on a target object or bone) are scene models and the G-561 hook culls them with no extra site [that a
    Swarm model's bound is its effect's bound: inferred]. One shared model exists for the sentinel id `0x7F000000:0`
    (`+0x38B0`), and one global Swarm scene object is made at init (`0x720C70`); they carry effects with no owner
    object (camera and screen effects [inferred]) and stay drawn, which is right.
  - *Regional fog* [verified]: the fog compute `0x6FE890` walks the marker map (`Scene+0x118C`, count `+0x1194`)
    and blends each marker whose distance is under its radius (`marker+0x38`); `FogMarker` defaults are 30 / 150 m
    influence. A marker of another slot within 150 m of the camera eye (possible over the guard at 350 m zoom)
    would thicken fog. Minimal exact cull: skip markers outside the camera slot's rectangle in that loop; one site,
    render only.
  - Sky and ocean are global and harmless.
- **Stand-ins (G-575, closed):** the camera slot's stand-ins (docs/041) overlap other slots' areas; with those areas
  culled, only the stand-ins draw there. A stand-in's bound sphere overlaps the camera slot, so the hook keeps it.
- **Scene quadtree box:** the insert clamps objects outside its box into the edge cells (docs/041 §1.1), so an 8192
  m world needs `SceneQuadTree=8192,512,8` for the node reject to help; without it the hook is still exact, only
  slower.
- **Apex:** the bridge path-traces only submitted draws [inferred]; anything culled before submission is absent from
  its scene. Apex owns the renderer; nothing bridge-side is needed for objects and terrain.

### 3.5 Cross-slot leakage

New to multi-window: in the single window, far regions are not in the EA world. Here they are, in other slots.
Candidates [inferred unless tagged]: meta autonomy's known-lot lists (fact 17) with route-distance scoring
(`kRouteDistancePerHourEstimate`), services and visitors (`Service.GetPositionInRandomLot`,
`World.FindPlaceOnRoadOffScreen` searching about travel time x speed, fact 16), `GetObjects<T>()` world-wide lists
followed by a nearest pick, the NPC car start points, situations that pick lots world-wide. Rule: a decision for a
Sim in slot A must see only candidates of slot A, plus candidates of other slots at their **Atlas** distance
(through the long-route tile graph cost, docs/046 LR-4), never their EA distance. Vanilla equality inside a window
requires that out-of-window candidates do not change an in-window choice that vanilla would make; vanilla-sized
towns fit one window, so the check is "no candidate from another slot when the vanilla world is one window".

**Census (MW-0, 2026-11-27; G-562 closed statically).** Built on s3 docs/356 (1,270 whole-world sites, 303 of them
on gameplay paths), read in the script decompile of the local copy plus one native decompile (`0xC7BF70`). File and
line refer to that decompile (local only). Leaks are real; the only existing guards are short distance constants
and lot-scoped queries.

| Family | Entry | List / filter | Leaks to another slot | Hook | Tag |
|---|---|---|---|---|---|
| Services, lot choice | `Service.FindAssignment` | all lots, `NeedsAssignment` | no (the pool Sim spawns at the target lot) | - | verified |
| Services, spawn | `CreateSim` -> `GetNPCStartPosition` -> `GetPositionInRandomLot` -> native road search | 30 m, then 200 m ring | edge band only (native row) | H3 | verified |
| Services, virtual home | `CreateSim` swaps the lot for the Sim's `VirtualLotHome` | none | **yes** | H2 (`FindSimForAssignment`) | verified |
| Services, null lot | `GetPositionInRandomLot(null)` searches around (0, 0, 0) (an EA bug) | none | **yes** | H2 | verified |
| Services, leaving | `FindLotForServiceNPCToDisappearInto` (4 callers) | random residential lot | **yes** | H2 | verified |
| Native road search | IC `0x78B680` -> `0xC7BF70` | every street, no index; ring: street midpoint within sqrt(5) r, projected point within sqrt(3) r (constants `0xFB2F6C` = 4.0, `0xF98A58` = 2.0); off screen first; the `Road` option route-checks each candidate (`Route_PlanLocked`), footpath options do not | **footpath r = 200 m reaches 346 m, past the 256 m guard: yes**; `Road`: the route check fails across the guard (no leak, wasted plans) | H3: a post-filter in the `World.FindPlaceOnRoadOffScreen` wrapper (14 callers) | verified code, sort key inferred |
| Cars, trucks | `CarNpcManager`, `TrafficManager` (100 m), food and ice-cream trucks (150 m) | `Road` option | no [inferred] | H3 | verified calls |
| Visitors on foot | `SimDescription.Instantiate(lot)` -> `GetPositionInRandomLot` | 30 / 200 m ring | edge band | H3 | verified |
| Who visits, parties | `NpcParty.GetCandidateHosts`, guest lists | relationships | identity only; the trip is a docs/046 route | - | verified |
| Party venue | `Party.ChoosePartyLocation` | random off-lot venue | **yes** | H6 | verified |
| Meta autonomy | `Autonomy.ScoreInteractionsForMetaAutonomy` over the public meta objects and the known lots (`Lot.PlayerNeighbors`) | none | **yes** | H4: skip other-slot items in `ScoreInteractionsForMetaObject` | verified |
| Route-time score | `InteractionScorer.TimeToRoute` | straight EA distance / 100 | **yes** (a lot 300 m away in EA space scores as 3 h whatever its Atlas distance) | H4: Atlas time or exclude | verified |
| Local autonomy | `FindClosestLotForLocalAutonomy` (20 m), reach 15 m | distance | no | - | verified |
| Career, school place | `Career.FindClosestCareerLocation` (25 callers) | nearest from home | only via distance, when a slot lacks the place | H6 | verified |
| Move-ins | `LotManager.SelectRandomLotForNPCMoveIn` (12 callers), `SelectRandomLot` | predicate only | yes (population bias) | H1 | verified |
| Story progression | `StoryAction.SelectRandomHousehold` / `SelectRandomSimDescription` | households | identity only | - | inferred |
| Real estate | `RealEstateManager.GetPurchaseableLots`, `PurchaseAdditionalHome` | all lots | yes, in UI lists | Atlas listing | inferred |
| Farthest lot | `LotManager.GetFarthestLot` (22 callers: abduction, travel, boarding school, police drive-off) | maximises EA distance | **almost always another slot** | H1 | verified |
| Nearest lot, by type | `GetNearestLot` (12), `FindLotOfType`, `FindAllLotsOfType`, `GetAllCommunityLots`, `GetCommercialLots`, `GetBaseCampLot`, `TeenHangout` | type only, random or first | **yes** | H1 | verified |
| Radial lots | `LotManager.LotsWithinRadialRange` (mail 50 m, welcome wagon 150 m) | radius | no while the radius < 256 m | - | verified |
| Situations, events | alien abduction and visits, meteor shower, UFO invasion, protest, wild horses, strays, paparazzi, `NPCAnimal.GetRandomLotToVisit` | all lots or object lists, random | **yes** | H1 plus about 8 inline sites (H6) | verified sites |
| Phone | `Phone.Call.GetAppropriateCallers`, `GetAllValidCallees`, invites | relationships | identity only | - | verified |
| Pools | service pool, role pools, `FakeMetaAutonomy.FindAssignment` | descriptions | no, except the virtual home | - | verified |
| Singleton objects | `GetObjects<T>()` then first or random: city hall, police station, school, mausoleum, train station, hideout, `Occupation.TryCreateJobCreationSpec` | world form of Queries | **yes when slots hold duplicates** | H6, about 10 sites | verified |
| Opportunities, jobs | `OpportunityManager.GetLotTarget`, `FindValidTargets`, `ScavengerOpportunity`, `Occupation.TryGetCandidateResidentialLots` | all lots | **yes, and they target household Sims directly** | H5, 4 methods | verified |
| World lot | `GetWorldLot()` (37 hits in 25 files) and "same lot" tests | world-lot objects | **yes: one world lot spans every slot, so a lot filter does not separate slots** | slot test inside the world-lot forms | inferred |

**Funnels:** 13 distinct lists; 9 need a filter (relationships, pools, descriptions and the radius-bounded ones are
identity or short range). **Fix shape:** one predicate `InSameSlot(a, b)` over the Atlas slot table (at most five
rectangles), applied in H1 LotManager (9 helper bodies, ~95 call sites), H2 Service (3 methods), H3 the road
search wrapper (1 method, 14 callers), H4 meta autonomy (2 methods; they also run inside s3's autonomy shadow
worker, docs/122, which must get the same patch), H5 opportunities and occupation (4 methods), H6 about 18 inline
sites. A generic alternative (an ambient slot from `Simulator.CurrentTask` applied in the Queries world forms) is
riskier: 82 object write sites would need an allow-list.

**Household rule:** the filter is the vanilla-equal path for everyone, so it needs **no** household exemption: when
the vanilla town lies inside one window, the candidate lists and the random draws are identical; unknown-scope Sims
are treated the same.

**Not fixable by a pick filter: quotas and existence tests (G-578, census in the second MW-0 pass).** EA counts
every loaded slot, which is neither the Atlas world nor the household's window, so counts are wrong both ways: too
many (other slots' Sims and lots) and too few (Atlas content not loaded). Census in the script decompile [verified
unless tagged]:

| Group | Entry | What is counted | Slot effect | Household-facing | Handling |
|---|---|---|---|---|---|
| Q1 venue crowds | `Autonomy.GetDesiredNumSimsForMetaObject` (desired Sims x actors / total required), `MetaAutonomyManager.CalculateTotalDesiredNumSims` (hourly), `DecideTodaysHotSpotsAndDeadZones` (daily random N over all public lots) | Sims per venue, hot spots | ratio averaged over all slots; N spread over slots, fewer per window | yes (crowds where household Sims go) | (a) per slot: EA's own logic on each slot's venues and actors |
| Q2 service pools | `Service.GetMaxNumNPCsInPool` and its gate, `FakeMetaAutonomy` (one filler, pool 20), firefighter under the pool cap | pool size per service type | other slots use up the pool; the household lot is served first but can wait | yes | (a) per-slot pool, or cap x requesting slots |
| Q3 story progression | `Demographics.Collect` (all lots and households), `AllowMoreStoryProgressionMoveIns` (floor of 3 vacant houses, 10 %) | population, vacancy | loaded slots instead of the Atlas world | no: EA excludes the active household [verified gate] | **decided (Rodney 2026-11-27, G-579 closed):** EA's story progression runs in the household's slots only (its counts from those slots); the far model computes the rest of the Atlas world |
| Q4 exists in the world | three base functions in the dreams delegates (`RabbitHoleExistsInWorld`, `VenueExistsInWorld`, `VenueTypeExistsInWorld`; 31 wrappers, 60 uses), challenge and reward bases (9), `AgingManager.SchoolInWorld`, coupons, opportunity requirements, phone menu tests, genie, dragon, uncharted islands | a lot or object type exists | true from another slot, false for unloaded Atlas content | **yes** (household wishes, school, opportunities, mail) | (b) answer from an Atlas content index (lot type, rabbit-hole and object types per lot, every location, loaded or not); the destination pick then goes through `InSameSlot` |
| Q4' travel destinations | subway, teleporter, routine machine, tablet, hover train | a destination exists, then the Sim moves there | true from another slot and a cross-slot jump | yes | (a) same slot only; trips between locations are docs/046 routes |
| Q5 object caps | marine life spawner (world count vs cap, only with a selectable Sim on the lot), ghosts (15 in world) | spawn caps | fewer spawns near the household | yes | (a) count in the slot |
| Q6 one per world | `LotManager.ChooseNewTeenHangout`, base camp, city hall picks | singletons | one for all slots, likely in another window | yes (household teens) | (a) one per slot |
| (c) harmless | role givers (per giver), tourists, save metadata, books to libraries, weather, celebrity | per object or global flavour | none | - | leave |

No EA managed cap on total Sims or townies was found besides the service pools (negative grep). **Size:** 6 groups,
~45 sites; the new piece is the Atlas content index (type -> count over every location, from Atlas lot records).
2 h index and reader, Q1 2 h, Q2 1 h, Q3 1.5 h (0.5 h for a stand-down switch), Q4 4.5 h, Q5 + Q6 1 h, counters,
self-check and docs 1.5 h: **13-14 h and 3 game jobs** on top of the pick filters, folded into MW-10 with the shared
predicate and harness. Household rule: household-facing existence answers come from the Atlas index, i.e. what a
vanilla town with the same content would answer; per-slot counts are exact for windows of vanilla size [inferred].

**Unfixable or open, flagged:**
1. **One random stream.** All slots draw from EA's one `RandomUtil` stream, so once another slot draws, household
   results equal vanilla in distribution, never draw for draw. This corrects the first pass's "identical draws",
   which holds only while other slots make no draws; single-location play is unaffected. **Decided (Rodney
   2026-11-27, G-580 closed): the shared stream is accepted; household outcomes keep vanilla odds, not
   draw-for-draw order.**
2. In a large Atlas world most existence tests become always true; that matches "a vanilla town with the same
   content", but the wish then needs a trip to another window.
3. Hot-spot and venue tuning assume one town per world; per slot is exact only at vanilla window sizes.
4. Cross-window travel after an identity pick belongs to docs/046. **Guard:** the footpath ring reaches 346 m, so either H3 ships with the first multi-slot build or the guard
grows to two cells (512 m), which would cost slot area (§3.1 table); H3 is the choice.

## 4. Window shape: a circle of 64 m squares (Rodney 2026-11-27)

### 4.1 Numbers [measured, this pass; square = slot-sized square of 64 m squares, circle = squares whose centre is inside]

| Diameter | 64 m squares: square / circle (saved) | Edge squares: square / circle | Edge share of content | 256 m cells touched: square aligned / circle | 512 m tiles: square aligned / circle |
|---|---|---|---|---|---|
| 512 m | 64 / 52 (18.8%) | 28 / 20 | 43.8% / 38.5% | 4 / 4-9 | 1 / 1-4 |
| 1024 m | 256 / 208 (18.8%) | 60 / 44 | 23.4% / 21.2% | 16 / 16-21 | 4 / 4-9 |
| 1536 m | 576 / 448 (22.2%) | 92 / 64 | 16.0% / 14.3% | 36 / 36-45 | 9 / 9-16 |
| 2048 m | 1024 / 812 (20.7%) | 124 / 88 | 12.1% / 10.8% | 64 / 60-69 | 16 / 16-21 |
| 4096 m | 4096 / 3228 (21.2%) | 252 / 180 | 6.2% / 5.6% | 256 / 224-241 | 64 / 60-69 |

Ranges for cells and tiles: centre on a grid corner vs a grid centre; a square window off the grid touches
(n + 1)^2. Read: the circle saves ~19-22% of **content**; for terrain cells and routing tiles it saves nothing when
the centre sits on the grid and 10-25% when it does not; the circle's boundary is ~29% shorter in squares, and the
per-area boundary is the same as a square of the same width (4 / D for both shapes).

### 4.2 What EA assumes [verified unless tagged]

| Piece | Shape assumption | Effect of a circle |
|---|---|---|
| Lot index `WM+0x1D8` (16 m cells, key z << 16 \| x, rebuilt on demand) | sparse hash, none | none (verified 022 §8.2) |
| `LotCoverageMap` (lot id -> terrain cells) | per lot | none: terrain stays on cells (I-022-51) |
| Terrain cell slot grid | **dense rectangle** (fact 2) | none: terrain stays square on its grid |
| Routing chunk table | dense per graph; empty chunks allowed | none: tiles entered approximate the circle |
| Lot scoring (fact 12) | radial (camera distance) | none |
| Local autonomy (fact 17) | per lot plus 15 m | none |
| Meta autonomy, services | world-wide lists | none for shape; leakage is §3.5 |
| Far-Sim near / far (fact 14) | radial | none; it already is a circle |
| Camera clamp (fact 11) | rectangle (world bounds) | clamp to the slot's square, content circle inside: the camera can look at an unloaded corner from inside → corners are fog, as past the window edge today |
| Scene quadtree | built once after load, later objects culled linearly (s3 48) | none |
| World-lot objects (trees, street objects; not in any lot) | not paged by lot paging | need their own per-square paging (G-569) |

Nothing found that needs square or contiguous content. **Holes** (a square inside the circle not loaded) must not
happen: the pager fills inward-out and never drops an inner square while an outer one stays.

### 4.3 Many small loads vs fewer big ones

- **Peak hitch: the same.** The atom is one lot (a lot belongs to the 64 m square of its centre; a 64 m lot may
  hang over into neighbours, which is fine because lots are whole). With loader A, the largest piece is one script
  stream read, 4-20 ms ordinary, 20-150 ms dense (fact 19), whatever the step size [inferred 023].
- **Burst per step: much smaller.** A 2048 m window stepping by a 256 m strip adds 2048 x 256 m = 0.52 km² (18-39
  lots); by a 64 m ring step on the leading side about 0.13 km² (4-10 lots), 1-8 s of page-in at 1.3-5.3 lots per
  second instead of 3-30 s. Lower memory overshoot (the strip loads a whole edge, the circle the leading arc).
- **Order: route corridor first.** Squares are queued by distance to the household Sims and to their planned
  route's points (docs/046 leg ends), so the squares a Sim will walk through come before the sides.
- **Bookkeeping:** one record per square (state, lot list, epoch), 64-4096 squares per window, a few KB.

### 4.4 Recommendation

**Content = union of discs of radius R_tier around each household Sim of the location (plus the camera target in
the camera slot), clipped to the slot; paged per 64 m square; load when a square's centre is within R, drop past R
+ 64 m (one square of hysteresis); at most k squares per tick within the loader A budget (2-4 ms per frame).**
Terrain cells and routing tiles cover the union's bounding box on their own grids. Paint follows the content
squares (4 x 4 paint tiles per square, docs/044 pager); stand-ins stay per 512 m square ring (docs/041). The slot
stays square. Discs around Sims rather than one disc around the window centre, because a household Sim near a
square window's corner would otherwise sit outside the content.

## 5. Budget controller

**Inputs** (sampled every 2 s on a worker, read on the sim thread): largest free block and commit (s3 `[MemDiag]`),
Boehm heap size and its free share (s3 generational GC lane counters), EA main-heap high-water (s3 docs/344
counters), lot pool use, Apex numbers if Apex exposes them (bridge in-process share; Apex owns, G-567), and the
pending page-in queue length.

**Budget.** B = min(largest free block - 800 MB, 700 MB - growth since load) minus a 100 MB margin for a save peak
handled by the save hub. Growth into memory already committed and now free inside Boehm or EA's heaps costs no
address space; a new high-water does (fact 8). So the controller keeps its own model: cost of a window =
content rate x area (§9) and **charges only the part above the high-water mark** against B; shrinking a window
returns budget for later growth but never raises the largest free block (G-572).

**Sizing per window, in order:**

1. Required tier per location (§2.3) and every pocket: always served; if they do not fit, the 6th-split-like
   pressure rule (§6.5) applies, never a household cut.
2. Grow the camera (selected Sim's) window first: 2048 -> up to the whole Q when it is the only location.
3. Then secondaries round-robin, smallest first, one tier step each: 512 -> 1024 -> 1536 -> 2048.
4. Render distance with the camera window: fog end and stand-in ring detail follow the camera window's radius
   (fog start at R - 128 m, end at R + 256 m in the stand-in ring); D1 imposter reach only if the imposter cost
   fits; Sim LOD and tree LOD untouched (EA's settings).
5. Shrink in reverse order when B < 0: secondaries' optional tiers first, then the camera window down to 2048,
   then render distance, never below the required tier.

**Hysteresis and rate limits:** grow only when B after the grow stays above +100 MB; shrink when B < 0 for 10 s;
at most one tier step per window per 20 s; one terrain strip or tile cut per slot per 5 s; content squares within
the loader A frame budget; no resize while a slide of the same slot, a save, a travel or CAS / build mode is in
progress (pause and CAS gating rule).

**Resize mechanics:** content grows and shrinks by 64 m squares at any time (non-camera slots are not drawn; in the
camera slot the fog is moved first). Terrain cells and routing tiles change by the masked slide's strip builder
(R-9) in 256 m and 512 m steps behind the fog in the camera slot and invisibly elsewhere.

## 6. Transitions

### 6.1 Masked slide (the primitive)

Every pass of docs/022 §8.2 with a rectangle test added to the existing range test: objects and Sims (transform
`+0x20`, rig pose root), scene models (`0x6FCF50`), physics shapes (`0x6819B0` re-insert), routing chunk rotation
within the slot's chunk rectangle (records unchanged; offset table and colour index permuted inside the rect),
lot portals, finished routes and steering paths, lot fields plus EA's lot-moved call `0xAB8CF0`, road elements, ponds,
the managed typed walk with the rect test, the household task-stack veto (docs/022 §8.5) restricted to the slot's
Sims, and the terrain tables rotated inside the slot's cell sub-grid (R-8 rotates the whole grid today). Not covered
by a rect mask yet: R-7 / R-8 site H, which subtracts one global terrain shift: it becomes a per-cell lookup (R-7
already keeps a per-cell side table) [inferred].

**World-lot routing trees at 256 m (G-563, closed statically, MW-0).** Read: insert `0x6653A0` (recursive, three
callers `0x66563E`, `0x66570A`, `0x665E72`), the bounds setter `0x6646F0` and the walk cursor `0x66A040` [verified].

- The insert walks down by the cursor's depth (`+0x18 >> 28`). On an internal node it recurses into the four
  children. On a leaf or empty child above the deepest level it asks the footprint (virtual `+0x38`) whether the
  entry covers the whole cell: if not, the leaf is **split** (internal node made by `0x628B70` [inferred name],
  old entries re-inserted into the children) and the insert goes on; if it does, the entry is stored there with a
  full mask. At the deepest level (`levels - 1`) the sub-cell mask is computed (`0x662FF0`). An emptied internal
  node is collapsed on the way back up. [verified control flow]
- So **every partly covering entry sits in a leaf at the deepest level**; only entries that cover a whole cell can
  sit higher. Nodes store no coordinate (docs/022 §8.7.8), so the docs/022 method P works at **any** depth whose
  cell side divides the step: for 256 m with c = 1 it is d = levels - 9 (levels 14 for an 8192 m tree: d = 5).
  A masked 256 m step rewrites, for every depth-d subtree inside the slot's rectangle, the child slot in its
  depth d - 1 parent and the subtree root's parent link `+0x08`; parents missing on the destination side are made
  with the split path's node maker, parents left empty are collapsed as EA's insert does. The root, its origin and
  its side stay. Cost: at most (slot cells)^2 = 9 x 9 subtrees for a 2048 m slot, microseconds.
- **Alignment:** a 256 m step moves each depth-d cell by exactly one index whatever the root origin, and live
  content sits at least one guard (256 m) inside its slot, so a depth-d cell that crosses the slot edge holds only
  guard (empty) [inferred from the guard rule]. No alignment of the slot grid to the tree is needed.
- **The one case P cannot move:** a whole-cell entry stored above depth d (a footprint covering an aligned cell of
  512 m or more). It would straddle the step. None is expected on the world lot (off-lot objects are trees, rocks
  and street objects, all far below 512 m) [inferred]; the step counts entries above depth d once per slot
  (`mwTreeHighEntries`) and, if any, re-inserts that footprint with EA's per-object re-make `0x8334A0` (the docs/022
  fallback) instead of moving it.
- **Correction to docs/022 §8.7.8 item 1:** `0x664CE0` is a reference release (clear the pointer, drop the refcount
  byte `+0x07`, delete at zero), not the node constructor [verified body]. The node maker on the split path is the
  call before it, `0x628B70` [inferred from the split sequence].
- Per level: the world lot has one tree per floor level (docs/022 §8.2); each gets the same pass.

### 6.2 Split: a location becomes two

Trigger: the cluster of a location breaks under the tier threshold (a household Sim walks or drives away and the
window cannot cover both). Steps: (1) the window first grows to cover both while memory and slot area allow
(stretch); (2) once the travellers are at least 2 x guard from the stayers' content, the travellers' discs are
**cut**: every holder inside the travellers' rectangle (their Sims, the content squares around them, their routes)
moves by a whole number of cells to a newly allocated slot (exact, §3.1); (3) the leg driver continues the route
from the next leg in the new slot. The cut runs under the sim-thread hold of a slide; in the camera slot it is
under fog, and the camera follows the selected Sim's group. A cut is vetoed by the task-stack scan like a slide;
when vetoed until the stayers' content is at risk, H-2 applies (the travellers' route holds; the selected Sim at an
edge takes the world switch).

### 6.3 Merge: a Sim arrives at another location

When a traveller's disc comes within 2 x guard (in Atlas coordinates) of another location's content, the smaller
side is cut into the other's slot at the matching offset, the two clusters become one location, and the freed slot
returns to the packer. In Atlas terms both slots already show the same world, so the merged content is the union
of the two disc sets; squares present twice are kept once (the moving side's copy is dropped before the cut, both
were paged from the same store). Merge is also the re-home path: a location that is the only one left grows into
the whole Q by moves, exact in any direction.

### 6.4 Near / far handoff and churn

The near / far boundary of non-household Sims (s3 docs/355) works per slot: `R_live` and the ring are measured from
the household Sims of the slot (non-camera slots) or the camera target (camera slot). A non-household Sim crossing
from one location to another is a far machine between them (docs/046 §3.3) and goes live at the destination edge,
out of frustum. Churn: a Sim pacing at a content edge is held by the one-square hysteresis (64 m) and by the
far-Sim dwell rule (docs/355). Long-route legs of household Sims cross windows only inside their own location's
window (it follows them) or by a cut (§6.2).

### 6.5 The 6th split (with the sim-only tier: the 9th location, G-584)

Options, applied when a location over the cap would form (6th in the first design; **9th** since the cap of 8,
Rodney 2026-11-27) or when the required tiers do not fit the budget:

| Option | Household rule | Cost | Verdict |
|---|---|---|---|
| (b) merge the two nearest locations into one window | exact if the merged window fits a tier (<= 2048 m): it is just a bigger window | memory of a larger window; impossible when the two are far apart | **first choice when it fits** |
| (a) world switch with EA's loading screen for the selected Sim's group (docs/022 switch mode: the other groups freeze with their regions as EA freezes a household at home during travel) | EA precedent (travel freeze, docs/022 §6) | a loading screen; held Sims do not advance until return | **fallback** |
| (c) refuse the trip with EA's route-fail | a fake failure caused by us for a household Sim: breaks "never faked" | none | **out** |
| (d) a 6th slot (geometry allows: 2048 + 5 x 512 = 126 cells) | exact | over Rodney's cap of 5 | not without Rodney |

**Decided (Rodney 2026-11-27, G-573 closed): (b), else (a)**: merge the two nearest locations when the merged
window fits in 2048 m; otherwise a world switch with EA's loading screen for the selected Sim's group. The trigger
is a household Sim's plan that would leave its window with no merge possible; the leg driver asks the policy
before the first leg.

### 6.6 The camera jumps to another location

Selecting a household Sim in another location: the camera cuts (position and target set through the camera
object's setter, virtual `+0x2C`, with velocities zeroed as the slide does, docs/022 §8.2 camera row), never the
lerp across EA space; the new camera slot gets render isolation and the 2048 tier, the old one drops to its
location's tier after the dwell. A frame of black or fog covers the cut; Apex gets a camera-cut notice (docs/022 §8.2
render row). If the new location's slot is too small for 2048, the packer moves it (exact) before the cut.

## 7. Saves and loads

- **Nothing of Atlas goes into `.sims3`.** EA writes every object at its EA position, which is a position inside
  some slot. Window sizes, tiers, radii, square states and the budget are **runtime only**.
- **One small sidecar entry is unavoidable:** the slot -> Atlas offset of each live slot (a few integers), in the
  R-1 sidecar (`<key>.rebase.jsonl` of docs/022 P3, written by the SaveBracket handler after a successful save),
  as a `slots` array. Without it the saved EA positions of a second location cannot be placed in the Atlas world.
  (Collapsing every slot back to its canonical place before the native save works only when every location lies
  inside the 8192 m block world, so it is the no-sidecar mode for block worlds, not the general rule.)
- **Saves mid-trip** follow G-502: the Sim is saved at its spot; at load EA re-plans and the plan funnel starts legs.
- **Load:** EA loads the world; Atlas's load hook (`0xC6CF80`, the R-1 entry hook) resets window state; under the
  loading screen the controller groups household Sims into locations from their saved positions plus the sidecar
  offsets, allocates slots, and builds each location's content from the store at its required tier, camera slot
  first. Re-homing at load costs nothing visible. A missing or mismatched sidecar: one location per household Sim
  cluster in EA coordinates, logged as `mwSidecarMissing`; a save whose sidecar says a slot exists but whose Sims
  are elsewhere marks the session damaged (the R-1 `WindowCheck` rule).
- **No-mod load:** Atlas requires Apex + Modernization (dependency gate); without them the save opens with Sims at
  slot positions, inside the EA world, on whatever the world file has there. Same as the single window today.

## 8. Household rule

- **Inside every window, results equal vanilla.** Every move is exact (§3.1); every route inside a window is EA's
  plan on EA's graph with EA's lot data (docs/046 §3.4); a window covers a vanilla-sized town at the 2048 tier, and
  the content around household Sims is always paged in before they plan (grow-before-plan, §2.4).
- **Edges.** A household Sim never stands outside live content: its location's discs are built around it; a
  slide or cut that would leave one outside is refused (P2 refusal); a route past the window edge is legs or holds
  the window (H-2); the selected Sim at a held edge takes the world switch, never a fake.
- **Pockets:** a household Sim in a rabbit hole keeps EA's state untouched (fact 18); its lot and tile stay live,
  so the exit plans at once.
- **What is not vanilla and is allowed:** cross-window routes (no vanilla result, docs/046 §3.4); the grow wait at
  the 512 tier (a timing change, §2.4, Rodney's call); the 6th-split fallback (EA's travel freeze).
- **`[Experimental] HouseholdToo`** changes nothing in this design: it lifts exemptions only on realistic-only
  sites, and windows are not one.
- **Leakage** (§3.5): the census found the world-wide picks; with the `InSameSlot` filter in H1-H6 the candidate
  lists equal vanilla when the vanilla town lies in one window, so the filter needs no household exemption. Until
  MW-10 is built, "vanilla inside the window" holds only for decisions that do not read world-wide lists; the
  quota and "exists in the world" items (G-578) stay open.

## 9. Memory per configuration [inferred; rates of fact 20; the 8192 floor is outside these numbers]

Per window, content only:

| Window | Model | MB |
|---|---|---|
| Camera, 2048 m | D3 disc r = 768 m (1.85 km²) 85-191 + D2 to r = 1024 (1.44 km²) 40-88 + imposters of its lots 36-122 + stand-ins 11-39 | **172-440** |
| Camera, 4096 m (one location) | D3 r = 768 85-191 + D2 to 1024 40-88 + D1 to 2048 (9.9 km²) 94-162 + stand-ins 11-39 | **230-480** |
| Secondary, 2048 m | D3 r = 256 m around Sims (0.21 km², non-household NPCs beyond are far machines: unseen) 10-21 + D2 rest (3.1 km²) 86-189 + imposters 36-122 | 132-332 |
| Secondary, 1024 m | D3 10-21 + D2 (0.62 km²) 17-38 + imposters 9-30 | **36-89** |
| Secondary, 512 m | D3 0.21 km² 10-21 + imposters 2-8 | **12-29** |
| Pocket | one lot page and objects + one tile 0.2 MB + imposter | 1-5 |

Imposters assume no imposter pager (EA never unloads one); with the docs/021 pager vetoing them in non-camera
slots, secondaries lose their imposter line. Instantiated household Sims add 0.3-0.6 MB each (docs/039 §2.1).

| Locations | Configuration | Content MB | Against budget B (8192 m: 262 / ~690 middle / 1,112) |
|---|---|---|---|
| 1 | camera 4096 | 230-480 | middle: yes; low: shrink to 2048 at the low end only |
| 2 | 2048 + 1024 | 208-529 | middle: yes; low: low end only |
| 3 | 2048 + 2 x 1024 | 244-618 | middle: yes |
| 4 | 2048 + 3 x 1024 | 280-707 | middle: at the high end, secondaries drop to 512 |
| 5 | 2048 + 4 x 1024 | 316-796 | middle: low-to-middle rates only; else 2048 + 4 x 512 = 220-556 |
| 5 / 8 | **sim-only tier** (§2.5): 2048 + 4 / 7 sim-only | 184-480 / 193-510 | middle: yes; low (262): low rates only, the camera window drops to 1536 |

At the floor's low end (B 1,112 MB) all five fit at 1024 with room for one 2048 secondary. At its high end (B 262 MB)
one camera window at 2048 plus pockets is the honest capacity. The floor (G-002, G-560) decides.

## 10. Hard stops and unknowns

| # | Candidate | Kills | Chance | What resolves it | Tag |
|---|---|---|---|---|---|
| HS-MW-1 | 8192 m EA world: no thin load has passed (G-002, crash `0xC2C1B5`), floor +233-607 MB unmeasured | the whole design (Q needs an 8192 m world) | medium | docs/008 P0 thin load with `[MemDiag]`; filler terrain in [0, 4096) measured separately (G-560) | inferred |
| HS-MW-2 | one-way slides refused until a strip builder exists | every resize, slide, cut | certain today | R-9 (in progress on `feature/rebase-terrain-slide-1127`) | verified 022 |
| HS-MW-3 | render isolation: no per-region render mask in EA; far clip 3000 m | packing | **cleared statically (MW-0)**: one cull hook in the two scene loops covers every scene draw, plus the same test in the sim-side on-screen helper; effects path left (G-577) | static done; game check in MW-6 (T-MW3) | verified funnel, cost inferred |
| HS-MW-4 | cross-slot leakage in world-wide searches | household vanilla equality | **not a hard stop (MW-0)**: 9 funnels need one `InSameSlot` predicate in six hook groups (MW-10, 11-14 h); quotas and "exists in the world" tests need per-slot tables (G-578) | MW-10 build + 3-4 jobs | verified census |
| HS-MW-5 | world-lot routing trees permute only at 2048 m depth | 256 m masked steps | **cleared statically (MW-0)**: partly covering entries sit only at the deepest level, so the pointer permute works at depth levels - 9; whole-cell entries above it are re-made | MW-2 round trip | verified insert |
| HS-MW-6 | grow-before-plan wait at the 512 tier | the 512 tier for awake household Sims | **decided** (Rodney 2026-11-27): 512 only under memory pressure, wait accepted then | measure page-in (docs/023 timers, G-034) | decision |
| - | audio of other slots | polish | low | slot test at the 200 m drop compare `0x944390` and the emitter pass (G-564, static closed) | verified site |
| - | long physics raycasts across slots | rare wrong hits, picks of another slot | low | **closed statically**: 28 direct sites, one clip wrapper at `0x686FD0` plus a `CanSeeObject` slot test (G-565) | verified census |
| - | rabbit-hole Sim physics and exit placement | pocket size | low | exit placement read (door slot, route forced on the lot: pocket is enough); faded physics shape still native-open (G-566) | verified managed |
| - | effects, regional fog outside the scene cull | other slots' fires and smoke drawn | low | **closed statically**: per-object effects are scene models (G-561 hook); fog markers one skip in `0x6FE890` (G-577) | verified |
| - | world-wide quotas, "exists in the world" tests | venue crowds, service waits, wishes and school checks skewed across slots | medium | **sized**: 6 groups, ~45 sites, per-slot counts plus an Atlas content index, in MW-10 (G-578) | verified census |
| - | one random stream for all slots | household results vanilla in distribution, not draw for draw, once another slot draws | design | Rodney's call (G-580) | verified |
| - | Apex memory numbers | controller accuracy | low | ask Apex (G-567) | - |
| - | shrink never returns address space | controller model | known | stress run of grow / shrink cycles (G-572) | verified mechanism 039 |

## 11. Packages

Wall-clock for Claude with agents. Game jobs on Apex + bridge, one at a time, on Atlas generated test worlds (no
realistic big-world judgments). All after HS-MW-1 and HS-MW-2 clear, except the static ones.

| Package | Work | Hours | Game jobs |
|---|---|---|---|
| MW-0 | static: leakage census (§3.5), render isolation sites (§3.4), world-lot tree depth (§6.1), audio, rays, rabbit-hole exit. **Done 2026-11-27**; lot scoring and camera clamp shapes left to MW-6 | done | 0 |
| MW-1 | slot packer on the 16 x 16 cell grid, guard rules, re-pack by moves; offline self-check (random splits and merges never overlap, never leave Q) | 3-5 | 0 |
| MW-2 | masked slide: rect test in every pass, sub-grid rotation for terrain, chunks, G, paint; per-cell site H; self-check against the whole-world slide on a full-Q rect | 8-14 | 1 (round trip, hashes) |
| MW-3 | location tracker (managed): household scope incl. pets, babies, toddlers, unknown = household; clustering; rabbit-hole and empty-home pockets; tier rules and dwell | 4-7 | 1 |
| MW-4 | content pager per 64 m square: square map of lots and world-lot objects, disc union, hysteresis, corridor order, loader A budget | 5-8 | 1 |
| MW-5 | budget controller: inputs, high-water model, sizing order, rate limits, fog and ring follow | 3-5 | 1 (grow / shrink stress) |
| MW-6 | render isolation build (from MW-0): cull hook in `0x6E4F90` / `0x6E5880` (+ optional node reject at `0x705FA4`), on-screen test in `0x980D50` and `0x78AAB0`, fog marker skip in `0x6FE890`, audio drop, ray clip wrapper at `0x686FD0`, lot scoring, camera clamp per slot, camera cut; no cell unregister | 5-8 | 2 |
| MW-7 | split cut and merge with routes and the leg driver; seam restore only within a slot | 5-9 | 2 |
| MW-8 | sidecar `slots`, load rebuild, damaged-session rule | 2-4 | 1 |
| MW-9 | 6th-split policy (after Rodney decides) and counters (`mwSplits`, `mwMerges`, `mwCutVetoed`, `mwGrowWaitMs`, `mw6thSwitch`) | 1-2 | 0 |
| MW-10 | leakage fixes (§3.5). Picks: `InSameSlot` predicate and slot table 1 h, H1 1.5 h, H2 + H3 1 h, H4 1 h (+ shadow worker), H5 + H6 4.5 h, world-lot review 1.5 h, `CanSeeObject` 0.5 h, counters, self-check, docs 1.5 h (11-14 h). Quotas and existence (G-578): Atlas content index 2 h, Q1-Q6 10 h, counters and docs 1.5 h (13-14 h). Predicate and harness shared | 22-26 | 5-6 |
| MW-11 | sim-only tier (§2.5): scene setup skip and replay, Sims and world-lot objects, terrain mesh drop, `R_live` per slot, effect keep rule, staged upgrade on the docs/050 queue, counters | 6-10 | 2-3 |
| **total** | | **64-98** after MW-0 | **16-19** |

Order: MW-0 now (static, no build); MW-1 offline; MW-2 after R-9; MW-3/4 in parallel; MW-5; MW-6 and MW-7; MW-8;
MW-9 when decided. Tests: T-MW1 split and merge with two household groups, every household transform byte-equal to
a reference run without slots moving (exactness); T-MW2 five locations on a generated 8192 m world, slot area and
memory counters; T-MW3 camera jump between locations, no other slot drawn; T-MW4 rabbit-hole pocket and exit;
T-MW5 save with three locations and reload, sidecar rebuild.

## 12. Claims

- V-049-1 A Sim inside a rabbit hole is a live faded object at the rabbit hole's hide position (default the rabbit
  hole object's position), in the in-rabbit-hole posture, with its dynamic footprint disabled (decompile, enter path).
- V-049-2 `DrawDistance` sets far clip `.., 200 | 1500 | 3000, 3000` and fog `0, 10, 200, 3000` / `0, 10, 1500,
  3000` / `10000, 10, 100000, 3000` for Low / Medium / High; `AllowImpostorUnload` true only on Low.
- V-049-3 `RenderSimLODDistances` reaches 1000 m at the top setting.
- V-049-4 Local autonomy reads the current lot's commodity map and the inventory; meta autonomy reads the known-lot
  and player-neighbour lists; local reach 15 m, closest-lot threshold 20 m.
- V-049-5 The largest lot in the census and the lot record check is 64 x 64 m.
- I-049-1 (measured, heuristic split) Home -> community lot distances p50 310-485 m, p90 690-900 m, max 1.3-1.6 km;
  home -> nearest community p90 238-617 m in Sunset Valley, Bridgeport, Isla Paradiso.
- I-049-2 Any move by whole 256 m cells between rectangles inside [4096, 8192)^2 is exact in f32 (from fact 1).
- I-049-3 A 256 m guard of empty chunks keeps routing references, snapping and A* from joining two slots.
- I-049-4 (superseded by V-049-6) Render isolation needs lot scoring, imposter, terrain cell and scene cull pieces.
- I-049-5 Content of a 64 m square circle is 78-81% of the square's; the peak hitch is set by the lot atom, not the
  square size.
- I-049-6 The grow before a household plan at the 512 tier costs 4-35 s of waiting.
- I-049-7 Five windows fit Q's 256 cells as 2048 + 4 x 1024 (181 cells), not as 2048 + 4 x 1536.
- V-049-6 Every scene draw is accepted in one of two loops, `0x6E4F90` (quadtree) or `0x6E5880` (linear), reached
  only from `0x6E6530` / `0x6E6570` (12 callers); scene models enter through `0x6E84B0` -> `0x6E6480` (62 call
  sites); the frustum has 6 planes (`0x68D9E0`; `0x68D130` tests 8 SIMD lanes, 2 padding).
- V-049-7 `0x68D130` is also called by the camera visibility helper `0x980D50`, `IC_World_IsObjectOnScreenImpl`
  `0x78AAB0` and `0xC7BF70`.
- V-049-8 The world-lot tree insert `0x6653A0` splits any partly covered leaf down to the deepest level; only
  whole-cell entries stop higher. `0x664CE0` is a reference release.
- V-049-9 Sound events are dropped beyond 200 m (`[0x1043644]` = 40000, squared, at `0x944390`).
- V-049-10 The native road search `0xC7BF70` takes streets within sqrt(5) r (midpoint) and sqrt(3) r (projected
  point); only the `Road` option route-checks candidates; footpath r = 200 m reaches 346 m.
- V-049-11 `LotManager.GetFarthestLot` maximises EA distance; meta autonomy scores public and known lots with no
  distance filter; `InteractionScorer.TimeToRoute` uses straight EA distance.
- V-049-12 Rabbit-hole exit places the Sim at an exit slot of the door and routes out forced on the lot.
- I-049-8 A rectangle test of `model+0x70` in the two loops hides other slots from every pass at 2-3 ns per object
  tested; game check T-MW3.
- I-049-9 A 256 m step of the world-lot trees by pointer permute at depth levels - 9 is exact when no whole-cell
  entry sits above that depth (expected none on the world lot).
- I-049-10 The `InSameSlot` filter gives vanilla-equal candidate lists when the vanilla town is in one window, so
  it needs no household exemption; outcomes keep vanilla odds, draw for draw only while other slots make no random
  draws (V-049-15; accepted by Rodney, G-580).
- V-049-13 `0x686FD0` has 28 direct call sites in 19 functions (script line of sight and sky ICs, wall and floor
  picks, the camera pick dispatcher `0x97FE00`, camera rays of 1000 m at `0x964D70`, audio, build tools).
- V-049-14 Effects are sim objects whose render side is a per-owner `Swarm/SceneModel` added through `0x6E84B0`;
  regional fog markers are walked in `0x6FE890` (map `Scene+0x118C`), default influence 30 / 150 m.
- V-049-15 All slots share EA's one random stream; venue crowd ratios, hot spots, service pools, demographics and
  "exists in the world" tests count every loaded slot.
- I-049-11 A sim-only location (kept lots, routing tiles within 350 m, Sims, script state; no scene models,
  terrain meshes, effects models, imposters) is the vanilla off-camera state of a whole location, so household
  results inside it equal vanilla, given the kept list of §2.5 (model bounds, rig and clips, footprints, slots,
  effect objects).
- I-049-12 A sim-only location costs about 3-10 MB at rest and 5-12 MB more during a trip; eight locations with one
  at full detail take 193-510 MB of content.
- I-049-13 A camera jump to a sim-only location waits about 0.5-2 s under a fade (up to ~10 s near dense lots).

## 13. Gaps (registered in docs/030)

G-560..G-578: 8192 floor with filler terrain; render isolation sites; leakage census; world-lot tree depth; audio
of other slots; long raycasts; rabbit-hole physics and exit; Apex memory numbers; 512 grow wait; world-lot objects
per square; lot scoring I-patch; camera clamp per slot and cut; high-water shrink model; 6th-split decision; sidecar
`slots` and fallback; stand-in horizon over other slots; tile clipping for guard fit (a 512 m tile entered only in
part, the rest stashed as seam links, if snapped centres prove too coarse); effects and regional fog outside the
scene cull (G-577); world-wide quotas and "exists in the world" tests (G-578).

Closed by MW-0 (statically) or by Rodney on 2026-11-27: G-561, G-562, G-563, G-564, G-565, G-568 (decision),
G-573 (decision), G-575, G-577; G-578 sized (build in MW-10). Narrowed: G-566 (native faded physics only). New:
G-579 (story progression across slots: EA's in household slots vs the far model), G-580 (one random stream:
distribution-equal household results). Both decided by Rodney 2026-11-27 and closed with G-584 (cap 8). Sim-only
tier (§2.5): G-581 (in-process memory a dropped scene
model frees on the bridge baseline, and the jump wait, measured), G-582 (model bounds source for physics when no
scene model exists; sim readers of the lot active flag), G-583 (effect callbacks and `HasEffectStarted` without a
render model), G-584 (location cap: 8, decided).

## 14. Method

Docs read on their branches with `git show`; facts carried with their source tags. New static checks: the decompile
of the local game copy (never committed) for the rabbit hole enter path, the posture and autonomy gathering;
`GraphicsRules.sgr` lines for draw distance, fog, Sim and tree LOD; a scratch Node script over three EA world files
(lot centres from the lot records, rotation applied) for lot distances; a scratch script for the circle and grid
counts of §4.1. No disassembly was needed beyond what the cited docs verified; no game, CAW or REA session ran.

MW-0 (2026-11-27): Ghidra headless decompiles (s3 `tools/ghidra/DecompileTo.java`, read-only project) and a
capstone call scan of the Steam 1.67 `TS3W.exe` copy in `game-copy/` for the scene cull, the frustum helpers, the
world-lot tree insert, the audio drop compare and the native road search; the script decompile for the leakage
census, built on s3 docs/356's site list (one agent pass); EA 1.69 not checked. Nothing EA or decompiled is
committed.
