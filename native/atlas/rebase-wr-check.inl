// Window restore offline self-check (included by rebase.cpp after rebase-wr.inl): the sidecar map, the refusals, the
// restore of a fake world file by S = (-256, 0) compared with the same world built at the shifted origin, held roads
// and ponds, the pond hook's register contract, the vacated-range scan, and that the live slide's paths are unchanged
// with r.load = 0 (camera hooks, the G requirement of R-8). EA's builders are the R-9 fakes (rebase-strip-check.inl).

static int g_wrFkRefs, g_wrFkUnrefs, g_wrFkBefore, g_wrFkAfter;
static void FkWrRef(DWORD) { g_wrFkRefs++; }
static void FkWrUnref(DWORD) { g_wrFkUnrefs++; }
static void FkWrBefore() { g_wrFkBefore++; }
static DWORD g_wrFkNewIdx;
static DWORD FkPondNew(DWORD, DWORD idx) {   // EA's create path stand-in: a pond at its world-file seed (100, 40)
  g_wrFkNewIdx = idx; BYTE* pd = (BYTE*)_aligned_malloc(0x600, 16); memset(pd, 0, 0x600); const DWORD p = (DWORD)(DWORD_PTR)pd;
  RF(p + 0x230) = 100.0f; RF(p + 0x234) = 40.0f; RF(p + 0x524) = 80.0f; RD(p + 0x21C) = 80; RD(p + 0x224) = 120; return p;
}
static void FkWrAfter() { g_wrFkAfter++; }
// G-625 / G-626 stand-ins: the surface rebuild sees the pond's seed at call time; the grid post its rect; the build counts
static int g_wrFkSurf, g_wrFkSurfOk = 1, g_wrFkPosts, g_wrFkBuilds, g_wrFkBuildOk = 1, g_wrFkRect[4]; static float g_wrFkSurfX;
static int FkSurface(DWORD pd) { g_wrFkSurf++; g_wrFkSurfX = RF(pd + 0x230); return g_wrFkSurfOk; }
static void FkGridDirty(DWORD, const int* r) { g_wrFkPosts++; memcpy(g_wrFkRect, r, sizeof g_wrFkRect); }
static int FkGridBuild(DWORD) { g_wrFkBuilds++; return g_wrFkBuildOk; }
static int FkGridBuildFault(DWORD) { RaiseException(0xE0000001, 0, 0, NULL); return 1; }
static DWORD FkPondNewFail(DWORD, DWORD) { return 0; }   // EA's pond load fails
static DWORD __fastcall FkPondLoad(DWORD pond, DWORD, DWORD x, DWORD z, DWORD ok) {   // 0xB63340 stand-in: the pond's seed
  RF(pond + 0x230) = (float)(int)x; RF(pond + 0x234) = (float)(int)z; return ok;
}
// the pond hook as EA's PostLoadInit calls it: ecx = pond, edi = pond, 3 args; returns al and edi after the call
static DWORD WrFkPondCall(DWORD pond, DWORD x, DWORD z, DWORD ok, DWORD* ediOut) {
  DWORD r = 0, e = 0;
  __asm {
    push edi
    mov edi, pond
    push ok
    push z
    push x
    mov ecx, pond
    call WrPondThunk
    mov r, eax
    mov e, edi
    pop edi
  }
  *ediOut = e; return r & 0xFF;
}

