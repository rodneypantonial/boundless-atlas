// Live rebase, packages P1, P2 and P3 (docs/022 §8, multi-frame form §8.8): the framework and the passes for the mapped
// holders. Compiled into atlas.asi beside atlas.cpp. Test use only: the commands are the dev checks `rebase dx dz` and
// `rebase slide dx dz`.
//
// Switch: [Rebase] Enable=0 in atlas.ini (default off). Off: one log line, nothing registered. On, and only on TS3W.exe
// Steam 1.67 (link stamp, image size, 91 code, vtable and data sites and the 32 m chunk constant: 92 checks; an entry ts3native detours
// with its own 5-byte jmp passes when the bytes after the jmp still match): runs the offline self-check,
// waits for the script host and registers the internal calls of Atlas.RebaseNative (mods/atlas/src/Rebase.cs).
// Gate cost (docs/022 §8.8.25): every list is read in one walk; HoldMain (0; 1 = the main thread held for the whole gate)
// and Offload (0; N threads for the snapshot copy and the verify compare); one 'cost:' line per run.
// Other switches: SliceMs (8; 0 = the whole run in one main-thread job), FallbackMs (200), Verbose (0),
// FindClosestReset (0; 1 = after every move of R's chunk table, under the routing lock, mark W+0xE0's cached
// closest-waypoint search areas stale: Atlas docs/046 §4.7, G-506; the hook point LR-3's tile enter and a one-way slide reuse).
// Always after a move of R's chunk table (G-519, docs/046 §4.7.3): EA's closed-list init 0x6735C0 runs again and W+0xC0
// is emptied, under the routing lock with the sim thread parked (RouteRedo).
//
// What `rebase dx dz` does (the script half calls in from its own task on the sim thread, under EA's black layer):
//   dx = dz = 0  identity: every pass runs with a step of 0 (bits written back as read), then every holder is compared
//                with the snapshot taken at the gate.
//   otherwise    round trip inside one gate: slide by (dx, dz), slide back by (-dx, -dz), compare. dx and dz must be
//                whole routing chunks (32 m). Refused before any write when one value of any holder would not come back
//                bit-exact (the binade rule of §8.1), or when an item outside the window would be caught on the way back.
//   slide        one-way slide by (dx, dz), 0 < |d| <= 2048, whole chunks, and no slide back (P2). Refused before any
//                write when an item of the window would leave it (dropped-column-occupied: page it out first), when any
//                holder is still unmapped (one-way-unmapped: the static list kUnmapped plus live unmapped bodies and
//                ponds; while that list is not empty every one-way slide is refused, so only round trips run), or by
//                the binade rule. The script half refuses first when paging is off or a household, selected or
//                unknown-scope Sim stands in the dropped column, and pages in a paged-out lot of the entered column
//                after the slide (P1 / loader A path). Rt then clears the wrapped column (EA's empty chunk) and floods
//                the colours; L zeroes the camera velocities +0x7E0 / +0x7F0. Verify compares every slot with its
//                old value plus the step.
//
// Window: the world box from the routing graph (origin WM+0xB4 / +0xB8, w x h chunks of 32 m) [verified s3 99]. In the
// top-binade design (§8.1) it is [4096, 8192); the dev command works on the loaded world's own box.
//
// Threads (§8.8.2): the sim thread is the gate. It is parked inside the internal call (no script, GC or job runs on it),
// sets pause bit 0x8 (bits 1, 2, 4 are EA's, V-022-47), and posts one slice at a time to the main thread through EA's
// remote call 0x7D98C0 with selector 0 and async 1, then waits on its own event (I-022-27: never EA's synchronous wait).
// If the main thread does not run a posted slice while its frame counter stands still for FallbackMs, the sim thread
// claims that slice and runs it itself (counter rebaseFinishOnSim), one slice at a time, only after the first write
// (before it the gate refuses: main-not-running, after a still frame of FirstSliceMs, 2 s) and under a 30 s ceiling. A frame counter frozen past FallbackMs with our
// job not started is taken as the main thread waiting on the sim thread [inferred]. A FAIL, a fault, a lock timeout or the
// ceiling writes every snapshot value back (rollback, as a slice like any other); a rollback that fails or does not verify
// marks the session damaged and blocks saves (AtlasSaveBlock, rings.cpp save guard, source 5). The route worker of
// sims3-modernization is parked by the script half before the gate ([Rewind] Park channel); its [MonoThread] worker is
// drained by waiting until it is idle (only the sim thread hands it jobs, and the sim thread is the gate).
//
// Passes, slide order O P V T Rt M Rd L, the way back L Rd M Rt T V P O (L of both directions in one slice, so no frame
// sees half a camera). Built (all [verified], capstone on the Steam 1.67 copy, 2026-11-26):
//   O   object transforms: object service [0x11DC350], 0x409 id-hash buckets at +0x10 chained through object +0x10
//       (0x939100); transform component = object +0x34 + 4 * popcount(mask +0x2C & (bit - 1)) with bit = [0x11E9158]
//       (0x935770); root when parent +0x30 is 0 (0x958EE0); position x, z at +0x20 / +0x28.
//   P   physics shapes: realm = [[0x11CF490] + 8]; shapes vector +0x8 / +0xC; position +0x10 / +0x18; EA's reinsert
//       0x681E40 (realm) -> 0x6819B0 (tree [realm + 4]) per shifted shape; tree drop count +0x14 must not move.
//   Rt  routing graph R = [0x11D9128] + 0x54: chunk offset table +0x08 (w +0x00, h +0x04, u32 per chunk) and the
//       colour index vector +0x18 / +0x1C (u32 per chunk, 0x66CE10) rotated by whole chunks under the routing lock
//       world +0x918 (EA's lock 0x4E16F0 with EA's own counter 0x1021CF0), taken inside the pass. No record rewritten.
//   L   lots (WM = [0x11ECBC4], list +0x9C / +0xA0, lot vtable 0x1065268): corners +0x134..+0x153 (four x, z pairs,
//       0xABE43C), integer bounds +0x154..+0x160 (x0 z0 x1 z1 metres, 0xC68680), origin +0x190 / +0x198 (0xAB8540),
//       lot-to-world translation +0x1E0 / +0x1E8, then EA's lot-moved call 0xAB8CF0 (stores +0x1B0, posts 0x41F88AC),
//       then the index dirty byte WM+0x1CC = 1 (EA rebuilds at the next query). Camera: glue = [[0x11E9400] + 0x14],
//       controllers glue +0x94 / +0x98 / +0xB0 of vtable 0x1045CF8, vec4 slots +0x650 +0x670 +0x6A0 +0x770 +0x780
//       +0x7A0 +0x7B0 +0x840 +0x850 +0x870 (§8.7.8 item 6; +0x820 is [inferred] and left out; the bounds box
//       +0x840 / +0x850 is the world box and stays on a one-way slide). Velocities +0x7E0 / +0x7F0 are zeroed on a
//       one-way slide only (a round trip leaves them as they were).
// P2 passes (capstone on the Steam 1.67 copy, 2026-11-26; per holder [verified] unless marked):
//   V   root scene models of the scene object manager [0x11D1CF8] through EA's writer (vtable +0x20, 0x6F51C0 ->
//       0x6FCF50) with a copy of the matrix +0x80, translation +0xB0 / +0xB8; target from the gate value (EA's
//       interpolation may write a streamed model back between slices; queued FrameDatabase frames are unmapped).
//   T   rail track table (hash at [0x11D9140]+0, 32-byte records, point +0x00 / +0x08 / x copy +0x0C); road elements
//       ([WM+0x5C] lists: spline points +0x30..+0x64, intersection +0x30, sticker +0x30 and +0x40 [inferred]) then
//       the element's own recompute (vtable +0x44); bridges recomputed from their object (after O on the way back);
//       the four road partitions and the terrain road records marked dirty; ponds (WM+0x100): seed +0x230, lookup
//       rect +0x524..+0x530, int rect +0x21C..+0x228 and the lookup nodes (rect +0x00..+0x0C [inferred]).
//   M   locomotion bodies of the agent list [0x11D9140]+0x40: rail target +0x100 / +0x108 / +0x10C, stairs motion
//       rows +0xD0 and +0xF0 (x, z and the x copy in lane 3). The factory's other five kinds hold no position (§8.8.34);
//       only an unknown vtable is counted (unmapped, safety net).
//   Rd  nothing native: the script half shifts script-held positions after the gate (lag shim, Rebase.cs).
// P3 (rebase-p3.inl): seam-link compaction and the bounds scan in Rt of a one-way slide (R-3), EA's whole-graph rebuild
// run first when pending (R-6, §8.8.33), the window shift in the sidecar and the load hook at 0xC6CF80 (R-1, T1), the G map
// re-keys ([Rebase] GridKeys), a T5 hash compare after every round trip; switches GridKeys and InferredSlots, default 0.
// R-7 (rebase-r7.inl, [Rebase] CellKeys, default 0): terrain cells (holder in pass T) move their integer x / z, and seven
// I-patches at the play-time key builds keep each cell's resource keys at its source x / z (side table).
// Not built: steering notice, scene sweep, terrain tables, routing portals / world-lot tree / polygons / finished
// paths / lot planner matrices, camera copies and speed ring, effects, audio duck (the kUnmapped list).
//
// Household Sims: the dev command changes no state for good. Every value it moves comes back bit-exact (proved before
// the first write and compared after), so a household Sim's position, lot and route are the same as before.
//
// Log: atlas.log, every line starts with "atlas:rebase". One line per stage (gate in, workers, lists, precheck, each
// pass start and done, fallback, gate out, verify, result); errors and faults always, with the pass and the cursor;
// mismatches: holder, id, old and new value, the first 20 and then a count; per-slice lines only with Verbose=1.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "atlas_mem.h"
#include "atlas_icall.h"
#include "worldlots.h"  // the lots of EA's world tree (one walk for every file)
#include <malloc.h>

#define RB_VERSION 14   // 14: parked objects outside lots (§8.8.37, icall Parked, sidecar parked line); 13: sea and pond in the window (G-656 pond range gate, G-680 SeaWindow, G-681 SeaRange, G-682 SeaLocal) and the lot footprint (G-661 LotCornerAny, G-662 LotCells); 12: window restore (10) and the gap sweep (G-610 / G-612 / G-613 / G-627) on the review fixes (11): one window identity path (WindowSave / WindowCheck); 11: review fixes (sidecar v2 key / ticks / witness, -9 born page-in, r9-grid-not-square); 10: window restore at load (rebase-wr.inl, [Rebase] WindowRestore)
extern const int g_verRb = RB_VERSION;  // atlas.cpp start line
typedef unsigned __int64 u64;
typedef void* P;

// ---- log ----

static wchar_t g_dir[MAX_PATH];
static int g_verbose, g_quiet;
// [Rebase] InferredSlots (default 0): the pond lookup nodes are [inferred] slots (off = not shifted). The sticker's +0x40
// is its rotation angle and is never shifted (§8.8.34)
static int g_inferred;   // g_quiet: the self-check's own runs log nothing but its FAIL and result lines
void AtlasLogV(const char* fmt, va_list a);  // atlas.cpp: the one writer of atlas.log
static void Log(const char* fmt, ...) {
  if (g_quiet && strncmp(fmt, "self-check", 10)) return;
  char f[512]; _snprintf(f, sizeof f, "atlas:rebase %s", fmt); f[sizeof f - 1] = 0;
  va_list a; va_start(a, fmt); AtlasLogV(f, a); va_end(a);
}

// ---- values ----

static DWORD Bits(float f) { DWORD b; memcpy(&b, &f, 4); return b; }
static float Flt(DWORD b) { float f; memcpy(&f, &b, 4); return f; }
#define RD(a) (*(volatile DWORD*)(DWORD_PTR)(a))
#define RF(a) (*(volatile float*)(DWORD_PTR)(a))

struct Win { float x0, x1, z0, z1; };
static bool In(const Win& w, float x, float z) { return x >= w.x0 && x < w.x1 && z >= w.z0 && z < w.z1; }
static Win Moved(const Win& w, float dx, float dz) { Win r = { w.x0 + dx, w.x1 + dx, w.z0 + dz, w.z1 + dz }; return r; }
// a step of 0 writes the bits back as read (-0 stays -0)
static float Sh(float v, float d) { return d == 0.0f ? v : v + d; }
// v + d is exact and v + d - d gives v's bits again (§8.1)
static bool Exact(float v, float d) {
  if (d == 0.0f) return true;
  volatile float a = v + d; volatile float b = a - d;
  return Bits(b) == Bits(v) && (double)a == (double)v + (double)d;
}

// ---- holders, items, slots ----

enum { H_OBJ, H_SHAPE, H_LOT, H_CAM, H_MODEL, H_TRACK, H_ROAD, H_BRIDGE, H_POND, H_PNODE, H_BODY, H_CELL, H_N };
static const char* const kHolder[H_N] = { "object", "physics shape", "lot", "camera", "scene model", "rail track point",
  "road element", "road bridge", "pond", "pond lookup node", "locomotion body", "terrain cell" };
// p = holder block; a = realm (shape), slot offset (camera) or kind (road: 0 spline, 1 intersection, 2 sticker; body:
// 0 rail, 1 stairs); ox / oz = a scene model's translation x, z read at the gate (its writer target, see Apply)
struct Item { DWORD p, a; u64 id; BYTE holder; DWORD ox, oz; };
struct SlotRef { DWORD addr; BYTE axis, isInt; WORD off; };  // axis 0 = x, 1 = z; off = field offset for the log
static int g_ttActive;      // R-8 (rebase-tt.inl): terrain tables move this run (TerrainSlide=1, whole-cell step)
static int g_ttShift[2];    // metres the terrain tables stand shifted (site H subtracts it); 0 at world load
static int g_rdRegistry;    // [Rebase] RdRegistry (docs/022 §8.8.29): 0 full heap walk, 1 registry walk, 2 registry + full walk compared
static int g_blackSkipMs;   // [Rebase] BlackLayerSkipMs (§8.8.29): 0 always black; N: no black layer when the last measured in-window part took < N ms
static int g_lotCells;      // [Rebase] LotCells (docs/058 option C, lot-only): the script R-9 pre-page tests a lot by its footprint
static int g_wrLoading;     // window restore (rebase-wr.inl): the load-time run is in progress (G is built after load, not moved)
bool AtlasPaintPagerHolds(const void* blendMap);   // paintpager.cpp: the pager has entries of this map paged
static int g_uhScene;       // UH-5 (rebase-uh.inl, [Rebase] SceneMaps): SceneModelArray models are left out of V
// slots of an item; [0] and [1] are its key point (x, z) for the window test
static int Slots(const Item& it, SlotRef* s) {
  int n = 0;
#define S(o, ax, i) (s[n].addr = it.p + (o), s[n].axis = (ax), s[n].isInt = (i), s[n].off = (WORD)(o), n++)
  switch (it.holder) {
    case H_OBJ:   S(0x20, 0, 0); S(0x28, 1, 0); break;
    case H_SHAPE: S(0x10, 0, 0); S(0x18, 1, 0); break;
    case H_LOT:
      S(0x190, 0, 0); S(0x198, 1, 0);                                   // origin (key)
      for (int c = 0; c < 4; c++) { S(0x134 + 8 * c, 0, 0); S(0x138 + 8 * c, 1, 0); } // corners
      S(0x154, 0, 1); S(0x158, 1, 1); S(0x15C, 0, 1); S(0x160, 1, 1);    // integer bounds, metres
      S(0x1E0, 0, 0); S(0x1E8, 1, 0);                                   // lot-to-world translation row
      break;
    case H_CAM:   S(it.a, 0, 0); S(it.a + 8, 1, 0); break;
    case H_MODEL: S(0xB0, 0, 0); S(0xB8, 1, 0); break;               // translation row of the world matrix +0x80..+0xBF
    case H_TRACK: S(0x00, 0, 0); S(0x08, 1, 0); S(0x0C, 0, 0); break;  // record point (x, y, z, x copy)
    case H_ROAD:                                                      // 2D points: lane 0 x, lane 1 z
      S(0x30, 0, 0); S(0x34, 1, 0);
      if (it.a == 0) { S(0x40, 0, 0); S(0x44, 1, 0); S(0x50, 0, 0); S(0x54, 1, 0); S(0x60, 0, 0); S(0x64, 1, 0); }
      // sticker: +0x40 is the rotation angle (0xB73A70), +0x44 padding [verified]: not shifted; vtable +0x44 rebuilds the corners
      break;
    case H_BRIDGE: break;                                             // no stored position: EA's recompute from its object
    case H_POND:
      S(0x230, 0, 0); S(0x234, 1, 0);                                 // flood seed (key)
      S(0x524, 0, 0); S(0x528, 1, 0); S(0x52C, 0, 0); S(0x530, 1, 0);  // lookup rect x0 z0 x1 z1
      S(0x21C, 0, 1); S(0x220, 1, 1); S(0x224, 0, 1); S(0x228, 1, 1);  // int rect x0 z0 x1 z1
      break;
    case H_PNODE: S(0x00, 0, 0); S(0x04, 1, 0); S(0x08, 0, 0); S(0x0C, 1, 0); break;
    case H_BODY:
      if (it.a == 0) { S(0x100, 0, 0); S(0x108, 1, 0); S(0x10C, 0, 0); }                 // rail: point (x, y, z, x copy)
      else { S(0xD0, 0, 0); S(0xD8, 1, 0); S(0xDC, 0, 0); S(0xF0, 0, 0); S(0xF8, 1, 0); S(0xFC, 0, 0); } // stairs A, B
      break;
    case H_CELL: S(0x04, 0, 1); S(0x08, 1, 1);                      // R-7: x, z in whole metres (also the resource key)
      if (g_ttActive) { S(0x0C, 0, 1); S(0x10, 1, 1); S(0x40, 0, 1); S(0x44, 1, 1); S(0x48, 0, 1); S(0x4C, 1, 1); }  // R-8: centre, rect
      break;
  }
#undef S
  return n;
}
static const int kMaxSlots = 16;
// a lot's footprint test (docs/058 §4, G-661): f(x, z) on the four corners of its integer bounds +0x154..+0x160 (x1, z1
// exclusive, so the last metre is x1 - 1). Shared by the R-9 strip gate (R9Gate) and the one-way dropped-column test
// (Precheck); the strip and the dropped column are whole rows or columns, so a box reaches in iff one of its corners does,
// as long as the corner tested lies inside the window (a box over the window edge needs all four)
template <class F> static bool LotCornerAny(DWORD lot, F f) {
  const int x0 = (int)RD(lot + 0x154), z0 = (int)RD(lot + 0x158), x1 = (int)RD(lot + 0x15C) - 1, z1 = (int)RD(lot + 0x160) - 1;
  return f(x0, z0) || f(x1, z0) || f(x0, z1) || f(x1, z1);
}
// a key point coordinate: float, or whole metres (terrain cell)
static float KeyF(const SlotRef& s) { return s.isInt ? (float)(int)RD(s.addr) : RF(s.addr); }
static volatile LONG g_r7Shifted;
static void R7Moved(DWORD cell);

// EA calls behind pointers so the self-check runs them on fakes
static void (*g_reinsert)(DWORD realm, DWORD shape);
static void (*g_lotMoved)(DWORD lot, const float* m16);
static int (*g_lockEnter)(DWORD lock);   // > 0 held; -1 failed, -2 deadline passed (EA's 0x4E16F0 return)
static void (*g_lockLeave)(DWORD lock);
static double (*g_now)();
static void (*g_beforeL)();   // main thread, right before L of the first direction: camera values read again
static void (*g_afterL)();    // main thread, right after L of the last direction: camera compared in the same slice
static void (*g_modelWrite)(DWORD model, const float* m16);  // scene model writer, vtable +0x20 (0x6F51C0 -> 0x6FCF50)
static void (*g_elemFix)(DWORD elem);                        // road element recompute, vtable +0x44 (0xB76020, 0xB71860, 0xB767C0)
static void (*g_flood)(DWORD R);                             // routing colour flood 0x66CE10 (this = R + 0x14, R)
static void (*g_closedInit)(DWORD W);                        // G-519 H-1: closed-list init 0x6735C0 (ecx = W+0x18; R = [W+0x10], G = [W+0x14]; ret 8)
static void (*g_fpClear)(DWORD W);                           // G-519: W+0xC0 footprint hash emptied as EA's W reset 0x657EA0 does

struct Stats { int items, shifted; double ms; int slices; };
static Win g_modelWin;   // window of the first direction: a model's key is its gate value (ox, oz)
static int g_modelBack;  // 1 in the second direction of a round trip: models go back to their gate value

static void PondMoved(DWORD pd, int dx, int dz);   // §8.8.34, after RunState: the pond follow-up and its net step
// one-way: the camera bounds box +0x840 / +0x850 (0xAB4040) is the world box, which the slide does not move
static bool CamFixed(int holder, DWORD off);
// shifts one item when its key point is in the window, then EA's follow-up call. Returns 1 when shifted.
static int Apply(const Item& it, const Win& w, float dx, float dz) {
  if (CamFixed(it.holder, it.a)) return 0;
  if (it.holder == H_BRIDGE) { if (g_elemFix) g_elemFix(it.p); return 1; }  // derived from its object (O before it)
  if (it.holder == H_MODEL) {
    // through EA's writer with a copy (it skips a matrix equal to +0x80); the target comes from the gate value, not the
    // live one: EA's interpolation (0x957D80 -> +0x20 at 0x958417) may write a streamed model back between slices
    if (!In(g_modelWin, Flt(it.ox), Flt(it.oz))) return 0;
    __declspec(align(16)) float m[16];
    memcpy(m, (const void*)(DWORD_PTR)(it.p + 0x80), 64);
    m[12] = g_modelBack ? Flt(it.ox) : Sh(Flt(it.ox), dx); m[14] = g_modelBack ? Flt(it.oz) : Sh(Flt(it.oz), dz);
    if (g_modelWrite) g_modelWrite(it.p, m);
    return 1;
  }
  SlotRef s[kMaxSlots]; int n = Slots(it, s);
  if (!In(w, KeyF(s[0]), KeyF(s[1]))) return 0;
  for (int i = 0; i < n; i++) {
    float d = s[i].axis ? dz : dx;
    if (s[i].isInt) *(volatile int*)(DWORD_PTR)s[i].addr += (int)d;
    else RF(s[i].addr) = Sh(RF(s[i].addr), d);
  }
  if (it.holder == H_SHAPE && g_reinsert && RD(it.p + 0x48)) g_reinsert(it.a, it.p);  // only shapes that are in the tree
  if (it.holder == H_ROAD && g_elemFix) g_elemFix(it.p);   // box, curve terms, samples or corners again from the points
  if (it.holder == H_POND) PondMoved(it.p, (int)dx, (int)dz);   // §8.8.34: clamp, +0x22C, surface buffer, scene entry
  if (it.holder == H_CELL) { R7Moved(it.p); g_r7Shifted++; }   // the key sites keep the source key (R-7)
  if (it.holder == H_LOT && g_lotMoved) {
    __declspec(align(16)) float m[16];
    memcpy(m, (const void*)(DWORD_PTR)(it.p + 0x1B0), 64);
    g_lotMoved(it.p, m);
  }
  return 1;
}

// ---- routing table: rotate a w x h u32 grid by whole chunks (the dropped column wraps; a column load overwrites it) ----

static void Rotate(DWORD* t, DWORD* tmp, int w, int h, int dcx, int dcz) {
  if (!t || w <= 0 || h <= 0) return;
  memcpy(tmp, t, (size_t)w * h * 4);
  int sx = ((dcx % w) + w) % w, sz = ((dcz % h) + h) % h;
  for (int z = 0; z < h; z++)
    for (int x = 0; x < w; x++) t[((z + sz) % h) * w + (x + sx) % w] = tmp[z * w + x];
}
struct Route { DWORD R, lock; int w, h; DWORD* tabCopy; DWORD* idxCopy; DWORD* tmp; int idxN; WORD* cnt; int nCnt; DWORD W; };

// ---- FindClosest search-area cache (Atlas docs/046 §4.7, G-506) ----
// W = [routing world +0x960]; W+0xE0 is an EASTL list {next, prev} of nodes {next, prev, block} (reset 0x654110, init
// 0x652C50 appends 10 blocks). 0x652D80 reuses a block when mode, chunk key +0x28 (absolute chunk index of the query
// point), sub-chunk bands +0x14 / +0x1C, radii +0x18 / +0x20 and arg +0x24 match; only a miss sets flag 0x400 in +0x2C,
// which makes 0x6595B0 run the gather 0x654790 again. The kept candidates (32 bytes in +0x30 / +0x34) hold the absolute
// chunk (+0x16), the waypoint (+0x14), the world x, z (+0x0C / +0x10) and a raw pointer into R's record area (+0x18)
// [verified]. After R's chunk table moves, a hit would hand back another place's waypoints, so every block gets a key
// no query computes (+0x28 = 0x7FFFFFFF: misses, the LRU block is re-keyed and gathered fresh) and an empty candidate
// vector. Blocks and their buffers stay (no free, no EA call). Caller holds the routing lock world+0x918.
// Returns the blocks marked; -1 = the list did not close within 64 nodes (nothing past that point was touched).
static int g_fcReset;              // [Rebase] FindClosestReset, default 0
static long g_fcCalls, g_fcBlocks; // light key counters for the result line
static int FcInvalidate(DWORD W) {
  if (!W) return 0;
  const DWORD F = W + 0xE0; DWORD n = RD(F); int k = 0, seen = 0;
  for (; n && n != F && seen < 64; n = RD(n), seen++) {
    DWORD b = RD(n + 8); if (!b) continue;
    RD(b + 0x28) = 0x7FFFFFFF; RD(b + 0x34) = RD(b + 0x30); k++;
  }
  return n == F ? k : -1;
}
static void FcAfterMove(DWORD W, const char* where) {
  if (!g_fcReset) return;
  int k = FcInvalidate(W); g_fcCalls++; if (k > 0) g_fcBlocks += k;
  if (k < 0) Log("FindClosest: cache list of W 0x%08X did not close (%s); blocks marked up to the cap", W, where);
  else if (g_fcCalls <= 4) Log("FindClosest: %d cached search areas marked stale (%s)", k, where);
}

// ---- G-519: what the world planner derives from R's chunk table (docs/046 §4.6 items 1-2, §4.7.3) ----
// W keeps two per-index structures built from R: the closed-list container W+0x18 (offset table of per-chunk prefix
// sums of R's u16 waypoint counts plus a bitset, 0x673500 via 0x6735C0 [verified]) and the footprint hash W+0xC0 (filled
// per chunk from R's outline rings, refilled lazily on the next closest-waypoint test). A rotation, a one-way column
// clear and the rollback's copy change the counts per index, so both are redone after every move: H-1 again, and W+0xC0
// swapped with EA's empty bucket array as EA's own W reset does (0x657F87..0x657FDB: buckets 0x114C900, count 1, size 0,
// load 1.0 from 0x107A538, growth 2.0 from 0xF98A58, next resize 0), then the old nodes freed by 0x657650 (thiscall,
// buckets, count; ret 8) and the old bucket array by 0x4E3F70 when count > 1 (0x65809A). The caller holds the routing
// lock world+0x918; the sim thread is parked at the rebase gate and the s3 route worker drained, so no search holds the
// container's old buffers. W must hold this R at +0x10 (0x654060 stores it there), else nothing is done.
static long g_redoCalls, g_redoSkips;
static int RouteRedo(DWORD W, DWORD R, const char* where) {
  if (!W || RD(W + 0x10) != R) {
    g_redoSkips++;
    if (g_redoSkips <= 4) Log("G-519: SKIP %s: W 0x%08X holds R 0x%08X, not 0x%08X: closed list and footprint hash left", where, W, W ? RD(W + 0x10) : 0, R);
    return 0;
  }
  if (g_closedInit) g_closedInit(W);
  if (g_fpClear) g_fpClear(W);
  g_redoCalls++;
  if (g_redoCalls <= 4) Log("G-519: closed list rebuilt from R and footprint hash emptied (%s)", where);
  return 1;
}
// W+0xC0 swap with empty; returns the old buckets and count for the caller's frees (split out for the self-check)
static void FpSwap(DWORD W, DWORD empty, DWORD loadBits, DWORD growBits, DWORD* oldB, DWORD* oldN) {
  *oldB = RD(W + 0xC4); *oldN = RD(W + 0xC8);
  RD(W + 0xC4) = empty; RD(W + 0xC8) = 1; RD(W + 0xCC) = 0;
  RD(W + 0xD0) = loadBits; RD(W + 0xD4) = growBits; RD(W + 0xD8) = 0;
}
static void RouteAfterMove(const Route& rt, const char* where) { FcAfterMove(rt.W, where); RouteRedo(rt.W, rt.R, where); }

// One-way slide only: the columns (and rows) that wrapped around in Rotate hold the dropped content; their chunks get a
// waypoint count of 0 (u16 at the chunk start, 0x8107E0 [verified]), which is EA's own form of an empty chunk. Safe
// because the A* decode 0x67659B reads a neighbour as chunk c + dz * w + dx with no bounds check [verified]: content
// at the window edge had no neighbour across it, so no live chunk refers into the wrapped ones, and nothing reaches a
// count-0 chunk's records [inferred]. The old counts are kept for the rollback. Returns the number of chunks cleared.
static bool Wrapped(int x, int z, int w, int h, int dcx, int dcz) {
  return (dcx > 0 && x < dcx) || (dcx < 0 && x >= w + dcx) || (dcz > 0 && z < dcz) || (dcz < 0 && z >= h + dcz);
}
static int ColumnClear(Route& rt, int dcx, int dcz) {
  const DWORD* t = (const DWORD*)(DWORD_PTR)RD(rt.R + 8); DWORD rec = RD(rt.R + 0xC); int n = 0;
  for (int z = 0; z < rt.h; z++) for (int x = 0; x < rt.w; x++) {
    if (!Wrapped(x, z, rt.w, rt.h, dcx, dcz)) continue;
    volatile WORD* c = (volatile WORD*)(DWORD_PTR)(rec + t[z * rt.w + x]);
    if (rt.cnt && n < rt.nCnt) rt.cnt[n] = *c;
    *c = 0; n++;
  }
  return n;
}
static void ColumnRestore(Route& rt, int dcx, int dcz) {  // the table must already be back in its rotated form
  const DWORD* t = (const DWORD*)(DWORD_PTR)RD(rt.R + 8); DWORD rec = RD(rt.R + 0xC); int n = 0;
  for (int z = 0; z < rt.h; z++) for (int x = 0; x < rt.w; x++)
    if (Wrapped(x, z, rt.w, rt.h, dcx, dcz)) { if (rt.cnt && n < rt.nCnt) *(volatile WORD*)(DWORD_PTR)(rec + t[z * rt.w + x]) = rt.cnt[n]; n++; }
}

// ---- enumerators (sim thread at the gate; also run on fakes by the self-check) ----

static int Popcount(DWORD v) { int n = 0; while (v) { v &= v - 1; n++; } return n; }
// object service: 0x409 bucket heads at +0x10, chain through object +0x10, id at +0x08 / +0x0C; mask +0x2C, components
// from +0x34 in bit order; root transforms only (parent +0x30 == 0)
static int EnumObjects(DWORD svc, DWORD bit, Item* out, int cap, int* nonRoot) {
  int n = 0; *nonRoot = 0;
  if (!svc || !bit || (bit & (bit - 1))) return -1;
  for (int b = 0; b < 0x409; b++) {
    int guard = 0;
    for (DWORD o = RD(svc + 0x10 + 4 * b); o; o = RD(o + 0x10)) {
      if (++guard > 1000000) return -2;  // a cycle
      DWORD mask = RD(o + 0x2C);
      if (!(mask & bit)) continue;
      DWORD c = RD(o + 0x34 + 4 * Popcount(mask & (bit - 1)));
      if (!c) continue;
      if (RD(c + 0x30)) { (*nonRoot)++; continue; }
      if (out) { if (n >= cap) return -3; out[n].p = c; out[n].a = 0; out[n].id = RD(o + 8) | (u64)RD(o + 0xC) << 32; out[n].holder = H_OBJ; }
      n++;
    }
  }
  return n;
}
static int EnumShapes(DWORD realm, Item* out, int cap) {
  DWORD b = RD(realm + 8), e = RD(realm + 0xC);
  if (!b) return 0;
  if (e < b || ((e - b) & 3) || (e - b) / 4 > 4000000) return -1;
  int n = 0;
  for (DWORD q = b; q < e; q += 4) {
    DWORD s = RD(q); if (!s) continue;
    if (out) { if (n >= cap) return -3; out[n].p = s; out[n].a = realm; out[n].id = (q - b) / 4; out[n].holder = H_SHAPE; }
    n++;
  }
  return n;
}
static int EnumLots(DWORD wm, DWORD lotVt, Item* out, int cap, int* other) {
  DWORD b = RD(wm + 0x9C), e = RD(wm + 0xA0); *other = 0;
  if (!b) return 0;
  if (e < b || ((e - b) & 3) || (e - b) > 0x40000) return -1;
  static DWORD lots[kAtlasMaxLots];  // the lots sit under layer nodes: worldlots.h walks the tree as EA 0xC66700 does
  const int n = AtlasCollectLots(b, e, lotVt, lots, kAtlasMaxLots, NULL, other);
  if (n > kAtlasMaxLots) return -3;
  if (out) {
    if (n > cap) return -3;
    for (int i = 0; i < n; i++) { DWORD l = lots[i]; out[i].p = l; out[i].a = 0; out[i].id = RD(l + 0x48) | (u64)RD(l + 0x4C) << 32; out[i].holder = H_LOT; }
  }
  return n;
}
static const WORD kCamSlots[] = { 0x650, 0x670, 0x6A0, 0x770, 0x780, 0x7A0, 0x7B0, 0x840, 0x850, 0x870 };
static const int kCamN = (int)(sizeof kCamSlots / sizeof kCamSlots[0]);
static int EnumCams(DWORD camSvc, DWORD camVt, Item* out, int cap) {
  DWORD glue = camSvc ? RD(camSvc + 0x14) : 0;
  if (!glue) return 0;
  DWORD seen[3] = { 0, 0, 0 }; int n = 0, k = 0;
  static const DWORD kOffs[3] = { 0x94, 0x98, 0xB0 };
  for (int i = 0; i < 3; i++) {
    DWORD c = RD(glue + kOffs[i]);
    if (!c || RD(c) != camVt || c == seen[0] || c == seen[1]) continue;
    seen[k++] = c;
    for (int j = 0; j < kCamN; j++) {
      if (out) { if (n >= cap) return -3; out[n].p = c; out[n].a = kCamSlots[j]; out[n].id = (u64)i << 16 | kCamSlots[j]; out[n].holder = H_CAM; }
      n++;
    }
  }
  return n;
}

