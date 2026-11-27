// Gap sweep self-check on fakes (rebase-gaps.inl): boot turns parts off on a site mismatch; the R-9 gate refusals,
// direct physics ops and step check; the quiet patch and its restore; the held route and path registries and the
// 0x443F45CE point through UH-7; the footprint cache signature through UH-8; GsHook on a copy of each prologue shape.
#define UA(p) ((DWORD)(DWORD_PTR)(p))
static DWORD g_gsFakeRealmP;
static DWORD GsFakeRealm() { return g_gsFakeRealmP; }
static void GsFakeRealmAdd(DWORD realm, DWORD s) {   // as 0x6823E0: index into +0x38, push back
  const DWORD e = RD(realm + 0xC); RD(s + 0x38) = (e - RD(realm + 8)) / 4; RD(e) = s; RD(realm + 0xC) = e + 4;
}
static void GsFakeRealmRemove(DWORD realm, DWORD s) {   // as 0x682080: swap the last one into the index, pop
  const DWORD b = RD(realm + 8), e = RD(realm + 0xC), i = RD(s + 0x38);
  if (i >= (e - b) / 4 || RD(b + 4 * i) != s) return;
  const DWORD last = RD(e - 4); RD(b + 4 * i) = last; RD(last + 0x38) = i; RD(realm + 0xC) = e - 4;
}
static bool GsFakeReadable(DWORD, SIZE_T) { return false; }
static DWORD g_gsPreEcx, g_gsPreArg; static int g_gsPreN;
static void __cdecl GsTestPreEcx() { g_gsPreEcx = ((DWORD*)_AddressOfReturnAddress())[1 + 1 + 6]; g_gsPreN++; }
static void __cdecl GsTestPreArg() { g_gsPreArg = ((DWORD*)_AddressOfReturnAddress())[1 + 1 + 8 + 1]; g_gsPreN++; }
static DWORD GsNoFxMgr() { return 0; }

