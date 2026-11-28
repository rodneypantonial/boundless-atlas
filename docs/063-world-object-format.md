# 063. Lot contents in a world file: where objects live, their transforms, moving a whole lot (2026-11-28)

Goal: let the stitcher (docs/004) copy whole lots (buildings, furniture, trees, decor) into a stitched world at a new
offset, instead of the empty CAW lots it places today. This doc answers where the objects of a lot are stored,
which fields hold world positions, what else must be rewritten when a lot moves, and whether anything blocks it.

Static work only: file decodes of the shipped and downloaded worlds in the ignored `game-copy/worlds/` of the
sims3-modernization checkout, the Ghidra project of `TS3W.exe` (Steam 1.67) in that checkout, and one community
format note. No CAW or game run (a household soak held the machine). No EA file, decompiled code or creator file is in
this repo.

Tags: **[verified]** = read from the files or the disassembly by this pass; **[community]** = stated by an outside
source, not checked; **[inferred]**.

Worlds read (8): EA copies Sunset Valley, Bridgeport, Isla Paradiso; MTS copies Setra, Great Sunset Valley, Isla
Paradiso Bridges, Champs Les Sims Empty, (Bigger) Builder's Island; plus our `AtlasCawFlat_4096` and
`AtlasCawStitched_4096`. 790 lots, 1,129 object lists.

## 0. Short answer

1. **Objects live in the world package, per lot.** Every lot has its own object list (`0x4D1A5589`, instance = lot
   id) next to its lot record and about 35 other resources under the same instance. Layer objects (trees, street
   decor) have their own lists under the layer instance. In CAW source form the same resources sit in
   `Lots/*.lot` and `Layers/*.layer`, which `world-pack.ts` merges into the package [verified].
2. **World positions are in four places per lot:** the lot record (corner x, y, z), the object list (lot block +
   every placed root + tree instance matrices), the lot point list `0x0DC1E525`, and the lot routing `0x046A7235`.
   Every other per-lot resource is lot-local [verified scan, §3].
3. **Nothing blocks copying a whole lot.** No checksum, hash or signature covers lot data. The object list has
   three internal offsets, which the encoder recomputes. Lot ids (463) and object ids (49,134) are unique across the
   four stitch worlds, so nothing is re-keyed. The one position-bearing resource not decoded, lot routing, is dropped
   and rebuilt: the game's loader accepts a lot without it [verified], and CAW rebuilds routing anyway (stitcher
   rule, docs/004 §3.3). The open point is a proof run that the rebuild covers the lot (§6, Q-063-1). That is a test
   to run, not a hard stop.
4. **Built:** `tools/world-objects.ts` decodes the object list fully enough to encode it back byte for byte
   (1,129 of 1,129 lists in 11 worlds), moves tree instances and the lot block, and adds `translateLot` (move every
   resource of one lot by dx, dy, dz). Self-checks in §7.

## 1. Prior art

