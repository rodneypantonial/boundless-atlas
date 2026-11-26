# 039. Hard stops: out-of-process store, memory budget at scale, region switching by EA travel (2026-11-26)

Question (coordinator, 2026-11-26): what could make the out-of-process store (docs/025), region switching (docs/022
switch mode, docs/033) or the memory budget (docs/011, 012, 019 §H) impossible? Rank by how likely each kills its
goal.

Static only. No game run, no Ghidra reanalysis (a game chain ran until about 07:45 PHT). Sources: capstone on
`game-copy/bin/TS3W.exe` (Steam 1.67) of sims3-modernization ("s3"), the Steam 1.67 script decompile there (local
only, nothing quoted), NRaas Traveler source (read and cited, nothing copied), Atlas main `8ba8e90` (`native/atlas/oop.cpp`,
`atlas.cpp`), Atlas docs 006, 008, 011, 012, 014, 019, 022, 025, 033, 036, s3 docs 09, 15, 19, 33, 119, 191, 530 and
the s3 travel probe log `probe-out/travel/france-2026-11-03T19-57-05.jsonl`. EA 1.69 not checked.

Tags: **[verified]** = read in the exe or the decompile in this pass; **[verified NNN]** / **[measured NNN]** = from
that doc, not re-checked; **[community]** = outside source; **[inferred]**; **[open]**.

## 0. Verdict

Nothing found makes any of the three goals impossible. Two findings break the store **as built on Atlas main**
(both cheap to fix), one sets a hard size limit on a single EA world (already planned around), and EA travel needs
a managed replacement that prior art shows works.

| Rank | Hard-stop candidate | Goal it threatens | Chance it kills the goal | Verdict | Confidence |
|---|---|---|---|---|---|
| 1 | **Gate D8 always fails**: the routing world global `[0x011D9128]` is set when the routing service starts in app init, long before any world load, so `AtlasOopWaitVerdict` stands down at D8 on every run (§1.2) | OOP store and everything in the patch registry with `Oop=1` | ~95% for the current build; 0% after the fix | **bug, not a limit.** Drop the routing-world term from D8 (it is never 0 after app init); keep only a per-world signal | high [verified chain] |
| 2 | **Physics root never applies with `Oop=1`**: the physics tree is built once per process in app init, before any gate can pass; `PhysicsRoot` then logs `SKIP tree already built` and shapes past 4096 m are not in the tree (§1.1) | worlds over 4096 m with the store on | ~100% with `Oop=1` as built | **design gap, fixable**: release the physics-root data write in `DllMain` outside the gate, or rebuild the tree at the gate (§1.3; feasible, design in §8) | high [verified chain] |
| 3 | **Area floor of one EA world**: heights, water grid, routing graph, paint tables, every lot shell and lot script object are resident for the whole world whatever is paged; +233-607 MB at 8192 m against a +700 MB line (§2.2) | filled 8192 m in block mode; any single EA world past 8192 m | 8192 m filled: ~30-40% [inferred]; one EA world at 16 km: ~95% | **real ceiling.** Past 8192 m only window mode or switch mode can work, as docs/019 and 022 already say. At 8192 m the floor's high end leaves under 100 MB for content | medium (floor never measured) |
| 4 | **Never-returned heaps plus state that grows with region count** (Boehm, EA main-heap cores, lot pool; MiniSims, relationships, descriptions of non-seed residents) in long window or switch sessions (§2.3) | unbounded sessions | ~15% [inferred] | not a fixed limit; a growth rate to measure. One measured travel round trip lost no largest-free-block | medium |
| 5 | **EA travel limits**: five fixed destinations in a managed switch, vacation needs EP1, type semantics (trip length, forced return), one home world, no away-to-away leg, a travel save cannot be refused (§3) | switch mode | ~10% | **not a hard stop**: `WorldName` is a 32-bit hash, not a registry. NRaas Traveler sends households to any installed world by replacing the departure flow [community]. Risks: compat with Traveler, the away-to-away leg, native save limits (open) | medium-high |

**Ruled out** (§4): ASIs loading too late for `Oop=0` installs; a physics tree rebuilt on every world load; a
fixed-size reservation (Mono, Boehm, EA heaps) that runs out at some world size; the store's transport; a world
registry or world-count table in the managed travel code.

## 1. OOP and anything it must patch: physics root timing and the gate

### 1.1 When the physics tree is built [verified, capstone, Steam 1.67]

