# 050. Predictive staged streaming: load off the sim thread, ahead of where Sims are heading (2026-11-27)

Rodney 2026-11-27: do loading off the main and sim threads, and **preload ahead by where Sims are heading**, in
**stages**: tiles first, then more detail as Sims get nearer. Goal: fewer stutters. Coordinator addition the same
day: **object priority** (order by distance to household Sims, adjusted by ETA; importance classes; dependency sets;
whether objects may go live one by one).

Design study and package plan only: no build, no game or CAW run. Static reads: Atlas docs 019, 022 (branch
`feature/rebase-terrain-slide-1127` for §8.8.15 R-9), 023, 029, 035, 041 (branch `design/far-terrain-standins-1126`),
044, 045 (branch `backup/far-desc-store-1126-pre-main`), 046 (branch `feature/long-route-build-1127`), 049 (branch
`research/multi-window-1127`); sims-3-modernization ("s3") docs 08, 28, 30, 38, 39, 243, 278, 320, 355; one capstone
pass on a game-copy copy of TS3W.exe (Steam 1.67) for the `AsyncLoader` request entry; grep of the local script
decompile (`GameObject.Init`, `LotManager.PlaceObjectOnLot`, class names). Tags: **[verified]** = read in code or
disassembly (this pass or the cited doc), **[inferred]** = derived, not proven, **[community]** = reported by others
(Apex measurements count here), **[design]** = a choice of this doc.

## 0. Verdict

- **Go as a design. No hard stop to the idea; a hard ceiling on what it can buy.** Prediction moves work *earlier*
  and spreads it *thinner*; it cannot move the expensive part *off* the sim thread. Of a lot page-in only file read,
  checksum, index parse, decompression and resource prefetch can leave: **5-15% of a lot on a warm file cache**
  [inferred 023 §2.1]. Script read, native create, bind, post-loads and init stay on the sim thread, bound by the
  Mono VM and EA's unlocked object service map [verified 023 §2]. So the win is **the tail** (p99.9 and max of
  frame time) and **household waits**, not ms/s.
- **Tail, per load:** today a lot through `0xC70320` is two stalls, 12-40 + 8-40 ms ordinary, 55-245 + 40-210 ms
  dense [inferred 023 §3.1]. Staged and budgeted, a tick carries at most the per-tick budget (2-4 ms) plus the
  largest indivisible piece: with loader A alone the script stream read (4-20 / 20-150 ms), with our cursor reader
  (docs/035) one object [inferred]. Prediction is what keeps the **activation-waits** rule (023 §3.3 rule 3) from
  firing; every miss is one stall the size of the rest of the lot. The tail is therefore set by the **miss rate**
  and by **four atomic steps** that are not sliced (§5.3), not by the loader.
- **Household time-to-usable:** in an EA world everything is resident, so it is 0 today and must stay so for
  every in-window target. Prediction matters only for targets outside the live (D3) set: a household trip there
  waits before its plan (H-2 of docs/046, docs/019 §T.5). Without prediction that wait is 0.2-0.9 s for an ordinary
  lot and 1.1-5.1 s for a dense one at 3 ms per frame and 30 fps, or a 20-455 ms stall if we hurry; **with a hit it
  is 0 and no stall**; with class C1 first (§4) a destination never waits behind camera lots (2-8 s saved when 10
  camera lots are queued) [inferred §5.2].
- **Object priority (§4): order across lots and stages, never inside the sim's view of a lot.** EA's load runs all
  creates, then all binds, then all post-loads, then all inits [verified 023 §1, §9.2], references resolve by record
  index inside one stream [verified 035 §2.5], and `GameObject.Init(postLoad)` prunes routing references to Sims that
  are not valid at that moment [verified this pass]. **Per-object go-live is not safe; a lot goes live in one step**
  (loader A's A5 publish), with preparation and even EA's init sliced *behind* the unpublished lot. Walls, floors and
  fences are lot build data that comes with the shell, not objects [inferred]; doors and stairs are objects
  (`Door`, `Stairs` script classes) [verified], so "routing structure first" is the stage order shell + routing tile
  before objects, not an order inside the object stream.
- **Reuse:** rings viewer points (docs/029), long-route tile graph LR-4 and pack LR-2 (built), loader A build A and
  the native RefPack decode (built), stream reader core and constructor levels (built, docs/035 §10), terrain tile
  cache and paint pager TP-6 (built), stand-in bake FT-1/FT-2 (built), the docs/049 memory budget controller
  (design). **New code:** a predictor, one per-tick ms budget across all stages, the worker prep pipeline, the
  priority queue with hurry rule. Packages PS-0..PS-8, **22-36 h** plus **10-12 game jobs** on our generated test
  worlds (§7).
- **Confidence: medium.** High on the thread split (each step has a cited thread owner); medium on the stage costs
  (most are inferred from docs/023 and wait for its probe timers); low on hit rates, which only a recorded-track
  replay can give (M-1).

## 1. What the work is, and who owns which thread

Three threads matter and they are not the same thing: the **sim thread** (script VM, `MonoScriptHost_Simulate
0xD81840`, object service, page-in), the **main thread** (`WorldManager::Update 0xC6D570`: terrain chunk LOD,
lot scoring, `SetActive` posts, terrain collision cell swaps; s3 docs/38) and the **render side** (scene adds
through the remote-call pump; EA's async finalize `0x7297C0` in a 5 ms JobManager slice, s3 docs/278) [verified in
the cited docs]. Rodney's "main/sim thread" is both of the first two; a stage's cost must be booked against the
right one.

### 1.1 Off thread (worker, host, EA's own async threads)

| Work | Where it runs | Why it is safe | Tag |
|---|---|---|---|
| Page file read, CRC, DBPF index, copy-out of object list / script stream / resource table (loader A W1) | our worker (plain thread, CRT heap) | touches no EA state | [verified 023 §9.2, §9.10] |
| RefPack decode of the stream (DBPF compression `0xFFFF`) | our worker | `native/atlas/streamreader.inl` decode is a pure function; "nothing writes game memory" | [verified 035 §5.3; worker placement inferred] |
| Record decode of the script stream into a flat record table (tokens, class index, primitives), no Mono objects | our worker (new split W2a, §1.3) | the docs/035 core (`StreamReader.cs`) has no EA types; a native port keeps it off the VM | [inferred] |
| Script stream read into a detached graph (loader A W2, build B) | s3 `[MonoThread]` second script thread | own `PersistReader`, statics untouched; script heap under s3's P3 lock | [verified 023 §9.2-9.3; needs `[MonoThread] Enabled=1`] |
| Long-route tile graph, route query (LR-4 op 31) | 64-bit host, plugin thread | out of process; protocol 6 | [verified 046b §4.8, built] |
| Tile store put/get (LR-2 pack is in process, the store is the host) | host | verify-before-drop | [verified 046b] |
| Terrain optimizer copy and whole-map passes; tile cache fill | host + our prefetch worker (TP-3 design) | redirected per-chunk loads only | [verified 044 §0, §2.4] |
| Paint / blend tile pager | worker read and decode; block-table entries set under the pager lock | read-only after load | [verified 044 §8, built TP-6] |
| Far descriptions (blobs + facet rows) | host store | born out of process | [inferred 045 §3.8] |
| EA resource prefetch: object definitions named in the page's resource key table (`0x05ED1226`) | EA `AsyncLoader`: RW file system I/O thread + its JobManager job thread decode with a private RefPack codec | EA's own async path | [verified s3 39 §1.3, §2.2] |
| Models, textures for D3 | EA async loader at scene add, finalized in a 5 ms slice | EA's own | [verified s3 278] |
| Stand-in meshes and textures | offline bake (`tools/standin-bake.ts`) | no runtime work | [verified 041 §2.5] |

**`AsyncLoader` from our worker: allowed by its entry, not needed.** This pass: the request `0x729E10` (vtable
`0xFFD388` slot `+0x34`; the no-callback form `0x729CD0` is slot `+0x20`; neither has a direct `call`, both are
reached only through the vtable) takes `g_AsyncLoaderLock 0xFFD2DC` through `Lock_Acquire 0x4E16F0` as its first
act, and reaches the resource manager through a plain global (`0x4AFD20` = `mov eax, [0x11C78D8]`), no thread-local
state [verified, capstone, Steam 1.67]. So a request from another thread is serialized at entry [verified]; that the
whole `CreateLoad 0x7297E0` path is thread-agnostic is [inferred] (docs/39 §2.2 lock order seen: AsyncLoader ->
Resource -> PackedFile / Cache, no reverse). Completion and the factory create run on the thread that services the
loader [inferred 39]. **Design:** issue the requests from the sim thread, one frame ahead, as docs/023 §2.1 says
(a queue insert); the worker only builds the key list. EA's own in-flight cap `MemoryUsageLimit` (20 MB of reads in
flight) [verified 39] then bounds the speculative I/O for free.

