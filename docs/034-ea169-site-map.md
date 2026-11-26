# 034. EA app 1.69 site map for every Atlas native site (2026-11-26)

Static, tables only. **No game run, no code wired.** Atlas runs on Steam 1.67 only today: every feature SKIPs on any
other link stamp (`kHostStamp 0x52DEC247` / `kHostSize 0xE5A000` in world8192, pagedlots, rings, rebase, freeze, oop).
This doc maps each TS3W.exe address Atlas uses to the EA app 1.69.47 `TS3.exe` and says how sure each row is. The
editions rule (Steam 1.67 + EA 1.69) needs this before any Atlas feature can run on the EA laptop.

Tags: **[verified]** = read in a table or bytes named here; **[inferred]**. No decompiled code is quoted. The table holds
addresses and our own Steam shape bytes only (the bytes Atlas source already checks); no EA bytes.

## 0. Result

| | Rows |
|---|---|
| Sites (unique addresses, all branches, CAW excluded) | 149 |
| Verified (EA bytes equal the Atlas shape) | 4 |
| Verified by tool (ts3native EA table row + unique masked signature in the EA image) | 8 |
| Verified by tool, data ref (ts3native EA table row; the EA build of ts3native uses it live) | 10 |
| Inferred, both neighbour rows give the same delta | 49 |
| Inferred, nearest neighbour only (under 0x400 away) | 15 |
| Not found | 63 |

Per feature (verified / inferred / not found): w8192 4 / 5 / 13, p1 6 / 11 / 22, loader A 1 / 10 / 1, rings 3 / 7 / 11,
rebase 18 / 29 / 16, freeze 2 / 0 / 0, oop 2 / 0 / 0, atlas core 0 / 2 / 2 (an address used by several features counts once
for each).

Files: `native/atlas/sites-ea169.json` (every row: 1.67, 1.69, status, evidence, feature, label, Steam shape and where it
starts, predicted EA shape with rewritten operands, source file:line per branch) and `native/atlas/sites-ea169.h`
(`kAtlasEa169[]` = `{steam, ea, how}` sorted by Steam address, 0 = not found). Neither is included by any source yet.

## 1. What was mapped and with what

- **Sites** [verified]: every hex constant inside the Steam image (0x401000-0x125A000) in the code (comments stripped) of
  `native/atlas/*.cpp|.h|.inl` on main (17dde2d: atlas, world8192, pagedlots, loadera.inl, rings, freeze, rebase) and on
  `feature/oop-plugin-1126` (oop.cpp, pagecore.h, atlas_oop.h), `feature/rebase-p1-1126`, `feature/loader-a-1126`,
  `feature/rings-fog-1126`, `feature/frozen-sim-1126` (all read with `git show`). Dropped: `kHostSize 0xE5A000`, the mask
  `0xFFFFFF`, the resource group `0xF0B54D`. Kinds: patch and hook sites (W8192 R1-R7, paint / tag / saver sites, rings
  hooks, loader A shapes), shape-only checks (rebase's 48 `kShape` rows, rings' 13), call targets (P1's function list,
  `0xE82550` AddInternalCall), stub return immediates, data globals (`0x11EE514`, `0x11ECBC4`, `0x11D9128` ...) and
  vtables.
- **Steam shapes** [verified]: every shape Atlas checks was re-read from `game-copy/bin/TS3W.exe` of sims-3-modernization:
  all equal (W8192 shapes start `pre` bytes before the site, as the `Site` struct says).
- **EA 1.69 image**: not on this machine. `game-copy/ea/TS3.exe` and `TS3-eb7000.exe` are the on-disk EA app exe, `.text`
  entropy 8.00 (encrypted by the `.ooa` DRM stub, docs/230 of sims-3-modernization); the decrypted
  `probe-out/ts3-ea169-file.exe` lives on the EA laptop only. So no EA code was read here except the bytes ts3native ships.
