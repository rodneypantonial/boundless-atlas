# 028. EA hide and fog mechanisms: Island Paradise hidden islands and the rest (2026-11-26)

Rodney's question: does The Sims 3 already have a fog-of-war or hide mechanism (Island Paradise hidden islands)
that Atlas can reuse for far regions instead of the ring fog of docs/021 §7 and the imposter pager veto at
`0xAD9F80` (docs/021 §2, docs/019 rings D0-D3)?

Static only: Ghidra headless decompiles of our Steam 1.67 `TS3W.exe` copy (s3 `tools/ghidra/DecompileTo.java`,
`XrefsTo.java`, `ScalarRefs.java`) and the decompiled script assemblies under s3 `game-copy/decompiled/`. No game
run, no code. No EA bytes or decompiled code are quoted. EA 1.69 not checked. File:line refer to the s3
decompile (local only, not in git).

Tags: **[verified]** = read in the disassembly or decompiled code in this pass; **[verified 021]** = verified in
that doc; **[inferred]**; **[community]** = player knowledge, not checked here. "s3" = sims3-modernization.

## 0. Verdict

- **There is no EA fog of war for terrain or regions.** Island Paradise hidden ("uncharted") islands are a
  per-lot trick: a placed marker object plays a cloud visual effect over the island, pushes the camera away, and
  script filters drop the lot from the map view and from lot lists. The island's terrain, lot geometry and
  imposter stay loaded and drawn; nothing is freed [verified, §1].
- **Nothing EA has frees memory or hides a terrain area.** The other mechanisms (lot visibility, display level,
  imposter mode, fog of exploration, fog markers) only change drawing, and each works on one lot, one room or the
  whole world, never on a square of terrain [verified, §2].
- **Fit:** the ring fog of docs/021 §7 and the imposter pager at `0xAD9F80` stay. Two EA pieces can complement
  them: the uncharted-lot camera repulsion (`World_SetUnchartedLot`) as a soft per-lot camera guard, and the
  map-view filter pattern for far lots. The cloud effect itself is Island Paradise content and does not scale to
  rings [§3].

## 1. Island Paradise hidden islands

### 1.1 Script side

All in `Sims3GameplaySystems`, class `UnchartedIslandMarker` (`Sims3.Gameplay.Objects.Island/UnchartedIslandMarker.cs`).

| Piece | Where | What it does | Tag |
|---|---|---|---|
| Marker object | world-builder object placed on the island lot; data `EffectName`, `DiscoveryType` (export `:828`, world-builder data `:844-859`) | one per hidden lot; the lot counts as uncharted while it holds a marker or is in the discovered list (`IsUnchartedIsland`, `:502`) | [verified] |
| Cloud effect | `CreateEffect` `:579` | `VisualEffect.Create(mEffectName)` at the marker position, started; effect names and radii are tunables (`kEffectNames` "List of fog effect names", `kEffectRadiuses`, `:217-223`); radius 100 m when the name is not in the list | [verified] |
| Marker model | `SetModelVisibility` `:816` | the marker's own model is opacity 0 in live mode, 1 in build/buy | [verified] |
| Camera repulsion | `EnableCameraRepulsion` `:731` / `DisableCameraRepulsion` `:741` | `World.SetUnchartedLot(lotId, radius)` on start and after build/buy; radius 0 on discovery, build/buy entry, destroy; skipped in edit-in-game and on the world lot | [verified] |
| Discovery | `Discover` `:661`, `:672` | gives the lot to the household (private lot or free venue), focuses the camera on the lot (`PullCameraToMarker` `:655`), adds (lot id, type) to `sDiscoveredLots`, sends event `kDiscoveredUnchartedIsland`, fades the effect out over alarms (`FadeDestroy` `:606`) and destroys the marker | [verified] |
| Triggers | `DiscoverByType` / `DiscoverLot` from lifeguard rescues, resort stars, map fragments, message in a bottle, scuba caves, mermaids, Explorer's Reward alarm; cheat `discoverAllUnchartedIslands` (`Core/Commands.cs:349`) | gameplay only | [verified] |
| Map view | `GameEntryMaptagManager.cs:330` | no map tag for an uncharted lot that is not discovered, unless the map-tag filter `ShowHiddenIslands` (`UI/Sims3.UI.GameEntry/MaptagTypes.cs:45`) is set or edit-in-game is on | [verified] |
| Lot lists | `LotManager.AllLotsWithoutCommonExceptions` (`Core/LotManager.cs:384`); also `Jetpack.cs:1887`, `CarUFO.cs:995`, `RealEstateManager.cs:899`, `MovingDialog.cs:80`, `RealEstateModel.cs:177`, `FishHere.cs:690` | uncharted lots are left out of the lot lists used for "go somewhere" choices, real estate and moving | [verified] |

