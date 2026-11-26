# Handoff: stitched-world route (2026-11-26)

Package: second route to the WS-0 large test world (Rodney's decision of 2026-11-26: join four Mod The Sims worlds).
Result doc: `docs/004-stitched-world-route.md`. Rodney chose the recommended four (2026-11-26). Step 1 of the
stitcher is built and run; **next is Rodney's CAW run (below).** The hand-build route of `docs/003` is unchanged.

## Done

- Candidate list of 8 MTS worlds with URL, size, packs and terms; 4 recommended plus 1 spare (doc §1).
- Sizes and edge heights read from the downloaded files; two page sizes were wrong (doc §0, V-004-1).
- Stitching design in two steps, tool commands, seam rule, what CAW regenerates (doc §3).
- Open questions Q1-Q9 with where each can be answered (doc §6); Q3 and Q7 answered from the files.
- `tools/world-stitch.ts` (`info`, `layout`, `stitch`, `--self-check`), run on the four: 4096 x 4096 PNG, lot table
  (461 of 463 kept) and report in `game-copy/worlds/stitched/`; best placement and seam numbers in doc §3.6.
- 7-Zip installed with winget; Setra unpacked and measured (2048 m).

## Open, in order

1. Rodney, in CAW (answers Q8): File > New World, Browse to any valid 2048 PNG, and before pressing OK replace that
   file with a copy of `stitched-4096.png` (same name); max height 300; then save, close, reopen. If the dialog
   refuses or CAW crashes, note where: the fallback is the size-list patch (docs/002 §5.3).
2. Rodney, if it opens: set the sea level to 29 with the sea level tool, look at the four quadrants (flooded or dry
   areas mean a wrong sea estimate; tell the agent which quadrant and roughly by how much) and at the two hill seams.
3. Agent: rerun `stitch` with corrected `--sea` and a wider `--seam` where needed (under a minute per run).
4. Then lots from `lots.csv` (by hand, or the CAW harness), roads, paint, routing rebuild, export.
5. CAW round 2 (other agent): Q1, Q2, Q4, Q5, Q6, Q9.

## Local state (ignored, not in git)

In the sims3-modernization checkout, `game-copy/worlds/<name>/` with the archive and an `extracted/` folder each:

| Folder | File | sha256 |
|---|---|---|
| `isla-paradiso-bridges` | `Isla Paradiso - Bridges - WA.rar` | `89b702bd16990b7b246aabe409fc258306fa2bc40b6fa591d41506d646a795fa` |
| `champs-les-sims-empty` | `V1-ChampsLesSims-UnpopulatedEmpty.zip` | `82293aefd08afb989284c267ca107ab9b47b4110383893edf1884a8e25cd864a` |
| `great-sunset-valley` | `GreatSunsetValley1.1.zip` | `d92cecb10600686f60f76403cb0052671b4422da25e5fc73c64d1a4cfd923efa` |
| `bigger-builders-island` | `(Bigger)BuildersIsland.zip` | `517823d7ae35775b92d72785d1afc5cfc2be03751d3adc5697c2462f2317eb9a` |
| `setra` | `SetrabyPyronium3.part01.rar` | `86071a83b6e1bcc0000343c9c79d4b6d4b5a0c11c88a1820580f4bf05cd55dd5` |
| `setra` | `SetrabyPyronium3.part02.rar` | `079a48f4a4f3f0a15d04f1dec2abff13c2257ec11fa4eaba43b2c3fb7f60f847` |
| `setra` | `SetrabyPyronium3.part03.rar` | `c049ff12cae7e5d8a6eef912f4b19f89eb73db24922fccf6e77798936bf1498c` |
| `setra` | `SetrabyPyronium3.part04.rar` | `d23699694ad0cb5cd5edf7e125fc169cd45555919886eb53f2ed833aeceea939` |
| `setra` | `SetrabyPyronium3.part05.rar` | `ce56dbcdeb09606184d8185c4109b5875567e05b298e4c3cea2f51220e1e09fa` |
| `setra` | `SetrabyPyronium3.part06.rar` | `613b278e9f963258be81dccae8c2e148a3e3c13999470219011a17654fe8bbef` |
| `setra` | `SetrabyPyronium3.part07.rar` | `920381a6184a919ebbc728dc42bff14215365196946ff22766e80c6854a36f4e` |
| `setra` | `SetrabyPyronium3.part08.rar` | `687de8ebf730f0bce9d8bac7b47e89bc309096d906e19b8d8add3ce3fdf0236a` |
| `setra` | `SetrabyPyronium3.part09.rar` | `b38c6592a0bc84362985cce5df403a46d361c381ccbab51d8bedd61c534f604f` |

Each unpacked Sims3Pack has its world package written next to it as `<name>.world` (by a scratch script; the tool
reads the Sims3Pack directly). Stitch output: `game-copy/worlds/stitched/` (`stitched-4096.png`, `lots.csv`,
`report.txt`); rerun command in doc §3.6.

## Not checked

- Finnington: not downloaded, size is the page's "medium".
- No CAW or game run: whether CAW accepts the 4096 PNG is unproven. The four sea levels are estimates from lot
  heights. Whether a lot position is a corner or the centre, the rotation sense and which way x and z point on the
  map are not known. The PNG was not opened in an image viewer; its header, size and pixel round trip are covered by
  the self-check only.
- Creator policy pages behind the "View Policy" links were not opened; the terms column quotes the download pages.

## Rules that applied

- No creator or EA file, asset or decompiled code in this repo. Downloads stay in an ignored folder and were only
  read as data; nothing from them was executed.
- No login by the agent. Two downloads went through the sims3-modernization `tools/mts-helper` CLI in Rodney's own
  browser session, as relayed by the coordinator; the other three needed no login.
- Creators' terms: private use only; no re-upload, no publishing of a stitched world.

## Update: CAW run (2026-11-26, CAW harness)

The stitched PNG went through CAW: created at 4096 m, saved, reopened, sea level 29 (docs/004 §8, docs/009 §5; job
`tools/caw/jobs/stitched-4096.json`, PASS). Three quadrants look right; Setra has water standing in channels
(14.5% under water), so its sea estimate of 9.5 m needs a check against the source. Hill seams: largest step 27.4 m
(Setra / Isla Paradiso, x 1404) and 38.4 m (Great Sunset Valley / Champs Les Sims, x 3868) over 32 m. Rerun after a
stitcher change: `node tools/caw/caw-run.ts tools/caw/jobs/stitched-4096.json` (about 4 minutes).
