# 027. Apex Launcher and restart host: how they handle worlds and saves, and what Atlas must follow (2026-11-26)

Rodney (2026-11-26): "We also consider the Apex launcher when building the saves so Apex can load it properly."

Static study, no game run, no build. Read for this doc: Apex Radiance upstream `loinyx/Sims3-ApexRadiance` default
branch at `22b102ec` (release 4.1.2, 2026-11-26), fetched into the s3 fork checkout `game-copy/apex-oop-helper-1120`
and read with `git archive` (no checkout changed): `installer/ApexSetup.Core` (Saves, SaveInfo, SaveHealth,
SaveCopies, SaveBackups, SaveClean, SaveContents, Dbpf, Launch, Expansions, ModAdd, ModInstall, Mods, ModFind,
ModConflicts, ModConflictsHooks, GameCaches, Compat, Engine), `installer/ApexSetup/MainWindow.Launcher.cs` and
`MainWindow.Saves.cs`, `native/ts3wrap/` (ts3wrap.cpp, restart_channel.h, relaunch_rules.h),
`features/restart_host.cpp`, `features/save_name_fix.cpp`, and Apex's own pages `docs/features/launcher/*.md` and
`docs/features/performance/restart-host.md`. Atlas docs 007, 020, 022, 025, 026; s3 docs/343 and 361. PR list of the
Apex repository (GitHub, 2026-11-26).

All Apex line references are `file:line` at `22b102ec`; paths are relative to the Apex repository root
(`Core/` = `installer/ApexSetup.Core/`). Tags: **[verified]** = read in source in this pass; **[Apex doc]** = Apex's
own feature page says so, code not re-read; **[inferred]**; **[unknown]** = needs a game run or EA disassembly.

## 0. Verdict

