#include <intrin.h>
// UH: holders of the unmapped list that a one-way slide can move exactly (docs/022 §8.8.17). Included by rebase.cpp
// after rebase-p3.inl. Static work: capstone on the Steam 1.67 copy (2026-11-27); no game run. Each part has its own
// switch in atlas.ini [Rebase], default 0; off = not one byte read or written by this file.
//
//   WorldLotTree (UH-1 + UH-2) routing world-lot tree and the cached polygons of the footprints in it.
//     Planner P = [routing world +0x95C]; lot hash P+0x48 (buckets +0x4C, count +0x50; node key u64 +0, entry =
//     node + 0x10, next node + 0x190: 0x627E00); the world lot [WM+0xB0] (0xC88FD0) has its own entry; its trees are
//     the vector entry+0x74 / +0x78 (one per routing level, 0x62F8A0). Tree (vtable 0xFED994, 0x664650): min x, z
//     +0x04 / +0x08, max x, z +0x0C / +0x10 (0x6646F0: floor(rect - c), ceil(rect + c)), planner +0x20, root +0x24,
//     root side S0 +0x38. Cursor box x = (ix + sub) * side + [tree+4] (0x662F00): the min IS the root origin, and no
//     node stores a coordinate (internal node 0x1C bytes: vtable 0xFEC0C0, kind +4 = 1, refcount +7, parent +8,
//     children +0xC + 4k at (k & 1, k >> 1), table 0xFEED3C; 0x628B70, 0x668BC0). UH-1 moves the ORIGIN with the
//     content: min' = min + d - m * S0/2 with m in {-1, 0, 1} per axis, chosen so the root still covers the window
//     (min' <= floor(window min - c), min' + S0 >= max); m != 0 permutes the root's four child slots (a child that
//     would leave the root must be empty). Any whole-chunk step, O(1) per tree, no allocation, no EA call. Max stays,
//     so EA's point test 0x663900 (min <= p < max) admits points up to S0/2 below the old min: there the tree is
//     empty (outside the world box) [inferred: no query below the world box changes its answer].
//     UH-2: footprint entries = hash [P+0x24] (buckets +4, count +8; node key u64 +0, entry +8, next +0x10; entry
//     0x14 bytes: fp +8, tree +0xC; 0x6643E0, 0x665D58). A footprint in the world-lot tree with lot count 1 (bits
//     26-30 of fp+0x34: 0x80E0E0 / 0x80E130) holds world-space polygons (identity matrix): per level i < vt[0](fp),
//     cache [fp+0x38] + 0x24 i: polygon vector +0 / +4 (16-byte records, point vector +0 / +4, points 8 bytes x, z),
//     bounds +0x10 / +0x14 / +0x18 / +0x1C (min x, z, max x, z: 0x80E570), valid byte +0x20 (0x80EC30). S on every
//     point and the bounds. A footprint in more than one tree keeps the frame of the first one (not stored): refused.
//     EA's pin / unpin flush of every tree (0x627100, thiscall planner) runs first at the gate, under the routing lock.
//   LotEntries (UH-3) per shifted lot, its planner entry (entry+0x84 = the lot): the two matrices +0xA0 (world to
//     lot) and +0xE0 (lot to world) are written by EA's builders 0xAB2F00 / 0xAB2E30 (thiscall lot, out; they read
//     only lot+0x190 (vec4) and lot+0x1A0, so they run on a scratch copy with the shifted origin); refused when the
//     builders do not give the stored bytes for the lot as it is (stale entry, other FPU state). Portals of the
//     entry's rooms ([e+0x90, e+0x94) of 0x44 bytes; portal pointer vectors room +0x04 / +0x08 and +0x14 / +0x18,
//     0x6211B1, 0x6324A8): world point +0x50 / +0x54 S, chunk bits 0-13 of +0x4C += dcz * w + dcx; the lot anchor
//     u16 chunk at entry+0x0A += the same; the lot edge hash entry+0x120 (buckets +0x124, count +0x128, node key
//     chunk << 16 | waypoint +0, next +8: 0x623D08, find 0xD38B00) re-keyed. The world lot's entry is left alone (EA
//     skips it, 0x630D2D); a portal in it refuses a one-way slide (its lot-local slots are world space there).
//   FrameBlock (UH-4) the FrameDatabase [0x11CDD2C]: a 3-slot ring of sim frames (read +0x68, write +0x6C, count +0x70;
//     publish 0x593600 on the sim thread), interpolated every render frame by 0x693780, which skips the whole consume
//     while dword +0xF8 is non-zero (0x69379E; EA's own switch 0x593550 = xchg, used by EA's guard 0xD0A080). Set at
//     the gate before the first slice; a one-way slide keeps it until three frames were published after the gate (the
//     pair read then is two post-slide frames whatever the cap), a round trip or a failed run clears it at once.
//   SceneMaps (UH-5) scene object manager SOM = [0x11D1CF8]: mRegionalFogMap SOM+0x1188 (buckets +4, count +8, node next
//     +0x40, centre x, y, z, x copy at node +0x10..+0x1C: 0x6FE8C0 sampler, 0x701EA0 writer) S in pass V on the main
//     thread; the other maps hold ids (SceneObjectLocationMap, SceneNodeMap, LotSceneNodeInterfaceMap, SpeedTree
//     clusters, instance key map) or are re-keyed by EA's own flush after the virtual writer (SceneModelArrayMap:
//     0x6FA430 -> 0x6FAC70 dirty list -> 0x6E4130 -> vt +0x48 0x6FA620 at the next draw).
//
// Values: every 4-byte value UH writes is planned at the gate (old, value after the first direction), compared before
// it is written (a value that changed since the gate aborts the run: uh-changed) and written back by the rollback.
// Re-keyed hashes are counted and hashed (order-free) before and after.

// gap sweep (rebase-gaps.inl, docs/022 §8.8.19): one-line hooks below, all no-ops with their [Rebase] switches off
static bool GsHeldSame(); static bool GsLooseSame(); static void GsLooseRecord(); static bool GsFxQuiet(int on); static void GsBoot(const wchar_t* ini, bool (*readable)(DWORD, SIZE_T));
static int g_uhRoute, g_uhLoose;   // UH-7, UH-8
static long g_uhRoutes, g_uhRoutePts, g_uhLooseFps;
static int g_uhFpN, g_uhFpComplete;   // UH-8 registry size; hooks in before the first world load
static int g_uhTree, g_uhLot, g_uhFrame;                // switches (g_uhScene: rebase.cpp, EnumModels reads it)
static long g_uhRuns, g_uhRefused, g_uhTrees, g_uhFps, g_uhPts, g_uhEntries, g_uhPortals, g_uhKeys, g_uhFog, g_uhFdBlocks, g_uhFdHeld, g_uhFdLeft, g_uhChanged;
// EA calls behind pointers so the self-check runs them on fakes
static DWORD (*g_fpLevels)(DWORD fp);                  // footprint vtable +0 (0x619EF0 = 1 for the polygon classes)
static void (*g_lotW2L)(DWORD lotLike, float* out);    // 0xAB2F00
static void (*g_lotL2W)(DWORD lotLike, float* out);    // 0xAB2E30
static void (*g_plannerFlush)(DWORD planner);          // 0x627100
#define kUhTreeVt ATLAS_A(0x00FED994)
#define kUhInnerVt ATLAS_A(0x00FEC0C0)
#define kUhFrameDbPP ATLAS_A(0x011CDD2C)
#define kUhSomPP ATLAS_A(0x011D1CF8)
static DWORD g_uhTreeVt = kUhTreeVt;                   // the self-check's fakes carry their own
static const char* g_uhWhy;                            // refusal or abort reason of the last UH step

struct UhVal { DWORD addr, v0, v1; BYTE kind; };       // kind: 0 tree, 1 polygon, 2 matrix, 3 portal, 4 anchor, 5 route, 6 loose footprint
static const char* const kUhKind[7] = { "world-lot tree", "world-lot polygon", "lot entry matrix", "lot portal", "lot anchor", "route point", "loose footprint polygon" };
struct UhMap { DWORD map; DWORD add; DWORD h0; int n; };  // a hash re-keyed by add (node key +0, next +8)
static struct UhRun {
  UhVal* v; int n, cap;
  UhMap* m; int nm, capm;
  int on, dirDone[2], mapDone[2], fogDone[2];
  int trees, fps, shared, entries, portals, keys, wlPortals, routes, loose;
  DWORD fd, fdOld; int fdSet;
  // UH-5: fog records shifted in pass V (re-walked there: the map belongs to the main thread)
  struct Fog { DWORD node, k0, k1, x, z; } *fog; int nFog, capFog;
} g_uh;

static void UhFxFree();
static void UhLooseEnd();
static void UhFree() {
  UhFxFree(); UhLooseEnd();
  free(g_uh.v); free(g_uh.m); free(g_uh.fog);
  DWORD fd = g_uh.fd, old = g_uh.fdOld; int set = g_uh.fdSet;
  memset(&g_uh, 0, sizeof g_uh);
  g_uh.fd = fd; g_uh.fdOld = old; g_uh.fdSet = set;      // the frame block outlives the run (UhFrameRelease)
}
static bool UhPush(DWORD addr, DWORD v0, DWORD v1, int kind) {
  if (g_uh.n >= g_uh.cap) {
    int c = g_uh.cap ? g_uh.cap * 2 : 1024; if (c > 8000000) return false;
    UhVal* p = (UhVal*)realloc(g_uh.v, (size_t)c * sizeof(UhVal)); if (!p) return false;
    g_uh.v = p; g_uh.cap = c;
  }
  UhVal& x = g_uh.v[g_uh.n++]; x.addr = addr; x.v0 = v0; x.v1 = v1; x.kind = (BYTE)kind; return true;
}
// a float slot moved by d: refused unless exact both ways (§8.1)
static bool UhPushF(DWORD addr, float d, int kind) {
  float v = RF(addr);
  if (!Exact(v, d)) { g_uhWhy = "uh-binade"; return false; }
  if (!UhPush(addr, Bits(v), Bits(Sh(v, d)), kind)) { g_uhWhy = "uh-memory"; return false; }
  return true;
}

