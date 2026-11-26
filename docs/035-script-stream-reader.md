# 035 Our own script stream reader (split of the last whole page-in stall)

2026-11-26. Built, offline self-checks run, no game run. Follows docs/023 §9.9 (the managed read of one script stream is the
one page-in step loader A cannot slice: 4-20 ms per ordinary lot, 20-150 ms per dense lot [inferred]) and §9.10 (loader A as
built). Page format: docs/020.

Switch: `[PagedLots] OwnReader=0` (default off), `ReaderK=64`, `ReaderBudgetUs=2000`; needs `LoaderA=1`.
Queue: `atlas-stream-reader-1126` on s3 branch `feature/atlas-stream-reader-1126` (dry-run only).

Claims are marked **[verified]** (read in the binary or the managed assemblies, or measured offline on recorded streams),
**[inferred]** (follows from what was read, not seen run) or **[synthetic]** (shown on streams we wrote from the format).
No EA code is quoted here; the format is described in our own words.

## 1. Where the stream comes from

- The script state of one lot page (and of a whole world save) is resource type `0x06B981ED`, instance 1, in the package;
  in saves and pages it is RefPack-compressed (DBPF compression `0xFFFF`) **[verified]** on 3 saves (§5.3).
- EA's per-lot load (`0xC70320`, script begin `0x94FF00`, docs/016) hands the opened stream to the managed
  `ScriptCore.LoadSaveManager.BeginLoadObjects(uint stream, uint nativeReader)` (private static; native host method
  `+0xE8` = `0x769B80` invokes it) **[verified]** (managed assembly read; caller from docs/023 §9). That method sets the native
  reader static, builds a new `PersistReader`, reads the whole stream in one call, then looks up the `TaskStateCollection`
  record **[verified]**.
- The managed stream reader reads integers by a raw native read of the value's size (`StreamHost_ReadInt 0x7752C0` zeroes the
  int, then reads `size` bytes through the stream vtable `+0x30`), so values are little-endian; the native handle cache at
  `[0x11D6838]` / `[0x11D683C]` confirmed **[verified]** (capstone, Steam 1.67).

## 2. The format (our description)

### 2.1 Header

Seven 32-bit fields: version (EA accepts 1280..1535), tag `1397375567`, class count, record count, class table offset,
record offset table offset, resource key table offset **[verified]** (managed read; `tools/lot-census.ts` parses the same
layout over 6 saves with 0 failed records, docs/013).

### 2.2 Encodings

- Compressed signed and unsigned ints (7 bits per byte), plus one "broken" compressed int form EA kept for old streams that
  skips three bytes per continuation **[verified]** (managed read).
- Strings: .NET 7-bit length + UTF-8 **[verified]**.
- References: 1-based 32-bit record index, 0 = null **[verified]**.

### 2.3 Class table

Per class: an encoded type (tags: 0 name, 1 pointer, 2 by-ref, 3 vector, 4 compiler-nested, `0x10 + rank` array,
`0x20 + k` generic with k arguments), then a compressed field count (-1 = no field list) and (name, type code) pairs
**[verified]** (managed read; our parser binds all 2034-2115 classes of the 3 recorded streams).

### 2.4 Type codes

0 Null, 1 ObjectRef, 2 Boolean, 3 Byte, 4 Char, 5 DateTime, 6 Decimal, 7 Double, 8 Int16, 9 Int32, 10 Int64, 11 SByte,
12 Single, 13 UInt16, 14 UInt32, 15 UInt64, 16 ObjectInst, 17 ArrayInst, 18 TypeInst (zero-based), 19 broken protected
ObjectInst, 20 ExternalObject (group marshaler), 21 broken EnumInst, 22 protected ObjectInst, 23 EnumInst, 24 MethodInst,
25 ResourceKeyInst, 26 TypeInst (one-based) **[verified]**. Protected bodies (19 / 22) are a length, then class index and
fields, with no code byte **[verified]** (a wrong first draft failed on every recorded stream; fixed, then 0 failures).

### 2.5 Records and the resource key table

The record offset table gives each record's start; EA keeps records and offsets in 256-entry sub-tables **[verified]**.
Resource key table entries are (u32 type, u32 group, u64 instance) **[verified]**.

