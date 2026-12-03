// Gap sweep (docs/022 §8.8.19, docs/030 G-610, G-612, G-613, G-627). Included by rebase.cpp after rebase-uh.inl; the
// other files call in through one-line hooks. Static work: capstone on the Steam 1.67 copy (2026-11-27); no game run.
// Seven [Rebase] switches, each 0 by default, each with its own EA byte checks (a mismatch turns that part off).
//
//   StripReaders (G-627) R-9's rebuild of the entered cells and the shape user data. A shape's +0x40 / +0x44 is a user
//     data pair (SetUserData = vt+0xC 0x682780) that the raycasts copy into their hit record (0x686D62, 0x6870FA) and
//     callers compare with an object id (0xCCF4D2). The base ctor 0x682890 zeroes it, the copy ctor 0x682950 copies it
//     and no terrain builder sets it (0xC2A840, 0xC85270, 0xC83200, 0xC84090), so the descriptor shape and the cell's
//     clone both hold 0 / 0 [verified]. Gate: a leaving cell whose clone or descriptor shape holds a non-zero pair
//     refuses (r9-clone-userdata: the rebuild would drop an owner we do not know). Step check: every new clone holds its
//     descriptor shape's pair.
//   StripPhysDirect (G-627) EA's physics add 0x686ED0 / remove 0x686F50 apply at once only on the sim thread
//     ([0x11D8A8C], 0x7D99F0) or when the world has no queue (+0xC); on any other thread they post 0x5B57E39 / 0x5B57E61
//     with an AddRef'd shape (0x686E50) to world +0xC [verified]. The R-9 step runs on the main thread, so the realm keeps
//     listing the old clone and not the new one until that queue drains (where it drains is not read). With the switch
//     the step calls the realm's own add 0x6823E0 / remove 0x682080 on [world+8], the body of the sim-thread path, while
//     the sim is parked. Gate: a leaving clone the realm does not list refuses (r9-phys-unlisted: a queued add is still
//     pending, a direct remove would run ahead of it). Step check: every new clone sits at its index +0x38 in the realm
//     vector +8 / +0xC, and the realm count moved by exactly the adds and removes made.
//   FxRestartQuiet (G-610) UH-6 restarts MetaParticles, FastParticles, Distribute and Decal components with Stop(1) /
//     Start. Of their Stop / Start bodies only Distribute's Stop reaches the global message server ([0x11B1378] via
//     0x44C470): 0x8D12B0 -> 0x8CEA90 sends (vt+0x18 Send, synchronous) the definition's id (+0x18 -> +0x124, when non-zero) with the effect's
//     object id (+0xE8 / +0xEC). Any listener can take it, so a restart could tell script or the sim that an effect
//     stopped [verified post; listeners not read]. MetaParticles' Stop(1) hard-stops its particles' child effects, whose
//     Distribute components reach the same 0x8CEA90. With the switch the call at 0x8CEABC becomes `xor eax, eax` (EA's own
//     "no server" branch skips the send) for the length of UH-6's walk on a one-way slide, main thread only (effects are
//     main-thread state); restored right after. The effect-level start / finish post (0x92D9B0 / 0x92D0A0, id = effect
//     definition +8) is never reached by the restart: hard stops clear the started bit, so 0x92D0A0 posts nothing.
//   HeldRoutes (G-612) script's route destroy (icalls 0x750400 / 0x7511D0 -> 0x74E490) unregisters a route (0x74E410:
//     handle and list reference released) while followers may still hold it; the route lives until its dtor 0x75D640
//     [verified]. EA keeps no list of them, so entry hooks on 0x74E410 (insert route = arg - 4 when its vtable is the
//     route's) and 0x75D640 (erase) keep one, installed before the first world load; the UH-7 gate plans every held
//     route like a registered one. A held route destroyed or added between the gate and the write aborts the run.
//   HeldPaths (G-612) paths (0x190 bytes, vtable 0x10214D8, written only by the ctor 0x8204B0, the copy ctor 0x81FA20
//     and the dtor 0x81FF60; no class derives from it) are refcounted, so a follower can hold one after its route
//     released it. Entry hooks on the three keep a registry; a one-way slide refuses (uh7-held-path) when a path no
//     route reaches has a point in the window (its holder is not known, so it is not moved).
//   PathTypes (G-612) path +0xB0 type, +0xB8 / +0xBC ids and +0xC0 point are copied from the planner's 0x40-byte segment
//     record (+0x10, +0x18 / +0x1C, +0x20; 0x81C194..0x81C1B2). 0x443F45CE (0x81B168) takes the same world point and ids
//     as the portal record before it, so +0xC0 is a world point and moves; 0xE99B65D5 (0x81AC07) re-tags a record made by
//     0x81A0E0 with ids 0 and point 0, so +0xC0 holds no point (UH-7 already lets an all-zero +0xC0 pass) [verified].
//   LooseCheck (G-613) a count-0 footprint cache changes outside the 1 -> 0 site: the polygon setters 0x80F6A0 /
//     0x80F710 replace a level's polygons (flag 0 from 0x831710, 0x831BA0, 0x8321F0 keeps the count at 0, in the caller's
//     frame, not read), and their vector copy can move the buffers UH-8 planned. The gate records a shape signature of
//     every planned footprint (vtable, count, cache, valid bytes, every vector pointer); the write compares it first and
//     aborts (uh8-cache-moved) before any value is written. The 1 -> 0 transition itself is only in vt+0x6C 0x80E130 of
//     all nine polygon vtables, reached in the routing and footprint code (0x600000..0x860000) from 0x6669A7 only.
static int g_gsReaders, g_gsPhysDirect, g_gsQuiet, g_gsHeldRoutes, g_gsHeldPaths, g_gsPathTypes, g_gsLoose;
static int g_gsRoutesComplete, g_gsPathsComplete;
static long g_gsR9Refused, g_gsR9Direct, g_gsR9Bad, g_gsQuietN, g_gsHeldN, g_gsHeldPathRefused, g_gsLooseMoved, g_gsRegFail;
enum { GS_READERS, GS_PHYS, GS_QUIET, GS_HELDR, GS_HELDP, GS_TYPES, GS_LOOSE, GS_N };
struct GsSite { DWORD a; BYTE n; BYTE b[12]; int part; const char* what; };
static const GsSite kGsSites[] = {
  { 0x00682780, 11, { 0x8B, 0x44, 0x24, 0x04, 0x8B, 0x54, 0x24, 0x08, 0x89, 0x41, 0x40 }, GS_READERS, "SetUserData 0x682780 writes +0x40 / +0x44" },
  { 0x00682986, 12, { 0x8B, 0x51, 0x40, 0x89, 0x50, 0x40, 0x8B, 0x49, 0x44, 0x89, 0x48, 0x44 }, GS_READERS, "shape copy ctor copies +0x40 / +0x44" },
  { 0x00682909, 6, { 0x89, 0x48, 0x40, 0x89, 0x48, 0x44 }, GS_READERS, "shape base ctor zeroes +0x40 / +0x44" },
  { 0x00FEFA48, 4, { 0x80, 0x27, 0x68, 0x00 }, GS_READERS, "descriptor shape vtable +0xC is SetUserData" },
  { 0x006823FF, 3, { 0x89, 0x46, 0x38 }, GS_PHYS, "realm add stores the index +0x38" },
  { 0x0068208E, 3, { 0x8B, 0x47, 0x38 }, GS_PHYS, "realm remove reads the index +0x38" },
  { 0x00686F42, 9, { 0x8B, 0x4E, 0x08, 0x52, 0xE8, 0x95, 0xB4, 0xFF, 0xFF }, GS_PHYS, "physics add's direct path: [world+8] 0x6823E0" },
  { 0x00686FBB, 8, { 0x8B, 0x4E, 0x08, 0xE8, 0xBD, 0xB0, 0xFF, 0xFF }, GS_PHYS, "physics remove's direct path: [world+8] 0x682080" },
  { 0x00686EDA, 6, { 0xFF, 0x15, 0x58, 0x51, 0xF9, 0x00 }, GS_PHYS, "physics add compares the current thread" },
  { 0x007D99F0, 6, { 0xA1, 0x8C, 0x8A, 0x1D, 0x01, 0xC3 }, GS_PHYS, "0x7D99F0 returns the sim thread id 0x11D8A8C" },
  { 0x008CEAAF, 7, { 0x83, 0xB9, 0x24, 0x01, 0x00, 0x00, 0x00 }, GS_QUIET, "Distribute stop message id +0x124" },
  { 0x008CEABC, 7, { 0xE8, 0xAF, 0xD9, 0xB7, 0xFF, 0x85, 0xC0 }, GS_QUIET, "Distribute stop: call 0x44C470, test eax" },
  { 0x0074E410, 8, { 0x56, 0x8B, 0x74, 0x24, 0x08, 0x85, 0xF6, 0x74 }, GS_HELDR, "route unregister 0x74E410" },
  { 0x0075D640, 8, { 0x83, 0xEC, 0x08, 0x53, 0x8B, 0xD9, 0x8B, 0x83 }, GS_HELDR, "route dtor 0x75D640" },
  { 0x0075D651, 6, { 0xC7, 0x03, 0xCC, 0x47, 0x00, 0x01 }, GS_HELDR, "route dtor writes the route vtable" },
  { 0x008204B0, 8, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC }, GS_HELDP, "path ctor 0x8204B0" },
  { 0x0081FA20, 8, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x51, 0x53 }, GS_HELDP, "path copy ctor 0x81FA20" },
  { 0x0081FF60, 12, { 0x51, 0x56, 0x8B, 0xF1, 0xC7, 0x06, 0xD8, 0x14, 0x02, 0x01, 0x8B, 0x8E }, GS_HELDP, "path dtor 0x81FF60" },
  { 0x0081C194, 12, { 0x8B, 0x43, 0xF0, 0x89, 0x87, 0xB0, 0x00, 0x00, 0x00, 0x8B, 0x4B, 0xF8 }, GS_TYPES, "segment record type to path +0xB0" },
  { 0x0081C1AF, 10, { 0x0F, 0x28, 0x03, 0x0F, 0x29, 0x87, 0xC0, 0x00, 0x00, 0x00 }, GS_TYPES, "segment record point to path +0xC0" },
  { 0x0081B168, 8, { 0xC7, 0x44, 0x24, 0x50, 0xCE, 0x45, 0x3F, 0x44 }, GS_TYPES, "0x443F45CE record after the portal record" },
  { 0x0081A11B, 7, { 0xC7, 0x40, 0x10, 0x67, 0x0B, 0x60, 0xC6 }, GS_TYPES, "0x81A0E0 plain record, point 0" },
  { 0x0081AC07, 7, { 0xC7, 0x40, 0xD0, 0xD5, 0x65, 0x9B, 0xE9 }, GS_TYPES, "0xE99B65D5 re-tags the plain record" },
  { 0x0080E130, 12, { 0x8B, 0x51, 0x34, 0x8B, 0xC2, 0xC1, 0xE8, 0x1A, 0xA8, 0x1F, 0x76, 0x23 }, GS_LOOSE, "footprint vt+0x6C 0x80E130 (lot count down)" },
  { 0x00FEB664, 4, { 0x30, 0xE1, 0x80, 0x00 }, GS_LOOSE, "footprint vtable +0x6C is 0x80E130" },
};

