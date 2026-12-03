// Loader A: our own page-in path for region lots, build A of docs/023 §9 (§9.7, park mechanism §9.8.2).
// Included by pagedlots.cpp (it uses that file's page checks, package calls and log); not a translation unit.
//
// Switch: [PagedLots] LoaderA=0 (default off), BudgetMs=3. Needs Probe=1 (the internal calls are registered with the
// probe's) and Steam 1.67 (the probe's gate). Off: `loadA` takes EA's path, which is the probe's `in`.
//
// Dispatch (§9.4): the script half sends only the paged lot here (main-world lots keep EA's load; a lot without a
// page has nothing to page in). Native side: loader A when the switch is on, the code shape checks passed at start
// and the host's pending list reads sane; otherwise, and on any guard failure before the lot load call, EA's path
// (`In` mode 0, lot vtable +0x24 = 0xC70320 in one piece, init on the next tick). After the call there is no way
// back, only forward: a guard failure then releases every parked proxy at once.
//
// Stages, one per script tick at most (the safe yield points of §3.1: between lots, and between the call and the
// next tick):
//   W1   worker thread: page file read, length, CRC-32, DBPF index, header (the probe's LastPage, unchanged)
//   call sim thread: package open, resource table, lot vtable +0x24, names (In mode 1); the new pending nodes of the
//        script host whose id is an object the call put in the lot (the lot was empty: drop left 0) are parked right
//        after the call, before the next tick can see them. A node of any other id (the second append path 0xD7F6F0,
//        host methods 0xD80B80 / 0xD80BA0) is left to EA and counted
//   rel  sim thread: N parked nodes per tick back to state 0, in bind order; EA's 0xD80BC0 moves them to the init
//        map and 0xD7FE80 runs ScriptProxy.PostLoad in the same simulate pass (0xD81CF5, then 0xD81D14). N follows
//        the measured tick excess against BudgetMs
//   pub  sim thread: when no released node is still at state 0, the scene add (0xAC1130) under lot+0xD0
// Until pub the lot keeps its imposter: no scene add, lot+0xBA held at its value from the begin, and if the lot is
// made active (lot+0xC1) or a save is being written, every parked node is released at once (§3.3 rules 3 and 4).
// The script half adds, checked before every step: a household, selected or unknown-scope Sim within FarM of the lot
// or referring to it, or the lot becoming the active or pending active lot (LoadAHurry); and it releases everything when a
// save starts (OptionsModel.SaveGameInProgress each tick, and synchronously from LoadSaveManager.ObjectGroupSaving
// inside the save), so a save meets EA's own state 0, not a parked node.
//
// Park (§9.8.2, verified with capstone on Steam 1.67): host object H = [0x11EE514] (0xD7F360 stores it, the
// interface is H+8). Pending list: sentinel H+0xBD8 (next) / H+0xBDC (prev), node 0x30 bytes, +0 next, +4 prev
// (append 0xD78130), +0x18 id, +0x20 state. 0xD80BC0 tests the state at 0xD80C26: 0 -> 1 and into the init map
// (0xD80C60), 1 / 2 / 3 at 0xD80F3D / 0xD810F1 / 0xD811EB; any other value jumps to the next node (0xD811EE ->
// 0xD80C7A). Parked = state 4. No code patch, no detour; the shape of every one of these sites is checked at start.
//
// Household Sims: household lots are never paged (the probe's refusal list), so they never reach this file; the
// script half refuses a loadA when the active household is unknown. [Experimental] HouseholdToo has no effect.

static int g_loaderA, g_budgetMs = 3, g_laVerbose;
static const int kLaVersion = 4;              // read back by the start line
extern const int g_verLoadA = kLaVersion;     // atlas.cpp start line

// Logging (docs/023 §9.10 "Log lines"): one line per stage change, decision, refusal, fallback or fault, as
// "atlas:loadA <code> lot=0x<id> <text>". Each code prints its first kLaRepeat lines per session, then is counted
// (the summary and status lines print the suppressed count). Per-tick detail only with [PagedLots] Verbose=1.
static const int kLaRepeat = 5, kLaRepeatVerbose = 2000;
static u64 la_lotId();
static struct { const char* code; int n; } g_laCodes[32];
static int g_laSuppressed;
static void LaLog(const char* code, const char* fmt, ...) {
  int i = 0, cap = strncmp(code, "trace-", 6) ? kLaRepeat : kLaRepeatVerbose;
  for (; i < 32 && g_laCodes[i].code; i++) if (!strcmp(g_laCodes[i].code, code)) break;
  if (i < 32) { if (!g_laCodes[i].code) g_laCodes[i].code = code; if (++g_laCodes[i].n > cap) { g_laSuppressed++; return; } }
  char m[600]; va_list a; va_start(a, fmt); _vsnprintf(m, sizeof m, fmt, a); va_end(a); m[sizeof m - 1] = 0;
  Log("atlas:loadA %s lot=0x%016I64X %s", code, la_lotId(), m);
}
// session counters (status line): runs, paths, refusals, hurries, faults, worst init excess
static struct { int runs, pathA, pathEA, refused, hurries, faults, stuck; double worstExcess, worstTotal; } lac;
static bool g_laShape;                       // code shape checks passed at start
static const DWORD kListNext = 0xBD8, kListPrev = 0xBDC, kNodeIdLo = 0x18, kNodeIdHi = 0x1C, kNodeState = 0x20;
static const DWORD kParked = 4;
static const int kMaxNodes = 65536, kMaxWalk = 1 << 20, kMaxPerTick = 256, kMaxWaitTicks = 600;

