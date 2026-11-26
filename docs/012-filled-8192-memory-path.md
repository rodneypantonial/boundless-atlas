# 012. Filled 8192 m world: the memory path (2026-11-26)

Design only: no game run, no build, no new disassembly. Rodney 2026-11-26 rejected the content budget of docs/011
§3.2 ("an 8192 m world that is large and thin"). **A filled 8192 m world, sixteen EA towns' worth, stays the
goal.** His rule still holds: stream only what holds a lot of memory; cheap things that are hard to stream stay
resident. This doc overrules the "dropped as a goal" line of docs/011 §0 and revives docs/007.

"s3 docs/N" = sims3-modernization `docs/N`; plain "docs/N" = this repo. Tags: **[measured]** = measured in the
named doc; **[verified]** = read in the disassembly, the decompiled scripts or a file format in the named doc;
**[inferred]** = derived or estimated here. Row numbers are those of docs/011 §2.

## 0. Decision

> **Revised 2026-11-26 after LZ-0** (s3 docs/344 §9, ledger §629): `0x5C32E2` is not an imposter cache [verified].
> It is the untagged `Malloc` helper of the main EA heap; docs/011 row 1 is main-heap cores added at world load,
> and it follows content loaded. **The imposter cap is dropped: it saves 0 MB.** Row 1 now leaves only through
> part C (far lots are never loaded), so it costs 50-100 MB per extra resident town instead of being capped.
> Result: filled 8192 m still fits, with **one town's worth resident at the middle of the ranges** (two only in
> the lower 40%); §3 is recomputed, §3.3 is the 4096 m re-check, §3.4 ranks the next levers.

- **"Filled" means filled on disk, reachable without a loading screen, and computed while far. It does not mean
  resident.** All sixteen towns exist, are saved, can be walked or driven to, and are run by the far-Sim and
  far-object models of sims3-modernization (s3 docs/340). In the 32-bit process at any moment: the terrain of the
  whole world, every lot shell, and the contents of **one to two towns' worth of lots** around the household
  and the camera (the resident set, sized from measured free memory, §3).
- **Chosen combination, four parts and one free switch** (§3): (A) dropped after LZ-0, `[LotPool] Trim` on
  instead (built, s3 docs/541), (B) far residents without a Sim object from load,
  (C) far lots in page files with the world **born paged** (docs/007 revived as a whole-lot design plus a new
  in-game bake that replaces its blocked offline writer), (D) far households as mini records, only if a
  measurement shows the descriptions are heavy, (E) paint layers out of the process or behind a window, with
  the three-layer cap of docs/011 as the fallback.
- **Out of process is not the main lever.** The heavy rows are live object graphs reached by raw pointers
  (managed heap, objects, per-lot routing data, clips). They cannot be wrapped (s3 docs/215 rule); they can only
  be *not created*. A helper process or the 64-bit bridge helps for two things only: render-side bytes that keep
  a copy in the game (paint; imposter textures are D3D resources already, s3 docs/344 §9.2), and nothing else in
  this table (§2).
- **Plan B if the page-in proof fails** (docs/007 P1): region split with EA's own world switch. It fits and uses
  EA paths end to end, but it shows a loading screen at region edges (§2 O8).
- **Honest limit:** every growth number is [inferred]. With every row at its high end the chosen set fits only
  with the reserve set (§3.2). LZ-0 is read; the P0 loads, running now, replace the widest range left (terrain
  floor). Nothing here is built before they are read.

## 1. The gap

Baseline: 2048 m EA world, Apex + bridge, our mods: 1,500-1,700 MB largest free block after 10 minutes [measured,
s3 docs/320 §4.2]. Margin line: 800 MB after 10 minutes and 400 MB at the low point of a save (docs/011 §1). So
**+700 MB of steady growth** is the budget. The renderer is already out of the process (bridge); that gain is
inside the baseline.

Filled 8192 m, all resident: **+2,532 to +5,825 MB** [inferred, docs/011 §2], plus 400-1,250 MB during a save.
To remove: 1.8-5.1 GB. Where the growth sits:

