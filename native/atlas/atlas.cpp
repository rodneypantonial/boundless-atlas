// Boundless Atlas native module (package P0, docs/008 §2.1): world-size patches for TS3W.exe, applied in memory at
// process start. Nothing on disk is edited. Loaded as atlas.asi next to the game exe by the same ASI loader that
// loads the sims3-modernization module; it does not depend on that module.
//
// Switches: atlas.ini next to the asi, every switch off by default. Log: atlas.log next to the asi, rewritten at
// every start; the first line is the version line, then one line per patch (applied, off, or SKIP with the reason).
//
// B1 physics root (Steam 1.67 addresses, docs/006 row 2 [verified]): the physics loose quadtree is built with the
// f32 at 0xFEFBCC as its root size (4096.0, one reader at 0x682337). [WorldSize] PhysicsRootM=<metres> writes that
// float. Guards: the reader must still point at the constant and the constant must hold 4096.0 (so another game
// version or an already patched image is skipped, not written); the value must be a power of two (the tree halves
// it 10 times) from 4096 to 65536. Household Sims: not affected, the write changes no Sim behaviour and with the
// switch off nothing is written.
//
// [World8192] PhysicsRoot=1 (docs/026) is the same write with 8192; PhysicsRootM wins when both are set. The other
// [World8192] switches (Routing, PaintIndex) are in world8192.cpp.
//
// B5 read-back (docs/015 §5, read only): the renderer's scene quadtree is sized from the config key SceneQuadTree when
// the scene manager is made (0xEC9CD0). A helper thread waits for the scene manager pointer at 0x11D1860, follows
// [+8] -> [+0x2C] to the quadtree and logs its size (f32 at +0x30 / +0x34 / +0x38) and depth (int at +0x60) once. It
// writes nothing to the game. The pointer chain is [inferred] until the first job shows a sane line.
//
// Patch registry (docs/025 §6.1): every part of atlas.asi that changes the game (code, data, internal calls) registers
// its install with AtlasPatchRegister: physics root and W8192 (here), rings, freeze and rebase (their boot threads, from
// their static starters, AtlasStartBoot) and loader A (pagedlots.cpp). [PagedLots] Oop=0: DllMain releases the registry
// at once, so each install runs where it ran before (DllMain starts the boot threads, as the starters did; loader A on
// the paged-lots thread). Oop=1: held until the region store arms on the sim thread (oop.cpp, AtlasPatchesApply; the
// boot threads are then waited for, so their internal calls exist before the world loads), or never
// (AtlasPatchesRefuse at a stand-down). The region store's own client (oop.cpp) and the P1 probe calls are not in it:
// the store is what the gate decides, and every page-out / page-in asks the store's state (pagedlots.cpp). Nor is the
// always-on Atlas.AtlasNative::Log (AtlasNativeBoot below): it only writes atlas.log, and the save bracket and the
// store's own gate must be able to log a stand-down.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "atlas_mem.h"
#include "atlas_icall.h"

// 0.<minor>.<patch>, no feature tag (docs/031 §5.2): main bumps <patch> once per merged branch. Each feature keeps
// its own integer, all printed on the start line; queues read back the feature integer plus "atlas 0\.3\.\d+".
#define ATLAS_VERSION "0.3.15"
extern const int g_verP1, g_verLoadA, g_verW8192, g_verRings, g_verFz, g_verRb, g_verOop, g_verSeed, g_verBorn, g_verTp, g_verPp, g_verHp, g_verLr;  // pagedlots.cpp, loadera.inl,
                                                                    // world8192.cpp, rings.cpp, freeze.cpp, rebase.cpp, oop.cpp,
                                                                    // seedsims.cpp

void World8192Install(const char* ini, DWORD stamp);  // world8192.cpp

