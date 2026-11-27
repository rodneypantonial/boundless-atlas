# 009. CAW test harness: driving Create a World from code (2026-11-26)

PLAN task 2. A harness that starts a **copy** of the Create a World tool (CAW) in a known state, runs scripted steps
(new world, open, layers, lots, sea level, save, close, reopen, measurements, screenshots) and prints one verdict.
First slice built and run live the same day: smoke job, a flat 4096 m create / save / reopen job, and the stitched
4096 m world of docs/004. The install at `<CAW install>` is never started or changed; the registry is only read.

Tags: **[verified]** = read in our copy's decompile or bytes, or seen in a run of this harness; **[inferred]**;
**[community]**. No decompiled code is quoted.

## 0. Result in short

| Item | Result | Tag |
|---|---|---|
| Driving method | CAW runs inside our own 32-bit .NET host (`AtlasCawHost.exe`), which calls CAW's own `Main` and then runs steps on CAW's UI thread by reflection | [verified] by 3 passing jobs |
| A copied CAW folder runs | yes, from `caw-copy/` (docs/005 §8 item 6). It still reads its own install folder from the registry for some lookups | [verified] run; which lookups: [inferred] |
| Size gate | the host skips the New World dialog, so no size patch and no PNG swap are needed; a 4096 m world is created straight from a 4096 x 4096 PNG | [verified] |
| 4096 m create, save, reopen (docs/005 §8 item 1, I-002-2, runtime half of I-002-3) | PASS on a flat map with 4 lots (one 64 x 64 at x 4000, z 4000) and on the stitched map | [verified] |
| Memory at 4096 m | peak private 733-795 MB, peak address space 1.45-1.49 GB (empty world, 4 paint layers) | [verified] measured |
| Shipping method for players (no `CAW.exe` edit) | proxy DLL next to `CAW.exe`: design in §7 | static part [verified], load order [inferred], not built |

## 1. What CAW needs to start (static, then confirmed live)

- `CAW.exe` is the entry assembly; its `Main` (class `WorldBuilderCS.WorldBuilderMainForm`) builds the main form,
  calls the engine start `Sims3.CSHost.App.InitApp` with the render panel's window handle, the full service set and
  the game's user folder, attaches the native canvas, starts the scene manager and fills the object tree; then it runs
  its own loop (`Application.DoEvents` + draw) until the form says stop [verified, decompile].
- The world object `Sims3.CSHost.World` is public and has what a script needs: `InitFromImage`, `Load`, `Save`,
  `GetLoadSaveLog`, `GetLoadSaveLogErrorStatus`, `CreateNewLot`, `CreateNewLayer`, `GetSea`, `GetTerrainHeight`,
  `SetCameraParams`, `RebuildRoutingData`, static `ExportWorld` [verified, decompile].
- CAW has a small command line of its own: `-OpenWorldFile:<path>` (open and stay), `-worldFile:<in> -update:<out>`
  (open, save as, exit), `-l:<locale>`, `-config:<file>`; `-exportWorld:` exists but is refused in the player build
  [verified, decompile; `-l:` also live].
- Single instance: a named mutex; a second start shows a message and exits [verified, decompile].
- The size gate is only in the New World dialog's file check (docs/002 §2.1). The menu handler behind it does: close
  the current world, new `World`, convert the first default paint texture, `InitFromImage`, add the other default
  layers, export textures, init the layers panel and scene [verified, decompile]. The host repeats exactly that
  sequence without the dialog.

## 2. Driving options, ranked

| # | Option | For | Against | Verdict |
|---|---|---|---|---|
| a | **Pure headless**: our host loads the managed assemblies and calls `World` directly, no main form | no window, fastest | `InitApp` needs a window handle and the full start sequence of §1 (canvas, object factory, resource factories, scene manager); the form's save path adds settings, tree clustering and layer bookkeeping around `World.Save`; every missed step is a silent difference from what a player's CAW writes | later, as a speed option; not the reference |
| a+b | **Hosted CAW (chosen)**: our host exe loads `CAW.exe` as an assembly, calls its `Main`, and a timer on the UI thread runs steps by reflection on the main form and `World` | CAW's own start-up and loop, unchanged; no file of CAW is edited; no injection; steps can call private handlers' building blocks, so no dialogs; a watchdog thread in the same process sees memory, dialogs and hangs; about 730 lines of C#, compiled by the .NET 3.5 `csc` that ships with Windows | reflection names are tied to this CAW build (the manifest check guards it); the process name is not `CAW.exe` | **primary** |
| b | In-process plugin by injection into the real `CAW.exe` (proxy DLL, §7) | works in a player's install; same step code could run there | needs a native DLL build and a CLR bridge; more moving parts than the host | shipping method for the size gate; harness fallback when the host's process identity matters |
| c | UI automation (UI Automation / SendInput, dialog detection) | drives exactly what a player clicks, covers the dialogs themselves | slow, needs focus and a visible desktop, brittle against layout; 3D viewport actions (lot placing, painting) need pixel coordinates | fallback for dialog-only checks (New World dialog with the size list, Export dialog). The host can carry it: it already finds and reads dialogs |
| d | Computer use | no code | slowest, not repeatable, costs agent time | last resort, one-off looks only |

