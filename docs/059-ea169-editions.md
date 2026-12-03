# 059. One atlas.asi for Steam 1.67 and EA app 1.69 (2026-11-27)

Built on the EA laptop, branch `feature/atlas-ea169-port-1127`, offline self-checks only. **No game run.** This doc wires
the docs/034 site map into every Atlas native feature.

Tags: **[verified]** means read in the images or counted by a self-check named here. **[inferred]** means not proven yet.

## 1. Model

There is one `atlas.asi`. It reads the edition at run time from the exe's PE header (`sites.cpp`, `atlas_sites.h`):

| Edition | Link stamp | SizeOfImage | `AtlasAddr(steam)` | Shapes | Gates |
|---|---|---|---|---|---|
| Steam 1.67 | `0x52DEC247` | `0xE5A000` | the address unchanged | `memcmp` at the address | not run |
| EA app 1.69.47 | `0x6707155C` | `0xEB5000` or `0xEB7000` | `kAtlasEa169` row, 0 if none | relocating compare (§2) | before each install |
| anything else | - | - | the address unchanged | `memcmp` | not run; every feature stands down at its own stamp check, as before |

- **Sources keep Steam addresses.** Named constants are `#define kX ATLAS_A(0x...)`. Inline sites are wrapped in
  `ATLAS_A(...)`. Shape tables keep their Steam bytes, and every table consumer maps `.a` at use.
- **No game pointers at static init.** Call targets and other derived pointers are set at install, not by static
  initialisers. Examples: rings stub globals, w8192 call pointers, `g_planLocked`, the height pager's site and target
  arrays, oop's pointers, and the window-restore and sea callees.
- **Restores use live bytes on EA.** Code that writes expected bytes back (rollback, restore) writes the live bytes
  that matched (`AtlasShapeLive`), never the Steam bytes: scene box, rings SaveGuard, w8192 tables, rebase window
  restore and the G-610 quiet site.
- **Exe name.** Rings also registers on EA, where the exe is `TS3.exe`, not `TS3W.exe`.

## 2. EA shape compare

On EA, `AtlasShapeCmp(steamSite, off, steamBytes, n)` compares at `AtlasAddr(steamSite) + off`. A byte position
matches when one of these holds:

- the bytes are equal;
- a 4-byte window whose Steam value is a table address holds that address's EA value;
- the dword is a rel32 after `E8`, `E9` or `0F 8x`, and its Steam target maps to the live target;
- it is a trailing partial rel32 after `E8` / `E9`: the shape ends inside the operand, so only the opcode is compared.

A Steam table address left unchanged in EA code counts as different, even when the bytes are equal. No EA bytes are
in the sources: only Steam shapes plus the table.

## 3. Operand rows

`sites-ea169-operands.json` holds 8 rows that `tools/ea169-sites.ts` adds to the header. Each one is an operand inside
a shape that is not a site of its own. Each EA value is the operand at the same offset in the verified EA shape, read
from the decrypted image (how 2):

| Steam | EA | Where |
|---|---|---|
| `0x10795A8` | `0x10C3F48` | scene box movss at `0xEC9D23` |
| `0xD78130` | `0xD783A0` | loader A bind shapes `0xD7EE2B` / `0xD7F82C` (rel32) |
| `0xFD7C84` | `0x1021EBC` | GameClock pause set / clear push; the data under both addresses has the same layout |
| `0x92E0C0` | `0x92E690` | UH shape `0x91BC0A` (rel32) |
| `0xF95158` | `0xFDF158` | gap sweep `0x686EDA` (import slot) |
| `0x44C470` | `0x44C5D0` | gap sweep `0x8CEABC` (rel32) |
| `0x6E4920` | `0x6E56E0` | R-9 strip `0x6E84C0` (rel32 jmp) |
| `0x11CB864` | `0x12258E4` | window restore `0xC6B032` |

The table has 437 map rows plus these 8, so 445 rows; main 8101c3c added the world-tree layer vtable (`0x10641B0` -> `0x10AEAA8`, `worldlots.h`), so 446.

## 4. Gates and the EA offline result

On EA, each install, boot step or sub-switch runs `AtlasGate<X>()` right after its edition check. A gate passes only
when:

- every site of its tag resolves;
- every shape it checks matches;
- every inferred (how 4) site it names sits inside a passing shape.

A gate that passes logs `atlas: <feature> on EA 1.69: sites a/b, shapes c/d matched`. A gate that fails logs
`atlas: <feature> stands down on EA 1.69: <site|shape> 0x... <reason>`, and the feature stands down.

`rundll32 atlas.asi,AtlasSelfCheckEa169 [path]` runs every gate against the decrypted image
`game-copy/ea/TS3-1.69.47.exe` [verified]. Result: **24/24 gates pass, inferred sites covered 9/9** (2026-12-03: 0/0, the 9 rows are verified now, docs/034 §8).

