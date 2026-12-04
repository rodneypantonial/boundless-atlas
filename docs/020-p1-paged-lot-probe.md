# 020. Paged-lot probe: docs/007 P1 built, not run (2026-11-26)

See also docs/071 (layered tile page-out: lots and Sims leave the tile first).

The probe half of docs/007 P1, after the static half (docs/016). Built and self-checked; **no game run yet** (the
game was in use). Every call into `TS3W.exe` below runs for the first time in the first probe job.

Tags: [verified] = read in the disassembly or the decompiled script code (local only); [inferred] = not read or not
run. Addresses are Steam 1.67. Static reads for this doc: headless Ghidra and capstone on the local exe copy.

## 0. What exists

| Piece | Where | Check |
|---|---|---|
| Native half | `native/atlas/pagedlots.cpp`, compiled into `atlas.asi` (`build.cmd`) | builds with `/W4 /WX`; self-check 28 / 28 in a 32-bit host (`rundll32 atlas.asi,AtlasSelfCheck`); on another exe it logs `SKIP not TS3W.exe Steam 1.67` |
| Script half | `mods/atlas/src/PagedLots.cs` -> `mods/atlas/out/atlas.package` (`node tools/build-mod.ts`) | compiles against the game's own assemblies with warnings as errors; not loaded in a game yet |
| Switch | `atlas.ini` `[PagedLots] Probe=0` (default off), `FarM=250` (floor 150) | off: one log line (`paged lots: off`), no internal call registered, the script half stays idle |
| Queue | sims3-modernization branch `feature/atlas-p1-probe-1126`: `tools/harness/queues/atlas-p1-probe-1126.json`, repro `atlas-p1-probe-sv` | dry-run passes against the `extraAsi` branch (§6) |

The probe is a test tool. It is not a feature switch, it never runs by itself, and it works on one lot per command.

## 1. Commands

