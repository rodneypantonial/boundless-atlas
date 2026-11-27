# 004. Stitched test world: four Mod The Sims worlds joined into one (2026-11-26)

Second route to the large test world, next to the hand build of docs/003. Rodney's decision (2026-11-26): the large
test world may be built by downloading four worlds from Mod The Sims (MTS) and joining them into one bigger world
(4 x 2048 m -> 4096 m, or four smaller ones -> 2048 m), with the seams stitched where needed.

Candidate pages were read on 2026-11-26; five archives were downloaded into the ignored `game-copy/worlds/` folder of
the sims3-modernization checkout and only their size fields, heightmaps and lot records were read. **Update, same
day:** Rodney chose the recommended four; step 1 of the stitcher is built (`tools/world-stitch.ts`) and was run on
them (§3.6). The PNG went through CAW (§8). **Step 2 is built and run** (§3.7): paint map, mask, roads, bounds,
cell keys, lot ids and layer object lists decode and carry across as files; the joined paint header and the object
transforms are blocked on two blocks that are not decoded. **11-27 (§8.2):** imposter keys carried; the 461-lot CAW job ran
and stopped at lot 184 (CAW refused it); rerun, pack and the first game load are next. No game run yet.
No creator or EA file is in this repo, and none may be committed or published.

Tags: **[verified]** = read from the downloaded file or from our own decode / disassembly; **[page]** = stated on the
creator's MTS page, not checked; **[inferred]**; **[community]**.

## 0. Short answer

1. **MTS has no set of four flat, empty worlds of one size.** The flat, empty worlds are small (256 m and 1024 m);
   the 2048 m worlds are hilly or are edits of EA worlds. Two page sizes were wrong when measured: "(Bigger)
   Builder's Island" is 1024 m (page: "large"), "Petlandia - Empty" is 512 m (page: 1024).
2. **Recommended four, all 2048 m -> one 4096 m world:** Isla Paradiso (Bridges), Champs Les Sims (Unpopulated
   Empty, comes with CAW source files), Great Sunset Valley, Setra. Spare: (Bigger) Builder's Island (1024 m, the only
   truly flat one). All five are downloaded (§2). **Chosen by Rodney on 2026-11-26** (the eight packs are fine).
3. **Stitching in two steps.** Step 1 (small, mostly existing code): stitch the four heightmaps into one PNG with
   blended seams, create the world from it in CAW, and re-place the lots as empty lots from the four lot tables.
   Step 2 (needs decode work first): carry terrain paint, roads, objects and built lots across. Routing is always
   rebuilt by CAW, never merged.
4. **Step 1 is built and run:** best placement Setra (0,0), Great Sunset Valley (1,0), Isla Paradiso (0,1), Champs Les
   Sims (1,1); mean seam mismatch 31.4 m before blending; 461 of 463 lots kept (§3.6). The sea levels it used are
   estimates.
5. **A 4096 m result needs the CAW size gate lifted** (docs/002 §2.2) and is unproven. A 2048 m result needs four
   1024 m worlds, which MTS does not have; four copies of the 1024 m spare would work but give one layout four
   times.
6. **Cheaper options that give the same test value** are listed in §5 (not chosen): a flat quadrant
   costs nothing (stock CAW or our generator), and the emptied EA worlds on MTS are saves, not worlds.

## 1. Candidates

Sizes marked [verified] were read from the bounds resource 0x90624C1B and the heightmap 0x2AD195F2 of the downloaded
file. Heights in metres are raw sample x the heightmap's scale field [inferred, §6 Q7].

| # | World, creator | URL | Size | Terrain | Lots | Packs | Terms (page) | Got |
|---|---|---|---|---|---|---|---|---|
| 1 | Isla Paradiso, Bridges - WA (skzmyg; EA world with routing fixes by ellacharmed) | https://modthesims.info/d/700495 | 2048 [verified] | islands; all four edges are sea floor (median 0.2-0.8 m, max 20 m); heightmap identical to EA's Isla Paradiso [verified] | 101 [verified]; houseboats and ports removed [page] | IP, WA | none stated | yes |
| 2 | Champs Les Sims, V1 Unpopulated Empty (skzmyg) | https://modthesims.info/d/685445 | 2048 [verified] | hilly; heightmap identical to EA's France [verified]; west edge nearly level (19.5-22.5 m), other edges 16-178 m | 62 [page]; 62 `.lot` files [verified] | WA, AMB, GEN, SEA, UNI [page] | "please don't reupload the empty CAW file"; credit the post | yes |
| 3 | Great Sunset Valley 1.1 (xXSpejderpigenXx) | https://modthesims.info/d/693640 | 2048 [verified] | Sunset Valley with flattened farm area; west edge sea (median 0 m), north edge 0-42 m, south and east edges hills up to 223 m | 169 lot records [verified]; page says 131 | base game | "give me proper credit by linking to this page" | yes |
| 4 | Setra (Pyronium3) | https://modthesims.info/download.php?t=468182 | 2048 [verified] | desert city; east edge sea floor (0-4.7 m), west edge 10-96 m (median 12.5), north 0-144 m, south 0-103 m; highest point 167 m | 131 [verified], 18 empty; 92 Sims [page] | WA, AMB, LN, GEN, PETS | none stated | yes |
| 5 | (Bigger) Builder's Island (QBUILDERZ) | https://modthesims.info/d/546927 | **1024** [verified] | flat island; edges 1.2-8.6 m, highest point 46 m | none | base game | no pay sites, no Exchange, no claiming as own | yes (spare) |
| 6 | Finnington (armiel) | https://modthesims.info/d/441238 | "medium" [page] | flat lots, beach, one mountain | 73 empty | WA, AMB, LN | "You may rip off, tear apart, re-use ... my content"; no re-upload as is | no |
| 7 | Builder's Island - DIY (armiel) | https://modthesims.info/d/419136 | 256 [verified] | "perfectly flat" island | none | base game | same as 6 | read, then removed |
| 8 | Petlandia - Empty (M4BCreators) | https://modthesims.info/d/608150 | 512 [verified] | low island, edges 0-0.4 m | 44 empty | Pets | policy link only | read, then removed |

