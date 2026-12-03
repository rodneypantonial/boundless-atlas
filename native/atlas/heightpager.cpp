// Height pager, game side (docs/044 TP-5, §9). EA's height map samples (w x h x 2 bytes, one 134.3 MB block at 8192 m,
// loaded on demand in edit modes and saves; the water grid loads a second copy) go to a pagefile-backed section instead
// of EA's heap; the game maps bands of rows of it while a reader runs. Address space is what is scarce, not RAM.
// Also the EA fix [Terrain] HeightShapeGuard (docs/044 §9.6): EA's unload deletes the height map while height-field
// shapes still point into it; the guard keeps the map until its last shape goes.
//
// Switches: [Terrain] HeightPager=0 (default off), HeightViewMb=24 (8..128), HeightMinMb=32 (maps smaller than this stay
// in EA's heap). [Terrain] HeightShapeGuard=0 (default off; independent of the pager).
//
// Sites (Steam 1.67; every site is a call rel32 whose target is compared first, plus two vtable slots; all or none):
//   getter 0xF1D820 at 0xC2422C 0xC24F9C (optimizer copy source), 0xC243A9 (H3 chunk mesh), 0xC245F7 0xC2815C 0xC25C53
//     (H4 normal / light maps), 0xC29F69 (H2 bilinear), 0xC2A9B8 (H1 shape base)        -> a band view for the rows read
//   0xC875AD -> 0xAA83D0, 0xC251F7 -> 0xAA8410 (H5 accessors)                            -> EA's code on a copy of the map
//   0xAA86FB alloc, 0xAA8717 file read (loader 0xAA8640), 0xAA87ED free (map destructor), 0xAA83BC saver write
//   0xC2AA32 shape constructor 0xC29B80, 0xC2AB18 clone 0xC2A240, vtable 0x107690C slot 0 (destructor), slot 10
//     0x1076934 (sampler 0xC29C60), 0xC62C49 map drop 0xC29BC0 (guard)
// A paged map's sample pointer is S, a 64 KB no-access reservation: a reader we missed faults there (logged with EIP).
//
// Exactness: every reader runs EA's own code on the same bytes, with a base B' such that B' + row * stride is the row in
// a mapped band (full rows, so columns need no footprint); bands cover the rows each site reads plus 4 rows each side
// (rows outside the map read as zero: EA reads heap bytes there). The sampler slot is EA's clamp and one sample; the
// shape keeps S + offset, so the cell comes from the offset (docs/044 §9.4). Household Sims: no Sim state.
//
// Failure: anything before the map is paged (no section, no S) leaves that map in EA's heap. A band view that cannot be
// mapped evicts every unpinned view and retries; if it still fails the reader gets S and faults at a known address
// (the address space is gone at that point; vanilla would have failed the 134 MB allocation first).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdint.h>
#ifdef HP_TEST
#define ATLAS_A(x) (x)  // the host test links this file alone: Steam addresses as they are
#else
#include "atlas_sites.h"
#endif

extern const int g_verHp = 1;  // feature integer on atlas.cpp's start line

void AtlasLogV(const char* fmt, va_list a);
bool AtlasTilePagerOn();  // terrainpager.cpp: its O1 (0xC883E0) is hooked and takes a paged source
const void* AtlasHeightFullView(const void* src);

static void LogRaw(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }
static void LogP(const char* pre, const char* fmt, va_list a) {
  char s[480];
  _vsnprintf(s, sizeof s, fmt, a); s[sizeof s - 1] = 0;
  LogRaw("%s %s", pre, s);
}
static void Log(const char* fmt, ...) { va_list a; va_start(a, fmt); LogP("atlas:heights", fmt, a); va_end(a); }
static void LogG(const char* fmt, ...) { va_list a; va_start(a, fmt); LogP("atlas:hshape", fmt, a); va_end(a); }
static volatile LONG g_keys[8];  // light-key rate limit: the first 5 per key
enum { kKeyView, kKeyRefuse, kKeyLoad, kKeyBug, kKeyFault, kKeyPark };
#define LOGKEY(k, ...) do { if (InterlockedIncrement(&g_keys[k]) <= 5) Log(__VA_ARGS__); } while (0)

// ---- EA (Steam 1.67) ----
enum : uint32_t {
  kGetter = 0xF1D820, kAcc1 = 0xAA83D0, kAcc4 = 0xAA8410, kEaAlloc = 0x4E69D0, kEaRead = 0xAA8300, kEaFree = 0x4E3F70,
  kEaWrite = 0x4DDB00, kCtor = 0xC29B80, kClone = 0xC2A240, kDrop = 0xC29BC0, kVtShape = 0x107690C, kSlotDtor = 0x107690C,
  kSlotSample = 0x1076934, kEaDtor = 0xC29CC0, kEaSample = 0xC29C60, kSpacingNum = 0x107A538,
};
enum Kind : uint8_t { kRowsRect, kRowsArgs, kRowsEsp, kRowsRect2, kRowsPoint, kShapeBase, kCopySrc, kAccInt, kAccFloat, kAlloc,
                      kRead, kFree, kSave, kCtorK, kCloneK, kDropK };
struct Site { uint32_t at, target; Kind kind; uint8_t pager, guard; };
static const Site g_sites[] = {
  {0xC2422C, kGetter, kCopySrc, 1, 0},  {0xC24F9C, kGetter, kCopySrc, 1, 0},
  {0xC243A9, kGetter, kRowsRect, 1, 0},   // H3: edi = cell rect {x0, z0, w, h} (0xC2A470), rows z0 .. z0 + h
  {0xC245F7, kGetter, kRowsArgs, 1, 0},   // H4 0xC245D0: [ebp+0x10] z0, [ebp+0x18] h
  {0xC2815C, kGetter, kRowsEsp, 1, 0},    // H4 0xC28140: caller's [esp+0x48] z0, [esp+0x50] h
  {0xC25C53, kGetter, kRowsRect2, 1, 0},  // H4 0xC25C30: ebx = rect {+8 x0, +0xC z0, +0x10 w, +0x14 h}
  {0xC29F69, kGetter, kRowsPoint, 1, 0},  // H2 0xC29EE0: ebx = row, reads ebx and ebx + 1
  {0xC2A9B8, kGetter, kShapeBase, 1, 1},  // H1: base of the cell's shape (the guard needs the map too)
  {0xC875AD, kAcc1, kAccInt, 1, 0},       {0xC251F7, kAcc4, kAccFloat, 1, 0},
  {0xAA86FB, kEaAlloc, kAlloc, 1, 0},     {0xAA8717, kEaRead, kRead, 1, 0},
  {0xAA87ED, kEaFree, kFree, 1, 1},       {0xAA83BC, kEaWrite, kSave, 1, 0},
  {0xC2AA32, kCtor, kCtorK, 1, 1},        {0xC2AB18, kClone, kCloneK, 1, 1},
  {0xC62C49, kDrop, kDropK, 0, 1},
};
enum { kSites = sizeof g_sites / sizeof g_sites[0] };

