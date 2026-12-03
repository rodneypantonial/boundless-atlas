// Paint tile pager, game side (docs/044 TP-6). EA's terrain paint layers (one 256-byte block per non-uniform 16 x 16 m
// tile per layer, about 140 MB at 8192 m, resident in EA's heap for the whole session) live in the region store host
// (atlas-oop.dll, paint.inl) instead; the game keeps an 8 MB cache of blocks for the four play readers.
//
// Switch: [Terrain] PaintPager=0 (default off; 2 = watch arm: readers and loader hooked for the hash, nothing paged).
// [Terrain] PaintBudgetMb=8 (2..64). [Terrain] PaintHash=0 (1: fold every reader call into a per-reader hash).
// Mode 1 needs the region store armed ([PagedLots] Oop=1, docs/025 §6.1): installed through AtlasPatchRegister.
//
// Sites (Steam 1.67, expected bytes compared before anything is written; all or none):
//   0xC21B60 layer free, 0xC21C20 entry set, 0xC21BC0 block alloc   -> ours first (our blocks never reach EA's heap)
//   0xC22360 P1 rect copy, 0xC23800 P2 presence, 0xC22EF0 P3 triangle, 0xC21FF0 P4 point -> fill the footprint, EA's code
//   0xC22A70 paint saver ("Save World" tool only)                    -> the map goes resident first, EA's code
//   0xC238E0 paint loader                                             -> blocks staged in our pieces, paged on return
// A paged-out entry is the sentinel S (> 0xFF, inside a no-access range): a reader we missed faults at a known address
// (logged with its EIP by a vectored handler) instead of reading garbage.
//
// Exactness: every reader names its footprint in its arguments; the pager puts the exact 256 bytes EA loaded into every
// paged entry of that footprint, then runs EA's own reader. All-zero blocks become entry 0 at the commit, which is what
// EA's own P2 and saver do to them (0xC2370E, 0xC22844), and every reader gives the same result for both (oracle).
// Household Sims: paint is texture weight only, no Sim reads it (docs/044 §8.3).
//
// Host failure, sidecar: the commit also writes every block to a local temp file (deleted on close). Any failed store
// call refills every paged entry from the cache and that file into our pieces (the vanilla resident state, outside EA's
// heap) and the pager stays off for the session. World quit, a reload and "Save World" refill the same way.
//
// Threads: one recursive critical section around the fills, EA's reader, the loader, free and set; a reader thread
// never sees a block evicted under it (a block filled or hit in the current outermost call is never evicted).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "atlas_oop.h"
#ifdef PP_TEST
#define ATLAS_A(x) (x)  // the host test links this file alone: Steam addresses as they are
#else
#include "atlas_sites.h"
#endif

extern const int g_verPp = 1;  // feature integer on atlas.cpp's start line

void AtlasLogV(const char* fmt, va_list a);
bool AtlasOopArmed();
bool AtlasOopTerCall(uint32_t op, uint32_t arg, const void* in, uint32_t inLen, void* out, uint32_t cap, uint32_t* outLen, const char* name);

static void LogRaw(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }
static void Log(const char* fmt, ...) {
  char s[480];
  va_list a; va_start(a, fmt); _vsnprintf(s, sizeof s, fmt, a); va_end(a); s[sizeof s - 1] = 0;
  LogRaw("atlas:paint %s", s);
}
static volatile LONG g_keys[8];  // light-key rate limit: the first 5 per key
enum { kKeyFetch, kKeyRollback, kKeySentinel, kKeyLoad, kKeyBug };
#define LOGKEY(k, ...) do { if (InterlockedIncrement(&g_keys[k]) <= 5) Log(__VA_ARGS__); } while (0)

// ---- EA's paint map (docs/044 §8.1) ----
#pragma pack(push, 4)
struct Layer { uint32_t* table; uint32_t count; };
struct PaintObj { uint32_t vt, r4, w, h, tw, th, tiles; Layer** vb; Layer** ve; };
#pragma pack(pop)
static_assert(offsetof(PaintObj, w) == 8 && offsetof(PaintObj, tw) == 0x10 && offsetof(PaintObj, vb) == 0x1C && offsetof(PaintObj, ve) == 0x20, "paint layout");

