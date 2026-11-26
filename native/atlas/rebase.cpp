// Live rebase, package P1 (docs/022 §8, multi-frame form §8.8): the framework and the passes for the verified holders.
// Compiled into atlas.asi beside atlas.cpp. Test use only: the one command is the dev check `rebase dx dz`.
//
// Switch: [Rebase] Enable=0 in atlas.ini (default off). Off: one log line, nothing registered. On, and only on TS3W.exe
// Steam 1.67 (link stamp, image size, 52 code sites and the 32 m chunk constant: 53 checks; an entry ts3native detours
// with its own 5-byte jmp passes when the bytes after the jmp still match): runs the offline self-check,
// waits for the script host and registers the internal calls of Atlas.RebaseNative (mods/atlas/src/Rebase.cs).
// Other switches: SliceMs (8; 0 = the whole run in one main-thread job), FallbackMs (200), Verbose (0),
// FindClosestReset (0; 1 = after every move of R's chunk table, under the routing lock, mark W+0xE0's cached
// closest-waypoint search areas stale: Atlas docs/046 §4.7, G-506; the hook point LR-3's tile enter and a one-way slide reuse).
//
// What `rebase dx dz` does (the script half calls in from its own task on the sim thread, under EA's black layer):
//   dx = dz = 0  identity: every pass runs with a step of 0 (bits written back as read), then every holder is compared
//                with the snapshot taken at the gate.
//   otherwise    round trip inside one gate: slide by (dx, dz), slide back by (-dx, -dz), compare. dx and dz must be
//                whole routing chunks (32 m). Refused before any write when one value of any holder would not come back
//                bit-exact (the binade rule of §8.1), or when an item outside the window would be caught on the way back.
// A one-way slide is not offered: the managed walk, the household stack veto and the render passes are not built.
//
// Window: the world box from the routing graph (origin WM+0xB4 / +0xB8, w x h chunks of 32 m) [verified s3 99]. In the
// top-binade design (§8.1) it is [4096, 8192); the dev command works on the loaded world's own box.
//
// Threads (§8.8.2): the sim thread is the gate. It is parked inside the internal call (no script, GC or job runs on it),
// sets pause bit 0x8 (bits 1, 2, 4 are EA's, V-022-47), and posts one slice at a time to the main thread through EA's
// remote call 0x7D98C0 with selector 0 and async 1, then waits on its own event (I-022-27: never EA's synchronous wait).
// If the main thread does not run a posted slice while its frame counter stands still for FallbackMs, the sim thread
// claims that slice and runs it itself (counter rebaseFinishOnSim), one slice at a time, only after the first write
// (before it the gate refuses: main-not-running) and under a 30 s ceiling. A frame counter frozen past FallbackMs with our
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
//       +0x7A0 +0x7B0 +0x840 +0x850 +0x870 (§8.7.8 item 6; +0x820 is [inferred] and left out). Velocities are not
//       zeroed: the dev command only makes exact round trips.
// Not built (stubs that log "not built"): rig pose root, steering notice and field reset, render copy (V), scene sweep,
// table moves (T), routing portals / world-lot tree / polygons / finished paths / lot planner matrices, managed walk
// (M), roads and ponds (Rd), camera copies and speed ring, terrain cell and paint tables, effects, audio duck.
//
// Household Sims: the dev command changes no state for good. Every value it moves comes back bit-exact (proved before
// the first write and compared after), so a household Sim's position, lot and route are the same as before.
//
// Log: atlas.log, every line starts with "atlas:rebase". One line per stage (gate in, workers, lists, precheck, each
// pass start and done, fallback, gate out, verify, result); errors and faults always, with the pass and the cursor;
// mismatches: holder, id, old and new value, the first 20 and then a count; per-slice lines only with Verbose=1.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "atlas_icall.h"
#include <malloc.h>

#define RB_VERSION 3
extern const int g_verRb = RB_VERSION;  // atlas.cpp start line
typedef unsigned __int64 u64;
typedef void* P;

// ---- log ----

static wchar_t g_dir[MAX_PATH];
static int g_verbose, g_quiet;   // g_quiet: the self-check's own runs log nothing but its FAIL and result lines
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

enum { H_OBJ, H_SHAPE, H_LOT, H_CAM, H_N };
static const char* const kHolder[H_N] = { "object", "physics shape", "lot", "camera" };
struct Item { DWORD p, a; u64 id; BYTE holder; };        // p = holder block; a = realm (shape) or slot offset (camera)
struct SlotRef { DWORD addr; BYTE axis, isInt; WORD off; };  // axis 0 = x, 1 = z; off = field offset for the log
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
  }
#undef S
  return n;
}
static const int kMaxSlots = 16;

// EA calls behind pointers so the self-check runs them on fakes
static void (*g_reinsert)(DWORD realm, DWORD shape);
static void (*g_lotMoved)(DWORD lot, const float* m16);
static int (*g_lockEnter)(DWORD lock);   // > 0 held; -1 failed, -2 deadline passed (EA's 0x4E16F0 return)
static void (*g_lockLeave)(DWORD lock);
static double (*g_now)();
static void (*g_beforeL)();   // main thread, right before L of the first direction: camera values read again
static void (*g_afterL)();    // main thread, right after L of the last direction: camera compared in the same slice

struct Stats { int items, shifted; double ms; int slices; };