struct LaNode { DWORD node, idLo, idHi; BYTE released, done, present; };

static struct {
  int state;                 // 0 idle, 1 W1 on the worker, 2 ready for the call, 3 releasing, 4 last inits, 5 done
  int path;                  // of the last loadA: 0 none, 1 EA's, 2 loader A
  HANDLE worker; volatile LONG w1Done; const char* w1Why;
  PageHeader h; wchar_t page[MAX_PATH];
  u64 guid; char world[128];
  DWORD host, lot, oldTail;
  double w1Ms, waitMs, callMs, parkMs, sceneMs, excessMs, maxExcessMs, baseTick, lastStep, begun;
  LaNode* nodes; DWORD* byAddr; int count, next, released, perTick, maxPerTick, every, stepNo, ticks, waitTicks, lost, unparked, foreign;
  BYTE dirty, eaDirty; int dirtyFixes; bool hurry, releasedLast;
  bool saving;                               // a save is in the LoadSaveManager prefix: no new park, no call
  DWORD foreignIdLo, foreignIdHi;            // the first node left to EA (logged)
} la;
static u64 la_lotId() { return la.h.lotId; }

// ---- the host's pending list (H = the host object; the self-check passes a fake one) ----

// Every node of the list into out (when out is not NULL); -1 when the list does not read as a sane ring.
static int ListWalk(DWORD H, DWORD* out, int cap) {
  DWORD s = H + kListNext;
  if (!Readable(s, 8)) return -1;
  int n = 0;
  for (DWORD p = RD(s); p != s; p = RD(p)) {
    if (!p || !Readable(p, 0x30) || n >= kMaxWalk) return -1;
    if (out) { if (n >= cap) return -1; out[n] = p; }
    n++;
  }
  return n;
}

static int CmpDw(const void* a, const void* b) { DWORD x = *(const DWORD*)a, y = *(const DWORD*)b; return x < y ? -1 : x > y; }
static int FindParked(DWORD node) {          // index in la.nodes, or -1 (la.byAddr is sorted node, index pairs)
  int lo = 0, hi = la.count - 1;
  while (lo <= hi) { int m = (lo + hi) / 2; DWORD v = la.byAddr[m * 2]; if (v == node) return (int)la.byAddr[m * 2 + 1]; if (v < node) lo = m + 1; else hi = m - 1; }
  return -1;
}

static int CmpU64(const void* a, const void* b) { u64 x = *(const u64*)a, y = *(const u64*)b; return x < y ? -1 : x > y; }
static bool HasId(const u64* ids, int n, u64 id) {
  int lo = 0, hi = n - 1;
  while (lo <= hi) { int m = (lo + hi) / 2; if (ids[m] == id) return true; if (ids[m] < id) lo = m + 1; else hi = m - 1; }
  return false;
}

// Parks every node appended after oldTail that is at state 0 and whose id is in ids (sorted): the objects of this
// page. A state-0 node of another id is left to EA and counted in la.foreign. Returns the count parked; -1 when
// oldTail is no longer in the list or the list is not sane (then nothing is parked and EA inits the lot on the next
// tick as it always does).
static int ParkNew(DWORD H, DWORD oldTail, const u64* ids, int nIds) {
  DWORD s = H + kListNext, start;
  if (ListWalk(H, NULL, 0) < 0) return -1;
  if (oldTail == s) start = RD(s);
  else {
    bool found = false;
    for (DWORD p = RD(s); p != s; p = RD(p)) if (p == oldTail) { found = true; break; }
    if (!found) return -1;
    start = RD(oldTail);
  }
  int n = 0;
  la.foreign = 0;
  for (DWORD p = start; p != s; p = RD(p)) {
    if (RD(p + kNodeState) != 0) continue;
    if (HasId(ids, nIds, RD(p + kNodeIdLo) | (u64)RD(p + kNodeIdHi) << 32)) n++; else if (!la.foreign++) { la.foreignIdLo = RD(p + kNodeIdLo); la.foreignIdHi = RD(p + kNodeIdHi); }
  }
  free(la.nodes); free(la.byAddr); la.nodes = NULL; la.byAddr = NULL; la.count = la.next = 0;
  if (!n) return 0;
  if (n > kMaxNodes) return -1;
  la.nodes = (LaNode*)calloc((size_t)n, sizeof(LaNode)); la.byAddr = (DWORD*)malloc((size_t)n * 8);
  if (!la.nodes || !la.byAddr) { free(la.nodes); free(la.byAddr); la.nodes = NULL; la.byAddr = NULL; return -1; }
  for (DWORD p = start; p != s; p = RD(p)) {
    if (RD(p + kNodeState) != 0) continue;   // not a fresh bind: EA's own handling
    if (!HasId(ids, nIds, RD(p + kNodeIdLo) | (u64)RD(p + kNodeIdHi) << 32)) continue; // not this page's: EA's
    LaNode& e = la.nodes[la.count];
    e.node = p; e.idLo = RD(p + kNodeIdLo); e.idHi = RD(p + kNodeIdHi);
    la.byAddr[la.count * 2] = p; la.byAddr[la.count * 2 + 1] = (DWORD)la.count;
    RD(p + kNodeState) = kParked;
    la.count++;
  }
  qsort(la.byAddr, (size_t)la.count, 8, CmpDw);
  return la.count;
}