### 1.2 Must stay on the sim thread or the main thread

| Work | Thread | Why | Sliceable | Tag |
|---|---|---|---|---|
| Native create per object `0x939B60` (A1) | sim | object service map written without a lock; `lot+0xD0` held | N objects per slice | [verified 023 §2] |
| Bind, `LoadObjectStack` (A2); post-loads (A3); EA init `PostLoad` (A4: `OnLoad`, `PlaceObjectOnLot`, `OnStartup`, components) | sim | managed invokes in the sim VM; init takes the routing lock `world+0x918` for portals and footprints | N per slice / per script tick | [verified 023 §1 steps 6-8, §9.2] |
| Class table resolve and first-time class init (S0) | sim | unlocked reflection hash `0x11F46F0` | one slice per new class set | [verified s3 120 via 023 §9.3] |
| Lot cell lists (lot slot `+0x30`) | sim | lot critical section | per object, microseconds | [verified 023] |
| Lot publish, `Lot_SetActive` let through (A5) | sim | EA's activation path | atomic, small | [verified 023 §9.2] |
| Far Sim to live (go-live restore) | sim | instantiates EA Sim objects | budgeted, `GoLiveOpsPerFrame` | [verified s3 355 §row 7, design] |
| Region / window lot shell: `Lot_Load 0xACF520` -> `Lot_CreateRenderer 0xAB4A20` | sim, waits on main (`RemoteCall_PostSync`) | renderer create posted to main with a sync wait | one per lot, not sliceable | [verified s3 38, 036 §1] |
| Terrain cells entering a slid window (R-9 strip build: descriptor build, ctor `0xC86170`, stream step `0xC83D00`, physics clone `0xC2A040`) | main | frees shapes that sim-side lists still point at; must be one atomic main-thread step after Verify | **no** (one step per strip) | [verified 022 §8.8.15] |
| Routing tile enter (LR-3: re-key under `world+0x918`, s3 route worker drained, closed-list re-init `W+0xC0`) | sim, route worker parked | stale A* closed-list table otherwise (H-1) | **no** (one step per tile) | [verified design 046b §4.4, §4.8; not built] |
| Scene add and EA lot LOD load stages (floors, water, roofs, walls ... `0xAEA680`) | sim posts, render/main runs | EA's own; sliced by EA (20/35 ms per stage) | EA's slices only | [verified s3 278; stage 0 up to 68 ms Apex-measured, community] |
| Physics and routing inserts of objects | inside A4 init (footprints, portals) | routing lock | per object | [verified 023 §2 row 8] |

### 1.3 One change to loader A's split: W2a native pre-decode

docs/023 §2 says a pre-parse saves nothing because **EA's** reader is the consumer [verified]. With our own cursor
reader (docs/035) the consumer is ours, so the parse can split: **W2a** on a plain worker turns the decoded stream
into a flat record table (class index, field slots, primitives, `PageToken` fix-ups); **A0** on the sim thread (or
the second script thread) materializes K records per slice. What A0 still pays is object allocation and field sets
in the interpreter, which docs/035 §9 measured as the bulk of the record path [inferred]; W2a takes only the byte
parsing. The gain is unmeasured (G-643); PS-7 is built only if M-2 shows the parse share above 20% of the read.

### 1.4 The per-tick budget

One budget, two ledgers: **sim ms per tick** (default 3 ms; loader A `BudgetMs`, far-Sim go-live, A0/A1-A4 slices,
S0 class init) and **main ms per frame** (default 2 ms; terrain tile uploads, R-9 strip, lot shell renderer
creates). Atomic steps (R-9 strip, LR-3 enter, `Lot_Load` shell) are scheduled only on a tick whose ledger is empty
and never two in one tick [design]. The budget shrinks when the frame is already over target (s3 sim budget
counters, `sim-budget-report.ts`) and grows to the hurry value only for a household wait (§3.3). The docs/049 §5
memory controller sits above it: it decides **how far** the horizon reaches (bytes), this budget decides **how fast**
the queue drains (ms).

## 2. Prediction

### 2.1 Inputs