No call in the class touches terrain, the lot's other objects, lot visibility or the imposter [verified]. That a
hidden island looks like a cloud bank in game is [community]; which effect names the EP10 tuning lists was not
read (open Q1).

### 1.2 Native side

| Piece | Address | What it does | Tag |
|---|---|---|---|
| `IC_World_SetUnchartedLot` | `0x788140` | finds the lot by id (`ObjectById 0xC62D40`), calls `0xAB1CA0` | [verified] |
| Lot setter | `0xAB1CA0` (only caller the IC) | writes the radius to `lot+0x4B8`; raises the global maximum `0x11EB4A8` when the new radius is larger. Nothing lowers the maximum, so it stays at the largest radius ever set in the session | [verified] |
| Maximum getter | `0xAB1C90` (callers `0x66E400`, `0x976FC0`) | returns `0x11EB4A8` | [verified] |
| Nearest uncharted lot | `0xC68ED0(x, z, maxRadius)` (callers `0x66E400`, `0x976FC0`) | walks the lot hash cells (`0xC688A0`) around a point and returns the closest lot with `+0x4B8` non-zero whose footprint grown by the radius holds the point | [verified] |
| Camera | main camera controller update `0x976FC0` (s3 docs/107, docs/94) at `0x978B0D` | asks `0xC68ED0` for the camera target; with a hit, takes the lot centre and radius and adjusts the camera from them | [verified call and inputs]; "pushes the camera out of the radius" [inferred from the managed name] |
| Swimming points | `World_GetNearestSwimmingPoint` IC `0x789660` -> `0x788630` -> `0x829540` -> `0x66E400` | the "Routing/lots" pass only takes lots with `+0x4B8 <= 0`, and the first pass uses the nearest uncharted lot; Sims are not sent to swim at a hidden island | [verified filter]; purpose [inferred] |

Per frame: one hash-cell walk around the camera target in the camera update, bounded by the global maximum
radius [verified]. Once: the radius write. Threads: the IC runs on the sim thread (s3 `docs/data/ic-safety.csv`
verdict PROXY queued), the camera reads on the main thread; the field is a plain float [inferred benign].

**What is hidden:** the island is covered by a particle effect and the camera is kept off it. Terrain, lot
geometry, lot objects, the imposter and routing (boats can still reach the lot, `KrakenManager.cs:251` handles
boats near uncharted lots) all stay [verified for the script and the `+0x4B8` readers listed]. Memory: nothing is
freed; the marker adds one effect [verified].

## 2. Other EA hide and fog mechanisms

| Mechanism | Entry | What it does | Per frame / once | Memory | Arbitrary lots at runtime | Tag |
|---|---|---|---|---|---|---|
| Lot visibility | `IC_World_LotSetVisibilityImpl 0x786390` -> `0xAB7160`; `LotUpdateVisibility 0x7863D0` -> `0xAB71F0`; script `Lot.SetVisibility` (`Core/Lot.cs:4981`), used by shells, shell doors and the debug terrain pie `DEBUG_LotVisibilityOff/On` (`Core/Terrain.cs:3094`, `:3119`) | posts lot message `0x8D0DB93C` (`0x0C579B72` for update) to the lot renderer; handler `0xAE97C0`: with `bOutside` it updates lot-flag bit 1 (`lot_LotFlags_UpdateFlags 0x6FAB50`), else it stores the flag at `LotRenderer+0x20` and reruns the per-level visibility pass `0xAE1B80` | once per call | none freed | yes, any lot id from script | [verified] |
| Does it hide the imposter? | `LotRenderer_Update 0xAEB2E0`, imposter show `0xAD9F80` | neither reads `LotRenderer+0x20`; the flag gates floor levels of the detailed lot view only | - | - | - | [verified reads]; effect on screen [inferred] |
| Display level | `World_LotSetDisplayLevelImpl 0x786350`, `LotChangeDisplayLevel 0x786320` | which floor is cut away (walls / floors view) | once | none | yes | [verified names; not traced] |
| Imposter mode | `IC_World_SetImposterMode 0x784F10` -> `0xC5FB10` writes `WM+0xD8`; script use: `EventLotMarker.cs:766`, `SeasonalLotMarker.cs:1012` after `RegenImposter` | with `WM+0xD8` set, the lot scorer deactivates every lot except one (docs/021 §1) | read each streaming pass | detailed views torn down, imposters stay | global switch, not per lot | [verified; effect verified 021] |
| Fog of exploration | `IC_World_FogOfExplorationSetFadeTime 0x787560` -> `0xAE0B40` writes fade time `0x11EB628` (read by `0xAEA240`, lot renderer); rooms marked by `World_SetRoomMarkerSeed 0x78D6E0` with `RoomMarkerTypes.FogOfExploration` (`TombRoomManager.cs:617`, `SlidingBookcase.cs:518`) | blacks out unexplored rooms of a lot (World Adventures tombs) and fades them in | per frame fade in the lot renderer | none | rooms inside a lot only | [verified calls]; look [community] |
| Fog area (regional fog) | `IC_World_ObjectSetFogAreaEffect 0x78ED10`, object `FogMarker` (`Objects.Environment/FogMarker.cs:139`), message `0x099B63B3` (consumers `0x703CB0`, `0x703510`) | per-marker near/far planes and influence radii, blended into the distance fog by camera distance and time of day | per frame in the fog compute | none | yes, by placing a marker object | [verified 021 §7 and here] |
| Map-view tags | `GameEntryMaptagManager` | script filter per lot (see §1.1) | per map refresh | none | yes, managed only | [verified] |
| Build-mode "hidden" edit | `World.eEditTypeHandTool.kEditTypeHidden` (`SimIFace/World.cs:536`, `LotManager.cs:1988`) | hand-tool edit result for objects, not lots | - | - | - | [verified]; not a lot flag |
| Object hidden flags | `World_ObjectSetHiddenFlags 0x78D360` (s3 docs/76) | per object model and footprint | once | none | per object | [verified 76] |