// Marks which parked nodes are still in the list with their own id. false = the list is not sane.
static bool Present(DWORD H) {
  for (int i = 0; i < la.count; i++) la.nodes[i].present = 0;
  DWORD s = H + kListNext;
  if (ListWalk(H, NULL, 0) < 0) return false;
  for (DWORD p = RD(s); p != s; p = RD(p)) {
    int i = FindParked(p);
    if (i >= 0 && RD(p + kNodeIdLo) == la.nodes[i].idLo && RD(p + kNodeIdHi) == la.nodes[i].idHi) la.nodes[i].present = 1;
  }
  return true;
}

// Releases up to n parked nodes in bind order (state 4 -> 0). A node no longer in the list is counted lost and not
// written. Returns the number released.
static int Release(DWORD H, int n) {
  if (!Present(H)) { la.lost += la.count - la.next; la.next = la.count; return 0; }
  int r = 0;
  for (; la.next < la.count && r < n; la.next++) {
    LaNode& e = la.nodes[la.next];
    if (!e.present || RD(e.node + kNodeState) != kParked) { la.lost++; e.done = 1; continue; }
    RD(e.node + kNodeState) = 0; e.released = 1; la.released++; r++;
  }
  return r;
}

// Released nodes EA has not moved on yet (still at state 0). A released node at another state, or gone from the
// list, has been through 0xD80BC0 and so through 0xD7FE80 of the same pass.
static int Pending(DWORD H) {
  if (!Present(H)) return 0;
  int n = 0;
  for (int i = 0; i < la.next; i++) {
    LaNode& e = la.nodes[i];
    if (!e.released || e.done) continue;
    if (e.present && RD(e.node + kNodeState) == 0) n++; else e.done = 1;
  }
  return n;
}

// Next batch size from the last tick's excess over the base tick (ms): halve over budget, grow under half of it.
static int NextPerTick(int n, double excess, int budget) {
  if (excess > budget) return n > 1 ? n / 2 : 1;
  if (excess < budget / 4.0) return n * 2 < kMaxPerTick ? n * 2 : kMaxPerTick;
  if (excess < budget / 2.0) return n < kMaxPerTick ? n + 1 : kMaxPerTick;
  return n;
}

// ---- hooks called by In() in mode 1 ----

static bool LoaderAPage(PageHeader* h, wchar_t* page, double* ms) {
  if (la.state != 2 || la.w1Why) return false;
  *h = la.h; wcscpy(page, la.page); *ms = la.w1Ms;
  return true;
}
static void LoaderABefore() { la.oldTail = RD(la.host + kListPrev); }
// The ids the call put in the lot's object vector (the lot was empty before: drop checked 0 left).
static int LotIds(DWORD lot, u64** out) {
  *out = NULL;
  DWORD b = 0;
  int n = LotObjects(lot, &b);
  if (n <= 0) return n;
  u64* ids = (u64*)malloc((size_t)n * sizeof(u64));
  if (!ids) return -1;
  int k = 0;
  for (int i = 0; i < n; i++) { DWORD o = RD(b + (DWORD)i * 4); if (o && Readable(o, 0x10)) ids[k++] = RD(o + 8) | (u64)RD(o + 0xC) << 32; }
  qsort(ids, (size_t)k, sizeof(u64), CmpU64);
  *out = ids;
  return k;
}
static void LoaderAAfter(DWORD lot) {
  if (la.saving) { la.unparked = 1; LaLog("no-park", "a save is draining; EA inits the lot on the next tick"); return; }
  double t = Now();
  u64* ids = NULL;
  int nIds = LotIds(lot, &ids);
  int n = nIds > 0 ? ParkNew(la.host, la.oldTail, ids, nIds) : -1;
  free(ids);
  la.parkMs = Now() - t;
  if (la.foreign) LaLog("foreign", "%d new pending nodes are not objects of this page, left to EA; first node id 0x%08X%08X", la.foreign, la.foreignIdHi, la.foreignIdLo);
  if (n < 0) { la.unparked = 1; LaLog("no-park", "the list tail moved or the list is not sane (lot ids %d); EA inits the lot on the next tick", nIds); }
}

// ---- stages ----

static DWORD WINAPI W1(LPVOID) {
  double t = Now();
  la.w1Why = g_bornReq ? (BornPage(&la.h, la.page) ? NULL : "born source not usable") // born: world file size and time
                      : LastPage(&la.h, la.page); // read, length, CRC, index, header: the probe's checks
  la.w1Ms = Now() - t;
  InterlockedExchange(&la.w1Done, 1);
  return 0;
}

