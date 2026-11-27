// UH self-check on fakes (rebase-uh.inl): the gate plans, the apply moves, the verify proves, the rollback restores.
// shortcut: UH-4 (the FrameDatabase switch) works on EA's fixed global 0x11CDD2C, which rundll32 does not map, so
// only its "no database = nothing done" path runs here; upgrade when the self-check gets a fake global table.
static BYTE* UhZ(size_t n) { BYTE* p = (BYTE*)_aligned_malloc(n, 16); if (p) memset(p, 0, n); return p; }
#define UA(p) ((DWORD)(DWORD_PTR)(p))
static DWORD UhFakeLevels(DWORD) { return 1; }
// fake builders: translation rows from lot+0x190 / +0x198 and a fake "angle" term, so a stale entry shows
static void UhFakeW2L(DWORD l, float* o) { memset(o, 0, 64); o[0] = o[5] = o[10] = o[15] = 1; o[12] = -RF(l + 0x190); o[14] = -RF(l + 0x198); o[13] = RF(l + 0x1A0); }
static void UhFakeL2W(DWORD l, float* o) { memset(o, 0, 64); o[0] = o[5] = o[10] = o[15] = 1; o[12] = RF(l + 0x190); o[14] = RF(l + 0x198); o[13] = -RF(l + 0x1A0); }
static int g_uhFakeFlushes;
static void UhFakeFlush(DWORD) { g_uhFakeFlushes++; }
static DWORD UhMapSum(DWORD map) { DWORD h = 0; UhMapWalk(map, 0, &h, 0, 0, 0, 0, NULL); return h; }

