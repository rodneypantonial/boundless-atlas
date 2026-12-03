// Live rebase R-8, the terrain tables (docs/022 §8.8.14), included by rebase.cpp after rebase-p3.inl. [Rebase]
// TerrainSlide=0 (default off; needs Enable=1, CellKeys=1 and GridKeys=1). Active only for a step of whole terrain
// cells (256 m on both axes); any other step runs as R-7 (cell x / z only) and a one-way slide stays refused.
//
// Holders [verified, capstone on the Steam 1.67 copy, 2026-11-27, unless marked]; WM = [0x11ECBC4], owner = WM+0x58
// (vtable 0x107A664, the R-7 cell owner), TD = owner+0x64 = WM+0x54, rn = WM+0x5C (road network):
//   cells      +0xC / +0x10 centre, +0x40..+0x4C rect (ints, pass T slots beside R-7's +4 / +8)
//   cell +0x6C Terrain/SceneModel (vtable 0xFF97F8, slot +0x20 = 0x6F51C0, the writer pass V uses): translation
//              (cx, 0, cz) +0xB0 / +0xB8 rewritten through that writer; not in the scene object manager's list
//   cell +0x70 physics shape clone, added by PhysicsWorld_AddShape 0x686ED0 -> 0x6823E0 (realm vector): pass P moves it
//   owner +0xB0 slot grid of cell pointers, cols +0xC0, rows +0xC4, cell 0x100 (+0xC8), no origin: rotated by whole cells
//   owner +0x148..+0x154 pending dirty rect (ints): shifted when not empty
//   TD +0xAC  0x70-byte cell descriptors, paired with the slot grid by index (0xC80300) and pointed at by the TD+0xBC
//              grid (cols +0xCC, rows +0xD0, 1:1 in EA worlds): contents rotated in place (slot i stays desc + 0x70 i,
//              so the grid needs nothing), then +0 / +4 x, z (ints), +0x10 / +0x14 centre (floats), +0x20 / +0x28 the
//              frame the kd-trees +0x30 / +0x34 are local to (0xC6CA0C subtracts it), and the +0x38 shape's copy +0x10
//              / +0x18 (that shape is not in the physics world, 0xC2A840)
//   TD +0x08   height map: must be absent (load mode TD+0x1C = 1); a live map (edit modes, EA's leak) refuses
//   TD +0x64   type map (when TD+0xA8): dword per 4 m block at +0x94, uniform byte per block at +0x74, stride +0x6C;
//              the 16-byte pool needs nothing
//   TD +0x0C   blend map (vtable 0x1076334): dword per 16 m tile (tw +0x10, th +0x14) in every layer of the three
//              vectors +0x1C, +0x2C, +0x3C (paint, world builder, brush); refused while the paint pager holds the map
//   rn +0x1C   16-byte terrain road records per descriptor index (0xB775F0); EA rebuilds them (pass T marks them dirty)
//   rn +0xC0   u64 keys whose low half is a descriptor index (0xB7D7B0 -> 0xC29EB0(lo)) [inferred]: remapped only with
//              InferredSlots=1, else a one-way slide counts them unmapped
//   G = routing world + 0x8C (pass Rt, under the routing lock): u16 cells +0x1C (W +0x04 with the padding column, H
//              +0x08), the layer grids G+0x7A0 (+0x10 / +0x20: vectors of byte grids W x H), shorelineMap values
//              node +0x18 / +0x1C (cell index or -1), the reverse map G+0x48 (+0x14 chunk key, +0x18 / +0x1C cells),
//              the lot shorelines G+0x64 (vector of cells at node +0x18), the body seeds G+0x39C + 8 id, the footprint
//              polygons G+0x7D0 (16-byte points at node +0x20, x +0, z +8 [inferred]: only with InferredSlots=1)
//   site H     0xC82E6B in 0xC825F0: the 0xB2D882 key from the stack copies of the centre; with the centre moved the
//              stub subtracts the terrain shift (R-7 site table entry 7, installed with the others when TerrainSlide=1)
//
// Exactness: every move is a rotation by whole elements or an integer / exact float add, undone by its inverse, so a
// round trip is the identity (hashed, `terrain bytes:` line). A one-way slide moves the kept part exactly as a world
// built at the shifted origin; the cells that leave the window wrap into the entered strip with the meshes, kd-trees and
// resource keys of the place they left. EA has no empty cell and no strip loader, so the entered strip has no source:
// HARD STOP, one-way slides stay refused while TerrainSlide is the only mapping (`terrain entered strip` in the
// unmapped list). Household Sims: terrain is world data; nothing near a household Sim differs after a round trip.

