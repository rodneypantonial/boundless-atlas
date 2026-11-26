# 018. Outside claims about large worlds, checked one by one (2026-11-26)

Five claims by the author of OpenTS3 (a separate 64-bit rebuild of the engine) say why large worlds cannot work in
the original game and how his own format is sized. Rodney's rule: an outside claim is never taken as truth. Each
one is checked here against our own copy of `TS3W.exe` (Steam 1.67, image base `0x400000`) and against real world
and save files in `game-copy`. Where a limit is real, the way around it inside the 32-bit game is named.

Method: capstone over the exe copy (import table, call sites, immediates), one headless Ghidra decompile run (9
functions), and file parsing with `tools/world-stitch.ts` readers on 7 worlds and 3 saves. No game run, no code,
no hook. EA 1.69 was not read. No decompiled code or EA bytes are quoted. The claims are treated as data.

Tags: **[verified]** = read in the disassembly or decompile of our copy in this pass; **[verified file]** =
counted in files in this pass; **[verified N]** = verified in docs/N, not re-read; **[verified s3 N]** = verified
in sims3-modernization docs/N; **[inferred]**.

## 0. Verdicts

| # | Claim | Verdict | Bites at 4096 m | 8192 m | 16-32 km |
|---|---|---|---|---|---|
| C1 | Large worlds are not possible in the original game: "the engine does not reserve enough memory", engine and savegame constraints | **Refuted as stated, partly true in effect.** No fixed memory reservation, arena, table or save buffer of the image is sized for 2048 m [verified]. Every heap grows on demand until the 32-bit address space ends. The real limits are the address space (4 GB) and a handful of narrow fields (C3) | no (docs/006) | yes, through 3 fields and the address space: docs/008, 010, 012 | yes, hard: address space |
| C2 | Heights are UInt16 in the files, so edited heights are quantized on save | **Partly true.** The world height map is 16-bit in the file and in memory [verified file, verified 015]. The step is max height / 65,536: 4.6 mm at 300 m, 15.3 mm at 1000 m. But saves hold no world heights at all, and terrain edited in the game lives in per-lot grids of 32-bit floats [verified, verified file]. Nothing is quantized by a game save | no | no | no |
| C3 | Fields that need widening: integer lot / grid X / Z, bounds and neighbour coordinates; road references and counts past 16-bit tables; byte lengths and offsets | **Partly true, by field** (§3). Positions and bounds are already 32-bit or float. Real 16-bit fields: paint tile index, routing chunk forms, road counts and ids, cell and lot hash keys. Lengths and offsets are 32-bit and hold | no (three fields fit exactly) | paint index and routing chunk field (known: docs/008 B2, docs/010) | road tables [inferred], then keys past 65,535 m, then package size at 32 km |
| C4 | Lot paint uses a 15-bit block reference; a paint region is at most 128 x 128 tiles (513 x 513 samples, 129 x 129 blocks) | **Verified, and harmless.** The per-lot fine map has 16-bit entries with the top bit as the "uniform" flag [verified]. It is per lot, not per world: the largest lot (64 x 64) uses 4,225 of 32,768. The world-level map of the same format uses 32-bit entries [verified, verified file] | no | no | no |
| C5 | Memory planning: Float32 heights (32S+1)^2 x 4 bytes, eight dense RGBA8 masks (32S)^2 x 32 bytes, 9 GiB for the rest, 32 local layers, Riverview has 21 layers | **Arithmetic right, not our storage.** The game stores heights as 16-bit and paint sparsely: measured paint is 7-11 MB per 2048 m EA world against 134 MB dense [verified file]. The 9 GiB allowance is a 64-bit number. Riverview's count is **not checked** (no copy here) | no | no (our numbers: docs/015 §4) | his format only |

Short form: nothing in the five claims is a new blocker for 4096 m or 8192 m. C1 names no mechanism that exists.
C2 and C4 are true details with no effect on world size. C3 lists field classes we already have on the patch
table. C5 describes his dense 64-bit format; the sparse EA layout is what makes the 32-bit budget possible.

## 1. C1: what could "reserve" mean

Four readings were checked. None is a fixed size.