- **Apex never parses a world's terrain, paint or lots, and never reads anything outside `Saves\`, `Mods\`,
  `InstalledWorlds\` (top level only), the game's `Worlds` folder and its own folders.** None of the Atlas formats
  (v4 paint, 8192 m worlds, the manifest, page folders, sidecars, placement file) is opened by Apex, so nothing in
  Apex chokes on them while loading or listing [verified].
- **Loading a save through Apex is plain EA:** Play and the restart host both start `TS3W.exe` with
  `-worldFile:"<name>.sims3"` (`Core/Launch.cs:12-18`, `native/ts3wrap/restart_channel.h:38-57`). Whatever EA and
  Atlas do with a normal start, they do the same here. The restart host's relaunch starts a new game process,
  which starts its own host, so the Atlas dependency gate (docs/025 §6.1) simply runs again [verified].
- **Two real breaks, both in save management, both because the pages live outside `Saves\` by design (docs/007
  §6.1):**
  1. **Restoring an older Apex backup** (zip of the `.sims3` folder only, `Core/SaveCopies.cs:80-124`) brings back a
     save whose stamp no manifest under `ts3native\lw\<key>\` matches once the page folder has moved on two saves;
     docs/007 §6.4 step 5 has by then deleted the pages only that older state referred to. Result: the paged lots
     of that restore are lost (they load unfurnished, docs/007 §5).
  2. **Export / import of a save between machines** through Apex carries no pages, no far sidecar and no placement
     file. Result: the same as a load without the mod for paged lots; far Sims reseed (s3 docs/361 §2.3).
- **World install through Apex's Add is wrong for a world set:** it copies `.world` files into the game's
  `GameData\Shared\NonPackaged\Worlds` (admin), renames a file whose name is taken (`<name> (2).world`), refuses an
  archive that unpacks past 2 GB, and its Worlds list hides game-folder worlds whose name contains `_` (which is
  every `<set>_rXX_ZZ.world` of docs/022 §3.1, the main world included). Atlas sets must be installed by the Atlas
  tool into `InstalledWorlds`.
- **Cosmetic:** every top-level `.world` in `InstalledWorlds` is listed as "a world you can start a new game in",
  so region and block files show up as separate custom worlds; a save with several region `.nhd` files shows a long
  world list on its card.
- **Rules for Atlas tools: §2. Apex changes: four generic PR proposals, §3** (plus the two open channel PRs
  #157 / #158 of docs/025).

## 1. Compat table

### 1.1 What the launcher and the host do (the behaviours)

| # | Behaviour | What it touches | Source |
|---|---|---|---|
| B1 | Worlds screen | top-level `*.world` in each pack's `GameData\Shared\NonPackaged\Worlds` (names with `_` or ending in `Test` hidden) and in `Documents\...\InstalledWorlds` (nothing hidden); picture = DBPF index + one picture resource | `Core/Expansions.cs:194`, `:196-215`, `:172-184`; screen `ApexSetup/MainWindow.Launcher.cs:404-448` |
| B2 | Add (install) a `.world` | copied into the game's Worlds folder (`GameData\Shared\NonPackaged\Worlds`, admin copy), name taken -> `<name> (k).world`; DBPF 2.0 header and index check; archives capped at 2 GB / 20,000 entries | `Core/ModAdd.cs:119`, `:387-399`, `:408-426`; `Core/ModInstall.cs:12-36`; `Core/ModConflicts.cs:526-527`; `Core/ModAdd.cs:57` |
| B3 | Saves list, card, health | every `Saves\*.sims3` folder; last played = newest top-level file (no `.backup`, no `*.tmp`); world/household from `Meta.data` (type `0x628A788F`); worlds = `*.nhd` names minus `_0x<8 hex>`, `1a5tf1l3.dat` names the current one; health: no `.nhd`, no `Meta.data`, an empty file, > 300 MB, +50 % in 30 days | `Core/Saves.cs:15-31`, `:39`; `Core/SaveInfo.cs:27-76`; `Core/SaveHealth.cs:16-19`, `:73-76`; card text `ApexSetup/MainWindow.Saves.cs:187-192` |
| B4 | Play / a save's Play / "Open this save again" | `TS3W.exe` (or `TS3.exe`) from `Game\Bin`, `-worldFile:"<name>.sims3"`; a name with `"` is refused; Steam copy gets `SteamAppId=47890` | `Core/Launch.cs:12-34` |
| B5 | Restart host relaunch | at a normal exit after a low world save: newest `Saves\*.sims3` by top-level file time (subfolders and `.backup` ignored, `MAX_PATH` buffers), same exe and command line with `-worldFile` replaced, Steam retry via `steam://run/47890//...` | `native/ts3wrap/restart_channel.h:38-86`; `native/ts3wrap/ts3wrap.cpp:57-105`; `features/restart_host.cpp:40-51`; Apex doc `docs/features/performance/restart-host.md` |
| B6 | Backup (zip) and restore | the whole `.sims3` folder recursively (reparse points skipped), compared by hash; restore unpacks into `.apex-work` and swaps folders; caps 10,000 files and 16 GB unpacked; the game's `.backup` folder used by *Bring back* | `Core/SaveCopies.cs:27-32`, `:80-124`, `:200-244`, `:263-345`, `:404-437` |
| B7 | Rename, duplicate, keep out, delete | the `.sims3` folder (and its `.sims3.backup` on rename / move); keep out = move to `Saves kept (Apex Launcher)`; delete = Recycle Bin; refused while the game runs | `Core/SaveCopies.cs:460-549`; Apex doc `saves-and-backups.md` |
| B8 | Clean a save | rewrites the `.nhd` files and `TravelDB.package` minus portraits / memories; any package part it does not understand refuses the whole save | `Core/SaveClean.cs:62-63`, `:217`; `Core/SaveContents.cs:125-127` |
| B9 | Export / import a backup | export = the zip copied; import = a zip with one save folder at the top, added under the next free name | `Core/SaveCopies.cs:200-244`, `:307-345`; Apex doc `saves-and-backups.md` |
| B10 | Mod list and conflict scan | `Mods\**\*.package`, ASIs in `Game\Bin`, `scripts\`, `plugins\`; ASI-vs-ASI hook clashes from the published s3 `docs/data/hook-table.csv`; backups record `Mods\Packages` names in `apex-mods.txt` | `Core/Mods.cs:32-58`; `Core/ModConflictsHooks.cs:5-11`; `Core/SaveBackups.cs:141-150` |
| B11 | Cache cleaning | `WorldCaches\*.package` and the usual cache list moved to a dated backup; `DCCache` left alone | `Core/GameCaches.cs:12-24`, `:60` |
| B12 | Uninstall, components | never touches saves, backups, the player's mods; the restart host switch is one line `restart_host = true/false` in `ApexRadiance.toml`, edited in place | Apex doc `uninstall.md:51`; `Core/Engine.cs:723-802` |

Not present anywhere in the launcher or the host [verified, grep of `installer/`, `native/ts3wrap/`,
`features/restart_host.cpp` for `ts3native`, `.world`, `InstalledWorlds`, `Saves`]: any read of `Documents\...\ts3native\`,
any check of a `.world` size or terrain size, any check that a save's world is installed, any registry entry for
worlds or saves, any checksum of a world.

### 1.2 Atlas artifact x behaviour

OK = works as is; **breaks** = data loss or a wrong action; *degraded* = works, but something Atlas keeps is not
carried or is shown wrong; ? = unknown.

| Atlas artifact | Behaviour | Verdict | Why (source) |
|---|---|---|---|
| Region set world files `<set>_rXX_ZZ.world` in `InstalledWorlds` (docs/022 §3.1) | B1 | *degraded* | each listed as its own custom world (`Core/Expansions.cs:208-214`, no hide rule there); the `_` hide rule applies to pack folders only (`:194`, `:204`) |
| same | B2 | **breaks** | copied to the game folder, not `InstalledWorlds`; renamed on a taken name (`Core/ModAdd.cs:399`), so a manifest's file names no longer match; in the game folder the `_` rule hides all of them from B1 (`Core/Expansions.cs:194`) |
| same | B3-B12 | OK | not read |
| World above EA size (4096 / 8192 m, docs/026) | B1, B2 | OK | Apex reads the DBPF index and one picture resource only (`Core/Dbpf.cs:25-62`, `Core/Expansions.cs:174`); no size field is read |
| `.world` over 2 GB (DBPF 2.0 offsets are 32-bit, so at most 4 GB) | B1 | OK | positions are `long`, offsets `uint` plus `long` size (`Core/Dbpf.cs:37`, `:81`) |
| same | B2 file | OK | header check uses `long` sums (`Core/ModInstall.cs:30`, `:34`) |
| same | B2 archive | **breaks** | an archive that unpacks past 2 GB is refused (`Core/ModConflicts.cs:526`, `Core/ModAdd.cs:57`) |
| `.world` with more than 200,000 index entries | B1 / B2 | **breaks** (B2), *degraded* (B1) | index count cap `Core/Dbpf.cs:10`, `:37` gives an empty index: no picture in B1; B2 calls the file damaged (`Core/ModInstall.cs:33`) and the `Doubtful` pass-through excludes `.world` (`Core/ModAdd.cs:127`). Atlas worlds today: 3,375-9,646 entries [measured: header of `AtlasCawFlat_4096` .. `AtlasP0thin_8192` in s3 `game-copy/worlds/p0`], EA worlds 6,766-9,863 |
| `.world` with v4 paint (docs/026, world files only) | B1, B2 | OK | paint never parsed; B2 checks DBPF 2.0 only (`Core/ModInstall.cs:22-25`) |
| Manifest `<set>.atlas.json` | B1-B12 | OK | not a `.world`, not in `Mods\` or `Saves\`; never read |
| `blocks/` and `proxies/` subfolders | B1, B2 | OK if in a subfolder or outside `InstalledWorlds` | B1 and B2 list top-level `*.world` only (`Core/Expansions.cs:210`, `Core/ModAdd.cs:272`) |
| `proxies/*.package` if put under `Mods\` | B10, B6 | **breaks** | loaded by the game as a mod, listed, scanned for conflicts, written into every backup's `apex-mods.txt` (`Core/Mods.cs:39`, `Core/SaveBackups.cs:146-150`) |
| `.sims3` of a region set (one `.nhd` per visited world, docs/022 §2) | B3 | OK, *degraded* card | worlds from the `.nhd` names (`Core/SaveInfo.cs:65-68`), shown all in one line (`ApexSetup/MainWindow.Saves.cs:189`); health is fine while `Meta.data` and an `.nhd` exist (`Core/SaveHealth.cs:73-76`); a big set save gets the 300 MB info line (`:16`) |
| same | B4, B5 | OK | `-worldFile` only; which world loads is EA's choice from the save (`1a5tf1l3.dat`); Atlas gate re-runs in the new process |
| same | B6 (within the zip) | OK | whole folder, Zip64 by .NET, caps 10,000 files / 16 GB (`Core/SaveCopies.cs:30-31`) |
| same | B8 | OK | Atlas never writes its own resource into a `.sims3` (docs/007 §5), so no unknown part; v4 paint never reaches a player save (docs/026 §3.3); the stamp (ticks, Sim count, guid) is not changed by a clean [inferred: clean drops pictures and memories only] |
| Page folder `ts3native\lw\<key>\` (docs/007 §6.1) | B3, B4, B5, B11, B12 | OK | never read, never deleted |
| same | B7 rename / duplicate | OK | new key; docs/007 §6.5 finds the manifest by stamp and hard-links the pages |
| same | B7 keep out / put back | OK | same name, same key |
| same | B7 delete | *degraded* | pages orphaned until `atlas-save.ts prune` (docs/007 §6.6) |
| same | B6 restore of the newest backup, or *Bring back* from the game's `.backup` | OK | stamp equals `manifest.json` or `manifest.backup.json` |
| same | B6 restore of an older backup | **breaks** | the zip has no pages (`Core/SaveCopies.cs:87`, `.sims3` folder only); no manifest has the old stamp; pages only that state used are gone (docs/007 §6.4 step 5) |
| same | B9 export / import | *degraded* (same machine: OK by stamp while the pages still exist), **breaks** across machines | zip only |
| Far sidecar `ts3native\far\<key>.far.jsonl`, placement file (s3 docs/343, 361 §2.3) | all | OK; B6 older restore and B9 = *degraded* | never read; a stale or missing sidecar is the designed "new seed" path (s3 docs/361 §2.3), no loss of household data |
| Extra files inside `<name>.sims3\` | B3, B6 | *degraded* | counted in size and last played (`Core/Saves.cs:24-25`), zipped; EA deletes the folder on every save anyway (docs/007 §6.1) |
| Extra files or folders in `Saves\` root (not `*.sims3`) | B3, B5, B7 | OK | lists take `*.sims3` folders only (`Core/Saves.cs:19`, `restart_channel.h:63`, `:71`); Apex keeps its own `.apex-work` there (`Core/SaveCopies.cs:27`) |
| Save whose world is not in EA's world list | B3, B4, B5 | OK in Apex; ? in EA | Apex shows the name from `Meta.data` / `.nhd` only, never looks it up; what EA does when the world file is missing at load is EA's [unknown] |
| `atlas.asi` in `Game\Bin` | B10 | OK, *degraded* | listed as an ASI (`Core/Mods.cs:46-48`); hook clashes are only found for mods in the s3 hook table, which has no Atlas row (0 hits for "atlas" in `Core/ModConflicts.hooks.csv`); the known overlap with ts3native `[EaCrashFixes] PortalFlagRefs` (docs/026 R7) is invisible to the scan |
| Atlas plugin DLL in the restart host (docs/025 PR-B) | B5, B12 | OK after PR #158 | the host on upstream main has no channel or plugin list yet (5 files in `native/ts3wrap/`); Apex PRs #157 (channel) and #158 (plugin host) are open (GitHub, 2026-11-26). `restart_host` is edited by one regex line (`Core/Engine.cs:775`), so other keys Atlas needs in `ApexRadiance.toml` survive |

## 2. Rules for Atlas tools

Every rule below holds for any Atlas tool that writes a save, a world or a sidecar (generator, stitcher,
`atlas-save.ts`, installer, the game side).

### 2.1 Saves

1. **`Saves\<name>.sims3\` holds EA's files only:** `Meta.data`, `1a5tf1l3.dat`, `<world>_0x<8 hex>.nhd` (one per
   world), `ExportDB.package` / `TravelDB.package`. No subfolder, no extra file, no Atlas resource in any of them
   (B3, B6, B8; docs/007 §5). A save without a non-empty `Meta.data` and an `.nhd` is "incomplete" in Apex
   (`Core/SaveHealth.cs:73-76`).
2. **Save names:** no `"` (refused by Play, `Core/Launch.cs:15`, and the host, `restart_channel.h:39`); the full
   path under 260 characters (rename refuses past 259, the host uses `MAX_PATH`). Before creating or renaming a
   save, check its page key (`PlayedKey`: characters outside `[A-Za-z0-9._-]` become `_`, at most 100) against the
   keys of the other saves: two names that differ only in such characters share one page folder. Refuse such a name.
3. **Keep file times.** Apex's "last played" and the restart host's save pick are the newest top-level file time
   in the folder (`Core/Saves.cs:24-25`, `restart_channel.h:77-80`). A tool that copies, renames or imports a save
   copies the last-write times too, so it never becomes the "newest save" the host offers or the first card on Home.
4. **Write with the game closed and atomically.** Stage outside `Saves\` (for example
   `ts3native\lw\.staging\`, same volume) and move the finished folder in with one rename. Never leave a temporary
   `*.sims3` folder in `Saves\`; a temp file inside a save ends in `.tmp` (Apex skips those, `Core/Saves.cs:39`).
   Apex itself refuses every save change while the game runs, and the restart host acts only after the game ends.
5. **Pre-built saves shipped with a set:** a save with no paged lots ships as a zip with one top folder
   `<name>.sims3/` (Apex's *Import* takes it, `Core/SaveCopies.cs:207-209`). A save with paged lots ships as an
   `atlas-save.ts export` bundle; an Apex import of it would load unfurnished.
6. **Backups until PR-S1 lands (§3):** keep the pages of the last **5** committed manifests per world (Apex's
   default `Keep`, `saves-and-backups.md`), each as `manifest.<ticks>.json`, and let docs/007 §6.4 step 5 delete
   only pages none of them names. Then a restore of one of Apex's last five automatic backups finds its pages by
   stamp (docs/007 §6.5 searches every manifest). Cost: page files of five generations; logged in `lwBytesOnDisk`.
   Older restores stay *degraded* and the missing-pages dialog of docs/007 §6.5 says so.

### 2.2 Worlds

7. **World files go to `Documents\...\InstalledWorlds\` top level, installed by the Atlas tool, never through
   Apex's Add** (B2 puts them in the game folder, renames on collision, hides `_` names, caps archives at 2 GB).
   Atlas resolves region and block files **by file name** in `InstalledWorlds`, then in the game's Worlds folder,
   and checks size + SHA-256 against the manifest (docs/022 §3.2), so a copy that a player put in the other folder
   still works and a renamed one is refused with a clear message.
8. **File names:** unique across both world folders, no `"`, no `(k)` suffix. The main world is the one the player
   picks: give it a plain name without `_` (`<Set>.world`), so it also shows if someone installs it into the game
   folder; regions and blocks keep `<set>_rXX_ZZ.world` / `<set>_bXX_ZZ_N.world`.
9. **Each world file under 200,000 index entries and under 4 GB** (DBPF 2.0 offsets; Apex index cap
   `Core/Dbpf.cs:10`). Today's files: under 10,000 entries and 210 MB.
10. **The main world stays v3 paint and 2048 m** (docs/022: loads unmodded). v4 paint only in region / block files
    written by CAW edit-in-game (docs/026 §3.3); (corrected 2026-11-26: docs/026 §1, §3.3: v4 only above 65,536 tiles (over 4096 m), so the 2048 m regions of docs/022 are never v4) Apex never reads paint either way.
11. **Manifest, proxies and set data:** put `<set>.atlas.json`, `proxies\` and `src\` under
    `Documents\...\ts3native\atlas\sets\<set>\`, never under `Mods\` (loaded as mods, scanned, listed in
    `apex-mods.txt`) and never under `Saves\`. Block files that EA must load stay in `InstalledWorlds\` top level
    (rule 7). This settles the "[layout to settle with the installer]" of docs/022 §3.1 on the Apex side; whether EA's
    world list reads subfolders of `InstalledWorlds` is [unknown], which is one more reason to keep only `.world`
    files there.

### 2.3 Sidecars, pages, the host

12. **Everything else of ours stays in `Documents\...\ts3native\`** (`lw\`, `far\`, played, placement, `atlas\`).
    Apex never reads, backs up, cleans or uninstalls it (§1.1 last paragraph).
13. **Restart host:** Atlas needs `[ui] restart_host = true` and `ts3wrap.exe` next to the ASI (docs/025 D2), which
    Apex Launcher sets with its *TS3Wrap* component (on by default in a new install). The Atlas installer never
    rewrites `ApexRadiance.toml`; it edits only its own key (the `[oop] plugins` list of PR #158) line by line, as
    Apex does for `restart_host` (`Core/Engine.cs:775`).
14. **Hook table:** add `atlas.asi` (file regex, version, sha256) and its patch sites, with the coordinated entry
    for the ts3native `PortalFlagRefs` overlap (docs/026 R7, "atlas stands down"), to s3 docs/68 so
    `tools/hook-table-export.ts` publishes them in `docs/data/hook-table.csv`, which Apex Launcher downloads for its
    conflict scan (`Core/ModConflictsHooks.cs:5-11`).

## 3. Apex changes: upstream PR proposals (generic)

All generic: useful to any mod that keeps per-save data outside `Saves\` (s3's far sidecar and played-household
store already do) or ships a world made of several files. Per the standing rule, each goes up as a fork PR after its
own proof (offline tests in `installer/ApexSetup.Tests`, as `SavesTests.cs` does).

| PR | Change | Fixes | Size [inferred] |
|---|---|---|---|
| **PR-S1 Save companion data** | A mod declares per-save data outside `Saves\` in one JSON file under `Documents\...\Apex Launcher\save-companions\<mod>.json`: `folder` (relative to the game's Documents folder, with `{key}`), the key rule (`allowed` character class, `replace` char, `maxLength`, leading-dot rule; default = the save folder name), and `files` (optional glob list). Backup zips the companion files under a second top folder `apex-companions/<mod>/` beside `<name>.sims3/` (and `SaveCopies.Unzip` learns to take the save folder by name instead of "the one top folder", `:207-209`); restore, rename, duplicate, delete (Recycle Bin), export and import carry them; restore writes them to a work folder and swaps, as for the save; a companion folder that is missing is skipped with a log line; a companion file larger than the save cap counts toward the 16 GB cap | the two breaks of §0 (older restore, cross-machine move) and the orphan on delete | ~1 day: `SaveCopies`, `SaveBackups`, one settings file, tests |
| **PR-S2 Multi-file worlds** | `Worlds.List` reads optional `InstalledWorlds\*.worldset.json` (`main`, `parts[]`) and lists the set once under its main world, parts hidden; the card says "N regions". No file = today's behaviour | B1 cosmetic (region files as startable worlds) | ~2 h |
| **PR-S3 World install** | Add puts a `.world` into `InstalledWorlds` (where EA's own installer puts custom worlds; no admin) instead of the game folder, or asks; a world in an archive that has a `*.worldset.json` is installed as one unit with names unchanged, refused when any name is taken (no `(k)` rename); the archive cap for worlds follows the free disk space rather than 2 GB | B2 breaks | ~3 h |
| **PR-S4 Restart host: the saved save, not the newest folder** | the world-save hook already writes `largestMB` into the channel; it also writes the save name the game just wrote (`restart_channel.h` field), and the host uses it, falling back to the newest folder | a tool or a sync program that touched another save between the save and the quit; today the host can offer the wrong save | ~1 h + host test |

Related, already open: Apex PR #157 (helper channel) and PR #158 (64-bit plugins in the restart host), the
docs/025 PR-A / PR-B. docs/025 V-025-3 ("no upstream PR") is out of date since then.

## 4. Open

1. Does EA's new-game world chooser list region files in `InstalledWorlds` as startable, and does it read
   subfolders there? [unknown] One no-mod look at the chooser with a test set installed (no load), or the EA world
   enumeration in `TS3W.exe` (static).
2. What EA does when a save's `.nhd` names a world whose `.world` is missing (a player who deleted a region file):
   docs/022 repair covers it on the Atlas side; the EA path is [unknown].
3. Rule 6 retention count: 5 matches Apex's default; a player who sets `Keep` higher is not followed. PR-S1 removes
   the need.
4. Restart host relaunch under Steam and the EA app is still unverified on Apex's side (Apex doc
   `restart-host.md`, "Unverified"); Atlas inherits that.

## 5. Claims

| Id | Claim | Tag |
|---|---|---|
| V-027-1 | Apex Launcher starts a save with `-worldFile:"<name>.sims3"` from `Game\Bin`, refuses names with `"` | verified (`Core/Launch.cs:12-34`) |
| V-027-2 | The restart host picks the newest `Saves\*.sims3` by top-level file time and relaunches with `-worldFile` | verified (`restart_channel.h:38-86`, `ts3wrap.cpp:60-75`) |
| V-027-3 | Apex backups zip the `.sims3` folder only; caps 10,000 files, 16 GB unpacked | verified (`Core/SaveCopies.cs:30-31`, `:80-124`, `:200-244`) |
| V-027-4 | Nothing in the launcher or host reads `Documents\...\ts3native\` | verified (grep, §1.1) |
| V-027-5 | Apex's Worlds list hides `_` names in pack folders only; `InstalledWorlds` files are all listed | verified (`Core/Expansions.cs:194-214`) |
| V-027-6 | Apex's Add puts worlds in the game folder, renames on a taken name, caps archives at 2 GB | verified (`Core/ModAdd.cs:387-426`, `Core/ModConflicts.cs:526`) |
| V-027-7 | Apex's DBPF reader gives an empty index above 200,000 entries; Add then calls a `.world` damaged | verified (`Core/Dbpf.cs:10`, `:37`; `Core/ModInstall.cs:33`; `Core/ModAdd.cs:127`) |
| V-027-8 | Atlas and EA worlds have 3,375-9,863 index entries, files up to 201 MB | measured (DBPF headers, s3 `game-copy/worlds`) |
| I-027-1 | A save clean by Apex keeps the docs/007 stamp | inferred |
| U-027-1 | EA's world chooser and `InstalledWorlds` subfolders; EA load with a missing region world | unknown (§4) |
