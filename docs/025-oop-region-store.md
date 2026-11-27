# 025. Region store out of process: an Atlas module in Apex's 64-bit restart host (2026-11-26)

Rodney's idea (2026-11-26): region lots (lots outside the main world) get our own staged loader (docs/023 §9), so
move the memory for everything outside the main world out of the 32-bit game into a 64-bit process, and let
crossings move content between that process and the game.

Three decisions by Rodney, same day, through the coordinator:

1. **Host = Apex Radiance's existing 64-bit restart host (`ts3wrap.exe`)**, not a helper process of our own. Atlas
   adds a module to it; what Apex needs is a generic plugin point, proposed as a fork PR.
2. **No in-process fallback.** Atlas sits on top of Apex and sims3-modernization ("s3"). A dependency gate checks
   them at startup; if anything is missing or unsupported, Atlas stands down entirely. It never runs half-enabled.
3. **Crash handling stays:** if the host dies mid-session, all paging stops, saves that would lose paged data are
   refused, the player is told. Household lots are never paged in any case.

Design only. No game run, no build. Read for this doc: the Apex fork worktree
`game-copy/apex-oop-helper-1120` of sims3-modernization (branch `feature/oop-helper-1120`, commits `a3494b7d`,
`77c39812`: `native/ts3wrap/ts3wrap.cpp`, `oop_channel.h`, `oop_host.cpp`), s3 `probe-out/oop-helper-handoff-1120.md`,
s3 docs/215, 305, 194, 345, 361, Atlas docs/007, 011, 012, 019 (§T, §H), 020, 021, 022, 023, and two GitHub reads of
the Apex repository (file list of `native/ts3wrap` on its default branch, pull request search). No new disassembly.
EA 1.69 not checked.

Tags: **[verified]** = read in source or on GitHub in this pass; **[verified NNN]** / **[measured NNN]** = from
that doc, not re-checked here; **[inferred]**.

## 0. Verdict

- **Go, as the one page path of Atlas, hosted in Apex's restart host. Not a memory lever.** The store takes
  **1-30 MB** out of the game at 4096 m and 8192 m (staging of lots queued for page-in, and the page index),
  up to about 55 MB in a dense burst [inferred, §5]. (corrected 2026-11-26: §5 gives 1-26 MB (up to about 52) at 4096 m, 2-30 (up to about 56) at 8192 m) That is 1-5% of the +700 MB growth line of docs/019 §H. The
  live ceiling does not move.
- **Why so little:** a paged-out lot is already outside the process. Its bytes are a page file on disk
  (docs/007, docs/020) and the Windows file cache keeps them in 64-bit RAM for free. What is left in the game
  for the regions is either read by EA code through raw pointers (terrain, routing graph, lot shells,
  descriptions: +233-607 MB at 8192 m, docs/012) or exists only because far things are created at all. The first
  kind cannot move to any other process (s3 docs/215 rule: nothing may move under a live pointer); the second
  kind leaves by not being created (far Sims, paged lots, window mode of docs/022), which is the existing plan.
  docs/012 §2 said the same of out-of-process options in general; this doc confirms it for the store.
- **What the store is good for:**
  1. Stage W1 of the staged loader (file read, checksum, index parse, record decode, id pre-check) runs in the
     host, so the game never holds a queue of page buffers: one lot's records at a time.
  2. **An independent check before a lot's objects are destroyed.** The host re-reads and parses every new page
     file; the game drops the objects only after the host's answer. A page EA's writer produced wrongly is caught
     while the lot is still live.
  3. One code path. With the dependency gate there is no second reader inside the game to keep exact.
  4. Later, the same service feeds other pagers without staging in the game: paint tiles for the tile pager
     (docs/015), region world resources ahead of a window slide (docs/022 §8).
