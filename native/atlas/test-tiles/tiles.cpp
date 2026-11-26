// Offline self-check of the terrain tile pager (docs/044 TP-3), x86 like atlas.asi. Includes terrainpager.cpp with
// TP_TEST: a fake store host (terrainopt.h behind the same ops), fake EA vanilla functions (EA's semantics of
// 0xC883E0 / 0xC88B30 / 0xC87C30 on a malloc block, built with terrainopt.h, which the oracle proved equal to EA's),
// then: synthetic maps through both load stubs for every index of every chunk box with a cache smaller than the map,
// registers and XMM kept, a second reader thread, the threshold, rollback on a failed fetch, a failed build, the store
// not armed, free, world quit, and the sentinel fault. Build and run: build.cmd (prints PASS / FAIL, exit code).
#define TP_TEST 1
#include "../terrainpager.cpp"
#include <stdlib.h>
#include <vector>

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

// ---- fakes of atlas.cpp, oop.cpp, rings.cpp ----
uint32_t g_tpTestFlag = 1;
static int g_armed = 1, g_failTiles, g_failBegin, g_ends, g_quiet;
void AtlasLogV(const char* fmt, va_list a) { if (!g_quiet) { vprintf(fmt, a); printf("\n"); } }
bool AtlasOopArmed() { return g_armed != 0; }
int AtlasRingsViewers(float* xm, float* zm, int max) { if (max < 1) return 0; xm[0] = 700, zm[0] = 300; return 1; }
bool AtlasHeightIsPaged(const void*) { return false; }  // heightpager.cpp (TP-5), never paged here
bool AtlasHeightRows(const void*, uint32_t, uint32_t, uint32_t, BYTE*) { return false; }
const void* AtlasHeightFullView(const void*) { return NULL; }

static struct { AoTerBegin b; std::vector<uint16_t> h; std::vector<uint32_t> grid; uint32_t state, thrSeq; AoTerThr thr; } H;
bool AtlasOopTerCall(uint32_t op, uint32_t, const void* in, uint32_t inLen, void* out, uint32_t cap, uint32_t* outLen, const char*) {
  (void)inLen;
  if (outLen) *outLen = 0;
  if (!g_armed) return false;
  const BYTE* p = (const BYTE*)in;
  switch (op) {
    case kAoTerBegin:
      if (g_failBegin) return false;
      memcpy(&H.b, p, sizeof H.b), H.h.assign((size_t)H.b.count * H.b.count, 0), H.grid.clear(), H.state = kAoTerLoading;
      return true;
    case kAoTerPut: {
      AoTerPut t; memcpy(&t, p, sizeof t);
      if (t.gen != H.b.gen) return false;
      memcpy(H.h.data() + (size_t)t.row0 * H.b.count, p + sizeof t, (size_t)t.rows * H.b.count * 2);
      return true;
    }
    case kAoTerBuild:
      H.grid.assign((size_t)H.b.n * H.b.n, 0);
      topt::build(H.grid.data(), H.b.k, H.b.n, H.h.data(), H.b.count * 2, H.b.count, H.b.flag != 0);
      H.state = kAoTerReady;
      return true;
    case kAoTerStatus: {
      AoTerStatus s{H.state, H.b.gen, 1, H.thrSeq, H.thr, 1, 0, 0, 0};
      memcpy(out, &s, sizeof s), *outLen = sizeof s;
      return true;
    }
    case kAoTerThreshold: {
      AoTerThrIn t; memcpy(&t, p, sizeof t);
      topt::Fields f{}; f.chunk = f.x0 = f.z0 = 0xFFFFFFFFu;
      topt::threshold(H.grid.data(), H.b.n, t.budget, t.cs, t.cap, f);
      H.thr = {f.thr, f.levels, f.tris, f.splits, f.cs, f.chunk, f.x0, f.z0}, H.thrSeq = t.seq;
      return true;
    }
    case kAoTerTiles: {
      if (g_failTiles) return false;
      AoTerTilesIn t; memcpy(&t, p, sizeof t);
      if (t.gen != H.b.gen || H.state != kAoTerReady || t.count * kAoTile > cap) return false;
      const uint32_t n = H.b.n;
      for (uint32_t i = 0; i < t.count; i++) {
        uint32_t key; memcpy(&key, p + sizeof t + i * 4, 4);
        uint32_t* d = (uint32_t*)((BYTE*)out + i * kAoTile);
        for (uint32_t r = 0; r < kAoTileSide; r++)
          for (uint32_t c = 0; c < kAoTileSide; c++) {
            const uint32_t z = (key >> 16) * kAoTileSide + r, x = (key & 0xFFFF) * kAoTileSide + c;
            d[r * kAoTileSide + c] = z < n && x < n ? H.grid[(size_t)z * n + x] : 0;
          }
      }
      *outLen = t.count * kAoTile;
      return true;
    }
    case kAoTerEnd: g_ends++, H.state = kAoTerNone; return true;
  }
  return false;
}