static const DWORD kRootAddr = 0x00FEFBCC, kRootReader = 0x00682337; // reader: 2 opcode bytes, then the address
// The physics world (verified 2026-11-26, capstone on Steam 1.67): set at 0x687397 when it is made, cleared at 0x686D94,
// read by the getter 0x686A90. Non-null = the physics tree is built: its root size can no longer change.
static const DWORD kPhysicsWorld = 0x011CF490;
static const DWORD kSceneMgrPtr = 0x011D1860, kSceneMgrSetter = 0x006E8340; // setter: 4 bytes, opcode A1, then the address
static FILE* g_log;
static char g_logPath[MAX_PATH];

// During start the file is open (g_log); later lines are appended with an open and close per line.
void AtlasLogV(const char* fmt, va_list a) {
  FILE* f = g_log ? g_log : g_logPath[0] ? fopen(g_logPath, "a") : NULL;
  if (!f) return;
  vfprintf(f, fmt, a); fputc('\n', f);
  if (f == g_log) fflush(f); else fclose(f);
}
static void Log(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }

static bool Readable(DWORD addr, SIZE_T n) { return AtlasReadable((DWORD_PTR)addr, n); }  // atlas_mem.h: every region the range spans

static DWORD PhysicsWorld() { return Readable(kPhysicsWorld, 4) ? *(const volatile DWORD*)(DWORD_PTR)kPhysicsWorld : 0xFFFFFFFF; }

static volatile LONG g_regOnSim;          // 1: released by the region store on the sim thread (not in DllMain)
bool AtlasPhysicsRebuild(float root, float from);  // physrebuild.cpp (docs/039 §8.5)

// True: the root size was written.
static bool PhysicsRoot(const char* ini) {
  int want = (int)GetPrivateProfileIntA("WorldSize", "PhysicsRootM", 0, ini);
  const char* by = "";
  if (!want && GetPrivateProfileIntA("World8192", "PhysicsRoot", 0, ini)) { want = 8192; by = ", [World8192] PhysicsRoot=1"; }
  DWORD ref = 0; float have = 0;
  if (!Readable(kRootReader + 2, 4) || !Readable(kRootAddr, 4)) { Log("physics root: SKIP address not mapped (PhysicsRootM=%d)", want); return false; }
  memcpy(&ref, (void*)(DWORD_PTR)(kRootReader + 2), 4); memcpy(&have, (void*)(DWORD_PTR)kRootAddr, 4);
  if (ref != kRootAddr || have != 4096.0f) { Log("physics root: SKIP not the expected game image (reader 0x%08X, value %g, PhysicsRootM=%d)", ref, have, want); return false; }
  if (want == 0) { Log("physics root: off (PhysicsRootM=0), 0x%08X holds %g", kRootAddr, have); return false; }
  if (want < 4096 || want > 65536 || (want & (want - 1))) { Log("physics root: SKIP PhysicsRootM=%d is not a power of two from 4096 to 65536", want); return false; }
  if (const DWORD pw = PhysicsWorld()) {
    // [WorldSize] PhysicsRebuild=1 (docs/039 §8.5): at the region store gate (registry released on the sim thread) the
    // built tree is rebuilt with the new root by EA's reset and insert; refused = the tree stays as it is (SKIP below)
    const int rebuild = (int)GetPrivateProfileIntA("WorldSize", "PhysicsRebuild", 0, ini);
    if (!rebuild || !g_regOnSim || !AtlasPhysicsRebuild((float)want, have)) {
      Log("physics root: SKIP tree already built (physics world 0x%08lX); PhysicsRootM=%d not written%s", pw, want,
          !rebuild ? " (PhysicsRebuild=0)" : !g_regOnSim ? " (not at the region store gate)" : " (rebuild refused)");
      return false;
    }
  }
  float v = (float)want; DWORD old = 0, bits = 0;
  if (!VirtualProtect((void*)(DWORD_PTR)kRootAddr, 4, PAGE_READWRITE, &old)) { Log("physics root: SKIP VirtualProtect failed (%lu)", GetLastError()); return false; }
  memcpy((void*)(DWORD_PTR)kRootAddr, &v, 4);
  VirtualProtect((void*)(DWORD_PTR)kRootAddr, 4, old, &old);
  memcpy(&bits, (void*)(DWORD_PTR)kRootAddr, 4);
  DWORD put = 0; memcpy(&put, &v, 4);
  Log("physics root: %g -> %d m at 0x%08X, read back 0x%08X%s%s", have, want, kRootAddr, bits, bits == put ? "" : " (READ-BACK DIFFERS)", by);
  return bits == put;
}

