# 057. Houseboats crossing windows and tiles of a large Atlas world (2026-11-27)

Rodney's question: how does an Island Paradise houseboat cross between windows or tiles of a large Atlas world, and
does it need a temporary transit tile or frame that owns its coordinates while it crosses?

Static design work only: no game run, no CAW run, no build. Read for this pass: the Steam 1.67 script decompile
(`Sims3GameplaySystems`, `ScriptCore`, `SimIFace`; local only, never committed, methods named and paraphrased) and
`TS3W.exe` Steam 1.67 (`game-copy/bin/TS3W.exe`) decompiled with Ghidra headless (`tools/ghidra/DecompileTo.java`
in sims3-modernization) at `0x792CA0`, `0xC6ACB0`, `0x7888B0`, `0xAB9C40`, `0xAB33F0`, `0xC671E0`, `0x831710`.
Prior art read: sims3-modernization ("s3") docs/100 §8 (houseboat lots in routing), docs/248 §10 (unseen boat starts,
measured lot vs hull positions), docs/853 (gangway rescue), ledger I-100-8 / I-100-12 / I-114-9 / I-459-1..4; Atlas
docs/002, 006, 013 §6, 016, 020, 022 §8, 042, 046, 049. Sea windowing is designed on another branch; this doc assumes
sea tiles get windowed and builds nothing of it. EA 1.69 ignored.

Tags: **[verified]** read in the disassembly or the decompile in this pass; **[verified s3 NN]** verified in that s3
doc, not re-read; **[measured s3 NN]** measured in a game run there; **[inferred]** reasoned, with the check that
settles it. Claims V-057-n / I-057-n in §8; gaps G-670..G-679 (§9, docs/030).

## 0. Verdict

- **EA already has the transit frame.** A houseboat is two things: the **hull** (`Houseboat`, a routing game object
  on the sea) and the **houseboat lot** (deck, cabin, every object and Sim on board). The lot is created once in a
  reserved **strip past the world's far z edge** (`WM+0xC0` + 8 m, 72 m slots, `WM+0xC4` = 2048 m deep) and **never
  moves** [verified]. The hull is translated every sim tick by EA's route follower like a car or paddle boat; the lot
  only stores a boat-relative offset (`Lot+0x470..+0x48C`) and its **display transform is composed on demand** from
  the hull's transform (`0xAB33F0`) [verified]. Sims cross between the two frames through the jig portal by an
  explicit position map (`HouseboatJig` portal start) [verified]. So the lot keeps its own origin and only its world
  offset (= the hull) changes: exactly the transit frame Rodney asks about, built by EA. **No new transit tile.**
- **Teleport or sail?** Sail. An existing boat is never teleported between docks in vanilla: a port change is
  `LeavePort` + `SetPortGangway` + `ReturnToPort`, two planned boat routes [verified]. EA's only hull teleports are
  creation at a gangway (`Gangway.CreateAndDockHouseboat`) and the cheat `DEBUG_Teleport` [verified]; both prove a
  hull `SetPosition` alone is enough, since the lot follows through the display transform.
- **So a seam crossing moves one world object (the hull) plus its route in flight**, which the existing rebase
  object, model, route and footprint passes already cover (docs/022 §8.2). The strip is outside the window box
  [4096, 8192), so the rebase window test already leaves houseboat lots, deck Sims and deck objects alone
  [verified code; behaviour inferred until a run].
- **The real work is elsewhere (four holes):**
  1. **Position tests read the strip, not the boat.** A household Sim on a houseboat has its `Position` in the strip
     (z ~2060 in Isla Paradiso [measured s3 248]). Atlas's household guards (slide check `Rebase.cs:325`, the
     household walk `Rebase.cs:575`, predictive viewers `Predict.cs:134`, rings viewers `Rings.cs:199-202`, paging
     distance tests `PagedLots.cs:533 / 542 / 1020`) read raw `s.Position` [verified]. Today a household-occupied
     hull in the dropped column passes the slide check [inferred]. Every such test needs the shown position (HB-0).
  2. **The hull has no scope of its own.** It is not a Sim; Atlas's household predicates never see it. Its scope is
     its lot's household, its driver and everyone on board (HB-1).
  3. **The strip in an 8192 m world** sits at z [8200, 10240): past the physics root (8192 with `[World8192]
     PhysicsRoot=1`, so deck shapes would be dropped [inferred]) and 8 m from the top slot row of docs/049's Q
     (radial queries leak, [inferred]). Fix: `PhysicsRootM=16384` when houseboats exist, and a content-free top
     cell row in Q (HB-2).
  4. **Port lots can be paged** while a houseboat is docked to their gangway; the hull's `mPortGangwayId` then
     points at nothing (HB-5).
- **Recommendation by case** (§5): (a) household boat: the **window follows the hull's shown position** and slides
  ahead of it; a route past the window holds it (H-2) or takes the world switch; never a teleport, fake or skip.
  (b) seen NPC boat: **EA sails it, exact**; it leaves the window only by becoming unseen. (c) unseen NPC boat:
  **dock-to-dock with EA's own create-and-dock primitive** at a computed arrival time (far model), lot untouched.
- **Packages** (§6): HB-0..HB-6, **11-18 h** plus 5-6 game jobs (HB-0..HB-2 built offline 2026-11-27, §6.1), after sea windowing for HB-3 and the far model hooks
  for HB-4. **Confidence: medium-high** for the mechanism (every holder read), **medium** for the 8192 strip items
  (physics drop and query leak are inferred), **medium-low** for HB-4 timing (no measured boat speeds).