- **EA tables used** (sims-3-modernization, committed, addresses only): `native/ts3native/ts3addr-ea169.h` (1491
  Steam -> EA pairs from `tools/port-run.ts` on the decrypted image, docs/232), `docs/data/sigmap-ea169.json` (masked
  signature status per ts3native site in that image), `native/ts3native/ts3bytes-ea169.h` (EA bytes at 543 ts3native hook
  windows).
- **Rules per row**: a Steam address that is a pair key takes its EA value (`verified-tool` when the signature was unique,
  `verified-tool-ref` for data rows); if the EA bytes pool covers the mapped shape and equals the predicted shape it is
  `verified-bytes`. Otherwise the pair rows just below and above (same section) give the delta: both equal =
  `inferred-bracketed`, else the row below if it is under 0x400 away = `inferred-nearest`, else not found (the note in the
  JSON names both neighbours and deltas, so a hand search starts from a two-candidate window).
- **Predicted EA shapes** [inferred]: the Steam shape with absolute operands (`A1`/`A3`/`68`/`B8+r`/`C7`/disp32) and rel32
  call / jump targets rewritten through the same map. Rows whose operand target is unmapped say so (`0x742A50` save hook
  -> `0x7692B0`, loader A binds `0xD7EE2B` / `0xD7F82C` -> `0xD78130`).
- **CAW** [inferred]: the B7 sites (`kCawSiteRva`, `kRootRva`, CAW exe `kSizeListRva`) are RVAs in CAW's own
  `Sims3Common.dll` (stamp `0x52334CBE`) and CAW exe (`0x52334955`). CAW is a separate download, one 1.0.5004 build for
  both game editions, so it needs no edition table. Not checked against a CAW installed next to an EA app game.

## 2. Risky rows

- **W8192 save format** [inferred risk, high]: header bound `0xC21A85`, saver tags `0xC22A9B` / `0xC22C54`, flag writes
  `0xC228DC` / `0xC22905`, readers `0xC23BD4` / `0xC23F4A` and their fail targets: all not found (no pair row within 0x8000:
  the row above, `0xC2A570`, is -0x1AB0 and 0x8AEB away; the one below, `0xC0FD60`, carries an odd +0x2B0F70). A wrong site here writes version-4 tags into
  world files; W8192 must stand down on EA until every one is byte-verified.
- **W8192 routing masks**: R2 `0x654E83` / R3 `0x655514` not found (delta changes from +0x12E0 to +0x12A0 inside that
  function); R1 / R4-R6 inferred bracketed; R7 `0x82A1D4` -> `0x828F74` verified (it sits in ts3native's PortalFlagRefs
  window `0x82A1CF` -> `0x828F6F`, so the same stand-down rule applies on EA).
- **Rings**: imposter show / free hooks (`0xAD9F80`, `0xAD9C00`, `0xAEB35A`), all four fog sites (`0xC12E7E` ..
  `0xC13386`) and the save callee `0x7692B0` not found; `save 0x742A50` and the slot `0x11601E0` are only nearest /
  bracketed. Rings needs a hand pass on the laptop.
- **P1 (paged lots)**: the stream and table helpers `0x7D3C30`-`0x7D71C0` (delta flips from -0x170 to -0x80 in that
  block), script save / load `0x94ED90`-`0x950240`, lot load / save / names `0xC6F520`-`0xC71740`, `0x4A8F70`, `0xAB5130`,
  and the vtables `0x1065268` / `0x1043F8C` not found. These are **call targets with no shape check**: a wrong inferred
  value crashes instead of skipping, so P1 may use only how 1-3 rows or rows given a prologue shape first.
- **Loader A**: 10 of 11 shapes sit in one block with a uniform +0x3C0 shift (`0xD7E62A` .. `0xD81FDC` pair rows), the
  strongest inference in the map; `0xD78153` (append) not found.
