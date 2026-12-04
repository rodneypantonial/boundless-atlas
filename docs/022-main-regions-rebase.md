# 022. Main world + region world files, edits and repair, the frozen left-behind Sim, crossing without a loading screen, live rebase (2026-11-26)

Design only. No game run, no CAW run, no code. New reads in this pass: decompiled `GameStates`, `Household`,
`AgingManager`, `SimDescription` (travel save order, return merge, aging gate, members without a Sim object) and
three grep counts over the decompiled script assemblies (§1). No new disassembly of `TS3W.exe` in the design pass;
the RB-0 pass of the same day (§8.7) read the Steam 1.67 exe with capstone and Ghidra. No EA bytes or decompiled
code are quoted. EA 1.69 not checked.

Rodney's decisions and questions (2026-11-26):

- **Q6:** every Atlas world set has an **EA-size main world** that loads without the mod; the CAW tooling also
  generates separate world files for the regions around it. Good idea? World edits? Repair before load?
- **Q7:** a household Sim left behind in another region is **frozen** until fetched, and stays exact.
- "Region crossing doesn't need a loading screen if we can do it off thread. Is that possible?"
- "Closed exe" is not a reason: we patch in memory, so a live coordinate rebase is in scope. Design how.

Read first: docs/004 (stitcher), 009 (CAW harness, proxy DLL), 012 (memory path), 019 (regions, §4.3, §H), 021;
sims3-modernization ("s3") docs/361 §2.4 (no-mod contract), 353 (save hub), 343 (sidecar), 210 (Free Vacation).

Tags: **[verified]** = read in the decompiled scripts in this pass; **[verified NNN]** = verified in that doc, not
re-read; **[measured]** = counted in this pass; **[inferred]**; **[community]**.

## 0. Verdict

- **Q6: yes. Main + region world files are the right storage, and they are also the fallback run mode.**
  One 2048 m world file per region on a 2048 m grid, the main world at grid (0, 0), one manifest per set. Every
  file is inside every EA cap with no patch, the main world never depends on a region file, and CAW can open each
  one. What the files do **not** decide is how the modded game runs them. Three run modes read the same files:

  | Mode | What the game loads | Crossing | Extent | No-mod load |
  |---|---|---|---|---|
  | **Switch** (docs/019 option (b)) | one region world at a time, neighbours as baked proxies | EA's world switch, loading screen | any number of regions | by construction (§2.2) |
  | **Block** (docs/019 option (a)) | one EA world built by the tool from main + neighbour regions, main at the origin corner | none: paged lots and terrain | 8192 m (4 x 4 regions) with the docs/008 / 010 patches | needs checks C1-C3 (§2.3) |
  | **Window** (§8, new) | a block that slides: far region slots are recycled and every position is shifted | a stall of about 0.05-0.25 s [inferred, §8.7.7] every 2048 m of travel, under a short fade; or the same work in 10-27 slices of 8 ms over 12-29 black frames (§8.8) | unbounded | as block |

- **Recommended order:** build the files, the manifest and the repair first (they serve all three modes);
  ship **switch** as the mode that always works and keeps Rodney's no-mod guarantee by construction; **block** is
  the seamless mode up to 8192 m and is the docs/012 path unchanged; **window** is the seamless mode past 8192 m.
- **World edits:** CAW edits are made in the region file (or in the main world file in stock CAW) and the harness
  repairs the seams on save. In-game edits never touch a world file [verified 018], so they cannot break a seam.
  **The low side owns a seam**; the main world sits at (0, 0), so it owns all of its seams and **no tool ever
  writes the main world file**.
- **Repair before load: check always, repair in the tool, never in the game.** The modded load compares the
  manifest with the files (milliseconds). Drift with equal seams is accepted and logged. Drift with unequal seams
  **closes that region** (no crossing, no proxy) and never blocks the main world or the save. The repair itself
  (seam heights, road ends, routing rebuild in CAW) runs in the CAW harness on every save and as one command for
  hand-edited files. A no-mod load sees nothing of this: it loads the main world only.
- **Q7 freeze: two records, one truth.** The left-behind Sim stays, live and whole, inside its region's `.nhd`,
  which EA wrote and which does not advance while that world is not loaded: this is exactly how EA freezes the
  Sims at home during a trip, and it is the only store that keeps queue, motives, buffs, alarms and pregnancy
  bit for bit. The main world already holds EA's own **home copy** of every traveller [verified: the return path
  finds it and merges into it]; the mod holds that copy still while the main world runs. A no-mod load shows the
  home copy on the home lot. EA's in-world "away" states (Free Vacation, boarding school) are **not** reusable as
  the freeze: both keep aging and drop live state (§6.2).
- **No loading screen by doing the switch off thread: no for EA's switch, yes by not switching** (§7). EA's
  switch destroys the one world and builds the next; file reads and decodes can leave the thread, the teardown,
  the script world load and the lot loads cannot. Seamless crossing is the block mode (one world, streaming) up
  to 8192 m, and the window mode past it.
- **Live rebase: designed, not ruled out** (§8; docs/019 §1.1 is corrected). Cheapest complete form: shift by a
  multiple of 2048 m, so every grid-indexed table is **permuted**, not rebuilt; object transforms and managed
  vectors are **shifted in place**; nothing is intercepted at readers. Keeping the live window in the top
  binade [4096, 8192) makes every shift **exact in f32** and makes positions recognisable by value, which gives a
  typed managed walk and a scan that finds missed holders. The hard item is positions in the locals of yielded
  script tasks of household Sims: a conservative scan vetoes the slide until they are clean (§8.5).
- **First static check: F0** (§11), 1-2 h, decompiled scripts only: EA's travel save and return, per Sim. It
  decides the switch mode and the freeze. The rebase has its own first check, RB-0.
  **F0 result (2026-11-26, §11.1): switch mode and the freeze hold statically; the fallback "household crosses
  together" is not needed.** Three conditions are new: the left-behind Sim must be taken out of the travel
  household **and** off the traveller list before EA's switch; a switch cannot carry zero Sims; the home copy
  has no buffs. U1 as written is out (EA's export strips the traveller's buffs before the save).

## 1. New facts of this pass

| # | Fact | Source | Tag |
|---|---|---|---|
| 1 | Departure order in `GameStates`: scene draw off, travelling loading screen, store buffs and opportunities for travel, stash the household; **start of a trip:** `LoadSaveManager.SaveTravel()` (the home world) and then `Bin.ExportHouseholdForTravel`; **end of a trip:** export, `Household.MoveToPreviousTravelerHousehold()`, send the rest home, `SaveTravel()` (the travel world); then `GotoState(TravelDeparture)` | `GameStates.cs` around 1560-1690 | [verified] |
| 2 | Travellers cross as a household bin export (`Bin.ExportHouseholdForTravel` / `ImportHouseholdForTravel`), not as Sim objects | same, 2059 on | [verified] names; "no live Sim-object state crosses" [inferred] |
| 3 | On the return, `ImportTravellingHousehold` looks up each imported description by id in the home world and calls `MergeTravelInformation` and `MergePregnancyInformation` on the one it finds; a home copy without a Sim object is instantiated. So **the home world keeps a copy of every traveller during a trip** | `GameStates.cs` EndVacation branch | [verified] merge; that the copy has a Sim object in the home `.nhd` [inferred from fact 1: the save runs before the export] |
| 4 | `MoveToPreviousTravelerHousehold` destroys the travellers' Sim objects and moves their descriptions into a "previous traveler" household of the travel world. So EA itself leaves a copy of a traveller in the world it visited | `Household.cs` 3868 | [verified] |
| 5 | `AgingManager.Enabled` returns false whenever the game is in a vacation or university world: nobody ages there | `AgingManager.cs` 559-566 | [verified] |
| 6 | `SimDescription.AgingEnabled` is a saved flag bit (0x40); its setter adds or removes the description in the aging manager | `SimDescription.cs` 939, 3657 | [verified] |
| 7 | `Household.PrepareToBecomeActiveHousehold` instantiates every member without a Sim object at the home lot entry (boarding-school pupils excepted). Its only caller is `PlayFlowModel` (choosing a household to play) | `Household.cs` 4232-4275, one caller | [verified]; "no such rescue at a plain save load" [inferred: other paths not searched, F0 item 5] |
| 8 | A boarding-school pupil is a member without a Sim object and still ages (the aging pass arms its age-up alarm, without the message) | `AgingManager.cs` 1716-1756 | [verified] |
| 9 | `ScriptCore` declares 1,932 `extern` calls; 161 carry a `Vector3`, `Vector2` or `Matrix44` (`World` 66, `UIManager` 22, `Route` 19, `RouteManager` 8, `Camera` 8, `CASUtils` 8, `Objects` 7, `Slots` 5, others 18) | grep over the decompile | [measured], signature match only |
| 10 | The gameplay, object, store and UI assemblies declare about 394 fields of those three types (33 static) and about 45 generic collections of them | grep | [measured], approximate |
| 10a | **Correction (RB-1 census, §8.7.7 item 7):** fact 10 is too high. By a declaration parser over the same four assemblies: 326 fields of `Vector3` / `Vector2` / `Matrix44` (32 static), 25 generic collections, 20 arrays, 105 fields of structs that embed one. All seven script assemblies: 576 position-capable fields (72 static) in 326 declaring types | census script | [measured] |

## 2. Q6: the layout

### 2.1 What separate files buy and cost

| | Fact | Tag |
|---|---|---|
| Vanilla-loadable main world | a 2048 m world at origin (0, 0) is a stock EA world | [verified 006] |
| Every region inside the EA caps | 2048 m: 14-bit routing chunk, u16 paint index, physics root, 16-bit road counts all fit with room | [verified 006, 008] |
| Per-region memory | one region resident: heights 25 MB at 2048 m against 403 MB peak at 8192 m | [verified 019 §1.2] |
| Stock CAW opens every file | 2048 m needs no size gate lift, so a player can edit a region without our proxy DLL | [verified 002] |
| Cost in switch mode | a world load at every crossing: 43 s for a thin 2048 m world, more when filled; kill line 90 s | [measured 014], [inferred] |
| Cost in block and window mode | a second, derived world file per block on disk (37-39 MB of paint alone at 4096 m) and a rebuild step after an edit | [measured 004] |

Why 2048 m and not 4096 m per file: it is docs/019's region unit, every grid divides it (4 m type map, 16 m paint
tile, 32 m routing chunk, 256 m terrain cell, 512 m square), offsets that are multiples of 2048 m are the one
case the stitcher already handles [verified 004 §3.7], it needs no CAW patch, and it is the rebase step of §8.

### 2.2 Switch mode: the no-mod guarantee by construction

A crossing is EA travel between two EA worlds (docs/019 §4.2). The `.sims3` holds one `.nhd` per world, as for
any EA trip [verified s3 15]. The main world's `.nhd` is a plain EA save of a plain EA world; a region's `.nhd`
is a plain EA save of a 2048 m world. Nothing of ours is in either. Not settled: what an unmodded game does with
a save whose current world is a user-made region world (the `WorldName` of a custom world is `UserCreated`, and
EA's travel code keys vacation rules on the world type) [inferred, F0 item 6].

### 2.3 Block mode: can the modded game show main + regions as one world?

Yes, as a **derived world file**, not as a merge at load. Routing is never merged from parts: CAW rebuilds it
[verified 004 §3.3], and bounds, terrain and the routing graph are fixed at load [verified s3 320 §7.7]. So the
tool writes `block` worlds (2 x 2 regions = 4096 m, 4 x 4 = 8192 m) from the region files with the docs/004
stitcher, and the game loads a block instead of the main world when the mod is present. Rules:

- **The main world is the (0, 0) corner of every block that holds it.** World origin must be (0, 0)
  [verified 006], and then every position on main-world ground is the same number in the block and in the main
  world file. Regions extend toward +x and +z only.
- **Lot ids and object ids are the same in the region file and in every block** (§3.3), so saves, lot pages
  (docs/007) and imposters are keyed alike in all modes.
- The save must still open without the mod in the main world file. Three checks decide that; until they pass,
  a block-mode save is a mod-only save and the set's guarantee rests on switch mode.

| Check | Question | How | Kill |
|---|---|---|---|
| **C1** | What does EA's loader do with saved lot state for a lot id the world file does not have (region lot shells; their contents are paged out of the `.sims3`, docs/007) | static, lot load path around `0xC70320` and the lot table build; then one no-mod load job | a crash or a script error at load -> region lot shells must be kept out of the save (a save-hub step, s3 docs/353), or block saves stay mod-only |
| **C2** | A household Sim standing outside the main bounds at save time. s3 docs/361 N1 says no live household Sim is moved to make a save | static: EA's load fixup for a Sim at an invalid place; one no-mod load job | no safe EA fixup -> a save with a household Sim outside the main world is mod-only, and the save's description says so (Q-A, §12) |
| **C3** | The save names the main world; the mod must open the block in its place | static: the one place that turns the save's world name into a package open | more than a name swap is needed -> block saves name the block and are mod-only |

### 2.4 Recommendation

Region files + manifest are the truth. Blocks are build products (never edited by hand, rebuilt from the
manifest). Switch mode ships first; block and window follow on the same files.

## 3. File layout and the CAW pipeline

### 3.1 Files of a set

```
<set>/
  <set>.atlas.json            manifest (§3.2)
  <Set>.world                 the main world, grid (0, 0), 2048 m, loads in an unmodded game (no "_": docs/027 rule 8)
  <set>_r01_00.world ...      one per region, 2048 m, local origin (0, 0)
  blocks/<set>_b00_00_2.world derived: 2 x 2 regions from grid (0, 0)      (block and window mode only)
  proxies/<set>_r01_00.package  baked neighbour proxy, docs/019 §3          (switch mode only)
  src/<region>/               CAW source form (.world + Layers + Lots) kept by the author
```

World files go to `InstalledWorlds`; the manifest, blocks and proxies sit beside them or under the mod's own
folder [layout to settle with the installer]. Every world name is unique.

**Launcher rules (2026-11-26):** sets, manifests and sidecars must also load through the Apex launcher and its
restart host; the rules come from docs/027 §2, which settles the layout above: world files at the top level of
`InstalledWorlds` (installed by the Atlas tool, never through Apex's Add), unique names with no `"` and no `(k)`
suffix, the main world `<Set>.world` without `_`; `<set>.atlas.json`, `proxies\` and `src\` under
`ts3native\atlas\sets\<set>\`, never under `Mods\` or `Saves\`; each world file under 200,000 index entries and
4 GB; the main world stays 2048 m with version 3 paint; nothing of ours inside a `.sims3` folder. The tools spell
every name and path in one block (`NAMES`, `RULES` in `tools/world-regions.ts`), and `split`, `repair` and `check`
refuse a set that breaks these rules (§5.3).

### 3.2 Manifest

One JSON file, written only by our tools. Fields:

- `set`, `formatVersion`, `toolVersion`, `gridM` (2048), `heightScale`, `maxHeightM`, `seaLevelM`. **One height
  scale and one maximum height for the whole set**: each world file carries its own scale field and the samples
  are 16-bit [verified 004 §3.1, 018], so seam rows can only be bit-equal when the scale is shared.
- `regions[]`: grid x / z, file, `main` flag, `rev` (counts tool saves), file size and SHA-256, **edge hashes**
  (one per side: the height row in raw samples; the paint layer textures on the edge tiles; the gate list), the
  hash of the lot id list, the paint palette hash.
- `seams[]`: the two regions, the axis, the owner (§4.3), and `gates[]`: offset along the seam in metres, road
  type, width, the junction id on each side.
- `palette[]`: texture key -> set-wide layer number. Limits checked here: 256 layers and 65,536 tiles per world
  file [verified 004 §3.7], three layers per tile set for 8192 m blocks (docs/011).
- `blocks[]`: file, regions covered, and the region `rev`s it was built from (a block is stale when any differs).
- `ids`: the count of lot and object ids and a hash, for the uniqueness check.

### 3.3 Ids, continuity, shared resources

| Item | Rule | Tag |
|---|---|---|
| Lot ids | 64-bit, the lot's resource instance [verified 004 V-004-12, 005]. CAW makes them; the tool does not construct them. **Unique in the set**, checked at every pack; kept when a lot is carried into a block. A clash is re-keyed in the region file (about 36 resource types share the instance [verified 004]) as long as no save uses the set; after that the pack refuses | rule [new] |
| Object ids | same check (3,611 objects of four joined worlds had no clash [measured 004]) | [measured 004] |
| Heights | S + 1 samples per side; neighbours share the seam row. Equal in raw samples, by the shared scale | [verified 004 §3.2] |
| Paint | 16 m tiles, 256 values per tile, no sample is shared across a seam [verified 004 §3.7]. Continuity is the author's; the tool checks that the edge tiles of both sides use textures of the set palette | [verified 004] |
| Roads | per world resource 0x9063660E; roads are not joined across seams today [verified 004]. A crossing is a **gate**: on each side one road piece ends in a junction exactly on the seam at the same offset, heading across it. Switch mode: the gate is the crossing point (docs/019 §4.2 "placed at the edge they came through"). Block build: the stitcher merges the two junctions into one (new work in `world-stitch.ts`) | rule [new] |
| Routing | per file, always rebuilt by CAW (`RebuildRoutingData`), never copied | [verified 004] |
| Lots at a seam | a lot rectangle never crosses a seam (largest lot 64 m [verified 002]). A lot may touch a seam | rule [new] |
| Shared resources | paint textures and road types are merged by key when a block is built [verified 004 §3.7]; each region file stays self-contained, so copies cost disk only | [verified 004] |

### 3.4 Pipeline

| Step | Tool | State |
|---|---|---|
| 1. Author | CAW on one region (stock CAW, 2048 m), or on a block through the harness / proxy `winmm.dll` (docs/009 §7) | harness built; proxy designed |
| 2. `split` (only after block authoring) | `tools/world-stitch.ts split`: the inverse of `stitch`: crop heights, paint, mask, roads, lots and layer lists per region at multiples of 2048 m; cut roads at seams into gates | new; simpler than the join (everything is aligned); blocked like the join on the paint header block and object transforms [verified 004 §3.7] |
| 3. Seam repair | `world-stitch.ts repair` (§5.2) | new |
| 4. Routing + export per touched region | CAW harness job per region: open, `RebuildRoutingData`, save, export | job types exist (docs/009 §8 items 3, 4 open) |
| 5. Pack | `tools/world-pack.ts`: CAW save -> installable `.world` [built, docs/017]; then the manifest is restamped | pack built; manifest new |
| 6. Blocks, proxies | `world-stitch.ts stitch` from the manifest; proxy bake (docs/019 §3) | stitch built for four worlds; bake new |

The harness runs steps 3-5 **on every CAW save** (a post-save step of the host, docs/009 §3), so a set that was
only ever edited through the harness is always consistent.

## 4. World edits

### 4.1 Who can change what

| Edit | Touches | Seam effect | Answer |
|---|---|---|---|
| CAW, region file, through the harness | that file | heights, paint, roads at its edges | repair on save (§5.2); neighbours' blocks and proxies marked stale |
| CAW, main world, stock CAW by hand | the main world file | its two seams | the main world owns them: the next repair run moves the **neighbours** to it. The modded load closes those neighbours until then (§5.1) |
| CAW, region file, stock CAW by hand | that file | as row 1, but no repair ran | modded load: check, close on unequal seams; repair command fixes |
| In-game terraform, build, buy | the save only. Saves hold no terrain; in-game height edits are per-lot floats [verified 018] | none on files. A lot edge follows the world terrain [community], so a lot at a seam cannot lift the seam row [inferred] | nothing to do |
| In-game Edit Town: place, move, delete a lot | the save only (lot state of that world's `.nhd`) | switch mode: none; the neighbour's baked proxy shows the file state, not the save [inferred] | switch: nothing. Block and window: **veto a placement whose rectangle crosses a manifest seam** (hook on the game's lot placement test; the CAW twin is `0x1023EDD0` [verified 002], the game site is not located) |
| Player lot near a seam | as above | none | allowed up to the seam |
| A road across a seam | two files | gate list of the seam | author both ends; repair pairs them, or closes the gate (§5.2) |

### 4.2 What must stay consistent

Seam height rows (raw samples); set height scale, maximum height and sea level; gate pairs; palette membership
of edge tiles; set-wide lot and object ids; region size and origin; the manifest's hashes and `rev`s; blocks and
proxies against the `rev`s they were built from. Routing portals are per file and are consistent whenever CAW
rebuilt routing after the last height or road change (`rev` of the routing step is in the manifest).

### 4.3 Seam ownership

**The low side owns the seam**: the region for which the seam is its maximum-x or maximum-z edge. The owner's
row is copied; the other side is blended to it. The main world is at (0, 0), so it is the low side of both of
its seams. Consequences: one rule with no special case, **the main world file is never written by a tool**, and
an unmodded player's main world can never be changed by a repair run.

A save made against an older `rev` of a region: lot ids unchanged and no height change under any lot -> nothing
to do. Otherwise the region is "changed under the save", which is the same case EA has when a world file is
edited under a save [community]; the sidecar's region line (docs/019 §4.3) carries the `rev`, and the mod offers
to reset that region's saved state, after bringing home any household Sim frozen in it (§6.5).

## 5. Repair before load

### 5.1 The check (modded load, every time)

In `atlas.asi`, before the world package is opened. Per region file: size and time against the manifest; on a
difference the SHA-256; on a difference the edge hashes. Results:

| Result | Action |
|---|---|
| Files match | load |
| File changed, all seams of it still equal its neighbours | load; log; the changed hashes go to our sidecar, not into the set (the game never writes world files or the manifest) |
| A seam differs, a gate lost its pair, an id clash, a stale block | that **region is closed**: no crossing into it, no proxy drawn, its block is not used (switch mode serves the rest). One message names the region and the repair command |
| The main world file itself changed | load it; every seam it owns is re-checked against the neighbours, which close if unequal |
| Manifest missing or unreadable | main world only |

Never refused: the main world, and the save. A household Sim whose placement points into a closed region is
shown greyed as "region unavailable" and can be brought home (§6.5): that is our "clean up our damage on load".

Without the mod there is no check and nothing to see: the game loads the main world file and knows no regions.

### 5.2 The repair (tool, not game)

`world-stitch.ts repair <manifest>`, run by the harness after every CAW save and by hand for edited files:

1. **Seam heights:** copy the owner's row; blend the other side with the stitcher's seam rules (band, `--slope`,
   `--smooth`, sea floor; docs/004 §3.2 [built]). The band stops at the nearest lot rectangle.
2. **Gates:** pair road ends within 1 m of the same offset; snap the non-owner's end; a road end with no partner
   closes the gate (logged), it is not an error.
3. **Palette and ids:** recompute, check the limits of §3.2.
4. **Routing:** every region whose heights or roads changed goes through the CAW routing job (§3.4 step 4).
5. **Blocks and proxies** of touched regions are rebuilt; the manifest is restamped last (write beside, rename).

Refused, with the region left closed: the blend would move terrain under a lot by more than 0.05 m (the
stitcher's `drop-seam` test [verified 004]); a region whose size, origin, height scale or maximum height differs
from the set; an id clash once a save uses the set; a palette or tile count over the limits.

The game cannot do step 4 (only CAW builds routing), which is why the game does not repair.

### 5.3 Built: split, repair, check (2026-11-26, tools only, no CAW or game run)

`tools/world-regions.ts`, reached through `world-stitch.ts` (Node >= 22.18, no npm deps):

```
node tools/world-stitch.ts split <block.world> --set <Set> --root <root> [--sea 0] [--game-worlds <dir>]   <root> = Documents\Electronic Arts\The Sims 3
node tools/world-stitch.ts repair <manifest> [--band 96] [--slope 0.5] [--save-uses-set | --no-save-uses-set] [--game-worlds <dir>]
node tools/world-stitch.ts check <manifest> [--json] [--game-worlds <dir>]   exit 1: a region closed or the set refused
# worlds: <root>\InstalledWorlds\<Set>.world, <Set>_rXX_ZZ.world; manifest: <root>\ts3native\atlas\sets\<Set>\<Set>.atlas.json
node tools/world-stitch.ts split|repair|check --self-check              synthetic worlds; plain --self-check runs all
```

- **split** cuts heights (raw samples, so seam rows are bit-equal by construction), bounds and `0x06CE4804` sizes,
  paint header cells (re-keyed; the undecoded cell block stays valid because every region keeps the whole layer
  list), paint and mask tiles, roads (a piece crossing a seam refuses the split; a junction on a seam lands in both
  regions and is the gate), terrain cell keys, the block-free `0x06DC847E` 4 m grid, lots with every resource under
  their id (lot record position made local; a lot crossing a seam refuses), layer lot lists. R is written empty
  (routing `stale` until the CAW job). Layer object data (`0x4D1A5589`, `0x04A4D951`) stays in the main region only.
  Undecoded types are carried whole into every region.
- **Manifest** as §3.2 with these choices: the edge hash per side has three parts (height row, paint edge tiles, gate
  list), so seam equality compares the height part only; per region the lot and object id lists (the check needs
  them for clashes); `saveUsesSet` (set by `repair --save-uses-set`; the game never writes the manifest);
  `seaLevelM` from `--sea` (where a world stores its sea level is not known, docs/004 Q4); `blocks: []`.
- **repair** in owner order (x + z ascending): owner rows copied raw, the non-owner blended with the stitcher's band
  and slope cap (no `--smooth` or sea rule: the owner row is fixed); per line the band stops at the nearest lot; edge
  rows are stamped last so corners agree. Gates paired within 1 m and snapped (junction and piece ends); unpaired ends
  close the gate, logged. A lot id clash is re-keyed in the later region (every resource of that instance, layer lot
  lists) while no save uses the set. Palette: new keys appended. Written regions get `rev` + 1 and routing `stale`.
  The manifest is restamped last (write beside, rename). Refusals leave the region unwritten and `closed` in the
  manifest: terrain under a lot moving more than 0.05 m, size / origin / height scale / max height unlike the set, a
  lot id clash once a save uses the set, an object id clash (object data not decoded, so no re-key), paint over 256
  layers or 65,536 tiles. A refused main world stops the run.
- **docs/027 rules** (`pathRules`, `nameRules`, `fileRules`, `setRules`): manifest at `ts3native\atlas\sets\<set>\`, not
  under `Mods`, `Saves` or a `.sims3` folder; set name without `_` or `"`; region names as `NAMES`, no `(k)` suffix, none
  twice; each world file under 200,000 index entries (DBPF header) and 4 GB; the main world 2048 m with version 3
  paint and mask. Worlds are found by name in `InstalledWorlds`, then in the game's Worlds folder (`--game-worlds`); a
  name in both folders with different contents breaks rule 8. split refuses before writing (set name, path, grid) and
  after (file rules); repair logs `SET REFUSED` and exits 1; check marks the set refused and closes every region but
  the main world.
- **Write safety (rule review of 2026-11-26):** split and repair refuse while `TS3W`, `TS3`, `CAW` or `AtlasCawHost`
  runs (or when the process list cannot be read). split refuses when the manifest or any target name already exists in
  `InstalledWorlds` or the game's Worlds folder. repair runs the docs/027 set rules first and stops on any failure; the
  main world is grid (0, 0) / `<Set>.world`, never the manifest flag (a flag that disagrees breaks the set rules).
  Order in repair: ids (refusals and re-key), then seam heights, gates, palette, writes. Save use: `--save-uses-set`,
  then the sticky manifest flag, then a scan of `Saves\*.sims3` for `<world>_0x<8 hex>.nhd` naming a world of the set
  (sets the flag); when the scan cannot tell (no `Saves` folder, unreadable), a lot id clash is refused unless
  `--no-save-uses-set`. Writes: the manifest first with the touched regions `pending`, then the regions, then the final
  manifest; a rerun after a crash logs the pending regions, bumps their `rev` and keeps their routing `stale`; check
  closes a pending region. Every write is staged in `sets\<set>\` (same volume) and renamed, retried on EPERM / EBUSY /
  EACCES (AV scanner); no write lands under `Saves`, in a `.sims3` folder or in the game's Worlds folder. One log line
  per step and per refusal, with the reason.
- **check** (`checkSet()`, the reference for MR-4 in `atlas.asi`): size and time, then SHA-256, then edge hashes.
  Result per region: `ok`, `drift-logged` (changed, seams still equal; the new hashes are returned for the sidecar)
  or `closed`. An unequal seam or a lost gate closes the non-owner side, so the main world is never closed; an id
  clash closes the changed region; a missing or unreadable manifest gives main world only.

Self-checks: name regexes; split (four 256 m regions from a 512 m block: seams, owner, gate, lots at and across
seams, a road crossing refused, grid and set-name refusals); repair (non-owner raised, main edited by hand, corner
region, lot at the seam refused, band stopping before a lot 20 m in, size refusal, gate snap and close, lot id re-key
and the saved-set refusal, object id clash, palette append, main refused); check (missing / bad manifest, time-only
change, drift, owner-side seam change, missing file, refused region; docs/027: entries, bytes, main size, manifest
under `Mods`, a name in both world folders, a file found only in the game Worlds folder, main paint version 4);
names (region, copy-suffix, set-folder, `.nhd` and process regexes, path and name rules). Review cases: split with origin
5, 0, a root under `Saves`, existing targets in either world folder, CAW running; repair with a missing and an
unreadable file, a height scale and a max height difference alone, both paint limits, a set-rule refusal (nothing
written), the game running, a lying main flag, a world only in the game Worlds folder (write refused), save use
found by a scan / unknown / overridden, a crash mid-write and its rerun. Twelve mutations of the rules (lot limit, seam
compare, gate distance, paint version, index entries, Mods / Saves path, pending close, save scan, existing
target, busy process, pending mark, main flag) each fail the self-check.

Round trip on `AtlasCawFlat_4096.world` (scratch root, not in git; docs/027 layout: four files in `InstalledWorlds`,
main `AtlasFlatRt.world`, manifest under `ts3native\atlas\sets\AtlasFlatRt\`): split into four 2048 m regions, 12.7 MB and one
lot each, 2 s; `world-gen.ts` check of each: 2048 m sizes, heightmap 2049, 64 + 128 terrain cells, R 64 x 64 chunks
with no bad refs. repair: nothing written; check: 4 ok. A 30 m hill put on region (1, 0) at its west seam: check
closed (1, 0) only (exit 1); repair moved 108,426 samples, rev 2, routing stale; check: 4 ok (exit 0).

Gaps: no CAW open of a region file yet (MR-2 job); lot sub-resources other than the lot record, and the per-cell
`0x033B2B66` / `0xAE39399F` bodies, are not re-positioned or rebuilt (CAW rebuilds the cells; lot contents need a CAW
open to prove); layer objects are not cut (transforms not decoded); `0x00B2D882` and other undecoded resources are
copied into every region; the block form of `0x06DC847E` is refused; road width is not decoded, so a gate pairs on
offset and road type only; blocks and proxies (rebuild, staleness) not built; the installer step (copy into the
real `InstalledWorlds`, docs/027 rule 7) and the `.sims3` / save-side rules beyond the manifest path are not part
of these tools.

## 6. Q7: the frozen left-behind Sim

### 6.1 What "exact" means here

A household Sim B left in region R while the player continues elsewhere is, when fetched, **what EA's own save
and load of R makes of it**: the same guarantee a vanilla household member has who stays at home during a trip.
No model, no catch-up, no far record (`Excluded`, s3 docs/345 §10); `[Experimental] HouseholdToo` never applies.

### 6.2 Can EA's "away" states be reused?

| EA state | What it is | Frozen? | Use |
|---|---|---|---|
| **Travel: the world that is not loaded** | its `.nhd` holds everything, and nothing in it runs; in the travel world aging is off for everyone [verified, fact 5] | **yes, exact** | this is the freeze: B stays in R's `.nhd` |
| The home copy of a traveller | description (and Sim [inferred]) in the home world, merged at the return [verified, fact 3] | frozen in EA only because the home world is not running | the no-mod record of B (§6.3) |
| Free Vacation (Generations) | adults' Sim objects destroyed, descriptions stay in the household, an alarm brings them back after two days [verified s3 210] | no: descriptions keep aging [inferred from fact 8], dreams, opportunities and travel buffs are dropped [verified s3 210 #1] | not as the freeze. Proof that EA tolerates a member without a Sim object while home runs |
| Boarding school | member without a Sim object, skipped by the instantiate pass [verified, fact 7] | no: it ages [verified, fact 8] | gate pattern only (phone invites are blocked for pupils and early-departure Sims [verified `SimDescription` 5015]) |

### 6.3 The method: two records, one truth

At the switch out of R with B staying (the player takes the others, or nobody):

1. **Truth.** B is not in the traveller list. It stays a member of the travel household in R and R is saved by
   EA's travel save with B live in it. R is then "frozen" (docs/019 §4.3): no far machine runs on it. New
   against EA: EA's end-of-trip path moves the whole travel household out [verified, fact 4]; ours leaves B in.
   This is point (2) of docs/019 §4.3 again and RG-3 must show it.
2. **Home copy.** The main world already holds B's home copy from the day B left [verified, fact 3]. Nothing is
   written for B at the switch. This replaces "run EA's travel return for B" of s3 docs/361 §2.4: that path
   exports B (store buffs and opportunities, stash) **before** the travel world is saved [verified, fact 1], so
   it would change the truth to make the copy. Consequence, for Rodney: **without the mod B stands at home as it
   was when it left home**, not as it was when left behind (upgrade U1 below).
3. **Placement line** in the placement file (s3 docs/361 §2.4): Sim id, region, leave time. No Sim data.
4. **Hold in the main world, mod present.** While a placement line stands and the main world runs, the home
   copy is held still and out of play:

| State | Lives in | Who would move it in the running main world | Hold | Tag |
|---|---|---|---|---|
| Needs, motives, buffs, queue, posture | the Sim object | the Sim's own tasks | **frozen park**: the object is hidden and its tasks stopped, with the park mechanics the far-Sim work already has for NPC objects (s3 docs/324 T3: "object kept, hidden and inert; no tasks"), with **no model and no catch-up**; un-parked around every save by the save hub (s3 docs/353) so EA writes an ordinary Sim | [inferred]; census F0b |
| Aging | the description's aging state, ticked by the aging manager | `AgingManager` | take the state out of the manager's list while held; the saved flag bit (fact 6) is never changed, or a no-mod load would show a Sim that never ages | [verified] flag; list membership at save [inferred] |
| Alarms owned by the Sim or its description | global alarm list | the alarm clock of the main world | deadlines shifted by the held time at release; no alarm fires while held | [inferred] |
| Pregnancy | description + alarms | alarms | as alarms | [inferred] |
| Job and school attendance | occupation on the description, work alarms | career alarms in the main world | held members are skipped by the absence count; EA's own rule for travellers is read first | [inferred] |
| Bills, family funds | the household | the mailbox and the household at home | **not held**: they belong to the members who are at home and run as vanilla. Whether the amount counts members is checked | [inferred] |
| Relationship decay | relationship objects shared by two descriptions | the daily relationship update | pairs with a held member are skipped; contact with a held member is blocked the way EA blocks invites to pupils and early-departure Sims | [inferred]; gate [verified] |
| Wishes, opportunities, invites aimed at B | the other Sim's managers | - | untouched: for the Sims at home this is what a member away on a trip looks like in vanilla | [inferred] |

   **F0b (§11.2) replaces the Hold column where they differ:** the Sim-object row is one guard on EA's update
   pump plus its saved time stamp; alarms come off the queue and go back by rule R; stored times move by the
   held time; every hold is released before a save and applied again after it.

   The home copy is a copy. An error in the hold cannot damage the truth in R; it can only show in the no-mod
   record and in what the Sims at home see. That is why the truth is not kept in the main world.
5. **Fetch.** Choosing the greyed Sim switches to R (a switch that carries no Sim: point (1) of docs/019 §4.3).
   R loads as EA saved it. The main world is now the frozen one, natively.
6. **Coming home.** B crosses like any traveller: EA exports it from R and merges it into the home copy
   [verified, fact 3]. The mod releases the hold just before the merge (F0b, §11.2: before the home save of
   the fetch departure). The placement line is deleted.

Clocks: R's clock stood still, the main world's ran. B is younger than a Sim that stayed, by the held time.
That is what "frozen until fetched" means and what EA's own travel does (fact 5).

**U1 (optional, after F0):** bring the home copy up to the leave state by running EA's export and merge for B
*after* R's travel save, on state that is not saved again. Only if F0 shows the export leaves nothing behind in
the loaded world that the next save would write.
**F0 answer (§11.1 rows 6 and 10):** U1 in this form is out; a narrower form U1b is possible, and EA already
refreshes relationships, family tree and age stage of the home copy by itself.

### 6.4 No-mod load, lost files

| Case | Result |
|---|---|
| Load without the mod | B is an ordinary Sim on the home lot (the home copy). R's `.nhd` stays on disk, unused |
| Placement file lost or stale, mod present | the same: B at home. R is a far region again |
| The player then plays and saves | the stamp changes; the truth in R is orphaned. On the next modded load of R, B's stale twin there is removed with EA's own removal before R runs: our damage, cleaned up on load. Counter `frozenTwinDropped` |
| Region closed by the check (§5.1) or deleted | B greyed, "region unavailable"; "bring home" deletes the placement line, B continues from the home copy |

### 6.5 Fallback ladder

F0 (§11.1) found no static reason for step 2 or 3; both stay as the answer to a failed RG-3 or F0b.

1. As above. 2. RG-3 shows EA cannot save a travel world with a traveller left in it: the truth becomes EA's
travel export of B, held unmerged (EA's returned-traveller state: lossy for queue and motives, but EA's own).
3. The hold census (F0b) finds a system that cannot be held without a saved change: the household crosses
together (docs/019 §4.3 fallback) and no Sim is ever left behind.

## 7. Crossing without a loading screen: can the switch run off thread?

### 7.1 EA's switch, as traced

Managed side [verified, fact 1]: scene draw is switched off first, the loading screen goes up, the household is
exported, the source world is saved (`SaveTravel`, the same native save as every save: `0xAB1030` through
`0x742A95` [verified s3 353]), then the game state machine leaves the world (`TravelDeparture`), loads the
destination and runs `ImportTravellingHousehold`. The native teardown and load were not traced by thread in this
pass; the split below is from what each part touches.

| Part | Off the sim and main thread? | Why | Tag |
|---|---|---|---|
| Reading the destination world package and `.nhd` | yes: read ahead into the OS file cache, no hook needed | plain file I/O | [inferred] |
| Package index and RefPack decode | yes for bytes we hand over; EA's own decode runs where the loader calls it | needs a loader hook that takes ready buffers | [inferred] |
| Heights, paint tiles, terrain cells: decode | yes (decode); the install into the terrain objects is main-thread work (allocation `0xAA8640`, cell table loader `0xC2DC70`, paint loaders [verified 015, 017]) | single terrain object, raw-pointer readers | [verified 015] holders; thread [inferred] |
| Lot pages (docs/007) | yes: read, decompress, id check (docs/019 §T.2) | our own format | [inferred 019] |
| Saving the source world | no | the save walks every script object on the sim thread | [verified s3 353] |
| World teardown | no | destroys every object, the routing world, the lot manager, the script world; one of each exists [verified 019 §1.2] | [inferred] |
| Routing world, footprint grid, lot manager build | no | single objects sized and filled at load [verified s3 320 §7.7] | [inferred] |
| Script world load (Mono) | no | one script VM, single-threaded | [verified, project constraint] |
| Lot loads, lot vtable `+0x24` `0xC70320` | no; one lot per slice is the unit (docs/019 §T.2) | sim thread, begin / create / bind / post-load | [verified 016] |

### 7.2 Answer

A full EA world switch without a loading screen is not reachable by moving work off thread: the switch is
"destroy the only world, then build the only world", and both halves are sim-thread and main-thread work with
drawing switched off by EA itself. Off-thread work shortens it (read-ahead of the destination files is free and
worth doing in switch mode: package S-1, §9) but something must cover the gap.

**The way to cross without a loading screen is to not switch**: keep both sides in one EA world.

- **Block mode (§2.3):** main + neighbouring regions are one EA world; the region files are storage. Crossing is
  the paging of docs/019 §T.2 and §4.1: decode on workers, instantiate one lot per sim-thread slice, 1-2 lots
  per second. Limit: the extent of one EA world, 8192 m with the docs/008 / 010 patches (the 16-bit chunk forms
  of the planner, docs/019 §0).
- **Past that extent: the window mode of §8.** The world is a window over the region grid that recycles far
  slots; this needs the live rebase.

## 8. Live rebase: the sliding window

docs/019 §1.1 said a live re-centre is not feasible because there is no list of position holders. That is a
missing design, not a limit: we patch in memory. This is the design.

### 8.1 The window

- The EA world is 8192 m (origin (0, 0), the docs/008 / 010 patches). Live content sits only in the top binade,
  **[4096, 8192) on x and z**: a window of 2 x 2 regions. Slots hold regions of the manifest grid.
- A **slide** moves the window by one region (2048 m) on one axis: every position changes by exactly 2048 m,
  the regions of the far column are dropped (paged out, or frozen with their `.nhd` in switch terms), the kept
  column moves over, the new column is loaded into the freed slots.
- **Why the top binade: every shift is exact.** A float in [4096, 8192) has a step of 2^-11 m (0.49 mm) over the
  whole range. Adding or subtracting 2048 to a value that stays inside the range is exact in f32. In a window at
  [0, 8192) only shifts toward smaller numbers are exact; a shift up from [2048, 4096) rounds by up to 0.24 mm,
  which a household Sim's position must not do. Heights (y) and rotations are not touched. [verified by the f32
  format; no measurement needed]
- **Second gain: a position is recognisable by value.** Inside the window every absolute x and z is at least
  4096; offsets, directions, sizes, `Vector3.Zero` and the out-of-world markers are not. §8.3 and §8.6 use that.
- **Trigger:** viewer point within 768 m of a window edge, hysteresis 512 m (after a slide it is 1280 m from the
  opposite edge). The window follows the selected Sim. View past the window edge is proxies and fog, as in
  switch mode. A household Sim that ends up outside the window is the left-behind Sim of §6, frozen with its
  region.
- Cost of using a quarter of an 8192 m world: the footprint grid is sized for 8192 m (67 MB against 17 MB
  [inferred 006]); heights load on demand (s3 docs/360). Content memory is 2 x 2 regions, less than level 1.

### 8.2 Census of position holders and the method for each

**P** = permute a grid-indexed table by a whole number of cells (2048 m is a multiple of every grid); **S** =
shift in place, one write pass; **R** = rebuild from source; **I** = intercept at the reader.

| Holder | Known sites | Method | Tag |
|---|---|---|---|
| Object and Sim transforms (native) | **found (RB-0, §8.7.1):** the Transform component (bit `0x1`, 0x40 bytes) of every object in the object service `[0x11DC350]`: local rotation `+0x10`, local position `+0x20`, parent `+0x30`; world getter `0x958EE0` | S: walk the id hash (1,033 buckets at service `+0x10`, chain through `object+0x10`), shift x and z of `+0x20` where the parent is 0 and the value is in the window; children are relative and stay | [verified s3 45, 79; re-read] |
| Rig pose root (animated objects, Sims) | Animation component (bit `0x4`) `+0x24` -> pose block; `0x940430` compares the block's root with the transform and publishes it through `0x959670` | S in the same object pass; left alone, the next animation update acts on the old place | [verified] compare and publish; offsets inside the block [inferred] |
| World component (lot and room of an object) | mask `0x11ECF08`; lot id `+0x8 / +0xC`, set from the position by `0xC8B140` -> `0xC68990` | none: no position stored, same lot after the shift | [verified] |
| Steering component | **read (RB-1, §8.7.7 item 1).** The 0x110-byte block holds no position: scalars, the agent base at `+0x08` (body, brain), path references `+0x58 / +0x5C`, and at `+0x10C` the avoidance field (0xC0 bytes): segment list `+0x08` (0x40-byte nodes, two points at `+0x10 / +0x20`), history list `+0x14`, centre `+0x30`, radius `+0x48`, distance map `+0x50`. Bodies read the position through the entity each update; they store velocity | **R with EA's own two calls** per agent: the teleport notice (component virtual `+0x34` -> `0x85B430`: clears the history, sets `+0xA5`) and the field reset `0x85CB90` (the field update `0x85D980` runs it first on every update anyway). Body slots that may hold a point (rail body `+0x100`, motion record matrix): S on typed slots | [verified] block, field, notice, reset, simple body; other bodies [inferred] |
| Footprint component, Sim component | **read (RB-1).** Footprint block 0x78 bytes (`0x946FB0`): no position; the private polygon `+0x38` is object-local [verified s3 89]. The routing footprint objects it owns are in the lot table (row below) | none | [verified] |
| Render copy of object transforms | scene object table (0x409 buckets by object id, lookup `0x6FDFB0`) and the scene object vector `Scene+0x04..+0x08` [verified s3 48]. **Scene model layout (RB-1, §8.7.7 item 4):** world matrix `+0x80..+0xBF` (translation row `+0xB0`), parent matrix `+0xC0`, world bound `+0x70`, a list at `+0x40` re-placed on every write, sub-objects `+0x1F8..+0x1FC`, dirty bit `+0x208`. Virtual `+0x20` (`0x6F51C0`) compares 0x40 bytes and calls the writer `0x6FCF50`; virtual `+0x28` (`0x6FCFC0`) is the parented form | **in place through the model's own writer** on the main thread: read `+0x80`, add the step to `+0xB0`, call `0x6FCF50`. No message, no post, no script event; bound and list follow by EA's code. Pending transform messages are drained first | [verified] layout and writer; drain [inferred] |
| Frame database (sim-to-render interpolation) | `0x693780` interpolates between sim frames [verified s3 48] | cut: no interpolation across the slide | [inferred] |
| Scene quadtree | box from the ini line, default `0x10795A8` / `0xEC9CD0` [verified 006]. **Static:** `Scene+0x2C` (0xA0 bytes: box `+0x50`, extent `+0x30`, depth `+0x60`, 0x30-byte nodes), filled once after a load by `0x6E4770` (<- `0x6E8360` <- `0xEC9CD0`); later objects are culled linearly [verified s3 48] | R: run the builder `0x6E4770` again on the main thread after the shift, same box | [verified] builder; cost [inferred] |
| Physics tree and shapes | root `0xFEFBCC`, reader `0x682337`, insert `0x6818F0` [verified 006]. Physics world `[0x11CF490]` -> realm `+0x8`: every shape in the vector `+0x8..+0x10`, loose quadtree `+0x4`; shape position `+0x10`, tree link `+0x48` [verified s3 33]. The insert drops a shape with x, y or z outside [0, root] | S on `shape+0x10`, then EA's re-insert `0x6819B0` per shape; node boxes belong to the fixed root and stay | [verified] |
| Routing graph: chunk table | chunk position = origin + chunk corner, no origin term in the costs [verified s3 99]; routing quadtree `0x62F8A0` / `0x6646F0`. Graph object `world+0x54`: chunk offset table `+0x08` (u32 per chunk), record area `+0x0C`; a record holds its place as an offset inside the chunk and its neighbours as relative chunk steps (3 bits each for dx and dz) [verified s3 99 §1.2-1.4] | P on the offset table and on the per-chunk colour index `+0x18`: chunk (cx, cz) -> (cx - 64, cz). **No record is rewritten.** New column: records appended to the record area; colours by EA's flood `0x66CE10` | [verified s3 99] layout; append and re-flood [inferred] |
| Routing: lot portal records | position `+0x50 / +0x54`, 14-bit chunk `+0x4C`, 3 writers, 7 readers [verified 010] | S for the position; the chunk field is rebuilt from the position by the docs/010 hooks | [verified 010] sites |
| Routing: plans in flight | planner nodes hold 16-bit chunk + 16-bit waypoint [verified 010]; world A* `0x676260` [verified s3 15]; 64-byte path node: x, y, z at `+0x00`, portal object id `+0x20` [verified s3 99 §3] | no search during a slide: the slide holds the routing lock `world+0x918` and drains the s3 route worker first; plan-time records (start, goal, candidate and blocker-query points as x / z pairs) do not outlive a plan | [verified] node layout and lock |
| Routing: finished routes | **container found (RB-1, §8.7.7 item 2).** A route is the native peer of a script `Route`: handle type `0x25` in the script host's handle table (`0x74B2C0`, lock `0x1004124`). Route: path list `+0xE0`, current path `+0xEC`, destination matrix `+0x100..+0x13F`, vectors `+0x70 / +0x80 / +0x90`, destination container `+0x144` [verified s3 93; stores re-read]. Path (0x190 bytes): 48-byte nodes `+0x98..+0xA0` (position `+0x00`), vectors `+0xC0`, `+0x110`, `+0x130`, `+0x150`, blocker records `+0xD0..+0xD8` (40 bytes, **x and z as two floats at `+0x18 / +0x1C`** [verified s3 94]), interest points `+0x170`. **No chunk reference is stored in a finished path** (nodes hold scalars only [verified s3 94]). A followed path is also held by the steering component (`+0x58 / +0x5C`) and outlives a replan [verified s3 93] | S on the typed slots; enumeration = every live script `Route` (the managed walk meets them) plus the two path references of each steering component, each path shifted once (visited set) | [verified] layouts; destination container records [inferred] |
| Per-lot routing data, footprints | lot table of the lot planner `[world+0x95C]`, hash `+0x48..+0x50` [verified s3 60]. **RB-1 (§8.7.7 item 2): a lot's routing data is lot-local** (quadtree per level, cells, rooms, in-room search; origin at the lot corner [verified s3 98]). World-space parts of an entry: the two lot matrices `+0xA0..+0xDF` (world to lot) and `+0xE0..+0x11F` (lot to world), copied in `0x630CF0` from the lot's builders `0xAB2F00` / `0xAB2E30`. The entry of the world lot (`0xC88FD0`) is skipped there and works in world space | lots: **none** for the graph; **R** for the two matrices (copy from the builders again, after the lot row). World lot: **P** on its trees (child pointers moved at the 2048 m depth; nodes hold no coordinates) + **S** on the cached polygons of its footprints; EA's polygon invalidate `0x80E0B0` is **not** used (it empties fill-once polygons). RB-2: §8.7.8 items 1, 4 | [verified] lot-local, matrices, tree layout, polygon frame (RB-2) |
| Water and footprint grid | one allocation, built at `0xC2A370` [verified 015] | P (block move by whole cells) | [inferred] |
| Heights | one allocation `0xAA8640`, 8 raw-pointer sites, sampler `0xC29C60`; optimizer copy `0xC883E0` [verified 015] | P: move the kept rows or columns (17 MB per 2048 x 4096 m strip), write the new strip | [verified 015] holders |
| Terrain cells and their meshes | table `0xC2C0D0`, loader `0xC2DC70`, key `0xC2EDF2` (z << 16 \| x) [verified 006, 017]; meshes are cell-local [verified 004 V-004-7] | P for the table, re-key, S for each cell's transform | [inferred] |
| Paint | per-layer table of one entry per 16 m tile, 256-byte block per tile, class vtable `0x1076334`, readers `0xC22360`, `0xC23800`, `0xC22EF0` [verified 015] | P: move table entries; tile blocks are tile-local and stay | [verified 015] layout |
| Terrain type map, world-builder layer 0 | `0xC2B580`, `TerrainData+0xA8`; `0xC6BAB0`, `0xC6BBC0` [verified 015] | P | [inferred] |
| Lot positions, bounds, lot hash grid | lot vtable `0x1065268`, hash key `0xC688A0` [verified 006, 016]. Lots are `WM+0x9C..+0xA0` (`WM` = `[0x11ECBC4]`); per lot: float bounds `+0x134..+0x148`, integer bounds `+0x154..+0x160`, origin `+0x190 / +0x198` [verified s3 38; integer bounds read in `0xC68680`], **lot-to-world matrix `+0x1B0..+0x1EF`** (RB-1: written only by `0xAB8CF0`, which also posts the lot-moved message `0x41F88AC`). Index `WM+0x1D8`: 16 m cells, key z << 16 \| x, rebuilt by `0xC68680` under the lock `WM+0x228` whenever `WM+0x1CC` is set | S on the three field groups of each lot, then **EA's lot-moved call `0xAB8CF0`** with the shifted matrix, then set `WM+0x1CC`: EA rebuilds the index at the next query | [verified] |
| Lot imposters, lot renderer | `LotRenderer+0x370`, show path `0xAD9F80`; models are lot-local [verified 021]. **RB-1 (§8.7.7 item 5):** the lot renderer caches lot-to-world `+0x1F0..+0x22F`, world-to-lot `+0x1B0..+0x1EF`, a point `+0x1A0`, filled at `0xAEA440`. Its message handler `0xAE97C0` takes `0x41F88AC` -> `0xAE4870`: both matrices, the three models of one holder through their virtual `+0x20` (`0xAD9CE0`), bounds (`0xAE3970`) | **R by EA's lot-moved message** (one `0xAB8CF0` per lot, lot row above) | [verified] handler; that the three models are the imposter set [inferred] |
| Lot detail geometry (walls, floors, roofs) | **RB-1 (§8.7.7 item 5): lot-local under a model matrix.** The three lot renderer builders `0xAE3290`, `0xAE41C0`, `0xAE5000` set each model's transform to `LotRenderer+0x1F0` through virtual `+0x20`. The floor render manager has its own `0x41F88AC` handler (`0xAA5270`, `0xAA5D30`); wall and roof managers have none | covered by the render row: every root scene model's matrix is shifted, which is right for lot-local and for world-baked vertices alike. A model with a zero translation is counted (`bakedModels`) and its lot rebuilt by EA's message `0x519BAB5` | [verified] three builders; walls and roofs under them [inferred] |
| Road network | **new holder (RB-1).** `World/RoadNetwork/*` and `World/Road/*` allocations at `0xB7446A`..`0xB7F9F9`: intersections, splines, bridges, stickers, a spline partition | S on element boxes and positions + EA's partition re-insert; fallback R: EA's clear-all and loader with the window offset (RB-2, §8.7.8 item 2) | [verified] owner, header, partitions, world space; spline slots open |
| Ponds | pond list `WM+0x100..+0x104`; `0xB5FC40` passes a world x, z straight to the polygon test on `pond+0x480` | S on the vertex vector `+0x21C`, `+0x230` and the lookup origin (`+0x480` is a cell lookup); script `PondInfo` is only a local (RB-2, §8.7.8 item 2) | [verified] world space |
| World bounds, camera bounds | reader `0xC65E00`, `WM+0xB4..+0xC4` [verified 006] | unchanged: the window's extent does not move | [verified 006] |
| Camera | camera manager `[0x11E9400]`, camera object at `+0x8C`; position getter = virtual `+0x34`, position-and-target setter = virtual `+0x2C` (the bodies of the script calls `0x73D410` / `0x73D550`). Copies: world terrain `+0x110`, `WM+0x3A0`, 10-entry speed ring `WM+0x310` [verified s3 38] | S on the controller slots with the range test, velocities zeroed (the setter `0x974770` lerps and clamps: not used); S on the copies, speed ring cleared. The active controller is at `[0x11E9400]+0x14` then `+0x8C` (RB-2, §8.7.8 item 6) | [verified] |
| Audio emitters, effects | Audio component (bit `0x4000`): cached world position `+0x10..+0x1C`; `0x9436A0` re-reads the transform every audio update and sends a position command per playing sound when it moved past a threshold. Effect emitters are objects: the `Swarm` position call `0x776930` writes the object's transform (`0x959D30`) | audio: none needed, the next audio update corrects every playing sound (S on the cache saves the burst); emitters: the object pass; live particles R (unparented effects restarted under the fade, §8.7.8 item 6) | [verified] audio cache and emitter path; particle layout open |
| Render side, Apex bridge | world matrices arrive per frame; history and instance tracking are keyed on world position [inferred] | a "camera cut" for the frame of the slide; Apex's area: proposal with proof | [inferred] |
| Managed: fields, statics, arrays, collections | 326 fields of the three vector types (32 static), 25 collections, 20 arrays, 105 embedding-struct fields; 326 declaring types [measured, RB-1 census, fact 10a]. `Sim`, `GameObject`, `SimDescription`, `Household` declare none | S by a **typed-field index** and a linear block walk, no mark (§8.7.7 item 7) | [measured]; walk [inferred] |
| Managed: collections keyed by a position | `Vector3.GetHashCode` is x ^ y ^ z, so a shift moves the bucket. Three long-lived: `Route.AddDestinationLocationCallbacks` (SimIFace `Route.cs` 286, static), `FireFightingJob.mPossiblePlacementPositions` (72), `Sim.IsPointSafelyRoutable.mRoutableCache` (`Sim.cs` 44375) | **re-key**: take the pairs out, shift, insert again; the routable cache is cleared | [verified] |
| Managed: `Lot.mWorldToLotTransform` | `Lot.cs` 630: a world-to-lot matrix, its translation is not a position and fails the range test | R: fetched again from the native lot | [verified] |
| Managed: routes | `Route` 19 and `RouteManager` 8 calls; the plan is native | with the native path, above | [inferred] |
| Managed: alarms and events with positions | objects on the managed heap | typed walk | [inferred] |
| Managed: locals of yielded script tasks | task stacks: per yielded task state, one saved cell per depth at `state+0x3C + 4 * depth` (`+0x20` arena base, `+0x24` arena size, `+0x28` this) [verified s3 130 §1.6, §10.5]; locals untyped in the arena | §8.5: range-tested scan of each cell's arena block (RB-2, §8.7.8 item 7) | [verified] layout; types [inferred] |
| Positions kept as two floats, or packed | **counted (RB-1, §8.7.7 item 3).** Script side: none (no x / z float pair fields, no integer casts of a position, `LotLocation` is lot-local tiles). Native side: listed with a method each in §8.7.7 item 3 | per form | [measured] script; native [verified] per row there |
| Saved positions | the `.sims3` | none: the save hub slides the window back to the save's origin slots before the native save (exact both ways, §8.1), or the sidecar records the window origin. Saves follow block mode (§2.3) | [inferred] |

### 8.3 The cheapest complete approach

**Permute + shift; no reader intercepts; nothing recomputed.**

- An origin offset at "a few choke readers" does not exist as an option: every consumer of a position is a
  reader. The script boundary is a finite set (139 world-space calls: 161 of fact 9 minus `UIManager`), but
  translating there needs script space and native space to differ, and then one of them leaves the top binade
  and a position stops being exact on the way across. It is kept only as a reserve (§8.5, lag shim).
- The step of 2048 m turns every table into a block move or a pointer re-hang. Only the lot hash and live
  particles are rebuilt.
- **Managed walk:** enumerate live objects through our own collector work (s3 generational GC lane), and for
  each class with a field, element or boxed value of the three vector types (table built once from metadata)
  shift the values whose x and z are both in [4096, 8192). The range test is what makes the walk safe without a
  hand-made list of "which fields are positions".
- **Proof of completeness, the vacated-range scan:** slide before the new column is loaded. Afterwards no
  absolute x (or z) may remain in the vacated half [6144, 8192). Scan process memory, native and managed, for
  floats in that range: each hit is a missed holder or a look-alike (pointers in `0x45C00000-0x45FFFFFF` are
  the main look-alike). The hit list is triaged until every entry is explained. This replaces the list that
  docs/019 said does not exist. Second proof: slide east then west must leave memory bit-identical.

### 8.4 Stall and threads

All game threads are parked at their own sync points (sim thread between tasks, render at the frame boundary);
the passes are raw memory work and can be split over cores while the game is parked [inferred].

| Pass | Size | Estimate [inferred] |
|---|---|---|
| Object transforms, scene and physics boxes | 20-60 thousand resident objects, 100 thousand nodes | 5-20 ms |
| Table moves (heights strip, grids, type map) | 17-70 MB | 10-40 ms |
| Routing chunk table, portals, paths, lot hash | thousands of records | 1-5 ms |
| Managed typed walk | 100-300 MB heap | 100-400 ms, the cost of one full mark; less on several cores. **RB-1: 10-40 ms** with the typed-field index and a linear block walk (§8.7.7 item 7) |
| **Total** | | **about 0.15-0.6 s**, once per 2048 m of travel; a fade of 0.5-1 s, or a hitch of that size with no fade. Counted per item in §8.7.4: 0.15-0.65 s. **After RB-1 (§8.7.7): about 0.05-0.25 s; after RB-2 (§8.7.8): 0.05-0.24 s** |

Off thread and outside the stall: reading and decoding the new column's regions (heights, paint, cells, routing
chunks, lot pages) before the slide; paging its lots in afterwards as in block mode.

### 8.5 Household Sims stay exact

- Every value is shifted exactly (§8.1), so a household Sim's position, route and targets are the same place.
- **Locals of yielded script tasks** are the one holder with no types. A stale position there sends a Sim
  2048 m off. Rule: before a slide the stacks of every household, selected and unknown-scope Sim's tasks are
  scanned for the position pattern (two in-range floats 8 bytes apart). A hit **vetoes** the slide; look-alikes
  only delay it. The scan starts 1024 m before the edge and the hard line is 256 m, so there are hundreds of
  metres of travel to find a clean moment.
- NPC tasks with a hit are reset by EA's own reset; the slide is under a fade, so no NPC is seen mid-change.
- No clean moment before the hard line: the window does not slide. The Sim meets the window edge as in switch
  mode (EA's world switch, loading screen), counter `slideVetoed`. Never a forced slide on a household Sim.
- Reserve if clean moments are rare (measured first, RB-1): the **lag shim**, native slides now and scripts
  later, with the 139 boundary calls translating in between. Exact only while script positions stay under
  8192, so it buys at most the 768 m of the trigger band, and it adds every native-to-script position path that
  is not a call signature. Built only if RB-1 says so.

### 8.6 Verdict

**How:** permute-and-shift under a short fade, in the top-binade window, with the typed managed walk, the stack
veto and the vacated-range scan as the completeness proof. Seamless to 8192 m needs no rebase (block mode); past
8192 m the window gives an unbounded region grid with a 4096 m live window. Effort about 27-48 h and 11-16 jobs
after level 1 runs (§9). Risks in order: task-stack locals, completeness of the native census, routing plans in
flight, the Apex history reset.

### 8.7 RB-0 results (2026-11-26, static)

Steam 1.67 `TS3W.exe` copy, capstone and Ghidra headless; EA 1.69 not checked. No game run. Most stores were
already mapped in s3 docs 33, 38, 45, 48, 60, 79 and 99; this pass re-read the functions named below and joined
them to the census. **[verified]** here = read in the disassembly or decompile in this pass; **[verified s3 NN]**
= taken from that doc. The §8.2 table carries the per-holder result.

#### 8.7.1 The object transform store: found

- **Container.** The object service, singleton `[0x11DC350]` (getter `0x938B50`): an id hash of 1,033 bucket
  heads at service `+0x10`, chained through `object+0x10`, object count at `+0x1038` [verified s3 45]. An
  object is one block: header, component mask at `+0x2C`, component pointers from `+0x34` in bit order, then the
  component bodies [verified s3 45]. There is no fixed stride; the hash is the enumeration.
- **The transform.** Component bit `0x1` (mask global `0x11E9158`, lookup `0x935770`), 0x40 bytes, 16-byte
  aligned: owner `+0x04`, local rotation `+0x10`, local position `+0x20` (x, y, z, w), parent object `+0x30`,
  flags `+0x34` [verified s3 79; the writes at `+0x10` and `+0x20` and the publish re-read in `0x959670`]. With
  no parent, local = world. A child's world transform is composed on every read (`0x958EE0`, position out at
  `+0x10` of its result, wrapper `0x959000`) and nothing is cached per child [verified s3 79]. So **the shift
  touches root objects only**: x and z of `+0x20`.
- **Lots are not in this store.** A lot is a node of the world manager's list (§8.2 lot row).
- **What a script position write does besides the store** (`0x744E30`, the body of the `Objects` position
  call) [verified]: (1) sets flag bit 1 and sends the render message through `0x958430`; (2) fires object event
  `0x0E`, whose only native handler is the slot component's child notify [verified s3 50, 79]; (3) asks the
  world component for the lot at the new place (`0xC8B140`); (4) tells the steering agent. Physics shapes and
  routing footprints are moved by their owners on separate calls [verified s3 33, 60], not by the transform.
- **So a raw shift needs these followers, and no others were found:** the rig pose root, the render copy, the
  physics shape, the audio cache (corrects itself), the steering and footprint data, the routing footprint.
  The world component needs nothing. Running EA's setter per object instead of a raw write is **not** the
  method: it fires a script event per object (world event `0x11` on a lot change [verified s3 62]).
- **Out-of-world objects** (inventory, hidden) keep a position outside the window and are skipped by the range
  test of §8.1 [inferred: the marker value was not read].

#### 8.7.2 Derived values a shift would break

| Value | Why it breaks | Answer |
|---|---|---|
| Rig pose root | `0x940430` compares the pose block's root with the transform each animation update and publishes | shift both in one pass |
| Scene quadtree membership | static tree, built from object boxes at the end of a load | rebuild with EA's builder (§8.2) |
| Scene model matrix and bounds | the renderer's own copy, fed only by messages | EA's transform message per root object, or in place |
| Physics tree link | a shape's node depends on its position | EA's re-insert per shape |
| Lot index (16 m cells) | keyed on integer lot bounds | set the dirty flag, EA rebuilds |
| Lot integer bounds `+0x154..+0x160` | second copy of the float bounds | shift both |
| Lot portal chunk field (`+0x4C`, 14 bits) | chunk number of the position | rebuilt by the docs/010 hooks |
| Routing colours (connected components) | the new column changes connectivity | EA's flood |
| Audio position cache | compared with the transform | none: corrected by the next audio update |
| Camera speed ring, terrain camera copy | one sample 2048 m away reads as a fast pan and would stream lots | clear the ring, shift the copies |
| Frame interpolation | old and new sim frame 2048 m apart | no interpolation on the slide frame |
| Sort keys | none found: the scene bins are filled and sorted every frame [verified s3 48] | - |

#### 8.7.3 Threads and locks

- **Sim thread owns:** object service and transforms (no lock anywhere in the lookup path [verified s3 45]),
  physics writes (other threads post to the sim thread [verified s3 33]), the routing world, the managed heap.
- **Main thread owns:** the scene, the scene object table and the quadtree (no lock; single owner plus the
  message queue [verified s3 48]), the cull jobs (up to five, joined inside the draw), world terrain update,
  lot renderers and imposters, lot scoring; the camera [inferred].
- **Other threads:** the s3 route worker, job manager jobs, the audio mixer (fed by commands, holds its own
  copies), resource loading.
- **Locks to hold for the slide:** routing world `+0x918` (recursive; every footprint writer and every plan
  takes it [verified s3 60]); lot index `WM+0x228`; the frame lock `FrameDb+0x48` and the render message lock
  `FrameDb+0xD0` [verified s3 48]; the footprint component lock [inferred, named in s3 45]. Physics, the object
  hash and the scene have **no lock** [verified s3 33, 45, 48]: for them the answer is parking, not locking.
- **Where the slide runs: one thread does all of it.** The sim thread, between two script tasks, makes the
  synchronous call to the main thread that EA uses for world load, save and lot removal (`0x7D98C0`
  [verified s3 38]); the handler on the main thread runs every pass, native and managed, while the sim thread
  is blocked in that call and the main thread is outside the draw and the cull jobs. Before the call: drain the
  route worker and wait for the job manager to go idle. No second thread writes, so the lock-free stores are
  safe. Passes that are plain memory moves can still be split over helper threads inside the handler.
  [inferred design; the call primitive and the owners are verified]
  **Corrected in §8.8.1:** EA's synchronous wait runs the waiting thread's queued jobs (lot adds included), so the
  slide posts async and waits on its own event; and `+0x918` is taken inside each routing pass by the thread that
  runs it, not by the sim thread before the hand-over.

#### 8.7.4 Stall, counted on a filled 4096 m window

Counts: 4 regions, about 600 lots (docs/019: about 2,400 at 8192 m) [inferred]; about 140 objects per lot
(s3 docs/50: 284 objects in 2 lot adds [measured, 2 lots]) and about 10 thousand world-layer objects per region
[inferred], so **about 125 thousand objects with every lot resident, 20-60 thousand with paged lots**; routing
chunks 128 x 128 = 16,384 in the window (table of 65,536 for the 8192 m world), about 39 thousand waypoints
(the s3 docs/320 generator at 4096 m); terrain cells 16 x 16 = 256; paint tiles 65,536 per layer.

| Pass | Items (paged ... all resident) | Estimate [inferred] |
|---|---|---|
| Object walk: root transform, rig pose root, audio cache, steering | 20-125 thousand objects | 1-8 ms |
| Render copy by EA's message (post + main-thread handler) | one per root object | 15-150 ms; in place instead: 1-8 ms |
| Scene quadtree rebuild | once, 20-125 thousand scene objects | 5-20 ms |
| Physics: shift and re-insert | 25-150 thousand shapes | 5-25 ms |
| Table moves (heights strip, footprint and water grid, type map, paint and cell tables) | 17-70 MB | 10-40 ms |
| Routing: chunk table and colour index (256 KB), record append, flood, lot routing data, portals | 16,384 chunks, about 39 thousand waypoints, 600 lots | 5-20 ms |
| Lots: three field groups, index dirty flag, camera, copies | 600 lots | under 1 ms |
| Managed typed walk | 100-300 MB heap | 100-400 ms |
| **Total** | | **0.15-0.5 s with paged lots; 0.25-0.65 s with every lot resident and the message path** |

*Superseded by §8.7.7 (RB-1): 0.05-0.25 s.*
The managed walk is still the largest pass. The native side is 30-250 ms, and its upper half is the render
message path, which the in-place form removes. The §8.4 range stands, with the upper end moved from 0.6 to
0.65 s.

#### 8.7.5 Blockers turned into designs

| Was | Now |
|---|---|
| "No single transform store" (kill criterion 8, first half) | One store, one walk (§8.7.1). Cleared |
| "Finished paths hold chunk references that cannot be offset" (kill criterion 8, second half) | Graph records hold relative references and are never rewritten; an absolute chunk number changes by a constant per slide. Cleared for the graph; the finished-route container is still to be located (RB-2) |
| The scene quadtree is static, objects are not re-hung | Rebuild with EA's own builder after the shift |
| No handler moves the render copy, the physics shape or the footprint when the transform changes | The slide moves each store itself; the list of followers is closed in §8.7.1 and proved by the RB-1 scan |
| Physics drops any shape outside [0, root] on any axis | The window lies inside [0, 8192) with the docs/006 root patch; a slide never puts a kept shape outside |
| Stores without locks (object hash, physics, scene) | One-thread slide inside EA's synchronous main-thread call (§8.7.3) |
| Lot detail geometry (walls, floors) may be built in world space | If it is: EA's own rebuild of the detailed view (message `0x519BAB5` [verified 021]) for the few active lots, imposter shown meanwhile; if lot-local: one matrix per lot. Read in RB-2 |
| Per-lot routing data (rooms, portals, footprint polygons, per-lot quadtree) has no field list | S by the list the RB-1 scan gives over the lot table; fallback: EA's per-lot routing rebuild for the lots that hold data, spread over the frames after the slide with those lots closed to routing |

#### 8.7.6 Still open after RB-0

Status after the RB-1 static pass (§8.7.7):

1. Matrix and bounds offsets inside the scene model. **Closed** (item 4).
2. Frame of the lot detail geometry and of terrain cell render nodes. **Closed for lots** (item 5); terrain cell
   nodes are covered by the render row whatever their frame (item 6).
3. Field list of per-lot routing data, the steering component and the footprint component. **Closed**; the
   world lot's quadtree layout closed in RB-2 (§8.7.8 item 1).
4. Container of a finished route and its chunk references. **Closed**: no chunk reference is stored (item 2).
5. Camera lerp and tether state; the particle store of running effects. **Closed for the camera** (§8.7.8
   item 6); particle layout open, with an EA restart as the method.
6. RB-0 item 5 (positions as two floats or packed). **Closed** (items 3, 7).
7. EA 1.69 addresses. Open.

#### 8.7.7 RB-1 static pass (2026-11-26)

Steam 1.67 `TS3W.exe` copy (capstone, Ghidra headless) and the local script decompile; EA 1.69 not checked; no
game run. Each item: where, layout, method, tag. **P** / **S** / **R** as in §8.2. Offsets are from the start
of the named block. "Typed slot" = a known vector field, shifted when x and z are in the window; the range test
is never applied to raw memory, because pointers in `0x45800000-0x45FFFFFF` read as floats in the window.

**Item 1. Steering and footprint components.**

| What | Where and layout | Method | Tag |
|---|---|---|---|
| Steering component block (0x110) | init `0x957000`: vtables `+0x00`, `+0x08` (agent base, `0x1044590`), `+0x3C`; path references `+0x58 / +0x5C`, count `+0x60`; a list head `+0x68`; state `+0x94`; speeds `+0xC0 / +0xC4`; on-screen byte `+0xC8`; timer `+0xE0 / +0xE4`; avoidance field pointer `+0x10C`. **No vector field** | none | [verified] |
| Avoidance field (0xC0, ctor `0x85D590`) | segment list `+0x08` (nodes of 0x40 bytes, 16-byte aligned: two points at `+0x10` and `+0x20`, a flag `+0x30`), history list `+0x14`, centre `+0x30` and radius `+0x48` (`0x85B340`: box centre of the segment points), distance map `+0x50..+0x60`, dirty bytes `+0xA4 / +0xA5` | R: EA's teleport notice (component virtual `+0x34 / +0x38` = `0x9549B0` -> `0x85B430`: frees the history, sets `+0xA5`) and EA's reset `0x85CB90` (frees segments and map, zeroes the centre). The field update `0x85D980` calls the reset at its entry (`0x85D994`) on every update, so only the history outlives an update | [verified] |
| Bodies (factory `0x956850`: animated Sim 0x260, car 0x100, bicycle 0x100, paddle boat 0xF0, rail 0x130, simple 0xA0) and brains (0x28-0x38) | built with a pointer to the owner's entity interface; the simple body reads the position through it each update and stores displacement / dt at `+0x80` (a velocity). Base body vectors `+0x20`, `+0x30`. Rail body `+0x100`: a point copied from a vector of 32-byte records. Motion record of the animated body: matrix at `+0xD0..+0xFF` | S on the typed slots `+0x100` (rail) and the motion matrix translation; velocities and directions fail the range test by value | [verified] simple body; the rest [inferred] |
| Enumeration | every steering component registers with the locomotion manager `[0x11D9140]` (`0x83AB40` in the init); also reachable per object through component bit `0x100` in the object walk | same object pass as the transform | [verified] |
| Footprint component (0x78, init `0x946FB0`) | pointers, flags `+0x40 / +0x41`, a float `+0x44`, three vectors of ids; private polygon `+0x38` in object-local space | none | [verified]; `+0x38` [verified s3 89] |

EA's own answer to a moved object is the pattern used here: the script position write only sends the notice
above to the steering side (§8.7.1), and the transform event `0x0E` re-makes a private routing footprint
(`0x9470B0` -> `0x8334A0` [verified s3 89]). For a slide the footprints of objects on lots need nothing
(item 2); only objects with a private polygon on the world lot take EA's re-make.

**Item 2. Per-lot routing data and routes.**

- **Lot entries are lot-local.** Quadtree per level (`0x62F8A0`: box from the lot footprint's rectangle), cell
  graphs, rooms and the in-room search work in lot coordinates from the lot corner [verified s3 98 §15]. Nodes
  go to world space only when a plan is written out (`0x62F140`). A slide moves a lot and its objects by the
  same step, so lot-local data is unchanged. Footprint polygon caches (`[fp+0x38] + level * 0x24`, valid byte
  `+0x20`) are lazy and have EA's invalidate `0x80E0B0`; whether a cached polygon is lot-local or world-space
  was not read, so every cache is invalidated (one byte per level) [inferred safe: rebuilt on first use].
  **Corrected in RB-2 (§8.7.8 item 4): not safe; world-lot polygons are shifted instead.**
- **Two matrices per entry** (`+0xA0`, `+0xE0`): copied from the lot in `0x630CF0` [verified]. Method: copy
  again from `0xAB2F00` / `0xAB2E30` after the lot's own fields moved. They are built from the lot origin and
  angle on each call, so nothing else is cached there [verified, `0xAB2E30` body].
- **World lot.** `0x630CF0` skips the lot returned by `0xC88FD0`; its entry keeps identity matrices [verified],
  so its quadtree and the footprints of off-lot objects are in world space [inferred]. Method: P by whole cells
  + invalidate. **Open: the tree's node layout** (`0x6646F0`); closed in RB-2 (§8.7.8 item 1). Fallback with no layout: EA's per-object re-make
  `0x8334A0` for each off-lot object with a footprint; exact but about 10-30 us each [inferred], so it is the
  fallback and not the plan.
- **Finished routes.** Rows "Routing: finished routes" of §8.2. `0x74B2C0` [verified]: a handle with top byte
  `0x25`, the lock `0x1004124`, the script host's table (virtual `+0xCC`), route = entry - 4. Path ctor
  `0x8204B0` [verified]: node vector `+0x98` ("mNodes"), obstacle vector `+0xD0`, distance map `+0xE8..`,
  interest points `+0x170`; vector stores at `+0xC0`, `+0x110`, `+0x130`, `+0x150` in its methods
  (`0x81F480`..`0x821CD0`). Route: vector stores at `+0x70 / +0x80 / +0x90` (`0x7521B0`) and the matrix
  `+0x100..+0x13F` (`0x74FF40`, `0x758BA0`, `0x7606E0`).
- **Plan-time state** (search nodes, start and goal records, candidate records with u16 chunk + u16 waypoint,
  the closed list per chunk, the goal point set) lives inside one plan [verified s3 99]; no plan runs during a
  slide. The lot-edge connectivity map `W+0xA4` is keyed by waypoint reference (chunk, waypoint): cleared and
  rebuilt with the colour flood [inferred].

**Item 3. Positions as two floats, packed or quantised (native).**

| Form | Where | Method | Tag |
|---|---|---|---|
| Chunk number (14 or 16 bits) + waypoint index | graph tables, portal record `+0x4C`, plan records | P on the tables, constant per slide; portal field by the docs/010 hooks | [verified s3 99, 010] |
| Waypoint position as an offset inside its chunk | graph record area | none: relative | [verified s3 99] |
| z << 16 \| x cell keys | lot index (16 m), terrain cell table (256 m) | lot index: EA rebuild (dirty flag); cell table: P and re-key | [verified 006, 017] |
| Integer tile bounds | lot `+0x154..+0x160` | S (integers, whole tiles) | [verified RB-0] |
| x, z float pair | path blocker record `+0x18 / +0x1C`; goal and start records of a plan | S for the blocker record; plan records do not outlive a plan | [verified s3 94, 99] |
| Tree position by value | physics loose quadtree link `shape+0x48`; scene quadtree; world-lot routing quadtree | re-insert; rebuild; P (item 2) | [verified RB-0]; routing tree [inferred] |
| Grid index | height, paint, type map, water and footprint grids | P by whole cells | [verified 015] holders |
| Hash of a position | none found in the routing, scene or physics code read; script side: three dictionaries (item 7) | re-key | [inferred] native negative; [verified] script |
| Sort keys | none persistent: scene bins are sorted per frame [verified s3 48]; goal scores are per plan | - | [verified s3 48, 99] |
| Our own caches (s3 mod) | height cache, lot-transform snapshot, routing snapshots keyed by position or lot | cleared by a slide hook in the mod | [inferred] |

**Item 4. Scene model matrix: in place.** Model 0x2D0 bytes, vtable `0xFF97F8`, base vtable `0xFF9D00`
[verified]. `0x6FCF50` (the writer behind virtual `+0x20`): stores four rows at `+0x80..+0xBF`, runs `0x6FCBD0`
(world bound to `+0x70`, then `0x705B70`), sets `+0x208 |= 1`, runs `0x6FC9E0`, then `0x6FAF40` and `0x6FCD80`
on the list at `+0x40` [verified]. So the in-place pass is one call of EA's writer per root model with its own
matrix plus the step; nothing is posted and the frame database is not involved. EA's message per root object
(`0x958430`) is no longer needed and its 15-150 ms leave the stall. A raw write of `+0xB0` and `+0x70` alone
would be 1-8 ms but leaves the `+0x40` list stale; not used.

**Item 5. Lot wall, floor and roof geometry: lot-local under a per-model matrix.** Evidence [verified]: the lot
holds its lot-to-world matrix at `+0x1B0`; the lot renderer copies it to `+0x1F0` (`0xAEA440`); the three
builders that create its scene models pass `+0x1F0` to the model's transform virtual. EA has a native
lot-moved path: `0xAB8CF0(lot, matrix)` stores `lot+0x1B0` and posts `0x41F88AC` (skipped when `lot+0xC9` is
set; for such a lot the slide calls the handler body `0xAE4870` itself); the lot renderer's handler updates
its two matrices, three models and its bounds; the floor render manager handles the same message.
Wall and roof managers do not, so EA's path alone does not move the detail
models of an active lot [verified: four uses of the id in the image]. The render pass of item 4 moves them: it
shifts every root model. That is also right for a model with world-baked vertices, with one exception: a model
whose matrix is the identity and whose vertices EA re-bakes later. Rule: a root model with zero translation is
not shifted, it is counted, and its lot gets EA's detail rebuild (`0x519BAB5`, handled in the same `0xAE97C0`).

**Item 6. Terrain origin, water, imposters (re-read).**

- **Terrain origin:** none to move. The height sampler `0xC29C60` indexes the array from the world minimum,
  which stays (0, 0); the window's box does not move, tables are permuted [verified sampler; rest §8.2].
- **Terrain cell nodes:** scene models, moved by the render pass; the cell table is re-keyed (§8.2). The frame
  of the vertices does not matter for a pure translation (item 5 argument) [inferred].
- **Water:** the sea is a height (`0xC61670`), no position. Ponds: §8.2 row. Lot water (elevation layer, pond
  part flags) is per-tile lot data, lot-local [verified tags `Lot/LotTerrain/*`; layout not read].
- **Imposters:** lot-local models under the lot matrix; moved by EA's lot-moved handler [verified handler].
- **New holder: the road network** (§8.2 row). Layout not read.

**Item 7. Managed side.** Census by a declaration parser over the seven script assemblies [measured]:

| Scope | Fields | Static | Direct | In embedding structs | Arrays | Collections |
|---|---|---|---|---|---|---|
| All seven assemblies | 576 | 72 | 415 | 115 | 20 | 26 |
| Gameplay, objects, store, UI | 476 | 40 | 326 (32 static) | 105 | 20 | 25 |

- By assembly: gameplay systems 228, UI 177, SimIFace 83, objects 53, store 18, ScriptCore 9, metadata 8.
  326 declaring types. 18 embedding structs, among them `GameObjectHit`, `LotCorners`, `PathData`, `PondInfo`,
  `PortalRoutingSpec`, `RouteInterestPoint`, `RoutePlanResult`, `BoundingBox`, `World.FindGoodLocationParams`.
  `Matrix44` is four `Vector4` rows; only the last is a position.
- **Per-Sim and per-object positions are native only:** `Sim`, `GameObject`, `SimDescription` and `Household`
  declare no vector field [measured].
- World holders that matter: `InteractionInstance.mSavedTargetPosition` (inherited by 4,935 interaction
  classes), terrain interaction destinations, `GameObjectHit.mPoint`, the `Route` fields,
  `RouteContext.mPrevDestObjPosition`, `StreetParking.ParkingSpot.Position`, camera persisted data, weather
  (`ThunderData`, world centre), `Lot` (four fields), jig and car start positions. Statics that can hold a
  world position: five (`Route.AddDestinationLocationCallbacks`, `Jetpack.mJigStartLocation`,
  `IntroTutorial.mCouchStartPos`, `Terrain.RunDebugPath` start / end, `PieMenu.sGameObjectHit`); 31 of the 72
  statics are constants.
- **No untyped positions:** no x / z float-pair fields, no integer built from `.x` or `.z` [measured].
  `LotLocation` is lot-local tiles (`World.cs` 3667) [verified]. Alarm entries were not read one by one: an
  alarm's payload is its callback's target object, which the index types like any other class [inferred].
- **Keyed by position:** §8.2 row (three dictionaries, re-keyed). `PuddleManager.mPuddleAlarms` is keyed by
  `LotLocation` and stays.
- **Range test in managed data:** misses `Lot.mWorldToLotTransform` (fetched again) and, by design, any
  position outside the window; markers stay out (`Vector3.OutOfWorld` = -20000 on each axis, `Invalid` =
  +infinity, `Vector3.cs` 10-12). False positives need both coordinates at or above 4096: colours and HSV
  cannot; UI pixel pairs could only on a screen 4096 pixels high, so the UI assembly's types are left out of
  the index.

**The walk without a mark.** The 100-400 ms of §8.4 was the price of tracing the heap. Tracing is not needed:

1. **Typed-field index, built once per assembly load** from runtime metadata (class -> fields -> type and
   offset; s3 docs/199, 290): per class the list of (offset, kind) with embedded structs flattened, element
   kind for arrays of the vector types and of embedding structs, and per-class static offsets. Built from
   metadata, not from this census, so compiler-made classes and mods' classes are in it. About 6,000 classes
   with subclasses [measured upper bound], of which 4,935 share one inherited field.
2. **Linear block walk.** Every heap block is visited through the collector's own block iterator
   (`0xE4B850`, block header layout verified in s3 docs/199); word 0 of each object is tested against a hash
   set of the indexed vtables. Pointer-free blocks are walked too (`Vector3[]` and classes without references
   live there). A boxed `Vector3` carries the type's own vtable and is found the same way. No pointer is
   followed and no mark bit is written.
3. **Shift:** typed slots of the hits, range-tested. Live holders are thousands of objects (interactions,
   routes, lots, jigs, cars, one camera), under 2 ms.
4. **Not seen by the index:** locals of yielded tasks. Tasks are saved interpreter frames, not C# iterators
   (one `yield return` in all the script assemblies) [verified]; §8.5 stays as written.

Estimate [inferred]: the walk reads one word per object over 100-300 MB: 15-40 ms on one core, 5-15 ms on
four to eight. **Managed pass: 10-40 ms.**

**Stall, counted again** (same counts as §8.7.4; all [inferred]):

| Pass | RB-0 | RB-1 |
|---|---|---|
| Object walk: root transform, rig pose root, audio cache; steering notice and field reset | 1-8 ms | 1-9 ms |
| Render copy | 15-150 ms by message | 8-60 ms in place through the model's writer |
| Scene quadtree rebuild | 5-20 ms | 5-20 ms |
| Physics: shift and re-insert | 5-25 ms | 5-25 ms |
| Table moves | 10-40 ms | 10-40 ms |
| Routing: chunk table, colours, flood, portals, lot matrices, world-lot tree, cache invalidate, route paths | 5-20 ms | 6-25 ms |
| Lots: four field groups, EA's lot-moved call, index flag, camera, copies | under 1 ms | 1-3 ms |
| Road network, ponds | not counted | 1-5 ms, layout open |
| Managed | 100-400 ms | 10-40 ms |
| **Total** | 0.15-0.65 s | **about 0.05-0.16 s with paged lots; 0.1-0.25 s with every lot resident** |

The largest passes are now the render copy and the table moves; both are plain loops that split over helper
threads inside the handler (§8.7.3). A fade of 0.25-0.5 s covers the slide.

**Still open after RB-1** (all read in RB-2, §8.7.8; what is left is listed there).

1. Node layout of the world lot's routing quadtree (`0x6646F0`), for the P pass; fallback named in item 2.
2. Road network layout (splines, intersections, bridges, partition) and the pond polygon frame.
3. Body slots of the animated Sim, car, bicycle and rail bodies: which vectors are absolute.
4. Whether cached footprint polygons are lot-local (decides invalidate against nothing).
5. Camera lerp and tether state; the particle store of running effects (from RB-0).
6. The interpreter frame arena layout, for typing task locals (§8.5 uses the pattern scan until then).
7. Handlers of the floor render manager for `0x41F88AC` (bodies not read); `0x705B70` in the model writer.
8. EA 1.69 addresses.

Items 1-4 and 7 are closed by the RB-2 vacated-range scan if not read first: each is a typed store whose
misses show as hits in the vacated half.

#### 8.7.8 RB-2 static pass (2026-11-26)

Steam 1.67 `TS3W.exe` copy (capstone, Ghidra headless) and the local script decompile; EA 1.69 not checked; no
game run. Same form as §8.7.7: where, layout, method, tag.

**Item 1. World-lot routing quadtree: P, exact.**

- **Tree** (`LotQuadTree_SetBounds 0x6646F0`, one caller `0x62FA88` [verified s3 98 §15.7]) [verified]: bounds
  `+0x04..+0x10` (min x, min z, max x, max z, rounded outward to whole metres), owner planner `+0x20`, root node
  `+0x24` (released when the bounds are set again), search object `+0x28`, empty-space class `+0x2C` = 12,
  `+0x30` = FLT_MAX, root side `+0x38` = c x 2^(levels - 1), cell size c `+0x3C` (planner `+0xB8`, c = 1
  [verified s3 98 §15.7]), levels `+0x40`, level index `+0x44`.
- **Node** [verified `0x6653A0`, `0x66A040`; leaf entries s3 98 §3]: `+0x04` kind (bits 0-1: 0 leaf, 1
  internal), sub-cell masks, refcount byte `+0x07`; internal node: parent `+0x08` (set when a leaf is split),
  four children `+0x0C + 4k`, child k at cell offset (dx, dz) = (k & 1, k >> 1) (table `0xFEED3C`), a null
  child is empty space; leaf: the entry list `{FootprintMapEntry*, mask lo, mask hi}`. **No node stores a
  coordinate:** the walk cursor (`0x66A040`) derives the cell from the path (x and z cell index, depth, side
  halved per level).
- **Method P.** Root origin and side stay (the window box does not move). With c = 1 the depth whose cell side
  is 2048 m is d = levels - 12; a 2048 m step moves every depth-d subtree by one cell, whatever the margin
  offset of the root origin. The pass rewrites the child slots of the depth d - 1 nodes (create missing
  internal parents with EA's node constructor, the one the split path uses, `0x664CE0` [inferred name]) and the parent link
  `+0x08` of each moved subtree root; subtrees that leave the window are emptied by the column unload before
  the slide. Entry masks are relative to their leaf and stay. Before the pass: deferred inserts and removes
  flushed (pin and unpin every tree, `0x627100` [verified s3 94]). Cost: at most 8 x 8 cells at depth d,
  microseconds. The world lot's tree covering the whole window is [inferred] (the world lot's footprint
  rectangle `+0x174 / +0x178` was not read); the method holds for any tree size: a tree smaller than 2048 m
  has no depth d and is rebuilt by EA's re-insert of its footprints instead.
- Fallback `0x8334A0` per off-lot object is no longer needed.

**Item 2. Road network and ponds: world space.**

- **Road network** [verified]: world manager `[0x11ECBC4]+0x5C`, built in the world create `0xC622D0` (ctor
  `0xB7BD60`, loader `0xB80E40`), clear-all `0xB7DC30`. Element header: box `+0x10` (vec4), kind `+0x20`
  (spline 1 / 2, sticker 5); a sticker keeps its position at `+0x30`, copied raw from the resource with no
  matrix, so world space. Spatial index: four partitions at `RN+0x50 / +0x74 / +0x98 / +0xBC` (0x38 bytes,
  vtable `0x106F6F0`; world extent `+0x04 / +0x08` from `WM+0xB4 / +0xB8`, dirty byte `+0x0C`, hash `+0x14`),
  inserts `0xB7FB30` / `0xB80070` (from `0xB81EE0`, `0xB83DE0`), clear `0xB7B9A0`; readers: road ICs through
  `0xB85A20`, routing through `0x812340` -> `0xB866A0`.
- Method: **S** on the element boxes and positions, then clear and re-insert the partitions with EA's inserts,
  then the road chunk dirty path `0xB890C0` [inferred]; fallback **R**: EA's clear-all and loader with the
  window offset (tens of ms). The terrain road mask moves with the paint tables (P). Spline, intersection and
  bridge slots and the partition key were not read: they are the first misses the vacated-range scan would show.
- **Ponds** [verified]: pond 0x550 bytes, ctor `0xB605E0`, built from the world resource by `0xB63340`, both
  from the world-load callback `0xC6AEB0`. Fields: world manager `+0x214`, water level `+0x218`, vertex vector
  `+0x21C`, a vec4 `+0x230`; `+0x480` is a cell lookup with origin `+0x524 / +0x528`, cell size
  `+0x490 / +0x494`, built byte `+0x520` (builders `0xB62900`, `0xB62650`). `0xB5FC40` gives the same world
  x, z to the lookup and to the world-bounds clamp `0xC6A250`; no lot matrix on the path. Script `PondInfo` is
  only ever a local [verified grep]. Method: **S** on `+0x21C`, `+0x230` and the lookup origin (or shift the
  vertices and run the two builders again); the water model moves with the render pass. Cost 1-3 ms.

**Item 3. Vector slots of the non-simple bodies.**

| Body | Where | Vector fields | Method | Tag |
|---|---|---|---|---|
| Animated Sim (0x260) | ctor `0x84EFF0`, vtable `0x1027294`, update `0x853820` | the update and its four callees (`0x84AF20`, `0x852700`, `0x84B0C0`, `0x853500`) write no float field; sub-objects at `+0xAC`, `+0xC0`, `+0x114`, `+0x194` | none | [verified] store scan, depth 1; position read through the owner [inferred] |
| Car, bicycle, paddle boat (0x100 / 0x100 / 0xF0) | ctors `0x8565D0` / `0x8557A0` / `0x856AC0` on the vehicle base `0x85A100`; vtables `0x10274DC` / `0x10273D0` / `0x10275D4`; shared update `0x85A280` | `+0x20` velocity (`0x859980`), `+0x30` a rotation, `+0xA8..+0xC0` speeds and distances; the update reads both positions from the owner every call | none | [verified] |
| Rail (0x130) | ctor `0x857220`, vtable `0x1027690`, update `0x8572E0`, select `0x857030` | `+0x100` target track point (copied from a 32-byte record of the track table), `+0x114..+0x11C` a direction, `+0x120..+0x12C` indices and mode | S on `+0x100` (or EA's select `0x857030` again after the table moves) | [verified] |
| Motion object (0x160) | made in `0x955FB0`, ctor `0x854BA0`, vtable `0x1027390`; `0x8540F0` from `0x8550E0` | `+0xD0..+0x10F` four 16-byte rows copied from a route record, `+0xF0` also from owner virtual `+0x20`, `+0x110..+0x11F` one more row | S per row with the range test (rotations and directions fail it by value) | [verified] stores; which rows are positions [inferred] |
| **New holder: rail track table** | hash in the locomotion manager `[0x11D9140]` (lookup `0x83CE90`), values = vectors of 32-byte records, point at `+0x00`; script reads it through `0x74E630` | point per record | S on the points | [verified] lookup; world space [inferred]; writer not found |

Correction to §8.7.7 item 1: the "motion matrix `+0xD0..+0xFF`" belongs to the 0x160 motion object, not to the
0x260 body. Cost: under 1 ms.

**Item 4. Cached footprint polygons: frame of the tree they sit in.**

- **Cache** [verified `0x80E5B0`, `0x80E610`, `0x80EF80`, `0x80E690`]: `[fp+0x38] + level * 0x24`: `+0x00 /
  +0x04` vector of polygons (16-byte records, each a vector of 8-byte x, z points), bounds `+0x10..+0x1C`
  (min x, min z, max x, max z), valid byte `+0x20`.
- **Frame** [verified]: the insert `0x665C50` calls footprint virtual `+0x68` (`0x80E0E0`, all nine footprint
  classes) with the lot entry's world-to-lot matrix (`entry+0xA0`); it counts lot references in bits 26-30 of
  `fp+0x34` and on the first one calls virtual `+0xF0` (`0x80EC30`), which transforms every point and the
  bounds in place. The refill `0x80B060` re-applies `+0xF0` with `entry+0xA0` when that count is non-zero. So a
  footprint on a lot holds **lot-local** polygons; one in the world lot (identity matrix, §8.7.7 item 2) holds
  **world-space** polygons.
- **Correction to §8.7.7 item 2:** invalidating every cache is **not safe**. The rebuild `0x80E5B0` frees the
  points (`0x61EE20`) and calls the fill virtual `+0xF8`; in five of the nine classes (vtables `0xFEB5F8`,
  `0xFEB720`, `0xFEBA98`, `0xFEBBC0` = the private footprint, `0x1020AE8`) that slot is `ret 4`, and the lot
  footprint fill `0x80B060` drops its owner `fp+0x40` after the first build. An invalidate empties them for good.
- **Method:** lot footprints **none**. World-lot footprints **S** on every cached point and the bounds of every
  level, x or z by the step. A footprint whose lot count is above 1 (also in a lot's tree) keeps the frame of the
  tree it entered first, which is not stored: such footprints take EA's re-make `0x8334A0` (few: objects on a
  lot edge) [inferred]. Cost: about 1-3 ms for the world layer's footprints [inferred].

**Item 5. Floor render manager and `0x705B70`.**

- **Floor manager** [verified]: handler `0xAA5270`, case `0x41F88AC` at `0xAA535C`, behind the lot-id filter
  `0xAA5D30` (64-bit lot id at message `+0x08`). Per floor level (count `[this+8]+0x70`, base `+0x68`) it gets
  two floor pieces (`0xAA2430`) and `0xA9D000` calls the scene model writer (virtual `+0x20`) of the model at
  piece `+0x100` with the matrix at message `+0x10`. It caches no matrix of its own. EA's handlers write an
  absolute matrix, so running the lot-moved path after the in-place render pass gives the same result, not a
  double shift [inferred]. Method: covered by the render pass; nothing more.
- **`0x705B70`** [verified]: re-hangs the model in the scene quadtree (tree at model `+0x30`, then `+0x2C`,
  passed by `0x6FCBD0`): box test against the tree (`+0x40 / +0x50`), cell and node (`0x705670`, `0x7055D0`),
  and when the node differs from model `+0x1EC` it moves the model (`0x7062C0`: unlink `0x706200`, link
  `0x7054F0`, node-vector grow `0xC45E80`, which can allocate); a model outside the root is unlinked
  (`0x6FB490`). No lock, nothing posted: main thread only, which is where the slide runs (§8.7.3).
- **Correction to s3 docs/48 and to §8.7.2:** the scene quadtree is not static; EA's writer moves each model in
  it. The separate rebuild pass (5-20 ms) is dropped when the tree's root box covers the window (sizing at load
  `0x6E4770` not read); a model outside the root is still drawn through the linear cull path, a speed risk,
  not a correctness one [inferred]. Per model 0.3-1 us [inferred]; the 8-60 ms render row stays.

**Item 6. Camera and effects.**

- **Camera** [verified]: `[0x11E9400]` is the camera service; its controller glue is at `+0x14` (`0xF20C20`),
  the active controller at glue `+0x8C` (§8.2 had `+0x8C` on the service itself: corrected). Controllers: main
  `+0x94` and edit-in-game `+0xB0` (0x9F0 bytes, ctor `0x973B40`, vtable `0x1045CF8`), target `+0x98`. Getter
  `0x971620` returns `+0x770`. The setter `0x974770` writes target `+0x770` and eye `+0x780`, then lerps
  (`0x9743C0`, flag `+0x809`), casts a collision ray (`0x686FD0`) and clamps to the world bounds (`0xC6BBC0`):
  not exact, so **not used**. Position slots: `+0x650`, `+0x670`, `+0x6A0`, `+0x770`, `+0x780`, last good pair
  `+0x7A0 / +0x7B0`, follow point `+0x820` [inferred], bounds box `+0x840 / +0x850` (`0xAB4040`), `+0x870`;
  velocities `+0x7E0 / +0x7F0`. Method: **S** with the range test on all three controllers, velocities zeroed,
  plus the copies and ring of §8.2. Under 0.1 ms.
- **Effects:** a script `VisualEffect` carries a parent object id (`VisualEffect.cs` 329-330) [verified], so a
  parented emitter follows its object through the object pass [inferred]; its managed `mPos` / `mTargetPos`
  are typed fields of the managed walk [verified fields]. Live particles sit in the Swarm renderer (`0x720620`,
  the active particle sets), world space and layout not read [inferred]. Method: **R** per running unparented
  effect (stop and start under the fade), or none (old particles end within their life). 1-5 ms [inferred].

**Item 7. Interpreter frames of yielded tasks: layout read, scan bounded.**

- **Layout** [verified s3 130 §1.6, §10.5; s3 57 §3.2]: a yielded task is its task state (0x150 bytes): depth
  `+0x140`, one saved cell per depth at `+0x3C + 4 * depth`, arena chunk chain `+0x13C`. Cell (0x2C bytes):
  `+0x00` runtime method, `+0x04` `MonoMethod*`, `+0x08` ip, `+0x0C` eval-stack depth in 8-byte slots,
  `+0x10 / +0x14` the two area pointers as offsets from the eval base, `+0x18 / +0x1C` return slot and stack
  args as offsets into the parent's arena, `+0x20` arena base, `+0x24` arena size (`RuntimeMethod+0x38`),
  `+0x28` `this`. The arena block (args, locals, eval stack and value-type area of that frame) stays on the
  task's chunk chain (2 KB chunks); it is not copied. At most 63 cells per task.
- **Scan:** for every household, selected and unknown-scope Sim's yielded tasks (the sleep map of the script
  host, `host+0x1728` [verified s3 130 §1.6]), test each `[+0x20, +0x20 + size)` block in 4-byte steps for the
  §8.5 pattern, and `this` through the typed index. Exact bounds, no stack guessing. Cost: tasks x depth x
  block size, tens of KB for a household: under 0.1 ms [inferred].
- **Typing** (to tell a real position from a look-alike) needs the local offsets inside the runtime method
  (upstream mint keeps arg and local offset arrays; their offsets in this build were not read) and the locals
  signature from the method header [inferred]. Until then a hit vetoes (§8.5) and look-alikes only delay.

**Stall, counted again after RB-2** (same counts as §8.7.4; all [inferred]):

| Pass | RB-1 | RB-2 |
|---|---|---|
| Object walk (adds rail `+0x100`, motion object rows) | 1-9 ms | 1-10 ms |
| Render copy in place (the writer also re-hangs the scene tree, item 5) | 8-60 ms | 8-60 ms |
| Scene quadtree rebuild | 5-20 ms | 0 when the tree's root covers the window; else 5-20 ms |
| Physics | 5-25 ms | 5-25 ms |
| Table moves | 10-40 ms | 10-40 ms |
| Routing, with the world-lot tree as P and world-lot polygons as S (items 1, 4) | 6-25 ms | 6-25 ms |
| Lots | 1-3 ms | 1-3 ms |
| Road network (S + partition re-insert), ponds | 1-5 ms | 2-8 ms |
| Camera, rail track table | - | under 1 ms |
| Running effects (restart of unparented ones) | - | 1-5 ms |
| Household task scan (item 7) | - | under 0.1 ms |
| Managed | 10-40 ms | 10-40 ms |
| **Total** | 0.05-0.25 s | **about 0.05-0.15 s with paged lots; 0.1-0.24 s with every lot resident (0.22 s when the scene tree needs no rebuild)** |

The range stands: RB-2 added small passes and removed at most the scene tree rebuild.

**Still open after RB-2.**

1. Road spline, intersection and bridge slots and the partition key (fallback: EA's road reload, item 2).
2. Swarm particle layout (fallback: effect restart, item 6).
3. Which motion-object rows are positions; the writer of the rail track table (item 3).
4. Scene tree root sizing at load (`0x6E4770`), which decides whether the rebuild row is 0 (item 5).
5. Whether the world lot's routing tree spans the window (item 1; a small tree takes EA's re-insert).
6. Runtime-method local offsets, to type task locals (item 7).
7. EA 1.69 addresses.

All are typed stores or have an EA fallback; none blocks the design. The vacated-range scan of the RB-2 game
job proves items 1-3.

### 8.8 Multi-tick rebase: the slide in slices (Rodney 2026-11-26)

Rodney: "For stalls, can't we spread them over multiple ticks?" Design only; static reads on the Steam 1.67
`TS3W.exe` copy (capstone) where marked; no game run; EA 1.69 not checked.

#### 8.8.1 Verdict

- **Yes, under the fade, with frozen sim time.** The §8.7.8 passes split into 10-27 slices of at most 8 ms,
  one per frame. The render thread, the UI drawing and the audio mixer keep running between slices; the sim
  thread does nothing. Every store that a between-slice reader touches is either changed in one slice (an
  **atomic group**, §8.8.3) or stays valid at every cut point. Frames needed: **12-29** (slices plus gate entry
  and resume), **0.2-0.5 s at 60 fps, 0.4-1.0 s at 30 fps** [inferred, from the §8.7.8 counts].
- **What it buys and what it costs.** Under a black screen a single 0.05-0.24 s stall is not seen either.
  Slicing removes the frozen frame (cursor, UI spinner, audio and the Apex bridge stay live) and caps the tail
  on dense windows, where the single stall can grow past the estimate. It costs **0.15-0.75 s more black**
  (fade-out 0.25 s + slices + fade-in 0.25 s = 0.7-1.5 s against 0.55-0.75 s for one stall), and at driving
  speed a slide comes about every 100 s [inferred: 2048 m at about 20 m/s].
- **Recommendation:** write every pass of RB-2 / RB-3 as a **cursor with a time budget** from the start (one
  code path; about 2-4 h on top of RB-2 / RB-3). Switch `[Rebase] SliceMs`: 0 = one stall (first builds), 8 =
  thin slices; the default is set by RB-4 timing (thin slices when the single stall's p99 is over about 100 ms
  or the frozen frame is visible in the fade). Both modes run the same passes in the same order.
- **Two findings that also change the single-stall design (§8.7.3):** (1) EA's synchronous wait in `0x7D98C0`
  runs the waiting thread's own queued jobs, lot adds included (docs/28 §5.2 [verified s3 28: `0x59A220`];
  s3 I-61-3 / I-61-4 [inferred]), so a sim thread that waits there could run a lot add in the middle of a slide.
  The slide posts **async** and waits on **its own event**. (2) The routing lock `+0x918` is a per-thread
  critical section (s3 docs/60), so it is taken by the thread that runs a routing pass, inside that pass, never
  by the sim thread before it hands work to the main thread (that would deadlock as soon as the main thread
  calls an EA routing function that takes it) [inferred].
- **No fade (per-object epoch, §8.8.6): not now.** It needs a reader census and hooks at every direct transform
  read, two-frame queries on every spatial structure and the script boundary translation; weeks of work for
  removing a black dip. Revisit only if RB-4 shows players reject the dip.

#### 8.8.2 Holding everything: EA's pause is not enough

| What | EA's pause (clock bit 1, speed 0) | Our gate | Tag |
|---|---|---|---|
| Sim steps: locomotion, animation actors, `ServiceList_SimUpdate`, `OneShotObjects`, `ThreadedObjects` (physics stepping, routing follow, autonomy, alarms are under these) | stopped: Simulate computes 0 steps when the paused copy `host+0xA64+0x10` is set (`0xD81B38`) | stopped | [verified s3 85 §2, s3 36] |
| `ScriptTick`, `TaskObjects` (every Task-type script task), GC step, finalizers, SACS pass, remote-call pump | **still run** every iteration while paused | stopped: the sim thread does not leave our gate | [verified s3 85, s3 36] |
| Game dt and the step backlog `host+0xC14` | `GameClock_SetPauseFlags 0x594300` zeroes game dt; no backlog builds | we set a pause bit of our own, **`0x8`**, so the backlog stays 0 and the player's pause and speed (bit 1, managed speed) are untouched | [verified] direct callers of `0x594300` / `0x594330` pass only 1, 2 and 4 (`0x76B37D`, `0x76B452`, `0xEC1240`, `0xECAA1B` and their clears); writes to `clock+0x40` by other code not scanned |
| Route worker (s3), `[MonoThread]` worker, our height pager (s3 docs/360), the Atlas pager | run | drained and parked before the gate: s3 `[Rewind] Park` is the existing "no job starts, worker idle" state | [verified s3 270 §19]; reuse [inferred] |
| Household time | frozen with the clock | frozen; no tick runs, so household Sims stay exact by construction | design |

**The gate.** Our script task (the slide hub) runs the §8.5 household stack scan, ducks audio, puts up the black
window and the input blocker (below), then calls into native and does not return until the slide is done. Inside:
set clock bit `0x8`; drain and park the workers; drain the render message queue (`FrameDb+0xD0`); then for each
slice post the slice to the main thread and wait on our own event. The sim thread runs no managed code, no GC
and no job while it waits [design; that nothing else runs on the sim thread inside a native call is the
single-thread model of s3 docs/36, verified].

**Where the slice runs: the main thread**, at the start of a frame (our main-loop frame hook, the frame-stage
timer site of s3 docs/167, or an async `0x7D98C0` job with selector 0), so the draw and the cull jobs are not
running. One slice per frame, enforced by the frame counter `clock+0x4C` [verified s3 41]. Stores owned by the
sim thread are written there too: their owner is parked, so there is one writer and no reader in flight.

**Deadlock check.** Two direct synchronous calls **to the sim thread** exist: `0x84170F` (in `0x8416D0`, called
from `0x8422AF`) and `0xC65AFE` (in `0xC65AD0`, address taken at `0xC677E2`); `0x869111` sends to the sim
thread with the async flag in a register; five callers are async (constant 1); the other 13 pass the selector in
a register [verified, capstone scan of the 21 direct callers of `0x7D98C0`]. Their calling threads were not
read. If the main thread ever blocks on one while a slice is pending, it never reaches the frame hook.
Rule: the gate waits in 2 ms steps; when the frame counter has not moved for 200 ms and a main-to-sim call is in
flight (the s3 instrumentation on `0x7D98C0`, docs/15 slots 60-63, sees it), the sim thread runs the remaining
slices itself (the main thread is parked inside its wait, so there is still one writer), then serves the call.
Counter `rebaseFinishOnSim`. [inferred; the main-only functions used by the render pass have no thread check
found, not proven]

**Fade, audio, input.** EA has no script screen fade (no `FadeToBlack` or screen fade in `UI`, `SimIFace` or
gameplay; `FadeEffect` is a UI window effect) [verified grep]. The fade is a full-screen black UI window of the
mod with EA's `FadeEffect`, made modal so clicks and keys are swallowed; the UI draws on the main thread, its
managed handlers run on the sim thread and so wait [inferred]. Audio: duck by `Audio_PauseGroupImpl 0x8639F0`
per group before the gate, restore after the fade-in [verified s3 35 for the IC]. Fallback for the fade: a
black quad at present time in ts3native.

#### 8.8.3 Atomic groups and free splits

A slice boundary is safe for a store when every reader that runs between slices finds valid memory there.
Between slices only main-thread code, the audio mixer, the resource loader threads and the Apex bridge run.

| Store | Readers between slices | Rule | Tag |
|---|---|---|---|
| Object transform + rig pose root + rail `+0x100` + motion rows + steering notice and field reset | none (sim parked; render reads its own copy) | per object; free split by hash bucket | [verified] owners §8.7.3 |
| Physics shape position + tree link | main-thread ray tests (camera collision `0x686FD0`) | **per shape**: shift and EA's re-insert `0x6819B0` together, never apart (a stale link breaks a later remove); free split between shapes | [verified] link; main reader [inferred] |
| Scene model matrix, bound, `+0x40` list, quadtree node | draw and cull | per model through EA's writer `0x6FCF50`, which re-hangs it itself (§8.7.8 item 5); free split | [verified] |
| Scene quadtree rebuild `0x6E4770` (only when the root does not cover the window) | draw and cull | **one EA call, 5-20 ms: indivisible**. Answer: size the root to the window at load (docs/006 ini line) so it is never needed | [verified] builder; cost [inferred] |
| **Lot group L:** float bounds, integer bounds, origin, lot matrix by `0xAB8CF0` for every kept lot, `WM+0x1CC`, lot planner matrices `+0xA0 / +0xE0` (copied from `0xAB2F00 / 0xAB2E30`), camera (three controllers, copies, speed ring, velocities), terrain cell table P and re-key, paint pointer tables P | `WorldService_Update`: lot stage functions read `lot+0x1B0` and the loaded byte under `lot+0xD0`, camera streaming and lot scoring compare camera and lot bounds, terrain update streams cells around the camera, terrain draw reads paint tiles | **one slice, 1-4 ms.** Camera, lots and the terrain cell table must agree, or streaming loads or drops lots and cells for the wrong frame; the lot index must never be rebuilt (`0xC68680`, on the next query) from half-shifted lots; the paint table holds pointers and is moved whole | [verified] the reads (s3 23 §9.8.4, §8.2 rows); the churn [inferred] |
| Height, footprint and water grids, type map (raw values) | terrain draw, camera ray | free split by rows; chunks run in the direction of the shift so no source row is overwritten before it is read; mid-way the values are a mix of frames: visual only, no index is derived from them on the main thread | [inferred] |
| Routing: chunk offset table `+0x08` + colour index `+0x18` | none (sim and route worker parked) | together in one slice (256 KB, under 1 ms) because colours are indexed by chunk | [verified s3 99] layout |
| Routing: world-lot tree P (after the pin / unpin flush `0x627100`), world-lot polygons S, portals S, finished paths S, blocker records, rail track table | none | free split; each takes `+0x918` inside its own slice | [verified] §8.7.8 |
| Routing colours of the new column (EA's flood `0x66CE10`) | - | **not in the slide**: the colour index is permuted with its chunks, so the kept column keeps its components; the flood runs when the new column's records are appended (page-in time, after the fade). Components that ran through the dropped column are stale until then: a search may fail slowly, not wrongly [inferred]. The flood is one EA call of unmeasured cost, so it is an open indivisible piece (§8.8.8) | [inferred] |
| Road elements + partition clear and re-insert + road dirty path `0xB890C0` | road draw (main) | one slice, 2-8 ms | [verified] partitions; draw reader [inferred] |
| Ponds: vertices, `+0x230`, lookup origin | water draw | one slice with roads, 1-3 ms | [verified] |
| Managed typed walk, three dictionaries re-keyed | none (no managed code runs) | free split by heap block cursor; one dictionary inside one slice | [measured] census; [inferred] walk |
| Frame database interpolation, Apex history | draw | at resume: interpolation cut and the Apex camera cut | [inferred] |

**Order inside the plan.** Render models and lots meet in one place: EA's lot-moved handler (posted by
`0xAB8CF0`, run on the main thread between slices) writes **absolute** matrices into the three lot models and the
floor pieces (§8.7.8 item 5). If the render pass then added the step again, those models would move twice. The
vacated-half test below removes that order dependency; L still runs last for the camera reason of §8.8.4.

**Idempotent shift: the vacated-half test.** The window drops one column and shifts the other: on a slide east
the kept column is [6144, 8192) and lands in [4096, 6144). So before the shift every live value of a store whose
dropped column has already been unloaded lies in the kept half, and after it in the other half. A pass that
shifts a value **only when it lies in the kept half** (and in the window on the other axis) is idempotent: a
slice can run twice, EA's lot-moved handler can run before or after the render pass, and a model added by the
main thread in the middle of the pass (async model finalisation, a lot stage) is caught by a **closing sweep**
over the scene vector in slice L (one read per model, about 1 ms; counter `rebaseSweepHits`). This rule is used
for objects, physics shapes and scene models. Stores in which values of the dropped column survive (managed
fields, finished routes, lot shells, road elements, ponds) use a fixed list or a block cursor taken at the gate
and the full-window test of §8.3; they get no new entries while the sim thread is parked. [inferred; exact by
§8.1]

#### 8.8.4 Slice plan

Budget 8 ms per slice, hard cap 10 ms (the cursor checks the time every 256 items); 60 fps for the frame
counts. Costs are the §8.7.8 counts, paged lots to every lot resident [inferred].

| # | Thread | Slice | Work | Slices |
|---|---|---|---|---|
| G | sim | gate entry | household stack scan (§8.5, veto), clock bit `0x8`, workers drained and parked, render messages drained, lists and cursors taken | 1 frame (a wait on a route job in flight can add frames; the screen is black) |
| 1 | main | O | object walk, vacated-half test | 1-2 |
| 2 | main | P | physics shift + re-insert per shape | 1-3 |
| 3 | main | V | render copy through the writer (zero-translation models counted, their lots marked for `0x519BAB5`) | 1-8 |
| 4 | main | T | grids and type map, row chunks | 2-5 |
| 5 | main | Rt | routing table + colours (one slice), then world-lot tree, polygons, portals, paths, track table | 1-2 |
| 6 | main | M | managed walk by block cursor, dictionary re-keys, native paths of each `Route` met (visited set) | 2-5 |
| 7 | main | Rd | roads and ponds | 1 |
| 8 | main | L | lot group, camera, terrain cell and paint tables, scene closing sweep | 1 |
| Z | sim | resume | `Lot.mWorldToLotTransform` refetched, interpolation cut and Apex camera cut, unparented effects restarted (§8.7.8 item 6), clock bit cleared, workers and pagers released, fade-in, audio back | 1 frame |
| | | **Total** | | **10-27 slices, 12-29 frames: 0.2-0.5 s at 60 fps** |

L runs last on purpose: until it runs, camera and lots agree in the old frame; after it, in the new frame; the
render pass before it is invisible under the black.

#### 8.8.5 What runs between slices, and the harm

| Who | Runs | Reads | Harm |
|---|---|---|---|
| Main: draw and cull jobs | yes | scene models, quadtree, lot renderer, terrain cells and paint | visual only, under black; every model and tree node is consistent per model |
| Main: `WorldService_Update` (world manager update, lot stages, terrain update, camera streaming, lot scoring) | yes | lot `+0x1B0`, `+0xC0` under `lot+0xD0`, camera, lot bounds | none while camera, lots and cell table move together (group L). Camera streaming posts to the sim thread (`0xABD3C0 / 0xABD3E0`, s3 docs/348) queue up and run after resume, on a consistent frame; churn of one decision at most [inferred] |
| Main: camera controller | yes | its controllers | input blocked; slots written only in L |
| Main: UI drawing | yes | UI | none; UI script handlers wait on the sim thread |
| Main: async model finalise (5 ms slice `0x7297C0`, s3 docs/278) | yes | attaches loaded data to models | a new root model in the old frame is caught by the closing sweep |
| Audio mixer | yes | its own copies of positions | ducked; listener and emitters disagree until resume; corrected by the next audio update [verified s3 audio row of §8.2] |
| Apex bridge | yes | per-frame matrices | models jump over several frames under black; instance and history churn, no crash expected; camera cut at resume [inferred, Apex area] |
| Sim thread, route worker, `[MonoThread]`, our pagers | **no** | - | - |

No reader between slices dereferences a value that a slice changes half-way: every pointer table is moved inside
one slice, and value tables are only read for drawing. A crash between slices needs a main-thread reader that
derives an index or pointer from a position in a value table (heights, grids); none is known [inferred; the
main-thread readers of the height array were not enumerated].

#### 8.8.6 Pre-computed off the thread, before the fade

| Item | When, where | Memory | Saves in the slices |
|---|---|---|---|
| Typed field index (managed) | once per assembly load (§8.7.7 item 7) | about 6,000 classes x a few offsets: under 0.5 MB | already designed |
| New column data: heights strip, paint tiles, cells, routing chunks, lot pages | worker, seconds ahead (§8.4) | 20-40 MB per column [inferred: 17 MB heights strip plus the rest]; exists in every design | not part of the slide |
| Dropped column unloaded (lots paged out, objects gone) | pager, in the seconds before the fade | frees memory | removes every dropped object from passes O, P, V (the vacated-half test depends on it) |
| Plans: routing chunk permutation, world-lot tree child-slot plan, row chunk list of each grid, per-pass item counts for cursor sizing | worker, from the manifest and the window | under 1 MB | microseconds per slice; mainly sizing |
| Object, shape and model **lists** | **not staged**: taken at the gate | 1-3 MB if staged | little: the walk is as cheap as reading a list, and a list taken before the freeze holds dangling pointers of objects destroyed meanwhile |
| Managed hit list | not staged | 1 MB | the 10-40 ms walk would shrink to under 2 ms, but objects allocated after the pre-scan are missed; Boehm's write watch could give the delta, but the collector resets it itself (s3 docs/270 §15), so not used |
| New values | **not staged**: adding 2048 is one exact add | - | staging would only add a stale-value risk |

**Staging memory for the slide itself: 1-2 MB.** The column data (20-40 MB) belongs to the column load and is
needed with or without slices. Slices still read before they write (the range test), which is what keeps them
correct when something moved between staging and freeze.

#### 8.8.7 The alternative without a fade: per-object epoch

Objects migrate one by one while the game runs; each carries an epoch; every reader adds (epoch of the reader's
frame - epoch of the object) x 2048 m. Shifts inside the window stay exact both ways (§8.1). What it takes:

| Need | Size | Tag |
|---|---|---|
| Epoch per object: a spare flag bit in the transform (`+0x34`) or a side table by id | small | [inferred]; flag bits not read |
| Hooks on the native world getter `0x958EE0` / `0x959000` **and every direct read of transform `+0x20`** that bypasses it (`0x940430`, `0x9436A0`, the steering bodies, physics owners, routing) | census not done; likely hundreds of sites | [inferred] |
| Script boundary: the 139 world-space calls translate by epoch (the §8.5 lag shim, per object instead of per world) | 139 calls + every native-to-script path that is not a call signature | [measured] count, §8.3 |
| Spatial structures keyed by position (physics tree, scene tree, routing chunks and world-lot tree, lot index, road partitions): mixed epochs need two queries near every seam, or the structure migrates whole, which is a stall again | every query site | [inferred] |
| Grids (heights, paint, footprint, water, type map) cannot migrate per object: an index offset in each sampler (`0xC29C60` plus the 8 raw-pointer sites, three paint readers, the routing chunk lookups), and the grid is moved once when the last object has migrated | per sampler | [verified 015] sites |
| Managed fields: thousands of read sites; only the walk can move them, and a managed position read between two halves of the walk sends a Sim 2048 m off. So the managed side needs the lag shim anyway | - | [inferred] |
| Render: models get the reader offset in the render copy; the camera-relative draw is unchanged | per model | [inferred] |

The docs/356 choke points (`0xD798F0` get, `0xD74C00` count, the `Queries` forwarders) are whole-world **list**
queries: they hand out objects, not positions, so they are not where positions are read. They would only serve
to migrate in batches. **When it is worth it:** if RB-4 shows that a dip of 0.7-1.5 s every 2 km is rejected by
players, and the lag shim of §8.5 exists (it is the managed half of this design). Effort [inferred]: census 2-4 h,
hooks and dual queries 40-80 h, 15-30 game jobs. Until then the fade stays.

#### 8.8.8 Pieces still indivisible, and the split for each

| Piece | Size | Split | Tag |
|---|---|---|---|
| Scene quadtree rebuild `0x6E4770` | 5-20 ms | never needed when the root covers the window (ini box at load) | [inferred] |
| Road fallback: EA's clear-all `0xB7DC30` + loader | tens of ms | only when the S pass cannot be used (spline slots unread); the vacated-range scan decides | [verified] functions |
| EA's flood `0x66CE10` for the new column | not measured | runs at the column append, after the fade-in; if over budget, flood only the new chunks and join colours at the border by union over border waypoints (our code) | [inferred] |
| One lot's `0xAB8CF0` + handler | microseconds | - | [verified] |
| Route job in flight at the gate | one plan | the gate waits under black; no split needed | [verified s3 270 §19] park |

#### 8.8.9 Added claims

V-022-52 pause bits: direct callers use 1, 2, 4; `0x8` free for our gate. V-022-53 two direct synchronous calls to
the sim thread (`0x84170F`, `0xC65AFE`). I-022-27 EA's synchronous wait in `0x7D98C0` can run a lot add on the
waiting sim thread, so slides post async and wait on their own event. I-022-32 the vacated-half test makes O, P
and V idempotent once the dropped column is unloaded. I-022-33 group L (camera, lots, terrain cell and paint
tables) is the only store set that main-thread code compares across stores between slices. I-022-34 no
main-thread reader derives a pointer from a height or grid value.

#### 8.8.10 P1 build notes (branch `feature/rebase-p1-1126`, 2026-11-26)

Built: gate, slices, passes O / P / Rt / L and the dev command `rebase dx dz` (native/atlas/rebase.cpp). Checked or
assumed while building it:

- V-022-54 the lot-moved call `0xAB8CF0` posts message `0x41F88AC` to `g_MessageServer` `[0x11B1378]` (getter
  `0x44C470`, `Post` = vtable `+0x1C` at `0xAB8D9C`), whose queue the main thread drains (s3 docs/61: two EAMessage
  servers, `0x11B1378` main, `0x11D4BC0` sim). A lot moved from the sim thread (fallback) is still handled on the main
  thread, after the gate.
- V-022-55 EA's lock `0x4E16F0` takes a pointer to an absolute `GetTickCount` deadline (EA's callers pass `0x1021CF0` =
  -1, none) and returns the hold count, -1 on failure, -2 when the deadline passed. The rebase passes a 2 s deadline; a
  timeout stops the run and rolls it back.
- V-022-56 the lot index dirty byte `WM+0x1CC` is cleared by the rebuild `0xC68680` under the lock `WM+0x228`
  (`0xC68689`); the rebase sets it under the same lock.
- V-022-57 the [MonoThread] worker of sims3-modernization runs a job only from `MtSubmit`, called on the sim thread only
  (ts3native source, `autshadow-run.cpp`); its state is exported (`ts3native_mtprobe` +0x38, 3 = in a job). With the sim
  thread parked in the gate an idle worker stays idle: the drain is a wait for idle.
- I-022-37 a physics shape moved and moved back sits in the same loose-quadtree node: the insert `0x6818F0` picks the
  node from the position and the shape size only, so the same bits give the same node. Node membership is not compared;
  the tree drop count `+0x14` is.
- I-022-38 a frame counter `[0x11CDD94]` that stands still for FallbackMs with our job not started means the main
  thread waits on the sim thread (or is stuck), so the sim thread may run that slice. The rebase falls back only after
  its first write, one slice at a time, and gives the main thread the next slice again; before the first write it
  refuses (`main-not-running`). Unproven: a long main-thread frame that is not waiting on the sim thread would race a
  sim-side slice. The 30 s ceiling and the rollback bound the damage.

#### 8.8.11 P2 build notes (branch `feature/rebase-p2-1126`, 2026-11-26)

Built: passes V, T and M natively, Rd in the script half (lag shim), the camera velocities, the one-way command
`rebase slide dx dz` with its column load, page-in and household refusal (native/atlas/rebase.cpp `RB_VERSION 3`,
mods/atlas/src/Rebase.cs build tag `rebase-3`). Offline self-check 278 checks. Static reads (capstone on the Steam 1.67
copy, three RE passes), per holder:

| Pass | Holder | Where | Method | Tag |
|---|---|---|---|---|
| V | root scene models | SOM `[0x11D1CF8]` (getter `0x6FDE10`), 0x409 buckets at SOM+4 (corrects s3 docs/48 §2.2: +0), node at model+8, id +0x10, root when `[model+0x100]` = 0 | EA's writer (vtable +0x20 = `0x6F51C0`, compare then `0x6FCF50`; thiscall, aligned matrix, ret 4) with a copy of +0x80..+0xBF, translation +0xB0 / +0xB8; target from the gate value | verified |
| V | attached models | parent list +0x194 (`0x6FC9E0`) | EA's writer redoes them | verified |
| T | rail track table | hash at `[0x11D9140]`+0: buckets +4, count +8, node key +0 (track number, not a position), vector +4 / +8, next +0x14; 32-byte records, point +0x00 / +0x08, x copy +0x0C | S | verified; writer `0x841410` (RailPath.ini reload) rewrites it unshifted, not run inside the gate |
| T | road splines | RN = `[WM+0x5C]` lists +0x30 +0x40 +0x54 +0x64; points +0x30..+0x64 (lane 0 x, lane 1 z) | S, then vtable +0x44 `0xB76020` (thiscall, ret) | verified |
| T | intersections, stickers | lists +0x78 +0x88 +0x9C +0xAC, +0xD0 +0xE0; +0x30 (stickers also +0x40) | S, then +0x44 `0xB71860` | verified (sticker +0x40 inferred) |
| T | bridges | lists +0xF0 +0x100 | +0x44 `0xB767C0` from the bridge object; once more after O on the way back | verified |
| T | road partitions, road meshes | RN+0x50 / +0x74 / +0x98 / +0xBC (key from the box cell, `0xB80600`), terrain road records RN+0x1C | dirty bytes +0xC (lazy rebuild `0xB85078`) | verified |
| T | ponds | WM+0x100 list; seed +0x230, lookup rect +0x524..+0x530, int rect +0x21C..+0x228; lookup nodes G+0x5C (0x28 bytes, rect +0..+0xC) | S | verified; node rects inferred; lookup +0x8C..+0x9C / +0xB8 and the terrain registration unmapped |
| M | rail bodies | agents of `[0x11D9140]`+0x40 (circular, link +0x40, live `[agent+0x10]`), body `[agent+0x30]`, vtable `0x1027690`; target +0x100 (x, y, z, x copy) | S (recomputed each tick from the table; shifted so the next heading is not a 32 m jump) | verified |
| M | stairs motion rows | vtable `0x1027390` (0x160 body); +0xD0 and +0xF0 positions, +0xE0 / +0x100 rotations, +0x110 animation keys | S on +0xD0 / +0xF0 lanes 0, 2, 3 | verified |
| M | paddle boat, simple body | write +0xD0..+0xF4 (`0x855942`, `0x8566D8`) | counted, unmapped | - |
| Rd | script-held Vector3 fields | every live GameObject, class chain | lag shim: moved after the native passes in the same task; typed list empty, so every field in the window is unclassified | design inferred |
| L | camera velocities | controller +0x7E0 / +0x7F0 | zeroed on a one-way slide; the bounds box +0x840 / +0x850 stays | verified slots |
| Rt | entered column | R+8 offsets into R+0xC, no empty sentinel; a chunk with 0 waypoints is a u16 count 0 (`0x8107E0`); no per-chunk builder exists (whole world `0x8349C0`, `0x810720` reallocates R) | after the rotation the wrapped chunks get count 0, then EA's flood `0x66CE10` (this R+0x14, ret 4) | verified; safety inferred (below) |

Claims:

- V-022-58 the model writer reached through vtable +0x20 stores the four rows as given and recomputes the sphere,
  scene tree hang, dirty bit, children and part spheres from them; `0x6F51C0` skips a matrix equal to +0x80 when
  +0x1F8 / +0x1FC is non-empty, so the pass passes a modified copy, never an in-place edit.
- V-022-59 EA's interpolation (`0x957D80`, call at `0x958417`) rewrites a streamed model from the two queued
  FrameDatabase frames each frame, so a shifted model can be written back between slices. The pass computes every
  target from the gate value; the rollback rewrites models through the writer.
  Since 2026-12-04 the gate also holds EA's consume switch (UH-4 +0xF8) with `FrameBlock=0` whenever every UH site
  matched, released at the run end: P1 identity on SV failed with a scene model moved 0.03-0.04 m after pass V.
  The gate lists were read twice (count, then fill) on the sim thread while the main thread runs on; a list that
  changed between the two reads (P1 smoke on SV 12-04 after a loader A page-in: `models 11168/11169`) refused
  `list-changed`. Since §8.8.25 every list is read in one walk into a buffer that grows, so that refusal and its retry
  are gone; `[Rebase] HoldMain=1` also holds the main thread for the whole gate.
  [verified in code: the reads are on the sim thread; which model changed is inferred, the log does not name it]
- V-022-60 road partitions key elements by their box cell from the window origin and rebuild only when their dirty
  byte is set; no lock (sim stopped in the gate).
- V-022-61 the A* neighbour decode `0x67659B` reads chunk c + dz * w + dx with no bounds check and no count check.
- I-022-39 a count-0 wrapped chunk is safe: content at the window edge has no neighbour across it, so after the
  rotation no live chunk refers into the wrapped column, and a position lookup in it finds no waypoint.
  **Refuted** (docs/038 §7.2, V-038-13): links reach up to 3 chunks, and an R built over more than one region (CAW
  multi-region worlds, EA's runtime rebuild `0x8349C0`) holds 100-200 references across each seam into what becomes the
  dropped column. It held only at the window edge. P2 lists R-3 and R-6 in `kUnmapped`, so every one-way slide stays
  refused; the seam compaction is P3.
- I-022-40 the queued FrameDatabase frames carry pre-slide positions for at most two frames after a one-way slide,
  under the black layer; the next published frames carry the moved transforms (pass O). Unmapped: a one-way slide is
  refused while it is.
  **Too weak** (§8.8.17 UH-4): the render side rewrites models from pre-slide frames until a new frame is
  published; `FrameBlock=1` holds EA's consume switch until three publishes.
- I-022-41 the Rd lag shim needs no boundary translation: the script half runs right after the native gate in the same
  cooperative task.

One-way slides stay refused: the static list `kUnmapped` (terrain tables; routing world-lot tree, polygons, portals,
paths; queued frames; effects; scene maps) is never empty in P2, and the script half refuses while unclassified fields
hold positions in the window. The dry run (`Slide(dx, dz, 1)`) logs the full list without writing. Round trips run every
built pass and stay exact.

#### 8.8.12 P3 build notes (branch `feature/rebase-p3-1126`, 2026-11-26)

Built (native/atlas/rebase-p3.inl, `RB_VERSION 4`; script half `rebase-4`, mods/atlas/src/RebaseWalk.cs), all behind
`[Rebase] Enable=0`; new switch `GridKeys=0`. Offline self-checks: native 307 checks, rebasewalk 21, savebracket 17.
Byte windows read with capstone on the Steam 1.67 copy (no Ghidra).

| Item | Holder | Where | Method | Tag |
|---|---|---|---|---|
| R-3 | cross-seam references in kept records | R record: +0 n, +1 flags (0x40 = edge bytes), +5 u16 ref[n] (bits 0-9 wp, 10-12 dx+3, 13-15 dz+3), then u8 edge[n] | before Rt rotates, every kept record within 3 chunks of the dropped column drops its references into it, compacted in place (offset kept, slack zeroed), original bytes stashed; restored when every target decodes live again; rollback writes them back | verified layout (s3 docs/99 §1.2); bounds rule verified (flood `0x66CE10`, A* `0x67659B`) |
| R-3 | bounds scan | every reference decoded as the flood and A* do (c + dz * w + dx, no bounds or count check) | more bad references after the slide than before = `seam-refs-unsafe`, no flood, rollback | verified decode |
| R-6 | EA's whole-world rebuild | WM+0x46 set `0xC645F6`, cleared `0xC6C072`, tested at the head of `0xC6BCC0` (early out `0xC6BCCC`, rebuild `0xC6BE53` -> `0x8349C0`) | one-way refused while set (`routing-rebuild-pending`, -12); a graph whose table, record area or table hash changed since the last slide counts as rebuilt and the stash is dropped (counted) | verified sites; the rebuild trigger set inferred (all setters not listed) |
| R-1 / T1 | window coordinates in the save | sidecar `<key>.rebase.jsonl` in the Atlas folder (`{"atlasRebase":1,"key","shift":[x,z],"epoch","stash","r6"}`) | SaveBracket handler `rebase` order 30 writes after a successful save; WindowCheck after load marks the session damaged when the save holds a shift (restore not built); entry hook at `0xC6CF80` (`sub esp,0x510`, 6 bytes moved; [LoadProf] retargets the call sites `0xAABE33` / `0xC6D9E8`, so both compose) resets the window state each load | hook site verified; nothing shifted on write or load |
| §7.4 | G integer-keyed maps | G = routing world + 0x8C; shorelineMap EASTL rbtree anchor G+0x30, key +0x10 = chunk << 16 \| wp (find `0x66F8D0`); blockedNodeMap buckets G+0x360, count +0x364, node key +0 / next +8, key mod count (find `0xD38B00`); cell z * W + x (`0x66FC44`) | `GridKeys=1`: shoreline keys by whole chunks, blocked nodes to their new bucket, in Rt under the routing lock; round trip compares a hash; a one-way slide with an entry in the dropped column refused (-13) | verified layouts; payload trees unmapped |
| R-7 | terrain cell keys | `0xC8035E` / `0xC83D70` build key (z << 16) + x from cell +4 / +8 | chosen: S on the cell x / z plus I-patches at the two key builds that read the source key from a per-slot side table; not built, sites only shape-checked and logged | verified sites; approach inferred |
| Rd | script-held positions | heap walk from every live GameObject and the statics of the script assemblies: reference fields, array and collection elements, delegate targets, boxed values, structs in place | classification table shift / leave / refuse; seeds `CarNpcManager.mTargetMatrix` shift (V-038-5), `InteractionInstance.mSavedTargetPosition` shift, `Lot.mWorldToLotTransform` refuse (refetch not built); dictionary keys refuse | walk verified offline only; game census pending (s3 queue) |
| T5 | byte compare | R record area and G maps hashed before and after every round trip | a difference is a mismatch (`bytes:` line) | built |
| T3 | household watch | `rebase hhwatch n dx dz` | per tick: household Sims and household-held positions (walk depth 3) in the dropped column; counts only | built |

Claims:

- V-022-62 `0xC6CF80` (WorldManager_LoadWorld) starts `81 EC 10 05 00 00 53 55` (sub esp,0x510; push ebx; push ebp),
  thiscall, ret 8; its callers are `0xAABE33` and `0xC6D9E8`, so an entry jmp and [LoadProf]'s call-site retarget compose.
- V-022-63 WM+0x46 is set by `0xC645F0` (`mov [ecx+0x46], al`), cleared at `0xC6C072` and tested at `0xC6BCCC` before the
  whole-world routing rebuild.
- V-022-64 shorelineMap and blockedNodeMap keep integer keys derived from chunk / cell indices (layout in the table).
- I-022-42 R-7: an I-patch at the two key builds with a per-slot side table keeps terrain resource keys valid after S on
  the cell x / z. Not built; terrain tables stay in `kUnmapped`.
- I-022-43 statics of types with a type initializer can hold positions; the walk never reads them (it would run the
  initializer), so they count as unread and refuse a one-way slide until each is classified by name.

Still unmapped (`kUnmapped`, one-way slides refused live): terrain tables (R-7 built in §8.8.13 for the cell x / z and their keys; heights, paint, type map and grids not); routing world-lot
tree, footprint polygons, portals, finished paths, lot planner matrices; FrameDatabase queued frames; unparented effects
and Swarm particles; scene maps; window restore at load (R-1 restore half); water grid payload trees and the G maps with
`GridKeys=0`. The script half also refuses on unclassified or refuse keys, unread statics and a truncated walk; the game
census (`rebase walk dx dz`) has not run yet. Next: s3 queue `atlas-rebase-p3-1126` (heap-walk dry run, T6 slide /
save / reload, T5 east-then-west compare, T3 clean ticks).

#### 8.8.13 R-7 build notes (branch `feature/rebase-r7-1126`, 2026-11-26)

Built (native/atlas/rebase-r7.inl, `RB_VERSION 5`), behind `[Rebase] Enable=0` and the new switch `CellKeys=0`, through
the install gate (rebase's boot thread, `AtlasPatchRegister("rebase")`). Branch base: P3 `db91505` plus main 0.3.10
(the shared internal-call wait and `AtlasNative.Groups`; without it no rebase internal call registers); since
2026-11-27 P3 `2051e8e` (main 0.3.11 `88a440c` merged) and the safe-point install (§8.8.13.1). Offline self-check 349
of 349 (P3's 307 plus 42 R-7 checks). Static work with capstone on the Steam 1.67 copy, no Ghidra.

**The two-site design was incomplete.** The cell's +4 / +8 also feed five play-time builds of a second resource type,
`0xB2D882`, through the key builders `0xC321B0` / `0xC32110` (both `(z << 16) + x` from their arguments). Patching only
`0xC8035E` / `0xC83D70` would have broken those keys while a cell is shifted. R-7 patches all seven:

| Site | Function | Reads | Output (as EA's code) | Resume | Tag |
|---|---|---|---|---|---|
| A `0xC8035E` | `0xC80300` (caller `0xB893FB`), walks owner +0xB0 | esi = cell | eax = z, esi = x | `0xC80364` | verified |
| B `0xC83D70` | `0xC83D00` (3 calls + 14 table refs; caller `0xC84AF2` walks owner +0xB0) | esi = cell | eax:edx += (u32)(z << 16) with carry, ebx = 0, ecx = x | `0xC83D7F` | verified |
| C `0xC7ED34` | `0xC7ECE0` (vtable slot, walks owner +0xB0, writes the cell's `0xB2D882` resource to a package) | esi = cell | edx = z, eax = x | `0xC7ED3A` | verified; "save path" inferred |
| D `0xC7F8CA` | `0xC7F750` (cell = first argument; caller `0xC8289A` passes the cell) | edi = cell | ecx = z, edx = x | `0xC7F8D0` | verified |
| E `0xC7F997` | `0xC7F750` | edi = cell | eax = z, ecx = x | `0xC7F99D` | verified |
| F `0xC8489D` | `0xC845C0`, walks owner +0xB0 | esi = cell | eax = z, ecx = x | `0xC848A3` | verified |
| G `0xC82762` | `0xC825F0` (esi = cell) | stack copies of +8 / +4 taken at `0xC82634` / `0xC82631` | edx = z, eax = x | `0xC8276A` | verified (copies not written again before the site, no branch back) |

Owner: vtable `0x107A664`, constructor `0xC82330` (cell vector +0xB0 / +0xB4 / +0xB8) from world init `0xC622D0`
[verified]. Not R-7 [verified]: `0xC2EDF2` (world-init loop over owner +0xAC, x at +0, once per load), `0xC274A0` and the
`0xC24100..0xC29AE0` callers of the key builders (x / z of other structures at +8 / +0xC), `0xC302D0..0xC317E0`,
`0xC60240`, `0x67DCC0..0x67EE90` (type plumbing), `0xC64ED0` (lists every `0xAE39399F` key at save). Whole-exe scan for
`(z << 16) + x` from one base finds only A and B with the cell layout; every call of the four `(x, z)` key builders was read.

Per site: start and resume on instruction boundaries, no branch into the patched bytes (linear sweep of the function and
a raw rel8 / rel32 scan of `.text`), the 8-byte write inside one cache line [all verified]. Method: one locked 8-byte
write per site (E9 rel32, NOPs to the site end, the original bytes after); B's bytes `0xC83D78..0xC83D7E` stay, dead
behind the jmp. All sites or none: every site's bytes are compared first; a write that loses a race rolls back the ones
before it. Stub: pushfd, pushad, call `R7Site` (edits the saved registers), popad, popfd, jmp resume. B's flags are dead
at its resume (`0xC83D7F` add writes every arithmetic flag) [verified].

S: holder "terrain cell" in pass T, slots +4 / +8 as integers (window test on the integer metres); its side-table entry
(source x / z, the x / z last written) is added on the sim thread before the first write, then kept in step by Apply
and the rollback. A key build uses the source only while the cell still holds what we wrote (else EA's own: counted
stale). The owner comes from sites A / B (ebx / edi = this) and is checked by vtable at the gate; no owner yet = cells
not shifted this run (`r7-no-owner`). Cleared at world load (P3 load hook) and world quit.

Log: `R-7 site 0x... on (...)` per site, `R-7 on: 7/7 key sites`, refusals `R-7 REFUSED r7-bytes-differ | r7-unreadable
| r7-write-race | r7-protect | r7-memory` (nothing left written), run lines `R-7: terrain cells not shifted this run
(r7-no-owner | r7-owner-shape | r7-cell-unreadable)`, `RESULT REFUSED r7-table-full`, `lists R-7: terrain cells n`,
and `R-7 counters at run end | world quit: key builds A..G, source keys used, stale, owners seen, cells shifted, side
table, refused`.

Self-check: the seven sites' real bytes run on a fake cell (EA's code is the reference), then patched: registers and
flags equal with no entry and with a shifted cell; side table, cell list, vtable refusal, Apply and back, a differing
byte refuses with nothing written, the rollback restores the bytes.

Claims:

- V-022-65 Play-time keys from terrain cell +4 / +8 are built at seven sites: A `0xC8035E`, B `0xC83D70` (`0xAE39399F`)
  and C `0xC7ED34`, D `0xC7F8CA`, E `0xC7F997`, F `0xC8489D`, G `0xC82762` (`0xB2D882` through `0xC321B0` / `0xC32110`).
  Supersedes the two-site list of V-038-15 / I-022-42.
- V-022-66 The cell owner has vtable `0x107A664` (constructor `0xC82330`, called from world init `0xC622D0`); its cell
  vector is +0xB0 / +0xB4.
- I-022-44 Pass T and every R-7 key build run on the main thread, so a key build never sees a half-written cell. T never
  runs in the sim-thread fallback [verified, rebase.cpp]; the key builds' thread was not traced.
- I-022-45 Cells are not destroyed or rebuilt during play (the side table is keyed by cell pointer; a reused pointer
  would fail the "holds what we wrote" test and keep EA's key). No writer of cell +4 / +8 after creation was found; the
  cell constructor was not located.
- I-022-46 No key build of the old world runs at the `WorldManager_LoadWorld` entry, where the side table is cleared.

The open points of this build (cell +0xC / +0x10, other readers, the cell constructor, other mods at the sites) are
answered in §8.8.13.1. Terrain stays in `kUnmapped`, so one-way slides stay refused; with `CellKeys=1` a one-way
precheck counts the cells in the dropped column (`dropped-column-occupied`, -9) before the unmapped refusal (-10).

#### 8.8.13.1 R-7 follow-ups (2026-11-27): install safe point, cell layout, readers, other mods

**Install safe point.** With `[PagedLots] Oop=1` the registry is released on the sim thread at world load start and the
rebase boot thread is waited for only 10 s (atlas.cpp `AtlasStartBoot`), so R-7's writes could land while the world
loads; a thread whose EIP lies inside a site past its first byte would resume in the middle of our jmp or skip an EA
instruction behind the NOPs. `R7InstallAt` now writes only at a held safe point: a Toolhelp snapshot, every other
thread of the process suspended, `GetThreadContext` for each; if any EIP lies in `(site, site + 8)` all are resumed and
it retries (2 ms apart, at most 500 tries), else the seven writes run while the threads are held and they are resumed.
Only syscalls run while threads are held (a held thread may own the heap or the CRT lock); the lines are logged after
the resume: `R-7 safe point: N other threads held, none inside a site, after T tries (H with a thread inside, last EIP
...)`, or `R-7 REFUSED r7-thread-inside | r7-hold: ...; nothing written`. Chosen over "install at startup whatever
Oop says" because it keeps the Oop=1 rule (nothing patched before the region store gate passes) and needs no claim
about which threads can reach the sites. Not held: a thread created after the snapshot (it starts in ntdll, far from
the terrain code) [inferred]. Self-check (3 new): a never-started thread parked with its EIP inside fake site A blocks
the hold and the install with the bytes untouched; on the site's first byte or at byte 8 it is held and resumed.

**Cell layout and constructor** [verified, capstone]. Cells are 0x140-byte slots of one 16-aligned block (owner
+0xCC, `0x4E6A20`), each constructed by `0xC86170` and filled in the loop of `0xC815E0` from the chunk descriptor
`0xC29EB0(i)` = {x, z, w, h}: +4 x, +8 z, +0x14 w, +0x18 h, **+0xC = x + w / 2, +0x10 = z + h / 2 (the cell centre)**,
+0x40 / +0x44 / +0x48 / +0x4C = x, z, x + w, z + h (rect), bytes +0x50..+0x57, +0x5C = 0. The cell pointer goes to
owner +0xB0 at index (z / [owner+0xC8]) * [owner+0xC0] + x / [owner+0xC8] ([owner+0xC8] = 0x100, so the vector is
position-indexed). Call chain: `0xC815E0` <- `0xC85360` (only caller) <- `0xC622D0` (only caller), which
`WorldManager_LoadWorld` `0xC6CF80` passes as a callback at `0xC6D16E`. Neither `0xC815E0` nor `0xC85360` has a
pointer in the image. So cells are built only in world load; no other writer of cell +4 / +8 was found (§8.8.13).

**+0xC / +0x10: the centre, a key input and a position, not shifted.** `0xC825F0` copies them to the stack at
`0xC82637` / `0xC8263E` and builds a `0xB2D882` key from them at `0xC82E6B` (`0xC32110`, instance (cz << 16) + cx,
flag 1); `0xC24800` and `0xC254E0` (called at `0xC82DC9`, `0xC82CFF`, `0xC82F0C`) and `0xC2C080` (from `0xC7EC38`)
take them as a position and look up the chunk descriptor through `0xC2A470` (index (z >> 8) * [+0xCC] + (x >> 8) into
[+0xBC], bounds-checked, 0 outside). Both uses want the source value while the descriptor grid stays unshifted, so R-7
leaves +0xC / +0x10 alone and needs no I-patch at `0xC82E6B`. They move with the terrain tables (P of the cell table,
§8.8.3 group L), and then `0xC82E6B` needs its own I-patch.

**Other readers of the cell position** [verified sites; effect inferred]:

| Reader | Reads | Use | With R-7 shifted cells |
|---|---|---|---|
| `0xC80150`, `0xC801B0`, `0xC7EC50` (callers `0xB87F70`, `0x6B9E40`, `0xB88B80`) | owner +0xB0 at the index of a query (x, z) | position -> cell lookup (bounds- and null-checked) | finds the cell by its source index: the vector is not permuted (P not built) |
| `0xC801B0` after the lookup | +4 / +8, +0x14 / +0x18 | (z, x, 1 / h, 1 / w) for cell-local coordinates | uses the shifted origin of the source cell: offset by the step, visual only [inferred] |
| `0xC83D00` (site B's function) | +4 / +8 | road network queries | shifted, as the roads (§8.8.13) |
| `0xC7EBD0` | rect +0x40..+0x4C, centre | rect overlap test, marks +0x53, `0xC2C080` | rect not shifted (source) |

None of them builds a resource key from +4 / +8, so the seven-site set stays complete (V-022-65) and nothing was added
to R-7. They are terrain-table readers: they become consistent only with P (the cell vector permuted by the step) plus
the rect and centre moved with the descriptor grid, which belongs to the terrain tables still in `kUnmapped`.

**Other mods at the seven sites.** S3SS (local source copy `a4e505f`, 2026-11-20): its 51 byte patterns all resolve
in the Steam 1.67 `.text` and none lies within 64 bytes of a site; none of its 580 fixed addresses is within 0x200
[verified]. S3PP 2.1: its nine features are Mono, stage profiler, isinst, string cache, STBL, arena, package warm-up,
thread stacks and wait spin (sims-3-modernization docs/69 §1); none touches terrain code [verified, source 1.1 + 2.1
class list]. Apex (sims-3-modernization `docs/data/apex-hooks.csv`, 387 rows): nearest are Night Lights `LotPassSite`
`0xC7F87D` (call/bytes on a 6-byte `mov`, 0x4D bytes before site D), `LotPassNullBind` `0xC7F8B7` (read/call, before
D), `ChunkRenderFn` `0xC7E7A0` and `ChunkRenderCall` `0xC8504C` (bytes, outside every site), and the developer frame
profiler at `0xC845C0` (the entry of site F's function, off by default). No row lies on a site [verified]; that
Apex's write at `0xC7F87D` ends before `0xC7F8CA` is [inferred] (no Apex source here). A differing byte still refuses
all seven sites.

**Can terrain leave the unmapped list? No.** R-7 keeps the cell keys exact, but a one-way slide stays refused by:
the cell vector is position-indexed and not permuted (lookups above); cell centre and rect are not moved; heights,
paint, type map, footprint and water grids and the descriptor grid `[+0xBC]` are not shifted or re-keyed; the key at
`0xC82E6B` has no I-patch for the day the centre moves. Round trips stay as built (restored in the same run).

Claims:

- V-022-67 Cells are 0x140-byte slots built in `0xC815E0` (ctor `0xC86170`) from `0xC29EB0(i)`; +0xC / +0x10 are the
  centre, +0x40..+0x4C the rect; the only call chain is `0xC815E0` <- `0xC85360` <- `0xC622D0` <- callback from
  `0xC6CF80`. Upgrades I-022-45 for the constructor half.
- V-022-68 The centre feeds the `0xB2D882` key at `0xC82E6B` and chunk-descriptor lookups through `0xC2A470`.
- V-022-69 `0xC80150`, `0xC801B0`, `0xC7EC50` find a cell by position through the owner vector index; `0xC7EBD0` tests
  the cell rect.
- V-022-70 No S3SS pattern or address and no Apex hook row lies on an R-7 site; S3PP has no terrain feature.
- I-022-47 Apex's `LotPassSite` write at `0xC7F87D` ends before site D.
- I-022-48 With the safe point, a thread created after the snapshot cannot reach a site before the writes end.

#### 8.8.14 R-8 terrain tables in the slide (branch `feature/rebase-terrain-slide-1127`, 2026-11-27)

Switch `[Rebase] TerrainSlide=0` (default off; needs `CellKeys=1` and `GridKeys=1`, logs `R-8 off` otherwise).
Static census on game-copy copies of TS3W.exe (Steam 1.67, capstone), then the shift for every structure §8.8.13.1
listed. Result: every table moves exactly on whole-cell steps (multiples of 256 m), round trips are bit-identical,
and one-way slides **stay refused** with a narrower reason (hard stop below).

Census (offsets from the holder; [v] = read in the disassembly, [i] = inferred):

| Holder | Where | What moves on a step of (dx, dz) | Tag |
|---|---|---|---|
| Owner slot grid | WorldTerrain = WM+0x58 (vt `0x107A664`), +0xB0 vector of cell pointers, cols +0xC0, rows +0xC4, +0xC8 = 0x100 | rotated by d/256 (dense: null slots are illegal) | [v] |
| Cell | 0x140 bytes; +4/+8 x z, +0xC/+0x10 centre, +0x40..+0x4C rect | + d on all eight ints (R-7 slots +4/+8, R-8 the rest) | [v] |
| Cell scene model | cell+0x6C, Terrain SceneModel 0x2D0 (vt `0xFF97F8`), translation set at `0xC7FE8C..0xC7FED4` | translation + shift through the pass-V writer (`0x6F51C0`); the gate refuses if pass V also lists it | [v] |
| Cell physics shape | cell+0x70, added via `0x686ED0` -> `0x6823E0` into the realm vector | moved by pass P (the gate refuses a shape not in P's list) | [v] |
| Cell AABB, vertex/index buffers, kd-trees | cell+0x20/+0x30, +0x7C/+0x80, +0x84/+0x88 | nothing: cell-local | [v] |
| Descriptor array | TerrainData (TD) = WM+0x54 (vt `0x1076B0C`), +0xAC/+0xB0 vector of 0x70-byte records; pointer grid +0xBC (cols +0xCC, rows +0xD0, index (z>>8)*cols + (x>>8), no origin term) | records rotated by d/256 with the slot grid (paired by index in `0xC80300`); +0/+4 ints, +0x10/+0x14 and +0x20/+0x28 floats + d; shape +0x38 (not in the physics world) its +0x10/+0x18 + d; kd-tree +0x30 cell-local | [v]; +0x34 local [i] |
| Road records | rn = WM+0x5C, +0x1C/+0x20 16-byte records per descriptor index (`0xB775F0`) | rotated with the descriptors; RoadsDirty rebuilds them | [v] |
| Road key list | rn+0xC0/+0xC4 u64, low half = descriptor index | low half remapped (only with `InferredSlots=1`) | [i] |
| Type map | TD+0x64.. (stride +0x6C, uniform bytes +0x74, dword index +0x94; reader `0xC2A1F0`) | both grids rotated by d/4 | [v] |
| Blend (paint) map | TD+0x0C (vt `0x1076334`), layer vectors +0x1C/+0x2C/+0x3C, one entry per 16 m tile (`0xC21AE0`) | every layer table rotated by d/16; refused while the paint pager holds the map (it keys entries by address and index) | [v] |
| Dirty rect | owner +0x148..+0x154 {x0, z0, x1, z1} (merge `0x5240D0`) | + d when not empty | [v] |
| Height map | TD+0x08 | null in live play (mode byte TD+0x1C = 1); the gate refuses `r8-heights-live` otherwise | [v] |
| G cells and layers | routing world +0x8C: u16 grid +0x1C (W = (maxX-minX)/4 + 1 with one padding column), layer grids +0x7A0 | rotated by d/4 under the routing lock in pass Rt | [v] |
| G payload trees | A +0x2C, B +0x48, C +0x64 (cell indices), body seeds +0x39C | cell indices + dC; tree B chunk key + chunk delta | [v] layout, value meaning [i] |
| G footprint polygons | tree D +0x7D0, 16-byte points | + d (only with `InferredSlots=1`) | [i] |
| LotCoverageMap | owner+0x178, lot id -> cell pointers | nothing: lots move by the same step | [i] |
| Key site H | `0xC82E6B` `8B 4C 24 24 8B 54 24 2C` in `0xC825F0`, resume `0xC82E73` | ecx/edx from the stack copies of the centre (taken at `0xC82645`/`0xC82649`, not rewritten before, no branch into the site) minus the terrain shift; installed with the R-7 sites under the same safe point (all eight or none) | [v] |

Run shape: the gate (`TtGate`, after the R-7 listing) checks every shape and refuses before any write
(`r8-owner-shape`, `r8-slot-grid`, `r8-terraindata-shape`, `r8-heights-live`, `r8-descriptor-count`,
`r8-grid-not-one-to-one`, `r8-cell-*`, `r8-descriptor-shape`, `r8-road-*`, `r8-type-map-shape`, `r8-blend-shape`,
`r8-paint-paged`, `r8-blend-layer-size`, `r8-needs-gridkeys`, `r8-g-shape`, `r8-g-layer-shape`). A step that is not
whole cells leaves the tables alone (R-7 only, logged). With R-8 on, pass T runs in one slice, the tables move at its
end (before RoadsDirty), and G moves in pass Rt under the routing lock; rollback undoes both in reverse; the round trip
checks a `terrain bytes:` hash over every table, the models and G (road records and keys are left out of the hash
because RoadsDirty rebuilds them). The terrain shift resets at world load and quit. Logging: `lists R-8`, one
`R-8 dir` line per direction, `terrain bytes`, `R-8 counters` at run end and world quit.

Pager coordination (docs/044): the paint pager tracks entries by pointer and index, so R-8 refuses while it holds the
map (`AtlasPaintPagerHolds`); the follow-up is a tile offset in the pager instead of a rotation. Heights and the tile
pager are moot in live play (no height map); the gate refuses if one is live.

**Hard stop (one-way):** the owner slot grid is dense and EA has no empty cell and no strip loader: every slot must
hold a built cell (`EnumCells` and EA's lookups `0xC80150`/`0xC801B0`/`0xC7EC50` take the slot as a live cell). The
cells that leave the window wrap into the entered strip and still carry the meshes, kd-trees and resource keys of the
place they left. Nothing exact can fill that strip without a cell builder for it (`0xC815E0` runs only from the world
load chain, V-022-67). The unmapped list now names `terrain entered strip` instead of the terrain tables and the G
payload, so one-way slides stay refused (code -10). The offline self-check proves both halves: the slid world equals
the world built at the shifted origin on every table and every kept cell, and the entered strip holds the wrapped cells.
What would lift it: a strip builder (call the `0xC815E0` cell build for the entered keys, or stream the strip through
the tile pager) — a separate design, not approximated here.

Self-check (`rundll32 atlas.asi,AtlasRebaseSelfCheck`, fake terrain world): 24 R-8 checks (gate refusals, cell slots,
three round trips, rollback, one-way vs shifted world on cells, descriptors, shapes, models, type map, blend layers,
dirty rect, roads and G, unmapped list, site H); rebase total PASS 386/386. A mutation of the tree A index add fails 5.
Paint pager self-check PASS 24/24.

Dev command: `rebase slidecheck dx dz` (Rebase.cs) runs the hub rules (reported only) and the native dry run (code -11 =
would run), drains and releases the route worker, writes nothing. s3 queue `atlas-rebase-terrain-slide-1127` (dry run).
Household rule: nothing is written in the dry run; a real slide would move the household's terrain with everything
else by the same exact step, and the one-way case stays refused.

Claims:

- V-022-71 Owner+0xB0 is a dense slot grid of cell pointers (cols +0xC0, rows +0xC4); TD+0xAC is the descriptor array
  paired with it by index in `0xC80300`; TD+0xBC indexes descriptors from world 0 with no origin term.
- V-022-72 Descriptor +0x38 shapes are not in the physics world; cell +0x70 shapes are (`0x686ED0` -> `0x6823E0`).
- V-022-73 The cell scene model's translation is set once at creation (`0xC7FE8C..0xC7FED4`) and registered through the
  renderer (`0x6E84B0` -> `0x6E6480`), not the scene object manager.
- V-022-74 The height map is null in live play; type map and blend layers are origin-free grids (readers `0xC2A1F0`,
  `0xC21AE0`).
- V-022-75 Site H reads the centre copies at [esp+0x24]/[esp+0x2C], stored at `0xC82645`/`0xC82649` and not rewritten
  before `0xC82E6B`; esi is rewritten at `0xC828A8`/`0xC82AA6`, so the patch uses a global shift.
- I-022-49 The road key list low half is the descriptor index (used at `0xB7D7B0` via `0xC29EB0(lo)`).
- I-022-50 G tree D points are world positions (x +0, z +8).
- I-022-51 LotCoverageMap stays valid because lots move with the same step.
- I-022-52 Descriptor +0x34 is a second cell-local kd-tree.
- I-022-53 No EA path tolerates a null or placeholder terrain cell in the slot grid (the hard stop rests on this plus
  the absence of any strip builder outside the load chain).

#### 8.8.15 R-9 entered-strip builder (branch `feature/rebase-terrain-slide-1127`, 2026-11-27)

Switch `[Rebase] StripBuild=0` (default off, needs `TerrainSlide=1`), rebase=8. Static work with capstone on a
game-copy copy of TS3W.exe (Steam 1.67), no game run. Result: the cell half of a strip build is EA's own code and is
built and proved offline; the data for the entered place is not reachable in this build, so the gate refuses before
any write and `terrain entered strip` stays in the unmapped list.

**What a cell needs** [verified unless marked]. `0xC815E0` is not a geometry builder: it sizes the slot grid from TD
(+0xCC / +0xD0), allocates the 0x140-byte slot block, and per descriptor i runs the ctor `0xC86170` and copies x, z,
w, h, centre, rect and the flags +0x50..+0x57 (+0x50 / +0x54 from `[owner+0x14]+0x1B4 == 0`, +0x51..+0x53 = 1, +0x5C
= 0). `0xC85360` = `0xC7F410` (owner-level init, once, guarded by +0xF2) + `0xC815E0` + `0xC85270` + owner +0xF3 = 1.
`0xC85270` in live mode (TD+0x1C != 0) runs per cell the stream step `0xC83D00(owner; cell, &flag)` and the physics
block: remove + release the old +0x70, `0xC2A040(TD; centre x, centre z, &cell+0x70)` (clone of descriptor +0x38
through its vtable +8), add `0x686ED0(shape, 0)` to `[0x11CF490]`. Geometry is not loaded there: `0xC83D00` is the
cell's LOD state machine (+0x60 wanted, +0x5C current; resource handles +0x64 / +0x68, buffers +0x7C..+0x88, the road
calls `0xB7F640` / `0xB79E90` / `0xB78AA0` / `0xB79EF0` on WM+0x5C, the model by `0xC7FA70` at its end), and the frame
update `0xC845C0` calls it for every cell whose +0x5C differs from +0x60 (`0xC84AE0..0xC84AF2`), loading `0xAE39399F`
(fallback `0xE1BC019F`) by the key of site B: instance (lod-1 flag << 48) + (z << 16) + x, group 1 (`0xF7EB40` read as
`_allmul` [inferred]). The descriptor's mesh comes from the TD load `0xC2ECA0` loop (`0xC2EDF2..0xC2EEE6`):
GetResource (manager slot +0x18) of {(z << 16) + x sign-extended, `0x033B2B66`, group 1}, kd = resource slot +0xC,
`0xC2A840(TD; x, z, kd, 0, {0, (u32)TD+0x34 * 0.5, 0, 0})` (frees +0x38, swaps the kd-trees +0x30 / +0x34 by their
refcounts, builds the 0x70-byte mesh shape vt `0xFEFA3C` into +0x38), then resource slot +4. The descriptor's other
fields come from the paint header `0x9063660D` parsed for the whole world (`0xC2DC70`), and the type map and blend
layers from whole-world readers (`0xC2C4D0`, `0xC29DB0`, `0xC29CE0`). EA's per-cell teardown is the world unload
`0xC7E6D0` (from `0xC7F2C0`): renderer `[0x11D1860]` remove `0x6E84C0(+0x6C)`, physics remove `0x686F50(+0x70)`,
dtor `0xC85F10` (releases every member +0x64..+0x120), then the slot block. `0xC83200` (frame update, `+0x5C = 4`) is
the edit-mode rebuild from live heights (`0xC24380` on owner +0x68), not a live-play path.

Can the per-cell build run outside the load chain? Yes for the cell half: `0xC83D00` and the physics block run every
frame from `0xC845C0` on the main thread, and the dtor / ctor touch only the cell; from a main-thread slice under the
R-7 rules they run in EA's own context [inferred from the callers; not traced at run time]. The blockers are data, not
code:

| Need | Source in this build | Gate code |
|---|---|---|
| `0x033B2B66` and `0xAE39399F` / `0xE1BC019F` of the entered keys (source frame, z << 16 \| x) | none: the loaded world holds only its own cells, region files are re-keyed to region-local instances (`world-regions.ts split`), and no Atlas code registers a database (manager slot +0x34, docs/39 of sims-3-modernization) | `r9-no-source` (FindDatabase, slot +0x44, per key) |
| source x / z of the entered place | below 0 on a step that enters the low side (a +d slide): no key exists | `r9-source-range` |
| descriptor paint-header record, type map rows, blend tiles of the strip | none: whole-world parsers only | `r9-grid-source` |
| no lot in the leaving strip | lot items of pass L, integer bounds +0x154..+0x160 (household, active, near and every other lot) | `r9-lot-in-leaving-strip` |
| EA's builders as read | 12 byte checks at start (dtor, ctor, stream step, clone, descriptor shape, physics and renderer getters / add / remove, FindDatabase, the frame update's restream test) | `r9-shape` |

**Alternatives.** (A1) direct calls of EA's per-cell build for the entered keys: exact for the cell half, needs the
keys reachable. (A2) A1 plus a scratch TD: run EA's own `0xC2ECA0` on a fresh TD (ctor `0xC2CCD0`) over the
region's package, then copy the strip's descriptors, type map rows and blend tiles; exact by construction, but mode 1
reads the paint header through FindDatabase (highest-priority database with instance 1), so the region package would
shadow the main world's instance-1 resources for every thread while it is registered: needs a private lookup or a
re-keyed copy first. (B) the tile pager (docs/044): the paint pager is exact-redirectable for paint, heights are moot
in live play, but nothing pages the type map, the descriptors or the cell resources. (C) descriptors and scene models
only, with EA's constructors: leaves paint and the type map of the place that left. **Chosen: A1 for the cells and
descriptors, data through a strip pack** (the region's `0x033B2B66` / `0xAE39399F` / `0xE1BC019F` re-keyed to global
instances, body +20 patched, the step world-stitch already does for cells, registered with slot +0x34), with A2 for
the grid half. Exactness of moved cell bodies needs one height quantisation across the set (WTXT +18, docs/004
§3.7) [inferred precondition, to be checked by the tool]. Not built: the strip pack, its registration, A2.

**Built (native/atlas/rebase-strip.inl, rebase-strip-check.inl).** Gate `R9Gate` in the one-way precheck after R-8's
gate, read-only: plan (slots whose source column or row left the grid; window x / z, source x / z = window - terrain
shift after the step, the cell that wraps in and its source), the refusals above, then the resources held before the
first write. Builder `R9One` per entered cell: renderer and physics remove, dtor, descriptor x / z and position floats
to the slot (R-8's exact adds), EA's descriptor build (`0xC2A840` path), ctor, the `0xC815E0` field copy, the R-7 entry
(source = the entered place), stream step, clone, add; R-8's model list gets the new model (no freed pointer kept).
`R9Undo` rebuilds the cells that wrapped in, in reverse. Log: `R-9: StripBuild=..., EA builders n/12 match ...; grid
half not built (r9-grid-source)` at start, `R-9 plan: step (dx, dz), entered n cells (first source (x, z)), sources a/b,
lots in the leaving strip k` and `R-9 REFUSED <code>: entered strip not built, it stays unmapped; nothing written` per
one-way check, `R-9 counters at run end | world quit: gates, ready, refused, built, undone`.

Not wired into the live run: the build frees the cell's shape and model, which pass P / V items and the snapshot still
point at, so it must run as one atomic main-thread step after Verify with those lists swapped; built together with the
data half. Until then the gate's refusal is the only live effect, and `terrain entered strip` stays in the unmapped
list (its text now names the R-9 gate). One-way slides also stay refused by the other unmapped holders (routing world-lot
tree, FrameDatabase, effects, scene maps, window restore).

Self-check (fakes that do what the disassembly says): 21 R-9 checks, rebase total PASS 407/407: gate refusals (round
trip, lot in the leaving column, builder mismatch, no source 0/12, no grid half, east step with source x -256), the
unmapped list, then a -256 m one-way slide on the R-8 fake world plus the strip build equals the world built at x 0 on
every cell's x, z, size, centre, rect and flag byte, every descriptor position, frame and shape, every model
translation and every R-7 source key (entered x 1024); EA's call order per cell; the entered cells in EA's load state;
R-8's model list clean; the rollback brings every position back. A mutation of the source formula fails 4.

Claims:

- V-022-76 `0xC815E0` builds no geometry: per descriptor it runs the ctor `0xC86170` and copies x, z, w, h, centre,
  rect and flags; `0xC85270` adds the stream step `0xC83D00` and the physics clone `0xC2A040` per cell.
- V-022-77 In live mode the frame update `0xC845C0` streams a cell whenever +0x5C != +0x60 (`0xC84AE0..0xC84AF2`).
- V-022-78 EA's per-cell teardown at world unload is renderer remove `0x6E84C0`, physics remove `0x686F50`, dtor
  `0xC85F10` (`0xC7E6D0` from `0xC7F2C0`).
- V-022-79 The descriptor mesh shape comes from `0x033B2B66` {(z << 16) + x, group 1} through resource slot +0xC and
  `0xC2A840` with pos {0, TD+0x34 * 0.5, 0, 0}; the paint record, type map and blend layers have whole-world readers
  only.
- V-022-80 No Atlas code registers a resource database; region world files carry region-local cell instances.
- I-022-54 `0xC83D00`, the physics block and the cell dtor / ctor are safe from a main-thread slice outside the load
  chain (same thread as `0xC845C0`; in-flight handle loads are released by the dtor as at world unload).
- I-022-55 `0xF7EB40` is `_allmul`, so the geometry instance carries the LOD-1 flag at bit 48.
- I-022-56 Cell bodies moved between regions are exact only with one height quantisation across the set.

#### 8.8.16 R-9 sources, grid half and live wiring (branch `feature/rebase-terrain-slide-1127`, 2026-11-27)

Builds on §8.8.15. All off by default (`[Rebase] StripBuild=0`, `StripPack=`, `StripProve=0`); static reading of Steam
1.67 and offline self-checks only, no game run. Commits `7c86be2`, `5396ad1`, `931c1d9`, `000cede`; s3 queue
`atlas-rebase-strip-compare-1127` (s3 branch `feature/atlas-rebase-terrain-slide-1127` `285e0b4fa`, dry run validated).

**1 Strip pack** (`tools/strip-pack.ts pack <Set>.atlas.json`). The cell resources of every region but the main one
(`0x033B2B66`, `0xAE39399F`, `0xE1BC019F`), re-keyed from region-local instances to the set's global frame (low 32 bits
`(z << 16) + x` in metres from the main world's origin, LOD flag above kept, the key copy at `0x033B2B66` body +20
rewritten) into one package `<root>\ts3native\atlas\sets\<Set>\<Set>.strip.package`. Refuses when the height
quantisation differs across the set (height scale +8 and paint header max height), on a duplicate key, a key past
0xFF00 m, a region not in `InstalledWorlds`, or while the game or CAW runs. The grid half is not packed (below). The
native side opens it read-only and registers it with EA's resource manager (`[0x11C78D8]` slot +0x34 `0x4B2D00`,
thiscall (add, db, priority), ret 0xC) at the world-load entry, priority -2000, below every EA database (world 0,
-1000..-1200); removed at the next load and at world quit, with our own reference kept so EA's remove never closes it.
`StripPack` takes a full path or a bare set name.

**2 Grid half.** EA's readers take the first key of a type in the database they are given (header `0xC2DC70` through
db vt+0x30 `0x7D9060`, type map instance 1), so a registered region would shadow the main world: each source region's
own world file is opened unregistered and read into a scratch TerrainData, EA's way: `0x4E3FB0(0xD4, 4, 0, tag, 0, 0,
0, 0)`, ctor `0xC2CCD0`, +0x1C = 1, header `0xC2DC70(db, flag, 1, &ver)`, reader context `0x7D76F0(db, flag)`, then
ver < 0xB old blend `0xC29DB0` else type map `0xC2C4D0` and +0x1F = 1, blend `0xC29CE0(&ctx)`, context dtor `0x7D7760`
(the `0xC2ECA0` order without its descriptor loop). Released at run end as EA releases a TD (+4 = 1, vt[0](1)
`0xC2D700`). Shape checks against the live TD before anything moves: +0x34 / +0x38 / +0x10 equal (`r9-grid-quant`),
cell grid = region size (`r9-grid-shape`), palette TD+0x44 bytes (`r9-grid-palette`), type map stride and counts
(`r9-grid-type-map`), blend tiles and layer counts per vector (`r9-grid-blend`, `-blend-layers`). Moves, in the strip
step before the cells: descriptor layer-id vector +0x3C..+0x4F and lot-pass table +0x50..+0x6F by swap, header floats
+0x10 / +0x14 by value (region frame to slot, whole metres); type map uniform bytes and dwords by value, each detail
block into a detail slot the strip's old content held (each referenced once in the whole table, else
`r9-grid-type-map-shared`; too few, `r9-grid-type-map-detail`), so the live +0x84 vector never grows or moves; blend
tile entries of every layer by swap. The undo restores the saved type map and swaps back; the scratch TD frees what it
ends up holding. The gate (sim thread) checks only that every source region file exists (`r9-grid-source`).

**3 Live wiring.** After Verify, before the commit, one main-thread slice (`stripStep`) runs grid prep, the cell builds
(§8.8.15) and `R9Check` (every entered cell at its slot place, a shape pass P lists, R-7 source as planned). Each cell
rebuild re-points pass P items and snapshot slots from the freed shape to the new one (`R9Remap`) and R-8's model list
(`R9ModelSwap`). A failed step is `r9-strip-build` / `r9-strip-ceiling`: the rollback rebuilds the cells that wrapped
in, undoes the grid half, then R-8 and the snapshot go back (main thread). `StripProve=1` (test only) takes the entered
strip off the unmapped list; without it one-way slides stay refused.

**4 Leaving-strip lots.** The script half (`Rebase.SlideRefusal`, real slides only) walks lots in the dropped column:
household, active, home, property, Sims on it, near and unknown scope refuse (`lot-in-leaving-strip: ...`, the P1
`PagedLots.Refusal`); one other lot is paged out and dropped through P1 (more than one: `leaving-strip-lots-over-pager`,
P1 holds one page). The native gate counts empty shells (P1 drop, born paged) as `paged shells` and refuses any live lot.

**5 Live comparison.** After a passing step the window logs `R-9 hash strip <structure> cells <n>` for cells,
descriptors, shapes, keys, paint, type-map, blend (positions in the window frame; type map detail and blend tiles by
content). `rebase striphash x0 z0 x1 z1 ox oz` (icall `StripHash`, read-only) logs the same as `ref` for a loaded
world, positions minus (ox, oz). `tools/strip-compare.ts <window log> <ref log>` passes when every structure is equal
with cells > 0. Job 1: set AtlasStripSet (AtlasStrip_8192 split into 2048 m regions, strip pack), slidecheck and real
slide -256 0 (entered x 1792, source x 2048 = region (1, 0)); job 2: AtlasStrip_8192.world, `rebase striphash 2048 0
2304 2048 256 0`.

Self-check PASS 435/435 (28 since §8.8.15, kd-tree check included): shell gate, snapshot and P-list remap, R9Check, undo shapes; grid half on
fake TDs (shape refusals, type map refusals before any write, the move equals a TD built at the shifted origin on paint,
type map, blend and descriptor floats, detail slots reused in place, undo bit for bit on both TDs). Mutations of the
blend source index and of the detail restore each fail it.

Claims:

- V-022-81 `0x4B2D00` (manager slot +0x34) is RegisterDatabase(add, db, priority): AddRef, db vt+0x04, attach hook
  vt+0x48; EA registers the world database at `0xC6CC40` with priority 0 and removes it via `0x7D8E50` in `0xC6B780`.
- V-022-82 The grid readers `0xC2DC70`, `0xC2C4D0`, `0xC29DB0`, `0xC29CE0` open the database they are given directly
  (`0x733DA0`), so the region file needs no registration; `0xC2C4D0`'s fallback (`0xC2C5AB`) searches every database
  when {1, 0x06DC847E} is absent.
- V-022-83 Type map dwords TD+0x94: bit 31 = uniform (byte TD+0x74), else the index of a 16-byte detail block in TD+0x84
  (`0xC2A1F0`).
- V-022-84 Blend layers are {u32* tiles, count}; a tile <= 0xFF is a weight, else an owned 0x100-byte block; TD,
  vectors, layers and blocks share the global heap `[0x11CB864]` (packages use `0x4E41F0`).
- V-022-85 Descriptor record: +0x3C..+0x48 the chunk's blend layer-id vector (`0xC2B580`), +0x50..+0x6F the lot-pass
  hashtable (filled only for header version >= 0xB), no field points back to the TD.
- I-022-57 Mid-game registration races EA's unlocked GetKeyList walk (`0x4B1AE0`) as EA's own mid-load adds do; ours
  is at the load entry.
- V-022-86 Blend +0x1C play layers are created only by the old-format reader (`0xC234B0`, from `0xC238E0` via
  `0xC29DB0`); the new-format reader fills +0x2C index 0 (`0xC22DD0` from `0xC23EE9`); nothing copies +0x2C into +0x1C;
  `0xC2B580` reads the type map when TD+0xA8 = 1 (`0xC2B59C..0xC2B5D2`).
- V-022-87 `0xC2A840` releases the old descriptor shape (`0x682760`) and swaps the kd-trees with AddRef / Release
  (`0xC2A88A..0xC2A8F6`); the cell's physics clone is a new KDTreeShape holding its own kd-tree reference at +0x60
  (`0x67E5B0`, `0x682950`); height raycasts `0xC2A570` / `0xC2A6D0` and the road builder `0xB7E9F0` use descriptor
  pointers within one call; the cell stores no descriptor pointer (layer ids copied by value into cell+0x120).
  `R9Check` now also requires the new shape and the clone to hold the descriptor's current kd-tree.
- I-022-58 On new-format worlds blend +0x1C stays empty and every play-time reader of it sits behind TD+0xA8; the swap
  moves whatever both TDs hold, with equal counts checked (mixed formats refuse on the layer counts). Not checked:
  routing / footprint code, the physics world's use of the clone, clone +0x40 / +0x44.
- I-022-59 After R-8's rotation the live tables are indexed by window-frame position, so the strip's table rows are
  the entered cells' slot places.
- I-022-60 A detail block is referenced by one type-map dword (checked live; refuses otherwise).
- I-022-61 The scratch TD's release frees the swapped-out live blocks safely at run end (nothing else holds them).

#### 8.8.17 UH: the five remaining unmapped holders (branch `feature/rebase-unmapped-holders-1127`, 2026-11-27)

Scope: entries 1 to 5 of `kUnmapped`:
- the routing world-lot tree, with its polygons, portals, paths and lot planner matrices;
- the FrameDatabase;
- effects;
- scene maps;
- window restore.

Entries 0 and 6 (terrain tables, water grid payload) belong to R-8 / R-9 on `feature/rebase-terrain-slide-1127` and are not touched here.

Method: static only, capstone on the Steam 1.67 copy plus three helper agents. No game run.

Build:
- Code is in `native/atlas/rebase-uh.inl` and `rebase-uh-check.inl`, hooked into `rebase.cpp` by one-line calls (RB_VERSION 7).
- Seven switches in `atlas.ini [Rebase]`, each 0 by default: `WorldLotTree`, `LotEntries`, `FrameBlock`, `SceneMaps`, `Effects`, `RoutePaths`, `LooseFootprints`.
- All of them switch themselves off when any of 31 EA site byte checks differs; `LooseFootprints` also needs its three entry hooks in before the first world load.

Self-check: `rundll32 atlas.asi,AtlasRebaseSelfCheck` gives PASS, 420 checks on the branch (360 before, plus 60 UH checks on fakes); 495 on main after the R-8 / R-9 merge (docs/031 §16.6).

| Holder | Stores | Writers / readers, heat | EA rebuild? | Method (built?) | Status |
|---|---|---|---|---|---|
| UH-1 world-lot tree | one tree per routing level: origin = min +0x04 / +0x08, max +0x0C / +0x10, root +0x24, side S0 +0x38; nodes store no coordinate | planner `0x627100` pin / unpin; queries in every route plan (sim thread, routing lock) | none short of a world reload | origin moves with the content: min' = min + d - m S0/2, m in {-1, 0, 1}, root child slots permuted; O(1), no EA call (built, `WorldLotTree`) | layout verified; permutation exact by construction; G-600 |
| UH-2 world-lot footprint polygons | per-level cache [fp+0x38] + 0x24 i: polygons of 8-byte points, bounds +0x10..+0x1C | `0x80E570` fills it from the object; read in every plan | the `+0xF8` invalidate is `ret 4`; refill only on lot ref 0 -> 1 | S on every point and bound of footprints in the world-lot tree with lot count 1; count > 1 refuses one-way (built, `WorldLotTree`) | verified; footprints in no tree: G-601 |
| UH-8 footprints in no tree | world-space polygon caches of count-0 footprints | 1 -> 0 transition `0x6669A7` converts to world; `0x80EC30` transforms in place | none (no refill from the object) | own registry by entry hooks on `0x80EED0` / `0x80F2F0` / `0x807AA0` (before the first world load), S of every valid level in the window (built, `LooseFootprints`) | layout verified; frame of count-0 caches inferred, G-613 |
| UH-3 lot planner entries | matrices +0xA0 / +0xE0; room portals (world point +0x50 / +0x54, chunk bits +0x4C); anchor chunk +0x0A; edge hash +0x120 | `0x630CF0` at lot add; read in every lot route | builders `0xAB2F00` / `0xAB2E30` (pure on lot +0x190 / +0x1A0) | builders run on a scratch lot at the new origin, after proving they give the stored bytes; portals S + chunk delta; hash re-keyed by delta << 16 (built, `LotEntries`) | verified; world-lot portals G-607; anchor "none" G-608 |
| UH-7 routing finished paths | routes (RouteManager [0x11D40C4] list +0x38): event points +0x70 / +0x80, end point +0x130, point / radial goals, path nodes (stride 0x30), portal records +0xC0, progress caches +0x110 / +0x130, interest points | route planner and followers (sim thread); EA has no asynchronous route job (`0x82C6E0` under world+0x918) | re-plan only | S per point, planned at the gate under R+8, written in pass Rt; a route made or destroyed since the gate aborts; a route with points on both sides of the window refuses one-way (built, `RoutePaths`) | verified layout; G-612 |
| UH-4 FrameDatabase | 3-slot ring of sim frames (type-B pose blobs, so no in-place shift) | publish `0x593600` on the sim thread; consume `0x693780` every render frame | EA's own consume switch +0xF8 (`0x593550`, guard `0xD0A080`) | set +0xF8 = 1 at the gate (xchg, old value kept); round trip or FAIL restores at once; one-way PASS: a watcher restores after three publishes (built, `FrameBlock`) | consume skip verified; three-publish bound inferred, G-603 |
| UH-5 scene maps | fog centres SOM+0x1188 (world); 6 maps of ids; SceneModelArrayMap keyed by 256 m cell | fog: writer `0x701EA0`, sampler `0x6FE8C0` (main thread, no lock); arrays: `0x6FA430` -> `0x6E4130` | array map: EA re-keys at the next draw flush after the virtual writer | fog S in pass V (main thread), rollback by key; SceneModelArray (vt `0xFF99D8`) left out of V (built, `SceneMaps`) | verified; SpeedTree per-tree data cluster-local is inferred, G-604 |
| UH-6 effects | effect source / copies / world point, Particles live particles, emitter, bbox, held point; Ribbon points, head, bbox; restart for MetaParticles, FastParticles, Distribute, Decal | `EffectsWorld_Update 0x91BAB0` every frame, main thread, no lock | recompute `0x92E0C0` (dirty bit +0x44 bit 2) re-sends component transforms; comp Stop / Start | in-place S at the start of pass V (main thread) + EA's dirty bit; component restart for the four unmapped types on one-way (built, `Effects`) | walk and Particles / Ribbon verified; restarted types G-610 |
| window restore at load | sidecar shift vs world-file holders loaded at the origin | load chain `0xC6CF80` | none | design A picked: one-way slide of the world-file subset at load (hook sites below); not built here | blocked on R-8 / R-9 and the sidecar slot map, G-606 |

**UH-1 detail.**
- Planner P = [routing world +0x95C].
- Lot hash P+0x48: buckets +0x4C, count +0x50, node key u64 +0, entry = node + 0x10, next = node + 0x190 (`0x627E00`).
- World lot = [WM+0xB0] (`0xC88FD0`), id at +0x48 / +0x4C. Its trees are the vector entry+0x74 / +0x78.
- Tree vtable `0xFED994` (ctor `0x664650`).
  - `0x6646F0` sets min = floor(rect - c) and max = ceil(rect + c), with c = P+0xB8.
  - Cursor box x = idx * side + [tree+4] (`0x662F00`).
  - Point test `0x663900`: min <= p < max.
- Internal node: 0x1C bytes, vtable `0xFEC0C0`. Kind +4 = 1, refcount +7, parent +8, children at +0xC + 4k with k = ix + 2 iz (table `0xFEED3C`).
- The gate picks, per axis, the largest m with min' <= floor(window min - c) and min' + S0 >= max. Max stays as it is.
- Refusals:
  - `uh1-child-out`: a child would leave the root.
  - `uh1-root-leaf`: a root leaf with m != 0.
  - `uh1-no-return`: a round trip does not find the original min again.

**UH-2 detail.**
- Entry hash [P+0x24]: buckets +4, count +8, node key u64 +0, entry +8, next +0x10. Entry holds fp at +8 and tree at +0xC (insert `0x665C50`).
- Lot count = bits 26-30 of fp+0x34 (`0x80E0E0` / `0x80E130`).
- Levels = vt[0]; it is `0x619EF0` (= 1) for the five polygon classes read.
- The gate first runs EA's flush `0x627100` under the routing lock.
- A cache with valid byte +0x20 = 0 is left alone: EA fills it from the object, which has already moved.

**UH-3 detail.**
- Rooms: [e+0x90, e+0x94), 0x44 bytes each. Portal pointer vectors at room +0x04 / +0x08 and +0x14 / +0x18. Each portal sits in two rooms, so a visited set prevents a double shift.
- Chunk index = int((x - ox) / 32) + int((z - oz) / 32) w, so delta = dcz w + dcx.
- Edge hash entry+0x120: buckets +0x124, count +0x128 (`0x623CFC`). Node key chunk << 16 | wp at +0, next +8 (find `0xD38B00`).
- Refusals:
  - `uh3-matrix-stale`: the builders differ from the stored bytes.
  - `uh3-portal-dropped`, `uh3-anchor-dropped`, `uh3-edge-key-dropped`: a portal, anchor or key whose chunk would fall out of the grid.
- Writes happen in pass Rt, under the routing lock, after the table rotation.
- Every value is compared with its gate value before it is written. A difference (`uh-changed`) aborts the run with nothing written.

**UH-4 detail.**
- Singleton [0x11CDD2C] (`0x5934C0`): slots +0x14 (3 x 16 bytes), read +0x68, write +0x6C, count +0x70, lock +0x48.
- Publish `0x593600` (called from `0x76C8A0`):
  - w = (w + 1) % 3, then count++;
  - cap = 2 + (+0xFC != 0);
  - read = (w - cap) % 3 when count > cap.
- The consumer pair is (read, read + 1) (`0x593440`). `0x693780` skips at `0x69379E` while [fd+0xF8] is non-zero.
- Three publishes after the gate fill every slot with post-slide frames, whatever the cap.
- A world quit or a new database pointer stops the watcher. A block still held from the last slide is reused, keeping EA's old value.
- I-022-40 is too weak: models are rewritten from pre-slide frames until a new frame is published, not "for at most two frames".

**UH-5 detail.**
- SOM maps are 0x20 bytes (buckets +4, count +8); all access lies in `0x6FE3F0`..`0x705365`.
- Maps with no position (method: none): SceneObjectLocationMap +0x1034, SceneNodeMap +0x1054, LotSceneNodeInterfaceMap +0x1074, mSpeedTreeClusters +0x1094, mInstanceModelKeyMap +0x1148, the TintOpacity trees +0x10F4 / +0x1110 (colour, fade timers), mUnfadeableObjects +0x1170.
- SceneModelArrayMap +0x1128: key from `0x6FA620`, the 256 m cell of model+0xB0 for lot-0 instances.
  - Instances (vt `0xFF9BF8`) are in the id hash. Pass V's virtual writer reaches `0x6FA430`, which puts them on the dirty list; the draw flush `0x6E4130` re-keys that list. One draw frame must run before the fade lifts.
  - Arrays (vt `0xFF99D8`) have a writer `0x6F80A0` that ignores the matrix. Message-made arrays are in the id hash and would fail V's check on a one-way slide, so `SceneMaps=1` leaves them out. Auto batches (`0x702850`) are never in the id hash.
- Fog record: centre x, y, z and an x copy at node +0x10..+0x1C, next +0x40. Written by message `0x099B63B3` (`0x701EA0`).

**UH-6 effects (built, `Effects`).**
- Walk [verified]: EffectsManager `[0x11D2E50]` (written at `0x720DBF`); worlds in the hash at mgr+0x364 (buckets +0x368, count +0x36C; node key +0, world +4, next +8); per world the slot array `[+0x30]` indexed by the live vector +0x50 / +0x54 and the pending vector +0x40 / +0x44. Child and Sequence effects are in the same lists, so each effect is handled once and type-0 components are skipped.
- Effect fields: transforms of 0x38 bytes (x +4, y +8, z +0xC, flags word +0 with bit 1 = rotation). Parent +0x60, source +0x98, target +0xD0, pair +0x108 / +0x140 (while byte +0x27C). The recompute `0x92E0C0` copies +0x178 / +0x1B0 / +0x1E8 from +0x60 / +0x98 / +0xD0 (they are not previous-frame transforms, a correction to the earlier note) and writes the world point +0x24C..+0x254.
- Shifted in place at the start of pass V on the main thread, for every effect whose world point lies in the window: the source and its copy (only while the parent transform is identity; a child's source is rewritten by its owner), the world point, the pair, the target (only when a Beam component reads it). Then EA's dirty bit +0x44 bit 2, so the next update re-sends every component transform. Pass V then writes the Swarm scene objects through vtable +0x20 (`0x719E20`), which sets the same source again.
- Particles (interface vtable `0x103EDD0`, object = comp - 8): every live node (sentinel +0x1C, next +0, count +0x24) at +0x14 / +0x1C, emitter +0xBC, bbox +0xA0..+0xB4, held point +0x138, world xf +0xC8. ParticlesEffect +0x100 is the parent-space argument and is not shifted. `SetTransform 0x8F6900` moves the bbox by the emitter delta, which is then zero.
- Ribbon (`0x103F9E8`, object = comp - 4): points +0x13C / +0x140 (12 bytes each), head +0x6C, bbox +0x54..+0x68, world xf +0x84.
- Cached only (rewritten from the effect at its recompute): Sequence, Sound, Shake, Camera, Model, Screen, Game, Beam.
- Restarted on a one-way slide, visual only: MetaParticles `0x103E150`, FastParticles `0x103D2F8`, Distribute `0x103CD10`, Decal `0x103C3D8` and any unknown type. Their world xf (and emitter) is shifted first; then component Stop(1) and Start(effect +0x3C), the arguments EA's `0x92CED0` / `0x92D9B0` pass. The restart is per component, so the effect-level start message `[VE+0x58]` is not posted. Counted.
- Rollback: the inverse step on the recorded effects, on the main thread. A rollback on the sim fallback leaves them shifted (visual only; logged and counted, G-611).
- Values that are not exact under the step are rounded and counted (effects are visual only; the sim does not read them [inferred]).

**UH-7 routing finished paths (built, `RoutePaths`).**
- Walk [verified]: RouteManager R = `[0x11D40C4]` (ctor `0x753750`), mutex R+8 (EA's lock `0x4E16F0`), list head R+0x38 (node next +0; route = node - 0x10; route vtable `0x10047CC`; route event args share the list and are skipped). Every route constructor registers (`0x75DA40`, `0x7615D0`, `0x761670`).
- Points: route +0x70 (while byte +0x61), +0x80 event source (when not 0; +0x90 is a direction), +0x130 (while byte +0x141); goal container `[+0x144]` (list +0x18, dest = node - 4: point `0x10041C8` +0x30, radial `0x100423C` +0x40; slot and lot goals hold ids); paths from the list +0xE0 and their sub-path chain +0x17C: nodes `[+0x98, +0x9C)` stride 0x30 at +0, portal record +0xC0 (type +0xB0 = `0x50660D52`), progress cache +0x110 / +0x130 (while +0x144), interest points (list +0x170; +0x10, and +0x20 when not 0). Containers, paths and interest points are shared: each is planned once.
- Planned at the gate under R+8, written in pass Rt with the other UH values (compare before write). The route list count and hash must equal the gate's at the write, or the run aborts (`uh7-routes-changed`).
- Refusals for a one-way slide: a route with points on both sides of the window (`uh7-route-straddles`), an unknown goal type, a path type other than plain / portal with a point at +0xC0.
- EA has no asynchronous route job: the only job site `0x82C6E0` runs under world+0x918. Our `[RouteAsync]` worker is parked through the gate by `[Rewind] Park=1` (atlas.ini).

**UH-8 footprints in no tree (built, `LooseFootprints`).**
- A count-0 footprint (bits 26-30 of +0x34) keeps a world-space cache: the only 1 -> 0 site `0x6669A7` converts with the lot-to-world matrix, and `0x80EC30` transforms cached points in place without re-reading the object [verified]; that no other 1 -> 0 site exists is inferred (G-613).
- EA keeps no list of footprints. UH-8 keeps one: entry hooks on the base ctor `0x80EED0` (insert; the only writer of the base vtable `0x1020AE8` besides the destructors), on `0x80F2F0` (the cache free, called by both destructors and the reset `0x80F3F0`: a planned footprint marks the run dead) and on `0x807AA0` (the base destructor body both destructors reach: erase). The hooks go in at Boot only before the first world load; otherwise the part stays off.
- The gate plans every valid level of every count-0 polygon footprint (the nine vtables) whose points lie in the window; some in and some out refuses a one-way slide. The writes hold the registry lock shared, so no destructor runs meanwhile; a footprint freed since the gate aborts the run (`uh8-fp-destroyed`) and its values are not written back.

**Window restore: design A picked, not built on this branch (G-606).**
- Census by source, on a load of a slid save [verified unless marked]:
  - From the world file, origin frame: terrain tables, cells and cell keys, roads, ponds, and R on old saves. The world-lot tree origin follows the world box [inferred].
  - From the save, window frame, or derived after load: objects, scene models and physics [inferred], lot records and lot planner entries, R on saves whose header carries the routing byte (`0xAAD1F0` / `0xAAD1F6`), script positions, the camera, effects [inferred].
  - Built after load from its inputs: the G map (`0x82A030` at step 14).
  - Open: where the fog map message `0x099B63B3` comes from.
- Load order of `WorldManager_LoadWorld 0xC6CF80` on a save load:
  1. CreateLotsFromLayer `0xC6D105` reads the lot records from the save, before world init.
  2. World init `0xC622D0` (pushed at `0xC6D16E`, run on the main thread while the sim waits) reads only WM+0x80, the world file: terrain, roads, cells, the world box, and R only when routing world +0x981 is set.
  3. LoadLots `0xC6D24E` / `0xC6D264` loads objects, footprints, lot entries and script state from the save.
  4. PostLoadInit `0xC6AEB0` (main thread) applies each lot's terrain and loads ponds from WM+0x80 at `0xC6AFCD`.
  5. The G build follows at `0xC6D33A`, then world events 0x0A / 9 (`0xC6D3E4` / `0xC6D402`).
- Design A: at load, a one-way slide of the world-file subset by the sidecar shift S, then the column load of the entered slots, the same loader as a live slide. It is exact for any whole-chunk S (base values in [4096, 8192) on the 2^-11 grid). With |S| >= 4096 nothing is kept and the restore is a pure column load.
  - H1, the end of world init on the main thread: redirect the push imm32 at `0xC6D16E` (`68 D0 22 C6 00`) to a thunk that calls `0xC622D0` and then runs the terrain (R-8), cell key (R-7), road and world-lot tree origin (UH-1) steps. This is before LoadLots and before PostLoadInit's per-lot terrain.
  - H1b: wrap the pond load call `0xC6AFCD` (`E8 6E 83 EF FF` to `0xB63340`) and shift each pond before it is stored, before the G build.
  - H2, the world event 0x0A call `0xC6D3E4`: the vacated-range scan and WindowCheck. A failure marks the save damaged, as today.
  - Old saves that take R from the world file are refused; such a save was never slid.
- Design B (the save bracket) is rejected:
  - It must keep every holder that a save writes or reads consistent in the middle of the save.
  - Travel saves cannot be refused, and two save writers (EditTown BuildRoutingData, SaveWorld) bypass the bracket.
  - It still needs the column load plus a full forward slide of every holder at load.
  - Its 8192 m limit is real: the origin frame is EA's 8192 m box, and window content outside it has no chunk slots.
- Not built here, because A cannot run without pieces that are not on this branch or on main:
  - the R-8 terrain step and the R-9 entered-strip loader (`feature/rebase-terrain-slide-1127`, not touched here);
  - a sidecar map from slot to region (today the sidecar holds the shift, epoch, seam stash and R-6 state);
  - the road and pond semantics for content that drops out of the box at load.
- Built here: nothing of A. Entry 5 stays on the unmapped list. Next step: after the R-8 / R-9 merge, build H1 / H1b / H2 on main behind `[Rebase] WindowRestore`, with self-checks on fakes.

**The unmapped list.**
- Entry 2 is left out with `FrameBlock=1`.
- Entry 4 is left out with `SceneMaps=1`, which adds the SpeedTree note.
- Entry 3 is left out with `Effects=1`, which lists the restarted types.
- Entry 1 is left out only with `WorldLotTree=1`, `LotEntries=1`, `RoutePaths=1` and `LooseFootprints=1` with a complete registry.
- Entry 5 (window restore) stays, so on this branch a one-way slide stays refused, whatever the switches.

**Logging:**
- one gate line per part (`UH-1 gate`, `UH-3 gate`);
- refusals as `RESULT REFUSED uh...`;
- the fog count (`UH-5 dir 0`);
- `UH rollback`;
- `UH-4` release lines (first four only);
- `UH counters at world quit`.

Claims:

- V-022-100 The world-lot tree's min +0x04 / +0x08 is the root origin, and no tree node stores a coordinate (`0x662F00`, `0x628B70`, `0x668BC0`).
- V-022-101 The lot planner matrices +0xA0 / +0xE0 come from `0xAB2F00` / `0xAB2E30`, which read only lot +0x190 and +0x1A0 (`0x630CF0`).
- V-022-102 The lot edge hash sits at entry+0x120, with buckets at +0x124 and count at +0x128 (`0x623CFC`).
- V-022-103 The render-side FrameDatabase consume `0x693780` skips while [fd+0xF8] is non-zero (`0x69379E`); `0x593550` exchanges that value.
- V-022-104 The regional fog map SOM+0x1188 holds world-space centres (node +0x10..+0x1C), written only by `0x701EA0`. Its sampler runs on the main thread with no lock.
- V-022-105 SceneModelArray models (vt `0xFF99D8`) ignore the matrix in their +0x20 writer `0x6F80A0`.
- V-022-106 Live Particles-component particles are stored in world space (`0x8FC540`); `0x8F6900` moves only the bbox.
- I-022-70 A point query between the new and the old tree min answers "inside, empty". No caller tells that apart from "outside" for points below the world box (G-600).
- I-022-71 Three publishes after the gate are enough for the consume pair to hold only post-slide frames (G-603).
- I-022-72 SpeedTree cluster per-tree data (+0x210) is cluster-local, so the matrix write in pass V moves it (G-604).
- I-022-73 A lot anchor chunk of 0xFFFF means "none" (G-608).
- V-022-107 Every live Swarm effect is reached from `[0x11D2E50]` through the world hash mgr+0x364 and each world's live and pending index vectors (+0x50, +0x40) into the slot array +0x30.
- V-022-108 Effect +0x178 / +0x1B0 / +0x1E8 are recompute copies of +0x60 / +0x98 / +0xD0 (`0x92E0C0`).
- V-022-109 Every route is in the RouteManager list R+0x38 (`[0x11D40C4]`); register and unregister hold R+8.
- V-022-110 Route +0x80 is the event source point and +0x90 its direction, passed to `World.OnRoutingEvent`.
- V-022-111 `0x80EC30` transforms cached footprint points in place with its matrix argument and never re-reads the object.
- V-022-112 Every polygon footprint constructor runs `0x80EED0`; both destructors free the cache through `0x80F2F0` and end in `0x807AA0`.
- I-022-74 No footprint lot count goes 1 -> 0 except at `0x6669A7`, so a count-0 cache is world space (G-613).
- I-022-75 The sim never reads effect positions, so rounding an inexact effect value is harmless.

#### 8.8.18 Window restore at load, design A (branch `feature/rebase-window-restore-1127`, 2026-11-27)

Built behind `[Rebase] WindowRestore=0` (default off), RB_VERSION 10, `native/atlas/rebase-wr.inl` and
`rebase-wr-check.inl`. Offline self-check 537 checks, 0 failed (495 before, so 42 new); no game run. G-606.

**What it does.** A save made after a one-way slide holds the window frame (objects, lots, routing, script
positions). The holders that come from the world file load at the origin frame. At load, the world-file subset gets the
same one-way slide by the saved shift S, then R-9 builds the entered strip. It is the same code as a live slide:
`Slice()` runs with a RunState that lists only those holders. `r.load = 1` skips effects, fog and the camera hooks
around L. Then R-7 / R-8 / R-9 run as in Session, Verify checks against the snapshot, and any FAIL rolls back. The item
builders are shared, not forked: `EnumCells`, `EnumRoads`, `PondItems` (now factored out of `EnumPonds`), `TtGate`,
`R9Gate` / `R9Step`. The only change to the live paths is `TtShape`: G is missing at load (EA builds it after the load
at `0xC6D33A`, from the moved inputs), so `TtShape` lets that pass while `g_wrLoading` is set. A live slide still
refuses `r8-needs-gridkeys`. Self-checks "wr live" confirm both, and that a live run still calls the camera hooks.

**Hook sites** [verified, capstone on the Steam 1.67 copy; byte checks of all 17 sites at Boot (the three pond create sites added with the re-entry builder), all three patches or
none, only before the first world load]:
- H1 `0xC6D16E` `68 D0 22 C6 00`: the push of world init `0xC622D0` (thiscall, `ret 8`, main thread). The thunk runs
  EA's world init, then the restore. Nothing from the save is in the lists yet.
- H1b `0xC6AFCD` `E8 6E 83 EF FF`: PostLoadInit's call of the pond load `0xB63340` (ecx = edi = the new pond, 3 args,
  `ret 0xC`). Once the restore is done, a pond is shifted before EA stores it in WM+0x100. A pond whose key point
  leaves the box goes through EA's own AddRef / Release (vtable `0x106DDF0` +0 / +4; refcount 0 after the ctor, so
  0 -> 1 -> 0 runs the deleting dtor vt +8). The thunk then returns false with edi = 0: on false EA skips the store and
  frees edi through `0x4E51B0`, which returns on null.
- H2 `0xC6D3E4` `E8 C7 1E B2 FF`: the call of world event 0x0A (`0x78F2B0`, cdecl), before the save-loaded event. It
  runs the vacated-range scan: every cell at its slot with R-7 source = slot - S, ponds and road keys in the box, held
  roads out of the lists. A failed scan marks the session damaged.
- Game key at H1: EA's `GetCurrentGameGuid_Impl` `0x742B10` (cdecl, u64 from `[0xAAB380()+0x58]`; until 12-04 the code called `0x742D00`, which is `GetCurrentSaveGameInfo_Impl` and returns a script object, so H1 never found a map [verified, static]) [inferred that it already holds the loading
  save's guid at world init; `WrKeyCheck` compares it with the script half's key after the load and marks the session
  damaged when they differ].

**Sidecar map** `<game guid>.window.atlas`, beside the `.rebase.jsonl` line in `ts3native\atlas\`, never in the
`.sims3`. It is one JSON line `{"atlasWindow":1,"key","shift","epoch","grid","slots","held","hash"}`. `slots` holds the
region of every slot in slot order (from the live R-7 sources at save). `held` lists the held roads and ponds
(`kind:x:z`, origin frame). `hash` is FNV-1a over the line before the hash field. The map is written by `WrMapSave`
after the `.rebase.jsonl` line, in the same SaveBracket Post (order 30), only with WindowRestore=1, via a temp file
and a replace. It is read at H1. A missing map, or shift (0, 0), is a plain load (logged). A bad version, hash or
field is `wr-sidecar-bad`.

**Refusals** happen before any write: `window restore: RESULT REFUSED <code>`, then a plain load, and WindowCheck then
marks a slid save damaged, as before this build. The codes:
- `wr-sidecar-bad`, `wr-shift-not-cells`: R-8 moves whole 256 m cells only.
- `wr-old-save-routing`: routing world +0x981 is set, so R came from the world file.
  - What +0x981 is [verified, capstone on the Steam 1.67 copy, 2026-12-04]: 1 = R equals the world file's (routing world ctor `0x82FBE9`; teardown `0x82D140` on message `0x38E3C6C`, sent by WorldManager_Shutdown `0xC6B80D` / `0xC6B82C`). 0 = R was changed (EA's rebuild `0x8349C0` clears it at `0x834AA7`) or came from the save. EA's save `0xAAC110` writes a "routing present" byte = (+0x981 == 0) at `0xAAC24C` and R only then; the load `0xAACF60` reads it and, when set, clears the flag at `0xAAD1F0` and reads R (`0x829410` at `0xAAD1F6`) before LoadWorld (`0xAAD266`); world init re-reads R from the world file only when the flag is set (`0xC626E8`).
  - So the flag was 1 on every save of a world whose R was never rebuilt, slid or not: a one-way slide rotated R in memory but left +0x981 = 1, so EA's save dropped the window-frame R and the reload got the origin-frame R. Fix (2026-12-04): a committed one-way slide clears +0x981 (`RouteMarkChanged`, as EA's rebuild does), so a slid save carries R. The refusal stays: with the flag set at H1, R is in the origin frame and the restore does not rotate R. A `restoreplant` save (no real slide) still refuses, by design.
  - Open [inferred]: LoadWorld `0xC6CF80` calls WorldManager_Shutdown at `0xC6CF92` when WM+0x41 is set, which would reset the flag after the save's R was read. The quit paths run Shutdown first (s3 I-60-13), so the flag should still be 0 at H1; a live reload confirms it.
- s3 ts3native coexistence (2026-12-04): the site checks accept two known ts3native patches, and only from `ts3native.asi`: SwarmGuard's call retarget at `0x91BC0A` (UH-6 row; its stub calls `0x92E0C0` except for a corrupt effect) and RouteSnap's entry detour on World_FireEvent `0x78F2B0` (WindowRestore row; H2 calls the entry, so the event runs through RouteSnap). Atlas writes neither site, so the install order does not matter (`Ts3nPatched`, rebase.cpp).
- `wr-needs-switches`, `wr-world-differs`, `wr-world-origin`, `wr-slot-map-differs`.
- `wr-not-main`, `wr-busy`, `wr-cells`, `wr-roads-shape`.
- `wr-bridges`: bridges derive from objects that load after H1.
- `wr-road-out-of-box`: with InferredSlots=0.
- `wr-road-outside-box`.
- `wr-r8 (<R-8 reason>)`, `wr-binade`, `wr-physics-root`.
- `wr-strip` (with R-9's reason logged), `wr-world-lot-tree`, `wr-memory`.

If something fails after a write, the result is `RESULT FAIL`, the rollback runs, and a rollback that leaves anything
behind sets damaged. Counters (loads, restored, plain, refused, failed, ponds shifted / dropped, roads held / back,
scans / bad) are logged at the end of each load and at world quit.

**Rule (Rodney confirmed 2026-11-27, G-622 closed):** roads and ponds whose world-file key point falls outside the box after the
shift are content of a leaving strip:
- not instantiated: the pond is destroyed EA's way; the road element is taken out of its RN list and put back at world
  quit, so EA's teardown frees it;
- recorded in the sidecar map and in `g_wr.held`;
- rebuilt only through R-9 when their region enters the window again.

**R-9 re-entry of held content (built, offline only).** `R9Gate` plans every held entry whose world-file key point
lies in the source rect of an entered cell (`WrReenterPlan`): roads need their element (still allocated, only out of
the RN list since H1), an exact step and room in their RN list; ponds need the three EA create sites to match and room
in WM+0x100. A failed plan refuses before any write (`r9-held-road-lost`, `r9-held-binade`, `r9-held-road-list`,
`r9-held-road-room`, `r9-held-pond-sites`, `r9-held-pond-lost`, `r9-held-pond-room`, `r9-held-too-many`). In the strip
step, after the cells are built and checked, `WrReenter` puts each road element back into its list and shifts it by
the terrain shift after the step with the slide's own `Apply` (EA's recompute through `g_elemFix`), and makes each pond
EA's way: PostLoadInit's own create path (heap alloc `0x4E3F90` with size 0x550 and tag `0x1079974`, ctor `0xB605E0`
on WM, load `0xB63340` with the pond's world-file index, WM+0x80 and WM+0x43 == 0, AddRef, the WM+0x100 store), then
`PondItems` + `Apply`. The held pond records carry that index (sidecar `p:x:z:idx`). A failed step undoes the re-entry
before R9Undo (`WrReenterUndo`: roads out of their list again at their world-file place, rebuilt ponds released, all
held again). Pond re-entry was refused at first (`r9-held-pond-water-grid`); since 2026-11-27 the pond's surface and
the routing water grid are redone EA's way (G-625, G-626, below). 8 offline checks "r9 re-entry"; one mutation caught.

Road detach rests on the inferred road element layout, so with InferredSlots=0 such a road refuses the restore. A live
slide cannot write such a save today, because a live one-way slide refuses when the dropped column is occupied (below),
so the rule is defensive for now.

**G-621 fixed (same branch, offline only):** a live one-way slide with R-8 / R-9 was unreachable: `Precheck` counted
the H_CELL items and cell shapes in the leaving column as `dropped`, and terrain cells always occupy it, so such a slide
refused -9 `dropped-column-occupied`, and shapes pushed out of the physics root would refuse -5. Now, when `R9Gate`
returns ready, those cells belong to R-9 (its teardown `0x6E84C0` / `0x686F50` / `0xC85F10`, then the build):
`R9SplitShapes` moves the leaving cells' shapes to the end of pass P, out of the slice and the snapshot (`nPFull` brings
them back for `R9Remap` / `R9Check` at the strip step), the snapshot is taken again, and the precheck and the physics
root count run again with `g_preR9Own` (cells not counted as dropped). Every other item in the leaving column (objects,
their shapes, lots, roads, ponds, G keys) still refuses as before. With R-9 off or refused nothing changes (6 checks
"G-621", one source mutation caught). A live one-way slide still refuses -10 `one-way-unmapped`: effects (UH-6 leaves
`UhLeft(3)` listed) and window restore (entry 5) stay hard stops, and InferredSlots=0 lists the G footprint entry.
The effects part is fixed (G-624, below).

**World-lot tree (UH-1):** at H1 no save content is pinned, so the tree's vanilla origin covers the box and answers as
a moved one would. A tree with a root at H1 refuses `wr-world-lot-tree` [inferred that none has one].

**Household Sims:** nothing from the save is touched. Sims, lots, objects and routing load after H1 in the window
frame. Only world-file terrain, roads, ponds and their shapes move, by the exact step a live slide uses.

**Test command** `rebase restoreplant dx dz` (WindowRestore=1 and StripProve=1, test only): the next save writes
shift (dx, dz) to both sidecars, so its reload runs the restore. With StripProve=1, H2 logs the whole-window hash as
`R-9 hash strip`, the window half of the live comparison. The reference half is `rebase striphash` on the world built
at the shifted origin, and `tools/strip-compare.ts` compares the two. s3 queue `atlas-window-restore-1127` (dry-run
only).

The entry stays on the unmapped list (entry 5) until that comparison passes in the game.

**StripProve bypass (Rodney 2026-11-27, test only, offline checks only).** With `StripProve=1` the unmapped entries a
generated test world cannot clear yet are let through, each logged as `atlas:rebase PROVE bypass <entry>`: `effects`
(entry 3 without `Effects=1`), `window-restore` (entry 5) and `g-footprint` (InferredSlots=0). Every other entry
stays. `ProveGuard` refuses the bypass (logged `PROVE bypass refused: <why>`) unless:
- the strip set (`StripPack`) is an Atlas generated set (name starting `Atlas`; sets are made only by
  `tools/world-regions.ts split` from our generated worlds) whose main world file is installed;
- `[Kit] Release` is not 1. Release and player-kit inis set `[Kit] Release=1` (new key, 0 in `atlas.ini`).

The entries stay in `kUnmapped`; they leave it only after the live comparison passes. 8 offline checks, one mutation of
the release guard caught.

**G-624 fixed: the effects entry with `Effects=1`.** `Unmapped()` added the leftover text of a UH-covered entry
(`UhLeft`) to the list and counted it, and `UhLeft(3)` always has text (the restarted types). So entry 3 stayed listed
with `Effects=1`, against §8.8.17 ("Entry 3 is left out with `Effects=1`"). The leftover is now a logged note
(`unmapped note (entry covered, not counted)`), not a list entry. The same holds for entries 1, 2 and 4 (§8.8.17).

**Review fixes (2026-11-27, offline checks only):**
- F1. The map is version 2. It carries the save's place key (`ParkCore.PlaceKey`, game guid and save id), its clock
  ticks and a witness read from the save's own world state (`Rebase.Witness`: id and whole-metre position of the
  lowest-id lot). Since the atlas-main18 merge (0.3.18, `RB_VERSION` 12) they come from the one identity path of the
  review fixes (G-630): the place key, ticks and witness `WindowSave` carries (the map is written at op 1, the Post
  commit of the pending `.rebase.jsonl.new` line) and `WindowCheck` carries (the map check runs inside it).
  The branch's own icall `WindowIdentity` is gone. A crash between EA's save and Post adopts the pending line
  but leaves the older map: its identity differs, so the load is marked damaged (safe). At the load check, both sidecars' shifts must agree and the map H1 used must name the loaded save;
  otherwise the session is marked damaged (`wr-witness-differs`, `wr-witness-missing`) and saves are refused. The
  file stays `<game guid>.window.atlas`, because H1 knows only the guid; either key form (16 or 25 characters) names
  it. A `restoreplant` is cleared after its first good save.
- F2. `FreeRun` ends the run's re-entry record (`WrRunEnd`). `WrReenterUndo` acts only in the run whose strip step
  re-entered.
- F8. `WrBoot` needs `InferredSlots=1` (held roads and stickers). A kept pond marked the session damaged while its
  surface buffer was not moved; since G-625 closed only a pond whose rebuild fails does.
- F14. The held list (roads and ponds together, 256) is bounded on every path:
  - H1b keeps a leaving pond and marks damaged when the list is full;
  - the restore takes a road out of its list only when it can be held;
  - `WrReenter` compacts the list on failure too;
  - an undo with no room leaves the entry in EA's list (damaged, not leaked).
- F15. The map stores the strip set and a world-file id (FNV of the set, the main world file's size and write time).
  A different one refuses at H1 (`wr-world-file-differs`, plain load). H2 compares the held list with the map's
  (order-free signature); a mismatch is damaged.
- F21. `WrBoot` refuses with `[Terrain] PaintPager=1` (logged once at boot), because R-8 would refuse every load with
  `r8-paint-paged`.
- F22 (G-620). New `R-9 hash` lines `roads` and `ponds` on the strip, ref and H2 sides: items whose key point lies in
  the hashed cells, positions minus the offset, order-free (a re-entered road at the end of its list hashes as one
  loaded in file order). `tools/strip-compare.ts` compares them; they may be empty. The gap-sweep branch had nothing
  on this.
- F24. Both hash logs run under SEH (`R9HashSafe`). The dead `WrHeldEnters` is removed.

**Held roads at EA's teardown (task 5).**
- An entry hook at the RN teardown `0xB7E960` (thiscall, RN in ecx; its first call is the clear-all `0xB7DC30`) puts
  held roads back into their lists first, so EA frees them. It then clears `g_wr.rn`, so the script-side `WrQuit`
  never writes into a freed network.
- The LoadWorld entry hook puts held roads back too. It runs before the world unload `0xC6B780` that LoadWorld calls
  at `0xC6CF92`.
- The only callers of `0xB7DC30` are `0xB7E965` and the loader `0xB80E55`. The loader runs inside world init
  `0xC622D0`, before H1. Every caller of `0xB7E960` is a teardown path: `0xC6B500` from the world unload `0xC6B780`
  and from `0xC6CC2A`, and `0xB7F700` [verified, call scan].
- The world-file road save `0xB88650` has one caller, `0xC6B1C8`, in the save-world `0xC6B090`. That is reached only
  from `LoadSaveManager.SaveWorld` (CAW edit-in-game), never from a `.sims3` save [verified: call scan, with docs/026
  §2]. So a held road is never missing from a saved world file in normal play.

**G-619 closed (static read 2026-11-27).** Offsets below are inside the pond lookup block G = pond+0x480.
- G+0x8C..+0x9C and G+0xB8 are written once, by grid init `0xB62900` from the load. They hold the WM pointer, the
  water height, constants (0.5, 2, -1) and a WM float. None is an x / z position [verified stores; meanings inferred].
- The pond registers inside its load: `0xB6353F` calls `Pond_Activate` `0xB63240`, which clamps the int rect to the
  terrain and adds the scene node (`0x6E84B0`). `Pond_Activate` is not re-entrant: a second call dereferences a
  cleared +0x214 [verified].
- Nothing later walks WM+0x100. The routing water grid is built on message 0x38E3C1E (`0xC6B076`), from the live rect
  and nodes, which a restored pond already has shifted.
- New gap G-625: the surface vertex buffer G+0x3C (D3D9 managed) keeps the file's vertices, so a moved pond's surface
  is drawn at the world-file place [inferred: world coordinates]. Hence the F8 rule.
- New gap G-626: a pond re-entered in a live slide is not in the water grid (`0xC61FE0` would redo it), so pond
  re-entry is refused.

Self-check: 587 checks, 0 failed. Mutations of F1, F15, F8, F2 and the teardown hook were each caught.

Claims:
- V-022-113 H1 `0xC6D16E` pushes world init `0xC622D0` (thiscall, two stack args, `ret 8` at `0xC6277A`), which `0xC64950` posts to the main thread.
- V-022-114 H1b `0xC6AFCD` calls the pond load `0xB63340` on edi (`mov ecx, edi` before it); on false the jump at `0xC6AFD4` skips the WM+0x100 store and `0xC6B032` frees edi through `0x4E5920` / `0x4E51B0`, which returns on null.
- V-022-115 The pond vtable `0x106DDF0` holds AddRef `0x5044C0` and Release `0x692720` (refcount +4, at 0 the deleting dtor vt +8 `0xB606D0`); the ctor `0xB605E0` leaves the count at 0.
- V-022-116 H2 `0xC6D3E4` calls `0x78F2B0` (cdecl, 4 args) with event 0x0A, after the G build `0xC6D33A`.
- I-022-76 `GetCurrentGameGuid_Impl` `0x742B10` returns the loading save's guid at H1 (G-616).
- I-022-77 The routing world-lot tree has no root at H1 (G-617).
- I-022-78 A road element taken out of its RN list at H1 and put back at world quit is read by nothing in between that needs it (connections, bridges, lot roads) (G-618).
- V-022-117 Road element connections are live pointers: spline ends `+0x174 + 8i` (i < 2, `{elem, port}`, `0xB71820`), intersection ports `+0x90 + 8i` (i < 4, ctor `0xB73D70`), bridge `+0x38` (from the file id `+0x28`, `0xB72EA0`); stickers have none (`0xB9C560`). File links are 16-bit ids into a load-time table (`0xB80E40`, `0xB71C40`), renumbered from the active lists at each world-file save (`0xB88650`, `elem+8`).
- V-022-118 The 12 RN lists are active / hidden pairs (StreetList +0x30 / +0x40, Footpath +0x54 / +0x64, intersections +0x78 / +0x88 and +0x9C / +0xAC, stickers +0xD0 / +0xE0, bridges +0xF0 / +0x100; tags in the RN ctor `0xB7BD60`); vtable slot 4 SetHidden (thiscall, 1 arg, `ret 4`, e.g. `0xB72450`) moves an element between them and marks its tiles (`0xB77C50`); queries (`0xB87D30`, `0xB7E020`, `0xB85A20`, `0xB793F0`, planner `0x63A859` / `0x63A88C`) walk the active lists only.
- V-022-119 `0xB7DC30` (RN clear-all) is called only from `0xB7E965` (the RN teardown `0xB7E960`) and `0xB80E55` (the RN loader, inside world init); `0xB7E960`'s callers are `0xC6B683` (in `0xC6B500`, from the world unload `0xC6B780` and `0xC6CC2A`) and `0xB7F70C`.
- V-022-120 `0xB88650` has one caller, `0xC6B1C8` in the save-world `0xC6B090`.
- V-022-121 Pond lookup fields G+0x8C..+0x9C / +0xB8 (G = pond+0x480) are written only by `0xB62900` from the load and hold no x / z; the pond's scene registration is inside its load (`0xB63240`, not re-entrant).
- I-022-80 The pond surface vertex buffer G+0x3C holds world coordinates (G-625).
- I-022-81 Only our generated worlds have a strip set whose name starts with `Atlas` (the StripProve guard).
- V-022-122 The pond surface vertex buffer G+0x3C holds world positions: declaration `0x106DAAC` (SHORT4 at 0, UBYTE4
  at 8, stride 12); the writer `0xB60970` stores x and z in quarter metres (whole metres x 4), depth in mm, then the
  constant 4 and a packed normal (`0xC6AB90`). Supersedes I-022-80.
- V-022-123 `0xB61E50` (thiscall G = pond+0x480; seed, from-seed, upload, two more; `ret 0x14`) is EA's surface rebuild:
  G+0x80 = G+0x7C, `0xB614F0` from the seed, the vertex count at G+0, `0xB5E810` (releases the old buffer when G+0xB5 is
  set), free `0x4E3F70`. The load's own copy is `0xB63189..0xB631E2` in `0xB62E30`; other callers `0xB62DF0` (world-file
  save) and `0xC0E5F8` / `0xC0E71E` / `0xC0F001` (pond edit tools).
- V-022-124 The build/buy exit `0x835240` ends with `if (rw+0x983) { 0x82A030(rw); rw+0x983 = 0; }` (`0x8352E4..0x8352F6`,
  thiscall routing world, no args, no lock taken).
- I-022-82 Running `0xB61E50` and `0x82A030` on the main thread in the R-9 step (sim thread parked at the gate, route
  workers drained, routing lock held for the grid build) is as safe as EA's own sim-thread and load-thread calls
  (G-625, G-626).
- V-022-125 `0xB60970` writes pond surface x / z as floor(v + 0.5) * 4 into 16-bit stores with no clamp, and is the
  only writer of them; the pond draw `0xB5F300` / `0xB5D610` binds no world matrix (G-656).
- I-022-84 Pond surface vertices lie on the pond's nodes and rects, so `WrPondFits` on those positions covers every
  vertex (G-656).
- I-022-85 Pond record offsets in type 0x707CA200: version +0, water height +2, rect +6..+0x15, seed +0x16 / +0x1A
  (version >= 5) (G-656).
- I-022-83 A rebuilt surface (terrain heights and normals at the new place) draws the same as the world-file pond moved
  (G-625).
- I-022-79 No EA code needs a road element to be in a list between H1 and world quit other than the world-file save `0xB88650` (reached through `0xC6CC40` / `0xC6B090`; whether an ordinary game save reaches it is open) and the RN clear `0xB7DC30` (G-618).
**G-625 and G-626 closed (offline, 2026-11-27, branch `feature/rebase-pond-surface-1127`).**
- G-625: the surface buffer holds world positions (V-022-122), so a moved pond needs a new one. `WrPondSurface` calls
  EA's own rebuild `0xB61E50` (V-022-123) after the shift, then MarkDirty `0x6FAC70`. It runs at H1b for a kept pond (load
  thread, where EA builds it) and in R-9 re-entry (main thread step, I-022-82). A kept pond no longer marks damaged;
  a rebuild that yields no vertices or faults does. In re-entry such a pond is released and the step fails (rollback).
  The new vertices use terrain height and normals at the new place (I-022-83).
- G-626: `r9-held-pond-water-grid` is gone. Each re-entered pond's int rect is posted to `0xC61FE0` (sea tiles, EA's
  routing flag), and after the loop the routing water grid is rebuilt once the way the build/buy exit does it
  (V-022-124), under the routing lock. A failed build fails the step. The rollback posts the rect again and rebuilds
  without the pond (damaged if that fails). The build costs about 0.5-1 s on a 2,048 m world (docs/100), inside the
  slide's black layer; the log line `R-9 re-entry: routing water grid rebuilt in N ms` measures it.
- Counters: `window restore counters ...: pond surfaces rebuilt, failed, water grid posts, builds, failed`.
- New sites in `kWrSite` (checked, not patched): `0xB61E50`, `0x6FAC70`, `0xC61FE0`, `0x82A030`, `0x8352E4`.
- G-656 (pond x / z range): the writer `0xB60970` stores floor(v + 0.5) * 4 through `mov word` (`0xB60A5E` /
  `0xB60A68`) with no clamp; only depth is clamped (+-32700) [verified]. So a vertex outside [-8192.5, 8191.5) m wraps.
  It is the only writer (from the flood fill `0xB614F0` and the per-node rebuild `0xB61110`); the load `0xB62650`
  uploads the file's shorts unchanged; the only CPU reader is the World Builder save `0xB5E500` (a copy); water and
  routing queries use nodes and rects [verified]. No world matrix or per-pond offset is bound at draw (`0xB5D610`
  binds 14 pond parameters, never `ObjectToWorldSpaceMatrix`), so the shorts are absolute world positions [verified].
  Sea tiles (WM+0x60) use the same class and writer [inferred-strong].
- Rebase keeps ponds window-local: the restore shifts world-file ponds into the window frame (H1b), re-entry puts
  them at their world-file place plus the terrain shift, and a live one-way slide with ponds stays refused
  (Unmapped). The new gate `WrPondFits` checks every shifted pond position (seed, lookup rect, int rect, nodes)
  against [-8192.5, 8191.5) before any write: at H1b a pond that would leave it is held, not shifted, and marks
  damaged (`wr-pond-range`); in re-entry it is refused before any write (`r9-held-pond-range`, step fails, rollback).
  Counter `out of range`. (The coordinator's -8192..+8191.75 is the stored short range; the gate uses the writer's
  rounding, so 8191.5 m and up already rounds to 8192 m = 32768.)
- Whole-loaded worlds: edge ponds are allowed (Rodney 2026-11-27). `tools/world-empty.ts` (build and check) prints one
  `pond outside short range` warning per pond record (type 0x707CA200) whose rect or seed passes 8191.5 m, and does
  not refuse it. Record layout (u16 version, f32 water height, s32 rect, from version 5 f32 seed) is read from the
  loader `0xB63340` [inferred offsets, not checked on a real file]. No widening fix (coordinator).
- Household Sims: nothing of a Sim changes; the grid rebuild gives every Sim the same water EA's next build/buy exit
  would.

Self-check: 594 checks, 0 failed. Six mutations were each caught: no H1b rebuild, rebuild before the shift, no rect
post, no grid rebuild, no rollback rebuild, a failed build counted as built. With the G-656 gate: 599 checks, 0 failed;
four more mutations caught (no H1b gate, no re-entry gate, upper bound 8192.5, lower bound -8193.5); the
world-empty warning threshold mutation (8192) was caught by its self-check.

#### 8.8.19 Gap sweep: R-9 readers, restart messages, held routes and paths, loose caches (branch `feature/rebase-gap-sweep-1127`, 2026-11-27)

Static work on the Steam 1.67 copy (capstone over the Ghidra function bounds); EA 1.69 not read. No game run.

Code: `native/atlas/rebase-gaps.inl` and `rebase-gaps-check.inl`, with one-line hooks in `rebase-uh.inl` (UH-6 walk, UH-7 gate and write, UH-8 gate and write, boot, counters), `rebase-strip.inl` (R-9 gate) and `rebase-strip-step.inl` (R-9 check). Seven `[Rebase]` switches, all 0 by default. Each part has its own EA byte checks (25 sites in all) and turns itself off on a mismatch.

The window restore gaps of the brief are not touched here: hashes (G-620) and pond registration (G-619, G-626) are done or owned on `feature/rebase-window-restore-1127`, and bridges (G-623) need that branch's `rebase-wr.inl`.

**G-627, R-9 leftover readers.**
- Readers of a terrain descriptor (lookup `0xC2A470`): terrain code, plus `0xB5FCF0` (from `0xC60F50`) and `0xC6C810` (from routing `0x658A00`). Both raycast `[desc+0x38]` vt+0x10 within the call and keep nothing. The kd setter `0xC2A0F0` has one caller (`0xC80300`); `0xC29EB0` is used by road and terrain code only. The cell lookups `0xC80150`, `0xC801B0` and `0xC7EC50` have call-scoped users only (`0x6B9E40`, roads).
- Raycast hit records copy the shape's +0x40 / +0x44 into hit +0x30 / +0x34 and the shape pointer into +0x38 (`0x686CC0`, `0x686FD0`). Most hit records are stack buffers. Four callers pass a register buffer (`0x86CF40`, `0x97F440`, `0x97F910`, `0xCCF390`) and use the shape within the call; their outer callers were not read.
- The physics world `[0x11CF490]` reaches a cell shape in three ways: the realm ([pw+8]: vector +8 / +0xC, the shape's index +0x38), the group list (+0x3C / +0x50) and the broadphase (`0x6818F0` / `0x6819D0`). EA's realm remove `0x682080` undoes all three.
- EA's physics add `0x686ED0` and remove `0x686F50` apply at once only on the sim thread (`[0x11D8A8C]`, getter `0x7D99F0`) or when the world has no queue ([pw+0xC] = 0). Elsewhere they post `0x5B57E39` / `0x5B57E61`, built by `0x686E50`, which AddRefs the shape.
- The R-9 step runs on the main thread, so its add and remove are queued. Until the queue drains, the realm keeps the old shape (alive through the message's reference) and lacks the new one. Where the queue drains was not found.
- Built, `StripReaders=1` (with `StripBuild=1`): the R-9 gate refuses `r9-clone-userdata` when a leaving cell's shape (cell +0x70) or its descriptor shape (+0x38) holds a non-zero user-data pair. The step check wants each new cell shape's pair equal to its descriptor shape's.
- Built, `StripPhysDirect=1`: R-9's shape add and remove call the realm's `0x6823E0` / `0x682080` on [pw+8] at once (the body of EA's sim-thread path) while the sim is parked.
  - The gate refuses `r9-phys-world` (no realm) and `r9-phys-unlisted` (a leaving shape the realm does not list, so a queued add is still pending).
  - The step check wants each new shape at its index in the realm, and the realm count moved by exactly the adds and removes made.

**G-610, the restart's messages.**
- UH-6 restarts four component types with Stop(1) (slot 3) and Start (slot 2): MetaParticles (vt `0x103E150`), FastParticles (`0x103D2F8`), Distribute (`0x103CD10`) and Decal (`0x103C3D8`).
- Over their callee closures (depth 6), only Distribute's Stop reaches the global message server (`[0x11B1378]`, getter `0x44C470`, vt+0x18 = Send, synchronous; §8.8.20). `0x8D12B0` calls `0x8CEA90`, which posts the definition's id ([+0x18] +0x124, when non-zero) with the effect's object id.
- MetaParticles' Stop(1) hard-stops its particles' child effects (+0x94, made by `0x91AC60`). Their Distribute components reach the same post.
- The effect-level start / finish message (id = effect definition +8, set by `0x92D030` / `0x92D060`) is posted by `0x92D9B0` (state 1) and `0x92D0A0` (state 0). A restart never reaches it: the hard stop `0x92CED0` clears bits 9 / 10, so `0x92D0A0` posts nothing.
- Built, `FxRestartQuiet=1` (with `Effects=1`): during UH-6's one-way walk, on the main thread only, the call at `0x8CEABC` (`E8 AF D9 B7 FF`) becomes `33 C0 90 90 90`. EA's own test / je then skips the post, as if there were no server. The call is restored right after the walk.
- Making `0x44C470` return NULL for every caller is not safe: `0x8B3C20` and `0x916B70` use its result without a test.

**G-612, held routes, held paths, path types.**
- Unregister `0x74E410` is called only from `0x74E490` (script DestroyRoute by handle, icalls `0x750400` / `0x7511D0`). Its argument is route+4. It releases the list's and the handle's references, so the route lives on while other holders keep one, until its dtor `0x75D640` (deleting dtor `0x760350`).
- Paths: vt `0x10214D8`, ctor `0x8204B0`, copy ctor `0x81FA20`, dtor `0x81FF60` (deleting `0x820630`). No class derives from the path.
- The planner copies its 0x40-byte segment record into the path at `0x81C194..0x81C1B2`: +0x10 type to +0xB0, +0x18 / +0x1C ids to +0xB8 / +0xBC, +0x20 point to +0xC0.
  - `0x443F45CE` (`0x81B168`) takes the portal record's world point and ids.
  - `0xE99B65D5` (`0x81AC07`) re-tags a record made by `0x81A0E0` with ids 0 and point 0.
- Built, `HeldRoutes=1` (with `RoutePaths=1`):
  - Entry hooks on `0x74E410` (insert arg - 4 when its vtable is the route's) and `0x75D640` (erase) keep a registry. They are installed only before the first world load.
  - The UH-7 gate plans every held route like a registered one (`UhRoute1`, the old loop body).
  - A held route destroyed or added between the gate and the write aborts with `uh7-routes-changed`. An incomplete registry refuses a one-way slide (`uh7-held-registry`).
- Built, `HeldPaths=1`: entry hooks on the path ctor, copy ctor and dtor keep a registry. A one-way slide refuses `uh7-held-path` when a path that no route reaches has a point in the window (nodes, +0xC0, the +0x110 / +0x130 pair, interest points, the sub-path chain). Held paths are refused, not moved, because their holders are not known.
- Built, `PathTypes=1`: `0x443F45CE`'s +0xC0 point moves like a portal's, instead of refusing `uh7-path-type`.

**G-613, loose footprint caches.**
- In all nine polygon vtables:
  - vt+0x68 is `0x80E0E0` (count up; transforms on 0 -> 1);
  - vt+0x6C is `0x80E130` (count down; on 1 -> 0 it calls vt+0xF0 `0x80EC30` with the caller's matrix).
- A pattern scan finds 87 vt+0x6C call sites. 17 lie in the routing and footprint code (0x600000..0x860000), and of those only `0x6669B0` has a footprint receiver. The other 70 were not read.
- The polygon setters `0x80F6A0` / `0x80F710` replace a level's polygons, and their vector copy can move the buffers UH-8 planned to write.
  - With flag 1 (routing callers `0x639DE0`, `0x63A1C0`, `0x63CB90`) they also set the count 0 -> 1.
  - With flag 0 (`0x831710`, `0x831BA0`, `0x8321F0`) they keep the count at 0 and write the polygons in the caller's frame, which was not read.
- Built, `LooseCheck=1` (with `LooseFootprints=1`): the UH-8 gate records a signature over every planned footprint (vtable, count bits, cache, levels, valid bytes, every vector begin / end). The write recomputes it first and aborts with `uh8-cache-moved` before any value is written.

**Self-check.** `rundll32 atlas.asi,AtlasRebaseSelfCheck` gives PASS with 546 checks: the 495 on main plus 51 gap sweep checks on fakes. The new checks cover:
- boot turning each part off on a site mismatch;
- the R-9 gate refusals, the direct realm ops and the step check;
- the quiet patch, its restore, and the thread and byte refusals, also through UH-6;
- the pointer set;
- a held route planned, written, rolled back, and aborted when destroyed;
- a held path refused, and passed when outside the window or when a route reaches it;
- `0x443F45CE` planned, moved and rolled back; `0xE99B65D5` with no point;
- GsHook on copies of both prologue shapes;
- the loose cache signature through UH-8.

**Counters.** One `Gap sweep counters at ...` line next to the UH counters when any switch is on.

Claims:

- V-022-130 No routing or footprint code keeps a terrain descriptor's kd-tree or shape pointer across calls (`0xC2A470` callers, `0xC2A0F0`, `0xC29EB0`). The cell lookups `0xC80150` / `0xC801B0` / `0xC7EC50` have call-scoped users only.
- V-022-131 Shape +0x40 / +0x44 is a user-data pair: SetUserData vt+0xC `0x682780`, zeroed by `0x682890`, copied by `0x682950`, copied into hit +0x30 / +0x34 (`0x686CC0`, `0x686FD0`), and compared with an object id at `0xCCF4D2`. No terrain builder sets it.
- V-022-132 EA's physics add / remove apply at once only on the sim thread or when there is no queue. Elsewhere they post `0x5B57E39` / `0x5B57E61` with an AddRef'd shape (`0x686E50`).
- V-022-133 EA's realm remove `0x682080` undoes a shape's realm index, group entry and broadphase entry.
- V-022-134 Of the restarted component types, only Distribute's Stop sends to the global message server (`0x8CEA90`).
- V-022-135 A hard stop clears the effect's started bits, so `0x92D0A0` posts no finish message after a restart.
- V-022-136 Route unregister `0x74E410` releases the list's and the handle's references; the route lives until `0x75D640`.
- V-022-137 Path objects are written only by `0x8204B0`, `0x81FA20` and `0x81FF60`; no class derives from the path.
- V-022-138 Path type `0x443F45CE`'s +0xC0 is the portal record's world point.
- V-022-139 Path type `0xE99B65D5`'s +0xC0 is zero.
- V-022-140 vt+0x6C is `0x80E130` in all nine polygon footprint vtables.
- I-022-90 The outer callers of the four register-buffer raycasts do not store the hit shape (G-627).
- I-022-91 The effects update (`0x8CEA90`) runs only on the main thread, and no listener of the Distribute stop message needs it during a restart (G-629).
- I-022-92 The 70 vt+0x6C call sites outside the routing and footprint code never take a footprint 1 -> 0, and the flag-0 polygon setters write world space (G-613, G-628).

#### 8.8.20 Gap sweep 2: physics queue, flag-0 polygon setters, stop message listeners, raycast holders (branch `feature/rebase-gap-sweep2-1127`, 2026-11-27)

Static work only (capstone on the Steam 1.67 copy, managed source for the script side); no build change, no game run. Thread model and message servers as in sims3-modernization docs/61 (two EAMessage servers: `0x11B1378` drained on the main thread, `0x11D4BC0` on the sim thread).

**G-627, where EA drains the physics queue, and whether `StripPhysDirect` is safe.**
- The physics world (vtable `0xFEFE5C`, built at `0x687310`, stored to `[0x11CF490]` at `0x687397`) gets its queue in its init `0x686AA0`: [pw+0xC] = `0x7692C0()` = `[0x11D4BC0]`, the script message server, which is drained on the sim thread. The posted payload carries the label `Physics/PostMessageToSim` (`0xFEFE6C` / `0xFEFE94`).
- The add, remove and update ops post with the physics world as the handler (`0x686F27`: `push esi`). Its handler is vtable slot 1, `0x686BB0`:
  - `0x5B575EF` calls `0x681E40` (broadphase update: `0x6819B0` = remove plus insert);
  - `0x5B57E39` calls the realm add `0x6823E0`;
  - `0x5B57E61` calls the realm remove `0x682080`, but only when shape +0x50 (its group) is non-zero.
- So every realm write runs on the sim thread: at once when the caller is the sim thread, else queued to it. The realm, its groups and its broadphase take no lock (`0x6823E0`, `0x682080`, `0x6819B0`, `0x686CC0`, `0x686FD0` have no lock call and no locked instruction).
- Readers of the realm: the raycasts `0x686CC0` / `0x686FD0` and the query `0x681E50`. Over their callers (8 levels up, 680 functions), the roots are:
  - 46 script icalls (Route_Plan family, World queries and picks, camera, CAS, build tools), all on the sim thread. The s3 route worker runs Route_Plan off the sim thread, but the gate parks it;
  - 109 virtual roots in the camera (0x96xxxx..0x97xxxx), build tool (0xCDxxxx..0xD4xxxx), routing (`0x63AFD0`, `0x63DBDC`) and object (0x86xxxx) code.
  - None is in the job, render or resource code (0x59xxxx..0x6Fxxxx except routing).
- Why the direct ops are safe while the sim thread is parked:
  - The R-9 step runs either on the main thread inside our slice, or on the sim thread in the fallback. In the fallback EA's own ops already take the direct path.
  - On the main thread: no sim-thread reader can run (the sim thread is parked in our icall), main-thread readers run before or after our slice, never during it, and the route and mono workers are drained by the gate (`Workers`).
  - The realm itself needs no lock: EA guards it with thread ownership only.
- Messages that can still be queued for a cell shape:
  - The update `0x5B575EF` is posted by `0x687130`. Its callers `0x6871B0` / `0x6871C0` / `0xA8CC50` work on object component shapes (`0x95EC10`, `0x94DBA0`) and lot shapes (lot +0xE0 vector at `0xA8CC50`, `0xA8E530`), never on terrain cell shapes. Terrain cell shapes are added and removed only by the cell builders `0xC83200`, `0xC84090`, `0xC85270` and `0xC7E6D0`, and by R-9.
  - A queued remove that runs after our direct remove is a no-op, because `0x682080` clears +0x50 (`0x682101`) and the handler tests it.
  - A queued add of a leaving shape is refused at the gate (`r9-phys-unlisted`).
- Verdict: `StripPhysDirect` is safe as built; draining the queue at the safe point is not needed. Draining the script message server from the main thread would also run every other sim-thread handler on the wrong thread.
- Still inferred: that no EA job-thread code reaches the realm readers through a virtual call the census did not follow (I-022-93).

**G-628, the flag-0 polygon setter callers.**
- `0x831BA0` is the icall `RouteManager_AddPrivateFootprint`. `0x8321F0` is reached from `RouteManager_AddDiscourageFootprint` / `RouteManager_RemoveDiscourageFootprint`, plus two virtual roots.
  - `0x831BA0` builds a new footprint (`0x80EED0` ctor) and passes the script's points to the setter unchanged: x and z are copied as they come at `0x831EB1` / `0x831EB5`. Only the second, object-local polygon goes through the inverse object matrix (`0x82A610`) [verified].
  - `0x8321F0` has the same shape (object matrix `0x958EE0`, inverse `0x82AAE0`, new footprint `0x80EED0`, setter `0x8327B1`), but its point loop also calls `0x829600`, and which of its polygons reaches the setter was not read [inferred: the unchanged one, as in `0x831BA0`].
  - Script passes world points: `DynamicSimFootprint`, `GameObject`, `LotManager` and `PlatformPortalComponent` build them from `PositionOnFloor`, `e.Pos` and the forward / side vectors.
  - So the private footprint caches are world space [verified], and the discourage ones too [inferred].
- `0x831710` builds lot footprints (polygons from `0x8369A0`; reached from BuildRoutingData, BulldozeLot, OnExitBuildBuy, the houseboat lot calls and SaveGame).
  - It takes the routing lock W+0x918 (`0x831748`), creates the footprint (`0x836340`), sets its polygons with flag 0 (`0x831A8D`) and hands it to the lot planner `0x6376D0` (`0x831AA3`), all within that one locked call.
  - Its count-0 state never outlives the call, so the UH-8 gate (sim parked, main in our slice) cannot see it half made [verified sequence].
  - The frame of `0x8369A0`'s polygons was not read. That frame matters only if `0x6376D0` does not insert the footprint (I-022-94).
- Count up `0x80E0E0` and count down `0x80E130` both transform through vt+0xF0 with the caller's matrix. The frame rule (count 0 = world) is kept by the callers, not by EA's footprint code.
- Verdict: G-628 closed for `0x831BA0` and `0x831710`. `LooseCheck` is not widened. Two cases stay open, both narrow: the polygon that `0x8321F0` passes, and a lot footprint that `0x6376D0` refuses to insert.

**G-629, listeners of the Distribute stop message.**
- `0x8CEA90` uses vt+0x18 of the main server, which is `EAMessageServer_Send 0x44D5A0`, not Post. It is a synchronous call on the main thread, with the definition's id (+0x124) and a stack payload: effect, object id, +0x17C / +0x180.
- Handler census on the main server: `[0x11B1378]` is read only by its getter `0x44C470` (and `0x44C480`). There are 57 AddHandler calls (vt+0x24) right after the getter: 44 with a constant id and 13 that loop over constant id tables (`0x105FBA8`, `0x1060E10`, `0x1063960`, `0x10680D4`, `0x1068FC8`, `0x1069C50`, `0x106B380`, `0x106EA3C`, `0x10709BC`, `0x1072470`, `0x1076F58`, `0x1077AB8`, `0x107A1E0`). That makes 160 distinct ids, none of them the wildcard -1.
- So the stop message reaches a handler only when an effect definition's +0x124 is one of those 160 engine ids. The effect data (Swarm resources) was not read, so whether any Distribute definition names one is open (I-022-91 narrowed).
- `FxRestartQuiet` stays as built. Handlers that cache the server pointer and register later were not followed.

**Raycast holders (I-022-90).**
- The four functions that take a caller's hit record (`0x86CF40`, `0x97F440`, `0x97F910`, `0xCCF390`) are each called from one or two outer functions (`0x86D250`, `0x97FE00` = under `World_CapturePhoto`, `0xCED9C0`, `0xD40630`). Every outer call passes a stack local as the hit record [verified at the call sites].
- Inside, the shape is only tested (flags +0x34, group +0x50, object id +0x30 / +0x34). A scan of the outer functions found no store of the hit's shape slot outside the stack.
- No such frame can be live across a slide: the sim thread is parked inside our icall, which these functions never call, and main-thread frames end before our slice runs. Closed.

Claims:

- V-022-141 The physics world's queue is the script message server `[0x11D4BC0]` (`0x686AA0`); its handler `0x686BB0` applies `0x5B575EF` / `0x5B57E39` / `0x5B57E61` on the sim thread, and the remove applies only when shape +0x50 is non-zero.
- V-022-142 The realm, its groups and broadphase take no lock; every EA realm write runs on the sim thread.
- V-022-143 The broadphase update `0x5B575EF` is posted only for object component and lot shapes; terrain cell shapes are added and removed only by `0xC83200`, `0xC84090`, `0xC85270`, `0xC7E6D0` and R-9.
- V-022-144 `RouteManager_AddPrivateFootprint` (`0x831BA0`) stores the script's points unchanged in a count-0 cache, and script passes world points.
- V-022-145 `0x831710` sets a lot footprint's polygons and hands it to the lot planner inside one call under the routing lock.
- V-022-146 The Distribute stop message is a synchronous Send on the main server, and the main server's AddHandler sites register 160 constant ids, no wildcard.
- V-022-147 The four raycast callers that take a hit record are passed stack locals by their only outer callers.
- I-022-93 No EA job-thread code reaches the physics realm readers (G-627).
- I-022-94 `0x8369A0` builds lot polygons in world space, or `0x666C50` always takes a lot footprint from `0x831710` (G-628; the `0x8321F0` half is closed by V-022-150, §8.8.21).

#### 8.8.21 Gap sweep 3: effect data scan, the discourage footprint polygon, refused lot inserts (branch `feature/rebase-gap-sweep2-1127`, 2026-11-27)

Static work only. The effect resources were read from the Steam install, read-only: `game-copy` holds no effect packages. No EA data is in git; the tool prints counts.

**G-629, effect data scan.**
- Swarm stores the Distribute stop id big-endian. The definition reader `0x8CE180` reads +0x124 with `0x4DD700`, whose flag 0 means byte swap.
- `tools/fx-message-scan.ts` (`--self-check` on fakes) takes the 160 listened ids from `TS3W.exe` itself (the imm32 of the 44 constant AddHandler pushes and the 13 id tables of §8.8.20), then scans every effect resource (type `0xEA5118B0`) of every FullBuild / DeltaBuild package under the game root. It counts any occurrence of an id, at any offset and in either byte order.
- Result (2026-11-27): 66 packages, 2 effect resources (`FullBuild0` and `DeltaBuild0` of the base game; the packs carry none of their own), 22.7 MB decompressed, **0 hits**. No effect definition names a message that a main-server handler listens to, so the Distribute stop message reaches no listener, and `FxRestartQuiet` only suppresses a send that nobody receives [verified for the handlers in the §8.8.20 census].
- Still open: handlers that register through a cached server pointer, not right after the getter, were not followed.

**G-628, which polygon `0x8321F0` passes.**
- `0x8321F0` is called with an object's stored local polygon: `0x834370`, below the AddDiscourageFootprint icall, first turns the script's world points into object-local ones and stores them, and the object footprint updates `0x8334A0` .. `0x834860` reuse them.
- Each point (x, 0, z) is rotated by the matrix `0x82AAE0` builds from the object's world transform (`0x958EE0`), and the object's position is added (`0x8325DF` .. `0x832612`). The result is written into the same buffer that goes to the setter (`0x8327B1`). So the cache is world space [verified].
- What happens when the lot planner refuses a lot footprint:
  - `0x6376D0` takes the footprint only when its lot entry exists (`0x62F8A0`) and the tree insert `0x666C50` accepts it. A null footprint, or a lot whose tree has no node (+0x48 <= 0), takes the `0x665C50` path instead.
  - `0x831710` looked up the same lot entry under the same lock before building, so the missing-entry refusal does not apply [inferred: same table].
  - If the insert still did not take the footprint, it would stay count 0 with `0x8369A0`'s polygons, whose frame was not read. That case was not reached statically, so `LooseCheck` is not widened (I-022-94 narrowed to this case).

Claims:

- V-022-148 The Distribute stop id is read big-endian (`0x8CE180`, `0x4DD700` flag 0).
- V-022-149 The base game's effect resources contain none of the 160 ids listened to on the main message server, in either byte order.
- V-022-150 `0x8321F0` writes object-local points moved to world space (rotation from `0x958EE0` / `0x82AAE0`, plus the object position) into the count-0 cache.

#### 8.8.22 Sea in the window (branch `feature/rebase-pond-surface-1127`, 2026-11-27; built, default off, no game run)

Rodney 2026-11-27: window and stitch the sea like terrain instead of only gating it.

**How EA holds the sea (static).**
- The sea is per-tile, not one mesh [verified]. The sea object at WM+0x60 (vtable `0x10739D8`, ctor `0xC0DE20`, made at
  world init `0xC623E6`) keeps a vector of tiles at sea+0x2C8 / +0x2CC. There are max(1, size / 256) tiles per axis of
  256 m (64 for 2048 m, 1024 for 8192 m), plus 4 horizon tiles reaching 4000 m past each edge (`0xC0E866`).
- Tile rects come only from the world bounds WM+0xB4..+0xC0 (`0xC0E820`, `0xC0BB60` at `Sea_PostLoad` `0xC0DD40`) [verified].
  Tile fields: rect floats +0x220..+0x22C, horizon byte +0x250, water level +0x21C, G at +0x2EC0.
- Each tile's surface is built from the terrain at PostLoadInit by the pond writer: grid init `0xB62900`, then `0xB61E50`,
  then `0xB60970`. So vertices are world positions in the same quarter-metre shorts [verified]. The file record
  `0xB074ACE6` gives the sea level; its tile mesh is rebuilt at every load [verified branch `0xC0EF60`].
- Readers: the GPU draw (tile effect, no per-tile matrix seen [inferred]), the dirty-rect rebuild `Sea_RebuildRect`
  `0xC0B550`, and the World Builder save `0xC0E4C0`. The routing water grid reads only the sea level (`0xC61670`) [verified].
  Swim, boat, fishing, camera and sound were not read; they are expected to use the sea level [inferred].
- Atlas native touched none of it before this (no WM+0x60 reads) [verified grep]. No pager pages or shifts it.

**Design.**
- Residency: the resident tiles are already the live window's. The bounds are the window's, in window-local
  coordinates, because EA lays the tiles out from them. The far sea is the sea level plus the far terrain, so nothing
  is held as data.
- What a slide breaks: the terrain moves by d under fixed tiles, which keep the old terrain's depth, shore and normals.
- `SeaStep` runs in the R-9 strip step (main thread, sim thread parked), after the re-entry. With EA's own per-tile
  rebuild `0xC0E670` (thiscall tile, int rect* non-null, `ret 4`, the call `0xC0B550` makes), it rebuilds every tile
  whose surface can change:
  - a tile with vertices now;
  - a main tile whose source (the tile at its rect minus d) has vertices, or lies outside the window (the entering strip);
  - the 4 horizon tiles, which read the edge terrain.

  A land tile whose source is land has no vertices before or after, so it is skipped.
- The result equals EA's own build at the next load of the shifted world. Seams follow the terrain, which the world
  tool stitches.
- A failed or faulting tile rebuild fails the step. The rollback (`SeaUndo`, after R-8's tables are back) rebuilds the
  same tiles from the old terrain, and marks damaged if that fails. `FreeRun` ends the record (`SeaRunEnd`).
- Switch `[Rebase] SeaWindow=0` (needs StripBuild=1). It is off by itself when one of four sites differs: `0xC0E670`,
  its null test `0xC0E679`, and the calls `0xC0E6E5` -> `0xB62900` and `0xC0E71E` -> `0xB61E50`.
- Log: `sea step: N of M tiles rebuilt for the shift (dx, dz) in T ms` and `sea counters at world quit: ...`.
- Cost: one tile rebuild per water tile touched; a sea-heavy 8192 m window may rebuild hundreds. The log line measures it.
- Residency and the houseboat strip (docs/057): `SeaStep` makes, frees, moves and reorders no tile; the tile list and
  every rect stay, and a rebuilt tile's buffer is replaced inside the one main-thread step, so the sea stays drawn.
  The houseboat lot's reserved strip past the far z edge (WM+0xC0 + 8, 2048 m deep, z 8200-10240 m in an 8192 m world)
  lies under the far-z horizon tile. That tile is rebuilt in place by EA's writer, as at load, so the sea under a
  sailing hull stays resident. No lot, object or hull is touched. That strip is inside G-681's horizon wrap (z past
  8191.5 m), which the clamp fix there must keep in view: clamping the horizon would drop the sea under the strip.
- Window restore needs none of this: H1 runs before PostLoadInit, which builds every tile from the already shifted
  terrain.

**Range backstop.**
- A step counts tiles whose rect reaches outside [-8192.5, 8191.5) m (`sea step: N tiles reach outside ...`). A slide
  cannot change it, because the layout depends on the bounds only.
- New gap G-681: horizon tiles wrap in every world or window wider than 4191.5 m (8192 + 4000 = 12192 m). The main
  tiles of an 8192 m world reach 8192 m, whose rounding gives 32768, which wraps.
- Proposed fix: clamp the tile rects into the range after `Sea_UpdateBounds` `0xC0BB60` (a hook on its call in
  `0xC0DD40`), before the build `0xC0DC60`. The horizon then ends at 8191 m and -8192 m.
- `tools/world-empty.ts` warns `sea outside short range` once for a whole-loaded world with a sea record past that size.
  It does not refuse.

Self-check: 674 checks, 0 failed (the new "sea" checks run on a fake sea of 4 main tiles and 1 horizon tile).
Five of six mutations were caught: own count ignored, source count ignored, rollback builds nothing, run end keeps
the set, failure ignored. "Horizon not forced" is equivalent: a horizon tile has no main-tile source, so it is
rebuilt anyway. The `world-empty.ts` sea warning has its own self-check (4096 m none, 4608 m horizon, 8192 m both,
no sea record none).

Claims:
- V-022-151 The sea at WM+0x60 is a vector of tiles (sea+0x2C8 / +0x2CC). Main tiles are 256 m from the world bounds
  WM+0xB4..+0xC0; there are 4 horizon tiles 4000 m past each edge. Tile rect floats are at +0x220..+0x22C, the horizon
  byte at +0x250 (`0xC0DE20`, `0xC0E820`, `0xC0BB60`).
- V-022-152 Sea tile surfaces are built from the terrain at every load by `0xB62900` + `0xB61E50` (`0xC0EF30`,
  `0xC0E670`), so vertices are quarter-metre shorts like ponds'. The `0xB074ACE6` mesh is overwritten.
- V-022-153 `0xC0E670` (thiscall tile, int rect*, `ret 4`) rebuilds one tile and tests only that the rect pointer is not
  null; `Sea_RebuildRect` `0xC0B550` calls it for every tile overlapping a dirty rect.
- I-022-95 A tile whose source has no vertices and that has none itself gets none from a rebuild after the slide (land
  stays land), so skipping it is exact.
- I-022-96 Calling `0xC0E670` on the main thread in the R-9 step (sim thread parked) is as safe as EA's own call from
  `WorldManager_Update`.
- I-022-97 Gameplay water queries (swim, boat, fishing, camera, sound) read the sea level, not tile vertices.

#### 8.8.23 Sea tiles inside the short range (same branch, 2026-11-27; built, default off, no game run)

**Static (RE agent, 2026-11-27).**
- Layout: `Sea_UpdateBounds` `0xC0BB60` lays the tiles out from the world bounds. It is called once per load from
  `Sea_PostLoad` `0xC0DD40` at `0xC0DD43`, before the build `0xC0DC60` and before the scene add (`0xC0BC20` at
  `0xC65179`) [verified].
- The 4000 m horizon reach is `0x1073A14`, read only in `Tile_ComputeRect` (`0xC0E87D`, `0xC0E8FE`, `0xC0E9B4`,
  `0xC0EA90`). The 8000 m at `0xFF4D40` is shared with unrelated code; only `0xC0E952` reads it here [verified].
- The 16-bit coordinates are absolute world positions. There is no per-tile origin or offset field. No world matrix is
  bound for sea or pond draws: `ObjectToWorldSpaceMatrix` is a global parameter slot that keeps the last value set
  (`0x799C70`) [verified]. Corrected in §8.8.24: the scene draw loop `0x6EE5E0` binds it per draw item.
- Apex's captures show the sea vertex shader with identity world rows and the lake shader with a translation
  [Apex-verified]. So a per-tile origin would mean binding that matrix ourselves before each tile draw. That only
  works if the shader really uses it, and the compiled shaders (`Shaders_Win32.precomp`) are not in `game-copy` to
  read. New gap G-682.

**Fix `[Rebase] SeaRange=0`** (the closest exact one without the shader proof).
- A thunk on the call at `0xC0DD43` runs EA's layout, then `SeaClampTiles`. It clamps every tile rect to
  [-8192, 8191] m, so floor(v + 0.5) x 4 fits a short.
- A tile left empty (an 8192 m world's far-x and far-z horizon strips) is taken out of the list and released with
  EA's Release (vt[1] `0x692720`). This happens before it is built or added to the scene; its ctor's MarkDirty only
  self-links an unregistered node (`0x6FAC70`, node+0x30 = 0) [verified].
- Exact inside the range: the kept tiles build EA's own surface over their clamped rects.
- Visual cost, 8192 m world: no sea past x or z = 8191 m, which removes the two far horizons, the last metre of the
  edge tiles and the sea under the houseboat strip (docs/057). Today EA draws wrapped sheets there instead.
- Worlds of 4192-8190 m keep shorter far horizons; smaller worlds have nothing to clamp.
- Three other suspected readers of the tile rect (`0xC100F0`, `0xC11430`, `0xC11730`) were read in §8.8.24: none
  reads it.

**The 8192 m test worlds today [inferred].** All five 8192 m p0 worlds have a sea record (`AtlasP0_8192`,
`AtlasP0thin_8192`, `AtlasP0thinG_8192`, `AtlasP0thinU_8192`, `AtlasStrip_8192`; `seaWarnings` on game-copy). The 2048 m
and 4096 m worlds stay in range. Their far-x and far-z horizon strips and the 8192 m vertex row of the edge tiles
wrap to about -8192 m. That gives triangles stretched across the whole world at sea level: water sheets wherever the
terrain is below the sea level, and very large overdraw (and very large triangles for the bridge's ray tracing).
Worth checking against 8192 m frame times and any wrong water seen there: a hypothesis for the 8192 m timing results is
that the wrapped sheets load the bridge's ray tracing.

Self-check: 682 checks, 0 failed. Four mutations were each caught: clamp at 8192, empty tile kept, no Release, no list compaction.

#### 8.8.24 Pond and sea vertices at scale 1 (same branch, 2026-11-27; built, default off, no game run; G-682)

**Static (RE agent, on the Steam 1.67 `Shaders_Win32.precomp` copy in `game-copy`).**
- Pond effect `0x79C38597` (technique `PondWater`) uses vertex shader kSeaNoReflVs: `rcp r0.w, v0.w; mul r0.xz, r0.w,
  v0.xyyw`, so x = v0.x / v0.w and z = v0.y / v0.w. y is `PondWaterLevel` (c23). Clip space comes from
  `ObjectToClipSpaceMatrix` (c0..c3), world space from `ObjectToWorldSpaceMatrix` (c4..c6). UVs, waves, fog and the
  pixel shader's world position all use the transformed position. Only the depth v0.z is read raw (x 0.001) [verified].
- Sea effect `0x82609939` (technique `CloserSeaWater`), vertex shaders #94, #8518 and #9468: the same divide by w.
  #94 and #8518 use `WorldToClip` plus `ObjectToWorldSpaceMatrix` (translation in c4.w / c6.w); #9468 uses
  `ObjectToClipSpaceMatrix` plus `ObjectToWorldSpaceMatrix` [verified].
- kLakeVs and kLakeWeatherVs scale the position by 1/256 with no divide: lot water, not world ponds [inferred].
- Both matrices are bound per draw item by the scene draw loop `0x6EE5E0` (block+0x00 and +0x40 of block
  `base + [item+0x24] * 0x80`, through `0x799C70` with the handles at scene renderer +0x1D4 / +0x1D8). Upload is
  `0x79DFE0`, driven by a version stamp. Pond and sea code never bind them themselves [verified].
- Writer `0xB60970` rounds first, floor(v + 0.5), and then multiplies by the 4.0 loaded at `0xB60A11`
  (`movss xmm0, [0xFB2F6C]`; its only uses are `0xB60A38` and `0xB60A53`), then stores w = 4 at `0xB60B33`
  (`mov word [esp+0x26], 4`) [verified]. The 4.0 at `0xFB2F6C` is shared with other code.
- The other tile-rect readers: `0xC11430` and `0xC11730` belong to other classes (draw and release of another object);
  `0xC100F0` reads another object's matrix for a water query (`0xC61200` / `0xC61670`). None reads sea tile rects. The
  real readers are `0xC0B550`, `0xC0E330`, `0xC0E4C0`, `0xC0E670`, `0xC0EF30` and `0xC0F070` (bounds) [verified].
- Sea bounds sea+0x18..+0x24: only the writer `0xC0BB60` in `0xC08000..0xC14000`; readers elsewhere were not searched.

**Choice.** The divide by w makes the cheapest exact fix a smaller scale: x x 1 with w = 1 gives the same x / w as
x x 4 with w = 4, for every integer the writer stores, and the short then holds [-32768.5, 32767.5) m. That covers an
8192 m world, its 4000 m horizons (to 12192 m) and the houseboat strip (z 8200-10240, docs/057) with no clamp. The
per-tile origin (translate each tile's scene node) would also be exact, but needs the scene node transform setter and
the builder of the 0x80-byte matrix blocks, neither found yet, and touches every draw. No Apex change is needed.

**Fix `[Rebase] SeaLocal=0`.**
- Both writer sites are checked byte for byte; the movss operand is repointed to our own `1.0f` (the shared 4.0 is
  never written) and the w immediate becomes 1. Off by itself when either site differs or the write fails (the first
  write is undone).
- Applies to ponds and sea alike (same writer). Vertices written by EA (x 4, w = 4) and by us (x 1, w = 1) draw the
  same, since the divide is per vertex; data the writer stores stays EA's format.
- The backstops widen with it: `WrPondFits` (G-656), the sea step range count and `SeaRange` (G-681) use
  [-32768.5, 32767.5) m when SeaLocal is on, so SeaRange clamps nothing in an 8192 m world.
- Exact for position [verified in the shaders]; the bridge's capture of these draws is not checked [inferred: it reads
  the shader output, as for every other vertex shader draw].

Self-check: 689 checks, 0 failed. Mutations: listed in docs/030 G-682.

#### 8.8.25 Gate cost: one walk, main-thread hold, offload, inverse-shift study (branch `feature/rebase-gate-cost-1204`, 2026-12-04; built, default off, no game run)

**Measured cost before the change** (atlas.log of the 12-03 night, no new timing run). One gate ran to its end:

| Run | Mode | Lists (objects / shapes / models / lots / road elements) | Lists + snapshot | Passes (work) | Wall | Frames | Slices | Result |
|---|---|---|---|---|---|---|---|---|
| atlas-rebase-p1-sv 22:51 | identity | 11237 / 36319 / 11236 / 92 / 234 (120638 snapshot slots) | 13.72 ms | O 1.23, P 8.56, V 2.87, T 3.73, Rt 1.06, M 0.08, L 0.42 = 17.95 ms | 101.64 ms | 5 | 4 (main 4, sim 0) | FAIL: 2 mismatches, one walking scene model moved by interpolation after V (fixed by PR #10) |
| atlas-main-smoke-on-sv 23:16 | identity | objects 11168, models 11168/11169 | - | - | - | - | - | REFUSED list-changed (count then fill) |
| pond window re-entry 23:23 (3 runs) | slide-check | 37-49 objects, 102-114 shapes | 0.90-10.47 ms | - | - | - | - | REFUSED before any write |

So on SV the work is ~32 ms (lists + snapshot ~14 ms, passes ~18 ms), the wall ~102 ms: the rest is one slice per main
frame (4 slices over 5 frames) [verified in the log]. Verify and rollback were not timed. Every run now writes one line
(Verbose=0): `cost: result R, wall W ms, frames F, slices S (main, sim), hold H (wait), enumerate E ms (N walks),
snapshot ms (slots), proofs ms, write ms (passes ms), verify ms, rollback ms, offload K (...); objects .. shapes ..
models .. lots+camera .. T .. bodies ..`, plus one startup line `gate: HoldMain=h Offload=k`.

**1. One walk per list (always on).** `Walk()` runs each enumerator once into a malloc'd buffer; a walk that overflows
(-3) is dropped and run again with twice the room (at most 4 M items, lots at `kAtlasMaxLots`), and the next run starts
from the last count + 1/8 (shapes from the shape vector's length, an upper bound). A list is never counted by one walk
and filled by another, so `list-changed` and the PR #11 retry are removed (no source left). Lists of one run can still
come from different moments while the main thread runs; item 2 closes that.

**2. `[Rebase] HoldMain=1` (default 0).** Right after `gate in` the sim thread posts one hold job through EA's remote
call (selector 0, async); the main thread, inside it, signals and then runs only the slices the sim thread kicks
(passes, R-9 strip step, rollback) until the run ends (`HoldRelease` in `RunImpl`). No frame runs during the lists,
the snapshot, the writes and the verify. Hold point [verified, capstone, Steam 1.67]: `MainLoop 0xECA960` -> `0x588E00`
-> `ServiceList_Update 0x59ED20` -> `JobManagerService_Update 0x599A10` -> `0x599E60` -> `ExecuteJob 0x599720` ->
`RemoteCall_JobFn 0x7D9840` -> run slot `[vt+0x10]` at `0x7D98A8`, frame step 4 (services), before `Renderer_BeginFrame`.
The JobManager lock `0xFD9744` and the RenderingJobs lock `0xFF7700` are released around the job body [verified].
Deadlock check: the sim thread waits on the main thread only for the hold to start (refused after a still frame of
FirstSliceMs, nothing written, the job taken back) and for kicked slices; the held main thread waits on nothing but the
kick. With no script thread EA runs the call inline on the poster (`0x7D98E2` [verified]): the job sees its own thread
and refuses (`RESULT REFUSED hold-inline`). The main thread leaves on its own after 60 s (`ERROR hold:` line; Drive
then posts as before). Drive's frozen-frame fallback is off while held (the frame stands still by design).

**3. `[Rebase] Offload=N` (default 0, at most 8).** `SnapTakePar` and `VerifyPar` split the snapshot copy and the
verify compare into N chunks of each list (chunk 0 on the sim thread, the others on new threads), joined in list order.
Pure reads; every write stays on its thread. A chunk that faults or needs more room than its holders' maximum, and a
compare that finds a mismatch, run again serially, so the result and every MISMATCH line equal the serial path. Ponds
(bit 8, shared with the routing tables in `Verify`) and the routing tables stay serial. Below 4096 items or slots the
serial path runs. Without HoldMain the reads race the main thread exactly as the serial ones do.

**4. Inverse-shift undo: studied, not built.** For a float `x` and a whole-cell step `d`, `(x + d) - d == x` bit for
bit exactly when the add itself was exact, which is `Exact()`, the precheck's rule [verified: self-check]. It is not
"every x in [0, 2048) whose result stays below 2048": a value under 256 shifted by 256 moves to a larger binade and
loses low bits (`100 + 2^-17`), and an odd last bit is lost crossing 2048 (`1900 + 2^-13`; `1900 + 2^-12` comes back).
Integer slots (lot bounds, cell x / z) are exact. Dropping the per-slot snapshot still does not hold up:
- Verify compares every slot with its gate value (round trip) or gate value + step (one-way): that reference is the
  snapshot, so it stays whether or not the rollback uses it.
- A rollback after a fault, a lock timeout or the ceiling stops mid-pass; an inverse shift needs the exact set of slots
  written (per pass, cursor, direction and window test at write time), the snapshot needs none.
- Values EA writes between a write and the rollback (interpolated models, the camera) come back to their gate value from
  the snapshot; an inverse shift would keep EA's later value minus the step.
- Derived data (physics tree, matrices through EA's model writer, routing tables, road partitions, lot index) is
  already redone by EA calls or from copies, not from the snapshot.
So no switch was added; the snapshot stays the rollback and verify source.

Self-check (`rundll32 atlas.asi,AtlasRebaseSelfCheck`): 725 checks, 0 failed (708 before, plus 17: one walk equal to
count + fill, a buffer that grows, the maxCap overflow, parallel snapshot equal to serial with and without one-way
wants, parallel verify equal to serial with and without a mismatch, the hold taken / refused with no main thread /
refused inline, the round trip exact under the hold, five inverse-shift cases).

Claims: I-022-98 no thread but the main thread changes the scene model hash, the physics shape vector, the object
service hash, the lot list or the camera while the main thread is held and the sim thread is parked in the gate
[inferred: the SOM insert `0x6FE1F0` / erase `0x6FDF40` callers are the main thread's message handler and Swarm, the
sim thread's ObjectDesigner thumbnail call, and one caller of unknown thread `0x863580`; realm add `0x6823E0` is called
from the sim message handler only]. I-022-99 the held main thread at frame step 4 holds no lock the gate's sim-thread
work needs [inferred: the hold may also start inside a help-while-wait in `Renderer_BeginFrame` / `EndFrame` when the
RenderingJobs queue defers it (`[0x11D1530]`, `0x59A220`), whose outer frames were not read]. I-022-100 the
ScriptThread service's wait on the sim thread (`0x76B330`, Sleep loop at `0x76B390`) may run before the JobManager in
a frame; the hold then waits for it and the 2 s refusal covers a sim thread that never returns [inferred: run-time
service order not read].

#### 8.8.26 SplitRender: the slide without holding the main thread (branch `feature/rebase-split-render-1204`, 2026-12-04; built, default off, no game run)

Rodney's idea, refined: slide atomically only what the simulation reads; the render-only copy follows on the next frames
from the main thread itself, nearest the camera first; paged data shifts at page-in.

**Classification** (static, capstone over all 40,260 functions of Steam 1.67: "sim" = reachable by direct calls from the
1,715 script icall roots; "main" = the main-thread function set; virtual and indirect calls not followed, so an R row
means no direct sim path was found). Unproven stays S.

| Item (holder, pass) | Class | Sim reader (example) | Main reads too | Structural write | Tag |
|---|---|---|---|---|---|
| objects H_OBJ, O | S | `IC_World_GetObjectsImpl` -> 0xAC8310 -> 0xAC5610 | yes | no | verified |
| physics shapes H_SHAPE, P | S | `Routing_PhysicsRayVertical 0x6583E0`, ray 0x686FD0 <- CanSeeSky / CanSeeObject / PickWall / PickFloor | yes (terrain chunk build, camera rays [inferred]) | yes: reinsert 0x681E40 | verified |
| lots H_LOT, L | S | `LotPath_ToWorldAndEdgeFlags 0x62F140` <- RoutingJob_Execute <- IC_Route_Plan | yes | lot index rebuilt lazily by the next querying thread | verified |
| camera controllers H_CAM, L | S | +0x6A0 via IC_Camera_ActivatePhotographMode (0x962940), map tags (0x962F80) | yes | no | verified |
| scene models H_MODEL, V | **R** | only SOM-hash read at houseboat lot creation 0xAE3CD0 (EA's own pattern, not positions) | yes | yes (writer, main-only) | verified anchors, virtual readers inferred |
| rail track points H_TRACK, bodies H_BODY | S | `LotEdgePortals_Gather 0x654CC0`, IC_RouteManager rail icalls | yes | no | verified |
| road elements H_ROAD, bridges H_BRIDGE, T | S | IsOkToIdle -> 0xB852F0 (rebuilds a dirty partition on the sim thread) | yes | yes | roads verified, bridges inferred |
| ponds H_POND / lookup nodes H_PNODE, T | S / S (R candidate) | GetPondAtPoint -> 0xB5FC40 / nodes: main callers only | yes | no | verified path / inferred |
| terrain cell keys H_CELL (R-7), R-8 cell rects, slot grid | S (R candidates) | per-frame readers main; save path thread not traced | yes | grid rotation | inferred |
| routing chunk table, colour index, P3 seam / G keys, UH-1..3 world-lot tree, polygons, lot entries | S | sim and route worker | debug only / none | yes | verified |
| FrameDatabase frame blocks (UH-4) | R (reader) | none; EA's writer is the sim thread | only main | no | verified |
| fog / scene maps (UH-5) | S (R candidate) | sampler 0x6FE8C0 has no direct caller | yes | no | inferred |
| effects (UH-6) | S | Swarm param icalls touch effect objects | yes | no | inferred |
| imposters, sea tiles | R (candidates; the gate writes neither directly) | none found | yes | no | inferred |
| model-hash writer 0x863580 | S (unproven) | only caller 0x865480, in neither graph | ? | ? | inferred |
| P1 lot pages, far-desc store, born pages | D | page-in | no | no | inferred |

Counts: S 18 (6 rest on inference, 4 R candidates), R 7 (one written by the gate: scene models), D 1. Biggest S items on
SV (12-03 counts): shapes 36,319, objects 11,237, road elements 234; the R-set is the 11,236 root scene models.

**Timing (always on).** A second line per run, `cost classes: result R, split s, S ms (sim part, main job), R ms (wall,
first frame, chunks, frames, models, mismatches, from sim), passes O P V T Rt M L, snapshot, verify, rollback, hold ms`.
`hold` is the time the main thread spent in HoldMain's loop (0 without HoldMain). With SplitRender both lines come at the
R-set end (main thread), so they carry the R wall.

**`[Rebase] SplitRender=1` (default 0), `SplitBudgetMs=2` (1..16).**
- S-set, sim thread, budget 0: passes O, Rt, M. S-set, one main-thread job, budget 0 (the sim thread waits in the gate,
  no hold, no frame between slots and their EA follow-ups): P (reinsert has main readers), T (road recompute is a main
  caller), L (lots, camera with its re-read / compare / velocity zero, and UH-6 effects + UH-5 fog at its start).
  Verify and rollback of the S-set as before; R-9's strip step as before.
- R-set (scene models): after the S verify passes, `g_rq` hands it to the main thread and the gate returns (the
  frame-block release waits for it). Frame-begin hook at MainLoop's first call `0xECA9B4 E8 77 C2 FF FF` (call
  0xEC6C30; back-edge at 0xECA9B1) [verified, capstone]; no EA lock held there [inferred I-022-101]; not a ts3native,
  S3SS or S3PP site. First frame: walk the models on the main thread, sort by distance to the camera point (controller
  +0x650, already slid) [inferred proxy for "in view"], write within the budget; then one budget per frame. Each chunk
  reads its own writes back in the same call; a write that did not land is written again, then the session is marked
  damaged (saves blocked). Targets are absolute (gate value + step), so an EA rewrite from the slid object between frames
  is never doubled. The next gate waits for the R-set (30 s ceiling: safety net for a main thread that runs no frames).
- The sim thread never walks, reads or writes the R-set with SplitRender on (no V walk in Session; `R from sim` counter
  on the cost line, 0 expected). A pending R item the sim thread reads is excluded by the table (models' only sim read
  is the SOM hash at houseboat creation, EA's own cross-thread pattern).
- D-set: P1 page positions are world-absolute (`LotObjects_LoadFromStream 0xC70320` sets the stream position through
  object vt+0x68 unchanged; the lot origin rows are not read within 3 calls) [inferred I-022-102]. Pages do **not**
  record the slide shift today, so a page written before a slide lands in the old frame. Not built in this branch
  (PageHeader has no spare field: a format bump shared with atlas-oop's page core hash); plan in the handoff
  (docs/handoffs/rebase-split-render-1204.md).

Expected hold with SplitRender [inferred until the live queue]: main held 0 ms; the main thread does one S job of about
P + T + L (SV: 8.56 + 3.73 + 0.42 ms ≈ 13 ms) in one frame instead of ~32 ms under HoldMain, then ~2 ms per frame for
the models (V 2.87 ms on SV: about 2 frames). The sim thread waits lists + snapshot + O/Rt/M + one frame.

Self-check: 735+ checks (725 before; new: class coverage, every pass in exactly one phase, R-set off the main thread
counts and does nothing, chunked R completes for a slide and a round trip, R result equals the serial pass V for both,
every chunk's read-back clean).

**Refusal audit** (Rodney 2026-12-04: no refusal for a known case). Safety nets kept: off, damaged, not-sim-thread,
busy, no-world / saving, graph-shape, list-shape, out-of-memory, main-not-running, split-r-pending, binade (inexact
value: refusing is the exactness guarantee), physics-root (a shape would leave EA's tree), wr-sidecar-bad, wr-not-main,
wr-busy, wr-old-save-routing, seam-refs-unsafe, uh6-effects-shape / uh5-fog-shape, r9-grid-* shape checks, lock
timeouts, mono-worker-unknown, s3-ini-absent. Replaced in this branch: `hold-inline` (one thread: the gate runs unheld),
`snapshot-full` (the snapshot grows). Known cases still to replace (plans in the handoff): `r7-table-full` (grow the
side table with a reader-safe swap), R-7 cells skipped while the run continues, `grid-keys-in-dropped-column` (EA's
erase), `routing-rebuild-pending` (run EA's rebuild first), `dropped-column-occupied` (parking design, household
untouched), `one-way-unmapped` (each remaining unmapped holder mapped), `main-only-pass-on-sim` (gone with SplitRender:
the main job is waited for), route/mono worker busy and born page-in in flight (wait for idle instead of refusing).

Claims: I-022-101 no EA lock is held at 0xECA9B4 [inferred]. I-022-102 P1 page object positions are world-absolute
[inferred]. I-022-103 physics rays run on the sim thread through 0x686FD0 [verified path]. I-022-104 road partitions
are rebuilt lazily on the sim thread via 0xB852F0 [verified path]. I-022-105 camera +0x6A0 is read on the sim thread by
photo-mode and map-tag icalls [verified path]. I-022-106 the SOM hash is read on the sim thread at houseboat lot
creation 0xAE3CD0 [verified path].

### 8.8.27 Known-case refusals replaced (2026-12-04, branch `feature/slide-real-fixes-1204`; built, no game run)

Rodney 2026-12-04: no refusal for a known case; refusals stay only as safety nets for unknown or damaged state.

**D-set page shift** (replaces "pages land in the old frame", I-022-102). `pagedlots.cpp` writes `<page>.shift`
(`"x z"`, the window shift `g_shift` in metres) next to every page at page-out; absent = (0, 0) (born sources and pages of
older builds are in the world frame). At page-in, around EA's lot load (vtable +0x24, every mode: plain, loader A, born)
`rebase-pageshift.inl` lists the root transforms that exist before the load (object service, transform bit) and, after
it, adds `now - recorded` to x / z (+0x20 / +0x28) of every root transform the load created, before EA's scene add
(`0xAC1130`) and the names pass. Exact check per value (§8.1 `Exact`); a value the step cannot move exactly stays and is
counted on the line `p1 in: shift: page frame (x, z), window (x, z): N objects moved, M inexact left in place` (safety net).
Not a new switch: the delta is non-zero only after a slide, which needs `[Rebase] Enable=1`. The script half
(PagedLots) is unchanged. Self-check 6 checks (page out, slide, page in: new objects at the slid positions, live objects
untouched, inexact left and counted, no slide = nothing, end frees, end without begin). Claim I-022-107: EA's scene add
and the later footprint / shape / model builds read the object transform, so shifting the transform before them is
enough [inferred; the live check is a page-out, slide, page-in job comparing object positions].

**`r7-table-full` replaced: the R-7 side table grows.** Past 3/4 full, `R7Add` (sim thread, before any write) fills a
table twice the size and publishes it with one interlocked pointer swap. The table carries its own size (entry [-1]), and
`R7Find` reads `g_r7Tab` once, so a key-site reader on another thread never pairs a pointer with another table's size.
The old table is freed at the next growth or reset [inferred safe: a key build finishes within its call, far shorter
than the gap between two growths]. Ceiling 4M cells (safety net; the refusal names it). Self-check: 16384 adds grow the
table, every entry (source and moved x / z) found again, reset frees the old table.

**Busy workers and born page-in: wait, not refuse.** `Drain(1)` (the script's per-tick poll) now also waits for a born
page-in in flight (it finishes on the ticks the script yields). In the gate, `route-worker-busy` (-4), `mono-worker-busy`
(-8) and `born-page-in-in-flight` (-9) wait up to 2 s (`workers: waited N ms ...`); a worker still busy after that is
refused (safety net) [inferred: route and mono jobs finish without the sim thread; a born page-in that needs the sim
thread is covered by the Drain wait, not the gate wait].

**`dropped-column-occupied`: parking design (not built).** Items in the dropped column today refuse the slide. Plan:
- Classify each item by scope with the shared predicate (`Scope.HouseholdExempt`; household, selected and unknown-scope
  Sims count as household, also their carried and inventory objects and their lot's objects while they are on it).
- Household-scope item in the dropped column: never moved by us. The hub tries the other directions that reach the
  same target (x first or z first, or a smaller step) and slides one that leaves no household item in its dropped
  column; with none, the slide waits (re-checked each hub tick, no timeout refusal while the player can still move the
  Sim; the hub says "waiting: household Sim in the dropped column").
- Non-household Sims: EA's own reset-to-home path (the Sim leaves the world view: `Sim.Reset` + go home, the far-Sim
  store keeps its description) before the gate; the gate re-checks and runs.
- Non-household objects: lot objects go with their lot's page-out (P1, the lot leaves the window with its column);
  world objects outside lots (no lot) are parked in a sidecar list (id, class, position in the old frame) and destroyed
  through EA's destroy; on the slide back they are re-created at position + shift delta (the D-set rule above).
- The precheck keeps the refusal only for an item of unknown kind (safety net).

**Still refusals, with plans (handoff `docs/handoffs/slide-real-fixes-1204.md`):** `grid-keys-in-dropped-column`
(call EA's shoreline / blocked-node erase for the dropped entries before the rotation), `routing-rebuild-pending` (run
EA's whole-graph rebuild 0xC6BCCC -> 0xC6BE53 first), `one-way-unmapped` (map each remaining holder), R-7 cells skipped
while the run continues (find the owner in the gate, not only from key builds).

### 8.8.28 HoldFallback: HoldMain as SplitRender's automatic fallback (2026-12-04, branch `feature/rebase-holdfallback-1204`; built, default off, no game run)

Rodney 2026-12-04: SplitRender stays the normal path (no main hold); HoldMain is kept only as the automatic fallback for
SplitRender's extreme cases. Rodney wants it ON in this design; test queues set `HoldFallback=1`.

**Switches.** `[Rebase] HoldFallback=1` (default 0, Atlas rule: new switches off; needs `SplitRender=1`, does nothing
without it). `[Rebase] ForceFallback=n` (test only, default 0): 1..5 forces trigger n once on the next split run; refused
with `[Kit] Release=1` like the other test-only bypasses; needs `HoldFallback=1`.

**Flow.** With HoldFallback=1 the gate (sim thread) hands the R-set to the main thread after the S verify, as before, but
waits for its end before the commit (shift, epoch, seam stash), so a run that cannot finish can still roll back. On a
trigger the main thread stops the R-set, walks the models again and keeps only the ones still listed; the gate's
existing rollback puts S and every listed model back to its gate value (targets are absolute, so a model's walk value
is its gate value) and a model that does not read back fails the rollback (damaged, safety net). RunImpl then runs the
same slide once more with SplitRender off and HoldMain on, so the result equals the serial pass. HoldMain keeps its
own safety nets: a main thread that does not take the hold refuses (`main-not-running`, nothing written), a dispatch
that runs inline (EA single-threaded) runs unheld instead of deadlocking, the held main thread leaves on its own after
60 s. Cost [inferred until a live run]: the sim thread also waits for the R-set (V on SV 2.87 ms, about 2 frames at
SplitBudgetMs=2) plus one model walk at its end; the main thread is still never held on the normal path.

**Triggers** (checked by the main thread after every R chunk unless noted):

| n | Name | Signal | Tag |
|---|---|---|---|
| 1 | `r-readback` | an R chunk's write did not read back after its one retry (mismatch count > 0) | verified (self-check) |
| 2 | `r-from-sim` | the `R from sim` counter grew since the hand-over (R-set code entered off the main thread) | verified (self-check) |
| 3 | `list-changed` | the model list walked again at the R-set end differs from its first walk (count, or a pointer + id missing), or the first walk fails | verified (self-check, an erased model) |
| 4 | `cross-thread` | the route worker left its park or the mono worker is in a job while the R-set is pending: another thread runs that may read a scene model through the unproven virtual readers (§8.8.26 table) | inferred (proxy: no worker read of a model is traced; reads are not hooked) |
| 5 | `frame-hook-timeout` | the frame-begin hook 0xECA9B4 did not start the R-set within FirstSliceMs of the hand-over (sim thread; the gate takes it back, nothing of R written) | verified (self-check) |

An R-set that started and then stalls (main thread stops for 30 s mid-R) is not a fallback: its writer is main-only, so
nothing can restore it; the session is marked damaged (safety net, as before).

**Lines.** One per fallback: `hold fallback: trigger <name>, re-run under HoldMain: result <r>, hold <ms> ms (fallbacks
<n>)`, after `split R: fallback <name> after <c> chunks (<m> models back to their gate values in the rollback)` and
`rollback for the fallback (<name>): ...`. The `cost classes:` line gains `fallbacks <n>` (session count) at its end;
`gate:` gains `HoldFallback=h ForceFallback=f`. RESULT PASS with HoldFallback says `(S-set; R-set done on the main thread)`.

Self-check: 777 checks (744 before; +33: no trigger completes and equals serial; ForceFallback 1..5, a real R-from-sim
call and a real erased model each end the R-set with their trigger, the rollback puts every listed model back (the
erased one never written again), pass V again under the hold (fake main thread) completes and equals the serial pass V;
ForceFallback fires once; HoldFallback=0 keeps today's rule: an R write that did not land marks the session damaged).
Not covered offline: the full Session re-run (needs a world); the live queue checks it with ForceFallback=1..5.

### 8.9 Routing tiles beyond the live window (design, Rodney 2026-11-26; not built)

Framing: the 16-bit routing chunk id (shorelineMap key `chunk << 16 | wp`, §8.8.12; the lot portal's 14 stored bits,
docs/026) limits only the **live window**: at most 65,536 chunks of 32 m, an 8192 m square. Routing outside the window
lives in the out-of-process region store (docs/025, Apex's 64-bit restart host) as tiles with tile-local ids. A tile that
enters the window is re-keyed into the live id space and stitched at its seams; a tile that leaves is compacted out and
stashed. The seam half of both is the P3 R-3 code (compaction, stash, restore, bounds scan; §8.8.12).

#### 8.9.1 Tile format in the store

One tile = one 512 m region square (`[Rings] SquareM`), 16 x 16 chunks. Stored per tile:

| Part | Content | Size (inferred, to measure) |
|---|---|---|
| header | tile id (world x, z in squares), format version, R layout hash (shape check of the build that cut it), epoch, chunk count 256 | 32 B |
| chunk table | per local chunk (cx, cz in 0..15): offset into the tile's record area, u16 count; count 0 = EA's empty chunk | 256 x 6 B |
| record area | EA's records byte for byte (+0 n, +1 flags, +2 surface, +3 bx, +4 bz, +5 u16 ref[n], u8 edge[n]); references are relative (wp, dx + 3, dz + 3), so a reference that stays inside the tile needs no change when the tile moves | k waypoints x (7 + 3n) B |
| seam link table | every reference that leaves the tile: local chunk, local wp, slot in the record, target tile (dx, dz in -1..1), target local chunk, target wp, the original u16 and edge byte | 12 B per link |
| connectivity | tile-local component id per waypoint (EA's colour flood is world-wide; the store keeps its own per tile for the planner) | 1-2 B per waypoint |
| entrances | for §8.9.2: border waypoints grouped into entrances per side, with their component | ~32 per tile x 8 B |
| distance table | for §8.9.2: shortest local cost between every pair of entrances of one component | 32 x 32 x 4 B = 4 KB |

Memory per tile [inferred, waypoint counts not yet measured]: with 25 waypoints per chunk and 6 references each, about
256 x (6 + 25 x 25) = 160 KB, plus seam links (3-chunk band, about 20% of waypoints with a link) about 20 KB, plus 4 KB
planner data: **~185 KB per tile**, range ~60-300 KB for 10-40 waypoints per chunk. A 64 x 64 square world (32 km) is
4,096 tiles, ~0.75 GB in the 64-bit host and nothing in TS3W.exe. Measure first: a census pass over R on Sunset Valley
and an Atlas test world (waypoints per chunk, references per waypoint, links per seam) before the format is frozen.

**Compact on leave** (tile in the dropped column of a slide): cut the tile's chunks out of R before Rt rotates: copy the
records to the tile, write every reference that leaves the tile into the seam link table; then the P3 compaction drops
the kept side's references into it (stash) and the column gets count 0. Sent to the host with the tile's epoch; the
host answers with a hash before the slot counts as free (docs/025 verify-before-drop rule).

**Re-key on enter** (tile in the entered column): live chunk = window slot origin + (cx, cz); the record bytes are
copied into R's record area and the offset table entries for the slot are written; references inside the tile are
already right (relative). Stitch: for every seam link whose target tile is live the reference is restored (the
original u16 is valid again because both tiles keep their relative placement); a link to a tile not live stays out and
goes to the stash, exactly as P3 restores and stashes. Then the bounds scan, then one colour flood.

Open (static checks before any build): R's record area is one block sized by R+0x10, and entering tiles need room:
(a) reserve slack once at window build through EA's reallocating rebuild `0x810720`, or (b) our own area with R+0xC /
R+0x10 swapped under the routing lock (every reader of R+0xC checked for cached pointers). Waypoint world positions are
derived from chunk and bx / bz [inferred]. The lot portal references (14 bits, [World8192] Routing) and the world-lot
tree must be re-keyed with the tile (both in `kUnmapped` today).

#### 8.9.2 Planner for routes longer than the live window

Two levels (hierarchical A*, the HPA* pattern):

- **Tile graph** (in the host: outside TS3W.exe's address space, off the sim thread): nodes = entrances (§8.9.1),
  edges = the per-tile distance tables plus the seam links between neighbouring tiles' entrances. A query from
  (tile, point) to (tile, point) returns a sequence of entrances. Built when a tile is stored; it changes only when a
  tile's routing changes (no build happens on a far lot).
- **Legs inside the window**: EA's own A* (`0x67659B` family) on live R, from the Sim to the next entrance at least
  3 chunks inside the window edge (outside the seam band); the next leg after the window has slid. EA's code computes
  every metre a Sim actually walks or drives.

Who uses it:

- **Household, selected and unknown-scope Sims**: a destination inside the window takes EA's path untouched; the
  planner is not asked, so the result equals vanilla exactly (vanilla has no world larger than the window, so every
  vanilla-reachable route is of this kind). A destination outside the window: leg by leg as above; the window follows
  the selected Sim (a slide never drops a household Sim: the P2 refusal), so each leg is a vanilla A* call on the live
  graph. Cars: the leg is EA's car route on the road network inside the window, to the road entrance nearest the next
  tile entrance (road splines and intersections are store data of the same tile, re-keyed with it; §8.8.11 pass T).
  Travel (taxi, carpool, bike) uses the same legs. EA's route fail at a leg end shows as EA shows it, never faked. The
  total route can differ from one global A* (hierarchical paths are near-optimal, not optimal); this is allowed only
  because no vanilla result exists for that case. `[Experimental] HouseholdToo` changes nothing here.
- **Far Sims** (outside the window): no planner. They are the far-sim state machines (deterministic, arrival times
  computed from the tile graph distance), instantiated only when they enter the window.
- **Non-household Sims inside the window**: EA routing unchanged, plus the existing relaxed-routing rules of
  sims3-modernization for unseen ones.

#### 8.9.3 Effort and tests

Effort (Claude with agents, wall clock; game runs listed separately):

| Piece | Hours |
|---|---|
| census of R (waypoints, references, seam links per tile), frozen tile format | 2-3 |
| static checks: record area growth (a) vs (b), waypoint position derivation, portal and world-lot tree keys | 3-5 |
| compact-on-leave into a tile, store protocol messages, verify-before-drop | 4-6 |
| re-key-on-enter with record area room, stitch through the P3 stash | 4-6 |
| tile graph and distance tables in the host | 4-6 |
| leg driver for household and selected Sims (walk), window follow | 6-10 |
| car and travel legs on the road network | 6-10 |
| far-Sim arrival times from the tile graph (into the far-sim state machine) | 3-5 |
| **total** | **32-51 h** |

Tests:

- Offline (self-checks on fake memory): tile cut and re-insert byte-equal; leave, then enter in another slot gives the
  same records and restored seam references; 100 random enter / leave cycles keep the bounds scan clean and the stash
  empty once all tiles are live; planner on synthetic grids against a full A* (a path is found whenever one exists, cost
  within the measured bound).
- Host: store round trip of every tile of a test world, hash compare; a host restart mid-session refuses enter
  (docs/025 §6.2).
- Game, one job at a time on Atlas generated test worlds (no realistic big-world judgments yet): T-R1 in-window
  household routes switch on vs off, same waypoints and times (vanilla equality); T-R2 a walk across 3 tiles with the
  window following; T-R3 a car trip across 3 tiles; T-R4 east-then-west 10 slides, R and G hashes equal (T5); T-R5
  household watch clean ticks during all of them (T3); host memory per tile measured against §8.9.1.
- Game runs: 5 jobs of ~10-15 min each; no clean night needed.

## 9. Phases and effort

Wall-clock for Claude with agents. CAW jobs run with no game; game jobs on Apex + bridge. No 4096 m game loads
before the purpose-built test world exists (standing rule).

| Phase | Work | Effort | Runs |
|---|---|---|---|
| **F0** | first static check (§11) | 1-2 h | 0 |
| MR-1 | manifest writer and `check`; `world-stitch.ts split`; self-check on synthetic regions (seam rows, ids, gates, palette limits). **Tools built 2026-11-26 (§5.3); CAW open of a region left** | 2-4 h | 1 CAW job |
| MR-2 | harness: post-save repair + routing + export per region, job queue (docs/009 §8 items 3, 4, 8) | 2-3 h | 3-5 CAW jobs |
| MR-3 | `repair` with the refuse table, gate pairing, restamp; block and proxy staleness. **Repair built 2026-11-26 (§5.3); blocks and proxies left** | 2-4 h | 2 CAW jobs |
| MR-4 | load check in `atlas.asi` (closed regions, message, sidecar hashes), default off | 2-3 h | 2 game jobs |
| S-1 | switch mode: read-ahead of the destination files; with RG-3 of docs/019 §7 | 1-2 h on top of RG-3 | 2 game jobs |
| FZ-1 | F0b hold census (static, same agent as F0) | 1-2 h | 0 |
| FZ-2 | freeze: placement line, frozen park + holds, greyed member, fetch and return; needs RG-3 | 5-9 h | 4 game jobs: leave, fetch, return, **no-mod load** |
| BK-0 | block mode: C1-C3 static | 2-3 h | 2 game jobs (no-mod loads) |
| BK-1 | block build from the manifest (junction merge at gates), world redirect | 3-5 h | 2 CAW + 2 game jobs |
| RB-0 | rebase: static census (§11) | 2-3 h | 0 |
| RB-1 | vacated-range scan tool; shadow counter "household task stacks clean" on an EA world | 3-5 h | 2 game jobs |
| RB-1s | static pass before RB-1: field lists, route container, packed forms, scene model, lot geometry, managed census (§8.7.7). **Done 2026-11-26** | - | 0 |
| RB-2 | native permute + shift on a thin 8192 m world, no Sims; scan to zero unexplained hits; east-then-west identity | 6-10 h | 3-4 game jobs |
| RB-3 | managed typed walk, stack veto; one household on an empty window | 6-10 h | 2-3 game jobs |
| RB-4 | with paged lots, NPCs, routes in flight, save and load, the Apex cut | 10-20 h | 4-7 game jobs |
| RB-M | multi-tick mode (§8.8): every RB-2 / RB-3 pass as a cursor with a budget, the gate (clock bit `0x8`, own event), group L, closing sweep, `[Rebase] SliceMs`; one RB-4 job per mode | 2-4 h on top of RB-2 / RB-3 | +1-2 game jobs in RB-4 |

Files and repair (F0, MR-1..4): about 9-16 h. Freeze: 6-11 h after RG-3. Block: 5-8 h plus the docs/012 path.
Rebase: 27-48 h, after block mode loads an 8192 m world with paged lots.

## 10. Kill criteria

1. **F0:** EA's travel save cannot be run with one member left in the travel household and no usable variant
   exists -> §6.5 step 2; if the export also cannot be held unmerged -> the household crosses together.
2. **F0b:** a hold needs a saved field changed while held and the save hub cannot restore it around the save
   -> that state is not held; if it is aging, motives or alarms -> no left-behind Sim at all.
3. Any FZ-2 job: the fetched Sim differs from the Sim at leave in anything `SaveObject` writes, or a no-mod
   load does not show the Sim usable on the home lot -> never default on; fix or §6.5 step 3.
4. **MR-1:** `split` then `stitch` of a block does not give back the block byte for byte on heights, paint
   map, roads and lot table -> fix before any region file is trusted.
5. **MR-3:** a repair run changes the main world file, or moves terrain under a lot -> bug; the set is not
   stamped.
6. Switch mode load of a filled region over 90 s after S-1 (docs/012 O8 line) -> switch is a fallback only.
7. **BK-0:** C1 or C3 fails with no save-hub answer -> block saves are mod-only; Rodney decides (Q-A).
8. **RB-0:** object transforms have no single store reachable from the object manager, or finished paths hold
   chunk references that cannot be offset -> one more design round (rebuild that holder), then park.
   *RB-0 result (§8.7): not triggered. One store; graph references are relative.*
9. **RB-1:** household task stacks are clean in under 1% of sim ticks -> the veto never clears; the lag shim is
   costed, and if it is over 15 h the window mode parks with switch mode as the answer past 8192 m.
10. **RB-2:** unexplained hits of the vacated-range scan after two triage rounds, or east-then-west not
    identical -> stop until explained.
11. Slide stall over 1 s at the 99th percentile, or any household counter non-zero, or any script error within
    60 s of a slide -> not default on.
12. **RB-M:** a crash or hang between slices, `rebaseFinishOnSim` above 0, or a slid world that differs from
    the single-stall slide of the same start (memory compare of the shifted stores) -> sliced mode off,
    `SliceMs=0`.

## 11. First static check

**F0 (1-2 h, decompiled scripts, one agent; = s3 docs/361 S3 widened):**

1. The travel save for a **subset**: which calls of the departure path take the traveller list and which take
   the whole household (`StoreHouseholdBuffsForTravel`, `StoreOpportunitiesForTravel`, `StashHousehold`,
   `ExportHouseholdForTravel`, `MoveToPreviousTravelerHousehold`).
2. What the export changes in the world that is saved afterwards (decides U1).
3. The home copy during a trip: Sim object or description only; what `MergeTravelInformation` overwrites.
4. A switch that carries no Sim: what `ImportTravellingHousehold` does with an empty traveller list.
5. Members without a Sim object at a plain save load: any instantiate path besides fact 7.
6. An unmodded load of a save whose current world is a `UserCreated` world reached by travel.

### 11.1 F0 result (2026-11-26, static, Steam 1.67 script decompile; EA 1.69 not read)

Line numbers are of the local decompile. B = the Sim left behind in region R, A = the Sims that go on.

| # | Question | Finding | Source | Tag |
|---|---|---|---|---|
| 1 | Who is written at a departure | The three store steps act on household members **whose id is in the traveller list**. The export takes the **whole household** in both directions. At the arrival of a trip the imported members that are not travellers are removed and disposed, and counted as "left behind". At the end of a trip the previous-traveler move takes **every** member of the travel household and destroys its Sim object | `GameStates.StoreHouseholdBuffsForTravel` 1826, `StoreOpportunitiesForTravel` 1837, `StashHousehold` 1848, `SwitchWorlds` 1580-1690, `ImportTravellingHousehold` 2122-2148; `Bin.ExportHouseholdForTravel` (`Bin.cs` 98); `Household.MoveToPreviousTravelerHousehold` 3868 | [verified] |
| 2 | Merge back by id | At home every imported description is looked up by id and merged into the home copy (description merge, travel buffs, pregnancy, inventory import); a home copy without a Sim object is instantiated first. **A traveller id that is not in the import is a death:** `PostTravelingFixUp` removes that home copy from the household and disposes it. Members that are not travellers get EA's stay-at-home merge from their mini record: relationship values and states, family tree, age stage | `GameStates.ImportTravellingHousehold` 2192-2300, `PostTravelingFixUp` 2466-2475 and 2533-2555; `SimDescription.MergeTravelInformation` 7161 and 7273; `AgingState.MergeTravelInformation` 119 | [verified] |
| 3 | The home copy | The home world is saved with the travellers' Sim objects in it: before `SaveTravel` they are only reset, nothing destroys them. So the no-mod record has a Sim object and F0 item 5 is not needed for it. But the store step runs **before** that save, so the home copy is saved **with no buffs** (the travel-flagged ones sit in a list on the description) and with its opportunities stored | `SwitchWorlds` 1625-1646; `BuffManager.StoreBuffsForTravel` 1732; `OpportunityManager.StoreOpportunitiesForTravel` 5676 | [verified] order; the native save not read |
| 4 | A world saved with one household member left in it | Not with EA's path as it stands (row 1: the travel household is emptied). It works when B is **out of the travel household before the switch**: every step of row 1 walks the household or the traveller list, so none touches B, and the travel save then writes R with B's Sim object. EA has this state itself: an early-departure Sim is taken out of the household, kept as a Sim object with motives frozen and autonomy off, saved with the travel world, and adopted into the service-NPC household at load. That adoption is keyed on the trip's travel data, which a later trip replaces, so B needs a real household in R (not the previous-traveler one: EA merges the home copy **into** its members at the next arrival, which is the wrong direction) | `GameStates.PerformEarlyDepartureToHomeWorld.Run` 211-262, `CleanupEarlyDepatures` 1166; `Sim.OnLoad` 52000; `ImportTravellingHousehold` 2152-2166 | [verified] EA paths; "B survives save and load in a parking household" [inferred], RG-3 |
| 5 | A switch that carries no Sim | Fails: the departure reads the first traveller before the home save; with an empty list that throws, the handler swallows it, and the game goes on to the departure state **with no home save and no export**. So the fetch of §6.3 step 5 carries B's home copy as the EA traveller; at the arrival that imported copy is discarded (EA's own discard call for an imported twin) and R's B joins the travel household instead, with no merge | `SwitchWorlds` 1628-1632 and the handler at 1686; `ImportTravellingHousehold` 2152-2163 | [verified] failure; the fetch form [inferred], RG-3 |
| 6 | What the export changes before the save (F0 item 2) | For each traveller: **all buffs removed** (only travel-flagged ones kept on the description), opportunities stored and the import flag set, phone state stashed, the Sim reset. For the household: vacation alarms removed, tents moved to an inventory, the return event sent. The constructor that reads the household for the travel bin only builds the inventory list; the native store behind it is not read | rows 1 and 3; `GameStates.ReturnFromVacationWorld` 1399-1480; `HouseholdContents` constructor (`HouseholdContents.cs` 52) | [verified] script side |
| 7 | Aging list against the saved flag | The aging manager is not saved; its list is rebuilt at load from the saved flag bit, behind a guard field that is not saved either. `AgingManager.RemoveSimDescription` takes a member off the list and **does not touch the flag**. It does cancel the member's three age-transition alarms, whose handles are saved fields, so a hold either keeps the alarms (its own list removal) or puts the member back before every save and lets the daily pass arm them again. After every load EA puts the member back, so the hold is applied again at load | `AgingManager.cs` 25 (class), 1216-1256, 2216; `SimDescription.cs` 654-655, 939, 3657; `Sim.cs` 52186 | [verified]; that the daily pass arms the same alarms again [inferred, 1722-1740 read in part] |
| 8 | Alarms of an away member | EA has no hold for them in the travel code. The early-departure state freezes motives and autonomy only; alarms of a description are dropped only when it is disposed. The alarm hold of §6.3 is ours from start to end and stays with F0b | row 4; `SimDescription.Dispose` 3962 | [verified] absence in the travel code; the alarm manager not read |
| 9 | Must the household travel together | No. The boarding check tests each traveller alone (too young, pregnant, dying, jail, boarding school, transformed, ...) and that it belongs to the household; nothing asks for everyone. Young children left alone only get a sitter message. In the travel world EA lets a subset leave early, but only as the held state of row 4: the real return always takes the whole household plus the early leavers | `TravelUtil.FinalBoardingCall` 2575, `CheckForReasonsToFailTravel` 2334, `AssurePlayerThatBabiesAndToddlersAreFine` 2507, `GatherReturnHomeAttributes` 2176; `GameStates.ReturnFromVacationWorld` 1431-1439 | [verified]; the trip planner dialog itself not read |
| 10 | Q-B: refresh the home copy without EA's export | **Not at each save:** while R is loaded the main world's `.nhd` is a closed file; script has no write into another world's save [inferred, native save not read]. **At the switch into the main world, part of it is EA's own:** with B off the traveller list (row 2) the stay-at-home merge updates B's home copy from its mini record, which is rebuilt from R's B just before the export: relationship values and states, family tree, age stage. **U1b for the rest:** B stays in the exported household but off the traveller list. The store steps skip it (row 1), the return merge walks the import and not the traveller list, so the home copy gets B's description state and inventory at leave time. Price: B is reset once in R before the save, and B must leave the household between the export and the previous-traveler move, which are adjacent calls (one managed patch). Buffs, motives and the queue never cross | rows 1, 2, 6; `MiniSimDescription.AddMiniSims` 546 | [verified] parts; U1b as a whole [inferred], RG-3 |
| 11 | F0 item 6, first part | A user-made world has world type Base. So fact 5 does not apply in a region: aging is not forced off there and "is on vacation" is false. The freeze does not depend on it (a world that is not loaded does not run), but EA's vacation-only steps (member counts, the return test) do not fire in a region by themselves. The unmodded load of a save whose current world is a region is not traced | `GameUtils.GetWorldType` (`GameUtils.cs` 119) | [verified]; rest open |

**What the switch out of R with B staying has to do (replaces §6.3 step 1 where they differ):**

1. Before EA's switch: take B out of the travel household into a parking household of R, and take B's id off
   the traveller list (it has a public setter). Without the second step the main world deletes B's home copy
   (row 2). Without the first, B's Sim object is destroyed (row 1).
2. EA's switch then runs unchanged for A. R is saved with B live.
3. In the main world B's home copy is treated by EA as a member who stayed at home. The mod holds it (§6.3
   step 4). It has no buffs (row 3); EA's own call that loads the stored travel buffs can be run on it once.
4. Fetch: row 5. Coming home: B is a traveller of an ordinary EA return.

Side effects to carry into RG-3: the arrival disposes the imported non-travellers, which clears the
"instantiated" bit of the mini record by id and so also for a live B in R (set it again); B is counted as
"left behind" while it is in fact in R (household count one too high in R).

**Verdict.** Switch mode plus the freeze holds on the script side. No check forces the household to travel
together, the home copy exists with a Sim object, and the aging list can be changed with no saved change. The
fallback is not triggered. Open and not static: the parking household across save and load, the fetch form,
the two side effects (RG-3); the alarm hold (F0b); F0 item 6 second part; items 5 and the hold census F0b were
not done in this pass.

**F0b (same agent, 1-2 h):** every system that advances a description or a parked Sim object by the world clock
(aging list, alarms by owner, pregnancy, occupation and school absence, relationship update, bills by member
count), and for each whether it can be held without a saved change.
**Done 2026-11-26: §11.2.**

**RB-0 (2-3 h, REA on `TS3W.exe`, separate agent):** (1) the native store and write path of an object's
transform behind the `World` / `Objects` position calls, and what a write updates (scene node, physics shape,
footprint); (2) whether scene and physics nodes store absolute boxes; (3) the layout of a finished route
(points or chunk and waypoint references); (4) native camera, audio emitter and effect position stores;
(5) script fields that keep a position as two floats or packed.
**Done 2026-11-26 for items 1, 2 and part of 3 and 4: §8.7.** Item 5 and most
of §8.7.6 were closed by the RB-1 static pass (§8.7.7); its own open list is at the end of that section.

### 11.2 F0b result (2026-11-26, static, Steam 1.67 script decompile; EA 1.69 not read)

Scope: B's **home copy in the running main world**. That is the only place a hold is needed: R does not run
while B is frozen in it. s3 docs/361 §6.5 item 3 lists what EA itself stops per system; this section adds the
mechanics and the hold method. Line numbers are of the local decompile. H = the time the home copy was held.

**Reference for "exact".** No clock crosses a world switch: the travel data keeps only a note of the home time
(`GameStates.cs` 117, 1345), `SimClockUtils.OverrideStartTime` has no caller, and each world's clock goes on from
its own saved tick count (`SimClockUtils.cs` 70-83) [verified]. A vanilla traveller's home copy therefore wakes
at the tick it was saved at: every remaining time and every time of day is unchanged. Our main world ran for H,
so the hold has to give back both: **remaining times** (deadline + H) and **calendar phase** (a 9:00 alarm stays
a 9:00 alarm).

**Mechanics [verified]**

| # | Fact | Source |
|---|---|---|
| M1 | An alarm is an absolute tick deadline in three indexes of its manager: the queue, a map by handle and a map by owner object. Alarms added through a Sim object always go to the global manager; the description-owned sites call the global manager too | `AlarmManager.cs` 232-236, 302-322; `GameObject.cs` 7520-7545 |
| M2 | The save writes **the queue only** (persisted type, callback not empty). So an alarm taken off the queue is not saved, and an alarm that is only skipped at dispatch is saved with its old deadline | `AlarmManager.cs` 997-1009 |
| M3 | EA's own clock-jump fix moves overdue alarms forward without running them, repeating ones by whole periods. It runs on the lot managers at load, not on the global one | `AlarmManager.cs` 1012-1044, `SimClockUtils.cs` 78 |
| M4 | EA's shift call takes a float and converts it to ticks; a shift by H through it is not tick-exact | `AlarmManager.cs` 512-528 |
| M5 | **One pump** drives the Sim-object state: `Autonomy.Update` runs motives, buff and moodlet timeouts (counters in sim minutes), mood, skills, the career tick, short-term relationship context, opportunity timeouts, thought balloons, map tags, the heartbeat event and the wish refresh. Callers: the Sim's update task and, for Sims at low detail, the autonomy run itself | `Autonomy.cs` 990-1015, 1075; `SimUpdate.cs` 225; `BuffManager.cs` 1563-1600 |
| M6 | The pump's time step is "now minus a stored float stamp". The stamp in `Autonomy` is a **saved** field; the update task's own stamp is not saved | `Autonomy.cs` 39, 239, 992-998; `SimUpdate.cs` 35, 56, 112-115 |
| M7 | Aging is a counter on the description, raised once a day for every entry of the manager's list. Four alarm handles hang on the aging state; EA's cancel call clears three (not the graduation message) | `AgingManager.cs` 1682-1700, 2216-2228; `AgingState.cs` 54-60 |
| M8 | The script assemblies hold 386 `DateAndTime` fields in 220 files (25 static): stored times that are later compared with the clock (last talked, state started, hired, last waxed, opportunity timeout, cooldowns) | grep [measured], declarations on one line only |
| M9 | 1,360 alarm-creating calls; 541 name the manager and an owner: 159 pass no owner, 138 pass `this` of a helper object. The owner map therefore does not find every alarm of a Sim | grep [measured] |

**Census: what moves the home copy, and the hold**

Hold kinds: **L** = taken off a list that is not saved; **Q** = timers taken off the alarm queue (they stay in
the handle and owner maps) and put back with a new deadline; **P** = pause (a guard of ours in EA's loop);
**S** = a stored time moved by H at release.

| # | System | What moves it in the main world | Hold | At release | Saved change | Tag |
|---|---|---|---|---|---|---|
| 1 | Motives, buff and moodlet timeouts, mood, skill tick (decay included), career tick, short-term context, opportunity timeout test, wish refresh, heartbeat | the pump (M5) | **P**: the pump does not run for a held Sim. Both callers are covered by one guard at its head; the park's stopped task alone misses the low-detail caller | **S** on the pump stamp (M6), new stamp for the update task | none if the stamp is moved before every save (below) | [verified] mechanics; exact to the resolution of EA's float stamp |
| 2 | Alarms owned by the Sim object: sickness, trait idles, celebrity, occult, lottery check, wake-up, hourly pregnancy | global alarm manager | **Q** by the owner map | rule R | none if released before the save | [verified] index; per-alarm reading not done (rule R instead) |
| 3 | Alarms owned by the description: the aging alarms (M7), work-day alarms, go-to-work push, demotion warning, pension, tour return, job spawn of active careers | global alarm manager (`Career.cs` 4206, 4322-4369; `Occupation.cs` 1293, 3364, 3413, 3871; `School.cs` 1361; `CareerManager.cs` 1102; `SimDescription.cs` 5316) | **Q** by the owner map | rule R | same | [verified] sites |
| 4 | Per-Sim alarms with no owner or a helper-object owner: graduation and field trip (`School.cs` 1397, 2034, 2451), performance and singer careers, gigs, bartending, the mermaid dry-out alarm (`OccultMermaid.cs` 2049), anniversaries | global alarm manager | **Q**, found by the callback's target object and a per-class link from it to the description | rule R | same | H1 closed in §11.3: 13 per-Sim timers in 6 classes, 2 static lists, the rest are global passes (H2) [verified sites] |
| 5 | Aging | the daily pass over the list (M7) | **L**: the aging state leaves the list directly. EA's remove call is not used, it cancels three alarms; the four alarms are held by row 3 | back on the list; the three transition alarms are cancelled with EA's call and the next daily pass arms them again at its own hours (EA does the same when the time left is outside 0-24 h, `AgingManager.cs` 1722-1727) | none (F0 row 7) | [verified]; an elder's death hour is drawn again |
| 6 | Pregnancy | hourly alarm on the Sim object (`Pregnancy.cs` 1776-1840) | none needed on the home copy: a pregnant Sim is refused at boarding (F0 row 9), and a pregnancy begun in R reaches the home copy only through EA's merge at the return | - | - | [verified] gate; a pregnancy in R is R's state |
| 7 | Job and school attendance | work-day alarms of row 3 (weekly, not persisted), the career tick of row 1 | rows 1 and 3. No alarm runs, so no day is marked as skipped (`Career.cs` 2910-2934). EA's paid days off are not used: they are saved | rule R moves the weekly alarms by whole weeks | none | [verified] sites; [inferred] nothing else counts an absence |
| 8 | Relationship decay | **not `Relationship.UpdateRelationship` (no such method).** One daily pass, `Relationship.DecayAll` (`Relationship.cs` 1142-1182), from a global alarm with no owner (`SocialComponent.cs` 2381). The same loop draws "learn about each other" for household pairs and decays romance visibility | **P**: the pass skips a pair with a held member, the way it skips a boarding-school pupil in the same loop (1170) | **S** on the pair's stored times (state started, last talked, ...) | none | [verified] loop; the patch [inferred] |
| 9 | Daily and timed passes over the active household's members | 160 sites in 76 files walk the active household's Sims or descriptions [measured]. Read so far: reputation tracking (`RomanceVisibilityState.cs` 1223), snub (`SnubManager.cs` 128), police curfew (`Police.cs` 215), zombie pick (`LunarCycleManager.cs` 131) | **P** per clock-driven site, or the home copy leaves the member lists while held | - | none with **P** | H2 closed in §11.3: 170 sites read, one guard in the member-list builder covers 85 of the 106 that need a skip |
| 10 | Stored times (M8) | nothing moves them, but H later looks like elapsed time: hair grows back (`SimUpdate.cs` 209-222), opportunities time out, cooldowns end, "days in this job" grow | - | **S**: every stored time on the description, the Sim object and their managers moves by H; pair objects by the rule of row 8 | none if moved before every save | H3 closed in §11.3: 141 fields and stamps (99 shift, 14 pair, 28 no shift); a per-field list, not a blanket pass |
| 11 | Bills, family funds | weekly alarm on the mailbox (`Mailbox.cs` 2380, 2570) | **none, as designed.** The bill is a share of the household's object worth plus unpaid bills and vacation homes; **no member count**. Members are walked only for the "no bills" trait, where B counts like any member at home. B's own income (wages, pension, royalties) stops with rows 1 and 3 | - | - | [verified] |
| 12 | Event listeners | passive: a listener runs only when an event is sent (`EventTracker.cs` 17, 59-100). Keyed by event and actor object; 320 add sites. Listeners keyed on B run only for events with B as actor, and with rows 1-5 held nothing sends one | none | - | - | [verified] dispatch. **Hole H4**: listeners with no actor key that belong to B's wish, opportunity and lifetime-wish objects still hear the other Sims' events (funds reached, a birth, a death). Not clock-driven; counted in FZ-2 (`frozenListenerRan`). H4 closed in §11.3: 6 listener kinds can change B; one dispatch guard |
| 13 | Story progression | EA: `StoryProgressionService` (`OnTimer`, `DoOneDayOfActions`) works on NPC households only (s3 docs/324 §4). Its after-travel catch-up and the batch aging of other worlds' mini records run only for vacation and university worlds (`InWorldState.cs` 247-254; `MiniSimDescription.cs` 731; `AgingManager.cs` 1670-1706), so neither touches B or a region | none | - | - | [verified] |
| 14 | NRaas (read in §11.3, names and behaviour only) | StoryProgression managers `ManagerSim`, `ManagerCareer`, `ManagerPregnancy`, `ManagerRomance`, `ManagerSkill`, `ManagerMoney`, `ManagerHousehold`, `ManagerSituation`, `ManagerDeath`, `ManagerLot`; Overwatch `StuckCheck`, `ResetCheck`, `RecoverMissingSims`, `CleanupAging` (at load); ErrorTrap's load check | the far-Sim guard rules of s3 docs/324 §4; the aging hold is applied again after every load | - | - | [inferred], compat item of FZ-2 |

**Rule R (release of a held alarm; deadlines are 64-bit ticks, written directly, M4).**

1. Repeating with a period of whole days or weeks: forward by whole periods until it lies in the future, not run
   (EA's arithmetic of M3). Keeps the hour and the weekday.
2. Other repeating alarms and one-shot alarms: deadline + H. Keeps the remaining time.
3. One-shot alarms set to an hour of day: + H rounded up to whole days. They cannot be told from rule 2 by the
   timer record. **Hole H5**: 20 calls of the non-repeating day alarm [measured] plus the sites that compute an
   hour themselves (opportunity call `Sim.cs` 58428, the aging messages of row 5) need a list. Closed in §11.3:
   told apart by the callback method from a closed list of 13 sites.

**Does the hold survive a save and a load?**

- *Main world (the home copy).* Exact only in this form: **every hold is released before the native save and
  applied again after it** (the save hub, s3 docs/353), and applied again after a load. Reasons: M2 (a timer off
  the queue is not written), M6 (a stale pump stamp is written and gives a no-mod load one step of H minutes),
  and EA's own park calls are saved state (s3 docs/361 §6.5). The save then holds a plain Sim with the remaining
  times it had when it left home, which is also the right no-mod record. H starts at zero again after each
  save, so nothing about the hold is stored, in the save or in the placement file. After a load EA puts the
  member back on the aging list (`Sim.cs` 52186), so the hold starts from the load. [verified] parts; the scheme
  [inferred], FZ-2.
- *Region R (F0's open item, the parking household).* On the script side nothing removes or changes B: the load
  fix-up walks every household, keeps its members and sets the mini record's "instantiated" bit again for all but
  the previous-traveler household (`SimDescription.cs` 3125-3145), which also repairs F0's first side effect at
  the load; only loaded descriptions that are in **no** household are disposed (2891-2920), so the parking
  household must be a real entry of the household list; `Sim.OnLoad` has no destroy path for a Sim of an ordinary
  household (`Sim.cs` 52000-52200, scanned); the one pass that disposes a household without a teen or older runs
  from Edit Town only (`Household.cs` 2004, `EditTownState.cs` 52). R's clock and alarms go on from R's saved
  ticks. So B is what EA's save and load make of any resident Sim, with nothing of ours in the file.
  [verified] script side; the native save and the game run stay with RG-3.

**Fetch form (RG-3).** Through EA's travel import, with one managed branch. EA's switch runs with B's home copy
as the traveller (a switch with no traveller fails, F0 row 5). In the arrival loop (`GameStates.cs` 2122-2166),
for an imported id that has a Sim in R's parking household: the imported twin is dropped with the two calls EA
uses in its previous-traveler branch, R's B moves from the parking household into the travel household with the
silent add (no draws, s3 V-631-4) and joins the result list. No merge, no Sim import, no travel buffs. Our own
path is not needed and not possible: the switch and both saves are EA's. **Correction to §6.3 step 6:** the hold
on the home copy ends before the home save of the *fetch* departure, not "just before the merge": after that
save the main world is a file and frozen natively. [inferred], RG-3.

**Verdict.** F0b passes with conditions. Every clock-driven system has a hold with no saved change, and bills
need none. The design line "alarms shifted at release" is not enough by itself: the pump stamp (M6), stored
times (H3) and the passes over the household (H2) advance the home copy without any alarm of its own. Open
lists before FZ-1 is built: H1 (about 25 sites), H2 (160 sites to sort), H3 (about 75 fields), H5 (20 calls and the hand-computed
sites); each is one static pass of about 1 h. H4 and row 14 are measured in FZ-2. No kill criterion is met.
**Update (§11.3):** all five lists are closed statically; FZ-1 can be built from the hold table there.

### 11.3 F0b holes closed (2026-11-26, static, Steam 1.67 script decompile; EA 1.69 not read)

Line numbers are of the local decompile. Each site was read in its body (about 6-20 lines); callees deeper than
one level were not followed. Two of the five lists were sorted by helper agents and spot-checked by hand
(`Household.cs` 103-118, `BuffInstance.cs` 61/138, `SimUpdate.cs` 56). Grep counts are single-line matches.

**Hold methods used below.** **Q-o** = timers found in the owner map under an owner of B's set; **Q-h** =
timers found by a handle field on B's objects; **Q-t** = timers found by the callback's target object (no
handle kept anywhere); **L-s** = B dropped from a static list (statics are never saved, so a vanilla
traveller's home copy loses the entry at the save and load: dropping it is the vanilla result); **P-a** = one
guard in the member-list builder; **P-d** = a guard at one site; **P-l** = the listener dispatch guard;
**S** = a stored time moved at release; R1-R3 = rule R items.

**B's owner set for Q-o [verified owner classes, `IAlarmOwner` implementers]:** the Sim, the description, its
occupation when that is a `PerformanceCareer` (`PerformanceCareer.cs` 37), the occupation's `Gig` and
`GhostHunterJob` objects (`Gig.cs` 15, `GhostHunter.cs` 34), and the `AttractionNPCBehaviorController` of each
of B's relationships (`Relationship.cs` 2111). The other 15 owner classes are lot, venue, situation, service or
object owners.

#### H1: per-Sim alarms with no owner or a helper owner

297 alarm calls end in a `null` or `this` owner [measured]. Read one by one in the Sim-side folders (careers,
active careers, skills, actor systems, CAS, socializing, child and teen, pets, rewards, services); the rest are
world, lot, venue and situation alarms.

| Site | What | Hold | Release | Tag |
|---|---|---|---|---|
| `School.cs` 1397 | field trip, static callback over a static list of descriptions (filled 1593-1599), delete-on-reset | **L-s** | - | [verified] site; vanilla match [inferred] |
| `School.cs` 2034, 2451 | graduation message and forced graduation, static callbacks over the static map of graduating Sims (2427-2470) | **L-s** | - | same |
| `School.cs` 2264 | university enrolment tutorial, only when selectable | none (no Sim state) | - | [verified] |
| `OccultMermaid.cs` 2049 | dry-out buff alarm, handle on B's mermaid object (1115) | **Q-h** | R2 | [verified] |
| `PerformanceCareer.cs` 1968, 1969, 1971, 1972, 1973 | gig notice, reminder, late notice, push to gig, force start; owner = the career; one-shot day alarms | **Q-o** | R3, the gig's start date with them | [verified] |
| `PerformanceCareer.cs` 3123 | steady-gig notice, no owner, handle on the notifier helper | **Q-h** | R3 | [verified] |
| `Gig.cs` 81 | audience pull, owner = the gig, hours computed from the gig's start date | **Q-o** | with the gig's start date (R3) | [verified] |
| `SingerCareer.cs` 137 | singagram spawn, no owner, no handle; the spawner picks a singer from the active household (`SingerCareer.cs` 113, `SingagramSpawner.cs` 29) | **Q-t** (spawner whose spec names B's occupation) and **P-a** at the pick | R3 | [verified] |
| `Astronomer.cs` 339 | Simulon V cooldown, no owner, handle on B's career, instance callback (331) | **Q-h** | R2 | [verified] |
| `GhostHunter.cs` 927 | consistency check of a running job, owner = the job | none on the home copy (no job runs while held); **Q-o** if one is present | R2 | [inferred] |
| `AttractionNPCBehaviorController.cs` 128, 179, 217 | an attracted NPC's date, gift and love letter for B; owner = the controller on the pair | **Q-o** through B's relationships | R3 | [verified] |
| `Household.cs` 3566 | parents' free vacation trigger, household-owned; picks parents | **P-a**/**P-d** at the pick (H2) | - | [inferred] |
| `Household.cs` 3950, 4001, 4014-4107 | vacation and university household alarms (trip days, report card) | none in the main world | - | [verified] |
| `PhoneService.cs` 256 | phone call timeout record | none: a hidden B's phone takes no call | - | [inferred] |
| `DaycareWorkdaySituation.cs` 299, `DaycareTransportSituation.cs` 194/337, `AcademicSituationBase.cs` 119/199, `TutorSkillInteraction.cs` 154, `AgingManager.cs` 1875 | situation or interaction scoped, or mini records only | none | - | [verified] |
| Global passes: `WeddingAnniversary.cs` 39, `Anniversary.cs` 37, `Autonomy.cs` 677/716, `SocialComponent.cs` 2381, `RomanceVisibilityState.cs` 1211, `SnubManager.cs` 119, `PlayDateManager.cs` 110-129, `CarpoolManager.cs` 525/583, `RoommateManager.cs` 503, `LunarCycleManager.cs` 91-138, `Sim.cs` 53188-53200 (curfews), `SimUpdate.cs` 187 | not per-Sim timers; what they do to members is H2 | **P-a**/**P-d** (H2) | - | [verified] sites |

Sim-owned and description-owned timers that compute an hour themselves (`LawEnforcement.cs` 595 beeper,
`Sim.cs` 58428 opportunity call) stay with rows 2-3 (Q by owner) and take R3. Per-Sim total: **13 timers in 6
classes** need Q-h, Q-o or Q-t beyond rows 2-3.

#### H2: walks over the active household's members

170 sites: 148 `foreach` walks over `Sims`, `AllActors`, `SimDescriptions`, `AllSimDescriptions` in 80 files,
plus 22 uses that pick or act on a member [measured; the 160/76 of M-022-1 was a narrower expression]. By
trigger: 27 alarm, 13 event, 18 interaction, 35 UI, 13 load or travel, 64 other (queries, situation steps,
schedulers). Verdict per site: **82 need a skip, 24 need a skip on a player action, 6 already exclude B, 58
need none** (read-only, UI, or need a live Sim on a lot; map tags counted as cosmetic).

- **One guard covers most of them [verified]:** `Household.Members.GetActorsOfType` (`Household.cs` 108-118)
  builds every `Sims`, `AllActors` and `Pets` list and keeps only members with a Sim object. EA's own away
  states (boarding school, SimPort tour) leave the list this way already. A "not held" test there covers **85
  of the 106** sites that need a skip. It also hides B from interaction pickers, which is what "away" means.
- **21 description-list sites need their own guard (P-d)**, because `SimDescriptions` and
  `AllSimDescriptions` return the raw lists (`Household.cs` 925-927): `GameStates.cs` 2465, `AlienUtils.cs`
  1207 (daily), `Household.cs` 336 and 3993 (daily), `MaintenanceComponent.cs` 225, `Passport.cs` 1063,
  `LifeEventRewards.cs` 49, `ImprovedProtestSituation.cs` 1263/1273/1294/1304, `NpcParty.cs` 1208/1506,
  `PromSituation.cs` 701/1182, `RomanceVisibilityState.cs` 1234 (daily), `FutureDescendantService.cs` 1292, and
  three player-action sites. `Household.cs` 336 and `PromSituation.cs` 1182 test for a Sim object, which does
  not exclude a hidden B.
- **Clock-driven sites that need a skip (24):** `SingagramSpawner.cs` 29, `Stylist.cs` 2086, `AlienUtils.cs`
  1207, `Household.cs` 336/3993, `PlayDateManager.cs` 156, `SnubManager.cs` 135, `ResortManager.cs` 2545,
  `Lot.cs` 193/218/244, `LotManager.cs` 707, `Mailbox.cs` 2556/2581/2680/2705, `SeasonalLotMarker.cs` 1118,
  `HolidayManager.cs` 363, `SeasonsManager.cs` 2988, `AlienAbductionSituation.cs` 69, `PromSituation.cs` 701,
  `RomanceVisibilityState.cs` 1234, `MeteorShower.cs` 684, `NpcParty.cs` 2259. Seven of them pick one member at
  random or first, so a held B also shifts the draw.
- **Already excluded (6):** the traveller-id test (`GameStates.cs` 2494) and the passport tests
  (`Passport.cs` 960/1018/1029/1042, `PassportModel.cs` 97).
- Note: `ImprovedProtestSituation.cs` 1263/1294/1304 read the Sim object with no null test; a hold that
  destroyed B's Sim object instead of hiding it would throw there.

#### H3: stored times on B's objects

141 fields and stamps in scope (the Sim, the description, autonomy, the update task, buffs, motives,
occupations, skills, opportunities, wishes, traits, pregnancy, occults, aging, celebrity, relationships):
**99 need +H at release (S), 14 sit on pair objects (row 8 rule), 28 need nothing** [verified per field by
use: `ElapsedTime` against it, now minus it, or a deadline compared with now].

- **Float and tick stamps (14, all S):** the update task's stamp (`SimUpdate.cs` 56, **not saved**: unshifted,
  the whole of H reaches B as one update step), the pump stamp (`Autonomy.cs` 39), each buff's start tick read
  through its hours-active (`BuffInstance.cs` 61, 138; the home copy has no buffs, V-631-8), room and
  inside/outside arrival and last player-command times on the Sim, two look-at stamps, the trait display stamp,
  homework cheat check, skill influence stamp, the wish manager's last update, the university UI stamp, and two
  tick deadlines (social networking post wait, gasping-for-air idle).
- **A blanket reflection pass over saved `DateAndTime` fields is not exact:** it misses the unsaved stamps and
  shifts four fields that must stay: the midlife-crisis day-of-week gate (`MidlifeCrisisManager.cs` 64; a shift
  skips or repeats a daily step), the passport return date and an opportunity's display date (shown only), and
  the history node time (export only). So **S is a per-field list** (the TSV of this pass, kept local).
- **Whole days only:** the level-start time of the occupation and the private-eye job day also test the same
  day or hour; they are exact only when moved by whole days, so they move with R3, not R2.
- **Tied to the world:** opportunity start and timeout and a job spec's start time are dates of world events;
  they move together with their R3 alarms.
- **Not settled:** whether two struct records (celebrity reaction record, punishment deviant-behaviour
  instance) are saved; about 60 fields inside interactions, tones and situations are out of scope on the
  assumption that B's queue is empty after the home copy's reset (V-631-8).

#### H4: listeners with no actor key

Events are looked up first under their actor key, then under key 0 (`EventTracker.cs` 77-100); the two-argument
add puts a listener under key 0 (176-178). 153 two-argument add sites [measured] plus object-listener adds.
Read the ones whose handler belongs to B's objects:

| Listener | Changes a held B? | Hold | Tag |
|---|---|---|---|
| Third-party wishes: `ActiveDreamNode.cs` 738-740 registers with no actor when the wish can be satisfied by another Sim | **yes**: the wish is fulfilled for B (points, mood) | **P-l** | [verified] |
| Werewolf moon rise (`OccultWerewolf.cs` 1207, handler 1337) | **yes**: arms a full-moon alarm on B | **P-l** | [verified] |
| Fairy moon rise (`OccultFairy.cs` 2260, 2379), permanent-zombie moon rise (`BuffPermaZombie.cs` 52, 65) | **yes**: removes a buff from B on a new moon | **P-l** | [verified] |
| Robot conversation end (`OccultRobot.cs` 201/271, handler 641) | **yes**: any Sim leaving a conversation cancels B's chat timeout alarm (no actor test) | **P-l** | [verified] |
| Missed job (`PerformanceCareer.cs` 2027, handler 3128) | **yes**: any missed job counts against B's steady gig (no actor test) | **P-l** | [verified] |
| Opportunity target died or disposed, Sim instantiated (`Opportunity.cs` 1627-1636, 1715); wish subject destroyed, child taken by the social worker (`DreamsAndPromisesManager.cs` 717-719, 3112-3114) | yes, as integrity: a dead or deleted target ends B's opportunity or wish | **let run**: skipping leaves a reference to a dead object | [verified] handlers; the choice [inferred] |
| Wish retest (`DreamsAndPromisesManager.cs` 720) | sets a flag the pump reads; the pump is held | none | [verified] |
| Occupation task (`Occupation.cs` 1613), health inside/outside (`HealthManager.cs` 286), missed work and school (`Punishment.cs` 1177, `SleepDreamManager.cs` 223), mean social and nemesis/romance (`InnerBeauty.cs` 78, `BuffImminentNemesis.cs` 41) | no: the handler acts on the event's actor or tests B as actor | none | [verified] |
| Sim selected (UI models), rewards, life-event rewards, scavenger and deep-snow age-up | no B state | none | [verified] |

**P-l** is one guard in the dispatch loop (`EventTracker.cs` 93): skip a listener whose delegate target is one of
B's objects (occult, occupation, buff, a wish node owned by B), except the integrity event ids of the table. The
per-class link from delegate target to description is the same as H1's Q-t. Completeness of the class list
[inferred]; FZ-2 keeps `frozenListenerRan`.

#### H5: one-shot hour-of-day alarms

The timer record keeps deadline, callback, repeat bit, repeat length, unit, handle, type and owner, and **no
name** (`AlarmManager.cs` 20-60, 140-157). A one-shot from the plain add and one from the non-repeating day
add are the same record (repeat off, length 0, unit seconds); a day add over several weekdays puts several
timers under one handle (422-446), a single day one. **So the timer cannot tell; the callback method can** [verified]:
the hold looks up `CallBack.Method` (declaring type and name) in a closed list.

- The 20 non-repeating day calls: **10 concern B** (`PerformanceCareer.cs` 1968, 1969, 1971, 1972, 1973, 3123;
  `SingerCareer.cs` 137; `AttractionNPCBehaviorController.cs` 128, 179, 217); 10 are world-level and not held
  (`ResortManager.cs` 2595, `Lot.cs` 185, `OrientationSituation.cs` 291, `PromSituation.cs` 721-725 (4),
  `KissingBooth.cs` 476, `CityHall.cs` 1280/1282).
- Hand-computed hours on B: `LawEnforcement.cs` 595, `Sim.cs` 58428, `Gig.cs` 81. The graduation alarms are
  L-s; the aging alarms are cancelled and re-armed by row 5; `BoardingSchool.cs` 396, the university annex and
  vacation household alarms do not run on a home copy in the main world.
- **Re-add rule R3 [inferred]:** deadline + H rounded up to whole days; every stored date tied to the alarm (a
  gig's start, an opportunity's start and timeout, a job spec's start) moves by the same whole days, so the pair
  stays consistent. A new site added by a later patch is not caught by the list; FZ-2 logs any held one-shot
  timer whose callback is not on it (rule R2 is then used).

#### NRaas (source read for behaviour; names only)

| Mod part | What it would do to a held B | Our side | Tag |
|---|---|---|---|
| StoryProgression `ManagerSim`, `ManagerCareer`, `ManagerPregnancy`, `ManagerRomance`, `ManagerSkill`, `ManagerMoney` | Scenarios go through the base manager's allow test, which refuses a selectable active-household Sim (with the "progress active NPCs" option, only selectable ones). A held B stays a selectable member, so it is refused. Exceptions: scenarios that allow active Sims (active-career push, job-performance change), pair scenarios with an active target (romance, pregnancy partner, prank target option); `ManagerMoney` acts on household funds only | keep B selectable while held (never mark it away or unselectable); the P-a guard hides B from the actor lists the push walks; pair targets drawn from descriptions are not covered: **stand down** (no leave-behind offered) while StoryProgression's active-target scenarios are on, until FZ-2 shows none reaches a held B | [inferred] from source |
| Overwatch `StuckCheck` | walks instantiated Sims in the world with a proxy and **not selectable**; resets on route failure (post-plan callback) or a day without moving | none needed: B is selectable and does not route | [inferred] from source |
| Overwatch `ResetCheck` | its aging test returns early for the active household | none | [inferred] from source |
| Overwatch `CleanupAging` (load) | takes every description off the aging list and puts back those with aging on; drops dangling age-up timers | undoes the row 5 hold at load; our re-apply after load runs after Overwatch's load-up (same as EA's own re-add, `Sim.cs` 52186) | [inferred] from source |
| ErrorTrap load check, `RecoverMissingSims`, other StoryProgression managers | not read | FZ-2 compat item | open |

#### Hold table (FZ-1 build list)

| Site (group) | Method | Tag |
|---|---|---|
| `Autonomy.Update` head (row 1) | P, S on the pump stamp, new update-task stamp | [verified] mechanics |
| Sim- and description-owned timers (rows 2-3) | Q by owner map, R1/R2/R3 by callback list | [verified] index |
| 13 per-Sim timers of H1 | Q-o / Q-h / Q-t as in the H1 table | [verified] sites |
| School field trip and graduation lists | L-s | [verified] sites, vanilla match [inferred] |
| Aging list (row 5) | L, re-applied after load (EA and Overwatch re-add) | [verified] / [inferred] |
| Relationship decay pass (row 8) | P, S on pair times | [verified] loop |
| `Household.Members.GetActorsOfType` | P-a (85 sites) | [verified] predicate |
| 21 description-list sites of H2 | P-d each | [verified] sites |
| 99 stored times and stamps of H3 (14 of them float or tick stamps); 14 pair fields | S by list (whole days where H3 says so); pair by row 8 | [verified] uses |
| Listener dispatch (`EventTracker.cs` 93) | P-l with integrity ids let through | [verified] sites; class list [inferred] |
| One-shot hour-of-day callbacks (13) | R3 with their tied dates | list [verified]; rule [inferred] |
| NRaas StoryProgression active-target scenarios | stand down | [inferred] |

Every hold is still released before each native save and applied again after it (§11.2). **Still unknown:**
the persistence of two struct records (H3), the ErrorTrap load check and the other StoryProgression managers,
deeper callees of the H2 sites, and EA 1.69.

### 11.4 FZ-1 build (2026-11-26, built and self-checked offline, no game run)

Built in the Atlas script mod (`mods/atlas/src/Freeze.cs`, `FreezeCore.cs`, `FreezeSwap.cs`, the shared
`SaveBracket.cs`) and the asi (`native/atlas/freeze.cpp`), behind `atlas.ini [Regions] FreezeLeftBehind=0` (default
off: the asi registers no call, the script half swaps no method and refuses every command). `Verbose=0` in the same
section. Version 0.1.1-fz1 (after the rule review of 0.1.0). The game test is s3 queue `atlas-frozen-sim-1126`
(branch `feature/atlas-frozen-sim-1126` there), not run.

**Managed hooks.** The method swap of s3 ts3fixes (`Fixes.Patch` / `SwapMethod`), ported with its refusals (compiled
method, signature, inlined shapes, body-less method, same hook twice). A method ts3fixes also swaps chains (ours on top
or below, either order). Safe only while no hooked method yields (a saved task frame would resume in the other body);
every hook here is a non-yielding body. Applied in `Atlas.Instantiator`'s static constructor at tuning time, before the
game compiles the methods; a refused swap is one `atlas:freeze hook-refused` line and that guard stays out. 21 swaps,
plus the two of the shared save bracket. NRaas StoryProgression loaded: nothing is swapped at all.

| Hold table row (§11.3) | Built as | Notes |
|---|---|---|
| `Autonomy.Update` head | swap: returns at once for a held Sim, never for the selected Sim (checked live) | both callers; the update task itself still runs (SimUpdate, look-ats) |
| timers of rows 2-3 and H1 | global queue scan at the hold: every timer whose owner or callback target is owned by the Sim leaves the queue only | owner only: the Sim or description itself, an owner field (`Occupation.OwnerDescription`, `AgingState.SimDescription`, `Opportunity.Actor`, `mOwner`, `mSim`, a closure's `this`, ...) or an owned occupation / occult, depth 3. A second-party field (Boss, coworkers, `SimDescriptionA/B`, targets) never links: B's career with Boss = A stays live. Release: rule R by `FreezeCore.NewDeadline`; a timer EA cancelled meanwhile is dropped |
| H5 callbacks | closed list of 13 `Type.Method` names, R3 | a one-shot not on the list gets R2 and is counted (`one-shot R2`, the FZ-2 watch item) |
| aging list | the aging state leaves the list; back at its index at release, no cancel (its alarms are held timers and come back by rule R) | re-applied 1 sim-minute after a load and by an hourly check (counts `aging re-added`); the check snapshot includes the aging alarms |
| School lists | the Sim is dropped from the field-trip list and the graduation map | permanent (vanilla result) |
| relationship decay | swap of `Relationship.DecayAll`: the held Sims' rows emptied (same slot) and their pairs out of the partners' rows for the pass, put back after | slot order: a pair goes back at the end of the partner's row (enumeration order changes, values do not) |
| `GetActorsOfType` | swap: held Sims removed from the result | a hook error counts and returns the original result |
| 21 description-list sites | 16 read-only method swaps: the method runs with held Sims out of their household's three lists, put back at their index | `PostTravelingFixUp` writes and disposes descriptions: left out (travel goes through the save and export brackets). Not put back when the call moved the Sim to another household (`unhide-skip`). The 3 player-action sites are not named in §11.3: not covered |
| listener dispatch | swap of `EventListener.DoesEventApply`: false for a listener whose delegate target (or the listener) is owned by a held Sim | integrity ids let through: object disposed, description disposed, Sim died, Sim instantiated, child taken by the social worker, wish subject destroyed, wish retest; a hook error falls through to the original |
| 99 stored times | 96 by list (`FreezeCore.kFields`, 7 of them whole days) + 14 pair fields | 3 not moved: `SkillManager.mLastInfluenceEffectTime` is a real-time stopwatch value, the two household field-trip dates are shared with members who were not held |
| save, export | the shared `SaveBracket` (order 20) around `LoadSaveManager.SaveGame` / `SaveTravel`, and a swap of `DownloadContent.ExportHousehold` (X1): release every hold before, hold again after | a failure in the release never stops the save; the check context survives the bracket (segments) |
| selected Sim | `kEventSimSelected` and the hourly check: a held Sim that becomes selected is released (with its check) | the pump guard also passes the selected Sim through |
| NRaas StoryProgression | any `NRaasStoryProgression*` assembly loaded: no swaps, every hold refused | conservative: the scenario options are not read |

**Release.** Every timer and every step (alarms, aging, fields) has its own try. A Sim whose timers or aging state did
not all go back stays on a release-pending list (a new hold is refused) and the hourly check retries the rest; the
release line then says `RESULT FAIL ... failed steps N (pending ...)`. Field errors are counted, not retried (a retry
would move the fields that did move twice).

**Change against §11.3 found while building.** A stamp is moved at release only when it still has its hold-time
value. The update task keeps running for a held Sim object (only the pump is held), so `SimUpdate.mLastTime` and the
look-at stamps stay current; moving them by H would put them H in the future. The release line counts these as
"written while held". [verified in `SimUpdate.Simulate`'s use of its stamp; inferred that nothing else writes a listed
stamp of a held Sim, which the check would show]

**Load.** The Sims held at a quit are held again 1 sim-minute after the next load only if it is the same save file and
world (`GameStates.LoadFileName` + world file); another load clears the list (`load-rehold cleared`).

**Debug command and check.** `Atlas.Freeze.Command("hold <auto|id|first name> <hours>")` holds, takes a snapshot
(motives, buffs, age and aging counter, relationship values and STC, occupation primitives, the held timers including
the aging state's, every listed stamp) and releases after that many sim-hours; the release compares the snapshot moved
through every hold segment by the same rules with the Sim as it is: `atlas:freeze check PASS|FAIL`. `watch` is the
control arm (snapshot without a hold, must differ). `release`, `status`; `Atlas.Freeze.State()` for the harness.

**Self-check.** Offline `node tools/selftest/freeze/run.ts`: 440 checks (rules R1-R3, the shift and the pump's
elapsed time under float rounding, the field list row by row against the local static-pass TSV, the P-d hide and its
ownership skip, the owner walk (B's career with Boss = A stays live, relationships never link, a gig of A's career
links), the decay pull-out, the log limiter). In game at boot: list size, two rule vectors, the game's tick units, the
integrity event names, the alarm manager layout.

**Native registration.** `freeze.cpp` registers its two calls from a thread that polls for the script host every 5 ms.
If the script half asks first, its call throws, `Boot()` catches it and the feature stays off for the session (Mono may
keep the failed lookup): nothing is swapped, and the queue's required startup line fails the job.

**To-do for s3.** AutShadow (ts3fixes) needs an allow-list entry for `Autonomy.Update` (swapped here) before AutShadow
ships ON.

**Gaps.** The held Sim object is not hidden and its autonomy search and interaction queue still run (the park is not
part of FZ-1; the test turns household autonomy off). A held Sim can still be the target of other Sims' socials. Timers
whose only link to the Sim is a captured local of a closure or a second-party field stay live (owner rule; the check
shows any that matter). Struct records inside dictionaries are not written back (the two "unsure" records of H3). The 3
unnamed player-action description sites. Load re-apply covers an in-session reload of the same save only (the placement
file that names the held Sims after a cold load is RG-3's). EA 1.69 not checked.

**Update 2026-11-26 (docs/042, built, not run):** the frozen park closes the first gap (hidden by `HiddenFlags.Model`,
queue inserts refused, EA's low-LOD skip of the update body, autonomy counter, decay off, pie menu off; `[Regions]
FrozenPark`), and the placement file with its cold-load re-apply closes the reload gap (`[Regions] Placement`). The
rest of RG-3 (parking household in R, fetch branch) waits for the region switch (docs/039 §3).

## 12. Open

| # | Question | Who |
|---|---|---|
| Q-A | Block and window mode: a save made while a household Sim stands outside the main world cannot be shown correctly by an unmodded game unless C2 passes. Accept "this save needs the mod" for that case, or keep such sets on switch mode? | Rodney, after BK-0 |
| Q-B | §6.3 step 2: without the mod the left-behind Sim is as it was when it left **home**. Enough, or is U1 wanted (state at the moment it was left behind) at the price of F0 item 2? **F0 (§11.1 row 10):** a refresh at each save is not possible (the main world's `.nhd` is not loaded while the region runs); a refresh at the switch is: EA's own part comes free, U1b adds skills, traits, outfits and inventory for one reset of the Sim and one managed patch. Buffs and the queue never reach the home copy. Is U1b wanted? | Rodney |
| Q-C | Window mode shows at most 768 m of live world toward the nearest edge before proxies and fog. Acceptable view distance? | Rodney, with pictures from RB-2 |
| Q-D | A wider, inexact window ([0, 8192), up to 0.24 mm rounding on slides toward higher coordinates) is not offered because of the household rule. Confirm | Rodney |
| Q-E | Where the manifest, blocks and proxies are installed (beside the worlds or under the mod) | with the installer |

## 13. Claims

| Id | Claim | Tag |
|---|---|---|
| V-022-1 | Departure order: save home before the export at the start of a trip; export, previous-traveler move, then save at the end (fact 1) | verified |
| V-022-2 | The return merges each traveller into a description found in the home world (fact 3) | verified |
| V-022-3 | EA keeps former travellers as a household of the visited world (fact 4) | verified |
| V-022-4 | No aging in vacation and university worlds (fact 5); aging flag is a saved bit (fact 6) | verified |
| V-022-5 | Members without a Sim object are instantiated when a household is chosen for play; one caller (fact 7); pupils age (fact 8) | verified |
| V-022-6 | 161 of 1,932 `ScriptCore` externs carry a vector type; about 394 vector fields in the script assemblies (corrected 2026-11-26: 326 fields (32 static) in 4 assemblies, 576 in all 7; fact 10a, §8.7.7 item 7) | measured |
| V-022-7 | Adding or subtracting 2048 inside [4096, 8192) is exact in f32 | verified (format) |
| I-022-1 | The home `.nhd` holds the travellers' Sim objects, not only descriptions | verified in script order (§11.1 row 3); the native save itself not read |
| I-022-2 | EA's travel save can be run with one member left in the travel household | **corrected by F0:** not left *in* the travel household (EA empties it), but taken out of it and off the traveller list first; then no script step touches the Sim (§11.1 rows 1, 2, 4). Save and later load: inferred, RG-3 |
| V-022-8 | A traveller id that is missing from the return import is handled as a death: the home copy is removed and disposed (§11.1 row 2) | verified |
| V-022-9 | EA's switch with an empty traveller list throws before the home save (§11.1 row 5) | verified |
| V-022-10 | The export path removes every buff of a traveller and keeps only the travel-flagged ones (§11.1 row 6) | verified |
| V-022-11 | The aging manager's list is not saved; it is rebuilt from the saved flag at load (§11.1 row 7) | verified |
| V-022-12 | A user-made world has world type Base: aging is not switched off in a region world (§11.1 row 11) | verified |
| I-022-10 | U1b: a member kept in the exported household but off the traveller list is merged into its home copy with no buff or opportunity change in the region | inferred, RG-3 |
| I-022-11 | A Sim of the household can be parked in another household of the region across the travel save and a later load | inferred (EA does it for early-departure Sims inside one trip, §11.1 row 4), RG-3 |
| I-022-3 | The far-Sim park mechanics freeze a household Sim object with no saved change | **narrowed by F0b (§11.2):** not with EA's park calls (saved) and not by a stopped task alone (the low-detail caller of the pump, the saved pump stamp); with a guard on the pump, queue removal of alarms and release before every save: inferred, FZ-2 |
| V-022-20 | Alarms are absolute tick deadlines; the save writes the alarm queue only; Sim-owned and description-owned alarms sit in the global manager (§11.2 M1-M2) | verified |
| V-022-21 | One pump (`Autonomy.Update`, two callers) drives motives, buff timeouts, mood, skills, career tick, opportunities and wishes; its float time stamp is a saved field (§11.2 M5-M6) | verified |
| V-022-22 | Aging is a per-day counter over a list that is not saved; four alarm handles, EA's cancel clears three (§11.2 M7) | verified |
| V-022-23 | Relationship decay is the daily pass `Relationship.DecayAll`; a method `Relationship.UpdateRelationship` does not exist (§11.2 row 8) | verified |
| V-022-24 | The weekly bill has no member count (§11.2 row 11) | verified |
| V-022-25 | EA's after-travel catch-up and the batch aging of mini records run only for vacation and university worlds (§11.2 row 13) | verified |
| V-022-26 | At a world load every member of a household other than the previous-traveler one is kept and its mini record marked instantiated; only descriptions in no household are disposed (§11.2) | verified (script side) |
| M-022-1 | 1,360 alarm-creating calls (159 with no owner, 138 with a helper owner); 386 `DateAndTime` fields in 220 files; 160 walks over the active household's members in 76 files; 320 listener add sites | measured (grep, one-line matches) |
| I-022-20 | Release rule R (whole periods for day and week alarms, + H for the rest, whole days for one-shot hour-of-day alarms) gives back what a vanilla traveller's home copy has | inferred, FZ-2; lists H1 and H5 closed (§11.3) |
| I-022-21 | Releasing every hold before the native save and applying it again after gives a save with no trace of the hold and needs no stored hold time | inferred, FZ-2 |
| I-022-22 | The fetch is EA's travel import with one managed branch at the arrival loop (twin dropped, R's Sim moved in with the silent add, no merge) | inferred, RG-3 |
| I-022-23 | Stored times on the held Sim (about 75 fields on its own classes) and the passes over the active household (160 sites) can each be closed as a list | **closed statically (§11.3):** 141 fields and stamps (99 shift, 14 pair, 28 none), 170 walk sites (106 skip, 85 of them by one guard); game proof FZ-2 |
| V-022-47 | `Household.Members.GetActorsOfType` builds every `Sims`/`AllActors`/`Pets` list and keeps only members with a Sim object; `SimDescriptions` lists are raw (§11.3 H2) | verified |
| V-022-48 | The alarm timer record stores no name; a one-shot from the plain add and from the non-repeating day add are the same record (§11.3 H5) | verified |
| V-022-49 | Key-0 listeners hear every Sim's events; werewolf, fairy and permanent-zombie moon-rise, robot conversation-end, missed-job and third-party wish listeners change their owner Sim without an actor test (§11.3 H4) | verified |
| V-022-50 | Field trip and graduation keep their Sims in static lists (not saved); their alarms are static callbacks with no owner (§11.3 H1) | verified |
| V-022-51 | The update task's time stamp (`SimUpdate.cs` 56) is not saved, and four saved time fields (midlife day gate, passport return, opportunity display date, history node) must not be shifted (§11.3 H3) | verified |
| M-022-2 | 297 alarm calls with a `null`/`this` owner; 170 active-household walk sites in 80+ files; 153 two-argument listener adds; 141 time fields and stamps on B's object graph | measured |
| I-022-28 | A "not held" test in `GetActorsOfType` plus 21 per-site guards removes a held Sim from every household walk the way EA's away states do | inferred, FZ-2 |
| I-022-29 | One guard in the listener dispatch, skipping delegates owned by a held Sim except integrity events, closes H4 | inferred, FZ-2 (`frozenListenerRan`) |
| I-022-30 | One-shot hour-of-day timers are found by their callback method from a closed list of 13 sites and move by whole days with their tied dates | inferred, FZ-2 |
| I-022-31 | NRaas StoryProgression refuses a held Sim through its active-household allow test except in active-target scenarios; Overwatch leaves a selectable, non-routing Sim alone; `CleanupAging` undoes the aging hold at load | inferred from source; FZ-2 compat |
| I-022-4 | In-game edits cannot change a seam (no terrain in saves, lot edges follow the world terrain) | inferred from [verified 018] + community |
| I-022-5 | A world switch cannot lose its loading screen by threading: teardown, script world and lot loads are sim-thread work | inferred; thread map not traced |
| I-022-6 | Every position holder is reachable by permute or shift at a 2048 m step | inferred; holders located in RB-0 to RB-2 (§8.7, §8.7.7, §8.7.8); road spline slots and the particle layout have EA rebuilds as fallback; proof = RB-2 game scan |
| I-022-7 | Slide stall 0.05-0.24 s (counted per item, §8.7.8; 0.05-0.25 s in §8.7.7, 0.15-0.65 s in §8.7.4) | inferred, RB-2 / RB-3 |
| V-022-27 | The scene model's writer `0x6FCF50` stores the world matrix at `+0x80` and updates bound and list itself | verified (RB-1) |
| V-022-28 | EA has a lot-moved path: `0xAB8CF0` stores `lot+0x1B0` and posts `0x41F88AC`; the lot renderer handler `0xAE4870` moves its matrices and three models | verified (RB-1) |
| V-022-29 | Lot renderer builders give each model the lot-to-world matrix as its transform (three builders) | verified (RB-1); all wall and roof models under them inferred |
| V-022-13 | The avoidance field is reset at the entry of every update (`0x85D994`); only the history list persists and EA's teleport notice clears it | verified (RB-1) |
| V-022-14 | A lot's routing entry is lot-local except two matrices copied from the lot (`0x630CF0`) | verified (RB-1, s3 98) |
| I-022-15 | The managed pass needs no mark: typed-field index + linear block walk, 10-40 ms | inferred, RB-3 |
| I-022-16 | The world lot's routing quadtree and its footprints are in world space | **verified (RB-2):** frame from the insert `0x665C50` -> `0x80E0E0` -> `0x80EC30` with the identity matrix; that the tree spans the window is inferred |
| I-022-8 | Household task stacks are position-free often enough for the veto | inferred, RB-1 |
| V-022-30 | Object transforms live in one store: the Transform component (local position `+0x20`, parent `+0x30`) of the objects in the object service id hash `[0x11DC350]`; only root objects hold a world position | verified (s3 45, 79; `0x959670`, `0x958EE0`, `0x959000` re-read) |
| V-022-31 | A script position write sends the render message (`0x958430`, ids `0x5358A028` / `0x542246A3`), fires event `0x0E`, updates the world component's lot and tells the steering agent | verified (`0x744E30`, `0x9574A0`, `0x9591B0`, `0x703CB0` cases, `0xC8B140`); "no other follower" is inferred from that body and s3 50, proof = RB-1 scan |
| V-022-32 | The world component stores a lot id, not a position | verified (`0xC8B140`, `0xC8AF30`) |
| V-022-33 | The audio component caches a world position at `+0x10` and corrects it from the transform on every audio update | verified (`0x9436A0`) |
| V-022-34 | The lot index is rebuilt from integer lot bounds `+0x154..+0x160` in 16 m cells under `WM+0x228` when `WM+0x1CC` is set | verified (`0xC68680`, `0xC688A0`) |
| V-022-35 | A physics shape keeps its position at `+0x10`; the setter `0x6871C0` re-inserts it; the insert refuses positions outside [0, root] on x, y and z | verified (`0x6871C0`, `0x6819B0`, `0x6818F0`) |
| V-022-36 | The camera is reached through `[0x11E9400]+0x8C`, getter virtual `+0x34`, setter virtual `+0x2C` | verified (`0x73D410`, `0x73D550`, `0x96B390`, `0x96B6D0`) |
| V-022-15 | The rig pose block's root is compared with the transform and published to it in `0x940430` | verified (compare and call); offsets in the block inferred |
| I-022-24 | The slide can run on one thread inside EA's synchronous main-thread call with the sim thread blocked | inferred, RB-2 |
| I-022-25 | Scene models keep hierarchy for parented objects, so only root objects need a render update | inferred from the two message ids, RB-2 |
| V-022-37 | Routing quadtree nodes hold no coordinates: children `+0x0C + 4k` at (k & 1, k >> 1), parent `+0x08`; cells come from the path; tree bounds `+0x04..+0x10`, root side `+0x38`, c `+0x3C`, levels `+0x40` | verified (RB-2: `0x6646F0`, `0x6653A0`, `0x66A040`) |
| V-022-38 | Cached footprint polygons (`[fp+0x38] + level * 0x24`) are in the frame of the first routing entry they were inserted into (virtual `+0x68` -> `+0xF0` with `entry+0xA0`) | verified (RB-2: `0x665C50`, `0x80E0E0`, `0x80B060`) |
| V-022-39 | Invalidating a footprint cache empties it for good in five of nine classes (fill slot `ret 4`) and for the lot footprint after its first build | verified (RB-2: `0x80E5B0`, `0x61EE20`, vtables) |
| V-022-40 | Ponds are world space: `0xB5FC40` gives world x, z to the pond lookup `+0x480` with no matrix; script `PondInfo` is only a local | verified (RB-2) |
| V-022-41 | Road elements are world space (sticker position copied raw); the network has four partitions at `RN+0x50..+0xBC` | verified (RB-2); spline slots open |
| V-022-42 | The camera setter `0x974770` lerps, ray-tests and clamps, so the slide writes controller slots directly | verified (RB-2) |
| V-022-43 | Car, bicycle and boat bodies read the position from the owner each update and store none; the rail body keeps a track point at `+0x100` | verified (RB-2) |
| V-022-44 | The floor render manager's lot-moved handler `0xAA5270` calls the scene model writer per floor piece and caches no matrix | verified (RB-2) |
| V-022-45 | `0x705B70` re-hangs a model in the scene quadtree inside the writer, with no lock and no post | verified (RB-2); corrects s3 docs/48 "static tree" |
| V-022-46 | A yielded task keeps one cell per depth at `state+0x3C + 4 * depth` with the arena base `+0x20` and size `+0x24`; the arena is not copied | verified (s3 130 §1.6, §10.5) |
| I-022-26 | Parented effects follow their object; unparented ones are restarted under the fade | inferred, particle layout open |
| V-022-52 | Direct callers of `GameClock_SetPauseFlags 0x594300` / `ClearPauseFlags 0x594330` pass only bits 1, 2, 4; bit `0x8` is free for the slide gate | verified (capstone, direct calls; other writers of `clock+0x40` not scanned) |
| V-022-53 | Two direct synchronous calls to the sim thread: `0x84170F` (in `0x8416D0`) and `0xC65AFE` (in `0xC65AD0`); `0x869111` targets the sim with a register async flag | verified (capstone, 21 direct callers of `0x7D98C0`); calling threads open |
| I-022-27 | A sim thread waiting in EA's synchronous `0x7D98C0` can run queued lot adds mid-slide; slides post async and wait on their own event | inferred (s3 28 §5.2 verified help-run; s3 I-61-3 / I-61-4) |
| I-022-32 | With the dropped column unloaded first, the vacated-half test makes the object, physics and render passes idempotent | inferred, exact by §8.1 |
| I-022-33 | Camera, lots, terrain cell table and paint tables (group L) are the only stores main-thread code compares between slices | inferred |
| I-022-34 | No main-thread reader derives a pointer or index from a height or grid value | inferred; height readers on the main thread not enumerated |
| I-022-35 | FZ-1 as built holds a household Sim with no saved change and gives back its state at release (motives, buffs, age, relationships, careers, alarms incl. aging, stamps); owner-only linking leaves every other Sim's objects live | inferred; built and self-checked offline (§11.4), game proof = s3 queue atlas-frozen-sim-1126 |
| I-022-36 | A listed stamp of a held Sim that changed while held was written by code that still runs (the update task) and must not be moved at release | inferred (§11.4); the check would show any other writer |
| I-022-9 | EA tolerates saved lot state for lots the world file lacks (C1); has a fixup for a Sim outside the world (C2) | open, BK-0 |

## 14. Method

Docs read: 004 §3, 009 §7-8, 019 (§0, §H, §1, §3, §4), index lines of 005-021; s3 docs/361 (§0, §2.4, §6, §7),
210 §1-2, 320 §7.7. Decompiled reads with `grep` and `sed` on the local decompile (line numbers are of that
decompile). Counts of §1 rows 9-10 are regular-expression matches on declarations and miss multi-line
signatures. Nothing was built or run. No scratch files were needed.

RB-0 pass (§8.7): s3 docs 33, 38, 45, 48, 50, 60, 79, 99 read first; then capstone disassembly and Ghidra headless
decompiles (s3 `tools/ghidra/run-headless.sh`, read-only project) of `0x959670`, `0x936C90`, `0x958430`,
`0x744E30`, `0x703CB0` (two cases), `0x6FE410`, `0x6FE470`, `0x959000`, `0x958EE0`, `0xC8B140`, `0xC8AF30`,
`0xC68990`, `0xC68680`, `0xC688A0`, `0x73D410`, `0x73D550`, `0x96B390`, `0x96B6D0`, `0x776930`, `0x6871C0`,
`0x6819B0`, `0x6818F0`, `0x6E4770`, `0x6E8360`, `0x7057B0`, `0x9436A0`, `0x940430`, and byte scans for the two
message ids. Scratch outside the repo. Function names are the s3 repo's own. No hook site is proposed, so no
hook-conflict check was run. Counts of §8.7.4 are estimates, not measurements.

RB-1 static pass (§8.7.7): s3 docs 80, 82, 89, 93, 94, 98, 143, 199, 290 read first; capstone on
`0x957000`, `0x946FB0`, `0x9549B0`, `0x839C50`, `0x839C70`, `0x839DF0`, `0x85D980` (entry), `0x6F5B40`,
`0x6F51C0`, `0x6FCFC0`, `0x6FCF50`, `0x6FCBD0`, `0x6FC9E0`, `0x6FCD80`, `0x6FAF40`, `0xAEA440`, `0xAE4870`,
`0xAD9CE0`, `0xAE3970`, `0xAE97C0`, `0xAB8CF0`, `0xAB2E30`, `0xAB2F00`, `0xB5FC40`, `0xC29C60`; Ghidra
decompiles of `0x956850`, `0x85D590`, `0x85B430`, `0x85B340`, `0x85CB90`, `0x858970`, `0x857030`, `0x8540F0`,
`0x62AA60`, `0x62EAB0`, `0x630CF0`, `0x62F8A0`, `0x80E5B0`, `0x835110`, `0x82B810`, `0x8321F0`, `0x74B2C0`,
`0x75D4B0`, `0x8204B0`; a scan of packed vector stores into object fields over `0x74F000-0x762000`,
`0x81F000-0x822000`, `0x839000-0x860000`, `0x953000-0x958000`; caller lists from a linear disassembly; tag
strings for lot, road and water classes. The managed census is a declaration parser over the local decompile
(not committed), with five citations checked by hand. Not read: handler bodies listed as open in §8.7.7.
No hook site is proposed.

F0b pass (§11.2): s3 docs/361 §6.5 and docs/324 §5.2 read first. Decompiled reads with `grep` and `sed` of
`AlarmManager`, `SimClockUtils`, `GameObject` (alarm routing), `AgingManager`, `AgingState`, `SimUpdate`,
`Autonomy.Update`, `BuffManager.UpdateBuffs`, `Relationship.DecayAll`, `Mailbox` (bill), `EventTracker`,
`EventListener`, `MiniSimDescription`, `InWorldState`, `SimDescription` load fix-ups, `Sim.OnLoad` (scan) and
the arrival loop of `GameStates`. Counts are regular-expression matches on single lines (scratch script outside
the repo). Alarm sites were sorted by file and owner argument, not read one by one. NRaas: file names only.
Nothing was built or run.

F0b holes pass (§11.3): the H1, H4, H5 and NRaas sites read by hand with `grep` and `sed` on the local decompile
and the read-only NRaas clone (behaviour described, no code copied). H2 (170 sites) and H3 (141 fields) were
sorted by two helper agents into local tables (not committed) and spot-checked by hand at `Household.cs`
103-118, `BuffInstance.cs` 61/138, `SimUpdate.cs` 56 and `MidlifeCrisisManager.cs` 64. Nothing was built or run.

RB-2 static pass (§8.7.8): capstone on `0x6646F0`, `0x80E0E0`, `0x80E570`, `0x80E5B0`, `0x80B060`, `0x80EC30`,
`0x61EE20`, `0x82AAE0` and the footprint class vtables; Ghidra decompiles of `0x664650`, `0x6646F0`, `0x66A040`,
`0x667960`, `0x6653A0`, `0x665C50`, `0x80E0B0`, `0x80E690`, `0x80EF80`, `0x80F790`, `0x8334A0`, `0x662FF0`,
`0x62F8A0`; RB-1 decompiles of `0x8321F0`, `0x80E5B0` re-read; s3 docs 57, 94, 98, 111, 130 read first. Road,
pond, camera, effect, body and floor-manager reads by capstone over the linear disassembly (two helper agents),
with the local script decompile for `VisualEffect` and `PondInfo`. Claim ids that were used twice in §13 were
renumbered in this pass, the later row of each pair: the RB-1 rows V-022-10..12 are now V-022-27..29; the RB-0 rows V-022-8..14 are now V-022-30..36; the RB-0 rows I-022-10 / 11 are now I-022-24 / 25. No hook site is proposed.

**§7.4 G shape fix (2026-11-27, branch `bugfix/gridkeys-shape-1127`).** The two shoreline rows of `kShapeGrid` named
`0x66F8E4` and `0x66F8F0` but held the bytes that start at `0x66F8E2` (`mov [esp+0x10], edx; lea ebp, [edx+0x30]; je`)
and `0x66F8ED` (a 3-byte `lea ecx, [ecx]` alignment nop, then the loop head `cmp [eax+0x10], ecx` at `0x66F8F0`), so the
G check read 3/5 and `GridKeys=1` never took effect on Steam [verified: capstone on the 1.67 image; `G map sites 3/5` in
the 11-27 main smoke atlas.log]. Rows now: `0x66F8E2` (9 bytes, unchanged) and `0x66F8F0` (10 bytes, from the loop head).
`node tools/shape-rows-check.ts` checks every Steam shape row of native/atlas against TS3W.exe (173 rows, 0 off; the old
rows fail it). Every queue run with `GridKeys=1` before this fix ran with G off (`R-8 off ... (G shape bad)`).