### 2.6 Fast fields

EA reads a class's leading primitive fields natively (`Serializer_LookupFieldOffsets 0xD82B80`, size table `0xD82C08`, jump
table `0xD82BF4`): Bool / Byte / SByte 1 byte, Int16 / UInt16 2, Int32 / UInt32 / Single 4, Double / Int64 / UInt64 8. Char,
DateTime and Decimal are not fast **[verified]** (capstone). `Serializer_ReadFastFields 0xD82C20` returns a byte, so the
managed "stop when negative" check after it never fires **[verified]** (capstone).

## 3. EA's reader semantics that ours must match

- Two passes over the records, both backward (n-1 .. 0), each record in its own try/catch **[verified]** (managed read).
- Precreate: objects, arrays, strings and boxed values come into existence. Create: the record's offset is set to -1, then
  fields, elements and collections are filled **[verified]**.
- A reference to a record whose table entry is still null and whose offset is >= 0 precreates it on the spot; the create
  pass retries a constructor that failed in precreate **[verified]**.
- Field assignment: read the value, check it against the field type (unwrapped `Nullable`, or enum coercion), set it; an
  exception is swallowed per field **[verified]**.
- Formatters: string (precreate reads, create reads only if still null); `List` / `Queue` / `Stack` / `ArrayList`
  (precreate makes the empty collection; create reads a reference to a `T[]` record and adds, Stack in reverse);
  `Dictionary` / `SortedList` (compressed count, then key and value with EA's static code per generic argument, 16 / 17
  read as 1; added only if both are non-null) **[verified]**.
- `Hashtable` reads keys by forcing them live (a recursive create), `IPersistable`, delegates, other gameplay formatters and
  group marshalers (code 20, e.g. Atlas `PageToken`) run arbitrary code: our reader leaves them to EA (§4.2) **[verified]**
  that they exist, **[inferred]** that leaving them to EA is the only safe choice.

## 4. Design

### 4.1 Core (`mods/atlas/src/StreamReader.cs`, no EA types)

Stages: header, classes, validate, precreate, create, ready (or fallback). `Step(K, budgetUs)` advances at most K records
(or K units of a long array) and stops at the budget; any state is resumable at every record boundary **[synthetic]**.

- **Validate** parses every record without running anything and classifies it: ours, fix-up, or unknown. An unknown code,
  a damaged record or a bad tag ends in **fallback before any constructor runs** **[synthetic]**.
- **Precreate / create** follow §3 for our classes, in EA's order, into tables laid out as EA's.
- **Fix-ups**: a class is a fix-up when EA would run its own code for it: delegates and `MethodInst`, `IPersistable`,
  `Hashtable`, any formatter we do not model, group marshalers, fields with a load method, a field table we cannot match.
  A slot of ours that points at a fix-up record is patched in the final step; a list-like whose source array is a fix-up
  (or sits higher and is still pending) is deferred; a dictionary with fix-up targets is deferred. A reference we cannot
  patch later (inside a value type) or a dictionary copying a value record at a lower index sends the stream to fallback.
- **Constructor census** (`SrCtorCensus`): a class is built early (before EA's call) only when a static IL scan proves its
  parameterless constructor, the base constructors and own-chain methods it calls, and the type initializers on its
  chain safe: no static store (a type initializer may set its own statics only), no static field address, no delegate,
  no indirect, `jmp` or virtual call, and no call outside the class chain except `object`'s constructor, `System.String`
  and the mscorlib collections. Anything else, or IL the scan cannot read or resolve, is a fix-up: EA builds it inside its
  own call, as without our reader. **[synthetic]** on 9 test classes (§5.1); its effect on the real fix-up share is only
  seen in game (`atlas:reader ready` lists `constructor census` among the fix-up reasons); offline coverage on recorded world streams in §9 (51.0% of census records pass today).
- **Late fallback**: a fault after precreate began (constructors of census-safe classes already ran) logs
  `atlas:reader late-fallback` (not `fallback`); the objects built so far are dropped and EA reads the stream. The queue
  forbids it.
- **Finish** runs inside EA's call: the engine precreates fix-up records backward, then one backward sweep where EA's own
  per-record code creates the fix-up and deferred records and our patches are applied.

### 4.2 Game binder and hook (`mods/atlas/src/ReaderGame.cs`)

- Classes are bound by EA's own `PersistedClass.Read` (reflection) on our byte copy, so type lookup, constructor choice,
  fast fields and formatter choice are EA's decisions; the formatter's runtime type name gives our kind **[inferred]**
  equal to EA's choice per class, checked only in compare mode (§6).
- `BeginLoadObjects` is swapped (FreezeSwap, the ts3fixes mechanism) before its first compile: at the `Instantiator`
  static constructor, again at startup-app and at world-load start. The hook takes our graph only when it is ready **and** the stream EA
  opened is byte-equal to ours; it then builds EA's `PersistReader` on our tables, sets the same statics EA sets, and runs
  Finish with EA's private `LoadObject` as the fix-up engine. Every other case (nothing armed, different bytes, the byte
  copy or the rewind throwing) calls EA's original body before any static is touched.
