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

| Op | In | Out | Notes |
|---|---|---|---|
| 0 `Hello` | versions, page-core hash, page folder path, played key | the host's versions | first call; a mismatch ends in a stand-down (§6.1) |
| 1 `Prepare` | up to N lot ids with generation, in time-to-view order; live id snapshot (chunked) | accepted count | one-way in effect; the host reads, checks, decodes and keeps each lot ready. Cache cap 256 MB, least recently used first (64-bit memory; the file cache holds the rest) |
| 2 `Status` | lot id | not ready / ready with the sizes of the three buffers, resource key count, id hits / bad page with a reason | the scheduler polls from the worker |
| 3 `Fetch` | lot id, buffer number, offset | up to 256 KB | the answer is copied straight into the loader's memory buffer for that lot (W1's output); no staging copy |
| 4 `Release` | lot id | - | after attach (A5) or on cancel |
| 5 `Verify` | lot id, generation, path of the new page files | good with CRC and counts / bad with a reason | the host opens the files read-only with full sharing (read, write, delete), reads, closes, runs the page-core checks and compares object count and ids with the list the game sends |
| 6 `Forget` | lot id, generation | - | drops cached copies of an old generation |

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
| D2 | Restart host on and ready: `ApexOop_HostState()` = ready within 10 s of the first check | `atlas.asi` | `[ui] restart_host` off, `ts3wrap.exe` missing or blocked, host never answered |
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
