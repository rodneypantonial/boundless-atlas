# 071. Layered tile page-out (2026-12-04)

Status: **design, inferred, not built, not run.** Decided by Rodney 2026-12-04.

## Idea

Pages out a tile in three layers, so the tile layer only handles what the two layers below it cannot. Page-in runs in reverse: tile first, then lots, then Sims.

1. **Sims to far-Sim state.** Every non-household Sim in the tile is de-instantiated. No routes, interactions or script references stay in the tile. Until far-Sim (Dalexlol FX) lands, this layer uses the sim-blocked unload stub (see "Sim-blocked unload").
2. **Lots to cloud.** Each lot is paged out under fog ("re-cloud on demand", see below). Only the lot shell stays.
3. **Tile.** Pages out only world-level holders:
   - terrain tables (docs/044)
   - the road and sidewalk route graph (docs/064)
   - off-lot world objects (lamps, trees, fishing spots, spawners). Clouding does not cover these, so they need their own holder handling: a "street cloud"
   - effects
   - lot shells in the world-lot tree
   - fog

A tile pages out only when it is inactive: no household or selected Sims, no uncloudable lots. Non-household Sims never keep a tile active (see "Sim-blocked unload").

## Why

Most holder kinds, and most of the risk (docs/070), sit in lot objects and Sims. Clouding and far-Sim are built and tested on ordinary worlds in sims3-modernization, with wide player testing. Atlas then needs its own code only for terrain, off-lot objects and lot shells. Each layer keeps its own self-check and live proof line.

## Rules

- **Household and selected Sims:** a household or selected Sim in the tile, or entering it, keeps the tile active. A Sim of unknown scope counts as household.
- **Never re-cloud** household lots, the active lot, lots near household or selected Sims, lots with Sims, objects in use or open interactions.
- A re-clouded lot keeps its current state, not the world file, so its page file is save data. Nothing goes inside the `.sims3` file.
- No refusal stopgaps: every holder kind gets handled (docs/070).

## Sim-blocked unload (design rule, Rodney 2026-12-05)

This is the design for all clouding and other unloading plans for Atlas preparation: if Sims make an unload wait, do it this way.

- Every unload or page-out path (lot cloud, re-cloud, street cloud, layered tile page-out, Atlas paging) never waits on non-household Sims.
- **Unseen Sim:** de-instantiate it. Keep its SimDescription and household.
- **Seen Sim:** cancel its action, route it off-screen, de-instantiate it once unseen. Ceiling: if it cannot leave the screen, use EA's own fade-out/leave path. Never pop it out in view.
- The area unloads at once; it does not wait for the Sim.
- **Destination rule:** before such a Sim instantiates for, or routes into, the area, the area pages in.
- Household and selected Sims are never touched. Unknown scope counts as household.
- This is a stub until far-Sim (Dalexlol FX) replaces it. It lives in one shared module in Modernization (`UnloadDesim`, docs/370 section 42 there), which Atlas calls. Atlas does not carry its own copy.

## Re-cloud on demand

Clouded load also works in reverse: a loaded lot can be paged back out under fog (memory tight, household far away, or a test asks), and pages in again on approach like a born-clouded lot. It reuses the P1 page-out code (docs/007, docs/020, docs/023), not a second copy. It ships behind a default-off switch until the round trip (re-cloud, page in, census equal) and save/reload both pass.

## Order of work

1. Save data-loss fix.
2. Re-cloud on demand.
3. Far-Sim (FX).
4. Layered tile page-out.

**Interim rule:** until far-Sim lands, layer 1 uses the sim-blocked unload stub below. "A tile pages out only when no Sims are in it" no longer applies.

## Claims

- Inferred: the three layers cover all holder kinds of docs/070 except the world-level ones listed in layer 3. Check against docs/070 before building.
- Inferred: off-lot world objects need a street cloud. Not yet counted or measured.
