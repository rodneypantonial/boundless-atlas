// Sea in the window (docs/022 §8.8.22, G-680), included by rebase.cpp after rebase-wr-check.inl.
// [Rebase] SeaWindow=0 (default off; acts only in the R-9 strip step, so needs StripBuild=1).
//
// EA's sea (WM+0x60, vtable 0x10739D8, ctor 0xC0DE20 at world init) is per-tile [verified]: a vector of tiles at
// sea+0x2C8 / +0x2CC, 256 m main tiles over the world bounds WM+0xB4..+0xC0 plus 4 horizon tiles 4000 m past each
// edge (rects by 0xC0E820 / 0xC0BB60, tile rect floats +0x220..+0x22C, horizon byte +0x250). Each tile's surface is
// built from the terrain at PostLoadInit (0xC0EF30) by the pond writer (grid init 0xB62900, 0xB61E50 -> 0xB60970),
// vertices in world positions; the file record 0xB074ACE6 only gives the sea level (its mesh is rebuilt at load).
// Routing reads only the sea level (0xC61670). So the resident sea is already the live window's (the bounds are the
// window's), in window-local coordinates, and the far sea is the sea level plus the far terrain: no data to hold.
//
// What a slide breaks: the terrain under the tiles moves by d, the tiles keep depth and normals of the old terrain.
// SeaStep rebuilds, with EA's own per-tile rebuild 0xC0E670 (thiscall tile, int rect* non-null, ret 4; the call
// Sea_RebuildRect 0xC0B550 makes for a dirty rect), every tile whose surface can change: a tile with vertices now,
// a main tile whose source (the tile at rect - d) has vertices or lies outside the window (entering strip), and the
// four horizon tiles (they read the edge terrain). A land tile whose source is land stays as it is (no vertices before
// or after). The result is what EA builds at the next load of the shifted world; seams follow the terrain, which the
// world tool stitches. A rollback (after R-8's tables are back) rebuilds the same tiles again (SeaUndo).
// Thread: the R-9 step and the rollback run on the main thread with the sim thread parked (as WrPondSurface).
// Residency: no tile is made, freed, moved or reordered; the list and every rect stay. The houseboat lot's reserved
// strip past the far z edge (WM+0xC0 + 8, 2048 m deep, docs/057) lies under the far-z horizon tile, which is only
// rebuilt in place by EA's writer (as at load), so the sea under a sailing hull stays drawn; the lot is not touched.
// Range backstop (G-656): tiles with a rect outside [-8192.5, 8191.5) m are counted and logged once per step; EA lays
// them out from the bounds, so a slide cannot change that (horizon tiles of a window over 4191.5 m: G-681).

#define SEA_HZ(t) (*(volatile BYTE*)(DWORD_PTR)((t) + 0x250))   // horizon tile byte
static int g_seaOn, g_seaSites;
static DWORD g_seaTestWm;                 // self-check: a fake world manager instead of [0x011ECBC4]
static int (*g_seaTileBuild)(DWORD tile); // 1 built (fakes in the self-check)
static LONG g_seaSteps, g_seaTiles, g_seaBad, g_seaRange, g_seaUndos;
static const int kSeaCap = 4096;
static DWORD g_seaSet[kSeaCap]; static int g_seaN;   // tiles the last step rebuilt (the rollback rebuilds them again)

