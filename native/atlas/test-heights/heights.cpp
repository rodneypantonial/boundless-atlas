// Offline self-check of the height pager (docs/044 TP-5): heightpager.cpp with fake EA functions that follow EA's code
// (loader stream, accessors, sampler, shape constructor / clone / destructor, map destructor, saver write), against a
// plain array. `heights.exe` runs the checks; `heights.exe sample <in> <out>` answers sampler cases for the oracle
// (tools/selftest/terrainopt/heights_oracle.py).
#define HP_TEST
#include "../heightpager.cpp"
#include <stdlib.h>
#include <vector>

static int g_quiet = 1, g_fails, g_checks;
void AtlasLogV(const char* fmt, va_list a) { if (!g_quiet) { vprintf(fmt, a); printf("\n"); } }
static int g_tpOn;
bool AtlasTilePagerOn() { return g_tpOn != 0; }
extern "C" void HpRet0() {}
extern "C" void HpRet8() {}
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t g_rng = 12345;
static uint32_t Rnd() { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5; return g_rng; }

// ---- fakes with EA's semantics ----
static uint32_t W = 1025, H = 777;
static std::vector<uint16_t> g_ref;  // what EA would hold in memory (after the swap)
static std::vector<BYTE> g_file;     // the stream's bytes (big-endian, flag 0)
static size_t g_filePos;
struct Stream { void** vt; };
static void* g_streamVt[16];
static char __fastcall StRead(Stream*, void*, void* dst, uint32_t n) { memcpy(dst, &g_file[g_filePos], n); g_filePos += n; return 1; }
static std::vector<BYTE> g_saved;
static char __cdecl FakeWrite(void*, const void* p, uint32_t count, uint32_t flag) {  // 0x4DDB00: words, swapped unless flag 1
  const BYTE* b = (const BYTE*)p;
  for (uint32_t i = 0; i < count; i++) { if (flag == 1) g_saved.push_back(b[2 * i]), g_saved.push_back(b[2 * i + 1]); else g_saved.push_back(b[2 * i + 1]), g_saved.push_back(b[2 * i]); }
  return 1;
}
static float __fastcall FakeAcc1(BYTE* m, void*, uint32_t x, uint32_t z) {  // 0xAA83D0
  if (x >= F(m, 0x14) || z >= F(m, 0x18)) return -1.0f;
  return (float)((const uint16_t*)(DWORD_PTR)F(m, 0x38))[z * F(m, 0x14) + x] * *(float*)(m + 8);
}
static float __fastcall FakeAcc4(BYTE* m, void*, float x, float z) {  // 0xAA8410 reads rows r and r + 1, cols c and c + 1
  const float k = 1.0f / *(float*)(m + 0xC);
  const int c = (int)(k * x), r = (int)(k * z);
  if ((uint32_t)c >= F(m, 0x14) - 1 || (uint32_t)r >= F(m, 0x18) - 1) return -1.0f;
  const uint16_t* s = (const uint16_t*)(DWORD_PTR)F(m, 0x38);
  return (float)(s[r * F(m, 0x14) + c] + s[r * F(m, 0x14) + c + 1] * 3 + s[(r + 1) * F(m, 0x14) + c] * 5 + s[(r + 1) * F(m, 0x14) + c + 1] * 7);
}
static void* __fastcall EaSample(BYTE* sh, void*, float* out, int32_t x, int32_t z) {  // 0xC29C60, byte for byte in C
  uint32_t xc = (uint32_t)x, zc = (uint32_t)z;
  if (xc >= F(sh, 0x98)) xc = (uint32_t)(~x >> 31) & (F(sh, 0x98) - 1);
  if (zc >= F(sh, 0x9C)) zc = (uint32_t)(~z >> 31) & (F(sh, 0x9C) - 1);
  const float v = (float)*(const uint16_t*)(DWORD_PTR)(F(sh, 0x90) + zc * F(sh, 0x94) + xc * 2);
  out[0] = out[1] = out[2] = out[3] = v;
  return out;
}
static int g_dtors;
static void* __fastcall EaDtor(void* sh, void*, uint32_t) { g_dtors++; return sh; }