// ---- StripReaders / StripPhysDirect (G-627) ----
static DWORD GsRealmNow() { const DWORD pw = Readable(ATLAS_A(0x011CF490), 4) ? RD(ATLAS_A(0x011CF490)) : 0; return pw && Readable(pw + 8, 4) ? RD(pw + 8) : 0; }
static void EaGsRealmAdd(DWORD realm, DWORD s) { R9T2(ATLAS_A(0x006823E0), realm, s, 0); }
static void EaGsRealmRemove(DWORD realm, DWORD s) { R9T1(ATLAS_A(0x00682080), realm, s); }
static DWORD (*g_gsRealm)() = GsRealmNow;
static void (*g_gsRealmAdd)(DWORD, DWORD) = EaGsRealmAdd;
static void (*g_gsRealmRemove)(DWORD, DWORD) = EaGsRealmRemove;
static int g_gsRealmN0 = -1, g_gsRealmDelta;   // realm count before the step's first add or remove, and the ops since
static int GsRealmN(DWORD realm) { const DWORD b = RD(realm + 8), e = RD(realm + 0xC); return e >= b && (e - b) % 4 == 0 ? (int)((e - b) / 4) : -1; }
static bool GsListed(DWORD realm, DWORD s) { const int n = GsRealmN(realm); const DWORD i = RD(s + 0x38); return n > 0 && i < (DWORD)n && RD(RD(realm + 8) + 4 * i) == s; }
static void GsRealmMark(DWORD realm) { if (g_gsRealmN0 < 0) { g_gsRealmN0 = GsRealmN(realm); g_gsRealmDelta = 0; } }
static void GsShapeAddDirect(DWORD s) { const DWORD r = g_gsRealm(); if (r && s) { GsRealmMark(r); g_gsRealmAdd(r, s); g_gsRealmDelta++; g_gsR9Direct++; } }
static void GsShapeRemoveDirect(DWORD s) { const DWORD r = g_gsRealm(); if (r && s) { GsRealmMark(r); g_gsRealmRemove(r, s); g_gsRealmDelta--; } }
static bool GsUserData(DWORD s) { return s && (RD(s + 0x40) || RD(s + 0x44)); }
static DWORD GsCell(const R9State& s, int slot) { return RD(RD(s.owner + 0xB0) + 4 * slot); }
static DWORD GsDesc(const R9State& s, int slot) { return RD(s.td + 0xAC) + 0x70 * slot; }
// R-9 gate (sim thread, sim parked): NULL = go on, else the refusal code
static const char* GsR9Gate(const R9State& s) {
  g_gsRealmN0 = -1; g_gsRealmDelta = 0;
  if (!g_gsReaders && !g_gsPhysDirect) return NULL;
  const DWORD realm = g_gsPhysDirect ? g_gsRealm() : 0;
  const char* why = NULL;
  if (g_gsPhysDirect && (!realm || GsRealmN(realm) < 0)) why = "r9-phys-world";
  for (int i = 0; i < s.n && !why; i++) {
    const DWORD c = GsCell(s, s.c[i].slot), cs = RD(c + 0x70), ds = RD(GsDesc(s, s.c[i].slot) + 0x38);
    if (g_gsReaders && (GsUserData(cs) || GsUserData(ds))) why = "r9-clone-userdata";
    else if (g_gsPhysDirect && cs && !GsListed(realm, cs)) why = "r9-phys-unlisted";
  }
  if (why) g_gsR9Refused++;
  return why;
}
// after R-9's build (main thread): the number of entered cells that differ
static int GsR9Check() {
  if (!g_gsReaders && !g_gsPhysDirect) return 0;
  int bad = 0; const DWORD realm = g_gsPhysDirect ? g_gsRealm() : 0;
  for (int i = 0; i < g_r9.built; i++) {
    const DWORD c = GsCell(g_r9, g_r9.c[i].slot), cs = RD(c + 0x70), ds = RD(GsDesc(g_r9, g_r9.c[i].slot) + 0x38);
    const bool ud = !g_gsReaders || (cs && ds && RD(cs + 0x40) == RD(ds + 0x40) && RD(cs + 0x44) == RD(ds + 0x44));
    const bool li = !g_gsPhysDirect || (cs && realm && GsListed(realm, cs));
    if (!(ud && li) && bad++ < 4) Log("R-9 check (G-627): slot %d clone 0x%08lX user data %d, in the physics realm %d", g_r9.c[i].slot, cs, ud, li);
  }
  if (g_gsPhysDirect && g_gsRealmN0 >= 0 && GsRealmN(realm) != g_gsRealmN0 + g_gsRealmDelta) {
    bad++; Log("R-9 check (G-627): physics realm holds %d shapes, want %d (%d before the step, %+d adds and removes)", GsRealmN(realm), g_gsRealmN0 + g_gsRealmDelta, g_gsRealmN0, g_gsRealmDelta);
  }
  g_gsR9Bad += bad;
  return bad;
}

