# 042. Frozen park and the RG-3 placement file (2026-11-26)

Build of the frozen park (docs/022 §6.3 step 4, docs/030 G-202, row 7 of the design-vs-build table) and of the
region-independent part of RG-3, the placement file with its cold-load re-apply (docs/022 §6.3 step 3, G-203). Code:
`mods/atlas/src/Park.cs`, `ParkCore.cs`, a few lines in `Freeze.cs` / `FreezeCore.cs`, the native switches and the
placement call group (group 10 on Atlas main, 8 on the branch; four calls) in `native/atlas/freeze.cpp` (version 3). Freeze script version
`0.2.1-fz2`, park `0.3.0-pk3` (after the rule review of 2026-11-26: 11 major, 9 minor fixed, §12; travel-save damage guard, §13). Built and
self-checked offline; **no game run**. Steam 1.67 only (the FZ-1 gate).

Tags: **[verified]** read in this pass in the local Steam 1.67 script decompile (line numbers of that decompile);
**[inferred]**; **[offline]** = proven by the offline self-check only.

## 1. Switches (`atlas.ini [Regions]`, all default off)

| Switch | Effect | Needs |
|---|---|---|
| `FrozenPark=1` | a Sim held by FZ-1 is also parked: hidden, autonomy and its own update body stopped, queue closed, aging re-adds blocked; everything read before and written back at release | `FreezeLeftBehind=1` |
| `ParkWaitMin=60` | sim-minutes a park request waits for a safe point before it is refused (`wait-timeout`) | - |
| `Placement=1` | after every EA save that returned 0, `<Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<game guid>.place.jsonl` names the held Sims; a cold load of that save holds them again (and parks the parked ones with `FrozenPark=1`) | `FreezeLeftBehind=1` |
| `Verbose=1` | per-item lines (`atlas:park v ...`), first 5 per kind | - |

With `FrozenPark=0` and `Placement=0` the asi registers nothing new (`Switch` only answers), the script half swaps
nothing and every `park` command answers `REFUSED ... off`. Install: through the existing freeze entry of the patch
registry (`AtlasPatchRegister("freeze", ...)`, so the main install gate and its `Oop=1` hold apply unchanged).

## 2. EA's mechanisms used

Looked for first, as asked: the rabbit-hole hide, `SetHiddenFlags`, `Autonomy` off, the travel "away" state.

| Need | EA mechanism (where EA uses it) | Exact restore | Tag |
|---|---|---|---|
| hidden from view | `HiddenFlags.Model` via `GameObject.SetHiddenFlags` (jigs, `GameObject.FadeIn` clears exactly this bit, `GameObject.cs` 3048-3050) | `GetHiddenFlags` read before, written back | [verified] API; hide in game [inferred] |
| not opacity | the rabbit hole and the away state fade (`RabbitHole.cs` 5315, `GameStates.cs` 252) but `SimUpdate.Simulate` writes opacity 1 back for high-LOD Sims (`SimUpdate.cs` 153-156) and opacity has no read-back | - | [verified] |
| footprint off | `SimRoutingComponent.DisableDynamicFootprint` (rabbit-hole entry, `RabbitHole.cs` 5329) | `IsDynamicFootprintEnabled` read before | [verified] |
| no interactions on it | `Sim.DisablePieMenuOnSim` (away state, `GameStates.cs` 242; `GetAllInteractionsForActor` returns nothing, `Sim.cs` 57726) | flag read before | [verified]; NPC autonomy picks through it [inferred] |
| autonomy off | `Autonomy.IncrementAutonomyDisabled` / `Decrement` (away state, `GameStates.cs` 241) on top of FZ-1's pump guard | the counter, read before and compared after | [verified] |
| motives frozen | `Motive.SetDecay(false)` per motive; the away state's `FreezeDecayEverythingExcept` also sets every motive to ideal (`Motive.cs` 2299-2307), not exact, so not used | each motive's `HasDecay` read before | [verified] |
| own tasks stopped | EA's low-LOD path: `Autonomy.IsSufficientlyOnScreenForHighLODSimulation` answers false for a parked Sim, so `SimUpdate.Simulate` skips its high-LOD body (curfew buffs, hair, fairy aura, pump, look-ats, body shape, trait and environment buffs); the low-LOD branch does nothing for a selectable Sim (`SimUpdate.cs` 146-296) | nothing written: the hook does not call `SetIsHighAutonomyLOD` | [verified] code path; [inferred] nothing else per tick |
| no routing | no queue entry can be added (below), autonomy off, idle logic pushes through the same insert (`Sim.cs` 60338-60360) | - | [verified] path; [inferred] complete |
| no aging re-roll | FZ-1 takes the aging state off the list (no daily pass: no elder death roll, no "cake is a lie" draw, `AgingManager.cs` 1708-1737); the park also blocks EA's re-add | FZ-1 puts it back at release | [verified] |