// ---- fake EA functions (EA's semantics, docs/044 §1.1) ----
static void __cdecl FakeFree(void* p) { free(p); }
static void __fastcall V1(Opt* o, void*, const uint16_t* src, uint32_t stride, uint32_t arg3, float scale) {
  uint32_t k, n;
  topt::size_for(arg3, k, n);
  o->scale = scale, o->k = k;
  if (n != o->n) {
    if (o->rows) { free((void*)(DWORD_PTR)o->rows[0]); free(o->rows); }
    o->rows = NULL, o->vec = NULL, o->levels = 0, o->b34 = 0, o->n = 0;
    o->n = n;
    o->rows = (uint32_t*)malloc(n * 4);
    uint32_t* block = (uint32_t*)malloc((size_t)n * n * 4);
    for (uint32_t i = 0; i < n; i++) o->rows[i] = (uint32_t)(DWORD_PTR)(block + (size_t)i * n);
  }
  topt::build((uint32_t*)(DWORD_PTR)o->rows[0], k, n, src, stride, arg3 + 1, g_tpTestFlag != 0);
}
static float __fastcall V9(Opt* o, void*, uint32_t budget, uint32_t cs, uint32_t cap) {
  topt::Fields f{}; f.chunk = o->chunk, f.x0 = o->x0, f.z0 = o->z0;
  topt::threshold((const uint32_t*)(DWORD_PTR)o->rows[0], o->n, budget, cs, cap, f);
  o->thr = f.thr, o->levels = f.levels, o->tris = f.tris, o->splits = f.splits, o->cs = f.cs, o->chunk = f.chunk, o->x0 = f.x0, o->z0 = f.z0;
  return (float)(int)f.thr;
}
static void __fastcall V10(Opt* o, void*) {
  if (o->rows) { free((void*)(DWORD_PTR)o->rows[0]); free(o->rows); }
  o->rows = NULL, o->vec = NULL, o->levels = 0, o->b34 = 0, o->n = 0;
}

