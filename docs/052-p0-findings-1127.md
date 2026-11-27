# 052. P0 findings of 2026-11-27: scene quadtree box, rebase driver self-check, strip-world paint (2026-11-27)

Three bugs from the game runs of 2026-11-27 (s3 queues `atlas-p0-load-rerun3-1127`, `atlas-8192-patches-rerun2-1127`,
`atlas-main-smoke-1126`). Static RE with capstone on the Steam 1.67 copy (`game-copy/bin/TS3W.exe`, sha256
`10b2423e...`, the same bytes as the installed exe), log reads and world file parses. No game run by this pass. Branch
`bugfix/atlas-p0-findings-1127` on main `34e43b6` (0.3.16). Tags: [verified] = read in the disassembly, a file or a log;
[inferred] = follows from that, not yet confirmed by a run.

## 1. Scene quadtree: what EA builds and what atlas.asi reads

Every job logged `scene quadtree: root 2048 x 1024 x 2048 m, depth 6` although Bin/Default.ini held
`[Config] SceneQuadTree=4096,512,7` (or `8192,512,8`), read back by queue.ts before the launch.

- **Read-back chain [verified].** The only builder path is app init `0xECB600` -> `0xEC9CD0` (at `0xECBC0D`) ->
  `0x6E8360` (scene = `[mgr+8]`, false when null) -> `0x6E4770` (frees the old tree, allocates 0xA0 bytes, stores it at
  `[scene+0x2C]`) -> `0x7057B0(box, depth)`, which writes `max - min` at `+0x30`, `min` at `+0x50` and the depth at
  `+0x60`. No other call, jump or pointer reaches `0x6E4770`, `0x7057B0` or the ctor `0x705380`. atlas.asi's chain
  `[0x11D1860] -> +8 -> +0x2C`, fields `+0x30/+0x34/+0x38` and `+0x60`, is right: the logged tree is the tree EA built.
- **The box [verified].** `0xEC9CD0`: default size `x` = f32 `[0x10795A8]` (2048.0, read at `0xEC9D23`), half height `y`
  = f32 `[0x1063524]` (512.0), depth 6 (`mov edi, 6` at `0xEC9D49`). Then `0x58B160("SceneQuadTree", &v)`; on true the
  three parsed floats are `x`, `y` and the depth (`fistp`). Box = (0, -y, 0) .. (x, y, x), so the log reads `x, 2y, x`:
  2048 x 1024 x 2048 is the default box, and `4096,512,7` would log 4096 x 1024 x 4096, depth 7.
- **Correction of the "malformed value skips the build" claim.** `0x58B160` -> `0x58ACC0(section, key, out)`:
  config service `[0x11CDD00]` (`0x58B880`), lookup `0x58C380(L"Config", key, &str)` (section = global pointer
  `[0x114FAB0]` = `L"Config"`), then `swscanf(str, L"%f,%f,%f")` must return 3. A missing key **and** a value that does
  not parse as three numbers both return false: both give the default box [verified]. Only a parsed value with depth
  <= 0, x <= 0 or y <= 0 skips the build (`0xEC9D97..0xEC9DA1` -> `0xEC9E0E`).
- **So the lookup returned false in the game.** The tree is the default one, and the only way to it is a false
  `0x58B160`. Why is not settled statically:
  - Files [verified]: `0x58B440` (called at `0xECB83D`, before `0xEC9CD0` in the same app init) loads
    `%lsDefault.ini`, `%lsDefault.local.ini`, `%ls%ls.ini`, `%ls%ls.local.ini` with name `L"Sims3"`, each merged key
    by key (`0x58D890` -> `0x58D870` -> per key `0x58D7D0` -> `0x58C9D0`), then the command line into `[Config]`
    (`0x58CD70`). The directory comes from `0x7D0880` / `0x7D0AF0` (`GetModuleFileNameW`, then the
    `HKLM\...\Sims` entries) or the caller's fallback; which one wins on this machine was not traced [inferred: Game\Bin].
  - Bin has no `*.local.ini`; Sims3.ini has its own `[Config]` (DynamicAvoidance and Stroller keys) [verified, file].
  - No module in Bin refers to `0x58ACC0`, `0x58C380`, `0x58B160`, `0xEC9CD0` or `0x10795A8` by address
    (ts3native refers to `0x6E4770` and `0x11CDD00` only, in its address tables) [verified, byte scan]; S3SS, S3PP and
    Apex use signatures, so a hook by pattern is not ruled out.
  - The Default.ini `[Config]` route was never proven before (s3 docs/27 §1.2 `SimulatorRandomSeed`: inferred).
