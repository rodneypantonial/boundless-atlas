# Plan

Resume point after a context reset. Standards: sims3-modernization (see AGENTS.md).

## Where things stand (2026-11-26)

- Repo created, private. Planning only; no code, no builds.
- CAW static pass 1 done (docs/002, handoff docs/handoffs/caw-re-1126.md): the 2048 m limit is one managed size list in `NewWorldDialog`; the native engine (`Sims3Common.dll`) takes any size and places lots by the world bounds; CAW.exe is already Large Address Aware. WS-0 recipe: 2048 m in stock CAW first, 4096 m second (docs/002 §5).
- CAW static pass 2 done (docs/005, handoff docs/handoffs/caw-re2-1126.md): CAW can create and save a 4096 m world as far as static reading goes (heightmap, chunks, paint writer, lots have no size limit; the paint tile index fits exactly at 4096 m and wraps silently above); the layer save error is a failed file swap, not a size check; size-list lift designed (PNG swap first, 4-byte data edit in a copy of `CAW.exe` for regular use). **One CAW run still needed** (docs/005 §8 item 1).
- Research and work packages live in sims3-modernization: docs/320 (world-size cap inventory, region streaming design), docs/321 (unbounded sweep), docs/332 (work packages; WS-0 test world design waits on Rodney).

- WS-0a design sheet drafted (docs/003, handoff docs/handoffs/ws-0a-1126.md): 2048 m world `AtlasPG`, 152 lots, populations P1 / P2, scenario sheets S-1..S-12, CAW checklist. **Accepted by Rodney 2026-11-26** (docs/003 §7 closed): cut build first (~5.1 h, 130 lots), population by script from ~70 households, base game plus 8 allowed packs (IP, WA, AMB, GEN, SEA, UNI, LN, PETS; EA laptop pack list to be checked); docs/003 §8: the 4096 m world is built on the stitched base of docs/004, `AtlasPG` stays the 2048 m hand-built flat option.

- Stitched-world route (docs/004, handoff docs/handoffs/stitched-world-1126.md): Rodney chose four 2048 m Mod The Sims worlds -> 4096 m. `tools/world-stitch.ts` step 1 built and run: `stitched-4096.png` and `lots.csv` in the ignored game-copy/worlds/stitched/ of sims3-modernization. The CAW run is done by the harness (docs/004 §8). **Step 2 built and run** (docs/004 §3.7, handoff docs/handoffs/stitch-step2-1126.md): joined paint map, mask, road resource and bounds as resource bodies in `stitched/res/`, cell key table, lot ids, layer object lists; seam rules for sea floor, stripes and added slope. Blocked: joined paint header (per-cell block) and object transforms. Next: a package step that puts the bodies into the CAW save, then one CAW open.

- Game static pass done (docs/006, handoff docs/handoffs/game-re-1126.md): `TS3W.exe` has no cap that blocks 4096 m (three limits sit exactly at 4096 m and fit; world origin must be (0, 0); ini line `SceneQuadTree=4096,512,7`); 8192 m needs the physics root `0xFEFBCC`, the paint tile index, per-region routing graphs and streaming. **Next: a thin 4096 m load job** (docs/006 §5 item 1).

- Paged-lot save path designed (docs/007, handoff docs/handoffs/paged-lot-save-1126.md): far lots in page files under `ts3native\lw\<key>\` (outside `Saves\`, sidecar root of docs/343), one script index space per page, `.sims3` stays EA format without the paged objects. Go for 4096 m behind proofs P0-P2, no-go at 2048 m, 8192 m blocked. Rodney 2026-11-26: unfurnished far lots without the mod or the pages accepted; pages outside `Saves\`, so copying a save needs our tool (`tools/atlas-save.ts`, package P5b). First package P0 is an offline census, no game run.

- 8192 m patch plan written (docs/008): in-memory patches only; routing is the hard item (14-bit chunk field in the planner node, exactly 4096 m); packages P0-P6. **First package: P0, an empty 8192 m world with the physics root write and the scene tree ini line; its load job waits for Rodney's go.**
- Routing and paint static pass done (docs/010): routing past 4096 m needs seven reader hooks only (rebuild the portal's chunk from its position, switch `[Atlas] RoutePortalRef`); one measuring job on an EA world first (J2). Wide paint format must use tag version 4 or more; saver index site is `0xC22770`.

- CAW test harness, first slice built and run (docs/009, handoff docs/handoffs/caw-harness-1126.md): `tools/caw/` starts the CAW copy inside our own .NET host and runs JSON jobs with PASS / FAIL / VOID. Live: smoke, flat 4096 m create + 4 lots + save + reopen, and the stitched 4096 m world (sea 29, quadrant and seam numbers, screenshots) all PASS; peak address space 1.45-1.49 GB. **docs/005's one CAW run is done** (I-002-2 and I-002-3 verified; the paint read-back is left). This machine's game registration is broken for CAW (stale `Install Dir`, `Locale` `en_US`, no `ExePath`); the harness answers in its own process, a hand-started CAW will fail until the registration is repaired (Rodney's call). Size gate for players: proxy DLL design, no `CAW.exe` edit (docs/009 §7), not built.

- Memory budget and streaming decision (docs/011, Rodney's rule 2026-11-26: stream only what is heavy): filled 4096 m needs two targets only (imposter and unnamed-core cap, far residents as `SimDescription` only); all objects stay resident there, so docs/007 P1-P6 are parked (reserve R1) and only its P0 census runs. 8192 m gets a content budget of two to three towns' worth and a paint cap of three layers; terrain stays resident; terrain paging and the 16-town fill are dropped. All numbers [inferred]; measurements M1-M5 of docs/011 §4 come first.

## Next tasks

0. WS-0 stage A (docs/003 accepted): the heightmap generator (docs/003 §5 item 1), then his CAW build (WS-0c), then the world file check and ring report.
1. CAW static analysis, pass 3 (docs/005 §8): ~~the 4096 m proof run~~ (done by the harness, docs/009 §4-5), file trace of a failing layer save, PNG loader and routing rebuild size tables, headless use of `Sims3.CSHost.World`. Passes 1 and 2 are done.
2. CAW agent and test harness: first slice done (docs/009). Next (docs/009 §8): paint step and read-back, lots from a lot table (docs/004 `lots.csv`), routing rebuild at 4096 m, export step, the proxy DLL, a job queue; then world file checks and the game load job on the sims3-modernization + Apex baseline.
3. CAW patch and fixes, behind switches, each with an automated check.
4. Game world-size cap patches (docs/320 cap list). Streaming is limited to the docs/011 set: imposter cap (after its static read, M1) and far Sims from sims3-modernization; docs/007 P0 census as measurement; content budget and paint layer rule in the world check.
