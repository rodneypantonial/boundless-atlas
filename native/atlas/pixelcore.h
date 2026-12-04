// Pure part of the pixel grain (docs/066): 64 m pixels inside the 512 m squares.
//   PX-1 pixel table: lot -> centre pixel, pixel -> lots, built once per world load from the lot centres and the world
//        bounds read at that moment (no world-size constant).
// No EA types, no Windows calls: native/atlas/test-pixels checks it offline, and rings.cpp runs PxSelfCheck before any
// [Pixels] switch goes live. Every array is our own allocation (CRT heap of atlas.asi), never the Mono heap.
#pragma once
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef unsigned long long px_u64;
enum { kPxM = 64 };  // pixel edge in metres: a TS3 lot is at most 64 m on a side (docs/066 §1)

static inline int PxFloor(float m) { return (int)floorf(m / (float)kPxM); }

// ---- PX-1 pixel table ----
struct PxLot { px_u64 id; float x, z; };  // lot centre in metres
struct PxIdPix { px_u64 id; int pix; };
struct PxTable {
  int x0, z0, w, h;   // pixel of the min corner, grid size in pixels
  int* start;         // w * h + 1 offsets into ids: the lots of pixel p are ids[start[p] .. start[p + 1])
  px_u64* ids;        // lot ids grouped by pixel, ascending within a pixel
  PxIdPix* byId;      // lot -> centre pixel, sorted by id; pix -1 = centre outside the bounds
  int lots, inside, outside, skipped;  // skipped: id 0 or a duplicate id
};

static inline void PxFree(PxTable* t) { free(t->start); free(t->ids); free(t->byId); memset(t, 0, sizeof *t); }

// pixel index of a point, -1 outside the grid
static inline int PxPixelAt(const PxTable* t, float x, float z) {
  int px = PxFloor(x) - t->x0, pz = PxFloor(z) - t->z0;
  return px < 0 || pz < 0 || px >= t->w || pz >= t->h ? -1 : pz * t->w + px;
}

static inline int PxCmpId(const void* a, const void* b) {
  px_u64 x = ((const PxIdPix*)a)->id, y = ((const PxIdPix*)b)->id;
  return x < y ? -1 : x > y ? 1 : 0;
}
static inline int PxCmpPix(const void* a, const void* b) {
  const PxIdPix* x = (const PxIdPix*)a, * y = (const PxIdPix*)b;
  if (x->pix != y->pix) return x->pix < y->pix ? -1 : 1;
  return x->id < y->id ? -1 : x->id > y->id ? 1 : 0;
}

// Builds the table from the bounds (metres; max exclusive) and the lot centres. 0 = built; -1 bounds not usable,
// -2 out of memory. A lot whose centre lies outside the bounds (EA's houseboat strip past the far z edge, docs/057) is
// kept in byId with pix -1 and counted in outside.
static inline int PxBuild(PxTable* t, float minX, float minZ, float maxX, float maxZ, const PxLot* lots, int n) {
  PxFree(t);
  if (!(maxX > minX) || !(maxZ > minZ) || n < 0) return -1;
  t->x0 = PxFloor(minX); t->z0 = PxFloor(minZ);
  long long w = (long long)-PxFloor(-maxX) - t->x0, h = (long long)-PxFloor(-maxZ) - t->z0;
  if (w <= 0 || h <= 0 || w * h > (1 << 22)) return -1;  // guard against unreadable bounds (4M pixels, 131 km a side), not a size limit
  t->w = (int)w; t->h = (int)h;
  int cells = t->w * t->h, cap = n ? n : 1;
  t->start = (int*)calloc((size_t)cells + 1, sizeof(int));
  t->byId = (PxIdPix*)malloc((size_t)cap * sizeof(PxIdPix));
  t->ids = (px_u64*)malloc((size_t)cap * sizeof(px_u64));
  PxIdPix* tmp = (PxIdPix*)malloc((size_t)cap * sizeof(PxIdPix));
  if (!t->start || !t->byId || !t->ids || !tmp) { free(tmp); PxFree(t); return -2; }
  int m = 0;
  for (int i = 0; i < n; i++) {
    if (!lots[i].id) { t->skipped++; continue; }
    t->byId[m].id = lots[i].id; t->byId[m].pix = PxPixelAt(t, lots[i].x, lots[i].z); m++;
  }
  qsort(t->byId, (size_t)m, sizeof(PxIdPix), PxCmpId);
  int k = 0;
  for (int i = 0; i < m; i++) { if (k && t->byId[k - 1].id == t->byId[i].id) { t->skipped++; continue; } t->byId[k++] = t->byId[i]; }
  t->lots = k;
  memcpy(tmp, t->byId, (size_t)k * sizeof(PxIdPix));
  qsort(tmp, (size_t)k, sizeof(PxIdPix), PxCmpPix);  // outside (-1) first, then by pixel and id
  int o = 0;
  while (o < k && tmp[o].pix < 0) o++;
  t->outside = o; t->inside = k - o;
  for (int i = o; i < k; i++) { t->ids[i - o] = tmp[i].id; t->start[tmp[i].pix + 1]++; }
  for (int p = 0; p < cells; p++) t->start[p + 1] += t->start[p];
  free(tmp);
  return 0;
}

// centre pixel of a lot: -1 outside the bounds, -2 not in the table
static inline int PxLotPixel(const PxTable* t, px_u64 id) {
  int lo = 0, hi = t->lots;
  while (lo < hi) { int mid = (lo + hi) / 2; if (t->byId[mid].id < id) lo = mid + 1; else hi = mid; }
  return lo < t->lots && t->byId[lo].id == id ? t->byId[lo].pix : -2;
}