// UH-6 on fakes: one world, two effects (one inside the window, one outside); the inside one has Particles (two live
// nodes), Ribbon (two points), MetaParticles (xf only: restart not called in a round trip) and an unknown type with a
// fake vtable (restart counted on one-way)
static int g_uhFakeStops, g_uhFakeStarts, g_uhFakeStartArg;
static void __fastcall UhFakeStop(DWORD, DWORD, int hard) { g_uhFakeStops += hard == 1; }
static void __fastcall UhFakeStart(DWORD, DWORD, int a) { g_uhFakeStarts++; g_uhFakeStartArg = a; }
static DWORD g_uhFakeFxMgr; static bool g_uhFakeMain = true;
static DWORD UhFakeFxMgr() { return g_uhFakeFxMgr; }
static bool UhFakeIsMain() { return g_uhFakeMain; }
static void SelfCheckUhFx() {
  const int sFx = g_uhFx; DWORD (*sM)() = g_uhFxMgr; bool (*sI)() = g_uhIsMain;
  BYTE *mgr = UhZ(0x400), *bk = UhZ(8), *node = UhZ(12), *w = UhZ(0xAC), *slots = UhZ(8), *live = UhZ(8), *ve = UhZ(0x280), *ve2 = UhZ(0x280),
       *comps = UhZ(0x58 * 4), *po = UhZ(0x240), *n1 = UhZ(0x80), *n2 = UhZ(0x80), *ro = UhZ(0x6E0), *rp = UhZ(24), *meta = UhZ(0x288), *unk = UhZ(0x40), *uvt = UhZ(16);
  bool ok = mgr && bk && node && w && slots && live && ve && ve2 && comps && po && n1 && n2 && ro && rp && meta && unk && uvt;
  Chk(ok, "UH-6 fakes allocated");
  if (ok) {
    g_uhFakeFxMgr = UA(mgr); g_uhFxMgr = UhFakeFxMgr; g_uhIsMain = UhFakeIsMain; g_uhFx = 1;
    RD(UA(mgr) + 0x368) = UA(bk); RD(UA(mgr) + 0x36C) = 1; RD(UA(bk)) = UA(node); RD(UA(node) + 4) = UA(w);
    RD(UA(w) + 0x30) = UA(slots); RD(UA(w) + 0x34) = UA(slots) + 8; RD(UA(slots)) = UA(ve); RD(UA(slots) + 4) = UA(ve2);
    RD(UA(w) + 0x50) = UA(live); RD(UA(w) + 0x54) = UA(live) + 8; RD(UA(live)) = 0; RD(UA(live) + 4) = 1;
    RF(UA(ve) + 0x9C) = 3000; RF(UA(ve) + 0xA4) = 100; RF(UA(ve) + 0x24C) = 3000; RF(UA(ve) + 0x254) = 100; RF(UA(ve) + 0x1B4) = 3000; RD(UA(ve) + 0x3C) = 77;
    RF(UA(ve2) + 0x9C) = 9000; RF(UA(ve2) + 0xA4) = 100;   // outside the window
    RD(UA(ve) + 0x220) = UA(comps); RD(UA(ve) + 0x224) = UA(comps) + 0x58 * 4;
    RD(UA(comps) + 0x38) = UA(po) + 8; RD(UA(po) + 8) = kFxParticles;
    RD(UA(po) + 0x1C) = UA(n1); RD(UA(n1)) = UA(n2); RD(UA(n2)) = UA(po) + 0x1C; RD(UA(po) + 0x24) = 2;
    RF(UA(n1) + 0x14) = 3010; RF(UA(n1) + 0x1C) = 110; RF(UA(n2) + 0x14) = 2990; RF(UA(po) + 0xBC) = 3000;
    RF(UA(po) + 0xA0) = 2990; RF(UA(po) + 0xAC) = 3010;
    RD(UA(comps) + 0x58 + 0x38) = UA(ro) + 4; RD(UA(ro) + 4) = kFxRibbon; RD(UA(ro) + 0x13C) = UA(rp); RD(UA(ro) + 0x140) = UA(rp) + 24;
    RF(UA(rp)) = 3001; RF(UA(rp) + 8) = 101; RF(UA(rp) + 12) = 3002;
    RD(UA(comps) + 0xB0 + 0x38) = UA(meta); RD(UA(meta)) = 0x0103E150; RF(UA(meta) + 0x40) = 3000; RF(UA(meta) + 0x148) = 100;
    RD(UA(comps) + 0x108 + 0x38) = UA(unk); RD(UA(unk)) = UA(uvt); RD(UA(uvt) + 8) = (DWORD)(DWORD_PTR)UhFakeStart; RD(UA(uvt) + 12) = (DWORD)(DWORD_PTR)UhFakeStop;
    const Win win = { 0, 4096, 0, 4096 }, win1 = { -64, 4032, 32, 4128 };
    // round trip: forward then back = identity; no restart; the outside effect untouched
    UhFxFree(); g_uhFakeStarts = g_uhFakeStops = 0;
    int a = UhFxApply(win, -64, 32, 0, 0);
    Chk(a == 1 && RF(UA(ve) + 0x9C) == 2936 && RF(UA(ve) + 0x1B4) == 2936 && RF(UA(ve) + 0x254) == 132 && (RD(UA(ve) + 0x44) & 4), "UH-6 forward: source, copy, world point, dirty bit");
    Chk(RF(UA(n1) + 0x14) == 2946 && RF(UA(n1) + 0x1C) == 142 && RF(UA(n2) + 0x14) == 2926 && RF(UA(po) + 0xBC) == 2936 && RF(UA(po) + 0xA0) == 2926 && RF(UA(po) + 0xAC) == 2946, "UH-6 forward: particles, emitter, bbox");
    Chk(RF(UA(rp)) == 2937 && RF(UA(rp) + 8) == 133 && RF(UA(rp) + 12) == 2938, "UH-6 forward: ribbon points");
    Chk(RF(UA(meta) + 0x40) == 2936 && RF(UA(meta) + 0x148) == 132 && g_uhFakeStarts == 0, "UH-6 forward: restart type xf moved, no restart in a round trip");
    Chk(RF(UA(ve2) + 0x9C) == 9000, "UH-6: an effect outside the window is left alone");
    Chk(UhFxApply(win, -64, 32, 0, 0) == 0, "UH-6: one walk per direction");
    a = UhFxApply(win1, 64, -32, 1, 0);
    Chk(a == 1 && RF(UA(ve) + 0x9C) == 3000 && RF(UA(n1) + 0x1C) == 110 && RF(UA(rp) + 12) == 3002 && RF(UA(po) + 0xAC) == 3010 && RF(UA(meta) + 0x148) == 100 && g_uhFxInexact == 0, "UH-6 back: identity");
    RD(UA(comps) + 0xB0 + 0x38) = 0;   // the real MetaParticles vtable is not mapped here: its restart is left out
    // one-way: restart of the unknown type (Stop(1), Start(effect +0x3C)); rollback on the main thread shifts back
    UhFxFree();
    a = UhFxApply(win, -64, 32, 0, 1);
    Chk(a == 1 && g_uhFakeStops == 1 && g_uhFakeStarts == 1 && g_uhFakeStartArg == 77, "UH-6 one-way: unknown type restarted with EA's argument");
    UhFxUndo(1);
    Chk(RF(UA(ve) + 0x9C) == 3000 && RF(UA(n2) + 0x14) == 2990 && g_uhFakeStarts == 2, "UH-6 rollback: back by the inverse step, restarted again");
    // rollback on the sim thread: left shifted, counted
    UhFxFree(); UhFxApply(win, -64, 32, 0, 1); g_uhFakeMain = false; long b0 = g_uhFxBackSkipped; UhFxUndo(1); g_uhFakeMain = true;
    Chk(g_uhFxBackSkipped == b0 + 1 && RF(UA(ve) + 0x9C) == 2936, "UH-6 rollback off the main thread: left, counted");
    // a broken particle list (count too small) stops the walk
    UhFxFree(); RF(UA(ve) + 0x9C) = 3000; RD(UA(po) + 0x24) = 1;
    Chk(UhFxApply(win, -64, 32, 0, 0) < 0, "UH-6: particle list longer than its count refuses");
    UhFxFree();
  }
  BYTE* all[] = { mgr, bk, node, w, slots, live, ve, ve2, comps, po, n1, n2, ro, rp, meta, unk, uvt };
  for (BYTE* p : all) _aligned_free(p);
  g_uhFx = sFx; g_uhFxMgr = sM; g_uhIsMain = sI;
}

