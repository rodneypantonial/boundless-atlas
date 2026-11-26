# 016. Paged lots, static half of P1: package C1s (2026-11-26)

Package C1s of docs/012 (= the static half of docs/007 P1). Static only: `TS3W.exe` 1.67 (Steam) in the Ghidra
project of sims3-modernization (headless, read-only: `DecompileTo`, `XrefsTo`), capstone for `ret` forms and vtable
dumps, and the local decompile of ScriptCore, SimIFace and the gameplay assemblies. No game run, no code.

Tags: [verified] = read in the disassembly, the decompile or the decompiled script code (local only);
[inferred] = reasoning, not read or not run. Addresses are 1.67 Steam; EA 1.69 is not mapped.

## 0. Verdict

**Go for the P1 probe build.** Nothing found blocks it, and the native side is better than docs/007 assumed: EA's
lot object save and load already have a **per-lot script-state mode**, so a page is EA's own format and the load
entry runs its own begin and drain.

| Question | Answer | Tag |
|---|---|---|
| 1. `static` token | EA has no static reference: an object reached through an instance field is written in full, once per stream, and read back as a private copy. Every class on the docs/013 list can be restored: by static field, by lookup key, by EA's own rebind at load, or by a copy that equals what a vanilla load produces. No class fails both token and copy. | [verified] per class, §2 |
| 2. Second save cycle over one lot | Self-contained (own class table, object table, key table). There is no global script index to disturb: indices live in one managed writer and one native per-pass context. | [verified] §3 |
| 3. Page-in while the world is live | Feasible on paper. Lot vtable `+0x24` `0xC70320` with our own I/O set does begin, create, bind, post-load and end by itself. The world-load events do not fire, which decides what a page may contain. | [verified] structure; the run is P1 |
| 4. Sim-reference rule | Four cheap checks per instantiated Sim (§5). Route actions hold portals only during `DoRoute`; portals are resident classes anyway. | [verified] fields, [inferred] sufficiency |
| 5. Kill criteria | None met. Six design corrections for P1 and P2 (§6), eight items the probe must read or measure first (§8). | - |

## 1. The native model, corrected

docs/007 finding 1 called `0x94FF00` / `0x94EF80` functions of "the script-state manager". They belong to a
**per-pass I/O context** of the script component type, and they are called through its vtable, not by the lot code.