Chain from the exe entry to the tree, every link checked:

| Step | Address | What |
|---|---|---|
| CRT start | `0xF7F1FC` calls `0xECBE30` -> `0xECBD00` | WinMain path |
| App run | `0xECBD00`: calls `0xECB600` (init) at `0xECBD61`, then the main loop `0xECA960` at `0xECBD6C` | init before the first frame |
| Service setup | `0xECB600` calls `0x589080` at `0xECBA6C` (and the scene-quadtree ini read `0xEC9CD0` at `0xECBC0D`) | |
| Registration | `0x589080` registers about 50 services; `0x58938A` calls the physics registration `0x686DE0` (vtable `0xFEFE0C` stored at `0x686E25`, `AddService 0x59F500`); `0x58938F` calls `0x8292E0` (jump to the routing-world registration `0x836280`, vtable `0x1022C2C`) | both unconditional in that branch |
| Start all | `0x589400` calls `StartAll 0x59F300` (under the flag `[esi+0x6A9]`); `0xECBAF5` calls it again unconditionally | still inside `0xECB600` |
| Start one | `0x59F300` loops `0x59F290` (first not-started node whose dependencies are met) -> `0x59EDC0`, which calls the service's slot 4 (`+0x10`, at `0x59EE1C`) and marks the node started (`+0x10 = 1`) | slot 4 = Start; the only caller of `0x59EDC0` is `0x59F2C6` |
| Physics start | slot 4 of `0xFEFE0C` = `0x687310` -> `0x686AA0` -> `Realm_ctor 0x6822B0`: `fld [0xFEFBCC]` at `0x682337`, then the tree build `0x681A70` (`thiscall` on realm `+0x4`, root as a float argument); `[0x011CF490]` written at `0x687397` | the root is read once here |
| Stop | slot 6 `0x686D90` clears `[0x011CF490]` (`0x686D94`); its only generic caller is the manager teardown `0x59F060` (`call [eax+0x18]` at `0x59F080`) | process exit only |

So the tree is built **once per process, during app init, before the main menu and before the script host runs**
(the Mono host is another slot-4 Start in the same pass, s3 docs/119). This closes G-266 (docs/030): not per world
load. A world change keeps whatever root the process started with.

ASI timing: the ASI loader is a proxy DLL that `TS3W.exe` imports (`wininet.dll` or `ddraw.dll`, Ultimate ASI
Loader), so every ASI's `DllMain` runs before the exe's entry point and long before `0xECB600` [verified s3 530,
s3 32; loader timing community, s3 15]. With `Oop=0`, `atlas.cpp` writes `0xFEFBCC` in `DllMain`, before the build:
measured read-back 8192.0 in the game [measured 014]. That path works.

Apex's restart host (`ts3wrap.exe`) is not a loader: the Apex ASI starts it from inside the game [verified 025 §3.1],
so it can never act before `DllMain` either. An "early-load hook via Apex's wrapper" gains nothing over `DllMain`.

### 1.2 Gate D8 can never pass [verified]

`AtlasOopWaitVerdict` (`native/atlas/oop.cpp`, around line 396) arms only when the routing world `[0x011D9128]` and
the world manager `[0x011ECBC4]` are both 0. The routing world is set by the routing-world service's Start, slot 4
of vtable `0x1022C2C` = `0x836210`, which stores `service + 0x10` (never null) at `0x836222`; Stop (slot 6,
`0x836260`) clears it at `0x836268`. Both run only through the service manager (`0x59EDC0` / `0x59F060`), and the
registration is in the same app-init pass as physics (§1.1). So `[0x011D9128]` is non-zero from app init to exit,
and every `Oop=1` run logs `stood down: D8: a world is already in memory before the patches (routing world 0x...)`.
The round-trip test mode `worldup` pointed the guards at test globals (`AtlasOopTestGuards`), so it could not see
this.

The world manager `[0x011ECBC4]` is set at `0xC67883` in `0xC671E0` (called only from `0xEC719D` in `0xEC7140`,
called only from `0xEC73C0`, slot 6 of the table at `0x10F4738`) and at `0xC6D0CC` in `WorldManager_LoadWorld
0xC6CF80`. Whether `0xEC73C0` runs at app start or per world is **[open]**; if it runs at start, D8 fails for that
term too.