// V: scene object manager SOM = [0x11D1CF8] (getter 0x6FDE10): 0x409 bucket heads at SOM+4, node embedded at model+8,
// next link [node], model = node - 8, 64-bit id at model+0x10 (0x6FDFB0, 0x6FE3D9) [verified]. Root models only
// ([model+0x100] == 0): EA's writer redoes attached ones from their parent's list +0x194 (0x6FC9E0) [verified].
static int EnumModels(DWORD som, Item* out, int cap, int* attached) {
  int n = 0; *attached = 0;
  if (!som) return 0;
  for (int b = 0; b < 0x409; b++) {
    int guard = 0;
    for (DWORD node = RD(som + 4 + 4 * b); node; node = RD(node)) {
      if (++guard > 1000000) return -2;
      DWORD m = node - 8;
      if (RD(m + 0x100)) { (*attached)++; continue; }
      if (g_uhScene && RD(m) == 0x00FF99D8) { (*attached)++; continue; }   // UH-5: a SceneModelArray follows its instances (writer ignores the matrix)
      if (out) { if (n >= cap) return -3; out[n].p = m; out[n].a = 0; out[n].id = RD(m + 0x10) | (u64)RD(m + 0x14) << 32; out[n].holder = H_MODEL; out[n].ox = RD(m + 0xB0); out[n].oz = RD(m + 0xB8); }
      n++;
    }
  }
  return n;
}
// T: rail track table = hash at the locomotion manager LM = [0x11D9140] +0x00: buckets +4, count +8; node: key +0
// (track number from RailPath.ini, not a position), vector of 32-byte records begin +4 / end +8, next +0x14; record
// point (x, y, z, x copy) at +0x00 (0x83CE90, 0xD4E55D, 0x83F854) [verified]. Writer 0x841410 (reload of
// RailPath.ini) rewrites it unshifted [verified]; no reload runs inside the gate.
static int EnumTracks(DWORD lm, Item* out, int cap) {
  if (!lm) return 0;
  DWORD bk = RD(lm + 4), nb = RD(lm + 8);
  if (!bk || !nb) return 0;
  if (nb > 0x100000) return -1;
  int n = 0;
  for (DWORD b = 0; b < nb; b++) {
    int guard = 0;
    for (DWORD node = RD(bk + 4 * b); node && node != RD(bk + 4 * nb); node = RD(node + 0x14)) {
      if (++guard > 100000) return -2;
      DWORD rb = RD(node + 4), re = RD(node + 8);
      if (re < rb || (re - rb) % 32 || (re - rb) / 32 > 100000) return -1;
      for (DWORD r = rb; r < re; r += 32) {
        if (out) { if (n >= cap) return -3; out[n].p = r; out[n].a = 0; out[n].id = (u64)RD(node) << 32 | (r - rb) / 32; out[n].holder = H_TRACK; }
        n++;
      }
    }
  }
  return n;
}
// T: road network RN = [WM+0x5C] (ctor 0xB7BD60): vectors of element pointers (begin +0, end +4) [verified, loader
// 0xB80E40]: splines +0x30 +0x40 +0x54 +0x64 (0x1B0, control points +0x30..+0x64), intersections +0x78 +0x88 +0x9C
// +0xAC (0xC0, position +0x30), stickers +0xD0 +0xE0 (0xA0, +0x30 [verified]; +0x40 is the angle), bridges +0xF0
// +0x100 (0x70, no stored position). Bridges are listed last.
static const WORD kRoadLists[] = { 0x30, 0x40, 0x54, 0x64, 0x78, 0x88, 0x9C, 0xAC, 0xD0, 0xE0, 0xF0, 0x100 };
static const BYTE kRoadKind[] = { 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 3, 3 };
static int EnumRoads(DWORD rn, Item* out, int cap) {
  if (!rn) return 0;
  int n = 0;
  for (int pass = 0; pass < 2; pass++)                 // elements first, bridges after them
    for (int l = 0; l < 12; l++) {
      if ((kRoadKind[l] == 3) != (pass == 1)) continue;
      DWORD b = RD(rn + kRoadLists[l]), e = RD(rn + kRoadLists[l] + 4);
      if (!b) continue;
      if (e < b || ((e - b) & 3) || (e - b) / 4 > 200000) return -1;
      for (DWORD q = b; q < e; q += 4) {
        DWORD el = RD(q); if (!el) continue;
        if (out) { if (n >= cap) return -3; out[n].p = el; out[n].a = kRoadKind[l] == 3 ? 0 : kRoadKind[l]; out[n].id = (u64)kRoadLists[l] << 32 | (q - b) / 4; out[n].holder = (BYTE)(kRoadKind[l] == 3 ? H_BRIDGE : H_ROAD); }
        n++;
      }
    }
  return n;
}
// T: ponds, WM+0x100 / +0x104 vector of pond pointers (0xC6AFE6) [verified]; per pond its lookup's node vector
// (lookup G = pond+0x480, nodes G+0x5C / +0x60, 0x28 bytes, rect +0x00..+0x0C) [inferred world space, 0xB611B0].
// one pond and its lookup nodes from out[n]; the new count, or < 0 (also the window restore's pond load, rebase-wr.inl)
static int PondItems(DWORD pd, DWORD idx, Item* out, int cap, int n) {
  if (out) { if (n >= cap) return -3; out[n].p = pd; out[n].a = 0; out[n].id = idx; out[n].holder = H_POND; }
  n++;
  DWORD nb = RD(pd + 0x480 + 0x5C), ne = RD(pd + 0x480 + 0x60);
  if (!nb || !g_inferred) return n;  // lookup nodes [inferred]: only with InferredSlots=1
  if (ne < nb || (ne - nb) % 0x28 || (ne - nb) / 0x28 > 100000) return -1;
  for (DWORD k = nb; k < ne; k += 0x28) {
    if (out) { if (n >= cap) return -3; out[n].p = k; out[n].a = 0; out[n].id = (u64)idx << 32 | (k - nb) / 0x28; out[n].holder = H_PNODE; }
    n++;
  }
  return n;
}
static int EnumPonds(DWORD wm, Item* out, int cap) {
  if (!wm) return 0;
  DWORD b = RD(wm + 0x100), e = RD(wm + 0x104);
  if (!b) return 0;
  if (e < b || ((e - b) & 3) || (e - b) / 4 > 10000) return -1;
  int n = 0;
  for (DWORD q = b; q < e; q += 4) {
    DWORD pd = RD(q); if (!pd) continue;
    n = PondItems(pd, (q - b) / 4, out, cap, n);
    if (n < 0) return n;
  }
  return n;
}
// §8.8.34 pond follow-up once its slots moved (pass T, rollback), as Pond_Activate does after its rect (0xB632E0..
// 0xB6332A): EA's terrain clamp 0xC29C10 (ecx = [[pond+0x214]+0x54], arg &pond+0x21C, ret 4), +0x22C = x1 - x0 + 1; the
// surface vertex buffer (holder G+0x3C, G = pond+0x480, record count [G+0], 12-byte records, built flag G+0xB5: 0xB5E810)
// shifted in place through EA's lock 0x619E80 (ret 0xC) / unlock 0x616C10; the scene entry on [0x11D1860] removed
// 0x6E84C0 (ret 4), dirtied 0x6FAC70 (ecx = pond) and added 0x6E84B0 (pond, 0; ret 8) [verified calls]. Pond_Activate
// itself is not called again (it frees +0x214). Record layout SHORT4 x +0, z +4 in quarter metres [inferred].
static int (*g_pondFix)(DWORD pond, int dx, int dz);   // NULL (EA sites differ): ponds stay on the unmapped list
static LONG g_pondFixed, g_pondBufRefused;
// n 12-byte records (SHORT4 x +0, z +4, quarter metres) moved by (dx, dz) metres; -1 and nothing written on int16 overflow
static int PondBufShift(BYTE* v, int n, int dx, int dz) {
  for (int i = 0; i < n; i++) {
    const int x = *(short*)(v + 12 * i) + 4 * dx, z = *(short*)(v + 12 * i + 4) + 4 * dz;
    if (x < -32768 || x > 32767 || z < -32768 || z > 32767) return -1;
  }
  for (int i = 0; i < n; i++) { *(short*)(v + 12 * i) += (short)(4 * dx); *(short*)(v + 12 * i + 4) += (short)(4 * dz); }
  return n;
}
// before any write (safety net): the int rect after the step stays in int16 quarter metres (the buffer lies in it [inferred])
static bool PondRangeOk(DWORD pd, int dx, int dz) {
  const __int64 r[4] = { (__int64)(int)RD(pd + 0x21C) + dx, (__int64)(int)RD(pd + 0x220) + dz, (__int64)(int)RD(pd + 0x224) + dx, (__int64)(int)RD(pd + 0x228) + dz };
  for (int i = 0; i < 4; i++) if (r[i] * 4 < -32768 || r[i] * 4 > 32767) return false;
  return true;
}
static int EaPondFix(DWORD pd, int dx, int dz) {
  const DWORD t = RD(pd + 0x214), ter = t ? RD(t + 0x54) : 0, G = pd + 0x480;
  if (ter) ((void(__fastcall*)(P, P, DWORD))(DWORD_PTR)0x00C29C10)((P)(DWORD_PTR)ter, 0, pd + 0x21C);
  RD(pd + 0x22C) = RD(pd + 0x224) - RD(pd + 0x21C) + 1;
  int r = 0;
  if ((dx || dz) && *(volatile BYTE*)(DWORD_PTR)(G + 0xB5) && RD(G)) {
    BYTE* v = (BYTE*)(DWORD_PTR)((DWORD(__fastcall*)(P, P, DWORD, DWORD, DWORD))(DWORD_PTR)0x00619E80)((P)(DWORD_PTR)(G + 0x3C), 0, 0, 0, 0);
    if (v) { r = PondBufShift(v, (int)RD(G), dx, dz); ((void(__fastcall*)(P, P))(DWORD_PTR)0x00616C10)((P)(DWORD_PTR)(G + 0x3C), 0); }
    else r = -1;
  }
  const DWORD sc = RD(0x011D1860);
  if (sc) {
    ((void(__fastcall*)(P, P, DWORD))(DWORD_PTR)0x006E84C0)((P)(DWORD_PTR)sc, 0, pd);
    ((void(__fastcall*)(P, P))(DWORD_PTR)0x006FAC70)((P)(DWORD_PTR)pd, 0);
    ((void(__fastcall*)(P, P, DWORD, DWORD))(DWORD_PTR)0x006E84B0)((P)(DWORD_PTR)sc, 0, pd, 0);
  }
  return r;
}
static const struct { DWORD a; BYTE n; BYTE b[12]; } kPondSites[] = {
  { 0x00C29C10, 9, { 0x8B, 0x44, 0x24, 0x04, 0x83, 0x38, 0x00, 0x7D, 0x06 } },                       // terrain clamp
  { 0x006E84B0, 12, { 0x8B, 0x49, 0x08, 0x85, 0xC9, 0x74, 0x05, 0xE9, 0xC4, 0xDF, 0xFF, 0xFF } },   // scene add
  { 0x006E84C0, 12, { 0x8B, 0x49, 0x08, 0x85, 0xC9, 0x74, 0x05, 0xE9, 0x54, 0xC4, 0xFF, 0xFF } },   // scene remove
  { 0x006FAC70, 9, { 0x85, 0xC9, 0x74, 0x05, 0x8D, 0x41, 0x18, 0xEB, 0x02 } },                       // scene dirty
  { 0x00619E80, 10, { 0x8A, 0x44, 0x24, 0x0C, 0x33, 0xD2, 0xA8, 0x01, 0x74, 0x05 } },               // buffer lock
  { 0x00616C10, 12, { 0x8B, 0x41, 0x14, 0x8B, 0x08, 0x8B, 0x51, 0x30, 0x50, 0xFF, 0xD2, 0xC3 } },   // buffer unlock
  { 0x006E8330, 6, { 0xA1, 0x60, 0x18, 0x1D, 0x01, 0xC3 } },                                         // scene getter [0x11D1860]
};

// M: locomotion agents, circular list with its head node at LM+0x40, link agent+0x40, agent = node - 0x40, live when
// [agent+0x10] (0x83CEF3..0x83CF40); body = [agent+0x30] (0x839D75); rail body vtable 0x1027690, stairs (the 0x160
// motion object) 0x1027390 [verified]. §8.8.34: the body factory 0x956850 makes six kinds (animated Sim 0x1027294, car
// 0x10274DC, bicycle 0x10273D0, paddle boat 0x10275D4, rail 0x1027690, simple 0x102770C) [verified]; their +0xD0..+0xF4
// writes are rig-bone lookups (0x575E30), the paddle boat and simple body hold velocities only, so the five besides rail
// hold no world position and are accepted unshifted [inferred: they read the owner's position]. Only an unknown vtable
// counts in *other (safety net).
static const DWORD kVtRail = 0x01027690, kVtStairs = 0x01027390;
static const DWORD kVtBodyNoPos[] = { 0x01027294, 0x010274DC, 0x010273D0, 0x010275D4, 0x0102770C };
static int EnumBodies(DWORD lm, Item* out, int cap, int* other) {
  *other = 0;
  if (!lm) return 0;
  int n = 0, guard = 0;
  for (DWORD node = RD(lm + 0x40); node && node != lm + 0x40; node = RD(node)) {
    if (++guard > 1000000) return -2;
    DWORD ag = node - 0x40;
    if (!RD(ag + 0x10)) continue;
    DWORD body = RD(ag + 0x30); if (!body) continue;
    DWORD vt = RD(body);
    if (vt != kVtRail && vt != kVtStairs) {
      bool known = false; for (int k = 0; k < 5; k++) known |= vt == kVtBodyNoPos[k];
      if (!known) (*other)++;
      continue;
    }
    if (out) { if (n >= cap) return -3; out[n].p = body; out[n].a = vt == kVtRail ? 0 : 1; out[n].id = ag; out[n].holder = H_BODY; }
    n++;
  }
  return n;
}
// T follow-up: the four road partitions RN+0x50 / +0x74 / +0x98 / +0xBC (pointers, 0x38 bytes) key elements by their
// box cell (0xB80600, key from position) and rebuild lazily when their dirty byte +0xC is set (0xB85078, 0xB852F6);
// the terrain road records RN+0x1C (16 bytes, dirty byte +0xC) rebuild the road meshes [verified].
static int RoadsDirty(DWORD rn) {
  if (!rn) return 0;
  int n = 0;
  static const WORD kPart[4] = { 0x50, 0x74, 0x98, 0xBC };
  for (int i = 0; i < 4; i++) { DWORD p = RD(rn + kPart[i]); if (p) { *(volatile BYTE*)(DWORD_PTR)(p + 0xC) = 1; n++; } }
  DWORD b = RD(rn + 0x1C), e = RD(rn + 0x20);
  if (b && e > b && !((e - b) & 15) && (e - b) / 16 < 1000000) for (DWORD r = b; r < e; r += 16) { *(volatile BYTE*)(DWORD_PTR)(r + 0xC) = 1; n++; }
  return n;
}

// ---- the run: passes, cursors, slices ----

enum { PS_O, PS_P, PS_V, PS_T, PS_RT, PS_M, PS_RD, PS_L, PS_N };
static const struct { const char* tag; const char* name; int built, atomic; } kPass[PS_N] = {
  { "O", "object transforms", 1, 0 }, { "P", "physics shapes", 1, 0 },
  { "V", "render copy: root scene models through EA's writer", 1, 0 },
  { "T", "rail track table, road elements, road bridges, ponds", 1, 0 },
  { "Rt", "routing chunk table and colour index (one-way: wrapped column cleared, colour flood)", 1, 1 },
  { "M", "locomotion bodies: rail target point, stairs motion rows", 1, 0 },
  { "Rd", "script-held positions: the script half shifts them after the gate (lag shim), nothing native", 0, 0 },
  { "L", "lots and camera controllers", 1, 1 } };

// Holders a one-way slide would leave in the old frame (not mapped yet). A round trip is exact without them (each
// returns to where it was); a one-way slide is refused while any is present (§8.8.10 P2 notes). Live ones are counted.
static const char* const kUnmapped[] = {
  "terrain tables (heights, footprint and water grids, type map, paint tables; the cell x / z +4 / +8 and their resource keys move only with [Rebase] CellKeys=1, R-7)",
  "routing world-lot tree, footprint polygons, portals, finished paths, lot planner matrices",
  "FrameDatabase queued frames (positions of streamed models)",
  "unparented effects and Swarm particles",
  "scene maps SceneObjectLocationMap, regional fog map, lot scene node map",
  "window restore at load (R-1, G-606: built behind [Rebase] WindowRestore, design A at 0xC6D16E / 0xC6AFCD / 0xC6D3E4; stays listed until the live restore comparison passes; without it a load of a shifted save is marked damaged)",
  "water grid payload trees and the G maps with GridKeys=0 (shorelineMap / blockedNodeMap keys move only with [Rebase] GridKeys=1)",
  // P3: R-3 (seam compaction and the bounds scan) and R-6 (a pending whole-graph rebuild runs before the slide, a rebuilt
  // graph drops the stash) are mapped in rebase-p3.inl; Edit Town is refused by the script half
  // UH (rebase-uh.inl, §8.8.17): 1 leaves with WorldLotTree=1 + LotEntries=1 (its rest listed by UhLeft), 2 with
  // FrameBlock=1, 4 with SceneMaps=1; 3 (effects) and 5 (window restore) are hard stops (G-605, G-606)
};
static int g_stubsMapped;   // self-check only: the static list counts as mapped
// StripProve bypass (Rodney 2026-11-27, test only): with ProveGuard passing, the entries a generated test world cannot
// clear yet (effects without Effects=1, window restore, the G footprint entry with InferredSlots=0) are let through and
// logged as `PROVE bypass <entry>`; they stay on the list for every other run, and leave it only after the compare passes.
static int g_proveBypass;   // set by Session for one Unmapped call when ProveGuard passes
static LONG g_proveBypassed;
static int g_kitRelease;    // [Kit] Release=1 (release and player-kit inis): every test-only bypass refused

struct RunState {
  // plan
  int nDirs; float d[2][2]; Win win[2]; int dcx, dcz;
  int oneWay;          // 1: slide (dx, dz) and stay; 0: identity or round trip
  // items per pass (O, P, V, T, M, L); routing
  Item* items[PS_N]; int n[PS_N];
  Route rt;
  DWORD wm;            // for the lot index dirty byte (0 in the self-check unless faked)
  DWORD rn;            // road network (T follow-up)
  int cleared, velZeroed; BYTE velOld[3][32]; DWORD velCam[3];  // one-way: Rt chunks cleared, camera velocities
  struct { DWORD p; int dx, dz; } pondNet[512]; int nPondNet;      // §8.8.34: net step of each pond buffer (rollback)
  // cursor
  int dir, step, cursor; volatile LONG done, fault;
  Stats st[2][PS_N];
  int lastAtomic;      // pass index of the atomic group run last in this slice, -1 none
  // results
  int slices, slicesMain, reposts; double worstMs; int worstPass;
  int stubLogged[PS_N];
  int camSkip, camMis, camSlots, workerWoke;
  int wrote, simSlices, rollingBack, rbMainWait; const char* abortWhy;
  // P3: seam compaction (one-way), bounds scan before / after, records restored; G re-key per direction; T5 hashes
  int seamRecs, seamRefs, seamBad0, seamBad, seamAlias, seamBack; DWORD G; int gridDone[2], gridShore, gridBlocked; volatile LONG rbDone, rbOk, rbFault;
  int gkErased;             // §8.8.32: G entries of the dropped column erased in pass Rt
  int stripStep, stripOk;   // R-9: the strip step after Verify is the job of the next Drive (main thread only)
  int nPFull;               // R-9 (G-621): pass P with the leaving cells' shapes, which wait after the slice for the strip step
  int load;                 // window restore at load (rebase-wr.inl): world-file holders only; no effects, fog or camera hooks
};
static RunState g_r;
static void PondMoved(DWORD pd, int dx, int dz) {
  if (!g_pondFix || (!dx && !dz) || g_wrLoading) return;   // load-time window restore: the buffer is built after it
  RunState& r = g_r; int k = 0;
  while (k < r.nPondNet && r.pondNet[k].p != pd) k++;
  if (k == r.nPondNet) { if (k >= 512) { g_pondBufRefused++; return; } r.pondNet[k].p = pd; r.pondNet[k].dx = r.pondNet[k].dz = 0; r.nPondNet++; }
  if (g_pondFix(pd, dx, dz) < 0) { g_pondBufRefused++; Log("ERROR pond 0x%08lX: surface buffer not shifted (int16 range or lock failed)", pd); return; }
  r.pondNet[k].dx += dx; r.pondNet[k].dz += dz; g_pondFixed++;
}
// Routing world +0x981 = 1 means R equals the world file's (set by the ctor 0x82FBE9 and the teardown 0x82D140 on message
// 0x38E3C6C): EA's save 0xAAC24C then leaves R out, and world init 0xC626E8 re-reads R from the world file at load. A
// one-way slide rotates R, so it clears the flag as EA's own rebuild 0x8349C0 does at 0x834AA7: the save then carries the
// window-frame R (load 0xAAD1F0 clears the flag and reads it before LoadWorld) [verified, capstone, 2026-12-04].
static void RouteMarkChanged(DWORD rw) { if (rw) *(volatile BYTE*)(DWORD_PTR)(rw + 0x981) = 0; }
// s3 ts3native's known patches of two checked sites: SwarmGuard's call retarget at 0x91BC0A and RouteSnap's entry detour
// on World_FireEvent 0x78F2B0. Both stubs run EA's code (s3 docs/68), so the site keeps the meaning Atlas checks.
// Only these two sites, only E8 where EA has E8 or an entry E9, and only into ts3native.asi.
static bool Ts3nPatched(DWORD a, const BYTE* orig) {
  if (a != 0x0091BC0A && a != 0x0078F2B0) return false;
  const BYTE op = *(const BYTE*)(DWORD_PTR)a;
  if (!(op == 0xE8 && orig[0] == 0xE8) && !(op == 0xE9 && a == 0x0078F2B0)) return false;
  const DWORD t = a + 5 + *(const LONG*)(DWORD_PTR)(a + 1);
  HMODULE m = NULL; wchar_t p[MAX_PATH];
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(DWORD_PTR)t, &m) || !m) return false;
  if (!GetModuleFileNameW(m, p, MAX_PATH)) return false;
  const wchar_t* b = wcsrchr(p, L'\\');
  const bool ok = !_wcsicmp(b ? b + 1 : p, L"ts3native.asi");
  if (ok) Log("site 0x%08lX: s3 ts3native patch (%s to 0x%08lX) accepted", a, op == 0xE8 ? "call" : "entry jmp", t);
  return ok;
}
static bool CamFixed(int holder, DWORD off) { return g_r.oneWay && holder == H_CAM && (off == 0x840 || off == 0x850); }

static int PassAt(int dir, int step) { return dir == 0 ? step : PS_N - 1 - step; }

#include "rebase-r7.inl"
// §8.8.37: objects outside lots parked by the script half (GameObject.RemoveFromWorld: InWorld off and hidden flags only,
// the object, its scene model and its physics shape stay in EA's lists and are shifted as usual). Their items leave the
// window without counting as dropped. Ids sorted (binary search); the script sets the whole list before each slide
// (RebaseNative.Parked). g_parkLoad: the ids the window sidecar of the loaded save names (WindowCheckImpl).
static const int kParkMax = 4096;
static u64 g_parkIds[kParkMax], g_parkLoad[kParkMax];
static int g_nPark, g_nParkLoad;
static bool ParkedId(u64 id) {
  int lo = 0, hi = g_nPark - 1;
  while (lo <= hi) { int m = (lo + hi) / 2; if (g_parkIds[m] == id) return true; if (g_parkIds[m] < id) lo = m + 1; else hi = m - 1; }
  return false;
}
static int ParkAdd(u64 id) {   // count, or -1 full
  int i = g_nPark; while (i > 0 && g_parkIds[i - 1] >= id) i--;
  if (i < g_nPark && g_parkIds[i] == id) return g_nPark;
  if (g_nPark >= kParkMax) return -1;
  memmove(g_parkIds + i + 1, g_parkIds + i, (size_t)(g_nPark - i) * sizeof(u64)); g_parkIds[i] = id;
  return ++g_nPark;
}
// the owning object id of an item: object +8 / +0xC (the object service key, [verified] 0x939100), scene model +0x10 /
// +0x14 (the SOM key; = the object id [inferred]), physics shape +0x40 / +0x44 (copied into the hit record's object id
// at 0x6870FA, compared with object +8 / +0xC at 0xCCF4D2 [verified])
static bool ParkedItem(const Item& t) {
  if (!g_nPark) return false;
  if (t.holder == H_OBJ || t.holder == H_MODEL) return ParkedId(t.id);
  if (t.holder == H_SHAPE) return ParkedId(RD(t.p + 0x40) | (u64)RD(t.p + 0x44) << 32);
  return false;
}

#include "rebase-p3.inl"
#include "rebase-tt.inl"
#include "rebase-strip.inl"
#include "rebase-uh.inl"
#include "rebase-gaps.inl"

// 0 = the routing lock world+0x918 was not taken by its deadline: nothing rotated; 2 = one-way: the seam scan found
// references the flood or A* would decode into an empty chunk (nothing flooded, the rollback restores); 3 = out of memory
static int RouteApply(RunState& r, float dx, float dz) {
  if (!r.rt.R || !RD(r.rt.R + 8)) return 1;
  int dcx = (int)(dx / 32.0f), dcz = (int)(dz / 32.0f), rc = 1; bool moved = false;
  if (g_lockEnter && g_lockEnter(r.rt.lock) <= 0) return 0;
  __try {
    // R-3: kept records next to the dropped column lose their references into it (stashed), before the rotation
    if (r.oneWay && SeamCompact(r.rt.R, r.rt.w, r.rt.h, dcx, dcz, &r.seamRecs, &r.seamRefs) < 0) rc = 3;
    if (rc == 1) { Rotate((DWORD*)(DWORD_PTR)RD(r.rt.R + 8), r.rt.tmp, r.rt.w, r.rt.h, dcx, dcz); moved = true; }
    if (rc == 1 && r.oneWay) {
      // the column load (no wraparound): the entered column is EA's empty chunk; then EA's flood rebuilds the
      // per-chunk prefix +0x18 and the colours from the counts (0x66CE10, unconditional [verified])
      r.cleared = ColumnClear(r.rt, dcx, dcz);
      int now[2] = { g_shift[0] + (int)dx, g_shift[1] + (int)dz };
      r.seamBack = SeamRestore(r.rt.R, r.rt.w, r.rt.h, now);
      SeamScan(r.rt.R, r.rt.w, r.rt.h, &r.seamBad, &r.seamAlias);
      if (r.seamBad > r.seamBad0) rc = 2;
      else if (g_flood) g_flood(r.rt.R);
      // §8.8.32: the dropped column's G entries erased (recorded for the rollback), then the kept ones move with it
      if (rc == 1 && r.G) {
        const int e = GkErase(r.G, r.rt.w, r.rt.h, dcx, dcz, (int)dx / 4, (int)dz / 4);
        if (e >= 0) r.gkErased = e; else { rc = 3; Log("ERROR pass Rt: G erase of the dropped column %s (%d recorded for the rollback)", e == -1 ? "out of memory or map shape" : "read-back failed", g_nGk); }
      }
      if (rc == 1 && r.G) { if (GridApply(r.G, r.rt.w, r.rt.h, dx, dz, &r.gridShore, &r.gridBlocked)) r.gridDone[0] = 1; else rc = 3; }
    } else if (rc == 1 && r.G && !r.oneWay) {
      if (GridApply(r.G, r.rt.w, r.rt.h, dx, dz, &r.gridShore, &r.gridBlocked)) r.gridDone[r.dir] = 1; else rc = 3;
      if (r.rt.idxN == r.rt.w * r.rt.h) Rotate((DWORD*)(DWORD_PTR)RD(r.rt.R + 0x18), r.rt.tmp, r.rt.w, r.rt.h, dcx, dcz);
    } else if (rc == 1 && r.rt.idxN == r.rt.w * r.rt.h) Rotate((DWORD*)(DWORD_PTR)RD(r.rt.R + 0x18), r.rt.tmp, r.rt.w, r.rt.h, dcx, dcz);
    // R-8: G's cells, layer grids and payload trees with the routing table, under the same lock
    if (rc == 1 && moved && g_ttActive) { if (TtGrid(g_tt.G, r.rt.w, dx, dz)) g_tt.gridDone[r.dir] = 1; else rc = 3; }
    if (rc == 1 && moved && UhApply(r.dir) < 0) rc = 4;   // UH-1..3: world-lot tree, polygons, lot entries (planned at the gate)
    if (moved) RouteAfterMove(r.rt, "Rt");  // G-506, G-519: the table moved (also when the seam scan refuses: the rollback redoes it)
  } __finally { if (g_lockLeave) g_lockLeave(r.rt.lock); }
  return rc;
}
// one-way only, inside L: camera velocities +0x7E0 / +0x7F0 (§8.7.8 item 6) zeroed so the controller does not carry
// the old frame's motion into the new one; the old bytes are kept for the rollback
static void CamVelZero(RunState& r) {
  for (int i = 0; i < r.n[PS_L]; i++) {
    const Item& it = r.items[PS_L][i];
    if (it.holder != H_CAM || r.velZeroed >= 3) continue;
    bool seen = false; for (int k = 0; k < r.velZeroed; k++) seen |= r.velCam[k] == it.p;
    if (seen) continue;
    r.velCam[r.velZeroed] = it.p; memcpy(r.velOld[r.velZeroed], (const void*)(DWORD_PTR)(it.p + 0x7E0), 32);
    memset((void*)(DWORD_PTR)(it.p + 0x7E0), 0, 32); r.velZeroed++;
  }
}
// the lot index dirty byte under EA's WM+0x228 lock (the rebuild 0xC68680 clears it under that lock); 0 = lock not taken
static int MarkLotsDirty(DWORD wm) {
  if (!wm) return 1;
  if (g_lockEnter && g_lockEnter(wm + 0x228) <= 0) return 0;
  __try { *(volatile BYTE*)(DWORD_PTR)(wm + 0x1CC) = 1; } __finally { if (g_lockLeave) g_lockLeave(wm + 0x228); }
  return 1;
}

// R-8: pass T runs in one slice when the terrain tables move with it (no frame sees the cells half moved)
static bool Atomic(int p) { return kPass[p].atomic || (p == PS_T && g_ttActive); }
// [Rebase] SplitRender (rebase-split.inl): the passes of the current phase; the others are skipped (another phase runs them)
static int g_passMask = (1 << PS_N) - 1;
static int g_split;            // [Rebase] SplitRender, default 0
// One slice from the cursor: returns 1 when the whole run is done. budget 0 = no limit. Every 256 items the clock is read.
static int Slice(double budgetMs) {
  RunState& r = g_r;
  double t0 = g_now(); int worked = 0;
  r.lastAtomic = -1;
  while (r.dir < r.nDirs) {
    int p = PassAt(r.dir, r.step);
    Stats& st = r.st[r.dir][p];
    const float dx = r.d[r.dir][0], dz = r.d[r.dir][1];
    if (!(g_passMask & (1 << p))) r.step++;
    else if (!kPass[p].built) {
      if (!r.stubLogged[p]) { r.stubLogged[p] = 1; Log("pass %s not built (%s)", kPass[p].tag, kPass[p].name); }
      r.step++;
    } else {
      // an atomic group starts a fresh slice, except the mirror of the group that ran just before it (L out, L back),
      // which always follows in the same slice so no frame sees the camera between the two
      bool mirror = Atomic(p) && r.lastAtomic == p;
      if (!mirror && worked && budgetMs > 0 && g_now() - t0 >= budgetMs) return 0;
      if (Atomic(p) && worked && !mirror && budgetMs > 0) return 0;  // budget 0 = one stall, no slices
      if (p == PS_L && r.dir == 0 && r.cursor == 0 && g_beforeL && !r.load) g_beforeL();
      double ps = g_now();
      r.wrote = 1;
      if (r.cursor == 0) Log("pass %s start dir %d step (%g, %g): %d items", kPass[p].tag, r.dir, dx, dz, p == PS_RT ? 1 : r.n[p]);
      st.slices++;
      if (p == PS_RT) {
        int ra = RouteApply(r, dx, dz);
        if (!ra) { r.abortWhy = "routing-lock-timeout"; Log("ERROR routing lock world+0x918 not taken in 2 s: pass Rt dir %d not run", r.dir); return 0; }
        if (ra == 2) { r.abortWhy = "seam-refs-unsafe"; Log("ERROR seam scan: %d bad references after the clear (%d before the slide), %d aliasing; not flooded", r.seamBad, r.seamBad0, r.seamAlias); return 0; }
        if (ra == 4) { r.abortWhy = g_uhWhy ? g_uhWhy : "uh"; Log("ERROR pass Rt dir %d: UH %s", r.dir, r.abortWhy); return 0; }
        if (ra == 3) { r.abortWhy = "rt-p3-memory-or-shape"; Log("ERROR pass Rt: seam stash out of memory or a G map of unexpected shape (dir %d)", r.dir); return 0; }
        if (r.oneWay) Log("seam: %d records compacted (%d references into the dropped column stashed), %d restored, bounds scan bad %d (before %d), aliasing %d; G entries of the dropped column erased %d", r.seamRecs, r.seamRefs, r.seamBack, r.seamBad, r.seamBad0, r.seamAlias, r.gkErased);
        else if (r.G) Log("grid keys dir %d: shoreline keys %d, blocked nodes %d re-keyed", r.dir, r.gridShore, r.gridBlocked);
        st.items = 1; st.shifted = r.rt.R ? 1 : 0; r.cursor = 1;
      }
      else {
        Item* it = r.items[p]; int n = r.n[p], k = 0;
        if (p == PS_V && r.cursor == 0 && !r.load && !g_split && UhFxApply(r.win[r.dir], dx, dz, r.dir, r.oneWay) < 0) { r.abortWhy = "uh6-effects-shape"; Log("ERROR pass V dir %d: effect lists of unexpected shape", r.dir); return 0; }
        g_modelWin = r.win[0]; g_modelBack = r.nDirs == 2 && r.dir == 1;
        while (r.cursor < n) {
          const Item& x = it[r.cursor];
          if (!(p == PS_L && x.holder == H_CAM && r.camSkip)) st.shifted += Apply(x, r.win[r.dir], dx, dz);
          st.items++; r.cursor++;
          if (!Atomic(p) && budgetMs > 0 && (++k & 255) == 0 && g_now() - t0 >= budgetMs) break;
        }
        if (p == PS_L && r.cursor >= n && !MarkLotsDirty(r.wm)) { r.abortWhy = "lot-index-lock-timeout"; Log("ERROR lot index lock WM+0x228 not taken in 2 s after pass L dir %d", r.dir); return 0; }
        if (p == PS_L && r.cursor >= n && r.oneWay) CamVelZero(r);
        if (p == PS_T && r.cursor >= n && g_ttActive) {
          if (!TtTables(dx, dz)) { r.abortWhy = "r8-tables-memory"; Log("ERROR pass T dir %d: terrain tables not moved (out of memory)", r.dir); return 0; }
          g_tt.tabDone[r.dir] = 1; g_ttApplied++;
          Log("R-8 dir %d: terrain tables moved by (%g, %g): %d slots and descriptors, %d models, %d road records, type map %d blocks, %d blend layers; terrain shift (%d, %d)",
              r.dir, dx, dz, g_tt.cols * g_tt.rows, g_tt.nModel, g_tt.nRecs, g_tt.tStride * g_tt.tRows, g_tt.nLay, g_ttShift[0], g_ttShift[1]);
        }
        if (p == PS_T && r.cursor >= n) RoadsDirty(r.rn);
        if (p == PS_V && r.cursor >= n && g_uhScene && !r.load && !g_split) {   // UH-5: regional fog records, re-walked here (main-thread map)
          int f = UhFogShift(RD(kUhSomPP), dx, dz);
          if (f < 0) { r.abortWhy = f == -2 ? "uh5-fog-binade" : "uh5-fog-shape"; Log("ERROR pass V dir %d: fog map %s", r.dir, r.abortWhy); return 0; }
          g_uhFog += f; if (r.dir == 0) Log("UH-5 dir %d: fog records shifted %d", r.dir, f);
        }
        // the way back runs T before O: a bridge recomputed there read its still-moved object, so all bridges are
        // recomputed once more after O of the last direction
        if (p == PS_O && r.cursor >= n && r.nDirs == 2 && r.dir == 1 && !g_split) {   // split: T runs after O anyway
          int b = 0;
          for (int i = 0; i < r.n[PS_T]; i++) if (r.items[PS_T][i].holder == H_BRIDGE) { if (g_elemFix) g_elemFix(r.items[PS_T][i].p); b++; }
          if (b) { RoadsDirty(r.rn); Log("bridges recomputed after O: %d", b); }
        }
      }
      st.ms += g_now() - ps; worked = 1;
      if (Atomic(p)) r.lastAtomic = p;
      if (r.cursor < (p == PS_RT ? 1 : r.n[p])) return 0;
      Log("pass %s done dir %d: items %d, shifted %d, %.2f ms, slices %d", kPass[p].tag, r.dir, st.items, st.shifted, st.ms, st.slices);
      if (p == PS_L && r.dir == r.nDirs - 1 && g_afterL && !r.load) g_afterL();
      r.cursor = 0; r.step++;
    }
    if (r.step >= PS_N) { r.step = 0; r.dir++; }
  }
  return 1;
}

// ---- snapshot, precheck, verify ----

// one-way: the value a slot must hold after the slide (exact by the precheck); a round trip ends where it began
static DWORD WantOf(DWORD old, int axis, int isInt) {
  float d = g_r.d[0][axis ? 1 : 0];
  return isInt ? (DWORD)((int)old + (int)d) : Bits(Sh(Flt(old), d));
}
struct Snap { DWORD addr, old, want; u64 id; BYTE holder, isInt; WORD off; };  // want: the value after the run
static Snap* g_snap; static int g_nSnap, g_capSnap;

// items [lo, hi) into out (room cap): the slots written, or -1 when out is full (pure reads: also run on worker threads)
static int SnapItems(const Item* it, int lo, int hi, int only, Snap* out, int cap) {
  int m = 0;
  for (int i = lo; i < hi; i++) {
    if (only >= 0 && it[i].holder != only) continue;
    SlotRef s[kMaxSlots]; int k = Slots(it[i], s);
    for (int j = 0; j < k; j++) {
      if (m >= cap) return -1;
      Snap& x = out[m++];
      x.addr = s[j].addr; x.old = RD(s[j].addr); x.id = it[i].id; x.holder = it[i].holder; x.isInt = s[j].isInt; x.off = s[j].off;
      x.want = x.old;
      if (g_r.oneWay && !CamFixed(it[i].holder, it[i].a) && In(g_r.win[0], KeyF(s[0]), KeyF(s[1]))) x.want = WantOf(x.old, s[j].axis, s[j].isInt);
    }
  }
  return m;
}
static int SnapTake(const Item* it, int n, int only) {
  int m = SnapItems(it, 0, n, only, g_snap + g_nSnap, g_capSnap - g_nSnap);
  while (m < 0) {   // more slots than the room rule: grow (doubling) and take the list again; -1 only out of memory
    Snap* b = (Snap*)realloc(g_snap, (size_t)g_capSnap * 2 * sizeof(Snap));
    if (!b) { g_nSnap = g_capSnap; return -1; }
    g_snap = b; g_capSnap *= 2;
    m = SnapItems(it, 0, n, only, g_snap + g_nSnap, g_capSnap - g_nSnap);
  }
  g_nSnap += m;
  return 0;
}
// camera values are re-read right before L (main-thread state, moved by frames between the gate and L)
static void SnapReread(int holder) {
  for (int i = 0; i < g_nSnap; i++) if (g_snap[i].holder == holder) g_snap[i].want = g_snap[i].old = RD(g_snap[i].addr);
  if (!g_r.oneWay) return;
  for (int i = 0; i + 1 < g_nSnap; i++)  // camera snaps come in (x, z) pairs
    if (g_snap[i].holder == holder && holder == H_CAM && g_snap[i + 1].addr == g_snap[i].addr + 8) {
      if (!CamFixed(H_CAM, g_snap[i].off) && In(g_r.win[0], Flt(g_snap[i].old), Flt(g_snap[i + 1].old))) { g_snap[i].want = WantOf(g_snap[i].old, 0, 0); g_snap[i + 1].want = WantOf(g_snap[i + 1].old, 1, 0); }
      i++;
    }
}