Looked at and dropped: Castle Island (Volvenom, 525625; small, one mountain, but has CAW source files), Build Avalon
and the DIY kits by bakafox (480732, 480740, 480748, 480410, 388263; medium or small islands, five to six packs;
"may alter ... for your personal use"), Builder's Island (armiel, 403308; tiny), and the "EMPTIED" / "CLEANED" EA
worlds by Lea.Sikora (549087, 556096, 557213, 556431): those downloads are **saves** (`.sims3`), not world files, so
they add nothing to a stitch (§5).

All listed terms allow private modification. None of the worlds may be re-uploaded; we never commit or publish them
or a stitched world made from them. A stitched world stays a local test asset.

### 1.1 Why these four

- Same size (2048 m), so the quadrants tile without resampling.
- World 1 has sea on all four edges and world 3 on one edge: every seam that touches them is under water or close to
  it, which needs the least smoothing and no road join.
- World 2 brings CAW source files (`.world` + `Layers/` + `Lots/` + settings), the only candidate where layers and
  lots can be read in the editor's own form.
- Worlds 3 and 4 bring many lots (131 each) and world 4 a populated city: content for the far-Sim rings.
- "Mostly flat" is **not** met by worlds 2-4. It matters only near the seams; the layout step (§3.2) picks the
  placement with the lowest edge mismatch.

The placement is decided by the tool from all 24 arrangements (§3.6); the hand-picked layout of the first draft was
not the best one. "East", "west", "north" and "south" in this doc mean x max, x 0, z 0 and z max; which way they
point on the in-game map is not checked.

## 2. Downloads

MTS file links answered without a login on 2026-11-26 (`getfile.php` redirects to the file host) [verified]. Three
archives were fetched that way; two (Isla Paradiso, Setra) through the sims3-modernization `tools/mts-helper` CLI in
Rodney's own logged-in browser, as the coordinator relayed. Each world sits in its own folder under
`game-copy/worlds/<name>/` of the sims3-modernization checkout (`game-copy/` is ignored there [verified]), archives
unpacked into `<name>/extracted/`. Nothing from them was executed.

| Folder | Archive | Bytes | sha256 |
|---|---|---:|---|
| `isla-paradiso-bridges` | `Isla Paradiso - Bridges - WA.rar` | 74,592,795 | `89b702bd16990b7b246aabe409fc258306fa2bc40b6fa591d41506d646a795fa` |
| `champs-les-sims-empty` | `V1-ChampsLesSims-UnpopulatedEmpty.zip` | 97,801,974 | `82293aefd08afb989284c267ca107ab9b47b4110383893edf1884a8e25cd864a` |
| `great-sunset-valley` | `GreatSunsetValley1.1.zip` | 79,508,650 | `d92cecb10600686f60f76403cb0052671b4422da25e5fc73c64d1a4cfd923efa` |
| `setra` | `SetrabyPyronium3.part01.rar` .. `part09.rar` | 82,762,815 | part01 `86071a83b6e1bcc0000343c9c79d4b6d4b5a0c11c88a1820580f4bf05cd55dd5` (all nine in the handoff) |
| `bigger-builders-island` | `(Bigger)BuildersIsland.zip` | 10,439,446 | `517823d7ae35775b92d72785d1afc5cfc2be03751d3adc5697c2462f2317eb9a` |

- Setra is a nine-part RAR; 7-Zip was installed with winget (the coordinator relayed that tool installs are allowed)
  and unpacked it into `game-copy/worlds/setra/extracted/`.
- Petlandia - Empty and Builder's Island - DIY were downloaded for the size check and deleted again (too small).

## 3. Stitching design

### 3.1 What is known about the inputs

| Piece | Resource | State of our decode | Tag |
|---|---|---|---|
| A Sims3Pack world | header `TS3Pack`, XML part list, then the parts; the largest part is the world package | unpacked by a scratch script for this doc | [verified] on 5 files |
| World size | 0x90624C1B: min x / z f32, size x / z u32 at +10 / +14; 0x06CE4804: size at +28 / +32 | read and written by `world-gen.ts` | [verified] |
| Heightmap | 0x2AD195F2: u32 w, u32 h (size + 1), f32 scale, f32, u32, u16 samples row by row; row = z, column = x; metres = sample x scale | read and grown by `world-gen.ts`; read by `world-stitch.ts` | [verified], units and orientation V-004-5 |
| Terrain cells | 0x033B2B66 / 0xAE39399F, one set per 256 m cell (64 / 128 at 2048 m); instance low 32 bits = z << 16 \| x in metres, repeated at body +20 of 0x033B2B66 | instance scheme known; body not decoded | scheme [verified]; bounds inside are cell-local (V-004-7) |
| Cell list | 0x044735DD: n = (size / 256)^2 entries | written by `world-gen.ts` | [verified] |
| Blend (paint) map | 0x3D8632D0: 16 m tiles, two-byte tile index checked against the tile count (docs/002 V-002-11); body in §3.7 | read, written and joined by `world-stitch.ts` | [verified] V-004-9 |
| Paint mask | 0x05DA8AF6: same container, one record, values 0 / 128 / 255 | read, written and joined | [verified] container; meaning of the three values [unknown] |
| Terrain paint header (WTXT) | 0x9063660D: size at +6 / +10, max height at +18, layer list, per-cell records (§3.7) | read; not joined (per-cell block not decoded) | [verified] V-004-10 |
| Routing | 0x05CD4BB3 (32 m chunks), 0x044735DD, 0x06DC847E (4 m grid) | chunk container decoded (`rtdata-decode.ts`); positions inside not | partly |
| Lots | one 0xD063545B per lot (0x90624C1B holds no lot list: its body is 39 bytes): u16 version (45 or 69), 24 bytes, three strings (u32 count + UTF-16, the first is the lot name), f32 x, y, z, f32 rotation, u32 size x, u32 size z; `Lots/*.lot` packages in CAW source form | read by `world-stitch.ts` | [verified] on 463 lots (V-004-6); the position is a corner and the lot id is the resource instance (V-004-12); lot type field [unknown] |
| Roads | 0x9063660E: junctions, pieces, bridge references and road types (§3.7) | read, written and joined | [verified] V-004-11 |
| Sea level | - | not located | [unknown] |
| Objects, trees, spawners | per layer 0x03D86EA4 (name, lot ids) and 0x04A4D951 (object ids and names), in the world package and in `Layers/*.layer`; object data 0x4D1A5589 | lists read; object data not decoded | lists [verified] V-004-14; transforms [unknown] |