// Height map (0x64 bytes, docs/015 §2.1): +0x14 w, +0x18 h, +0x38 samples; stride = w * 2 (0xAA8550).
static inline uint32_t& F(void* o, uint32_t off) { return *(uint32_t*)((BYTE*)o + off); }

// ---- state ----
enum { kPad = 4, kStep = 64, kBand = 336, kMaxRec = 16, kMaxViews = 32, kShapeCap = 1 << 15 };
struct Rec {        // one height map we know: paged (section) or vanilla (tracked for the guard only)
  void* obj;
  uint32_t gen, w, h, stride, secRows;
  BYTE* S;          // paged: the fake sample pointer (no-access reservation)
  HANDLE sec;
  LONG shapes;      // live height-field shapes (and clones) on this map
  uint8_t used, paged, loaded, parked, dead;
};
struct View { Rec* r; uint32_t gen, start, rows, bytes, tick; BYTE* map; BYTE* row0; LONG pins; uint32_t id; };
struct Pins { uint32_t v[2], id[2]; };

static int g_pager, g_guard;
static uint32_t g_viewBudget = 24u << 20, g_minBytes = 32u << 20;
static SRWLOCK g_lk = SRWLOCK_INIT;
static Rec g_rec[kMaxRec];
static uint32_t g_gen, g_viewId, g_tick, g_viewBytes;
static View g_views[kMaxViews];
static struct { void* shape; uint8_t rec; uint32_t gen; } * g_shapes;  // open addressing, tombstone = (void*)1
static DWORD g_tlsPins = TLS_OUT_OF_INDEXES, g_tlsMap = TLS_OUT_OF_INDEXES, g_tlsFake = TLS_OUT_OF_INDEXES;
static BYTE* g_full;    // the optimizer copy source's whole-map view (only when 0xC883E0 is EA's)
static Rec* g_fullRec;
static volatile LONG c_hits, c_misses, c_mapFail, c_overBudget, c_samples, c_refused, c_loads, c_parked, c_freedParked,
    c_shapesPeak, c_shapesLive, c_saves, c_copy, c_mapUsMax, c_faults, c_bug;

static const float* g_spNum;  // 0xAA8410's numerator kSpacingNum, set at install (the self-check points it at its own)
static double Us() { LARGE_INTEGER q, f; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f); return q.QuadPart * 1e6 / f.QuadPart; }
static void Max(volatile LONG* v, LONG x) { for (LONG o = *v; o < x && InterlockedCompareExchange(v, x, o) != o; o = *v) {} }

static Rec* RecOfS(const void* p) {  // with g_lk held
  for (Rec& r : g_rec) if (r.used && r.paged && r.S == p) return &r;
  return NULL;
}
static Rec* RecOfObj(void* o) {
  for (Rec& r : g_rec) if (r.used && !r.dead && r.obj == o) return &r;
  return NULL;
}
static Rec* RecNew(void* o) {
  for (Rec& r : g_rec)
    if (!r.used) { memset(&r, 0, sizeof r); r.used = 1, r.obj = o, r.gen = ++g_gen; return &r; }
  LOGKEY(kKeyBug, "BUG: more than %d height maps tracked", kMaxRec);
  return NULL;
}

