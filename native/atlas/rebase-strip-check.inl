// R-9 offline self-check (included by rebase.cpp after rebase-tt-check.inl): the R-8 fake terrain world, the gate's
// refusals, then a one-way slide of -256 m plus the strip build compared with the world built at the shifted origin, and
// the rollback. EA's builders are fakes that do what the disassembly says they do (rebase-strip.inl header); the real
// ones are proved only by the live comparison job, so the entered strip stays in the unmapped list (g_r9Proven = 0).

static char g_r9Calls[512]; static int g_r9NCalls;
static BYTE* g_r9Pool; static int g_r9PoolN;
static int g_r9SrcMax = 2048, g_r9Removed, g_r9Added;
static DWORD g_r9Freed[64]; static int g_r9NFreed;
static void R9Rec(char c) { if (g_r9NCalls < (int)sizeof g_r9Calls - 1) { g_r9Calls[g_r9NCalls++] = c; g_r9Calls[g_r9NCalls] = 0; } }
static DWORD R9Alloc(size_t n) { DWORD p = A32(g_r9Pool) + 0x300 * (DWORD)g_r9PoolN++; memset((void*)(DWORD_PTR)p, 0, n); return p; }
static void FkDtor(DWORD c) { R9Rec('D'); if (RD(c + 0x6C) && g_r9NFreed < 64) g_r9Freed[g_r9NFreed++] = RD(c + 0x6C); memset((void*)(DWORD_PTR)c, 0xCD, 0x140); }
static void FkCtor(DWORD c) { R9Rec('C'); memset((void*)(DWORD_PTR)c, 0, 0x140); }
static void FkStream(DWORD, DWORD c) {   // 0xC83D00 with LOD 0: state 2, then 0xC7FA70 makes the model at the centre
  R9Rec('S'); RD(c) = 2;
  DWORD m = R9Alloc(0x2D0); RD(m) = 0x00FF97F8; RF(m + 0x80) = RF(m + 0x94) = RF(m + 0xA8) = RF(m + 0xBC) = 1.0f;
  RF(m + 0xB0) = (float)(int)RD(c + 0xC); RF(m + 0xB8) = (float)(int)RD(c + 0x10); RD(c + 0x6C) = m;
}
static void FkClone(DWORD td, int cx, int cz, DWORD* out) {   // 0xC2A040: the descriptor at the centre, its +0x38 copied
  R9Rec('K'); const DWORD d = RD(RD(td + 0xBC) + 4 * ((cz >> 8) * (int)RD(td + 0xCC) + (cx >> 8))), s = RD(d + 0x38);
  if (!s) { *out = 0; return; }
  DWORD n = R9Alloc(0x20); RF(n + 0x10) = RF(s + 0x10); RF(n + 0x18) = RF(s + 0x18); *out = n;
}
static void FkShapeAdd(DWORD) { R9Rec('A'); g_r9Added++; }
static void FkShapeRemove(DWORD) { R9Rec('R'); g_r9Removed++; }
static void FkModelRemove(DWORD) { R9Rec('M'); }
static int FkDescBuild(DWORD td, int x, int z, DWORD res) {   // 0xC2A840 with a tree: frame = centre + {0, H, 0, 0}, new shape
  R9Rec('B'); if (!res) return 0;
  const DWORD d = RD(RD(td + 0xBC) + 4 * ((z >> 8) * (int)RD(td + 0xCC) + (x >> 8)));
  RF(d + 0x20) = RF(d + 0x10); RF(d + 0x24) = (float)RD(td + 0x34) * 0.5f; RF(d + 0x28) = RF(d + 0x14); RF(d + 0x2C) = 0.0f; RD(d + 0x30) = res;
  DWORD s = R9Alloc(0x20); RF(s + 0x10) = RF(d + 0x20); RF(s + 0x18) = RF(d + 0x28); RD(d + 0x38) = s;
  return 1;
}
static int FkHas(DWORD lo, DWORD, DWORD) { const int x = (int)(lo & 0xFFFF), z = (int)(lo >> 16); return x < g_r9SrcMax && z < g_r9SrcMax; }
static DWORD FkGetRes(int x, int z) { return 0x40000000u | (DWORD)(z << 16) | (DWORD)x; }
static void FkRelease(DWORD) {}
static DWORD g_r9ShellLot; static int FkShell(DWORD l) { return l == g_r9ShellLot; }

