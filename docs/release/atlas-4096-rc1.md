# Boundless Atlas v0.4.0: contributors-only pre-release (DRAFT, not tagged, not published)

Decided by Rodney (2026-11-28): this stays in the **private** Atlas repo. A tag `v0.4.0` plus a GitHub **pre-release on the private repo**, for contributors only. Never public. No world file is shipped. The tag and the release are not created yet: they wait for Rodney's go.

Scope: Steam 1.67 only, P1 (paged lots, `[PagedLots] Oop`) off. Atlas native 0.3.21.

## What works (gate passed on WN2, one machine)
- A 4096 m stitched world loads (459 lots).
- A household moves in past 2048 m; Sims route to the other quadrants.
- Build and buy mode work.
- 5 minutes of play, save, reload: the household is back and active on its lot.

## Known issues
- Saving takes about 80 s on this world.
- Map-view panning stutters: route lock holds of up to 6 s (fix planned: route tiles).
- Setra is unreachable on foot.
- CAS then save is untested.
- Tested on one machine and one world.

## Requirements
- The Sims 3 on Steam, 1.67, with World Adventures (France quadrant and its tomb and camp scripts).
- [Apex Radiance](https://github.com/loinyx/Sims3-ApexRadiance) with its RTX Remix bridge, and the sims3-modernization ts3native and ts3fixes (master set m1128 or newer). No fallback: Atlas stands down without them.
- Checkouts of sims3-modernization (beside this repo, or `S3M_ROOT`) and this repo; Node >= 22.18; Windows.
- For building the world: Create a World (CAW) installed, 7-Zip for Setra, about 2 h of a quiet machine, 10 GB free.

## Setup
1. Back up `Documents\Electronic Arts\The Sims 3\` and `TS3W.exe` (keep `TS3W.exe.orig`).
2. Install Apex and sims3-modernization as their READMEs say.
3. Native: `native\atlas\build.cmd` (Visual Studio x86 C++ tools) builds `atlas.asi` into `native\atlas\out\`. The gate used the build with sha256 `aa50842e4f1e7e31647344848f4f565c7ee75e6cf9fabbc6dd862bf6caa9f601` (main 00a6d72 has the same native and script source). A rebuild may differ in bytes: re-pin before running the gate.
4. Copy `atlas.asi` and `atlas.ini` (from `native\atlas\`) to `<Steam>\steamapps\common\The Sims 3\Game\Bin\`, and the script half `atlas.package` to `Documents\Electronic Arts\The Sims 3\Mods\Packages\`.
5. `atlas.ini` as the gate ran it (every other switch 0): `[WorldSize] PhysicsRootM=0, SceneQuadTreeM=4096`; `[Rebase] Enable=1, SliceMs=8, FallbackMs=200, Verbose=0, SeaWindow=0, SeaRange=0, SeaLocal=0`; `[PagedLots] Oop=0`; `[Diag] ConfigProbe=1`. And `[Config] SceneQuadTree = 4096,512,7` in `Bin\Default.ini`.
6. Build the world (next section), then start through Apex and pick the world. `Bin\atlas.log` must show `atlas 0.3.21`, `rebase on`, `scene quadtree: root 4096 x ... depth 7`.

(Install paths are taken from the test harness: confirm them on a clean machine.)

## Build the world locally
The world is built from four 2048 m source worlds. It holds EA and community content, so nobody ships it.

| Quadrant | Source | Kind | Where to get it |
|---|---|---|---|
| (1,1) | France | EA, World Adventures (EP1) | your install: `<The Sims 3>\EP1\GameData\Shared\NonPackaged\Worlds\France.world` (found automatically) |
| (0,1) | Isla Paradiso - Bridges - WA (skzmyg) | community, modified EA island | https://modthesims.info/d/700495 |
| (1,0) | Great Sunset Valley 1.1 (xXSpejderpigenXx) | community, modified Sunset Valley; asks for a credit link | https://modthesims.info/d/693640 |
| (0,0) | Setra (Pyronium3) | community, new desert world; nine-part RAR | https://modthesims.info/download.php?t=468182 |

Three of the four are community worlds we cannot redistribute. Put the three downloads (the `.Sims3Pack` or the extracted `.world`) in `game-copy\world-sources\` (ignored by git).

```
node tools/world-build.ts check            # sources, France and the s3 checkout found?
node tools/world-build.ts stitch           # step 1 only, about 30 s; fails unless 459 lots and coast gate 44 of 44
node tools/world-build.ts build --caw "<Create a World install folder>" --install
node tools/world-build.ts --self-check
```
`build` stitches, makes the CAW copy (`caw-copy\`, never your install) with the 4096 size patch, runs CAW job `stitched-4096-wn2` (terrain from the PNG, 459 lots injected, sea 28.0736 m, routing rebuild, save: 1.5-2 h), moves our injected lot files aside (CAW's own win per id), packs with `world-pack.ts`, and with `--install` copies `AtlasCawStitchedWN2_4096.world` into `InstalledWorlds`. The output is `game-copy\world-build\AtlasCawStitchedWN2_4096.world` (about 393 MB).

Checked 2026-11-28: with our copies of the sources, the stitch step is byte-identical to the WN2 run (PNG, lots.csv, cells.csv, report.txt; 459 lots, coast gate 44 of 44). Full run 2026-11-28 (`build --name AtlasWB_4096`, Windows 11, i7-11800H): 10 min 46 s end to end (stitch 30 s, CAW job about 10 min, pack). Result `AtlasWB_4096.world`: 412,110,337 B (393 MB; WN2 412,123,344 B), 35,383 resources with the same count per type as WN2, 459 lots all listed in the lot index, 2 layer headers byte-identical to their re-encoding, imposters 1098 models / 4176 images as WN2, sea 28.07 m, coast gate 44 of 44. In game (queue run, Apex stack): load, make_household in The Ivy House, switch, save: PASS; the save took about 80 s. Byte-equal output is not expected and not required. Different versions of a community world change the lot count: the script then stops after the stitch.

Stock-EA substitute (proposal, not built): Sunset Valley or Bridgeport (base game), Isla Paradiso (Island Paradise) and France instead of the three community worlds. It is a different world: the 459 / 44 checks, the lot ids and the gate would need a new validated run.

### Editing in CAW
The tool is `tools/caw/caw-setup.ts` (`copy`, `patch --size 4096`), not `caw-patch.ts`. See the Creator guide in README.md. Never rebuild routing above 4096 m in CAW.

## Run the gate
In the sims3-modernization checkout, on a quiet machine with no game running: `node tools/harness/queue.ts tools/harness/queues/atlas-poc-gate-wn2-1128.json --no-smoke` (about 25 min). It loads the world, makes a household past 2048 m, routes to two other quadrants, plays 5 min, saves, reloads and checks the household. The queue pins the asi by sha256; re-pin after a rebuild.

## Assets of the pre-release (private GitHub release)
| Asset | Size | Note |
|---|---|---|
| `atlas.asi` 0.3.21 | 793,600 B | sha256 `aa50842e...`; our code |
| `atlas.package` (pkg=611eb58c) | 510,483 B | sha256 `9e515272...`; our code |
| `atlas.ini` | 31.6 KB | from `native/atlas/atlas.ini` |
| `tools/world-build.ts` and the repo tools | in git | builds the world |
| these notes | in git | |
| world file | not shipped | built locally |

`atlas-oop.dll` is not included: it is only for P1.

## Checklist (before the tag)
- [ ] Rodney's go for the tag `v0.4.0` and the private pre-release (marked pre-release).
- [x] `world-build.ts build` run end to end 2026-11-28 (see above). Still to do: once on a clean machine (a contributor's own CAW install).
- [ ] Rebuild the asi from main, compare sha256 with `aa50842e...`, or re-run the gate on the new hash.
- [ ] Zip asi, ini and package; record sha256 in the release page.
- [ ] Confirm the install paths above on a clean machine.
- [ ] Release page: this document, marked pre-release, repo private.

## Decisions closed
- Distribution: private repo only, contributors only. No public download.
- World file: never shipped; built locally with `tools/world-build.ts`.
- Version: `v0.4.0`, pre-release.