`world-gen.ts` is sims3-modernization `tools/world-gen.ts` (grows one world to a larger square; docs/320 §1.5).

### 3.2 Step 1: terrain stitch + empty lots (build this first)

Atlas tool `tools/world-stitch.ts` (**built**; TypeScript, `node`, no dependencies, own small package and RefPack
reader, `--self-check` on synthetic heightmaps with the regex cases). It takes world packages or Sims3Packs directly.
Commands:

1. `info <world>...`: size, height percentiles, lot count, lowest lot heights (helps to estimate the sea level).
2. `layout --sea a,b,c,d <w1> <w2> <w3> <w4>`: score all 24 placements by the mean height mismatch along the four
   inner seams, print the best three.
3. `stitch --out <dir> --sea a,b,c,d [--layout ...] [--seam 96] [--max-height 300] [--slope 0.5] [--smooth 16]
   [--no-carry] <w1> .. <w4>`: write `stitched-<size>.png` (16-bit grey), `lots.csv` (world, quadrant, name, new
   x / y / z, rotation, size, status, id) and `report.txt`, then the step 2 files of §3.7. Without `--layout` it
   takes the best placement. Files are written beside and renamed, because the CAW harness reads them.

Not built (not needed for step 1): a check of the world CAW saves from the PNG; `world-gen.ts check` covers the size
fields.

Heightmap rules:

- **One scale.** Each source has its own scale field (seen: 0.0015 .. 0.0153). Every sample is converted to metres
  (V-004-5), then to the PNG range 0 .. `--max-height`. User-mode CAW offers 100 / 200 / 300 m only (docs/002 §2.2),
  so the default is 300 m and anything higher is clamped: Great Sunset Valley's peaks reach 414 m.
- **One sea level.** Each quadrant is lifted so its sea level lands on the highest of the four (no height goes below
  zero). The sea level field is not found (Q4), so `--sea` gives it per world.
- **Sample grid.** A world of size S has S + 1 samples per side; the stitched map has 2S + 1. The shared seam row
  and column take the mean of the two edges (the centre point the mean of all four).
- **Seam smoothing.** For a seam line, each side is corrected by (seam height - own edge height) x w(d), with w a
  smoothstep from 1 at the seam to 0 at distance B (default 96 m). The x seams are done first, then the z seams, so
  the centre point stays continuous. Mismatch at the provisional layout is up to ~180 m (hill against sea), so B may
  need 200+ m on such a seam; the report prints the steepest slope it created.
- **Seam rules added after the first CAW run (§8).** (a) Sea floor: where the lower edge is under the common sea
  level the seam takes the lower edge, not the mean (full weight from 2 m under), so a sea floor is no longer
  lifted into a straight shelf beside a hill; the hill side runs down to it. (b) `--smooth` (16 m): the seam height
  is a running mean along the seam line, so one side's small relief is not printed onto the other side as stripes.
  (c) `--slope` (0.5 m per m): a line's band widens until the slope the blend **adds** stays under the cap
  (smoothstep peak = 1.5 x difference / band), up to half a quadrant. The cap is on the added slope only: a cliff the
  source world already has at its edge stays.
- **PNG size gate.** CAW takes a 2048-pixel PNG, not 2049, and for a 4096 m world a 4096-pixel PNG through the
  file-swap or the list patch (docs/002 §2.2, I-002-2). The last row and column are dropped on export [inferred from
  V-002-10: CAW allocates size + 1 samples itself].

Lots in step 1:

- Lot position = source position + quadrant offset (0 or S on x and z). Lot ids are regenerated by CAW when the lot
  is created; the tool only emits a table.
- A lot is marked `drop-seam` when the blend moved the terrain under its rectangle by more than 0.05 m (checked
  every 2 m; this replaced the distance test once the rectangle was known, V-004-12); a lot above the max height is
  marked `drop-high`. `x` / `z` in the table are the lot's corner, `id` its 64-bit id.
- A lot keeps its own flat height: after the shift for sea level the terrain under it is unchanged, so the lot fits.
- Lots are created **empty** in CAW: by hand from the table, or by the CAW harness (PLAN task 2) calling
  `World.CreateNewLot`. Buildings come later from the game's lot bin (docs/003 §4.2 does the same).

Roads in step 1: none carried over. Roads are laid in CAW along the old alignments (the terrain still shows the road
beds) and across the seams; seam crossings are new roads or bridges in any case.

Then in CAW: paint (2-3 layers), rebuild routing (`WorldWrap_RebuildRoutingData`), save, export. CAW writes every
resource of §3.1 itself, so step 1 needs **no decode beyond the heightmap and the lot table**.