static void SelfCheckR9() {
  const int savedSb = g_stripBuild, savedTs = g_terrainSlide, savedOk = g_r9ShapeOk, savedInf = g_inferred, sq = g_quiet;
  void (*savedMw)(DWORD, const float*) = g_modelWrite;
  g_stripBuild = 1; g_terrainSlide = 1; g_r9ShapeOk = 1; g_inferred = 1; g_quiet = 1; g_modelWrite = TtFakeModelWrite;
  g_r9Dtor = FkDtor; g_r9Ctor = FkCtor; g_r9Stream = FkStream; g_r9Clone = FkClone; g_r9ShapeAdd = FkShapeAdd; g_r9ShapeRemove = FkShapeRemove;
  g_r9ModelRemove = FkModelRemove; g_r9DescBuild = FkDescBuild; g_r9Has = FkHas; g_r9GetRes = FkGetRes; g_r9Release = FkRelease;
  int (*savedShell)(DWORD) = g_r9Shell; g_r9Shell = FkShell; g_r9ShellLot = 0;
  g_r9Pool = (BYTE*)TtZ(0x300 * 256); g_r9PoolN = 0; g_r9NFreed = 0; g_r9Removed = g_r9Added = 0;
  BYTE* flags = (BYTE*)TtZ(0x1C0); RD(A32(flags) + 0x1B4) = 1;   // owner+0x14: +0x1B4 != 0, so cell +0x50 / +0x54 = 0
  TtFake a, b; memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
  TtFakeBuild(a, 256); TtFakeBuild(b, 0);
  RD(A32(a.owner) + 0x14) = A32(flags); RD(A32(a.td) + 0x34) = 10;
  const Win w = { 0.0f, 1024.0f, 0.0f, 1024.0f };
  const int n = kFc * kFr;
  Item ci[kFc * kFr];
  for (int i = 0; i < n; i++) { ci[i].p = RD(A32(a.vec) + 4 * i); ci[i].a = 0; ci[i].id = i; ci[i].holder = H_CELL; }
  Item sh[kFc * kFr];   // every cell's physics shape, in pass P's list as the live gate needs
  for (int i = 0; i < n; i++) { sh[i].p = R9Alloc(0x20); sh[i].a = 0; sh[i].id = 100 + i; sh[i].holder = H_SHAPE; RD(ci[i].p + 0x70) = sh[i].p; }
  BYTE* lot = (BYTE*)TtZ(0x200); Item li; li.p = A32(lot); li.a = 0; li.id = 77; li.holder = H_LOT;
  RD(li.p + 0x154) = 300; RD(li.p + 0x158) = 100; RD(li.p + 0x15C) = 340; RD(li.p + 0x160) = 140;   // in column 1: kept
  g_r9GridTest = 1;
  // plan and gate refusals (nothing written, no resource held)
  Chk(TtGateW(a, -256, 0, w, sh, n) == 0 && g_ttActive, "r9 gate: R-8 active for -256");
  Chk(R9Gate(&li, 1, -256, 0, 0) == 0 && g_r9.n == 0, "r9 gate: a round trip needs no strip");
  { const int r0 = g_tt.rows; g_tt.rows = r0 + 1;   // F16 (G-637): the grid half is square only
    Chk(R9Gate(&li, 1, -256, 0, 1) == -1 && !strcmp(g_r9Why, "r9-grid-not-square") && g_r9.n == 0, "r9 gate: cols != rows refuses before any plan"); g_tt.rows = r0; }
  Chk(R9Gate(&li, 1, -256, 0, 1) == 1 && g_r9.n == kFr && g_r9.c[0].slot == kFc - 1 && g_r9.c[0].x == 768 && g_r9.c[0].sx == 1024 && g_r9.c[0].osx == 0 && g_r9.c[0].ox == -256 && g_r9.found == 3 * kFr,
      "r9 plan: west step enters column 3 (source x 1024), the cell from column 0 wraps in, 12 keys found");
  R9Free();
  RD(li.p + 0x154) = 100; RD(li.p + 0x15C) = 130;
  Chk(R9Gate(&li, 1, -256, 0, 1) == -1 && !strcmp(g_r9Why, "r9-lot-in-leaving-strip") && g_r9.n == 0, "r9 gate: a lot in the leaving column refuses");
  g_r9ShellLot = li.p;
  Chk(R9Gate(&li, 1, -256, 0, 1) == 1 && g_r9.shells == 1 && g_r9.lots == 0, "r9 gate: an empty paged shell in the leaving column leaves with the step (P1 drop / born paged)");
  R9Free(); g_r9ShellLot = 0;
  RD(li.p + 0x154) = 200; RD(li.p + 0x15C) = 300;   // G-661: straddles the strip line x 256, one corner pair in column 0
  Chk(R9Gate(&li, 1, -256, 0, 1) == -1 && !strcmp(g_r9Why, "r9-lot-in-leaving-strip") && g_r9.lots == 1, "r9 gate: a lot over the strip line counts once and refuses (shared footprint helper)");
  RD(li.p + 0x154) = 256; Chk(R9Gate(&li, 1, -256, 0, 1) == 1 && g_r9.lots == 0, "r9 gate: a lot touching the strip line from the kept side stays"); R9Free();
  RD(li.p + 0x154) = 300; RD(li.p + 0x15C) = 340;
  g_r9ShapeOk = 0; Chk(R9Gate(&li, 1, -256, 0, 1) == -1 && !strcmp(g_r9Why, "r9-shape"), "r9 gate: an EA builder that does not match refuses"); g_r9ShapeOk = 1;
  g_r9SrcMax = 1024; Chk(R9Gate(&li, 1, -256, 0, 1) == -1 && !strcmp(g_r9Why, "r9-no-source") && g_r9.found == 0, "r9 gate: entered keys with no database refuse (sources 0/12)"); g_r9SrcMax = 2048;
  g_r9GridTest = 0; Chk(R9Gate(&li, 1, -256, 0, 1) == -1 && !strcmp(g_r9Why, "r9-grid-source"), "r9 gate: no strip pack, no region files: r9-grid-source"); g_r9GridTest = 1;
  Chk(TtGateW(a, 256, 0, w, sh, n) == 0 && R9Gate(&li, 1, 256, 0, 1) == -1 && !strcmp(g_r9Why, "r9-source-range"), "r9 gate: an east step needs source x -256: refused");
  { char list[1536]; TtGateW(a, -256, 0, w, sh, n); R9Gate(&li, 1, -256, 0, 1);
    Chk(Unmapped(0, 0, 0, list, sizeof list) > 0 && strstr(list, "terrain entered strip"), "r9 unmapped: the strip stays listed while the build is not proved live"); R9Free(); }
  // one-way west: slide, R-8 tables, R-9 strip build; the result must equal the world built at x 0
  BYTE pos0[kFc * kFr][0x50]; BYTE dpos0[kFc * kFr][0x30];
  for (int i = 0; i < n; i++) { memcpy(pos0[i], (void*)(DWORD_PTR)ci[i].p, 0x50); memcpy(dpos0[i], a.desc + 0x70 * i, 0x30); }
  TtGateW(a, -256, 0, w, sh, n);
  Chk(R9Gate(&li, 1, -256, 0, 1) == 1, "r9 one-way: gate ready");
  for (int i = 0; i < n; i++) R7Add(ci[i].p, (int)RD(ci[i].p + 4), (int)RD(ci[i].p + 8));   // as the live gate (rebase.cpp R-7 list)
  for (int i = 0; i < n; i++) Apply(ci[i], w, -256.0f, 0.0f);
  Chk(TtTables(-256.0f, 0.0f) && TtGrid(A32(a.G), 32, -256.0f, 0.0f), "r9 one-way: R-8 applied");
  g_r9NCalls = 0; g_r9Calls[0] = 0;
  // pass P's list and the snapshot as the live run holds them: every cell shape listed, x / z slots of each snapped
  Snap* savedSnap = g_snap; const int savedNSnap = g_nSnap; Item* savedP = g_r.items[PS_P]; const int savedNP = g_r.n[PS_P];
  Snap snaps[2 * kFc * kFr]; memset(snaps, 0, sizeof snaps);
  for (int i = 0; i < n; i++) for (int k = 0; k < 2; k++) { Snap& x = snaps[2 * i + k]; x.off = (WORD)(k ? 0x18 : 0x10); x.addr = sh[i].p + x.off; x.old = RD(x.addr); x.holder = H_SHAPE; x.id = sh[i].id; }
  g_snap = snaps; g_nSnap = 2 * n; g_r.items[PS_P] = sh; g_r.n[PS_P] = n;
  Chk(R9Build() == 1 && g_r9.built == kFr, "r9 one-way: strip built");
  { bool follow = true;
    for (int i = 0; i < n; i++) { const DWORD s70 = RD(ci[i].p + 0x70); follow &= sh[i].p == s70 && snaps[2 * i].addr == s70 + 0x10 && snaps[2 * i + 1].addr == s70 + 0x18; }
    Chk(follow, "r9 step: pass P's list and the snapshot slots point at the new shapes of the entered cells (none freed)"); }
  Chk(R9Check() == 0, "r9 step: every entered cell at its slot, listed shape, planned source");
  { const DWORD c = RD(A32(a.vec) + 4 * (kFc - 1)); RD(c + 4) += 256; Chk(R9Check() == 1, "r9 step: a cell off its slot fails the check"); RD(c + 4) -= 256; }
  Chk(!strcmp(g_r9Calls, "MRDBCSKAMRDBCSKAMRDBCSKAMRDBCSKA"), "r9 one-way: per cell EA's order (model out, shape out, dtor, descriptor, ctor, stream, clone, add)");
  bool cellsEq = true, descEq = true, shapesEq = true, modelsEq = true, loadState = true, keysEq = true, noDangling = true;
  for (int i = 0; i < n; i++) {
    const DWORD ca = RD(A32(a.vec) + 4 * i), cb = RD(A32(b.vec) + 4 * i), da = A32(a.desc) + 0x70 * i, db = A32(b.desc) + 0x70 * i;
    static const int kOff[] = { 4, 8, 0xC, 0x10, 0x14, 0x18, 0x40, 0x44, 0x48, 0x4C };
    for (int k = 0; k < 10; k++) cellsEq &= RD(ca + kOff[k]) == RD(cb + kOff[k]);
    cellsEq &= *(BYTE*)(DWORD_PTR)(ca + 0x50) == *(BYTE*)(DWORD_PTR)(cb + 0x50);
    static const int kD[] = { 0, 4, 8, 0xC, 0x10, 0x14, 0x20, 0x24, 0x28 };
    for (int k = 0; k < 9; k++) descEq &= RD(da + kD[k]) == RD(db + kD[k]);
    shapesEq &= RF(RD(da + 0x38) + 0x10) == RF(RD(db + 0x38) + 0x10) && RF(RD(da + 0x38) + 0x18) == RF(RD(db + 0x38) + 0x18);
    modelsEq &= RF(RD(ca + 0x6C) + 0xB0) == RF(RD(cb + 0x6C) + 0xB0) && RF(RD(ca + 0x6C) + 0xB8) == RF(RD(cb + 0x6C) + 0xB8);
    int sx, sz; R7Src(ca, &sx, &sz); keysEq &= sx == (int)RD(cb + 4) + 256 && sz == (int)RD(cb + 8);   // world at x 0 = source frame + 256
    if ((i % kFc) == kFc - 1) {
      loadState &= *(BYTE*)(DWORD_PTR)(ca + 0x51) == 1 && *(BYTE*)(DWORD_PTR)(ca + 0x53) == 1 && RD(ca + 0x5C) == 0 && RD(ca) == 2 && RD(ca + 0x70) != 0;
    }
  }
  for (int i = 0; i < g_tt.nModel; i++) for (int k = 0; k < g_r9NFreed; k++) noDangling &= g_tt.model[i] != g_r9Freed[k];
  Chk(cellsEq, "r9 one-way: every cell's x, z, size, centre, rect and flag byte equal the world built at x 0");
  Chk(descEq && shapesEq, "r9 one-way: every descriptor position, frame and shape equal the world built at x 0");
  Chk(modelsEq, "r9 one-way: every scene model translation equals the world built at x 0");
  Chk(keysEq, "r9 one-way: R-7 source keys of kept and entered cells are the source frame (entered x 1024)");
  Chk(loadState && g_r9Removed == kFr && g_r9Added == kFr, "r9 one-way: entered cells in EA's load state (+0x51..+0x53 = 1, +0x5C = 0, state 2, shape in physics)");
  Chk(noDangling && g_tt.nModel == n, "r9 one-way: R-8's model list holds the new models, none freed");
  // rollback: R-9 first (the cells that wrapped in, rebuilt EA's way), then R-8 and the cell slots back
  Chk(R9Undo() == 1, "r9 rollback: every rebuilt cell has a shape");
  { bool follow = true;
    for (int i = 0; i < n; i++) { const DWORD s70 = RD(ci[i].p + 0x70); follow &= sh[i].p == s70 && snaps[2 * i].addr == s70 + 0x10; }
    Chk(follow, "r9 rollback: pass P's list and the snapshot follow the rebuilt shapes"); }
  g_snap = savedSnap; g_nSnap = savedNSnap; g_r.items[PS_P] = savedP; g_r.n[PS_P] = savedNP;
  for (int i = 0; i < n; i++) Apply(ci[i], Moved(w, -256.0f, 0.0f), 256.0f, 0.0f);
  Chk(TtTables(256.0f, 0.0f) && TtGrid(A32(a.G), 32, 256.0f, 0.0f), "r9 rollback: R-8 undone");
  { bool back = true, dback = true; int sx, sz, srcOk = 1;
    for (int i = 0; i < n; i++) {
      back &= !memcmp(pos0[i] + 4, (void*)(DWORD_PTR)(ci[i].p + 4), 0x18) && !memcmp(pos0[i] + 0x40, (void*)(DWORD_PTR)(ci[i].p + 0x40), 0x10);
      static const int kD[] = { 0, 4, 8, 0xC, 0x10, 0x14, 0x20, 0x28 };
      for (int k = 0; k < 8; k++) dback &= !memcmp(dpos0[i] + kD[k], a.desc + 0x70 * i + kD[k], 4);
      R7Src(ci[i].p, &sx, &sz); srcOk &= sx == (int)RD(ci[i].p + 4) && sz == (int)RD(ci[i].p + 8);
    }
    Chk(back && dback && srcOk && g_ttShift[0] == 0, "r9 rollback: every cell and descriptor position as at the gate, source keys = own keys"); }
  R9Free(); R7Reset("self-check");
  TtFakeFree(a); TtFakeFree(b); _aligned_free(flags); _aligned_free(lot); _aligned_free(g_r9Pool); g_r9Pool = NULL;
  g_ttShift[0] = g_ttShift[1] = 0; g_ttActive = 0; memset(&g_tt, 0, sizeof g_tt); g_r9GridTest = 0;
  g_r9Gates = g_r9Ready = g_r9Refused = g_r9Built = g_r9Undone = 0;
  g_r9Shell = savedShell;
  g_stripBuild = savedSb; g_terrainSlide = savedTs; g_r9ShapeOk = savedOk; g_inferred = savedInf; g_quiet = sq; g_modelWrite = savedMw;
}
