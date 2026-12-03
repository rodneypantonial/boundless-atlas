// Physics tree rebuild at the region store gate (docs/039 §8.5, Rodney 2026-11-26: rebuild at the gate, not a DllMain
// write). Compiled into atlas.asi beside atlas.cpp; reached only from atlas.cpp PhysicsRoot when the tree is already
// built, [WorldSize] PhysicsRebuild=1 and the patch registry is released on the sim thread ([PagedLots] Oop=1, the
// world load start). Anything else keeps PhysicsRoot's "SKIP tree already built".
//
// The physics world [0x11CF490] -> realm [pw+8] -> loose quadtree [realm+4] (vtable 0xFEFB8C). EA's own reset 0x681A70
// (thiscall tree, float root; ret 4) unlinks every shape, writes the root (+0xC, +0x10, root node centre) and APPENDS 11
// loose-bound levels to the vector +0x18 / +0x1C (inline buffer +0x2C..+0x58), so the end is set back to the begin
// first. Then every shape of the realm vector (+0x8 / +0xC; it holds every shape ever added, also the ones the 4096 root
// rejected) whose entry +0x48 is null goes through EA's insert 0x6818F0 (thiscall tree, shape; ret 4; a rejection adds
// 1 to the drop count +0x14 and leaves +0x48 null). [verified, docs/039 §8.1-8.2, capstone on Steam 1.67]
//
// Readers (G-447): the sim thread is the gate (every tree writer marshals to it); the body runs as a remote call on the
// main thread (EA's dispatcher 0x7D98C0, selector 0, async, our own call object as in rebase.cpp), so no main-thread
// pick can read the tree while it runs. If the main thread does not take the job while its frame counter stands still
// for 200 ms it is taken as waiting on the sim thread [inferred, as rebase.cpp] and the sim thread runs the body itself;
// no job taken in 5 s = refused (the job is claimed first, so it never runs later). The route worker and the Mono worker
// of sims3-modernization must be idle (their park state, read only); else refused.
//
// Rollback: every shape that was in the tree before must be in it after. If not, the tree is reset to the old root and
// exactly the shapes that were in it are inserted again; the result is checked and logged.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "atlas_mem.h"
#include "atlas_sites.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

void AtlasLogV(const char* fmt, va_list a);  // atlas.cpp
static void Line(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }
static void Log(const char* fmt, ...) {
  char s[700];
  va_list a; va_start(a, fmt); _vsnprintf(s, sizeof s, fmt, a); va_end(a);
  s[sizeof s - 1] = 0;
  Line("physics rebuild: %s", s);
}

#define PD(a) (*(volatile DWORD*)(DWORD_PTR)(a))
#define PF(a) (*(volatile float*)(DWORD_PTR)(a))

#define kPhysWorldPP ATLAS_A(0x011CF490)
#define kSimIdP ATLAS_A(0x011D8A8C)
#define kClock ATLAS_A(0x011CDD48)
#define kTreeVt ATLAS_A(0x00FEFB8C)
#define aReset ATLAS_A(0x00681A70)
#define aInsert ATLAS_A(0x006818F0)
#define aDispatch ATLAS_A(0x007D98C0)
#define aAddRef ATLAS_A(0x005044C0)
#define aRelease ATLAS_A(0x00692720)
#define aQuery ATLAS_A(0x007D9810)