// I-058-5 / I-058-6 (docs/058 §6): one line per one-way run with every lot whose footprint leaves, by the one-way window
// test and (R-8 active) the R-9 cell test, and how many have integer bounds inside the whole-metre box of their float
// corners +0x134..+0x150 (floor of the minimum, ceiling of the maximum: the box the script builds from lot.Corners). The
// world lot is left out, as the script leaves it out. Returns the window count.
static int LotAudit(const Item* L, int nL, const Win& w, int dx, int dz, DWORD worldLot, char* line, int cap) {
  int nw = 0, nc = 0, nu = 0, in = 0, shown = 0, at = 0, wl = 0, miss = 0; char ex[480]; ex[0] = 0;
  for (int i = 0; i < nL; i++) {
    if (L[i].holder == H_LOT && L[i].p == worldLot) {   // listed? and would R-9's four-corner gate count it (open question)
      wl = 1 + (g_ttActive && g_tt.cols > 0 && LotCornerAny(worldLot, [&](int x, int z) { return R9InLeaving(g_tt.cols, g_tt.rows, dx, dz, x, z); }));
      continue;
    }
    if (L[i].holder != H_LOT) continue;
    const DWORD l = L[i].p;
    const bool lw = LotCornerAny(l, [&](int x, int z) { return In(w, (float)x, (float)z) && !In(w, (float)x + dx, (float)z + dz); });
    const bool lc = g_ttActive && g_tt.cols > 0 && LotCornerAny(l, [&](int x, int z) { return R9InLeaving(g_tt.cols, g_tt.rows, dx, dz, x, z); });
    nw += lw; nc += lc;
    const float ox = RF(l + 0x190), oz = RF(l + 0x198);
    miss += lw && !(In(w, ox, oz) && !In(w, ox + dx, oz + dz));   // G-661: the old origin-only test would have let it slide
    if (!lw && !lc) continue;
    nu++;
    float fx0 = RF(l + 0x134), fx1 = fx0, fz0 = RF(l + 0x138), fz1 = fz0;
    for (int c = 1; c < 4; c++) { const float x = RF(l + 0x134 + 8 * c), z = RF(l + 0x138 + 8 * c); fx0 = x < fx0 ? x : fx0; fx1 = x > fx1 ? x : fx1; fz0 = z < fz0 ? z : fz0; fz1 = z > fz1 ? z : fz1; }
    const int bx0 = (int)floorf(fx0), bz0 = (int)floorf(fz0), bx1 = (int)ceilf(fx1), bz1 = (int)ceilf(fz1);
    const int x0 = (int)RD(l + 0x154), z0 = (int)RD(l + 0x158), x1 = (int)RD(l + 0x15C), z1 = (int)RD(l + 0x160);
    in += bx0 <= x0 && bz0 <= z0 && bx1 >= x1 && bz1 >= z1;
    if (shown < 3 && at >= 0 && at < (int)sizeof ex) {
      const int k = _snprintf(ex + at, sizeof ex - at, " 0x%016I64X int [%d %d %d %d] corner box [%d %d %d %d]", L[i].id, x0, z0, x1, z1, bx0, bz0, bx1, bz1);
      at = k < 0 ? -1 : at + k; shown++;
    }
  }
  ex[sizeof ex - 1] = 0;
  _snprintf(line, cap, "lot footprint native: leaving %d (window), %d (R-9 cells%s), origin test misses %d, int bounds inside the corner box %d/%d; world lot %s; first 3:%s",
            nw, nc, g_ttActive ? "" : ", R-8 off", miss, in, nu, wl == 2 ? "listed, in the R-9 strip" : wl ? "listed, not in the strip" : "not listed", shown ? ex : " none");
  line[cap - 1] = 0;
  return nw;
}

struct Pre { int exact, inexact, caught, outside, dropped, parked; const Item* first; DWORD firstOff; float firstV; const Item* firstDrop; };
static int g_preR9Own;   // G-621: R-9's gate is ready, so its teardown (0x6E84C0 / 0x686F50 / 0xC85F10) owns the leaving column's cells
// round-trip proof before any write: shifted items come back bit-exact; unshifted ones are not caught by the way back
static void Precheck(const Item* it, int n, const Win& w, float dx, float dz, int only, Pre* pr) {
  Win back = Moved(w, dx, dz);
  for (int i = 0; i < n; i++) {
    if (only >= 0 && it[i].holder != only) continue;
    SlotRef s[kMaxSlots]; int k = Slots(it[i], s);
    if (!k) continue;
    float kx = KeyF(s[0]), kz = KeyF(s[1]);
    // one-way: an item the slide would push out of the window sits in the dropped column (it must be paged out first);
    // camera slots are not content (the bounds box +0x840 starts at the window corner)
    // R-9: an empty paged lot shell (P1 drop, born paged) leaves with the step; its page is the lot's data [inferred: a
    // shell outside the window is read by nothing until its page-in, docs/022 §8.8.16]
    const bool shell = it[i].holder == H_LOT && g_stripBuild && g_ttActive && g_r9Shell && g_r9Shell(it[i].p);
    const bool r9 = g_preR9Own && it[i].holder == H_CELL;   // torn down and rebuilt by R-9, not dropped
    // G-661: a lot is dropped when its origin or any footprint corner leaves (the lot is one unit: counted once); the
    // world lot (WM+0xB0, bounds over the whole world) keeps the origin test only
    const bool lotDrop = it[i].holder == H_LOT && !(g_r.wm && it[i].p == RD(g_r.wm + 0xB0)) && LotCornerAny(it[i].p, [&](int x, int z) { return In(w, (float)x, (float)z) && !In(w, (float)x + dx, (float)z + dz); });
    if (g_r.oneWay && it[i].holder != H_CAM && !shell && !r9 && ((In(w, kx, kz) && !In(w, Sh(kx, dx), Sh(kz, dz))) || lotDrop)) {
      if (ParkedItem(it[i])) pr->parked++;   // §8.8.37: out of the world, leaves with the step
      else { pr->dropped++; if (!pr->firstDrop) pr->firstDrop = &it[i]; }
    }
    if (!In(w, kx, kz)) {
      pr->outside++;
      if ((dx != 0.0f || dz != 0.0f) && !g_r.oneWay) if (In(back, kx, kz)) { pr->caught++; if (!pr->first) { pr->first = &it[i]; pr->firstOff = s[0].off; pr->firstV = kx; } }
      continue;
    }
    for (int j = 0; j < k; j++) {
      if (s[j].isInt) { pr->exact++; continue; }
      float v = RF(s[j].addr), d = s[j].axis ? dz : dx;
      if (Exact(v, d)) pr->exact++;
      else { pr->inexact++; if (!pr->first) { pr->first = &it[i]; pr->firstOff = s[j].off; pr->firstV = v; } }
    }
  }
}

static int g_mis;
static void Mismatch(const char* holder, u64 id, DWORD off, DWORD old, DWORD now, bool isInt) {
  if (++g_mis <= 20) {
    if (isInt) Log("MISMATCH holder %s id 0x%016I64X field +0x%X old %d new %d", holder, id, off, (int)old, (int)now);
    else Log("MISMATCH holder %s id 0x%016I64X field +0x%X old 0x%08X (%.7g) new 0x%08X (%.7g)", holder, id, off, old, Flt(old), now, Flt(now));
  }
}
// holderMask: bits of H_*; routing (bit 8) compares the two tables with their copies
static int Verify(int holderMask, int* slots) {
  int before = g_mis; *slots = 0;
  for (int i = 0; i < g_nSnap; i++) {
    const Snap& s = g_snap[i];
    if (!(holderMask & (1 << s.holder))) continue;
    (*slots)++;
    DWORD now = RD(s.addr);
    if (now != s.want) Mismatch(kHolder[s.holder], s.id, s.off, s.want, now, s.isInt != 0);
  }
  if ((holderMask & 0x100) && g_r.rt.R && g_r.rt.tabCopy && g_r.oneWay && !g_r.rollingBack) {
    // one-way (not after a rollback, which puts both tables back as on a round trip): the table is the gate copy rotated by the step, the wrapped chunks hold a count of 0; the colour
    // index was rebuilt by EA's flood (not compared)
    Route& rt = g_r.rt; int n = rt.w * rt.h, dcx = (int)(g_r.d[0][0] / 32.0f), dcz = (int)(g_r.d[0][1] / 32.0f);
    DWORD* want = (DWORD*)malloc((size_t)n * 4);
    if (!want) { Mismatch("routing chunk table", 0, 0x08, 0, 0, true); return g_mis - before; }
    memcpy(want, rt.tabCopy, (size_t)n * 4); Rotate(want, rt.tmp, rt.w, rt.h, dcx, dcz);
    const DWORD* t = (const DWORD*)(DWORD_PTR)RD(rt.R + 8); DWORD rec = RD(rt.R + 0xC);
    for (int c = 0; c < n; c++, (*slots)++) {
      if (t[c] != want[c]) Mismatch("routing chunk table", (u64)c, 0x08, want[c], t[c], true);
      else if (Wrapped(c % rt.w, c / rt.w, rt.w, rt.h, dcx, dcz) && *(const WORD*)(DWORD_PTR)(rec + t[c])) Mismatch("routing wrapped chunk count", (u64)c, 0x0C, 0, *(const WORD*)(DWORD_PTR)(rec + t[c]), true);
    }
    free(want);
  } else if ((holderMask & 0x100) && g_r.rt.R && g_r.rt.tabCopy) {
    const DWORD* t = (const DWORD*)(DWORD_PTR)RD(g_r.rt.R + 8); int n = g_r.rt.w * g_r.rt.h;
    for (int c = 0; c < n; c++, (*slots)++) if (t[c] != g_r.rt.tabCopy[c]) Mismatch("routing chunk table", (u64)c, 0x08, g_r.rt.tabCopy[c], t[c], true);
    if (g_r.rt.idxCopy) {
      const DWORD* x = (const DWORD*)(DWORD_PTR)RD(g_r.rt.R + 0x18);
      for (int c = 0; c < g_r.rt.idxN; c++, (*slots)++) if (x[c] != g_r.rt.idxCopy[c]) Mismatch("routing colour index", (u64)c, 0x18, g_r.rt.idxCopy[c], x[c], true);
    }
  }
  return g_mis - before;
}

// ---- gate cost: one walk per list, offload of the snapshot copy and the verify compare (docs/022 §8.8.18) ----

// One walk per list into a buffer that grows: a list is never counted by one walk and filled by another (the main thread
// may add or free an entry between the two: 'list-changed models 11168/11169', SV 12-04). A walk that overflows its buffer
// (-3) is dropped and run again with twice the room (the hint from the last run keeps that to the first run); at maxCap
// the -3 stands. *buf is malloc'd (cap + 1 items), the caller frees it.
static int g_walks;
static const int kWalkMax = 4000000;
template <class F> static int Walk(F fill, Item** buf, int* cap, int maxCap) {
  if (*cap < 16) *cap = 16;
  if (*cap > maxCap) *cap = maxCap;
  for (;;) {
    if (!*buf && !(*buf = (Item*)malloc(((size_t)*cap + 1) * sizeof(Item)))) return -4;
    const int n = fill(*buf, *cap); g_walks++;
    if (n != -3 || *cap >= maxCap) return n;
    const int c = *cap > maxCap / 2 ? maxCap : *cap * 2;
    Item* b = (Item*)realloc(*buf, ((size_t)c + 1) * sizeof(Item));
    if (!b) return -4;
    *buf = b; *cap = c;
  }
}

// [Rebase] Offload (default 0): the snapshot copy and the verify compare split into Offload chunks of the list, chunk 0
// on the calling thread and the others on their own threads, joined in list order. Pure reads (with HoldMain=1 of memory
// no thread changes meanwhile); every write stays on its owning thread. A chunk that faults or overflows its room, or
// a compare that finds a mismatch, is run again serially, so the result and every log line equal the serial path.
static int g_offload, g_parMin = 4096;
static LONG g_parSnap, g_parVerify, g_parRedo;
struct ParArg { void (*fn)(void*, int); void* ctx; int k; };
static DWORD WINAPI ParThread(LPVOID p) { ParArg* a = (ParArg*)p; a->fn(a->ctx, a->k); return 0; }
static int Parts() { return g_offload > 8 ? 8 : g_offload; }
static void ParRun(int parts, void (*fn)(void*, int), void* ctx) {
  HANDLE t[8] = {}; ParArg a[8];
  for (int k = 1; k < parts; k++) {
    a[k].fn = fn; a[k].ctx = ctx; a[k].k = k;
    t[k] = CreateThread(NULL, 256 * 1024, ParThread, &a[k], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t[k]) fn(ctx, k);   // no thread: that chunk on this one
  }
  fn(ctx, 0);
  for (int k = 1; k < parts; k++) if (t[k]) { WaitForSingleObject(t[k], INFINITE); CloseHandle(t[k]); }
}
// slots per holder at most (the snapshot room rule of Session); a chunk that needs more is redone serially
static int SlotMax(BYTE h) {
  switch (h) { case H_TRACK: return 3; case H_LOT: return 16; case H_ROAD: case H_BRIDGE: case H_CELL: return 8; case H_POND: return 10; case H_PNODE: return 4; case H_BODY: return 6; default: return 2; }
}
struct SnapPart { const Item* it; int lo, hi, only, cap, n; Snap* s; LONG fault; };
static void SnapPartRun(void* c, int k) {
  SnapPart& p = ((SnapPart*)c)[k];
  __try { p.n = SnapItems(p.it, p.lo, p.hi, p.only, p.s, p.cap); } __except (EXCEPTION_EXECUTE_HANDLER) { p.fault = 1; }
}
static int SnapTakePar(const Item* it, int n, int only) {
  const int parts = Parts();
  if (parts < 2 || n < g_parMin) return SnapTake(it, n, only);
  SnapPart p[8]; memset(p, 0, sizeof p); bool ok = true;
  for (int k = 0; k < parts; k++) {
    p[k].it = it; p[k].only = only; p[k].lo = (int)((__int64)n * k / parts); p[k].hi = (int)((__int64)n * (k + 1) / parts);
    for (int i = p[k].lo; i < p[k].hi; i++) p[k].cap += SlotMax(it[i].holder);
    p[k].s = (Snap*)malloc(((size_t)p[k].cap + 1) * sizeof(Snap)); ok = ok && p[k].s;
  }
  if (ok) ParRun(parts, SnapPartRun, p);
  int tot = 0;
  for (int k = 0; k < parts && ok; k++) { ok = !p[k].fault && p[k].n >= 0; tot += p[k].n; }
  ok = ok && g_nSnap + tot <= g_capSnap;   // no room: the serial path below grows the buffer
  if (ok) for (int k = 0; k < parts; k++) { memcpy(g_snap + g_nSnap, p[k].s, (size_t)p[k].n * sizeof(Snap)); g_nSnap += p[k].n; }
  for (int k = 0; k < parts; k++) free(p[k].s);
  if (!ok) { g_parRedo++; return SnapTake(it, n, only); }
  g_parSnap++;
  return 0;
}
struct VerPart { int lo, hi, mask, slots, mis; LONG fault; };
static void VerPartRun(void* c, int k) {
  VerPart& p = ((VerPart*)c)[k];
  __try {
    for (int i = p.lo; i < p.hi; i++) { const Snap& s = g_snap[i]; if (!(p.mask & (1 << s.holder))) continue; p.slots++; if (RD(s.addr) != s.want) p.mis++; }
  } __except (EXCEPTION_EXECUTE_HANDLER) { p.fault = 1; }
}
static int VerifyPar(int holderMask, int* slots) {
  const int parts = Parts();
  if (parts < 2 || g_nSnap < g_parMin) return Verify(holderMask, slots);
  VerPart p[8]; memset(p, 0, sizeof p);
  // bit 8 is H_POND and the routing tables alike (Verify's quirk): ponds and routing go to the serial call below
  for (int k = 0; k < parts; k++) { p[k].mask = holderMask & ~0x100; p[k].lo = (int)((__int64)g_nSnap * k / parts); p[k].hi = (int)((__int64)g_nSnap * (k + 1) / parts); }
  ParRun(parts, VerPartRun, p);
  int s = 0, mis = 0; LONG fault = 0;
  for (int k = 0; k < parts; k++) { s += p[k].slots; mis += p[k].mis; fault |= p[k].fault; }
  if (mis || fault) { g_parRedo++; return Verify(holderMask, slots); }   // serially again: the same MISMATCH lines and count
  g_parVerify++;
  int rs = 0; const int m = Verify(holderMask & 0x100, &rs);   // ponds and the routing tables: this thread
  *slots = s + rs;
  return m;
}

#include "rebase-strip-step.inl"

// ---- rollback: every snapshot value written back, then EA's follow-ups (a FAIL, a fault, a lock timeout, the ceiling) ----

// 1 = done; 0 = the routing lock was not taken (tables left as they are)
static bool g_fbRb;   // HoldFallback's rollback: a model that does not read back its gate value fails it (the re-run would double its step)
static int RollbackBody() {
  RunState& r = g_r; int wrote = 0;
  // R-9 first: the cells that wrapped in, rebuilt EA's way at their place after R-8's add (main thread), with pass P and
  // the snapshot re-pointed at their new shapes; then the snapshot, R-8 and the rest as for any run
  WrReenterUndo();   // window restore: held roads and ponds that came back in the strip step are held again
  const int r9Back = g_r9.built ? R9Undo() : 1;
  // scene models go back through EA's writer below (it skips a matrix equal to the one stored)
  for (int i = 0; i < g_nSnap; i++) if (g_snap[i].holder != H_MODEL && RD(g_snap[i].addr) != g_snap[i].old) { RD(g_snap[i].addr) = g_snap[i].old; wrote++; }
  for (int i = 0; i < r.n[PS_T]; i++) if (r.items[PS_T][i].holder == H_CELL) R7Moved(r.items[PS_T][i].p);   // R-7: the side table follows
  if (g_ttActive) TtUndo(r.d);   // R-8: tables, models and the terrain shift back (cells came back with the snapshot)
  SeaUndo();   // G-680: the sea tiles the step rebuilt, again from the old terrain
  int ok = 1;
  if (r.rt.R && r.rt.tabCopy && RD(r.rt.R + 8)) {
    if (g_lockEnter && g_lockEnter(r.rt.lock) <= 0) ok = 0;
    else __try {
      if (r.oneWay && r.cleared) ColumnRestore(r.rt, (int)(r.d[0][0] / 32.0f), (int)(r.d[0][1] / 32.0f));  // through the rotated table
      memcpy((void*)(DWORD_PTR)RD(r.rt.R + 8), r.rt.tabCopy, (size_t)r.rt.w * r.rt.h * 4);
      if (r.oneWay) { int u = SeamUndoRun(r.rt.R); if (u) Log("rollback: seam records written back %d", u); }
      if (g_ttActive && !TtGridUndo(r.rt.w, r.d)) ok = 0;   // R-8 G before the P3 keys (the reverse of the run)
      if (!UhUndo()) ok = 0;
      for (int d = 1; d >= 0; d--) if (r.gridDone[d] && r.G) { int a, b; if (GridApply(r.G, r.rt.w, r.rt.h, -r.d[d][0], -r.d[d][1], &a, &b)) r.gridDone[d] = 0; else ok = 0; }
      if (r.G && g_nGk) { const int n = g_nGk, b = GkReinsert(r.G); Log("rollback: G entries of the dropped column inserted again %d of %d", b < 0 ? n - g_nGk : b, n); if (b < 0) ok = 0; }   // §8.8.32, old keys
      if (r.oneWay && r.cleared) { if (g_flood) g_flood(r.rt.R); r.cleared = 0; }
      else if (r.rt.idxCopy && (int)((RD(r.rt.R + 0x1C) - RD(r.rt.R + 0x18)) / 4) == r.rt.idxN) memcpy((void*)(DWORD_PTR)RD(r.rt.R + 0x18), r.rt.idxCopy, (size_t)r.rt.idxN * 4);
      RouteAfterMove(r.rt, "rollback");
    } __finally { if (g_lockLeave) g_lockLeave(r.rt.lock); }
  }
  int models = 0, roads = 0;
  for (int i = 0; i < r.n[PS_V]; i++) {
    const Item& it = r.items[PS_V][i];
    if (RD(it.p + 0xB0) == it.ox && RD(it.p + 0xB8) == it.oz) continue;
    __declspec(align(16)) float m[16]; memcpy(m, (const void*)(DWORD_PTR)(it.p + 0x80), 64);
    m[12] = Flt(it.ox); m[14] = Flt(it.oz); if (g_modelWrite) g_modelWrite(it.p, m); models++;
    if (g_fbRb && (RD(it.p + 0xB0) != it.ox || RD(it.p + 0xB8) != it.oz)) ok = 0;
  }
  for (int i = 0; i < r.n[PS_T]; i++) { const Item& it = r.items[PS_T][i]; if ((it.holder == H_ROAD || it.holder == H_BRIDGE) && g_elemFix) { g_elemFix(it.p); roads++; } }
  if (roads) RoadsDirty(r.rn);
  for (int k = 0; k < r.nPondNet; k++) if (g_pondFix && (r.pondNet[k].dx || r.pondNet[k].dz)) {   // §8.8.34: slots are back
    if (g_pondFix(r.pondNet[k].p, -r.pondNet[k].dx, -r.pondNet[k].dz) < 0) ok = 0; else r.pondNet[k].dx = r.pondNet[k].dz = 0; }
  if (g_uhFx) UhFxUndo(r.oneWay);
  if (g_uhScene) { int fb = UhFogUndo(RD(kUhSomPP)); if (fb) Log("UH-5 rollback: fog records written back %d", fb); }
  for (int k = 0; k < r.velZeroed; k++) memcpy((void*)(DWORD_PTR)(r.velCam[k] + 0x7E0), r.velOld[k], 32);
  r.velZeroed = 0;
  int shapes = 0, lots = 0;
  for (int i = 0; i < r.n[PS_P]; i++) { const Item& it = r.items[PS_P][i]; if (g_reinsert && RD(it.p + 0x48)) { g_reinsert(it.a, it.p); shapes++; } }
  for (int i = 0; i < r.n[PS_L]; i++) {
    const Item& it = r.items[PS_L][i];
    if (it.holder != H_LOT || !g_lotMoved) continue;
    __declspec(align(16)) float m[16]; memcpy(m, (const void*)(DWORD_PTR)(it.p + 0x1B0), 64); g_lotMoved(it.p, m); lots++;
  }
  if (!MarkLotsDirty(r.wm)) ok = 0;
  Log("rollback: %d slots written back of %d, %d models rewritten, %d road elements recomputed, %d shapes reinserted, %d lots reposted, routing tables %s",
      wrote, g_nSnap, models, roads, shapes, lots, ok ? "restored" : "NOT restored (lock)");
  return ok && r9Back;
}

// ---- command text (the script half passes dx, dz; people type "rebase dx dz") ----

// 1 = ok; *why names the refusal. A one-way slide is at most 2048 m (one top-binade step, §8.1) and not 0.
static int CheckStep(int dx, int dz, const char** why, int oneWay = 0) {
  *why = "";
  if (dx % 32 || dz % 32) { *why = "step-not-chunk"; return 0; }
  if (dx < -4096 || dx > 4096 || dz < -4096 || dz > 4096) { *why = "step-too-large"; return 0; }
  if (oneWay && !dx && !dz) { *why = "slide-zero"; return 0; }
  if (oneWay && (dx < -2048 || dx > 2048 || dz < -2048 || dz > 2048)) { *why = "slide-beyond-binade-step"; return 0; }
  return 1;
}
// one-way: the holders still unmapped (static list) plus live unmapped ones; writes a list, returns how many
static int Unmapped(int otherBodies, int ponds, int stickers, char* out, size_t cap) {
  int n = 0; size_t o = 0; out[0] = 0;
#define ADD(s) do { if (o < cap) o += _snprintf(out + o, cap - o, "%s%s", n ? "; " : "", s); n++; if (o >= cap) o = cap - 1; } while (0)
#define ADDP(s, tag) do { if (g_proveBypass) { g_proveBypassed++; Log("PROVE bypass %s (test only, StripProve=1 on a generated test world): %s", tag, s); } else ADD(s); } while (0)
  // R-8: with the terrain tables moving, entries 0 (terrain) and 6 (G payload) are mapped; the entered strip is not
  if (!g_stubsMapped) for (int i = 0; i < (int)(sizeof kUnmapped / sizeof kUnmapped[0]); i++) if ((!g_ttActive || (i != 0 && i != 6)) && !UhCovers(i)) { if (i == 3 || i == 5) ADDP(kUnmapped[i], i == 3 ? "effects" : "window-restore"); else ADD(kUnmapped[i]); }
  if (!g_stubsMapped && g_ttActive) {
    // R-9 (rebase-strip.inl) builds the strip with EA's own per-cell builders once its gate passes; the entry goes only
    // when that build is proved against a world loaded at the shifted origin in a live job (g_r9Proven)
    if (!g_r9Proven || g_r9.n <= 0)
      ADD("terrain entered strip: the cells that leave wrap in with the meshes, kd-trees and resource keys of the place they left; R-9 strip build not proved (r9 gate: no source for the entered keys, grid half not built)");
    if (!g_inferred) ADDP("G footprint polygons +0x7D0 and the road key list +0xC0 [inferred] (InferredSlots=0)", "g-footprint");
  }
  // UH: a covered entry leaves the list (docs/022 §8.8.17); what is left of it is a note, logged, not counted (G-624)
  if (!g_stubsMapped) for (int i = 0; i < (int)(sizeof kUnmapped / sizeof kUnmapped[0]); i++) if (UhCovers(i) && UhLeft(i)) Log("unmapped note (entry covered, not counted): %s", UhLeft(i));
  char b[96];
  // §8.8.34: known body kinds, ponds (with their EA sites) and stickers are mapped; what stays is the safety net
  if (otherBodies) { _snprintf(b, sizeof b, "%d locomotion bodies of unknown kinds (vtable not one of the factory's six)", otherBodies); b[95] = 0; ADD(b); }
  if (ponds && !g_pondFix) { _snprintf(b, sizeof b, "%d ponds: pond follow-up EA sites differ (clamp, buffer, scene)", ponds); b[95] = 0; ADD(b); }
  (void)stickers;
#undef ADD
#undef ADDP
  out[cap - 1] = 0;
  return n;
}
static int ParseRebase(const char* s, int* dx, int* dz) {
  char w[16] = ""; int a = 0, b = 0;
  if (sscanf(s, "%15s %d %d", w, &a, &b) != 3 || strcmp(w, "rebase")) return 0;
  *dx = a; *dz = b; return 1;
}

// ---- offline self-check: fakes for every enumerator and the slice engine ----

static int g_checks, g_fails;
static const char* g_firstFail;  // the first failed check of the last self-check: named on the stand-down line
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; if (!g_firstFail) g_firstFail = what; Log("self-check: FAIL %s", what); } }
#include "rebase-tt-check.inl"
#include "rebase-strip-check.inl"
#include "rebase-strip-grid-check.inl"
#include "rebase-uh-check.inl"
static void SelfCheckWr();   // rebase-wr-check.inl (included with rebase-wr.inl before Session)
static void SelfCheckSea();  // rebase-sea-check.inl
static void SelfCheckSplit();   // rebase-split.inl
static void SelfCheckHoldFallback();   // below SelfCheckDrive (needs the fake main thread)
static void SelfCheckPageShift();   // rebase-pageshift.inl
#include "rebase-gaps-check.inl"
static double g_fakeT;
static double FakeNow() { return g_fakeT += 0.01; }   // 0.01 ms per read
static int g_fakeReinserts, g_fakeLotMoves, g_fakeLocks;
static void FakeReinsert(DWORD, DWORD) { g_fakeReinserts++; }
static void FakeLotMoved(DWORD, const float*) { g_fakeLotMoves++; }
static int g_fakeLockFail;
static int FakeLock(DWORD) { if (g_fakeLockFail) return -2; g_fakeLocks++; return 1; }
static void FakeUnlock(DWORD) { g_fakeLocks--; }
static int g_fakeModelWrites, g_fakeElemFixes, g_fakeFloods;
static void FakeModelWrite(DWORD m, const float* mat) { memcpy((void*)(DWORD_PTR)(m + 0x80), mat, 64); g_fakeModelWrites++; }
// stands in for EA's recompute: the element's box +0x10 / +0x14 from its first point (bridges: from their "object")
static void FakeElemFix(DWORD e) {
  g_fakeElemFixes++;
  DWORD src = RD(e + 0x1B8) ? RD(e + 0x1B8) : e + 0x30;  // fake bridge: +0x1B8 points at its object's x, z
  RF(e + 0x10) = RF(src); RF(e + 0x14) = RF(src + 4);
}
static void FakeFlood(DWORD) { g_fakeFloods++; }
static BYTE* Z(size_t n) { BYTE* p = (BYTE*)_aligned_malloc(n, 16); if (p) memset(p, 0, n); return p; }

// G-661 (docs/058 §4): the one-way dropped-column test by the lot footprint (LotCornerAny, shared with R-9). Window
// [0, 1024)^2. The same cases are in tools/selftest/lotseam/LotSeamTest.cs (script half, G-662).
static void ResetRun();
static void SelfCheckLotFoot() {
  const int savedOwn = g_preR9Own, savedSb = g_stripBuild; g_preR9Own = 0; g_stripBuild = 0;
  BYTE* l = Z(0x400); Item it; memset(&it, 0, sizeof it); it.p = (DWORD)(DWORD_PTR)l; it.id = 0x58; it.holder = H_LOT;
  const Win w = { 0.0f, 1024.0f, 0.0f, 1024.0f };
  struct Case { float ox, oz; int x0, z0, x1, z1, dx, dz, dropped; const char* what; };
  static const Case k[] = {
    { 300, 400, 250, 390, 320, 420, -256, 0, 1, "G-661: origin stays, two corners in the dropped column: dropped once (one unit, not per corner)" },
    { 300, 400, 290, 390, 320, 420, -256, 0, 0, "G-661: footprint all in the staying cells: not dropped" },
    { 300, 400, 250, 390, 256, 420, -256, 0, 1, "G-661: last metre x1 - 1 = 255 in the dropped column: dropped" },
    { 300, 400, 256, 390, 320, 420, -256, 0, 0, "G-661: touching the line (x0 = 256) is not crossing it" },
    { 290, 5, 200, -10, 300, 20, -256, 0, 1, "G-661: over the low z edge, only corner (x0, z1) leaves" },
    { 290, 1015, 200, 1010, 300, 1040, -256, 0, 1, "G-661: over the high z edge, only corner (x0, z0) leaves" },
    { 720, 5, 700, -10, 800, 20, 256, 0, 1, "G-661: over the low z edge, only corner (x1, z1) leaves" },
    { 720, 1015, 700, 1010, 800, 1040, 256, 0, 1, "G-661: over the high z edge, only corner (x1, z0) leaves" },
    { 400, 300, 390, 250, 420, 320, 0, -256, 1, "G-661: z step, a corner row in the dropped row: dropped" },
  };
  for (int c = 0; c < (int)(sizeof k / sizeof k[0]); c++) {
    *(float*)(l + 0x190) = k[c].ox; *(float*)(l + 0x198) = k[c].oz;
    *(int*)(l + 0x154) = k[c].x0; *(int*)(l + 0x158) = k[c].z0; *(int*)(l + 0x15C) = k[c].x1; *(int*)(l + 0x160) = k[c].z1;
    ResetRun(); g_r.oneWay = 1; Pre pr; memset(&pr, 0, sizeof pr);
    Precheck(&it, 1, w, (float)k[c].dx, (float)k[c].dz, -1, &pr);
    Chk(pr.dropped == k[c].dropped && (!k[c].dropped || pr.firstDrop == &it), k[c].what);
  }
  { ResetRun(); Pre pr; memset(&pr, 0, sizeof pr);   // a round trip has no dropped column
    *(int*)(l + 0x154) = 250; *(int*)(l + 0x15C) = 320; *(float*)(l + 0x190) = 300; *(float*)(l + 0x198) = 400; *(int*)(l + 0x158) = 390; *(int*)(l + 0x160) = 420;
    Precheck(&it, 1, w, -256.0f, 0.0f, -1, &pr); Chk(pr.dropped == 0, "G-661: round trip: no dropped-column test"); }
  { // the world lot (WM+0xB0) keeps the origin test: its bounds span the world
    BYTE* wm = Z(0x200); *(DWORD*)(wm + 0xB0) = it.p;
    *(int*)(l + 0x154) = 0; *(int*)(l + 0x158) = 0; *(int*)(l + 0x15C) = 1024; *(int*)(l + 0x160) = 1024; *(float*)(l + 0x190) = 512; *(float*)(l + 0x198) = 512;
    ResetRun(); g_r.oneWay = 1; g_r.wm = (DWORD)(DWORD_PTR)wm; Pre pr; memset(&pr, 0, sizeof pr); Precheck(&it, 1, w, -256.0f, 0.0f, -1, &pr);
    const int asWorld = pr.dropped;
    g_r.wm = 0; memset(&pr, 0, sizeof pr); Precheck(&it, 1, w, -256.0f, 0.0f, -1, &pr);
    Chk(asWorld == 0 && pr.dropped == 1, "G-661: the world lot keeps the origin test; the same bounds on an ordinary lot drop");
    _aligned_free(wm); }
  { // §8.8.37: a parked object's items (object by id, scene model by id, physics shape by its owner id +0x40 / +0x44) leave
    // without counting; the same items of a non-parked object still count; a round trip ignores the list
    BYTE* m = Z(0x400); Item pi[6]; memset(pi, 0, sizeof pi);
    for (int q = 0; q < 6; q++) {
      pi[q].p = (DWORD)(DWORD_PTR)(m + 0x80 * q); pi[q].holder = (BYTE)(q % 3 == 0 ? H_OBJ : q % 3 == 1 ? H_MODEL : H_SHAPE);
      const u64 owner = q < 3 ? 0xF87500F5F88B72F0ull : 0xF87500F5F88B7300ull;
      pi[q].id = pi[q].holder == H_SHAPE ? (u64)q : owner;
      if (pi[q].holder == H_SHAPE) { RD(pi[q].p + 0x40) = (DWORD)owner; RD(pi[q].p + 0x44) = (DWORD)(owner >> 32); }
      const DWORD xo = pi[q].holder == H_OBJ ? 0x20 : pi[q].holder == H_MODEL ? 0xB0 : 0x10;
      RF(pi[q].p + xo) = 500.0f; RF(pi[q].p + xo + 8) = 100.0f;   // z 100: leaves with dz -256
    }
    const int savedN = g_nPark; g_nPark = 0;
    ResetRun(); g_r.oneWay = 1; Pre pr; memset(&pr, 0, sizeof pr); Precheck(pi, 6, w, 0.0f, -256.0f, -1, &pr);
    Chk(pr.dropped == 6 && pr.parked == 0, "§8.8.37: no parked ids: object, model and shape of both objects dropped");
    Chk(ParkAdd(0xF87500F5F88B72F0ull) == 1 && ParkAdd(0x10) == 2 && ParkAdd(0xF87500F5F88B72F0ull) == 2 && g_parkIds[0] == 0x10, "§8.8.37: parked list sorted, one entry per id");
    memset(&pr, 0, sizeof pr); Precheck(pi, 6, w, 0.0f, -256.0f, -1, &pr);
    Chk(pr.dropped == 3 && pr.parked == 3 && pr.firstDrop == &pi[3], "§8.8.37: the parked object's three items leave uncounted, the other object's three still count");
    ResetRun(); memset(&pr, 0, sizeof pr); Precheck(pi, 6, w, 0.0f, -256.0f, -1, &pr);
    Chk(pr.dropped == 0 && pr.parked == 0, "§8.8.37: round trip: no dropped-column test, parked list unused");
    g_nPark = savedN; ResetRun(); _aligned_free(m); }
  { // I-058-5 / I-058-6 audit line: lot a leaves with int bounds inside its corner box, lot b leaves with bounds outside
    // it, lot c stays, lot d is the world lot (left out)
    BYTE* lb[4]; Item li[4]; memset(li, 0, sizeof li);
    static const int kB[4][4] = { { 250, 390, 320, 420 }, { 250, 390, 320, 420 }, { 290, 390, 320, 420 }, { 0, 0, 1024, 1024 } };
    static const float kF[4][4] = { { 250.5f, 390.0f, 319.5f, 419.2f }, { 252.0f, 390.0f, 318.0f, 420.0f }, { 290, 390, 320, 420 }, { 0, 0, 1024, 1024 } };
    for (int q = 0; q < 4; q++) {
      lb[q] = Z(0x400); li[q].p = (DWORD)(DWORD_PTR)lb[q]; li[q].id = 0xA0 + q; li[q].holder = H_LOT;
      for (int c = 0; c < 4; c++) { RF(li[q].p + 0x134 + 8 * c) = c == 1 || c == 2 ? kF[q][2] : kF[q][0]; RF(li[q].p + 0x138 + 8 * c) = c >= 2 ? kF[q][3] : kF[q][1]; }
      for (int j = 0; j < 4; j++) RD(li[q].p + 0x154 + 4 * j) = (DWORD)kB[q][j];
      RF(li[q].p + 0x190) = q == 1 ? 250.0f : 300.0f; RF(li[q].p + 0x198) = 400.0f;   // a: origin stays (the G-661 miss), b: origin leaves
    }
    const int savedTt = g_ttActive; g_ttActive = 0; char ln[640];
    const int nw = LotAudit(li, 4, w, -256, 0, li[3].p, ln, sizeof ln);
    Chk(nw == 2 && strstr(ln, "leaving 2 (window), 0 (R-9 cells, R-8 off), origin test misses 1, int bounds inside the corner box 1/2; world lot listed, not in the strip")
        && strstr(ln, "0x00000000000000A0 int [250 390 320 420] corner box [250 390 320 420]") && strstr(ln, "corner box [252 390 318 420]") && !strstr(ln, "0x00000000000000A2"),
        "I-058-5: audit line counts the leaving lots, the int bounds inside the corner box (1/2) and shows the first examples");
    Chk(LotAudit(li, 3, w, 0, -256, 0, ln, sizeof ln) == 0 && strstr(ln, "leaving 0 (window)") && strstr(ln, "world lot not listed; first 3: none"), "I-058-5: audit line with no leaving lot");
    g_ttActive = savedTt;
    for (int q = 0; q < 4; q++) _aligned_free(lb[q]);
  }
  ResetRun(); _aligned_free(l); g_preR9Own = savedOwn; g_stripBuild = savedSb;
}
#define A(p) ((DWORD)(DWORD_PTR)(p))

