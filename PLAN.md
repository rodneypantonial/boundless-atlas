# Plan

Resume point after a context reset. Standards: sims3-modernization (see AGENTS.md).

## Where things stand (2026-11-26)

- Repo created, private. Planning only; no code, no builds.
- CAW static pass 1 done (docs/002, handoff docs/handoffs/caw-re-1126.md): the 2048 m limit is one managed size list in `NewWorldDialog`; the native engine (`Sims3Common.dll`) takes any size and places lots by the world bounds; CAW.exe is already Large Address Aware. WS-0 recipe: 2048 m in stock CAW first, 4096 m second (docs/002 §5).
- Research and work packages live in sims3-modernization: docs/320 (world-size cap inventory, region streaming design), docs/321 (unbounded sweep), docs/332 (work packages; WS-0 test world design waits on Rodney).

- WS-0a design sheet drafted (docs/003, handoff docs/handoffs/ws-0a-1126.md): 2048 m world `AtlasPG`, 152 lots, populations P1 / P2, scenario sheets S-1..S-12, CAW checklist. **Accepted by Rodney 2026-11-26** (docs/003 §7 closed): cut build first (~5.1 h, 130 lots), population by script from ~70 households, base game plus 8 allowed packs (IP, WA, AMB, GEN, SEA, UNI, LN, PETS; EA laptop pack list to be checked); docs/003 §8: the 4096 m world is built on the stitched base of docs/004, `AtlasPG` stays the 2048 m hand-built flat option.

- Stitched-world route drafted (docs/004, handoff docs/handoffs/stitched-world-1126.md): four 2048 m Mod The Sims worlds -> 4096 m, five archives downloaded to the ignored game-copy/worlds/ of sims3-modernization. **Waits for Rodney: unpack Setra, choose the worlds or a cheaper variant (docs/004 §5).**

## Next tasks

0. WS-0 stage A (docs/003 accepted): the heightmap generator (docs/003 §5 item 1), then his CAW build (WS-0c), then the world file check and ring report.
1. CAW static analysis, pass 2 (docs/002 §7 open list): terrain init at 4097 samples, layer save failure path, blend-map writer index, native lot limits, headless use of `Sims3.CSHost.World`. Pass 1 (limits, layout, world files) is done.
2. CAW agent and test harness: build, edit and save worlds from code; world file checks; game load job on the sims3-modernization + Apex baseline.
3. CAW patch and fixes, behind switches, each with an automated check.
4. Game world-size cap patches (docs/320 cap list), then streaming, after the sims3-modernization far-Sim and far-object work lands.
