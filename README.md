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

## Rules

- No EA game or tool files, decompiled code, saves or leaked source in this repo. Behaviour comes from reverse engineering our own installed copies.
- Household Sims are never changed by streaming or far simulation.
- Nothing extra goes into `.sims3` saves: region state lives in sidecar files.

See [AGENTS.md](AGENTS.md).

## License

MIT, see [LICENSE](LICENSE). Not affiliated with or endorsed by Electronic Arts. The Sims is a trademark of Electronic Arts Inc.