static bool FakeIsTs3n(DWORD a) { return a >= 0x10000000 && a < 0x10100000; }
// 1 exact; 2 a ts3native detour (E9 at the entry into ts3native, the bytes after the jmp unchanged); 0 neither
static int SiteOk(const BYTE* live, DWORD liveAddr, const BYTE* want, int n, bool (*isTs3n)(DWORD)) {
  if (!memcmp(live, want, n)) return 1;
  if (n < 5 || live[0] != 0xE9 || memcmp(live + 5, want + 5, n - 5)) return 0;
  DWORD t = liveAddr + 5 + *(const LONG*)(live + 1);
  return isTs3n && isTs3n(t) ? 2 : 0;
}
static void SelfCheckDrive(const Item* objItems, int nObj, const Win& w);
static bool SameItems(const Item* a, const Item* b, int n) {
  for (int i = 0; i < n; i++) if (a[i].p != b[i].p || a[i].a != b[i].a || a[i].id != b[i].id || a[i].holder != b[i].holder) return false;
  return true;
}
// gate cost (docs/022 §8.8.18): one walk per list, the parallel snapshot and verify equal to the serial ones, and the
// inverse-shift study's exactness rule
static void SelfCheckGate(DWORD svc, const Item* objItems, int nObj, const Item* shItems, int nSh, const Win& w) {
  int nonRoot = 0, cap = nObj + 8; Item* b = NULL; g_walks = 0;
  auto objs = [&](Item* o, int c) { return EnumObjects(svc, 1, o, c, &nonRoot); };
  int n = Walk(objs, &b, &cap, kWalkMax);
  Chk(n == nObj && g_walks == 1 && SameItems(b, objItems, nObj), "gate: one walk lists the objects as the count and fill did");
  free(b); b = NULL; cap = 16; g_walks = 0;
  n = Walk(objs, &b, &cap, kWalkMax);
  Chk(nObj > 32 && n == nObj && g_walks > 1 && cap >= nObj && SameItems(b, objItems, nObj), "gate: a buffer too small grows and the list is walked again whole");
  free(b); b = NULL; cap = 16;
  Chk(Walk(objs, &b, &cap, 32) == -3 && cap == 32, "gate: at maxCap an overflow stands (-3)");
  free(b); b = NULL; cap = nSh;
  Chk(Walk([&](Item* o, int c) { return EnumShapes(shItems[0].a, o, c); }, &b, &cap, kWalkMax) == nSh && SameItems(b, shItems, nSh), "gate: one walk lists the shapes");
  free(b);

  // parallel snapshot and verify equal the serial ones (one-way wants included)
  const int sOff = g_offload, sMin = g_parMin; const LONG ps0 = g_parSnap, pv0 = g_parVerify, pr0 = g_parRedo;
  Snap* const snap0 = g_snap; const int cap0 = g_capSnap;   // the caller's snapshot, back at the end
  g_capSnap = 2 * (nObj + nSh) + 16; g_snap = (Snap*)calloc(g_capSnap, sizeof(Snap)); Snap* ser = (Snap*)calloc(g_capSnap, sizeof(Snap));
  for (int ow = 1; ow >= 0 && g_snap && ser; ow--) {
    ResetRun(); g_r.oneWay = ow; g_r.win[0] = w; g_r.d[0][0] = 32; g_r.d[0][1] = 0;
    g_offload = 0; SnapTake(objItems, nObj, -1); SnapTake(shItems, nSh, -1); const int nSer = g_nSnap; memcpy(ser, g_snap, (size_t)nSer * sizeof(Snap));
    g_nSnap = 0; g_offload = 4; g_parMin = 1;
    const bool ok = SnapTakePar(objItems, nObj, -1) == 0 && SnapTakePar(shItems, nSh, -1) == 0;
    bool same = ok && g_nSnap == nSer && nSer > 0;
    for (int i = 0; same && i < nSer; i++) { const Snap &x = g_snap[i], &y = ser[i]; same = x.addr == y.addr && x.old == y.old && x.want == y.want && x.id == y.id && x.holder == y.holder && x.isInt == y.isInt && x.off == y.off; }
    Chk(same && g_parSnap == ps0 + 2 * (2 - ow), ow ? "offload: parallel snapshot equals serial (one-way wants)" : "offload: parallel snapshot equals serial");
  }
  const int mask = (1 << H_OBJ) | (1 << H_SHAPE);
  int s1 = 0, s2 = 0, m2 = Verify(mask, &s2), m1 = VerifyPar(mask, &s1);
  Chk(m1 == 0 && m2 == 0 && s1 == s2 && s1 == g_nSnap && g_parVerify == pv0 + 1, "offload: parallel verify equals serial (no mismatch)");
  const DWORD addr = (DWORD)shItems[5].p + 0x10, keep = RD(addr); RD(addr) = keep ^ 1;
  const int mis0 = g_mis; m1 = VerifyPar(mask, &s1); m2 = Verify(mask, &s2);
  Chk(m1 == 1 && m2 == 1 && s1 == s2 && g_parRedo == pr0 + 1 && g_mis == mis0 + 2, "offload: a mismatch is counted serially again (same lines, same count)");
  RD(addr) = keep;
  free(ser); free(g_snap); g_snap = snap0; g_capSnap = cap0; ResetRun();
  g_offload = sOff; g_parMin = sMin;

  // inverse shift: x + d - d == x exactly when the add was exact (Exact, the precheck's rule); a 256 m step is not exact
  // for every x in [0, 2048): the step grows the binade of a value under 256 or one that crosses 2048
  const float u13 = 1.0f / 8192.0f, u17 = 1.0f / 131072.0f;   // one ulp in [1024, 2048) and in [64, 128)
  const float a = 1062.0f + u13; volatile float ab = a + 256.0f; volatile float back = ab - 256.0f;
  Chk(Exact(a, 256.0f) && Bits(back) == Bits(a), "inverse: odd ulp in [1024, 2048) + 256 under 2048 comes back bit-exact");
  Chk(!Exact(1900.0f + u13, 256.0f), "inverse: an odd ulp that crosses 2048 is lost (not undone by the inverse shift)");
  Chk(Exact(1900.0f + 2 * u13, 256.0f), "inverse: an even ulp that crosses 2048 comes back");
  Chk(!Exact(100.0f + u17, 256.0f), "inverse: a value under 256 shifted by 256 loses its low bits");
  int bad = 0; for (int i = 0; i < 4096; i++) { const float x = 1024.0f + (float)i * 0.1875f + u13 * (float)(i & 7); if (x + 256.0f < 2048.0f && !Exact(x, 256.0f)) bad++; }
  Chk(bad == 0, "inverse: every sampled value of [1024, 1792) + 256 is exact");
}
// §8.8.34 self-checks on fake memory: body kinds, pond buffer shift / overflow / rollback, sticker angle
static int g_fakePondCalls, g_fakePondDx, g_fakePondDz;
static int FakePondFix(DWORD, int dx, int dz) { g_fakePondCalls++; g_fakePondDx += dx; g_fakePondDz += dz; return 1; }
static void Chk(bool ok, const char* what);
static void KnownCasesCheck() {
  // bodies: the five position-free kinds accepted unshifted, rail and stairs listed, only an unknown vtable counted
  { static DWORD lm[0x20], ag[9][0x20], body[9][0x48];
    static const DWORD vts[9] = { 0x01027294, 0x010274DC, 0x010273D0, 0x010275D4, 0x0102770C, kVtRail, kVtStairs, 0x01234560, 0 };
    memset(lm, 0, sizeof lm); memset(ag, 0, sizeof ag); memset(body, 0, sizeof body);
    const DWORD head = (DWORD)(DWORD_PTR)lm + 0x40;
    for (int i = 0; i < 8; i++) { body[i][0] = vts[i]; ag[i][0x10 / 4] = 1; ag[i][0x30 / 4] = (DWORD)(DWORD_PTR)body[i]; ag[i][0x40 / 4] = i < 7 ? (DWORD)(DWORD_PTR)ag[i + 1] + 0x40 : head; }
    lm[0x40 / 4] = (DWORD)(DWORD_PTR)ag[0] + 0x40;
    Item it[8]; int other = -1; const int n = EnumBodies((DWORD)(DWORD_PTR)lm, it, 8, &other);
    Chk(n == 2 && other == 1 && it[0].a == 0 && it[1].a == 1, "known cases: six body kinds accepted (rail, stairs listed), only the unknown vtable counted"); }
  // pond surface buffer: shift, int16 overflow refused with nothing written, the reverse step restores the bits
  { BYTE v[36], v0[36]; for (int i = 0; i < 36; i++) v[i] = (BYTE)(i * 7 + 1);
    *(short*)(v + 0) = 1000; *(short*)(v + 4) = 2000; *(short*)(v + 12) = -500; *(short*)(v + 16) = 30000; *(short*)(v + 24) = 0; *(short*)(v + 28) = 4;
    memcpy(v0, v, 36);
    Chk(PondBufShift(v, 3, 32, -64) == 3 && *(short*)(v + 0) == 1128 && *(short*)(v + 4) == 1744 && *(short*)(v + 16) == 29744 && *(short*)(v + 2) == *(short*)(v0 + 2) && !memcmp(v + 6, v0 + 6, 6),
        "known cases: pond buffer x / z moved by 4 * step, other bytes untouched");
    BYTE v1[36]; memcpy(v1, v, 36);
    Chk(PondBufShift(v, 3, 0, 1024) == -1 && !memcmp(v, v1, 36), "known cases: pond buffer int16 overflow refused, nothing written");
    Chk(PondBufShift(v, 3, -32, 64) == 3 && !memcmp(v, v0, 36), "known cases: pond buffer rollback (reverse step) restores every byte");
    static DWORD pd[0x240]; memset(pd, 0, sizeof pd); pd[0x21C / 4] = 100; pd[0x220 / 4] = 100; pd[0x224 / 4] = 200; pd[0x228 / 4] = 200;
    Chk(PondRangeOk((DWORD)(DWORD_PTR)pd, 2048, 2048) && !PondRangeOk((DWORD)(DWORD_PTR)pd, 8000, 0), "known cases: pond range precheck (safety net)");
    int (*pf)(DWORD, int, int) = g_pondFix; g_pondFix = FakePondFix; g_fakePondCalls = g_fakePondDx = g_fakePondDz = 0; g_r.nPondNet = 0;
    PondMoved((DWORD)(DWORD_PTR)pd, 64, -32); PondMoved((DWORD)(DWORD_PTR)pd, 0, 0); PondMoved((DWORD)(DWORD_PTR)pd, -64, 32);
    Chk(g_fakePondCalls == 2 && g_r.nPondNet == 1 && !g_r.pondNet[0].dx && !g_r.pondNet[0].dz, "known cases: pond follow-up per move, net step 0 after a round trip, none for a zero step");
    g_r.nPondNet = 0; g_pondFix = pf; }
  // road sticker: +0x30 / +0x34 move, the angle +0x40 and padding +0x44 do not (also with InferredSlots=1)
  { static float st[0x28]; memset(st, 0, sizeof st); st[0x30 / 4] = 100.0f; st[0x34 / 4] = 200.0f; st[0x40 / 4] = 0.5f; st[0x44 / 4] = 7.0f;
    const int inf = g_inferred; g_inferred = 1; void (*ef)(DWORD) = g_elemFix; g_elemFix = NULL;
    Item it; memset(&it, 0, sizeof it); it.p = (DWORD)(DWORD_PTR)st; it.a = 2; it.holder = H_ROAD;
    SlotRef sr[kMaxSlots]; const int ns = Slots(it, sr);
    Win w = { 0.0f, 1000.0f, 0.0f, 1000.0f };
    Chk(ns == 2 && Apply(it, w, 32.0f, -64.0f) == 1 && st[0x30 / 4] == 132.0f && st[0x34 / 4] == 136.0f && st[0x40 / 4] == 0.5f && st[0x44 / 4] == 7.0f,
        "known cases: sticker position moved, rotation angle +0x40 untouched");
    g_inferred = inf; g_elemFix = ef; }
}
static void SelfCheckP2(Item* objItems, int nObj, Item* shItems, int nSh, Item* lItems, int nLot, int nCam, DWORD R, DWORD* tab, DWORD* idx, DWORD wm, const Win& w, BYTE* ctl);
static long g_fakeInits, g_fakeClears; static DWORD g_fakeW;
static void FakeClosedInit(DWORD W) { g_fakeInits++; g_fakeW = W; }
static void FakeFpClear(DWORD W) { g_fakeClears++; g_fakeW = W; }
static int FakeLockFail(DWORD) { return -2; }
static void ResetRun() { memset(&g_r, 0, sizeof g_r); g_r.lastAtomic = -1; g_nSnap = 0; g_mis = 0; }

