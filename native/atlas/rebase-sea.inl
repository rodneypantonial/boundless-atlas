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
static int g_seaOn, g_seaSites, g_seaRangeOn;   // SeaWindow (G-680), SeaRange (G-681)
static LONG g_seaClamped, g_seaDropped;
static DWORD g_seaTestWm;                 // self-check: a fake world manager instead of [0x011ECBC4]
static int (*g_seaTileBuild)(DWORD tile); // 1 built (fakes in the self-check)
static LONG g_seaSteps, g_seaTiles, g_seaBad, g_seaRange, g_seaUndos;
static const int kSeaCap = 4096;
static DWORD g_seaSet[kSeaCap]; static int g_seaN;   // tiles the last step rebuilt (the rollback rebuilds them again)

static int EaSeaTileBuild(DWORD t) {
  const int r[4] = { (int)RF(t + 0x220), (int)RF(t + 0x224), (int)RF(t + 0x228), (int)RF(t + 0x22C) };
  ((void(__fastcall*)(DWORD, DWORD, const int*))(DWORD_PTR)ATLAS_A(0x00C0E670))(t, 0, r);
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
static bool SeaRectOut(DWORD t) { for (int k = 0; k < 4; k++) if (!WrInShort(RF(t + 0x220 + 4 * k))) return true; return false; }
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
  if (out) { g_seaRange += out; Log("sea step: %d tiles reach outside the signed short range [-%.1f, %.1f) m (EA's layout, G-681)", out, g_wrSpan + 0.5f, g_wrSpan - 0.5f); }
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
  if (g_seaRangeOn && (g_seaClamped || g_seaDropped)) Log("sea range counters at %s: tiles clamped %ld, dropped %ld", when, g_seaClamped, g_seaDropped);
  if (g_seaOn && (g_seaSteps || g_seaBad || g_seaRange)) Log("sea counters at %s: steps %ld, tiles rebuilt %ld, failed %ld, rollbacks %ld, out of range %ld", when, g_seaSteps, g_seaTiles, g_seaBad, g_seaUndos, g_seaRange);
}

// ---- [Rebase] SeaRange (G-681): every sea tile inside the signed short range of its surface ----
// EA lays the tiles out from the world bounds (Sea_UpdateBounds 0xC0BB60, called once per load from Sea_PostLoad
// 0xC0DD40 at 0xC0DD43, before the build 0xC0DC60 and before the scene add 0xC0BC20 at 0xC65179) [verified]; horizon
// tiles reach 4000 m past each edge (0x1073A14 at 0xC0E87D / 0xC0E8FE / 0xC0E9B4 / 0xC0EA90). The exact fix is
// SeaLocal below (G-682); SeaRange stays as the fallback and, with SeaLocal on, clamps to the wider range only.
// Closest exact fix: SeaClamp, after EA's layout, clamps every tile rect to [-8192, 8191] m (floor(v + 0.5) * 4 then
// fits a short), and drops a tile left empty (an 8192 m world's far-x and far-z horizon strips) with EA's Release
// (vt[1] 0x692720) before it is built or added to the scene; MarkDirty 0x6FAC70 in its ctor only self-links an
// unregistered node [verified]. Visual cost in an 8192 m world: no sea past x or z = 8191 m (the far horizon strips
// and the last metre of the edge tiles, the houseboat strip of docs/057 included), where EA draws today's wrapped
// sheets. Worlds of 4192-8190 m keep shorter far horizons; smaller worlds are unchanged (nothing to clamp).
static void (*g_seaRelease)(DWORD tile);
static void EaSeaRelease(DWORD t) { ((void(__fastcall*)(DWORD, DWORD))(DWORD_PTR)RD(RD(t) + 4))(t, 0); }
static int SeaClampTiles(DWORD sea) {
  const DWORD vb = RD(sea + 0x2C8), ve = RD(sea + 0x2CC);
  if (!vb || ve < vb || (ve - vb) % 4 || (ve - vb) / 4 > (DWORD)kSeaCap) return -1;
  DWORD* t = (DWORD*)(DWORD_PTR)vb; const int n = (int)((ve - vb) / 4); int o = 0, clamped = 0, dropped = 0;
  for (int i = 0; i < n; i++) {
    const DWORD a = t[i]; bool ch = false;
    for (int k = 0; k < 4; k++) { float& v = *(float*)(DWORD_PTR)(a + 0x220 + 4 * k); const float c = v < -g_wrSpan ? -g_wrSpan : v > g_wrSpan - 1 ? g_wrSpan - 1 : v; if (c != v) { v = c; ch = true; } }
    if (!(RF(a + 0x220) < RF(a + 0x228)) || !(RF(a + 0x224) < RF(a + 0x22C))) { g_seaRelease(a); dropped++; continue; }   // empty after the clamp
    clamped += ch; t[o++] = a;
  }
  RD(sea + 0x2CC) = vb + 4 * o;
  g_seaClamped += clamped; g_seaDropped += dropped;
  if (clamped || dropped) Log("sea range: %d of %d tiles clamped to [-%.0f, %.0f] m, %d empty tiles dropped (G-681)", clamped, n, g_wrSpan, g_wrSpan - 1, dropped);
  return clamped + dropped;
}
static void __cdecl SeaClampC(DWORD sea) { __try { SeaClampTiles(sea); } __except (Fault("sea range", GetExceptionInformation())) {} }
static DWORD g_seaUpdateBounds = 0x00C0BB60;   // Sea_UpdateBounds; SeaBoot sets the edition's address
static __declspec(naked) void SeaBoundsThunk() {
  __asm {
    push ecx
    mov eax, g_seaUpdateBounds
    call eax          // EA's layout (thiscall sea, plain ret)
    call SeaClampC    // cdecl, the saved sea is its argument
    add esp, 4
    ret
  }
}

