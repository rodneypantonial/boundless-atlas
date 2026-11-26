# Handoff: game-side world-size limits (2026-11-26)

Package: Boundless Atlas PLAN task 4 groundwork (game world-size caps), static only.
Result doc: `docs/006-game-world-size-limits.md`.

## Done

- docs/320 §1.2 rows re-read in the disassembly: bounds reader, physics root and insert, paint tile index, scene
  quadtree default, terrain cell key, lot hash key. New: road resource 16-bit list counts, routing quadtree
  sizing, whole-image constant scan, managed grep. Claims V-006-1..9, I-006-1..5.
- Verdict: 4096 m is a go for a test load with no code patch (origin (0, 0), grown WTXT, ini line
  `SceneQuadTree=4096,512,7`). 8192 m is a no-go without patches (physics root `0xFEFBCC`, paint index
  `0xC23BD4`, routing chunk index, memory).
- World file rules for the stitcher and the CAW check (doc §1, "Requirements").

## Open, in suggested order (doc §5)

1. Load job: thin 4096 m world on the sims3-modernization + Apex baseline; read the physics reject counter,
   a far-corner camera pose and free address space.
2. Static, small: physics query side and shape owners; when the physics tree is built relative to world load;
   camera clamp and minimap; null terrain-cell callers; routing quadtree key width.
3. Stitcher: add the three file checks (origin, WTXT size, 0x9063660E list counts).
4. EA 1.69 addresses.

## Notes for sims3-modernization (performance only)

- Scene culling cost past 2048 m without the ini line; routing segment walks (its docs/676 §15); water grid
  build time at 4x cells (its docs/100 §13). Its ledger §575 can point here for the re-verified rows; no entry
  was added there in this pass.
- docs/326 was named as an input and does not exist in that checkout.

## Local state

- Nothing kept. No Ghidra run; the capstone script was in a session scratch folder.

## Rules that applied

- Only our own copy was read. No leaked EA source. No game run. No decompiled code or EA bytes in the docs.

## Addendum: 8192 m plan (same day)

- `docs/008-game-8192-patch-plan.md`: patch table B1-B7, packages P0-P6. docs/006 row 5 corrected (routing node chunk field is 14 bits, exactly 4096 m).
- Next: P0 (generator world, physics root data write, ini line, three load jobs on Rodney's go), then P1 static follow-ups (physics slot 4 timing, paint header version check `0xC21A20`, users of the flag byte of node `+0x4C`, CAW routing rebuild).