## 1. How EA moves a houseboat

### 1.1 Managed side [verified, decompile; paths under `Sims3GameplaySystems/`]

| Step | Where | What it does |
|---|---|---|
| Startup | `Objects.Island/Houseboat.cs:1325-1334` | adds `BoatRoutingComponent`, the portal component, the NPC move-port alarm, listeners, idle |
| Lot attach | `Houseboat.cs:1884-1900`, `1932-1936`; `Core/Lot.cs:9544-9549` | `World.CreateHouseboatLot(w, h)` once; `Lot.ParentToHouseboat` stores the hull id in `mSavedData.mHouseboatParent` and calls `World.ParentLotToHouseboat` |
| Load | `Lot.cs:3980-3983`; `Houseboat.cs:1414-1431` | the lot re-parents from saved data; the hull re-finds its lot and gangway by id, then `DockedStatusFixup` |
| Docked test | `Houseboat.cs:1433-1448` | Docked when the hull stands within 1e-5 m² (about 3 mm) of the gangway's docking slot |
| Sail | `Houseboat.cs:1532-1610` | `RouteToRadialRange` / `RouteToSlot` plan a boat route (`DisablePlanningOnLand`), `DoRoute` sets `mDriver`, `mCurrentRoute` (field `:1203`), status Routing, then StationaryAtSea |
| Footprint | `Routing/BoatFollowSubPathRouteAction.cs:49, 57`; `Objects.Vehicles/BoatRoutingComponent.cs:104-131` | the dynamic footprint is off while a sub-path runs and on again after; `ForceUpdateDynamicFootprint` toggles it to rebuild |
| Leave / return | `Houseboat.cs:1663-1757` | gangway docking footprint on, route off the lead slot or backwards onto the docking slot, `SetDocked`, footprint off |
| Autopilot | `Houseboat.cs:147-160`, `1759-1827` | queued routes (max 8); `AutopilotRouteToDestination` holds a world `Vector3` destination |
| NPC port move | `Houseboat.cs:2168-2210`; `Objects.Island/Helm.cs` MoveToPort run (about `:545-549`), `:1548` | daily 15 % (`:1242`, 8-20 h) for a non-active household with an adult on board: pick a random valid port, `LeavePort`, `SetPortGangway`, push `ReturnToPort` (sails) |
| Teleports | `Objects.Island/Gangway.cs:170-186` (`SetPosition` `:181`); `Houseboat.cs:889-925` (cheat) | creation at a gangway, `TeleportHouseboat` cheat: hull `SetPosition` only |
| Frame map | `World.GetWorldToHouseboatDisplayPosition` and the reverse (`ScriptCore/World.cs:1226-1256`) | used by `Lot.DisplayPosition` (`Lot.cs:1366-1376`), camera (`Core/Camera.cs:1221`), jig portal (`Objects.Island/HouseboatJig.cs:67-103`), boarding routes (`Actors/SimRoutingComponent.cs:2525, 2575`), fishing, fire, time portal |

The jig portal moves a crossing Sim with `SetPosition` / `SetForward` from one frame to the other: deck → world on the
way off, world → deck on the way on (`HouseboatJig.cs:80-99`). A Sim on board therefore stands in the strip, and its
`Position` is a strip point [verified code; z ~2060 measured s3 248 §10].

### 1.2 Native side [verified, this pass]

- **Create** `IC_World_CreateHouseboatLotImpl 0x792CA0`: size clamped to 4..64, slot from `0xC6ACB0`, a 0x4C0-byte lot
  (`0xACEB20`), lot routing built by `RoutingSystem_RebuildLotRouting 0x835110` when `0x628A90` says none exists,
  then `0xC645F0(1, lot+0x154)`. `0xC645F0` is the WM+0x46 setter of V-022-63, so creating a houseboat lot marks EA's
  whole-world routing rebuild pending, which docs/022 R-6 refuses one-way slides on [call verified; flag inferred].
- **Slot** `WorldManager_FindHouseboatLotSlot 0xC6ACB0`: x = `WM+0xB4` + 8 + 72 c, z = `WM+0xC0` + 8 + 72 r, y = sea
  height (`WM+0x60` object `+0x14`) + 3; columns (`WM+0xCC` - 8) / 72; a row stops when its far edge reaches
  `WM+0xC0` + `WM+0xC4`; first slot whose point has no lot (`0xC68990`); at most 256 tries [verified; constants
  verified s3 100]. `WM+0xC4` (2048.0) is written in the World Manager init `0xC671E0` [verified write, `param_1[0x31]`].
- **Parent** `IC_World_ParentLotToHouseboatImpl 0x7888B0` → `Lot_SetHouseboatParent 0xAB9C40`: writes the hull id
  `+0x460 / +0x464`, flag `+0x444`, a rest transform `+0x490..+0x4AC`, the boat-relative transform `+0x470..+0x48C`
  (quaternion, then translation), `+0x448` from `0xAB4590(+0x450)`; for each lot object (`+0x14..+0x18`) with a world
  component (mask `0x11ECF08`) it calls `0xC896C0(flag)`; posts a message object (vtable `0x107E790`) with lot id and
  hull id [verified writes; meaning of `+0x448..+0x45C`, `0xC896C0` and the message inferred].
