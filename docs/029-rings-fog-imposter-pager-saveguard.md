# 029. Rings build: fog from the ring sizes, imposter pager, paged-lot save guard (2026-11-26)

Build of docs/021 §10 packages RG-F (fog), IP-1 (imposter pager) and IP-2 (keep-imposter rule) plus the save gate
for P1 and loader A. Code: `native/atlas/rings.cpp` (in `atlas.asi`, version `0.2.2-rings`), the two P1 hooks in
`native/atlas/pagedlots.cpp`, script half `mods/atlas/src/Rings.cs` (build tag `rings-2`) and three lines in
`PagedLots.cs`. Every switch off by default, Steam 1.67 only. Built, self-checked offline; **no game run**.

Tags: **[verified]** read in this pass with capstone on the Steam 1.67 `TS3W.exe` copy; **[verified 021]** from
docs/021, not re-read; **[inferred]**.

## 1. Switches

| Switch | What it does | Hook |
|---|---|---|
| `[Rings] Fog=1` | writes EA's fog distance inputs on the sky object each time they differ from ours: start `(D1Rings - 1) x SquareM`, end `D1Rings x SquareM` (1536 / 2048 m at the defaults); restores EA's values at world quit and when the switch is set back to 0 in `atlas.ini` during play (re-read every 200 sim ticks) | none (data writes from the sim-thread tick) |
| `[Rings] ImposterPager=1` | veto at the entry of the imposter show path for lots whose 512 m square is D0, only when the caller is `LotRenderer_Update` (return address `0xAEB35F`; the other callers `0xADA542`, `0xAE60F8`, `0xAE6356`, `0xAEA5DB` always take EA's path, and the next frame's update frees a D0 imposter one of them showed); a shown imposter is freed with EA's `0xAD9C00`; the veto lifts when the square comes back within `D1Rings` and EA shows it again | entry jump at `0xAD9F80` (6 bytes) |
| `[PagedLots] SaveGuard=1` | (a) `World.RegenImposter` of a paged lot is blocked and owed, the script half runs it after page-in; (b) a normal save is refused while a block is set (P1 damaged, P1 page-out cycle open, loader A, harness test, paged-lot list full), code `4281420`, and the script half shows a notification (reason, "your last save is intact"); blocks belong to one world: cleared at world load and world quit; before an allowed save runs the veto set is lifted (every imposter back to EA) and the script clears the clouds when the save flag rises; a travel save cannot be refused, it runs and is logged; (c) during any save a paged lot's `lot+0xBA` is held at 0 and put back after | entry jumps at `0xAC3680` (10 bytes) and `0x742A50` (6 bytes) |
| `[Rings] EdgeClouds=1`, `MaxClouds=48` | script half only: Island Paradise's hidden-island cloud effect (first name of `UnchartedIslandMarker.kEffectNames`, about 100 m; docs/028) at up to `MaxClouds` points along the D1 / D0 border around the camera's square, inside the world bounds (`WM+0xB4..+0xC0`); rebuilt when the camera changes square; cleared outside live mode, in map view, during saves and travel, at world quit and on switch-off. No `World_SetUnchartedLot` (radius never shrinks, discovery hands the lot over). Without Island Paradise: one SKIP line, nothing placed | none |
| `[Rings] SquareM=512`, `D1Rings=4`, `Verbose=0` | ring geometry (docs/019 §T.1); verbose = a set line per pager update and a fog read-back per minute | - |

Pager viewer points (script half, every 30 sim ticks): camera target, every Sim of the active household, the
selected Sim, every Sim with no household or no description (unknown scope counts as household). Exempt lots: the
active lot, every lot the household owns (home and `RealEstateManager` property), and for each of those Sims its
current lot, home lot, the lot of its head interaction's target and the lot its current route ends on; a Sim whose
lots cannot be read lifts the whole update (nothing vetoed). Natively also any lot with `lot+0xC1` set, EA's build running
(`imposter+0x15`) or a rebuild pending (`+0x24`). No active household = no viewer = nothing vetoed. Lifted (empty
set, EA shows everything) outside live mode, in map view, during a save, during travel, at world quit, on switch-off.
A fault turns a feature off for the session: a later `atlas.ini` re-read never turns it back on.

## 2. Offsets verified in this pass