- **Live check (§3)** settles which file and key the game really holds.

## 2. Fix 1: atlas.asi sets the default box itself

`[WorldSize] SceneQuadTreeM=<m>` (2048-65536, 0 = off) and `SceneQuadTreeDepth=<d>` (1-10, 0 = 6 + log2(m / 2048) capped at 10, so 32768 and 65536 both get 10):
install `scene-box` in the patch registry. It points the movss at `0xEC9D23` (8 bytes, `F3 0F 10 05 A8 95 07 01`) at a
float in atlas.asi and writes the depth immediate at `0xEC9D49` (5 bytes, `BF 06 00 00 00`). `0x10795A8` itself is not
written: it has a second code reader. Guards: both byte runs as expected, scene manager `[0x11D1860]` still null (the
tree is built once in app init, so later is too late), values in range; a failed write rolls back. One line:
`scene box: default 2048 m depth 6 -> 4096 m depth 7 at 0x00EC9D23 / 0x00EC9D49, read back ok (...)`, or
`scene box: SKIP <why>`. A parsed `SceneQuadTree` ini line still wins over the box (EA's own order).

- With `[PagedLots] Oop=1` the registry holds installs until world load: the box logs `SKIP scene manager already
  made`. P0 jobs run with Oop=0.
- Household Sims: not affected; the renderer's culling tree size changes, no Sim behaviour.
- Self-check (rundll32 `atlas.asi,AtlasSelfCheckSceneBox`, and at install): 13 checks on buffers (off, 4096 -> depth 7,
  8192 -> 8, 32768 and 65536 -> 10 (auto depth cap), explicit depth, 2048 -> 6, ranges, scene manager made, other bytes, second install).
- Read-back: the existing `scene quadtree: root ...` line shows what EA built.

## 3. Live check: `[Diag] ConfigProbe=1`

After the scene quadtree line, one line from EA's own lookup (`0x58C380` on the registry `[0x11CDD00]`, prologue
bytes checked, on the read-back thread, inside `__try`):

`config probe: [Config] SceneQuadTree "<raw>"|missing; Default.ini key InstalledWorldsSubdirName ...; Sims3.ini key
Stroller_MinimumPathLength ...; local ini <path>`

Reading it: SceneQuadTree missing and the Default.ini-only key missing = Default.ini is not read from Bin (path line
shows where the registry looks); both found and SceneQuadTree `"4096,512,7"` = the value is there and the parse failed
(then a hook or the locale is next); SceneQuadTree missing but the Default.ini key found = the job's line did not reach
the file the game read (write-back or timing). Off by default, test use.

### 3.1 The probe's SKIP on the 8192 rerun (bugfix/atlas-config-probe-1127)

The 8192 rerun logged `scene box: ... 8192 m depth 8, read back ok` and then `config probe: SKIP not the expected game
image`. That one message covered three different checks, so it could not tell an image mismatch from a null registry.

- **The registry's lifetime [verified, static, dumpbin on the Steam 1.67 copy].**
  - Only two pieces of code touch `0x11CDD00`: the getter `0x58B880` and the setter `0x58B890`. The setter returns the old value.
  - The setter is called from two places:
    - `0x58B597` passes the new registry (0x3C bytes, ctor `0x58D800`). This is in the config init `0x58B440`, which `0xECB600` (app init) calls at `0xECB83D`. That call comes before the scene box site `0xEC9D23` (in `0xEC9CD0`, called at `0xECBC0D` in the same function).
    - `0x58B3F6` passes 0 and then destroys the old registry. This is in the teardown `0x58B310`, which is reached only from the shutdown `0xEC9B40` (main, `0xECBE0A`) and the app destructor `0xECA300` (`0xECBE13`).
  - So the registry is live when the probe runs, after the scene quadtree exists. The coordinator's "null registry" reading does not match the code, and the probe needs no setter hook.
  - What is left: a different prologue at run time (another plugin hooking `0x58C380`, which an on-disk compare cannot see), or a page that cannot be read. Not confirmed until the next run shows which line fires.
