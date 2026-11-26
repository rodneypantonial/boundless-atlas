// Offline self-check of the paint pager (docs/044 TP-6), x86 like atlas.asi. Includes paintpager.cpp with PP_TEST and
// the real host store (native/atlas-oop/paint.inl) behind a fake channel; fake EA functions with EA's semantics
// (docs/044 §8.1): loader through our alloc / set hooks, set, free, and readers that check every byte they read.
//
//   paint.exe --self            self-checks (PASS / FAIL, exit code)
//   paint.exe <case> <out>      case mode for tools/selftest/terrainopt/paint_oracle.py: load the case's map through
//                               the pager, run each reader call's fill, and write the table state EA's code would see
//                               (per call, per layer and tile: 0 = sentinel, 1 = resident block, 2 = entry <= 0xFF)
#define PP_TEST 1
#include "../paintpager.cpp"
#include <vector>
#include <unordered_map>
#include <stdint.h>

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

namespace host {
#include "../../atlas-oop/paint.inl"
}

// ---- fakes of atlas.cpp, oop.cpp ----
static int g_armed = 1, g_failGet, g_quiet = 1, g_gets;
void AtlasLogV(const char* fmt, va_list a) { if (!g_quiet) { vprintf(fmt, a); printf("\n"); } }
bool AtlasOopArmed() { return g_armed != 0; }
static std::vector<BYTE> g_chan(256u << 10);
bool AtlasOopTerCall(uint32_t op, uint32_t, const void* in, uint32_t inLen, void* out, uint32_t cap, uint32_t* outLen, const char*) {
  if (outLen) *outLen = 0;
  if (!g_armed || inLen > g_chan.size()) return false;
  if (op == kAoPaintGet && (g_failGet && ++g_gets >= g_failGet)) return false;
  memcpy(g_chan.data(), in, inLen);  // the channel copies in, then out
  uint32_t n = 0;
  if (!host::PaintHandle(op, g_chan.data(), inLen, &n, (uint32_t)g_chan.size()) || n > cap) return false;
  if (out && n) memcpy(out, g_chan.data(), n);
  if (outLen) *outLen = n;
  return true;
}