static bool Rd(DWORD addr, void* out) { if (!Readable(addr, 4)) return false; memcpy(out, (void*)(DWORD_PTR)addr, 4); return true; }

// One line, appended after the start-up lines: the scene quadtree the renderer built, or why it could not be read.
static DWORD WINAPI SceneQuadTree(LPVOID) {
  const char* why = "scene manager not made in 300 s";
  DWORD ref = 0, sm = 0, scene = 0, tree = 0; float sz[3] = { 0, 0, 0 }; int depth = 0; bool ok = false;
  if (!Rd(kSceneMgrSetter + 5, &ref) || ref != kSceneMgrPtr) why = "not the expected game image";
  else for (int i = 0; i < 600 && !ok; i++) {
    Sleep(500);
    if (!Rd(kSceneMgrPtr, &sm) || !sm) continue;
    if (!Rd(sm + 8, &scene) || !scene || !Rd(scene + 0x2C, &tree) || !tree) { why = "scene manager has no quadtree"; continue; }
    ok = Rd(tree + 0x30, &sz[0]) && Rd(tree + 0x34, &sz[1]) && Rd(tree + 0x38, &sz[2]) && Rd(tree + 0x60, &depth) && sz[0] > 0 && depth > 0;
    if (!ok) why = "quadtree fields not readable";
  }
  if (ok) Log("scene quadtree: root %g x %g x %g m, depth %d", sz[0], sz[1], sz[2], depth);  // appended
  else Log("scene quadtree: SKIP %s", why);
  return 0;
}

// Always-on script log: Atlas.AtlasNative::Log (mods/atlas/src/AtlasNative.cs) is registered whenever atlas.asi loads on
// Steam 1.67, whatever the switches say, so always-on script code (the save bracket) reaches atlas.log with every
// feature off. Rate limit: the first kLogFirst lines per code (first two words), then one notice and a count at each
// power of two. Registered through AtlasIcallsAdd (below), like every other group.
static const DWORD kLogHostStamp = 0x52DEC247, kLogHostSize = 0x00E5A000, kLogScriptHostPP = 0x011EE514, kLogAddIcall = 0x00E82550;
static const LONG kLogFirst = 20;
static struct { char key[48]; LONG n; } g_logKinds[32];
static CRITICAL_SECTION g_logCs;

static void __cdecl IcAtlasLog(const void* ms) {
  char s[1024]; s[0] = 0;
  int n = 0;
  if (Readable((DWORD)(DWORD_PTR)ms, 8)) {
    n = *(const int*)((const BYTE*)ms + 4);
    if (n < 0 || n > 4096 || !Readable((DWORD)(DWORD_PTR)ms + 8, (SIZE_T)n * 2)) n = 0;
  }
  const wchar_t* w = (const wchar_t*)((const BYTE*)ms + 8);
  int i = 0; for (; i < n && i < (int)sizeof s - 1; i++) s[i] = w[i] >= 0x20 && w[i] < 0x7F ? (char)w[i] : '_';
  s[i] = 0;
  char key[48]; int sp = 0, k = 0;
  for (const char* c = s; *c && k < 47; c++) { if (*c == ' ' && ++sp == 2) break; key[k++] = *c; }
  key[k] = 0;
  EnterCriticalSection(&g_logCs);
  int slot = 0; while (slot < 31 && g_logKinds[slot].key[0] && strcmp(g_logKinds[slot].key, key)) slot++; // slot 31 = shared overflow
  if (!g_logKinds[slot].key[0]) strcpy(g_logKinds[slot].key, key);
  LONG c = ++g_logKinds[slot].n;
  LeaveCriticalSection(&g_logCs);
  if (c <= kLogFirst) Log("%s", s);
  else if (!(c & (c - 1))) Log("atlas:log '%s': %ld lines so far, only the first %ld are written", g_logKinds[slot].key, (long)c, (long)kLogFirst);
}