static int g_terrainSlide;     // [Rebase] TerrainSlide


struct TtState {
  DWORD owner, td, rn, G, blend; int cols, rows;
  DWORD vec, desc, recs; int nRecs; DWORD keys; int nKeys;
  DWORD tIdx, tUni; int tStride, tRows;            // type map (0 = none)
  DWORD lay[64]; int nLay, tw, th;                 // blend layer tables
  DWORD model[1024]; DWORD mox[1024], moz[1024]; int nModel;
  int gw, gh; DWORD gLay[32]; int nGLay;           // G
  int tabDone[2], gridDone[2], s0[2];   // s0: g_ttShift at the gate
  DWORD hash0;
};
static TtState g_tt;
static LONG g_ttRuns, g_ttRefused, g_ttApplied, g_ttUndone, g_ttDiffer;

static void* TtBuf(size_t n) { static BYTE* b; static size_t cap; if (n > cap) { free(b); b = (BYTE*)malloc(n); cap = b ? n : 0; } return b; }
// rotate a w x h grid of esz-byte elements by (sx, sz) elements; 0 = no memory
static int TtRot(DWORD base, int esz, int w, int h, int sx, int sz) {
  if (!base || w <= 0 || h <= 0 || (!sx && !sz)) return 1;
  const size_t n = (size_t)w * h * esz; BYTE* tmp = (BYTE*)TtBuf(n); if (!tmp) return 0;
  BYTE* t = (BYTE*)(DWORD_PTR)base; memcpy(tmp, t, n);
  const int ax = ((sx % w) + w) % w, az = ((sz % h) + h) % h;
  for (int z = 0; z < h; z++) for (int x = 0; x < w; x++)
    memcpy(t + ((size_t)((z + az) % h) * w + (x + ax) % w) * esz, tmp + ((size_t)z * w + x) * esz, esz);
  return 1;
}
static DWORD TtFnv(DWORD h, DWORD p, size_t n) { const BYTE* b = (const BYTE*)(DWORD_PTR)p; for (size_t i = 0; b && i < n; i++) h = (h ^ b[i]) * 16777619u; return h; }
static int TtVecN(DWORD at, int esz) { DWORD b = RD(at), e = RD(at + 4); return b && e >= b && !((e - b) % esz) ? (int)((e - b) / esz) : (b || e ? -1 : 0); }

// in-order walk of an EASTL rbtree (root = anchor + 8, right +0, left +4); fn(node) per node. -1 shape
template <class F> static int TtWalk(DWORD anchor, F fn) {
  DWORD stack[128]; int sp = 0, n = 0; DWORD q = RD(anchor + 8);
  while (q || sp) {
    while (q) { if (sp >= 128) return -1; stack[sp++] = q; q = RD(q + 4); }
    q = stack[--sp]; fn(q);
    if (++n > 10000000) return -1;
    q = RD(q);
  }
  return n;
}
static void TtAddIdx(DWORD a, int d) { if (RD(a) != 0xFFFFFFFF) RD(a) += (DWORD)d; }

