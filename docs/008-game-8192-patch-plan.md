# 008. 8192 m worlds: patch plan for the game and CAW (2026-11-26)

**Status 2026-11-26: B1, B2 (game side) and B3 are built into `atlas.asi` behind `[World8192] PhysicsRoot`, `PaintIndex`, `Routing`, each off by default, not run in the game yet: docs/026.** B4 stays a world file check, B5 an ini line, B7 (CAW) is open. docs/026 also corrects B2: the index is joined at two reader sites (`0xC23BD4`, `0xC23F4A`), the second reader branches on the version, and the wide format is defined there (two extra index bytes after the flag byte).

Static design only: no game run, no CAW run, no code. Follow-up to docs/006 (game limits) and docs/005 (CAW side).
New reading for this doc: capstone disassembly of our Steam 1.67 `TS3W.exe` copy (image base `0x400000`); CAW
addresses are taken from docs/002 and docs/005 and were not re-read. EA 1.69 not checked. No decompiled code or EA
bytes are quoted.

Tags: **[verified]** = read in the disassembly in this pass or in docs/006; **[verified NNN]** = verified in that
doc, not re-read; **[inferred]**.

Delivery rule for every patch below: **nothing on disk is edited.** Game patches are applied in memory by the
Atlas ASI at process start (same injection model as the sims3-modernization mod), each behind an ini switch that
is off by default and acts only when the loaded world is larger than 4096 m. CAW patches are applied in memory by
a proxy DLL placed next to a *copy* of CAW (docs/005 §6 route B becomes "proxy" instead of "edit the copy").

## 0. Correction to docs/006: the routing limit is 14 bits, at 4096 m

docs/006 row 5 (from docs/320) put the routing chunk index at 16 bits (8192 m). Read again now:

- The planner's search node keeps its waypoint reference in one 32-bit field at node `+0x4C`:
  **chunk in the low 14 bits, waypoint in the next 10, 8 flag bits on top.** Writer: `0x6213E9..0x621422`
  (fn `0x621210`). Readers that mask with `0x3FFF` and shift by 14: `0x63DC60`, `0x654E83`, `0x655514`,
  `0x65C47C`, `0x65C786`, `0x65CA9B` [verified].
- 14 bits = 16,384 chunks = 128 x 128 chunks of 32 m = **4096 m exactly**. So 4096 m still fits (docs/006 verdict
  stands), and it is the fourth limit that sits exactly there. Above it the chunk number is cut and the planner
  reads the wrong chunk.
- The file's neighbour references are chunk-relative (3 bits per axis, minus 3) and are resolved with 32-bit math
  in `0x654790` (`0x654B23..0x654B46`) and `0x66CF40` (`0x66D048..0x66D06F`), but with **16-bit registers** in
  `0x621210` (`0x6212D6..0x6212FE`) [verified]. 16 bits hold 65,536 chunks, so that site is good to 8192 m and
  wraps above.
- The other 16-bit forms (`chunk << 16 | waypoint` map keys, the `0xFFFF` marker) are [verified 99]; the marker
  collision at chunk 65,535 stays [inferred].
- The 32 m chunk size is not a file field: 32.0f is referenced 25 times and 1 / 32 six times inside
  `0x620000..0x680000`, in about 20 functions [verified count; what each site means is unread].

docs/006 row 5, its blocker list and claim I-006-2 are corrected in the same commit.

**Corrected by docs/010 (static pass, same day):** the field is in the lot portal record, not in the planner's
search node; there are 10 pack / unpack sites, not 7 (two more writers, one more reader); and the constant count
is 45 with the world-side functions. See §7.

## 1. Patch table

Effort = wall-clock for an agent with Rodney's help; game and CAW runs are listed apart in §4.