// shifts one item when its key point is in the window, then EA's follow-up call. Returns 1 when shifted.
static int Apply(const Item& it, const Win& w, float dx, float dz) {
  SlotRef s[kMaxSlots]; int n = Slots(it, s);
  if (!In(w, RF(s[0].addr), RF(s[1].addr))) return 0;
  for (int i = 0; i < n; i++) {
    float d = s[i].axis ? dz : dx;
    if (s[i].isInt) *(volatile int*)(DWORD_PTR)s[i].addr += (int)d;
    else RF(s[i].addr) = Sh(RF(s[i].addr), d);
  }
  if (it.holder == H_SHAPE && g_reinsert && RD(it.p + 0x48)) g_reinsert(it.a, it.p);  // only shapes that are in the tree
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
struct Route { DWORD R, lock; int w, h; DWORD* tabCopy; DWORD* idxCopy; DWORD* tmp; int idxN; DWORD W; };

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
  int n = 0;
  for (DWORD q = b; q < e; q += 4) {
    DWORD l = RD(q);
    if (!l || RD(l) != lotVt) { (*other)++; continue; }  // group nodes: not searched (as pagedlots.cpp FindLot)
    if (out) { if (n >= cap) return -3; out[n].p = l; out[n].a = 0; out[n].id = RD(l + 0x48) | (u64)RD(l + 0x4C) << 32; out[n].holder = H_LOT; }
    n++;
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

// ---- the run: passes, cursors, slices ----

enum { PS_O, PS_P, PS_V, PS_T, PS_RT, PS_M, PS_RD, PS_L, PS_N };
static const struct { const char* tag; const char* name; int built, atomic; } kPass[PS_N] = {
  { "O", "object transforms", 1, 0 }, { "P", "physics shapes", 1, 0 },
  { "V", "render copy (scene models, closing sweep), rig pose root, steering notice and field reset", 0, 0 },
  { "T", "table moves (heights, footprint and water grids, type map)", 0, 0 },
  { "Rt", "routing chunk table and colour index", 1, 1 },
  { "M", "managed typed walk, position-keyed dictionaries, finished paths, portals, world-lot tree and polygons", 0, 0 },
  { "Rd", "roads and ponds", 0, 0 },
  { "L", "lots and camera controllers", 1, 1 } };

struct RunState {
  // plan
  int nDirs; float d[2][2]; Win win[2]; int dcx, dcz;
  // items per pass (O, P, L); routing
  Item* items[PS_N]; int n[PS_N];
  Route rt;
  DWORD wm;            // for the lot index dirty byte (0 in the self-check unless faked)
  // cursor
  int dir, step, cursor; volatile LONG done, fault;
  Stats st[2][PS_N];
  int lastAtomic;      // pass index of the atomic group run last in this slice, -1 none
  // results
  int slices, slicesMain, reposts; double worstMs; int worstPass;
  int stubLogged[PS_N];
  int camSkip, camMis, camSlots, workerWoke;
  int wrote, simSlices, rollingBack; const char* abortWhy; volatile LONG rbDone, rbOk, rbFault;
};
static RunState g_r;

static int PassAt(int dir, int step) { return dir == 0 ? step : PS_N - 1 - step; }

// 0 = the routing lock world+0x918 was not taken by its deadline: nothing rotated
static int RouteApply(const RunState& r, float dx, float dz) {
  if (!r.rt.R || !RD(r.rt.R + 8)) return 1;
  int dcx = (int)(dx / 32.0f), dcz = (int)(dz / 32.0f);
  if (g_lockEnter && g_lockEnter(r.rt.lock) <= 0) return 0;
  __try {
    Rotate((DWORD*)(DWORD_PTR)RD(r.rt.R + 8), r.rt.tmp, r.rt.w, r.rt.h, dcx, dcz);
    if (r.rt.idxN == r.rt.w * r.rt.h) Rotate((DWORD*)(DWORD_PTR)RD(r.rt.R + 0x18), r.rt.tmp, r.rt.w, r.rt.h, dcx, dcz);
    FcAfterMove(r.rt.W, "Rt");
  } __finally { if (g_lockLeave) g_lockLeave(r.rt.lock); }
  return 1;
}
// the lot index dirty byte under EA's WM+0x228 lock (the rebuild 0xC68680 clears it under that lock); 0 = lock not taken
static int MarkLotsDirty(DWORD wm) {
  if (!wm) return 1;
  if (g_lockEnter && g_lockEnter(wm + 0x228) <= 0) return 0;
  __try { *(volatile BYTE*)(DWORD_PTR)(wm + 0x1CC) = 1; } __finally { if (g_lockLeave) g_lockLeave(wm + 0x228); }
  return 1;
}

// One slice from the cursor: returns 1 when the whole run is done. budget 0 = no limit. Every 256 items the clock is read.
static int Slice(double budgetMs) {
  RunState& r = g_r;
  double t0 = g_now(); int worked = 0;
  r.lastAtomic = -1;
  while (r.dir < r.nDirs) {
    int p = PassAt(r.dir, r.step);
    Stats& st = r.st[r.dir][p];
    const float dx = r.d[r.dir][0], dz = r.d[r.dir][1];
    if (!kPass[p].built) {
      if (!r.stubLogged[p]) { r.stubLogged[p] = 1; Log("pass %s not built (%s)", kPass[p].tag, kPass[p].name); }
      r.step++;
    } else {
      // an atomic group starts a fresh slice, except the mirror of the group that ran just before it (L out, L back),
      // which always follows in the same slice so no frame sees the camera between the two
      bool mirror = kPass[p].atomic && r.lastAtomic == p;
      if (!mirror && worked && budgetMs > 0 && g_now() - t0 >= budgetMs) return 0;
      if (kPass[p].atomic && worked && !mirror && budgetMs > 0) return 0;  // budget 0 = one stall, no slices
      if (p == PS_L && r.dir == 0 && r.cursor == 0 && g_beforeL) g_beforeL();
      double ps = g_now();
      r.wrote = 1;
      if (r.cursor == 0) Log("pass %s start dir %d step (%g, %g): %d items", kPass[p].tag, r.dir, dx, dz, p == PS_RT ? 1 : r.n[p]);
      st.slices++;
      if (p == PS_RT) {
        if (!RouteApply(r, dx, dz)) { r.abortWhy = "routing-lock-timeout"; Log("ERROR routing lock world+0x918 not taken in 2 s: pass Rt dir %d not run", r.dir); return 0; }
        st.items = 1; st.shifted = r.rt.R ? 1 : 0; r.cursor = 1;
      }
      else {
        Item* it = r.items[p]; int n = r.n[p], k = 0;
        while (r.cursor < n) {
          const Item& x = it[r.cursor];
          if (!(p == PS_L && x.holder == H_CAM && r.camSkip)) st.shifted += Apply(x, r.win[r.dir], dx, dz);
          st.items++; r.cursor++;
          if (!kPass[p].atomic && budgetMs > 0 && (++k & 255) == 0 && g_now() - t0 >= budgetMs) break;
        }
        if (p == PS_L && r.cursor >= n && !MarkLotsDirty(r.wm)) { r.abortWhy = "lot-index-lock-timeout"; Log("ERROR lot index lock WM+0x228 not taken in 2 s after pass L dir %d", r.dir); return 0; }
      }
      st.ms += g_now() - ps; worked = 1;
      if (kPass[p].atomic) r.lastAtomic = p;
      if (r.cursor < (p == PS_RT ? 1 : r.n[p])) return 0;
      Log("pass %s done dir %d: items %d, shifted %d, %.2f ms, slices %d", kPass[p].tag, r.dir, st.items, st.shifted, st.ms, st.slices);
      if (p == PS_L && r.dir == r.nDirs - 1 && g_afterL) g_afterL();
      r.cursor = 0; r.step++;
    }
    if (r.step >= PS_N) { r.step = 0; r.dir++; }
  }
  return 1;
}

// ---- snapshot, precheck, verify ----

struct Snap { DWORD addr, old; u64 id; BYTE holder, isInt; WORD off; };
static Snap* g_snap; static int g_nSnap, g_capSnap;

static int SnapTake(const Item* it, int n, int only) {
  for (int i = 0; i < n; i++) {
    if (only >= 0 && it[i].holder != only) continue;
    SlotRef s[kMaxSlots]; int k = Slots(it[i], s);
    for (int j = 0; j < k; j++) {
      if (g_nSnap >= g_capSnap) return -1;
      Snap& x = g_snap[g_nSnap++];
      x.addr = s[j].addr; x.old = RD(s[j].addr); x.id = it[i].id; x.holder = it[i].holder; x.isInt = s[j].isInt; x.off = s[j].off;
    }
  }
  return 0;
}
// camera values are re-read right before L (main-thread state, moved by frames between the gate and L)
static void SnapReread(int holder) { for (int i = 0; i < g_nSnap; i++) if (g_snap[i].holder == holder) g_snap[i].old = RD(g_snap[i].addr); }

struct Pre { int exact, inexact, caught, outside; const Item* first; DWORD firstOff; float firstV; };
// round-trip proof before any write: shifted items come back bit-exact; unshifted ones are not caught by the way back
static void Precheck(const Item* it, int n, const Win& w, float dx, float dz, int only, Pre* pr) {
  Win back = Moved(w, dx, dz);
  for (int i = 0; i < n; i++) {
    if (only >= 0 && it[i].holder != only) continue;
    SlotRef s[kMaxSlots]; int k = Slots(it[i], s);
    float kx = RF(s[0].addr), kz = RF(s[1].addr);
    if (!In(w, kx, kz)) {
      pr->outside++;
      if (dx != 0.0f || dz != 0.0f) if (In(back, kx, kz)) { pr->caught++; if (!pr->first) { pr->first = &it[i]; pr->firstOff = s[0].off; pr->firstV = kx; } }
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
    if (now != s.old) Mismatch(kHolder[s.holder], s.id, s.off, s.old, now, s.isInt != 0);
  }
  if ((holderMask & 0x100) && g_r.rt.R && g_r.rt.tabCopy) {
    const DWORD* t = (const DWORD*)(DWORD_PTR)RD(g_r.rt.R + 8); int n = g_r.rt.w * g_r.rt.h;
    for (int c = 0; c < n; c++, (*slots)++) if (t[c] != g_r.rt.tabCopy[c]) Mismatch("routing chunk table", (u64)c, 0x08, g_r.rt.tabCopy[c], t[c], true);
    if (g_r.rt.idxCopy) {
      const DWORD* x = (const DWORD*)(DWORD_PTR)RD(g_r.rt.R + 0x18);
      for (int c = 0; c < g_r.rt.idxN; c++, (*slots)++) if (x[c] != g_r.rt.idxCopy[c]) Mismatch("routing colour index", (u64)c, 0x18, g_r.rt.idxCopy[c], x[c], true);
    }
  }
  return g_mis - before;
}

// ---- rollback: every snapshot value written back, then EA's follow-ups (a FAIL, a fault, a lock timeout, the ceiling) ----

// 1 = done; 0 = the routing lock was not taken (tables left as they are)
static int RollbackBody() {
  RunState& r = g_r; int wrote = 0;
  for (int i = 0; i < g_nSnap; i++) if (RD(g_snap[i].addr) != g_snap[i].old) { RD(g_snap[i].addr) = g_snap[i].old; wrote++; }
  int ok = 1;
  if (r.rt.R && r.rt.tabCopy && RD(r.rt.R + 8)) {
    if (g_lockEnter && g_lockEnter(r.rt.lock) <= 0) ok = 0;
    else __try {
      memcpy((void*)(DWORD_PTR)RD(r.rt.R + 8), r.rt.tabCopy, (size_t)r.rt.w * r.rt.h * 4);
      if (r.rt.idxCopy && (int)((RD(r.rt.R + 0x1C) - RD(r.rt.R + 0x18)) / 4) == r.rt.idxN) memcpy((void*)(DWORD_PTR)RD(r.rt.R + 0x18), r.rt.idxCopy, (size_t)r.rt.idxN * 4);
      FcAfterMove(r.rt.W, "rollback");
    } __finally { if (g_lockLeave) g_lockLeave(r.rt.lock); }
  }
  int shapes = 0, lots = 0;
  for (int i = 0; i < r.n[PS_P]; i++) { const Item& it = r.items[PS_P][i]; if (g_reinsert && RD(it.p + 0x48)) { g_reinsert(it.a, it.p); shapes++; } }
  for (int i = 0; i < r.n[PS_L]; i++) {
    const Item& it = r.items[PS_L][i];
    if (it.holder != H_LOT || !g_lotMoved) continue;
    __declspec(align(16)) float m[16]; memcpy(m, (const void*)(DWORD_PTR)(it.p + 0x1B0), 64); g_lotMoved(it.p, m); lots++;
  }
  if (!MarkLotsDirty(r.wm)) ok = 0;
  Log("rollback: %d slots written back of %d, %d shapes reinserted, %d lots reposted, routing tables %s", wrote, g_nSnap, shapes, lots, ok ? "restored" : "NOT restored (lock)");
  return ok;
}

// ---- command text (the script half passes dx, dz; people type "rebase dx dz") ----

// 1 = ok; *why names the refusal
static int CheckStep(int dx, int dz, const char** why) {
  *why = "";
  if (dx % 32 || dz % 32) { *why = "step-not-chunk"; return 0; }
  if (dx < -4096 || dx > 4096 || dz < -4096 || dz > 4096) { *why = "step-too-large"; return 0; }
  return 1;
}
static int ParseRebase(const char* s, int* dx, int* dz) {
  char w[16] = ""; int a = 0, b = 0;
  if (sscanf(s, "%15s %d %d", w, &a, &b) != 3 || strcmp(w, "rebase")) return 0;
  *dx = a; *dz = b; return 1;
}

// ---- offline self-check: fakes for every enumerator and the slice engine ----

static int g_checks, g_fails;
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; Log("self-check: FAIL %s", what); } }
static double g_fakeT;
static double FakeNow() { return g_fakeT += 0.01; }   // 0.01 ms per read
static int g_fakeReinserts, g_fakeLotMoves, g_fakeLocks;
static void FakeReinsert(DWORD, DWORD) { g_fakeReinserts++; }
static void FakeLotMoved(DWORD, const float*) { g_fakeLotMoves++; }
static int g_fakeLockFail;
static int FakeLock(DWORD) { if (g_fakeLockFail) return -2; g_fakeLocks++; return 1; }
static void FakeUnlock(DWORD) { g_fakeLocks--; }
static BYTE* Z(size_t n) { BYTE* p = (BYTE*)_aligned_malloc(n, 16); if (p) memset(p, 0, n); return p; }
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
static void ResetRun() { memset(&g_r, 0, sizeof g_r); g_r.lastAtomic = -1; g_nSnap = 0; g_mis = 0; }

static bool SelfCheck() {
  g_checks = g_fails = 0;
  double (*now0)() = g_now; void (*ri)(DWORD, DWORD) = g_reinsert; void (*lm)(DWORD, const float*) = g_lotMoved;
  int (*le)(DWORD) = g_lockEnter; void (*ll)(DWORD) = g_lockLeave; void (*bl)() = g_beforeL; void (*al)() = g_afterL;
  g_beforeL = NULL; g_afterL = NULL;
  g_now = FakeNow; g_reinsert = FakeReinsert; g_lotMoved = FakeLotMoved; g_lockEnter = FakeLock; g_lockLeave = FakeUnlock;
  int savedVerbose = g_verbose; g_verbose = 0; g_quiet = 1;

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
    // through the Rt pass: the switch on, one round trip on the fake graph marks twice (forward, back)
    ResetRun(); RunState& r = g_r;
    r.nDirs = 2; r.win[0] = w; r.d[0][0] = 32; r.win[1] = Moved(w, 32, 0); r.d[1][0] = -32;
    r.rt.R = A(R); r.rt.w = r.rt.h = 64; r.rt.idxN = 64 * 64; r.rt.tmp = (DWORD*)malloc(64 * 64 * 4); r.rt.W = A(W);
    long c0 = g_fcCalls; int sw = g_fcReset;
    g_fcReset = 0; Chk(RouteApply(r, 32, 0) == 1 && g_fcCalls == c0, "FindClosest: switch off, Rt pass leaves the cache");
    RD(A(blk) + 0x28) = 7; g_fcReset = 1;
    Chk(RouteApply(r, -32, 0) == 1 && g_fcCalls == c0 + 1 && RD(A(blk) + 0x28) == 0x7FFFFFFF, "FindClosest: switch on, Rt pass marks under the lock");
    g_fcReset = sw; g_fcCalls = c0; g_fcBlocks = 0;
    free(r.rt.tmp); ResetRun();
    _aligned_free(W); _aligned_free(nodes); _aligned_free(blk); _aligned_free(cand); }
  SelfCheckDrive(objItems, nObj, w);
  // mismatch report: one changed slot is found and named
  { ResetRun(); SnapTake(objItems, 3, H_OBJ);
    float keep = RF(objItems[2].p + 0x28); RF(objItems[2].p + 0x28) = keep + 1.0f;
    int vs = 0; Chk(Verify(1 << H_OBJ, &vs) == 1 && vs == 6, "verify: one mismatch of six slots");
    RF(objItems[2].p + 0x28) = keep; }

  free(objItems); free(shItems); free(lItems); free(g_snap); g_snap = NULL; g_capSnap = 0;
  _aligned_free(svc); _aligned_free(objs); _aligned_free(comps); _aligned_free(realm); _aligned_free(shapes); _aligned_free(vec);
  _aligned_free(wm); _aligned_free(lots); _aligned_free(lotVec); _aligned_free(camSvc); _aligned_free(glue); _aligned_free(ctl);
  _aligned_free(R); _aligned_free(tab); _aligned_free(idx);
  ResetRun();
  g_now = now0; g_reinsert = ri; g_lotMoved = lm; g_lockEnter = le; g_lockLeave = ll; g_beforeL = bl; g_afterL = al; g_verbose = savedVerbose; g_quiet = 0;
  Log("self-check: %s (%d checks, %d failed)", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return !g_fails;
}
#pragma comment(linker, "/EXPORT:AtlasRebaseSelfCheck=_AtlasRebaseSelfCheck@16")
extern "C" void CALLBACK AtlasRebaseSelfCheck(HWND, HINSTANCE, LPSTR, int) { SelfCheck(); }

// ---- game addresses (TS3W.exe Steam 1.67) ----

static const DWORD kHostStamp = 0x52DEC247, kHostSize = 0x00E5A000;
static const DWORD kObjSvcPP = 0x011DC350, kTransformBitP = 0x011E9158, kPhysWorldPP = 0x011CF490, kWorldMgrPP = 0x011ECBC4;
static const DWORD kCamSvcPP = 0x011E9400, kRoutingWorldPP = 0x011D9128, kClock = 0x011CDD48, kSimIdP = 0x011D8A8C, kMainIdP = 0x011D8A88;
static const DWORD kLotVt = 0x01065268, kCamVt = 0x01045CF8, kChunkM = 0x01020C78, kRtLockCounter = 0x01021CF0;
static const DWORD aDispatch = 0x007D98C0, aAddRef = 0x005044C0, aRelease = 0x00692720, aQuery = 0x007D9810;
static const DWORD aPauseSet = 0x00594300, aPauseClear = 0x00594330, aReinsert = 0x00681E40, aLotMoved = 0x00AB8CF0;
static const DWORD aLockEnter = 0x004E16F0, aLockLeave = 0x004E17B0;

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
};
static const int kShapeN = (int)(sizeof kShape / sizeof kShape[0]);

