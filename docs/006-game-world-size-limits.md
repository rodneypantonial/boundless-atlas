# 006. Game side: what a 4096 m and an 8192 m world hits in TS3W.exe (2026-11-26)

Follow-up to docs/005 (CAW side done). Static analysis only, on our own copy of `TS3W.exe` (Steam 1.67, image base
`0x400000`): disassembly of the listed sites with a capstone script, byte and constant scans over the whole image,
and a grep of the decompiled script assemblies. No game run, no leaked source, the install was not touched. No
decompiled code or EA bytes are quoted. EA 1.69 was not read.

Inputs: sims3-modernization docs/320 §1 (cap inventory, ledger §575), docs/99 and docs/100 (routing graph R and
water grid G), docs/321 and docs/323 (limits in our own code). docs/326 was named as an input but does not exist
in that checkout.

Tags: **[verified]** = read in the disassembly, bytes or decompiled code of our copy in this pass;
**[verified 320]** = verified in docs/320 and not re-read here; **[inferred]**; **[community]**.

## 0. Verdict

| World | Load | Run | Why |
|---|---|---|---|
| 4096 m | **go for a test load** (static) (corrected 2026-11-26: thin 4096 m load crashes at `0xC2C1B5`, empty world never leaves the loading screen; see docs/014, docs/017 §2.2, §3) | open: memory and scene culling | No size compare, fixed table or 16-bit field breaks at 4096 m. Three limits sit exactly at 4096 m and all fit (physics root, paint tile index, routing node chunk field). One ini line is wanted (scene quadtree). The world origin must be (0, 0). |
| 8192 m | **no-go without patches** | no-go | Physics tree drops every shape past 4096 m; terrain paint cannot address 3/4 of the world; the routing node holds only 14 bits of chunk index (4096 m); terrain grids alone need several hundred MB in a 32-bit process. |

No static pass can give the two things that decide 4096 m in practice: address space with lots and Sims loaded,
and frame cost. Both need the load job of PLAN task 2.

## 1. Limit list

"Fails" means wrong behaviour or a crash, not cost. Owner: **Atlas** = cap or streaming work here;
**S3M** = performance-only, note for sims3-modernization.