| Item | What | Tag |
|---|---|---|
| I/O set | A 0x40-byte struct, zeroed by `0x936EB0`, filled by `0x9375A0(set, a, b)` (`ret 8`): one I/O context per component type ("Objects/IOContexts"), destroyed by `0x936CE0(set)`. Created on the stack by the world save `0xC62860`, by the lot loaders `0xC64630` and `0xC678D0`, and by `0xC6E060`. `set+0x19` = "persist tables are world-level" (set by `0x936DB0` from world manager `+0x45`). | [verified] |
| Script I/O context | ctor `0x94FB10`, vtable `0x1043F8C`: `+4` `0x9501F0`, `+8` `0x950240`, `+0xC` `0x94FB60`, `+0x10` `0x94F390`, `+0x14` `0x94F140`, `+0x18` `0x94F180`, `+0x1C` `0x94F640`, `+0x20` `0x94F600`. Fields: `+0x18..+0x20` pending (id, index, stack index) vector, `+0x28..+0x30` create-by-class-name vector, `+0x38` native reader handle, `+0x3C` native writer handle, `+0x40` load begun, `+0x41` save begun, **`+0x42` script state is world-level**. | [verified] vtable dump and decompile |
| Load, per lot | `0xC70320` -> `0x937260` (sites `0xC70E8E`, `0xC70ED2`) -> slot `+8`: when `+0x42` is 0 it calls begin `0x94FF00` with the **lot's** stream. After the create loop `0x936DF0` -> slot `+0xC`: when `+0x42` is 0 it calls the drain `0x94EF80`, then creates the objects that have only a class name (host `+0xE4`). | [verified] |
| Begin `0x94FF00` | `__thiscall(ctx, streamCtx)`, `ret 4`. Clears the pending vector, reads one int (negative = no script state), then opens resource type `0x06B981ED`, instance 1, **from the package behind the stream context** (section version 1; version 0 is an inline blob), and calls host `+0xE8` `0x769B80` (managed `BeginLoadObjects`). | [verified] |
| Drain `0x94EF80` | `__thiscall(ctx)`, no stack arguments. Guarded by `+0x40`. Per entry host `+0xEC` (bind) and `+0xF0` (task stack), then host `+0xF8` `0x769470` (`EndLoadObjects`), releases the reader. | [verified] |
| Save, per lot | `0xC6F520` -> `0x936E40` -> slot `+0x18` `0x94F180(lot)`: begins a script save cycle (`0x94ED90`: native writer, host `+0xFC` `BeginSaveObjects`, sets `+0x41`) **only when the lot is the world layer** (world manager `+0xB0`). Per object `0x939220` -> script component save `0x94F280`: index from host `+0x100` when `+0x41` is set, else -1. Section end slot `+0x1C` `0x94F640` -> `0x94F3D0`: with `+0x41` set it writes resource `0x06B981ED` instance 1 into the stream's package (host `+0x108`, `EndSaveObjects`) and frees the writer. | [verified] |
| World-level mode | A save game sets `+0x42` (slot `+0x14` at save; slot `+4` with a stream at load, caller not traced): one script stream for the world, per-lot sections empty. | [verified] save side, [inferred] load side |
| Host vtable | `0x108B690` (slot `+0xE8` holds `0x769B80`, checked). | [verified] |
| Lot vtable `0x1065268` | `+0x14` `0xAC01E0`, `+0x18` `0xACF9D0`, `+0x1C` `0xACBF50`, `+0x20` `0xC6E060`, `+0x24` `0xC70320`, `+0x28` `0xC6F520`. | [verified] dump |

This matches docs/013: EA world files carry no script indices for lots (per-lot mode, cycle begun for the world
layer only), save games carry indices into one stream (world-level mode).

**Calling conventions** (capstone, all `ret` forms of each function):

| Entry | Convention | Stack bytes |
|---|---|---|
| `0xC70320` load objects | `__thiscall(lot, streamCtx, a3, set, byte* flag)` | `ret 0x10` |
| `0xC6F520` save objects | `__thiscall(lot, streamCtx, a3, set)` | `ret 0xC` |
| `0x94FF00` / `0x94EF80` | above | `ret 4` / `ret` |
| `0x94ED90` begin script save | `ecx = ctx`, no arguments | `ret` |
| `0x9375A0` / `0x936CE0` / `0x936EB0` | `ecx = set` (+ two arguments for `0x9375A0`) | `ret 8` / `ret` / `ret` |
| `0x939B60` create from stream | `__thiscall`, 11 arguments | `ret 0x2C` |
| `0xACE0D0` `Lot_LoadObjectLayer` | `__thiscall(lot, a3, set)`; no-op when the object layer `lot+0x2D0` exists | `ret 8` |

No hook of sims3-modernization, S3SS or S3PP sits on any of these (`tools/hook-sites.ts`, docs/68 grep); only
`ObjectService_DestroyById 0x939420` has pass-through hooks of ours [verified].

## 2. The `static` token, class by class

**How EA writes it** [verified, `PersistWriter.GetObjectIndex` / `SaveObjectAsType`]: the writer knows three cuts
only: a type that is not persistable (written as null), a class with a custom formatter, and a class with group
affinity whose group is not in the writer (null, or a type 20 record when the class has a marshaler). A tuning
object, a definition singleton or a static array reached through an instance field is none of these. It is written
as an ordinary record, once per stream, and every referrer points at it by index. At load every referrer gets the
**loaded copy**, not the live static. EA's only by-name static mechanism is `PersistStatic` (fields marked
`PersistableStatic`, saved as declaring type, field name, value); none of the listed classes uses it.

Two consequences:

- A **copy inside the page** is what vanilla does at every load, except for one thing: in vanilla all referrers of
  one save share one copy, with pages each page has its own. That matters only for a class that is mutated after
  load or compared by reference across lots.