// ---- hash of the edge-map form (node key +0, next +8; buckets map+4, count map+8): order-free content hash ----
static int UhMapWalk(DWORD map, DWORD sub, DWORD* hash, int w, int h, int dcx, int dcz, int* out) {
  DWORD bk = RD(map + 4), nb = RD(map + 8); int n = 0;
  if (out) *out = 0;
  if (!bk || !nb) return 0;
  if (nb > 0x100000) return -1;
  for (DWORD b = 0; b < nb; b++) for (DWORD q = RD(bk + 4 * b); q; q = RD(q + 8)) {
    if (++n > 0x100000) return -1;
    DWORD key = RD(q) - sub;
    if (hash) { DWORD m = (key * 2654435761u) ^ (*(const BYTE*)(DWORD_PTR)(q + 4) * 40503u); *hash += m ^ (m >> 13); }
    if (out && w > 0) {   // the chunk after the step must stay inside the window
      int c = (int)(key >> 16), cx = c % w + dcx, cz = c / w + dcz;
      if (c >= w * h || cx < 0 || cx >= w || cz < 0 || cz >= h) (*out)++;
    }
  }
  return n;
}
static int UhMapRekey(DWORD map, DWORD add) {
  DWORD bk = RD(map + 4), nb = RD(map + 8);
  if (!bk || !nb || !add) return 0;
  int n = UhMapWalk(map, 0, NULL, 0, 0, 0, 0, NULL); if (n <= 0) return n;
  DWORD* all = (DWORD*)malloc((size_t)n * 4); if (!all) return -2;
  int k = 0;
  for (DWORD b = 0; b < nb; b++) for (DWORD q = RD(bk + 4 * b); q; q = RD(q + 8)) all[k++] = q;
  for (DWORD b = 0; b < nb; b++) RD(bk + 4 * b) = 0;
  for (int i = k - 1; i >= 0; i--) { DWORD q = all[i], key = RD(q) + add, b = key % nb; RD(q) = key; RD(q + 8) = RD(bk + 4 * b); RD(bk + 4 * b) = q; }
  free(all);
  return n;
}

// ---- UH-1 / UH-2 ----

// planner lot entry of a lot id (0x627E00); 0 = none
static DWORD UhEntry(DWORD P, u64 id) {
  DWORD bk = RD(P + 0x4C), nb = RD(P + 0x50);
  if (!bk || !nb || nb > 0x100000) return 0;
  int guard = 0;
  for (DWORD q = RD(bk + 4 * (DWORD)((DWORD)id % nb)); q; q = RD(q + 0x190)) {
    if (++guard > 100000) return 0;
    if (RD(q) == (DWORD)id && RD(q + 4) == (DWORD)(id >> 32)) return q + 0x10;
  }
  return 0;
}
// origin plan of one axis: min' = mn + d - m * half, the largest that still covers [mx - s0, lo]; 2 = none
static int UhPick(float mn, float mx, float s0, float lo, float d, float* out) {
  float half = s0 * 0.5f; int best = 2; float bv = 0;
  for (int m = -1; m <= 1; m++) {
    float o = mn + d - (float)m * half;
    if (o <= lo && o + s0 >= mx && (best == 2 || o > bv)) { best = m; bv = o; }
  }
  *out = bv; return best;
}
static float UhFloor(float v) { float t = (float)(int)v; return t > v ? t - 1 : t; }   // |v| < 2^31
static bool UhIntegral(float v) { return v == (float)(int)v && v > -16777216.0f && v < 16777216.0f; }
// plans one tree for (dx, dz); writes its values (min x, z; the four child slots when m != 0)
static int UhTreePlan(DWORD t, const Win& win, float c, float dx, float dz, int nDirs) {
  float mnx = RF(t + 4), mnz = RF(t + 8), mxx = RF(t + 0xC), mxz = RF(t + 0x10), s0 = RF(t + 0x38);
  float lox = UhFloor(win.x0 - c), loz = UhFloor(win.z0 - c);
  if (!UhIntegral(mnx) || !UhIntegral(mnz) || !UhIntegral(s0) || s0 <= 0 || !UhIntegral(dx) || !UhIntegral(dz)) { g_uhWhy = "uh1-tree-shape"; return -1; }
  float nx, nz; int mx = UhPick(mnx, mxx, s0, lox, dx, &nx), mz = UhPick(mnz, mxz, s0, loz, dz, &nz);
  if (mx == 2 || mz == 2) { g_uhWhy = "uh1-no-cover"; return -1; }
  if (nDirs == 2) {   // the way back must find the same origin again (bit-exact round trip)
    float bx, bz; int ax = UhPick(nx, mxx, s0, lox, -dx, &bx), az = UhPick(nz, mxz, s0, loz, -dz, &bz);
    if (ax != -mx || az != -mz || bx != mnx || bz != mnz) { g_uhWhy = "uh1-no-return"; return -1; }
  }
  if (!UhPush(t + 4, Bits(mnx), Bits(nx), 0) || !UhPush(t + 8, Bits(mnz), Bits(nz), 0)) { g_uhWhy = "uh-memory"; return -1; }
  if (!mx && !mz) return 0;
  DWORD root = RD(t + 0x24);
  if (!root) return 0;
  if ((RD(root + 4) & 3) != 1) { g_uhWhy = "uh1-root-leaf"; return -1; }   // only an internal root has child slots
  DWORD ch[4], nw[4] = { 0, 0, 0, 0 };
  for (int k = 0; k < 4; k++) ch[k] = RD(root + 0xC + 4 * k);
  for (int k = 0; k < 4; k++) {
    int ix = (k & 1) + mx, iz = (k >> 1) + mz;
    if (ix < 0 || ix > 1 || iz < 0 || iz > 1) { if (ch[k]) { g_uhWhy = "uh1-child-out"; return -1; } continue; }
    nw[ix + 2 * iz] = ch[k];
  }
  for (int k = 0; k < 4; k++) if (!UhPush(root + 0xC + 4 * k, ch[k], nw[k], 0)) { g_uhWhy = "uh-memory"; return -1; }
  return 1;
}
static int UhCmp(const void* a, const void* b) { DWORD x = *(const DWORD*)a, y = *(const DWORD*)b; return x < y ? -1 : x > y; }
// the world-lot footprints: polygons of every level (count 1 only)
static int UhPolys(DWORD P, const DWORD* trees, int nt, float dx, float dz, int oneWay) {
  DWORD H = RD(P + 0x24); if (!H) return 0;
  DWORD bk = RD(H + 4), nb = RD(H + 8);
  if (!bk || !nb) return 0;
  if (nb > 0x1000000) { g_uhWhy = "uh2-hash-shape"; return -1; }
  int n = 0, cap = 0; DWORD* fps = NULL;
  for (DWORD b = 0; b < nb; b++) for (DWORD q = RD(bk + 4 * b); q; q = RD(q + 0x10)) {
    DWORD e = RD(q + 8); if (!e) continue;
    DWORD t = RD(e + 0xC); bool in = false;
    for (int i = 0; i < nt; i++) in |= trees[i] == t;
    if (!in || !RD(e + 8)) continue;
    if (n >= cap) { cap = cap ? cap * 2 : 256; DWORD* p = (DWORD*)realloc(fps, (size_t)cap * 4); if (!p) { free(fps); g_uhWhy = "uh-memory"; return -1; } fps = p; }
    fps[n++] = RD(e + 8);
  }
  qsort(fps, n, 4, UhCmp);
  int rc = 0;
  for (int i = 0; i < n && rc >= 0; i++) {
    DWORD fp = fps[i]; if (i && fps[i - 1] == fp) continue;
    int refs = (int)((RD(fp + 0x34) >> 26) & 0x1F);
    if (refs != 1) { g_uh.shared++; if (oneWay) { g_uhWhy = "uh2-fp-shared"; rc = -1; } continue; }
    DWORD lv = g_fpLevels ? g_fpLevels(fp) : 1, cache = RD(fp + 0x38);
    if (!cache || lv > 64) { g_uhWhy = "uh2-fp-shape"; rc = -1; break; }
    for (DWORD l = 0; l < lv && rc >= 0; l++) {
      DWORD lc = cache + 0x24 * l;
      if (!*(const BYTE*)(DWORD_PTR)(lc + 0x20)) continue;   // not filled: EA fills it from the moved object
      DWORD pb = RD(lc), pe = RD(lc + 4);
      if (pe < pb || (pe - pb) % 16 || (pe - pb) / 16 > 100000) { g_uhWhy = "uh2-fp-shape"; rc = -1; break; }
      for (DWORD r = pb; r < pe && rc >= 0; r += 16) {
        DWORD a = RD(r), z = RD(r + 4);
        if (z < a || (z - a) % 8 || (z - a) / 8 > 100000) { g_uhWhy = "uh2-fp-shape"; rc = -1; break; }
        for (DWORD p = a; p < z; p += 8) if (!UhPushF(p, dx, 1) || !UhPushF(p + 4, dz, 1)) { rc = -1; break; }
        g_uhPts += (z - a) / 8;
      }
      if (rc >= 0 && !(UhPushF(lc + 0x10, dx, 1) && UhPushF(lc + 0x14, dz, 1) && UhPushF(lc + 0x18, dx, 1) && UhPushF(lc + 0x1C, dz, 1))) rc = -1;
    }
    g_uh.fps++;
  }
  free(fps);
  return rc;
}

// ---- UH-3: lot entries ----