typedef uint32_t(__fastcall* P1Fn)(PaintObj*, void*, uint32_t, const int32_t*, BYTE*, int32_t, int32_t);
typedef uint32_t(__fastcall* P2Fn)(PaintObj*, void*, const int32_t*, BYTE**);
typedef uint32_t(__fastcall* P3Fn)(PaintObj*, void*, uint32_t, const float*, uint32_t, uint32_t, const int32_t*);
typedef uint32_t(__fastcall* P4Fn)(PaintObj*, void*, uint32_t, uint32_t, uint32_t, float*);
typedef uint32_t(__fastcall* AllocFn)(Layer*, void*, uint32_t, uint32_t);
typedef void(__fastcall* SetFn)(Layer*, void*, uint32_t, uint32_t);
typedef void(__fastcall* FreeFn)(Layer*, void*);
typedef uint32_t(__fastcall* LoadFn)(PaintObj*, void*, uint32_t);
typedef uint32_t(__fastcall* SaveFn)(PaintObj*, void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
static P1Fn g_p1;  // EA's code through the trampolines (the self-check sets fakes)
static P2Fn g_p2;
static P3Fn g_p3;
static P4Fn g_p4;
static AllocFn g_alloc;
static SetFn g_set;
static FreeFn g_free;
static LoadFn g_load;
static SaveFn g_save;

// ---- state ----
static int g_mode, g_hashOn;      // g_mode: 1 pager, 2 watch arm
static uint32_t g_budgetMb = 8, g_slotsWant = 8 * 4096;  // the self-check sets a few slots
static CRITICAL_SECTION g_cs;
static int g_depth;               // reader nesting on the owning thread (g_cs is recursive)
static uint32_t g_epoch = 1;      // outermost call number: blocks touched in it are not evicted
static uint32_t g_S;              // the sentinel entry: start of a 64 KB no-access range
static BYTE* g_noAccess;
static BYTE* g_io;                // 256 KB request / answer buffer (used under g_cs only)
static PaintObj* volatile g_obj;  // the map under the pager (loading or paged); null: none
static volatile LONG g_dead;      // a host failure: off for the session
static uint32_t g_gen;
static Layer* g_layers[256];      // layer of each key's layer byte, as at the commit (null once freed)
static uint32_t g_nLayers;
static LONG g_paged;              // entries that are S, a cache slot or an overflow block
// rebase R-8 (rebase-tt.inl): a slide may not rotate a map whose entries the pager tracks by address and index
bool AtlasPaintPagerHolds(const void* blendMap) { return blendMap && (const void*)g_obj == blendMap && g_paged > 0; }
static HANDLE g_side = INVALID_HANDLE_VALUE;
static PaintObj* g_loadObj;       // the loader runs for it on g_loadTid: block allocations are staged
static DWORD g_loadTid;

// pieces: 1 MB VirtualAlloc ranges of 4096 blocks; held = staged / resident / overflow, cache = slots
enum { kPieceHeld = 1, kPieceCache = 2 };
struct Piece { BYTE* base; uint32_t used, live, slot0; uint8_t kind; };
static Piece g_pc[2048];
static uint16_t g_map[65536];     // 64 KB chunk of the address space -> piece + 1
static int g_curHeld = -1;
static const uint32_t kPerPiece = (1u << 20) / 256;

struct Slot { uint32_t* entry; uint32_t epoch; uint8_t used; };
static Slot* g_slots;
static uint32_t g_nSlots, g_hand;
static int g_cachePc[64];
static uint32_t** g_over;         // overflow entries of the current outermost call (S again at its end)
static uint32_t g_nOver, g_capOver;
struct Need { uint32_t* entry; uint32_t key; uint8_t ahead; };
static Need* g_need;
static uint32_t g_nNeed, g_capNeed;

// counters (under g_cs)
static LONG c_hits, c_misses, c_ahead, c_calls, c_fills, c_evicted, c_overflow, c_commits, c_paged, c_zero, c_uploadMs, c_sideMb,
    c_rollbacks, c_refills, c_sentinel, c_staged, c_eaAllocs, c_worstUs;
static volatile LONG c_hist[24];  // fill time of a footprint that fetched, bucket b = [2^b, 2^(b+1)) us
static LONG g_hc[4];              // reader calls hashed, per reader
static uint32_t g_hs[4];          // sum of per-call FNV-1a hashes (order-independent)

static double Us() { LARGE_INTEGER q, f; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f); return q.QuadPart * 1e6 / f.QuadPart; }
static uint32_t Pct(double p) {
  LONG tot = 0;
  for (int i = 0; i < 24; i++) tot += c_hist[i];
  if (!tot) return 0;
  LONG at = 0;
  for (int i = 0; i < 24; i++) { at += c_hist[i]; if (at >= tot * p) return 2u << i; }
  return 1u << 24;
}
static void Summary(const char* why) {
  Log("summary (%s): hits %ld misses %ld (read-ahead %ld) fills %ld calls %ld, fill p50 <%u us p99 <%u us worst %ld us; evicted %ld overflow %ld; "
      "commits %ld (paged %ld blocks, zero %ld, upload %ld ms, sidecar %ld MB), staged %ld, EA allocs %ld; rollbacks %ld (refilled %ld), sentinel faults %ld",
      why, c_hits, c_misses, c_ahead, c_fills, c_calls, Pct(0.5), Pct(0.99), c_worstUs, c_evicted, c_overflow, c_commits, c_paged, c_zero, c_uploadMs, c_sideMb,
      c_staged, c_eaAllocs, c_rollbacks, c_refills, c_sentinel);
  if (g_hashOn)
    Log("hash (%s): P1 %ld 0x%08X, P2 %ld 0x%08X, P3 %ld 0x%08X, P4 %ld 0x%08X", why, g_hc[0], g_hs[0], g_hc[1], g_hs[1], g_hc[2], g_hs[2], g_hc[3], g_hs[3]);
}

// ---- pieces and blocks ----
static int PieceOf(uint32_t p) { const uint16_t i = g_map[p >> 16]; return i ? i - 1 : -1; }
static int NewPiece(uint8_t kind) {
  for (int i = 0; i < 2048; i++) {
    if (g_pc[i].base) continue;
    BYTE* b = (BYTE*)VirtualAlloc(NULL, 1u << 20, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!b) return -1;
    g_pc[i] = {b, 0, 0, 0, kind};
    for (uint32_t c = 0; c < 16; c++) g_map[((uint32_t)(DWORD_PTR)b >> 16) + c] = (uint16_t)(i + 1);
    return i;
  }
  return -1;
}
static void FreePiece(int i) {
  for (uint32_t c = 0; c < 16; c++) g_map[((uint32_t)(DWORD_PTR)g_pc[i].base >> 16) + c] = 0;
  VirtualFree(g_pc[i].base, 0, MEM_RELEASE);
  if (i == g_curHeld) g_curHeld = -1;
  g_pc[i] = {};
}
static BYTE* HeldAlloc() {
  if (g_curHeld < 0 || g_pc[g_curHeld].used == kPerPiece) g_curHeld = NewPiece(kPieceHeld);
  if (g_curHeld < 0) return NULL;
  Piece& p = g_pc[g_curHeld];
  p.live++;
  return p.base + 256 * p.used++;
}
static void HeldFree(int pi) { if (--g_pc[pi].live == 0) FreePiece(pi); }
static bool IsHeld(uint32_t e) { const int pi = e > 0xFF ? PieceOf(e) : -1; return pi >= 0 && g_pc[pi].kind == kPieceHeld; }
static BYTE* SlotData(uint32_t i) { return g_pc[g_cachePc[i / kPerPiece]].base + 256 * (i % kPerPiece); }

