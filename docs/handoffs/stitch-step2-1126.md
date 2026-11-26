# Handoff: stitcher step 2 (2026-11-26)

Package: carry more than the heightmap across the four Mod The Sims worlds (docs/004 step 2), plus three seam fixes
the coordinator asked for after the first CAW run. Result doc: `docs/004-stitched-world-route.md` §3.2 (seam rules),
§3.7 (step 2), §8.1 (rerun). Earlier handoff of the route: `handoffs/stitched-world-1126.md`.

## Done

- `tools/world-stitch.ts`: `stitch` now runs step 2 after the heightmap (skip with `--no-carry`). Readers, writers
  and merges for the paint map 0x3D8632D0, the mask 0x05DA8AF6, the road resource 0x9063660E and the bounds pair;
  readers for the paint header 0x9063660D and the layer lists 0x03D86EA4 / 0x04A4D951; key table for the terrain
  cells. `--self-check` covers every format with synthetic fixtures and runs step 2 end to end on four synthetic
  worlds (no new regex).
- Byte layouts in docs/004 §3.7, claims V-004-9..14. Q2 and Q5 of docs/004 §6 are answered, Q6 partly.
- Lot position is a corner, rotation sense known, lot id = resource instance (V-004-12); `lots.csv` has an `id`
  column and the drop test is now "the blend moved the terrain under the lot".
- Seam rules: sea floor kept (no shelf beside a hill), running mean along the seam (`--smooth 16`), added slope
  capped (`--slope 0.5`, the band widens per line, up to 337 m here).
- Setra's sea level checked against two more signals in the file and kept at 9.5 m (docs/004 §8.1).
- Run on the four worlds; output in `game-copy/worlds/stitched/` of the sims3-modernization checkout:
  `stitched-4096.png` (new), `lots.csv` (new, 461 keep), `report.txt`, `carry-report.txt`, `paint-layers.csv`,
  `cells.csv`, `objects.csv`, `res/3D8632D0.bin`, `res/05DA8AF6.bin`, `res/9063660E.bin`, `res/90624C1B.bin`,
  `res/06CE4804.bin`. The first PNG and lot table are kept as `stitched-4096.v1.png` and `lots.v1.csv`.

## CAW check of the new PNG

`node tools/caw/caw-run.ts tools/caw/jobs/stitched-4096.json` was run once (16:25, one CAW, none other running):
create and save passed, then the host hung on the close step ("not responding", no dialog logged, 4.5 minutes);
it was stopped with `taskkill /T /F /PID` for that one process id. Verdict FAIL, second start not run, no new
screenshots; not retried. Folder: `probe-out/caw/stitched-4096-20261126-162536/` (`run1-host.log` shows memory
samples going on after `step end n=7 op=close`). The saved world was measured by file instead (docs/004 §8.1). For
the harness owner: the first run of the same job exited 0.3 s after close.

## Blocked

1. **Joined paint header 0x9063660D.** 106 of the 256 cell records end in a 7-33 KB block that lists layer
   numbers again; it is not decoded, so the layer renumbering cannot be applied there. Without the header the joined
   paint map has no texture list. Ways on: decode the block (CAW loader `0x101FA0F0`), or test whether CAW rebuilds
   it when the flag is cleared.
2. **Object transforms.** Object ids and names are listed per layer; positions sit in 0x4D1A5589, not decoded
   (CAW layer saver `0x1006D310`).
3. **Built lots.** Only the lot record is read; about 36 resource types share a lot's instance.
4. The 21 / 28 bytes after the size fields of the two bounds resources are copied from Setra, meaning unknown.

## Open, in order

1. Package step: put `res/*.bin` into the CAW save (sims3-modernization `tools/world-gen.ts` writes world
   packages), then one CAW open through the harness. Roads and bounds can go first; paint waits for Blocked 1.
2. Lots from `lots.csv` through the harness `lot` step: `x` / `z` are the corner, the rectangle grows by
   u (cos r, -sin r) and v (sin r, cos r).
3. Blocked 1 and 2 (CAW static pass).
4. Road pieces inside the seam bands lie on changed terrain; roads are not joined across seams. Hand work in CAW.

## Not checked

- Nothing was loaded in the game, and the carried files were not opened in CAW.
- Meaning of the mask values 0 / 128 / 255, of the third float of a road junction, of a road `kind`'s top byte and
  of road list 5 (bridges is a reading from the counts); the seventh 16-bit count loop of the game loader
  (docs/006 row 6) is not matched to a field.
- Paint layer order is assumed to matter (I-004-5).
- Setra's lot names are empty in `lots.csv`: a version 45 record keeps the name after the size fields, not read.
- REA was tried once for the road loader `0xB80E40` and timed out after 150 s; the layouts come from the files.

## Rules that applied

- The four worlds are untrusted downloads: parsed as data only, every count and length checked, nothing executed.
- No creator or EA bytes in the repo: layouts, counts and offsets only. Outputs stay in the ignored folder.
- CAW through the harness only, one at a time; no game start.