| Group | Rows | Growth over 2048 m, MB | Share |
|---|---|---|---|
| Main EA heap cores added at world load (untagged callers; lot message pool 320-415 of it) | 1 | 750-1,500 | 26-30% |
| Instantiated Sims, clips, CAS data | 2-4 | 350-868 | 14-15% |
| Lot contents: objects, per-lot routing data | 5-8, 13 | 634-1,245 | 21-25% |
| Managed heap rest: descriptions, households, lot and venue script objects | 9, 10 | 325-1,050 | 13-18% |
| Terrain: heights, water, routing graph, paint | 14-17 | 440-680 | 12-17% |
| Lot shells, scene, physics, resource caches | 12, 18-20 | 33-475 | 1-8% |

Two rules decide what counts (both from docs/011 §1): the managed heap is never returned [verified, s3 docs/198],
so a managed saving must act **at load** (the thing is never created); the native share returns at once.

## 2. Options

MB = growth removed at filled 8192 m. Owner: who builds (Atlas = this repo; Mod = sims3-modernization; Apex =
Apex Radiance, we propose with proof).

| # | Option | Rows | MB moved or not created | Difficulty | Tag | Owner | Main risks | Kill criterion |
|---|---|---|---|---|---|---|---|---|
| O1 | ~~Imposter cap in process~~ (docs/011 S1) | 1 | **0** | - | [verified, s3 docs/344 §9]: no imposter cache at `0x5C32E2`; pool cores and heap cores are never freed before exit | - | - | **dropped after LZ-0** |
| O1b | **`[LotPool] Trim`**: free cores of the lot message pool `0x11EB590` go back to the main heap after each load | 1 (pool part) | 0 address space at once; 20-26 per resident town reusable inside the heap (315-410 if sixteen towns were resident); load peak unchanged | none: built, off by default (s3 docs/541) | pool size at 2048 m [measured]; scaling [inferred] | Mod; stands down when Apex handles the pool | a trimmed core is added again by one 35 KB `Malloc`; the gain shows only as less later growth | pool peak on a filled load is not linear in content, or the reuse does not show in a largest-free-block A/B |
| O1c | **Rig pose pool** `0x11CD8B4`: cores of 13.05 MiB for 130 poses, never freed; trim the idle ones as O1b does | 2 | 13 per idle core; live count probably one today [inferred] | easy if the pool has the lot pool's shape | core size [verified, s3 docs/344 §9.3] | Mod | follows Sims animating at once; with part B the count stays near today's | one read of the core list `0x11CD8C0` shows one core on a busy lot: not worth a build |
| O1d | Smaller main-heap cores (16 -> 4 MB, as S3PP sets them) so a request that triggers a core wastes less | 1 | unknown; M2a names the triggering requests | easy (immediates) | S3PP changes them [verified, s3 docs/201 §12.2] | Apex and S3PP area; we measure and propose | more cores, more fragmentation | M2a shows the cores are full after load |
| O2 | ~~Imposters behind the bridge~~ | - | 0 here | - | [verified, s3 docs/344 §9.2]: imposter textures are D3D resources (out with the bridge), models go through the resource system (row 20) | - | - | **dropped**; bytes per shown imposter stay unmeasured (s3 docs/344 §9.6 item 4) |
| O3 | Resource caches behind the bridge | 20 | 0 of the growth (row 20 grows 0-100, bound by the camera) | - | [measured]: in-use resources 360-400 MB whatever the budget, cold part 10-20 MB (s3 ADR 0002); texture pixel bytes already leave with the bridge [inferred, s3 docs/66 §3.3] | - | - | **no.** Reopen only if the bridge growth rescan (s3, owed) shows a large cold share |
| O4 | Routing data in a 64-bit routing server | 13 | 300-495 on paper | very hard | [verified]: the sim thread reads EA's routing data every tick; a 64-bit planner port is a 1,322-function closure, 300 h or more (s3 docs/194 §2.2) | - | - | **no as a server.** The same MB leave through O7: a far lot that is not resident has no per-lot routing data, and far Sims do not route (state machine). The routing graph R stays resident (12 MB) |
| O5 | Animation cores out of process | 2 | 150-500 on paper | - | [inferred]: players hold clip pointers (s3 docs/215 #3b) | - | - | **no.** The MB leave through O6 |
| O6 | **Far residents as `SimDescription` only, from load** (docs/011 S2) | 2-4 | 290-868 | medium, EA path exists [verified, s3 docs/344, docs/349] | [inferred] MB | Mod (s3 docs/340 phase S, LZ-8) | must hold from the first load, or the heap steps are already taken | LZ-8 A/B shows under half the estimate |
| O7 | **Region residency by paged lots, world born paged** (docs/007 as a whole-lot design, §4) | 1, 5-8, 13, lot share of 10, 23 | row 1: 600-1,400 (the load burst is the resident set's, [inferred]); rows 5-13: about 600-1,800 steady (sixteen towns down to two; the row 10 share is unmeasured) and 300-1,000 at save | hard | [inferred]; the script index solution of docs/007 §2 is designed, not proven | Atlas; Mod supplies the page-out precondition API (s3 LZ-9) and the far-object catch-up | EA's lot load run during play (docs/007 B1); inbound references; mods that walk every object | docs/007 §10, unchanged; kill 2 (P1) switches to O8 |
| O8 | **Region split with EA's world switch**: the world is cut into region worlds, each its own `<world>.nhd` in the save folder; crossing an edge is EA's travel load; Sims of other regions are `MiniSimDescription` | all content rows | everything outside the active region: 1.9-4.6 GB | medium | per-world `.nhd` and TravelDB [verified, s3 docs/15]; mini descriptions for Sims of other worlds and the pack-up path [verified, s3 docs/324 §5.1]; any world as a destination [community, NRaas Traveler] | Atlas | loading screen at every edge; EA travel rules (trip length, home world frozen) must be bent; neighbours' lots are not visible across an edge; region size: a 4096 m quarter with shared 8192 m terrain is +465-950 MB and does not fit safely, a 2048 m tile does | chosen only when O7's P1 fails; dropped if a region change costs more than about 90 s |
| O9 | **Section with windowed views** (pagefile-backed section larger than the address space, small views mapped on demand) (corrected 2026-11-26: only as a tile pager, docs/015 §0) | 17, later 15 | paint 240-480 (four to eight layers), heights 100 | medium to hard, by reader count | paint reads check against the map through one site `0xC21AE0` [verified, docs/008 §2.2]; who reads paint after load [inferred, not read]; height readers not counted | Atlas | a raw pointer kept past the accessor (s3 docs/215 rule: a window may not move under a live pointer) | static pass T0 finds a reader that keeps the pointer, or more than about 10 reader sites |
| - | AWE (`AllocateUserPhysicalPages`) | - | - | - | [inferred, not checked on this machine]: needs the "lock pages in memory" right, which players do not have | - | - | **no.** O9 gives the same window without a privilege |
| O10 | Paint kept only on the render side (corrected 2026-11-26: dead: the chunk builder re-reads CPU layers on every rebuild, docs/015 §0) | 17 | 240-480 | easy if true | [inferred]: true only if nothing reads the layers on the CPU after the terrain textures are built | Atlas reads; Apex if a render change is needed | footsteps, terrain type queries, CAW-style edits in Edit Town | T0 finds a play-time CPU reader: use O9 |
| O11 | **Far households as mini records** (deeper cut of the managed heap) | 9, rest of 10 | 60-285 and part of row 10 | hard: docs/011 calls it blocked, because every description-driven system reads descriptions | EA's own mini form exists [verified, s3 docs/324 §5.1]; MB [inferred, unmeasured] | Mod (far-Sim model) with the Atlas sidecar | story progression, relationships, genealogy, phone, NRaas StoryProgression | measurement D0 shows descriptions of sixteen towns under about 100 MB: leave them resident |
| O12 | Heights and water behind a window | 15, 16 | 100 and 50 | hard: one allocation each, read by terrain, physics and routing | sizes [verified, docs/005] | Atlas | reader count unknown | reserve only (§3.2) |
| - | Content budget (docs/011 S3) | - | - | - | - | - | - | **rejected by Rodney as the goal.** What remains is the *resident* budget of §3 |
| - | Restart host (`ts3wrap.exe`, Apex) | - | gives back session loss (100-250 MB), not steady growth | - | [community, Apex release notes] | Apex | - | compat check only |

Why "out of process" disappoints here: the bridge already took the renderer. What is left and large is either
reached by raw pointers (not movable) or grows only because far things are created at all. The second kind is
where the gigabytes are, and it leaves by not loading far content (O6, O7, O11), which costs no IPC.

## 3. The cheapest combination

**B = O6**, **C = O7**, **D = O11 behind measurement D0**, **E = O10 or O9 behind static pass T0, fallback
three-layer paint cap**, and **`[LotPool] Trim` on (O1b)**. Part A (imposter cap) is dropped. Resident with no
work: heights, water grid, routing graph, every lot shell, scene tree, physics.

Row 1 after LZ-0: it is 3-5 cores of 16 MB that the main heap adds during a 2048 m world load, and it follows
content loaded [cores measured; scaling inferred]. Nothing caps it. With part C the load burst is the resident
set's, so the row is charged **per resident town: 50-100 MB**, plus 0-50 for the 2,400 lot shells [inferred].
The lot message pool is 20-26 MB of each town's share and comes back for reuse with the trim.

### 3.1 Budget

Growth over a 2048 m EA world, MB, all [inferred]. K = towns' worth of lot contents resident (1 = what an EA
world holds today). Per extra resident town: **115-253 MB** (rows 1, 5-10, 13).

| Row | Consumer | 16 towns resident (docs/011) | Chosen, K = 1 | Chosen, K = 2 | How |
|---|---|---|---|---|---|
| 1 | Main-heap cores from the load burst (lot message pool inside) | +750-1,500 | +0-50 | +50-150 | C; the trim makes 20-26 per town reusable (not subtracted) |
| 2-4 | Sims, clips, CAS data, rig pose cores (13 MiB each) | +350-868 | +0-86 | +0-86 | B |
| 5-8 | Objects | +334-750 | 0 | +23-50 | C |
| 9 | Descriptions, households | +75-300 | +5-15 (without D: +75-300) | +10-35 (without D: +75-300) | D |
| 10 | Managed heap rest | +250-750 | 0 | +17-50 | C (lot share), D |
| 11 | Alarms | +0-7 | +0-1 | +0-1 | C |
| 12 | Lot shells, world tree records | +15-60 | +15-60 | +15-60 | resident |
| 13 | Per-lot routing data (corrected 2026-11-26: freed only by the bulldoze path `0x829D50` / `0xAB1EB0`, not by lot removal; docs/015 §0) | +300-495 | +0-60 | +20-93 | C (0-60 kept for empty-lot structures, unknown) |
| 14-16 | Routing graph, heights, water grid (corrected 2026-11-26: heights and optimizer copy are on demand, docs/012 §8 (s3 docs/360), docs/015 §7; floor not recomputed) | +200 | +200 | +200 | resident |
| 17 | Paint | +240-480 | +0-32 | +0-32 (fallback cap: +160-176) | E |
| 18, 19 | Scene, physics | +18-315 | +18-315 | +18-315 | resident; P0 measures |
| 20 | Resource caches | +0-100 | +0-100 | +0-100 | resident |
| - | Page manager (manifest, lot index, prefetch buffers) | - | +10-30 | +10-30 | new |
| | **Steady growth** | **+2,532-5,825** | **+248-949, middle 598** | **+363-1,202, middle 782** | |
| 23 | Save transient, on top during a save | +400-1,250 | +0-80 | +0-150 | C: far lots are not in the save |

| K | With D | Without D | Fits +700 |
|---|---|---|---|
| 1 | +248-949 (middle 598) | +318-1,234 | at the middle, about 100 MB spare (with D) |
| 2 | +363-1,202 (middle 782) | +428-1,467 | lower 40% of the range; misses the middle by about 80 |
| 3 | +477-1,454 (middle 966) | +537-1,699 | lower quarter only |
| 4 | +592-1,707 (middle 1,150) | +647-1,932 | low end only |

Before LZ-0 this table read K = 2 at the middle and K = 4 at the low end. The lost cap costs about one resident
town.

Reading it:

- **Filled 8192 m still fits, at K = 1**: all terrain and shells, and the lot contents of one town's worth
  around the household, which is what the game holds today. The margin at the middle is about 100 MB: thin.
  K = 2 needs about 80-100 MB from §3.4.
- The **terrain floor** (rows 12, 14-19 with paint out) is +233-607 MB and does not depend on K. It is the widest
  range left and the P0 loads measure most of it (empty 2048 control against empty 8192; paint is not in P0's
  world at full size, so row 17 stays an estimate until T0).
- K is **not a constant**. The page manager sets the resident lot budget from the largest free block after load
  and lowers it when the block falls under the margin; K = 1 is always available.
- Main-heap cores are never returned, so a page-in burst that adds a core keeps it. The page manager must
  spread page-ins and the trim must run after them, or row 1 creeps up during play [inferred].
- At the high end of every range nothing fits without the reserve set.

### 3.2 Reserve set, used only if measurement says so

| Reserve | MB | Trigger |
|---|---|---|
| R-a: paint fallback is not enough: both O9 and the cap | up to 176 | T0 kills O10 and O9 |
| R-b: heights behind a window (O12) | 100 | P0 floor over about 450 MB |
| R-c: physics leaf size or far terrain shapes dropped | unknown | P0 shows physics over about 150 MB |
| R-d: resident classes of docs/011 R1 inside the resident set (furniture and decor of lots near but not in view) | 20-50 per town | K = 1 does not hold the margin |
| R-e: margin raisers that do not depend on world size: our own mods' cost of 115-220 MB of largest free block [measured, s3 docs/320 §4.2] audited for the top owners; Apex `stream_arena` for the 100-190 MB load-peak cores (s3 docs/305 §0); smaller heap cores (O1d) | 50-150 | any shortfall under 150 MB |
| Plan B: O8 region split | all | docs/007 P1 fails |

### 3.3 Filled 4096 m after LZ-0 (re-check of docs/011 §3.1)

docs/011 planned S1 + S2 and kept paged lots as reserve R1. S1 is gone.

| Set at four towns | Steady growth | Fits +700 |
|---|---|---|
| S2 only | +440-1,074 (middle 757) | lower 40% of the range; **not at the middle** |
| S2 + R1 (allow-list paging of two leaf families, after load) | +385-949 (middle 667) | lower 55%; at the middle with about 30 MB spare |
| S2 + part C at K = 2 (whole lots, born paged; 4096 m terrain floor +97-213) | +232-722 (middle 477) | nearly the whole range |
| S2 + part C at K = 3 | +342-955 (middle 648) | at the middle |

So **filled 4096 m no longer fits with the two-target plan**, unless row 1 grows less than estimated. What the
4096 m plan needs now:

1. `[LotPool] Trim` on for every large-world run (free, built), and **M2 on the first filled 4096 m load** as the
   deciding measurement: row 1 total, lot pool peak (`lp*` counters), which requests trigger the cores.
2. If M2 misses the line: **part C, not R1.** R1 pages objects after they were loaded, so it gives back none of
   row 1 (the cores stay) and none of the managed share. Only not loading far lots lowers the load burst. That
   makes docs/007 P1-P6 and the bake (phases 2 and 3 here) likely work for 4096 m as well, first proven there.
3. R1 as an allow-list drops out as a separate build; its classes survive only as R-d.

### 3.4 Next levers, ranked (MB against cost)

| Rank | Lever | MB | Cost |
|---|---|---|---|
| 1 | Read P0: the terrain floor decides more than any build | the range 233-607 becomes one number | none, running |
| 2 | `[LotPool] Trim` on; pool peak and core triggers measured on an EA world now (M2a) | 20-26 per resident town, reusable | 2 jobs, no build |
| 3 | Paint out of the process (part E) | 240-480 against an uncapped world; already in the table | T0 2-3 h, E1 4-8 h |
| 4 | Margin raisers R-e (our mods' own cost, Apex `stream_arena`, smaller heap cores) | 50-150 | audit 2-4 h + 2 jobs; Apex proposals |
| 5 | Heights behind a window (R-b) | 100 | hard; after T0 |
| 6 | Far households as mini records (part D) | 60-285 if descriptions are heavy | D0 first; 10-16 h |
| 7 | Rig pose pool trim (O1c) | 13 per idle core | one read first; 1-2 h if worth it |
| 8 | Region split (O8) | everything, at the price of loading screens | plan B only |

## 4. Part C in detail: docs/007 revived, and born paged

docs/011 §5 reduced docs/007 to an allow-list of two leaf families (reserve R1) because at 4096 m all objects
fit. At 8192 m they do not, so the **whole-lot design of docs/007 §3-§8 is the design again**:

- A page is one lot with everything on it, portals included. A far house needs no door until someone goes
  there; page-in happens before the route is planned (docs/007 prefetch by route destination). All four token
  kinds of docs/007 §3 are back (`object`, `null`, `description`, `household`).
- **Pinned lots** stay resident and are never paged: any lot holding a class of docs/011 row 8 (rabbit holes,
  urnstones, vehicles in use, markers), the household's lots, lots with a household or selected Sim or one of
  their route or alarm targets. This follows the rule: these are few, cheap and hard. The census (docs/007 P0)
  gives the count; expected 10-15 lots per town [inferred].
- Lot shells stay resident for all lots (row 12), so every list of lots in the scripts stays valid (s3 docs/320
  §7.7 item 4).
- A paged lot's far state is computed by the far-object model on page-in (catch-up from the page's time stamp,
  deterministic; s3 docs/350). No object of a paged lot ticks.
- The save holds resident lots only. Rodney accepted that a save opened without the mod shows far lots
  unfurnished (docs/007 intro).

**Born paged, without the offline writer.** docs/007 B5 is blocked: a filled 8192 m world cannot load once in
full to be paged, and writing pages offline needs a transcoder nobody has. Replacement, all with EA's own code
[inferred, new here]:

1. The stitcher (docs/004) emits, besides the final world, **bake worlds**: each has the full 8192 m terrain and
   every lot shell, but lot contents for only one bake set (two to four towns, a size that fits).
2. A bake job loads each bake world in the game, pages out every lot of the set through the normal page-out
   path (docs/007 §4), and exports the pages. Four to eight loads of about 15 minutes each.
3. The final world file has all shells and no far contents. The exported pages ship beside it as a read-only
   **base page pack**; a save's own page folder overrides a base page once that lot was changed (pages are
   immutable per version, docs/007 §6.2).