// the lots whose centre is in pixel p
static inline int PxLotsIn(const PxTable* t, int p, const px_u64** out) {
  if (p < 0 || p >= t->w * t->h) { *out = 0; return 0; }
  *out = t->ids + t->start[p];
  return t->start[p + 1] - t->start[p];
}

// pixels holding a lot, the most lots in one pixel, bytes held
static inline void PxStats(const PxTable* t, int* busy, int* most, long long* bytes) {
  *busy = *most = 0;
  for (int p = 0; p < t->w * t->h; p++) { int c = t->start[p + 1] - t->start[p]; if (c) (*busy)++; if (c > *most) *most = c; }
  *bytes = ((long long)t->w * t->h + 1) * (long long)sizeof(int) + (long long)t->lots * (long long)(sizeof(px_u64) + sizeof(PxIdPix));
}

// ---- PX-2 ring evaluator ----
// Ring distance d = Chebyshev distance in pixels to the nearest viewer pixel. Viewer points are docs/029's: camera
// target, every active-household Sim, the selected Sim, every unknown-scope Sim, so their own pixels are always R0.
// Tiers (docs/066 §3): R0 Live d <= r0, R1 Parked d <= r1, R2 Desc d <= r2, R3 past r2 (r2 0 = no R3: one EA world is
// one window until the docs/049 windows set it).
struct PxRingCfg { int r0, r1, r2; };
static inline int PxTierOf(const PxRingCfg* c, int d) { return d <= c->r0 ? 0 : d <= c->r1 ? 1 : (!c->r2 || d <= c->r2) ? 2 : 3; }
// one pixel of hysteresis (docs/049 §4.4: drop past R + 64 m): a tier steps up at once and steps down only when the
// distance is past the tier's edge by more than one pixel; cur -1 = not evaluated yet
static inline int PxTierStep(const PxRingCfg* c, int cur, int d) {
  int up = PxTierOf(c, d);
  if (cur < 0 || up <= cur) return up;
  int down = PxTierOf(c, d - 1);
  return down > cur ? down : cur;
}

struct PxRings {
  signed char* tier;   // per pixel, -1 = not evaluated
  signed char* prev;   // the tier before the last change
  int* changedAt;      // update number of the last change
  int cells, updates, changes, flaps, count[4];  // flaps: A -> B -> A on two updates in a row
};
static inline void PxRingsFree(PxRings* r) { free(r->tier); free(r->prev); free(r->changedAt); memset(r, 0, sizeof *r); }

// One update (every 30 sim ticks, with the pager). vx / vz = viewer pixels (PxFloor of metres). No viewer: nothing
// changes (no household, nothing to rate). overflow (more viewers than the caller holds): every pixel R0, never a
// demotion on a partial set. Returns the tier changes of this update, -1 without a table or memory.
// shortcut: pixels x viewers per update (4,096 x 64 at 4096 m); a two-pass distance transform if 8192 m shows in the tick.
static inline int PxRingsUpdate(PxRings* r, const PxTable* t, const PxRingCfg* c, const int* vx, const int* vz, int nv, int overflow) {
  int cells = t->w * t->h;
  if (!t->start || cells <= 0) return -1;
  if (r->cells != cells) {
    PxRingsFree(r);
    r->tier = (signed char*)malloc((size_t)cells); r->prev = (signed char*)malloc((size_t)cells); r->changedAt = (int*)malloc((size_t)cells * sizeof(int));
    if (!r->tier || !r->prev || !r->changedAt) { PxRingsFree(r); return -1; }
    memset(r->tier, -1, (size_t)cells); memset(r->prev, -1, (size_t)cells);
    for (int p = 0; p < cells; p++) r->changedAt[p] = -2;
    r->cells = cells;
  }
  if (!nv && !overflow) return 0;
  int n = 0;
  r->count[0] = r->count[1] = r->count[2] = r->count[3] = 0;
  for (int p = 0; p < cells; p++) {
    int px = t->x0 + p % t->w, pz = t->z0 + p / t->w, d = 0x7FFFFFFF;
    if (overflow) d = 0;
    else for (int i = 0; i < nv; i++) { int dx = abs(px - vx[i]), dz = abs(pz - vz[i]), e = dx > dz ? dx : dz; if (e < d) d = e; }
    int cur = r->tier[p], nt = PxTierStep(c, cur, d);
    if (nt != cur) {
      if (cur >= 0) {
        n++;
        if (r->changedAt[p] == r->updates - 1 && r->prev[p] == nt) r->flaps++;
      }
      r->prev[p] = (signed char)cur; r->tier[p] = (signed char)nt; r->changedAt[p] = r->updates;
    }
    r->count[nt]++;
  }
  r->updates++; r->changes += n;
  return n;
}

// This update's ring viewers: the standing viewer pixels, then where household-scope Sims are going (route ends and
// routes held at the window edge, docs/066 §3). Only the ring evaluator takes the second part: "seen" (PX-4) and the
// fill's TTV-0 head (PX-3) stay with the first. Returns the count.
static inline int PxViewJoin(int* ox, int* oz, const int* vx, const int* vz, int nv, const int* gx, const int* gz, int ng) {
  for (int i = 0; i < nv; i++) { ox[i] = vx[i]; oz[i] = vz[i]; }
  for (int i = 0; i < ng; i++) { ox[nv + i] = gx[i]; oz[nv + i] = gz[i]; }
  return nv + ng;
}

// PX-5 Live test, lot based (docs/066 §3): R0 is a Chebyshev square (up to ~630 m across its diagonal at R0 6) and born
// loads a lot by distance (FarM, 250 m), so an R0 pixel is not "loaded". A far Sim in R0 is Live only when neither the
// lot it stands on nor the lot its route ends on is a born lot still empty (id 0 = no lot); else it stays Parked until
// the page-in. Household, selected and unknown-scope Sims never take this test: they are always Live.
typedef int (*PxPending)(px_u64 id, void* ctx);
static inline int PxSimTier(int tier, px_u64 lot, px_u64 dest, PxPending pending, void* ctx) {
  return tier == 0 && ((lot && pending(lot, ctx)) || (dest && pending(dest, ctx))) ? 1 : tier;
}

