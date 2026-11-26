# 004. Stitched test world: four Mod The Sims worlds joined into one (2026-11-26)

Second route to the large test world, next to the hand build of docs/003. Rodney's decision (2026-11-26): the large
test world may be built by downloading four worlds from Mod The Sims (MTS) and joining them into one bigger world
(4 x 2048 m -> 4096 m, or four smaller ones -> 2048 m), with the seams stitched where needed.

Nothing is built. Candidate pages were read on 2026-11-26; five archives were downloaded into the ignored
`game-copy/worlds/` folder of the sims3-modernization checkout and only their size fields and heightmaps were read.
No creator or EA file is in this repo, and none may be committed or published.

Tags: **[verified]** = read from the downloaded file or from our own decode / disassembly; **[page]** = stated on the
creator's MTS page, not checked; **[inferred]**; **[community]**.

## 0. Short answer

1. **MTS has no set of four flat, empty worlds of one size.** The flat, empty worlds are small (256 m and 1024 m);
   the 2048 m worlds are hilly or are edits of EA worlds. Two page sizes were wrong when measured: "(Bigger)
   Builder's Island" is 1024 m (page: "large"), "Petlandia - Empty" is 512 m (page: 1024).
2. **Recommended four, all 2048 m -> one 4096 m world:** Isla Paradiso (Bridges), Champs Les Sims (Unpopulated
   Empty, comes with CAW source files), Great Sunset Valley, Setra. Spare: (Bigger) Builder's Island (1024 m, the only
   truly flat one). All five are downloaded (§2).
3. **Stitching in two steps.** Step 1 (small, mostly existing code): stitch the four heightmaps into one PNG with
   blended seams, create the world from it in CAW, and re-place the lots as empty lots from the four lot tables.
   Step 2 (needs decode work first): carry terrain paint, roads, objects and built lots across. Routing is always
   rebuilt by CAW, never merged.
4. **A 4096 m result needs the CAW size gate lifted** (docs/002 §2.2) and is unproven. A 2048 m result needs four
   1024 m worlds, which MTS does not have; four copies of the 1024 m spare would work but give one layout four
   times.
5. **Cheaper options that give the same test value** are listed in §5 for Rodney to choose from: a flat quadrant
   costs nothing (stock CAW or our generator), and the emptied EA worlds on MTS are saves, not worlds.

## 1. Candidates

Sizes marked [verified] were read from the bounds resource 0x90624C1B and the heightmap 0x2AD195F2 of the downloaded
file. Heights in metres are raw sample x the heightmap's scale field [inferred, §6 Q7].

| # | World, creator | URL | Size | Terrain | Lots | Packs | Terms (page) | Got |
|---|---|---|---|---|---|---|---|---|
| 1 | Isla Paradiso, Bridges - WA (skzmyg; EA world with routing fixes by ellacharmed) | https://modthesims.info/d/700495 | 2048 [verified] | islands; all four edges are sea floor (median 0.2-0.8 m, max 20 m); heightmap identical to EA's Isla Paradiso [verified] | EA's, houseboats and ports removed [page] | IP, WA | none stated | yes |
| 2 | Champs Les Sims, V1 Unpopulated Empty (skzmyg) | https://modthesims.info/d/685445 | 2048 [verified] | hilly; heightmap identical to EA's France [verified]; west edge nearly level (19.5-22.5 m), other edges 16-178 m | 62 [page]; 62 `.lot` files [verified] | WA, AMB, GEN, SEA, UNI [page] | "please don't reupload the empty CAW file"; credit the post | yes |
| 3 | Great Sunset Valley 1.1 (xXSpejderpigenXx) | https://modthesims.info/d/693640 | 2048 [verified] | Sunset Valley with flattened farm area; west edge sea (median 0 m), north edge 0-42 m, south and east edges hills up to 223 m | 131, 67 new [page] | base game | "give me proper credit by linking to this page" | yes |
| 4 | Setra (Pyronium3) | https://modthesims.info/download.php?t=468182 | 2048 [page] | desert city, "map height: highest"; edges not read yet (multi-part RAR, §2) | 131, 18 empty; 92 Sims [page] | WA, AMB, LN, GEN, PETS | none stated | yes, not unpacked |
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