static void ReleaseAll(const char* why) {
  if (la.next >= la.count) return;             // also before state 3: a fault after the park leaves state 2
  int r = 0;
  __try { r = Release(la.host, la.count); }
  __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { lac.faults++; LaLog("fault", "in step 'release all (%s)' at node %d of %d", why, la.next, la.count); }
  LaLog("release-all", "%s: %d parked nodes released at once (%d lost)", why, r, la.lost);
}

// From the script half: a household, selected or unknown Sim near the lot or referring to it, or the lot about to
// be active. Releases every parked node now; the stages go on (inits, then publish).
static int LoadAHurry(const char* why) {
  if (la.state < 2 || la.hurry) return 0;
  la.hurry = true; lac.hurries++;
  char m[200]; _snprintf(m, sizeof m, "hurry (%s)", why); m[sizeof m - 1] = 0;
  ReleaseAll(m);
  return 1;
}

// The worker handle is closed only once the worker has ended; a worker still running blocks the next begin.
static bool WorkerGone() {
  if (!la.worker) return true;
  if (WaitForSingleObject(la.worker, 0) == WAIT_TIMEOUT) return false;
  CloseHandle(la.worker); la.worker = NULL;
  return true;
}

static void Finish(int path) {
  la.path = path; la.state = 0;
  if (la.worker && WaitForSingleObject(la.worker, 5000) == WAIT_TIMEOUT) LaLog("worker-busy", "W1 worker still running; its handle stays open and the next loadA is refused until it ends");
  if (path == 2) lac.pathA++; else if (path == 1) lac.pathEA++;
  WorkerGone();
  free(la.nodes); free(la.byAddr); la.nodes = NULL; la.byAddr = NULL; la.count = la.next = 0;
}

static int EaPath(const char* why) {
  LaLog("dispatch-ea", "EA's path (%s)", why);
  la.state = 0;
  int r = In(la.guid, la.world, 0);
  Finish(1);
  return r;
}

// 1 = loader A in flight (call LoadAStep each tick); anything else is the final code (EA's path ran, or refused).
static int LoadABegin(u64 guid, const char* world, int tickBaseUs, int maxPerTick) {
  if (la.state) return -1;
  lac.runs++;
  if (!WorkerGone()) { lac.refused++; LaLog("refused", "the W1 worker of the last loadA is still running"); return -1; }
  la.guid = guid; strncpy(la.world, world, sizeof la.world - 1); la.world[sizeof la.world - 1] = 0;
  la.path = 0;
  if (!g_loaderA) return EaPath("LoaderA=0");
  if (!g_laShape) return EaPath("code shape check failed at start");
  const char* busy = Busy(); if (busy) { lac.refused++; LaLog("refused", "%s", busy); return -2; }
  if (!Root()) { lac.refused++; LaLog("refused", "page root not available"); return -3; }
  la.host = RD(kScriptHostPP);
  if (!la.host || ListWalk(la.host, NULL, 0) < 0) return EaPath("script host pending list not sane");
  la.w1Done = 0; la.w1Why = NULL; la.w1Ms = la.waitMs = la.callMs = la.parkMs = la.sceneMs = la.excessMs = la.maxExcessMs = 0;
  la.released = la.ticks = la.waitTicks = la.lost = la.unparked = la.foreign = la.dirtyFixes = 0; la.foreignIdLo = la.foreignIdHi = 0; la.hurry = la.releasedLast = false;
  int cap = maxPerTick & 0xFF; la.every = (maxPerTick >> 8) & 0xFF; la.stepNo = 0; // harness pace: cap | every << 8
  la.eaDirty = 0; la.maxPerTick = cap > 0 && cap < kMaxPerTick ? cap : kMaxPerTick;
  la.perTick = la.maxPerTick < 4 ? la.maxPerTick : 4; la.count = la.next = 0; la.baseTick = tickBaseUs / 1000.0; la.lot = 0;
  la.begun = la.lastStep = Now();
  la.state = 1;
  la.worker = CreateThread(NULL, 0, W1, NULL, 0, NULL);
  if (!la.worker) return EaPath("worker thread not started");
  LaLog("dispatch-a", "loader A, W1 on a worker, budget %d ms, base tick %.2f ms, at most %d per tick%s", g_budgetMs, la.baseTick, la.maxPerTick, la.every > 1 ? " (harness pace: one batch every few ticks)" : "");
  return 1;
}

