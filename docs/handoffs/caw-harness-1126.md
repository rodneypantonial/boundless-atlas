# Handoff: CAW test harness, first slice (2026-11-26)

Package: Boundless Atlas PLAN task 2 (CAW agent and test harness). Result doc: `docs/009-caw-harness.md`.

## Done

- `tools/caw/`: `caw-setup.ts` (copy check against a hash list, size-list patch and revert for the copy, host
  build), `host/AtlasCawHost.cs` (CAW inside our own .NET host: steps on the UI thread, memory samples, dialog
  detector, step time limit with a dump, access-violation capture, game-folder registry answers), `caw-run.ts`
  (JSON jobs, PASS / FAIL / VOID, fail fast, kills what it starts), three jobs.
- Live, all PASS: `smoke`, `create-4096` (flat, 4 lots, save, reopen), `stitched-4096` (docs/004 world, sea 29,
  quadrant and seam numbers, screenshots). docs/005 I-002-2 and I-002-3 are verified at run time.
- Three start-up failures of this machine's game registration found, explained and handled in process (stale
  `Install Dir`, `Locale` in the `en_US` form, missing `ExePath`): docs/009 §6.
- Shipping design for the size gate without editing `CAW.exe`: proxy `winmm.dll` (docs/009 §7), not built.

## Run it

- `node tools/caw/caw-setup.ts check` then `node tools/caw/caw-run.ts tools/caw/jobs/smoke.json` (20 s).
- `node tools/caw/caw-run.ts tools/caw/jobs/create-4096.json` (about 1.5 min),
  `node tools/caw/caw-run.ts tools/caw/jobs/stitched-4096.json` (about 4 min; needs the stitcher output in the
  sims3-modernization checkout beside this repo, or `--var modernization=<path>`).
- Self-checks: `node tools/caw/caw-setup.ts --self-check`, `node tools/caw/caw-run.ts --self-check`.
- Output: `probe-out/caw/<job>-<stamp>/` (ignored). One CAW at a time, and not beside a running game (docs/009 §10).
  Screenshots come from the viewport's render target and need no visible window.

## Open, in suggested order (docs/009 §8)

1. Paint step and read-back in the last tile row (closes docs/005 §8 item 1).
2. Lots from a lot table (docs/004 `lots.csv`, docs/003 sheet).
3. Routing rebuild at 4096 m: time and memory.
4. Export step.
5. Proxy DLL of docs/009 §7 with its first test.
6. Layer-save swap failure on purpose; start-up hang dump; a queue file for several jobs.

## Local state (ignored, not in git)

- `caw-copy/`: the CAW copy, stock `CAW.exe` (size list unpatched), plus `AtlasCawHost.exe`, its `.config` and
  `AtlasCawHost.stamp`. The host is rebuilt by the runner when its source changes.
- `probe-out/caw/`: job folders of this session, including the two 4096 m worlds and the screenshots.
- CAW made its user folder `Documents\Electronic Arts\The Sims 3 Create A World Tool` on first start.

## Not checked

- The installed CAW was never started; that it fails like the copy did is inferred from the registry causes.
- Whether a save under the host differs in any byte class from a save made by hand in CAW (the host repeats the
  menu handlers' calls, minus dialogs).
- The proxy DLL load (search order) is inferred, not tried.
- Screenshots cover the middle of each quadrant only; no top-down whole-world image.

## Rules that applied

- Only the copy was started; the install and the registry were read, never written. Nothing started by the harness
  was left running. No EA code or bytes in the repo: the host reaches CAW by reflection, the manifest holds hashes.

## Update: close hang and screenshots (2026-11-26, later)

- Close hang cause: the engine's launcher pipe `\\.\pipe\<user>\gameserver` is shared by name with a running game;
  CAW's shutdown wake-up can land on the game's instance and then waits forever (docs/009 §10.1, reproduced with a
  stand-in holder). The host cancels the blocked listener after 5 s (clean exit), ends CAW with a dump after
  `closeTimeoutS` if that fails, and the runner still runs the reopen. The runner refuses to start beside a game.
- Screenshots now come from the viewport's render target; no visible window needed. Identical screenshots fail a job.
  Folder `probe-out/caw/stitched-4096-20261126-164503/` holds pictures of another window: do not use.
- Rerun of the step 2 PNG: PASS, `probe-out/caw/stitched-4096-20261126-172217/` (docs/009 §10.4).
- Test jobs used for this (not in git, quick to rewrite): a `close` step with `testHang: 1`, and any job run with
  `ATLAS_CAW_TEST_PIPE=gameserver` in the environment.
