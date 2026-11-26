# 017. Package P0, next step: CAW-made 4096 m worlds as the load input (2026-11-26)

Follow-up to docs/014. Static work and tools only: **no game run, no CAW run.** The jobs of §4 are prepared and
dry-run; they wait for the game (a band rerun has it) and for the rule review of the harness branch. Static reading:
Ghidra on our Steam 1.67 `TS3W.exe` copy (image base `0x400000`); EA 1.69 not checked. No EA bytes or decompiled
code are quoted.

Tags: **[verified]** = read in the disassembly / decompile or in a file of this pass; **[measured]** = from a job
log (docs/014); **[inferred]**.

## 0. Result

| Question | Answer |
|---|---|
| Where are the CAW 4096 m worlds | `probe-out/caw/create-4096-20261126-155251/Atlas4096.world` (flat, 4 lots) and `probe-out/caw/stitched-4096-20261126-172217/Stitched4096.world` (stitched terrain, no lot); each with its folder `<name>\Layers`, `<name>\Lots` |
| How does a CAW save get into the game | `tools/world-pack.ts` (new) merges the save's `.layer` and `.lot` packages into the `.world` package; the result is copied to `Documents\...\InstalledWorlds` (docs/014 V-014-2). No CAW export step is needed for a load test [inferred, §1] |
| What sizes the cell table read at `0xC2C0D0` | The paint header **0x9063660D (WTXT)**: its size fields size the pointer table, its **cell records** fill it. A cell with no record stays null. The generator grew only the size fields (§2) |
| Does the CAW world have the full table | Yes: 256 records for 256 cells in both CAW worlds [verified, file]; they also carry the blend-layer id grid, so the pass at `0xC2C0D0` does not run at all (§2.3) |
| Who sends `0x55AF20C7` / `0xB577AA16` | The waiters themselves. Both are posts to the waiter's own handler, not broadcasts another system must send. docs/014 I-014-1 is wrong as worded (§3) |
| Jobs | queue `atlas-p0-caw-1126`: flat (ready), stitched with lots (needs one CAW job first) and one thin generator world with a uniform id grid (ready, §2.5); B1 off, B5 `SceneQuadTree=4096,512,7`; master set m1126b (§4) |
| 8192 m | CAW cannot make it yet: size list patch plus the paint and physics patches of docs/008 B7 (§4.3) |

## 1. Installing a CAW-saved world

- A CAW save is the world package plus one package per layer and per lot (docs/002 §3). File census of this pass
  [verified, `tools/world-pack.ts` and a type count]:

| | Flat `Atlas4096` | Stitched `Stitched4096` | Shipped Sunset Valley (exported form) |
|---|---|---|---|
| `.world` | 35.7 MB | 89.3 MB | 76.6 MB |
| Layer / lot packages | 2 / 4 | 1 / 0 | merged in |
| 0x9063660D cell records | 256 (version 12) | 256 (version 12) | 64 (version 11) |
| 0x3D8632D0 paint map | 4096 x 4096, 4 layers | 4096 x 4096, 4 layers | 2048 x 2048 |
| 0x06DC847E instance 1 (blend-layer id grid) | present, 5.0 MB | present, 5.0 MB | absent |
| 0x05DA8AF6 (layer map 0) | absent | absent | present |
| 0x06CE4804 (second size copy) | absent | absent | present |
| 0x0477BD6A | 1, empty | 1, empty | absent |

- CAW's export merges world + layers + lots into one package, adds its config tables and `World.ini`, deletes type
  0x0477BD6A and wraps the package as a Sims3Pack (docs/002 [verified, decompile]). The harness has no export step
  yet (docs/009 §8 item 4).
