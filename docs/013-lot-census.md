# 013. Whole-lot census of EA saves: package C0 (2026-11-26)

Package C0 of docs/012 (= docs/007 P0, whole-lot form). Offline only: copies of six harness saves and three EA world
files were parsed; no game run, no disassembly. Tool: `tools/lot-census.ts` (`--self-check` on synthetic fixtures).
CSV output is in `game-copy/census/` (ignored).

Tags: [verified] = read in the files or in the decompiled script code (local only), [inferred] = reasoning.

## 0. Verdict

**Go for docs/007 P1**, with three conditions that change the design of P2 and P4:

1. **A fifth token kind, "static", is required.** With the four kinds of docs/007 §3 alone, only 9-29% of lots have a
   clean cut. The cause is static data that EA saves by reference and that many lots share (tuning objects,
   interaction definitions, slot tables). With a static list of five class patterns the clean share is 28-86% of
   all lots (49-86% on fresh saves). The `null` kind was not needed anywhere.
2. **Inventory contents live outside the lot's object list.** Books in a shelf and similar items are saved in object
   groups without a lot record. A page must take them along (532-1,130 objects per world).
3. **Sim objects are the main inbound holders.** A lot that a live Sim object points into (doors in its route, a
   houseboat jig, its car) is not pageable; "no Sim object refers to the lot" belongs in the selection rule of P4.
   Without Sim objects (far Sims of docs/012 part B) the clean share rises to 62-97%.

Kill criterion 3 of docs/012 §6 and kill 1 of docs/007 §10 ask for at least 60% of far lots with a clean cut on two
EA worlds. Of the lots that are not pinned candidates:

| World | Fresh save | Played save | Played, no Sim objects |
|---|---|---|---|
| Sunset Valley | 84% (64 of 76) | 76% (58 of 76) | 82% |
| Isla Paradiso | 92% (96 of 104) | 77% (77 of 100) | 84% |
| Bridgeport | 64% (39 of 61) | **43%** (23 of 53) | 76% |

Sunset Valley and Isla Paradiso pass in every arm. Bridgeport passes on the fresh save and with far Sims, and fails on
the played save while Sim objects exist for every resident. A far lot of a large world is closest to the fresh arm
(no household Sim has been there) [inferred]. All of this holds only if the static list is right; one of its classes
is verified static, the others are inferred (§4).

## 1. Method

| Step | What | Tag |
|---|---|---|
| Script stream | Resource `0x06B981ED` parsed in full from the reader's rules: header, class table (encoded type names, field lists), records by type code, EA's formatters (string, list, queue, stack, dictionary, hash table, delegates, group, lot, static variables, alarm manager). Check: every record must end exactly where the next starts. | [verified]: 0 failed records of 170,683-302,642 per save |
| Unread parts | Saved task stacks (`TaskStateCollection`, 69-141 KB per save with the other unread formatter bodies) keep their references unseen; other unread bodies hold no references. | [verified] sizes; "no references in the others" [verified] for the classes read, see the tool |
| Lot object list | Resource `0x4D1A5589`, instance = lot id. Object heads are found by pattern (id, version 10, component hash list), the script component by its class name, a flag byte and the script index. Checks: the class at the saved index equals the saved name for every object (11,307 of 11,307 in Sunset Valley); the head count equals the count stored before the first head in 133 of 134 resources. | [verified] |
| Lot or layer | A resource whose instance has a lot record (`0xD063545B`) is a lot; the others (42 in Sunset Valley) are world layers and stay resident. | [verified] match; "stay resident" is the design |
| Page set | From the lot's objects and its group record, follow references; stop at tokens. Sims are never in a page. (corrected 2026-11-26: no group record in a page, `Lot+SavedData` stays resident; docs/016 §6 item 4) | docs/007 §3 |
| Tokens | object (any other object with an id, and the Sim tokens EA writes itself), description (`SimDescription`, `MiniSimDescription`), household, static list. `Lot` and `WorldLot` are already written as a bare lot id by EA's formatter. | [verified] formatter |
| Shared owned record | a page record with a referrer outside the page; strings, boxed values, types and methods do not count. | definition |
| Inbound holder | a referrer outside the page that points at a lot object; its kind is the first owner that reaches it (lot, world layer, Sim, description, household, static variable). | definition; kind labels are first-come |
| Clean | no inbound holder and no shared owned record. | docs/007 §10 |
| Pinned candidate | a lot with a rabbit hole, urnstone, mausoleum or subway class, with a role record shared with an NPC (bar, club door, piano), or with 25 or more inbound references. | docs/012 §4; the 25 is a choice |