// ---- internal calls (atlas_icall.h): one wait and one registration path for every feature ----
// The script domain, or 0 while Mono is not up. [0x11EE514] is the host object H (0xD7F360 stores it); its Mono state is
// the interface at H+8 ([0x11D4BBC] = H+8, 0xD7F37E), whose methods keep the domain at this+0xAC4: MonoScriptHost_Init
// 0xD7E560 (this = H+8, it passes H as [esi-8]) writes mono_interp_init's domain there at 0xD7E616, mono_array_new's
// caller 0xD710A0 reads it. So the domain is H+0xACC (verified, capstone on Steam 1.67). Up to 0.3.9 every wait read
// H+0xAC4, which nothing writes: the waits never ended and no Atlas internal call was ever registered in the game.
static DWORD ScriptDomain(DWORD* hostOut) {
  DWORD host = 0, dom = 0;
  if (Rd(kLogScriptHostPP, &host) && host) Rd(host + 8 + 0xAC4, &dom);
  *hostOut = host;
  return dom;
}
static SRWLOCK g_icLock = SRWLOCK_INIT;
static volatile LONG g_icGroups;  // bit per group: all its calls are registered
static bool g_icProbe;            // Atlas.AtlasNative::Registered is registered (under g_icLock)
static int IcReady();              // group 0: the registration-complete bits (after the patch registry below)
static int __cdecl IcRegistered(int group) { return group == 0 ? IcReady() : group > 0 && group < 32 ? (int)((g_icGroups >> group) & 1) : 0; }
// Eight names of the same call: a missing internal call may be tried once per method (docs/031 §12), so the script half
// spends one name per try and can ask again when it asked before atlas.asi registered (AtlasNative.cs TryProbe).
static const char* const kIcProbeNames[8] = { "Atlas.AtlasNative::Registered", "Atlas.AtlasNative::Registered1", "Atlas.AtlasNative::Registered2",
  "Atlas.AtlasNative::Registered3", "Atlas.AtlasNative::Registered4", "Atlas.AtlasNative::Registered5", "Atlas.AtlasNative::Registered6",
  "Atlas.AtlasNative::Registered7" };

bool AtlasIcallsAdd(int group, const char* who, const AtlasIcall* ics, int n) {
  typedef void(__cdecl* AddIcall)(const char*, const void*);
  const AddIcall add = (AddIcall)(DWORD_PTR)kLogAddIcall;
  const DWORD t0 = GetTickCount();
  DWORD host = 0, dom = 0, next = 10000;
  while (!(dom = ScriptDomain(&host))) {
    const DWORD ms = GetTickCount() - t0;
    if (ms >= 600000) { Log("atlas:icalls %s SKIP no script domain in 600 s (host 0x%08lX): %d internal calls not registered", who, host, n); return false; }
    if (ms >= next) { Log("atlas:icalls %s waiting %lu s: host [0x011EE514] = 0x%08lX, domain [host+0xACC] = 0", who, ms / 1000, host); next += 10000; }
    Sleep(5);
  }
  AcquireSRWLockExclusive(&g_icLock);
  if (!g_icProbe) { for (int i = 0; i < 8; i++) add(kIcProbeNames[i], (const void*)IcRegistered); g_icProbe = true; }  // before any group bit
  for (int i = 0; i < n; i++) add(ics[i].name, ics[i].fn);
  InterlockedOr(&g_icGroups, 1L << group);
  ReleaseSRWLockExclusive(&g_icLock);
  Log("atlas:icalls %s: %d registered %lu ms after start of wait (domain 0x%08lX), group %d flag set", who, n, GetTickCount() - t0, dom, group);
  return true;
}

