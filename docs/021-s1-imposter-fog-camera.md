# 021. S1: lot imposter display path and cost, map view, EA distance fog, camera clamp (2026-11-26)

Step S1 of docs/019 §7 and the static half of RG-F. Static only: Ghidra decompiles and capstone reads of our
Steam 1.67 `TS3W.exe` copy, the decompiled script assemblies, `GraphicsRules.sgr`, and the resource indexes of
three EA worlds and three saves in `game-copy/`. No game run, no code. No EA bytes or decompiled code are quoted.
EA 1.69 not checked.

Tags: **[verified]** = read in the disassembly or decompiled code in this pass; **[verified NNN]** = verified in
that doc, not re-read; **[measured]** = counted from package indexes (offline); **[inferred]**. "s3" =
sims3-modernization.

## 0. Verdict

- **S1 holds.** An inactive lot draws its **stored** imposter, and the show path reads only the lot id and the
  resource system. It never touches the lot's object list [verified, §2]. A paged-out lot (docs/016) keeps its
  imposter on screen as long as the lot renderer lives and nothing asks for a rebuild.
- **The D1 ring works with EA's own code.** What changes for a paged lot: the trees and large objects EA leaves in
  the scene for inactive lots are gone with the objects (§3). Two events would re-render the imposter from an
  empty lot and must be blocked for paged lots: `World.RegenImposter` and the dirty flag `lot+0xBA` (§3).
- **Cost of one shown imposter: 0.33-0.41 MB mean** of resource bytes (median 0.25-0.31, 90th percentile
  0.59-0.98, largest 1.36 MB) [measured, §4]. **Per D1 square: 1.9-2.4 MB at EA town density, 3.0-3.7 MB at the
  9 lots per square of docs/019, plus 0.6 MB of paint.** The D1 ring of 56 squares is 107-207 MB of imposters, not
  the "about 34 MB" docs/019 §T.1 assumed.
- **EA never unloads an imposter.** Every lot with a renderer loads its imposter on its first update and holds it
  until the renderer is destroyed; going to the detailed view only hides it [verified, §4]. A 2048 m EA town holds
  30.6-38.4 MB this way; sixteen towns' lots would hold 490-615 MB. LZ-0 stays right about its address (no cache
  at `0x5C32E2`), but the bytes exist elsewhere. **D0 at 0 MB needs an imposter pager** (one veto at `0xAD9F80`,
  §9), which EA does not have.
- **Map view is not the imposter mode** and does not show the whole world: it is the last zoom stop (350 m, 700 m
  in Isla Paradiso) at a steep pitch with the normal lot scoring [verified, §6]. The "2,400 imposters at once"
  worry of docs/019 §T.3 does not arise.
- **Fog: one data write, no hook.** Start, end and curve live in 16 floats on the sky object
  (`[[0x11ECBC4]+0x64]+0x840..+0x87C`); the game recomputes the shader constant `FogParams` from them every frame
  [verified, §7]. atlas.asi can set them whenever the ring sizes change. At a zoomed-out camera EA's own values
  are already start 10 m, end 3000 m, and the far clip is 3000 m. Whether Apex's renderer honours it is Apex's:
  its replacement shaders carry EA's fog amount [verified strings], the path-traced path is not known.
- **Camera:** the target is clamped to the world bounds inset by 50 m; zoom-out is a fixed distance (350 m; 950 m
  in Edit Town) and does not depend on the world size [verified, §8]. Nothing to patch for 8192 m.

## 1. Who decides imposter or full lot

All on the main thread, from `LotRenderer_UpdateAllLots 0xC7CEA0` (s3 docs/538) [verified callers].

