// Terrain tile pager, game side (docs/044 TP-3). EA's terrain optimizer copy (N x N x 4 bytes, one 268.5 MB block at
// 8192 m, built on the HS-1 paths: Edit Town, bulldoze, Build mode terrain edits, dirty-terrain saves) lives in the
// region store host instead (atlas-oop.dll, terrain.inl); the game keeps a tile cache for the copy's only two readers.
//
// Switch: [Terrain] TilePager=0 (default off). [Terrain] TileBudgetMb=16 (4..64). [Terrain] Verbose=0.
// Needs the region store armed ([PagedLots] Oop=1, docs/025 §6.1): installed through AtlasPatchRegister, so it goes in
// when the store's gate passes and never when it stands down. Off or not armed: one line, nothing patched.
//
// Sites (Steam 1.67, expected bytes compared before anything is written; all or none):
//   O1 0xC883E0 size + allocate + copy + error pass -> Build (host), else EA's own code (trampoline)
//   O9 0xC88B30 threshold search over every chunk  -> Threshold (host), else trampoline
//   O10 0xC87C30 free                              -> Free (ours) or trampoline
//   O4 0xC885B9 error word load (triangle recursion) -> call StubE
//   O5 0xC88806 height load (vertex heights)         -> call StubH
// A copy of ours has a sentinel row table: entry 0 points at a no-access page, so a reader we missed faults at a known
// address (logged by a vectored handler) instead of reading garbage.
//
// Exactness: the host's copy is terrainopt.h, bit-identical to EA's (tools/selftest/terrainopt); the stubs return the
// word the vanilla load returns. Household Sims see vanilla results because every result is vanilla (docs/044 §2.5).
// Host failure at any point: the copy is rebuilt in process by EA's own code from the same height map (rollback), the
// object is a vanilla object again and every site serves it through EA's path. Never a half state.
//
// Threads: the copy is built on the thread that calls O1 (as in vanilla; host time about 0.9 s at 8192 m, polled).
// Reads take a shared SRW lock; a miss fetches the whole chunk box (5 x 5 tiles) with one or two channel calls on the
// reader's thread. A prefetch thread fetches the chunk boxes around the rings' viewer points and the last chunks built.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "atlas_oop.h"
#include "terrainopt.h"
#ifdef TP_TEST
#define ATLAS_A(x) (x)  // the host test links this file alone: Steam addresses as they are
#else
#include "atlas_sites.h"
#endif

extern const int g_verTp = 1;  // feature integer on atlas.cpp's start line

// Provided by atlas.cpp, oop.cpp and rings.cpp; the offline self-check (test-tiles/tiles.cpp) provides fakes.
void AtlasLogV(const char* fmt, va_list a);
bool AtlasOopArmed();
bool AtlasOopTerCall(uint32_t op, uint32_t arg, const void* in, uint32_t inLen, void* out, uint32_t cap, uint32_t* outLen, const char* name);
int AtlasRingsViewers(float* xm, float* zm, int max);
// heightpager.cpp (TP-5): a paged height map's sample pointer is a fake; its rows come through these
bool AtlasHeightIsPaged(const void* src);
bool AtlasHeightRows(const void* src, uint32_t row, uint32_t rows, uint32_t rowBytes, BYTE* dst);
const void* AtlasHeightFullView(const void* src);
#ifdef TP_TEST
extern uint32_t g_tpTestFlag;
static uint32_t ErrorPassFlag() { return g_tpTestFlag; }
#else
static uint32_t ErrorPassFlag() { return *(volatile BYTE*)(DWORD_PTR)ATLAS_A(0x118454C); }  // the byte 0xC87C60 tests (docs/044 §1.1 O3)
#endif

static void LogRaw(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }
static void Log(const char* fmt, ...) {
  char s[400];
  va_list a; va_start(a, fmt); _vsnprintf(s, sizeof s, fmt, a); va_end(a); s[sizeof s - 1] = 0;
  LogRaw("atlas:tiles %s", s);
}
static volatile LONG g_keys[8];  // light-key rate limit: the first 5 per key
static void LogKey(int key, const char* fmt, ...) {
  if (InterlockedIncrement(&g_keys[key]) > 5) return;
  char s[400];
  va_list a; va_start(a, fmt); _vsnprintf(s, sizeof s, fmt, a); va_end(a); s[sizeof s - 1] = 0;
  Log("%s", s);
}
enum { kKeyFetch, kKeyRollback, kKeySentinel, kKeyThr, kKeyBuild, kKeyOther };

// ---- EA's optimizer object (docs/044 §1.1) ----
#pragma pack(push, 4)
struct Opt {
  uint32_t* rows;     // +0x00 row table, row 0 = the block
  uint16_t thr, pad;  // +0x04
  uint32_t n, k;      // +0x08, +0x0C
  uint32_t levels;    // +0x10
  void* vec;          // +0x14
  uint32_t tris, splits, cs, chunk, x0, z0;  // +0x18 .. +0x2C
  float scale;        // +0x30
  uint8_t b34;        // +0x34
};
#pragma pack(pop)
static_assert(offsetof(Opt, thr) == 4 && offsetof(Opt, n) == 8 && offsetof(Opt, levels) == 0x10 && offsetof(Opt, vec) == 0x14 &&
              offsetof(Opt, cs) == 0x20 && offsetof(Opt, z0) == 0x2C && offsetof(Opt, scale) == 0x30 && offsetof(Opt, b34) == 0x34, "Opt layout");