- **Load order [verified].** `0x58B440` loads `<install>Default.ini`, `<local>Default.local.ini`, `<install>Sims3.ini` and `<local>Sims3.local.ini` through `0x58D890`, in that order. Then `0x58CD70(this, "Config", arg)` merges more values (the command line [inferred]). The registry is a hash of sections, and each section is a hash of keys (`0x58BB60` / `0x58BAC0`, value at node `+0x10`). It does not record which file a value came from.
- **Probe changes.**
  - Each failure gets its own SKIP line:
    - `SKIP image: bytes at 0x0058C380 are ..., not EA's getter` (the live bytes are printed);
    - `SKIP image: getter ... not mapped`;
    - `SKIP registry global ... not readable`;
    - `SKIP null registry: [0x011CDD00] is 0 ...`. This one comes only after the probe has waited 30 s for the registry to be set.
  - A `jmp` hook at the getter's entry is called through, since that is what the game sees. The main line then ends with `; via a hook (jmp 0x...)`.
  - The main line still starts `config probe: [Config] SceneQuadTree `. After it, when the key is absent, comes `config probe: SKIP missing key: the registry has no [Config] SceneQuadTree`.
  - Then one new line, `config probe: SceneQuadTree source <file> [Config] (value match); files: <each file> [<section>]="<value>" | no key | not found`.
    - The probe reads the four files with Win32's ini reader and names the one whose `[Config]` value equals the registry's value. This is a match by value, so it is [inferred per run].
    - The install directory is taken to be the exe's folder [inferred]. The local folder comes from the registry's `+0x2C` path.
    - If no file matches, the line says `source not one of these ini files` (the command line, or a patch).
- **Self-check.** rundll32 `atlas.asi,AtlasSelfCheckConfigProbe`, 15 checks: each SKIP reason, the hook case, and the source naming on temp ini files (key in another section, missing file, quotes trimmed, no match, no key, two matches).
- **s3 queues.** The regex `^config probe: \[Config\] SceneQuadTree ` still matches the main line. The old `SKIP not the expected game image` noMatch case can stay, or be replaced by the new SKIP texts. A new `^config probe: SceneQuadTree source ` line would let a queue check the supplier. This is for the s3 merger.

## 4. Rebase self-check: driver test failed in the game, passes offline

`atlas:rebase self-check: FAIL driver: frozen frame with give-backs falls back to the sim thread and ends` in both
`atlas-main-smoke-on-sv` runs (0.3.10), then `atlas:rebase SKIP self-check failed`. Offline (rundll32) the same check
passes 5 of 5 on main 0.3.16 (495 checks).

- **Cause [inferred].** The test's fake main thread is a new thread and the fake frame counter stood still from the
  start. `Drive()` refuses (returns 1) when the frame stands still for `FallbackMs` (50 ms in the test) before the
  first write. In the game the self-check runs on a boot thread at process start: a new thread waits for the loader
  lock (other modules still loading) and the CPU is busy, so a first slice later than 50 ms looked like a frozen main
  thread: refuse, check FAIL. Offline nothing delays the thread.
- **Fix.** The test waits until the fake main thread runs (10 s cap, its own check) and the fake frame moves with each
  job that thread runs until the first write, then stands still, as the game's frame counter does on its own. The fake
  main thread now always starts 100 ms late (2 x FallbackMs), the case that failed before. The fake frame is set only
  between passes while the fake thread is idle and moved only with interlocked calls (no race with a run of the pass
  before).
