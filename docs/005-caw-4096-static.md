# 005. CAW static pass, round 2: can CAW create and save a 4096 m world? (2026-11-26)

Follow-up to docs/002 (its open list §7, items 1-5, and claim I-002-3). Static analysis only, on our own copy of
the installed Create a World tool: Ghidra headless decompile of `Sims3Common.dll` (preferred base `0x10000000`, all
native addresses below are in that DLL) and the `ilspycmd` decompile of `CAW.exe`. No CAW or game run, no leaked
source, the install was not touched. No decompiled code is quoted here.

Tags: **[verified]** = read in the decompile, disassembly or bytes of our copy; **[inferred]**; **[community]**.

## 0. Verdict

**I-002-3 is verified statically for create and save.** Every function on the path from the heightmap image to the
saved terrain resources was read, and none has a size compare, a fixed-size table or 16-bit arithmetic that breaks
at 4096 m (4097 samples per side). The world size only sets counts: 33.6 MB of height samples, 65,536 paint tiles,
256 terrain chunks. The paint-tile index is the one field that sits exactly at its limit: 4096 m is the last size
that fits, and the writer does not check it.

What a static pass cannot give: that a real 4096 m session stays inside the 4 GB address space once lots, objects,
routing and export are added. That needs one CAW run (§8).

| # | Question | Answer | Tag |
|---|---|---|---|
| 1 | Heightmap allocation and chunk build | no limit, no overflow below 32,768 samples per side; chunk work is per 256 m chunk and does not depend on the world size | [verified] |
| 2 | Layer save failure | the "Error saving layer ... Old version restored" message is raised only when the finished temp file cannot be moved over the old file; it is a file-system failure, not a size or object check | [verified] path; the reason the move fails on large worlds is [inferred] |
| 3 | Blend-map writer | writes the tile index as two bytes, high byte first, the same order the reader takes; no off-by-one at 65,536 tiles; no check above it (silent wrap past 4096 m) | [verified] |
| 4 | Lot init and lot count | no count limit in create or init; lot ids are 64-bit generated values, not a counter | [verified] |
| 5 | Scene quadtree | CAW has no `SceneQuadTree` config key and no 2048 m default box constant; no construction site was found | scans [verified]; "CAW does not use a fixed box" [inferred] |
| 6 | Size-list lift | PNG swap for the first proof (no patch); a 4-byte data edit in a copy of `CAW.exe` for regular use | design; bytes [verified] |

## 1. Heightmap and terrain build (open item 1)

Path: `World::InitFromImage 0x10240110` -> terrain create `0x10259DD0` -> terrain data init `0x101FE600`.

- **Heightmap allocation `0x10069BC0`:** stores width and height (samples), width - 1 and height - 1, the scales,
  then allocates `width x height x 2` bytes in one block and fails only when the allocation fails. The product is
  32-bit signed: it overflows at 32,768 samples per side, not before. At 4097 x 4097 it is 33,570,818 bytes
  (8.4 MB at 2049 x 2049) [verified].
- **Image copy `0x101F9E70`:** requires the image to be exactly world width x height pixels, copies each row as
  `width x 2 + 2` bytes (16-bit samples), repeats the last sample of each row once and the last row once. So the
  source PNG carries N x N samples and the extra edge row and column are copies, not image data [verified].
- **Blend map init `0x101F3130`:** tiles = ceil(w / 16) x ceil(h / 16), 32-bit; per paint layer (`0x101F2980` ->
  `0x101F0CE0`) one table of 4 bytes per tile. A table entry below 0x100 is a uniform tile value; anything else is a
  pointer to a 256-byte block (16 x 16 texels). At most 256 layers: the layer index is one byte and `0x101F2980`
  refuses a 257th [verified].
- **Chunk grid `0x101FE410`:** chunks = ceil(w / 256) x ceil(h / 256), stored in a growable array of 0x70-byte
  records (`0x101FE320`), each with its origin in metres, size 256 x 256 and its own collision KD-tree object
  (0xB0 bytes). 4096 m gives 16 x 16 = 256 chunks (64 at 2048 m). No fixed array [verified].
- **Render side `0x10254D10`, `0x10253B80`, `0x10255DF0`, `0x10259CC0`:** one 0x140-byte render chunk per data
  chunk, indexed `(z / 256) x chunksX + (x / 256)` in 32-bit [verified].