// ---- views ----
static void Unmap(View& v) {
  if (!v.map) return;
  UnmapViewOfFile(v.map);
  g_viewBytes -= v.bytes;
  v.map = v.row0 = NULL, v.r = NULL, v.pins = 0;
}
static void UnmapRec(Rec* r) {  // with g_lk exclusive
  for (View& v : g_views) if (v.map && v.r == r) Unmap(v);
  if (g_fullRec == r && g_full) UnmapViewOfFile(g_full), g_full = NULL, g_fullRec = NULL;
}
static void CloseRec(Rec* r) {  // with g_lk exclusive: the section and S go; the record stays while shapes point at it
  UnmapRec(r);
  if (r->sec) CloseHandle(r->sec), r->sec = NULL;
  if (r->S) VirtualFree(r->S, 0, MEM_RELEASE), r->S = NULL;
  r->dead = 1;
  if (r->shapes <= 0) r->used = 0;
}
static BYTE* MapRows(Rec* r, uint32_t start, uint32_t rows, uint32_t* bytes, BYTE** row0, DWORD access) {
  const unsigned long long off = (unsigned long long)start * r->stride, al = off & ~0xFFFFull;
  const uint32_t delta = (uint32_t)(off - al);
  *bytes = rows * r->stride + delta;
  BYTE* m = (BYTE*)MapViewOfFile(r->sec, access, (DWORD)(al >> 32), (DWORD)al, *bytes);
  if (m) *row0 = m + delta;
  return m;
}
// A band for padded rows [pl, ph] of r, pinned for this thread. With g_lk exclusive. Returns the view index or -1.
static int Band(Rec* r, uint32_t pl, uint32_t ph) {
  const uint32_t start = pl / kStep * kStep;
  uint32_t rows = kBand > ph - start + 1 ? kBand : ph - start + 1;
  if (start + rows > r->secRows) rows = r->secRows - start;
  int free = -1, lru = -1;
  for (int i = 0; i < kMaxViews; i++) {
    View& v = g_views[i];
    if (!v.map) { if (free < 0) free = i; continue; }
    if (v.r == r && v.gen == r->gen && v.start <= pl && ph < v.start + v.rows) { v.tick = ++g_tick; InterlockedIncrement(&c_hits); return i; }
    if (!v.pins && (lru < 0 || v.tick < g_views[lru].tick)) lru = i;
  }
  InterlockedIncrement(&c_misses);
  const uint32_t want = rows * r->stride + 0x10000;
  while (g_viewBytes + want > g_viewBudget) {  // evict the least recently used unpinned views
    int e = -1;
    for (int i = 0; i < kMaxViews; i++) if (g_views[i].map && !g_views[i].pins && (e < 0 || g_views[i].tick < g_views[e].tick)) e = i;
    if (e < 0) { InterlockedIncrement(&c_overBudget); break; }
    Unmap(g_views[e]);
    if (free < 0) free = e;
  }
  if (free < 0) free = lru;
  if (free < 0) { LOGKEY(kKeyBug, "BUG: %d views, all pinned", kMaxViews); return -1; }
  View& v = g_views[free];
  Unmap(v);
  const double t0 = Us();
  uint32_t bytes; BYTE* row0;
  BYTE* m = MapRows(r, start, rows, &bytes, &row0, FILE_MAP_READ);
  if (!m) {
    for (View& o : g_views) if (o.map && !o.pins) Unmap(o);
    m = MapRows(r, start, rows, &bytes, &row0, FILE_MAP_READ);
  }
  if (!m) { InterlockedIncrement(&c_mapFail); LOGKEY(kKeyView, "view of rows %u..%u (%u KB) failed (error %lu): no room", start, start + rows - 1, rows * r->stride >> 10, GetLastError()); return -1; }
  Max(&c_mapUsMax, (LONG)(Us() - t0));
  v.r = r, v.gen = r->gen, v.start = start, v.rows = rows, v.bytes = bytes, v.map = m, v.row0 = row0, v.tick = ++g_tick, v.pins = 0, v.id = ++g_viewId;
  g_viewBytes += bytes;
  return free;
}
static Pins* MyPins() {
  Pins* p = (Pins*)TlsGetValue(g_tlsPins);
  if (!p) { p = (Pins*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(Pins)); TlsSetValue(g_tlsPins, p); }
  return p;
}
static void Pin(int i) {  // with g_lk exclusive: this thread keeps its last two bands (the reader running and one before)
  Pins* p = MyPins();
  if (!p) return;
  if (p->id[1] && g_views[p->v[1]].id == p->id[1] && g_views[p->v[1]].pins > 0) g_views[p->v[1]].pins--;
  p->v[1] = p->v[0], p->id[1] = p->id[0];
  p->v[0] = (uint32_t)i, p->id[0] = g_views[i].id;
  g_views[i].pins++;
}
// B' for map rows [lo, hi] of r: B' + row * stride is that row's address. With nothing mapped: S (faults, logged).
static uint32_t BaseFor(Rec* r, int lo, int hi) {
  if (lo > hi) { const int t = lo; lo = hi, hi = t; }
  int pl = lo - 4 + kPad, ph = hi + 4 + kPad;
  if (pl < 0) pl = 0;
  if (ph > (int)r->secRows - 1) ph = (int)r->secRows - 1;
  if (pl > ph) pl = ph;
  // fast path, no lock: this thread's own pinned bands (a pinned view is never evicted; the water grid build and the
  // sampler-free readers call here once per point, millions of times at 8192 m)
  if (Pins* p = (Pins*)TlsGetValue(g_tlsPins))
    for (int k = 0; k < 2; k++) {
      const View& v = g_views[p->v[k]];
      if (p->id[k] && v.id == p->id[k] && v.r == r && v.gen == r->gen && v.start <= (uint32_t)pl && (uint32_t)ph < v.start + v.rows) {
        InterlockedIncrement(&c_hits);
        return (uint32_t)(DWORD_PTR)v.row0 - (v.start - kPad) * r->stride;
      }
    }
  AcquireSRWLockExclusive(&g_lk);
  const int i = Band(r, (uint32_t)pl, (uint32_t)ph);
  uint32_t b = (uint32_t)(DWORD_PTR)r->S;
  if (i >= 0) {
    Pin(i);
    const View& v = g_views[i];
    b = (uint32_t)(DWORD_PTR)v.row0 - (v.start - kPad) * r->stride;
  }
  ReleaseSRWLockExclusive(&g_lk);
  return b;
}

// ---- the EA fix: shapes per map ----
static uint32_t Hash(const void* p) { return ((uint32_t)(DWORD_PTR)p >> 4) * 2654435761u >> 17; }
static int ShapeFind(const void* s) {
  for (uint32_t i = Hash(s), n = 0; n < kShapeCap; i = (i + 1) & (kShapeCap - 1), n++) {
    if (!g_shapes[i].shape) return -1;
    if (g_shapes[i].shape == s) return (int)i;
  }
  return -1;
}
static void ShapeAdd(void* s, Rec* r) {  // with g_lk exclusive
  const int old = ShapeFind(s);
  if (old >= 0) {  // a reused address that never passed our destructor (should not happen)
    LOGKEY(kKeyBug, "BUG: shape 0x%08X recorded twice", (uint32_t)(DWORD_PTR)s);
    Rec& o = g_rec[g_shapes[old].rec];
    if (o.gen == g_shapes[old].gen) o.shapes--;
    g_shapes[old].shape = (void*)1;
  }
  for (uint32_t i = Hash(s), n = 0; n < kShapeCap; i = (i + 1) & (kShapeCap - 1), n++)
    if ((DWORD_PTR)g_shapes[i].shape <= 1) {
      g_shapes[i].shape = s, g_shapes[i].rec = (uint8_t)(r - g_rec), g_shapes[i].gen = r->gen;
      r->shapes++;
      Max(&c_shapesPeak, InterlockedIncrement(&c_shapesLive));
      return;
    }
  LOGKEY(kKeyBug, "BUG: shape table full (%d)", kShapeCap);
}
// Removes s; returns a parked map whose last shape this was (the caller deletes it outside the lock).
static void* ShapeDel(void* s) {  // with g_lk exclusive
  const int i = ShapeFind(s);
  if (i < 0) return NULL;
  Rec& r = g_rec[g_shapes[i].rec];
  const bool same = r.used && r.gen == g_shapes[i].gen;
  g_shapes[i].shape = (void*)1;
  InterlockedDecrement(&c_shapesLive);
  if (!same || --r.shapes > 0) return NULL;
  if (r.parked) { r.parked = 0; void* o = r.obj; if (!r.paged) r.used = 0; return o; }  // paged: its free closes it
  if (r.dead) r.used = 0;
  return NULL;
}