// ---- G (pass Rt, routing lock held) ----
static int TtGrid(DWORD G, int rw, float dx, float dz) {
  if (!g_tt.owner) return 0;   // empty state: no gate passed, so no G layers were listed
  const int W = g_tt.gw, H = g_tt.gh, cx = (int)dx / 4, cz = (int)dz / 4, dC = cz * W + cx;
  const DWORD addKey = (DWORD)(((int)dz / 32) * rw + (int)dx / 32) << 16;
  if (!TtRot(RD(G + 0x1C), 2, W, H, cx, cz)) return 0;
  for (int i = 0; i < g_tt.nGLay; i++) if (!TtRot(g_tt.gLay[i], 1, W, H, cx, cz)) return 0;
  if (TtWalk(G + 0x30, [&](DWORD q) { TtAddIdx(q + 0x18, dC); TtAddIdx(q + 0x1C, dC); }) < 0) return 0;
  if (TtWalk(G + 0x4C, [&](DWORD q) { RD(q + 0x14) += addKey; TtAddIdx(q + 0x18, dC); TtAddIdx(q + 0x1C, dC); }) < 0) return 0;
  if (TtWalk(G + 0x68, [&](DWORD q) { for (DWORD p = RD(q + 0x18), e = RD(q + 0x1C); p && p < e; p += 4) TtAddIdx(p, dC); }) < 0) return 0;
  for (int i = 0; i < 128; i++) if (RD(G + 0x39C + 8 * i + 4)) TtAddIdx(G + 0x39C + 8 * i, dC);
  if (g_inferred && TtWalk(G + 0x7D4, [&](DWORD q) { for (DWORD p = RD(q + 0x20), e = RD(q + 0x24); p && p < e; p += 16) { RF(p) = Sh(RF(p), dx); RF(p + 8) = Sh(RF(p + 8), dz); } }) < 0) return 0;
  return 1;
}
static DWORD TtGridHash(DWORD G) {
  DWORD h = 2166136261u; const int W = g_tt.gw, H = g_tt.gh;
  h = TtFnv(h, RD(G + 0x1C), (size_t)W * H * 2);
  for (int i = 0; i < g_tt.nGLay; i++) h = TtFnv(h, g_tt.gLay[i], (size_t)W * H);
  TtWalk(G + 0x30, [&](DWORD q) { h = TtFnv(h, q + 0x10, 16); });
  TtWalk(G + 0x4C, [&](DWORD q) { h = TtFnv(h, q + 0x10, 16); });
  TtWalk(G + 0x68, [&](DWORD q) { DWORD b = RD(q + 0x18), e = RD(q + 0x1C); if (b && e > b) h = TtFnv(h, b, e - b); });
  h = TtFnv(h, G + 0x39C, 128 * 8);
  if (g_inferred) TtWalk(G + 0x7D4, [&](DWORD q) { DWORD b = RD(q + 0x20), e = RD(q + 0x24); if (b && e > b) h = TtFnv(h, b, e - b); });
  return h;
}

// ---- the tables (end of pass T, one slice) ----
static void TtModels(float sx, float sz) {   // sx, sz: the shift the models must stand at (relative to the gate)
  for (int i = 0; i < g_tt.nModel; i++) {
    DWORD m = g_tt.model[i];
    __declspec(align(16)) float mm[16]; memcpy(mm, (const void*)(DWORD_PTR)(m + 0x80), 64);
    mm[12] = Sh(Flt(g_tt.mox[i]), sx); mm[14] = Sh(Flt(g_tt.moz[i]), sz);
    if (g_modelWrite) g_modelWrite(m, mm);
  }
}
static int TtTables(float dx, float dz) {
  // empty state (no gate passed, e.g. a refused gate): nothing to move; the owner read below would be a null read (TtTables+0xC6)
  if (!g_tt.owner) return 0;
  const int sx = (int)dx / 256, sz = (int)dz / 256, n = g_tt.cols * g_tt.rows;
  if (!TtRot(g_tt.vec, 4, g_tt.cols, g_tt.rows, sx, sz) || !TtRot(g_tt.desc, 0x70, g_tt.cols, g_tt.rows, sx, sz)) return 0;
  for (int i = 0; i < n; i++) {
    DWORD d = g_tt.desc + 0x70 * i;
    RD(d) += (DWORD)(int)dx; RD(d + 4) += (DWORD)(int)dz;
    RF(d + 0x10) = Sh(RF(d + 0x10), dx); RF(d + 0x14) = Sh(RF(d + 0x14), dz);
    RF(d + 0x20) = Sh(RF(d + 0x20), dx); RF(d + 0x28) = Sh(RF(d + 0x28), dz);
    DWORD s = RD(d + 0x38); if (s) { RF(s + 0x10) = Sh(RF(s + 0x10), dx); RF(s + 0x18) = Sh(RF(s + 0x18), dz); }
  }
  if (g_tt.nRecs && !TtRot(g_tt.recs, 16, g_tt.cols, g_tt.rows, sx, sz)) return 0;
  if (g_inferred) for (int i = 0; i < g_tt.nKeys; i++) {
    DWORD k = g_tt.keys + 8 * i, lo = RD(k);
    if (lo < (DWORD)n) RD(k) = (DWORD)((((int)(lo / g_tt.cols) + sz) % g_tt.rows + g_tt.rows) % g_tt.rows * g_tt.cols + (((int)(lo % g_tt.cols) + sx) % g_tt.cols + g_tt.cols) % g_tt.cols);
  }
  if (g_tt.tIdx && (!TtRot(g_tt.tIdx, 4, g_tt.tStride, g_tt.tRows, (int)dx / 4, (int)dz / 4) || !TtRot(g_tt.tUni, 1, g_tt.tStride, g_tt.tRows, (int)dx / 4, (int)dz / 4))) return 0;
  for (int i = 0; i < g_tt.nLay; i++) if (!TtRot(g_tt.lay[i], 4, g_tt.tw, g_tt.th, (int)dx / 16, (int)dz / 16)) return 0;
  DWORD r = g_tt.owner + 0x148;
  if (RD(r + 8) != RD(r) && RD(r + 0xC) != RD(r + 4)) { RD(r) += (DWORD)(int)dx; RD(r + 4) += (DWORD)(int)dz; RD(r + 8) += (DWORD)(int)dx; RD(r + 0xC) += (DWORD)(int)dz; }
  g_ttShift[0] += (int)dx; g_ttShift[1] += (int)dz;
  TtModels((float)(g_ttShift[0] - g_tt.s0[0]), (float)(g_ttShift[1] - g_tt.s0[1]));
  return 1;
}
static DWORD TtHash() {
  const int n = g_tt.cols * g_tt.rows; DWORD h = 2166136261u;
  h = TtFnv(h, g_tt.vec, (size_t)n * 4); h = TtFnv(h, g_tt.desc, (size_t)n * 0x70);
  for (int i = 0; i < n; i++) { DWORD s = RD(g_tt.desc + 0x70 * i + 0x38); if (s) h = TtFnv(h, s + 0x10, 12); }
  h = TtFnv(h, g_tt.recs, (size_t)g_tt.nRecs * 16); h = TtFnv(h, g_tt.keys, (size_t)g_tt.nKeys * 8);
  if (g_tt.tIdx) { h = TtFnv(h, g_tt.tIdx, (size_t)g_tt.tStride * g_tt.tRows * 4); h = TtFnv(h, g_tt.tUni, (size_t)g_tt.tStride * g_tt.tRows); }
  for (int i = 0; i < g_tt.nLay; i++) h = TtFnv(h, g_tt.lay[i], (size_t)g_tt.tw * g_tt.th * 4);
  h = TtFnv(h, g_tt.owner + 0x148, 16);
  for (int i = 0; i < g_tt.nModel; i++) h = TtFnv(h, g_tt.model[i] + 0x80, 64);
  if (g_tt.G) h ^= TtGridHash(g_tt.G) * 31u;
  return h;
}