A stitch run takes under a minute; the CAW part is hand work or harness work and is not estimated here.

### 3.3 Step 2: carry content across (plan; as built: §3.7)

Each item is its own package with a file check; none blocks step 1.

| Item | Method | Needs |
|---|---|---|
| Terrain paint | re-tile 0x3D8632D0 and 0x05DA8AF6: tile index + quadrant offset in tiles (128 per 2048 m) | body decode (Q2); u16 index is full at 4096 m, so no spare |
| Terrain cells | re-key 0x033B2B66 / 0xAE39399F instances by the offset, patch body +20 | whether vertex positions are cell-local (Q3); cells on a seam must be rebuilt by CAW anyway |
| Roads | offset every road node | road resource type and layout (Q5) |
| Objects, trees, spawners | offset the transform of every record in the `.layer` packages; new object ids if the four worlds collide | layer record layout (Q6) |
| Built lots | move through the game's lot bin, or offset the lot records | lot record layout (Q6) |
| Routing | **never merged**: always rebuilt in CAW | - |

At CAW source level (`.world` + `Layers/*.layer` + `Lots/*.lot`) the merge is: one `.world` with the stitched terrain,
the four layer sets copied in under new names with offset transforms, the lot files copied with offset positions and
unique instance ids, then one CAW open, routing rebuild, save and export. Only world 2 ships its source form; the
other three exist as exported packages, where layers and lots are already merged in.

### 3.4 What CAW must re-export

Everything derived: terrain cells and LODs, blend and paint maps, routing graph and 4 m grid, the cell list, the
bounds and the second size copy, the lot list. The tool hands CAW only the PNG and the lot table in step 1.

### 3.5 Game side for a 4096 m result

As docs/002 §5.2: `SceneQuadTree=4096,512,7`, and the two caps that sit exactly at 4096 m (blend tile index, physics
quadtree root). A first 4096 m load is a Boundless Atlas test, not a sims3-modernization one.

### 3.6 First run on the chosen four (2026-11-26)

`stitch --sea 20,23,29,9.5 --seam 96 --max-height 300` on Isla Paradiso Bridges, Champs Les Sims Empty, Great Sunset
Valley, Setra (in that order). Output in `game-copy/worlds/stitched/` of the sims3-modernization checkout (ignored):
`stitched-4096.png` (4096 x 4096, 24 MB), `lots.csv` (463 rows), `report.txt`.

Best placement of 24 (mean seam mismatch 31.4 m; second 35.0 m, worst 88.3 m), quadrant (column x, row z):

| | column 0 (x 0-2048) | column 1 (x 2048-4096) |
|---|---|---|
| row 0 (z 0-2048) | Setra | Great Sunset Valley |
| row 1 (z 2048-4096) | Isla Paradiso Bridges | Champs Les Sims Empty |

| Seam | mean | p95 | max (m) | Reading |
|---|---:|---:|---:|---|
| Setra east / Great Sunset Valley west | 19.5 | 26.3 | 32.7 | sea floor on both sides; the gap is the sea-level lift |
| Isla Paradiso east / Champs Les Sims west | 15.0 | 19.1 | 19.4 | sea floor against a level edge |
| Setra south / Isla Paradiso north | 46.1 | 104.8 | 112.1 | desert hills against sea |
| Great Sunset Valley south / Champs Les Sims north | 44.8 | 127.6 | 166.6 | hills against hills, the worst seam |

- Lifts for the common sea level of 29 m: Setra +19.5 m, Isla Paradiso +9 m, Champs Les Sims +6 m, Great Sunset
  Valley 0.
