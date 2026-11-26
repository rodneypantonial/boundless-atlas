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
it; **[community]** = player or modder report. Claims V-049-n / I-049-n (§12); gaps G-560..G-576 (§13, docs/030).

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
- **New hard-stop candidates, all static first** (§10): render isolation of non-camera slots (EA's far clip is
  3000 m on every setting, so a camera in one slot can see the others; no EA per-region render mask exists),
  **cross-slot leakage** (lots and objects of other slots exist in the EA world at meaningless distances, so any
  world-wide script or native search can pick them), and the EA world-lot routing trees, which permute only at
  2048 m depth today.
- **Tiers** (§2), each from EA numbers: **none** (Sim inside a rabbit hole: faded, parked at the rabbit hole
  object's position, dynamic footprint off; a lot-sized pocket, not a window); **512 m** (household Sims staying
  on one lot: lot <= 64 m plus EA's visitor spawn reach of 30-200 m); **1024 m** (short trips: home -> nearest
  community lot p90 238-617 m in three EA worlds); **2048 m+** (the camera window: far-Sim live radius 300-450 m
  plus 175 m ring plus the 350 m zoom, and the all-trips p90 690-900 m). 512 m is enough **only** for on-lot
  stays, and its edge costs a household Sim a grow-before-plan wait when a trip starts (§2.4): use it under
  memory pressure, not as the default.
- **Circle of 64 m squares: yes, for content only** (§4). It keeps 79-81% of a square's content (18.8-22.2% saved
  at 512-4096 m), has 29-30% fewer edge squares, and nothing in EA assumes square or contiguous lot sets (lot
  hash, lot scoring, autonomy and far-Sim reach are all per lot or radial). Terrain stays on 256 m cells and
  routing on 512 m tiles, the slot stays square. The hitch per step does not shrink (the atom is one lot, sliced
  by loader A), but small squares cut the per-step burst and the overshoot, and let loading follow a Sim's route
  corridor first.
- **6th split** (§6.5): recommended **merge the two nearest locations when the merged window fits one tier
  (<= 2048 m), else a world switch with EA's loading screen for the selected Sim's group (docs/022 switch
  mode).** Refusing the trip with EA's route-fail is out: it fakes a failure for a household Sim. **Rodney's
  decision.**
- **Memory** (§9): at the docs/039 content budget middle (~690 MB) five windows fit as 2048 + 4 x 1024 only at the
  low-to-middle end of the rates; at the high end the controller drops secondaries to 512. At the floor's high
  end (budget ~260 MB) one or two windows fit. The floor is the deciding number and it is unmeasured.
- **Confidence: medium-low** for the whole; medium for the slot geometry and tiers (built on verified numbers),
  low for render isolation and leakage (not yet read). **Packages** (§11): MW-0..MW-10, **41-71 h** plus 9-11
  game jobs, after the dependencies.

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
Physics while faded is not read (G-566).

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
`mwGrowWaitMs` with a household share. Whether a wait of seconds is acceptable is **Rodney's call** (G-568); the
alternative is no 512 tier for locations with household Sims that are awake and not on a fixed schedule.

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
| Physics | shapes collide only when they overlap; long raycasts (camera collision, line of sight) could hit another slot | guard 256 m plus a raycast length check (G-565) | inferred |
| Audio | listener at the camera; emitters in other slots | mute audio components outside the camera slot (G-564) | inferred |
| Render, LOD | far clip 3000 m on every setting (fact 9): a camera at a slot edge sees content 256 m away | **render isolation** (§3.4); fog alone would need fog end < 256 m | verified clip, design inferred |
| Lot scoring | every lot scored by camera distance (fact 12): lots of a neighbouring slot can take `Max Active Lots` from far lots of the camera slot | score lots outside the camera slot as unreachable (I-patch on the distance `0xC62D80`, G-570) | verified site s3 |
| Spatial and world-wide queries | lots and objects of other slots exist in EA's lists with EA distances that mean nothing | **leakage census** (§3.5) | inferred, open |
| Camera | target clamp to world bounds inset 50 m (fact 11) | clamp to the camera slot's live rectangle instead (same site `0x978CA7`, G-571) | verified site |

### 3.3 Each window follows its own Sims

