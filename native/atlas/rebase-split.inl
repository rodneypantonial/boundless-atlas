// [Rebase] SplitRender (default 0; docs/022 §8.8.26): the slide without holding the main thread.
//
// S-set (read by the sim thread, or not proven render-only): written in the gate. Passes O, Rt and M run on the sim
// thread itself (budget 0, one go); P, T and L (lots), whose EA follow-ups (realm reinsert, road recompute, lot post)
// are main-thread callers or have main-thread readers that walk the structures, run in ONE main-thread job (budget 0)
// while the sim thread waits in the gate. Verify and rollback of the S-set run as before.
// R-set (render-only: root scene models of pass V; the camera, UH-6 effects and UH-5 fog have sim readers or are not
// proven render-only, so they are S-set and run in the main S job, docs/022 §8.8.26 table): never read
// or written by the sim thread while SplitRender is on. After the S-set verified, the gate hands it to the main thread
// through g_rq and returns; the main thread's frame-begin hook (SplitTick) walks the camera and the models, writes the
// camera and the models nearest the camera first, the rest in chunks of SplitBudgetMs per frame. Every chunk reads its
// own writes back at once (no frame between); a write that did not land is written once more, then the session is marked
// damaged (render and sim never stay apart silently). The model target is absolute (gate value + step), so a retry or an
// EA rewrite between frames from the already slid object cannot double the step. The next gate waits for the R-set.

static int g_splitBudgetMs = 2;          // [Rebase] SplitBudgetMs: R-set work per frame after the first (camera + nearest)
static volatile LONG g_rq;               // 0 idle, 1 handed to the main thread, 2 R-set running on the main thread
static LONG g_rFromSim;                  // R-set code entered on a thread other than the main thread (must stay 0)
static LONG g_rDone, g_rRetried, g_rDamaged;
static bool RealIsMain() { return GetCurrentThreadId() == RD(kMainIdP); }
static bool (*g_isMain)() = RealIsMain;
struct SplitCost { double sSimMs, sMainMs, rMs, rFirstMs, holdMs; int rFrames, rChunks, rModels, rMis; LONG f0; };
static SplitCost g_sc;
static float g_camX, g_camZ;             // the camera point the R-set sorts by (slot +0x650 of the first controller [inferred])
static int g_rRes;
// [Rebase] HoldFallback (default 0; docs/022 §8.8.28): the gate waits for the R-set; a split run that cannot finish
// cleanly is rolled back (S and the R models written so far, to their gate values) and runs again under HoldMain.
// Triggers: 1 an R write that did not land after its retry, 2 R-set code entered off the main thread, 3 the model list
// changed while the R-set ran, 4 a worker thread woke while the R-set was pending, 5 the frame-begin hook did not fire
// within FirstSliceMs. [Rebase] ForceFallback=n (test only; refused with [Kit] Release=1) forces trigger n once.
static int g_holdFb, g_forceFb;
static volatile LONG g_rWait;            // the sim thread waits in the gate for this R-set (HoldFallback)
static volatile LONG g_fbTrig;           // the trigger the R-set ended with (0 none)
static LONG g_rFromSim0, g_fallbacks;
static const int kFbRerun = -20;        // Session: rolled back clean for the fallback; RunImpl runs the slide again under HoldMain
static const char* const kFbName[6] = { "-", "r-readback", "r-from-sim", "list-changed", "cross-thread", "frame-hook-timeout" };
static bool FbForced(int n) { if (g_forceFb != n) return false; g_forceFb = 0; Log("fallback: ForceFallback=%d forces %s once (test only)", n, kFbName[n]); return true; }
static DWORD g_rSomPP = 0x011D1CF8, g_rCamPP = 0x011E9400;   // kSomPP, kCamSvcPP (the self-check points them at fakes)                       // the gate's result, printed on the cost line at the R-set end