// ---- FxRestartQuiet (G-610) ----
static DWORD g_gsQuietSite = 0x008CEABC;
static const BYTE kGsQuietOld[5] = { 0xE8, 0xAF, 0xD9, 0xB7, 0xFF }, kGsQuietNew[5] = { 0x33, 0xC0, 0x90, 0x90, 0x90 };   // call 0x44C470 / xor eax, eax
static BYTE g_gsQuietOldEa[5];                        // EA 1.69: the live call (its own rel32), what a restore writes back
static const BYTE* g_gsQuietOldB = kGsQuietOld;
static bool GsPatch5(DWORD at, const BYTE* want, const BYTE* now) {
  if (memcmp((const void*)(DWORD_PTR)at, want, 5)) return false;
  DWORD old;
  if (!VirtualProtect((void*)(DWORD_PTR)at, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
  memcpy((void*)(DWORD_PTR)at, now, 5);
  VirtualProtect((void*)(DWORD_PTR)at, 5, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)at, 5);
  return true;
}
// 1 = quiet from now (true when patched), 0 = restore; main thread only (0x8CEA90 runs in the effects update there)
static bool GsFxQuiet(int on) {
  if (!g_gsQuiet || !g_uhIsMain()) return false;
  const bool ok = on ? GsPatch5(g_gsQuietSite, g_gsQuietOldB, kGsQuietNew) : GsPatch5(g_gsQuietSite, kGsQuietNew, g_gsQuietOldB);
  if (on && ok) g_gsQuietN++;
  if (!ok) Log("WARN G-610: Distribute stop message site 0x%08lX not as expected (%s); left as it is", g_gsQuietSite, on ? "quiet" : "restore");
  return ok;
}

// ---- HeldRoutes / HeldPaths / PathTypes (G-612) ----
static const DWORD kGsPathVt = 0x010214D8, kGsPortalNext = 0x443F45CE;
static bool GsPathTypeHasPoint(DWORD ty) { return g_gsPathTypes && ty == kGsPortalNext; }
// pointer set, open addressing (0 empty, 1 deleted), its own lock
struct GsSet { DWORD* t; int cap, n, used, fail; SRWLOCK lk; };
static GsSet g_gsRoutes = { NULL, 0, 0, 0, 0, SRWLOCK_INIT }, g_gsPaths = { NULL, 0, 0, 0, 0, SRWLOCK_INIT };
static int GsSetFind(const GsSet& s, DWORD p) {
  if (!s.cap) return -1;
  DWORD h = (p * 2654435761u) & (DWORD)(s.cap - 1);
  for (int k = 0; k < s.cap; k++, h = (h + 1) & (DWORD)(s.cap - 1)) { if (s.t[h] == p) return (int)h; if (!s.t[h]) return -1; }
  return -1;
}
static void GsSetIns(GsSet& s, DWORD p) {   // exclusive lock held
  if (p <= 1 || GsSetFind(s, p) >= 0) return;
  if ((s.used + 1) * 2 > s.cap) {
    const int c = s.cap ? (s.n * 4 > s.cap ? s.cap * 2 : s.cap) : 1024;
    DWORD* t = (DWORD*)calloc((size_t)c, 4);
    if (!t) { s.fail = 1; return; }   // the registry is incomplete from here: the gate refuses one-way slides
    for (int i = 0; i < s.cap; i++) if (s.t[i] > 1) { DWORD h = (s.t[i] * 2654435761u) & (DWORD)(c - 1); while (t[h]) h = (h + 1) & (DWORD)(c - 1); t[h] = s.t[i]; }
    free(s.t); s.t = t; s.cap = c; s.used = s.n;
  }
  DWORD h = (p * 2654435761u) & (DWORD)(s.cap - 1);
  while (s.t[h] > 1) h = (h + 1) & (DWORD)(s.cap - 1);
  if (!s.t[h]) s.used++;
  s.t[h] = p; s.n++;
}
static void GsSetDel(GsSet& s, DWORD p) { const int i = GsSetFind(s, p); if (i >= 0) { s.t[i] = 1; s.n--; } }
static DWORD* g_gsHeldPlan; static int g_gsHeldPlanN, g_gsHeldSetN; static DWORD g_gsHeldSum;
static volatile LONG g_gsHeldDead;   // a planned held route destroyed since the gate
static int GsCmp(const void* a, const void* b) { const DWORD x = *(const DWORD*)a, y = *(const DWORD*)b; return x < y ? -1 : x > y; }
static void GsRouteHeld(DWORD a) {
  __try {
    if (!a || RD(a - 4) != kUhRouteVt) return;   // 0x74E490 passes the route's interface at +4; event args share the call
  } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
  AcquireSRWLockExclusive(&g_gsRoutes.lk); GsSetIns(g_gsRoutes, a - 4); ReleaseSRWLockExclusive(&g_gsRoutes.lk);
}
static void GsRouteGone(DWORD r) {
  AcquireSRWLockExclusive(&g_gsRoutes.lk);
  if (g_gsHeldPlanN && bsearch(&r, g_gsHeldPlan, g_gsHeldPlanN, 4, GsCmp)) InterlockedExchange(&g_gsHeldDead, 1);
  GsSetDel(g_gsRoutes, r);
  ReleaseSRWLockExclusive(&g_gsRoutes.lk);
}
static void GsPathMade(DWORD p) { AcquireSRWLockExclusive(&g_gsPaths.lk); GsSetIns(g_gsPaths, p); ReleaseSRWLockExclusive(&g_gsPaths.lk); }
static void GsPathGone(DWORD p) { AcquireSRWLockExclusive(&g_gsPaths.lk); GsSetDel(g_gsPaths, p); ReleaseSRWLockExclusive(&g_gsPaths.lk); }
// hook bodies (after pushad / pushfd: ecx 8 dwords above the return address, the hooked call's first argument 11)
static void __cdecl GsOnUnregister() { GsRouteHeld(((DWORD*)_AddressOfReturnAddress())[1 + 1 + 8 + 1]); }
static void __cdecl GsOnRouteDtor() { GsRouteGone(((DWORD*)_AddressOfReturnAddress())[1 + 1 + 6]); }
static void __cdecl GsOnPathCtor() { GsPathMade(((DWORD*)_AddressOfReturnAddress())[1 + 1 + 6]); }
static void __cdecl GsOnPathDtor() { GsPathGone(((DWORD*)_AddressOfReturnAddress())[1 + 1 + 6]); }
// EntryHook (rebase-p3.inl) for prologues whose whole instructions span up to 12 bytes: the 5-byte jmp goes in with
// one 8-byte compare-exchange, bytes 5..7 stay; the stub runs the moved instructions and jumps back to at + move
// `steamAt`: a Steam 1.67 address (or a fake); on EA 1.69 the mapped address and the live bytes that matched (as EntryHook)
static int GsHook(DWORD steamAt, const BYTE* want, int nWant, int move, void (__cdecl* pre)()) {
  const DWORD at = ATLAS_A(steamAt); BYTE live[12];
  if (AtlasEdition() == kAtlasEdEa169) { if (!at || nWant > 12 || !AtlasShapeLive(steamAt, 0, want, (size_t)nWant, live)) return 0; want = live; }
  if ((at & 7) || move < 5 || move > 12 || nWant < 8 || nWant < move || memcmp((const void*)(DWORD_PTR)at, want, (size_t)nWant)) return 0;
  BYTE* s = (BYTE*)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (!s) return -1;
  int k = 0;
  s[k++] = 0x60; s[k++] = 0x9C; s[k] = 0xE8; *(LONG*)(s + k + 1) = (LONG)((DWORD_PTR)pre - ((DWORD_PTR)s + k + 5)); k += 5;
  s[k++] = 0x9D; s[k++] = 0x61;
  memcpy(s + k, want, (size_t)move); k += move;
  s[k] = 0xE9; *(LONG*)(s + k + 1) = (LONG)((at + (DWORD)move) - ((DWORD)(DWORD_PTR)s + k + 5)); k += 5;
  FlushInstructionCache(GetCurrentProcess(), s, 64);
  BYTE nb[8]; memcpy(nb, want, 8);
  nb[0] = 0xE9; *(LONG*)(nb + 1) = (LONG)((DWORD)(DWORD_PTR)s - (at + 5));
  DWORD old;
  if (!VirtualProtect((void*)(DWORD_PTR)at, 8, PAGE_EXECUTE_READWRITE, &old)) { VirtualFree(s, 0, MEM_RELEASE); return -1; }
  LONGLONG o, n; memcpy(&o, want, 8); memcpy(&n, nb, 8);
  const LONGLONG was = InterlockedCompareExchange64((volatile LONGLONG*)(DWORD_PTR)at, n, o);
  VirtualProtect((void*)(DWORD_PTR)at, 8, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)at, 8);
  if (was != o) { VirtualFree(s, 0, MEM_RELEASE); return 0; }
  return 1;
}
// a path's points (and its sub-path chain): true when one lies in the window
static bool GsPathIn(DWORD p, const Win& win) {
  for (int sub = 0; p && sub < 64; p = RD(p + 0x17C), sub++) {
    const DWORD nb = RD(p + 0x98), ne = RD(p + 0x9C);
    if (ne >= nb && (ne - nb) % 0x30 == 0 && (ne - nb) / 0x30 <= 100000)
      for (DWORD x = nb; x < ne; x += 0x30) if (In(win, RF(x), RF(x + 8))) return true;
    const DWORD ty = RD(p + 0xB0);
    if ((ty == kUhPortalPath || ty == kGsPortalNext) && In(win, RF(p + 0xC0), RF(p + 0xC8))) return true;
    if (*(const BYTE*)(DWORD_PTR)(p + 0x144) && (In(win, RF(p + 0x110), RF(p + 0x118)) || In(win, RF(p + 0x130), RF(p + 0x138)))) return true;
    int ic = 0;
    for (DWORD m = RD(p + 0x170); m && m != p + 0x170 && ic < 10000; m = RD(m), ic++) {
      const DWORD ip = RD(m + 8);
      if (ip && In(win, RF(ip + 0x10), RF(ip + 0x18))) return true;
    }
  }
  return false;
}
static DWORD GsSetSum(const GsSet& s, int* n) {   // order-free content hash, lock held
  DWORD h = 0; int c = 0;
  for (int i = 0; i < s.cap; i++) if (s.t[i] > 1) { const DWORD m = s.t[i] * 2654435761u; h += m ^ (m >> 15); c++; }
  *n = c; return h;
}
// in UhRoutes, route manager lock held, after the registered routes: < 0 refused (g_uhWhy)
static int GsHeldGate(const Win& win, float dx, float dz, int oneWay, UhSeen& cs, UhSeen& ps, UhSeen& is) {
  AcquireSRWLockExclusive(&g_gsRoutes.lk);   // GsRouteGone reads the plan under the same lock
  free(g_gsHeldPlan); g_gsHeldPlan = NULL; g_gsHeldPlanN = 0; g_gsHeldSetN = 0; g_gsHeldSum = 0; InterlockedExchange(&g_gsHeldDead, 0);
  ReleaseSRWLockExclusive(&g_gsRoutes.lk);
  int rc = 0;
  if (g_gsHeldRoutes) {
    AcquireSRWLockShared(&g_gsRoutes.lk);
    if (!g_gsRoutesComplete || g_gsRoutes.fail) { if (oneWay) { g_uhWhy = "uh7-held-registry"; rc = -1; } }
    else {
      g_gsHeldSum = GsSetSum(g_gsRoutes, &g_gsHeldSetN);
      DWORD* plan = (DWORD*)malloc((size_t)(g_gsRoutes.n + 1) * 4); int np = 0;
      if (!plan) { g_uhWhy = "uh-memory"; rc = -1; }
      for (int i = 0; plan && i < g_gsRoutes.cap && rc >= 0; i++) {
        const DWORD r = g_gsRoutes.t[i];
        if (r <= 1 || RD(r) != kUhRouteVt) continue;
        rc = UhRoute1(r, win, dx, dz, oneWay, cs, ps, is);
        plan[np++] = r; g_gsHeldN++;
      }
      if (plan) { qsort(plan, (size_t)np, 4, GsCmp); g_gsHeldPlan = plan; g_gsHeldPlanN = np; }
    }
    ReleaseSRWLockShared(&g_gsRoutes.lk);
  }
  if (rc >= 0 && g_gsHeldPaths && oneWay) {
    DWORD* seen = ps.n ? (DWORD*)malloc((size_t)ps.n * 4) : NULL;
    if (ps.n && !seen) { g_uhWhy = "uh-memory"; return -1; }
    if (seen) { memcpy(seen, ps.p, (size_t)ps.n * 4); qsort(seen, (size_t)ps.n, 4, GsCmp); }
    AcquireSRWLockShared(&g_gsPaths.lk);
    if (!g_gsPathsComplete || g_gsPaths.fail) { g_uhWhy = "uh7-held-path-registry"; rc = -1; }
    for (int i = 0; rc >= 0 && i < g_gsPaths.cap; i++) {
      const DWORD p = g_gsPaths.t[i];
      if (p <= 1 || RD(p) != kGsPathVt) continue;   // still in its ctor, or past its dtor's vtable write
      if (seen && bsearch(&p, seen, (size_t)ps.n, 4, GsCmp)) continue;
      if (GsPathIn(p, win)) { g_gsHeldPathRefused++; g_uhWhy = "uh7-held-path"; rc = -1; }
    }
    ReleaseSRWLockShared(&g_gsPaths.lk);
    free(seen);
  }
  return rc;
}
// at the write: no planned held route destroyed and the registry as at the gate
static bool GsHeldSame() {
  if (!g_gsHeldRoutes || !g_gsRoutesComplete) return true;
  AcquireSRWLockShared(&g_gsRoutes.lk);
  int n = 0; const DWORD h = GsSetSum(g_gsRoutes, &n);
  ReleaseSRWLockShared(&g_gsRoutes.lk);
  return !g_gsHeldDead && n == g_gsHeldSetN && h == g_gsHeldSum;
}

