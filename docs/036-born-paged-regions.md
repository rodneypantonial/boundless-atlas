# 036. Born-paged region loads: skip far lots at load, page them in later (2026-11-26)

Question (Rodney, 2026-11-26): when a region world loads, can far lots start out paged instead of EA creating every
lot and object and Atlas paging them out afterwards? docs/033 puts lot and object instantiation at about 26% (~10 s)
of a 36-43 s region switch.

**History.** The first pass of this doc (commit `e96a47a`, as docs/035) kept the no-mod rule "a save loaded without
Atlas is complete" and stopped at the kill criterion: travel saves cannot be refused, so a skipped lot could reach a
save empty. **Rodney reopened it the same day with a relaxed rule ("Relax for all saves"):** any save, the main
world's included, may hold skipped far lots empty, with their contents kept outside the save; a save loaded without
Atlas shows those lots empty. Household, active and near-household lots are still never skipped (unknown counts as
household), and no Atlas data goes inside `.sims3`. This version is the design and build under that rule.

Read for this doc: docs/012 §4 (O7), 013, 016, 020, 022 (regions), 023 (Loader A, §9.10), 027 (rule 6), 029 (save
guard), 031 §11 (SaveBracket v2), 033 (switch phases), 038 §5 (hard stops for born-paged lots); `native/atlas/
pagedlots.cpp`, `loadera.inl`, `mods/atlas/src/PagedLots.cs`, `SaveBracket.cs` on main (0.3.6; the build is rebased on 0.3.9). Disassembly:
capstone 5.0.7 on `sims-3-modernization/game-copy/bin/TS3W.exe` (Steam 1.67, link stamp `0x52DEC247`, image size
`0xE5A000`); xrefs by a rel32 and immediate scan of the same image. Managed: decompiled ScriptCore and gameplay
assemblies in `game-copy/decompiled/` (local only). EA app 1.69 is not checked. Apex PR #159 (save companions) read
on GitHub as data.

Tags: **[verified]** = read in the disassembly or decompiled code in this pass; **[verified NNN]** = from that doc,
not re-checked; **[inferred]** = reasoning or estimate, not checked; **[built]** = in the code of this branch, not
run in a game.

## 0. Verdict

**Built behind `[PagedLots] BornPaged=0` (default off), self-checks pass, not run in a game; the s3 queue
`atlas-born-paged-1126` is written and dry-run checked.**

1. **The skip is one pointer swap and is safe only for per-lot loads** (§1): lot vtable `+0x24` slot `0x0106528C`.
   A load from a `.world` file (new game, first visit of a region) has per-lot script state and can skip a lot. A
   load from a save cannot (§2): EA reads the whole world-level script stream eagerly.
2. **Under the relaxed rule save loads do not need to skip.** A lot that stays empty is saved empty; the next load
   from that save loads an empty lot at no cost, and the lot's contents come from the **world file**, which never
   changes while the game runs (§3). So the gain is no longer a deferral: every load of every save pays nothing for
   a lot that nobody went near, until someone does (§5).
3. **The page of a born lot is EA's world file**, not a P1 page: it is the exact source EA was about to read, it is
   valid for every game made from that world, and it needs no Atlas page file. Per save Atlas keeps only a small
   manifest (which lots are still empty, the world file's size and time) next to P1's pages (§6).
4. **The skip list is narrow by design**: community lots only, no household, not a purchasable venue type, P1's
   `Refusal`, and none of the docs/038 §5 pins (§4, §7). Residential lots are never skipped, so story progression,
   NPC residents and real estate never see an empty home.
5. **Open, for the queue to answer:** P1's page-in has never run in a game (docs/020); a deferred per-lot load
   without the world-start events equals EA's load (I-036-2, checked by the census and lot worth of `born in all` against the off arm, T9); the world
   file's package vtable is `0xFB2600` (logged at runtime); how many lots survive the pins (T8; a 2048 m region
   with default rings has few D0 lots anyway).

## 1. Where EA's load can skip a lot (Steam 1.67)

The chain from the world load down to one lot's objects [verified, capstone and xref scan]:

| Step | Address | What | Tag |
|---|---|---|---|
| World load, lots | `LoadLots 0xC678D0` (`ret 0xC`; only caller `0xC6D264`) | builds the I/O set (`0x936EB0`), reader (`0x7D3C30`), loops lots, calls each through its vtable | [verified] |
| Per lot, shell | lot vtable `+0x18` `0xACF9D0` -> `Lot_Load 0xACF520` (only call `0xACF9DF`; slot at `0x01065280`) | lot record, renderer ref `0xACF85B` -> `Lot_CreateRenderer 0xAB4A20`; stores the lot's stream context into `lot+0x3A8` (`0x7D7780` at `0xACF8C1`); then, when `lot+0x74` is set, `Lot_FinishLoad` | [verified] |
| Finish | `Lot_FinishLoad 0xACF170` (`ret 0x10`; only call `0xACF8D8`) | takes `lot+0xD0` (critical section), copies the stream context from `lot+0x3A8` (`0x7D7720`), loads two resource key tables (`0x7D71C0`, groups 0 and `0xF0B54D`), then `Lot_LoadObjectLayer` with the `0xF0B54D` table (`0xACF28C`) | [verified] |
| Object layer | `Lot_LoadObjectLayer 0xACE0D0` (`ret 8`; only call `0xACF293`) | no-op when `lot+0x2D0` exists; else copies the stream context from `lot+0x3A8`, stops when its package is null, creates the layer (`0xAC15D0`, 0x58 bytes) and stores it in `lot+0x2D0` **before** the object call; layer record `0xACDCE0` (type `0xB125533A`); closes the open resource (`0x7D7840`); then `call [vtable+0x24]` at `0xACE19F`; on success the transform fix-up `0xAB5130` (when the flag stays set), names `0xC71740`, scene add `0xAC1130`, `0xB22B00` | [verified] |
| Objects | lot vtable `+0x24` `0xC70320` (`ret 0x10`), slot address **`0x0106528C`** in vtable `0x1065268` | creates, binds and (per-lot mode) begins and drains the script state itself (docs/016 §1) | [verified]; [verified 016] for the inside |

Two more vtables hold `0xC70320` at `+0x24`: `0x10641B0` (references `0xAA937F`, `0xAA9507`) and `0x1079D68`
(`0xC719AF`, `0xC71F38`). Their classes are not identified; a swap of the plain-lot slot leaves them alone, so such
lots would simply never be skipped [verified addresses, inferred classes].

**Skip point:** swap the slot at `0x0106528C` (expected value `0x00C70320`) for a thunk with the same convention
(`__thiscall(lot, streamCtx, table, set, byte* flag)`, callee pops 0x10). When the lot is to be skipped, the thunk
returns 1 and clears `*flag`; `Lot_LoadObjectLayer` then names and scene-adds an empty layer. The thunk can tell
the load mode exactly: the script context in the set (vtable `0x1043F8C`) has `+0x42` = 1 only when slot `+4`
`0x9501F0` was given a world-level stream (`setne` at `0x9501FD`, and it begins that stream at `0x950229`)
[verified]. In a world load `WM+0x41` (world loaded) is still 0 (docs/020 §2 [verified 020]), which keeps the thunk
from touching P1's and loader A's own page-in calls through the same slot.

**What a skipped lot keeps** (all made in `Lot_Load` / `Lot_FinishLoad` outside the skipped call, so present):

| Item | Present? | Tag |
|---|---|---|
| Lot record, id `lot+0x48`, bounds, lot list entry (`WM+0x9C..+0xA0`), so every script lot list stays valid | yes, `Lot_Load` | [verified structure], [inferred] field set |
| Renderer, stored imposter | yes, `Lot_CreateRenderer` and the lot record; an imposter rebuild of the empty lot must be held (rings `AtlasPagedLot`, docs/029) | [verified] call, [inferred] rebuild trigger |
| Object layer `lot+0x2D0` | yes, empty | [verified] |
| Stream context `lot+0x3A8` (package the lot came from) | yes; the deferred load can copy it as `Lot_LoadObjectLayer` does (`0x7D7720`, no AddRef, dtor `0x7D7760`) | [verified] copy; [inferred] the package stays alive while the world is loaded |
| Routing: footprints and portals of the lot's objects | **no**: they register per object at creation (docs/023 §9.8.3) | [verified 023] |
| Lot-level routing (lot quadtree, terrain) | yes, built by the world, not per object | [inferred] |

So the skip has to come with page-in before any Sim plans a route to or through the lot (docs/012 prefetch), and
P1's refusal rules decide when (the script half's `Refusal` and `HurryReason`).