| Input | Source | Rate | Tag |
|---|---|---|---|
| Viewer points: camera target, every active-household Sim, selected Sim, unknown-scope Sims | rings pager script half (`AtlasRingsViewers`, docs/029 §1) | every 30 sim ticks | [verified 029, built] |
| Camera position, direction, pan and zoom velocity | rings.cpp camera read | per frame (sampled) | [verified 044 §5 that rings.cpp reads the camera; velocity new] |
| A Sim's current route and leg: goal, remaining path length, mode (walk / car) | EA route object (s3 docs/15 route layout: path list `route+0xE0`, goals 64-byte points) | on plan, on re-plan | [verified s3 15 via 046b §4.8] |
| Coarse route over tiles for goals outside the window | LR-4 op 31 `LrRoute` -> hops (tile-border entrances) | on plan | [verified 046b, built] |
| ETA | LR-8 rule: route cost / mode factor = metres; arrival = metres / EA's speed (walk factor 10, car 1) | on plan, per leg | [verified 046b design; LR-8 not built] |
| Head and queued interaction targets' lots | the rings exemption already reads the head interaction target's lot and the route's end lot (docs/029) | every 30 sim ticks | [verified 029]; queued entries [design] |
| Household location set (home, owned lots, current lots, rabbit holes) | docs/049 §2 location census; docs/029 exempt lots | on change | [verified 029, 049] |
| Scheduled departures (career and school alarms, carpool, school bus) | EA alarms; arriving cars start off-screen at travel time x speed | at alarm set | [verified 046b §2.2 for cars; schedule read new] |

### 2.2 The model

For every viewer point v and every unit u (64 m square for content, 256 m cell for terrain, 512 m tile for routing,
lot for objects; docs/049 §4) the predictor keeps **TTV(v, u)**, the time until v needs u at a given stage:

- **On a route:** TTV = ETA along the route to the point where the route enters u's reach for that stage, minus the
  stage's reach (§3). Units off the route get TTV from straight-line distance to the route's lead segment / closing
  speed (docs/019 §T: lead segment of s3 docs/355 §2.3).
- **Not moving:** TTV = distance to the unit's reach border / closing speed with a floor speed (walk), so a standing
  Sim's surroundings settle and never churn.
- **Queued interaction target:** TTV = remaining time of the interactions ahead in the queue (at least 0) plus the
  ETA from the Sim to the target. A target known ahead of its route is the cheapest hit there is [inferred].
- **Camera:** TTV = distance to the frustum's near-plane reach / pan speed, plus a fixed lead for zoom-out
  (fog and imposters already cover the far part, docs/021).
- **Scheduled departure:** TTV = time to the alarm + ETA of the trip, for the destination (rabbit hole lot) only.

A unit's TTV is the minimum over viewers; the queue key is (class, stage, TTV) (§4). The horizon is
`TTV <= lead(stage) + prep(stage, queue ahead)`, where `prep` is the queue's own drain time at the current budget:
a deep queue pulls the horizon forward on its own [design]. Start leads from docs/019 §T: terrain 60 s, routing
45 s, lot objects 30 s, live (D3, Sims) 10 s [inferred; calibrated by M-1].

### 2.3 Cancellation and the waste cap

- Each request carries the (viewer, route epoch) pairs that asked for it. A re-plan, a cancelled interaction or a
  camera jump bumps that viewer's epoch; a request whose pairs are all stale is dropped **if its stage has not
  started on the sim thread**. Worker and host stages (W1, W2a, tile fetch) are dropped at any point; their bytes
  stay in the host or the file cache.
- **Once A1 has started on a lot it finishes** (sunk cost; loader A's abort path destroys created objects and is
  for faults, not for policy) unless the memory controller says B < 0 [design].
- Prepared-ahead in-process state is capped, because in-process bytes are address space: **at most 4 lots** with a
  detached script graph (W2 / A0 output lives in the Boehm heap, which is a high-water mark, docs/045 §2) and at
  most 16 MB of page buffers; everything further out lives as raw pages in the host (64-bit, free) [design].
- **Waste cap:** speculative bytes read in process per minute <= max(16 MB, 25% of bytes that were used); over the
  cap the horizon drops to the next shorter lead. EA's `MemoryUsageLimit` (20 MB in flight) bounds the resource
  prefetch on its own [verified 39 for the limit; caps design].
- Counters: `psReq`, `psHit` (unit ready before TTV 0), `psMiss` (activation or plan waited), `psCancel`,
  `psWasteMB`, `psHurryMs`.

## 3. Stages by distance and ETA

### 3.1 The ladder

| # | Stage | Unit | Off-thread part | Sim / main part | Memory | Lead (start) | Built pieces |
|---|---|---|---|---|---|---|---|
| S0 | **Stand-in** (far horizon) | far region | offline bake | none at runtime | 11-14 MB for 8 near + 16 far stand-ins (31-39 MB high detail) [inferred 041 §4] | resident | FT-1/FT-2 built; G1 draw check queued |
| S1 | **Terrain tile**: paint / blend tiles; in window mode the R-9 strip of terrain cells | 64 m paint square; 256 m cell | read + decode paint tiles; host terrain copy | block-table entries under the pager lock (us) [inferred]; R-9 strip: one atomic main step per strip, **cost unknown** (G-645) | paint 12-26 KB per 64 m square [inferred 044]; cells: EA's per-cell shape and model | 60 s | TP-6 built; R-9 cell half built, data half missing (022 §8.8.15) |
| S2 | **Routing tile** | 512 m tile | host graph (LR-4), tile bytes from the host store | LR-3 enter: re-key under the routing lock with the route worker drained, closed-list re-init; **cost unknown** (G-646) | in-process chunk records of the tile [unmeasured]; host side free | 45 s | LR-2 pack, LR-4, LR-5 built; LR-3 waiting for rebase P3 proof |
| S3 | **Lot shell** | lot | none | one EA world: resident since world load, no step [verified 012 §4 via 019 §T]; region / window: `Lot_Load` with a sync renderer create on main [verified s3 38], **cost unknown** (G-647) | the lot record and renderer | 30 s | - |
| S4 | **Objects** (lot content) | lot, queued by its 64 m square | W1 file, RefPack, W2a decode, (build B) W2 graph on the second script thread; AsyncLoader key list | S0 class init, A0/A1 create, A2 bind, A3 fix-ups + post-loads, A4 EA init N per tick; ordinary 15-57 ms, dense ~70-340 ms of sim time in slices [inferred 023 §9] | page 116 KB ordinary / 0.5-1 MB dense; content per 128 m cell D2 0.44-1.0 MB [inferred 019] | 30 s | loader A build A built, reader levels built |
| S4p | **Publish** (lot goes live to the sim) | lot | - | A5: clear in-flight mark, let `Lot_SetActive` through | - | at TTV 0 of any Sim's need, or the camera's | built (loader A) |
| S5 | **Scene / D3 render** | lot | EA async models and textures | EA's scene add and lot LOD stages (20/35 ms EA slices) | D3 0.75-1.7 MB per 128 m cell [inferred 019] | 10 s | EA's; Apex owns lot streaming |
| S6 | **Sims: far model to live** | Sim | far description blob from the host store (045) | go-live restore, `GoLiveOpsPerFrame`, TTV order | per live Sim object [unmeasured here] | 10 s | s3 FS-1..FS-4 built in shadow, off (s3 docs/354) |

A unit moves one stage at a time and only after the stage below it is complete for that unit (objects of a lot
never before its shell and the routing tile under it, a Sim never before its lot is published). Step down uses
docs/019's dwell and the docs/049 hysteresis.