// ---- LooseCheck (G-613): shape signature of the planned count-0 footprints (registry lock held) ----
static DWORD g_gsLooseSig;
static DWORD GsLooseSig() {
  DWORD h = 2166136261u;
#define GS_MIX(v) (h = (h ^ (DWORD)(v)) * 16777619u)
  for (int i = 0; i < g_uhFpPlanN; i++) {
    const DWORD fp = g_uhFpPlan[i], cache = RD(fp + 0x38);
    GS_MIX(fp); GS_MIX(RD(fp)); GS_MIX((RD(fp + 0x34) >> 26) & 0x1F); GS_MIX(cache);
    DWORD lv = g_fpLevels ? g_fpLevels(fp) : 1; if (lv > 64) lv = 64;
    GS_MIX(lv);
    if (!cache) continue;
    for (DWORD l = 0; l < lv; l++) {
      const DWORD lc = cache + 0x24 * l, pb = RD(lc), pe = RD(lc + 4);
      GS_MIX(*(const BYTE*)(DWORD_PTR)(lc + 0x20)); GS_MIX(pb); GS_MIX(pe);
      if (pe < pb || (pe - pb) % 16 || (pe - pb) / 16 > 100000) continue;
      for (DWORD r = pb; r < pe; r += 16) { GS_MIX(RD(r)); GS_MIX(RD(r + 4)); }
    }
  }
#undef GS_MIX
  return h;
}
static void GsLooseRecord() { g_gsLooseSig = g_gsLoose ? GsLooseSig() : 0; }
static bool GsLooseSame() {
  if (!g_gsLoose) return true;
  const bool same = GsLooseSig() == g_gsLooseSig;
  if (!same) g_gsLooseMoved++;
  return same;
}