// One stage per call; the script half calls it once per tick. 1 = call again next tick.
static int LoadAStep() {
  if (!la.state) return -1;
  double now = Now(), tick = now - la.lastStep;
  la.lastStep = now;
  if (la.state == 1) {
    if (!la.w1Done) return 1;
    la.waitMs = now - la.begun;
    if (la.w1Why) { LaLog("w1-refused", "page check: %s", la.w1Why); return EaPath("W1 refused the page"); }
    LaLog("w1-ok", "page %u bytes crc 0x%08X, %u objects, gen %u, w1 %.2f ms on the worker, waited %.2f ms", la.h.pkgLength, la.h.pkgCrc, la.h.objectCount, la.h.generation, la.w1Ms, la.waitMs);
    la.state = 2;
    return 1;                                // the call goes on the next tick: a stage per tick
  }
  if (la.state == 2) {
    if (la.saving) return 1;                 // the call waits for the save (LoadASaveDrain)
    const char* busy = Busy(); if (busy) { Finish(0); lac.refused++; LaLog("refused", "%s (before the call)", busy); return -2; }
    if (ListWalk(la.host, NULL, 0) < 0) return EaPath("pending list not sane before the call");
    la.lot = FindLot(la.h.lotId);
    if (la.lot) la.dirty = RB(la.lot + 0xBA);
    double t = Now();
    int r = In(la.guid, la.world, 1);
    la.callMs = Now() - t;
    la.state = 3;
    if (r != 0) { ReleaseAll("the lot load did not give the page"); Finish(r > -20 ? 0 : 2); return r; } // > -20: refused before EA's call

    la.lot = FindLot(la.h.lotId);
    LaLog("call", "call %.2f ms, %d bound proxies parked in %.2f ms, %d other new nodes left to EA", la.callMs, la.count, la.parkMs, la.foreign);
    return 1;
  }
  // states 3 and 4: the lot keeps its imposter until the last init
  if (la.lot && RB(la.lot + 0xBA) != la.dirty) { la.eaDirty |= RB(la.lot + 0xBA); RB(la.lot + 0xBA) = la.dirty; la.dirtyFixes++; }
  if (!la.hurry && ((la.lot && RB(la.lot + 0xC1)) || Busy())) { la.hurry = true; ReleaseAll(la.lot && RB(la.lot + 0xC1) ? "the lot was made active" : "a save or world change began"); }
  else if (la.hurry && la.next < la.count) ReleaseAll("hurry asked before the park"); // a hurry from the script half at state 2
  if (la.releasedLast) {                     // the batch of the last step ran its PostLoad in the tick just ended
    double ex = tick - la.baseTick; if (ex < 0) ex = 0;
    la.excessMs += ex; if (ex > la.maxExcessMs) la.maxExcessMs = ex;
    la.perTick = NextPerTick(la.perTick, ex, g_budgetMs);
  }
  la.releasedLast = false;
  if (la.perTick > la.maxPerTick) la.perTick = la.maxPerTick;
  if (la.state == 3) {
    if (la.next < la.count && (la.every <= 1 || la.stepNo++ % la.every == 0)) {
      int r = Release(la.host, la.perTick);
      la.releasedLast = r > 0; la.ticks++;
      if (g_laVerbose) LaLog("trace-batch", "tick %.2f ms, released %d, next %d of %d, per tick %d", tick, r, la.next, la.count, la.perTick);
    }
    if (la.next >= la.count) { la.state = 4; LaLog("released", "all %d parked nodes back to EA in %d ticks, waiting for their inits", la.count, la.ticks); }
    return 1;
  }
  int pending = Pending(la.host);
  if (pending && ++la.waitTicks < kMaxWaitTicks) return 1;
  if (pending) { lac.stuck++; LaLog("stuck", "%d released nodes still at state 0 after %d ticks; finishing anyway", pending, la.waitTicks); }
  if (la.lot) {                              // the lot is whole now: what EA marked while we held the byte counts
    BYTE held = RB(la.lot + 0xBA), put = (BYTE)(held | la.eaDirty);
    RB(la.lot + 0xBA) = put;
    LaLog("imposter", "lot+0xBA held %d, EA left %d, published %d", held, la.eaDirty, put);
  }
  if (la.lot) {                              // publish: the scene half of Lot_LoadObjectLayer, as the probe's `in`
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)(DWORD_PTR)(la.lot + 0xD0);
    double t = Now();
    g_step = "loadA scene add (0xAC1130)";
    EnterCriticalSection(cs);
    __try { T2(aLotToScene, la.lot, 1, RB(la.lot + 0xC1) == 0); } __finally { LeaveCriticalSection(cs); }
    la.sceneMs = Now() - t;
  }
  double total = Now() - la.begun;
  if (la.maxExcessMs > lac.worstExcess) lac.worstExcess = la.maxExcessMs;
  if (total > lac.worstTotal) lac.worstTotal = total;
  // the summary of the operation; timer names as the P1 probe's "p1 time in" (w1, wait, call, park, scene)
  LaLog("summary", "w1 %.2f (worker) wait %.2f call %.2f park %.2f ms (%d nodes%s), release %d ticks, last batch %d, init excess %.2f ms (largest tick %.2f, budget %d), scene %.2f ms, lost %d, other %d, imposter byte put back %d times, total %.2f ms, lines suppressed %d",
      la.w1Ms, la.waitMs, la.callMs, la.parkMs, la.count, la.unparked ? ", not parked" : "", la.ticks, la.perTick, la.excessMs, la.maxExcessMs, g_budgetMs, la.sceneMs, la.lost, la.foreign, la.dirtyFixes, total, g_laSuppressed);
  Finish(2);
  return pending ? -31 : 0;
}

static void SrDrop(); // streamreader.inl: stream bytes the script half did not take
static int LoadAAbort() {
  int was = la.state;
  SrDrop();
  if (was) ReleaseAll("abort");
  if (was) { Finish(la.path); LaLog("abort", "aborted at state %d", was); }
  return was;
}

