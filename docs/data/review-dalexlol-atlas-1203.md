# Review: Atlas PRs #4 (seam roads), #5 (pixels PX-1..PX-4), #6 (grid stitcher) — 2026-12-03

Static review against our designs (docs/029 rings/fog, 022 rebase, 045 far-desc, 011 stream-only-heavy, 007/036
paged and born lots, 019 regions, 060 far machine, 046/064 routing). Base: `main` at `bb5ae7f`. No game or CAW run.
Offline checks run for this review: `seam-roads.ts --self-check` PASS; `stitch-grid-test.ts --count 20 --seed 7`
PASS 238/238; `--mutants` 8/8 caught; `test-pixels\build.cmd` PASS 60; `native\atlas\build.cmd` (/W4 /WX) builds;
`selfcheck-standdown-check.ts` PASS 10 sites.
Tags: **[verified code]** read in the merged code; **[inferred]** reasoned, needs a game job or a doc check.

Fix pushed: branch `review/dalexlol-atlas-1203` (no PR), one commit: see A-M5.

## Findings

### Blockers

None for the merged state: every `[Pixels]` switch is 0, seam-roads and the grid stitcher are offline tools, and
the pixel boot self-check fails closed (a FAIL turns every Pixels switch off). The majors below block turning
`[Pixels] Fill` on, or building PX-5, or a CAW run of seam roads.

### Majors

**A-M1. The fill loads every born lot within 2048 m and keeps them: conflicts with docs/011 / docs/036 / docs/012.**
[verified code] `PxFillBegin` sets the reach to `D1Rings x SquareM` = 2048 m when `FillM=0`
(`native/atlas/rings.cpp:718`). `AtlasBornPending` hands over every lot in born's set (`born.inl`, the
`g_set` copy), and `Born.Tick` pages them in at `FillLots`/s (`mods/atlas/src/Born.cs:229-238`). Born today pages a
lot in only within `FarM=250` m of the camera or a household Sim (`atlas.ini:34`). So after every map close the fill
loads the lots born deliberately left empty, in 64 x the area, and G-066-7 says nothing demotes them (the 512 m
square budget is not built). At 8192 m this is the docs/012 resident set (one to two towns) being filled to 2 km
around the camera on every map toggle.
*Change:* fill reach = the reach born would use anyway (`FarM` + one pixel), not the fog end. Fill only reorders
work born would do; it never widens the loaded set. A wider reach waits for the 512 m square budget (demotion) and
a memory gate.

**A-M2. Fog after a map close drops to ~0-256 m for up to 120 s on every toggle.** [verified code, effect inferred]
`PxLoadedRings` stops at the first ring with any pending lot (`pixelcore.h:247-255`), and `PxFogTarget` turns that
into the fog end (`:258-262`). In normal play the nearest pending born lot is about `FarM` away (everything nearer
is already loaded), so the loaded radius is ~4 rings → fog end 256 m, start `max(0, 256-512)` = 0
(`pixelcore.h:291-292`). It moves inward at once (`PxFogStep`). It then climbs only as fast as every born lot
inside 32 rings loads at 1 lot/s. The synthetic replay in docs/066 §7.4 already has 123 pending lots, which is
more than `FillMaxS=120` at 1 lot/s. Then `gave up` snaps the fog back to 2048 m. Today, without Fill, the fog
stays at the docs/029 pair.
Two more causes of a stuck ring: a backed-off lot (5 s doubling to 5 min, `Born.cs:248`) stays in `pend`, so its
ring never completes; and more than 8 backed-off lots at the head stop the fill (`skip < 8`, `Born.cs:229`).
*Change:* (a) count a lot as pending for the fog only if born would load it now (inside reach, not backed off);
(b) put a floor under the fog: never nearer than the docs/029 start unless the camera's own pixel is pending;
(c) measure the fog from where the camera is (eye vs target). EA's fog distance is presumably from the eye
[inferred], while the rings are around the target pixel. At a normal zoom-out (eye 50-200 m from the target), a
64-256 m end fogs the target itself.