| Reading | What the image does | Bounds | Scales with world size |
|---|---|---|---|
| Heap reservation at startup | The image imports `VirtualAlloc` once and calls it at 7 sites [verified, import scan]. Five are in the EA general allocator (`0x4E4E81`, `0x4E4EB4`, `0x4E4EDB`, `0x4E512A`, `0x4E5536`). All take a computed size. A new core is the larger of the request and the heap's core size, rounded to 64 KB (`0x4E4E30`, [verified s3 201]); the defaults are 16 MB reserve and 4 MB commit step (`0x4E5BDA`, `0x4E5BE4`, restore `0x4E49E5`) [verified]. Cores are added when a heap runs out, with no count limit | nothing but free address space | the number of cores does (content), the mechanism does not |
| PE header | Stack reserve 1 MB, commit 4 KB; process heap reserve 1 MB (growable); Large Address Aware set [verified header] | main thread stack depth | no |
| Script heap (Boehm) | Two more `VirtualAlloc` sites (`0xD70910`, `0xD9AB09`), size from the caller [verified]. The maximum heap size variable `0x12225A4` has one writer (`0xE49C70`), called once from the collector's init (`0xE4E365`) and only when an environment variable is set [verified]. So no cap by default | free address space | with script objects, not terrain |
| Thread stacks | 4 `CreateThread` and 3 `_beginthreadex` sites [verified]. Four pass stack size 0 (the 1 MB default), one passes a register that was not traced (`0xF6F969`), two take the size from the EA thread object (`0x4E2FCE`, `0x4E323E`) | per thread | no |
| Tables sized at world load | Heights, paint tables, terrain cells, routing and scene trees are all sized from the world bounds read at `0xC65E00` [verified 006, 015]. No fixed-size world table was found in docs/006's sweep | - | yes, by design |
| Save buffer | The image has one `CreateFileMappingA` site (`0xEA4E9F`) and one `MapViewOfFile` site (`0xEA4EB7`): a mapping of an open file by its C runtime handle, size 0 = the file's own size [verified]. That is not a pagefile-backed view, so the 86.8 MB view seen at a travel save (s3 docs/215 row 9) is not made by the image's own code [verified site list; owner still unknown]. No fixed save buffer was found | - | - |

What a save holds [verified file, 3 saves]: the `.nhd` of Sunset Valley, Bridgeport and Isla Paradiso saves carries
**no** height map (0x2AD195F2), paint map (0x3D8632D0), mask, paint header or road resource. Terrain always comes
from the world file. A save grows with lots, objects and script state, not with the map area. Its largest single
resource is the script stream 0x06B981ED (7.0-8.6 MB on these saves); at 16 towns' worth that one buffer would be
over 100 MB contiguous [inferred, linear], which is the real "savegame constraint" and the reason docs/007 and
docs/016 page lots out.

So the sentence is wrong as a mechanism and right as an outcome for his target sizes: a 16-32 km world cannot fit
in 4 GB whatever is patched (heights alone are 537 MB at 16 km and 2.1 GB at 32 km as 16-bit samples). At 4096 m
and 8192 m the bound is the address-space budget of docs/011 and docs/012, not a reservation.

**Way around it.** Nothing to raise. The work is the docs/012 path (far Sims without objects, paged lots, tile
pager) and, on the allocator side, the smaller core size sims3-modernization and S3PP already set. Effort: none
new. Risk: none new.

## 2. C2: height storage

- **World file** [verified file, 7 worlds]: 0x2AD195F2 holds (size + 1)^2 unsigned 16-bit samples and a float
  scale; metres = sample x scale. The scale is the world's max height / 65,536: 0.004578 (300 m: Bridgeport, Isla
  Paradiso, Setra, our CAW saves), 0.006866 (450 m: Champs Les Sims), 0.015259 (1000 m: Sunset Valley and Great
  Sunset Valley). The body length matches 20 + w x h x 2 in every file.
- **In memory** [verified 015]: one allocation of w x h x 2 bytes (`0xAA8640`), the same 16-bit samples.
- **Saves** [verified file]: no world height map in a save (§1). The world heights are never written by a normal
  save; the only saver (`0xAA8360`) runs from the "Save World" tool [verified 015].