## 3. Bypass writers (no-gaps rule)

| Writer | Handling | Counter |
|---|---|---|
| `InteractionQueue.InsertInteraction` (every `Add`, `AddNext`, push and continuation ends here; the only other list write is a reorder, `InteractionQueue.cs` 1561) | swap: refused for a parked actor exactly as EA refuses a failed `Test` (`CallCallbackOnFailure`, false) | `insert` |
| `GameObject.SetHiddenFlags` (incl. `FadeIn`) | swap: the value EA writes becomes the value restored at unpark, the object keeps `Model` | `deferred` |
| direct `World.ObjectSetHiddenFlags` | 3 script callers, none on a live Sim (`InteractionQueue.cs` 810 destroyed child, `EventLotMarker.cs` 466, `CauseEffectSpawner.cs` 317) [verified]; the minute tick re-hides anyway | `rehide` |
| `AgingManager.AddSimDescription` | swap: returns the state without listing it; direct list writes (NRaas Overwatch) are taken off by the minute tick | `aging`, `aging re-adds` |
| `Autonomy.get_IsSufficientlyOnScreenForHighLODSimulation` | swap (above) | `lod` |
| footprint, pie flag, motive decay flags, autonomy counter | not hooked; the minute tick and the save gate compare each with what the park set. A foreign write is adopted as the value restored at unpark (the last writer wins, as without the park) and the park value is asserted again. A foreign autonomy step stays when ours is undone; the decrement never goes below 0 | `refoot`, `repie`, `redecay`, `reaut` |
| position | not hooked; reported at unpark (`atlas:park drift`), left where it is, and the check shows it; Sims within 0.4 m when the footprint comes back are counted (`overlap`), EA's dynamic footprint pushes them [inferred] | `drift`, `overlap` |
| every value at unpark | read back after the writes; a value that is not the restore value fails the unpark line (`restore-miss`) | `restore misses` |

## 4. Order of a park

1. `Park.Request` (command `park <who> [hours]` or a caller with a region name) refuses at once on `ParkCore.Refuse`
   (order: off, unknown-scope, selected, household, already-parked, already-pending, not-in-world, hidden-already;
   since the 2026-11-27 review, §14: every household Sim is refused) or when FZ-1 already holds the Sim.
2. Every sim-minute: the safe point (`ParkCore.Safe`: empty queue, no current interaction, no route, the standing
   posture). Past `ParkWaitMin` the request is refused.
3. At the safe point, in one tick: FZ-1's hold (with the check snapshot, which now also records position, lot,
   hidden flags, footprint, pie flag, autonomy counter, queue count and decay flags), then the park.
4. The minute tick per parked Sim: selected -> released (`Freeze.ReleaseFor`, with the check); description disposed ->
   dropped with nothing written; hold gone -> unparked; household no longer active or another Sim object -> released;
   the adopt step (hidden, footprint, pie, decay, autonomy), aging off the list.
5. Release (command, auto, selected, died): `Freeze.ReleaseCore` calls `Park.BeforeRelease` first, so every park value
   is back before any hold step; the check then compares.

**Household rule.** The park acts on household Sims on purpose, so it is exact by construction: it writes only values
it read first and puts them back; the check covers each of them. **Never the selected Sim**: refused at the request,
at the safe point (the refusal is re-run there), passed through by every hook (`a != Sim.ActiveActor`), and released by
the minute tick and by FZ-1's `kEventSimSelected` listener. **Never unknown scope**: no description, invalid
description, no household, a household that is not the active one, or a Sim object that is not the description's.

## 5. Saves, reloads, quit