// every byte read with capstone on the Steam 1.67 copy (2026-11-26); a differing byte = refused
static const struct { DWORD a; BYTE n; BYTE b[10]; const char* what; } kSites[] = {
  { 0x00681A70, 8, { 0x51, 0x53, 0x56, 0x8B, 0xF1, 0x8D, 0x5E, 0x58 }, "tree reset (push ecx; push ebx; push esi; mov esi, ecx; lea ebx, [esi+0x58])" },
  { 0x00681A99, 3, { 0x8B, 0x4E, 0x08 }, "reset: root node at tree+8" },
  { 0x00681AE4, 3, { 0x83, 0xC6, 0x18 }, "reset: level vector at tree+0x18" },
  { 0x006818F0, 6, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0 }, "tree insert (push ebp; mov ebp, esp; and esp, -16)" },
  { 0x00681962, 4, { 0x83, 0x46, 0x14, 0x01 }, "insert: drop count +0x14" },
  { 0x0068197B, 4, { 0x83, 0x7F, 0x48, 0x00 }, "insert: shape entry +0x48" },
  { 0x0068196D, 3, { 0xC2, 0x04, 0x00 }, "insert: ret 4" },
  { 0x006819C8, 3, { 0xC2, 0x04, 0x00 }, "reinsert: ret 4 (one argument)" },
  { 0x00681776, 6, { 0xC7, 0x06, 0x8C, 0xFB, 0xFE, 0x00 }, "tree ctor: vtable 0xFEFB8C" },
  { 0x00681786, 3, { 0x8D, 0x46, 0x2C }, "tree ctor: inline levels at +0x2C" },
  { 0x0068719C, 3, { 0x8B, 0x4E, 0x08 }, "realm at physics world +8" },
  { 0x00681E40, 3, { 0x8B, 0x49, 0x04 }, "tree at realm +4" },
  { 0x006823EF, 6, { 0x8B, 0x43, 0x0C, 0x2B, 0x43, 0x08 }, "realm shape vector +8 / +0xC" },
  { 0x00686A90, 6, { 0xA1, 0x90, 0xF4, 0x1C, 0x01, 0xC3 }, "physics world global" },
  { 0x007D98C0, 6, { 0x51, 0x53, 0x56, 0x57, 0x8B, 0xF1 }, "RemoteCall_Dispatch (thiscall, selector, async; ret 8)" },
  { 0x005044C0, 8, { 0x83, 0xC1, 0x04, 0xB8, 0x01, 0x00, 0x00, 0x00 }, "remote call AddRef" },
  { 0x00692720, 8, { 0x8D, 0x51, 0x04, 0x56, 0x8B, 0xF2, 0x83, 0xC8 }, "remote call Release" },
  { 0x007D9810, 8, { 0x8B, 0xC1, 0x8B, 0x4C, 0x24, 0x04, 0x81, 0xF9 }, "remote call QueryInterface" },
  { 0x007D99F0, 6, { 0xA1, 0x8C, 0x8A, 0x1D, 0x01, 0xC3 }, "sim thread id" },
  { 0x00594453, 4, { 0x83, 0x46, 0x4C, 0x01 }, "frame count clock+0x4C" },
  { 0x0076B37F, 5, { 0xB9, 0x48, 0xDD, 0x1C, 0x01 }, "clock 0x11CDD48" },
};

static bool Readable(DWORD addr, SIZE_T n) { return AtlasReadable((DWORD_PTR)addr, n); }  // atlas_mem.h: every region the range spans

// EA 1.69 gate (atlas_sites.h): every site of kSites plus the physics-tagged sites
extern "C" bool AtlasGatePhysRebuild() {
  AtlasGate g; AtlasGateBegin(&g, "physics rebuild", kAtlasTagPhysics);
  for (const auto& s : kSites) AtlasGateShape(&g, s.a, 0, s.b, s.n, s.what);
  return AtlasGateEnd(&g);
}

// ---- the core: pure memory work through two calls, so the self-check can run it on fake memory ----

typedef void (*PtReset)(DWORD tree, float root);
typedef void (*PtInsert)(DWORD tree, DWORD shape);
struct PtResult {
  int n, inBefore, inAfter, inserted, rejected, past, lost, dropsBefore, dropsAfter, levels;
  int rolledBack, rollbackOk, restored;
  const char* refused;
};

// Shape of the tree the rebuild expects; NULL = fine.
static const char* PtShape(DWORD realm, DWORD tree, float from) {
  if (!Readable(realm, 0x10) || !Readable(tree, 0x5C)) return "realm or tree not readable";
  if (PD(tree) != kTreeVt) return "tree vtable is not 0xFEFB8C";
  if (PF(tree + 0xC) != from) return "tree root is not the expected size";
  if (PD(tree + 0x18) != tree + 0x2C || PD(tree + 0x20) != tree + 0x58) return "level vector is not the inline buffer";
  if (PD(tree + 0x1C) - PD(tree + 0x18) != 0x2C) return "level vector does not hold 11 levels";
  const DWORD b = PD(realm + 8), e = PD(realm + 0xC);
  if (e < b || (e - b) & 3 || (b != e && !Readable(b, e - b))) return "realm shape vector not readable";
  return NULL;
}