// A window shift (docs/022 window mode, docs/049) moves every position by whole cells: a table built before it, its
// tiers, seen marks and a running fill are of the old frame and are dropped until the script half feeds the lots again.
struct PxFrame { int sx, sz, have; };  // the window shift (metres) the table was built at
static inline int PxFrameStale(const PxFrame* f, int sx, int sz) { return f->have && (f->sx != sx || f->sz != sz); }

// ---- rings of pixels around a centre (PX-4 marker order, PX-3 fill order) ----
// ring r is the square of Chebyshev distance r: 1 pixel for r 0, else 8 r; i-th pixel: top row, bottom row, left
// column, right column, each in ascending order
static inline int PxRingLen(int r) { return r ? 8 * r : 1; }
static inline void PxRingAt(int r, int i, int* dx, int* dz) {
  if (!r) { *dx = *dz = 0; return; }
  int side = 2 * r + 1;
  if (i < side) { *dx = -r + i; *dz = -r; return; }
  i -= side;
  if (i < side) { *dx = -r + i; *dz = r; return; }
  i -= side;
  if (i < 2 * r - 1) { *dx = -r; *dz = -r + 1 + i; return; }
  i -= 2 * r - 1; *dx = r; *dz = -r + 1 + i;
}
// the ring past which no grid pixel lies, seen from pixel (cx, cz)
static inline int PxRingMax(const PxTable* t, int cx, int cz) {
  int a = cx - t->x0, b = t->x0 + t->w - 1 - cx, c = cz - t->z0, d = t->z0 + t->h - 1 - cz, m = a;
  if (b > m) m = b; if (c > m) m = c; if (d > m) m = d;
  return m < 0 ? 0 : m;
}

// ---- PX-4 map view hold and the "not seen" marker ----
// While the map view is open nothing new loads and nothing demotes (docs/066 §2.1): camera and speculative page-ins,
// the fill (PX-3) and demotions wait. Work a household, selected or unknown-scope Sim needs always runs (household
// rule). A held ask takes nothing from its queue, so queued work runs in its order after the hold.
enum { kPxWorkSim, kPxWorkCamera, kPxWorkSpeculative, kPxWorkFill, kPxWorkDemote, kPxWorkKinds };
struct PxHold { int on, holds, held[kPxWorkKinds]; };
static inline void PxHoldSet(PxHold* h, int on) { if (on && !h->on) { h->holds++; memset(h->held, 0, sizeof h->held); } h->on = on ? 1 : 0; }
// 1 = start it now, 0 = held (counted); an unknown kind is never held (the switch-off behaviour)
static inline int PxHoldAsk(PxHold* h, int kind) {
  if (!h->on || kind <= kPxWorkSim || kind >= kPxWorkKinds) return 1;
  h->held[kind]++;
  return 0;
}

// "seen" = within r pixels of a viewer pixel in live mode this session (loaded live, docs/066 §2.1)
static inline void PxSeenMark(unsigned char* seen, const PxTable* t, const int* vx, const int* vz, int nv, int r) {
  for (int i = 0; i < nv; i++)
    for (int z = vz[i] - r; z <= vz[i] + r; z++) for (int x = vx[i] - r; x <= vx[i] + r; x++) {
      int px = x - t->x0, pz = z - t->z0;
      if (px >= 0 && pz >= 0 && px < t->w && pz < t->h) seen[pz * t->w + px] = 1;
    }
}
// up to max pixels that hold a lot and were never seen, nearest the pixel (cx, cz) first (ring order); returns the count
static inline int PxUnseen(const PxTable* t, const unsigned char* seen, int cx, int cz, int* out, int max) {
  int n = 0, rmax = PxRingMax(t, cx, cz);
  for (int r = 0; r <= rmax && n < max; r++)
    for (int i = 0; i < PxRingLen(r) && n < max; i++) {
      int dx, dz; PxRingAt(r, i, &dx, &dz);
      int px = cx + dx - t->x0, pz = cz + dz - t->z0;
      if (px < 0 || pz < 0 || px >= t->w || pz >= t->h) continue;
      int p = pz * t->w + px;
      if (!seen[p] && t->start[p + 1] > t->start[p]) out[n++] = p;
    }
  return n;
}