### 3.2 Ties into the docs/049 budget controller

- docs/049 §5 sets B (bytes) and the window sizes; this doc's predictor runs **inside** each window and feeds it
  only one thing: the bytes the horizon would add above the high-water mark. When B is short the horizon for S4-S6
  drops first (camera then secondaries, docs/049 order), S1-S3 last; the required tier and every household floor
  are never cut [design, matching 049 §5].
- The ms budget of §1.4 is shared by all windows: the camera window's units first, then a household window's units
  by TTV, then the rest. A secondary window's load is invisible (fog and render isolation of 049 §3.4), so its
  ticks may use a larger share when the camera window is idle [design].

### 3.3 Hurry

A household, selected or unknown-scope Sim whose plan needs an unpublished lot (H-2 of docs/046: wait before the
plan, never fake) raises that lot to the queue head and raises the sim budget for it to the hurry value (default
12 ms per tick, or "finish now" when the Sim has waited 2 s) [design]. The camera asking for an unpublished lot
(activation waits, 023 §3.3 rule 3) does the same with the normal budget first, finish-now after 1 s of imposter.

## 4. Object priority (coordinator 2026-11-27)

### 4.1 Order key

`key = (class, stage, TTV_w)`, with TTV_w = min over viewers of `w_v x TTV(v, u)`. Weights [design, start values
calibrated by M-1]: selected Sim 1.0, other household and unknown-scope Sims 1.25, camera 1.5, non-household
viewers (none today) 3. ETA along a predicted route replaces straight-line distance wherever a route exists (§2.2),
so a lot 600 m down the Sim's road outranks one 200 m behind it.

### 4.2 Importance classes, mapped onto what EA actually has

| Class | Coordinator's meaning | What it is in EA | Where it lands | Tag |
|---|---|---|---|---|
| C0 | routing structure: walls, floors, doors, portals, stairs, fences | walls, floors, fences, roofs: lot build data that loads with the lot shell (S3), not script objects [inferred: no script class; build order of `0xAEA680` is shell geometry, s3 278]. The world routing graph comes per tile (S2). Doors and stairs **are** objects (`Sims3.Gameplay.Abstracts.Door`, `Sims3.Gameplay.Core.Stairs`) [verified decompile class names] whose portals and footprints are added in their init (A4) | **stage order** S2 and S3 before S4 for every unit; inside S4 nothing, since doors and stairs live in the same stream and go live with the lot | mixed |
| C1 | current / next interaction target, destination lot | the head and queued interaction targets' lots, the route end lot, scheduled destinations | queue head for every stage; hurry (§3.3) when a household plan waits | [design] |
| C2 | objects in camera view | lots whose centre is inside the frustum within the D3 reach | after C1, by TTV | [design] |
| C3 | decor | objects with no footprint, no interaction and no slot children | **no separate class inside a lot** (§4.3); the only decor lever is the parked "decor later" option (§4.4) | [design] |

### 4.3 Dependency sets: what EA's lot load needs present together

| Dependency | What it means | Evidence | Tag |
|---|---|---|---|
| Stream order of phases | all creates, then all binds, then all post-loads, then all inits; nothing is initialised before the last post-load of the lot | 023 §1 steps 5-8, §9.2 (loader A keeps this order) | [verified] |
| In-stream references | records point at each other by index into the stream's object table; the graph is one stream | 035 §2.5, 023 §9.8 | [verified] |
| Cross-lot references | our `PageToken`, resolved by id in A3 fix-ups | 035 §4.1, 023 §9.2 | [verified design, built] |
| Init prunes routing references | `GameObject.Init(postLoad: true)` removes from `mRoutingReferenceList` (a list of Sims) every entry whose object id is not valid at that moment; the loss is silent | local decompile, `GameObject.Init` | [verified this pass] |
| Lot placement at init | `Init` calls `LotManager.PlaceObjectOnLot`, which asks the native location (lot, level, room) of the object: the lot record and its cell lists must exist | decompile; 023 step 7 | [verified] |
| Lot-level state | `Lot+SavedData` with the lot's alarm manager is inside the page | 013 | [verified 013] |
| Slot parenting (items on counters, in fridges) | the child's parent link and slot index; where it is stored (native component stream or script field) and whether create needs the parent first is **not read** | 020 §5 counts "objects that went with a parent" at page-out | **[open, G-648]** |
| Multi-tile objects | one object with one footprint over several tiles; no split | object model | [inferred] |
| Sims on or referring to the lot | page-out refuses any lot a Sim is on, routes to, holds a slot or queued interaction on | 020 §4, 016 §5 | [verified 020] |

**Answer: per-object go-live in dependency order is not safe; the lot must go live in one step.** Three reasons,
each sufficient: (1) EA's phase order means an early-initialised object's `OnStartup` runs against a lot whose other
objects have no script side yet, a state vanilla never produces [verified order; consequence inferred]; (2) the init
prunes references to anything not valid at that moment, so an order mistake is silent data loss, not a crash
[verified]; (3) slot parenting is unread (G-648). What *is* safe, and is already what loader A does: preparation in
any order across lots, EA's init sliced N per script tick **behind an unpublished lot** (rules of 023 §3.3: imposter
up, no Sim on it or within one cell ring, activation waits, saves finish it), then one publish (A5). Inside a lot
the stream order is EA's and stays EA's.

Consequence for the coordinator's classes: priority decides **which lot (and which stage) is next**, not which
object of a lot is first. Inside one lot there is nothing to gain from reordering, because nothing of it reaches a
Sim before the publish.

### 4.4 "Decor later" (parked option)

A lot could publish without its pure decor and get it later, if decor were written as a second page (docs/023 L2
chunked pages). Rules it would need: only for lots no household, selected or unknown-scope Sim is on, targets or
can see (camera viewer counts); only objects with no footprint, no interaction, no broadcaster, no slot children
and no reference from the main page; appearance behind fog or out of view. Gain: the publish of a decorated lot
earlier by the decor share of its sim time (unmeasured; docs/013 counts decor families but not their load cost).
Risk: footprints and interactions appearing after publish change routing and autonomy, so any object with either is
out by construction. **Parked** until M-2 shows decor's share of dense-lot time (G-649).

### 4.5 Expected effect of priority

- **Household time-to-usable** (decision to plan start, target outside D3): FIFO by distance would put a
  destination behind the lots already queued for the camera: 10 queued camera lots at 1.3-5.3 lots per second is
  2-8 s of extra wait [inferred from 023 §0]. C1 first removes it: the wait is the destination lot's own prep at the
  hurry budget (§5.2). With a hit (target known one lead ahead: a queued interaction, a scheduled trip, a route
  with ETA > 30 s) it is 0 [inferred].
- **Hitches:** priority does not change a piece's size; it changes which misses happen. Misses on C1 lots cost a
  household wait or a hurry stall; misses on C2 lots cost imposter time (camera) and, at finish-now, one stall.
  Putting C1 first trades camera imposter time for household waits, which is the rule's direction [design].

