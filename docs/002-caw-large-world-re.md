# 002. CAW static pass: layout, world-size limits, world files, memory, WS-0 recipe (2026-11-26)

Static analysis only, on our own copy of the installed Create a World tool (`<CAW install>`, copy in an ignored
folder). No CAW or game run. Managed code read from an `ilspycmd` decompile (local only); native code read from
`Sims3Common.dll` disassembly (preferred image base `0x10000000`, all native addresses below are in that DLL).
Game-side addresses (TS3W.exe, Steam 1.67) are quoted from sims3-modernization docs/320 §1 and not re-read here.

Tags: **[verified]** = read in the header, decompiled code or disassembly of our copy; **[inferred]**; **[community]**.

## 0. Short answers

1. **Layout:** CAW.exe is a 32-bit .NET 2.0 editor, already Large Address Aware. The engine is one native DLL,
   `Sims3Common.dll` (13.2 MB), called through 1,044 P/Invokes from `CSHostWrap.dll`. Nothing is shared with TS3W.exe
   as a file; the DLL is the same engine code built as a library (same resource types, same World field offsets).
2. **World size:** the only size gate is in the editor UI: a list of eight allowed heightmap sizes (256..2048 in 256
   steps) checked when the file dialog closes (`NewWorldDialog`, FileOk handler). The native `World::InitFromImage`
   (`0x10240110`) accepts any image of 1 x 1 or larger and stores the pixel size as the world size. No 2048 m placement
   constant exists in the native code: lot placement checks the four corners against the world bounds fields. Lot
   size is capped at 64 x 64 (`LotWrap_GetMaxSize 0x1036BD80` returns 0x40). The format caps are the game's
   (docs/320): 4096 m blend-map tile index, 4096 m physics quadtree root, 8192 m routing chunk index.
3. **World files:** a CAW world is `<name>.world` (a package) plus `<name>\Layers\*.layer`, `<name>\Lots\*.lot`,
   `Config` and `World.ini`; export merges them into one package and wraps it as a Sims3Pack. Size lives in
   0x90624C1B (bounds), 0x2AD195F2 (heightmap), 0x9063660D, 0x06CE4804; routing in 0x05CD4BB3.
4. **Memory:** 4 GB address space at most (LAA is set, the process is forced 32-bit). Export merges packages inside
   the CAW process; Edit in Game starts the game as a second process.
5. **WS-0:** build it at **2048 x 2048 m in stock CAW, no patch**. That already covers every far-Sim band (150 / 200 /
   450 m) with room to spare. A 4096 m world needs one managed gate lifted (or bypassed by swapping the PNG after the
   dialog check) and is unproven past that point; keep it as a second step (§6.3).

## 1. Binary layout

| Binary | Size | Kind | Notes | Tag |
|---|---:|---|---|---|
| `CAW.exe` | 2.57 MB | .NET, PE32 x86 | COFF characteristics 0x122: **LAA bit set**; CorFlags 0x3 (IL only + 32-bit required); imports only `mscoree.dll`; built 2013-09-13; namespaces `WorldBuilderCS`, `Sims3.CSHost` (World, Lot, Layer, ObjectManager wrappers) | [verified] header |
| `CSHostWrap.dll` | 0.47 MB | .NET, 32-bit required | the P/Invoke layer: 1,044 `DllImport("Sims3Common.dll")` (`WorldWrap_*`, `LotWrap_*`, `WorldTerrainWrap_*`, ...) | [verified] |
| `Sims3Common.dll` | 13.2 MB | native x86, MSVC 8 (`MSVCR80` / `MSVCP80`) | the engine: 2,719 exports; imports `d3d9`, `d3dx9_31`, `dbghelp`, `mscoree`; LAA bit not set (a DLL takes it from the exe) | [verified] |
| `Sims3PipelineHelper.dll` | 5.3 MB | native x86 | asset pipeline helper (13 P/Invokes) | [verified] header; role [inferred] |
| `SimIFace.dll`, `ScriptCore.dll`, `Sims3Metadata.dll`, `Sims3Pipeline.dll`, `ToolUtil.dll`, `GameEngine.dll`, `SharedDotNet.dll`, `LDAL.dll`, `DbDataLayer.dll`, `DBDataLib.dll`, `Sims3MetadataToolsOnly.dll` | 2.3 MB | .NET | tool-side builds of the script interface and package tools (`PackageTool`, `ToolMerge`, ...) | [verified] headers |
| `DotNetMagic.DLL` | 1.1 MB | .NET (2005) | third-party docking UI | [verified] |