static int ByCamDist(const void* a, const void* b) {
  const Item* x = (const Item*)a; const Item* y = (const Item*)b;
  const float ax = Flt(x->ox) - g_camX, az = Flt(x->oz) - g_camZ, bx = Flt(y->ox) - g_camX, bz = Flt(y->oz) - g_camZ;
  const float da = ax * ax + az * az, db = bx * bx + bz * bz;
  return da < db ? -1 : da > db ? 1 : 0;
}
// the model's value after direction dir (absolute: a retry writes the same value)
static DWORD ModelWant(const Item& it, int dir, int axis) {
  const DWORD o = axis ? it.oz : it.ox;
  if (g_r.nDirs == 2 && dir == 1) return o;
  return Bits(Sh(Flt(o), g_r.d[0][axis]));
}
// read back models [lo, hi) of direction dir right after their write (same call, no frame between)
static void ModelCheck(int dir, int lo, int hi) {
  for (int i = lo; i < hi; i++) {
    const Item& it = g_r.items[PS_V][i];
    if (!In(g_r.win[0], Flt(it.ox), Flt(it.oz))) continue;
    const DWORD wx = ModelWant(it, dir, 0), wz = ModelWant(it, dir, 1);
    if (RD(it.p + 0xB0) == wx && RD(it.p + 0xB8) == wz) continue;
    __declspec(align(16)) float m[16]; memcpy(m, (const void*)(DWORD_PTR)(it.p + 0x80), 64);
    m[12] = Flt(wx); m[14] = Flt(wz); if (g_modelWrite) g_modelWrite(it.p, m);
    g_rRetried++;
    if (RD(it.p + 0xB0) != wx || RD(it.p + 0xB8) != wz) { g_sc.rMis++; Mismatch(kHolder[H_MODEL], it.id, 0xB0, wx, RD(it.p + 0xB0), false); }
  }
}
static void CostLine(int res);
// HoldFallback: the walk's list goes to the gate (its rollback writes each model back, FreeRun frees it)
static void SplitKeepList() { if (g_r.items[PS_V] != g_items[3]) { free(g_items[3]); g_items[3] = g_r.items[PS_V]; } }
static void SplitEnd(const char* why) {
  if (why) { g_rDamaged++; SetDamaged(why); }
  UhFrameEnd(!why && g_r.oneWay && g_uhFrame);
  g_sc.rMs = g_now() - g_sc.rMs; g_sc.rFrames = (int)(g_frame() - g_sc.f0) + 1;
  Log("split R done: %s, models %d, chunks %d over %d frames, %.2f ms (first %.2f ms), retried %ld, mismatches %d, R from sim %ld",
      why ? why : "ok", g_sc.rModels, g_sc.rChunks, g_sc.rFrames, g_sc.rMs, g_sc.rFirstMs, g_rRetried, g_sc.rMis, g_rFromSim);
  g_rDone++;
  if (g_rWait) SplitKeepList();   // the waiting gate prints the cost line and frees the run
  else { CostLine(g_rRes); free(g_r.items[PS_V]); FreeRun(); }
  g_passMask = (1 << PS_N) - 1;
  InterlockedExchange(&g_rq, 0);
}
// HoldFallback: the models walked again; r.items[PS_V] keeps only the ones still listed (a model erased since the
// R-set's walk is never written again). 1 = the list changed, 0 = the same, -1 = the walk failed.
static int ByPtr(const void* a, const void* b) { const DWORD x = ((const Item*)a)->p, y = ((const Item*)b)->p; return x < y ? -1 : x > y; }
static int SplitRelist() {
  RunState& r = g_r; int att = 0, cap = r.n[PS_V] + 64; Item* now = NULL;
  const int n = Walk([&](Item* o, int c) { return EnumModels(RD(g_rSomPP), o, c, &att); }, &now, &cap, kWalkMax);
  if (n < 0) { free(now); return -1; }
  Item* v = r.items[PS_V]; const int n0 = r.n[PS_V]; int k = 0;
  if (n0 > 1) qsort(v, (size_t)n0, sizeof(Item), ByPtr);
  if (n > 1) qsort(now, (size_t)n, sizeof(Item), ByPtr);
  for (int i = 0, j = 0; i < n0; i++) { while (j < n && now[j].p < v[i].p) j++; if (j < n && now[j].p == v[i].p && now[j].id == v[i].id) v[k++] = v[i]; }
  free(now); r.n[PS_V] = k;
  return k != n0 || n != n0;
}
// HoldFallback: the R-set stops; the gate rolls back (models from r.items[PS_V] at their walk values) and runs again
static void SplitFallbackEnd(int t) {
  g_sc.rMs = g_now() - g_sc.rMs; g_sc.rFrames = (int)(g_frame() - g_sc.f0) + 1;
  Log("split R: fallback %s after %d chunks (%d models back to their gate values in the rollback)", kFbName[t], g_sc.rChunks, g_r.n[PS_V]);
  SplitKeepList();
  g_passMask = (1 << PS_N) - 1;
  InterlockedExchange(&g_fbTrig, t);
  InterlockedExchange(&g_rq, 0);
}
// one frame of R-set work, main thread only
static void SplitStep() {
  RunState& r = g_r;
  const double t = g_now();
  if (g_rq == 1) {
    if (InterlockedCompareExchange(&g_rq, 2, 1) != 1) return;   // HoldFallback: the gate took it back (trigger 5)
    g_sc.rMs = t; g_sc.f0 = g_frame();
    int attached = 0, capV = 16384;
    Item* v = NULL;
    const int nV = Walk([&](Item* o, int c) { return EnumModels(RD(g_rSomPP), o, c, &attached); }, &v, &capV, kWalkMax);
    if (nV < 0 && g_rWait) { free(v); SplitFallbackEnd(3); return; }   // nothing written yet
    if (nV < 0) { free(v); r.items[PS_V] = NULL; SplitEnd("split R lists of unexpected shape"); return; }
    g_camX = g_camZ = 0;   // the camera slid with the S-set: its point now is the new frame's
    { const DWORD cs = RD(g_rCamPP), glue = cs ? RD(cs + 0x14) : 0, c = glue ? RD(glue + 0x94) : 0;
      if (c && RD(c) == kCamVt) { g_camX = RF(c + 0x650); g_camZ = RF(c + 0x658); } }
    if (nV > 1) qsort(v, (size_t)nV, sizeof(Item), ByCamDist);
    r.items[PS_V] = v; r.n[PS_V] = nV; g_sc.rModels = nV;
    r.dir = r.step = r.cursor = 0; r.done = 0; r.abortWhy = NULL;
    g_passMask = 1 << PS_V;
  }
  // models: budget per frame (the first frame also has the camera, so the models nearest it land with it)
  const int d0 = r.dir, c0 = r.cursor;
  const int done = Slice((double)g_splitBudgetMs);
  g_sc.rChunks++;
  // each direction's range of this chunk, minus what a later direction of the same chunk wrote again (from 0)
  int covered = 0;
  for (int k = (r.dir < r.nDirs ? r.dir : r.nDirs - 1); k >= d0; k--) {
    const int lo = k == d0 ? c0 : 0, hi = k == r.dir ? r.cursor : r.n[PS_V];
    if (hi > lo && hi > covered) ModelCheck(k, lo > covered ? lo : covered, hi);
    if (hi > covered) covered = hi;
  }
  if (g_sc.rChunks == 1) g_sc.rFirstMs = g_now() - t;
  if (r.abortWhy) { SplitEnd(r.abortWhy); return; }   // UH-6 / UH-5 shapes changed under us: unknown state, damaged
  if (g_rWait) {   // HoldFallback: triggers 1, 2, 4 after every chunk, 3 at the end
    int f = g_sc.rMis || FbForced(1) ? 1 : g_rFromSim != g_rFromSim0 || FbForced(2) ? 2 : (g_park && !g_park->idle) || MonoBusy() || FbForced(4) ? 4 : 0;
    if (f || done) {
      const int ch = SplitRelist();
      if (ch < 0) { SplitEnd("split R lists of unexpected shape"); return; }
      if (!f && (ch || FbForced(3))) f = 3;
      if (f) { SplitFallbackEnd(f); return; }
    }
  }
  if (done) SplitEnd(g_sc.rMis ? "split R write did not land" : NULL);
}
// the frame-begin hook (main thread): nothing to do costs one load
static void SplitTick() {
  if (!g_rq) return;
  if (!g_isMain()) { InterlockedIncrement(&g_rFromSim); return; }
  __try { SplitStep(); }
  __except (Fault("split R", GetExceptionInformation())) { InterlockedExchange(&g_rq, 0); g_rDamaged++; Log("RESULT FAIL split R fault (damaged; do not save)"); }
}
// HoldFallback, sim thread, after the S verify: wait for the R-set. 0 done (or damaged), 1..5 the trigger, -1 the R-set
// started and the main thread stopped running it for 30 s (its writer is main-only: nothing to roll back from here)
static int SplitAwaitR() {
  const double t0 = g_now();
  for (;;) {
    if (!g_rq) return g_fbTrig;
    const bool late = g_now() - t0 >= (double)(g_firstSliceMs > 0 ? g_firstSliceMs : g_fallbackMs);
    if (g_rq == 1 && (late || g_forceFb == 5) && InterlockedCompareExchange(&g_rq, 0, 1) == 1) {   // never started: nothing written
      if (!late) FbForced(5);
      return 5;
    }
    if (g_now() - t0 >= kCeilingMs) return -1;
    Sleep(1);
  }
}
// sim thread, top of Session: the last run's R-set first (it owns g_r until its end). 0 = idle; -1 = still pending at
// the 30 s ceiling (the main thread stopped running frames: a safety net, not a known case)
static int SplitWaitIdle() {
  if (!g_rq) return 0;
  const double t0 = g_now();
  while (g_rq) { if (g_now() - t0 >= kCeilingMs) return -1; Sleep(1); }
  Log("split: waited %.2f ms for the last run's R-set", g_now() - t0);
  return 0;
}
// the S-set: sim-thread passes in one go, then the main-thread passes in one job (no frame between their slots and
// their EA follow-ups); 0 done, 2 ceiling (Drive's codes; Drive's first-write refusal cannot happen: the sim part wrote)
static const int kSplitSimPasses = 1 << PS_O | 1 << PS_RT | 1 << PS_M;
static const int kSplitMainPasses = 1 << PS_P | 1 << PS_T | 1 << PS_RD | 1 << PS_L;
static int SplitDriveS() {
  RunState& r = g_r; const int sliceMs = g_sliceMs; int d = 0;
  g_passMask = kSplitSimPasses;
  double t = g_now();
  r.simSlices++; RunSliceGuarded(0, "sim");
  g_sc.sSimMs = g_now() - t;
  if (!r.fault && !r.abortWhy) {
    r.dir = r.step = r.cursor = 0; InterlockedExchange(&r.done, 0);
    g_passMask = kSplitMainPasses; g_sliceMs = 0;
    t = g_now(); d = Drive(); g_sc.sMainMs = g_now() - t;
    g_sliceMs = sliceMs;
  }
  g_passMask = (1 << PS_N) - 1;
  return d;
}