| # | Limit | Where | 4096 m | 8192 m | Patch idea | Owner | Tag |
|---|---|---|---|---|---|---|---|
| 1 | World bounds resource 0x90624C1B | reader `0xC65E00` (id pushed at `0xC65E0F`): min x / z as f32 into `WM+0xB4` / `+0xB8`, size x / z as u32 metres into `WM+0xCC` / `+0xD0` (`0xC65E92..0xC65EF7`); no compare on the size; version word only gates later fields (`0xC65F07`, `0xC6604C`, `0xC660E9`). Max = min + size as a 32-bit multiply with unsigned fix-up (`0xC62663..0xC626B1`) | fits | fits | none | - | [verified] |
| 2 | Physics loose quadtree root | constant 4096.0f at `0xFEFBCC` (file offset `0xBEFBCC`), one reader in the whole image (`0x682337`), passed to the tree build `0x681A70` (one caller). Insert `0x6818F0` tests the shape box against 0 and the root size on every axis; outside: counter `+0x14` goes up, returns false, shape is not in the tree. Both callers (`0x6819C1`, `0x682470`) pass the result up without acting on it | fits **only if the world minimum is (0, 0)** and nothing lies on the far edge | **fails**: every shape with a coordinate above 4096 or below 0 is dropped | 4096 m: none. Larger: 4-byte data edit at `0xFEFBCC` (8192.0f / 16384.0f), or a hook at `0x682337` that passes the next power of two above the world maximum. Depth stays 11 levels, so leaves double in size | Atlas | constant, single reader and reject [verified]; what a dropped shape breaks (ray tests, picking) [inferred] |
| 3 | Terrain paint (blend) map 0x3D8632D0, tile index | loader `0xC238E0`: index built from two bytes (`0xC23BD4..0xC23BE1`), then checked against the tile count (`0xC23BE3`, skip when not below). Tile count = ceil(w / 16) x ceil(h / 16) as 32-bit (`0xC23880`) | fits exactly (65,536 tiles, last index 65,535) | **fails softly**: only the first 65,536 of 262,144 tiles can be named; the rest stay unpainted. No out-of-range write (the check holds) | wider index needs the format, this loader, the saver `0xC22A70` and the CAW writer (docs/005 §4) changed together. Cheaper: several paint maps, one per 4096 m region (streaming design) | Atlas | [verified] loader; unpainted look [inferred] |
| 4 | Scene quadtree (renderer culling) | build `0xEC9CD0`: default box from 2048.0f at `0x10795A8` (read at `0xEC9D23`), depth 6 (`0xEC9D49`), then the config key `SceneQuadTree` (`0x10F575C`, parsed by `0x58B160`) may replace it. Never sized from the world | no failure; objects past 2048 m pile into edge nodes, so culling gets slow | same, worse | ini line `SceneQuadTree=4096,512,7` (8192: `8192,512,8`), no code patch. Unbounded: hook after `0xEC9D4E` to set the box from the world bounds | Atlas (ini in the test kit); cost S3M | constant, key and parse [verified]; ini section and frame cost [inferred] |
| 5 | Routing graph R 0x05CD4BB3, chunk index (corrected, docs/008 §0) (corrected 2026-11-26: the 14-bit field sits in the lot portal record (class `0xFED048`), not the planner node; 3 writers and 7 readers, see docs/010 section 1, 1.1) | 32 m chunks; the planner's search node packs chunk in **14 bits**, waypoint in 10, flags in 8 at node `+0x4C` (writer `0x6213E9..0x621422`, readers `0x63DC60`, `0x654E83`, `0x655514`, `0x65C47C`, `0x65C786`, `0x65CA9B`); other forms are 16-bit (`0x6212D6..0x6212FE`, map keys, 0xFFFF marker, docs/99) | **fits exactly** (128 x 128 = 16,384 chunks, last index 16,383) | **fails**: chunk numbers above 16,383 are cut, the planner reads the wrong chunk | docs/008 §2.3: widen the field, 64 m chunks, or one graph per 4096 m region | Atlas | [verified]; marker collision at 65,535 [inferred] |
| 6 | Routing road resource 0x9063660E (corrected 2026-11-26: six u16 counts in the file, link id u16 1-based over lists 1-4 combined, so the combined total binds first; see docs/004 §3.7) | loader `0xB80E40` (id pushed at `0xB80EE8`): seven list counts are read and looped as 16-bit values (`0xB810C5`, `0xB811DE`, `0xB8131C`, `0xB81439`, `0xB81559`, `0xB816AC`, `0xB81C8E`) | fits unless one list passes 65,535 entries; the stitcher must check | same check, 4x more likely | stitcher check and refuse; no game patch | Atlas (stitcher rule) | counts [verified]; which list is roads, intersections etc. [inferred] |
| 7 | Routing quadtrees (footprints) | get-or-create `0x62F8A0` per lot and level (level + 4 must be <= 16, `0x62F8C6`); box comes from a virtual call on the lot object plus a margin (`0x62F9B1..0x62FA2D`); init `0x6646F0` derives the depth from the box and the cell size with 32-bit math (`0x664736..0x66496F`) | fits | fits | none | cost S3M (docs/676 §15: segment tests walk every crossed cell) | sizing [verified]; node key width unread [inferred] |
| 8 | Lot hash grid | lookup `0xC688A0`: key = z cell << 16 \| x cell, cell size from `WM+0x1D0`, origin from the world minimum | fits | fits while there are fewer than 65,536 cells per side | none | - | key [verified]; cell size value unread [inferred] |
| 9 | Lot ids and lot count | ids are 64-bit; managed code has no lot count constant | fits | fits | none | - | [verified 320, docs/005]; managed grep [verified] |
| 10 | Terrain cell grid and heightmap 0x2AD195F2 | grid sized from WTXT 0x9063660D, lookups return null outside (docs/320); per-256 m resource key = z << 16 + x in metres, no mask (`0xC2EDF2..0xC2EDF8`) | fits; **WTXT must be grown with the world** | fits (key good to 65,535 m) | none; stitcher / CAW writes the right WTXT | Atlas (world file check) | key [verified]; grid sizing [verified 320]; callers' null handling [inferred] |
| 11 | Water grid G, 0x044735DD, 0x06DC847E | sized from the world; growable vectors (docs/320, docs/100) | fits; ~1.05 M cells, build ~2-3 s | fits; ~4.2 M cells, build ~10 s | none | build time S3M (docs/100 §13) | [verified 320]; times [inferred] |
| 12 | Camera and map view (corrected 2026-11-26: clamp found in `0x976FC0`, bounds inset 50 m; see docs/021 §8) | position checks read `WM+0xB4..+0xC4`; no 2048 / 4096 constant in the camera code; the clamp routine itself is still not found | no limit found | no limit found | none known | Atlas, open | [verified 320] checks; clamp [inferred] |
| 13 | Managed code | no 2048 / 4096 / 8192 / 32767 / 65535 used with positions, lots, terrain, camera or map in ScriptCore, SimIFace, Sims3GameplaySystems, Sims3GameplayObjects, UI; no 16-bit position field; the only bounds API is `World.GetTerrainExtents` (a float Rect; users `GameObject.cs:7920`, `Lot.cs:5511`, `LotManager.cs:2639`, `SeasonsManager.cs:793`, `:1367`, `GoOutsideWorld.cs:23`) | fits | fits | none | - | [verified] grep |
| 14 | Other fixed constants | whole-image scan for 2048, 4096, 8192, 16384, 32767, 32768, 65535, 65536 as f32 / f64 with code references (§2) | nothing new on the world path | nothing new | - | - | scan [verified]; classification partly [inferred] |
| 15 | Float precision | positions are f32: step 0.00024 m at 2048-4096 m, 0.00049 m at 4096-8192 m, 0.001 m up to 16 km | fine | fine | none | - | arithmetic; no fixed-point world coordinate found (§2) [inferred] |
| 16 | Streaming and LOD distances | lot LOD, terrain LOD and clip distances are config and camera driven, not derived from the world size (strings `lodDistances`, `farClip`, `ForceHighLODObjects`; four distances in 0x90624C1B from version 5, `0xC66065..0xC660E2`) | no limit | no limit | none | cost S3M | strings and reader [verified]; "not size derived" [inferred] |
| 17 | Memory at load | §3 | +0.5-1.35 GB over a 2048 m world, mostly from lots and Sims, not terrain | terrain, routing and water grids alone ~+0.3-0.5 GB before any lot | region streaming (docs/320 §7) | Atlas streaming; S3M far models | [inferred] |