// ---- dispatch (every call site) ----
struct Frame { uint32_t edi, esi, ebp, esp0, ebx, edx, ecx, eax, flags, target, ret; uint32_t args[6]; };
typedef void*(__fastcall* AllocFn)(void*, void*, uint32_t, uint32_t);
typedef void(__cdecl* ReadFn)(void*, uint32_t, void*, uint32_t);
typedef void(__cdecl* FreeFn)(void*);
typedef char(__cdecl* WriteFn)(void*, const void*, uint32_t, uint32_t);
typedef void*(__fastcall* SampleFn)(void*, void*, float*, int32_t, int32_t);
typedef void*(__fastcall* DtorFn)(void*, void*, uint32_t);
typedef void(__fastcall* MapDtorFn)(void*, void*, uint32_t);
#ifdef HP_TEST
uint32_t g_hpTarget[kSites];  // the self-check points these at its fakes
SampleFn g_hpEaSample;
DtorFn g_hpEaDtor;
#define TARGET(i) g_hpTarget[i]
#define SITE_AT(i) g_sites[i].at
#else
static uint32_t g_at[kSites], g_target[kSites];  // the edition's call sites and targets, set at install (Steam: the table)
#define TARGET(i) g_target[i]
#define SITE_AT(i) g_at[i]
#endif
extern "C" void HpRet0();
extern "C" void HpRet8();