- **Terrain edited in the game** is not in that array. The setter `0xAB2B80` stores the height as a float
  relative to the lot's base height (`lot+0x194`) into the lot's own grid [verified]. In the save, a 64 x 64 lot
  has per-lot grids of 65 x 65 entries at 4 bytes each (0xB125533A, 16-byte header + 16,900 bytes; 0x05FF6BA4
  likewise), holding float values [verified file: sizes; that these two are the terrain grids is inferred from
  size and values].

Verdict on "quantized on save": true only for a tool that writes a world file (Create a World, the Save World
tool, our stitcher). False for game saves. The step is 4.6 mm at the 300 m setting and 15.3 mm at 1000 m; routing
slope limits, placement tests and the eye work in centimetres or more [inferred], and lots keep their own float
grids, so it has no gameplay effect. A Float32 world map would cost twice the memory (67 MB instead of 33.6 MB at
4096 m, 268 instead of 134 MB at 8192 m) for nothing we need.

**Way around it.** None needed. A world that wants finer steps picks a lower max height (the stitcher already
clamps to 300 m, docs/004). Rule for our tools: resample in float, quantize once at the end (the stitcher does).

## 3. C3: field widths

| Field class in the claim | In the original game | Limit | Bites | Way around | Effort, risk |
|---|---|---|---|---|---|
| Lot X / Z, lot size | Lot record 0xD063545B: float position, 32-bit size [verified 004] | none | never | - | - |
| World bounds | Float origin, 32-bit size in metres, no compare (`0xC65E00`) [verified 006] | none | never | - | - |
| Grid keys: terrain cell key, lot hash key | Two 16-bit halves in one 32-bit key, no mask (`0xC2EDF2`, `0xC688E9`) [verified 006] | 65,535 m | past 32 km | not needed for our sizes | - |
| Paint tile index | Two bytes in the file, checked against the tile count (`0xC23BD4`) [verified 006]. No 15-bit mask anywhere in the paint class: the only 0x8000 constants in `0xC21900..0xC24000` are eight add / subtract steps of 16.16 fixed-point rounding (`0xC2240C..0xC224DA` in the triangle test, `0xC23169`, `0xC2322F`) [verified scan] | 65,536 tiles = 4096 m | 8192 m | docs/008 B2: wide index under a new tag version that vanilla rejects cleanly (docs/010) | as in docs/008 |
| Paint layer number | One byte [verified file] | 256 layers | never in practice (46 at 4096 m) | layer rule in the world check (docs/015 §4) | easy |
| Routing chunk | 14 bits in the portal record, 16 bits elsewhere [verified 010] | 4096 m, then 8192 m | 8192 m (14-bit), above 8192 m (16-bit) | docs/010: seven reader hooks; above 8192 m one graph per region | as in docs/010 |
| Road counts and link ids | 16-bit counts, 16-bit ids over lists 1-4 together [verified 004, 006] | 65,535 records | not at 4096 m (1,371 records in the stitched world) or 8192 m (about 5,500 [inferred, x4]); a filled 16-32 km world passes it [inferred] | stitcher refuses (built); beyond that, one road resource per region | check done; region split is part of plan B of docs/012 |
| Byte lengths and offsets | Package index: 32-bit offset, 31-bit stored size (top bit is a flag) [verified, `readResources`]; record sizes inside the paint map are 32-bit [verified 004] | 2 GB per resource, 4 GB per package | never below 16 km. Largest resource: the paint map, 8.5-11.5 MB at 2048 m and 38.6 MB at 4096 m [verified file]; heights are 134 MB at 8192 m and 2.1 GB at 32 km | more than one package (page packages of docs/007 already do this) | none for our sizes |

Nothing here is new against docs/006, 008 and 010. The claim's list reads as the widening a clean 64-bit format
would do everywhere; in the 32-bit game only the paint index and the routing chunk field need work for 8192 m.

## 4. C4: the 15-bit block reference

Resource 0x06DC847E exists in two forms [verified file, layout matches every byte count]:

- **Per lot** (lot instance, several groups per lot): 16-byte header (version 1, width, height in samples, byte
  count of the blocks), then one 2-byte entry and one 1-byte uniform value per coarse cell, then 16-byte blocks
  (4 x 4 samples). Width = 4 x lot tiles + 1, coarse cells per side = (width + 3) / 4. A 64 x 64 lot is 257 x 257
  samples and 65 x 65 = 4,225 cells; a 128 x 128 region would be 513 x 513 and 129 x 129, exactly the claim's
  numbers.