Provisional layout, quadrant (column, row) with x east and z south [orientation inferred]: world 1 at (0, 0),
world 2 at (1, 0) (its level west edge meets world 1's sea), world 4 at (0, 1), world 3 at (1, 1). The tool decides
the final placement from all 24 arrangements once world 4 is unpacked.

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

- **Setra is not unpacked:** it is a nine-part RAR and the machine has no 7-Zip or WinRAR (the Windows `tar` reads
  single RARs only). Rodney unpacks it into `game-copy/worlds/setra/extracted/`, or installs 7-Zip.
- Petlandia - Empty and Builder's Island - DIY were downloaded for the size check and deleted again (too small).

## 3. Stitching design

### 3.1 What is known about the inputs

| Piece | Resource | State of our decode | Tag |
|---|---|---|---|
| A Sims3Pack world | header `TS3Pack`, XML part list, then the parts; the largest part is the world package | unpacked by a scratch script for this doc | [verified] on 5 files |
| World size | 0x90624C1B: min x / z f32, size x / z u32 at +10 / +14; 0x06CE4804: size at +28 / +32 | read and written by `world-gen.ts` | [verified] |
| Heightmap | 0x2AD195F2: u32 w, u32 h (size + 1), f32 scale, f32, u32, u16 samples row by row | read and grown by `world-gen.ts` | [verified] |
| Terrain cells | 0x033B2B66 / 0xAE39399F, one set per 256 m cell (64 / 128 at 2048 m); instance low 32 bits = z << 16 \| x in metres, repeated at body +20 of 0x033B2B66 | instance scheme known; body not decoded | scheme [verified]; coordinates inside [unknown] |
| Cell list | 0x044735DD: n = (size / 256)^2 entries | written by `world-gen.ts` | [verified] |
| Blend (paint) map | 0x3D8632D0: 16 m tiles, two-byte tile index checked against the tile count (docs/002 V-002-11) | reader read in CAW; body not decoded by our tools | [verified] index width |
| Terrain paint header | 0x9063660D: size at +6 / +10 | size fields only | [verified] |
| Routing | 0x05CD4BB3 (32 m chunks), 0x044735DD, 0x06DC847E (4 m grid) | chunk container decoded (`rtdata-decode.ts`); positions inside not | partly |
| Lots | lot / layer list in 0x90624C1B; `Lots/*.lot` packages in CAW source form | list fields quoted from docs/320, not decoded by a tool | [inferred] |
| Roads | road network object, saved with the world | resource type not identified (docs/002 §7 item 6) | [unknown] |
| Sea level | - | not located | [unknown] |
| Objects, trees, spawners | `Layers/*.layer` in CAW source form; merged into the world package on export | not decoded | [unknown] |

`world-gen.ts` is sims3-modernization `tools/world-gen.ts` (grows one world to a larger square; docs/320 §1.5).

### 3.2 Step 1: terrain stitch + empty lots (build this first)

New Atlas tool `tools/world-stitch.ts` (TypeScript, `node`, no dependencies), reusing the package reader and the
heightmap code of `world-gen.ts`. Commands:

1. `unpack <file.Sims3Pack>`: write the world package next to it (ignored folder).
2. `layout <w1> <w2> <w3> <w4>`: read the four heightmaps, normalise them (below), score all 24 placements by the
   summed height mismatch along the four inner seams, print the best three.
3. `stitch --layout ... --seam 96 --out <png>`: write one 16-bit grey PNG of 2 x size pixels plus a report.
4. `lots <world>`: print the lot table (id, position, size, rotation, type) with the quadrant offset applied.
5. `check <file.world>`: size fields, cell count, lots inside bounds (extends `world-gen.ts check`).

Heightmap rules:

- **One scale.** Each source has its own scale field (seen: 0.0015 .. 0.0153). Convert every sample to metres, then
  to the target scale, chosen so the highest stitched point fits [inferred metres, Q7].
- **One sea level.** Shift each quadrant so its sea level lands on the target sea level. Until the sea level field is
  found (Q4) the tool takes it as a parameter per world.
- **Sample grid.** A world of size S has S + 1 samples per side; the stitched map has 2S + 1. The shared seam row
  and column take the mean of the two edges.
- **Seam smoothing.** For a seam line, each side is corrected by (seam height - own edge height) x w(d), with w a
  smoothstep from 1 at the seam to 0 at distance B (default 96 m). The x seams are done first, then the z seams, so
  the centre point stays continuous. Mismatch at the provisional layout is up to ~180 m (hill against sea), so B may
  need 200+ m on such a seam; the report prints the steepest slope it created.
- **PNG size gate.** CAW takes a 2048-pixel PNG, not 2049, and for a 4096 m world a 4096-pixel PNG through the
  file-swap or the list patch (docs/002 §2.2, I-002-2). The last row and column are dropped on export [inferred from
  V-002-10: CAW allocates size + 1 samples itself].

Lots in step 1:

- Lot position = source position + quadrant offset (0 or S on x and z). Lot ids are regenerated by CAW when the lot
  is created; the tool only emits a table.
- A lot whose rectangle comes within B metres of a seam is dropped and reported (its terrain was changed).
- A lot keeps its own flat height: after the shift for sea level the terrain under it is unchanged, so the lot fits.
- Lots are created **empty** in CAW: by hand from the table, or by the CAW harness (PLAN task 2) calling
  `World.CreateNewLot`. Buildings come later from the game's lot bin (docs/003 §4.2 does the same).

Roads in step 1: none carried over. Roads are laid in CAW along the old alignments (the terrain still shows the road
beds) and across the seams; seam crossings are new roads or bridges in any case.

Then in CAW: paint (2-3 layers), rebuild routing (`WorldWrap_RebuildRoutingData`), save, export. CAW writes every
resource of §3.1 itself, so step 1 needs **no decode beyond the heightmap and the lot table**.

Effort: tool with self-check ~60-90 min of agent work; layout and stitch runs are seconds; the CAW part is hand work
or harness work and is not estimated here.

### 3.3 Step 2: carry content across (after the decodes of §6)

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

## 4. Risks

| Risk | Effect | Answer |
|---|---|---|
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
| Q2 | Blend-map body layout, and that the CAW writer under `0x101FA0F0` writes the two-byte tile index the reader expects | Ghidra (writer) + file |
| Q3 | Are positions inside 0x033B2B66 / 0xAE39399F cell-local or world-absolute? | file (compare two cells of one world), Ghidra if unclear |
| Q4 | Where is the sea level stored, and is it one value per world? | Ghidra: the sea object built in `World::InitFromImage 0x10240110`; then file |
| Q5 | Road network resource type and node layout | Ghidra: constructor `0x101457A0` and its save path (docs/002 §7 item 6) |
| Q6 | Layer and lot record layout: where the transform and the ids sit; are object ids unique per world or global? | Ghidra: layer saver `0x1006D540`, lot init `0x10093900`; file on world 2's `Layers/` and `Lots/` |
| Q7 | Is height in metres = raw x scale? (Sunset Valley's scale gives a 414 m peak, which looks too high) | file: compare a lot's stored height with the sample under it |
| Q8 | Does the file-swap bypass create a 4096 m world, and does CAW drop or need the last PNG row and column? | one CAW run (Rodney or the harness) |
| Q9 | Lot count or id limits in the world's lot list (the stitched world has ~390 lots) | Ghidra (docs/002 §7 item 5) |

## 7. Claims

| ID | Claim | Evidence | Verdict |
|---|---|---|---|
| V-004-1 | Sizes of the downloaded worlds: Isla Paradiso Bridges, Champs Les Sims Empty, Great Sunset Valley 2048 m; (Bigger) Builder's Island 1024 m; Petlandia - Empty 512 m; Builder's Island - DIY 256 m | 0x90624C1B size fields and heightmap dimensions of each file | verified (file) |
| V-004-2 | Champs Les Sims has EA France's heightmap and Isla Paradiso Bridges has EA Isla Paradiso's (same dimensions, scale, range, median, edge ranges and most frequent values) | heightmap statistics of both files | verified (statistics, not a byte compare) |
| V-004-3 | MTS `getfile.php` links served the files without a login on 2026-11-26 | HTTP 302 to the file host, 206 on a range request | verified |
| V-004-4 | `GPE8_Future.world` is 2048 m with a single height value | heightmap of the installed file | verified (file) |
| I-004-1 | Height in metres = raw sample x scale field | scales match 100 / 200 / 300 m over 65,535 for user worlds | inferred (Q7) |
| I-004-2 | Step 1 needs no decode beyond the heightmap and the lot table, because CAW regenerates every derived resource | docs/002 §3 export path | inferred; the first stitched build confirms |
| I-004-3 | Setra is 2048 m | creator's page | page only; check after unpacking |