- No mixed-mode assembly: every managed file is IL only; `CSHostWrap.dll` is plain P/Invoke, not C++/CLI (corrects the
  open point of docs/001) [verified].
- Shared with the game: **no file**. TS3W.exe is one static exe; CAW carries the engine as `Sims3Common.dll`. The same
  engine is recognisable by the resource type ids (§3) and by the World object layout: bounds at `+0xB4 / +0xB8`
  (min x / z), `+0xBC / +0xC0` (max), `+0xC4` (houseboat strip), `+0xCC / +0xD0` (size), the offsets docs/320 lists for
  the game's world manager [verified both sides]. Function addresses do not carry over.
- Config: `worldbuilder.ini` (`[WorldBuilder] NoOfBackups = 5`, `[Routing : WorldBuilder] WB Lot Edge Density`,
  version 1.19.6.024037), `Default.ini` (cache budgets, §4), `usertool.config.xml` (data folders under
  `UserToolData`). A `WorldBuilder.local.ini` override is named in the ini comment [verified text; that the shipped
  build reads it is inferred].
- User mode is a compiled-in static (`WorldBuilderMainForm.sbIsUserWorldBuilder = true`); the EA-internal paths
  (source control, free height scale, `-localTestWorldExport`) are still in the code behind it [verified].

## 2. World-size limits

### 2.1 Where the size comes from

- New world: `WorldBuilderMainForm` opens `NewWorldDialog`, then calls `World.InitFromImage(file, heightScale,
  gridScale, base texture, terrain type, key)` -> `WorldWrap_InitFromImage 0x10996740` -> `World::InitFromImage
  0x10240110` [verified].
- The dialog's Browse button installs a FileOk handler that rejects a non-square image, a width not in
  `{256, 512, 768, 1024, 1280, 1536, 1792, 2048}` and a non-PNG (`NewWorldDialog.cs`, the `mBrowseButton_Click`
  lambda). **This list is the whole 2048 limit of the editor.** The path text box is read-only, so the path cannot be
  typed; OK only checks that a path is set. The file is opened again by the native loader at OK time, not kept from
  the check [verified].
- Height scale: 100 / 200 / 300 from a drop-down list in user mode; grid scale is fixed at 1.0 (no control) [verified].
- `World::InitFromImage 0x10240110`: loads the image (`0x1025DDC0`, PNG through libpng), fails only when width or
  height is below 1, then writes min = 0, size = pixel width / height (`+0xCC / +0xD0`) and max = size x grid scale
  (`+0xBC / +0xC0`), and builds weather, sky, terrain (`0x10259DD0`), road network and sea. **No upper bound and no
  multiple-of-256 check at this level** [verified]. The terrain data init below it (`0x10259DD0` -> `0x101FE600`, Ghidra
  decompile) has no size compare either: it allocates the heightmap at (width + 1) x (height + 1) samples
  (`0x10069BC0`) and sizes the blend map with `0x101F3130` as ceil(w / 16) x ceil(h / 16) tiles, no cap [verified].
  The allocator and the per-cell geometry build under it are unread (§7).
- Loading a world: `0x102390C0` reads 0x90624C1B into the same fields (`+0xB4`, `+0xB8`, `+0xCC`, `+0xD0`);
  `0x10234820` writes them on save [verified]. The field layout matches the game reader at TS3W `0xC65E00`.

