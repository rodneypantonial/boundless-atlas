# Handoff: paged-lot save path design (2026-11-26)

Package: design of the save path for far lots kept in page files outside the save (Rodney 2026-11-26: "we are fine with
a different save path"). Result doc: `docs/007-paged-lot-save.md`. Nothing built, no game run.

## Done

- Verdict: feasible in stages, not proven. Go for 4096 m behind proofs P0-P2; no-go for 2048 m (13-29 MB);
  8192 m blocked by the first load and by format caps, not by this design.
- Index problem: one index space per page. A page = the lot's object list as EA writes it (`0x4D1A5589`) plus a
  script stream from a second EA save cycle over that lot; read back by EA's lot object load with that stream
  current. Outward references are cut with boundary tokens through EA's marshaler extension point.
- New static findings (docs/007 §1, claims V-007-1..6): the load drain `0x94EF80` and begin `0x94FF00`, the single
  writer of byte `0x11E90F4`, EA's own second save cycle (`TestTaskSave`), the writer's group cut, the lot vtable
  save / load pair, the export pair being a different format.
- Page folder, file format, write-ahead manifest order, crash table, Save As / travel / Edit Town rules, save
  tool, memory table, kill criteria, packages P0-P7 and P5b, save test matrix (21 rows).

## Open, in suggested order (docs/007 §14)

1. Closed by Rodney 2026-11-26: unfurnished far lots without the mod or without the pages are accepted; pages
   live under `ts3native\lw\<key>\` (sidecar root and key of docs/343), outside `Saves\`. Copying a save needs the
   save tool (docs/007 §8.1, package P5b); a same-machine rename or copy is found by stamp (docs/007 §6.5).
2. P0, no game run: offline cut and inbound census on existing saves (extend `tools/harness/save-sources.ts` in
   sims3-modernization). It decides kill criterion 1 and gives real page sizes.
3. P1 static: calling conventions of `0x94FF00`, `0xC70320`, `0x94EF80`, `0xC6F520`; managed events on a second
   load; hook-site check.
4. Native source and stability of the game guid used in the stamp (docs/007 §14 item 9).
5. Ledger: V-007-1 and V-007-2 answer docs/344 §7 questions 2 and 3; not yet entered in docs/51 of
   sims3-modernization.

## Local state (ignored, not in git)

- Same read-only Ghidra project as docs/344 (`game-copy/ghidra` in the sims3-modernization checkout), unchanged.
- Decompile output was in a session scratch folder and is gone; the two runs are listed in docs/007 §15 and take
  under a minute each to repeat.

## Rules that applied

- Only our own copies were read. No decompiled code or EA bytes in the docs. No game run. Household lots are never
  paged in the design; the `HouseholdToo` switch does not apply.