**A-M3. R0 is a Chebyshev square (≥384 m, up to ~630 m diagonal) and born loads by Euclidean 250 m: PX-5 would
make Sims Live on lots that are still empty.** [verified code for both metrics; effect inferred]
`PxTierOf` (`pixelcore.h:108`) and `PagedLots` `Dist(...) < s.Far`. When PX-5 maps R0 to Live, a far Sim 300-600 m
from the viewer goes live and can route onto, or stand on, a born lot that has not paged in.
*Change (before PX-5):* R0 ⊆ the born-loaded set. Either a lot-based R0 (a Sim is Live only if its lot and its
route target are loaded), or R0 ≤ `FarM` with the R1 band covering the rest. State in docs/066 §3 which one wins.

**A-M4. Ring viewer points miss route destinations and window shifts.** [verified code, inferred effect]
Viewer points are current positions only (`Rings.cs` `PagerUpdate`, `IcViewer`). (1) A household Sim heading 1 km
away: the destination's NPCs stay R2/R3 until the household Sim arrives, then go live in view. That breaks our
"go-live unseen only" rule. docs/066 §3 relies on the docs/050 predictor and docs/046 H-2, but the ring evaluator
does not read either. *Change:* feed the routing target (and the H-2 window hold) as viewer points, or pin its
pixels to R1 at least. (2) docs/022 Window mode (and docs/049 windows) shifts every position by 2048 m. The pixel
table is built once at world load from absolute metres and lot ids (`IcPxBuild`), with no rebase hook. *Change:*
rebuild the table and clear tiers/seen/fill on a rebase (or key pixels on region + local coords); add to G-066.

**A-M5 (fixed on the review branch). A fault in `PxCommit` mid-fill left the fog at the fill's near pair for the
whole session.** [verified code] The handler at `rings.cpp:855` set `g_pxLive = false` only. `g_wantS/E` kept
the fill values, and `FogTick` keeps writing them. The `FillMaxS` give-up lives inside `PxCommit`, which no longer
runs. *Fix:* the handler also sets `g_fill.on = 0` and puts `g_wantS/E` back to the docs/029 pair. Default off
(only reachable with `[Pixels] Fill=1` and `[Rings] Fog=1`); builds clean with /W4 /WX; pixel self-check PASS.

**A-M6. Seam roads drop bridges without a connectivity check, and L1 makes cross-world travel boat-only.**
[verified code] R1 leaves out every bridge chain with a knot over water (`tools/seam-roads.ts:34`, `:324`). No
before/after reachability check exists (no component count in the plan or report). A source-world island or river
district reached only by a bridge loses car access, silently except for a `skipped` count. L1 ranks layouts by
water seams (`:23`). On the six local worlds every top layout has 0 land seams (docs/065 §6.3), so S2/S4 make
nothing and cross-world travel rests on Island Paradise boats and the water taxi ([community], `:24`, not checked
in game). That makes IP a hard dependency for Atlas travel, and the docs/046 long-route planner and docs/064 baked
graph need boat edges.
*Change:* (a) the plan computes road-graph components per source world before and after the re-lay, and fails
the job (exit non-zero) when a component with lots loses its road link, unless `--allow-split` is given;
(b) the report states the cross-world modes per seam pair (road / walk / boat-only), and docs/065 §2.4 lists IP as
required for a water-only set; (c) a game job checks that a Sim without a boat can cross worlds before L1 is the
default.

### Minors

- **A-m1. Two map-view detectors.** PX-4 polls `CameraController.IsMapViewModeEnabled()` every tick
  (`Rings.MapViewEdge`). The docs/029 pager reason `kMapView` comes from its own 30-tick update. They can disagree
  for up to 30 ticks. That is harmless today (the hold is stricter). One source would be cleaner: the pager reason
  reads the PX-4 flag.
- **A-m2. Three hold mechanisms for born work:** PX-4 `PxAsk`, docs/050 `Predict.Allowed()` (pause, F12), and
  born's own edit-town/build `PageAll`. The fill is speculative work but does not check `Predict.Allowed()`, so
  it may page in while paused [inferred: depends on Born.Tick running while paused]. Our pause/CAS gating rule:
  no sim-state work while paused. *Change:* `IcPxFillLots` returns 0 when paused, or Born asks `Predict.Allowed()`
  before the fill loop.
- **A-m3. A lot's tier is its centre pixel only** (`PxLotPixel`). docs/066 §0 says "the nearest tier of any pixel
  it covers". Fix one or the other before PX-5 (a 64 m lot spans up to 4 pixels).