- **CPU:** the host moves nothing off the sim thread that an in-process worker would not also move (5-15% of
  a lot on EA's path, docs/023 §2.1; file and index in the staged loader). The far-Sim machine has no ticks to
  move (s3 docs/345: state is a pure function of time). Managed script reads stay in the game's VM.
- **Transport: the existing Apex helper channel, unchanged in shape.** One named section, 8 slots of 256 KB,
  2 MB mapped in the game [verified]. Round trip 6-14 us [measured, s3 handoff and docs/305]. (corrected 2026-11-26: §9.1 re-run: 16.6 us median for a 116 KB page in one call) An ordinary lot
  page (116 KB) crosses in one call, about 30-60 us; the largest page (1 MB) in four, 0.3-0.5 ms [inferred]. (corrected 2026-11-26: §9.1 A0 echo bench measured 17 us, 0.12 ms, 9-10 GB/s; handler cost not included)
  Need is under 2 MB per second; the channel carries 2-3 GB per second. No second section, no pipe, no
  `ReadProcessMemory`.
- **Apex PR:** two steps. PR-A is the helper channel itself (built in our fork, not upstream [verified]). PR-B is a
  generic plugin host: `ts3wrap.exe` loads 64-bit service DLLs named in Apex's settings, and `ApexRadiance.asi`
  exports the client call so another ASI can use the channel. Nothing Atlas-specific goes upstream (§4).
- **First check (20-30 min, no game):** send real page files through the echo service of the existing host test
  and time them (§9, A0). It replaces the per-page numbers above.
- **Dependency risk is the real cost.** Our stack has never run with the restart host on (s3 memory, 2026-11-15;
  the s3 docs/305 queues are not run). That compat run is the gate for everything here.

## 1. What can live out of process

"Moved by" names what actually removes the bytes from the game. Only the rows with "store" are this doc's gain.

| Content | In the game today or in the plan | Can leave? | Moved by | Store gain, MB |
|---|---|---|---|---|
| Serialized lot pages | never resident: files under `ts3native\lw\<key>\` [verified 020] | already out | disk + file cache | 0 |
| Page buffers queued for page-in (W1 output, docs/023 §9.2 "three buffers") | a worker would hold them until attach: 27 lots per car burst, 116 KB-1 MB each [verified 013 sizes] | yes | **store**: the host holds the queue, the game holds the lots in flight | 2-25, up to about 55 dense [inferred] |
| Page index, tokens summary, stamps (the "page manager +10-30 MB" of docs/019 §H) | no in-memory format exists yet; 0.5-2 KB per lot assumed | most of it | **store**: the game keeps a hot index (state, generation, 16-32 bytes per lot) | 0.3-1.2 at 4096 m, 1.2-4.8 at 8192 m [inferred] |
| Terrain paint tiles not in view | resident today; 256-byte block per non-uniform tile [verified 015] | only with the tile pager (docs/015) | pager; the store can serve tiles to it from the world file, so no paint sidecar file is needed | 0 (the pager's 240-480 at 8192 m is docs/012's number, not counted here) |
| Heights, optimizer copy | one allocation each, read by terrain, physics, routing [verified 015] | no (docs/012 O12 reserve) | - | 0 |
| Imposter textures of far rings | pixel data: D3D resources, in the 64-bit renderer on the bridge baseline [verified s3 344 §9.2 via docs/012 O2]; resource bytes in the game unmeasured (docs/021 IP-M) | not by a store: EA loads and never frees them [verified 021] | bridge (pixels), imposter pager IP-1 (the rest) | 0 |
| Far-Sim and far-object machine state | a few fields per Sim in the script heap (s3 docs/343 map); far-object state of a paged lot is inside its page | no: game code reads it at every evaluation | - | 0 |
| `SimDescription` of EA Sims | 3.7-9.3 KB each, 26-139 MB at 8192 m [measured / inferred, s3 361] | no: every description-driven system reads them | - | 0 |
| Seed Sims (generated populations, s3 docs/361) | nothing stored: seed + generation | nothing to move | by construction | 0 |
| Seed-Sim generation | a pure function, then EA constructors in the game | the function could, the constructors cannot | not moved: microseconds, and a second implementation breaks the determinism rule of s3 docs/345 | 0 |
| Region manifest `<set>.atlas.json` | kilobytes | yes | store parses it; the game gets the answers | under 0.1 |
| Routing data of far regions | one EA graph, read by the sim thread every tick [verified s3 194 via docs/012 O4] | no | per-lot routing data leaves with the paged lot (docs/012 O7) | 0 |
| Region world resources ahead of a window slide (docs/022 §8) | decoded by EA's reader in the game; the raw record buffer is s3 docs/305's `ResourceOffload` | the raw buffers: yes, already designed in Apex's host | s3 docs/305 (16-36 MB of load cores, measured lower bound there) | 0 extra; 35-75 transient only if our loader decodes terrain itself [inferred] |

Cannot move, in any design: live objects, the scene, the routing world, the script heap, anything EA code reads by
pointer.

**Rejected on the way, with the "how" (the closed exe is not the blocker here):**

- *Parking built lots in the helper.* A 32-bit helper that maps `TS3W.exe` at `0x400000` (the pattern of s3
  docs/194) could run EA's create code into a per-lot arena inside a section, and the game would map that view at
  the same address to attach and unmap it to park. It works only for the native half: script objects live in the
  one Boehm heap and cannot be parked, so the script state is serialized anyway (the docs/007 page). The native
  half is 0.9-1.6 KB per object [verified 007 §9] and 3-9 ms of a 20-80 ms lot (docs/023 §4). Parked arenas need
  fixed addresses, so two lots that share an address range can never be live together. Cost far above the gain.
- *A section larger than the address space with small views (docs/012 O9).* A 32-bit process can create it by
  itself; no second process is needed. It stays the paint and heights reserve of docs/012 and is not part of the
  store.

## 2. Can far work run in the host?

| Work | Verdict | Reason |
|---|---|---|
| Page file read, header and CRC check, package index parse | **yes** | plain I/O and pure functions; today on the sim thread in the probe [verified 023 §2.1] |
| Record decode (uncompressed copy or RefPack) | **yes** | Apex's host already carries a RefPack decoder for s3 docs/305 [verified 305] |
| Id clash pre-check (docs/016 §4 step 6) | **yes**, against a snapshot the game sends; hits are rechecked on the sim thread | microseconds; exactness stays with the recheck |
| Resource key list for the `AsyncLoader` prefetch | **yes** (list only; the requests are made in the game) | docs/023 §2.1 |
| Verify of a freshly written page | **yes** | new: gate before the lot's objects are destroyed (§4.3) |
| Order of the page-in queue by time to view | no | the scheduler needs live viewer points; it sends the order |
| Script stream pre-parse into a compact form | **no** | the managed read must run in the game's VM; a pre-parse saves no sim time [inferred 023 §2.1]. Reopen only if the probe timers show the stream format, not the VM, is the cost |
| Far-Sim machine ticks | nothing to move | no ticks: `F(t)` evaluated on demand (s3 docs/345) |
| Far-Sim catch-up at go-live | **no** | needs live inputs (I1-I10) and one implementation (determinism tests D1-D9); cost is a few ms per square [inferred 019 §T.2] |
| Seed-Sim generation | **no** | §1 |
| Page folder housekeeping (orphans, old generations) | not in v1 | the host never writes files in v1 (§6.4) |

So CPU and memory both leave only for stage W1 and the verify. That is the honest size of "far work in the host".

## 3. The host: Apex's restart host

### 3.1 Process model [verified, fork `a3494b7d` / `77c39812` and the Apex default branch]

- `ts3wrap.exe` is 64-bit, started by `ApexRadiance.asi` inside the game when `[ui] restart_host = true`
  (off by default), command line `ts3wrap.exe <game pid>`. One host per game process.
- It opens the game with `SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION` only. It never reads or writes game
  memory and never hosts the window.
- It waits for the game to end, decides once about a relaunch and exits; the relaunched game starts its own host.
  **So the host's lifetime is one game session, and nothing it holds survives.** The store is a cache and a
  worker; the truth is the page folder on disk.
- Helper channel (our fork only): section `Local\ApexOopHelper-<game pid>` created by the ASI before the host
  starts, header 4 KB + 8 slots x 256 KB of payload, a request event and one done event per slot, two host worker
  threads, call timeout 2 s, host death seen through the host's process handle, fixed-width layout for x86 and
  x64 with `static_assert`s, magic / version / size check (`OopValid`). Services today: echo 0, resread 1, stbl 2
  in a fixed table of three. The section exists only when at least one service is switched on.
- **Upstream state:** the Apex default branch has five files in `native/ts3wrap` and none of the channel files;
  a search of its pull requests finds no helper-channel PR. The channel lives on three fork branches
  (`feature/oop-helper-1120`, `feature/resource-offload-1120`, `feature/stbl-oop-1120`); its queues are not run.

### 3.2 The plugin point Apex needs (PR-B)

Generic, nothing named Atlas:

1. **Settings:** `[oop] plugins = []` in Apex's toml: a list of bare DLL file names (no path separators). Default
   empty. A non-empty list counts as "a service is on", so the section is created. An explicit list, not a
   folder scan: the host loads nothing a settings file does not name.
2. **Channel layout version 2:** the header gains a plugin table of 8 entries `{tag u32, serviceId u32,
   abi u32, pluginVersion u32, state u32}` and the per-service counters grow from 3 to 32. Built-in services keep
   ids 0-15; plugins get 16-31 in list order. The `enabled` mask is 32 bits already.
3. **Host side:** after `OopHost::Start` opens the section, for each listed name
   `LoadLibraryExW(<folder of ts3wrap.exe>\<name>, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32)`,
   then the one export
   `uint32_t ApexOopPluginInit(const ApexOopHostApi* api, ApexOopPluginInfo* info)`.
   `api` = `{abi, channelVersion, payloadBytes, gamePid, log(const wchar_t*)}`; `info` = `{tag, pluginVersion,
   handler}` with the existing handler type `OopHandler`. The host fills the table entry and sets `state` to
   loaded, missing, wrong abi or init failed; `hostReady` is set after all plugins were tried. A handler runs on
   the host's two workers and must return fast; a plugin owns its threads for long work (rule in the header
   comment).
4. **Game side:** `ApexRadiance.asi` exports `ApexOop_Abi()`, `ApexOop_HostState()` (off, starting, ready, gone),
   `ApexOop_Service(tag)` (the id and the table entry) and `ApexOop_Call(serviceId, op, arg, in, inLen, out,
   outCap, outLen, timeoutMs)`. One client, one "host gone" latch for every ASI; no second mapping of the section.
5. **Test:** a sample echo plugin in `tools/oop_helper_test` (x86 client, x64 host, plugin loaded from the list;
   cases: missing file, wrong abi, name with a path separator refused, two plugins).

Size: about 80 lines in the host, 40 in the ASI, the header change and the test [inferred]. Slot use by a plugin
client is the caller's duty; Atlas uses one slot at a time from one worker thread, so it cannot starve the stbl
and resread callers on the sim and loader threads.

### 3.3 Version handshake

| Layer | Who checks | What |
|---|---|---|
| Channel | host at open (`OopValid`), ASI at create | magic, layout version, header size |
| Plugin ABI | host at load | `api->abi` against the value `ApexOopPluginInit` returns; equal major or the entry is "wrong abi" |
| Client export | `atlas.asi` | `ApexOop_Abi()` exists in the loaded `ApexRadiance.asi` and is in the supported range |
| Atlas service | `atlas.asi`, first call (op 0 `Hello`) | protocol version, page format version (docs/020 §4: 1), hash of the shared page-core source; all three equal on both sides |
| Mod versions | `atlas.asi` and the script half | §6.1 |

The page core (header check, CRC-32, package index parse, the 26-check self-check of docs/020) is one header
compiled twice: x64 into the plugin, x86 into `atlas.asi` for the self-check and the tools only. The game side
does not read pages with it in play.

## 4. Transport and crossings

### 4.1 Options

| Transport | Address space in the game | Cost per ordinary page (116 KB) | Verdict |
|---|---|---|---|
| **Apex helper channel** (shared section, slot = the window) | 2 MB + 4 KB, already paid when any Apex service is on; fixed, never grows | 6-14 us round trip [measured] + two copies, 30-60 us in all [inferred] | **chosen** |
| Own section with larger windows | every mapped view costs address space while mapped; 16 MB windows would cost more than the staging they replace | one copy less | no: nothing here needs more than 256 KB at a time |
| Pipe | none | two system calls and two kernel copies per chunk | no: slower, a second channel to keep alive |
| `ReadProcessMemory` / `WriteProcessMemory` from the host | none | one system call per chunk | **no**: the host would need `PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION` on the game, the pattern antivirus heuristics score highest; Apex's host deliberately holds only query and synchronize rights [verified] |
| No transport: the host only warms the file cache and EA's reader opens the file | none | 0 | not for the staged loader (it reads from memory buffers, docs/023 §9.1), and it would keep a reader in the game |

Bandwidth [inferred from the measured round trip and a 5-10 GB/s copy]: 70-120 us per 256 KB chunk, 2-3.5 GB/s.
A burst of 27 dense lots (27 MB) is about 13 ms of worker time. Latency that matters is the host's disk read
on a cold file (1-50 ms by device, docs/023), which no longer happens on a game thread.

### 4.2 Who drives

The game always calls; the host never initiates and never touches the game. All Atlas calls come from **one Atlas
worker thread**, never from the sim or main thread: a call can wait up to its timeout (500 ms for Atlas, below the
channel's 2 s default), and no game thread may sit in that wait.

### 4.3 Protocol (Atlas service, tag `ATLS`)

Ops 0-8 as built (`native/atlas/atlas_oop.h`, protocol 2); ops 7 and 8 came with the build (§9.2).

| Op | In | Out | Notes |
|---|---|---|---|
| 0 `Hello` | versions, page-core hash, page folder path, played key | the host's versions | first call; a mismatch ends in a stand-down (§6.1) |
| 1 `Prepare` | up to N lot ids with generation, in time-to-view order; live id snapshot (chunked) | accepted count | one-way in effect; the host reads, checks, decodes and keeps each lot ready. Cache cap 256 MB, least recently used first (64-bit memory; the file cache holds the rest) |
| 2 `Status` | lot id | not ready / ready with the sizes of the three buffers, resource key count, id hits / bad page with a reason | the scheduler polls from the worker |
| 3 `Fetch` | lot id, buffer number, offset | up to 256 KB | the answer is copied straight into the loader's memory buffer for that lot (W1's output); no staging copy |
| 4 `Release` | lot id, generation | - | drops the decoded bytes; a verify answer and the page's ids stay. Sent after attach (A5) or on cancel, and by the client after the drop of a verified lot (0.3.9) |
| 5 `Verify` | lot id, generation, path of the new page files | good with CRC and counts / bad with a reason | the host opens the files read-only with full sharing (read, write, delete), reads, closes, runs the page-core checks and compares object count and ids with the list the game sends |
| 6 `Forget` | lot id, generation | - | drops every entry of the lot (generation 0) or of one generation; lot id 0 = every entry and the plugin's line rate limit (world quit). Sent by the client when a lot is live again (page-in over) and for a page that verified bad (0.3.9) |
| 7 `LiveIds` | arg 0 replace / 1 append; live object ids (chunked) | snapshot size | the id snapshot `Status` counts id hits against |
| 8 `Drain` | - | the plugin's counters (`AoDrain`: calls, errors, jobs, bad, verified, cache MB and pages, erased, suppressed lines) and its key log lines | once a second from the worker; also the liveness ping that latches host loss |

**In (page-in):** scheduler sends `Prepare` for the lots it will raise; when `Status` says ready, the worker
`Fetch`es the object list, script stream and resource table into the lot's buffers (0.1-1 MB, freed at A5); stages
S0, W2, A1-A5 of docs/023 §9.2 run as designed; `Release`.

**Out (page-out):** the sim-thread save cycle writes the page through EA's writer to the page folder, as the
probe does (docs/020 §2); the worker sends `Verify`; **only on "good" does the game destroy the lot's objects**
and record the generation in the manifest. On "bad", timeout or a dead host the lot stays live, the new files are
deleted, the counter `pageVerifyBad` goes up. This is the helper-acked free of the s3 handoff (stbl amendment 3),
applied to objects.

In flight in the game at any time: the buffers of the lots between `Fetch` and A5 (one to three lots, under
3 MB), the hot index, and the 2 MB channel view.

### 4.3.1 Protocol and op registry (2026-11-27, review F23, docs/030 G-639)

Branches gave out protocol and op numbers on their own: far description (`feature/far-desc-host-1127`) claims
protocol 5 on a base (0.3.13) whose header has no ops 9-18, and long route (`feature/long-route-build-1127`) claims 6
with far description's 19-27 reserved and its own 28-33. Numbers are now given out on main, in `native/atlas/atlas_oop.h`
(constants `kAoProto*`, `kAoFarDesc*`, `kAoLongRoute*`, `kAoPlugin*`, `kAoLastOp`):

| store | protocol | ops | plugin version |
|---|---|---|---|
| region pages | 1-2 | 0-8 | 1 |
| tile pager (terrain, paint; on main) | 3-4 | 9-18 | 2-3 |
| far description | 5 | 19-27 | 4 |
| long route | 6 | 28-33 | 5 |
| predictive streaming | none | none | none |

Rules: protocol numbers only grow; a store keeps its numbers whichever branch merges first; the merge that adds a
store's ops moves `kAoLastOp` to its last op and `kAtlasOopProto` to at least that store's protocol. A
`static_assert` in the header refuses to compile a protocol older than the ops it holds (long-route ops with protocol
5, far-description ops with 4), and one keeps the ranges adjacent and non-overlapping. Checked by the atlas.asi build
(x86); the plugin's x64 checks (`native/atlas-oop/test/run.ps1`) need an Apex checkout with PR #158 and were not run.

## 5. Address-space math

Inputs [verified 019 §H unless marked]: largest free block today 1,531-1,676 MB after 10 minutes [measured, s3
docs/320]; line to hold 800 MB, so +700 MB of growth; floor of the bigger world +24-92 MB at 4096 m and +233-607 MB
at 8192 m [inferred there]; page manager +10-30 MB [inferred there]; content budget B = 770-1,098 MB at 4096 m,
255-1,089 MB at 8192 m.

| | 4096 m block | 8192 m block | Window mode (live window 4096 m, docs/022 §8) |
|---|---|---|---|
| Page buffers queued, without the store (an in-game worker holding one burst) | 3-27 MB; 54 with a 60 s dense lead | same (per viewer burst, not per world size) | same |
| Page index without the store | 0.3-1.2 MB | 1.2-4.8 MB | grows with the set, 1.2-4.8 MB per 2,400 lots |
| With the store: lots in flight + hot index | 1-3 MB | 1-3 MB | 1-3 MB |
| Channel view | 2 MB (0 extra when an Apex service is on already) | same | same |
| **Moved out by the store** | **1-26 MB, up to about 52** | **2-30 MB, up to about 56** | as 4096 m, plus 0-75 MB transient per slide only if our loader decodes region terrain itself |
| Share of the +700 MB line | 0.1-4% (7% at the dense top) | 0.3-4% (8%) | - |
| Page manager line of docs/019 §H, if its +10-30 is the queue and the index | becomes about +3-7 | same | same |
| Content budget B after | 777-1,121 | 262-1,112 | - |

All [inferred]; the queue row is arithmetic on measured page sizes (docs/013) and the car burst of docs/019 §T.2.

**New ceiling, live against stored.**

- *Stored* was never bounded by the address space: 0.1-0.2 MB of page file per lot, 45-90 MB of disk at 4096 m,
  190-370 MB at 8192 m [inferred 007 §9]; window mode adds region world files without limit. The store changes
  nothing here except that the host may keep 256 MB of it decoded.
- *Live* is bounded as before: B above, i.e. 469 average 128 m cells at the middle on 8192 m and 766 on 4096 m
  (docs/019 §H table). The store adds 7-23 MB to B, about 6-19 average cells.
- What moves the live ceiling stays the list of docs/012 §3.4: far Sims without a Sim object, lots paged whole,
  the tile pager, the imposter pager, `[LotPool] Trim`, and window mode for everything past 8192 m.

## 6. Dependency gate and failure handling

### 6.1 Dependency gate (no fallback, Rodney 2026-11-26)

Atlas has one global state: `Armed`, `StoodDown(reason)` or, after arming, `HostLost` (§6.2). It is decided once
per game start, before the first world load, and nothing in Atlas installs a hook or patches a byte before it is
`Armed`.

| # | Check | Where | Fails when |
|---|---|---|---|
| D1 | `ApexRadiance.asi` is loaded and exports the client calls; `ApexOop_Abi()` in the supported range | `atlas.asi` | no Apex, or an Apex older than PR-B |
| D2 | Restart host on and ready: `ApexOop_HostState()` = ready within 60 s of the first check (G-657: Apex makes its helper channel only after its start-up settle, up to 20 s, so 10 s was too short) | `atlas.asi` | `[ui] restart_host` off, `ts3wrap.exe` missing or blocked, host never answered |
| D3 | The Atlas plugin is listed and loaded: `ApexOop_Service('ATLS')` state = loaded | `atlas.asi` | not in `[oop] plugins`, DLL missing, wrong plugin ABI |
| D4 | `Hello` answers with equal protocol, page format and page-core hash | `atlas.asi` worker | mixed versions of `atlas.asi` and the plugin |
| D5 | `ts3native.asi` loaded, version in the supported range | `atlas.asi` | missing or too old / too new. How the version is read (an export or the version resource) is to be fixed with s3 [inferred, not checked] |
| D6 | `ts3fixes` loaded, version in the supported range; the switches Atlas builds on are on (far Sims, `[MonoThread]`) | script half `mods/atlas`, at script load | missing, wrong version, a needed switch off |
| D7 | Channel self-test: one echo of 256 KB with a compare | `atlas.asi` worker | channel broken |

D6 runs when scripts load, which is before any world load, so the gate has its verdict in time. Any failure:
`StoodDown`. Then **no paging, no regions, no patches**: only the main world loads, as the unmodded game would
load it (docs/022: the main world file is loadable unmodded by construction), and a save that has region content
loads under the no-mod contract (s3 docs/361 §2.4, docs/007 §5). One log line
`[Atlas] stood down: <check>: <what is missing and what to install or turn on>`, and one notice in the game at the
main menu with the same sentence. No per-feature degradation exists.

The Apex settings Atlas needs (`[ui] restart_host = true`, the plugin in `[oop] plugins`) are written by the Atlas
install step; the gate only reads.

### 6.2 The host dies or stops answering mid-session

Seen by the client through the host's process handle, or a call timeout; Apex's client latches "gone" for the
session [verified `OopCall`, s3 handoff]. Atlas goes to `HostLost`:

1. **All paging stops, both directions.** No further page-out (nothing else disappears), no page-in (no reader
   exists in the game). Every square and cell keeps its level; lots in flight are cancelled: a page-out not yet
   verified leaves the lot live and deletes the new files; a page-in not yet attached (before A1) drops its
   buffers and the lot stays paged; from A1 on, the buffers are complete in the game and the lot finishes.
2. **The player is told at once:** a notice that region streaming stopped, what still works, and "save and restart
   the game". Logged with the last call and its result.
3. **Refuse-save rule.** A save is allowed only when every lot is either fully live or covered by a page the
   host verified, at the generation the manifest names. After a host loss that still holds for a save under the
   same name: every paged lot was verified before its objects were destroyed. **Refused**, with a notice saying
   why and what to do: Save As to a new name, and any other save that needs pages copied, moved or re-stamped
   (docs/007 §8), because the copies cannot be verified without the host; also any save while the manifest and
   the page folder disagree. The hook site for the refusal is not chosen yet (§11).
4. Household, selected and unknown-scope Sims: nothing of theirs is ever paged, so nothing of theirs is lost.
   What changes for them in `HostLost` is that a far lot they travel to stays an unfurnished shell until the
   restart. That is a visible difference from vanilla; it is why the notice asks for a restart and why the state
   is logged with a counter (`hostLost`). The host is not restarted in the session in v1 (§11 item 3).

A host that is merely slow: a call timeout counts as lost. No retry loops.

### 6.3 Household rule

Unchanged from docs/020 §3 and docs/019 §H: household, active and pinned lots, and every lot a household, selected
or unknown-scope Sim refers to, are never paged, with or without the store. `HouseholdToo` is not read here. The
store adds no decision of its own about what may be paged; it only carries bytes for lots the pager already chose.

### 6.4 Lifetime, cleanup, saves, antivirus

- **Nothing in saves, nothing new on disk.** The host writes no file in v1. The game stays the only writer of
  the page folder and the manifest (docs/007 §6), so the crash cases of docs/007 §6.4 are unchanged. The channel
  holds transient request data only [verified, channel header comment].
- **Cleanup:** the host exits with its one relaunch decision; its cache dies with it. No service, no scheduled
  task, no registry key, no temp file.
- **File handles:** the host opens page files read-only with read, write and delete sharing and closes them after
  the read, so it never blocks the game's rename or delete of a page.
- **Antivirus (s3 issue #67; Kaspersky runs on the test machine):** no new executable and no new process
  start: Apex already starts `ts3wrap.exe`. New is one unsigned 64-bit DLL loaded by that host from its own
  folder, named in a settings file. No process memory access, no injection, no network, no writes. Scans stay a
  reference, not a gate; what gets flagged gets fixed. If a product blocks the DLL load, check D3 fails and Atlas
  stands down with that reason: a clean failure, never a half state.
- **Restart host relaunch:** the relaunched game gets a new host and a new `Hello`; the store starts empty.

## 7. Fit with Apex

**2026-11-26:** Apex Launcher and restart-host behaviour for worlds and saves, and the rules Atlas follows there:
docs/027. PR-A / PR-B are open upstream as Apex PRs #157 / #158, so V-025-3 is out of date.

**2026-11-26:** whether the host should also do world loads between regions (switch mode, window slides): docs/033. Short answer: not for EA's switch (1-4% of 36-43 s, all but I/O and decode is game-thread work); yes for the read-ahead (`Warm`, op 9) and for holding window-mode column staging (20-40 MB) out of the game.

- Apex owns the wrapper and the bridge; this design changes neither's behaviour for a player who lists no plugin:
  empty list, no table entries, the restart-host-only path is today's.
- Reusing their process (Rodney's decision) costs one generic PR and removes a third process, a second channel
  and every "who starts the helper" question. The bridge (64-bit renderer) is not involved: the store holds no
  render data, and imposter pixels are already there (§1).
- PR order: PR-A first (channel; s3 lanes resread and stbl need it too), PR-B on top. Both go up only after their
  proofs pass, per the standing rule for Apex PRs. Until they are in a release, tests run on our Apex fork build
  (Bin state `apex-oop` of s3 docs/305).

## 8. Risks

| Risk | Size | Answer |
|---|---|---|
| The restart host has never run with our pair | unknown | compat run first (A1); kill criterion K2 |
| Apex does not take the plugin host | schedule | K3: Rodney's call between an Atlas service compiled into the fork build (tests only) and an own helper |
| A mandatory host that is off by default in Apex | every Atlas player must turn it on | install step writes the settings; gate text names the switch |
| Host loss mid-session leaves far lots unfurnished until restart | rare, visible | §6.2; counter `hostLost`; K5 |
| The gain is small and could be read as a memory fix | planning | §0, §5 say it; the levers stay in docs/012 |
| A plugin handler that blocks a host worker starves resread / stbl | sim-thread waits up to 2 s, then their latch | handler rule (return fast, own threads), test case with a slow plugin |
| Two implementations of the page checks | drift | one page-core header, hash compared in `Hello` |
| 256 KB chunks for a 1 MB page | 4 calls, 0.3-0.5 ms on a worker | none needed |

## 9. Packages, effort, kill criteria

Effort = wall clock with agents; game jobs listed apart (a live job is 8-15 min).

| Package | What | Needs | Effort | Game jobs |
|---|---|---|---|---|
| **A0** (first) | Page transfer check: extend `tools/oop_helper_test` in the fork to push real page files (three sizes from the probe folder or built by `lot-census` data) through the echo service in 256 KB chunks, 10^5 times, compare bytes, print us per page and MB/s | fork worktree | 20-30 min | 0 |
| A1 | Restart-host compat run of ts3native + ts3fixes on the newest Apex with `restart_host` on; then the s3 docs/305 chain (resread correct first) | s3 queue | 20-40 min of harness work | 3-4 |
| A2 | PR-A: rebase `feature/oop-helper-1120` onto the newest Apex release, Apex checks, PR text | A1 pass | 30-60 min | 0 |
| A3 | PR-B: plugin host (§3.2) with the sample plugin test | A2 | 1-2 h | 1 (host on, sample plugin answers in game) |
| A4 | Page core as one header; Atlas plugin (ops 0 and 5); gate D1-D7 and the stand-down notice; `HostLost` state | A3 | 2-4 h | 3 (gate pass, each stand-down reason forced by a test switch in one job, host killed mid-run) |
| A5 | `Verify` wired into the probe's `out` / `drop` (docs/020), default off `[PagedLots] Store=0` | A4, first probe job | 30-60 min | rides on the P1 probe jobs |
| A6 | Ops 1-4 as stage W1 of the staged loader | docs/023 §9 build A | inside that build, +1-2 h | its jobs |
| A7 | Refuse-save hook and its rows in the save matrix (docs/007 §12) | A5, hook site chosen | 1-2 h | 2-3 |

Kill criteria:

1. **K1 (A0):** any byte difference, or more than 2 ms per MB through the channel: fix the channel before
   anything is built on it.
2. **K2 (A1):** our pair fails with the restart host on and one fix round does not clear it: the whole doc
   waits; the dependency is not met.
3. **K3:** Apex declines both PRs: the host decision goes back to Rodney.
4. **K4:** a plugin-caused host exit, or any stbl / resread call latched because of an Atlas handler, in 10 h of
   stress: plugin off until fixed.
5. **K5:** `hostLost` fires in normal play on the test machine more than once in 20 h for a cause we cannot fix
   in the host: a mandatory host is not tenable; back to Rodney with the numbers.
6. **K6:** call wait above 5 ms at the 99th percentile from the Atlas worker under a page-in burst.
7. **K7:** `Verify` rejects a page that the in-game read-back of the probe accepts, or the reverse, on any lot:
   the page core is wrong; no object is destroyed on its word until the two agree on 1,000 pages.
8. Not a kill: a measured gain at the low end of §5. The store is not built for megabytes.

### 9.1 A0 result (2026-11-26) [measured]

Fork `77c39812` (`feature/oop-helper-1120`), scratch worktree, the host test's own build (x86 client = the game's side, x64 host = `oop_host.cpp`, MSVC `/O2`, no game, no game files). New `bench.cpp` beside `check.cpp`, not committed in the fork. Synthetic pages, echo service, one client thread, one slot at a time, request and answer both carry the whole page (the echo moves every byte in and back out), chunks of 256 KB, 200 warm-up calls, byte compare of every page. Quiet machine (i7-11800H), caches warm.

| Page | Chunks | Pages | Median | p99 | p99.9 | Max | Page GB/s at median | Mismatches / failed calls |
|---|---|---|---|---|---|---|---|---|
| 116 KB | 1 | 100,000 | 16.6 us | 91 us | 435 us | 13.7 ms | 7.2 | 0 / 0 |
| 256 KB | 1 | 50,000 | 25.3 us | 117 us | 579 us | 2.8 ms | 10.4 | 0 / 0 |
| 1 MB | 4 | 20,000 | 115 us | 384 us | 1.19 ms | 4.3 ms | 9.1 | 0 / 0 |
| 2 MB | 8 | 10,000 | 236 us | 735 us | 1.69 ms | 4.0 ms | 8.9 | 0 / 0 |

- **K1 passes:** 0 byte differences, 0 failed calls in 180,000 pages; 0.115 ms per MB at the median (limit 2 ms), 0.37 ms per MB at p99.
- **Better than I-025-2:** 116 KB takes 17 us, not 30-60; 1 MB takes 0.12 ms, not 0.3-0.5; 9-10 GB/s of page data (18-20 GB/s counting both directions) against the inferred 2-3.5. The echo has no handler work and the buffers stay in cache, so a real service (file read, decode, check) adds its own time on top; a `Fetch` (small request, 256 KB answer) copies half as much as this echo.
- **Driving need met with wide margin:** 1-2 lots/s at 116 KB to 2 MB is 0.1-4 MB/s and 0.03-0.5 ms of channel time per second at the median (0.1-1.5 ms at p99), under 0.2% of one core. K6 (call wait above 5 ms at p99) holds for the channel: p99 is 0.74 ms at 2 MB. A page-in burst of 8 lots at once is 1-2 ms of channel time.
- **Limits found:** (1) one request or answer is 256 KB at most; a bigger page is a loop of calls, and each call frees its slot, so no slot is held between chunks. (2) One thread drives one slot, so 1 of 8 slots and 1 of 2 host workers; parallel slots were not measured and nothing here needs them. (3) The wait is a 20 us spin, then an event wait; the long tail (p99.9 0.4-1.7 ms, max 3-14 ms) is thread scheduling on the test machine, not the channel; a caller should treat about 15 ms as the ceiling and use the 2 s timeout only as the death signal. (4) A timeout or dead host leaves the slot claimed for good (by design, `OopCall`), so the latch to `HostLost` is the only exit. (5) Not measured: cold source buffers, the game running alongside, handler cost.
- Build and run: `pwsh run-bench.ps1 -OutDir <dir>` (this scratch copy uses a fixed Visual Studio 2022 path; the fork's `run.ps1` finds it through `vswhere`).

### 9.2 Status 2026-11-26: A4 built (plugin, client, gate), no game run

Branch `feature/oop-plugin-1126`, against Apex PR #158 (`loinyx/Sims3-ApexRadiance`, `feature/oop-plugin-host`,
`2d0907a6`). Both builds clean at `/W4 /WX`. No game run, no game files.

**Built.**

| Part | Where | What |
|---|---|---|
| Page core | `native/atlas/pagecore.h` | the P1 header, CRC-32, FNV, header check and DBPF walk moved out of `pagedlots.cpp` unchanged (the probe's self-check still passes: 29 checks), plus a RefPack decoder. One source for x86 and x64; `pagecore-hash.ts` hashes it (LF line ends) into `ATLAS_PAGECORE_HASH` for both builds |
| Protocol | `native/atlas/atlas_oop.h` | tag `ATLS`, protocol 1, ops 0-8: the seven of §4.3 plus `LiveIds` (7, the id snapshot upload, chunked by append) and `Drain` (8, the plugin's counters and key log lines; also the liveness ping). Fixed-width structs with size asserts |
| Plugin | `native/atlas-oop/plugin.cpp`, `build.cmd` | x64 `atlas-oop.dll`, one export `ApexOopPluginInit`. Handler only queues, looks up and copies; one thread of its own reads, checks and decodes. Read-only opens with full sharing. Paths accepted only under `\ts3native\lw\`, no `..`, file name equal to the lot and generation. Cache cap 256 MB, least recently used first. Every op but `Hello` / `Drain` is refused until a `Hello` with equal protocol, page format and page-core hash |
| Client | `native/atlas/oop.cpp` (in `atlas.asi`) | switch `[PagedLots] Oop=0` (default off) and `OopVerbose=0`. Gate D1-D7 on its own thread, which then is the one Atlas worker (verify submit and poll, drain once a second, 500 ms call timeout). States off / gate / armed / stood down / host lost |
| Probe wiring | `pagedlots.cpp`, 3 lines | after a page-out: `AtlasOopVerifySubmit` (no wait); `PageOk`: 3 = verify pending, 4 = bad, 5 = store not armed, so `drop` refuses and the lot stays live; `In`: -7 when the store is not armed. With `Oop=0` all three are no-ops |
| Checks | `native/atlas-oop/test/run.ps1 -ApexDir <PR #158 checkout>` | x64 unit checks; x86 round trip through Apex's own `features/oop_client.cpp` (in a test `ApexRadiance.asi` with stub config and log) and its own test host (`check.cpp` + `oop_host.cpp`) with the plugin loaded from `[oop] plugins` |

**Gate as built.** D1 waits up to 10 s for `ApexRadiance.asi` (ASI load order), needs the four exports and ABI major
1. D2 host ready within 60 s (G-657). D3 `ApexOop_Service('ATLS')`. D7 the 256 KB echo, compared. D4 `Hello`. D5
`ts3native.asi` loaded and exporting `ts3native_caps` (version >= 1; the real version range stays open, §11 item 1).
D6 waits up to 600 s for the script half's report through the new internal call `Atlas.Native::OopGate(int)`
(registered by `oop.cpp` on Steam 1.67 once the script host is up). Order D1, D2, D3, D7, D4, D5, D6: the channel is
proven before Hello rides on it.

**Results [measured, quiet machine, no game].**

- x64 unit: **PASS, 60 checks.** Page core (CRC vector, RefPack: overlapping copy, 4-literal block, end command with
  literals, refusals for too small, truncated, offset before the start, short stream; the test encoder's long copies
  round-trip), the export (another ABI major refused), `Hello` mismatch keeps every op closed, `Prepare` / `Status` /
  `Fetch` of a page with a 300 KB object list (2 fetches) and a RefPack script stream equal to what was written,
  bad pages by reason (flipped byte = length or crc, other game build = header, no files = open), refused paths
  (outside `lw`, other generation, `..`), `Verify` good and bad (census differs from the game's page-out), id
  pre-check hits after `LiveIds` replace and append, `Release` keeps the verify answer, `Forget` drops it, the rate
  limit (5 lines of one reason, the rest counted). Plugin worst call 43-63 us, worst job 3.6 ms (1 MB page read and
  CRC, cold).
- x86 to x64 round trip: **PASS, all 7 modes.** `full` (36 checks): gate D1-D7 pass, armed; verify good gives drop
  0, a flipped page gives 4, a page never submitted 3; `Prepare` + `Fetch` through `ApexOop_Call`, bytes compared in
  the 32-bit process: 145 KB page in 3 calls, 251-371 us; 1.1 MB page in 6 calls, 1.7-1.8 ms; then the host is
  killed: host lost within the next ping, drop 5, page-in refused, Save As refused (2), same-name save allowed (0),
  notice "Region streaming stopped ...". `off`: nothing starts, every call "no change". Stand-downs each with its line
  and notice: `noapex` D1, `noplugin` D3, `badhash` D4 (page core 0xDCAFB29C against 0x00000001), `nots3native` D5,
  `noscript` D6.
- `atlas.asi` loaded by `rundll32` (no game): `p1 self-check: PASS (29 checks)` and `atlas:oop start: ... Oop=0`.

**Log lines (light, per the 2026-11-26 rule).** Tags `atlas:oop` (client) and `atlas:oop-host` (plugin, drained
through the channel; the host has no log file). Always: `start: client 1, Oop=.. OopVerbose=.. (read back),
protocol, page format, page core, link stamp`; `D1 pass` .. `D7 pass` with what was found; `armed: service N`;
`[Atlas] stood down: Dn: <what is missing and what to do>`; `host lost: <ended | did not answer in time> during op
<op>`; `summary (<why>)` with calls, errors, busy, bytes, worst call us, verifies good / bad, refused drops /
page-ins / saves, and the plugin's calls, errors, jobs, bad, verified, bytes read, worst call / job us, cache MB /
pages, suppressed and dropped lines (at `OopStatus`, every 30 min while armed, at a host loss); `call <op> failed`;
`verify bad: lot gen: <reason>; the lot stays live`; `drop refused`, `page-in refused`, `save refused`. Plugin:
`atlas-oop plugin N loaded`, `hello: ... match | MISMATCH`, `prepare bad` / `verify bad` with the reason (and the
header check's own reason), `refused path`, `fault in op N`. Per page in steady state: counters only; `OopVerbose=1`
adds `verify good` and the plugin's `prepare good` / `verify good` with sizes and us. Identical lines: first 5 per key,
then counted (`suppressed` in the summary).

**Gaps** (at the first commit; items 1, 3, 5 and the save hook of 4 are closed in §9.3).

1. ~~Script half not written~~ (§9.3).
2. **Ids for the pre-check.** The object list record layout is not mapped, so the plugin cannot read a page's ids;
   it keeps the ids the game sends with `Verify` (this session only) and reports -1 otherwise. `pagedlots.cpp` sends
   none yet. Exactness stays with the sim-thread recheck (docs/016 §4).
3. ~~Gate before patches~~ (§9.3).
4. **Not wired:** `Prepare` / `Fetch` into the staged loader (A6). D7 failure and the 256 MB eviction are not forced
   by a test. D5 reads presence and the caps block, not a version range.
5. ~~Install step~~ (§9.3).
6. `apex/oop_plugin.h` is a vendored copy of PR #158's header (MIT); `run.ps1` refuses to run when it differs from
   the Apex checkout.

### 9.3 Status 2026-11-26 (second commit): `Oop=1` runnable in a game job, no game run

**Built.**

- **Script half** (`mods/atlas/src/Oop.cs`, hooks in `PagedLots.cs`). The D6 report `Native.OopGate(code, wait)` runs
  from the Instantiator's static constructor (script load; dropped when the native calls are not registered yet) and
  again at `World.OnWorldLoadStartedEventHandler` with `wait = 1`. Codes: 0 ts3fixes with `Ts3Fixes.SaveGates`,
  1 ts3fixes missing, 2 ts3fixes too old (no save gates). Types are found by name over the loaded assemblies, with no
  compile-time reference. Notices: an EA system notification (`StyledNotification`, `kSystemMessage`) once per session
  for the stand-down (with the D number and what is missing) and once for a host loss. They are checked at world load
  finished and every ~300 polls of the probe task. Save hook: the Atlas gate is added to `Ts3Fixes.SaveGates` (s3
  branch `feature/atlas-oop-1126`, called in ts3fixes' `OptionsModel.SaveGame` swap before the game saves). It calls
  `OopSaveOk(needsPageCopies)` with `needsPageCopies = !(forceUseSaveName && !forceSaveAs)` and on 2 refuses (returns
  false, notice, log line). Probe `drop`: on "verify pending" (3) it sleeps 10 ms in its task and retries, up to 60
  tries, then logs `p1: drop waited N tries for the store's verify, page check C` once.
- **Gate before patches.** `atlas.cpp` `DllMain` reads `[PagedLots] Oop`. At 1 it logs `patches: held until the region
  store gate passes ([PagedLots] Oop=1)` and skips `PhysicsRoot` / `World8192Install`. Both now sit in
  `AtlasPatchesApply()`, which runs once. With `Oop=0`, `DllMain` calls it as before (same order, same lines; read
  back by the self-check). `oop.cpp` calls it under a verdict lock right before the state goes to armed (`armed:
  service N, D1-D7 pass; world-size patches now`). There is one verdict only: the world load's `OopGate(code, 1)`
  waits up to 10 s, and with no verdict by then it forces a stand-down at the check in progress (`the dependency gate
  did not decide before the first world load (at Dn after 10 s)`). The worker's later verdict is then dropped, so
  patches never go in during or after a world load. `world8192.cpp` and `pagedlots.cpp` are unchanged by this step.
- **Install step** `tools/atlas-oop-install.ts --bin <Game\Bin> [--dll] [--toml] [--dry-run] [--uninstall]`, and
  `--self-check`. It copies `atlas-oop.dll` next to `ts3wrap.exe` (refuses without that), sets `[ui] restart_host =
  true` and adds `"atlas-oop.dll"` to a one-line `[oop] plugins`. Every other line, comment, order and line end stays.
  It writes a backup `<toml>.atlas-bak`, writes by rename and reads back. It refuses shapes it does not edit
  (multi-line array, dotted root keys, inline tables, more than 8 plugins). Apex keeps `[oop]` as it is when it saves
  its own settings (`apex_config.cpp`: "read only; a save keeps the table as it is").
- **Log appends** in `oop.cpp` are one `WriteFile` per line on an append-only handle (no interleaving with lines from
  other threads).
- **Game queue** on s3 branch `feature/atlas-oop-1126` (from `feature/atlas-p0-load-1126` for `extraAsi`):
  `tools/harness/queues/atlas-oop-1126.json` and repro `atlas-oop-probe-sv` (inspect, one P1 cycle on a small far lot,
  `Atlas.Native.OopStatus`, a Save As, clean). Bin state `apex-oop-atlas` in `tools/turbo-compat.ts` is apex-oop plus
  `atlas-oop.dll` from `game-copy/apex-oop-test`; `apexToml` sets `ui.restart_host` and `oop.plugins`. The dry run
  passes. It is not runnable until an Apex build of PR #158 is parked (`ApexRadiance.asi.pr158`, `ts3wrap.exe.pr158`)
  and a chain copies those and the plugin into `game-copy/apex-oop-test`.

**Results.** Unit PASS (60). Round trip PASS in 8 modes:
- full: 38 checks; patches applied exactly once, at arm; a second world-load wait returns at once.
- off, noapex, noplugin, badhash, nots3native, noscript.
- late (new): the world load waits 1.5 s with no script report. Forced stand-down at D6; the worker's own D6
  stand-down 4 s later is dropped; one stand-down line, no patches.

`rundll32` self-check with `Oop=0` and `Oop=1`: p1 PASS (29), the start line reads the switch back, and `Oop=1` logs the
held line and no patch lines. `atlas-oop-install.ts --self-check` PASS. AtlasMod.dll builds. s3: ts3fixes builds,
`turbo-compat.ts --self-check` OK, queue dry run OK.

**Log lines added.**
- Native: `patches: held ...`; `armed: ... world-size patches now`; `[Atlas] stood down: Dn: the dependency gate did
  not decide before the first world load ...`.
- Script half (through `Native.Log`): `atlas:oop script D6 ok|code N at script|world load`; `atlas:oop save gate added
  to ts3fixes` or `NOT added: <exception>`; `atlas:oop save refused (forceUseSaveName .., forceSaveAs ..)`;
  `p1: drop waited N tries ...`.

**Gaps left.**

1. **Object-list ids** (item 2 above). No real page exists on disk to map against (no `ts3native\lw` folder yet; the
   P1 queue has not run), and a static map of the record layout is over the 1 h limit. Next: after the P1 job leaves
   a page, dump its `0x4D1A5589` resource and map the record stride and id offset.
2. **Patch timing (inferred).** With `Oop=1` the world-size patches go in from the store worker after the script half
   reports (script load or the main menu), not in `DllMain`. Two things are not checked: when the game first reads the
   physics root value (`PhysicsRoot`), and whether any patched routing or paint-index code can run on another thread
   at that moment. The queue runs with all three switches off, so it proves the order only. Check both statically
   before a job turns them on with `Oop=1`.
3. **Apex build of PR #158** is not built or parked. The queue's note says how the chain gets the Bin state.
4. (Closed by §9.5: the save gate is a `SaveBracket` gate; ts3fixes is not needed for it.)
5. `Native.Log` (the script half's lines) is registered only with `Probe=1`. With `Oop=1 Probe=0` the script half's
   own lines are dropped; the native gate lines stay.

### 9.4 Status 2026-11-26 (third commit): rule-review fixes

- **Physics root with `Oop=1`:** at apply, a non-null physics world `[0x011CF490]` means the tree is built: `physics
  root: SKIP tree already built (physics world 0x...)`, not counted as installed. Lines `physics world [0x011CF490] =
  0x... at DllMain` and `patches: release of N installs; physics world ... at apply`, so one game run settles when the
  tree is built. Addresses verified with capstone on Steam 1.67: written at `0x687397` (made) and `0x686D94`
  (cleared), getter `0x686A90`.
- **Apply point:** the worker only reaches the verdict (`verdict: D1-D7 pass ...`). The sim thread arms in
  `OopGate(code, 1)` at world load start, under the verdict lock, only when the routing world `[0x011D9128]` (set
  `0x836222`, cleared `0x836268`, getter `0x836200`) and the world manager `[0x011ECBC4]` (set `0xC67883` / `0xC6D0CC`,
  cleared `0xC6B507` / `0xC7E281`) are both 0; else `stood down: D8: a world is already in memory before the patches
  (routing world 0x..., world manager 0x...)`. Both addresses verified with capstone. Whether the routing world or the
  world manager already exist at the main menu is not known: if one does, every `Oop=1` run stands down at D8, and the
  line says which.
- **Script load** reports only a pass; codes 1/2 only at world load. (0.3.21, docs/052 §4.2: script load reports the code, pass or refusal; only the world load start call waits and may arm.)
- **`OutBegin`** refuses with -7 when the store is not armed (`page-out refused: <state>`).
- **Worlds over 4096 m with Atlas stood down** (`World.GetTerrainExtents`): a notice that the world was made with Atlas
  and cannot run without it, and every save refused through the save gate; never "plays as without Atlas".
- **Patch registry** in `atlas.cpp`: `AtlasPatchRegister(name, fn)`, `AtlasPatchesApply()` (release, once),
  `AtlasPatchesRefuse(why)` (at every stand-down). `Oop=0` releases it in `DllMain`, so each install runs where it ran
  before; one line per install. On this branch it holds physics root and W8192; the other installers join at rebase.
- **Plugin:** Hello carries the page root (protocol 2); a page must be under it by name, and its final path
  (`GetFinalPathNameByHandleW`) must be the root's final path plus the same tail, so no junction below the root is
  followed (reason "path refused"). The page-core hash covers `pagecore.h` and `atlas_oop.h` (0x84FF2779). `Forget`
  with lot 0 erases every entry; the client sends it at world quit (`OopWorldQuit`, which also resets the verify
  slots); `erased` counter in the drain and the summary. Client counters are interlocked.
- **Install script:** `<toml>.atlas-install.json` records what the install changed; `--uninstall` reverts exactly
  that (a replaced dll comes back from `atlas-oop.dll.atlas-prev`); `.atlas-bak` only when absent; refuses quoted keys
  and table names, `[[ui]]` / `[[oop]]`, and multi-line arrays with `[` inside.
- **Results:** unit PASS (67, with a junction case), round trip PASS in 9 modes (new `worldup`: D8 stand-down, no
  patches; every stand-down refuses the registry once), install self-check PASS, `rundll32` self-check PASS.

### 9.5 Status 2026-11-26: on Atlas main 0.3.6 (SaveBracket v2)

The branch is one commit on main `a97e18b` (the three earlier commits squashed; the old tip stays as local branch
`oop-plugin-1126-pre-rebase`, `476d120`). Conflicts: `build.cmd` (one `cl` line, sources plus `oop.cpp`, the page-core
define), `atlas.ini` (`Oop` / `OopVerbose` after `SaveGuard` in `[PagedLots]`), `PagedLots.cs` (one set of load / quit
handlers, each call in its own try), `docs/index.md`.

- **Save gate:** `SaveBracket.RegisterGate("oop", 30, Oop.SaveGate)`, registered by the script half only when the store's
  calls answer (`Oop=1`; with `Oop=0` nothing is swapped for it). It compares `info.ID` with the loaded save
  (`LoadSaveManager.GetCurrentSaveGameInfo().ID`, without case and the `.sims3` ending): the same file goes on; another
  file or a first save asks `OopSaveOk(1)` and is refused with `SaveBracket.kRefuseCode` only after a host loss (EA's
  save-failed dialog plus our notice). A travel save returns the code after a host loss and the bracket logs
  `atlas:save travel-unrefusable gate=oop` (it cannot be refused). A stood-down world over 4096 m refuses every save the
  same way. Lines: `atlas:oop save gate oop order 30 live|NOT live: <why>`, `atlas:oop save refused (<kind>, ...)`.
- **D6** is now "the save gate is registered with both `SaveBracket` swaps live" (code 0), code 2 when a swap was
  refused (the D6 line carries `SaveBracket.Status()`). The ts3fixes `SaveGates` dependency is gone; ts3fixes stays
  as players have it.
- **Patch registry covers every installer on main:** physics root, W8192, rings, freeze, rebase (their boot threads,
  `AtlasStartBoot`) and loader A (`LoaderAInit`; until released `loadA` takes EA's path). `Oop=0`: `DllMain` releases at
  once, so the boot threads start where the starters started them (rings only in TS3W.exe, rebase not in rundll32, as
  before). `Oop=1`: the release runs on the sim thread at world load start and waits up to 10 s for each boot thread,
  so rings' and rebase's internal calls are in before the world loads. Freeze's managed swaps want its calls at tuning
  time: with `Oop=1` its first `Switch` call throws and freeze stays off (its documented fail-safe); `Freeze.BootLate`
  at world load start now runs after `Oop.Report(true)`, so it retries once the calls exist. Whether Mono lets that
  retry bind is not known [inferred off]. The P1 probe calls and the store client are not in the registry (paging asks
  the store's state on every page-out / page-in).
- **Start line:** `atlas 0.3.6 ... rebase=2 oop=1` (feature integer `g_verOop` 1). `ATLAS_VERSION` goes to 0.3.7 at the
  merge.
- **Results:** `rundll32` self-checks P1 30/30, W8192 212/212, rings 41/41, loader A 20/20, rebase 195/195; offline
  savebracket 17/17, freeze 440/440; store unit 67, round trip 9 modes; install self-check; world-pack, world-empty,
  world-stitch, world-regions, lot-census self-checks exit 0. Not run: the CAW dll checks (caw-b7, caw-run, caw-setup;
  no file of theirs changed). No game run.

### 9.6 Status 2026-11-26: Atlas main 0.3.9 (per-lot cache, rate limit, D8)

- **D8 replaced** (Atlas docs/039 §1.2 on `research/hard-stops-oop-1126` [verified]: the routing world `[0x011D9128]` is
  set by the routing service's Start in app init and stays set until exit, so the old D8 stood down on every `Oop=1`
  run). D8 now passes when this world load start is the first of the process: the script half (loaded before the main
  menu by its tuning) reports every world load start (`OopGate(code, 1)`) and every world quit (`OopWorldQuit`);
  start 1 with no quit = no world was in memory. The routing world and world manager are read and logged on the gate
  line only: `armed: service n, D1-D8 pass on the sim thread (world load start 1, world quits 0; routing world 0x...,
  world manager 0x...); patches now` or `stood down: D8: a world was loaded before this one (world load start n, world
  quits m; ...)`. Round trip: every mode runs with both record globals non-zero (fake memory as in the game), `full`
  arms, `worldup` reports a quit before the world load and stands down at D8. That the Instantiator runs before the
  first world load is [inferred] (tuning load at start); the first `Oop=1` job's start lines show it (docs/039 T1).
- **Per-lot cache (ops 4, 6):** after the drop of a lot whose page verified good (pagedlots.cpp `Imposter` op 1, both
  the P1 probe and loader A pass it) the worker sends `Release(lot, gen)`: the decoded bytes go, the verify answer
  and ids stay for the page-in. When the lot is live again (`Imposter` op 2 / 3, also on its lot-gone exits) and when
  a page verified bad it sends `Forget(lot, 0)`. Queue of 64 per worker pass, overflow counted (`queue full`, the
  entry then waits for world quit). Freeze holds no store pages: nothing to send there. Counters `lot releases`,
  `forgets`, `queue full` in the summary; world quit line: `world quit: the store's cache was cleared: P pages M MB
  before, P' after, erased E this world (lot releases R forgets F queue full Q)`.
- **Rate limits:** the plugin's `g_seen` keys are a closed set (hello, root, init, path, verbose, bad<reason>,
  fault<op>); `Forget` of every entry (world quit) clears it, and a 64-key cap counts any new key as suppressed. The
  client's 32 slots are cleared at world quit too.
- **Results:** store unit 70, round trip 9 modes (full 48 checks), savebracket 17, seedsims 53333, freeze 440,
  `rundll32` P1 30, W8192 212, loader A 20, rings 41, rebase 195. No game run.

## 10. Claims

| # | Claim | Tag | Check |
|---|---|---|---|
| V-025-1 | `ts3wrap.exe` is 64-bit, one per game pid, started by the Apex ASI with `[ui] restart_host`, holds query and synchronize rights only, exits after one relaunch decision | verified (fork source) | - |
| V-025-2 | The helper channel: one section, 8 slots x 256 KB, 2 MB view in the game, two host workers, 2 s timeout, fixed service table of 3 | verified (fork `77c39812`) | - |
| V-025-3 | The channel is not on Apex's default branch and has no upstream PR | verified (GitHub, 2026-11-26) | - |
| V-025-4 | Round trip 6-14 us | measured (s3 handoff, docs/305); A0 re-run: 16.6 us median for a 116 KB page in one call (§9.1) | - |
| I-025-1 | The store removes 1-30 MB from the game, up to about 55 in a dense burst | inferred | probe memory lines with and without a queue; A6 |
| I-025-2 | 30-60 us per ordinary page, 0.3-0.5 ms per 1 MB page, 2-3.5 GB/s | measured better by A0 (§9.1): 17 us, 0.12 ms, 9-10 GB/s on an echo with warm caches; handler cost not included | A4 with the real service |
| I-025-3 | No large region owner is movable by a store: all are pointer-read or already out | inferred from 012, 015, 021, s3 215, 305 | IP-M (docs/021) for the imposter share |
| I-025-4 | A same-name save after a host loss loses nothing | inferred from the verify-before-destroy order | A7 save matrix rows |
| I-025-5 | The plugin host is about 120 lines plus header and test | inferred | A3 |
| I-025-6 | An unsigned plugin DLL loaded by `ts3wrap.exe` is not flagged on the test machine | inferred | A3 job |

## 11. Open

1. How Atlas reads the versions of `ts3native.asi` and `ts3fixes` (D5, D6): an export, the version resource or
   the log read-back the s3 harness uses. To settle with s3 before A4.
2. The hook site that refuses a save, and the wording and place of the in-game notices (script half; main menu
   and in play).
3. A host restart inside the session after a loss. The store is a cache, so a new host could take over; it needs
   Apex's client to drop its latch and start the host again. Not in v1; worth asking Apex once PR-B is in.
4. Whether `Prepare` should also list resource keys for the `AsyncLoader` prefetch in one answer (docs/023 §2.1).
5. Paint tiles and window-slide resources through the same service (§1): designs of their own, after docs/015's
   pager and docs/022 RB-0.
6. For Rodney: the host is off by default in Apex and becomes mandatory for Atlas. Is the install step allowed to
   turn it on, or does the player do it after the notice?