// ---- PX-3 progressive fill and receding fog (map view -> live, docs/066 §2.2) ----
// The fill's reach in rings: born's own reach (FarM) plus one pixel, so the fill only reorders what born would load
// anyway; fillM > 0 can only shorten it (a wider reach waits for the 512 m square budget, docs/066 G-066-7).
static inline int PxFillReach(int fillM, int farM) { int m = farM + kPxM; if (fillM > 0 && fillM < m) m = fillM; return m / kPxM; }
// ids without those in skip (born lots backed off after a failed page-in: born would not load them now); returns the count
static inline int PxDropIds(px_u64* ids, int n, const px_u64* skip, int ns) {
  int k = 0;
  for (int i = 0; i < n; i++) { int hit = 0; for (int j = 0; j < ns; j++) hit |= ids[i] == skip[j]; if (!hit) ids[k++] = ids[i]; }
  return k;
}
// pend[p] = lots of pixel p still to load (born lots not paged in yet), capped at 255
static inline void PxPendMap(const PxTable* t, unsigned char* pend, const px_u64* ids, int n) {
  memset(pend, 0, (size_t)t->w * t->h);
  for (int i = 0; i < n; i++) { int p = PxLotPixel(t, ids[i]); if (p >= 0 && pend[p] < 255) pend[p]++; }
}
// The fill order: the TTV-0 set first (the camera pixel, then each household-viewer pixel, docs/050), then the rings
// out from the camera pixel up to `rings`, nearest first (ring order). Pixels off the grid are left out. Returns the count.
static inline int PxFillOrder(const PxTable* t, int cx, int cz, const int* hx, const int* hz, int nh, int rings, int* out, int cap) {
  int n = 0, head;
  for (int i = -1; i < nh; i++) {
    int x = (i < 0 ? cx : hx[i]) - t->x0, z = (i < 0 ? cz : hz[i]) - t->z0, dup = 0;
    if (x < 0 || z < 0 || x >= t->w || z >= t->h) continue;
    for (int k = 0; k < n; k++) dup |= out[k] == z * t->w + x;
    if (!dup && n < cap) out[n++] = z * t->w + x;
  }
  head = n;
  for (int r = 0; r <= rings; r++)
    for (int i = 0; i < PxRingLen(r); i++) {
      int dx, dz; PxRingAt(r, i, &dx, &dz);
      int x = cx + dx - t->x0, z = cz + dz - t->z0, dup = 0;
      if (x < 0 || z < 0 || x >= t->w || z >= t->h) continue;
      for (int k = 0; k < head; k++) dup |= out[k] == z * t->w + x;
      if (!dup && n < cap) out[n++] = z * t->w + x;
    }
  return n;
}
// complete rings around the eye pixel (EA measures the fog from the camera position, not from its target): k = rings
// 0 .. k - 1 around (ex, ez) hold no pending lot of the reach, the pixels within `rings` of the camera target (cx, cz);
// a pending lot past the reach does not count (born would not load it now). rings + 1 = all in; else at most rings.
static inline int PxLoadedRings(const PxTable* t, const unsigned char* pend, int cx, int cz, int ex, int ez, int rings) {
  int off = abs(ex - cx) > abs(ez - cz) ? abs(ex - cx) : abs(ez - cz);
  for (int r = 0; r <= rings + off; r++)
    for (int i = 0; i < PxRingLen(r); i++) {
      int dx, dz; PxRingAt(r, i, &dx, &dz);
      int x = ex + dx, z = ez + dz;
      if (abs(x - cx) > rings || abs(z - cz) > rings) continue;
      x -= t->x0; z -= t->z0;
      if (x >= 0 && z >= 0 && x < t->w && z < t->h && pend[z * t->w + x]) return r < rings ? r : rings;
    }
  return rings + 1;
}
// fog end the loaded radius allows: complete rings x 64 m (at least one pixel, so EA's -1 / (end - start) stays
// finite), at most the docs/029 end; the docs/029 end once every ring is in. Floor: never nearer than the docs/029
// start unless the camera target's own pixel is pending (camPend), so a ring still loading does not fog the view.
static inline float PxFogTarget(int loaded, int rings, int camPend, float defStart, float defEnd) {
  if (loaded > rings) return defEnd;
  float m = (float)(loaded > 0 ? loaded : 1) * kPxM;
  if (!camPend && m < defStart) m = defStart;
  return m < defEnd ? m : defEnd;
}
// inward at once (an unloaded ring is never shown), outward at most step metres per update (G-066-2)
static inline float PxFogStep(float cur, float target, float step) { return target <= cur ? target : cur + step < target ? cur + step : target; }

struct PxFill {
  int on, rings, loaded, camPend, updates, n, cap;
  int* order;                       // this update's fill order (pixels)
  float defStart, defEnd, step;     // the docs/029 fog pair and the outward rate limit
  float fogStart, fogEnd;           // fogEnd < 0: not set yet, the first update takes the target at once
};
static inline void PxFillFree(PxFill* f) { free(f->order); memset(f, 0, sizeof *f); }
static inline void PxFillStart(PxFill* f, int rings, float defStart, float defEnd, float step) {
  f->on = 1; f->rings = rings; f->loaded = 0; f->updates = 0; f->n = 0;
  f->defStart = defStart; f->defEnd = defEnd; f->step = step; f->fogStart = defStart; f->fogEnd = -1;
}
// One update (every 30 sim ticks with the viewer points). Returns 1 while the fill runs, 0 once it is over: every ring
// in and the fog end back at the docs/029 end (or no memory for the order: the fog goes back at once).
// (cx, cz) = the camera target's pixel (the order and the reach), (ex, ez) = the camera position's pixel (the fog).
static inline int PxFillUpdate(PxFill* f, const PxTable* t, const unsigned char* pend, int cx, int cz, int ex, int ez, const int* hx, const int* hz, int nh) {
  if (!f->on) return 0;
  int need = (2 * f->rings + 1) * (2 * f->rings + 1) + nh + 1;
  if (need > f->cap) {
    int* o = (int*)realloc(f->order, (size_t)need * sizeof(int));
    if (!o) { f->on = 0; f->fogStart = f->defStart; f->fogEnd = f->defEnd; return 0; }
    f->order = o; f->cap = need;
  }
  f->n = PxFillOrder(t, cx, cz, hx, hz, nh, f->rings, f->order, f->cap);
  f->loaded = PxLoadedRings(t, pend, cx, cz, ex, ez, f->rings);
  int cp = cx - t->x0 < 0 || cz - t->z0 < 0 || cx - t->x0 >= t->w || cz - t->z0 >= t->h ? -1 : (cz - t->z0) * t->w + cx - t->x0;
  f->camPend = cp >= 0 && pend[cp];
  float target = PxFogTarget(f->loaded, f->rings, f->camPend, f->defStart, f->defEnd);
  f->fogEnd = f->fogEnd < 0 ? target : PxFogStep(f->fogEnd, target, f->step);
  float gap = f->defEnd - f->defStart;
  f->fogStart = f->fogEnd - gap > 0 ? f->fogEnd - gap : 0;
  f->updates++;
  if (f->loaded > f->rings && f->fogEnd >= f->defEnd) f->on = 0;
  return f->on;
}
// the nth lot still to load in fill order; pending(id) is the fresh answer (pend may be one update old)
struct PxIdList { const px_u64* ids; int n; };
static inline int PxInList(px_u64 id, void* ctx) { const PxIdList* l = (const PxIdList*)ctx; for (int i = 0; i < l->n; i++) if (l->ids[i] == id) return 1; return 0; }
static inline px_u64 PxFillNext(const PxFill* f, const PxTable* t, const unsigned char* pend, int nth, PxPending pending, void* ctx) {
  for (int i = 0; i < f->n; i++) {
    int p = f->order[i];
    if (!pend[p]) continue;
    const px_u64* ids; int c = PxLotsIn(t, p, &ids);
    for (int k = 0; k < c; k++) if (pending(ids[k], ctx) && nth-- == 0) return ids[k];
  }
  return 0;
}