static bool SelfCheck() {
  g_checks = g_fails = 0; g_firstFail = NULL;
  double (*now0)() = g_now; void (*ri)(DWORD, DWORD) = g_reinsert; void (*lm)(DWORD, const float*) = g_lotMoved;
  int (*le)(DWORD) = g_lockEnter; void (*ll)(DWORD) = g_lockLeave; void (*bl)() = g_beforeL; void (*al)() = g_afterL;
  g_beforeL = NULL; g_afterL = NULL;
  g_now = FakeNow; g_reinsert = FakeReinsert; g_lotMoved = FakeLotMoved; g_lockEnter = FakeLock; g_lockLeave = FakeUnlock;
  int savedVerbose = g_verbose; g_verbose = 0; g_quiet = 1;
  int savedInferred = g_inferred; g_inferred = 1;   // the fakes carry the inferred slots too
  // the live ini (StripPack, StripProve) is read before the self-check; the checks expect neither (G-683: an ini with both failed r9 gate / r9 unmapped)
  wchar_t savedPack[MAX_PATH]; wcscpy(savedPack, g_r9Pack); const int savedProven = g_r9Proven; g_r9Pack[0] = 0; g_r9Proven = 0;
  // [Rebase] SplitRender is read before the self-check too; the P2 checks drive Slice serially and expect its bridge
  // recompute after O, which SplitRender=1 skips (the split driver runs T after O): every split job SKIPped rebase (12-04)
  const int savedSplit = g_split; g_split = 0;

  // exactness (§8.1)
  Chk(Exact(4100.5f, 2048.0f), "exact: top binade +2048");
  Chk(Exact(1000.25f, 32.0f), "exact: same binade");
  Chk(!Exact(2047.9998779296875f, 32.0f), "inexact: odd last bit across 2048");
  Chk(Exact(2047.999755859375f, 32.0f), "exact: even last bit across 2048");
  Chk(!Exact(-0.0f, 32.0f), "inexact: -0 does not come back");
  Chk(Bits(Sh(-0.0f, 0.0f)) == 0x80000000u, "step 0 keeps -0");
  Chk(Exact(5000.0f, -2048.0f) && Exact(7000.123f, -2048.0f), "exact: down-shifts in the top binade");
  Win w = { 0, 2048, 0, 2048 };
  Chk(In(w, 0, 0) && !In(w, 2048, 5) && !In(w, -20000, -20000) && !In(w, Flt(0x7F800000), 3), "window: half open, markers out");

  // rotation: known mapping, round trip
  { DWORD t[12], tmp[12]; for (int i = 0; i < 12; i++) t[i] = 100 + i;
    Rotate(t, tmp, 4, 3, 1, 0); Chk(t[1] == 100 && t[0] == 103 && t[5] == 104, "rotate: x by 1");
    Rotate(t, tmp, 4, 3, -1, 0); bool ok = true; for (int i = 0; i < 12; i++) ok &= t[i] == (DWORD)(100 + i); Chk(ok, "rotate: back");
    Rotate(t, tmp, 4, 3, 2, -1); Rotate(t, tmp, 4, 3, -2, 1); ok = true; for (int i = 0; i < 12; i++) ok &= t[i] == (DWORD)(100 + i); Chk(ok, "rotate: x 2, z -1 and back");
    Rotate(t, tmp, 4, 3, 4, 3); ok = true; for (int i = 0; i < 12; i++) ok &= t[i] == (DWORD)(100 + i); Chk(ok, "rotate: full turn"); }

  // command and step rules
  { int dx = 9, dz = 9; const char* why;
    Chk(ParseRebase("rebase 32 -64", &dx, &dz) && dx == 32 && dz == -64, "command: rebase 32 -64");
    Chk(!ParseRebase("rebase 32", &dx, &dz) && !ParseRebase("rebsae 1 2", &dx, &dz), "command: junk refused");
    Chk(CheckStep(0, 0, &why) && CheckStep(2048, 0, &why) && !CheckStep(16, 0, &why) && !strcmp(why, "step-not-chunk") && !CheckStep(8192, 0, &why), "step rules"); }

  // fake object service: 0x409 buckets, objects chained; bit 0x1 transform at popcount index 0, bit 0x4 another
  const int NO = 600;
  BYTE* svc = Z(0x1040); BYTE* objs = Z((size_t)NO * 0x60); BYTE* comps = Z((size_t)NO * 0x40);
  for (int i = 0; i < NO; i++) {
    BYTE* o = objs + i * 0x60; BYTE* c = comps + i * 0x40;
    *(DWORD*)(o + 8) = 1000 + i; *(DWORD*)(o + 0xC) = 7;
    DWORD mask = (i % 5 == 0) ? 0x4 : 0x5;               // every 5th object has no transform
    *(DWORD*)(o + 0x2C) = mask;
    *(DWORD*)(o + 0x34) = A(c);                             // bit 1 -> index 0
    *(DWORD*)(c + 0x30) = (i % 7 == 0) ? A(comps) : 0;     // every 7th is a child
    float x = 64.0f + (float)(i * 3) + 0.125f, z = 1500.5f - (float)i;
    if (i == 11) x = -20000.0f;                             // out of world: outside the window
    *(float*)(c + 0x20) = x; *(float*)(c + 0x28) = z;
    DWORD b = (1000 + i) % 0x409;                           // insert at the bucket head
    *(DWORD*)(o + 0x10) = *(DWORD*)(svc + 0x10 + 4 * b); *(DWORD*)(svc + 0x10 + 4 * b) = A(o);
  }
  int nonRoot = 0, expRoots = 0;
  for (int i = 0; i < NO; i++) if (i % 5 && i % 7) expRoots++;
  int nObj = EnumObjects(A(svc), 1, NULL, 0, &nonRoot);
  Chk(nObj == expRoots, "objects: roots counted");
  Item* objItems = (Item*)calloc(nObj + 1, sizeof(Item));
  Chk(EnumObjects(A(svc), 1, objItems, nObj, &nonRoot) == nObj && objItems[0].holder == H_OBJ, "objects: listed");
  Chk(EnumObjects(A(svc), 3, NULL, 0, &nonRoot) == -1, "objects: bit must be one bit");

  // fake realm with shapes
  const int NS = 300;
  BYTE* realm = Z(0x20); BYTE* shapes = Z((size_t)NS * 0x50); DWORD* vec = (DWORD*)Z((size_t)NS * 4);
  int linked = 0;
  for (int i = 0; i < NS; i++) {
    BYTE* s = shapes + i * 0x50; *(float*)(s + 0x10) = 100.0f + i; *(float*)(s + 0x18) = 200.0f + (float)i * 0.5f; vec[i] = A(s);
    if (i % 9) { *(DWORD*)(s + 0x48) = 0x1000 + i; linked++; }    // every 9th shape is not in the tree: no reinsert
  }
  *(DWORD*)(realm + 8) = A(vec); *(DWORD*)(realm + 0xC) = A(vec) + NS * 4;
  int nSh = EnumShapes(A(realm), NULL, 0);
  Item* shItems = (Item*)calloc(nSh + 1, sizeof(Item)); EnumShapes(A(realm), shItems, nSh);
  Chk(nSh == NS && shItems[3].a == A(realm), "shapes: listed with their realm");

  // fake world manager with two lots and a group node; fake camera glue with a shared controller
  const DWORD kVtLot = 0x01065268, kVtCam = 0x01045CF8;
  BYTE* wm = Z(0x400); BYTE* lots = Z(3 * 0x400); DWORD* lotVec = (DWORD*)Z(12);
  for (int i = 0; i < 3; i++) {
    BYTE* l = lots + i * 0x400; *(DWORD*)l = i == 2 ? 0x1234 : kVtLot; *(DWORD*)(l + 0x48) = 50 + i;
    *(float*)(l + 0x190) = 300.0f + 100 * i; *(float*)(l + 0x198) = 400.0f;
    for (int c = 0; c < 4; c++) { *(float*)(l + 0x134 + 8 * c) = 290.0f + 100 * i + c; *(float*)(l + 0x138 + 8 * c) = 390.0f + c; }
    *(int*)(l + 0x154) = 290 + 100 * i; *(int*)(l + 0x158) = 390; *(int*)(l + 0x15C) = 320 + 100 * i; *(int*)(l + 0x160) = 420;
    *(float*)(l + 0x1E0) = *(float*)(l + 0x190); *(float*)(l + 0x1E8) = 400.0f;
    lotVec[i] = A(l);
  }
  *(DWORD*)(wm + 0x9C) = A(lotVec); *(DWORD*)(wm + 0xA0) = A(lotVec) + 12;
  int other = 0, nLot = EnumLots(A(wm), kVtLot, NULL, 0, &other);
  Chk(nLot == 2 && other == 1, "lots: group node skipped");
  Chk(AtlasLotTreeCheck(), "lots: found under layer nodes of the world tree (worldlots.h, EA walk 0xC66700)");
  { BYTE* lay = Z(0xB8); DWORD* kids = (DWORD*)Z(4); DWORD* top = (DWORD*)Z(8); BYTE* wm2 = Z(0x100);
    *(DWORD*)lay = 0x010641B0; kids[0] = lotVec[1]; *(DWORD*)(lay + 0xA0) = A(kids); *(DWORD*)(lay + 0xA4) = A(kids) + 4;
    top[0] = A(lay); top[1] = lotVec[0]; *(DWORD*)(wm2 + 0x9C) = A(top); *(DWORD*)(wm2 + 0xA0) = A(top) + 8;
    int o2 = 0; Item it[2] = {}; const int n2 = EnumLots(A(wm2), kVtLot, it, 2, &o2);
    Chk(n2 == 2 && o2 == 0 && it[0].id == 51 && it[1].id == 50, "lots: a lot under a layer node listed (Sunset Valley shape)"); }
  BYTE* camSvc = Z(0x20); BYTE* glue = Z(0x100); BYTE* ctl = Z(0x9F0);
  *(DWORD*)ctl = kVtCam; *(DWORD*)(camSvc + 0x14) = A(glue);
  *(DWORD*)(glue + 0x94) = A(ctl); *(DWORD*)(glue + 0xB0) = A(ctl);        // main and edit share one: listed once
  for (int j = 0; j < kCamN; j++) { *(float*)(ctl + kCamSlots[j]) = 700.0f + j; *(float*)(ctl + kCamSlots[j] + 8) = 800.0f; }
  *(float*)(ctl + 0x840) = 0.0f; *(float*)(ctl + 0x848) = 0.0f;           // a bounds minimum at the window corner
  int nCam = EnumCams(A(camSvc), kVtCam, NULL, 0);
  Chk(nCam == kCamN, "camera: shared controller listed once");
  Item* lItems = (Item*)calloc(nLot + nCam + 1, sizeof(Item));
  EnumLots(A(wm), kVtLot, lItems, nLot, &other); EnumCams(A(camSvc), kVtCam, lItems + nLot, nCam);

  // fake routing graph 64 x 64 with an index vector
  BYTE* R = Z(0x40); DWORD* tab = (DWORD*)Z(64 * 64 * 4); DWORD* idx = (DWORD*)Z(64 * 64 * 4);
  for (int c = 0; c < 64 * 64; c++) { tab[c] = c * 7 + 1; idx[c] = c * 3; }
  *(int*)R = 64; *(int*)(R + 4) = 64; *(DWORD*)(R + 8) = A(tab); *(DWORD*)(R + 0x18) = A(idx); *(DWORD*)(R + 0x1C) = A(idx) + 64 * 64 * 4;

  g_capSnap = (nObj + nSh + nLot + nCam) * kMaxSlots; g_snap = (Snap*)calloc(g_capSnap, sizeof(Snap));
  // run the whole engine with several budgets: identity and round trips must end bit-identical
  static const double kBudgets[] = { 0.0, 0.05, 0.3, 8.0 };
  static const int kSteps[][2] = { { 0, 0 }, { 32, 0 }, { 0, -64 }, { 96, 32 } };
  for (int si = 0; si < 4; si++) for (int bi = 0; bi < 4; bi++) {
    ResetRun();
    RunState& r = g_r;
    float dx = (float)kSteps[si][0], dz = (float)kSteps[si][1];
    r.nDirs = (dx || dz) ? 2 : 1;
    r.win[0] = w; r.d[0][0] = dx; r.d[0][1] = dz; r.win[1] = Moved(w, dx, dz); r.d[1][0] = -dx; r.d[1][1] = -dz;
    r.items[PS_O] = objItems; r.n[PS_O] = nObj; r.items[PS_P] = shItems; r.n[PS_P] = nSh; r.items[PS_L] = lItems; r.n[PS_L] = nLot + nCam;
    r.rt.R = A(R); r.rt.w = r.rt.h = 64; r.rt.idxN = 64 * 64; r.rt.tmp = (DWORD*)malloc(64 * 64 * 4);
    r.rt.tabCopy = (DWORD*)malloc(64 * 64 * 4); r.rt.idxCopy = (DWORD*)malloc(64 * 64 * 4);
    memcpy(r.rt.tabCopy, tab, 64 * 64 * 4); memcpy(r.rt.idxCopy, idx, 64 * 64 * 4);
    r.wm = A(wm); *(BYTE*)(wm + 0x1CC) = 0;
    SnapTake(objItems, nObj, -1); SnapTake(shItems, nSh, -1); SnapTake(lItems, nLot + nCam, -1);
    Pre pr; memset(&pr, 0, sizeof pr);
    Precheck(objItems, nObj, w, dx, dz, -1, &pr); Precheck(shItems, nSh, w, dx, dz, -1, &pr); Precheck(lItems, nLot + nCam, w, dx, dz, -1, &pr);
    char what[96]; _snprintf(what, sizeof what, "precheck clean, step (%g, %g)", dx, dz); what[95] = 0;
    Chk(pr.inexact == 0 && pr.caught == 0 && pr.outside == 1, what);
    g_fakeReinserts = g_fakeLotMoves = g_fakeLocks = 0;
    int guard = 0, slices = 0, midChecked = 0;
    while (!Slice(kBudgets[bi]) && ++guard < 100000) {
      slices++;
      // after the forward direction the objects in the window have moved by exactly the step
      if (!midChecked && r.nDirs == 2 && r.dir == 1) {
        midChecked = 1;
        const Item& o = objItems[1]; const Snap* s0 = NULL;
        for (int i = 0; i < g_nSnap && !s0; i++) if (g_snap[i].addr == o.p + 0x20) s0 = &g_snap[i];
        Chk(s0 && RF(o.p + 0x20) == Flt(s0->old) + dx, "mid-run: object moved by the step");
      }
    }
    slices++;
    _snprintf(what, sizeof what, "engine finishes, step (%g, %g), budget %g", dx, dz, kBudgets[bi]); what[95] = 0;
    Chk(guard < 100000 && r.dir == r.nDirs, what);
    int vs = 0; int mis = Verify((1 << H_OBJ) | (1 << H_SHAPE) | (1 << H_LOT) | (1 << H_CAM) | 0x100, &vs);
    _snprintf(what, sizeof what, "bit-identical after the run, step (%g, %g), budget %g (%d mismatches)", dx, dz, kBudgets[bi], mis); what[95] = 0;
    Chk(mis == 0 && vs > 0, what);
    int shiftedObj = r.st[0][PS_O].shifted;
    Chk(shiftedObj == nObj - 1, "every root object in the window visited once, the out-of-world one left");
    Chk(r.st[0][PS_O].items == nObj && (r.nDirs == 1 || r.st[1][PS_O].items == nObj), "cursor visits each item once per direction");
    Chk(g_fakeReinserts == linked * r.nDirs && g_fakeLotMoves == nLot * r.nDirs && g_fakeLocks == 0, "EA follow-ups once per shifted item in the tree, lock balanced");
    Chk(r.st[0][PS_L].slices == 1 && r.st[0][PS_RT].slices == 1, "atomic groups never split");
    Chk(r.wrote == 1 && !r.abortWhy, "first write flagged, no abort");
    Chk(*(BYTE*)(wm + 0x1CC) == 1, "lot index marked dirty");
    if (bi == 0) Chk(slices == 1, "budget 0: one slice");
    if (bi == 1 && r.nDirs == 2) Chk(slices > 4, "thin budget: several slices");
    free(r.rt.tmp); free(r.rt.tabCopy); free(r.rt.idxCopy);
  }
  // precheck refusals: an inexact value and an item caught on the way back
  { ResetRun();
    float keep = *(float*)(comps + 1 * 0x40 + 0x20);
    *(float*)(comps + 1 * 0x40 + 0x20) = 2047.9998779296875f;
    Pre pr; memset(&pr, 0, sizeof pr); Precheck(objItems, nObj, w, 32, 0, H_OBJ, &pr);
    Chk(pr.inexact == 1 && pr.first != NULL, "precheck: inexact value found");
    *(float*)(comps + 1 * 0x40 + 0x20) = keep;
    memset(&pr, 0, sizeof pr); Win small = { 0, 1024, 0, 2048 }; Precheck(objItems, nObj, small, 32, 0, H_OBJ, &pr);
    Chk(pr.caught > 0, "precheck: unshifted item in the way-back window found"); }
  // a routing lock timeout stops the run at Rt; the rollback writes every value back, tables included
  { ResetRun(); RunState& r = g_r;
    r.nDirs = 2; r.win[0] = w; r.d[0][0] = 32; r.win[1] = Moved(w, 32, 0); r.d[1][0] = -32;
    r.items[PS_O] = objItems; r.n[PS_O] = nObj; r.items[PS_P] = shItems; r.n[PS_P] = nSh; r.items[PS_L] = lItems; r.n[PS_L] = nLot + nCam;
    r.rt.R = A(R); r.rt.w = r.rt.h = 64; r.rt.idxN = 64 * 64; r.rt.tmp = (DWORD*)malloc(64 * 64 * 4);
    r.rt.tabCopy = (DWORD*)malloc(64 * 64 * 4); r.rt.idxCopy = (DWORD*)malloc(64 * 64 * 4);
    memcpy(r.rt.tabCopy, tab, 64 * 64 * 4); memcpy(r.rt.idxCopy, idx, 64 * 64 * 4); r.wm = A(wm);
    SnapTake(objItems, nObj, -1); SnapTake(shItems, nSh, -1); SnapTake(lItems, nLot + nCam, -1);
    g_fakeLockFail = 1; int guard = 0;
    while (!Slice(0.05) && !r.abortWhy && ++guard < 10000) {}
    Chk(r.abortWhy && !strcmp(r.abortWhy, "routing-lock-timeout") && r.st[0][PS_O].shifted > 0, "lock timeout: run stops at Rt after O moved");
    g_fakeLockFail = 0;
    tab[5] ^= 0x55; idx[7] ^= 0x55;  // as if the tables had moved
    Chk(RollbackBody() == 1, "rollback: done");
    int vs = 0; Chk(Verify((1 << H_OBJ) | (1 << H_SHAPE) | (1 << H_LOT) | (1 << H_CAM) | 0x100, &vs) == 0 && vs > 0, "rollback: every slot and both tables back");
    g_fakeLockFail = 1; Chk(RollbackBody() == 0, "rollback: lock timeout reported"); g_fakeLockFail = 0;
    free(r.rt.tmp); free(r.rt.tabCopy); free(r.rt.idxCopy); }
  // shape check: exact, a ts3native detour with the rest intact, a detour into another module, a changed tail
  { static const BYTE want[9] = { 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C, 0x57, 0x8B, 0xF1 };
    BYTE live[9]; memcpy(live, want, 9);
    Chk(SiteOk(live, 0x6819B0, want, 9, FakeIsTs3n) == 1, "site: exact");
    live[0] = 0xE9; *(LONG*)(live + 1) = (LONG)(0x10001000 - (0x6819B0 + 5));
    Chk(SiteOk(live, 0x6819B0, want, 9, FakeIsTs3n) == 2, "site: ts3native detour accepted");
    *(LONG*)(live + 1) = (LONG)(0x20001000 - (0x6819B0 + 5));
    Chk(SiteOk(live, 0x6819B0, want, 9, FakeIsTs3n) == 0, "site: detour into another module refused");
    *(LONG*)(live + 1) = (LONG)(0x10001000 - (0x6819B0 + 5)); live[7] = 0x90;
    Chk(SiteOk(live, 0x6819B0, want, 9, FakeIsTs3n) == 0, "site: detour with a changed tail refused"); }
  // FindClosest cache: 10 blocks as 0x652C50 leaves them plus a node without a block; every block re-keyed and emptied
  { BYTE* W = Z(0x198); BYTE* nodes = Z(11 * 12); BYTE* blk = Z(10 * 0x48); BYTE* cand = Z(10 * 64);
    DWORD F = A(W) + 0xE0, prev = F;
    for (int i = 0; i < 11; i++) {
      BYTE* n = nodes + i * 12; RD(prev) = A(n); RD(A(n) + 4) = prev; prev = A(n);
      if (i == 4) continue;                                    // node without a block: skipped
      int j = i < 4 ? i : i - 1; BYTE* b = blk + j * 0x48;
      RD(A(n) + 8) = A(b); RD(A(b) + 0x28) = 100 + j; RD(A(b) + 0x30) = A(cand + j * 64); RD(A(b) + 0x34) = A(cand + j * 64) + 64;
    }
    RD(prev) = F; RD(F + 4) = prev;
    Chk(FcInvalidate(A(W)) == 10, "FindClosest: ten blocks marked");
    bool all = true;
    for (int j = 0; j < 10; j++) { BYTE* b = blk + j * 0x48; all = all && RD(A(b) + 0x28) == 0x7FFFFFFF && RD(A(b) + 0x34) == RD(A(b) + 0x30) && RD(A(b) + 0x30) == A(cand + j * 64); }
    Chk(all, "FindClosest: keys out of reach, candidates empty, buffers kept");
    Chk(FcInvalidate(0) == 0, "FindClosest: no W, nothing done");
    RD(A(nodes) + 10 * 12) = A(nodes);                        // last node loops back to the first: never closes
    Chk(FcInvalidate(A(W)) == -1, "FindClosest: open list refused at the cap");
    RD(A(nodes) + 10 * 12) = F;
    // G-519 fakes: count the closed-list init and the footprint clear, remember the W they got
    void (*ci)(DWORD) = g_closedInit; void (*fc)(DWORD) = g_fpClear;
    g_closedInit = FakeClosedInit; g_fpClear = FakeFpClear; g_fakeInits = g_fakeClears = 0; g_fakeW = 0;
    long rc0 = g_redoCalls, rs0 = g_redoSkips;
    Chk(RouteRedo(0, A(R), "test") == 0 && g_fakeInits == 0 && g_redoSkips == rs0 + 1, "G-519: no W, nothing redone");
    RD(A(W) + 0x10) = A(R) + 4;
    Chk(RouteRedo(A(W), A(R), "test") == 0 && g_fakeInits == 0 && g_fakeClears == 0, "G-519: W holding another R is left alone");
    RD(A(W) + 0x10) = A(R);
    Chk(RouteRedo(A(W), A(R), "test") == 1 && g_fakeInits == 1 && g_fakeClears == 1 && g_fakeW == A(W), "G-519: closed list and footprint hash redone once");
    // through the Rt pass: one round trip on the fake graph redoes twice (forward, back), FindClosest marks only with its switch
    ResetRun(); RunState& r = g_r;
    r.nDirs = 2; r.win[0] = w; r.d[0][0] = 32; r.win[1] = Moved(w, 32, 0); r.d[1][0] = -32;
    r.rt.R = A(R); r.rt.w = r.rt.h = 64; r.rt.idxN = 64 * 64; r.rt.tmp = (DWORD*)malloc(64 * 64 * 4); r.rt.W = A(W);
    long c0 = g_fcCalls; int sw = g_fcReset; g_fakeInits = g_fakeClears = 0;
    g_fcReset = 0; Chk(RouteApply(r, 32, 0) == 1 && g_fcCalls == c0 && g_fakeInits == 1 && g_fakeClears == 1, "Rt pass: switch off leaves the cache, G-519 redo runs");
    RD(A(blk) + 0x28) = 7; g_fcReset = 1;
    Chk(RouteApply(r, -32, 0) == 1 && g_fcCalls == c0 + 1 && RD(A(blk) + 0x28) == 0x7FFFFFFF && g_fakeInits == 2, "Rt pass: switch on marks under the lock, G-519 redo again");
    bool lockOk = true; { int (*lk)(DWORD) = g_lockEnter; g_lockEnter = FakeLockFail; lockOk = RouteApply(r, 32, 0) == 0 && g_fakeInits == 2; g_lockEnter = lk; }
    Chk(lockOk, "Rt pass: lock not taken, nothing rotated, nothing redone");
    g_fcReset = sw; g_fcCalls = c0; g_fcBlocks = 0; g_redoCalls = rc0; g_redoSkips = rs0;
    g_closedInit = ci; g_fpClear = fc;
    free(r.rt.tmp); ResetRun();
    // the swap with empty as EA's W reset writes it; the frees get the old buckets and count
    RD(A(W) + 0xC4) = 0x1234; RD(A(W) + 0xC8) = 37; RD(A(W) + 0xCC) = 12; RD(A(W) + 0xD0) = 5; RD(A(W) + 0xD4) = 6; RD(A(W) + 0xD8) = 77;
    DWORD ob = 0, on = 0; FpSwap(A(W), 0x114C900, 0x3F800000, 0x40000000, &ob, &on);
    Chk(ob == 0x1234 && on == 37 && RD(A(W) + 0xC4) == 0x114C900 && RD(A(W) + 0xC8) == 1 && RD(A(W) + 0xCC) == 0
        && RD(A(W) + 0xD0) == 0x3F800000 && RD(A(W) + 0xD4) == 0x40000000 && RD(A(W) + 0xD8) == 0, "G-519: W+0xC0 swapped with EA's empty, policy as EA's reset");
    _aligned_free(W); _aligned_free(nodes); _aligned_free(blk); _aligned_free(cand); }
  SelfCheckGate(A(svc), objItems, nObj, shItems, nSh, w);
  SelfCheckDrive(objItems, nObj, w);
  // mismatch report: one changed slot is found and named
  { ResetRun(); SnapTake(objItems, 3, H_OBJ);
    float keep = RF(objItems[2].p + 0x28); RF(objItems[2].p + 0x28) = keep + 1.0f;
    int vs = 0; Chk(Verify(1 << H_OBJ, &vs) == 1 && vs == 6, "verify: one mismatch of six slots");
    RF(objItems[2].p + 0x28) = keep; }
  SelfCheckP2(objItems, nObj, shItems, nSh, lItems, nLot, nCam, A(R), tab, idx, A(wm), w, ctl);
  { LONG c0 = g_seamTaken, c1 = g_seamRestored, c2 = g_seamDropped, c3 = g_seamUndone;
    SelfCheckP3();
    SelfCheckR7();
    SelfCheckTt();
    SelfCheckR9();
    SelfCheckR9Grid();
    SelfCheckUh();
    SelfCheckWr();
    SelfCheckSea();
    SelfCheckGs();
    SelfCheckLotFoot();
    SelfCheckSplit();
    SelfCheckHoldFallback();
    SelfCheckPageShift();
    g_seamTaken = c0; g_seamRestored = c1; g_seamDropped = c2; g_seamUndone = c3; }

  free(objItems); free(shItems); free(lItems); free(g_snap); g_snap = NULL; g_capSnap = 0;
  _aligned_free(svc); _aligned_free(objs); _aligned_free(comps); _aligned_free(realm); _aligned_free(shapes); _aligned_free(vec);
  _aligned_free(wm); _aligned_free(lots); _aligned_free(lotVec); _aligned_free(camSvc); _aligned_free(glue); _aligned_free(ctl);
  _aligned_free(R); _aligned_free(tab); _aligned_free(idx);
  ResetRun();
  g_now = now0; g_reinsert = ri; g_lotMoved = lm; g_lockEnter = le; g_lockLeave = ll; g_beforeL = bl; g_afterL = al; g_verbose = savedVerbose; g_quiet = 0; g_inferred = savedInferred;
  wcscpy(g_r9Pack, savedPack); g_r9Proven = savedProven;
  g_split = savedSplit;
  Log("self-check: %s (%d checks, %d failed)", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return !g_fails;
}
#pragma comment(linker, "/EXPORT:AtlasRebaseSelfCheck=_AtlasRebaseSelfCheck@16")
extern "C" void CALLBACK AtlasRebaseSelfCheck(HWND, HINSTANCE, LPSTR, int) {
  SelfCheck();
  // again as a StripProve job's ini leaves it (read before the self-check, G-683); restored after
  const wchar_t* pack = L"C:\\D\\ts3native\\atlas\\sets\\AtlasStripSet\\AtlasStripSet.strip.package";
  wcscpy(g_r9Pack, pack); g_r9Proven = 1;
  Log("self-check run 2: StripPack=AtlasStripSet StripProve=1 (a StripProve job's ini)"); SelfCheck();
  if (g_r9Proven != 1 || wcscmp(g_r9Pack, pack)) Log("self-check: FAIL the ini StripPack / StripProve were not restored");
  g_r9Pack[0] = 0; g_r9Proven = 0;
  // again as a SplitRender job's ini leaves it; restored after
  g_split = 1; Log("self-check run 3: SplitRender=1 (a split job's ini)"); SelfCheck();
  if (g_split != 1) Log("self-check: FAIL the ini SplitRender was not restored");
  g_split = 0;
}

// P2 passes on fakes: scene models (V), rail track table, road elements, bridges, ponds (T), locomotion bodies (M);
// round trips with every pass, EA's interpolation writing a model back mid-run, a one-way slide with the column load,
// the camera velocities and its rollback, the dropped-column and unmapped refusals
static void SetRun(int nDirs, float dx, float dz, const Win& w, Item** it, int* n, DWORD R, DWORD wm, DWORD rn) {
  ResetRun(); RunState& r = g_r;
  r.nDirs = nDirs; r.win[0] = w; r.d[0][0] = dx; r.d[0][1] = dz; r.win[1] = Moved(w, dx, dz); r.d[1][0] = -dx; r.d[1][1] = -dz;
  for (int p = 0; p < PS_N; p++) { r.items[p] = it[p]; r.n[p] = n[p]; }
  r.rt.R = R; r.rt.w = r.rt.h = 64; r.rt.idxN = 64 * 64; r.rt.tmp = (DWORD*)malloc(64 * 64 * 4);
  r.rt.tabCopy = (DWORD*)malloc(64 * 64 * 4); r.rt.idxCopy = (DWORD*)malloc(64 * 64 * 4);
  memcpy(r.rt.tabCopy, (const void*)(DWORD_PTR)RD(R + 8), 64 * 64 * 4); memcpy(r.rt.idxCopy, (const void*)(DWORD_PTR)RD(R + 0x18), 64 * 64 * 4);
  r.rt.nCnt = 2 * 64; r.rt.cnt = (WORD*)malloc(r.rt.nCnt * 2);
  r.wm = wm; r.rn = rn;
}
static void FreeRunTest() { free(g_r.rt.tmp); free(g_r.rt.tabCopy); free(g_r.rt.idxCopy); free(g_r.rt.cnt); g_r.rt.tmp = g_r.rt.tabCopy = g_r.rt.idxCopy = NULL; g_r.rt.cnt = NULL; }
static void SnapAll(Item** it, int* n) { g_nSnap = 0; for (int p = 0; p < PS_N; p++) if (it[p]) SnapTake(it[p], n[p], -1); }
static void PrecheckAll(Item** it, int* n, const Win& w, float dx, float dz, Pre* pr) { memset(pr, 0, sizeof *pr); for (int p = 0; p < PS_N; p++) if (it[p]) Precheck(it[p], n[p], w, dx, dz, -1, pr); }

static void SelfCheckP2(Item* objItems, int nObj, Item* shItems, int nSh, Item* lItems, int nLot, int nCam, DWORD R, DWORD* tab, DWORD*, DWORD wm, const Win& w, BYTE* ctl) {
  void (*mw)(DWORD, const float*) = g_modelWrite; void (*ef)(DWORD) = g_elemFix; void (*fl)(DWORD) = g_flood;
  g_modelWrite = FakeModelWrite; g_elemFix = FakeElemFix; g_flood = FakeFlood;
  // V: scene manager with 300 models (every 6th attached), node at model+8
  const int NM = 300;
  BYTE* som = Z(0x1040); BYTE* models = Z((size_t)NM * 0x220);
  for (int i = 0; i < NM; i++) {
    BYTE* m = models + i * 0x220;
    *(DWORD*)(m + 0x10) = 9000 + i; *(DWORD*)(m + 0x100) = (i % 6 == 5) ? 1 : 0;
    float* mat = (float*)(m + 0x80); mat[0] = mat[5] = mat[10] = mat[15] = 1.0f;
    mat[12] = 120.0f + i * 5.25f; mat[13] = 3.5f; mat[14] = 640.0f + i * 0.5f;
    DWORD b = (9000 + i) % 0x409; *(DWORD*)(m + 8) = *(DWORD*)(som + 4 + 4 * b); *(DWORD*)(som + 4 + 4 * b) = A(m + 8);
  }
  int attached = 0, nV = EnumModels(A(som), NULL, 0, &attached);
  Chk(nV == NM - NM / 6 && attached == NM / 6, "models: roots listed, attached left to the writer");
  Item* vItems = (Item*)calloc(nV + 1, sizeof(Item)); EnumModels(A(som), vItems, nV, &attached);
  Chk(vItems[0].holder == H_MODEL && vItems[0].ox == RD(vItems[0].p + 0xB0), "models: gate value kept");
  // LM: rail track hash (7 buckets, 3 tracks of 4 records) and the agent list (rail, stairs, a dead one, another kind)
  BYTE* lm = Z(0x60); DWORD* bk = (DWORD*)Z(8 * 4); BYTE* tnodes = Z(3 * 0x18); BYTE* recs = Z(3 * 4 * 32);
  *(DWORD*)(lm + 4) = A(bk); *(DWORD*)(lm + 8) = 7; bk[7] = 0xFFFFFFFF;
  for (int t = 0; t < 3; t++) {
    BYTE* nd = tnodes + t * 0x18; *(DWORD*)nd = 10 + t;
    *(DWORD*)(nd + 4) = A(recs + t * 128); *(DWORD*)(nd + 8) = A(recs + t * 128 + 128);
    for (int k = 0; k < 4; k++) { float* rc = (float*)(recs + t * 128 + k * 32); rc[0] = rc[3] = 500.0f + t * 40 + k; rc[1] = 2.0f; rc[2] = 900.0f + k * 3.25f; }
    DWORD b = (10 + t) % 7; *(DWORD*)(nd + 0x14) = bk[b]; bk[b] = A(nd);
  }
  BYTE* agents = Z(4 * 0x48); BYTE* bodies = Z(4 * 0x160);
  static const DWORD kVt[4] = { kVtRail, kVtStairs, kVtRail, 0x01027000 };
  for (int i = 0; i < 4; i++) {
    BYTE* ag = agents + i * 0x48; BYTE* bd = bodies + i * 0x160;
    *(DWORD*)(ag + 0x10) = i == 2 ? 0 : 1; *(DWORD*)(ag + 0x30) = A(bd); *(DWORD*)bd = kVt[i];
    float* f = (float*)(bd + 0x100); if (kVt[i] == kVtRail) { f[0] = f[3] = 610.25f; f[1] = 1; f[2] = 700.5f; }
    if (kVt[i] == kVtStairs) { float* a = (float*)(bd + 0xD0); a[0] = a[3] = 300.5f; a[2] = 310.0f; float* b2 = (float*)(bd + 0xF0); b2[0] = b2[3] = 301.5f; b2[2] = 311.0f; }
    *(DWORD*)(ag + 0x40) = i < 3 ? A(agents + (i + 1) * 0x48 + 0x40) : A(lm + 0x40);
  }
  *(DWORD*)(lm + 0x40) = A(agents + 0x40);
  int otherBodies = 0, nM = EnumBodies(A(lm), NULL, 0, &otherBodies);
  Chk(nM == 2 && otherBodies == 1, "bodies: rail and stairs listed, dead skipped, other kind counted");
  Item* mItems = (Item*)calloc(nM + 1, sizeof(Item)); EnumBodies(A(lm), mItems, nM, &otherBodies);
  int nTr = EnumTracks(A(lm), NULL, 0);
  Chk(nTr == 12, "tracks: 3 x 4 records listed");
  // RN: one spline, one intersection, one sticker, one bridge (its "object" is object 1's transform), two partitions,
  // two terrain road records; WM+0x100: one pond with two lookup nodes
  BYTE* rn = Z(0x130); BYTE* els = Z(4 * 0x1C0); DWORD* lists = (DWORD*)Z(4 * 4); BYTE* parts = Z(2 * 0x38); BYTE* trr = Z(2 * 16);
  for (int i = 0; i < 4; i++) { lists[i] = A(els + i * 0x1C0); }
  static const WORD kL[4] = { 0x30, 0x78, 0xD0, 0xF0 };
  for (int i = 0; i < 4; i++) { *(DWORD*)(rn + kL[i]) = A(&lists[i]); *(DWORD*)(rn + kL[i] + 4) = A(&lists[i]) + 4; }
  for (int i = 0; i < 3; i++) { float* e = (float*)(els + i * 0x1C0 + 0x30); for (int k = 0; k < 16; k++) e[k] = 400.0f + i * 50 + k * 1.5f; }
  *(DWORD*)(els + 3 * 0x1C0 + 0x1B8) = objItems[1].p + 0x20;  // bridge reads x at +0x20 and "z" at +0x24 of object 1
  *(DWORD*)(rn + 0x50) = A(parts); *(DWORD*)(rn + 0x74) = A(parts + 0x38);
  *(DWORD*)(rn + 0x1C) = A(trr); *(DWORD*)(rn + 0x20) = A(trr) + 32;
  BYTE* pond = Z(0x560); BYTE* pnodes = Z(2 * 0x28); DWORD* pondVec = (DWORD*)Z(4);
  pondVec[0] = A(pond); *(DWORD*)(wm + 0x100) = A(pondVec); *(DWORD*)(wm + 0x104) = A(pondVec) + 4;
  *(float*)(pond + 0x230) = 800.5f; *(float*)(pond + 0x234) = 820.25f;
  float* gr = (float*)(pond + 0x524); gr[0] = 780; gr[1] = 800; gr[2] = 830; gr[3] = 840;
  int* ir = (int*)(pond + 0x21C); ir[0] = 780; ir[1] = 800; ir[2] = 830; ir[3] = 840;
  *(DWORD*)(pond + 0x480 + 0x5C) = A(pnodes); *(DWORD*)(pond + 0x480 + 0x60) = A(pnodes) + 2 * 0x28;
  for (int k = 0; k < 2; k++) { float* q = (float*)(pnodes + k * 0x28); q[0] = 790.0f + k; q[1] = 805.0f; q[2] = 795.0f + k; q[3] = 810.0f; }
  int nRd = EnumRoads(A(rn), NULL, 0), nPd = EnumPonds(wm, NULL, 0);
  Chk(nRd == 4 && nPd == 3, "roads 4 (bridge last), pond 1 with 2 nodes");
  Item* tItems = (Item*)calloc(nTr + nRd + nPd + 1, sizeof(Item));
  EnumTracks(A(lm), tItems, nTr); EnumRoads(A(rn), tItems + nTr, nRd); EnumPonds(wm, tItems + nTr + nRd, nPd);
  Chk(tItems[nTr + 3].holder == H_BRIDGE && tItems[nTr].a == 0 && tItems[nTr + 1].a == 1 && tItems[nTr + 2].a == 2, "roads: kinds and bridge order");
  int nT = nTr + nRd + nPd;
  for (int i = 0; i < nRd; i++) FakeElemFix(tItems[nTr + i].p);   // derived boxes as EA would have them
  float bridgeBox0 = RF(A(els + 3 * 0x1C0 + 0x10));

  // a record area for the routing graph in s3 docs/99 §1.2 form (P3 walks it): per chunk a u16 waypoint count and
  // count record offsets, all to one record with no reference at +20
  BYTE* rec = Z(64 * 64 * 32 + 16); *(DWORD*)(R + 0xC) = A(rec); *(DWORD*)(R + 0x10) = 64 * 64 * 32;
  for (int c = 0; c < 64 * 64; c++) {
    tab[c] = (DWORD)c * 32; BYTE* ch = rec + tab[c]; WORD k = (WORD)(1 + c % 9);
    *(WORD*)ch = k; for (int i = 0; i < k; i++) ((WORD*)(ch + 2))[i] = 20;
  }

  Item* it[PS_N] = { objItems, shItems, vItems, tItems, NULL, mItems, NULL, lItems };
  int n[PS_N] = { nObj, nSh, nV, nT, 0, nM, 0, nLot + nCam };
  free(g_snap); g_capSnap = (nObj + nSh + nV + nT + nM + nLot + nCam) * kMaxSlots + 16; g_snap = (Snap*)calloc(g_capSnap, sizeof(Snap));
  const int all = ((1 << H_N) - 1) | 0x100;
  static const int kSt[][2] = { { 0, 0 }, { 32, 0 }, { -64, 96 } };
  static const double kBu[] = { 0.0, 0.05, 8.0 };
  for (int si = 0; si < 3; si++) for (int bi = 0; bi < 3; bi++) {
    float dx = (float)kSt[si][0], dz = (float)kSt[si][1];
    SetRun(dx || dz ? 2 : 1, dx, dz, w, it, n, R, wm, A(rn)); SnapAll(it, n);
    Pre pr; PrecheckAll(it, n, w, dx, dz, &pr);
    Chk(pr.inexact == 0 && pr.caught == 0, "P2 precheck clean");
    g_fakeModelWrites = g_fakeElemFixes = 0; memset(parts, 0, 2 * 0x38); memset(trr, 0, 32);
    int guard = 0, poked = 0;
    while (!Slice(kBu[bi]) && ++guard < 100000) {
      // EA's interpolation writes a streamed model back to its frame position between two slices
      if (!poked && g_r.dir == 0 && g_r.step > PS_V && (dx || dz)) { poked = 1; RD(vItems[3].p + 0xB0) = vItems[3].ox; }
    }
    int vs = 0, mis = Verify(all, &vs);
    char what[120]; _snprintf(what, sizeof what, "P2 bit-identical, step (%g, %g), budget %g (%d mismatches)", dx, dz, kBu[bi], mis); what[119] = 0;
    Chk(guard < 100000 && mis == 0 && vs > 0, what);
    int dirs = g_r.nDirs;
    Chk(g_fakeModelWrites == nV * dirs, "V: every root model through the writer once per direction");
    Chk(g_fakeElemFixes == (nRd) * dirs + (dirs == 2 ? 1 : 0), "T: each road element recomputed per direction, bridges once more after O");
    Chk(RF(A(els + 3 * 0x1C0 + 0x10)) == bridgeBox0, "T: bridge box back from its object");
    Chk(parts[0xC] == 1 && parts[0x38 + 0xC] == 1 && trr[0xC] == 1 && trr[16 + 0xC] == 1, "T: partitions and road records dirty");
    Chk(g_r.st[0][PS_M].shifted == nM && g_r.st[0][PS_T].shifted == nT, "M and T: every item in the window shifted");
    FreeRunTest();
  }
  // one-way slide (-32, 0): every holder moves by the step, the column that wrapped is EA's empty chunk, colours flooded,
  // camera velocities zeroed; then the rollback puts everything back
  { float dx = -32.0f, dz = 0.0f;
    for (int j = 0; j < 8; j++) *(float*)(ctl + 0x7E0 + 4 * j) = 1.5f + j;
    SetRun(1, dx, dz, w, it, n, R, wm, A(rn)); g_r.oneWay = 1; SnapAll(it, n);
    Pre pr; PrecheckAll(it, n, w, dx, dz, &pr);
    Chk(pr.dropped == 0 && pr.inexact == 0, "slide precheck: nothing in the dropped column");
    char list[1024];
    g_stubsMapped = 0; Chk(Unmapped(0, 0, 0, list, sizeof list) == (int)(sizeof kUnmapped / sizeof kUnmapped[0]), "slide: static unmapped list counted");
    Chk(Unmapped(1, 1, 0, list, sizeof list) == (int)(sizeof kUnmapped / sizeof kUnmapped[0]) + 2 && strstr(list, "unknown kinds"), "slide: unknown bodies and ponds without their sites counted");
    g_stubsMapped = 1; Chk(Unmapped(0, 0, 0, list, sizeof list) == 0, "slide: nothing unmapped when the list is mapped");
    { int inf = g_inferred; g_inferred = 0; Chk(Unmapped(0, 0, 2, list, sizeof list) == 0, "slide: stickers mapped (angle +0x40 not a slot, §8.8.34)");
      int (*pf)(DWORD, int, int) = g_pondFix; g_pondFix = FakePondFix; Chk(Unmapped(0, 3, 0, list, sizeof list) == 0, "slide: ponds mapped with their sites"); g_pondFix = pf; g_inferred = inf; }
    KnownCasesCheck();
    g_fakeFloods = 0;
    DWORD x0 = RD(objItems[3].p + 0x20), m0 = vItems[5].ox, t0 = RD(tItems[0].p), pz = RD(A(pond) + 0x21C);
    int guard = 0; while (!Slice(0.05) && ++guard < 100000) {}
    int vs = 0, mis = Verify(all, &vs);
    char what[120]; _snprintf(what, sizeof what, "slide: every slot at its want value (%d mismatches of %d)", mis, vs); what[119] = 0;
    Chk(mis == 0 && vs > 0, what);
    Chk(RF(objItems[3].p + 0x20) == Flt(x0) - 32.0f && RF(vItems[5].p + 0xB0) == Flt(m0) - 32.0f && RF(tItems[0].p) == Flt(t0) - 32.0f && *(int*)(pond + 0x21C) == (int)pz - 32,
        "slide: object, model, track point and pond rect moved by the step");
    bool cleared = true, kept = true; DWORD rb = RD(R + 0xC);
    const DWORD* tt = (const DWORD*)(DWORD_PTR)RD(R + 8);
    for (int z = 0; z < 64; z++) { cleared &= *(WORD*)(DWORD_PTR)(rb + tt[z * 64 + 63]) == 0; kept &= *(WORD*)(DWORD_PTR)(rb + tt[z * 64 + 10]) != 0; }
    Chk(g_r.cleared == 64 && cleared && kept && g_fakeFloods == 1, "slide: entered column cleared (count 0), the rest kept, colours flooded once");
    Chk(tt[5] == tab[5] && g_r.rt.tabCopy[6] == tt[5], "slide: table rotated by one chunk");
    Chk(g_r.velZeroed == 1 && *(float*)(ctl + 0x7E0) == 0.0f && *(float*)(ctl + 0x7FC) == 0.0f, "slide: camera velocities zeroed");
    Chk(RollbackBody() == 1, "slide rollback: done");
    for (int i = 0; i < g_nSnap; i++) g_snap[i].want = g_snap[i].old;
    g_r.rollingBack = 1; vs = 0; mis = Verify(all, &vs);
    bool tabBack = !memcmp((const void*)(DWORD_PTR)RD(R + 8), g_r.rt.tabCopy, 64 * 64 * 4), cntBack = true;
    for (int c = 0; c < 64 * 64; c++) cntBack &= *(WORD*)(rec + tab[c]) == (WORD)(1 + c % 9);
    Chk(mis == 0 && tabBack && cntBack && g_fakeFloods == 2 && *(float*)(ctl + 0x7E0) == 1.5f, "slide rollback: slots, table, counts and velocities back, flooded again");
    FreeRunTest(); g_stubsMapped = 0; }
  // dropped column: an object 10 m from the window's low x edge blocks a slide of -32
  { float keep = RF(objItems[4].p + 0x20); RF(objItems[4].p + 0x20) = 10.0f;
    ResetRun(); g_r.oneWay = 1;
    Pre pr; PrecheckAll(it, n, w, -32.0f, 0.0f, &pr);
    Chk(pr.dropped == 1 && pr.firstDrop && pr.firstDrop->p == objItems[4].p, "slide precheck: dropped-column item found");
    memset(&pr, 0, sizeof pr); g_r.oneWay = 0; PrecheckAll(it, n, w, -32.0f, 0.0f, &pr);
    Chk(pr.dropped == 0, "round trip: no dropped-column test");
    RF(objItems[4].p + 0x20) = keep; ResetRun(); }
  { const char* why;
    Chk(!CheckStep(0, 0, &why, 1) && !strcmp(why, "slide-zero") && !CheckStep(4096, 0, &why, 1) && !strcmp(why, "slide-beyond-binade-step")
        && CheckStep(-2048, 32, &why, 1) && CheckStep(4096, 0, &why, 0), "slide step rules"); }
  *(DWORD*)(R + 0xC) = 0; *(DWORD*)(wm + 0x100) = 0; *(DWORD*)(wm + 0x104) = 0;
  free(vItems); free(mItems); free(tItems);
  _aligned_free(som); _aligned_free(models); _aligned_free(lm); _aligned_free(bk); _aligned_free(tnodes); _aligned_free(recs);
  _aligned_free(agents); _aligned_free(bodies); _aligned_free(rn); _aligned_free(els); _aligned_free(lists); _aligned_free(parts); _aligned_free(trr);
  _aligned_free(pond); _aligned_free(pnodes); _aligned_free(pondVec); _aligned_free(rec);
  g_modelWrite = mw; g_elemFix = ef; g_flood = fl;
}

// ---- game addresses (TS3W.exe Steam 1.67) ----

static const DWORD kHostStamp = 0x52DEC247, kHostSize = 0x00E5A000;
static const DWORD kObjSvcPP = 0x011DC350, kTransformBitP = 0x011E9158, kPhysWorldPP = 0x011CF490, kWorldMgrPP = 0x011ECBC4;
static const DWORD kCamSvcPP = 0x011E9400, kRoutingWorldPP = 0x011D9128, kClock = 0x011CDD48, kSimIdP = 0x011D8A8C, kMainIdP = 0x011D8A88;
static const DWORD kLotVt = 0x01065268, kCamVt = 0x01045CF8, kChunkM = 0x01020C78, kRtLockCounter = 0x01021CF0;
static const DWORD aDispatch = 0x007D98C0, aAddRef = 0x005044C0, aRelease = 0x00692720, aQuery = 0x007D9810;
static const DWORD aPauseSet = 0x00594300, aPauseClear = 0x00594330, aReinsert = 0x00681E40, aLotMoved = 0x00AB8CF0;
static const DWORD aLockEnter = 0x004E16F0, aLockLeave = 0x004E17B0;
static const DWORD aClosedInit = 0x006735C0, aFpFreeNodes = 0x00657650, aEaFree = 0x004E3F70, aFpEmpty = 0x0114C900, aFpLoad = 0x0107A538, aFpGrow = 0x00F98A58;
static const DWORD kSomPP = 0x011D1CF8, kLocoPP = 0x011D9140, aFlood = 0x0066CE10;

// every code byte below was read with capstone on the Steam 1.67 copy (2026-11-26); a differing byte = SKIP
static const struct { DWORD a; BYTE n; BYTE b[14]; const char* what; } kShape[] = {
  { 0x007D98C0, 6, { 0x51, 0x53, 0x56, 0x57, 0x8B, 0xF1 }, "RemoteCall_Dispatch (thiscall, selector, async; ret 8)" },
  { 0x007D994E, 7, { 0xC7, 0x40, 0x08, 0x40, 0x98, 0x7D, 0x00 }, "dispatch: job fn 0x7D9840" },
  { 0x005044C0, 8, { 0x83, 0xC1, 0x04, 0xB8, 0x01, 0x00, 0x00, 0x00 }, "remote call AddRef (+4)" },
  { 0x00692720, 8, { 0x8D, 0x51, 0x04, 0x56, 0x8B, 0xF2, 0x83, 0xC8 }, "remote call Release (+4, slot 2 on 0)" },
  { 0x007D9810, 8, { 0x8B, 0xC1, 0x8B, 0x4C, 0x24, 0x04, 0x81, 0xF9 }, "remote call QueryInterface" },
  { 0x00ABD3DA, 4, { 0xC6, 0x46, 0x08, 0x01 }, "remote call result byte +8" },
  { 0x00594300, 8, { 0x56, 0x68, 0x84, 0x7C, 0xFD, 0x00, 0x8B, 0xF1 }, "GameClock_SetPauseFlags" },
  { 0x00594314, 3, { 0x09, 0x46, 0x40 }, "pause bits clock+0x40" },
  { 0x00594330, 8, { 0x56, 0x68, 0x84, 0x7C, 0xFD, 0x00, 0x8B, 0xF1 }, "GameClock_ClearPauseFlags" },
  { 0x0076B37F, 5, { 0xB9, 0x48, 0xDD, 0x1C, 0x01 }, "clock 0x11CDD48" },
  { 0x00594453, 4, { 0x83, 0x46, 0x4C, 0x01 }, "frame count clock+0x4C" },
  { 0x007D99F0, 6, { 0xA1, 0x8C, 0x8A, 0x1D, 0x01, 0xC3 }, "sim thread id" },
  { 0x007D99D0, 6, { 0xA1, 0x88, 0x8A, 0x1D, 0x01, 0xC3 }, "main thread id" },
  { 0x00938B50, 6, { 0xA1, 0x50, 0xC3, 0x1D, 0x01, 0xC3 }, "object service global" },
  // 0x93910C, not the entry 0x939100: Apex ObjectLookupIndex and ts3native [IdCache] detour the entry (its first three
  // instructions end at 0x939108); the bucket count is what the passes rely on
  { 0x0093910C, 8, { 0x57, 0xBF, 0x09, 0x04, 0x00, 0x00, 0xF7, 0xF7 }, "id hash 0x409 buckets (push edi; mov edi, 0x409; div edi)" },
  { 0x0093912D, 3, { 0x8B, 0x40, 0x10 }, "id hash chain +0x10" },
  { 0x00935770, 9, { 0x8B, 0x51, 0x2C, 0x8B, 0x44, 0x24, 0x04, 0x85, 0xD0 }, "component mask +0x2C" },
  { 0x009357B3, 4, { 0x8B, 0x44, 0x81, 0x34 }, "components from +0x34" },
  { 0x005A9583, 1, { 0xA1 }, "transform bit global read" },
  { 0x00958EEC, 4, { 0x83, 0x7E, 0x30, 0x00 }, "transform parent +0x30" },
  { 0x00958EFC, 4, { 0x0F, 0x28, 0x46, 0x20 }, "transform position +0x20" },
  { 0x00686A90, 6, { 0xA1, 0x90, 0xF4, 0x1C, 0x01, 0xC3 }, "physics world global" },
  { 0x0068719C, 3, { 0x8B, 0x4E, 0x08 }, "realm at physics world +8" },
  { 0x00681E40, 8, { 0x8B, 0x49, 0x04, 0xE9, 0x68, 0xFB, 0xFF, 0xFF }, "realm reinsert -> tree +4 -> 0x6819B0" },
  { 0x006819B0, 9, { 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C, 0x57, 0x8B, 0xF1 }, "LooseQuadTree_Reinsert (unlink, insert; ret 4)" },
  { 0x006823EF, 6, { 0x8B, 0x43, 0x0C, 0x2B, 0x43, 0x08 }, "realm shape vector +8 / +0xC" },
  { 0x00681922, 4, { 0x0F, 0x28, 0x4F, 0x10 }, "shape position +0x10" },
  { 0x00681962, 4, { 0x83, 0x46, 0x14, 0x01 }, "tree drop count +0x14" },
  { 0x00836200, 6, { 0xA1, 0x28, 0x91, 0x1D, 0x01, 0xC3 }, "routing world global" },
  { 0x0082F9A1, 3, { 0x8D, 0x4E, 0x54 }, "graph at routing world +0x54" },
  { 0x00829374, 11, { 0x8D, 0xBE, 0x18, 0x09, 0x00, 0x00, 0x68, 0xF0, 0x1C, 0x02, 0x01 }, "routing lock +0x918, counter 0x1021CF0" },
  { 0x0066CE40, 6, { 0x8B, 0x4E, 0x04, 0x89, 0x2C, 0x81 }, "colour index, u32 per chunk" },
  { 0x00829C0E, 6, { 0x8D, 0x81, 0x60, 0x09, 0x00, 0x00 }, "world planner W at routing world +0x960" },
  { 0x006540FB, 6, { 0x8D, 0x8E, 0xE0, 0x00, 0x00, 0x00 }, "FindClosest object W+0xE0 (init call 0x654101)" },
  { 0x00652EB7, 3, { 0x39, 0x48, 0x28 }, "FindClosest block chunk key +0x28" },
  { 0x0065479F, 6, { 0x8B, 0x45, 0x30, 0x89, 0x45, 0x34 }, "FindClosest gather empties candidates +0x30 / +0x34" },
  { 0x00654A57, 7, { 0x81, 0x65, 0x2C, 0xFF, 0xFB, 0xFF, 0xFF }, "FindClosest gather clears flag 0x400" },
  { 0x006735C0, 8, { 0x83, 0xC1, 0x04, 0xE9, 0x38, 0xFF, 0xFF, 0xFF }, "G-519 closed-list init 0x6735C0: add ecx, 4; jmp 0x673500" },
  { 0x006735BB, 3, { 0xC2, 0x08, 0x00 }, "G-519 closed-list init body ret 8" },
  { 0x006540E9, 10, { 0x55, 0x57, 0x8D, 0x4E, 0x18, 0xE8, 0xCD, 0xF4, 0x01, 0x00 }, "G-519 W init calls 0x6735C0(W+0x18; R, G)" },
  { 0x00657F8D, 10, { 0xC7, 0x86, 0xC4, 0x00, 0x00, 0x00, 0x00, 0xC9, 0x14, 0x01 }, "G-519 W reset: W+0xC4 = empty buckets 0x114C900" },
  { 0x00658091, 9, { 0x8D, 0x4C, 0x24, 0x18, 0xE8, 0xB6, 0xF5, 0xFF, 0xFF }, "G-519 W reset frees the old footprint nodes via 0x657650" },
  { 0x00657650, 10, { 0x51, 0x33, 0xC0, 0x39, 0x44, 0x24, 0x0C, 0x89, 0x04, 0x24 }, "G-519 footprint node free 0x657650 (buckets, count)" },
  { 0x006576D4, 3, { 0xC2, 0x08, 0x00 }, "G-519 footprint node free ret 8" },
  { 0x004E3F70, 8, { 0x8B, 0x44, 0x24, 0x04, 0x85, 0xC0, 0x74, 0x0C }, "G-519 EA free 0x4E3F70 (cdecl)" },
  { 0x0107A538, 4, { 0x00, 0x00, 0x80, 0x3F }, "G-519 footprint hash load factor 1.0" },
  { 0x00F98A58, 4, { 0x00, 0x00, 0x00, 0x40 }, "G-519 footprint hash growth 2.0" },
  { 0x004E16F0, 8, { 0x53, 0x55, 0x56, 0x8B, 0xF1, 0x80, 0x7E, 0x24 }, "lock enter" },
  { 0x004E17B0, 8, { 0x83, 0x41, 0x20, 0xFF, 0x80, 0x79, 0x24, 0x00 }, "lock leave" },
  { 0x00C686CB, 12, { 0x8B, 0x83, 0xA0, 0x00, 0x00, 0x00, 0x8B, 0xB3, 0x9C, 0x00, 0x00, 0x00 }, "lot list WM+0x9C / +0xA0" },
  { 0x00C68779, 8, { 0xF3, 0x0F, 0x2C, 0xB3, 0xB8, 0x00, 0x00, 0x00 }, "world origin z WM+0xB8" },
  { 0x00ABE43C, 8, { 0xF3, 0x0F, 0x10, 0x80, 0x34, 0x01, 0x00, 0x00 }, "lot corners +0x134" },
  { 0x00AB854F, 7, { 0x0F, 0x28, 0x81, 0x90, 0x01, 0x00, 0x00 }, "lot origin +0x190" },
  { 0x00AB8CF0, 8, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x51, 0x53 }, "lot-moved 0xAB8CF0 (ret 4)" },
  { 0x00AB8D02, 7, { 0x0F, 0x29, 0x83, 0xB0, 0x01, 0x00, 0x00 }, "lot matrix +0x1B0" },
  { 0x00C6888F, 7, { 0xC6, 0x83, 0xCC, 0x01, 0x00, 0x00, 0x00 }, "lot index dirty WM+0x1CC" },
  { 0x00F20C20, 4, { 0x8B, 0x41, 0x14, 0xC3 }, "camera glue +0x14" },
  { 0x0096B489, 6, { 0x8B, 0x8E, 0x94, 0x00, 0x00, 0x00 }, "camera main +0x94" },
  { 0x0096B4A2, 6, { 0x8B, 0x8E, 0x98, 0x00, 0x00, 0x00 }, "camera +0x98" },
  { 0x0096B551, 6, { 0x8B, 0x8E, 0xB0, 0x00, 0x00, 0x00 }, "camera edit +0xB0" },
  { 0x00973B62, 6, { 0xC7, 0x06, 0xF8, 0x5C, 0x04, 0x01 }, "camera controller vtable" },
  { 0x00971629, 7, { 0x0F, 0x28, 0x81, 0x70, 0x07, 0x00, 0x00 }, "camera target +0x770" },
  // P2 (capstone, Steam 1.67 copy, 2026-11-26)
  { 0x006FDE10, 6, { 0xA1, 0xF8, 0x1C, 0x1D, 0x01, 0xC3 }, "scene object manager global 0x11D1CF8" },
  { 0x006FE3C0, 3, { 0x8D, 0x4E, 0x04 }, "scene buckets at SOM+4" },
  { 0x006FE3D9, 3, { 0x83, 0xC0, 0xF8 }, "scene node at model+8" },
  { 0x006FCF50, 9, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x8B, 0x45, 0x08 }, "scene model writer 0x6FCF50 (matrix arg)" },
  { 0x00FF9818, 4, { 0xC0, 0x51, 0x6F, 0x00 }, "model vtable 0xFF97F8 +0x20 = 0x6F51C0" },
  { 0x006F51C0, 8, { 0x8B, 0x81, 0xF8, 0x01, 0x00, 0x00, 0x3B, 0x81 }, "model writer compare entry" },
  { 0x00654D83, 6, { 0x8B, 0x0D, 0x40, 0x91, 0x1D, 0x01 }, "locomotion manager global 0x11D9140" },
  { 0x0083CEA7, 6, { 0x8B, 0x56, 0x08, 0x8B, 0x4E, 0x04 }, "rail track hash count +8, buckets +4" },
  { 0x00D4E575, 3, { 0x8B, 0x40, 0x14 }, "rail track hash next +0x14" },
  { 0x0083CEF3, 3, { 0x8D, 0x4B, 0x40 }, "locomotion agent list head +0x40" },
  { 0x0083CF2C, 3, { 0x8B, 0x42, 0x40 }, "locomotion agent link +0x40" },
  { 0x00839D75, 3, { 0x89, 0x41, 0x28 }, "locomotion body slot agent+0x30" },
  { 0x00857236, 6, { 0xC7, 0x06, 0x90, 0x76, 0x02, 0x01 }, "rail body vtable 0x1027690" },
  { 0x0085761C, 7, { 0x0F, 0x29, 0x86, 0x00, 0x01, 0x00, 0x00 }, "rail body point +0x100" },
  { 0x00854BB8, 6, { 0xC7, 0x06, 0x90, 0x73, 0x02, 0x01 }, "stairs body vtable 0x1027390" },
  { 0x00C625CC, 3, { 0x8D, 0x7E, 0x5C }, "road network WM+0x5C" },
  { 0x0106EF6C, 4, { 0x20, 0x60, 0xB7, 0x00 }, "spline vtable +0x44 = 0xB76020" },
  { 0x0106EE8C, 4, { 0x60, 0x18, 0xB7, 0x00 }, "intersection vtable +0x44 = 0xB71860" },
  { 0x0106EEF4, 4, { 0x60, 0x18, 0xB7, 0x00 }, "sticker vtable +0x44 = 0xB71860" },
  { 0x0106EDEC, 4, { 0xC0, 0x67, 0xB7, 0x00 }, "bridge vtable +0x44 = 0xB767C0" },
  { 0x00B76020, 9, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0xD4 }, "spline recompute (thiscall, ret)" },
  { 0x00B71860, 10, { 0x56, 0x8B, 0xF1, 0x8B, 0x06, 0x8B, 0x50, 0x4C, 0xFF, 0xD2 }, "intersection recompute (thiscall, ret)" },
  { 0x00B767C0, 9, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0x74 }, "bridge recompute (thiscall, ret)" },
  { 0x00B85078, 4, { 0x80, 0x7E, 0x0C, 0x00 }, "road partition dirty byte +0xC" },
  { 0x00C6AFE6, 6, { 0x8B, 0x86, 0x04, 0x01, 0x00, 0x00 }, "pond list WM+0x100" },
  { 0x0066CE10, 8, { 0x83, 0xEC, 0x38, 0x53, 0x55, 0x56, 0x57, 0x8B }, "routing colour flood 0x66CE10 (ret 4)" },
  // P3, R-6: the world dirty byte WM+0x46 (set 0xC645F6, cleared 0xC6C072, tested at the head of 0xC6BCC0)
  { 0x00C645F0, 9, { 0x8A, 0x44, 0x24, 0x04, 0x84, 0xC0, 0x88, 0x41, 0x46 }, "WM+0x46 set (0xC645F0)" },
  { 0x00C6C06F, 7, { 0x8D, 0x7B, 0x48, 0xC6, 0x43, 0x46, 0x00 }, "WM+0x46 clear (0xC6C072)" },
  { 0x00C6BCCA, 8, { 0x8B, 0xD9, 0x80, 0x7B, 0x46, 0x00, 0x56, 0x57 }, "WM+0x46 test before the rebuild (0xC6BCCC)" },
};
// P3 sites checked on their own: a mismatch turns that piece off, not the rebase
static const BYTE kLoadEntry[8] = { 0x81, 0xEC, 0x10, 0x05, 0x00, 0x00, 0x53, 0x55 };   // WorldManager_LoadWorld 0xC6CF80: sub esp,0x510; push ebx; push ebp (thiscall, ret 8)
static const DWORD aLoadWorld = 0x00C6CF80;
static const struct { DWORD a; BYTE n; BYTE b[14]; const char* what; } kShapeGrid[] = {
  // the two shoreline rows were 0x66F8E4 / 0x66F8F0 with bytes from 2 / 3 bytes earlier, so G never matched (fixed 1127,
  // tools/shape-rows-check.ts); the loop row now starts at the loop head 0x66F8F0 without the 3-byte alignment nop before it
  { 0x0066F8E2, 9, { 0x89, 0x54, 0x24, 0x10, 0x8D, 0x6A, 0x30, 0x74, 0x17 }, "shoreline find: anchor G+0x30" },
  { 0x0066F8F0, 10, { 0x39, 0x48, 0x10, 0x72, 0x07, 0x8B, 0xE8, 0x8B, 0x40, 0x04 }, "shoreline find: key +0x10, left +4" },
  { 0x00D38B08, 14, { 0x8B, 0x30, 0x33, 0xD2, 0x57, 0x8B, 0x79, 0x08, 0x8B, 0xC6, 0xF7, 0xF7, 0x8B, 0x49 }, "blocked find: key mod count +0x364, buckets +0x360" },
  { 0x00D38B1F, 13, { 0x74, 0x0B, 0x3B, 0x30, 0x74, 0x2E, 0x8B, 0x40, 0x08, 0x85, 0xC0, 0x75, 0xF5 }, "blocked find: key +0, next +8" },
  { 0x0066FC44, 13, { 0x8B, 0x49, 0x04, 0x8B, 0x7E, 0x08, 0x0F, 0xAF, 0xC8, 0x03, 0x4C, 0x24, 0x0C }, "G cell index z * width (+4) + x" },
  // §8.8.32: EA's primitives for the erase of the dropped column and the rollback's insert (entries, 2026-12-04)
  { 0x004E0E20, 8, { 0x8B, 0x4C, 0x24, 0x04, 0x8B, 0x51, 0x04, 0x85 }, "rbtree erase (node, anchor) cdecl" },
  { 0x004E0C40, 8, { 0x8B, 0x44, 0x24, 0x04, 0x8B, 0x4C, 0x24, 0x08 }, "rbtree insert (node, parent, anchor, side) cdecl" },
  { 0x004E3F90, 8, { 0x8B, 0x44, 0x24, 0x0C, 0x8B, 0x4C, 0x24, 0x04 }, "EA alloc (size, allocator, ...) cdecl" },
  { 0x004E3F70, 8, { 0x8B, 0x44, 0x24, 0x04, 0x85, 0xC0, 0x74, 0x0C }, "EA free (p) cdecl" },
  { 0x0066F320, 8, { 0x8B, 0x54, 0x24, 0x08, 0x8B, 0x42, 0x08, 0x85 }, "blockedNodeMap erase (out it, node, slot) thiscall ret 0xC" },
  { 0x00B34440, 8, { 0x8B, 0x44, 0x24, 0x08, 0x83, 0xEC, 0x08, 0x53 }, "blockedNodeMap insert (out it, pair, dummy) thiscall ret 0xC" },
  { 0x006703B7, 5, { 0xE8, 0x84, 0x08, 0xE7, 0xFF }, "shoreline insert: call 0x4E0C40" },
  { 0x006704E6, 12, { 0x8B, 0x46, 0x40, 0x8D, 0x8E, 0xA0, 0x07, 0x00, 0x00, 0x89, 0x46, 0x18 }, "shoreline size +0x40 copied to G+0x18" },
};
static int g_gridShape;
// §8.8.33: EA's whole-graph rebuild and its flag (Steam 1.67, capstone, 2026-12-04); a mismatch leaves g_eaRebuild NULL
static const struct { DWORD a; BYTE n; BYTE b[14]; const char* what; } kShapeRebuild[] = {
  { 0x008349C0, 14, { 0x83, 0xEC, 0x50, 0x56, 0x8B, 0xF1, 0x80, 0xBE, 0x7C, 0x09, 0x00, 0x00, 0x00, 0x0F }, "rebuild entry: test RW+0x97C" },
  { 0x008349D3, 9, { 0x83, 0xBE, 0x64, 0x09, 0x00, 0x00, 0x00, 0x0F, 0x84 }, "rebuild: test RW+0x964" },
  { 0x008349E7, 7, { 0xC6, 0x86, 0x7C, 0x09, 0x00, 0x00, 0x00 }, "rebuild clears RW+0x97C" },
  { 0x00834AE2, 3, { 0xC2, 0x04, 0x00 }, "rebuild ret 4" },
  { 0x0082950A, 7, { 0xC6, 0x81, 0x7C, 0x09, 0x00, 0x00, 0x01 }, "RW+0x97C set (0x829500)" },
};
static const int kShapeN = (int)(sizeof kShape / sizeof kShape[0]);

