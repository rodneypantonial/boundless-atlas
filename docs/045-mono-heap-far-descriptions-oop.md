# 045. Mono heap and far Sims: what the state machine leaves behind, filtered view, out-of-process description store (2026-11-26)

Question (Rodney, 2026-11-26): "Mono script heap growth with more Sims and lots: why is this an issue when we
converted far Sims to state machines? If state machine memory is big, move that off process too." Coordinator
baseline (same day, adopted as the main design, §3): EA walkers do not need to see every description, only what is
related to the household; far Sims live in the state machine and are computed there until near.

Research and design only. Static and offline: no game run (a game chain ran until about 07:45 PHT), no build, no
Ghidra pass. Sources: s3 = sims3-modernization master (docs 09, 14, 66, 123, 147, 190, 198, 199, 215, 290, 302,
320, 344, 345, 347, 349, 356 and `docs/data/world-query-census.csv`, 361) and its branches (docs/354 on
`feature/farsim-shadow-1126`, docs/359 and 362 on `bugfix/simdesc-atlas-freeze-1126`); the Steam 1.67 script
decompile in s3 `game-copy/decompiled` (local only; read and counted, nothing quoted); Atlas docs 007, 011, 012, 020,
022, 023, 025, 030, 039 and docs/042 on `feature/frozen-park-1126`. EA 1.69 not checked.

Tags: **[verified]** = read or counted in the decompile in this pass; **[verified NNN]** / **[measured NNN]** = from
that doc, not re-checked; **[inferred]** with its method; **[open]**.

## 0. Verdict

| Point | Answer | Confidence |
|---|---|---|
| What the state machine replaces | The **Sim object** and its per-tick work (interaction queue, autonomy, routing, motives, posture). **Not** the `SimDescription`: docs/345 freezes EA's record in place by design. Today nothing is replaced in play: FS-1..FS-4 are built in shadow, off, never run (s3 docs/354). | high |
| Why the heap still matters | Descriptions, households, relationships, genealogy, careers, skills, wishes and minis stay in the Boehm heap per Sim, about **17-45 KB per resident Sim** [inferred, §1.3], and the heap is a **high-water mark**: it is filled at **load**, when the save's whole script state is read, and never returned (s3 docs/198, 344). Evicting after load buys **0 MB** of address space. | high on mechanism, medium on bytes |
| Is it an issue today | **No.** An EA world holds 250-450 descriptions; live managed data is 80-93 MB inside a 352-360 MB heap that starts at that size (s3 docs/199). Sims add 5-20 MB of live data and no heap step. Atlas generated regions use seed-only Sims (s3 docs/361): 0 bytes per far Sim. | high |
| When it becomes one | At **about 5,000 resident EA-written descriptions** (a filled 8192 m world whose towns are authored, not seeded; promoted households piling up; long region-switch sessions; many-mods installs whose heap already sits at 480-544 MB). At 20,000 the full graph alone exceeds the +700 MB growth line. | medium |
| The fix | Rodney's filtered view (§3): far households leave `Household.sHouseholdList` and the heap; their records live in the out-of-process store (docs/025 host) as EA-serialised blobs plus a small facet row; EA's mini form stands in; picks run over the full pool by id; upkeep is computed by the far model; a Sim materialises on a by-id lookup, a pick, or on approach. Far records must be **born out of process** (never loaded into the heap), or the gain is zero. | medium-high (structure verified, sizes inferred) |
| Go / no-go | **Go for D0 (MemDiag, §5) now; build MH-1..MH-9 (42-67 h, 25-28 jobs) only for Atlas worlds and only if D0 shows more than about 25 KB per description or the seed shadow run (s3 361 P3) shows promoted households above about 1,000 per session.** EA worlds: no-go, nothing to gain. | medium |

Heap at 1k / 5k / 20k resident Sims (§4): full graph **+0 / +0..+128 / +256..+800 MB** of heap growth over today;
filtered view with the store **+0 / +0 / +0 MB** (live 80-130 MB, inside the 352 MB start heap).

## 1. What the far-Sim state machine replaces, and what stays

### 1.1 Built vs planned

| Piece | Status | What it removes from the game process |
|---|---|---|
| s3 docs/345 far-Sim state machine (11 states, `F(t)`) | design | per-tick work of a far Sim: interaction queue, autonomy, routing, motive decay (auto-satisfy curve) |
| s3 docs/354 FS-1..FS-4 (machine core, shadow compare, drift, visits) | **built, off, not run** (`feature/farsim-shadow-1126`, merged into the 1126 merge window) | nothing yet: shadow only, it computes beside EA and compares |
| s3 docs/344 lazy instantiation (far Sims stay description-only; L0 parking) | static verdict "go", not built | the `Sim` object: about 0.15 MB each incl. native (s3 docs/66 M11), its share of the animation clip cores, 10.5-14.4 KB of script stream per Sim object [measured 361 §5.1] |
| s3 docs/361 seed-only Sims | design | **everything** for generated populations: 0 bytes in save, sidecar and memory while virtual |
| Atlas FZ-1 freeze + docs/042 frozen park | built, offline self-check only | hides and stops a left-behind Sim's updates; Sim object and description stay |
| s3 docs/359 `simdescindex` | built, off, not run | nothing in memory; makes `SimDescription.Find` a table lookup (CPU) |

So the state machine is a **CPU** device. Its memory effect comes only with lazy instantiation (no Sim object for far
Sims), and that is the smaller half: EA already runs most townies without Sim objects (Bridgeport aged: 264
descriptions, 100 Sim objects [measured 361]).

### 1.2 What stays in the Mono heap per Sim regardless

All of this is reachable from `Household.sHouseholdList` (one static list) and `Relationship.sAllRelationships` (a
static dictionary keyed by `SimDescription` objects, inner dictionary per partner) [verified]. None of it is touched
by the state machine.