- A **static token** (resolve to the live static) gives the state of a session that was never saved. Both are
  states vanilla produces.

**Resolve rule for P2.** At page-out build a reverse map from live object to (declaring type, static field) by
reflecting over static fields of the listed types (depth 2: a static tuning object's instance fields). An object in
the map gets a static token; the marshaler reads the field back at page-in. An object not in the map is copied, and
only classes marked copy-safe below may be copied.

| Class (docs/013 list, by count) | Live source | Restore | Verdict | Tag |
|---|---|---|---|---|
| `RepairableComponent+Tuning`, owner has a `RepairableTuning` property (TVs, computers, stereos, dishwashers, ...) | owner's static tunable | **EA rebinds it itself**: `RepairableComponent.OnLoad` reads the owner's property by reflection (RepairableComponent.cs:1135-1141), called from the object's post-load init (GameObject.cs:6157-6178). Token and copy are both overwritten. | pass | [verified] |
| `RepairableComponent+Tuning` of `ScratchableRepairable` (all scratchable furniture, the 57-lot share) | private static `kScratchableRepairableTuning` (ScratchableRepairable.cs:13) | owners have no such property, `OnLoad` keeps the loaded value; token by static field; copy-safe (plain numbers) | pass | [verified] |
| `Slot[]` / `SitDirection[]` under `SitData`, `PetSurfaceData`, `Seat` | static arrays of the object class (242 static declarations) or arrays built per instance | arrays of enum values; no element write found in the three assemblies; copy-safe, token by field when found | pass (copy) | [verified] grep |
| `ReactionBroadcasterParams` | 263 static tunable fields; 5 inside static tuning objects (depth 2); 2 built per instance (`BuffSmelly`, `CandleData`, not shared) | token by field. **Token preferred over copy:** two EA sites write into a static instance at run time (CollectableRelic.cs:191, ImprovedProtestSituation.cs:2605) | pass | [verified] |
| `PlantDefinition` | static dictionary `mDictionary` by plant name (PlantDefinition.cs:81, 191, 240) | key = `PlantName` through `GetPlantDefinition`; fields are read-only | pass (by key) | [verified] |
| lists and arrays under `FishingSpotData` | prototypes parsed from the tuning table (FishingSpot.cs:84-93) | no static field holds them directly, so no token; read-only after the constructor, copy-safe | pass (copy only) | [verified] sites, [inferred] read-only |
| `WatchPerformForTips+Definition`, `ReactNegativePet+Definition`, `ReactNeutralPet+Definition`, `ViewObjects+Definition` | `Singleton` static of the outer class (PerformanceCareer.cs:986, PetReactions.cs:78, 121, ViewObjects.cs:70) | token by field | pass | [verified] |

**Classes that fail the token** (no name or key; copy only): the `FishingSpotData` collections, definitions built
with arguments (for example the menu-path definitions in PerformanceCareer.cs:213, 567), and
`ReactionBroadcasterParams` built per instance. A copy of each equals vanilla after a load. **No listed class fails
both.** A class added to the list later needs the same three checks: where the live object is, whether it is written
after load, whether it is compared by reference.

The token itself cannot be an EA class with group affinity (we cannot add the interface). The docs/007 design holds:
the writer's visited table is seeded with the index of our own token object; `AddObject` is public, the visited table
is the one private field [verified shape; the round trip stays I-007-3, P2].

## 3. A second save cycle over one lot

- **Self-contained: yes** [verified]. `BeginSaveObjects` makes a new `PersistWriter`; `End` writes its own object
  offset table, class table and resource key table. Nothing refers to another stream.
- **Global script index: none exists** [verified]. Indices are positions in the current writer's list
  (LoadSaveManager.cs:404-414) and die with it in `EndSaveObjects`. On the native side the pending vectors and
  handles are fields of the per-pass context. What is global are five managed statics (current native reader and
  writer, group reader and writer, task states); a cycle sets them and its end clears them. **So a page cycle can
  never run inside a save or load**, and outside one they are free.
- **Effect on the live world** [verified logic]: the same as an ordinary save, after which play continues:
  `PersistPreSave` on each visited object. With the group record also `ObjectGroupSaving` (Camera, LotManager,
  SACS, one store object), the group's `PreSave` (task stacks of `OneShotFunction` objects), and stack indices that
  stay in the live group (ScriptObjectGroup.cs `PreSave`, never cleared).
- `TestTaskSave` proves EA runs a managed cycle outside a save [verified, docs/007 finding 4]. It does not go
  through the lot save.
- **Gap:** in per-lot mode `0xC6F520` begins the script cycle only for the world layer. For another lot the probe
  calls `0x94ED90` on the script context of its own set first; then `+0x41` is set, each object gets an index and
  `0x94F3D0` writes the stream into the page's package [verified conditions; the call is P1].
- In per-lot mode the object save calls host `+0x128` `0x7693B0` before `SaveObject` (forwards to host `+0x12C`
  with two extra flags); not identified [open].

## 4. Page-in while the world is live

What `0xC70320` does on a lot that is already loaded [verified, decompile]:

1. Opens resource (`0x4D1A5589`, lot id) in the stream context; returns 0 when it is missing.
2. Compares component versions and sets `lot+0x9C` (refresh wanted) on a mismatch or the `forceRefresh` option.
3. Compares the saved lot position and rotation with the live lot and transforms objects when they differ; the
   same lot gives the identity.
4. Reads the per-lot native reference table (`NOBJ`, `0x7D47B0`) when the stream has one (`set+0x19` = 0 at save).
5. Sets the context on every I/O context, runs the section pass (script begin, §1).
6. Per object `0x939B60` with the saved id. `ObjectService_ReserveId 0x9399F0` returns 0 when a live object has the
   id; the create then fails and script message `0x7E44AD3` is posted.
7. End pass (script drain, class-name creates), then lot vtable `+0x30` for each created object, or destroy for the
   ones flagged `0x400000` (bind failed).

It does not clear or replace the lot's object vector; resident objects stay [verified: no such call in the body].
`Lot_LoadObjectLayer` then adds the objects to the scene (`0xAB5130`, `0xC71740`, `Lot_AddLotObjectsToScene`); it
cannot be reused as a whole because it returns at once when the object layer exists.

**EA precedent:** lot vtable `+0x20` `0xC6E060` builds its own I/O set, calls the lot's unload slot `+0x14` and
load slot `+0x18` with a context from the lot's resource binding, and destroys the set. That is a whole-lot reload
outside `WorldManager_LoadWorld` [verified structure; who calls it and whether it is reachable in the live game is
not traced].

**Managed side on a second run** [verified in the decompiled code]:

| Item | Behaviour | Consequence |
|---|---|---|
| `BeginLoadObjects` / `BindLoadedObject` / `EndLoadObjects` | work on the current reader only; `EndLoadObjects` runs every record's post-load and clears the statics | safe outside a save or load |
| `OnObjectGroupsPreLoad` / `OnObjectGroupsPostLoad` | called by name from `WorldManager_LoadWorld` only (string pushes `0xC6D1AF`, `0xC6D36F`) | **they do not fire at page-in** |
| `SharedObjectMarshaler` (EA's `Sim` token) | its table exists only between those two events and is filled only by Sims read in the same load | an EA Sim token in a page reads back as null or throws. **Every Sim must get our object token before EA's marshaler sees it** (the visited table is looked up first, PersistWriter.cs:449) |
| `Lot.mSavedData` | re-taken from the group only in the lot's `ObjectGroupsPostLoad` handler (Lot.cs:3807-3830), by type, first match | a `SavedData` copy in a page would be attached beside the live one and never taken. The alarm manager also holds the alarms of resident objects |
| group formatter | reuses the live group, attaches only new objects, raises `ObjectGroupLoaded`; the Gameflow handler then re-registers **every** attached script object, old ones included (Gameflow.cs:203-228) | second-run effect on live objects not read |
| group `PostLoad` | restores task stacks for every attached object that has a stack index, with indices left from earlier saves | stale indices against the page's task states |
| `Situation`, `Lot` post-load handlers | not fired | nothing to do while the group record stays out |

All four group rows vanish if **the page has no group record**: `0xC6F520` writes it only when `lot+0x75` is set
(`SaveObjectGroup`, string at `0xC6F869`) [verified]. The lot's `SavedData`, its alarm manager and its script-only
objects then stay resident with the lot shell.

**Probe recipe for P1** (sim thread; no save, load, travel or Edit Town; the five statics null):

- Out: new set (`0x936EB0`, `0x9375A0`), `set+0x19` = 0; `0x94ED90` on its script context; seed tokens; lot vtable
  `+0x28` with `lot+0x75` cleared for the call; `0x936CE0`.
- In: new set; lot vtable `+0x24`; the three scene calls of `Lot_LoadObjectLayer`; `0x936CE0`.
- Calls go through the vtable, so another mod's hook on a slot is honoured.

## 5. The Sim-reference rule, cheaply

Sim-side fields that hold lot objects [verified, field declarations and clear sites]:

| Holder | Field | Set | Cleared |
|---|---|---|---|
| `RoutingComponent` | `mRouteActions`, `mPreviousRouteAction` (portal and follow actions with their adaptors and `Route`; RoutingComponent.cs:122-124) | during `DoRoute` | end of `DoRoute` (lines 419-641), `OnReset` (248-250) |
| `SimRoutingComponent` | `RouteCurrentObject` (proxy of the object whose exit slot is held; :283) | `LockExitRoutingSlot` (:1832) | `FreeExitRoutingSlot` (:1846), checked in `OnInteractionEnded` (:1852) |
| `SimRoutingComponent` | `LockedDoorsDuringPlan` (:291) | route planning | `AboutToPlanRouteCallback` (:2007), route failure (:1338-1366) |
| `SimRoutingComponent` | `LastStairsUsedGuid`, `RouteFailureTurnJigBlocker` | - | ids only, not references |

Doors, stairs, elevators and other portals are resident classes (docs/007 §3), so the route-action and locked-door
references never point into a page. What can point at a pageable object is the exit-slot proxy, the interaction
queue (the mailbox case of docs/013), the posture container and carried objects [inferred for the last two, not
read here].

Rule for P4, per instantiated Sim, no reflection walk: the lot is not pageable when the Sim's current lot is the
lot, or its route is in flight (`mRouteActions` not empty) with the lot as destination, or `RouteCurrentObject`
or any queued interaction target or the posture container is on the lot. A Sim of unknown scope blocks. Far Sims
without a Sim object (docs/012 part B) hold nothing. Houseboat lots (316 references on 6 Isla Paradiso lots) stay
pinned.

## 6. Corrections to docs/007 and docs/013

1. **A page is an EA package context**, not two memory blocks: the object list as (`0x4D1A5589`, lot id) and the
   script stream as (`0x06B981ED`, instance 1) in the same package. docs/007 §6.2 changes; the page file can be a
   small package written by EA's own code.
2. **`0x94FF00` and `0x94EF80` are not called by us.** `0xC70320` runs them in per-lot mode. docs/007 §4 page-in
   steps 2-4 collapse into one call.
3. **Page-out needs `0x94ED90`** before `0xC6F520` (§3 gap).
4. **No group record in a page; `Lot+SavedData` stays resident.** This overrides docs/013 V-013-4's consequence
   ("the page carries the lot's alarm manager"). Alarms and broadcasters owned by paged objects travel as an extra
   root of our own class added to the current writer; its post-load re-registers them at page-in [inferred, P2].
5. **`0xC6F520` writes every object in the lot's vector** (`lot+0x14..+0x18`). Leaving resident classes out needs
   the vector bounds swapped for the call, or our own loop over `0x939220` [inferred, P1 decides].
6. **Sims need our token, not EA's** (§4).

## 7. Kill criteria

| Criterion | State |
|---|---|
| docs/007 kill 2 (lot load cannot run a second time) | not met statically; per-lot mode and `0xC6E060` say the code was built for it. The probe decides |
| docs/012 early switch to plan B | no reason found |
| id clash at page-in | new ids come from a generator (`0x7CFC00`) that is retried only against **live** objects (`0x939680`), so the id of a paged object can be handed out again. Not read how the generator draws. Guard: look the page's ids up before page-in, pin the lot on a hit |
| household-visible difference | none by construction: the probe and P4 exclude household lots |

## 8. Left for the P1 probe (first hour, before any call)

1. Stream context: constructors `0x7D76D0`, `0x7D7720`, `0x7D76F0`, open resource `0x7D8290`, close `0x7D7840`,
   destructor `0x7D7760`; how to get a package object for a new file or for memory.
2. Meaning of `a3` (stored in `set+0xC` and each context `+0x10`) and of the two arguments of `0x9375A0`; EA's own
   reload passes zeros where they can be followed.
3. Position of the script context in the set (`0x938B10`, `0x5AF020`).
4. Writers of `lot+0x75`; what the load side does with the saved group index.
5. Host `+0x128`.
6. The id generator `0x7CFC00`.
7. Thread and lock: `Lot_FinishLoad` holds the lot's critical section `+0xD0`; the probe should too [inferred].
8. EA 1.69 addresses for every entry in §1.

Batch destroy (docs/007 B2) and the routing cost of it are not part of C1s.

## 9. Claims

| ID | Claim | Tag |
|---|---|---|
| V-016-1 | Script I/O context vtable `0x1043F8C` and its slots; `+0x42` selects world-level or per-lot script state | [verified] |
| V-016-2 | In per-lot mode `0xC70320` calls begin (`0x950240` -> `0x94FF00`) and drain (`0x94FB60` -> `0x94EF80`) itself | [verified] |
| V-016-3 | `0x94FF00` reads the script stream as resource `0x06B981ED` instance 1 of the stream's package; `0x94F3D0` writes it there | [verified] |
| V-016-4 | `0x94F180` begins a per-lot script save only for the world layer; `0x94ED90` is the begin | [verified] |
| V-016-5 | Calling conventions and `ret` sizes of §1 | [verified] |
| V-016-6 | `OnObjectGroupsPreLoad` / `PostLoad` are raised only inside `WorldManager_LoadWorld` | [verified] one string reference each |
| V-016-7 | EA's writer has no static cut; statics reached through instance fields are written as ordinary records | [verified] |
| V-016-8 | `RepairableComponent.OnLoad` rebinds the tuning from the owner's property; `ScratchableRepairable` owners have none | [verified] |
| V-016-9 | Each class of the docs/013 static list has a token source or is copy-safe (table §2) | [verified] sources; "copy-safe" for the fishing collections [inferred] |
| V-016-10 | A save cycle leaves no global index; it uses five managed statics that its end clears | [verified] |
| V-016-11 | `0xC6F520` writes the group record only when `lot+0x75` is set, and writes every object of the lot's vector | [verified] |
| V-016-12 | `0x939680` retries a new id only against live objects | [verified] |
| V-016-13 | No hook of ours, S3SS or S3PP on the entries of §1 | [verified] tool and grep |
| I-016-1 | A lone `0xC70320` call with our own set pages a lot in without a script error | [inferred], P1 |
| I-016-2 | `0xC6E060` is reachable in the live game | [inferred] |
| I-016-3 | Swapping the lot's object vector bounds for the save call writes a subset safely | [inferred], P1 |
| I-016-4 | The four Sim checks of §5 cover every Sim-side reference into a pageable object | [inferred], P4 census on a live game |
| I-016-5 | World-level mode at load is set through slot `+4` with a stream | [inferred] |

Proposed for the sims3-modernization ledger (docs/51), not entered by this package: V-016-1 to V-016-6 and
V-016-12. V-016-2 closes docs/007 I-007-2's static half and docs/105 §10.4.4 "pending-list drain".

## 10. Method notes

Five headless Ghidra decompile runs (62 functions) and three xref runs, under a minute each. A capstone helper read
`ret` forms, two vtables and the host slots from the exe copy. Managed reading with grep over the local decompile.
Scratch output lived in the session scratch folder and is not kept.