// UH-7 / UH-8 on fakes
static DWORD g_uhFakeRouteMgr;
static DWORD UhFakeRouteMgr() { return g_uhFakeRouteMgr; }
static void SelfCheckUh78() {
  const int sR = g_uhRoute, sL = g_uhLoose, sC = g_uhFpComplete; DWORD (*sM)() = g_uhRouteMgr; DWORD (*sLv)(DWORD) = g_fpLevels;
  BYTE *R = UhZ(0x40), *r = UhZ(0x200), *C = UhZ(0x50), *d = UhZ(0x50), *pn1 = UhZ(12), *pn2 = UhZ(12), *p = UhZ(0x190), *nodes = UhZ(0x60), *ipn = UhZ(12), *ip = UhZ(0x70),
       *r2 = UhZ(0x200), *fp = UhZ(0x40), *cache = UhZ(0x24), *polys = UhZ(16), *pts = UhZ(16);
  bool ok = R && r && C && d && pn1 && pn2 && p && nodes && ipn && ip && r2 && fp && cache && polys && pts;
  Chk(ok, "UH-7/8 fakes allocated");
  if (ok) {
    g_uhFakeRouteMgr = UA(R); g_uhRouteMgr = UhFakeRouteMgr; g_fpLevels = UhFakeLevels;
    const DWORD head = UA(R) + 0x38;
    RD(head) = UA(r) + 0x10; RD(UA(r) + 0x10) = head;
    RD(UA(r)) = kUhRouteVt; *(BYTE*)(r + 0x61) = 1; RF(UA(r) + 0x70) = 3000; RF(UA(r) + 0x78) = 100;
    RD(UA(r) + 0x144) = UA(C); RD(UA(C) + 0x18) = UA(d) + 4; RD(UA(d) + 4) = UA(C) + 0x18; RD(UA(d)) = 0x010041C8; RF(UA(d) + 0x30) = 3100; RF(UA(d) + 0x38) = 120;
    // the same path twice in the route's list: planned once
    RD(UA(r) + 0xE0) = UA(pn1); RD(UA(pn1)) = UA(pn2); RD(UA(pn2)) = UA(r) + 0xE0; RD(UA(pn1) + 8) = UA(p); RD(UA(pn2) + 8) = UA(p);
    RD(UA(p) + 0x98) = UA(nodes); RD(UA(p) + 0x9C) = UA(nodes) + 0x60; RF(UA(nodes)) = 3000; RF(UA(nodes) + 8) = 100; RF(UA(nodes) + 0x30) = 3050; RF(UA(nodes) + 0x38) = 110;
    RD(UA(p) + 0xB0) = kUhPlainPath; RD(UA(p) + 0x170) = UA(ipn); RD(UA(ipn)) = UA(p) + 0x170; RD(UA(ipn) + 8) = UA(ip); RF(UA(ip) + 0x10) = 3020; RF(UA(ip) + 0x18) = 104;
    const Win win = { 0, 4096, 0, 4096 };
    UhFree(); g_uhWhy = NULL;
    Chk(UhRoutes(win, -64, 32, 1) == 0 && g_uh.n == 10, "UH-7 gate: route, goal, two nodes (path seen twice), interest point");
    g_uh.on = 1; g_uh.routes = 1;
    Chk(UhApply(0) == 0 && RF(UA(r) + 0x70) == 2936 && RF(UA(d) + 0x38) == 152 && RF(UA(nodes) + 0x30) == 2986 && RF(UA(ip) + 0x18) == 136 && RF(UA(nodes)) == 2936, "UH-7 forward: every point moved once");
    int slots = 0; Chk(UhVerify(1, 1, &slots) == 0, "UH-7 verify");
    Chk(UhUndo() && RF(UA(nodes)) == 3000 && RF(UA(ip) + 0x10) == 3020, "UH-7 rollback");
    UhFree();
    // a route made since the gate aborts before any write
    UhRoutes(win, -64, 32, 1); g_uh.on = 1; g_uh.routes = 1;
    RD(UA(r) + 0x10) = UA(r2) + 0x10; RD(UA(r2) + 0x10) = head;
    Chk(UhApply(0) < 0 && !strcmp(g_uhWhy, "uh7-routes-changed") && RF(UA(r) + 0x70) == 3000, "UH-7: route list changed aborts, nothing written");
    RD(UA(r) + 0x10) = head; UhFree();
    // a route with points on both sides refuses a one-way slide; a round trip shifts the inside ones
    RF(UA(ip) + 0x10) = 9000;
    Chk(UhRoutes(win, -64, 32, 1) < 0 && !strcmp(g_uhWhy, "uh7-route-straddles"), "UH-7: straddling route refuses one-way");
    UhFree(); Chk(UhRoutes(win, -64, 32, 0) == 0 && g_uh.n == 8, "UH-7: round trip plans the inside points");
    UhFree(); RF(UA(ip) + 0x10) = 3020;
    // UH-8: a count-0 world footprint in the registry
    RD(UA(fp)) = 0x00FEB5F8; RD(UA(fp) + 0x38) = UA(cache);
    RD(UA(cache)) = UA(polys); RD(UA(cache) + 4) = UA(polys) + 16; *(BYTE*)(cache + 0x20) = 1;
    RD(UA(polys)) = UA(pts); RD(UA(polys) + 4) = UA(pts) + 16; RF(UA(pts)) = 3000; RF(UA(pts) + 4) = 100; RF(UA(pts) + 8) = 3010; RF(UA(pts) + 12) = 108;
    RF(UA(cache) + 0x10) = 3000; RF(UA(cache) + 0x14) = 100; RF(UA(cache) + 0x18) = 3010; RF(UA(cache) + 0x1C) = 108;
    AcquireSRWLockExclusive(&g_uhFpLock); UhFpIns(UA(fp)); ReleaseSRWLockExclusive(&g_uhFpLock);
    g_uhFpComplete = 0; Chk(UhLoose(win, -64, 32, 1) < 0 && !strcmp(g_uhWhy, "uh8-registry-incomplete"), "UH-8: incomplete registry refuses one-way");
    UhFree(); g_uhFpComplete = 1;
    Chk(UhLoose(win, -64, 32, 1) == 0 && g_uh.n == 8 && g_uhFpPlanN == 1, "UH-8 gate: two points and the bounds");
    g_uh.on = 1; g_uh.loose = 1;
    Chk(UhApply(0) == 0 && RF(UA(pts)) == 2936 && RF(UA(pts) + 12) == 140 && RF(UA(cache) + 0x18) == 2946, "UH-8 forward: points and bounds");
    Chk(UhUndo() && RF(UA(pts)) == 3000, "UH-8 rollback");
    UhFree();
    RD(UA(fp) + 0x34) = 1u << 26; Chk(UhLoose(win, -64, 32, 1) == 0 && g_uh.n == 0, "UH-8: a footprint in a tree is left to UH-2 / its lot");
    UhFree(); RD(UA(fp) + 0x34) = 0;
    UhLoose(win, -64, 32, 1); g_uh.on = 1; g_uh.loose = 1;
    AcquireSRWLockExclusive(&g_uhFpLock); UhFpDel(UA(fp)); ReleaseSRWLockExclusive(&g_uhFpLock);
    Chk(UhApply(0) < 0 && !strcmp(g_uhWhy, "uh8-fp-destroyed") && RF(UA(pts)) == 3000 && g_uhFpN == 0, "UH-8: footprint freed since the gate aborts, nothing written");
    UhUndo(); UhFree();
  }
  BYTE* all[] = { R, r, C, d, pn1, pn2, p, nodes, ipn, ip, r2, fp, cache, polys, pts };
  for (BYTE* q : all) _aligned_free(q);
  g_uhRoute = sR; g_uhLoose = sL; g_uhFpComplete = sC; g_uhRouteMgr = sM; g_fpLevels = sLv;
}