static DWORD WINAPI AtlasNativeBoot(LPVOID) {
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  if (*(const DWORD*)(nt + 8) != kLogHostStamp || *(const DWORD*)(nt + 0x50) != kLogHostSize) { Log("atlas:log SKIP not-steam-1.67, Atlas.AtlasNative::Log not registered"); return 0; }
  static const AtlasIcall kIcs[] = { { "Atlas.AtlasNative::Log", (const void*)IcAtlasLog } };
  if (!AtlasIcallsAdd(kIcGroupLog, "log", kIcs, 1)) return 0;
  Log("atlas:log native on, 1 internal call registered (Atlas.AtlasNative::Log)");
  return 0;
}

static char g_ini[MAX_PATH];
static DWORD g_stamp;

// ---- patch registry ----
typedef bool (*AtlasInstallFn)();  // true: it changed the game; false: off, skipped or not this game (its own line says why)
static struct { const char* name; AtlasInstallFn fn; } g_installs[16];
static int g_nInstalls;
static SRWLOCK g_regLock = SRWLOCK_INIT;  // static zero init: usable from any static initializer or thread
static int g_regState;                    // 0 held, 1 released, 2 refused

static void RunInstall(const char* name, AtlasInstallFn fn, const char* when) {
  const bool did = fn();
  Log("patches: %s %s (%s)", name, did ? "installed" : "not installed", when);
}

// Every install of atlas.asi goes through here. Before the release it waits; after it, it runs at once on the caller's
// thread; after a refusal it never runs.
void AtlasPatchRegister(const char* name, AtlasInstallFn fn) {
  AcquireSRWLockExclusive(&g_regLock);
  const int st = g_regState;
  if (st == 0 && g_nInstalls < 16) g_installs[g_nInstalls++] = { name, fn };
  ReleaseSRWLockExclusive(&g_regLock);
  if (st == 1) RunInstall(name, fn, "registered after the release");
  else if (st == 2) Log("patches: %s not installed (the region store gate stood down)", name);
  else if (g_nInstalls >= 16) Log("patches: %s DROPPED, registry full (16)", name);
}

// ---- registration complete (Ready, docs/031 §16.2) ----
// Every thread that may register internal calls starts through AtlasIcBoot, which counts it before it starts and
// uncounts it when it returns (registered, off or SKIP: its own line says which). Registered(0) answers:
//   bit 0  no counted boot runs: the groups outside the registry (log, p1, born, reader, oop) are final
//   bit 1  bit 0, and the registry released every held install (their boots were counted) or stood down: all are final
// The script half waits for the bit a group needs before it takes the group as off (AtlasNative.Decided, ReadyCore.cs).
static volatile LONG g_icBoots;  // counted boot threads not yet returned
static volatile LONG g_regRan;   // 1: Release ran every held install, or the registry stood down
static int IcReadyBits(LONG boots, int regState, LONG regRan) { return boots > 0 ? 0 : 1 | (regState != 0 && regRan ? 2 : 0); }
static int IcReady() { return IcReadyBits(g_icBoots, g_regState, g_regRan); }
static DWORD WINAPI IcBootTramp(LPVOID fn) {
  const DWORD r = (reinterpret_cast<LPTHREAD_START_ROUTINE>(fn))(NULL);
  if (InterlockedDecrement(&g_icBoots) == 0) Log("atlas:icalls ready %d: groups 0x%04lX", IcReady(), (unsigned long)g_icGroups);
  return r;
}
HANDLE AtlasIcBoot(LPTHREAD_START_ROUTINE fn) {
  InterlockedIncrement(&g_icBoots);
  HANDLE t = CreateThread(NULL, 0, IcBootTramp, reinterpret_cast<LPVOID>(fn), 0, NULL);
  if (!t) InterlockedDecrement(&g_icBoots);
  return t;
}