| Gate | Feature line | Sites | Shapes |
|---|---|---|---|
| PhysicsRoot | physics root | 2 | 1 |
| SceneBox | scene box | 1 | 3 |
| ConfigProbe | config probe | 1 | 1 |
| Icalls | internal calls (every group; a stand-down refuses all) | 2 | 0 |
| PagedLots | paged lots | 38 | 0 |
| LoaderA | loader A | 12 | 11 |
| Born | born (runs only with `BornPaged=1`) | 6 | 1 |
| W8192 | w8192 | 31 | 13 |
| Rings | rings | 24 | 13 |
| Rebase | rebase | 282 | 92 |
| RebaseP3 | rebase P3 (load hook, R-7) | 0 | 1 + R-7 |
| RebaseUh | rebase UH | 0 | 34 |
| RebaseGaps | rebase gap sweep | 0 | 25 |
| RebaseStrip | rebase R-9 strip | 0 | 12 |
| RebaseWr | rebase window restore | 0 | 23 |
| RebaseSea | rebase sea | 14 | 7 |
| Oop | oop | 2 | 0 |
| PhysRebuild | physics rebuild | 25 | 21 |
| Terrain | terrain pager | 9 | 5 |
| Paint | paint pager | 9 | 9 |
| Height | height pager | 33 | 19 |
| LongRoute | long route | 7 | 1 |
| Houseboat | houseboat | 3 | 1 |

Freeze, seed Sims, far descriptions and the reader have no sites of their own. They check the edition only and depend
on the Icalls gate.

## 5. Log lines and regex cases

`tools/ea169-port-check.ts --self-check` holds every regex with cases that must and must not match:

- `^atlas: edition (Steam 1\.67|EA 1\.69), sites (\d+)/(\d+) matched$`: a new start line, right after the version
  line. Steam prints `sites 446/446`.
- `^atlas: edition unknown \(link stamp 0x[0-9A-F]{8}, image size 0x[0-9A-F]{8}\), every feature stands down$`
- `^atlas: (.+) on EA 1\.69: sites (\d+)/(\d+), shapes (\d+)/(\d+) matched$`
- `^atlas: (.+?) stands down on EA 1\.69: (shape|site) 0x[0-9A-F]{8} .+$` (forbid this in EA smokes)
- `^atlas:icalls (\S+) SKIP internal calls stood down on EA 1\.69: (\d+) internal calls not registered$` (forbid)
- `^scene box: SKIP movss shape differs on EA 1\.69$` (forbid)
- offline: `^ea169 offline check: (\d+)/(\d+) gates pass, inferred sites covered (\d+)/(\d+)$`,
  `^ea169 offline check: (PASS|FAIL) \(...\)$`, `^ea169 offline check: SKIP no EA 1\.69 image`, and
  `^sites self-check: (PASS|FAIL) \(...\)$`

## 6. Checks (2026-11-27, this laptop)

Rebased onto main `184c776` (with G-684 and the world-tree lot walk `8101c3c`). Main brought one new game address,
the layer vtable of `worldlots.h`, now `ATLAS_A(0x010641B0)` with its EA row (port-check against `184c776`: 0 lost, 0 new); its D6 wait, log write and script-call lines need no site. Every count below equals main's own build.

Build: `/W4 /WX` clean, page core `0x8185382E`. Asi sha256
`e860c0f1b1503be97214f05698ef1abf95d50b56c43af4df50c500f3390e2405`; `atlas.package` (build-mod.ts, sources as main)
pkg=6ca205e2, sha256 `886052ac42edd9abee3bf01bbb1fca2185eea252ceb958ce2cab97ad56167a6c`. The build stamps `__DATE__` / `__TIME__`, so a
rebuild gives another hash.

**rundll32**, every Steam count unchanged:

| Check | Result |
|---|---|
| P1 | 32 (main 728198b, 8101c3c) |
| physics | 14 |
| loader A | 20 |
| born | 30 |
| reader | 13 |
| rings | 41 |
| rebase | 707 (main 8101c3c, 2b4786b) |
| W8192 | 218 |
| ready | 12 |
| scene box | 13 |
| config probe | 17 (main c72ae70) |
| oop D2 | 11 |
| oop D6 (main 0.3.21) | 7 |
| houseboat | 15 |
| sites (new) | 30 |
| EA offline (new) | 35 (24 gates, with the offline-only `RebaseGrid` gate: G map shapes 5/5; 8/8 runtime self-checks on EA, §10) |

The EA offline check prints a SKIP line, not a failure, when the image is missing.

**node**:

| Check | Result |
|---|---|
| fardesc | 142 |
| freeze | 206 (same count on the base tree) |
| houseboat | 95 |
| lotseam | 26 |
| park | 65 |
| predict | 57 |
| ready | 115 (main 0.3.21) |
| rebasewalk | 27 |
| savebracket | 24 |
| seedsims | 54572 |
| `ea169-sites --self-check` | 453 (446 rows + 7) |
| `ea169-port-check --self-check` | 33 |

The lanes also ran:

| Check | Result |
|---|---|
| test-tiles | 24 |
| test-paint | 24 |
| test-heights | 96 |
| test-longroute | 102 |
| test-predict | 26 |
| houseboat mutations | 36/36 |
| fardesc `store.cmd` | 35 |

**Steam proof** [verified]:

- `node tools/ea169-port-check.ts` against `e9282c0`: every game-address literal of the pre-port code is still there,
  at least as often, and no new address literal appears outside the table. So every Steam constant kept its value.
- `AtlasSelfCheckSites` checks that `AtlasAddr` returns every row's address unchanged on Steam and on unknown hosts,
  and that `AtlasShapeCmp` is `memcmp` there.

## 7. Found on the way: kShapeGrid rows (fixed on main `f431eb2`)

The first two rows of rebase `kShapeGrid` were wrong in the source, not in the map:

| Row | Label | Bytes it names are at |
|---|---|---|
| `0x66F8E4` | shoreline anchor | `0x66F8E2` |
| `0x66F8F0` | shoreline key | `0x66F8ED` |

The rows sat 2 and 3 bytes past the bytes they name [verified in the Steam image], so the G-map shape was 3/5 and
`[Rebase] GridKeys` turned off with `off: shape`. Main `f431eb2` moved the anchor row to `0x66F8E2` and kept `0x66F8F0`
with the 10 bytes of the loop head (`39 48 10 72 07 8B E8 8B 40 04`). The edition table follows: row `0x66F8E2` ->
EA `0x670DE2` (was `0x66F8E4` / `0x670DE4`), row `0x66F8F0` -> EA `0x670DF0` unchanged. The 24 bytes from Steam
`0x66F8E0` and EA `0x670DE0` are equal [verified, both images]. The grid shapes stay out of the P3 gate (GridKeys keeps
its own count); the offline check runs them as gate `RebaseGrid`: shapes 5/5 on the EA image.

## 8. EA smokes (main session; Bin state `apex`, EA laptop, no big CC)

Every smoke reads back these lines:

- the version line, then `atlas: edition EA 1.69, sites 446/446 matched`;
- no `stands down on EA 1.69` line;
- no `SKIP not-steam-1.67` line from any feature;
- `atlas:icalls ... registered` for every group that is on.

| Family | Gate lines | What to read | Atlas jobs (s3, Steam-pinned today) |
|---|---|---|---|
| core (physics root, scene box, config probe, log) | physics root, scene box, config probe, internal calls | `physics root: ... read back`, `scene box: default 2048 m depth 6 -> ...`, `scene quadtree: root ...`, `config probe:` with `[Diag] ConfigProbe=1`, `atlas:log native on` | `atlas-p0-load-1126` (thin 2048 / 4096 / 8192 m), `atlas-main-smoke-1126`, `atlas-main-smoke-on-sv` |
| P1 / loader A / reader / born | paged lots, loader A, born | `paged lots: probe on ... 25 internal calls registered`, loader A binds, born start line (it still prints the Steam slot addresses as text) | `atlas-p1-probe-1126` (SV), `atlas-loader-a`, `atlas-stream-reader-1126` (SV), `atlas-ctor-rules-1126`, `atlas-born-paged-1126` |
| w8192 | w8192 | 6 + 7 sites installed with read-back, R-7 stand-down for ts3native PortalFlagRefs, counters, no `fallback` | `atlas-8192-patches-1126` (`atlas-8192-install-2048` first, then thinu-8192, -r7, strip-8192) |
| rings | rings | fog, imposter and save guard lines; save + reload (SaveGuard rollback is untested on EA) | `atlas-rings-fog-1126` |
| rebase (+ P3, UH, gaps, R-9, window restore, sea) | the 7 rebase lines | `rebase boot on (Enable=1, ...), version 13, shape 92/92, 11 internal calls registered`, each sub-switch's on line | `atlas-rebase-p1-1126`, `atlas-rebase-p3-1126`, `atlas-rebase-r7-1126`, `atlas-rebase-r8-check-sv`, `atlas-rebase-strip-build-1127` / `-compare-1127`, `atlas-rebase-terrain-slide-1127`, `atlas-window-restore-1127`, `atlas-lotseam-r9-cells-sv` / `-oneway-sv` |
| freeze / park / seed | none (edition only) | `atlas:freeze`, `atlas:seed` on lines, script groups ready | `atlas-frozen-sim-1126`, `atlas-frozen-park-1126`, `atlas-seed2-p3p4-1127`, `atlas-seed2-bake-1127` |
| oop / D2 | oop | `atlas:oop start ...`, D2 pass line | `atlas-oop-1126` |
| physics rebuild | physics rebuild | `[WorldSize] PhysicsRebuild=1` at the store gate | inside `atlas-oop-1126` (Oop=1) |
| stream pagers | terrain pager, paint pager, height pager | `atlas:tiles` / `atlas:paint` / `atlas:heights` on lines, no rollback or sentinel fault | `atlas-tile-pager-1126`, `atlas-tp-strip-8192`, `atlas-predict-1127` |
| long route | long route | `[LongRoute] Pack` / `Guard` on lines | none written (docs/046 §4.8) |
| far desc | none (edition only) | `atlas:fd` on, group 11 ready | `atlas-far-desc-1126` |
| houseboat | houseboat | `atlas:houseboat native 2 (...), 7 internal calls registered` | Isla Paradiso spec docs/057 §6.3 (queue not named) |

