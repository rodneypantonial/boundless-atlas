# Handoff: stitched-world route (2026-11-26)

Package: second route to the WS-0 large test world (Rodney's decision of 2026-11-26: join four Mod The Sims worlds).
Result doc: `docs/004-stitched-world-route.md`. **Draft: waits for Rodney's choice between the recommended four and
the cheaper variants of doc §5.** The hand-build route of `docs/003` is unchanged.

## Done

- Candidate list of 8 MTS worlds with URL, size, packs and terms; 4 recommended plus 1 spare (doc §1).
- Sizes and edge heights read from the downloaded files; two page sizes were wrong (doc §0, V-004-1).
- Stitching design in two steps, tool commands, seam rule, what CAW regenerates (doc §3).
- Open questions Q1-Q9 with where each can be answered (doc §6).

## Open, in order

1. Rodney: unpack the nine Setra RAR parts into `game-copy/worlds/setra/extracted/` (needs 7-Zip or WinRAR), or
   install 7-Zip so an agent can.
2. Rodney: choose the four worlds, or one of the cheaper variants (doc §5), and 4096 m or 2048 m.
3. Agent: `tools/world-stitch.ts` step 1 (`unpack`, `layout`, `stitch`, `lots`, `check`) with a self-check on
   synthetic data (~60-90 min). The scratch script used for this doc was throwaway and is not in the repo.
4. One CAW run for Q8 (4096 PNG through the file swap) before any 4096 m stitch is tried.
5. Ghidra / file decodes Q2-Q7 and Q9, only for step 2.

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

Each unpacked Sims3Pack has its world package written next to it as `<name>.world` (by the scratch script).

## Not checked

- Setra: size, terrain and edges (not unpacked). Finnington: not downloaded, size is the page's "medium".
- No CAW or game run; no stitched file was made. Sea level, metres per sample, coordinate orientation and every
  step-2 layout are open (doc §6).
- Creator policy pages behind the "View Policy" links were not opened; the terms column quotes the download pages.

## Rules that applied

- No creator or EA file, asset or decompiled code in this repo. Downloads stay in an ignored folder and were only
  read as data; nothing from them was executed.
- No login by the agent. Two downloads went through the sims3-modernization `tools/mts-helper` CLI in Rodney's own
  browser session, as relayed by the coordinator; the other three needed no login.
- Creators' terms: private use only; no re-upload, no publishing of a stitched world.