### Requirements this puts on the world file (stitcher and CAW checks)

- World minimum x and z = 0 (row 2). A negative or shifted origin loses physics shapes at any size.
- WTXT grown to the world size (row 10).
- Each 0x9063660E list under 65,536 entries (row 6).
- Nothing placed on the last metre row (x or z = 4096): a shape that pokes past the root box is dropped (row 2).

## 2. Constant scan (row 14)

Every f32 / f64 copy of the listed values in the data sections was located and its code references counted by
address match in the code section.

- 2048.0f: 2 references. `0xEC9D23` (row 4) and `0xC675EA` (a flat 2048 written to `WM+0xC4` when a feature test
  passes; docs/320 calls it the houseboat strip, not a size cap).
- 4096.0f: 33 references. `0x682337` (row 2); `0x810B4B`, `0x811B55` (64 m squared-distance tests, docs/320);
  20 in `0xC38000..0xC40000` (wall cutout textures and wall UVs, docs/320); the rest (`0x6EB7DA`, `0x8A4937`,
  `0x8A55CB`, `0xA5E156`, `0xA5F3B4`, `0xA7E634`, `0xA859BD`) sit in vector and fixed-point pixel code with no
  read of the world object. [inferred] not world size; not traced to a caller.
- 8192.0, 16384.0: only in the `0xEE..0xF6` library range (math / codec code).
- 32767.0f: 16 references, all scale a value by 32767 into a 16-bit store (`0x6D590B`, `0xA86A55..0xA87C43`,
  `0x8A4506..0x8A5AC0`). [inferred] unit vectors and weights, the usual packed-normal pattern; a world position
  packed this way would already break at 1 m, so these cannot be positions.
- 1 / 65536 as f32: 216 references, used as a small tolerance in compares (sample read: `0x6470A0`, routing).
  Not fixed-point coordinates.

Not covered: integer immediates (0x800, 0x1000) are too common to scan; 16-bit integer stores were read only in
the functions named in §1.

## 3. Memory (row 17, all [inferred])

| Item | 2048 m | 4096 m | 8192 m |
|---|---|---|---|
| Height samples (2 bytes each, file size; the in-game copy may be larger) | 8.4 MB | 33.6 MB | 134 MB |
| Water grid G (~16 bytes per 4 m cell) | ~4 MB | ~17 MB | ~67 MB |
| Routing graph R | < 1 MB | ~3 MB | ~12 MB |
| Paint layers (up to 16 MB each at 4096 m) | 4 MB each | 16 MB each | capped by row 3 |
| Terrain chunk meshes near the camera | camera bound | camera bound | camera bound |
| Lots, objects, Sims, save buffers (docs/320 §4.3) | baseline | +0.4-1.2 GB if filled like four towns | not viable resident |