**The page for a skipped lot is EA's own source, not a P1 page.** A P1 page is bound to one game: `In()` refuses a
page whose game guid or world differs, and its tokens resolve Sims, descriptions and households by id
(`pagedlots.cpp` `In`, docs/020 §4) [verified]. The only loads the skip is safe for (per-lot mode: a new game or a
first visit) cannot have a page of the same game: a new game has a new guid, and a first visit has no earlier visit.
Tool-made pages would need ids that are stable across new games, which is not known. The exact source is the one EA
was about to read: the package in `lot+0x3A8`, with the `0xF0B54D` key table of the lot id. Page-in = P1's `In`
with that stream context instead of a page file (same set, same reader, same `+0x24` call, then names and scene
add), plus `0xAB5130` when the flag stays set, which P1 leaves out [inferred to work; P1 has never run].

## 2. Why save loads cannot skip (world-level script stream)

In a save the script state of all lots is one stream, resource `0x06B981ED` instance 1 of the save package (docs/013,
docs/016 §1 [verified 016]). At load:

- `LoadSaveManager.BeginLoadObjects` builds a `PersistReader` and calls `Load`, which reads the class table, the
  object table and then `ReadObjects()` over **every** record in one call [verified, decompiled `PersistReader.Load`].
- `BindLoadedObject(proxy, index)` only attaches an already built record to a native proxy [verified].
- `EndLoadObjects` runs `ExecutePostLoads()`: `PersistPostLoad()` (about 38 gameplay classes implement
  `IPersistPostLoad`) and `RenamePostLoad()` on **every** record, exceptions swallowed [verified].

So with the native objects of a lot skipped, every managed object of that lot is still built, never bound, runs
its post-load (which may register itself somewhere), and stays referenced by whatever held it (docs/013 §5: Sims,
world-layer spawners, descriptions, other lots). A later page-in makes a second copy. Skipping needs those records
removed from the stream before `BeginLoadObjects`, with every index in the stream renumbered: a transcoder (§10).


## 3. The save under the relaxed rule

EA saves a lot with lot vtable `+0x28` (`0xC6F520`) from its live object vector (docs/016 §1 [verified 016]). A
skipped lot's vector is empty, so the lot is saved empty, which is now allowed. What the save path must still never
do is write a **half-built** lot (some objects created, the rest not):