static bool Readable(DWORD addr, SIZE_T n) {
  MEMORY_BASIC_INFORMATION m;
  return VirtualQuery((void*)(DWORD_PTR)addr, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD))
      && (DWORD_PTR)addr + n <= (DWORD_PTR)m.BaseAddress + m.RegionSize;
}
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
struct RwPark { DWORD magic, version; volatile LONG request, idle, held; };
static volatile LONG g_lastFrame = -1;
static LONG g_sameFrame;   // set by a give-back before its event
static double g_sliceWorst; static int g_sliceWorstPass;
static LONG Frame() { return (LONG)RD(kClock + 0x4C); }
static int Post() { return (BYTE)T2(aDispatch, &g_rc, 0, 1); }   // selector 0 = main, async 1; through the entry
static LONG (*g_frame)() = Frame;
static int (*g_post)() = Post;

static void RunSliceGuarded(double budget, const char* where) {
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
static P __fastcall RcDtor(P self, P, DWORD) { return self; }  // static object: nothing to free
static void __fastcall RcRun(RCall* self, P) {
  self->result = 1;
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
static int Drive() {
  RunState& r = g_r;
  double t0 = g_now(), tFrame = t0; LONG fr = g_frame();
  while (!RunOver()) {
    InterlockedExchange(&g_job, 1); ResetEvent(g_ev);
    if (!g_post()) Log("ERROR remote call post failed (dir %d pass %s): waiting for the stall rule", r.dir, PassTag());
    bool sim = false;
    for (;;) {
      bool sig = WaitForSingleObject(g_ev, 2) == WAIT_OBJECT_0;
      double now = g_now(); LONG f = g_frame();
      if (f != fr) { fr = f; tFrame = now; }
      bool gaveBack = sig && InterlockedExchange(&g_sameFrame, 0);
      if (sig && !gaveBack) break;                                   // a slice ran on the main thread
      if (gaveBack) r.reposts++;
      bool frozen = now - tFrame >= g_fallbackMs, late = now - t0 >= kCeilingMs;
      if (!frozen && !late) { if (gaveBack) { Sleep(1); break; } continue; }  // given back: post again (the stall clock keeps running)
      // claim the slice: posted and not started (1), or given back (0); a slice running on the main thread (2) is waited for
      if (InterlockedCompareExchange(&g_job, 3, 1) != 1 && InterlockedCompareExchange(&g_job, 3, 0) != 0) continue;
      if (late) { Log("ERROR ceiling: %.0f ms in the %s without finishing, at dir %d pass %s cursor %d", now - t0, r.rollingBack ? "rollback" : "run", r.dir, PassTag(), r.cursor); return 2; }
      if (!r.wrote && !r.rollingBack) return 1;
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

// ---- the gate ----

static int g_enabled, g_shapeOk;
static volatile LONG g_busy;
static wchar_t g_s3ini[MAX_PATH];
static HANDLE g_parkMap; static int g_parkIdleTicks, g_parkOwn;

static int g_monoOn;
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
  return NULL;
}

// Drain(1): ask the route worker to park; 0 = it and the mono worker idle for 5 polls in a row, 1 = keep polling, < 0
// refused. Drain(0): release. Drain(2): world quit (release, then the leak check line). Called from the script task on the
// sim thread, one poll per tick, so a running job can finish.
static LONG g_runs;
static Item* g_items[3]; // O, P, L lists of the current run
static int DrainImpl(int op) {
  if (op == 2) {
    DrainImpl(0);
    int live = (g_items[0] != NULL) + (g_items[1] != NULL) + (g_items[2] != NULL) + (g_snap != NULL) + (g_r.rt.tmp != NULL) + (g_r.rt.tabCopy != NULL) + (g_r.rt.idxCopy != NULL);
    Log("world quit: runs %ld, live lists %d, snapshot slots %d, park mapping %s, busy %ld", g_runs, live, g_nSnap, g_park ? "held" : "released", g_busy);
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
  g_parkIdleTicks = (!g_park || g_park->idle) && !MonoBusy() ? g_parkIdleTicks + 1 : 0;
  return g_parkIdleTicks >= 5 ? 0 : 1;
}

static void FreeRun() {
  for (int i = 0; i < 3; i++) { free(g_items[i]); g_items[i] = NULL; }
  free(g_snap); g_snap = NULL; g_capSnap = g_nSnap = 0;
  free(g_r.rt.tmp); free(g_r.rt.tabCopy); free(g_r.rt.idxCopy);
  memset(&g_r, 0, sizeof g_r);
}

// 1 pass, 0 fail, < 0 refused (nothing written), -99 fault (world may be damaged)
static int Session(int dx, int dz) {
  RunState& r = g_r; memset(&r, 0, sizeof r); r.lastAtomic = -1; g_mis = 0; g_nSnap = 0;
  const char* why = NULL;
  double t0 = g_now(); LONG f0 = Frame();
  DWORD wm = RD(kWorldMgrPP), rw = RD(kRoutingWorldPP), svc = RD(kObjSvcPP), pw = RD(kPhysWorldPP), cs = RD(kCamSvcPP), bit = RD(kTransformBitP);
  DWORD realm = pw ? RD(pw + 8) : 0, tree = realm ? RD(realm + 4) : 0;
  if (!wm) why = "no-world";
  else if (!(*(volatile BYTE*)(DWORD_PTR)(wm + 0x41))) why = "no-world";
  else if (*(volatile BYTE*)(DWORD_PTR)(wm + 0x45)) why = "saving";
  else if (!rw || !RD(rw + 0x54 + 8)) why = "no-routing-graph";
  else if (!svc || !bit || !realm || !tree) why = "no-object-or-physics-service";
  if (why) { Log("RESULT REFUSED %s", why); return -1; }
  // window from the routing graph: origin + w x h chunks of 32 m
  DWORD R = rw + 0x54; int w = (int)RD(R), h = (int)RD(R + 4);
  if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || w != h) { Log("RESULT REFUSED graph-shape w %d h %d (square only, docs/99 §1.2 quirk)", w, h); return -1; }
  float ox = RF(wm + 0xB4), oz = RF(wm + 0xB8);
  Win win = { ox, ox + 32.0f * w, oz, oz + 32.0f * h };
  r.nDirs = (dx || dz) ? 2 : 1;
  r.win[0] = win; r.d[0][0] = (float)dx; r.d[0][1] = (float)dz;
  r.win[1] = Moved(win, (float)dx, (float)dz); r.d[1][0] = (float)-dx; r.d[1][1] = (float)-dz;
  r.wm = wm;
  Log("gate in: mode %s step (%d, %d) window x [%g, %g) z [%g, %g), frame %ld, SliceMs %d", r.nDirs == 2 ? "roundtrip" : "identity", dx, dz,
      win.x0, win.x1, win.z0, win.z1, f0, g_sliceMs);
  // lists
  int nonRoot = 0, other = 0;
  int nO = EnumObjects(svc, bit, NULL, 0, &nonRoot), nP = EnumShapes(realm, NULL, 0), nL = EnumLots(wm, kLotVt, NULL, 0, &other), nC = EnumCams(cs, kCamVt, NULL, 0);
  if (nO < 0 || nP < 0 || nL < 0 || nC < 0) { Log("RESULT REFUSED list-shape objects %d shapes %d lots %d camera %d", nO, nP, nL, nC); return -1; }
  g_items[0] = (Item*)calloc(nO + 1, sizeof(Item)); g_items[1] = (Item*)calloc(nP + 1, sizeof(Item)); g_items[2] = (Item*)calloc(nL + nC + 1, sizeof(Item));
  g_capSnap = (nO + nP + nL + nC) * kMaxSlots + 16; g_snap = (Snap*)calloc(g_capSnap, sizeof(Snap));
  r.rt.R = R; r.rt.lock = rw + 0x918; r.rt.w = w; r.rt.h = h; r.rt.W = RD(rw + 0x960);
  r.rt.tmp = (DWORD*)malloc((size_t)w * h * 4); r.rt.tabCopy = (DWORD*)malloc((size_t)w * h * 4);
  DWORD ib = RD(R + 0x18), ie = RD(R + 0x1C);
  r.rt.idxN = ib && ie > ib ? (int)((ie - ib) / 4) : 0;
  r.rt.idxCopy = r.rt.idxN ? (DWORD*)malloc((size_t)r.rt.idxN * 4) : NULL;
  if (!g_items[0] || !g_items[1] || !g_items[2] || !g_snap || !r.rt.tmp || !r.rt.tabCopy || (r.rt.idxN && !r.rt.idxCopy)) { Log("RESULT REFUSED out-of-memory"); return -1; }
  r.n[PS_O] = EnumObjects(svc, bit, g_items[0], nO, &nonRoot); r.items[PS_O] = g_items[0];
  r.n[PS_P] = EnumShapes(realm, g_items[1], nP); r.items[PS_P] = g_items[1];
  int l = EnumLots(wm, kLotVt, g_items[2], nL, &other), c = EnumCams(cs, kCamVt, g_items[2] + nL, nC);
  r.n[PS_L] = l + c; r.items[PS_L] = g_items[2];
  if (r.n[PS_O] != nO || r.n[PS_P] != nP || l != nL || c != nC) { Log("RESULT REFUSED list-changed objects %d/%d shapes %d/%d lots %d/%d camera %d/%d", r.n[PS_O], nO, r.n[PS_P], nP, l, nL, c, nC); return -1; }
  memcpy(r.rt.tabCopy, (const void*)(DWORD_PTR)RD(R + 8), (size_t)w * h * 4);
  if (r.rt.idxN) memcpy(r.rt.idxCopy, (const void*)(DWORD_PTR)ib, (size_t)r.rt.idxN * 4);
  SnapTake(r.items[PS_O], r.n[PS_O], -1); SnapTake(r.items[PS_P], r.n[PS_P], -1);
  if (SnapTake(r.items[PS_L], r.n[PS_L], -1) < 0) { Log("RESULT REFUSED snapshot-full"); return -1; }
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
  if (pr.inexact || pr.caught || rootOut) {
    if (pr.first) Log("RESULT REFUSED binade: first %s id 0x%016I64X field +0x%X value %.9g (inexact %d, caught %d, root %d); nothing written",
                      kHolder[pr.first->holder], pr.first->id, pr.firstOff, pr.firstV, pr.inexact, pr.caught, rootOut);
    else Log("RESULT REFUSED physics-root: %d shapes would leave [0, %g]; nothing written", rootOut, root);
    return -5;
  }
  // slices
  InterlockedExchange(&g_job, 0); g_lastFrame = -1; g_sameFrame = 0; g_sliceWorst = 0; g_sliceWorstPass = -1;
  r.camSkip = 0;
  int d = Drive();
  if (d == 1) { Log("RESULT REFUSED main-not-running: frame %ld frozen for %d ms before the first slice; nothing written", Frame(), g_fallbackMs); return -6; }
  // verify; the camera (main-thread state) was compared inside the L slice (AfterL)
  bool ran = r.done && !r.fault && !r.abortWhy && d == 0;
  int slots = 0, mis = ran ? Verify((1 << H_OBJ) | (1 << H_SHAPE) | (1 << H_LOT) | 0x100, &slots) : 0;
  mis += r.camMis; slots += r.camSlots;
  LONG drops = (LONG)RD(tree + 0x14);
  if (drops != drops0) Log("ERROR physics tree drop count %ld -> %ld: %ld shapes left the tree", drops0, drops, drops - drops0);
  Log("gate out: %.2f ms, frames %ld, slices %d (main %d, sim %d, reposts %d), worst slice %.2f ms (pass %s), finish on sim %d", g_now() - t0, Frame() - f0, r.slices,
      r.slicesMain, r.simSlices, r.reposts, g_sliceWorst, g_sliceWorstPass >= 0 ? kPass[g_sliceWorstPass].tag : "-", r.simSlices > 0);
  if (g_mis > 20) Log("MISMATCH and %d more", g_mis - 20);
  Log("verify: slots %d, mismatches %d, physics drops %ld", slots, mis, drops - drops0);
  if (g_fcReset) Log("FindClosest: %ld marks, %ld cached search areas marked stale (FindClosestReset=1)", g_fcCalls, g_fcBlocks);
  const char* mode = r.nDirs == 2 ? "roundtrip" : "identity";
  if (ran && !mis && drops == drops0 && !r.workerWoke) { Log("RESULT PASS %s step (%d, %d) slots %d", mode, dx, dz, slots); return 1; }
  // FAIL: every snapshot value back, as one more slice under the same rules
  const char* fwhy = r.fault ? "fault" : r.abortWhy ? r.abortWhy : d == 2 ? "ceiling" : r.workerWoke ? "route-worker-woke" : "mismatch";
  Log("rollback: %s at dir %d pass %s cursor %d", fwhy, r.dir, PassTag(), r.cursor);
  int mis0 = g_mis; r.rollingBack = 1;
  int rd = Drive();
  bool rbOk = rd == 0 && r.rbOk && !r.rbFault;
  int rs = 0, left = rbOk ? Verify((1 << H_OBJ) | (1 << H_SHAPE) | (1 << H_LOT) | 0x100, &rs) : -1;
  if (g_mis - mis0 > 20) Log("MISMATCH and %d more", g_mis - mis0 - 20);
  Log("rollback %s: slots %d, mismatches after %d", rbOk ? "done" : rd == 2 ? "stopped at the ceiling" : r.rbFault ? "faulted" : "incomplete (lock)", rs, left);
  if (!rbOk || left) SetDamaged("rollback did not restore every value");
  // a lock not taken by its deadline while the sim thread ran the slice: the main thread may be inside that lock's owner
  if (r.abortWhy && strstr(r.abortWhy, "lock") && r.simSlices) SetDamaged("lock timeout on the sim thread");
  if (r.fault) { Log("RESULT FAIL fault (damaged; do not save)"); return -99; }
  Log("RESULT FAIL %s step (%d, %d): %s, %d mismatches, %ld drops, rollback %s", mode, dx, dz, fwhy, mis, drops - drops0, rbOk && !left ? "clean" : "FAILED (damaged)");
  return 0;
}

static int RunImpl(int dx, int dz) {
  if (!g_enabled || !g_shapeOk) { Log("RESULT REFUSED off"); return -1; }
  if (g_damaged) { Log("RESULT REFUSED damaged (an earlier fault or a failed rollback)"); return -1; }
  const char* why;
  if (!CheckStep(dx, dz, &why)) { Log("RESULT REFUSED %s (dx %d dz %d)", why, dx, dz); return -1; }
  if (GetCurrentThreadId() != RD(kSimIdP)) { Log("RESULT REFUSED not-sim-thread"); return -1; }
  if (InterlockedExchange(&g_busy, 1)) { Log("RESULT REFUSED busy"); return -1; }
  int code; const char* w = Workers(&code);
  if (w) { Log("RESULT REFUSED %s", w); InterlockedExchange(&g_busy, 0); return code; }
  Log("workers drained: route worker %s, mono worker %s, pagers: none in this build%s", g_park ? "parked (idle)" : "absent", g_monoOn ? "idle" : "off",
      g_park && !g_parkOwn ? " (park request held by another party)" : "");
  g_runs++;
  int r = -99;
  __try {
    T1(aPauseSet, kClock, 8);
    __try { r = Session(dx, dz); }
    __except (Fault("gate", GetExceptionInformation())) { r = -99; Log("RESULT FAIL fault in the gate (damaged; do not save)"); }
  } __finally {  // any exception type: unpause, free, not busy
    T1(aPauseClear, kClock, 8);
    FreeRun();
    InterlockedExchange(&g_busy, 0);
  }
  return r;
}

// ---- offline self-check of the driver: a fake main thread that runs posted jobs while the frame counter stands still ----

static HANDLE g_fakeMainEv; static volatile LONG g_fakeMainOn, g_fakeMainQuit, g_fakeRuns;
static LONG FakeFrame() { return 777; }   // frozen
static int FakePost() { SetEvent(g_fakeMainEv); return 1; }
static DWORD WINAPI FakeMain(LPVOID) {
  while (!g_fakeMainQuit) if (WaitForSingleObject(g_fakeMainEv, 5) == WAIT_OBJECT_0 && g_fakeMainOn) { InterlockedIncrement(&g_fakeRuns); RcRun(&g_rc, NULL); }
  return 0;
}
static void SelfCheckDrive(const Item* objItems, int nObj, const Win& w) {
  double (*now0)() = g_now; LONG (*fr0)() = g_frame; int (*po0)() = g_post; int sm0 = g_sliceMs, fb0 = g_fallbackMs;
  if (!g_qpf.QuadPart) QueryPerformanceFrequency(&g_qpf);
  g_now = QpcNow; g_frame = FakeFrame; g_post = FakePost; g_sliceMs = 1; g_fallbackMs = 50;
  if (!g_ev) g_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
  g_fakeMainEv = CreateEventW(NULL, FALSE, FALSE, NULL); g_fakeMainQuit = 0;
  HANDLE t = CreateThread(NULL, 0, FakeMain, NULL, 0, NULL);
  for (int k = 0; k < 2; k++) {
    // k 0: the main thread runs jobs but the frame never moves (give-backs); k 1: it runs nothing before the first write
    ResetRun(); RunState& r = g_r;
    r.nDirs = 2; r.win[0] = w; r.d[0][0] = 32; r.win[1] = Moved(w, 32, 0); r.d[1][0] = -32;
    r.items[PS_O] = (Item*)objItems; r.n[PS_O] = nObj;
    SnapTake(objItems, nObj, -1);
    InterlockedExchange(&g_job, 0); g_lastFrame = -1; g_sameFrame = 0; g_fakeRuns = 0; g_fakeMainOn = k == 0;
    double t0 = QpcNow(); int d = Drive(); double ms = QpcNow() - t0;
    if (k == 0) {
      int vs = 0;
      Chk(d == 0 && r.done && r.simSlices > 0 && r.slicesMain >= 1 && g_fakeRuns > 1 && ms < 5000, "driver: frozen frame with give-backs falls back to the sim thread and ends");
      Chk(Verify(1 << H_OBJ, &vs) == 0 && vs > 0, "driver: round trip exact after the fallback");
    } else {
      Chk(d == 1 && !r.wrote && r.slices == 0 && g_job == 3, "driver: no main thread before the first write refuses, nothing written");
    }
  }
  g_fakeMainQuit = 1; if (t) { WaitForSingleObject(t, 2000); CloseHandle(t); }
  CloseHandle(g_fakeMainEv); g_fakeMainEv = NULL;
  InterlockedExchange(&g_job, 0); ResetRun();
  g_now = now0; g_frame = fr0; g_post = po0; g_sliceMs = sm0; g_fallbackMs = fb0;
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
static int __cdecl IcRun(int dx, int dz) { return RunImpl(dx, dz); }
static int __cdecl IcDamaged() { return (int)g_damaged; }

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
  g_verbose = (int)GetPrivateProfileIntW(L"Rebase", L"Verbose", 0, ini);
  g_fcReset = (int)GetPrivateProfileIntW(L"Rebase", L"FindClosestReset", 0, ini) == 1;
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
  if (!SelfCheck()) { Log("SKIP self-check failed"); return 0; }
  QueryPerformanceFrequency(&g_qpf);
  g_beforeL = BeforeL; g_afterL = AfterL;
  g_now = QpcNow; g_reinsert = EaReinsert; g_lotMoved = EaLotMoved; g_lockEnter = EaLockEnter; g_lockLeave = EaLockLeave;
  g_rcVt[0] = aAddRef; g_rcVt[1] = aRelease; g_rcVt[2] = (DWORD)(DWORD_PTR)RcDtor; g_rcVt[3] = aQuery; g_rcVt[4] = (DWORD)(DWORD_PTR)RcRun;
  g_rc.vt = g_rcVt; g_rc.ref = 1;                // our own reference: EA's Release never reaches 0
  g_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
  g_shapeOk = 1;
  static const AtlasIcall kIcs[] = {
    { "Atlas.RebaseNative::Version", (const void*)IcVersion }, { "Atlas.RebaseNative::Log", (const void*)IcLog },
    { "Atlas.RebaseNative::Drain", (const void*)IcDrain }, { "Atlas.RebaseNative::Run", (const void*)IcRun },
    { "Atlas.RebaseNative::Damaged", (const void*)IcDamaged } };
  const int nIc = (int)(sizeof kIcs / sizeof kIcs[0]);
  if (!AtlasIcallsAdd(kIcGroupRebase, "rebase", kIcs, nIc)) { Log("SKIP internal calls not registered"); return 0; }
  g_enabled = 1;
  Log("shape: %d/%d, entries behind a ts3native detour:%s", ok, kShapeN + 1, g_detoured[0] ? g_detoured : " none");
  Log("on (Enable=1, SliceMs=%d, FallbackMs=%d, Verbose=%d), version %d, shape %d/%d, %d internal calls registered", g_sliceMs, g_fallbackMs, g_verbose,
      RB_VERSION, ok, kShapeN + 1, nIc);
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