- `OwnReader=2` (test only): also EA's full read of the same bytes (with itself as the group reader while it loads), then
  a record-by-record deep compare (references by record index); `atlas:reader compare-result ... PASS/FAIL`; a throw in
  EA's full read or in the compare is counted and the result is FAIL. Refused at start (logged `atlas:reader refused`,
  switch off) unless `[PagedLots] TestHarness=1`, which only harness queues set.

### 4.3 Native half (`native/atlas/streamreader.inl`)

Internal calls `OwnReader(what)`, `LoadAState()`, `ScriptStream(byte[], cap)`: the stream bytes of the page loader A's W1
checked (`la.page`; the file must still have W1's length and CRC-32, else `stream-refused`), DBPF index lookup and
RefPack decode. Nothing writes game memory. Stream bytes the script half never took are freed on loader A abort and world
quit (`atlas:reader dropped`, counted). The switches are read in loader A's install (Atlas main's patch registry runs it after the internal calls are registered); until then `OwnReader(5)` reads 0 and the script half keeps the hook uninstalled and asks again at the next install point (startup-app, world-load start). RefPack self-check at start when the
switch is on (a failure turns the switch off) and as `AtlasReaderSelfCheck` for rundll32.

### 4.4 Inside loader A

While loader A waits at its call stage (`la.state == 2`), `PagedLots.LoadA`'s tick loop runs one reader slice per tick
instead of `LoadAStep`. While a save is starting or writing (`SaveGameInProgress`, or loader A latched by the save
bracket) the reader does no work and loader A's call waits for the save as before; the read resumes after. Only a
household, selected or unknown-scope Sim near or referring to the lot (a hurry) finishes the read in one tick. When the
reader is ready (or fell back), `LoadAStep` makes EA's call as before. Abort and world quit drop a prepared graph.

### 4.5 Household rule

The reader runs only inside `loadA`, which only pages in the dropped non-household lot after loader A's and the probe's
refusals (household, unknown scope, near or referred to by a Sim). It changes who reads the bytes, not which lot loads.

### 4.6 Logging

`atlas:reader <code> lot=0x<id> ...`: start, self-check, hook, begin, ready (ticks, worst tick, stage ms, fix-up classes
by reason), consumed (finish ms and counts), fallback (record and reason), mismatch, unused, fault, compare, summary
(session counters: runs, ready, consumed, fallback, mismatch, unused, faults, compare diffs, worst tick, lines
suppressed). First 5 lines per code, then counted; per-tick trace only with `Verbose=1`.

## 5. Self-checks (offline, `node tools/stream-reader-check.ts [--asi native/atlas/out/atlas.asi] [--save <folder>]`)

### 5.1 Synthetic **[synthetic]**: PASS 59 checks (47 before the census work of §9)