typedef void(__fastcall* O1Fn)(Opt*, void*, const uint16_t*, uint32_t, uint32_t, float);
typedef float(__fastcall* O9Fn)(Opt*, void*, uint32_t, uint32_t, uint32_t);
typedef void(__fastcall* O10Fn)(Opt*, void*);
typedef void(__cdecl* EaFreeFn)(void*);
static O1Fn g_van1;    // EA's code through the trampolines (the test sets fakes)
static O9Fn g_van9;
static O10Fn g_van10;
static EaFreeFn g_eaFree;  // EA's free 0x4E3F70, set at install (the test sets a fake)

// ---- state ----
static int g_on, g_verbose, g_watch;  // g_watch: [Terrain] TilePager=2, only O9 hooked, EA's result hashed (exactness arm)
static uint32_t g_budgetMb = 16;
static uint32_t* g_sentTable;  // [0] = the no-access page
static BYTE* g_noAccess;
static SRWLOCK g_lk = SRWLOCK_INIT;     // table and slots: readers shared, insert / drop exclusive
static CRITICAL_SECTION g_cs;           // build, threshold, rollback, drop (one copy at a time)
static CRITICAL_SECTION g_fetchCs;      // the sync fetch buffer
static Opt* volatile g_obj;             // the object whose copy is ours (null: none)
static uint32_t g_gen, g_n, g_tw, g_count, g_stride, g_arg3;
static const uint16_t* g_src;
static float g_scale;
struct Slot { uint32_t key; volatile uint8_t used; uint32_t* data; };
static Slot* g_slots;
static uint32_t g_nSlots, g_hand;
static uint32_t* g_tbl;                 // tile -> slot index + 1 (0: not resident)
static BYTE* g_pieces[64];
static BYTE* g_syncBuf;                 // kOopPayload-sized answer buffers
static BYTE* g_workBuf;
static BYTE* g_putBuf;
static volatile LONG g_recent[8];       // last chunk boxes missed (tile key of their corner + 1), for the prefetch
static volatile LONG g_recentAt;

// counters (hits are approximate: plain increments from several threads)
static volatile LONG c_hits, c_misses, c_tiles, c_calls, c_prefetched, c_builds, c_buildMs, c_uploadMs, c_hostMs, c_thr, c_thrMs,
    c_rollbacks, c_vanilla, c_sentinel, c_evicted, c_worstUs;
static volatile LONG c_hist[24];        // fetch latency, bucket b = [2^b, 2^(b+1)) us

static uint32_t Pct(double p) {
  LONG tot = 0;
  for (int i = 0; i < 24; i++) tot += c_hist[i];
  if (!tot) return 0;
  LONG at = 0;
  for (int i = 0; i < 24; i++) { at += c_hist[i]; if (at >= tot * p) return 2u << i; }
  return 1u << 24;
}
// FNV-1a over every threshold search: arguments and every field EA's 0xC88B30 leaves, in call order. Equal hashes on
// the pager and watch arms = the same thresholds (docs/044 TP-4).
static CRITICAL_SECTION g_hashCs;
static volatile LONG g_hashN;
static uint32_t g_hash = 2166136261u;
static void Summary(const char* why) {
  Log("summary (%s): hits %ld misses %ld tiles %ld (prefetched %ld) calls %ld evicted %ld, fetch p50 <%u us p99 <%u us worst %ld us; builds %ld "
      "(upload %ld ms, host build %ld ms, total %ld ms), thresholds %ld (%ld ms); rollbacks %ld, vanilla copies %ld, sentinel faults %ld",
      why, c_hits, c_misses, c_tiles, c_prefetched, c_calls, c_evicted, Pct(0.5), Pct(0.99), c_worstUs, c_builds, c_uploadMs, c_hostMs, c_buildMs, c_thr,
      c_thrMs, c_rollbacks, c_vanilla, c_sentinel);
  Log("thresholds (%s): %ld calls, hash 0x%08lX", why, g_hashN, (unsigned long)g_hash);
}
static double Us() { LARGE_INTEGER q, f; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f); return q.QuadPart * 1e6 / f.QuadPart; }
static void Max(volatile LONG* v, LONG x) { for (LONG o = *v; o < x && InterlockedCompareExchange(v, x, o) != o; o = *v) {} }