- **Rebase**: camera block (`0x96B489`, `0x96B4A2`, `0x96B551`, `0x971629`, `0x973B62`, `0xF20C20`), GameClock pause
  (`0x594300`-`0x594453`), AddRef / Release (`0x5044C0`, `0x692720`), `0x5A9583`, `0xABE43C`, vtables `0x1065268` /
  `0x1045CF8` not found. `.rdata` rows do not follow a linear shift (the pair `0x106E8A8` is a pooled float 0.25 that moved
  0x771C0 down), so vtables need a real match.
- **atlas core**: `PhysicsRoot` data `0xFEFBCC` (.rdata) and the scene setter `0x6E8340` not found; `kRootReader 0x682337`
  and `kSceneMgrPtr 0x11D1860` inferred.
- **Freeze, OOP**: only `0x11EE514` (script host) and `0xE82550` (AddInternalCall); both are ts3native EA rows in live use.

## 3. Finishing the map on the EA laptop

One run of the existing sims-3-modernization tool, about 10 minutes, no game start (the decrypted file is already there):

```
node -e "for (const s of require('<atlas>/native/atlas/sites-ea169.json').sites) console.log(s.steam, s.feature)" > atlas.addrs
node tools/exe-addr-map.ts --other probe-out/ts3-ea169-file.exe --addrs atlas.addrs --out out/exe-addr-map/atlas-ea169.csv --all
```

Then, per row: kind `exact` / `masked` = verified, `near` = check by hand, `missing` = Ghidra on the decrypted file
starting from the JSON note's two-delta window. For every mapped row read the EA bytes at `shapeStart` and compare with
`shapeEa169Predicted`; write the results back into the JSON (status `verified-bytes`, or the corrected address) and
regenerate the header. EA bytes stay on the laptop (`out/` is gitignored there); only addresses and statuses come back.

## 4. Design: each feature's gate picks its table by link stamp

Not built; the branches are being merged, so this is the shape for the change after the merge.

1. **One edition probe** in `atlas.cpp`, next to the existing link stamp read: `AtlasEdition()` = 1 for Steam 1.67
   (`0x52DEC247`, `0xE5A000`), 2 for EA app 1.69.47 (`0x6707155C`, SizeOfImage `0xEB5000` or `0xEB7000`, the two sizes
   ts3native `HostBuildOk` accepts), 0 for anything else (all features SKIP, as today). Pass the edition to every
   `*Install` instead of each file comparing `kHostStamp` itself.
2. **One lookup** `AtlasAddr(steam)`: edition 1 returns the value as is; edition 2 binary-searches `kAtlasEa169` and
   returns 0 when `how == 0`. Features keep writing Steam addresses in their tables (review stays against the Steam
   disassembly), the same way ts3native's `TS3A()` works.
3. **Per-feature gate**: before installing, a feature resolves all of its sites; any 0 = the whole feature stands down
   with one log line naming the first missing site and the edition (no partial installs). Call targets and data globals
   need `how` 1-3; shape-checked sites may use 4-5 because the shape check is the safety net.
4. **Shapes per edition**: the existing shape check runs against `shapeEa169Predicted` on EA (operands rewritten), or, once
   the laptop run of §3 is done, the EA bytes it confirms. A shape with an unmapped operand stays a stand-down on EA.
5. **Data files**: P1 page headers carry `linkStamp`; a Steam page refuses on EA by design (`HeaderCheck`). Keep that
   (object layouts may differ); the edition goes into the page name so the two never mix.
6. **Install time**: the EA `.text` is decrypted only by the DRM stub at start-up; Atlas's installs already run late
   (helper thread waiting for the scene manager, `native/atlas/atlas.cpp` header), and ts3native's EA build installs from the same kind of point,
   so no extra wait is expected [inferred: check in the first EA smoke].
7. **Overlaps**: on EA, R7 checks ts3native's `PortalFlagRefs` at `0x828F6F` (EA) instead of `0x82A1CF`; rebase's
   ts3native overlap list (docs/031) maps through the same table.