A window's centre moves by whole 256 m cells (terrain) and, for routing, by 512 m tile steps, with a margin of at
least one cell before a slide (the single-window trigger of docs/022 §8.1, 768 m from an edge with 512 m
hysteresis, scales with the tier: trigger at one cell inside the content edge, hysteresis one cell). A slide moves
only the slot's rectangle: a **masked slide** (§6.1). This relaxes H-2 for secondary windows: a household Sim
leaving its window moves that window when every household Sim of the location stays inside the new position;
otherwise the location splits (§6.2). H-2 holds as written for the case where no split is possible (6th split,
§6.5).

### 3.4 Render isolation

Only the camera slot is drawn. Pieces [inferred; static read G-561]: lots outside the camera slot never active (the
lot scoring patch above) and their imposters vetoed at the show path `0xAD9F80` (the veto docs/021 §9 names for the
imposter pager); terrain cell scene models of other slots taken out of the renderer (registered through
`0x6E84B0` -> `0x6E6480`, V-022-73: an unregister path is needed); object and Sim scene models of other slots culled
by a slot test at the scene cull (site not located). The camera slot's horizon is its own stand-ins (docs/041),
whose geometry runs kilometres past its edge, over other slots' areas, so those areas must not draw at all (G-575).
Apex's bridge path-traces only submitted draws [inferred]; anything culled before submission is absent from its
scene. Apex owns the renderer; a proposal with proof if a bridge-side mask is needed.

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
Static work: a census like s3 docs/141 (648 route callers through 47 funnels) over distance and nearest calls on
world-wide lists, plus the native off-screen searches (G-562).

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
by a rect mask yet: the world-lot routing trees, which permute child pointers at the 2048 m depth (docs/022 §8.2),
so a 256 m masked step needs the deeper levels (G-563); and R-7 / R-8 site H, which subtracts one global terrain
shift: it becomes a per-cell lookup (R-7 already keeps a per-cell side table) [inferred].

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

### 6.5 The 6th split

Options, applied when a 6th location would form or when the required tiers do not fit the budget:

| Option | Household rule | Cost | Verdict |
|---|---|---|---|
| (b) merge the two nearest locations into one window | exact if the merged window fits a tier (<= 2048 m): it is just a bigger window | memory of a larger window; impossible when the two are far apart | **first choice when it fits** |
| (a) world switch with EA's loading screen for the selected Sim's group (docs/022 switch mode: the other groups freeze with their regions as EA freezes a household at home during travel) | EA precedent (travel freeze, docs/022 §6) | a loading screen; held Sims do not advance until return | **fallback** |
| (c) refuse the trip with EA's route-fail | a fake failure caused by us for a household Sim: breaks "never faked" | none | **out** |
| (d) a 6th slot (geometry allows: 2048 + 5 x 512 = 126 cells) | exact | over Rodney's cap of 5 | not without Rodney |

**Recommendation: (b), else (a). Rodney's decision** (G-573). The trigger is a household Sim's plan that would
leave its window with no merge possible; the leg driver asks the policy before the first leg.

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
- **Leakage** (§3.5) is the open risk to the proof: until the census is done, "vanilla inside the window" holds
  only for decisions that do not read world-wide lists.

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

At the floor's low end (B 1,112 MB) all five fit at 1024 with room for one 2048 secondary. At its high end (B 262 MB)
one camera window at 2048 plus pockets is the honest capacity. The floor (G-002, G-560) decides.

## 10. Hard stops and unknowns

| # | Candidate | Kills | Chance | What resolves it | Tag |
|---|---|---|---|---|---|
| HS-MW-1 | 8192 m EA world: no thin load has passed (G-002, crash `0xC2C1B5`), floor +233-607 MB unmeasured | the whole design (Q needs an 8192 m world) | medium | docs/008 P0 thin load with `[MemDiag]`; filler terrain in [0, 4096) measured separately (G-560) | inferred |
| HS-MW-2 | one-way slides refused until a strip builder exists | every resize, slide, cut | certain today | R-9 (in progress on `feature/rebase-terrain-slide-1127`) | verified 022 |
| HS-MW-3 | render isolation: no per-region render mask in EA; far clip 3000 m | packing (without isolation the guard must exceed the fog end, and Q holds two windows at most) | medium | static read of the scene cull, terrain cell unregister, imposter veto (G-561) | verified clip, rest inferred |
| HS-MW-4 | cross-slot leakage in world-wide searches | household vanilla equality | medium | census of distance / nearest calls on world-wide lists and native off-screen searches (G-562) | inferred |
| HS-MW-5 | world-lot routing trees permute only at 2048 m depth | 256 m masked steps | low-medium | static read of the world-lot tree levels below 2048 m (G-563) | verified 022 row, depth inferred |
| HS-MW-6 | grow-before-plan wait at the 512 tier | the 512 tier for awake household Sims | design rule | Rodney's call; measure page-in (docs/023 timers, G-034) | inferred |
| - | audio of other slots | polish | low | mute outside the camera slot (G-564) | inferred |
| - | long physics raycasts across slots | rare wrong hits | low | raycast length census (G-565) | inferred |
| - | rabbit-hole Sim physics and exit placement | pocket size | low | read `ExitRabbitHole` placement and the faded Sim's physics (G-566) | verified entry |
| - | Apex memory numbers | controller accuracy | low | ask Apex (G-567) | - |
| - | shrink never returns address space | controller model | known | stress run of grow / shrink cycles (G-572) | verified mechanism 039 |