// ---- self-check: class coverage, split equal to serial, chunked R completes, no R-set work off the main thread ----
static bool g_fakeIsMain;
static bool FakeIsMain() { return g_fakeIsMain; }
static LONG FakeFrame0() { return 0; }
static double g_slowT;
static double SlowNow() { return g_slowT += 0.6; }   // 0.6 ms per clock read: a 1 ms budget ends a chunk at the next read
// docs/022 §8.8.26 table: every holder the gate writes has a class (S sim-read or unproven, R render-only, D none here)
static const char kHolderClass[H_N + 1] = "SSSSRSSSSSSS";   // object shape lot camera MODEL track road bridge pond pnode body cell
static void SelfCheckSplit() {
  { int r = 0, s2 = 0; for (int h = 0; h < H_N; h++) { r += kHolderClass[h] == 'R'; s2 += kHolderClass[h] == 'S'; }
    Chk(r + s2 == H_N && kHolderClass[H_CAM] == 'S' && kHolderClass[H_MODEL] == 'R', "split: every holder has a class (R = scene models only)");
    const int all = (1 << PS_N) - 1;
    Chk((kSplitSimPasses | kSplitMainPasses | 1 << PS_V) == all && !(kSplitSimPasses & kSplitMainPasses) && !((kSplitSimPasses | kSplitMainPasses) & 1 << PS_V),
        "split: every pass in exactly one phase (sim S, main S job, R)"); }
  double (*nw)() = g_now; g_now = SlowNow;
  void (*mw)(DWORD, const float*) = g_modelWrite; bool (*im)() = g_isMain; LONG (*fr)() = g_frame; const DWORD sp = g_rSomPP, cp = g_rCamPP; const int bud = g_splitBudgetMs;
  g_modelWrite = FakeModelWrite; g_isMain = FakeIsMain; g_frame = FakeFrame0;
  const int NM = 1200; BYTE* som = Z(0x1040); BYTE* models = Z((size_t)NM * 0x220); float* gate = (float*)calloc(NM * 2, sizeof(float)); float* ser = (float*)calloc(NM * 2, sizeof(float));
  static DWORD somP, camP; somP = A(som); camP = 0; g_rSomPP = A(&somP); g_rCamPP = A(&camP);
  for (int i = 0; i < NM; i++) {
    BYTE* m = models + i * 0x220; *(DWORD*)(m + 0x10) = 7000 + i;
    float* mat = (float*)(m + 0x80); mat[0] = mat[5] = mat[10] = mat[15] = 1.0f;
    mat[12] = gate[2 * i] = 100.0f + (i % 40) * 11.5f; mat[14] = gate[2 * i + 1] = 200.0f + (i / 40) * 7.25f;
    DWORD b = (7000 + i) % 0x409; *(DWORD*)(m + 8) = *(DWORD*)(som + 4 + 4 * b); *(DWORD*)(som + 4 + 4 * b) = A(m + 8);
  }
  const Win w = { 0, 512, 0, 512 };
  auto plan = [&](int nDirs) { ResetRun(); g_r.nDirs = nDirs; g_r.oneWay = nDirs == 1; g_r.win[0] = w; g_r.d[0][0] = 64; g_r.d[0][1] = -32; g_r.win[1] = Moved(w, 64, -32); g_r.d[1][0] = -64; g_r.d[1][1] = 32; };
  auto reset = [&]() { for (int i = 0; i < NM; i++) { float* mat = (float*)(models + i * 0x220 + 0x80); mat[12] = gate[2 * i]; mat[14] = gate[2 * i + 1]; } };
  for (int nDirs = 1; nDirs <= 2; nDirs++) {
    // serial: pass V through Slice in one go on the lists as the gate reads them
    plan(nDirs); int att = 0; Item* v = (Item*)calloc(NM + 1, sizeof(Item)); const int nV = EnumModels(A(som), v, NM, &att);
    g_r.items[PS_V] = v; g_r.n[PS_V] = nV; g_passMask = 1 << PS_V; Slice(0); g_passMask = (1 << PS_N) - 1; free(v);
    for (int i = 0; i < NM; i++) { const float* mat = (const float*)(models + i * 0x220 + 0x80); ser[2 * i] = mat[12]; ser[2 * i + 1] = mat[14]; }
    reset();
    // split: handed to the fake main thread, small budget so it takes several chunks
    plan(nDirs); g_splitBudgetMs = 1; g_sc = SplitCost(); g_rRetried = 0; const LONG fs0 = g_rFromSim, dm0 = g_rDamaged;
    InterlockedExchange(&g_rq, 1);
    g_fakeIsMain = false; SplitTick();
    Chk(g_rFromSim == fs0 + 1 && g_rq == 1, "split: R-set code off the main thread counts and does nothing");
    g_fakeIsMain = true; int ticks = 0, chunks = 0;
    while (g_rq && ticks < 1000) { SplitTick(); ticks++; if (g_rq) chunks = g_sc.rChunks; }
    Chk(!g_rq && ticks > 1 && g_rDamaged == dm0, nDirs == 1 ? "split: chunked R-set completes (slide)" : "split: chunked R-set completes (round trip)");
    bool same = true; for (int i = 0; i < NM; i++) { const float* mat = (const float*)(models + i * 0x220 + 0x80); same &= Bits(mat[12]) == Bits(ser[2 * i]) && Bits(mat[14]) == Bits(ser[2 * i + 1]); }
    Chk(same, nDirs == 1 ? "split: R-set result equals the serial pass V (slide)" : "split: R-set result equals the serial pass V (round trip)");
    Chk(chunks >= 3 && g_rRetried == 0, "split: every R chunk's writes read back at once");
    reset();
  }
  g_now = nw; g_modelWrite = mw; g_isMain = im; g_frame = fr; g_rSomPP = sp; g_rCamPP = cp; g_splitBudgetMs = bud;
  free(gate); free(ser); _aligned_free(som); _aligned_free(models); ResetRun();
}