static __declspec(align(16)) BYTE g_uhLotLike[0x1C0];
static int UhLotEntry(DWORD e, DWORD lot, float dx, float dz, int w, int h, int oneWay) {
  // the stored matrices must be EA's builders of the lot as it is (sim thread, as EA's lot add)
  __declspec(align(16)) float a[16], b[16];
  memset(g_uhLotLike, 0, sizeof g_uhLotLike);
  memcpy(g_uhLotLike + 0x190, (const void*)(DWORD_PTR)(lot + 0x190), 16); memcpy(g_uhLotLike + 0x1A0, (const void*)(DWORD_PTR)(lot + 0x1A0), 4);
  g_lotW2L((DWORD)(DWORD_PTR)g_uhLotLike, a); g_lotL2W((DWORD)(DWORD_PTR)g_uhLotLike, b);
  if (memcmp(a, (const void*)(DWORD_PTR)(e + 0xA0), 64) || memcmp(b, (const void*)(DWORD_PTR)(e + 0xE0), 64)) { g_uhWhy = "uh3-matrix-stale"; return -1; }
  float ox = RF(lot + 0x190), oz = RF(lot + 0x198);
  if (!Exact(ox, dx) || !Exact(oz, dz)) { g_uhWhy = "uh-binade"; return -1; }
  RF((DWORD)(DWORD_PTR)g_uhLotLike + 0x190) = Sh(ox, dx); RF((DWORD)(DWORD_PTR)g_uhLotLike + 0x198) = Sh(oz, dz);
  g_lotW2L((DWORD)(DWORD_PTR)g_uhLotLike, a); g_lotL2W((DWORD)(DWORD_PTR)g_uhLotLike, b);
  for (int i = 0; i < 16; i++) if (!UhPush(e + 0xA0 + 4 * i, RD(e + 0xA0 + 4 * i), Bits(a[i]), 2) || !UhPush(e + 0xE0 + 4 * i, RD(e + 0xE0 + 4 * i), Bits(b[i]), 2)) { g_uhWhy = "uh-memory"; return -1; }
  const int dcx = (int)(dx / 32.0f), dcz = (int)(dz / 32.0f), delta = dcz * w + dcx;
  // anchor: u16 waypoint +0x08, u16 chunk +0x0A (0xFFFF: none [inferred])
  DWORD an = RD(e + 8); int ac = (int)(an >> 16);
  if (ac != 0xFFFF && delta) {
    int cx = ac % w + dcx, cz = ac / w + dcz;
    if (ac >= w * h || cx < 0 || cx >= w || cz < 0 || cz >= h) { g_uhWhy = "uh3-anchor-dropped"; return -1; }
    if (!UhPush(e + 8, an, (an & 0xFFFF) | ((DWORD)(ac + delta) << 16), 4)) { g_uhWhy = "uh-memory"; return -1; }
  }
  // portals of every room, once each
  DWORD rb = RD(e + 0x90), re = RD(e + 0x94);
  if (re < rb || (re - rb) % 0x44 || (re - rb) / 0x44 > 4096) { g_uhWhy = "uh3-rooms-shape"; return -1; }
  DWORD seen[512]; int ns = 0;
  for (DWORD r = rb; r < re; r += 0x44) for (int v = 0; v < 2; v++) {
    DWORD pb = RD(r + (v ? 0x14 : 4)), pe = RD(r + (v ? 0x18 : 8));
    if (pe < pb || (pe - pb) & 3 || (pe - pb) / 4 > 4096) { g_uhWhy = "uh3-rooms-shape"; return -1; }
    for (DWORD q = pb; q < pe; q += 4) {
      DWORD pt = RD(q); if (!pt) continue;
      bool dup = false; for (int i = 0; i < ns; i++) dup |= seen[i] == pt;
      if (dup) continue;
      if (ns >= 512) { g_uhWhy = "uh3-portals-many"; return -1; }
      seen[ns++] = pt;
      DWORD ref = RD(pt + 0x4C); int c = (int)(ref & 0x3FFF);
      int cx = c % w + dcx, cz = c / w + dcz;
      if (c >= w * h || cx < 0 || cx >= w || cz < 0 || cz >= h || c + delta > 0x3FFF) { g_uhWhy = "uh3-portal-dropped"; return -1; }
      if (!UhPushF(pt + 0x50, dx, 3) || !UhPushF(pt + 0x54, dz, 3)) return -1;
      if (delta && !UhPush(pt + 0x4C, ref, (ref & ~0x3FFFu) | ((DWORD)(c + delta) & 0x3FFF), 3)) { g_uhWhy = "uh-memory"; return -1; }
      g_uh.portals++;
    }
  }
  // edge hash entry+0x120
  if (delta) {
    int out = 0; DWORD h0 = 0; int nk = UhMapWalk(e + 0x120, 0, &h0, w, h, dcx, dcz, &out);
    if (nk < 0) { g_uhWhy = "uh3-edge-hash-shape"; return -1; }
    if (out) { g_uhWhy = "uh3-edge-key-dropped"; return -1; }
    if (nk) {
      if (g_uh.nm >= g_uh.capm) { int c2 = g_uh.capm ? g_uh.capm * 2 : 64; UhMap* p = (UhMap*)realloc(g_uh.m, (size_t)c2 * sizeof(UhMap)); if (!p) { g_uhWhy = "uh-memory"; return -1; } g_uh.m = p; g_uh.capm = c2; }
      UhMap& m = g_uh.m[g_uh.nm++]; m.map = e + 0x120; m.add = (DWORD)delta << 16; m.h0 = h0; m.n = nk; g_uh.keys += nk;
    }
  }
  g_uh.entries++;
  (void)oneWay;
  return 0;
}

// ---- gate (sim thread, sim parked, before the first write) ----

// < 0 refused (logged); 0 = nothing of UH this run; 1 = planned
static int UhRoutes(const Win& win, float dx, float dz, int oneWay);
static int UhLoose(const Win& win, float dx, float dz, int oneWay);
static int UhGate(DWORD rw, DWORD wm, DWORD R, const Win& win, float dx, float dz, int oneWay, int nDirs, const Item* lots, int nl) {
  UhFree();
  if (!g_uhTree && !g_uhLot && !g_uhRoute && !g_uhLoose) return 0;
  g_uhRuns++; g_uhWhy = NULL;
  DWORD P = rw ? RD(rw + 0x95C) : 0;
  if (!P || !R || !RD(P + 0x4C) || !RD(P + 0x50)) { Log("UH: no lot planner (routing world +0x95C 0x%08lX): nothing planned", P); return 0; }
  int rc78 = 0;
  if (g_uhRoute) {
    long r0 = g_uhRoutes, p0 = g_uhRoutePts; int n0 = g_uh.n;
    rc78 = UhRoutes(win, dx, dz, oneWay); g_uh.routes = rc78 >= 0;
    Log("UH-7 gate: routes %ld, points in the window %ld, values %d%s", g_uhRoutes - r0, g_uhRoutePts - p0, g_uh.n - n0, rc78 < 0 ? " (refused)" : "");
  }
  if (rc78 >= 0 && g_uhLoose) {
    long f0 = g_uhLooseFps; int n0 = g_uh.n;
    rc78 = UhLoose(win, dx, dz, oneWay); g_uh.loose = rc78 >= 0;
    Log("UH-8 gate: footprints in no tree %ld in the window (registry %d, complete %d), values %d%s", g_uhLooseFps - f0, g_uhFpN, g_uhFpComplete, g_uh.n - n0, rc78 < 0 ? " (refused)" : "");
  }
  if (rc78 < 0) { g_uhRefused++; Log("RESULT REFUSED %s; nothing written", g_uhWhy ? g_uhWhy : "uh"); return -1; }
  const int w = (int)RD(R), h = (int)RD(R + 4);
  int rc = 0;
  if (g_uhTree) {
    // EA's pin / unpin of every tree first: no deferred insert or remove is left to land in the old frame
    if (g_plannerFlush) {
      if (g_lockEnter && g_lockEnter(rw + 0x918) <= 0) { g_uhWhy = "uh1-lock-timeout"; rc = -1; }
      else __try { g_plannerFlush(P); } __finally { if (g_lockLeave) g_lockLeave(rw + 0x918); }
    }
    DWORD wl = wm ? RD(wm + 0xB0) : 0;
    DWORD e = wl ? UhEntry(P, RD(wl + 0x48) | (u64)RD(wl + 0x4C) << 32) : 0;
    DWORD trees[32]; int nt = 0;
    if (rc >= 0 && e) {
      DWORD tb = RD(e + 0x74), te = RD(e + 0x78);
      if (te < tb || (te - tb) & 3 || (te - tb) / 4 > 32) { g_uhWhy = "uh1-tree-shape"; rc = -1; }
      for (DWORD q = tb; rc >= 0 && q < te; q += 4) {
        DWORD t = RD(q); if (!t) continue;
        if (RD(t) != g_uhTreeVt || RD(t + 0x20) != P) { g_uhWhy = "uh1-tree-shape"; rc = -1; break; }
        trees[nt++] = t;
        if (UhTreePlan(t, win, RF(P + 0xB8), dx, dz, nDirs) < 0) rc = -1;
      }
      if (rc >= 0) rc = UhPolys(P, trees, nt, dx, dz, oneWay);
      // a portal in the world lot's own rooms: its lot-local slots are world space there (not mapped)
      DWORD rb = RD(e + 0x90), re = RD(e + 0x94);
      if (re >= rb && (re - rb) % 0x44 == 0 && (re - rb) / 0x44 < 4096)
        for (DWORD r = rb; r < re; r += 0x44) g_uh.wlPortals += (int)((RD(r + 8) - RD(r + 4)) / 4 + (RD(r + 0x18) - RD(r + 0x14)) / 4);
      if (rc >= 0 && oneWay && g_uh.wlPortals) { g_uhWhy = "uh1-world-lot-portals"; rc = -1; }
    }
    g_uh.trees = nt; g_uhTrees += nt;
    Log("UH-1 gate: world lot entry 0x%08lX, trees %d, footprints %d (in more than one tree %d), values %d, world-lot portals %d", e, nt, g_uh.fps, g_uh.shared, g_uh.n, g_uh.wlPortals);
  }
  if (rc >= 0 && g_uhLot) {
    DWORD wl = wm ? RD(wm + 0xB0) : 0; u64 wid = wl ? (RD(wl + 0x48) | (u64)RD(wl + 0x4C) << 32) : 0;
    int n0 = g_uh.n, skipped = 0;
    for (int i = 0; i < nl && rc >= 0; i++) {
      const Item& it = lots[i];
      if (it.holder != H_LOT || it.id == wid) continue;
      if (!In(win, RF(it.p + 0x190), RF(it.p + 0x198))) continue;   // L leaves it where it is
      DWORD e = UhEntry(P, it.id);
      if (!e || RD(e + 0x84) != it.p) { skipped++; continue; }      // no routing entry (not registered)
      if (UhLotEntry(e, it.p, dx, dz, w, h, oneWay) < 0) rc = -1;
    }
    Log("UH-3 gate: lot entries %d (no entry %d), portals %d, edge keys %d in %d hashes, values %d", g_uh.entries, skipped, g_uh.portals, g_uh.keys, g_uh.nm, g_uh.n - n0);
  }
  if (rc < 0) { g_uhRefused++; Log("RESULT REFUSED %s; nothing written", g_uhWhy ? g_uhWhy : "uh"); return -1; }
  g_uhFps += g_uh.fps; g_uhEntries += g_uh.entries; g_uhPortals += g_uh.portals; g_uhKeys += g_uh.keys;
  g_uh.on = 1;
  return 1;
}

