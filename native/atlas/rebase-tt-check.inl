// R-8 offline self-check (included by rebase.cpp after rebase-tt.inl): a fake terrain world with content in
// [ox, ox + 512) on x and empty margins, run through the gate, round trips, the rollback and a one-way slide that is
// compared with the same world built at the shifted origin.

struct TtFake { BYTE *owner, *cells, *td, *desc, *grid, *vec, *blend, *lay0, *lay1, *L0, *L1, *lv0, *lv1, *tIdx, *tUni, *rn, *recs, *keys, *wm, *G, *gd, *gl0, *gl1, *gle, *nA, *nB, *nC, *cv, *nD, *dv, *models, *shapes; };
static void* TtZ(size_t n) { void* p = _aligned_malloc(n, 16); if (p) memset(p, 0, n); return p; }
static DWORD A32(const void* p) { return (DWORD)(DWORD_PTR)p; }
static void TtFakeFree(TtFake& f) { BYTE** a = (BYTE**)&f; for (size_t i = 0; i < sizeof f / sizeof(BYTE*); i++) if (a[i]) _aligned_free(a[i]); memset(&f, 0, sizeof f); }
static const int kFc = 4, kFr = 4, kFgw = 1024 / 4 + 1, kFgh = 1024 / 4;
static bool TtCont(int x, int ox) { return x >= ox && x < ox + 512; }
static void TtFakeBuild(TtFake& f, int ox) {
  const int n = kFc * kFr;
  f.owner = (BYTE*)TtZ(0x1B0); f.cells = (BYTE*)TtZ(0x140 * n); f.td = (BYTE*)TtZ(0xD4); f.desc = (BYTE*)TtZ(0x70 * n); f.grid = (BYTE*)TtZ(4 * n); f.vec = (BYTE*)TtZ(4 * n);
  f.models = (BYTE*)TtZ(0x2D0 * n); f.shapes = (BYTE*)TtZ(0x20 * n);
  DWORD o = A32(f.owner), td = A32(f.td);
  RD(o) = kCellOwnerVt; RD(o + 0x64) = td; RD(o + 0xB0) = A32(f.vec); RD(o + 0xB4) = A32(f.vec) + 4 * n; RD(o + 0xC0) = kFc; RD(o + 0xC4) = kFr; RD(o + 0xC8) = 0x100;
  RD(o + 0x148) = ox + 16; RD(o + 0x14C) = 32; RD(o + 0x150) = ox + 64; RD(o + 0x154) = 96;   // pending dirty rect inside the content
  RD(td) = 0x01076B0C; *(BYTE*)(DWORD_PTR)(td + 0x1C) = 1; RD(td + 0xAC) = A32(f.desc); RD(td + 0xB0) = A32(f.desc) + 0x70 * n; RD(td + 0xBC) = A32(f.grid); RD(td + 0xC0) = A32(f.grid) + 4 * n;
  RD(td + 0xCC) = kFc; RD(td + 0xD0) = kFr;
  for (int i = 0; i < n; i++) {
    const int x = 256 * (i % kFc), z = 256 * (i / kFc); const bool c = TtCont(x, ox);
    DWORD cl = A32(f.cells) + 0x140 * i, d = A32(f.desc) + 0x70 * i, m = A32(f.models) + 0x2D0 * i, s = A32(f.shapes) + 0x20 * i;
    RD(A32(f.vec) + 4 * i) = cl; RD(A32(f.grid) + 4 * i) = d;
    RD(cl + 4) = x; RD(cl + 8) = z; RD(cl + 0xC) = x + 128; RD(cl + 0x10) = z + 128; RD(cl + 0x14) = RD(cl + 0x18) = 0x100;
    RD(cl + 0x40) = x; RD(cl + 0x44) = z; RD(cl + 0x48) = x + 256; RD(cl + 0x4C) = z + 256;
    *(BYTE*)(DWORD_PTR)(cl + 0x50) = c ? (BYTE)(1 + (x - ox) / 256 + 8 * (z / 256)) : 0;
    RD(cl + 0x6C) = m; RD(m) = 0x00FF97F8; RF(m + 0x80) = RF(m + 0x94) = RF(m + 0xA8) = RF(m + 0xBC) = 1.0f; RF(m + 0xB0) = (float)(x + 128); RF(m + 0xB8) = (float)(z + 128);
    RD(d) = x; RD(d + 4) = z; RD(d + 8) = RD(d + 0xC) = 256; RF(d + 0x10) = (float)(x + 128); RF(d + 0x14) = (float)(z + 128);
    RF(d + 0x20) = (float)(x + 128); RF(d + 0x24) = 5.0f; RF(d + 0x28) = (float)(z + 128); *(BYTE*)(DWORD_PTR)(d + 0x4C) = *(BYTE*)(DWORD_PTR)(cl + 0x50);
    RD(d + 0x38) = s; RF(s + 0x10) = RF(d + 0x20); RF(s + 0x18) = RF(d + 0x28);
  }
  // type map: 4 m blocks over 1024 m
  const int ts = 256; f.tIdx = (BYTE*)TtZ(4 * ts * ts); f.tUni = (BYTE*)TtZ(ts * ts);
  *(BYTE*)(DWORD_PTR)(td + 0xA8) = 1; RD(td + 0x6C) = ts; RD(td + 0x94) = A32(f.tIdx); RD(td + 0x98) = A32(f.tIdx) + 4 * ts * ts; RD(td + 0x74) = A32(f.tUni); RD(td + 0x78) = A32(f.tUni) + ts * ts;
  for (int b = 0; b < ts * ts; b++) { const int x = 4 * (b % ts); const bool c = TtCont(x, ox); RD(A32(f.tIdx) + 4 * b) = c ? (DWORD)((x - ox) / 4 + 3) : 0x80000000u; f.tUni[b] = c ? (BYTE)((x - ox) / 16) : 0; }
  // blend map: one paint and one world-builder layer, 16 m tiles
  const int tw = 64; f.blend = (BYTE*)TtZ(0x4C); f.lay0 = (BYTE*)TtZ(4 * tw * tw); f.lay1 = (BYTE*)TtZ(4 * tw * tw); f.L0 = (BYTE*)TtZ(8); f.L1 = (BYTE*)TtZ(8); f.lv0 = (BYTE*)TtZ(4); f.lv1 = (BYTE*)TtZ(4);
  DWORD b = A32(f.blend); RD(td + 0x0C) = b; RD(b) = 0x01076334; RD(b + 8) = RD(b + 0xC) = 1024; RD(b + 0x10) = RD(b + 0x14) = tw;
  RD(A32(f.L0)) = A32(f.lay0); RD(A32(f.L0) + 4) = tw * tw; RD(A32(f.L1)) = A32(f.lay1); RD(A32(f.L1) + 4) = tw * tw;
  RD(A32(f.lv0)) = A32(f.L0); RD(A32(f.lv1)) = A32(f.L1);
  RD(b + 0x1C) = A32(f.lv0); RD(b + 0x20) = A32(f.lv0) + 4; RD(b + 0x2C) = A32(f.lv1); RD(b + 0x30) = A32(f.lv1) + 4;
  for (int t = 0; t < tw * tw; t++) { const int x = 16 * (t % tw); const bool c = TtCont(x, ox); RD(A32(f.lay0) + 4 * t) = c ? (DWORD)(1 + (x - ox) / 16) : 0; RD(A32(f.lay1) + 4 * t) = c ? 0xFF : 0; }
  // roads: a record per descriptor, two keys (descriptor index in the low half)
  f.rn = (BYTE*)TtZ(0xD0); f.recs = (BYTE*)TtZ(16 * n); f.keys = (BYTE*)TtZ(16);
  DWORD rn = A32(f.rn); RD(rn + 0x1C) = A32(f.recs); RD(rn + 0x20) = A32(f.recs) + 16 * n; RD(rn + 0xC0) = A32(f.keys); RD(rn + 0xC4) = A32(f.keys) + 16;
  for (int i = 0; i < n; i++) RD(A32(f.recs) + 16 * i + 8) = TtCont(256 * (i % kFc), ox) ? (DWORD)(0x100 + 256 * (i % kFc) - ox + i / kFc) : 0;
  RD(A32(f.keys)) = (DWORD)(ox / 256); RD(A32(f.keys) + 4) = 0x10000; RD(A32(f.keys) + 8) = (DWORD)(kFc + ox / 256 + 1); RD(A32(f.keys) + 12) = 0x10000;
  f.wm = (BYTE*)TtZ(0x60); RD(A32(f.wm) + 0x54) = td; RD(A32(f.wm) + 0x5C) = rn;
  // G: u16 cells (W with the padding column), two layer grids, trees A B C D with one node each, one body seed
  f.G = (BYTE*)TtZ(0x800); f.gd = (BYTE*)TtZ(2 * kFgw * kFgh); f.gl0 = (BYTE*)TtZ(kFgw * kFgh); f.gl1 = (BYTE*)TtZ(kFgw * kFgh); f.gle = (BYTE*)TtZ(32);
  DWORD G = A32(f.G); RD(G + 4) = kFgw; RD(G + 8) = kFgh; RD(G + 0xC) = kFgw * kFgh; RD(G + 0x1C) = A32(f.gd); RD(G + 0x20) = A32(f.gd) + 2 * kFgw * kFgh;
  RD(A32(f.gle)) = A32(f.gl0); RD(A32(f.gle) + 4) = A32(f.gl0) + kFgw * kFgh; RD(A32(f.gle) + 16) = A32(f.gl1); RD(A32(f.gle) + 20) = A32(f.gl1) + kFgw * kFgh;
  RD(G + 0x7A0) = kFgw; RD(G + 0x7A4) = kFgh; RD(G + 0x7B0) = A32(f.gle); RD(G + 0x7B4) = A32(f.gle) + 16; RD(G + 0x7C0) = A32(f.gle) + 16; RD(G + 0x7C4) = A32(f.gle) + 32;
  for (int z = 0; z < kFgh; z++) for (int x = 0; x < kFgw - 1; x++) {
    const bool c = TtCont(4 * x, ox); const int k = z * kFgw + x;
    ((WORD*)f.gd)[k] = c ? (WORD)(0x0100 | (((4 * x - ox) / 4) & 0x7F)) : 0; f.gl0[k] = c ? 2 : 0; f.gl1[k] = c && !(z & 7) ? 9 : 0;
  }
  const int cellAt = 10 * kFgw + (ox + 100) / 4;   // one content cell: x = ox + 100, z = 40
  f.nA = (BYTE*)TtZ(0x20); f.nB = (BYTE*)TtZ(0x20); f.nC = (BYTE*)TtZ(0x20); f.cv = (BYTE*)TtZ(8); f.nD = (BYTE*)TtZ(0x28); f.dv = (BYTE*)TtZ(16);
  RD(G + 0x38) = A32(f.nA); RD(A32(f.nA) + 0x10) = 7; RD(A32(f.nA) + 0x18) = cellAt; RD(A32(f.nA) + 0x1C) = 0xFFFFFFFF;
  const int chunk = 1 * 32 + (ox + 100) / 32;      // routing chunk of that cell, w = 32 chunks (fake)
  RD(G + 0x54) = A32(f.nB); *(BYTE*)(DWORD_PTR)(A32(f.nB) + 0x10) = 3; RD(A32(f.nB) + 0x14) = (DWORD)chunk << 16 | 5; RD(A32(f.nB) + 0x18) = cellAt; RD(A32(f.nB) + 0x1C) = cellAt + 1;
  RD(G + 0x70) = A32(f.nC); RD(A32(f.nC) + 0x10) = 0x1234; RD(A32(f.nC) + 0x18) = A32(f.cv); RD(A32(f.nC) + 0x1C) = A32(f.cv) + 8; RD(A32(f.cv)) = cellAt; RD(A32(f.cv) + 4) = cellAt + kFgw;
  RD(G + 0x7DC) = A32(f.nD); RD(A32(f.nD) + 0x20) = A32(f.dv); RD(A32(f.nD) + 0x24) = A32(f.dv) + 16; RF(A32(f.dv)) = (float)(ox + 100); RF(A32(f.dv) + 8) = 40.0f;
  RD(G + 0x39C + 8 * 3) = cellAt; RD(G + 0x39C + 8 * 3 + 4) = 12;
}
static void TtFakeModelWrite(DWORD m, const float* m16) { memcpy((void*)(DWORD_PTR)(m + 0x80), m16, 64); }
static int TtGateW(TtFake& f, int dx, int dz, const Win& w, const Item* P = NULL, int nP = 0, const Item* V = NULL, int nV = 0, bool g = true) {
  return TtGate(A32(f.owner), A32(f.wm), g ? A32(f.G) : 0, dx, dz, w, P, nP, V, nV);
}
static void SelfCheckTt() {
  const int savedInf = g_inferred, savedTs = g_terrainSlide, sq = g_quiet; void (*savedMw)(DWORD, const float*) = g_modelWrite;
  g_inferred = 1; g_terrainSlide = 1; g_modelWrite = TtFakeModelWrite; g_quiet = 1;
  TtFake a, b; memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
  TtFakeBuild(a, 256);
  const Win w = { 0.0f, 1024.0f, 0.0f, 1024.0f };
  const int n = kFc * kFr;
  Item ci[kFc * kFr];
  for (int i = 0; i < n; i++) { ci[i].p = RD(A32(a.vec) + 4 * i); ci[i].a = 0; ci[i].id = i; ci[i].holder = H_CELL; }
  // gate: shape checks and refusals (nothing written)
  Chk(TtGateW(a, 256, 0, w) == 0 && g_ttActive && g_tt.nModel == n && g_tt.nLay == 2 && g_tt.nGLay == 2 && g_tt.nRecs == n && g_tt.tRows == 256, "r8 gate: fake terrain listed");
  { SlotRef s[kMaxSlots]; Chk(Slots(ci[0], s) == 8 && s[2].addr == ci[0].p + 0xC && s[7].addr == ci[0].p + 0x4C && s[7].axis == 1, "r8 gate: cell slots +4 +8 +0xC +0x10 +0x40..+0x4C"); }
  Chk(TtGateW(a, 32, 0, w) == 0 && !g_ttActive, "r8 gate: a 32 m step leaves the tables (R-7 only)");
  RD(A32(a.td) + 8) = 1; Chk(TtGateW(a, 256, 0, w) == -1 && !strcmp(g_ttWhy, "r8-heights-live"), "r8 gate: a live height map refuses"); RD(A32(a.td) + 8) = 0;
  RD(A32(a.grid) + 4) = RD(A32(a.grid)); Chk(TtGateW(a, 256, 0, w) == -1 && !strcmp(g_ttWhy, "r8-grid-not-one-to-one"), "r8 gate: a many-to-one descriptor grid refuses"); RD(A32(a.grid) + 4) = A32(a.desc) + 0x70;
  RD(A32(a.L1) + 4) = 5; Chk(TtGateW(a, 256, 0, w) == -1 && !strcmp(g_ttWhy, "r8-blend-layer-size"), "r8 gate: a blend layer of the wrong size refuses"); RD(A32(a.L1) + 4) = 64 * 64;
  RD(ci[5].p + 4) += 256; Chk(TtGateW(a, 256, 0, w) == -1 && !strcmp(g_ttWhy, "r8-cell-not-paired"), "r8 gate: a cell off its descriptor refuses"); RD(ci[5].p + 4) -= 256;
  { DWORD s = RD(ci[5].p + 0x70); RD(ci[5].p + 0x70) = 0x1000; Chk(TtGateW(a, 256, 0, w) == -1 && !strcmp(g_ttWhy, "r8-cell-shape-not-in-physics"), "r8 gate: a cell shape outside pass P refuses");
    Item sp; sp.p = 0x1000; Chk(TtGateW(a, 256, 0, w, &sp, 1) == 0 && g_ttActive, "r8 gate: a cell shape in pass P's list passes"); RD(ci[5].p + 0x70) = s; }
  { Item vm; vm.p = RD(ci[2].p + 0x6C); Chk(TtGateW(a, 256, 0, w, NULL, 0, &vm, 1) == -1 && !strcmp(g_ttWhy, "r8-cell-model-shape"), "r8 gate: a cell model also in pass V refuses"); }
  Chk(TtGateW(a, 256, 0, w, NULL, 0, NULL, 0, false) == -1 && !strcmp(g_ttWhy, "r8-needs-gridkeys"), "r8 gate: no G (GridKeys=0) refuses");
  { const int s0 = g_ttShift[0], s1 = g_ttShift[1]; memset(&g_tt, 0, sizeof g_tt);   // a gate refused before the owner was listed leaves g_tt empty: R-8 must not touch it (EA port crash at TtTables+0xC6); the round trips below gate again
    Chk(!g_ttActive && !TtTables(256.0f, 0.0f) && !TtGrid(A32(a.G), 32, 256.0f, 0.0f) && g_ttShift[0] == s0 && g_ttShift[1] == s1, "r8: tables and G on a refused gate (empty state) do nothing"); }
  // round trips: east, south, east and north; hash, cells and shift come back
  for (int k = 0; k < 3; k++) {
    const float dx = k == 1 ? 0.0f : 256.0f, dz = k == 0 ? 0.0f : k == 1 ? -512.0f : 256.0f;
    TtGateW(a, (int)dx, (int)dz, w);
    const DWORD h0 = g_tt.hash0, c0 = TtFnv(2166136261u, A32(a.cells), 0x140 * n);
    const Win wa = w;
    for (int i = 0; i < n; i++) Apply(ci[i], wa, dx, dz);
    bool ok = TtTables(dx, dz) && TtGrid(A32(a.G), 32, dx, dz);
    const bool moved = TtHash() != h0 && g_ttShift[0] == (int)dx && g_ttShift[1] == (int)dz;
    const Win w1 = Moved(wa, dx, dz);
    for (int i = 0; i < n; i++) Apply(ci[i], w1, -dx, -dz);
    ok = ok && TtTables(-dx, -dz) && TtGrid(A32(a.G), 32, -dx, -dz);
    char what[96]; _snprintf(what, sizeof what, "r8 round trip (%g, %g): tables, G and cells bit-identical", dx, dz); what[95] = 0;
    Chk(ok && moved && TtHash() == h0 && TtFnv(2166136261u, A32(a.cells), 0x140 * n) == c0 && !g_ttShift[0] && !g_ttShift[1], what);
  }
  // rollback: two directions marked done, undone in reverse
  TtGateW(a, 256, 0, w);
  { const DWORD h0 = g_tt.hash0; float d[2][2] = { { 256.0f, 0.0f }, { 0.0f, 256.0f } };
    TtTables(256.0f, 0.0f); TtGrid(A32(a.G), 32, 256.0f, 0.0f); g_tt.tabDone[0] = g_tt.gridDone[0] = 1;
    TtTables(0.0f, 256.0f); TtGrid(A32(a.G), 32, 0.0f, 256.0f); g_tt.tabDone[1] = g_tt.gridDone[1] = 1;
    TtUndo(d); Chk(TtGridUndo(32, d) == 1 && TtHash() == h0 && !g_tt.tabDone[0] && !g_tt.gridDone[1] && !g_ttShift[0] && !g_ttShift[1], "r8 rollback: undone in reverse, hash as at the gate"); }
  // one-way: the world at x 256 slid by +256 equals the world built at x 512 (the entered strip's cells excepted: no source)
  TtFakeBuild(b, 512);
  TtGateW(a, 256, 0, w);
  for (int i = 0; i < n; i++) Apply(ci[i], w, 256.0f, 0.0f);
  Chk(TtTables(256.0f, 0.0f) && TtGrid(A32(a.G), 32, 256.0f, 0.0f), "r8 one-way: applied");
  bool cellsEq = true, descEq = true, modelsEq = true, stripWrapped = true;
  for (int i = 0; i < n; i++) {
    const DWORD ca = RD(A32(a.vec) + 4 * i), cb = RD(A32(b.vec) + 4 * i), da = A32(a.desc) + 0x70 * i, db = A32(b.desc) + 0x70 * i;
    if (i % kFc == 0) { stripWrapped &= (int)RD(ca + 4) == 1024 && *(BYTE*)(DWORD_PTR)(ca + 0x50) == 0; continue; }   // the entered strip: the cell that left
    static const int kOff[] = { 4, 8, 0xC, 0x10, 0x14, 0x18, 0x40, 0x44, 0x48, 0x4C, 0x50 };
    for (int k = 0; k < 11; k++) cellsEq &= RD(ca + kOff[k]) == RD(cb + kOff[k]);
    descEq &= !memcmp((void*)(DWORD_PTR)da, (void*)(DWORD_PTR)db, 0x30) && RD(da + 0x4C) == RD(db + 0x4C) && RD(RD(da + 0x38) + 0x10) == RD(RD(db + 0x38) + 0x10) && RD(RD(da + 0x38) + 0x18) == RD(RD(db + 0x38) + 0x18);
    modelsEq &= !memcmp((void*)(DWORD_PTR)(RD(ca + 0x6C) + 0x80), (void*)(DWORD_PTR)(RD(cb + 0x6C) + 0x80), 64);
  }
  Chk(cellsEq && descEq && modelsEq, "r8 one-way: kept cells, descriptors, shapes and scene models equal the world built at the shifted origin");
  Chk(stripWrapped, "r8 one-way: the entered strip holds the cells that left (hard stop: no source for it)");
  Chk(!memcmp(a.tIdx, b.tIdx, 4 * 256 * 256) && !memcmp(a.tUni, b.tUni, 256 * 256), "r8 one-way: type map equals the shifted world");
  Chk(!memcmp(a.lay0, b.lay0, 4 * 64 * 64) && !memcmp(a.lay1, b.lay1, 4 * 64 * 64), "r8 one-way: blend layers equal the shifted world");
  Chk(!memcmp(a.owner + 0x148, b.owner + 0x148, 16), "r8 one-way: dirty rect equals the shifted world");
  { bool recEq = true; for (int i = 0; i < n; i++) if (i % kFc) recEq &= RD(A32(a.recs) + 16 * i + 8) == RD(A32(b.recs) + 16 * i + 8);
    Chk(recEq && RD(A32(a.keys)) == RD(A32(b.keys)) && RD(A32(a.keys) + 8) == RD(A32(b.keys) + 8), "r8 one-way: road records and keys follow their descriptors"); }
  { const int savedGw = g_tt.gw, savedGh = g_tt.gh, savedNl = g_tt.nGLay; const DWORD l0 = g_tt.gLay[0], l1 = g_tt.gLay[1];
    const DWORD ha = TtGridHash(A32(a.G)); g_tt.gLay[0] = A32(b.gl0); g_tt.gLay[1] = A32(b.gl1); const DWORD hb = TtGridHash(A32(b.G));
    g_tt.gLay[0] = l0; g_tt.gLay[1] = l1; g_tt.gw = savedGw; g_tt.gh = savedGh; g_tt.nGLay = savedNl;
    Chk(ha == hb && !memcmp(a.gd, b.gd, 2 * kFgw * kFgh) && !memcmp(a.gl1, b.gl1, kFgw * kFgh), "r8 one-way: G cells, layers, trees and seeds equal the shifted world"); }
  // the unmapped list keeps one-way slides refused with the narrower reason
  { char list[1536]; g_ttActive = 1; g_inferred = 0; const int un = Unmapped(0, 0, 0, list, sizeof list);
    Chk(un > 0 && strstr(list, "terrain entered strip") && !strstr(list, "terrain tables (heights") && strstr(list, "[inferred]"), "r8 unmapped: entered strip named, terrain tables mapped, inferred slots listed");
    g_inferred = 1; g_ttActive = 0; }
  // site H: the key from the stack copies minus the terrain shift
  { DWORD stk[16] = {}; stk[1 + 0x24 / 4] = 1152; stk[1 + 0x2C / 4] = 640; DWORD img[8] = {}; img[RI_ESP] = A32(stk);
    g_ttShift[0] = 256; g_ttShift[1] = -512; R7Site(img, 7);
    Chk(img[RI_EDX] == 384 && img[RI_ECX] == 1664, "r8 site H: centre minus the terrain shift");
    g_ttShift[0] = g_ttShift[1] = 0; R7Site(img, 7); Chk(img[RI_EDX] == 640 && img[RI_ECX] == 1152, "r8 site H: no shift = EA's own centre"); }
  TtFakeFree(a); TtFakeFree(b);
  g_ttShift[0] = g_ttShift[1] = 0; g_ttActive = 0; memset(&g_tt, 0, sizeof g_tt);
  g_inferred = savedInf; g_terrainSlide = savedTs; g_modelWrite = savedMw; g_quiet = sq;
}