4. Object ids must not clash between bake sets: the bake assigns each set its own id range and the page-in
   check of docs/007 P1 covers a clash.

So C = docs/007 P0-P6 and P5b, plus the bake (new packages B1-B3 below). docs/007 P7 (shell and imposter
paging) stays dropped: shells are cheap, and imposters hold no memory at the site once blamed (s3 docs/344 §9). (corrected 2026-11-26: imposters hold 0.33-0.41 MB each, 30.6-38.4 MB per town, never freed; docs/021 §4)

## 5. Packages

Wall-clock agent time; game runs listed apart. Everything default off. Owner in brackets.

**Phase 0: measure first (no build)**

| Pkg | What | Effort | Runs | Decides |
|---|---|---|---|---|
| P0 (docs/008) | empty 2048 / 4096 / 8192 m loads: terrain floor, physics, scene, largest free block | running | 3 jobs, running | rows 14-16, 18, 19; reserves R-b, R-c |
| LZ-0 (s3) | static read of `0x5C32E2` and its callers | **done** (s3 docs/344 §9) | none | part A dropped; row 1 follows content loaded |
| M2a [Mod] | on an EA world today: `[LotPool] Trim` off and on, `lp*` counters, `[MemDiag] AllocSitesOwners` at world load (which requests trigger the main-heap cores), one read of the rig pose core list `0x11CD8C0` | 1 h, no build | 2 jobs | row 1 per town; O1b default; O1c and O1d worth it or not |
| C0 = docs/007 P0 [Atlas] | offline census over existing saves, widened: whole-lot cut, inbound holders, pinned-lot count, bytes per class, page size per lot | 2-3 h | none | part C go; kill 1 of docs/007 §10 |
| C1s = static half of docs/007 P1 [Atlas, static RE] | calling conventions and state of the lot load entry points for a second run during play | 2-3 h | none | whether P1's probe is worth building; early switch to plan B |
| T0 [Atlas, static RE] | who reads paint layers and the height array after load; pointer lifetime at each reader | 2-3 h | none | part E: O10, O9 or the cap; R-b feasibility |
| D0 [Mod] | managed bytes per `SimDescription`, household and lot script object on one EA world (class census in the existing memory diagnostics, or one line added to LZ-1) | 1 h | 1 job | part D needed or not; the lot share of row 10 |

