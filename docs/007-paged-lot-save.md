# 007. Paged-lot save path: far lots in page files outside the save (2026-11-26)

See also docs/071 (layered tile page-out: lots and Sims leave the tile first).

Design, nothing built or run. Rodney 2026-11-26: "we are fine with a different save path". For 4096 m and 8192 m
worlds, far lots and their objects may live in page files of ours, so that objects which are not in memory also
lower the **peak** at save time, the moment the game is closest to Error 12.

Decided by Rodney 2026-11-26 after the first version of this doc: (1) he accepts that far lots load unfurnished
when the save is opened without the mod or copied without its pages; (2) the page files go **outside** the `Saves`
folder, under the sidecar root of docs/343, so EA's save handling and cloud sync of the save folder never touch
them. Copying a save then needs our tool (§8.1).

Inputs (sims3-modernization): docs/320 §7.5-7.8 (`<Save>.lw/` sketch), docs/344 (lazy instantiation, verdict "L3
no-go inside a `.sims3`"), docs/343 (sidecar rules), docs/15 (EA save sequence), docs/25 and docs/26 (world write,
script stream), docs/51 §613. New static reading for this doc: Ghidra headless decompile of our Steam 1.67 `TS3W.exe`
copy (read-only project) and the decompiled script assemblies (local only). EA 1.69 not checked. No decompiled code
is quoted; addresses and short descriptions only.

Tags: **[verified]** = read in the decompile or the decompiled scripts of our copy; **[inferred]**;
**[measured]** = number from a sims3-modernization doc.

> **Status changed 2026-11-26 (docs/011, stream only what is heavy):** at 4096 m all objects stay resident; this
> design is the **reserve target R1**, built only if a filled 4096 m run measures under 800 MB largest free block
> with the imposter cap and far Sims on. P0 (offline census) stays as a measurement. P1-P6 and P5b are parked; P7
> (shell and imposter paging) and B5 (offline page writer) are dropped. If R1 is built it pages only far furniture
> and leaf decor on an allow-list: a class with an inbound holder or a shared owned record stays resident instead
> of getting a token, so only the `object` and `null` token kinds of §3 remain (`description` and `household`
> are dropped, pending P0). The verdict table below is the state before this change.
>
> **Revived 2026-11-26 for 8192 m (docs/012):** Rodney keeps a filled 8192 m world as a goal, and it does not fit
> without far lots out of memory. For that goal the **whole-lot design of §3-§8 holds again**, with all four
> token kinds; P1-P6 and P5b are packages of docs/012 phase 2. New there: pinned lots (lots holding a rabbit
> hole, urnstone or other docs/011 row 8 class stay resident), a resident budget set from the largest free
> block, and an in-game bake that makes the world born paged and replaces the blocked offline writer B5. P7
> stays dropped. The allow-list reduction above applies only to the filled 4096 m reserve R1.
>
> **After LZ-0 (docs/012 §3.3):** the imposter cap does not exist, so filled 4096 m likely needs this whole-lot
> design too; the allow-list R1 returns none of the load-burst heap cores and is no longer the 4096 m reserve.

## 0. Verdict

**Feasible in stages, not proven. Worth building for 4096 m; not for 2048 m; 8192 m stays blocked by other work.**

| World | Verdict | Why |
|---|---|---|
| 2048 m | no-go | 13-29 MB of objects could be paged [inferred]; less than the run-to-run spread of the largest free block |
| 4096 m | go, behind proofs P0-P2 | 66-150 MB of objects stay out of memory, and the save-time script walk shrinks by the same share [inferred] |
| 8192 m | blocked, not by this design | the first load of an unpaged 8192 m save cannot fit, so the world must be created already paged (offline page writer, §11 B5), and docs/320 format caps past 4096 m come first |

The global script-state index problem (docs/344 §4 item 3) is solved with **one index space per page**: a page is
written by EA's own serializer run a second time over one lot, and read back by EA's own lot load path with that
page as its script stream. The `.sims3` stays pure EA format and holds no data of ours; it simply does not contain
the paged objects. Vanilla loads it and sees those lots without their paged objects (§5).

Three unknowns decide it, each with a cheap proof before any build: the cut between a lot's records and the rest of
the world (P0, offline, no game run), running EA's lot object load a second time during play (P1), and references
from the live world into a paged lot (P0 and P2).

## 1. What was read new for this doc