| Save path | What born paged does | Tag |
|---|---|---|
| Normal save (menu, autosave, NRaas Saver, harness) | SaveBracket gate `born` (order 35, after oop's 30): refuses with `kRefuseCode` 4281420 while a born page-in is in flight (`IcBornGate` returns 1), EA shows its save-failed dialog and the file is untouched; the player is told once to retry | [built]; mechanism [verified 031] |
| Travel save (region switch, vacation, university) | cannot be refused [verified 031]; loader A's drain handler (order 10) finishes the page-in in flight before EA writes (docs/023 §9.10.1), so the lot is complete | [built], drain [verified 023] |
| Page-in failed half way | the lot stays in the session's set, rings save-guard source 6 `born-partial` is raised (`AtlasSaveBlock`), so with `SaveGuard=1` the native refusal at `0x742A50` blocks normal saves; P1's `Damage` marks the session | [built] |
| Empty born lot, imposter | Born's save Pre holds `lot+0xBA` (imposter dirty) 0 on empty born lots so no empty imposter is baked into the save, and its Post puts back the 1 (review F13, docs/030 G-636; it was cleared in the gate and never restored) | [built]; byte [verified 029] |

After every successful save the native half writes the manifest of the lots still empty (§6). A travel save that
drains a page-in writes a manifest with that lot no longer listed.

The empty lot's cached values may be saved too: `Lot.PostWorldLoad` calls `UpdateCachedValues` and
`UpdateCachedCost` stores `World.GetLotWorth` (land only on an empty lot) into `mSavedData.mCachedCost`, a saved
field (decompiled `Lot.cs` `UpdateCachedCost`, `PostWorldLoad`) [verified]. After a page-in the script half calls
`UpdateVirtualResidentialSlots` and `UpdateCachedValues(true)` (§7) [built]. A save loaded without Atlas keeps the
land-only cost for a lot that is empty anyway.

## 4. Which lots are skipped (household rule, residents, story progression, real estate)

The skip list (`ts3native\lw\born-skip\<world file name>.txt`) is written by the script half's `born mark <n>` in a
session loaded from that world file, and used at the **next** load of that world file. Only lots that pass **all**
of these are listed [built]:

- **Community lot, no household** (`IsCommunityLot`, `Household == null`), not the world lot. Residential lots are
  never listed: **decision for NPC residents: never skip a lot with residents** (and never a residential lot at all),
  rather than keeping residents valid on an empty home. EA story progression moves families only into vacant
  residential lots, so it never sees a skipped lot as vacant [inferred from the residential-only rule]; a lot that
  becomes a home or gets a household later is paged in at once (`HouseholdRefusal`).
- **Not a purchasable venue type** (`RealEstateData.IsPurchasableType(CommercialLotSubType)` false): real estate
  prices and sells a lot by its contents, so a skipped venue would be listed at land value. Furnished houses are
  residential and never skipped, so the docs/038 real-estate case does not arise.
- **P1's `Refusal`** with a fresh scope: no household home or property, no Sim on or near, nothing a Sim routes to or
  refers to, no rabbit hole, urnstone or houseboat, only EA gameplay classes.
- **None of the docs/038 §5 pins** (§7).
- Farthest from the camera first, up to `n`.

In the game, natively (thunk) a lot is never skipped when it is the active lot (`lot+0xC1`), the world is already
loaded (`WM+0x41`), the script state is world-level (save load) or absent, the source is not a DBPF file package,
the lot is not listed, or the set is full (512). The script half pages a born lot in once a second, one at a time,
when the household or selected Sim nears it (FarM, 250 m) or refers to it, it becomes active, owned or a home, any
Sim stands on it, or **Edit Town** opens (every born lot then pages in, so the player and EA's Edit Town code never
see an empty community lot). With no active household (a new game before the family pick) nothing is paged and no
rule is judged; the rules start with the household, and until then no household Sim simulates.

## 5. Expected gain

| Item | Size | Tag |
|---|---|---|
| Object part of a lot load | ~0.85 ms per object, 85-120 ms per lot including the renderer, which the skip keeps | [measured 033] |
| **First visit** (world-file load) | skipped objects x 0.85 ms; e.g. 20 community lots x 150 objects = ~2.5 s of a 36-43 s switch | [inferred] |
| **Revisit** (load from a save that holds the lots empty) | the same ~0.85 ms per object, every load, for as long as the lot stays empty: EA reads an empty lot | [inferred] |
| **Round trip** (A save, B load, B save, A load) | no payback at the save: an empty lot is saved empty. Net = the skipped objects of B at B's load plus those of A at A's reload | [inferred] |
| Page-in on approach | P1's path, docs/023 §4: 20-80 ms per ordinary lot, spread over ticks by loader A's dispatch when `LoaderA=1` | [inferred 023] |
| Memory and per-tick cost | skipped lots' objects are never resident and never tick (docs/012: 115-253 MB per town of lot content at D2) | [inferred 012/019] |
| Save size and save time | empty lots write no objects | [inferred] |

Limits: the pins of docs/038 (§7) remove every lot with a counter, a vehicle, a parking space, a mailbox, ... so the
skippable share of an EA town may be small (T8 measures it); with default rings a 2048 m region has 0-10% D0 lots,
so `born mark` picks by distance from the camera, not by ring. The gain grows on large Atlas worlds, where most lots
are far.

## 6. Page files as save data (retention, Apex save companions, missing pages)

- **What is stored.** Nothing inside `.sims3`. Per save and world: `ts3native\lw\<key>\<world>\born.<clock ticks,
  16 hex>.txt`, a text manifest: header `atlas-born 1 guid=<game guid> ticks=<SimClock ticks at the save> size=<world
  file bytes> time=<world file write time> src=<world file path, UTF-8>`, then one line per empty lot `<lot id>
  <vanilla objects> <class census> <lot worth>`. `<key>` is P1's save key (`Key`: the save folder name, characters
  `[A-Za-z0-9._-]`, others replaced, at most 100) [built]. The skip list `lw\born-skip\<world file>.txt` belongs to
  the world file, not to a save.
- **Matching at load.** A load from a save reads the manifest whose guid equals `LoadSaveManager.GetCurrentGameGuid()`
  and whose ticks equal `SimClock.CurrentTicks` right after the load [built; I-036-7: the clock read at load equals
  the one read in the save gate]. Lots in it that are empty in the loaded world become born lots of the session.