**Phase 1: switch and far Sims (already planned for 4096 m)**

| Pkg | What | Effort | Runs |
|---|---|---|---|
| A1 | ~~imposter cap~~ dropped. Instead: `[LotPool] Trim` on in every large-world queue; its default is decided from M2a and M2 | none | in M2a |
| B1 [Mod] | far residents without a Sim object, holding from load (s3 docs/340 phase S; LZ-8 A/B) | in that plan | in that plan |
| M2 (docs/011) | first filled 4096 m load: row 1, pool peak, owners; decides whether 4096 m needs phase 2 (§3.3) | in docs/011 | 1 job, waits for the test world |

**Phase 2: paged lots (docs/007, whole-lot)**

| Pkg | What | Effort | Runs |
|---|---|---|---|
| docs/007 P1 | probe: one far lot paged out to memory, destroyed, paged in, compared | 3-5 h (2-3 h if C1s is done) | 3-4 jobs |
| docs/007 P2, P3 | tokens, page file, manifest, crash order, self-tests | 7-10 h | 3 jobs + save matrix part 1 |
| docs/007 P4 | lot selection, pinned lots, quiesce, prefetch, thrash guard, **resident budget from the largest free block** | 6-10 h | 5+ jobs |
| docs/007 P5, P5b | Save As, travel, Edit Town, save tool | 6-9 h | save matrix part 2 |
| docs/007 P6 | memory and hitch A/B on the stitched 4096 m world | 1 h | smoke + 4-6 jobs |

