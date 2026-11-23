# Agent rules for Boundless Atlas

For AI coding agents and humans. This project follows the standards of [sims3-modernization](https://github.com/rodneypantonial/sims3-modernization): its `AGENTS.md`, `CLAUDE.md`, `CONTRIBUTING.md` and docs layout (`PLAN.md` as resume point, `docs/index.md` one line per doc, inference ledger, switches default off with household exemptions, regex test cases, version read-backs, script self-tests, measure before build, smoke before timing). Anything below is in addition.

- **Baseline:** test on sims3-modernization's current builds plus Apex Radiance with its bridge (Bin state `apex`). Never test without that baseline.
- **Where work goes:** performance work that larger worlds need goes to sims3-modernization (far-Sim and far-object models, its own caps, offload). This repo holds the world-size patches, streaming, the CAW patch, CAW bug fixes, the CAW test harness and the world generator.

- **No EA content:** never commit EA game or CAW binaries, packages, worlds, decompiled code or saves. Never read, use or link leaked EA source. Reverse engineer our own installed copies only, and keep copies in `game-copy/` and `caw-copy/` (ignored).
- **Mark claims** as verified, community-reported or inferred.
- **Household Sims untouched:** streaming and far simulation never change household or selected Sims; unknown scope counts as household.
- **Sidecar saves only:** region and parked state go in sidecar files next to the save, never inside `.sims3`.
- **Build for unbounded worlds:** no world-size constants; bounds read at use; region-keyed caches with invalidation.
- **Tests:** every CAW or game change gets an automated check (CAW agent commands, world file checks, game load jobs). Large-world gameplay tests wait for a purpose-built test world.
- **Small packages with handoffs:** work is split into scoped packages (see sims3-modernization docs/332).
- **Commits:** `<gitmoji> <summary>`, a body, last line `Assisted with AI`. Never a tool-specific trailer.
- **Scripts:** TypeScript run with `node script.ts` (Node >= 22.18), cross-platform unless Windows-only for a reason.
