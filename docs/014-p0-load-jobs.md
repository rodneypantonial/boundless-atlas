# 014. Package P0: generated worlds, atlas.asi, first load jobs (2026-11-26)

Package P0 of docs/008 §4, built and run. Baseline: sims3-modernization RC set m1124d / m1124f (ts3native
0.36.305-m1124d, agent m1124d), Apex Radiance 4.1.2 with its bridge (Bin state apex), Steam 1.67. Rodney lifted the
"no large-world loads" rule for these load jobs on 2026-11-26. No EA bytes or decompiled code are quoted.

Tags: **[measured]** = read from a job log of this run; **[verified]** = read in the disassembly of our own copy in
this pass; **[inferred]**.

## 0. Result

| World | Loaded | Load time | Memory after load (commit / private / largest free MB) | Script errors | Capture |
|---|---|---|---|---|---|
| Empty 2048 m (no lots) | **no**: the world file loads, the game never leaves the loading screen (two runs, 600 s and 240 s limits) | - | 1299 / 1238 / 1875 while waiting | 0 | none (no crash, no hang of the sim thread) |
| Thin 2048 m control | **yes**, live mode, 2 min of camera poses | 43 s (one sample) | 1607 / 1526 / 1485; after the poses 1647 / 1581 / 1442 | 0 | - |
| Thin 4096 m | **no**: crash 8 s into the load | - | - | - | access violation, read of 0x40 at `0xC2C1B5` |
| Thin 8192 m | **no**: crash 4 s into the load | - | - | - | same site, `0xC2C1B5` |

- "Empty" = the world of the task: flat, no lots, no waypoints. "Thin" = the fallback: shipped Sunset Valley with
  its lots, terrain and waypoints in the origin quadrant, the grown area flat and empty (§2).
- **No size verdict yet.** Both failures happen before any size limit of docs/006 is reached: one is how the game
  finishes a load without lots, the other is terrain data our generator does not grow.
- The B1 patch line was verified in the 8192 job: `physics root: 4096 -> 8192 m at 0x00FEFBCC, read back
  0x46000000`. Off jobs log `physics root: off (PhysicsRootM=0), 0x00FEFBCC holds 4096`. Version line:
  `atlas 0.1.0-p0 built Nov 26 2026 15:59:35, TS3W.exe link stamp 0x52DEC247` [measured].
- Kill criteria of docs/008: not met. Each failure has a named site after one static round; free address space
  after the one load that worked is 1.44-1.49 GB (limit ~1.2 GB), but that is a 2048 m world.

## 1. What was built

| Piece | Where | Check |
|---|---|---|
| `tools/world-empty.ts` | this repo | `--self-check` (synthetic template); `check <world> --size N` for the P0 world rules |
| `native/atlas/` (`atlas.cpp`, `atlas.ini`, `build.cmd`) | this repo | loads in a 32-bit host and logs `SKIP address not mapped`; in the game: lines above |
| queue.ts job key `extraAsi` | sims3-modernization, branch `feature/atlas-p0-load-1126` | `queue.ts --self-check` |
| queue `atlas-p0-load-1126`, repros `atlas-p0-load-2048 / 4096 / 8192` | same branch | dry-run; run 2026-11-26 |

- **Generator.** Calls the sims3-modernization modules (`world-gen.ts`, `rtdata-decode.ts`, `dbpf.ts`) through
  `S3M_ROOT`. Modes: empty (default; needs a lot-free template or `--strip-lots`), `--thin`, and `--keep
  height,r,grid4` to leave template parts as they are. `--strip-lots` removes every resource whose instance is a
  lot id: in Sunset Valley that is 5,160 of 6,766 resources for 92 lots [measured, offline].
- **atlas.asi.** One switch, `[WorldSize] PhysicsRootM` in `atlas.ini`, default 0 = off. It writes the f32 at
  `0xFEFBCC` in memory at start and only when the reader at `0x682337` still points at it and it holds 4096.0;
  otherwise it logs `SKIP` and writes nothing. `TS3W.exe` on disk is never touched. Log: `atlas.log` next to the asi.
- **B5.** `SceneQuadTree=4096,512,7` / `8192,512,8` go into `[Config]` of `Bin\Default.ini` for the job (queue key
  `defaultIni`, put back after). The key is read by name through the config service (`0xEC9D3E`, `0x58B160`
  [verified]); that `[Config]` is the right section stays [inferred]: neither large job got far enough to show it.
- **extraAsi.** `{ asi, ini, logRequire }`: copies a second asi into Bin for one job with a fresh ini, removes both
  after, checks the module's own log with logRequire rules and regex cases.

## 2. Runs

All from the worktree of the feature branch, one game at a time, Bin snapshot and restore around each run,
`Documents\Electronic Arts\The Sims 3` backed up first, worlds installed into `InstalledWorlds` and removed after.

| Run | Worlds | Result |
|---|---|---|
| 1 | empty 2048 / 4096 / 8192 | 2048: world file loaded (`diag: world load #1`, 0 Sims, 1 lot, 57 s after start), never in the world in 600 s. Stopped before 4096 / 8192. Its timing is void anyway: a CAW start overlapped |
| 2 | four 2048 m variants of the template | only the first ran to its verdict: the **unchanged** template (`Sunset Valley_Lite.world` of the CAW install, no lots) stalls the same way. Stopped (see below) |
| 3 | three variants on shipped Sunset Valley | void: the repro asked for the load while the "Mod Scripts Found" dialog was still to come; stopped |
| 4 | empty 2048 with the dialog handled first | same stall as run 1: confirmed, not a harness effect |
| 5 | thin 2048 / 4096 / 8192 | table in §0 |

