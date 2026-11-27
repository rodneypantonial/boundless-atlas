# 030. Knowledge-gap register (2026-11-26)

One register of every open item in the Atlas docs: claims marked inferred, open questions, items not read or not
checked, gaps lists, kill criteria not yet tested, unconfirmed claims. Each row gives what is unknown, which feature it
blocks, how bad it is, how to close it and a rough effort. This doc registers gaps only; it closes none.

Read for this pass (docs only, no disassembly, no game or CAW run):
- Atlas main `c6acf5561`: docs/005-028 (`028-ea-hide-fog-mechanisms.md`).
- Atlas branches, read with `git show`: `feature/loader-a-1126` docs/023 §9.10 and §9.10.1 (the branch numbers
  them §9.10, not §9.9; §9.9 is on main), `feature/region-files-1126` docs/022 §5.3, `feature/caw-roads-b7-1126`
  `docs/028-caw-roads-b7.md`, `feature/rings-fog-1126` docs/029, `feature/frozen-sim-1126` docs/022 §11.4,
  `feature/oop-plugin-1126` docs/025 §9.2.
- sims3-modernization ("s3"): docs/361 on master; docs/362 exists only on the s3 branch
  `feature/native-simthread-heapcores-1126`.

Source tags: `[FZ]` = `feature/frozen-sim-1126`, `[RF]` = `feature/region-files-1126`, `028b7` =
`feature/caw-roads-b7-1126:docs/028-caw-roads-b7.md`, `029` = `feature/rings-fog-1126`, "(branch)" = a branch-only
section. Features: **P0** load a world above 2048 m at all; **P1** paged-lot probe (docs/007, 016, 020); **LoaderA**
own staged loader build A (docs/023 §9); **regions** region files, switch mode, manifest (docs/022); **freeze** frozen
home copy, FZ (docs/022 §11, s3 docs/361); **rebase** live rebase, window mode (docs/022 §8); **seedSims** s3 docs/361
seed-only far Sims; **W8192** 8192 m patches (docs/008, 010, 026); **OOP** out-of-process store (docs/025); **rings**
fog, imposter pager, save guard (docs/019, 021, 028, 029); **CAW** CAW tool jobs (docs/005, 009, 028b7).

How the rows were made: five read passes, one per doc group, each listing every open item of its docs, then merged
here. Rows keep their source, so a gap that several docs name appears once per source group (for example the
`extraAsi` merge in G-007 and G-011, RG-3 in G-046 and G-047); §3 is the deduplicated view. Effort figures are
estimates for Claude with agents (a static read 10-60 min, a game job 8-15 min plus setup, a CAW job 30-60 min).
Closures inside docs 023-029 were checked by grep and index line in the early groups; a gap closed there in other
words may still show as open.

## 1. Verdict

- Nothing in Atlas has run in the game past 2048 m, and no Atlas game job can run until the s3 harness branch
  `feature/atlas-p0-load-1126` (`extraAsi`, `logForbid`) is rule-reviewed and merged (G-007, G-011). That one merge
  is the gate for P0, P1, W8192 and rings.
- Every runtime number in docs/019, 023 and 025 (ms per lot, ring rates, store MB, channel cost) is an estimate or a
  bench figure; the first timer run (docs/023 §6, G-034) turns most of the P1 / LoaderA / rings rows from inferred
  into measured.
- Four built things wait only on a game job: W8192 patches (G-010), loader A (G-038), FZ-1 (G-049), rings (G-052);
  OOP also needs its script half written (G-056).
- 102 contradictions, most of them inside docs/022 (stall, fade, hold sizes) and between design docs and the built
  branches (build A scope, loader switch name, gate order). Twelve change a decision or a number someone will reuse
  (§3.2).

## 2. Counts

430 gaps: 59 block a game run, 195 block a ship, 176 nice to know. A gap that touches several features counts once per feature below.

| feature | blocks a game run | blocks a ship | nice to know | total |
| --- | ---: | ---: | ---: | ---: |
| P0 | 11 | 11 | 10 | 32 |
| W8192 | 24 | 30 | 36 | 90 |
| CAW | 10 | 19 | 16 | 45 |
| P1 | 10 | 57 | 26 | 93 |
| LoaderA | 10 | 18 | 21 | 49 |
| regions | 5 | 37 | 23 | 65 |
| freeze | 4 | 32 | 10 | 46 |
| rebase | 5 | 19 | 30 | 54 |
| rings | 8 | 36 | 17 | 61 |
| OOP | 5 | 22 | 22 | 49 |
| seedSims | 1 | 19 | 5 | 25 |
| all | 0 | 1 | 0 | 1 |

## 3. Top blockers and key contradictions

### 3.1 Top 10 blocking gaps (deduplicated)

| # | gap | rows | feature | close how | effort |
|---|---|---|---|---|---|
| 1 | s3 harness branch `feature/atlas-p0-load-1126` (`extraAsi`, `logForbid`, `defaultIni`) not rule-reviewed or merged; every Atlas queue (P0 CAW worlds, P1 probe, `atlas-8192-patches-1126`, `atlas-rings-fog-1126`) needs it | G-007, G-011 | P0, P1, W8192, rings | rule review + merge in s3 | 1-2 h |
| 2 | no world above 2048 m has loaded: thin 4096 / 8192 m crash at `0xC2C1B5`, lot-free world never leaves the loading screen; CAW-world jobs `atlas-p0-cawflat-4096`, `atlas-p0-thinu-4096` ready, not run; no size verdict | G-002, G-064 | P0, W8192 | game jobs after #1 | 3 jobs, ~25 min + setup |
| 3 | CAW worlds have no lots and no routing: CAW job `stitched-4096-lots` not run, `AtlasCawStitchedL_4096.world` not packed, `RebuildRoutingData` at 4096 m never run | G-005, G-008, G-001 | P0, CAW, regions | CAW jobs + `world-pack.ts` | 1-2 h + 2-3 CAW jobs |
| 4 | no purpose-built 4096 / 8192 m test world, and the standing rule forbids large-world loads until there is one; blocks W8192 jobs 2-4, BK-1, RB-2..4, RB-M | G-017, G-019 | W8192, rebase, rings | Rodney decision, then CAW build | decision + 1-2 CAW jobs |
| 5 | W8192 patches never run in the game: 14 sites and the physics-root write unproven in process, self-check only offline | G-010 | W8192, P0 | game job `atlas-8192-install-2048` | ~8 min + setup |
| 6 | P1 probe never run: lone `0xC70320` page-in, complete page-out, ids / classes / references restored, page-local indices on a second save cycle | G-031, G-131 | P1, LoaderA | queue `atlas-p1-probe-1126` | 3-4 jobs |
| 7 | every ms per lot is an estimate (ordinary 20-80, dense 95-455); docs/023 §6 timers built, never run; sets the ring rate and loader kill criteria 1-2 | G-034, G-145 | P1, LoaderA, rings | timer job | 2-3 jobs, 30-60 min |
| 8 | loader A never run: parked node at state 4 read by EA (kill 4); an object destroyed while parked still gets `PostLoad` (not vanilla-equal); saves and travel saves with parked nodes, fixes built not run | G-038, G-040, G-041, G-042 | LoaderA | 4-6 game jobs + one static read | ~1 h setup + jobs |
| 9 | freeze untested in game: queue `atlas-frozen-sim-1126` not run; frozen park built 2026-11-26, not run (docs/042, `[Regions] FrozenPark`); RG-3 parking household across travel save + load (I-022-11) and fetch form (I-022-22) not built | G-049, G-202, G-046, G-047 | freeze, regions | FZ-1 job; RG-3 build 2-4 h + 2 jobs | ~5 h |
| 10 | OOP: our pair never run with Apex's `restart_host` on (A1 / K2); script half missing (`Native.OopGate` never called, so `Oop=1` stands down at D6 after 600 s) | G-055, G-056 | OOP | build script half, then 3-4 jobs | 1-2 h + jobs **Script half merged 2026-11-26 (G-056 closed); game jobs (G-055) open** |

Next in line: rings build not run (G-052); CAW's routing writer at 8192 m (14-bit portal chunk field) unread
(G-012, G-095); unmodded load of a save whose current world is a region never traced, which switch mode's "no-mod by
construction" rests on (G-175); EA 1.69 has no mapped address for any Atlas hook (G-149).

### 3.2 Key contradictions