**Phase 3: born paged (new)**

| Pkg | What | Effort | Runs |
|---|---|---|---|
| BK1 [Atlas] | stitcher: bake worlds and the shells-only final world; id range per bake set | 3-5 h | none |
| BK2 [Atlas] | bake job: load, page out all, export; base page pack lookup with save override | 4-6 h | 4-8 bake loads + 2 checks |
| BK3 [Atlas] | world check rules: pinned-lot count, page pack complete, id ranges disjoint | 1-2 h | none |

**Phase 4: only if measured**

| Pkg | What | Effort | Runs |
|---|---|---|---|
| D1 [Mod + Atlas sidecar] | far households as mini records through EA's pack-up path; household, selected and related Sims exempt | 10-16 h | 5 jobs + save matrix |
| E1 [Atlas, Apex if render side] | paint: release after upload (O10) or windowed section (O9) | 4-8 h | 2 jobs |
| R-b .. R-e | reserve set | per item | per item |

**Phase 5: proof**

| Pkg | What | Effort | Runs |
|---|---|---|---|
| F1 | filled 8192 m world (sixteen towns through the stitcher and bake), 10-minute margin, save low point, drive across the world | 2-3 h | 4-6 jobs |
| F2 | long session and full save matrix | 1 h | 2-3 nights |