// ---- stub calls with registers set ----
struct Regs { uint32_t eax, ebx, ecx, edx, esi, edi; BYTE x0[16], x7[16]; };
static BYTE g_pat0[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, g_pat7[16] = {0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF, 0xF0};
static void* g_pE = (void*)TpStubE;
static void* g_pH = (void*)TpStubH;
static void CallE(Opt* o, uint32_t idx, Regs* r) {  // site 0xC885B9: edi index, esi this
  uint32_t a, b, c, d, s, ri;
  __asm {
    movdqu xmm0, g_pat0
    movdqu xmm7, g_pat7
    mov eax, 0x11111111
    mov ebx, 0x22222222
    mov ecx, 0x33333333
    mov esi, o
    mov edi, idx
    call g_pE
    mov a, eax
    mov b, ebx
    mov c, ecx
    mov d, edx
    mov s, esi
    mov ri, edi
  }
  __asm { mov eax, r }
  __asm { movdqu [eax + 24], xmm0 }
  __asm { movdqu [eax + 40], xmm7 }
  r->eax = a, r->ebx = b, r->ecx = c, r->edx = d, r->esi = s, r->edi = ri;
}
static void CallH(Opt* o, uint32_t idx, Regs* r) {  // site 0xC88806: ebx index, eax this
  uint32_t a, b, c, s, ri;
  __asm {
    movdqu xmm0, g_pat0
    movdqu xmm7, g_pat7
    mov esi, 0x44444444
    mov edi, 0x55555555
    mov eax, o
    mov ebx, idx
    call g_pH
    mov a, eax
    mov b, ebx
    mov c, ecx
    mov s, esi
    mov ri, edi
  }
  __asm { mov eax, r }
  __asm { movdqu [eax + 24], xmm0 }
  __asm { movdqu [eax + 40], xmm7 }
  r->eax = a, r->ebx = b, r->ecx = c, r->edx = 0, r->esi = s, r->edi = ri;
}

static std::vector<uint16_t> g_hm;
static std::vector<uint32_t> g_ref;
static uint32_t t_count, t_n, t_k;
static volatile LONG g_stop, g_threadBad, g_threadReads;
static Opt* g_o;
static DWORD WINAPI Reader(LPVOID) {  // a second reader thread through the C entry, random indices
  uint32_t seed = 77;
  while (!g_stop) {
    seed = seed * 1103515245u + 12345u;
    const uint32_t idx = (seed >> 3) % (t_n * t_n);
    if (TpReadE(g_o, idx) != g_ref[idx] >> 16 || TpReadH(g_o, idx) != (g_ref[idx] & 0xFFFF)) InterlockedIncrement(&g_threadBad);
    InterlockedIncrement(&g_threadReads);
  }
  return 0;
}

// Every index of every chunk box through both stubs. Returns the number of wrong words.
static uint32_t SweepChunks(Opt* o, uint32_t* regBad) {
  uint32_t bad = 0;
  const uint32_t cs = 256, cpr = t_n / cs;
  for (uint32_t ch = 0; ch < cpr * cpr; ch++) {
    o->cs = cs, o->chunk = ch, o->x0 = cs * (ch % cpr), o->z0 = cs * (ch / cpr);  // as 0xC888F0 leaves them
    for (uint32_t z = o->z0; z <= o->z0 + cs; z++)
      for (uint32_t x = o->x0; x <= o->x0 + cs; x++) {
        const uint32_t idx = z * t_n + x;
        Regs r;
        CallE(o, idx, &r);
        if ((r.edx & 0xFFFF) != g_ref[idx] >> 16) bad++;
        if (r.eax != 0x11111111 || r.ebx != 0x22222222 || r.esi != (uint32_t)(DWORD_PTR)o || r.edi != idx || memcmp(r.x0, g_pat0, 16) || memcmp(r.x7, g_pat7, 16)) ++*regBad;
        CallH(o, idx, &r);
        if (r.ecx != (g_ref[idx] & 0xFFFF)) bad++;
        if (r.eax != (uint32_t)(DWORD_PTR)o || r.ebx != idx || r.esi != 0x44444444 || r.edi != 0x55555555 || memcmp(r.x0, g_pat0, 16) || memcmp(r.x7, g_pat7, 16)) ++*regBad;
      }
  }
  return bad;
}

int main() {
  g_on = 1, g_budgetMb = 1;  // 64 slots against 289 tiles: eviction runs
  g_van1 = V1, g_van9 = V9, g_van10 = V10, g_eaFree = FakeFree;
  CHECK(Setup());
  InitializeCriticalSection(&g_hashCs);
  t_count = 1025;
  topt::size_for(t_count - 1, t_k, t_n);
  g_hm.resize((size_t)t_count * t_count);
  uint32_t seed = 1126;
  for (uint32_t z = 0; z < t_count; z++)
    for (uint32_t x = 0; x < t_count; x++) { seed = seed * 1103515245u + 12345u; g_hm[(size_t)z * t_count + x] = (uint16_t)(20000 + (x * 7 + z * 13) % 1500 + ((seed >> 16) % 300)); }
  g_ref.resize((size_t)t_n * t_n);
  topt::build(g_ref.data(), t_k, t_n, g_hm.data(), t_count * 2, t_count, true);

  // 1. build through O1: ours, fields as EA writes them
  Opt* o = (Opt*)calloc(1, sizeof(Opt) + 64);
  g_o = o;
  O1(o, NULL, g_hm.data(), t_count * 2, t_count - 1, 0.25f);
  CHECK(o->rows == g_sentTable && o->n == t_n && o->k == t_k && o->scale == 0.25f && g_obj == o);

  // 2. every index of every chunk box, both stubs, registers and XMM kept, with a second reader thread
  HANDLE t = CreateThread(NULL, 0, Reader, NULL, 0, NULL);
  uint32_t regBad = 0;
  g_quiet = 1;
  const uint32_t bad = SweepChunks(o, &regBad);
  g_stop = 1;
  WaitForSingleObject(t, INFINITE);
  g_quiet = 0;
  CHECK(bad == 0);
  CHECK(regBad == 0);
  CHECK(g_threadBad == 0 && g_threadReads > 1000);
  CHECK(c_misses > 0 && c_evicted > 0 && c_rollbacks == 0 && o->rows == g_sentTable);
  printf("sweep: %u wrong words, %u register faults; thread %ld reads %ld wrong; misses %ld, tiles %ld, evicted %ld\n", bad, regBad, g_threadReads, g_threadBad,
         c_misses, c_tiles, c_evicted);

  // 3. threshold through O9 equals terrainopt.h on the reference grid, every field
  topt::Fields f{};
  f.chunk = f.x0 = f.z0 = 0xFFFFFFFFu;
  topt::threshold(g_ref.data(), t_n, 3000, 256, 15000, f);
  g_hash = 2166136261u;
  const float thr = O9(o, NULL, 3000, 256, 15000);
  const uint32_t hashOurs = g_hash;
  CHECK(thr == (float)(int)f.thr && o->thr == f.thr && o->levels == f.levels && o->tris == f.tris && o->splits == f.splits && o->cs == 256 &&
        o->chunk == f.chunk && o->x0 == f.x0 && o->z0 == f.z0);

  // 4. sentinel: a reader we did not redirect faults at the no-access page and is counted
  const LONG s0 = c_sentinel;
  __try { volatile uint32_t v = *(volatile uint32_t*)(DWORD_PTR)o->rows[0]; (void)v; } __except (EXCEPTION_EXECUTE_HANDLER) {}
  CHECK(c_sentinel == s0 + 1);

  // 5. a failed fetch rolls back to EA's in-process copy; values stay exact, no half state
  g_failTiles = 1;
  const int ends0 = g_ends;
  uint32_t idx0 = 0;  // tile 0, made non-resident here (the prefetch thread cannot bring it back: fetches fail now)
  AcquireSRWLockExclusive(&g_lk);
  g_tbl[0] = 0;
  ReleaseSRWLockExclusive(&g_lk);
  o->cs = 256, o->x0 = 0, o->z0 = 0;
  Regs r;
  CallE(o, idx0, &r);
  CHECK((r.edx & 0xFFFF) == g_ref[idx0] >> 16);
  CHECK(o->rows != g_sentTable && o->rows && g_obj == NULL && c_rollbacks == 1 && g_ends == ends0 + 1);
  uint32_t regBad2 = 0;
  g_quiet = 1;
  CHECK(SweepChunks(o, &regBad2) == 0 && regBad2 == 0);  // the vanilla object through the stubs
  g_quiet = 0;
  g_hash = 2166136261u;
  CHECK(O9(o, NULL, 3000, 256, 15000) == thr);  // vanilla threshold (EA's path)
  CHECK(g_hash == hashOurs);  // the exactness hash of TP-4: host and EA's path fold the same words
  g_failTiles = 0;

  // 6. a rebuild goes ours again (EA's block freed), then O10 frees ours with EA's field writes
  O1(o, NULL, g_hm.data(), t_count * 2, t_count - 1, 0.25f);
  CHECK(o->rows == g_sentTable && g_obj == o);
  O10(o, NULL);
  CHECK(o->rows == NULL && o->n == 0 && o->levels == 0 && o->vec == NULL && g_obj == NULL && g_tbl == NULL);

  // 7. Begin refused by the host: Edit Town keeps working on EA's copy
  g_failBegin = 1;
  const LONG rb0 = c_rollbacks;
  g_quiet = 1;
  O1(o, NULL, g_hm.data(), t_count * 2, t_count - 1, 0.25f);
  g_quiet = 0;
  CHECK(o->rows && o->rows != g_sentTable && o->n == t_n && c_rollbacks == rb0 + 1);
  CHECK(TpReadH(o, 12345) == (g_ref[12345] & 0xFFFF));
  g_failBegin = 0;
  V10(o, NULL);

  // 8. store not armed: vanilla, nothing of ours
  g_armed = 0;
  const LONG v0 = c_vanilla;
  O1(o, NULL, g_hm.data(), t_count * 2, t_count - 1, 0.25f);
  CHECK(o->rows && o->rows != g_sentTable && c_vanilla == v0 + 1 && g_obj == NULL);
  V10(o, NULL);
  g_armed = 1;

  // 9. shape check: a map too small for the implementation goes vanilla
  const LONG v1 = c_vanilla;
  O1(o, NULL, g_hm.data(), 2 * 2, 1, 0.25f);
  CHECK(o->rows != g_sentTable && c_vanilla == v1 + 1);
  V10(o, NULL);

  // 10. world quit drops ours and leaves the object as EA's free does
  O1(o, NULL, g_hm.data(), t_count * 2, t_count - 1, 0.25f);
  CHECK(o->rows == g_sentTable);
  AtlasTilePagerWorldQuit();
  CHECK(o->rows == NULL && o->n == 0 && g_obj == NULL && g_tbl == NULL);

  // 11. patch encoding: the trampoline (original bytes + jmp back) and a call rel32 padded with nops, written back
  BYTE* buf = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  Tramp(buf, kO9);
  CHECK(!memcmp(buf, kO9.expect, 10) && buf[10] == 0xE9 && (uint32_t)(DWORD_PTR)(buf + 15) + *(int32_t*)(buf + 11) == kO9.at + 10);
  BYTE pc[9];
  Rel(pc, 0xE8, kO4.at, (void*)TpStubE, kO4.n);
  CHECK(pc[0] == 0xE8 && kO4.at + 5 + *(int32_t*)(pc + 1) == (uint32_t)(DWORD_PTR)TpStubE && pc[5] == 0x90 && pc[8] == 0x90);
  CHECK(Write((uint32_t)(DWORD_PTR)(buf + 100), pc, 9) && !memcmp(buf + 100, pc, 9));

  Summary("self-check");
  printf(g_fail ? "terrain pager self-check: FAIL (%d of %d checks)\n" : "terrain pager self-check: PASS (%d checks)\n", g_fail ? g_fail : g_checks, g_checks);
  return g_fail ? 1 : 0;
}