// ---- UH-7: routing finished paths ([Rebase] RoutePaths), planned at the gate, written in Rt ----
// RouteManager R = [0x11D40C4] (ctor 0x753750); its mutex R+8 (EA's lock 0x4E16F0, taken by register 0x74E390 /
// unregister 0x74E410); intrusive list head R+0x38 (node next +0, route = node - 0x10, route vtable 0x10047CC). Every
// route constructor registers (0x75DA40, 0x7615D0, 0x761670). Per route: +0x70 event point (while byte +0x61), +0x80 event
// source (when not 0; +0x90 is a direction), +0x130 end point (while byte +0x141); goal container [+0x144] (list +0x18,
// dest = node - 4; point vt 0x10041C8 +0x30, radial vt 0x100423C +0x40; slot vt 0x100421C and lot vt 0x100425C hold ids);
// path list +0xE0 (node next +0, path [node+8], sub-path chain [p+0x17C]); path nodes [p+0x98, p+0x9C) stride 0x30, point
// +0; portal record (type +0xB0 = 0x50660D52) point +0xC0; progress cache +0x110 / +0x130 while +0x144; interest points
// list p+0x170 (ip [node+8]: +0x10, and +0x20 when not 0). Containers, paths and interest points are refcounted and
// shared: each is planned once. A point outside the window stays (as every holder's); a route with points on both sides
// refuses a one-way slide. EA has no asynchronous route job (0x82C6E0 runs it under world+0x918); our [RouteAsync]
// worker is parked by [Rewind] Park through the gate (atlas.ini).
#define kUhRouteMgrPP ATLAS_A(0x011D40C4)
#define kUhRouteVt ATLAS_A(0x010047CC)
static const DWORD kUhPortalPath = 0x50660D52, kUhPlainPath = 0xC6600B67;
static DWORD UhRouteMgrNow() { return RD(kUhRouteMgrPP); }
static DWORD (*g_uhRouteMgr)() = UhRouteMgrNow;
struct UhSeen { DWORD* p; int n, cap; };
static bool UhSeenAdd(UhSeen& s, DWORD x) {   // false = already in (linear: a few hundred shared records at most)
  for (int i = 0; i < s.n; i++) if (s.p[i] == x) return false;
  if (s.n >= s.cap) { int c = s.cap ? s.cap * 2 : 64; DWORD* q = (DWORD*)realloc(s.p, (size_t)c * 4); if (!q) return false; s.p = q; s.cap = c; }
  s.p[s.n++] = x; return true;
}
static int g_uhRtIn, g_uhRtOut;   // points of the route being planned inside / outside the window
static bool UhRtPt(DWORD a, const Win& win, float dx, float dz) {   // one world point (x +0, z +8)
  if (!In(win, RF(a), RF(a + 8))) { g_uhRtOut++; return true; }
  g_uhRtIn++; g_uhRoutePts++;
  return UhPushF(a, dx, 5) && UhPushF(a + 8, dz, 5);
}
static DWORD g_uhRouteSum; static int g_uhRouteN;   // the list at the gate (count + order-free hash)
static int UhRouteList(DWORD R, DWORD* sum) {
  int n = 0; DWORD h = 0, head = R + 0x38;
  for (DWORD q = RD(head); q && q != head; q = RD(q)) { if (++n > 200000) return -1; DWORD m = (q * 2654435761u); h += m ^ (m >> 15); }
  *sum = h; return n;
}
// one route (r = node - 0x10): its points planned; < 0 refused (g_uhWhy). Also run for held routes (rebase-gaps.inl).
static bool GsPathTypeHasPoint(DWORD ty);   // rebase-gaps.inl: [Rebase] PathTypes (G-612)
static int UhRoute1(DWORD r, const Win& win, float dx, float dz, int oneWay, UhSeen& cs, UhSeen& ps, UhSeen& is) {
  int rc = 0;
  g_uhRtIn = g_uhRtOut = 0; bool ok = true;
  if (*(const BYTE*)(DWORD_PTR)(r + 0x61)) ok &= UhRtPt(r + 0x70, win, dx, dz);
  if (RD(r + 0x80) || RD(r + 0x88)) ok &= UhRtPt(r + 0x80, win, dx, dz);
  if (*(const BYTE*)(DWORD_PTR)(r + 0x141)) ok &= UhRtPt(r + 0x130, win, dx, dz);
  DWORD C = RD(r + 0x144);
  if (ok && C && UhSeenAdd(cs, C)) {
    int g = 0;
    for (DWORD n = RD(C + 0x18); ok && n && n != C + 0x18; n = RD(n)) {
      if (++g > 10000) { g_uhWhy = "uh7-goal-shape"; rc = -1; break; }
      DWORD d = n - 4, vt = RD(d);
      if (vt == ATLAS_A(0x010041C8)) ok &= UhRtPt(d + 0x30, win, dx, dz);
      else if (vt == ATLAS_A(0x0100423C)) ok &= UhRtPt(d + 0x40, win, dx, dz);
      else if (vt != ATLAS_A(0x0100421C) && vt != ATLAS_A(0x0100425C) && oneWay) { g_uhWhy = "uh7-goal-unknown"; rc = -1; break; }
    }
  }
  int pc = 0;
  for (DWORD n = RD(r + 0xE0); ok && rc >= 0 && n && n != r + 0xE0; n = RD(n)) {
    if (++pc > 10000) { g_uhWhy = "uh7-path-shape"; rc = -1; break; }
    for (DWORD p = RD(n + 8), sub = 0; ok && p && sub < 64; p = RD(p + 0x17C), sub++) {
      if (!UhSeenAdd(ps, p)) continue;
      DWORD nb = RD(p + 0x98), ne = RD(p + 0x9C);
      if (ne < nb || (ne - nb) % 0x30 || (ne - nb) / 0x30 > 100000) { g_uhWhy = "uh7-path-shape"; rc = -1; break; }
      for (DWORD x = nb; ok && x < ne; x += 0x30) ok &= UhRtPt(x, win, dx, dz);
      DWORD ty = RD(p + 0xB0);
      if (ty == kUhPortalPath || GsPathTypeHasPoint(ty)) ok &= UhRtPt(p + 0xC0, win, dx, dz);
      else if (ty != kUhPlainPath && (RD(p + 0xC0) || RD(p + 0xC8)) && oneWay) { g_uhWhy = "uh7-path-type"; rc = -1; break; }
      if (*(const BYTE*)(DWORD_PTR)(p + 0x144)) { ok &= UhRtPt(p + 0x110, win, dx, dz); ok &= UhRtPt(p + 0x130, win, dx, dz); }
      int ic = 0;
      for (DWORD m = RD(p + 0x170); ok && m && m != p + 0x170; m = RD(m)) {
        if (++ic > 10000) { g_uhWhy = "uh7-ip-shape"; rc = -1; break; }
        DWORD ip = RD(m + 8); if (!ip || !UhSeenAdd(is, ip)) continue;
        ok &= UhRtPt(ip + 0x10, win, dx, dz);
        if (RD(ip + 0x20) || RD(ip + 0x28)) ok &= UhRtPt(ip + 0x20, win, dx, dz);
      }
    }
  }
  if (!ok && rc >= 0) rc = -1;   // g_uhWhy set by UhPushF
  if (rc >= 0 && oneWay && g_uhRtIn && g_uhRtOut) { g_uhWhy = "uh7-route-straddles"; rc = -1; }
  g_uhRoutes++;
  return rc;
}
static int GsHeldGate(const Win& win, float dx, float dz, int oneWay, UhSeen& cs, UhSeen& ps, UhSeen& is);   // rebase-gaps.inl (G-612)
static int UhRoutes(const Win& win, float dx, float dz, int oneWay) {
  DWORD R = g_uhRouteMgr(); if (!R) return 0;
  if (g_lockEnter && g_lockEnter(R + 8) <= 0) { g_uhWhy = "uh7-lock-timeout"; return -1; }
  int rc = 0; UhSeen cs = {}, ps = {}, is = {};
  __try {
    g_uhRouteN = UhRouteList(R, &g_uhRouteSum);
    if (g_uhRouteN < 0) { g_uhWhy = "uh7-list-shape"; rc = -1; __leave; }
    const DWORD head = R + 0x38;
    for (DWORD q = RD(head); q && q != head && rc >= 0; q = RD(q)) {
      DWORD r = q - 0x10;
      if (RD(r) != kUhRouteVt) continue;   // route event args share the list (vt 0x100429C)
      rc = UhRoute1(r, win, dx, dz, oneWay, cs, ps, is);
    }
    if (rc >= 0) rc = GsHeldGate(win, dx, dz, oneWay, cs, ps, is);   // held routes and paths (G-612; no-op with its switches off)
  } __finally { if (g_lockLeave) g_lockLeave(R + 8); free(cs.p); free(ps.p); free(is.p); }
  return rc;
}
// at apply (Rt): the route list must be the gate's (no route made or destroyed in between)
static bool UhRoutesSame() {
  DWORD R = g_uhRouteMgr(); if (!R) return g_uhRouteN == 0;
  if (g_lockEnter && g_lockEnter(R + 8) <= 0) return false;
  DWORD h = 0; int n = UhRouteList(R, &h);
  if (g_lockLeave) g_lockLeave(R + 8);
  return n == g_uhRouteN && h == g_uhRouteSum;
}