Evidence for the choice: the first slice went from "CAW never started on this machine" to three passing jobs in one
session, and each start-up failure on the way was caught and named by the harness itself (§6).

## 3. What is built (`tools/caw/`)

| File | What it does |
|---|---|
| `caw-setup.ts` | `check` (copy vs `caw-manifest.json`: sha256 of the 24 code and config files, `CAW.exe` hashed in stock form; size-list state; host state), `copy --from "<CAW install>"`, `manifest`, `patch` / `unpatch` (the 4-byte size-list edit of docs/005 §6 route B, in the copy only, checks all 32 bytes first, idempotent, reverts by value and reads the hash back), `host` (build), `--self-check` |
| `caw-manifest.json` | the hash list of our CAW build (1.0.5004.18610); a different build is refused before anything runs |
| `host/AtlasCawHost.cs` | the host: step runner, watchdog thread (memory sample every 2 s, dialog detector, step time limit with a minidump), first-chance access-violation capture (module + offset, managed frames, minidump), game-folder registry answers (§6) |
| `caw-run.ts` | job runner: validates the job, checks the copy, builds the host when its source changed, refuses a second CAW, writes heightmaps and world copies into the job folder, starts the host once per run, follows the host log, stops early on a dialog / hang / dead start, kills what it started with its tree, judges, writes `result.json`. `--dry-run`, `--var`, `--self-check` |
| `jobs/smoke.json` | open a copy of a stock 2048 m world, read its size, screenshot, close |
| `jobs/create-4096.json` | flat 4096 m: create, layer, 4 lots, save, close, reopen, read back |
| `jobs/stitched-4096.json` | docs/004 world: create from the stitched PNG at max height 300, save, close, reopen, sea level 29, quadrant and seam numbers, screenshots, save |