// ---- boot: switches, sites per part, hooks before the first world load ----
static void GsCounters(const char* when) {
  if (g_gsReaders || g_gsPhysDirect || g_gsQuiet || g_gsHeldRoutes || g_gsHeldPaths || g_gsLoose)
    Log("Gap sweep counters at %s: R-9 refused %ld, direct physics ops %ld, check misses %ld; quiet restarts %ld; held routes planned %ld (registry %d), held paths refused %ld (registry %d); loose caches moved %ld",
        when, g_gsR9Refused, g_gsR9Direct, g_gsR9Bad, g_gsQuietN, g_gsHeldN, g_gsRoutes.n, g_gsHeldPathRefused, g_gsPaths.n, g_gsLooseMoved);
}
extern "C" bool AtlasGateRebaseGaps() {
  AtlasGate g; AtlasGateBegin(&g, "rebase gap sweep", 0);
  for (const GsSite& s : kGsSites) AtlasGateShape(&g, s.a, 0, s.b, s.n, s.what);
  return AtlasGateEnd(&g);
}
static void GsBoot(const wchar_t* ini, bool (*readable)(DWORD, SIZE_T)) {
  static const wchar_t* const kKeys[GS_N] = { L"StripReaders", L"StripPhysDirect", L"FxRestartQuiet", L"HeldRoutes", L"HeldPaths", L"PathTypes", L"LooseCheck" };
  int* const sw[GS_N] = { &g_gsReaders, &g_gsPhysDirect, &g_gsQuiet, &g_gsHeldRoutes, &g_gsHeldPaths, &g_gsPathTypes, &g_gsLoose };
  int ok[GS_N] = {}, all[GS_N] = {}; const char* first[GS_N] = {};
  for (int k = 0; k < GS_N; k++) *sw[k] = (int)GetPrivateProfileIntW(L"Rebase", kKeys[k], 0, ini) == 1;
  if (AtlasEdition() == kAtlasEdEa169) {   // the gap sweep stands down whole on EA when one of its sites differs
    if (!AtlasGateRebaseGaps()) for (int k = 0; k < GS_N; k++) *sw[k] = 0;
    else if (AtlasShapeLive(0x008CEABC, 0, kGsQuietOld, 5, g_gsQuietOldEa)) { g_gsQuietOldB = g_gsQuietOldEa; g_gsQuietSite = ATLAS_A(0x008CEABC); }
  }
  for (const GsSite& s : kGsSites) {
    all[s.part]++;
    if (readable(ATLAS_A(s.a), s.n) && !AtlasShapeCmp(s.a, 0, s.b, s.n)) ok[s.part]++; else if (!first[s.part]) first[s.part] = s.what;
  }
  for (int k = 0; k < GS_N; k++) if (*sw[k] && ok[k] != all[k]) { Log("Gap sweep: %ls off, sites %d/%d, first mismatch: %s", kKeys[k], ok[k], all[k], first[k]); *sw[k] = 0; }
  const bool early = g_loadHookOn && g_loadResets == 0;
  if (g_gsHeldRoutes) {
    const int a = early ? GsHook(0x0074E410, kGsSites[12].b, 8, 5, GsOnUnregister) : 0;
    const int b = a == 1 ? GsHook(0x0075D640, kGsSites[13].b, 8, 6, GsOnRouteDtor) : 0;
    g_gsRoutesComplete = a == 1 && b == 1;
    // shortcut: a hook left in after a later one fails only inserts into a registry nobody reads; unhook if that ever matters
    if (!g_gsRoutesComplete) { Log("Gap sweep: HeldRoutes off: hooks %d %d (before the first world load: %d)", a, b, early ? 1 : 0); g_gsHeldRoutes = 0; }
  }
  if (g_gsHeldPaths) {
    const int a = early ? GsHook(0x008204B0, kGsSites[15].b, 8, 6, GsOnPathCtor) : 0;
    const int b = a == 1 ? GsHook(0x0081FA20, kGsSites[16].b, 8, 6, GsOnPathCtor) : 0;
    const int c = b == 1 ? GsHook(0x0081FF60, kGsSites[17].b, 12, 10, GsOnPathDtor) : 0;
    g_gsPathsComplete = a == 1 && b == 1 && c == 1;
    if (!g_gsPathsComplete) { Log("Gap sweep: HeldPaths off: hooks %d %d %d (before the first world load: %d)", a, b, c, early ? 1 : 0); g_gsHeldPaths = 0; }
  }
  if (g_gsPhysDirect) { g_r9ShapeAdd = GsShapeAddDirect; g_r9ShapeRemove = GsShapeRemoveDirect; }
  if ((g_gsReaders || g_gsPhysDirect) && !g_stripBuild) Log("Gap sweep: StripReaders / StripPhysDirect act only with StripBuild=1");
  if (g_gsQuiet && !g_uhFx) Log("Gap sweep: FxRestartQuiet acts only with Effects=1");
  if ((g_gsHeldRoutes || g_gsHeldPaths || g_gsPathTypes) && !g_uhRoute) Log("Gap sweep: HeldRoutes / HeldPaths / PathTypes act only with RoutePaths=1");
  if (g_gsLoose && !g_uhLoose) Log("Gap sweep: LooseCheck acts only with LooseFootprints=1");
  int tOk = 0; for (int k = 0; k < GS_N; k++) tOk += ok[k];
  Log("Gap sweep: StripReaders=%d StripPhysDirect=%d FxRestartQuiet=%d HeldRoutes=%d HeldPaths=%d PathTypes=%d LooseCheck=%d, sites %d/%d",
      g_gsReaders, g_gsPhysDirect, g_gsQuiet, g_gsHeldRoutes, g_gsHeldPaths, g_gsPathTypes, g_gsLoose, tOk, (int)(sizeof kGsSites / sizeof kGsSites[0]));
}