// lots Born may page in for the fill this second: none while the map view hold is on or the game is paused (the fill is
// speculative work: no sim-state work in a pause, as the docs/050 queue)
static inline int PxFillLotsNow(const PxFill* f, const PxHold* h, int paused, int lots) { return f->on && !h->on && !paused ? lots : 0; }

// ---- self-check on synthetic input (shared by test-pixels and the boot check in rings.cpp) ----
typedef void (*PxChk)(bool ok, const char* what);
static inline void PxSelfCheck(PxChk chk) {
  PxTable t; memset(&t, 0, sizeof t);
  // a 256 x 192 m world from (-64, 0): 4 x 3 pixels, pixel x index -1 .. 2
  PxLot lots[] = { { 11, -64.0f, 0.0f }, { 12, -0.5f, 10.0f }, { 13, 0.0f, 0.0f }, { 14, 63.9f, 63.9f }, { 15, 64.0f, 64.0f },
                   { 16, 191.0f, 191.0f }, { 17, 50.0f, 300.0f }, { 13, 1.0f, 1.0f }, { 0, 5.0f, 5.0f }, { 18, 10.0f, 5.0f } };
  int n = (int)(sizeof lots / sizeof lots[0]);
  chk(PxBuild(&t, -64.0f, 0.0f, 192.0f, 192.0f, lots, n) == 0 && t.w == 4 && t.h == 3 && t.x0 == -1 && t.z0 == 0, "PX-1 grid from the bounds (floor / ceil to 64 m)");
  chk(t.lots == 8 && t.skipped == 2, "PX-1 id 0 and a duplicate id skipped");
  chk(t.outside == 1 && t.inside == 7 && PxLotPixel(&t, 17) == -1, "PX-1 centre past the bounds kept as outside");
  chk(PxLotPixel(&t, 11) == 0 && PxLotPixel(&t, 12) == 0 && PxLotPixel(&t, 13) == 1 && PxLotPixel(&t, 14) == 1, "PX-1 lot -> centre pixel (floor, negative side)");
  chk(PxLotPixel(&t, 15) == 1 * 4 + 2 && PxLotPixel(&t, 16) == 2 * 4 + 3 && PxLotPixel(&t, 99) == -2, "PX-1 pixel edges and an unknown lot");
  const px_u64* ids = 0;
  int c = PxLotsIn(&t, 1, &ids);
  chk(c == 3 && ids[0] == 13 && ids[1] == 14 && ids[2] == 18, "PX-1 pixel -> lots, ascending ids");
  int sum = 0; for (int p = 0; p < t.w * t.h; p++) sum += PxLotsIn(&t, p, &ids);
  chk(sum == t.inside && PxLotsIn(&t, -1, &ids) == 0 && PxLotsIn(&t, 12, &ids) == 0, "PX-1 pixel lists cover every inside lot once");
  int busy, most; long long bytes;
  PxStats(&t, &busy, &most, &bytes);
  chk(busy == 4 && most == 3 && bytes > 0, "PX-1 stats");
  chk(PxBuild(&t, 0, 0, 0, 100, lots, n) == -1 && !t.start, "PX-1 empty bounds refused");
  chk(PxBuild(&t, 0, 0, 64, 64, lots, 0) == 0 && t.w == 1 && t.lots == 0 && t.inside == 0, "PX-1 no lots");
  // PX-2 on a 20 x 3 pixel strip
  PxRingCfg rc = { 6, 9, 0 }, rc3 = { 6, 9, 20 };
  chk(PxTierOf(&rc, 6) == 0 && PxTierOf(&rc, 7) == 1 && PxTierOf(&rc, 9) == 1 && PxTierOf(&rc, 10) == 2 && PxTierOf(&rc, 100000) == 2 && PxTierOf(&rc3, 20) == 2 && PxTierOf(&rc3, 21) == 3,
      "PX-2 tiers R0 0-6, R1 7-9, R2, R3 only past r2");
  chk(PxTierStep(&rc, -1, 7) == 1 && PxTierStep(&rc, 0, 7) == 0 && PxTierStep(&rc, 0, 8) == 1 && PxTierStep(&rc, 1, 6) == 0, "PX-2 one pixel of hysteresis at the R0 edge");
  chk(PxTierStep(&rc, 1, 10) == 1 && PxTierStep(&rc, 1, 11) == 2 && PxTierStep(&rc3, 0, 30) == 3 && PxTierStep(&rc3, 3, 0) == 0, "PX-2 hysteresis at the R1 edge, jumps both ways");
  PxRings r; memset(&r, 0, sizeof r);
  PxBuild(&t, 0, 0, 1280, 192, lots, 0);
  int vx[2] = { 0, 0 }, vz[2] = { 1, 1 };
  chk(PxRingsUpdate(&r, &t, &rc, vx, vz, 0, 0) == 0 && r.tier[0] == -1, "PX-2 no viewer: nothing rated");
  chk(PxRingsUpdate(&r, &t, &rc, vx, vz, 1, 0) == 0 && r.tier[20] == 0 && r.tier[6] == 0 && r.tier[7] == 1 && r.tier[10] == 2 && r.count[0] == 21 && r.count[1] == 9 && r.count[2] == 30,
      "PX-2 first rating: Chebyshev rings from the viewer");
  int ch = 0;
  for (int k = 0; k < 10; k++) { vx[0] = k & 1 ? 0 : 1; ch += PxRingsUpdate(&r, &t, &rc, vx, vz, 1, 0); }
  chk(ch == 6 && r.flaps == 0 && r.tier[7] == 0 && r.tier[10] == 1, "PX-2 a viewer oscillating across one pixel edge: one change per edge pixel, no flap");
  vx[0] = 19; PxRingsUpdate(&r, &t, &rc, vx, vz, 1, 0); vx[0] = 0; PxRingsUpdate(&r, &t, &rc, vx, vz, 1, 0);
  chk(r.flaps > 0 && r.tier[0] == 0, "PX-2 a jump and back counts as flaps");
  vx[0] = 5; vx[1] = 15; vz[1] = 2;
  PxRingsUpdate(&r, &t, &rc, vx, vz, 2, 0);
  chk(r.tier[20 + 5] == 0 && r.tier[40 + 15] == 0, "PX-2 every viewer's own pixel (household, selected, unknown scope) is R0");
  chk(PxRingsUpdate(&r, &t, &rc, vx, vz, 2, 1) >= 0 && r.count[0] == 60, "PX-2 viewer list overflow: every pixel R0");
  PxRingsFree(&r);
  // a household Sim in pixel (0, 1) routing to pixel (19, 1): the route end is a ring viewer before the Sim arrives
  int sx[1] = { 0 }, sz[1] = { 1 }, gx[1] = { 19 }, gz[1] = { 1 }, jx[2], jz[2];
  unsigned char seenDest[60] = { 0 };
  PxRingsUpdate(&r, &t, &rc, sx, sz, 1, 0);
  bool farBefore = r.tier[20 + 19] == 2;
  int nj = PxViewJoin(jx, jz, sx, sz, 1, gx, gz, 1);
  PxRingsUpdate(&r, &t, &rc, jx, jz, nj, 0);
  PxSeenMark(seenDest, &t, sx, sz, 1, rc.r0);
  chk(farBefore && nj == 2 && r.tier[20 + 19] == 0 && r.tier[20 + 13] == 0 && r.tier[20 + 12] == 1 && r.tier[20] == 0 && seenDest[20] && !seenDest[20 + 19],
      "PX-2 a household route destination is a ring viewer: R0 there before the Sim arrives; not marked seen");
  PxRingsFree(&r);
  // a window shift of -2048 m in x: the table is stale, the rebuild puts the lot in its shifted pixel, the tiers start again
  PxLot wl[] = { { 1, 2100, 10 } };
  PxFrame fr = { 0, 0, 1 }, fr0 = { 0, 0, 0 };
  PxBuild(&t, 0, 0, 4096, 192, wl, 1);
  PxRingsUpdate(&r, &t, &rc, sx, sz, 1, 0);
  bool before = PxLotPixel(&t, 1) == 32 && !PxFrameStale(&fr, 0, 0) && PxFrameStale(&fr, -2048, 0) && PxFrameStale(&fr, 0, 2048) && !PxFrameStale(&fr0, -2048, 0);
  wl[0].x -= 2048; PxBuild(&t, 0, 0, 4096, 192, wl, 1); PxRingsFree(&r);
  chk(before && PxLotPixel(&t, 1) == 0 && PxRingsUpdate(&r, &t, &rc, sx, sz, 1, 0) == 0 && r.flaps == 0 && r.tier[64] == 0,
      "PX-1 a window shift makes the table stale; rebuilt, the lot is in its shifted pixel and the tiers are rated afresh");
  PxRingsFree(&r);
  PxBuild(&t, 0, 0, 1280, 192, lots, 0);
  // rings of pixels
  bool ringOk = PxRingLen(0) == 1 && PxRingLen(3) == 24;
  for (int rr = 0; rr <= 3; rr++) {
    int seenRing[7][7] = { { 0 } };
    for (int i = 0; i < PxRingLen(rr); i++) {
      int dx, dz; PxRingAt(rr, i, &dx, &dz);
      int e = abs(dx) > abs(dz) ? abs(dx) : abs(dz);
      if (e != rr || seenRing[dz + 3][dx + 3]++) ringOk = false;
    }
  }
  chk(ringOk && PxRingMax(&t, 0, 1) == 19 && PxRingMax(&t, 10, 1) == 10, "PX-4/3 ring r lists its 8 r pixels once, all at distance r");
  // PX-4 hold: nothing but Sim-required work while on; a held ask takes nothing, so the queue resumes in order
  PxHold hold; memset(&hold, 0, sizeof hold);
  bool allOff = true;
  for (int k = 0; k < kPxWorkKinds; k++) allOff = allOff && PxHoldAsk(&hold, k);
  chk(allOff && hold.holds == 0, "PX-4 hold off: every kind runs");
  PxHoldSet(&hold, 1);
  chk(PxHoldAsk(&hold, kPxWorkSim) && !PxHoldAsk(&hold, kPxWorkCamera) && !PxHoldAsk(&hold, kPxWorkSpeculative) && !PxHoldAsk(&hold, kPxWorkFill) && !PxHoldAsk(&hold, kPxWorkDemote) && PxHoldAsk(&hold, 99),
      "PX-4 hold on: no page-in, fill or demotion; household-scope work and an unknown kind run");
  int queue[5] = { kPxWorkFill, kPxWorkCamera, kPxWorkSim, kPxWorkSpeculative, kPxWorkDemote }, qn = 5, ran[5], rn = 0;
  for (int pass = 0; pass < 2; pass++) {  // a scheduler that takes the first runnable item each step
    if (pass) PxHoldSet(&hold, 0);
    for (bool took = true; took && qn;) {
      took = false;
      for (int i = 0; i < qn; i++) if (PxHoldAsk(&hold, queue[i])) { ran[rn++] = queue[i]; for (int j = i; j + 1 < qn; j++) queue[j] = queue[j + 1]; qn--; took = true; break; }
    }
    if (!pass) chk(rn == 1 && ran[0] == kPxWorkSim && qn == 4 && queue[0] == kPxWorkFill && queue[3] == kPxWorkDemote, "PX-4 during the hold only the Sim's work ran; the rest still queued in order");
  }
  chk(rn == 5 && ran[1] == kPxWorkFill && ran[2] == kPxWorkCamera && ran[3] == kPxWorkSpeculative && ran[4] == kPxWorkDemote && hold.holds == 1 && hold.held[kPxWorkFill] >= 1,
      "PX-4 after the hold the queued work resumes in its order");
  // PX-4 "not seen" marker on a 10 x 10 pixel world with lots in pixels 0, 5, 55, 99
  PxLot ml[] = { { 1, 10, 10 }, { 2, 330, 10 }, { 3, 330, 330 }, { 4, 630, 630 } };
  PxBuild(&t, 0, 0, 640, 640, ml, 4);
  unsigned char seen[100] = { 0 };
  int vxs[1] = { 0 }, vzs[1] = { 0 }, un[8];
  PxSeenMark(seen, &t, vxs, vzs, 1, 2);
  chk(seen[0] && seen[2 * 10 + 2] && !seen[3] && !seen[30], "PX-4 seen: the square of r pixels around a viewer");
  int nu = PxUnseen(&t, seen, 5, 5, un, 8);
  chk(nu == 3 && un[0] == 55 && (un[1] == 5 || un[1] == 99) && PxUnseen(&t, seen, 5, 5, un, 1) == 1, "PX-4 unseen pixels with lots, nearest the camera first, capped");
  // PX-3 on an 11 x 11 pixel world, camera pixel (5, 5) = 60, a household Sim in pixel (0, 0); lots 21 ring 0, 22 ring 2,
  // 23 ring 3, 24 the household pixel (ring 5), 25 ring 5
  PxLot fl[] = { { 21, 330, 330 }, { 22, 453, 325 }, { 23, 325, 517 }, { 24, 5, 5 }, { 25, 645, 645 } };
  PxBuild(&t, 0, 0, 704, 704, fl, 5);
  unsigned char pend[121];
  px_u64 live[5] = { 21, 22, 23, 24, 25 };
  PxIdList L = { live, 5 };
  PxPendMap(&t, pend, live, 5);
  chk(pend[60] == 1 && pend[0] == 1 && pend[1] == 0 && pend[5 * 11 + 7] == 1, "PX-3 pending lots per pixel");
  int ord[128], hx[1] = { 0 }, hz[1] = { 0 };
  int no = PxFillOrder(&t, 5, 5, hx, hz, 1, 3, ord, 128);
  bool mono = no > 2;
  for (int i = 3; i < no; i++) {
    int a = ord[i - 1], b = ord[i], da = abs(a % 11 - 5) > abs(a / 11 - 5) ? abs(a % 11 - 5) : abs(a / 11 - 5), db = abs(b % 11 - 5) > abs(b / 11 - 5) ? abs(b % 11 - 5) : abs(b / 11 - 5);
    if (da > db) mono = false;
  }
  chk(no == 50 && ord[0] == 60 && ord[1] == 0 && mono, "PX-3 order: camera pixel, household pixel (TTV-0), then rings out, nearest first");
  chk(PxLoadedRings(&t, pend, 5, 5, 5, 5, 3) == 0, "PX-3 camera pixel pending: no ring complete");
  chk(PxFogTarget(0, 32, 1, 1536, 2048) == 64 && PxFogTarget(2, 32, 1, 1536, 2048) == 128 && PxFogTarget(33, 32, 0, 1536, 2048) == 2048 && PxFogTarget(40, 50, 1, 1536, 2048) == 2048,
      "PX-3 fog target, camera pixel pending: the loaded radius (one pixel at least), the docs/029 end at most and once every ring is in");
  chk(PxFogTarget(0, 4, 0, 1536, 2048) == 1536 && PxFogTarget(2, 4, 0, 1536, 2048) == 1536 && PxFogTarget(30, 32, 0, 1536, 2048) == 1920 && PxFogTarget(5, 4, 0, 1536, 2048) == 2048,
      "PX-3 fog floor: never nearer than the docs/029 start unless the camera pixel itself is pending");
  chk(PxFillReach(0, 250) == 4 && PxFillReach(2048, 250) == 4 && PxFillReach(128, 250) == 2 && PxFillReach(0, 150) == 3 && PxFillReach(0, 448) == 8,
      "PX-3 reach: born's FarM plus one pixel, not the fog end; FillM only shortens it");
  // lot 22 backed off: not pending for the fog and never handed out
  px_u64 some[5] = { 21, 22, 23, 24, 25 }, back[1] = { 22 };
  int ns = PxDropIds(some, 5, back, 1);
  PxIdList S = { some, ns };
  unsigned char pb[121];
  PxPendMap(&t, pb, some + 1, ns - 1);  // lot 21 (the camera pixel) loaded too
  PxFill fb; memset(&fb, 0, sizeof fb);
  PxFillStart(&fb, 3, 192, 256, 64);
  PxFillUpdate(&fb, &t, pb, 5, 5, 5, 5, hx, hz, 1);
  chk(ns == 4 && some[1] == 23 && pb[5 * 11 + 7] == 0 && PxLoadedRings(&t, pb, 5, 5, 5, 5, 3) == 3 && PxLoadedRings(&t, pend, 5, 5, 5, 5, 3) == 0
      && PxFillNext(&fb, &t, pb, 0, PxInList, &S) == 24 && PxFillNext(&fb, &t, pb, 1, PxInList, &S) == 23 && PxFillNext(&fb, &t, pb, 2, PxInList, &S) == 0,
      "PX-3 pending = what born would load now: a backed-off lot and a lot past the reach neither hold the fog nor load");
  PxFillFree(&fb);
  // the fog is measured from the eye: target pixel (5, 5), eye 3 pixels behind it at (5, 8)
  unsigned char pe[121];
  px_u64 one[1] = { 22 }, cam1[1] = { 21 }, far1[1] = { 25 };
  PxPendMap(&t, pe, one, 1);
  bool eyeOk = PxLoadedRings(&t, pe, 5, 5, 5, 5, 4) == 2 && PxLoadedRings(&t, pe, 5, 5, 5, 8, 4) == 3;   // lot 22: ring 2 of the target, ring 3 of the eye
  PxPendMap(&t, pe, cam1, 1);
  eyeOk = eyeOk && PxLoadedRings(&t, pe, 5, 5, 5, 8, 4) == 3 && PxFogTarget(3, 4, 1, 192, 256) == 192;      // target pixel pending: clear up to it, not 64 m
  PxPendMap(&t, pe, far1, 1);
  eyeOk = eyeOk && PxLoadedRings(&t, pe, 5, 5, 9, 9, 3) == 4 && PxLoadedRings(&t, pe, 5, 5, 9, 9, 5) == 1; // next to the eye but past the reach: not counted
  chk(eyeOk, "PX-3 fog measured from the eye pixel: rings around the camera position, only lots within the target's reach count");
  // PX-5 Live test: lots 21 .. 25 still empty (L)
  chk(PxSimTier(0, 21, 0, PxInList, &L) == 1 && PxSimTier(0, 99, 22, PxInList, &L) == 1 && PxSimTier(0, 99, 98, PxInList, &L) == 0 && PxSimTier(0, 0, 0, PxInList, &L) == 0
      && PxSimTier(1, 21, 0, PxInList, &L) == 1 && PxSimTier(2, 21, 22, PxInList, &L) == 2 && PxSimTier(3, 99, 0, PxInList, &L) == 3,
      "PX-5 Live only inside born-loaded lots: an R0 Sim on, or routing to, an empty born lot stays Parked; other tiers unchanged");
  chk(PxFogStep(1000, 200, 64) == 200 && PxFogStep(200, 1000, 64) == 264 && PxFogStep(980, 1000, 64) == 1000, "PX-3 fog step: inward at once, outward 64 m per update");
  PxFill f; memset(&f, 0, sizeof f);
  PxFillStart(&f, 3, 192, 256, 64);
  PxFillUpdate(&f, &t, pend, 5, 5, 5, 5, hx, hz, 1);
  chk(f.on && f.loaded == 0 && f.camPend && f.fogEnd == 64 && f.fogStart == 0, "PX-3 first update: the fog end at the loaded radius at once");
  PxHold noHold; memset(&noHold, 0, sizeof noHold);
  PxHold mapHold = noHold; PxHoldSet(&mapHold, 1);
  PxFill noFill; memset(&noFill, 0, sizeof noFill);
  chk(PxFillLotsNow(&f, &noHold, 0, 2) == 2 && PxFillLotsNow(&f, &noHold, 1, 2) == 0 && PxFillLotsNow(&f, &mapHold, 0, 2) == 0 && PxFillLotsNow(&noFill, &noHold, 0, 2) == 0,
      "PX-3 no fill lot while the game is paused, in the map view hold or with no fill running");
  chk(PxFillNext(&f, &t, pend, 0, PxInList, &L) == 21 && PxFillNext(&f, &t, pend, 1, PxInList, &L) == 24 && PxFillNext(&f, &t, pend, 2, PxInList, &L) == 22,
      "PX-3 TTV-0 lots first (camera pixel, household pixel), then the nearest ring");
  bool fogOk = true; int steps = 0; float lastEnd = f.fogEnd;
  while (f.on && steps++ < 20) {
    px_u64 id = PxFillNext(&f, &t, pend, 0, PxInList, &L);
    for (int i = 0; i < L.n; i++) if (live[i] == id) { live[i] = live[--L.n]; break; }
    PxPendMap(&t, pend, live, L.n);
    PxFillUpdate(&f, &t, pend, 5, 5, 5, 5, hx, hz, 1);
    if (f.fogEnd > PxFogTarget(f.loaded, f.rings, f.camPend, f.defStart, f.defEnd) || f.fogEnd > lastEnd + f.step || (f.loaded > f.rings && f.fogEnd < lastEnd)) fogOk = false;
    if (steps == 2 && (f.camPend || f.loaded != 2 || f.fogEnd != 192)) fogOk = false;  // camera pixel in, ring 2 pending: the floor (192), not 128
    lastEnd = f.fogEnd;
  }
  chk(!f.on && steps == 4 && L.n == 1 && live[0] == 25 && f.fogEnd == 256 && f.fogStart == 192 && fogOk,
      "PX-3 fill: four lots in order, ring 5 (past the reach) left, the fog recedes to the floor and ends at the docs/029 pair");
  PxFillFree(&f);
  PxFree(&t);
}