With ~1.5-1.7 GB free after 10 minutes on a 2048 m world (docs/320 §4), a filled 4096 m world starts with
~0.4-1.1 GB free. An empty or thin 4096 m world costs well under 200 MB extra and is the right first load.
8192 m needs region streaming before it is worth loading with content.

## 4. Top blockers

4096 m:
1. Memory once the world is filled (row 17). Not a load blocker for a thin world.
2. Scene quadtree left at 2048 m (row 4): add the ini line before judging frame times.
3. World origin and edge rule for the physics tree (row 2): a world file check, not a patch.

8192 m:
1. Physics root `0xFEFBCC` (row 2): patchable in 4 bytes.
2. Paint tile index `0xC23BD4` (row 3): format change or per-region maps.
3. Routing node chunk field, 14 bits (row 5): docs/008 §2.3.
4. Memory (row 17).

## 5. Open

1. One load of a thin 4096 m world on the baseline: physics reject counter (tree `+0x14`) stays 0, far-corner
   camera pose renders, free address space after load.
2. Camera clamp routine and the minimap: still not found (docs/320 gap). (corrected 2026-11-26: clamp found in `0x976FC0`, docs/021 §8)
3. What a physics reject breaks: read the query side (`0x68115A` ray walk) and who adds shapes.
4. Callers of the null terrain-cell lookup (`0xC2A470`, `0xC2A4B0`).
5. Routing quadtree node key width; lot hash grid cell size (`WM+0x1D0`).
6. The 4096.0f and 32767.0f sites of §2 that were classified by pattern only.
7. Which list of 0x9063660E is which, so the stitcher can report counts by name.
8. EA 1.69: none of the addresses were checked there.
9. Whether the world is loaded when the physics tree is built (`0x6822B0`, caller `0x686ACA`); decides between
   the data edit and the hook for row 2.

## 6. Claims

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-006-1 | The bounds reader stores u32 metres with no size compare | `0xC65E0F..0xC66115` | verified |
| V-006-2 | The physics root 4096.0f at `0xFEFBCC` has one reader, `0x682337` | address scan of the code section | verified |
| V-006-3 | Physics insert `0x6818F0` drops a shape outside [0, root] and both callers ignore that | `0x6818F0..0x68196D`, `0x6819C1`, `0x682470` | verified |
| V-006-4 | The paint tile index is two bytes and is range-checked against the tile count | `0xC23BD4..0xC23BE6`, `0xC23880` | verified |
| V-006-5 | The scene quadtree default is 2048 m, depth 6, replaceable by the `SceneQuadTree` key | `0xEC9D23..0xEC9D4E` | verified |
| V-006-6 | The road resource loader uses 16-bit list counts | `0xB80EE8..0xB81C8E` | verified |
| V-006-7 | Routing quadtree boxes come from the lot object, depth from the box | `0x62F8A0`, `0x6646F0` | verified |
| V-006-8 | The lot hash key and the terrain cell resource key pack two 16-bit halves without a mask | `0xC688E9..0xC6891F`, `0xC2EDF2..0xC2EDF8` | verified |
| V-006-9 | Managed code has no world-size constant and no 16-bit position | grep of the decompiled assemblies | verified |
| I-006-1 | A 4096 m world with origin (0, 0) loads without a code patch (corrected 2026-11-26: does not hold, see docs/014, docs/017 §2.2) | rows 1-13 | inferred, check: Open 1 |
| I-006-2 | At 8192 m the last routing chunk index collides with the 0xFFFF marker (the first limit is the 14-bit node field, docs/008 V-008-1) (corrected 2026-11-26: the 14-bit field is in the lot portal record, docs/010 §1) | docs/99 key layout | inferred |
| I-006-3 | A dropped physics shape is invisible to ray tests and picking | V-006-3 | inferred, check: Open 3 |
| I-006-4 | The 32767.0f and remaining 4096.0f sites are not world coordinates | §2 pattern read | inferred, check: Open 6 |
| I-006-5 | Memory figures of §3 | docs/320 §4.3, file sizes | inferred |

## 7. How this was done

A capstone script over the mapped image: disassembly at a given address, address-match reference scan, call
scan, constant scan in the data sections, string scan. It lived in a session scratch folder and takes minutes to
rewrite. Ghidra was not started (machine under load).

The 8192 m patch plan is docs/008.