- **Retention (docs/027 rule 6).** Keep the manifests of the newest 5 saves per save key and world (`kBornKeep`),
  pruned after each write [built]. Older saves of the same folder then load with their lots empty (notice below).
- **Apex PR #159 (save companions, open).** Declaration file `Documents\Electronic Arts\The Sims 3\Save companions
  (Apex Launcher)\boundless-atlas.json`, so Apex copies, renames and deletes the folder with the save:

  ```json
  {"paths": ["Electronic Arts/The Sims 3/ts3native/lw/{key}"],
   "key": {"allowed": "A-Za-z0-9._-", "replace": "_", "maxLength": 100}}
  ```

  The key is the save folder name with `.sims3`, the same rule as P1's `Key`. Open: check edge cases (a name with a
  leading dot) against #159 when it merges; written by the Atlas installer once #159 is in Apex main, not now.
- **Missing page.** The manifest is missing, or the world file's size or time differs (an EA patch or an expansion
  install changed it): the lots stay empty, `atlas:born pages-missing <path>: <reason>` is logged, the player gets one
  notice per session ("the page files of some far lots of this save are missing or the world file changed; those lots
  stay empty") [built]. A born lot whose page-in finds a changed world file is refused the same way
  (`born source not usable`).

## 7. docs/038 fences (hard stops for born-paged lots)

| Hard stop (docs/038 §5) | Fence | Tag |
|---|---|---|
| World-start registries and ~43 post-world-load fixups (beds, cribs, counters, bars, fish tanks, TVs, stereos, buffets, time portals, velvet ropes, pedestals, keystone panels, tomb room markers, spawners, mailboxes, buy-mode suites, seasonal markers, treasure spawns, elevators, scrap, bike racks, mooring posts, parking spaces, vehicles) never run for an object created later | **pin**: `born mark` never lists a lot holding an object of such a class or a subclass (`Born.PinClasses`), or a lot with a `TombRoomManager`. Replaying the fixups per object is not built | [built] |
| Virtual-resident flag saved false on an empty lot (`Lot.cs` `UpdateVirtualResidentialSlots`, `HasVirtualResidentialSlots`) | pin apartment shells (`HasVirtualResidentialSlots`, `IsApartmentLot`; residential anyway) and `PublicRoomMarker` / `BuildableShell` classes; recompute after page-in | [built] |
| Cached lot worth (`World.GetLotWorth` into `mCachedCost`) | recompute after page-in (`UpdateCachedValues(true)`); the skip list carries the vanilla worth and the page-in check compares it | [built] |
| Real estate lists skipped furnished houses at land value | residential lots and purchasable venue types are never skipped | [built] |
| `GameStates.PostLoadEditTownFixup` and the build / buy / blueprint `Startup` lot walks | Edit Town pages every born lot in first; the build-mode walks are UI only | [built]; fixup ordering [inferred] |
| Sim, routing and cause-effect world-start walks (`Sim.Startup`, `RoutingComponent.PostWorldLoad`, `CauseEffectService`) | not fenced per class: they walk every object, and a born lot's objects get their routing at creation (docs/023 §9.8.3). Checked by T9 and the census; open | [inferred] |

**T8** (queue, off arm): `atlas:born pin-census <reason> lots=<n>` per reason and `atlas:born pin-summary
candidates=<n> pinned=<n> skippable=<n>`. **T9** (queue, on arm): `born in all` compares every paged-in lot with the **unskipped** off arm (count, class census,
lot worth recorded by `born mark`); `born recheck auto` (renamed from `compare`) only shows that the recompute alone
does not change a lot that was never skipped.

## 8. What is built (BP-1, BP-2)

Branch `feature/born-paged-1126`, rebuilt on Atlas main 0.3.9 (`7c27eee`): BP-1/BP-2, the docs/038 fences and the
review fixes of §8.1 (commit ids in the report; the pre-rebase history is on `backup/born-paged-1126-pre-rebase`).

- **Native** `native/atlas/born.inl` (included by `pagedlots.cpp`): swap of `0x0106528C` (expected `0x00C70320`,
  read back; another value = left alone and logged), the thunk `BornThunk` with the decision `BornWhy` (reasons 1-8
  as in §4), `BornPage` (fills P1's header from the world file and checks its size and time), `In()` changes in
  `pagedlots.cpp` (born request: guid and world check skipped, lot must be empty (-7), `0xAB5130` after the call as
  EA), loader A's W1 runs `BornPage` instead of `LastPage`, internal calls `BornCount`, `BornId`, `BornExpect`,
  `BornBegin`, `BornDone`, `BornGate`, `BornSave`, `BornOpen`, `BornMark`, `BornQuit`; rings `kSources` 7
  (`born-partial`). Self-check `AtlasBornSelfCheck`: 21 checks (skip list parse and version header, ledger lines, manifest names,
  foreign flag, native lot type, manifest round trip with a path with
  a space, bad manifest refused, slot swap and refusal, skip decision on synthetic memory).
- **Script** `mods/atlas/src/Born.cs`: `born mark <n>`, `born in <lot|all>`, `born recheck <lot|auto>`, `born fail <n>` (test hook), `born clean`, `born
  status` (through `PagedLots.Command`), the approach rule once a second, the save gate and after-save manifest, the
  pages-missing notice, the recompute after page-in.
- **Switch** `[PagedLots] BornPaged=0` (needs `Probe=1`; Steam 1.67 only); `Verbose=1` adds one `atlas:born skip`
  line per skipped lot. Installs through main's patch registry (`AtlasPatchRegister("born", BornInstall)`), so the
  slot is written only when the registry releases the installers. Start line feature integer `born=2`, atlas 0.3.11 (0.3.10 on the branch; main took 0.3.10 for the internal-call fix, docs/031 §12). Its 10 internal calls are group 8 `born` (`AtlasIcallsAdd`, registered with `Probe=1` whatever `BornPaged` says), harness flag `born` in `AtlasNative.Groups()`.
- **Log lines:** `atlas:born start` (version, switch, self-check, slot), `list`, `load-summary` (lots seen, skipped,
  EA's load ms for the rest, counts per reason not skipped), `pagein` and `pagein-native`, `save-gate`, `after-save`,
  `manifest-written|read|skip|fail`, `pages-missing`, `notify`, `mark-written`, `pin-census`, `pin-summary`,
  `world-loaded`, `world-quit`.
- **Checks:** native build `/W4 /WX`; self-checks born 16/16, P1 30/30, rings 41/41; script build PASS. Not run in a
  game.

### 8.1 Review fixes (rule review 2026-11-26)

| Finding | Fix | Tag |
|---|---|---|
| A partial page-in counted as success | `In()` for a born lot returns -21 unless it created exactly the vanilla object count (the lot was empty, -7 otherwise); a count, class census or worth that differs from the vanilla values raises save-guard source 6 | [built] |
| Edit Town and build mode paged in one lot per poll, behind the household check | every born lot pages in at once on entering Edit Town or build / buy / blueprint mode, household or not; the lots are locked with EA's own lot lock (`BuildBuyEnabledOnLot`, read by `EditTownModel.IsLotLocked`) until their page-in is over | [built]; the lock only shows for a lot EA does not call empty (`IsLotLocked` checks `World.LotIsEmpty`) [inferred] |
| Skip list valid for any version of the world file | header `# atlas born-skip 2 size=<bytes> time=<write time>`; a mismatch refuses the whole list and removes it | [built] |
| No native lot-type check | the thunk needs lot type 1 (community) at `lot+0x408`, the field `World_GetLotType` `0x787FF0` returns (`World_SetLotType` `0x78DF80` writes it); 0 residential, 2 tutorial | [verified] offset, [built] check |
| Own install | `AtlasPatchRegister("born", BornInstall)` | [built] |
| Share mode of the page open | EA's package open (`0x4A76E0`, slot `+0x18`, called with (1, 6, 0)) maps a read-only open to its stream open with (access 1, disposition 3, share 1, flags 2); `0x4DB4C0` turns these into `CreateFileW` GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS. `BornPage` opens the world file the same way first and logs `atlas:born source-open` with the error | [verified] `0x4DB4C0` mapping; [inferred] that the package's stream reaches `0x4DB4C0` (its open is virtual) |
| Failed page-in retried every second | per-lot back-off 5 s doubling to 5 min, one log line per lot and code, one notice after 3 failures for a household reason (near, refers, owns, Sim on the lot) | [built] |
| -7 (objects of another source on an empty born lot) raised source 6 | the lot stays born with the foreign flag, no source 6, no damage, kept in the manifest (5th field) and reported at load; no page-in around the objects: it waits (back-off) until they are gone | [built] |
| Manifest written after the save only | temp file in the save's Pre handler, committed in Post when the save succeeded, discarded otherwise; one notice when it fails | [built] |
| Missing manifest folder looked like "never born" | ledger `lw\born-ledger.txt` (`<save key> <world key> <game guid>`) outside `.sims3`; a load whose folder is empty but listed is pages-missing, one notice | [built] |
| Save As keyed by the loaded save | key from the gate's `info.ID` | [built] |
| Travel saves | a load with no manifest at its exact clock takes the newest manifest of the same game with an earlier clock, only when no manifest is newer than that one; every save the ledger lists writes a manifest, 0 lots too (review F3, docs/030 G-631: a 0-lot save wrote none, so its load fell back to an older one and refilled cleared lots) | [built]; travel clock behaviour [inferred], queue job travel |
| docs/038 §2.2 world-builder data, future worlds | `IHasWorldBuilderData` objects pin a lot; `born mark` refuses in a future world; a future world with born lots pages them all in at load | [built] |
| Minor | gate and handlers order 35; GUARDED internal calls; `BornDone` in `finally`; `MakeLotMetricsDirty` and `RefreshObjectCaches` after page-in; camera-distance trigger; poll cadence on `Native.Micros`; p1 inspect accepts the thunk; manifests of deleted saves pruned at start (ledger keys with no save folder); `born clean` for the harness | [built] |