static void Load(Frame* f, Rec* r);
static uint32_t Dispatch(Frame* f) {
  const uint32_t at = f->ret - 5;
  int i = 0;
  while (i < kSites && SITE_AT(i) != at) i++;
  if (i == kSites) { InterlockedIncrement(&c_bug); LOGKEY(kKeyBug, "BUG: dispatch from 0x%08X", at); return 0; }
  const Site& s = g_sites[i];
  const uint32_t ea = TARGET(i);
  void* m = (void*)(DWORD_PTR)f->ecx;
  switch (s.kind) {
    case kRowsRect: case kRowsArgs: case kRowsEsp: case kRowsRect2: case kRowsPoint: case kShapeBase: case kCopySrc: {
      f->eax = F(m, 0x38);  // the getter's own result unless the map is ours
      if (s.kind == kShapeBase && (g_guard || g_pager)) TlsSetValue(g_tlsMap, m);
      AcquireSRWLockShared(&g_lk);
      Rec* r = g_pager ? RecOfS((void*)(DWORD_PTR)f->eax) : NULL;
      ReleaseSRWLockShared(&g_lk);
      if (!r || s.kind == kShapeBase) return (uint32_t)(DWORD_PTR)HpRet0;
      const uint32_t esp = (uint32_t)(DWORD_PTR)&f->args[0];  // the caller's esp at the call
      int lo, hi;
      switch (s.kind) {
        case kRowsRect: lo = (int)F((void*)(DWORD_PTR)f->edi, 4), hi = lo + (int)F((void*)(DWORD_PTR)f->edi, 0xC); break;
        case kRowsArgs: lo = *(int*)(DWORD_PTR)(f->ebp + 0x10), hi = lo + *(int*)(DWORD_PTR)(f->ebp + 0x18); break;
        case kRowsEsp: lo = *(int*)(DWORD_PTR)(esp + 0x48), hi = lo + *(int*)(DWORD_PTR)(esp + 0x50); break;
        case kRowsRect2: lo = (int)F((void*)(DWORD_PTR)f->ebx, 0xC), hi = lo + (int)F((void*)(DWORD_PTR)f->ebx, 0x14); break;
        case kRowsPoint: lo = (int)f->ebx, hi = lo + 1; break;
        default: {  // kCopySrc: 0xC24220 / 0xC24F90 hand the whole map to 0xC883E0
          InterlockedIncrement(&c_copy);
          if (AtlasTilePagerOn()) return (uint32_t)(DWORD_PTR)HpRet0;  // TP-3 reads rows through AtlasHeightRows
          const void* p = AtlasHeightFullView(r->S);
          if (p) f->eax = (uint32_t)(DWORD_PTR)p;
          else LOGKEY(kKeyView, "optimizer copy source: no room for a whole-map view (%u MB): EA's copy build will fault", r->h * r->stride >> 20);
          return (uint32_t)(DWORD_PTR)HpRet0;
        }
      }
      if (lo < -kPad) lo = -kPad;
      if (hi > (int)r->h - 1 + kPad) hi = (int)r->h - 1 + kPad;
      if (lo > (int)r->h - 1 + kPad) lo = (int)r->h - 1 + kPad;
      if (hi < -kPad) hi = -kPad;
      f->eax = BaseFor(r, lo, hi);
      return (uint32_t)(DWORD_PTR)HpRet0;
    }
    case kAccInt: case kAccFloat: {  // ecx = map; EA's accessor runs on a copy of the map with +0x38 = B'
      AcquireSRWLockShared(&g_lk);
      Rec* r = RecOfS((void*)(DWORD_PTR)F(m, 0x38));
      ReleaseSRWLockShared(&g_lk);
      if (!r) return ea;
      int row;
      if (s.kind == kAccInt) row = (int)f->args[1];
      else {  // 0xAA8410: row = cvttss2si(z * (1 / spacing)); the band's margin covers a rounding difference
        const float z = *(const float*)&f->args[1], k = *g_spNum / *(const float*)((BYTE*)m + 0xC), t = k * z;
        row = t != t || t > 1e9f || t < -1e9f ? 0 : (int)t;
      }
      if (row < -kPad) row = -kPad;
      if (row > (int)r->h) row = (int)r->h;
      BYTE* fake = (BYTE*)TlsGetValue(g_tlsFake);
      if (!fake && (fake = (BYTE*)HeapAlloc(GetProcessHeap(), 0, 0x64)) != NULL) TlsSetValue(g_tlsFake, fake);
      if (!fake) return ea;
      memcpy(fake, m, 0x64);
      F(fake, 0x38) = BaseFor(r, row, row + 1);
      f->ecx = (uint32_t)(DWORD_PTR)fake;
      return ea;
    }
    case kAlloc: {  // 0xAA86FB: thiscall(heap; size, 0), esi = the map, w and h set
      void* map = (void*)(DWORD_PTR)f->esi;
      const uint32_t size = f->args[0];
      if (!g_pager || size < g_minBytes || F(map, 0x14) * F(map, 0x18) * 2 != size) return ea;
      const uint32_t stride = F(map, 0x14) * 2, rows = F(map, 0x18) + 2 * kPad;
      const unsigned long long secBytes = (unsigned long long)rows * stride;
      HANDLE sec = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE | SEC_COMMIT, (DWORD)(secBytes >> 32), (DWORD)secBytes, NULL);
      BYTE* S = sec ? (BYTE*)VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_NOACCESS) : NULL;
      AcquireSRWLockExclusive(&g_lk);
      Rec* r = S ? RecNew(map) : NULL;
      if (r) r->paged = 1, r->S = S, r->sec = sec, r->w = F(map, 0x14), r->h = F(map, 0x18), r->stride = stride, r->secRows = rows;
      ReleaseSRWLockExclusive(&g_lk);
      if (!r) {
        LOGKEY(kKeyLoad, "load: %u x %u kept in EA's heap (section %s, error %lu)", F(map, 0x14), F(map, 0x18), sec ? "ok, no record" : "failed", GetLastError());
        if (S) VirtualFree(S, 0, MEM_RELEASE);
        if (sec) CloseHandle(sec);
        return ea;
      }
      f->eax = (uint32_t)(DWORD_PTR)S;
      return (uint32_t)(DWORD_PTR)HpRet8;
    }
    case kRead: {  // 0xAA8717: cdecl 0xAA8300(stream, flag, dst, count)
      AcquireSRWLockShared(&g_lk);
      Rec* r = RecOfS((void*)(DWORD_PTR)f->args[2]);
      ReleaseSRWLockShared(&g_lk);
      if (!r) return ea;
      Load(f, r);
      return (uint32_t)(DWORD_PTR)HpRet0;
    }
    case kFree: {  // 0xAA87ED in the map destructor: cdecl free(+0x38)
      AcquireSRWLockExclusive(&g_lk);
      Rec* r = RecOfS((void*)(DWORD_PTR)f->args[0]);
      Rec* t = r ? r : RecOfObj((void*)(DWORD_PTR)f->esi);
      if (t) {
        if (t->shapes > 0) LOGKEY(kKeyRefuse, "map 0x%08X freed with %ld height-field shapes on it (%s)", (uint32_t)(DWORD_PTR)t->obj, t->shapes, g_guard ? "teardown" : "guard off: their reads are refused");
        if (r) CloseRec(r);
        else { t->dead = 1; if (t->shapes <= 0) t->used = 0; }
      }
      ReleaseSRWLockExclusive(&g_lk);
      return r ? (uint32_t)(DWORD_PTR)HpRet0 : ea;
    }
    case kSave: {  // 0xAA83BC: cdecl 0x4DDB00(stream, samples, count, flag), "Save World" only
      AcquireSRWLockShared(&g_lk);
      Rec* r = RecOfS((void*)(DWORD_PTR)f->args[1]);
      ReleaseSRWLockShared(&g_lk);
      if (!r) return ea;
      InterlockedIncrement(&c_saves);
      for (uint32_t row = 0; row < r->h; row += kStep) {
        const uint32_t n = r->h - row < kStep ? r->h - row : kStep;
        const BYTE* p = (const BYTE*)(DWORD_PTR)BaseFor(r, (int)row, (int)(row + n - 1)) + row * r->stride;
        ((WriteFn)(DWORD_PTR)ea)((void*)(DWORD_PTR)f->args[0], p, n * r->w, f->args[3]);
      }
      f->eax = 1;
      return (uint32_t)(DWORD_PTR)HpRet0;
    }
    case kCtorK: case kCloneK: {  // thiscall: the constructor (ptr, stride, w, h) or the copy constructor (src)
      AcquireSRWLockExclusive(&g_lk);
      Rec* r = NULL;
      if (s.kind == kCtorK) {
        void* hm = TlsGetValue(g_tlsMap);
        if (hm) { r = RecOfObj(hm); if (!r) r = RecNew(hm); }
      } else {
        const int j = ShapeFind((void*)(DWORD_PTR)f->args[0]);
        if (j >= 0 && g_rec[g_shapes[j].rec].used && g_rec[g_shapes[j].rec].gen == g_shapes[j].gen) r = &g_rec[g_shapes[j].rec];
      }
      if (r) ShapeAdd(m, r);
      ReleaseSRWLockExclusive(&g_lk);
      if (s.kind == kCtorK) TlsSetValue(g_tlsMap, NULL);
      return ea;
    }
    case kDropK: {  // 0xC62C49: thiscall 0xC29BC0(holder), the unload's map delete
      void* hm = (void*)(DWORD_PTR)F(m, 8);
      AcquireSRWLockExclusive(&g_lk);
      Rec* r = hm ? RecOfObj(hm) : NULL;
      const bool park = g_guard && r && r->shapes > 0;
      if (park) r->parked = 1;
      const LONG n = r ? r->shapes : 0;
      ReleaseSRWLockExclusive(&g_lk);
      if (!park) return ea;
      InterlockedIncrement(&c_parked);
      if (InterlockedIncrement(&g_keys[kKeyPark]) <= 5) LogG("parked map 0x%08X (%u x %u, %u MB%s): %ld height-field shapes still point into it", (uint32_t)(DWORD_PTR)hm, F(hm, 0x14), F(hm, 0x18), F(hm, 0x14) * F(hm, 0x18) * 2 >> 20, r->paged ? ", paged" : "", n);
      F(m, 8) = 0, *((BYTE*)m + 0x1C) = 1, *((BYTE*)m + 0x1D) = 0, *((BYTE*)m + 0x20) = 0;  // EA's writes in 0xC29BC0
      return (uint32_t)(DWORD_PTR)HpRet0;
    }
  }
  return ea;
}