- **SaveBracket gate `park`, order 5** (free; gates in use: 10 rings, 20 rebase, 30 oop, 35 born-paged on its branch).
  Every parked Sim goes through the adopt step, then its live values must equal what the park set; else the save is
  refused with `kRefuseCode` (EA's save failed dialog) and `atlas:park save-refused sim <id>: <what>` says why. A travel
  save cannot be refused: logged as `save-unrefusable`, then closed by the forced restore of §13. A normal save is
  also refused while travel-save damage is pending (`damage-pending`, §13). The gate also keeps the save-as name (`LoadSaveFileInfo.ID`)
  for the placement key.
- **SaveBracket handler `park`, order 15** (free; orders in use: handlers 10 loader A, 20 freeze, 40 seed). Pre runs
  before freeze's Pre, so every Sim is unparked before its hold is released (each value read back); Post runs after
  freeze's Post and parks again at once, without the safe-point wait: the Sim did not run between Pre and Post [inferred:
  EA's save body runs no sim update]. A `.sims3` never holds a parked Sim. A save flag that a Post never cleared is
  reset by the next minute tick or load (`save-flag reset`). The export bracket of FZ-1 (X1) goes through
  `ReleaseCore("save")` and `Park.AfterRehold`. [offline: handler order in the SaveBracket self-check]
- **Placement file (RG-3 slice, `Placement=1`).** `<game guid>-<FNV-1a 32 of the save id>.place.jsonl`
  (`ParkCore.PlaceKey`, keyed by both as the born-paged sidecar is, so two saves of one game never share a file).
  Written in the same Post after a save with result 0: a header (file version 3, world file, save id, game clock) and
  one line per held Sim (id, region, leave time, park flag; travel-save damage codes and vanilla values, §13); no Sim data, nothing in the `.sims3`. A save with nobody
  held deletes the file. At a load it is used only when world, save id and game clock equal the header
  (`ParkCore.PlaceRead`): a later save without the mod, or an older save of the same game, gives `stale`, another save
  `save`, and the file is ignored. Temp files a crash left are swept at boot. The calls are their own group (8):
  `Placement` stays off when they are not registered. The ids go on FZ-1's
  re-hold list (1 sim-minute after the load), the parked ones are parked again at their next safe point. [offline:
  format, stale, limits; the game clock at load equal to the clock at save is [inferred]]
- **Load without Atlas.** Nothing of the park or the hold is in the save (bracket), so the Sim loads as a plain
  visible Sim; the placement file is never read by EA.
- **Quit.** Parked and pending entries are dropped (counted in `quit dropped`); the wish to park again is kept for an
  in-session reload only when a save held it parked, with that save's game clock: a load at another clock drops it
  (`wish dropped`, counter `stale wishes`); FZ-1's list clearing clears it too. The cold re-hold arms the check, so a
  release after a reload compares with the state at the load.

### 5.1 Decision: an age-up due while held (late birthday)

An aging-state alarm (`AgingState.*` callback: the age-up without cake and its messages, `AgingManager.cs` 1722-1764)
whose unshifted deadline fell inside the held window is **not** shifted at the release: it goes back with the release
time as its deadline and EA's own callback runs then (`atlas:freeze aging-due`, `FreezeCore.ReleaseDeadline`,
offline-checked). The aging years of the held days are **not** caught up and there is no elder death catch-up: the
held Sim is outside time like a household on a vanilla trip, whose Sims do not age while away [community-reported for
World Adventures vacations]; the birthday that was due comes at the return. Every other alarm keeps rule R. The check
compares alarms by callback and rank, so a held window with a due birthday may show that alarm as a diff [inferred];
the queue Sims are not near an age-up.

## 6. Log (atlas.log)

`atlas:park on 0.3.0-pk3 (...)` startup; `RESULT PASS queued`, `RESULT PASS park sim <id> (<name>): hidden flags ...`,
`RESULT PASS|FAIL unpark sim <id> (<why>): parked <h> h, ... drift <m> m, guard hits insert N lod N aging N rehide N
refoot N`; `RESULT REFUSED park sim <id>: <why>`; `ERROR <step> sim <id>`; `save unparked N` / `parked again k/N`;
`drift`, `restore-miss`, `overlap`, `rehide`, `refoot`, `repie`, `redecay`, `reaut`, `aging-readd`, `selected`, `scope`,
`gone-dropped`, `save-refused`, `save-unrefusable`, `travel-damage`, `damage-repaired`, `damage-repair-failed`,
`damage-wait`, `damage dropped`, `damage list full`, `save-flag reset`, `wish dropped`, `quit`, `off: hooks n/m`;
`atlas:place write ... rc=`, `atlas:place load key=... status=ok|none|stale|world|save|format|version|refused sims=N`,
`atlas:place off: <why>`, `atlas:place swept N temp files`; test probes `atlas:park probe select|social ...`.
`Atlas.Park.Command("status")`: every counter. `Atlas.Park.State()` for the harness. Native: `atlas:freeze native 3 on
(FreezeLeftBehind=1, Verbose=0, FrozenPark=1, Placement=1), 6 internal calls registered, placement folder ok` and
`atlas:icalls place: 4 registered ..., group 10 flag set` (group 8 on the branch; main renumbered it after born 8 and reader 9, docs/031 §15).