## 9. Risks

- P1's page-in (`In()`) has never run in a game; the queue is its first run through the born path.
- A deferred per-lot load misses world-load events (`OnStartup`, world-start walks of §7); the pins and T9 cover the
  known ones, not unknown ones.
- The world file's package vtable is assumed to be the DBPF file package `0xFB2600`; another value refuses the skip
  (reason 5, logged with the vtable).
- Opening the world file read-only while EA holds it: share mode not checked; a failure refuses the page-in, the lot
  stays empty and is logged.
- Manifest matching by clock ticks (I-036-7) is inferred.
- The skip list is per world file: a list written in one game is used by every new game of that world until removed.
- Imposter of an empty lot after a load from a save: the stored imposter of the empty lot is used until the page-in
  rebuilds it [inferred].

## 10. Revisit: save-stream rewrite tool (design only, not built)

Today a lot can only become born (empty in the save) at a world-file load. Lots that are already instantiated in a
save (every lot of an existing save, and every born lot after its page-in) stay in the save for good. A **save-stream
rewrite tool** would page such lots out of a save offline: read the save's world-level script stream (`0x06B981ED`
instance 1), split it per lot, write the save back with chosen lots empty, and their contents as per-lot pages.

| Step | Work | Effort |
|---|---|---|
| R-1 | Static RE of the persist format: class table, object table, record layout, index references between records (docs/013 has the outline); `PersistReader` / `PersistWriter` decompiled | 2-4 h static (one agent) |
| R-2 | Reader in TypeScript (`node tool.ts`, no deps): parse the stream, build the reference graph, assign each record to a lot (the native object list per lot gives the roots) | 3-5 h build |
| R-3 | Split: per lot, the records only that lot's objects reach; references from outside (Sims, households, world-layer spawners, other lots) become P1 tokens or block the lot (a lot with an outside reference is not paged) | 3-5 h build |
| R-4 | Writer: the save stream without the lot's records, every index renumbered; the lot's object list emptied; pages in P1's format with per-lot script state | 3-5 h build |
| R-5 | Checks: round trip without a split equals the input byte for byte; vanilla load of a rewritten save (no script error); Atlas page-in of the split lots with the census | 3-5 game jobs (~10-15 min each) |