// The file read of a paged map: EA's stream read (vtable +0x30) into section views, 1 MB at a time, swapped as EA does.
static void Load(Frame* f, Rec* r) {
  void* stream = (void*)(DWORD_PTR)f->args[0];
  const uint32_t flag = f->args[1], total = f->args[3] * 2;
  const double t0 = Us();
  uint32_t done = 0;
  bool ok = true;
  while (done < total) {
    const unsigned long long off = (unsigned long long)kPad * r->stride + done, al = off & ~0xFFFFull;
    const uint32_t delta = (uint32_t)(off - al), n = total - done < (1u << 20) ? total - done : (1u << 20);
    BYTE* m = (BYTE*)MapViewOfFile(r->sec, FILE_MAP_WRITE, (DWORD)(al >> 32), (DWORD)al, delta + n);
    if (!m) { ok = false; break; }
    BYTE* p = m + delta;
    typedef char(__fastcall * StRead)(void*, void*, void*, uint32_t);
    ((StRead)(*(void***)stream)[0x30 / 4])(stream, NULL, p, n);
    if (flag != 1) for (uint32_t i = 0; i < n; i += 2) { const BYTE t = p[i]; p[i] = p[i + 1], p[i + 1] = t; }
    UnmapViewOfFile(m);
    done += n;
  }
  r->loaded = 1;
  InterlockedIncrement(&c_loads);
  if (!ok) { InterlockedIncrement(&c_bug); LOGKEY(kKeyBug, "BUG: load of %u x %u: write view failed at byte %u (error %lu): the rest reads as zero", r->w, r->h, done, GetLastError()); }
  LOGKEY(kKeyLoad, "load gen %u: map 0x%08X %u x %u (%u MB) in a section, not in the heap; read %ld ms, views %u MB", r->gen, (uint32_t)(DWORD_PTR)r->obj, r->w, r->h,
         (uint32_t)((unsigned long long)r->h * r->stride >> 20), (long)((Us() - t0) / 1000), g_viewBudget >> 20);
}

extern "C" uint32_t __cdecl HpDispatch(Frame* f) {
  const uint32_t t = Dispatch(f);
  f->target = t ? t : TARGET(0);  // 0: unknown site (logged); never happens with a site table hit
  return 0;
}

#ifndef HP_TEST
// Every patched call lands here: the frame holds the registers, eflags and a target slot; HpDispatch fills the slot and
// may change eax / ecx; the final ret jumps to the slot (EA's function with the caller's stack, or a ret N thunk).
extern "C" __declspec(naked) void HpStub() {
  __asm {
    push 0
    pushfd
    pushad
    sub esp, 128
    movdqu [esp], xmm0
    movdqu [esp + 16], xmm1
    movdqu [esp + 32], xmm2
    movdqu [esp + 48], xmm3
    movdqu [esp + 64], xmm4
    movdqu [esp + 80], xmm5
    movdqu [esp + 96], xmm6
    movdqu [esp + 112], xmm7
    lea eax, [esp + 128]
    push eax
    call HpDispatch
    add esp, 4
    movdqu xmm0, [esp]
    movdqu xmm1, [esp + 16]
    movdqu xmm2, [esp + 32]
    movdqu xmm3, [esp + 48]
    movdqu xmm4, [esp + 64]
    movdqu xmm5, [esp + 80]
    movdqu xmm6, [esp + 96]
    movdqu xmm7, [esp + 112]
    add esp, 128
    popad
    popfd
    ret
  }
}
extern "C" __declspec(naked) void HpRet0() { __asm ret }
extern "C" __declspec(naked) void HpRet8() { __asm ret 8 }
#endif

// ---- vtable slots ----
static SampleFn g_eaSample;  // kEaSample and kEaDtor, set at install
static DtorFn g_eaDtor;
// Slot 10 (0xC29C60): out = splat(float(sample(clamp(x), clamp(z)))). Ours for shapes on a paged map, EA's otherwise.
static void* __fastcall Sample(void* sh, void*, float* out, int32_t x, int32_t z) {
  if (g_pager) {
    InterlockedIncrement(&c_samples);
    AcquireSRWLockShared(&g_lk);
    const int j = ShapeFind(sh);
    Rec* r = j >= 0 ? &g_rec[g_shapes[j].rec] : NULL;
    const bool mine = r && r->used && r->gen == g_shapes[j].gen && (r->paged || r->dead);
    ReleaseSRWLockShared(&g_lk);
    if (mine) {
      const uint32_t w = F(sh, 0x98), h = F(sh, 0x9C);
      uint32_t xc = (uint32_t)x, zc = (uint32_t)z;
      if (xc >= w) xc = (uint32_t)(~x >> 31) & (w - 1);  // EA: negative -> 0, past the end -> w - 1
      if (zc >= h) zc = (uint32_t)(~z >> 31) & (h - 1);
      uint16_t v = 0;
      bool got = false;
      bool live = true;
      for (int pass = 0; pass < 2 && !got && live; pass++) {  // a band hit under the shared lock; a miss maps under the exclusive one
        if (pass) AcquireSRWLockExclusive(&g_lk); else AcquireSRWLockShared(&g_lk);
        live = r->used && !r->dead && r->S;
        if (live) {
          const uint32_t off = F(sh, 0x90) - (uint32_t)(DWORD_PTR)r->S, stride = F(sh, 0x94);
          const uint32_t row = off / stride + zc + kPad, col = off % stride / 2 + xc;
          int i = -1;
          if (!pass) {
            for (int k = 0; k < kMaxViews; k++) {
              const View& vw = g_views[k];
              if (vw.map && vw.r == r && vw.gen == r->gen && vw.start <= row && row < vw.start + vw.rows) { i = k; InterlockedIncrement(&c_hits); break; }
            }
          } else i = Band(r, row, row);
          if (i >= 0) { const View& vw = g_views[i]; v = *(const uint16_t*)(vw.row0 + (row - vw.start) * r->stride + col * 2); got = true; }
          else if (pass) live = false;
        }
        if (pass) ReleaseSRWLockExclusive(&g_lk); else ReleaseSRWLockShared(&g_lk);
      }
      if (!got) { InterlockedIncrement(&c_refused); LOGKEY(kKeyRefuse, "sampler: shape 0x%08X on a dropped or unmappable map: refused (0)", (uint32_t)(DWORD_PTR)sh); }
      const float f = (float)(int)v;
      out[0] = out[1] = out[2] = out[3] = f;
      return out;
    }
  }
#ifdef HP_TEST
  return g_hpEaSample(sh, NULL, out, x, z);
#else
  return g_eaSample(sh, NULL, out, x, z);
#endif
}
// Slot 0 (0xC29CC0): forget the shape, then EA's destructor; a parked map whose last shape this was goes after.
static void* __fastcall Dtor(void* sh, void*, uint32_t flags) {
  AcquireSRWLockExclusive(&g_lk);
  void* park = ShapeDel(sh);
  ReleaseSRWLockExclusive(&g_lk);
#ifdef HP_TEST
  void* ret = g_hpEaDtor(sh, NULL, flags);
#else
  void* ret = g_eaDtor(sh, NULL, flags);
#endif
  if (park) {
    InterlockedIncrement(&c_freedParked);
    if (InterlockedIncrement(&g_keys[kKeyPark]) <= 10) LogG("freed parked map 0x%08X: its last height-field shape went", (uint32_t)(DWORD_PTR)park);
    ((MapDtorFn)(DWORD_PTR)(*(uint32_t**)park)[0])(park, NULL, 1);  // the map's own destructor and delete, as 0xC29BC0 does
  }
  return ret;
}