Three arms per save: no list; static list; static list and no Sim objects (holders of kind Sim ignored).

Bytes are **file bytes** (object list plus owned script records, both uncompressed). They give shares, not megabytes
in memory [inferred as a proxy].

## 2. Per world

Played saves (`Baseline-SV`, `-BP`, `-IP`) and fresh saves (`-fresh`). Lot content = lots only; world layers are
1.1-1.5 MB more.

| Save | Lots | Objects | Lot content MB | Pinned | Clean, no list | Clean, list | Clean, list, no Sims | Pageable bytes, list | Pageable bytes, no Sims |
|---|---|---|---|---|---|---|---|---|---|
| Sunset Valley played | 92 | 11,948 | 17.59 | 16 | 25.0% | 63.0% | 75.0% | 51.0% | 62.3% |
| Sunset Valley fresh | 92 | 11,723 | 17.54 | 16 | 25.0% | 72.8% | 96.7% | 60.5% | 84.9% |
| Bridgeport played | 82 | 11,132 | 18.03 | 29 | 8.5% | 28.0% | 62.2% | 15.5% | 48.6% |
| Bridgeport fresh | 82 | 10,748 | 17.74 | 21 | 8.5% | 48.8% | 84.1% | 41.3% | 67.7% |
| Isla Paradiso played | 119 | 11,336 | 18.76 | 19 | 27.7% | 67.2% | 79.0% | 43.7% | 63.7% |
| Isla Paradiso fresh | 119 | 11,178 | 18.64 | 15 | 28.6% | 85.7% | 94.1% | 72.8% | 86.3% |

"Clean" columns are shares of all lots; "pageable" = clean and not pinned, as a share of lot-content bytes.

World files (no script indices, so no cut test): bytes of lots that are not pinned are 90.5% (Sunset Valley), 84.8%
(Bridgeport) and 88.0% (Isla Paradiso) of lot content. That is the ceiling for whole-lot paging [verified counts].

Page size per lot (played, file bytes): median 116 / 211 / 80 KB, 90th percentile 478 / 471 / 425 KB, largest
1,021 / 690 / 918 KB (Sunset Valley / Bridgeport / Isla Paradiso). Script records are 15-16% of lot content; the object
list is the rest.

**Bytes per class family** (played, all groups, object list + owned script records): windows 1.8-2.0 MB, lighting
1.7-1.9, seating 1.4-1.8, decorations 1.0-2.7, doors 0.9-1.5, spawners 0.6-1.1 per world; objects
without a script record 2.2-3.6 MB (1,093-1,218 objects; this bucket also holds the list bytes after the last head)
[verified counts; the bucket note is inferred]. Full tables: `<save>-classes.csv`.

## 3. Boundary tokens

Summed over lots: distinct targets per lot / references (played saves).

| Kind | Sunset Valley | Bridgeport | Isla Paradiso |
|---|---|---|---|
| object | 73 / 218 | 141 / 383 | 57 / 115 |
| description | 39 / 40 | 77 / 78 | 13 / 16 |
| household | 1 / 1 | 1 / 1 | 1 / 1 |
| null | 0 | 0 | 0 |
| static (new) | 6,183 / 9,535 | 6,486 / 9,884 | 5,451 / 9,672 |
| lot id, written by EA | 10,084 | 9,411 | 9,719 |

- The outward side is small: a few hundred object and description references per world. Most lots have none.
- About 10,000 references per world point at a `Lot`. EA writes them as a lot id and resolves them at read
  (`LotFormatter`), so docs/007 finding 6 ("a second writer walks from a chair to its `Lot`, from there to everything")
  does not happen: the lot is already a cut [verified].