// ---- the synthetic map and fake EA functions ----
static uint32_t W, H, NL, TW, TH, NT;
static std::vector<uint32_t> g_src;          // NL x NT: value <= 0xFF, or 0x100 + block index
static std::vector<std::vector<BYTE>> g_blk;  // source blocks
static PaintObj g_o;
static std::vector<Layer*> g_vec;
static bool Src(uint32_t li, uint32_t i, const BYTE** b, uint32_t* v) {  // true: a block
  const uint32_t s = g_src[li * NT + i];
  if (s >= 0x100) { *b = g_blk[s - 0x100].data(); return true; }
  *v = s;
  return false;
}
static uint32_t __fastcall FAlloc(Layer* L, void*, uint32_t idx, uint32_t flag) {  // 0xC21BC0 on malloc
  uint32_t& e = L->table[idx];
  if ((flag & 0xFF) || e > 0xFF) return e;
  BYTE* b = (BYTE*)malloc(256);
  memset(b, (int)e, 256);
  e = (uint32_t)(DWORD_PTR)b;
  return e;
}
static void __fastcall FSet(Layer* L, void*, uint32_t idx, uint32_t v) {
  if (L->table[idx] > 0xFF) free((void*)(DWORD_PTR)L->table[idx]);
  L->table[idx] = v;
}
static void __fastcall FFree(Layer* L, void*) {
  if (!L->table) return;
  for (uint32_t i = 0; i < L->count; i++) if (L->table[i] > 0xFF) free((void*)(DWORD_PTR)L->table[i]);
  free(L->table);
  L->table = NULL, L->count = 0;
}
// 0xC238E0: makes the layers (first load) and reads every tile through the tile reader (alloc + 256 bytes, or set).
static uint32_t __fastcall FLoad(PaintObj* o, void*, uint32_t) {
  if (g_vec.empty())
    for (uint32_t li = 0; li < NL; li++) {
      Layer* L = (Layer*)calloc(1, sizeof(Layer));
      L->table = (uint32_t*)calloc(NT, 4), L->count = NT;
      g_vec.push_back(L);
    }
  o->vb = g_vec.data(), o->ve = g_vec.data() + g_vec.size();
  for (uint32_t li = 0; li < NL; li++)
    for (uint32_t i = 0; i < NT; i++) {
      const BYTE* b; uint32_t v;
      if (Src(li, i, &b, &v)) memcpy((void*)(DWORD_PTR)Alloc(g_vec[li], NULL, i, 0), b, 256);
      else Set(g_vec[li], NULL, i, v);
    }
  return 1;
}
static uint32_t g_wrong, g_sentSeen, g_reads;
static void CheckTile(Layer* L, uint32_t li, uint32_t i) {  // what EA's reader would read there
  if (i >= L->count) return;
  const uint32_t e = L->table[i];
  const BYTE* b; uint32_t v;
  const bool blk = Src(li, i, &b, &v);
  g_reads++;
  if (e == g_S) { g_sentSeen++; return; }
  if (e > 0xFF) { if (!blk || memcmp((const void*)(DWORD_PTR)e, b, 256)) g_wrong++; }
  else if (blk) { bool z = true; for (int k = 0; k < 256; k++) z &= b[k] == 0; if (!z || e) g_wrong++; }  // an all-zero block may be 0
  else if (e != v) g_wrong++;
}
static void CheckRect(PaintObj* o, uint32_t li, const int32_t* r) {
  if (r[2] <= r[0] || r[3] <= r[1]) return;
  for (int32_t tz = r[1] >> 4; tz <= (r[3] - 1) >> 4; tz++)
    for (int32_t tx = r[0] >> 4; tx <= (r[2] - 1) >> 4; tx++) CheckTile(o->vb[li], li, (uint32_t)(tz * (int32_t)o->tw + tx));
}
static FILE* g_dump;
static void Dump(PaintObj* o) {
  if (!g_dump) return;
  std::vector<BYTE> f(NL * NT);
  for (uint32_t li = 0; li < NL; li++)
    for (uint32_t i = 0; i < NT; i++) {
      const uint32_t e = o->vb[li]->table[i];
      f[li * NT + i] = e == g_S ? 0 : e > 0xFF ? 1 : 2;
      if (e != g_S) CheckTile(o->vb[li], li, i);  // outside the footprint S is expected; the oracle decides
    }
  fwrite(f.data(), 1, f.size(), g_dump);
}
static uint32_t __fastcall FP1(PaintObj* o, void*, uint32_t layer, const int32_t* r, BYTE*, int32_t, int32_t) {
  if (g_dump) Dump(o); else if ((layer & 0xFF) < NL) CheckRect(o, layer & 0xFF, r);
  return 0;
}
static uint32_t __fastcall FP2(PaintObj* o, void*, const int32_t* r, BYTE** out) {
  out[1] = out[0];
  if (g_dump) Dump(o); else for (uint32_t li = 0; li < NL; li++) CheckRect(o, li, r);
  return 0;
}
static uint32_t __fastcall FP3(PaintObj* o, void*, uint32_t, const float*, uint32_t, uint32_t, const int32_t*) { Dump(o); return 0; }
static uint32_t __fastcall FP4(PaintObj* o, void*, uint32_t x, uint32_t z, uint32_t layer, float* out) {
  *out = 0;
  if (g_dump) Dump(o);
  else if ((layer & 0xFF) < NL && x < o->w && z < o->h) CheckTile(o->vb[layer & 0xFF], layer & 0xFF, (z >> 4) * o->tw + (x >> 4));
  return 1;
}
static uint32_t __fastcall FSave(PaintObj* o, void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {
  for (uint32_t li = 0; li < NL; li++) for (uint32_t i = 0; i < NT; i++) CheckTile(o->vb[li], li, i);
  return 1;
}

static void Init(uint32_t w, uint32_t h, uint32_t nl, uint32_t slots) {
  W = w, H = h, NL = nl, TW = ((w - 1) >> 4) + 1, TH = ((h - 1) >> 4) + 1, NT = TW * TH;
  g_o = {};
  g_o.w = W, g_o.h = H, g_o.tw = TW, g_o.th = TH, g_o.tiles = NT;
  g_vec.clear();
  g_p1 = FP1, g_p2 = FP2, g_p3 = FP3, g_p4 = FP4, g_alloc = FAlloc, g_set = FSet, g_free = FFree, g_load = FLoad, g_save = FSave;
  g_slotsWant = slots, g_mode = 1;
}
static void Synth(uint32_t seed) {  // uniform tiles, all-zero blocks, uniform-valued blocks and random blocks
  srand(seed);
  g_src.assign(NL * NT, 0), g_blk.clear();
  for (uint32_t k = 0; k < NL * NT; k++) {
    const int r = rand() % 10;
    if (r < 3) { g_src[k] = (uint32_t)(rand() & 0xFF); continue; }
    std::vector<BYTE> b(256);
    if (r == 3) {}  // all zero: dropped at the commit
    else if (r == 4) memset(b.data(), 1 + rand() % 255, 256);
    else for (auto& x : b) x = (BYTE)(rand() % 3 ? rand() & 0xFF : 0);
    g_src[k] = 0x100 + (uint32_t)g_blk.size();
    g_blk.push_back(b);
  }
}
static void FreeAll() { for (Layer* L : g_vec) Free(L, NULL); }
static int LivePieces() { int n = 0; for (auto& p : g_pc) n += p.base != NULL; return n; }
static uint32_t Count(uint32_t what) {  // entries equal to the sentinel (what 0) or blocks of ours (1)
  uint32_t n = 0;
  for (Layer* L : g_vec) for (uint32_t i = 0; i < L->count; i++) n += what ? (L->table[i] > 0xFF && L->table[i] != g_S && PieceOf(L->table[i]) >= 0) : L->table[i] == g_S;
  return n;
}
struct Rng { uint32_t s; uint32_t operator()(uint32_t n) { s = s * 1664525u + 1013904223u; return (s >> 8) % n; } };

static DWORD WINAPI Reader2(LPVOID stop) {  // a second reader thread: points and rects all over the map
  Rng r{77};
  while (!*(volatile LONG*)stop) {
    float f;
    P4(&g_o, NULL, r(W), r(H), r(NL), &f);
    int32_t rc[4] = {(int32_t)r(W), (int32_t)r(H), 0, 0};
    rc[2] = rc[0] + 1 + (int32_t)r(64), rc[3] = rc[1] + 1 + (int32_t)r(64);
    BYTE d[1];
    P1(&g_o, NULL, r(NL), rc, d, 0, 0);
  }
  return 0;
}

static void Self() {
  Init(1000, 760, 3, 40);  // 63 x 48 tiles: 9072 entries against a 40-block cache
  Synth(1126);
  CHECK(Setup());
  // load: staged in our pieces, then paged; all-zero blocks become 0
  Load(&g_o, NULL, 0);
  uint32_t zeroBlocks = 0, nonzero = 0;
  for (auto& b : g_blk) { bool z = true; for (BYTE x : b) z &= x == 0; z ? zeroBlocks++ : nonzero++; }
  CHECK(g_obj == &g_o && Count(0) == nonzero && c_zero == (LONG)zeroBlocks && host::g_paint.at.size() == nonzero);
  CHECK(Count(1) == 0 && c_staged == (LONG)(nonzero + zeroBlocks));
  // every reader through fills, with eviction; the fake readers check every byte they read
  Rng r{1};
  for (int i = 0; i < 3000; i++) {
    int32_t rc[4] = {(int32_t)r(W + 40) - 20, (int32_t)r(H + 40) - 20, 0, 0};
    rc[2] = rc[0] + (int32_t)r(80), rc[3] = rc[1] + (int32_t)r(80);
    BYTE* vec[3] = {NULL, NULL, NULL};
    BYTE d[1];
    float f;
    switch (i % 3) {
      case 0: P1(&g_o, NULL, r(NL + 1), rc, d, 0, 0); break;
      case 1: P2(&g_o, NULL, rc, vec); break;
      default: P4(&g_o, NULL, r(W + 20), r(H + 20), r(NL + 1), &f); break;
    }
  }
  CHECK(g_wrong == 0 && g_sentSeen == 0 && g_reads > 20000);
  CHECK(c_evicted > 0 && c_ahead > 0 && Count(0) + Count(1) > 0);
  // a footprint larger than the cache: overflow blocks, S again after the call
  const LONG over0 = c_overflow;
  int32_t all[4] = {0, 0, (int32_t)W, (int32_t)H};
  BYTE* vec[3] = {NULL, NULL, NULL};
  P2(&g_o, NULL, all, vec);
  CHECK(g_wrong == 0 && g_sentSeen == 0 && c_overflow > over0 && g_nOver == 0);
  // P3: the triangle's box widened (the oracle checks the real footprint); non-finite: whole layer
  float tri[12] = {100.5f, 0, 200.25f, 0, 140, 0, 260, 0, 90, 0, 230, 0};
  int32_t clip[4] = {0, 0, (int32_t)W, (int32_t)H};
  P3(&g_o, NULL, 1, tri, 10, 0, clip);
  tri[0] = NAN;
  P3(&g_o, NULL, 2, tri, 10, 0, clip);
  CHECK(g_wrong == 0);
  // a second reader thread meanwhile
  volatile LONG stop = 0;
  HANDLE t = CreateThread(NULL, 0, Reader2, (LPVOID)&stop, 0, NULL);
  for (int i = 0; i < 4000; i++) { float f; P4(&g_o, NULL, r(W), r(H), r(NL), &f); int32_t rc[4] = {(int32_t)r(W), (int32_t)r(H), 0, 0}; rc[2] = rc[0] + 40, rc[3] = rc[1] + 40; P2(&g_o, NULL, rc, vec); }
  InterlockedExchange(&stop, 1);
  WaitForSingleObject(t, INFINITE), CloseHandle(t);
  CHECK(g_wrong == 0 && g_sentSeen == 0);
  // the sentinel faults at a known address and is counted
  __try { volatile BYTE x = *(volatile BYTE*)(DWORD_PTR)(g_S + 7); (void)x; } __except (EXCEPTION_EXECUTE_HANDLER) {}
  CHECK(c_sentinel == 1);
  // set over a paged entry: no EA free of our pointer, accounting kept
  {
    uint32_t i = 0;
    while (g_vec[0]->table[i] != g_S) i++;
    const LONG p0 = g_paged;
    Set(g_vec[0], NULL, i, 7);
    CHECK(g_vec[0]->table[i] == 7 && g_paged == p0 - 1);
    g_src[0 * NT + i] = 7;
  }
  // Save World: everything back in process, exact, pager idle until the next load
  g_wrong = 0;
  Save(&g_o, NULL, 0, 0, 0, 0, 0);
  CHECK(g_obj == NULL && Count(0) == 0 && g_wrong == 0 && host::g_paint.gen == 0);
  // reload of the same map: paged again under a new generation
  Load(&g_o, NULL, 0);
  CHECK(g_obj == &g_o && Count(0) > 0 && Count(1) == 0 && host::g_paint.gen == g_gen);
  // world quit: back in process, exact
  for (int i = 0; i < 200; i++) { float f; P4(&g_o, NULL, r(W), r(H), r(NL), &f); }
  AtlasPaintPagerWorldQuit();
  CHECK(g_obj == NULL && Count(0) == 0);
  FSave(&g_o, NULL, 0, 0, 0, 0, 0);
  CHECK(g_wrong == 0 && g_sentSeen == 0);
  // EA's teardown frees every layer: every piece of ours released
  FreeAll();
  CHECK(LivePieces() == 0);
  // load again, then a failed fetch: rollback refills everything from cache + sidecar, off for the session
  g_vec.clear();
  Load(&g_o, NULL, 0);
  CHECK(g_obj == &g_o && Count(0) > 0);
  for (int i = 0; i < 300; i++) { float f; P4(&g_o, NULL, r(W), r(H), r(NL), &f); }
  g_failGet = 1, g_gets = 0;
  int32_t rc[4] = {0, 0, (int32_t)W, 64};
  P2(&g_o, NULL, rc, vec);
  g_failGet = 0;
  CHECK(g_dead == 1 && g_obj == NULL && Count(0) == 0 && c_rollbacks == 1 && g_wrong == 0 && g_sentSeen == 0);
  FSave(&g_o, NULL, 0, 0, 0, 0, 0);
  CHECK(g_wrong == 0 && g_sentSeen == 0);
  Load(&g_o, NULL, 0);  // dead: EA's loader only (our hooks still keep our blocks out of EA's free)
  CHECK(g_obj == NULL && Count(0) == 0);
  FreeAll();
  CHECK(LivePieces() == 0);
  g_dead = 0;
  // store not armed at the commit: blocks stay in our pieces, nothing paged; freed cleanly
  g_vec.clear(), g_armed = 0;
  Load(&g_o, NULL, 0);
  g_armed = 1;
  CHECK(g_obj == NULL && Count(0) == 0 && Count(1) > 0);
  FSave(&g_o, NULL, 0, 0, 0, 0, 0);
  CHECK(g_wrong == 0);
  FreeAll();
  CHECK(LivePieces() == 0);
  // reader hash: the same calls fold to the same sums in any order
  g_hashOn = 1;
  int32_t ra[4] = {16, 16, 80, 70}, rb[4] = {300, 200, 340, 260};
  BYTE da[64 * 54], db[40 * 60];
  memset(da, 3, sizeof da), memset(db, 4, sizeof db);
  P1(&g_o, NULL, 0, ra, da, 64, 1), P1(&g_o, NULL, 1, rb, db, 40, 1);
  const uint32_t h1 = g_hs[0];
  g_hs[0] = 0, g_hc[0] = 0;
  P1(&g_o, NULL, 1, rb, db, 40, 1), P1(&g_o, NULL, 0, ra, da, 64, 1);
  CHECK(g_hs[0] == h1 && g_hc[0] == 2);
  g_hashOn = 0;
  printf("paint pager self-check: %u reads, %ld fills, %ld misses, %ld read-ahead, %ld evicted, %ld overflow, %ld refilled\n", g_reads, c_fills, c_misses, c_ahead, c_evicted,
         c_overflow, c_refills);
}

// case mode (paint_oracle.py): header u32 magic 'PPT1', W, H, L, slots, nBlocks, nCalls; L x NT u32 entries (<= 0xFF
// value, else 0x100 + block); nBlocks x 256 bytes; nCalls x 20 u32 {kind, layer, x, z, rect[4], tri[12] as float}
static int CaseMode(const char* in, const char* out) {
  FILE* f = fopen(in, "rb");
  if (!f) return 2;
  uint32_t hd[7];
  if (fread(hd, 4, 7, f) != 7 || hd[0] != 0x31545050) return 2;
  Init(hd[1], hd[2], hd[3], hd[4]);
  g_src.resize(NL * NT), g_blk.assign(hd[5], std::vector<BYTE>(256));
  if (fread(g_src.data(), 4, g_src.size(), f) != g_src.size()) return 2;
  for (auto& b : g_blk) if (fread(b.data(), 1, 256, f) != 256) return 2;
  std::vector<uint32_t> calls((size_t)hd[6] * 20);
  if (fread(calls.data(), 4, calls.size(), f) != calls.size()) return 2;
  fclose(f);
  if (!Setup()) return 3;
  Load(&g_o, NULL, 0);
  if (g_obj != &g_o) return 4;
  g_dump = fopen(out, "wb");
  for (uint32_t c = 0; c < hd[6]; c++) {
    const uint32_t* a = &calls[(size_t)c * 20];
    const int32_t* rc = (const int32_t*)(a + 4);
    BYTE* vec[3] = {NULL, NULL, NULL};
    float fl;
    switch (a[0]) {
      case 1: P1(&g_o, NULL, a[1], rc, NULL, 0, 0); break;
      case 2: P2(&g_o, NULL, rc, vec); break;
      case 3: P3(&g_o, NULL, a[1], (const float*)(a + 8), 0, 0, rc); break;
      default: P4(&g_o, NULL, a[2], a[3], a[1], &fl); break;
    }
  }
  fclose(g_dump);
  printf("paint case: %u calls, %ld fills, %ld misses, %ld evicted, %ld overflow; wrong %u, sentinel seen %u\n", hd[6], c_fills, c_misses, c_evicted, c_overflow,
         g_wrong, g_sentSeen);
  return g_wrong ? 1 : 0;
}

int main(int argc, char** argv) {
  if (argc == 3) return CaseMode(argv[1], argv[2]);
  Self();
  printf(g_fail ? "paint pager self-check: FAIL (%d of %d checks)\n" : "paint pager self-check: PASS (%d checks)\n", g_fail ? g_fail : g_checks, g_checks);
  return g_fail ? 1 : 0;
}