// ---- UH-8: footprints in no routing tree ([Rebase] LooseFootprints) ----
// A polygon footprint (every class constructor runs the base 0x80EED0, the only writer of the base vtable 0x1020AE8
// besides the destructors 0x80F3D0 / 0x80F660, which both end in 0x807AA0) with lot count 0 (bits 26-30 of +0x34) keeps
// its cache in world space: the only 1 -> 0 transition site 0x6669A7 converts with the lot-to-world matrix, and nothing
// refills from the object (0x80EC30 transforms the cached points in place). EA keeps no list of them, so UH-8 keeps one:
// entry hooks on 0x80EED0 (insert this), 0x80F2F0 (the cache free: a planned footprint aborts the run) and 0x807AA0 (erase this), installed at Boot before any world loads (else the
// registry is incomplete and the part stays off). The gate plans every valid level of every count-0 footprint whose
// points lie in the window (all of them; some in and some out refuses a one-way slide); a footprint destroyed between
// the gate and the write aborts the run.
static SRWLOCK g_uhFpLock = SRWLOCK_INIT;
static DWORD* g_uhFpSet; static int g_uhFpCap;   // open addressing, 0 = empty, 1 = deleted
static volatile LONG g_uhFpDead;    // a planned footprint destroyed since the gate
static DWORD* g_uhFpPlan; static int g_uhFpPlanN;   // sorted
static const DWORD kUhFpVts[] = { 0x00FEB5F8, 0x00FEB720, 0x00FEB848, 0x00FEB970, 0x00FEBA98, 0x00FEBBC0, 0x00FEBD10, 0x00FEBE38, 0x01020AE8 };
static void UhFpIns(DWORD p) {
  if (g_uhFpN * 2 >= g_uhFpCap) {
    int c = g_uhFpCap ? g_uhFpCap * 2 : 4096; DWORD* t = (DWORD*)calloc((size_t)c, 4); if (!t) return;
    for (int i = 0; i < g_uhFpCap; i++) { DWORD v = g_uhFpSet[i]; if (v > 1) { DWORD k = (v * 2654435761u) & (c - 1); while (t[k]) k = (k + 1) & (c - 1); t[k] = v; } }
    free(g_uhFpSet); g_uhFpSet = t; g_uhFpCap = c;
  }
  DWORD k = (p * 2654435761u) & (g_uhFpCap - 1);
  while (g_uhFpSet[k] > 1 && g_uhFpSet[k] != p) k = (k + 1) & (g_uhFpCap - 1);
  if (g_uhFpSet[k] != p) { g_uhFpSet[k] = p; g_uhFpN++; }
}
static void UhFpDel(DWORD p) {
  if (!g_uhFpCap) return;
  DWORD k = (p * 2654435761u) & (g_uhFpCap - 1);
  for (int i = 0; i < g_uhFpCap && g_uhFpSet[k]; i++, k = (k + 1) & (g_uhFpCap - 1)) if (g_uhFpSet[k] == p) { g_uhFpSet[k] = 1; g_uhFpN--; break; }
  if (g_uhFpPlanN && bsearch(&p, g_uhFpPlan, g_uhFpPlanN, 4, UhCmp)) InterlockedExchange(&g_uhFpDead, 1);
}
// hook bodies: EntryHook calls them after pushad / pushfd; ecx (this) sits 0x20 bytes above the return address
static void __cdecl UhFpOnCtor() { DWORD self = ((DWORD*)_AddressOfReturnAddress())[1 + 1 + 6]; AcquireSRWLockExclusive(&g_uhFpLock); UhFpIns(self); ReleaseSRWLockExclusive(&g_uhFpLock); }
static void __cdecl UhFpOnFree() {   // 0x80F2F0 frees the cache (both destructors, and the reset 0x80F3F0): a planned one aborts
  DWORD self = ((DWORD*)_AddressOfReturnAddress())[1 + 1 + 6];
  AcquireSRWLockShared(&g_uhFpLock); if (g_uhFpPlanN && bsearch(&self, g_uhFpPlan, g_uhFpPlanN, 4, UhCmp)) InterlockedExchange(&g_uhFpDead, 1); ReleaseSRWLockShared(&g_uhFpLock);
}
static void __cdecl UhFpOnDtor() { DWORD self = ((DWORD*)_AddressOfReturnAddress())[1 + 1 + 6]; AcquireSRWLockExclusive(&g_uhFpLock); UhFpDel(self); ReleaseSRWLockExclusive(&g_uhFpLock); }
static int UhLoose(const Win& win, float dx, float dz, int oneWay) {
  if (!g_uhFpComplete) { g_uhWhy = "uh8-registry-incomplete"; return oneWay ? -1 : 0; }
  int rc = 0, n0 = g_uh.n; free(g_uhFpPlan); g_uhFpPlan = NULL; g_uhFpPlanN = 0; InterlockedExchange(&g_uhFpDead, 0);
  AcquireSRWLockShared(&g_uhFpLock);
  DWORD* plan = (DWORD*)malloc((size_t)(g_uhFpN + 1) * 4); int np = 0;
  if (!plan) { ReleaseSRWLockShared(&g_uhFpLock); g_uhWhy = "uh-memory"; return -1; }
  for (int i = 0; i < g_uhFpCap && rc >= 0; i++) {
    DWORD fp = g_uhFpSet[i]; if (fp <= 1) continue;
    bool poly = false; for (DWORD v : kUhFpVts) poly |= RD(fp) == ATLAS_A(v);
    if (!poly || ((RD(fp + 0x34) >> 26) & 0x1F)) continue;
    DWORD lv = g_fpLevels ? g_fpLevels(fp) : 1, cache = RD(fp + 0x38);
    if (!cache) continue;
    if (lv > 64) { g_uhWhy = "uh8-fp-shape"; rc = -1; break; }
    int in = 0, out = 0, k0 = g_uh.n;
    for (DWORD l = 0; l < lv && rc >= 0; l++) {
      DWORD lc = cache + 0x24 * l;
      if (!*(const BYTE*)(DWORD_PTR)(lc + 0x20)) continue;
      DWORD pb = RD(lc), pe = RD(lc + 4);
      if (pe < pb || (pe - pb) % 16 || (pe - pb) / 16 > 100000) { g_uhWhy = "uh8-fp-shape"; rc = -1; break; }
      for (DWORD r = pb; r < pe && rc >= 0; r += 16) {
        DWORD a = RD(r), z = RD(r + 4);
        if (z < a || (z - a) % 8 || (z - a) / 8 > 100000) { g_uhWhy = "uh8-fp-shape"; rc = -1; break; }
        for (DWORD p = a; p < z; p += 8) {
          if (!In(win, RF(p), RF(p + 4))) { out++; continue; }
          in++; if (!UhPushF(p, dx, 6) || !UhPushF(p + 4, dz, 6)) { rc = -1; break; }
        }
      }
      if (rc >= 0 && in && !(UhPushF(lc + 0x10, dx, 6) && UhPushF(lc + 0x14, dz, 6) && UhPushF(lc + 0x18, dx, 6) && UhPushF(lc + 0x1C, dz, 6))) rc = -1;
    }
    if (rc >= 0 && in && out) { if (oneWay) { g_uhWhy = "uh8-fp-straddles"; rc = -1; } else g_uh.n = k0; }   // round trip: left whole
    if (rc >= 0 && in && !(out && !oneWay)) { plan[np++] = fp; g_uhLooseFps++; }
  }
  ReleaseSRWLockShared(&g_uhFpLock);
  qsort(plan, np, 4, UhCmp);
  AcquireSRWLockExclusive(&g_uhFpLock); g_uhFpPlan = plan; g_uhFpPlanN = np; GsLooseRecord(); ReleaseSRWLockExclusive(&g_uhFpLock);
  if (rc < 0) g_uh.n = n0;
  return rc;
}
static void UhLooseEnd() { AcquireSRWLockExclusive(&g_uhFpLock); free(g_uhFpPlan); g_uhFpPlan = NULL; g_uhFpPlanN = 0; ReleaseSRWLockExclusive(&g_uhFpLock); }

// ---- apply (inside Rt, routing lock held): 0 = done, -1 abort (g_uhWhy) ----
static int UhApplyBody(int dir);
static int UhApply(int dir) {
  if (!g_uh.on) return 0;
  if (g_uh.routes && (!UhRoutesSame() || !GsHeldSame())) { g_uhChanged++; g_uhWhy = "uh7-routes-changed"; Log("ERROR UH-7: a route was made or destroyed since the gate"); return -1; }
  if (g_uh.loose) AcquireSRWLockShared(&g_uhFpLock);   // no footprint destructor runs while the values are written
  int rc = UhApplyBody(dir);
  if (g_uh.loose) ReleaseSRWLockShared(&g_uhFpLock);
  return rc;
}
static int UhApplyBody(int dir) {
  if (g_uh.loose && g_uhFpDead) { g_uhChanged++; g_uhWhy = "uh8-fp-destroyed"; Log("ERROR UH-8: a planned footprint was freed since the gate"); return -1; }
  if (g_uh.loose && !GsLooseSame()) { g_uhChanged++; g_uhWhy = "uh8-cache-moved"; Log("ERROR UH-8: a planned footprint cache changed shape since the gate (G-613)"); return -1; }
  for (int i = 0; i < g_uh.n; i++) {
    const UhVal& x = g_uh.v[i];
    if (RD(x.addr) != (dir ? x.v1 : x.v0)) { g_uhChanged++; g_uhWhy = "uh-changed"; Log("ERROR UH: %s value at 0x%08lX changed since the gate (0x%08lX, planned 0x%08lX)", kUhKind[x.kind], x.addr, RD(x.addr), dir ? x.v1 : x.v0); return -1; }
  }
  for (int i = 0; i < g_uh.n; i++) RD(g_uh.v[i].addr) = dir ? g_uh.v[i].v0 : g_uh.v[i].v1;
  g_uh.dirDone[dir] = 1;
  for (int i = 0; i < g_uh.nm; i++) if (UhMapRekey(g_uh.m[i].map, dir ? 0u - g_uh.m[i].add : g_uh.m[i].add) < 0) { g_uhWhy = "uh3-memory"; return -1; }
  g_uh.mapDone[dir] = 1;
  return 0;
}
// verify after the run (sim thread): every value at its end value, every hash with the same content
static int UhVerify(int oneWay, int ranOk, int* slots) {
  if (!g_uh.on || !ranOk) return 0;
  int mis = 0;
  for (int i = 0; i < g_uh.n; i++, (*slots)++) {
    const UhVal& x = g_uh.v[i]; DWORD want = oneWay ? x.v1 : x.v0, now = RD(x.addr);
    if (now != want && ++mis <= 20) Log("MISMATCH holder %s at 0x%08lX old 0x%08lX new 0x%08lX", kUhKind[x.kind], x.addr, want, now);
  }
  for (int i = 0; i < g_uh.nm; i++, (*slots)++) {
    DWORD h1 = 0; int n = UhMapWalk(g_uh.m[i].map, oneWay ? g_uh.m[i].add : 0, &h1, 0, 0, 0, 0, NULL);
    if (n != g_uh.m[i].n || h1 != g_uh.m[i].h0) { if (++mis <= 20) Log("MISMATCH holder lot edge hash 0x%08lX: %d keys hash %08lX (gate %d, %08lX)", g_uh.m[i].map, n, h1, g_uh.m[i].n, g_uh.m[i].h0); }
  }
  return mis;
}
// rollback (routing lock held): every value back, hashes back by the directions applied
static int UhUndo() {
  if (!g_uh.on) return 1;
  int ok = 1, wrote = 0;
  for (int d = 1; d >= 0; d--) if (g_uh.mapDone[d]) { for (int i = 0; i < g_uh.nm; i++) if (UhMapRekey(g_uh.m[i].map, d ? g_uh.m[i].add : 0u - g_uh.m[i].add) < 0) ok = 0; g_uh.mapDone[d] = 0; }
  // only after a direction wrote: an abort before the first write leaves EA's values alone; a footprint freed since
  // the gate takes its values with it (its memory is not ours any more)
  const bool any = g_uh.dirDone[0] || g_uh.dirDone[1], dead = g_uh.loose && g_uhFpDead;
  if (g_uh.loose) AcquireSRWLockShared(&g_uhFpLock);
  if (any) for (int i = 0; i < g_uh.n; i++) if (!(dead && g_uh.v[i].kind == 6) && RD(g_uh.v[i].addr) != g_uh.v[i].v0) { RD(g_uh.v[i].addr) = g_uh.v[i].v0; wrote++; }
  if (g_uh.loose) ReleaseSRWLockShared(&g_uhFpLock);
  if (dead && any) Log("WARN UH-8 rollback: a planned footprint was freed; its polygon values were not written back");
  Log("UH rollback: %d values written back of %d, edge hashes %s", wrote, g_uh.n, ok ? "restored" : "NOT restored (memory)");
  return ok;
}

// ---- UH-4: the FrameDatabase consume switch ----

