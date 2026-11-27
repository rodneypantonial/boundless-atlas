# 058. Lots across page and region seams (2026-11-27)

**Status (2026-11-27, branch `bugfix/lot-seam-1127`): G-661, G-662, G-663 and the lot-only option C built, offline
self-checks pass, no game run (§6); G-666 and the footprint audit lines built the same day (§7); game jobs specified
(§8).** G-664 and G-665 stay open.

Rodney (2026-11-27): what happens today to a lot that straddles a page or region seam, and what is the best way to
handle it? Static pass only: code reads of main `91f004e` (0.3.19) and lot counts from world files. No build, no
game or CAW run. EA 1.69 is out of scope. Houseboat lots crossing seams are covered by the houseboat doc (docs/057),
not here. Tags: [verified] = read in our code or counted in a file; [inferred] = follows from that, not yet confirmed
by a run; [community] = player knowledge, not read in the exe.

## 0. Verdict

- **The lot is already the page unit.** No pager keys a lot by a grid tile. Lot pages (P1, born-paged, far
  description, OOP store) are keyed by lot id. The terrain, height and paint pagers fetch every tile a read box
  touches, so the terrain under a lot is never split wrongly. Long-route tiles split a lot's routing per 32 m chunk and
  join it again through seam links. That is correct by design. [verified, §1]
- **Region seams (2048 m files) cannot hold a straddling lot.** `split` and `window merge` refuse such a lot, `stitch`
  drops lots in the seam band, stock CAW cannot place a lot outside its 2048 m square, and `window cut` freezes lots
  that cross the window edge. [verified, §1]
- **The risk is at 256 m cells, in the window slide.** 23-29% of EA lots cross a 256 m line (§2). Three checks test
  a single point where they should test the footprint:
  - the one-way slide test in `rebase.cpp` keys a lot by its origin (G-661);
  - the script R-9 pre-page uses the origin or the centre (G-662);
  - `world-empty --strip` uses the corner (G-663).

  The R-9 native gate tests all four corners and refuses. So today's result is a refusal, never a torn lot, except
  in the one-way slide without R-9 (G-661). [verified code; consequence inferred]
- **Pick:** keep (A) at region seams, which is already built, and make the lot the unit everywhere else: a lot
  belongs to every cell its footprint touches and pages as a whole. This is option (C) with the group limited to the
  lot, not to terrain. Reject (B) and (D) (§3). The work is to close G-661, G-662, G-663 and G-666: about 1.5 h with
  self-checks, plus one game job later.

## 1. Where our code assigns, pages, shifts or keys a lot by a grid

"Point" is what decides ownership. "Straddler" is what happens to a lot whose footprint crosses the grid line.
Native paths are under `native/atlas/`, managed paths under `mods/atlas/src/`.