- Lots: 461 kept, 2 dropped near a seam (one in Setra, one in Isla Paradiso), none above 300 m.
- Clamped at 300 m: 0.37% of the samples (Great Sunset Valley's peaks).
- Steepest step inside the seam bands after blending: 12.6 m per metre. This includes cliffs the source worlds
  already have there; the two hill seams will still need a wider band or hand smoothing in CAW.
- **The sea levels are estimates** [inferred]: set just below the lowest group of land lots of each world (`info`
  prints them; lots at 0-13 m in Isla Paradiso and one at 4.8 m in Great Sunset Valley were read as under-water
  lots). A wrong value floods or dries a whole quadrant; a rerun with corrected values takes under a minute.

### 3.7 Step 2 as built and run (2026-11-26)

`stitch` now also runs step 2 (`carry` in the code) on the same four worlds and layout. Each item is tried on its
own; a reader that meets something it does not expect reports the item as blocked and the others go on. All
formats below were read from the four downloaded worlds and the CAW save of §8, not from a disassembly, unless a
doc is named. Output in `game-copy/worlds/stitched/`: resource bodies in `res/<type>.bin` (unpacked, ready to be
put into a package), tables as CSV, `carry-report.txt`.

| # | Item | Decodes | Carried | Result on the four | Blocked |
|---|---|---|---|---|---|
| 1 | Paint map 0x3D8632D0 | all of it, byte-exact write-back | `res/3D8632D0.bin` (38.6 MB): tile indices recomputed row-major for 256 tiles per row, layers merged by texture | 16 + 13 + 8 + 10 layers -> 46 (limit 256); 235,978 tiles | - |
| 1 | Paint mask 0x05DA8AF6 | container | `res/05DA8AF6.bin` (2.5 MB), re-tiled | 45,226 tiles | meaning of the values |
| 1 | Paint header 0x9063660D | header, layer list (texture key + name), per-cell records | `paint-layers.csv` (joined layer number, texture key, source world and layer) | - | **joined header**: 106 of 256 cell records end in a block that holds layer numbers and is not decoded |
| 2 | Lot records 0xD063545B | position (corner), rotation sense, size, id | `lots.csv` with the id | 463 ids, no duplicate | lot type and the fields after the size (the name of a version 45 record sits there, so Setra's names are empty); built lots (about 36 resource types share a lot's instance) |
| 3 | Roads 0x9063660E | all of it, byte-exact write-back | `res/9063660E.bin` (88 KB): positions moved, ids and road types renumbered | 276 + 64 junctions, 720 + 311 pieces, 11 bridge references, 15 road types; largest count 720 of 65,535 | roads are not joined across the seams; pieces inside a seam band lie on changed terrain |
| 4 | Terrain cells 0x033B2B66, 0xAE39399F | key scheme, key copy at body +20 | `cells.csv`: old and new instance for 768 resources (256 cells) | no key twice | bodies (heights are quantised per world and the quadrants were lifted): CAW rebuilds them |
| 5 | Bounds 0x90624C1B, 0x06CE4804 | version, origin, size | `res/90624C1B.bin`, `res/06CE4804.bin` with size 4096 | origin (0, 0) in all four | 21 and 28 bytes that are not decoded are copied from the first world (Setra) |
| 6 | Layer objects | layer names, lot membership, object ids and names | `objects.csv` (3,611 objects in 84 layers) | no object id shared by two worlds | **transforms**: object data 0x4D1A5589 is not decoded |
| - | Routing | - | never merged | - | CAW rebuilds it |

Format notes (little-endian; "string" = u32 character count + UTF-16):

- **0x3D8632D0 and 0x05DA8AF6.** u32 tag 0xA5FF0300, u32 width, u32 height, u32 16, u32 16, u32 record count
  (0x3D8632D0 repeats the count once more; 0x05DA8AF6 has one record). Per record: u32 size of the rest of the
  record, u32 tile count, u8 record number (= paint layer), then per tile: index high byte, index low byte, flag,
  and one value for the whole tile (flag 1) or 256 values (flag 0). Each record is padded with zero bytes to a
  multiple of 4. The 256 values are one per metre, row = z, column = x (heights under Setra's water paint span
  0-8.3 m in this reading and 0-13.8 m with the axes swapped). A tile that is not listed is empty. This agrees with
  the writer read in docs/005 §3; the padding and the repeated count are new.
- **0x9063660D.** u32 12, u16 0, u32 width, u32 height, u32 1, u32 max height in metres (300 in the CAW save made
  with max height 300; 300 / 450 / 1000 in the downloads), u32 layer count; per layer the texture's type, group
  and 64-bit instance and a string (source path or name); u32 count and per layer a u32 and a display name; u32
  cell count and per 256 m cell: u32 size, u32 x, u32 z, u32 256, u32 256, f32 centre x, f32 centre z, u32 n, n
  layer numbers (one byte each), u32 flag and, when the flag is 1, a block of 7-33 KB that lists layer numbers
  again and then index-like data. That block is the only part not decoded.
- **0x9063660E.** u32 13, five u16 counts, the five lists, a u16 count and the road types. Lists 1 and 2 (road and
  sidewalk junctions): f32 x, f32 z, f32, u32 kind, u8 n, n links. Lists 3 and 4 (road and sidewalk pieces): four
  points as f32 x, z (the piece runs from the first to the last), u32 kind, u8, u8 n (0-2), n links. A link is u8
  slot, u16 id, u8 flag; an id is the 1-based position of a record when lists 1-4 are read as one row. List 5: u32
  piece id, u64 object id, u8 (bridges [inferred]: Setra 8, Isla Paradiso 2, Champs Les Sims 1). A road type is a
  string and seven textures, each two resource keys (32 bytes), two f32 and two strings. The low 16 bits of a kind
  are the 1-based road type (0 = none) [inferred: never above the type count]. Six 16-bit counts appear in the
  file; docs/006 row 6 lists seven count loops in the loader, the seventh is not matched to a field [inferred: the
  seven textures]. Roads carry no height.
- **0x90624C1B.** u16 version (14), f32 min x, f32 min z, u32 size x, u32 size z, then 21 bytes not decoded.
  **0x06CE4804:** size x / z at +28 / +32 of 36 bytes; the CAW save has no such resource, the exported worlds do.
- **Layers.** 0x03D86EA4: u16 4, string name, u32 n, n x (u64 lot id, u32). 0x04A4D951 under the same instance:
  u32 n, n x (u64 object id, string name).

Rules the merge follows (docs/005 §7): offsets are quadrant multiples of 2048 m, so tiles (16 m) and cells (256 m)
stay aligned; a texture two worlds share (here: one granite texture in Great Sunset Valley and Champs Les Sims)
becomes one layer only when that keeps each world's own layer order, otherwise it is listed twice; the tool refuses
more than 256 layers, more than 65,536 tiles, a road list or the sum of road records above 65,535, a world whose
origin is not (0, 0), and a cell key past 65,535 m.

What is still missing before the carried files can be seen in CAW or the game:

1. A package step that puts the `res/*.bin` bodies into the CAW save of §8 (sims3-modernization
   `tools/world-gen.ts` already writes world packages).
2. The joined paint header, which needs the per-cell block decoded (CAW loader `0x101FA0F0`, docs/005 §3) or a
   test of whether CAW rebuilds that block when it is left out.
3. Object transforms (CAW layer saver `0x1006D310`, docs/005) and the lot record tail. **Transforms decoded and whole-lot move built (docs/063, 2026-11-28)**; wiring into `carry` is docs/063 §8.
4. One CAW open of the result, then a routing rebuild.

## 4. Risks

| Risk | Effect | Answer |
|---|---|---|
| Sea level estimates are off | a quadrant sits too low (flooded lots) or too high (dry harbours) | read the real values (Q4, or `World.GetSeaLevel` in the game per world), rerun |
| CAW at 4096 m is unproven (allocation, cell build, memory with four times the terrain) | no world | one cheap CAW run first: flat 4096 PNG through the file swap, save, reopen (docs/002 §7 item 9) |
| Seam slopes between hill and sea | unroutable strips, ugly but harmless | wider band; keep lots and roads away |
| Sea level not found | water at the wrong height in three quadrants | parameter per world until Q4 is answered |
| Four worlds need eight packs between them | none on the test machine (all packs installed) | a pack-free variant uses worlds 3 and 5 only |
| Populated worlds (3, 4) carry EA and creator households | not carried by step 1 at all | populations come from docs/003 §2 |

## 5. Cheaper variants (for Rodney's choice)

- **Flat quadrants cost nothing.** A flat, empty 2048 m map is a stock CAW "new world" from a flat PNG, or our own
  heightmap generator (docs/003 §5). EA also ships one: `GPE8_Future.world` in the installed game is 2048 m with one
  height value in every sample [verified]. A downloaded world adds value only through its lots, roads and terrain
  shape.
- **Emptied EA worlds are already local.** The MTS "EMPTIED" downloads are saves. The EA worlds themselves are in the
  game install; of the 14 there, 9 are 2048 m and 4 are 1536 m (Appaloosa Plains, Moonlight Falls, Sims University,
  Oasis Landing) [verified].
- **Grow instead of stitch.** `world-gen.ts grow --size 4096` already puts one 2048 m world into a 4096 m frame.
  Pasting three more heightmaps into the empty quadrants is a small change to `growHeightmap`, gives the same
  terrain as step 1 without CAW, and leaves the first world's lots, roads and routing intact. The other three
  quadrants then have terrain only.
- **2048 m from four 1024 m:** only one 1024 m world was found (the spare). Four copies of it tile cleanly (all edges
  under 9 m) and stay inside stock CAW limits.

## 6. Open questions

The Ghidra import of `Sims3Common.dll` finished (docs/002 §6), so "Ghidra" below means the existing local project
under `game-copy/caw/ghidra/`; "file" means a decode on the downloaded worlds, no disassembly needed.

| # | Question | Answer from |
|---|---|---|
| Q1 | Heightmap allocation `0x10069BC0` and the per-256 m cell build at 4097 samples: any fixed buffer or 16-bit count? | Ghidra (docs/002 §7 item 1) |
| Q2 | **Answered (docs/005 §3 + file):** body layout in §3.7; the CAW save of §8 holds tile index 65,535 in the two bytes | V-004-9 |
| Q3 | **Answered (file):** cell-local. Two Setra cells at (0, 0) and (1536, 1024) carry the same x / z bounds words (-8192 .. 8192 as 16-bit values, 64 units per metre over 256 m) and differ only in the height words; the cell position is in the instance and at body +20. Heights inside are quantised per world, so a lifted or rescaled quadrant needs its cells rebuilt (CAW does that) | V-004-7; the vertex stream itself is not decoded |
| Q4 | Where is the sea level stored? It is one float per world (`SeaWrap_GetSeaLevel` / `SetSeaLevel`; game: sea object `+0x14`, sims3-modernization docs/121). A file search found no float at a common type and offset in small single resources of the four worlds, and 0x06CE4804 holds none | Ghidra (CAW round 2): the sea object's save path |
| Q5 | **Answered (file):** 0x9063660E, layout in §3.7 | V-004-11 |
| Q6 | **Partly answered (file):** lot id = resource instance, lot position = corner (V-004-12); layer and object id lists in §3.7, no id shared between the four worlds (V-004-14). Open: object transforms (0x4D1A5589) | Ghidra: layer saver `0x1006D310` |
| Q7 | **Answered (file):** yes. The stored lot height equals sample x scale at (row z, column x): median difference 0.00-0.02 m, 90th percentile 0.08-0.16 m over 463 lots in four worlds; with x and z swapped the median is 13-44 m. Sunset Valley's 414 m peak is real in these units | V-004-5 |
| Q8 | Does the file-swap bypass create a 4096 m world, and does CAW drop or need the last PNG row and column? | one CAW run (Rodney or the harness) |
| Q9 | Lot count or id limits in the world's lot list (the stitched world has ~390 lots) | Ghidra (docs/002 §7 item 5) |

## 7. Claims

| ID | Claim | Evidence | Verdict |
|---|---|---|---|
| V-004-1 | Sizes of the downloaded worlds: Isla Paradiso Bridges, Champs Les Sims Empty, Great Sunset Valley 2048 m; (Bigger) Builder's Island 1024 m; Petlandia - Empty 512 m; Builder's Island - DIY 256 m | 0x90624C1B size fields and heightmap dimensions of each file | verified (file) |
| V-004-2 | Champs Les Sims has EA France's heightmap and Isla Paradiso Bridges has EA Isla Paradiso's (same dimensions, scale, range, median, edge ranges and most frequent values) | heightmap statistics of both files | verified (statistics, not a byte compare) |
| V-004-3 | MTS `getfile.php` links served the files without a login on 2026-11-26 | HTTP 302 to the file host, 206 on a range request | verified |
| V-004-4 | `GPE8_Future.world` is 2048 m with a single height value | heightmap of the installed file | verified (file) |
| V-004-5 | Height in metres = raw sample x scale field; heightmap rows are z, columns x | lot heights against the sample under them, 463 lots, four worlds | verified (file) |
| V-004-6 | Lot records are 0xD063545B, one per lot, with name, position, rotation and size as in §3.1 | all 463 records of four worlds parse, sizes within 1..64, positions inside the bounds, heights match the terrain | verified (file); versions 45 and 69 only |
| V-004-7 | Terrain cell bounds are cell-local on x / z | two cells of Setra | verified (two cells); vertex data not decoded |
| V-004-8 | Setra is 2048 m | bounds resource and heightmap | verified (file) |
| V-004-9 | Paint map 0x3D8632D0 and mask 0x05DA8AF6 have the layout of §3.7 | four worlds and one CAW save parse to the last byte; the four write back byte for byte | verified (file) |
| V-004-10 | Paint header 0x9063660D has the layout of §3.7; +18 is the max height | four worlds and one CAW save parse to the last byte; 300 in the save made with max height 300 | verified (file); the per-cell block is not decoded |
| V-004-11 | Road resource 0x9063660E has the layout of §3.7; link ids are 1-based positions over lists 1-4 | four worlds parse to the last byte and write back byte for byte; all 2,644 links are answered by the record they name and lie within 40 m of it; an empty CAW save is the 16 header bytes | verified (file); kind = road type and list 5 = bridges inferred |
| V-004-12 | A lot's position is the corner its rectangle grows from, x = lot.x + u cos r + v sin r, z = lot.z - u sin r + v cos r; the lot id is the resource instance | terrain flat at the lot height to 95% or more: 367 of 463 lots under this reading; a probe of the centre, mirrored and opposite-turn readings reached at most 239; this reading is the best in each of the four worlds; 463 distinct instances | verified (file) |
| V-004-13 | Terrain cell keys of 0x033B2B66 and 0xAE39399F are z << 16 \| x in metres; 0x033B2B66 repeats the key at body +20 | 768 resources of four worlds | verified (file) |
| V-004-14 | Layer lists: 0x03D86EA4 = name and lot ids, 0x04A4D951 = object ids and names | 84 layers, 3,611 objects of four worlds parse to the last byte | verified (file) |
| I-004-4 | Sea levels 20 / 23 / 29 / 9.5 m (Isla Paradiso, Champs Les Sims, Great Sunset Valley, Setra) | lowest group of land lots per world; for Setra and Isla Paradiso also the paint (§8.1) | inferred; not read from any file |
| I-004-5 | Later paint layers lie over earlier ones, so a merge must keep each world's layer order | not checked | inferred |
| I-004-2 | Step 1 needs no decode beyond the heightmap and the lot table, because CAW regenerates every derived resource | docs/002 §3 export path | inferred; the first stitched build confirms |

## 8. CAW run of the stitched heightmap (2026-11-26)

Run by the CAW harness (docs/009 §5, job `tools/caw/jobs/stitched-4096.json`): the 4096 x 4096 PNG of §3 was taken
by CAW at max height 300, the world saved (93.4 MB `.world`, 63 s), closed, reopened in a new CAW start (8.6 s) with
size 4096 x 4096, sea level set to 29 and saved again. Peak private memory 828 MB, peak address space 1.49 GB. No
dialog and no save error [verified, run]. The world was created through the harness host, which skips the New World
dialog, so neither the PNG swap nor the size patch was needed.

| Quadrant | Under water at sea 29 | Reading |
|---|---:|---|
| Setra (x 0-2048, z 0-2048) | 14.5% | dry land, but water stands in a net of channels across it: check its sea estimate of 9.5 m (lift +19.5 m may be too small) against the source world |
| Great Sunset Valley (x 2048+, z 0-2048) | 27.4% | right: sea at the coast only |
| Isla Paradiso (x 0-2048, z 2048+) | 64.4% | right: islands in open sea |
| Champs Les Sims (x 2048+, z 2048+) | 9.9% | right: dry, one river |

Hill seams, height step over 32 m across the line: Setra / Isla Paradiso max 27.4 m (x 1404), mean 12.7 m, reads as
a steep coast with visible straight terraces on the sea floor; Great Sunset Valley / Champs Les Sims max 38.4 m
(x 3868), mean 10.7 m, hills join without a wall but one cliff face is too steep to build on. The two sea seams are
mild (mean 5.1 m and 2.7 m). Screenshots and logs: docs/009 §5. Next for the stitcher: Setra's sea level, a wider
or smoothed band at the two named places, then the lots of `lots.csv` through the harness's `lot` step.

### 8.1 Rerun with the seam rules (2026-11-26)

**Setra's sea level stays at 9.5 m** [inferred, now from three signals in the file]. Its roads and lots start at
10.2 m (875 road points, 131 lots; 4.1% of the map is one flat at 10.5 m), and the layer painted with its water
texture lies at 1.7-8.3 m (99% under 8.1 m). So the sea is between 8.3 and 10.2 m. 13.8% of Setra is under 9.5 m in
the source file: 5.2% is open sea floor under 2 m and 8.6% lies between 2 and 9.5 m. The road resource has 8 bridge
references. The net of channels is Setra's own water, not a wrong estimate. The same paint check on Isla Paradiso
puts its sea near 21-22 m (under-water sand up to 22.3 m at the 99th percentile), 1-2 m above the 20 m used.

Stitch rerun with `--sea 20,23,29,9.5` and the new defaults (`--seam 96 --slope 0.5 --smooth 16`), same layout;
the widest band used is 337 m. Height step 16 m either side of the seam lines:

| Seam | First run: max, mean | Now: max, mean | What is left |
|---|---|---|---|
| Setra / Isla Paradiso (z 2048, x 0-2048) | 27.7 m at x 1405, 12.7 m | 24.9 m, 10.8 m | Isla's sea floor stays at its own height (9 m at x 1405; it was lifted to 37 m before), so the shelf is gone; Setra's own cliff (170 m down to 66 m over the last 64 m in the source) now runs down to the sea floor |
| Great Sunset Valley / Champs Les Sims (z 2048, x 2048-4096) | 39.0 m at x 3871, 10.7 m | 28.7 m, 9.6 m | the slope the blend adds is 0.50 m per m at most (1.30 before); the rest is Great Sunset Valley's own edge: 27 m over its last 16 m in the source at x 3871 |
| Setra / Great Sunset Valley (x 2048, z 0-2048) | 28.3 m at z 1732, 5.1 m | unchanged | source relief |
| Isla Paradiso / Champs Les Sims (x 2048, z 2048-4096) | 13.8 m, 2.7 m | unchanged | - |

The first-run column is this tool's measure of the old map (the harness measured 27.4 m and 38.4 m on the same
lines). The cap limits what the blend adds; it does not flatten a cliff a source world has at its own edge. Making
the place at x 3871 buildable means reshaping Great Sunset Valley's edge hill (sculpt in CAW, or a total-slope
limiter in the tool: not built). Lots: 461 kept, 2 dropped (the same two as before).