static bool Past(DWORD s, float edge) { const float x = PF(s + 0x10), z = PF(s + 0x18); return x >= edge || z >= edge || x < 0 || z < 0; }

static void PtCore(DWORD realm, DWORD tree, float root, float from, PtReset reset, PtInsert insert, PtResult* r) {
  memset(r, 0, sizeof *r);
  const DWORD b = PD(realm + 8);
  r->n = (int)((PD(realm + 0xC) - b) / 4);
  BYTE* was = (BYTE*)calloc(r->n ? r->n : 1, 1);
  if (!was) { r->refused = "out of memory for the in-tree list"; return; }
  for (int i = 0; i < r->n; i++) { const DWORD s = PD(b + 4 * i); was[i] = s && PD(s + 0x48) != 0; r->inBefore += was[i]; }
  r->dropsBefore = (int)PD(tree + 0x14);
  PD(tree + 0x1C) = PD(tree + 0x18);  // 0x681A70 appends its 11 levels: start from an empty vector
  reset(tree, root);
  for (int i = 0; i < r->n; i++) {
    const DWORD s = PD(b + 4 * i);
    if (!s || PD(s + 0x48)) continue;
    insert(tree, s);
    if (PD(s + 0x48)) { r->inserted++; if (!was[i] && Past(s, from)) r->past++; }
    else r->rejected++;
  }
  for (int i = 0; i < r->n; i++) { const DWORD s = PD(b + 4 * i); const bool in = s && PD(s + 0x48); r->inAfter += in; r->lost += was[i] && !in; }
  r->dropsAfter = (int)PD(tree + 0x14);
  r->levels = (int)((PD(tree + 0x1C) - PD(tree + 0x18)) / 4);
  if (r->lost || r->levels != 11) {
    // rollback: the old root and exactly the shapes that were in the tree
    r->rolledBack = 1;
    PD(tree + 0x1C) = PD(tree + 0x18);
    reset(tree, from);
    for (int i = 0; i < r->n; i++) { const DWORD s = PD(b + 4 * i); if (was[i] && s && !PD(s + 0x48)) insert(tree, s); }
    int ok = 0, extra = 0;
    for (int i = 0; i < r->n; i++) { const DWORD s = PD(b + 4 * i); const bool in = s && PD(s + 0x48); ok += was[i] && in; extra += !was[i] && in; }
    r->restored = ok;
    r->rollbackOk = ok == r->inBefore && !extra && PF(tree + 0xC) == from && PD(tree + 0x1C) - PD(tree + 0x18) == 0x2C;
  }
  free(was);
}

// ---- in the game ----

static void PtResetGame(DWORD tree, float root) { ((void(__fastcall*)(DWORD, DWORD, float))(DWORD_PTR)aReset)(tree, 0, root); }
static void PtInsertGame(DWORD tree, DWORD shape) { ((void(__fastcall*)(DWORD, DWORD, DWORD))(DWORD_PTR)aInsert)(tree, 0, shape); }

static struct { DWORD realm, tree; float root, from; PtResult r; volatile LONG fault; } g_job;
static void RunBody() {
  __try { PtCore(g_job.realm, g_job.tree, g_job.root, g_job.from, PtResetGame, PtInsertGame, &g_job.r); }
  __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedExchange(&g_job.fault, (LONG)GetExceptionCode()); }
}

// our own remote-call object for EA's dispatcher (layout and vtable as rebase.cpp RCall)
typedef void* P;
struct RCall { const DWORD* vt; volatile LONG ref; BYTE result; BYTE pad[0x17]; };
static DWORD g_rcVt[5];
static RCall g_rc;
static HANDLE g_ev;
static volatile LONG g_state;  // 0 idle, 1 posted, 2 running on main, 3 claimed by the sim thread, 4 done on main
static P __fastcall RcDtor(P self, P, DWORD) { return self; }
static void __fastcall RcRun(RCall* self, P) {
  self->result = 1;
  if (InterlockedCompareExchange(&g_state, 2, 1) != 1) return;  // the sim thread took it, or it was refused
  RunBody();
  InterlockedExchange(&g_state, 4);
  SetEvent(g_ev);
}

