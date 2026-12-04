# 023. Page-in rate: steps of a lot page-in, threads, slicing, lots per second, cell size (2026-11-26)

See also docs/071 (layered tile page-out: lots and Sims leave the tile first).

Static design for docs/019 §T.2 ("1-2 lots per second while driving") and docs/020 (P1 probe). Static only:
`TS3W.exe` 1.67 (Steam) in the Ghidra project of sims3-modernization (headless, read-only, three decompile runs,
about 130 functions), capstone for the host method table and two vtables, the local script decompile. No game
run, no code. Earlier reads are cited, not repeated: docs/016, docs/020, docs/021 here; s3 docs/28 §5, docs/38,
docs/39, docs/45, docs/50, docs/278.

Tags: [verified] = read in the disassembly, the decompile or the decompiled script code (local only);
[inferred] = reasoning, not read or not run. **No time in this doc is measured.** Every ms figure is an
estimate until the timers of §6 have run.

## 0. Verdict

- **Throughput: yes for ordinary lots, no for dense ones.** An ordinary lot (130 objects, 116 KB page) is
  20-80 ms of sim-thread time, a dense lot (700 objects, 0.5-1 MB page) 95-455 ms [inferred, §4]. At 2-4 ms per
  frame and 30-60 frames per second that is 1.3-5.3 ordinary lots per second at the middle estimate, and
  0.24-0.96 dense lots per second. Driving needs about 1 lot per second on average, so suburbs hold and a dense
  centre needs a lead of 60 s or more, or imposters stay up after arrival.
- **Hitch-free: not with one call per lot.** `0xC70320` is one native call and the script side has two more
  blocks that EA runs without a budget (§1, §3). Unsliced, an ordinary lot is two stalls of 12-45 ms; that is
  10 times the frame budget. With our own create loop the largest piece left is the script stream read
  (4-20 ms ordinary, 20-150 ms dense). Under 4 ms per piece needs pages cut into small streams, which is a P2
  format item.
- **Off the sim thread: little.** File read, checksum, index parse, id check against a snapshot and the resource
  prefetch can leave; together 5-15% of a lot [inferred]. Script read, object create, bind and init are bound
  to the sim thread by the script VM and the object service. Models and textures are not part of a page-in at
  all: they load at scene add, through EA's asynchronous loader.
- **A lot is not usable half-loaded and does not need to be**: it stays out of the scene (imposter up,
  docs/021) and out of reach of every Sim until its last piece is done (§3.3).