// a frame as HpStub builds it: the caller's stack starts at args
static Frame Fr(uint32_t site, uint32_t ecx) { Frame f; memset(&f, 0, sizeof f); f.ret = site + 5, f.ecx = ecx; return f; }
static int Site(uint32_t at) { for (int i = 0; i < kSites; i++) if (g_sites[i].at == at) return i; return -1; }

// The map object; its destructor slot runs the free site like 0xAA87E0 does.
static BYTE* g_map;
static int g_mapDtors;
static void __fastcall MapDtor(BYTE* m, void*, uint32_t) {
  g_mapDtors++;
  Frame f = Fr(0xAA87ED, 0);
  f.esi = (uint32_t)(DWORD_PTR)m, f.args[0] = F(m, 0x38);
  HpDispatch(&f);
  F(m, 0x38) = 0;
}
static void* g_mapVt[1] = {(void*)MapDtor};

static BYTE* NewMap(uint32_t w, uint32_t h) {
  BYTE* m = (BYTE*)calloc(1, 0x64);
  *(void***)m = g_mapVt;
  F(m, 0x14) = w, F(m, 0x18) = h;
  *(float*)(m + 8) = 0.25f, *(float*)(m + 0xC) = 1.0f;
  return m;
}
// Loader 0xAA8640: alloc site, then the read site; vanilla when the pager says so.
static void LoadMap(BYTE* m, bool expectPaged) {
  const uint32_t w = F(m, 0x14), h = F(m, 0x18);
  Frame f = Fr(0xAA86FB, 0);
  f.esi = (uint32_t)(DWORD_PTR)m, f.args[0] = w * h * 2;
  HpDispatch(&f);
  const bool paged = f.target == (uint32_t)(DWORD_PTR)HpRet8;
  CHECK(paged == expectPaged, "alloc paged %d, want %d", paged, expectPaged);
  F(m, 0x38) = paged ? f.eax : (uint32_t)(DWORD_PTR)malloc(w * h * 2);
  Frame r = Fr(0xAA8717, 0);
  Stream st{g_streamVt};
  g_filePos = 0;
  r.args[0] = (uint32_t)(DWORD_PTR)&st, r.args[1] = 0, r.args[2] = F(m, 0x38), r.args[3] = w * h;
  HpDispatch(&r);
  if (!paged) {  // EA's own read
    CHECK(r.target == g_hpTarget[Site(0xAA8717)], "vanilla read target");
    StRead(&st, NULL, (void*)(DWORD_PTR)F(m, 0x38), w * h * 2);
    BYTE* p = (BYTE*)(DWORD_PTR)F(m, 0x38);
    for (uint32_t i = 0; i < w * h * 2; i += 2) { const BYTE t = p[i]; p[i] = p[i + 1], p[i + 1] = t; }
  }
}
static uint16_t Ref(int r, int c) { return r < 0 || r >= (int)H ? 0 : g_ref[(size_t)r * W + c]; }

