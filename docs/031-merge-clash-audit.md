# 031. Merge clash audit before the Atlas merge window (2026-11-26)

Static audit, read-only: no branch checked out, no build, no game run. Every open 1126 branch of both repos was compared
with `git diff <base>...<branch>`; textual conflicts come from `git merge-tree` and from a sequential trial merge in
throw-away clones (outside both repos). Sources: the branch files themselves, sims3-modernization ("s3")
`docs/68-hook-conflict-map.md`, `tools/hook-sites.ts`, `docs/data/apex-hooks.csv`, `game-copy/ts3native.ini.m1126b`,
`docs/registry.md`, `docs/data/registry-reservations.json` (working copy). Tags: **[verified]** = read in the branch
source or ini; **[inferred]** = follows from the source but not run or disassembled.

Snapshot (branches were still moving during the audit; `oop-plugin`, `rebase-p1`, s3 `atlas-loader-a`, s3
`atlas-rebase-p1` and s3 `atlas-oop` were re-read at these heads):

| Repo | Base | Branch heads |
|---|---|---|
| Atlas | main `27413bc` (docs/030 landed during the audit) | loader-a `bb30a7a`, region-files `45c2ebe`, caw-roads-b7 `753e512`, rings-fog `708d58e`, frozen-sim `99a5ad2`, oop-plugin `ec9ea57`, rebase-p1 `59418ad` |
| s3 | master `c6acf5561` | atlas-p0-load `9a296c455`, atlas-p1-probe `19f1972a8`, atlas-8192-patches `a5f727001`, atlas-loader-a `305c609ba`, atlas-rings-fog `098cec47b`, atlas-frozen-sim `00a22bee5`, atlas-rebase-p1 `3dda8af02`, atlas-oop `8aa30fd4c`, simdesc-index `cf472d671`, nonsim-lot-push-delta `03f3f5cdc`, native-simthread-heapcores `ac7bee7f1`, cleanup-keep-probe-out `cad249ab3`, farsim-shadow `ee2beecce`, sim-reset-alarms `723f326c7`, farlight-farhold `a1736fb17`, m2a-lotpool `99f9c626d` |

s3 `atlas-rings-fog`, `atlas-frozen-sim` and `atlas-oop` are cut from `atlas-p0-load` and carry its five commits.

## 1. Summary: what must change before or at merge

| # | Clash | Severity | Branch that changes | Fix |
|---|---|---|---|---|
| C1 | Rebase shape checks hit ts3native / Apex detours under m1126b (§2.2) | blocks P1 rebase on the shipped stack | rebase-p1 | accept a jump at the four entries, or read the owners' switches (as W8192 does for R7) |
| C2 | Freeze swaps `LoadSaveManager.SaveGame` / `SaveTravel` itself; loader A's `SaveBracket` swaps the same two (§3.1) | second swap refused: one feature loses its save hook | frozen-sim | register in `SaveBracket` at order 20, drop its two `Hook` lines, carry `SaveBracket.cs` |
| C3 | Loader A page-in returns before `AtlasPagedLot(.., 0)` (§4.1) | a lot paged back by loader A stays "paged" in rings: imposter rebuild held, `lot+0xBA` zeroed in every save | loader-a (at the rings merge) | call `AtlasPagedLot(lotId, lot, 0)` in `Imposter` op 3 before the return |
| C4 | `[PagedLots] Oop=1` holds only the W8192 / physics-root patches; rings, rebase and freeze install at boot (§2.4) | breaks docs/025 §6.1 "nothing patched before the gate" | oop-plugin, rings-fog, rebase-p1 | route every installer through `AtlasPatchesApply` (or each checks the gate) |
| C5 | Doc number 028 used twice: main `028-ea-hide-fog-mechanisms.md`, caw-roads-b7 `028-caw-roads-b7.md` (§6) | doc and claim ids V-028-1..4, I-028-1..3 ambiguous | caw-roads-b7 | renumber to 032 (next free after this doc), claims to V-032 / I-032, fix `docs/028 §3` refs in `world8192.cpp`, `cawb7.cpp`, `tools/caw/*` |
| C6 | Rebase "damaged" never reaches the save guard (§4.3) | a save after a rebase fault is not refused natively | rebase-p1 (after rings) | add save-guard source 4 `rebase-damaged` (`kSources` 5) and set it with `g_damaged` |
| C7 | Rings `g_block[]` not cleared at world quit; `g_paged[16]` / `g_owed[16]` drop entries silently when full (§7) | a stale refusal can outlive its world; the 17th paged lot is unguarded | rings-fog | clear sources 1-3 in `IcQuit`; count overflows and refuse a 17th page-out |
| C8 | Two `0.2.2-*` builds (rings, rebase) and three builds that keep `0.2.1-w8192` (§5) | version read-backs cannot tell builds apart | every Atlas native branch | scheme in §5.2 |
| C9 | Queue `extraAsi` exists only on s3 `atlas-p0-load` (§8) | p1-probe, 8192, loader-a, rebase-p1 queues need it | s3 merge order | merge `atlas-p0-load` first |
| C10 | Atlas OOP save gate needs ts3fixes `SaveGates` (s3 `atlas-oop`) | Oop=1 reports D6 code 2 without it | s3 merge order | s3 `atlas-oop` before an Oop=1 test set; Atlas side already stands down |

Everything else in this doc is a textual merge conflict (resolve by union) or a note with no change needed.

## 2. Native sites

### 2.1 Every Atlas site that another module also patches, detours or calls

Method: each Atlas checked or written range against every address in s3 docs/68 (S3SS §1.1, S3PP §1.2, Apex §1.5,
ts3native §2, planned §3) and `apex-hooks.csv`, overlap window [site, site + length) against [owner, owner + 8).
`tools/hook-sites.ts` (ts3native literal addresses) gives the same hits plus call-only references. Switch values are
from `game-copy/ts3native.ini.m1126b` [verified]. Site counts per build: loader A 11 shape sites (no write), rings 12
(3 hooks written: `0xAD9F80` 6 B, `0xAC3680` 10 B, `0x742A50` 6 B; 9 shapes incl. the `.rdata` slot `0x11601E0`), W8192 14
written (R1-R7, 7 paint) + read helper `0x5FE380`, atlas.cpp physics root (data `0xFEFBCC` written, reader `0x682337`,
setter `0x6E8340` read), P1 17 entries logged only (`Inspect`, flags a jump, refuses nothing), rebase 47 shapes (no write),
freeze and OOP none (only the internal-call registrar `0xE82550` call and the image stamp). CAW-B7 patches
`Sims3Common.dll` in CAW's process, not TS3W.exe: no overlap possible.

| Atlas build | Atlas site (bytes) | Kind | Other owner | Owner kind | m1126b switch | Effect under m1126b |
|---|---|---|---|---|---|---|
| rebase | `0x4E16F0` lock enter (8) | shape | ts3native `[RouteAsync]` | detour | `RouteAsync Enabled=1` | **mismatch -> rebase SKIP** |
| rebase | `0x4E16F0` | shape | ts3native `[RouteJobPhases]`, `[Verify]` | detour | `RouteJobPhases Enabled=0`, `Verify Enabled=0` | none today |
| rebase | `0x4E16F0` | shape | Apex Frame Profiler | entry | developer mode only (off) | none |
| rebase | `0x4E17B0` lock leave (8) | shape | ts3native `[RouteGate]` | detour | `RouteGate Enabled=1` | **mismatch -> SKIP** |
| rebase | `0x4E17B0` | shape | `[RouteAsync] RefcountGuard` | call-site retarget elsewhere, calls only | `RefcountGuard=1` | none (call) |
| rebase | `0x6819B0` LooseQuadTree_Reinsert (9) | shape | ts3native `[RouteGate] Sites=1` (count-only stub) | detour | `RouteGate Sites=1` | **mismatch -> SKIP** |
| rebase | `0x939104` id hash 0x409 buckets (14) | shape | Apex ObjectLookupIndex / ObjectIdMap at `0x939100` | entry jmp | Apex default on | **mismatch -> SKIP on every Apex run** [inferred: byte `0x939104` inside the entry jmp]; fixed on main: the check is at `0x93910C` now (§11 C1) |
| rebase | `0x939104` | shape | ts3native `[IdCache]` (8-byte prologue `0x939100`), `[Verify]` idLookup | detour | `IdCache Enabled=0`, `Verify=0` | none today |
| rebase | `0x7D98C0` RemoteCall_Dispatch (6) | shape | ts3native `[LotStream] SyncWait`, `[Verify]` remoteSync | detour | `LotStream Enabled=0`, `Verify=0` | none today |
| rebase | `0x836200` routing world global (6) | shape | ts3native `[RouteSnap] Mode=1` T4 body replacement | patch | `RouteSnap Mode=0` | none today |
| rebase | `0x935770`, `0x686A90`, `0x938B50` | shape | `[RouteToObjRO]` (+Tail), `[AutShadow]`, `[UnseenProbe]`, `[UnseenThrottle]` | calls only, no bytes | `RouteToObjRO=1`, `AutShadow=1` | none (calls) |
| W8192 | R7 `0x82A1D2..0x82A1DA` | patch | ts3native `[EaCrashFixes] PortalFlagRefs` (11 B at `0x82A1CF`) | patch (jmp to stub) | `PortalFlagRefs=1` | R7 stands down by design (reads ts3native.ini), R1-R6 go in [verified, main `world8192.cpp`] |
| P1 / loader A | `0xAC1130` scene add | logged entry, **called** by loader A `pub` | S3SS LotStreamingOpt object throttle | detour | S3SS on in our config | loader A's scene add runs through S3SS's throttle; see §4.4 |
| P1 / loader A | `0xAC1130` | as above | ts3native `[LotStream]`; Apex lot streaming group | detour / entry | `LotStream=0`; Apex group off | none today |
| P1 | `0x939420` destroy by id | logged entry | ts3native `[RouteGate] Sites=1` #4 | detour | on | P1 logs "(detoured)"; no refusal |
| rings | `0x742A50` save entry (6) | **hook** | ts3native `[SaveWrite]` call site `0x742A95` in the same function | call retarget | `SaveWrite Enabled=1` | no byte overlap (`0x742A95` is 0x45 past the hook); both run, rings first [verified docs/029 table] |
| rings | `0xAC3680` regen (10) | **hook** | ts3fixes `SeasonImposter` swaps `World.RegenImposter`, which ends in `0xAC3680` | managed swap upstream | ts3fixes switch | layered, not overlapping: a queued season regen of a paged lot is held and owed; see §4.5 |
| loader A | `0xD7F82C`, `0xD80C26`..`0xD811EB`, `0xD81CF5`, `0xD81D12` | shapes | ts3native `[RouteAsync] TaskServe` (`0xD7FA74`, `0xD7FB53`, `0xD7FE01`, `0xD800FC`), `[HostMapIterFix]` (`0xD814B6`, checks `0xD81499`-`0xD814BA`), `[Diag] TaskSeam` (`0xD80D14`), S3PP stage profiler (`0xD7F8B0`, `0xD7FC60`), S3SS GCFinalizeThrottle (`0xD81A1D`) | call retargets / detours / imm | `TaskServe=1`, `HostMapIterFix=1`, `TaskSeam=0`, S3PP on, S3SS on | **no byte overlap** with any of the 11 sites; same functions (see §4.2) |
| rings | other 11 sites, fog `0xC12E7E`/`0xC12E85`/`0xC1335F`/`0xC13386`, sky `0xC6D825`, imposter `0xAEB35A`/`0xAD9C00`, `0x784F74`, `0x11601E0` | shapes | none | - | - | clean |
| W8192 | R1-R6, 7 paint sites, `0x5FE380`, `0xFEFBCC` | patch / read | none | - | - | clean |
| freeze, OOP | none | - | - | - | - | clean |