static volatile LONG g_uhFdWatch;   // 1 while a watcher waits for three publishes
static int UhFrameBlock() {
  if (!g_uhFrame) return 0;
  DWORD fd = RD(kUhFrameDbPP); if (!fd) return 0;
  if (g_uh.fdSet && g_uh.fd == fd) { g_uhFdHeld++; return 1; }   // still held from the last slide: keep EA's old value
  g_uh.fdOld = (DWORD)InterlockedExchange((volatile LONG*)(DWORD_PTR)(fd + 0xF8), 1);
  g_uh.fd = fd; g_uh.fdSet = 1; g_uhFdBlocks++;
  return 1;
}
static void UhFrameClear(const char* why) {
  if (!g_uh.fdSet) return;
  if (RD(kUhFrameDbPP) == g_uh.fd) InterlockedExchange((volatile LONG*)(DWORD_PTR)(g_uh.fd + 0xF8), (LONG)g_uh.fdOld);
  else g_uhFdLeft++;
  g_uh.fdSet = 0;
  if (g_verbose || g_uhFdBlocks <= 4) Log("UH-4: FrameDatabase consume %s (%s)", RD(kUhFrameDbPP) == g_uh.fd ? "released" : "left: the database is gone", why);
}
static DWORD WINAPI UhFrameWatch(LPVOID) {
  const DWORD fd = g_uh.fd; LONG w0 = (LONG)RD(fd + 0x6C); int seen = 0; DWORD t0 = GetTickCount(), logged = 0;
  while (g_uh.fdSet && RD(kUhFrameDbPP) == fd) {
    LONG w1 = (LONG)RD(fd + 0x6C);
    if (w1 != w0) { seen += ((w1 - w0) % 3 + 3) % 3; w0 = w1; }
    if (seen >= 3) break;
    DWORD el = GetTickCount() - t0;
    if (el / 10000 > logged) { logged = el / 10000; Log("UH-4: still waiting for sim frames after the slide (%d of 3 published, %lu s)", seen, el / 1000); }
    Sleep(1);
  }
  UhFrameClear(seen >= 3 ? "three frames published after the slide" : "world quit");
  InterlockedExchange(&g_uhFdWatch, 0);
  return 0;
}
// end of a run: a one-way PASS waits for post-slide frames, anything else releases now
static void UhFrameEnd(int keep) {
  if (!g_uh.fdSet) return;
  if (!keep) { UhFrameClear("run end"); return; }
  if (InterlockedExchange(&g_uhFdWatch, 1)) return;   // a watcher already waits (it counts from its own start)
  HANDLE t = CreateThread(NULL, 0, UhFrameWatch, NULL, 0, NULL);
  if (t) CloseHandle(t); else { InterlockedExchange(&g_uhFdWatch, 0); UhFrameClear("no watcher thread"); }
}

// ---- UH-5: the regional fog map, in pass V on the main thread ----

static const DWORD kUhFogMap = 0x1188;
static int UhFogShift(DWORD som, float dx, float dz) {
  DWORD map = som + kUhFogMap, bk = RD(map + 4), nb = RD(map + 8); int n = 0;
  if (!bk || !nb) return 0;
  if (nb > 0x10000) return -1;
  for (DWORD b = 0; b < nb; b++) for (DWORD q = RD(bk + 4 * b); q; q = RD(q + 0x40)) {
    if (++n > 0x10000) return -1;
    float x = RF(q + 0x10), z = RF(q + 0x18);
    if (!Exact(x, dx) || !Exact(z, dz)) return -2;
  }
  n = 0;
  for (DWORD b = 0; b < nb; b++) for (DWORD q = RD(bk + 4 * b); q; q = RD(q + 0x40)) {
    if (g_uh.nFog >= g_uh.capFog) {
      int c = g_uh.capFog ? g_uh.capFog * 2 : 32; UhRun::Fog* p = (UhRun::Fog*)realloc(g_uh.fog, (size_t)c * sizeof(UhRun::Fog));
      if (!p) return -3; g_uh.fog = p; g_uh.capFog = c;
    }
    UhRun::Fog& f = g_uh.fog[g_uh.nFog++]; f.node = q; f.k0 = RD(q); f.k1 = RD(q + 4); f.x = RD(q + 0x10); f.z = RD(q + 0x18);
    RF(q + 0x10) = Sh(RF(q + 0x10), dx); RF(q + 0x18) = Sh(RF(q + 0x18), dz); RD(q + 0x1C) = RD(q + 0x10);   // x copy as EA writes it
    n++;
  }
  return n;
}
// rollback: by key, only records still holding what a direction wrote
static int UhFogUndo(DWORD som) {
  if (!g_uh.nFog || !som) return 0;
  DWORD map = som + kUhFogMap, bk = RD(map + 4), nb = RD(map + 8); int n = 0;
  if (!bk || !nb || nb > 0x10000) return 0;
  for (DWORD b = 0; b < nb; b++) for (DWORD q = RD(bk + 4 * b); q; q = RD(q + 0x40))
    for (int i = 0; i < g_uh.nFog; i++) {
      const UhRun::Fog& f = g_uh.fog[i];
      if (f.node != q || f.k0 != RD(q) || f.k1 != RD(q + 4)) continue;
      RD(q + 0x10) = f.x; RD(q + 0x18) = f.z; RD(q + 0x1C) = f.x; n++; break;   // the first record of a node is its gate value
    }
  return n;
}