| Source | What it gives | Use |
|---|---|---|
| sims-3-bevy `docs/formats/world.md` (https://github.com/Eamo5/sims-3-bevy, read 2026-11-28, no licence: read and cite only) | Object list header with the lot block (lot x, y, z, heading, NOBJ offset, section length); component hashes (FNV32 of the name) and their fixed data order; tree instance matrices; lot record fields; `0x046A7235` starts with world-to-lot and lot-to-world matrices; "positions are world space" | [community]; every field we use was checked on file (§2) |
| s3pi family (s3 docs/24 §6) | resource wrappers (OBJD, RCOL, GEOM); no world object list wrapper found | not needed here |
| Atlas docs/004 §3.7, docs/047 §8.2 | lot record, layer lists, the record head and transform of `0x4D1A5589` | extended here |
| Atlas docs/013, docs/020 | script component layout, key table `0x05ED1226` group `0xF0B54D` per list | used as is |
| s3 docs/25, docs/26, docs/91 | save writers per lot (`0xAB1E60`, `0xAC5E30`, `0xAB49C0`), `0x046A7235` = lot routing (footprints, quadtrees), loader `0x82CA10` | used as is, loader re-read §6 |

Where the community note and the files disagree, the files win:

- **Slotted children are local, not world space.** The note says a child's location is still world space. In
  Sunset Valley, Bridgeport, Isla Paradiso and Setra all 5,830 children hold small local offsets and none sits near
  its parent's world position [verified].
- **Lot block +20 is not a constant 0x1C.** It is the byte count from the `NOBJ` tag to the end of the resource:
  28 in most lists, 5,532 in one Bridgeport list [verified, every list].

## 2. Object list `0x4D1A5589`

Little-endian. Offsets are from the start of the resource unless named.

| Part | Layout | Tag |
|---|---|---|
| Head | u32 20, u32 1, u32 `0x02DC343F`, u32 K, K x 12 bytes (catalog instance + hash), u32 M, M x (u32 type, u32 c, c x 12 bytes) | [verified] docs/047 V-047-8 |
| Lot block (32 bytes) | f32 x, y, z, heading; u32 absolute offset of the `NOBJ` tag; u32 bytes from `NOBJ` to the end; i32 flag (-1; 0 in two lists); u32 object section length (u32 count + records) | [verified] all 1,129 lists: tag found, offsets match the size; x, y, z, heading equal the lot record in 734 of 760 lot lists (the other 26 below); zeros in all 135 layer lists |
| Object section | u32 count, then count records back to back | [verified] |
| Gap | from the section end to `NOBJ`: component table, not decoded | copied |
| NOBJ block | not decoded | copied |
| Record | u64 object id, u32 10, u32 n, n x u32 component hash, 3 x u16 key-table index, then the components in a fixed order | [verified] docs/047 |
| Location + transform | first data block when the record has a transform: f32 x, y, z (world), f32 qx, qy, qz, qw, u64 parent id; a slotted child adds u32 slot hash + u16 [community] | [verified] |
| Script `0x23177498` | u32 6, u32 name length (0 or 8..256), ASCII class name, 9 bytes | [verified] (length 0 seen in five Isla Paradiso lists) |
| Physics `0x1A8FEB14` | u8 | [verified] by the tree walk below landing on valid matrices |
| Tree `0xC602CD31` | u16, u32, u32 n, n x (f32 m[16] row-major with row 3 = world x, y, z, 1; f32 scale) | [verified] 37,216 instances (12,854 in lot lists, 24,362 in layer lists), every matrix has (0, 0, 0, 1) in its last column |

Lot block mismatch: 25 Great Sunset Valley lots and one Champs Les Sims lot hold a lot block that differs from
their lot record by 0.004-89 m (creator edits). A move adds the same delta to both, so this needs no rule.

**No other world position in an object record.** Scan: every f32 triple (x, ?, z) within 100 m of the lot, in every
record of every lot list of Sunset Valley, outside the transform slot. All 2,187 hits are tree instance matrices;
none sits in the model, script, slot, lighting, visual state, footprint or audio data, and none in the gap or the
NOBJ block [verified]. After a move, a byte-by-byte scan of all 790 moved lots finds no f32 pair of the old lot
rectangle left in any object list [verified, §7]. This answers docs/047 I-047-8 / gap G-538 for lot and layer
lists: only the tree component held positions, and it moves now.

Bug fixed on the way: `shiftObjectList` (stitcher `carry` step 6, `world-regions split`, `world-window`) moved the
roots but not their tree instances, and not the lot block of a lot list. Moved layers therefore left their
instanced plants and trees at the source position.

## 3. The other resources of a lot

36 resource types share a lot's instance in the 8 worlds (EA pack types included). Each was scanned for world x / z
(f32 pairs inside or near the lot, every byte offset) and for absolute heights (f32 within 0.5 m of the lot height
against a control height 37.3 m off).

| Type (group) | What | World position | Move |
|---|---|---|---|
| `0xD063545B` | lot record: corner x, y, z, rotation, size, names, type | yes: corner | add dx, dy, dz [verified docs/004 V-004-12] |
| `0x4D1A5589` | object list | yes (§2) | §2 |
| `0x0DC1E525` | lot point list, written by `0xB660F0` from the lot layer save `0xAC5E30` (entry writer `0xB64910`); u32 1, u32 n, n x 76 bytes: 5 x u32 (lot cell, level, ...), f32 height, 8 x u32, u64, f32 x, y, z | yes: x, y, z at +64 and an absolute height at +20 | add dx at +64, dz at +72, dy at +20 and +68 [verified write order; files: 35 entries in the EA and MTS worlds, 33 within 2 m of their lot, all 35 with the height at +20 within 1 m of y; meaning of the entry inferred: per-cell points of a lot] |
| `0x046A7235` | lot routing: levels, footprint membership, quadtrees (s3 docs/25 §2); starts with the lot-to-world matrices [community] and holds world-space (x, z) points in 90-byte records next to lot-local grid values [verified, Sunset Valley lot `6C11001D6BAE29A0`: 70 points] | yes, mixed with lot-local data, not decoded | dropped, rebuilt (§6) |
| `0x07CD07EC` | front door: object ids [community size + verified 24 bytes] | no | copy |
| `0x312E7545` (5 groups), `0xB1422971`, `0xF12E5E12` | walls and wall sides | no: integer lot grid | copy |
| `0xB125533A` (14 groups), `0x05FF6BA4`, `0x05FF3549`, `0x060E1826`, `0x0553EAD4` | per-level lot grids (floors, terrain paint, water) sized by the lot | no | copy |
| `0x06DC847E` (groups `0xD4DAA4`..`0xD4DAAF`, `0xC267B3`) | per-level lot grids (257 x 257 or 241 x 241) | no | copy |
| `0x0563919E` | wall / floor compositor | no | copy |
| `0x01661233`, `0x00B2D882` | lot imposter models and textures (docs/021) | no world x / z (values are lot-local) | copy; rebuilt by the game when the lot is flagged (s3 docs/25 step b) |
| `0xD84E7FC5`, `0xD84E7FC6` | PNG thumbnails | no | copy |
| `0x05ED1226` (group 0 and `0xF0B54D`) | key tables of the lot's building and object list | no | copy |
| the rest (`0x11E32896` roofs, `0x04A09283` stairs, `0x913381F2`, `0x04F66BCC` fireplaces, `0x05512255`, pack types) | small lot-local records | no | copy |

The scan left 1-2 chance matches per world in lot-local grids after a move (e.g. one in `0x06DC847E` over 92 Sunset
Valley lots); they are unaligned noise, not fields.

Heights: lifting a quadrant by dy (sea level, docs/004) lifts the terrain under the lot by the same dy. Lot grids
hold lot-local or relative heights (no absolute heights found outside the four position-bearing types), so they need
no change [inferred from the scan; a value equal to the lot height by chance would look the same].

## 4. World-level references to a lot

A scan of every world-level resource for the 64-bit lot ids (5 worlds):

| Resource | Holds | Effect of a move |
|---|---|---|
| `0x03D86EA4` layer headers | lot ids of the layer's lots | carried by the stitcher (docs/004 step 6); ids unchanged |
| `0x9063660D` paint header (one per world) | lot ids inside the per-cell block that is not decoded (docs/004 §3.7) | the stitcher does not join this block yet; CAW writes it on save [inferred] |
| `0x06B981ED` script stream, instance 1 | lot ids in world-level managed data | not carried (CAW writes the stitched world's own); its f32 hits on lots are a sorted float table, not positions [verified pattern] |

No world-level resource holds a lot's position, size or a hash of its data [verified for x / z by the f32 scans;
inferred for anything not a float]. The world lot list is the set of lot records (docs/004 §3.1).

## 5. Hashes, checksums, CAW-only caches

- **No checksum or signature.** DBPF 2.0 packages carry no checksum; ours load in the game already (docs/017 packed
  CAW saves). Our reader in `world-stitch.ts` reads no CRC field because there is none.
- **Internal offsets:** only the object list's lot block (NOBJ offset, tail length, section length).
  `encodeObjectList` recomputes them; a move keeps every size, so they come out equal.
- **Id spaces:** lot id = resource instance, object id = record id. Both stay; no clash in the four stitch worlds
  (463 lot ids, 49,134 object ids). Key-table indices are local to the list's own `0x05ED1226`, so a list moves whole
  with its table (docs/047 §8.3).
- **Derived data that must be rebuilt, not rewritten:** lot routing `0x046A7235`, world routing, the 4 m grid and
  terrain cells (docs/004 §3.4). The imposter is rebuilt when the lot is flagged (s3 docs/25 step b); carried
  imposters show the source building, which is now right because the building comes along.

## 6. Lot routing: drop and rebuild

- **The loader accepts a lot without it [verified].** `RoutingWorld_LoadLotData 0x82CA10` (only caller: lot routing
  load `0xAB4920`) opens `0x07CD07EC` and then `0x046A7235` with `0x7D8310`; when the open fails it reads nothing,
  clears the world flag `+0x977` and returns success. A version below 5 is also skipped with success.
- **The game has a per-lot rebuild [verified].** `RoutingWorld_RebuildLot 0x82B810` has four callers: the footprint
  save `0x63C690` and `0x82C820` (when the lot's routing is stale, s3 docs/25 §2), `0x657390`, and the world
  finish-load loop `0xC6BCC0`, which walks a "World/WorldManager/DirtyLots" set and rebuilds each lot in it.
- **Not shown:** that a lot loaded without `0x046A7235` joins that dirty set, and that CAW's `RebuildRoutingData`
  (harness `routing` op, docs/009) writes the lot resource again. Both are [inferred]; Q-063-1 is the run that
  closes them.
- Fallback if the run fails: decode `0x046A7235` far enough to move it (the two matrices at the start and the
  world-space points of the 90-byte records). That is decode work, not a hard stop.

## 7. Tool and self-checks

`tools/world-objects.ts` (branch `feature/world-object-transforms-1128`):

- `parseObjectList` reads the lot block, record ends and tree instances and checks the three offsets; `encodeObjectList` writes the list back from the decoded fields plus the undecoded bytes, recomputing the offsets (records may be dropped).
- `shiftObjectList` moves the lot block (lot lists only), the placed roots and their tree instances; children and
  not-placed roots stay.
- `shiftLotPoints` moves `0x0DC1E525`.
- `translateLot(res, dx, dy, dz)` moves one lot: record, object list, lot points; drops `0x046A7235` (returned as
  `dropped`); copies the lot-local types of §3; refuses any other type and any resource of another instance.
- `--self-check` (synthetic): decode + encode identity, lot block and tree moves, record drop, translate and back,
  refusals (bad offsets, bad tree matrix, unknown type, foreign instance). `world-stitch.ts --self-check` (which runs
  the regions and window checks) passes unchanged.
- `roundtrip <world>...` (local files): every object list decoded and encoded, every lot translated by
  (+2048, +19.5, -1024) and back, and the moved lot scanned for old positions.

| World | Object lists byte-identical | Lots there and back | Tree instances moved | Old position left |
|---|---|---|---|---|
| Sunset Valley | 134 / 134 | 92 / 92 | 2,187 | 1 chance match (lot grid) |
| Bridgeport | 97 / 97 | 82 / 82 | 985 | 1 chance match |
| Isla Paradiso | 139 / 139 | 119 / 119 | 1,888 | 3 chance matches |
| Setra | 146 / 146 | 131 / 131 | 3,867 | none |
| Great Sunset Valley | 212 / 212 | 169 / 169 | 2,127 | 2 chance matches |
| Isla Paradiso Bridges | 121 / 121 | 101 / 101 | 1,800 | 1 chance match |
| Champs Les Sims Empty | 68 / 68 | 62 / 62 | 0 | none |
| AtlasCawFlat_4096 | 6 / 6 | 4 / 4 | 0 | none |
| (Bigger) Builder's Island, AtlasCawStitched_4096, Champs Les Sims CAW source | 5 / 5, 1 / 1, 0 / 0 | no lots | - | - |

"There and back" compares every byte; moved floats may differ in the last f32 bit (under 1 mm).

## 8. Wiring it into the stitcher (next)

1. **Carry lots whole in `carry`:** for each kept row of `lots.csv`, collect every resource under the lot id from its
   source world and call `translateLot` with the quadrant offset and the sea lift. Write them as `res/` files like
   step 6, plus the imposter keys of step 7 (no id map needed: the lot ids are kept).
2. **Stop placing those lots in CAW:** the `lots` op of `stitched-4096-lots.json` creates empty lots with new ids;
   carried lots keep the source ids. The pack step puts the carried resources into the CAW save, then one CAW open,
   `RebuildRoutingData`, save (docs/004 §3.3).
3. **Proof run (Q-063-1), one CAW job + one game job:** one moved lot of Sunset Valley in `AtlasCawFlat_4096`:
   pack, CAW open, routing rebuild, save; check that the save holds `0x046A7235` for the lot again and the objects
   stand where the scan expects; then load in the game and route a Sim onto the lot.
4. The two drop-seam lots and lots over a seam band stay empty CAW lots as today.

## 9. Claims

| id | Claim | Tag |
|---|---|---|
| V-063-1 | Lot block of `0x4D1A5589` = f32 x, y, z, heading, u32 NOBJ offset, u32 NOBJ-to-end length, i32 flag, u32 section length; zeros in layer lists | verified (1,129 lists) |
| V-063-2 | Tree component instances: row-major 4 x 4 with world position in row 3, f32 scale, 68 bytes each, reached after location / transform, script and physics | verified (37,216 instances, 10 worlds) |
| V-063-3 | No world x / z in object records other than location and tree; none in the gap or NOBJ block | verified (scan before and after a move) |
| V-063-4 | Decode + encode is byte-identical on every object list of 11 worlds; translate + back restores every lot | verified (`roundtrip`) |
| V-063-5 | `0x0DC1E525` layout and writer (`0xB660F0` from `0xAC5E30`, entries `0xB64910`); world x, y, z at +64, absolute height at +20 | verified (write order + files) |
| V-063-6 | `0x82CA10` returns success and reads nothing when `0x046A7235` is missing; `0x82B810` is called from the world finish-load dirty-lot loop `0xC6BCC0` | verified (decompile, xrefs) |
| V-063-7 | Slotted children hold local offsets, not world positions | verified (5,830 children, 4 worlds); differs from the community note |
| V-063-8 | Lot ids and object ids are unique across the four stitch worlds | verified (463, 49,134) |
| I-063-1 | A lot loaded without `0x046A7235` is rebuilt (dirty set or CAW `RebuildRoutingData`) | inferred; Q-063-1 |
| I-063-2 | Lot grids hold lot-local or relative heights only | inferred (scan) |
| I-063-3 | CAW writes the per-cell block of `0x9063660D` (lot ids) on save | inferred |

## 10. Open questions

| # | Question | Closed by |
|---|---|---|
| Q-063-1 | Does CAW `RebuildRoutingData` (or the game's dirty-lot pass) write `0x046A7235` for a lot that arrived without it? | §8 item 3, one CAW job |
| Q-063-2 | Meaning of the `0x0DC1E525` entry fields other than the position and height | not needed to move a lot |
| Q-063-3 | Records whose tree component follows a model or animation block (none seen): the walk refuses them | refusal by design; decode if a pack shows one |

## 11. Whole-lot CAW proof run (2026-11-28, job `stitched-4096-wholelots`)

Built: `world-stitch.ts` step 8 (461 lots, 31,814 resources, 32,395 placed roots moved, 461 routing dropped, 2 blend-dropped lots
left out), `tools/world-lots-inject.ts` (writes `Lots/<world>_<lot id>.lot`), `caw-run.ts` run `before` command, host mem lines with
total free, highest address and user range.

- **Q-063-1 not closed, and a new blocker [verified, one run]:** CAW opened the save with the 461 injected `Lots/*.lot` files and
  reported `lots=0`; after `RebuildRoutingData` and save the folder still held the 461 files unchanged, none with `0x046A7235`.
  CAW takes its lot list from the `.world` package, not from the `Lots` folder: a CAW save with lots differs from one without in
  `0x05CD4BB3` (1.21 MB vs 0.32 MB), `0x0B074ACE6` (1.11 MB vs 0.48 MB) and the per-cell blocks of `0x9063660D` (1.20 MB vs 2.8 KB),
  and none of them holds the lot ids (8-byte scan), so CAW writes its own ids. Next: decode those three for one lot (diff a
  one-lot CAW save against a no-lot save), or take the entries from the source worlds and move them.
- **CAW address space [verified]:** the host process is not Large Address Aware (user range 2047 MB, highest address in use 2047 MB,
  min total free 634 MB, min largest free block 257 MB at this size, peak committed 1181 MB with no lots). The 4 GB range needs the
  CAW.exe flag set in the copy (a PE header bit) before a lots-heavy memory number means anything.

## 12. The lot index (2026-11-28)

**Answer: the world's lot list is the entry list of the layer headers `0x03D86EA4`** [verified, decompile + 9 packages]. A
`.lot` package (or a lot record `0xD063545B` in a packed world) that no layer header names is never made, in the game or in
CAW. That is the §11 blocker: the injector wrote 461 `Lots/*.lot` files and no index entry.

- **Format** [verified]: u16 version 4, u32 name length, UTF-16 name, u32 n, n x (u64 id, u32 kind); kind 1 = lot,
  kind 2 = nested layer. CAW's own layer `Layers/<world>_<id>.layer` holds its lots (449 x kind 1 in the `caw-mem-4096`
  save, 5,398 bytes); `GlobalLayer_*` holds none; an empty layer is 10 bytes.
- **EA code** [verified, Ghidra decompile of the game-copy `TS3W.exe` Steam 1.67]: `0xAAA190` opens `0x03D86EA4` under the
  layer instance, reads the version (< 5), the name, the count and per entry the id (u64 from version 2) and the kind, and
  calls `0xC64420(kind, id)`, which allocates `"Lot/ObjMgr - Lot"` (`0xAC19F0`) for kind 1 and `"Lot/ObjMgr - Layer"`
  (`0xAA9370`) for kind 2, anything else nothing. The world file loader `0xC65E00` (`WorldManager_CreateLotsFromLayer`) reads
  the layer list from `0x90624C1B`; only world versions below 4 listed lots there directly. Other readers of the type:
  `0xAA91D0`, `0xAAA360`. CAW runs the same engine DLL, so this also explains CAW's `lots=0` [inferred from the shared
  engine; confirmed by the run in §13 if CAW reports 461].
- **Not the index:** `0x05CD4BB3` (world routing graph) and `0xB074ACE6` (sea) only grow with lots. The per-cell blocks of
  the paint header `0x9063660D` DO carry the lot ids (decompressed: the first 20 CAW lot ids are all in it; the §11 scan read
  the compressed body): per cell a u32 entry count, then per lot u64 lot id, u32 1 or 2, u16 1, u8 n, n paint layer
  numbers, u32 m, m x u32, and in EA worlds (version 2) a second block not decoded. That is per-lot terrain paint, written by
  CAW on save, not a registration [inferred: the loader of lots is `0xAAA190` alone]. The whole-lot pack leaves it out.
- **Self-check** (`node tools/world-lots-inject.ts roundtrip <world>...`): every layer header decodes and encodes byte for
  byte, and the kind-1 entries equal the lot records exactly, in Sunset Valley (42 headers, 92 lots), Bridgeport (15, 82),
  Isla Paradiso (20, 119), Setra (15, 131), Great Sunset Valley (43, 169), Isla Paradiso Bridges (20, 101), Champs Les Sims
  (6, 62), the packed 449-lot CAW save (2, 449) and the whole-lot pack (2, 461) [verified]. Kind 2 appears 9 + 1 + 9 + 1 times.
- **Encoder:** `encodeLayerHeader` / `registerLots` in `tools/world-lots-inject.ts`; `inject` now adds the carried lot ids
  (kind 1) to the save's own layer before it writes the `.lot` files (refuses unless exactly one non-global layer).
- **Game pack:** copy of the `stitched-4096-wholelots` run 2 save, injected, `world-pack.ts pack` ->
  `game-copy/worlds/p0/AtlasCawStitchedW_4096.world` (474.8 MB, 34,920 resources, 461 lots indexed), installed with
  `world-gen.ts install`; lot routing still dropped (V-063-6).

## 13. Game load, CAW reopen and CAW memory with the lot index (2026-11-28)

- **Game, offline pack `AtlasCawStitchedW_4096.world`** (s3 queue `atlas-cawstitched-4096-1127`, main20n, P1 off, four
  runs) [verified, harness logs]: the world loads in 155-164 s with the lots (in world; the family picker lists the carried
  lot 325OakGBLFNoSim as "Ye Olde Tudor - 3br, 2.5ba", 86,387 unfurnished). Runs a-b: a world with residential lots opens
  the family picker, so camera and `make_household` are refused (LiveModeState only); run c: the Baker library household
  (20,500) cannot buy that lot, Play ends in live mode with no family; run d: **crash** `C0000005` at `0x00C235C1` in
  `TerrainBlendMap_CompactLayers 0xC23580` (stack `0xC23813`, `0xC2D1B7`, `0xC81A73`, `0xC82061`) right after Play on Isla
  Paradiso Bridges 42_vacant `0x08F300519EC0E440` (x 445, z 2941). No household move-in past 2048 m and no route plan yet.
  The crash is in terrain paint, not routing; the offline pack has no per-lot paint blocks in `0x9063660D` (§12) [inferred
  link, not shown].
- **CAW reopen** (job `caw-mem-4096-wholelots`, CAW-4096 copy) [verified]: CAW opens the injected save with `lots=461`
  (before: 0), `RebuildRoutingData` rebuilt=1, save OK. The save writes the per-cell lot paint blocks of `0x9063660D` (104
  cells, 3.77 MB) and rewrites 182 of the 461 lots under its own names (`<lot name>_<id>.lot`), each with `0x046A7235`; the
  other 279 keep our files without it. Packed (CAW files win per id): `AtlasCawStitchedWR_4096.world`, 413.1 MB, 461 lots
  indexed, 182 with lot routing, including 325Oak and 42_vacant, not the Setra lot `0x464D003FD337A500`. Q-063-1 is
  answered **in part**: CAW's rebuild writes lot routing only for the lots it saves.
- **Address space** [verified]: CAW runs inside the host process `AtlasCawHost.exe`, so its PE flag sets the range, not
  CAW.exe's (CAW.exe has `0x122`; the csc-built host had no `0x20`). `caw-setup.ts` now sets the flag on the host after the
  build; the sampler walks `VirtualQuery` to `0xFFFEFFFF` under WOW64 (`IsWow64Process`) and logs `wow64`, `imageLaa`. Fix on
  the way: `new IntPtr(long)` throws above 2 GB in a 32-bit process, which silenced every sample (and the memory verdict
  then said PASS with no data: it is VOID now). Result on the whole-lots world (open, routing, save): **LAA in effect, user
  range 4,095 MB**, peak committed 1,953 MB, highest address in use 4,086 MB, min largest free block 1,765 MB, min total
  free 1,898 MB, peak private 1,577 MB: PASS.

| id | Claim | Tag |
|---|---|---|
| V-063-9 | The world lot list is the layer header entries (kind 1 = lot, 2 = layer), read by `0xAAA190`, made by `0xC64420` | verified (decompile; 8 worlds + 2 CAW packs round-trip) |
| V-063-10 | CAW reopens a save with lots only when the layer header lists them (0 before, 461 after) | verified (two CAW runs) |
| V-063-11 | CAW's save writes `0x046A7235` for the lots it rewrites (182 of 461), not for the rest | verified (one run) |
| V-063-12 | The CAW host process is LAA once the host exe carries `0x20`: user range 4,095 MB | verified (host mem lines) |
| I-063-4 | The run d crash in `0xC23580` comes from missing per-lot paint blocks in `0x9063660D` | inferred; the CAW-saved pack (with blocks) is the test |
| I-063-5 | CAW rewrites only lots it marks dirty; the other 279 need a dirty mark (or the game's `0x82B810` at load) | inferred |

**Run e (2026-11-28, `AtlasCawStitchedWR_4096.world`, the CAW-saved pack)** [verified, harness log]: loads in 165 s; the
library household buys 42_vacant (the run d lot) with **no crash** (supports I-063-4); `make_household` on 325OakGBLFNoSim
(x 2949, z 1221, lot routing present) and `switch_household` work: **move-in past 2048 m works**. The first route plan, onto
that lot (`lot:` target, radius 3), answers `FailedBecausePlannerAborted`; the Setra plan (no lot routing) did not run.
**Why CAW rewrote only 182 lots** [verified correlation, cause inferred]: all 182 have a name in their lot record, all 279
skipped ones have a blank name (Setra 130, Great Sunset Valley 77, Champs 62, Isla Paradiso Bridges 10); CAW names its lot
files `<lot name>_<id>.lot` and appears to skip a lot with no name. Fix to test: give blank lots a name before injection.

**Run f (diagnostic, same world, PASS)** [verified, harness log]: the household Sim stands inside 325Oak (x 2969, z 1220.5,
level 1). `lot:` target plans (`PlanToPointRadius` to the Lot object, whose position is x 2972.7, z 1213.5) answer
`FailedBecausePlannerAborted` for 325Oak, for 42_vacant (lot routing present) and for the Setra lot (no lot routing) alike;
point plans past 2048 m succeed (the 325Oak corner x 2948.8, z 1220.7, and terrain 20 m out). So the run e failure is the
target form, not the area past 2048 m and not the missing lot routing [verified for these three lots]. (800, 800) from the
Sim, a 2.2 km plan across the seam, answers `FailedBecauseNoPathToDestination` [cause not known]. Stitcher: step 8 now
names a lot with a blank record name `<source world> <last 6 hex of the id>` (`setLotName`), not packed or run yet.

**Run g (named lots, PASS)** [verified]: with the 279 blank names set (`setLotName`), CAW rewrites all 461 lots and the
pack `AtlasCawStitchedWN_4096.world` (347.8 MB) holds `0x046A7235` for 461 of 461 (V-063-11 cause confirmed: blank name =
not saved). Note: CAW writes the id without leading zeros in its file names. In game: point plans to the lot centres
(corner + rotated half size; equals `Lot.Position` for 325Oak) succeed onto 325Oak and onto 42_vacant (x 437, z 2968, a
cross-quadrant plan from x 2987, z 1217); `lot:` targets still abort on every lot. The ts3agent `sim_route_to` passes the
Lot itself as the destination object of `PlanToPointRadius(IHasScriptProxy, ...)` (SimIFace Route) while its own `go_here`
uses `Lot.GetCenterPosition()`; no stock-world result of the `lot:` form exists in our logs, so "the form aborts on every
world" is [inferred]. Open: the Setra quadrant: its lot centre answers `FailedBecauseNoDestinationSpecified` and (800, 800)
`FailedBecauseNoPathToDestination`; the straight line from the Sim crosses 833 m below sea level 29 m in the PNG, so water
between the quadrants is the first suspect, not roads (walking plans need no road) [inferred].

**Render check (2026-11-28, jobs `atlas-cawstitched-render-1128` / `render2-1128`, `AtlasCawStitchedWN_4096.world`): carried
lots draw; the "bare 325Oak" shots do not show 325Oak.**

- **Build data of 325Oak is complete [verified, file diff].** Source Great Sunset Valley lot `0x6C11001FE4606BD0` has 73
  resources; the pre-CAW pack `AtlasCawStitchedW_4096` has 72 (lot routing dropped), the CAW-saved `WR` and `WN` packs 72
  (lot routing rebuilt, `0x01C06880` dropped). Every wall, wall-side, floor-grid, roof, stair, compositor and imposter key
  is present under the same instance. Pre-CAW, every body equals the source except the lot record (x + 2048.0 at +68, the
  only change) and the object list. CAW re-encodes `0xF12E5E12` (small index fields renumbered), `0x0563919E`,
  `0x05ED1226` group 0 and one `0x0553EAD4` grid, as on any CAW save; none holds a world x / z (§3).
- **`0x01C06880` is not needed to draw [verified]:** CAW drops it for every lot (307 in the W pack, 0 in WN), and EA's
  Sunset Valley holds it for none of its 92 lots.
- **Moved lots draw walls and roofs [inferred, strong, from the shots].** The "325oak-200m" shot (run 1) and the
  "oak-source-200m" shot (run 2, camera asked for x 815..925) show the same scene: Sims on bare ground with pastel
  houses and palm lots around. That is the Baker household on Isla Paradiso Bridges 42_vacant (x 445, z 2941; a vacant lot,
  so bare ground) among its moved neighbours (64_DinerGrocery, 86_ArtGallery, 97_Salon, quadrant 0-1, moved dz + 2048),
  which draw with walls, roofs and night lights. So the camera step's pose did not hold until the screenshot 25 s later
  (`camera` reads the pose back at once), and no shot shows 325Oak up close. The "nothing at the source" shot is the same
  scene.
- **No stitcher change.** Next check: one daytime job, `camera {lot: "325OakGBLFNoSim"}`, read the camera back right
  before the screenshot and refuse the shot when it is more than 50 m off the lot.

| id | Claim | Tag |
|---|---|---|
| V-063-13 | Every build resource of moved lot 325Oak is in the WN pack under the same instance; lot-local bodies equal the source or a CAW re-encode | verified (file diff) |
| I-063-6 | The render shots show the household lot 42_vacant, not 325Oak; carried moved lots draw buildings | inferred (shot contents); the read-back job above confirms |

**Imposter models are lot-local [verified, file decode, WN pack].** `0x01661233` is an RCOL with MODL, two MLOD, VBUF
(stride 24, f32 position first), IBUF, VRTF. 325Oak (moved +2048 m): 4,173 vertices in x -0.5..30.5, y -1.55..12.83,
z -0.5..40.5 (its 30 x 40 lot), equal to the MODL box; Setra `0x464D003FD337A500` (unmoved): 1,668 vertices in
-0.5..20.5 / -0.5..30.5 (its 20 x 30 lot). All 1,163 imposter models of the 461 lots: every non-empty MODL box lies within
200 m of 0 (pond and holiday-light models with no geometry carry an empty FLT_MAX box). The five images are
textures. The show path builds its keys from the lot id alone (docs/021 §2), so no world-level imposter index or cell key
exists to rewrite. `translateLot` needs no imposter rule. The zoomed-out shot "render-1-2000-1200-east" (camera
x 2274 -> 2434) shows imposters drawn on lots past 2048 m. If world view misses some, the cause lies outside the
carried data, for example lot scoring or the camera pose problem above [inferred].

**World-view check of the quadrants (2026-11-28) [verified, file decode; the shot mapping is inferred].**

- **Champs quadrant (1-1) is empty by choice:** docs/004 picked "V1 Champs Les Sims - Unpopulated Empty" (MTS 685445).
  None of its 62 source lots has wall data (`0x312E7545` 264 bytes = empty), and they hold 0-3 objects. Their imposter
  models are 2,044-byte flat plates. The WN pack carries them unchanged: all 62 main imposter images are byte-identical
  to the source. The flat tan squares are these lots as the source made them.
- **Imposter keys complete for 461 of 461 lots:** model plus the four lot images, main image DDS (DXT5). Each model's
  material names its own lot's images. The pond image `0x001DA7E9` is absent for most lots in the source as well.
  No Champs main image averages to purple, so the purple lots are not an imposter image fault. Next suspect: per-lot
  terrain paint (CAW-written blocks of `0x9063660D`, paint layers joined 46 of 256) naming a layer whose texture is
  missing [inferred, open].
- **Plain green squares in the GSV quadrant:** the blank-named GSV lots (e.g. `0x82FE00E899A5A7F0` x 2648 z 762,
  `0x82FE00E899A5A840`) are empty in the source: 264-byte wall data, 2,044-byte imposter.
- A populated France world is the fix for empty Champs lots (a source change, not a stitcher bug).

**Beaches inland (2026-11-28) [verified, file decode].** The sea level sits in each world's sea record `0xB074ACE6`
(u16 version, f32 level at +2; the CAW host's `GetSeaLevel` read 28.07357 for Great Sunset Valley, the same value).
Read values vs the `--sea` estimates of docs/004 §3.6: Isla Paradiso Bridges 27.38 (estimate 20), Champs / France 25.18 (23),
Great Sunset Valley 28.07 (29), Setra 10.00 (9.5). With the estimates, Isla Paradiso was lifted 9 m while the stitched sea
stayed at 29 m, so its coast ended 7.4 m above the water: in the source, its beach lots sit 0.2-1.5 m above the sea
(80_BeachLocal 27.62, 6HI_Cay 28.15, 79_BeachSurf 28.90), and in WN 7.6-8.9 m above it. Champs sat 2.2 m high and
Great Sunset Valley 0.9 m low. Fix: `loadWorld` reads the sea record and `--sea` only overrides it, with a warning
when an override is 0.5 m off the file. Stitched sea = the highest source sea (28.07 m), lifts +0.69 / +2.89 / 0 /
+18.07 m; each lot keeps its source height above the water (80_BeachLocal 0.24 m, 79_BeachSurf 1.52 m). The CAW
job must set the sea to 28.0736 m, not 29.

**Coast gate (2026-11-28) [verified, runs].** `coastGate` in `world-stitch.ts` runs on every stitch and fails it with the lot
ids: each kept lot whose lowest terrain is within 0.5 m of its source sea record, or whose name says beach / sand / cay /
shore / pier / dock / cove, must keep its height above the water within 1 m after stitching. Self-check: a synthetic
shoreline lot passes with the file sea levels and fails at 2 m off with a wrong `--sea`. On the four current sources
(Isla Paradiso Bridges, Champs Empty, Great Sunset Valley, Setra; layout 3,2,0,1), the old estimates fail 29 of 43 coast
lots (28 Isla Paradiso, e.g. 80_BeachLocal -4.77 -> +2.61 m, and 1 Champs). The file sea levels pass 44 of 44. With France in
1-1 it also passes 44 of 44. The lot ids (461) and the object ids of the 543 object lists (59,823) are unique.

**Quadrant 1-1 swapped to EA France (2026-11-28).** docs/004 §1 chose "V1 Champs Les Sims - Unpopulated Empty" because it
ships CAW source files (`Lots/`, `Layers/`) and the brief asked for MTS worlds. Its 62 lots hold no buildings (above). EA's
`France.world` (World Adventures, copied into `game-copy/worlds/france/`) has the same 2048 m heightmap and sea record
(25.18 m), and 60 lots: 53 with wall data, all 60 with an imposter [verified]. Stitch (layout 3,2,0,1, sea levels from the
files): 461 lot ids, no duplicate; 59,823 lot object ids, no duplicate; 459 lots carried (2 seam drops as before); 256
blank names set; coast gate 44 of 44.
Destination content, kept as is [verified names and classes; behaviour in a home world inferred]:
- Base camps: BaseCamp_329RueDesMargs, RosesMIniCamp, TulipMiniCamp.
- Tomb lots: Cemetary_1000RueDesTulips, FaerieTomb_01, FaerieTomb_02, CelticMound, Louvre_2200BlvdCeleste,
  104RueDesRoses_Town_Tomb.
- Lots with tomb objects: ChateauLandgraab, abandonedNectary, others.
- Tomb and adventure objects: `TombObjects.*` (FloorSwitch 142, FloorTrap 141, PushableStatue 177, TombRoomMarker 354,
  TreasureSpawnPoint 171, treasure chests 79, sarcophagi 21 and others).
- The nectary lots: NectarMaker 7, nectar racks.

These are WA script classes that a home world with WA installed can load. None was dropped. A base camp in a home world
is expected to be an ordinary community lot without its travel role [inferred; the render job shows the lots load].

**WN2 pack (2026-11-28) [verified].** CAW job `stitched-4096-wn2` (`tools/caw/jobs/stitched-4096-wn2.json`, CAW-4096 copy, hold
file set) PASSED. Run 1 made the terrain from the PNG. Run 2 opened with lots=459, set the sea to 28.0736 m and rebuilt
routing (`rebuilt=1`), and the save took 432 s. MEM PASS: peak committed 2,277 MB, LAA in effect. CAW rewrote all 459 lots
under its own names. Our 459 injected files were moved aside (CAW files win per id), then packed with `world-pack.ts pack`:
`AtlasCawStitchedWN2_4096.world` holds 35,383 resources (393.0 MB). Lot index: 459 of 459 lot records listed (kind 1),
2 headers byte-identical. Lot routing 459 of 459. Wall data per quadrant: Setra 108 of 129, Great Sunset Valley 62 of 169,
Isla Paradiso 62 of 101, France 53 of 60. Imposters 459 of 459. Sea record 28.0736 m.