| # | Site | Grid, key | Point | Straddler | Tag |
|---|---|---|---|---|---|
| 1 | R-9 strip gate, `rebase-strip.inl:201-207`, `:229-240` | region = cols x 256 m, `i = x / 256` | four corners of the int bounds `+0x154..+0x160` | live lot of any scope: refused `r9-lot-in-leaving-strip`; paged shell (`g_r9Shell`) leaves with the step | verified |
| 2 | R-9 grid shape, `rebase-strip.inl:228` (F16, G-637) | cols x 256 m on both axes | grid | `cols != rows` refused `r9-grid-not-square` before any plan | verified |
| 3 | one-way slide, `rebase.cpp:161`, `:793` | window box, whole 32 m chunks | lot origin `+0x190/+0x198` only (corners are moved, not tested) | origin inside but footprint in the dropped column: counted as not dropped, slides whole, part ends outside the window. Only R-9 (row 1) catches it, and only with `g_stripBuild && oneWay && g_ttActive` | verified code, consequence inferred (G-661) |
| 4 | R-7/R-8 terrain cells, `rebase-tt.inl:119`, `:241` | 256 m cells, `sx = dx / 256` | each cell | terrain moves in whole cells, the lot as one rigid shift: consistent inside the window | verified |
| 5 | routing rotate, `rebase.cpp:250`, `:619`, `:691` | 32 m chunks | each chunk | split per chunk; unsafe dropped refs refused `seam-refs-unsafe` | verified |
| 6 | window restore, `rebase-wr.inl:125`, `:286`, `:465` | whole 256 m cells, slot -> region map | shift | lots load from the save after H1 in the window frame (`:46`), no grid ownership; non-cell shift refused `wr-shift-not-cells` | verified |
| 7 | script R-9 pre-page `LeavingLots`, `Rebase.cs:350` | window strip | origin or centre | a lot with only a corner in the strip is not paged first, so row 1 refuses the slide (safe, blocks streaming). One page per step (`:359`, `leaving-strip-lots-over-pager`) | verified (G-662) |
| 8 | script entered slot, `Rebase.cs:389-390` | window slot | origin | may be classed "elsewhere"; logged only, page-in deferred | verified |
| 9 | terrain tile pager, `terrainpager.cpp:414`, `:206`, `:215-217` | 64 x 64 vertex tiles, key `tz<<16\|tx` | each vertex read | read box fetches every tile it touches: never split | verified |
| 10 | height pager, `heightpager.cpp:81`, `:153-154` | bands of 64 rows (band 336) | rows asked for, +-4 | band grows to cover the read: never split | verified |
| 11 | paint pager, `paintpager.cpp:298`, `:481`, `:573` | 16 m tiles, key `tz*tw+tx` | reader's rectangle (P1-P3), one point (P4) | every tile in the rectangle fetched | verified |
| 12 | rings, `rings.cpp:207`, `:226`; `Rings.cs:250-251` | 512 m squares (`SquareM` 64..4096) | lot centre | whole lot takes the centre's square, shown or hidden as one; household, selected and unknown-scope lots exempt (`Rings.cs:207-216`) | verified |
| 13 | P1 page-out, `PagedLots.cs:548`, `:570`; `pagedlots.cpp:832` | none, lot id | lot id; every object's `LotCurrent` | no grid; an object owned by another lot refuses the page | verified |
| 14 | P1 distance `Dist`, `PagedLots.cs:584-588` | none | `lot.Position` (origin) | not a seam, but a 64 m lot's far edge can be up to ~90 m nearer than measured (G-666) | verified code, origin = corner inferred |
| 15 | born-paged, `Born.cs:200`, `:249`, `:337` | none, lot id | lot | whole lot; page-in gated by `HouseholdRefusal`, `HurryReason` | verified |
| 16 | far descriptions, `fardesc.cpp:225`; `FarDesc.cs:747`, `:903`, `:1243` | none: save GUID, group id, household id | relationship graph | n/a | verified |
| 17 | OOP lot pages, `oop.cpp:387` | none, lot id / generation | lot | n/a | verified |
| 18 | long-route tiles, `longroute.cpp:92`, `:282`; `atlas-oop/longroute.inl:75`, `:360` | 512 m = 16 x 16 chunks, `LrKey(tx,tz)`, `floorf(v / 512)` | each routing chunk; start and goal points | a lot's waypoints are split per chunk, and refs leaving a tile go to the seam link table: correct by design. Slot off the 16-chunk grid refused | verified |
| 19 | portal rebuild, `world8192.cpp:62` | 32 m chunks | each portal's own position | per portal, no lot split | verified |
| 20 | seam bands, `tools/seam-band.ts:32`, `:38`, `:77` | 32 m chunks, `REACH = 2` | routing chunk | no lots | verified |
| 21 | long-route cut, `tools/lr-cut.ts:84-87`, `:220` | 512 m tiles, `floor(x/16)` | chunk, ref | no lot concept (row 18) | verified |
| 22 | `split`, `tools/world-regions.ts:68`, `:322-331` | `GRID_M` 2048, `floor((x0+E)/g)` | min corner of the rotated footprint box, max corner checked | throws `lot "X" ... crosses a seam`, the split refuses; touching allowed within 1e-3 m | verified |
| 23 | `check` / `repair`, `world-regions.ts:497`, `:509`, `:606` | region square | every lot point (2 m step) | lot leaving the square closes the region; blend stops before a lot | verified |
| 24 | `window cut`, `tools/world-window.ts:236-244` | 4096 m window on the 2048 m grid | footprint box | inside: carried, home region kept; crossing the window edge: frozen, kept home, box recorded | verified |
| 25 | `window merge`, `world-window.ts:320-330` | `lotRegion(b, G)` | as row 22 | seam crossing refused; overlap with a frozen lot refused | verified |
| 26 | `stitch`, `tools/world-stitch.ts:259-272` | 2 x 2 quadrants of S | source world | cannot cross by construction; lot in the blend band `drop-seam` | verified |
| 27 | `world-empty check --strip`, `tools/world-empty.ts:136` | 32 m chunk | lot corner | footprint ignored (check tool only) | verified (G-663) |
| 28 | `strip-pack.ts:51-55`, `world-pack.ts` | cell keys `(z<<16)\|x`; resource keys | cells; lot key | no lot ownership | verified |
| 29 | stock CAW edit, docs/047 §3 row 2 | 2048 m square | lot bounds test `0x1023EDD0` | lot cannot leave the square | verified docs/002 |
| 30 | in-game Edit Town | world-file lot plots | plot | the player places onto plots from the world file and cannot draw a new rectangle [community]; docs/022 §3.3 plans a veto hook, game site not located | community (G-664) |