- **Route for P0: pack, do not export.** `node tools/world-pack.ts pack <name>.world <out>.world` does the merge and
  the delete. It refuses a key that is in two packages with different bytes and a save without lots
  (`--allow-no-lots` overrides). Then `node tools/world-gen.ts install <out>.world` (sims3-modernization) copies it
  to `InstalledWorlds`. Packed in this pass (outside git, `sims-3-modernization\game-copy\worlds\p0\`):
  `AtlasCawFlat_4096.world` (3,375 resources, 36.0 MB) and `AtlasCawStitched_4096.world` (3,103 resources,
  89.3 MB, no lots).
- **Is the bare saved `.world` loadable?** For the native load, yes [measured, docs/014 run 2: the lot-free CAW-form
  template reached `world load #1`]. But the lots live outside it, so the game sees a world with no lots and stays on
  the loading screen (docs/014 §3.1). The packed file is the form to test.
- Not in the packed file, compared with an export: config tables, `World.ini`, 0x06CE4804, 0x05DA8AF6. The game
  reads 0x06CE4804 by type id at four sites (`0x9AA3BA`, `0xC6E9A3`, `0xC6FD94`, `0xC6FF0B`); the last three are in
  record-copy routines (`0xC6FC50`, `0xC6FE10`: they copy the record into another package), the first is unread
  [verified ids; need for a new game: inferred no, because Edit in Game loads the save form]. Without 0x05DA8AF6
  every point inside the bounds counts as routable off-lot (sims3-modernization ledger I-107-27). If the first job
  fails on one of these, the fallback is the real export through a harness `export` step (1-2 h, one CAW job).
- **The stitched world needs lots.** `tools/caw/jobs/stitched-4096-lots.json` (new, dry-run only) repeats the
  stitched create with one empty lot per quadrant at four kept positions of the stitcher lot table, saves
  `Stitched4096L.world`, reopens and reads back 4 lots. Pack it to `AtlasCawStitchedL_4096.world`.

## 2. The terrain cell table at `0xC2C0D0`

### 2.1 Who sizes and fills it [verified]

- `0xC2C0D0` (blend-layer id pass) walks x over `+0x3C` and z over `+0x40` of the terrain data object, one step per
  metre, and takes the cell for (x >> 8, z >> 8) from the pointer table at `+0xBC` with the grid counts `+0xCC`
  (columns) and `+0xD0` (rows). Out of range gives a null cell as well; either way the cell's layer list
  (`cell+0x3C..+0x40`) is read without a test. That is the read of 0x40 at `0xC2C1B5`.
- All of these fields come from one loader, `0xC2DC70` (the routine docs/320 names by its inner address
  `0xC2E550`), which reads resource 0x9063660D:
  - header: version, then `+0x10`, **size x -> `+0x3C`, size z -> `+0x40`**, `+0x38`, `+0x34`;
  - version 7 only: the old path `0xC2DA80` makes one default cell per grid entry. It is the "fills every entry"
    routine of docs/014; it does not run for version 8 and later;
  - version 8 and later: a **cell count**, the cell array (`+0xAC`, 0x70 bytes each) sized to that count, the grid
    counts set to ceil(size / 256), the pointer table resized to columns x rows with **null entries**, then per
    record: x, z, width, depth, two centre floats, a layer-id list, and (version 11 and later) per-layer pass data.
    Each record writes its own pointer into every grid entry its rectangle covers. **An entry no record covers
    stays null.**
- So the table size comes from the WTXT size fields, and its content from the WTXT cell records.

### 2.2 Why the thin worlds crash [verified, file]

- `AtlasP0thin_4096.world` and `_8192.world` carry Sunset Valley's WTXT (version 11, 898,687 bytes) with **two bytes
  changed**: the size fields. The 64 cell records of the 2048 m template are all there is. The grid is 16 x 16
  (32 x 32), entries past column 7 / row 7 are null, and the pass reaches row 8 at z = 2048, x = 0: the measured
  fault.
- docs/014 I-014-2 (paint maps left at 2048) is **not** the cause: reads of the paint map are bounded by the map's
  own size. The missing piece is the cell records.
- The pass runs only when the world has no resource 0x06DC847E instance 1 and no cache file: `0xC2C4D0` first tries
  to load the two id grids (`+0x74`, `+0x84`) through `0xC2BE80` and computes them with `0xC2C0D0` only when that
  fails. Shipped Sunset Valley has no instance 1 (its 341 resources of that type have other instances), so EA worlds
  do run the pass at every load, as docs/008 §5 said.

### 2.3 The CAW worlds

- 256 records, one per cell, each with one layer id; the flat world has 9 cells with a pass block, the stitched one
  none. The paint map is 4096 x 4096. **The table is complete** [verified, `parseWtxt` of `tools/world-stitch.ts`].
- Both carry 0x06DC847E instance 1 (5,242,896 bytes = a 16-byte header, a 2048 x 2048 and a 1024 x 1024 byte grid),
  so the load takes the cached path and `0xC2C0D0` is skipped [verified path; that the game accepts CAW's payload:
  inferred, first job]. If the payload is refused the pass runs, on a complete table.
- WTXT version 12 against the game loader: the loader refuses only versions below 7; version 12 is what the four
  exported custom worlds of docs/004 carry [verified 004].

### 2.4 Growing the resource in the generator (for 8192 m)

Keep `tools/world-empty.ts` for 8192 m, where CAW has no path yet. Change in sims3-modernization `tools/world-gen.ts`
(`--wtxt size` today writes the two size fields only):

1. Parse the cell list of the template's WTXT (layout in `tools/world-stitch.ts` `parseWtxt`; for version 11 the
   same record frame: u32 record length, x, z, 256, 256, centre x, centre z, u32 n, n layer ids, u32 pass count and
   the pass blocks).