// ---- UH-6: Swarm effects ([Rebase] Effects), in pass V on the main thread, before the first model is written ----
// Every live effect: EffectsManager [0x11D2E50] -> world hash mgr+0x364 (buckets +0x368, count +0x36C; node key +0,
// world +4, next +8) -> per world the slot array [+0x30] indexed by the live (+0x50 / +0x54) and pending (+0x40 / +0x44)
// int vectors (0x91BB16, 0x91A76A). Effect (cVisualEffect, 0x280 bytes): transforms of 0x38 bytes with x +4, y +8, z +0xC
// and flags word +0 (bit 1 rotation); parent +0x60, source +0x98, target +0xD0, pair +0x108 / +0x140 (used while byte
// +0x27C); recompute copies +0x178 / +0x1B0 / +0x1E8 and the world point +0x24C..+0x254 = +0x60 o +0x98 (0x92E0C0, run by
// EffectsWorld_Update while +0x44 bit 2 is set, 0x91BC0A). Components [+0x220, +0x224), stride 0x58, pointer +0x38
// (0x92DA2D); the type is the interface vtable [comp]. Shifted in place (world space, kept across SetTransform):
//   Particles 0x103EDD0 (object = comp - 8): live list sentinel +0x1C (node next +0), count +0x24 (0x8FE234), node point
//     +0x14 / +0x1C; emitter +0xBC / +0xC4 and bbox +0xA0..+0xB4 (SetTransform 0x8F6900 moves the bbox by the emitter
//     delta, so both move together and the next SetTransform adds nothing), held point +0x138 / +0x140, world xf +0xC8.
//   Ribbon 0x103F9E8 (object = comp - 4): points +0x13C / +0x140 (12-byte x, y, z: 0x9086B1), head +0x6C / +0x74, bbox
//     +0x54..+0x68, world xf +0x84.
// Rewritten from the effect at its recompute (cached only): Sequence, Sound, Shake, Camera, Model, Screen, Game, Beam.
// Restarted (comp Stop(1) then Start(effect +0x3C), the arguments EA's 0x92CED0 / 0x92D9B0 pass, no message post): Meta-
// particles, FastParticles, Distribute (per-particle layouts not mapped), Decal (non-follow record inferred) and any
// unknown type; their world xf (and emitter) is shifted first so the restart spawns in the new frame. Visual only; one-way
// slides only. The source is shifted only while the parent transform is identity (top-level effects); a child effect's
// source is rewritten by its owner. Values that are not exact under the step are rounded and counted (visual only, never
// read by the sim [inferred]).
static int g_uhFx;
static long g_uhFxVe, g_uhFxParts, g_uhFxRibbon, g_uhFxRestart, g_uhFxInexact, g_uhFxChild, g_uhFxBackSkipped;
#define kUhFxMgrPP ATLAS_A(0x011D2E50)
#define kFxParticles ATLAS_A(0x0103EDD0)
#define kFxRibbon ATLAS_A(0x0103F9E8)
#define kFxNested ATLAS_A(0x01042528)
#define kFxBeam ATLAS_A(0x0103B9D8)
static const DWORD kFxCached[] = { 0x01040810, 0x01040B58, 0x01040A88, 0x0103BF20, 0x0103E408, 0x010405E0, 0x0103D428, 0x0103B9D8 };
static const struct { DWORD vt; int base; WORD f[4]; } kFxRestart[] = {
  { 0x0103E150, 0, { 0x40, 0x48, 0x140, 0x148 } },    // MetaParticles: xf +0x3C, emitter +0x140
  { 0x0103D2F8, -4, { 0x98, 0xA0, 0x88, 0x90 } },     // FastParticles: xf +0x94, emitter +0x88
  { 0x0103CD10, 0, { 0x68, 0x70, 0, 0 } },            // Distribute: xf +0x64
  { 0x0103C3D8, 0, { 0, 0, 0, 0 } },                  // Decal: restart re-places it
};
static struct { DWORD* ve; int n, cap; float dx, dz; int on; } g_uhFxDir[2];
static bool UhFxOnMain() { return GetCurrentThreadId() == RD(ATLAS_A(0x011D8A88)); }   // kMainIdP (rebase.cpp)
static bool (*g_uhIsMain)() = UhFxOnMain;
static DWORD UhFxMgrNow() { return RD(kUhFxMgrPP); }
static DWORD (*g_uhFxMgr)() = UhFxMgrNow;
static void UhFxF(DWORD a, float d) { float v = RF(a); if (d != 0.0f && !Exact(v, d)) g_uhFxInexact++; RF(a) = Sh(v, d); }
static void UhFxXZ(DWORD a, float dx, float dz) { UhFxF(a, dx); UhFxF(a + 8, dz); }   // x, then z 8 bytes on
static bool UhFxIdentity(DWORD xf) { return !(*(const WORD*)(DWORD_PTR)xf & 2) && RD(xf + 4) == 0 && RD(xf + 8) == 0 && RD(xf + 0xC) == 0; }
static void UhFxCall(DWORD comp, int slot, int arg) { ((void(__fastcall*)(DWORD, DWORD, int))(DWORD_PTR)RD(RD(comp) + 4 * slot))(comp, 0, arg); }
// one effect: < 0 shape
static int UhFxVe(DWORD ve, float dx, float dz, int restart) {
  bool src = UhFxIdentity(ve + 0x60);
  if (src) { UhFxXZ(ve + 0x9C, dx, dz); UhFxXZ(ve + 0x1B4, dx, dz); } else g_uhFxChild++;
  UhFxXZ(ve + 0x24C, dx, dz);
  if (*(const BYTE*)(DWORD_PTR)(ve + 0x27C)) { UhFxXZ(ve + 0x10C, dx, dz); UhFxXZ(ve + 0x144, dx, dz); }
  DWORD cb = RD(ve + 0x220), ce = RD(ve + 0x224); bool beam = false;
  if (ce < cb || (ce - cb) % 0x58 || (ce - cb) / 0x58 > 256) return -1;
  for (DWORD s = cb; s < ce; s += 0x58) {
    DWORD c = RD(s + 0x38); if (!c) continue;
    DWORD vt = RD(c);
    if (vt == kFxNested) continue;   // a child effect sits in the world lists itself
    if (vt == kFxBeam && !beam) { beam = true; UhFxXZ(ve + 0xD4, dx, dz); UhFxXZ(ve + 0x1EC, dx, dz); }   // only Beam reads the target (others: nullsub 0xB9C560)
    if (vt == kFxParticles) {
      DWORD o = c - 8, sent = o + 0x1C, n = RD(o + 0x24), k = 0;
      for (DWORD q = RD(sent); q && q != sent; q = RD(q)) { if (++k > n || k > 200000) return -2; UhFxXZ(q + 0x14, dx, dz); }
      UhFxXZ(o + 0xBC, dx, dz); UhFxXZ(o + 0xCC, dx, dz); UhFxXZ(o + 0x138, dx, dz);
      if (RF(o + 0xA0) <= RF(o + 0xAC)) { UhFxXZ(o + 0xA0, dx, dz); UhFxXZ(o + 0xAC, dx, dz); }
      g_uhFxParts += k; continue;
    }
    if (vt == kFxRibbon) {
      DWORD o = c - 4, pb = RD(o + 0x13C), pe = RD(o + 0x140);
      if (pe < pb || (pe - pb) % 12 || (pe - pb) / 12 > 100000) return -3;
      for (DWORD p = pb; p < pe; p += 12) UhFxXZ(p, dx, dz);
      UhFxXZ(o + 0x6C, dx, dz); UhFxXZ(o + 0x88, dx, dz);
      if (RF(o + 0x54) <= RF(o + 0x60)) { UhFxXZ(o + 0x54, dx, dz); UhFxXZ(o + 0x60, dx, dz); }
      g_uhFxRibbon++; continue;
    }
    bool cached = false; for (DWORD x : kFxCached) cached |= ATLAS_A(x) == vt;
    if (cached) continue;
    int base = 0; const WORD* f = NULL;
    for (const auto& r : kFxRestart) if (ATLAS_A(r.vt) == vt) { base = r.base; f = r.f; }
    if (f) for (int i = 0; i < 4; i += 2) if (f[i]) UhFxXZ(c + base + f[i], dx, dz);   // f[i + 1] = f[i] + 8 in every row
    if (restart) { UhFxCall(c, 3, 1); UhFxCall(c, 2, (int)RD(ve + 0x3C)); g_uhFxRestart++; }
  }
  RD(ve + 0x44) |= 4;   // EA's own dirty bit: the next update recomputes and re-sends every component transform
  g_uhFxVe++;
  return 0;
}
static int UhFxCmp(const void* a, const void* b) { DWORD x = *(const DWORD*)a, y = *(const DWORD*)b; return x < y ? -1 : x > y; }
// every live effect: win != NULL = those whose world point lies in it (recorded); win == NULL = those in rec only
static int UhFxWalk(DWORD mgr, const Win* win, float dx, float dz, int restart, int dir) {
  if (!mgr) return 0;
  DWORD bk = RD(mgr + 0x368), nb = RD(mgr + 0x36C); int n = 0;
  if (!bk || !nb || nb > 0x10000) return nb ? -10 : 0;
  auto& rec = g_uhFxDir[dir];
  for (DWORD b = 0; b < nb; b++) for (DWORD q = RD(bk + 4 * b); q; q = RD(q + 8)) {
    DWORD w = RD(q + 4); if (!w) continue;
    DWORD slots = RD(w + 0x30), ns = (RD(w + 0x34) - slots) / 4;
    for (int v = 0; v < 2; v++) {
      DWORD ib = RD(w + (v ? 0x40 : 0x50)), ie = RD(w + (v ? 0x44 : 0x54));
      if (ie < ib || (ie - ib) & 3 || (ie - ib) / 4 > 100000) return -11;
      for (DWORD i = ib; i < ie; i += 4) {
        DWORD idx = RD(i); if (idx >= ns) return -12;
        DWORD ve = RD(slots + 4 * idx); if (!ve) continue;
        if (win) {
          bool top = UhFxIdentity(ve + 0x60);
          float x = RF(ve + (top ? 0x9C : 0x24C)), z = RF(ve + (top ? 0xA4 : 0x254));
          if (!In(*win, x, z)) continue;
          if (rec.n >= rec.cap) { int c = rec.cap ? rec.cap * 2 : 256; DWORD* p = (DWORD*)realloc(rec.ve, (size_t)c * 4); if (!p) return -13; rec.ve = p; rec.cap = c; }
          rec.ve[rec.n++] = ve;
        } else if (!bsearch(&ve, rec.ve, rec.n, 4, UhFxCmp)) continue;
        int e = UhFxVe(ve, dx, dz, restart); if (e < 0) return e;
        n++;
      }
    }
  }
  return n;
}
// pass V start of a direction (main thread)
static int UhFxApply(const Win& win, float dx, float dz, int dir, int oneWay) {
  if (!g_uhFx || g_uhFxDir[dir].on) return 0;
  auto& rec = g_uhFxDir[dir]; rec.dx = dx; rec.dz = dz; rec.on = 1;   // marked first: a walk that stops midway is undone too
  const bool quiet = oneWay && GsFxQuiet(1);   // G-610: no Distribute stop message while its component restarts
  int n = UhFxWalk(g_uhFxMgr(), &win, dx, dz, oneWay, dir);
  if (quiet) GsFxQuiet(0);
  qsort(rec.ve, rec.n, 4, UhFxCmp);
  if (n >= 0 && (g_verbose || dir == 0)) Log("UH-6 dir %d: effects shifted %d (particles %ld, ribbons %ld, restarted %ld, child sources left to their owner %ld, rounded %ld)", dir, n, g_uhFxParts, g_uhFxRibbon, g_uhFxRestart, g_uhFxChild, g_uhFxInexact);
  return n;
}
// rollback: the inverse step on the recorded effects, newest direction first; only on the main thread (the lists are
// main-thread state); on the sim fallback they are left shifted (visual only, counted)
static void UhFxUndo(int oneWay) {
  const bool mainThread = g_uhIsMain();
  for (int d = 1; d >= 0; d--) {
    auto& rec = g_uhFxDir[d]; if (!rec.on) continue;
    if (!mainThread) { g_uhFxBackSkipped += rec.n; Log("WARN UH-6 rollback: %d effects left shifted (rollback on the sim thread; visual only)", rec.n); }
    else { int n = UhFxWalk(g_uhFxMgr(), NULL, -rec.dx, -rec.dz, oneWay, d); Log("UH-6 rollback dir %d: effects shifted back %d", d, n); }
    rec.on = 0;
  }
}
static void UhFxFree() { for (auto& r : g_uhFxDir) { free(r.ve); memset(&r, 0, sizeof r); } }

// ---- the unmapped list (rebase.cpp Unmapped): entries UH covers, and what is left of them ----
// kUnmapped: 1 routing, 2 FrameDatabase, 3 effects, 4 scene maps
static bool UhCovers(int i) {
  if (i == 1) return g_uhTree && g_uhLot && g_uhRoute && g_uhLoose && g_uhFpComplete;
  if (i == 2) return g_uhFrame != 0;
  if (i == 4) return g_uhScene != 0;
  if (i == 3) return g_uhFx != 0;
  return false;
}
static const char* UhLeft(int i) {
  if (i == 3) return "effects: MetaParticles, FastParticles, Distribute, Decal and unknown component types are restarted in the new frame, not shifted (visual only)";
  if (i == 4) return "scene maps: SpeedTree cluster per-tree data +0x210 taken as cluster-local [inferred] (draw path not read)";
  if (i == 1) return NULL;
  return NULL;
}
static void GsCounters(const char* when);   // rebase-gaps.inl
static void UhCounters(const char* when) {
  GsCounters(when);
  if (!g_uhTree && !g_uhLot && !g_uhFrame && !g_uhScene && !g_uhFx && !g_uhRoute && !g_uhLoose) return;
  if (g_uhRoute || g_uhLoose) Log("UH-7/8 counters at %s: routes %ld, route points %ld, loose footprints %ld (registry %d)", when, g_uhRoutes, g_uhRoutePts, g_uhLooseFps, g_uhFpN);
  if (g_uhFx) Log("UH-6 counters at %s: effects %ld, particles %ld, ribbons %ld, restarted %ld, child sources %ld, rounded %ld, left shifted by a sim-thread rollback %ld", when, g_uhFxVe, g_uhFxParts, g_uhFxRibbon, g_uhFxRestart, g_uhFxChild, g_uhFxInexact, g_uhFxBackSkipped);
  Log("UH counters at %s: runs %ld, refused %ld, trees %ld, footprints %ld, polygon points %ld, lot entries %ld, portals %ld, edge keys %ld, fog records %ld, frame blocks %ld (held %ld, left %ld), changed %ld",
      when, g_uhRuns, g_uhRefused, g_uhTrees, g_uhFps, g_uhPts, g_uhEntries, g_uhPortals, g_uhKeys, g_uhFog, g_uhFdBlocks, g_uhFdHeld, g_uhFdLeft, g_uhChanged);
}