## 5. Stutter model and measurement

### 5.1 Worst per-tick cost

| Source | Today (L0, one call per lot) | Staged, no prediction | Staged + predicted | Tag |
|---|---|---|---|---|
| Lot page-in, ordinary | 12-40 ms + 8-40 ms next tick | budget (3 ms) + largest piece: stream read 4-20 ms (loader A alone) or one object (cursor reader) | same per tick; fewer hurries | [inferred 023 §3.1, §9.9] |
| Lot page-in, dense | 55-245 ms + 40-210 ms | 3 ms + 20-150 ms (loader A alone) or one object | same | [inferred 023] |
| Activation or plan waits on an unready lot | n/a in an EA world | rest of the lot at hurry: 20-455 ms | only on a miss | [inferred] |
| R-9 strip build (window slide) | n/a | one atomic main step per strip | same, scheduled on an empty tick | unknown (G-645) |
| LR-3 routing tile enter | n/a | one atomic sim step, route worker drained | same, scheduled | unknown (G-646) |
| Region / window lot shell `Lot_Load` | n/a | sync renderer create on main per lot | same, spread one per tick | unknown (G-647) |
| EA lot LOD stages at D3 | EA's, 20/35 ms slices, stage 0 up to 68 ms | same | same, started earlier at a lower rate (lead 10 s) | [community: Apex-measured, s3 278] |
| Far Sim go-live | n/a (built off) | `GoLiveOpsPerFrame` per frame | same | unmeasured (`farsimRestoreUs`) |

**Model:** with staging the worst tick is `max(budget + largest piece, largest atomic step, miss stall)`. Prediction
does not touch the first two; it turns the third from "every arrival" into "every miss". Expected:

- **p99:** set by the budget and EA's own stutter, not by our loads, once pieces are under ~4 ms (cursor reader).
  With loader A alone, dense-lot stream reads (20-150 ms) stay in p99 wherever dense lots stream [inferred].
- **p99.9 and max:** set by misses x rest-of-lot (20-455 ms) and by the three unknown atomic steps. The design's
  target: misses per hour of driving across D2 land under 5 for ordinary towns; a dense centre needs a lead of 60 s
  or more (023 §0: 0.24-0.96 dense lots per second against about 1 lot per second while driving), else imposters stay
  up for non-household lots and a household destination waits [inferred].
- **ms/s:** unchanged or slightly up (W2a, the predictor, the queue): about 0.1-0.3 ms/s for the predictor at 30
  sim-tick cadence [inferred]; the page-in sim ms is EA's work moved, not removed.

### 5.2 Household time-to-usable

At 3 ms per tick and 30 fps, an ordinary lot (20-80 ms of sim time today, 15-57 ms with loader A) takes 5-27
frames, **0.2-0.9 s**; a dense lot (95-455 ms) 32-152 frames, **1.1-5.1 s**; at 60 fps half that. Hurry at 12 ms per
tick: ordinary 2-7 frames (under 0.25 s), dense 8-38 frames (0.3-1.3 s), each tick a 12 ms hitch; finish-now: one
20-455 ms stall and no wait [inferred from 023 §0, §9]. With a predicted hit: 0 s and no stall. A household Sim's
in-window target (D3) is resident and stays at 0 s as in vanilla.

### 5.3 Measurement jobs

| Job | What | World | Arms | Metrics | Runs |
|---|---|---|---|---|---|
| M-1 | offline replay of recorded viewer and route tracks through the predictor (no game) | traces from earlier s3 harness runs plus synthetic drives | lead and weight grid | hit rate, `psWasteMB`, queue depth, TTV error | 0 game jobs |
| M-2 | docs/023 §6 probe timers per step and per stage, plus W2a parse share | AtlasPG or a stitched 4096 m test world (our generated worlds only, one job at a time) | small / median / dense lot, two cycles each | ms per step, largest piece, parse share | 2 jobs |
| M-3 | household drive across D2 land to a destination outside D3, camera following | same | A: EA L0 per lot on demand; B: loader A on demand; C: loader A + predictor | hitch p99 / p99.9 / max, `psMiss`, `psHurryMs`, household wait before plan, `lrUnrouted` | 3 arms x 2 = 6 jobs |
| M-4 | atomic steps: R-9 strip, LR-3 enter, shell load | same, once those are wired | one-way slide, tile enter | ms per atomic step on main / sim | 1-2 jobs |

A smoke job first (queue.ts runs it): per-arm switch read-back (`[Stream] Predict`, loader A `BudgetMs`), counters
non-zero, heavy tools off.

## 6. Hard stops and unknowns

| id | Item | Kind | Effect | Next |
|---|---|---|---|---|
| HS-PS-1 | Script read, create, bind, post-load and init are sim-thread-bound (VM, unlocked object map) | **ceiling**, verified | off-thread share 5-15%; ms/s cannot fall; dense centres need long leads | none: accepted |
| HS-PS-2 | The indivisible script stream read of EA's reader | ceiling until docs/035 reader takes the page | 20-150 ms piece on dense lots | cursor reader (docs/035 §10 levels) |
| HS-PS-3 | Atomic main / sim steps: R-9 strip, LR-3 enter, `Lot_Load` shell | unknown cost | may set max on their own | M-4; G-645..G-647 |
| HS-PS-4 | Boehm heap high-water: prepared-ahead graphs grow the script heap for good | memory, verified mechanism (045 §2) | caps prepared-ahead lots at 4 | cap in §2.3 |
| HS-PS-5 | EA lot LOD stages at activation are EA / Apex-owned | ownership | we only choose when | Apex coordination; lead 10 s |
| U-1 | slot parenting storage and create order | open | could force A1 order rules | G-648 |
| U-2 | hit rates of the predictor in real play | open | decides the tail | M-1, G-640 |
| U-3 | `AsyncLoader` request from a non-sim thread end to end | inferred | none: design uses the sim thread | G-641 |
| U-4 | queued interaction targets and their remaining time readable cheaply from the script half | inferred | C1 lead | G-642 |
| U-5 | W2a parse share | unmeasured | PS-7 go / no-go | G-643 |
| U-6 | per-object init cost tail (heavy `OnStartup`) | unmeasured | largest piece with the cursor reader | G-644, M-2 |

No item stops the design. HS-PS-1 is the honest limit: this design buys tail and wait, not throughput.

## 7. Packages