Not found: a CAW or world-file "hidden lot" flag, a terrain-hidden region, a map-view fog layer, and region hiding
for Into the Future, University or Supernatural. The search covered the script DLLs (`Hidden`, `Visib`,
`Discover`, `Fog`, `Uncharted`) and every `World_*` internal call with those words in s3
`game-copy/analysis/internal-calls-map.csv` [verified absence in those sources only; EP worlds' own data not
read].

## 3. Fit for Atlas

| Atlas piece | EA piece | Verdict |
|---|---|---|
| D0 ring fog (docs/021 §7, sky `[[0x11ECBC4]+0x64]`, `0xC13310`) | none that covers terrain | **Keep ours.** The IP cloud is a particle effect per lot (about 100 m) from EP10 content; 56 D1 squares or a whole D0 band would need hundreds of effects, all drawn per frame, and Atlas would need Island Paradise installed [inferred]. |
| D0 imposter pager (veto at `0xAD9F80`) | none that frees or skips imposters | **Keep ours.** Uncharted islands keep their imposter; lot visibility does not reach the imposter path; imposter mode is global [verified]. |
| Camera-jump rule (docs/019 §T.5) and camera clamp (docs/021) | `World_SetUnchartedLot` radius on lots of not-yet-paged squares | **Possible complement.** One IC call per lot from script or atlas.asi; the camera then avoids those lots without a hook. Limits: per lot, not per square; the global maximum never shrinks, so one large radius widens the per-frame search for the rest of the session; it also changes swimming-point choice near those lots [verified mechanics; use inferred]. Needs a probe before use. |
| Far lots in map view | the `GameEntryMaptagManager` filter pattern | **Pattern only.** Atlas can hide or restyle map tags of far lots with the same managed filter; placing real `UnchartedIslandMarker` objects is not advised: it makes discovery give the lot away and drops lots from `AllLotsWithoutCommonExceptions` and real estate lists [verified side effects]. |
| Regional fog | `FogMarker` | Already in docs/021 §7; a marker thickens fog when the camera comes near it, which is the wrong direction for far rings [inferred]. |

Household rule: none of these touch Sims; a camera repulsion lot must never be the household's lot or a lot a
household Sim is on (docs/019 never puts those in D0) [inferred].

## 4. Claims

| Id | Claim | Tag | Check |
|---|---|---|---|
| C-028-1 | IP hidden islands = marker VFX + `SetUnchartedLot` camera repulsion + script filters; no terrain, geometry or imposter hide | verified (script `UnchartedIslandMarker.cs`, `0x788140`, `0xAB1CA0`) | in game: island imposter visible with the effect turned off |
| C-028-2 | `lot+0x4B8` readers are `0xC68ED0`, `0x66E400`, `0x976FC0`; global max `0x11EB4A8` only grows | verified (constant scan + xrefs; other classes share offset `0x4B8`) | - |
| C-028-3 | `LotSetVisibility` does not hide the imposter | verified for `0xAEB2E0`, `0xAD9F80` not reading `LotRenderer+0x20` | in game: debug "lot visibility off" on an inactive lot |
| C-028-4 | camera repulsion pushes the camera out of the radius | inferred | probe: set a radius on a far lot, fly the camera |
| C-028-5 | no EA region / terrain fog of war exists | verified absence in script and IC tables only | EP world data not read |

## 5. Open questions

1. Q1: the `kEffectNames` / `kEffectRadiuses` tuning values (EP10 tuning XML) and the effect's draw cost.
2. Q2: the exact camera response in `0x976FC0` after the uncharted hit (push, clamp or block).
3. Q3: the `+0x4B8` write in `0xAC19F0` (lot init or load) was seen in the scan and not read.