- **Driver fix.** The same mix-up can happen in a real game: a frame over 200 ms (a load or a save) before the first
  slice made a live main thread look frozen, and the gate refused. Before the first write the still-frame rule now
  waits `[Rebase] FirstSliceMs` (default 2000 ms; 0 = FallbackMs, the old rule); after the first write the sim-thread
  fallback keeps `FallbackMs`. A refusal is safe either way (nothing written), so the longer wait only costs time on a
  frozen main thread. The refusal line now also logs how often the frame moved before it (0 = the main thread never
  ticked). Self-checks: a first slice 150 ms late (3 x FallbackMs) with a still frame runs under the new rule and is
  refused with `FirstSliceMs=0`, and a main thread that never runs is still refused, after `FirstSliceMs` (498 checks).
- **`PagedLots inspect` busy for 180 s.** No `p1: script half ready` line in any of the 17 atlas.logs of 11-26/27: the
  poll task (`PollTask`), the only caller of `RunQueued`, never started, so `Start("inspect")` stayed queued. 0.3.10's
  `PollTask.Start` asked `AtlasNative.Has(kP1)` once at world load finished and returned silently when it was false
  [verified, `d0be788`]. That is the startup race of docs/031 §16.2, fixed on main by `Decided` + retry (`02a535f`)
  [inferred: same cause; check: the rerun's `p1: script half ready` line]. Added: `PagedLots.State()["task"]` (poll task
  running), so a job can wait for it instead of timing out on a queued command.

### 4.1 The p0fix rerun: still no poll task, and not the race (bugfix/atlas-p1-task-start-1127)

The p0fix main smoke (asi `7efc781f`, 0.3.16, on-sv, Sunset Valley) refutes I-052-3. `AtlasNative.Groups` read `p1`,
`born` and `rebase` true with `waiting` 0. So `Decided` had no reason to hold `PollTask.Start`, and with `p1` registered
`Start` reaches `sInstance` unless `Native.Version()` fails. Even so, `PagedLots.State` read `"native":true,"task":false`
for 120 s.

`RebaseTask.Start` sits in the same handler and never logged `script half ready (rebase-4)` either. In fact no 11-26/27
atlas.log has a script half ready line for any task. The one thing those starts share is the load-finished handler
itself. [Inferred: the handler did not run to its first try.]

- **How EA raises the event [verified, `SimIFace World.OnWorldLoadFinished`].** It calls
  `sOnWorldLoadFinishedEventHandler(...)` once, as a multicast delegate with no try. A subscriber that throws, or whose
  anonymous method fails to compile (a `TypeLoadException` or `MissingMethodException` at its JIT), therefore skips
  every subscriber after it.
- **The subscribers ahead of ours.**
  - EA's own handlers, and handlers of mods whose tuning loaded first (NRaas, Ts3Fixes, Ts3Agent, ...).
  - Ours that were added earlier in `Instantiator`'s static constructor: `SeedSims.Boot`'s `delegate { OnLoad(); }`,
    and `Freeze.Boot`, `Park.Boot` and `FarDesc.Boot` when on. None of them had a try.
- **Which one threw is not known.** The game log has no exception line for it. This is why the fix also names every
  failure from now on.
- **0.3.19 has the same path.** The `PagedLots.cs` handler, `SeedSims.Boot` and the unguarded `OnLoadFinished`
  subscriptions are unchanged on main `91f004e`.
- **Fix (script half only; atlas.asi unchanged).**
  - New `ReadyCore.Guard(what, step)` runs each step through its own delegate inside its own try. It returns the step's
    name and the exception, so a step that throws or fails to compile stops only itself.
  - In `Instantiator`, the load-finished and quit handlers run each step through `Guard`: the ready wait, the oop
    notice, and the p1, rings, rebase and long route tasks. A failure logs
    `atlas: world load: <step> threw <type>: <message>`.
  - `SeedSims.Boot` now subscribes after those handlers. Its handlers, and the `OnLoadFinished` / `OnQuit` handlers of
    Freeze, Park and FarDesc, run through `Guard`, so ours can no longer skip the task starts.
  - `PollTask.Start` records why it did not start: waiting for groups, p1 off with `Missing`, or the native version.
    The native-version case also logs `p1: poll task not started: ...`.
  - `HookSave` and `Born.WorldLoaded` run under `Guard` after the task is added, so a throw there no longer hides the
    `script half ready` line.
  - `PagedLots.State()` gains `"taskWhy"`: `"not asked yet ..."` means the handler never ran `Start`, which points to
    a handler of another mod ahead of ours. It is `""` once the task runs.