Total: about 1 day wall clock with agents, plus the game jobs and one clean night for a soak. Blocker to check
first: whether the post-load of any record depends on its position in the stream.

## 11. Packages

| Package | Work | State |
|---|---|---|
| BP-0 | rule: any save may hold skipped far lots empty | decided 2026-11-26 (Rodney) |
| BP-1 | first-visit skip: thunk, skip list, page-in from the world file through loader A, approach rule | built |
| BP-2 | save handling: gate, drain, manifest, retention, missing pages | built |
| BP-2b | docs/038 fences: pins, recompute, worth check, T8, T9 | built |
| BP-2c | rule review fixes (§8.1) | built |
| BP-3 | s3 queue `atlas-born-paged-1126`: off arm with `born mark`, on arm with load time, save, reload, `born recheck`, `born in all`, routing, Edit Town, travel and forced-failure jobs, load without Atlas | written, dry-run checked |
| BP-4 | save-stream rewrite tool (§10) | design only |
| BP-5 | Apex #159 declaration in the installer | after #159 merges |

## 12. Claims

| ID | Claim | Tag |
|---|---|---|
| V-036-1 | `LoadLots 0xC678D0` has one caller (`0xC6D264`); `Lot_Load 0xACF520` is reached only through lot vtable `+0x18` `0xACF9D0` (slot `0x01065280`) | [verified] |
| V-036-2 | `Lot_FinishLoad 0xACF170` (called only at `0xACF8D8`) loads the key tables from the stream context in `lot+0x3A8` and passes the `0xF0B54D` table to `Lot_LoadObjectLayer 0xACE0D0` (only call `0xACF293`) | [verified] |
| V-036-3 | `0xACE0D0` stores the new object layer in `lot+0x2D0` before it calls lot vtable `+0x24` at `0xACE19F`; names, scene add and `0xAB5130` follow only on success | [verified] |
| V-036-4 | The plain-lot vtable slot for `0xC70320` is `0x0106528C`; two other vtables (`0x10641B0`, `0x1079D68`) hold the same function at `+0x24` | [verified] |
| V-036-5 | Script context slot `+4` `0x9501F0` sets `+0x42` = (stream != 0) and begins a world-level stream; slot `+8` `0x950240` begins per lot only when `+0x42` = 0 | [verified] |
| V-036-6 | `0x7D7720` copies a 0x18-byte stream context (package, byte order, ok byte) without a call; `0x7D7840` releases the open resource | [verified] |
| V-036-7 | `PersistReader.Load` reads every record (`ReadObjects`) in one call; `ExecutePostLoads` runs every record's `PersistPostLoad` and `RenamePostLoad`, exceptions swallowed | [verified] decompiled |
| V-036-8 | P1 `In()` refuses a page of another game guid or world | [verified] source |
| V-036-9 | DBPF package vtable `0xFB2600`: slot `+0x2C` `0x4A8D30` stores the path as a wide string at `pkg+0x24` / `+0x28`, slot `+0x28` `0x6E8400` returns `[pkg+0x24]` | [verified] |
| V-036-10 | `Lot.UpdateCachedCost` stores `World.GetLotWorth` into the saved `mCachedCost`; `Lot.PostWorldLoad` calls `UpdateCachedValues`; `UpdateVirtualResidentialSlots` sets the saved flag from `PublicRoomMarker` objects on a residential lot | [verified] decompiled |
| I-036-1 | The package behind `lot+0x3A8` is the world file; reopening it by path read-only later gives the same lot data | [inferred]; size and time checked at page-in |
| I-036-2 | A deferred per-lot load without the world-load events gives the same objects and state as at world load, for lots without the §7 pins | [inferred]; census, worth and T9 in the queue |
| I-036-3 | A 2048 m class region has 0-10% D0 lots under default rings | [inferred] from the docs/019 ring table |
| I-036-5 | Story progression and real estate act only on residential lots and purchasable venue types, so a skipped lot is never treated as vacant | [inferred] |
| I-036-6 | The world package's vtable is `0xFB2600` | [inferred]; logged at runtime (reason 5) |
| V-036-11 | Native lot type at `lot+0x408` (`World_GetLotType` `0x787FF0`, `World_SetLotType` `0x78DF80`) | [verified] |
| V-036-12 | `0x4DB4C0` maps (access, disposition, share, flags) to `CreateFileW`: access bit 1 GENERIC_READ, share bit 1 FILE_SHARE_READ, flags bit 2 FILE_FLAG_RANDOM_ACCESS; the package open passes (1, 3, 1, 2) for a read-only open | [verified] mapping; the virtual stream call reaching it [inferred] |
| I-036-7 | `SimClock.CurrentTicks` read right after a load equals the value read in the save gate of the save it came from | [inferred] |

I-036-4 of the first pass (net gain about zero per round trip) is void under the relaxed rule.

Review of 2026-11-27 (`bugfix/atlas-review-main-1127`, offline only): F3 manifest for 0-lot saves (G-631), F4 the lot of a page-in in flight is no empty shell for the rebase and the rebase gate refuses while one runs (G-632), F13 imposter dirty byte put back (G-636), F17 a world quit stops the page-in loop before it writes lot fields (G-638).