static bool CacheAlloc() {
  g_nSlots = g_slotsWant;
  g_slots = (Slot*)VirtualAlloc(NULL, g_nSlots * sizeof(Slot), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!g_slots) return false;
  for (uint32_t p = 0; p * kPerPiece < g_nSlots; p++) {
    g_cachePc[p] = NewPiece(kPieceCache);
    if (g_cachePc[p] < 0) return false;
    g_pc[g_cachePc[p]].slot0 = p * kPerPiece;
  }
  g_hand = 0;
  return true;
}
static void CacheFree() {
  for (uint32_t p = 0; p < 64; p++) if (g_cachePc[p] >= 0 && g_pc[g_cachePc[p]].kind == kPieceCache) FreePiece(g_cachePc[p]);
  for (uint32_t p = 0; p < 64; p++) g_cachePc[p] = -1;
  if (g_slots) VirtualFree(g_slots, 0, MEM_RELEASE);
  g_slots = NULL, g_nSlots = 0;
}
static Slot* SlotOf(uint32_t e) {  // the cache slot an entry points at, or null
  const int pi = e > 0xFF ? PieceOf(e) : -1;
  if (pi < 0 || g_pc[pi].kind != kPieceCache) return NULL;
  return &g_slots[g_pc[pi].slot0 + (e - (uint32_t)(DWORD_PTR)g_pc[pi].base) / 256];
}

// An entry leaves the pager (free, set, teardown): S, a cache slot or a held block of ours become 0; EA's stay.
static void Release(uint32_t* p) {
  const uint32_t e = *p;
  if (e <= 0xFF) return;
  if (e == g_S) { *p = 0, g_paged--; return; }
  if (Slot* s = SlotOf(e)) { s->entry = NULL, s->used = 0, *p = 0, g_paged--; return; }
  if (!IsHeld(e)) return;
  for (uint32_t i = 0; i < g_nOver; i++)
    if (g_over[i] == p) { g_over[i] = g_over[--g_nOver]; g_paged--; break; }
  HeldFree(PieceOf(e));
  *p = 0;
}

// ---- host calls ----
static bool Put(uint32_t n) {  // g_io: AoPaintIn + n records, already filled
  AoPaintIn h{g_gen, n};
  memcpy(g_io, &h, sizeof h);
  uint32_t got = 0, total = 0;
  return AtlasOopTerCall(kAoPaintPut, 0, g_io, (uint32_t)(sizeof h + (size_t)n * kAoPaintRec), &total, 4, &got, "paintput") && got == 4;
}
static void Forget() { AoPaintIn h{g_gen, 0}; AtlasOopTerCall(kAoPaintForget, 0, &h, sizeof h, NULL, 0, NULL, "paintforget"); }

// ---- refill (rollback, reload, world quit, Save World) ----
static void Drop(const char* why) {  // nothing of the map is paged any more
  CacheFree();
  if (g_side != INVALID_HANDLE_VALUE) CloseHandle(g_side), g_side = INVALID_HANDLE_VALUE;
  if (!g_dead) Forget();
  g_obj = NULL, g_nLayers = 0, g_paged = 0, g_nOver = 0;
  memset(g_layers, 0, sizeof g_layers);
  Summary(why);
}
// Every paged entry gets its block back in our pieces: from the cache, then from the sidecar. dead: off for the session.
static void Unpage(const char* why, bool dead) {
  if (!g_obj) return;
  if (dead) InterlockedExchange(&g_dead, 1);
  LONG refilled = 0, lost = 0;
  for (uint32_t i = 0; i < g_nSlots; i++) {
    Slot& s = g_slots[i];
    if (!s.entry) continue;
    BYTE* b = HeldAlloc();
    if (b) memcpy(b, SlotData(i), 256), refilled++;
    else lost++;
    *s.entry = b ? (uint32_t)(DWORD_PTR)b : 0;
    s.entry = NULL;
  }
  g_nOver = 0;  // overflow blocks are held blocks already: they stay
  if (g_side != INVALID_HANDLE_VALUE && SetFilePointer(g_side, 0, NULL, FILE_BEGIN) == 0) {
    const uint32_t per = ((256u << 10) - (uint32_t)sizeof(AoPaintIn)) / kAoPaintRec;
    for (;;) {
      DWORD got = 0;
      if (!ReadFile(g_side, g_io, per * kAoPaintRec, &got, NULL) || got < kAoPaintRec) break;
      for (DWORD r = 0; r + kAoPaintRec <= got; r += kAoPaintRec) {
        uint32_t key;
        memcpy(&key, g_io + r, 4);
        Layer* L = g_layers[key >> 24];
        const uint32_t i = key & 0xFFFFFF;
        if (!L || i >= L->count || L->table[i] != g_S) continue;
        BYTE* b = HeldAlloc();
        if (b) memcpy(b, g_io + r + 4, 256), refilled++;
        else lost++;
        L->table[i] = b ? (uint32_t)(DWORD_PTR)b : 0;
      }
    }
  }
  for (uint32_t li = 0; li < g_nLayers; li++)  // nothing may stay S (a missing record would fault later)
    if (Layer* L = g_layers[li])
      for (uint32_t i = 0; i < L->count; i++)
        if (L->table[i] == g_S) L->table[i] = 0, lost++;
  c_refills += refilled;
  if (dead) c_rollbacks++;
  if (dead || lost) LOGKEY(kKeyRollback, "rollback (%s): %ld blocks back in process%s, %ld lost%s", why, refilled, dead ? ", pager off for the session" : "", lost, lost ? " (BUG)" : "");
  else Log("refill (%s): %ld blocks back in process", why, refilled);
  Drop(why);
}