CAW run of the new PNG (`tools/caw/jobs/stitched-4096.json`, folder `probe-out/caw/stitched-4096-20261126-162536/`):
create and save passed (4096 x 4096, save 76 s, 88.6 MB, peak address space 1.41 GB), then **the host did not exit
after the close step**: the CAW window stood as "not responding" for 4.5 minutes with no dialog in the log, until it
was stopped by process id. The second start (reopen, sea level, quadrant and seam steps, screenshots) did not run,
so the job verdict is FAIL and there are no new screenshots. It was not retried. The numbers above were read from
the heightmap in the saved world instead: they equal the stitcher's own report (24.9 m and 28.7 m), so CAW took
the PNG unchanged. Under water at 29 m by the same file measure, old save -> new save: Setra 14.0 -> 15.1%, Great
Sunset Valley 28.0 -> 28.3%, Isla Paradiso 64.0 -> 65.2%, Champs Les Sims 10.2 -> 10.3% (the harness measured
14.5 / 27.4 / 64.4 / 9.9% on the old save).

Note on §8 (2026-11-26, later): the percentages and seam steps above are terrain heights sampled inside CAW, not
readings of pictures. The pictures of that first run were checked again (seven distinct files, CAW's viewport) and
the visual readings stand. A later rerun folder (`stitched-4096-20261126-164503`) has six identical pictures of
another window and must not be used. The re-emitted PNG of step 2 was rerun (docs/009 §10.4, PASS): Setra 15.9%
under water and still with channels, hill seams down to 24.5 m and 28.0 m largest step, the Setra / Isla Paradiso
line 95.3% under water.

### 8.2 Toward the 4096 m RC: lots, imposters, routing (2026-11-27)

Rodney's call (11-27): the stitched world is the RC route. Built and run this pass:

- **Imposter keys (G-069).** `world-stitch.ts` step 7 carries the eight imposter keys of each lot (three models
  0x01661233, five images 0x00B2D882, docs/021 §2) with instance = lot id; lot ids stay unique across the stitch
  (step 2), so no remap is needed in the stitched id space. On the four worlds: 3,046 keys for 463 lots, a lot model
  for all 463, no clash [verified, run; output in the ignored `game-copy/worlds/stitched-imp/`, the same PNG and
  `lots.csv` as `stitched/` byte for byte]. Not packed: CAW gives its lots new ids, and the RC lots are empty, so the
  source imposters (pictures of the source buildings) would show houses that are not there. They go in when lot
  contents are carried, through an id map from the save's lot records to `lots.csv` (not built).
- **Lots job.** `tools/caw/jobs/stitched-4096-lots.json` now places all 461 kept rows of `lots.csv` through the new
  `lots` op (corner, rotation, size; flattened at the lifted source height with CAW's own Flatten Lot command; type
  Residential, the source type is not decoded), then reopens, sets sea level 29, runs `RebuildRoutingData` and saves.
- **Run 1 (11-27 21:50, folder `probe-out/caw/stitched-4096-lots-20261127-215015/`): FAIL.** Create 6.4 s, then 183
  lots placed and flattened (0.27-0.62 s each, flattened height read back equal), then lot 184 (Great Sunset Valley,
  corner 2870.8, 1053.1, 30 x 20 m, rotation 0.3491) got `CreateNewLot returned null` and the job stopped there: no
  save, no routing, no pack, no game load. CAW exited cleanly, peak private 822 MB, address space 1,462 MB, no dialog.
- **Why lot 184 is refused: not found.** Ruled out statically [verified, computed from `lots.csv` and the source
  heightmap]: overlap with any earlier lot under the record reading of docs/004 §3.1 (no pair of the 461 overlaps);
  a spacing rule (its nearest lot, 156, is 1.00 m away; lots accepted before it sit 1.00 m from a neighbour, later
  ones down to 0.52 m); slope (0.09 m height range under it); the world edge and the seams. Alternative readings of
  position or rotation (centre instead of corner, opposite rotation sense, swapped sides) would make CAW refuse much
  earlier lots (3 or 20), so they do not explain it either. The next run logs every refusal; compare the set then.
- **Fix:** lot steps from the `lots` op carry `skipRefused=1`: a refused place is logged (`skipped=1`) and the run goes
  on; the lot count is read back from the save, not expected exactly.
- **Not decoded and not needed for the RC (§3.7):** the joined paint header block and the source lots' contents
  (buildings, object transforms inside lots). The RC world has CAW's base paint, no roads, empty lots and no source
  objects; layer objects are carried as files by step 6 but not put into the CAW save.

Next (Rodney's CAW session): rerun `stitched-4096-lots`, pack to `AtlasCawStitchedL_4096.world`
(`node tools/world-pack.ts pack`), install, then the game job `atlas-p0-cawstitched-4096` (sims3-modernization queue
`atlas-cawstitched-4096-1127`, main20n, `[PagedLots] Probe=0`). By hand in CAW: a household for the RC, and a sculpt
of Great Sunset Valley's edge hill at x 3871 (§8.1: 28.7 m step over 32 m, not buildable).