- **Second start path, for a handler of another mod that throws ahead of ours.** A task, `StartWatch`, does not depend
  on the load-finished multicast.
  - It is armed in three places: at app start, at world load start (replacing any earlier watch, so one per world), and
    from `PagedLots.State` while the P1 task is not running.
  - Once the world has been live and unpaused for 15 s it runs `Instantiator.Fallback` once, then ends. "Live" means
    not CAS, build, Edit Town, menus, travel, shutdown or a pause.
  - If our load handler never ran in this world, `Fallback` first runs the ready wait (`AtlasNative.WorldLoaded`).
  - `Fallback` then calls `Start` only for each task (p1, rings, rebase, long route) that is not running, through
    `ReadyCore.StartMissing`. Running tasks are never restarted.
  - Since 0.3.20 (pkg `cf8c1815`) the list (`ReadyCore.kFallback`) also holds the houseboat load step (docs/057: the
    `atlas:houseboat` line and the FarDock start). Its check is "ran in this world": `HouseboatGuard.Loaded`, set by
    `OnLoadFinished` (which now runs once per world) and cleared at world load start and quit. The flag is kept against
    the world lot (`ReadyCore.OncePerWorld`, a weak reference; a new object at every load), so a world whose quit and
    load-start handlers were both cut still runs the step.
  - It names the tasks that run afterwards:
    `atlas: world load: started by fallback (<why>): p1 task, ...`. The same text goes into `taskWhy` when the p1
    task was one of them.
  - `<why>` is either "load finished never reached our handler: a handler ahead of ours threw" or "load finished
    ran, a task was not running".
  - [Inferred] Simulator tasks added in the menu may not survive a world load. The world-load-start and `State` arm
    points cover that case.
- **Script half build id.** `tools/build-mod.ts` hashes the sources (sha256, first 8 hex) into `Atlas.BuildId.Pkg`.
  - The script half logs `atlas:script pkg=<id> (script half loadA-4)` once the log call is registered, at app start
    or at world load.
  - `PagedLots.State()` and `AtlasNative.Groups()` return it as `"pkg"`.
  - atlas.asi's own start line is written in DllMain, before any package loads, so it cannot carry the id.
- **Self-check.** `tools/selftest/ready` (71 checks).
  - Guard: a step that returns, a throwing step named with its exception, a null step, and EA's multicast shape (a
    guarded throwing handler ahead of the p1 start no longer skips it).
  - StartMissing: only a task that is not running gets a Start, a running task is never restarted, an off task is not
    named, a Start that throws is reported while the others still run, and a second pass does nothing.

### 4.2 The main20 smoke: D6 never passed, the script half left no line (bugfix/oop-d6-gate-1127)

Smoke `atlas-main18-smoke-strip` on 0.3.20 (asi `7c972767`, pkg `8cda3053`, `[PagedLots] Oop=1`, Freeze, FarDesc and
Rebase on): the repro went hollow (`rebase` never true). atlas.log ends at `atlas:oop D5 pass` (27 lines); no D6 line, so
the registry stayed held and rebase never registered. Static and log reads only, no game run.

- **What the logs show [verified, kept logs of 11-26/27].** No atlas.log since 11-26 (24 kept logs, Oop=0 and Oop=1,
  world loads included) has a single line written by the script half: no `atlas:script pkg=`, no `atlas:ready`, no
  `atlas: world`, no save gate line, no `script half ready`. The smoke loaded `AtlasStripSet.world` (ts3native `world
  load #1`) before its `Groups` wait, yet neither a D6 report nor `stood down: D6: the dependency gate did not decide
  before the first world load` came: the world load start handler of `Instantiator` never called `OopGate`.
  `AtlasNative.Groups` read `log` and `probe` true, `ready` 1, `waiting` 0, `freeze` false with `FreezeLeftBehind=1`.