static bool Readable(DWORD addr, SIZE_T n) { return AtlasReadable((DWORD_PTR)addr, n); }  // atlas_mem.h: every region the range spans
static bool IsTs3n(DWORD a) {
  HMODULE m = NULL; wchar_t f[MAX_PATH];
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(DWORD_PTR)a, &m)) return false;
  DWORD n = GetModuleFileNameW(m, f, MAX_PATH); if (!n || n >= MAX_PATH) return false;
  const wchar_t* b = wcsrchr(f, L'\\'); b = b ? b + 1 : f;
  return _wcsnicmp(b, L"ts3native", 9) == 0;
}
static char g_detoured[160];  // entries seen behind a ts3native detour, for the startup line
static int ShapeCheck(const char** first) {
  int ok = 0; *first = NULL; g_detoured[0] = 0;
  for (int i = 0; i < kShapeN; i++) {
    int k = Readable(kShape[i].a, kShape[i].n) ? SiteOk((const BYTE*)(DWORD_PTR)kShape[i].a, kShape[i].a, kShape[i].b, kShape[i].n, IsTs3n) : 0;
    if (k == 2) { size_t l = strlen(g_detoured); _snprintf(g_detoured + l, sizeof g_detoured - l, " 0x%06X", kShape[i].a); g_detoured[sizeof g_detoured - 1] = 0; }
    if (k) ok++; else if (!*first) *first = kShape[i].what;
  }
  if (Readable(kChunkM, 4) && RF(kChunkM) == 32.0f) ok++; else if (!*first) *first = "chunk size 32.0 at 0x1020C78";
  return ok;
}

// thiscall through __fastcall (ecx = self, edx unused, callee pops)
#define T1(f, s, a)        ((DWORD(__fastcall*)(P, P, DWORD))(DWORD_PTR)(f))((P)(s), 0, (DWORD)(a))
#define T2(f, s, a, b)     ((DWORD(__fastcall*)(P, P, DWORD, DWORD))(DWORD_PTR)(f))((P)(s), 0, (DWORD)(a), (DWORD)(b))
static void EaReinsert(DWORD realm, DWORD shape) { T1(aReinsert, realm, shape); }
static void EaLotMoved(DWORD lot, const float* m) { T1(aLotMoved, lot, (DWORD)(DWORD_PTR)m); }
// virtual calls: the model's own vtable +0x20 (0x6F51C0 / 0x6FCF50 [verified]; thiscall, aligned matrix, ret 4) and the
// road element's +0x44 (0xB76020 / 0xB71860 / 0xB767C0 [verified]; thiscall, no argument, ret)
static void EaModelWrite(DWORD m, const float* mat) { T1(RD(RD(m) + 0x20), m, (DWORD)(DWORD_PTR)mat); }
static void EaElemFix(DWORD e) { ((DWORD(__fastcall*)(P, P))(DWORD_PTR)RD(RD(e) + 0x44))((P)(DWORD_PTR)e, 0); }
static void EaFlood(DWORD R) { T1(aFlood, R + 0x14, R); }
static void EaClosedInit(DWORD W) { T2(aClosedInit, W + 0x18, RD(W + 0x10), RD(W + 0x14)); }
static void EaFpClear(DWORD W) {
  DWORD b, n;
  FpSwap(W, aFpEmpty, RD(aFpLoad), RD(aFpGrow), &b, &n);
  T2(aFpFreeNodes, W + 0xC0, b, n);
  if (n > 1) ((void(__cdecl*)(DWORD))(DWORD_PTR)aEaFree)(b);
}
// EA's 0x4E16F0 takes a pointer to an absolute GetTickCount deadline (EA passes 0x1021CF0 = -1, no deadline); ours is 2 s.
// Called through the entry, so ts3native's [RouteAsync] / [Verify] detour of it runs as for EA's own callers.
static int EaLockEnter(DWORD lock) { DWORD deadline = GetTickCount() + 2000; return (int)T1(aLockEnter, lock, (DWORD)(DWORD_PTR)&deadline); }
static void EaLockLeave(DWORD lock) { ((DWORD(__fastcall*)(P, P))(DWORD_PTR)aLockLeave)((P)(DWORD_PTR)lock, 0); }
static LARGE_INTEGER g_qpf;
static double QpcNow() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (double)t.QuadPart * 1000.0 / (double)g_qpf.QuadPart; }

// ---- faults ----

static DWORD_PTR g_img, g_self; static DWORD g_selfSize;
static bool OurFault(const EXCEPTION_POINTERS* x) {
  DWORD code = x->ExceptionRecord->ExceptionCode; DWORD_PTR at = (DWORD_PTR)x->ExceptionRecord->ExceptionAddress;
  bool hw = code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_PRIV_INSTRUCTION;
  return hw && ((at >= g_img && at < g_img + kHostSize) || (at >= g_self && at < g_self + g_selfSize));
}
static volatile LONG g_damaged;   // sticky: a fault, or a rollback that failed; every later command is refused, saves blocked
// The save guard's shared block list (rings.cpp, docs/029), the native backstop. The managed SaveBracket gate "rebase"
// (Rebase.cs) reads g_damaged itself, so the refusal outlives rings' block reset at world load.
void AtlasSaveBlock(int src, const char* why);
static void SetDamaged(const char* why) {
  if (InterlockedExchange(&g_damaged, 1)) return;
  Log("DAMAGED %s: every later command refused, saves blocked", why);
  AtlasSaveBlock(5, "rebase: the world may be damaged");  // source 5 "rebase-damaged" (docs/031 C6)
}
static int Fault(const char* where, const EXCEPTION_POINTERS* x) {
  if (!OurFault(x)) return EXCEPTION_CONTINUE_SEARCH;
  int p = g_r.dir < g_r.nDirs ? PassAt(g_r.dir, g_r.step) : -1;
  Log("FAULT 0x%08X at 0x%p in %s, pass %s dir %d cursor %d of %d. The world may be damaged: do not save.", x->ExceptionRecord->ExceptionCode,
      x->ExceptionRecord->ExceptionAddress, where, p >= 0 ? kPass[p].tag : "-", g_r.dir, g_r.cursor, p >= 0 ? (p == PS_RT ? 1 : g_r.n[p]) : 0);
  SetDamaged("fault");
  return EXCEPTION_EXECUTE_HANDLER;
}

// ---- the main-thread slice: our own remote-call object for EA's dispatcher ----

struct RCall { const DWORD* vt; volatile LONG ref; BYTE result; BYTE pad[0x17]; };
static DWORD g_rcVt[5];
static RCall g_rc;
static volatile LONG g_job;        // 0 idle, 1 posted, 2 running on main, 3 claimed by the sim thread
static HANDLE g_ev;
static int g_sliceMs = 8, g_fallbackMs = 200;
// Before the first write a still frame means a refusal (nothing written), so it waits longer than the fallback: EA's frames
// at a load or a save run past 200 ms, and a first slice that starts late on a live main thread is not a frozen one
// (docs/052 §4). 0 = FallbackMs (the old rule).
static int g_firstSliceMs = 2000;
struct RwPark { DWORD magic, version; volatile LONG request, idle, held; };
static volatile LONG g_lastFrame = -1;
static LONG g_sameFrame;   // set by a give-back before its event
static double g_sliceWorst; static int g_sliceWorstPass;
static LONG Frame() { return (LONG)RD(kClock + 0x4C); }
static int Post() { return (BYTE)T2(aDispatch, &g_rc, 0, 1); }   // selector 0 = main, async 1; through the entry
static LONG (*g_frame)() = Frame;
static int (*g_post)() = Post;

static void RunSliceGuarded(double budget, const char* where) {
  if (g_r.stripStep) {   // R-9: one step, main thread only (MainOnlyPending keeps it off the sim thread)
    double t = g_now();
    __try { g_r.stripOk = R9Step(); }
    __except (Fault(where, GetExceptionInformation())) { InterlockedExchange(&g_r.fault, 1); }
    double ms = g_now() - t; g_r.slices++;
    if (ms > g_sliceWorst) { g_sliceWorst = ms; g_sliceWorstPass = -1; }
    Log("R-9 step on %s: %.2f ms", where, ms);
    InterlockedExchange(&g_r.done, 1);
    return;
  }
  if (g_r.rollingBack) {
    __try { InterlockedExchange(&g_r.rbOk, RollbackBody()); }
    __except (Fault(where, GetExceptionInformation())) { InterlockedExchange(&g_r.rbFault, 1); }
    InterlockedExchange(&g_r.rbDone, 1);
    return;
  }
  int p = g_r.dir < g_r.nDirs ? PassAt(g_r.dir, g_r.step) : -1;
  double t = g_now();
  __try { if (Slice(budget)) InterlockedExchange(&g_r.done, 1); }
  __except (Fault(where, GetExceptionInformation())) { InterlockedExchange(&g_r.fault, 1); }
  double ms = g_now() - t;
  g_r.slices++;
  if (ms > g_sliceWorst) { g_sliceWorst = ms; g_sliceWorstPass = p; }
  if (g_verbose) Log("slice %d on %s: %.2f ms, now dir %d pass %s cursor %d", g_r.slices, where, ms, g_r.dir,
                     g_r.dir < g_r.nDirs ? kPass[PassAt(g_r.dir, g_r.step)].tag : "-", g_r.cursor);
}
// [Rebase] HoldMain (default 0): the main thread is held for the whole gate. The sim thread posts one hold job through
// the same remote call; the main thread, inside it, signals g_holdIn and then runs only what the sim thread hands it
// (g_holdKick: the next slice, the strip step, the rollback) until HoldRelease. No frame runs meanwhile, so the lists,
// the snapshot, the writes and the verify see one still world (no interpolation between a write and its compare). The
// sim thread never waits on the main thread outside that loop, and the loop waits on nothing but the kick [inferred,
// docs/022 §8.8.18]. A hold the main thread does not take before a still frame of FirstSliceMs is a refusal (nothing
// written); the main thread leaves the hold on its own after kHoldCeilingMs (counter, ERROR line).
static int g_holdMain;
static volatile LONG g_hold;     // 0 none, 1 asked (job posted), 2 held, 3 released, 4 left at the ceiling, 5 ran inline (refused)
static DWORD g_holdTid;          // the thread that asked (the sim thread)
static HANDLE g_holdKick, g_holdIn;
static LONG g_holdRuns, g_holdCeil;
static double g_holdT0, g_holdMs;   // g_holdMs: how long the main thread was held in the last run
static const double kHoldCeilingMs = 60000.0;
static void HoldLoop() {
  g_holdT0 = g_now();
  SetEvent(g_holdIn);
  while (g_hold == 2) {
    if (WaitForSingleObject(g_holdKick, 2) == WAIT_OBJECT_0 && InterlockedCompareExchange(&g_job, 2, 1) == 1) {
      g_r.slicesMain++;
      RunSliceGuarded((double)g_sliceMs, "main");
      InterlockedExchange(&g_job, 0);
      SetEvent(g_ev);
    }
    if (g_now() - g_holdT0 >= kHoldCeilingMs && InterlockedCompareExchange(&g_hold, 4, 2) == 2) {
      g_holdCeil++; Log("ERROR hold: the main thread left the hold at the %.0f ms ceiling (dir %d cursor %d)", kHoldCeilingMs, g_r.dir, g_r.cursor);
    }
  }
}
static P __fastcall RcDtor(P self, P, DWORD) { return self; }  // static object: nothing to free
static void __fastcall RcRun(RCall* self, P) {
  self->result = 1;
  // EA's dispatch runs a call inline on the posting thread with no script thread (0x7D98E2 [verified]): never hold there
  if (g_hold == 1 && GetCurrentThreadId() == g_holdTid) { InterlockedCompareExchange(&g_hold, 5, 1); return; }
  if (InterlockedCompareExchange(&g_hold, 2, 1) == 1) { HoldLoop(); return; }   // HoldMain: this job is the hold
  // one slice per frame: a second job in the same frame gives its turn back
  if (g_sliceMs > 0 && g_frame() == g_lastFrame) { if (InterlockedCompareExchange(&g_job, 0, 1) == 1) { InterlockedIncrement(&g_sameFrame); SetEvent(g_ev); } return; }
  if (InterlockedCompareExchange(&g_job, 2, 1) != 1) return;  // stale, or the sim thread took over
  g_lastFrame = g_frame();
  g_r.slicesMain++;
  RunSliceGuarded((double)g_sliceMs, "main");
  InterlockedExchange(&g_job, 0);
  SetEvent(g_ev);
}

// ---- driving the slices ----

static const double kCeilingMs = 30000.0;
static bool RunOver() { return g_r.rollingBack ? g_r.rbDone != 0 : (g_r.done || g_r.fault || g_r.abortWhy); }
static const char* PassTag() { return g_r.dir < g_r.nDirs ? kPass[PassAt(g_r.dir, g_r.step)].tag : "-"; }
// Posts one slice at a time to the main thread and waits on our event. The stall clock restarts only when the frame
// counter moves (a give-back in the same frame does not restart it). Once it stands still for FallbackMs with our job
// not started: before the first write, 1 (refuse, nothing written); after it, the sim thread runs that one slice and
// posts the next. 2 = the 30 s ceiling (the job is claimed first, so nothing of ours runs later). 0 = done.
static RwPark* g_park;
static LONG g_finishOnSim;
// The [MonoThread] worker of sims3-modernization runs a job only when the sim thread hands it one (MtSubmit, sim thread
// only; its one caller autshadow-run.cpp AsDispatch) [verified, ts3native source]. With the sim thread parked in our call
// an idle worker stays idle, so its drain is: wait until it is idle. State from the export ts3native_mtprobe (version >= 8,
// workerState +0x38: 3 = in a job).
static const volatile LONG* MonoState() {
  HMODULE m = GetModuleHandleW(L"ts3native.asi");
  const volatile LONG* p = m ? (const volatile LONG*)GetProcAddress(m, "ts3native_mtprobe") : NULL;
  return p && p[0] >= 8 ? p : NULL;
}
static bool MonoBusy() { const volatile LONG* p = MonoState(); return p && p[0x38 / 4] == 3; }
// the slice the sim thread would claim needs the main thread: pass V or T next in a run, or V / T items to restore in a
// rollback
static bool MainOnlyPending() {
  const RunState& r = g_r;
  if (r.stripStep) return true;   // R-9: EA's cell builders run on the main thread only
  if (r.rollingBack) {
    if (g_r9.built) return true;  // R-9 undo: the same builders
    for (int d = 0; d < 2; d++) if (r.st[d][PS_V].slices || r.st[d][PS_T].slices) return true;
    return false;
  }
  if (r.dir >= r.nDirs) return false;
  int p = PassAt(r.dir, r.step);
  return (p == PS_V && r.n[PS_V]) || (p == PS_T && r.n[PS_T]);
}
static int StillMs(const RunState& r) { return !r.wrote && !r.rollingBack && g_firstSliceMs > g_fallbackMs ? g_firstSliceMs : g_fallbackMs; }
static int g_refuseMoves;   // frame moves seen before a refusal: 0 = the main thread never ticked
static int Drive() {
  RunState& r = g_r;
  double t0 = g_now(), tFrame = t0; LONG fr = g_frame(); int moves = 0;
  while (!RunOver()) {
    InterlockedExchange(&g_job, 1); ResetEvent(g_ev);
    bool held = g_hold == 2;   // HoldMain: the held main thread takes the slice from the kick (no frame between slices)
    if (held) SetEvent(g_holdKick);
    else if (!g_post()) Log("ERROR remote call post failed (dir %d pass %s): waiting for the stall rule", r.dir, PassTag());
    bool sim = false;
    for (;;) {
      bool sig = WaitForSingleObject(g_ev, 2) == WAIT_OBJECT_0;
      double now = g_now(); LONG f = g_frame();
      if (f != fr) { fr = f; tFrame = now; moves++; }
      bool gaveBack = sig && InterlockedExchange(&g_sameFrame, 0);
      if (sig && !gaveBack) break;                                   // a slice ran on the main thread
      if (gaveBack) r.reposts++;
      if (held && g_hold != 2) { held = false; tFrame = now; if (!g_post()) Log("ERROR remote call post failed after the hold ended"); }   // left at its ceiling: post as usual
      bool frozen = !held && now - tFrame >= StillMs(r), late = now - t0 >= kCeilingMs;   // a held main thread's frame stands still by design
      if (!frozen && !late) { if (gaveBack) { Sleep(1); break; } continue; }  // given back: post again (the stall clock keeps running)
      // claim the slice: posted and not started (1), or given back (0); a slice running on the main thread (2) is waited for
      if (InterlockedCompareExchange(&g_job, 3, 1) != 1 && InterlockedCompareExchange(&g_job, 3, 0) != 0) continue;
      if (late) { Log("ERROR ceiling: %.0f ms in the %s without finishing, at dir %d pass %s cursor %d", now - t0, r.rollingBack ? "rollback" : "run", r.dir, PassTag(), r.cursor); return 2; }
      if (!r.wrote && !r.rollingBack) { g_refuseMoves = moves; return 1; }
      // V and T call EA's main-thread writers (model writer, road recompute): never on the sim thread. A run stops and
      // rolls back; a rollback that has V or T work waits for the main thread (the ceiling marks the session damaged)
      if (MainOnlyPending()) {
        InterlockedExchange(&g_job, 0);
        if (!r.rollingBack) { r.abortWhy = "main-only-pass-on-sim"; Log("ERROR fallback refused: pass %s needs the main thread (dir %d cursor %d); rolling back", PassTag(), r.dir, r.cursor); break; }
        if (!r.rbMainWait++) Log("rollback waits for the main thread: scene models or road elements to rewrite (no sim-thread fallback)");
        Sleep(1); break;
      }
      sim = true; break;
    }
    if (sim) {
      if (!r.simSlices++) {
        LONG n = InterlockedIncrement(&g_finishOnSim);
        Log("fallback to the sim thread: main frame %ld frozen for %d ms with our job not started, at %s dir %d pass %s cursor %d (rebaseFinishOnSim %ld)",
            fr, g_fallbackMs, r.rollingBack ? "rollback" : "run", r.dir, PassTag(), r.cursor, n);
      }
      RunSliceGuarded((double)g_sliceMs, "sim");
      InterlockedExchange(&g_job, 0);
      continue;
    }
    if (g_park && !g_park->idle && !r.workerWoke) { r.workerWoke = 1; Log("ERROR route worker woke during the gate (dir %d pass %s): result is FAIL", r.dir, PassTag()); }
    if (MonoBusy() && !r.workerWoke) { r.workerWoke = 1; Log("ERROR mono worker in a job during the gate (dir %d pass %s): result is FAIL", r.dir, PassTag()); }
  }
  return 0;
}
// HoldMain: 1 = the main thread is held; 0 = it did not take the hold job while its frame stood still for StillMs (or the
// 30 s ceiling): the job is taken back, nothing written; -1 = the dispatch ran the job inline on this thread (no script
// thread: no main thread to hold). *waitMs: how long the take waited.
static int HoldTake(double* waitMs) {
  *waitMs = 0;
  if (!g_holdKick) g_holdKick = CreateEventW(NULL, FALSE, FALSE, NULL);
  if (!g_holdIn) g_holdIn = CreateEventW(NULL, FALSE, FALSE, NULL);
  if (!g_holdKick || !g_holdIn) return 0;
  ResetEvent(g_holdIn); ResetEvent(g_holdKick);
  g_holdTid = GetCurrentThreadId();
  InterlockedExchange(&g_hold, 1);
  const double t0 = g_now(); double tFrame = t0; LONG fr = g_frame();
  if (!g_post()) Log("ERROR remote call post failed (hold): waiting for the stall rule");
  for (;;) {
    if (InterlockedCompareExchange(&g_hold, 0, 5) == 5) return -1;
    if (WaitForSingleObject(g_holdIn, 2) == WAIT_OBJECT_0) { *waitMs = g_now() - t0; g_holdRuns++; return 1; }
    const double now = g_now(); const LONG f = g_frame();
    if (f != fr) { fr = f; tFrame = now; }
    if ((now - tFrame >= StillMs(g_r) || now - t0 >= kCeilingMs) && InterlockedCompareExchange(&g_hold, 0, 1) == 1) { *waitMs = now - t0; return 0; }
  }
}
static void HoldRelease() { if (InterlockedCompareExchange(&g_hold, 3, 2) == 2) g_holdMs = g_now() - g_holdT0; else InterlockedCompareExchange(&g_hold, 0, 1); }

// ---- the gate ----

static int g_enabled, g_shapeOk;
static volatile LONG g_busy;
static wchar_t g_s3ini[MAX_PATH];
static HANDLE g_parkMap; static int g_parkIdleTicks, g_parkOwn;

static int g_monoOn;
bool AtlasBornBusy();   // pagedlots.cpp: a born page-in is in flight
static const double kWorkerWaitMs = 2000;
static bool WorkerTransient(int code) { return code == -4 || code == -8 || code == -9; }   // route busy, mono busy, born page-in
static const char* Workers(int* code) {
  *code = 0;
  // with ts3native loaded its ini says which workers run; no ini = unknown = not safe
  if (GetModuleHandleW(L"ts3native.asi") && GetFileAttributesW(g_s3ini) == INVALID_FILE_ATTRIBUTES) { *code = -7; return "s3-ini-absent"; }
  int mono = (int)GetPrivateProfileIntW(L"MonoThread", L"Mode", 0, g_s3ini), ra = (int)GetPrivateProfileIntW(L"RouteAsync", L"Mode", 0, g_s3ini);
  g_monoOn = mono != 0;
  if (mono && !MonoState()) { *code = -3; return "mono-worker-unknown"; }
  if (!g_park && ra) { *code = -2; return "route-worker-unparkable"; }
  if (g_park && !g_park->idle) { *code = -4; return "route-worker-busy"; }
  if (MonoBusy()) { *code = -8; return "mono-worker-busy"; }
  if (AtlasBornBusy()) { *code = -9; return "born-page-in-in-flight"; }   // F4 (G-632): loader A builds that lot at the old coordinates
  return NULL;
}

// Drain(1): ask the route worker to park; 0 = it and the mono worker idle for 5 polls in a row, 1 = keep polling, < 0
// refused. Drain(0): release. Drain(2): world quit (release, then the leak check line). Called from the script task on the
// sim thread, one poll per tick, so a running job can finish.
static LONG g_runs;
static Item* g_items[6]; // O, P, L, V, T, M lists of the current run
static void WrQuit();   // rebase-wr.inl: held roads back into EA's lists, counters
static int DrainImpl(int op) {
  if (op == 2) {
    DrainImpl(0);
    int live = (g_snap != NULL) + (g_r.rt.tmp != NULL) + (g_r.rt.tabCopy != NULL) + (g_r.rt.idxCopy != NULL) + (g_r.rt.cnt != NULL);
    for (int i = 0; i < 6; i++) live += g_items[i] != NULL;
    Log("world quit: runs %ld, live lists %d, snapshot slots %d, park mapping %s, busy %ld", g_runs, live, g_nSnap, g_park ? "held" : "released", g_busy);
    Log("world quit P3: seam stash %d records (taken %ld, restored %ld, dropped %ld, undone %ld), shift (%d, %d), epoch %ld, R-6 rebuilds seen %ld, load resets %ld",
        g_nSeam, g_seamTaken, g_seamRestored, g_seamDropped, g_seamUndone, g_shift[0], g_shift[1], g_epoch, g_r6Seen, g_loadResets);
    SeamFreeAll("world quit"); g_shift[0] = g_shift[1] = 0; g_epoch = 0; g_fpSet = 0;
    g_nPark = g_nParkLoad = 0;   // §8.8.37: parked ids belong to this world
    if (g_r7On) { R7Counters("world quit"); R7Reset("world quit"); }
    TtCounters("world quit");
    R9Counters("world quit");
    R9DbDrop("world quit");
    TtReset("world quit");
    UhFrameClear("world quit"); UhCounters("world quit");
    WrQuit(); SeaCounters("world quit");
    return live;
  }
  if (!op) {
    // only our own request is cleared: the rewind tool may hold the park (it set request first)
    if (g_park) { if (g_parkOwn) InterlockedCompareExchange(&g_park->request, 0, 1); g_parkOwn = 0; UnmapViewOfFile(g_park); CloseHandle(g_parkMap); g_park = NULL; g_parkMap = NULL; }
    return 0;
  }
  if (!g_park) {
    wchar_t name[64]; _snwprintf(name, 64, L"Local\\rewind-ts3n-%lu", GetCurrentProcessId()); name[63] = 0;
    g_parkMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
    g_park = g_parkMap ? (RwPark*)MapViewOfFile(g_parkMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(RwPark)) : NULL;
    if (g_park && (g_park->magic != 0x4E545752 || g_park->version != 1)) { UnmapViewOfFile(g_park); g_park = NULL; }
    if (!g_park && g_parkMap) { CloseHandle(g_parkMap); g_parkMap = NULL; }
    // shortcut: request is one shared flag (ts3native reads only != 0), so a tool that sets it while we hold it is cleared with ours; a refcount needs a ts3native change
    if (g_park) g_parkOwn = InterlockedCompareExchange(&g_park->request, 1, 0) == 0;
    g_parkIdleTicks = 0;
  }
  int code; Workers(&code);
  if (code == -3 || code == -2 || code == -7) return code;
  // a born page-in in flight finishes on the ticks the script yields between polls: wait for it here (§8.8.27)
  g_parkIdleTicks = (!g_park || g_park->idle) && !MonoBusy() && !AtlasBornBusy() ? g_parkIdleTicks + 1 : 0;
  return g_parkIdleTicks >= 5 ? 0 : 1;
}

static void WrRunEnd();   // rebase-wr.inl: this run's re-entry record ends with it (F2)
static void FreeRun() {
  WrRunEnd(); SeaRunEnd();
  for (int i = 0; i < 6; i++) { free(g_items[i]); g_items[i] = NULL; }
  free(g_snap); g_snap = NULL; g_capSnap = g_nSnap = 0;
  free(g_r.rt.tmp); free(g_r.rt.tabCopy); free(g_r.rt.idxCopy); free(g_r.rt.cnt);
  memset(&g_r, 0, sizeof g_r);
  UhFree();
}

static int R9SplitShapes(RunState& r, const Win& win, float dx, float dz);   // G-621, below
#include "rebase-split.inl"
#include "rebase-wr.inl"
#include "rebase-wr-check.inl"
#include "rebase-sea.inl"
#include "rebase-sea-check.inl"
#include "rebase-pageshift.inl"   // D-set: pages written before a slide come back in the window frame

// G-621: with R-9 ready the leaving cells' physics shapes are freed by R-9's teardown and replaced by the build, so
// they are not shifted (a shift would push them out of the physics root, a drop). They go to the end of pass P, out of
// the slice and the snapshot, and come back into the list (nPFull) for R9Remap / R9Check at the strip step. Count moved.
static int R9SplitShapes(RunState& r, const Win& win, float dx, float dz) {
  Item* P = r.items[PS_P]; const Item* T = r.items[PS_T]; int k = r.n[PS_P];
  if (!P || !T) return 0;
  for (int i = 0; i < k; ) {
    bool own = false;
    for (int t = 0; t < r.n[PS_T] && !own; t++)
      own = T[t].holder == H_CELL && RD(T[t].p + 0x70) == P[i].p && !In(win, (float)(int)RD(T[t].p + 4) + dx, (float)(int)RD(T[t].p + 8) + dz);
    if (own) { const Item x = P[i]; P[i] = P[--k]; P[k] = x; } else i++;
  }
  const int moved = r.n[PS_P] - k;
  r.nPFull = r.n[PS_P]; r.n[PS_P] = k;
  return moved;
}