Atlas vs Atlas native: no two Atlas builds write the same bytes [verified]. Rings and loader A both depend on
`0x742A50` (rings hooks it; loader A refuses saves through rings' `AtlasSaveBlock`), which is a designed hand-off.

### 2.2 C1: rebase SKIP under m1126b

`rebase.cpp` compares 47 shapes on its boot thread right after `atlas.asi` loads and SKIPs the whole build on any
mismatch (`SKIP shape N/M, first mismatch`) [verified, `Boot`]. Four of them are entries other modules detour with the
m1126b set: `0x4E16F0`, `0x4E17B0`, `0x6819B0` (ts3native, on) and `0x939104` (inside Apex's `0x939100` entry jmp). The
result also depends on load order: `atlas.asi` sorts before `ts3native.asi`, so a fast boot thread can pass the check and
then run its calls through the detours, which is harmless, while a slow one SKIPs [inferred]. The coordinator's
rebase review saw the SKIP.

Fix (rebase-p1): rebase only calls these four functions or reads data near them, it never patches them. Either
(a) accept `E9` (and `FF 25`) at the entry of `0x4E16F0`, `0x4E17B0`, `0x6819B0`, `0x939100` and check the bytes after
the longest known owner patch (8 bytes: compare `0x939108`.. for the 0x409 bucket constant at `0x93910D`), or (b) read
`ts3native.ini` `[RouteAsync] Enabled`, `[RouteGate] Enabled/Sites`, `[IdCache] Enabled`, `[Verify] Enabled` the way W8192
reads `PortalFlagRefs` (rebase already opens `ts3native.ini` for `[MonoThread] Mode`). (a) also covers Apex and module
order. Same rule for any later Atlas shape list: a callee entry is not a shape.

Separate gate, not a clash: rebase refuses while `[MonoThread] Mode != 0` ("mono-worker-on"), and m1126b ships
`MonoThread Enabled=1 Mode=1`; the s3 queue `atlas-rebase-p1-1126` sets `MonoThread.Mode=0` for its jobs [verified]. So
rebase cannot run on the shipped s3 set until the Mono worker gets a drain (rebase.cpp header).

### 2.3 Rebase vs ts3native position caches [inferred, low]

A rebase moves every object. ts3native caches keyed by world position (`[RouteCache]` negative plan cache,
`[HeightCache]`, `[FootprintIndex]`) are all `Enabled=0` in m1126b, so nothing is stale today. If one is switched on,
it needs a flush at the rebase gate (rebase could signal through the `[Rewind] Park` channel it already uses).

### 2.4 C4: the OOP gate covers only part of `atlas.asi`

oop-plugin moves `PhysicsRoot` and `World8192Install` into `AtlasPatchesApply()`, run once from `DllMain` or from the
store's worker after the gate (docs/025 §6.1) [verified, oop-plugin `atlas.cpp`]. Rings (`rings.cpp` Boot thread:
three hooks), rebase (Boot thread: internal calls) and freeze (internal calls) install on their own threads
regardless of `[PagedLots] Oop`. With Oop=1 and a failed gate, rings' hooks are still in. Fix at merge: each Boot
waits for `AtlasPatchesApply` (export an "applied" event, or have `AtlasPatchesApply` call `RingsInstall` /
`RebaseInstall`), so the gate is one switch for the whole module. Owner: oop-plugin (mechanism), rings-fog and
rebase-p1 (call it).

## 3. Managed swaps

### 3.1 C2: `SaveGame` / `SaveTravel` swapped twice

| Method | Atlas swaps | ts3fixes swaps |
|---|---|---|
| `LoadSaveManager.SaveGame(LoadSaveFileInfo, bool)` | loader-a `SaveBracket` (handlers: loader A order 10); frozen-sim `Freeze.ApplyHooks` directly | none |
| `LoadSaveManager.SaveTravel()` | same two | none |
| `OptionsModel.SaveGame(bool, bool, bool)` | none | `DisposeSpread` (master; s3 `atlas-oop` adds the `SaveGates` veto there) |
| `Autonomy.Update` | frozen-sim (`FzAutonomyHook`) | `UnseenThrottle` (master) |
| 20 other freeze targets (`Relationship.DecayAll`, `Household.Members.GetActorsOfType`, `EventListener.DoesEventApply`, `GameStates.PostTravelingFixUp`, `AlienUtils.AlienVisitationCallBack`, `ReportCardHelper.ReportCardArrives`, `Household.OneDayPassedUniversityUpdates`, `MaintenanceComponent.DoesActiveHouseholdHaveFirefighterWithJobOnLot`, `Passport.HouseholdSimDied`, `LifeEventRewards.ShowLoadingRewardsCallback`, 4 x `ImprovedProtestSituation`, 2 x `NpcParty`, 2 x `PromSituation`, `RomanceVisibilityState.DoReputationTracking`, `FutureDescendantService.BuildDescendantHouseholdSpecs`) | frozen-sim | none on master or any 1126 branch [verified, `git grep` of every `Patch(` / `Hook(` / `Swap` call in `mods/` on master and the four ts3fixes branches] |

Rings, rebase, region-files, caw-roads-b7 and oop-plugin swap nothing. `FreezeSwap.cs` is byte-identical on loader-a
and frozen-sim (blob `245b202`) and keeps one `sDone` list, so after both merge the second
`Patch(LoadSaveManager.SaveGame)` returns "patched twice": whichever of `SaveBracket.Register` and `Freeze.ApplyHooks` runs
second loses its save hook [verified, `FreezeSwap.Patch`]. `SaveBracket.cs` already names freeze as order 20.
Fix (frozen-sim): carry `SaveBracket.cs` (identical copy), replace the two `Hook(typeof(LoadSaveManager), ...)` lines with
`SaveBracket.Register("freeze", 20, pre, post)` where pre releases the holds and returns the token, post re-holds.

`Autonomy.Update`: FreezeSwap chains with a ts3fixes swap (its header comment), and the hook bodies compose (each
returns early for its own Sims; a held Sim is household, so UnseenThrottle never throttles it). The method yields
(s3 `swap-stack-audit.csv`: `Autonomy::Update > Motives::UpdateMotives`); FreezeSwap ports `StubDirect`, so saved
frames are handled the same way. Action: add the 23 Atlas rows to s3 `swap-stack-audit.csv` (or an Atlas copy) so
the next audit sees both mods.

### 3.2 ts3fixes `simdescindex` vs freeze `Hide` [inferred]

Freeze's `Hide` / `Unhide` take held Sims out of their household's description lists with raw `IList.RemoveAt` /
`Insert` for one call. `SimDescIndex` (s3 simdesc-index, default off) re-checks a hit at its slot and compares the
household count on every lookup, so a lookup inside a hidden call falls back to EA's walk and stays exact
[verified, header]. Open: `DescWriterScan` scans every non-EA assembly for adds to a member list and turns
`simdescindex` off for the session on a hit; the Atlas script dll may count as a hit. Check: run
`node tools/static/desc-writer-scan.ts` on the Atlas package before turning both on.

## 4. Shared state written by two features

| State | Writers | Clash | Fix |
|---|---|---|---|
| `lot+0xBA` (imposter dirty) | P1 `Imposter` (op 0/1/2 put back), loader A (held from begin, published at `pub`), rings save guard (0 during the native save for paged lots, 1 after) | C3 below | loader-a op 3 |
| script-host pending list `H+0xBD8` node `+0x20` | loader A only (park = 4) | ts3native reads or retargets nearby code, never the list (§4.2) | none |
| sky fog `sky+0x840` / `+0x850` | rings only; EA's own stores at `0xC12E7E/85` | none in either repo; Apex reads the D3D9 result | none |
| global alarm queue `AlarmManager.Global.mTimerQueue` | freeze (takes held timers off, puts back with rule R) | s3 `simresetalarms` mode 1 takes handles out of the owner index for one `OnReset` call; s3 `farhold` skips per-lot managers only | none; freeze drops a timer EA cancelled while held, so a reset of a held Sim is safe [inferred] |
| aging list `AgingManager.mAgingStates` | freeze (off while held, hourly re-check) | ts3fixes `DeadRefs` removes states of gone descriptions only; a held Sim is not gone | none |
| save refusal | rings `g_block[4]` (p1-damaged, p1-pageout-open, loadA, harness-test) at `0x742A50`; ts3fixes `SaveGates` veto in `OptionsModel.SaveGame` (Atlas OOP); rebase `g_damaged` (not wired) | C6; two layers is fine: `SaveGates` refuses before EA's flag is set, the guard refuses inside the native save | add source 4 `rebase-damaged` |

### 4.1 C3: loader A page-in leaves the lot "paged" in rings

After the trial merge, `pagedlots.cpp` `Imposter` returns at `if (op == 3)` (loader A) before rings' line
`AtlasPagedLot(lotId, lot, op == 1)` [verified, merged file]. The lot stays in `g_paged`: `RegenStub` keeps holding its
imposter rebuild, `SaveEntry` zeroes its `lot+0xBA` in every save, and the owed rebuild is never recorded. Fix: call
`AtlasPagedLot(lotId, lot, 0)` before the op 3 return.

### 4.2 Loader A and the ts3native script-host patches

None of loader A's 11 shapes is touched by any other module (§2.1). m1126b turns on `[RouteAsync] TaskServe` (RunTask
call sites) and `[HostMapIterFix]` (an erase call inside `ProcessTaskState 0xD80BC0`, the function whose state switch
skips parked nodes). Different bytes, same loop: the loader A queue should run on m1126b as it is (it does: it pins
`ts3native.ini.m1126b`), so no extra arm is needed.

### 4.3 C6: rebase damage