Totals beyond the filled 4096 m plan: **about 40-60 h of agent work, 30-40 game jobs, 2-3 nights** without
phase 4; phase 4 adds 14-24 h. The 8192 m format patches (docs/008 P1-P3, routing docs/010) are a separate
21-32 h and come first for any 8192 m world, filled or thin.

Order: phase 0 items run side by side now (C0, C1s, T0 need no game; M2a is two jobs). Phase 2 runs on EA worlds and the
stitched 4096 m world and does not wait for 8192 m. Phase 3 needs phase 2 and the docs/008 patches.

**First steps: C0** (docs/007 P0 census, whole-lot variant) and **M2a** (two jobs on an EA world, no build),
started now beside the running P0 loads; then C1s and T0. After LZ-0, phase 2 is the likely path for 4096 m
too (§3.3), so it no longer waits behind a 4096 m miss for its static half (C1s).

## 6. Kill criteria for the combination

1. P0 terrain floor over about 600 MB with no reserve able to bring it under 450: filled 8192 m in one piece is
   dead; go to O8 with 2048 m regions.
2. docs/007 P1 fails (kill 2 there): O8.
3. C0: fewer than 60% of far lots have a clean cut even with pinned lots: allow-list paging only (docs/011 R1),
   resident set shrinks to K = 1, and O8 is weighed against it.