Two ways in, both end on the sim thread inside a script task (the context EA's own save and load script calls run in):

- **Script call** `Atlas.PagedLots.Command("<text>")`. The harness sends it through the ts3agent command channel
  (`reflect_call`, path `Atlas.PagedLots.Command`); the reply is the result line.
- **File drop**: one line in `atlas-cmd.txt` next to `atlas.asi`. The script half asks the native half once a second;
  the file is deleted before the command runs. No hotkey, no dependency on ts3agent.

| Command | Does |
|---|---|
| `inspect` | docs/016 §8 read-backs (§5) and one line per lot: id, name, native object count, distance, `pageable` or the refusal |
| `out <lot id or auto>` | checks the lot, takes the census, writes the page; `auto` = the pageable lot farthest from the camera |
| `drop` | checks the lot again and the page header against the census, then destroys the lot's objects |
| `in` | loads the last page back |
| `verify` | census against the page header (count, ids, class per id), dangling walk; works after a reload and a restart |
| `run <lot id or auto>` | `out`, `drop`, `in`, `verify`; stops at the first step that does not pass |
| `status` | stage and lot of this session |
| `clean` | deletes every page file of every generation and `p1-last.txt`; refused while a page is out |

`out same` pages the lot of the last page again (second cycle). The harness does not call `Command`: see §9.

Every command ends in one `atlas.log` line: `p1: RESULT PASS ...`, `p1: RESULT FAIL ...` or `p1: RESULT REFUSED ...`.
A fault inside a native call is caught and logged with the step name (`native fault ... step '...'`).

## 2. What each step calls

New static reads for this build [verified unless marked]; they answer docs/016 §8 items 1-7 on paper.

| docs/016 §8 item | Answer |
|---|---|
| 1. Stream context and package | The context is 0x18 bytes: package, open resource, stream, byte order (`+0x10`, EA's save passes 1), ok byte `+0x14`. `0x7D76F0(ctx, pkg, byteOrder)` `ret 8`. A new package file is what EA's own per-lot writer `0xACBF50` makes: `0x4E41F0(0x398, tag, 0,0,0,0)`, ctor `0x4A8F70(mem, path, 0)`, AddRef through the vtable at `pkg+4`, `vt+4()`, open `vt+0x18(2, 6, 0)`, later commit `vt+0x1C()`, close `vt+8()`, Release. Read-only: `0x4E4170(0x398)`, ctor with no path, `vt+0x2C(path)`, `vt+4()`, `vt+0x18(1, 6, 0)`. EA also registers a read package with the resource manager; a read through our own context should not need it [inferred]. No memory-backed package without more reading. |
| 2. `a3` and `0x9375A0` | `a3` is a resource key table (0x84 bytes, ctor `0x7D69B0(T, 0)`, dtor `0x7D6660`). EA saves it after the object pass as resource (`0x05ED1226`, group `0xF0B54D`, lot id) with `0x7D6710` and loads it before the object pass with `0x7D71C0` (both `ret 0x14`). `0x9375A0(set, reader, writer)`: a save passes an EA `PersistWriter` (ctor `0x7D3F70`, init `0x7D4420`, dtor `0x7D3EC0`), a load a `PersistReader` (`0x7D3C30`, `0x7D3C60`). **The writer is mandatory for a per-lot save** (`0xC6F520` uses `set+0x14` without a test). `0x936EB0` does not clear `set+0x19`: zero the set first. |
| 3. Script context in the set | Walk `set+8[0 .. set+4)` and take the context whose vtable is `0x1043F8C`. EA's own lookup needs the script component type id, not read. |
| 4. `lot+0x75` | "The managed object group exists": set by `0xC6E3E0` after `StaticCreateObjectGroup`, cleared by `0xC71A90` after `DestroyObjectGroup` and by the constructor. On load `0xC70320` reads the saved group index and never uses it. |
| 5. Host `+0x128` | `0x7693B0` forwards to `+0x12C` `0xD803B0` with (id, 1, 1, b): native upkeep of the host's id map, it drops the cached handle entry of each saved object. No managed method. Whether that is harmless for a live object is [inferred] from EA's own per-lot save doing it. |
| 6. Id generator | `0x7CFC00`: time since 2006 in 10 ms steps, a same-tick counter and a per-machine salt [verified structure, inferred units]; `0x939680` retries against live ids. A paged-out id is not handed out again in practice [inferred]. |
| 7. Thread and lock | Both lot entries run on the sim thread in EA's callers. `Lot_FinishLoad 0xACF170` holds the lot's critical section `+0xD0` around the load; the save path takes no lock in the functions read. |
| 8. EA 1.69 | Not mapped. The probe stands down on anything but Steam 1.67 (link stamp `0x52DEC247`, image size `0xE5A000`). |

Other reads: world manager `[0x11ECBC4]`, lots at `+0x9C..+0xA0`, world loaded `+0x41`, save being written `+0x45`;
`WM+0xB0` is the world's global object layer, not a lot; lot id at `lot+0x48`, object pointers at `lot+0x14..+0x18`
(object id at `obj+8`), object layer `lot+0x2D0`. `mono_add_internal_call` is `0xE82550`; EA's `MonoString` is
{vtable, length, UTF-16 at +8}. Managed destroy ends in `0x939420` through `0xD70B80`.

**Page-out** (`out`):

1. Script half: refusal checks (§3), census of the native lot vector (id and script class per object).
2. Native `OutBegin`: world loaded and no save being written; the lot is a plain lot with an object layer; new package
   `<page>.temp`; stream context; zeroed I/O set, `0x936EB0`, writer, `0x9375A0(set, 0, writer)`, `0x936DB0(set, 0)`;
   the script context must be per-lot (`+0x42` = 0) and idle; `0x94ED90`. A failure here leaves the lot untouched.
3. Script half: boundary tokens seeded into EA's current writer (§4).
4. Native `OutWrite`: `lot+0x75` cleared for the call (no group record in a page, docs/016 §6.4), lot vtable `+0x28`
   (`0xC6F520`), table save, teardown, commit, close. Then the page is read back and must be a complete package
   with an object list for the lot and a script stream; only then it is renamed to `.page` and the header is written.

**Drop** (`drop`): refusal checks again, header against census, then `Destroy()` on each object's script object (the
script path a deleted object takes). Objects that went with a parent are counted, not destroyed twice. Passes only
when the native lot vector is empty afterwards.

**Page-in** (`in`): header and package checked (§4); package opened read-only; zeroed set with a reader; table load;
the lot's critical section; lot vtable `+0x24` (`0xC70320`), which begins and drains the script state by itself in
per-lot mode; then the scene half of `Lot_LoadObjectLayer`: names `0xC71740`, scene add `0xAC1130(lot, 1, lot+0xC1 == 0)`.
Passes when the load returns true and the lot vector grew by the page's object count, and no token stayed unresolved.

**Verify** (`verify`): census equal to the header (count and hash; with the before-list still in memory, the lines
that differ are logged); a walk over the instance fields of the lot's objects (depth 6, 300,000 nodes) that counts
game objects which are destroyed or have no proxy.

## 3. What is refused

Decided in the script half, before `out` and again before `drop`; any exception counts as unknown scope and refuses.

| Refused | Why |
|---|---|
| the world lot; the active lot and the pending active lot | never pageable |
| active household unknown | unknown scope counts as household |
| home lot of the active household, any lot it owns | household lots |
| any lot a household lives on | the probe pages unoccupied and community lots only |
| houseboat lots; lots with a rabbit hole or an urnstone | pinned (docs/013 §6) |
| lots with an object whose class is not from the three EA gameplay assemblies | unknown scope |
| a Sim on the lot; a lot nearer than `FarM` to a household Sim or the camera | not far |
| any Sim: on the lot, home lot, **routing at all**, exit slot, posture container or queued interaction on the lot | docs/016 §5, stricter where that was cheaper |

Native refusals: no world loaded, a save being written, lot not found as a plain lot in the world list, no object
layer, a page-out already begun. `[Experimental] HouseholdToo` has no effect here.

## 4. Page format (version 1)

Folder: `<Documents>\Electronic Arts\The Sims 3\ts3native\lw\<key>\<world>\` (docs/007 §6.1), with `<key>` built as
sims3-modernization's `PlayedKey` (save file name, `[A-Za-z0-9._-]`, at most 100, `unsaved_<world>` before the
first save). Nothing is written under `Saves\`, and the probe never writes or changes a `.sims3`: the save and
reload in the queue are EA's own.

| File | Content |
|---|---|
| `<lotid16>-<gen8>.page` | An EA package (DBPF 2.0) written by EA's code: object list (`0x4D1A5589`, lot id), script stream (`0x06B981ED`, instance 1) with our token records, resource table (`0x05ED1226`, group `0xF0B54D`, lot id). Immutable; a new generation per page-out. |
| `<lotid16>-<gen8>.page.hdr` | Our 64-byte header, written last (flushed, renamed into place). A page without a valid header does not exist. |
| `lw\p1-last.txt` | Path of the last header, so `in` and `verify` find the page after a reload or a restart. Probe only. |

Header, little endian: magic `ATLP`; u16 version 1; u16 size 64; u64 lot id; u32 generation; u32 world name hash;
u64 game guid; u64 sim ticks at page-out; u32 exe link stamp; u32 package length; u32 package CRC-32; u32 object
count; u32 census hash (FNV-1a over the sorted `id:class` lines); u32 CRC-32 of the 60 bytes before it.

This replaces docs/007 §6.2 ("header, then two blocks in one file"): the blocks are resources of an EA package
(docs/016 §6.1), so the header moved into its own file. A page is refused when the header length, magic, version,
CRC or game build is wrong, when the package length or CRC differs, or when the package index lacks the object list
for that lot or the script stream.

Self-check (28 checks, at start with `Probe=1` and through the `AtlasSelfCheck` export): CRC-32 and FNV vectors,
header seal and six refusals, a synthetic package in both index layouts with present, absent, truncated and wrong
version cases, key sanitising (folders, spaces, leading dot, path escape), command parsing.

**Tokens** (script half, docs/007 §3 and docs/016 §2): our class `Atlas.PageToken` has group affinity with a group
that is never added and names `Atlas.PageMarshaler`, so EA writes it as a type 20 record and calls the marshaler at
read. Seeding maps an outside object to its token's stream index in the writer's visited table (one private field,
by reflection).

| Kind | Covers | Resolved by |
|---|---|---|
| object | every game object not on the lot, **every Sim** (so EA's own Sim marshaler never sees one) | object id |
| description, household | every `SimDescription` and `Household` of the household list | their ids |
| static | live objects held in static fields of the docs/013 classes: nested `Tuning` and `Definition` types, `ReactionBroadcasterParams`, `Slot[]`, `SitDirection[]` | declaring type and field name |
| static by key | `PlantDefinition` | plant name in its static dictionary |

## 5. What the first job logs for docs/016 §8

`inspect` writes: world manager, loaded and save flags, global layer, object service, script host, last id; the first
five bytes of 17 entry points (a `jmp` = somebody's detour); lots in the world list, how many have a script object
group, an object layer, a foreign load or save slot; a fresh I/O set's context count, the script context's index and
its world-level, load-begun and save-begun bytes. `out` and `in` log the same set facts for the real sets, the
return values, the stream context's ok byte, `lot+0x75`, whether EA's script save cycle ended, every resource in the
page with its size, and the token counts per kind.

## 6. Running it

1. `native\atlas\build.cmd` and `node tools/build-mod.ts` here.
2. Copy `native/atlas/out/atlas.asi` to sims3-modernization `game-copy/atlas-p1/atlas.asi`, and
   `mods/atlas/out/atlas.package` to `game-copy/mod-sets/atlas-p1/` with a `set.json` naming it (file, bytes,
   sha256). Put the asi's sha256 into the queue (`extraAsi.sha256`). Done on this machine for the build of
   2026-11-26; `game-copy` is not in git.
3. The queue needs the job key `extraAsi`, which lives on `feature/atlas-p0-load-1126`. After that branch is
   merged: `node tools/harness/queue.ts tools/harness/queues/atlas-p1-probe-1126.json`. The script mod comes in
   through the existing `modSet` key.

Job: Sunset Valley (`Baseline-SV`), `inspect`, `out auto`, `drop`, 20 s, `in`, `verify`, 30 s, save as `AtlasP1-SV`,
reload in the session, `verify`. Pass = each step's `RESULT PASS` line in `atlas.log` (two for `verify`) and no
script error. docs/007 kill criterion 2 is decided on three lots: rerun with `out 0x<id>` for two more lots from the
inspect list before calling it either way.

## 7. Gaps

1. **Nothing was run in the game.** The raw calls follow the disassembly, but a wrong assumption shows as a fault
   in the first job; the step name is logged.
2. **Whole lot only.** Every object in the lot's native vector is written and dropped, doors and other portals
   included (docs/012 §4). Leaving resident classes out (docs/016 §6.5) is not built; routing over the empty lot
   for the 20 s between drop and page-in is part of what the job shows.
3. **Objects in inventories of lot objects.** If they are not in the lot's native vector they get an object token,
   die with their container at drop and come back unresolved: `in` then fails with the count. docs/013 already
   says they must travel with the page; this probe only measures it.
4. **Token for every outside object.** Tens of thousands of small records per page. P2 makes seeding lazy or
   prunes unreferenced tokens.
5. **Static tokens at depth 1 only.** The five `ReactionBroadcasterParams` inside static tuning objects (docs/016
   §2) are copied, not tokenised. Fishing collections are copied by design.
6. **Scene add on a lot that still has objects** may add residents twice (not read). The probe only reaches
   page-in with an empty lot unless `drop` failed.
7. Not mirrored from `Lot_LoadObjectLayer`: the script message scope `0x7D2DB0` / `0x7D2DF0` around the load and
   the per-lot manager call `0xB22B00(lot+0x2B4, 0)`; `0xAB5130` is not needed for current record versions.
8. The internal calls are registered from a helper thread once the script host's domain exists; that
   `mono_add_internal_call` is safe off the sim thread is [inferred] (it only takes the loader lock).
9. `atlas.asi` shares no hook site with ts3native (it installs no hook at all), so load order does not matter.
10. The save `AtlasP1-SV` and the page folder are left behind by the job.
11. After a native fault or `script cycle STILL OPEN` the session must not be saved; the log says so.

## 8. Claims

| ID | Claim | Tag |
|---|---|---|
| V-020-1 | Stream context layout and `0x7D76F0`; package create, open, commit and close sequence of `0xACBF50` | [verified] static |
| V-020-2 | `a3` is the resource key table, saved and loaded as (`0x05ED1226`, `0xF0B54D`, lot id) around the object pass | [verified] static |
| V-020-3 | `0x9375A0(set, reader, writer)`; a per-lot save needs the writer; `0x936EB0` leaves `set+0x19` | [verified] static |
| V-020-4 | `lot+0x75` writers; the saved group index is read and unused by `0xC70320` | [verified] static |
| V-020-5 | `Lot_FinishLoad` holds `lot+0xD0`; the save path takes no lock in the functions read | [verified] static |
| V-020-6 | `ret` forms of every function the probe calls (list in `pagedlots.cpp`) | [verified] capstone |
| I-020-1 | The probe's page-out writes a complete page and leaves the lot as it was | [inferred], first job |
| I-020-2 | The probe's page-in restores count, ids and classes with no dangling reference (docs/016 I-016-1) | [inferred], first job |
| I-020-3 | A read through our own stream context needs no resource manager registration | [inferred], first job |
| I-020-4 | Dropping the host's cached handle entries at page-out is harmless for the live objects | [inferred] |

## 9. After the rule review (2026-11-26, same day)

What changed against the first build; where this section and an earlier one disagree, this one holds.

**Harness entry.** `Atlas.PagedLots.Start("<text>")` queues the command for the probe's own task and returns;
`Atlas.PagedLots.State()` is polled (`busy`, `pass`, `failed`, `command`, `result`, `stage`, `damaged`). A walk over
script objects can outlast one agent call, hence the poll. `Atlas.PagedLots.Command` runs at once and throws when
the result is not PASS.

**Which lot, and which objects.**

- Before the first destroy every id of the native lot vector is checked one by one (`ObjectsRefusal`), in `out` and
  again in `drop` on the exact list about to be destroyed: no script proxy, not a `GameObject`, a Sim, a class
  outside the three EA gameplay assemblies, already destroyed, current lot is another lot, in use, a Sim in the
  parent chain, in a Sim's inventory, rabbit hole or urnstone. One hit refuses the lot, untouched.
- A bounded field walk (depth 6, 60,000 nodes) from the household object, its Sims and its descriptions collects the
  lots of every game object it reaches (owned vehicles and boats, placed objects, career, gig and opportunity
  targets, every participant of a queued interaction). A lot in that set is refused; a walk that hits its cap
  refuses every lot (unknown scope).
- Routing no longer refuses every lot. A routing Sim blocks the lots its routing component and interaction queue
  name (walk, depth 5, 5,000 nodes, the `Lot` object counts) and any lot within `FarM` of it. The route's native
  destination point is not read [gap]: a Sim routing to a far lot that no script field names is not seen until it
  comes within `FarM`.
- `FarM` default 250 m, floor 150 m, measured to the lot centre (a 64 x 64 lot has a 45 m half diagonal).
- `drop` asks the native half for the full page check (header, length, CRC, index) and that the page is this lot's.

**Stages and damage.**

- Stages: 0 none, 1 page written, 2 dropped, 3 paged in, 4 paged in and the world was left since. `in` moves to 3
  only when the native load returned 0; a refusal (page, game or world mismatch, id still live) keeps stage 2 so
  `in` can be retried.
- A **damaged** flag, sticky for the process, is set by: a native fault (`-99`), EA's script save cycle left open
  (`-20` at page-out), a load that ran but did not give the page's objects (`-20`, `-21` at page-in), unresolved
  tokens, and any exception that leaves a native step. Every later command is refused and both harness entry points
  fail, so the repro stops before `save_game`. The probe does **not** hook EA's save: a player who saves by hand in
  a damaged session or at stage 2 is not stopped [gap; a guard on the save path belongs to P3].
- World quit: stage 3 becomes 4 (verify against the header still works after a reload), a page that was out is
  abandoned with a log line, the before-list and any queued command are dropped. `verify` refuses at stage 0.
- `in` compares the header's game guid and world hash with the running game.

**Native.**

- `__try / __finally` in page-out and page-in: `lot+0x75` is put back, the lot's critical section is left, and the
  table, stream context, I/O set, reader or writer and the package are torn down on every path, each destructor
  fenced on its own.
- Fault filter: only hardware faults (access violation, illegal or privileged instruction, divide by zero) raised
  inside the `TS3W.exe` image or inside `atlas.asi` are caught. Everything else continues the search. The exe
  imports `longjmp`, `_setjmp3` and `RaiseException`; which one the script interpreter uses to carry a managed
  exception through native frames is not read [inferred: either passes, a `longjmp` consults no filter and a
  software exception code is not in the list; the `__finally` blocks run in both cases].
- `ret` forms rechecked with capstone for every function the probe calls: `0xC70320` 0x10, `0xC6F520` 0xC,
  `0x7D76F0` 8, `0x9375A0` 8, `0x936DB0` 4, `0x7D69B0` 4, `0x7D6710` / `0x7D71C0` 0x14, `0xC71740` 0xC, `0xAC1130` 8,
  `0x4A8F70` 8, package open `0x4A76E0` 0xC, set path `0x4A8D30` 4; no stack arguments for `0x936EB0`, `0x936CE0`,
  `0x94ED90`, `0x7D3F70`, `0x7D4420`, `0x7D3C30`, `0x7D3C60`, `0x7D6660`, `0x4A8D20`, `0x4A6AE0`, `0x72AE00`, AddRef
  `0x5044C0`, Release `0x4A3AA0`; `0x7D7760` and `0x7D3EC0` end in a tail jump with nothing on the stack;
  `0xE82550` is cdecl [verified].
- `atlas.log` holds no absolute path: page files are named relative to the page root.

**docs/021 (imposter).** The probe notes `lot+0xBA` (imposter dirty) before page-out and puts it back after the
drop and after page-in, with a log line each time, so its own destroys and creates do not arm the rebuild gate
`0xAD9730` while the lot is empty [inferred that this is enough]. `World.RegenImposter` from script is not blocked
[gap]. The imposter resources (instance = lot id) are not written by anything the probe calls; no lot field with
an imposter id is read, so "unchanged" is shown only by the dirty byte lines [gap]. For C-021-3 the log says how many
of the lot's objects have a plant or tree class and that the lot vector is empty after the drop: they are destroyed
with the rest. What that looks like stays with the look job.

**Memory lines.** `p1 mem <step>` at before out, after drop and after in: private committed bytes, region count,
free bytes and largest free run of the process. After the second page-in: `p1 mem reuse: ... %`, within 5% or not
(recorded, not a gate). The main heap's own core count and the free bytes inside its cores are **not** read: no
reader exists for the heap at `[0x11CB864]` that this module could reuse (ts3native's pool reader is for the fixed
pools) [gap; "no new cores" cannot be shown yet, only "committed did not grow"]. The repro also sets `memory: true`.

**Queue.** Two cycles on the same lot (`out auto`, `drop`, `in`, `verify`, `out same`, `drop`, `in`, `verify`),
household autonomy off from before the first page-out to after the last page-in, save, reload, `verify`, `clean`
(also in `cleanup`). `"rewind": false`. The save `AtlasP1-SV` stays: the harness has no command that deletes a save.
A `RESULT REFUSED` is not kill evidence.

## 10. Step timers of docs/023 §6 (2026-11-26)

Built as docs/023 §6 asks, with one correction to it.

- **Native, in page-in** (performance counter, ms): `file` (the last-page check: read, CRC, index, header), `open`
  (package open and stream context), `table` (`0x7D71C0`), `load` (lot vtable `+0x24`), `names` (`0xC71740`),
  `scene` (`0xAC1130`).
- **`begin` / `end`** through a private copy of the script context's vtable: nine slots copied from `0x1043F8C`,
  two `__fastcall` thunks in slots `+8` and `+0xC`, the copy's address written into the one context of our I/O set
  after the table load, EA's vtable put back in the `__finally` before `0x936CE0`. EA's shared vtable is never
  written. The swap is skipped (and logged) when the two slots are not `0x950240` / `0x94FB60`. `create` = `load`
  minus both.
- **Correction to docs/023:** `0x950240` (slot `+8`) takes **two** stack arguments, `ret 8`, not one; `0x94FB60`
  (slot `+0xC`) is `ret 8` as written [verified, capstone, every `ret` form of both]. Both thunks pass two.
- **EA's stopwatch**: the 64-bit sum at `ctx+0x50` and the mode at `ctx+0x58`, read after the load and before the
  set is destroyed; converted with the performance frequency, or logged raw when the mode is 1 (`rdtsc`).
- **Init tick, script half**: 20 base ticks (`Simulator.Sleep(0)`) before the native page-in, one after it, two more
  when the first is not above the base; `GC.CollectionCount(0)` before, after page-in and after the tick. The game's
  class library has no `Stopwatch`, so the script half reads the performance counter through an internal call.

Lines, one pair per page-in:

```
p1 time in: file %.2f open %.2f table %.2f load %.2f (begin %.2f create %.2f end %.2f, ea %.2f) names %.2f scene %.2f ms; %d objects, list %lu B, script %lu B
p1 time init: tick after page-in %.2f ms, base %.2f ms (20 ticks), gc %d / %d / %d
```

**Which lots.** `out small`, `out median` and `out dense` pick among the pageable lots by native object count: the
lot at the 10th percentile, the median, the largest (`p1 pick` line with the count and the range). `out auto` stays
the farthest lot. The queue runs the three picks, two cycles each: six page-ins, so both ordinary and dense numbers
and the warm second cycle. The memory reuse line is now per lot (three lines). The numbers are recorded, not gated.

Not timed: page-out (not asked for), and `begin` / `end` when another module has changed the two slots.

## 11. Seed TargetException with ts3fixes (G-685, 2026-11-27)

First EA 1.69 in-game run of the port (`e4b1df1`): the native half passed (sites 446/446, P1 self-check 32/32, 92 lots),
then `out` logged `tokens seed threw TargetException: Unable to invoke an invalid target.` and wrote the page
without tokens (lot untouched, as designed).

- **Cause [verified, source + metadata]:** `Put` called `ScriptCore.ReferenceHashtable.Add(object, int)` (the writer's
  `mVisited`) with `MethodInfo.Invoke`. ts3fixes swaps that method (RefTable.cs, the fastreftable hooks; the swaps are
  in whether the switch is on or off, the switch only gates the table conversion), and Mono's invoke checks the target
  against the swapped-in hook class. Any game with ts3fixes loaded fails the same way, Steam too. `AddObject` ran first
  (not swapped), so the first token record was written but never mapped.
- **Not an edition difference [verified, metadata of both ScriptCore.dll copies]:** `LoadSaveManager.mObjectGroupWriter`
  is `ScriptCore.PersistWriter` and `PersistWriter.mVisited` is `ScriptCore.ReferenceHashtable` on Steam 1.67 and EA
  1.69; each has one `Add(object, int)` and one `int AddObject(object)`, the same signatures. `ReferenceHashtable` is
  internal, `PersistWriter` and `AddObject` are public.
- **Fix:** `Seed` reads the writer as `ScriptCore.PersistWriter` and calls `AddObject` directly (compiled call, no
  reflection). `Add` is looked up with its exact signature on the field's declared type, checked with
  `DeclaringType.IsInstanceOfType(visited)` (a mismatch fails with a message naming both types), and bound once per seed
  as a delegate. A delegate call runs a swapped body like EA's own callers: ts3fixes' egg-spot-check passed in game
  through exactly that path (sims3-modernization docs/508). `Role.CreateRole` (FarDesc townie site, static, swapped by
  ts3fixes DoorGen.cs) moved from `Invoke` to a delegate too.
- **Check:** `node tools/swap-target-check.ts` (and `--self-check`, 11 rules). Every `GetMethod` / `GetProperty` lookup in
  `mods/atlas/src` on a listed ts3fixes swap target (`docs/data/ts3fixes-swap-targets.txt`, 1043 `Type::Method` rows
  from sims3-modernization `docs/data/swap-stack-audit.csv`, `--refresh <csv>`) needs a `swap-safe:` note and must never
  reach `.Invoke` / `.GetValue` / `.SetValue`, or a `not-swapped:` note naming the real type. Run on the old sources it
  flags both sites above. Today: 4 lookups, all ok (Freeze's alarm-queue lookups are `Sims3.Collections.PriorityQueue`,
  which ts3fixes does not swap [verified, metadata]).
- Shortcut: a regex scan per file; a lookup built across helpers, or a MethodInfo from `GetMethods()`, is not seen.
- Second EA run (port `74df8b4`, pkg 74e6f8d9): the new guard refused, `Add(object, int) on Ts3Fixes.Fixes+RefTableHook`.
  **Cause [verified, ts3fixes Fixes.cs SwapMethod + the in-game line]:** the swap copies the hook method's whole header
  (class word, signature, code; only the name and, for virtual or non-public originals, the flags and slot stay) over EA's
  method in place, so the same MethodInfo's `DeclaringType` reads as the hook class. That class word is also what
  Mono's invoke checks the target against. The hook (`RefTableHook.AddHook`) is an instance method that runs with
  `this` = the real table and mirrors its fields.
- **Choice:** keep the closed delegate (`Delegate.CreateDelegate(VisitedAdd, visited, Add)`), the exact path
  ts3fixes' egg-spot-check passed in game on a swapped instance method (sims3-modernization docs/508: `Fixes.Bind` =
  `CreateDelegate(type, real object, swapped MethodInfo)`, the hook ran, counter +1). Rejected: a public PersistWriter
  path (none maps an object to a given index: its public methods are Begin, AddObject, AddGroup, End, Write*, Dispose
  [verified, metadata]); a public ts3fixes helper (needs an s3 release and a version gate for the same call); the
  original handle (overwritten in place, nothing to resolve).
- **Guard:** `SeedBindCore.AddShape` (pure, `tools/selftest/seedbind`, 10 checks) accepts `Add` declared on the field's
  own type or on `Ts3Fixes.Fixes+RefTableHook` only; anything else refuses with both type names. After the first object,
  `ContainsKey` (not swapped, invoked) must find it in the real table, else the seed throws "token map not filled" and
  the page is written without tokens (lot untouched), never with a silently empty map.
- Not run in game yet: the rerun of the EA job on the rebuilt package is the proof. If the delegate is refused there,
  the fallback is the ts3fixes public helper.

## 12. Page set: inventory contents kept live (option B, 2026-12-04)

Replaces the PR #14 refusal (`PageSetGap`, removed). Rodney chose option B of docs/handoff/p1-inventory-page-set-1204.md
("keep contents loaded"); matches docs/011 §1 (inventories stay resident). Script half only (`PageSetCore.cs` pure, the
game side in `PagedLots.cs`); the asi is unchanged.

**One rule** (`PageSetCore.Classify`, read by Seed, drop, census, the id clash guard and verify):

| Class | Which objects | Page | Drop | Page-in |
|---|---|---|---|---|
| paged | the native lot vector (slotted children in it go with their parent's Destroy) | inline records | destroyed | recreated from the page |
| kept inventory | direct inventory contents of a paged container, not in the vector | token | the container's old `Inventory` is emptied first (`mItems` swapped, interaction map let go), so EA's dispose destroys none | the paged-in container's inventory holds the same live objects (token); `ItemComp.InventoryParent` set to it |
| kept slotted | containment-slot child of a paged object, not in the vector | token | `UnParent` first | `ParentToSlot` to the recorded slot |
| riding | reached only through a kept object (a box in a bookshelf, the book in the box) | token | untouched (its kept container takes it along) | untouched |
| household / unknown | the chain meets a Sim, an owner outside the live objects, an inventory without owner or item component, or a cycle / >64 hops | token | untouched | untouched |
| outside | everything else | token | untouched | untouched |

- Census and the id clash guard stay the vector; census equal is by construction (kept objects are never in the page).
- Out logs `p1 out: page set paged N, kept inventory K in C containers, kept slotted S, riding R, household or unknown H, kept layout L slots`.
- Drop re-reads the page set and every kept container's slots (`<container>:<stack>:<index>:<item>`); a change since
  page-out refuses with the lot untouched (as the census check). After the destroys it logs `p1 drop: kept live K of K`
  and fails (damaged) if any kept object died.
- `in` and `loadA` log `p1 in: kept contents reattached K of K (inventory .. in C containers, slotted S), layout equal (L slots)`
  and fail (damaged) on any miss.
- Verify adds `p1 verify: kept contents in place K of K ..., layout equal (L slots)`: alive, parent pointer and stack
  membership in the paged-in container, slot parent for slotted ones, no kept id among the page's ids.
- Refused (unknown scope, never a known case): a paged container's inventory lists an item the rule does not call paged
  or kept (it would die with its container), or a kept slotted child sits on no containment slot of its parent.

**Claims**

| # | Claim | Tag |
|---|---|---|
| 12.1 | `GameObject.Destroy` destroys each containment-slot child; `InventoryComponent.Dispose` -> `Inventory.Dispose` -> `DestroyItems` destroys each item of `mItems`; an item's `Destroy` with an empty parent inventory is a no-op there (`RemoveByForce(obj, true)` returns on `IsEmpty`) | [verified] script DLL read |
| 12.2 | `Inventory.mItems` (stacks, `InventoryItem.mObject`) and `CommodityInteractionMap` are persisted with the inventory, so the page's container comes back with the same stacks and order and resolves `mObject` through the token | [verified] class attributes read; that the page writer follows them as for a world save is [inferred] |
| 12.3 | Inventory contents are not in the native lot vector | [inferred] (handoff row 2; the SV dense lot's 2 extras were inventory contents) |
| 12.4 | Slotted children of lot objects are in the vector; the kept-slotted path is for the case they are not | [inferred], not seen yet |
| 12.5 | While the lot is dropped, kept items point at the old emptied inventory of a destroyed container; nothing walks it in that window | [inferred] (`Inventory.sInventoryList` is filled only by `PostLoad`) |

Self-test: `node tools/selftest/pageset/run.ts` (39 checks: rule coverage, a model round trip with EA's destroy
semantics for inventory, nested inventory and slotted child, household inventory and Sim-held object untouched, and two
negative runs that catch the old rule and a missing detach). In game: s3 queue `atlas-stream-reader-diag-rerun3-1204`.

## 13. Route-aware page-out (2026-12-04, `[PagedLots] RouteAware`, default 0)

Replaces the refusal `a Sim is routing within FarM m` (hit twice on Sunset Valley on 12-04: stream reader own2 02:03,
p1destroy smoke 03:19). Rodney 2026-12-04: Sims passing through a paged-out lot go around it; the no-stopgap rule
covers P1 paging (refusals stay only as safety nets for unknown or damaged state). Household rule for this feature
(Rodney, same day): a household Sim going through a lot that is not its destination goes around it like an NPC; a
household Sim heading to the lot keeps it from paging out (or pages it in first, top priority); never teleported, moved,
faked or skipped; a household Sim with no route left is a fail.

Script `mods/atlas/src/RouteAware.cs`, pure part `RouteAwareCore.cs`, native switch in `pagedlots.cpp` (internal call
`Atlas.Native::RouteAware`, P1 group). Needs `[PagedLots] Probe=1` and `[Rings] CrossGate=1` (its route records come
from the crossing gate's DoRoute hooks). Off: P1 behaves exactly as before.

| Case | What happens |
|---|---|
| (c) route neither ends on nor crosses the lot | no effect; distance is no longer a reason |
| (a) target: route ends on the lot, or its `DestObj` is on it; or a routing Sim's state names the lot (`RouteLots`) | page-out (`out`, `drop`) waits, retried every 100 ms until the route ends, at most 120 s (then refused: safety net); counted (`deferrals`, ms, max) |
| (a) on a lot already out: the plan fails on our mark | `Begin` ignores the mark for that route (`AddObjectToIgnoreForRoute`) and replans; the crossing gate holds the Sim at the edge; `Tick` pages P1's lot in at once (`loadA`, "route-aware priority page-in"); born lots jump born's queue (`Fog.QueueJump`) |
| (b) through, a way around exists | the lot gets EA's impassable discourage footprint; running routes through it replan via EA's mid-route push (`RequestMidRoutePush`, then `DoRoute`'s `r.Replan()`); household replans counted apart |
| (b) through, no way around (the plan with the mark live fails or still crosses) | before page-out: defer; on a lot already out: the mark is dropped until the lot pages in, the gate holds the Sim and the lot pages in |
| routing Sim with no route record | unknown state: defer (safety net) |

Marked set: P1's page while written or dropped, plus born lots still empty, at most 64 (`kMaxMarks`; shortcut: born's
first 64, not the nearest). Marks are keyed by the lot's own object id (no new object), dropped when the lot pages in or
stops pending, on world quit and when the switch or gate goes off. Records are dropped by `End` (finally) and for
destroyed Sims each tick.

Claims:

| # | Claim | Status |
|---|---|---|
| 13.1 | `Route.AddDiscourageFootprint(handle, ring, bHighImpassable: true, ...)` is EA's own route block (DynamicRegionBase, social groups, LotManager placement) | [verified] decompiled C# |
| 13.2 | A live impassable region blocks routes to a goal inside it (`FailedBecauseNoPathToDestination`, blocker Object) | [verified] s3 docs/200 run 1 probes |
| 13.3 | Routes that only cross the region plan around it when a way exists | [inferred] (social-group regions); the queue proves it |
| 13.4 | ~~Discourage footprints are keyed by script handle apart from object footprints, so the lot's own id is a free key~~ **Wrong (first live run, s3 queue atlas-p1-routeaware-1204, 2026-12-04):** every mark of the lot's own id came back refused (`mark of lot 0x... REFUSED by the route manager`, ~30 lines, `marked 0`). The add internal call looks the id up as an object and returns 0 when it has no footprint component (s3 docs/84 §2.1) [verified static: early outs; inferred: which one a Lot id hits]. Fix: the mark is owned by a hidden `DynamicSlot` (EA's DynamicRegionBase pattern [verified decompiled C#]) placed 1.5 m off a lot corner on no lot (never in the lot's object vector, so P1's census, page file and drop stay exact), `bAllowPlacementInWorld` true; destroyed on unmark, quit and before every save (SaveBracket `routeaware`, order 12). Whether a world-placed owner's footprint blocks routes over the lot is [inferred]: the commit's plan-around check proves it per route, and a through route whose mark is not live defers the page-out | rerun queue atlas-p1-routeaware-rerun1-1204 |
| 13.5 | `AddObjectToIgnoreForRoute(handle)` makes that route ignore the discourage footprint of the same handle | [inferred]; if not, the mark is dropped for the lot (the fallback row above), so no route is left failed |
| 13.6 | `RoutePlanResult.mBlockerObjectId` names our handle when our mark fails a plan | [inferred]; the blocker location inside a marked lot is the second test |
| 13.7 | `RequestMidRoutePush` is EA's cross-task request: the pushed Sim steps aside on its own task, stands briefly, then `DoRoute` replans `r` | [verified] decompiled C# (`SimRoutingComponent.RequestMidRoutePush`, `MidRouteBePushed`, `DoRoute` loop) |
| 13.8 | Discourage footprints are runtime route-manager state, not written to the save | [inferred]; the marks are dropped at world quit anyway |
| 13.9 | `SimRoutingComponent.DoRoute` is entered with a failed plan (it runs EA's failure behaviour), so the hook sees plans our mark failed | [verified] decompiled C# |

Self-test: `node tools/selftest/routeaware/run.ts` (40 checks: classification incl. a Sim leaving the lot it stands on,
the decision for NPC and household routes, mark plan / restore / needed / bounded / quit, deferral retry, give-up and
tick wrap). In game: s3 queue `atlas-p1-routeaware-1204` (not run).