| Item | Site | Finding | Tag |
|---|---|---|---|
| Fog config store | `0xC12E66..0xC12E85` in `0xC128C0` | `FogDistances (a, b, c, d)` becomes `sky+0x840 = (a, c, a, a)` (near start, end) and `sky+0x850 = (b, d, b, b)` (far); `FogCurveModifier` broadcast to `+0x860` and `+0x870` | [verified] |
| Fog per-frame read | `0xC1335F`, `0xC13386`, `0xC13378`, `0xC1339A` in `0xC13310` | near = `minps(weather +0x790, +0x840)`, `lerp(near, +0x850, t)`; curves from `+0x860` / `+0x870` with `maxps`; switch `sky+0x982` | [verified] |
| Sky pointer | `0xC6D825` `mov ecx, [esi+0x64]` | `WorldManager+0x64` | [verified] |
| Per-frame show call | `0xAEB35A` `E8 21 EC FE FF`, return site `0xAEB35F` `5F` (pop edi) | the only caller the pager vetoes (`LotRenderer_Update`); both are shape checks | [verified with capstone] |
| FogParams | `sky+0x7A0` | written in `0xC13310` (`0xC13526..0xC13639`); decode used for the read-back: range = -1 / p0, end = p1 x range | [verified writes; formula verified 021] |
| Show path entry | `0xAD9F80` `83 EC 44 56 8B F1` | thiscall (ecx = imposter = `LotRenderer+0x370`), no stack args, plain `ret`; lot id at `+0x30/+0x34`; when `+0x08` is set it only re-attaches (`0xAD9B60`) | [verified] |
| Who calls show | `0xAEB35A` in `LotRenderer_Update` | every frame for mask 0 (`+0x2C`) and no detailed view (`+0x1E`), gated by `0x7E94E0`; also `0xADA542`, `0xAE60F8`, `0xAE6356`, `0xAEA5DB` | [verified] |
| Free | `0xAD9C00` | for `+0x08`, `+0x0C`, `+0x10`: scene remove (`0x6E84C0`), null the field, release (vtable `+4`); does not touch `+0x14` | [verified] |
| Imposter bind | `0xAD97C0` | `+0x28` renderer, `+0x2C` = renderer`+0x18`, `+0x30/+0x34` lot id | [verified]; `+0x2C` is the lot [inferred from `lot+0x424/+0x425` uses, checked at run time by the lot vtable] |
| RegenImposter | `0xAC3680` `56 8B F1 83 BE 64 03 00 00 00` | thiscall(lot), sets `lot+0xBA` and eight other dirty bytes; only caller `0x784F74` (the `World_RegenImposter` script call) | [verified] |
| Save entry | `0x742A50` `56 E8 5A 68 02 00` | cdecl(handle, isTravelSave, isTraveling) returns the error code; only reference the script call slot `0x11601E0`; `0x742A95` (ts3native `SaveGameHook` call site) is untouched | [verified] |
| Branches into replaced bytes | +-8 KB around the three entries | none (raw scan of `E8`, `E9`, `Jcc`) | [verified] |

## 3. Conflicts

- **sims3-modernization:** `node tools/hook-sites.ts --check` passes; none of `0xAD9F80`, `0xAD9C00`, `0xAEB2E0`,
  `0xAC3680`, `0x742A50`, `0xC128C0`, `0xC13310` is named in ts3native or in docs/68. ts3native owns the call site
  `0x742A95` inside the save entry; our jump sits 0x45 bytes before it and the original body still reaches it.
  ts3fixes `seasonimposter` patches managed `World.RegenImposter` and queues its calls; its own call then reaches
  `0xAC3680` and is blocked only while the lot is paged (owed, run after page-in). [verified]
- **S3SS / S3PP:** no docs/68 entry in `0x742A00-0x742AFF`, `0xAC3600-0xAC37FF`, `0xAD9000-0xAEC000`,
  `0xC10000-0xC18000` [verified by grep]. A foreign patch on an entry shows as `shape-mismatch` and that switch
  stays off.
- **Apex:** only a developer-mode profiler read of `0xAEB2E0` (s3 `docs/data/apex-hooks.csv`). Fog: Apex's renderer
  draws the frame on the bridge; we set EA's inputs and log `apex=present|absent` and EA's computed `FogParams`.
- **Loader A (`feature/loader-a-1126`):** it releases parked proxies when a save starts (no refusal). The shared
  helper here is `AtlasSaveBlock(int source, const char* why)` (source 2 = `loadA`; NULL clears) plus
  `AtlasPagedLot(id, lot, on)`. Loader A should call `AtlasSaveBlock(2, ...)` while a release cannot be hurried and
  `AtlasPagedLot` around its own drop / page-in. Not wired here (that branch is uncommitted work).
- docs/025 A7 plans a refuse-save hook for the region store: it should use the same helper, not a second hook.

## 4. Log (atlas.log)