- **So the static constructor's body never ran [inferred].** Its third statement, `Freeze.Boot`, calls
  `Decided("freeze", 4)`; group 4 is held (Oop=1, registry held, `ready` 1), so it adds a waiter that only the release
  can resolve. `waiting` 0 means that call never happened. The constructor also subscribes every world handler, so
  none ran either; that also explains §4.1 (no task ever started), which blamed the multicast. Why the body did not
  start is open. The candidate: TS3's Mono loads or initialises a class named in the constructor (`OwnReader`,
  `Freeze`, `Oop`, `FarDesc`, `SeedSims`) when it compiles the constructor, so a type that fails throws before the
  first statement and the tuning loader swallows the `TypeInitializationException` [inferred, not checked in the game].
  Suspect 1 of the triage (Say decided `Has(kLog)` too early) is a real defect but not this cause; suspect 2 (D6 needs
  a world) does not apply to this job: it loads the world first, and the script load report (`OopGate(0, 0)`) passes
  D6 without a world.
- **Fix, script half.**
  - `Instantiator`'s constructor names only its own members: every boot (`OwnReader.Install`, `Freeze.Boot`,
    `Oop.Report`, `FarDesc.Boot`, `SeedSims.Boot`) runs in its own delegate under `ReadyCore.Guard`, so a class that
    fails stops only its step and logs `atlas: world script load: <step> threw <type>: <message>`.
  - `AtlasNative.Say` keeps lines said before the log call is registered (`ReadyCore.EarlyLines`, 64, the rest
    counted) and writes them in order at the first `Say`, `Pump` or `Groups` that finds the log call, then
    `atlas:ready <n> early lines written late (said before the log call was registered)[, <k> dropped over 64]`.
  - `atlas:script pkg=<id> (script half loadA-4)` is said at script load, once per session (it waits in the early
    lines until the log call exists).
  - `AtlasNative.Stage` (`Groups()["stage"]`): `""` = the constructor never ran, then `cctor`, `cctor done`,
    `startup-app`, `load-start`, `load-finished`; `Groups()["early"]` = lines still waiting.
  - `Oop.Report`: the script load report sends the code, pass or refusal (the gate is registered once, so the code is
    final), so the native D6 decides without a world. A retry never waits (a late `wait = 1` from the in-world task
    would put the patches in under a loaded world); a world load start before the oop group is known logs
    `atlas:oop world load start before the oop group was known: ...` and does not arm.
  - `ReadyCore.Held` gains 11 (far desc, `FdInstall` is in the registry) and 13 (long route, its call boot starts inside
    `AtlasLongRouteInstall`): with Oop=1 both were decided off at bit 1 before the release [verified, `fardesc.cpp`,
    `longroute.cpp`, atlas.cpp `DllMain`].
- **Fix, atlas.asi (oop 4).**
  - The D6 wait (`D6Wait`) measures real time (the counted `Sleep(50)` loop ran long), logs `D6 waiting for the script
    half: <s> s of 600 s, no OopGate report yet (script calls so far <n>)` every 60 s and, when it ends, `D6 wait ended
    after <ms> ms: <the script half reported the save bracket live | the script half reported a refusal | the gate was
    decided meanwhile | no report in time> (script calls <n>)`.
  - The first `OopGate` and the first `OopState` call from the script half log `atlas:oop script half first call:
    OopGate(<code>, <wait>)` / `... OopState`: a rerun tells "the script half never ran" from "it ran, lines lost".
  - `AtlasLogV` appends each line with one `WriteFile` on a `FILE_APPEND_DATA` handle (4 KB cap), as oop.cpp does: the
    CRT `"a"` mode seeks, then writes, so two threads overwrote each other's lines (the 0715 smoke log has cut lines).
- **Save safety unchanged.** The patches still go in only at the first world load start on the sim thread after D1-D8
  pass (`AtlasOopWaitVerdict`); D6 still needs the script half's save gate report, now taken at script load.
