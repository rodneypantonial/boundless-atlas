# Handoff: CAW static pass (2026-11-26)

Package: Boundless Atlas PLAN task 1 (CAW static analysis); feeds WS-0 of sims3-modernization docs/332.
Result doc: `docs/002-caw-large-world-re.md`.

## Done

- Layout: every binary's kind, bitness, LAA and imports (docs/002 §1).
- Limits: the managed size list, the native create / load / save of the bounds, lot placement test, lot size, physics
  root, resource type sites (§2, §3). Claims V-002-1..9, I-002-1..4 (§8).
- World files and the export / Edit in Game paths from the managed code (§3).
- Memory: header facts and ini budgets; peaks are inferred only (§4).
- WS-0 recipe: stage A 2048 m stock CAW, stage B 4096 m (§5).

## Open (docs/002 §7), in suggested order

1. One CAW run: file-swap bypass, create 4096, save, reopen, read the size fields (confirms I-002-2, I-002-3).
   Needs Rodney or the CAW harness; no AI needed for the run itself.
2. Decompile pass with Ghidra: terrain init `0x10259DD0` / `0x101FE600`, layer saver `0x1006D540`, blend-map writer
   `0x101FA0F0` and reader `0x101F3190`, `WorldWrap_CreateNewLot` -> `0x102323F0`, scene quadtree.
3. Headless use of `Sims3.CSHost.World` for the CAW harness (PLAN task 2): which `App` / render-panel init the
   wrappers need before `InitFromImage`, `CreateNewLot`, `Save`, `ExportWorld` can be called.
4. Measure CAW memory on a 2048 m world (load, save, export).
5. WS-0 layout sheet for Rodney's approval (lot list, ring distances, scenarios), then the heightmap.

## Local state (ignored, not in git)

- CAW binaries and the `ilspycmd` decompile: `game-copy/caw/` and `game-copy/caw/decompiled/` in the
  sims3-modernization checkout (this repo's `caw-copy/` has the full install copy, not decompiled).
- Ghidra project `CAW` under `game-copy/caw/ghidra/` there: import + auto-analysis of `Sims3Common.dll` was still
  running when this was written; `game-copy/caw/ghidra-import.log` shows whether it finished. If it did, the
  sims3-modernization `tools/ghidra/DecompileTo.java` works against it with `-process Sims3Common.dll -noanalysis`.
- Scratch capstone helpers (`pe.py`: exports / function disassembly with string and import notes; `fref.py`: float
  and string reference scan; `fs.py`: function start finder) in `game-copy/caw/re-tools/`. Python, throwaway; port
  to TypeScript before they become repo tools.
- REA note: its Windows Ghidra provider refuses DLLs ("accepts PE applications"), so `open_binary` on
  `Sims3Common.dll` fails; managed inspection and the exe work.

## Rules that applied

- Only our own installed copy was read. No leaked EA source. No EA bytes or decompiled code in the doc.
- No CAW or game run in this pass.