| Line | When |
|---|---|
| `atlas:rings start version 1 Fog=.. ImposterPager=.. SaveGuard=.. Verbose=.. SquareM=.. D1Rings=.. fog S-E m shape N/M self-check PASS: fog on, pager on, saveguard on` | start (or `: off`, `: SKIP <why>`) |
| `atlas:rings self-check PASS (39 checks, 0 failed)` | start, and `rundll32 atlas.asi,AtlasSelfCheckRings` |
| `atlas:rings icalls 19 registered`, `atlas:rings script ready (rings-2) live=N` | script host up, world loaded |
| `atlas:fog apex=present|absent ...` | start with Fog on |
| `atlas:fog apply why=first|config-reread sky=.. near a-b far c-d -> S-E` | each write |
| `atlas:fog readback sky=.. FogParams start=.. end=.. want=S-E match|differs (...)` | 30 ticks after a write, on every `Atlas.Rings.Status`; verbose every 3600 ticks |
| `atlas:fog restore why=world-quit|switch-off ...`, `atlas:fog restore-skip why=.. ...` | restore |
| `atlas:imp veto lot=0x.. why=D0 ring>4`, `atlas:imp reshow lot=0x.. why=left-D0|<lift>` | set change per lot |
| `atlas:imp drop lot=0x.. imposter freed (D0)`, `atlas:imp shown lot=0x.. EA show path runs again (left D0)` | main thread, per lot |
| `atlas:imp set why=ok|not-live|map-view|no-household|save|world-quit|switch-off|travel d0=N [+a -r] viewers=V` | lift reason change, or a set change |
| `atlas:saveguard block src=.. set why=..|cleared`, `paged lot=0x.. on|off` | block / paged changes (only while SaveGuard is live, or verbose) |
| `atlas:saveguard notify src=N shown` | the script half showed the refused-save notification |
| `atlas:saveguard FAULT step=paged-list lot=0x.. list full (16)` | 17th paged lot: block `paged-list-full` set |
| `atlas:clouds left-at-save n=..` | a save ran while the script still held cloud effects (finding) |
| `atlas:rings ini-set <switch>=0|1 written|FAILED` | harness switch-off step (`Atlas.Rings.IniSet`) |
| `atlas:saveguard refuse src=.. why=.. code=4281420 ...`, `allow travel=.. paged=.. dirty-held=.. result=..`, `travel-unrefusable ...`, `dirty-held lot=0x..`, `regen-blocked lot=0x..`, `regen-owed lot=0x..` | per save / regen |
| `atlas:clouds effect=<name>` or `atlas:clouds SKIP no effect name ...`, `atlas:clouds placed n=.. square=x,z cap=..`, `atlas:clouds cleared n=.. why=..`, `atlas:clouds switch EdgeClouds=..` | first update, each placement, each clear |
| `atlas:rings summary tag=periodic|world-quit|status ...` | every 5 min, world quit, `Atlas.Rings.Status` |
| `atlas:<area> FAULT step=..`, `atlas:rings shape-mismatch switch=.. site=..` | errors (always logged) |

Per-kind lines are rate-limited (first 20, then `quiet=` in the summary); nothing is logged per frame.

## 5. Self-check (offline, 39 checks)

Fog vectors and FogParams decode; square floor and Chebyshev ring (ring 4 D1, ring 5 D0, negative side, exempt, a
second nearer viewer, no viewer, full viewer list); id set add / duplicate / delete with backward shift after growth;
veto on a fake imposter and lot (not D0, D0 shown = freed once and remembered, build running, rebuild pending, active
lot, left D0 = shown once, pager off); save guard with a fake save (no block runs, block refuses a normal save, travel
save runs, paged dirty lot held at 0 during the save and put back, RegenImposter blocked while paged and owed after
page-in, not paged runs, the refusal source read once, the veto set lifted before an allowed save, a full paged list blocks and refuses, world start clears blocks / list / refusal); hook write on a buffer (jmp rel32, no-ops, no second match); rate limit (20 then counted).
Result: PASS 39 / 39; P1 29 / 29 and W8192 210 / 210 unchanged.

Not covered offline: the EdgeClouds border placement (C#, no self-check; the `placed n=` line and screenshots check it), the return-address filter (`ImpStub` compares `[esp]` with `0xAEB35F`; the return site `5F` pop edi is a shape check, verified with capstone), the exemption walk (C#), the Mono internal-call ABI (positions passed as whole metres to avoid float args), the three
jumps in the real image, EA's dialog after a refused save, what Apex draws.

## 6. Claims

| Id | Claim | Tag | Check |
|---|---|---|---|
| C-029-1 | Writing `sky+0x840..+0x85F` changes `FogParams` on the next frame | verified statically | queue: `atlas:fog readback ... match` at the far camera |
| C-029-2 | Returning at the entry of `0xAD9F80` for a lot leaves it without an imposter and EA's next call shows it again | inferred | queue: veto, drop and shown lines, screenshots |
| C-029-3 | `0xAD9C00` from the show-path context is safe (same thread, same state EA calls it in from `0xADA1C8`) | inferred | queue: no FAULT, no crash over the pan |
| C-029-4 | A refused save shows EA's error dialog and leaves the save file alone | inferred (s3 docs/353 rule 3) | queue: refuse line, file time unchanged, reload of the earlier save |
| C-029-5 | `lot+0xBA` held at 0 makes a save copy the stored imposter of a paged lot | verified 021 (`0xAD9730`) | queue: dirty-held line when it applies |
| C-029-6 | Bridge draws EA's fog | unknown | screenshots, Apex's call |

## 7. Test

Queue `atlas-rings-fog-1126` on the sims3-modernization branch `feature/atlas-rings-fog-1126` (needs
`extraAsi` from `feature/atlas-p0-load-1126`), dry-run only. Not run. It also reloads the save made with a paged lot
(imposters back, no leftover effects) and writes the three `[Rings]` switches off at runtime (fog restored, veto
lifted, clouds cleared).