| Item | Grows with | Bytes | Tag / method |
|---|---|---|---|
| `SimDescription` record itself | Sim count | 640 B in the save | [measured 361 §5.1] |
| Description with its graph (life events, wishes, genetics, skills, traits, career, outfits refs, opportunities, buffs held on the description, celebrity, occult state) | Sim count | 3.7-9.3 KB stream; **15-40 KB live** | [measured 361] for stream; live = stream x 2-4 [inferred 361 §5.2]; ceiling 70-95 KB if the whole-heap ratio holds (80-93 MB live / 9.0 MB stream on Bridgeport aged = 9-10x) [inferred, this doc] |
| `Household` (funds, inventory, real estate, bills, family info) | households (1 per 2.5-3 Sims) | 2-6 KB live, **1-2 KB per Sim** | [inferred: class field counts, no measurement] |
| `Relationship` objects (long-term + short-term state) | pairs; pairs per Sim 1.4 (Sunset Valley aged) to 2.3 (Bridgeport after 14 days) | 0.4-1 KB per pair, **0.6-2.3 KB per Sim** | pair counts [measured s3 09, 361]; bytes [inferred from field counts] |
| Genealogy node (`mSim` or `mMiniSim`, parent / child / spouse lists) | Sim count, never purged for the family | 0.1-0.3 KB | [verified fields; bytes inferred] |
| `MiniSimDescription` (EA's form for Sims of other worlds; `sMiniSims` keeps every Sim ever seen) | Sims ever seen (session length, travel) | 218-222 B in the save; **0.5-1.5 KB live** with mini relationships | [measured 361]; live [inferred] |
| Career `Occupation.Coworkers` lists, boss, school | Sims with careers | inside the description row | [verified: list of descriptions] |
| Dead Sims in urnstones | deaths over the session | a full description each | [verified s3 09] |
| Story-progression data (EA `Demographics`, NRaas when installed) | Sim count | small for EA; NRaas keeps its own per-Sim tables | [inferred] |
| Lot script objects of resident lots (`GameObject` + interactions + components) | **world size** (objects) | 2-4.5 KB managed+native per object; 22-50 MB per EA world | [inferred from verified structure sizes, s3 344 §5] |
| `Sim` object (only while instantiated) | instantiated Sims | about 0.15 MB incl. native | [measured s3 66 M11] |

**Per resident far Sim without a Sim object: about 17-45 KB in the Boehm heap (ceiling about 95 KB).** D0 (§5)
replaces this inferred band with a measured slope.

### 1.3 Where the bytes go by scaling axis

| Axis | Heap owners | Handled by |
|---|---|---|
| World size | lot and venue script objects, situations on lots, Sim objects of residents on lots | Atlas paged lots (docs/007) and s3 docs/344 L0-L2; not this doc |
| Sim count | descriptions, households, initial relationship pairs, genealogy, careers | **this doc** (§3) or seed-only Sims (s3 361) |
| Session length | NPC relationship pairs (decay 0.001x, so they almost never go: Bridgeport 278 -> 601 objects in 14 sim days [measured s3 09]), `sMiniSims` (every Sim ever seen), urnstone descriptions, promoted seed households, and the Boehm high-water itself (every peak stays) | §3 for pairs and minis of far Sims; EA cleanup (s3 docs/14) for the rest |

## 2. Why the heap matters even with state machines

1. **Boehm never shrinks.** EA's collector takes a 352 MB block at start, grows in 32 MB steps, has no unmap code
   (`GC_freehblk` never touches pages) [verified s3 198, 344]. Freed managed objects only delay the next step.
2. **The peak is at load.** Loading a save deserialises every description, household and relationship at once,
   plus load garbage. If far Sims are in the `.sims3`, they enter the heap at load, and evicting them afterwards
   returns zero address space. Any design that wants the bytes must keep far records **out of the heap from
   birth** (pages or the store, never the `.sims3` stream).
3. **Headroom between collections.** Live data is 80-93 MB (marked bytes), yet heap minus free is about 195 MB: the
   rest is unswept garbage of one collection cycle [measured s3 199]. Heap needed is roughly live + 100-170 MB, so
   the heap leaves its 352 MB start size once live data passes about 180-250 MB [inferred from those two
   measurements; the growth rule is not read, G-521].
4. **EA walks the whole graph.** 72 methods read `sHouseholdList` (91 sites), `Relationship.DecayAll` walks every pair
   daily, `SimDescription.Find` walks every household (633 call sites) [verified s3 356, counted here]. That is CPU,
   and it also makes garbage per walk (lists built by `EverySimDescription` and friends), which feeds point 3.
5. **Mods add a baseline.** A many-mods install sits at a 480-544 MB heap [measured s3 302 S8]; the Sim-count
   share then pushes it over the next steps much sooner.

## 3. Main design: the filtered view (Rodney's model) with an out-of-process far store

### 3.1 The idea in one paragraph

EA sees three sets of Sims: the **household set H** (active household; selected Sim; unknown scope), the **related
set R** (everyone with a relationship, genealogy link, coworker or classmate link, inventory or urnstone link to H,
plus every Sim within the live radius, plus service, role and townie households EA's pickers draw from), and the
**far set F** (all others). H and R stay normal EA objects. F leaves the heap: its households are not in
`sHouseholdList`, its records sit in the out-of-process store as EA-serialised blobs with a facet row each, and in the
heap each far Sim is at most EA's own mini form (the form EA already uses for Sims of other worlds). EA's walkers
therefore see the filtered set by construction, with no hook per walker. Three kinds of site need more, by class.

### 3.2 The three roots and the census

Everything that enumerates descriptions bottoms out in three static roots [verified, counted in the Steam 1.67
decompile this pass]:

| Root | Sites / methods | Wrappers on top (sites / methods) |
|---|---|---|
| `Household.sHouseholdList` | 91 / 72 | `EverySimDescription` (+Human / +Pet) 32 / 26; `AllSimsLivingInWorld` 16 / 14; `AllTownieSimDescriptions` 12 / 8; `GetTownieHouseholds` 10 / 9; `GetHouseholdsLivingInWorld` 7 / 7; `GetSimDescriptionsInWorld` 3 / 3 |
| `Relationship.sAllRelationships` | 28 / 16, in 4 classes (all but three methods inside `Relationship`) | `Relationship.GetRelationships` (77 matches), `Relationship.Get` (730 matches, by object pair) |
| `MiniSimDescription.sMiniSims` | 26 / 14, all inside `MiniSimDescription` | `MiniSimDescription.Find` (154 matches) |
| By id | `SimDescription.Find` 633 sites [verified s3 356] | hooked already by s3 docs/359 |
| Sim objects | `LotManager.Actors` 75 sites / 58 methods | not affected: far Sims have no Sim object (s3 344) |

s3 docs/356 lists the household walks one by one (58 rows of family `households-all`, 3 of `descriptions-all`). This
doc classes them; MH-1 writes the full table as CSV.

### 3.3 Class (a): household-scoped walks

Relationship panel, contacts, phone callers and callees (`Phone.GetAppropriateCallers`, `GetAllValidCallees`,
`GetAllValidTextees`), family and genealogy views, coworkers of household careers, `SocialComponent.FindSimsOfRelationshipType`,
`Relationship.LearnInfoAboutHouseholdsAndRelatives`, CAS family fix-ups.

- Every Sim they can return is in R by definition, so the filtered list gives vanilla results.
- A relationship from H to a far Sim cannot exist (that Sim would be in R). R is recomputed on every relationship
  creation event; a new pair with a far Sim materialises it first (the pair needs both objects, `Relationship.Get` is
  keyed by object).
- By-id lookups (`SimDescription.Find`, `MiniSimDescription.Find`): the miss path of the docs/359 hook asks the store;
  a hit materialises the household and returns the object EA's walk would have returned. Rule: a lookup never sees
  null for a Sim that exists in the store.

### 3.4 Class (b): random or global picks that can reach H

Census rows (not complete; MH-1 closes the list): story progression (`StoryAction.SelectRandomHousehold`,
`SelectRandomSimDescription`, `FindOccultSimDescription`, `Demographics.Collect`, the add-Sim / roommate factories),
parties (`NpcParty.GetCandidateHosts`, `GetRandomNpcCelebrityGuest`), shows and stages (`NPCShowManager.GetRandomNPC`),
romance (`OnlineDatingManager.PopulateMatches`, `WishingWell.CreateRomanticInterest`), visits
(`Terrain.PushRandomNpcToVisitLot`), careers (`Career.ChooseBoss`, `Occupation.AddCoworker`,
`AcademicCareer.RefreshProfessors`, `PrivateEye.FindAndAddFirstCoworker`, `FireFightingJob.FindSimToTrap`), role
Sims (`RoleManagerTask.Simulate`, `IndustrialOven.HireNewChef`, `TownieMaker`), events (`ResortManager.TryHaveWedding`,
`ImprovedProtestSituation`, `LunarCycleManager` zombies, `PromSituation`, `TrickOrTreatSituation`), skill opponents
(`Athletic`, `LogicSkill`, `MartialArts` finders), `SpellBook.SpellSummon`, `Opportunity.TryForceRequirements`,
`Household.FindSuitableVirtualHome`, daycare. Services (maid, repair, burglar) draw from service households, which
stay in R.

The household rule asks that outcomes facing H stay vanilla. Vanilla here means a uniform (or EA-weighted) pick over
the full pool of valid candidates. Design, per site:

1. **Facet row per far Sim in the store** (age, species, gender, occult, career and level, celebrity level, home lot,
   world, traits bitmap, partner and pregnancy flags): about 64 bytes, kept current by the far model's `F(t)`.
2. **Pick over the full pool by id.** The hook runs EA's candidate list over the resident set, adds far ids whose
   facets pass a filter that is a **superset** of EA's predicate (never rejects a Sim EA would accept), and draws with
   EA's draw over the joined list.
3. **Only the chosen Sim materialises.** EA's own predicate then runs on the real object; on reject the draw repeats
   without that id (rejection sampling). Superset filter plus rejection gives exactly EA's distribution over the full
   pool [inferred, standard result; selftest in MH-6 proves it on synthetic pools].
4. Sites whose pick count matters, not identity (counts in `Demographics`), read the facet table directly.

Option B2 (the far model proposes candidates from its own state) is kept for picks whose predicate is not
expressible as facets; the site then stays at the full resident set plus a materialise-all fallback, which is counted
(`mhPickFallback`) and must stay 0 in the test worlds.

### 3.5 Class (c): global upkeep walks

`Autonomy.OnceADayCallback`, aging (per-description aging alarms and `AgingManager`), careers (work-day alarms,
performance), `Relationship.DecayAll`, `RealEstateManager.AlarmCallback`, bills, `LifeEventManager.PurgeLifeEvents`,
`Household.OneDayPassedUniversityUpdates`, `Household.DestroyHouseholdsWithoutGuardians`, the `CleanupRelationships`
alarm, school, daycare, and the docs/359 description index.

- For far Sims the far model computes the result in closed form (memory rule "far models: compute everything"): age
  days, career performance and level (s3 347 §1 setters), relationship liking after k days of EA's decay curve, funds
  after bills and pay, school grade. At materialisation EA's setters apply the state, then EA's own upkeep continues.
- Per-description alarms (aging, career) are removed at eviction and re-created at materialisation; this is the
  hold set the Atlas F0b census already lists (one update pump with a saved stamp, alarm queue removal and release
  rule, aging list, `DecayAll` skip; docs/022 §11.2, s3 361 §2.4).
- The docs/359 index snapshots the walk of `sHouseholdList`; with F outside the list it indexes R only, and its miss
  path is the store (§3.3).

### 3.6 Identity, references, half states (the no-gaps proof)

1. **Identity.** `SimDescriptionId` (64-bit) is the store key. Materialisation re-creates the description with the
   same id (s3 361 S1: constructor + id setter + silent add). Mini records keep the same id, so cross-world UI, family
   trees and `MiniSimDescription.Find` keep working.
2. **References pin.** A Sim leaves the heap only if nothing outside its own household holds its objects: no
   `sAllRelationships` entry with a resident partner, no resident `Occupation.Coworkers` entry, no genealogy node
   whose `mSim` points at it (EA's nodes also accept a mini, `mMiniSim` [verified fields]: eviction swaps the node to
   the mini, which EA does at travel), no urnstone, situation, opportunity or inventory reference. Test = s3 361's
   evict test with a weak-reference count after a forced collection (`mhEvictLeft` must reach 0). A pinned Sim is in R
   by definition.
3. **Atomic steps.** Eviction and materialisation run as one step on the sim thread at a script-tick boundary,
   without yielding to other script tasks (the deferred-destroy point of s3 361 S3, `IsSimThread` of s3 362), never
   while paused, in CAS, build or menus (memory rule "pause/CAS gating"). No walker can observe a household half in
   the list or a relationship to a Sim that is gone.
4. **Every root hooked.** `sHouseholdList` needs no per-site hook because F is not in it; the two others are
   handled at their only owners (`Relationship` and `MiniSimDescription` methods, §3.2); by-id lookups go through the
   docs/359 miss path; class (b) sites are hooked one by one, each with a census row and a counter; a site found later
   falls back to the resident set and is logged (`mhUnhookedPick`).
5. **Mods.** NRaas StoryProgression and other mods walk `sHouseholdList` directly and see the filtered set. That is
   the same view EA sees, but their population control would act on R only. Rule: with StoryProgression present the
   store stands down unless its census hook (s3 347 §3 choke points) is installed (compat track stand-down).
6. **Household rule.** H is never evicted; unknown scope counts as H; the selected Sim and anyone in the active
   household's lot, inventory or relationships is in R. `[Experimental] HouseholdToo` does not apply: this is not a
   realistic-only site.

### 3.7 Saves

- Memory rule "no mod data in `.sims3`" and Atlas "born-paged: relaxed saves, pages are save data" decide it.
- **No full drain.** Draining every far Sim into the heap before EA's save walk would make each save the new
  high-water mark and cancel the gain.
- Far households are written by the store into the Atlas page files (docs/007; the P1 probe already has the
  `household` and `description` tokens, docs/020), in EA's own serialised form.
- The `.sims3` gets a mini record for every far Sim related to a saved Sim (EA's cross-world form), so a no-mod load
  shows them as Sims of another world, not broken links (s3 361 §2.4 answer to Q1: relationships to far Sims may be
  dropped on a no-mod load).
- `SaveBracket` (docs/023 §9.10.1) drains only transitions in flight: one entry after loader A (order 10).
- EA worlds without pages: the store is off; nothing to gain there anyway (§0).

### 3.8 Out-of-process store

The Atlas host of docs/025 (64-bit, 2 MB view, 17 us per 116 KB page [measured 025 §9.1]). Per far Sim it holds the
EA blob of its household page (3.7-9.3 KB per description [measured 361]) and the 64-byte facet row. At 20,000 far
Sims: 75-190 MB in the host, nothing in the game. Materialising a household = page-in plus EA deserialise, estimated
1-5 ms per household [inferred from docs/023's 20-80 ms per ordinary lot, objects included]; it runs inside the
loader A budget. Rate expected: picks a few per sim hour, approaches a few per minute of camera travel.

**Built (2026-11-27, `feature/far-desc-host-1127`, merged here):** the store lives in the Atlas plugin of Apex's 64-bit
host (protocol 5, `native/atlas-oop/fdstore.inl`) with `[FarDesc] Host=1` (default) and `HostWaitMs=120000`. Records
sit in host memory and are written behind to `fd\<guid>\host\<session>\` (one folder per host process, stale ones
swept); at each EA save `Commit` makes the host flush, then the game side promotes `host\` to `save\` with the file
store's rotation. The host writes `host\` only, so a host that hangs and wakes after a fallback cannot touch `work\` or
`save\`. Every Put and Drop is kept on the game side until the host reports it on disk; any host failure (lost,
timeout, refused) copies `host\` to `work\`, replays the rest and goes on as the file store (`atlas:fd host failed
...: falling back`). World quit calls `Quit()` (the host drops its copy). The script half is unchanged: the same 15
internal calls (`Quit` added), `FacetLoad` still parses the record on the game side.

## 4. Size estimate

Model [inferred]: live L = 75 MB (non-Sim base: 80-93 MB measured on Bridgeport aged minus its 264 descriptions and
100 Sim objects) + n x s per resident Sim, s = 17-45 KB (ceiling 95 KB); heap H = max(352, L + 170) rounded up to 32 MB
steps (§2 point 3). Filtered view: R = 200-500 resident full Sims, the rest as minis at 0.5-1.5 KB. No Sim objects
counted (lazy instantiation on both sides).

| Resident Sims | Full graph: live MB | Full graph: heap growth over today | Ceiling (95 KB) growth | Filtered + store: live MB | Filtered + store: growth | Store, out of process |
|---|---|---|---|---|---|---|
| 1,000 | 92-120 | +0 | +0 | 79-99 | +0 | 3-9 MB |
| 5,000 | 160-300 | +0..+128 | +370 | 81-105 | +0 | 18-47 MB |
| 20,000 | 415-975 | +256..+800 | over budget (live about 2 GB) | 88-127 | +0 | 75-190 MB |

Against the line: +700 MB of total steady growth over a 2048 m EA world (docs/012), of which docs/012 row 9 gave
descriptions and households +75-300 MB. Full graph fits at 1k, fits at 5k in the central band, breaks at 20k.
Filtered view stays inside the start heap at every size; what remains grows with R and session length, not with world
population. Relationship pairs and minis of far Sims add 1-4 KB per far Sim to the full-graph column only.

## 5. Measurement needed: D0, a MemDiag job

Goal: bytes per description (with and without relationships), heap step points, and the share of R in real play.

| Arm | World / save | What | Read |
|---|---|---|---|
| D0-a census | Sunset Valley aged, Bridgeport aged, Isla Paradiso aged (existing harness saves), 10 min live each | `[MemDiag] TypeGrowth=1` every collection, all classes, holders graph every pass; a script census line (descriptions, households, pairs summed over the inner dictionaries, minis, genealogy nodes, Sim objects) | `gcsize live`, `gcHeap`, `gcFree`, per-class bytes of `SimDescription` and what it holds |
| D0-b slope | Atlas generated test world (allowed, one job at a time) | EA's own townie creation in steps of 0 / 500 / 1,000 / 2,000 descriptions, forced full collection after each step | live MB per step = **bytes per description**; heap steps; largest free block |
| D0-c pairs | same world after D0-b | create k pairs per NPC (EA relationship creation) for k = 0, 5, 20 | **bytes per pair** |
| D0-d R share | Bridgeport aged, 2 sim days with the household playing | log size of R by rule (relationship, genealogy, coworker, near, service) once per sim hour | R at 200-500 or not |

Smoke first (queue.ts runs it): per-arm split, `TypeGrowth` read back, census line present. Timing is VOID by design
(census 99-187 ms per pass [measured s3 199]); memory only. About 4 jobs, 1-2 h of agent work for the census line and
the step command.

## 6. Packages

Wall-clock for Claude with agents. All default off, Atlas worlds only, each with household and unknown-scope
exemptions and leak counters (memory rule "no leaks in new builds").

| Id | Work | Effort | Game runs |
|---|---|---|---|
| MH-0 | D0 job (§5): census line, step command, queue | 1-2 h | 4 jobs |
| MH-1 | Static: full enumerator table of the three roots and wrappers with class a / b / c per method, as CSV (extend s3 `tools/world-query-census.ts`) | 2-3 h | 0 |
| MH-2 | R computer + evict test in shadow (counters only: size of R, `mhEvictLeft`, pin reasons) | 3-5 h | 2 jobs |
| MH-3 | File store in `atlas.asi` (`ts3native\atlas\fd\<guid>\work\`, `save\`); the store now lives in the docs/025 64-bit host by default (`Host=1`, protocol 5, §3.8); the file store is the fallback | native self-test 27 checks; host store `native/atlas-oop/test/fd.ps1` |
| MH-4 | Evict (EA export, fidelity census stored in the record and compared after the real import, put + read back, EA emigration removal with EA's `AddMiniSim`) and materialise (travel-import id rule, household ids restored) | compiles; never run |
| MH-5 | `SimDescription.Find`, `Household.Find` and `MiniSimDescription.Find` swapped; a miss loads the group, inline also while paused, in CAS, build or a save | gate self-test; never run |
| MH-6 | Pick engine (superset filter + rejection draw, exact odds self-tested, C-045-6); all 64 sites covered (35 proven, 29 swapped, §8.2) | offline self-test 138 checks; never run |
| MH-7 | Aging day adds, daily pair decay, career catch-up (no pay, no bills, `DemotionChecker` once) at materialise | offline closed-form tests |
| MH-8 | Store commit before EA writes the `.sims3` (gate, order 40; failure refuses the save); with the host the commit flushes `host\` and the game side promotes it to `save\` (a commit past `HostWaitMs` refuses the save); Save As moves the store; resident wins at load | native self-test; never run |
| MH-9 | NRaas StoryProgression at boot, load or later = stand down, every group loads back | never run |

While any class (b) site is open (a swap refused at boot reopens it), `Enable=1` stands down (no gaps). With all 64
covered it arms; the default stays 0 until a game soak shows `mhEvictLeft` 0. `Enable=3` (test moves on harness commands)
waives that gate for test worlds; `Enable=2` loads every stored group back (the way to turn the store off).

**MH-1 against §3.2.** Sites / methods found: `sHouseholdList` 82 / 67 (doc 91 / 72), `sAllRelationships` 27 / 15
(28 / 16), `sMiniSims` 25 / 14 (26 / 14). Wrappers the doc missed: one-argument `Relationship.Get(desc)` (40 sites),
`Household.AllNonGhostSimsLivingInWorld`, `NpcParty.GetCandidateHosts` and its overrides, `GetCandidateNpcGuests`,
`MiniSimDescription.GetVacationWorldSimDescriptions`, `GetChildrenNeedFixUp`, `CharacterImportCommands` helpers,
`SocialComponent.FindAllFriendsNotInList`, `BuildIntroducableList`. Entries that are debug or edit-town only (class u):
`Terrain.PushRandomNpcToVisitLot`, `TownieMaker`, `Opportunity.TryForceRequirements`,
`Household.DestroyHouseholdsWithoutGuardians`. Facet hints for parties, wedding, chef, roommates and story picks are
partly inferred.

### 8.1 Rodney's answers (2026-11-27) and the gaps closed

1. A by-id lookup or a pick that hits a stored Sim while paused, in CAS, build or a save **loads inline**
   (`FarDescCore.LookupGate`): it only restores EA's own object, so the lookup gives the vanilla answer and no sim time
   passes. `mhFindGated` counts these inline loads. Since the F18 fix (§8.3) travel and a load load inline too; off,
   stood down (no store key), another thread and menus still refuse; moving out and the evictor's own load-back keep
   the full gate.
2. **Minis for stored Sims.** The evict's `Dispose` runs EA's `AddMiniSim` (made or refreshed from the live
   description) and the mini reads `Instantiated` as in vanilla (`mhMiniMade`). `MiniSimDescription.Find` is swapped:
   a stored Sim whose mini EA dropped (`RemoveMSD`, a travel clear) loads back (`mhMiniFind`).
3. **Townie households may move out**; service, role, special and (new) property-owning households stay resident.
4. **Store in the 64-bit host (docs/025)**: built on `feature/far-desc-host-1127` and merged here (§3.8);
   `fardesc.cpp`'s file store is the fallback.

Gaps from the rule review, closed:
- **Holders outside R's roots** (`FarDescHolders.cs`): every `SimDescription` held by a field of a game or mod class
  is pinned: static fields of the game and mod assemblies (two levels in), every game object (one level), every
  description and its managers (two levels, own household skipped). A static collection holding over half of all
  descriptions that is not one of EA's registries the removal clears is logged once (`atlas:fd holder-registry <name>`)
  and the pass keeps everything resident; so does a pass over 400,000 objects. `mhEvictLeft` stays as the check.
- **EA walks over `sAllRelationships`**: `RelGuard` keeps the generation of the outer and every inner dictionary
  across a move, as `QuietList` keeps the household list's version.
- **Dry import removed**: an imported copy links to the live partner, family and career, and EA's `Dispose` of it
  would clear those links and send destroyed events. The fidelity census goes into the record (section 6) and is
  compared after the real import (`mhFidelityFail`, an ERROR line; the group stays).
- **Boot order**: the on-line ends `boot static-ctor|late`. A late boot may find `Find` compiled; the swap is refused,
  `hooks n/m` shows it and the store stands down (load-back only). A re-JIT-safe install is not built: the game's
  mscorlib has no `Thread` class or environment variables, and waiting in the static constructor would delay
  `Enable=0` boots. The queue checks `hooks n/n`.
- **MH-7 careers**: NPCs without a Sim object are not paid (EA's `FinishWorking` pays from the start stamp the work
  interaction sets) [verified, static]; far households have no home lot, so no bills come through a mailbox
  [inferred]; with work days crossed EA's own `DemotionChecker` runs once at load-back (`mhUpkeepCareer`) [inferred].

### 8.4 Review fixes on the host store branch (2026-11-27, F10 F11 F18)

A logic review of `feature/far-desc-host-1127`; each finding checked in the code first.

- **F10, quit [verified].** `OnQuit` reset the script half only: `FarDescNative` had no `Quit` extern, so `g_fdPend`,
  `g_fdMode` and the host's copy outlived a quit to the menu. Fix: the extern, called from `OnQuit`; `Quit()` returns
  the ops dropped (`mhQuitPendDropped`) and frees the read buffer; `Switch` reads `PendOps`, `PendKB`, `PendRefused`,
  `HostLost`, and after the quit `PendOps`, `PendKB` and `Host` must read 0, else `mhQuitNativeLeft` and an ERROR
  line. G-650.
- **F11, host waits [verified, partly].** (1) `FdFallBack` waited up to 600 s on the sim thread for a busy host: now
  2 s (`kFdStandDownMs`), then the host is latched lost for the session; copying `host\` while a late write lands is
  safe (a torn copy fails and `FdFinish` retries, an older record is replayed over). (2) Store state Bad: already
  covered, the host refuses every Put, Get, Drop, List and Commit unless Ready, so the next op falls back; `writeErrors`
  only rises together with Bad. Not changed, except that the new pending check below falls back at once on Bad.
  (3) Over 64 MB of ops not on disk the put waited 2 s and then went in anyway: now it trims once from `FdStatus` and
  otherwise refuses the put (rc 10, `PendRefused`), so the eviction rolls back before EA's removal. G-651.
- **F18, lookups and holders.** (1) [verified] `LookupGate` refused travel and a load, so `FindMiss` returned null
  where vanilla finds the Sim. Fix: both load inline (Rodney's rule: lookups load inline, the answer is vanilla); world
  load start now drops the index and the key, so a load without a quit never brings a group of the last world in (the
  store stays closed until `Begin`). G-652. (2) By-id holders [claim partly wrong]: ids are not scanned (the holder
  scan pins object references only), but a Sim id only becomes a description through `SimDescription.Find`,
  `MiniSimDescription.Find` or `Household.Find` (all three swapped, they load inline) or a walk of EA's registries,
  which MH-1 (`docs/data/mh1-enumerators.csv`) lists [verified, static: EA's `Find` walks `sHouseholdList`, urnstones
  and the intro tutorial list only]. Opportunities: `TargetSimDescription` is the target Sim object or
  `mSuspendedSim`, an object field the holder scan reaches through the household's managers; the export target id goes
  through `MiniSimDescription.Find`. Phone: callee and caller lists are MH-1 class (a) walks, receivers go through
  `SimDescription.Find`. By-id census, reviewed per field [verified, static, 2026-11-27]: every use of the 121
  `ulong` Sim-id field names of the gameplay and store scripts, read at its site (generic names such as
  `SimDescriptionId`, `mSimDescriptionId` and `simDescriptionId` per declaring class). Table:
  `docs/data/fd-byid-holders.csv` (field, first declaration, class, resolution path; names and line refs only).
  - 86 **find**: `SimDescription.Find` / `MiniSimDescription.Find` (hooked, load inline) or a resolver built on them
    (`GetCreatedSim`, `ValidateSim`, `GetIMiniSimDescription`, `ScavengerManager.GetSimFromDescriptionId`,
    `OnlineDatingManager.ValidateSimDescriptionId`).
  - 21 **compare-only**: equality, `Contains`, zero tests or dictionary keys against a live Sim's id. Two look like
    resolves and are not bypasses: `Household.FindMember` on the Sim's own household (far groups move whole
    households, household mates pin together) and `GameStates.IsEarlyDepartureSim` (walks instantiated Sims; a far Sim
    has none).
  - 8 **store-only**: written and read back only through a getter that is itself classed above (vampire drink/turn id
    lists read as counts, the trend-setter planner id used as a purchase-count key, boat driver id through
    `GetCreatedSim`, Kraken letter id never read). No later read resolves without `Find`.
  - 6 **not Sim ids**, dropped: lot ids (`ActiveSimLotIds`), dream tree ids (`mNodeInstanceTreeOwnerId`,
    `mOwnerTreeId`, `OwnerTreeId`), the challenge key `SimOrHouseholdId`, and the Turnstile `mOwnerHouseholdId`
    (household id, `Household.Find`, hooked). Also not counted: `Sim.mActorId` (int counter) and one
    `TransmorgrifierAppDialog.mSimId` (an `ObjectGuid`).
  - Pet pools: `TownieMaker` and `WildHorsePool` walk `Household.PetHousehold` members; the pet household is special
    (`FarDesc.Special`) and never far.
  - Sites read (column `sites_read`, 2026-11-27): every site of all 86 find fields. Three declaring classes have
    more than 22 uses, each read at its site: `ActiveNodeBase.NodeSubject.mSimDescriptionId` (43),
    `MiniRelationship.SimDescriptionId` (35, plus 31 callers of `GetOtherSimDescriptionId`) and
    `PetPool.mSimDescriptionIds` (28). All are `Find`, `GetIMiniSimDescription`, compares, dictionary keys or stores;
    the pet pool walks are `Household.PetHousehold` member lookups (never far). No site is unread.
  No bypass, so no hook or pin added. (3) [verified] `Enable=1` checked no soak: it stands down with
  `FarDescCore.Enable1Refusal()`; the census part is dropped, the soak part stays (`enable-1-refused: no soak with
  mhEvictLeft 0`). G-653.

Self-checks: `tools/selftest/fardesc/store.cmd` (35 checks; a fake host: pending cap, quit reset, a busy host lost
after ~2 s with both puts replayed) and `run.ts` (74 checks: lookup gate in travel and load, Enable=1 refusal).

### 8.2 Class (b) sites

Covered without a swap (`FarDescSites.kProven`, 35): the pool rule keeps every stored Sim out. A stored Sim has no home
lot, no Sim object, no role, no property, no special household, and its group has no relationship, genealogy,
coworker or boss edge to a resident (`FarDesc.Compute` pins all of those) [inferred per site from the decompile].
- Home lot (`GetHouseholdsLivingInWorld`, `AllSimsLivingInWorld`, roommate actions): AddRoommate, KillRoommate,
  RemoveRoommate, Stakeout, TriggerLunarEvents, ScheduleTodaysprotest, GetRandomNpcCelebrityGuest, PopulateMatches,
  UpdateSimsToShow, SpellSummon, TryGetCandidateResidentialLots, CreatePetInNeighbor, AddHorse, AddPet,
  PetPopulationDemographic.Value.
- Sim objects: the three tournament opponents (`TournamentManagement.GetWeightedOpponents`), FindSimToTrap,
  SendNPCTrickOrTreaters, FindSimsOfRelationshipType (also coworker edges).
- Roles: PerformanceCareer.OnLevelUp. Property: PropertyData.PrivateLot.Dispose.
- NPC parties (GetCandidateHosts, ScheduleUniversityWelcomeParty, the ten Start*Party): `RemoveInvalidHosts` drops hosts
  without a home lot or Sim object before any draw; guests come from the host's relationships.

Swapped (3): `StoryAction.SelectRandomSimDescription`, `SelectRandomHousehold`, `FindOccultSimDescription`. Nothing
stored: EA's body. Stored Sims: a uniform draw over EA's resident pool plus every stored Sim / household the facet
filter lets through; StoryAction's own rules decide each drawn candidate, a stored one after it is loaded back.

Swapped (26 more, 2026-11-27; 29 sites in all, hooks 36 with the three by-id finds and the inner swaps the wrappers
need). Every swap runs EA's body while nothing is stored; none yields [verified in the decompile for the swapped
bodies, inferred for deeper callees]. Pure parts in `FarDescRules{Townie,Career,Demo}.cs`, offline checks per group.

**Wrappers, not copies (public repo rule).** A swapped site runs EA's own body (its `*Orig` stub, or an EA method through
reflection) and changes only its input: a narrowed pool or candidate list, a set of one Sim, or a window computed over
resident plus stored households. Where a body cannot be wrapped, it is written from a short spec of the behaviour (what it
picks, from which pool, with which odds, which side effects) kept in the code comment, in our own structure, not EA's
statement order. **Spec rewrites:** AcademicCareer.RefreshProfessors (six degrees whose pools EA builds inline, each pick
changing the next pools: no input to narrow), Secrets.GetFormatedString (the fifth draw's pool size depends on the
first four, so EA's body cannot be reused when a stored Sim may be drawn; EA's body runs when none can), the seven ratio
getters (one ratio each: count over population), the role scan of `FillInWorldRole` (EA's pass list is shared across a
yielding pass and holds Sims not loaded) and the zombie draw (up to 101 uniform draws with replacement, first accepted
wins). Everything else is a wrapper.

Townie pools (9, `FarDescSitesTownie.cs`). A stored Sim's household has no home lot and is not special, so every stored
Sim is a townie.
- ShowStage.CreateAnNPCPerformer, RoommateManager.RoommateValidation: the predicate form of
  `Household.AllTownieSimDescriptions` is narrowed for `ValidPerformer` and `CanBeRoommate` only; the list becomes the
  one Sim `FarDesc.Pick` draws over the full pool, or empty. EA draws nothing from a one-item list [verified], so its
  odds and its empty-pool path stay.
- NPCShowManager.GetRandomNPC, LunarCycleManager.PossiblySpawnZombie: a flag hook narrows the site's one call of the
  no-argument form: a uniform pick, or the zombie spec draw over the joined list (the zombie or an empty list, EA's
  give-up path).
- ResortManager.TryHaveWedding: EA's body runs; its four townie reads (by predicate) are narrowed to the pre-drawn first
  partner, second partner, relative guests and fallback guests. The couple and guests are drawn over the full pool
  first (spec in the code); a shuffle of a uniform sample is a uniform ordered sample, so the guest order keeps EA's
  odds. Stored relative candidates are gated by blood-relation root bits in facet w1 (blood relatives share a topmost
  ancestor [inferred]).
- IndustrialOven.HireNewChef, WishingWell.WishForLove.CreateRomanticInterest: EA's bodies run; the townie read returns
  the chef drawn over the full pool (or none), and a one-use `GetTownieHouseholds` swap returns the household drawn over
  resident plus stored townie households, so EA makes the new Sim and its NPC-household fallback itself. A narrowed
  read EA never asked for is counted at the end of the body (`mhNarrowUnused`).
- Household.FindSuitableVirtualHome: the funds window is ranked over resident plus stored households (funds in facet
  w1), then EA's explicit-lots overload computes its own weights and draw; the one effect EA's no-list path adds (the
  NPC door of the chosen lot) is EA's `PlaceInNPCDoor` on the lot whose slot count grew.
- RoleManagerTask.Simulate: swapped at `FillInWorldRole` (`Simulate` and `FillRoles` yield [verified]). EA's own body
  first runs on empty lists for its preferred-Sim try; otherwise the spec scan runs: one uniform start over the combined
  count, first good Sim from there, EA's removals. A stored Sim has no place in EA's list, so vanilla defines no odds
  for it; the scan equals [inferred] EA's scan over the list it would walk if every stored group were loaded back now
  in store order (eviction tick, then group id for groups evicted in one tick, then place in the group): Materialise appends a group's households at the end of
  the household list, so that list is EA's townie list followed by the stored Sims in store order (`FarDesc.FarSimIds`:
  eviction stamp, group id, place in the group). A Sim not valid for any role (`kFRoleValid`, facet flag 15) drops and a
  wrong age or species skips without a load (the row gives EA's answer); a Sim stored since the pass began loads back
  when the scan reaches it; a stored Sim that cannot come back now counts as a skip (`mhPickFallback`).
- Facet change: w1 (home lot, always 0 for a stored Sim) holds household funds (low 32) and root bits (high 32).

Careers and StoryAction constructors (7, `FarDescSitesCareer.cs`). A pool is empty only when every resident candidate
and every stored Sim the filter lets through was drawn and refused, so the create-a-household fallbacks never run
while a stored Sim would qualify; when a drawn stored Sim fails to load, the fallback is skipped (`mhLoadFailSkip`).
- AcademicCareer.RefreshProfessors (spec rewrite, structured from the spec: vacant degrees taken up front, since filling
  one degree never changes another's record; then a pool-tier ladder, `FarDescRulesCareer.Vacant` / `FirstTier`): per
  degree, uniform over the first non-empty pool (professors of
  that degree, then free adults and elders, then a created household's young adults made adults); the pick goes through
  EA's `EnrollSimInAcademicCareer`.
- Daycare.UpdateDaycareChildren: stored households with a toddler or child take uniform places in EA's shuffled walk
  (same order distribution as shuffling the full list [inferred]); each household goes to EA's own pass as a list of
  one; the walk stops when EA's pass wants nothing more.
- Career.ChooseBoss: EA's body runs; its second `ChooseBossFromSet` call (free adults and elders) draws over EA's set
  plus the stored Sims and hands each drawn one to EA's method as a set of one.
- Occupation.AddCoworker (base): wrapper on its first `ChooseCoworkerFromSet` call; each drawn Sim the career considers
  goes to EA's method as a set of one (EA redraws a refused candidate without removing it; ours removes it).
- PrivateEye.FindAndAddFirstCoworker: wrapper on its first `AddNCoworkersToLocation` call; draws without replacement
  over EA's list plus the stored Sims, each drawn Sim to EA's method as a list of one.
- AddSim.AddSim, AddServoBot.AddServoBot (at their `Factory.CreateAction`): the household is drawn first over the
  constructor's resident pool plus every stored household. A resident win runs EA's factory as is (its constructor
  draws uniformly over the same pool); a stored win runs EA's factory with `Household.sHouseholdList` replaced by the
  loaded winner alone for the constructor's duration, so EA makes all its own choices for it. No group loads meanwhile
  (`FarDesc.NarrowDepth`, `mhNarrowRefused`), and a household added to the stand-in is carried back to the real list
  (`mhNarrowCarried`); the constructors read the list only for that pick [verified in the
  decompile, callees included as far as read].

Demographics (10, `FarDescSitesDemo.cs`): precomputed shares (Rodney's choice, 2026-11-27).
- Demographics.Collect: at eviction each live demographic is cloned and EA's own `Add` runs on the clone with Collect's
  rules for the group; the share is after minus before (clones are not cleared: the too-big / too-small clones share
  their lot dictionary with the live one [verified]). Shares ride as share rows (word 0 = 0, marker "FDMO") at the end
  of the record's facet section, so `LoadIndex` reads them with the facets; they drop on materialise and quit. Collect
  adds the summed shares before EA's `Complete`. **Near-exact, accepted:** EA accumulates every Sim in one float sum,
  here each group's float share is summed apart and added afterwards, so float fields can differ in the last bits, and
  `RemoveItem`'s clamp in the friend histograms sees another bucket state; integer counts are exact. Counted
  `mhDemoShared` (every Collect or getter answer that used shares); collection fields that changed anyway are
  `mhDemoUnshared`.
- Elder density and the six occult population ratios: resident plus stored counts (exact, integer).
- PromSituation.PushAllNpcTeensToLocationOneShot: the one-shot yields, so the swap is on `PushAllNpcTeensToLocation`:
  every stored human teen loads back before EA's walk (`mhDemoPromLoads`); loaded groups come last in the walk.
- Secrets.GetFormatedString (spec rewrite): EA's body runs when no stored human can be drawn; otherwise EA's list-draw
  rule over residents plus stored Sims picks the five (child, teen, other, all, the fifth after removing four; only
  drawn Sims load, a failed load is removed and redrawn) and EA's `LocalizeString` makes the text (exact odds).

Open limits [inferred]: facets are taken at eviction; ages and jobs do not change while stored, and aging that fell due
applies only after the load-back (MH-7), so an age filter can miss a Sim that would have aged into it by now. The role
pass and Prom hold EA lists across sleeps; the role scan reloads a Sim stored mid-pass, and a group loaded back within
the last sim hour is not evicted again (Prom's teens).

### 8.3 Claims of the class (b) sites (ids for docs/51 §633)

| Id | Claim | Tag |
|---|---|---|
| I-045-1 | Blood relatives share a topmost ancestor, so root bits in facet w1 never refuse a relative (wedding guests); breaks only if EA's cached ancestor lists are stale | inferred (`IsBloodRelated`, paired child / parent edits) |
| I-045-2 | A loaded-back group is appended to `Household.sHouseholdList` with its households in record order and members in export order (the role-scan and first-match reference) | inferred (import path read, not run) |
| I-045-3 | Nothing `TryHaveWedding` calls reads townies with the wedding's three predicates before EA's own reads | inferred (callees read one level) |
| I-045-4 | `Genetics.MakeSim`, trait and name helpers and `CanBeActiveChef` do not call `GetTownieHouseholds` (the one-use household narrowing) | inferred (Genetics.cs grep; deeper callees unread) |
| I-045-5 | `LotManager.AllHabitableShellLots` holds no world lot (the NPC-door effect is found by the slot count that grew) | inferred |
| I-045-6 | `ChooseBossFromSet` is called only by `ChooseBoss` (other locations, free adults and elders, created household); `AddNCoworkersToLocation` twice, residents first; base `AddCoworker` calls `ChooseCoworkerFromSet` residents then created household | verified (decompile) |
| I-045-7 | The AddSim and AddServoBot constructors read `Household.sHouseholdList` only for their household pick (constructors, `FindPartner` via relationships, `CanParticipateInPregnancy`, `ChooseParents`, `Normalize`) | verified (decompile), not run |
| I-045-8 | Handing EA's draw method a set of one gives the distribution of EA's loop over the full set (EA redraws refused candidates without removing them: more draws, same odds) | inferred |
| I-045-9 | EA's per-household daycare add returns true only when nothing more is wanted | verified (decompile) |
| I-045-10 | Interleaving stored households at uniform places of EA's shuffled walk gives the order distribution of a shuffle of the full list | inferred (standard; interleave odds self-tested) |
| I-045-11 | No swapped body yields, callees included | verified for the bodies, inferred for deeper callees |
| I-045-12 | None of the 36 swaps is compiled or inlined before boot (static constructor) | open: the boot line's `hooks n/m` shows it |
| I-045-13 | Facets taken at eviction stay right while stored (age, job, role validity, funds): aging applies only after the load-back | inferred (MH-7) |
| I-045-14 | `Demographics.Collect` near-exact: float fields can differ from vanilla in the last bits, integer counts exact | inferred, accepted (Rodney 2026-11-27) |
| I-045-15 | `Lot.VirtualMoveIn` always adds one slot entry and `SetVirtualLot` moves nothing out, so the lot whose count grew is the chosen virtual home | verified (decompile) |
| I-045-16 | Store order (eviction tick, group id, place) is the order a load-back of every stored group now would append them in | inferred |

**Tests.** `node tools/selftest/fardesc/run.ts` (138 checks, plus the pin-rule fingerprint: `FarDescSites.kPinRulesHash`
over the "pin-rules" regions of FarDesc.cs and FarDescCore.cs; a changed pin rule fails until kProven and the swaps are
re-reviewed), `tools/selftest/fardesc/store.cmd` (27 checks), `native/atlas-oop/test/fd.ps1` (host store, 153 + 42 checks). Game queue: s3
`tools/harness/queues/atlas-far-desc-1126.json` on branch `feature/atlas-fardesc-queues-1126` (`c693d16e9`, pinned to 26cd1a8; OFF, shadow, test moves,
D0), dry-run only.