### 2.2 Limits table

| Limit | Where | Value | Patchable? | Game side (docs/320) | Tag |
|---|---|---|---|---|---|
| Heightmap size list | `NewWorldDialog` FileOk handler (managed) | 256..2048 step 256, square, PNG | yes: one IL edit (add 4096 to the list or skip the check); or no patch: pick a valid PNG, replace the file before pressing OK | none (the game reads the size from the file) | [verified]; the file-swap path is [inferred] from the code order |
| Native world size | `World::InitFromImage 0x10240110` | >= 1 x 1 | nothing to patch | u32 metres | [verified] |
| Lot placement | `WorldWrap_IsValidLotLocation 0x10998B10` -> `0x1023EDD0` | each of the four corners must lie inside `[min, max)` on x and `[min, max + strip)` on z, then no overlap with any lot rectangle | data-driven, no constant | same fields | [verified] |
| "No objects past 2048 m" (SandrineD, MTS 453513) | - | no 2048.0f in `Sims3Common.dll` except the houseboat strip (`0x10A7ED94`, read once at `0x1023A84A` in the World constructor into `+0xC4`) | not a constant. Her resource list lacks 0x90624C1B and 0x06CE4804, so the bounds stayed 2048 and every bounds check refused the new area | not in TS3W either | scan [verified]; cause [inferred] |
| Lot size | `LotWrap_GetMaxSize 0x1036BD80` | 64 (returns 0x40; `PlaceNewLotTool.sMaxLotSize`) | one byte, but lot grids and the game assume it; do not touch | 64 | [verified] value |
| Lot count | - | no cap found in the managed code (no count check in `World.CreateNewLot`, `CmdPlaceNewLot`) | - | game caps are ours to measure (sims3-modernization docs/321) | [verified] managed; native `WorldWrap_CreateNewLot` unread |
| Blend / paint map 0x3D8632D0 | writer `0x101FA0F0`, reader `0x101F3190` (16-tile check as in the game loader) | 16 x 16 m tiles, u16 tile index = **4096 m** | format limit, shared with the game | same cap at TS3W `0xC23BD4` | [verified] reader: the tile index is two bytes, checked against the tile count (`+0x18`); init `0x101F3130` gives 65,536 tiles at 4096 m, so the index fits exactly. Writer unread [inferred same] |
| Physics LooseQuadTree | 4096.0f at `0x10ABF334`, read once at `0x10477549` (next to the `Physics/Realm/LooseQuadTree` tag use `0x104774F9`) | root **4096 m** | one float, same as the game | TS3W `0xFEFBCC` | [verified] |
| Routing graph 0x05CD4BB3 | sites `0x10232EB8`, `0x1046217C`, `0x10462683` | 16-bit chunk index = 8192 m | format limit | same | ids [verified]; index width from docs/320 |
| Scene quadtree (culling) | - | game default box 0..2048 m, soft | ini key on the game side | `SceneQuadTree=4096,512,7` | CAW side not located (§7) |
| Terrain max height | drop-down | 100 / 200 / 300 | list is a UI choice in user mode | - | [verified] |
| Undo depth | `UndoManager.StackSizeLimit`, terrain `SetUndoStackLimit` | 10 in user mode | - | - | [verified] |

**Reading:** CAW has no native world-size cap below the format caps the game also has. Up to 4096 m the blocker is
one managed list. Past 4096 m the formats themselves must change (CAW writer and game loader together).

## 3. World file output