// rundll32 atlas.asi,AtlasSelfCheckReady: the bit table, then three counted threads on this process's own counter
static HANDLE g_readyTestEv;
static DWORD WINAPI ReadyTestBoot(LPVOID) { WaitForSingleObject(g_readyTestEv, 5000); return 0; }
#pragma comment(linker, "/EXPORT:AtlasSelfCheckReady=_AtlasSelfCheckReady@16")
extern "C" void CALLBACK AtlasSelfCheckReady(HWND, HINSTANCE, LPSTR, int) {
  int checks = 0, fails = 0;
  auto ck = [&](bool ok, const char* what) { checks++; if (!ok) { fails++; Log("atlas:ready self-check FAIL %s", what); } };
  ck(IcReadyBits(1, 1, 1) == 0, "a running boot: nothing final");
  ck(IcReadyBits(0, 0, 0) == 1, "registry held: only bit 0");
  ck(IcReadyBits(0, 1, 0) == 1, "released, installs still running: only bit 0");
  ck(IcReadyBits(0, 1, 1) == 3, "released and ran: both bits");
  ck(IcReadyBits(0, 2, 1) == 3, "stood down: both bits");
  ck(IcReadyBits(0, 2, 0) == 1, "refused flag without regRan: only bit 0");
  for (int i = 0; i < 200 && g_icBoots; i++) Sleep(10);  // rundll32 starters (off: they return at once)
  ck(g_icBoots == 0, "starters returned before the test");
  HANDLE ev = g_readyTestEv = CreateEventA(NULL, TRUE, FALSE, NULL), t[3];
  for (int i = 0; i < 3; i++) t[i] = AtlasIcBoot(ReadyTestBoot);
  ck(t[0] && t[1] && t[2] && g_icBoots == 3, "three boots counted before they run");
  ck((IcRegistered(0) & 1) == 0, "Registered(0) not ready while they run");
  SetEvent(ev);
  WaitForMultipleObjects(3, t, TRUE, 5000);
  for (int i = 0; i < 100 && g_icBoots; i++) Sleep(10);
  ck(g_icBoots == 0 && (IcRegistered(0) & 1) == 1, "Registered(0) bit 0 once they returned");
  ck(IcRegistered(0) == IcReadyBits(0, g_regState, g_regRan), "Registered(0) = the bit table");
  ck(IcRegistered(-1) == 0 && IcRegistered(32) == 0, "out-of-range group = 0");
  for (int i = 0; i < 3; i++) if (t[i]) CloseHandle(t[i]);
  CloseHandle(ev);
  Log("atlas:ready self-check %s (%d checks, %d failed)", fails ? "FAIL" : "PASS", checks, fails);
}

// A boot thread as an install. Released in DllMain it only starts (it runs once the loader lock is released, as from
// the starter before); released on the sim thread it is waited for up to 10 s, so its internal calls are in before the
// world loads (the script host exists by then, so the boot's wait for it ends at once).
bool AtlasStartBoot(LPTHREAD_START_ROUTINE fn) {
  HANDLE t = AtlasIcBoot(fn);
  if (!t) { Log("patches: FAULT step=boot CreateThread failed (error %lu)", GetLastError()); return false; }
  if (g_regOnSim && WaitForSingleObject(t, 10000) != WAIT_OBJECT_0) Log("patches: a boot thread still runs after 10 s on the sim thread: going on without it");
  CloseHandle(t);
  return true;
}

// Releases the registry once: every held install runs now, on this thread, in registration order.
static void Release(bool onSim) {
  AcquireSRWLockExclusive(&g_regLock);
  const bool first = g_regState == 0;
  if (first) g_regState = 1;
  ReleaseSRWLockExclusive(&g_regLock);
  if (!first) return;
  g_regOnSim = onSim;
  Log("patches: release of %d installs; physics world [0x%08lX] = 0x%08lX at apply", g_nInstalls, kPhysicsWorld, PhysicsWorld());
  for (int i = 0; i < g_nInstalls; i++) RunInstall(g_installs[i].name, g_installs[i].fn, "released");
  InterlockedExchange(&g_regRan, 1);  // every held boot is counted now: Ready bit 1 once they return
}
void AtlasPatchesApply() { Release(true); }  // oop.cpp, on the sim thread

// The gate stood down: nothing held runs, and nothing registered later.
void AtlasPatchesRefuse(const char* why) {
  AcquireSRWLockExclusive(&g_regLock);
  const bool first = g_regState == 0;
  if (first) g_regState = 2;
  ReleaseSRWLockExclusive(&g_regLock);
  if (first) { InterlockedExchange(&g_regRan, 1); Log("patches: none of %d installs will run: %s", g_nInstalls, why); }
}