static void SelfCheckWr() {
  const int sSb = g_stripBuild, sTs = g_terrainSlide, sOk = g_r9ShapeOk, sInf = g_inferred, sq = g_quiet, sOn = g_wrOn;
  void (*sMw)(DWORD, const float*) = g_modelWrite; void (*sEf)(DWORD) = g_elemFix; void (*sBl)() = g_beforeL; void (*sAl)() = g_afterL;
  int (*sShell)(DWORD) = g_r9Shell; const LONG sR7 = g_r7On; const DWORD sPond = g_wrPondCallee;
  g_stripBuild = 1; g_terrainSlide = 1; g_r9ShapeOk = 1; g_inferred = 0; g_quiet = 1; g_modelWrite = TtFakeModelWrite; g_elemFix = FakeElemFix;
  g_r9Dtor = FkDtor; g_r9Ctor = FkCtor; g_r9Stream = FkStream; g_r9Clone = FkClone; g_r9ShapeAdd = FkShapeAdd; g_r9ShapeRemove = FkShapeRemove;
  g_r9ModelRemove = FkModelRemove; g_r9DescBuild = FkDescBuild; g_r9Has = FkHas; g_r9GetRes = FkGetRes; g_r9Release = FkRelease; g_r9Shell = FkShell; g_r9ShellLot = 0;
  g_wrRef = FkWrRef; g_wrUnref = FkWrUnref; g_r9GridTest = 1;
  g_wrSurface = FkSurface; g_wrGridDirty = FkGridDirty; g_wrGridBuild = FkGridBuild; g_wrFkSurf = g_wrFkPosts = g_wrFkBuilds = 0; g_wrFkSurfOk = g_wrFkBuildOk = 1;
  memset(&g_wr, 0, sizeof g_wr);

  // ---- the sidecar map ----
  { char sl[512], line[1024]; WrMap m;
    Chk(WrSlots(sl, sizeof sl, 4, 4, -256, 0) > 0 && !strncmp(sl, "0,0 0,0 0,0 1,0 0,0", 19), "wr map: slot regions for S = -256 (column 3 holds region 1)");
    char sl2[512]; Chk(WrSlots(sl2, sizeof sl2, 4, 4, 256, 0) > 0 && !strncmp(sl2, "-1,0 0,0", 8), "wr map: a +256 shift puts region -1 in column 0 (floor division)");
    char wset[64]; const DWORD wid = WrWorldId(wset, sizeof wset);
    const int n = WrMapFormat(line, sizeof line, "0123456789abcdef", -256, 0, 3, 4, 4, sl, "p:10:20", "0123456789abcdef-01234567", 0x1A2B3Cull, "1f:120,-64", wid, wset);
    Chk(n > 0 && WrMapParse(line, &m) == 1 && m.ticks == 0x1A2B3Cull && !strcmp(m.place, "0123456789abcdef-01234567") && !strcmp(m.witness, "1f:120,-64") && m.world == wid && !strcmp(m.set, wset),
        "wr map v2: the save identity and the world file round trip (F1, F15)");
    Chk(n > 0 && WrMapParse(line, &m) == 1 && m.s0 == -256 && m.s1 == 0 && m.epoch == 3 && m.cols == 4 && m.rows == 4 && !strcmp(m.key, "0123456789abcdef")
        && m.slotsN == (int)strlen(sl) && !strncmp(m.slots, sl, m.slotsN) && m.heldN == 7 && !strncmp(m.held, "p:10:20", 7), "wr map: line round trip");
    char t[1024]; strcpy(t, line); char* p = strstr(t, "-256"); p[1] = '5'; Chk(WrMapParse(t, &m) == -2, "wr map: a changed value fails the hash");
    strcpy(t, line); t[15] = '1'; Chk(WrMapParse(t, &m) == -1, "wr map: another version (a v1 map without identity) is refused");
    Chk(WrMapParse("{\"atlasWindow\":2,\"hash\":\"00000000\"}", &m) < 0, "wr map: missing fields refused");
    { int c = 0; Chk(WrHeldSig("r:1:2 p:3:4:5", 13, &c) == WrHeldSig("p:3:4:5 r:1:2", 13, &c) && c == 2 && WrHeldSig("r:1:2", 5, &c) != WrHeldSig("r:1:3", 5, &c),
                     "wr map: the held list signature is order-free and names each entry (F15)"); }
    { wchar_t mp[MAX_PATH]; Chk(WrMapPath("0123456789abcdef-01234567", mp) == WrMapPath("0123456789abcdef", mp) && !WrMapPath("0123456789ABCDEF", mp) && !WrMapPath("0123456789abcdef_x", mp),
                     "wr map: the file is named by the game guid of either key form"); }
    WrMapParse(line, &m); WrIn in;
    Chk(WrPlan(&in, m, "fedcba9876543210") == -1 && !strcmp(g_wrWhy, "wr-sidecar-bad"), "wr plan: a map of another key is refused");
    { WrMap m3 = m; m3.world ^= 1; Chk(WrPlan(&in, m3, "0123456789abcdef") == -1 && !strcmp(g_wrWhy, "wr-world-file-differs"), "wr plan: a map of another world file is refused (plain load, F15)");
      strcpy(m3.set, "AtlasOther"); m3.world = m.world; Chk(WrPlan(&in, m3, "0123456789abcdef") == -1 && !strcmp(g_wrWhy, "wr-world-file-differs"), "wr plan: a map of another set is refused (F15)"); }
    WrMap m2 = m; m2.s0 = -128; Chk(WrPlan(&in, m2, "0123456789abcdef") == -1 && !strcmp(g_wrWhy, "wr-shift-not-cells"), "wr plan: a shift of part of a cell is refused (R-8's limit)");
    g_r7On = 0; Chk(WrPlan(&in, m, "0123456789abcdef") == -1 && !strcmp(g_wrWhy, "wr-needs-switches"), "wr plan: R-7 sites not in: refused"); }

  // ---- the restore on the R-8 / R-9 fake world: a (content at x 256) restored by -256 must equal b (built at 0) ----
  g_r9Pool = (BYTE*)TtZ(0x300 * 256); g_r9PoolN = 0; g_r9NFreed = 0; g_r9Removed = g_r9Added = 0;
  BYTE* flags = (BYTE*)TtZ(0x1C0); RD(A32(flags) + 0x1B4) = 1;
  TtFake a, b; memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
  TtFakeBuild(a, 256); TtFakeBuild(b, 0);
  RD(A32(a.owner) + 0x14) = A32(flags); RD(A32(a.td) + 0x34) = 10;
  const int n = kFc * kFr;
  for (int i = 0; i < n; i++) RD(RD(A32(a.vec) + 4 * i) + 0x70) = R9Alloc(0x20);
  for (int i = 0; i < n; i++) { const DWORD s = RD(RD(A32(a.vec) + 4 * i) + 0x70), d = A32(a.desc) + 0x70 * i; RF(s + 0x10) = RF(d + 0x20); RF(s + 0x18) = RF(d + 0x28); }
  // road network with room for the element lists (RN +0x30 spline list) beside the R-8 road records
  BYTE* rn = (BYTE*)TtZ(0x200); memcpy(rn, a.rn, 0xD0);
  BYTE* wm = (BYTE*)TtZ(0x200); memcpy(wm, a.wm, 0x60); RD(A32(wm) + 0x5C) = A32(rn);   // room for the pond vector WM+0x100
  BYTE* rlist = (BYTE*)TtZ(16); BYTE* e1 = (BYTE*)TtZ(0x200); BYTE* e2 = (BYTE*)TtZ(0x200);
  RF(A32(e1) + 0x30) = 100.0f; RF(A32(e1) + 0x34) = 40.0f;   // leaves the box after -256: held
  RF(A32(e2) + 0x30) = 600.0f; RF(A32(e2) + 0x34) = 40.0f;   // kept, moves to 344
  RD(A32(rlist)) = A32(e1); RD(A32(rlist) + 4) = A32(e2);
  RD(A32(rn) + 0x30) = A32(rlist); RD(A32(rn) + 0x34) = A32(rlist) + 8; RD(A32(rn) + 0x38) = A32(rlist) + 16;
  BYTE* rw = (BYTE*)TtZ(0x1000);
  WrIn in; memset(&in, 0, sizeof in);
  in.wm = A32(wm); in.rw = A32(rw); in.owner = A32(a.owner); in.realm = 0; in.rn = A32(rn);
  in.box.x0 = 0.0f; in.box.x1 = 1024.0f; in.box.z0 = 0.0f; in.box.z1 = 1024.0f; in.S[0] = -256; in.S[1] = 0; in.epoch = 5;
  BYTE pos0[kFc * kFr][0x50]; for (int i = 0; i < n; i++) memcpy(pos0[i], (void*)(DWORD_PTR)RD(A32(a.vec) + 4 * i), 0x50);
  const DWORD vec0 = RD(A32(a.vec));
  auto untouched = [&]() { bool u = RD(A32(a.vec)) == vec0 && RF(A32(e1) + 0x30) == 100.0f && RF(A32(e2) + 0x30) == 600.0f && g_ttShift[0] == 0 && g_shift[0] == 0;
                           for (int i = 0; i < n; i++) u &= !memcmp(pos0[i], (void*)(DWORD_PTR)RD(A32(a.vec) + 4 * i), 0x50); return u; };
  *(rw + 0x981) = 1;
  Chk(WrRestore(in) == -1 && !strcmp(g_wrWhy, "wr-old-save-routing") && untouched(), "wr refuse: an old save that takes routing from the world file, nothing written");
  *(rw + 0x981) = 0;
  Chk(WrRestore(in) == -1 && !strcmp(g_wrWhy, "wr-road-out-of-box") && untouched() && RD(A32(rn) + 0x34) == A32(rlist) + 8, "wr refuse: a road leaving the box with InferredSlots=0, nothing written");
  g_inferred = 1;
  g_terrainSlide = 0; Chk(WrRestore(in) == -1 && !strcmp(g_wrWhy, "wr-r8") && untouched(), "wr refuse: R-8 off, nothing written"); g_terrainSlide = 1;
  { WrIn odd = in; odd.S[0] = -224; Chk(WrRestore(odd) == -1 && !strcmp(g_wrWhy, "wr-r8") && untouched(), "wr refuse: a step that is not whole cells gets no R-8, refused before any write"); }
  g_r9SrcMax = 1024; Chk(WrRestore(in) == -1 && !strcmp(g_wrWhy, "wr-strip") && untouched(), "wr refuse: no source for the entered strip (R-9), nothing written"); g_r9SrcMax = 2048;
  g_r9NCalls = 0; g_r9Calls[0] = 0;
  const int rr = WrRestore(in);
  Chk(rr == 1 && g_wr.done && g_shift[0] == -256 && g_epoch == 5 && g_ttShift[0] == -256, "wr restore: PASS, window shift and epoch from the map, terrain shift -256");
  Chk(!strcmp(g_r9Calls, "MRDBCSKAMRDBCSKAMRDBCSKAMRDBCSKA"), "wr restore: R-9 built the entered column EA's way (4 cells)");
  bool cellsEq = true, descEq = true, shapesEq = true, modelsEq = true, keysEq = true;
  for (int i = 0; i < n; i++) {
    const DWORD ca = RD(A32(a.vec) + 4 * i), cb = RD(A32(b.vec) + 4 * i), da = A32(a.desc) + 0x70 * i, db = A32(b.desc) + 0x70 * i;
    static const int kOff[] = { 4, 8, 0xC, 0x10, 0x14, 0x18, 0x40, 0x44, 0x48, 0x4C };
    for (int k = 0; k < 10; k++) cellsEq &= RD(ca + kOff[k]) == RD(cb + kOff[k]);
    cellsEq &= *(BYTE*)(DWORD_PTR)(ca + 0x50) == *(BYTE*)(DWORD_PTR)(cb + 0x50);
    static const int kD[] = { 0, 4, 8, 0xC, 0x10, 0x14, 0x20, 0x24, 0x28 };
    for (int k = 0; k < 9; k++) descEq &= RD(da + kD[k]) == RD(db + kD[k]);
    shapesEq &= RF(RD(da + 0x38) + 0x10) == RF(RD(db + 0x38) + 0x10) && RF(RD(ca + 0x70) + 0x10) == RF(RD(db + 0x38) + 0x10) && RF(RD(ca + 0x70) + 0x18) == RF(RD(db + 0x38) + 0x18);
    modelsEq &= RF(RD(ca + 0x6C) + 0xB0) == RF(RD(cb + 0x6C) + 0xB0) && RF(RD(ca + 0x6C) + 0xB8) == RF(RD(cb + 0x6C) + 0xB8);
    int sx, sz; R7Src(ca, &sx, &sz); keysEq &= sx == (int)RD(cb + 4) + 256 && sz == (int)RD(cb + 8);
  }
  Chk(cellsEq, "wr restore: every cell's x, z, size, centre, rect and flag byte equal the world built at the shifted origin");
  Chk(descEq, "wr restore: every descriptor position and frame equal the world built at the shifted origin");
  Chk(shapesEq, "wr restore: every cell physics shape (kept and rebuilt) at its descriptor's place in the shifted world");
  Chk(modelsEq, "wr restore: every cell scene model translation equals the shifted world");
  Chk(keysEq, "wr restore: R-7 source keys are the world-file places (entered cells: source x 1024)");
  { bool tm = true, bl = true;   // type map and blend tables rotated as in the shifted world (content moved, margins wrapped)
    for (int k = 0; k < 256 * 256; k++) { const int x = 4 * (k % 256); if (x < 512) tm &= RD(A32(a.tIdx) + 4 * k) == RD(A32(b.tIdx) + 4 * k) && a.tUni[k] == b.tUni[k]; }
    for (int k = 0; k < 64 * 64; k++) { const int x = 16 * (k % 64); if (x < 512) bl &= RD(A32(a.lay0) + 4 * k) == RD(A32(b.lay0) + 4 * k) && RD(A32(a.lay1) + 4 * k) == RD(A32(b.lay1) + 4 * k); }
    Chk(tm && bl, "wr restore: type map and blend layers equal the shifted world on the kept content"); }
  Chk(RF(A32(e2) + 0x30) == 344.0f && RF(A32(e2) + 0x10) == 344.0f && RF(A32(e1) + 0x30) == 100.0f, "wr restore: the kept road moved (and its recompute ran), the held one did not");
  Chk(RD(A32(rn) + 0x34) == A32(rlist) + 4 && RD(A32(rlist)) == A32(e2) && g_wr.nHeld == 1 && g_wr.held[0].kind == 'r' && g_wr.held[0].x == 100 && g_wr.held[0].p == A32(e1),
      "wr rule 4: the road leaving the box is out of its list and held (x 100, origin frame)");
  { char why[96]; Chk(WrScan(why, sizeof why) == 0, "wr H2: the vacated-range scan passes after the restore");
    const DWORD c = RD(A32(a.vec) + 4 * 5); RD(c + 4) += 256; Chk(WrScan(why, sizeof why) == 1 && !strncmp(why, "cell slot 5", 11), "wr H2: a cell off its slot fails the scan"); RD(c + 4) -= 256;
    RD(A32(rn) + 0x34) = A32(rlist) + 8; RD(A32(rlist) + 4) = A32(e1); Chk(WrScan(why, sizeof why) >= 1, "wr H2: a held road back in a list fails the scan"); RD(A32(rn) + 0x34) = A32(rlist) + 4;
    g_wr.heldSig = WrHeldSig("r:100:40", 8, &g_wr.heldCnt); g_wr.heldSet = 1;
    Chk(WrScan(why, sizeof why) == 0, "wr H2: the held list equals the map's (F15)");
    g_wr.heldSig = WrHeldSig("r:100:40 p:7:7:1", 16, &g_wr.heldCnt);
    Chk(WrScan(why, sizeof why) == 1 && !strncmp(why, "held list", 9), "wr H2: a held list that differs from the map's fails the scan (damaged, F15)");
    g_wr.heldSet = 0; }
  // F1: the map must name the loaded save (place key, clock, witness); a plant is written once
  { const LONG sd = g_damaged; strcpy(g_wr.key, "0123456789abcdef"); strcpy(g_wr.place, "0123456789abcdef-01234567"); strcpy(g_wr.witness, "1f:120,-64"); g_wr.ticks = 77;
    strcpy(g_wrIdPlace, g_wr.place); strcpy(g_wrIdWitness, g_wr.witness); g_wrIdTicks = 77; g_wrIdSet = 1; g_damaged = 0;
    Chk(WrKeyCheck("0123456789abcdef") == 0 && !g_damaged && !g_wrIdSet, "wr check: the map names the loaded save (same place, clock and witness)");
    g_wrIdSet = 1; g_wrIdTicks = 78; Chk(WrKeyCheck("0123456789abcdef") == 2 && g_damaged, "wr check: another clock (an older backup of the slot): damaged"); g_damaged = 0;
    g_wrIdSet = 1; g_wrIdTicks = 77; strcpy(g_wrIdWitness, "1f:120,-63"); Chk(WrKeyCheck("0123456789abcdef") == 2 && g_damaged, "wr check: another witness: damaged"); g_damaged = 0;
    g_wrIdSet = 1; strcpy(g_wrIdWitness, g_wr.witness); strcpy(g_wrIdPlace, "0123456789abcdef-76543210"); Chk(WrKeyCheck("0123456789abcdef") == 2 && g_damaged, "wr check: another save id (Save As): damaged"); g_damaged = 0;
    Chk(WrKeyCheck("0123456789abcdef") == 2 && g_damaged, "wr check: no save identity at the check: damaged"); g_damaged = 0;
    g_wrPlantOn = 1; WrPlantSaved(8); const int keep = g_wrPlantOn; WrPlantSaved(0);
    Chk(keep == 1 && g_wrPlantOn == 0, "wr plant: cleared after its first good save, kept after a failed one");
    g_wr.key[0] = 0; g_damaged = sd; }
  // ponds at H1b: the pond hook after a restore
  { BYTE* pd = (BYTE*)TtZ(0x600); const DWORD p = A32(pd); const LONG sDm = g_damaged; g_damaged = 0;
    RF(p + 0x230) = 300.0f; RF(p + 0x234) = 40.0f; RF(p + 0x524) = 280.0f; RD(p + 0x21C) = 280; RD(p + 0x224) = 320;
    const LONG sh0 = g_wrPondsShifted;
    Chk(WrPondLoaded(p, 7) == 1 && RF(p + 0x230) == 44.0f && RF(p + 0x524) == 24.0f && (int)RD(p + 0x21C) == 24 && (int)RD(p + 0x224) == 64 && g_wrPondsShifted == sh0 + 1,
        "wr H1b: a pond in the box moves by S (seed, lookup rect, int rect)");
    Chk(g_damaged == 0 && g_wrFkSurf == 1 && g_wrFkSurfX == 44.0f, "wr H1b: a kept pond's surface is rebuilt EA's way after the shift (seed already moved), not damaged (G-625)");
    { RF(p + 0x230) = 300.0f; RF(p + 0x524) = 280.0f; RD(p + 0x21C) = 280; RD(p + 0x224) = 320; g_wrFkSurfOk = 0;
      Chk(WrPondLoaded(p, 7) == 1 && g_damaged == 1 && g_wrFkSurf == 2, "wr H1b: a surface rebuild that yields nothing marks damaged (G-625)"); g_wrFkSurfOk = 1; g_damaged = 0; }
    { const int sh = g_wr.nHeld; const LONG r0 = g_wrPondRange; RF(p + 0x230) = 300.0f; RF(p + 0x524) = 280.0f; RD(p + 0x21C) = 280; RD(p + 0x224) = 8448; g_wrFkRefs = g_wrFkUnrefs = 0;
      Chk(WrPondLoaded(p, 7) == 0 && g_damaged == 1 && g_wrPondRange == r0 + 1 && g_wr.nHeld == sh + 1 && RF(p + 0x230) == 300.0f && g_wrFkSurf == 2,
          "wr H1b: a pond whose shifted rect reaches 8192 m (8448 - 256) is held, not shifted, and marks damaged (G-656)");
      RD(p + 0x224) = 8447; RF(p + 0x52C) = 320.0f; RF(p + 0x528) = RF(p + 0x530) = 0.0f; Chk(WrPondFits(NULL, 0, 0, 0) == 1, "wr range: nothing to check fits");
      { Item one; memset(&one, 0, sizeof one); one.p = p; one.holder = H_POND;
        Chk(WrPondFits(&one, 1, -256, 0) == 1 && WrPondFits(&one, 1, -255, 0) == 0 && WrPondFits(&one, 1, -8472.5f, 0) == 1 && WrPondFits(&one, 1, -8473, 0) == 0,
            "wr range: 8191 fits, 8192 does not; -8192.5 fits, -8193 does not (writer floor(v + 0.5) * 4 in a short; lowest x 280)"); }
      g_wr.nHeld = sh; g_damaged = 0; RD(p + 0x224) = 320; }
    { const int sh = g_wr.nHeld; g_wr.nHeld = kWrHeldCap; RF(p + 0x230) = 100.0f; g_wrFkRefs = g_wrFkUnrefs = 0;
      Chk(WrPondLoaded(p, 7) == 1 && !g_wrFkRefs && !g_wrFkUnrefs && g_damaged == 1 && RF(p + 0x230) == 100.0f, "wr H1b: a full held list keeps the leaving pond (not destroyed) and marks damaged (F14)");
      g_wr.nHeld = sh; g_damaged = 0; }
    RF(p + 0x230) = 100.0f; g_wrFkRefs = g_wrFkUnrefs = 0;
    Chk(WrPondLoaded(p, 7) == 0 && g_wrFkRefs == 1 && g_wrFkUnrefs == 1 && g_wr.nHeld == 2 && g_wr.held[1].kind == 'p' && g_wr.held[1].x == 100, "wr H1b: a pond leaving the box is not instantiated (EA's AddRef / Release) and held");
    g_wrPondCallee = A32((void*)FkPondLoad); DWORD edi = 0;
    Chk(WrFkPondCall(p, 300, 40, 1, &edi) == 1 && edi == p && RF(p + 0x230) == 44.0f, "wr H1b thunk: a kept pond: true, edi kept");
    Chk(WrFkPondCall(p, 100, 40, 1, &edi) == 0 && edi == 0, "wr H1b thunk: a dropped pond: false and edi 0 (EA frees nothing, stores nothing)");
    const LONG sh1 = g_wrPondsShifted;
    Chk(WrFkPondCall(p, 300, 40, 0, &edi) == 0 && edi == p && g_wrPondsShifted == sh1, "wr H1b thunk: EA's failed load passes through untouched");
    g_wrPondCallee = sPond; g_wr.nHeld = 1; _aligned_free(pd); g_damaged = sDm; }
  // ---- R-9 re-entry of held content (G-622): the held road and a held pond come back when their source enters ----
  { BYTE* pvec = (BYTE*)TtZ(16); RD(A32(wm) + 0x100) = A32(pvec); RD(A32(wm) + 0x104) = A32(pvec); RD(A32(wm) + 0x108) = A32(pvec) + 16;
    WrHeldAdd('p', 0, 0, 100.0f, 40.0f, 0, 7);
    { char t[64]; Chk(WrHeldText(t, sizeof t) > 0 && !strcmp(t, "r:100:40 p:100:40:7"), "wr map: a held pond keeps its world-file index"); }
    g_wrPondNew = FkPondNew; g_wrFkNewIdx = 0; g_wrFkRefs = g_wrFkUnrefs = 0;
    const int t0 = g_ttShift[0]; g_ttShift[0] = 0;   // a later slide back by +256 lets region (0, 0) column 0 enter again
    R9Cell c[1]; memset(c, 0, sizeof c); c[0].sx = 0; c[0].sz = 0; const char* why = NULL;
    RD(A32(wm) + 0x108) = A32(pvec);   // no room for a pond
    Chk(WrReenterPlan(c, 1, 256, 0, &why) == -1 && why && !strcmp(why, "r9-held-pond-room"), "r9 re-entry: no room in EA's pond vector refuses before any write");
    RD(A32(wm) + 0x108) = A32(pvec) + 16;
    R9Cell away[1]; memset(away, 0, sizeof away); away[0].sx = 768;
    Chk(WrReenterPlan(away, 1, 256, 0, &why) == 0 && g_wr.nPlan == 0, "r9 re-entry: held content outside the entered sources stays held");
    Chk(WrReenterPlan(c, 1, 256, 0, &why) == 0 && g_wr.nPlan == 2, "r9 re-entry: the held road and pond in the entered source are planned");
    { g_wrPondNew = FkPondNewFail; Chk(WrReenter() == 0 && g_wr.nHeld == 1 && g_wr.held[0].kind == 'p' && g_wr.nRe == 1, "r9 re-entry: a failed pond step leaves no empty held entry (compacted, F14)");
      WrReenterUndo(); Chk(g_wr.nHeld == 2 && g_wr.nRe == 0 && RD(A32(rn) + 0x34) == A32(rlist) + 4 && RF(A32(e1) + 0x30) == 100.0f, "r9 re-entry: its rollback holds the road again (two held)");
      g_wrPondNew = FkPondNew; Chk(WrReenterPlan(c, 1, 256, 0, &why) == 0 && g_wr.nPlan == 2, "r9 re-entry: planned again after the failed step"); }
    { g_wrFkSurfOk = 0; const int u0 = g_wrFkUnrefs, b0 = g_wrFkBuilds;
      Chk(WrReenter() == 0 && g_wrFkUnrefs == u0 + 1 && RD(A32(wm) + 0x104) == A32(pvec) && g_wrFkBuilds == b0, "r9 re-entry: a pond whose surface is not rebuilt is released, not stored; the step fails (G-625)");
      WrReenterUndo(); g_wrFkSurfOk = 1; Chk(WrReenterPlan(c, 1, 256, 0, &why) == 0 && g_wr.nPlan == 2, "r9 re-entry: planned again after the surface failure"); }
    { g_wrFkBuildOk = 0; const int b0 = g_wrFkBuilds;
      Chk(WrReenter() == 0 && g_wrFkBuilds == b0 + 1 && g_wr.nRe == 2, "r9 re-entry: a water grid that is not rebuilt fails the step (G-626)");
      const LONG sd = g_damaged; g_damaged = 0; WrReenterUndo();
      Chk(g_damaged == 1 && g_wr.nHeld == 2 && RD(A32(wm) + 0x104) == A32(pvec), "r9 re-entry rollback: pond out again; a grid not rebuilt after it marks damaged"); g_damaged = sd; g_wrFkBuildOk = 1;
      g_wrGridBuild = FkGridBuildFault; Chk(WrReenterPlan(c, 1, 256, 0, &why) == 0 && WrReenter() == 0, "r9 re-entry: a fault in the grid build is caught and fails the step");
      g_damaged = 0; WrReenterUndo(); g_damaged = sd; g_wrGridBuild = FkGridBuild; Chk(WrReenterPlan(c, 1, 256, 0, &why) == 0 && g_wr.nPlan == 2, "r9 re-entry: planned again after the grid failures"); }
    { const LONG r0 = g_wrPondRange; const float sT = g_wr.reT[0]; g_wr.reT[0] = 8100.0f; const int u0 = g_wrFkUnrefs, s0 = g_wrFkSurf;
      Chk(WrReenter() == 0 && g_wrPondRange == r0 + 1 && g_wrFkUnrefs == u0 + 1 && g_wrFkSurf == s0 && RD(A32(wm) + 0x104) == A32(pvec),
          "r9 re-entry: a pond that would leave the signed short range is refused before any write (r9-held-pond-range, G-656)");
      g_wr.reT[0] = sT; WrReenterUndo(); Chk(WrReenterPlan(c, 1, 256, 0, &why) == 0 && g_wr.nPlan == 2, "r9 re-entry: planned again after the range refusal"); }
    g_wrFkSurf = g_wrFkPosts = g_wrFkBuilds = 0; g_wrFkRefs = g_wrFkUnrefs = 0;
    Chk(WrReenter() == 1 && g_wr.nHeld == 0 && g_wr.nRe == 2, "r9 re-entry: both came back, nothing held");
    Chk(g_wrFkSurf == 1 && g_wrFkSurfX == 356.0f && g_wrFkPosts == 1 && g_wrFkRect[0] == 336 && g_wrFkRect[2] == 376 && g_wrFkBuilds == 1,
        "r9 re-entry: the pond's surface is rebuilt at its shifted seed, its shifted rect posted, the water grid rebuilt once (G-625, G-626)");
    { const int sNre = g_wr.nRe; WrRunEnd(); WrReenterUndo();
      Chk(RD(A32(rn) + 0x34) == A32(rlist) + 8 && g_wr.nHeld == 0, "r9 re-entry: a later run's rollback (after FreeRun) leaves it in place (F2)");
      g_wr.nRe = sNre; g_wr.reThisRun = 1; }
    const DWORD np = RD(A32(pvec));
    Chk(RD(A32(rn) + 0x34) == A32(rlist) + 8 && RD(A32(rlist) + 4) == A32(e1) && RF(A32(e1) + 0x30) == 356.0f && RF(A32(e1) + 0x10) == 356.0f,
        "r9 re-entry: the road is back in its RN list at its world-file place plus the shift (100 + 256), recomputed");
    Chk(g_wrFkNewIdx == 7 && RD(A32(wm) + 0x104) == A32(pvec) + 4 && np && RF(np + 0x230) == 356.0f && g_wrFkRefs == 1,
        "r9 re-entry: the pond is made EA's way from its world-file index, shifted, AddRef'd and stored in WM+0x100");
    WrReenterUndo();
    Chk(g_wrFkBuilds == 2 && g_wrFkPosts == 2, "r9 re-entry rollback: the pond's rect is posted again and the water grid rebuilt without it (G-626)");
    Chk(RD(A32(rn) + 0x34) == A32(rlist) + 4 && RF(A32(e1) + 0x30) == 100.0f && RD(A32(wm) + 0x104) == A32(pvec) && g_wrFkUnrefs == 1 && g_wr.nHeld == 2,
        "r9 re-entry rollback: road out of its list at the world-file place, pond released, both held again");
    g_ttShift[0] = t0; g_wrPondNew = EaWrPondNew; _aligned_free((void*)(DWORD_PTR)np);
    for (int i = 0; i < g_wr.nHeld; i++) if (g_wr.held[i].kind == 'r') { g_wr.held[0] = g_wr.held[i]; break; }
    g_wr.nHeld = 1; RD(A32(wm) + 0x100) = RD(A32(wm) + 0x104) = RD(A32(wm) + 0x108) = 0; _aligned_free(pvec); }
  { char t[64]; Chk(WrHeldText(t, sizeof t) > 0 && !strcmp(t, "r:100:40"), "wr map: the held list as written to the sidecar"); }
  // RN teardown 0xB7E960: the held road goes back into its list before EA's clear-all frees the lists
  WrRnClearPre(0, 0, 0, 0, 0, 0, 0, A32(rn) + 4, 0);
  Chk(RD(A32(rn) + 0x34) == A32(rlist) + 4 && g_wr.rn == A32(rn), "wr teardown: another network's teardown leaves the held road held");
  WrRnClearPre(0, 0, 0, 0, 0, 0, 0, A32(rn), 0);
  Chk(RD(A32(rn) + 0x34) == A32(rlist) + 8 && RD(A32(rlist) + 4) == A32(e1) && !g_wr.rn && !g_wr.held[0].p, "wr teardown: the RN teardown puts the held road back first (EA frees it)");
  g_wr.rn = A32(rn);
  // F22: roads hashed by key point, order-free, positions minus the offset
  { R9HCell hc[1] = { { 0, 0, 0 } }, hs[1] = { { 0, 512, 0 } }; DWORD h0[4], h1[4], h2[4];
    R9HashWorld("t", A32(rn), 0, hc, 1, 0, 0, h0);
    WrHeld rh; memset(&rh, 0, sizeof rh); rh.kind = 'r'; rh.p = A32(e1); Apply(WrRoadItem(rh), kWrAll, 512.0f, 0.0f);
    R9HashWorld("t", A32(rn), 0, hs, 1, 512, 0, h1); R9HashWorld("t", A32(rn), 0, hs, 1, 0, 0, h2);
    Apply(WrRoadItem(rh), kWrAll, -512.0f, 0.0f);
    Chk(h0[1] >= 1 && h0[0] == h1[0] && h0[1] == h1[1] && h2[0] != h0[0], "F22: a road moved by 512 hashes as the unmoved one minus the offset, not without it");
    Chk(R9HashSafe("t", 0x10, 0x10, hc, 1, 0, 0, 0, 0) == -1, "F24: a bad pointer in the hash log is caught (no fault)"); }
  // world quit: nothing held is left (the teardown put it back)
  WrQuit();
  Chk(RD(A32(rn) + 0x34) == A32(rlist) + 8 && RD(A32(rlist) + 4) == A32(e1) && !g_wr.done && !g_wr.nHeld, "wr quit: the road is in its list once (no second add)");
  { const int si = g_inferred; const LONG sr7 = g_r7On; g_r7On = 1; g_inferred = 0; Chk(WrBootNeeds(true, 0) && strstr(WrBootNeeds(true, 0), "InferredSlots"), "wr boot: InferredSlots=0 keeps window restore off (F8)");
    g_inferred = 1; Chk(WrBootNeeds(true, 1) && strstr(WrBootNeeds(true, 1), "PaintPager"), "wr boot: PaintPager=1 keeps window restore off (F21)");
    Chk(!WrBootNeeds(true, 0) && !WrBootNeeds(true, 2), "wr boot: ready with every switch (PaintPager 0 or its test arm 2)");
    Chk(kWrSite[kWrRnClear].a == 0xB7E960 && kWrSite[kWrRnClear].b[5] == 0xE8, "wr site: the RN teardown entry is listed"); g_inferred = si; g_r7On = sr7; }
  R9Free(); R7Reset("self-check");
  g_ttShift[0] = g_ttShift[1] = 0; g_ttActive = 0; memset(&g_tt, 0, sizeof g_tt); g_shift[0] = g_shift[1] = 0; g_epoch = 0;

  // ---- the live slide's paths with r.load = 0 ----
  { TtFake c; memset(&c, 0, sizeof c); TtFakeBuild(c, 256); const Win w = { 0.0f, 1024.0f, 0.0f, 1024.0f };
    g_wrLoading = 0; Chk(TtGateW(c, -256, 0, w, NULL, 0, NULL, 0, false) == -1 && !strcmp(g_ttWhy, "r8-needs-gridkeys"), "wr live: R-8 still needs G in a live slide");
    g_wrLoading = 1; Chk(TtGateW(c, -256, 0, w, NULL, 0, NULL, 0, false) == 0 && g_ttActive, "wr live: only the load-time run takes R-8 without G"); g_wrLoading = 0;
    g_ttActive = 0; memset(&g_tt, 0, sizeof g_tt); TtFakeFree(c); }
  { g_beforeL = FkWrBefore; g_afterL = FkWrAfter; g_wrFkBefore = g_wrFkAfter = 0;
    ResetRun(); g_r.nDirs = 1; Chk(Slice(0) == 1 && g_wrFkBefore == 1 && g_wrFkAfter == 1, "wr live: a live run calls the camera hooks around L");
    ResetRun(); g_r.nDirs = 1; g_r.load = 1; Chk(Slice(0) == 1 && g_wrFkBefore == 1 && g_wrFkAfter == 1, "wr load: the load-time run calls no camera hook");
    ResetRun(); g_beforeL = sBl; g_afterL = sAl; }
  { BYTE nb[5]; WrPatchBytes(nb, kWrSite[0].b, 0xC6D16E, 0x10001000); Chk(nb[0] == 0x68 && *(DWORD*)(nb + 1) == 0x10001000, "wr site H1: the push gets the thunk address");
    WrPatchBytes(nb, kWrSite[1].b, 0xC6AFCD, 0x10001000); Chk(nb[0] == 0xE8 && *(DWORD*)(nb + 1) == 0x10001000 - 0xC6AFD2, "wr site H1b: the call gets rel32 to the thunk");
    Chk(*(const DWORD*)(kWrSite[1].b + 1) + 0xC6AFD2 == 0xB63340 && *(const DWORD*)(kWrSite[2].b + 1) + 0xC6D3E9 == 0x78F2B0 && *(const DWORD*)(kWrSite[0].b + 1) == 0xC622D0,
        "wr sites: the bytes checked name EA's callees (pond load, world event, world init)"); }

  // ---- G-621: a live one-way slide with R-9 ready: the full leaving column is R-9's, other content still refuses ----
  { const Win w = { 0.0f, 1024.0f, 0.0f, 1024.0f }; const float dx = -256.0f;
    Item T[kFc * kFr + 4]; const int nT = EnumCells(A32(b.owner), T, kFc * kFr + 4);
    Item P[kFc * kFr + 1]; int nP = 0; DWORD keep70[kFc * kFr + 4];
    for (int i = 0; i < nT; i++) { const DWORD sh = R9Alloc(0x20); keep70[i] = RD(T[i].p + 0x70); RD(T[i].p + 0x70) = sh; RF(sh + 0x10) = (float)(int)RD(T[i].p + 4) + 128.0f; RF(sh + 0x18) = (float)(int)RD(T[i].p + 8) + 128.0f;
                                   memset(&P[nP], 0, sizeof P[nP]); P[nP].p = sh; P[nP].holder = H_SHAPE; nP++; }
    const DWORD other = R9Alloc(0x20); RF(other + 0x10) = 10.0f; RF(other + 0x18) = 40.0f;   // an object's shape in the leaving column
    memset(&P[nP], 0, sizeof P[nP]); P[nP].p = other; P[nP].holder = H_SHAPE; nP++;
    ResetRun(); g_r.oneWay = 1; g_r.items[PS_T] = T; g_r.n[PS_T] = nT; g_r.items[PS_P] = P; g_r.n[PS_P] = nP;
    Pre pr; memset(&pr, 0, sizeof pr); g_preR9Own = 0; Precheck(T, nT, w, dx, 0.0f, -1, &pr);
    Chk(nT == 16 && pr.dropped == 4, "G-621: R-9 off, the 4 leaving cells count as dropped (dropped-column-occupied, as before)");
    memset(&pr, 0, sizeof pr); g_preR9Own = 1; Precheck(T, nT, w, dx, 0.0f, -1, &pr); g_preR9Own = 0;
    Chk(pr.dropped == 0 && pr.inexact == 0, "G-621: R-9 ready, the full leaving column of cells is R-9's (not dropped)");
    const int own = R9SplitShapes(g_r, w, dx, 0.0f);
    bool tail = true; for (int i = g_r.n[PS_P]; i < g_r.nPFull; i++) { const DWORD sh = P[i].p; tail &= sh != other && RF(sh + 0x10) < 256.0f; }
    Chk(own == 4 && g_r.n[PS_P] == nP - 4 && g_r.nPFull == nP && tail, "G-621: the 4 leaving cells' shapes go after the slice (kept for R9Remap), the rest stays");
    memset(&pr, 0, sizeof pr); g_preR9Own = 1; Precheck(P, g_r.n[PS_P], w, dx, 0.0f, -1, &pr); g_preR9Own = 0;
    Chk(pr.dropped == 1 && pr.firstDrop && pr.firstDrop->p == other, "G-621: content R-9 does not own (an object's shape) still refuses dropped-column-occupied");
    int rootOut = 0; for (int i = 0; i < g_r.n[PS_P]; i++) { const float x = RF(P[i].p + 0x10); rootOut += P[i].p != other && x + dx < 0; }
    Chk(rootOut == 0, "G-621: no kept cell shape leaves the physics root (no -5)");
    { int moved = 0; for (int i = 0; i < nT; i++) moved += RF(RD(T[i].p + 0x70) + 0x10) < 256.0f; g_stripBuild = 0;
      Chk(R9Gate(NULL, 0, -256, 0, 1) == 0 && moved == 4, "G-621: R-9 off, the gate is off, so nothing is split (the slide refuses as before)"); g_stripBuild = 1; }
    for (int i = 0; i < nT; i++) RD(T[i].p + 0x70) = keep70[i];
    ResetRun(); }
  // ---- StripProve bypass (test only) and the effects entry with Effects=1 (G-624) ----
  { char list[1536]; const int sTt = g_ttActive, pInf = g_inferred, sFx = g_uhFx, sPv = g_r9Proven, sKr = g_kitRelease, sGt = g_r9GridTest;
    int (*sSh)(DWORD) = g_r9Shell; wchar_t sPack[MAX_PATH]; wcscpy(sPack, g_r9Pack);
    g_ttActive = 1; g_inferred = 0; g_uhFx = 0; g_stubsMapped = 0; g_proveBypass = 0;
    const int un0 = Unmapped(0, 0, 0, list, sizeof list);
    Chk(strstr(list, "Swarm") && strstr(list, "window restore at load") && strstr(list, "G footprint"), "prove: without the bypass effects, window restore and the G footprint entry are listed");
    g_proveBypass = 1; const LONG b0 = g_proveBypassed; const int un1 = Unmapped(0, 0, 0, list, sizeof list); g_proveBypass = 0;
    Chk(un1 == un0 - 3 && g_proveBypassed == b0 + 3 && !strstr(list, "Swarm") && !strstr(list, "window restore at load") && !strstr(list, "G footprint") && strstr(list, "terrain entered strip"),
        "prove: the bypass lets exactly those three through (logged), every other entry stays");
    g_uhFx = 1; const int un2 = Unmapped(0, 0, 0, list, sizeof list);
    Chk(un2 == un0 - 1 && !strstr(list, "Swarm") && !strstr(list, "restarted"), "G-624: Effects=1 takes the effects entry off the list; its note is logged, not counted");
    g_uhFx = 0;
    const char* why = NULL;
    g_r9Proven = 0; Chk(!ProveGuard(&why), "prove guard: StripProve=0 refuses");
    g_r9Proven = 1; g_kitRelease = 1; wcscpy(g_r9Pack, L"C:\\D\\ts3native\\atlas\\sets\\AtlasStripSet\\AtlasStripSet.strip.package"); g_r9GridTest = 1; g_r9Shell = NULL;
    Chk(!ProveGuard(&why) && strstr(why, "release"), "prove guard: a release ini ([Kit] Release=1) refuses");
    g_kitRelease = 0;
    Chk(ProveGuard(&why) == 1, "prove guard: an Atlas generated set passes");
    wcscpy(g_r9Pack, L"C:\\D\\ts3native\\atlas\\sets\\MyTown\\MyTown.strip.package");
    Chk(!ProveGuard(&why) && strstr(why, "Atlas"), "prove guard: a set that is not an Atlas generated set refuses");
    g_r9GridTest = 0; wcscpy(g_r9Pack, L"C:\\D\\none\\ts3native\\atlas\\sets\\AtlasNone\\AtlasNone.strip.package");
    Chk(!ProveGuard(&why) && strstr(why, "installed"), "prove guard: the set's main world file must be installed");
    g_ttActive = sTt; g_inferred = pInf; g_uhFx = sFx; g_r9Proven = sPv; g_kitRelease = sKr; g_r9GridTest = sGt; g_r9Shell = sSh; wcscpy(g_r9Pack, sPack); }
  TtFakeFree(a); TtFakeFree(b); _aligned_free(flags); _aligned_free(g_r9Pool); g_r9Pool = NULL; _aligned_free(rn); _aligned_free(wm); _aligned_free(rlist); _aligned_free(e1); _aligned_free(e2); _aligned_free(rw);
  memset(&g_wr, 0, sizeof g_wr); g_wrLoads = g_wrRestored = g_wrPlain = g_wrRefused = g_wrFailed = g_wrPondsShifted = g_wrPondsDropped = g_wrRoadsHeld = g_wrRoadsBack = g_wrScans = g_wrScanBad = 0;
  g_r9Gates = g_r9Ready = g_r9Refused = g_r9Built = g_r9Undone = 0; g_r9GridTest = 0; g_r9Shell = sShell;
  g_stripBuild = sSb; g_terrainSlide = sTs; g_r9ShapeOk = sOk; g_inferred = sInf; g_quiet = sq; g_wrOn = sOn; g_r7On = sR7;
  g_modelWrite = sMw; g_elemFix = sEf; g_wrRef = EaWrRef; g_wrUnref = EaWrUnref; g_wrSurface = EaWrSurface; g_wrGridDirty = EaWrGridDirty; g_wrGridBuild = EaWrGridBuild;
  g_wrSurfaces = g_wrSurfaceBad = g_wrGridPosts = g_wrGridBuilds = g_wrGridBad = g_wrPondRange = 0;
}