| # | what | A | B | rows |
|---|---|---|---|---|
| 1 | doc number 028 | main `028-ea-hide-fog-mechanisms.md` | branch `feature/caw-roads-b7-1126` `028-caw-roads-b7.md`; renumber the branch doc before merge (the rings branch already moved to 029) | C-092 **Fixed 2026-11-26 (032)** |
| 2 | `PostLoad` site | docs/index.md 023 line: in `0xD80BC0` | docs/023 §1 step 8, V-023-14: runs in `0xD7FE80` | C-079 |
| 3 | docs/022 index line | 11 kill criteria, V-022-1..12 / I-022-1..11 | §10 has 12 (RB-M #12); §13 V-022-1..53, I-022-1..34 (+35/36 on [FZ]) | C-045, C-046 |
| 4 | rebase slide stall | index + §8.4: 0.15-0.6 s; §8.7.4: 0.15-0.65 s | §8.7.7: 0.05-0.25 s; §8.7.8, I-022-7, §8.8.1: 0.05-0.24 s | C-047 |
| 5 | build A scope and cost | docs/023 §9.7 / §9.9 (main): own loop, sliced bind, post-loads, init; 15-57 ms per lot in pieces (also docs/019 §T) | branch §9.10: built A = L0 plus parked binds, 12-45 ms call kept whole, only step 8 sliced | C-075, C-076 |
| 6 | loader switch | §9.4: `[PagedLots] OwnLoader=0` + guard detour on `0xC70320` | branch §9.10: `[PagedLots] LoaderA=0`, `BudgetMs=3`, no guard detour | C-077 |
| 7 | frozen park | docs/022 §6.3: object hidden, tasks stopped; §11.3 H3: queue empty after reset | [FZ] §11.4: not hidden, autonomy and queue run; **docs/042 (2026-11-26): park built, not run** (hidden by `HiddenFlags.Model`, queue inserts refused, low-LOD skip, autonomy counter, decay off, aging re-adds blocked; applied at an empty-queue safe point) | C-066, C-067, C-042-1..6 |
| 8 | page content | docs/013 §7: page carries the group record with `Lot+SavedData` (and the lot alarm manager) | docs/016 §6.4: no group record in a page, `Lot+SavedData` stays resident | C-015, C-024 |
| 9 | 8192 m terrain floor | docs/011, 012, 019: +200 MB / +233-607 MB resident heights + 268 MB optimizer copy | docs/012 §8, 015 §7 (s3 docs/360): heights and optimizer copy on demand; floor never recomputed | C-008, C-025, C-026 |
| 10 | OOP gate | docs/025 §6.1: nothing patches before `Armed`; D1..D7 in order, D6 before world load | branch §9.2: `atlas.cpp`, `world8192.cpp` patch in `DllMain`; order D1,D2,D3,D7,D4,D5,D6, D6 waits up to 600 s | C-087, C-088 **Fixed 2026-11-26 (docs/031 §11.1)** |
| 11 | channel cost | docs/025 §0, V-025-4: 6-14 us round trip, 30-60 us per ordinary page | §9.1 A0: 16.6 us median; branch §9.2 real round trip 1.7-1.8 ms for 1.1 MB | C-085, C-086 |
| 12 | large-world loads | standing rule: no 4096 / 8192 m loads until the purpose-built world | docs/026 §6 jobs 2-4 and 028b7 `world-8192-b7` written as ready to run | C-102 |

Also worth a fix when the docs are next touched: W8192 self-check count 163 / 210 / 212 (C-093); thin-crash cause
paint maps (014) vs 64 cell records (017) (C-036); road resource caps per list vs combined link ids (C-004); main
world file `<set>_r00_00.world` vs `<Set>.world` (C-052); where v4 paint lives (027 rule 10 vs 026) (C-095); s3
docs/362 "no world above 4096 m" vs `AtlasStrip_8192.world` built in 026 §9.3 (C-099); `lot+0x75` inferred in
023 vs verified in 020 (C-082).

## 4. Register (all gaps, sorted by severity, then feature)

Severity: **GAME** = blocks a game run, **SHIP** = blocks a ship, **NICE** = nice to know. Qualifiers in brackets are kept from the source pass. Effort is wall-clock for Claude with agents, as estimated per row.

| id | source | what is unknown | feature | severity | how to close | effort |
| --- | --- | --- | --- | --- | --- | --- |
| G-001 | 005 §8.4, 009 §8.3 | CAW `RebuildRoutingData` at 4096 m never run: time, memory, any size table | CAW, P0, regions | GAME | CAW job `call world RebuildRoutingData`, long `timeoutS` | 15 min + 1 CAW job |
| G-002 | 006 §5.1, I-006-1, 008 P0 kill, 012 §3.4 #1 | no thin 4096 / 8192 m game load has passed (014: crash `0xC2C1B5`, empty world never leaves loading screen; 017 CAW worlds as input, rerun pending): physics reject counter tree `+0x14`, far-corner render, free AS (<1.2 GB kill) | P0, W8192 | GAME | game job: rerun P0 queue on 017 packed worlds | 3 jobs ~25 min + setup |
| G-003 | 006 row 4, §4, 008 B5; 052 §1-3 | `SceneQuadTree=4096,512,7` / `8192,512,8`: the ini line was not taken in any 11-27 job (default tree logged); read-back chain verified (052 V-052-1); `[WorldSize] SceneQuadTreeM` sets the default box instead (052 §2); frame cost and extra-level memory unmeasured | P0, W8192, rings | GAME | job with SceneQuadTreeM + `[Diag] ConfigProbe=1`, then A/B frame time | 1 job |
| G-004 | 006 §5.4, 008 §5, V-008-5 | 14 of 18 callers of null-returning cell lookup `0xC2A470` skip null test (12 in `0xC24000..0xC27000`); "only in-world coords" inferred; P0 crash was a null cell in `0xC2C0D0` | P0, W8192, rebase | GAME | static read of the 14 callers; P0 rerun | 30-60 min |
| G-005 | 009 §8.2, §5, 017 | lots from lot table (`lots.csv`, 461 lots; docs/003 sheet): rotation, type, flatten not run; job `stitched-4096-lots` not run; lot-free world stays on loading screen (017) | P0, CAW | GAME | CAW job from CSV, counts and positions read back | 1-2 h + 1-2 CAW jobs |
| G-006 | 012 C-012-5, §6 kill 1, 015 | 8192 terrain floor +233-607 MB unmeasured; plus optimizer height copy 268 MB (`0xC883E0`, 015) not in budget | P0, W8192 | GAME | P0 empty 8192 load, MemDiag | in P0 jobs |
| G-007 | 017 §4, §8.1; 020 §6.3; 026 §6 | P0 branch `feature/atlas-p0-load-1126` (extraAsi, logForbid, defaultIni) not rule-reviewed and not merged. Blocks every atlas job (P0 caw, P1 probe, W8192) | P0, P1, W8192 | GAME | rule review + merge (ts3-rule-reviewer, ts3-merger) | 1-2 h |
| G-008 | 017 §1, §4.1, §8.2 | CAW job `stitched-4096-lots` not run; `AtlasCawStitchedL_4096.world` not packed; so job `atlas-p0-cawstitched-4096` cannot run | P0, CAW | GAME | CAW job (~3 min) + `world-pack.ts pack` + game job | 30-45 min + CAW job |
| G-009 | 017 I-017-5; 018 I-018-5 | Uniform 0x06DC847E lets thin world load despite null cell-table entries; null handling of other cell readers `0xC2A470`, `0xC2A4B0` and callers (s3 docs/320 §1.2) unread; loader size check of `0xC2BEA3` unread | P0, W8192 | GAME | static read of `0xC2A470`/`0xC2A4B0` callers before thinu jobs; else job `atlas-p0-thinu-4096`. (026 `--strip` now writes full cell records, so strip world avoids this) | 30-60 min static / 12 min job |
| G-010 | 026 §7#1, §5 limit, I-026-5 | no game run: 14 sites + data write unproven in process; stubs checked only against layout as read; TLS in late-loaded ASI | W8192, P0 | GAME | game job `atlas-8192-install-2048` (thin 2048 m): self-check in process, 6+7 sites read back, R7 skip line, physics 8192, 2 min alive | 8 min + setup |
| G-011 | 026 §6, 029 §7 | W8192 queue `atlas-8192-patches-1126` and rings queue `atlas-rings-fog-1126` need s3 branch `feature/atlas-p0-load-1126` (`extraAsi`, `logForbid`) merged first; both dry-run only | P0, W8192, rings | GAME | ts3-merger merge of P0 branch into s3 master, then re-dry-run | 30-60 min |
| G-012 | 008 I-008-5, §2.3, 010 §3 | CAW routing rebuild uses same 14-bit field: Sims3Common unread; until read 8192 graph must come from our generator | W8192, CAW | GAME | static Sims3Common routing family | 1 h |
| G-013 | 008 I-008-3, 010 J3-J5, 026 §6 | 8192 routes across x = 4096 / z = 4096, build-mode edit above chunk 16,383, run with `PortalFlagRefs` on: queued, not run | W8192 | GAME | jobs `atlas-8192-load-*` (026 §6) | 4-6 jobs |
| G-014 | 008 B1, §1 | B1 in-game proof: reject counter 0 after 8192 load, click-pick past 4096 m (patch read-back 0x46000000 done 014) | W8192 | GAME | same 8192 jobs | in above |
| G-015 | 010 I-010-1, I-010-2, J2 | portal waypoint within ~1000 m of portal `+0x50/+0x54`; position set whenever reference set (W2 `0x82CE61` writes none): not measured | W8192 | GAME | J2 diag job on EA world (026 thinu-8192 job counters) | 1 job |
| G-016 | 010 I-010-5 | no 11th pack site outside mask/shift pattern scan (not data-flow) | W8192 | GAME | J3 routes through every reader | in J3 |
| G-017 | 022 §9, standing rule | no purpose-built test world: no 4096/8192 m game loads (BK-1, RB-2..4, RB-M blocked) | W8192, rebase, rings | GAME | CAW job: build test world | 1-2 CAW jobs + setup |
| G-018 | 022 §8.1, §9 | window needs 8192 m world with docs/008/010 patches (docs/026 queue `atlas-8192-patches-1126` not run) and block mode paging (BK-1) first | W8192, rebase | GAME | run docs/026 queue; BK-1 | 15 min + BK-1 3-5 h |
| G-019 | 026 §6, docs/014; memory "no large-world tests yet" | jobs 2-4 need an 8192 m world that loads (thin 8192 without uniform grid crashed in blend-layer pass) and are against the standing "no 4096 m / large loads until purpose-built world" rule | W8192 | GAME | Rodney OK for thinu/strip loads, then job 2 `atlas-8192-load-thinu-8192` | decision min; 15 min/job |
| G-020 | 026 §7#2, §9.4, I-026-7 | whether any portal reader R1-R7 runs at load with lots but no Sim (strip world: no road, no Sim, lots only in origin 4096 m); "rebuilt 0" = not reached | W8192, CAW | GAME | job 4 `atlas-8192-load-strip-8192` counters; if 0: J3 household at (500,3500) routed to (4000,4000); road via CAW `strip-road-4096` | 15 min + J3 repro 30-45 min + 1-2 jobs |
| G-021 | 026 I-026-1 | routing world global `0x11D9128` and WM `0x11ECBC4`+0xB4/+0xB8 origin are what all 7 readers use (not traced per reader) | W8192 | GAME | job 2 counters (fallback 0, rebuilt >0), or static per-reader trace | 15 min job / 30-60 min static |
| G-022 | 026 §7#3, §7#12, I-026-6 | game reads v4 paint (tag `0xA5FF0400`, largest index 262,143) and accepts grown paint data (768 one-layer cell records, base layer every new tile); needs `PaintIndex=1` | W8192 | GAME | job 4 (no read fail, wide tiles >0), then paint query at 4 points | 15 min + 1 job |
| G-023 | s3 362 §6 (branch) | ts3native PortalFlagRefs full-chunk rebuild (`PfFullChunk`) not run in game; 362 takes portal `+0x50/+0x54`, origin, 32 m chunk as [inferred] (Atlas 026 has them verified) | W8192 | GAME | job on an 8192 world with PortalFlagRefs=1 + simhc asi (counters, no fallback) | 15 min |
| G-024 | 026 §7#9, §6, §10 | one module carries P1 + W8192 (+ rings 0.2.2 on branch); queue pins sha256 `b23b108c...` (0.2.1); any lane merge needs a rebuild + re-pin | W8192, P1, rings | GAME | rebuild after rings/P1 merges, re-pin queues | 5-15 min **Partly closed 2026-11-26: one rebuilt module atlas 0.3.6 on Atlas main, staged in s3 game-copy/atlas-main; s3 queues still pin the branch builds (re-pin open, docs/031 §11)** **0.3.8 (oop, seed) staged in s3 game-copy/atlas-main2; re-pin still open** |
| G-025 | 028b7 §0, §5 (branch) | no CAW run: `road` / `routing` steps, B7 DLL, jobs `strip-road-4096`, `stitched-4096-gates`, `world-8192-b7`, `mr2-regions` all dry-run only; need quiet machine (no TS3W) | CAW, W8192, regions | GAME | CAW jobs | ~5-6 min each; world-8192-b7 30-60 min; mr2 ~5 min/region |
| G-026 | 028b7 §3 | CAW engine save writes v4 at 8192 m through the 7 stubs, CAW reader reopens it; memory risk (cap 3,900 MB) | CAW, W8192 | GAME | `world-8192-b7` | 30-60 min |
| G-027 | 028b7 §2 | strip generator carries a non-empty road resource `0x9063660E` through (inferred: copies template resources) | CAW, W8192 | GAME | `world-empty.ts check --strip` on first road output | 10 min |
| G-028 | 028b7 §1 open, I-028-1 | first-piece port-0 snap like last-piece snap; spline length limits (32 m legs); junction port within snap range of road end; junction rotation convention | CAW | GAME | `strip-road-4096` + `stitched-4096-gates` (`roads=217` read back) | in CAW jobs |
| G-029 | 028b7 §2 | `world-stitch.ts split` accepts junction-on-seam gate (z 2048, x 3100), refuses seam-crossing piece | CAW, regions | GAME | `stitched-4096-gates` then split | 15 min |
| G-030 | 007 I-007-1, §11 F2, P2 | second save cycle over one lot via `0xC6F520` yields page-local indices with no global effect: not run | P1 | GAME | P1 probe job (020, queue `atlas-p1-probe-1126`) | 3-4 jobs |
| G-031 | 007 I-007-2, §11 B1, kill 2 | runtime half: `0x94FF00` / `0xC70320` / `0x94EF80` run again in play without script error, id clash, routing fault on 3 lots (static half closed 016) | P1, LoaderA | GAME | P1 probe jobs | same jobs |
| G-032 | 007 I-007-3 | token seeding of writer visited table (private field) round-trips to live object: shape verified 016, round trip not run | P1 | GAME | P2 round-trip diff job | 3 jobs |
| G-033 | 020 gap 8 | `mono_add_internal_call` (`0xE82550`) from helper thread safe [inferred] | P1 | GAME | static read loader-lock path, else register on sim thread | 20 min |
| G-034 | 023 §0, §4, §6, §8.1, I-023-1 | every ms per lot (ordinary 20-80, dense 95-455, steps 4/5/6/8 split); probe timers built, never run | P1, LoaderA | GAME | game job: probe `out/drop/in/verify` on 10th pct, median, largest lot, 2 cycles; read `p1 time in` / `p1 time init` | 30-60 min, 2-3 jobs |
| G-035 | 023 §6 | thunk `ret` forms (`0x950240` ret 4, `0x94FB60` ret 8) "recheck with capstone before build" (timers now built: rechecked?) | P1 | GAME | static capstone check of the built thunks | 10 min |
| G-036 | 025 §9.2 gap 1 | probe `run` does `out` then `drop` at once: drop meets verify-pending (3) | OOP, P1 | GAME | harness: retry drop / wait verify | 15 min |
| G-037 | s3 362 §5.1, §4 (branch) | main-heap walk time `us=` in game and growth with fragmentation (lock hold); `simhc-correct-1126` dry-run only | P1 | GAME | run `simhc-correct-1126` (BP 10 min, Bin state apex) | 10 min + setup |
| G-038 | 023 §9.7 kill 4, §9.10 gap 1 | parked node (state 4) read by EA code in a failing way between bind and release; loader A not run | LoaderA | GAME | game job `loadA` + compare mode (census, field walk) | 8-15 min + 1 h setup, 4-6 jobs |
| G-039 | 023 I-023-10, §9.8.2 | parking complete? only named funcs read; what else writes state 2 besides `0xD7EED0` not found | LoaderA | GAME | static: xrefs writing `[node+0x20]` (REA) | 30-60 min |
| G-040 | 023 §9.10 hook table `0xD80E9E..0xD8130B` | object destroyed while parked keeps node; after release EA runs `PostLoad` on it. Vanilla drops a state-0 node; ours inits a destroyed object: not vanilla-equal [inferred] | LoaderA | GAME | static: what `0xD7FE80` does with a node whose object is gone; then forced destroy-while-parked game job | 30 min static + 1 job |
| G-041 | 023 §9.10 gap 4, §9.10.1, I-023-13 | whether a host pass runs between our release and a flagged save's write (task order); save drain prefix built, not run | LoaderA | GAME | game job: save mid-release on dense lot, reload; check `save-drain` lines | 8-15 min + setup |
| G-042 | 023 §9.10.1 | travel saves (`SaveTravel`, NRaas Traveler) write parked objects un-init; prefix fix built, not run | LoaderA, rebase | GAME | game job: travel out/back with loader A in flight | 15 min + setup |
| G-043 | 023 §9.10.1 | whether EA's save writes the save task's own frames (bracket frame on stack during yields) not read | LoaderA | GAME | static: script-state/task save path | 30-60 min |
| G-044 | 023 §9.10 `stuck` | released nodes still state 0 after 600 ticks: cause unknown if seen | LoaderA | GAME | watch in first job | in jobs |
| G-045 | 023 §9.8.3 | which footprint flush runs first after a page-in [open]; native caller of `InvokeAddPortalsCallback` not traced | LoaderA | GAME | static + routing check in loader A job | 30-60 min |
| G-046 | 022 I-022-11, §11.1 row 4, §11.2 "Region R" | parking household of R survives EA's travel save and a later load with B live (script side read; native save + game not) | freeze, regions | GAME | RG-3 game job (leave B, save, reload R) | build RG-3 2-4 h + 2 game jobs |
| G-047 | s3 361 F0b, RG-3 | parking household in region across save + load; fetch via travel-import branch (GameStates.cs:2122-2166) inferred; FZ-2: no hold time stored after release/re-apply | freeze, regions | GAME | RG-3 jobs (docs/019 §7) | 2-3 jobs |
| G-048 | 022 I-022-22, §11.1 row 5, §11.2 "Fetch form" | fetch = EA import with one managed branch (twin dropped, R's B moved by silent add, no merge): not built, not run | freeze | GAME | RG-3 build + fetch game job | 1-2 h + 1 game job |
| G-049 | 022 [FZ] §11.4, I-022-35 | FZ-1 game test: s3 queue `atlas-frozen-sim-1126` (branch `feature/atlas-frozen-sim-1126`) not run; hold/release exactness in game unproven | freeze | GAME | run queue | 15 min + setup |
| G-050 | 022 §9 RB-1, KC9, I-022-8 | vacated-range scan tool + shadow counter "household task stacks clean" not built; clean-moment rate unknown (<1% kills window) | rebase | GAME | build tool + 2 game jobs on an EA world | 3-5 h + 2 game jobs |
| G-051 | 028 §5 Q1 | `kEffectNames` / `kEffectRadiuses` EP10 tuning values and cloud effect draw cost; 029 EdgeClouds takes the first name, up to 48 instances | rings | GAME | static read of EP10 tuning XML; draw cost from a rings job (ms/s with EdgeClouds on/off) | 30 min + 1 job |
| G-052 | 029 §7, §5 (branch) | rings build (0.2.2-rings, rings-1) not run: three entry jumps `0xAD9F80`, `0xAC3680`, `0x742A50` in real image, Mono IC ABI (whole metres), EdgeClouds placement (C#, no self-check) | rings | GAME | queue `atlas-rings-fog-1126` (s3 `feature/atlas-rings-fog-1126`) + screenshots | 15 min + setup |
| G-053 | 029 C-029-1 | writing `sky+0x840..+0x85F` changes `FogParams` (`sky+0x7A0`) next frame | rings | GAME | rings job: `atlas:fog readback ... match` at far camera | in rings job |
| G-054 | 029 C-029-2, C-029-3, §2 | veto at `0xAD9F80` leaves lot without imposter and EA re-shows later; `0xAD9C00` free from show-path context safe; imposter `+0x2C` is the lot (inferred, vtable-checked at run time) | rings | GAME | rings job: veto/drop/shown lines, no FAULT over pan | in rings job |
| G-055 | 025 §0, §8, §9 A1, K2 | our pair (ts3native+ts3fixes) never run with `restart_host` on; s3 docs/305 queues not run | OOP | GAME | game job: compat run, Bin state `apex-oop` | 20-40 min + 3-4 jobs |
| G-056 | 025 §9.2 gap 1 | script half not written: `Native.OopGate` never called (D6 stands down after 600 s), no notices, no `OopSaveOk` save hook | OOP | GAME | build script half | 1-2 h **Closed 2026-11-26: Oop.cs script half merged (D6, notices, save gate oop order 30), docs/031 §11.1** |
| G-057 | 025 I-025-6, §6.4 | unsigned x64 plugin DLL not flagged by Kaspersky | OOP | GAME | game job with plugin loaded | in A1/A3 job |
| G-058 | 027 §4 Q4 | restart host relaunch under Steam and EA app unverified (Apex doc "Unverified"); Atlas gate re-run inherits it | OOP | GAME | relaunch job on Steam (Bin state apex) | 1 job |
| G-059 | s3 361 §6.4 open, §4 | pool outfit load cost and description create cost unmeasured (go-live budget; Sim object 15-30 ms docs/324) **P2/P3 jobs written (2026-11-27, docs/048 §6): the shadow job logs `us=` per create; not run** | seedSims | GAME | P2/P3 jobs | in P2/P3 |
| G-060 | 005 §8.1 rest, 009 §8.1 | paint in last tile row (index 65,535) never written + read back in CAW; cap "fits exactly" only static (V-005-5) | CAW, P0 | SHIP | CAW job: `paint` step via brush struct, `call world ExportBlendLayerMap`, decode PNG | 30-60 min + 1 CAW job |
| G-061 | 011 M2, C-011-1, C-011-5, 012 §3.3 | first filled 4096 m load by owner: row 1 total, lot pool peak (`lp*`), routing per-lot (row 13), physics (row 19); decides part C at 4096 | P0, P1 | SHIP | `[MemDiag] AllocSitesOwners` job on filled test world | 1 job + world |
| G-062 | 011 open 3, rows 18-19, 012 §3.2 R-c | scene and physics MB unmeasured at any size (+18-315 at 8192) | P0, W8192 | SHIP | P0 rerun + MemDiag | in P0 jobs |
| G-063 | 012 §8 (s3 docs/360) | heights (134 MB) + optimizer copy (268 MB) loaded on demand, freed on unload: live probe pending; budgets count as resident | P0, W8192, rings | SHIP | live probe in P0 / edit-mode job | 1 job |
| G-064 | 014 §0, §5.3; 017 §4.1 | No size verdict: no world past 2048 m has loaded. Jobs `atlas-p0-cawflat-4096` and `atlas-p0-thinu-4096` ready, not run | P0 | SHIP | game job queue `atlas-p0-caw-1126` | 2 x 12 min + setup |
| G-065 | 017 I-017-1; 017 §1 | Packed CAW save (no config tables, no World.ini, no 0x06CE4804) loads as a new game. Reader of 0x06CE4804 at `0x9AA3BA` unread | P0, CAW | SHIP | game job cawflat-4096; static read `0x9AA3BA` (Ghidra) | 12 min job / 20 min static |
| G-066 | 017 §1 | Packed CAW world lacks 0x05DA8AF6 (layer map 0): every in-bounds point counts routable off-lot (s3 I-107-27). Fallback = harness `export` step (not built) | P0, CAW | SHIP | first route job on cawflat; or build harness export step | job 12 min / export 1-2 h |
| G-067 | 014 I-014-3; 017 I-017-4; 052 §1 | `SceneQuadTree` read from `[Config]` of Default.ini: refuted in practice (11-27 jobs), cause open (052 I-052-1); chain `[0x11D1860]+8 -> +0x2C` verified (V-052-1) | P0, W8192 | SHIP | ConfigProbe line of the next P0 job | rides job |
| G-068 | 014 §5.3 | docs/008 P0 outputs still open: physics reject counter, far-corner poses, memory lines on a 4096/8192 world | P0, W8192 | SHIP | P0 load jobs with poses + `[MemDiag]` | rides job |
| G-069 | 021 §2, §10 WS | `tools/world-stitch.ts` does not carry the eight imposter keys (instance = lot id); stitched lots without them retry alloc/lookup/release every frame and show bare ground | P0, rings, CAW | SHIP | add key carry + remap; file check | 20-30 min |
| G-070 | 016 §8.8; 017; 018; 019; 020 §2.8; 021 open 7; 015 | EA 1.69 not mapped for any address in 013-021 (atlas.asi P0/P1/W8192/fog/imposter stand down off Steam 1.67) | P0, P1, W8192, rings | SHIP | signature-match map of 1.69 exe (ts3-static-re) | 3-6 h |
| G-071 | 005 §6, 009 §5, §7, §8.5, I-009-1 | proxy `winmm.dll` (size list RVA `0x17E70`) not built; load before New World dialog inferred; route A / B never tried by hand; registry-answer hook for players not built | CAW, W8192, regions | SHIP | build log-only proxy, drop in `caw-copy/`, run `smoke.json` with plain `CAW.exe`; then 4-byte write + UI-automation dialog with 4096 PNG | 30-60 min + 2 CAW jobs |
| G-072 | 006 I-006-2, 008 §0, 010 §3 | `0xFFFF` marker collision at chunk 65,535 inferred; world rule "no waypoint in chunk 65,535" not in world check | W8192 | SHIP | static of marker users (s3 docs/99 sites) + world-check rule | 30 min |
| G-073 | 007 §14.6, 011 M5, 018 I-018-1 | owner of 86.8 MB save view (not the image's mapping `0xEA4E9F`) and how it scales with world size | P1, W8192 | SHIP | capture section owner at travel save; `diag: mem` low point on 4096 m save | 1-2 jobs |
| G-074 | 008 B7, §2.5, 026 §8 | CAW at 8192 m not built: proxy size table, wide paint writer `0x101F0DE0` + reader mirror, physics root `0x10ABF334` data write | W8192, CAW | SHIP | build in proxy DLL + CAW job | 3-5 h + 1 CAW job |
| G-075 | 008 B4, 004 §3.7 | B4 checks each `0x9063660E` list < 65,536, but link ids are u16 1-based over lists 1-4 combined: combined total cap not in world check | W8192, regions | SHIP | world-check rule + self-test | 30 min |
| G-076 | 010 I-010-4, 026 §12 | vanilla with version-4 paint map: unpainted terrain or failed load (4 callers of `0xC29DB0` untraced) | W8192 | SHIP | static of callers + 1 game job without switch | 30 min + 1 job |
| G-077 | 010 §3, 026 open table row 5 | mod's R7 stub (`[EaCrashFixes] PortalFlagRefs`, jump at `0x82A1CF`) still decodes 14 bits: wrong blocked flag above chunk 16,383 when on | W8192 | SHIP | same rebuild in sims3-modernization stub | 30 min |
| G-078 | 012 C-012-4, kill 4, BK1-BK3 | page made in a bake world loads in shells-only final world; disjoint id ranges per bake set; nothing built | W8192, P1 | SHIP | BK2 bake job, 3 lots | 4-6 h + 4-8 bake loads |
| G-079 | 012 part E, 015 | paint tile pager (nine accessor functions, 8192 only) undesigned / unbuilt; three-layer cap fallback | W8192, OOP | SHIP | design from 015 §1.4 | 4-8 h + 2 jobs |
| G-080 | 017 §2.5 | Uniform id grid makes whole world type id 0 (surface type, footsteps): not shippable; real type-map writer needed for shipped worlds | W8192, CAW | SHIP | write type map from paint in `world-empty.ts`/stitcher (layout 018 §4) | 1-2 h |
| G-081 | 017 §4.3 | CAW at 8192 m: size-list patch (proxy `winmm.dll`, RVA `0x17E70`) or PNG swap not built; CAW paint writer `0x101F0DE0` 2-byte tile index wraps past 65,535 tiles (needs B2 wide format in CAW); CAW physics root `0x10ABF334`; CAW memory for 8193^2 heightmap unmeasured; "unpainted flat world saves without B2" inferred | CAW, W8192 | SHIP | build proxy (docs/008 B7) + CAW job | 3-5 h + CAW jobs |
| G-082 | 026 §9.4 (ref 017) | Strip 8192 world has lots only in origin 4096 m quarter; lot per quarter needs CAW 8192 or moved quarters | W8192, CAW | SHIP | generator lot-move or CAW 8192 | 1-3 h |
| G-083 | 015 §7 head; 019 §1.2, §5 | Heights + optimizer copy load on demand (s3 docs/360, static only, live probe pending): 015 H1, H6 and §4 MB tables and the 019 terrain floor +233-607 MB at 8192 m need re-read | W8192 | SHIP | re-read 015 §2/§4 vs s3 docs/360; live probe of height-map alloc in edit modes | 30-60 min static + 1 game job |
| G-084 | 015 I-015-5; 018 §6 | 8192 m MB: paint 200-420 MB, type map ~35 MB, layer count 46-256 all inferred | W8192 | SHIP | `[MemDiag]` lines on 8192 strip/thinu load | rides job |
| G-085 | 019 §1.2 | Water/footprint grid G resident 17/67/268 MB at 4096/8192/16k m inferred | W8192 | SHIP | memory line on large load; static size read at G alloc | rides job |
| G-086 | 015 H7, V-015-9 | Second full height map in water-grid build `0x6729D0` (`0xC2A370` at `0x672B19`): release unread; 134 MB transient at 8192 m | W8192 | SHIP | static read free path of `0x6729D0` | 30 min |
| G-087 | 019 I-019-11, §H.3 (a)(b) | Ring budget: largest free block after load on big world with one town; MB per lot/square from real page-out, dense vs suburban (rates are even-density estimates) | rings, W8192 | SHIP | P0 large load `[MemDiag]` + P1 page-out lines | rides jobs |
| G-088 | 025 §9.2 gap 3 vs §6.1 | `atlas.cpp`, `world8192.cpp` apply patches in `DllMain` before gate: "no patches before Armed" not met | OOP, W8192 | SHIP | move installs behind gate | 1-2 h **Closed 2026-11-26: patch registry on main holds every installer (physics root, W8192, rings, freeze, rebase, loader A, seed) until the gate passes (docs/031 §11.1)** |
| G-089 | 026 §7#4, I-026-2 | saver hooks (`0xC22A9B`, `0xC22C54`, `0xC228DC`, `0xC22905`) unexercised; 3rd written byte = reader's flag byte (block loader not read) | W8192 | SHIP | static read of block loader; edit-in-game world save + reload job on a wide map | 30 min static + 1 job |
| G-090 | 026 §3.3 | v4 in world files: option (a) game writes v4 for world files / (b) generator+CAW only / (c) v4 sidecar; Rodney decision pending (rec. a) | W8192, CAW | SHIP | Rodney decision | min |
| G-091 | 026 §4, §7#5 + s3 362 §6 (branch) | Atlas side after 362: Atlas must check ts3native >= 0.36.306-simhc1 before calling R7 covered; stand-down text "stub keeps 14-bit decode" outdated; older ts3native + `PortalFlagRefs=1` (mod default) = blocked flag restored to congruent chunk above 16,383 | W8192 | SHIP | merge s3 362 branch; Atlas version check + log text; job 2 with PortalFlagRefs=1 | 30 min + 1 job |
| G-092 | 026 §7#8, 028 hdr, 029 §1, 361 §6.4/6.5/F0b, 362 §5.3 | EA 1.69 (and retail 1.67): atlas.asi stands down; no sig scan; S1/S3/F0b script reads, fog/imposter/save-entry sites, heap `0x011CB864` offsets all unread on EA 1.69 | W8192, rings, seedSims, freeze, P1 | SHIP (EA-app users) | per-site signature scan on EA 1.69 copy; decompile diff of touched script classes | 1-2 h per lane |
| G-093 | 026 §7 tail (docs/008) | B4 road list counts (world file check only), B5 `SceneQuadTree=8192,512,8` (queue sets it, unproven), B6 memory (docs/012) unbuilt | W8192 | SHIP | per docs/008/012 | B6 multi-day; B4/B5 in jobs |
| G-094 | 027 rule 14, §1.2 B10 | atlas.asi, its sites and the R7 / PortalFlagRefs coordinated entry are not in s3 docs/68 / `hook-table.csv`; Apex conflict scan blind to Atlas (0 "atlas" hits) | W8192, rings | SHIP | add rows to s3 docs/68 (incl. 029 sites `0xAD9F80`, `0xAC3680`, `0x742A50`), run `tools/hook-table-export.ts` | 30 min |
| G-095 | 028b7 §3, docs/008 §2.5 | CAW routing writer at 8192 m (14-bit portal chunk field) unread: what CAW stores for portals above chunk 16,383 | CAW, W8192 | SHIP | static read of CAW `Sims3Common.dll` writer mirrors of game `0x6213E9`/`0x82CE61`/`0x832DE0` | 30-60 min |
| G-096 | 005 §4, §7.6 | lot-id generator `0x105C0CB0` 16-bit helper unread; duplicate ids if two sources derive from same EA world (stitcher must check) | CAW, regions | SHIP | stitcher duplicate-id check + self-test; static read of helper | 30 min |
| G-097 | 005 §7.5 | only chunk resource 0xAE39399F (`0x10254AC0`) seen keyed `z x 0x10000 + x`; other per-chunk types inferred same; moved chunks need new keys | CAW, regions, rebase | SHIP | static read of chunk resource writers in `0x10252000..0x1025B000`; CAW reopen of stitched world | 30-60 min |
| G-098 | 005 §7.4 | paint layer merge by texture across sources is design only (max 256 layers, 1-byte index) | CAW, regions | SHIP | stitcher layer-merge self-test + CAW reopen | 1 h |
| G-099 | 009 §0 V-009-5, 005 §0 | CAW memory only for empty world (1.45-1.49 GB AS); session with lots, objects, routing, export unmeasured | CAW | SHIP | CAW job with lots + routing rebuild | 1 CAW job |
| G-100 | 022 [RF] §5.3 gaps, §9 MR-1 | no CAW open of a split region file yet (lot contents, cells) | regions, CAW | SHIP | MR-2 CAW job: open, save, export each region | 1-2 CAW jobs |
| G-101 | 022 [RF] §5.3 gaps | lot sub-resources other than the lot record and per-cell `0x033B2B66` / `0xAE39399F` bodies not re-positioned or rebuilt | regions, CAW | SHIP | CAW open + rebuild; compare | 1 CAW job |
| G-102 | 022 §9 MR-2 | harness post-save repair + routing + export per region (docs/009 §8 items 3, 4, 8 open) not built | regions, CAW | SHIP | build + 3-5 CAW jobs | 2-3 h + CAW jobs |
| G-103 | 028b7 §3, I-009-1, I-028-3 | player-mode proxy `winmm.dll` loads in real CAW; harness host maps `CAW.exe` as image; live `CAW.exe` size list (RVA `0x17E70`) is the copy the dialog reads | CAW | SHIP | CAW job with `Verbose=1` (log says where found) + player-mode open of New World dialog | 30-60 min |
| G-104 | 007 §10 kill 3, P2 | paged-out + paged-in lot equal to untouched lot (count, ids, persisted fields): not run | P1 | SHIP | P2 save both arms, diff records | in P2 |
| G-105 | 007 I-007-5, §14.9, 020 header | native source of game guid (`GetCurrentGameGuid`), stable per save, survives Save As / hand copy? (020 stores u64 guid; source unread) | P1 | SHIP | static read of native guid + matrix rows 3a, 3b, 6 | 30-60 min + jobs |
| G-106 | 007 I-007-6, §12 row 7 | vanilla loads paged save, far lots unfurnished, no script error: not run | P1 | SHIP | game job without mod | 1 job |
| G-107 | 007 I-007-4, §9, §10 kill 5, P6, 012 C-012-8 | MB kept out (66-150 at 4096) and save-time transient cut (-30..-39%) inferred; largest free block A/B vs off arm not run | P1, OOP | SHIP | P6 A/B on stitched 4096 m world | 1 h + smoke + 4-6 jobs |
| G-108 | 007 §9, 023 | page-in cost "tens of ms" (023: 20-80 ms ordinary, 95-455 dense) still estimate; kill 7 (>1% page-ins over household ceiling) untested | P1, rings, LoaderA | SHIP | P1 probe QPC timers | in P1 jobs |
| G-109 | 007 §11 B2 | batch destroy of a lot's objects at runtime: routing rebuild cost unknown (bulldoze `0x7868E0`) | P1 | SHIP | P1 probe timer + routing fail-fast | in P1 jobs |
| G-110 | 007 §11 B4, §4 | NPC lot-scoped queries (story progression, services) and 297 world-wide type queries on paged lots: census not done (docs/320 b5) | P1, seedSims | SHIP | static grep of decompiled scripts, class per query | 1-2 h |
| G-111 | 007 §8 last row | write-ahead hook site for mod saves skipping `OptionsModel.SaveGame` (`LoadSaveManager.SaveGame` or lower; s3 docs/343 SD-4) | P1 | SHIP | static managed save path + NRaas save paths | 30-60 min |
| G-112 | 007 §6.4, §12 | 21-row save matrix (incl. EA 1.69 rows, crash kills, travel, Edit Town, thrash) not run | P1 | SHIP | game jobs per row | nights |
| G-113 | 007 §10 kill 8 | NRaas ErrorTrap / Overwatch walk every object: stand-down detection not designed or tested | P1 | SHIP | static read of their timers + 1 job with each | 1 h + 2 jobs |
| G-114 | 007 §8 travel rows | paging off in destination; return matched by stamp: untested | P1, freeze | SHIP | matrix row 8 | 1-2 jobs |
| G-115 | 011 M4, C-011-3, 012 O6 | far residents as `SimDescription` only save 70-173 MB (4096) / 290-868 (8192): unmeasured | seedSims, P1 | SHIP | s3 LZ-8 A/B | s3 plan |
| G-116 | 011 row 9, 012 D0, C-012-3 | managed bytes per `SimDescription`, household, lot script object; lot share of row 10 | seedSims, freeze, P1 | SHIP | D0 (s3) class census | 1 h + 1 job |
| G-117 | 012 M2a, C-012-9, kill 6 | `[LotPool] Trim` off/on, `lp*` counters, AllocSitesOwners at load, rig pose core list `0x11CD8C0`: row 1 per resident town (not per town on disk / lot shells) unproven | P1, OOP | SHIP | 2 jobs on EA world, no build | ~30 min + 2 jobs |
| G-118 | 012 C-012-2, 015 §0 | per-lot routing data leaves only via bulldoze free path `0x829D50` / `0xAB1EB0`; safe to call from pager? row 13 "0-60 kept" unknown | P1 | SHIP | P1 probe memory line after page-out calling it | in P1 jobs |
| G-119 | 012 §3.1, §4 P4 | page manager: resident budget K from largest free block; page-in bursts adding never-freed cores (row 1 creep) inferred | P1, rings, LoaderA | SHIP | P4 design + thrash job | 6-10 h + 5 jobs |
| G-120 | 012 open 1 | far-object model computes paged lot from page record alone or needs resident summary (s3 docs/350) | P1, freeze | SHIP | static design read of s3 docs/350 | 30-60 min |
| G-121 | 012 open 2 | far-town population at new game: households in pages (token `household`) vs population sidecar (s3 docs/361 seed-only) | seedSims, P1 | SHIP | design decision | 30 min |
| G-122 | 015 §3, §5.5 | After `0xAB1EB0(lot,0)`: lot edge waypoints, water-grid marks, footprint maps left behind [not read]; `LotTable_GetOrInsert 0x62EAB0` re-inserts on miss so table can grow back while paged; kill 5 (memory drop) untested | P1, rings | SHIP | static read callers of `0x62EAB0`; P1 job memory line with routing node freed | 1 h + job |
| G-123 | 015 §3 vs 020 §2 | P1 probe `drop` destroys objects only; it never calls `0xAB1EB0(lot,0)`, so per-lot routing node stays and C-012-2 is not exercised | P1 | SHIP | add call to probe drop (before world removal; not via `0xB04AF0`) | 30-60 min build |
| G-124 | 013 I-013-3; 020 §9 | File-byte shares carry over to memory | P1, rings | SHIP | P1 probe `p1 mem` lines vs page bytes | rides P1 job |
| G-125 | 013 §0 | Bridgeport played save 43% clean (< 60% kill line); passes only with far Sims (no Sim objects) | P1, seedSims | SHIP | P4 selection with far Sims; recount after far-Sim machine | design 1 h |
| G-126 | 013 open 2; §5, §7 | Spawner links to world layers (624/377/410 refs) and role venues: token both sides or keep resident/pin | P1 | SHIP | P2 design + census recount | 1-2 h |
| G-127 | 013 open 3; §1 | References inside saved task stacks (`TaskStateCollection`, 69-141 KB/save) unseen | P1 | SHIP | decode task-state format in `lot-census.ts` | 2-4 h |
| G-128 | 013 §5 | Shared owned records not covered by static list: role records (Bartender/Bouncer/Pianist), `OccultVampire`, `ProSports`/`Celebrity` career records, `ReactionBroadcaster` shared with a buff, routing adaptors | P1 | SHIP | P2 rule per class (static read decompile) | 1-2 h |
| G-129 | 013 §8 | No store / mod objects with own formatters in census (3 EA worlds, 1 harness household) | P1 | SHIP | census on modded save (compat set) | 1 h + save |
| G-130 | 016 §2; 020 gap 5 | `ReactionBroadcasterParams` at depth 2 (5 inside static tuning) copied not tokenised; EA writes static instances at runtime (CollectableRelic.cs:191, ImprovedProtestSituation.cs:2605) so a per-page copy may diverge | P1 | SHIP | P2: depth-2 reverse map; check mutation per class | 1 h |
| G-131 | 016 I-016-1; 020 I-020-1, I-020-2 | Lone `0xC70320` with own set pages in with no script error; page-out complete and lot unchanged; count/ids/classes restored, no dangling refs (incl. I-007-3 visited-table seed round trip) | P1 | SHIP | game job `atlas-p1-probe-1126` (3 lots for docs/007 kill 2) | ~15 min x 1-2 + setup |
| G-132 | 020 I-020-3 | Read through own stream context needs no resource-manager registration | P1 | SHIP | P1 job | rides job |
| G-133 | 020 I-020-4; 016 §3 | Host `+0x128` -> `0xD803B0(id,1,1,b)` drops cached handle entries; harmless for live objects | P1 | SHIP | P1 job + static read `0xD803B0` | 30 min |
| G-134 | 016 I-016-3; 016 §6.5; 020 gap 2 | Leaving resident classes (doors, portals) out of a page: vector-bounds swap for `0xC6F520` or own `0x939220` loop not built; probe drops whole lot incl. portals | P1, rings | SHIP | P2 build + P1-style job | 1-2 h + job |
| G-135 | 016 I-016-4; 016 §5 | Four Sim checks cover every Sim-side ref into a pageable object; posture container, carried objects not read | P1, rings | SHIP | static read posture/carry fields; P4 live census | 1 h + job |
| G-136 | 020 §9 | Route native destination point not read: a Sim routing to a far lot not named by a script field is unseen until within `FarM` (household-rule risk) | P1, rings | SHIP | static read native route destination (routing component / planner) | 1 h |
| G-137 | 016 §6.4 | Alarms/broadcasters owned by paged objects travel as an extra root of our class and re-register at page-in (`Lot+SavedData` stays resident) | P1 | SHIP | P2 build + job | 2 h |
| G-138 | 020 gap 3; 013 V-013-5 | Inventory contents of lot objects not in lot vector: get object token, die at drop, `in` fails with count | P1 | SHIP | P2 page content incl. inventory groups; probe picks lots w/o inventories meanwhile | 1-2 h |
| G-139 | 020 gap 4 | Token for every outside object (tens of thousands of records per page) | P1, OOP | SHIP | P2 lazy seeding / prune | 1-2 h |
| G-140 | 020 gap 7 | Not mirrored from `Lot_LoadObjectLayer`: script message scope `0x7D2DB0`/`0x7D2DF0`, per-lot manager `0xB22B00(lot+0x2B4,0)` | P1 | SHIP | static read both; add if needed | 30-60 min |
| G-141 | 020 gap 11, §9 | Manual player save in damaged session or at stage 2 not blocked (save-path guard = P3) | P1 | SHIP | P3 save guard | 1-2 h |
| G-142 | 020 §9; 019 §H.3(c) | EA main heap `[0x11CB864]` core count / free bytes inside cores not read: "no new cores" unprovable; burst raise may hold more than sum (cores never returned) | P1, rings, OOP | SHIP | write heap reader in atlas.asi + P1 job | 1-2 h |
| G-143 | 020 §9; 021 §3, IP-2 | `World.RegenImposter` not blocked for paged lots; `lot+0xBA` save/restore assumed enough; "imposter unchanged" shown only by dirty byte | P1, rings | SHIP | IP-2 build + P1 job look | 20-40 min + job |
| G-144 | 021 C-021-2 | Page-out leaves the three imposter scene objects alone (destroy path not re-read) | P1, rings | SHIP | P1 job screenshot from 300 m (RG-2) | rides job |
| G-145 | 019 I-019-6, I-019-9, §4.1, RG-2; 023 I-023-1 | ms per lot at page-in (est. 20-80 ordinary / 95-455 dense) and whether pager holds 1-2 lots/s under ~10 ms slice; car speeds not measured | rings, P1 | SHIP | P1 job with 020 §10 timers (small/median/dense) | rides P1 job |
| G-146 | 019 §T.5 | Save during preload never sees half a lot; manifest write vs EA save ordering [inferred] | rings, P1 | SHIP | static: sim-thread order of save vs step; save matrix | 1 h |
| G-147 | 019 §8.9 | D2 lots at save: parked with stamp or written back as pages (s3 `FlushAtSave=0`) | rings, P1 | SHIP | design decision (Rodney) | 30 min |
| G-148 | 022 §2.3 C1, I-022-9 | EA loader with saved lot state for a lot id the world file lacks (lot load around `0xC70320`, lot table build) | regions, P1 | SHIP | static read of lot table build; 1 no-mod game job (BK-0) | 1 h + 1 game job |
| G-149 | 023 §8.6, §9.6, §9.10; 025 header, §9.2 | EA 1.69: no address mapped; loader A, probe, `OopGate` IC all Steam 1.67 only | LoaderA, OOP, P1 | SHIP | static map on EA 1.69 exe (laptop) | 2-4 h |
| G-150 | 027 §0 break 1, §1.2 B6 | restoring an older Apex backup (zip of `.sims3` only) loses paged lots: manifest stamp missing, pages pruned (docs/007 §6.4 step 5) | P1, regions | SHIP | build rule 6 (pages of last 5 manifests, `manifest.<ticks>.json`); PR-S1 upstream | 1-2 h; PR-S1 ~1 day |
| G-151 | 027 §0 break 2, B9 | Apex export/import across machines carries no pages, far sidecar, placement file | P1, seedSims, freeze | SHIP | PR-S1 (save companions); `atlas-save.ts export` bundle for paged saves | ~1 day |
| G-152 | 027 §3 | Apex fork PRs PR-S1 (companions), PR-S2 (`*.worldset.json`), PR-S3 (Add into InstalledWorlds, no rename), PR-S4 (host relaunches saved save) only proposed: nothing built, tested or posted | regions, OOP, P1 | SHIP | build in fork with `installer/ApexSetup.Tests`, post per "Apex PRs post without asking" | S1 ~1 day, S2 ~2 h, S3 ~3 h, S4 ~1 h |
| G-153 | 027 rules 2-4, 7-8, 11 | Atlas tool rules not implemented: page-key collision check, keep file times, staged atomic save writes, own installer into `InstalledWorlds`, naming (main `<Set>.world` no `_`), set data under `ts3native\atlas\sets\` | regions, P1, rebase | SHIP | build in `atlas-save.ts` / installer | 2-4 h |
| G-154 | 029 C-029-4 | refused save (code `4281420`) shows EA dialog and leaves save file untouched | rings, P1, LoaderA | SHIP | job: refuse line, file time unchanged, reload earlier save | 1 job |
| G-155 | 029 §1 | travel save cannot be refused: runs with paged lots / P1 damaged / page-out open; only logged (`travel-unrefusable`) and `lot+0xBA` held | P1, rings, regions | SHIP | design: what a travel save writes for a paged lot; static read of travel-save path | 1-2 h |
| G-156 | 023 §9.7 kill 1, 2 | step 4 <10% (kills build B) / step 8 >70% (lever = s3 init work) not tested | LoaderA | SHIP | timer job | rides on timer job |
| G-157 | 023 §9.7 kill 6 | household-visible difference in compare mode | LoaderA | SHIP | compare-mode job | in loader A jobs |
| G-158 | 023 I-023-8 | staged order gives same objects as `0xC70320` | LoaderA | SHIP | compare-mode job | in loader A jobs |
| G-159 | 023 §9.10 gap 2, §9.9 | call (steps 1-7) still one piece 12-45 / 55-245 ms; own create loop A1/A2 not built | LoaderA | SHIP | build A1/A2 own loop (§3.1 L1) | 3-5 h, 4-6 jobs |
| G-160 | 023 §9.10.1 | `AtlasSaveBlock` is a logging no-op until `feature/rings-fog-1126` (docs/029, not on main) merges; timeout save not refused | LoaderA, rings | SHIP | merge rings-fog branch; force `save-drain-timeout` | 30-60 min + 1 job **Closed 2026-11-26: rings merged before loader A (docs/031 §11); the /alternatename fallback is gone, the link uses rings' AtlasSaveBlock** |
| G-161 | 023 §9.10 gap 5 | one lot at a time only; "between lots" never exercised | LoaderA | SHIP | multi-lot job once pager queues >1 | 15 min + build |
| G-162 | 023 §9.8.1, I-023-9 | build B: stream lock on 25 IC bodies + 2 `Serializer` calls (handle cache `[0x11D6838]/[0x11D683C]`) not built | LoaderA | SHIP (build B only) | build lock in guard thunks (s3 lane) | 6-12 h, 5-8 jobs + night |
| G-163 | 023 §9.8.1, I-023-11 | ctor allow-list: call index misses reflection/delegate calls and static reads unclassified (121 IC callers, 204 static writers) | LoaderA | SHIP (build B) | static: extend index or per-class review | 1-2 h |
| G-164 | 023 §9.8.1 (replaces kill 5) | share of pages with a delegate record or off-list class: count at page-out never taken | LoaderA | SHIP (build B) | game job or census over probe pages | 30 min + 1 job |
| G-165 | 023 §9.9, I-023-12 | own cursor reader (K records/slice, fix-ups) not designed in detail/built; step 4 stays 4-20 / 20-150 ms whole | LoaderA | SHIP | design + build | 6-12 h |
| G-166 | 023 I-023-3 | own loop over `0x939B60` across frames (L1) leaves world consistent | LoaderA | SHIP | probe job after A1 build | in A1 jobs |
| G-167 | 023 I-023-6 | nothing but page-in reads a lot under §3.3 rules | LoaderA, rings | SHIP | static + compare job | 1 h |
| G-168 | 025 §9.2 gap 4, A6 | `Prepare`/`Fetch` not wired into staged loader | OOP, LoaderA | SHIP | build A6 | +1-2 h |
| G-169 | 029 §3 | Loader A (`feature/loader-a-1126`, uncommitted) not wired to `AtlasSaveBlock(2,...)` / `AtlasPagedLot` | LoaderA, rings | SHIP | wire at merge | 30 min **Closed 2026-11-26: loader A sets source 2 through AtlasSaveBlock, op 3 calls AtlasPagedLot(lot, 0) (docs/031 C3, §11)** |
| G-170 | 012 C-012-7, O8, open 5, I-019-7 | EA world switch as region change < 90 s; region size for plan B | regions, freeze | SHIP | game job timing a travel-style switch on stitched worlds | 1-2 jobs |
| G-171 | 019 §8.1, I-019-12; 022 §6, §11 | EA travel: switch with no Sim; traveller left in a frozen region `.nhd`; whole-world freeze needed for exactness (F0/F0b in 022 §11) | freeze, regions | SHIP | RG-3 game probe (2 region worlds, travel) | 4-6 h + 2 jobs |
| G-172 | 019 I-019-7, §8.5; RG-3 | World switch < 90 s on Apex; load time of a filled region world | regions | SHIP | RG-3 timing job | rides RG-3 |
| G-173 | 019 §8.3, RG-5 | Far machines evaluate from sidecar snapshot alone (no `SimDescription`/lot shell in memory) | regions, seedSims | SHIP | s3 design (docs/345, 350, 361) | 3-5 h design |
| G-174 | 022 G1: §0, §8.7, §8.7.6 #7, §8.7.8 open #7, §11.1-11.3, [FZ] §11.4 | EA 1.69: no exe address and no script line re-checked; every RB address (`0x11DC350`, `0x6FCF50`, `0xAB8CF0`, `0x594300`, `0x7D98C0` ...) and every F0/F0b/FZ-1 site is Steam 1.67 only | rebase, freeze, regions | SHIP | static: address map 1.67 -> 1.69 on the EA exe copy + script decompile diff of the FZ-1 swap targets | 2-4 h |
| G-175 | 022 §2.2, §11 F0 item 6, §11.1 row 11 | unmodded load of a `.sims3` whose current world is a region (UserCreated, world type Base) reached by travel: not traced. Switch-mode "no-mod by construction" rests on it | regions, freeze | SHIP | static: save-load world-name -> package path + travel state at load; then 1 no-mod game job | 45 min + 1 game job |
| G-176 | 022 §6.4 | `frozenTwinDropped` cleanup (stale B in R after no-mod play) and greyed "region unavailable" + bring-home: not built | freeze, regions | SHIP | FZ-2 build + job | 1-2 h + 1 game job |
| G-177 | 022 §2.1, §9 S-1, KC6 | switch-mode load of a filled region: only 43 s thin 2048 m measured; filled time unknown vs 90 s kill line; S-1 read-ahead not built | regions | SHIP | build S-1; 2 game jobs on a filled region | 1-2 h + 2 game jobs |
| G-178 | 022 §2.3 C2, I-022-9, Q-A | EA load fixup for a household Sim saved outside main bounds | regions, freeze | SHIP | static: Sim load position validation; 1 no-mod game job | 1 h + 1 game job |
| G-179 | 022 §2.3 C3 | the single place that turns the save's world name into a package open; whether a name swap suffices | regions | SHIP | static (REA) of world-open path | 45 min |
| G-180 | 022 §4.1 | game-side lot placement test (Edit Town) not located; CAW twin `0x1023EDD0` only; seam veto needs it | regions, rings | SHIP | static: REA search from the CAW twin's logic in TS3W.exe | 1 h |
| G-181 | 022 §4.3 | EA behaviour for a world file edited under a save [community]; region reset offer for "changed under the save" not built | regions | SHIP | game job: edit region, load old save | 1 game job + 1 h build |
| G-182 | 022 §3.1, Q-E, docs/027 §2.2 | where blocks go: 022 `blocks/` subfolder vs docs/027 top level of `InstalledWorlds`; whether EA reads `InstalledWorlds` subfolders [unknown, docs/027] | regions | SHIP | static: EA world list scan; or no-mod game check | 30 min + 1 game job |
| G-183 | 022 [RF] §5.3 manifest | `seaLevelM` taken from `--sea`: where a world stores its sea level not known (docs/004 Q4) | regions | SHIP | static read of world resource with sea height (`0xC61670` reader) | 30-60 min |
| G-184 | 022 [RF] §5.3 gaps, §3.4 step 2 | layer objects (`0x4D1A5589`, `0x04A4D951`) not cut: transforms not decoded, stay in main region **transforms decoded (2026-11-27, docs/047 §8.2, V-047-8); lot lists move with their lot in split, layers move whole in carry; cutting a layer into regions needs a key-table remap (G-520)** | regions | SHIP | static decode of layer object transforms (docs/004 §3.7) | 1-2 h |
| G-185 | 022 [RF] §5.3 gaps, §9 MR-3, §3.4 step 6 | blocks and proxies: rebuild, staleness, proxy bake (docs/019 §3), gate junction merge in `world-stitch.ts`: not built | regions, rings | SHIP | build | 3-5 h + 2 CAW jobs |
| G-186 | 022 [RF] §5.3 gaps | installer step (copy into real `InstalledWorlds`, docs/027 rule 7) and `.sims3`/save-side rules not in the tools | regions | SHIP | build installer step | 1-2 h |
| G-187 | 022 §9 MR-4 | load check in `atlas.asi` (closed regions, message, sidecar hashes) not built; [RF] `checkSet()` is its reference | regions | SHIP | build + 2 game jobs | 2-3 h + 2 game jobs |
| G-188 | 022 KC4 (§10) | split then stitch of a block not compared byte for byte (heights, paint map, roads, lot table); [RF] round trip covered split + check only | regions | SHIP | tool run: stitch the 4 split regions of `AtlasCawFlat_4096`, diff | 30 min |
| G-189 | 022 KC5 (§10) | repair never changes main world / never moves terrain under a lot: [RF] synthetic self-checks only, no real CAW set | regions | SHIP | repair on a CAW-authored set + MR-2 job | 1 CAW job |
| G-190 | 022 §8.2 saved positions, §8.1 | save with window not at origin: slide back before native save or sidecar origin [inferred, undecided]; saves follow C1-C3 | rebase, regions | SHIP | design choice + RB-4 save job | 30 min + 1 game job |
| G-191 | 027 §4 Q1, U-027-1 | EA new-game chooser: lists region files in `InstalledWorlds` as startable? reads subfolders? | regions | SHIP | no-mod chooser look with a test set installed (no load), or static EA world enumeration in TS3W.exe | 10 min look / 1 h static |
| G-192 | 027 §4 Q2, U-027-1 | EA load when a save's `.nhd` names a missing `.world` (deleted region file) | regions, rebase | SHIP | static EA load path, or no-mod job with one region file removed | 1 h / 1 job |
| G-193 | s3 361 §2.4 Q6, docs/022 Q-A | saves of seamless block mode with a household Sim outside main world | regions, rebase | SHIP | Rodney / design | - |
| G-194 | 019 §8.11 | s3 docs/361 seed-only Sims: static checks S1, S3 open (Q6, Q7 since answered by 022) | seedSims, freeze | SHIP | s3 static checks | 1-2 h |
| G-195 | 022 §11.1 "side effects" | arrival disposal clears mini-record "instantiated" bit for live B (re-set needed; load fix-up repairs it per §11.2); R's household count one too high ("left behind") | freeze | SHIP | RG-3 game job, log both values | in RG-3 job |
| G-196 | 022 I-022-10, §11.1 row 10, Q-B | U1b (B kept in exported household, off traveller list, merged into home copy at switch) inferred; Rodney has not chosen U1b | freeze | SHIP | Rodney decision; then RG-3 game job | decision + 1 game job |
| G-197 | 022 §11.2 row 5 | release re-draws an elder's death hour (EA cancel + daily re-arm): a household result differing from vanilla traveller | freeze | SHIP | decide acceptable vs keep the 4th alarm handle; static check of death-hour draw | 30 min + decision |
| G-198 | 022 §11.3 H2, §11.3 tail, [FZ] §11.4 gaps | deeper callees of the 170 H2 sites not followed (one level read) | freeze | SHIP | static: follow callees of the 82+24 skip sites | 1-2 h |
| G-199 | 022 §11.3 H2, [FZ] §11.4 table + gaps | 3 player-action description-list sites unnamed in §11.3; FZ-1 does not cover them | freeze | SHIP | static: name the 3 sites from the helper TSV; add P-d swaps | 30 min + build |
| G-200 | 022 §11.3 H3 "Not settled", [FZ] §11.4 gaps | persistence of 2 struct records (celebrity reaction record, punishment deviant-behaviour instance); FZ-1 does not write back structs inside dictionaries | freeze | SHIP | static: save code of both types | 30 min |
| G-201 | 022 §11.3 H3 | ~60 time fields in interactions/tones/situations out of scope on the assumption B's queue is empty after reset (V-631-8); [FZ] FZ-1 does not reset or park, queue still runs | freeze | SHIP | build the park/reset or read those 60 fields; FZ-2 check | 1-2 h static or park build |
| G-202 | 022 [FZ] §11.4 gaps, §6.3 step 4 | **built 2026-11-26 (docs/042), not run; queue `atlas-frozen-park-1126`.** Was: frozen park not built: held Sim object visible, autonomy search + interaction queue run, can be social target, player-selectable (test turns household autonomy off) | freeze | SHIP | build park (hide, stop tasks, block socials/select) per s3 docs/324 T3; FZ-2 job | 3-5 h + 1-2 game jobs |
| G-203 | 022 [FZ] §11.4 gaps, §6.4 | **built 2026-11-26 (docs/042 §5, `[Regions] Placement`), not run; reload job in `atlas-frozen-park-1126`.** Was: held-Sim re-apply after a cold load needs the placement file (RG-3); FZ-1 covers in-session reload only | freeze | SHIP | build placement file + cold-load re-apply; game job | 1-2 h + 1 game job |
| G-204 | 022 I-022-20, I-022-21 | release rule R gives vanilla traveller result; release-before-save / re-apply-after leaves no trace and needs no stored H | freeze | SHIP | FZ-2 jobs (save mid-hold, no-mod load, compare) | in FZ-2 |
| G-205 | 022 I-022-28, I-022-29, §11.3 H4 | `GetActorsOfType` guard + 21 P-d sites remove B from every walk; listener class list complete (`frozenListenerRan`) | freeze | SHIP | FZ-2 counters | in FZ-2 |
| G-206 | 022 I-022-31, §11.3 NRaas, [FZ] §11.4 | NRaas ErrorTrap load check, `RecoverMissingSims`, other StoryProgression managers not read; active-target scenarios may reach held B; FZ-1 refuses all holds when any `NRaasStoryProgression*` loads | freeze | SHIP | static read of NRaas clone (names/behaviour only); FZ-2 compat job | 1 h + 1 game job |
| G-207 | 022 §8.1, §6 | window/block mode: "household Sim outside the window is the left-behind Sim of §6, frozen with its region" but in one EA world there is no per-region `.nhd`; freeze method for block/window undefined | freeze, rings, rebase | SHIP | design pass (block-mode freeze = page-out of a household Sim?) | 1-2 h |
| G-208 | 022 §9 FZ-2, KC3 | FZ-2 (placement line, park, greyed member, fetch, return, no-mod load) not built; 4 game jobs not run | freeze | SHIP | build after RG-3 | 5-9 h + 4 game jobs |
| G-209 | s3 361 §6.1 P1-P5 | nothing built: `G` + golden vectors, looks pool bake/reader, shadow P3, save hub audit/refuse, placement file, split household **P2-P4 built offline (2026-11-27, docs/048, branch `feature/seed-sims-p2-p4-1127`); P5 (split household) not built; nothing run** | seedSims, freeze | SHIP | build | 29-47 h; 18-21 jobs |
| G-210 | s3 361 §6.3 kill 2, 6, 10 | matrix saves loaded without mod / with sidecar deleted; household-observable diff in promoted Sim; `seedRelStripped`, `saveSimOutsideWorld` counters **P4 save matrix rows written (docs/048 §4, queue `atlas-seed2-p3p4-1127`); `relStripped` and `saveOutside` counters built; not run** | seedSims, freeze | SHIP | P4 save matrix | 8-11 jobs |
| G-211 | s3 361 §6.5 item 3 | pregnant / sick parked home copy: Sim-object alarms run, EA has no stop; need own stop or refuse split | freeze | SHIP | design decision + static | 1 h |
| G-212 | s3 361 §6.5 item 3 | park state is saved state (motive freeze, autonomy counter, paid days off, aging flag): save hub must undo/redo (`seedParkInSave` = 0) | freeze | SHIP | build in save hub + matrix | in P5 |
| G-213 | s3 361 F0b "still unknown" | two struct records' persistence, ErrorTrap load check, other NRaas StoryProgression managers (V-631-17..21, I-631-26..29) | freeze | SHIP | static + NRaas source | 1-2 h |
| G-214 | s3 361 F0b holes | H4 key-0 listener dispatch guard (inferred), H5 one-shot hour-of-day rule (inferred), H2 per-site sort by helper agent; NRaas SP/Overwatch/`CleanupAging` behaviour from source (inferred) | freeze | SHIP | build + FZ-1/FZ-2 jobs, NRaas compat job | jobs per docs/022 §9-10 |
| G-215 | 022 §9 RB-2, KC10 | native permute+shift not built; scan to zero unexplained hits, east-then-west identity untested | rebase | SHIP | build + 3-4 game jobs | 6-10 h |
| G-216 | 022 §9 RB-3, I-022-15 | managed typed walk (10-40 ms) + stack veto not built | rebase, OOP | SHIP | build + 2-3 game jobs | 6-10 h |
| G-217 | 022 §9 RB-4, KC11, I-022-7 | all stall numbers inferred (0.05-0.24 s); p99 < 1 s, household counters, script errors in 60 s untested | rebase | SHIP | RB-4 timing | 10-20 h + 4-7 game jobs |
| G-218 | 022 §9 RB-M, KC12, §8.8 | slice mode not built: cursor passes, gate bit `0x8`, own event, group L, closing sweep, `[Rebase] SliceMs` | rebase | SHIP | build + 1-2 game jobs | 2-4 h |
| G-219 | 022 §8.8.2 deadlock, V-022-53 | calling threads of `0x84170F` / `0xC65AFE` not read; main-only render functions have no proven thread check | rebase | SHIP | static REA caller threads | 1 h |
| G-220 | 022 V-022-52 | other writers of `clock+0x40` not scanned (bit `0x8` free?) | rebase | SHIP | static scan of writes to `clock+0x40` | 30 min |
| G-221 | 022 I-022-33 | group L is the only cross-store main-thread compare between slices | rebase | SHIP | static: `WorldService_Update` readers | 1 h |
| G-222 | 022 I-022-34, §8.8.5 | main-thread readers of the height array / grids not enumerated (crash between slices) | rebase | SHIP | static: xrefs of `0xAA8640` 8 sites + sampler on main thread | 1 h |
| G-223 | 022 §8.2 routing graph, §8.7.7 item 2, §8.8.8 | record append + EA flood `0x66CE10` for new column [inferred], flood cost unmeasured; lot-edge map `W+0xA4` rebuild [inferred] | rebase | SHIP | RB-2 timing; static of flood | 1 h + in RB-2 |
| G-224 | 022 §8.7.7 item 3 | own s3 caches (height cache, lot-transform snapshot, routing snapshots) need a slide hook; list not made | rebase | SHIP | static grep of s3 native caches | 30 min |
| G-225 | 022 §8.2 render row, §8.8.5 | frame db interpolation cut, pending message drain [inferred]; Apex bridge history keyed on world position, camera cut needs Apex PR | rebase | SHIP | Apex proposal with proof; RB-4 job | 1-2 h + Apex |
| G-226 | 022 Q-C | window live view 768 m toward nearest edge acceptable? | rebase, rings | SHIP | Rodney with RB-2 pictures | decision |
| G-227 | 021 C-021-3, open 2 | Paged lot loses trees/large objects (`0xAB4C00`/`0xB088C0`); does imposter texture contain them | rings | SHIP | look job RG-F | 1 look job |
| G-228 | 021 C-021-5, open 4, IP-M | In-process bytes per imposter on Apex bridge (0.33-0.41 MB resource bytes, D3D managed copies) | rings, OOP | SHIP | IP-1 + IP-M job, 2 arms `[MemDiag]` | build 30-60 min + job |
| G-229 | 021 §10 IP-1; §0 | Imposter pager (veto at `0xAD9F80`, drop via `0xAD9C00`) not built; D0 = 0 MB only with it (EA holds 30.6-38.4 MB per town, 490-615 MB at 16 towns) | rings | SHIP | build `[Imposters] Pager=0` + live job | 30-60 min + job |
| G-230 | 021 open 5 | Do docs/011 §2 rows already contain imposter bytes (double count in budget)? | rings | SHIP | static compare docs/011 rows vs 021 §4 | 20-30 min |
| G-231 | 019 I-019-10; 021 C-021-9, §7; RG-F | Apex path-traced bridge honours EA fog (`FogParams` from `sky+0x840..+0x87C`) | rings | SHIP | RG-F build `[Fog] Start/End` + look job on Apex | 20-40 min + 1 look job |
| G-232 | 019 §8.10; 023 I-023-3, I-023-5 | Slicing inside one lot (own loop over `0x939B60`, chunked pages) consistent | rings | SHIP | probe after timers | 1-2 h + job |
| G-233 | 019 §8.8 | Edit Town / map view on non-resident lots: which Edit Town actions may wait for page-in | rings | SHIP | design + static read Edit Town entry points | 1-2 h |
| G-234 | 029 C-029-6 | Apex bridge draws EA's fog (`apex=present`) | rings | SHIP | screenshots + ask Apex | 1 job |
| G-235 | 025 K3 | Apex accepts PR #157/#158 (open) | OOP | SHIP | Apex review | external |
| G-236 | 025 K4 | plugin-caused host exit or latched stbl/resread in 10 h stress | OOP | SHIP | stress run | 10 h run |
| G-237 | 025 K5 | `hostLost` >1 per 20 h normal play | OOP | SHIP | soak 20 h | 20 h run |
| G-238 | 025 K6, §9.1 limit 5 | call wait p99 >5 ms under page-in burst with real handler, game alongside, cold buffers (A0 echo only) | OOP | SHIP | game job with `Oop=1`, page-in burst | 15 min + setup |
| G-239 | 025 K7 | `Verify` vs in-game read-back agreement on 1,000 pages | OOP | SHIP | game/CAW batch through probe | 1-2 h |
| G-240 | 025 §9.2 gap 4, A7, §6.2.3, §11.2, I-025-4 | refuse-save hook site not chosen; save-matrix rows not run | OOP | SHIP | static pick site (s3 docs/353 H2 / `0x742A50`) + 2-3 jobs | 1-2 h |
| G-241 | 025 §9.2 gap 4, §6.1 D5, §11.1 | D5 reads presence + `ts3native_caps`, no version range; ts3fixes version read (D6) not agreed with s3 | OOP | SHIP | decide with s3 | 30 min |
| G-242 | 025 §9.2 gap 5, §11.6 | install step (DLL next to `ts3wrap.exe`, `[oop] plugins`, `restart_host = true`) not written; may installer turn host on? (Rodney) | OOP | SHIP | Rodney decision + tool | 1 h |
| G-243 | 025 §8 | slow-plugin test case (blocking handler starves resread/stbl) not written | OOP | SHIP | unit test | 30 min |
| G-244 | 027 §1.2, §3, docs/025 PR-A/B | Apex PRs #157 (helper channel) and #158 (64-bit plugin host) still open upstream; Atlas host plugin and `[oop] plugins` key depend on #158 | OOP | SHIP | follow upstream review/merge | wait |
| G-245 | 029 §3, docs/025 A7 | region-store refuse-save hook must reuse `AtlasSaveBlock`, not a second hook on `0x742A50` | OOP | SHIP | update docs/025 A7 design | 15 min |
| G-246 | s3 362 §1.3 | merge handoff: `SimDescIndex.cs:112` `SdiSimThread` -> `OnSimThread()`; close docs/359 §8 item 7 and I-628-8; simdesc queues must pin asi >= simhc and require read-back line | seedSims | SHIP | ts3-merger at merge of both branches | 20 min |
| G-247 | s3 361 §6.2 S2 | not done: where EA story progression and NRaas StoryProgression pick empty lots for move-ins, what counts as population (kill 8, `seedLotTakenByEa`) | seedSims | SHIP | static decompile + NRaas source read | 1 h |
| G-248 | s3 361 §6.1 P0 D0, kill 3, §5.2 | managed bytes per live description unmeasured (7-37 KB assumed; 26-139 MB at 8192 m); load time share unmeasured; kill 3 (<50 MB and <5 s save) untested | seedSims | SHIP | D0 game job (Atlas docs/012) | 1 job + 1 h |
| G-249 | s3 361 kill 4, 7, C5, I-631-5 | promotions per sim week (<10% of passed-through town); create+evict 100 households returns managed bytes; weak-ref `seedEvictLeft`; 3,418 instance fields census not closable by hand **built (docs/048 §3): promote reasons per verdict, `SeedSims.Leak` weak-reference count `evictLeft`; not run** | seedSims | SHIP | P3 shadow jobs | 4 jobs |
| G-250 | s3 361 §6.5 item 5, C6 | evict must end >= 1 script tick before native save (`seedEvictPending`); dispose deferred to `ScriptHost_ScriptTick 0xD80BC0` **built (docs/048 §4): pending list drained from `Household.sHouseholdList`, gate order 40 refuses a normal save while one is pending; not run** | seedSims | SHIP | P4 build + job | in P4 |
| G-251 | s3 361 §7 Q2 | Rodney: are self-chosen `SimDescriptionId`s inside "EA-exact save" (taken as yes) | seedSims | SHIP | Rodney | min |
| G-252 | s3 361 §6.4 item 2, C4 | ids in shipped worlds and bin files have bit 0 clear (not checked); native consumers take id as key (inferred) | seedSims | SHIP | scan SimDescriptionIds in EA world/bin files | 30 min |
| G-253 | s3 361 §6.5 item 6, docs/359 | zero world queries per Sim needs `MakeUniqueId` detour of `feature/simdesc-index-1126` (not on master); urn guard reasoning inferred | seedSims | SHIP | merge docs/359 branch | merge 30 min |
| G-254 | 006 §5.8, 007 §14.7, 008 hdr, 010 §4 | EA 1.69: no address checked (bounds, physics, paint, routing R1-R7, script-state `0x94FF00` / `0xC70320` / `0x94EF80` / `0xC6F520`) | all | SHIP | signature scan on EA 1.69 copy per site | 1-2 h |
| G-255 | 006 §5.3, I-006-3, 008 §2.1 | what a dropped physics shape breaks (ray walk `0x68115A`, who adds shapes); 8 m leaves cost (B1) | P0, W8192 | NICE | static read of query side; game job click-pick past 4096 m | 30-60 min + 1 job |
| G-256 | 012 open 4 | P0 8192 world with full paint layers for a second floor measurement | P0, W8192 | NICE | generator v4 paint + 1 job | 30 min + 1 job |
| G-257 | 017 I-017-2 | Game accepts CAW's 0x06DC847E inst 1 payload and skips `0xC2C0D0` | P0, CAW | NICE | cawflat job load time | rides job |
| G-258 | 014 §4 I-008-1 | Physics tree built before any world is loaded (B1 write timing) | P0, W8192 | NICE | large-world job, physics reject counter | rides job |
| G-259 | 014 §3.1; 017 I-017-3, V-017-6 | Empty (lot-free) world stall cause: lot predicate `0x789370` polling (calls `0xD432E0`, `0xAB1860`), unserviced readiness list scene mgr `+0x4F8`, or first wait (frame evaluation, unread). Who services `+0x4F8` unread | P0 | NICE | static read ~1 h, or one hang capture at 120 s on loading screen | 1 h |
| G-260 | 014 §0 | Thin 2048 m load time = one sample (43 s) | P0, regions | NICE | repeat in any 2048 job | rides job |
| G-261 | 017 §2.4 | Load cost of `0xC2C0D0` pass when no id grid (16.8 M steps 4096 m, 67 M at 8192 m) unmeasured | P0, W8192 | NICE | load-step time in thin job without grid | rides job |
| G-262 | 015 I-015-2 | `TerrainData+0xA8` set in every world before live mode (no clear found outside terrain range) | P0, W8192 | NICE | image-wide scan for writes to `+0xA8`; live read-back | 30 min |
| G-263 | 018 I-018-3 | Per-lot 4-byte grids 0xB125533A / 0x05FF6BA4 are lot terrain heights | P0 | NICE | static read loader of 0xB125533A | 30 min |
| G-264 | 018 I-018-4 | Per-lot 0x06DC847E = lot paint; third layout (82-107 entries per file) undecoded | P0, CAW | NICE | file parse + loader near `0xAF0CB3` | 1 h |
| G-265 | 005 §8.3 | PNG loader `0x1025DDC0` internals; sea, road-network, weather init after terrain create in `InitFromImage 0x10240110` not read for size limits | CAW, W8192 | NICE | static, Sims3Common.dll | 30-60 min |
| G-266 | 006 §5.9, I-008-1, 014 | ~~physics tree built once at service start (slot 4 `0x687310`) before world load: still inferred~~ **closed static by 039 §1.1** (V-039-1: once per process, app init, service manager `0x59EDC0`); a game log line stays a cheap confirmation; matters for unbounded / world change | W8192, regions | NICE | - | - |
| G-267 | 006 §5.5, 008 §5 | routing quadtree node key width not found (leaf 0x20 bytes `0x667A3E`) | W8192 | NICE | static `0x6646F0` / `0x667A3E` | 30-60 min |
| G-268 | 006 §5.5, row 8 | lot hash grid cell size `WM+0x1D0` unread (key fails at >= 65,536 cells per side) | W8192, regions | NICE | static writer of `WM+0x1D0` or live read | 30 min |
| G-269 | 006 §5.6, §2, I-006-4 | 4096.0f sites `0x6EB7DA`, `0x8A4937`, `0x8A55CB`, `0xA5E156`, `0xA5F3B4`, `0xA7E634`, `0xA859BD` and 16 x 32767.0f sites classified by pattern only; int immediates 0x800 / 0x1000 never scanned | W8192 | NICE | static caller trace per site | 1 h |
| G-270 | 006 §5.7, row 6, 004 §3.7 | seventh u16 count loop of `0x9063660E` loader (`0xB81C8E`) not matched to a field (inferred road textures) | W8192, regions | NICE | static `0xB81C8E` | 15-30 min |
| G-271 | 006 row 11 | water grid G build ~2-3 s (4096) / ~10 s (8192), 1.05 M / 4.2 M cells: inferred | W8192 | NICE | timer in P0 job | same job |
| G-272 | 007 §5 | "unpack" (page all in, save) may not fit at 8192 m: inferred, no 8192 path (B5 dropped) | P1, W8192 | NICE | design after P6 numbers | - |
| G-273 | 008 B5, §2.1 | unbounded world: physics root rebuild on world change, scene box hook after `0xEC9D4E`: later package, undesigned | W8192, regions, rebase | NICE | design | 1 h |
| G-274 | 008 §0, 010 §2.2 | meaning of each 32.0f / 1/32 site unread; chunk math via shifts or int 32 not searched (count is lower bound) | W8192 | NICE | only needed if option (b) returns | - |
| G-275 | 010 I-010-3 | portal stream (reader `0x64F590` via `0x62C920`) lives in world file and saves: not traced | W8192, rebase | NICE | static caller chain of `0x62C920` | 30 min |
| G-276 | 010 §3 | stub runs under routing lock the game already holds: inferred | W8192 | NICE | static of planner lock around R1-R7 | 30 min |
| G-277 | 012 row 12 | 2,400 lot shells at 8192: +15-60 MB inferred | W8192 | NICE | P0 / F1 MemDiag | - |
| G-278 | 019 §2.3 | Render jitter at 8 km from origin (f32 view math) | W8192 | NICE | far-corner screenshot in 8192 load job | rides job |
| G-279 | 015 I-015-1 | No code outside paint class walks layer vectors (whole-image search not done) | W8192 | NICE | count hook on 9 functions vs read watch on one block table; or image-wide xref scan | 1 h |
| G-280 | 015 I-015-4 | Nothing writes world height samples in game | W8192 | NICE | static: watch writes via base ptr; height tiles only | 30-60 min |
| G-281 | 015 §7.3 | Resource 0x3D8632D0 stored compressed in world packages? (sidecar vs direct read for tile pager) | W8192 | NICE | read DBPF index compression flag in 3 worlds | 10 min |
| G-282 | 015 §7.4 | `0xC26440` (indirect P1 caller) and brush vector `+0x3C` users unread | W8192 | NICE | Ghidra xrefs/vtable scan | 30 min |
| G-283 | 015 §7.5, §2.4 | S3SS / S3PP hooks on tile-pager sites (§1.4) and height-tile sites (§2.4) not checked; s3 `[HeightCache]`/`[TerrainGrave]` already on `0xC2A570`/`0xC2A840` | W8192 | NICE | `tools/hook-sites.ts` + s3 docs/68 grep | 20 min |
| G-284 | 015 §5.2 | Paint-pager kill criteria untested: tile-fault wait > 2 ms per chunk build; save P2/P3 touches most tiles | W8192 | NICE | pager build + live job (8192 only) | build h + job |
| G-285 | 015 §2.2 | Height-field share of terrain rays (H1) unmeasured; 30-odd getter `0xF1D820` sites in render classes not read one by one | W8192 | NICE | profiler sample; static list | 30 min |
| G-286 | 019 I-019-2, §2.1 | One EA world cannot route past 8192 m without second planner (verified parts, inferred whole); 022 §8 window is the alternative | W8192, rebase | NICE | static count of 16-bit chunk forms | 1 h |
| G-287 | 019 §1.1 | Positions f32 "everywhere" (no fixed-point world coordinate) [inferred from 006 grep] | rebase, W8192 | NICE | constant/field scan | 1 h |
| G-288 | 018 I-018-2 | Script stream grows linearly with resident content (>100 MB contiguous at 16 towns resident) | P1, W8192 | NICE | offline: 013 census vs stream size | 20 min |
| G-289 | 018 §7 open | Riverview layer count (claim 21) not checked (no copy) | W8192 | NICE | parse Riverview world if obtained | 10 min |
| G-290 | 018 §3 | Road records ~5,500 at 8192 m, filled 16-32 km exceeds 65,535 [inferred x4] | W8192, regions | NICE | stitcher count on 8192 build | 10 min |
| G-291 | 022 §8.1 | footprint grid 67 MB vs 17 MB for window [inferred 006] | rebase, W8192 | NICE | measure on 8192 world load | in RB-2 |
| G-292 | 023 §5 | walk 2 m/s, built-up 18 / centre 30 lots per 512 m square [inferred]; tile sizes vs 128 m alignment not re-read | regions, W8192 | NICE | static tile-size read; CAW census | 30 min |
| G-293 | 026 §2.1, V-026-11 | graph height at `+4` (routing world `+0x58`) inferred | W8192 | NICE | static read of a height consumer next to `0x654B0E` | 15-30 min |
| G-294 | 026 §3.3 | WM `+0xF0` in normal play not read: a script mod calling `LoadSaveManager.SaveWorld` in normal play would write the start world file (inferred) | W8192 | NICE | static read of `+0xF0` writers / getter `0xC60CB0` callers | 30 min |
| G-295 | 026 §7#7, §3.2 | resource read by 2nd paint reader `0xC23CB0` (caller `0xC29D86`, other type id) not identified (inferred per-save/per-lot paint map) | W8192 | NICE | static: type id at the `0xC29D86` lookup | 30 min |
| G-296 | 005 §2, §8.2, I-005-1, 009 §8.6 | which handle holds old `.layer` when swap `0x105BDC50` fails; step-5 write failures (`0x1006CEF0`) silent, reported nowhere? | CAW | NICE | CAW job: runner holds `.layer` open during `save`, KNOWN_DIALOGS row must fire; static read of step-5 return path | 30 min + 1 CAW job |
| G-297 | 005 §8.5, §5, I-005-2 | where CAW sets scene culling bounds; "no fixed box" inferred (construction site not found) | CAW | NICE | static, Sims3Common.dll scene/camera code | 30-60 min |
| G-298 | 005 §8.7, §1 mem table | chunk mesh residency in editor (all 256 chunks x 0.53 MB = 135 MB at once?) | CAW | NICE | CAW job memory sample while camera sweeps; or static of `0x10254D10` family | 30 min + 1 CAW job |
| G-299 | 005 §1 sweep caveat | limit written other than 16-bit cast / 0xFFFF / 2048-4096-65536 const could be missed in 455-function text sweep | CAW | NICE | covered by CAW jobs at 4096 (lots, routing, paint) | - |
| G-300 | 005 §1 mem table | source image (33.5 MB) freed after import: lifetime inferred | CAW | NICE | CAW job memory sample around `new` | 15 min (same job) |
| G-301 | 005 §4 | `MaxActiveLots` / `PlatformMaxActiveLots` (`0x102338F0`, `0x1023A440`) values and use unread (detail-lot count; game side unchecked too) | CAW, rings | NICE | static CAW + grep TS3W.exe strings | 30 min |
| G-302 | 009 §8.4 | export step (install-form `.world`, Sims3Pack) not built (017 `world-pack.ts` bypasses it) | CAW, regions | NICE | CAW job repeating export handler | 1-2 h + 1 CAW job |
| G-303 | 009 §5, §10.4 | Setra quadrant channel net (15.9% under water at sea 29): real riverbeds or sea estimate / lift +19.5 m wrong | CAW, regions | NICE | CAW job sampling Setra source heights vs stitched | 30 min + 1 CAW job |
| G-304 | 009 §5, §10.4 | hill seams too steep for roads/lots: 24.5 m at x 1404, 28.0 m at x 3868 per 32 m | CAW, regions | NICE | stitcher `--smooth` / wider `--seam`, rerun `stitched-4096` | 30 min + 1 CAW job |
| G-305 | 009 §1 | which lookups the copied CAW still reads from install-folder registry | CAW | NICE | Procmon-style registry log in host | 30 min |
| G-306 | 009 I-009-3, I-009-4 | hand CAW beside game hangs on exit; CAW stray wake-up connect harmless to game: inferred | CAW | NICE | job with `--beside-game` + game log check | 1 job |
| G-307 | 009 §8.7, §8.8 | start-up hang capture before main window; multi-job queue | CAW | NICE | harness work | 1 h |
| G-308 | 028b7 I-028-2 | CAW saver map (`[owner+0xC]`) is the reader's class, tile count at `+0x18` | CAW | NICE | static | 20 min |
| G-309 | 007 §14.10 | export bundle container: plain folder vs zip without deps | P1 | NICE | decision | 15 min |
| G-310 | 007 §1 finding 2 | byte `0x11E90F4` (setter `0x94EE70` from `0xEC9A40`) = start-up / dev switch: inferred | P1 | NICE | static `0xEC9A40` | 15-30 min |
| G-311 | 007 §1 finding 9 | `0xAB5FC0` caller of id-vector import `0x93A610` not read | P1 | NICE | static | 15 min |
| G-312 | 011 C-011-4, M3 | object byte split 45/40/9/6% by family unmeasured (013 counts, not bytes by family) | P1 | NICE | extend lot-census.ts bytes by family | 30-60 min |
| G-313 | 012 open 3 | does world load drain lot messages between lots (staged load lowers row 1 at K = 1; s3 docs/344 §9.6 item 1) | P1, LoaderA | NICE | static of lot load loop + pool `0x11EB590` | 30-60 min |
| G-314 | 013 I-013-2 | Fresh saves model far lots of a large world ("far" not testable offline) | P1, rings | NICE | census on stitched 4096 save (013 open 4) | 1 h + game job for save |
| G-315 | 013 open 4 | Census not run on stitched 4096 m world (no save yet) | P1 | NICE | game job to make save, then `lot-census.ts` | job + 30 min |
| G-316 | 013 §8 | One SV object list has 9 more heads than stored count (pattern matches inside a record); pinned threshold 25 refs is a choice | P1 | NICE | parse by stored count; tune threshold on data | 30 min |
| G-317 | 016 V-016-9 | `FishingSpotData` collections read-only after ctor (copy-safe) | P1 | NICE | grep writers in decompile | 20 min |
| G-318 | 016 I-016-2; §4 | `0xC6E060` (EA whole-lot reload) caller unknown, reachable in live game? | P1 | NICE | Ghidra xrefs to lot vtable `+0x20` | 20 min |
| G-319 | 016 I-016-5 | World-level mode at load set via slot `+4` with a stream (caller not traced) | P1 | NICE | xrefs of `0x9501F0` | 20 min |
| G-320 | 016 §4 | Group formatter second-run effect on live objects (re-register all) unread; moot while page has no group record | P1 | NICE | decompile Gameflow.cs:203-228 path | 20 min |
| G-321 | 016 §7; 020 §2.6, §9 | Id generator `0x7CFC00` units inferred; paged-out id may be handed out again (retry only vs live). Guard: lookup before page-in, pin on hit | P1 | NICE | static read draw; guard in P2 | 30 min |
| G-322 | 020 gap 6 | Scene add `0xAC1130` on a lot that still has objects may add residents twice | P1 | NICE | static read `0xAC1130` | 20 min |
| G-323 | 020 §9 | Which of `longjmp`/`_setjmp3`/`RaiseException` carries managed exceptions through native frames | P1 | NICE | static read interpreter throw path | 30 min |
| G-324 | 020 §2.3 | EA lookup of script context needs script component type id (not read; probe walks set by vtable) | P1 | NICE | static read `0x938B10` | 20 min |
| G-325 | 020 gap 10 | Save `AtlasP1-SV` and page folder left behind (harness has no delete-save) | P1 | NICE | harness cleanup step | 20 min |
| G-326 | 023 §2.1, §8.4, 025 §2 | record compression in EA-written pages unknown (RefPack decoder built on oop branch anyway) | P1, OOP | NICE | read record flags of one real probe page | 10-20 min |
| G-327 | 023 V-023-5 | `0x94FF00` begin stopwatch `this` not read | P1 | NICE | static | 10 min |
| G-328 | 023 I-023-5 | L2 chunked pages can carry cross-chunk references | P1 | NICE | P2 format work | hours |
| G-329 | 027 §4 Q3 | retention fixed at 5 manifests; player `Keep` > 5 not followed | P1 | NICE | read Apex `Keep` setting at save time, or PR-S1 | 30 min |
| G-330 | 027 I-027-1 | Apex "Clean a save" keeps the docs/007 stamp (ticks, Sim count, guid) | P1 | NICE | read `Core/SaveClean.cs` against stamp fields | 20 min |
| G-331 | s3 362 §2.5 | Atlas P1 probe "p1 mem" lines do not call `ts3native_mainheap` yet | P1 | NICE | Atlas `pagedlots.cpp` change, print `-` on NULL | 30 min |
| G-332 | s3 362 §5.4 | `freeKB` under-reads: Apex FastMemory / `[Alloc]` caches hold freed chunks outside heap lists; direct blocks >= 128 KB not counted (I-629-6 inferred) | P1 | NICE | doc caveat in P1 reading | - |
| G-333 | 023 I-023-2, §2.1 | off-thread share 5-15% of a lot | LoaderA, OOP | NICE | same timer job: `file` vs sum | rides on timer job |
| G-334 | 023 §9.10 gap 3 | W1 buffer not fed to the call; EA re-reads the file on sim thread | LoaderA, OOP | NICE | build memory-stream feed (`0x4DF120`) | 1-2 h |
| G-335 | 023 §9.10.1 step 4 | save listeners (slot `+0xC` of list `this+0x20`, `0xAABB80`) not read | LoaderA | NICE | static read `0xAABB80` list members | 30 min |
| G-336 | 023 §9.10.1 | synchronous forced pass: arg of `0xD80BC0` and job of `0xD80620` not read | LoaderA | NICE | static | 30 min |
| G-337 | 023 §9.10.1 | "save never reads pending list" verified for save wrappers only, not whole-program | LoaderA | NICE | static xref of `H+0xBD8/+0xBDC/+0xBE4` readers | 30-60 min |
| G-338 | 023 §9.10 gap 6, §9.4 | no guard detour on `0xC70320`; a mod/EA call for an in-flight lot unguarded (build A claims none needed) | LoaderA | NICE | static: confirm no EA caller hits region lot mid-release | 30 min |
| G-339 | 023 §9.10 gap 7, 8 | `BudgetMs` covers release only, not the call; batch time includes other tick work | LoaderA | NICE | timer job data | in jobs |
| G-340 | 023 §9.10 dispatch | foreign nodes from 2nd append path `0xD7F82C` (`0xD80B80`/`0xD80BA0`) left to EA: how often during a page-in | LoaderA | NICE | first job `foreign` counter | in jobs |
| G-341 | 023 §9.8.1 | managed `ChangeType` body and `get_parameter_info 0xE7B040` not followed | LoaderA | NICE | static read | 30 min |
| G-342 | 023 §9.8.1 | `mono_class_init 0xE6EE20` early return on initialised class not read; "every `CreateInstanceImpl` call takes loader lock" not read | LoaderA | NICE | static read | 30 min |
| G-343 | 023 §9.9 | S0 cold class table cost not measured | LoaderA | NICE | timer job on cold first page | in jobs |
| G-344 | 023 §9.9 | cold object definition retry (cache test before `0x939B60`) [inferred] | LoaderA | NICE | build + job | 1 h |
| G-345 | 023 §2.1 | `AsyncLoader` request (`0x729E10`/`0x729CD0`) from our own worker not shown safe | LoaderA, OOP | NICE | static: lock in request path | 30-60 min |
| G-346 | 023 §1 step 7, §8.3 | what lot flags `+0x425`, `+0x334` start and what `0xC89730` marks | LoaderA | NICE | static | 30-60 min |
| G-347 | 023 §8.5 | which `0xD7FE80` call site (`0xD81D14`, `0xD81EFD`) runs after the probe task in same pass; branch shows `0xD81CF5`->`0xD81D14` same pass but conditional `0xD81CFA..0xD81D0D` when `[esi+0xA2C]<=0` | LoaderA | NICE | timer job `tickInit` + static | 30 min |
| G-348 | 023 §9.8.3 | 14 other component classes' slots `+8`/`+0x18` not audited; indirect calls in Footprint slots not followed | LoaderA | NICE | static | 1-2 h |
| G-349 | 023 §9.8.3 | wall doors/lot footprints via `0x835110` cited from s3 docs/60, not re-read | LoaderA | NICE | static | 20 min |
| G-350 | 023 §9.8.4 | 12 other `+0xD0` lock hits taken as other classes [inferred]; register-loaded locks >24 bytes back missed | LoaderA | NICE | static decompile of the hits | 30-60 min |
| G-351 | 023 §2 step 8 | routing lock `+0x918` waits during init [inferred] | LoaderA | NICE | timer job | in jobs |
| G-352 | 025 §11.4 | `Prepare` also lists resource keys for `AsyncLoader` | OOP, LoaderA | NICE | design call | 15 min |
| G-353 | 019 I-019-5, §8.6, RG-4 | Proxy region 2-6 MB; EA imposter model format (for proxy reuse) unread | regions | NICE | RG-4 after RG-3; static format read | 6-10 h |
| G-354 | 019 §1.2 | Proxies outside scene-quadtree box pile into edge nodes [inferred from 006 row 4] | regions | NICE | static read quadtree insert | 30 min |
| G-355 | 019 §4.3 | Each world keeps own clock in EA travel [community] | freeze, regions | NICE | RG-3 | rides RG-3 |
| G-356 | 022 I-022-4, §4.1 | lot edge follows world terrain [community] so an in-game lot at a seam cannot lift the seam row | regions | NICE | game job: terraform lot at seam, read heights | 1 game job |
| G-357 | 022 §4.1 | neighbour baked proxy shows file state, not the save's Edit Town state [inferred] | regions | NICE | proxy bake build then game check | with proxy bake |
| G-358 | 022 [RF] §5.3 gaps | `0x00B2D882` and other undecoded resources copied whole into every region; block form of `0x06DC847E` refused | regions | NICE | static decode | 1 h |
| G-359 | 022 [RF] §5.3 gaps, §3.3 roads | road width not decoded: gate pairs on offset + road type only | regions | NICE | static decode of `0x9063660E` width | 30 min |
| G-360 | 022 [RF] §5.3 repair | object id clash cannot be re-keyed (object data undecoded): refuse only | regions | NICE | static decode of object data | 1 h |
| G-361 | 022 §7.1, I-022-5 | native teardown and world load not traced by thread; off-thread decode needs a loader hook taking ready buffers [inferred] | regions | NICE | static thread map of world teardown/load | 1-2 h |
| G-362 | 023 §9.9 | routing colour flood `0x66CE10` on appended chunks not measured | rebase, regions | NICE | game job timer (docs/022 §8.8.8) | 15 min + build |
| G-363 | 023 I-023-7, §5 | 128 m cells cut viewer content to 137-308 MB (from docs/019 rates) | regions | NICE | memory job on built world | CAW job + game job |
| G-364 | 025 I-025-3, §1 | imposter resource bytes in game unmeasured (docs/021 IP-M) | OOP, regions | NICE | game memory job | 15 min + setup |
| G-365 | 025 §1 | page index 0.5-2 KB per lot assumed; no in-memory format | OOP, regions | NICE | design index | 30 min |
| G-366 | 022 §11 F0 item 5, §1 fact 7 | other instantiate paths for members without a Sim object at a plain save load (only `PrepareToBecomeActiveHousehold` known); not needed for the home copy (§11.1 row 3) | freeze | NICE | static: grep callers of the instantiate calls in the decompile | 30 min |
| G-367 | 022 I-022-1, §11.1 rows 3, 6, §11.1 row 10 | native side of the travel save not read: home `.nhd` holds the Sim object (script order only); native store behind `HouseholdContents`; script cannot write another world's `.nhd` [inferred] | freeze | NICE | static: native save `0xAB1030` -> `0x742A95` path for the travel bin | 1 h |
| G-368 | 022 §11.1 row 7 | daily aging pass re-arms the same three transition alarms (`AgingManager.cs` 1722-1740 read in part) | freeze | NICE | static read of 1716-1756 in full | 15 min |
| G-369 | 022 §11.2 row 1, M6 | pump stamp exact only to EA's float resolution; [FZ] offline check models float rounding | freeze | NICE | FZ-2 game check `atlas:freeze check` | in FZ-2 |
| G-370 | 022 §11.2 row 9, §11.3 H2 | 7 clock-driven sites pick a member at random/first: a held B changes the draw | freeze | NICE | accept (vanilla home world would not run) or note; no job | 10 min |
| G-371 | 022 [FZ] I-022-36 | only the update task writes listed stamps while held (others would be moved wrongly or kept) | freeze | NICE | FZ-1 game check "written while held" count | in FZ-1 job |
| G-372 | 022 I-022-30, §11.3 H5 | closed list of 13 hour-of-day callbacks; a later patch's new site falls to R2 (counted `one-shot R2`) | freeze | NICE | FZ-2 counter | in FZ-2 |
| G-373 | 022 §6.2 | Free Vacation descriptions keep aging [inferred from fact 8] | freeze | NICE | static `AgingManager` daily pass over members without Sim | 15 min |
| G-374 | s3 361 §6.5 items 1, 3 | `PostTravelingFixUp` condition around loop not read; career skipped-day effect, age-up/elder-death callback, celebrity decay, midlife, occult timers not read; motives persistable (inferred) | freeze | NICE | static | 1 h |
| G-375 | 019 §2.3 | Physics leaves 4x size at 16 km (cost question) | rebase | NICE | s3 profiling | - |
| G-376 | 018 I-018-6 | 16.16 fixed-point paint math holds to 32 km | rebase | NICE | read past constants | 30 min |
| G-377 | 022 §8.5, KC9 | lag shim cost unknown (park line 15 h) | rebase | NICE | estimate after RB-1 | 30 min |
| G-378 | 022 §8.7.8 open #1, §8.8.8 | road spline, intersection, bridge slots and partition key not read; road chunk dirty path `0xB890C0` [inferred] | rebase | NICE | static REA (fallback EA reload) | 1 h |
| G-379 | 022 §8.7.8 open #2, I-022-26 | Swarm particle layout (`0x720620`) not read; parented effects follow [inferred] | rebase | NICE | static REA (fallback restart) | 45 min |
| G-380 | 022 §8.7.8 open #3 | which motion-object rows (`0x160`, `+0xD0..+0x11F`) are positions; rail track table writer not found, world space [inferred] | rebase | NICE | static REA | 45 min |
| G-381 | 022 §8.7.8 open #4, §8.8.3 | scene tree root sizing at load (`0x6E4770`): rebuild needed or 0 ms; root sized by ini line | rebase | NICE | static REA | 30 min |
| G-382 | 022 §8.7.8 open #5, I-022-16 | world lot routing tree spans window (footprint rect `+0x174 / +0x178` not read) | rebase | NICE | static REA | 30 min |
| G-383 | 022 §8.7.8 open #6, §8.5 | runtime-method local offsets (mint arg/local arrays) not read: task locals untyped, look-alikes delay | rebase | NICE | static on Mono runtime build | 1 h |
| G-384 | 022 I-022-27 | sync wait `0x7D98C0` runs lot adds mid-slide (s3 I-61-3/4 inferred) | rebase | NICE | design already avoids; static confirm | 30 min |
| G-385 | 022 I-022-32 | vacated-half test makes O, P, V idempotent once dropped column unloaded | rebase | NICE | RB-M memory compare (KC12) | in RB-M |
| G-386 | 022 I-022-24, I-022-25 | one-thread slide (superseded by async post); only root objects need render update | rebase | NICE | RB-2 game job | in RB-2 |
| G-387 | 022 §8.2 rig row, V-022-15 | offsets inside the rig pose block [inferred] | rebase | NICE | static REA `0x940430` | 30 min |
| G-388 | 022 §8.7.1 | native out-of-world marker value not read (skipped by range test [inferred]) | rebase | NICE | static | 15 min |
| G-389 | 022 §8.2 water/terrain rows | water+footprint grid P, terrain cell P + re-key, type map P [inferred]; terrain cell vertex frame [inferred]; lot water layout (`Lot/LotTerrain`) not read | rebase | NICE | static REA; RB-2 scan | 1 h |
| G-390 | 022 §8.7.8 item 4 | footprints with lot count > 1 take re-make `0x8334A0` (few) [inferred] | rebase | NICE | RB-2 count | in RB-2 |
| G-391 | 022 §8.7.3 | footprint component lock [inferred, s3 45] | rebase | NICE | static | 20 min |
| G-392 | 022 §8.2 lot detail row, V-022-29 | wall/roof models under the three builders; imposter set = the three models [inferred] | rebase | NICE | RB-2 scan | in RB-2 |
| G-393 | 022 §8.8.2 fade | EA has no screen fade; modal black UI window swallowing input + UI handlers wait [inferred]; fallback quad in ts3native | rebase | NICE | RB-M game job | in RB-M |
| G-394 | 022 §8.8.5 | camera streaming posts queued during slices: churn of one decision [inferred]; physics main ray reader [inferred] | rebase | NICE | RB-M job | in RB-M |
| G-395 | 022 Q-D | confirm no inexact [0, 8192) window | rebase | NICE | Rodney | decision |
| G-396 | 022 §8.8.7 | per-object epoch (no fade): reader census not done (2-4 h), hooks 40-80 h; only if RB-4 shows dip rejected | rebase | NICE | after RB-4 | - |
| G-397 | 025 §1, §5 | 35-75 MB transient if our loader decodes region terrain [inferred] | rebase, OOP | NICE | docs/022 RB-0 design | - |
| G-398 | 025 §11.5 | paint tiles / window-slide resources via store | OOP, rebase | NICE | after docs/015 pager, docs/022 RB-0 | - |
| G-399 | 006 row 16 | LOD / clip distances not world-size derived: inferred | rings | NICE | static of lodDistances reader `0xC66065..0xC660E2` consumers | 30 min |
| G-400 | 006 row 12, 008 §5 | minimap: "no world map texture" inferred (021 map view = 350 m zoom stop) | rings | NICE | static of map-tag manager `0x779C31` / `0x7EA865` | 30 min |
| G-401 | 011 row 20 | resource caches bound by camera and active lots (360-500 MB) inferred | rings, OOP | NICE | MemDiag on 4096 load | in M2 |
| G-402 | 021 C-021-12, §7 | `cam+0x6D4`/`+0x6D8` = zoom-close / reciprocal span [inferred] | rings | NICE | RG-F read-back | rides job |
| G-403 | 021 open 1 | `LotRenderer+0x0C` (update gate) and `lot+0x298` (build gate) meaning | rings | NICE | Ghidra | 30 min |
| G-404 | 021 open 3, §8 | `ClipPlaneMapViewDistances` use; map-view pitch source `cam+0x7D0`; far-clip 4-number mapping inferred | rings | NICE | Ghidra | 30 min |
| G-405 | 021 open 6 | Detail mask bit 4 `0xAE6110` (caller `0xD59C10`) and message `0x519BAB5` | rings | NICE | Ghidra | 30 min |
| G-406 | 021 §1, §5 | Lot at `WM+0x170` assumed household's; `AllowImpostorUnload` true lets model leave when unseen [inferred] | rings | NICE | static read writers | 20 min |
| G-407 | 019 §T.2 | TTV start values 60/30/10 s and dwell inferred | rings | NICE | calibrate from RG-2 data | 30 min |
| G-408 | 019 §3 | Bake of docs/012 §4 also produces imposters [inferred] | rings | NICE | bake job | rides BK jobs |
| G-409 | 028 §5 Q2, C-028-4 | camera response in `0x976FC0` after the uncharted hit at `0x978B0D` (push, clamp, block) | rings | NICE | static read, or probe: radius on far lot, fly camera | 30-60 min |
| G-410 | 028 §5 Q3 | `+0x4B8` write in `0xAC19F0` (lot init/load) not read | rings | NICE | static | 15 min |
| G-411 | 028 C-028-1, C-028-3 | in-game checks: island imposter visible with effect off; `LotSetVisibility` off on inactive lot leaves imposter | rings | NICE | game job (debug lot-visibility pie) | 1 job |
| G-412 | 028 C-028-5, §2 | absence of EA region/terrain fog verified in script + IC tables only; EP worlds' own data not read | rings | NICE | scan EP world packages for hide flags | 1 h |
| G-413 | 028 §1.2 | `lot+0x4B8` written on sim thread, read on main thread as plain float: benign inferred | rings | NICE | only if SetUnchartedLot is used (029 does not) | - |
| G-414 | 012 O1c, O1d | rig pose pool idle cores (13.05 MiB each); smaller heap cores 16 -> 4 MB effect | OOP | NICE | M2a read | in M2a |
| G-415 | 012 O3 | bridge growth rescan owed (cold share of resource cache) | OOP | NICE | s3 rescan job | 1 job |
| G-416 | 020 §2.1 | No memory-backed EA package without more reading | OOP | NICE | static read package ctor variants | 30 min |
| G-417 | 018 I-018-1 | 86.8 MB save view (s3 docs/215 row 9) owned by a module outside the image | OOP | NICE | section owner in capture at travel save | 1 game job |
| G-418 | 018 §1 | Thread stack size at `0xF6F969` (register) not traced | OOP | NICE | Ghidra | 15 min |
| G-419 | 025 §9.2 gap 2 | object list record layout not mapped; plugin cannot read page ids; `pagedlots.cpp` sends none | OOP | NICE | static map of `0x4D1A5589` record | 30-60 min |
| G-420 | 025 §9.2 gap 4 | D7 failure and 256 MB LRU eviction not forced by any test | OOP | NICE | unit test cases | 30 min |
| G-421 | 025 §3.2, I-025-5 | plugin host ~120 lines (PR #158 size unchecked vs estimate) | OOP | NICE | read PR #158 diff | 10 min |
| G-422 | 025 I-025-1, §5 | store removes 1-30 MB (up to ~55 dense) | OOP | NICE | probe memory lines with/without queue (A6) | 1 job |
| G-423 | 025 I-025-2 | real-service cost per page (handler: read, decode, check) | OOP | NICE | A4 game job | in K6 job |
| G-424 | 025 §11.3 | host restart in session after loss (Apex latch drop) | OOP | NICE | ask Apex after PR #158 | external |
| G-425 | 025 §9.1 limits 2 | parallel slots not measured | OOP | NICE | bench extend | 20 min |
| G-426 | s3 362 §5.2, §1.1 | `IsSimThread` worker side (0 on AutShadow worker) host-selftest only; both slot writers `0x76B479`/`0x76B728` run on sim thread (inferred) | seedSims | NICE | simdesc-index queue (first in-game user) | 1 job |
| G-427 | s3 361 §6.5 item 5 | helpers `0xD74A10`, `0xD73640`, `0xD72680`, map erase routines, Dispose exception path `0xD74100` not read; `Household` has no world object (inferred) | seedSims | NICE | static | 30-60 min |
| G-428 | s3 361 §7 Q3-Q5 | cross-household life (new `pg`), demotion of untouched promoted households, far-region role Sims | seedSims | NICE | after P3 / P4 | - |
| G-429 | s3 361 §6.4 open | callees >1 level under `TraitManager.AddElement` and skill add (draws); career event timer draws on path (inferred); L3 native outfit cache, L4 stale id lists harmless (inferred); `Dispose` wish events (3971, 4040) handlers not read | seedSims | NICE | static | 1 h |
| G-430 | s3 361 §5.1, §3.1 | description/Sim-object split by class name, not reference walk; looks pool ~10 MB (inferred) | seedSims | NICE | reference walk in save-sources; P2 bake size | 30 min |
| G-440 | 039 §1.2, V-039-3/4 | **Fixed in code 0.3.9 (docs/031 §11.2): D8 = first world load start of the process, routing world and world manager only logged; T1 open.** Gate D8 tests routing world `[0x011D9128]`, set at app init by the routing service Start `0x836210`: every `Oop=1` run stands down at D8. Not unknown, a bug; what to test instead is open | OOP | GAME | change D8 to a per-world signal; T1 job shows `armed` | 15-30 min + 1 job |
| G-441 | 039 §1.2 | world manager `[0x011ECBC4]` set time: `0xC671E0` via `0xEC7140` from `0xEC73C0` (slot 6 of table `0x10F4738`) at app start or per world? | OOP | GAME | static pass up from `0xEC73C0` or a log line at `DllMain` and at D6 | 15 min |
| G-442 | 039 §1.3, §8 | physics root with `Oop=1`: tree built before the gate, `PhysicsRoot` SKIPs, shapes past 4096 m dropped. Static closed (§8): rebuild at the gate is feasible (truncate levels, `0x681A70`, re-insert the realm vector with `0x6818F0`); option A is the fallback | OOP, W8192 | SHIP | **Built 0.3.9 (docs/031 §11.3): `[WorldSize] PhysicsRebuild=1`, fake-memory self-check 14 PASS; game open.** T4 (s3 queue `atlas-oop-1126`) | 1-2 h + 2 jobs |
| G-443 | 039 §2.2, I-039-2 | address-space floor of a filled 8192 m world never measured (+233-607 MB inferred); high end leaves under one town | W8192, regions | SHIP | T5: thin 8192 m load to live mode with the memory line, after the `0xC2C1B5` fix | 1 job |
| G-444 | 039 §2.3 | largest-free-block loss per world switch over many legs (one round trip measured: 0 MB) | regions | NICE | T6: s3 `travel-3x-session`, five legs | 1 job |
| G-445 | 039 §3.2, I-039-3 | native limit on world entries per save; away-to-away travel leg (region A to B, neither home); Traveler's handling of it not read | regions | SHIP | read Traveler's departure flow (cite only); T7 trip to three installed worlds + reload | 30 min static + 1-2 jobs |
| G-446 | 039 §3.2 item 3 | compat with NRaas Traveler when both replace the departure flow | regions, compat | SHIP | stand-down rule per s3 compat track | design 30 min |
| G-447 | 039 §8.6, I-039-5 | main-thread picking or the route worker reading the tree while the gate rebuilds it (unlocked readers) | OOP, W8192 | GAME | **Guard built (docs/031 §11.3): body runs as a main-thread remote call while the sim thread waits; route and Mono workers must be idle. The main-frozen fallback onto the sim thread is inferred.** T4 with a reader-entry counter on `0x681820` / `0x681E00` during the rebuild | in T4 |
| G-448 | 039 §8.6 | EA 1.69 addresses of `0x681A70` / `0x6818F0` (+0x1450 inferred) not byte-checked | OOP, W8192 | NICE | byte check on the 1.69 copy | 10 min |
| G-493 | 046 §1, I-046-1 | band width of the closest-waypoint gather `0x654790` per try (how far outside the window a goal still snaps to an edge waypoint) | longRoute | SHIP | LR-0 static read of the widening (`+0x18`, `+0x14` per try) | 30-60 min |
| G-494 | 046 §1, I-046-2 | a goal inside that band gets a straight goal leg into unloaded land | longRoute | SHIP | T-L1 (one job) after LR-5's guard is in | 1 job |
| G-495 | 046 §4.3 H-1, §4.6 item 1, I-046-3 | contract **read (LR-1, V-046-6)**: `0x6735C0(ecx = W+0x18; R, G)` frees and re-sizes table and bitset from the live R; left: the measured cost and the canary proof that a larger count overflows without it | longRoute, rebase | RUN | T-L2 canary job | 1 job |
| G-496 | 046 §4.3, §4.6 item 2, I-046-4 | clear **read (LR-1, V-046-7)**: swap `W+0xC0` with the empty array, free the old copy through `0x657650`; left: that stale rings change answers in a reused slot | longRoute, rebase | SHIP | T-L3 | 1 job |
| G-497 | 046 §4.2, I-046-5 | s3 `[RouteSnap]` clone / replay and `routehost` do not see Atlas R writes; need a DISCARD / SYNC on re-key | longRoute, compat | SHIP | LR-3: call the s3 discard export; selftest on replay-fake | 1-2 h |
| G-498 | 046 §4.2, §4.6 item 3 | **closed (LR-1):** the world-lot tree stores no coordinate or chunk id; tile enter / leave go through EA's footprint insert and remove; only a window slide moves it (docs/022 §8.7.8 item 1) | longRoute, rebase | closed | - | - |
| G-499 | 046 §3.4 H-2 | how often a household Sim's cross-window route pins the window (selected Sim then meets the edge and switch mode) | longRoute | NICE | measurement only, not a blocker (H-2 accepted by Rodney 2026-11-26): gameplay census on an Atlas test world (household trips per Sim-day by distance) | 1 job |
| G-500 | 046 §2.3 item 3, §3.3 | hand-off of non-household NPCs with a far destination at EA's off-screen exits (`GoToVirtualHome`, `DriveAwayInNpcCar`, carpool and service timers) into the far-sim machine: which exits cover which callers (~141 `MakeSimGoHome` sites) | longRoute, farSim | SHIP | static caller sweep in LR-7 | 2-3 h |
| G-501 | 046 §2.3 item 4, §4.6 item 4 | walk / car **read (LR-1, V-046-8)**: mode 3 searches both, the street-run pass `0x659BC0` drops car runs shorter than `W+0x8C`; left: that `+0x1C` is the run length (I-046-8) and that car legs ending at road entrances never walk a stub | longRoute | NICE | T-L6 | in T-L6 |
| G-502 | 046 §2.3 item 2 | **closed by decision (Rodney 2026-11-26):** save during a cross-window trip saves the Sim at its spot, EA re-plans at load, no leg state in `.sims3`; the re-plan through the plan funnel is checked in LR-6 | longRoute, rebase | closed | - | - |
| G-503 | 046 §2.2 | bike and horse choice for long trips not traced | longRoute | NICE | static read in LR-7 | 30-60 min |
| G-504 | 046 §4.5, §4.7.1, V-046-9; 047 §3.5 R-a | **closed (2026-11-27, verified in TS3W and CAW):** the encoder `0x810720` has no range check or clamp, but every source edge joins two of the world's own waypoints and is split below 64 m, and open-ground samples skip 1.6 m at the world bounds, so a region built alone holds no reference past its bounds; R-a walls every seam | longRoute, W8192, CAW | closed | (optional confirmation: LR-9 decode count of one CAW region graph) | - |
| G-505 | 046 §4.5, §4.7.2, V-046-11/12, I-046-9 | EA's builder is **not local**: one triangulation of all waypoints with chunk-index jitter, so a fixed 3-chunk band is not safe; non-square (4096 x 2048) builds are corrupt (z from c div h). **Ring rule built** (`tools/seam-band.ts`, branch `feature/lr-fc-invalidate-1127`, self-check 13); left: how often real windows need k > 3 | longRoute, W8192, CAW | SHIP | LR-9: run `seam-band.ts choose` on a square 4096 m window and its region builds | 30 min + 1 CAW job per window |
| G-506 | 046 §4.6 item 2, §4.7.3, V-046-14, I-046-10 | FindClosest `W+0xE0` **read:** cached blocks keyed by absolute chunk hold absolute chunk ids, world x, z and raw R record pointers; only the teardown resets them. **Invalidation built** (`[Rebase] FindClosestReset=0`, branch `feature/lr-fc-invalidate-1127`, rundll32 self-check 201); left: proof that a stale hit changes an answer, and the script path `0x787240` runs only with the sim thread parked | longRoute, rebase | SHIP | T-L3 with the switch on and off | 1 job |
| G-510 | 047 §1.2, I-047-1 | terrain undo memory at 4096 m never measured (two full heightmap copies per stroke, limit 10 = up to 671 MB on top of 1.45-1.49 GB) | CAW, regions | SHIP | CW-1 memory job: 20 strokes at limits 10 and 3 | 1-2 CAW jobs |
| G-511 | 047 §2, §5 CW-1 | B7 switch `UndoLimit` (clamp at `0x10995460` by world size) and harness `undoLimit` key not built | CAW, W8192 | SHIP | build in `native/caw-b7` + runner key | 30-60 min |
| G-512 | 047 §1.2 | paint undo stack size per stroke unread ("TerrainBlendMap/UndoData" tags, `WorldTerrainWrap_UndoLayerPaint 0x10997D40`) | CAW | NICE | static read of the paint undo element | 30 min |
| G-513 | 047 §1.4 | CAW twins of game portal readers `0x655514`, `0x65C47C`, `0x65C786`, `0x65CA9B`, `0x63DC60` not located (scan needs `+0x4C` within 24 bytes) | CAW, W8192 | NICE | wider pattern scan of `Sims3Common.dll` | 30 min |
| G-514 | 047 §3.2, I-047-3 | CAW keeps and draws a distant-terrain stand-in placed by its object creator with geometry outside the square; physics root 4096 at 2048 m may drop its shape | CAW, regions | SHIP | CW-2 CAW job: place one baked stand-in, save, reopen, screenshot | 1 CAW job |
| G-515 | 047 §3.1, §5 CW-2 | harness `region-open` and post-save chain (stand-in layer in/out, repair, routing, pack, restamp, neighbour rebake) not built | CAW, regions | SHIP | build + 3-4 CAW jobs | 3-5 h |
| G-516 | 047 §3.3, §5 CW-3 | 4096 m seam window `window cut` / `window merge` not built; chunk and tile key re-map at a 1024 m offset inferred **built (2026-11-27, docs/047 §8, `tools/world-window.ts`; offline self-checks and one real-file round trip; CAW jobs dry-run)** | CAW, regions | SHIP | build in `world-regions.ts` with self-checks + 2 CAW jobs | 3-5 h |
| G-517 | 047 §3.5, I-047-4 | block routing: whether waypoint links between adjacent chunks are stored in 0x05CD4BB3 (then the region join must add them across seams) or found at load | W8192, regions | GAME | static read of the graph link storage, then join + game job with a Sim crossing a seam | 1-2 h static + 2-4 h build + 2-3 game jobs |
| G-518 | 047 §4 H-6, §5 CW-6 | `check` has no block-mode rule for at most 256 distinct paint keys across a set, nor a seam-crossing lot check from the lot table | regions | SHIP | add rules + self-check cases | 30-60 min |
| G-519 | 046 §4.7.3 (branch `research/long-route-planner-1126`) | **built (2026-11-27, Atlas 0.3.15, rebase version 6):** the rebase Rt pass rotated R's chunk table without re-running the closed-list init `0x6735C0` (H-1) or clearing `W+0xC0`. Now after every move (pass Rt, rollback), under the routing lock with the sim thread parked, `RouteRedo` re-runs `0x6735C0(W+0x18; R, G)` and swaps `W+0xC0` with EA's empty bucket array as EA's reset `0x657EA0` does (old nodes freed via `0x657650`, buckets via `0x4E3F70` when count > 1); skipped and logged when `[W+0x10]` is not this R; no switch; rundll32 self-check 360. Left: in-game proof on a one-way slide | longRoute, rebase | RUN | T-L2 / T-L3 | 1 job |
| G-520 | 045 §1.2, C-045-4 | live bytes per `SimDescription` with its graph (17-45 KB inferred, ceiling 95), per relationship pair, per mini | farDesc, W8192 | SHIP | D0 MemDiag job (045 §5, arms a-c) | 1-2 h + 3 jobs |
| G-521 | 045 §2 item 3, C-045-5 | Boehm heap growth rule in EA's build (when it leaves the 352 MB start size; live + 100-170 MB inferred) | farDesc, W8192 | NICE | static read of the expand decision in the collector, or D0-b heap steps | 30 min |
| G-522 | 045 §3.1, §5 D0-d | size of the related set R in real play (200-500 inferred) | farDesc | SHIP | D0-d: 2 sim days on Bridgeport aged with an R census line | 1 job |
| G-523 | 045 §3.2, C-045-1 | full a / b / c table of every walker of `sHouseholdList`, `sAllRelationships`, `sMiniSims` and wrappers; class (b) list in 045 §3.4 is partial | farDesc | GAME | MH-1 static CSV | 2-3 h |
| G-524 | 045 §3.4, C-045-6 | class (b) picks whose EA predicate cannot be written as a facet superset | farDesc | SHIP | MH-1 per-site read, MH-6 selftest | in MH-6 |
| G-525 | 045 §3.6 item 5 | NRaas StoryProgression with far households outside `sHouseholdList` (population control sees R only) | farDesc, compat | SHIP | MH-9 stand-down rule or census hook | 2-4 h |
| G-526 | 045 §3.8, C-045-8 | materialise cost per far household (1-5 ms inferred) inside the loader A budget | farDesc | NICE | MH-4 timers | in MH-4 |
| G-532 | 046 §4.8 LR-9 | `tools/lr-cut.ts` bands per (window, region) job with the ring rule; a window that covers only part of a region's neighbouring side fails that job at the region's corners [inferred from the rule]. Do 4096 m windows aligned on region corners (2 x 2 regions) cover a 4 x 4 block, and is the §4.7.2 checkerboard count enough | longRoute, CAW | SHIP | first real `lr-cut.ts cut` on CAW region and window builds: count failed jobs and walled seams per layout | 1 h + the CAW window jobs |
| G-533 | 046 §4.8 LR-5 | the guard passes mixed plans (some goal points far, some live) to EA unchanged (`lrMixed`); EA may then pick a far goal and snap it to the window edge | longRoute | NICE | read `lrMixed` in T-L5 / T-L6; if above 0, drop the far goals from the vector before the search | 30 min |
| G-534 | 046 §4.8 LR-4 | the host reads an LRS1 store file whole and caps it at 256 MB (about 1,400 tiles) | longRoute | NICE | stream the store per tile once a world needs more | 1 h |
| G-535 | 046 §4.8 LR-4 | the tile graph uses EA's mode 1 / 2 base factors only (walk 10, car 1; no sidewalk, street, trespass, keep-type or lot-hub multipliers), so the corridor can differ from the one EA would pick on one graph [inferred] | longRoute | NICE | T-L5 / T-L6: leg plans vs the corridor; add the multipliers from the edge bytes if the corridors differ | 1-2 h |
| G-536 | 046 §4.8 LR-9 | offline tiles from version-1 graphs carry the surface byte by rtdata-decode's rule (fixed types, else 0); the game computes it from terrain at load (`0x66CB90`) | longRoute | SHIP | LR-3: recompute with EA's rule at enter, or confirm no reader of the byte in live R (s3 docs/99 §1.2 says no cost mode reads it) | 30 min |
| G-537 | 047 §8.3 | key-table remap for object records (`0x05ED1226` decode, every index field in the components): needed to cut a layer into regions, show neighbours' layer objects in a window and let objects cross a seam | CAW, regions | SHIP | static decode of `0x05ED1226` and the component savers | 3-5 h |
| G-538 | 047 §8.3, I-047-8 | world positions held in components other than the transform (footprints, anchors) are not moved | CAW, regions | SHIP | job `window-4096-roundtrip` reopen; static read of the component savers if objects misplace | 1 CAW job |
| G-539 | 047 §8.3, I-047-7 | whether a CAW save of an unedited window keeps heights, tiles, roads and lot shapes equal (else merge sees edits and refuses main and fill parts) | CAW, regions | SHIP | job `window-4096-roundtrip` then `window merge` | 1 CAW job |
| G-540 | 047 §8.3 | frozen road pieces at the window edge: no overlap test against new pieces | regions | NICE | piece-overlap test in merge | 30 min |
| G-541 | 047 §8.3 | paint palette remap between regions (reordered or dropped layers refused by window cut and merge) | regions | NICE | remap tile layer indices and cell id lists | 1-2 h |
| G-542 | 048 §2 | the sidecar does not record the looks pool hash: a pool swapped under the same pg changes looks unseen | seedSims | NICE | add the hash to the sidecar world line (file version 2) | 30 min |
| G-543 | 048 §3 | career level not set at create and not in the durable set (occupation only) | seedSims | SHIP | set the level through EA's promotion path without draws, add it to `MemberLine` | 1-2 h |
| G-544 | 048 §3, I-048-3 | EA aging of a transient household vs `G`'s stage steps: a stage change during a visit promotes (durable) | seedSims | SHIP | live job counts; hold aging for transient households if promotions are high | 1 job |
| G-545 | 048 §3, I-048-4 | inbound references read: partner, role, academic career only; situations, parties and the L5 statics are left to the weak-reference count | seedSims | SHIP | `Leak` after the live job; add holders it names | in P3 jobs |
| G-546 | 048 §4 | `SeedSims.Virtual` has no caller: the `SimDescription.Find` miss hook (s3 docs/359) is not on the Atlas line | seedSims | SHIP | wire it when docs/359 lands | 30 min |
| G-547 | 048 §4 | N1 outside-the-world test is a fixed -1..8193 m box; level-2 region worlds and rabbit holes not checked | seedSims, regions | SHIP | read the world bounds; region switch case with docs/022 | 1 h |
| G-548 | 048 §4 | save matrix rows missing: autosave and save-as with a transient household; no-mod load of a promoted household that had Sim objects | seedSims | SHIP | add three repros to `atlas-seed2-p3p4-1127` | 30 min + 3 jobs |
| G-560 | 049 §10 HS-MW-1 | memory floor of an 8192 m world with Q live and filler terrain in [0, 4096): never measured (docs/039 +233-607 MB is for a filled world); decides how many windows fit | multiWindow, W8192 | GAME | P0 thin load with `[MemDiag]`, filled vs filler variant (needs G-002) | 2 game jobs |
| G-561 | 049 §3.4, I-049-4 | render isolation of non-camera slots: scene cull site for objects and Sims, terrain cell model unregister (`0x6E84B0` -> `0x6E6480`), imposter veto `0xAD9F80` | multiWindow, rings | SHIP | static read (MW-0) | 2-3 h | **Closed statically 2026-11-27 (049 §3.4):** one cull hook in the two scene loops `0x6E4F90` / `0x6E5880` (all 12 cull callers, every scene-add kind) plus the same rect test in `0x980D50` and `0x78AAB0`; no unregister needed; build in MW-6. Effects left open as G-577.
| G-562 | 049 §3.5 | cross-slot leakage: script distance / nearest calls on world-wide lists (meta autonomy, services, situations) and native off-screen searches (`FindPlaceOnRoadOffScreen`, random-lot positions) | multiWindow | SHIP | census like s3 docs/141 (MW-0) | 2-4 h | **Closed statically 2026-11-27 (049 §3.5):** 13 list funnels, 9 need `InSameSlot` in six hook groups (MW-10, 11-14 h, 3-4 jobs); no household exemption needed; footpath road search reaches 346 m (H3); quotas left as G-578.
| G-563 | 049 §6.1 | world-lot routing trees permute only at the 2048 m depth; a 256 m masked step needs the levels below | multiWindow, rebase | SHIP | static read of the world-lot tree levels | 1-2 h | **Closed statically 2026-11-27 (049 §6.1):** partly covering entries live only at the deepest level, so method P works at depth levels - 9 for 256 m steps; whole-cell entries above that depth re-made with `0x8334A0`; `0x664CE0` is a ref release, not the node maker.
| G-564 | 049 §3.2 | audio of objects in other slots: audible radius and a mute per slot | multiWindow | NICE | static read of the audio component update `0x9436A0` | 30-60 min | **Closed statically 2026-11-27 (049 §3.2):** new events dropped beyond 200 m (`[0x1043644]` = 40000 squared, compare `0x944390`); slot test at `0x9442D0` and `0x9436A0`; build in MW-6.
| G-565 | 049 §3.2 | physics raycasts longer than the 256 m guard (camera collision, line of sight) | multiWindow | NICE | raycast caller census | 1 h | **Narrowed 2026-11-27 (049 §3.2):** routing ray is local; camera collision and pick rays via vtables into `0x686FD0` need a clip to the camera slot; caller census of the vtable users still open. **Closed statically 2026-11-27 (049 §3.2 ray census):** 28 direct sites, none via vtables; one clip wrapper at `0x686FD0` plus a `CanSeeObject` slot test.
| G-566 | 049 §2.2 | rabbit-hole Sim: physics shape while faded, and what `ExitRabbitHole` placement needs around the lot | multiWindow | NICE | decompile + native read | 30-60 min | **Narrowed 2026-11-27 (049 §2.2):** exit = door slot + route forced on the lot (managed, verified); faded physics shape still a native read.
| G-567 | 049 §5 | Apex bridge in-process memory numbers as controller input | multiWindow, Apex | NICE | ask Apex (they own it) | - |
| G-568 | 049 §2.4, HS-MW-6 | grow-before-plan wait at the 512 tier (4-35 s inferred) for household trips: acceptable or drop the 512 tier for awake Sims | multiWindow | SHIP | Rodney's call; page-in timers (G-034) | decision | **Closed 2026-11-27 (Rodney):** 512 m only under memory pressure, 1024 m normally; the trip-start wait is accepted then.
| G-569 | 049 §4.2 | world-lot objects (trees, street objects) are not in lot pages: per-64 m-square paging for them | multiWindow, pagedLots | SHIP | static: world-lot object list and its readers | 1-2 h |
| G-570 | 049 §3.2 | lot scoring distance `0xC62D80`: I-patch that makes lots outside the camera slot unreachable | multiWindow | SHIP | static shape check (MW-0) | 30 min |
| G-571 | 049 §3.2, §6.6 | camera clamp per slot at `0x978CA7` and the camera cut on selecting a Sim in another slot | multiWindow | SHIP | static shape check + MW-6 | 1 h |
| G-572 | 049 §5 | shrinking never returns address space (Boehm, EA cores): controller high-water model unvalidated | multiWindow | SHIP | grow / shrink stress job | 1 game job |
| G-573 | 049 §6.5 | 6th split policy: merge-if-fits then world switch (recommended) vs other options | multiWindow | SHIP | Rodney's decision | decision | **Closed 2026-11-27 (Rodney):** merge the two nearest locations if the merged window fits 2048 m, else world switch with EA loading screen for the selected Sim's group.
| G-574 | 049 §7 | sidecar `slots` format, load rebuild and the missing-sidecar fallback | multiWindow, rebase | SHIP | build MW-8 + self-check | 2-4 h |
| G-575 | 049 §3.4 | camera slot stand-ins draw over other slots' areas: needs those areas undrawn | multiWindow, rings | SHIP | with G-561 | - | **Closed statically 2026-11-27 (049 §3.4):** other slots are culled by the G-561 hook; stand-ins overlap the camera slot and stay drawn.
| G-576 | 049 §13 | tile clipping (512 m tile entered in part, rest stashed) if snapped window centres are too coarse for the guard | multiWindow, longRoute | NICE | design note on the P3 stash | 1 h |
| G-577 | 049 §3.4 | visual effects, regional fog markers and other draws outside the scene cull: effects of other slots inside the 3000 m clip still draw | multiWindow, rings | SHIP | static read of the effects draw path and its cull | 1 h | **Closed statically 2026-11-27 (049 §3.4):** per-object effects are `Swarm/SceneModel` scene models (the G-561 hook covers them); fog markers: one skip in `0x6FE890`.
| G-578 | 049 §3.5 | world-wide quotas (hot spots, `CalculateTotalDesiredNumSims`, venue fill, pool caps) and "exists in the world" tests (dreams, venue types, base camp) count every loaded slot, not the Atlas world | multiWindow | SHIP | per-slot scaling + an Atlas lot table design | 2-4 h | **Sized 2026-11-27 (049 §3.5):** 6 groups, ~45 sites, per-slot counts plus an Atlas content index, 13-14 h + 3 jobs in MW-10.
| G-579 | 049 §3.5 Q3 | story progression across slots: EA's demographics count loaded slots; run EA's story progression only in household slots with the far model elsewhere, or feed it an Atlas table | multiWindow, seedSims | SHIP | design decision + MW-10 | decision | **Closed 2026-11-27 (Rodney):** EA story progression runs in the household slots; the far model computes the rest.
| G-580 | 049 §3.5 | one EA random stream for all slots: household results equal vanilla in distribution, not draw for draw, once another slot draws | multiWindow | SHIP | Rodney's call (accept, or per-slot streams by swapping the generator state on slot context switches, not read) | decision | **Closed 2026-11-27 (Rodney):** shared stream accepted; household outcomes keep vanilla odds, not draw-for-draw order.
| G-581 | 049 §2.5 | sim-only tier: in-process memory a dropped scene model, terrain mesh and effect model really free on the bridge baseline; camera-jump wait (0.5-2 s inferred) | multiWindow, Apex | GAME | MW-11 jobs with `[MemDiag]` and `mwJumpWaitMs` | 2 game jobs |
| G-582 | 049 §2.5 | sim-only tier: where `0x94E120` gets model bounds when no scene model is made; sim-side readers of the lot scoring active flag | multiWindow | SHIP | static read | 1 h |
| G-583 | 049 §2.5 | sim-only tier: do `Swarm` effect callbacks and `HasEffectStarted` answer without a render model | multiWindow | SHIP | static read of the Swarm IC answers + one probe | 1 h |
| G-584 | 049 §2.5 | location cap with the sim-only tier: 8-10 fit by memory and slot area; new cap | multiWindow | SHIP | Rodney's call | decision | **Closed 2026-11-27 (Rodney):** cap 8 household locations (one camera window, the rest sim-only as memory allows); a 9th takes merge-else-world-switch.
| G-600 | 022 §8.8.17 UH-1, I-022-70 | after a tree origin move, points between the new and the old min answer "inside, empty" instead of "outside"; callers of `0x663900` not read for a case that tells them apart | rebase | SHIP | static read of the `0x663900` callers | 30-60 min |
| G-601 | 022 §8.8.17 UH-2 (closed by UH-8, `LooseFootprints`; rest G-613) | footprints in no routing tree (lot count 0) keep world-space polygon caches; not enumerated (footprint component ctor `0x946FB0`), so routing stays on the unmapped list | rebase | SHIP | static: the component list and its cache owner; then S like UH-2 | 1-2 h |
| G-602 | 022 §8.8.17 (closed by UH-7, `RoutePaths`; rest G-612) | routing finished paths (route +0x70 / +0x130, path nodes, point and radial destinations, interest points) designed, not built; route +0x80 / +0x90 unknown; a RoutingJob in flight must refuse | rebase | SHIP | build behind its own switch + self-check; static read of +0x80 / +0x90 | 2-3 h |
| G-603 | 022 §8.8.17 UH-4, I-022-71 | `FrameBlock`: whether three publishes always leave only post-slide frames in the consume pair, and whether EA's guard `0xD0A080` sets +0xF8 while the block is held | rebase | GAME | static read of `0xD3D3F0` / `0xD3DB70` + one live slide job | 1 h + 1 job |
| G-604 | 022 §8.8.17 UH-5, I-022-72 | SpeedTree cluster per-tree data +0x210 taken as cluster-local; the draw path is not read | rebase | SHIP | static read of the cluster draw, or a live check with one cluster on screen | 30-60 min |
| G-605 | 022 §8.8.17 effects (closed by UH-6, `Effects`; rest G-610, G-611) | effects hard stop: the Particles shift is designed (previous transforms, bbox, emitter, live nodes), not built; Ribbon, MetaParticles, Decal, Distribute, Beam, child effects and the EffectsWorld list (`IDToWorldMap`) are not mapped | rebase | SHIP | static map of the other component types + build | 3-5 h |
| G-606 | 022 §8.8.18 window restore | built (design A, `[Rebase] WindowRestore`, rebase 10, 42 offline checks); not run in the game; entry 5 stays on the unmapped list until the live restore comparison passes | rebase | GAME | s3 queue `atlas-window-restore-1127` (plant, save, reload, `R-9 hash strip` vs `ref` by `tools/strip-compare.ts`) | 1 job + 30 min |
| G-607 | 022 §8.8.17 UH-3 | portals in the world lot's own rooms refuse a one-way slide (their lot-local slots are world space); count in real worlds unknown | rebase | GAME | count on a live world (dry run logs it), then S for them | 30 min + 1 job |
| G-608 | 022 §8.8.17 UH-3, I-022-73 | lot anchor chunk 0xFFFF taken as "none" | rebase | SHIP | static read of the anchor writer | 30 min |
| G-609 | 022 §8.8.17 | no UH part has run in the game: round trip per switch, dry-run list, refusals | rebase | GAME | one job per switch on a test world | 4 jobs |
| G-610 | 022 §8.8.17 UH-6, §8.8.19, V-022-134 / 135, I-022-91 | MetaParticles, FastParticles and Distribute keep per-particle state not mapped (restarted instead, visual); Particles path points +0x210 space open; Decal non-follow record inferred (restarted). Restart messages, 2026-11-27 [verified]: of the four restarted types only Distribute's Stop posts to the global message server (`0x8CEA90`, the definition's id +0x124 with the effect object id), also reached through MetaParticles' child hard stops; the effect-level start / finish post (`0x92D9B0` / `0x92D0A0`) is never reached by a restart. Built: `FxRestartQuiet` (call `0x8CEABC` becomes `xor eax, eax` during the one-way walk, main thread, restored after); listeners of that message not read (G-629) | rebase | SHIP | static map of the three particle layouts, then in-place S | 2-3 h |
| G-611 | 022 §8.8.17 UH-6 | a rollback on the sim fallback leaves effects shifted (the lists are main-thread state) | rebase | SHIP | post the inverse walk as a main-thread job | 1 h |
| G-612 | 022 §8.8.17 UH-7, §8.8.19, V-022-136..139 | built 2026-11-27 (offline): `HeldRoutes` (registry from entry hooks on unregister `0x74E410` and the route dtor `0x75D640`; held routes planned like registered ones, a destroyed one aborts the write), `HeldPaths` (registry from the path ctor / copy ctor / dtor; a path no route reaches with a point in the window refuses a one-way slide, `uh7-held-path`), `PathTypes` (`0x443F45CE` +0xC0 is a world point and moves; `0xE99B65D5` +0xC0 is zero) [verified]. Open: who holds a released path (only refused, not moved) | rebase | SHIP | read the locomotion path holders (0x85xxxx) to move held paths instead of refusing | 1-2 h |
| G-613 | 022 §8.8.17 UH-8, I-022-74, §8.8.19, V-022-140, I-022-92 | that no lot count goes 1 -> 0 except at 0x6669A7, and that no cache transition runs on the main thread between the gate and the write. 2026-11-27: vt+0x6C is `0x80E130` in all nine polygon vtables; of its call sites in the routing and footprint code (0x600000..0x860000) only `0x6669A7` has a footprint receiver; the other ~70 sites elsewhere not read [inferred]. The polygon setters `0x80F6A0` / `0x80F710` replace a count-0 cache's polygons and can move its buffers. Built: `LooseCheck` (shape signature at the gate, compared before the write, `uh8-cache-moved`) | rebase | SHIP | read the ~70 other vt+0x6C sites; frame of the flag-0 setters (G-628) | 1 h |
| G-614 | 052 §5 | CAW-made v12 worlds with the 4 m grid `{0x06DC847E, 0, 1}` skip the legacy paint map reader at load; what reads `0x3D8632D0` there (job callback `0xC62AC0`, trigger untraced) and whether an 8192 m CAW world needs the wide index anywhere | W8192, CAW | SHIP | static: trigger of `0xC62AC0`; then one strip job with build or Edit Town opened | 1-2 h |
| G-615 | 052 §3 | which ini file and directory the game's config registry really holds (Default.ini in Game\Bin or not; `0x7D0880` / `0x7D0AF0` directory) | P0, W8192 | SHIP | `[Diag] ConfigProbe=1` line | rides job |
| G-616 | 022 §8.8.18, I-022-76 | that `GetCurrentGameGuid_Impl` `0x742D00` already returns the loading save's guid at world init H1. Static read 2026-11-27 [verified]: the guid is `[0x11D4BBC]` vt+0xC8 (arg 0x40) over the ref-counted object at LoadSaveManager `[0x11EB490]` (vtable `0x1064700`, ctor `0xAAE5A0`) +0x18, read by `0x93ECC0`; +0x18 is released at `0xAAF450` and dropped at `0xAB1698`; LoadWorld `0xC6CF80` is called from the LoadSaveManager load at `0xAABE33`. The writer of +0x18 was not found by a register-store scan of `0xAAA000..0xAB2000` (likely a smart-pointer helper), so the order against H1 stays [inferred]. Safe either way: no key = plain load, a wrong key reads no map (plain load) or fails WrKeyCheck (damaged) | rebase | GAME | the restore job: RESULT PASS needs the H1 key to find the planted map | in the window restore job |
| G-617 | 022 §8.8.18, I-022-77 | that the routing world-lot tree has no root at H1 (else `wr-world-lot-tree` refuses every restore). Not settled statically on 11-27 (the world lot exists from CreateLotsFromLayer before H1; what pins into its tree before LoadLots not read). Safe either way: a root refuses before any write | rebase | GAME | the restore job's log (RESULT PASS, or the refusal names it) | in the window restore job |
| G-618 | 022 §8.8.18, V-022-117 / 118, I-022-79 | held road elements (out of their RN list from H1 to world quit or re-entry): connections mapped 2026-11-27 [verified]: all live pointers, the element stays allocated, queries walk the lists only (as for EA's hidden lists), ids exist only in the world file and are renumbered at each world-file save. Open: (1) the world-file save `0xB88650` (via `0xC6CC40` / `0xC6B090`) writes only listed elements, so neighbours would write a stale id; whether an ordinary game save reaches it is not read; (2) WrQuit must put elements back before the RN clear `0xB7DC30`, else the element leaks with links into freed neighbours (logged at the next load) | rebase | SHIP | read the save path from `0x743020` (event 4) to `0xC6CC40`; if it is reached, put held elements back around the world-file save (SaveBracket) | 1 h |
| G-619 | 022 §8.8.18, V-022-121 | closed 2026-11-27 (static): pond lookup fields G+0x8C..+0x9C / +0xB8 hold no x / z (grid init `0xB62900`); registration is inside the load (`0xB63240`, scene node); the water grid is built later from the shifted rect and nodes. Left: G-625, G-626 | rebase | SHIP | none | 0 |
| G-620 | 022 §8.8.18 | closed 2026-11-27 (offline, review F22): `R-9 hash` lines `roads` / `ponds` (order-free, by key point) on the strip, ref and H2 sides; `tools/strip-compare.ts` compares them; game half in the strip and window restore compare jobs | rebase | SHIP | live compare job | 0 |
| G-621 | 022 §8.8.18 | closed 2026-11-27 (offline): with R-9 ready the leaving column's cells and their shapes are R-9's (`R9SplitShapes`, `g_preR9Own`), so a live one-way slide no longer refuses -9 / -5 on them; other content still refuses; game half in the strip-compare job (still blocked by -10: effects and window restore entries) | rebase | GAME | `atlas-rebase-strip-compare-1127` repinned with UH switches and InferredSlots=1 | in that job |
| G-622 | 022 §8.8.18 | closed 2026-11-27: Rodney confirmed the rule (roads and ponds outside the window are held and rebuilt on re-entry); R-9 re-entry built (`WrReenterPlan` / `WrReenter` / `WrReenterUndo`, offline only), not run in the game | rebase | GAME | a job with a held road or pond that re-enters (needs a live slide past -10) | after the strip-compare job |
| G-623 | 022 §8.8.18 | bridges refuse the restore (`wr-bridges`): they derive from objects that load after H1 | rebase | SHIP | move bridges after the object load (H2) or refuse at save | 1-2 h |
| G-624 | 022 §8.8.18 | closed 2026-11-27 (offline): a UH-covered entry's leftover (`UhLeft`) was listed and counted, so effects stayed unmapped with `Effects=1`; now a logged note | rebase | SHIP | none | 0 |
| G-625 | 022 §8.8.18, V-022-122, V-022-123 | closed 2026-11-27 (offline): the surface buffer holds world positions; after the shift EA's own rebuild `0xB61E50` + MarkDirty `0x6FAC70` runs (H1b and R-9 re-entry), so a kept pond no longer marks damaged; a failed rebuild does | rebase | GAME | window restore and strip-compare jobs with a moved pond (surface drawn at the new place) | in those jobs |
| G-626 | 022 §8.8.18, V-022-124, I-022-82 | closed 2026-11-27 (offline): re-entry posts the pond rect to `0xC61FE0` and rebuilds the routing water grid once (`0x82A030`, as the build/buy exit, routing lock held); the rollback rebuilds without it; `r9-held-pond-water-grid` removed | rebase | GAME | a job with a held pond that re-enters; read the `routing water grid rebuilt in N ms` line | after the strip-compare job |
| G-627 | 022 §8.8.19, §8.8.20, V-022-130..133, V-022-141..143, V-022-147, I-022-93 | closed 2026-11-27 (static): R-9 leftover readers keep no pointer across calls; the physics queue is the script message server `[0x11D4BC0]`, drained on the sim thread by the physics world's handler `0x686BB0`; the realm takes no lock and every EA write runs on the sim thread, so `StripPhysDirect` from the main thread with the sim parked (or from the sim fallback) is safe; queued removes after ours are no-ops (+0x50), queued updates never target terrain cell shapes; the four hit-record raycasts get stack locals from their only outer callers. Rest: I-022-93 (no job-thread reader through a virtual call not followed) | rebase | SHIP | none | 0 |
| G-628 | 022 §8.8.20 / §8.8.21, V-022-144 / 145 / 150, I-022-94 | closed 2026-11-27 for `0x831BA0` (script world points stored unchanged), `0x8321F0` (object-local polygon moved to world by the object transform) and `0x831710` (set and handed to the lot planner in one locked call); `LooseCheck` not widened. Rest: a lot footprint that the tree insert `0x666C50` does not take keeps `0x8369A0`'s polygons, frame not read (I-022-94) | rebase | SHIP | read `0x666C50`'s refusal path and `0x8369A0`'s frame | 30 min |
| G-629 | 022 §8.8.20 / §8.8.21, V-022-146 / 148 / 149 | closed 2026-11-27: the Distribute stop is a synchronous Send on the main server; its AddHandler sites register 160 constant ids, no wildcard; `tools/fx-message-scan.ts` finds none of them, in either byte order, in the game's effect resources (2 resources, 0 hits). Rest: handlers registered through a cached server pointer not followed | rebase | SHIP | none | 0 |
| G-630 | review 2026-11-27 F1; 022 §8.8.12 (P3 window sidecar) | **fixed (2026-11-27, `bugfix/atlas-review-main-1127`, offline self-check only):** the window sidecar was keyed by game guid only, so Save As, an older `.sims3` backup, a crash between EA's save and Post or a failed replace applied another file's frame. Now keyed by `ParkCore.PlaceKey(guid, save id)`, each line names its save by clock ticks and a witness (lowest-id lot, id and whole-metre position, read live), pending `.new` line at the gate, commit in Post, mismatch = damaged + plain load (code 3). Left: that the clock at the load check equals the save's (as C-042-5) and that the witness lot is stable across save and load [inferred] | rebase | SHIP | reload job with `Enable=1`: save, Save As, reload both, restore an older copy; `window check` lines | 1 job |
| G-631 | review 2026-11-27 F3; docs/036 BP-2 | **fixed (same branch, offline):** a save with 0 empty born lots wrote no manifest, so its load fell back to an older one and paged EA's contents onto a lot cleared in Edit Town. Now a ledger-listed save always writes one (0 lots too); the older-clock fallback only when no manifest is newer. Left: game proof | bornPaged | SHIP | born job: clear a born lot in Edit Town, save, reload; lot stays empty | 1 job |
| G-632 | review 2026-11-27 F4; 022 §8.8.16 R-9 | **fixed (same branch, offline):** the lot of a born page-in in flight counted as an empty shell for the R-9 leaving strip; now not, the rebase gate refuses `born-page-in-in-flight` (-9), `Born.Tick` skips while `Rebase.Busy`. Left: none beyond the R-9 game runs | rebase, bornPaged | NICE | covered by the strip jobs | - |
| G-633 | review 2026-11-27 F6; 042 §5, §10, §14, §15 | **fixed (same branch, offline):** the frozen park acted on the active household's non-selected Sims on unproven exactness claims C-042-3/8, and FZ-1 held active-household Sims only. Decision (coordinator, 2026-11-27): a household Sim is never frozen or held, multi-window gives every household location a live window, HouseholdToo cannot lift a freeze. Now park and FZ-1 both refuse every household and unknown-scope Sim (shared `Scope.HouseholdExempt`), and FZ-1 stands down at `FreezeLeftBehind=1` with a logged reason (`Freeze.kStandDown`), so the park is off too; C-042-1..9 suspended. Left: a non-household FZ-1 for far NPCs outside every window (docs/042 §15: caller set, NPC mover census, §11.3 census for NPC graphs, rule R vs far-model time, sidecar save, offline check + one queue) | regions, park | NICE | docs/042 §15 when the far-Sim machine needs holds | 1-2 days of work packages |
| G-634 | review 2026-11-27 F7; SaveBracket v2 | **fixed (same branch, offline):** the travel save passed every gate (oop stood down above 4096 m, rebase damaged, park damage, born page-in in flight). Now the gates run as `travel-start` inside EA's `TravelUtil.FinalBoardingCall` and refuse the trip EA's way plus one notice. Left: return trips (`ReturnFromVacationWorld`, forced at trip end) and Edit Town's other-town switch are not gated; that `FinalBoardingCall` is not compiled before the swap [inferred] | regions, oop, rebase, park, bornPaged | SHIP | travel job with a refusing gate (`rebase` damaged): trip refused, notice, no travel save | 1 job |
| G-635 | review 2026-11-27 F9 | **fixed (same branch, offline):** a gate that threw counted as allowed (`SaveBracket.Gates`, `Oop.SaveGate` on a throwing `OopSaveOk`); now a refusal for saves and trips, logged only on travel saves | saves | NICE | - | - |
| G-636 | review 2026-11-27 F13; 036, 021 | **fixed (same branch, offline):** the born gate cleared lot+0xBA (imposter dirty) and never put it back; now held 0 in Born's Pre (list kept native, one save at a time) and put back in its Post, only where Born cleared it; rings (inside EA's body) sees the 0 and holds nothing of those lots. Left: that EA reads +0xBA only inside the save body [inferred, docs/021] | bornPaged, rings | NICE | born save job: `save-pre` / `save-post` lines equal | - |
| G-637 | review 2026-11-27 F16; 022 §8.8.16 | **fixed (same branch, offline):** R-9's grid half sizes regions as `cols * 256` on both axes while the slot grid uses rows for z; the gate now refuses `r9-grid-not-square` when `cols != rows`. Left: a non-square grid half (split x / z sizes) if non-square windows are wanted | rebase | NICE | split gm into gx / gz in rebase-strip-move.inl | 30-60 min |
| G-638 | review 2026-11-27 F17; 036 | **fixed (same branch, offline, no self-check: game types only):** a world quit during the synchronous `PageAll` / `LoadAStep` loop kept writing lot fields after `BornQuit` zeroed the set; now a quit epoch is checked each pass, `LoadAAbort`, no `BornDone`, no lock restore | bornPaged | SHIP | quit to menu during an Edit Town `PageAll` on a big born set | 1 job |
| G-639 | review 2026-11-27 F23; 025 §4.3.1 | **fixed (same branch, header only):** oop protocol and op numbers collided across branches; reserved on main in `atlas_oop.h` (tile pager 4 / ops 9-18, far description 5 / 19-27 / plugin 4, long route 6 / 28-33 / plugin 5, predictive none) with compile-time checks. Left: the plugin's x64 checks need an Apex checkout with PR #158 (not run) | oop | NICE | run `native/atlas-oop/test/run.ps1` at the next oop merge | 15 min |
| G-640 | 050 §2, §6 U-2 | predictor hit rate in real play (targets ready before TTV 0), waste and queue depth; decides the p99.9 / max tail | predictiveStream | SHIP | M-1 offline replay of recorded viewer and route tracks, then M-3 | 1-2 h + 6 game jobs |
| G-641 | 050 §1.1, U-3 | `AsyncLoader` request `0x729E10` from a non-sim thread end to end (`CreateLoad 0x7297E0` path, completion thread) | predictiveStream | NICE | static read of `0x7297E0` callees; design issues requests from the sim thread anyway | 30-60 min |
| G-642 | 050 §2.1, U-4 | queued interaction targets and remaining time readable cheaply from the script half | predictiveStream | SHIP | decompile read of the interaction queue fields (PS-0) | 30-60 min |
| G-643 | 050 §1.3, U-5 | share of the script stream read that is byte parsing (W2a candidate) vs interpreter field sets | predictiveStream, LoaderA | NICE | M-2 timers with the docs/035 reader | 1 game job |
| G-644 | 050 §5.1, U-6 | per-object init cost tail (heavy `OnStartup`): the largest piece once the cursor reader slices the stream | predictiveStream, LoaderA | SHIP | M-2 per-object timers on a dense lot | in M-2 |
| G-645 | 050 §5.1, HS-PS-3 | R-9 strip build cost per strip as one atomic main-thread step | predictiveStream, rebase | SHIP | static size by PS-0, then M-4 when the data half lands | 1 h + 1 game job |
| G-646 | 050 §5.1, HS-PS-3 | LR-3 routing tile enter cost (re-key, closed-list re-init, route worker drained) | predictiveStream, regions | SHIP | static size by PS-0, then M-4 | 1 h + 1 game job |
| G-647 | 050 §3.1 S3 | region / window lot shell `Lot_Load 0xACF520` cost with its sync renderer create on main | predictiveStream, regions | SHIP | static read (PS-0), then a timer in M-4 | 1 h |
| G-648 | 050 §4.3, U-1 | slot parenting: where the parent link and slot index are stored and whether create needs the parent first | predictiveStream, P1 | SHIP | static read of the slot / parent component load (PS-0) | 1-2 h |
| G-649 | 050 §4.4 | decor share of dense-lot page-in time (the "decor later" option) | predictiveStream | NICE | M-2 split by object family (docs/013 families) | in M-2 |
| G-650 | 045 §8.4 F10 | world quit left the native host client as it was (`g_fdPend`, host mode, the host's copy): fixed, `Quit()` extern called from `OnQuit`, sizes read back 0 (`mhQuitNativeLeft`); never run in game | farDesc | SHIP | queue `atlas-far-desc-1126` quit-to-menu leg: `mhQuitNativeLeft` 0, `quit:` line with ops dropped | in the queue |
| G-651 | 045 §8.4 F11 | host fallback waited up to 600 s on the sim thread for a busy host; puts waited 2 s over 64 MB pending: fixed (2 s then host lost, put refused rc 10); a host stuck busy for real never produced | farDesc | NICE | fault-injection leg with the host paused (fake host covers it offline) | 1 h |
| G-652 | 045 §8.4 F18 | by-id lookups returned null during travel and load (`LookupGate`): fixed, both load inline; a load clears the index first. Travel-time load-back never run in game | farDesc | SHIP | test-moves job: evict, travel with a lookup of a stored Sim before the travel save | in the queue |
| G-653 | 045 §8.4 F18 | by-id holder census (ulong Sim id fields): reviewed per field (121 fields, `docs/data/fd-byid-holders.csv`): 86 find, 21 compare-only, 8 store-only, 6 not Sim ids; no bypass [verified, static]. Census part of the refusal dropped; no soak with `mhEvictLeft` 0 yet, so `Enable=1` still stands down (`FarDescCore.Enable1Refusal`) | farDesc | SHIP | soak with `mhEvictLeft` 0, then lift the refusal | soak |
| G-654 | 046 §4.9 F5 | the guard refuses only followers named NPC; `LongRoute.cs` names them (`Rebase.HouseholdScope`, every tick on a change, every 500 ms, stale after 2 s). Household joins exact on EA's events (`kSimAdded`, `kEventSimSelected`, `kHouseholdSelected`: `HhJoin` delta passes the Sim 2 s, push at once); silent adds into the active household only in load and the moving dialog, per-tick catch [inferred]. Never run in game | longRoute | SHIP | T-L5 run with `Guard=1`: `lrFarPassed` for household plans, `lrUnrouted` NPC-only; a move-in leg | in LR-6 |
| G-655 | 046 §4.9 F20 | tiles are files too (`lr\host-<pid>\`, written before the stored ack); after a host loss the game reads them back checked (`lrFileReads`). Open: no `save\` promotion (no reader, no native save key), writes run with the host's lock held (about 1 ms per tile, not measured) | longRoute | NICE | measure Put time on a full slide; promote only if a loader of saved tiles is designed | 1 h |
| G-656 | 022 §8.8.18, V-022-125, I-022-84 | closed 2026-11-27 (offline): the wrap is verified (`0xB60970`, 16-bit stores, no clamp, no world matrix at draw); rebase keeps ponds window-local and `WrPondFits` refuses any shift that would put a pond outside [-8192.5, 8191.5) m (H1b holds it, re-entry `r9-held-pond-range`); whole-loaded worlds keep edge ponds, `tools/world-empty.ts` warns `pond outside short range` per pond; no widening fix (coordinator). Left: sea tiles WM+0x60 share the format [inferred-strong], not gated | rebase | SHIP | none | 0 |
| G-657 | 025 §6.1 D2 | D2 stood down "restart host is off" with `[ui] restart_host = true`: the check asked `ApexOop_HostState` for 10 s from ApexRadiance.asi's load, but Apex creates the helper channel (`OopClient::EnablePlugins`) and starts ts3wrap.exe (`RestartHost::Start`) only after `WaitForSettle` (first Present plus a settle, cap 20 s), so the state was still Off [verified in Apex bfafc850 apex_main.cpp / oop_client.cpp; the run's timing inferred: features started 21 s after Apex's load in the 11-27 p0fix log] | oop | FIXED | D2 polls Apex's own answer for up to 60 s; a refusal names the state, the seconds Off and what Apex's ApexRadiance.toml says for `[ui] restart_host`; self-check AtlasSelfCheckOopD2 (11) | done |
| G-680 | 022 §8.8.22, V-022-151..153, I-022-95..97 | closed 2026-11-27 (offline): the sea (WM+0x60, 256 m tiles over the window bounds plus 4 horizon tiles) kept the old terrain's depth and shore after a one-way slide; `[Rebase] SeaWindow` (default 0) rebuilds the changed tiles with EA's `0xC0E670` in the R-9 step and again at the rollback | rebase | GAME | a one-way slide with sea in the window: `sea step:` line, shore drawn at the new place | in the strip-compare job |
| G-681 | 022 §8.8.22, §8.8.23 | built 2026-11-27 (offline): `[Rebase] SeaRange` (default 0) clamps every sea tile rect to [-8192, 8191] m after EA's layout and releases tiles left empty; cost in 8192 m worlds: no sea past 8191 m (houseboat strip included). Was: sea horizon tiles reach 4000 m past the bounds, so they wrap in any world or window over 4191.5 m (and the main tiles of an 8192 m one reach 8192 m); all five 8192 m p0 test worlds have a sea [inferred: wrapped sheets today]; hypothesis for the 8192 m timing results: the wrapped world-wide water triangles may load the bridge's ray tracing | rebase | GAME | an 8192 m world load with SeaRange=1: `sea range:` line, no wrapped water, far edge sea at 8191 m | 1 game job |
| G-682 | 022 §8.8.23, §8.8.24 | built 2026-11-27 (offline): `[Rebase] SeaLocal` (default 0) makes the pond and sea surface writer store x and z at x 1 with w = 1 (movss `0xB60A11` repointed to our 1.0, w immediate `0xB60B33` = 1); every pond and sea vertex shader divides the position by w (PondWater kSeaNoReflVs, CloserSeaWater VS #94 / #8518 / #9468, Steam 1.67 precomp [verified]), so positions are exact and the range is [-32768.5, 32767.5) m: far horizons and houseboat-strip sea kept; `WrPondFits`, the sea range count and SeaRange widen with it. Per-tile origin not taken (needs the node transform setter and matrix block builder); no Apex change. Tile-rect readers `0xC100F0` / `0xC11430` / `0xC11730` read no sea rect; sea bounds readers outside `0xC08000..0xC14000` not searched. Self-check 689/0; 7 mutations caught (disp not ours, w stays 4, disp at +3, 1.0 made 2.0, site address, low and high range bound) | rebase | GAME | an 8192 m world load with SeaLocal=1: `sea local:` line, sea to 12192 m, no wrapped water, ponds and sea look as with 0 inside 8191 m | 1 game job |

## 5. docs/022 kill criteria status (§10)

| KC | status |
| --- | --- |
| 1 F0 travel save | static passed (§11.1); game half = RG-3, untested |
| 2 F0b hold | static passed (§11.2-11.3); untested in game |
| 3 FZ-2 exactness + no-mod | untested |
| 4 MR-1 split/stitch byte identity | untested ([RF] split + check only) |
| 5 MR-3 repair never writes main / under lot | synthetic self-check only [RF]; untested on CAW set |
| 6 switch load > 90 s | untested |
| 7 BK-0 C1/C3 | untested |
| 8 RB-0 single store | not triggered (static, §8.7) |
| 9 RB-1 stacks clean < 1% | untested |
| 10 RB-2 scan / identity | untested |
| 11 stall p99 > 1 s, counters, script errors | untested |
| 12 RB-M slices | untested |

## 6. Contradictions (all)

| id | value or claim | place A says | place B says |
| --- | --- | --- | --- |
| C-001 | owner of 14-bit chunk field `+0x4C` | 006 row 5, 008 §0 / V-008-1: planner search node | 010 §1 / V-010-1: lot portal record, class `0xFED048`, 0x80 bytes, saved through stream `0x64F590` **Fixed 2026-11-26, 4978c2e** |
| C-002 | pack / unpack site count | 008 §0, §1 B3: 7 (1 writer, 6 readers) | 010 §1.1: 10 (writers W1-W3 incl. `0x82CE61`, `0x832DE0`; readers R1-R7 incl. `0x82A1D4`) **Fixed 2026-11-26, 4978c2e** |
| C-003 | 32 m chunk constant references | 008 §0, V-008-3: 31 (25 + 6) | 010 §2.2, V-010-7: 45 in 26 functions, both constants shared **Fixed 2026-11-26, 4978c2e** |
| C-004 | road resource 0x9063660E caps | 006 row 6, 008 B4: seven u16 list counts, per-list check < 65,536 | 004 §3.7: six u16 counts in file; link id u16 1-based over lists 1-4 combined, so combined total binds first **Fixed 2026-11-26, 4978c2e** |
| C-005 | paint saver index site | 008 §1 B2: mirror in game saver `0xC22A70` | 010 §6, V-010-9: index written in `0xC22770` (`0xC2289C..0xC228BC`), shared by `0xC22A70` and `0xC22C30` **No change: correction already inline (checked 2026-11-26)** |
| C-006 | paint reader sites | 008 §1 B2: one reader `0xC23BD4`; 010 §6: second reader `0xC23CB0` body unread | 026: two reader sites `0xC23BD4`, `0xC23F4A` (in `0xC23CB0`); 015 P8: `0xC23CB0` is the mask loader **Fixed 2026-11-26, 4978c2e** |
| C-007 | camera clamp | 006 row 12, §5.2, 008 §5: not found; `0x972D40`, `0x97C410` call point-in-world `0xC61400` | 021 §8, C-021-11: clamp in `0x976FC0`, bounds inset 50 m; those sites are height queries **Fixed 2026-11-26, 4978c2e** |
| C-008 | heights resident | 011 row 15, 012 §3.1 rows 14-16: +200 MB resident floor | 012 §8 (s3 docs/360): heights + optimizer copy on demand, freed on unload; 015 §0: optimizer copy 67 / 268 MB in no budget **Fixed 2026-11-26, 4978c2e** |
| C-009 | paint layer count | 011 row 17: 4-8 layers assumed; 009 runs: 4 layers | 018: stitched 4096 map has 46 layers (at most 9 per 16 m tile, 12 per 256 m cell) **Fixed 2026-11-26, 4978c2e** |
| C-010 | paint reads after load | 012 O9: one check site `0xC21AE0` [cited verified 008 §2.2]; O10 easy if render-only | 015 §0: chunk builder re-reads CPU layers on every rebuild via nine functions; O10 dead, O9 only as tile pager **Fixed 2026-11-26, 4978c2e** |
| C-011 | imposter memory | 012 §4: imposters hold no memory at the blamed site, P7 stays dropped | 021: 0.33-0.41 MB per imposter, 30.6-38.4 MB per town, never freed; D0 needs imposter pager IP-1 **Fixed 2026-11-26, 4978c2e** |
| C-012 | imposter cap S1 | 011 §0 / §3: 150-300 MB (4096), 750-1,500 (16 towns) | 011 M1 note, 012 §0 / O1: 0 MB, `0x5C32E2` is main-heap `Malloc` helper **No change: correction already inline (checked 2026-11-26)** |
| C-013 | docs/007 status at 4096 m | 007 §0: go behind P0-P2 | 011 §0, §5: reserve R1, parked; 012 §3.3: whole-lot part C likely needed at 4096 too **No change: correction already inline (checked 2026-11-26)** |
| C-014 | token kinds | 007 §3: four (object, description, household, null) | 011 §5: two (object, null); 012 §4: four again; 013 §0: five (adds static), null unused **Open: older text in docs/022 body not annotated** |
| C-015 | page content vs group record | 013 §7: page = object list + group record (with `Lot+SavedData`) + inventory objects | 016 (index line): no group record in a page, `Lot+SavedData` stays resident **Fixed 2026-11-26, 4978c2e** |
| C-016 | `Lot` reference in page walk | 007 §1 finding 6, §3: writer follows `Lot` in full, needs `object` token | 013 §7: `Lot` is already a cut (EA formatter writes lot id) **Fixed 2026-11-26, 4978c2e** |
| C-017 | objects per lot / page content | 007 §9: ~70 objects per lot, lot object list only | 013 §0: inventory contents (532-1,130 objects per world) live outside lot lists, page must carry them **Fixed 2026-11-26, 4978c2e** |
| C-018 | per-lot routing data on page-out | 012 C-012-2, O4, §3.1 row 13: leaves with a non-resident far lot | 015 §0: freed only by bulldoze path `0x829D50` / `0xAB1EB0`, not by lot removal / unload **Fixed 2026-11-26, 4978c2e** |
| C-019 | 8192 m memory target | 008 §3: filled needs paged lots + far Sims; empty +0.3-0.5 GB | 011 §3.2: content budget 2-3 towns, terrain resident 213 MB; 012 §3: 16 towns, K = 1 resident, +248-949 MB **No change: correction already inline (checked 2026-11-26)** |
| C-020 | born-paged 8192 m | 007 §0, §11 B5: offline page writer, blocked | 012 §4: in-game bake per bake set replaces B5 **Fixed 2026-11-26, 4978c2e** |
| C-021 | 4096 m test load needs no patch | 006 §0, I-006-1: go for thin 4096 load, no code patch | 014: thin 4096 / 8192 crash at `0xC2C1B5` (generator paint maps at 2048), empty world never leaves loading screen; 017 traces it to cell table, not EA cap **Fixed 2026-11-26, 4978c2e** |
| C-022 | CAW size gate method | 005 §6: route A for first proof, B for harness | 009 §5, §7: harness skips dialog (A/B untried); players get proxy `winmm.dll`, not file edit **Fixed 2026-11-26, 4978c2e** |
| C-023 | Static records at page-in | 013 §4: copy would be wrong for definition singletons; token must resolve to live static | 016 §2: copy = what vanilla does at every load; definitions built with args are copy-safe; no class fails both **Fixed 2026-11-26, 4978c2e** |
| C-024 | Lot alarm manager in page | 013 §5, V-013-4 consequence: page carries the lot's alarm manager | 016 §6.4: no group record in a page; `Lot+SavedData` stays resident (016 overrides) **Fixed 2026-11-26, 4978c2e** |
| C-025 | Optimizer copy / height map lifetime | 015 §2.3, I-015-3, §4: allocated at world init, 67/268 MB resident | 015 §7 head (s3 docs/360): not allocated at world load; edit modes, Edit Town, bulldoze, dirty saves; freed by `0xC638E0`. 015 §2/§4 tables not yet re-read **Fixed 2026-11-26, 4978c2e** |
| C-026 | 8192 m terrain floor | 019 §T.1, §H.1: +233-607 MB (from docs/012) | 019 §1.2, §5: heights loaded on demand (s3 docs/360), "re-check owed"; floor not recomputed **No change: correction already inline (checked 2026-11-26)** |
| C-027 | One viewer cluster MB | 019 §0, §T.1 (after 023 §5): 137-308 MB | 019 I-019-8 claim row: 220-499 MB, +28-67 MB over a town (not updated) **Fixed 2026-11-26, 4978c2e** |
| C-028 | D1 ring imposter MB | 019 §T.1 (original): ~34 MB paint + imposters for 56 squares | 021 §0, §9: 141-241 MB (34 + 107-207 imposters) **Not an Atlas main doc fix: old text no longer in docs/019** |
| C-029 | D1 ring outer reach | 019 §T.1: squares 0-4, 2,048-2,560 m | 021 §8: D1 ring ends at 2,304 m **Fixed 2026-11-26, 4978c2e** |
| C-030 | Map view and imposter mode | 019 §T.3 (from s3 docs/44 §6): map view turns on imposter mode `world+0xD8`, ~2,400 imposters at 8192 m | 021 §6: map view sets only `WM+0xDA`; `WM+0xD8` only from fly-through camera and two script calls; 350 m zoom stop **Fixed 2026-11-26, 4978c2e** |
| C-031 | `AllowImpostorUnload` | 019 §3 (s3 docs/344 §9.4): no reader, inferred dead | 021 §5: reader `imposter+0x26` in `0xAD9F80`/`0xADA2B0` (load-mode switch) **Fixed 2026-11-26, 4978c2e** |
| C-032 | "Imposters hold no memory" | docs/012 §4 P7 note (cited in 021 §4) | 021 §4: 30.6-38.4 MB per town held all session **Fixed 2026-11-26, 4978c2e** |
| C-033 | `0xC6A080` name | s3 docs/38, docs/65: "ActivateAllLots" | 021 §1: deactivates every lot **Not an Atlas main doc fix: s3 doc** |
| C-034 | Imposter rebuild on save | s3 docs/44 line 9: rebuilt every save, no unchanged check | 021 §3: gate `0xAD9730` in `0xADAB00`; unchanged lot copied **Not an Atlas main doc fix: s3 doc** |
| C-035 | Paint tile index join | 019 §2.2, V-019-1: 16-bit only in `0xC23BD4..0xC23BE2`, one loader | 026 §3.2: two functions (`0xC238E0` at `0xC23BD4` and `0xC23CB0` at `0xC23F4A`); second reader branches on version (also corrects docs/010 §6) **Fixed 2026-11-26, 4978c2e** |
| C-036 | Cause of thin 4096/8192 crash | 014 §3.2, I-014-2: paint maps left at 2048 | 017 §2.2: WTXT has only 64 cell records; paint maps not involved **No change: correction already inline (checked 2026-11-26)** |
| C-037 | Empty-world stall | 014 §3.1, I-014-1: message never sent | 017 §3, V-017-5: waiters self-post; cause open (I-017-3) **No change: correction already inline (checked 2026-11-26)** |
| C-038 | 0x06DC847E world header | 017 §2.4 step 5: four u32, two fields "not decoded" | 017 §2.5 and 018 §4: decoded (1, size x, size z, byte count of blocks) **Fixed 2026-11-26, 4978c2e** |
| C-039 | WTXT growth past 2048 m | s3 ledger I-575-5, s3 docs/320 §1.2: growing size fields gives cells past 2048 m | 017 §2.1, §7: true for WTXT version 7 only; v8+ needs cell records **Not an Atlas main doc fix: s3 doc** |
| C-040 | Script context slot `+8` args | 023 §6: `0x950240` one stack arg | 020 §10: two stack args, `ret 8` [capstone] **Fixed 2026-11-26, 4978c2e** |
| C-041 | Generator cell-record change location | 017 §2.4: in s3 `tools/world-gen.ts`, v11 header refused | 017 §2.4 note + 026 §9.1: built in this repo `world-stitch.ts` `growWtxt`; v11 decoded (026 gap 10 closed) **No change: correction already inline (checked 2026-11-26)** |
| C-042 | Map-view "fly into neighbour" | 019 §1.2 row camera bounds: clamp not found, camera cannot fly into neighbour | 021 §8: clamp found in `0x976FC0`, bounds inset 50 m, read at use **Fixed 2026-11-26, 4978c2e** |
| C-043 | Sim routing refusal | 020 §3: any Sim routing at all refuses the lot | 020 §9: routing Sim blocks only lots its routing component/queue names + `FarM` (§9 holds) **No change: correction already inline (checked 2026-11-26)** |
| C-044 | Page format | docs/007 §6.2: header + two blocks in one file | 020 §4: EA package + separate 64-byte `.hdr` file **Fixed 2026-11-26, 4978c2e** |
| C-045 | kill criteria count | docs/index.md 022 line: "11 kill criteria" | §10 lists 12 (RB-M #12) **Fix at merge: index line 26 (region-files, frozen-sim)** |
| C-046 | claim ranges | index: V-022-1..12 / I-022-1..11 | §13: V-022-1..53, I-022-1..34 (main); [FZ] adds I-022-35/36 **Fix at merge: index line 26** |
| C-047 | slide stall | index + §8.4 first total: 0.15-0.6 s; §8.7.4 + index RB-0 part: 0.15-0.65 s | §0 table + §8.7.7: 0.05-0.25 s; §8.7.8 + I-022-7 + §8.8.1: 0.05-0.24 s **Fix at merge: index line 26** |
| C-048 | fade length | §8.4: fade 0.5-1 s | §8.7.7: 0.25-0.5 s covers it; §8.8.1: 0.55-0.75 s black single stall, 0.7-1.5 s sliced; §8.8.7: dip 0.7-1.5 s **Open: older text in docs/022 body not annotated** |
| C-049 | managed pass | §8.4, §8.7.4: 100-400 ms (one mark) | §8.7.7 item 7: 10-40 ms, no mark **Open: older text in docs/022 body not annotated** |
| C-050 | script vector fields | fact 10, V-022-6: about 394 fields | fact 10a, §8.7.7 item 7: 326 (32 static) in 4 assemblies, 576 in all 7 **No change: correction already inline (checked 2026-11-26)** |
| C-051 | resident objects | §8.4: 20-60 thousand | §8.7.4: 20-125 thousand (all lots resident) **Open: older text in docs/022 body not annotated** |
| C-052 | main world file name | main §3.1 tree: `<set>_r00_00.world` | same §3.1 note + docs/027 §2.2 + [RF] §3.1: `<Set>.world`, no `_`; docs/027 line 40 still says main world included in `_` naming **Fix at merge: docs/022 §3.1 (region-files)** |
| C-053 | blocks location | §3.1: `blocks/` beside worlds or under mod folder | docs/027 §2 (line 156): block files EA must load stay at `InstalledWorlds` top level; subfolder reads [unknown] **Fix at merge: docs/022 §3.1 (region-files)** |
| C-054 | camera pointer | §8.2 earlier form + V-022-36: camera at `[0x11E9400]+0x8C` | §8.7.8 item 6 / §8.2 updated row: controller glue `+0x14`, active controller at glue `+0x8C` **Open: older text in docs/022 body not annotated** |
| C-055 | scene quadtree | §8.2 row, §8.7.2, index RB-0, s3 docs/48: static, rebuild `0x6E4770` after shift | §8.7.8 item 5, V-022-45: writer `0x6FCF50` -> `0x705B70` re-hangs each model; rebuild 0 when root covers window **Open: older text in docs/022 body not annotated** |
| C-056 | render copy | §8.7.4, index: EA message per root object (15-150 ms) | §8.7.7 item 4: in place through writer (8-60 ms) **Open: older text in docs/022 body not annotated** |
| C-057 | slide thread | §8.7.3, I-022-24, index: one thread inside EA's synchronous main-thread call `0x7D98C0`, sim blocked | §8.8.1, I-022-27: post async, wait on own event (sync wait runs lot adds) **Open: older text in docs/022 body not annotated** |
| C-058 | routing lock `+0x918` | §8.2 plans row + §8.7.3: slide holds it before hand-over | §8.8.1: taken inside each routing pass by the thread running it **Open: older text in docs/022 body not annotated** |
| C-059 | footprint caches | §8.7.7 item 2: invalidate every cache, safe | §8.7.8 item 4, V-022-39: invalidate empties 5 of 9 classes for good; world-lot polygons S **Open: older text in docs/022 body not annotated** |
| C-060 | motion matrix `+0xD0..+0xFF` | §8.7.7 item 1, §8.2 steering row: in animated Sim body 0x260 | §8.7.8 item 3: belongs to motion object 0x160 **Open: older text in docs/022 body not annotated** |
| C-061 | cross-ref | §8.8.1: per-object epoch "§8.8.6" | it is §8.8.7 (§8.8.6 is pre-compute) **Open: older text in docs/022 body not annotated** |
| C-062 | H2 size | §11.2 row 9, M-022-1, I-022-23: 160 sites / 76 files | §11.3 H2, M-022-2: 170 sites / 80 files **No change: correction already inline (checked 2026-11-26)** |
| C-063 | H3 size | §11.2 verdict, I-022-23: about 75 fields | §11.3 H3: 141 (99 S, 14 pair, 28 none) **No change: correction already inline (checked 2026-11-26)** |
| C-064 | H1 size | §11.2 verdict: about 25 sites | §11.3 H1: 297 calls read, 13 per-Sim timers in 6 classes **No change: correction already inline (checked 2026-11-26)** |
| C-065 | FZ-1 meaning | §9: FZ-1 = F0b hold census, static, 1-2 h, 0 runs | §11.3 "Hold table (FZ-1 build list)", [FZ] §11.4: FZ-1 = the hold build **Fix at merge: frozen-sim** |
| C-066 | park | §6.3 hold table: frozen park, object hidden, tasks stopped | §11.2 row 1: pump guard only; [FZ] §11.4: object not hidden, autonomy + queue run **Fix at merge: frozen-sim** |
| C-067 | B's queue | §11.3 H3: queue empty after home copy reset (V-631-8), 60 fields out of scope | [FZ] §11.4: no park, queue still runs (test turns autonomy off) **Fix at merge: frozen-sim** |
| C-068 | NRaas StoryProgression | §11.3: stand down only while active-target scenarios are on | [FZ] §11.4: any `NRaasStoryProgression*` loaded -> every hold refused **Fix at merge: frozen-sim** |
| C-069 | update-task stamp | §11.3 H3: `SimUpdate.cs` 56 stamp is S (+H at release) | [FZ] §11.4, I-022-36: update task keeps running; stamp moved only if unchanged, else "written while held" **Fix at merge: frozen-sim** |
| C-070 | stored times count | §11.3: 99 need +H | [FZ] §11.4: 96 by list (7 whole days) + 3 not moved (`SkillManager.mLastInfluenceEffectTime`, two household field-trip dates) **Fix at merge: frozen-sim** |
| C-071 | description-list sites | §11.3 H2: 21 sites need P-d | [FZ] §11.4: 17 swaps cover 18 named; 3 player-action sites unnamed, uncovered **Fix at merge: frozen-sim** |
| C-072 | region tools state | main §9 MR-1, MR-3: not built | [RF] §5.3 + §9: split/repair/check built 2026-11-26; CAW open, blocks, proxies left **Fix at merge: region-files** |
| C-073 | split blocker | main §3.4 step 2: split blocked on paint header block and object transforms | [RF] §5.3: paint header cell block carried whole (valid); layer objects left in main region **Fix at merge: region-files** |
| C-074 | rebase feasibility | docs/index.md 019 line: "(c) floating origin dropped" | docs/019 §1.1 correction + 022 §8: live rebase designed **Fixed 2026-11-26, 4978c2e** |
| C-075 | What build A slices | 023 §9.7 (main): build A = own loop, sliced bind, sliced post-loads and init; §9.9 (main) + §0 bullet: "build A covers both L0 stalls except one piece" (stream read) | 023 §9.10 (loader-a branch): built A = "L0 plus parked binds, not the own create loop"; gap 2: steps 1-7 still one piece 12-45 / 55-245 ms **Fix at merge: loader-a** |
| C-076 | Own-loader sim cost | 023 §9.5, docs/019 §T (line 143): own loader 15-57 ms in pieces of one object | 023 §9.10: built A keeps the 12-45 ms call whole; only step 8 sliced **Fix at merge: loader-a** |
| C-077 | Loader switch name / guard | 023 §9.4: `[PagedLots] OwnLoader=0` + guard detour on `0xC70320` | 023 §9.10: `[PagedLots] LoaderA=0`, `BudgetMs=3`, no guard detour (gap 6) **Fix at merge: loader-a** |
| C-078 | Build order | 023 §9.7: "go ... after the §6 timers" | loader A built (branch) before any timer run **Fix at merge: loader-a** |
| C-079 | `PostLoad` site | docs/index.md line 27 (main and branch): `ScriptProxy.PostLoad` "in `0xD80BC0`" | 023 §1 step 8, V-023-4 corrected, V-023-14: runs in `0xD7FE80`; `0xD80BC0` only moves state 0->1 **Fix at merge: index line 27 (loader-a)** |
| C-080 | Step 8 timing in docs/019 | docs/019 §T row D1->D2 (line 136): vtable `+0x24` does "begin, create, bind, post-load, end" | 023 §1: gameplay init (`PostLoad`) is next simulate pass, not in the call **Fixed 2026-11-26, 4978c2e** |
| C-081 | Per-lot stall | docs/019 I-019-9: 20-100 ms per ordinary lot | 023 §4: 20-80 ms (middle 45) **Fixed 2026-11-26, 4978c2e** |
| C-082 | `lot+0x75` meaning | 023 §9.10.1 I-023-14: "lot+0x75 means lot has a script group" [inferred] | docs/020 row 4 / V-020-4: writers `0xC6E3E0` / `0xC71A90` [verified] (same writers `0xC6E46D`/`0xC71B58`) **Fix at merge: loader-a** |
| C-083 | Page manager MB | docs/019 §H (lines 109, 220): page manager +10-30 MB in budget B | 025 §5: with store becomes about +3-7; docs/019 line 63 says store takes 1-30 MB out but B formula unchanged **Fixed 2026-11-26, 4978c2e** |
| C-084 | Store MB moved | 025 §0: 1-30 MB, up to ~55; §1 row: 2-25, up to ~55 | 025 §5: 1-26 (up to ~52) at 4096 m, 2-30 (up to ~56) at 8192 m; queue 3-27 / 54 **Fixed 2026-11-26, 4978c2e** |
| C-085 | Channel cost per page | 025 §0, §4.1, I-025-2: 30-60 us ordinary, 0.3-0.5 ms per 1 MB, 2-3.5 GB/s | 025 §9.1 A0: 17 us, 0.12 ms, 9-10 GB/s (echo); 025 §9.2 (branch) real round trip: 145 KB 251-371 us in 3 calls, 1.1 MB 1.7-1.8 ms in 6 calls (~15x A0) **Fixed 2026-11-26, 4978c2e** |
| C-086 | Round trip | 025 V-025-4 / §0: 6-14 us [measured s3] | 025 §9.1: 16.6 us median for 116 KB **Fixed 2026-11-26, 4978c2e** |
| C-087 | Patches before gate | 025 §6.1: nothing installs a hook or patch before `Armed` | 025 §9.2 gap 3: `atlas.cpp`, `world8192.cpp` patch in `DllMain` **Fix at merge: oop-plugin** **Fixed 2026-11-26: oop-plugin merged with the patch registry (docs/031 §11.1)** |
| C-088 | Gate order / timing | 025 §6.1: D1..D7 in order; D6 at script load before world load; D2 10 s | 025 §9.2: order D1,D2,D3,D7,D4,D5,D6; D6 waits up to 600 s **Fix at merge: oop-plugin** **Fixed 2026-11-26: oop-plugin merged, arm on the sim thread with D8 (docs/025 §9.4, docs/031 §11.1)** |
| C-089 | Protocol ops | 025 §4.3: ops 0-6 | 025 §9.2: ops 0-8 (`LiveIds` 7, `Drain` 8) **Fix at merge: oop-plugin** **Fixed 2026-11-26: docs/025 §4.3 lists ops 0-8 as built (0.3.9)** |
| C-090 | Off-thread pre-parse | 023 §2 row 4: script read cannot leave sim thread | 023 §9.1: it can, on s3 `[MonoThread]` second script thread (different design premise, both in main) **Fixed 2026-11-26, 4978c2e** |
| C-091 | §9.6 reader row | 023 §9.6 risk row: W2 "field copies only" (shown corrected inline) | 023 §9.8.1: constructors, formatters, delegate lookups, 25 stream calls **No change: correction already inline (checked 2026-11-26)** |
| C-092 | doc number 028 | Atlas main `docs/028-ea-hide-fog-mechanisms.md` (claims C-028-1..5) | branch `feature/caw-roads-b7-1126:docs/028-caw-roads-b7.md` (claims V-028-1..4, I-028-1..3); rings branch already renumbered its 028 to 029 (commit 794cb01), b7 did not **Fix at merge: caw-roads-b7** **Fixed 2026-11-26: the branch doc is 032 (claims V-032 / I-032), merged as `032-caw-roads-b7.md`** |
| C-093 | W8192 self-check count | 026 §0, §5 "210 checks"; 029 §5 "W8192 210 / 210" | 026 §7#9 "w8192 163 of 163"; 028b7 §3 "w8192 self-check 212 checks" **Fixed 2026-11-26, 4978c2e** |
| C-094 | IP cloud effect for rings | 028 §0, §3: does not scale to rings, needs Island Paradise, keep ours | 029 §1 `[Rings] EdgeClouds=1`: places that effect at up to 48 points along D1/D0 border, SKIP without IP **Fix at merge: rings-fog** |
| C-095 | where v4 paint lives | 027 rule 10: "v4 paint only in region / block files written by CAW edit-in-game" | 026 §1, §3.3: v4 only above 65,536 tiles (> 4096 m); docs/022 regions are 2048 m (16,384 tiles) so never v4; 028b7 §3: CAW writes v4 whenever > 65,536 tiles (no edit-in-game needed) **Fixed 2026-11-26, 4978c2e** |
| C-096 | s3 361 method | 361 §8 bullet 2: "No address, no decompiled method was read new for this doc" | 361 §6.4, §6.5, §8 bullets 3-4: capstone of `0x996B90`, `0x7CFC00`, `0x76D120` etc. and decompile reads **Not an Atlas main doc fix: s3 doc** |
| C-097 | EA SimDescriptionId source | 361 §7 Q2: "EA writes the same field with a random value" | 361 §2.2, §6.4 item 2: clock-and-counter code from `0x7CFC00`, not a random draw **Not an Atlas main doc fix: s3 doc** |
| C-098 | S1 condition count | 361 §0: "passed with five conditions" | 361 §6.5 item 5 adds C6 (six) **Not an Atlas main doc fix: s3 doc** |
| C-099 | world above 4096 m exists | s3 362 §6: "no world above 4096 m exists to run it on yet" | Atlas 026 §9.3: `AtlasStrip_8192.world` built (161,800,602 bytes), thin 8192 m worlds of docs/014/017 (not loaded) **Not an Atlas main doc fix: s3 doc** |
| C-100 | portal pos / origin offsets tag | s3 362 §6: portal `+0x50/+0x54`, origin WM `+0xB4/+0xB8` [inferred, not re-read] | Atlas 026 §2.1: same offsets [verified] **Not an Atlas main doc fix: s3 doc** |
| C-101 | claim id prefix vs tag | 026 I-026-3, I-026-4 ids say inferred | 026 §8 tag "verified (rule review)" **Not an Atlas main doc fix: naming only, no doc wrong** |
| C-102 | large-world loads allowed | memory "no large-world tests yet; no 4096 m loads" until purpose-built world | 026 §6 jobs 2-4 (8192 m loads), 028b7 `world-8192-b7` written as ready to run **Not an Atlas main doc fix: policy, not a doc** |

## 7. Stale statements (superseded by later findings)

| id | statement | where | superseded by |
| --- | --- | --- | --- |
| S-001 | game loader handling of paint tiles larger than 16 unread | 005 §3 note, §8.6 | 008 §2.2 option T: loader accepts 16 x 16 only (`0xC239EE`, verified s3 320) |
| S-002 | whether a copied CAW folder runs | 005 §6, §8.6 | 009 V-009-1, 005 §11 |
| S-003 | 4096 m create / save / reopen, I-002-2 | 005 §8.1 | 009 V-009-2, V-009-3 (paint part still open, see gaps) |
| S-004 | height rescale rule for sources with different max heights inferred | 005 §7.2 | 004 §3.7 / index line: height = sample x scale verified; max height at WTXT `+18` (rescale rule applied in stitcher) |
| S-005 | 14-bit chunk in planner node; 8192 blocker 3; I-006-2 first limit | 006 row 5, §4, I-006-2; 008 §0 | 010 §1 (portal record) **Fixed 2026-11-26, 4978c2e** |
| S-006 | camera clamp routine not found | 006 row 12, §5.2; 008 §5 | 021 §8, C-021-11 **Fixed 2026-11-26, 4978c2e** |
| S-007 | which list of 0x9063660E is which | 006 §5.7 | 004 §3.7 (five lists + road types; seventh loop inferred) |
| S-008 | physics root: hook at `0x682337` vs data write | 006 row 2, §5.9 | 008 §2.1 data write; built and read back 0x46000000 in game (014) |
| S-009 | null terrain-cell callers unknown | 006 §5.4 | 008 §5 (14 of 18 no null test) and 017 §2 (cell table filled only by its records); caller safety still open |
| S-010 | calling conventions of four native entries; `0xC6F520` to memory stream | 007 §14.3, §11 B1 static | 016 (conventions, `ret` sizes); 020 (package writer of `0xACBF50`, stream context `0x7D76F0`) |
| S-011 | managed second-run load events, group formatter | 007 §14.2 | 016: world-load events `0xC6D1AF` / `0xC6D36F` do not fire at page-in; Sims need our token |
| S-012 | imposter rebuild at save for paged lot | 007 §4, §14.4 | 021: rebuild gate `0xAD9730` copies unchanged lots; block `World.RegenImposter` and `lot+0xBA` while paged |
| S-013 | paged lot looks unchanged far away (imposter) inferred | 007 §4 | 021 S1 holds (`0xAD9F80`, choice per frame `0xAEB2E0`) |
| S-014 | P0 census: clean cut share, page size, inbound holders, shared owned records | 007 §3, §11 B3, §14.5, kill 1; 011 M3; 012 C0, kill 3 | 013 (go with static token; 64-92% fresh, Bridgeport played 43%, 76% without Sim objects) |
| S-015 | pinned lots 10-15 per town | 012 §4 | 013 §6 (16 / 19 / 29 candidates; add role venues, drop `WorldBuilderDataObject`) |
| S-016 | docs/007 verdict table, P7 later, B5 offline writer | 007 §0, §11 | 011 §5 (P7, B5 dropped), 012 §4 (bake replaces B5) **Fixed 2026-11-26, 4978c2e** |
| S-017 | B3 option choice (a)/(b)/(c) | 008 §1 B3, §2.3 | 010 §0 (seven reader hooks); built 026 |
| S-018 | vanilla refuses unknown paint version (I-008-2) | 008 §2.2 | 010 §6, V-010-8 (version byte must be >= 4) |
| S-019 | second paint reader `0xC23CB0` unread | 008 §7, 010 §6 | 026 (site `0xC23F4A`, version branch); 015 P8 **Fixed 2026-11-26, 4978c2e** |
| S-020 | generator version-4 paint writer open | 008 §8 | 026 §9.3 strip world `AtlasStrip_8192.world` carries a v4 map (dry-run only) |
| S-021 | B6 memory table / P5-P6 notes | 008 §3, §4 | 011 §3.2, then 012 §3 |
| S-022 | EA road counts far below 65,535 inferred | 008 §2.4 | 004 §3.7 measured: largest list 720 |
| S-023 | paint header check / flag byte users (P1 items) | 008 §4 P1 | 010 §6, §1.2 |
| S-024 | rebuild formula self-test J1 | 010 §5 J1 | 026 self-check 163 of 163 (~587,000 cases) |
| S-025 | installed CAW fails like the copy (I-009-2) | 009 §6, I-009-2 | 009 §6 "Repaired 2026-11-26": Install Dir, ExePath fixed; Locale `en_US` kept, start with `-l:en-US` |
| S-026 | imposter / unnamed-core cap S1, C-011-2 | 011 §0, §3 | 011 M1 note, 012 §0 (s3 docs/344 §9) |
| S-027 | 8192 content budget, C-011-7 | 011 §0, §3.2 | 012 §0, §3 (Rodney overrule) |
| S-028 | R1 allow-list as 4096 reserve, C-011-6, open 4 | 011 §0, §5, §7.4 | 012 §3.3 (R1 drops out; only R-d) |
| S-029 | paint layer count of real worlds | 011 §7.2 | 018 (46 layers stitched; Riverview not checked) |
| S-030 | C0, C1s, T0 open | 012 §5 phase 0 | 013, 016, 015 |
| S-031 | O10 render-only paint, O9 window, C-012-6 | 012 §2, §7 | 015 §0 (O10 dead; O9 becomes tile pager) **Fixed 2026-11-26, 4978c2e** |
| S-032 | heights window O12 / R-b reader count unknown | 012 §2 O12 | 015 §0 (8 raw-pointer sites, ~12 hook sites, reserve) |
| S-033 | I-014-1 "world with no lots never gets the message" | 014 §3.1, §4 | 017 §3, V-017-5 (cause open as I-017-3) |
| S-034 | I-014-2 null cell from paint maps at 2048 | 014 §3.2, §4 | 017 §2.2, V-017-1/2 |
| S-035 | 014 §5 items 1-2 (who sizes cell table; senders of the two messages) | 014 §5 | 017 §2, §3 |
| S-036 | "Sizing code `0xC2DA80` fills every entry" | 014 §3.2 | 017 §2.1: version 7 only |
| S-037 | I-015-3 optimizer copy stays from world init | 015 §6 | 015 §7 / s3 docs/360 §2-3 **Fixed 2026-11-26, 4978c2e** |
| S-038 | 015 §4 optimizer gate `0xC84C04` and readers unread | 015 §4, §5.3 | 015 §7.1 (s3 docs/360 §2) |
| S-039 | P8: whether save posts reload every time unread | 015 §1.2 | 015 §7.2 (s3 docs/360 §2) |
| S-040 | 016 §8 items 1-7 (stream context, `a3`, script ctx position, `lot+0x75`, host `+0x128`, id generator, lock) | 016 §8 | 020 §2 (static answers; I-020-3/4 remain) |
| S-041 | 016 §3 host `+0x128` "not identified" | 016 §3 | 020 §2.5 |
| S-042 | I-013-1 static list resolvable (one class verified) | 013 §9 | 016 §2, V-016-9 (fishing read-only still inferred) **Fixed 2026-11-26, 4978c2e** |
| S-043 | docs/007 finding 6 (`Lot` path out of page) | 013 §3 | 013 V-013-3 **Fixed 2026-11-26, 4978c2e** |
| S-044 | 017 §2.4 "version 11 header refused" (026 gap 10) | 017 §2.4 note | 026 §9.1 table 262: v11 decoded, gaps 10-11 closed |
| S-045 | V-019-1 one function joins paint index | 019 §2.2, §9 | 026 §3.2 **Fixed 2026-11-26, 4978c2e** |
| S-046 | I-019-3 live floating origin not feasible; (c) dropped | 019 §1.1, §0, §T.4, §6 | 022 §8 (sliding-window live rebase) **Fixed 2026-11-26, 4978c2e** |
| S-047 | I-019-4 lot shell shows stored imposter without objects | 019 §9 | 021 §2, §9 (verified statically; look stays C-021-1) |
| S-048 | 019 §8.2 S1 open | 019 §7, §8 | 021 (S1 holds) |
| S-049 | 019 §8.4 camera clamp not found | 019 §1.2, §8.4 | 021 §8 **Fixed 2026-11-26, 4978c2e** |
| S-050 | 019 §T.3 map view imposter mode, 2,400 imposters | 019 §T.3 | 021 §6, §9 **Fixed 2026-11-26, 4978c2e** |
| S-051 | 019 §T.3 fog readers not traced; "one write" inferred | 019 §T.3 | 021 §7 (16 floats, verified statically) |
| S-052 | 019 §3 `AllowImpostorUnload` dead | 019 §3 | 021 §5 **Fixed 2026-11-26, 4978c2e** |
| S-053 | I-019-8 220-499 MB per cluster; whole-square near rings | 019 §9, §T.1 note | 023 §5 (128 m cells, 137-308 MB) **Fixed 2026-11-26, 4978c2e** |
| S-054 | I-019-9 20-100 ms per lot | 019 §9, §T.2 | 023 §4 estimate 20-80 / 95-455 ms (still inferred) **Fixed 2026-11-26, 4978c2e** |
| S-055 | 019 §8 Q1, Q7 open | 019 §8.1, §8.7 | 019 §4.3, §H; 022 §6 (Q7 freeze) |
| S-056 | 019 §4.3 "no-mod load moves Sim back to main world / EA return run" | 019 §4.3 para | 019 §4.3 last para + 022 §6 (Sim stays live in region `.nhd`, home copy held) |
| S-057 | 019 §8.11 Q6, Q7 for Rodney | 019 §8.11 | 022 (Q6 storage/run modes, Q7 freeze) |
| S-058 | 020 §3 routing refuses every lot | 020 §3 | 020 §9 |
| S-059 | 023 §6 slot `+8` one arg | 023 §6 | 020 §10 **Fixed 2026-11-26, 4978c2e** |
| S-060 | 018 §6 "one generator item ~30 min + one load job" (uniform type map) | 018 §4, §6 | 017 §2.5 built `--uniform-grid` (job not run) |
| S-061 | 017 §4.2 "4096/8192 jobs crash until §2.4 in generator" | 017 §4.2 | 026 §9 `--grow-paint`/`--strip` built (not loaded) |
| S-062 | stall 0.15-0.6 s / 0.15-0.65 s | §8.4 total, §8.7.4, index 022 line | §8.7.7 (0.05-0.25), §8.7.8 (0.05-0.24) |
| S-063 | managed walk 100-400 ms | §8.4, §8.7.4 | §8.7.7 item 7 |
| S-064 | about 394 vector fields | §1 fact 10, V-022-6 | fact 10a |
| S-065 | one-thread slide inside sync call; lock before hand-over | §8.7.3, I-022-24, §8.2 plans row | §8.8.1, I-022-27 |
| S-066 | scene quadtree static, rebuild pass | §8.2, §8.7.2, §8.7.4, index | §8.7.8 item 5 |
| S-067 | render copy by message | §8.7.4, index | §8.7.7 item 4 |
| S-068 | invalidate every footprint cache | §8.7.7 item 2 | §8.7.8 item 4 (marked in text) |
| S-069 | motion matrix in 0x260 body | §8.7.7 item 1, §8.2 steering row | §8.7.8 item 3 |
| S-070 | camera at service `+0x8C` | V-022-36 | §8.7.8 item 6 |
| S-071 | finished-route container "to be located (RB-2)" | §8.7.5 row 2 | §8.7.7 item 2 |
| S-072 | lot detail geometry "read in RB-2"; per-lot routing "S by RB-1 scan list" | §8.7.5 last rows | §8.7.7 items 2, 5 |
| S-073 | RB-0 open list items 1-6 | §8.7.6 | §8.7.7, §8.7.8 |
| S-074 | "Still open after RB-1" 1-7 | §8.7.7 tail | §8.7.8 (open after RB-2) |
| S-075 | KC8 transform store / chunk refs | §10 #8 | §8.7 (not triggered) |
| S-076 | hold table (frozen park, bills "checked") | §6.3 step 4 | §11.2 (row 1 pump guard; row 11 no member count) |
| S-077 | U1 | §6.3 | §11.1 rows 6, 10 (U1 out, U1b) |
| S-078 | hold ends "just before the merge" | §6.3 step 6 original | §11.2 fetch form (before home save of fetch departure) |
| S-079 | fallback ladder steps 2/3 | §6.5 | §11.1, §11.2 (not triggered) |
| S-080 | "alarm manager not read" | §11.1 row 8 | §11.2 M1-M4 |
| S-081 | F0 item 5 + F0b "not done" | §11.1 verdict | §11.2 (F0b); row 3 (item 5 not needed) |
| S-082 | fact 7 "no rescue at plain load" [inferred, F0 item 5] | §1 fact 7 | §11.1 row 3 |
| S-083 | open lists H1 ~25, H2 160, H3 ~75, H5 | §11.2 rows 4, 9, 10, 12, verdict | §11.3 (all closed statically) |
| S-084 | I-022-2 | §13 | §11.1 (corrected) |
| S-085 | I-022-3 | §13 | §11.2 (narrowed) |
| S-086 | I-022-16 | §13 | §8.7.8 item 4 (verified) |
| S-087 | I-022-23 (75 fields, 160 sites) | §13 | §11.3 (closed statically) |
| S-088 | FZ-1 = static census | §9 | §11.3 build list; [FZ] §11.4 built |
| S-089 | F0, RB-0, RB-1s, F0b phases | §0, §9, §11 | §11.1, §8.7, §8.7.7, §11.2-11.3 (done) |
| S-090 | index 022 line: 11 KC, claims V-022-1..12 / I-022-1..11, H1-H5 open, RB-0 followers | docs/index.md | §10, §13, §11.3, §8.7.7-8.8 |
| S-091 | "[layout to settle with the installer]", Q-E | §3.1, §12 | docs/027 §2.2 (Apex side); blocks location still open |
| S-092 | main world `<set>_r00_00.world` | main §3.1 tree | docs/027 rule 8; [RF] §3.1 `<Set>.world` |
| S-093 | MR-1 / MR-3 not built; split blocked on paint header | main §9, §3.4 | [RF] §5.3 |
| S-094 | docs/019 "(c) floating origin dropped", §1.1 not feasible | docs/index.md 019 line | docs/019 §1.1 correction, 022 §8 **Fixed 2026-11-26, 4978c2e** |
| S-095 | s3 docs/48 "static scene tree" | s3 docs/48 | 022 §8.7.8 item 5 |
| S-096 | H3 update-task stamp S; NRaas stand-down scope | §11.3 | [FZ] §11.4 |
| S-097 | `PostLoad` runs in `0xD80BC0` | docs/index.md line 27; original 023 step 8 | 023 §9.8.2, V-023-14 |
| S-098 | V-023-4 (old form) | 023 §7 | V-023-14 (§9.8.5) |
| S-099 | Open item 2: main thread takes `lot+0xD0`? | 023 §8.2 | §9.8.4 (yes, `0xAB2910`) |
| S-100 | §9.3 footprints/portals "[inferred where]" | 023 §9.3 | §9.8.3 |
| S-101 | Kill criterion 3 (`FieldInfo.SetValue` hash/lock) | 023 §9.7 | closed §9.8.1 for native setter (managed `ChangeType` not followed) |
| S-102 | Kill criterion 5 (third of pages custom formatter) | 023 §9.7 | replaced by page-out count, §9.8.1 |
| S-103 | §9.6 "Parked proxies: second static check" | 023 §9.6 | §9.8.2 |
| S-104 | state fall-through "from the decompile" | 023 §9.8.2 | §9.10 hook table `0xD80F3D/0xD810F1/0xD811EB` [verified] (branch) |
| S-105 | host teardown and save walks over pending list not read | 023 §9.8.2 | §9.10 (`0xD781D0` frees all), §9.10.1 (save never reads list) (branch) |
| S-106 | §9.10 gap 4 (save meets state 4) | 023 §9.10 | §9.10.1 + save bracket built (branch) |
| S-107 | §9.2 A2/A4 "taken off / handed back to pending structures" | 023 §9.2 table | §9.2 note + §9.8.2: state value in node |
| S-108 | §6 "Add to the `in` command" (timers to build) | 023 §6, §0 Next | built on main `6d7e0c8`; not run |
| S-109 | 023 header/index "no code" | 023 line 3, index | loader A built (branch), timers built (main) |
| S-110 | V-025-3 / §3.1: channel not upstream, no PR; §0 "PR-A built in fork, not upstream" | 025 §0, §3.1, §10 | 025 §7 note, docs/027: Apex PRs #157 / #158 open |
| S-111 | I-025-2 transport figures | 025 §0, §4.1 | 025 §9.1 A0 (and §9.2 real round trip) |
| S-112 | K1 untested | 025 §9 | passed §9.1 |
| S-113 | 025 header / index "no run, no code" | 025 line 16, index line 28 | §9.1 A0 bench ran; §9.2 A4 built (branch) |
| S-114 | A3/A2 (PR-A, PR-B) as future packages | 025 §9 table | PR #157 / #158 open; A4 built against #158 (branch) |
| S-115 | mod's R7 stub keeps 14 bits, needs same rebuild (30 min, not built) | Atlas 026 §4, §7#5; 027 rule 14 "atlas stands down" | s3 362 §6 (branch, unmerged, not run): PfFullChunk rebuild in PortalFlagRefs |
| S-116 | CAW side (paint v4, `0x10ABF334`, size list) not built, 3-5 h | 026 §7#6 | 028b7 §3 (branch): B7 DLL built, offline PASS, not run |
| S-117 | self-check "w8192 163 of 163" | 026 §7#9 | 026 §0/§5 (210), 028b7 (212) **Fixed 2026-11-26, 4978c2e** |
| S-118 | no world with waypoint above chunk 16,383; nothing writes v4; v11 header undecoded; mergeBlend refuses >65,536 | 026 §7#2, #3, #10, #11 | 026 §9 (struck in doc) |
| S-119 | 0.2.0: stubs save only integer regs; short read gives index `0xFFFFFFFF` | 026 §10 | 0.2.1 RouteSafe, read-fail exits (§2.1, §2.2) |
| S-120 | hooks installed only when graph > 16,384 chunks | Atlas docs/010 §3 | 026 §2.1 (installed at start) |
| S-121 | neither loader branches on version; index joined in one place | docs/010 §6; docs/019 V-019-1; docs/006 row 3 | 026 §3.2 |
| S-122 | V-025-3 "no upstream PR" | Atlas docs/025 | 027 §3 (PR #157, #158 open) |
| S-123 | "[layout to settle with the installer]" | Atlas docs/022 §3.1 | 027 rule 11 (Apex side only; EA subfolders still unknown) |
| S-124 | `World_SetUnchartedLot` as possible camera complement | 028 §3 | 029 §1: not used (radius never shrinks, discovery hands lot over) |
| S-125 | N1 row 3: move left-behind Sim home at switch via EA travel return | s3 361 §2.4 table | 361 §2.4 Q7 update: nothing written, no return run |
| S-126 | "Not settled (S3, Q7)"; S3 "the 'not' is inferred" | 361 §2.4 | 361 §6.5 (verified), Q7 closed |
| S-127 | F0 "still open: alarm hold census (F0b)" | 361 §2.4 F0 result | 361 F0b result (parking + fetch remain RG-3) |
| S-128 | F0b "holes, each a list still to close" | 361 F0b | 361 "Holes closed" H1-H5 |
| S-129 | relationship decay hold "design open, F0b" | 361 §6.5 item 3 | 361 F0b: skip pairs like boarding-school (Relationship.cs:1170) |
| S-130 | bills "[inferred household level, not read]" | 361 §6.5 item 3 table | 361 F0b: no hold needed [verified Mailbox.cs:2570] |
| S-131 | kill 9 fallback "household crosses together" | 361 §6.3 #9, §2.4 | 361 §6.5 / F0: not triggered for Q7 design |
| S-132 | open: native step Destroy -> Dispose | 361 §6.4 open | 361 §6.5 item 5 (C6) |
| S-133 | MakeUniqueId: one urnstone query per Sim | 361 §6.4 item 4 | 361 §6.5 item 6 (twice per Sim; 0 with docs/359 detour) |
| S-134 | evict line 3 "census list from S1" as closed list | 361 §1.3 | 361 §6.4 C5 weak-reference gate |
| S-135 | Q1, Q6, Q7 open | 361 §7 | closed by Rodney 2026-11-26 |
| S-136 | docs/359 §8 item 7, docs/51 I-628-8 open | s3 docs/359, docs/51 | s3 362 §1.3 (on merge) |