| Pkg | Work | Reuses | Effort | Game jobs |
|---|---|---|---|---|
| PS-0 | static checks: slot parenting storage and create order (G-648), LR-3 and R-9 step cost by instruction count and allocation (G-645, G-646), `Lot_Load` shell path cost (G-647), queued-interaction read (G-642) | REA / capstone on game-copy, decompile | 2-4 h | 0 |
| PS-1 | predictor core: TTV per (viewer, unit, stage), horizon, epochs, waste cap, counters; offline self-check with synthetic tracks and asserts | rings viewer list (029), LR-4 hop format | 3-5 h | 0 |
| PS-2 | ETA feed: LR-8 metres / speed from op 31 for out-of-window goals; in-window route length from EA's route object | LR-4 (built), LR-5 guard counters | 2-3 h | 0 |
| PS-3 | interaction and schedule feed: head + queued targets' lots and remaining time, career / school alarms | rings exempt-lot read (029) | 1-2 h | 0 |
| PS-4 | worker prep pipeline: W1 + RefPack on our worker for queued lots, page bytes held in the host, AsyncLoader key list issued from the sim thread one frame ahead | loader A W1 (built), 035 RefPack (built), 025 host | 3-5 h | 0 |
| PS-5 | one budget: sim and main ledgers, atomic-step scheduling, hurry, tie to the 049 §5 controller | loader A `BudgetMs`, s3 sim budget counters | 3-5 h | 0 |
| PS-6 | priority queue: classes C1 / C2, stage order S1-S6, lot-level publish only, household / selected / unknown-scope floor in code (`Fixes.HouseholdExempt` / `HhExempt` predicates) | loader A A5 publish | 2-3 h | 0 |
| PS-7 | W2a native pre-decode (only if M-2 parse share > 20%) | 035 core | 4-6 h | 1 |
| PS-8 | queues: smoke, M-2, M-3, M-4 definitions with read-backs and regex cases | s3 harness | 1-2 h | smoke 1 + M-2 2 + M-3 6 + M-4 1-2 (PS-7's job is M-2's rerun) |
| total | | | **22-36 h** (PS-7 included) | **10-12** on our generated test worlds (9-11 without PS-7) |

Order: PS-0 now (static); PS-1 and PS-3 offline; M-1 replay; PS-2 after LR-6/LR-8 are wired; PS-4, PS-5, PS-6;
M-2, M-3; PS-7 by M-2; M-4 when R-9's data half and LR-3 land. Every switch default off: `[Stream] Predict=0`,
`HorizonS`, `BudgetMs`, `HurryMs`, `WasteCapMB`, `Verbose=0`. Light key logs: `ps: req / hit / miss / cancel /
hurry / waste` per minute, the first five misses with unit and viewer kind, never a Sim name.

## 8. Household rule

- Preloaded content has **no sim effect** until the lot publishes (A5): it is out of the scene, out of reach of every
  Sim, its imposter up, no Sim within one cell ring, saves and travel finish or drop it first (023 §3.3) [verified
  rules, built in loader A]. Prepared-ahead bytes in the host or worker are not game state at all.
- A household, selected or unknown-scope Sim's targets are never below D3 and never shrink candidates (019 §T,
  049 §5); its plan waits for a publish and is never faked (H-2); hurry buys time for that wait and is the only
  place where a household Sim changes our cost, never its result.
- Prediction and priority only change **when** EA's own load runs, never what it loads or in which order inside a
  lot. Results for controlled Sims equal vanilla because their in-window world is fully loaded in EA's order before
  any of them can read it.
- `[Experimental] HouseholdToo=1` lifts nothing here: there is no relaxed path in this design.

## 9. Claims

- V-050-1 `AsyncLoader` request `0x729E10` (vtable `0xFFD388` slot `+0x34`) and the no-callback form `0x729CD0`
  (slot `+0x20`) have no direct callers; `0x729E10` takes `g_AsyncLoaderLock 0xFFD2DC` via `0x4E16F0` first and
  reaches the resource manager through the plain global `[0x11C78D8]` (`0x4AFD20`). (capstone, Steam 1.67)
- V-050-2 `GameObject.Init(postLoad: true)` prunes `mRoutingReferenceList` (a `List<Sim>`) of entries not valid at
  that moment, then runs `OnLoad`, `LotManager.PlaceObjectOnLot` (native `GetLocation`), `OnStartup` and the
  components' `OnLoad` / `OnStartup`. (decompile read)
- V-050-3 Doors and stairs are script object classes (`Sims3.Gameplay.Abstracts.Door`, `Sims3.Gameplay.Core.Stairs`).
- I-050-1 Walls, floors, fences and roofs load with the lot shell, not as script objects.
- I-050-2 Per-object go-live breaks vanilla equality (phase order, silent pruning); lot-level publish is required.
- I-050-3 A native record pre-decode (W2a) is possible off thread with our reader; its gain is unmeasured.
- I-050-4 Staged + predicted loading moves the page-in tail from 55-455 ms per dense lot to the budget plus one
  piece, with misses and atomic steps as the remaining max.
- I-050-5 Household wait before a plan to an unready lot: 0.2-0.9 s ordinary, 1.1-5.1 s dense at 3 ms per tick and
  30 fps; 0 on a hit.

## 10. Gaps (registered in docs/030)

G-640..G-649: predictor hit rate in real play; AsyncLoader request from a worker end to end; queued interaction
targets readable cheaply; W2a parse share; per-object init cost tail; R-9 strip step cost; LR-3 enter step cost;
region / window shell `Lot_Load` cost; slot parenting storage and create order; decor share of dense-lot time.

## 11. Method

Docs read by `git show` from their newest branch; one capstone pass (`pefile` + `capstone`, `.text` of a game-copy
copy of TS3W.exe, E8 rel32 caller scan and data-reference scan for the three addresses of V-050-1); grep of the
local script decompile for V-050-2 / V-050-3. No game, CAW or Apex run. No EA code or decompiled text is copied
here; addresses and behaviour only.

## 12. Build (branch `feature/predictive-streaming-1127`, 2026-11-27)

Coordinator go 2026-11-27: PS-0, PS-1..PS-6 and PS-8; PS-7 parked until M-2. Every switch off by default
(`[Stream] Predict=0`); no game run; queues dry-run only.

### 12.1 PS-0: static checks (decompile grep of the local copy, no code copied)