| # | Blocker | Method | Sites | Side effects | Test | Effort | Order |
|---|---|---|---|---|---|---|---|
| B1 | Physics quadtree root 4096 m | **In-memory data write** of the f32 at `0xFEFBCC` (to 8192.0, or the next power of two above the ini value `WorldMax`), done at ASI load. Not a hook | constant `0xFEFBCC`, only reader `0x682337` [verified]; tree build `0x681A70`, depth 11 fixed (`0x681B2F`) [verified]; insert test `0x6818F0` [verified] | leaf doubles from 4 m to 8 m: more shapes per leaf, slower ray tests [inferred]; worlds up to 4096 m untouched because the switch is off | reject counter (tree `+0x14`) stays 0 after load; click-pick an object past 4096 m | build 30 min; static follow-up 30 min | 1 |
| B2 | Paint tile index, 2 bytes | **Wider index under a new format version** (§2.2): hook in the reader at `0xC23BD4`, mirror in the game saver `0xC22A70`, mirror in CAW's writer `0x101F0DE0` | reader `0xC23BD4..0xC23BE6`, tile count `0xC23880` [verified]; header `0xC21A20`, saver `0xC22A70` [verified 320 / inferred mirror]; CAW `0x101F10E0` / `0x101F0DE0` [verified 005] | a wide-format world shows no paint in a game or CAW without the patch (must be a clean refusal, §2.2) | generator writes a wide map with one marked tile in each quadrant; read back in game by a paint query at four points; CAW save and reopen | static 1 h; game hooks 1-2 h; CAW hook 1-2 h | 3 |
| B3 | Routing node chunk field, 14 bits (§0) (corrected 2026-11-26: portal record field, 10 sites; docs/010 §1, §1.1) | **Decide after a 2 h static pass** between: (a) move the flag byte out and widen chunk to 16 bits at the 7 sites; (b) 64 m chunks; (c) one graph per 4096 m region. Plan assumes (a), falls back to (c) | writer `0x6213E9..0x621422`, readers `0x63DC60`, `0x654E83`, `0x655514`, `0x65C47C`, `0x65C786`, `0x65CA9B` [verified]; 16-bit resolve `0x6212D6..0x6212FE` [verified]; chunk size sites [verified count] | (a) every reader of the flag byte must move too (unread); (b) four times the waypoints per chunk against a 10-bit waypoint field and 16-bit record offsets; (c) cross-region paths need a top-level search (streaming design) | offline: the sims3-modernization routing model (its docs/676) on a generated 8192 m graph; in game: one Sim routed across x = 4096 and across z = 4096, routing fail-fast on | static 2 h; build (a) 3-6 h; (c) is part of streaming | 4 |
| B4 | Road resource 16-bit list counts (corrected 2026-11-26: six u16 counts in the file, combined link id binds first; docs/004 §3.7) | **No game patch.** World file check in the stitcher / generator: refuse a world with a list of 65,536 or more | loader `0xB80E40`, counts at `0xB810C5`, `0xB811DE`, `0xB8131C`, `0xB81439`, `0xB81559`, `0xB816AC`, `0xB81C8E` [verified] | none | check self-test with a 65,536-entry list | 30 min | 2 |
| B5 | Scene quadtree left at 2048 m | **ini line**, no patch: `SceneQuadTree=8192,512,8`; unbounded later: hook after `0xEC9D4E` | `0xEC9D23..0xEC9D4E` [verified] | one more tree level: memory and walk cost [inferred] | far-corner camera pose, frame time with and without the line | 15 min | 1 |
| B6 | Memory | streaming, §3 | - | - | free address space line after load, per package | see §3 | 5 |
| B7 | CAW at 8192 m | proxy DLL in a CAW copy, §2.5 | docs/002, docs/005 | - | CAW harness (docs/007 owner: CAW harness doc) | 3-5 h | with B2 |

### World file rules that replace patches

Same as docs/006 §1 (origin (0, 0), WTXT grown, nothing on the last metre row), plus: road lists under 65,536
(B4); until B3 lands, **no routing waypoints in a chunk with index above 16,383**, i.e. none past z = 2048 m in an
8192 m wide graph, because the index is row x width + column (`0x654B26`). That makes the first test world
"terrain everywhere, town in one corner strip".

## 2. Per blocker

### 2.1 B1 physics root: data write, not a hook