| Step | Site | What it does | Tag |
|---|---|---|---|
| Which lots are active | `WorldManager_ScoreAndStreamLots 0xC6C290` | scores lots by camera distance, keeps the best `Max Active Lots` inside `Lot LOD dist.`, calls `Lot_SetActive 0xAC20E0` | [verified 65] |
| Imposter mode | `WM+0xD8`, tested at `0xC6C2CD`, then `0xC6A080` | **deactivates** every lot (`Lot_SetActive(0)`); only the lot whose id is at `WM+0x170` gets 1, and only when `WM+0xDA` is set (which lot that is: inferred, the household's). s3 docs/38 calls `0xC6A080` "ActivateAllLots"; it is the opposite | [verified] |
| Lot message | `Lot_SetActive` sets `lot+0xC1`, posts the scene add / remove to the sim thread, sends lot message `0x421FEFD` | handler `0xAE97C0` calls `0xAE6080(mask 1, active)` on the lot renderer | [verified] |
| Detail request mask | `LotRenderer+0x2C` | bit 1 = lot active, bit 2 = imposter build in progress (`0xADAB00`), bit 4 = `0xAE6110` (caller `0xD59C10`, not traced). Message `0x519BAB5` clears the mask, tears the detailed view down and sets the old mask plus bit 1 again | [verified bits; meaning of 4 and of that message not read] |
| Per-frame choice | `LotRenderer_Update 0xAEB2E0` | mask 0 and no detailed view (`+0x1E` clear): show the imposter (`0xAD9F80`) if it is not shown yet (`imposter+0x14`). Mask 0 and detailed view built: tear the detailed view down (`0xAE4980`) once the imposter's model is loaded (`0xAD9D20`). Mask not 0: run the 21 load stages (`0xAEA680`); the last stage hides the imposter (`0xAD9CA0`) and sets `+0x1E` | [verified] |

The lot renderer (`lot+0x364`, 0x400 bytes, `Lot_CreateRenderer 0xAB4A20`) embeds the imposter state at
`LotRenderer+0x370` (bound to the renderer, the lot and the lot id by `0xAD97C0`) [verified]. Fields used below:
`+0x08`, `+0x0C`, `+0x10` the three scene objects (lot, ponds, holiday lights), `+0x14` shown, `+0x15` build
running, `+0x24` rebuild pending, `+0x26` the `AllowImpostorUnload` value, `+0x28` renderer, `+0x2C` lot,
`+0x30` lot id.

## 2. What the show path reads

`0xAD9F80` [verified, whole function]:

1. If `imposter+0x08` is empty: allocate one scene object (`Lot/ImposterObject`, 0x2D0 bytes).
2. Build three resource keys from the **lot id** alone: model type `0x01661233`, groups `0x00B0C507` (lot),
   `0x001DA7E9` (water / ponds), `0x001064CA` (holiday lights).
3. Ask the resource manager whether the lot model exists (manager vtable `+0x44`). Not found, or a rebuild is
   pending: `imposter+0x14 = 0`, the new object is released, and the same attempt runs again next frame.
4. Found: set the model on the scene object (`0x6F4860`), same for ponds and holiday lights when their keys exist,
   drop the previous objects (`0xAD9C00`), store the new ones, attach them to the lot's scene node (`0xAD9B60`).

Nothing here reads `lot+0x14` / `lot+0x18` (the object list), an object instance or the script side. The textures
come in through the model's material. The full key list of a stored imposter is eight keys
(`0xADA7B0`, tag `Lot/ImpostorKeyList`): the three models above and five images of type `0x00B2D882` in groups
`0x00B0C507`, `0x007E7555`, `0x001DA7E9`, `0x00BC1E4C`, `0x00BC1E54`, all with instance = lot id [verified].

Side finding: a lot with **no** stored imposter pays one object allocation, construction, lookup and release per
frame, forever (step 3) [verified]. A generated world whose lots lack the eight keys pays that for every lot.
`tools/world-stitch.ts` does not carry these keys today [verified by grep]; it should (§10).

## 3. Paged lots (docs/016 sequence)

- **Imposter stays.** Page-out destroys objects through EA; the three imposter scene objects belong to the lot
  renderer, not to the object list. Nothing in §1 or §2 depends on objects [verified for the show path; the
  destroy path was not re-read here, so "stays" is inferred from that].
- **Trees and large objects go.** When a lot goes inactive, `0xAB4C00` removes its objects from the scene except
  those that pass the large-or-flora test `0xB088C0` [verified]. So today a far lot is its imposter plus its real
  trees and big objects. After page-out those are destroyed and the lot shows the imposter alone. Whether the
  imposter texture already contains them is not traced: the builder does not call `0xB088C0`, and it forces high
  LOD on the lot's objects while it renders (`0xAD9E30`) [verified]. The look job of RG-F decides if far lots
  need a tree proxy or if flora stays resident.
- **A rebuild of a paged lot would bake an empty lot.** The build raises the detailed view of the lot (mask bit 2)
  and renders what is there. The gate is `0xAD9730` [verified]: a rebuild is needed only when (Edit Town / build
  state `WM+0x1B4` is set, or the target lot id differs) **and** (the debug force flag, or `lot+0xBA` dirty with
  `WM+0x45` clear). Otherwise the job step `0xADAB00` **copies** the stored resources into the target package
  (`0xAD9920`, `0xAD99A0`), or only the holiday-light model when the lot model already sits in that package.
  This is why our three baseline saves hold no lot models at all, only 2, 3 and 119 holiday-light models
  [measured]: the lot model stays in the world file until a lot changes.
- **Rule for paged lots:** never set `lot+0xBA`, and skip `World.RegenImposter` for them (callers
  `SeasonalLotMarker.SetSeason`, `EventLotMarker.SetLayout`, s3 docs/44 §6; the s3 fix `seasonimposter` already
  hooks that call). Mark the lot and rebuild after page-in [inferred design].
- A live-mode save of an unchanged paged lot does not render anything: first half of the gate is false [verified].

## 4. Cost of one shown imposter

Resource bytes (uncompressed sizes from the package index, all eight keys per lot) [measured]:

| World file | Lots with an imposter | Sum MB | Mean KB | Median | 90th pct. | Largest | Images MB | Models MB |
|---|---|---|---|---|---|---|---|---|
| Sunset Valley | 92 | 30.6 | 341 | 308 | 586 | 1,359 | 21.1 | 9.6 |
| Bridgeport | 82 | 32.7 | 408 | 298 | 979 | 1,137 | 24.2 | 8.6 |
| Isla Paradiso | 119 | 38.4 | 331 | 250 | 741 | 1,338 | 23.7 | 14.7 |

The main image is at most 512 KB, the two half-size images 128 KB each, the lot model 106-126 KB on average and
up to 576 KB. Sizes vary because the textures are atlases packed from the lot's wall and roof pieces
(`0xADFB40`, packer `0xADF430`) [verified].

- **Where it is allocated.** Package textures are `D3DPOOL_MANAGED`, static vertex and index buffers too
  [verified s3 40]. Under native D3D9 that is a full copy inside the process, so the table is close to the
  in-process cost [inferred]. On the bridge baseline the D3D copies sit in the 64-bit renderer; what stays in the
  game process (resource objects, the wrapper's share) is **not measured**. Upper bound: the model column.
  Per lot the game side also holds up to three scene objects of 0x2D0 bytes [verified].
- **When it is loaded.** On the first `LotRenderer_Update` with mask 0, for every lot that has a renderer,
  synchronously on the main thread when `AllowImpostorUnload` is false (§5) [verified].
- **When it is freed.** Only in `0xAD9C00`, called from the show path itself (replace), from the rebuild
  (`0xADA460`) and from the renderer teardown (`0xAE5A80`, lot destroy `0xABBF00`) [verified, all four call
  sites]. The detailed view hides the imposter (scene object vtable `+0x34`), it does not free it.
- **Against LZ-0** (s3 docs/344 §9): confirmed that no cache or cap exists; `0x5C32E2` is not involved. But
  "imposters hold no memory" (docs/012 §4 on P7) is too strong: they hold the table above per town, in D3D
  managed copies and the resource system, for the whole session. A cap in EA code still does not exist; a pager
  is a new hook (§9).

## 5. `AllowImpostorUnload`

s3 docs/344 §9 and docs/581 §2.3 found no reader of the stored byte at `+0x396`. There is one: the byte is
`LotRenderer+0x396` = `imposter+0x26`, read with a short displacement in `0xAD9F80` and `0xADA2B0` and passed as
the third argument of the model setter `0x6F4860` [verified]. False (Medium, High): the model is loaded at once
(`0x6DCC90`). True (Low): the key is only stored (`0x6DB7E0`), the object gets a second flag bit at `+0x29C`, and
the load is deferred [verified code; that the flag also lets the model leave when unseen is inferred]. The writer
`0xAE3870` runs from the renderer's config refresh (`0xAEA440`). It is a load-mode switch, not a distance unload
of the kind D0 needs.

## 6. Map view and the zoomed-out camera

- `Camera_EnableMapViewMode` (`0x73DFB0`, worker `0x9750C0`) lerps the main camera to zoom `cam+0x8E8` with a
  pitch taken from `cam+0x944`, `+0x948`, `+0x7D0`. It sets no world flag [verified]. `cam+0x8E8` is the last
  zoom stop: 350 m, native default in the constructor `0x973B40` and script tunable `kMainZoom4`
  (`Camera.cs:621`; Isla Paradiso 700 at `:681`) [verified].
- `World_SetMapViewActiveLotMode` (`0x784F30`) only sets `WM+0xDA` [verified]; script callers
  `LiveModeState.cs:297,330`, `PlayFlowModel.cs:846-1145`. Lot scoring runs as usual.
- `WM+0xD8` (imposter mode) is written by `World_SetImposterModeFlag 0xC5FB10` only from the fly-through camera
  (`0x96ABA0` on, `0x96A1F0` / `0x96A240` off) and the two script calls `World_SetImposterMode`,
  `World_RegenImposter` [verified xrefs]. docs/019 §T.3 said map view turns it on; it does not.
- **What is drawn for a far or unloaded lot, in both views:** the stored imposter if the eight keys exist; bare
  terrain if they do not; plus, for lots that still hold their objects, the trees and large objects of §3. No
  marker or placeholder path exists in native code [verified for the paths above].
- Above 200 m over the terrain and outside map view the script clears the active and focus lot
  (`Camera.cs:1019`, `kMainHeightAtWhichVisibilityUpdatesStop`) [verified].
- So map view at 8192 m shows what a 350 m camera sees, inside the far clip (§8). It needs imposters in about
  the D1 reach, and raising a clicked lot is the camera-jump rule of docs/019 §T.5.

## 7. EA distance fog

| Piece | Where | Tag |
|---|---|---|
| Sky object | `[[0x11ECBC4] + 0x64]` (`WorldManager+0x64`) | [verified at `0xC6D825`] |
| Shader constant | global `FogParams`, registered in `0xC10D40` (id at `sky+0x524`); `0xC11BB0` points it at `sky+0x7A0`, or at `sky+0x7B0` (under-sea values) when the camera is under water | [verified] |
| Per-frame compute | `0xC13310(sky, camera, x)`, called from the sky update `0xC14860` at `0xC14BB8`, main thread | [verified] |
| Switch | `sky+0x982`, tuning name "Enable fog"; off = start 10,000 m, end 100,000 m | [verified] |
| Weather values | `sky+0x790` start, `+0x794` end, `+0x79C` curve, refreshed each frame from the weather table (`0xC175E0`, entry 11) | [verified] |
| Config values | `FogDistances` (4 numbers) and `FogCurveModifier` (2), read by `0xC128C0` into `sky+0x840..+0x85C` and `+0x860..+0x87C` | [verified] |
| Regional fog | `World.ObjectSetFogAreaEffect` (script object `FogMarker`) fills a map on the scene (`+0x118C`); `0x6FE890` blends near / far planes by distance to the marker and time of day | [verified] |

How the frame value is built [verified in `0xC13310`]:

- `t` = `0x962220`: camera-to-target distance, minus `cam+0x6D4`, times `cam+0x6D8`, limited to 0..1, raised to a
  power. With the config (`ClipPlaneZoomClose 100`, `ClipPlaneZoomDistant 200`) that is 0 below 100 m and 1 above
  200 m [fields inferred from the config names].
- near pair = the smaller of the weather pair and `(FogDistances[0], FogDistances[2])`; far pair =
  `(FogDistances[1], FogDistances[3])`; (start, end) = near + (far - near) x t. The curve is built the same way
  from `FogCurveModifier` with "larger of".
- the regional map, if any, then adjusts start and end.
- `FogParams` = (-1 / (end - start), end / (end - start), a 0..1 factor, curve).

`GraphicsRules.sgr:598-619` [verified]: Low `0, 10, 200, 3000`; Medium `0, 10, 1500, 3000`; High
`10000, 10, 100000, 3000`. So **on every setting a camera zoomed out past 200 m has fog from 10 m to 3000 m**,
and near the ground the weather decides (High) or the config caps the end at 200 / 1500 m.

**Control from atlas.asi: yes, without a hook.** Write the far pair (`sky+0x850` start, `+0x854` end; the vector
repeats start in its last two floats) and, if wanted, the near pair (`+0x840`, `+0x844`) and the curves. The game
picks them up on the next frame because it recomputes `FogParams` every frame. The values last until the game
re-reads its config (`0xC128C0`, from `WorldManager_Update` at `0xC6D828` on an options change, and from the sky
set-up `0xC15E80`), so the write is repeated when our wanted values differ from what is there; a check per frame
on the main thread is four compares. A hook after `0xC14BB8` that overwrites `sky+0x7A0..+0x7AC` is the
alternative if start and end must not follow the zoom. No Apex hook sits on these functions (s3
`docs/data/apex-hooks.csv`; the nearest is a check at `0xC11B01`) [verified].

Limits: fog distance is measured from the camera, the rings from the viewer point, and the camera is up to
350 m (700 m) from its target; weather fog can be thicker than ours and still wins near the ground; fog is drawn
only and never a simulation input (docs/019 §T.5).

**Apex / bridge:** the replacement shader sources inside an Apex build (`ApexRadiance.asi`, 4.x) declare a `fog`
interpolator and blend by its amount [verified strings]. So its raster shaders keep EA's fog amount, which comes
from `FogParams` [inferred]. What the path-traced bridge does with it is not known here. Apex owns it; RG-F asks
with screenshots.

Not traced further, not needed for control: `noFog` (`0x918F56`), `DisablePerPixelFog` (`0x6E0616`),
`terrainLightFog` (`0xC7F7FD`), `TerrainFogNoSnowElev` (`0xA8619C`), `Renderer/mRegionalFogMap` (`0x7037A4`),
the precipitation fog tunables (`0xD6A993..`). Blur: nothing new against docs/019 §T.3.

## 8. Camera clamp, zoom and far clip

- **Clamp** [verified]: the main camera update `0x976FC0` clamps the target to
  `[WM+0xB4 + 50, WM+0xBC - 50]` by `[WM+0xB8 + 50, WM+0xC0 - 50]` (constant 50.0 at `0xFED328`, read at
  `0x978CA7`, bounds from `0x978D0A` on). This is the routine docs/006 row 12 and docs/008 could not isolate. It
  reads the bounds at use: no size constant. The other camera sites of docs/008 (`0x96ECB0`, `0x9713E0`,
  `0x97C410`, `0xC61400`) are height queries inside the bounds, not clamps.
- **Zoom** [verified]: limits live at `cam+0x8E4` (2.5 m), `+0x8EC` (30 m, the "regular" limit returned by
  `Camera_GetRegularZoomLimits 0x73D770`) and `+0x8E8` (350 m). They come from script tunables
  (`Camera.cs:610-621` `kMainZoom1..4` = 2.5, 7, 30, 350; Isla Paradiso 100 and 700; Edit Town 900 and 950 at
  `:939-943`) through the camera tuning array. None depends on the world size.
- **Far clip** [verified config and store `0x96C1D0`; mapping of the four numbers inferred from the identical
  store pattern of `FogDistances`]: `ClipPlaneDistances` Low `0.25, 0.25, 200, 3000`, Medium `.., 1500, 3000`,
  High `.., 3000, 3000`; the far plane goes to 3000 m as the camera zooms out, on every setting.
  `ClipPlaneMapViewDistances "1.0, 1500.0"` is stored at `+0x60..+0x6C`; its use is not traced.
- **Against the rings:** the camera stays 50 m inside the world and at most 350 m (950 m in Edit Town) from its
  target, and nothing past 3000 m is drawn. The D1 ring ends at 2,304 m (docs/019 §T.1), so EA's far clip
  and far fog end are already close to the D0 border. In a level-2 design (docs/019 §4.2) the clamp is the thing
  that stops the camera at a world edge; it is one site.

## 9. What it means for docs/019

| Item of docs/019 | Now |
|---|---|
| I-019-4 "a lot shell shows its stored imposter with no objects loaded" | **verified statically** (§2); look of paged lots: §3 |
| D1 content per square "paint about 0.6; imposters unmeasured" | paint 0.6 + imposters **1.9-2.4 MB** (EA density, 5-7 lots per square) or **3.0-3.7 MB** (9 lots per square): **2.5-4.3 MB per D1 square** as resource bytes; in-process share on the bridge unmeasured |
| D1 ring, 56 squares, "about 34 MB of paint + imposters" | 34 + 107-207 = **141-241 MB** (native D3D9 view) |
| D0 "0 on top of the terrain floor" | true only with the imposter pager; vanilla holds every lot's imposter |
| D2 and D3 squares | their lots hold a hidden imposter too (+1.9-3.7 MB per square) unless the pager drops it while the lot is detailed |
| Map view at 8192 m "about 2,400 lots" | not the case (§6) |
| Fog "one write to the fog parameters" | confirmed, 16 floats, no hook (§7) |
| Camera clamp "not found" | found (§8) |

**Imposter pager** (new, small): a veto at the entry of `0xAD9F80` for lots whose square is D0, plus one call of
`0xAD9C00` when a square drops to D0; both on the main thread, where the function already runs. Raising to D1 is
EA's own show path on the next frame (a synchronous model load per lot; spread over frames by the scheduler).
The veto also removes the per-frame retry of §2 for lots without an imposter. No Apex hook is on `0xAD9F80` or
`0xAD9C00`; Apex's developer profiler only reads `0xAEB2E0` and `0xAD9E30`, and its lot-pass hook is the call at
`0xC7CEDF` (s3 `docs/data/apex-hooks.csv`, docs/260) [verified]. S3SS and S3PP: no entry in s3 docs/68 for these
addresses [verified by grep]. Household rule: the household lot, the active lot and every lot of a D3 square are
never D0 (docs/019 §T.5), so the veto never applies to them; a lot of unknown square counts as D3.

## 10. Packages

| Id | Package | Needs | Estimate |
|---|---|---|---|
| IP-1 | Imposter pager in atlas.asi, default off (`[Imposters] Pager=0`): veto + drop, counters (shown, vetoed, dropped), self-check | docs/019 square levels (or a fixed radius for the first test) | 30-60 min build, 1 live job |
| IP-2 | Keep-imposter rule for paged lots: skip `World.RegenImposter` and the dirty flag while paged, rebuild after page-in | docs/020 probe | 20-40 min, rides on the P1 jobs |
| IP-M | Measure the in-process bytes of shown imposters on the bridge baseline: `[MemDiag]` largest free block and private bytes with the pager vetoing every inactive lot against none | IP-1 | 1 live job, 2 arms |
| RG-F | Fog: write the far pair from atlas.asi (`[Fog] Start=`, `End=`, default off), look job with the rings marked, then the question to Apex | - | 20-40 min build, 1 look job |
| WS | `tools/world-stitch.ts` carries the eight imposter keys of each lot (instance = lot id, remapped with the lot) | - | 20-30 min, file check |

## 11. Corrections owed to other docs

1. s3 docs/38 and docs/65: `0xC6A080` deactivates all lots; the name "ActivateAllLots" is wrong (§1).
2. s3 docs/44 line 9 ("rebuilt on every save, no unchanged check"): the check exists one step later, in the job's
   first step `0xADAB00` through `0xAD9730`; an unchanged lot is copied, not rendered (§3). The save-time cost
   measured in s3 docs/25 is then the job round trip and the copy, or lots that are dirty.
3. s3 docs/344 §9 item 4 and docs/581 §2.3: `AllowImpostorUnload` has a reader (§5).
4. docs/019 §T.1, §T.3, §3 and docs/012 §4 (P7 note): numbers and the map-view sentence, per §9.

## 12. Claims

| Id | Claim | Tag | Check |
|---|---|---|---|
| C-021-1 | The imposter show path needs no object instance and no object list | verified (`0xAD9F80`, `0xAD9B60`, `0xAD9C00`) | P1 probe: a paged lot keeps its imposter (look) |
| C-021-2 | Page-out leaves the three imposter scene objects alone | inferred | same job |
| C-021-3 | A paged lot loses the trees and large objects EA keeps in the scene | inferred from `0xAB4C00` | look job |
| C-021-4 | One imposter is 0.33-0.41 MB of resource bytes on average | measured (three EA worlds) | - |
| C-021-5 | Those bytes are in process under native D3D9; on the bridge only part of them | inferred | IP-M |
| C-021-6 | EA frees an imposter only on rebuild or renderer teardown | verified (four call sites of `0xAD9C00`) | IP-1 counters |
| C-021-7 | A live save does not re-render an unchanged lot's imposter | verified (`0xAD9730`, `0xADAB00`); matches the three saves | IP-2 |
| C-021-8 | Writing `sky+0x840..+0x87C` changes the drawn fog on the next frame | verified statically | RG-F |
| C-021-9 | Apex's raster shaders keep EA's fog amount | verified strings, inferred use | RG-F |
| C-021-10 | Map view is the 350 m zoom stop with normal lot scoring | verified | - |
| C-021-11 | The camera target clamp is the bounds inset by 50 m, read at use | verified | - |
| C-021-12 | `cam+0x6D4` / `+0x6D8` are the zoom-close value and the reciprocal span | inferred | RG-F read-back |

## 13. Open

1. `LotRenderer+0x0C` (gate of the whole update) and `lot+0x298` (gate of the build): meaning not read.
2. Whether the imposter texture contains the lot's trees and large objects (§3).
3. Use of `ClipPlaneMapViewDistances`, and the source of the map-view pitch (`cam+0x7D0`).
4. In-process bytes per imposter on the bridge (IP-M).
5. Whether the rows of docs/011 §2 already contain the imposter bytes (texture and resource rows) or they are on
   top.
6. Mask bit 4 (`0xAE6110`, caller `0xD59C10`) and message `0x519BAB5`.
7. EA 1.69 addresses.

## 14. Method

Ghidra headless (`DecompileTo`, `XrefsTo` from s3 `tools/ghidra`) on about 120 functions in
`0xAD9000-0xAEC000`, `0xC10000-0xC18000`, `0x960000-0x980000` and the script call stubs; capstone scans for
displacements, constants and call targets; string scan with code references; `GraphicsRules.sgr`; decompiled
`Camera.cs`, `World.cs`, `FogMarker.cs`; a DBPF index reader over `Sunset Valley.world`, `Bridgeport.world`,
`IslaParadiso.world` and the three baseline saves (types and groups of §2, uncompressed sizes). Scratch scripts
are not committed.