`Rebase.cs` refuses its own next run when `RebaseNative.Damaged() != 0` ("do not save"), but nothing blocks a player
save. Rings' guard is the place: extend `kSrc` to `{ "p1-damaged", "p1-pageout-open", "loadA", "harness-test",
"rebase-damaged" }` and call `AtlasSaveBlock(4, ...)` where `g_damaged` is set.

### 4.4 Loader A `pub` through S3SS's object throttle [inferred]

S3SS LotStreamingOpt detours `0xAC1130` (on in our config). Loader A's `pub` step calls `0xAC1130` and then counts the
lot as published. If S3SS defers part of the object adds, the lot is published with objects still pending; that is
EA's own state under S3SS, so no corruption, but loader A's "pub ms" includes only the first slice. Note for docs/023
§9; no code change.

### 4.5 Rings regen hold and ts3fixes `SeasonImposter`

`SeasonImposter` queues `World.RegenImposter` calls and replays them through `0xAC3680`; rings holds a regen of a paged
lot and owes it. Composes as designed (docs/029 names `SeasonImposter`). No change.

## 5. Versions, build files, ini

### 5.1 Textual conflicts (sequential trial merge, order of §9)

| File | Branches | Kind | Resolution |
|---|---|---|---|
| `native/atlas/atlas.cpp` | rings-fog (`0.2.2-rings`), rebase-p1 (`0.2.2-rebase1`), oop-plugin (`AtlasPatchesApply`) | version line twice; oop restructures `DllMain` | take oop's structure, one version line per §5.2 |
| `native/atlas/build.cmd` | rings-fog `rings.cpp`, frozen-sim `freeze.cpp`, rebase-p1 `rebase.cpp`, oop-plugin `oop.cpp` + page-core hash + `ATLAS_OUT` | each rewrote the one `cl` line | one `cl` line: `atlas.cpp pagedlots.cpp world8192.cpp rings.cpp freeze.cpp rebase.cpp oop.cpp` with oop's `/DATLAS_PAGECORE_HASH=%PCH%` and header |
| `native/atlas/atlas.ini` | loader-a `[PagedLots] LoaderA, BudgetMs, Verbose`; rings-fog `[PagedLots] SaveGuard` + `[Rings]`; oop-plugin `[PagedLots] Oop, OopVerbose`; frozen-sim `[Regions]`; rebase-p1 `[Rebase]` | all append after `[PagedLots] FarM` | union; no key is defined twice. `[PagedLots] Verbose` (loader A) and `[Rings] Verbose` / `[Regions] Verbose` / `[Rebase] Verbose` are different sections. Rings also reads `[Rings] D1Rings`, which no ini lists: add it with its default |
| `mods/atlas/src/PagedLots.cs` | loader-a, rings-fog, frozen-sim, rebase-p1, oop-plugin | each adds a boot or quit line | union |
| `native/atlas/pagedlots.cpp` | loader-a, rings-fog, oop-plugin | merges clean, but C3 is a semantic conflict | §4.1 |
| `PLAN.md`, `docs/index.md` | all docs branches | appends | union |

Exports (`AtlasLoaderASelfCheck`, `AtlasSelfCheckRings`, `AtlasRebaseSelfCheck`, `AtlasCawSelfCheck` in the CAW dll)
and internal calls (`Atlas.Native::LoadA*` 7, `Atlas.Native::Oop*` 4, `Atlas.RingsNative::*` 14,
`Atlas.RebaseNative::*` 5, `Atlas.FreezeNative::*` 2) have no duplicate names [verified]. `Atlas.Native` becomes a
`partial` class on oop-plugin; loader-a adds to the same class: keep `partial`.

### 5.2 Versioning scheme (proposal)

Today: main `0.2.1-w8192`; loader-a, frozen-sim, oop-plugin keep `0.2.1-w8192` (they changed native code without a
bump); rings `0.2.2-rings`; rebase `0.2.2-rebase1`. s3 queues read back `0.2.1-w8192` (8192), `0.2.2-rings`,
`0.2.2-rebase1`.

- `ATLAS_VERSION` = `0.<minor>.<patch>` with no feature tag. Atlas main bumps `<patch>` once per merged native branch,
  in merge order; the merge window starts `0.3.0`.
- Each feature keeps its own integer, already in the code: `P1_VERSION`, `kLaVersion`, `RINGS_VERSION`, `RB_VERSION`,
  `FZ_VERSION`, `OOP_CLIENT_VERSION`, `kAtlasOopPluginVersion`, W8192 site set. The start line prints all of them:
  `atlas 0.3.4 p1=2 loadA=4 rings=1 rebase=1 fz=1 oop=1 w8192=1`.
- A feature branch builds as `0.<minor>.<patch>-<branch-tag>` (as now) and never reuses a released number; it takes its
  final number at merge.
- s3 queues read back the feature integer they test (`rings=1`) plus `atlas 0\.3\.\d+`, and pin the `extraAsi`
  sha256 for the exact build. Then a merge of another feature does not break a queue's read-back, and the sha pin
  still tells builds apart.

## 6. Doc numbers, claim ids, ledger, registry, repros, saves

| Item | Finding | Action |
|---|---|---|
| Atlas doc 028 | C5: main has `028-ea-hide-fog-mechanisms.md`; caw-roads-b7 adds `028-caw-roads-b7.md` with claims V-028-1..4, I-028-1..3 (main uses C-028-1..5 only) | caw-roads-b7: rename to `032-caw-roads-b7.md`, claims V-032-* / I-032-*, update `docs/028` references in `world8192.cpp`, `cawb7.cpp`, `tools/caw/*`, PLAN, index |
| Atlas docs 029-031 | 029 rings-fog, 030 main (gap register), 031 this doc | none |
| Atlas claim ids | new: loader-a V-023-17..20, I-023-13..14; frozen-sim I-022-35..36; rings C-029-1..6; caw V-028-* (see above). Main max V-023=16, I-023=12, I-022=34 | no duplicates |
| s3 docs | 354 farsim, 357 sim-reset, 358 farlight, 359 simdesc, 362 heapcores; master has 350-353, 355, 356, 360, 361 | no duplicates |
| s3 ledger | §623 farsim, §626 sim-reset, §627 farlight, §628 simdesc, §632 heapcores; master has 620-622, 624, 625, 629-631, 633 | no duplicates; text conflicts only (appends) |
| s3 fixes slots | farsim 1780-1827 + 1898, sim-reset 1828-1833, farlight 1834-1897, simdesc 1899-1922 | no overlap; each branch rewrote the "next free" row: after all four, next free is **1923** |
| s3 native counters | heapcores v227 (block 6894), next v228 | only one native branch |
| reservations | every number above is in `docs/data/registry-reservations.json`, but only in the **uncommitted** working copy of the main checkout (+231 lines); committed master stops at `ledger-623` | commit the reservations file with the first merge, or a later merge loses them |
| s3 `builds.json` | five branches append the same `ts3native.ini.m1126b` row (same sha) | keep one |
| s3 `repros.json` | new ids: p0 6, p1 1, 8192 2, loader-a 1 (+updates), rings 1, frozen 3, rebase-p1 1, oop (P0's 6 + its own), farsim 1, farlight 5, sim-reset 1 new + 1 changed (`service-leave-reset`). P0's 6 are carried by rings, frozen, oop | no id duplicates beyond the carried P0 rows; the rings / frozen diffs (-1905 / -2373 lines) are append-position churn, not deletions (no master entry removed or changed). Resolve every conflict as a JSON union by id |
| save names | Repro-atlas-p1-1126, Repro-atlas-loader-a(-mid)-1126, Repro-atlas-rings-paged-1126, Repro-atlas-rings-refused-1126, Repro-FrozenSim-1126, FarLight-SR | all distinct; none saves over a Baseline save |
| staged files | Atlas queues stage `atlas.asi` in their own folders: `game-copy/atlas/` (P0, carried by rings / frozen / oop), `atlas-p1/`, `atlas-w8192/`, `atlas-loader-a/`, `atlas-rings/`, `atlas-frozen/`; mod sets `game-copy/mod-sets/atlas-*` | no path shared by two features; the shared `game-copy/atlas/atlas.asi` pin is P0's sha `5a321125..` in all three copies |
| s3 `PatchHandlers.cs`, `Fixes.cs`, `CheckLiveMap.cs`, `Instantiator.cs`, `build-fixes.ts`, `proven-fixes.txt`, `selftest-all.ts` | simdesc, sim-reset, farsim, farlight each add lines | union; `PatchHandlers.cs` conflicts in 3 merges |

## 7. Leak rule: every held structure in the Atlas builds

Rule (s3 memory "no leaks in new builds"): drop on destroy, reset on world quit, size counter.

| Build | Structure | Drop on destroy | Reset on quit | Size counter | Verdict |
|---|---|---|---|---|---|
| rings | `g_paged[16]` paged lots | no: a destroyed lot stays until quit (checked by vtable + id at use) | yes (`IcQuit`) | `paged=` in summary | **partial: no overflow counter, the 17th lot is silently unguarded** |
| rings | `g_owed[16]` owed regens | taken by `RegenOwed` | yes | none | **violation: silent drop when full, no counter** |
| rings | `g_block[4][160]` save-block reasons | n/a | **no** | logged on change | **violation: a block can outlive its world** |
| rings | `g_d0`, `g_build`, `g_dropped` id sets (grow x2) | rebuilt every commit | `g_dropped` cleared at quit; `g_build` per begin | `d0` via `Count(100)` | complies (no counter for `g_dropped`) |
| rings | viewers `g_vx/g_vz` | per tick | per tick | overflow flag | complies |
| rings | `Rings.cs` `sClouds` | removed with the cloud set | `CloudsClear` at quit, only if rings ran | `Count` | complies |
| loader A | `la.nodes`, `la.byAddr` | per run | `LoadAAbort` from `PagedLots.WorldQuit` | `lac` counters, status | complies |
| loader A | `g_laCodes[32]` log limiter | n/a | session | suppressed count | complies (bounded) |
| P1 (main, inherited by all) | `PagedLots.sStatics` (live static object -> token, strong refs) | no | **no** (built once, `WorldQuit` does not clear it) | **none** | **violation, pre-existing on main** |
| P1 | `sBefore`, `sQueued` | per page | yes | none | partial (no counter) |
| freeze | `sHeld` (per held Sim: timers, aging state, field snapshots) | **no** hook for a held Sim that dies or is deleted; `HourlyCheck` still dereferences `h.Desc` | yes (ids moved to `sReholdAfterLoad`) | `held` in Status | **violation: no drop on destroy** |
| freeze | `sReholdAfterLoad` | dropped at the next load (refused if gone) | **kept across quit on purpose** (in-session reload) | none | partial: needs a counter and a note in the rule's exceptions |
| freeze | `sLinkCache` (object -> id, strong refs) | no; cleared on every hold / release / quit | yes | **none** | partial: add a size counter; refs to destroyed objects live until the next hold change |
| freeze | `sLinkFields`, `sWalkFields`, `sRows*` per type | n/a (types) | no | none | complies (bounded by types) |
| SaveBracket | `sEntries` handlers | n/a | static by design | logged | complies |
| FreezeSwap | `sDone` | n/a | process lifetime by design | none | complies |
| rebase | `g_snap`, `g_r` buffers | per run (freed at run end and before the next) | no quit hook, freed at the next run | none | partial: add a quit free and a counter |
| OOP client | `g_vj[16]` verify jobs | ring, overwritten | no | none | complies (bounded) |
| OOP plugin (x64, Apex host) | `g_cache` (lot, gen) entries | bytes LRU-capped at 256 MB; entries erased only on `Release` / `Forget`, which `oop.cpp` never sends | **no** | `cacheMb` only | **violation: entry count unbounded per session, no quit reset, no entry counter** |
| OOP plugin | `g_seen` rate-limit map | n/a | no | `suppressed` | partial: unbounded by key count |
| OOP plugin | `g_live` ids | replaced by `LiveIds(0)` | not sent | size returned | partial |
| W8192, atlas.cpp, CAW-B7 | fixed site tables | n/a | n/a | counters thread | complies |
| region-files | tool only (`tools/world-regions.ts`) | n/a | n/a | n/a | out of scope |

Violations to fix before ON: rings `g_owed` / `g_block` / `g_paged` overflow (rings-fog), `PagedLots.sStatics` (main;
whoever merges P1 work next), freeze drop-on-destroy (frozen-sim: hook `SimDescription.Dispose` or check
`h.Desc.IsValid` in `HourlyCheck` and release), OOP `g_cache` entries (oop-plugin: send `Forget` for dropped lots and at
world quit, count entries).

## 8. Merge-order dependencies

- s3 `atlas-p0-load` first among the Atlas queues: `extraAsi` (queue.ts, `extra-asi.ts`), `turbo-compat.ts` Bin
  states and docs/TESTING.md live only there. p1-probe, 8192, loader-a and rebase-p1 queues use `extraAsi` without
  carrying it (C9).
- s3 `atlas-oop` brings ts3fixes `SaveGates.cs` and the `DisposeSpread` call; Atlas Oop's save gate needs it (C10).
  It also builds a new ts3fixes package, so it goes before the s3 feature branches' package rebuild or with it.
- Atlas rings-fog before loader-a: loader A links `AtlasSaveBlock` through `/alternatename` to a logging no-op until
  rings is in [verified]. Merging loader A first is safe but its save drain then refuses nothing.
- Atlas loader-a before frozen-sim: `SaveBracket.cs` (C2).
- Atlas oop-plugin last among native branches: its `AtlasPatchesApply` should absorb the other installers (C4).
- caw-roads-b7 before rings-fog only for doc numbering (C5); code is independent (CAW process).
- s3 queues pin `atlas.asi` sha256 per branch build; after each Atlas merge, rebuild and repin the queues that test
  merged features, read-backs per §5.2.

## 9. Recommended merge order

Atlas (main):
1. `region-files` (tool and docs only; `docs/index.md` union).
2. `caw-roads-b7` after renumbering its doc to 032 (C5).
3. `rings-fog` after C7 (rings `g_block` / overflow), version per §5.2.
4. `loader-a` with C3 (op 3 `AtlasPagedLot`).
5. `frozen-sim` after C2 (SaveBracket order 20) and its leak fix.
6. `rebase-p1` after C1 (shapes) and C6 (save-guard source 4).
7. `oop-plugin` with C4 (one gate for all installers) and its cache fix.

s3 (master), conflicts by trial merge in this order:
1. `cleanup-keep-probe-out`, `nonsim-lot-push-delta`, `m2a-lotpool` (clean).
2. `native-simthread-heapcores` (51, builds.json, index).
3. `simdesc-index`, `sim-reset-alarms`, `farsim-shadow`, `farlight-farhold` (PLAN, 51, builds.json, registry, index,
   `PatchHandlers.cs`, `swap-stack-audit.csv`, repros.json: unions).
4. `atlas-p0-load` (PLAN, repros.json), then `atlas-p1-probe` (clean), `atlas-8192-patches`, `atlas-rings-fog`,
   `atlas-loader-a`, `atlas-frozen-sim`, `atlas-rebase-p1`, `atlas-oop` (PLAN and repros.json unions only).

Commit `docs/data/registry-reservations.json` from the main checkout with the first s3 merge (§6).

## 10. Not checked

- No disassembly: the Apex `0x939100` entry-jmp length is taken from docs/68 and apex-hooks.csv, not read.
- No game run of any combination; every runtime claim above is [inferred] unless marked.
- s3 branches' own swap lists were checked against the 23 freeze targets and the save methods only, not against each
  other (the s3 merger's `swap-stack-audit.csv` check covers that).
- `DescWriterScan` on the Atlas package (§3.2) not run.

## 11. Merge window result (2026-11-26, Atlas main)

Merged with `git merge --no-ff`, in this order, each built (`atlas.asi`, `atlas.package`) and self-checked before the
commit: `region-files` (4f30773) 0.3.1, `caw-roads-b7` (92213f7) 0.3.2, `rings-fog` (3ab8815) 0.3.3, `loader-a`
(bb30a7a) 0.3.4, `frozen-sim` (9110abc) 0.3.5, then SaveBracket v2 and the leak fixes, then `rebase-p1` (70247f2)
0.3.6. Not merged: `oop-plugin` (C4, OOP cache leak still open). Start line of the merged build:
`atlas 0.3.6 p1=2 loadA=4 w8192=1 rings=2 fz=1 rebase=2` (§5.2 scheme; W8192 got its site-set integer 1).

| # | State on main | How |
|---|---|---|
| C1 | fixed | rebase-p1 accepts an `E9` entry jump into ts3native with the bytes after it unchanged (self-check cases). The id-hash check moved from `0x939104` to `0x93910C` (`57 BF 09 04 00 00 F7 F7`, past the first three instructions that end at `0x939108`), so Apex's ObjectLookupIndex entry jmp at `0x939100` no longer meets any checked byte: Apex's entry chain writes 5 bytes (`kJmpLen = 5`, prologue copy at most 8, `framework/entry_chain.cpp`) [verified, Apex source and `rebase.cpp` `kShape`]. A jump into another module at a checked entry (none today) still SKIPs |
| C2 | fixed | frozen-sim registers `SaveBracket` order 20; one `FreezeSwap.cs` (frozen-sim's, with the 4 header lines), one `SaveBracket.cs` |
| C3 | fixed | `Imposter` op 3 calls `AtlasPagedLot(lotId, lot, 0)` before it returns; the lot-gone and foreign-lot exits do the same for op 3 |
| C4 | open | waits for oop-plugin |
| C5 | fixed | doc 032, claims V-032 / I-032 (on the branch) |
| C6 | fixed | save-guard source 5 `rebase-damaged` (`kSources` 6, source 4 was already `paged-list-full`); plus the managed gate `rebase` (below) |
| C7 | fixed | on the branch before merge: blocks cleared at world start and quit, a full paged list blocks saves (source 4) |
| C8 | fixed | `ATLAS_VERSION 0.3.n` + feature integers on the start line; s3 queues still read back the branch tags (re-pin open) |
| C9, C10 | s3 side | not part of this merge |

Text conflicts: `atlas.cpp` (version line), `build.cmd` (one `cl` line, sources `atlas pagedlots world8192 rings freeze
rebase`), `atlas.ini` (union; `[PagedLots] Verbose` is loader A's, `[Rings]`, `[Regions]`, `[Rebase]` keep their own),
`PagedLots.cs` (union of the load / quit handlers, each in its own try), `pagedlots.cpp` (P1_VERSION 2 + C3),
`FreezeSwap.cs` (add/add), `docs/index.md` and `PLAN.md` (unions). Both `/alternatename` fallbacks for `AtlasSaveBlock`
(loader A, rebase) are removed: the module now links only with rings' real symbol. Claim ids: rebase's I-022-35 / 36
(§8.8.10) clashed with freeze's (§11.4) and are now I-022-37 / 38.

**SaveBracket v2.** `SaveBracket.RegisterGate(name, order, GateHandler)`, `GateHandler(string kind, LoadSaveFileInfo info,
bool travelling) -> uint` (a delegate type: the game's mscorlib has no 4-argument `Func`). All gates run by order
before any Pre handler; on `save` the first nonzero code is returned as EA's result (no Pre, no EA body, no Post); on
`travel-save` a nonzero code logs `atlas:save travel-unrefusable` and the save runs; a throwing gate logs and allows.
Code: `SaveBracket.kRefuseCode` = 4281420. Static check [verified, decompiled Sims3GameplaySystems]: the only caller of
`LoadSaveManager.SaveGame` is `OptionsModel.SaveGame`, which shows `SaveGameFailErrorCode` with the number for every code
but 6, 7, 8 and returns false without setting `GameStates.LoadFileName` or the save metadata; `GameStates` assigns the
`SaveTravel` result and never reads it. Gates: `rings` (order 10, `[PagedLots] SaveGuard` live, native `Gate` /
`BlockSource`), `rebase` (order 20, sticky `Damaged()`); each owner shows its notification. `0x742A50` stays as the
backstop and logs `atlas:saveguard backstop-refused`. `SaveBracket.Status()`: both swaps, gates and handlers in run
order, refused / travel-unrefusable / gate-error counters. Offline check `node tools/selftest/savebracket/run.ts`
(17 checks); rings self-check adds 2 gate checks (41).

**Leak table (§7) after the merge.** `PagedLots.sStatics` dropped at world quit (size logged), status line reports
`statics` and `before`; freeze drops the hold of a disposed description and releases a dead held Sim in the hourly
check (counters `gone dropped`, `died released`), status reports the `sReholdAfterLoad` size (kept across quit on
purpose) next to the link cache size it already had; rings' three rows were fixed on the branch (C7); rebase frees its
buffers at world quit with a leak-check line (branch). Open: OOP `g_cache` / `g_seen` (not merged), P1 `sBefore` /
`sQueued` have no separate counter beyond the status line.

Self-checks of the merged build: P1 30/30, W8192 212/212, loader A 20/20, rings 41/41, rebase 195/195, freeze 440/440,
savebracket 17/17, caw-b7 (self-check, build, rundll32 check), world-empty, world-pack, world-stitch (+ split, repair,
check), lot-census, caw-run, caw-setup. No game run. Staged: s3 `game-copy/atlas-main/atlas.asi` and
`game-copy/mod-sets/atlas-main/` (package + `set.json` sha256).

### 11.1 Wave 2 (2026-11-26, Atlas main)

Merged with `git merge --no-ff` on top of `ce7c648` (always-on `Atlas.AtlasNative::Log`), each built (`atlas.asi`,
`atlas.package`, x64 `atlas-oop.dll`) and self-checked before the commit: `oop-plugin` (8d164be) 0.3.7 as 7e45a0a,
`seed-sims` (0171723) 0.3.8 as 9b5ea24. Not merged (in progress): `rebase-p2`, `born-paged`, `stream-reader`.
Start line of the merged build: `atlas 0.3.8 p1=2 loadA=4 w8192=1 rings=2 fz=1 rebase=2 oop=1 seed=1`.

| # | State on main | How |
|---|---|---|
| C4 | fixed | patch registry (`AtlasPatchRegister`, `AtlasStartBoot`, docs/025 §6.1): physics root, W8192, rings, freeze, rebase, loader A and now seed. `[PagedLots] Oop=0` releases it in `DllMain` (unchanged behaviour); `Oop=1` holds every install until the store arms on the sim thread, or never on a stand-down [verified: rundll32 start lines `patches: release of n installs`, `patches: seed installed (released)`] |
| C10 | fixed (Atlas side) | `Oop.cs` registers its own SaveBracket gate "oop" order 30; no ts3fixes `SaveGates` dependency |

Text conflicts: `atlas.cpp` (oop: both sides added code after `SceneQuadTree`, kept both; the merge dropped the closing
brace of `AtlasNativeBoot`, restored; seed: version line and start line, `oop=%d seed=%d`), `build.cmd` (one `cl` line
with the page-core hash, sources `atlas pagedlots world8192 rings freeze rebase oop seedsims`), `PagedLots.cs`
(Instantiator: `Oop.Report(false)`, then `SeedSims.Boot()`). `atlas.ini` merged clean (`[PagedLots] Oop, OopVerbose`;
`[Regions] SeedSims`).

Merge fixes:
- **Seed behind the install gate.** `seedsims.cpp` registers 7 internal calls (`Atlas.SeedNative::*`, only with
  `[Regions] SeedSims=1`) from a static starter; it now goes through `AtlasPatchRegister("seed", ...)` like rings,
  freeze and rebase. `SeedSims` reads its switch at world load finished, after `Oop.Report(true)` released the
  registry at world load start; after a stand-down its first call throws and it stays off. Seed patches no code or data.
- **`Atlas.AtlasNative::Log` stays outside the registry** (log only; the save bracket and the store's own gate must log
  a stand-down). Comment in `atlas.cpp`.
- **`Oop.cs` logs through `AtlasNative.Say`**, not `PagedLots.Say`: `Native.Log` is registered only with
  `[PagedLots] Probe=1`, so the gate's D6, refusal and stand-down lines were lost with Probe off.

SaveBracket orders on main: gates 10 rings, 20 rebase, 30 oop; handlers 10 loader A, 20 freeze, 40 seed (Post only).
Internal calls: `Atlas.AtlasNative::Log` 1 (always, own line), P1 24 (`Probe=1`, count on its line), OOP 5
(`Oop=1`, `script calls registered: OopGate, OopState, OopSaveOk, OopStatus, OopWorldQuit`), seed 7
(`SeedSims=1`, `7 internal calls registered`). No name is registered twice.

Leak table (§7) after wave 2: OOP plugin `g_cache` gets `Forget` all at world quit (`oop.cpp`, "world quit: the
store's cache was cleared") and an entry counter (`cachePages`); a `Forget` per dropped lot is still not sent (LRU cap
256 MB bounds the bytes). Plugin `g_seen` stays unbounded by key count (partial, as before). Seed: one file buffer
(64 KB, static) and no per-Sim state in native code.

Self-checks of the merged build (after each merge): P1 30/30, W8192 212/212, loader A 20/20, rings 41/41, rebase
195/195, savebracket 17/17, freeze 440/440, seedsims 53333/53333 (after seed), store unit 67/67, round trip 9 modes
(Apex PR #158 at 2d0907a6), atlas-oop-install, world-empty, world-pack, world-stitch, lot-census, caw-run, caw-setup,
caw-b7. No game run. Staged: s3 `game-copy/atlas-main2/` (`atlas.asi` sha256 `b96ef1a4...`, `atlas-oop.dll`
`488a3333...`) and `game-copy/mod-sets/atlas-main2/` (`atlas.package` `5780848d...`, `set.json`). `game-copy/atlas-main`
(0.3.6) is unchanged; s3 queues still pin it or the branch builds (re-pin open).

### 11.2 0.3.9 on main (2026-11-26)

Leak follow-up of §11.1 and the D8 bug of docs/039 §1.2: the store client sends `Release` after the drop of a verified
lot and `Forget` when it is live again or its page verified bad (counters and a world-quit size line); the plugin's
rate-limit map is cleared at world quit and capped at 64 keys; D8 tests "first world load of the process" instead of
the routing world pointer, which is set from app init on (docs/025 §9.6). Leak table: OOP plugin `g_cache` complies
(per-lot Release / Forget, quit reset, `cachePages`), `g_seen` complies (closed key set, quit reset, cap). Start line
`atlas 0.3.9 p1=2 loadA=4 w8192=1 rings=2 fz=1 rebase=2 oop=1 seed=1`. Staged: s3 `game-copy/atlas-main3/` and
`game-copy/mod-sets/atlas-main3/`.

### 11.3 Physics tree rebuild at the gate (2026-11-26, still 0.3.9)

Rodney chose a rebuild at the gate over a DllMain write (docs/039 §8.5, merged from `research/hard-stops-oop-1126`).
`native/atlas/physrebuild.cpp`, switch `[WorldSize] PhysicsRebuild` (default 0). `PhysicsRoot` calls it only when the
tree is already built, the switch is 1 and the registry was released on the sim thread (`Oop=1`, world load start);
otherwise, and when the rebuild is refused, it logs `SKIP tree already built` with the reason. Checks before any write:
link stamp and image size, 21 code sites (reset `0x681A70`, insert `0x6818F0`, drop count, entry `+0x48`, ret sizes,
tree ctor vtable and inline levels, realm offsets, dispatcher, thread id, frame counter), sim thread, tree vtable
`0xFEFB8C`, root 4096, level vector inline with 11 levels, route worker park state and Mono worker idle (read only).
Body: `[tree+0x1C] = [tree+0x18]`, `0x681A70(tree, R)`, `0x6818F0` for every realm shape not in the tree. It runs as a
remote call on the main thread (`0x7D98C0`, async, our own call object as in rebase.cpp) while the sim thread waits;
main frame frozen 200 ms with the job not taken = the sim thread runs it [inferred, as rebase]; no taker in 5 s =
refused, nothing written. Log line `physics rebuild: root 4096 -> 8192 on <thread> ...: shapes N, in the tree A before,
B after; inserted I, rejected J, past 4096 m re-inserted K; drops, levels`. A shape that was in the tree and is lost,
or levels != 11, rolls back to the old root with exactly the old set (verified, logged). Self-check
`rundll32 atlas.asi,AtlasSelfCheckPhysics` on fake memory: 14 PASS. The start line did not change (still 0.3.9): the
queues tell this build from 7c27eee by sha256. Staged: s3 `game-copy/atlas-main4/` and `game-copy/mod-sets/atlas-main4/`.
Game proof: T4 in s3 queue `atlas-oop-1126` (G-442, G-447).

## 12. Internal calls never registered in the game: the domain offset (2026-11-26, 0.3.10)

**Symptom.** s3 job `atlas-main-smoke-1126` / `atlas-main-smoke-on-sv` (0.3.6, Probe=1) crashed twice at its first
`reflect_call Atlas.PagedLots.Start(["inspect"])`: `C0000005` at EIP 0, called from the Mono runtime (`0xE526C4`).
`atlas.log` ends after `p1 self-check: PASS`; `paged lots: probe on` never appears. No Atlas internal call was ever
registered in any game run so far (no `probe on`, `internal calls registered`, `script calls registered` or
`atlas:log native on` line in any captured `atlas.log`).

**Cause (verified, V-031-1..3).**
- V-031-1 (crash dump, `ApexRadiance_Crash.dmp` of run 1432): the P1 boot thread (start `atlas.asi+0x1CF0` = `Boot`,
  frame `sub esp, 0x228`) is alive at the crash, in `NtDelayExecution` with 0x364 bytes of stack: it was still sleeping
  in the domain wait ~105 s after start, long after the world loaded.
- V-031-2 (capstone, Steam 1.67): `[0x11EE514]` is the host object H (stored at `0xD7F360`); `[0x11D4BBC]` = H+8 (stored
  at `0xD7F37E` after the host's init returned true). `MonoScriptHost_Init 0xD7E560` (vtable `0x108B690` slot 4, the
  vtable the ctor writes at H+8) runs with `this` = H+8 (it passes `[esi-8]` = H as the host) and writes
  `mono_interp_init`'s domain to `[this+0xAC4]` at `0xD7E616`; `0xD710A0` (`mono_array_new` caller through
  `[0x11D4BBC]`) reads it there. So the domain is **H+0xACC**. Nothing in TS3W.exe writes H+0xAC4 (= interface+0xABC):
  every Atlas wait (`pagedlots.cpp`, `oop.cpp`, `rebase.cpp`, `rings.cpp`, `freeze.cpp`, `seedsims.cpp` and the
  always-on `AtlasNative::Log` of `atlas.cpp`) read H+0xAC4 and could never end. docs/104 of sims3-modernization calls
  the interface "host"; the offset was copied onto H.
- V-031-3 (dump + s3 off runs): on TS3's Mono the **first** call of an unregistered internal call throws
  `MissingMethodException` (the Probe=0 smoke runs survived `PollTask.Start`'s `Native.Version()` at world load), the
  **second** jumps to address 0. Run 1432: `PollTask.Start` at world load (threw, caught), then `PagedLots.Start` ->
  `Native.Version()` -> EIP 0. Every "try the call, catch, retry later" probe in the script half was a crash on its
  second call (PollTask/Rings/Rebase start at the second world load, `WorldQuit`, `Freeze.BootLate`, `AtlasNative.Say`).

Not the cause: Apex's loader (the wait itself is correct code, verified in the 0.3.6 disassembly; `atlas.asi` loaded at
`0x6AC00000`, its thread ran), the assembly name (`AtlasMod`, class `Atlas.Native` matches the registered names), a
loader-lock deadlock (the thread sleeps, it does not wait on a lock), the extraAsi order.

**Fix (0.3.10).** `atlas_icall.h` / `atlas.cpp` `AtlasIcallsAdd(group, who, calls, n)`: the one wait and registration
path for all seven groups. 5 ms poll on `[[0x11EE514]+0xACC]`, a line `atlas:icalls <who> waiting <s> s: host ..., domain
[host+0xACC] = 0` every 10 s, `atlas:icalls <who> SKIP no script domain in 600 s ...` at the timeout, then
`mono_add_internal_call` for the group under one lock and the group's flag bit, line `atlas:icalls <who>: <n> registered
<ms> ms after start of wait (domain 0x...), group <g> flag set`. The first group also registers
`Atlas.AtlasNative::Registered(group)`. Script half: `AtlasNative.Has(group)` calls `Registered` the first time inside a
catch, once per process (missing = every group off, never called again), then asks the group's flag; every entry point
that used to probe by calling (`PollTask.Start`, `PagedLots.Start` / `Run` / `Say` / `WorldQuit` / save drain, `Oop`,
`RebaseTask`, `Rebase.Start` / `Say` / `State`, `RingsTask.Start`, `Rings.Say` / `Leftovers`, `Freeze.Boot` / `Say`,
`SeedSims.On` / `Say`, `AtlasNative.Say`) asks `Has` first. Probe work without the flag returns or throws
`p1: RESULT REFUSED <why>` (and logs it through `AtlasNative.Say` when that group is there) instead of crashing.
Groups: 1 log, 2 p1, 3 oop, 4 freeze, 5 rebase, 6 rings, 7 seed. Self-checks unchanged and PASS (p1 30, loader A 20,
W8192 212, rings 41, rebase 195, physics 14; script self-tests freeze 202, savebracket 17, seedsims 53333). Not proven in
the game yet: one smoke-on run (s3 queue `atlas-main-smoke-1126`, which now waits for `paged lots: probe on` before its
first `reflect_call`). Staged: s3 `game-copy/atlas-main5/` and `game-copy/mod-sets/atlas-main5/`.

**Harness flags (same day, still 0.3.10).** `AtlasNative.Groups()` answers `probe` (Registered exists) and one flag per
group (`log`, `p1`, `oop`, `freeze`, `rebase`, `rings`, `seed`); `PagedLots.State()` carries `native` (= p1). Every s3
Atlas job polls its feature's flag before its first `reflect_call` that reaches native code (s3 queues repinned to
`game-copy/atlas-main5/`). Asking is safe from the first second: `Has` never calls a group that is not registered.

**Version clash.** `feature/born-paged-1126` also calls itself 0.3.10. Main took 0.3.10 for this fix, so the born-paged
merge renumbers to 0.3.11 (its start line, queue version regexes and regex cases with it).

**Per-method guard check (2026-11-27, G-686).** A missing internal call also crashes when the group is simply not registered (switches off): EA P1 page-in died at EIP 0 in `RingsNative.RegenOwed` with rings off. `tools/icall-guard-check.ts` (run by `tools/build-mod.ts`) now accepts a call only when its own method asks `Has(group)` (or `Missing(group)` with a return / throw on non-null) before it, or every caller of the method is proven guarded the same way, or the method is an instance method of a class only made behind `Has`. The old per-file rule (a feature file that asked `Has` anywhere covered all of it) is gone. Shortcut: methods match by name, so the proof is stricter than a call graph, never looser.

## 13. Born paged on main (2026-11-26, 0.3.11)

Merged `feature/born-paged-1126` (22326b2, docs/036) with `git merge --no-ff` on `d0be788` as c70cceb. Rodney's rule:
relax for all saves (any save may hold skipped far lots as empty lots, contents in Atlas page files; household, active
and near lots are never skipped, unknown scope counts as household; no Atlas data in `.sims3`). Start line
`atlas 0.3.11 p1=2 loadA=4 w8192=1 rings=2 fz=1 rebase=2 oop=1 seed=1 born=2` (the branch called itself 0.3.10, §12).

Text conflicts: `atlas.cpp` (the `g_verBorn` extern; version line bumped to 0.3.11), `pagedlots.cpp` (Boot: main's
`AtlasIcallsAdd` against the branch's direct `mono_add_internal_call` loop), `PLAN.md`, `docs/index.md` (unions).

Merge fixes:
- **Group 8 `born`.** The 10 `Atlas.Native::Born*` calls are their own group (`kIcGroupBorn`, `AtlasNative.kBorn`),
  registered through `AtlasIcallsAdd` right after the P1 group, with `Probe=1` whatever `BornPaged` says (`born mark`
  writes the skip list from an off run; `BornCount` is -1 while off). P1 keeps its 24 calls and its `probe on` line.
  Log line `atlas:icalls born: 10 registered ...`. `AtlasNative.Groups()` answers `born`.
- **`Born.cs` asks `Has(kBorn)`** before every native call: `Count()`, `WorldQuit` (called from `PagedLots.WorldQuit`
  without a P1 check) and the `born` command (`p1: RESULT REFUSED born: <why>`).
- SaveBracket orders on main: gates 10 rings, 20 rebase, 30 oop, 35 born; handlers 10 loader A, 20 freeze, 35 born,
  40 seed. Frozen park (not merged yet) takes gate 5 and handler 15. Save-guard source 6 `born-partial` (`kSources` 7).

Self-checks of the merged build: P1 30/30, physics 14/14, loader A 20/20, born 22/22, rings 41/41, rebase 195/195,
W8192 212/212 (rundll32 on the merged `atlas.asi`); script build PASS; freeze 440/440, savebracket 17/17, seedsims
53333/53333; world-empty, world-pack, world-stitch, lot-census, atlas-oop-install, caw-run, caw-setup, caw-b7. Not rerun:
store unit and round trip (`atlas-oop` and `oop.cpp` unchanged; they need an Apex PR #158 checkout). No game run. Staged:
s3 `game-copy/atlas-main6/` (`atlas.asi` sha256 `65cea354...`, `atlas-oop.dll` `db70f9aa...` = atlas-main5) and
`game-copy/mod-sets/atlas-main6/` (`atlas.package` `19490a39...`); s3 queue `atlas-born-paged-1126` repinned to it.

## 14. Own script stream reader and constructor census on main (2026-11-27, 0.3.12)

Merged `feature/stream-reader-1126` (b840469, docs/035 §1-8, with its rule-review fixes) as f3d9348, then
`feature/ctor-census-1126` (769fbbe, built on it, docs/035 §9-10) as b2992a5, each with `git merge --no-ff` in a
temporary worktree on 88a440c; main fast-forwarded. Start line `atlas 0.3.12 p1=2 loadA=4 w8192=1 rings=2 fz=1 rebase=2
oop=1 seed=1 born=2` (the reader has no field of its own; its start line is `atlas:reader start ... sr 2`).

Text conflicts: `pagedlots.cpp` (Boot: the branch's direct `mono_add_internal_call` loop against main's `AtlasIcallsAdd`;
both `#include`s of `born.inl` and `streamreader.inl`; `LoaderAInstall` also runs `StreamReaderInit`), `PagedLots.cs`
(born and reader declarations; `WorldQuit` keeps main's `Has(kP1)` guard plus the branch's `OwnReader.End`),
`docs/index.md` (the ctor-census branch's docs/035 line).

Merge fixes:
- **Group 9 `reader`.** `OwnReader`, `LoadAState`, `ScriptStream` and `ClassInited` are their own group
  (`kIcGroupReader`, `AtlasNative.kReader`), registered through `AtlasIcallsAdd` after P1 and born with `Probe=1`
  whatever `OwnReader` says (`OwnReader(5)` stays 0 until loader A's install read the switches). P1 keeps its 24 calls
  and its `probe on` line. Log line `atlas:icalls reader: 4 registered ...`. `AtlasNative.Groups()` answers `reader`.
- **`ReaderGame.cs` asks `Has(kReader)`** in `Install`, `Tick`, `End` and `Inited` (the `ClassInited` callback, -1 =
  unknown without the group). The branch's `Install` probed by calling `OwnReader(5)` inside a catch and retried at
  startup-app and world-load start: the second-call crash of §12 on any build without the calls.

Self-checks of the merged build (b2992a5): P1 30/30, physics 14/14, loader A 20/20, born 22/22, reader 13/13, rings
41/41, rebase 195/195, W8192 212/212 (rundll32 on the merged `atlas.asi`, `/W4 /WX`); script build PASS; freeze
440/440, savebracket 17/17, seedsims 53333/53333; `stream-reader-check` 76/76 (synthetic), `ctor-census` 11/11
(self-test); world-empty, world-pack, world-stitch, lot-census, atlas-oop-install, caw-run, caw-setup, caw-b7. Not
rerun: recorded-save stream checks (`--save`), store unit and round trip (`atlas-oop` unchanged). No game run. Staged:
s3 `game-copy/atlas-main7/` (`atlas.asi` sha256 `048d509e...`, `atlas-oop.dll` `db70f9aa...` = atlas-main6) and
`game-copy/mod-sets/atlas-main7/` (`atlas.package` `cfbca586...`); s3 queue `atlas-ctor-rules-1126` (branch
`feature/atlas-ctor-rules-1126` c9fb368b7) repinned to it: version regex `0\.3\.12`, `atlas:icalls reader` required,
`atlas:icalls ... SKIP` forbidden, and the repro waits for the `p1` and `reader` flags instead of `OwnReader.sLines`.
Dry-run 5/5. The older s3 queue `atlas-stream-reader-1126` is not repinned.

## 15. Frozen park on main (2026-11-27, 0.3.13)

Merged `feature/frozen-park-1126` (979186e, docs/042: frozen park G-202, RG-3 placement file G-203, travel-save damage
guard; freeze native 3, park `0.3.0-pk3`) with `git merge --no-ff` in a temporary worktree on 5f19c26 as 726514d; main
fast-forwarded. Start line `atlas 0.3.13 p1=2 loadA=4 w8192=1 rings=2 fz=3 rebase=2 oop=1 seed=1 born=2`.

Text conflicts: `atlas_icall.h` and `AtlasNative.cs` only (the branch's placement group took 8).

Merge fixes:
- **Group 10 `place`.** Born holds 8 and the reader 9 on main, so the four `Atlas.ParkNative::Place*` calls are group
  10 (`kIcGroupPlace`, `AtlasNative.kPlace`); `Placement.Boot` already asks `Has(kPlace)` and every placement call runs
  behind it. Log line `atlas:icalls place: 4 registered ..., group 10 flag set`; `AtlasNative.Groups()` answers
  `place`. docs/042 §6 and the index line say group 10.
- **SaveBracket orders** (code unchanged, comment completed): gates park 5, rings 10, rebase 20, oop 30, born 35;
  handlers loader A 10, park 15, freeze 20, born 35, seed 40.

Self-checks of the merged build (726514d): P1 30/30, physics 14/14, loader A 20/20, born 22/22, reader 13/13, rings
41/41, rebase 195/195, W8192 212/212 (rundll32, `/W4 /WX`); script build PASS; freeze 444/444, park 64/64, savebracket
18/18, seedsims 53333/53333; `stream-reader-check` 76/76, `ctor-census` 11/11; world-empty, world-pack, world-stitch,
lot-census, atlas-oop-install, caw-run, caw-setup, caw-b7. No game run. Staged: s3 `game-copy/atlas-main8/`
(`atlas.asi` sha256 `4f715d40...`, `atlas-oop.dll` `db70f9aa...` = atlas-main7) and `game-copy/mod-sets/atlas-main8/`
(`atlas.package` `a067380d...`); s3 queue `atlas-frozen-park-1126` (branch `feature/atlas-park-queues-1126` 2bb86f309)
repinned to it: version regex `0\.3\.13 ... fz=3 ... born=`, place line group 10, `atlas:icalls freeze` required,
`atlas:icalls ... SKIP` forbidden, every Atlas repro waits for the `freeze` (and `place`) flags. Dry-run 8/8.

Branches that now need a rebase onto main (trial `git merge-tree` against 726514d; groups 8 born, 9 reader, 10 place
are taken, the next new group is 11; the next version is 0.3.14):
- `feature/far-desc-store-1126` (fe0f0c1, on d0be788, 0.3.10): text conflicts in `atlas_icall.h`, `AtlasNative.cs`,
  `atlas.cpp`, `PLAN.md`, `docs/index.md`; its group 8 `FarDesc` must become 11; start-line field `fd=`. SaveBracket
  gate `fd` 40, handler `fd` 50 (free).
- `feature/terrain-tile-pager-1126` (ea298d1, on d0be788, 0.3.10): conflicts in `atlas.cpp` (version and start-line
  fields `tiles=`, `paint=` against main's `born=`) and `docs/index.md`; no internal calls.
- `feature/rebase-p3-1126` (2051e8e) and `feature/rebase-r7-1126` (7eaeb51, contains P3), both on 88a440c (0.3.11):
  only `PLAN.md` conflicts, but both still call themselves 0.3.11 and need a new version; SaveBracket gate `rebase` 20
  (as main) plus a new handler `rebase` 30 (free on main: handlers 10, 15, 20, 35, 40).
- `feature/caw-region-path-1126` (31ed9ec, on d0be788): `PLAN.md` and `docs/index.md` only; no native or script
  overlap.

## 16. Merge window 2026-11-27 (0.3.13 to 0.3.16)

Five merges, one at a time, each with `git merge --no-ff` (or a commit) in the temporary worktree `ba-merge-1127` on
main, built and self-checked before main was fast-forwarded. No game run.

### 16.1 Shared readable check (still 0.3.13)

Merged `bugfix/readable-multi-region-1127` (7c25f8e) on 953ffc8 as 1c901ce, no conflicts: `native/atlas/atlas_mem.h`
`AtlasReadable` walks every region a range spans; the nine file-local `Readable` helpers forward to it. No version bump
(the start line still says 0.3.13; queues tell it from atlas-main8 by sha256). Self-checks: P1 30/30, physics 14/14,
loader A 20/20, born 22/22, reader 13/13, rings 41/41, rebase 195/195, W8192 212/212 (rundll32, `/W4 /WX`), readable
9/9; script build PASS (package byte-identical to atlas-main8); freeze 444/444, park 64/64, savebracket 18/18, seedsims
53333/53333; `stream-reader-check` 76/76, `ctor-census` 11/11; world-empty, world-pack, world-stitch, lot-census,
atlas-oop-install, caw-run, caw-setup, caw-b7. Staged: s3 `game-copy/atlas-main9/` (`atlas.asi` `3d6545bf...`,
`atlas-oop.dll` `db70f9aa...` = atlas-main8) and `game-copy/mod-sets/atlas-main9/` (`atlas.package` `a067380d...` =
atlas-main8).

### 16.2 Startup race: boots wait for registration complete (still 0.3.13)

**Problem (static review, not seen in a log yet).** A script boot asked `AtlasNative.Has(group)` once and took "no flag"
as off for the session, but the flag can still be on its way: atlas.asi registers each group on its own boot thread
once the script domain exists, P1 runs its self-check first, and with `[PagedLots] Oop=1` the held boots (freeze,
place, rebase, rings, seed) start only at the registry's release at world load start. `Freeze.Boot` and
`OwnReader.Install` gave up after world-load-started; `SeedSims.On` latched `sState = -1` before it asked; the
placement group is set after the freeze flag on the same thread, so `Park.Boot` could see freeze without place; and the
one probe of `Registered` latched every group off if it came before the log group's thread. With Oop=1 the reader also
asked at world-load-started before `Oop.Report(true)` had installed loader A, so `OwnReader(5)` was still 0.

**Fix.** Native (`atlas.cpp`, `atlas_icall.h`): every thread that can register internal calls starts through
`AtlasIcBoot` (DllMain's log boot, the P1 and OOP starters, every `AtlasStartBoot`), which counts it before it starts
and uncounts it when it returns. `Registered(0)` answers the Ready bits: bit 0 = no counted boot runs (log, p1, born,
reader, oop are final), bit 1 = bit 0 and the registry released every held install or stood down (all groups final).
Line `atlas:icalls ready <bits>: groups 0x....` each time the count drops to 0. `Registered` is registered under eight
names (`Registered`, `Registered1`..`Registered7`), so the script half can probe again (one name per try, one try a
second) when it asked before atlas.asi registered: a missing internal call may be tried only once per method (§12).

Script (`AtlasNative.cs`, new `ReadyCore.cs`): `AtlasNative.Decided(who, group, retry)` is true once the group's flag is
set or the bit it needs is set (held groups need bit 1); otherwise the boot returns, the waiter is logged
(`atlas:ready <who> waiting for group g (native ready b, probe p)`) and `retry` runs later: at startup-app and
world-load-started (`AtlasNative.Pump`), and in the world on a task (`ReadyTask`, every 10 ticks) until no boot waits.
In the world a group still undecided 120 s after world load finished times out (`atlas:ready <who> TIMEOUT ...: off
this session`); there is no timeout in the menus. Each waiter ends with `atlas:ready <who> group g decided after n s at
<where>: registered | off (<why>)`. Boots behind it: `Freeze.Boot` (freeze and place), `OwnReader.Install`,
`PollTask.Start` (p1 and born), `RingsTask.Start`, `RebaseTask.Start`, `SeedSims.On` (latches only after it is
decided), `Oop.Report`. `OwnReader.Install("world-load-started")` now runs after `Oop.Report(true)`. Late boots stay
safe: `FreezeSwap.Patch` refuses an already compiled method. `AtlasNative.Groups()` adds `ready` and `waiting`.

Checks: `rundll32 atlas.asi,AtlasSelfCheckReady` 12/12 (bit table, three counted threads: not ready while they run,
bit 0 once they returned); `node tools/selftest/ready/run.ts` 62/62 (group to bit, held table, probe pacing and cap,
timeout only in a world, TickCount wrap). All other self-checks as §16.1, PASS. Start line unchanged (0.3.13): queues
tell this build by sha256. Staged: s3 `game-copy/atlas-main10/` (`atlas.asi` `f7bc229d...`, `atlas-oop.dll`
`db70f9aa...` = atlas-main8) and `game-copy/mod-sets/atlas-main10/` (`atlas.package` `64629489...`). Not proven in the
game: an Oop=1 job should show `atlas:ready freeze waiting` at tuning time and `decided ... registered` at world load.

### 16.3 Terrain tile, paint and height pagers on main (0.3.14)

Merged `feature/terrain-tile-pager-1126` (e23bae3, docs/044 TP-1..TP-6, TP-5 heights with the `HeightShapeGuard` EA
fix; region store protocol 4, plugin version 3) on 02a535f as 0af2099, no conflicts (the branch was already on 953ffc8
and called itself 0.3.14). No internal-call group: the pagers install through the patch registry, so with `Oop=1` they
run at the release, which the Ready bit 1 now reports. Start line `atlas 0.3.14 p1=2 loadA=4 w8192=1 rings=2 fz=3
rebase=2 oop=3 seed=1 born=2 tiles=1 paint=1 heights=1`.

Self-checks of the merged build: everything of §16.2 PASS (rundll32 P1 30, physics 14, loader A 20, born 22, reader 13,
rings 41, rebase 195, W8192 212, ready 12; readable 9; freeze 444, park 64, savebracket 18, seedsims 53333, ready 62;
stream reader 76, ctor census 11; world and CAW tools), plus `atlas-oop.dll` built (x64, `/W4 /WX`), store unit 99/99,
`test-tiles` 24/24, `test-paint` 24/24, `test-heights` 96/96, terrainopt oracle 108/108 bit-identical, paint oracle
800/800, heights oracle 1000/1000 (EA bytes in Unicorn on the game copy). Not run: the Apex-host round trip (`run.ps1`
needs an Apex PR #158 checkout; none on this machine). Staged: s3 `game-copy/atlas-main11/` (`atlas.asi` `225ae6f1...`,
`atlas-oop.dll` `d33367ec...`, protocol 4) and `game-copy/mod-sets/atlas-main11/` (`atlas.package` `64629489...` =
atlas-main10). s3 queue `atlas-tile-pager-1126` (branch `feature/atlas-tile-pager-queue-1126` 7c617b6d5) repinned to
it: pins of asi, mod set and plugin, logRequire `atlas:icalls ready 3`, and repro `atlas-tp-strip-8192` waits for `log`,
`oop` and ready >= 1 at the menu and for ready 3 and waiting 0 after the world load. Dry-run 7/7.

### 16.4 Rebase P2, P3, R-7, FindClosest reset and the G-519 fix on main (0.3.15)

Merged `feature/rebase-r7-1126` (b3f498e, contains P3 2051e8e; docs/022 §8.8.11-§8.8.13) as bfdb738. Text conflict in
`PLAN.md` only (the branch's next-task items renumbered 4g-4i after main's 4f). SaveBracket: the handler "rebase" (window
sidecar after the save, Post only) is accepted at order 30. Final orders, now also in the SaveBracket.cs comment: gates
park 5, rings 10, rebase 20, oop 30, born 35; handlers loader A 10, park 15, freeze 20, rebase 30, born 35, seed 40. The
§16.2 `Decided` wait in `RebaseTask.Start` survived the merge unchanged.

Then merged `feature/lr-fc-invalidate-1127` (cddec77, 40e5bd1) as 05a0e61. `rebase.cpp` conflicted with R-7, so cddec77
was ported by hand onto the R-7 file: `FcInvalidate` / `FcAfterMove` on W = [routing world + 0x960] (W getter 0x829C00),
switch `[Rebase] FindClosestReset=0`, result line. `tools/seam-band.ts` (ring rule, self-check 13) and docs/046 §4.6 came
in clean; `docs/index.md` and `atlas.ini` conflicts kept both sides (`FindClosestReset` stays in `[Rebase]`, before
`[Terrain]`). docs/046 §4.7 (the G-519 source) is on `research/long-route-planner-1126` and is not merged here.

**G-519 fixed in the same merge (docs/030 row added).** The rebase Rt pass rotated R's chunk table without redoing what W
derives from it. Now, after every move of R's table (pass Rt, also when the seam scan refuses, and the rollback's copy),
inside the routing lock world+0x918 with the sim thread parked at the rebase gate, `RouteRedo` runs:
1. EA's closed-list init `0x6735C0` (H-1): `add ecx, 4; jmp 0x673500`, `ret 8`, called as EA's W init does at 0x6540E9
   (ecx = W+0x18; R = [W+0x10], G = [W+0x14]) [verified, capstone on Steam 1.67];
2. the W+0xC0 footprint hash emptied as EA's W reset 0x657EA0 does it: swap with the empty bucket array 0x114C900 (count
   1, size 0, load 1.0 from 0x107A538, growth 2.0 from 0xF98A58, next resize 0), then the old nodes freed by 0x657650
   (thiscall, buckets, count; ret 8) and the old bucket array by 0x4E3F70 when count > 1 [verified].
Nothing is done (logged, counted) when [W+0x10] is not this R. No switch: without it a one-way slide or LR-3 leaves stale
per-index tables. 15 new shape sites (91 sites plus the chunk constant: 92 checks), `RB_VERSION` 6, Atlas 0.3.15. Result
line `G-519: n closed-list rebuilds with footprint-hash clears, m skipped`. Left: in-game proof on a one-way slide (T-L2 /
T-L3).

Self-checks of 05a0e61: rundll32 P1 30, physics 14, loader A 20, born 22, reader 13, rings 41, **rebase 360** (R-7 branch 349; new:
FindClosest marks and open-list cap, redo once per move, other R refused, lock refused, W+0xC0
swap values), W8192 212, ready 12; readable 9; freeze 444, park 64, savebracket 18, seedsims 53333, ready 62, rebasewalk
27; stream reader 76, ctor census 11; world and CAW tools OK; seam-band 13; atlas-oop.dll, store unit 99/99, tiles 24,
paint 24, heights 96, terrainopt oracle 108/108, paint oracle 800/800, heights oracle 1000/1000. Native `/W4 /WX` clean.
Staged: s3 `game-copy/atlas-main12/` (`atlas.asi` `72344842...`, `atlas-oop.dll` `d33367ec...` = atlas-main11, no
atlas-oop change) and `game-copy/mod-sets/atlas-main12/` (`atlas.package` `6c8dff14...`). s3 queues repinned to it, each
with start line 0.3.15 rebase=6, `version 6, shape 92/92`, `atlas:icalls ready 3`, the G-519 Rt line on round-trip jobs,
`G-519: SKIP` forbidden, and the repro Groups waits extended to ready 3 and waiting 0: `atlas-rebase-p3-1126` (branch
`feature/atlas-rebase-p3-1126` 17d727629, dry run 4/4) and `atlas-rebase-r7-1126` (branch `feature/atlas-rebase-r7-1126`
c2f2f678b, dry run 2/2).

### 16.5 CAW 8192 m creator path tools (still 0.3.15)

Merged `feature/caw-region-path-1126` (31ed9ec, docs/047 CW-1, CW-2, CW-6) as 357acb9: the B7 `UndoLimit` switch (off;
the CAW patch DLL calls itself `0.3.0-caw-b7`) with the 4096 m undo memory jobs, `tools/caw/region-chain.ts`,
`world-regions.ts` creator rules and the creator guide. It touches neither `native/atlas` nor `mods/atlas`, so no Atlas
version change (no 0.3.16). Text conflicts only, both sides kept: `PLAN.md` (hand-merged: the CW item after main's
items, plus one line for this merge window), docs/030 (G-510..G-518 beside G-493..G-506 and G-519; no number clash),
`docs/index.md` (the 047 line).

Self-checks of 357acb9: every check of §16.4 PASS with the same counts; region-chain OK; world-stitch split, repair and
check OK; caw-run, caw-setup, caw-b7 OK; the caw-b7 DLL builds clean. Staged s3 `game-copy/atlas-main13/` (`atlas.asi`
`1a849c26...`: same Atlas source as atlas-main12, only the build time differs; `atlas-oop.dll` `d33367ec...`) and
`game-copy/mod-sets/atlas-main13/` (`atlas.package` `6c8dff14...` = atlas-main12). No s3 queue needs a repin for it: the
P3 and R-7 queues stay on atlas-main12, the tile-pager queue on atlas-main11.

Not merged in this window: `feature/far-desc-store-1126` and `feature/far-desc-host-1127` (still being built),
`research/long-route-planner-1126` (docs/046 §4.7, the G-519 source).

### 16.6 Rebase R-8 / R-9 and UH-1..8 on main (0.3.16)

Merged in a worktree off main `f424c6a`: `feature/rebase-terrain-slide-1127` (R-8 terrain tables, R-9 entered strip,
tip `7174381`, clean), then `feature/rebase-unmapped-holders-1127` (UH-1..8 and the window-restore census, tip
`507e3c0`).

Conflicts, all resolved by keeping both sides:
- `native/atlas/rebase.cpp`: `RB_VERSION` (8 against 7, now 9), the globals, the includes, the RouteApply hooks (R-8
  `TtGrid`, then `UhApply`), the rollback (`TtGridUndo`, then `UhUndo`), the self-check includes and calls, and the
  world-quit counters. In `Unmapped()` an entry leaves the list when R-8 maps it (0, 6 with `TerrainSlide`) or UH covers
  it; the R-9 strip and inferred-slot lines and the UH rest lines follow.
- `native/atlas/atlas.ini`: the R-8 / R-9 switches, then the UH switches.
- `docs/index.md` (both clauses on the 022 line) and `docs/022`: R-8 / R-9 keep §8.8.14..§8.8.16.

Renumbered: the UH section was §8.8.16 on its branch and is now **§8.8.17**. Every reference in rebase-uh.inl,
rebase-uh-check.inl, rebase.cpp, atlas.ini, docs/022, docs/030 and docs/index.md was updated. No gap or claim id
collided: R-8 / R-9 use up to V-022-87 / I-022-61 and no G-6xx row; UH uses G-600..G-613, V-022-100..112 and
I-022-70..75.

`RB_VERSION` 9, Atlas 0.3.16.

Checks of the merge (rundll32): rebase 495, P1 30, physics 14, W8192 212, rings 41, ready 12, loader A 20, born 22,
reader 13. Readable 9. Node: freeze 444, park 64, ready 62, rebasewalk 27, savebracket 18, seedsims 53333. Native
`/W4 /WX` clean. `atlas.package` built. atlas-oop and the pager oracles are unchanged by both branches and were not
rerun. Nothing ran in the game.

s3 queues: `atlas-rebase-strip-compare-1127` and `atlas-rebase-strip-build-1127` keep their pins (the test chain is
running). They need a repin to a staged 0.3.16 set once that chain ends: same R-9 code, plus the UH switches (all off)
and `RB_VERSION` 9 in the start line.

### 16.7 The atlas-main18 merge wave (0.3.18)

Merged in the worktree branch `release/atlas-main18-1127` off main `34e43b6`, then main fast-forwarded. Merge commits
(first parent), in order:

| merge | branch tip |
|---|---|
| f47e01f | `bugfix/atlas-p0-findings-1127` 052bc73 (clean) |
| 311e638 | `bugfix/atlas-review-main-1127` 35e18a0 (Atlas 0.3.17, rebase 11) |
| 575cbc9 | `feature/rebase-window-restore-1127` ac6784e (rebase 10 on its branch) |
| 1fc99a9 | `feature/rebase-gap-sweep-1127` b9a50ef |
| 315d064 | `feature/predictive-streaming-1127` c898020 (holds `research/predictive-streaming-1127` 6582b14; its copy of f424c6a merged without a change) |
| 7a480b2 | `feature/far-desc-store-1126` c55c2b2 (holds the host branch up to 1d0a5f9 and its tile-pager merge) |
| b4eefb1, b66c097 | `feature/far-desc-host-1127` 41c1d3a, then tip 2305ebc |
| 30ea1a5 | `feature/long-route-build-1127` 0812fa2 (holds 080680f) |
| 1db09a6 | `feature/caw-window-objects-1127` 9db6d89 (holds 273502d) |
| 9c24733 | `feature/seed-sims-p2-p4-1127` 4ac7a64 |
| 4404ab7 | `research/multi-window-1127` 19230db |
| 6cde75d, 874744c | `feature/rebase-gap-sweep2-1127` 9274f61, then tip 240e4b2 |
| 428c5e3, 539149b | `feature/rebase-pond-surface-1127` 928ec11, then its rewritten tip 2fd3075 (ours strategy: same content) |

Order change: the far-desc store went in before the far-desc host tip, because the store branch already carries the
host branch and its resolution against the tile pager (plugin, unit test, build.cmd); merging the host branch first
would have redone those conflicts against an older base.

**F1, the window identity (review-main and window-restore both fixed it).** Review-main's version survives:
`WindowSave(op, key, ticks, witness)` writes the pending `<key>.rebase.jsonl.new` line at the gate (op 0), commits it in
Post (op 1) or drops it (op 2); `WindowCheck(key, ticks, witness)` adopts a pending line only when it names the loaded
save. Window-restore's hooks moved into those bodies: op 1 calls `WrMapSave` (key = the guid half of the place key,
since H1 knows only the guid), and `WindowCheck` calls `WrKeyCheck` when the shifts agree. Both hand their place key,
ticks and witness to `WrIdentity` (rebase-wr.inl), so there is one identity path; the branch's icall `WindowIdentity`
(`IcWindowIdentity`, `Rebase.cs Identity()`) is gone. The sidecar line keeps the test-plant shift (`WrShiftOut`). A
crash between EA's save and Post adopts the pending line but leaves the older map, whose identity then differs: the
load is marked damaged (safe). Rebase internal calls: 12 on the window-restore branch, 11 here.

Other code conflicts:
- `Born.cs`: review-main's world-quit epoch (F17) and the predictor hooks combined (Reactive before the page-in, the
  epoch check on the reactive and the speculative page-in, the hurry recheck before the F17 break).
- `atlas_oop.h`: ops 19-27 (far desc) then 28-33 (long route) under review-main's registry, `kAoLastOp = kAoLrGet`,
  protocol 6, plugin version 5; both `static_assert`s compile. Internal-call groups: far desc 11, stream 12, long route
  13 (`atlas_icall.h`, `AtlasNative.cs`; `Groups()` reports `fd` and `stream`).
- `atlas.cpp`: start line gains `fd=%d lr=%d`; `build.cmd` builds `fardesc.cpp longroute.cpp`; `plugin.cpp` starts both
  the fd and the long-route worker; `unit.cpp` keeps both store tests.
- `FarDesc.cs`: the host branch's counted quit replaces main's plain `Quit()` call (one quit). `FarDescCore.cs`: both
  counter lists.
- `Rebase.cs`: `HouseholdScope` stays the shared `Scope.HouseholdExempt` (a superset of the long-route branch's body),
  made internal for `LongRoute.cs`.
- `SaveBracket.cs`: the F9 throw rule plus the seed gate at order 40 in the header comment.
- `rebase.cpp`: the check includes and calls of window restore, gap sweep and pond surface all kept.

Renumbered ids:
- far-desc host tip: its rows G-486..G-492 (the tile pager's numbers in docs/044) dropped for the store's G-520..G-526
  copies of the same gaps; its docs/045 "8.3 Review fixes on the host store branch" is §8.4 (G-650..G-653 point there).
- long route: G-520..G-524 (046 §4.8) -> **G-532..G-536**.
- CAW window: G-520..G-524 (047 §8.3) -> **G-537..G-541**.
- seed P2-P4: G-525..G-531 (048) -> **G-542..G-548**.
- pond surface: its new G-627 (pond x / z shorts past 8191 m) -> **G-656** (the branch's rewritten tip chose the same).
- No clash: p0 G-614 / G-615, window restore G-616..G-626 (already renumbered on its branch), gap sweep G-627..G-629,
  review G-630..G-639, predictive G-640..G-649, far desc G-650..G-653, long route G-654 / G-655, multi-window
  G-560..G-584. Claims V-022-113..124 / I-022-76..83 (window restore, pond) and V-022-130..150 / I-022-90..94 (gap
  sweeps) do not overlap. The gap-sweep merge had left stale G-612 / G-613 rows (dropped); the G-519..G-656 rows are
  sorted by id. PLAN next-task 4j of the far-desc store is 4m.

Versions: Atlas **0.3.18**, `RB_VERSION` **12** (window restore 10 + review fixes 11 + gap sweeps + pond surface), born
**4** (review's 3 plus the predictor hooks), seed 2 (its branch), fd 2, lr 1, oop client 3; oop protocol 6, plugin 5.
Start line: `atlas 0.3.18 p1=2 loadA=4 w8192=1 rings=2 fz=3 rebase=12 oop=3 seed=2 born=4 tiles=1 paint=1 heights=1
fd=2 lr=1`. Rebase `version 12, shape 92/92, 11 internal calls registered`; window restore `sites 23/23` (18 plus the
five pond sites); gap sweep 25 sites over its seven switches; internal calls: far desc 15, long route 3, stream 6,
born 10, seed 7.

Self-checks of the merged tree, all PASS: atlas.asi and atlas-oop.dll `/W4 /WX` clean (page core 0x8185382E both),
atlas.package built; rundll32 P1 30, physics 14, loader A 20, born 30, reader 13, rings 41, **rebase 653** (main 495 +
review, window restore, gap sweep 51, pond), W8192 218, ready 12, scene box 13; node freeze 444, park 65, ready 62,
rebasewalk 27, savebracket 24, seedsims 54572, predict 57, fardesc 142 (pin rules PASS), predict-replay `--check` PASS;
readable 9; far-desc `store.cmd` 35, `fd.ps1` (atlas-oop unit 153, host client 42); test-tiles 24, test-paint 24,
test-heights 96, test-predict 26, test-longroute 102; terrainopt oracle 108/108, paint oracle 800/800, heights oracle
1000/1000; pagecore-hash, ctor-census, seam-band 13, lr-cut 31, world-objects, looks-pool, world-pack, strip-pack,
fx-message-scan, world-stitch window OK. Not run: the atlas-oop Apex-host round trip (`run.ps1`, needs the fork).
Nothing ran in the game.

Staged (s3): `game-copy/atlas-main18-1127/` (`atlas.asi` `8e16f75a...`, `atlas-oop.dll` `08f6bb06...`) and
`game-copy/mod-sets/atlas-main18-1127/` (`atlas.package` `770dd710...`).

For s3 (not done here): every queue moved to these sets needs the read-backs above; the StripProve guard needs `[Kit]
Release=1` in release and player-kit `atlas.ini` files, and nothing sets it yet.

### 16.8 The atlas-main20 merge wave (0.3.20)

Merged in the worktree branch `release/atlas-main20-1127` off main `1b90439` (0.3.20-pre: config probe, P1 task start,
D2), then main fast-forwarded. Merge commits (first parent), in order:

| merge | branch tip |
|---|---|
| 1c7ce73 | `feature/rebase-pond-surface-1127` b91a407 (G-625 / G-626 already in 0.3.18; new: G-656 pond range gate, G-680 `SeaWindow`, G-681 `SeaRange`, G-682 `SeaLocal`) |
| 255c7a5 | `bugfix/lot-seam-1127` ff79817 (holds `research/lot-seam-1127` bbcd07e; G-661 `LotCornerAny`, G-662 `[Rebase] LotCells`, G-663 world-empty, G-666 `[PagedLots] LotRect`, audit lines) |
| a8b0908 | `feature/houseboat-hb012-1127` 842dc7a (HB-0 `ShownPos`, HB-1 `HullGuard`, HB-2 `StripCheck`, HB-4 `FarDock` + resume; group 14) |
| f660096 | `research/houseboat-crossing-1127` cc40fc9 (same patch as 6bd83be inside the houseboat branch; ours kept, no change) |

The three feature branches were cut from 0.3.19 (`91f004e`). Conflicts and how each was resolved:
- `docs/030` (all three merges): rows only. Main's G-657 (D2) kept; the pond branch's closed G-656 replaces main's
  open row and the lot-seam branch's stale open copy; G-661..G-666, G-670..G-679 and G-680..G-682 slotted in, rows
  sorted by id.
- `tools/world-empty.ts` (lot seam): `pondWarnings` / `seaWarnings` (pond branch) and `lotRules` (G-663) both kept;
  the self-check blocks merged clean. `world-empty --self-check` OK.
- `mods/atlas/src/PagedLots.cs` (houseboat): main's P1 task-start rewrite (one `Step` per handler through
  `ReadyCore.Guard`) wins; the branch's two plain handlers became `Step("load" / "quit", "houseboat", ...)` after the
  task starts. `HouseboatGuard` is not in the `StartWatch` fallback list: it is the world-load log line plus the
  `FarDock` start, not a task, and its guards read their switches when called. If another mod cuts load finished,
  the `atlas:houseboat ...` line and FarDock are missing in that world (FarDock is default off). The
  `HouseboatGuard.Near` calls in the paging tests merged clean next to the lot-seam `Dist` change.
- `PLAN.md`, `docs/index.md`: both sides kept; the lot-seam branch's older copy of main's 4g line dropped; 057 before
  058 in the index.
- Code merged clean otherwise: `rebase.cpp` (sea boot, `LotCells`, lot footprint line), `rebase-strip*.inl`,
  `atlas.ini` (`[Rebase]` sea and `LotCells` keys, `[PagedLots] LotRect`, `[Houseboat]`), `build.cmd` (houseboat.cpp).

Renumbered ids: none. G-656 (pond, already moved in §16.7), G-657 (D2, main), G-661..G-666 (lot seam), G-670..G-679
(houseboat), G-680..G-682 (sea) do not overlap. Docs 057 and 058 are new numbers. Claim ids V-022-125 / I-022-84,
V-022-151..153 / I-022-95..97 (pond, sea), V-057-* / I-057-*, I-058-* are per-doc and do not clash.

Internal-call groups: far desc 11, stream 12, long route 13, **houseboat 14** (`atlas_icall.h`, `AtlasNative.cs`).
Internal calls per table: P1 **25** (`Atlas.Native::LotRect` added), born 10, reader 4, stream 6, rebase 11
(no new call; `LotCells` is slot 9 of the existing switch read), houseboat 7, far desc 15, long route 3, seed 7.

Versions: Atlas **0.3.20**, `RB_VERSION` **13** (one bump for the sea, pond-range and lot-seam rebase changes), houseboat
native 2 (script `0.1.0-hb1`, FarDock `0.1.0-hb4`), born 4, seed 2, fd 2, lr 1, oop client 3; oop protocol 6, plugin 5.
Start line: `atlas 0.3.20 p1=2 loadA=4 w8192=1 rings=2 fz=3 rebase=13 oop=3 seed=2 born=4 tiles=1 paint=1 heights=1
fd=2 lr=1` (houseboat is not on it; its own line is `atlas:houseboat native 2 (...)`). Script half `pkg=f10b8c76`.

Site counts: window restore `sites 23/23` (unchanged), gap sweep 25 sites over seven switches (unchanged), rebase shape
92/92 (no shape row added), sea: `SeaWindow` 4 sites (`sea window: SeaWindow=1, sites 4/4`), `SeaRange` 1
(`0xC0DD43`), `SeaLocal` 2 (`0xB60A11`, `0xB60B33`). All three sea switches need `[Rebase] Enable=1` (they boot in the
rebase boot after the shape and self-check).

Self-checks of the merged tree, all PASS: atlas.asi and atlas-oop.dll `/W4 /WX` clean (page core 0x8185382E both),
atlas.package built (501,643 bytes); rundll32 P1 30, physics 14, loader A 20, born 30, reader 13, rings 41, **rebase
704**, W8192 218, ready 12, scene box 13, config probe 15, oop D2 11, **houseboat 15**; node freeze 444, park 65, ready
71, rebasewalk 27, savebracket 24, seedsims 54572, predict 57, fardesc 142 (pin rules PASS), **lotseam 26**, **houseboat
95**, predict-replay `--check` PASS, world-empty self-check OK; readable 9; far-desc `store.cmd` 35, `fd.ps1` (atlas-oop
unit 153, host client 42); test-tiles 24, test-paint 24, test-heights 96, test-predict 26, test-longroute 102;
terrainopt oracle 108/108, paint oracle 800/800, heights oracle 1000/1000. Not run: the atlas-oop Apex-host round trip
(`run.ps1`). Nothing ran in the game. EA 1.69 not looked at.

Staged (s3): `game-copy/atlas-main20-1127/` (`atlas.asi` `7c972767b427ff84869df3386a59c7b61a68fa96e83f8765d5de1c7039b6f41f`,
`atlas-oop.dll` `6afc79b5a60a2919907a73f6343d0bffd26b675dbfa622202e4c604f323e4062`) and
`game-copy/mod-sets/atlas-main20-1127/` (`atlas.package` `d1b1ff7d68d25d19658f4ae6b9224f5a1fc62e13ff63feef4f6ad5e23358e90e`,
`set.json`).

#### 16.8.1 Repin facts for the s3 merger

Read-backs that change from 0.3.19 / 0.3.20-pre:
- `atlas 0\.3\.20 ` and `rebase=13` on the start line; rebase boot `on (Enable=1, ...), version 13, shape 92/92, 11 internal calls registered`.
- P1: `paged lots: probe on \(Probe=1, FarM=\d+\), 25 internal calls registered` (was 24), new line
  `paged lots: LotRect=[01] \(docs/058 G-666: distance to the lot rectangle\)`.
- `atlas:script pkg=f10b8c76 (script half ...)` once per world.

New or changed log lines:
- `atlas:rebase LotCells=<0|1> (docs/058: script R-9 pre-page by the lot footprint; the one-way test always tests it)` at boot.
- `atlas:rebase lot footprint native: leaving <n> (window), <n> (R-9 cells[, R-8 off]), origin test misses <n>, int
  bounds inside the corner box <k>/<n>; world lot <listed, in the R-9 strip|listed, not in the strip|not listed>; first
  3: 0x<id> int [x0 z0 x1 z1] corner box [..]` per slide check (always on).
- `atlas:rebase lot footprint script: leaving <n>, corner-only <n>, over a 256 m line <n>; first 3: ...` (LotCells=1 only).
- Sea: `sea window: SeaWindow=1, sites 4/4` (+ ` (acts only in the R-9 step: StripBuild=0, so never)`), `sea range:
  SeaRange=1, 0xC0DD43 patched (sea tiles clamped to [-8192, 8191] m after EA's layout)`, `sea local: SeaLocal=1,
  0xB60A11 and 0xB60B33 patched (pond and sea vertices at * 1, w = 1: range [-32768.5, 32767.5) m)`; per R-9 step
  `sea step: <k> of <n> tiles rebuilt for the shift (dx, dz) in <ms> ms[: FAIL]`, `sea step: <n> tiles reach outside
  the signed short range [...] (EA's layout, G-681)`, `sea rollback: <n> tiles rebuilt at the old place`, `sea range:
  <k> of <n> tiles clamped ...`, counters `sea counters at <when>: ...` / `sea range counters at <when>: ...`;
  refusals `sea <x>: ... differs: off`, `R-9 FAIL sea tiles not rebuilt (rollback)`; pond gate `R-9 re-entry: pond
  <i> refused (r9-held-pond-range): ...`.
- Houseboat: native `atlas:houseboat native 2 (ShownPos=1, HullGuard=1, StripCheck=<0|1>, FarDock=<0|1>, Verbose=<0|1>),
  7 internal calls registered` (or `atlas:houseboat SKIP not-steam-1.67 ...`); script at world load `atlas:houseboat
  0.1.0-hb1 ShownPos=1 HullGuard=1 StripCheck=<0|1> FarDock=<0|1>[; strip ... box x [..) z [..), houseboat lots <n>]`;
  `atlas:fardock 0.1.0-hb4 on: save bracket <..>, sidecar trips <n>`; quit `atlas:houseboat world quit: last boat
  points <n>, hbPosUnknown <n>, hbUnknownNear <n>` and `atlas:fardock world quit: parked now <n>, ...`; forbid
  `atlas:fardock tick threw`, `atlas:fardock start threw`. A cut load-finished leaves the script line out (above).
- D2: `atlas:oop D2 pass: restart host ready after <ms> ms (Off for <ms> ms while Apex started its features)` (wait up
  to 60 s, G-657).

Queue specs to add (s3):
1. docs/058 §8: `atlas-lotseam-r9-cells-sv` and `atlas-lotseam-oneway-sv` (Baseline-SV, dry `rebase slidecheck 0 512`),
   JSON in that section; asi `game-copy/atlas-main20-1127/atlas.asi` sha above, mod set `atlas-main20-1127`. Shared
   repro `atlas-lotseam-check-sv` (shape of `atlas-rebase-r8-check-sv`): wait for groups rebase + p1 ready and
   `RebaseNative.Version` > 0, then `Atlas.Rebase.Start ["rebase slidecheck 0 512"]`, poll `Atlas.Rebase.State` every
   2 s up to 300 s.
2. docs/057 §6.3: the Island Paradise houseboat jobs (scenarios 1-5, two arms `[Houseboat] FarDock=0 / 1`,
   `StripCheck=1`, `Verbose=1`), read-backs as above.
3. One 8192 m job proving G-682, two arms on the same world and camera path (shape of `atlas-8192-load-thing-8192` in
   `atlas-8192-patches-p0fix-1127`): `[Rebase] Enable=1`, `SeaWindow=0`, `SeaRange=0`, arm A `SeaLocal=0`, arm B
   `SeaLocal=1`. Require in B `^atlas:rebase sea local: SeaLocal=1, 0xB60A11 and 0xB60B33 patched`; forbid `sea local:
   .* off`, `(FAULT|ERROR|DAMAGED)`. Evidence: horizon screenshots past x or z 8191 m (no world-wide water sheets in B)
   and the frame-time comparison B against A (p50 / p99 / p99.9 / max over the same camera minutes, quiet machine) for
   the G-681 hypothesis that the wrapped sheets load the bridge's ray tracing.

For s3 (not done here): repin every Atlas queue moved to these sets with the read-backs above; the StripProve rule of
§16.7 (`[Kit] Release=1`) is unchanged.

### 16.9 bugfix/oop-d6-gate-1127 on main (0.3.21)

The main20 smoke (`atlas-main18-smoke-strip`, asi `7c972767`, pkg `8cda3053`) stopped at `atlas:oop D5 pass`: no D6,
the registry held, rebase never registered. Cause and fix: docs/052 §4.2 (the script half's static constructor never
ran its body [inferred]; boots now guarded, early lines kept, D6 wait lines, script first-call lines, held groups 11
and 13, atomic log appends). Merged with no conflicts; no ids renumbered. `ATLAS_VERSION` 0.3.21, oop feature 4.

Self-checks of the merged tree, all PASS: atlas.asi `/W4 /WX` clean; rundll32 P1 30, physics 14, loader A 20, born 30,
reader 13, rings 41, rebase 704, W8192 218, ready 12, scene box 13, config probe 15, oop D2 11, **oop D6 7 (new)**,
houseboat 15; node freeze 444, park 65, **ready 109**, rebasewalk 27, savebracket 24, seedsims 54572, predict 57,
fardesc 142 (pin rules PASS), lotseam 26, houseboat 95, predict-replay `--check` PASS, world-empty self-check OK;
readable 9; far-desc `store.cmd` 35, `fd.ps1` (atlas-oop unit 153, host client 42); test-tiles 24, test-paint 24,
test-heights 96, test-predict 26, test-longroute 102; terrainopt oracle 108/108, paint oracle 800/800, heights oracle
1000/1000. Not run: the atlas-oop Apex-host round trip (`run.ps1`). Nothing ran in the game.

Staged (s3): `game-copy/atlas-main20c-1127/` (`atlas.asi`
`0943acb6e723c9ff1c3305c39ece47086a154357aab31d74cc0b77c660198798`; `atlas-oop.dll` the main20 copy
`6afc79b5a60a2919907a73f6343d0bffd26b675dbfa622202e4c604f323e4062`, plugin source unchanged) and
`game-copy/mod-sets/atlas-main20c-1127/` (`atlas.package`
`dcbe7bb1536e744370f601824f079e0fe570f7b16772d78ef906aa6b25e17630`, pkg=273b675c, `set.json`).

#### 16.9.1 Repin facts for the s3 merger

- Start line: `^atlas 0\.3\.21 p1=2 loadA=4 w8192=1 rings=2 fz=3 rebase=13 oop=4 seed=2 born=4 tiles=1 paint=1
  heights=1 fd=2 lr=1 built .*, TS3W\.exe link stamp 0x[0-9A-F]{8}$` (was `0\.3\.20`, `oop=3`).
- Script half: `atlas:script pkg=273b675c (script half loadA-4)` once per session, now at script load (it may land
  after other lines: written when the log call exists). New `atlas:ready <n> early lines written late (said before
  the log call was registered)` when lines waited. A failed boot step: `atlas: world script load: <step> threw ...`
  (forbid in smokes).
- Oop=1 D6: new `^atlas:oop script half first call: OopGate\(0, 0\)$` (script load), later `OopGate\(0, 1\)` is not
  logged (first call only); `^atlas:oop D6 wait ended after \d+ ms: the script half reported the save bracket live
  \(script calls \d+\)$`, then `^atlas:oop D6 pass: script half reports the save bracket live \(gate oop, order 30\)$`.
  Forbid `D6 wait ended after \d+ ms: no report in time` and `stood down: D6`. Waiting jobs see `D6 waiting for the
  script half: \d+ s of 600 s` every 60 s.
- `AtlasNative.Groups()` gains `stage` (`""` = the constructor never ran; `cctor done`, `startup-app`, `load-start`,
  `load-finished`) and `early`. A smoke's Groups wait can add `{"path":"stage","equals":"load-finished"}`; its hollow
  text should say "stage \"\" = Atlas.Instantiator's static constructor never ran (docs/052 §4.2)".
- With Oop=1, `fd` and `longroute` now wait for the registry release (were decided off before it): a job that needs
  them waits past the world load start, as for rebase.

### 16.10 bugfix/atlas-assembly-tunable-1127 on main (0.3.21, script half only)

Root cause of "no script-half line, whatever the Oop setting" (docs/052 §4.3): AtlasMod had no `[assembly: Tunable]`,
so EA's `TuningControl.TuneAssemblies` skipped it and never ran `Atlas.Instantiator`. Added `mods/atlas/src/AssemblyInfo.cs`;
`tools/build-mod.ts` refuses without it; `atlas:script init failed: <type> (step <step>): ...` for a class that fails to
load or initialise. atlas.asi unchanged (0.3.21, `0943acb6...`). Node self-checks all PASS (ready 115); rundll32 as §16.9.

Staged (s3): `game-copy/mod-sets/atlas-main20d-1127/` (`atlas.package` sha in set.json, pkg=6ca205e2); asi and
atlas-oop.dll stay `game-copy/atlas-main20c-1127/`.

Repin facts: as §16.9.1 with `atlas:script pkg=6ca205e2 (script half loadA-4)`. Forbid `^atlas:script init failed: `.
In ts3native.log, forbid `tuning: broken script mod AtlasMod`. Run with `[IlPatch] ilp_tuneisolate=1` (Enabled=1),
as m1126b already does: a GetTypes failure in AtlasMod would otherwise stop tuning for every script mod after it.