static int EaSeaTileBuild(DWORD t) {
  const int r[4] = { (int)RF(t + 0x220), (int)RF(t + 0x224), (int)RF(t + 0x228), (int)RF(t + 0x22C) };
  ((void(__fastcall*)(DWORD, DWORD, const int*))(DWORD_PTR)0x00C0E670)(t, 0, r);
  return 1;
}
static DWORD SeaWm() { return g_seaTestWm ? g_seaTestWm : (DWORD_PTR)GetModuleHandleW(NULL) == 0x00400000 ? RD(kWorldMgrPP) : 0; }
// the tile vector, or 0 (no sea, or a vector of unexpected shape)
static int SeaTiles(DWORD* b) {
  const DWORD wm = SeaWm(), sea = wm ? RD(wm + 0x60) : 0; if (!sea) return 0;
  const DWORD vb = RD(sea + 0x2C8), ve = RD(sea + 0x2CC);
  if (!vb || ve < vb || (ve - vb) % 4 || (ve - vb) / 4 > (DWORD)kSeaCap) return 0;
  *b = vb; return (int)((ve - vb) / 4);
}
static bool SeaRectOut(DWORD t) { for (int k = 0; k < 4; k++) { const float v = RF(t + 0x220 + 4 * k); if (!(v >= -8192.5f && v < 8191.5f)) return true; } return false; }
static int SeaBuildSet(const char* when) {
  int bad = 0;
  for (int i = 0; i < g_seaN; i++) { int ok = 0; __try { ok = g_seaTileBuild(g_seaSet[i]); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; } if (ok) g_seaTiles++; else { g_seaBad++; bad++; } }
  if (bad) Log("sea %s: %d of %d tiles not rebuilt", when, bad, g_seaN);
  return bad;
}
// After the R-9 step (terrain, R-8 tables and cells at their new place): d = the terrain shift of this slide.
// 1 done (or nothing to do), 0 a tile rebuild failed (the step fails; the rollback rebuilds the set again).
static int SeaStep(float dx, float dz) {
  g_seaN = 0;
  if (!g_seaOn) return 1;
  DWORD vb = 0; const int n = SeaTiles(&vb); if (n <= 0) return 1;
  const double t0 = g_now();
  int* cnt = (int*)calloc(n, sizeof(int)); if (!cnt) { Log("sea step: out of memory"); return 0; }
  const DWORD* t = (const DWORD*)(DWORD_PTR)vb; int out = 0;
  for (int i = 0; i < n; i++) cnt[i] = (int)RD(t[i] + 0x2EC0);   // G+0: the tile's vertex count before the step
  for (int i = 0; i < n; i++) {
    const DWORD a = t[i]; bool need = SEA_HZ(a) || cnt[i] > 0;   // horizon tiles always; a tile with water now
    if (!need) {
      int src = -1;
      for (int j = 0; j < n && src < 0; j++) {
        const DWORD s = t[j]; if (SEA_HZ(s)) continue;
        bool eq = true; for (int k = 0; k < 4 && eq; k++) { const float e = RF(s + 0x220 + 4 * k) + (k & 1 ? dz : dx) - RF(a + 0x220 + 4 * k); eq = e < 0.01f && e > -0.01f; }
        if (eq) src = j;
      }
      need = src < 0 || cnt[src] > 0;   // entering strip, or its source had water
    }
    if (need) g_seaSet[g_seaN++] = a;
    out += SeaRectOut(a);
  }
  free(cnt);
  if (out) { g_seaRange += out; Log("sea step: %d tiles reach outside the signed short range [-8192.5, 8191.5) m (EA's layout, G-681)", out); }
  const int bad = SeaBuildSet("step");
  g_seaSteps++;
  Log("sea step: %d of %d tiles rebuilt for the shift (%g, %g) in %.1f ms%s", g_seaN - bad, n, dx, dz, g_now() - t0, bad ? ": FAIL" : "");
  return bad == 0;
}
// Rollback, after R-8's tables and the terrain are back: the same tiles built again from the old terrain.
static void SeaUndo() {
  if (!g_seaOn || !g_seaN) return;
  const int bad = SeaBuildSet("rollback"); g_seaUndos++;
  if (bad) SetDamaged("sea-rollback: a sea tile was not rebuilt after the rollback (G-680)");
  else Log("sea rollback: %d tiles rebuilt at the old place", g_seaN);
  g_seaN = 0;
}
static void SeaRunEnd() { g_seaN = 0; }   // FreeRun: a later run's rollback never rebuilds this run's tiles
static void SeaCounters(const char* when) {
  if (g_seaOn && (g_seaSteps || g_seaBad || g_seaRange)) Log("sea counters at %s: steps %ld, tiles rebuilt %ld, failed %ld, rollbacks %ld, out of range %ld", when, g_seaSteps, g_seaTiles, g_seaBad, g_seaUndos, g_seaRange);
}

static const WrSite kSeaSite[] = {
  { 0xC0E670, 8, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC }, "sea tile rebuild 0xC0E670" },
  { 0xC0E679, 5, { 0x83, 0x7D, 0x08, 0x00, 0x56 }, "sea tile rebuild: null rect test" },
  { 0xC0E6E5, 5, { 0xE8, 0x16, 0x42, 0xF5, 0xFF }, "sea tile grid init call 0xB62900" },
  { 0xC0E71E, 5, { 0xE8, 0x2D, 0x37, 0xF5, 0xFF }, "sea tile surface call 0xB61E50" } };
static void SeaBoot(const wchar_t* ini, bool (*readable)(DWORD, SIZE_T)) {
  g_seaTileBuild = EaSeaTileBuild;
  g_seaOn = (int)GetPrivateProfileIntW(L"Rebase", L"SeaWindow", 0, ini) == 1;
  if (!g_seaOn) return;
  g_seaSites = 0;
  for (int i = 0; i < (int)(sizeof kSeaSite / sizeof kSeaSite[0]); i++) {
    const bool m = readable(kSeaSite[i].a, kSeaSite[i].n) && !memcmp((const void*)(DWORD_PTR)kSeaSite[i].a, kSeaSite[i].b, kSeaSite[i].n);
    if (m) g_seaSites++; else Log("sea window: site %s differs", kSeaSite[i].what);
  }
  if (g_seaSites != (int)(sizeof kSeaSite / sizeof kSeaSite[0])) { g_seaOn = 0; Log("sea window: SeaWindow=1 but an EA site differs: off"); return; }
  Log("sea window: SeaWindow=1, sites %d/%d%s", g_seaSites, g_seaSites, g_stripBuild ? "" : " (acts only in the R-9 step: StripBuild=0, so never)");
}