// ---- footprints and fills ----
static bool Grow(void** a, uint32_t* cap, uint32_t need, size_t size) {
  if (need <= *cap) return true;
  const uint32_t c = need < 1024 ? 1024 : need * 2;
  void* p = realloc(*a, c * size);
  if (!p) return false;
  *a = p, *cap = c;
  return true;
}
static int LayerKey(Layer* L) {
  for (uint32_t i = 0; i < g_nLayers; i++) if (g_layers[i] == L) return (int)i;
  return -1;
}
static void Want(Layer* L, int li, uint32_t i, uint8_t ahead) {
  if (i >= L->count) return;
  uint32_t* p = &L->table[i];
  const uint32_t e = *p;
  if (e == g_S) {
    if (Grow((void**)&g_need, &g_capNeed, g_nNeed + 1, sizeof(Need))) g_need[g_nNeed++] = {p, ((uint32_t)li << 24) | i, ahead};
  } else if (!ahead)
    if (Slot* s = SlotOf(e)) s->used = 1, s->epoch = g_epoch, c_hits++;
}
// Tiles of a rect in metres, half-open, as EA computes them (sar 4; index tz * tw + tx, bounded by the table only).
static void WantRect(PaintObj* o, Layer* L, int li, int32_t x0, int32_t z0, int32_t x1, int32_t z1) {
  if (x1 <= x0 || z1 <= z0) return;
  const int tw = (int)o->tw, th = (int)o->th;
  int tx0 = x0 >> 4, tx1 = (x1 - 1) >> 4, tz0 = z0 >> 4, tz1 = (z1 - 1) >> 4;
  if (tz0 < -1) tz0 = -1;  // a tx past the row edge wraps into the next row, as in EA's index
  if (tz1 > th) tz1 = th;
  if (tx0 < -tw) tx0 = -tw;
  if (tx1 > 2 * tw) tx1 = 2 * tw;
  for (int tz = tz0; tz <= tz1; tz++)
    for (int tx = tx0; tx <= tx1; tx++) {
      const long long i = (long long)tz * tw + tx;
      if (i >= 0 && i < (long long)L->count) Want(L, li, (uint32_t)i, 0);
    }
}
static Layer* LayerAt(PaintObj* o, uint32_t idx) { return o->vb && idx < (uint32_t)(o->ve - o->vb) ? o->vb[idx] : NULL; }

static int TakeSlot() {  // clock; never a block of the current outermost call
  for (uint32_t n = 0; n <= 2 * g_nSlots; n++) {
    const uint32_t i = g_hand;
    Slot& s = g_slots[i];
    g_hand = (g_hand + 1) % g_nSlots;
    if (!s.entry) return (int)i;
    if (s.epoch == g_epoch) continue;
    if (s.used) { s.used = 0; continue; }
    *s.entry = g_S, s.entry = NULL, c_evicted++;
    return (int)i;
  }
  return -1;
}
// Fetches every wanted tile. False: a store call failed (the caller rolls back).
static bool FetchNeeds() {
  if (!g_nNeed) return true;
  const double t0 = Us();
  const uint32_t per = (256u << 10) / 256;  // 1024 blocks out per call
  static BYTE in[sizeof(AoPaintIn) + 4 * 1024];
  for (uint32_t at = 0; at < g_nNeed; at += per) {
    const uint32_t n = g_nNeed - at < per ? g_nNeed - at : per;
    AoPaintIn h{g_gen, n};
    memcpy(in, &h, sizeof h);
    for (uint32_t k = 0; k < n; k++) memcpy(in + sizeof h + 4 * k, &g_need[at + k].key, 4);
    uint32_t got = 0;
    c_calls++;
    if (!AtlasOopTerCall(kAoPaintGet, 0, in, (uint32_t)(sizeof h + 4 * n), g_io, 256u << 10, &got, "paintget") || got != n * 256) {
      LOGKEY(kKeyFetch, "fetch of gen %u failed (%u blocks)", g_gen, n);
      g_nNeed = 0;
      return false;
    }
    for (uint32_t k = 0; k < n; k++) {
      const Need& w = g_need[at + k];
      if (*w.entry != g_S) continue;
      const int s = TakeSlot();
      BYTE* b;
      if (s >= 0) {
        b = SlotData((uint32_t)s);
        g_slots[s] = {w.entry, w.ahead ? 0u : g_epoch, (uint8_t)(w.ahead ? 0 : 1)};
      } else if (w.ahead) continue;  // read-ahead never overflows
      else {  // the footprint is larger than the cache: a held block, S again when the outermost call ends
        if (!Grow((void**)&g_over, &g_capOver, g_nOver + 1, sizeof(uint32_t*)) || !(b = HeldAlloc())) { g_nNeed = 0; return false; }
        g_over[g_nOver++] = w.entry, c_overflow++;
      }
      memcpy(b, g_io + (size_t)k * 256, 256);
      *w.entry = (uint32_t)(DWORD_PTR)b;
      if (w.ahead) c_ahead++; else c_misses++;
    }
  }
  g_nNeed = 0;
  const LONG us = (LONG)(Us() - t0);
  int b = 0;
  while (b < 23 && (2 << b) <= us) b++;
  c_hist[b]++, c_fills++;
  if (us > c_worstUs) c_worstUs = us;
  return true;
}