- **A-m4. Ring update cost at 8192 m:** 16,384 pixels x up to 64 viewers ≈ 1 M distance ops every 30 ticks on the
  sim thread (`PxRingsUpdate`, the `shortcut:` note). Measure it in the first 8192 job, or do the two-pass distance
  transform now (it is ~20 lines). Table memory is fine: under 200 KB in all at 8192 m (table, tiers, seen, pend).
- **A-m5. R1 "alarms held"** (docs/066 §3, docs/060 §1.2) needs catch-up on wake. Our far-model rule: far timers
  are computed, never frozen. Say in docs/066 that waking from Parked replays held alarms by elapsed time.
- **A-m6. Sea padding.** A 3 x 2 grid pads to 3 x 3 (33% sea); 1 x 2 pads to 2 x 2 (50%). EA's terrain, water and
  routing arrays scale with the square side, not the land. Note the memory cost in docs/065 §6.6, and say whether
  the terrain pager (docs/044) skips sea-only tiles.
- **A-m7. 6144 m worlds** (3 x 2 with World8192): docs/026 patches were designed around 8192; a non-power-of-two
  side (384 x 384 paint tiles, 192 routing chunks) needs an explicit check in the World8192 self-check before a run.
- **A-m8. Save identity of a stitched set.** The layout is deterministic per seed, but nothing ties a save to the
  layout file. Re-stitching with another layout or world list after a save exists moves lots under the save.
  *Change:* write a layout hash into the world (or the sidecar manifest), and refuse or warn on mismatch at load
  (docs/022 manifest check already has the pattern).
- **A-m9. `PxFillTick` treats viewer 0 as the camera** (`rings.cpp:735`, comment in `Rings.cs`). If the camera
  target read fails and is skipped, a household Sim becomes the "camera". Add a flag, or have `Begin` reserve
  slot 0.

### Checked and fine

- Household / selected / unknown scope: viewer pixels are R0 by construction; viewer-list overflow → every pixel R0
  (never a partial demotion); born's household reasons run before `camera near`, so neither the PX-4 hold nor the
  fill delays a household page-in (`Born.cs:214-221`). The fill's TTV-0 head includes every viewer pixel.
- Fail closed: boot self-check FAIL → Pixels off, rest of rings unaffected; build/commit faults → Pixels off
  (fog now restored too, A-M5); table bounds guarded; out of memory ends the fill with the fog restored.
- Determinism: layout search is seeded and verified; ring rating is a pure function of viewer pixels + previous tier.
- Lot ids: repeats are refused (Q-065-4); every lot in exactly one slot (invariant loop).
- Fog writes: `FogTick` now tells our own moves from an EA config re-read (`g_fog.last`), and restore compares
  with our last write. Correct.

## Questions / changes for Dalexlol (ready to post)

1. Fill reach: can `FillM=0` mean born's `FarM` + one pixel instead of the fog end, so the fill only reorders
   what born would load anyway (A-M1)? A wider reach waits for the 512 m square budget.
2. Fog: only lots born would load now (inside reach, not backed off) should count as pending; a floor at the docs/029
   start unless the camera pixel itself is pending; is EA's fog measured from the eye? (A-M2)
3. Before PX-5: which wins, R0 ⊆ born-loaded lots, or a lot-based Live test (Sim's lot and route target loaded)?
   (A-M3)
4. Can the ring viewer set include household route targets and the H-2 window hold (A-M4.1)? How does the
   pixel table follow a docs/022/049 window shift (A-M4.2)?
5. Please review the one-line fault fix on `review/dalexlol-atlas-1203` (A-M5) and take it into your next PR.
6. seam-roads: add a per-world road connectivity check before/after the re-lay that fails the job on a lost link
   (A-M6a), and report per seam pair whether it is road, walk or boat-only (A-M6b). Is IP a hard requirement
   for water-only sets?
7. Gate the fill on pause (`Predict.Allowed()`), as the speculative queue is (A-m2).
8. Write a layout hash into the world or the sidecar and check it at load (A-m8).
9. docs/066: say that Parked wakes by replaying held alarms by elapsed time (A-m5), and fix the "nearest tier of
   any pixel it covers" text, or the code (A-m3).