## 5. Open questions

- Laptop run of §3 (63 not found, 64 inferred).
- Is the `ts3addr-ea169.h` row for `0x11CDD48` (game clock, nearest only, +0x5A080 vs the +0x5A0B0 of the next data row)
  right? Rebase reads it through `0x76B37F`'s operand, so the shape check on EA settles it.
- CAW next to an EA app install: same CAW build? (assumed in §1.)

## 6. Table

Status: verified (bytes) = EA bytes equal the predicted shape; verified (tool) = ts3native EA table + unique signature;
verified (tool, ref) = ts3native EA data row; inferred (bracketed / nearest) = neighbour delta; not found = 0 in the
header. "at" = the shape starts before the site.

| Feature | Site | 1.67 | 1.69 | Status | Steam shape (at) |
|---|---|---|---|---|---|
| w8192 | g_writeByte | `0x4DDA90` | - | not found | - |
| w8192 | g_readByte | `0x5FE380` | - | not found | - |
| w8192 | R1 | `0x63DC60` | `0x63F250` | inferred (bracketed) | `C1 EA 0E 66 81 E1 FF 3F` (at 0x0063DC5D) |
| w8192 | R2 | `0x654E83` | - | not found | `8B C8 81 E1 FF 3F 00 00` (at 0x00654E81) |
| w8192 | R3 | `0x655514` | - | not found | `01 00 00 66 81 E1 FF 3F` (at 0x00655511) |
| w8192 | R4 | `0x65C47C` | `0x65D53C` | inferred (bracketed) | `C1 E8 0E 66 81 E1 FF 3F` (at 0x0065C479) |
| w8192 | R5 | `0x65C786` | `0x65D846` | inferred (bracketed) | `8B 52 10 66 81 E1 FF 3F` (at 0x0065C783) |
| w8192 | R6 | `0x65CA9B` | `0x65DB5B` | inferred (bracketed) | `8B 4D 1C 66 81 E2 FF 3F` (at 0x0065CA98) |
| w8192 | log text | `0x82A1CF` | `0x828F6F` | verified (tool) | - |
| w8192 | R7 | `0x82A1D4` | `0x828F74` | verified (bytes) | `8B D1 81 E2 FF 3F 00 00` (at 0x0082A1D2) |
| w8192 | log text | `0x82A1D9` | `0x828F79` | inferred (bracketed) | - |
| w8192 | header bound | `0xC21A85` | - | not found | `81 FE 00 03 FF A5` |
| w8192 | saver flag write 1 | `0xC228DC` | - | not found | `6A 01 50 E8` (at 0x00C228D9) |
| w8192 | saver flag write 2 | `0xC22905` | - | not found | `6A 00 50 E8` (at 0x00C22902) |
| w8192 | saver 1 tag | `0xC22A9B` | - | not found | `52 68 00 03 FF A5` (at 0x00C22A9A) |
| w8192 | saver 2 tag | `0xC22C54` | - | not found | `50 68 00 03 FF A5` (at 0x00C22C53) |
| w8192 | reader 1 index | `0xC23BD4` | - | not found | `80 7C 24 58 00 0F 84 A1 00 00 00 ..` (at 0x00C23BC9) |
| w8192 | g_paintFail1 | `0xC23C75` | - | not found | - |
| w8192 | reader 2 index | `0xC23F4A` | - | not found | `80 7C 24 54 00 0F 84 87 00 00 00 ..` (at 0x00C23F3F) |
| w8192 | g_paintFail2 | `0xC23FD1` | - | not found | - |
| p1 | aPkgCtor | `0x4A8F70` | - | not found | - |
| p1 | aNew | `0x4E4170` | `0x4E43C0` | inferred (nearest) | - |
| p1 | aNewTagged | `0x4E41F0` | `0x4E4440` | inferred (nearest) | - |
| p1 | new id | `0x7CFC00` | `0x7D09A0` | inferred (nearest) | - |
| p1 | aReaderCtor | `0x7D3C30` | - | not found | - |
| p1 | aReaderDtor | `0x7D3C60` | - | not found | - |
| p1 | aWriterDtor | `0x7D3EC0` | - | not found | - |
| p1 | aWriterCtor | `0x7D3F70` | - | not found | - |
| p1 | aWriterInit | `0x7D4420` | - | not found | - |
| p1 | aTableDtor | `0x7D6660` | - | not found | - |
| p1 | aTableSave | `0x7D6710` | - | not found | - |
| p1 | aTableCtor | `0x7D69B0` | - | not found | - |
| p1 | aTableLoad | `0x7D71C0` | - | not found | - |
| p1 | aCtxCtor | `0x7D76F0` | `0x7D7670` | inferred (bracketed) | - |
| p1 | aCtxDtor | `0x7D7760` | `0x7D76E0` | inferred (bracketed) | - |
| p1 | ctx open | `0x7D8290` | `0x7D8210` | inferred (bracketed) | - |
| p1 | aSetDtor | `0x936CE0` | `0x9370B0` | inferred (nearest) | - |
| p1 | aSetMode | `0x936DB0` | `0x937180` | inferred (nearest) | - |
| p1 | aSetInit | `0x936EB0` | `0x937280` | inferred (nearest) | - |
| p1 | aSetFill | `0x9375A0` | - | not found | - |
| p1 | destroy by id | `0x939420` | `0x9397E0` | verified (tool) | - |
| p1 | aScriptSaveBegin | `0x94ED90` | - | not found | - |
| p1 | script drain | `0x94EF80` | - | not found | - |
| p1 | script-context vtable slot 3 compare | `0x94FB60` | - | not found | - |
| p1 | script load begin | `0x94FF00` | - | not found | - |
| p1 | script-context vtable slot 2 compare | `0x950240` | - | not found | - |
| p1 | log text | `0xAB5130` | - | not found | - |
| p1 | aLotSave | `0xC6F520` | - | not found | - |
| p1 | aLotLoad | `0xC70320` | - | not found | - |
| p1 | aLotNames | `0xC71740` | - | not found | - |
| p1 | kPkgVtable | `0xFB2600` | `0xFFC7A8` | inferred (nearest) | - |
| p1 | kScriptCtxVtable | `0x1043F8C` | - | not found | - |
| p1+rebase+rings | kLotVtable | `0x1065268` | - | not found | - |
| p1 | kLastIdP | `0x11D8900` | `0x12329B0` | inferred (bracketed) | - |
| p1+rebase | kObjSvcPP | `0x11DC350` | `0x12363F0` | verified (tool, ref) | - |
| p1+rebase+rings+w8192 | kWorldMgrPP | `0x11ECBC4` | `0x1246C54` | verified (tool, ref) | - |
| loader-a+p1 | aLotToScene | `0xAC1130` | `0xAC07B0` | verified (tool) | - |
| loader-a | append: node+0 next, +4 prev, at the tail | `0xD78153` | - | not found | `89 37 8B 4E 04 89 4F 04 8B 56 04 89 3A 89 7E 04` |
| loader-a | bind: append to the list at H+0xBD8 | `0xD7EE2B` | `0xD7F1EB` | inferred (bracketed) | `8D 8E D0 0B 00 00 E8 FA 92 FF FF` |
| loader-a | [0x11EE514] = host object, interface at +8 | `0xD7F35D` | `0xD7F71D` | inferred (bracketed) | `8D 48 08 A3 14 E5 1E 01` |
| loader-a | second append path 0xD7F6F0 (host methods 0xD80B80 / 0xD80BA | `0xD7F82C` | `0xD7FBEC` | inferred (bracketed) | `8D 8E D8 0B 00 00 E8 F9 88 FF FF` |
| loader-a | ScriptTick: state = node+0x20 | `0xD80C26` | `0xD80FE6` | inferred (bracketed) | `8B 43 20 85 C0` |
| loader-a | state 0 -> 1 | `0xD80C60` | `0xD81020` | inferred (bracketed) | `C7 47 18 01 00 00 00` |
| loader-a | ScriptTick state compare 1 | `0xD80F3D` | `0xD812FD` | inferred (bracketed) | `83 F8 01` |
| loader-a | ScriptTick state compare 2 | `0xD810F1` | `0xD814B1` | inferred (bracketed) | `83 F8 02` |
| loader-a | last compare; else next node (0xD80C7A) | `0xD811EB` | `0xD815AB` | inferred (bracketed) | `83 F8 03 0F 85 86 FA FF FF` |
| loader-a | ScriptTick, then the init walk | `0xD81CF5` | `0xD820B5` | inferred (bracketed) | `E8 C6 EE FF FF` |
| loader-a | ScriptTick, then the init walk | `0xD81D12` | `0xD820D2` | inferred (bracketed) | `8B CB E8 67 E1 FF FF` |
| rings | aSave | `0x742A50` | `0x7438D0` | inferred (nearest) | `56 E8 5A 68 02 00` |
| rings | stub asm immediate (push) | `0x742A56` | `0x7438D6` | inferred (nearest) | - |
| rings | aSaveImpl | `0x7692B0` | - | not found | - |
| rings | regen call 0x784F74 | `0x784F74` | `0x786144` | inferred (bracketed) | `E8 07 E7 33 00` |
| rings | aMarkDirty | `0xAC3680` | `0xAC2DD0` | inferred (bracketed) | `56 8B F1 83 BE 64 03 00 00 00` |
| rings | stub asm immediate (push) | `0xAC368A` | `0xAC2DDA` | inferred (bracketed) | - |
| rings | aImpFree | `0xAD9C00` | - | not found | `56 8B F1 8B 46 08` |
| rings | aShow | `0xAD9F80` | - | not found | `83 EC 44 56 8B F1` |
| rings | stub asm immediate (push) | `0xAD9F86` | - | not found | - |
| rings | show call 0xAEB35A | `0xAEB35A` | - | not found | `E8 21 EC FE FF` |
| rings | stub asm immediate (cmp) | `0xAEB35F` | - | not found | `5F` |
| rings | fog near store 0xC12E7E | `0xC12E7E` | - | not found | `0F 29 86 40 08 00 00` |
| rings | fog far store 0xC12E85 | `0xC12E85` | - | not found | `0F 29 8E 50 08 00 00` |
| rings | fog near read 0xC1335F | `0xC1335F` | - | not found | `0F 28 9E 40 08 00 00` |
| rings | fog far read 0xC13386 | `0xC13386` | - | not found | `0F 28 9E 50 08 00 00` |
| rings | sky 0xC6D825 | `0xC6D825` | `0xC6CBA5` | inferred (bracketed) | `8B 4E 64` |
| rings | save slot 0x11601E0 | `0x11601E0` | `0x11B5FD0` | inferred (bracketed) | `50 2A 74 00` |
| rebase | aLockEnter | `0x4E16F0` | `0x4E18E0` | verified (bytes) | `53 55 56 8B F1 80 7E 24` |
| rebase | aLockLeave | `0x4E17B0` | `0x4E19A0` | verified (bytes) | `83 41 20 FF 80 79 24 00` |
| rebase | aAddRef | `0x5044C0` | - | not found | `83 C1 04 B8 01 00 00 00` |
| rebase | aPauseSet | `0x594300` | - | not found | `56 68 84 7C FD 00 8B F1` |
| rebase | pause bits clock+0x40 | `0x594314` | - | not found | `09 46 40` |
| rebase | aPauseClear | `0x594330` | - | not found | `56 68 84 7C FD 00 8B F1` |
| rebase | frame count clock+0x4C | `0x594453` | - | not found | `83 46 4C 01` |
| rebase | transform bit global read | `0x5A9583` | - | not found | `A1` |
| rebase | colour index, u32 per chunk | `0x66CE40` | `0x66E2A0` | inferred (bracketed) | `8B 4E 04 89 2C 81` |
| rebase | shape position +0x10 | `0x681922` | `0x682D72` | inferred (bracketed) | `0F 28 4F 10` |
| rebase | tree drop count +0x14 | `0x681962` | `0x682DB2` | inferred (bracketed) | `83 46 14 01` |
| rebase | site: exact | `0x6819B0` | `0x682E00` | verified (tool) | `56 57 8B 7C 24 0C 57 8B F1` |
| rebase | aReinsert | `0x681E40` | `0x683290` | inferred (bracketed) | `8B 49 04 E9 68 FB FF FF` |
| rebase | realm shape vector +8 / +0xC | `0x6823EF` | `0x68383F` | inferred (bracketed) | `8B 43 0C 2B 43 08` |
| rebase | physics world global | `0x686A90` | `0x6880A0` | verified (tool, ref) | `A1 90 F4 1C 01 C3` |
| rebase | realm at physics world +8 | `0x68719C` | `0x68879C` | inferred (bracketed) | `8B 4E 08` |
| rebase | aRelease | `0x692720` | - | not found | `8D 51 04 56 8B F2 83 C8` |
| rebase | clock 0x11CDD48 | `0x76B37F` | `0x76C26F` | inferred (nearest) | `B9 48 DD 1C 01` |
| rebase | aQuery | `0x7D9810` | `0x7D9790` | inferred (bracketed) | `8B C1 8B 4C 24 04 81 F9` |
| rebase | dispatch job fn (operand of the 0x7D994E store) | `0x7D9840` | `0x7D97C0` | inferred (bracketed) | - |
| rebase | aDispatch | `0x7D98C0` | `0x7D9840` | verified (bytes) | `51 53 56 57 8B F1` |
| rebase | dispatch: job fn 0x7D9840 | `0x7D994E` | `0x7D98CE` | inferred (nearest) | `C7 40 08 40 98 7D 00` |
| rebase | main thread id | `0x7D99D0` | `0x7D9950` | inferred (nearest) | `A1 88 8A 1D 01 C3` |
| rebase | sim thread id | `0x7D99F0` | `0x7D9970` | inferred (nearest) | `A1 8C 8A 1D 01 C3` |
| rebase | routing lock +0x918, counter 0x1021CF0 | `0x829374` | `0x828134` | inferred (bracketed) | `8D BE 18 09 00 00 68 F0 1C 02 01` |
| rebase | graph at routing world +0x54 | `0x82F9A1` | `0x82E611` | inferred (bracketed) | `8D 4E 54` |
| rebase | routing world global | `0x836200` | `0x834E70` | verified (tool) | `A1 28 91 1D 01 C3` |
| rebase | component mask +0x2C | `0x935770` | `0x935BE0` | verified (tool) | `8B 51 2C 8B 44 24 04 85 D0` |
| rebase | components from +0x34 | `0x9357B3` | `0x935C23` | inferred (nearest) | `8B 44 81 34` |
| rebase | object service global | `0x938B50` | `0x938F10` | verified (tool) | `A1 50 C3 1D 01 C3` |
| rebase | id hash 0x409 buckets (push edi; mov edi, 0x409; div edi) | `0x93910C` | `0x9394CC` | inferred (bracketed) | `57 BF 09 04 00 00 F7 F7` |
| rebase | id hash chain +0x10 | `0x93912D` | `0x9394ED` | inferred (bracketed) | `8B 40 10` |
| rebase | transform parent +0x30 | `0x958EEC` | `0x9595FC` | inferred (bracketed) | `83 7E 30 00` |
| rebase | transform position +0x20 | `0x958EFC` | `0x95960C` | inferred (bracketed) | `0F 28 46 20` |
| rebase | camera main +0x94 | `0x96B489` | - | not found | `8B 8E 94 00 00 00` |
| rebase | camera +0x98 | `0x96B4A2` | - | not found | `8B 8E 98 00 00 00` |
| rebase | camera edit +0xB0 | `0x96B551` | - | not found | `8B 8E B0 00 00 00` |
| rebase | camera target +0x770 | `0x971629` | - | not found | `0F 28 81 70 07 00 00` |
| rebase | camera controller vtable | `0x973B62` | - | not found | `C7 06 F8 5C 04 01` |
| rebase | lot origin +0x190 | `0xAB854F` | `0xAB71BF` | inferred (bracketed) | `0F 28 81 90 01 00 00` |
| rebase | aLotMoved | `0xAB8CF0` | `0xAB7960` | inferred (bracketed) | `55 8B EC 83 E4 F0 51 53` |
| rebase | lot matrix +0x1B0 | `0xAB8D02` | `0xAB7972` | inferred (bracketed) | `0F 29 83 B0 01 00 00` |
| rebase | remote call result byte +8 | `0xABD3DA` | `0xABC1AA` | inferred (bracketed) | `C6 46 08 01` |
| rebase | lot corners +0x134 | `0xABE43C` | - | not found | `F3 0F 10 80 34 01 00 00` |
| rebase | lot list WM+0x9C / +0xA0 | `0xC686CB` | `0xC67A4B` | inferred (bracketed) | `8B 83 A0 00 00 00 8B B3 9C 00 00 00` |
| rebase | world origin z WM+0xB8 | `0xC68779` | `0xC67AF9` | inferred (bracketed) | `F3 0F 2C B3 B8 00 00 00` |
| rebase | lot index dirty WM+0x1CC | `0xC6888F` | `0xC67C0F` | inferred (bracketed) | `C6 83 CC 01 00 00 00` |
| rebase | camera glue +0x14 | `0xF20C20` | - | not found | `8B 41 14 C3` |
| rebase | kChunkM | `0x1020C78` | `0x106BCD0` | inferred (bracketed) | - |
| rebase | kRtLockCounter | `0x1021CF0` | `0x106CD48` | verified (tool, ref) | - |
| rebase | kVtCam | `0x1045CF8` | - | not found | - |
| rebase | kClock | `0x11CDD48` | `0x1227DC8` | inferred (nearest) | - |
| rebase | kPhysWorldPP | `0x11CF490` | `0x1229540` | verified (tool, ref) | - |
| rebase | kMainIdP | `0x11D8A88` | `0x1232B38` | verified (tool, ref) | - |
| rebase | kSimIdP | `0x11D8A8C` | `0x1232B3C` | verified (tool, ref) | - |
| rebase+w8192 | g_ppRouteWorld | `0x11D9128` | `0x12331D8` | verified (tool, ref) | - |
| rebase | kTransformBitP | `0x11E9158` | `0x12431F8` | verified (tool, ref) | - |
| rebase | kCamSvcPP | `0x11E9400` | `0x12434A0` | inferred (bracketed) | - |
| freeze+oop+p1+rebase+rings | aAddIcall | `0xE82550` | `0xE82570` | verified (tool) | - |
| freeze+oop+p1+rebase+rings | kScriptHostPP | `0x11EE514` | `0x12485A4` | verified (tool, ref) | - |
| atlas-core | kRootReader | `0x682337` | `0x683787` | inferred (bracketed) | - |
| atlas-core | kSceneMgrSetter | `0x6E8340` | - | not found | - |
| atlas-core | kRootAddr | `0xFEFBCC` | - | not found | - |
| atlas-core | kSceneMgrPtr | `0x11D1860` | `0x122B910` | inferred (bracketed) | - |