- **Chunk mesh `0x101F4420`:** vertex positions are 16-bit, but relative to the chunk centre (range +-128 m x 64),
  so the packing does not depend on the world size; heights are the u16 sample minus 0x8000; indices are 32-bit.
  One chunk at this detail level is 129 x 129 vertices x 8 bytes plus 128 x 128 x 6 indices x 4 bytes = 0.53 MB
  [verified].
- **Sweep:** all 455 functions in the heightmap, blend-map, terrain-data and terrain-render address ranges
  (`0x10067F00..0x1006C000`, `0x101EF000..0x10200000`, `0x10252000..0x1025B000`) were decompiled and searched for
  16-bit casts, 0xFFFF masks and 2048 / 4096 / 65,536 constants. The hits are: the chunk-local vertex packing above,
  16.16 fixed-point paint math, the 16-bit format version, and resource keys built as `z x 0x10000 + x` from chunk
  origins in metres (max 3840 at 4096 m). None limits the world size [verified for the functions listed; a text
  search of decompiler output, so a limit written another way could be missed].

### Memory estimate at 4096 m (terrain only)

| Item | 2048 m | 4096 m | Tag |
|---|---:|---:|---|
| Height samples | 8.4 MB | 33.6 MB | [verified] |
| Source image during import (16-bit) | 8.4 MB | 33.5 MB, freed after | size [verified]; lifetime [inferred] |
| Paint, per layer: table | 0.07 MB | 0.26 MB | [verified] |
| Paint, per layer: mixed tiles (256 B each, uniform tiles are free) | up to 4.2 MB | up to 16.8 MB | [verified] |
| Chunk records and render chunks | 28 KB | 110 KB | [verified] |
| Chunk meshes at the detail level read (0.53 MB each) | up to 34 MB | up to 135 MB | per chunk [verified]; that all chunks hold a mesh at once is [inferred] |

Terrain alone is in the order of 200-250 MB at 4096 m with a few fully painted layers, about four times the 2048 m
figure. That is not a blocker inside 4 GB; the risk stays where docs/002 §4 put it (objects, routing rebuild,
export in process) and is unmeasured.

## 2. Layer saver (open item 2)

- **Entry:** `0x1006D310`, reached only through a vtable slot (`0x10A68964`), which is why Ghidra had no function
  there and why `0x1006D540` (docs/002) was not a function start [verified].
- **Order of work** [verified]:
  1. Build the file name `<world>\Layers\<name>.layer`; fail with "Unable to Construct FileName" when empty.
  2. Refuse a read-only file ("Layer file ... is not writeable").
  3. Copy the old file's object-manager records into memory (`0x10243850`); on failure log
     "CopyObjMgrRecordsToMemFromFile Failed" and stop.
  4. Release the layer's open package (`0x10241940`).
  5. Create `<file>.temp`, write the layer (`0x1006CEF0` -> object list `0x1006CAE0`: 32-bit count, 64-bit object
     ids), copy the kept records back (`0x10243A10`, success only when the copied count equals the source count),
     close.
  6. Only when step 5 succeeded: swap the files (`0x105BDC50`): move the old file to `<file>.bak` (or `.bak1` ..
     `.bak99` when that name exists), move `.temp` to the final name, delete the backup. All three use the Windows
     move / delete calls (`0x1090F900`, `0x1090F8E0`).
  7. When the swap fails: log **"Error saving layer ... Old version restored"** and delete the temp file.
  8. Reopen the layer file and register it with the resource manager.
- **Consequence:** that message cannot come from an object or record write. A failed write in step 5 skips the
  swap and returns failure with no message from this function. The message means a move failed: the old `.layer`
  file is still open somewhere (another handle in CAW, the game during Edit in Game, a virus scanner), the 100
  backup names are used up, or the disk is full. No size, coordinate or object-count compare exists in the saver,
  the swap helper or the object-list writer [verified]. This corrects docs/002 §7.2, which guessed a failed object
  write.
- **Why large worlds hit it more often** is [inferred]: bigger layer files are held open longer by whatever reads
  them, and a save under address-space pressure can also fail earlier in step 5 without this message. A run with
  a file-activity trace on the `.layer` file would name the holder (§8).

## 3. Blend-map writer (open item 3)

- `0x101FA0F0` is the **loader** (it calls the reader `0x101F3190`), not the writer as docs/002 assumed. The saver
  is `0x101FD0D0` (terrain save, called from `0x1023E3B0`); it writes 0x3D8632D0 through `0x101F10E0`, the layer
  map 0x05DA8AF6 through `0x101F12A0`, and the heightmap 0x2AD195F2 through `0x10068510` [verified].