- **Display** `Lot_GetHouseboatDisplayTransform 0xAB33F0`: if `+0x444` and a hull id, look the hull up in the object
  service (`0x938B50`, `0x939560`), take its transform component, world getter `0x958EE0`, compose with `+0x470..+0x48C`;
  else identity. **Nothing cached** [verified]. The script externs are pure reads [verified s3 459 I-459-2].
- **Hull motion**: the hull is an object in the object service; its transform `+0x20` changes each route update.
  Vehicle and boat bodies read the owner's position every update and store none [verified 022 V-022-43]; which body
  the houseboat gets (paddle boat 0xF0 or simple) is [inferred].

### 1.3 Answer: is the lot translated each frame or teleported?

Neither. **The lot never moves** in routing, physics, lot hash or Sim coordinates; only `Lot+0x470..+0x4AC` is written,
once, at parent time [verified; s3 I-100-8]. **The hull is translated every sim tick** along a planned boat route; it
is teleported only at creation and by the cheat. What looks like a sailing lot is the display transform following
the hull on each read.

## 2. Every hold of the boat position a crossing must keep consistent

"Crossing" = a rebase slide (single window docs/022 §8) or a masked slide / re-home (docs/049) that moves the hull by a
whole number of 256 m cells inside Q. Method letters as docs/022 §8.2 (S shift, P permute, R rebuild, I intercept).

| # | Holder | Lives in | Crossing needs | Covered by | Tag |
|---|---|---|---|---|---|
| 1 | Hull transform (object `+0x20 / +0x28`) | world, in window | S | rebase object pass (parent 0, key in window) | verified 022 |
| 2 | Hull scene model (`+0xB0 / +0xB8`) and frame interpolation | world | S, cut | model pass, frame cut | verified 022 / interp inferred 022 |
| 3 | Hull route in flight (`mCurrentRoute`, native route peer, path nodes x / y / z) | world | S under the routing lock | "finished routes" and "plans in flight" rows | verified 022 |
| 4 | Hull dynamic footprint (stationary or docked only; off while a sub-path runs) | world routing | S or EA's rebuild (`ForceUpdateDynamicFootprint`) | footprint grid P; else HB-3 calls EA's toggle | verified (managed); grid inferred 022 |
| 5 | Hull boat body / steering | none stored | none | - | verified 022 V-022-43; body type inferred |
| 6 | Hull physics shape, if any | physics tree | S + re-insert | physics pass | inferred (shape existence) |
| 7 | Autopilot destinations (`AutopilotRouteToDestination` `Vector3`) | script heap | S | Rd heap walk (in-window value) | field verified; walk coverage inferred |
| 8 | Gangway docking slot (port lot object) | port lot | moves with the port lot | lot / object passes; recomputed from the gangway each read | verified |
| 9 | Docked test (1e-5 m² to the docking slot) | computed | shifts must be exact or < 3 mm | top-binade shifts exact | verified (f32, 022 §8.1) |
| 10 | Lot boat-relative transform `+0x470..+0x48C`, rest `+0x490..+0x4AC` | lot, boat-relative | none | - | verified |
| 11 | Lot display transform (`0xAB33F0`) | computed per read | none | follows the hull | verified |
| 12 | Lot strip slot: corners `+0x134`, bounds `+0x154`, origin `+0x190`, matrices `+0x1B0 / +0x1E0` | strip, z > `WM+0xC0` | must **not** shift | rebase window test (key out of [4096, 8192)) | code verified, behaviour inferred |
| 13 | Deck Sims and objects (transforms in the strip) | strip | must not shift | same window test | inferred (measured strip z, s3 248) |
| 14 | Houseboat lot routing (lot planner entry, lot-local) | strip | none | - | verified s3 98 via 022 |
| 15 | Lot hash index `WM+0x1D8` (16 m cells) over the strip | strip | none (not moved) | - | inferred (deck lookups work in vanilla) |
| 16 | `Lot+0x448..+0x45C` (set at parent time) | lot | none if lot-local; stale in vanilla too if world | - | inferred |
| 17 | Lot object world-component flag (`0xC896C0`) and the parent message | per object | none | - | call verified, meaning inferred |
| 18 | Lot renderer matrices (`LotRenderer+0x1B0 / +0x1F0`) for a houseboat lot | render | follows the display each frame in vanilla sailing | - | inferred |
| 19 | Camera target on a houseboat lot (`Camera.cs:1221`) | camera | camera slots S | camera row | verified 022 |
| 20 | `WM+0xC4` strip depth, `WM+0xC0` far edge | WM | unchanged by slides | bounds row (extent never moves) | verified 022 / 006 |
| 21 | Seasickness alarms, `mSafeToMoveTime` (15 min freeze) | time only | none | - | verified |
| 22 | s3 caches of the display answer (`UbBoatUnseen`, AO rows) | s3 | AO_CUT re-asks per cut | s3 I-459-4 | inferred s3 |
| 23 | **Atlas position tests on Sims** (§0 hole 1) | Atlas script | read the shown position | **HB-0 (new)** | code verified, effect inferred |
| 24 | **Hull scope** | Atlas | lot household + driver + on-board Sims | **HB-1 (new)** | inferred |
| 25 | `WM+0x46` set by houseboat lot creation | WM | slides refused while pending (R-6) | existing refusal | call verified, flag inferred |

## 3. The strip in Atlas worlds

- **2048 m world (vanilla Isla Paradiso):** strip z [2056, 4096); 2048 + 2048 = 4096 = the vanilla physics root
  (`0xFEFBCC`), so the strip just fits [inferred: why EA chose 2048].
