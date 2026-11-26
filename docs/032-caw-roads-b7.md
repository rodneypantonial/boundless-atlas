# 032. CAW harness: road step, routing step, B7 patch DLL, MR-2 job (2026-11-26)

Build only. **No CAW run**: a game chain was running, and the runner refuses to start CAW beside TS3W (docs/009
§10.2). Everything below is built, self-checked offline and dry-run; the jobs of §5 wait for a quiet machine.

Tags: **[verified]** = read in our copy's decompile or bytes, or checked by a self-check on the real files;
**[inferred]**. No decompiled code is quoted.

## 0. Result

| Item | State |
|---|---|
| `road` step (CAW's own road tool path, by the engine command objects) and `routing` step in `AtlasCawHost` | built, compiles; not run |
| Lots | the `lot` step exists since docs/009 and passed live in `create-4096`; `stitched-4096-lots.json` dry-runs clean and its PNG is present, so no new lots step was needed |
| B7 patch DLL `native/caw-b7` (built as `winmm.dll`): `SizeList`, `PaintIndex`, `PhysicsRoot`, each its own switch, default off | built; offline self-check PASS on the CAW copy's real `CAW.exe` and `Sims3Common.dll` (every byte check, every write and read-back, the paint stub harness) |
| Runner: job keys `b7` and `copyFiles`, ops `road` and `routing`, B7 log judged per run | built; `caw-run.ts --self-check` ok |
| Jobs: `strip-road-4096`, `stitched-4096-gates`, `world-8192-b7`, `mr2-regions` | written, dry-run ok; all need a quiet machine |

## 1. Road step: how CAW lays a road [verified, decompile]

The New Road tool (`NewRoadTool.MouseDown`) does not draw; per click it submits engine commands to the form's undo
stack (`WorldBuilderMainForm.SubmitUndoCommand`):

- `CmdCreateRoadSpline(groupWithPrev, WorldTerrain, k0, k1, k2, k3, isSidewalk, isDirt)` -> `WorldTerrain.CreateRoadSpline`.
  Knots: k0 = start, k1 = 40 % of the way, k2 = 60 %, k3 = end; a later piece starts at the previous k3 with
  k1 = 2 k3 - k2 of the previous piece (smooth join).
- `CmdConnectRoadPorts(true, previous, 1, new, 0)` joins the pieces.
- At the end, `WorldTerrain.CanSnapRoadObjectToAnyEmptyPort(spline, 1, out obj, out port)`; on a junction it moves k3
  to the port and k2 15 m out along the port normal (`CmdTranslateSplineKnots`), then connects.
- Junctions: `CmdCreateRoadIntersection(false, terrain, position, rotation (radians), isSidewalk, isDirt)`.
- `World.TryEdit()` first; it also marks routing dirty, and `World.Save` rebuilds routing when dirty.

The host's `road` step repeats exactly that with no mouse: `path "x,z;x,z;..."`, legs split at `seg` (32 m default),
optional `junction start|end|both` (made first, rotation = heading unless `junctionRot`), then both road ends snap
like the tool's end snap (the tool snaps only its last piece; snapping the first piece's port 0 the same way is
[inferred]). Detail: `pieces joined junctionsMade snapped lengthM roads junctions`. The step fails when a piece is
refused, a join is missing, or a requested junction end did not snap. `info` now also reports `roads` (splines) and
`junctions`, summed over the road texture sets (`GetRoadTextureSetRoadSplines` / `...Intersections`), so a reopen
reads the road back.