- **World** (instance 1; in Bridgeport and Isla Paradiso, not in Sunset Valley): the same layout with 4-byte
  entries, 2048 x 2048 samples, 512 x 512 cells. This is the terrain type map of docs/015 §1.3.

In the code [verified]: the lot class sizes its table as (w + 3) / 4 x (h + 3) / 4 two-byte entries and fills new
ones with 0x8000 (`0xAF0200`, also `0xAEFF55`, `0xAF01E0`, `0xAF02A5`); the reader takes the entry, tests bit 15
and otherwise uses it as a block number x 16 (`0xAEFF37..0xAEFF46`, `0xAEFF78`). The world class does the same
with 4-byte entries and 0x80000000 (`0xC2BCC0`, lookup `0xC2A1F0` with a sign test). Loader code: near `0xAF0CB3` (lot) and
`0xC2BEA3` (world). That the per-lot form is the lot's paint weights is [inferred] from the sample spacing and the
claim's wording.

So the 15-bit range is real: at most 32,768 blocks per lot map. Worst case (every cell mixed) a square lot of
180 tiles per side still fits (181 x 181 = 32,761); 128 is a safe power of two. The game's largest lot is 64 x 64.
Measured: the fullest lot map in our files uses 3,194 blocks (Isla Paradiso) [verified file]. EA's world maps
already need more than 15 bits (46,187 blocks in Bridgeport, 68,976 in Isla Paradiso), which is why the world form
is wider.