- **Self-checks.** rundll32 `AtlasSelfCheckOopD6` (7 checks): no report = the 0.3.20 hang (the wait runs to its end,
  two beat lines, one end line), a report before any world ends it at once, a refusal at once, a forced verdict at
  once. `tools/selftest/ready` (109): held table with 11 and 13; early lines kept in order, once, capped; the 0.3.20
  boot order replayed (the old rule loses both script load lines, the new rule writes them first).
- **Rerun check.** atlas.log has `atlas:script pkg=`, `atlas:oop script half first call: OopGate(0, 0)`, `D6 wait
  ended ... reported the save bracket live` and `D6 pass`; `Groups().stage` is `cctor done` or later. If `stage` reads
  `""`, the constructor still never ran: the tuning loader did not run `Atlas.Instantiator` at all, and the next step is
  a census of that (ts3native tune-isolate lines for AtlasMod).

### 4.3 Root cause: AtlasMod carried no `[assembly: Tunable]` (bugfix/atlas-assembly-tunable-1127)

The lot-seam jobs of main20-new (Oop=0, pkg `8cda3053`, Baseline-SV live) showed the same thing as §4.2 without the
region store: rebase native on, `Atlas.Rebase.Start` stays "queued" for 300 s, and atlas.log has no script-half line.

- **Cause [verified, decompiled Sims3GameplaySystems `TuningControl.TuneAssemblies`].** The loop does
  `if (assembly.GetCustomAttributes(typeof(TunableAttribute), true).Length == 0) continue;` before it reads any type's
  tuning. Tuning is what touches `Instantiator.kInstantiator` and runs its static constructor. No Atlas source file
  ever had `[assembly: Tunable]` (git history of `mods/atlas`: no hit) [verified], while ts3fixes, ts3agent and Apex's
  test agent all carry it. So the game never tuned AtlasMod and never ran `Atlas.Instantiator`: no boot, no world
  handler, no task, in every Atlas version. It also explains §4.1 and I-052-5 (supersedes the class-init candidate
  I-052-6). The harness still worked because `reflect_call` reaches `AtlasNative`, `PagedLots` and `Rebase` directly.
- **The suspects of the coordinator.** `ReadyCore.OncePerWorld` (`System.WeakReference`) and `kFallback` compile
  against the game's own mscorlib (`/nostdlib` with `game-copy/assemblies`), so the type and members exist [verified by
  the build]; neither runs before the constructor. Not the cause. Whether b9dd663e logged script lines was not found
  in the kept logs (none of 24 has one); if it did, that run reached the classes some other way.
- **Fix.** `mods/atlas/src/AssemblyInfo.cs` with `[assembly: Tunable]`; `tools/build-mod.ts` refuses to build without
  it. `Instantiator.Step` names a class that fails to load or initialise as `atlas:script init failed: <type> (step
  <step>): <inner type>: <message>` (`ReadyCore.InitFailText`, through `AtlasNative.Say` only, so the failing class is
  not on the path); other throws keep `atlas: world <when>: <step> threw ...`. Self-check: `tools/selftest/ready` 115.
- **Risks for the first run.** This is the first time the script half runs in the game. With every switch at its
  default the boots only read switches and subscribe handlers. TuneAssemblies now calls `GetTypes()` on AtlasMod: if
  one Atlas type fails to load there, EA's loop throws and every script mod after AtlasMod loses its tuning, unless
  ts3native `[IlPatch] ilp_tuneisolate=1` (s3 docs/339) is on; ts3fixes then logs `tuning: broken script mod AtlasMod:
  ...`.

## 5. Strip world: the wide paint reader is not on its load path

`atlas-8192-load-strip-8192`: all 7 PaintIndex sites installed, then `paint wide tiles read 0 (largest index 0), read
fails 0` in 2 min of poses. The thin grow-paint job of the same queue (`atlas-8192-load-thing-8192`) read
**319,103 wide tiles, largest index 262,143, 0 fails** [verified, log]: the reader stub works in the game.