## 7. Self-checks

- Offline `node tools/selftest/park/run.ts`: 64 checks (since the review: save-id key and `save` refusal; since §13:
  21 travel-damage checks) (refusal order over all 256 flag combinations: selected,
  unknown scope or another household never pass; safe point; hidden-flag defer incl. `FadeIn` while parked; placement
  round trip, stale, world, version, format, count, park flag, name cleaning, the 64-line worst case fits the native
  buffer, which first failed at 8 KB and was raised to 16 KB, then to 32 KB for 64 damage lines). PASS.
- `node tools/selftest/savebracket/run.ts`: 18 checks incl. park at order 15 between loader A and freeze. PASS.
- `node tools/selftest/freeze/run.ts`: 444 checks (4 new: the aging-due rule of §5.1). PASS.
- In game at boot: `HiddenFlags.Model` value, the three reflected fields, the core rules (6 checks).

## 8. Test

s3 queue `atlas-frozen-park-1126` (branch `feature/atlas-park-queues-1126` from `feature/atlas-main3-queues-1126`),
dry-run only, not run: park round trip with the check plus a control arm; refused inserts (the other member's autonomy
on, an NPC given a social aimed at the parked Sim: insert > 0, its queue drains, check PASS); the selected-Sim exemption
(`probe select` = `PlumbBob.SelectActor`, the portrait's call: released at once, check PASS, nothing left hidden); a
save while parked (stops the queue on FAIL, so the next two only run on a good save) and a cold reload (placement); a
load of that save without Atlas with read-backs on both members; an OFF arm that also deletes the scratch save and
the placement files (harness step `delete_scratch`, also first in the save job). Build staged in s3
`game-copy/atlas-park2/` and `game-copy/mod-sets/atlas-park2/`.

## 9. RG-3: what was built and what was not

docs/029 does not define RG-3. docs/019 §7 defines it as the level-2 probe (two region worlds in one save, EA travel
between them, timing), gated on a trigger; docs/030 attaches to it the parking household in R across EA's travel save
and load (G-046, G-047), the fetch branch in the travel import (G-048), the arrival side effects (G-195) and the
placement file (G-203). Built: **the placement file and its cold-load re-apply** (G-203), which does not depend on a
region switch. Not built, and why: every other RG-3 item runs inside an EA travel into a region world, and docs/039 §3
shows vanilla travel cannot reach one (`GameStates.SetupLoadFileName` knows five fixed destinations); the managed
replacement of the departure (S-1 or a Traveler-style switch) is not designed or built, and no region set has been
opened in CAW (MR-2). Building the departure and arrival branches before that switch exists would be guessing at its
call sites.

## 10. Claims

| Id | Claim | Tag | Check |
|---|---|---|---|
| C-042-1 | `HiddenFlags.Model` hides a Sim and `FadeIn` is the only script path that clears it | API [verified]; picture [inferred] | queue: screenshot step and `rehide 0`; **suspended 2026-11-27**: FZ-1 and the park stood down, §15; untestable until a non-household FZ-1 exists |
| C-042-2 | A parked Sim runs nothing of its own: low-LOD skip, queue closed, pump held | [inferred] | queue: `guard hits pump`, `insert`, `lod`; check PASS; **suspended 2026-11-27**: FZ-1 and the park stood down, §15; untestable until a non-household FZ-1 exists |
| C-042-3 | Park and unpark leave every value they touch as it was | [offline] rules; [inferred] in game, **unproven** (§14: no longer a reason to touch household Sims) | queue: check PASS with the park items, diffs 0; **suspended 2026-11-27**: FZ-1 and the park stood down, §15; untestable until a non-household FZ-1 exists |
| C-042-4 | The four swaps go in at tuning time (not compiled yet, not inlined) | [inferred] | queue: `hooks 4/4`, no `hook-refused`; **suspended 2026-11-27**: FZ-1 and the park stood down, §15; untestable until a non-household FZ-1 exists |
| C-042-5 | The game clock after a load equals the clock written at the save | [inferred] | queue: `atlas:place load ... status=ok` on the reload job; **suspended 2026-11-27**: FZ-1 and the park stood down, §15; untestable until a non-household FZ-1 exists |
| C-042-6 | NPC autonomy does not target a Sim whose pie menu is off | [inferred] | queue: `insert` count and the partner's actions; **suspended 2026-11-27**: FZ-1 and the park stood down, §15; untestable until a non-household FZ-1 exists |
| C-042-7 | A social aimed at a parked Sim ends when its partner insert is refused, and the NPC's queue drains | [inferred] | queue: inserts job, `probeNpcQueue` 0 within 120 sim-minutes; **suspended 2026-11-27**: FZ-1 and the park stood down, §15; untestable until a non-household FZ-1 exists |
| C-042-8 | The Sim does not run between the save's Pre and Post, so the re-park needs no safe point | [inferred], **unproven** (§14) | queue: save job `parked again 1/1`; **suspended 2026-11-27**: FZ-1 and the park stood down, §15; untestable until a non-household FZ-1 exists |
| C-042-9 | After the forced restore of a travel save no park value reaches the `.sims3`, or the damage is named and repaired at the next load | [offline] codes, file fields, repair direction; [inferred] in game | needs a travel job (none yet: the queue has no EA travel step); `travel-damage` is forbidden in every job; **suspended 2026-11-27**: FZ-1 and the park stood down, §15; untestable until a non-household FZ-1 exists |

## 11. Open

1. The game run (all of C-042-1..6).
2. Socials started on the parked Sim by another Sim's already-running interaction (the insert refusal ends them; how
   EA's social code takes a refused partner is not read).
3. Decided in §5.1 (birthday at the release, no aging catch-up).
4. The rest of RG-3 (§9) after the region switch exists.

## 12. Rule review of 2026-11-26 (fixed)

Major: all four swaps or the park is off; the re-park after a save skips the safe point; the save gate (order 5)
refuses a save that cannot be undone exactly, and the unpark reads every value back; footprint, pie and decay get the
adopt step of the hidden flags (and the autonomy counter); the placement key includes the save id; the late-birthday
decision (§5.1); queue jobs for refused inserts (NPC social), the selected-Sim exemption, scratch cleanup
(`delete_scratch`) and the no-mod read-backs. Minor: autonomy decrement clamped at 0; save flag reset on the next
tick or load; the wish dropped with its hold; the wish keeps its save's clock; no empty placement file, temp files
swept at boot; overlap count at unpark; reload and no-mod run only after a passing save job; the check armed at the
cold re-hold; PLAN and s3 docs/TESTING.md lines.

## 13. Travel saves: forced restore and the damage guard (2026-11-26)

A travel save cannot be refused (`SaveBracket`: the gate gets no `LoadSaveFileInfo`), so a `restore-miss` there
would put park state into the `.sims3`. Closed in three steps:

1. **Forced restore at the travel Pre.** `SavePreBoxed(kind, travelling)`: after the normal unpark (also when it
   threw), `TravelRestore` writes every recorded vanilla value again directly: hidden flags (own write, past the
   hook), pie menu, footprint (enable or disable to the recorded value), the autonomy-disabled count (EA's
   increment / decrement steps, the field itself only when 32 steps do not reach it), and each motive's decay. Then
   all are read back (`ParkCore.Damage`). Counter `travel forced`.
2. **What still differs is damage.** `atlas:park travel-damage sim <id> (<kind>): <codes>` with the reason codes in a
   fixed order: `hidden`, `pie`, `footprint`, `autonomy`, `decay.<motive>.<vanilla 0|1>` (an unreadable Sim gives
   the first four). The entry (codes plus the vanilla hidden flags, pie, footprint, autonomy count) becomes a save-guard
   source: the gate refuses every normal save of that game (`save-refused ... damage-pending`) until the entry is
   repaired, and the park refuses to park that Sim again (its live values are not vanilla). The entry also goes into
   the placement line (file version 3: `dmg`, `h0`, `p0`, `f0`, `a0`; a damaged Sim no longer held gets a
   repair-only line, region `damage`, never held again at the load). Kept across quit (it names a `.sims3` already
   written), at most 64, dropped when repaired; `State()` keys `damage`, `travelForced`, `travelDamage`,
   `damageRepaired`.
3. **Repair at the load (clean-up-our-damage-on-load).** At the next world load (never in the session that wrote the
   damage, whose `.sims3` is on disk already), and on later minute ticks for a Sim not instantiated yet
   (`damage-wait`), the codes are undone in the park's own direction only (`ParkCore.RepairLeft`): the hidden bits
   the park added are cleared, pie menu back on when vanilla was on, footprint back on when vanilla was on, the
   autonomy steps above the vanilla count, decay back on for `decay.<m>.1`; never a value EA could have set itself.
   Read back; all gone gives `damage-repaired` and lifts the guard, else `damage-repair-failed` and the guard stays.
   A cold load gets the entry from the placement file (when the file belongs to that load, §5).

Limits [inferred]: a damaged Sim that stays home while the household travels has no Sim object in the destination
world, so normal saves there stay refused until a world with that Sim loads (the safe side: no save can carry the
damage further without a repair). No game run yet; the queue has no EA travel step (C-042-9).

## 14. Review of Atlas main 2026-11-27 (F6, F7; branch `bugfix/atlas-review-main-1127`, offline self-checks only)

- **F6, household rule (docs/030 G-633).** The park acted on the active household's non-selected Sims and leaned on
  C-042-3 / C-042-8 for exactness; neither is proven and the project rule is household Sims untouched ([Experimental]
  HouseholdToo never lifts freezes or skips). Now `ParkCore.Refuse` refuses `household` for every Sim the shared
  predicate `Scope.HouseholdExempt` (`mods/atlas/src/AtlasNative.cs`) names: active household, selectable, selected, no
  description, no household, no active household, a Sim object that is not the description's, any throw. The minute
  tick releases a parked Sim that became household scope. The machinery (hide, queue refusal, decay, autonomy, aging,
  save bracket, placement) stays for Sims the player does not control. FZ-1 is stood down with it (§15). Self-check:
  park 65/65 (all 256 refusal combinations).
- **F7, travel saves (docs/030 G-634).** A trip now runs every save gate as kind `travel-start` inside EA's
  `TravelUtil.FinalBoardingCall`; the park gate counts it as refusable (damage pending, a park that cannot be undone),
  so a trip is refused where its travel save could not be (SaveBracket header). C-042-9's forced restore stays for
  return trips, which are not gated.

## 15. FZ-1 stood down; what a non-household FZ-1 needs (2026-11-27, G-633)

Decision (coordinator, 2026-11-27): a household Sim is never frozen or held. It never counts as unseen, even off screen,
and [Experimental] HouseholdToo cannot lift a freeze. Multi-window gives every household location its own live window
(cap 8), so the left-behind design of FZ-1 (docs/022 §6.3, §11) has no target.

Built (`Freeze.cs` `0.2.2-fz3`, park `0.3.1-pk4`): `Freeze.Hold` refuses every Sim `Scope.HouseholdExempt` names
(refusal `household`), the same set the park refuses. `[Regions] FreezeLeftBehind=1` stands down: one
`atlas:freeze stood-down` line with the reason (`Freeze.kStandDown`), no swap, every hold refused `off`, and
the frozen park stays off with it, because `Park.Boot` runs only with FZ-1 on. Default stays 0. The placement file
(`Placement=1`) re-holds nothing.

Why not retarget now: FZ-1 is built around the active household. Its H2 description-list sites and hooks
(`GetActorsOfType`, `GetGuestFromActiveHousehold`, `HasTeensInActiveHousehold`, `OnPushDatesToActiveHousehold`,
the firefighter check), its alarm, field and pair census (§11.3 H1-H5) and its travel facts were all read for a
household home copy. None of that was read for NPCs. So switching the scope test alone would hold NPCs with unreviewed
side effects. What a non-household FZ-1 (far NPCs outside every live window) needs:

1. Caller and target set: far NPCs outside every live window of multi-window, picked by the sims3-modernization far-Sim
   machine (docs/046 §2.3, G-500), the same set the park uses. No household, selectable, selected or unknown-scope Sim.
2. A census of what moves an NPC without its own update: story progression (EA's, and NRaas StoryProgression, which is a
   stand-down today), situations and services (`GoToVirtualHome`, carpools, service timers), NPC household moves and
   merges, and townie culling. Each one is either hooked or releases the hold first.
3. The alarm, field and pair census of §11.3 redone for NPC object graphs. The current lists were read for household
   members.
4. Release rule R checked against far-model time: does a far NPC catch up by rule R, or by the far model's computed
   state?
5. Save and load: no mod data in `.sims3` (sidecar only), the placement key per save (already `PlaceKey`), and a load
   cleanup of anything the hold left behind.
6. The FZ-1 offline check extended to NPC object graphs, then one queue that holds and releases one far NPC and reports
   zero diffs.

Then `kStandDown` goes to null and C-042-1..9 are retested on non-household Sims.