2. For every 256 m cell of the new size that has no record, append one: x, z, 256, 256, centre = corner + 128,
   **one layer id** (the id the template's flat area uses; 0 if unsure), pass count 0. Record length 33 bytes. This
   is the shape CAW writes for a flat cell.
3. Add the number of new records to the cell count. Size fields as today. Nothing else in the resource moves: the
   records are the last block.
4. Checks for `world-gen.ts check` and `world-empty.ts check`: cell count = (size / 256)^2, every grid entry covered
   exactly once, every layer id below the layer count. Self-check: grow a synthetic 512 m header to 1024 m and
   re-parse.
5. Cost at load: with no 0x06DC847E instance 1 the pass does size^2 lookups times the cell's layer count: 16.8 M
   steps at 4096 m, 67 M at 8192 m [verified loop bounds; time unmeasured]. Writing the grid resource ourselves
   would skip it; its header is four u32 (two sizes and two more fields, not decoded) (corrected 2026-11-26: decoded in §2.5 and docs/018 §4: 1, size x, size z, byte count of blocks), so that is a later step.

Estimate: 30-45 min for the generator change and checks; one load job (thin 4096 m) proves it.

**Built 2026-11-26 (docs/026 §9), not loaded yet:** `tools/world-empty.ts build ... --grow-paint` (in this repo's
`tools/world-stitch.ts`, `growWtxt` / `checkWtxt`, not in `world-gen.ts`). Version 12 headers only: the "same
record frame" of step 1 holds, but the version 11 header before the records does not parse with the version 12
layout, so an EA world as template is refused (docs/026 gap 10).

### 2.5 Shortcut built now: an all-uniform id grid (`--uniform-grid`)

docs/018 §4 decoded the world form of 0x06DC847E: a 16-byte header (1, size x, size z, byte count of the blocks),
one 4-byte entry and one byte per 4 m cell, then 16-byte blocks; an entry with the top bit set means "uniform, use
the byte" (`0xC2BCC0`, lookup `0xC2A1F0`). `tools/world-empty.ts build ... --uniform-grid` now writes that resource
with every entry uniform and every byte 0, the same bytes CAW writes for an unpainted world (5,242,896 bytes at
4096 m, 20,971,536 at 8192 m). With it `0xC2C4D0` loads the grids and never calls `0xC2C0D0` (V-017-4).

- Built: `AtlasP0thinU_4096.world` (109.2 MB, rules OK), job `atlas-p0-thinu-4096` (§4.1), dry-run only.
- [inferred] It removes the crash at `0xC2C1B5`. It does **not** fill the cell table: entries past the template stay
  null, and the other cell readers (`0xC2A470`, `0xC2A4B0` and their callers, docs/320 §1.2) have null handling that
  is not read. The job tells: PASS = the grid is enough for a load; a crash elsewhere names the next reader, and
  §2.4 is then required rather than optional.
- Side effect: the id grid is the terrain type map of docs/015 §1.3, so the whole world, the template quadrant
  included, reports id 0. Fine for a load test, not for a shipped world.
- For 8192 m this is the route until CAW can make that size (§4.3): same switch, plus B1.

## 3. The two load waits: who sends the messages

- Both waiters call the same message-server method (vtable `+0x1C`) with (id, handler, 0, reference). The same call
  shape is used with a null handler to broadcast (`0xEC1B30`, id `0x08EF0462`). With a handler it queues the message
  **for that handler only**; it is delivered when that server is pumped [verified call sites; "queued, not
  immediate" inferred from the handlers re-posting to themselves].
- **0x55AF20C7, detailed lots** [verified]: posted by `World_WaitForDetailedLots` (`0x78F1A0`, at `0x78F219`) to its
  own `DetailedLotMonitor`, on the server `0x7692C0` returns. The handler `0x792FB0` walks the lot list
  (`0xC68960`); when the predicate `0x789370` says a lot is not ready it **posts the same id to itself again**
  (`0x789160`: the other two places the id appears, `0x78917E` and `0x789195`), otherwise it resumes the script
  task (`0x78E8F0`). So it is a poll loop. With an empty lot list the first delivery resumes at once.
- **0xB577AA16, scene readiness** [verified]: posted by `GameUtils_WaitForSceneReadiness` (`0xEC1C10`, at
  `0xEC1C7F`) to its own `SceneReadyNotifier`, on the server `0x44C470` returns (the other use of the id, `0xEC1BAC`,
  is `GameUtils_EnableSceneDraw` posting to its own object). The handler `0xEC1860` asks the scene manager for a
  readiness job (`0x6EEC60`: entry in the list at scene manager `+0x4F8`, with a deadline of now + 60 s) and sets
  the job's callback to resume the script (`0xEC1940`). If the scheduler gives no job (`0x6EEC60` returns null)
  nothing resumes the script.
- **No third party sends either message**; the ids appear nowhere else in the image as code or data [verified, byte
  search]. An "add a sender" fix does not exist.
- **Where an empty world can still hang** [inferred, in order]: (a) the lot predicate `0x789370` keeps answering
  "not ready" for a lot that exists but never gets its detail (run 1 logged `1 lot` for the world with no lot
  records), so the monitor polls for ever; (b) the readiness list at `+0x4F8` is not serviced while the loading
  screen is up and nothing draws; (c) the first of the three waits (frame evaluation), not read here.
- **Cheapest check, no bisect:** one empty-world job with a hang capture taken at 120 s on the loading screen, and
  the count of script-task resumes; or read `0x789370`'s two early calls (`0xD432E0`, `0xAB1860`) and the servicing
  of `+0x4F8` statically (about 1 h). Low priority: every P0 world now has lots.

## 4. Jobs

All in sims3-modernization, branch `feature/atlas-p0-load-1126` (worktree `s3m-atlas-p0-1126`). **Dry-run only.**

### 4.1 Queue `atlas-p0-caw-1126` (new)

| Job | World | Switches | State |
|---|---|---|---|
| `atlas-p0-cawflat-4096` | `AtlasCawFlat_4096.world` (packed, 4 lots) | atlas.asi `PhysicsRootM=0` (B1 off), Default.ini `[Config] SceneQuadTree=4096,512,7` (B5) | world packed; ready to run |
| `atlas-p0-cawstitched-4096` | `AtlasCawStitchedL_4096.world` | same | needs CAW job `stitched-4096-lots` (about 3 min) and a pack first |
| `atlas-p0-thinu-4096` | `AtlasP0thinU_4096.world` (generator, thin, uniform id grid, §2.5) | same | world built; ready to run |

- Pins: master set m1126b (ts3native 0.36.306-m1126b asi + ini, ts3fixes m1126b, agent m1126), atlas.asi 0.1.1-p0
  with its sha256 in the job (`extraAsi.sha256`).
- Each job: menu, `load_world` in live mode, in world within 10 min, about 2 min of camera poses (origin quadrant,
  far corner, far x and z edges), quit. Read: load step time, memory lines, script errors, crash or hang capture.
- Read-backs: ts3native version line; `atlas.log` version line, `physics root: off`, and
  `scene quadtree: root 4096 x <y> x 4096 m, depth 7`; queue.ts logs the merged `SceneQuadTree` line as read back
  from `Bin\Default.ini`.
- Prep and clean-up commands are in the queue note. No bisect on a failure: static triage first.

### 4.2 Queue `atlas-p0-load-1126` (repinned)

The three thin-world jobs of docs/014, now on m1126b with atlas.asi 0.1.1-p0 and the quadtree rule. The 4096 and
8192 jobs keep crashing until §2.4 is in the generator; rerun them after that.

### 4.3 What CAW needs for an 8192 m world (docs/008 B7)

| Item | Needed for | State |
|---|---|---|
| Size list in the loaded `CAW.exe` image (docs/009 §7: proxy `winmm.dll`, 32-byte block at RVA `0x17E70`) or the PNG-swap route of docs/005 §6 | creating at 8192 m at all | designed, not built |
| Paint writer `0x101F0DE0` and reader: 2-byte tile index wraps past 65,535 tiles (4096 m) | any paint past 4096 m; an unpainted flat world may save without it [inferred] | needs the wide format of docs/008 B2 in CAW and in the game together |
| Physics root `0x10ABF334` (4096.0 in CAW as in the game) | placing or picking a lot past 4096 m | data write in the proxy, as B1 |
| Memory: 8193 x 8193 heightmap is 134 MB plus working copies in a 4 GB process | create and save | unmeasured; docs/008 expects per-quarter builds joined by the stitcher |

So a CAW-made 8192 m world is at least the proxy (3-5 h, docs/008) away, and its paint needs B2. Until then the
8192 m load test uses the generator with §2.4, and CAW stays at 4096 m per quarter.

## 5. atlas.asi 0.1.1-p0: scene quadtree read-back

- `0xEC9CD0` makes the scene manager, reads the config key `SceneQuadTree` by name (`0x58B160`) and builds the
  quadtree through `0x6E8360` -> `0x6E4770` -> `0x7057B0`: box size at quadtree `+0x30 / +0x34 / +0x38`, depth at
  `+0x60` [verified]. Defaults without the key: 2048 (`0x10795A8`), depth 6.
- The module starts one helper thread that waits (up to 300 s) for the scene manager pointer at `0x11D1860`
  (written by `0x6E8340`), follows `[+8]` then `[+0x2C]` to the quadtree and logs
  `scene quadtree: root X x Y x Z m, depth D` once, or `scene quadtree: SKIP <reason>`. Read only; every pointer is
  checked with `VirtualQuery` first; guarded by the bytes of the setter so another game build logs SKIP.
- The chain `[scene manager + 8] + 0x2C` is **[inferred]**: `0x6E8360` reads `+8` of the object it is called on and
  `0x6E4770` stores the tree at `+0x2C` of that; that the object is the scene manager of `0x11D1860` follows from
  the call order in `0xEC9CD0` only. The first job settles it; it also settles docs/014 I-014-3 (`[Config]` is the
  right section).
- Checked without the game: loaded in a 32-bit host, the log has the version line, `physics root: SKIP address not
  mapped` and `scene quadtree: SKIP not the expected game image`.

## 6. Harness fixes from the rule review (sims3-modernization branch)

`tools/harness/extra-asi.ts` (new, with a temp-dir self-check) and queue.ts: a marker file
`probe-out/queue/extra-asi.json` written before the copy and removed only when the files are gone; removal after
the job, in the exit handler when the game is closed, at the next queue start after closing the game, and in the
Bin restore of `tools/turbo-compat.ts` (exactly the files the marker names); refusal when the asi or its ini is
already in Bin and not ours; optional `sha256` pin; repo-relative path and value type checks; the module's log is
always kept; `defaultIni` keeps the original as `Default.ini.queue-bak` and reads each key back. Documented in its
docs/TESTING.md. This closes slip 2 of the docs/014 handoff (a killed job left the module in Bin).

## 7. Claims

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-017-1 | The cell pointer table read at `0xC2C0D0` is sized from the WTXT size fields and filled only by WTXT cell records (version 8 and later); uncovered entries are null | `0xC2DC70` | verified |
| V-017-2 | The thin worlds' WTXT differs from the template in the two size fields only: 64 records | file compare | verified (file) |
| V-017-3 | Both CAW 4096 m worlds have 256 cell records, a 4096 x 4096 paint map and 0x06DC847E instance 1 | file parse | verified (file) |
| V-017-4 | `0xC2C0D0` runs only when the id grids cannot be loaded (`0xC2C4D0`, `0xC2BE80`) | decompile | verified |
| V-017-5 | `0x55AF20C7` and `0xB577AA16` are posted by the waiters to their own handlers; the lot monitor re-posts to itself while a lot is not ready | `0x78F219`, `0x789160`, `0x792FB0`, `0xEC1C7F`, `0xEC1860` | verified |
| V-017-6 | The scene readiness request carries a 60 s deadline and resumes the script from its job callback | `0x6EEC60`, `0xEC1940` | verified (who services the list: unread) |
| I-017-1 | A packed CAW save (no config tables, no `World.ini`, no 0x06CE4804) loads as a new game | §1 | inferred; check: job `atlas-p0-cawflat-4096` |
| I-017-2 | The game accepts CAW's 0x06DC847E payload and skips the pass | V-017-4 | inferred; check: same job (load time) |
| I-017-5 | An all-uniform 0x06DC847E instance 1 lets a grown thin world load although its cell table has null entries | §2.5 | inferred; check: job `atlas-p0-thinu-4096` |
| I-017-3 | The empty-world stall is the lot monitor's poll loop or the unserviced readiness list | §3 | inferred; check: §3 last item |
| I-017-4 | atlas.asi's pointer chain to the scene quadtree is right | §5 | inferred; check: first job's `atlas.log` |
| I-014-1 | (docs/014) "the message is never sent": **wrong as worded**, see V-017-5 and I-017-3 | | corrected |
| I-014-2 | (docs/014) "paint maps left at 2048 m cause the null cell": **wrong**, see V-017-1, V-017-2 | | corrected |

Also to correct in sims3-modernization (not edited here): its ledger entry I-575-5 and docs/320 §1.2 say growing the
WTXT size fields gives terrain cells past 2048 m. That holds for WTXT version 7 only.

## 8. Next

1. Rule review of the harness branch; then run `atlas-p0-caw-1126` job 1 (about 12 min) when the game is free.
2. CAW job `stitched-4096-lots`, pack, job 2.
3. Job `atlas-p0-thinu-4096`. If it passes, build the thin 8192 m world with `--uniform-grid` and rerun the 8192 job;
   if it crashes at another cell reader, do the WTXT cell records (§2.4) first.
4. Only if an empty world is still wanted: the static hour of §3.