Streams written from the format (§2) against an independent recursive model of EA's two passes (§3): round trip; resume at
K = 1, 2, 3, 7 and budget 0 (identical result at every record boundary); fix-ups (delegate records, IPersistable, patches,
list and dictionary deferral, constructor failing once); fallbacks on codes 200, 4 (Char in an unexpected place), 6, 27,
bad tag and a damaged record, each with no constructor run. Mutations of the reader that the suite catches: no list
deferral, no constructor retry, no dictionary deferral, no fix-up precreate, no precreate pass, forward create order.
Constructor census: 3 safe shapes (base chain with collections and own method, type initializer setting its own static,
value type) and 6 unsafe ones (static store, counter, delegate, outside call, virtual call, type initializer calling out).
The driver also self-tests its own log regexes and refuses `--asi` outside `native/atlas/out`.

### 5.2 Recorded streams **[verified]** (validate stage, structural binder; no game DLL, no constructors)

| Save (world stream) | Records | Classes | Ours | Fix-up records | Time |
|---|---|---|---|---|---|
| Bridgeport | 302,642 | 2,115 | 88% | 34,608 | 2.0 s |
| Isla Paradiso | 203,898 | 2,096 | 86% | 27,847 | 1.8 s |
| Sunset Valley | 271,006 | 2,034 | 89% | 29,448 | 2.1 s |

All three validate with no unknown record. Largest fix-up groups: `ItemTestFunction` delegates (10.6-11.2 k),
`ProcessEventDelegate` (2.7 k), `Dictionary<PartArea, PartData>` (2.4-2.8 k, its value type is ambiguous offline),
`Dictionary<Sim, ...LaneInfo>`, `Dictionary<SimDescription, float>`. Offline, zero-field formatter classes (44-52) are
learned by retry; in game EA's own class read decides them.

### 5.3 Native RefPack **[verified]**: PASS on 3 saves

The native decode of each save's script stream equals node's decoder (`tools/world-stitch.ts`) in size and CRC-32
(9,454,329 / 6,990,547 / 8,402,032 bytes), plus a hand-built vector and two damaged copies.

## 6. Queue (s3 `feature/atlas-stream-reader-1126`, from `feature/atlas-p0-load-1126`)

`tools/harness/queues/atlas-stream-reader-1126.json`, repro `atlas-stream-reader-sv`, Sunset Valley: inspect, then two loader A
page-ins (cold, warm) on each of three pageable lots (small, median, dense), verify after each, clean. Three arms, in
this order: `OwnReader=2` (compare; its failure stops the queue), `0` (baseline), `1`. Arms 1 and 2 require
`run: our graph` six times and forbid `fallback`, `late-fallback`, `mismatch`, `unused`, `fault` and `stream-refused`;
arm 2 sets `TestHarness=1`. `extraAsi` pins `game-copy/atlas-stream-reader/atlas.asi` by sha256; mod set
`atlas-stream-reader`; build read back by the hook line (`reader-1`). Census (`verify objects`) and timing (`atlas:loadA call`,
`atlas:reader ready`) compared across arms from atlas.log. Dry-run clean; not run.

## 7. Gaps and risks

1. **No EA-equality on real page streams yet.** No page file exists on disk (the P1 probe has not run), so equality with EA's
   reader on real per-lot streams is only checkable in game (arm `OwnReader=2`). The world streams prove the parser, not the
   graph.
2. Binder by reflection **[inferred]**: `PersistedClass.Read` on a byte copy, then `LoadObject` on EA's reader with our tables.
   A member renamed in another game version makes the hook refuse (logged), never half-run. The native addresses of §1-§2
   were read on Steam 1.67; the reader patches none of them (it only reads the stream bytes and uses managed reflection),
   so docs/034's EA app 1.69 map needs no entry for it [inferred].
3. The swap must land before `BeginLoadObjects` compiles **[inferred]** that the `Instantiator` static constructor (or the
   startup-app or world-load-start event, tried next) runs before the first world load, and that loader A's install (the
   region store gate's release) comes before one of them; if the release comes later the hook is never installed and EA's
   read stays (no `atlas:reader hook` line); if the method is already compiled, the hook line says `REFUSED already compiled` and EA's read stays.
4. `FastStreamReader.ToArray()` on EA's handle stream for the byte compare **[inferred]** to read the whole stream and leave
   it seekable; if it throws, the hook treats it as a mismatch and runs EA's read.