- **Cause [verified, disassembly + file].** The world terrain load `0xC2EDxx`: paint header version (`0x9063660D`)
  below 11 -> legacy reader `0xC29DB0` -> `0xC238E0` (paint map `0x3D8632D0`, our reader 1). Version 11 or more ->
  `0xC2C4D0`, which first loads the 4 m id grid `{0x06DC847E, group 0, instance 1}` through `0xC2BE80`; when that
  loads, it returns without the paint map, and `0xC29DB0` runs only as the fallback when no grid could be had. The
  strip world has header version 12 and carries the grid (`--strip` includes `--uniform-grid`, 20,971,536 bytes); the
  thinG world has version 11 and no grid. So on the strip world nothing reads `0x3D8632D0` at load; the remaining
  caller of `0xC29DB0` is the job callback `0xC62AC0` (registered at `0xC63893`), trigger not traced.
- **Fix: the repro, not the patch.** The paint fact belongs to the thinG job (it already passes it); the strip job's
  rule `paint wide tiles read [1-9]\d* (largest index 262143)` cannot be met on that world and is dropped there.
  Added for diagnosis: the counters line ends with `; paint v3 tiles read <n>` (reader ran on a narrow map), so
  "reader not reached" (both 0) and "narrow map" (v3 > 0) can be told apart. Self-check: one more check per stub.
- **Open (gap):** a CAW-made v12 world with the grid shows paint from another path; whether an 8192 m CAW world needs
  the wide index anywhere at load is not known (docs/030 G-614).

## 6. Claims

| ID | Claim | Evidence | Status |
|---|---|---|---|
| V-052-1 | atlas.asi's quadtree chain reads the tree EA built (`+0x30` extent, `+0x60` depth) | `0x6E4770`, `0x7057B0`, single call path | verified |
| V-052-2 | A missing key and an unparsable value both give the default box | `0x58ACC0` returns false on either | verified |
| V-052-3 | Config files: Default.ini, Default.local.ini, Sims3.ini, Sims3.local.ini, then the command line | `0x58B440` | verified |
| I-052-1 | The game's config registry did not hold a parsable `SceneQuadTree` | default tree logged | inferred; check: ConfigProbe line |
| I-052-2 | Rebase driver check failed from a late fake main thread at startup; the driver's pre-write rule now tells a late first slice (`FirstSliceMs`) from a frozen thread | timing path, offline pass, driver self-checks k3/k4 | inferred; check: smoke rerun |
| I-052-3 | `inspect` hung because PollTask never started (startup race) | no "script half ready" line | refuted by the p0fix rerun (groups registered, waiting 0, task false); see §4.1 |
| I-052-4 | The load-finished handler that starts PollTask and RebaseTask did not run to its start (a subscriber ahead of it threw, or the handler failed to compile) | EA multicast without try; no task line of any kind; Groups p1/born true | inferred; check: next smoke shows `p1: script half ready`, an `atlas: world load:` line (incl. `started by fallback`), or `taskWhy` |
| I-052-5 | The 0.3.20 smoke's `Instantiator` static constructor never ran its body (no Freeze waiter, no script line in any log since 11-26) | `Groups` waiting 0 with FreezeLeftBehind=1 and ready 1; 24 kept logs; world loaded without a D6 report | inferred; check: `Groups().stage` and `script half first call` on the rerun (§4.2) |
| V-052-6 | Cause: AtlasMod has no `[assembly: Tunable]`, so TuneAssemblies skips it and never runs Atlas.Instantiator | decompiled TuningControl.TuneAssemblies; no hit in mods/atlas history | verified; fixed §4.3 (I-052-5 explained, I-052-6 superseded) |
| I-052-6 | Cause candidate (superseded by V-052-6): a class named in the constructor fails to load or initialise when Mono compiles it | Mono class init at compile time; the tuning loader swallows the exception | inferred; check: `atlas: world script load: <step> threw` on the rerun |
| V-052-5 | With Oop=1, groups 11 (far desc) and 13 (long route) register only at the registry release, but ReadyCore.Held left them out | `fardesc.cpp` FdInstall, `longroute.cpp` LrIcBoot inside AtlasLongRouteInstall | verified; fixed §4.2 |
| V-052-4 | v11+ worlds with the 4 m grid skip the legacy paint reader at load | `0xC2EF4A`, `0xC2C4D0`, strip/thinG files and logs | verified |