// ---- the gate: shapes checked before anything is written; 0 = go (active or not), < 0 = refused ----
static int TtCmp(const void* a, const void* b) { DWORD x = *(const DWORD*)a, y = *(const DWORD*)b; return x < y ? -1 : x > y; }
static bool TtIn(const DWORD* s, int n, DWORD p) { return n > 0 && bsearch(&p, s, n, 4, TtCmp) != NULL; }
static const char* g_ttWhy;
#define TT_NO(w) do { g_ttWhy = (w); return -1; } while (0)
static int TtShape(DWORD owner, DWORD wm, DWORD G, const Win& win, const Item* P, int nP, const Item* V, int nV) {
  TtState& t = g_tt;
  if (!owner || !Readable(owner, 0x1B0) || RD(owner) != kCellOwnerVt || RD(owner + 0xC8) != 0x100) TT_NO("r8-owner-shape");
  t.owner = owner; t.cols = (int)RD(owner + 0xC0); t.rows = (int)RD(owner + 0xC4);
  const int n = t.cols * t.rows;
  if (t.cols <= 0 || t.rows <= 0 || t.cols > 64 || t.rows > 64 || TtVecN(owner + 0xB0, 4) != n) TT_NO("r8-slot-grid");
  t.vec = RD(owner + 0xB0);
  t.td = RD(owner + 0x64);
  if (!t.td || t.td != RD(wm + 0x54) || !Readable(t.td, 0xD4) || RD(t.td) != ATLAS_A(0x01076B0C)) TT_NO("r8-terraindata-shape");
  if (RD(t.td + 0x08) || *(volatile BYTE*)(DWORD_PTR)(t.td + 0x1C) != 1) TT_NO("r8-heights-live");
  if ((int)RD(t.td + 0xCC) != t.cols || (int)RD(t.td + 0xD0) != t.rows || TtVecN(t.td + 0xAC, 0x70) != n || TtVecN(t.td + 0xBC, 4) != n) TT_NO("r8-descriptor-count");
  t.desc = RD(t.td + 0xAC);
  if (!Readable(t.desc, (SIZE_T)n * 0x70)) TT_NO("r8-descriptor-count");
  for (int i = 0; i < n; i++) if (RD(RD(t.td + 0xBC) + 4 * i) != t.desc + 0x70 * i) TT_NO("r8-grid-not-one-to-one");
  // cells: in the window, size 256, their scene model ours to write (not in V's list), their shape in P's list
  DWORD* sP = (DWORD*)TtBuf((size_t)(nP + nV + 2) * 4); if (!sP) TT_NO("r8-memory");
  DWORD* sV = sP + nP + 1;
  for (int i = 0; i < nP; i++) sP[i] = P[i].p;
  for (int i = 0; i < nV; i++) sV[i] = V[i].p;
  qsort(sP, nP, 4, TtCmp); qsort(sV, nV, 4, TtCmp);
  t.nModel = 0;
  for (int i = 0; i < n; i++) {
    DWORD c = RD(t.vec + 4 * i), d = t.desc + 0x70 * i;
    if (!c || !Readable(c, 0x140)) TT_NO("r8-cell-unreadable");
    if (!In(win, (float)(int)RD(c + 4), (float)(int)RD(c + 8)) || RD(c + 0x14) != 0x100 || RD(c + 0x18) != 0x100) TT_NO("r8-cell-outside-window");
    if (RD(c + 4) != RD(d) || RD(c + 8) != RD(d + 4)) TT_NO("r8-cell-not-paired");
    DWORD m = RD(c + 0x6C), s = RD(c + 0x70);
    if (m) {
      if (!Readable(m, 0x2D0) || RD(m) != ATLAS_A(0x00FF97F8) || RD(m + 0x100) || TtIn(sV, nV, m) || t.nModel >= 1024) TT_NO("r8-cell-model-shape");
      t.model[t.nModel] = m; t.mox[t.nModel] = RD(m + 0xB0); t.moz[t.nModel] = RD(m + 0xB8); t.nModel++;
    }
    if (s && !TtIn(sP, nP, s)) TT_NO("r8-cell-shape-not-in-physics");
    DWORD ds = RD(d + 0x38); if (ds && !Readable(ds, 0x20)) TT_NO("r8-descriptor-shape");
  }
  t.rn = RD(wm + 0x5C);
  if (t.rn) {
    if (!Readable(t.rn, 0xD0)) TT_NO("r8-road-shape");
    t.nRecs = TtVecN(t.rn + 0x1C, 16); t.nKeys = TtVecN(t.rn + 0xC0, 8);
    if ((t.nRecs && t.nRecs != n) || t.nRecs < 0 || t.nKeys < 0) TT_NO("r8-road-records");
    t.recs = RD(t.rn + 0x1C); t.keys = RD(t.rn + 0xC0);
  }
  if (*(volatile BYTE*)(DWORD_PTR)(t.td + 0xA8)) {
    t.tStride = (int)RD(t.td + 0x6C); const int nI = TtVecN(t.td + 0x94, 4), nU = TtVecN(t.td + 0x74, 1);
    if (t.tStride <= 0 || nI <= 0 || nI != nU || nI % t.tStride) TT_NO("r8-type-map-shape");
    t.tIdx = RD(t.td + 0x94); t.tUni = RD(t.td + 0x74); t.tRows = nI / t.tStride;
  }
  t.blend = RD(t.td + 0x0C); t.nLay = 0;
  if (t.blend) {
    if (!Readable(t.blend, 0x4C) || RD(t.blend) != ATLAS_A(0x01076334)) TT_NO("r8-blend-shape");
    if (AtlasPaintPagerHolds((const void*)(DWORD_PTR)t.blend)) TT_NO("r8-paint-paged");
    t.tw = (int)RD(t.blend + 0x10); t.th = (int)RD(t.blend + 0x14);
    for (int v = 0; v < 3; v++) {
      const int k = TtVecN(t.blend + 0x1C + 0x10 * v, 4); if (k < 0) TT_NO("r8-blend-shape");
      for (int j = 0; j < k; j++) {
        DWORD L = RD(RD(t.blend + 0x1C + 0x10 * v) + 4 * j); if (!L) continue;
        if (!RD(L) && !RD(L + 4)) continue;
        if ((int)RD(L + 4) != t.tw * t.th || t.nLay >= 64) TT_NO("r8-blend-layer-size");
        t.lay[t.nLay++] = RD(L);
      }
    }
  }
  if (!G && g_wrLoading) return 0;   // window restore at load: G is built after the load from the moved inputs (0xC6D33A)
  if (!G) TT_NO("r8-needs-gridkeys");
  t.G = G; t.gw = (int)RD(G + 4); t.gh = (int)RD(G + 8);
  if (t.gw <= 0 || t.gh <= 0 || (int)RD(G + 0xC) != t.gw * t.gh || TtVecN(G + 0x1C, 2) != t.gw * t.gh) TT_NO("r8-g-shape");
  t.nGLay = 0;
  for (int v = 0; v < 2; v++) {
    const int k = TtVecN(G + 0x7A0 + 0x10 + 0x10 * v, 16); if (k < 0) TT_NO("r8-g-layer-shape");
    for (int j = 0; j < k; j++) {
      DWORD e = RD(G + 0x7B0 + 0x10 * v) + 16 * j; const int m = TtVecN(e, 1);
      if (!m) continue;
      if (m != t.gw * t.gh || t.nGLay >= 32) TT_NO("r8-g-layer-shape");
      t.gLay[t.nGLay++] = RD(e);
    }
  }
  return 0;
}
#undef TT_NO
// Session hook after the lists: sets g_ttActive. owner = R-7's cell owner (0 = R-7 off this run)
static int TtGate(DWORD owner, DWORD wm, DWORD G, int dx, int dz, const Win& win, const Item* P, int nP, const Item* V, int nV) {
  g_ttActive = 0; memset(&g_tt, 0, sizeof g_tt);
  if (!g_terrainSlide || !owner) return 0;
  if (dx % 256 || dz % 256) { Log("R-8: step (%d, %d) is not whole terrain cells (256 m): terrain tables not moved this run (R-7 only)", dx, dz); return 0; }
  g_ttWhy = NULL;
  if (TtShape(owner, wm, G, win, P, nP, V, nV) < 0) { g_ttRefused++; Log("RESULT REFUSED %s (R-8 terrain tables); nothing written", g_ttWhy); return -1; }
  g_tt.s0[0] = g_ttShift[0]; g_tt.s0[1] = g_ttShift[1];
  g_tt.hash0 = TtHash(); g_ttActive = 1; g_ttRuns++;
  Log("lists R-8: terrain %d x %d cells, models %d, road records %d, road keys %d, type map %d x %d blocks, blend layers %d (%d x %d tiles), G %d x %d (layer grids %d), shift (%d, %d)",
      g_tt.cols, g_tt.rows, g_tt.nModel, g_tt.nRecs, g_tt.nKeys, g_tt.tStride, g_tt.tRows, g_tt.nLay, g_tt.tw, g_tt.th, g_tt.gw, g_tt.gh, g_tt.nGLay, g_ttShift[0], g_ttShift[1]);
  return 0;
}
// rollback: every direction done is undone in reverse (the inverse rotations and adds). Tables here; G in TtGridUndo.
static void TtUndo(float d[2][2]) {
  for (int k = 1; k >= 0; k--) if (g_tt.tabDone[k]) { if (TtTables(-d[k][0], -d[k][1])) { g_tt.tabDone[k] = 0; g_ttUndone++; } }
}
static int TtGridUndo(int rw, float d[2][2]) {
  int ok = 1;
  for (int k = 1; k >= 0; k--) if (g_tt.gridDone[k]) { if (TtGrid(g_tt.G, rw, -d[k][0], -d[k][1])) g_tt.gridDone[k] = 0; else ok = 0; }
  return ok;
}
static void TtCounters(const char* when) {
  if (g_r7Sites > kR7N) Log("R-8 counters at %s: site H key builds %ld, terrain shift (%d, %d), runs %ld, refused %ld, applied %ld, undone %ld, differ %ld",
                            when, g_r7Calls[7], g_ttShift[0], g_ttShift[1], g_ttRuns, g_ttRefused, g_ttApplied, g_ttUndone, g_ttDiffer);
}
static void TtReset(const char* why) {
  if (g_ttShift[0] || g_ttShift[1]) Log("R-8: terrain shift (%d, %d) reset at %s", g_ttShift[0], g_ttShift[1], why);
  g_ttShift[0] = g_ttShift[1] = 0; g_ttActive = 0;
}