// Checks every row in [lo - 4, hi + 4] of the map (padding reads as zero) through B'.
static bool RowsOk(uint32_t b, int lo, int hi) {
  for (int r = lo - 4; r <= hi + 4; r++) {
    if (r < -kPad || r > (int)H - 1 + kPad) continue;
    const uint16_t* row = (const uint16_t*)(DWORD_PTR)(b + (uint32_t)r * W * 2);
    for (uint32_t c = 0; c < W; c += 37) if (row[c] != Ref(r, (int)c)) return false;
    if (row[W - 1] != Ref(r, (int)W - 1)) return false;
  }
  return true;
}
// One getter-site call of each kind with a random rect; returns false on a wrong byte.
static bool GetterRound(BYTE* m) {
  int lo = (int)(Rnd() % (H + 6)) - 3, n = (int)(Rnd() % 258);
  uint32_t rect[6] = {Rnd() % W, (uint32_t)lo, 10, (uint32_t)n, 0, (uint32_t)n};
  Frame f = Fr(0, 0);
  uint32_t stack[0x20] = {};
  switch (Rnd() % 5) {
    case 0: f = Fr(0xC243A9, (uint32_t)(DWORD_PTR)m), f.edi = (uint32_t)(DWORD_PTR)rect; break;           // {x0, z0, w, h}
    case 1: f = Fr(0xC245F7, (uint32_t)(DWORD_PTR)m), stack[4] = (uint32_t)lo, stack[6] = (uint32_t)n, f.ebp = (uint32_t)(DWORD_PTR)stack; break;
    case 2: f = Fr(0xC2815C, (uint32_t)(DWORD_PTR)m); break;  // args at the caller's esp + 0x48 / + 0x50: set below
    case 3: { uint32_t r2[6] = {0, 0, 1, (uint32_t)lo, 10, (uint32_t)n}; memcpy(rect, r2, sizeof r2); f = Fr(0xC25C53, (uint32_t)(DWORD_PTR)m), f.ebx = (uint32_t)(DWORD_PTR)rect; break; }
    default: f = Fr(0xC29F69, (uint32_t)(DWORD_PTR)m), f.ebx = (uint32_t)lo, n = 1; break;
  }
  if (f.ret == 0xC2815C + 5) {  // Frame.args is the caller's stack: 0x48 / 4 = 18, out of args[6]; use a bigger frame
    uint32_t big[64];  // per call: the worker threads run this too
    Frame* g = (Frame*)big;
    memset(big, 0, sizeof big);
    g->ret = f.ret, g->ecx = f.ecx;
    g->args[0] = 0;
    ((uint32_t*)&g->args[0])[0x48 / 4] = (uint32_t)lo, ((uint32_t*)&g->args[0])[0x50 / 4] = (uint32_t)n;
    HpDispatch(g);
    return g->target == (uint32_t)(DWORD_PTR)HpRet0 && RowsOk(g->eax, lo, lo + n);
  }
  HpDispatch(&f);
  return f.target == (uint32_t)(DWORD_PTR)HpRet0 && RowsOk(f.eax, lo, lo + n);
}

static volatile LONG g_threadBad;
static DWORD WINAPI Worker(LPVOID p) {
  for (int i = 0; i < 400; i++) if (!GetterRound((BYTE*)p)) InterlockedIncrement(&g_threadBad);
  return 0;
}

static BYTE* NewShape(BYTE* m, uint32_t x0, uint32_t z0) {
  Frame b = Fr(0xC2A9B8, (uint32_t)(DWORD_PTR)m);
  HpDispatch(&b);
  BYTE* sh = (BYTE*)calloc(1, 0xA0);
  Frame c = Fr(0xC2AA32, (uint32_t)(DWORD_PTR)sh);
  c.args[0] = b.eax + z0 * W * 2 + x0 * 2, c.args[1] = W * 2, c.args[2] = 257, c.args[3] = 257;
  HpDispatch(&c);
  CHECK(c.target == g_hpTarget[Site(0xC2AA32)], "ctor goes on to EA");
  F(sh, 0x90) = c.args[0], F(sh, 0x94) = c.args[1], F(sh, 0x98) = c.args[2], F(sh, 0x9C) = c.args[3];  // EA's 0xC29B80
  return sh;
}
static BYTE* Clone(BYTE* src) {
  BYTE* sh = (BYTE*)calloc(1, 0xA0);
  Frame c = Fr(0xC2AB18, (uint32_t)(DWORD_PTR)sh);
  c.args[0] = (uint32_t)(DWORD_PTR)src;
  HpDispatch(&c);
  memcpy(sh + 0x90, src + 0x90, 16);  // EA's 0xC2A240
  return sh;
}
static int g_sampleBad;
static void SampleCheck(BYTE* sh, uint32_t x0, uint32_t z0, int n) {
  for (int i = 0; i < n; i++) {
    const int32_t x = (int32_t)(Rnd() % 300) - 20, z = (int32_t)(Rnd() % 300) - 20;
    float a[4], b[4];
    Sample(sh, NULL, a, x, z);
    int xc = x < 0 ? 0 : x > 256 ? 256 : x, zc = z < 0 ? 0 : z > 256 ? 256 : z;
    b[0] = (float)Ref((int)(z0 + zc), (int)(x0 + xc));
    if (a[0] != b[0] || a[3] != b[0]) g_sampleBad++;
  }
}