## 11. Packages

Wall-clock for Claude with agents. Game jobs on Apex + bridge, one at a time, on Atlas generated test worlds (no
realistic big-world judgments). All after HS-MW-1 and HS-MW-2 clear, except the static ones.

| Package | Work | Hours | Game jobs |
|---|---|---|---|
| MW-0 | static: leakage census (§3.5), render isolation sites (§3.4), world-lot tree depth, lot scoring and camera clamp I-patch shapes | 4-7 | 0 |
| MW-1 | slot packer on the 16 x 16 cell grid, guard rules, re-pack by moves; offline self-check (random splits and merges never overlap, never leave Q) | 3-5 | 0 |
| MW-2 | masked slide: rect test in every pass, sub-grid rotation for terrain, chunks, G, paint; per-cell site H; self-check against the whole-world slide on a full-Q rect | 8-14 | 1 (round trip, hashes) |
| MW-3 | location tracker (managed): household scope incl. pets, babies, toddlers, unknown = household; clustering; rabbit-hole and empty-home pockets; tier rules and dwell | 4-7 | 1 |
| MW-4 | content pager per 64 m square: square map of lots and world-lot objects, disc union, hysteresis, corridor order, loader A budget | 5-8 | 1 |
| MW-5 | budget controller: inputs, high-water model, sizing order, rate limits, fog and ring follow | 3-5 | 1 (grow / shrink stress) |
| MW-6 | render isolation build (from MW-0): lot scoring, imposter veto, cell model unregister, scene cull, camera clamp per slot, camera cut | 5-9 | 2 |
| MW-7 | split cut and merge with routes and the leg driver; seam restore only within a slot | 5-9 | 2 |
| MW-8 | sidecar `slots`, load rebuild, damaged-session rule | 2-4 | 1 |
| MW-9 | 6th-split policy (after Rodney decides) and counters (`mwSplits`, `mwMerges`, `mwCutVetoed`, `mwGrowWaitMs`, `mw6thSwitch`) | 1-2 | 0 |
| MW-10 | leakage fixes from MW-0 (size unknown until the census; 1 h is the floor) | 1+ | 0-1 |
| **total** | | **41-71** (MW-10 open-ended) | **9-11** |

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
- I-049-4 Render isolation needs lot scoring, imposter, terrain cell and scene cull pieces; EA has no region mask.
- I-049-5 Content of a 64 m square circle is 78-81% of the square's; the peak hitch is set by the lot atom, not the
  square size.
- I-049-6 The grow before a household plan at the 512 tier costs 4-35 s of waiting.
- I-049-7 Five windows fit Q's 256 cells as 2048 + 4 x 1024 (181 cells), not as 2048 + 4 x 1536.

## 13. Gaps (registered in docs/030)

G-560..G-576: 8192 floor with filler terrain; render isolation sites; leakage census; world-lot tree depth; audio
of other slots; long raycasts; rabbit-hole physics and exit; Apex memory numbers; 512 grow wait; world-lot objects
per square; lot scoring I-patch; camera clamp per slot and cut; high-water shrink model; 6th-split decision; sidecar
`slots` and fallback; stand-in horizon over other slots; tile clipping for guard fit (a 512 m tile entered only in
part, the rest stashed as seam links, if snapped centres prove too coarse).

## 14. Method

Docs read on their branches with `git show`; facts carried with their source tags. New static checks: the decompile
of the local game copy (never committed) for the rabbit hole enter path, the posture and autonomy gathering;
`GraphicsRules.sgr` lines for draw distance, fog, Sim and tree LOD; a scratch Node script over three EA world files
(lot centres from the lot records, rotation applied) for lot distances; a scratch script for the circle and grid
counts of §4.1. No disassembly was needed beyond what the cited docs verified; no game, CAW or REA session ran.