struct Scope {  // g_cs, the epoch of the outermost call, and its overflow blocks put back to S at its end
  Scope() {
    EnterCriticalSection(&g_cs);
    if (g_depth++ == 0 && ++g_epoch == 0) g_epoch = 1;
  }
  ~Scope() {
    if (--g_depth == 0) {
      for (uint32_t i = 0; i < g_nOver; i++) { const uint32_t e = *g_over[i]; *g_over[i] = g_S; HeldFree(PieceOf(e)); }
      g_nOver = 0;
    }
    LeaveCriticalSection(&g_cs);
  }
};
static void Fill(PaintObj* o) {  // with g_cs held, after the Want calls
  if (o == g_obj && !FetchNeeds()) Unpage("fetch failed", true);
  g_nNeed = 0;
}

// ---- reader hash (PaintHash=1): FNV-1a over inputs and outputs, summed per reader (call order does not matter) ----
static uint32_t Fnv(uint32_t h, const void* p, size_t n) {
  for (size_t i = 0; i < n; i++) h = (h ^ ((const BYTE*)p)[i]) * 16777619u;
  return h;
}
static void Summary(const char* why);
static DWORD g_hashAt;
static void Fold(int k, uint32_t h) {  // the running hash also goes to the log every 60 s (the repros have no world quit)
  EnterCriticalSection(&g_cs);
  g_hc[k]++, g_hs[k] += h;
  const DWORD now = GetTickCount();
  if (!g_hashAt) g_hashAt = now;
  if (now - g_hashAt >= 60000) g_hashAt = now, Summary("periodic");
  LeaveCriticalSection(&g_cs);
}

// ---- readers ----
static uint32_t __fastcall P1(PaintObj* o, void*, uint32_t layer, const int32_t* r, BYTE* dst, int32_t rowPitch, int32_t colPitch) {
  uint32_t ret;
  if (o != g_obj) ret = g_p1(o, NULL, layer, r, dst, rowPitch, colPitch);
  else {
    Scope sc;
    if (o == g_obj) {
      Layer* L = LayerAt(o, layer & 0xFF);
      const int li = L ? LayerKey(L) : -1;
      if (li >= 0) WantRect(o, L, li, r[0], r[1], r[2], r[3]);
      Fill(o);
    }
    ret = g_p1(o, NULL, layer, r, dst, rowPitch, colPitch);
  }
  if (g_hashOn) {
    uint32_t h = Fnv(Fnv(2166136261u, &layer, 1), r, 16);
    for (int32_t z = 0; z < r[3] - r[1] && r[2] > r[0]; z++)
      for (int32_t x = 0; x < r[2] - r[0]; x++) h = Fnv(h, dst + z * rowPitch + x * colPitch, 1);
    Fold(0, h);
  }
  return ret;
}
static uint32_t __fastcall P2(PaintObj* o, void*, const int32_t* r, BYTE** out) {
  uint32_t ret;
  if (o != g_obj) ret = g_p2(o, NULL, r, out);
  else {
    Scope sc;
    if (o == g_obj) {
      for (uint32_t i = 0; o->vb && i < (uint32_t)(o->ve - o->vb); i++)
        if (Layer* L = o->vb[i]) { const int li = LayerKey(L); if (li >= 0) WantRect(o, L, li, r[0], r[1], r[2], r[3]); }
      Fill(o);
    }
    ret = g_p2(o, NULL, r, out);
  }
  if (g_hashOn) Fold(1, Fnv(Fnv(2166136261u, r, 16), out[0], out[1] - out[0]));
  return ret;
}
// P3 reads metres within the triangle's bounding box widened by 1 m (16.16 scanlines, docs/044 §8.1); 2 m here, and the
// whole layer when a coordinate is not finite or past 32767 m (the fixed-point conversion overflows there).
static uint32_t __fastcall P3(PaintObj* o, void*, uint32_t layer, const float* tri, uint32_t a3, uint32_t a4, const int32_t* clip) {
  uint32_t ret;
  if (o != g_obj) ret = g_p3(o, NULL, layer, tri, a3, a4, clip);
  else {
    Scope sc;
    if (o == g_obj) {
      Layer* L = LayerAt(o, layer & 0xFF);
      const int li = L ? LayerKey(L) : -1;
      if (li >= 0) {
        float x0 = tri[0], x1 = tri[0], z0 = tri[2], z1 = tri[2];
        bool ok = true;
        for (int v = 0; v < 3; v++) {
          const float x = tri[4 * v], z = tri[4 * v + 2];
          if (!(fabsf(x) < 32767.0f) || !(fabsf(z) < 32767.0f)) ok = false;
          x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, z0 = z < z0 ? z : z0, z1 = z > z1 ? z : z1;
        }
        if (ok) WantRect(o, L, li, (int32_t)floorf(x0) - 2, (int32_t)floorf(z0) - 2, (int32_t)ceilf(x1) + 3, (int32_t)ceilf(z1) + 3);
        else for (uint32_t i = 0; i < L->count; i++) Want(L, li, i, 0);
      }
      Fill(o);
    }
    ret = g_p3(o, NULL, layer, tri, a3, a4, clip);
  }
  if (g_hashOn) {
    uint32_t h = Fnv(Fnv(Fnv(2166136261u, &layer, 1), tri, 48), &a3, 4);
    h = Fnv(Fnv(Fnv(h, &a4, 4), clip, 16), &ret, 1);
    Fold(2, h);
  }
  return ret;
}
static uint32_t __fastcall P4(PaintObj* o, void*, uint32_t x, uint32_t z, uint32_t layer, float* out) {
  uint32_t ret;
  if (o != g_obj) ret = g_p4(o, NULL, x, z, layer, out);
  else {
    Scope sc;
    if (o == g_obj) {
      Layer* L = LayerAt(o, layer & 0xFF);
      const int li = L ? LayerKey(L) : -1;
      if (li >= 0 && x < o->w && z < o->h) {
        const uint32_t i = (z >> 4) * o->tw + (x >> 4);
        Want(L, li, i, 0);
        // shortcut: read-ahead of the next 255 tiles in index order (the type map build scans points in order);
        // upgrade to the scan's real stride if the queue shows misses on a non-sequential P4 caller
        const uint32_t ahead = g_nSlots / 4 < 256 ? g_nSlots / 4 : 256;  // never more than a quarter of the cache
        if (g_nNeed) for (uint32_t k = 1; k < ahead; k++) Want(L, li, i + k, 1);
      }
      Fill(o);
    }
    ret = g_p4(o, NULL, x, z, layer, out);
  }
  if (g_hashOn) {
    uint32_t h = Fnv(Fnv(Fnv(2166136261u, &x, 4), &z, 4), &layer, 1);
    Fold(3, Fnv(Fnv(h, &ret, 1), (ret & 0xFF) ? (const void*)out : (const void*)&ret, 4));
  }
  return ret;
}