Steps: `new {image, heightScale}`, `open {path}`, `save {path?}`, `info`, `layer`, `lot {x, z, w, h, rot, type, flatten?, skipRefused?}`, `lots {csv, flatten?, status?}` (one lot step per
kept row of a stitcher `lots.csv`, docs/004 §8.2),
`sea {level}`, `camera {x, y, z, tx, ty, tz}`, `quadrants {step}`, `seam {axis, at, from, to, d}`,
`call {target, method, a0..}` (any simple method of the world, terrain or form), `wait {s}`, `screenshot {path}` (the 3D viewport's own render target, §10),
`close`. A run is one CAW start; a job may have several (reopen = second run). Each step has a time limit
(`timeoutS`, default 600 s) and optional `expect` pairs checked against its result.

Verdicts: **PASS**; **FAIL** = CAW misbehaved (failed step, unexpected dialog, hang, crash, wrong value, missing or
small file, address space over the job's limit); **VOID** = the harness could not measure (bad job, copy not our
build, host missing, another CAW running, host never started, or a dialog with a known machine cause such as "game
data was not found"). Exit code 0 / 1 / 2. Output goes to `probe-out/caw/<job>-<stamp>/` (ignored by git): step
files, host logs, `result.json`, screenshots, dumps, and the world itself.

Guards:
- The runner compares the top level of the game's user folder before and after a job and warns on any change (none
  in the runs so far) [verified].
- The copy still matches the manifest after all runs: CAW wrote nothing into `caw-copy/` [verified]. It creates its
  own user folder `Documents\Electronic Arts\The Sims 3 Create A World Tool` on first start.
- Self-checks: `caw-setup.ts --self-check` (size-list reader and patcher on synthetic and real bytes, manifest diff),
  `caw-run.ts --self-check` (log parser on lines copied from real host logs, dialog table, verdicts for pass / dialog
  / hang / crash / never started, job validation of every file in `jobs/`, registry output parser, PNG writer).

## 4. Runs (2026-11-26, Windows 11, i7-11800H, 32 GB, no game running)

| Job | Verdict | Times | Peak private | Peak address space | Notes |
|---|---|---|---:|---:|---|
| smoke | PASS | ready 5.0 s, open 3.5 s, whole run 18 s | 547 MB | 1,269 MB | stock 2048 m world reads back 2048 x 2048 |
| create-4096 | PASS | create 2.9 s, 4 lots 0.05-0.12 s each, save 29.7 s, reopen 3.3 s | 733 MB | 1,450 MB | `.world` 37.4 MB; size 4096 x 4096 and 4 lots read back in a new CAW start |
| stitched-4096 | PASS | create 7.6 s, save 62.9 s, reopen 8.6 s, second save 57.1 s | 828 MB | 1,488 MB | `.world` 93.4 MB; details in §5 (an earlier run of the same job: 6.6 / 51.8 / 7.1 s, 795 MB) |

- The world size is read as twice `World.GetCenter()`; the stock world gives 2048 and the new ones 4096, so that
  reading is right [verified].
- A lot needs an active layer; without one CAW shows "Please add a New Layer before adding a Lot" (the harness
  caught it as an unexpected dialog; the `layer` step now does what the panel's Add Layer does) [verified].
- Lots at 4096 m: a 64 x 64 lot centred at (4000, 4000) is accepted, saved and found again after the reopen. This is
  the first live proof of docs/002 V-002-4 beyond 2048 m [verified].
- Not covered yet: painting the last tile row and reading it back (docs/005 §8 item 1 asks for it), routing rebuild,
  export, Edit in Game.

## 5. The stitched 4096 m world (docs/004 step 1)

Job `stitched-4096.json`, input `game-copy/worlds/stitched/stitched-4096.png` of the sims3-modernization checkout
(`tools/world-stitch.ts`, docs/004 §4), max height 300. Verdict **PASS**: created, saved, closed, reopened in a new
CAW start, sea level set to 29, measured, six screenshots, saved again. No dialog, no error in CAW's save log
("Save Successful").

How the world was created: not by the PNG swap of docs/005 §6 route A and not by the size patch. The host calls the
same create sequence as the New World dialog's OK (§1) with the 4096 PNG directly, so the size list is never asked.
Route A and route B are therefore still untried by hand; what they were meant to prove (the engine takes the image
and the result saves and loads) is proven.

**Quadrants at sea level 29** (terrain height sampled every 16 m, 16,384 samples per quadrant) [verified, measured in
CAW after the reopen]:

| Quadrant | World | Under water | Lowest | Mean | Highest | Reading |
|---|---|---:|---:|---:|---:|---|
| q1: x 0-2048, z 0-2048 | Setra (+19.5 m) | 14.5% | 9.9 m | 70.9 m | 186.7 m | mostly dry, but **water stands in a net of channels across the land** (screenshot: branching channels, small pools). Setra is the quadrant to look at: either these are its real river beds, or its sea level was estimated too high and the lift of +19.5 m is too small |
| q2: x 2048-4096, z 0-2048 | Great Sunset Valley (+0 m) | 27.4% | 0.0 m | 76.5 m | 300.0 m | land dry, sea only at the coast, shore line looks natural. The 300 m maximum is the clamp of docs/004 (62,507 samples) |
| q3: x 0-2048, z 2048-4096 | Isla Paradiso (+9 m) | 64.4% | 9.0 m | 25.3 m | 171.1 m | islands in open sea, as the source world; no flooded island seen, no dry sea bed |
| q4: x 2048-4096, z 2048-4096 | Champs Les Sims (+6 m) | 9.9% | 4.8 m | 87.9 m | 197.0 m | dry land with one river through it (the source world has one); river level looks right, banks not flooded |

No quadrant is flooded as a whole and none is dry where it should have sea. For the stitcher: Isla Paradiso (20),
Champs Les Sims (23) and Great Sunset Valley (29) look right; **check Setra's 9.5** against its source (if the
channels are dry streets or wadis in the original, raise Setra's lift by a few metres or lower its sea estimate).
The screenshots are taken from 1,500 m up and show roughly the middle third of each quadrant, not all of it, and
the terrain has only its base paint, so "river or flooded street" cannot be told from them alone.

**Seams** (height step across the seam line, 16 m to each side, every 8 m along it) [verified, measured]:

| Seam | Largest step over 32 m | Where | Mean step | Height on the line | Line under water |
|---|---:|---|---:|---|---:|
| Setra / Isla Paradiso (z 2048, x 0-2048), hill seam | 27.4 m | x 1404 | 12.7 m | 15-69 m | 48.8% |
| Great Sunset Valley / Champs Les Sims (z 2048, x 2048-4096), hill seam | 38.4 m | x 3868 | 10.7 m | 15-144 m | 3.1% |
| Setra / Great Sunset Valley (x 2048, z 0-2048) | 28.1 m | z 1732 | 5.1 m | 10-37 m | 87.9% |
| Isla Paradiso / Champs Les Sims (x 2048, z 2048-4096) | 13.7 m | z 2380 | 2.7 m | 15-27 m | 100% |

- Setra / Isla Paradiso: the desert ridge runs down into the island sea over the blend band. It reads as a steep
  coast, not a wall; the sea floor next to it shows straight-edged terraces (the edge of the blend band is visible
  under water). Mean slope across the line about 40%.
- Great Sunset Valley / Champs Les Sims: rolling hills join without a visible wall; the steepest place (38 m over
  32 m, near x 3868) is a cliff face too steep to walk or build on. A mesa with a cut-off top stands behind it
  (the 300 m clamp).
- Both hill seams are passable as terrain but too steep in places for roads or lots; a wider band (the stitcher's
  `--seam`, 96 m now) or a smoothing pass at the two named places would fix the worst steps.

Files (all under the ignored `probe-out/caw/stitched-4096-20261126-155600/`): `Stitched4096.world` (93.4 MB),
`created.png`, `q1-setra.png`, `q2-great-sunset-valley.png`, `q3-isla-paradiso.png`, `q4-champs-les-sims.png`,
`seam-setra-isla.png`, `seam-gsv-champs.png`, `run1-host.log`, `run2-host.log`, `result.json`.

Not done in this job: lots from `lots.csv` (461), paint, roads, routing rebuild, export, and a game load (the
project rule still says no 4096 m game loads until a purpose-built test world exists).

## 6. Start-up problems found on this machine, and what the harness does

All three are about the machine's game registration, not about CAW being run from a copy. The harness never writes
the registry or the install; it answers inside its own process.

| # | Symptom | Cause | Tag | Handling |
|---|---|---|---|---|
| 1 | Dialog "The Sims 3 game data was not found" at start | the engine reads the game folder only from the 32-bit registry value `HKLM\SOFTWARE\Sims\The Sims 3` -> `Install Dir` (five read sites, all on the local-machine hive, no fallback). Here it names a folder on another drive that no longer exists (game moved between Steam libraries) | read sites [verified, byte scan]; value and missing folder [verified]; fix [verified, run] | the host points the engine DLL's import slot for the registry read at its own function, which returns the real game folder whenever the answer would be the stale one (in memory, this process only). The runner finds the real folder from `TS3_GAME_DIR`, `TS3_BIN`, or the default Steam path, and says so in a WARN line |
| 2 | Access violation at `Sims3Common.dll+0x92F747` during `InitApp`, shown by CAW as "has crashed" | the engine maps the registry `Locale` through a table of 24 names in the form `en-US`; this registration has `en_US` (underscore), the lookup returns nothing and the next string conversion reads a null pointer. CAW's own `-l:` argument is checked first and avoids the registry value | [verified]: decompile of the lookup chain, dump of the crash frame, and the run passing with `-l:en-US` | the runner adds `-l:<name with hyphen>` when the registry has the underscore form |
| 3 | Message "Your currently installed version of the game is not compatible with Create-a-World" | CAW compares its `WorldBuilderCompatibilityVersion` (21, its `Default.ini`) with the one in the game's `Default.ini` (also 21), found through the registry value `ExePath`, which this Steam registration does not have; the game side reads as 0 | value missing [verified, logged read returns "not found"]; both files say 21 [verified]; fix [verified, run] | the same hook answers a missing `ExePath` with `<game folder>\Game\Bin\TS3.exe` |

Consequence for Rodney's own CAW use: the installed CAW will show the same three failures when started by hand,
because they come from the registry, not from our copy [inferred: the plain `CAW.exe` of the copy was started once
without the host and sat at its start-up message; the installed one was not started]. Repairing the registration
(Install Dir, ExePath, Locale `en-US`) is a registry change and is his call; the harness does not need it.

**Repaired 2026-11-26 (Rodney approved, UAC accepted).** In `HKLM\SOFTWARE\WOW6432Node\Sims\The Sims 3` (the 32-bit view of `SOFTWARE\Sims`; the 64-bit view has no key there): `Install Dir` `D:\SteamLibrary\steamapps\common\The Sims 3\` -> `C:\Program Files (x86)\Steam\steamapps\common\The Sims 3\`; `ExePath` added (`...\Game\Bin\TS3.exe`). `Locale` left at `en_US`: TS3W's launcher reads the same value (docs/256, `0x401070`) and the Steam game works with it; start CAW with `-l:en-US` (shortcut argument). Backup: `probe-out/registry-backup-1126/` (`Sims-WOW6432Node.reg`; undo = import it elevated, then delete `ExePath`). Not changed: `GDFBinary` and the CAW tool's own key (`The Sims 3 Create a World`, `Install Dir` on D:, exists).

Known dialogs are in a table in `caw-run.ts` (`KNOWN_DIALOGS`): "game data was not found" and "already running" give
VOID with a hint; "Error saving layer ... Old version restored" (docs/005 §2) and CAW's crash box give FAIL with the
cause. Each has a regex test in the self-check, the first one on the line copied from the real log.

Harness lessons kept in the code comments: a window made before CAW's `Main` breaks its start (the step timer is
made later, on the UI thread); host options go through environment variables, because the engine reads the process
command line itself; the managed wrappers of both camera calls return false whatever happens.

## 7. Shipping method: lift the size gate in a player's install without editing `CAW.exe`

Rodney's direction (2026-11-26): players install CAW themselves and only drop our files in. So the 4-byte edit of
docs/005 §6 route B stays a harness and lab tool (`caw-setup.ts patch`, copy only) and the shipped form is a DLL.

**Which DLL name loads from CAW's folder** [verified, import tables of our copy]:

| Module | Kind | Imports that are not Windows "known DLLs" |
|---|---|---|
| `CAW.exe` and the other 15 managed files | .NET, import `mscoree.dll` only | none usable (the runtime is started by the system loader) |
| `Sims3Common.dll` (the engine, loaded from CAW's folder by the first engine call) | native | `d3d9.dll` (`Direct3DCreate9`), `version.dll` (3 functions), `winmm.dll` (3 functions), `dsound.dll` (2 ordinals), `dbghelp.dll`, `wininet.dll`, `d3dx9_31.dll`, `iphlpapi.dll`, `usp10.dll`, `netapi32.dll` |
| `Sims3PipelineHelper.dll` | native | `winmm.dll`, `dsound.dll`, `wininet.dll`, `wsock32.dll`, `d3dx9_31.dll` |

None of `version`, `winmm`, `d3d9`, `dsound` is in this machine's KnownDLLs list [verified], so Windows searches the
application folder first for them [inferred: standard search order; not yet tried on CAW].

- **Recommended name: `winmm.dll`** (3 imported functions by the engine; Ultimate ASI Loader supports the name and
  forwards the full export set, which other system DLLs in the process also need). `version.dll` is the second
  choice. `d3d9.dll` works too but is the name players already use for DXVK and similar wrappers, so we stay off it.
- **When it loads:** with `Sims3Common.dll`, at the first engine call in `Main` (the installed-game check), long
  before any dialog [verified order in the decompile; that the proxy is picked up: inferred].
- **What it patches:** the size list is one 32-byte block at file offset `0x16E70` = RVA `0x17E70` in the `.text`
  section of `CAW.exe` (preferred base `0x11000000`) [verified]. The New World dialog copies the list out of the
  image each time its file check runs [verified, decompile], so writing the mapped image at any time before the
  dialog's OK is enough: take the module base of the process exe, check the 32 bytes, make the page writable, write
  the new entry, restore the protection. Refuse on any other bytes (another build). No IL or metadata changes.
  Whether the loader maps this IL-only exe as a normal image at that address in every Windows version is
  [inferred]; the check of the 32 bytes makes a wrong guess harmless.
- **Native hooks** for later CAW fixes (docs/008 §2.5: wide paint format, layer save retry) go into the same DLL,
  written like the game mod's hooks; the engine DLL is loaded when the proxy's init runs, or right after it.
- **Managed alternatives** [inferred, none tried]: an `AppDomainManager` named by the `APPDOMAIN_MANAGER_ASM` /
  `APPDOMAIN_MANAGER_TYPE` environment variables works on the .NET 2.0 runtime CAW uses, but needs a launcher that
  sets them and a strong-named assembly; the config-file form of it (`appDomainManagerAssembly`) exists only from
  .NET 4, so `CAW.exe.config` cannot name one. A profiler (`COR_ENABLE_PROFILING`) needs a COM registration on this
  runtime. Both are worse for players than one dropped DLL. For the harness, the host of §2 already is the managed
  route.
- **Same DLL, second job:** the registry problems of §6 can be answered by the proxy for players with a moved or
  Steam registration (same hook the host uses), behind a switch, default off.

First test of this design (30-60 min build, one smoke job): build a `winmm.dll` proxy that only logs "loaded" and
the 32 bytes at RVA `0x17E70`, drop it into `caw-copy/`, run `smoke.json` with the plain `CAW.exe`
(`-OpenWorldFile:`), expect the log line and an unchanged run. Then add the 4-byte write and open the New World
dialog by UI automation (option c) with a 4096 PNG.

## 8. Open and next

| # | Item | First test | Estimate |
|---|---|---|---|
| 1 | Paint step and read-back in the last tile row (docs/005 §8 item 1 rest) | `paint` step via the brush parameter struct, then `call world ExportBlendLayerMap`, decode the PNG | 30-60 min, 1 job |
| 2 | Lots from a lot table (docs/003 sheet, docs/004 `lots.csv`): rotation, type, sub-type, flatten | job generator from the CSV, `lot` steps, count and positions read back | 1-2 h, 1-2 jobs |
| 3 | Routing rebuild at 4096 m (docs/005 §8 item 4) | `call world RebuildRoutingData` with a long `timeoutS`; time and memory from the log | 15 min + run |
| 4 | Export (`.world` in the game's install form, Sims3Pack) | `export` step repeating the export handler without its dialog; file checks | 1-2 h, 1 job |
| 5 | Proxy DLL of §7 | see §7 | 30-60 min + 1 job |
| 6 | Layer-save swap failure (docs/005 §8 item 2) | hold the `.layer` file open from the runner during `save`; the known-dialog row must fire | 30 min, 1 job |
| 7 | Start-up hang capture (before the main window is up the host only has the runner's time limit, no dump) | kill CAW's game lookup on purpose | 30 min |
| 8 | Queue of jobs in one command, like the game harness's queue | when there are more than a handful of jobs | 30 min |

## 9. Claims

| ID | Claim | Evidence | Verdict |
|---|---|---|---|
| V-009-1 | CAW runs from a copied folder under a foreign host exe that calls its `Main` | 3 passing jobs | verified |
| V-009-2 | I-002-2: `InitFromImage` accepts a 4096 x 4096 16-bit PNG and builds a 4096 m world | create-4096, stitched-4096 | verified |
| V-009-3 | Runtime half of I-002-3: a 4096 m world saves and loads again with the same size and lots | create-4096 (4 lots), stitched-4096 | verified |
| V-009-4 | Lots are accepted beyond 2048 m on both axes (64 x 64 at 4000, 4000) | create-4096 | verified |
| V-009-5 | An empty 4096 m CAW session peaks below 1.5 GB of address space | host memory samples | verified (empty world only) |
| V-009-6 | The engine reads the game folder only from HKLM `Install Dir`; a stale value gives "game data was not found" | byte scan of the five read sites, run with and without the answer hook | verified |
| V-009-7 | Registry `Locale` in the `en_US` form crashes the engine start (null read at `Sims3Common.dll+0x92F747`); `-l:en-US` avoids it | decompile of the locale lookup, crash dump frame, runs | verified |
| V-009-8 | A registration without `ExePath` fails CAW's game-version check | logged registry reads, run with the answer | verified |
| V-009-9 | The size list sits at RVA `0x17E70` of `CAW.exe`; `Sims3Common.dll` imports `winmm.dll`, `version.dll`, `d3d9.dll`, `dsound.dll` by name | PE headers and import tables | verified |
| I-009-1 | A proxy `winmm.dll` in CAW's folder is loaded before the New World dialog can run and can patch the mapped size list | V-009-9, search order, load order in the decompile; no run | inferred |
| I-009-2 | The installed CAW fails on this machine the same way as the copy did | §6; the install was not started | inferred |

## 10. Close hang, screenshots that were not CAW, and the fixes (2026-11-26, later the same day)

**What happened.** A rerun of `stitched-4096.json` by the stitcher agent created and saved the world, then CAW sat
"not responding" after the close step for 4.5 minutes until it was killed; the reopen never ran. A second problem
showed up while working on it: a rerun that printed PASS had six byte-identical screenshots of a browser window that
lay on top of CAW.

### 10.1 Close hang: cause

| Step | Finding | Tag |
|---|---|---|
| 1 | After the close step CAW freed the world (private memory 800 -> 441 MB in 2 s) and then stayed inside its own shutdown; the host never got control back | [verified] host log of the failed run |
| 2 | With the new close-hang capture the hang reproduced once: the UI thread is in `WorldBuilderMainForm.Shutdown` -> `App.Shutdown` -> the engine's shutdown, waiting for a thread to end; that thread is the engine's pipe listener, blocked in a synchronous `ConnectNamedPipe` | [verified] managed stack + minidump thread stacks, decompile of the listener (`0x10405320`, loop at `0x10405710`) and of the shutdown code before `0x10403BF0` (string "NamedPipeServer::Shutdown") |
| 3 | The engine runs a named-pipe server for the launcher: `\\.\pipe\<user name>\gameserver` (and `launcherserver`), created with up to 255 instances. The game and CAW use the same engine code and the same name. A running game holds that name (seen in the pipe list while a game ran); CAW alone holds it too | [verified] strings, decompile, pipe list, host "pipes" line |
| 4 | The engine's shutdown wakes its listener by connecting to the pipe name as a client, then waits for the listener thread. With a second holder of the name the connect can land on the other holder's instance: CAW's listener is never woken and the wait never ends | [verified] by reproduction: the host test option `ATLAS_CAW_TEST_PIPE=gameserver` holds an older instance of the name; 0.6 s after the close step that stand-in received the connect, and CAW's shutdown was still pending 5 s later (normal: 0.3-0.9 s), twice in two runs |

So the hang needs another process with the engine's pipe: **a game running (or starting, or closing) beside CAW**.
It is CAW's own shutdown, not the host: a hand-started `CAW.exe` beside a game hangs the same way [inferred from the
cause; that is the likely reason for the "not responding" seen once on a hand-started CAW]. The same collision can
go the other way (CAW's wake-up connect is one stray, empty connection on the game's listener, which the engine's
loop reads as nothing and drops) [inferred from the decompile, not observed].

### 10.2 Fixes in the harness

| Fix | What it does | Proof |
|---|---|---|
| Close help (host) | once a close has been pending 5 s, the watchdog cancels pending blocking I/O on the process's own threads (`CancelSynchronousIo`, every 2 s until exit). The listener's `ConnectNamedPipe` returns, it sees the engine's stop flag and ends, the shutdown goes on and CAW exits with code 0. Nothing is written to the pipe, so a running game is not touched. The log line `closehelp` and the run summary say when it was needed | stand-in test: connect went to the stand-in, `closehelp cancel threads=2` at 5 s, `host exit code=0` 0.16 s later, in both runs; job PASS |
| Close time limit (host + runner) | `closeTimeoutS` (default 60): past it the host logs the UI thread's managed stack, writes `hang-close.dmp` and ends the process. The runner reports it as its own FAIL reason, not as a crash, **and still starts the next run**, so a reopen after a hung close still shows whether the save is good | simulated hang (`close` with `testHang`): dump, stack, run 2 ran and passed its checks, verdict FAIL with the one reason; and the real hang at 17:14 was caught this way |
| No start beside a game (runner) | VOID when `TS3W.exe` / `TS3.exe` is running, unless `--beside-game`; a game that starts during a run is recorded in the result ("the game ran beside it") | refused four starts during this session's game jobs |
| Screenshots from the render target (host) | the host follows the engine's `Direct3DCreate9` import and the `CreateDevice` entry of the returned object to learn the device, and a `screenshot` step copies the current render target to system memory and saves it. No window is raised, nothing on the user's screen moves, a covered or off-screen CAW gives the same picture. `method: "screen"` keeps the old screen copy for a picture with CAW's panels; it now lifts CAW above other windows for the copy without taking focus and fails when CAW still is not what the screen shows | smoke and stitched pictures are the bare viewport (679 x 649); seven distinct files per stitched run |
| Identical screenshots (runner) | a job whose screenshot files are byte-identical gets FAIL ("not pictures of the steps") | self-check; fired on the capture comparison job |

Capture methods compared with CAW covered by a black topmost window of our own [verified, run]: `PrintWindow` of
the window or of the 3D panel (with the full-content flag) and `BitBlt` from the window's or the panel's device
context all return the 3D panel as one flat colour; only the render target (or an uncovered screen) has the picture.

### 10.3 Which earlier pictures were valid

- First stitched run (`stitched-4096-20261126-155600`, §5 as first written): the seven files are distinct and the six
  quadrant and seam pictures were looked at and show CAW's viewport with the terrain. The visual readings of §5 for
  the first PNG stand [verified].
- Rerun `stitched-4096-20261126-164503`: all six quadrant and seam files are the same picture of a browser. **No
  visual reading may be taken from that folder.**
- The under-water percentages, heights and seam steps of §5, docs/004 §8 and docs/005 §11 never came from pictures:
  they are terrain heights sampled inside CAW (`quadrants` and `seam` steps). They are valid in every run.

### 10.4 Rerun on the re-emitted PNG (stitcher step 2)

`stitched-4096.json`, folder `probe-out/caw/stitched-4096-20261126-172217/`: **PASS**. Create 8.1 s, save 52 s,
exit clean, reopen 8.9 s, sea 29, second save 75 s, exit clean; peak private 829 MB, peak address space 1,478 MB;
no game beside it, no close help needed. `.world` 93.6 MB.

| Quadrant at sea 29 | Under water | Lowest | Mean | Highest |
|---|---:|---:|---:|---:|
| Setra | 15.9% | 0.2 m | 69.1 m | 186.7 m |
| Great Sunset Valley | 27.5% | 0.0 m | 76.0 m | 300.0 m |
| Isla Paradiso | 65.3% | 7.8 m | 24.6 m | 171.1 m |
| Champs Les Sims | 9.9% | 0.0 m | 88.0 m | 197.0 m |

| Seam (step over 32 m) | Largest | Where | Mean | Height on the line | Line under water |
|---|---:|---|---:|---|---:|
| Setra / Isla Paradiso (z 2048, x 0-2048) | 24.5 m | x 1404 | 10.8 m | 6.5-50.9 m | 95.3% |
| Great Sunset Valley / Champs Les Sims (z 2048, x 2048-4096) | 28.0 m | x 3868 | 9.5 m | 6.5-143.5 m | 3.5% |
| Setra / Great Sunset Valley (x 2048, z 0-2048) | 28.1 m | z 1732 | 5.1 m | 0.0-23.9 m | 100% |
| Isla Paradiso / Champs Les Sims (x 2048, z 2048-4096) | 13.7 m | z 2380 | 2.7 m | 7.2-24.5 m | 100% |

Against the first PNG: both hill seams are milder (27.4 -> 24.5 m and 38.4 -> 28.0 m largest step), and the Setra /
Isla Paradiso line now lies under water almost everywhere (48.8% -> 95.3%). Pictures (render target, looked at, from
the same PNG in folder `stitched-4096-20261126-170915`, whose second run is the one that hung on close after all
steps and saves were done): Setra still shows water in a net of channels (15.9%); the Setra / Isla Paradiso seam is
a ridge running down into the island sea with no terraces visible any more; the Great Sunset Valley / Champs Les
Sims seam is rolling hills with the cut-off mesa behind. The 172217 folder has the same seven pictures from a clean
run.

### 10.5 Claims

| ID | Claim | Evidence | Verdict |
|---|---|---|---|
| V-009-10 | CAW's shutdown waits for its pipe listener, which is woken by a connect to `\\.\pipe\<user>\gameserver`; another holder of that name can take the connect and the shutdown then never ends | dump, decompile, stand-in reproduction (2 of 2) | verified |
| V-009-11 | Cancelling the listener's blocking wait from inside the process lets CAW exit normally | stand-in test, exit code 0 | verified |
| V-009-12 | GDI captures (`PrintWindow`, `BitBlt`) do not contain the 3D panel when CAW is covered; the render target does | comparison job with our own cover window | verified |
| I-009-3 | A hand-started CAW beside a running game hangs on exit for the same reason | V-009-10; not tried by hand | inferred |
| I-009-4 | CAW's stray wake-up connect is harmless to the game | decompile of the listener loop | inferred |