static void SelfCheckUh() {
  const int sTree = g_uhTree, sLot = g_uhLot, sFrame = g_uhFrame, sScene = g_uhScene; const DWORD sVt = g_uhTreeVt;
  DWORD (*sLv)(DWORD) = g_fpLevels; void (*sW)(DWORD, float*) = g_lotW2L; void (*sL)(DWORD, float*) = g_lotL2W; void (*sF)(DWORD) = g_plannerFlush;
  g_fpLevels = UhFakeLevels; g_lotW2L = UhFakeW2L; g_lotL2W = UhFakeL2W; g_plannerFlush = UhFakeFlush;

  // origin picks (§8.8.17 UH-1): window [0, 2048), c = 1, root side 4096, min -1, max 2049
  { float o; Chk(UhPick(-1, 2049, 4096, -1, -256, &o) == 0 && o == -257, "UH-1 pick: small step keeps the slots");
    Chk(UhPick(-1, 2049, 4096, -1, -2048, &o) == -1 && o == -1, "UH-1 pick: a half-root step permutes");
    Chk(UhPick(-1, 2049, 4096, -1, 2048, &o) == 1 && o == -1, "UH-1 pick: the other way");
    Chk(UhPick(-1, 2049, 2048, -1, -4096, &o) == 2, "UH-1 pick: no origin covers"); }

  // a planner with the world lot, one tree (internal root, children in slots 1 and 3), one world-lot footprint
  volatile u64 widV = 0x0000000100000007ull, lidV = 0x0000000100000009ull; const u64 wid = widV, lid = lidV;
  BYTE *rw = UhZ(0x1000), *P = UhZ(0x200), *bk = UhZ(64), *nodeW = UhZ(0x1A0), *nodeL = UhZ(0x1A0), *tv = UhZ(16), *tree = UhZ(0x60), *root = UhZ(0x20),
       *c1 = UhZ(0x20), *c3 = UhZ(0x20), *wm = UhZ(0x100), *wl = UhZ(0x60), *H = UhZ(0x10), *hb = UhZ(16), *hn = UhZ(0x14), *he = UhZ(0x14), *fp = UhZ(0x40),
       *cache = UhZ(0x24), *polys = UhZ(16), *pts = UhZ(32), *R = UhZ(0x20), *lot = UhZ(0x1C0), *rooms = UhZ(0x44), *pv = UhZ(8), *portal = UhZ(0x60),
       *eb = UhZ(16), *en1 = UhZ(12), *en2 = UhZ(12);
  bool built = rw && P && bk && nodeW && nodeL && tv && tree && root && c1 && c3 && wm && wl && H && hb && hn && he && fp && cache && polys && pts && R && lot && rooms && pv && portal && eb && en1 && en2;
  Chk(built, "UH fakes allocated");
  if (built) {
    const DWORD fakeVt = 0xDEAD0001; g_uhTreeVt = fakeVt;
    RD(UA(rw) + 0x95C) = UA(P);
    RD(UA(P) + 0x4C) = UA(bk); RD(UA(P) + 0x50) = 4; RF(UA(P) + 0xB8) = 1.0f;
    RD(UA(nodeW)) = (DWORD)wid; RD(UA(nodeW) + 4) = (DWORD)(wid >> 32); RD(UA(bk) + 4 * ((DWORD)wid % 4)) = UA(nodeW);
    RD(UA(nodeL)) = (DWORD)lid; RD(UA(nodeL) + 4) = (DWORD)(lid >> 32); RD(UA(bk) + 4 * ((DWORD)lid % 4)) = UA(nodeL);
    const DWORD eW = UA(nodeW) + 0x10, eL = UA(nodeL) + 0x10;
    RD(eW + 0x74) = UA(tv); RD(eW + 0x78) = UA(tv) + 4; RD(UA(tv)) = UA(tree);
    RD(UA(tree)) = fakeVt; RF(UA(tree) + 4) = -1; RF(UA(tree) + 8) = -1; RF(UA(tree) + 0xC) = 2049; RF(UA(tree) + 0x10) = 2049;
    RD(UA(tree) + 0x20) = UA(P); RD(UA(tree) + 0x24) = UA(root); RF(UA(tree) + 0x38) = 4096;
    RD(UA(root) + 4) = 1; RD(UA(root) + 0xC + 4) = UA(c1); RD(UA(root) + 0xC + 12) = UA(c3);
    RD(UA(wm) + 0xB0) = UA(wl); RD(UA(wl) + 0x48) = (DWORD)wid; RD(UA(wl) + 0x4C) = (DWORD)(wid >> 32);
    // footprint hash [P+0x24]: one node -> entry (fp, tree)
    RD(UA(P) + 0x24) = UA(H); RD(UA(H) + 4) = UA(hb); RD(UA(H) + 8) = 1; RD(UA(hb)) = UA(hn); RD(UA(hn) + 8) = UA(he);
    RD(UA(he) + 8) = UA(fp); RD(UA(he) + 0xC) = UA(tree);
    RD(UA(fp) + 0x34) = 1u << 26; RD(UA(fp) + 0x38) = UA(cache);
    RD(UA(cache)) = UA(polys); RD(UA(cache) + 4) = UA(polys) + 16; *(BYTE*)(cache + 0x20) = 1;
    RD(UA(polys)) = UA(pts); RD(UA(polys) + 4) = UA(pts) + 16;
    RF(UA(pts)) = 3000; RF(UA(pts) + 4) = 100; RF(UA(pts) + 8) = 3010; RF(UA(pts) + 12) = 120;
    RF(UA(cache) + 0x10) = 3000; RF(UA(cache) + 0x14) = 100; RF(UA(cache) + 0x18) = 3010; RF(UA(cache) + 0x1C) = 120;
    // routing table: 64 x 64 chunks
    RD(UA(R)) = 64; RD(UA(R) + 4) = 64;
    // a lot at (3000, 100) with its entry, one room, one portal, one edge-hash node pair
    RF(UA(lot) + 0x190) = 3000; RF(UA(lot) + 0x198) = 100; RF(UA(lot) + 0x1A0) = 0.5f;
    UhFakeW2L(UA(lot), (float*)(DWORD_PTR)(eL + 0xA0)); UhFakeL2W(UA(lot), (float*)(DWORD_PTR)(eL + 0xE0));
    RD(eL + 0x84) = UA(lot);
    const int c0 = 3 * 64 + 93;   // chunk (x 93, z 3): 3000 / 32, 100 / 32 (any value inside the grid)
    RD(eL + 8) = 0x0005u | ((DWORD)c0 << 16);
    RD(eL + 0x90) = UA(rooms); RD(eL + 0x94) = UA(rooms) + 0x44;
    RD(UA(rooms) + 4) = UA(pv); RD(UA(rooms) + 8) = UA(pv) + 4; RD(UA(rooms) + 0x14) = UA(pv); RD(UA(rooms) + 0x18) = UA(pv) + 4;  // the same portal twice
    RD(UA(pv)) = UA(portal); RD(UA(portal) + 0x4C) = 0xABC4000u | (DWORD)c0; RF(UA(portal) + 0x50) = 3005; RF(UA(portal) + 0x54) = 104;
    RD(eL + 0x124) = UA(eb); RD(eL + 0x128) = 3;
    RD(UA(en1)) = ((DWORD)c0 << 16) | 2; RD(UA(en2)) = ((DWORD)(c0 + 1) << 16) | 7;
    RD(UA(eb) + 4 * (RD(UA(en1)) % 3)) = UA(en1); RD(UA(en2) + 8) = RD(UA(eb) + 4 * (RD(UA(en2)) % 3)); RD(UA(eb) + 4 * (RD(UA(en2)) % 3)) = UA(en2);
    Item li; memset(&li, 0, sizeof li); li.p = UA(lot); li.id = lid; li.holder = H_LOT;
    const Win win = { 0, 2048, 0, 2048 };
    const DWORD h0 = UhMapSum(eL + 0x120);
    g_uhTree = g_uhLot = 1; g_uhScene = 0; g_uhFrame = 0;
    // window [0, 2048): the lot (3000) is outside it, so the lot step plans nothing; the window here is the tree's
    Win wl2 = { 0, 4096, 0, 4096 };
    // 1) round trip of a half-root step (-2048, 0): slots permuted, origin kept, polygons moved, all back exactly
    int f0 = g_uhFakeFlushes;
    int gr = UhGate(UA(rw), UA(wm), UA(R), win, -2048, 0, 0, 2, &li, 1);
    Chk(gr == 1 && g_uhFakeFlushes == f0 + 1 && g_uh.trees == 1 && g_uh.fps == 1, "UH gate: one tree, one footprint, EA flush ran");
    Chk(UhApply(0) == 0 && RD(UA(root) + 0xC) == UA(c1) && RD(UA(root) + 0xC + 8) == UA(c3) && !RD(UA(root) + 0xC + 4) && RF(UA(tree) + 4) == -1, "UH-1 forward: slots 1, 3 -> 0, 2, origin -1");
    // slide = the world at the shifted origin: child box x = min + ix * S0/2 moved by -2048
    Chk(RF(UA(tree) + 4) + 0 * 2048.0f == -1 + 1 * 2048.0f - 2048.0f, "UH-1 forward: child box moved by the step");
    Chk(RF(UA(pts)) == 952 && RF(UA(cache) + 0x18) == 962 && RF(UA(pts) + 4) == 100, "UH-2 forward: points and bounds moved in x only");
    int slots = 0;
    Chk(UhVerify(1, 1, &slots) == 0 && slots > 0, "UH verify: one-way end values");
    Chk(UhApply(1) == 0 && RD(UA(root) + 0xC + 4) == UA(c1) && RD(UA(root) + 0xC + 12) == UA(c3) && RF(UA(pts)) == 3000, "UH back: identity");
    slots = 0; Chk(UhVerify(0, 1, &slots) == 0, "UH verify: round trip = identity");
    UhFree();
    // 2) a value changed after the gate aborts and the rollback restores every byte
    gr = UhGate(UA(rw), UA(wm), UA(R), win, -2048, 0, 0, 2, &li, 1);
    RF(UA(pts) + 8) = 3011;
    Chk(gr == 1 && UhApply(0) < 0 && g_uhWhy && !strcmp(g_uhWhy, "uh-changed"), "UH apply: a changed value aborts before any write");
    Chk(RF(UA(pts)) == 3000 && RD(UA(root) + 0xC + 4) == UA(c1), "UH apply: nothing written on abort");
    RF(UA(pts) + 8) = 3010; UhUndo(); UhFree();
    // 3) a shared footprint refuses one-way, plans round trips
    RD(UA(fp) + 0x34) = 2u << 26;
    Chk(UhGate(UA(rw), UA(wm), UA(R), win, -2048, 0, 1, 1, &li, 1) < 0 && !strcmp(g_uhWhy, "uh2-fp-shared"), "UH-2: shared footprint refuses one-way");
    UhFree();
    Chk(UhGate(UA(rw), UA(wm), UA(R), win, -2048, 0, 0, 2, &li, 1) == 1 && g_uh.shared == 1, "UH-2: shared footprint left alone on a round trip");
    UhFree(); RD(UA(fp) + 0x34) = 1u << 26;
    // 4) a child that would leave the root refuses
    RD(UA(root) + 0xC) = UA(c3);
    Chk(UhGate(UA(rw), UA(wm), UA(R), win, -2048, 0, 0, 2, &li, 1) < 0 && !strcmp(g_uhWhy, "uh1-child-out"), "UH-1: a child out of the root refuses");
    UhFree(); RD(UA(root) + 0xC) = 0;
    // 5) lot entry (window covers the lot): step (-64, -32) = 2 chunks x, 1 chunk z
    g_uhTree = 0;
    gr = UhGate(UA(rw), UA(wm), UA(R), wl2, -64, -32, 1, 1, &li, 1);
    Chk(gr == 1 && g_uh.entries == 1 && g_uh.portals == 1 && g_uh.nm == 1 && g_uh.keys == 2, "UH-3 gate: one entry, one portal (seen twice), two edge keys");
    const int cN = c0 - 64 - 2;
    Chk(UhApply(0) == 0 && RF(eL + 0xA0 + 48) == -2936 && RF(eL + 0xE0 + 56) == 68 && RF(eL + 0xE0 + 52) == -0.5f, "UH-3 forward: matrices = the builders at the new origin");
    Chk(RF(UA(portal) + 0x50) == 2941 && RF(UA(portal) + 0x54) == 72 && (RD(UA(portal) + 0x4C) & 0x3FFF) == (DWORD)cN && (RD(UA(portal) + 0x4C) & ~0x3FFFu) == 0xABC4000u, "UH-3 forward: portal point and chunk");
    Chk((RD(eL + 8) >> 16) == (DWORD)cN && (RD(eL + 8) & 0xFFFF) == 5 && (RD(UA(en1)) >> 16) == (DWORD)cN, "UH-3 forward: anchor and edge keys");
    DWORD hit = 0; for (DWORD q = RD(UA(eb) + 4 * (RD(UA(en2)) % 3)); q; q = RD(q + 8)) hit |= q == UA(en2);
    Chk(hit != 0, "UH-3 forward: edge node in its new bucket");
    slots = 0; Chk(UhVerify(1, 1, &slots) == 0, "UH-3 verify: keys and values");
    Chk(UhUndo() && RF(UA(portal) + 0x50) == 3005 && (RD(eL + 8) >> 16) == (DWORD)c0 && UhMapSum(eL + 0x120) == h0 && (RD(UA(en1)) >> 16) == (DWORD)c0, "UH-3 rollback: every value and key back");
    UhFree();
    // 6) a stale entry refuses; a portal that would leave the grid refuses
    RF(eL + 0xA0 + 52) = 9;
    Chk(UhGate(UA(rw), UA(wm), UA(R), wl2, -64, -32, 1, 1, &li, 1) < 0 && !strcmp(g_uhWhy, "uh3-matrix-stale"), "UH-3: stale matrices refuse");
    UhFree(); RF(eL + 0xA0 + 52) = 0.5f;
    RD(UA(portal) + 0x4C) = 0xABC4000u | 1;   // chunk x 1: x - 2 falls off the grid
    Chk(UhGate(UA(rw), UA(wm), UA(R), wl2, -64, -32, 1, 1, &li, 1) < 0 && !strcmp(g_uhWhy, "uh3-portal-dropped"), "UH-3: portal off the grid refuses");
    UhFree(); RD(UA(portal) + 0x4C) = 0xABC4000u | (DWORD)c0;
    // 7) switches off: the gate touches nothing
    g_uhTree = g_uhLot = 0; f0 = g_uhFakeFlushes;
    Chk(UhGate(UA(rw), UA(wm), UA(R), win, -2048, 0, 1, 1, &li, 1) == 0 && !g_uh.on && g_uhFakeFlushes == f0, "UH off: nothing planned, no EA call");
    // 8) UH-5 fog map: shift, x copy, rollback by key
    BYTE* som = UhZ(0x1200); BYTE* fb = UhZ(8); BYTE* fn = UhZ(0x50);
    if (som && fb && fn) {
      RD(UA(som) + kUhFogMap + 4) = UA(fb); RD(UA(som) + kUhFogMap + 8) = 2; RD(UA(fb) + 4) = UA(fn);
      RD(UA(fn)) = 0x1234; RF(UA(fn) + 0x10) = 500; RF(UA(fn) + 0x14) = 7; RF(UA(fn) + 0x18) = 600; RF(UA(fn) + 0x1C) = 500;
      Chk(UhFogShift(UA(som), -64, 32) == 1 && RF(UA(fn) + 0x10) == 436 && RF(UA(fn) + 0x18) == 632 && RF(UA(fn) + 0x1C) == 436 && RF(UA(fn) + 0x14) == 7, "UH-5 fog: centre moved, x copy follows");
      Chk(UhFogShift(UA(som), 64, -32) == 1 && RF(UA(fn) + 0x10) == 500, "UH-5 fog: back = identity");
      UhFogShift(UA(som), -64, 32);
      Chk(UhFogUndo(UA(som)) == 1 && RF(UA(fn) + 0x10) == 500 && RF(UA(fn) + 0x18) == 600 && RF(UA(fn) + 0x1C) == 500, "UH-5 rollback: the gate value back");
      UhFree();
    }
    _aligned_free(som); _aligned_free(fb); _aligned_free(fn);
    // 9) the unmapped list: covered entries only with every switch of theirs
    { const int sc = g_uhFpComplete, sr = g_uhRoute, sl = g_uhLoose;
      g_uhTree = 1; g_uhLot = 1; g_uhRoute = 1; g_uhLoose = 1; g_uhFpComplete = 0; Chk(!UhCovers(1), "UH list: routing needs a complete footprint registry");
      g_uhFpComplete = 1; g_uhRoute = 0; Chk(!UhCovers(1), "UH list: routing needs RoutePaths");
      g_uhRoute = 1; Chk(UhCovers(1) && UhLeft(1) == NULL && !UhCovers(5), "UH list: routing covered with all four parts, window restore stays");
      g_uhFpComplete = sc; g_uhRoute = sr; g_uhLoose = sl; }
  }
  BYTE* all[] = { rw, P, bk, nodeW, nodeL, tv, tree, root, c1, c3, wm, wl, H, hb, hn, he, fp, cache, polys, pts, R, lot, rooms, pv, portal, eb, en1, en2 };
  for (BYTE* p : all) _aligned_free(p);
  Chk(UhFrameBlock() == 0 || RD(kUhFrameDbPP) != 0, "UH-4: no FrameDatabase = nothing done");
  SelfCheckUhFx();
  SelfCheckUh78();
  UhFree();
  g_uhTree = sTree; g_uhLot = sLot; g_uhFrame = sFrame; g_uhScene = sScene; g_uhTreeVt = sVt;
  g_fpLevels = sLv; g_lotW2L = sW; g_lotL2W = sL; g_plannerFlush = sF;
}
#undef UA