// ---- load, set, free ----
static uint32_t __fastcall Alloc(Layer* L, void*, uint32_t idx, uint32_t flag) {
  if (!g_loadObj || g_loadTid != GetCurrentThreadId() || (flag & 0xFF)) return g_alloc(L, NULL, idx, flag);
  uint32_t* p = &L->table[idx];
  if (*p == g_S) { LOGKEY(kKeyBug, "BUG: staged allocation over a paged entry"); *p = 0, g_paged--; }  // the map was refilled before its load
  const uint32_t e = *p;
  if (e > 0xFF) return e;  // EA's code returns an existing block too
  BYTE* b = HeldAlloc();
  if (!b) { c_eaAllocs++; return g_alloc(L, NULL, idx, flag); }
  memset(b, (int)e, 256);
  *p = (uint32_t)(DWORD_PTR)b;
  c_staged++;
  return *p;
}
static void __fastcall Set(Layer* L, void*, uint32_t idx, uint32_t v) {
  EnterCriticalSection(&g_cs);
  Release(&L->table[idx]);
  LeaveCriticalSection(&g_cs);
  g_set(L, NULL, idx, v);
}
static void __fastcall Free(Layer* L, void*) {
  EnterCriticalSection(&g_cs);
  if (L->table) for (uint32_t i = 0; i < L->count; i++) Release(&L->table[i]);
  bool any = false;
  for (uint32_t i = 0; i < g_nLayers; i++) { if (g_layers[i] == L) g_layers[i] = NULL; any |= g_layers[i] != NULL; }
  if (g_obj && g_nLayers && !any) Drop("freed");  // during a load g_nLayers is 0
  LeaveCriticalSection(&g_cs);
  g_free(L, NULL);
}