// ---- EA calls and the sites UH relies on (capstone, Steam 1.67 copy, 2026-11-27): a differing byte turns UH off ----
static DWORD EaFpLevels(DWORD fp) { return ((DWORD(__fastcall*)(void*, void*))(DWORD_PTR)RD(RD(fp)))((void*)(DWORD_PTR)fp, 0); }
static void EaLotW2L(DWORD l, float* o) { ((void(__fastcall*)(void*, void*, float*))(DWORD_PTR)ATLAS_A(0x00AB2F00))((void*)(DWORD_PTR)l, 0, o); }
static void EaLotL2W(DWORD l, float* o) { ((void(__fastcall*)(void*, void*, float*))(DWORD_PTR)ATLAS_A(0x00AB2E30))((void*)(DWORD_PTR)l, 0, o); }
static void EaPlannerFlush(DWORD p) { ((void(__fastcall*)(void*, void*))(DWORD_PTR)ATLAS_A(0x00627100))((void*)(DWORD_PTR)p, 0); }
static const struct { DWORD a; BYTE n; BYTE b[16]; const char* what; } kUhShape[] = {
  { 0x00593550, 12, { 0x0F, 0xB6, 0x44, 0x24, 0x04, 0x81, 0xC1, 0xF8, 0x00, 0x00, 0x00, 0x87 }, "UH-4 consume switch 0x593550: xchg [this+0xF8]" },
  { 0x00693796, 8, { 0x8B, 0x87, 0xF8, 0x00, 0x00, 0x00, 0x85, 0xC0 }, "UH-4 consume skips while +0xF8 is set" },
  { 0x00593633, 3, { 0x89, 0x46, 0x6C }, "UH-4 publish writes the write index +0x6C" },
  { 0x00627100, 12, { 0x83, 0xEC, 0x0C, 0x53, 0x8B, 0x59, 0x4C, 0x56, 0x8B, 0x33, 0x85, 0xF6 }, "UH-1 planner pin / unpin flush 0x627100 (lot hash +0x4C)" },
  { 0x00627E2E, 6, { 0x8B, 0x80, 0x90, 0x01, 0x00, 0x00 }, "UH-1 lot hash next +0x190" },
  { 0x0066465E, 6, { 0xC7, 0x06, 0x94, 0xD9, 0xFE, 0x00 }, "UH-1 tree vtable 0xFED994" },
  { 0x00628B8E, 6, { 0xC7, 0x06, 0xC0, 0xC0, 0xFE, 0x00 }, "UH-1 internal node vtable 0xFEC0C0" },
  { 0x006643FA, 12, { 0x8B, 0x1E, 0x8B, 0x76, 0x04, 0x90, 0x3B, 0x1A, 0x75, 0x05, 0x3B, 0x72 }, "UH-2 footprint hash key u64 +0" },
  { 0x0080E130, 12, { 0x8B, 0x51, 0x34, 0x8B, 0xC2, 0xC1, 0xE8, 0x1A, 0xA8, 0x1F, 0x76, 0x23 }, "UH-2 footprint lot count bits 26-30 of +0x34" },
  { 0x00AB2F00, 12, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x20, 0x8D, 0x04, 0x24 }, "UH-3 world-to-lot builder 0xAB2F00" },
  { 0x00AB2E30, 12, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x20, 0x8D, 0x04, 0x24 }, "UH-3 lot-to-world builder 0xAB2E30" },
  { 0x00AB2C8E, 8, { 0xF3, 0x0F, 0x10, 0x81, 0xA0, 0x01, 0x00, 0x00 }, "UH-3 builders read lot+0x1A0" },
  { 0x00AB2D14, 7, { 0x0F, 0x28, 0x81, 0x90, 0x01, 0x00, 0x00 }, "UH-3 builders read lot+0x190" },
  { 0x006211B8, 6, { 0x8B, 0x97, 0x90, 0x00, 0x00, 0x00 }, "UH-3 entry rooms +0x90" },
  { 0x006FE8C0, 6, { 0x8B, 0x91, 0x8C, 0x11, 0x00, 0x00 }, "UH-5 fog map buckets SOM+0x118C" },
  { 0x00701F85, 6, { 0x81, 0xC1, 0x88, 0x11, 0x00, 0x00 }, "UH-5 fog writer map SOM+0x1188" },
  { 0x00753819, 6, { 0x89, 0x35, 0xC4, 0x40, 0x1D, 0x01 }, "UH-7 RouteManager global 0x11D40C4" },
  { 0x0075377C, 6, { 0x8D, 0x46, 0x38, 0x89, 0x40, 0x04 }, "UH-7 route list head +0x38" },
  { 0x0074E3A7, 5, { 0xE8, 0x44, 0x33, 0xD9, 0xFF }, "UH-7 register takes R+8 with EA's lock 0x4E16F0" },
  { 0x0080EEE3, 6, { 0xC7, 0x06, 0xE8, 0x0A, 0x02, 0x01 }, "UH-8 footprint base vtable 0x1020AE8 in the base ctor" },
  { 0x00720DBF, 5, { 0xA3, 0x50, 0x2E, 0x1D, 0x01 }, "UH-6 EffectsManager global 0x11D2E50" },
  { 0x009173CF, 6, { 0xC7, 0x86, 0x68, 0x03, 0x00, 0x00 }, "UH-6 world hash buckets mgr+0x368" },
  { 0x0091BB16, 6, { 0x8B, 0x7B, 0x50, 0x3B, 0x7B, 0x54 }, "UH-6 live effect index vector +0x50" },
  { 0x0091A76A, 6, { 0x8B, 0x46, 0x40, 0x3B, 0x46, 0x44 }, "UH-6 pending effect index vector +0x40" },
  { 0x0091BC0A, 5, { 0xE8, 0xB1, 0x24, 0x01, 0x00 }, "UH-6 update recomputes a dirty effect 0x92E0C0" },
  { 0x0092DA2D, 12, { 0x8B, 0xBE, 0x20, 0x02, 0x00, 0x00, 0x8B, 0x9E, 0x24, 0x02, 0x00, 0x00 }, "UH-6 effect components +0x220 / +0x224" },
  { 0x0092DA15, 3, { 0x89, 0x6E, 0x3C }, "UH-6 Start keeps its argument at +0x3C" },
  { 0x008FE234, 3, { 0x8D, 0x5E, 0x1C }, "UH-6 Particles live list sentinel +0x1C" },
  { 0x008FD2F8, 7, { 0xC7, 0x40, 0x08, 0xD0, 0xED, 0x03, 0x01 }, "UH-6 Particles interface vtable at +8" },
  { 0x00907AD9, 7, { 0xC7, 0x40, 0x04, 0xE8, 0xF9, 0x03, 0x01 }, "UH-6 Ribbon interface vtable at +4" },
  { 0x009086B1, 6, { 0x8D, 0xBE, 0x3C, 0x01, 0x00, 0x00 }, "UH-6 Ribbon points +0x13C" },
};
#define kUhArrayVt ATLAS_A(0x00FF99D8)   // SceneModelArray (ctor 0x6F9A10, +0x20 = 0x6F80A0 ignores the matrix): derived, not in V
// UH-8 footprint registry entries (EntryHook: 8 bytes compared, the first 5..7 moved)
static const BYTE kUhCtor8[8] = { 0x53, 0x56, 0x57, 0x8B, 0xF1, 0xE8, 0x46, 0x8B }, kUhFree8[8] = { 0x83, 0xEC, 0x08, 0x56, 0x8B, 0xF1, 0x83, 0x7E }, kUhDtor8[8] = { 0x56, 0x57, 0x8B, 0xF9, 0x8D, 0x77, 0x24, 0x8B };
extern "C" bool AtlasGateRebaseUh() {
  AtlasGate g; AtlasGateBegin(&g, "rebase UH", 0);
  for (const auto& s : kUhShape) AtlasGateShape(&g, s.a, 0, s.b, s.n, s.what);
  AtlasGateShape(&g, 0x0080EED0, 0, kUhCtor8, 8, "UH-8 footprint ctor entry");
  AtlasGateShape(&g, 0x0080F2F0, 0, kUhFree8, 8, "UH-8 footprint free entry");
  AtlasGateShape(&g, 0x00807AA0, 0, kUhDtor8, 8, "UH-8 footprint dtor entry");
  return AtlasGateEnd(&g);
}
// Boot: switches read back, sites checked; any mismatch turns every UH part off
static void UhBoot(const wchar_t* ini, bool (*readable)(DWORD, SIZE_T)) {
  g_uhTreeVt = kUhTreeVt;   // the edition's address (also the static default)
  g_uhTree = (int)GetPrivateProfileIntW(L"Rebase", L"WorldLotTree", 0, ini) == 1;
  g_uhLot = (int)GetPrivateProfileIntW(L"Rebase", L"LotEntries", 0, ini) == 1;
  g_uhFrame = (int)GetPrivateProfileIntW(L"Rebase", L"FrameBlock", 0, ini) == 1;
  g_uhScene = (int)GetPrivateProfileIntW(L"Rebase", L"SceneMaps", 0, ini) == 1;
  g_uhFx = (int)GetPrivateProfileIntW(L"Rebase", L"Effects", 0, ini) == 1;
  g_uhRoute = (int)GetPrivateProfileIntW(L"Rebase", L"RoutePaths", 0, ini) == 1;
  g_uhLoose = (int)GetPrivateProfileIntW(L"Rebase", L"LooseFootprints", 0, ini) == 1;
  if (AtlasEdition() == kAtlasEdEa169 && !AtlasGateRebaseUh()) g_uhTree = g_uhLot = g_uhFrame = g_uhScene = g_uhFx = g_uhRoute = g_uhLoose = 0;   // stands down whole
  int n = (int)(sizeof kUhShape / sizeof kUhShape[0]), ok = 0; const char* first = NULL;
  for (int i = 0; i < n; i++) { bool m = readable(ATLAS_A(kUhShape[i].a), kUhShape[i].n) && !AtlasShapeCmp(kUhShape[i].a, 0, kUhShape[i].b, kUhShape[i].n); ok += m; if (!m && !first) first = kUhShape[i].what; }
  if (ok != n && (g_uhTree || g_uhLot || g_uhFrame || g_uhScene || g_uhFx || g_uhRoute || g_uhLoose)) { Log("UH off: site %d/%d, first mismatch: %s", ok, n, first); g_uhTree = g_uhLot = g_uhFrame = g_uhScene = g_uhFx = g_uhRoute = g_uhLoose = 0; }
  if (g_uhLoose) {   // UH-8 registry: all three hooks, before the first world load, or the part stays off
    const BYTE* const kCtor = kUhCtor8; const BYTE* const kFree = kUhFree8; const BYTE* const kDtor = kUhDtor8;
    const bool early = g_loadHookOn && g_loadResets == 0;
    int a = early ? EntryHook(0x0080EED0, kCtor, 5, UhFpOnCtor, NULL) : 0;
    int b = a == 1 ? EntryHook(0x0080F2F0, kFree, 6, UhFpOnFree, NULL) : 0;
    int c = b == 1 ? EntryHook(0x00807AA0, kDtor, 7, UhFpOnDtor, NULL) : 0;
    g_uhFpComplete = a == 1 && b == 1 && c == 1;
    // shortcut: a hook left in after a later one fails only adds or marks registry entries (harmless); unhook on failure if it ever matters
    if (!g_uhFpComplete) { Log("UH-8 off: footprint registry hooks %d %d %d (before the first world load: %d)", a, b, c, early ? 1 : 0); g_uhLoose = 0; }
  }
  g_fpLevels = EaFpLevels; g_lotW2L = EaLotW2L; g_lotL2W = EaLotL2W; g_plannerFlush = EaPlannerFlush;
  GsBoot(ini, readable);   // gap sweep switches (rebase-gaps.inl)
  Log("UH: WorldLotTree=%d LotEntries=%d FrameBlock=%d SceneMaps=%d Effects=%d RoutePaths=%d LooseFootprints=%d, sites %d/%d (one-way slides stay refused while any other holder is unmapped)", g_uhTree, g_uhLot, g_uhFrame, g_uhScene, g_uhFx, g_uhRoute, g_uhLoose, ok, n);
}