- **Header `0x101F10E0`:** format tag, width, height, tile size 16, 16, layer count (all 32-bit), then one record
  per layer [verified].
- **Layer record `0x101F0DE0`** (shared by both resources): size, tile count, layer byte, then per non-empty tile:
  **index high byte, index low byte**, a flag byte (1 = one uniform value follows, 0 = 256 raw bytes follow). The
  loop runs over every tile index below the tile count and skips empty tiles. The reader takes the two bytes in the
  same order and rejects an index at or above the tile count [verified both sides].
- **At 4096 m:** 256 x 256 = 65,536 tiles, largest index 65,535 = 0xFFFF. It fits exactly, with no off-by-one on
  either side [verified].
- **Past 4096 m:** the writer keeps only the low 16 bits of the index and reports no error, so paint from tile
  65,536 on would be written onto the first tiles. 4096 m is a hard cap of this format in CAW [verified].
- **Tile index order:** `(z / 16) x tilesPerRow + (x / 16)`, row-major, tilesPerRow = ceil(width / 16) (accessors
  `0x101F01B0`, `0x101F02B0`, `0x101F0470`) [verified].
- Side note: the CAW reader accepts square tiles larger than 16 (it rescales into 16 m tiles). Whether the game
  loader does the same is unread; if it does, a 32 m tile file would be a way past 4096 m without a wider index
  [verified CAW reader; use is inferred].

## 4. Lots (open item 5 of docs/002)

- Lot create `0x102323F0` (docs/002; its two callers are `0x109973E0` and `0x109976C0`): allocate 0x4C0 bytes, construct, call the
  lot init `0x10093900`, store an optional string argument. No count check, no table [verified].
- **Lot init `0x10093900`:** takes a new id, sets position and size, creates the floor manager and object layer,
  builds the default floors. Nothing depends on the number of lots or on the world size [verified].
- **Lot id:** from the generator `0x105C0CB0` / `0x105C09E0`: a 64-bit value built from a time stamp, a per-tick
  counter and a 16-bit value from a helper not read, retried until it differs from the previous one. Ids are not sequential and not
  bounded by a count [verified].
- **Bounds resource writer `0x10234820`:** writes its list count as 32 bits [verified].
- The strings `MaxActiveLots` / `PlatformMaxActiveLots` (`0x102338F0`, `0x1023A440`) are a setting for how many lots
  are kept in detail at once, not a total [verified strings; values and use unread].

## 5. Scene quadtree (open item 4 of docs/002)

- The key name `SceneQuadTree` does not exist in `Sims3Common.dll`. The only match is the memory tag
  `Renderer/SceneQuadTreeNode/ObjectList` (`0x10AC950C`), held by one global list (`0x10BD2B48`) that no code refers
  to except its exit-time destructor (`0x10A5D4D0`) [verified, byte scan of the whole file].
- No 2048.0 default box: the only 2048.0f in `.rdata` is the houseboat strip (docs/002); the 17 places in `.text`
  that contain those four bytes are all type-tag compares of the form `(value & 0xFF000000) == 0x45000000`, not
  floats. This also closes the gap in V-002-7 (immediates were not scanned in round 1) [verified].