// ---- [Rebase] SeaLocal (G-682): the surface writer stores x and z at * 1, w = 1, instead of * 4, w = 4 ----
// Every pond and sea vertex shader divides the position by w [verified in Shaders_Win32.precomp, Steam 1.67]: pond
// effect 0x79C38597 (PondWater, kSeaNoReflVs: rcp r0.w, v0.w; mul r0.xz, r0.w, v0.xy), sea effect 0x82609939
// (CloserSeaWater, VS #94 / #8518 / #9468, same divide); depth v0.z is read raw. The writer 0xB60970 rounds first,
// floor(v + 0.5), then scales (0xB60A38 / 0xB60A53, the only uses of the 4.0 loaded at 0xB60A11), so x/w and z/w
// are the same integers at * 1 / 1: exact, and the short holds [-32768.5, 32767.5) m, which covers an 8192 m world
// and its 4000 m horizons and the houseboat strip, with no clamp. The 4.0 at 0xFB2F6C is shared: the movss operand
// is repointed to our own 1.0, the constant is never written. Vertices of either form draw the same (the divide is
// per vertex), so EA-written data and ours mix. A per-tile origin (translate each tile's scene node) would also be
// exact but needs the node transform setter and the matrix block builder, not found yet; this is two operands.
static const float g_seaOne = 1.0f;
static int g_seaLocalOn;
static const WrSite kSeaLocalSite[] = {
  { 0xB60A11, 8, { 0xF3, 0x0F, 0x10, 0x05, 0x6C, 0x2F, 0xFB, 0x00 }, "surface writer: movss xmm0, [0xFB2F6C] (x/z scale 4.0)" },
  { 0xB60B33, 7, { 0x66, 0xC7, 0x44, 0x24, 0x26, 0x04, 0x00 }, "surface writer: mov word [esp+0x26], 4 (w)" } };
// the new bytes of both sites: the movss disp32 at +4 -> &g_seaOne, the w imm16 at +5 -> 1
static void SeaLocalBytes(BYTE* mv, BYTE* w) {
  memcpy(mv, kSeaLocalSite[0].b, 8); const DWORD one = (DWORD)(DWORD_PTR)&g_seaOne; memcpy(mv + 4, &one, 4);
  memcpy(w, kSeaLocalSite[1].b, 7); w[5] = 1; w[6] = 0;
}
static void SeaLocalBoot(const wchar_t* ini, bool (*readable)(DWORD, SIZE_T)) {
  g_seaLocalOn = (int)GetPrivateProfileIntW(L"Rebase", L"SeaLocal", 0, ini) == 1;
  if (!g_seaLocalOn) return;
  for (int i = 0; i < 2; i++)
    if (!readable(ATLAS_A(kSeaLocalSite[i].a), kSeaLocalSite[i].n) || AtlasShapeCmp(kSeaLocalSite[i].a, 0, kSeaLocalSite[i].b, kSeaLocalSite[i].n)) {
      g_seaLocalOn = 0; Log("sea local: SeaLocal=1 but %s differs: off", kSeaLocalSite[i].what); return; }
  BYTE mv[8], w[7]; SeaLocalBytes(mv, w);   // opcode bytes and our operands only: no EA operand is kept
  // boot runs before the first world load, so no writer runs between the two writes
  if (!WrWrite(ATLAS_A(kSeaLocalSite[1].a), w, 7)) { g_seaLocalOn = 0; Log("sea local: SeaLocal=1 but the patch was not written (protection): off"); return; }
  if (!WrWrite(ATLAS_A(kSeaLocalSite[0].a), mv, 8)) { WrWrite(ATLAS_A(kSeaLocalSite[1].a), kSeaLocalSite[1].b, 7); g_seaLocalOn = 0; Log("sea local: SeaLocal=1 but the patch was not written (protection): off"); return; }
  g_wrSpan = 32768.0f;
  Log("sea local: SeaLocal=1, 0xB60A11 and 0xB60B33 patched (pond and sea vertices at * 1, w = 1: range [-32768.5, 32767.5) m)");
}