| Gap | Result | Tag |
|---|---|---|
| G-648 slot parenting | The script side holds **no** persisted parent: parenting is native object state reached only through internal calls (`ScriptCore.Slots`: `Slots_AttachToSlotImpl`, `Slots_GetParentIdImpl`, `Slots_GetParentSlotImpl`, `Slots_DetachFromParentImpl`). Of 267 `ParentToSlot` uses in the gameplay assemblies none sits in an `OnLoad` body except an effect re-parent (`Fire`), so a slotted child is re-attached by the native create from its stream, not by script init [verified: grep; native storage inferred]. **Closed for this design by construction:** loader A creates in EA's stream order (A1 = the `0xC70320` loop), the predictor never reorders inside a lot, and nothing publishes before A5. Stays open only for "decor later" (§4.4), which would split a stream. | verified (script side), inferred (native) |
| G-642 interaction targets | `InteractionQueue.InteractionList` (public enumerable), `GetHeadInteraction()`, `Count`; `InteractionInstance.Target` (public, `IGameObject`) and `GameObject.LotCurrent`. All public: the feed needs no reflection. Remaining time of the interactions ahead is not exposed; the feed uses 0 for the head and a fixed 60 s per queued entry ahead [design, M-1 calibrates]. | verified |
| PS-2 route feed | `RoutingComponent.GetCurrentRouteAction()` (public); a walk or drive is a `FollowRouteAction` with `RouteToBeFollowed` (public `Route`); `Route.GetDestPoint(out Vector3)` and `Route.GetDistanceRemaining()` (public, native). EA's speeds are not exposed as constants: the feed uses walk 1.5 m/s and car 12 m/s [inferred, M-1 calibrates]. | verified (API), inferred (speeds) |
| PS-3 schedule feed | `SimDescription.Occupation.HoursUntilWork` (public virtual float), `Occupation.CareerLoc.Owner` (the `RabbitHole`, public readonly) -> `LotCurrent`; `SimDescription.CareerManager.School` (public) is an `Occupation` too. | verified |
| G-645..G-647 atomic steps | not sized: their cost depends on cell, tile and lot content and none of the three is wired into a live path yet (R-9 data half, LR-3 and region shells). Left to M-4; the budget (PS-5) schedules them as atomic steps when they land. | open |
| G-641 AsyncLoader | not needed by the build: PS-4 warms the world file in the OS file cache from our worker (plain `ReadFile`, no EA call); EA's own reads then hit the cache. The resource prefetch through `0x729E10` stays a later option. | n/a |

### 12.2 What is built