- **8192 m world, single or multi window:** `WM+0xC0` = 8192, strip z [8200, 10240) [inferred from `0xC6ACB0`].
  - f32 step there is 2^-10 m (0.98 mm); nothing in the strip is ever shifted, so no rounding [verified f32].
  - **Physics:** `[World8192] PhysicsRoot=1` writes 8192; the physics insert drops shapes outside [0, root]
    (docs/006 row 2), so deck objects would have no shapes [inferred]. `PhysicsRootM=16384` is already allowed by
    `atlas.cpp:90` (power of two, 4096..65536) [verified]. Cost: a deeper loose tree, unmeasured.
  - **Capacity:** (8192 - 8) / 72 = 113 columns x 28 rows, but the 256-try cap bounds a world at 256 houseboat
    lots [inferred from the loop].
  - **Adjacency:** docs/049 puts slots in Q = [4096, 8192)^2; the strip starts 8 m past Q's top edge. In vanilla
    the far z edge is sea; in Atlas it may be land, so a radial query near z 8190 (EA's `Queries.GetObjects` with
    radius >= 10 m) can return deck Sims of strip row 0 [inferred]. Keep the top 256 m cell row of Q free of
    content (it is a guard band, docs/049 §3.2) or verify no query reaches 8 m.
  - **Routing:** the strip lies outside the 8192 m world graph as it lies outside the 2048 m graph in vanilla;
    houseboat lot routing is lot-local [verified s3 100 §8]. The jig portal record's chunk field for a z > 8192 point
    is [inferred] as harmless as in vanilla (z > 2048): settle with HB-2's game job.
- **Paging:** houseboat lots are pinned (docs/013 §6, `PagedLots.cs:529`). The strip is one global, never-windowed
  area shared by all windows; memory is the lots themselves (4-6 per EA world).

## 4. Options

| Option | What it means here | (a) household | (b) seen NPC | (c) unseen NPC |
|---|---|---|---|---|
| Transit frame | boat lot keeps its own origin, only its world offset changes at the seam | **EA's own design (§1)**: nothing to add for the lot; a frame for the hull itself would need routing, physics and the boat graph in a second frame: no | as (a) | as (a) |
| Window follows the boat (rebase shift near the edge) | viewer point = hull's shown position; slide before the edge | **yes**: exact (whole-cell shifts in the top binade), hull, route and footprints already in the slide passes | **no**: the window follows household Sims, not NPCs | no |
| Dock-to-dock teleport | hull `SetPosition` at the new gangway's docking slot + `SetPortGangway` + `SetDocked` at the arrival time | **never** (household rule) | **no** while seen | **yes**: EA's create-and-dock primitive, lot and deck untouched |

## 5. Design per case

### 5.1 (a) Household houseboat sailing across a window seam

Scope: the hull is household scope when its lot's household is the active one, or its driver or any Sim on board is
household, selected or of unknown scope, or the lot has no household (unknown counts as household) (HB-1).

1. **Viewer point = shown position.** For a Sim whose `LotCurrent.IsHouseboatLot()`, use
   `World.GetWorldToHouseboatDisplayPosition(lot, s.Position)` (a pure read, I-459-2); on false, the hull's
   `Position`; never the strip point (HB-0). The window trigger (docs/022 §8.1: 768 m, hysteresis 512 m) and the
   docs/049 location of that household then follow the hull.
2. **Slide while sailing.** The slide runs at its safe point (routing lock, route worker drained) with the hull in the
   window: rows 1-7 shift, the strip stays (rows 10-17), the display follows. Shifts are whole 256 m cells inside Q,
   so the hull's position and path are bit-exact afterwards and the docked test holds [verified f32]. Household
   result = vanilla.
3. **Route past the window.** A household boat route whose goal (a port, an autopilot point) lies outside the live
   window is H-2: the window is held and grown along the route corridor before the plan (the grow-before-plan wait of
   docs/049 §2.4; sea squares are cheap, no lots) so EA's one plan sees the whole sea path; if the corridor does not
   fit the window or the slot area, the docs/049 world switch with EA's loading screen, at departure. Never a fake
   route fail, never legs that EA's plan would not pick.
4. **Refusals.** The slide check refuses while a household-scope hull or its shown position is in the dropped
   column (`household-boat-in-dropped-column`), and while R-6 is pending after a houseboat lot was created (row 25).
5. **Save mid-trip** (G-502): EA saves the hull at its spot and its status; the hull re-plans on the next route; no
   leg state in `.sims3`. The strip lot saves as in vanilla.

### 5.2 (b) NPC houseboat inside the seen window

EA sails it, exact: no shortcut while the hull, its goal or any Sim on board is seen (s3 seen ceiling rules apply to
routing hitches only). Window slides move it like any NPC object in the window (rows 1-7). If its route leaves the
window, it sails to the edge and becomes unseen there; the far model takes it over (5.3) only once the hull is unseen
(s3 `UbBoatUnseen`: hull position with a 15 m radius, s3 docs/248 §10). Between two live windows (docs/049) a hull
never re-homes while seen; it leaves one slot as (c) and reappears docked in the other.

### 5.3 (c) Unseen NPC houseboat (far model)

1. **Gate:** NPC scope (HB-1), `CurrentStatus` not Routing (wait, as s3 docs/248 §10), no driver, hull and both
   gangways unseen, the target port lot loaded (its gangway exists) or itself far.