static const WrSite kSeaSite[] = {
  { 0xC0E670, 8, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC }, "sea tile rebuild 0xC0E670" },
  { 0xC0E679, 5, { 0x83, 0x7D, 0x08, 0x00, 0x56 }, "sea tile rebuild: null rect test" },
  { 0xC0E6E5, 5, { 0xE8, 0x16, 0x42, 0xF5, 0xFF }, "sea tile grid init call 0xB62900" },
  { 0xC0E71E, 5, { 0xE8, 0x2D, 0x37, 0xF5, 0xFF }, "sea tile surface call 0xB61E50" } };
static const WrSite kSeaRangeSite = { 0xC0DD43, 5, { 0xE8, 0x18, 0xDE, 0xFF, 0xFF }, "Sea_PostLoad call of Sea_UpdateBounds 0xC0BB60" };
extern "C" bool AtlasGateRebaseSea() {
  AtlasGate g; AtlasGateBegin(&g, "rebase sea", kAtlasTagSea);
  for (const auto& s : kSeaLocalSite) AtlasGateShape(&g, s.a, 0, s.b, s.n, s.what);
  AtlasGateShape(&g, kSeaRangeSite.a, 0, kSeaRangeSite.b, kSeaRangeSite.n, kSeaRangeSite.what);
  for (const auto& s : kSeaSite) AtlasGateShape(&g, s.a, 0, s.b, s.n, s.what);
  return AtlasGateEnd(&g);
}
static void SeaBoot(const wchar_t* ini, bool (*readable)(DWORD, SIZE_T)) {
  g_seaTileBuild = EaSeaTileBuild; g_seaRelease = EaSeaRelease;
  if (AtlasEdition() == kAtlasEdEa169) {   // SeaLocal, SeaRange and SeaWindow stand down together
    if (!AtlasGateRebaseSea()) return;
    g_seaUpdateBounds = ATLAS_A(0x00C0BB60);
  }
  SeaLocalBoot(ini, readable);
  g_seaRangeOn = (int)GetPrivateProfileIntW(L"Rebase", L"SeaRange", 0, ini) == 1;
  if (g_seaRangeOn) {
    BYTE nb[5]; WrPatchBytes(nb, kSeaRangeSite.b, ATLAS_A(kSeaRangeSite.a), (DWORD)(DWORD_PTR)SeaBoundsThunk);
    if (!readable(ATLAS_A(kSeaRangeSite.a), 5) || AtlasShapeCmp(kSeaRangeSite.a, 0, kSeaRangeSite.b, 5)) { g_seaRangeOn = 0; Log("sea range: SeaRange=1 but %s differs: off", kSeaRangeSite.what); }
    else if (!WrWrite(ATLAS_A(kSeaRangeSite.a), nb)) { g_seaRangeOn = 0; Log("sea range: SeaRange=1 but the patch was not written (protection): off"); }
    else Log("sea range: SeaRange=1, 0xC0DD43 patched (sea tiles clamped to [-%.0f, %.0f] m after EA's layout)", g_wrSpan, g_wrSpan - 1);
  }
  g_seaOn = (int)GetPrivateProfileIntW(L"Rebase", L"SeaWindow", 0, ini) == 1;
  if (!g_seaOn) return;
  g_seaSites = 0;
  for (int i = 0; i < (int)(sizeof kSeaSite / sizeof kSeaSite[0]); i++) {
    const bool m = readable(ATLAS_A(kSeaSite[i].a), kSeaSite[i].n) && !AtlasShapeCmp(kSeaSite[i].a, 0, kSeaSite[i].b, kSeaSite[i].n);
    if (m) g_seaSites++; else Log("sea window: site %s differs", kSeaSite[i].what);
  }
  if (g_seaSites != (int)(sizeof kSeaSite / sizeof kSeaSite[0])) { g_seaOn = 0; Log("sea window: SeaWindow=1 but an EA site differs: off"); return; }
  Log("sea window: SeaWindow=1, sites %d/%d%s", g_seaSites, g_seaSites, g_stripBuild ? "" : " (acts only in the R-9 step: StripBuild=0, so never)");
}