The sibling worktrees `ba-window-restore-1127` and `ba-caw-window-1127` change no lot ownership (pond and sea
warnings in `world-empty.ts`, a `seam-band.ts` CLI guard). [verified]

Household rule at the seam: a straddling household, active, selected or unknown-scope lot is never paged. Row 1
refuses any live lot. Row 7 goes through `PagedLots.Refusal` (`PagedLots.cs:518-545`: active lot, household home,
household property, Sims on the lot, unknown-scope walks). Row 12 exempts these lots. [verified]

## 2. Lots that already straddle (counts only)

A lot is a rectangle from its corner `(x, z)`, rotation and size (`parseLot` / `lotPoints`, `world-stitch.ts:108`,
`:235`). Counted with the rotated footprint box, so the counts are an upper bound (a box can cross where the turned
rectangle does not). Largest box side 90.5 m (a 64 m lot turned 45 degrees), so at 256 m or more a lot touches at most
2 cells per axis.

| World (lots) | 64 m | 256 m | 512 m | 1024 m | 2048 m |
|---|---:|---:|---:|---:|---:|
| Sunset Valley (92) | 80 | 21 | 10 | 7 | 0 |
| Bridgeport (82) | 69 | 23 | 6 | 1 | 0 |
| Isla Paradiso (109 read, 10 records unread) | 92 | 28 | 12 | 4 | 0 |
| Great Sunset Valley (169) | 148 | 48 | 19 | 8 | 0 |
| Isla Paradiso Bridges (101) | 80 | 25 | 11 | 4 | 0 |
| Setra (131) | 108 | 37 | 19 | 12 | 0 |
| **Stitched 4096, docs/004 §3.6 `lots.csv` (461 kept)** | 386 | **132** (9 touch 4 cells) | 61 | 36 | **0** |
| AtlasP0thin / thinG / thinU, 2048-8192 (92 each, Sunset Valley's lots) | 80 | 21 | 10 | 7 | 0 |
| AtlasCawFlat_4096, AtlasStrip_8192 (4) | 4 | 3 | 3 | 0 | 0 |
| AtlasP0_*, AtlasCawStitched_4096, CAW Stitched4096, Riverview_Lite (0) | - | - | - | - | - |

- Region seams (2048 m): 0 everywhere. The stitch dropped 2 of 463 lots in the seam band. [verified]
- 256 m cells (R-9 strip lines): 23-29% of EA lots cross one. [verified count]
- Single-point miss of row 7: on the stitched set, 47 of 461 lots touch a 256 m column (x axis only) that neither
  their origin nor their centre is in. [verified count]
- Lots per 256 m strip of the stitched set: median 40 (x) and 27 (z), max 114. Row 7 pages one lot per step, so in
  a built-up area the pager limit refuses more slides than straddling does. Born-paged shells leave with the step.
  [verified count; consequence inferred]

The counting script is a scratch file outside the repo. It uses `loadWorld` and the same box as `lotBox`.

## 3. Options

Costs are wall-clock for Claude with agents.

| Option | What it takes | Cost | Verdict |
|---|---|---|---|
| (A) refuse straddlers | Region seams: already built (rows 22, 24-26, 29). Add a live CAW veto in window mode at the lot bounds test `0x1023EDD0` so the creator is refused at placement, not at merge (G-665). The in-game Edit Town hook is needed only if players can draw lot rectangles (G-664). At 256 m: would refuse 23-29% of EA lots and every stitched world | CAW veto 2-3 h + 1 CAW job; Edit Town static check 1 h (hook 2-3 h only if G-664 says yes) | **keep at region seams**; reject at page grids |
| (B) centre tile owns, pinned when straddling | Centre key in rows 3, 7 and 14 plus a pin flag | ~1 h | reject: pins 132 of 461 stitched lots, and every slide whose strip line crosses one refuses. Streaming is then blocked where lots are. The centre stays right for single-point displays (row 12) |
| (C) tile groups | Full form: terrain cells grouped through straddling lots and paged, shifted and saved as one. The R-9 strip is then no longer whole columns, so R9Plan, the type map and blend moves, the slot map in the sidecar and R-7/R-8 need a rewrite. **Lot-only form**: the group is the lot. It belongs to every cell its footprint touches and pages as one, while terrain keeps its uniform cells. This is what rows 1 and 13 already do | full: 6-10 h + game jobs; lot-only: ~1.5 h (G-661, G-662, G-663, G-666) | **pick the lot-only form** |
| (D) variable or non-square tiles | Change everything listed below | 2-3 days of agent work plus a CAW and game test round per format change | reject: high cost, and no lot needs it |

What assumes a uniform square grid, for (D):
- R-9 `r9-grid-not-square` (F16, `rebase-strip.inl:228`) and `R9InLeaving` `x / 256` (`:203`);
- R-7/R-8 `sx = dx / 256` (`rebase-tt.inl:119`);
- window restore `wr-shift-not-cells`, slot map `256 i - S0` (`rebase-wr.inl:125`), sidecar `grid: [cols, rows]`
  (`:162`);
- terrain pager key `tz<<16|tx`, `x / kAoTileSide` (`terrainpager.cpp:206`, `:414`; `atlas_oop.h:124`);
- paint `x >> 4` (`paintpager.cpp:298`);
- rings `floorf(v / SquareM)` (`rings.cpp:207`);
- long-route `LrKey(tx, tz)`, `floorf(v / 512)`, 16-chunk slots (`atlas-oop/longroute.inl:75`, `:360`;
  `longroute.cpp:92`);
- seam band and `lr-cut` square refusals (`seam-band.ts:38`, `lr-cut.ts:178-179`);
- `split` needs `g % 256 == 0`, `S % g == 0`, N x N (`world-regions.ts:357-366`);
- `loadWorld` refuses a non-square world (`world-stitch.ts:126`);
- region files `S === G` (`world-window.ts:180`, `strip-pack.ts:48`), window format `gridM` / `windowM` and the
  `W/16`, `W/256` loops;
- cell keys `(z<<16)|x` as u16 metres (`strip-pack.ts:51-55`).

Far-description keys are not spatial (row 16), so (D) leaves them alone.

## 4. The fix list (lot-only C)

1. Row 3, G-661: in the one-way test, count a lot as dropped when any of its four int-bound corners (`+0x154..+0x160`,
   as R-9 reads them) is in the dropped column, so it is paged out first or the slide refuses
   (`dropped-column-occupied`). Add a self-check with a lot whose origin stays inside the window.
2. Row 7, G-662: `LeavingLots` uses the same four corners as row 1. A lot the native gate would refuse is then
   paged first, or refused in script with a clear reason.
3. Row 27, G-663: `world-empty check --strip` tests the lot's chunks from its footprint box.
4. Row 14, G-666: `Dist` measures to the nearest point of the lot rectangle, not to the origin.
5. G-664 / G-665 only if authoring in block or window mode becomes a real path.

The household rule is unchanged: every path above still runs through `PagedLots.Refusal` or the R-9 live-lot refusal.

## 5. Inferences

| id | claim | how to confirm |
|---|---|---|
| I-058-1 | a lot sliding with its footprint partly in the dropped column ends partly outside the window with no terrain or routing under that part | self-check of the fixed test; one-way slide job with R-9 off over a straddler |
| I-058-2 | `lot.Position` / `+0x190` is the lot corner (the stitch reading, 367 of 463 lots flat, `world-stitch.ts:233`), not the centre | read `Lot.GetCenterPosition` against `Position` in the decompile, or log both on one lot |
| I-058-3 | players cannot create or resize lot rectangles in Edit Town | static read of the Edit Town lot-placement path (G-664) |
| I-058-4 | the one-page-per-step limit refuses more slides than straddling does | count R-9 refusal reasons in a slide job |
| I-058-5 | `lot.Corners` (script) are the float bounds `+0x134..+0x150`, and the integer bounds `+0x154..+0x160` are a whole-metre rounding of them, so the script box (floor of the minimum, ceiling of the maximum) holds the native box and the script pages or refuses every lot the native gate refuses (maybe a few more at fractional edges) | §8 job `atlas-lotseam-r9-cells-sv`: native `inside the corner box N/N`, script box holds the native int bounds for the listed ids |
| I-058-6 | the script window box `RebaseNative.Window(0..3)` and the native R-9 cell grid (cols x 256 m from 0) mark the same leaving strip | §8 job `atlas-lotseam-r9-cells-sv`: native `leaving N (window), N (R-9 cells)`, and the script leaving count = N |
| I-058-7 | the world lot (`WM+0xB0`) is not in the lot vector `WM+0x9C..+0xA0` that the R-9 gate reads (if it is, its four corners would refuse every R-9 slide `r9-lot-in-leaving-strip`) | §8 job 1: the audit line field `world lot not listed` |

## 6. Build (2026-11-27, branch `bugfix/lot-seam-1127`, offline only)

| Part | What changed | Switch | Check |
|---|---|---|---|
| G-661 | `LotCornerAny` (`rebase.cpp`, after `Slots`): the four corners of the integer bounds `+0x154..+0x160` (x1, z1 exclusive). R-9 `R9Gate` (`rebase-strip.inl`) and the one-way dropped-column test in `Precheck` share it. A lot counts as dropped when its origin or any corner is in the window and leaves it, once per lot (one unit). Only refusals change (`dropped-column-occupied`), nothing is paged or written | none: always on (refusals only, inside `[Rebase] Enable=1`) | `SelfCheckLotFoot`: 10 checks (origin stays and two corners leave, all staying, last metre `x1 - 1`, touching the line, four window-edge cases where one named corner alone leaves, a z step, a round trip); R-9: 2 checks (a lot over the strip line counts once and refuses; touching from the kept side stays) |
| G-662 | `mods/atlas/src/LotFootprint.cs` (pure: `IntBox`, `Leaving`, `Cells`). `Rebase.LeavingLots` with LotCells=1 also takes a lot whose footprint corner leaves (box from `lot.Corners`, I-058-5), pages it out as one unit through P1 or refuses with the reason; logs how many leaving lots cross a 256 m line | `[Rebase] LotCells=0` (script reads `RebaseNative.Window(9)`) | `tools/selftest/lotseam`: 18 checks, the same one-way cases as `SelfCheckLotFoot`, the G-662 miss (origin and centre stay, a corner leaves), int box rounding (a 45 degree lot), cells (one, two, four, touching, negative) |
| option C, lot-only | a lot belongs to every 256 m cell its footprint touches (`LotFootprint.Cells`) and pages, shifts and saves as one unit: P1 pages the whole lot, the slide shifts it rigidly, the page is the lot's own record. Household rule: with LotCells=1 a lot a `Scope.HouseholdExempt` Sim (household, selected, unknown scope) stands on or lives on refuses before P1's `Refusal` (which also refuses it); a throw refuses (unknown scope). The native half never pages a lot, so it needs no `HhExempt` | `[Rebase] LotCells=0` | as G-662; the household guard needs game types (game half) |
| G-663 | `tools/world-empty.ts` `lotRules`: a lot counts as above chunk 16,383 by the highest chunk its rotated footprint box (`lotBox`) touches; in `--thin` / `--strip` a lot over a 2048 m region seam fails (`lotRegion`, the split's rule) | none (check tool) | `--self-check`: 8 asserts (footprint above 16,383, low lot, the same lot over the seam, touching allowed, over x 2048, a 45 degree lot with its corner inside, rotations pi and pi/2) |

G-666 was left out of this first build and built in §7 behind its own P1 switch `[PagedLots] LotRect`.

Mutations, each caught (then reverted):

| Mutation | Native (`SelfCheckLotFoot`) | Script (`lotseam`) | `world-empty` |
|---|---|---|---|
| origin-only test back (footprint not tested) | 7 checks fail | one-point `Leaving`: 3 fail | corner chunk: footprint-above assert fails |
| one corner dropped (x1, z1) | 1 fails (low z edge, corner (x1, z1)) | 1 fails | far z edge dropped: footprint-above assert fails |
| straddling lot split (counted per side / per cell, seam check gone) | 2 fail (lots with both sides in the dropped column counted twice) | origin cell only: 3 fail | seam check gone: seam assert fails |

Self-test set on the branch (all pass): rebase 665 (653 before, + 12), p1 30, scene box 13, reader 13, physics 14,
config probe 15, ready 12, loader A 20, born 30, rings 41, w8192 218; native tests heights 96, long route 102, paint
24, predict 26, tiles 24; selftest fardesc 142 + store 35, freeze 444, lotseam 18 (new), park 65, predict 57, readable
9, ready 62, rebasewalk 27, savebracket 24, seedsims 54,572; stream reader 76; tool self-checks atlas-oop-install,
fx-message-scan, looks-pool, lot-census, lr-cut 31, seam-band 13, strip-compare, strip-pack, world-empty, world-objects,
world-pack, world-stitch (with regions and window), caw-b7, caw-run, caw-setup, region-chain. Native `/W4 /WX` clean;
the script mod builds.

Game half open: one LotCells=1 slide job over a straddling lot with R-9 on (I-058-5, I-058-6), and one one-way slide
job with R-9 off over a straddler (I-058-1, now expected to refuse `dropped-column-occupied`). Specified in §8.

## 7. Second build: G-666 and the footprint audit (2026-11-27, same branch, offline only)

| Part | What changed | Switch | Check |
|---|---|---|---|
| G-666 | `PagedLots.Dist` measures to the nearest point of the lot rectangle (`lot.Corners`, 0 inside, `LotFootprint.RectDist`; corners sorted by angle, so a crossed list still gives the rectangle). Born (camera near, nearest born lot, pick order) and Predict (queued targets) call the same function, so they get the same answer. No corners: the old `lot.Position` point. Native `Atlas.Native::LotRect` (P1 group) hands the switch to the script, read once | `[PagedLots] LotRect=0` | `lotseam`: 8 more checks (inside, beside an edge, off a corner, the closing edge 3 -> 0, crossed order, the 45 degree lot's centre and far corner, 2000 random points never farther than the corner) |
| household rule | the rectangle is never farther than its own corner `lot.Position` (checked on 2000 points), so every "nearer than FarM" refusal (household Sims, the camera, routing Sims, `HurryReason`) only gets stricter. No cap, skip or page is added | as above | as above |
| I-058-5 / I-058-6 audit | native: one `lot footprint native:` line per one-way run (real or check), before the UH and R-9 gates: leaving lots by the window test and by the R-9 cell test, how many the old origin-only test misses (G-661), how many have integer bounds inside the whole-metre box of their float corners `+0x134..+0x150`, whether the world lot (`WM+0xB0`) is in the lot list and in the R-9 strip, and the first 3 lots (id, int bounds, corner box). Script (LotCells=1): one `lot footprint script:` line per slide attempt (step and window epoch): leaving lots, corner-only ones, lots over a 256 m line, the first 3 (id, script box). The two lines join by lot id | the native line has no switch (one log line per run); the script line needs LotCells=1 | native: 2 checks (counts, misses 1, inside 1/2, examples, world lot left out; an empty run) |
| G-661 world lot | the footprint half of the one-way test skips the world lot (`WM+0xB0`): its bounds span the world, so it would refuse every one-way slide. Its origin test stays as before. The R-9 gate is unchanged; the audit line tells whether R-9 lists the world lot (open question) | none | native: 1 check |

Self-checks: rebase 668 (665 + 3), lotseam 26 (18 + 8); the full set passes again, the P1 internal call count is
now 25 (was 24).

Mutations, each caught (then reverted):

| Mutation | Caught by |
|---|---|
| `RectDist` back to the corner point (origin-only) | lotseam: 6 checks fail |
| one corner dropped (closing edge 3 -> 0 not tested) | lotseam: 1 fails |
| corners not sorted (a crossed list split into diagonals) | lotseam: 1 fails |
| world-lot exclusion removed | rebase: 1 fails |
| audit containment tests z only (one bound pair dropped) | rebase: 1 fails |
| audit counts every leaving lot as an origin miss | rebase: 1 fails |

**Merger note:** P1 now registers 25 internal calls. The s3 queues that pin
`paged lots: probe on \(Probe=1, FarM=250\), 24 internal calls registered` (32 regexes) need 25, or `\d+`. New log
lines: `atlas:rebase LotCells=%d (...)` at rebase boot, `paged lots: LotRect=%d (...)` at P1 boot.

## 8. Game jobs (queue spec for the 0.3.20 wave)

Both run on Sunset Valley (`Baseline-SV`) as dry runs (`rebase slidecheck`, oneWay = 2: lists, gates and precheck,
nothing written, no lot paged). Step `0 512` (north, two terrain cells) is picked from the world file
(`Sunset Valley.world`, lot boxes as in §2, window `[0, 2048)`): 4 leaving lots, 1 of them corner-only (MountainPond
at 809, 1498, turned 0.35 rad: origin and centre stay, a corner leaves), 2 over a 256 m line. The other steps of
256 m or 512 m have no corner-only lot. The counts are from the world file; the save may differ [inferred], so the
regexes take any count and the verdict compares the two lines.

Pins (asi path and sha256, mod set, ts3native build, agent package) are the 0.3.20 wave's; `<...>` marks them.

```json
{
  "note": "docs/058 §8 lot seam jobs (boundless-atlas bugfix/lot-seam-1127): footprint audit, G-661 / G-662, I-058-1 / I-058-5 / I-058-6",
  "jobs": [
    {
      "id": "atlas-lotseam-r9-cells-sv",
      "note": "[est 12 min] R-9 on, [Rebase] LotCells=1: script and native footprint lines for step 0 512; dry run",
      "save": "Baseline-SV", "timeoutMin": 30, "scriptErrorsMax": 0, "rewind": false, "noiseCheck": false,
      "ini": { "Rewind.Park": 1 },
      "extraAsi": {
        "asi": "<0.3.20 atlas.asi>", "sha256": "<sha256>",
        "ini": {
          "WorldSize.PhysicsRootM": 0, "PagedLots.Probe": 1, "PagedLots.LotRect": 0,
          "Rebase.Enable": 1, "Rebase.SliceMs": 8, "Rebase.FallbackMs": 200, "Rebase.Verbose": 0, "Rebase.InferredSlots": 0,
          "Rebase.GridKeys": 1, "Rebase.CellKeys": 1, "Rebase.TerrainSlide": 1, "Rebase.StripBuild": 1, "Rebase.LotCells": 1
        },
        "logRequire": {
          "^atlas:rebase self-check: PASS \\(\\d+ checks, 0 failed\\)$": 1,
          "^atlas:rebase LotCells=1 ": 1,
          "^atlas:rebase R-8: TerrainSlide=1 ": 1,
          "^atlas:rebase lot footprint script: leaving [1-9]\\d*, corner-only \\d+, over a 256 m line \\d+; first 3: 0x[0-9A-F]{16} \\[": 1,
          "^atlas:rebase lot footprint native: leaving ([1-9]\\d*) \\(window\\), \\1 \\(R-9 cells\\), origin test misses \\d+, int bounds inside the corner box (\\d+)/\\2; ": 1,
          "^atlas:rebase hub: RESULT CHECKED rebase slidecheck 0 512: native code -\\d+ \\(refused\\)": 1
        },
        "logForbid": {
          "^atlas:rebase MISMATCH ": 0, "^atlas:rebase (FAULT|ERROR|DAMAGED) ": 0, "^atlas:rebase (hub: )?RESULT FAIL ": 0,
          "^atlas:rebase (SKIP|off) ": 0, "^atlas:rebase RESULT (PASS slide|CHECKED slide step)": 0,
          "^atlas:rebase hub: R-9 leaving strip: lot 0x[0-9A-F]{16} paged out": 0
        }
      },
      "run": { "repro": "atlas-lotseam-check-sv" },
      "expect": "native line: window count = R-9 cell count (I-058-6) and every leaving lot's int bounds inside its corner box (I-058-5, native half); script line: leaving = the native window count, corner-only >= 1 (the G-662 miss, MountainPond expected), the first 3 ids match the native ones and each script box holds the native int bounds (I-058-5, script half; read by the verdict). The native refusal is expected (R-9 sources absent or a live lot in the strip). Note the world lot field (open question)."
    },
    {
      "id": "atlas-lotseam-oneway-sv",
      "note": "[est 12 min] R-9 off (TerrainSlide=0, StripBuild=0): one-way dry run 0 512 over the same lots; expect dropped-column-occupied",
      "save": "Baseline-SV", "timeoutMin": 30, "scriptErrorsMax": 0, "rewind": false, "noiseCheck": false,
      "ini": { "Rewind.Park": 1 },
      "extraAsi": {
        "asi": "<0.3.20 atlas.asi>", "sha256": "<sha256>",
        "ini": {
          "WorldSize.PhysicsRootM": 0, "PagedLots.Probe": 1, "PagedLots.LotRect": 0,
          "Rebase.Enable": 1, "Rebase.SliceMs": 8, "Rebase.FallbackMs": 200, "Rebase.Verbose": 0, "Rebase.InferredSlots": 0,
          "Rebase.GridKeys": 1, "Rebase.CellKeys": 1, "Rebase.TerrainSlide": 0, "Rebase.StripBuild": 0, "Rebase.LotCells": 0
        },
        "logRequire": {
          "^atlas:rebase self-check: PASS \\(\\d+ checks, 0 failed\\)$": 1,
          "^atlas:rebase LotCells=0 ": 1,
          "^atlas:rebase R-8: TerrainSlide=0 ": 1,
          "^atlas:rebase lot footprint native: leaving [1-9]\\d* \\(window\\), 0 \\(R-9 cells, R-8 off\\), origin test misses [1-9]\\d*, int bounds inside the corner box (\\d+)/\\1; ": 1,
          "^atlas:rebase precheck slide: dropped column items [1-9]\\d*, ": 1,
          "^atlas:rebase RESULT REFUSED dropped-column-occupied: ": 1,
          "^atlas:rebase hub: RESULT CHECKED rebase slidecheck 0 512: native code -9 \\(refused\\)": 1
        },
        "logForbid": {
          "^atlas:rebase MISMATCH ": 0, "^atlas:rebase (FAULT|ERROR|DAMAGED) ": 0, "^atlas:rebase (hub: )?RESULT FAIL ": 0,
          "^atlas:rebase (SKIP|off) ": 0, "^atlas:rebase RESULT (PASS slide|CHECKED slide step)": 0,
          "^atlas:rebase lot footprint script: ": 0
        }
      },
      "run": { "repro": "atlas-lotseam-check-sv" },
      "expect": "I-058-1 closed the safe way: the lot whose origin stays (origin test misses >= 1, MountainPond expected) counts as dropped, so the one-way slide refuses dropped-column-occupied (native code -9) before any write; no script footprint line (LotCells=0, R-9 off)."
    }
  ]
}
```

Repro `atlas-lotseam-check-sv` (one for both jobs, written by the merger in the `atlas-rebase-r8-check-sv` shape): wait
for `Atlas.AtlasNative.Groups` rebase and p1 ready, `Atlas.RebaseNative.Version` > 0, then `Atlas.Rebase.Start`
`["rebase slidecheck 0 512"]` until `Atlas.Rebase.State` done with that command (every 2 s, at most 300 s). Camera
and household as the save has them; the jobs page nothing, so the household rule is not exercised beyond the hub
refusals. A household-scope Sim in the dropped column makes the hub refuse before the lot pass, so job 1 has no
script line: VOID, rerun with the household away from the north 512 m (the verdict reads the hub reason).

Verdict reads beyond the regexes: in job 1 the script leaving count equals the native window count, and for each of
the first 3 ids the script box `[x0 z0 x1 z1]` holds the native `int [...]` (script x0 <= native x0, z0 <= z0,
x1 >= x1, z1 >= z1). If both hold, I-058-5 and I-058-6 are verified for Sunset Valley. G-666 has no game job here:
one later P1 `inspect` arm with `LotRect=1` against `LotRect=0` (per-lot `dist` values drop, refusals only grow).