| # | Finding | Evidence | Tag |
|---|---|---|---|
| 1 | The native script-state manager loads in three steps. Begin `0x94FF00` reads the `OBJS` resource (type `0x06B981ED`) and calls the host slot `+0xE8` (managed `BeginLoadObjects`). Per object `0x950280` appends a 16-byte entry (id, index, task-stack index) to a vector at manager `+0x18`. Drain `0x94EF80` walks that vector, calls host `+0xEC` (bind id to index) and `+0xF0` (task stack), then `+0xF8` (managed `EndLoadObjects`) and releases the reader. | decompile of the three functions; callers of `0x94EF80`: `0x94F390`, `0x94FBB4` | [verified]. Closes docs/344 §7 open question 2 (who drains the pending list) |
| 2 | The byte `0x11E90F4` has one writer, the setter `0x94EE70`, called only from `0xEC9A40`. It is read in begin, per-object load and drain; when set, script state is not loaded at all. | xrefs | [verified] refs; "a start-up or developer switch, not an export mode" [inferred] |
| 3 | The managed side keeps the current writer and reader in static fields. `SaveObject(id)` returns the index the **current** writer gives the object; `BindLoadedObject(proxy, index)` reads the **current** reader. Nothing in either refers to "the save". | ScriptCore `LoadSaveManager.cs` | [verified] |
| 4 | EA itself runs a second begin / end save cycle outside a save: `LoadSaveManager.TestTaskSave` creates a native writer, begins, adds one task state, ends into a fresh stream host and destroys the writer. | same file | [verified] |
| 5 | The writer has a built-in cut for partial saves. A class with group affinity whose group was not added to the writer is written either as a null reference or, when the class names a marshaler, as a small token (record type 20) that the marshaler resolves to a **live** object at read. Only `Sim` uses a marshaler (shared object id); `Household`, `Bin` and four autonomy cache types use the null form; every lot has a `ScriptObjectGroup` keyed by lot id. | `PersistWriter.cs` (index assignment), `PersistReader.cs` (record type 20), `PersistedClass.cs` (attribute read), `SharedObjectMarshaler.cs`, grep of implementers | [verified] |
| 6 | Plain game objects have no group affinity. A second writer rooted at one lot's objects follows every other reference in full (the `Lot` object, objects on other lots, `SimDescription`s). | grep: 8 implementers, none a furniture class | [verified] |
| 7 | The writer looks an object up in its visited table before anything else and hands back the stored index. | `PersistWriter.cs` | [verified] |
| 8 | The lot's object list has an EA save / load pair on the lot vtable: `+0x28` = `0xC6F520` (writes resource `0x4D1A5589`, calls managed `SaveObjectGroup` when `lot+0x75` is set, then one record per object through `0x939220`) and `+0x24` = `0xC70320` (reads it, creates each object with its saved id through `0x939B60`). | decompile; docs/25 row e, docs/50 row C | [verified] |
| 9 | The id-vector export `0x939870` and its import `0x93A610` (callers: the inventory store and import script calls, and `0xAB5FC0`, not read) use the keyed export format, not the save record format, and run no begin / end script cycle. The managed side carries state for that path through `IExportableContent` per class. | decompile, xrefs | [verified] calls; "state through that path is per-class and partial" [inferred] |
| 10 | The script-state sections of a world save are written by `0x937100` (called twice from `0xC62860`, which `World_Save 0xC6D460` calls): a list of section objects, each saved through its vtable `+0x20`. | decompile, xrefs | [verified] |
| 11 | `LoadSaveManager.GetCurrentGameGuid()` exists as a managed call. | `LoadSaveManager.cs` | [verified] that it exists; that it is stable per save and differs between saves [inferred] |

## 2. The index problem and the three ways out

Each object record in a lot's object list holds an index into the one script stream of the save, and records in that
stream refer to each other by index (docs/344 §2.4, docs/26 §1.3). A lot cannot be cut out of a `.sims3` or pasted
in.

| Option | How | Peak at save | `.sims3` | Verdict |
|---|---|---|---|---|
| A. Materialise before every save | page everything in, let EA save, page out again (docs/320 §7.6 "simplest safe first version", docs/344 Z3) | **worse than today**: a create burst at the worst moment | complete | rejected for this goal; stays as the "unpack" action (§5) |
| B. Splice with re-indexing | keep paged records as bytes, renumber every index and append them to EA's stream and lot resources during the save | low | complete | rejected for now: a record transcoder plus hooks inside EA's save, and a complete `.sims3` of an 8192 m world cannot be loaded by anyone anyway. Its offline form is the page writer of §11 B5 |
| **C. Index space per page** | each page has its own script stream with indices from 0; written by a second EA writer over one lot, read by EA's lot load with that stream current | low | lacks the paged objects | **chosen** |

Why C needs almost no new format work: findings 3, 4 and 8. `0xC6F520` asks the current writer for each object's
index. If the current writer is ours and holds only this lot, the indices in the lot's `0x4D1A5589` bytes are local
to the page. At page-in, `0xC70320` creates the objects with their saved ids and queues (id, local index); the drain
binds them against the page's stream. This is EA's world load for one lot with a small stream.

## 3. The cut: what belongs to a page