static void SelfCheckGs() {
  const int s0 = g_gsReaders, s1 = g_gsPhysDirect, s2 = g_gsQuiet, s3 = g_gsHeldRoutes, s4 = g_gsHeldPaths, s5 = g_gsPathTypes, s6 = g_gsLoose, s7 = g_gsRoutesComplete, s8 = g_gsPathsComplete;
  const int sR = g_uhRoute, sL = g_uhLoose, sC = g_uhFpComplete, sFx = g_uhFx;
  DWORD (*sRealm)() = g_gsRealm; void (*sAdd)(DWORD, DWORD) = g_gsRealmAdd; void (*sRem)(DWORD, DWORD) = g_gsRealmRemove;
  DWORD (*sM)() = g_uhRouteMgr; DWORD (*sLv)(DWORD) = g_fpLevels; bool (*sI)() = g_uhIsMain; DWORD (*sFm)() = g_uhFxMgr; const DWORD sSite = g_gsQuietSite;

  // boot: every switch on in the ini, no site readable -> every part off
  { wchar_t ini[MAX_PATH]; DWORD tl = GetTempPathW(MAX_PATH - 40, ini);
    if (tl && tl < MAX_PATH - 40) {
      wcscat(ini, L"atlas-gs-selfcheck.ini");
      const wchar_t* keys[] = { L"StripReaders", L"StripPhysDirect", L"FxRestartQuiet", L"HeldRoutes", L"HeldPaths", L"PathTypes", L"LooseCheck" };
      for (const wchar_t* k : keys) WritePrivateProfileStringW(L"Rebase", k, L"1", ini);
      const int q = g_quiet; g_quiet = 1; GsBoot(ini, GsFakeReadable); g_quiet = q;
      Chk(!g_gsReaders && !g_gsPhysDirect && !g_gsQuiet && !g_gsHeldRoutes && !g_gsHeldPaths && !g_gsPathTypes && !g_gsLoose, "gap sweep boot: a site mismatch turns each part off");
      DeleteFileW(ini);
    } else Chk(false, "gap sweep boot: temp path"); }

  // ---- G-627: R-9 gate, direct physics, step check ----
  BYTE *owner = UhZ(0x200), *slots = UhZ(8), *cell = UhZ(0x140), *td = UhZ(0x100), *desc = UhZ(0x70), *clone = UhZ(0x70), *clone2 = UhZ(0x70), *dsh = UhZ(0x70),
       *realm = UhZ(0x20), *rvec = UhZ(64), *other = UhZ(0x70);
  bool ok = owner && slots && cell && td && desc && clone && clone2 && dsh && realm && rvec && other;
  Chk(ok, "G-627 fakes allocated");
  if (ok) {
    static R9State s; memset(&s, 0, sizeof s);
    RD(UA(owner) + 0xB0) = UA(slots); RD(UA(slots)) = UA(cell); RD(UA(td) + 0xAC) = UA(desc); RD(UA(cell) + 0x70) = UA(clone); RD(UA(desc) + 0x38) = UA(dsh);
    s.owner = UA(owner); s.td = UA(td); s.n = 1; s.c[0].slot = 0;
    RD(UA(realm) + 8) = UA(rvec); RD(UA(realm) + 0xC) = UA(rvec);
    g_gsFakeRealmP = UA(realm); g_gsRealm = GsFakeRealm; g_gsRealmAdd = GsFakeRealmAdd; g_gsRealmRemove = GsFakeRealmRemove;
    g_gsReaders = 1; g_gsPhysDirect = 0;
    Chk(GsR9Gate(s) == NULL, "G-627 gate: clone and descriptor shape with user data 0 / 0 pass");
    RD(UA(clone) + 0x40) = 5; const char* w = GsR9Gate(s); Chk(w && !strcmp(w, "r9-clone-userdata"), "G-627 gate: a clone with user data refuses"); RD(UA(clone) + 0x40) = 0;
    RD(UA(dsh) + 0x44) = 1; w = GsR9Gate(s); Chk(w && !strcmp(w, "r9-clone-userdata"), "G-627 gate: a descriptor shape with user data refuses"); RD(UA(dsh) + 0x44) = 0;
    g_gsPhysDirect = 1;
    GsFakeRealmAdd(UA(realm), UA(other));
    w = GsR9Gate(s); Chk(w && !strcmp(w, "r9-phys-unlisted"), "G-627 gate: a clone the realm does not list refuses (queued add pending)");
    GsFakeRealmAdd(UA(realm), UA(clone));
    Chk(GsR9Gate(s) == NULL && g_gsRealmN0 == -1, "G-627 gate: listed clone passes, count taken at the step");
    g_gsFakeRealmP = 0; w = GsR9Gate(s); Chk(w && !strcmp(w, "r9-phys-world"), "G-627 gate: no physics world refuses"); g_gsFakeRealmP = UA(realm);
    GsR9Gate(s);
    // the step: EA's teardown removes the old clone, the rebuild adds the new one (through the direct ops)
    GsShapeRemoveDirect(UA(clone)); RD(UA(cell) + 0x70) = UA(clone2); GsShapeAddDirect(UA(clone2));
    Chk(GsListed(UA(realm), UA(clone2)) && !GsListed(UA(realm), UA(clone)) && GsListed(UA(realm), UA(other)) && GsRealmN(UA(realm)) == 2, "G-627 direct ops: new clone listed at its index, old one gone, other shape kept");
    const int sn = g_r9.n, sb = g_r9.built; const DWORD so = g_r9.owner, st = g_r9.td; const int ss = g_r9.c[0].slot;
    g_r9.owner = UA(owner); g_r9.td = UA(td); g_r9.n = 1; g_r9.built = 1; g_r9.c[0].slot = 0;
    Chk(GsR9Check() == 0, "G-627 step check: clone user data and realm entry as wanted");
    RD(UA(clone2) + 0x44) = 1; Chk(GsR9Check() == 1, "G-627 step check: a clone user data that differs from its descriptor shape's"); RD(UA(clone2) + 0x44) = 0;
    GsFakeRealmRemove(UA(realm), UA(clone2)); Chk(GsR9Check() == 2, "G-627 step check: clone not in the realm, realm count off");
    g_gsPhysDirect = 0; g_gsReaders = 0; Chk(GsR9Check() == 0 && GsR9Gate(s) == NULL, "G-627: both switches off, nothing checked");
    g_r9.owner = so; g_r9.td = st; g_r9.n = sn; g_r9.built = sb; g_r9.c[0].slot = ss;
  }
  { BYTE* all[] = { owner, slots, cell, td, desc, clone, clone2, dsh, realm, rvec, other }; for (BYTE* q : all) _aligned_free(q); }
  g_gsRealm = sRealm; g_gsRealmAdd = sAdd; g_gsRealmRemove = sRem; g_gsRealmN0 = -1;

  // ---- G-610: the quiet patch on a copy of the site ----
  BYTE* site = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  Chk(site != NULL, "G-610 site copy allocated");
  if (site) {
    memcpy(site, kGsSites[11].b, 7); g_gsQuietSite = UA(site); g_gsQuiet = 1; g_uhIsMain = UhFakeIsMain; g_uhFakeMain = true;
    Chk(GsFxQuiet(1) && !memcmp(site, kGsQuietNew, 5) && site[5] == 0x85, "G-610 quiet: the server call becomes xor eax, eax");
    Chk(GsFxQuiet(0) && !memcmp(site, kGsQuietOld, 5), "G-610 restore: EA's call back");
    g_uhFakeMain = false; Chk(!GsFxQuiet(1) && !memcmp(site, kGsQuietOld, 5), "G-610: not on the main thread, nothing patched"); g_uhFakeMain = true;
    site[1] ^= 1; { const int q = g_quiet; g_quiet = 1; Chk(!GsFxQuiet(1) && site[0] == 0xE8, "G-610: other bytes at the site, nothing patched"); g_quiet = q; } site[1] ^= 1;
    // through UH-6: a one-way walk patches and restores; a round trip leaves the site alone
    g_uhFx = 1; g_uhFxMgr = GsNoFxMgr; const long q0 = g_gsQuietN; const Win win = { 0, 4096, 0, 4096 };
    UhFxApply(win, -64, 32, 0, 1); UhFxFree();
    Chk(g_gsQuietN == q0 + 1 && !memcmp(site, kGsQuietOld, 5), "G-610 through UH-6: one-way walk quiet, site restored after");
    UhFxApply(win, -64, 32, 0, 0); UhFxFree();
    Chk(g_gsQuietN == q0 + 1, "G-610 through UH-6: round trip not quiet");
    VirtualFree(site, 0, MEM_RELEASE);
  }
  g_gsQuietSite = sSite; g_gsQuiet = 0; g_uhIsMain = sI; g_uhFxMgr = sFm; g_uhFx = sFx;

  // ---- G-612: registries, held routes, held paths, path types ----
  { GsSet t = { NULL, 0, 0, 0, 0, SRWLOCK_INIT }; bool good = true;
    for (DWORD i = 1; i <= 5000; i++) GsSetIns(t, i * 16);
    for (DWORD i = 1; i <= 5000; i += 2) GsSetDel(t, i * 16);
    for (DWORD i = 1; i <= 5000; i++) good &= (GsSetFind(t, i * 16) >= 0) == (i % 2 == 0);
    GsSetIns(t, 32); good &= t.n == 2500 && !t.fail;
    Chk(good, "G-612 registry set: 5000 inserts, 2500 deletes, finds, no duplicate");
    free(t.t); }
  BYTE *R = UhZ(0x40), *r = UhZ(0x200), *r2 = UhZ(0x200), *p = UhZ(0x190), *p3 = UhZ(0x190), *pn = UhZ(12), *nodes = UhZ(0x30), *nodes3 = UhZ(0x30), *ev = UhZ(0x40);
  ok = R && r && r2 && p && p3 && pn && nodes && nodes3 && ev;
  Chk(ok, "G-612 fakes allocated");
  if (ok) {
    static DWORD g_gsFakeMgrP; g_gsFakeMgrP = UA(R);
    struct L { static DWORD Mgr() { return g_gsFakeMgrP; } };
    g_uhRouteMgr = L::Mgr; g_uhRoute = 1;
    const DWORD head = UA(R) + 0x38; const Win win = { 0, 4096, 0, 4096 };
    // a registered route with one path of type 0x443F45CE whose +0xC0 point is in the window
    RD(head) = UA(r) + 0x10; RD(UA(r) + 0x10) = head; RD(UA(r)) = kUhRouteVt;
    RD(UA(r) + 0xE0) = UA(pn); RD(UA(pn)) = UA(r) + 0xE0; RD(UA(pn) + 8) = UA(p);
    RD(UA(p)) = kGsPathVt; RD(UA(p) + 0xB0) = kGsPortalNext; RF(UA(p) + 0xC0) = 3000; RF(UA(p) + 0xC8) = 200; RD(UA(p) + 0x170) = UA(p) + 0x170;
    g_gsPathTypes = 0; UhFree(); g_uhWhy = NULL;
    Chk(UhRoutes(win, -64, 32, 1) < 0 && g_uhWhy && !strcmp(g_uhWhy, "uh7-path-type"), "G-612 PathTypes=0: a 0x443F45CE point refuses one-way (as before)");
    g_gsPathTypes = 1; UhFree();
    Chk(UhRoutes(win, -64, 32, 1) == 0 && g_uh.n == 2, "G-612 PathTypes=1: the 0x443F45CE point is planned");
    g_uh.on = 1; g_uh.routes = 1;
    Chk(UhApply(0) == 0 && RF(UA(p) + 0xC0) == 2936 && RF(UA(p) + 0xC8) == 232, "G-612 PathTypes=1: the point moves in the write");
    Chk(UhUndo() && RF(UA(p) + 0xC0) == 3000, "G-612 PathTypes=1: rollback");
    RD(UA(p) + 0xB0) = 0xE99B65D5; RD(UA(p) + 0xC0) = RD(UA(p) + 0xC8) = 0; UhFree();
    Chk(UhRoutes(win, -64, 32, 1) == 0 && g_uh.n == 0, "G-612: 0xE99B65D5 with +0xC0 zero holds no point");
    g_gsPathTypes = 0; UhFree();
    // a held route (unregistered, list empty) with its event point in the window
    RD(head) = head;
    RD(UA(r2)) = kUhRouteVt; *(BYTE*)(r2 + 0x61) = 1; RF(UA(r2) + 0x70) = 3000; RF(UA(r2) + 0x78) = 100; RD(UA(r2) + 0xE0) = UA(r2) + 0xE0;
    RD(UA(ev)) = 0x0100429C;
    GsRouteHeld(UA(r2) + 4); GsRouteHeld(UA(ev) + 4); GsRouteHeld(0);
    Chk(g_gsRoutes.n == 1, "G-612 HeldRoutes registry: the route is in, an event arg and null are not");
    g_gsHeldRoutes = 1; g_gsRoutesComplete = 0;
    Chk(UhRoutes(win, -64, 32, 1) < 0 && !strcmp(g_uhWhy, "uh7-held-registry"), "G-612 HeldRoutes: incomplete registry refuses one-way");
    UhFree(); g_gsRoutesComplete = 1;
    Chk(UhRoutes(win, -64, 32, 1) == 0 && g_uh.n == 2 && g_gsHeldPlanN == 1, "G-612 HeldRoutes: the held route's point is planned");
    g_uh.on = 1; g_uh.routes = 1;
    Chk(GsHeldSame() && UhApply(0) == 0 && RF(UA(r2) + 0x70) == 2936, "G-612 HeldRoutes: forward write");
    Chk(UhUndo() && RF(UA(r2) + 0x70) == 3000, "G-612 HeldRoutes: rollback");
    UhFree(); UhRoutes(win, -64, 32, 1); g_uh.on = 1; g_uh.routes = 1;
    GsRouteGone(UA(r2));
    Chk(!GsHeldSame() && UhApply(0) < 0 && !strcmp(g_uhWhy, "uh7-routes-changed") && RF(UA(r2) + 0x70) == 3000 && g_gsRoutes.n == 0, "G-612 HeldRoutes: held route destroyed since the gate aborts, nothing written");
    UhUndo(); UhFree(); g_gsHeldRoutes = 0;
    // a held path: no route reaches it, a node in the window
    RD(UA(p3)) = kGsPathVt; RD(UA(p3) + 0x98) = UA(nodes3); RD(UA(p3) + 0x9C) = UA(nodes3) + 0x30; RF(UA(nodes3)) = 3000; RF(UA(nodes3) + 8) = 100; RD(UA(p3) + 0x170) = UA(p3) + 0x170;
    GsPathMade(UA(p3)); g_gsHeldPaths = 1; g_gsPathsComplete = 1;
    Chk(UhRoutes(win, -64, 32, 1) < 0 && !strcmp(g_uhWhy, "uh7-held-path"), "G-612 HeldPaths: a held path in the window refuses one-way");
    UhFree(); Chk(UhRoutes(win, -64, 32, 0) == 0, "G-612 HeldPaths: a round trip is not refused");
    UhFree(); RF(UA(nodes3)) = 9000; Chk(UhRoutes(win, -64, 32, 1) == 0, "G-612 HeldPaths: a held path outside the window passes");
    RF(UA(nodes3)) = 3000;
    UhFree(); RD(head) = UA(r) + 0x10; RD(UA(r) + 0x10) = head; RD(UA(pn) + 8) = UA(p3);
    Chk(UhRoutes(win, -64, 32, 1) == 0 && g_uh.n == 2, "G-612 HeldPaths: a path a route reaches is planned, not refused");
    UhFree(); GsPathGone(UA(p3)); RD(head) = head;
    Chk(UhRoutes(win, -64, 32, 1) == 0 && g_gsPaths.n == 0, "G-612 HeldPaths: a destroyed path leaves the registry");
    UhFree(); g_gsPathsComplete = 0; Chk(UhRoutes(win, -64, 32, 1) < 0 && !strcmp(g_uhWhy, "uh7-held-path-registry"), "G-612 HeldPaths: incomplete registry refuses one-way");
    UhFree(); g_gsHeldPaths = 0;
  }
  { BYTE* all[] = { R, r, r2, p, p3, pn, nodes, nodes3, ev }; for (BYTE* q : all) _aligned_free(q); }
  free(g_gsHeldPlan); g_gsHeldPlan = NULL; g_gsHeldPlanN = 0;

  // GsHook on copies of the two prologue shapes it is used for (ecx this; first stack argument)
  BYTE* code = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  Chk(code != NULL, "GsHook code page allocated");
  if (code) {
    static const BYTE kDtorLike[] = { 0x51, 0x56, 0x8B, 0xF1, 0xC7, 0x06, 0xD8, 0x14, 0x02, 0x01, 0x5E, 0x59, 0xC3 };   // as 0x81FF60, then pop esi, pop ecx, ret
    static const BYTE kArgLike[] = { 0x56, 0x8B, 0x74, 0x24, 0x08, 0x85, 0xF6, 0x74, 0x00, 0x8B, 0xC6, 0x5E, 0xC2, 0x04, 0x00 };   // as 0x74E410, then mov eax, esi, pop esi, ret 4
    memcpy(code, kDtorLike, sizeof kDtorLike); memcpy(code + 64, kArgLike, sizeof kArgLike);
    Chk(GsHook(UA(code) + 1, kDtorLike, 12, 10, GsTestPreEcx) == 0, "GsHook: unaligned site refused");
    Chk(GsHook(UA(code), kArgLike, 8, 5, GsTestPreEcx) == 0, "GsHook: other bytes refused");
    Chk(GsHook(UA(code), kDtorLike, 12, 10, GsTestPreEcx) == 1 && GsHook(UA(code) + 64, kArgLike, 8, 5, GsTestPreArg) == 1, "GsHook: both prologues hooked");
    DWORD obj = 0; g_gsPreN = 0;
    ((void(__fastcall*)(DWORD*))(void*)code)(&obj);
    const DWORD got = ((DWORD(__stdcall*)(DWORD))(void*)(code + 64))(0x12345678);
    Chk(g_gsPreN == 2 && g_gsPreEcx == UA(&obj) && obj == kGsPathVt && g_gsPreArg == 0x12345678 && got == 0x12345678, "GsHook: pre sees ecx / the first argument, the moved instructions run");
    VirtualFree(code, 0, MEM_RELEASE);   // shortcut: the two stubs (64 bytes each) stay allocated; self-check only
  }

  // ---- G-613: the cache signature through UH-8 ----
  BYTE *fp = UhZ(0x40), *cache = UhZ(0x24), *polys = UhZ(16), *pts = UhZ(16), *pts2 = UhZ(16);
  ok = fp && cache && polys && pts && pts2;
  Chk(ok, "G-613 fakes allocated");
  if (ok) {
    g_fpLevels = UhFakeLevels; g_uhLoose = 1; g_uhFpComplete = 1; g_gsLoose = 1;
    RD(UA(fp)) = 0x00FEB5F8; RD(UA(fp) + 0x38) = UA(cache);
    RD(UA(cache)) = UA(polys); RD(UA(cache) + 4) = UA(polys) + 16; *(BYTE*)(cache + 0x20) = 1;
    RD(UA(polys)) = UA(pts); RD(UA(polys) + 4) = UA(pts) + 16; RF(UA(pts)) = 3000; RF(UA(pts) + 4) = 100; RF(UA(pts) + 8) = 3010; RF(UA(pts) + 12) = 108;
    RF(UA(cache) + 0x10) = 3000; RF(UA(cache) + 0x14) = 100; RF(UA(cache) + 0x18) = 3010; RF(UA(cache) + 0x1C) = 108;
    AcquireSRWLockExclusive(&g_uhFpLock); UhFpIns(UA(fp)); ReleaseSRWLockExclusive(&g_uhFpLock);
    const Win win = { 0, 4096, 0, 4096 };
    UhFree(); UhLoose(win, -64, 32, 1); g_uh.on = 1; g_uh.loose = 1;
    Chk(GsLooseSame(), "G-613: signature equal right after the gate");
    memcpy(pts2, pts, 16); RD(UA(polys)) = UA(pts2); RD(UA(polys) + 4) = UA(pts2) + 16;   // EA's copy moved the points (same values)
    Chk(UhApply(0) < 0 && !strcmp(g_uhWhy, "uh8-cache-moved") && RF(UA(pts)) == 3000 && RF(UA(pts2)) == 3000, "G-613: points moved to a new buffer since the gate abort, nothing written");
    UhUndo(); UhFree();
    RD(UA(polys)) = UA(pts); RD(UA(polys) + 4) = UA(pts) + 16;
    UhLoose(win, -64, 32, 1); g_uh.on = 1; g_uh.loose = 1;
    RD(UA(fp) + 0x34) = 1u << 26; Chk(!GsLooseSame(), "G-613: a lot count change since the gate is caught"); RD(UA(fp) + 0x34) = 0;
    *(BYTE*)(cache + 0x20) = 0; Chk(!GsLooseSame(), "G-613: a valid byte change is caught"); *(BYTE*)(cache + 0x20) = 1;
    Chk(UhApply(0) == 0 && RF(UA(pts)) == 2936, "G-613: unchanged cache writes as before");
    UhUndo(); UhFree();
    g_gsLoose = 0; UhLoose(win, -64, 32, 1); g_uh.on = 1; g_uh.loose = 1; RD(UA(polys)) = UA(pts2); RD(UA(polys) + 4) = UA(pts2) + 16;
    Chk(GsLooseSame(), "G-613: LooseCheck=0 checks nothing");
    UhUndo(); UhFree();
    AcquireSRWLockExclusive(&g_uhFpLock); UhFpDel(UA(fp)); ReleaseSRWLockExclusive(&g_uhFpLock);
  }
  { BYTE* all[] = { fp, cache, polys, pts, pts2 }; for (BYTE* q : all) _aligned_free(q); }

  g_gsReaders = s0; g_gsPhysDirect = s1; g_gsQuiet = s2; g_gsHeldRoutes = s3; g_gsHeldPaths = s4; g_gsPathTypes = s5; g_gsLoose = s6; g_gsRoutesComplete = s7; g_gsPathsComplete = s8;
  g_uhRoute = sR; g_uhLoose = sL; g_uhFpComplete = sC; g_uhRouteMgr = sM; g_fpLevels = sLv;
}
#undef UA