- The scene constructor `0x104D89C0` builds object tables only [verified].
- Reading: CAW does not carry the game's fixed 0..2048 m culling box and has no ini key for one, so there is
  nothing to raise on the CAW side [inferred; the place where CAW's culling bounds are set was not found]. The
  game still needs `SceneQuadTree=4096,512,7` (sims3-modernization docs/320).

## 6. Lifting the size list (design only)

The gate is the eight-entry list in the `NewWorldDialog` FileOk handler (docs/002 §2.1). No other 2048 or size
constant exists in the managed code of `CAW.exe` or `CSHostWrap.dll` [verified, text search of the decompile].

| Route | What changes | For | Against |
|---|---|---|---|
| **A. PNG swap** | nothing. Pick a valid 2048 PNG in the dialog, replace that file with the 4096 PNG, press OK | no patch at all; the handler disposes the image before it returns, so the file is not locked [verified]; the native loader opens the path again at OK [verified] | manual, once per new world; still unproven until one run (I-002-2) |
| **B. Data edit** | 4 bytes in a **copy** of `CAW.exe`: the list initialiser is one 32-byte block at file offset `0x16E70` (the only occurrence); replace one entry, for example 1792 (bytes at `0x16E88`) with 4096. 2048 stays valid | no IL or metadata edit, file size unchanged; the exe has no strong-name signature (CorFlags 0x3, empty strong-name directory), so the loader does not reject it [verified] | one stock size is lost; needs a patched copy next to the engine DLLs |
| C. IL edit | rewrite the handler to accept any multiple of 256 | cleanest behaviour | needs an IL rewriter and changes method bodies; more to verify |

Recommendation: **A for the first proof** (create, save, reopen, read the size fields), **B for the CAW harness
and regular use**. (corrected 2026-11-26: the harness skips the dialog, players get a proxy `winmm.dll`; docs/009 §5, §7) B belongs in a small patcher of this repo that copies the exe, checks the 32 bytes before
writing and refuses any other build; it never writes into the install. Whether CAW runs from a copied folder is
unread (it may look up its install path); if not, the patched copy needs a launcher design of its own.

Multiples of 256 matter: chunks are 256 m and the count rounds up, so another size would leave a partly filled
last chunk row. Sizes should also stay multiples of 16 (paint tiles).

## 7. What the stitcher must respect (docs/004)

1. **Sample counts.** A world of N metres stores (N + 1) x (N + 1) u16 height samples; the import PNG has N x N
   and CAW copies the last column and row. Four 2048 m worlds have 2049 samples per side each, the joined world
   4097: the shared seam row and column exist twice in the sources and once in the result, so one must be chosen
   or blended. When the result goes through CAW import, supply 4096 x 4096 and expect the outer edge to be a
   copy [verified §1].
2. **Height scale.** The heightmap resource stores its scale values next to the samples (`0x10068510`). Sources
   created with different max heights (100 / 200 / 300) must be rescaled to one before joining [verified fields;
   the rescale rule is inferred].
3. **Tile alignment.** Offsets must be multiples of 16 m (paint tiles) and of 256 m (terrain chunks). A 2048 m
   offset satisfies both. Paint tile indices are row-major with the row length of the **target** world, so every
   index is recomputed: `(tz + offZ / 16) x 256 + (tx + offX / 16)` at 4096 m; the 16 x 16 blocks themselves move
   unchanged [verified §3].
4. **Paint layers.** At most 256 layers in the joined world, layer index one byte. Layers of the four sources must
   be merged by texture, not appended blindly [verified limit; merge rule is design].
5. **Chunk resources.** Per-chunk resources are keyed by chunk origin in metres (`z x 0x10000 + x` in the
   instance id, seen for 0xAE39399F at `0x10254AC0`), so moved chunks need new keys, or are dropped and rebuilt by
   CAW [verified for that type; the other chunk types are inferred to follow it].
6. **Lot ids.** 64-bit generated ids, unique per creation, so ids from four worlds do not collide by construction;
   the stitcher should still check for duplicates (two sources derived from the same EA world share ids) and keep
   ids stable, because layer object lists store 64-bit ids [verified id shape; duplicate risk inferred].
7. **Lot placement.** Each lot's four corners must lie inside the joined bounds, with no overlap (docs/002
   V-002-4); lots keep their 64 x 64 maximum.
8. **Bounds in two places.** 0x90624C1B and 0x06CE4804 must both carry the new size, or every bounds check keeps
   the old area (docs/002 I-002-1).
9. **Caps that sit exactly at 4096 m.** Paint tile index (65,536 tiles, §3) and the physics root (docs/002
   V-002-8): the joined world may be 4096 m and not one tile more.
10. **Routing** is rebuilt by CAW, never merged (docs/004 already says so); nothing read here changes that.

## 8. Open

1. One CAW run: route A, create at 4096, paint one tile in the last tile row, save, reopen, read the size fields
   and the paint back. Confirms I-002-2 and the runtime half of I-002-3; measure CAW memory at the same time.
2. Layer save: which handle keeps the old `.layer` file open when the swap fails (file-activity trace during a
   failing save); whether step 5 failures are reported anywhere.
3. PNG loader `0x1025DDC0` internals, and the sea, road-network and weather init that follow terrain create in
   `InitFromImage`: not read for size limits.
4. Routing rebuild at 4096 m: time and memory, and any size table in it.
5. Where CAW sets its scene culling bounds.
6. Whether a copied CAW folder runs (for route B), and the game loader's handling of paint tiles larger than 16.
7. Chunk mesh residency: how many chunks hold meshes at once in the editor.

## 9. Claims