static bool InstallPhysicsRoot() { return PhysicsRoot(g_ini); }
bool AtlasTilePagerInstall(const char* ini);  // terrainpager.cpp (docs/044)
static bool InstallTilePager() { return AtlasTilePagerInstall(g_ini); }
bool AtlasPaintPagerInstall(const char* ini);  // paintpager.cpp (docs/044 TP-6)
static bool InstallPaintPager() { return AtlasPaintPagerInstall(g_ini); }
bool AtlasHeightPagerInstall(const char* ini);  // heightpager.cpp (docs/044 TP-5, §9)
static bool InstallHeightPager() { return AtlasHeightPagerInstall(g_ini); }
bool AtlasLongRouteInstall(const char* ini);  // longroute.cpp (docs/046 LR-2, LR-5)
static bool InstallLongRoute() { return AtlasLongRouteInstall(g_ini); }
// true when a W8192 switch is on (its own lines say which groups went in or why one was skipped)
static bool InstallWorld8192() {
  World8192Install(g_ini, g_stamp);
  return GetPrivateProfileIntA("World8192", "Routing", 0, g_ini) || GetPrivateProfileIntA("World8192", "PaintIndex", 0, g_ini);
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, LPVOID) {
  if (why != DLL_PROCESS_ATTACH) return TRUE;
  DisableThreadLibraryCalls(self);
  char path[MAX_PATH], exe[MAX_PATH] = "";
  DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
  if (n < 4 || n >= MAX_PATH) return TRUE;
  GetModuleFileNameA(NULL, exe, MAX_PATH);
  strcpy(path + n - 3, "log"); g_log = fopen(path, "w");
  // PE link stamp of the exe: tells the game build apart without reading the version resource
  DWORD stamp = 0; const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  if (img) stamp = *(const DWORD*)(img + *(const LONG*)(img + 0x3C) + 8);
  const char* name = strrchr(exe, '\\');
  Log("atlas " ATLAS_VERSION " p1=%d loadA=%d w8192=%d rings=%d fz=%d rebase=%d oop=%d seed=%d born=%d tiles=%d paint=%d heights=%d lr=%d built " __DATE__ " " __TIME__ ", %s link stamp 0x%08X",
      g_verP1, g_verLoadA, g_verW8192, g_verRings, g_verFz, g_verRb, g_verOop, g_verSeed, g_verBorn, g_verTp, g_verPp, g_verHp, g_verLr, name ? name + 1 : exe, stamp);
  strcpy(path + n - 3, "ini");
  strcpy(g_ini, path); g_stamp = stamp;
  Log("physics world [0x%08lX] = 0x%08lX at DllMain", kPhysicsWorld, PhysicsWorld());
  AtlasPatchRegister("physics-root", InstallPhysicsRoot);
  AtlasPatchRegister("w8192", InstallWorld8192);
  AtlasPatchRegister("terrain-pager", InstallTilePager);
  AtlasPatchRegister("paint-pager", InstallPaintPager);
  AtlasPatchRegister("height-pager", InstallHeightPager);
  AtlasPatchRegister("long-route", InstallLongRoute);
  // docs/025 §6.1: with the region store on, nothing is patched before its gate passes (oop.cpp calls AtlasPatchesApply)
  if (GetPrivateProfileIntA("PagedLots", "Oop", 0, path) == 1) Log("patches: held until the region store gate passes ([PagedLots] Oop=1)");
  else Release(false);
  if (g_log) { fclose(g_log); g_log = NULL; }
  strcpy(path + n - 3, "log"); strcpy(g_logPath, path);
  HANDLE t = CreateThread(NULL, 0, SceneQuadTree, NULL, 0, NULL); // runs once the loader lock is released; read only
  if (t) CloseHandle(t);
  InitializeCriticalSection(&g_logCs);
  t = AtlasIcBoot(AtlasNativeBoot);
  if (t) CloseHandle(t);
  return TRUE;
}