// ---- for terrainpager.cpp (TP-3's copy build reads a paged map row by row) ----
bool AtlasHeightIsPaged(const void* src) {
  if (!g_pager) return false;
  AcquireSRWLockShared(&g_lk);
  const bool p = RecOfS(src) != NULL;
  ReleaseSRWLockShared(&g_lk);
  return p;
}
bool AtlasHeightRows(const void* src, uint32_t row, uint32_t rows, uint32_t rowBytes, BYTE* dst) {
  AcquireSRWLockShared(&g_lk);
  Rec* r = RecOfS(src);
  ReleaseSRWLockShared(&g_lk);
  if (!r) return false;
  for (uint32_t i = 0; i < rows;) {
    const uint32_t n = rows - i < kStep ? rows - i : kStep;
    const uint32_t b = BaseFor(r, (int)(row + i), (int)(row + i + n - 1));
    if (b == (uint32_t)(DWORD_PTR)r->S) return false;
    for (uint32_t k = 0; k < n; k++) memcpy(dst + (size_t)(i + k) * rowBytes, (const BYTE*)(DWORD_PTR)(b + (row + i + k) * r->stride), rowBytes);
    i += n;
  }
  return true;
}
// The whole map as one view (EA's own copy build when TP-3 does not take it). Kept until the next call or the map's free.
const void* AtlasHeightFullView(const void* src) {
  AcquireSRWLockExclusive(&g_lk);
  Rec* r = RecOfS(src);
  const void* p = NULL;
  if (r) {
    if (g_full) UnmapViewOfFile(g_full), g_full = NULL, g_fullRec = NULL;
    uint32_t bytes; BYTE* row0;
    g_full = MapRows(r, 0, r->secRows, &bytes, &row0, FILE_MAP_READ);
    if (!g_full) { for (View& v : g_views) if (v.map && !v.pins) Unmap(v); g_full = MapRows(r, 0, r->secRows, &bytes, &row0, FILE_MAP_READ); }
    if (g_full) g_fullRec = r, p = row0 + kPad * r->stride;
  }
  ReleaseSRWLockExclusive(&g_lk);
  return p;
}

static void Summary(const char* why) {
  Log("summary (%s): loads %ld, band hits %ld, misses %ld, map worst %ld us, view failures %ld, over budget %ld, samples %ld, refused %ld, saves %ld, copy sources %ld, faults %ld, bugs %ld",
      why, c_loads, c_hits, c_misses, c_mapUsMax, c_mapFail, c_overBudget, c_samples, c_refused, c_saves, c_copy, c_faults, c_bug);
  if (g_guard) LogG("summary (%s): parked %ld, freed after parking %ld, live shapes %ld (peak %ld)", why, c_parked, c_freedParked, c_shapesLive, c_shapesPeak);
}
void AtlasHeightPagerWorldQuit() {  // oop.cpp; EA's teardown frees the maps through the hooked sites
  if (g_pager || g_guard) Summary("world quit");
}

#ifndef HP_TEST
static LONG CALLBACK Veh(EXCEPTION_POINTERS* e) {
  if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || e->ExceptionRecord->NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
  const DWORD_PTR a = e->ExceptionRecord->ExceptionInformation[1];
  for (Rec& r : g_rec)
    if (r.used && r.S && a >= (DWORD_PTR)r.S && a < (DWORD_PTR)r.S + 0x10000) {
      InterlockedIncrement(&c_faults);
      LOGKEY(kKeyFault, "SENTINEL FAULT: a reader of map 0x%08X we do not serve, eip 0x%08X, address 0x%08X", (uint32_t)(DWORD_PTR)r.obj, (uint32_t)e->ContextRecord->Eip, (uint32_t)a);
      break;
    }
  return EXCEPTION_CONTINUE_SEARCH;
}