// Route worker park state (ts3native, Local\rewind-ts3n-<pid>) and Mono worker state (export ts3native_mtprobe):
// read only. NULL = idle or not present.
struct RwPark { DWORD magic, version; volatile LONG request, idle, held; };
static const char* WorkersBusy() {
  wchar_t name[64]; _snwprintf(name, 64, L"Local\\rewind-ts3n-%lu", GetCurrentProcessId()); name[63] = 0;
  const char* why = NULL;
  if (HANDLE m = OpenFileMappingW(FILE_MAP_READ, FALSE, name)) {
    const RwPark* p = (const RwPark*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, sizeof(RwPark));
    if (p && p->magic == 0x4E545752 && p->version == 1 && !p->idle) why = "the route worker is not idle";
    if (p) UnmapViewOfFile(p);
    CloseHandle(m);
  }
  HMODULE ts = GetModuleHandleW(L"ts3native.asi");
  const volatile LONG* mt = ts ? (const volatile LONG*)GetProcAddress(ts, "ts3native_mtprobe") : NULL;
  if (!why && mt && mt[0] >= 8 && mt[0x38 / 4] == 3) why = "the Mono worker is in a job";
  return why;
}

// From atlas.cpp PhysicsRoot (sim thread, registry released at the gate). True: the tree now has the new root.
bool AtlasPhysicsRebuild(float root, float from) {
  if (!AtlasEdition()) { Log("REFUSED not TS3W.exe Steam 1.67"); return false; }
  if (AtlasEdition() == kAtlasEdEa169 && !AtlasGatePhysRebuild()) { Log("REFUSED stood down on EA 1.69"); return false; }
  for (const auto& s : kSites)
    if (!Readable(ATLAS_A(s.a), s.n) || AtlasShapeCmp(s.a, 0, s.b, s.n)) { Log("REFUSED site 0x%08lX (%s) differs: another mod's detour or another game build", s.a, s.what); return false; }
  if (GetCurrentThreadId() != PD(kSimIdP)) { Log("REFUSED not on the sim thread (thread %lu, sim %lu)", GetCurrentThreadId(), PD(kSimIdP)); return false; }
  const DWORD pw = PD(kPhysWorldPP), realm = pw && Readable(pw + 8, 4) ? PD(pw + 8) : 0, tree = realm && Readable(realm + 4, 4) ? PD(realm + 4) : 0;
  if (const char* why = PtShape(realm, tree, from)) { Log("REFUSED %s (physics world 0x%08lX, realm 0x%08lX, tree 0x%08lX)", why, pw, realm, tree); return false; }
  if (const char* why = WorkersBusy()) { Log("REFUSED %s", why); return false; }
  g_job.realm = realm, g_job.tree = tree, g_job.root = root, g_job.from = from, g_job.fault = 0;
  memset(&g_job.r, 0, sizeof g_job.r);
  if (!g_ev) {
    g_rcVt[0] = aAddRef; g_rcVt[1] = aRelease; g_rcVt[2] = (DWORD)(DWORD_PTR)RcDtor; g_rcVt[3] = aQuery; g_rcVt[4] = (DWORD)(DWORD_PTR)RcRun;
    g_rc.vt = g_rcVt; g_rc.ref = 1;  // our own reference: EA's Release never reaches 0
    g_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!g_ev) { Log("REFUSED CreateEvent failed (%lu)", GetLastError()); return false; }
  }
  const double t0 = (double)GetTickCount64();
  ResetEvent(g_ev);
  InterlockedExchange(&g_state, 1);
  const BYTE posted = (BYTE)((DWORD(__fastcall*)(P, P, DWORD, DWORD))(DWORD_PTR)aDispatch)(&g_rc, 0, 0, 1);  // main, async
  LONG frame = (LONG)PD(kClock + 0x4C);
  double tFrame = t0;
  const char* where = "main";
  for (;;) {
    if (WaitForSingleObject(g_ev, 5) == WAIT_OBJECT_0 && g_state == 4) break;
    const double now = (double)GetTickCount64();
    const LONG f = (LONG)PD(kClock + 0x4C);
    if (f != frame) frame = f, tFrame = now;
    if (g_state == 2) continue;  // running on the main thread: wait for it
    const bool frozen = now - tFrame >= 200, late = now - t0 >= 5000;
    if (!frozen && !late) continue;
    if (InterlockedCompareExchange(&g_state, 3, 1) != 1) continue;  // it just started on the main thread
    if (late || !posted) { Log("REFUSED the main thread did not take the job in %.0f ms (posted %d); nothing written", now - t0, posted); return false; }
    where = "sim (main frame frozen, taken as waiting on the sim thread)";
    RunBody();
    break;
  }
  const PtResult& r = g_job.r;
  if (g_job.fault) { Log("FAULT 0x%08lX during the rebuild on %s: the physics tree may be damaged; do not save", (DWORD)g_job.fault, where); return false; }
  if (r.refused) { Log("REFUSED %s", r.refused); return false; }
  Log("root %g -> %g on %s in %.0f ms: shapes %d, in the tree %d before, %d after; inserted %d, rejected %d, past %g m re-inserted %d; "
      "drops %d -> %d, levels %d", from, root, where, (double)GetTickCount64() - t0, r.n, r.inBefore, r.inAfter, r.inserted, r.rejected, from, r.past,
      r.dropsBefore, r.dropsAfter, r.levels);
  if (r.rolledBack) {
    Log("ROLLBACK %d shapes left the tree or levels %d != 11: old root %g back, %d of %d shapes in again: %s", r.lost, r.levels, from, r.restored, r.inBefore,
        r.rollbackOk ? "rollback verified" : "ROLLBACK DIFFERS: the physics tree may be damaged; do not save");
    return false;
  }
  return true;
}