The EA laptop has no Steam worlds of these sizes or the 5 GB CC. Start with the core family on an EA base world, then
take each family's first job.

## 9. Claims, open points

- V-059-1 [verified]: every Atlas gate passes on the decrypted EA 1.69.47 image (24/24), and all 9 inferred rows sit
  inside passing shapes.
- V-059-2 [verified]: Steam constants are unchanged (port-check), and all 14 earlier rundll32 self-checks keep their
  counts.
- I-059-1 [inferred]: Atlas installs after the EA DRM stub has decrypted `.text` (docs/034 §3.5). If `.text` is still
  encrypted at that point, every gate stands down, which is safe. The first smoke shows which.
- I-059-2 [inferred]: the operand rows of §3 are right. Each one only lets an already-verified shape match.
- Not exercised on EA: hook bodies, stubs, the SaveGuard rollback and the w8192 rollback. These need the smokes.

## 10. Runtime self-checks on EA (2026-11-27, EA game on 7b6823c)

Found in an EA game: loader A stood down (`p1 self-check: FAIL loadA: byte shape compare`). With `[Rebase] Enable=1`
the rebase self-check failed 12 cases (`load hook: entry jmp written`, `load hook: pre ran once ...`, 10 x `r8 gate: ...`)
and then crashed the game: `C0000005 at atlas.asi+0x49556`, a read at 0.

Root cause [verified]: the runtime self-checks feed their own buffers, laid out as Steam, through code that maps
addresses per edition. Loader A passes a string literal to `Bytes()` (`AtlasShapeCmp`); on EA that address has no
table row, so the compare fails. The rebase load-hook case runs `EntryHook` on a fake entry, which on EA asks
`AtlasShapeLive` for the fake address. The r8 gate (`TtGate`) compares the Steam vtables of its fakes with
`ATLAS_A(...)`, the EA values, so it refuses, `g_tt` stays empty, and the R-8 round trip in `rebase-tt-check.inl` calls
`TtTables` on it. `atlas.asi+0x49556` is `TtTables` +0xC6 (map of the same tip; its .text is byte-identical to the
shipped asi). The eight "stack code refs" (`0x00C8035E` ... `0x00C82E6B`) are not EA frames: they are the Steam R-7 /
R-8 key-site addresses of `kR7` held on the stack of the self-check. Rebase did not stand down because it crashed
inside `SelfCheck()`, before its `SKIP self-check failed` branch; every runtime self-check does stand down on a FAIL
(G-684, `tools/selfcheck-standdown-check.ts`). The crash reproduces offline: the rebase self-check run with the edition
forced to EA killed rundll32 right after `r8 gate: no G`.

Fix: `AtlasSyntheticScope` (`atlas_sites.h`). While a runtime self-check runs, `AtlasEdition()` reads Steam 1.67 on
that thread only, so its fakes go through the Steam rules; other threads keep the real edition. The live EA paths stay
covered by the gates (24/24 offline). Scene box, P1, loader A, born, reader, rebase, rings and w8192 open the scope.
Steam is unchanged: the scope forces the edition it already has.

Offline guard: `AtlasSelfCheckEa169` runs those eight self-checks again with the edition forced to EA and fails on any
FAIL line (`runtime self-checks on EA 8/8 pass`). Without the scope it fails loader A and rebase and then crashes in
rebase, as the game did. Rebase runs last: its fakes leave a rings save block set (rebase `SetDamaged` sets block 5,
which rings clears at world load in a game), so rings after it would fail. In a game, rings installs before rebase.

Audit of the other runtime self-checks under forced EA: P1, born, reader, w8192, rings and scene box passed without the
scope too (no mapped address on their fake paths). Physics, houseboat, config probe, oop D2 / D6 and the pagers do not
run at install (rundll32 only).