Finding 6 is the hard part. (corrected 2026-11-26: `Lot` is already written as a bare lot id by EA's formatter, so no full `Lot` walk; docs/013 §3, V-013-3) Without a cut, the second writer walks from a chair to its `Lot`, from there to
everything.

**Boundary tokens.** Before the lot's objects are added, the writer's visited table is seeded: each object that
must stay outside the page is mapped to the index of a small token object of our own class. The token class has
group affinity with a group that is never added, and names our marshaler, so EA's writer emits it as a type 20
record (finding 5) holding a kind and a 64-bit id. At page-in EA's reader calls our marshaler, which returns the
**live** object; every field that pointed out of the lot points at the same live object again. Only EA's public
extension point is used on the read side. The write side needs access to one private field of the writer (finding
7); ts3fixes already reads private fields for its cached reflection [inferred that it works here; P2 proves it].

| Token kind | Covers | Resolved by |
|---|---|---|
| object | any script object with a proxy whose id is not in the page set: the `Lot`, objects on other lots, objects of the same lot that stay resident, Sims | object id |
| description | `SimDescription` | Sim description id |
| household | `Household` (EA writes null here; we keep the link) | household id |
| null | anything on a per-class "drop" list from P0 | - |

Everything else reached from the lot's objects is copied into the page and owned by it.

**The risk is a shared owned record:** a managed object without an id that is reached from the page and also from
the rest of the world (a list shared by two objects, a tuning or opportunity object). It would be duplicated at
page-in. This is measurable offline, on saves we already have, with no game run:

- **P0 census** (extends `tools/harness/save-sources.ts`, which already reads the stream layout): for each lot, take
  its object records as roots, apply the cut rules, and report per class the records that are reachable from the page
  and from outside it; the same walk run from outside gives the inbound side (§4). Output: token kinds needed, drop
  list, per-lot page size, share of lots with a clean cut.

**Never paged (resident classes),** as in docs/344 §6.3: doors, stairs, elevators, subways and other routing portals
(the routing data refers to them and a house must stay enterable), rabbit holes, urnstones and mausoleums, vehicles,
`WorldBuilderDataObject`, map-tag and marker objects, lot and household script objects, objects with a saved task
stack, any class from a mod assembly, any object of unknown scope, any class P0 shows with a shared owned record.

## 4. Page-out and page-in

**Which lots.** Never: the active household's home lot and any lot it owns; a lot with a household Sim, the
selected Sim or a Sim of unknown scope on it, routing to it or holding an interaction, alarm or reservation on one
of its objects; a lot inside the active radius of the camera or of any of those Sims (docs/320 §7.2); the world
lot; a lot with any instantiated Sim on it; a lot with a route job in flight (quiesce rules, docs/320 §7.5). The
`HouseholdToo` switch never applies here: this is a skip and a save change.

**Page-out, on the sim thread, one lot per tick at most, never during a save, travel, Edit Town or build mode:**

1. Begin a save cycle with a new native writer (finding 4), seed the tokens (§3).
2. Write the lot's object list with `0xC6F520` into a memory stream. Resident classes are left out of the id set.
3. End the cycle into a second memory stream. The page is these two byte blocks.
4. Write the page file and flush it (§6). Only then:
5. Destroy the paged objects through EA's own destroy path, the path a player's bulldoze takes.
6. Record the lot in the in-memory manifest with a per-class count table.

A failure in steps 1-4 leaves the lot as it was. The lot shell (terrain, walls, floors, roof, lot imposter) and
the `Lot` object stay resident; the far view of an inactive lot is its imposter, which EA shows without the objects
in the scene (docs/344 §2.4), so nothing changes on screen [inferred]. The imposter of a paged lot must not be
rebuilt at save, or it would be rebuilt from the empty shell [inferred; open 4].

**Page-in:**

1. Read and check the page (§6).
2. Begin a load with the page's script stream current (finding 1, host `+0xE8`).
3. `0xC70320` on the page's object list: objects are created with their saved ids (docs/344 §2.2).
4. Drain `0x94EF80`: bind, post-load, end.
5. Remove the lot from the in-memory manifest. The page file stays until no manifest refers to it.

Triggers: a household Sim, the selected Sim or the camera coming within the page-in radius; a route, alarm or
career destination of theirs on the lot (before the route is planned); the lot becoming active
(`Lot_SetActive 0xAC20E0`); a lot-scoped query naming the lot from a household context; build / buy and Edit Town
on that lot; a move-in. A lot paged in twice within a short time by the same site is pinned resident and logged.

**What still differs from vanilla for a paged lot** (NPC lots only; accepted or handled):

| Reader | Effect | Handling |
|---|---|---|
| World-wide queries by type (297 EA sites, docs/344 §3.2) | paged objects are not returned | resident classes cover the types that matter (rabbit holes, urnstones, markers); counts are answered from the manifest count table |
| Lot-scoped queries from NPC code (story progression, services) | the lot looks unfurnished | census first (docs/320 b5); page-in on demand only for household contexts |
| References from the live world into the lot | the holder sees a destroyed object and drops it; the link does not come back at page-in unless it was held by id | P0 inbound census; a lot with an inbound holder outside the drop list is not paged |
| Timers and listeners owned by paged objects | must not fire | removed by destroy; restored by post-load at page-in; classes with their own far model (docs/331) stay resident |

## 5. What the `.sims3` contains and what vanilla sees

At a save EA writes every lot from live memory (docs/26 §1.2). A paged lot has only its resident objects, so EA
writes: the lot header, routing footprints, walls, floors, terrain paint, the imposter, an object list with the
resident objects (doors, stairs and the rest of §3), and the lot's group record. Households, Sim descriptions,
relationships, careers and the whole rest of the script state are complete. Nothing of ours is inside.

**Without our mod the save loads.** The player sees: every lot in place with its building; far NPC lots without
furniture, decoration and plants; their households living there. Sims can enter because portals stayed. The paged
objects are not lost, they are in the page folder, but vanilla cannot read them. If the player saves in vanilla, the
stamp of that new save no longer matches (§6) and the pages become orphans for it; the older save and its pages stay
usable.

With a seed-only population (s3 docs/361) the households of far lots are in the save only once they are promoted,
so "their households living there" above holds for promoted and EA households; the no-mod contract for Sims and
relationships is s3 docs/361 §2.4.

**Leaving the mod cleanly: "unpack".** A command pages every lot in and saves (option A once). It needs the
memory to hold the whole world, so it works at 2048 m and 4096 m and may not at 8192 m [inferred]; there the offline
writer (§11 B5) in its splice form would be the way.

## 6. Page folder, file format, crash safety

### 6.1 Where

Same root and same key as the far sidecar (sims3-modernization docs/343 §2):

```
<Documents>\Electronic Arts\The Sims 3\Saves\<name>.sims3\       EA's save folder, untouched
<Documents>\Electronic Arts\The Sims 3\ts3native\lw\<key>\       ours, one folder per save
    manifest.json                    committed state, matches the save
    manifest.next.json               write-ahead, only around a save
    manifest.backup.json             matches <name>.sims3.backup
    <world>\<lotid16>-<gen8>.page    immutable page files
```

- `<key>` is `SaveCleanupCore.PlayedKey` unchanged (save file name, folders cut, `[A-Za-z0-9._-]` only, at most
  100, `unsaved_<world>` before the first save), with the native check `PlKeyOk`. The folder is found through
  `UserSims3Dir`, as the sidecar is. `<world>` is the world file name sanitised the same way.
- Nothing of ours is in `Saves\`: EA deletes `Saves\<name>.sims3` and copies the working copy over it on every
  save (docs/15 step 9), the save list and the launcher read `Saves\`, and cloud sync tools that watch the save
  folder would upload hundreds of MB of pages. None of them sees `ts3native\lw\`.
- Nothing in this design reads `Saves\` either (docs/343 §11: on a localised install `ts3native\` may not sit in
  the folder that holds `Saves\`). The link between a save and its pages is the key plus the stamp (§6.3), never
  a path.
- If Documents itself is moved into OneDrive, `ts3native\` moves with it and a sync tool can hold a `.tmp`: that
  is the write-failure row of §6.4, as in docs/343.

The price of this place: the pages do not travel with the save folder. A save copied, renamed or moved outside
the game keeps its pages only through §6.5 (same machine) or the tool of §8.1 (another machine).

### 6.2 Page file

One file per lot and generation, never rewritten. (corrected 2026-11-26: the container is an EA package plus a separate 64-byte `.hdr` file; docs/020 §4) Container: a fixed 64-byte header of ours, then two blocks.

| Part | Content |
|---|---|
| Header | magic, format version, lot id, generation, world name hash, game guid (finding 11), sim clock at page-out, game and script version read-backs, block lengths, CRC-32 of each block |
| Block 1 | the lot's object list exactly as EA writes resource `0x4D1A5589` |
| Block 2 | the page's script stream exactly as EA writes `OBJS` (version 1280, class table, records, resource-key table) plus our token records |

Both blocks are EA formats, so the harness reader and the EA loader both read them; ours is only the header and the
token class. A page is refused when the header, a CRC, the lot id or the version read-back is wrong.

### 6.3 Manifest

JSON, one object per world: stamp, and
per paged lot: lot id, generation, page length and CRC, per-class object counts, count of resident objects left on
the lot. Household data is never stored (docs/343 §8).

**Stamp.** Nothing of ours can be put in the `.sims3` to bind the two, so the binding is EA state, as in docs/343
§5.2: `ticks` (the world's sim clock at the save) and `sims` (the number of `SimDescription`s in the world). This
format adds the game guid (finding 11) as a third value, because here a wrong match is not harmless: a manifest is
used only when all three are equal to the loaded world's. If the guid turns out not to be stable per save (open
9), the stamp falls back to the docs/343 pair plus the per-lot check of §7.

### 6.4 Order and crash cases

Pages are written during play, the manifest only with a save:

1. Page-out writes `<lot>-<gen>.page.tmp`, flushes, renames. No manifest change on disk.
2. Before EA's save: write `manifest.next.json` (the state the save is about to have, with its stamp; the game is
   paused, so the clock is known) and flush.
3. EA's save runs. Nothing of ours runs inside it.
4. After success: copy `manifest.json` to `manifest.backup.json`, rename `manifest.next.json` over
   `manifest.json`. After failure: delete `manifest.next.json`.
5. Page files that no manifest of the three refers to are deleted, oldest first, after step 4.

| Crash or event | State on disk | Next load |
|---|---|---|
| During play after a page-out | old `.sims3` (lot full), old manifest, an extra page file | stamp matches the manifest; the extra file is an orphan and is deleted |
| Between step 2 and EA's step 9 | old `.sims3`, both manifests | stamp matches `manifest.json`; `next` is deleted |
| After EA's step 9, before step 4 | new `.sims3`, both manifests | stamp matches `manifest.next.json`; it is promoted |
| Player restores `<name>.sims3.backup` | older `.sims3` | stamp matches `manifest.backup.json`; its pages were kept |
| Save renamed or copied outside the game, same machine | no folder under the new key | §6.5 finds the pages by stamp and adopts them |
| Save moved to another machine without the tool, or the page folder deleted | no manifest anywhere | far lots load as the `.sims3` has them (unfurnished); one dialog and a log line, never silent; nothing is created or deleted |
| Save deleted and a new game saved under the same name | folder of the old save under this key | no stamp match; the first save writes a new manifest, the old one becomes `manifest.backup.json` for one generation, then its pages are orphans |
| Page or manifest write fails (disk full, a sync or antivirus tool holding the `.tmp`) | no new page, or no `manifest.next.json` | page-out: the lot stays resident. Write-ahead: every lot paged since the last committed manifest is paged in before EA's save runs, so the save matches the old manifest's lots or holds them in full |
| Stamp matches nothing (a vanilla save in between) | manifests of other saves | same as the page folder deleted |
| One page fails its check | manifest entry without a usable page | that lot stays as saved; logged and counted; other lots unaffected |

The rule "a missing sidecar is harmless" of docs/343 cannot hold here: the pages are the only copy of those objects.
That is the price of the different save path, and why the dialog is not optional.

### 6.5 Finding pages after a rename or copy (same machine)

When the folder for the loaded save's key is missing, or none of its three manifests matches the stamp, the other
folders under `ts3native\lw\` are searched for a manifest with an equal stamp (guid, ticks, sims). Exactly one
match: a folder is made under the new key, the referenced pages are hard-linked into it (copied when linking
fails) and that manifest becomes its `manifest.json`; the source folder is left as it is. No match, or more than
one match with different content: treated as missing, with the dialog. This runs behind the loading screen, reads
manifests only (a few KB each), and is logged with both keys. It makes a rename or a copy inside `Saves\` on the
same machine work without the tool.

### 6.6 Orphans

A page folder is the only copy of its objects, so nothing here is deleted on a timer the way docs/343 deletes old
sidecars. Inside a folder, pages no manifest refers to go at the next save (§6.4 step 5). Whole folders are removed
only by the tool (`prune`, §8.1), which lists size and last use first. The game logs the total size of
`ts3native\lw\` once per start and counts it (`lwBytesOnDisk`).

## 7. Load path

EA loads the `.sims3` as it is: paged lots come up with their resident objects only, so their objects are never
instantiated in this session unless needed. This is stage L3 of docs/340, reached without touching EA's load. After
the load and before the first sim tick: pick the manifest by stamp (§6.4), check per lot that the lot exists and
its resident object count is the manifest's, then mark lots paged. A lot whose check fails is treated as resident
and its page is kept but not used (logged).

The first load of a save that was never paged instantiates everything, as today. Lots are then paged out over the
first minutes of play, and the Boehm heap has already grown (it never shrinks, docs/344 §5). The full gain starts
with the second session. A world too large for that first load has to be born paged (§11 B5).

## 8. Save As, travel, world change, Edit Town

| Event | Action |
|---|---|
| Save As, first save of a new game | the key is read again after the save (`PlayedSyncKey` call sites, docs/343 §1); a folder under the new key gets hard links (`CreateHardLinkW`) to the referenced pages, copies when linking fails; then the manifest steps of §6.4 under the new key. The old save keeps its folder |
| Rename or copy of the save outside the game | nothing at that time; §6.5 at the next load on this machine; the tool of §8.1 for another machine |
| Delete of the save outside the game | the page folder stays until the tool prunes it (§6.6) |
| Travel out | the home world's manifest is captured in memory, pages stay; the travel save does not update `Saves\` (docs/15 step 7), so no manifest is written |
| In the destination world | paging off in the first version (vacation worlds are small) |
| Return | the home world is loaded from the working copy; the captured manifest is matched by stamp as at a normal load |
| World change through the main menu, quit | in-memory state dropped; uncommitted pages are orphans |
| Edit Town, moving a household, bulldoze, lot placement | page in the lots touched before the action; entering Edit Town pages everything in while the free-block gate allows, else paged lots are shown locked |
| Household moves to a paged lot, or buys it | page in, and the lot joins the never list |
| Export of a lot or household to the library | page in first |
| Mod save paths that skip `OptionsModel.SaveGame` | the write-ahead hook must sit at `LoadSaveManager.SaveGame` or lower (same question as docs/343 SD-4); until answered, such a save is followed by a forced page-in of everything |

### 8.1 Save tool: copy, rename, export, import

Because the pages are outside `Saves\`, moving a paged save between machines, sharing it, or backing it up by
hand needs a tool. `tools/atlas-save.ts` (`node`, Windows / Ubuntu / macOS, no dependencies), run with the game
closed:

| Command | Does |
|---|---|
| `list` | every save with a page folder: key, worlds, paged lots, bytes, stamp, whether a `Saves\` folder of that name exists |
| `verify <save>` | header, CRC and manifest check of every page; stamp of each manifest; exit code for scripts |
| `copy <save> <new>` / `rename <save> <new>` | copies or renames the EA save folder (and its `.backup` when present) and the page folder under the new key in one step |
| `export <save> <out>` | one bundle: the EA save folder, the manifests and the pages they refer to, plus a small index with sizes and CRCs |
| `import <bundle>` | checks the bundle, writes the save folder and the page folder; refuses to overwrite either without `--force` |
| `prune` | lists page folders with no matching save and deletes the ones named; never without a name |

The tool finds both folders from the user folder (same shell-folder lookup as `UserSims3Dir`, with `--user-dir` to
override). It never edits a `.sims3` or a page; it copies whole files and checks CRCs after the copy. It reads
`Saves\` because the user asked it to act on a save; the game side still never does. A bundle is the supported
way to hand a paged save to someone else; a bundle opened by a player without the mod still loads, unfurnished
(§5). `unpack` (§5) stays an in-game action, because only the game can page lots in.

## 9. Memory and time

All [inferred] from docs/344 §5 (2-4.5 KB per object, of which 0.9-1.6 KB native) and the measured object counts of
EA worlds (about 11k per 2048 m world, docs/333). Lots per world taken as about 150 (WS-0a has 152).

| | 2048 m | 4096 m | 8192 m |
|---|---|---|---|
| Lots | ~150 | ~600 | ~2,400 |
| Objects | ~11k | ~44k | ~176k |
| Object memory, all resident | 22-50 MB | 88-200 MB | 350-800 MB |
| Area inside a 600 m active radius | 27% | 7% | 2% |
| Share that can be paged (far, and not a resident class: 80% of far objects) | ~58% | ~75% | ~78% |
| **Memory kept out** | **13-29 MB** | **66-150 MB** | **275-630 MB** |
| of it native (returns address space at once) | 6-10 MB | 30-53 MB | 124-220 MB |
| of it managed (heap steps not taken, from the second session) | 7-19 MB | 36-97 MB | 150-410 MB |
| Script stream at save, all resident (5.5-8.5 MB today [measured, docs/123]) | 5.5-8.5 MB | 22-34 MB | 88-136 MB |
| Writer tables at save (about 40 bytes per record, 170k-300k records today) | 7-12 MB | 27-48 MB | 110-190 MB |
| Save-time transient with paging (object share of the records unknown; taken as half) | -30% | -37% | -39% |
| Save time, script part (6.3 s of 12 s today [measured, docs/15]) | no change that matters | ~25 s -> ~16 s | ~100 s -> ~60 s |
| Page folder on disk, under `ts3native\lw\` (0.1-0.2 MB per lot) | 9-17 MB | 45-90 MB | 190-370 MB |

Not counted: the 86.8 MB pagefile-backed view at save (docs/215 #9), whose scaling with world size is unknown
(open 6); Sims (the far-Sim work in sims3-modernization); lot shells, imposters and terrain, which this design
leaves resident. At 8192 m the lot shells and imposters alone (80-112 MB today for one world, docs/320 §4.1) would
need paging too; that is a later extension of the same page file, not designed here.

Page-in cost: one lot is on the order of 70 objects (corrected 2026-11-26: inventory contents, 532-1,130 objects per world, live outside lot lists and the page must carry them; docs/013 §0); EA's load creates about 11k objects in a few seconds, so a lot
is tens of milliseconds plus disk [inferred]; P1 measures it. Prefetch by route destination keeps it off the frame
the household notices.

## 10. Kill criteria

1. P0: fewer than 60% of far lots have a clean cut (no shared owned record, no inbound holder outside the drop
   list) on two EA worlds -> stop, or reduce to an allow-list of leaf classes (docs/344 §6.3).
2. P1: EA's lot object load cannot be run a second time during play without a script error, an id clash or a
   routing fault on three lots -> stop; option C is dead, only the lossy library path (finding 9) would remain.
3. P2: a paged-out and paged-in lot differs from the untouched lot in object count, ids, or any persisted field
   (compare by saving both arms and diffing the lot's records) -> stop until explained.
4. Any household-visible difference -> stop.
5. Largest free block after 30 minutes on the 4096 m world not better than the off arm by more than the run-to-run
   spread, or the save-time low point not better -> stop.
6. Any save from the matrix (§12) that loses a page, promotes the wrong manifest, or leaves a lot neither resident
   nor paged -> never default on.
7. Page-in hitch above the household ceiling for a prefetch miss in more than 1% of page-ins -> rework triggers.
8. A mod in the compat set that walks every object on a timer (NRaas ErrorTrap, Overwatch) -> stand down while
   that assembly is loaded.

## 11. What is feasible, what is blocked, packages

| # | Item | State |
|---|---|---|
| F1 | Page format, folder, manifests, crash order | feasible; plain file work, pattern of docs/343 §6 |
| F2 | Page-out through a second EA save cycle | feasible on paper (findings 3, 4, 8); P2 proves it |
| F3 | Cut by boundary tokens | feasible if P0 is clean; one private-field access |
| B1 | Running `0x94FF00` / `0xC70320` / `0x94EF80` during play | unknown: all three were built for world load; argument counts and `ret` must be read in the disassembly before any call; whether managed pre-load / post-load events and the group formatter misbehave on a second run is open 2 |
| B2 | Batch destroy of a lot's objects at runtime | EA path exists (bulldoze `0x7868E0`, managed destroy); routing rebuild cost unknown |
| B3 | Inbound references | no choke point (docs/344 §3.3 row 5); P0 census decides per class |
| B4 | NPC code reading paged lots | census needed (docs/320 b5) |
| B5 | Offline page writer for worlds born paged (8192 m) (corrected 2026-11-26: dropped, an in-game bake replaces it; docs/012 §4) | blocked: needs the splice transcoder of option B and a world source; not started |
| B6 | Format caps past 4096 m, paged shells and imposters | docs/320 a6, b6; outside this design |

Packages, wall-clock agent time; game runs listed separately. All switches default off, never in the experimental
build until the matrix passes.

| Pkg | Work | Agent time | Game runs |
|---|---|---|---|
| P0 | Offline cut and inbound census over existing saves (two EA worlds, WS-0 when it exists); per-lot page size; per-class lists | 2-3 h | none |
| P1 | Static: calling conventions and state of `0x94FF00`, `0xC70320`, `0x94EF80`, `0xC6F520`; managed events on a second load; hook-site check against other mods (docs/68). Then a probe build: one far lot, page-out to memory only, destroy, page-in, compare | 3-5 h | 3-4 jobs |
| P2 | Token class and marshaler, seeding, page file write / read with checks, self-tests on synthetic streams; round-trip diff of one lot through a real save | 4-6 h | 3 jobs |
| P3 | Manifest, write-ahead order, stamp matching, orphan cleanup, dialog; self-tests for every row of §6.4 | 3-4 h | save matrix part 1 |
| P4 | Lot selection, quiesce rules, triggers, prefetch, thrash guard, count table, counters and leak checks | 6-10 h | 5+ jobs |
| P5 | Save As, travel, Edit Town, move, export, unpack command; stamp search of §6.5 | 4-6 h | save matrix part 2 |
| P5b | Save tool `tools/atlas-save.ts` (§8.1): list, verify, copy, rename, export, import, prune; self-tests on synthetic save and page folders incl. a failed copy, a full disk and a name that needs sanitising | 2-3 h | none for the build; matrix rows 3a-3e |
| P6 | Memory and hitch A/B on the 4096 m test world (largest free block, save-time low point, page-in times) | 1 h | smoke + 4-6 jobs, 10 min each |
| P7 | Later: lot shell and imposter paging; offline writer (B5) (corrected 2026-11-26: dropped; docs/011 §5, docs/012 §4) | 8-16 h each | - |

Order: P0 first and alone. P1 and the reader half of P2 can run side by side after it. P5b needs only the formats
of P2 and P3 and no game, so it can be built beside P4. Nothing here starts before
the 4096 m test world exists for P6 (docs/003, docs/004), but P0-P3 run on EA worlds.

## 12. Save test matrix (required before any default-on)

Each row on Steam 1.67 with the Apex baseline, on one EA world and the 4096 m test world; correctness rows also on
EA 1.69. Pass = object count, ids and the persisted-record diff equal to the off arm after a full page-in, no
script error, counters `pageLost` 0 and `manifestWrong` 0.

| # | Case |
|---|---|
| 1 | Save, quit, load, page everything in, compare with the off arm |
| 2 | Save twice without a page change; save after page-out; save after page-in |
| 3 | Save As to a new name; load both names; then delete the first save's page folder and load the second (its links must still hold the pages) |
| 3a | Rename the save folder by hand, same machine: the load finds the pages by stamp (§6.5); the old key's folder is untouched |
| 3b | Copy the save folder by hand to a second name, same machine: both names load paged; page out in one, save, load the other (they must not share a manifest) |
| 3c | Tool `copy` and `rename`: load the result; `verify` passes; the source is intact after `copy` and gone after `rename` |
| 3d | Tool `export` on one machine, `import` into a clean user folder (the EA laptop for the cross-edition row): load, page everything in, compare with the off arm |
| 3e | Save folder moved to another user folder **without** the tool: dialog, unfurnished far lots, nothing deleted; then `import` of the bundle repairs it |
| 4 | Load `<name>.sims3.backup` |
| 5 | Kill the process: after a page-out, after the write-ahead, after EA's copy step, after the manifest rename |
| 6 | Delete the page folder `ts3native\lw\<key>\`; corrupt one page; truncate the manifest; two folders with an equal stamp and different content (§6.5 must refuse) |
| 6a | Delete the save and start a new game under the same name: the old folder's manifests must not match; the first save replaces them |
| 7 | Load the paged save without the mod, save there, load again with the mod |
| 8 | Travel out and back, with page-outs before the trip; save abroad; save after return |
| 9 | Edit Town: bulldoze, place and move a paged lot; move an NPC household out of and into one |
| 10 | The household moves to, buys, or visits a paged lot; the selected Sim routes to one |
| 11 | Autosave and a mod-driven save while a page-out is in progress |
| 12 | Unpack, then remove the mod and load |
| 13 | Disk full and a locked `.tmp` (antivirus) during page-out and during the manifest write |
| 14 | 30-minute session with forced page thrash, then row 1 |
| 15 | A save made with paging off loaded with paging on, and the reverse |

## 13. Claims

| ID | Claim | Evidence | Verdict |
|---|---|---|---|
| V-007-1 | Script-state load is begin `0x94FF00` (host `+0xE8`), per-object queue `0x950280` into a 16-byte-entry vector at manager `+0x18`, drain `0x94EF80` (host `+0xEC`, `+0xF0`, `+0xF8`) | decompile, xrefs | verified |
| V-007-2 | `0x11E90F4` is written only by `0x94EE70`, called only from `0xEC9A40` | xrefs | verified |
| V-007-3 | Managed `SaveObject` and `BindLoadedObject` use the current static writer and reader; `TestTaskSave` runs a begin / end save cycle outside a save | decompiled ScriptCore | verified |
| V-007-4 | The writer skips or tokenises group-affinity objects whose group was not added; record type 20 is resolved by the class's marshaler at read; only `Sim` has one | decompiled ScriptCore and gameplay | verified |
| V-007-5 | Lot vtable `+0x28` `0xC6F520` writes and `+0x24` `0xC70320` reads the lot object list with saved ids | decompile; docs/25, docs/50, docs/344 | verified |
| V-007-6 | `0x939870` / `0x93A610` use the keyed export format and run no script save cycle | decompile | verified |
| I-007-1 | A second save cycle over one lot inside `0xC6F520` yields page-local indices with no other global effect | V-007-3, V-007-5; not run | inferred (P2) |
| I-007-2 | The three load functions can run again during play for one lot | V-007-1; not run, conventions not read | inferred (P1) |
| I-007-3 | Seeding the writer's visited table with token indices cuts the walk and round-trips to the live object | V-007-4, finding 7; not run | inferred (P2) |
| I-007-4 | Paging far objects keeps 66-150 MB out at 4096 m | docs/344 I-613-1, §9 | inferred (P0 sizes, P6) |
| I-007-5 | The stamp (game guid, ticks, Sim description count) identifies one save state well enough to find its pages under another key | docs/343 §5.2 for the pair; guid not read natively | inferred (open 9, matrix rows 3a, 3b, 6) |
| I-007-6 | Vanilla loads a paged save and shows far lots without their paged objects | EA writes lots from live memory (docs/26); not run | inferred (matrix row 7) |

Proposed for the sims3-modernization ledger (docs/51), not entered by this package: V-007-1 and V-007-2 answer
docs/344 §7 questions 2 and 3.

## 14. Open

1. Closed by Rodney 2026-11-26: pages live under `ts3native\lw\<key>\`, outside `Saves\` (§6.1).
2. Second-run behaviour of the managed load events (`ObjectGroupsPreLoad` / `PostLoad`, the group formatter, the
   shared-object table of `Sim`) and whether the page should carry the lot's group record at all.
3. Calling conventions of the four native entries; whether `0xC6F520` can write to a memory stream outside a
   package context.
4. Who triggers the imposter rebuild at save and how to hold it for a paged lot.
5. Object share of the script stream's records (sets the save-time gain) and the per-lot page size: P0.
6. What sizes the 86.8 MB save view.
7. EA 1.69 addresses for every native entry here.
8. Closed by Rodney 2026-11-26: accepted. A paged save opened without the mod, or moved without its pages, has
   unfurnished far lots; the dialog and the tool of §8.1 are the answer.
9. Where the game guid comes from natively, whether it survives Save As (two saves with one guid would then be
   told apart only by ticks and the Sim count), and whether a hand copy keeps it. Decides how strict §6.5 can be.
10. Bundle container for `export`: a plain folder is enough for the first version; a single file needs a zip
    writer without dependencies.

## 15. Method notes

Ghidra 12 headless, `-noanalysis -readOnly`, through `tools/ghidra/run-headless.sh` of sims3-modernization
(`DecompileTo`, `StringXrefs`, `XrefsTo`); two runs of under a minute each. Managed reading in the local decompile
of ScriptCore, SimIFace and Sims3GameplaySystems. Output lived in a session scratch folder and is not kept.