- **Cell size (coordinator's question): 128 m cells for the near levels, 512 m squares for the far levels,
  a lot belongs to the cell of its centre.** Accepted, with two corrections: the cell size does not change ms
  per lot or lots per second for a given reach, and the per-Sim minimum is set by a 3 x 3 block of cells, not by
  one cell (§5). docs/019 §T and §H carry the new sizes.
- **Own loader for region lots (§9, Rodney 2026-11-26): go, as a staged build.** EA's `0xC70320` stays for
  main-world lots. Ours runs the script stream read on the second script thread and attaches in slices of a
  few objects: sim-thread share 15-57 ms per ordinary lot instead of 20-80 (about 30% less), largest piece one
  object instead of one stream. Native object construction stays in the attach step: detaching it buys 3-9 ms
  for an audit of 15 component classes.
- **Static checks of §9.7 done (§9.8, 2026-11-26).** EA's reader is not a field copier: its record path runs
  every object's constructor, formatter code, delegate lookups and 25 stream calls that share one unlocked
  handle cache with the sim thread. Build B stays possible, but only with a lock on the stream calls, a class
  allow-list per page and the delegate records moved to the attach step, or with a reader of our own. Proxies
  park with a state value in the host's own pending node, no hook. `PostLoad` does not run in `0xD80BC0`
  (correction to step 8).
- **Multi-tick check (§9.9, 2026-11-26): build A covers both L0 stalls except one piece.** Stall 1 (steps
  1-7) and stall 2 (step 8) become slices of a few objects; what stays whole is the managed read of one script
  stream (4-20 ms ordinary, 20-150 ms dense) when build B does not take the page. Split: a cursor reader of our
  own (K records per slice, fix-ups instead of EA's recursion), which also serves build B.
- **Next: the probe timers of §6**, on three lots (small, median, dense), two cycles each. They replace every
  estimate of §4.

## 1. The steps

Order as the game runs them when the probe calls lot vtable `+0x24` and then the scene half (docs/020 §2).

| # | Step | Code | Tag |
|---|---|---|---|
| 1 | Open the object list: resource (`0x4D1A5589`, lot id) of the page package through the stream context | `0x7D8290` at the top of `0xC70320` | [verified 016] |
| 2 | Version table, lot transform compare, native reference table `0x7D47B0` | `0xC70320` | [verified 016] |
| 3 | **Script begin.** Section pass `0x937260` -> script context slot `+8` `0x950240` -> `0x94FF00`: opens (`0x06B981ED`, 1) through the package (vtable `+0x34`), takes its size, allocates a buffer (`0x405410`) and reads the **whole stream** into it, then host `+0xE8` `0x769B80` wraps it in a memory stream ("Scripting/TempMemStream") and invokes `LoadSaveManager.BeginLoadObjects` | `0x94FF00`, `0x769B80` | [verified] |
| 4 | **Managed read.** `BeginLoadObjects` makes a `PersistReader` and calls `Load`: class table, object table, resource key table, then `ReadObjects`: two loops over **every** record (precreate, then create). One managed call, no yield (LoadSaveManager.cs:236-249, PersistReader.cs:56-108, 254-277) (corrected 2026-11-26: the script read can leave the sim thread, on the s3 `[MonoThread]` second script thread; §9.1) | script | [verified] |
| 5 | **Native create loop.** Per object: header read (`0x4DD660`), `ObjectService_CreateFromStream 0x939B60`, on failure script message `0x7E44AD3`, progress tick `0xC5FB60`. The loop keeps its state in locals and appends the created object to a local list (`0x8621C0`) | `0xC70320` (call at `0xC71067`) | [verified] |
| 5a | Inside `0x939B60`: `ReserveId 0x9399F0`; component type list (at most 32, `0x938B10` each); spec key read; spec resolve `0x93BD50` (for an object definition: `0xC6E490`, a **synchronous** resource manager get, slot `+0xC`); `Object_Allocate 0x9361D0`; components from the stream `0x935A70`; event `0x27` (veto); event 1 or `0x935E30` (component `+0x18`, event 7); map insert and event 4 (`0x939830`) | `0x939B60` | [verified; s3 docs/50 row C agrees] |
| 5b | The script component's part of 5a only **queues** (id, index, stack index) or (id, class name) in the script context | `0x950280` | [verified s3 50] |
| 6 | **Script drain.** End pass `0x936DF0` -> slot `+0xC` `0x94FB60` -> `0x94EF80`. Per queued entry: host `+0xEC` `0xD7EC50` (bind) and, with a stack index, host `+0xF0` `0xD74390` (`LoadObjectStack`). Then host `+0xF8` `0x769470` (`EndLoadObjects`), release of the reader, then host `+0xE4` for each class-name entry | `0x94EF80`, `0x94FB60` | [verified] |
| 6a | Bind `0xD7EC50`: new `ScriptProxy` object and constructor, `Simulator.RefObj`, `LoadSaveManager.BindLoadedObject` (takes the record by index, `ScriptProxy.Load` only stores the target), `ScriptProxy.get_Target`; then the proxy is queued in the host (`0xD736F0` on `host+0xBDC`). Four managed invokes per object, **no init** | host method table `+0x1624` `BindLoadedObject`, `+0x162C` `LoadObjectStack`, `+0x1638` `RefObj`, `+0x163C` `DerefObj`, `+0x1640` `get_Target`, `+0x1644` `Load`, `+0x1648` `PostLoad`, `+0x164C` `CreateLogic` (lookups at `0xD7E7A7..0xD7E8A3`) | [verified] |
| 6b | `EndLoadObjects`: `ExecutePostLoads` walks every record once (`IPersistPostLoad`, `IRenamePostLoad`), disposes the reader, clears the statics (LoadSaveManager.cs:377-392, PersistReader.cs:109-140) | script | [verified] |
| 7 | Per created object lot vtable `+0x30` `0xACDFC0`: lot slot `+0x74`, `0xACD140` (object id into the lot's cell lists per level, `0xACCD00`, and `0xC89730`), `0xAB4630` (world call `0xC8ADD0`, lot flags `+0x425` and `+0x334`, object event 9). Objects flagged `0x400000` are destroyed instead | `0xC70320` tail | [verified calls; what the two flags trigger later is not read] |
| 8 | **Script init, in the next simulate pass.** Bind left a node in the host's pending list (`host+0xBD8`, state 0). `ScriptHost_ScriptTick 0xD80BC0` only moves it: state 0 becomes 1 and (id, node) goes into the init map `host+0x1708` (`0xD80C60..0xD80C75`). `0xD7FE80` (two call sites in `MonoScriptHost_Simulate 0xD81840`: `0xD81D14`, `0xD81EFD`) walks that map, makes a task state for `ScriptProxy.PostLoad` (`CreateLogic` when the node carries a class name) and runs it through `ScriptHost_RunTask 0xD7F000`. **One loop over all entries, no budget** (it runs while `host+0xC10` is 1). `PostLoad` is `Init(postLoad: true)`: for a game object `OnLoad`, `LotManager.PlaceObjectOnLot`, `OnStartup`, then `OnLoad` and `OnStartup` of every component (ScriptProxy.cs:261-273, GameObject.cs:6157-6182) | `0xD80BC0`, `0xD7FE80` | [verified §9.8.2, corrected 2026-11-26: the first version of this row had `PostLoad` inside `0xD80BC0`, from reading `+0x1648` against the wrong base] |
| 9 | Object names `0xC71740` | probe, as `Lot_LoadObjectLayer` | [verified 020] |
| 10 | **Scene add** `0xAC1130`: script message scope, `Lot_UpdateObjectSceneNode 0xABFAC0` per object: a deferred LOD record (`0xABEFE0`) or the lot renderer call `0xAB1730`. Model and texture requests start here | s3 docs/28 §5 | [verified 28; decompile re-read here] |

Two facts change docs/016 §4 and docs/019 §T.2:

- **The managed cost is split over three places**, not one "bind, post-load": the stream read in step 4 (before
  any native object exists), bind and persist post-loads in step 6, and the gameplay init (`OnLoad`,
  `OnStartup`) in step 8, in the next simulate pass. Host slot `+0x19C` `0xD77920` (single-object register)
  calls `RefObj` and `get_Target`, not `PostLoad` [verified §9.8.2; corrected].
- **EA times the script part itself.** `0x94FF00` and `0x94EF80` start and stop a stopwatch in the script
  context (`ctx+0x48` start, `ctx+0x50` 64-bit sum, `ctx+0x58` = 1 for `rdtsc`, else the performance counter;
  `0x408700`, `0x4F3220`) [verified for the drain; the begin calls the same two functions, its `this` not read].

## 2. Thread, locks and cost per step

"Sim" = the sim thread, where the probe's script task runs. Cost columns are per lot.

| Step | Thread needed | Locks | Allocations and loops | Off the sim thread? |
|---|---|---|---|---|
| File bytes of the page (read, CRC, index) | none: plain file I/O. Today the probe does it on the sim thread (`LastPage`: `ReadAll` + `Crc32`) | none | one buffer of the page size | **yes, all of it** (worker) |
| 1-2 object list open and reads | caller (sim). The package reads through EA's package code | `g_PackedFileLock 0xFB24F8` during a record open and decode (s3 docs/39) [verified 39] | record buffer; RefPack decode when the record is compressed | no, but it becomes a copy from the file cache when a worker read the file first [inferred] |
| 3 script stream read | caller (sim) | as above | one buffer of the stream size (median 18 KB, 90th percentile 75 KB, largest 160 KB: 15-16% of the page, docs/013) | same as above |
| 4 managed read | **sim only**: one script VM context per thread, the five `LoadSaveManager` statics (docs/016 §3), the script heap | none; the allocations can start a collection | every script record of the lot; two passes; field by field through the interpreter | **no.** A pre-parse on a worker cannot build script objects; it could only re-encode the stream, and EA's reader is the consumer |
| 5 native create | **sim**: the object service map is written without a lock (s3 docs/45 row "insert") | lot critical section `lot+0xD0` held by the caller (docs/020); `g_ResourceLock 0xFB2CD0` inside the object definition get | per object: 1 object block, one block per component, two small vectors ("Objects/SpecificationFields", "SpecificationStorage"); 3 events through the listener chain `0x936C90` | no. The object definition get can be made a cache hit ahead of time (§2.1) |
| 6 bind, post-loads | **sim only** (managed invokes) | none | per object 1 `ScriptProxy` + 4 invokes; one pass over all records | no |
| 7 lot cell lists | sim | lot critical section | cells x levels of the object's bounds | no (microseconds) |
| 8 init tick | **sim only** | whatever the scripts take: portal and footprint calls go through the routing lock `+0x918` (s3 docs/60), so a running route job can make this step wait [inferred, s3 docs/150] | per object: `OnLoad`, `OnStartup`, components; interactions, alarms, broadcasters | no |
| 9 names | sim | - | one read per object | no (small) |
| 10 scene add | sim, through the remote-call pump; the render side is the main thread (s3 docs/28 §5) | script message scope | per object one LOD record or one renderer call | not needed at page-in: a D2 lot is not active, EA's streaming adds it when the camera asks. Model and texture loads behind it are already asynchronous |

**Main / render thread:** no step needs it. A page-in is not `Lot_Load` (that one posts the renderer create to
the main thread and waits, s3 docs/38 step 3); the lot shell and its renderer are resident. The render thread
keeps drawing during a sim-thread stall. The main thread does take `lot+0xD0`, for one read each time
(§9.8.4): it waits for the length of one slice when the pager holds the lock [verified call chain].

### 2.1 What can be done ahead, off the thread

| Item | How | Gain per lot | Tag |
|---|---|---|---|
| File read | A worker reads the whole page file (and keeps the buffer until page-in so the file cache holds it). The sim-thread reads of steps 1 and 3 become memory copies | cold disk: the whole seek and read (1-50 ms by device); warm: nothing | [inferred] |
| Checksum, header, package index | Move `LastPage` (`ReadAll`, `Crc32`, `Dbpf`) to the worker; the sim thread gets "page good" and the resource sizes | 0.2-2 ms (CRC-32 of 0.1-1 MB plus the read) | [verified that the probe does it on the sim thread today] |
| Decompression | Write pages with uncompressed records, or let the worker inflate into a second file. EA's writer decides today; the record flags of a real page are not read | 0-3 ms | [open, first page] |
| Id clash check (docs/016 §4 step 6) | Worker against a snapshot of live ids, recheck of the hits on the sim thread | microseconds | [inferred] |
| Object definition resources | The page's resource key table (`0x05ED1226`, docs/020 V-020-2) names them. Ask `AsyncLoader` for each (`0x729E10` / `0x729CD0`) one frame ahead: read and decode run on the loader's I/O and job threads, the factory step on the frame that services the loader (s3 docs/39 §1.4, §2.2). Calling the request from our own worker is not shown safe; from the sim thread it costs a queue insert | removes synchronous misses in step 5a (each a read + decode under two global locks); after a world load most definitions are cached, so the gain is for object types the session has not met | [verified 39 for the path; inferred gain] |
| Models, textures | Not needed for D2. For the D2 to D3 step EA's scene add requests them asynchronously and finalizes in a 5 ms slice (`0x7297C0`, s3 docs/278) | - | [verified 278] |
| Pre-parse of the script stream | Not possible in a way that saves sim time (table above) | 0 | [inferred] |
| Order and budget | Worker sorts lots by time to view and hands the sim thread one prepared lot at a time | - | design |

**Off-thread share: 5-15% of a lot's cost on a warm file cache** (file, checksum, part of the resource gets), more
only on a cold disk. The rest is the script VM and the object service.

## 3. Slicing the sim-thread part

### 3.1 Where the call can be cut

| Level | What we call | Largest piece, ordinary / dense lot | Needs | Tag |
|---|---|---|---|---|
| L0 | `0xC70320` once (the probe today) | steps 1-7 in one piece 12-40 / 55-245 ms, then step 8 on the next tick 8-40 / 40-210 ms | nothing | [verified structure] |
| L1 | Our own loop instead of `0xC70320`: its body is small and each part is already an EA function. Frame 1: steps 1-3 and 4 (section pass `0x937260`). Frames 2..k: N objects each through `0x939B60` (the same 11 arguments, `ret 0x2C`). Last frame: end pass `0x936DF0`, slot `+0x30` per object. The stream context, the I/O set and the reader live on the heap between frames | step 4: 4-20 / 20-150 ms; step 6: 4-10 / 15-45 ms; step 8: as L0 | no hook. Between frames the native objects exist without a script object: `GetProxy` does not return them, the object service does by id. The `LoadSaveManager` statics stay set, so **no save, load, travel or Edit Town may start between frames**: the pager finishes the lot in one go when one is asked for (same thread, so it can) | [inferred], probe |
| L1b | Spread step 8 by spreading step 6a: bind N objects per frame from our own loop (host `+0xEC` per entry), so each script tick finds only N new proxies | N x 60-300 us | no hook. **Not** a detour on `0xD80BC0`: S3PP's SimulatorStageProfiler detours that entry and s3 `[HostMapIterFix]` patches a call site inside it (s3 docs/68). Changes EA's order (all binds, all post-loads, all inits) unless the proxies are parked first (§9.2) | [inferred], risk |
| L2 | **Chunked pages**: page-out writes the lot as K small pages (16-32 objects each, own script stream), page-in loads one chunk per frame through plain `0xC70320` | every step scales with the chunk: 2-8 ms | docs/016 I-016-3 (vector bounds swapped for the save call), and a rule for references between chunks: our object token resolves by id, so a reference into a chunk that is not loaded yet needs a second pass or an order without cycles. P2 format work | [inferred] |

Safe yield points today, without any new code path: **between lots**, and **between the call and the next script
tick** (EA's own seam). Inside `0xC70320` there is none: a script task cannot sleep under a native frame.

### 3.2 What is not sliceable in EA's code

- Step 4, the managed read of one stream (`PersistReader.Load` is one call; driving its private per-record
  method by reflection over frames is possible on paper but keeps EA's reader and statics open across frames).
- Step 6b, the persist post-loads of one stream.
- Step 8 without L1b.

So the stream is the unit of indivisible script work, and only smaller streams (L2) bring every piece under the
frame budget.

### 3.3 Half-loaded lots

A lot between its first and last piece must be invisible, and it is, if the pager keeps four rules:

1. **Not in the scene.** The scene add (step 10) is not part of page-in; the lot stays inactive (`lot+0xC1` = 0)
   and shows its imposter (docs/021 §2). `lot+0xBA` is kept clear so nothing rebuilds the imposter from a
   half-filled lot (docs/020 §9).
2. **No Sim there.** A D2 lot is at least one cell ring from every D3 cell; NPC Sims of the cell are not
   instantiated before D3; a household route raises its destination before the plan (docs/019 §T.5).
3. **Activation waits.** If the camera or a Sim asks for the lot while pieces are missing, the pager finishes
   that lot at once (queue head) and only then lets `Lot_SetActive` through. The cost is one stall of the size
   of the rest of the lot.
4. **Save, travel, Edit Town, quit:** finish or drop the lot in flight first (L1), never across.

Under these rules nothing reads a half lot, so there is no "usable half-loaded" case to design.

## 4. Estimates

Sizes [verified, docs/013]: 92 / 82 / 119 lots hold 11,948 / 11,132 / 11,336 objects (Sunset Valley, Bridgeport,
Isla Paradiso): 95-136 objects per lot on average. Page 80-211 KB median, 425-478 KB at the 90th percentile,
0.7-1.0 MB largest; script records 15-16% of it. "Ordinary" below = 130 objects, 116 KB, 18 KB of script
stream. "Dense" = 700 objects, 0.5-1 MB, 75-160 KB of script stream.

Rates [inferred, no measurement behind them]: scripts run in the interpreter (s3 docs/04 F6); a managed invoke
from native costs 5-12 us; a record read 20-60 us; `OnLoad` + `OnStartup` of an object with its components
60-300 us; a native create with five to ten components 25-70 us.

| Step | Ordinary lot, ms | Dense lot, ms | After the off-thread work |
|---|---|---|---|
| File, CRC, index | 0.3-2 | 1-6 | 0 (worker) |
| 1-3 package reads | 0.3-1.5 | 1-5 | same, from the file cache |
| 4 managed read | 4-20 | 20-150 | same |
| 5 native create | 3-9 | 18-50 | same minus definition misses |
| 6 bind and post-loads | 4-10 | 15-45 | same |
| 7, 9 | under 1 | 1-5 | same |
| 8 init tick | 8-40 | 40-210 | same |
| **Sim thread, sum** | **20-80, middle 45** | **95-455, middle 250** | |
| 10 scene add (D2 to D3, not page-in) | not estimated here; S3SS spreads it (detour on `0xAC1130`, s3 docs/68) | | |

Not in the table: a script heap collection started by step 4 or 8 (tens of ms when it happens), and waits on
the routing lock in step 8.

**Lots per second** = budget per second / ms per lot, when the work can be cut to the budget:

| Budget | ms per second | Ordinary (80 / 45 / 20 ms) | Dense (455 / 250 / 95 ms) |
|---|---|---|---|
| 2 ms x 30 frames | 60 | 0.75 / 1.3 / 3.0 | 0.13 / 0.24 / 0.63 |
| 4 ms x 30, or 2 ms x 60 | 120 | 1.5 / 2.7 / 6.0 | 0.26 / 0.48 / 1.3 |
| 4 ms x 60 | 240 | 3.0 / 5.3 / 12 | 0.53 / 0.96 / 2.5 |

**Against the need.** docs/019 §T.2: a car raises about 27 lots in 25-35 s, 0.8-1.1 lots per second on average,
1-2 at the peak.

- Ordinary lots: met from 2 ms x 30 at the middle estimate; at the slow end (80 ms) it needs 4 ms x 30.
- A dense centre: 27 x 250 ms = 6.8 s of sim time; at 120 ms per second that is 56 s. The D2 lead of 30 s is
  too short there. Either the lead grows with the lot weight in the queue (the scheduler budgets in bytes
  already, docs/019 §T), or the car arrives over imposters for up to half a minute.
- **Stall size, not throughput, is the open risk.** L0 gives two stalls of 12-45 ms per ordinary lot, once or
  twice a second while driving: a visible clock stutter, camera unaffected. L1 leaves 4-20 ms pieces. Only L2
  holds 2-4 ms.

## 5. Cell size: 128, 256 or 512 m for the near levels

The coordinator's proposal: 128 m cells for D2 and D3, 512 m squares for D0 and D1, a lot belongs to the cell
of its centre. Checked against §4. Speeds: car 17 m/s (512 m in 30 s, docs/019 §T.2), walk 2 m/s [inferred],
camera 50 m/s (s3 docs/355 §0). Density: 9 lots per 512 m square at even density (docs/019 §T), 18 in a
built-up square, 30 in a centre [inferred from 82-119 lots on the built part of a 2048 m world].

| | 512 m | 256 m | 128 m |
|---|---|---|---|
| Lots per cell: even / built-up / centre | 9 / 18 / 30 | 2.3 / 4.5 / 7.5 | 0.6 / 1.1 / 1.9 |
| Sim ms per step-up D1 to D2, ordinary lots (45 ms): even / built-up | 405 / 810 | 101 / 203 | 25 / 51 |
| Same, centre with dense lots (250 ms) | 7,500 | 1,875 | 470 |
| Wall time per step-up at 120 ms per second: even / built-up / centre | 3.4 / 6.8 / 63 s | 0.8 / 1.7 / 16 s | 0.2 / 0.4 / 3.9 s |
| Border crossings per minute, straight: walk / car / camera | 0.23 / 2.0 / 5.9 | 0.47 / 4.0 / 12 | 0.94 / 8.0 / 23 |
| Lots entering D2 per crossing (a strip one cell deep across the ring) | 27-45 | 13-21 | 6-11 |
| Lots per second while driving | the same for all three: strip width x density x speed | | |
| Extra lead from loading a whole cell early: car | up to 30 s | 15 s | 7.5 s |
| D2 lead of 30 s by car (510 m) in cells | 1 | 2 | 4 |
| D3 reach that covers the far-Sim live radius with its ring (625 m, docs/019 §T.1) | ring 0-1: 512-768 m, 9 squares, 2.36 km² | ring 0-3: 768-1,024 m, 49 cells, 3.21 km² | ring 0-5: 640-768 m, 121 cells, 1.98 km² |
| D2 around it for a standing point | ring 2: 16 squares, 4.19 km² | ring 4: 32 cells, 2.10 km² | rings 6-7: 104 cells, 1.70 km² |
| Content of one standing viewer, D3 + D2 (rates of docs/019 §T.1) | 220-499 MB | 203-459 MB | **137-308 MB** |
| Minimum per household Sim (lots within 64 m whole) | 1-4 squares, 12-108 MB | 1-4 cells, 3-27 MB | 3 x 3 cells, **6.8-15 MB** (own cell alone 0.75-1.7 MB) |
| Cell records for an 8192 m world (64 bytes each) | 256, 16 KB | 1,024, 64 KB | 4,096, 256 KB |
| Alignment | all three are multiples of 64 m (largest lot, docs/002) and of 16 m, so no tile or lot grid line falls inside a cell differently; the tile sizes were not re-read here | | |

What the table says:

- **ms per lot and lots per second do not depend on the cell size.** The lot is the load unit either way and
  the queue is ordered by time to view. A smaller cell makes each step-up smaller (25-51 ms of sim time instead
  of 405-810) and removes the burst at a border (6-11 lots instead of 27-45), which is what the slice budget
  wants; it does not make a lot cheaper.
- **Is 512 m too big to load fast?** As a step, yes in a centre: one square is 7.5 s of sim time, a minute of
  wall time, and all of it is committed when the square's time to view comes up, including lots 500 m further
  than needed. As a far unit (paint tiles, imposters, fog) it is fine: those steps carry no sim-thread work
  (docs/019 §T.2 row D0 to D1).
- **Memory is the larger gain.** One standing viewer drops from 220-499 MB to 137-308 MB (38% less), because
  the D3 reach no longer rounds up to whole 512 m squares and the D2 ring can be 256 m deep for a point that
  does not move and stretch along the lead segment for one that does.
- **"Minimum area drops 16 times"** holds for the cell itself (0.262 to 0.0164 km²). The rule the household
  needs is "every lot within reach of the Sim is whole", which is a 3 x 3 block of 128 m cells (0.147 km²,
  0.56 of a 512 m square). That is the per-Sim minimum of docs/019 §H now: 6.8-15 MB per Sim, 68-152 MB for ten.
- **256 m** has no advantage over 128 m except four times fewer records (192 KB at 8192 m), and its D3 ring
  rounds up further than 512 m does. Dropped.
- **Costs of 128 m:** eight border crossings a minute by car (each a ring diff over about 225 cells,
  microseconds); flapping, since a car leaves a cell in 7.5 s: step-down needs two cells of slack plus the
  dwell time (docs/019 §T.2), not one; a lot of 64 m reaches 32 m (45 m on the diagonal) into its neighbours,
  so a ring measured in cells is short by up to that much, which the 3 x 3 minimum and the D3 reach of 640 m
  against the 625 m need already cover.

**Verdict: two sizes. 128 m cells for D2 and D3, lot by centre; 512 m squares for D0 and D1.** A 512 m square
is at least D1 when any of its cells is D2 or D3. Rings: D3 = cell rings 0-5, D2 = rings 6-7 standing and up to
four more cells along the lead segment, D1 = square rings 0-4 around the point's square, D0 beyond.

## 6. Probe change: per-step timers

Add to the `in` command of the P1 probe (docs/020). No hook, no code patch; one vtable pointer of **our own**
context object is replaced for the length of the call.

Native, in `In()` of `native/atlas/pagedlots.cpp`, all with `QueryPerformanceCounter`:

| Timer | Around | Step |
|---|---|---|
| `file` | `LastPage` (`ReadAll`, `Crc32`, `Dbpf`, header) | off-thread candidate |
| `open` | `OpenPackage` and the stream context | 1 |
| `table` | the resource table load `0x7D71C0` | 2 |
| `load` | the lot vtable `+0x24` call | 1-7 |
| `begin` | script context slot `+8` (`0x950240`), see below | 3-4 |
| `end` | script context slot `+0xC` (`0x94FB60`) | 6 |
| `create` | `load - begin - end` | 5, 7 and the list reads |
| `eaScript` | the context's own stopwatch: read the 64-bit sum at `ctx+0x50` and the mode at `ctx+0x58` after the load and **before** `0x936CE0`; convert with the performance frequency, or log raw ticks when the mode is 1 | cross-check of the managed part of `begin + end` |
| `names` | `0xC71740` | 9 |
| `scene` | `0xAC1130` | 10 |

`begin` and `end` without a hook: after `0x9375A0` and before the load, copy the nine slots of the script
context's vtable (`0x1043F8C`, found by `ScriptCtx`) into a static table of ours, put two `__fastcall` thunks in
slots `+8` and `+0xC` that stamp the counter, call the saved EA slot with the same arguments (`0x950240` takes
one stack argument, `ret 4`; (corrected 2026-11-26: two stack arguments, `ret 8` [capstone]; docs/020 §10) `0x94FB60` two, `ret 8`; both to be rechecked with capstone before the build, as
docs/020 §9 did for the others) and stamp again, write the table's address into the context's first word, and
put the EA vtable back in the `__finally` before `0x936CE0`. The slot is called only by `0x937260` and
`0x936DF0` [verified]; `0x937260` runs twice (the first call with a null stream), so the thunk sums.

Script half, in `PagedLots.cs`:

- Before `in`: 20 times `Simulator.Sleep(0)` with a `Stopwatch` around each; keep the mean (`tickBase`).
- After the native `in` returns: one `Simulator.Sleep(0)` with the stopwatch (`tickInit`). `tickInit - tickBase`
  is step 8. Log `GC.CollectionCount(0)` before `in`, after `in` and after the tick.
- If `tickInit` is not above `tickBase`, step 8 ran at another point of the tick than assumed: log it, and time
  the next two ticks as well.

Lines (one each, `atlas.log`):

```
p1 time in: file %.2f open %.2f table %.2f load %.2f (begin %.2f create %.2f end %.2f, ea %.2f) names %.2f scene %.2f ms; %d objects, list %lu B, script %lu B
p1 time init: tick after page-in %.2f ms, base %.2f ms (20 ticks), gc %d / %d / %d
```

Queue: `inspect` lists object counts already; run `out`, `drop`, `in`, `verify` on the lot nearest the 10th
percentile, the median and the largest pageable lot, two cycles each (the second shows the warm file cache and
warm resource caches). Pass for this doc's purpose = both lines present for all six page-ins. The numbers
replace §4; the verdict of §0 is redone from them. The timers cost seven counter reads and stay in the probe.

## 7. Claims

| ID | Claim | Tag |
|---|---|---|
| V-023-1 | `0x94FF00` reads the whole script stream into a heap buffer and `0x769B80` invokes `BeginLoadObjects` on it; `PersistReader.Load` reads every record in that call | [verified] |
| V-023-2 | Host method table: `+0x1624` `BindLoadedObject`, `+0x162C` `LoadObjectStack`, `+0x1638` `RefObj`, `+0x163C` `DerefObj`, `+0x1640` `get_Target`, `+0x1644` `Load`, `+0x1648` `PostLoad`, `+0x164C` `CreateLogic` | [verified] capstone, `0xD7E7F4..0xD7E8A3` |
| V-023-3 | Bind `0xD7EC50` creates the proxy and binds the record; it does not run `PostLoad` | [verified] |
| V-023-4 | **Corrected 2026-11-26 (§9.8.2).** `PostLoad` (`+0x1648` from the host interface base, which is the host object `+8`) has one reader: `0xD7FE80` at `0xD80060`, as `+0x1650` from the object base. `0xD80BC0` and `0xD77920` read `+0x1648` from the object base, which is `get_Target`. The `0xD7FE80` loop has no budget | [verified] capstone, bases from `0xD7EC61` (`lea ecx,[esi-8]`) and `0xD818F2` |
| V-023-5 | The script context has its own stopwatch at `+0x48..+0x58`, used by the drain | [verified]; begin [inferred] |
| V-023-6 | The create loop of `0xC70320` holds no state between objects except the stream position and a local list | [verified] |
| V-023-7 | Lot vtable `+0x30` is `0xACDFC0` (`0xACD140`, `0xAB4630`, event 9) | [verified] |
| V-023-8 | An object definition is resolved in `0x939B60` by a synchronous resource manager call (`0xC6E490`) | [verified] |
| I-023-1 | ms per lot of §4 | [inferred], §6 timers |
| I-023-2 | Off-thread share 5-15% | [inferred], §6 `file` against the sum |
| I-023-3 | Our own loop over `0x939B60` across frames (L1) leaves the world consistent | [inferred], probe after the timers |
| I-023-4 | Bound objects reach `PostLoad` through the pending list and the init map `host+0x1708`, in `0xD7FE80` of the next simulate pass | [verified path §9.8.2]; timing by §6 `tickInit` |
| I-023-5 | Chunked pages (L2) can carry references between chunks | [inferred], P2 |
| I-023-6 | Nothing but the page-in reads a lot kept under the four rules of §3.3 | [inferred] |
| I-023-7 | 128 m near cells cut one viewer's content to 137-308 MB | [inferred] from the docs/019 rates |

Proposed for the sims3-modernization ledger (docs/51), not entered by this package: V-023-2 to V-023-5.
V-023-3 and V-023-4 answer s3 docs/50 "the consumer that drains the list is not traced".

## 8. Open

1. The §6 timers (first).
2. ~~Whether the main thread takes `lot+0xD0`~~ answered in §9.8.4: yes, briefly.
3. What lot flags `+0x425` and `+0x334` start, and what `0xC89730` marks (step 7).
4. Record compression in a page written by EA's writer.
5. Which of the two `0xD7FE80` call sites (`0xD81D14`, `0xD81EFD`) runs after the probe's task in the same
   simulate pass, and what sets a pending node to state 2.
6. EA 1.69 addresses: none mapped.

## 9. Our own loader for region lots (Rodney 2026-11-26)

Rodney: "Can't we just patch that and add guards around the original method? We keep EA's for existing lots in
the main world but use our version for out of main world." Rule: the closed exe is not a blocker. This section
is the design; nothing is built. "Main thread" in the question is the **sim thread** here: objects and scripts
live there, the main thread renders (s3 docs/28 §5).

### 9.1 What a loader of ours can and cannot move

Read against §1 and §2, step by step:

| Step | Share of an ordinary lot (§4) | Can it leave the sim thread? | How |
|---|---|---|---|
| File, CRC, index, record bytes | 0.6-3.5 ms | yes, fully | worker, plain I/O; the two records land in memory buffers and the attach step reads from memory streams (`io_MemoryStream_Construct 0x4DF120`, the class `0x769B80` already uses) |
| 4 managed read | 4-20 ms | **yes, on the second script thread** | s3 `[MonoThread]` (M5, s3 docs/120, docs/30): a registered worker interprets managed code beside the sim thread, allocation under the P3 lock, arena fix; it is what `[AutShadow]` runs on. Rules there: no reflection lookups (the reflection hash `0x11F46F0` has no lock), no `GCHandle`, no first-time transform, class init or static constructor, every EA internal call behind a guard thunk (worker: allow-listed or abort) |
| 5 native create | 3-9 ms | **not as it is** | `0x939B60` reads the unlocked object map (`ReserveId`), runs each component's load (15 component classes, each with its own service) and fires events `0x27`, 1 or 7, and 4 through listener chains that reach the scene, routing and the script host. A detached build needs every component's slots `+8` and `+0x18` audited and the events replayed at attach. Gain at most the 3-9 ms |
| 6a bind | 3-7 ms | no | host maps (`0xD726F0`, unlocked), proxy objects, `Simulator.RefObj` |
| 6b persist post-loads | 1-4 ms | no | gameplay code of any class |
| 7 lot lists | under 1 ms | no | lot state under `lot+0xD0` |
| 8 init | 8-40 ms | no | gameplay code: `OnLoad`, `OnStartup`, event and alarm registration, portals, footprints |

So the loader is: **worker = file + script read; sim thread = create, bind, post-loads, init, each in slices of
our own size.** The second half is level L1 of §3 with the bind sliced as well; the first half is new.

### 9.2 Stages

| Stage | Thread | Does | State it leaves |
|---|---|---|---|
| W1 file | worker (plain) | read page, check header and CRC, parse the index, copy out object list, script stream and resource table; list the resource keys | three buffers |
| S0 class table | sim, one slice | for the stream's class table: resolve each class and its fields once (EA's `ReadClassTable`, by reflection on the reader's private members, as the probe already does for the writer's visited table), run the class's static constructor and first-time transforms by touching it; cache by class name for all later pages. Ask `AsyncLoader` for the resource keys | a reader with header and class table done; warm classes |
| W2 script read | second script thread | `ReadObjects` of **our own** `PersistReader` instance over the memory buffer. `LoadSaveManager`'s five statics are not used, so no save cycle is disturbed. A record of our `PageToken` becomes a fix-up entry (object, field or slot, token) instead of a lookup. The reader and the fix-up list are rooted in a static of the Atlas mod | a detached object graph: no proxy, no id, in no manager, referenced by nothing in the game |
| A1 create | sim, N objects per frame | our loop: `0x4DD660` header, `0x939B60`, failure message, exactly as `0xC70320` lines it up, over the memory stream; the script component queues its entries in our set's context | native objects, no script side yet |
| A2 bind | sim, N per frame | per queued entry host `+0xEC` and `+0xF0`, with `LoadSaveManager.mObjectGroupReader` (and `sTaskStates`) pointing at our reader for the length of the slice only. The new proxies are taken off the host's pending structures and parked in a list of ours | bound, parked, not yet initialised |
| A3 fix-ups and post-loads | sim, M records per frame | resolve the token fix-ups (object ids to live objects), then `PersistPostLoad` / `RenamePostLoad` per record: EA's `ExecutePostLoads` loop, run by us in slices | graph complete |
| A4 init | sim, N per script tick | hand N parked proxies back to the host's pending structures; EA's script tick runs `PostLoad` on them. Then lot slot `+0x30` per object, names | objects live, lot not in the scene |
| A5 publish | sim, one slice | clear the "in flight" mark of the lot, let `Lot_SetActive` through; the scene add is EA's own when the camera asks | lot is D2 |

Parking and release are a state value in the host's own pending node (§9.8.2), not a move between
structures. EA's order (all binds, then all post-loads, then all inits) is kept: nothing is initialised before the last
post-load of the lot. Until A5 the lot follows the four rules of §3.3 (imposter up, no Sim, activation waits,
save finishes it).

### 9.3 Guards: what is unsafe off the thread, and what we do

| EA internal | State | On the worker | Tag |
|---|---|---|---|
| Main heap (`GeneralAllocator 0x4E5E40`, the `Malloc` helper `0x5C32D0` of s3 docs/344 §9, `EA_AllocTagged 0x4E3F90`) | one lock per call (s3 docs/39 §3); S3SS's mimalloc hook is thread-safe too | may be called; W1 uses the CRT heap anyway | [verified 39] |
| Script heap | allocation lock compiled out by EA; safe only under s3's P3 lock (17 detours) | W2 allocates under P3; requires `[MonoThread] Enabled=1`, else W2 runs on the sim thread | [verified s3 120] |
| Reflection hash `0x11F46F0`, type lookups, loader lock `0x11F43A8` | no lock on the hash | **defer**: all lookups in S0 on the sim thread; W2 only sets fields through handles resolved there. Whether `FieldInfo.SetValue` (PersistReader.cs:460, 474) touches the hash again is the first static check (§9.7) | [verified 120 for the hash; inferred for the setter] |
| First-time transform, class init, static constructors | shared interpreter tables | warm in S0; a cold hit on the worker **aborts the page** to EA's path (s3 docs/214 has the detector flags) | [verified 214 for the mechanism] |
| EA internal calls from managed code | 1,775 guarded names in `[AutShadow]`'s thunk table | **corrected §9.8.1:** a managed byte array does not remove them. Every read is a `StreamHost` call on a handle (`FastStreamReader(byte[])` only wraps the array in a native stream), plus two `Serializer` calls per object and array. They share an unlocked one-entry handle cache with the sim thread: lock in both guard thunks, or our own reader | [verified] |
| Custom formatters, EA marshalers (`SharedObjectMarshaler`), classes with group affinity | gameplay code | **corrected §9.8.1:** strings, `List`, `Dictionary`, `ArrayList`, `Hashtable`, `Queue`, `Stack` and delegates are all formatters, so every page names some. Allow the collection and string formatters; delegate formatters, `IPersistable` classes, the gameplay formatters and marshalers send the record (or the page) to the attach step | [verified] |
| Id generator `0x7CFC00` | not read for thread safety | **not called**: a page restores saved ids (`ReserveId 0x9399F0`), in A1 | [verified 016] |
| Object service map and id lookups | no lock (s3 docs/45) | attach only (A1) | [verified 45] |
| Resource manager | synchronous get holds `g_ResourceLock` and `g_PackedFileLock` for read and decode; any thread may call it, and it then blocks every other load | **replace with requests**: `AsyncLoader` from the sim thread in S0; the gets in A1 are then cache hits | [verified 39] |
| Scene graph, lot renderer | main thread and remote-call pump | not touched: no scene add in this loader | [verified §1 step 10] |
| Routing world (lock `+0x918`), footprints, portals | sim, under the lock | attach only. Not in the component load of A1: script portals in `OnStartup` (A4), object footprints on a later flush, wall portals not in a page-in at all (§9.8.3) | [verified §9.8.3] |
| Event tracker, alarms, broadcasters, `LotManager.PlaceObjectOnLot` | script statics | attach only (A3, A4) | [verified §1 step 8 for the last] |
| Lot cell lists `0xACD140`, lot object vector, lot flags | lot critical section `+0xD0` | attach only (A4), lock held per slice, not across frames | [verified call] |
| Lot hash grid, lot manager | shell is resident, not changed by a page-in | nothing to do | [verified 012 §4] |
| `LoadSaveManager` statics | free outside a save or load (docs/016 §3) | set only inside an A2 slice, cleared at its end; never visible to a save | [verified 016] |

### 9.4 Dispatch and fallback

- **By lot origin, in the pager, not in EA's function.** A region lot's contents are never in the main world
  file: at world load `0xC70320` finds no object list for it and returns (docs/016 §4 step 1). After that the
  only caller that ever loads its objects is our pager. So the choice "EA's path or ours" is one `if` in our own
  code: main-world lot (origin in the manifest of docs/022 = grid (0, 0)) -> lot vtable `+0x24`, unchanged;
  region lot -> stages of §9.2.
- **A guard detour on `0xC70320` all the same** (entry `55 8B EC 83 E4 F0 81 EC 34 03 00 00`, 12 bytes without a
  relative operand [verified bytes]; no hook of ours, S3SS or S3PP there, docs/016 V-016-13; three vtables hold
  the address: `0x10641D4`, `0x106528C`, `0x1079D8C`). It does not load anything: if EA or a mod calls the
  function for a lot of ours that is in flight, it finishes our stages first, synchronously, and then lets EA's
  body run (which finds the objects' ids live and skips them). Default: pass through. Switch
  `[PagedLots] OwnLoader=0`, default off.
- **Fallback on any guard failure:** the page stays an EA package (docs/020 §4), so at every point before A1
  the pager can drop the detached graph and call EA's path on the same page: W2 abort (cold class, formatter,
  internal call), `[MonoThread]` off or standing down (s3 `S3mmStandDown`), a class-table miss, a save request
  while W2 runs. From A1 on there is no way back, only forward: the remaining slices run at once.
- **Household rule:** the pager never stages a lot that fails the refusal list of docs/020 §3 (household lots,
  owned lots, lots with a household Sim's target; unknown scope counts as household). Those lots are pinned and
  never paged, so no household-owned object passes through this loader. `[Experimental] HouseholdToo` has no
  effect.

### 9.5 Sim-thread share after staging

Same rates as §4 [inferred, none measured]. Removed from the sim thread: file and package reads and the managed
read; added: S0 after warm-up, fix-ups, parking (0.5-2 ms per ordinary lot, 3-10 ms per dense lot).

| | EA path, one call (L0) | EA path sliced (L1) | Chunked pages (L2) | **Own loader (§9.2)** |
|---|---|---|---|---|
| Sim ms, ordinary lot | 20-80, middle 45 | same | same | **15-57, middle 32** |
| Sim ms, dense lot | 95-455, middle 250 | same | same | **73-294, middle 175** |
| Largest single piece, ordinary / dense | 12-45 / 55-245 ms | 4-20 / 20-150 ms | 2-8 ms | **one object: 0.1-1 ms typical**; a heavy `OnStartup` is as long as it is in vanilla |
| Ordinary lots per second at 60 / 120 / 240 ms per second | 1.3 / 2.7 / 5.3 | same | same | **1.9 / 3.8 / 7.5** |
| Dense lots per second | 0.24 / 0.48 / 0.96 | same | same | **0.34 / 0.69 / 1.4** |
| Holds a 2-4 ms slice | no | no | at 16-32 objects per chunk | **yes** |
| Needs | nothing | own loop | page format with references between chunks | own loop, parked proxies, `[MonoThread]` for the worker half |

The throughput gain is about 40%, all of it from the script read leaving the thread. The larger gain is the
slice size. Without `[MonoThread]` the loader still works: W2 runs on the sim thread as one piece per lot
(4-20 ms, 20-150 ms dense), which is level L1 with a sliced init.

Detaching the native create as well (§9.1 row 5) would take another 3-9 ms per ordinary lot: middle 26 ms,
2.3 / 4.6 / 9.2 lots per second. Not in the first build.

### 9.6 Risks

| Risk | Answer |
|---|---|
| Objects visible half-built | A1-A4 objects sit on an inactive lot under the rules of §3.3. The detached graph has no proxy at all; a parked proxy is in none of the host's structures. Native id lookups find A1 objects; nothing holds their ids except the page [inferred] |
| Script code that assumes the sim thread | **corrected §9.8.1:** W2 is not field copies only; EA's reader runs each object's constructor, formatter code and delegate lookups. Staged pages are limited to allow-listed classes. Post-loads, `OnLoad`, `OnStartup` and every marshaler run in attach |
| Parked proxies | EA never keeps a bound proxy uninitialised across ticks. What reads the host's pending structures between bind and tick is the second static check |
| Worker graph and the collector | the graph is reachable only from our static; s3's P2 pushes the worker's stack at every collection (s3 docs/120). A collection during W2 stops the worker like any thread |
| Order change against EA | none in the visible order (bind, post-loads, init). Differences: time passes between them, and the class table is resolved earlier |
| Mods on the entries | calls go through vtables and the host table, so a mod's hook is honoured. S3SS's `0xAC1130` detour is not on this path. S3PP's `0xD80BC0` detour is passed through unchanged |
| Save, travel, Edit Town, quit in mid flight | before A1: drop. From A1: finish at once. The pager's save guard (docs/020 §9 gap, P3) covers both |
| Household | §9.4 |
| EA 1.69 | no address mapped: the loader stands down, as the probe does |

### 9.7 Verdict, effort, kill criteria, first check

**Verdict: go, in two builds, after the §6 timers.** Build A (attach half: own loop, sliced bind with parked
proxies, sliced post-loads and init, W1 on a plain worker) needs nothing from s3 and already brings every piece
except the script read under the budget. Build B (W2 on the second script thread) is the 30%.

| Item | Effort | Game jobs |
|---|---|---|
| Static checks 1-3 below | 1-2 h | 0 |
| §6 timers in the probe, three lots, two cycles | 30-60 min | 2-3 |
| Build A, default off, with a compare mode (same lot through EA's path and ours, census and field walk of docs/020 `verify`) | 3-5 h | 4-6 |
| Build B on `[MonoThread]` | 6-12 h | 5-8, plus one clean night |

Kill criteria:

1. The §6 timers show step 4 under 10% of a lot: build B is not worth its guards. Build A stands.
2. The timers show step 8 over 70%: the lever is the gameplay init, and that is s3 work (far-object models),
   not a loader.
3. `FieldInfo.SetValue` or the reader's record path needs the reflection hash or the loader lock per call and
   the s3 lane will not lock them: W2 stays on the sim thread.
4. A parked proxy is read by EA code between bind and init in a way that fails (check 2, then the compare mode).
5. More than a third of the pages name a class with a custom formatter or marshaler: the staged share is too
   small; fall back to L2.
6. Any household-visible difference in the compare mode.

First static checks, in this order (all three done 2026-11-26, results in §9.8):

1. **`PersistReader`'s record path against the M5 rules**: every call `LoadObject(PersistedTypeCode, ...)` makes
   (PersistReader.cs:312-754) and the two field setters, down to the internal calls behind `FieldInfo.SetValue`
   and array and string creation in the exe: which touch the reflection hash, the loader lock, class init. Output:
   the allow-list for W2 or kill criterion 3.
2. **The host's pending structures**: node layout and states of the list `host+0xBD8` (states 0-3 in `0xD80BC0`)
   and of the map `host+0x1684`, the insert `0xD736F0`, and every reader of both (`GetProxyPreInit` path
   included). Output: how to park and release a proxy without a hook.
3. **Component load and finish slots** (`+8`, `+0x18`) of the 15 component classes (s3 docs/45 table): which
   services each touches. Output: where footprints and portals register (closes the "[inferred where]" of §9.3)
   and whether a detached native create is ever worth a build.

Added claims: I-023-8 the staged order of §9.2 gives the same objects as `0xC70320` [inferred, compare mode];
I-023-9 `ReadObjects` of a private reader instance runs on the second script thread under the M5 rules
[inferred, check 1]; I-023-10 a bound proxy can be parked across ticks [inferred, check 2]; V-023-9 entry bytes
of `0xC70320` and its three vtable references [verified].

### 9.8 Results of the three static checks (2026-11-26)

Static only: capstone on `game-copy/bin/TS3W.exe` 1.67 (call closures to depth 3 and 6, the corlib internal-call
table `0x10B5838` with its name table `0x10B4EA0`), four Ghidra headless decompile runs (read-only), the local
script decompile, and the sims3-modernization call index (`game-copy/analysis/callgraph`) and IC census
(`docs/data/ic-safety.csv`). No game run. Rules checked against: s3 docs/120 §3.3 and docs/30 §5.

#### 9.8.1 Check 1: `PersistReader`'s record path on the M5 worker

**Verdict for build B: not as it is. Conditional go in a reduced form.** The reader's own loop is safe, but it
is not "field copies only" (§9.6 said so; that row is wrong). What it calls:

| Call | How often | What it touches | On the worker |
|---|---|---|---|
| EA's native begin `0x94FF00`, host `+0xE8` `0x769B80` | step 3 | package open through vtable `+0x34` (under `g_PackedFileLock`, s3 docs/39), buffer `0x405410`, `EA_AllocTagged 0x4E3F90`, then the managed `BeginLoadObjects`, which sets `sNativeReader`, `mObjectGroupReader`, `sTaskStates` (LoadSaveManager.cs:236-249) | **not called.** W1 supplies the bytes and W2 uses a private `PersistReader`, so none of the five statics is written [verified] |
| `FastStreamReader(byte[])` -> `StreamHost_CreateFromBuffer 0x775830` | once per page | `EA_AllocTagged`, a copy of the array, a new script handle under `g_ScriptHandleLock 0x10076DC` (`0x76AA60`) | safe as is: main heap and handle table are locked [verified] |
| **Every stream read**: `StreamHost_ReadInt 0x7752C0`, `ReadInt64 0x775350`, `ReadFloat 0x7753E0`, `ReadDouble 0x775470`, `ReadDecimal 0x775510`, `ReadCharUTF8 0x7755C0`, `ReadStringUTF8 0x776180`, `GetPosition 0x775990`, `SetPosition 0x775A00`, `Close 0x775910` (FastBaseStreamReader.cs) | several per field | each body first compares the handle with a **one-entry cache**, handle in `[0x11D6838]`, stream object in `[0x11D683C]`, and on a miss asks the host (`+0xCC` `0x76A520`, locked) and writes both words with two plain stores (`0x7752FD`, `0x775302`). 25 IC bodies and the helper `0x774DC0` use the pair; nothing else in the exe does | **needs a lock.** The pair is torn between two threads: the sim thread can match its own handle and then load the worker's stream object. Safe as is only while the sim thread runs no managed code. Fix: one small lock taken in both guard thunks (sim and worker) of the stream and `Serializer` calls; the sim thread pays it only in saves and loads [verified bodies; fix inferred] |
| `ReadStringUTF8`, `ReadCharUTF8` | per string | a temporary buffer from the main heap (`EA_AllocTagged`, `EA_Free 0x4E3F70` -> `GeneralAllocator_Free 0x4E5920`, one critical section per call), conversion table `0x11CB920`, a new script string | safe: heap locked, script allocation under P3 [verified calls] |
| `Serializer_ReadFastFields 0xD82C20`, `Serializer_ReadPrimitiveArray 0xD82F60` (PersistReader.cs:425, 536) | once per object, once per primitive array | `0x774DC0` (the cache pair again), then stream reads straight into the object's fields or the array. No allocation, no managed call | same lock as the stream reads [verified] |
| `Reflection_GetTypeClassification 0xD82A20`, `Reflection_IsTypeAssignableFrom 0xD82B10` (PersistReader.cs:468-470, 548) | per reference field | `mono_class_from_mono_type 0xE70D50`, `mono_class_is_assignable_from 0xE6FD00`: reads of class data, no lock, no hash, no allocation | safe as is on warm classes [verified to depth 3]. The s3 census lists both as unsafe by rule (reflection), not by body |
| `FieldInfo.SetValue` (PersistReader.cs:460, 474) -> `SetValueInternal 0xE7B320` (icall 340) | per reference field | managed: `Binder.DefaultBinder` (a lazy static) and `ChangeType`; native: for an instance field one copy through `mono_field_set_value 0xEA1290`. The class-init and vtable calls are behind the static-field test (`0xE7B3FE`) | **safe as is** after one warm call on the sim thread. No reflection hash, no loader lock: kill criterion 3 does not fire [verified native body; the managed `ChangeType` body not followed] |
| `FieldInfo.GetValue` (PersistReader.cs:451) -> `GetValueInternal 0xE7B150` (icall 339) | per reference field | `mono_class_init 0xE6EE20` on the field's class, a box for value types (`mono_object_new 0xEA36F0`) | safe on warm classes; allocation under P3 [verified calls; the early return of `mono_class_init` on an initialised class not read] |
| `ctor.Invoke(null)` (PersistReader.cs:410, PersistedClass.cs:718) -> `InternalInvoke 0xE7CDC0` (icalls 335, 357) | **once per object** | managed `GetParameters()` (`get_parameter_info 0xE7B040`, not followed), `mono_method_signature 0xE85040` (cached at `method+0xC`, loader lock only the first time), then the interpreter runs **the class's parameterless constructor and field initialisers: gameplay code** | **per-class allow-list.** Of 18,437 parameterless constructors in the three gameplay assemblies, 121 reach an EA internal call (58 of them the random generator; others world name, localisation, `Simulator_AddObjectImpl`, `RouteManager_AddPortal`) and 204 write a static (`Services.sAllServices`, `PhoneCall.sNextCallId`, lazy singletons); `GameObject`'s own reaches only `Object.GetType` [verified from the call index, direct and resolved virtual edges to depth 8; static reads not classified] |
| `Array.CreateInstance` (PersistReader.cs:406, 517; `Persist.MakeArrayType`) -> `CreateInstanceImpl 0xE79E20` (icall 36) | per array and per value-type object | `mono_bounded_array_class_get 0xE706A0`, which calls `mono_loader_lock 0xE85020`; first use of an array class builds a vtable (`0xEA1E30` -> `0xEA0C90` -> `0xEAA6B0`, which uses the unlocked reflection hash `0x11F46F0`) | the loader lock is a real critical section, so safe on warm array classes; **warm every array type in S0** [verified calls; "every call takes the lock" not read] |
| `Array.SetValue` / `GetValue` -> `SetValueImpl 0xE793D0` (45), `GetValueImpl 0xE79210` (43); `Enum.ToObject` -> `0xE81DB0` (601) | per element, per enum | type test and copy; a box | safe as is [verified] |
| Custom formatters (PersistReader.cs:386-396): `StringFormatter`, `ListFormatter<T>`, `DictionaryFormatter<K,V>`, `ArrayListFormatter`, `HashtableFormatter`, `QueueFormatter`, `StackFormatter` | most objects have some | `new` of the collection, `AddRange` / `Add`. `Add` on a dictionary calls the key's `GetHashCode` and `Equals` | allow; a key class with its own `GetHashCode` goes on the class allow-list [verified code] |
| `DelegateFormatter`, `MulticastDelegateFormatter`, type code `MethodInst` (PersistReader.cs:613-680) | every saved delegate (alarm and event callbacks) | `Type.GetMethod` / `GetMethods` (`GetMethodsByName 0xE7DBA0`, new `MethodInfo` objects), `MethodInfo.MakeGenericMethod` (`0xEACF10` -> `0xEAC710`, **reflection hash `0x11F46F0` at `0xEAC75B`, no lock**), `Delegate.CreateDelegate` (`0xE53370`) | **defer to the attach step** (or our own replacement): reflection lookups are outside the M5 rules [verified] |
| `IPersistable.Read` (PersistedClass.cs:723-727), `mGroupMarshaler.Read` / `Register` (PersistReader.cs:486-489, 603), the gameplay formatters (`LotFormatter`, `TerrainFormatter`, `SocialRuleFormatter`, `SimulatorFormatter`, `ScriptObjectGroupFormatter`, `SACSFormatter`) | 30 `IPersistable` classes (handle wrappers, `AlarmManager`, CAS data, store objects); the marshaler is on `Sim` only | gameplay or host code | page not staged (EA's path), as §9.3 already says |
| `LoadFieldAttribute.FindLoadMethod` (PersistReader.cs:439) | only for a saved field the class no longer has | static `Dictionary` cache without a lock, `GetMethods`, `GetCustomAttributes` | a class with an unmatched field (known after S0) is not staged [verified code] |
| `ReadClassTable` (`PersistedClass.Read`) | once per page | `GetConstructor`, `GetFields`, `GetCustomAttributes`, `MakeGenericType`, formatter and marshaler constructors, `Serializer_LookupFieldOffsets 0xD82B80` | S0 on the sim thread, as designed |
| Id generator `0x7CFC00` | - | not reached from any native call above; `ObjectGuid`'s constructor is a field store | not called [verified] |
| Event and listener registration, `ObjectGuid` and `GameObject` constructors | - | the reader registers nothing itself; what a constructor registers is in the 204 static writers and 121 IC callers above | covered by the class allow-list |
| Managed statics the reader touches | - | `FastStreamReader.sFastBaseStreamReaderCreator` (read), `LoadFieldAttribute.sLoadMethodCache` (above), `RenameAttribute.ShouldCallRenamePostLoad` (only in `ExecutePostLoads`, attach) | read-only or attach |
| `FastStreamReader` finaliser (`FinalizerTask.DelayFinalization`) | when the reader is dropped | runs on the sim thread under M5 | dispose the reader explicitly at the end of W2 |

What this changes in §9:

- **Worker-safe as is:** the reader's loops and tables, both field accessors, array and enum helpers, the two
  `Reflection_*` calls, string and collection formatters, allocation (P3) and the main heap.
- **Needs a lock:** the 25 stream calls and the two `Serializer` calls (handle cache). Until that lock exists,
  W2 may only run in the M5 window in which the sim thread is outside managed code (s3 docs/122 step 4).
- **Needs deferral to attach:** delegate and `MethodInst` records, `IPersistable` classes, marshalers, classes
  whose constructor is not on the allow-list. EA's reader cannot defer one record (a reference pulls its target
  in by recursion, PersistReader.cs:366-381), so with EA's reader "defer" means "do not stage the page".
- **Needs our own replacement** if the not-staged share is too large: a reader of the same format that leaves a
  fix-up entry for a delegate or a not-allowed class and reads fields with our own cursor (no stream calls).
  Whether that is needed is one count at page-out: pages with a delegate record or a class off the list. That
  count replaces kill criterion 5; criterion 3 is closed for the native setter.
- S0 grows: warm each class's constructor path, each array type and `Binder.DefaultBinder` once on the sim thread.

#### 9.8.2 Check 2: parking bound proxies without a hook on `0xD80BC0`

Bases first, because they caused the step 8 error: host interface methods (`0xD7EC50`, `0xD74390`, the method
table of V-023-2) take the interface pointer; `0xD80BC0`, `0xD7FE80`, `0xD77920`, `0xD74B20`, `0xD758A0` take
the host object, which is the interface pointer `-8` (`0xD7EC61`, `0xD818F2`, `0xD81CE8`). Offsets below are
from the **host object**.

| Structure | Layout and use | Tag |
|---|---|---|
| Pending list `+0xBD8` (next) / `+0xBDC` (prev) | doubly linked, node 0x30 bytes: `+0x08` class-name string, `+0x18` id (64-bit), **`+0x20` state**, `+0x24` proxy, `+0x28` second object, `+0x2C` "counted" byte, `+0x2D` task-object byte. Appended by `0xD78130` | [verified] |
| Pending index `+0xBE4` | hash map id -> node, filled by `0xD736F0` (`0xD72B00`) right after the append | [verified] |
| Init map `+0x1708` | id -> node payload; filled by `0xD80BC0` for state 0, walked by `0xD7FE80` | [verified] |
| Pre-init map `+0x1680`, live map `+0x1660` | id -> proxy; `0xD80BC0` moves pre-init entries to the live map after a `get_Target` call | [verified] |

- Bind `0xD7EC50` ends with: append a node with state 0 and the proxy, counted byte 1 (`0x769930`), then index
  it (`0xD7EE2B..0xD7EE60`) [verified].
- `0xD80BC0` on each node: state 0 -> state 1 and insert into the init map; states 1, 2, 3 have their own
  branches (3 is `DerefObj` and erase); **any other value falls through to the next node** (the
  `if state != 2 / if state == 3` tail in the decompile) [verified: compare chain at `0xD80C29`, `0xD80F3D`, `0xD810F1`, `0xD811EB`; the fall-through after the last compare from the decompile].
- `0xD7FE80` runs `PostLoad` only for nodes in the init map [verified].
- An id lookup (`0xD74390`: live map, pre-init map, then the pending index and `node+0x24`) finds a pending
  node's proxy in any state, so lookups by id keep working for a parked proxy [verified].
- Other readers of the list or the index (`0xD77BA0`, `0xD745A0`, `0xD74690`, `0xD7F6F0`) do not test the state
  [verified decompile].

**Park:** after host `+0xEC` returns non-zero for an object, the new node is the list tail (`[host+0xBDC]`, the
same word the bind reads at `0xD7EE3E`); write a value outside 0..3 (say 4) to `node+0x20`. **Release:** write 0
to N parked nodes; the next `0xD80BC0` queues them and `0xD7FE80` initialises them in that simulate pass. Sim
thread only, no code patch, no detour: S3PP's entry detour on `0xD80BC0` and s3 `[HostMapIterFix]`'s call site
`0xD814B6` are untouched. Open, for the compare mode: only the functions named here were read for uses of the
state (`0xD7EED0` writes 2 on the direct path; what else writes 2 is not found), the host's teardown and save
walks over the list were not read, and a save or quit with parked nodes must release or finish them first
(§3.3 rule 4).

#### 9.8.3 Check 3 (the part asked for): where footprints and portals register

| What | Where | Stage | Tag |
|---|---|---|---|
| Object footprint (Footprint component, descriptor `0x117B90C`, vtable `0x10438E8`) | **not in the stream load.** Slot `+8` `0x947B20` and slots `+0x10`, `+0x14`, `+0x18` make no direct call into the routing world to depth 2. The routing write is a later flush of the component's dirty bit (`+0x40` bit 1): `0x946E90` -> `0x946160` -> `RoutingWorld_UpdateObjectLot 0x82D280` and `RoutingWorld_UpdateObjectFootprint 0x833680`, called from `RoutingWorld_BlockerCheck2d 0x82E340` and `0x807090`; also `0x947590` (17 callers, among them `IC_World_ObjectSetHiddenFlags`) and `0x9470B0` (from `0xD442B0`) | after A1, on the sim thread, whenever one of these runs | [verified direct calls; indirect calls in the slots not followed]; which flush comes first after a page-in is not read [open] |
| Script portals (spiral stairs, ladders, elevators, subway and other object classes with an `AddPortals` method) | `PortalComponent.OnStartup` (PortalComponent.cs:266-272) -> the owner's callback -> `Route.AddPortal` (Route.cs:675-677) -> IC `RouteManager_AddPortal 0x757E10` | A4 (init) | [verified script]; the native caller of `PortalComponent.InvokeAddPortalsCallback` (PortalComponent.cs:275) is not traced |
| Script footprint switches (`World.ObjectEnableFootprint` and the like) | interaction code, and `OnStartup` of single classes (`ImageObject`); IC `0x78D520` | A4 or later | [verified script grep] |
| Wall doors, arches, lot floor and wall footprints | lot routing rebuild `RoutingSystem_RebuildLotRouting 0x835110` from `Lot_FinishLoad` and lot activation (s3 docs/60) | not part of a page-in: the lot shell stays resident | [cited from s3 60, not re-read] |

So nothing found in A1 writes the routing world, and a detached native create would not have to replay a
footprint event. It is still not worth a build (§9.1 row 5). The other 14 component classes were not audited.

#### 9.8.4 Does the main thread take `lot+0xD0`?

Yes, for one read each time. Three functions enter a critical section at `+0xD0` of a lot [verified: scan of all
416 `EnterCriticalSection` call sites for a `+0xD0` operand in the 24 bytes before the call, then decompile]:

| Function | Holds it for | Callers and thread |
|---|---|---|
| `Lot_FinishLoad 0xACF170` | the whole load | sim (s3 docs/38) |
| `0xAB2910` (returns the "loaded" byte `lot+0xC0`) | one byte read | **main:** `0xD6E350` <- `WorldManager_Update 0xC6D570` <- `WorldService_Update 0xC7E3C0` (main thread, s3 docs/38); the lot stage functions `0xAEA440`, `0xAEA680` <- `0xAEB2E0` <- `0xC7CEA0` (world render manager, also under `WorldService_Update`) and the imposter build. **sim:** `IC_World_PickFloorAtWindowPoint 0x78C0F0`, design-mode and object-designer ICs |
| `0xACB130` (render init of lot objects) | the same byte read | sim, from `Lot_Save 0xACB8A0` |

So a slice that holds `lot+0xD0` can make the main thread wait for that slice. The rule of §9.3 stands (hold per
slice, never across frames); with slices of one to a few objects the wait is under the frame budget. The other
twelve hits of the scan are taken to be objects of other classes with a lock at the same offset
(`0xCEF8D0..0xCF1550`, `0xD50150`, `RenderMessageBuffer_Post 0x593E60`) [inferred from the code ranges, not
decompiled]. A lock taken through a register loaded further back than 24 bytes would be missed by the scan.

#### 9.8.5 Claims and ledger

Added: V-023-10 stream handle cache `[0x11D6838]` / `[0x11D683C]`, 25 IC bodies, two plain stores; V-023-11
`SetValueInternal 0xE7B320` on an instance field takes no lock and touches no hash; V-023-12 `MakeGenericMethod`
reaches the reflection hash at `0xEAC75B`; V-023-13 pending node layout and the state fall-through in
`0xD80BC0`; V-023-14 `PostLoad` runs in `0xD7FE80` (replaces V-023-4); V-023-15 Footprint component load makes
no direct routing call; V-023-16 `0xAB2910` on the main thread under `WorldService_Update`. I-023-9 is now: EA's
reader runs on the worker only for allow-listed pages and with the stream lock [inferred, build B]. I-023-10:
parking by state value [verified paths, inferred complete; compare mode]. I-023-11: of 18,437 parameterless
gameplay constructors 121 reach an EA internal call and 204 write a static [verified from the call index; the
index does not see reflection or delegate calls].

Proposed for the sims3-modernization ledger (docs/51), not entered by this package: V-023-10, V-023-13,
V-023-14 (the last one corrects the reading that `0xD80BC0` invokes `PostLoad`).

### 9.9 Multi-tick check: what build A slices and what stays whole (Rodney 2026-11-26)

Rodney: "For stalls, can't we spread them over multiple ticks?" The rebase answer is docs/022 §8.8. For a lot
page-in, §4 had two stalls per ordinary lot under L0: steps 1-7 in one call (12-40 ms) and step 8 on the next
tick (8-40 ms). Against build A (§9.2, W1 on a plain worker, W2 on the sim thread):

| L0 piece | Build A | Largest piece left | Tag |
|---|---|---|---|
| Steps 1-3 file, package reads, stream begin | W1 on a worker; `0x94FF00` not called | 0 on the sim thread | [verified §9.8.1 row 1] |
| Step 4 managed read | W2 on the sim thread: EA's `PersistReader` over the whole stream, **one call** | **4-20 / 20-150 ms** | [verified §3.2] |
| Step 5 native create | A1, N objects per frame | one object, 25-70 us; a cold object definition is a synchronous resource get (read + decode under `g_ResourceLock`) | [verified §1 step 5a] |
| Step 6a bind, 6b post-loads | A2, A3 in slices | one record's `PersistPostLoad` (gameplay code) | [verified §9.8.2] parking |
| Step 7 lot lists | in A4, `lot+0xD0` per slice | microseconds | [verified §9.8.4] |
| Step 8 init | A4, N parked proxies per tick | one object's `PostLoad`: a heavy `OnStartup` is as long as in vanilla | [verified §9.8.2] |

So stall 2 is gone into slices, and stall 1 leaves one indivisible piece: the stream read. The others below are
smaller or not part of a page-in.

| Piece still whole | Size | Split proposed | Tag |
|---|---|---|---|
| **Managed read of one stream** (step 4, EA's reader) | 4-20 ms ordinary, 20-150 ms dense | **Our own cursor reader** of the same format: reads K records per slice and leaves a fix-up entry for each reference instead of EA's recursion (a reference pulls its target in, PersistReader.cs:366-381, which is why EA's reader cannot stop between records). Delegates, `IPersistable` classes and not-allowed classes become fix-ups resolved in A3. The same reader is build B's worker reader (§9.8.1 "needs our own replacement"), so the work is shared. Fallback: L2 chunked pages | [inferred] |
| S0 class table, first page with cold classes | not measured; class resolve, static constructors, first-time transforms | one class per slice (the cache is per class); warm the classes named by the region manifest's class list in idle frames after world load | [inferred] |
| Cold object definition in A1 (`0xC6E490` synchronous get) | one read + decode, up to milliseconds on a cold disk | the `AsyncLoader` requests of S0 (§2.1) make it a hit; a slice that still meets a miss stops before that object and retries next frame (cache test before the call) | [verified 39] path; retry [inferred] |
| One object's `PostLoad` / `OnStartup` | vanilla size | not split (gameplay code); a heavy class gets a frame of its own, by the §6 per-class timers | [inferred] |
| Script heap collection started by A2-A4 allocations | tens of ms when it happens | s3 GC budget (docs/13); not a page-in step | [verified s3 13] |
| Routing colours when region chunks are appended | EA's flood `0x66CE10`, not measured | flood the new chunks only and join colours at the border (docs/022 §8.8.8) | [inferred] |
| Lot activation (`Lot_SetActive`, scene add, a routing rebuild `0x835110` if the lot's routing is dirty) | not a page-in; S3SS spreads the scene add | out of scope here | [cited s3 60, 68] |

Added claim: I-023-12 with our own cursor reader no page-in piece is larger than one object's init or one record
[inferred, build A plus the reader].

### 9.10 Build A: built, self-checked, not run (2026-11-26)

Branch `feature/loader-a-1126`. Code: `native/atlas/loadera.inl` (included by `pagedlots.cpp`, so `build.cmd` and
`atlas.cpp` are unchanged), the `loadA` command in `mods/atlas/src/PagedLots.cs`. Switch `[PagedLots] LoaderA=0`
(default off), `BudgetMs=3`; needs `Probe=1`; Steam 1.67 only (the probe's gate; EA 1.69 not mapped). With the
switch off `loadA` is the probe's `in`.

What build A is, against §9.2: the sim-thread half is **L0 plus parked binds** (§3.1 L1b with parking), not the own
create loop. The worker does W1 only; the managed read (step 4) stays inside EA's call. Stages, at most one per
script tick:

| Stage | Thread | Does |
|---|---|---|
| W1 | worker | the probe's `LastPage`: read, length, CRC-32, DBPF index, header. The sim thread keeps ticking |
| call | sim | package open, resource table, lot vtable `+0x24` under `lot+0xD0`, names (`In` mode 1); right after the call every new pending node at state 0 **whose id is an object the call put in the lot** gets state 4. Other new nodes (the second append path `0xD7F6F0`) are left to EA and counted |
| release | sim | N parked nodes per tick back to 0, in bind order; `0xD80BC0` and `0xD7FE80` init them in the same simulate pass. N halves when the tick's excess over the 20-tick base passes `BudgetMs`, doubles under a quarter of it, +1 under half (1..256) |
| publish | sim | when no released node is at state 0 any more: scene add `0xAC1130` under `lot+0xD0` |

Until publish: no scene add (the imposter stays), `lot+0xBA` held at its value from the begin, and if `lot+0xC1`
turns on or `Busy()` reports a save or no world, every parked node is released at once (§3.3 rules 3 and 4). At
publish the byte gets the held value OR what EA wrote meanwhile (`atlas:loadA imposter lot=.. lot+0xBA held .., EA left
.., published ..`): the lot is whole by then, so EA's mark stands.

Rule review fixes (2026-11-26, same day):

- **Household and selected Sims (script half, before every step):** everything parked is released at once when a
  household, selected or unknown-scope Sim (no description or no household) is within `FarM` of the lot or refers to
  it (on it, home, exit slot, posture container, queued interaction target), when the lot is the active or pending
  active lot, or when the active household is unknown (`atlas:loadA release-all lot=.. hurry (<reason with the Sim id>): N parked nodes released at once`).
- **Save:** EA's `Gameflow.DisableSave` cannot hold a save for us: its lock is a running interaction of a Sim (an
  instance without an actor is dropped on the next check). Instead: `loadA` refuses while a save is in progress; each
  tick, `OptionsModel.SaveGameInProgress` releases everything (EA's save task sets it and yields a tick before it
  checks and writes); and inside the save, synchronously, `LoadSaveManager.ObjectGroupSaving` releases everything. A
  save therefore meets EA's own state 0, not 4 [inferred for the order; the queue saves mid-release and reloads that
  save].
- `Finish` reports EA's path only when the call ran (`r <= -20`); a worker still running refuses the next `loadA`,
  and its handle is closed only after it ends.
Dispatch: the script half sends only the paged lot (`loadA` refuses any other lot id: main-world lots keep EA's
load); the native side takes EA's path (`In` mode 0) when the switch is off, a shape check failed at start, the
pending list does not read as a sane ring, the worker does not start, or W1 refuses the page. After the call there
is no way back: a failure releases everything parked. Household: the script half re-checks the lot (active
household unknown, active lot, a household lives there, household property: refused); household lots are never
paged in the first place.

**Hook points, verified with capstone on `game-copy/bin/TS3W.exe` (Steam 1.67, link stamp `0x52DEC247`):**

| Site | Bytes / reading | Used for | Tag |
|---|---|---|---|
| `0xD7F35D` | `lea ecx,[eax+8]; mov [0x11EE514],eax`: the global holds the host **object**, the interface is `+8` | `H = [0x11EE514]` | [verified] |
| `0xD7EE2B` | `lea ecx,[esi+0xBD0]; call 0xD78130` (esi = interface): bind appends to `H+0xBD8` | list base | [verified] |
| `0xD78153` | append: `node+0` = sentinel, `node+4` = old tail, old tail `+0` = node, `H+0xBDC` = node | ring layout, tail = `[H+0xBDC]` | [verified] |
| `0xD80BD7..0xD80C26` | `ebx = [H+0xBD8]`, loop until `ebx == H+0xBD8`, state `[node+0x20]` | walk, state offset | [verified] |
| `0xD80C60` | `mov dword [node+0x20], 1` on the state-0 branch, then insert into `H+0x1708` | state 0 -> 1 | [verified] |
| `0xD80F3D`, `0xD810F1`, `0xD811EB` | `cmp eax,1/2/3`; the last `jne 0xD80C7A`, which is the next-node step | **state 4 is skipped** (closes the "from the decompile" part of §9.8.2) | [verified] |
| `0xD81CF5`, `0xD81D14` | `call 0xD80BC0`, then (one `mov ecx,ebx` later) `call 0xD7FE80`; the in-between `0xD81CFA..0xD81D0D` only runs two calls when `[esi+0xA2C] <= 0` | release and init in the same pass | [verified] |
| `0xC70320` | `55 8B EC 83 E4 F0 81 EC 34 03 00 00`; callers: only the three vtables `0x10641D4`, `0x106528C`, `0x1079D8C` | the call, unchanged | [verified] |
| `0xD7F82C` | `lea ecx,[esi+0xBD8]; call 0xD78130` in `0xD7F6F0` (esi = host object), the **second append path**; called only from host methods `0xD80B80` / `0xD80BA0` (slots `0x108B770` / `0x108B774`, `add ecx,-8` then the call) | why only nodes of the page's ids are parked | [verified] |
| `0xD80E9E..0xD8130B` | destroy-queue walk: for each id in the queue at `H+0xC04`, find the pending node by id (`0xD80ED0..0xD80EEA`); at `0xD8126C` `cmp [node+0x20],0; jne 0xD8130B`: the node is dropped **only at state 0**, any other state is skipped | a parked object destroyed while parked keeps its node; after release EA runs `PostLoad` on it as it would for a state-1 node | [verified] |
| `0xD77BDC` | find-by-id in `0xD77BA0` (slot `0x108B83C`): walks the ring comparing `+0x18` / `+0x1C`, no state test | lookups by id find parked nodes | [verified] |
| `0xD781D0` | list free, called once from `0xD7CDC6` (`lea ecx,[esi+0xBD8]`, host reset): frees every node whatever its state | a parked node at teardown is freed, never initialised | [verified] |

The eleven shape rows (the ten above it plus `0xD7F82C`) are checked byte for byte at start (`atlas:loadA start version 4
LoaderA=1 BudgetMs=3 Verbose=0 shape 11/11 self-check PASS: on`); any mismatch sends every
`loadA` to EA's path. No byte of the game is written, no detour; S3PP's entry detour on `0xD80BC0` and s3
`[HostMapIterFix]` (`0xD814B6`) do not touch the checked bytes, and sims3-modernization has no patch at any of them
[verified grep of its native and mod sources].

**Self-check (synthetic, `rundll32 atlas.asi,AtlasLoaderASelfCheck`, and at start with `Probe=1`): PASS, 20 checks.**
A fake host with EA's ring layout and a fake tick (0 -> init and 1, 1 -> 3, 3 erased, other states skipped): only
the nodes appended after the old tail, at state 0 and with a page id are parked; a foreign node appended after the
old tail stays at 0, is counted and is initialised by the next tick (a mutation that drops the id test fails 4
checks); a tick inits only unparked nodes; release goes in
bind order; pending clears after the tick; a node someone took off the list is not written; a tail no longer in the
list parks nothing; an empty list parks from the sentinel; a broken ring is refused; batch control; byte compare.
The probe's own self-check passes with the new `loadA same` parse (30 checks).

**Log lines** (`atlas.log`, Rodney's logging rule of 2026-11-26): every loader A line is `atlas:loadA <code>
lot=0x<lot id> <text>`. One line per stage change, decision, refusal, fallback or fault; nothing per tick or per
object unless `[PagedLots] Verbose=1`; each code prints its first 5 lines per session, then is only counted
(`lines suppressed N` in the summary and status lines). Codes:

| code | when | ids and values |
|---|---|---|
| `start` | boot | version, `LoaderA`, `BudgetMs`, `Verbose` read back, shape N/11, self-check PASS/FAIL, on / off / SKIP |
| `shape-mismatch` | boot, a shape row differs | first address, count |
| `self-check` | boot and rundll | checks, failed |
| `dispatch-a` / `dispatch-ea` | begin: our path / EA's path with the reason | budget, base tick, batch cap |
| `refused` | begin or before the call: worker still running, save or world change, no page root | reason |
| `w1-ok` / `w1-refused` | W1 done: page bytes, CRC, objects, generation, ms / the check that failed | |
| `call` | after the lot load call | call ms, parked count, park ms, other new nodes |
| `foreign` / `no-park` | new nodes not of the page (first node id) / park not possible | node id, count |
| `released` | last parked node back to EA (stage 3 -> 4) | count, ticks |
| `release-all` | hurry (script half reason with the Sim id: household, selected or unknown Sim near or referring, active lot, save starting or writing), lot made active, save or world change, abort, the call did not give the page | count, lost |
| `fault` | a fault while releasing, with the step | node index |
| `stuck` | released nodes still at state 0 after 600 ticks | count |
| `imposter` | publish | `lot+0xBA` held, EA's, published |
| `summary` | end of each loader A run: the P1 probe's timer names | w1, wait, call, park, release ticks, last batch, init excess (sum, worst tick), scene, lost, other, total, suppressed |
| `status` | `status` command (never limited) | state, counters of this run, and session counters: runs, path A / EA, refused, hurry, faults, stuck, worst init excess, worst total |
| `trace-batch` | `Verbose=1` only, one per release tick | tick ms, released, next, per tick |
| `script-result` / `script-summary` | script half after each `loadA` | native code, path, ticks, wall ms / saves started, hurries, first hurry reason |
| `world-quit` / `save-hook` / `save-hook-failed` | script half; `save-hook` once at start when the save prefix went in (§9.10.1) | |
| `save-drain` | the save prefix, only when loader A is in flight: `passes=N left=M (save / travel save)` | passes, nodes left |
| `save-drain-timeout` / `save-drain-failed` | 10 passes and still uninit nodes (a normal save is then refused by the save guard) / a yield threw | count |
| `save-block` | only without the save guard branch: the block that would have been set | reason |

Faults inside the call keep the probe's `p1: native fault .. in LoadA, step '..'` line. The call itself still logs the
probe's `p1 time in:` line (`file` = W1 on the worker).

**Gaps:**

1. Not run. The first job shows whether a parked node is read in a way that fails (kill criterion 4).
2. The call is still one piece (steps 1-7 of the lot, 12-45 ms ordinary, 55-245 ms dense, §4). Build A slices only
   the init (step 8). The own create loop of §9.2 A1/A2 is not built.
3. W1 checks the page; EA's package code then reads the file again on the sim thread (warm file cache). Feeding the
   W1 buffer to the call (memory stream) is not built.
4. Save: two nets release everything before or inside a save (rule review fixes above); no save is held back. A
   save that walks the pending list before its first object group, started outside `OptionsModel` and inside the
   one tick before our check, would still meet state 4. Answered in §9.10.1: the save never walks the list, but travel
   saves and a task-order race write parked objects without their init; the fix is a prefix on the save forwarders. The queue
   saves once mid-release (dense lot, harness pace 1 node every 10 ticks) and reloads that save.
5. One lot at a time (the probe has one page); "between lots" is a design rule here, not exercised.
6. No guard detour on `0xC70320` (§9.4 second bullet): build A never leaves a lot half-created across ticks, only
   parked inits, so nothing of ours is in flight inside EA's function.
7. `BudgetMs` governs the release batch only; the budget does not cover the call.
8. The batch time is the whole tick minus the 20-tick base: other work in the tick counts as init cost.

#### 9.10.1 Gap 4 answered: saves with parked nodes (static, 2026-11-26)

Static only, Steam 1.67 `game-copy/bin/TS3W.exe` (capstone), the local script decompile and the NRaas source clone
(read, not copied). No game run.

**Which saves set `OptionsModel.SaveGameInProgress` before writing.** The flag is set on the first line of
`OptionsModel.SaveGame(bool, bool, bool)` (OptionsModel.cs:513), before the async branch queues `SaveGameTask` and
before `SaveGameSynchronous` (:944) reaches the static forwarder (:1109). So the menu save, Save As, the quit and
Edit Town prompts, the world move, Passport, EA's `AutoSave`, NRaas Saver and Traveler's prompt save (s3 docs/353
§1.3 S1-S10) all set it first [verified]. **Not set:** the travel saves, which call the static
`LoadSaveManager.SaveTravel()` directly: `GameStates.SwitchWorlds` (GameStates.cs:1643, :1678; vacation, university and
future travel, out and back), `EditOtherTownSwitchWorlds` (:1785) and NRaas Traveler's copy of both
(`GameStatesEx.cs:1599`, :1716) [verified]. `SaveWorld` (Edit in Game, OptionsModel.cs:961) and the Bin exports do
not reach the save body `0xAB1030` (s3 docs/353 §1.3) [cited].

**Native order of one save** (sim thread, all inside the one script call `LoadSaveManager_SaveGame_Impl 0x742A50`,
call `0x742A95` -> `0xAB1030`; no simulate pass runs inside it) [verified unless marked]:

| # | Step | Address | Script objects |
|---|---|---|---|
| 1 | save info and paths, legacy rename | `0xAAE950` (`0xAB10DB`, `0xAB10F6`), `0xAACE80` | no |
| 2 | package write `0xAAC110` (`0xAB12AF`): "S3" header resource | `0xAAC140..0xAAC2A0` | no |
| 3 | routing world save, when a routing world exists | `0x834FC0`, `0x8293D0`, `0x829C40` (`0xAAC2B3..0xAAC2C6`) | no |
| 4 | save listeners: slot `+0xC` of each entry of the list at `this+0x20` | `0xAABB80` (`0xAAC2F3`) | listeners not read [open] |
| 5 | `World_Save 0xC6D460` (`0xAAC320`): world resources, three `Package_CopyResources`, `0xC6BCC0`, lot index `0xC61DC0`, then `World_SaveLots 0xC62860` | | |
| 5a | save context `0x936EB0` (`0xC628A1`); `0x936DB0` (`0xC628F1`) calls slot `+0x14` of each script-state manager; the script component manager (vtable `0x1043F8C`) `+0x14` = `0x94F140` -> `0x94ED90` -> host interface `+0xFC` = `0x769CB0` = managed `BeginSaveObjects` (with `world+0x45` clear the begin comes at the world lot through `+0x18` `0x94F180`) | | writer created, nothing written |
| 5b | per lot in `world+0x9C`, lot slot `+0x1C` (`Lot_Save 0xACB8A0`): header, imposter, routing `0xAB1E60`, layers, then `Lot_SaveObjectGroup 0xC6F520` | | |
| 5c | in `0xC6F520`: native object list walk `0xC6F5F0..0xC6F683`, per-lot manager setup `0x936E80` / `0x936D40` / `0x936E40`, then, **if `lot+0x75`** (written 1 at `0xC6E46D`, 0 at `0xC71B58`), managed `SaveObjectGroup` (name at `0xC6F868`, call `0xC6F87A`): **`ObjectGroupSaving`**, then the group's `PreSave` (`SaveObjectStack` for objects with a stack, ScriptObjectGroup.cs:38) | | first `ObjectGroupSaving` = first lot with a group |
| 5d | per object `Object_SaveRecord 0x939220` (`0xC6F9B4`) -> `0x935B50` (`0x939410`) -> component slot `+0xC`; script component (vtable `0x1043F0C`) `+0xC` = `0x94F280` -> `0x94EEA0` -> host `+0x100` `0xD744E0` = managed `SaveObject` (`GetProxy`, `AddObject`; `PersistPreSave` for the two `IPersistPreSave` classes, PersistWriter.cs:484) and host `+0x104` `0xD74540` = `SaveObjectStack` | | indexed, no field written |
| 5e | the world lot `world+0xB0`, same steps (LotManager's handler acts on the global group only, LotManager.cs:967) | | |
| 5f | script-state sections `0x937100` (`0xC629F5`) -> manager end `0x94F600` / `0x94F640` -> `0x94F3D0` -> host `+0x108` `0x769F80` = managed `EndSaveObjects`: `PersistWriter.End` serializes every indexed object | | **all field writes** |
| 6 | post-save listeners `+0x14` (`0xAABBC0`, `0xAAC34A`), then commit and copies (s3 docs/15 steps 6-11) | | no |

- **The save never reads the pending list.** None of the save-side callees above (`0x769CB0`, `0x769D40`, `0x769E60`,
  `0x769F80`, `0x94ED90`, `0x94F3D0`, `0x94F600`, `0x94F640`, `0x937100`) touches `H+0xBD8`, `+0xBDC` or `+0xBE4`
  [verified bodies]; the readers of those words (§9.8.2, §9.10 hook table) are bind, init, destroy queue, find-by-id and
  teardown, none on this path [verified for the save wrappers; not a whole-program proof]. State 4 or 0 at save time
  writes the same bytes.
- **A parked object is saved anyway.** It is in the lot's native object list (5c, 5d), and `SaveObject`'s `GetProxy`
  finds its proxy through the pending index in any state (`0xD74390`, §9.8.2). Its `Target` was set at bind, but
  `ScriptProxy.PostLoad` (ScriptProxy.cs:261, the target's `Init` with post-load set), which `0xD7FE80` runs, has not
  run. The object is written **without its init** [verified path].
- Before the first `ObjectGroupSaving`: steps 1-4, `BeginSaveObjects`, and index-only `SaveObject` calls for lots
  earlier in `world+0x9C` that have no script group. No script field is written before 5f [verified order]. A lot with
  script objects and `lot+0x75` clear is not expected [inferred from the two writers, which sit in the group create
  and destroy paths].

**The window: yes, two.**

1. **Travel saves** never set the flag; only the `ObjectGroupSaving` net fires, inside `0xAB1030`, where no simulate
   pass can run. Releasing there turns 4 into 0 but runs no init, so the parked objects are written un-init
   [verified path].
2. **Flagged saves:** the release happens in our tick. Whether a host pass (`0xD80BC0`, `0xD7FE80`, called from host
   simulate `0xD81840` at `0xD818FF`, `0xD81CF5` / `0xD81D14`, `0xD81EFD`) runs between that release and the save
   task's resume after its one `Simulator.Sleep(0)` (OptionsModel.cs:1053) depends on the task order within a pass
   [inferred, not traced]. If none runs, same as 1.

Releasing to 0 is **not enough**: the file is the same either way. An un-init object probably round-trips (its fields
are the ones just read; `ExecutePostLoads` already ran inside the call), but it is not EA-equal: EA never saves a
loaded object before its init, an object with a saved stack gets a task entry for a proxy that never ran, and a
persisted field that `Init` sets is missing until the next load [inferred]. Init must run before 5f.

**Fix (earliest safe hook):** a prefix on the static forwarders `Sims3.SimIFace.LoadSaveManager.SaveGame`
(LoadSaveManager.cs:175) and `SaveTravel` (:184). Every S and T path, NRaas Traveler included, calls them, and they
run before `0x742A50`, so before any write (the s3 docs/353 H2 site; ErrorTrap's replacement instance sits below
them) [verified callers]. In the prefix, when loader A has parked nodes, or released ones still at state 0 or 1:
latch "saving" (no new park until the postfix), release all, then `Simulator.Sleep(0)` until none of the page's nodes
is at 0 or 1, at most 10 passes. EA's own pass runs the inits. The forwarder runs in the save task, which EA itself
yields one step earlier in both `SaveGameSynchronous` and `SwitchWorlds` (GameStates.cs:1642, :1677) [verified]. Cap
hit: log `release-all .. save-uninit N` and count it. Keep the `ObjectGroupSaving` net as the last line; a parked
node found there means the prefix was bypassed. Order: this prefix runs before s3 docs/353 H2, which must not yield.

**Built (2026-11-26, not run):** one shared save bracket, `mods/atlas/src/SaveBracket.cs`: the only swap of the two
forwarders in the Atlas script mod (`FreezeSwap.Patch`, the ts3fixes mechanism, copied unchanged from
`feature/frozen-sim-1126`), with ordered `Pre` / `Post` handler lists; the swap goes in on the first `Register`, so
nothing is swapped while every feature that needs it is off. Loader A registers order 10 (before the freeze's release
at 20) only with `LoaderA=1` and a passed shape check (native `LoadASaveDrain(-1)`). Its `Pre` calls
`LoadASaveDrain(1)` (latch `saving`: no new park, the state-2 call waits; release all), then `Simulator.Sleep(0)` and
`LoadASaveDrain(2)` until no released node is present at state 0 or 1, at most 10 passes, logs `atlas:loadA
save-drain lot=.. passes=N left=M (save / travel-save)`, and when M > 0 `save-drain-timeout` and
`AtlasSaveBlock(2, ..)`: the save guard of `feature/rings-fog-1126` (docs/029) then refuses a normal save at
`0x742A50`; a travel save cannot be refused there and goes on. Its `Post` drops the latch and the block. Until that
branch is merged, `AtlasSaveBlock` links to a logging no-op (`/alternatename`, same name and signature). State 1
counts as not done although `0xD7FE80` runs the init map in the same pass: one extra pass. Self-check: `Uninit` counts
0 and 1 and is 0 once the nodes moved on (20 checks). `ObjectGroupSaving` stays as the last net. Open: whether EA's
save writes the save task's own frames (the bracket's frame is on its stack during the yields) is not read.

Forcing the pass synchronously (no yield) is possible but not proposed: with `ecx = H`, call `0xD80620`,
`0xD80BC0(0)` and `0xD7FE80` (plus `0xD74800`, `0xD7F8B0` when the word at interface `+0xA2C` is <= 0), as
`0xD81CED..0xD81D14` does. That runs EA's pending work for every node early and nests `Init` calls inside the save
task's managed frame; the argument of `0xD80BC0` (0 at both sites, from the register flow) and the job of `0xD80620`
are not read [open].

Claims: V-023-17 `OptionsModel.SaveGame` sets the flag at :513 before either branch; the travel saves call
`SaveTravel` directly and never set it. V-023-18 native save order 1-6 above: first `ObjectGroupSaving` at 5c, all
field writes at 5f. V-023-19 no save-side callee reads the pending list or node state. V-023-20 a parked object is
indexed and serialized through `GetProxy` without its `PostLoad`. I-023-13 a host init pass between our tick release
and a flagged save's write depends on task order. I-023-14 `lot+0x75` means the lot has a script group. Proposed for
s3 docs/51, not entered by this package.