static bool Write(uint32_t at, const void* b, int n) {
  DWORD old;
  if (!VirtualProtect((void*)(DWORD_PTR)at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
  memcpy((void*)(DWORD_PTR)at, b, n);
  VirtualProtect((void*)(DWORD_PTR)at, n, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)at, n);
  return !memcmp((void*)(DWORD_PTR)at, b, n);
}
static bool CallTo(uint32_t at, uint32_t target) {
  const BYTE* p = (const BYTE*)(DWORD_PTR)at;
  return p[0] == 0xE8 && at + 5 + *(const int32_t*)(p + 1) == target;
}

// EA 1.69 gate (atlas_sites.h): every call site (e8 rel32 to its target), both vtable slots and the spacing numerator
extern "C" bool AtlasGateHeight() {
  AtlasGate g; AtlasGateBegin(&g, "height pager", kAtlasTagHeight);
  for (int i = 0; i < kSites; i++) {
    BYTE p[5] = {0xE8}; *(int32_t*)(p + 1) = (int32_t)(g_sites[i].target - (g_sites[i].at + 5));
    AtlasGateShape(&g, g_sites[i].at, 0, p, 5, "height pager call site");
  }
  const uint32_t ed = kEaDtor, es = kEaSample;
  AtlasGateShape(&g, kSlotDtor, 0, &ed, 4, "shape vtable destructor slot");
  AtlasGateShape(&g, kSlotSample, 0, &es, 4, "shape vtable sampler slot");
  AtlasGateSite(&g, kSpacingNum, "spacing numerator");
  return AtlasGateEnd(&g);
}
bool AtlasHeightPagerInstall(const char* ini) {
  if (AtlasEdition() == kAtlasEdEa169 && !AtlasGateHeight()) { g_pager = g_guard = 0; return false; }
  for (int i = 0; i < kSites; i++) g_at[i] = ATLAS_A(g_sites[i].at), g_target[i] = ATLAS_A(g_sites[i].target);
  g_spNum = (const float*)(DWORD_PTR)ATLAS_A(kSpacingNum);
  g_eaSample = (SampleFn)(DWORD_PTR)ATLAS_A(kEaSample), g_eaDtor = (DtorFn)(DWORD_PTR)ATLAS_A(kEaDtor);
  g_pager = (int)GetPrivateProfileIntA("Terrain", "HeightPager", 0, ini) == 1;
  g_guard = (int)GetPrivateProfileIntA("Terrain", "HeightShapeGuard", 0, ini) == 1;
  int mb = (int)GetPrivateProfileIntA("Terrain", "HeightViewMb", 24, ini);
  g_viewBudget = (uint32_t)(mb < 8 ? 8 : mb > 128 ? 128 : mb) << 20;
  mb = (int)GetPrivateProfileIntA("Terrain", "HeightMinMb", 32, ini);
  g_minBytes = (uint32_t)(mb < 1 ? 1 : mb > 1024 ? 1024 : mb) << 20;
  if (!g_pager && !g_guard) { Log("off ([Terrain] HeightPager=0, HeightShapeGuard=0)"); return false; }
  bool use[kSites];
  for (int i = 0; i < kSites; i++) {
    use[i] = (g_pager && g_sites[i].pager) || (g_guard && g_sites[i].guard);
    if (use[i] && !CallTo(g_at[i], g_target[i])) {
      Log("SKIP: the call at 0x%08X is not to 0x%08X (not Steam 1.67, or another mod patched it): nothing patched", g_sites[i].at, g_sites[i].target);
      g_pager = g_guard = 0;
      return false;
    }
  }
  const uint32_t* vt = (const uint32_t*)(DWORD_PTR)ATLAS_A(kSlotDtor);
  if (vt[0] != ATLAS_A(kEaDtor) || (g_pager && *(const uint32_t*)(DWORD_PTR)ATLAS_A(kSlotSample) != ATLAS_A(kEaSample))) {
    Log("SKIP: the height-field shape's vtable 0x%08X differs: nothing patched", kVtShape);
    g_pager = g_guard = 0;
    return false;
  }
  g_tlsPins = TlsAlloc(), g_tlsMap = TlsAlloc(), g_tlsFake = TlsAlloc();
  g_shapes = (decltype(g_shapes))VirtualAlloc(NULL, kShapeCap * sizeof *g_shapes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (g_tlsPins == TLS_OUT_OF_INDEXES || g_tlsMap == TLS_OUT_OF_INDEXES || g_tlsFake == TLS_OUT_OF_INDEXES || !g_shapes) {
    Log("SKIP: setup failed (error %lu): nothing patched", GetLastError());
    g_pager = g_guard = 0;
    return false;
  }
  AddVectoredExceptionHandler(0, Veh);
  // the destructor slot first (it only forgets), the call sites next, the sampler slot last
  const uint32_t dtor = (uint32_t)(DWORD_PTR)Dtor, samp = (uint32_t)(DWORD_PTR)Sample;
  int done = 0;
  bool ok = Write(ATLAS_A(kSlotDtor), &dtor, 4);
  for (int i = 0; ok && i < kSites; i++, done = i) {
    if (!use[i]) continue;
    BYTE p[5] = {0xE8};
    *(int32_t*)(p + 1) = (int32_t)((uint32_t)(DWORD_PTR)HpStub - (g_at[i] + 5));
    ok = Write(g_at[i], p, 5);
  }
  if (ok && g_pager) ok = Write(ATLAS_A(kSlotSample), &samp, 4);
  if (!ok) {
    for (int i = 0; i < done; i++)
      if (use[i]) { BYTE p[5] = {0xE8}; *(int32_t*)(p + 1) = (int32_t)(g_target[i] - (g_at[i] + 5)); Write(g_at[i], p, 5); }
    const uint32_t ed = ATLAS_A(kEaDtor), es = ATLAS_A(kEaSample);
    Write(ATLAS_A(kSlotDtor), &ed, 4), Write(ATLAS_A(kSlotSample), &es, 4);
    Log("SKIP: a write failed: every site restored");
    g_pager = g_guard = 0;
    return false;
  }
  if (g_pager) Log("on: 17 sites (getter 0xF1D820 at 8 sites, accessors 0xAA83D0 0xAA8410, loader 0xAA8640, free 0xAA87ED, saver 0xAA83BC, shapes 0xC29B80 0xC2A240, sampler slot 0x1076934, destructor slot 0x107690C), views %u MB, maps from %u MB, guard %s",
                   g_viewBudget >> 20, g_minBytes >> 20, g_guard ? "on" : "off");
  if (g_guard) LogG("on: map drop 0xC62C49, shapes 0xC29B80 0xC2A240, destructor slot 0x107690C, free 0xAA87ED (EA fix, docs/044 §9.6)");
  return true;
}
#endif
