# Boundless Atlas

A mod and tools for The Sims 3 that aim to make **larger worlds** possible: beyond the 2048 m limit of today's worlds and EA's Create a World tool (CAW), and later streamed, unbounded worlds.

Status: **planning**. Nothing is released yet.

## Scope

- **Mod:** lift the game's world-size caps (bounds, terrain grid, tile and chunk indexes, scene and physics trees) and stream regions in and out, with sidecar save files for region state. The research is in [sims3-modernization](https://github.com/rodneypantonial/sims3-modernization) docs/320 (cap inventory and streaming design) and docs/321.
- **Tools:**
  - a patched CAW: lift the 2048 m map and placement limits, fix the save and layer limits and the known crashes, and make Edit in Game work with the EA app;
  - an automated test harness for CAW: an agent inside CAW that builds, edits and saves worlds from code, plus checks of the saved world file and a load test in the game;
  - a world generator for large test worlds.
- **CAW fixes** live here: bugs and crashes in EA's Create a World tool itself, not only the size limits.

## Baseline

Boundless Atlas builds on, and is always tested on top of:

- [sims3-modernization](https://github.com/rodneypantonial/sims3-modernization): its ts3native and ts3fixes builds. Every **performance** change that bigger worlds need (far-Sim and far-object models, caps in its own code, offload work) is made there, not here.
- [Apex Radiance](https://github.com/loinyx/Sims3-ApexRadiance) with its RTX Remix bridge: the renderer and memory baseline, the same stack sims3-modernization tests on.

This repo adds only what is specific to larger worlds: the world-size patches, streaming, the CAW patch and fixes, the CAW test harness and the world generator.

## Creator guide: a world set in CAW (draft, not tested in CAW yet)

A large world is a **set** of 2048 m regions, each edited in stock Create a World, not one big CAW world (docs/047). Every step below is a tool in this repo; none has run against a live CAW yet.

1. **Plan the set.** 2 x 2 regions = 4096 m, 4 x 4 = 8192 m. Split a block or generate regions: `node tools/world-stitch.ts split ...`. The main region `<Set>.world` stays 2048 m.
2. **Open one region:** `node tools/caw/region-chain.ts open <Set>.atlas.json --region X,Z --run`. CAW opens a copy of the region with the neighbours shown as far stand-ins in the layer `AtlasStandIns`. The stand-ins are a view only: do not put anything in that layer.
3. **Edit inside the 2048 m square.** CAW keeps lots inside it. Paint textures count set-wide: at most 256 different ones if the set is ever built as one EA world.
4. **Save in CAW** (File > Save, same file) and close CAW.
5. **After the save:** `node tools/caw/region-chain.ts post-save <Set>.atlas.json --region X,Z`. It takes the stand-in layer out, packs the region, installs it (the old file goes to `backup\`), matches the seams with the neighbours (`repair`) and writes the CAW routing job. Run that job (`node tools/caw/caw-run.ts <job>`), then `region-chain.ts finish <Set>.atlas.json --routed <job folder>`.
5b. **Seam work (roads, coasts, a ridge across two regions):** `node tools/world-stitch.ts window cut <Set>.atlas.json --centre X,Z --out <dir>\<Name>.world` writes one 4096 m world: the region plus 1024 m of each neighbour. Edit it in CAW, save, then `node tools/world-stitch.ts window merge <Set>.atlas.json <dir>\<Name>.world`. Only the centre's trees and decor are in the window; keep new objects inside the centre, end a road at a junction on the seam, and keep lots off the seams; merge refuses otherwise and never writes the main world.
6. **Check the set:** `node tools/world-stitch.ts check <Set>.atlas.json`. It closes a region with a lot outside its square or a stand-in layer left in, and refuses a set that cannot be built (paint over 256 textures with a block listed, regions over 4096 m).

Never rebuild routing on a world above 4096 m in CAW: its routing build wraps there (docs/047 §1.4); the harness refuses it. On a whole 4096 m world, the optional patch switch `[CawB7] UndoLimit=3` cuts terrain undo memory (10 kept strokes x 2 heightmap copies = 671 MB at 4096 m).

## Rules

- No EA game or tool files, decompiled code, saves or leaked source in this repo. Behaviour comes from reverse engineering our own installed copies.
- Household Sims are never changed by streaming or far simulation.
- Nothing extra goes into `.sims3` saves: region state lives in sidecar files.

See [AGENTS.md](AGENTS.md).

## License

MIT, see [LICENSE](LICENSE). Not affiliated with or endorsed by Electronic Arts. The Sims is a trademark of Electronic Arts Inc.