- The household kind is almost unused. Keep it, it costs nothing.

## 4. The static list

Shared records without the list, classes shared by the most lots (Sunset Valley played; the other worlds agree):

| Class | Lots sharing | References | What it is |
|---|---|---|---|
| `RepairableComponent+Tuning` | 57 | 102,021 | a static tuning instance held in a component field [verified for `ScratchableRepairable`: a private static field] |
| arrays under `PetSurfaceData`, `SitData`, `Seat` | 49-51 | 58,285 | per-class slot tables [inferred] |
| `ReactionBroadcasterParams` | 24 | 423 | tuning parameters [inferred] |
| `PlantDefinition` | 22 | 1,208 | plant tuning [inferred] |
| interaction `+Definition` classes | 8 | 47 | definition singletons, compared by reference [inferred] |
| lists under `FishingSpotData` | 6 | 125 | spawn tuning [inferred] |

Default list in the tool (`STATIC_DEFAULT`): `+Tuning`, `ReactionBroadcasterParams`, `PlantDefinition`,
`+Definition`, and collections first held by `PetSurfaceData`, `SitData`, `FishingSpotData`, `Seat`.

A copy at page-in would be wrong for the definition singletons and wasteful for the rest, and `null` would strip an
object of its tuning. So the token must resolve to the **live static object**: kind "static", keyed by the declaring
type and field (or by the class's own lookup key). How each class is resolved is P2 work; the list has to be checked
class by class there, and any class added later needs the same check.

## 5. Inbound holders

References to lot objects from outside the page, by holder kind (references / lots; played, static list arm):

| Kind | Sunset Valley | Bridgeport | Isla Paradiso | Main holders |
|---|---|---|---|---|
| world layer | 624 / 22 | 377 / 15 | 410 / 18 | spawners and the things they spawned (both directions, through the disposed event), street performance tips and jigs, world-lot alarms on urnstones and marine spawners |
| Sim | 54 / 9 | 338 / 37 | 367 / 14 | `SimRoutingComponent` and portal route actions on doors, elevators and houseboat jigs (316 references on 6 Isla Paradiso lots), a Sim's car, mailbox interactions |
| SimDescription | 13 / 4 | 18 / 2 | 23 / 2 | `CASSupernaturalData` on a window or candle, career and skill records |
| other lot | 8 / 4 | 15 / 2 | 41 / 3 | cooking process and buffet table records |
| global (static variable) | 5 / 1 | 10 / 2 | 6 / 3 | - |

- **Global managers are almost absent** (5-10 references per world). The worry of docs/007 B3 (no choke point for
  inbound references) is small in practice: a lot's alarms and reaction broadcasters sit in its own `Lot+SavedData`
  record, which is listed in the lot's group data and therefore inside the page [verified]. Consequence for P2: the
  page carries the lot's alarm manager; the resident lot shell must drop and re-take it. (corrected 2026-11-26: no group record in a page, `Lot+SavedData` stays resident; docs/016 §6 item 4)
- Fresh saves have almost none: Sunset Valley 34 references, Isla Paradiso 24, Bridgeport 72.
- Households hold no lot object directly.

Shared owned records that the static list does not cover (played): rabbit hole and shell map tags held by a Sim's
disposed-event handlers (13-19 lots, pinned anyway), role records `Bartender`, `Bouncer`, `Pianist` shared with the
NPC's description, the role manager and its alarms (12 Bridgeport lots), `OccultVampire` (4-9 lots), `ProSports` and
`Celebrity` career records, a `ReactionBroadcaster` shared with a Sim's buff, routing adaptors of a routing Sim, and on
the active household's lot the dream nodes, genealogy and shared family inventories (one lot per save).

## 6. Pinned-lot candidates

| Save | Pinned | Bytes | Why |
|---|---|---|---|
| Sunset Valley played | 16 | 1.76 MB (10%) | 14 rabbit hole lots, 2 homes with an urnstone |
| Bridgeport played | 29 | 5.68 MB (32%) | rabbit holes and subways, venues with role records (bars, clubs, museum; role records are shared on 12-13 lots), urnstones |
| Isla Paradiso played | 19 | 3.20 MB (17%) | 13 rabbit hole and resort tower lots, 2 urnstone lots, 4 houseboat or home lots with 50-124 inbound references from routing Sims |

docs/012 §4 expected 10-15 per town; measured 15-16 for Sunset Valley and Isla Paradiso, 21-29 for Bridgeport.
Names per save are in the tool's summary and in `<save>-lots.csv`.

Two corrections to the pinned and resident class lists:

- `WorldBuilderDataObject` is on 95 of 119 Isla Paradiso lots. It cannot pin a lot; it has to be a resident object
  inside a paged lot (an object token from the page's point of view) [verified count].
- Vehicles are not a pin class by themselves: a parked car has no inbound holder except its owner Sim's object.

## 7. What this changes in docs/007 and docs/012

| Item | Change |
|---|---|
| docs/007 §3 token table | add kind `static`; `null` has no user yet |
| docs/007 finding 6 | `Lot` is not a path out of the page (EA's formatter writes the id) |
| docs/007 P2 | page content = lot object list + group record (with `Lot+SavedData`) + inventory objects from the groups without a lot record (corrected 2026-11-26: no group record in a page; docs/016 §6 item 4) |
| docs/007 P4 selection | not pageable while a Sim object refers to a lot object; role venues and lots with spawner links need a rule (pin, or cut the spawner link with an object token on both sides) |
| docs/012 §4 pinned lots | add role venues; drop `WorldBuilderDataObject` as a pin reason |
| docs/012 budget | pageable share of lot content: 41-73% (fresh, static list), 68-86% with far Sims; the docs/012 row for O7 assumed all far lots [inferred there] |

## 8. Limits

- Bytes are file bytes, not memory.
- "Far" cannot be told offline; every lot was tested, the active household's home included.
- References inside saved task stacks are not seen. An object with a saved stack is resident by docs/007 anyway.
- The static list is a judgement by class name and sharing pattern; one class is verified.
- Holder kinds are first-come labels; the counts of references and lots are exact.
- One of 134 Sunset Valley object lists has 9 more heads than its stored count (pattern matches inside a record).
- Three EA worlds, two saves each, one harness household. No store or mod objects with their own formatters.

## 9. Claims

| # | Claim | Tag |
|---|---|---|
| V-013-1 | The script stream parses in full with the rules of the reader (type codes, compressed integers, .NET string prefix, formatters): 0 failed records in six saves | [verified] |
| V-013-2 | An object's script component record in `0x4D1A5589` is class name, flag byte, script index; the class at that index equals the name for every object | [verified] |
| V-013-3 | `Lot` references are written as a lot id by EA; about 10,000 per world | [verified] |
| V-013-4 | A lot's `Lot+SavedData` (alarm manager, broadcaster lists, puddle, fire, laundry and tomb room managers) is listed in its group data record | [verified] |
| V-013-5 | Inventory contents are saved in object groups without a lot record and point at their container's `Inventory` record | [verified] |
| V-013-6 | Sims are saved in a group without a lot record, not in the lot they stand on | [verified] for the six saves |
| V-013-7 | Clean share with the four token kinds only: 8.5-28.6% of lots | [verified] under the definitions of §1 |
| I-013-1 | The classes on the static list are static data that a token can resolve to the live object (corrected 2026-11-26: a copy inside the page is what vanilla does at every load and definitions built with args are copy-safe; no class fails both, docs/016 §2, V-016-9) | [inferred]; verified for `ScratchableRepairable`'s tuning |
| I-013-2 | Fresh saves model far lots of a large world | [inferred] |
| I-013-3 | File-byte shares carry over to memory shares | [inferred] |

## 10. Open

1. Per class on the static list: where the live object comes from at page-in (P2).
2. Spawner links to world layers: token on both sides, or keep spawners' products resident.
3. References in saved task stacks (needs the task state format).
4. The same census on the stitched 4096 m world once it has a save.