// ---- offline self-check on fake memory: rundll32 atlas.asi,AtlasSelfCheckPhysics ----

static const int kFakeShapes = 12;
static DWORD g_fTree[0x60 / 4];
static DWORD g_fRealm[4];
static DWORD g_fVec[kFakeShapes];
static BYTE g_fShape[kFakeShapes][0x50];
static DWORD g_fRoot[0x30 / 4];
static int g_fLoseAt = -1;  // index of a shape the fake insert refuses whatever the root (forces a rollback)
static DWORD F(const void* p) { return (DWORD)(DWORD_PTR)p; }
static void FakeReset(DWORD tree, float root) {
  for (int i = 0; i < kFakeShapes; i++) PD(F(g_fShape[i]) + 0x48) = 0;
  PF(tree + 0xC) = root; PF(tree + 0x10) = root * root;
  PF(PD(tree + 8) + 0x20) = PF(PD(tree + 8) + 0x24) = root * 0.5f;
  for (int i = 0; i < 11; i++) { const DWORD e = PD(tree + 0x1C); if (e < PD(tree + 0x20)) { PF(e) = root * 1.5f / (float)(2 << i); PD(tree + 0x1C) = e + 4; } }
}
static void FakeInsert(DWORD tree, DWORD s) {
  const float x = PF(s + 0x10), z = PF(s + 0x18), r = PF(tree + 0xC);
  const bool lose = g_fLoseAt >= 0 && s == F(g_fShape[g_fLoseAt]) && r != 4096.0f;
  if (x < 0 || z < 0 || x >= r || z >= r || lose) { PD(tree + 0x14) += 1; return; }
  PD(s + 0x48) = 0xE0000000 | (DWORD)(s & 0xFFFF);
}
static void FakeBuild() {
  memset(g_fTree, 0, sizeof g_fTree); memset(g_fShape, 0, sizeof g_fShape);
  const DWORD t = F(g_fTree);
  PD(t) = kTreeVt; PD(t + 8) = F(g_fRoot);
  PD(t + 0x18) = t + 0x2C; PD(t + 0x1C) = t + 0x2C; PD(t + 0x20) = t + 0x58;
  g_fRealm[1] = t; g_fRealm[2] = F(g_fVec); g_fRealm[3] = F(g_fVec + kFakeShapes);
  for (int i = 0; i < kFakeShapes; i++) {
    g_fVec[i] = F(g_fShape[i]);
    PF(F(g_fShape[i]) + 0x10) = i < 8 ? 100.0f + 400.0f * i : 4096.0f + 500.0f * (i - 8);  // 4 shapes past 4096 m
    PF(F(g_fShape[i]) + 0x18) = 1000.0f;
  }
  FakeReset(t, 4096.0f);  // the game's state at the gate: built with a 4096 root, the four far shapes rejected
  for (int i = 0; i < kFakeShapes; i++) FakeInsert(t, F(g_fShape[i]));
}
#pragma comment(linker, "/EXPORT:AtlasSelfCheckPhysics=_AtlasSelfCheckPhysics@16")
extern "C" void CALLBACK AtlasSelfCheckPhysics(HWND, HINSTANCE, LPSTR, int) {
  int n = 0, fail = 0;
  auto chk = [&](bool c, const char* what) { n++; if (!c) { fail++; Log("self-check FAIL %s", what); } };
  const DWORD t = F(g_fTree), realm = F(g_fRealm);
  PtResult r;
  // 1: rebuild to 8192 m
  g_fLoseAt = -1; FakeBuild();
  chk(PtShape(realm, t, 4096.0f) == NULL, "shape of a fresh 4096 tree accepted");
  chk((int)PD(t + 0x14) == 4, "fake game state: 4 far shapes dropped at 4096");
  PtCore(realm, t, 8192.0f, 4096.0f, FakeReset, FakeInsert, &r);
  chk(r.n == 12 && r.inBefore == 8 && r.inAfter == 12, "all 12 shapes in the 8192 tree");
  chk(r.inserted == 12 && r.rejected == 0 && r.past == 4 && r.lost == 0, "inserted 12, rejected 0, 4 past 4096 m");
  chk(r.levels == 11 && PF(t + 0xC) == 8192.0f && PF(PD(t + 0x18)) == 8192.0f * 1.5f / 2.0f, "11 levels from the 8192 root, vector truncated first");
  chk(!r.rolledBack && r.dropsBefore == 4 && r.dropsAfter == 4, "no rollback, drop count unchanged");
  chk(PtShape(realm, t, 4096.0f) != NULL, "a tree no longer at 4096 is refused by the shape check");
  // 2: without the truncation the levels would spill: the guard sees a vector of the wrong length
  FakeBuild(); PD(t + 0x1C) = PD(t + 0x18) + 0x28;
  chk(PtShape(realm, t, 4096.0f) != NULL, "level vector not holding 11 levels refused");
  // 3: wrong vtable, wrong root, heap vector
  FakeBuild(); PD(t) = 0x12345678; chk(PtShape(realm, t, 4096.0f) != NULL, "wrong vtable refused");
  FakeBuild(); PF(t + 0xC) = 2048.0f; chk(PtShape(realm, t, 4096.0f) != NULL, "root not 4096 refused");
  FakeBuild(); PD(t + 0x20) = PD(t + 0x20) + 4; chk(PtShape(realm, t, 4096.0f) != NULL, "vector capacity not the inline buffer refused");
  // 4: a shape that was in the tree is lost by the new root: rollback to 4096 with exactly the old set
  FakeBuild(); g_fLoseAt = 3;
  PtCore(realm, t, 8192.0f, 4096.0f, FakeReset, FakeInsert, &r);
  chk(r.lost == 1 && r.rolledBack && r.rollbackOk && r.restored == 8, "lost shape: rollback verified, 8 old shapes back");
  chk(PF(t + 0xC) == 4096.0f && PD(t + 0x1C) - PD(t + 0x18) == 0x2C, "rollback: root 4096, 11 levels");
  int outside = 0; for (int i = 8; i < 12; i++) outside += PD(F(g_fShape[i]) + 0x48) != 0;
  chk(outside == 0, "rollback: the far shapes are out again, as before the rebuild");
  g_fLoseAt = -1;
  Log("self-check %s (%d checks, %d failed)", fail ? "FAIL" : "PASS", n, fail);
}