2. **Move:** at the computed arrival time (route length / boat speed; far timers are computed, never skipped), do what
   `Gangway.CreateAndDockHouseboat` does to an existing hull: `SetPosition` / `SetForward` at the new gangway's
   docking slot, `SetPortGangway`, `SetDocked`, then `ForceUpdateDynamicFootprint`. The lot, deck Sims and objects are
   untouched; the display follows. EA's own NPC port move would have ended in the same state (Docked at that port).
3. **Hull outside every window:** the hull cannot be paged while its lot is pinned (the display needs the hull object,
   `0xAB33F0` falls back to identity). Park it: hidden (`HiddenFlags.Model`), dynamic footprint off, a sidecar record of
   its Atlas world position and port (docs/042 park pattern), deck lot render hidden by the docs/049 render isolation.
   On re-entry: place at the recorded position (sea live) or docked at its port.
4. **Port lot paging:** a port lot whose gangway holds a houseboat (`Gangway.mHouseboatId`, or any hull's
   `mPortGangwayId`) is pinned (HB-5); else `OnPortGangwayDisposed` clears the hull's port for good.

## 6. Work packages

Estimates are wall-clock Claude-with-agents time; game jobs listed apart. All behind `[Houseboat]` switches in
`atlas.ini`, default 0.

| Package | Content | Effort | Game jobs | Needs |
|---|---|---|---|---|
| HB-0 | `AtlasPos.Shown(Sim)` helper (display map for houseboat-lot Sims, hull fallback); use it at `Rebase.cs:325, 575`, `Predict.cs:134`, `Rings.cs:199-202`, `PagedLots.cs:533, 542, 1020`, Park, `LongRoute` household scope; self-check with a fake houseboat lot | 1-2 h | 1 (IP: deck Sim shown vs raw, counters) | - |
| HB-1 | hull scope predicate (lot household, driver, on-board Sims, unknown = household); slide check row `household-boat-in-dropped-column`; NPC hull in dropped column handed to HB-4 | 1-2 h | 1 (slide with a household boat in the column: refused) | HB-0 |
| HB-2 | strip in 8192 worlds: refuse `[Houseboat]` features unless the physics root covers `WM+0xC0 + WM+0xC4`; log line with strip box, lot count, root; generator rule: top cell row of Q content-free | 1 h | 1 (8192 test world with one houseboat: deck physics, jig portal, lot lookup) | - |
| HB-3 | window follows the hull: viewer point from HB-0, slide during a sail; before / after hashes of hull, route path, deck positions, docked flag | 2-3 h | 2 (sail across one slide; dock after a slide) | sea windowing, HB-0/1 |
| HB-4 | far dock-to-dock with EA's create-and-dock steps at a computed arrival; park the hull outside every window; sidecar; counters `hbFarDock`, `hbParked`, `hbLeftDirty` (must stay 0) | 4-6 h | 1-2 | far model hooks, docs/042 park, HB-1, HB-5 |
| HB-5 | pin port lots with a docked or assigned houseboat in `PagedLots` selection | 30-60 min | 0 (in HB-4's job) | - |
| HB-6 | household route past the window: corridor preload before the boat plan (H-2) or world switch at departure | 2-3 h | 1 | sea windowing, docs/046 LR-6 |
| **Total** | | **11-18 h** | **5-6** (+ 1 clean IP save) | |

Order: HB-0 and HB-1 first (they close a household-safety hole that exists today with paging and rebase on), HB-2 with
the next 8192 load job, HB-5, then HB-3 / HB-6 after sea windowing, HB-4 last.

**Switches** (`atlas.ini [Houseboat]`): `ShownPos` (HB-0) and `HullGuard` (HB-1) **default 1**: both only make
household checks stricter (they add test points and refusals, never remove one), and household safety guards ship on
(coordinator 2026-11-27). The rest default 0: `StripCheck=1` (HB-2, log only), `FollowHull=1` (HB-3, needs `ShownPos`),
`FarDock=1` (HB-4, needs `HullGuard`, never on a household-scope hull), `PinPorts=1` (HB-5), `Corridor=1` (HB-6).
`[Experimental] HouseholdToo` (s3) does not apply to any of these: HB-4 is a teleport.

### 6.1 HB-0..HB-2 build (branch `feature/houseboat-hb012-1127`, 2026-11-27, offline only, not run)

- **Script** `mods/atlas/src/HouseboatCore.cs` (pure rules) and `Houseboat.cs` (`HouseboatGuard`, game glue). HB-0:
  `PointsOf` keeps the raw point and adds EA's display point (`World.GetWorldToHouseboatDisplayPosition`), else the
  hull; a Sim on a houseboat with neither counts as a hit (unknown). Used at the slide check and hhwatch
  (`Rebase.cs`), the three paging distance tests (`PagedLots.cs`, raw test kept, `|| Near`), the rings viewers and
  exempt lots (`Rings.cs`: shown points added, the lot under the hull and its port exempt) and the predictive viewer
  (`Predict.cs`: views from the boat). HB-1: `HullRefusal` over `Queries.GetObjects<Houseboat>`; scope by
  `HouseboatCore.HullHousehold` over the shared `Scope.HouseholdExempt` (lot household active, driver or any Sim on
  board exempt, vacant, no active household or any throw = household); NPC hulls refuse as `boat-in-dropped-column`
  until HB-4. The slide check logs `houseboat hulls n, in the dropped column m`. HB-2: world-load line
  `atlas:houseboat 0.1.0-hb1 ShownPos=.. HullGuard=.. StripCheck=..; strip <verdict>, root r box x [..) z [..),
  houseboat lots n`.
- **Native** `native/atlas/houseboat.cpp` (version 1, internal-call group 14, not a registry boot): `Switch`, `Log`,
  `Strip(i)` (WM+0xB4 / +0xBC / +0xC0 / +0xC4 and the physics root read through its reader `0x682337`, NaN when
  unreadable). Writes no game memory. Without atlas.asi or the group the script keeps the defaults (guards on,
  `StripCheck` off).
- **Checks:** `node tools/selftest/houseboat/run.ts`: 32 checks PASS, 12/12 mutants of `HouseboatCore.cs` caught (raw
  point dropped, hull fallback lost, unknown not a hit, ShownPos=0 ignored, unknown switch default, unreadable / vacant
  hull or household driver / on-board Sims counted NPC, NPC hull allowed, strip depth or inset left out).
  `rundll32 atlas.asi,AtlasSelfCheckHouseboat`: 12 checks PASS (fake WM and reader). Not yet in game: `PointsOf` on a
  real deck Sim, the slide refusal, the strip line in an 8192 world.
- **Follow-up fixes (same branch, 2026-11-27).** (1) Skip-on-throw: the slide check skipped a Sim whose position read
  threw; now `HouseboatCore.SlideSim` classifies a throw as unknown scope and the slide refuses as `pos-unknown`
  (counter `hbPosUnknown`, in the slide-check line). Audit of the other household position tests: hhwatch already
  counted a throw; `PagedLots.Refusal` and the household / hurry tests return or page in on a throw (`check threw ...
  (unknown scope)`); the rings pager commits not-live (vanilla) on a throw; predictive streaming only orders page-ins
  and lost the whole tick on one unreadable viewer, now one viewer (counted) while Born's reactive path still pages in
  on a throw; park and the long-route guard test scope, not positions. (2) Unknown boat position in paging:
  `HouseboatCore.UnknownNear` refuses only candidates within the paging distance of an anchor (the last boat point seen
  for that houseboat lot this session, gangways whose `HouseboatId` is the lot's `World.GetHouseboatParent`); no anchor
  refuses every candidate as before; one log line per session (`hbUnknownNear`). Last boat points drop at world quit.
  Self-test 45 checks, 18/18 mutants caught.

### 6.2 HB-4 far boat build (same branch, 2026-11-27, offline only, not run)

`[Houseboat] FarDock=1` (default 0; needs atlas.asi native 2, an older one answers -1 and keeps it off). Script
`mods/atlas/src/FarDock.cs`, rules in `HouseboatCore.cs`. It is a far state machine, so the seam problem is left only
while someone looks at a boat crossing:

- **Who leaves EA.** Only an NPC hull that is unseen. Scope comes from `HullHousehold` (household, selected and
  unknown-scope hulls never leave). Unseen is `HouseboatCore.Seen`, the s3 rule (`FarCompute` plus EA's on-screen
  byte): map view, on screen, within reach (max(80, 2 |camera y - target y|)) of the camera target or position, or
  within 80 m of a household Sim or its shown boat point. Distances are taken less a 16 m hull radius. Anything
  unreadable counts as seen.
- **Sailing hull (`Status.Routing`), each sim minute.**
  - The trip comes from EA's own route: up to 64 points from `Route.GetPointAtDistanceOnRoute` over the part still
    ahead.
  - The arrival is `Route.GetEstimatedTravelTime(0, hull, RouteAnimationSpec(<locomotion state of
    GetBoatWalkStyle(false)>, 0, 0, GetBoatSpecies()))`, which is in ticks [verified: EA's callers take it through
    `SimClock.ConvertFromTicks`]. It is scaled by the remaining distance over the route length.
  - There is no constant boat speed and no invented trip: without an estimate the hull stays with EA (`kNoEstimate`).
  - The destination is the port gangway when the route ends within 40 m of its lead or docking slot. That covers EA's
    port move: `MoveToPort` sets the port first, then `ReturnToPort` [verified, `Helm.cs` `MoveToPort.Run`].
  - EA's route is cancelled: `CancelAutopilot` with no driver, else the NPC driver's queue. Once EA has set the hull
    stationary (the `DoRoute` finally), it is hidden: `RemoveFromWorld` sets every hidden flag, model and footprint,
    and the boat's dynamic footprint goes off.
- **Docked or stationary hull.** Hidden only when a slide needs it out of the dropped column. It keeps its point and
  status.
- **What stays.** The lot and deck are untouched.
- **Coming back.**
  - On arrival while unseen, the hull gets EA's docking steps at the destination gangway, as
    `Gangway.CreateAndDockHouseboat` does them on a new hull: `SetPosition` / `SetForward` at the docking slot,
    `AddToWorld`, `SetPortGangway`, `SetDocked`, then the dynamic footprint on again.
  - When the computed point is seen or a viewer nears it, the hull comes back at that point (`SetPosition`,
    `AddToWorld`, at sea). EA has no mid-route start; `DEBUG_Teleport` is the only other existing-hull move.
  - A seen point outside the live window keeps the hull parked: a seen hull is never teleported to a dock.
- **HB-1 narrowed (FarDock=1 only).**
  - `HullRefusalFar` refuses `household-boat-in-dropped-column` and `seen-boat-in-dropped-column`. An unseen NPC hull
    in the column parks instead.
  - A sailing one refuses once as `boat-stopping` while EA's route is cancelled. The slide retries.
  - A hull with no estimate refuses as `boat-no-travel-estimate`.
  - The "until HB-4" NPC refusal stays only with FarDock=0.
- **Save.**
  - A gate (order 45) refuses a normal save while a parked hull has nowhere to come back.
  - Pre puts every parked hull back in the world with no status change: at the point when it is live, else at the
    destination dock, else at the origin dock. So the .sims3 holds a vanilla hull.
  - Post writes the unfinished trips to `ts3native/atlas/<game guid>.boats.txt` (never the .sims3; the native write is
    a temp file plus a replace) and hides the hulls again, except the ones that are seen by then.
  - At load (first tick), a trip applies only to the hull it names, and only if that hull loaded within 1 m of where
    the save put it: another save of the same game shares the file. Such a mid-trip boat replans with EA's planner to
    the destination's lead slot and parks on the new trip. Every other trip is stale and dropped.
- **Counters.** The world-quit line counts parked, woken seen and arrived, save placements, stops (failed, restarted),
  no estimate, seen outside the window, replanned, stale and errors. Every map drops at world quit.
- **Checks.**
  - `node tools/selftest/houseboat/run.ts`: 95 checks PASS, 36/36 mutants caught (HB-4: household or seen hull
    parks, FarDock=0 narrows, on-screen or unreadable unseen, hull radius, seen hull leaves, trip without an estimate,
    estimate not scaled or clamped, no hold before departure, arrived-and-live not docked, origin fallback lost, stale
    or foreign trip accepted, NaN path accepted, a seen boat docked on a refused resume, a queued EA sail counted
    refused).
  - `AtlasSelfCheckHouseboat`: 15 checks PASS (sidecar key: 16 lower-case hex only).
- **Resume after a mid-trip wake.** A hull woken at its computed point before arrival, with a destination, sails on
  by EA's own path. As `Helm.MoveToPort` does, `SetPortGangway(destination)` comes first. Then
  `Houseboat.RequestAutopilotReturnToPort` runs: EA's `ReturnToPort` with no driver, the same call `MoveToPort`'s
  continuation makes [verified decompile, `Houseboat.cs` `AutopilotReturnToPort`, `Helm.cs` `ReturnToPort.Run`].
  EA's route from the woken point sets the remaining time. The trip's own point already follows EA's estimate, so the
  two agree up to EA's re-plan. `HouseboatCore.Resume` judges each tick from the second one on:
  - docked: done;
  - autopiloting or routing: wait;
  - EA gave up, the hull is unseen and a free live gangway exists: EA's docking steps at the nearest one;
  - anything else (EA gave up while seen, or no free gangway): left at sea and logged.

  A resumed hull that goes unseen again becomes a new trip. Counters: `resume asked (sailed, docked nearest, left)`.
- **Limits [inferred, game run needed].**
  - A hull hidden by `RemoveFromWorld` with its lot attached keeps the deck display stable.
  - NPC autonomy does not start routes on a hidden hull. Each tick re-cancels one and counts it as `restarted`.
  - `PlanToSlot` from an alarm callback plans as in an interaction.
  - `RequestAutopilotReturnToPort` sails a hull without the autopilot upgrade. EA's enqueue has no upgrade test; only
    the helm's interaction tests `AutopilotAllowed` [verified decompile]. Whether the native route accepts it is
    unmeasured.

### 6.3 Island Paradise game job spec (for the s3 merger, 0.3.20 wave)

Steam 1.67, Isla Paradiso, Apex + bridge (Bin state `apex`), Atlas and this branch's `atlas.package` + `atlas.asi`
(native 2). Two arms per scenario: `[Houseboat] FarDock=0` and `FarDock=1`. Every other `[Houseboat]` switch stays at
its default, with `StripCheck=1` and `Verbose=1`. Read back from the world-load line:
`atlas:houseboat 0.1.0-hb1 ShownPos=1 HullGuard=1 StripCheck=1 FarDock=<0|1>` and, with 1, `atlas:fardock 0.1.0-hb4 on:
save bracket ok`. Fail fast: a script error, `fardock tick threw`, or a routing hitch over 300 ms.

1. **Household crossing (both arms, must match).** Move the active household into a houseboat. Sail it across a rebase
   or window seam with the Helm `CruiseHere` interaction (forced), then `MoveToPort` to a second port.
   - Pass: the slide check refuses while the hull or a deck Sim is in the dropped column
     (`household-boat-in-dropped-column` or `household-in-dropped-column`), never `pos-unknown` with readable Sims.
   - Pass: `fardock` parks 0 household hulls (`parked 0` in the world-quit line), and the boat docks at the second
     port as vanilla.
   - The household result equals the FarDock=0 arm.
2. **NPC boat unseen mid-trip, then seen (FarDock=1; FarDock=0 as baseline).** Pick an NPC-household houseboat and
   push `MoveToPort` to a far port on its NPC driver (forced action). Move the camera away (> 2 reach, no household
   Sim within 80 m).
   - Pass: within 2 sim minutes `stops 1`, then `parked 1`; the hull is hidden; the deck lot and its Sims are intact.
   - Bring the camera to the computed point (log it with Verbose). Pass: `woken seen 1`, the hull shows at the point
     and `resume asked 1`, then `sailed 1` (docked at the destination) or `docked nearest` / `left` with the log line.
   - Second run: keep the camera away until the arrival time. Pass: `arrived 1`, docked at the destination gangway.
   - FarDock=0 arm: the same boat sails in EA the whole way, and a slide with it in the dropped column refuses
     `boat-in-dropped-column`.
3. **Save and load mid-trip (FarDock=1).** With the NPC boat parked mid-trip, save (menu save).
   - Pass: no refusal (or `fardock save refused` naming a real no-place case); `save placements 1`;
     `<Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<game guid>.boats.txt` holds one `boat` line; the
     `.sims3` holds the hull in the world (load the save with FarDock=0: the hull stands at the saved point, no
     sidecar effect).
   - Load with FarDock=1. Pass: `sidecar trips 1`, then `replanned 1`, `parked 1`; it arrives or wakes as in 2.
   - Load an older save of the same game. Pass: `stale 1`, nothing parked.
4. **Slide with an unseen docked NPC boat in the column (FarDock=1).** A rebase slide whose dropped column holds a
   docked NPC hull. Pass: the slide goes through (no `boat-in-dropped-column`), `parked 1`; the boat comes back docked
   when the camera returns. Seen variant: `seen-boat-in-dropped-column` refusal.
5. **Counters at quit, all arms.** `stale`, `errors`, `failed`, `restarted` and `left` are listed. Any non-zero value is
   triaged before the switch goes ON.

## 7. Open questions

- Which body the hull gets (paddle boat 0xF0 or simple) and whether it owns a physics shape (rows 5-6): one static read
  of the houseboat create path in `0x956850` callers.
- `Lot+0x448..+0x45C` and `0xC896C0`: lot-local or world (rows 16-17); a vanilla sailing trip with a read of both.
- Whether EA's lot LOD scoring (`0xC6C290`) and the far-Sim go-live scope use strip or display positions for
  houseboat lots (affects which s3 shortcuts see a houseboat as near).
- Boat speeds (normal, engine upgrade) for HB-4's arrival time: s3 `houseboats` agent trace on an IP trip.

## 8. Claims

- V-057-1 `0x792CA0` clamps the size to 4..64, takes a slot from `0xC6ACB0`, builds lot routing via `0x835110` and calls
  `0xC645F0(1, lot+0x154)` [verified].
- V-057-2 `0xC6ACB0` rows start at `WM+0xC0` + 8 and stop at `WM+0xC0` + `WM+0xC4`; at most 256 tries [verified].
- V-057-3 `WM+0xC4` is written in `0xC671E0` [verified].
- V-057-4 `0xAB9C40` writes only lot fields `+0x444..+0x4AC`, flags the lot's objects through `0xC896C0` and posts one
  message; it writes no lot position, corner or matrix [verified].
- V-057-5 `0xAB33F0` composes the hull's transform with `+0x470..+0x48C` on every call; no cache [verified].
- V-057-6 A port change sails (`LeavePort`, `SetPortGangway`, `ReturnToPort`); hull teleports exist only at creation
  and in the cheat [verified decompile].
- V-057-7 The jig portal moves a Sim between the strip frame and the world frame by `SetPosition` [verified].
- V-057-8 Atlas's slide check, household walk, predictive and rings viewers and paging distance tests read raw
  `Sim.Position` [verified, `mods/atlas/src` on main `91f004e`].
- I-057-1 The rebase window test leaves houseboat lots and deck Sims alone in 8192 worlds (key z >= 8200). Check: a
  slide with a houseboat in IP-like content, `lots shifted` excludes the strip lot.
- I-057-2 A household-occupied hull in the dropped column passes today's slide check. Check: HB-1 job before the fix.
- I-057-3 With `PhysicsRoot=1` (8192) deck shapes are dropped. Check: physics insert counter `+0x14` after a houseboat
  lot loads in an 8192 world.
- I-057-4 `0xC645F0` from houseboat lot creation sets `WM+0x46`. Check: read `WM+0x46` after a move-in to a houseboat.
- I-057-5 Strip-row-0 deck Sims are returned by radial queries from land at z > 8180. Check: HB-2 job.
- I-057-6 The jig portal record's chunk field for a strip point is as harmless at z > 8192 as at z > 2048. Check: HB-2 job.
- V-057-9 `Route.GetEstimatedTravelTime` answers ticks: EA's callers (`MailCarrierSituation`, the paired chase socials
  in `Sim.cs`) convert its differences with `SimClock.ConvertFromTicks(.., Minutes)` [verified decompile].
- V-057-10 `GameObject.RemoveFromWorld` sets hidden flags `uint.MaxValue` (model and footprint) and clears `InWorld`;
  `AddToWorld` restores the object's own hidden flags and re-adds contained objects [verified decompile].
- V-057-11 Houseboat load (`OnStartup` path) sets Docked when the hull sits on its port's docking slot and turns the dynamic
  footprint on unless Routing [verified decompile, `Houseboat.cs` around the `DockedStatusFixup` call].
- I-057-7 A hull out of the world with its lot attached leaves the deck display and deck Sims stable while unseen.
  Check: HB-4 job, park an NPC boat, walk the camera to it, `woken seen` 1, deck intact.
- I-057-8 NPC autonomy starts no route on a hidden hull (else `restarted` counts). Check: HB-4 job counters.

## 9. Gaps (docs/030 G-670..G-679)

G-670 shown position (HB-0), G-671 hull scope and slide refusal (HB-1), G-672 physics root for the 8192 strip, G-673
strip adjacency to Q, G-674 R-6 after houseboat lot creation, G-675 port lot pinning, G-676 far dock-to-dock, G-677
household boat routes past the window, G-678 hull body and physics shape, G-679 `Lot+0x448..+0x45C` and `0xC896C0`.