4. Bake: a page made in a bake world does not load in the final world on three lots: stop phase 3; a filled
   world then needs a fresh-load path nobody has designed.
5. F1: largest free block under 800 MB after 10 minutes at K = 1 with the reserve set built.
6. M2a or M2: row 1 does not follow content loaded (for example it follows lot shells), so part C does not lower
   it. K = 1 then carries +750-1,500 MB and only O8 is left.
7. Any household-visible difference, and every save criterion of docs/007 §10 and §12.

## 7. Claims

| Id | Claim | Tag | Check |
|---|---|---|---|
| C-012-1 | Out-of-process moves cannot take the heavy rows; only a render-side copy (paint) can leave that way | inferred from s3 docs/215 rule and rows; imposter part closed by LZ-0 [verified] | T0 |
| C-012-2 | A far lot that is not resident holds no per-lot routing data (corrected 2026-11-26: docs/015 §0: per-lot routing data is freed only by the bulldoze path) | inferred | docs/007 P1 probe, memory line |
| C-012-3 | The lot-linked share of row 10 leaves with the lot contents | inferred, unmeasured | D0 |
| C-012-4 | A page written in a bake world loads in the shells-only final world | inferred | BK2 |
| C-012-5 | Terrain floor at 8192 m is +233-607 MB over a 2048 m world | inferred | P0 |
| C-012-6 | Paint layers are not read on the CPU during play, or only through `0xC21AE0` | inferred | T0 |
| C-012-7 | EA's world switch can serve as a region change (per-world `.nhd`, mini descriptions) | verified parts, inferred whole | only if plan B is taken |
| C-012-8 | Chosen set grows 248-949 MB at K = 1 (middle 598) and 363-1,202 MB at K = 2 (middle 782) | inferred | F1 |
| C-012-9 | Row 1 is the load burst of the resident set: 50-100 MB per resident town, not per town on disk | inferred from s3 docs/344 §9.1 (the cores date from the world load) | M2a, M2 |
| C-012-10 | Filled 4096 m with far Sims only grows 440-1,074 MB and misses the line at the middle | inferred (docs/011 §3.1 after M1) | M2 |

## 8. Open

- 2026-11-26, sims3-modernization docs/360: the terrain height map (134 MB at 8192 m) and the optimizer copy
  (268 MB) are loaded on demand, not at world load, and the game's own unload frees both; they are a peak in
  edit modes and on saves with dirty terrain, not a floor in live mode [static, live probe pending]. Budget rows
  that count them as resident need a re-check.

1. Whether the far-object model can compute a paged lot from its page record alone, or needs a small resident
   summary per lot (s3 docs/350).
2. Population of far towns at new game: households inside the pages (token `household`) or one population
   sidecar read by the far-Sim model.
3. Whether the load drains lot messages between lots, so a staged load of the resident set lowers row 1 even
   at K = 1 (s3 docs/344 §9.6 item 1).
4. Whether P0's 8192 m world can be given full paint layers for a second floor measurement.
5. Region size for plan B, if taken.