// Gate cost of one run (the 'cost:' line RunImpl writes after every run, refusals included): wall from the gate in, the
// phases in ms (0 when the run stopped before them). proofs = after the snapshot until the first slice is posted.
struct Cost { double t0, holdWaitMs, enumMs, snapMs, tProofs, proofsMs, writeMs, verifyMs, rbMs; int walks, held; LONG f0; };
static Cost g_cost;
// 1 pass, 0 fail, < 0 refused (nothing written), -99 fault (world may be damaged)
// oneWay: 0 identity or round trip, 1 slide, 2 slide dry run (stops after the precheck)
static int Session(int dx, int dz, int oneWay) {
  if (SplitWaitIdle() < 0) { Log("RESULT REFUSED split-r-pending: the last run's R-set did not finish in %.0f ms (main thread not running frames)", kCeilingMs); return -6; }
  GkFree();   // §8.8.32: erase records live for one run
  RunState& r = g_r; memset(&r, 0, sizeof r); r.lastAtomic = -1; g_mis = 0; g_nSnap = 0; r.oneWay = oneWay;
  memset(&g_sc, 0, sizeof g_sc); g_holdMs = 0;
  const char* why = NULL;
  double t0 = g_now(); LONG f0 = Frame();
  memset(&g_cost, 0, sizeof g_cost); g_cost.t0 = t0; g_cost.f0 = f0;
  DWORD wm = RD(kWorldMgrPP), rw = RD(kRoutingWorldPP), svc = RD(kObjSvcPP), pw = RD(kPhysWorldPP), cs = RD(kCamSvcPP), bit = RD(kTransformBitP);
  DWORD realm = pw ? RD(pw + 8) : 0, tree = realm ? RD(realm + 4) : 0;
  if (!wm) why = "no-world";
  else if (!(*(volatile BYTE*)(DWORD_PTR)(wm + 0x41))) why = "no-world";
  else if (*(volatile BYTE*)(DWORD_PTR)(wm + 0x45)) why = "saving";
  else if (!rw || !RD(rw + 0x54 + 8)) why = "no-routing-graph";
  else if (!svc || !bit || !realm || !tree) why = "no-object-or-physics-service";
  if (why) { Log("RESULT REFUSED %s", why); return -1; }
  // §8.8.33 (R-6): a pending whole-graph rebuild runs before anything of R or G is listed or snapshotted (it reallocates
  // R+8 / R+0xC and rebuilds G); the dry run only reports it
  if (oneWay == 1 && RebuildBeforeSlide(rw, wm) < 0) { Log("RESULT REFUSED routing-rebuild-pending: EA's whole-graph rebuild still pending (RW+0x97C set; safety net); nothing written"); return -12; }
  if (oneWay == 2 && *(volatile BYTE*)(DWORD_PTR)(rw + 0x97C)) Log("routing: whole-graph rebuild pending (RW+0x97C): the slide runs EA's rebuild first");
  // window from the routing graph: origin + w x h chunks of 32 m
  DWORD R = rw + 0x54; int w = (int)RD(R), h = (int)RD(R + 4);
  if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || w != h) { Log("RESULT REFUSED graph-shape w %d h %d (square only, docs/99 §1.2 quirk)", w, h); return -1; }
  float ox = RF(wm + 0xB4), oz = RF(wm + 0xB8);
  Win win = { ox, ox + 32.0f * w, oz, oz + 32.0f * h };
  r.nDirs = oneWay ? 1 : (dx || dz) ? 2 : 1;
  r.win[0] = win; r.d[0][0] = (float)dx; r.d[0][1] = (float)dz;
  r.win[1] = Moved(win, (float)dx, (float)dz); r.d[1][0] = (float)-dx; r.d[1][1] = (float)-dz;
  r.wm = wm;
  r.G = g_gridKeys && g_gridShape ? rw + 0x8C : 0;   // water and footprint grid G (s3 docs/100 §2)
  Log("gate in: mode %s step (%d, %d) window x [%g, %g) z [%g, %g), frame %ld, SliceMs %d", oneWay == 2 ? "slide-check" : oneWay ? "slide" : r.nDirs == 2 ? "roundtrip" : "identity", dx, dz,
      win.x0, win.x1, win.z0, win.z1, f0, g_sliceMs);
  // HoldMain: the main thread held before the lists are read, released at the run end (RunImpl)
  if (g_holdMain) {
    const int hk = HoldTake(&g_cost.holdWaitMs);
    // no script thread: EA runs every remote call on the poster, so no other thread runs frames and there is nothing to
    // hold; the gate goes on unheld (the slices run inline, as without HoldMain)
    if (hk < 0) Log("hold: none needed (EA runs remote calls inline: one thread); gate runs unheld");
    else if (hk == 0) { Log("RESULT REFUSED main-not-running: the main thread did not take the hold in %.0f ms (frame %ld); nothing written", g_cost.holdWaitMs, Frame()); return -6; }
    else { g_cost.held = 1;
    Log("hold: main thread held at its remote-call job after %.2f ms (frame %ld)", g_cost.holdWaitMs, Frame()); }
  }
  // lists: one walk each (Walk), never counted by one walk and filled by another
  int nonRoot = 0, other = 0, attached = 0, otherBodies = 0;
  DWORD som = RD(kSomPP), lm = RD(kLocoPP), rn = RD(wm + 0x5C);
  r.rn = rn;
  // R-7: terrain cells join T only with every key site on; the owner is read live from WM+0x58 (§8.8.35), 0 = vtable mismatch
  DWORD cellOwner = g_r7On ? R7OwnerLive(wm) : 0;
  enum { W_O, W_P, W_L, W_C, W_V, W_TR, W_RD, W_PD, W_CE, W_M, W_N };
  static int s_hint[W_N];   // the last run's counts: the first walk fits
  Item* wb[W_N] = {}; int wc[W_N], wn[W_N] = {};
  for (int k = 0; k < W_N; k++) wc[k] = s_hint[k] > 0 ? s_hint[k] : k == W_O || k == W_V ? 16384 : 256;
  { const DWORD sb = RD(realm + 8), se = RD(realm + 0xC); if (sb && se > sb && (se - sb) / 4 < (DWORD)kWalkMax) wc[W_P] = (int)((se - sb) / 4); }   // the shape vector: an upper bound
  const double tE = g_now(); g_walks = 0;
  wn[W_O] = Walk([&](Item* o, int c) { return EnumObjects(svc, bit, o, c, &nonRoot); }, &wb[W_O], &wc[W_O], kWalkMax);
  wn[W_P] = Walk([&](Item* o, int c) { return EnumShapes(realm, o, c); }, &wb[W_P], &wc[W_P], kWalkMax);
  wn[W_L] = Walk([&](Item* o, int c) { return EnumLots(wm, kLotVt, o, c, &other); }, &wb[W_L], &wc[W_L], kAtlasMaxLots);
  wn[W_C] = Walk([&](Item* o, int c) { return EnumCams(cs, kCamVt, o, c); }, &wb[W_C], &wc[W_C], 64);
  if (g_split) wb[W_V] = (Item*)calloc(1, sizeof(Item));   // the R-set is walked on the main thread (rebase-split.inl)
  else wn[W_V] = Walk([&](Item* o, int c) { return EnumModels(som, o, c, &attached); }, &wb[W_V], &wc[W_V], kWalkMax);
  wn[W_TR] = Walk([&](Item* o, int c) { return EnumTracks(lm, o, c); }, &wb[W_TR], &wc[W_TR], kWalkMax);
  wn[W_RD] = Walk([&](Item* o, int c) { return EnumRoads(rn, o, c); }, &wb[W_RD], &wc[W_RD], kWalkMax);
  wn[W_PD] = Walk([&](Item* o, int c) { return EnumPonds(wm, o, c); }, &wb[W_PD], &wc[W_PD], kWalkMax);
  wn[W_M] = Walk([&](Item* o, int c) { return EnumBodies(lm, o, c, &otherBodies); }, &wb[W_M], &wc[W_M], kWalkMax);
  if (g_r7On) {
    wn[W_CE] = cellOwner ? Walk([&](Item* o, int c) { return EnumCells(cellOwner, o, c); }, &wb[W_CE], &wc[W_CE], kWalkMax) : 0;
    if (wn[W_CE] < 0 || !cellOwner) { g_r7Refused++; Log("R-7: terrain cells not shifted this run (%s, owner 0x%08lX)", cellOwner ? R7CellWhy(wn[W_CE]) : "r7-owner-vtable", cellOwner); wn[W_CE] = 0; cellOwner = 0; }
  }
  g_cost.enumMs = g_now() - tE; g_cost.walks = g_walks;
  for (int k = 0; k < W_N; k++) if (wn[k] >= 0) s_hint[k] = wn[k] + wn[k] / 8 + 64;
  const int nO = wn[W_O], nP = wn[W_P], nL = wn[W_L], nC = wn[W_C], nV = wn[W_V], nTr = wn[W_TR], nRd = wn[W_RD], nPd = wn[W_PD], nM = wn[W_M], nCe = wn[W_CE];
  if (nO < 0 || nP < 0 || nL < 0 || nC < 0 || nV < 0 || nTr < 0 || nRd < 0 || nPd < 0 || nM < 0) {
    for (int k = 0; k < W_N; k++) free(wb[k]);
    Log("RESULT REFUSED list-shape objects %d shapes %d lots %d camera %d models %d tracks %d roads %d ponds %d bodies %d", nO, nP, nL, nC, nV, nTr, nRd, nPd, nM); return -1; }
  // the walks' buffers become the run's lists; L = lots + camera, T = tracks + roads + ponds + cells, in that order
  auto cat = [&](int a, int b) { int t = 0; for (int k = a; k <= b; k++) t += wn[k];
    Item* o = (Item*)malloc(((size_t)t + 1) * sizeof(Item)); if (o) for (int k = a, at = 0; k <= b; k++) { if (wn[k]) memcpy(o + at, wb[k], (size_t)wn[k] * sizeof(Item)); at += wn[k]; }
    return o; };
  g_items[0] = wb[W_O]; g_items[1] = wb[W_P]; g_items[3] = wb[W_V]; g_items[5] = wb[W_M]; wb[W_O] = wb[W_P] = wb[W_V] = wb[W_M] = NULL;
  g_items[2] = cat(W_L, W_C); g_items[4] = cat(W_TR, W_CE);
  for (int k = 0; k < W_N; k++) free(wb[k]);
  const int l = nL, c = nC, tr = nTr, rds = nRd, pd = nPd;
  // slots per holder at most: object, shape, camera, model 2; track 3; lot 16; road 8; pond 10 (nodes 4); body 6
  g_capSnap = 2 * (nO + nP + nC + nV) + 8 * nCe + 3 * nTr + 16 * nL + 8 * nRd + 10 * nPd + 6 * nM + 16; g_snap = (Snap*)calloc(g_capSnap, sizeof(Snap));
  r.rt.R = R; r.rt.lock = rw + 0x918; r.rt.w = w; r.rt.h = h; r.rt.W = RD(rw + 0x960);
  r.rt.tmp = (DWORD*)malloc((size_t)w * h * 4); r.rt.tabCopy = (DWORD*)malloc((size_t)w * h * 4);
  DWORD ib = RD(R + 0x18), ie = RD(R + 0x1C);
  r.rt.idxN = ib && ie > ib ? (int)((ie - ib) / 4) : 0;
  r.rt.idxCopy = r.rt.idxN ? (DWORD*)malloc((size_t)r.rt.idxN * 4) : NULL;
  r.rt.nCnt = oneWay ? (dx ? (abs(dx) / 32) * h : 0) + (dz ? (abs(dz) / 32) * w : 0) : 0;
  r.rt.cnt = r.rt.nCnt ? (WORD*)malloc((size_t)r.rt.nCnt * 2) : NULL;
  if (!g_items[0] || !g_items[1] || !g_items[2] || !g_items[3] || !g_items[4] || !g_items[5] || !g_snap || !r.rt.tmp || !r.rt.tabCopy || (r.rt.idxN && !r.rt.idxCopy) || (r.rt.nCnt && !r.rt.cnt)) { Log("RESULT REFUSED out-of-memory"); return -1; }
  r.n[PS_O] = nO; r.items[PS_O] = g_items[0];
  r.n[PS_P] = nP; r.items[PS_P] = g_items[1];
  r.n[PS_L] = nL + nC; r.items[PS_L] = g_items[2];
  r.n[PS_V] = nV; r.items[PS_V] = g_items[3];
  r.n[PS_T] = nTr + nRd + nPd + nCe; r.items[PS_T] = g_items[4];
  r.n[PS_M] = nM; r.items[PS_M] = g_items[5];
  // R-7: every listed cell gets its side-table entry (source = its x / z now) before anything is written
  if (nCe) {
    int added = 0;
    for (int i = 0; i < r.n[PS_T]; i++) if (r.items[PS_T][i].holder == H_CELL) { DWORD cp = r.items[PS_T][i].p; if (!R7Add(cp, (int)RD(cp + 4), (int)RD(cp + 8))) { g_r7Refused++; Log("RESULT REFUSED r7-table-full: %ld entries, cell %d of %d (the side table cannot grow: 4M-cell ceiling or no memory, safety net); nothing written", g_r7N, added, nCe); return -1; } added++; }
    Log("lists R-7: terrain cells %d (owner 0x%08lX), side table %ld entries", nCe, cellOwner, g_r7N);
  }
  // R-8: the terrain tables join this run (whole-cell step, every shape as read), or the run is refused before any write
  if (TtGate(nCe ? cellOwner : 0, wm, r.G, dx, dz, win, r.items[PS_P], r.n[PS_P], r.items[PS_V], r.n[PS_V]) < 0) return -1;
  const double tS = g_now();
  memcpy(r.rt.tabCopy, (const void*)(DWORD_PTR)RD(R + 8), (size_t)w * h * 4);
  if (r.rt.idxN) memcpy(r.rt.idxCopy, (const void*)(DWORD_PTR)ib, (size_t)r.rt.idxN * 4);
  int full = 0;
  static const int kSnapOrder[6] = { PS_O, PS_P, PS_V, PS_T, PS_M, PS_L };
  for (int i = 0; i < 6; i++) full |= SnapTakePar(r.items[kSnapOrder[i]], r.n[kSnapOrder[i]], -1) < 0;
  g_cost.snapMs = g_now() - tS; g_cost.tProofs = g_now();
  if (full) { Log("RESULT REFUSED snapshot-full (%d slots)", g_capSnap); return -1; }
  int ponds = 0, bridges = 0;
  for (int i = 0; i < r.n[PS_T]; i++) { ponds += r.items[PS_T][i].holder == H_POND; bridges += r.items[PS_T][i].holder == H_BRIDGE; }
  Log("lists P2: scene models %d roots (%d attached left to EA's writer), rail track points %d, road elements %d (bridges %d), ponds %d (with lookup nodes %d), locomotion bodies %d (other kinds %d)",
      r.n[PS_V], attached, tr, rds - bridges, bridges, ponds, pd - ponds, r.n[PS_M], otherBodies);
  LONG drops0 = (LONG)RD(tree + 0x14);
  float root = RF(tree + 0xC);
  Log("lists: objects %d roots (%d children left), shapes %d, lots %d (%d other nodes), camera slots %d, chunks %d x %d, colour index %d, slots %d, %.2f ms",
      r.n[PS_O], nonRoot, r.n[PS_P], l, other, c, w, h, r.rt.idxN, g_nSnap, g_now() - t0);
  if (r.rt.idxN && r.rt.idxN != w * h) Log("colour index size %d is not w x h %d: index left as is (not rotated)", r.rt.idxN, w * h);
  // proof before the first write
  Pre pr; memset(&pr, 0, sizeof pr);
  for (int p = 0; p < PS_N; p++) if (r.items[p]) Precheck(r.items[p], r.n[p], win, (float)dx, (float)dz, -1, &pr);
  int rootOut = 0;  // physics drops a shape outside [0, root]
  if (dx || dz) for (int i = 0; i < r.n[PS_P]; i++) {
    float x = RF(r.items[PS_P][i].p + 0x10), z = RF(r.items[PS_P][i].p + 0x18);
    if (In(win, x, z) && (x + dx < 0 || x + dx > root || z + dz < 0 || z + dz > root)) rootOut++;
  }
  Log("precheck: exact %d, inexact %d, caught on the way back %d, outside the window %d, physics root %g m, outside the root after the step %d",
      pr.exact, pr.inexact, pr.caught, pr.outside, root, rootOut);
  { int bad = 0; DWORD first = 0;   // §8.8.34 safety net: a pond buffer the step would push past int16 quarter metres
    for (int i = 0; i < r.n[PS_T]; i++) { const Item& it = r.items[PS_T][i]; if (it.holder != H_POND || !In(win, RF(it.p + 0x230), RF(it.p + 0x234))) continue;
      if (!PondRangeOk(it.p, dx, dz)) { if (!bad++) first = it.p; } }
    if (bad) { Log("RESULT REFUSED pond-buffer-range: %d ponds would leave int16 quarter metres (first 0x%08lX; safety net); nothing written", bad, first); return -1; } }
  if (oneWay) { char ln[640]; LotAudit(r.items[PS_L], r.n[PS_L], win, dx, dz, RD(wm + 0xB0), ln, sizeof ln); Log("%s", ln); }   // I-058-5 / I-058-6
  // UH (rebase-uh.inl): world-lot tree, its polygons, lot entries; planned and proved here, before any write
  if (UhGate(rw, wm, R, win, (float)dx, (float)dz, oneWay, r.nDirs, r.items[PS_L], r.n[PS_L]) < 0) return -1;
  if (oneWay) {
    int stickers = 0; for (int i = 0; i < r.n[PS_T]; i++) stickers += r.items[PS_T][i].holder == H_ROAD && r.items[PS_T][i].a == 2;
    // R-9: plan and refusal logged; read-only (the strip stays unmapped unless proved)
    if (R9Gate(r.items[PS_L], r.n[PS_L], dx, dz, oneWay) == 1) {
      // G-621: the leaving column's cells and shapes are R-9's (teardown, then the build): proof again without them
      const int own = R9SplitShapes(r, win, (float)dx, (float)dz);
      g_nSnap = 0; int full2 = 0;
      for (int i = 0; i < 6; i++) full2 |= SnapTakePar(r.items[kSnapOrder[i]], r.n[kSnapOrder[i]], -1) < 0;
      if (full2) { Log("RESULT REFUSED snapshot-full (%d slots)", g_capSnap); return -1; }
      memset(&pr, 0, sizeof pr); g_preR9Own = 1;
      for (int p = 0; p < PS_N; p++) if (r.items[p]) Precheck(r.items[p], r.n[p], win, (float)dx, (float)dz, -1, &pr);
      g_preR9Own = 0;
      rootOut = 0;
      for (int i = 0; i < r.n[PS_P]; i++) {
        float x = RF(r.items[PS_P][i].p + 0x10), z = RF(r.items[PS_P][i].p + 0x18);
        if (In(win, x, z) && (x + dx < 0 || x + dx > root || z + dz < 0 || z + dz > root)) rootOut++;
      }
      Log("precheck R-9: leaving cells and %d of their shapes owned by the strip step; again: exact %d, inexact %d, outside the root after the step %d", own, pr.exact, pr.inexact, rootOut);
    }
    const char* pg = NULL; g_proveBypass = ProveGuard(&pg);
    if (g_r9Proven && !g_proveBypass) Log("PROVE bypass refused: %s", pg);
    char list[1536]; int un = Unmapped(otherBodies, ponds, stickers, list, sizeof list);
    g_proveBypass = 0;
    Log("precheck slide: dropped column items %d (parked objects' items leaving with the step %d, parked ids %d), unmapped holders %d%s%s", pr.dropped, pr.parked, g_nPark, un, un ? ": " : "", list);
    if (pr.dropped) {
      const Item* d = pr.firstDrop;
      Log("RESULT REFUSED dropped-column-occupied: %d items, first %s id 0x%016I64X; nothing written", pr.dropped, kHolder[d->holder], d->id);
      return -9;
    }
    // R-6: a graph changed since the last slide was rebuilt by EA (the stash refers to records that are gone); a pending
    // whole-graph rebuild already ran at the gate's start (§8.8.33)
    Fp fp = FpOf(R, w * h);
    if (g_fpSet && !FpSame(fp, g_fp)) {
      g_r6Seen++; g_fpSet = 0;
      Log("R-6: routing graph rebuilt since the last slide (table 0x%08lX -> 0x%08lX, records 0x%08lX -> 0x%08lX, hash %08lX -> %08lX)", g_fp.tab, fp.tab, g_fp.area, fp.area, g_fp.hash, fp.hash);
      SeamFreeAll("stale after an EA rebuild (R-6)");
    }
    SeamScan(R, w, h, &r.seamBad0, &r.seamAlias);
    // §8.8.32: G entries of the dropped column are erased in pass Rt (EA's primitives) and re-inserted by the rollback;
    // the refusal stays only for maps of unexpected shape (a walk failed or a count differs from the size field)
    int gs = 0, gr = 0, gb = 0, gShape = r.G ? GkCount(r.G, w, h, dx / 32, dz / 32, dx / 4, dz / 4, &gs, &gr, &gb) : 0;
    Log("precheck slide P3: seam bounds scan bad %d, aliasing %d; seam stash %d; G keys %s, in the dropped column (erased in pass Rt): shoreline %d, reverse shoreline %d, blocked %d%s",
        r.seamBad0, r.seamAlias, g_nSeam, r.G ? "on" : "off", gs, gr, gb, gShape < 0 ? ", map shape BAD" : "");
    if (gShape < 0) { Log("RESULT REFUSED grid-keys-in-dropped-column: G map of unexpected shape (walk or size field; safety net); nothing written"); return -13; }
    if (un) { Log("RESULT REFUSED one-way-unmapped: %d holders would stay in the old frame; nothing written", un); return -10; }
    if (oneWay == 2) { Log("RESULT CHECKED slide step (%d, %d): the precheck passes; nothing written (dry run)", dx, dz); return -11; }
  }
  if (pr.inexact || pr.caught || rootOut) {
    if (pr.first) Log("RESULT REFUSED binade: first %s id 0x%016I64X field +0x%X value %.9g (inexact %d, caught %d, root %d); nothing written",
                      kHolder[pr.first->holder], pr.first->id, pr.firstOff, pr.firstV, pr.inexact, pr.caught, rootOut);
    else Log("RESULT REFUSED physics-root: %d shapes would leave [0, %g]; nothing written", rootOut, root);
    return -5;
  }
  // T5 byte compare of a round trip: R's record area and the G maps hash the same after it
  DWORD hR0 = 0, hG0 = 0; int g0s = 0, g0b = 0;
  if (!oneWay && r.nDirs == 2) { hR0 = AreaHash(R); if (r.G) hG0 = GridHash(r.G, &g0s, &g0b); }
  // slices
  InterlockedExchange(&g_job, 0); g_lastFrame = -1; g_sameFrame = 0; g_sliceWorst = 0; g_sliceWorstPass = -1;
  r.camSkip = 0;
  UhFrameBlock();   // UH-4: no render frame interpolates the old frame ring while the slide runs
  const double tW = g_now(); g_cost.proofsMs = tW - g_cost.tProofs;
  int d = g_split ? SplitDriveS() : Drive();
  g_cost.writeMs = g_now() - tW;
  if (d == 1) UhFrameEnd(0);
  if (d == 1) { Log("RESULT REFUSED main-not-running: frame %ld frozen for %d ms before the first slice (%d frame moves before it); nothing written", Frame(), StillMs(r), g_refuseMoves); return -6; }
  // verify; the camera (main-thread state) was compared inside the L slice (AfterL)
  bool ran = r.done && !r.fault && !r.abortWhy && d == 0;
  const int kAllButCam = ((1 << H_N) - 1) & ~(1 << H_CAM);
  const double tV = g_now();
  int slots = 0, mis = ran ? VerifyPar(kAllButCam | 0x100, &slots) : 0;
  g_cost.verifyMs = g_now() - tV;
  mis += UhVerify(oneWay, ran, &slots);
  mis += r.camMis; slots += r.camSlots;
  if (ran && !oneWay && r.nDirs == 2) {
    int g1s = 0, g1b = 0; DWORD hR1 = AreaHash(R), hG1 = r.G ? GridHash(r.G, &g1s, &g1b) : 0;
    Log("bytes: routing records %08lX -> %08lX, G %s %08lX -> %08lX (shoreline %d -> %d, blocked %d -> %d): %s", hR0, hR1, r.G ? "keys" : "off", hG0, hG1, g0s, g1s, g0b, g1b,
        hR0 == hR1 && hG0 == hG1 ? "equal" : "DIFFER");
    if (hR0 != hR1 || hG0 != hG1) mis++;
    if (g_ttActive) {   // R-8: every terrain table, the cell models and G's payload as at the gate
      const DWORD h1 = TtHash();
      Log("terrain bytes: %08lX -> %08lX, shift (%d, %d): %s", g_tt.hash0, h1, g_ttShift[0], g_ttShift[1], h1 == g_tt.hash0 ? "equal" : "DIFFER");
      if (h1 != g_tt.hash0) { mis++; g_ttDiffer++; }
    }
  }
  LONG drops = (LONG)RD(tree + 0x14);
  if (drops != drops0) Log("ERROR physics tree drop count %ld -> %ld: %ld shapes left the tree", drops0, drops, drops - drops0);
  Log("gate out: %.2f ms, frames %ld, slices %d (main %d, sim %d, reposts %d), worst slice %.2f ms (pass %s), finish on sim %d", g_now() - t0, Frame() - f0, r.slices,
      r.slicesMain, r.simSlices, r.reposts, g_sliceWorst, g_sliceWorstPass >= 0 ? kPass[g_sliceWorstPass].tag : "-", r.simSlices > 0);
  if (g_mis > 20) Log("MISMATCH and %d more", g_mis - 20);
  Log("verify: slots %d, mismatches %d, physics drops %ld", slots, mis, drops - drops0);
  if (g_fcReset) Log("FindClosest: %ld marks, %ld cached search areas marked stale (FindClosestReset=1)", g_fcCalls, g_fcBlocks);
  Log("G-519: %ld closed-list rebuilds with footprint-hash clears, %ld skipped (W 0x%08X)", g_redoCalls, g_redoSkips, r.rt.W);
  const char* mode = oneWay ? "slide" : r.nDirs == 2 ? "roundtrip" : "identity";
  // R-9: the entered strip, one main-thread step after Verify; any failure is a FAIL with the rollback below
  if (ran && !mis && drops == drops0 && !r.workerWoke && oneWay && g_r9.n > 0) {
    if (r.nPFull) r.n[PS_P] = r.nPFull;   // G-621: the leaving shapes back in the list for R9Remap / R9Check
    r.stripStep = 1; r.done = 0; r.stripOk = 0;
    const int ds = Drive();
    r.stripStep = 0;
    if (ds != 0 || r.fault || r.abortWhy || !r.stripOk) {
      if (!r.abortWhy && !r.fault) r.abortWhy = ds == 2 ? "r9-strip-ceiling" : "r9-strip-build";
      Log("R-9 FAIL strip step: %s (built %d of %d cells)", r.fault ? "fault" : r.abortWhy, g_r9.built, g_r9.n);
      mis++;
    }
  }
  if (oneWay) Log("slide: routing chunks cleared %d (entered column empty, colours flooded), camera velocities zeroed %d", r.cleared, r.velZeroed);
  bool ok = ran && !mis && drops == drops0 && !r.workerWoke;
  int fb = 0;   // HoldFallback (docs/022 §8.8.30): the R-set runs before the commit, while the gate can still roll back
  if (ok && g_split && g_holdFb) {
    g_rRes = 1; InterlockedExchange(&g_fbTrig, 0); g_rFromSim0 = g_rFromSim;
    InterlockedExchange(&g_rWait, 1); InterlockedExchange(&g_rq, 1);
    fb = SplitAwaitR();
    InterlockedExchange(&g_rWait, 0);
    if (fb < 0) SetDamaged("split R stalled: the main thread stopped running the R-set");
    if (fb > 0) ok = false;
  }
  if (ok) {
    if (oneWay) {
      SeamCommit(); GkFree(); g_shift[0] += dx; g_shift[1] += dz; g_epoch++; g_fp = FpOf(R, w * h); g_fpSet = 1;
      RouteMarkChanged(rw);   // R is rotated: EA's next save must carry it
      Log("window: shift (%d, %d), epoch %ld, seam stash %d records (taken %ld, restored %ld, dropped %ld)", g_shift[0], g_shift[1], g_epoch, g_nSeam, g_seamTaken, g_seamRestored, g_seamDropped);
    }
    if (g_split && g_holdFb && g_damaged) { Log("RESULT FAIL %s step (%d, %d): S-set slid, R-set %s (damaged; do not save)", mode, dx, dz, fb < 0 ? "stalled" : "damaged"); return -99; }
    Log("RESULT PASS %s step (%d, %d) slots %d%s", mode, dx, dz, slots, !g_split ? "" : g_holdFb ? " (S-set; R-set done on the main thread)" : " (S-set; R-set handed to the main thread)");
    if (g_split && !g_holdFb) { g_rRes = 1; InterlockedExchange(&g_rq, 1); return 1; }   // the frame block ends with the R-set
    if (!g_split) UhFrameEnd(oneWay != 0 && g_uhFrame);   // FrameBlock=0: released at the run end, as before the hold
    return 1;
  }
  // FAIL: every snapshot value back, as one more slice under the same rules (HoldFallback: the R models written so far too)
  const char* fwhy = fb > 0 ? kFbName[fb] : r.fault ? "fault" : r.abortWhy ? r.abortWhy : d == 2 ? "ceiling" : r.workerWoke ? "route-worker-woke" : "mismatch";
  Log("rollback: %s at dir %d pass %s cursor %d", fwhy, r.dir, PassTag(), r.cursor);
  int mis0 = g_mis; r.rollingBack = 1;
  const double tR = g_now();
  g_fbRb = fb > 0;
  int rd = Drive();
  g_fbRb = false;
  bool rbOk = rd == 0 && r.rbOk && !r.rbFault;
  for (int i = 0; i < g_nSnap; i++) g_snap[i].want = g_snap[i].old;   // after a rollback every slot is its gate value
  int rs = 0, left = rbOk ? VerifyPar(kAllButCam | 0x100, &rs) : -1;
  g_cost.rbMs = g_now() - tR;
  if (g_mis - mis0 > 20) Log("MISMATCH and %d more", g_mis - mis0 - 20);
  Log("rollback %s: slots %d, mismatches after %d", rbOk ? "done" : rd == 2 ? "stopped at the ceiling" : r.rbFault ? "faulted" : "incomplete (lock)", rs, left);
  if (!rbOk || left) SetDamaged("rollback did not restore every value");
  UhFrameEnd(0);
  // a lock not taken by its deadline while the sim thread ran the slice: the main thread may be inside that lock's owner
  if (r.abortWhy && strstr(r.abortWhy, "lock") && r.simSlices) SetDamaged("lock timeout on the sim thread");
  if (r.fault) { Log("RESULT FAIL fault (damaged; do not save)"); return -99; }
  if (fb > 0 && rbOk && !left) { Log("rollback for the fallback (%s): S and R back at their gate values; the slide runs again under HoldMain", fwhy); return kFbRerun; }
  Log("RESULT FAIL %s step (%d, %d): %s, %d mismatches, %ld drops, rollback %s", mode, dx, dz, fwhy, mis, drops - drops0, rbOk && !left ? "clean" : "FAILED (damaged)");
  return 0;
}

// one line per run, always (Verbose=0): what the gate cost, by phase
static void CostLine(int res) {
  const RunState& r = g_r; double passes = 0;
  double pm[PS_N] = {}, sMs = 0;
  for (int d = 0; d < 2; d++) for (int p = 0; p < PS_N; p++) { passes += r.st[d][p].ms; pm[p] += r.st[d][p].ms; if (p != PS_V) sMs += r.st[d][p].ms; }
  Log("cost: result %d, wall %.2f ms, frames %ld, slices %d (main %d, sim %d), hold %s (wait %.2f ms), enumerate %.2f ms (%d walks), snapshot %.2f ms (%d slots), "
      "proofs %.2f ms, write %.2f ms (passes %.2f ms), verify %.2f ms, rollback %.2f ms, offload %d (snapshot %ld, verify %ld, redone %ld); "
      "objects %d shapes %d models %d lots+camera %d T %d bodies %d",
      res, g_now() - g_cost.t0, g_frame() - g_cost.f0, r.slices, r.slicesMain, r.simSlices, g_cost.held ? "held" : g_holdMain ? "not taken" : "off", g_cost.holdWaitMs,
      g_cost.enumMs, g_cost.walks, g_cost.snapMs, g_nSnap, g_cost.proofsMs, g_cost.writeMs, passes, g_cost.verifyMs, g_cost.rbMs, Parts() < 2 ? 0 : Parts(),
      g_parSnap, g_parVerify, g_parRedo, r.n[PS_O], r.n[PS_P], r.n[PS_V], r.n[PS_L], r.n[PS_T], r.n[PS_M]);
  // per class (docs/022 §8.8.26 table): S = every pass but V, R = V (+ the camera with SplitRender); hold = main held
  Log("cost classes: result %d, split %d, S %.2f ms (sim part %.2f wall, main job %.2f wall), R %.2f ms (wall %.2f, first frame %.2f, chunks %d, frames %d, models %d, mismatches %d, from sim %ld), "
      "passes O %.2f P %.2f V %.2f T %.2f Rt %.2f M %.2f L %.2f, snapshot %.2f, verify %.2f, rollback %.2f, hold %.2f ms, fallbacks %ld",
      res, g_split, sMs, g_sc.sSimMs, g_sc.sMainMs, pm[PS_V], g_sc.rMs, g_sc.rFirstMs, g_sc.rChunks, g_sc.rFrames, g_sc.rModels, g_sc.rMis, g_rFromSim,
      pm[PS_O], pm[PS_P], pm[PS_V], pm[PS_T], pm[PS_RT], pm[PS_M], pm[PS_L], g_cost.snapMs, g_cost.verifyMs, g_cost.rbMs, g_holdMs, g_fallbacks);
}
static int RunImpl(int dx, int dz, int oneWay) {
  if (!g_enabled || !g_shapeOk) { Log("RESULT REFUSED off"); return -1; }
  if (g_damaged) { Log("RESULT REFUSED damaged (an earlier fault or a failed rollback)"); return -1; }
  const char* why;
  if (!CheckStep(dx, dz, &why, oneWay)) { Log("RESULT REFUSED %s (dx %d dz %d)", why, dx, dz); return -1; }
  if (GetCurrentThreadId() != RD(kSimIdP)) { Log("RESULT REFUSED not-sim-thread"); return -1; }
  if (InterlockedExchange(&g_busy, 1)) { Log("RESULT REFUSED busy"); return -1; }
  int code; const char* w = Workers(&code);
  // a busy route / mono worker or a born page-in is a known, passing state: wait for it (bounded) instead of refusing;
  // the refusal stays only for a worker that does not go idle (safety net). The park request is held by Drain.
  double waited = 0;
  if (w && WorkerTransient(code)) { const double t0 = g_now(); while (w && WorkerTransient(code) && g_now() - t0 < kWorkerWaitMs) { Sleep(1); w = Workers(&code); } waited = g_now() - t0; }
  if (w) { Log("RESULT REFUSED %s%s", w, waited > 0 ? " (still busy after the bounded wait)" : ""); InterlockedExchange(&g_busy, 0); return code; }
  if (waited > 0) Log("workers: waited %.2f ms for a busy worker or page-in to finish", waited);
  Log("workers drained: route worker %s, mono worker %s, pagers: none in this build%s", g_park ? "parked (idle)" : "absent", g_monoOn ? "idle" : "off",
      g_park && !g_parkOwn ? " (park request held by another party)" : "");
  g_runs++;
  int r = -99;
  const int split0 = g_split, hold0 = g_holdMain;
  __try {
    T1(aPauseSet, kClock, 8);
    __try { r = Session(dx, dz, oneWay); }
    __except (Fault("gate", GetExceptionInformation())) { r = -99; Log("RESULT FAIL fault in the gate (damaged; do not save)"); }
    HoldRelease();
    if (r == kFbRerun) {   // HoldFallback (docs/022 §8.8.30): rolled back clean; the same slide once more under HoldMain
      const int fb = g_fbTrig;
      FreeRun(); R9Free();
      g_split = 0; g_holdMain = 1;
      __try { r = Session(dx, dz, oneWay); }
      __except (Fault("gate", GetExceptionInformation())) { r = -99; Log("RESULT FAIL fault in the gate (damaged; do not save)"); }
      HoldRelease();
      g_split = split0; g_holdMain = hold0;
      g_fallbacks++;
      Log("hold fallback: trigger %s, re-run under HoldMain: result %d, hold %.2f ms (fallbacks %ld)", kFbName[fb], r, g_holdMs, g_fallbacks);
    }
    if (!g_rq) CostLine(r);   // split: the cost line comes at the R-set end (main thread)
  } __finally {  // any exception type: unpause, free, not busy
    HoldRelease();
    g_split = split0; g_holdMain = hold0;
    T1(aPauseClear, kClock, 8);
    if (!g_rq) FreeRun();   // split: g_r belongs to the main thread's R-set until its end (SplitEnd frees it)
    R9Free();
    InterlockedExchange(&g_busy, 0);
  }
  if (g_r7On) R7Counters("run end");
  TtCounters("run end");
  R9Counters("run end");
  return r;
}

// ---- offline self-check of the driver: a fake main thread that runs posted jobs while the frame counter stands still ----