static bool AllZero(const BYTE* b) { for (int i = 0; i < 256; i++) if (b[i]) return false; return true; }
static HANDLE Sidecar() {
  wchar_t dir[MAX_PATH], path[MAX_PATH];
  if (!GetTempPathW(MAX_PATH, dir)) return INVALID_HANDLE_VALUE;
  _snwprintf(path, MAX_PATH, L"%satlas-paint-%lu-%u.bin", dir, GetCurrentProcessId(), g_gen);
  path[MAX_PATH - 1] = 0;
  return CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
}
// After the loader returned: every staged block goes to the host and the sidecar, its entry becomes S. With g_cs held.
static void Commit(PaintObj* o) {
  const double t0 = Us();
  const uint32_t nl = o->vb ? (uint32_t)(o->ve - o->vb) : 0;
  ++g_gen;
  if (nl > 256 || !AtlasOopArmed() || !CacheAlloc() || (g_side = Sidecar()) == INVALID_HANDLE_VALUE) {
    LOGKEY(kKeyLoad, "load gen %u: not paged (%s): blocks stay in process", g_gen, nl > 256 ? "more than 256 layers" : !AtlasOopArmed() ? "store not armed" : "cache or sidecar");
    CacheFree();
    if (g_side != INVALID_HANDLE_VALUE) CloseHandle(g_side), g_side = INVALID_HANDLE_VALUE;
    g_obj = NULL;
    return;
  }
  g_nLayers = nl;
  for (uint32_t i = 0; i < nl; i++) g_layers[i] = o->vb[i];
  const uint32_t per = ((256u << 10) - (uint32_t)sizeof(AoPaintIn)) / kAoPaintRec;
  static uint32_t* ents[1024];
  uint32_t n = 0;
  LONG paged = 0, zero = 0, sideMb = 0;
  uint64_t side = 0;
  bool ok = true;
  auto flush = [&]() {
    DWORD w = 0;
    if (!WriteFile(g_side, g_io + sizeof(AoPaintIn), n * kAoPaintRec, &w, NULL) || w != n * kAoPaintRec || !Put(n)) return false;
    side += w;
    for (uint32_t k = 0; k < n; k++) { const uint32_t e = *ents[k]; *ents[k] = g_S; HeldFree(PieceOf(e)); g_paged++, paged++; }
    n = 0;
    return true;
  };
  for (uint32_t li = 0; ok && li < nl; li++) {
    Layer* L = o->vb[li];
    if (!L || !L->table) continue;
    for (uint32_t i = 0; ok && i < L->count; i++) {
      const uint32_t e = L->table[i];
      if (!IsHeld(e)) continue;
      if (AllZero((const BYTE*)(DWORD_PTR)e)) { L->table[i] = 0, HeldFree(PieceOf(e)), zero++; continue; }
      BYTE* rec = g_io + sizeof(AoPaintIn) + (size_t)n * kAoPaintRec;
      const uint32_t key = (li << 24) | i;
      memcpy(rec, &key, 4), memcpy(rec + 4, (const void*)(DWORD_PTR)e, 256);
      ents[n++] = &L->table[i];
      if (n == per) ok = flush();
    }
  }
  if (ok && n) ok = flush();
  sideMb = (LONG)(side >> 20);
  const LONG ms = (LONG)((Us() - t0) / 1000);
  c_commits++, c_paged += paged, c_zero += zero, c_uploadMs += ms, c_sideMb += sideMb;
  if (!ok) { LOGKEY(kKeyRollback, "load gen %u: upload failed after %ld blocks", g_gen, paged); Unpage("upload failed", true); return; }
  Log("load gen %u: %u layers, %ld blocks paged out (%ld MB), %ld all-zero blocks dropped, upload + sidecar %ld ms, cache %u MB", g_gen, nl, paged, (paged * 256) >> 20, zero,
      ms, g_budgetMb);
  if (!paged) Drop("nothing to page");
}
static uint32_t __fastcall Load(PaintObj* o, void*, uint32_t a1) {
  if (g_mode != 1 || g_dead) {  // the watch arm wraps the loader only for its hash line
    const uint32_t r = g_load(o, NULL, a1);
    if (g_hashOn) { EnterCriticalSection(&g_cs); Summary("load"); LeaveCriticalSection(&g_cs); }
    return r;
  }
  Scope sc;
  if (g_obj) Unpage(g_obj == o ? "reload" : "another paint map loads", false);  // the old map is resident until EA frees it
  g_obj = o, g_loadObj = o, g_loadTid = GetCurrentThreadId();
  const uint32_t r = g_load(o, NULL, a1);
  g_loadObj = NULL;
  if (r & 0xFF) Commit(o);
  else { LOGKEY(kKeyLoad, "load: EA's loader failed, blocks stay in process"); g_obj = NULL; }
  if (g_hashOn) Summary("load");
  return r;
}
// "Save World" (docs/015 P7): the saver reads every block. The map goes resident and stays so until the next load.
static uint32_t __fastcall Save(PaintObj* o, void*, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, uint32_t a5) {
  if (o == g_obj) { Scope sc; if (o == g_obj) Unpage("Save World", false); }
  return g_save(o, NULL, a1, a2, a3, a4, a5);
}