static void Fill(uint32_t seed) {
  g_rng = seed;
  g_ref.resize((size_t)W * H);
  g_file.resize((size_t)W * H * 2);
  for (size_t i = 0; i < g_ref.size(); i++) {
    g_ref[i] = (uint16_t)Rnd();
    g_file[2 * i] = (BYTE)(g_ref[i] >> 8), g_file[2 * i + 1] = (BYTE)g_ref[i];
  }
}
static void Setup() {
  g_tlsPins = TlsAlloc(), g_tlsMap = TlsAlloc(), g_tlsFake = TlsAlloc();
  g_shapes = (decltype(g_shapes))VirtualAlloc(NULL, kShapeCap * sizeof *g_shapes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  g_streamVt[0x30 / 4] = (void*)StRead;
  for (int i = 0; i < kSites; i++) g_hpTarget[i] = g_sites[i].target;
  g_hpTarget[Site(0xAA83BC)] = (uint32_t)(DWORD_PTR)FakeWrite;
  g_hpTarget[Site(0xC875AD)] = (uint32_t)(DWORD_PTR)FakeAcc1;
  g_hpTarget[Site(0xC251F7)] = (uint32_t)(DWORD_PTR)FakeAcc4;
  g_hpEaSample = (SampleFn)EaSample, g_hpEaDtor = (DtorFn)EaDtor;
  static const float one = 1.0f;
  g_spNum = &one;
}

static int SampleCases(const char* in, const char* out) {  // oracle: "x0 z0 x z" per line on the seed-7 map
  W = 513, H = 513;
  Fill(7);
  g_pager = 1, g_minBytes = 1;
  BYTE* m = NewMap(W, H);
  LoadMap(m, true);
  FILE* fi = fopen(in, "r");
  FILE* fo = fopen(out, "w");
  if (!fi || !fo) return 2;
  unsigned x0, z0; int x, z;
  std::vector<BYTE*> shapes;
  while (fscanf(fi, "%u %u %d %d", &x0, &z0, &x, &z) == 4) {
    BYTE* sh = NewShape(m, x0, z0);
    float o[4];
    Sample(sh, NULL, o, x, z);
    fprintf(fo, "%.1f\n", o[0]);
    Dtor(sh, NULL, 1);
  }
  fclose(fi), fclose(fo);
  return 0;
}

int main(int argc, char** argv) {
  Setup();
  if (argc == 4 && !strcmp(argv[1], "sample")) return SampleCases(argv[2], argv[3]);
  if (argc > 1) g_quiet = 0;
  Fill(1);
  g_pager = 1, g_guard = 0, g_minBytes = 1 << 20, g_viewBudget = 8u << 20;  // 1025 x 777 = 1.6 MB: paged; budget small: evicts

  // 1. load: the section holds what EA would hold
  g_map = NewMap(W, H);
  LoadMap(g_map, true);
  Rec* r = RecOfS((void*)(DWORD_PTR)F(g_map, 0x38));
  CHECK(r && r->loaded && r->stride == W * 2, "load recorded");
  std::vector<BYTE> rows((size_t)H * W * 2);
  CHECK(AtlasHeightRows((void*)(DWORD_PTR)F(g_map, 0x38), 0, H, W * 2, rows.data()) && !memcmp(rows.data(), g_ref.data(), rows.size()), "rows equal");
  const void* full = AtlasHeightFullView((void*)(DWORD_PTR)F(g_map, 0x38));
  CHECK(full && !memcmp(full, g_ref.data(), rows.size()), "whole view equal");
  CHECK(AtlasHeightIsPaged((void*)(DWORD_PTR)F(g_map, 0x38)), "is paged");

  // 2. getter sites: every row EA may read (rect +- 4) through B', with eviction (8 MB budget, 1.6 MB map: few bands)
  int bad = 0;
  for (int i = 0; i < 3000; i++) bad += !GetterRound(g_map);
  CHECK(bad == 0, "getter rounds: %d wrong", bad);
  CHECK(c_misses > 10, "bands mapped %ld", c_misses);
  // two threads at once
  HANDLE t[2] = {CreateThread(NULL, 0, Worker, g_map, 0, NULL), CreateThread(NULL, 0, Worker, g_map, 0, NULL)};
  WaitForMultipleObjects(2, t, TRUE, INFINITE);
  CHECK(g_threadBad == 0, "threads: %ld wrong", g_threadBad);
  // cost of a point read through the dispatch (the water grid's pattern: neighbouring rows, one thread)
  {
    const double t0 = Us();
    uint32_t acc = 0;
    for (int i = 0; i < 1000000; i++) { Frame f = Fr(0xC29F69, (uint32_t)(DWORD_PTR)g_map); f.ebx = (uint32_t)(i / 2000 % (H - 1)); HpDispatch(&f); acc += f.eax; }
    printf("point read dispatch: %.0f ns per call (%u)\n", (Us() - t0) * 1000.0 / 1000000, acc & 1);
  }
  // the copy source with TP-3 on: S; with it off: the whole map
  g_tpOn = 1;
  { Frame f = Fr(0xC2422C, (uint32_t)(DWORD_PTR)g_map); HpDispatch(&f); CHECK(f.eax == F(g_map, 0x38), "copy source S"); }
  g_tpOn = 0;
  { Frame f = Fr(0xC24F9C, (uint32_t)(DWORD_PTR)g_map); HpDispatch(&f); CHECK(f.eax != F(g_map, 0x38) && !memcmp((void*)(DWORD_PTR)f.eax, g_ref.data(), rows.size()), "copy source whole view"); }

  // 3. accessors run EA's code on a copy of the map whose +0x38 is B'
  bad = 0;
  for (int i = 0; i < 2000; i++) {
    const uint32_t x = Rnd() % (W + 3), z = Rnd() % (H + 3);
    Frame f = Fr(0xC875AD, (uint32_t)(DWORD_PTR)g_map);
    f.args[0] = x, f.args[1] = z;
    HpDispatch(&f);
    const float got = FakeAcc1((BYTE*)(DWORD_PTR)f.ecx, NULL, x, z);
    const float want = x < W && z < H ? (float)Ref((int)z, (int)x) * 0.25f : -1.0f;
    bad += got != want || f.target != (uint32_t)(DWORD_PTR)FakeAcc1;
    const float fx = (float)(Rnd() % (W * 4)) / 4.0f - 2.0f, fz = (float)(Rnd() % (H * 4)) / 4.0f - 2.0f;
    Frame g = Fr(0xC251F7, (uint32_t)(DWORD_PTR)g_map);
    memcpy(&g.args[0], &fx, 4), memcpy(&g.args[1], &fz, 4);
    HpDispatch(&g);
    const float got4 = FakeAcc4((BYTE*)(DWORD_PTR)g.ecx, NULL, fx, fz);
    const int c = (int)fx, rr = (int)fz;
    const float want4 = (uint32_t)c >= W - 1 || (uint32_t)rr >= H - 1 ? -1.0f : (float)(Ref(rr, c) + Ref(rr, c + 1) * 3 + Ref(rr + 1, c) * 5 + Ref(rr + 1, c + 1) * 7);
    bad += got4 != want4;
  }
  CHECK(bad == 0, "accessors: %d wrong", bad);

  // 4. sampler on shapes and clones (cells 256 apart, as EA's 257 x 257 shapes)
  std::vector<BYTE*> sh;
  for (uint32_t z0 = 0; z0 + 256 < H; z0 += 256)
    for (uint32_t x0 = 0; x0 + 256 < W; x0 += 256) {
      BYTE* s = NewShape(g_map, x0, z0);
      SampleCheck(s, x0, z0, 400);
      BYTE* c = Clone(s);
      SampleCheck(c, x0, z0, 400);
      sh.push_back(s), sh.push_back(c);
    }
  CHECK(g_sampleBad == 0, "sampler: %d wrong", g_sampleBad);
  CHECK(r->shapes == (LONG)sh.size(), "shapes %ld of %u", r->shapes, (unsigned)sh.size());

  // 5. saver: the stream gets the bytes EA's single write would give
  g_saved.clear();
  { Frame f = Fr(0xAA83BC, 0); f.args[0] = 1, f.args[1] = F(g_map, 0x38), f.args[2] = W * H, f.args[3] = 0; HpDispatch(&f);
    CHECK(f.target == (uint32_t)(DWORD_PTR)HpRet0 && g_saved == g_file, "saver bytes (%u)", (unsigned)g_saved.size()); }

  // 6. guard: the unload parks the map while shapes point into it; the last shape's destructor deletes it
  g_guard = 1;
  BYTE holder[0x40] = {};
  F(holder, 8) = (uint32_t)(DWORD_PTR)g_map;
  { Frame f = Fr(0xC62C49, (uint32_t)(DWORD_PTR)holder); HpDispatch(&f);
    CHECK(f.target == (uint32_t)(DWORD_PTR)HpRet0 && F(holder, 8) == 0 && holder[0x1C] == 1 && r->parked, "parked"); }
  SampleCheck(sh[0], 0, 0, 200);
  CHECK(g_sampleBad == 0, "sampler on the parked map: %d wrong", g_sampleBad);
  for (size_t i = 0; i < sh.size(); i++) { CHECK(g_mapDtors == 0, "map deleted early at shape %u", (unsigned)i); Dtor(sh[i], NULL, 1); }
  CHECK(g_mapDtors == 1 && !r->used && c_freedParked == 1, "parked map deleted once with its last shape (%d)", g_mapDtors);
  for (View& v : g_views) CHECK(!v.map || v.r != r, "a view of the freed map is left");

  // 7. guard off: a map freed under its shapes; the sampler refuses (0) instead of reading freed memory
  g_guard = 0;
  BYTE* m2 = NewMap(W, H);
  LoadMap(m2, true);
  BYTE* s2 = NewShape(m2, 256, 256);
  SampleCheck(s2, 256, 256, 50);
  MapDtor(m2, NULL, 1);
  const LONG ref0 = c_refused;
  float o[4] = {9, 9, 9, 9};
  Sample(s2, NULL, o, 5, 5);
  CHECK(o[0] == 0 && o[3] == 0 && c_refused > ref0, "refused after free");
  Dtor(s2, NULL, 1);
  CHECK(!RecOfObj(m2), "record gone after its last shape");

  // 8. small maps stay in EA's heap; their getter is the plain field, their shapes EA's sampler
  W = 300, H = 200;
  Fill(3);
  BYTE* m3 = NewMap(W, H);
  LoadMap(m3, false);
  { Frame f = Fr(0xC243A9, (uint32_t)(DWORD_PTR)m3); uint32_t rc[4] = {0, 5, 10, 20}; f.edi = (uint32_t)(DWORD_PTR)rc; HpDispatch(&f); CHECK(f.eax == F(m3, 0x38), "vanilla getter"); }
  BYTE* s3 = NewShape(m3, 10, 10);
  { float a[4]; Sample(s3, NULL, a, 3, 4); CHECK(a[0] == (float)Ref(14, 13), "vanilla sampler"); }
  Dtor(s3, NULL, 1);

  // 9. leak check: no section, view or shape left
  int views = 0;
  for (View& v : g_views) views += v.map != NULL;
  int recs = 0;
  for (Rec& x : g_rec) recs += x.used && x.paged;
  CHECK(views == 0 && recs == 0 && c_shapesLive == 0, "left: %d views, %d paged records, %ld shapes", views, recs, c_shapesLive);
  CHECK(c_bug == 0, "bugs %ld", c_bug);
  printf("height pager self-check: %s (%d checks, %ld band misses, %ld hits)\n", g_fails ? "FAIL" : "PASS", g_checks, c_misses, c_hits);
  return g_fails ? 1 : 0;
}