**Fix (15-30 min, Atlas):** D8 must test a per-world signal. Candidates: only the world manager term once its
timing is known; or the managed side's own "no world loaded yet" fact (the D6 report runs at
`World.OnWorldLoadStartedEventHandler`, which already means "first world load starting"); or the routing world's
loaded state rather than its pointer.

### 1.3 Physics root with `Oop=1` [verified mechanism, fix inferred]

With `Oop=1`, `AtlasPatchesApply` runs on the sim thread at world load start (docs/025 §9.4, §9.5). By then
`[0x011CF490]` is set, so `PhysicsRoot` logs `physics root: SKIP tree already built` and leaves 4096. The insert
`0x6818F0` then drops every shape outside [0, 4096] on any axis and both callers ignore the failure [verified 006],
so in a world over 4096 m nothing past 4096 m can be picked, hit by a ray or found by a range query.

Ways that remain:

| Option | How | Cost | Verdict |
|---|---|---|---|
| A. Exempt the root from the gate | `DllMain` writes `0xFEFBCC` whenever `[WorldSize] PhysicsRootM` / `[World8192] PhysicsRoot` is set, with `Oop` either value | 15 min | **recommended.** It is a data write with one reader, no hook; a bigger root alone changes no result (8 m leaves instead of 4 m; a shape that fit still fits). It breaks the letter of "nothing before `Armed`" (docs/025 §6.1), so it needs Rodney's yes as the one listed exception. On a stand-down, a world over 4096 m is refused anyway (025 §9.4) |
| B. Rebuild at the gate | on the sim thread at the gate: truncate the tree's level vector, call `0x681A70` on realm `+0x4` with the new root, insert every shape of the realm's global vector (`+0x8..+0xC`) with `0x6818F0` | 1-2 h + 1 job | **feasible, design in §8** [verified mechanism]: `0x681A70` unlinks every shape and frees the nodes itself; nothing outside the tree holds node pointers; no EA rebuild path exists. Also the path an unbounded or per-region root would need |
| C. Decide the gate before app init | D1-D5 could run in `DllMain`'s thread, but D6 needs the script host, which starts in the same `StartAll` as physics | - | **no** |
| D. A hook at `0x682337` asking for the world size | no world exists at app init (§1.1) | - | **no** (as docs/008 §2.1 said) |

The same timing holds for the scene quadtree: its ini line is read by `0xEC9CD0` from `0xECB600` (app init)
[verified]. Today Atlas changes it by ini only, so nothing breaks; any later in-memory change to the scene box
(docs/008 B5 "unbounded") must be done in `DllMain` or as a rebuild, never at the gate.

Other held installs (W8192 code patches, rings, freeze, rebase, loader A) patch code that runs during or after a
world load, so the gate time is early enough for them [inferred from docs/025 §9.5]; freeze's managed swaps already
fail safe with `Oop=1` (025 §9.5). Code patched at world load start while the main thread runs is docs/025 §9.3 gap 2,
still unchecked.

## 2. Address space at scale

### 2.1 Where memory goes, per unit

| Unit | Resident cost | Pageable by Atlas? | Source |
|---|---|---|---|
| Object (native half) | 0.9-1.6 KB | yes, with its lot (page file) | [verified 007 §9] |
| Lot page on disk | 0.1-0.2 MB | already out of the process | [inferred 007 §9] |
| Resident town (about 150 lots, 11k objects, 66-97 Sims) | about 170-390 MB (filled-8192 growth over 15 towns) | the contents, yes; the shells, no | arithmetic on [inferred 012 §1] |
| EA main-heap cores per resident town | 50-100 MB, never returned before exit | only by never loading the lot | [verified s3 344 via 012 §0] |
| Instantiated Sim (object, clips, CAS) | about 0.3-0.6 MB | far Sims are seed-only or Sim-less (s3 361, 012 O6) | arithmetic on [inferred 012 §1 rows 2-4] |
| `SimDescription` | 3.7-9.3 KB, managed, never returned | only by not creating it (seed Sims) | [measured / inferred s3 361] |
| `MiniSimDescription` (Sims of other worlds) | small; save delta +28 KB for +129 MiniSims | no; persisted static, kept forever | [measured s3 09] |
| Terrain, whole world | about 7-11 MB per km² over a 2048 m world (440-680 MB for +60 km²); heights 2 bytes per sample (134 MB at 8193²), plus an optimizer copy in edit modes and dirty-terrain saves (403 MB at 8192 m) | heights and routing graph no (raw-pointer readers); paint only with the tile pager | [inferred 012 §1], [verified s3 360 via 019] |
| OOP channel view | 2 MB fixed, 0 extra when any Apex service is on | - | [verified 025] |