static int LoadAStatus() {
  int pending = 0;
  if (la.state >= 3) { __try { pending = Pending(la.host); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { pending = -1; } }
  // status is asked for, so it is never rate-limited
  Log("atlas:loadA status lot=0x%016I64X LoaderA=%d shape %s, state %d, last path %s, parked %d, released %d, pending %d, lost %d, other %d, per tick %d, budget %d ms; session: runs %d, path A %d, path EA %d, refused %d, hurry %d, faults %d, stuck %d, worst init excess %.2f ms, worst total %.2f ms, lines suppressed %d",
      la.h.lotId, g_loaderA, g_laShape ? "ok" : "FAIL", la.state, la.path == 2 ? "A" : la.path == 1 ? "EA" : "none", la.count, la.released, pending, la.lost, la.foreign, la.perTick, g_budgetMs,
      lac.runs, lac.pathA, lac.pathEA, lac.refused, lac.hurries, lac.faults, lac.stuck, lac.worstExcess, lac.worstTotal, g_laSuppressed);
  return la.state;
}

// ---- start: switch and code shape (Steam 1.67 bytes read with capstone, docs/023 §9.8.2) ----

static int HexBytes(const char* hex, BYTE* out, int cap) { int n = 0; for (; *hex && n < cap; hex += 3) { out[n++] = (BYTE)strtoul(hex, NULL, 16); if (!hex[2]) break; } return n; }
// The shape at Steam address a (atlas_sites.h: the edition's address, EA operands mapped)
static bool Bytes(DWORD a, const char* hex) { BYTE b[32]; const int n = HexBytes(hex, b, 32); return !AtlasShapeCmp(a, 0, b, (size_t)n); }

static const struct { DWORD a; const char* hex; } kLaShape[] = {
    { 0x00D80C26, "8B 43 20 85 C0" },                    // ScriptTick: state = node+0x20
    { 0x00D80C60, "C7 47 18 01 00 00 00" },              // state 0 -> 1
    { 0x00D80F3D, "83 F8 01" }, { 0x00D810F1, "83 F8 02" },
    { 0x00D811EB, "83 F8 03 0F 85 86 FA FF FF" },        // last compare; else next node (0xD80C7A)
    { 0x00D7EE2B, "8D 8E D0 0B 00 00 E8 FA 92 FF FF" },  // bind: append to the list at H+0xBD8
    { 0x00D78153, "89 37 8B 4E 04 89 4F 04 8B 56 04 89 3A 89 7E 04" }, // append: node+0 next, +4 prev, at the tail
    { 0x00D81CF5, "E8 C6 EE FF FF" }, { 0x00D81D12, "8B CB E8 67 E1 FF FF" }, // ScriptTick, then the init walk
    { 0x00D7F35D, "8D 48 08 A3 14 E5 1E 01" },           // [0x11EE514] = host object, interface at +8
    { 0x00D7F82C, "8D 8E D8 0B 00 00 E8 F9 88 FF FF" },  // second append path 0xD7F6F0 (host methods 0xD80B80 / 0xD80BA0)
};
extern "C" bool AtlasGateLoaderA() {
  AtlasGate gt; AtlasGateBegin(&gt, "loader A", kAtlasTagLoaderA);
  for (const auto& s : kLaShape) { BYTE b[32]; const int n = HexBytes(s.hex, b, 32); AtlasGateShape(&gt, s.a, 0, b, (size_t)n, s.hex); }
  return AtlasGateEnd(&gt);
}

static int LaSelfCheck();
static int Uninit(DWORD H);
static void LoaderAInit(const wchar_t* ini) {
  g_loaderA = (int)GetPrivateProfileIntW(L"PagedLots", L"LoaderA", 0, ini);
  g_budgetMs = (int)GetPrivateProfileIntW(L"PagedLots", L"BudgetMs", 3, ini);
  if (g_budgetMs < 1) g_budgetMs = 1; if (g_budgetMs > 50) g_budgetMs = 50;
  g_laVerbose = (int)GetPrivateProfileIntW(L"PagedLots", L"Verbose", 0, ini) ? 1 : 0;
  const auto& kShape = kLaShape;
  // EA 1.69: the gate's line says which shape differs; the shape count below then reads 0 and loadA takes EA's path
  const bool gate = AtlasEdition() != kAtlasEdEa169 || AtlasGateLoaderA();
  int ok = 0, n = (int)(sizeof kShape / sizeof kShape[0]);
  DWORD bad = 0;
  for (int i = 0; i < n && gate; i++) if (Bytes(kShape[i].a, kShape[i].hex)) ok++; else if (!bad) bad = kShape[i].a;
  g_laShape = gate && ok == n;
  int self = LaSelfCheck();
  if (!self) { g_laShape = false; Log("atlas:loadA SKIP self-check failed (first: %s)", g_firstFail); }
  Log("atlas:loadA start version %d LoaderA=%d BudgetMs=%d Verbose=%d shape %d/%d self-check %s: %s", kLaVersion, g_loaderA, g_budgetMs, g_laVerbose, ok, n, self ? "PASS" : "FAIL",
      !g_loaderA ? "off, loadA takes EA's path" : g_laShape ? "on" : "SKIP, loadA takes EA's path");
  if (bad) Log("atlas:loadA shape-mismatch at 0x%08X (first of %d)", bad, n - ok);
}

// ---- synthetic self-check: a fake host with EA's list layout ----

static DWORD FakeAppend(DWORD H, DWORD id, DWORD state) { // as 0xD78130, plus id and state
  DWORD s = H + kListNext, n = (DWORD)(DWORD_PTR)calloc(1, 0x30);
  RD(n) = s; RD(n + 4) = RD(s + 4); RD(RD(s + 4)) = n; RD(s + 4) = n;
  RD(n + kNodeIdLo) = id; RD(n + kNodeIdHi) = 0; RD(n + kNodeState) = state;
  return n;
}
static void FakeUnlink(DWORD n) { RD(RD(n + 4)) = RD(n); RD(RD(n) + 4) = RD(n + 4); }
static int g_fakeInits[16], g_fakeInitCount;
static void FakeTick(DWORD H) {                // as 0xD80BC0 + 0xD7FE80: 0 -> init and 1; 1 -> 3; 3 erased; else skipped
  DWORD s = H + kListNext;
  for (DWORD p = RD(s), nx; p != s; p = nx) {
    nx = RD(p); DWORD st = RD(p + kNodeState);
    if (st == 0) { RD(p + kNodeState) = 1; if (g_fakeInitCount < 16) g_fakeInits[g_fakeInitCount++] = (int)RD(p + kNodeIdLo); }
    else if (st == 1) RD(p + kNodeState) = 3;
    else if (st == 3) { FakeUnlink(p); free((void*)(DWORD_PTR)p); }
  }
}

static int LaSelfCheck() {
  AtlasSyntheticScope synth_;  // fakes are Steam-shaped: Steam rules on this thread for the check (atlas_sites.h)
  int c0 = g_checks, f0 = g_fails; g_firstFail = NULL;
  BYTE* mem = (BYTE*)calloc(1, 0x1800); DWORD H = (DWORD)(DWORD_PTR)mem, s = H + kListNext;
  RD(s) = s; RD(s + 4) = s;
  Chk(ListWalk(H, NULL, 0) == 0, "loadA: empty ring");
  DWORD a = FakeAppend(H, 1, 0);               // a bind from before our call: not ours
  DWORD tail = RD(H + kListPrev);
  Chk(tail == a, "loadA: tail is the last append");
  DWORD b = FakeAppend(H, 2, 0), c = FakeAppend(H, 3, 0), x = FakeAppend(H, 9, 0), d = FakeAppend(H, 4, 0), e = FakeAppend(H, 5, 2);
  static const u64 kPage[] = { 2, 3, 4, 5, 6 };      // the page's object ids; 9 is a foreign append (0xD7F6F0 path)
  Chk(ParkNew(H, tail, kPage, 5) == 3 && la.foreign == 1, "loadA: parks the three new state-0 nodes of the page, counts the foreign one");
  Chk(RD(x + kNodeState) == 0, "loadA: a foreign node after the old tail is left at state 0");
  Chk(RD(a + kNodeState) == 0 && RD(e + kNodeState) == 2 && RD(b + kNodeState) == kParked && RD(d + kNodeState) == kParked, "loadA: old and non-zero nodes untouched");
  g_fakeInitCount = 0; FakeTick(H);
  Chk(g_fakeInitCount == 2 && g_fakeInits[0] == 1 && g_fakeInits[1] == 9 && RD(c + kNodeState) == kParked, "loadA: a tick inits only the nodes that are not parked");
  la.next = 0; la.released = 0; la.lost = 0;
  Chk(Release(H, 2) == 2 && RD(b + kNodeState) == 0 && RD(c + kNodeState) == 0 && RD(d + kNodeState) == kParked, "loadA: release two, in bind order");
  Chk(Pending(H) == 2 && Uninit(H) == 2, "loadA: two released nodes pending");
  g_fakeInitCount = 0; FakeTick(H);
  Chk(g_fakeInitCount == 2 && g_fakeInits[0] == 2 && g_fakeInits[1] == 3, "loadA: the tick inits the released two in order");
  Chk(Pending(H) == 0, "loadA: nothing pending after the tick");
  Chk(Uninit(H) == 2, "loadA: save drain counts state 1 (in the init map) as not done");
  FakeTick(H);
  Chk(Uninit(H) == 0, "loadA: save drain done once the released nodes moved past state 1");
  FakeUnlink(d);                               // a parked node taken off the list by someone else
  Chk(Release(H, 8) == 0 && la.lost == 1 && RD(d + kNodeState) == kParked, "loadA: a node gone from the list is not written");
  free((void*)(DWORD_PTR)d);
  FakeTick(H); FakeTick(H); FakeTick(H);        // drain: everything ends at 3 and is erased
  Chk(ListWalk(H, NULL, 0) == 1, "loadA: drained ring keeps only the foreign state-2 node");
  Chk(ParkNew(H, b, kPage, 5) == -1, "loadA: a tail no longer in the list parks nothing");
  DWORD f = FakeAppend(H, 6, 0);
  FakeUnlink(e); free((void*)(DWORD_PTR)e);
  Chk(ParkNew(H, s, kPage, 5) == 1 && RD(f + kNodeState) == kParked, "loadA: from an empty list the sentinel is the tail");
  RD(s) = 0;
  Chk(ListWalk(H, NULL, 0) == -1, "loadA: broken ring refused");
  RD(s) = f;
  FakeUnlink(f); free((void*)(DWORD_PTR)f);
  free(la.nodes); free(la.byAddr); la.nodes = NULL; la.byAddr = NULL; la.count = la.next = la.released = la.lost = 0;
  free(mem);
  Chk(NextPerTick(4, 10, 3) == 2 && NextPerTick(1, 10, 3) == 1 && NextPerTick(4, 0.5, 3) == 8 && NextPerTick(4, 1.2, 3) == 5 && NextPerTick(4, 2, 3) == 4 && NextPerTick(kMaxPerTick, 0, 3) == kMaxPerTick, "loadA: batch size control");
  Chk(HasId(kPage, 5, 6) && !HasId(kPage, 5, 9) && !HasId(kPage, 0, 2), "loadA: id lookup");
  Chk(Bytes((DWORD)(DWORD_PTR)"\x8B\x43\x20", "8B 43 20") && !Bytes((DWORD)(DWORD_PTR)"\x8B\x43\x21", "8B 43 20"), "loadA: byte shape compare");
  int checks = g_checks - c0, fails = g_fails - f0;
  Log("atlas:loadA self-check %s (%d checks, %d failed)", fails ? "FAIL" : "PASS", checks, fails);
  return !fails;
}

#pragma comment(linker, "/EXPORT:AtlasLoaderASelfCheck=_AtlasLoaderASelfCheck@16")
extern "C" void CALLBACK AtlasLoaderASelfCheck(HWND, HINSTANCE, LPSTR, int) { LaSelfCheck(); }

// ---- internal calls ----

static int LoadABeginImpl(u64 guid, const void* world, int base, int pace) { char w[128]; Str(world, w, sizeof w); return LoadABegin(guid, w, base, pace); }
static int __cdecl IcLoadABegin(DWORD gLo, DWORD gHi, const void* world, int tickBaseUs, int maxPerTick) {
  int r = -99;
  __try { r = LoadABeginImpl(gLo | (u64)gHi << 32, world, tickBaseUs, maxPerTick); } __except (Fault("LoadA", GetExceptionInformation())) { r = -99; }
  if (r == -99) LoadAAbort();
  return r;
}
static int __cdecl IcLoadAStep() {
  int r = -99;
  __try { r = LoadAStep(); } __except (Fault("LoadA", GetExceptionInformation())) { r = -99; }
  if (r == -99) LoadAAbort();                  // a fault after the call: release what is parked, then stop
  return r;
}
static int __cdecl IcLoadAAbort() { return LoadAAbort(); }
static int __cdecl IcLoadAPath() { return la.path; }
static int __cdecl IcLoadAStatus() { return LoadAStatus(); }
static int HurryImpl(const void* why) { char w[160]; Str(why, w, sizeof w); return LoadAHurry(w); }
// The save guard's shared block list (rings.cpp, docs/029; source 2 = "loadA"): a normal save is refused at 0x742A50
// while a source is set; a travel save cannot be refused there.
void AtlasSaveBlock(int src, const char* why);
static const int kSaveSrcLoadA = 2;

// Released nodes EA has not initialised yet: present and at state 0 (not moved yet) or 1 (in the init map). Leaves
// e.done alone (Pending's bookkeeping).
static int Uninit(DWORD H) {
  if (!la.nodes || !Present(H)) return 0;
  int n = 0;
  for (int i = 0; i < la.next; i++) { LaNode& e = la.nodes[i]; if (e.released && e.present && RD(e.node + kNodeState) <= 1) n++; }
  return n;
}

// The prefix on LoadSaveManager.SaveGame / SaveTravel (docs/023 §9.10.1). phase -1: is loader A on (0) or not (-1);
// 1: latch "saving" (no new park, no call), release everything, return the uninit count (-2 when nothing is in flight);
// 2: the uninit count after a yield; 3: the drain timed out, block normal saves (save guard); 0: unlatch and unblock.
static int LoadASaveDrain(int phase) {
  if (phase == -1) return g_loaderA && g_laShape ? 0 : -1;
  if (phase == 0) { la.saving = false; AtlasSaveBlock(kSaveSrcLoadA, NULL); return 0; }
  if (phase == 3) {
    char w[160]; _snprintf(w, sizeof w, "loader A save drain incomplete: %d released nodes not initialised", la.state >= 3 ? Uninit(la.host) : 0); w[sizeof w - 1] = 0;
    AtlasSaveBlock(kSaveSrcLoadA, w);
    return 0;
  }
  if (phase == 1) {
    la.saving = true;
    if (la.state < 2) return -2;
    if (la.next < la.count) { la.hurry = true; ReleaseAll("hurry (a save is in the save prefix)"); }
  }
  return la.state >= 3 ? Uninit(la.host) : 0;
}
static int __cdecl IcLoadASaveDrain(int phase) {
  int r = -99;
  __try { r = LoadASaveDrain(phase); } __except (Fault("LoadA", GetExceptionInformation())) { r = -99; }
  return r;
}

static int __cdecl IcLoadAHurry(const void* why) {
  int r = -99;
  __try { r = HurryImpl(why); } __except (Fault("LoadA", GetExceptionInformation())) { r = -99; }
  return r;
}