It does not depend on the world size and bites at no size. **Way around it:** none needed. Rule for the generator
and the world check: no lot above 64 x 64 (EA's own limit).

Side result for docs/014: the world form is now decoded, so `tools/world-empty.ts` can write an all-uniform type
map of the right size (16 + 5 bytes per 4 m cell: 1.3 MB at 2048 m, 5.2 MB at 4096 m, 21 MB at 8192 m). A world
that carries it should skip the fallback `0xC2C0D0`, where the thin 4096 m and 8192 m loads crashed [inferred,
docs/015 §1.3; the loader's size check was not read].

## 5. C5: memory planning

His formulas, evaluated (S = sectors per axis, 32 m each):

| World | S | Float32 heights | Eight dense RGBA8 masks | Game: 16-bit heights [verified 015] | Game: paint as stored |
|---|---|---|---|---|---|
| 2048 m | 64 | 16.8 MB | 134 MB | 8.4 MB | 7.1-11.3 MB blocks + 0.5-1.0 MB tables (6 EA and community worlds) [verified file] |
| 4096 m | 128 | 67 MB | 537 MB | 33.6 MB | 36.0 MB blocks + 11.5 MB tables (our stitched map, 46 layers) [verified file] |
| 8192 m | 256 | 268 MB | 2,147 MB | 134 MB | ~150 MB blocks + tables by layer count (docs/015 §4) [inferred] |
| 16 km | 512 | 1.07 GB | 8.6 GB | 537 MB | - |
| 32 km | 1024 | 4.3 GB | 34 GB | 2.1 GB | - |

- The formulas are arithmetic and are right. They describe a dense format for a 64-bit process. The original
  game does not hold paint that way: one 32-bit entry per 16 m tile and layer, plus a 256-byte block only where a
  layer is mixed on that tile [verified 015]. Measured, that is 11-17 times smaller than eight dense masks.
- "9 GiB for the rest of the game" cannot be compared: our whole process has 4 GB.
- The game also keeps a 4-bytes-per-sample copy of the heights in the terrain optimizer (67 MB at 4096 m, 268 MB
  at 8192 m) [verified 015]. That equals his Float32 line, so his height number is not far from what the game
  really holds; our budget already has it.
- **Layers** [verified file]: Sunset Valley 13, Great Sunset Valley 13, Bridgeport 12, Champs Les Sims 10, Isla
  Paradiso 8, Setra 16. Riverview (his 21) is not in `game-copy`: **not checked**. Our stitched 4096 m map has
  **46 layers** in one list (16 + 13 + 8 + 10, one shared texture merged), above a flat cap of 32. Locally it is
  small: at most 9 layers on one 16 m tile and at most 12 in one 256 m cell in any source world. If his 32 is a
  per-region number, our world fits it; if it were a world-wide cap, it would not. The game's own cap is 256 (one
  byte).

**Way around it.** Keep the sparse layout; never expand paint to dense masks in the process. The table cost per
layer (1.05 MB per layer at 8192 m) is handled by the layer rule and, if needed, the tile pager of docs/015 §1.4.

## 6. What this changes in other docs

- **docs/008:** nothing in the patch table. §3 here confirms the B2 and B3 field list is complete against the
  claim's classes; road ids stay a file check (B4).
- **docs/012 / 015:** one small row is missing from the budget: the world terrain type map, 5 bytes per 4 m cell
  plus 16 bytes per mixed cell: 2.0-2.4 MB at 2048 m [verified file], about 9 MB at 4096 m and 35 MB at 8192 m
  [inferred, by area]. No other number moves. The optimizer copy already covers the "Float32 heights" line.
- **docs/014:** the type map layout (§4) gives the generator a way to avoid the `0xC2C0D0` fallback. One item
  for the next generator pass, about 30 minutes plus one load job.
- **s3 docs/215 gap G1:** the 86.8 MB save view is not created by the image's own mapping call (§1).

## 7. Claims

| Id | Claim | Status |
|---|---|---|
| V-018-1 | The image calls `VirtualAlloc` at 7 sites, none with a fixed startup size; allocator cores default to 16 MB reserve / 4 MB commit and are added on demand | verified: import scan, `0x4E4E81`, `0x4E4EB4`, `0x4E4EDB`, `0x4E512A`, `0x4E5536`, `0xD70910`, `0xD9AB09`, `0x4E5BDA`, `0x4E5BE4` |
| V-018-2 | PE stack reserve 1 MB, heap reserve 1 MB, Large Address Aware set; thread creation sites pass 0 or a per-object size | verified: header, `0x4DB355`, `0x4E2FCE`, `0x4E323E`, `0xF49820`, `0xF6F207`, `0xF6F6C7`, `0xF6F969` |
| V-018-3 | The script heap has no maximum unless an environment variable is set | verified: `0x12225A4` writer `0xE49C70`, single caller `0xE4E365` behind the variable test |
| V-018-4 | The image's only file mapping is file-backed | verified: `0xEA4E9F`, `0xEA4EB7` |
| V-018-5 | Saves hold no world height, paint or road resource | verified file: 3 saves |
| V-018-6 | World heights are 16-bit with a float scale = max height / 65,536 | verified file: 7 worlds |
| V-018-7 | In-game terrain edits are stored as floats relative to the lot base | verified: `0xAB2B80` |
| V-018-8 | The per-lot fine map has 16-bit entries with bit 15 as the uniform flag; the world type map has 32-bit entries | verified: `0xAF0200`, `0xAEFF37..0xAEFF46`, `0xC2BCC0`, `0xC2A1F0`; file layout on 4 packages |
| V-018-9 | No 15-bit mask in the world paint class | verified: constant scan of `0xC21900..0xC24000` |
| V-018-10 | Paint as stored is 7.1-11.3 MB per 2048 m world and 36.0 + 11.5 MB for the stitched 4096 m map | verified file |
| I-018-1 | The 86.8 MB save view belongs to a module outside the image | inferred; check: section owner in a capture at a travel save |
| I-018-2 | The save's script stream grows linearly with resident content | inferred; check: docs/013 census numbers against stream size |
| I-018-3 | The two per-lot 4-byte grids are the lot terrain heights | inferred from sizes and values; check: read the loader of 0xB125533A |
| I-018-4 | The per-lot form of 0x06DC847E is lot paint; some entries of this type follow a third layout (82-107 per file) that was not decoded | inferred |
| I-018-5 | A world-level type map of the right size keeps a generated world out of `0xC2C0D0` | inferred; check: one load job (docs/014) |
| I-018-6 | The 16.16 fixed-point paint math holds to 32 km | inferred; not read past the constants |
| open | Riverview's layer count; EA 1.69 | not checked |