`routing` = what Tools > Rebuild Routing Data does (`World.RebuildRoutingData`), detail `dirtyAfter`. "Waypoints"
are routing output: CAW makes them when it rebuilds routing; there is no separate waypoint tool [verified: no
waypoint command in CAW's managed code, only the "Lot Center Waypoints" terrain type string].

Open [inferred]: spline length limits (32 m pieces are within what a mouse user makes), whether a junction's port
lies within the snap range of a road end placed at its centre, junction rotation convention.

## 2. Roads for the two worlds

- **8192 m strip world.** The strip generator keeps the template's content in the origin 4096 m and maps chunks
  row-major on a 256-wide graph (docs/026 §9.3), so any road north of z 2048 in a 4096 m template is above chunk
  16,383 once grown. `strip-road-4096` builds the template with CAW at 4096 m (CAW's own routing is exact there:
  16,384 chunks), road from the lot at (500, 500) to the lot at (4000, 4000) crossing z 2048. Then offline:
  `world-pack.ts` and `world-empty.ts build ... --size 8192 --strip`. A Sim walking between those two lots crosses
  portals above chunk 16,383. Whether the generator carries a non-empty road resource (0x9063660E) through is to
  check on the first output (`world-empty.ts check --strip`) [inferred: it copies template resources].
- **Stitched world, gates.** `stitched-4096-gates`: road A ends in a junction on the seam z 2048 at x 3100 (the dry
  Great Sunset Valley / Champs Les Sims seam), road B starts at that junction. Then `world-stitch.ts split` must
  accept it (junction on the seam = gate; a piece crossing the seam is refused). The other two seams of q1 / q3 lie
  under water at sea 29 (docs/009 §10.4).

## 3. B7: CAW-side patches (`native/caw-b7`)

One DLL, two ways in, and they are not the same test:

- **Player path**: dropped next to a player's `CAW.exe` as `winmm.dll`. The loader maps it as a dependency of the
  engine DLL (the engine imports `winmm.dll` by name, docs/009 §7; winmm is not a KnownDLL), before the engine
  DLL's own init. Job `player-path-b7.json` (key `playerPath`) runs this on a scratch copy of CAW.
- **Harness path**: the host loads it by full path after the engine DLL is up (`ATLAS_CAW_B7_DLL`) and calls its
  export `AtlasCawInit`; `caw-copy/` stays stock. Other time, other caller, and `SizeList` finds no `CAW.exe`
  image there (I-032-3). That the harness path shows what a player gets is **[inferred]** only (I-032-4); the
  player-path job is the check.

`DllMain` only sets up the log lock (loader lock: no ini, log, load or thread there). The rest runs once in a
deferred init, from whichever comes first: the first call through any winmm stub (player path) or `AtlasCawInit`
(harness path); the start line names it (`init from first winmm call (<export>)` / `init from AtlasCawInit`). If
`Sims3Common.dll` is not mapped then, the install waits for its load (`LdrRegisterDllNotification`, unregistered
at unload) and logs `path: load notification`; otherwise `path: direct`. That the physics root is not read before
the first winmm call is [inferred] (I-032-5); the paint and size-list sites run only at load, save and the New World
dialog.

All winmm exports (193 on this machine) go to the system copy through generated stubs (`node tools/caw/caw-b7.ts
build` writes `out/winmm-forwards.h` from `SysWOW64\winmm.dll`, then `build.cmd`, MSVC x86, `/W4 /WX`). Each stub
jumps through its slot; an empty slot is filled on first use (`GetProcAddress` on `<system dir>\winmm.dll`). An
export the system copy lacks logs `winmm forward <name>: FAILED` and raises exception `0xE0CA7B01`; a stub never
jumps through NULL. Log: `atlascaw.log` beside the DLL, or `ATLAS_CAW_B7_LOG`; when that folder is not writable
(CAW under Program Files), `Documents\Electronic Arts\The Sims 3\ts3native\atlas\atlascaw.log`. Switches in `atlascaw.ini [CawB7]`, all default 0. Guards: link stamp and image
size of this CAW build, then the bytes of every site; all-or-nothing per switch; write under `VirtualProtect`,
read back.

| Switch | Site (verified bytes, CAW 1.0.5004.18610) | Patch |
|---|---|---|
| `SizeList` | `CAW.exe` (stamp `0x52334955`) RVA `0x17E70` = file `0x16E70`: 8 x u32 256..2048 | 1536 -> 8192, 1792 -> 4096. Finds `CAW.exe` as the process exe, a module, or an image mapping; the harness host does not need it (its `new` step skips the dialog) and the log says whether it was found there |
| `PhysicsRoot` | `Sims3Common.dll` (stamp `0x52334CBE`, size `0xCF9000`) `0x10ABF334` in `.rdata` = 4096.0f; the only reference is `fld dword [0x10ABF334]` at `0x10477547` (bytes `D9 05` + address; full-image scan) | 4096 -> 8192, as atlas.asi B1 |
| `PaintIndex` | the game's 7 paint sites, found in CAW with the same code and stack layout: reader 1 index `0x101F3484` (in `0x101F3190`), reader 2 index `0x101F37FA` (in `0x101F3560`, version branches below 2 / 3 as the game's second reader), header bound `0x101EFBB5` (`cmp esi, 0xA5FF0300` in `0x101EFB50`), saver 1 tag `0x101F110B` (map = `edi`, in `0x101F10E0`), saver 2 tag `0x101F12C4` (map = `esi`, in `0x101F12A0`), flag-byte writes `0x101F0F4C` / `0x101F0F75` (in the per-layer writer `0x101F0DE0`, tile index in `esi`) | `world8192.cpp` reused as is (`World8192InstallCaw`): same stubs and format v4 of docs/026 §3.1. CAW addresses: read helper `0x101D7960` (thiscall: reads through ctx `+8`, ANDs into ctx `+0x14`, as the game's `0x5FE380`; first 13 bytes checked), write `0x10911800` (cdecl, returns 1 = ok), read-fail exits `0x101F3525` / `0x101F3881`. Tile count at map `+0x18` (both readers compare the index with it). The save guard against player saves and small routing graphs is game-only: CAW writes world files only, so v4 whenever the map has more than 65,536 tiles |

How the sites were found and checked [verified]: capstone over the copy in sims3-modernization `game-copy/caw/`
(same SHA-256 as `caw-copy/`): tag constant `0xA5FF0300` pushed at exactly the two header writers and compared
in one header check; the two index joins (`movzx [esp+0x12]`, `movzx [esp+0x13]`, `shl 8`, `add`) each preceded by
the read-fail `cmp byte [esp+ok], 0; je` with the game's very offsets (`0x58` / `0x54`, rel `0xA1` / `0x87`); the tag
slot in each reader traced from the header-check call (`+0x2C` / `+0x20` at the site's depth) with no other write
to it in either function. Both savers' map is the object at `[owner + 0xC]` that the loader passes to reader 1
[verified]; that it is the same class with the tile count at `+0x18` is [inferred] from the reader's compare.

Self-check (`node tools/caw/caw-b7.ts check`, refused while TS3W / TS3 runs): rundll32 maps the CAW copy's
`Sims3Common.dll` (no imports, no DllMain) and `CAW.exe` as images. **PASS, 6 of 6 cases**: log fallback to the
Documents folder; lazy forward (`timeGetTime` through an emptied slot); missing export (exception `0xE0CA7B01`, slot
stays empty); load notification (engine not mapped, registration, probed with a system DLL the process had not
loaded, since a mapping without DllMain sends no notification); install of all three switches (SizeList, PhysicsRoot,
w8192 self-check 212 checks, PaintIndex 7 of 7 sites); second install sees its own bytes. winmm forwards 193 of 193.

Not proven until a CAW run: that the player-mode proxy loads (I-009-1), that the engine's save writes version 4 at
8192 m through the stubs, that CAW's own reader reopens it, that the size list in a live `CAW.exe` is the copy the
dialog reads, and CAW's routing writer at 8192 m (14-bit field, docs/008 §2.5, unread).

## 4. Logging (Rodney's rule, 2026-11-26)

| Line | Where |
|---|---|
| Start: version, init path, process, ini, log place, switch values read back, winmm forwards found | `caw-b7 0.2.0-caw-b7 start: init from <first winmm call (export) / AtlasCawInit (harness path)>, ..., log <beside the DLL or ATLAS_CAW_B7_LOG / fallback (DLL folder not writable)>, switches read back ...` |
| Install path | `caw-b7 install: Sims3Common.dll already mapped at 0x... (path: direct)` / `not mapped yet, waiting for its load (path: load notification)` then `loaded at 0x..., installing now (path: load notification)`; `FAILED` when the registration fails |
| Forward faults | `caw-b7 winmm forward <name> (ordinal N): FAILED, the system winmm has no such export; raising 0xE0CA7B01` |
| One line per patch applied or refused, with the byte check | `caw SizeList: installed ... (expected 256..2048 matched ...)` / `SKIP bytes differ (found ...)`; `caw PhysicsRoot: ...`; `w8192 caw PaintIndex <site> 0x...: installed (N bytes, expected bytes matched, read back ok)` / `skipped (bytes differ; found ...)`; group line `7 of 7 sites installed`; summary `caw-b7 summary: N of M switches installed` |
| Counters, no per-tile lines | `w8192 counters: ... tags written v3 N v4 N, wide tiles written N ...` every 15 s when moved |
| Repeats | identical consecutive lines: first 3, then `(previous line repeated N more times)` |
| Detail behind a switch | `Verbose=1`: where `CAW.exe` was found, how many image mappings were searched |
| Host | `b7 load path= ms= error=0 init=1` / `b7 fail ... error= init=` (the runner judges a `b7 fail` run VOID: nothing about CAW was tested); every step `step begin` / `step end n op ok ms detail` (road: pieces, joined, snapped, roads; routing: dirtyAfter; open / save: size, lots, roads, save log), failures with their reason in `detail`; exceptions, crashes, hangs with the step number (docs/009) |
| Verdict | the runner judges each run's `runN-caw-b7.log` with `b7Judge`: start line present, switches read back as the job set them, every switch on has its installed line, no FAILED / PARTIAL / self-check FAIL; with `playerPath` also `init from first winmm call`; plus step `expect` keys |

## 5. Jobs (all dry-run ok; none run)

| Job | What | Machine |
|---|---|---|
| `strip-road-4096.json` | flat 4096 m, the strip template's 4 lots, road 217 pieces crossing z 2048, routing, save, reopen, `roads=217` read back | quiet, ~5 min |
| `stitched-4096-lots.json` (docs/017, unchanged) | runnable as is | quiet, ~5 min |
| `stitched-4096-gates.json` | stitched terrain, 4 lots, gate junction on seam z 2048 at x 3100, two roads snapped to it, routing, save, reopen, sea 29, save | quiet, ~6 min |
| `world-8192-b7.json` | `b7` all on; flat 8192 m, lots at (500, 500) and (6000, 6000), road 341 pieces across 4096, save (v4 paint), reopen with the DLL | quiet, 30-60 min, `timeoutMin` 150 per run; memory risk (address space limit 3,900 MB in the job) |
| `player-path-b7.json` | `b7` all on, `playerPath`: CAW copied to `<out>\caw-player` (never into `caw-copy/`), DLL beside `CAW.exe` as `winmm.dll`, ini beside it, no env; flat 2048 m, lot, save, reopen. Judged: start line `init from first winmm call`, all switches installed | quiet, ~10 min plus a 294 MB copy |
| `mr2-regions.json` | `--var regions=<root>\InstalledWorlds --var set=<Set>`: per region open, `routing`, save as `routed-<name>.world` | quiet, ~5 min per region, `timeoutMin` 100 per run (one run per region) |

For MR-2 a split output exists in the scratch folder of this session (`AtlasFlatRt`, four 2048 m regions from
`AtlasCawFlat_4096.world`, made with the region-files branch tools); any other split works the same.

## 6. Claims

| ID | Claim | Evidence | Verdict |
|---|---|---|---|
| V-032-1 | CAW's road tool lays roads through `CmdCreateRoadSpline` / `CmdConnectRoadPorts` / `CmdCreateRoadIntersection` on the undo stack; knots at 0 / 40 / 60 / 100 % | decompile of `NewRoadTool`, the commands, `WorldTerrain` | verified |
| V-032-2 | CAW's `Sims3Common.dll` has the game's paint sites with the same bytes and stack layout at 7 sites (addresses §3) | capstone, byte checks; self-check install on the real image | verified |
| V-032-3 | Physics root `0x10ABF334` has one reader, `fld` at `0x10477547` | full-image scan for the address | verified |
| V-032-4 | The size list at RVA `0x17E70` is 256..2048 in the copy's `CAW.exe` | self-check on the mapped image | verified |
| I-032-1 | Snapping a road's first piece (port 0) to a junction works like the tool's last-piece snap | symmetry of the API; not run | inferred |
| I-032-2 | Saver map class = reader map class (tile count at `+0x18`) | same owner field `[+0xC]`, reader compare | inferred |
| I-032-3 | The harness host maps `CAW.exe` as an image (SizeList there) | not checked; the log line says | inferred |
| I-032-4 | The harness path (DLL loaded after the engine's init, `AtlasCawInit`) shows what a player gets (DLL loaded by the loader before the engine's init, first winmm call) | different time and caller; the player path still runs the host, not a plain `CAW.exe` process; `player-path-b7.json` checks the loader-time install | inferred |
| I-032-5 | No engine code reads the physics root before the first winmm call | the root is read when the physics world is built; not traced | inferred |