5. Constructors of our classes run over several ticks before EA's call. Proven: only classes passing the constructor
   census (§4.1) are built early, so no early constructor stores a static, makes a delegate or calls code outside its
   class chain, mscorlib collections and `String` **[synthetic]** on the test classes. Not proven: that the census reads
   every game class's IL the same way the game's Mono runs it (it is a scan of IL bytes, not of the compiled code), and
   how many classes it moves to fix-up in game (offline: §9, half of the census records).
6. Fix-up share (11-14% of records on world streams) still runs inside the call; per-lot pages are expected to carry fewer
   delegates **[inferred]**. Build B (worker read, docs/023 §9) reuses this reader.

## 8. Tips for the next agent

- Run `node tools/stream-reader-check.ts --asi native/atlas/out/atlas.asi --save <.sims3 folder>` after any reader change; it
  takes ~10 s per save.
- Start the queue with arm `own2` first when it runs: a compare FAIL names the record and field.
- Fallback reasons in `atlas:reader fallback` point at §4.1 rules; add the case to the synthetic suite before changing the
  reader.
- After a census rule change run `node tools/ctor-census.ts --dlls <script dll folder> --save <.sims3 folder> ...` (§9).

## 9. Constructor census coverage (offline, 2026-11-26)

Tool: `node tools/ctor-census.ts [--dlls <folder>] [--dll <mod dll>]... [--save <.sims3 folder>]... [--csv <file>]`
(`tools/ctor-census/CtorCensus.cs`, compiled with `StreamReader.cs` and the stream reader test, x86, .NET Framework). It
validates each recorded world stream with the structural binder of §5.2, resolves every saved class against the game's
script DLLs (types and IL are read only; no game method or type initializer runs) and runs `SrCtorCensus` on it under a
ladder of rule sets. `SrCtorCensus.Detail(t)` now names the first refusal (the innermost instruction and member). With no
arguments the tool runs its self-test: a synthetic stream of known classes through the same counting path, **PASS 11
checks** (one expected pass count per ladder level, root and target parsing). The stream reader suite grew to **PASS 59
checks** (12 new census cases: refusal details and each new rule on and off).

Inputs: the game's Steam 1.67 script DLLs (ScriptCore, SimIFace, Sims3Metadata, Sims3GameplaySystems,
Sims3GameplayObjects, Sims3StoreObjects, UI). The EP/SP code ships inside those same assemblies (no separate EP
assemblies exist) **[verified]**: every saved class of the three aged worlds resolves except 1 record. The 28 NRaas
assemblies of our compat mod sets were censused DLL-wide only: no NRaas class is saved in the three test saves **[verified]**
(0 unresolved apart from that 1 record). Saves: the aged `Baseline-SV`, `Baseline-IP`, `Baseline-BP` world streams
(277,519 / 212,746 / 302,642 records; SV and IP were re-saved since §5.2).

### 9.1 Record categories (all three streams, 792,907 records) **[verified]** (offline)