- The tree is built by `0x6822B0` (the only caller of `0x681A70`), called from `0x686AA0`, called from `0x687310`.
  `0x687310` has no direct caller: it is slot 4 of the physics system service's vtable (table `0xFEFE0C`, set in
  the constructor at `0x686E27`), and it allocates the object tagged `Physics/PhysicsSystemService/PhysicsWorld`
  [verified].
- Whether slot 4 runs once at start or once per world load was not settled. [inferred] once at service start,
  before any world is read, because nothing on the path takes a world or reads the world object.
- That decides the method: a hook at `0x682337` that asks for the world bounds would find no world. A data write
  of `0xFEFBCC` at ASI load works in both cases, and the constant has one reader, so nothing else changes.
- Value: power of two (the tree halves it 10 times). 8192.0 for an 8192 m world. An unbounded world needs the
  root re-built on a world change, which is a later package.
- Open: what a rejected shape breaks (query side `0x68115A`); needed only to write the test, not the patch.

### 2.2 B2 paint: wider index, new version, safe refusal

Options:

| Option | What changes | Verdict |
|---|---|---|
| W: 4-byte tile index under a new version byte in the format tag | reader, game saver, CAW writer | **chosen**: three small sites, data stays one resource |
| T: 32 m tiles | the loader accepts 16 x 16 only (`0xC239EE` [verified 320]); tile payload size changes everywhere | no: touches every tile consumer |
| S: four 4096 m maps with an origin each | loader, every read (`0xC21AE0` checks against the map's own size), CAW paint tools | later, as part of region streaming (one map per region is its natural form) |

Vanilla loading a patched world must fail safely:

- The wide format gets a version byte that EA never wrote. [inferred] the header check at `0xC21A20` then
  refuses the map and the world shows unpainted terrain; **this must be read before the build** (P2 step 1).
  If the vanilla check accepts unknown versions, the wide data goes into a new resource type instead and the
  world keeps an empty EA-format map.
- A wide-format world also carries a marker the Atlas ASI checks at load, so our own older builds refuse it with
  a log line instead of reading it wrong.
- Worlds up to 4096 m are always written in the EA format, by CAW and by the game, patched or not.

### 2.3 B3 routing: the hardest item

- (a) Widen in place. The field is full (8 + 10 + 14). The flag byte has to move to another node field before
  chunk can take 16 bits; then 7 sites change shape. A hook per site, since each is inline code.
  Needs: every reader and writer of the top byte of `+0x4C` (not searched yet), a free byte in the node.
- (b) 64 m chunks. Keeps all bit fields. Needs about 31 operand sites re-pointed to our own constants and a
  generator that writes the graph in 64 m chunks; a dense chunk may pass 1,024 waypoints or the 16-bit record
  offset. Risky because 32.0f at some sites may not mean "chunk size".
- (c) One graph per 4096 m region. No bit-field change at all; the world search becomes two-level. This is the
  design region streaming wants anyway (docs/320 §7.3), but it is days of work and belongs to that package.
- **Decided in docs/010:** (a), as seven reader hooks that rebuild the chunk from the stored 14 bits and the
  portal's own world position. No writer change, no flag move, no format change. (b) and the flag move are
  rejected; (c) only above 8192 m.
- Whichever is taken, CAW's routing rebuild has the same code family in `Sims3Common.dll` [inferred, unread];
  until that is read, the 8192 m graph is written by our generator, not by CAW.

### 2.4 B4 roads

Counts are per list and 16-bit. A stitched 16-world map would need more than 65,535 entries in one list to fail;
EA worlds are far below [inferred]. If a world ever needs more, the answer is per-region road resources, not a
loader patch.

### 2.5 B7 CAW side

| CAW item | What breaks at 8192 m | Patch (proxy DLL in a CAW copy, in memory) | Tag |
|---|---|---|---|
| Size list (256..2048) | 8192 not offered | PNG swap needs no patch (docs/005 §6); for regular use the proxy overwrites the size table of the loaded `CAW.exe` image before the dialog's first use (the bytes docs/005 found at file offset `0x16E70`) | bytes [verified 005]; in-memory timing [inferred] |
| Paint writer `0x101F0DE0` | tile index cut to 16 bits, silent wrap: tiles past 65,535 overwrite the first ones | same wide format as §2.2, hook at the index write; refuse to save in EA format above 4096 m | [verified 005] |
| Paint reader in CAW | reads 2-byte index | mirror hook | [verified 005] reader order |
| Physics root `0x10ABF334` | same 4096.0 as the game; objects past it cannot be picked or placed [inferred] | data write, as B1 | constant [verified 002] |
| Heightmap | none below 32,768 samples per side; 8193 x 8193 x 2 = 134 MB plus working copies | none | [verified 005] |
| Routing rebuild | same 14-bit field [inferred] | not planned; generator writes R | unread |
| Memory | 4 GB process; a full 8192 m session is unlikely to fit [inferred] | build per 4096 m quarter, join with the stitcher (docs/004 route) | [inferred] |

So the 8192 m world is **assembled by tools**, with CAW used per quarter. A CAW that opens the whole 8192 m world
is a later goal, not a requirement of this plan.

## 3. B6 memory and streaming at 8192 m (all [inferred])

> **Replaced 2026-11-26 by docs/011 §3.2.** The 8192 m world gets a content budget (two to three towns' worth,
> world check rule) and a paint layer cap (three full layers) instead of streaming; the only streaming targets are
> the imposter cap and far residents as `SimDescription` only. Height samples, water grid and routing stay
> resident (213 MB). Terrain paging is dropped. A world filled like 16 towns is dropped as a goal. Paged lots
> (docs/007) are a reserve, not a need. The table and bullets below are kept as the earlier estimate.
>
> **Overruled by Rodney 2026-11-26, see docs/012:** a filled 8192 m world stays a goal. The second bullet below
> holds again (far lots out of memory and far Sims without a Sim object), P5 is docs/012 phases 2-4 and P6
> "all quarters filled" is docs/012 phase 5.

| Item | 8192 m, resident | With paging |
|---|---|---|
| Height samples | 134 MB | 8.4 MB per 2048 m page near the camera and household; ~35-70 MB |
| Water grid G | ~67 MB | per region: ~17 MB per active 4096 m |
| Routing graph R | ~12 MB | resident (small) |
| Paint layers | 64 MB per full layer | per region |
| Scene quadtree, one more level | a few MB | same |
| Empty-world total over a 2048 m world | **~+0.3-0.5 GB** | ~+0.1 GB |
| Lots, objects, Sims filled like 16 towns | **+2 GB and more: does not fit** | active regions only: about one 4096 m world's worth, +0.5-1.35 GB (docs/320 §4.3) |

- An **empty** 8192 m world fits the ~1.5-1.7 GB free of today's baseline. That is package P0.
- A **filled** 8192 m world does not fit resident. It needs both: far lots out of memory (docs/007 paged-lot save
  path: far lots in page files next to the save, which also lowers the save-time peak) and far Sims without a
  Sim object (sims3-modernization docs/344: far Sims "go, first"; far objects no-go on EA worlds, pilot only on
  our test world; far lots never loaded only with lots kept outside the `.sims3`, which is exactly docs/007).
- Terrain paging (heightmap and paint by 2048 m page) is new work with no design yet; it is only needed if the
  empty-world number above turns out too high in P0.

## 4. Packages

Repo: **Atlas** unless marked. Runs follow the baseline rule (sims3-modernization build + Apex bridge). Rodney's
standing rule "no large-world loads until a purpose-built test world exists" applies: P0 builds that world; its
load job waits for his go.

| Pkg | Content | Needs | Runs | Effort | Kill / stop criterion |
|---|---|---|---|---|---|
| P0 | **Empty 8192 m world.** Generator (sims3-modernization `tools/world-gen.ts`, moved or called from here) writes flat terrain, EA-format paint (first 65,536 tiles only), empty routing graph, no lots, origin (0, 0), grown WTXT. ASI: B1 data write + B5 ini line. World file check with the §1 rules | B1, B5, B4 check | 3 load jobs (2048 control, 4096, 8192), ~15 min each | 3-4 h | load fails and two triage rounds name no cause; or free address space after an empty load is under ~1.2 GB |
| P1 | Static follow-ups: physics slot 4 timing and query side; paint header version check `0xC21A20`; flag byte users of node `+0x4C`; CAW routing rebuild; camera and minimap | - | none | 3-4 h | - |
| P2 | Wide paint format: game reader + saver hooks, CAW proxy with writer + reader hooks and the size table; generator support | P1 | 2 game jobs, 1 CAW run | 4-6 h | vanilla does not refuse the wide format cleanly and a separate resource type is not readable by CAW: fall back to option S with streaming |
| P3 | Routing past 4096 m: option (a) if P1 finds a free byte and at most ~15 sites, else park until P5 (c). One strip town in each quarter, cross-quarter routes | P1 | 3-4 jobs | 5-8 h (a) | more than ~15 sites or no free node byte: stop (a), go to (c) |
| P4 | Thin world: four quarters built in CAW at 4096 m each, joined by the stitcher, ~1 town of lots in total, population from script | P0-P3, stitcher step 2 (docs/004) | 3-4 jobs | 6-10 h plus Rodney's CAW time | free address space after 10 min under ~800 MB |
| P5 | Paged far lots (docs/007) and region routing (c) if needed; far-Sim model from sims3-modernization (docs/340, docs/344) on by default for far regions | P4; sims3-modernization far-Sim work | many | days | docs/007's own criteria |
| P6 | Full world: all quarters filled, long-session and save matrix | P5 | nights | days | Error 12 or save failure in the long-session set |

Notes for sims3-modernization (performance only, no Atlas patch): culling cost of the larger scene tree; physics
ray cost with 8 m leaves; water grid build at 4.2 M cells (its docs/100 §13); world search time on a 16x graph
(its docs/676); far-Sim and far-object models.

**Total to a routed, thin 8192 m world (P0-P4): about 21-32 h of agent work, ~12-15 game jobs, 2-3 CAW runs.**
P5 and P6 are days each and depend on docs/007 and the far-Sim work.

Changed 2026-11-26 (docs/011): P5 becomes "imposter cap and far-Sim model on, content budget raised step by step
from two towns' worth"; paged far lots are a reserve. P6 "all quarters filled" is dropped; the long-session and
save matrix run on the budgeted world.

**First package: P0.**

## 5. Open items of docs/006, what was found now

| Item | Found | Tag |
|---|---|---|
| Physics tree build time | service vtable slot 4 (`0x687310`); once-per-process not proven | chain [verified]; timing [inferred] |
| Null terrain-cell lookup | `0xC2A470` returns the cell or nothing after an unsigned compare of (coordinate >> 8) against the grid columns and rows; 18 callers, 14 of them use the result without a null test, 12 of those in `0xC24000..0xC27000`. `0xC2A4B0` tests it itself (1 caller) | [verified]; that those callers only pass in-world coordinates [inferred]. Same code runs on EA worlds, so it is not a size limit once WTXT is grown |
| Camera clamp | 59 functions read all four world-bound floats; 7 are camera code (`0x95EC10`, `0x96C010`, `0x96ECB0`, `0x9713E0`, `0x972D40`, `0x978C60`, `0x97C410`); `0x972D40` and `0x97C410` call the point-in-world test `0xC61400` (bounds plus the strip at `WM+0xC4`, no constant). No size constant on any of these paths (corrected 2026-11-26: clamp in `0x976FC0`, bounds inset 50 m; `0x972D40` and `0x97C410` are height queries; docs/021 §8) | [verified]; the clamp step itself not isolated |
| Minimap | no minimap or world-map string with a code reference; map view is a camera mode plus the map tag manager (`0x779C31`, `0x7EA865`) | [verified] string scan; "no world map texture" [inferred] |
| Routing quadtree key width | not found; leaf block is 0x20 bytes (`0x667A3E`) | open |
| Routing chunk index width | §0 | [verified] |

## 6. Claims

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-008-1 | Planner node `+0x4C` = 14-bit chunk, 10-bit waypoint, 8 flag bits (corrected 2026-11-26: the 14-bit field sits in the lot portal record (class `0xFED048`), not the planner node; 3 writers and 7 readers, see docs/010 section 1, 1.1) | `0x6213E9..0x621422` and six readers | verified |
| V-008-2 | `0x621210` resolves the absolute chunk with 16-bit registers | `0x6212D6..0x6212FE` | verified |
| V-008-3 | 32 m chunk size is hard-coded (31 constant references in routing code) (corrected 2026-11-26: 45 references in 26 functions, both constants shared; docs/010 §2.2, V-010-7) | constant scan | verified count |
| V-008-4 | The physics tree is built from service vtable slot 4, depth 11 | `0x687386`, `0x686ACA`, `0x682344`, `0x681B2F`, table `0xFEFE0C` | verified |
| V-008-5 | 14 of 18 callers of the terrain-cell lookup do not test for null | call scan, 4 instructions after each call | verified |
| I-008-1 | The physics tree is built before any world is loaded | V-008-4, no world read on the path | inferred, check: P1 |
| I-008-2 | Vanilla refuses a paint map with an unknown version byte | docs/010 §6: yes at the reader, when the version (second byte of the tag) is 4 or more; the lowest byte is ignored | verified (docs/010 V-010-8); the effect on the world load stays inferred |
| I-008-3 | An 8192 m world with no waypoints above chunk 16,383 loads and routes inside that strip | V-008-1 | inferred, check: P0 / P3 |
| I-008-4 | Memory figures of §3 | docs/006 §3, docs/320 §4.3, docs/344 | inferred |
| I-008-5 | CAW's routing rebuild has the same 14-bit field | same code family | inferred, check: P1 |

## 7. Static pass results (docs/010)

- **B3:** option (a) as "rebuild on read": patches at `0x63DC60`, `0x654E83`, `0x655514`, `0x65C47C`,
  `0x65C786`, `0x65CA9B`, `0x82A1D4`, behind `[Atlas] RoutePortalRef`, installed only above 16,384 chunks. The
  last site is already patched by sims3-modernization's `PortalFlagRefs`; Atlas stands down there and the mod's
  stub gets the same rebuild. P3 drops from 5-8 h to about 2-3 h plus its 3-4 jobs, after one measuring job on an
  EA world (docs/010 J2).
- **B2:** the header check `0xC21A20` passes versions 1-3 and ignores the lowest tag byte, so the wide format
  must use version 4 or more; the refusal has no side effects in the reader. The saver's tile index is written
  in `0xC22770` (`0xC2289C..0xC228BC`), shared by the savers `0xC22A70` and `0xC22C30`; the B2 row's "mirror in
  the game saver `0xC22A70`" means that function. Also to patch: the tag constants `0xC22A9B`, `0xC22C54` and
  the check's upper bound `0xC21A85`. Second reader `0xC23CB0` still unread.
- P1 items left: physics slot 4 timing, CAW routing rebuild, camera and minimap.

## 8. Build (docs/026)

- B1: `[World8192] PhysicsRoot=1` (or `[WorldSize] PhysicsRootM`).
- B2: `[World8192] PaintIndex=1`, seven sites: two reader index sites, the header bound `0xC21A85`, the two tag pushes `0xC22A9B` / `0xC22C54`, the two flag-byte calls `0xC228DC` / `0xC22905` in `0xC22770`. CAW mirror and a version-4 writer in the generator are open.
- B3: `[World8192] Routing=1`, the seven reader sites of §7, installed at start and inert on graphs of 16,384 chunks or fewer; R7 left to the mod while its `PortalFlagRefs` is on.
- Queue: `atlas-8192-patches-1126` on the mod branch `feature/atlas-8192-patches-1126`, after `feature/atlas-p0-load-1126`.
