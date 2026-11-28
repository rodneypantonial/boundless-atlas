# Boundless Atlas 4096 RC1: DRAFT (not published)

Status: draft for Rodney. Nothing here is released. Steam only, 1.67. P1 (paged lots) is off.

## Release notes (player words)

**Boundless Atlas 4096 RC1** lets The Sims 3 load a world twice as wide as EA's limit: 4096 m instead of 2048 m, stitched from four 2048 m regions.

### What works
- A 4096 m stitched world loads: `AtlasCawStitchedWN2_4096`, with 459 lots.
- You can move a household in on a lot past the old 2048 m edge.
- Sims route across the 2048 m line, also to the other quadrants.
- Build and buy mode work.
- Save and reload: the household is back, active, on its lot.
- Tested with 5 minutes of normal play on a fresh household (one test machine).

### Known issues
- Saving takes about 80 seconds on this world.
- Panning the map view stutters: the route lock is held up to 6 seconds. A fix is planned (route tiles).
- Setra cannot be reached on foot.
- Create a Sim, then save, is untested.
- Release candidate: tested on one machine and one world. Back up your Sims 3 folder first.

### You need
- The Sims 3 on Steam, version 1.67, with World Adventures (the France quadrant uses it).
- [Apex Radiance](https://github.com/loinyx/Sims3-ApexRadiance) with its RTX Remix bridge (no fallback).
- [sims3-modernization](https://github.com/rodneypantonial/sims3-modernization) (ts3native and ts3fixes, master set m1128 or newer; no fallback).
- Atlas stands down if Apex or Modernization is missing.

### Install (draft: confirm every path on a clean machine before release)
1. Back up `Documents\Electronic Arts\The Sims 3\` and `TS3W.exe`.
2. Install Apex Radiance and sims3-modernization as their READMEs say.
3. Copy `atlas.asi` and `atlas.ini` to `<Steam>\steamapps\common\The Sims 3\Game\Bin\`.
4. Copy `atlas.package` to `Documents\Electronic Arts\The Sims 3\Mods\Packages\`.
5. Copy `AtlasCawStitchedWN2_4096.world` to `Documents\Electronic Arts\The Sims 3\InstalledWorlds\`.
6. In `Bin\Default.ini` (or `Sims3.ini`) under `[Config]` set `SceneQuadTree = 4096,512,7`.
7. Start the game through Apex and pick the new world. Check `Bin\atlas.log`: it must show `atlas 0.3.21`, `rebase on`, and `scene quadtree: root 4096 x ... depth 7`.

`atlas.ini` settings used by the gate (all other switches stay 0): `[WorldSize] PhysicsRootM=0, SceneQuadTreeM=4096`, `[Rebase] Enable=1, SliceMs=8, FallbackMs=200, Verbose=0, SeaWindow=0, SeaRange=0, SeaLocal=0`, `[PagedLots] Oop=0` (P1 off), `[Diag] ConfigProbe=1`.

### Editing the world in CAW (optional)
The world was built with our patched CAW copy, not stock CAW. To edit it yourself, make a patched copy of your own CAW with `node tools/caw/caw-setup.ts copy --from "<CAW install>"` then `node tools/caw/caw-setup.ts patch --size 4096` (4-byte size-list edit, never touches your install). Read the Creator guide in README.md first. Never rebuild routing on a world above 4096 m in CAW. (The note said `tools/caw-patch.ts`; that file does not exist, the tool is `tools/caw/caw-setup.ts`.)

## Assets

| Asset | Size | Source | In git |
|---|---|---|---|
| `atlas.asi` 0.3.21 | 793,600 B (775 KB) | s3 `game-copy/atlas-main20n-1127/`, sha256 `aa50842e4f1e7e31647344848f4f565c7ee75e6cf9fabbc6dd862bf6caa9f601` | no (build output) |
| `atlas.package` (script half, pkg=611eb58c) | 510,483 B | s3 `game-copy/mod-sets/atlas-main20n-1127/`, sha256 `9e515272d8626966cd80b86faf72a305c7148b121ac57a763b1ba7598f30080d` | no |
| `atlas.ini` | 31.6 KB | `native/atlas/atlas.ini`, with the settings above | yes |
| `AtlasCawStitchedWN2_4096.world` | 412,123,344 B (393 MB) | s3 `game-copy/worlds/p0/` | NO, separate asset |
| this note + install steps | small | this file | yes |

The asi is the exact build the gate passed on. It was built from Atlas 4dc6d22; main 00a6d72 changed no native or script-half source (docs-only), so it is the main build. `atlas-oop.dll` is not shipped: it is only for P1 (Oop=1), which is off.

## Checklist (before publishing)
- [ ] Rodney answers the open questions below.
- [ ] Clean-machine install test: steps above, atlas.log lines match, world loads from the menu.
- [ ] Rebuild asi from main with `native/atlas/build.cmd`; sha256 matches `aa50842e...` or re-run the gate on the new hash.
- [ ] Zip asset 1 (asi, ini, package, notes) and asset 2 (the world) separately; record sha256 of each in the release page.
- [ ] Check `atlas.package` and the asi carry no EA content; world asset decision made.
- [ ] Release page: notes above, requirements, known issues, "RC, back up saves".
- [ ] Tag on Atlas main (private repo: tag only, publish only after OK).
- [ ] Tell Apex and Modernization owners the dependency gate message players will see.

## Open questions for Rodney
1. **EA content:** the world file is built from EA's world data (terrain, objects, lots from the stock worlds). Can we distribute it, or must players build it from their own install with our stitch tool? The repo rule is no EA worlds in git.
2. **Hosting:** a 393 MB asset: GitHub release (2 GB limit per asset, but the Atlas repo is private), Nexus, or a file host?
3. **Version tag:** `v0.3.21-rc1`, `4096-rc1`, or `0.4.0-rc1`?