Runs 2 and 3 were variant jobs to find the failing generator step. That is a bisect, and the project rule is static
triage first, so they were stopped after the running job and the cause work went to the disassembly. Two harness
lessons are now in the repro: wait at the menu for the "Mod Scripts Found" dialog before `load_world` (as
`cycle.ts` and `new-save.ts` do), and arm `dialog_expect` for the new-game flow.

## 3. Triage

### 3.1 Empty world never leaves the loading screen

- The native load ends: world event 7 fires and ts3native logs `world load #1`. After that EA's load state queues a
  task that waits for three things in order (frame evaluation, detailed lots, scene readiness for Sims) and only
  then enters the world [verified in the script assemblies, read locally].
- The two later waits have the same shape [verified]: `World_WaitForDetailedLots` (`0x78F1A0`) creates a
  `Scripting/DetailedLotMonitor` that listens for message `0x55AF20C7`; `GameUtils_WaitForSceneReadiness`
  (`0xEC1C10`) creates a `Scripting/SceneReadyNotifier` that listens for `0xB577AA16`. Each resumes the script
  task only from its message handler. The lot handler (`0x792FB0`) would finish at once on an empty lot list, but
  it only runs when a message arrives.
- [inferred] In a world with no lots (or nothing in the Sim scene mask) that message is never sent, so the load
  waits for ever. Which of the two waits it is, and who sends the messages, is not read: neither id appears as an
  immediate anywhere else in the image.
- Not the cause: any generator step (the unchanged template does it), the menu dialog (run 4), the atlas module
  (off in these jobs).

### 3.2 Thin 4096 m and 8192 m crash at `0xC2C1B5`

- Same fault in both: read of address 0x40 at `0xC2C1B5`, return address `0xC2C6FA`, during the load;
  z = 2048 in the loop register, x = 0 [measured].
- Site [verified]: `0xC2C0D0`, a terrain blend-layer pass (its allocation tag names the blend map layer). It walks
  x and z over the object's two size fields, looks up the 256 m terrain cell for (x >> 8, z >> 8) in the cell
  pointer table and reads the cell without a null test. The registers show the in-range path was taken and the
  table entry was null: the first cell of row 8, i.e. the first cell past the template's 8 x 8 cells.
- [inferred] The cell table has entries only for the template area while the size fields already say 4096. The
  generator grows the world layer, WTXT, heightmap, R and the cell list and clones the per-cell resources, but
  leaves both paint maps (`0x3D8632D0`, `0x05DA8AF6`) at 2048. The sizing code at `0xC2DA80` fills every entry
  for the size it is given [verified], so some part of the terrain is still sized 2048 at that moment.
- This is the null terrain-cell read that docs/008 §5 listed as "same code runs on EA worlds, not a size limit".
  It is a limit of our generated file, not of the game: no size cap of docs/006 is involved.

## 4. Claims

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-014-1 | atlas.asi writes `0xFEFBCC` in memory and reads back 8192.0 in the running game | job atlas-p0-8192, `atlas.log` | measured |
| V-014-2 | A bare `.world` in `Documents\...\InstalledWorlds` is found by the game's new-game path | every job: `load_world` accepted the file | measured |
| V-014-3 | The detailed-lot and scene-ready waits resume only from a message handler | `0x78F1A0`, `0x792FB0`, `0xEC1C10` | verified |
| V-014-4 | The 4096 / 8192 crash is a null terrain cell read in the blend-layer pass `0xC2C0D0` | fault record, `0xC2C180..0xC2C1B5` | verified |
| I-014-1 | A world with no lots never gets the message that ends the load | V-014-3, runs 1, 2 (first job), 4 | **wrong as worded** (docs/017 §3): each waiter posts the message to itself; the stall itself stands, its cause is open (docs/017 I-017-3) |
| I-014-2 | The null cell comes from terrain data the generator leaves at 2048 m (paint maps) | V-014-4, generator scope | **wrong** (docs/017 §2): the paint header 0x9063660D keeps the template's 64 cell records; the paint maps are not involved |
| I-014-3 | `SceneQuadTree` is read from `[Config]` of Default.ini | key read by name only | inferred, check: first large world that loads |
| I-008-1 | (docs/008) physics tree built before any world is loaded | not answered: no job reached the tree with a large world | still inferred |

## 5. Next

Items 1 and 2 are answered in docs/017 (2026-11-26), which also moves the load test to worlds made by Create a World.

1. **Static, about 1 h:** who sizes the cell table used at `0xC2C0D0` and from which resource (paint maps
   `0x3D8632D0` / `0x05DA8AF6`, WTXT, heightmap). Then grow that resource in the generator. One load job
   (thin 4096) proves it.
2. **Static, about 1 h:** senders of `0x55AF20C7` and `0xB577AA16`, so an empty world can be made loadable (one
   empty lot from the generator, or a world file fix). Until then every test world keeps at least the template's
   lots.
3. Rerun this queue (three jobs, about 25 min) once item 1 is in. The physics reject counter, the far-corner
   poses and the memory numbers of docs/008 P0 are still open.
4. Then P1 of docs/008 as planned.