The renderer is out of the process on the bridge baseline; that gain is already inside the 1,500-1,700 MB
largest-free-block baseline [measured s3 320 via 011 §1].

### 2.2 What Atlas keeps resident at 8192 m

With the rings (docs/019 §T, 021), the far model (seed Sims, far objects in pages, s3 345 / 361) and paged lots:
the terrain of the whole world, every lot shell and its script object, the routing graph (12 MB), one to two
towns of lot contents, the hot page index (16-32 bytes per lot) and the channel view.

| | 4096 m | 8192 m | Source |
|---|---|---|---|
| Growth line (largest free block 800 MB after 10 min) | +700 MB | +700 MB | [inferred 011 §1] |
| Floor that no paging removes | +24-92 MB | **+233-607 MB** | [inferred 019 §H] |
| Page manager with the store | +3-7 MB | +3-7 MB | [inferred 025 §5] |
| Content budget B | 777-1,121 MB | 262-1,112 MB (019 §H's 255-1,089 plus the store) | [inferred 025 §5] |
| Towns' worth of contents that fit | 2-6 | 0.5-2.5; **under one** at the floor's high end | arithmetic |
| Save peak on top | - | 400-1,250 MB against a 400 MB margin at the save low point | [inferred 012 §1] |

**The scale at which we run out whatever we page:** the floor grows with area. At 16 km as one EA world it is about
four times the 8192 m floor, 0.9-2.4 GB, over the whole +700 MB line before any content [inferred]. That is the
single-world ceiling, and it is why docs/019 and 022 stop one EA world at 8192 m and go further only by window mode
(a fixed live window, so a fixed floor) or switch mode (one region in memory). At 8192 m the floor itself is the
open risk: it has never been measured (the thin 8192 m load crashes at `0xC2C1B5`, docs/014), and its high end
leaves less than one town.

No fixed-size reservation was found that would end growth at a set world size: the Boehm heap grows in 32 MB steps
and is never returned [verified s3 198 via 011]; EA heap cores and the lot message pool are never freed before exit
[verified s3 344 via 012]; the store's view is fixed at 2 MB. The limits are high-water marks, not reservations.

### 2.3 Long sessions in window or switch mode

What can only grow: the Boehm heap's high-water mark (managed objects created at any time), EA main-heap cores
(high-water of resident content), `MiniSimDescription.sMiniSims` (every Sim ever seen, `MiniSimDescription.cs:85`,
added for every description in the world at each leg `:546`, removed only through `RemoveMSD` `:595`, whose three callers are in
`SimDescription`, `Urnstone` and `Genealogy`), `Relationship.sAllRelationships` (NPC pairs barely decay [verified s3 09]), and descriptions of
residents that are not seed Sims. With seed Sims (s3 361) the per-region managed cost is near zero; without them,
descriptions grow linearly with regions visited, about 26-139 MB per 8192 m worth (s3 361), which is the line that
can end an unbounded session.

Measured: one Bridgeport -> France -> Bridgeport round trip, largest free block 1,608.9 MB before and after, commit
+24 MB, MiniSims 291 -> 358 -> 284 (s3 probe log 2026-11-03). One round trip loses no largest-free-block. Many
switches in one session: **[open]**.

## 3. Region switching by EA travel

### 3.1 What EA's code fixes [verified, Steam 1.67 decompile]

| Limit | Where | Effect for regions |
|---|---|---|
| Five destinations, each a fixed world file and a fixed save-entry suffix | `GameStates.SetupLoadFileName` (`GameStates.cs:2003`): China, Egypt, France, University, FutureWorld; any other `WorldName` returns false | vanilla travel cannot reach a region; a managed replacement must supply the file |
| Destination is a `WorldName`, a 32-bit enum with `UserCreated = 0` | `TravelData.mDestWorld` (`GameStates.cs:83`), `WorldName.cs` | not a registry: any hash fits; unknown values are `WorldType.Base` (`GameUtils.GetWorldType`, `GameUtils.cs:119`) |
| Home world is a string with a hex suffix | `TravelData.mHomeWorld` set from `GetCurrentWorldName(useHexExtension: true)` (`GameStates.cs:1340`) | one home world per trip; leaving from a destination makes that world the "home" of the next trip [inferred] |
| Vacation needs World Adventures | `TravelUtil.CanSimTriggerTravelToVacationWorld` (`TravelUtil.cs:1779`) checks EP1 | Atlas switch mode needs EP1 or its own trigger |
| Each world's state is one save entry `<save>:<world file>_0x<hash>` | `GameStates.SetLoadFileName` (`GameStates.cs:2045`) | one `.nhd` per visited world, at least 30 MB each [community, s3 19] |
| MiniSims kept only for installed worlds or `UserCreated` | `MiniSimDescription.Find` (`MiniSimDescription.cs:705`) | every region must be an installed `.world`, which docs/022's layout already is |
| Moving to another world takes any file name | `MovingWorldData.mDestWorld` is a string (`GameStates.cs:162`), `MoveToWorld` (`:1693`) | one-way: a new game of the destination, the source world is not kept. Not usable for regions |
| Travel save cannot be refused | `SaveTravel`'s result is ignored by `GameStates` [verified 031 via 036] | every region switch writes the source region as it is |

### 3.2 Can a region file be an arbitrary destination? Yes, with prior art

NRaas Traveler (`NRaasTraveler/TravelerSpace/Helpers/WorldData.cs`, `GameStatesEx.cs`; cited, not copied) replaces
the departure flow with its own copy of `SetupLoadFileName` (`GameStatesEx.cs:240`) that looks the destination up
in its own table of installed worlds, gives an unknown world a `WorldName` equal to a 32-bit hash of its file name
(`WorldData.cs:303`) and builds the save entry name itself [community, widely used]. So EA's native side takes any
installed world as a travel destination; the limits in §3.1 are managed and replaceable.

Left **[open]**:

1. Whether the native save keeps a fixed list of worlds per save. No managed table was found; the `.nhd` files are
   entries in the save folder. Settle with a Traveler-style trip to three or more installed worlds and a reload.
2. The away-to-away leg (region A -> region B, neither home): EA's state machine only knows "start vacation" from home
   and "return home". Traveler's handling of it was not read in this pass.
3. Compat with NRaas Traveler when both replace the departure flow: one must stand down (s3 compat rules).
4. Type semantics: a region sent as a vacation gets visa, trip length and a forced return; sent as `Base` it gets
   none of the travel bookkeeping. Atlas needs its own state ("on region trip") either way.

## 4. Ruled out

| Candidate | Why not | Tag |
|---|---|---|
| ASIs load after the physics tree or the routing world exist | `DllMain` of every ASI runs at import time, before `0xECB600` | [verified chain, community loader timing, measured 014] |
| Physics tree rebuilt each world load, so a held patch could land in time | built once per process by the service manager (§1.1) | [verified] |
| Apex's restart host can load earlier than an ASI | the host is started by the Apex ASI from inside the game | [verified 025 §3.1] |
| A fixed-size reservation ends growth at some world size | none found; Boehm steps, never-freed cores and a fixed 2 MB view only | [verified s3 198, 344; 025] |
| The store's transport limits page-in | 2 MB view, 17 us per 116 KB page, 9-10 GB/s; need under 2 MB/s | [measured 025 §9.1] |
| A world registry stops many regions | `WorldName` is a hash; only a 5-way managed switch names files | [verified] |

## 5. Tests that settle the rest

| # | Settles | Test | Cost |
|---|---|---|---|
| T1 | §1.2 D8 | after the D8 fix, one `Oop=1` job to world load: `armed` line; before the fix, the same job must show the D8 stand-down naming the routing world (one run is enough either way) | 1 job (8-15 min) |
| T2 | §1.2 world manager timing | `atlas.log` line of `[0x011ECBC4]` at `DllMain` and at the D6 report (main menu); or a static pass up from `0xEC73C0` | 15 min static or the T1 job |
| T3 | §1.3 physics with `Oop=1` | option A built; job on the thin 8192 m world once it loads: `physics root: 4096 -> 8192` in `DllMain` with `Oop=1`, and a pick past 4096 m works | after docs/014's `0xC2C1B5` fix |
| T4 | §1.3 option B, §8 | static part done (§8); game part: rebuild built behind `PhysicsRebuild=1`, one `Oop=1` job to live mode on a 2048 m world (log: shapes before/after, drops `+0x14` unchanged, root 8192) and one on the thin 8192 m world (a pick and a range query past 4096 m) | 2 jobs |
| T5 | §2.2 floor | thin 8192 m load reaching live mode with the memory line (commit, largest free) next to the thin 2048 m control | after `0xC2C1B5`; 1 job |
| T6 | §2.3 growth per switch | s3 repro `travel-3x-session` (planned in s3 docs/19): largest free block, commit and MiniSim count per leg, five legs | 1 job (about 6 min of legs) |
| T7 | §3.2 items 1-2 | Traveler-style trip to three installed worlds, away-to-away leg, reload: `.nhd` list, load succeeds | 1-2 jobs, needs a Traveler-free design or Traveler installed in a test Bin |

## 6. Claims

| # | Claim | Tag | Check |
|---|---|---|---|
| V-039-1 | The physics tree is built once per process in app init: `0xECBD00` -> `0xECB600` -> `0x589080` (physics registration at `0x58938A`) -> `StartAll 0x59F300` -> `0x59EDC0` slot 4 -> `0x687310` -> `0x6822B0` (`0xFEFBCC` read at `0x682337`) | verified | capstone, this pass |
| V-039-2 | Slot 4 of a service is called only from `0x59EDC0` (the service manager's Start), and slot 6 only from the teardown `0x59F060` | verified for the manager code range read; no other caller of `0x59EDC0` | capstone |
| V-039-3 | `[0x011D9128]` is set by the routing-world service's Start `0x836210` (vtable `0x1022C2C`, registered at `0x58938F` via `0x8292E0`) in app init, so it is never 0 at world load | verified | capstone |
| V-039-4 | Atlas main's D8 compares that global with 0, so `Oop=1` always stands down | verified (source read, `oop.cpp` around line 396) | T1 |
| V-039-5 | The scene-quadtree ini is read in app init (`0xEC9CD0` from `0xECB600`) | verified | capstone |
| V-039-6 | Vanilla travel names only five destination files; any other `WorldName` fails `SetupLoadFileName` | verified (`GameStates.cs:2003`) | - |
| V-039-7 | `MiniSimDescription.sMiniSims` grows by every description in the world at each leg and shrinks only through `RemoveMSD` | verified (`MiniSimDescription.cs:85, 546, 595`) | T6 |
| I-039-1 | With option A the bigger root changes no game result for worlds up to 4096 m | inferred (insert test only widens) | T3 |
| I-039-2 | The 8192 m floor's high end leaves under one town of contents | inferred (019 §H numbers) | T5 |
| I-039-3 | EA's native save accepts any number of world entries | inferred (no managed table; Traveler practice) | T7 |
| C-039-1 | NRaas Traveler sends households to arbitrary installed worlds | community (source read) | T7 |

## 7. Open

1. Rodney chose to research the rebuild first (§8): it is feasible, so the `DllMain` exception (§1.3 option A) is only the fallback if T4 fails.
2. The world manager's set time (T2) decides whether D8 can keep that term.
3. Away-to-away travel and the native world count (T7) before switch mode is designed further.

## 8. Physics tree rebuild at the gate (§1.3 option B, 2026-11-26)

Question (Rodney, item 2): rebuild the physics tree at the gate instead of the `DllMain` exception. Static only,
capstone on `game-copy/bin/TS3W.exe` (Steam 1.67) of s3, no Ghidra run, s3 docs/33 (physics map) as the base map.
EA 1.69 not checked.

### 8.1 What `0x681A70` does [verified]

`0x681A70` (`thiscall` on the tree, one float argument, `ret 4`) is a full reset, not only a root write:

1. walks the tree's entry list (head `tree+0x58`, entry `+0` next, `+4` prev, `+8` shape, `+0xC` node) and calls
   `LooseQuadTree_Unlink 0x6813F0` for each shape (loop `0x681A80`-`0x681A91`). `0x6813F0` clears `shape+0x48`,
   unlinks the entry, drops the node count `+0x18`, releases the shape (`0x682760`, refcount `+0x4C`), returns the
   entry to the free list `[0x11587F8]`, then frees every node on the way up whose count is 0 and whose four children
   (`+0x4..+0x10`) are null to `[0x1158808]`; the root (parent `+0` = 0) is never freed. So after the loop only the
   root node is left [verified prune code; "only the root" inferred from insert always placing an entry at the end
   of every path it creates, `0x6811D0`].
2. writes the root `tree+0xC = R`, `tree+0x10 = R*R`, root node centre `[tree+8]+0x20` and `+0x24` = `R * 0.5`
   (`[0xF9A5AC]` = 0.5).
3. **appends** 11 floats `R * 1.5 / (2 << i)` (`[0xFEFB60]` = 1.5), i = 0..10, to the level vector `tree+0x18`
   (begin `+0x18`, end `+0x1C`, cap `+0x20`, inline buffer `+0x2C`..`+0x58` = exactly 11 floats, set by the ctor
   `0x681770`). It never clears the vector.

Readers of the fields: insert `0x6818F0` reads `+0xC` (bounds) and `+0x10` (radius test); the recursive insert
`0x6811D0` derives child centres from `+0xC` and the parent centre; range (`0x681CF0`, `0x681B40`) and ray
(`0x6814B0`) read `levels[node depth]` from `[tree+0x18]` (node depth = word `+0x1C`) [verified field reads].
The only reader of `0xFEFBCC` is `0x682337` [verified 006, rechecked].

Consequence: calling `0x681A70` a second time as is leaves the old 11 levels at the front (the 12th push spills to
the heap through `0x8AA9C0`), so queries would keep 4096-sized loose bounds. **Set `[tree+0x1C] = [tree+0x18]`
first**; the 11 pushes then refill the inline buffer with no allocation.

### 8.2 Who holds pointers into the tree [verified unless marked]

| Holder | What | After a rebuild |
|---|---|---|
| Realm `+4` | the tree object (refcounted `+4`) | same object, unchanged |
| Shape `+0x48` | its entry | cleared by `0x6813F0`, set again by the insert |
| Entries | node `+0xC`, shape `+8` (one shape ref) | freed and recreated; ref released and taken again |
| Node and entry free lists `[0x1158808]`, `[0x11587F8]` | only tree code uses them (refs at `0x6812FE`-`0x681A18` plus CRT setup `0xF91F90`-`0xF91FCA`) | same pools |
| Realm global vector `+0x8..+0xC` | **every** shape ever added: `Realm_AddShape 0x6823E0` pushes (index `shape+0x38`) **before** the insert, so it also holds shapes the 4096 root dropped | untouched; the source for re-insert |
| Bodies, world, routing service, lots, terrain | shape pointers through their own vectors and groups, never nodes or entries | untouched |
| Apex (`apex-hooks.csv`, s3) | no row in `0x680000`-`0x687FFF`, none on `0x11CF490` or the free lists | no conflict |
| s3 ts3native `rtsites` (s3 docs/15) | counting detours on readers `0x681820`, `0x681E00` and writers `0x6823E0`, `0x682080`, `0x6819B0` | none on `0x681A70` or `0x6818F0`; the rebuild calls them directly, so no count changes [inferred] |
| Atlas `rebase.cpp` | reinsert `0x681E40` -> `0x6819B0` per shifted shape, drop count `+0x14` check | same tree; its pass compares `+0x14` within one pass, so a rebuild before it does not trip it [inferred] |

Inserts into the tree come from two sites only: `0x682470` (AddShape) and `0x6819C1` (Reinsert); no address
constant of `0x6818F0`, `0x6813F0`, `0x6819B0` or `0x681A70` exists (no vtable use). So tree entries are a subset
of the realm vector, and walking the vector re-registers everything [verified call and constant scan].

### 8.3 EA rebuild paths: none [verified]

`0x681A70` has one caller (`0x682344` in `Realm_ctor 0x6822B0`), which has one caller (`0x686ACA` in
`PhysicsWorld_InitRealm 0x686AA0`, which returns early if a realm exists), which has one caller (`0x687386` in the
service Start `0x687310`, referenced only from the vtable `0xFEFE1C`). Start runs once per process (§1.1, V-039-2).
World unload, travel and options never rebuild. A world load only adds and removes shapes one by one. So resizing an
empty tree before the first world load is enough **if** it is empty then; but the gate runs at world load start,
when it may not be, and the rebuild below covers both.

### 8.4 In-place resize [verified mechanism]

On an empty tree (`[tree+0x58] == tree+0x58`, root children null), writing `+0xC`, `+0x10`, the root centre and
the 11 levels gives exactly the state of a tree built with root R: that is what `0x681A70` does after its unlink
loop. On a non-empty tree it is **not** safe: child node centres were derived from the old root, so every existing
child would sit at a wrong place. Calling `0x681A70` (with the truncation) does the in-place write and empties the
tree in one EA call, so a separate in-place path adds nothing.

### 8.5 Design for the gate (Atlas `atlas.cpp` `PhysicsRoot`, reached from `oop.cpp` `AtlasPatchesApply`)

Replaces the `SKIP tree already built` branch when `Oop=1` (switch `[WorldSize] PhysicsRebuild=1`, default 0 until T4):

1. Thread: `GetCurrentThreadId() == [0x11D8A8C]` (sim thread, `0x7D99F0`); else refuse. All tree writers marshal
   to this thread (s3 docs/33 §4), so nothing writes the tree meanwhile.
2. Pointers: `pw = [0x11CF490]`, `realm = [pw+8]`, `tree = [realm+4]`; refuse unless `[tree] == 0xFEFB8C`,
   `[tree+0xC] == 4096.0`, `[tree+0x18] == tree+0x2C`, `[tree+0x1C] - [tree+0x18] == 0x2C`.
3. Site bytes: `0x681A70` = `51 53 56 8B F1 8D 5E 58`, `0x6818F0` = `55 8B EC 83 E4 F0`; refuse on a mismatch
   (another mod's detour).
4. Log `n = ([realm+0xC]-[realm+8])/4`, the in-tree count (shapes with `+0x48` set) and drops `[tree+0x14]`.
5. `[tree+0x1C] = [tree+0x18]`; `0x681A70(tree, R)`.
6. For each shape `s` in the realm vector with `[s+0x48] == 0`: `0x6818F0(tree, s)`; count accepted and rejected.
7. Write `0xFEFBCC = R` too (no reader left; keeps logs and the `DllMain` read-back consistent). Log root, accepted,
   rejected, drops after; expected rejected = 0 for a world within R.

Cost: one insert per shape, no allocation beyond the node pool [inferred: ms range for thousands of shapes].
Order inside `AtlasPatchesApply`: before `rebase` (registration order already puts `physics-root` first).
Depends on the D8 fix (§1.2, G-440): without it the gate never runs.

### 8.6 Risks

| Risk | Status |
|---|---|
| Unlocked readers during the rebuild: route worker ray `0x6583E0` -> `0x681820` (off the sim thread when routing is threaded), camera and UI picking (main thread) | [inferred] none run at world load start (no Sims routing, loading screen); same exposure as the `rebase` reinserts at the same gate with s3's Mono worker drained. A main-thread pick during the call would read freed nodes: [open], T4 watches for it |
| Pending cross-thread add, remove and update messages (`0x5B57E39`, `0x5B57E61`, `0x5B575EF`) | hold shape refs, not entries; applied later through the normal paths into the new tree [verified s3 docs/33 §4] |
| Level vector not truncated | wrong loose bounds on every query: step 5 is mandatory [verified] |
| Memory | entries and nodes go back to their pools and are reused; an 8192 root keeps depth 11 (leaves 8 m): about the same node count [inferred] |
| EA 1.69 | `sites-ea169.h` maps this block at +0x1450 (`0x6819B0` -> `0x682E00`), so `0x681A70` -> `0x682EC0` and `0x6818F0` -> `0x682D40` are [inferred, open] until the byte check runs on the 1.69 copy |

### 8.7 Verdict

**Rebuild feasible** at the gate, with EA's own reset `0x681A70` plus a truncated level vector and a re-insert
from the realm vector (which also recovers shapes the 4096 root dropped before the gate). In-place resize is the
same thing for an empty tree and unsafe for a non-empty one. The `DllMain` write (§1.3 A) stays the fallback if T4
shows a reader race or a crash. Game test: T4 (§5).

| # | Claim | Tag | Check |
|---|---|---|---|
| V-039-8 | `0x681A70` unlinks every shape (`0x6813F0`, frees entries and empty nodes), sets `+0xC`, `+0x10`, root centre, and appends 11 levels without clearing the vector | verified | capstone |
| V-039-9 | `0x681A70` -> `0x6822B0` -> `0x686AA0` -> `0x687310` is the only chain; no EA rebuild on world load, travel or options | verified | call and constant scan |
| V-039-10 | the realm vector holds every added shape, including ones the tree rejected; the tree is filled only by `0x682470` and `0x6819C1` | verified | capstone |
| V-039-11 | queries read `levels[depth]` from `[tree+0x18]`; insert reads `+0xC`, `+0x10` | verified | field scan of `0x680F80`-`0x682120` |
| I-039-4 | after the unlink loop only the root node is left | inferred (prune code) | T4 log: node pool use |
| I-039-5 | no reader runs on another thread at the gate | inferred | T4 |