| ID | Claim | Evidence | Verdict |
|---|---|---|---|
| V-005-1 | Heightmap allocation `0x10069BC0` is `w x h x 2` bytes, 32-bit, no size compare; 33.6 MB at 4097 x 4097 | decompile | verified |
| V-005-2 | Terrain chunks are 256 m, count ceil(w / 256) x ceil(h / 256) in a growable array (`0x101FE410`, `0x101FE320`); chunk meshes use chunk-local 16-bit positions and 32-bit indices (`0x101F4420`) | decompile | verified |
| V-005-3 | No 16-bit world-coordinate math or 2048 / 4096 constant in the 455 heightmap, blend-map and terrain functions swept | decompile text search | verified (search; see §1 caveat) |
| V-005-4 | Layer saver entry is `0x1006D310`; "Error saving layer ... Old version restored" is raised only when the file swap `0x105BDC50` fails after a successful write | decompile | verified |
| I-005-1 | On large worlds the swap fails because the old layer file is still open in another handle | V-005-4; no run | inferred |
| V-005-5 | The blend-map writer (`0x101F10E0` -> `0x101F0DE0`) writes a two-byte tile index, high byte first, matching the reader; 65,536 tiles fit exactly; larger indices are truncated without an error | decompile | verified |
| V-005-6 | Paint tile index is `(z / 16) x tilesPerRow + (x / 16)` | accessors `0x101F01B0`, `0x101F02B0`, `0x101F0470` | verified |
| V-005-7 | No native lot-count limit in `0x102323F0` / `0x10093900`; lot ids are 64-bit generated values (`0x105C0CB0`) | decompile | verified |
| V-005-8 | `Sims3Common.dll` has no `SceneQuadTree` key string and no 2048.0f constant other than the houseboat strip, immediates included | byte scans | verified |
| I-005-2 | CAW has no fixed scene culling box to raise | V-005-8; construction site not found | inferred |
| V-005-9 | The size list initialiser is one 32-byte block at `CAW.exe` file offset `0x16E70`; the exe is not strong-name signed | byte scan, CLR header | verified |
| V-005-10 | The FileOk handler disposes the image before returning | decompiled `NewWorldDialog` | verified |

Changes to docs/002 claims: **I-002-3 -> verified (static; create and save paths)**, see V-005-1..3 and V-005-5.
**I-002-4 -> verified** (V-005-5). V-002-7 scan gap closed (V-005-8). docs/002 §7.2's guess about a failed object
write is refuted (V-005-4). I-002-2 stays inferred until one run.

## 10. Method notes

- Ghidra headless against the round-1 project with `-process Sims3Common.dll -noanalysis -readOnly`, using the
  sims3-modernization `DecompileTo.java`, `StringXrefs.java`, `ScalarRefs.java` and four throwaway scripts (function
  lookup, listing dump, range decompile, and "create the function in memory, then decompile" for code that is only
  reached through a vtable and has no function in the project). The project itself was not changed.
- Byte scans with short Python snippets over the DLL and exe copies. One trap worth knowing: section-relative
  offsets must not have the raw file offset subtracted again, or every address is 0x400 low.

## 11. Live result (2026-11-26, CAW harness, docs/009)

§8 item 1 was run, without the paint part: two jobs created a 4096 m world from a 4096 x 4096 PNG, saved it, and a
new CAW start loaded it again with size 4096 x 4096 (flat map with 4 lots, one of them 64 x 64 at x 4000, z 4000;
and the stitched map of docs/004 at max height 300). Save took 30-63 s, load 3-9 s, peak address space 1.45-1.49 GB
on an empty world. **I-002-2 -> verified. I-002-3 -> verified at run time for create, save, load and lots**
(docs/009 V-009-2..5). §8 item 6: a copied CAW folder runs (V-009-1).

Changes to §6: the harness needs neither route A nor route B (its host calls the create sequence behind the dialog);
route B exists as `tools/caw/caw-setup.ts patch` for lab use on the copy; the form for players is a proxy DLL that
writes the same four bytes in the mapped image at RVA `0x17E70` (docs/009 §7), by Rodney's direction not to edit
`CAW.exe`. Still open from §8: the paint read-back in the last tile row (item 1 rest), items 2-5 and 7.

Note on §11 (2026-11-26, later): the numbers here are measurements inside CAW, not picture readings. CAW's exit can
hang when a game runs beside it (the engine's launcher pipe, docs/009 §10); the harness now frees that exit and
refuses to start beside a game.