// ---- cache ----
static bool CacheAlloc(uint32_t n) {  // with g_cs held, g_lk exclusive
  g_n = n, g_tw = (n + kAoTileSide - 1) / kAoTileSide;
  g_tbl = (uint32_t*)VirtualAlloc(NULL, (SIZE_T)g_tw * g_tw * 4, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  g_nSlots = g_budgetMb * (1u << 20) / kAoTile;
  g_slots = (Slot*)VirtualAlloc(NULL, g_nSlots * sizeof(Slot), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!g_tbl || !g_slots) return false;
  const uint32_t perPiece = (1u << 20) / kAoTile;
  for (uint32_t p = 0; p * perPiece < g_nSlots; p++) {  // 1 MB pieces: nothing large, nothing contiguous above 1 MB
    g_pieces[p] = (BYTE*)VirtualAlloc(NULL, 1u << 20, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_pieces[p]) return false;
    for (uint32_t i = 0; i < perPiece && p * perPiece + i < g_nSlots; i++) g_slots[p * perPiece + i] = { 0xFFFFFFFFu, 0, (uint32_t*)(g_pieces[p] + i * kAoTile) };
  }
  g_hand = 0;
  return true;
}
static void CacheFree() {  // with g_lk exclusive
  for (int p = 0; p < 64; p++) if (g_pieces[p]) { VirtualFree(g_pieces[p], 0, MEM_RELEASE); g_pieces[p] = NULL; }
  if (g_slots) VirtualFree(g_slots, 0, MEM_RELEASE);
  if (g_tbl) VirtualFree(g_tbl, 0, MEM_RELEASE);
  g_slots = NULL, g_tbl = NULL, g_nSlots = 0, g_tw = 0;
}
// used: 1 for a tile a reader asked for, 0 for a prefetched one (first to go if nobody reads it). With g_lk exclusive.
static void Insert(uint32_t key, const uint32_t* data, uint8_t used) {
  if (!g_tbl || g_tbl[key]) return;
  for (;;) {  // clock: a slot used since the last pass gets one more pass
    Slot& s = g_slots[g_hand];
    const uint32_t i = g_hand;
    g_hand = (g_hand + 1) % g_nSlots;
    if (s.key != 0xFFFFFFFFu && s.used) { s.used = 0; continue; }
    if (s.key != 0xFFFFFFFFu) { g_tbl[s.key] = 0; c_evicted++; }
    memcpy(s.data, data, kAoTile);
    s.key = key, s.used = used;
    g_tbl[key] = i + 1;
    return;
  }
}
static bool Resident(uint32_t key) {
  AcquireSRWLockShared(&g_lk);
  const bool r = g_tbl && g_tbl[key];
  ReleaseSRWLockShared(&g_lk);
  return r;
}

// Fetch up to 16 tiles of generation `gen` into the cache. buf: kOopPayload bytes.
static bool Fetch(uint32_t gen, const uint32_t* keys, uint32_t n, BYTE* buf, bool prefetch) {
  if (!n) return true;
  BYTE in[sizeof(AoTerTilesIn) + 16 * 4];
  AoTerTilesIn h{gen, n};
  memcpy(in, &h, sizeof h), memcpy(in + sizeof h, keys, n * 4);
  uint32_t got = 0;
  const double t0 = Us();
  const bool ok = AtlasOopTerCall(kAoTerTiles, 0, in, (uint32_t)(sizeof h + n * 4), buf, 256u << 10, &got, "tiles") && got == n * kAoTile;
  const LONG us = (LONG)(Us() - t0);
  InterlockedIncrement(&c_calls);
  if (!ok) return false;
  int b = 0;
  while (b < 23 && (2 << b) <= us) b++;
  InterlockedIncrement(&c_hist[b]);
  Max(&c_worstUs, us);
  AcquireSRWLockExclusive(&g_lk);
  if (g_obj && g_gen == gen)  // protocol key tz << 16 | tx, table index tz * tw + tx
    for (uint32_t i = 0; i < n; i++) Insert((keys[i] >> 16) * g_tw + (keys[i] & 0xFFFF), (const uint32_t*)(buf + i * kAoTile), prefetch ? 0 : 1);
  ReleaseSRWLockExclusive(&g_lk);
  InterlockedExchangeAdd(&c_tiles, (LONG)n);
  if (prefetch) InterlockedExchangeAdd(&c_prefetched, (LONG)n);
  return true;
}

// The missing tiles of a box of vertices, fetched 16 per call. False: a call failed.
static bool FetchBox(uint32_t gen, uint32_t z0, uint32_t x0, uint32_t z1, uint32_t x1, BYTE* buf, bool prefetch, uint32_t* budget) {
  uint32_t keys[16], n = 0;
  const uint32_t tz1 = (z1 < g_n ? z1 : g_n - 1) / kAoTileSide, tx1 = (x1 < g_n ? x1 : g_n - 1) / kAoTileSide;
  for (uint32_t tz = z0 / kAoTileSide; tz <= tz1; tz++)
    for (uint32_t tx = x0 / kAoTileSide; tx <= tx1; tx++) {
      const uint32_t key = tz * g_tw + tx;
      if (Resident(key)) continue;
      if (budget) { if (!*budget) return true; --*budget; }
      keys[n++] = (tz << 16) | tx;
      if (n == 16) { if (!Fetch(gen, keys, n, buf, prefetch)) return false; n = 0; }
    }
  return Fetch(gen, keys, n, buf, prefetch);
}

// ---- host calls ----
static bool Status(AoTerStatus* s) {
  uint32_t got = 0;
  return AtlasOopTerCall(kAoTerStatus, 0, NULL, 0, s, sizeof *s, &got, "terstatus") && got == sizeof *s;
}
static void End(uint32_t gen) { AtlasOopTerCall(kAoTerEnd, 0, &gen, 4, NULL, 0, NULL, "terend"); }

static void DropOurs(const char* why) {  // with g_cs held
  if (!g_obj) return;
  AcquireSRWLockExclusive(&g_lk);
  g_obj = NULL;
  CacheFree();
  ReleaseSRWLockExclusive(&g_lk);
  End(g_gen);
  Summary(why);
}

// Host build of the copy for `o`. With g_cs held. False: nothing of ours is left (the caller goes vanilla).
static bool HostBuild(Opt* o, const uint16_t* src, uint32_t stride, uint32_t count, uint32_t k, uint32_t n) {
  const double t0 = Us();
  ++g_gen;
  AoTerBegin b{g_gen, k, n, count, ErrorPassFlag() ? 1u : 0u, 0};
  bool ok = false;
  for (int i = 0; i < 400 && !(ok = AtlasOopTerCall(kAoTerBegin, 0, &b, sizeof b, NULL, 0, NULL, "terbegin")); i++) {
    if (!AtlasOopArmed()) break;
    Sleep(5);  // the host may still finish a search of the previous copy
  }
  if (!ok) { LogKey(kKeyBuild, "build gen %u: Begin refused", g_gen); return false; }
  const uint32_t rowBytes = count * 2, per = ((256u << 10) - (uint32_t)sizeof(AoTerPut)) / rowBytes;
  const bool paged = AtlasHeightIsPaged(src);
  for (uint32_t r = 0; r < count; r += per) {
    const uint32_t rows = per < count - r ? per : count - r;
    AoTerPut p{g_gen, r, rows, 0};
    memcpy(g_putBuf, &p, sizeof p);
    if (paged) {
      if (!AtlasHeightRows(src, r, rows, rowBytes, g_putBuf + sizeof p)) { LogKey(kKeyBuild, "build gen %u: paged height rows %u.. unreadable", g_gen, r); End(g_gen); return false; }
    } else
      for (uint32_t i = 0; i < rows; i++) memcpy(g_putBuf + sizeof p + (size_t)i * rowBytes, (const BYTE*)src + (size_t)(r + i) * stride, rowBytes);
    if (!AtlasOopTerCall(kAoTerPut, 0, g_putBuf, (uint32_t)(sizeof p + (size_t)rows * rowBytes), NULL, 0, NULL, "terput")) {
      LogKey(kKeyBuild, "build gen %u: Put failed at row %u", g_gen, r);
      End(g_gen);
      return false;
    }
  }
  const double t1 = Us();
  if (!AtlasOopTerCall(kAoTerBuild, 0, &g_gen, 4, NULL, 0, NULL, "terbuild")) { LogKey(kKeyBuild, "build gen %u: Build refused", g_gen); End(g_gen); return false; }
  AoTerStatus s{};
  for (int i = 0; i < 6000; i++) {  // 30 s; the host takes about 0.9 s at 8192 m
    if (!Status(&s) || s.gen != g_gen || s.state == kAoTerBad || s.state == kAoTerReady) break;
    Sleep(5);
  }
  if (s.gen != g_gen || s.state != kAoTerReady) { LogKey(kKeyBuild, "build gen %u: host state %u", g_gen, s.state); End(g_gen); return false; }
  AcquireSRWLockExclusive(&g_lk);
  CacheFree();
  ok = CacheAlloc(n);
  if (ok) g_obj = o;
  else CacheFree();
  ReleaseSRWLockExclusive(&g_lk);
  if (!ok) { LogKey(kKeyBuild, "build gen %u: cache allocation failed", g_gen); End(g_gen); return false; }
  const LONG up = (LONG)((t1 - t0) / 1000), all = (LONG)((Us() - t0) / 1000);
  InterlockedIncrement(&c_builds), InterlockedExchangeAdd(&c_uploadMs, up), InterlockedExchangeAdd(&c_hostMs, (LONG)s.buildMs), InterlockedExchangeAdd(&c_buildMs, all);
  Log("build gen %u: N %u count %u flag %u: upload %ld ms, host build %u ms, total %ld ms; copy in the host (%u MB), cache %u MB", g_gen, n, count, b.flag, up,
      s.buildMs, all, s.hostMb, g_budgetMb);
  return true;
}

// EA's own copy build reads the source in place: a paged height map (TP-5) is mapped whole for it (null if no room).
static const uint16_t* RealSrc(const uint16_t* src) {
  if (!AtlasHeightIsPaged(src)) return src;
  const uint16_t* p = (const uint16_t*)AtlasHeightFullView(src);
  if (!p) LogKey(kKeyRollback, "EA's copy build needs the whole paged height map and there is no room for it: it will fault");
  return p ? p : src;
}
bool AtlasTilePagerOn() { return g_on == 1 && g_van1 != NULL; }

// Rebuild `o` in process by EA's own code from the saved height map (host failure). With g_cs held.
static void Rollback(Opt* o, const char* why) {
  if (o != g_obj) return;
  const uint32_t gen = g_gen;
  AcquireSRWLockExclusive(&g_lk);
  g_obj = NULL;
  CacheFree();
  ReleaseSRWLockExclusive(&g_lk);
  End(gen);
  InterlockedIncrement(&c_rollbacks);
  LogKey(kKeyRollback, "rollback gen %u (%s): the copy is built in process by EA's code, N %u", gen, why, g_n);
  o->rows = NULL, o->n = 0;  // EA's sizing sees a new N and frees nothing
  g_van1(o, NULL, RealSrc(g_src), g_stride, g_arg3, g_scale);
  Summary("rollback");
}

// ---- replacements ----
static void __fastcall O1(Opt* o, void*, const uint16_t* src, uint32_t stride, uint32_t arg3, float scale) {
  EnterCriticalSection(&g_cs);
  uint32_t k, n;
  topt::size_for(arg3, k, n);
  const uint32_t count = arg3 + 1;
  const bool ours = o->rows == g_sentTable;
  const bool want = g_on && AtlasOopArmed() && topt::shape_ok(k, n, count) && (!g_obj || g_obj == o);
  if (ours) DropOurs("rebuild");
  if (!want) {
    if (ours) o->rows = NULL, o->n = 0;  // EA's code must not free our sentinel
    InterlockedIncrement(&c_vanilla);
    LeaveCriticalSection(&g_cs);
    g_van1(o, NULL, RealSrc(src), stride, arg3, scale);
    return;
  }
  // EA's field writes (0xC883E0): scale and k always; on a new N +0x14/+0x10/+0x34 are cleared. An EA block of an
  // earlier vanilla copy goes now (EA would reuse it at the same N; ours replaces it).
  o->scale = scale, o->k = k;
  if (o->rows && !ours) { g_eaFree((void*)(DWORD_PTR)o->rows[0]); g_eaFree(o->rows); }
  if (n != o->n) o->vec = NULL, o->levels = 0, o->b34 = 0;
  o->rows = NULL, o->n = 0;  // until our copy is ready; EA's code sees "no copy" if it has to take over
  g_src = src, g_stride = stride, g_arg3 = arg3, g_scale = scale, g_count = count;
  if (HostBuild(o, src, stride, count, k, n)) {
    o->n = n;
    o->rows = g_sentTable;
    LeaveCriticalSection(&g_cs);
    return;
  }
  InterlockedIncrement(&c_rollbacks);
  LogKey(kKeyRollback, "build failed: the copy is built in process by EA's code, N %u", n);
  LeaveCriticalSection(&g_cs);
  g_van1(o, NULL, RealSrc(src), stride, arg3, scale);
}

static void Fold(const Opt* o, uint32_t budget, uint32_t cs, uint32_t cap) {
  const uint32_t v[11] = {budget, cs, cap, o->thr, o->levels, o->tris, o->splits, o->cs, o->chunk, o->x0, o->z0};
  EnterCriticalSection(&g_hashCs);
  for (uint32_t w : v)
    for (int b = 0; b < 4; b++) g_hash = (g_hash ^ ((w >> (8 * b)) & 0xFF)) * 16777619u;
  const LONG n = ++g_hashN;
  const uint32_t h = g_hash;
  LeaveCriticalSection(&g_hashCs);
  if (g_verbose || n <= 5)
    Log("threshold #%ld: budget %u cs %u cap %u -> %u levels %u tris %u splits %u chunk %u x0 %u z0 %u, hash 0x%08X", n, budget, cs, cap, o->thr,
        o->levels, o->tris, o->splits, o->chunk, o->x0, o->z0, h);
}
static float __fastcall O9Pager(Opt* o, uint32_t budget, uint32_t cs, uint32_t cap);
static float __fastcall O9(Opt* o, void*, uint32_t budget, uint32_t cs, uint32_t cap) {
  const float r = g_watch ? g_van9(o, NULL, budget, cs, cap) : O9Pager(o, budget, cs, cap);
  Fold(o, budget, cs, cap);
  return r;
}
static float __fastcall O9Pager(Opt* o, uint32_t budget, uint32_t cs, uint32_t cap) {
  EnterCriticalSection(&g_cs);
  if (o->rows != g_sentTable) { LeaveCriticalSection(&g_cs); return g_van9(o, NULL, budget, cs, cap); }
  static uint32_t seq;
  AoTerThrIn t{g_gen, ++seq, budget, cs, cap, 0};
  const double t0 = Us();
  bool ok = AtlasOopTerCall(kAoTerThreshold, 0, &t, sizeof t, NULL, 0, NULL, "terthreshold");
  AoTerStatus s{};
  for (int i = 0; ok && i < 6000; i++) {
    if (!(ok = Status(&s) && s.gen == g_gen && s.state == kAoTerReady)) break;
    if (s.thrSeq == t.seq) break;
    Sleep(5);
  }
  if (!ok || s.thrSeq != t.seq) {
    Rollback(o, "threshold failed");
    LeaveCriticalSection(&g_cs);
    return g_van9(o, NULL, budget, cs, cap);
  }
  o->thr = (uint16_t)s.thr.thr, o->levels = s.thr.levels, o->tris = s.thr.tris, o->splits = s.thr.splits, o->cs = s.thr.cs;
  o->chunk = s.thr.chunk, o->x0 = s.thr.x0, o->z0 = s.thr.z0;
  const LONG ms = (LONG)((Us() - t0) / 1000);
  InterlockedIncrement(&c_thr), InterlockedExchangeAdd(&c_thrMs, ms);
  if (g_verbose) Log("threshold gen %u in the host: %ld ms", g_gen, ms);
  LeaveCriticalSection(&g_cs);
  return (float)(int)s.thr.thr;  // EA returns it through fild
}

static void __fastcall O10(Opt* o, void*) {
  EnterCriticalSection(&g_cs);
  if (o->rows != g_sentTable) { LeaveCriticalSection(&g_cs); g_van10(o, NULL); return; }
  if (o == g_obj) DropOurs("free");
  o->rows = NULL, o->vec = NULL, o->levels = 0, o->b34 = 0, o->n = 0;  // EA's field writes in 0xC87C30
  LeaveCriticalSection(&g_cs);
}

// ---- the two loads ----
static uint32_t Read(Opt* o, uint32_t idx, int hi) {
  for (int attempt = 0;; attempt++) {
    if (o->rows != g_sentTable) return ((const uint16_t*)o->rows[0])[idx * 2 + hi];  // vanilla object (or rolled back)
    AcquireSRWLockShared(&g_lk);
    const uint32_t n = g_n;
    const bool mine = g_obj == o && n;
    if (mine) {
      const uint32_t z = idx / n, x = idx - z * n, key = (z / kAoTileSide) * g_tw + x / kAoTileSide;
      const uint32_t s = g_tbl[key];
      if (s) {
        Slot& sl = g_slots[s - 1];
        const uint32_t v = sl.data[(z % kAoTileSide) * kAoTileSide + x % kAoTileSide];
        sl.used = 1;
        ReleaseSRWLockShared(&g_lk);
        c_hits++;
        return hi ? v >> 16 : v & 0xFFFF;
      }
    }
    ReleaseSRWLockShared(&g_lk);
    if (!mine || attempt >= 3) {
      // !mine: O1 / O10 of this object runs on another thread right now; wait for it. attempt >= 3: the box did not
      // stay resident (budget below one chunk box): the copy goes back in process.
      EnterCriticalSection(&g_cs);
      if (mine && o->rows == g_sentTable) Rollback(o, "tile would not stay resident");
      LeaveCriticalSection(&g_cs);
      if (!mine && attempt > 1000) { LogKey(kKeyOther, "BUG: sentinel object 0x%p without a copy", (void*)o); return 0; }
      continue;
    }
    // miss: the whole chunk box of the chunk being built (fields set by 0xC888F0), on this thread
    InterlockedIncrement(&c_misses);
    EnterCriticalSection(&g_fetchCs);
    const uint32_t gen = g_gen, z = idx / n, x = idx - z * n;
    const bool box = o->cs >= 4 && o->cs < n && o->z0 <= z && z <= o->z0 + o->cs && o->x0 <= x && x <= o->x0 + o->cs;
    const bool ok = box ? FetchBox(gen, o->z0, o->x0, o->z0 + o->cs, o->x0 + o->cs, g_syncBuf, false, NULL) : FetchBox(gen, z, x, z, x, g_syncBuf, false, NULL);
    if (box) { const LONG at = InterlockedIncrement(&g_recentAt) & 7; g_recent[at] = (LONG)((o->z0 << 16) | o->x0) + 1; }
    LeaveCriticalSection(&g_fetchCs);
    if (!ok) {
      LogKey(kKeyFetch, "fetch of gen %u failed at index %u", gen, idx);
      EnterCriticalSection(&g_cs);
      if (o->rows == g_sentTable) Rollback(o, "fetch failed");
      LeaveCriticalSection(&g_cs);
    }
  }
}
extern "C" uint32_t __cdecl TpReadE(Opt* o, uint32_t idx) { return Read(o, idx, 1); }
extern "C" uint32_t __cdecl TpReadH(Opt* o, uint32_t idx) { return Read(o, idx, 0); }

// 0xC885B9: in edi = index, esi = this; out dx. Keeps eax, ebx, ebp, esi, edi and every XMM register.
extern "C" __declspec(naked) void TpStubE() {
  __asm {
    push eax
    push ecx
    sub esp, 128
    movdqu [esp], xmm0
    movdqu [esp + 16], xmm1
    movdqu [esp + 32], xmm2
    movdqu [esp + 48], xmm3
    movdqu [esp + 64], xmm4
    movdqu [esp + 80], xmm5
    movdqu [esp + 96], xmm6
    movdqu [esp + 112], xmm7
    push edi
    push esi
    call TpReadE
    add esp, 8
    mov edx, eax
    movdqu xmm0, [esp]
    movdqu xmm1, [esp + 16]
    movdqu xmm2, [esp + 32]
    movdqu xmm3, [esp + 48]
    movdqu xmm4, [esp + 64]
    movdqu xmm5, [esp + 80]
    movdqu xmm6, [esp + 96]
    movdqu xmm7, [esp + 112]
    add esp, 128
    pop ecx
    pop eax
    ret
  }
}
// 0xC88806: in ebx = index, eax = this; out ecx (zero-extended). Keeps eax, ebx, ebp, esi, edi and every XMM register.
extern "C" __declspec(naked) void TpStubH() {
  __asm {
    push eax
    push edx
    sub esp, 128
    movdqu [esp], xmm0
    movdqu [esp + 16], xmm1
    movdqu [esp + 32], xmm2
    movdqu [esp + 48], xmm3
    movdqu [esp + 64], xmm4
    movdqu [esp + 80], xmm5
    movdqu [esp + 96], xmm6
    movdqu [esp + 112], xmm7
    push ebx
    push eax
    call TpReadH
    add esp, 8
    mov ecx, eax
    movdqu xmm0, [esp]
    movdqu xmm1, [esp + 16]
    movdqu xmm2, [esp + 32]
    movdqu xmm3, [esp + 48]
    movdqu xmm4, [esp + 64]
    movdqu xmm5, [esp + 80]
    movdqu xmm6, [esp + 96]
    movdqu xmm7, [esp + 112]
    add esp, 128
    pop edx
    pop eax
    ret
  }
}

// ---- prefetch ----
static DWORD WINAPI Prefetch(LPVOID) {
  for (;;) {
    Sleep(100);
    if (!g_obj) continue;
    const uint32_t gen = g_gen, n = g_n, cs = 256;
    if (!n || n <= cs) continue;
    uint32_t budget = g_nSlots / 2;  // never prefetch more than half the cache
    float vx[16], vz[16];
    const int nv = AtlasRingsViewers(vx, vz, 16);  // camera target, household and selected Sims (rings), metres = vertices
    // shortcut: 1 m per vertex (EA worlds); upgrade by reading the height map's sample spacing if a world differs
    bool ok = true;
    for (int i = 0; ok && i < nv && budget; i++) {
      if (vx[i] < 0 || vz[i] < 0 || vx[i] >= n || vz[i] >= n) continue;
      const uint32_t cz = (uint32_t)vz[i] / cs * cs, cx = (uint32_t)vx[i] / cs * cs;
      ok = FetchBox(gen, cz > cs ? cz - cs : 0, cx > cs ? cx - cs : 0, cz + 2 * cs, cx + 2 * cs, g_workBuf, true, &budget);
    }
    for (int i = 0; ok && i < 8 && budget; i++) {  // the neighbours of the chunks built last
      const LONG r = g_recent[i];
      if (!r) continue;
      const uint32_t z0 = (uint32_t)(r - 1) >> 16, x0 = (uint32_t)(r - 1) & 0xFFFF;
      ok = FetchBox(gen, z0 > cs ? z0 - cs : 0, x0 > cs ? x0 - cs : 0, z0 + 2 * cs, x0 + 2 * cs, g_workBuf, true, &budget);
    }
  }
}

// ---- sentinel faults ----
static LONG CALLBACK Veh(EXCEPTION_POINTERS* e) {
  if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && g_noAccess) {
    const ULONG_PTR a = e->ExceptionRecord->ExceptionInformation[1];
    if (a >= (ULONG_PTR)g_noAccess && a < (ULONG_PTR)g_noAccess + 0x10000) {
      InterlockedIncrement(&c_sentinel);
      LogKey(kKeySentinel, "SENTINEL FAULT: a reader of the optimizer copy we do not redirect, eip 0x%08lX, address 0x%08lX", (unsigned long)e->ContextRecord->Eip,
             (unsigned long)a);
    }
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

// ---- install ----
struct Site { uint32_t at; BYTE expect[10]; int n; };
static const Site kO1 = {0xC883E0, {0xF3, 0x0F, 0x10, 0x44, 0x24, 0x10}, 6};
static const Site kO9 = {0xC88B30, {0x8B, 0x44, 0x24, 0x08, 0x81, 0xEC, 0xD0, 0x00, 0x00, 0x00}, 10};
static const Site kO10 = {0xC87C30, {0x53, 0x56, 0x8B, 0xF1, 0x8B, 0x06}, 6};
static const Site kO4 = {0xC885B9, {0x8B, 0x16, 0x8B, 0x0A, 0x66, 0x8B, 0x54, 0xB9, 0x02}, 9};
static const Site kO5 = {0xC88806, {0x8B, 0x08, 0x8B, 0x11, 0x0F, 0xB7, 0x0C, 0x9A}, 8};

static bool Write(uint32_t at, const BYTE* b, int n) {
  DWORD old;
  if (!VirtualProtect((void*)(DWORD_PTR)at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
  memcpy((void*)(DWORD_PTR)at, b, n);
  VirtualProtect((void*)(DWORD_PTR)at, n, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)at, n);
  return !memcmp((void*)(DWORD_PTR)at, b, n);
}
static void Rel(BYTE* p, BYTE op, uint32_t from, const void* to, int n) {  // op rel32 at `from`, nops to n bytes
  p[0] = op;
  *(int32_t*)(p + 1) = (int32_t)((uint32_t)(DWORD_PTR)to - (from + 5));
  for (int i = 5; i < n; i++) p[i] = 0x90;
}
static void* Tramp(BYTE* mem, const Site& s) {  // the original first bytes, then jmp back
  memcpy(mem, s.expect, s.n);
  Rel(mem + s.n, 0xE9, (uint32_t)(DWORD_PTR)(mem + s.n), (void*)(DWORD_PTR)(ATLAS_A(s.at) + s.n), 5);
  return mem;
}

static bool Setup() {
  InitializeCriticalSection(&g_cs);
  InitializeCriticalSection(&g_fetchCs);
  g_noAccess = (BYTE*)VirtualAlloc(NULL, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
  g_sentTable = (uint32_t*)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  g_syncBuf = (BYTE*)VirtualAlloc(NULL, 3 * (256u << 10), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!g_noAccess || !g_sentTable || !g_syncBuf) return false;
  g_sentTable[0] = (uint32_t)(DWORD_PTR)g_noAccess;
  g_workBuf = g_syncBuf + (256u << 10), g_putBuf = g_workBuf + (256u << 10);
  AddVectoredExceptionHandler(1, Veh);
  HANDLE t = CreateThread(NULL, 0, Prefetch, NULL, 0, NULL);
  if (!t) return false;
  CloseHandle(t);
  return true;
}

#ifndef TP_TEST
// EA 1.69 gate (atlas_sites.h): the five sites and their shapes, the error-pass byte and EA's free
extern "C" bool AtlasGateTerrain() {
  AtlasGate g; AtlasGateBegin(&g, "terrain pager", kAtlasTagTerrain);
  const Site* all[5] = {&kO1, &kO9, &kO10, &kO4, &kO5};
  for (const Site* s : all) AtlasGateShape(&g, s->at, 0, s->expect, s->n, "terrain pager site");
  AtlasGateSite(&g, 0x118454C, "error-pass byte");
  AtlasGateSite(&g, 0x4E3F70, "EA free");
  return AtlasGateEnd(&g);
}
bool AtlasTilePagerInstall(const char* ini) {
  const int mode = (int)GetPrivateProfileIntA("Terrain", "TilePager", 0, ini);
  g_on = mode == 1, g_watch = mode == 2;
  g_eaFree = (EaFreeFn)(DWORD_PTR)ATLAS_A(0x4E3F70);
  if (AtlasEdition() == kAtlasEdEa169 && !AtlasGateTerrain()) { g_on = 0, g_watch = 0; return false; }
  InitializeCriticalSection(&g_hashCs);
  g_verbose = (int)GetPrivateProfileIntA("Terrain", "Verbose", 0, ini);
  int mb = (int)GetPrivateProfileIntA("Terrain", "TileBudgetMb", 16, ini);
  g_budgetMb = (uint32_t)(mb < 4 ? 4 : mb > 64 ? 64 : mb);
  if (g_watch) {  // exactness arm: EA's copy in process, only 0xC88B30 detoured to hash EA's own result
    BYTE* tr = (BYTE*)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    BYTE p[10];
    if (!tr || AtlasShapeCmp(kO9.at, 0, kO9.expect, kO9.n)) { Log("SKIP: watch: bytes at 0x%08X differ: nothing patched", kO9.at); g_watch = 0; return false; }
    g_van9 = (O9Fn)Tramp(tr, kO9);
    Rel(p, 0xE9, ATLAS_A(kO9.at), (void*)O9, kO9.n);
    if (!Write(ATLAS_A(kO9.at), p, kO9.n)) { Log("SKIP: watch: write failed"); g_watch = 0; return false; }
    Log("watch: O9 0xC88B30 hashed, EA's copy in process (TilePager=2, exactness arm)");
    return true;
  }
  if (!g_on) { Log("off ([Terrain] TilePager=0)"); return false; }
  // With Oop=1 the registry is released only by the store's arming (oop.cpp, just before its state turns armed); with
  // Oop=0 it is released in DllMain, and the pager must not go in. Each build checks AtlasOopArmed() again.
  if (GetPrivateProfileIntA("PagedLots", "Oop", 0, ini) != 1) { Log("off: needs the region store ([PagedLots] Oop=1, docs/025)"); g_on = 0; return false; }
  const Site* all[5] = {&kO1, &kO9, &kO10, &kO4, &kO5};
  for (const Site* s : all)
    if (AtlasShapeCmp(s->at, 0, s->expect, s->n)) {
      Log("SKIP: bytes at 0x%08X differ (not Steam 1.67, or another mod patched it): nothing patched", s->at);
      g_on = 0;
      return false;
    }
  BYTE* tr = (BYTE*)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (!tr || !Setup()) { Log("SKIP: setup failed (error %lu): nothing patched", GetLastError()); g_on = 0; return false; }
  g_van1 = (O1Fn)Tramp(tr, kO1), g_van9 = (O9Fn)Tramp(tr + 32, kO9), g_van10 = (O10Fn)Tramp(tr + 64, kO10);
  BYTE p[5][10];
  Rel(p[0], 0xE9, ATLAS_A(kO1.at), (void*)O1, kO1.n), Rel(p[1], 0xE9, ATLAS_A(kO9.at), (void*)O9, kO9.n), Rel(p[2], 0xE9, ATLAS_A(kO10.at), (void*)O10, kO10.n);
  Rel(p[3], 0xE8, ATLAS_A(kO4.at), (void*)TpStubE, kO4.n), Rel(p[4], 0xE8, ATLAS_A(kO5.at), (void*)TpStubH, kO5.n);
  // loads first (they serve vanilla objects unchanged), the entries last; any failure puts every site back
  const int order[5] = {3, 4, 2, 1, 0};
  for (int i = 0; i < 5; i++)
    if (!Write(ATLAS_A(all[order[i]]->at), p[order[i]], all[order[i]]->n)) {
      for (int j = 0; j <= i; j++) Write(ATLAS_A(all[order[j]]->at), all[order[j]]->expect, all[order[j]]->n);
      Log("SKIP: write at 0x%08X failed: every site restored", all[order[i]]->at);
      g_on = 0;
      return false;
    }
  Log("on: 5 sites (O1 0xC883E0, O9 0xC88B30, O10 0xC87C30, loads 0xC885B9 0xC88806), cache %u MB in 1 MB pieces, sentinel page 0x%08lX",
      g_budgetMb, (unsigned long)(DWORD_PTR)g_noAccess);
  return true;
}
#endif

// World quit: no copy survives a world (the plugin also frees on Forget-all). The object itself is EA's; it is freed
// through O10 by EA's unload, so only our side goes here.
void AtlasTilePagerWorldQuit() {
  if (g_watch) { Summary("world quit"); return; }
  if (!g_on) return;
  EnterCriticalSection(&g_cs);
  Opt* o = g_obj;
  if (o) {
    DropOurs("world quit");
    o->rows = NULL, o->vec = NULL, o->levels = 0, o->b34 = 0, o->n = 0;  // as EA's free: a later read is EA's null read, not ours
  }
  else Summary("world quit");
  LeaveCriticalSection(&g_cs);
  for (int i = 0; i < 8; i++) g_recent[i] = 0;
}