| Category | Records | Share | Census? |
|---|---|---|---|
| No constructor (arrays, boxed values, enums, type records) | 245,850 | 31.0% | no |
| Formatter classes (string, List, Queue, Stack, ArrayList, Dictionary, SortedList) | 223,998 | 28.3% | no (EA's formatter choice) |
| Fix-up already (delegates, formatter bodies, group tokens, ambiguous dictionaries) | 96,282 | 12.1% | no |
| Plain and value classes: census decides | 226,776 | 28.6% | yes |

### 9.2 The ladder (cumulative rules; L0 is what the game runs today)

| Level | Rule added (`SrCtorCensus.Rules` bit) | Census records passing | Share of census | Our reader builds (no ctor + formatter + pass) |
|---|---|---|---|---|
| L0 | game rules | 115,688 | **51.0%** | **73.8%** of all records |
| L1 | strict statics (1) | 114,177 | 50.3% | 73.6% |
| L2 | intrinsics `InitializeArray`, `GetTypeFromHandle` (4) and System.dll `System.Collections.Generic` (8) | 138,110 | 60.9% | 76.7% |
| L3 | pure callees (2) | 143,893 | 63.5% | 77.4% |
| L4 | type initializers already run (16) | 174,241 | 76.8% | 81.2% |
| L5 | own delegates (32) | 205,099 | **90.4%** | **85.1%** |

Per stream at L0 / L5: SV 50.7% / 91.1%, IP 49.3% / 89.7%, BP 52.8% / 90.5% of census records. So today half of the
census records (14.0% of all records) become fix-ups because of the census, which takes the "ours" share of §5.2 (86-89%
before the census) down to 73.8%.

What each rule means and why it is safe or not:

- **L1 strict statics** closes a gap of the game rules: a constructor may read another class's static (`ldsfld`), and that
  read runs that class's type initializer early, which the game rules do not check. Strict mode requires that type
  initializer to pass the type initializer rule. Cost: 1,511 records (0.7 points) **[verified]** offline. Recommended for
  game (strictly safer).
- **L2 intrinsics and System collections**: `RuntimeHelpers.InitializeArray` (array literal in a type initializer) and
  `Type.GetTypeFromHandle` (`typeof`) are native but write nothing outside the new array; `Queue<T>` and the other
  `System.Collections.Generic` classes of System.dll are the same kind of collection as mscorlib's **[inferred]** (no IL of
  EA's runtime build read for them). +23.9 k records.
- **L3 pure callees**: a non-virtual, non-native call outside the class chain passes when the callee and its class's
  type initializer pass the same scan (with strict statics). +5.8 k records.
- **L4 type initializers already run**: the largest single block at L0 is type initializers (94.9 k records, 1,355
  classes): `GameObject`'s builds `EnvironmentMotive`s (25.9 k records, 910 classes), `Tuning`, `ReactionBroadcasterParams`,
  `DateAndTime`'s makes a delegate. A type initializer runs once per process; a lot page-in happens while the world is
  live, when classes with live instances (every object, component and Sim class) have run theirs **[inferred]**. Moving
  them early is then a no-op. In game this needs a per-class check that the type initializer has run (Mono's vtable
  `initialized` flag read by the native half; not built, Mono struct offsets in the s3 repo's Mono lane docs
  [inferred]); a class whose initializer has not run stays a fix-up. +30.3 k records.
- **L5 own delegates**: `GameObject`'s constructor binds `IsThisObjectOfSameType` to `this` and stores it in its own
  instance field `TypeCompareDelegate` **[verified]** (IL read, names only). The pattern `ldarg.0; ldftn <chain method>;
  newobj <delegate ctor>; stfld <chain instance field>` runs nothing and publishes nothing. One rule for 1,077 classes,
  +30.9 k records.

### 9.3 Top failing classes at L0 (records over the three streams) **[verified]** (offline)

| Records | Class | First refusal | Passes at |
|---|---|---|---|
| 10,624 | `Autonomy.Motive` | type initializer: `InitializeArray` | L2 |
| 7,444 | `DreamsAndPromises.ActiveDreamNode` | type initializer: `GetTypeFromHandle`, then outside calls | L4 |
| 5,802 | `ObjectComponents.ScratchableRepairable` | type initializer: `Tuning..ctor` | L4 |
| 4,765 | `ObjectComponents.PetSurfaceComponent` | type initializer: `InitializeArray` | L2 |
| 3,873 | `Utilities.ListSorted<InventoryItem>` | constructor: unresolved generic method token | never (§9.4) |
| 3,843 | `ObjectComponents.ItemComponent` | type initializer: `GetTypeFromHandle` | L2 |
| 3,481 | `ObjectComponents.UpgradableComponent` | type initializer: `GlobalFunctions.CreateProductKey` | L4 |
| 3,395 | `Utilities.DateAndTime` | type initializer: delegate | L4 |
| 2,552 | `Objects.BookItemComponent` | type initializer of `ItemComponent` | L2 |
| 1,663 | `ObjectComponents.CleanableComponent` | type initializer: `ReactionBroadcasterParams..ctor` | L3 |
| 1,658 | `LifeEventManager+LifeEventActiveNode` | type initializer of `ActiveDreamNode` | L4 |
| 1,440 | `Objects.BookGeneral` | type initializer of `Book`; at L4 `GameObject` delegate | L5 |
| 1,349 | `Sims3.Gameplay.Inventory` | constructor: `CommodityInteractionMap..ctor` | L3 |
| 1,244 | `ScriptCore.EventQueue` | constructor: `Queue<T>`, then a delegate and a native call | never |
| 1,223 | `Socializing.Relationship` / `LongTermRelationship` | type initializer: `InitializeArray` / `DateAndTime..ctor` | L4 |
| 771 | `CAS.SimDescription` | constructor: `SimClock.CurrentTime` | never (§9.4) |

Refusal kinds at L0 (records): type initializer calling outside the chain 51.5 k, type initializer native call 37.9 k,
constructor calling outside the chain 7.6 k, unresolved token 6.6 k, type initializer delegate 3.5 k, virtual call 1.9 k.

Load hooks (`OnLoad`, `OnPostLoad` and similar) exist on classes with 104 k census records (`Motive`, components, doors)
**[verified]**. They are not a census matter: EA calls them after its load call whoever built the object, so they are
not a reason to refuse **[inferred]** from §4.2 (Finish runs inside EA's call). Native handles show up as refusals
(`native call`), mostly inside `ScriptCore` (`EventQueue_CreateEventQueueImpl`, `Thread.GetFastDomainInternal`).

### 9.4 What still fails at L5 (21.7 k census records, 2.7% of all) and what fixes it

| Records | Blocker | Fix |
|---|---|---|
| 11,360 (115 classes) | unresolved generic method tokens in `ListSorted<T>`, `GenericManager<,,>`, `PairedListDictionary<,>`, `ForgetfulList<T>` constructors: the token-only `Module.ResolveMethod` cannot resolve a member of a generic instance | per-class adapter: a reviewed verdict list for these 4 helper definitions (their constructors only build collections [inferred], to confirm in IL), or resolve with the class's generic arguments where the runtime offers that overload [inferred: EA's mscorlib does not, docs/035 §4.1] |
| 2,864 (29) | `static field address SimClock.sStartTime` (reading the sim clock: `SimDescription`, managers) | none: the value depends on when the constructor runs, and loader A runs while the sim clock moves; stays fix-up |
| 3,045 (82) | virtual calls, mostly `Skill.CreateSkillJournalInfo` (2.2 k, 43 skill classes) on `this` | adapter: devirtualize a `ldarg.0; callvirt` to the own type's override and scan that; not built |
| 2,692 (33) | native calls (`EventQueue` 1.2 k, `ScriptCore` threading) | none; stays fix-up |
| 1,220 (60) | call depth over 6 (`ScriptObject..ctor` chains, `Thread`) | raising the depth limit to 8 would decide them; cost only offline time |
| 440 (3) | real static stores (`Sim.sNumberOfActors`, `Mailbox` alarm) | none: correct refusals |

Per DLL (unweighted, every concrete class with a parameterless constructor and every value type), L0 / L5:
Sims3GameplaySystems 40.4% / 49.5% of 7,639; Sims3GameplayObjects 23.1% / 60.3% of 9,108; Sims3StoreObjects 39.6% /
49.4%; ScriptCore 49.5% / 56.4%; SimIFace 68.1% / 96.2%; Sims3Metadata 61.8% / 98.5%; UI 72.1% / 74.8%. NRaas (28
assemblies, compat sets, DLL-wide only): 24-62% at L0 for most mods (ErrorTrap 93.1%), +2 to +19 points at L5;
MasterController 29.6% / 32.9%. No NRaas class is in the test saves, so these do not weight the coverage.

### 9.5 Status and next steps

- In game the rules stay at L0: the new rules are only switched on by the offline tool (`SrCtorCensus.Rules`), so the
  reader's behaviour is unchanged. Proposed order: L1 + L2 + L5 into the game rules (static proofs, no runtime check needed;
  offline L1 + L2 add 22.4 k records over L0, L5 adds 30.9 k on top of L4, its gain without L3 and L4 is not measured), then L4 with the native "type initializer has run" check, then L3. Each step
  needs the `OwnReader=2` compare arm to PASS before it ships.
- Offline only: the census reads IL bytes as the .NET Framework resolves them; the game's Mono and its mscorlib may
  resolve some tokens differently (gap 5 of §7 stays open until the compare arm runs).
- Per-lot page streams (not world streams) may weight classes differently; rerun the tool on page files once the P1 probe
  has written them.
