# Plan

Resume point after a context reset. Standards: sims3-modernization (see AGENTS.md).

## Where things stand (2026-11-23)

- Repo created, private. Planning only; no code, no builds.
- Research and work packages live in sims3-modernization: docs/320 (world-size cap inventory, region streaming design), docs/321 (unbounded sweep), docs/332 (work packages; WS-0 test world design waits on Rodney).

## Next tasks

Parked until the Thursday 2026-11-26 usage reset (Rodney 2026-11-23); performance fixes in sims3-modernization first.

1. CAW static analysis (install + measure done, docs/001): find the 2048 m map and placement limits, the layer save limit and the known crash sites.
2. CAW agent and test harness: build, edit and save worlds from code; world file checks; game load job on the sims3-modernization + Apex baseline.
3. CAW patch and fixes, behind switches, each with an automated check.
4. Game world-size cap patches (docs/320 cap list), then streaming, after the sims3-modernization far-Sim and far-object work lands.