| Pkg | Where | What | Check |
|---|---|---|---|
| PS-1 | `mods/atlas/src/PredictCore.cs` | TTV (standing, on a route with the path factor, camera pan), view cone, planner with route epochs, cancellation, C1 / C2 / C3 order by weighted TTV inside the horizon, forgetting paged-in targets, a target cap per viewer | `node tools/selftest/predict/run.ts` (46 checks, with PS-5 / PS-6) |
| PS-2 | `Predict.cs` `AddSim` | route goal and path metres from `FollowRouteAction.RouteToBeFollowed`, walk / car speed by `Sim.Parent is Vehicle`, route end lot via `LotManager.GetLotAtPoint` as a C1 target with ETA = metres / speed. The LR-4 tile route (op 31) is not on Atlas main: hops for out-of-window goals join when `feature/long-route-build-1127` merges | build |
| PS-3 | `Predict.cs` `AddSim`, `Schedule` | head and queued interaction targets' lots (ETA = 60 s per entry ahead + walk), work / school start within one sim hour (`HoursUntilWork`, rabbit hole lot) | build |
| PS-4 | `native/atlas/predict.inl`, `predictcore.h` | group 12 `stream`: switches, read-ahead worker (warms the world file's ranges of a born lot in the OS file cache, own handle, bytes dropped), per-minute cap, cancel, counters, largest free block; index and buffer freed at world quit | `native/atlas/test-predict/build.cmd` (26 checks) |
| PS-5 | `PredictCore.Budget`, `Hurry`, `Retention` | one speculative start at a time, 1 s gap, frame-target gate (tick sampling not wired in game: loader A's `BudgetMs` already paces the slices), one atomic step per tick (no atomic step is live yet), household hurry after `HurryMs`, retention gate | selftest |
| PS-6 | `Born.Tick`, `Predict.Plan` / `Next` | reactive reasons checked in the planner's order; with none, the planner's head lot as a speculative page-in; a lot still publishes in one step (loader A) | build; M-1 replay |
| M-1 | `tools/predict-replay.ts`, `tools/selftest/predict/Replay.cs` | synthetic town and tracks (drive, dense-drive, walk-queue, camera-pan, camera-jump tour) or recorded track files; reactive vs predict; keep vs always-demote | `node tools/predict-replay.ts --check` |
| PS-7 | - | parked until M-2 | - |
| PS-8 | sims-3-modernization queue (dry run) | §12.5 | `queue.ts --dry-run` |

Switches: `[Stream] Predict=0` (off), `ReadAhead=1`, `HorizonS=30`, `HurryMs=2000`, `WasteCapMB=16`, `Retain=1`,
`TriggerMB=1200`, `ResumeMB=1400`, `Verbose=0`; everything below `Predict` acts only with `Predict=1`. Needs
`[PagedLots] Probe=1` and `BornPaged=1` (born lots are the only lots that page in during play on Atlas main).

Log lines (light): `atlas:stream start version 1 Predict=.. ReadAhead=.. HorizonS=.. HurryMs=.. WasteCapMB=.. Retain=..
TriggerMB=.. ResumeMB=.. Verbose=.. born=..` (read-back), `atlas:stream script on version 1 native 1 ...`,
`atlas:stream pick lot=0x.. predict C1|C2|C3 target|route|near|camera ttv=..` and `atlas:stream reactive lot=0x..
why=..` (first five each), `atlas:stream hurry waited=.. ms why=..`, `atlas:stream retain pressure|clear
largest-free=.. MB`, `atlas:stream warm-refused lot=0x.. code ..`, `atlas:stream index loaded entries=.. bytes=..`,
`atlas:stream summary-script ...` once a minute and at world quit (sizes: viewers, ids, warmed, lots), `atlas:stream
summary (world quit) ...` (native sizes: index entries and KB, ring, buffer KB). Born's own `atlas:born pagein
lot=0x.. why=predict ..` line carries the reason of every speculative page-in.

### 12.3 M-1 results (synthetic, `node tools/predict-replay.ts --check`, horizon 30 s)

Lot-seconds: one per needed lot that is not live, per second. Ordinary lots 0.5 s, dense 3 s of loader time.

| Scenario | Policy | Page-ins | Wasted | Household misses | Household wait | Camera misses | Imposter |
|---|---|---|---|---|---|---|---|
| drive (car, 96 m grid, 15% dense) | reactive | 115 | 15 | 0 | 0 | 99 | 193 |
| | predict | 156 | 56 | 0 | 0 | 0 | 0 |
| dense-drive (64 m grid, 60% dense) | reactive | 190 | 15 | 95 | 2,315 | 213 | 1,811 |
| | predict | 215 | 28 | 48 | 279 | 147 | 1,187 |
| walk-queue | reactive | 16 | 1 | 0 | 0 | 15 | 19 |
| | predict | 22 | 7 | 0 | 0 | 0 | 0 |
| camera-pan (25 m/s) | reactive | 84 | 10 | 0 | 0 | 72 | 477 |
| | predict | 122 | 48 | 0 | 0 | 56 | 183 |

Reading [inferred, synthetic]: on ordinary land the reactive rule (FarM 250 m against a 150 m need) already keeps
household Sims served; prediction removes the imposter time and costs extra page-ins (+35-45%, wasted 7-56 lots per
run). In a dense centre the reactive rule falls behind and prediction cuts the household wait by 88% (2,315 to 279
lot-seconds) without removing it: the loader rate is the limit (HS-PS-1). Horizon 10 s halves the waste and keeps
most of the gain (dense-drive 300 lot-seconds); 60 s adds waste for little. Default stays 30 s until real tracks.

### 12.4 Not built, and why

- AsyncLoader resource prefetch (G-641): the read-ahead warms the file cache without an EA call.
- Tick sampling for the frame-target gate: no per-tick hook in the script half; loader A paces its own slices.
- (closed 2026-11-27) A speculative page-in in flight that a household Sim then needs is promoted in place
  (`PredictCore.InFlight`, `Predict.Recheck` in `Born.PageIn`): its reason becomes the household reason, `HurryMs`
  counts from the promotion, the page-in line and back-off see the household reason; `atlas:stream promote lot=0x..
  why=..` and `promoted` in the summary.
- Demotion actuators for the retention policy (§13): no live page-out of a born lot exists; the gate and its log lines
  are live, the demotion order is in the core with its checks.

### 12.5 PS-8 queue (dry run only)

Queue and repro entries live in sims-3-modernization (Atlas game tests run from its harness); see the PS-8 line in
PLAN.md for the branch. Dry run only until M-2 is approved.

## 13. Keep, don't drop (Rodney 2026-11-27)

Every household location stays at full detail, or as high as memory allows, and is demoted only when memory gets
tight, least important first. This changes the docs/049 §5 controller from "size each window to the budget every
cycle" to "fill, then hold, then shed by watermarks". **docs/049 §5 cross-reference (add when
`research/multi-window-1127` merges):** "Shrinking follows docs/050 §13: watermarks on the largest free block,
cost-weighted LRU demotion order, never sim-required data of a household location; promotion by predicted camera
target."

### 13.1 Watermarks

| Mark | Default | Meaning |
|---|---|---|
| safety line | 800 MB | the s3 Error 12 line; never planned against |
| reserve | +300 MB | spikes: Edit Town, CAS, saves, HS-1 transients [inferred sizes, docs/039, 044] |
| margin | +100 MB | measurement noise and one slice of work |
| **TriggerMB** | 1,200 MB | largest free block below it: demotion starts, in slices |
| **ResumeMB** | 1,400 MB | demotion stops; when the candidates cannot reach it, demotion stops at TriggerMB (demoting what cannot reach the mark costs a later wait for nothing) |
| promote | ResumeMB + 150 MB | promotion runs, never taking headroom under ResumeMB |

Slices: at most `SliceMs` (4 ms) of main-thread work per tick, scheduled by the §1.4 budget like any main-thread
step. Speculative page-ins (they create script objects, which never return address space) do not start while
demoting or under TriggerMB + 150 MB.

### 13.2 Demotion order (cost-weighted LRU)

1. Outer content rings of locations not viewed for the longest.
2. Render-only data of non-camera locations, down to sim-only (imposters, render state).
3. Far stand-ins (docs/041).
4. **Never:** sim-required data of a household location; anything of the location the camera is on; anything whose
   demotion frees no address space in this process (§13.3).

Within a rank: `score = address MB freed / main-thread ms to free x (1 + minutes since last viewed)`, highest first.
Camera-jump likelihood enters through the age term (most recently viewed goes last) and, for promotion, through
`Likely` (the planner's camera prediction; recency in this build).

### 13.3 What actually frees 32-bit address space

| Data | Lives in | Demotion returns to the 32-bit space | Tag |
|---|---|---|---|
| Script objects (Sim, object, lot script state) | Boehm heap of the Mono VM | **0 MB, ever**: the heap is a high-water mark, never returned; freed objects only make room inside it | verified (docs/045 §2) |
| Native CPU copies in EA's heap (object and component blocks, lot cell lists, routing records, imposter cores) | EA allocator (or S3SS's mimalloc hook) | reusable inside that heap; address space comes back only when whole segments are released, which EA's allocator does not [inferred]. Headroom for regrowth, not a larger free block | inferred |
| Our own separate allocations (terrain tile cache pieces, height pager bands, paint pager block cache) | `VirtualAlloc` / mapped views of ours | **all of it, at once**: the best MB per ms | verified design (docs/044) |
| Scene models and textures | GPU and render copies in the Apex 64-bit bridge; CPU-side resources in EA's heap | bridge side 0 here; CPU side as EA's heap; in-process share unmeasured (G-567) | community (Apex) / inferred |
| Data in the 64-bit host (long-route tiles, far descriptions, terrain copy, paint blocks, raw pages) | `atlas-oop.dll` in the restart host | **costs nothing here: never demote** | verified (docs/025, 044, 045, 046) |

Consequences: (1) demote our own separate allocations first wherever the rank allows (only they grow the largest
free block at once); (2) script objects are the last thing to create speculatively and never a demotion target for
memory; (3) EA-heap demotions buy room for regrowth, so a later controller reads headroom as the largest free block
plus the reusable share it tracks (this build reads the largest free block only: conservative); (4) retain-then-free
fragments EA's heap into holes that never merge; the restart host stays the backstop when the largest free block
falls under the safety line despite free memory inside the heaps.

### 13.4 Camera-jump wait: keep vs always-demote

M-1 camera-jump tour (`node tools/predict-replay.ts`): three household locations, camera jumps every 90 s, 20 jumps;
each location has an outer ring (60 MB, 12 s to restore), render-only data (40 MB, 6 s), a stand-in (10 MB, 2 s) and
sim-required data (80 MB, never demoted).

| Headroom with nothing loaded | Keep, don't drop | Always demote on leave |
|---|---|---|
| 2,100 MB (all fits above the trigger) | **0.0 s** mean wait, 0 demotions | 15.3 s, 38 demotions |
| 1,800 MB | **0.0 s**, 0 demotions | 15.3 s, 38 |
| 1,650 MB (cannot reach ResumeMB) | **11.4 s**, 21 demotions | 15.3 s, 38 |

[inferred, synthetic] Under always-demote a returned-to location waits for its whole non-sim content: for a 512 m
tier that is 9-20 lots at 0.5-3 s each, 4.5-60 s with imposters standing in. Keep waits 0 while memory holds every
location and, under pressure, only for the outer rings of the locations viewed longest ago.

### 13.5 Built (PS-5 / PS-6, off with `[Stream] Predict=0`)

`PredictCore.Retention` (watermarks, slices, order, never-list, promotion, speculative gate) with its self-checks;
`[Stream] Retain=1`, `TriggerMB`, `ResumeMB`; the game reads the largest free block every 2 s (`StreamHeadroom`),
logs `retain pressure` / `clear` crossings and holds speculative page-ins under pressure. Demotion actuators wait
for something to demote: the docs/049 windows (MW packages), the terrain tile cache budget and the imposter pager.