// split, main S job at the start of L of each direction: UH-6 effects and UH-5 fog (pass V's work without SplitRender)
static int SplitUhS(RunState& r, float dx, float dz) {
  if (UhFxApply(r.win[r.dir], dx, dz, r.dir, r.oneWay) < 0) { r.abortWhy = "uh6-effects-shape"; Log("ERROR split S dir %d: effect lists of unexpected shape", r.dir); return -1; }
  if (g_uhScene) {
    const int f = UhFogShift(RD(kUhSomPP), dx, dz);
    if (f < 0) { r.abortWhy = f == -2 ? "uh5-fog-binade" : "uh5-fog-shape"; Log("ERROR split S dir %d: fog map %s", r.dir, r.abortWhy); return -1; }
    g_uhFog += f;
  }
  return 0;
}
// The frame-begin hook: MainLoop 0xECA960's first call of every loop iteration, 0xECA9B4 `E8 77 C2 FF FF` (call
// LoadState_Update 0xEC6C30; the back-edge lands on 0xECA9B1), main thread, no EA lock held there [verified: capstone,
// Steam 1.67, docs/022 §8.8.26; the lock claim is inferred]. Not a ts3native or S3SS site (they own 0xECA9E2 / 0xECAA65
// and 0xEC9FBA). The stub keeps every register and flag: pushfd; pushad; call SplitTick; popad; popfd; call 0xEC6C30;
// jmp 0xECA9B9. Installed only with SplitRender=1 and the exact bytes.
static const DWORD kFrameSite = 0x00ECA9B4, kFrameCallee = 0x00EC6C30;
static const BYTE kFrameBytes[5] = { 0xE8, 0x77, 0xC2, 0xFF, 0xFF };
static int SplitHookInstall() {
  BYTE* at = (BYTE*)(DWORD_PTR)kFrameSite;
  if (!Readable(kFrameSite, 5) || memcmp(at, kFrameBytes, 5)) return 0;
  BYTE* stub = (BYTE*)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (!stub) return 0;
  auto rel = [](BYTE* p, DWORD to) { *(LONG*)(p + 1) = (LONG)(to - ((DWORD)(DWORD_PTR)p + 5)); };
  BYTE* p = stub;
  *p++ = 0x9C; *p++ = 0x60;
  *p = 0xE8; rel(p, (DWORD)(DWORD_PTR)&SplitTick); p += 5;
  *p++ = 0x61; *p++ = 0x9D;
  *p = 0xE8; rel(p, kFrameCallee); p += 5;
  *p = 0xE9; rel(p, kFrameSite + 5); p += 5;
  FlushInstructionCache(GetCurrentProcess(), stub, 32);
  BYTE put[5]; put[0] = 0xE9; *(LONG*)(put + 1) = (LONG)((DWORD)(DWORD_PTR)stub - (kFrameSite + 5));
  DWORD old;
  if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
  memcpy(at, put, 5); VirtualProtect(at, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), at, 5);
  return 1;
}