// The fake frame moves with each job the fake main thread runs until the first write, then stands still (docs/052 §4):
// the game's frame counter moves on its own, so "frozen" must not depend on when this thread gets the CPU. In the game
// the self-check runs at startup, where a new thread waits for the loader lock and the CPU is busy: a fixed frame from
// the start made a late first slice look like a frozen main thread before the first write (refuse, check FAIL).
// The fake frame is only set between passes while the fake thread is idle (g_fakeBusy 0 with g_fakeMainOn 0), and only
// moved by that thread with interlocked calls: no store races an increment of the pass before.
static HANDLE g_fakeMainEv, g_fakeStartedEv;
static volatile LONG g_fakeMainOn, g_fakeMainQuit, g_fakeRuns, g_fakeFrame, g_fakeStartDelayMs, g_fakeBusy, g_fakeLatePending, g_fakeLateMs;
static LONG FakeFrame() { return InterlockedCompareExchange(&g_fakeFrame, 0, 0); }
static int FakePost() { SetEvent(g_fakeMainEv); return 1; }
static int FakePostInline() { RcRun(&g_rc, NULL); return 1; }   // EA's dispatch with no script thread: the job runs on the poster
static DWORD WINAPI FakeMain(LPVOID) {
  if (g_fakeStartDelayMs) Sleep(g_fakeStartDelayMs);  // self-check of the start wait: a thread that starts late
  SetEvent(g_fakeStartedEv);
  while (!g_fakeMainQuit) if (WaitForSingleObject(g_fakeMainEv, 5) == WAIT_OBJECT_0) {
    InterlockedExchange(&g_fakeBusy, 1);   // set before g_fakeMainOn is read: the pass reset waits for 0
    if (g_fakeMainOn) {
      if (InterlockedExchange(&g_fakeLatePending, 0)) Sleep(g_fakeLateMs);  // a late first slice: the frame stands still meanwhile
      InterlockedIncrement(&g_fakeRuns);
      if (!g_r.wrote) InterlockedIncrement(&g_fakeFrame);
      RcRun(&g_rc, NULL);
    }
    InterlockedExchange(&g_fakeBusy, 0);
  }
  return 0;
}
static void SelfCheckDrive(const Item* objItems, int nObj, const Win& w) {
  double (*now0)() = g_now; LONG (*fr0)() = g_frame; int (*po0)() = g_post; int sm0 = g_sliceMs, fb0 = g_fallbackMs, fs0 = g_firstSliceMs;
  if (!g_qpf.QuadPart) QueryPerformanceFrequency(&g_qpf);
  g_now = QpcNow; g_frame = FakeFrame; g_post = FakePost; g_sliceMs = 1; g_fallbackMs = 50; g_firstSliceMs = 400;
  if (!g_ev) g_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
  g_fakeMainEv = CreateEventW(NULL, FALSE, FALSE, NULL); g_fakeStartedEv = CreateEventW(NULL, TRUE, FALSE, NULL); g_fakeMainQuit = 0;
  g_fakeStartDelayMs = 2 * g_fallbackMs;  // starts later than the fallback: the wait below must cover it
  HANDLE t = CreateThread(NULL, 0, FakeMain, NULL, 0, NULL);
  const bool started = t && WaitForSingleObject(g_fakeStartedEv, 10000) == WAIT_OBJECT_0;
  Chk(started, "driver: the fake main thread starts within 10 s");
  // k 5: HoldMain: the fake main thread takes the hold, runs every slice from the kick, no frame between; k 6: no main
  // thread: the hold is refused after FirstSliceMs and the job taken back; k 7: a dispatch that runs the job inline on
  // the asking thread (EA's single-thread mode): refused at once, never held
  for (int k = 0; k < 8 && started; k++) {
    // k 0: the main thread runs jobs; once a slice wrote the frame never moves (give-backs); k 1: it runs nothing before
    // the first write; k 2: no main thread, a write already done and pass V next: the fallback must not run V on the sim thread;
    // k 3: a live main thread whose first slice starts 150 ms late (3 x FallbackMs, under FirstSliceMs) with the frame still
    // meanwhile: runs, no refusal; k 4: the same with FirstSliceMs 0 (the old rule): refused, so k 3 tells the rules apart
    InterlockedExchange(&g_fakeMainOn, 0);
    while (InterlockedCompareExchange(&g_fakeBusy, 0, 0)) Sleep(1);   // the fake thread is idle: no increment can race the reset
    ResetEvent(g_fakeMainEv);
    ResetRun(); RunState& r = g_r;
    InterlockedExchange(&g_fakeFrame, 777);
    g_firstSliceMs = k == 4 ? 0 : 400; g_fakeLateMs = 3 * g_fallbackMs; InterlockedExchange(&g_fakeLatePending, k >= 3);
    r.nDirs = 2; r.win[0] = w; r.d[0][0] = 32; r.win[1] = Moved(w, 32, 0); r.d[1][0] = -32;
    r.items[PS_O] = (Item*)objItems; r.n[PS_O] = nObj;
    if (k == 2) { r.items[PS_V] = (Item*)objItems; r.n[PS_V] = 1; r.step = PS_V; r.wrote = 1; }
    SnapTake(objItems, nObj, -1);
    InterlockedExchange(&g_job, 0); g_lastFrame = -1; g_sameFrame = 0; g_fakeRuns = 0; InterlockedExchange(&g_fakeMainOn, k == 0 || (k >= 3 && k != 6));
    int hold = 2; double hw = 0; LONG fh = 0;
    if (k == 7) g_post = FakePostInline;
    if (k >= 5) { hold = HoldTake(&hw); fh = FakeFrame(); }
    if (k == 7) g_post = FakePost;
    double t0 = QpcNow(); int d = k >= 6 ? -1 : Drive(); double ms = QpcNow() - t0;
    const LONG fEnd = FakeFrame();
    if (k >= 5) HoldRelease();
    if (k == 5) {
      int vs = 0;
      Chk(hold == 1 && d == 0 && r.done && r.simSlices == 0 && r.slicesMain >= 1 && r.reposts == 0 && fEnd == fh && ms < 5000, "hold: the held main thread runs every slice from the kick, no frame between, no fallback");
      Chk(Verify(1 << H_OBJ, &vs) == 0 && vs > 0, "hold: round trip exact under the hold");
    } else if (k == 6) {
      Chk(hold == 0 && g_hold == 0 && hw >= 395 && r.slices == 0, "hold: no main thread: refused after FirstSliceMs, the job taken back, nothing run");
    } else if (k == 7) {
      Chk(hold == -1 && g_hold == 0 && r.slices == 0, "hold: a job run inline on the asking thread is refused, never held");
    } else if (k == 0) {
      int vs = 0;
      Chk(d == 0 && r.done && r.simSlices > 0 && r.slicesMain >= 1 && g_fakeRuns > 1 && ms < 5000, "driver: frozen frame with give-backs falls back to the sim thread and ends");
      Chk(Verify(1 << H_OBJ, &vs) == 0 && vs > 0, "driver: round trip exact after the fallback");
    } else if (k == 2) {
      Chk(d == 0 && r.abortWhy && !strcmp(r.abortWhy, "main-only-pass-on-sim") && r.simSlices == 0 && r.st[0][PS_V].slices == 0,
          "driver: the sim-thread fallback stops before V (main-thread writers) and asks for a rollback");
    } else if (k == 3) {
      Chk(d == 0 && r.done && r.slicesMain >= 1 && ms < 5000, "driver: a late first slice on a live main thread (frame still 150 ms) runs, not refused");
    } else if (k == 4) {
      Chk(d == 1 && !r.wrote && r.slices == 0, "driver: the same late first slice with FirstSliceMs 0 is refused (the old rule)");
    } else {
      Chk(d == 1 && !r.wrote && r.slices == 0 && g_job == 3 && ms >= 395 && g_refuseMoves == 0,
          "driver: no main thread before the first write refuses after FirstSliceMs (frame never moved), nothing written");
    }
  }
  InterlockedExchange(&g_fakeMainOn, 0); g_fakeMainQuit = 1; if (t) { WaitForSingleObject(t, 2000); CloseHandle(t); }
  CloseHandle(g_fakeMainEv); g_fakeMainEv = NULL; CloseHandle(g_fakeStartedEv); g_fakeStartedEv = NULL; g_fakeStartDelayMs = 0;
  InterlockedExchange(&g_job, 0); ResetRun();
  g_now = now0; g_frame = fr0; g_post = po0; g_sliceMs = sm0; g_fallbackMs = fb0; g_firstSliceMs = fs0;
}

// HoldFallback (docs/022 §8.8.30): case 0 no trigger; 1..5 ForceFallback=n; 6 a real R-from-sim call; 7 a real list change
// (a model erased after the first chunk). Each: the R-set ends with its trigger, the rollback puts every listed model back
// to its gate value (the erased one is never written again), and pass V again under the hold (fake main thread) equals
// the serial pass V. Then HoldFallback=0 with a writer that drops writes: damaged, as before.
static void FakeModelDrop(DWORD, const float*) {}
static void SelfCheckHoldFallback() {
  double (*now0)() = g_now; LONG (*fr0)() = g_frame; int (*po0)() = g_post; int sm0 = g_sliceMs, fb0 = g_fallbackMs, fs0 = g_firstSliceMs;
  void (*mw)(DWORD, const float*) = g_modelWrite; bool (*im)() = g_isMain; const DWORD sp = g_rSomPP, cp = g_rCamPP; const int bud = g_splitBudgetMs, hf = g_holdFb, ff = g_forceFb;
  const LONG rfs = g_rFromSim, rfs0 = g_rFromSim0;   // case 6 makes a fake off-main SplitTick; ForceFallback is read from the ini before the self-check: keep both live values
  if (!g_qpf.QuadPart) QueryPerformanceFrequency(&g_qpf);
  g_now = QpcNow; g_frame = FakeFrame; g_post = FakePost; g_sliceMs = 1; g_fallbackMs = 50; g_firstSliceMs = 400;
  g_modelWrite = FakeModelWrite; g_isMain = FakeIsMain; g_splitBudgetMs = 1;
  if (!g_ev) g_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
  g_fakeMainEv = CreateEventW(NULL, FALSE, FALSE, NULL); g_fakeStartedEv = CreateEventW(NULL, TRUE, FALSE, NULL); g_fakeMainQuit = 0; g_fakeMainOn = 0;
  HANDLE th = CreateThread(NULL, 0, FakeMain, NULL, 0, NULL);
  const bool started = th && WaitForSingleObject(g_fakeStartedEv, 10000) == WAIT_OBJECT_0;
  Chk(started, "fallback: the fake main thread starts");
  const int NM = 600; BYTE* som = Z(0x1040); BYTE* models = Z((size_t)NM * 0x220); float* gate = (float*)calloc(NM * 2, sizeof(float)); float* ser = (float*)calloc(NM * 2, sizeof(float));
  static DWORD somP, camP; somP = A(som); camP = 0; g_rSomPP = A(&somP); g_rCamPP = A(&camP);
  auto link = [&](int i) { BYTE* m = models + i * 0x220; DWORD b = (7000 + i) % 0x409; *(DWORD*)(m + 8) = *(DWORD*)(som + 4 + 4 * b); *(DWORD*)(som + 4 + 4 * b) = A(m + 8); };
  auto unlink = [&](int i) { BYTE* m = models + i * 0x220; DWORD* at = (DWORD*)(som + 4 + 4 * ((7000 + i) % 0x409));
    while (*at && *at != A(m + 8)) at = (DWORD*)(DWORD_PTR)*at; if (*at) *at = *(DWORD*)(m + 8); };
  for (int i = 0; i < NM; i++) {
    BYTE* m = models + i * 0x220; *(DWORD*)(m + 0x10) = 7000 + i;
    float* mat = (float*)(m + 0x80); mat[0] = mat[5] = mat[10] = mat[15] = 1.0f;
    mat[12] = gate[2 * i] = 100.0f + (i % 30) * 11.5f; mat[14] = gate[2 * i + 1] = 200.0f + (i / 30) * 7.25f;
    link(i);
  }
  const Win w = { 0, 512, 0, 512 };
  auto plan = [&]() { ResetRun(); g_r.nDirs = 1; g_r.oneWay = 1; g_r.win[0] = w; g_r.d[0][0] = 64; g_r.d[0][1] = -32; g_r.win[1] = Moved(w, 64, -32); g_r.d[1][0] = -64; g_r.d[1][1] = 32; };
  auto at = [&](int i) { return (const float*)(models + i * 0x220 + 0x80); };
  auto passV = [&]() { int att = 0; Item* v = (Item*)calloc(NM + 1, sizeof(Item)); g_r.items[PS_V] = v; g_r.n[PS_V] = EnumModels(A(som), v, NM, &att); g_passMask = 1 << PS_V; return v; };
  plan(); { Item* v = passV(); Slice(0); free(v); } g_passMask = (1 << PS_N) - 1;
  for (int i = 0; i < NM; i++) { ser[2 * i] = at(i)[12]; ser[2 * i + 1] = at(i)[14]; float* mat = (float*)at(i); mat[12] = gate[2 * i]; mat[14] = gate[2 * i + 1]; }
  for (int t = 0; t <= 7 && started; t++) {
    char what[160];
    plan(); g_sc = SplitCost(); g_holdFb = 1; g_forceFb = t <= 5 ? t : 0; InterlockedExchange(&g_fbTrig, 0); g_rFromSim0 = g_rFromSim;
    InterlockedExchange(&g_rWait, 1); InterlockedExchange(&g_rq, 1);
    if (t != 5) {
      g_now = SlowNow; g_fakeIsMain = true; int ticks = 0;
      while (g_rq && ticks < 1000) {
        SplitTick(); ticks++;
        if (ticks == 1 && t == 6) { g_fakeIsMain = false; SplitTick(); g_fakeIsMain = true; }
        if (ticks == 1 && t == 7) unlink(0);   // the model nearest the camera point: written in the first chunk
      }
      g_now = QpcNow;
    }
    const int want = t == 6 ? 2 : t == 7 ? 3 : t;
    const int fb = SplitAwaitR();
    InterlockedExchange(&g_rWait, 0);
    int moved = 0; for (int i = 0; i < NM; i++) moved += Bits(at(i)[12]) != Bits(gate[2 * i]) || Bits(at(i)[14]) != Bits(gate[2 * i + 1]);
    sprintf(what, "fallback %d: the R-set ends with trigger %s (%s)", t, kFbName[want], t == 0 ? "none, run complete" : t == 5 ? "never started, nothing written" : "after some writes");
    Chk(fb == want && !g_rq && (t == 5 ? moved == 0 : t == 0 ? moved > 0 : moved > 0 && (t == 3 || t == 7 || moved < NM)), what);
    bool same = true;
    if (t) {
      g_fbRb = true; const int rb = RollbackBody(); g_fbRb = false;
      bool back = rb == 1 && g_r.n[PS_V] == (t == 7 ? NM - 1 : t == 5 ? 0 : NM);
      for (int i = t == 7 ? 1 : 0; i < NM; i++) back &= Bits(at(i)[12]) == Bits(gate[2 * i]) && Bits(at(i)[14]) == Bits(gate[2 * i + 1]);
      sprintf(what, "fallback %d: the rollback puts every listed model back to its gate value%s", t, t == 7 ? " (the erased one never written again)" : "");
      Chk(back, what);
      free(g_items[3]); g_items[3] = NULL;
      plan(); Item* v = passV();
      InterlockedExchange(&g_fakeMainOn, 1); InterlockedExchange(&g_job, 0); g_lastFrame = -1; g_sameFrame = 0;
      double hw = 0; const int hold = HoldTake(&hw); const int d = hold == 1 ? Drive() : -1; HoldRelease();
      InterlockedExchange(&g_fakeMainOn, 0);
      while (InterlockedCompareExchange(&g_fakeBusy, 0, 0)) Sleep(1);
      sprintf(what, "fallback %d: pass V again completes under the hold (main thread only)", t);
      Chk(hold == 1 && d == 0 && g_r.done && g_r.simSlices == 0 && g_r.slicesMain >= 1, what);
      free(v);
    } else { free(g_items[3]); g_items[3] = NULL; }
    for (int i = 0; i < NM; i++) same &= Bits(at(i)[12]) == Bits(ser[2 * i]) && Bits(at(i)[14]) == Bits(ser[2 * i + 1]);
    sprintf(what, "fallback %d: R result equals the serial pass V", t);
    Chk(same, what);
    if (t == 7) link(0);
    for (int i = 0; i < NM; i++) { float* mat = (float*)at(i); mat[12] = gate[2 * i]; mat[14] = gate[2 * i + 1]; }
    g_passMask = (1 << PS_N) - 1; ResetRun();
  }
  Chk(g_forceFb == 0, "fallback: ForceFallback fires once");
  // HoldFallback=0: an R write that does not land after its retry marks the session damaged (no fallback)
  { plan(); g_sc = SplitCost(); g_holdFb = 0; g_modelWrite = FakeModelDrop; const LONG sd = g_damaged, dm0 = g_rDamaged; g_damaged = 0;
    InterlockedExchange(&g_fbTrig, 0); InterlockedExchange(&g_rq, 1); g_now = SlowNow; g_fakeIsMain = true; int ticks = 0;
    while (g_rq && ticks < 1000) { SplitTick(); ticks++; }
    g_now = QpcNow;
    Chk(!g_rq && g_rDamaged == dm0 + 1 && g_damaged == 1 && g_fbTrig == 0, "fallback: HoldFallback=0 keeps today's rule (an R write that did not land: damaged)");
    g_damaged = sd; g_modelWrite = FakeModelWrite; ResetRun(); }
  InterlockedExchange(&g_fakeMainOn, 0); g_fakeMainQuit = 1; if (th) { WaitForSingleObject(th, 2000); CloseHandle(th); }
  CloseHandle(g_fakeMainEv); g_fakeMainEv = NULL; CloseHandle(g_fakeStartedEv); g_fakeStartedEv = NULL;
  InterlockedExchange(&g_job, 0); InterlockedExchange(&g_hold, 0);
  free(gate); free(ser); _aligned_free(som); _aligned_free(models); ResetRun();
  g_now = now0; g_frame = fr0; g_post = po0; g_sliceMs = sm0; g_fallbackMs = fb0; g_firstSliceMs = fs0;
  g_modelWrite = mw; g_isMain = im; g_rSomPP = sp; g_rCamPP = cp; g_splitBudgetMs = bud; g_holdFb = hf; g_forceFb = ff; g_rFromSim = rfs; g_rFromSim0 = rfs0;
}

// ---- internal calls (cdecl) ----

static void Str(const void* ms, char* out, size_t cap) {  // EA MonoString {vtable, length, UTF-16 at +8}
  out[0] = 0; if (!ms) return;
  int n = *(const int*)((const BYTE*)ms + 4); const wchar_t* s = (const wchar_t*)((const BYTE*)ms + 8);
  size_t k = 0; for (int i = 0; i < n && k + 1 < cap; i++) out[k++] = s[i] < 128 ? (char)s[i] : '_';
  out[k] = 0;
}
static int __cdecl IcVersion() { return g_enabled && g_shapeOk ? RB_VERSION : 0; }
static void __cdecl IcLog(const void* line) { char s[512]; Str(line, s, sizeof s); Log("%s", s); }
static int __cdecl IcDrain(int op) { int r = -99; __try { r = DrainImpl(op); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -99; } return r; }
static int __cdecl IcRun(int dx, int dz) { return RunImpl(dx, dz, 0); }
// check 1: dry run (lists and precheck, nothing written), -11 when the slide would run
static int __cdecl IcSlide(int dx, int dz, int check) { return RunImpl(dx, dz, check ? 2 : 1); }
// the window box in metres (0 x0, 1 x1, 2 z0, 3 z1) for the script half's household and paging checks; 0 with no world
static float __cdecl IcWindow(int i) {
  DWORD wm = RD(kWorldMgrPP), rw = RD(kRoutingWorldPP);
  if (i == 4 || i == 5) return (float)g_shift[i - 4];   // P3: the window shift (metres), 6 the epoch, 7 the seam stash
  if (i == 6) return (float)g_epoch;
  if (i == 7) return (float)g_nSeam;
  if (i == 8) return g_stripBuild && g_terrainSlide ? 1.0f : 0.0f;   // R-9: the script half classifies leaving-strip lots
  if (i == 9) return g_lotCells ? 1.0f : 0.0f;
  if (i == 10) return (float)g_rdRegistry;   // §8.8.29 script half switches
  if (i == 11) return (float)g_blackSkipMs;   // [Rebase] LotCells (docs/058 option C): the script half tests lot footprints
  if (!wm || !rw || i < 0 || i > 3) return 0.0f;
  int w = (int)RD(rw + 0x54), h = (int)RD(rw + 0x58);
  float ox = RF(wm + 0xB4), oz = RF(wm + 0xB8);
  float v[4] = { ox, ox + 32.0f * w, oz, oz + 32.0f * h };
  return v[i];
}
static int __cdecl IcDamaged() { return (int)g_damaged; }
// window in the sidecar (P3): op 0 at the save gate, 1 / 2 after EA's save (ok / failed), check after a world load;
// key = ParkCore.PlaceKey(game guid, save id), ticks and witness name the save (F1, G-630)
static int __cdecl IcWindowSave(int op, const void* key, u64 ticks, const void* wit) { char k[32], w[48]; Str(key, k, sizeof k); Str(wit, w, sizeof w); int r = 9; __try { r = WindowSaveImpl(op, k, ticks, w); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -99; } return r; }
// R-9 reference half of the live comparison: read-only hashes of the loaded world's cells (rebase-strip-move.inl)
static int __cdecl IcStripHash(int x0, int z0, int x1, int z1, int ox, int oz) {
  int r = -9; __try { r = R9HashRef(R7OwnerLive(RD(kWorldMgrPP)), x0, z0, x1, z1, ox, oz); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -99; }
  Log("R-9 striphash [%d, %d) x [%d, %d) minus (%d, %d): %d", x0, x1, z0, z1, ox, oz, r);
  return r;
}
static int __cdecl IcWindowCheck(const void* key, u64 ticks, const void* wit) { char k[32], w[48]; Str(key, k, sizeof k); Str(wit, w, sizeof w); int r = 9; __try { r = WindowCheckImpl(k, ticks, w); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -99; } return r; }
// window restore, test only (WindowRestore=1 and StripProve=1): the next window save writes this shift (rebase-wr.inl)
// §8.8.37: op 0 clear the parked ids, 1 add id (count, -1 full), 2 the count the loaded save's sidecar named, 3 that
// list's id at index id (0 past the end)
static __int64 __cdecl IcParked(int op, u64 id) {
  if (op == 0) { g_nPark = 0; return 0; }
  if (op == 1) return ParkAdd(id);
  if (op == 2) return g_nParkLoad;
  if (op == 3) return id < (u64)g_nParkLoad ? (__int64)g_parkLoad[(int)id] : 0;
  return -1;
}
static int __cdecl IcWindowPlant(int dx, int dz) { int r = -9; __try { r = WrPlant(dx, dz); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -99; } return r; }

// camera: read again right before L of direction 0, compared right after L of the last direction, both in one slice
static void AfterL() { int s = 0; g_r.camMis = Verify(1 << H_CAM, &s); g_r.camSlots = s; }
static void BeforeL() {
  SnapReread(H_CAM);
  Pre pr; memset(&pr, 0, sizeof pr);
  int nL = g_r.n[PS_L];
  Precheck(g_r.items[PS_L], nL, g_r.win[0], g_r.d[0][0], g_r.d[0][1], H_CAM, &pr);
  if (pr.inexact || pr.caught) { g_r.camSkip = 1; Log("camera: %d inexact, %d caught after the frames since the gate: camera left unshifted this run", pr.inexact, pr.caught); }
}

static DWORD WINAPI Boot(LPVOID) {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_dir); ini[MAX_PATH - 1] = 0;
  _snwprintf(g_s3ini, MAX_PATH, L"%sts3native.ini", g_dir); g_s3ini[MAX_PATH - 1] = 0;
  int en = (int)GetPrivateProfileIntW(L"Rebase", L"Enable", 0, ini);
  g_sliceMs = (int)GetPrivateProfileIntW(L"Rebase", L"SliceMs", 8, ini);
  g_fallbackMs = (int)GetPrivateProfileIntW(L"Rebase", L"FallbackMs", 200, ini);
  g_firstSliceMs = (int)GetPrivateProfileIntW(L"Rebase", L"FirstSliceMs", 2000, ini);
  g_verbose = (int)GetPrivateProfileIntW(L"Rebase", L"Verbose", 0, ini);
  g_fcReset = (int)GetPrivateProfileIntW(L"Rebase", L"FindClosestReset", 0, ini) == 1;
  g_inferred = (int)GetPrivateProfileIntW(L"Rebase", L"InferredSlots", 0, ini) == 1;
  g_gridKeys = (int)GetPrivateProfileIntW(L"Rebase", L"GridKeys", 0, ini) == 1;
  g_cellKeys = (int)GetPrivateProfileIntW(L"Rebase", L"CellKeys", 0, ini) == 1;
  g_terrainSlide = (int)GetPrivateProfileIntW(L"Rebase", L"TerrainSlide", 0, ini) == 1;
  g_stripBuild = (int)GetPrivateProfileIntW(L"Rebase", L"StripBuild", 0, ini) == 1;
  g_lotCells = (int)GetPrivateProfileIntW(L"Rebase", L"LotCells", 0, ini) == 1;
  g_rdRegistry = (int)GetPrivateProfileIntW(L"Rebase", L"RdRegistry", 0, ini); if (g_rdRegistry < 0 || g_rdRegistry > 2) g_rdRegistry = 0;
  g_blackSkipMs = (int)GetPrivateProfileIntW(L"Rebase", L"BlackLayerSkipMs", 0, ini); if (g_blackSkipMs < 0 || g_blackSkipMs > 1000) g_blackSkipMs = 0;
  g_holdMain = (int)GetPrivateProfileIntW(L"Rebase", L"HoldMain", 0, ini) == 1;
  g_offload = (int)GetPrivateProfileIntW(L"Rebase", L"Offload", 0, ini);
  g_split = (int)GetPrivateProfileIntW(L"Rebase", L"SplitRender", 0, ini) == 1;
  g_splitBudgetMs = (int)GetPrivateProfileIntW(L"Rebase", L"SplitBudgetMs", 2, ini);
  if (g_splitBudgetMs < 1) g_splitBudgetMs = 1; if (g_splitBudgetMs > 16) g_splitBudgetMs = 16;
  if (g_offload < 0) g_offload = 0; if (g_offload > 8) g_offload = 8;
  g_holdFb = (int)GetPrivateProfileIntW(L"Rebase", L"HoldFallback", 0, ini) == 1;
  g_forceFb = (int)GetPrivateProfileIntW(L"Rebase", L"ForceFallback", 0, ini);
  if (g_forceFb < 0 || g_forceFb > 5) g_forceFb = 0;
  GetPrivateProfileStringW(L"Rebase", L"StripPack", L"", g_r9Pack, MAX_PATH, ini);
  R9PackPath();   // a bare set name: the pack under the user's game folder (rebase-strip.inl)
  g_r9Proven = (int)GetPrivateProfileIntW(L"Rebase", L"StripProve", 0, ini) == 1;   // test only (the live comparison job)
  g_kitRelease = (int)GetPrivateProfileIntW(L"Kit", L"Release", 0, ini) == 1;
  if (g_forceFb && g_kitRelease) { Log("ForceFallback=%d refused: [Kit] Release=1 (test only)", g_forceFb); g_forceFb = 0; }
  if (g_r9Proven) Log("PROVE: StripProve=1 (TEST ONLY: generated Atlas test worlds; unmapped entries effects / window-restore / g-footprint may be bypassed)%s", g_kitRelease ? "; [Kit] Release=1: every bypass refused" : "");
  if (g_sliceMs < 0) g_sliceMs = 0; if (g_sliceMs > 50) g_sliceMs = 50;
  if (g_fallbackMs < 50) g_fallbackMs = 50;
  if (en != 1) { Log("off (Enable=%d)", en); return 0; }
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  g_img = (DWORD_PTR)img;
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (stamp != kHostStamp || size != kHostSize) { Log("SKIP not TS3W.exe Steam 1.67 (link stamp 0x%08X, image size 0x%08X); EA 1.69 is not mapped", stamp, size); return 0; }
  const char* first; int ok = ShapeCheck(&first);
  if (ok != kShapeN + 1) { Log("SKIP shape %d/%d, first mismatch: %s (detoured by ts3native:%s)", ok, kShapeN + 1, first, g_detoured[0] ? g_detoured : " none"); return 0; }
  if (!SelfCheck()) { Log("SKIP self-check failed (first: %s)", g_firstFail); return 0; }
  QueryPerformanceFrequency(&g_qpf);
  g_beforeL = BeforeL; g_afterL = AfterL;
  g_now = QpcNow; g_reinsert = EaReinsert; g_lotMoved = EaLotMoved; g_lockEnter = EaLockEnter; g_lockLeave = EaLockLeave;
  g_modelWrite = EaModelWrite; g_elemFix = EaElemFix; g_flood = EaFlood; g_closedInit = EaClosedInit; g_fpClear = EaFpClear;
  g_gkRbErase = (void(__cdecl*)(DWORD, DWORD))(DWORD_PTR)0x004E0E20; g_gkRbInsert = (void(__cdecl*)(DWORD, DWORD, DWORD, int))(DWORD_PTR)0x004E0C40;
  { int rb = 0; for (int i = 0; i < (int)(sizeof kShapeRebuild / sizeof kShapeRebuild[0]); i++) rb += Readable(kShapeRebuild[i].a, kShapeRebuild[i].n) && !memcmp((const void*)(DWORD_PTR)kShapeRebuild[i].a, kShapeRebuild[i].b, kShapeRebuild[i].n);
    g_eaRebuild = rb == (int)(sizeof kShapeRebuild / sizeof kShapeRebuild[0]) ? EaRebuild : NULL;
    Log("R-6: whole-graph rebuild 0x8349C0 sites %d/%d (%s)", rb, (int)(sizeof kShapeRebuild / sizeof kShapeRebuild[0]), g_eaRebuild ? "a pending rebuild runs before a slide" : "off: a pending rebuild refuses the slide"); }
  { int ps = 0; for (int i = 0; i < (int)(sizeof kPondSites / sizeof kPondSites[0]); i++) ps += Readable(kPondSites[i].a, kPondSites[i].n) && !memcmp((const void*)(DWORD_PTR)kPondSites[i].a, kPondSites[i].b, kPondSites[i].n);
    g_pondFix = ps == (int)(sizeof kPondSites / sizeof kPondSites[0]) ? EaPondFix : NULL;
    Log("ponds: follow-up sites %d/%d (%s)", ps, (int)(sizeof kPondSites / sizeof kPondSites[0]), g_pondFix ? "clamp, surface buffer and scene entry follow a slide" : "off: a one-way slide with ponds is refused"); }
  g_gkAlloc = EaGkAlloc; g_gkFree = (void(__cdecl*)(DWORD))(DWORD_PTR)aEaFree; g_gkBlkErase = EaBlkErase; g_gkBlkInsert = EaBlkInsert;   // §8.8.32
  g_rcVt[0] = aAddRef; g_rcVt[1] = aRelease; g_rcVt[2] = (DWORD)(DWORD_PTR)RcDtor; g_rcVt[3] = aQuery; g_rcVt[4] = (DWORD)(DWORD_PTR)RcRun;
  g_rc.vt = g_rcVt; g_rc.ref = 1;                // our own reference: EA's Release never reaches 0
  g_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
  g_shapeOk = 1;
  {
    int gOk = 0;
    for (int i = 0; i < (int)(sizeof kShapeGrid / sizeof kShapeGrid[0]); i++) gOk += Readable(kShapeGrid[i].a, kShapeGrid[i].n) && !memcmp((const void*)(DWORD_PTR)kShapeGrid[i].a, kShapeGrid[i].b, kShapeGrid[i].n);
    g_gridShape = gOk == (int)(sizeof kShapeGrid / sizeof kShapeGrid[0]);
    BYTE* stub = NULL; int lh = Readable(aLoadWorld, 8) ? EntryHook(aLoadWorld, kLoadEntry, 6, OnLoadWorld, &stub) : 0;
    g_loadHookOn = lh == 1;
    int r7 = 0;
    for (int i = 0; i < kR7N; i++) r7 += Readable(kR7[i].a, kR7[i].n) && !memcmp((const void*)(DWORD_PTR)kR7[i].a, kR7[i].b, kR7[i].n);
    Log("P3: load hook 0xC6CF80 %s; G map sites %d/%d (GridKeys=%d%s); R-7 key sites %d/%d match (CellKeys=%d); InferredSlots=%d",
        lh == 1 ? "on" : lh == 0 ? "SKIP shape" : "SKIP memory", gOk, (int)(sizeof kShapeGrid / sizeof kShapeGrid[0]), g_gridKeys,
        g_gridKeys && !g_gridShape ? ", off: shape" : "", r7, kR7N, g_cellKeys, g_inferred);
    if (g_terrainSlide && (!g_cellKeys || !g_gridKeys || !g_gridShape)) { Log("R-8 off: TerrainSlide=1 needs CellKeys=1 and GridKeys=1 (G shape %s); terrain tables not moved", g_gridShape ? "ok" : "bad"); g_terrainSlide = 0; }
    g_r7Sites = kR7N + (g_terrainSlide ? 1 : 0);   // R-8: site H joins the R-7 install (all eight or none)
    Log("RdRegistry=%d BlackLayerSkipMs=%d (docs/022 §8.8.29: script Rd by the registry, black layer skipped under N ms)", g_rdRegistry, g_blackSkipMs);
    Log("LotCells=%d (docs/058: script R-9 pre-page by the lot footprint; the one-way test always tests it)", g_lotCells);
    Log("R-8: TerrainSlide=%d (terrain tables move on whole-cell steps; one-way slides stay refused: entered strip)", g_terrainSlide);
    R9Start();
    R7Install();
    UhBoot(ini, Readable);
    WrBoot(ini);
    SeaBoot(ini, Readable);
  }
  static const AtlasIcall kIcs[] = {
    { "Atlas.RebaseNative::Version", (const void*)IcVersion }, { "Atlas.RebaseNative::Log", (const void*)IcLog },
    { "Atlas.RebaseNative::Drain", (const void*)IcDrain }, { "Atlas.RebaseNative::Run", (const void*)IcRun },
    { "Atlas.RebaseNative::Damaged", (const void*)IcDamaged }, { "Atlas.RebaseNative::Slide", (const void*)IcSlide },
    { "Atlas.RebaseNative::Window", (const void*)IcWindow }, { "Atlas.RebaseNative::WindowSave", (const void*)IcWindowSave },
    { "Atlas.RebaseNative::WindowCheck", (const void*)IcWindowCheck }, { "Atlas.RebaseNative::StripHash", (const void*)IcStripHash },
    { "Atlas.RebaseNative::WindowPlant", (const void*)IcWindowPlant },
    { "Atlas.RebaseNative::Parked", (const void*)IcParked } };
  const int nIc = (int)(sizeof kIcs / sizeof kIcs[0]);
  if (!AtlasIcallsAdd(kIcGroupRebase, "rebase", kIcs, nIc)) { Log("SKIP internal calls not registered"); return 0; }
  g_enabled = 1;
  // split: the frame-begin hook; without it the S-set alone would leave the render copy behind, so SplitRender stays off
  // (a safety net for an unknown build: the exact bytes are checked)
  if (g_split && !SplitHookInstall()) { g_split = 0; Log("ERROR SplitRender: frame-begin site 0x%08lX not as expected: SplitRender off", kFrameSite); }
  else if (g_split) Log("SplitRender: frame-begin hook at 0x%08lX, R-set budget %d ms per frame", kFrameSite, g_splitBudgetMs);
  Log("shape: %d/%d, entries behind a ts3native detour:%s", ok, kShapeN + 1, g_detoured[0] ? g_detoured : " none");
  Log("on (Enable=1, SliceMs=%d, FallbackMs=%d, Verbose=%d), version %d, shape %d/%d, %d internal calls registered", g_sliceMs, g_fallbackMs, g_verbose,
      RB_VERSION, ok, kShapeN + 1, nIc);
  Log("gate: HoldMain=%d Offload=%d SplitRender=%d SplitBudgetMs=%d HoldFallback=%d ForceFallback=%d, lists read in one walk each, one cost line per run", g_holdMain, g_offload, g_split, g_splitBudgetMs, g_holdFb, g_forceFb);
  return 0;
}

// patch registry (atlas.cpp, docs/025 §6.1): the boot thread starts when the registry is released ([PagedLots] Oop=0:
// in DllMain, as before; Oop=1: when the region store arms on the sim thread), never after a stand-down
typedef bool (*AtlasInstallFn)();
void AtlasPatchRegister(const char* name, AtlasInstallFn fn);
bool AtlasStartBoot(LPTHREAD_START_ROUTINE fn);
static bool RbInstall() { return AtlasStartBoot(Boot); }

static struct RbStarter {
  RbStarter() {
    HMODULE self = NULL;
    g_now = QpcNow;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&Boot, &self)) return;
    const BYTE* me = (const BYTE*)self;
    g_self = (DWORD_PTR)me; g_selfSize = *(const DWORD*)(me + *(const LONG*)(me + 0x3C) + 0x50);
    DWORD n = GetModuleFileNameW(self, g_dir, MAX_PATH);
    while (n && g_dir[n - 1] != L'\\') n--;
    if (!n) return;
    g_dir[n] = 0;
    QueryPerformanceFrequency(&g_qpf);
    // only inside the game: rundll32 (the offline self-check) must not start the boot thread
    wchar_t exe[MAX_PATH] = L""; GetModuleFileNameW(NULL, exe, MAX_PATH);
    const wchar_t* b = wcsrchr(exe, L'\\'); b = b ? b + 1 : exe;
    if (_wcsicmp(b, L"rundll32.exe") == 0) return;
    AtlasPatchRegister("rebase", RbInstall);
  }
} g_rbStarter;