// ---- sentinel faults ----
static LONG CALLBACK Veh(EXCEPTION_POINTERS* e) {
  if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && g_noAccess) {
    const ULONG_PTR a = e->ExceptionRecord->ExceptionInformation[1];
    if (a >= (ULONG_PTR)g_noAccess && a < (ULONG_PTR)g_noAccess + 0x10000) {
      InterlockedIncrement(&c_sentinel);
      LOGKEY(kKeySentinel, "SENTINEL FAULT: a paint reader we do not fill, eip 0x%08lX, address 0x%08lX", (unsigned long)e->ContextRecord->Eip, (unsigned long)a);
    }
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

// ---- install ----
struct Site { uint32_t at; BYTE expect[8]; int n; void* to; void** tramp; };
#ifndef PP_TEST
static bool Write(uint32_t at, const BYTE* b, int n) {
  DWORD old;
  if (!VirtualProtect((void*)(DWORD_PTR)at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
  memcpy((void*)(DWORD_PTR)at, b, n);
  VirtualProtect((void*)(DWORD_PTR)at, n, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)at, n);
  return !memcmp((void*)(DWORD_PTR)at, b, n);
}
static void Rel(BYTE* p, uint32_t from, const void* to, int n) {  // jmp rel32 at `from`, nops to n bytes
  p[0] = 0xE9;
  *(int32_t*)(p + 1) = (int32_t)((uint32_t)(DWORD_PTR)to - (from + 5));
  for (int i = 5; i < n; i++) p[i] = 0x90;
}
#endif
static Site g_sites[] = {  // hooks of our blocks first, the readers, the loader last (it starts paging)
    {0xC21B60, {0x56, 0x8B, 0xF1, 0x83, 0x3E, 0x00}, 6, (void*)Free, (void**)&g_free},
    {0xC21C20, {0x56, 0x8B, 0xF1, 0x8B, 0x06}, 5, (void*)Set, (void**)&g_set},
    {0xC21BC0, {0x80, 0x7C, 0x24, 0x08, 0x00}, 5, (void*)Alloc, (void**)&g_alloc},
    {0xC22360, {0x8B, 0x44, 0x24, 0x14, 0x8B, 0x54, 0x24, 0x10}, 8, (void*)P1, (void**)&g_p1},
    {0xC23800, {0x8B, 0x44, 0x24, 0x08, 0x8B, 0x54, 0x24, 0x04}, 8, (void*)P2, (void**)&g_p2},
    {0xC22EF0, {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0}, 6, (void*)P3, (void**)&g_p3},
    {0xC21FF0, {0x8B, 0x41, 0x1C, 0x0F, 0xB6, 0x54, 0x24, 0x0C}, 8, (void*)P4, (void**)&g_p4},
    {0xC22A70, {0x83, 0xEC, 0x1C, 0x8B, 0x44, 0x24, 0x24}, 7, (void*)Save, (void**)&g_save},
    {0xC238E0, {0x83, 0xEC, 0x4C, 0x55, 0x56}, 5, (void*)Load, (void**)&g_load},
};
static const int kSites = sizeof g_sites / sizeof g_sites[0];

static bool Setup() {
  InitializeCriticalSection(&g_cs);
  for (int p = 0; p < 64; p++) g_cachePc[p] = -1;
  g_noAccess = (BYTE*)VirtualAlloc(NULL, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
  g_io = (BYTE*)VirtualAlloc(NULL, 256u << 10, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!g_noAccess || !g_io) return false;
  g_S = (uint32_t)(DWORD_PTR)g_noAccess;
  AddVectoredExceptionHandler(1, Veh);
  return true;
}

#ifndef PP_TEST
// EA 1.69 gate (atlas_sites.h): the nine hook sites and their shapes
extern "C" bool AtlasGatePaint() {
  AtlasGate g; AtlasGateBegin(&g, "paint pager", kAtlasTagPaint);
  for (int i = 0; i < kSites; i++) AtlasGateShape(&g, g_sites[i].at, 0, g_sites[i].expect, g_sites[i].n, "paint pager site");
  return AtlasGateEnd(&g);
}
bool AtlasPaintPagerInstall(const char* ini) {
  if (AtlasEdition() == kAtlasEdEa169 && !AtlasGatePaint()) return false;
  const int mode = (int)GetPrivateProfileIntA("Terrain", "PaintPager", 0, ini);
  g_hashOn = GetPrivateProfileIntA("Terrain", "PaintHash", 0, ini) == 1;
  const int mb = (int)GetPrivateProfileIntA("Terrain", "PaintBudgetMb", 8, ini);
  g_budgetMb = (uint32_t)(mb < 2 ? 2 : mb > 64 ? 64 : mb);
  g_slotsWant = g_budgetMb * kPerPiece;
  if (mode != 1 && mode != 2) { Log("off ([Terrain] PaintPager=0)"); return false; }
  if (mode == 1 && GetPrivateProfileIntA("PagedLots", "Oop", 0, ini) != 1) { Log("off: needs the region store ([PagedLots] Oop=1, docs/025)"); return false; }
  auto use = [mode](int i) { return mode == 1 || (i >= 3 && i != 7); };  // watch arm: the four readers and the loader
  for (int i = 0; i < kSites; i++)
    if (use(i) && AtlasShapeCmp(g_sites[i].at, 0, g_sites[i].expect, g_sites[i].n)) {
      Log("SKIP: bytes at 0x%08X differ (not Steam 1.67, or another mod patched it): nothing patched", g_sites[i].at);
      return false;
    }
  BYTE* tr = (BYTE*)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (!tr || !Setup()) { Log("SKIP: setup failed (error %lu): nothing patched", GetLastError()); return false; }
  for (int i = 0; i < kSites; i++) {  // trampoline: the original first bytes, then jmp back
    if (!use(i)) continue;
    BYTE* t = tr + 32 * i;
    memcpy(t, g_sites[i].expect, g_sites[i].n);
    Rel(t + g_sites[i].n, (uint32_t)(DWORD_PTR)(t + g_sites[i].n), (void*)(DWORD_PTR)(ATLAS_A(g_sites[i].at) + g_sites[i].n), 5);
    *g_sites[i].tramp = t;
  }
  for (int i = 0; i < kSites; i++) {
    if (!use(i)) continue;
    BYTE p[8];
    Rel(p, ATLAS_A(g_sites[i].at), g_sites[i].to, g_sites[i].n);
    if (!Write(ATLAS_A(g_sites[i].at), p, g_sites[i].n)) {
      for (int j = 0; j <= i; j++) if (use(j)) Write(ATLAS_A(g_sites[j].at), g_sites[j].expect, g_sites[j].n);
      Log("SKIP: write at 0x%08X failed: every site restored", g_sites[i].at);
      return false;
    }
  }
  g_mode = mode;
  if (mode == 2) Log("watch: readers P1 0xC22360, P2 0xC23800, P3 0xC22EF0, P4 0xC21FF0 and loader 0xC238E0 hooked, nothing paged (PaintPager=2)%s", g_hashOn ? ", hashed" : "");
  else
    Log("on: 9 sites (free 0xC21B60, set 0xC21C20, alloc 0xC21BC0, readers 0xC22360 0xC23800 0xC22EF0 0xC21FF0, saver 0xC22A70, loader 0xC238E0), cache %u MB, "
        "sentinel 0x%08X%s", g_budgetMb, g_S, g_hashOn ? ", hashed" : "");
  return true;
}
#endif

// World quit: the map's blocks go back in process (EA frees them through 0xC21B60 when it tears the map down).
void AtlasPaintPagerWorldQuit() {
  if (!g_mode) return;
  EnterCriticalSection(&g_cs);
  if (g_obj) Unpage("world quit", false);
  else Summary("world quit");
  LeaveCriticalSection(&g_cs);
}
