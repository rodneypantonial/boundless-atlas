// Sea in the window, offline self-check (included after rebase-sea.inl): a fake world manager with a sea of four
// 256 m main tiles in a row and one horizon tile; which tiles a +256 m slide rebuilds, the rollback, the switch,
// a missing sea, a failed and a faulting rebuild, the range backstop.

static DWORD g_seaFk[16]; static int g_seaFkN, g_seaFkOk = 1;
static int FkSeaBuild(DWORD t) { if (g_seaFkN < 16) g_seaFk[g_seaFkN] = t; g_seaFkN++; return g_seaFkOk; }
static int FkSeaFault(DWORD) { RaiseException(0xE0000002, 0, 0, NULL); return 1; }
static bool SeaFkHas(DWORD t) { for (int i = 0; i < g_seaFkN && i < 16; i++) if (g_seaFk[i] == t) return true; return false; }

static void SelfCheckSea() {
  const int sOn = g_seaOn, sq = g_quiet; int (*sB)(DWORD) = g_seaTileBuild; g_quiet = 1;
  BYTE* wm = (BYTE*)calloc(1, 0x200); BYTE* sea = (BYTE*)calloc(1, 0x300); DWORD* vec = (DWORD*)calloc(8, 4);
  BYTE* tl[5]; for (int i = 0; i < 5; i++) tl[i] = (BYTE*)calloc(1, 0x2FA0);
  const DWORD W = (DWORD)(DWORD_PTR)wm, S = (DWORD)(DWORD_PTR)sea; DWORD T[5];
  for (int i = 0; i < 5; i++) { T[i] = (DWORD)(DWORD_PTR)tl[i]; vec[i] = T[i]; }
  RD(W + 0x60) = S; RD(S + 0x2C8) = (DWORD)(DWORD_PTR)vec; RD(S + 0x2CC) = (DWORD)(DWORD_PTR)(vec + 5);
  for (int i = 0; i < 4; i++) { RF(T[i] + 0x220) = 256.0f * i; RF(T[i] + 0x224) = 0; RF(T[i] + 0x228) = 256.0f * (i + 1); RF(T[i] + 0x22C) = 256.0f; }
  SEA_HZ(T[4]) = 1; RF(T[4] + 0x220) = -4000; RF(T[4] + 0x224) = -4000; RF(T[4] + 0x228) = 5024; RF(T[4] + 0x22C) = 0;
  RD(T[1] + 0x2EC0) = 5;   // only tile 1 has water
  g_seaTestWm = W; g_seaTileBuild = FkSeaBuild; g_seaFkOk = 1;
  g_seaOn = 0; g_seaFkN = 0;
  Chk(SeaStep(256, 0) == 1 && g_seaFkN == 0 && g_seaN == 0, "sea: SeaWindow=0 rebuilds nothing");
  g_seaOn = 1; g_seaFkN = 0; const LONG st0 = g_seaSteps;
  Chk(SeaStep(256, 0) == 1 && g_seaN == 4 && g_seaFkN == 4 && g_seaSteps == st0 + 1, "sea step: four tiles rebuilt for a +256 m slide");
  { bool same = RD(S + 0x2C8) == (DWORD)(DWORD_PTR)vec && RD(S + 0x2CC) == (DWORD)(DWORD_PTR)(vec + 5) && RF(T[4] + 0x22C) == 0 && RF(T[4] + 0x228) == 5024;
    for (int i = 0; i < 4; i++) same = same && vec[i] == T[i] && RF(T[i] + 0x220) == 256.0f * i && RF(T[i] + 0x228) == 256.0f * (i + 1);
    Chk(same, "sea step: every tile stays resident in place (list and rects unchanged; the far-z horizon strip with the houseboat lot is only rebuilt by EA)"); }
  Chk(SeaFkHas(T[0]) && SeaFkHas(T[1]) && SeaFkHas(T[2]) && SeaFkHas(T[4]) && !SeaFkHas(T[3]),
      "sea step: the entering tile, the tile with water, the tile its water moves into and the horizon; not the land tile whose source is land");
  g_seaFkN = 0; SeaUndo();
  Chk(g_seaFkN == 4 && g_seaN == 0 && SeaFkHas(T[1]) && !SeaFkHas(T[3]), "sea rollback: the same tiles built again from the old terrain");
  g_seaFkN = 0; SeaUndo(); Chk(g_seaFkN == 0, "sea rollback: a second rollback (nothing recorded) builds nothing");
  Chk(SeaStep(256, 0) == 1 && g_seaN == 4, "sea step: recorded again"); SeaRunEnd(); g_seaFkN = 0; SeaUndo();
  Chk(g_seaFkN == 0, "sea rollback: after the run ended (FreeRun) a later rollback builds nothing");
  g_seaFkN = 0; Chk(SeaStep(-256, 0) == 1 && SeaFkHas(T[0]) && SeaFkHas(T[1]) && !SeaFkHas(T[2]) && SeaFkHas(T[3]) && SeaFkHas(T[4]) && g_seaN == 4,
      "sea step: a -256 m slide rebuilds the tile water moves into on the other side and the entering tile 3, not tile 2");
  SeaRunEnd();
  { const LONG b0 = g_seaBad; g_seaFkOk = 0; g_seaFkN = 0;
    Chk(SeaStep(256, 0) == 0 && g_seaBad == b0 + 4, "sea step: a failed tile rebuild fails the step"); g_seaFkOk = 1;
    const LONG sd = g_damaged; g_damaged = 0; g_seaTileBuild = FkSeaFault; SeaUndo();
    Chk(g_damaged == 1 && g_seaN == 0, "sea rollback: a faulting rebuild is caught and marks damaged"); g_damaged = sd;
    g_seaTileBuild = FkSeaFault; Chk(SeaStep(256, 0) == 0, "sea step: a faulting rebuild is caught and fails the step"); SeaRunEnd(); g_seaTileBuild = FkSeaBuild; }
  { const LONG r0 = g_seaRange; RF(T[4] + 0x228) = 12192.0f; g_seaFkN = 0;
    Chk(SeaStep(256, 0) == 1 && g_seaRange == r0 + 1, "sea range: a horizon tile reaching 12192 m is counted (backstop, G-681)"); SeaRunEnd(); RF(T[4] + 0x228) = 5024; }
  RD(W + 0x60) = 0; g_seaFkN = 0; Chk(SeaStep(256, 0) == 1 && g_seaFkN == 0, "sea step: no sea object, nothing to do"); RD(W + 0x60) = S;
  RD(S + 0x2CC) = RD(S + 0x2C8) + 3; g_seaFkN = 0; Chk(SeaStep(256, 0) == 1 && g_seaFkN == 0, "sea step: a tile vector of odd size is not walked");
  Chk(kSeaSite[0].a == 0xC0E670 && *(const DWORD*)(kSeaSite[2].b + 1) + 0xC0E6EA == 0xB62900 && *(const DWORD*)(kSeaSite[3].b + 1) + 0xC0E723 == 0xB61E50,
      "sea site: the tile rebuild calls EA's grid init 0xB62900 and surface rebuild 0xB61E50");
  // G-681: an 8192 m layout clamped into the short range; the far-x horizon strip is left empty and dropped
  { void (*sR)(DWORD) = g_seaRelease; static int rel; rel = 0; struct L { static void F(DWORD) { rel++; } }; g_seaRelease = L::F;
    BYTE* q[4]; DWORD Q[4], v4[4]; for (int i = 0; i < 4; i++) { q[i] = (BYTE*)calloc(1, 0x2FA0); Q[i] = (DWORD)(DWORD_PTR)q[i]; v4[i] = Q[i]; }
    const float R[4][4] = { { 7936, 7936, 8192, 8192 }, { 8192, -4000, 12192, 12192 }, { -4000, -4000, 12192, 0 }, { 0, 0, 256, 256 } };
    for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++) RF(Q[i] + 0x220 + 4 * k) = R[i][k];
    BYTE* s2 = (BYTE*)calloc(1, 0x300); const DWORD S2 = (DWORD)(DWORD_PTR)s2; RD(S2 + 0x2C8) = (DWORD)(DWORD_PTR)v4; RD(S2 + 0x2CC) = (DWORD)(DWORD_PTR)(v4 + 4);
    const LONG c0 = g_seaClamped, d0 = g_seaDropped;
    Chk(SeaClampTiles(S2) == 3 && rel == 1 && g_seaClamped == c0 + 2 && g_seaDropped == d0 + 1, "sea range: two tiles clamped, the empty far-x horizon strip released (EA's Release)");
    Chk(RD(S2 + 0x2CC) == RD(S2 + 0x2C8) + 12 && v4[0] == Q[0] && v4[1] == Q[2] && v4[2] == Q[3], "sea range: the list is compacted in order");
    Chk(RF(Q[0] + 0x228) == 8191.0f && RF(Q[0] + 0x22C) == 8191.0f && RF(Q[0] + 0x220) == 7936.0f && RF(Q[2] + 0x228) == 8191.0f && RF(Q[2] + 0x220) == -4000.0f && RF(Q[2] + 0x22C) == 0.0f,
        "sea range: the edge tile ends at 8191 m, the near horizon keeps -4000 m and is cut at 8191 m");
    Chk(RF(Q[3] + 0x220) == 0 && RF(Q[3] + 0x228) == 256, "sea range: an inner tile is unchanged");
    bool fits = true; for (int i = 0; i < 3; i++) fits = fits && !SeaRectOut(v4[i]); Chk(fits, "sea range: every kept tile is inside the short range");
    Chk(SeaClampTiles(S2) == 0 && rel == 1, "sea range: a second pass changes nothing");
    RD(S2 + 0x2CC) = RD(S2 + 0x2C8) + 2; Chk(SeaClampTiles(S2) == -1, "sea range: a list of odd size is not walked");
    Chk(kSeaRangeSite.a == 0xC0DD43 && *(const DWORD*)(kSeaRangeSite.b + 1) + 0xC0DD48 == 0xC0BB60, "sea range site: Sea_PostLoad calls Sea_UpdateBounds 0xC0BB60");
    g_seaRelease = sR; g_seaClamped = g_seaDropped = 0; free(s2); for (int i = 0; i < 4; i++) free(q[i]); }
  g_seaTestWm = 0; g_seaN = 0; g_seaTileBuild = sB ? sB : EaSeaTileBuild; g_seaOn = sOn; g_quiet = sq;
  g_seaSteps = g_seaTiles = g_seaBad = g_seaRange = g_seaUndos = 0;
  for (int i = 0; i < 5; i++) free(tl[i]); free(vec); free(sea); free(wm);
}