- On disk while editing: `<name>.world` (a package written by `WorldWrap_Save 0x10998860`) and a folder `<name>\`
  with `Layers\*.layer` (one package per layer / object manager), `Lots\*.lot`, `Config\`, `World.ini`,
  `CharacterImport.xml`; `NoOfBackups = 5` rotating backups on save (`World.Save` -> `BackupWorld`) [verified,
  `Sims3WorldPackagerCmd`, `World.cs`].
- Export (`World.ExportWorld` -> `Sims3WorldPackagerCmd.Run`): writes a batch of package-tool commands and runs them
  **in process** in user mode (`RunUserModePackageTools`: create, merge world + `*.layer` + `*.lot`, add config tables
  and `World.ini`, delete every resource of type 0x0477BD6A, compact), 20 min timeout constant, then
  `ContentManager.ExportWorld` wraps the single package as a Sims3Pack [verified].
- Edit in Game: saves, then starts the game exe with `-worldFile:<path> -editInGameMode:true -campos -camtarget
  -speed:0 -noObjMgrsFile: ...` as a separate process [verified]. CAW itself also parses a `-worldFile:` argument
  (`WorldBuilderMainForm`, command-line loop) [verified text; effect unread].
- Resources that carry size, terrain, lots and roads. The type ids are present in `Sims3Common.dll` at the listed
  sites; field meanings are the game-side decode of docs/320 §1.1:

| Type | Content | CAW sites | Tag |
|---|---|---|---|
| 0x90624C1B | world bounds (min x / z f32, size x / z u32 metres) and the lot / layer list | read `0x102390C0`, write `0x10234820` | [verified] |
| 0x2AD195F2 | heightmap (w, h = size + 1, scale, u16 samples) | `0x101FA770`, `0x101FA82D`, `0x101FD23E` | ids [verified] |
| 0x3D8632D0 / 0x05DA8AF6 | blend (paint) map / world-builder layer map | `0x101FA154`, `0x101FD124` / `0x101FA048`, `0x101FD184` | ids [verified] |
| 0x9063660D | terrain paint / cell grid header (WTXT) | 5 sites `0x101FB4EB`.. | ids [verified] |
| 0x06CE4804 | second copy of the size (u32 @28 / @32) | `0x10242403`, `0x10243994`, `0x10243B0B` | ids [verified] |
| 0x033B2B66 / 0xAE39399F | per-256 m terrain cell resources (geometry LODs) | 8 / 13 sites | ids [verified] |
| 0x05CD4BB3, 0x044735DD, 0x06DC847E | routing graph, per-cell routing list, 4 m grid | 3 / 2 / 9 sites | ids [verified] |

- Roads: the road network object (`World/RoadNetwork`, constructor `0x101457A0`) is built in `InitFromImage` and
  saved with the world; routing is rebuilt by `WorldWrap_RebuildRoutingData` (the editor tracks
  `RoutingDataNeedsRebuild`) [verified names; road resource type not identified, §7].
- What the game reads at load is the merged package: bounds from 0x90624C1B, then the terrain, routing and lot
  resources above (docs/320 §1.1-1.2).

## 4. CAW memory

- **Address space:** PE32, 32-bit required, LAA set: 4 GB on 64-bit Windows, shared by the CLR heap, the native engine
  heap, D3D9 and file mappings [verified header]. No 4 GB patch is needed (the common advice to "4 GB patch CAW" is
  already done in this build).
- **Budgets in `Default.ini`:** `[Resources] CacheBudget` 200 MB; `[CAS]` compositor caches 100 MB + 3 x 500 MB;
  `[Script] HeapSize = 30720` [verified text; how much is reserved up front is unread].
- **Likely peaks** [inferred from the code paths, none measured]:
  1. Export: the merge runs inside CAW on top of the loaded world (world + every layer + every lot in one package,
     then compact).
  2. Save with many layers: each save also copies the previous files into a backup folder (disk, not memory, but 5
     copies of a large world).
  3. Routing rebuild and terrain paint with undo (10 terrain undo steps kept).
  4. Global-layer objects: every tree and effect is a live game object in the editor scene.
- [community] Large worlds crash CAW on memory during save / export, not on a size check (docs/320 §1.3).
- **Workarounds:** export right after a fresh start with the world loaded once; keep layers few and large objects
  sparse; lower the compositor cache sizes in a local ini if the load log shows address-space pressure [inferred];
  build lots in separate sessions; keep Edit in Game sessions short (the game then holds the world a second time in
  its own process). A crash-free 4096 m edit is unproven.

## 5. WS-0 recipe

### 5.1 Stage A: 2048 m, stock CAW, no patch (recommended first build)

Why 2048 m is enough for the far-Sim work: the bands are 150 / 200 / 450 m (sims3-modernization docs/324); a 2048 m
map gives straight distances up to ~2000 m and ~2900 m across.

1. Heightmap: 2048 x 2048 PNG, 16-bit grey, flat land at one height with a sea strip along one edge (ocean, ports,
   houseboats) and one low ridge that splits two districts (forces long routes). Max height 100.
2. New World -> Lush, the PNG. Paint with 2-3 layers only.
3. Roads: one ring road, a grid in each district, one long connector between districts, one bridge. Sidewalks on all
   of them (NPC walking routes).
4. Lots (max 64 x 64): a "home" block for the test household in one corner; residential lots in rings at ~150 m,
   ~200 m, ~450 m and > 1000 m from it (20-30 x 30 lots, 30+ per ring); community lots and rabbit holes both near
   the home block and at the far end; 4+ houseboat lots and 2 ports on the sea strip. Target >= 150 lots.
5. Global layer: sparse trees, spawners near the far lots. One extra layer for objects that tests remove.
6. Rebuild routing, save, check the routing overlay for unreachable lots, then File -> Export.
7. Install the Sims3Pack; build the test save in game (households placed on the ring lots through Edit Town or the
   harness; household houses from the game library). The test save stays outside git.

Effort: heightmap + checks by an agent ~30 min; the CAW hand work is Rodney's (a few hours for 150 lots), unless
the CAW harness (PLAN task 2) drives `Sims3.CSHost.World` (`InitFromImage`, `CreateNewLot`, `Save`, static
`ExportWorld`) from code. Whether that works without the main form is open (§7).

### 5.2 Stage B: 4096 m (after stage A loads and measures)

Two routes, not exclusive:

- **Generator route (exists):** grow the stage-A export with sims3-modernization `tools/world-gen.ts grow --size
  4096`. Lots stay in the original quadrant; new terrain is empty.
- **CAW route:** create at 4096 directly. Needed: the size-list gate (§2.2: file swap, or an IL patch kept in this
  repo behind our own launcher, never in the install). Unknowns before it can be called reliable: terrain init and
  cell build at 4097 samples per side, the blend-map index exactly at its limit, routing rebuild time, CAW memory
  with 4x terrain (§7). First check is cheap: create, save, reopen, read the size fields of the saved `.world`.
- Game side for either route: `SceneQuadTree=4096,512,7`, and the two caps that sit exactly at 4096 m (docs/320).

### 5.3 What must be patched

| Target | Patch | Needed for |
|---|---|---|
| nothing | - | stage A (2048 m) |
| `CAW.exe` `NewWorldDialog` size list | add 4096 (or bypass by file swap) | stage B CAW route |
| formats 0x3D8632D0, physics root | wider index, larger root, in CAW and the game together | > 4096 m only |

## 6. Method notes

- The REA Ghidra provider on Windows opens PE applications only and refused the DLL, so the native reads here come
  from a capstone script over the export table (exports name every `*Wrap_*` entry point) plus string and constant
  reference scans. A full Ghidra import of `Sims3Common.dll` finished late in the pass (project next to the local
  copy) and gave the decompiles of §2.1 and V-002-10 / 11; the rest of §7 can use it.
- Managed reads: `ilspycmd` project decompile of `CAW.exe`, `CSHostWrap.dll` and the tool assemblies.

## 7. Open

Round 2 (docs/005, 2026-11-26) answered items 1-5 and corrected item 2: the layer saver's entry is `0x1006D310` and
its error message comes from a failed file swap, not from a failed object write. The writer named in item 3 is
`0x101F10E0`; `0x101FA0F0` is the loader. Items 6-9 are still open.

1. Below terrain data init: heightmap allocation `0x10069BC0` and the per-256 m cell / geometry build at 4097
   samples (init itself is read, §2.1).
2. Layer save refusal SandrineD saw. The layer saver (function at `0x1006D540`) copies the layer's object records
   from the old file into memory, writes a `.temp` file and, on any failure, restores the old file and logs "Error
   saving layer" [verified strings and order]. No size compare was seen in a constants scan, so the refusal is a
   failed record or object write, not a cap [inferred]; which write fails for objects outside the bounds is unread.
3. CAW writer of 0x3D8632D0 (under `0x101FA0F0`): confirm it writes the two-byte tile index the reader expects.
4. Scene quadtree box in `Sims3Common.dll` and whether CAW reads the same ini key.
5. Lot count or id limits: `WorldWrap_CreateNewLot` -> `0x102323F0` only allocates and calls the lot init
   `0x10093900` (no count check there, [verified]); the init and the world's lot list are unread.
6. Road network resource type and its size fields.
7. Can `Sims3.CSHost.World` be driven without the main form (headless build / save / export for the CAW harness)?
8. What `Default.ini` cache budgets reserve at start; measured CAW memory on a 2048 m world.
9. Whether the file-swap bypass works in practice (needs one CAW run).

## 8. Claims

| ID | Claim | Evidence | Verdict |
|---|---|---|---|
| V-002-1 | CAW.exe is PE32, IL only, 32-bit required, LAA set | COFF characteristics 0x122, CorFlags 0x3 | verified (header) |
| V-002-2 | The editor's only world-size check is the eight-entry list in the `NewWorldDialog` FileOk handler | decompiled `NewWorldDialog`, `WorldBuilderMainForm` new-world path | verified (decompiled) |
| V-002-3 | `World::InitFromImage 0x10240110` rejects only sizes below 1 and stores pixel size at `+0xCC / +0xD0` | disassembly | verified |
| V-002-4 | Lot placement validity is a bounds test on `+0xB4..+0xC4` plus lot overlap; no constant | `0x1023EDD0` | verified |
| V-002-5 | Max lot size 64 | `LotWrap_GetMaxSize 0x1036BD80` | verified |
| V-002-6 | 0x90624C1B is read at `0x102390C0` and written at `0x10234820` with the game's field order | disassembly | verified |
| V-002-7 | The only 2048.0f read in `Sims3Common.dll` is the houseboat strip in the World constructor | float reference scan of `.rdata` / `.data` against `.text` | verified (scan; doubles and integer compares not scanned) |
| V-002-8 | Physics quadtree root 4096.0f at `0x10ABF334`, one reader `0x10477549` | reference scan | verified |
| V-002-9 | User-mode export merges packages in the CAW process | `Sims3WorldPackagerCmd.RunUserModePackageTools` | verified (decompiled) |
| I-002-1 | SandrineD's placement limit came from stale bounds (0x90624C1B not replaced), not from a CAW constant | V-002-4, V-002-7, her resource list | inferred |
| I-002-2 | Replacing the PNG between the dialog check and OK creates a world of any size | V-002-2 (file reopened by the native loader) | inferred; one CAW run confirms |
| V-002-10 | Terrain data init `0x101FE600` has no size cap: heightmap (w + 1) x (h + 1), blend map ceil(w / 16) x ceil(h / 16) tiles (`0x101F3130`) | Ghidra decompile | verified |
| V-002-11 | The blend-map reader `0x101F3190` takes a two-byte tile index and checks it against the tile count | Ghidra decompile | verified |
| I-002-3 | A 4096 m world can be created by CAW once the list is lifted | V-002-3, V-002-10; docs/005 V-005-1..3, V-005-5 | verified (static, create and save paths; one run still to do) |
| I-002-4 | CAW's 0x3D8632D0 writer uses the game's u16 tile index | docs/005 V-005-5 (writer `0x101F10E0` -> `0x101F0DE0`) | verified |
