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
// writes nothing to the game. The chain is [verified] (docs/052 §1): the only builder path is 0xEC9CD0 -> 0x6E8360 (scene
// = [mgr+8]) -> 0x6E4770 (tree = [scene+0x2C]) -> 0x7057B0, which stores max - min at +0x30 and the depth at +0x60.
//
// B5 box (docs/052 §2): [WorldSize] SceneQuadTreeM / SceneQuadTreeDepth replace EA's DEFAULT box (used when no
// SceneQuadTree ini line is parsed): the movss at 0xEC9D23 is pointed at our own float instead of 0x10795A8 (2048.0, which
// has a second reader) and the depth immediate at 0xEC9D49 is set. Before app init only (scene manager [0x11D1860] null).
// [Diag] ConfigProbe=1 logs what EA's config lookup returns, to tell which ini file the game really reads.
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
#include "atlas_sites.h"

// 0.<minor>.<patch>, no feature tag (docs/031 §5.2): main bumps <patch> once per merged branch. Each feature keeps
// its own integer, all printed on the start line; queues read back the feature integer plus "atlas 0\.3\.\d+".
#define ATLAS_VERSION "0.3.21"
extern const int g_verP1, g_verLoadA, g_verW8192, g_verRings, g_verFz, g_verRb, g_verOop, g_verSeed, g_verBorn, g_verTp, g_verPp, g_verHp, g_verFd, g_verLr;  // pagedlots.cpp, loadera.inl,
                                                                    // world8192.cpp, rings.cpp, freeze.cpp, rebase.cpp, oop.cpp,
                                                                    // seedsims.cpp, fardesc.cpp

void World8192Install(const char* ini, DWORD stamp);  // world8192.cpp
void AtlasEditionLine();  // sites.cpp: "atlas: edition <Steam 1.67|EA 1.69>, sites n/m matched"

#define kRootAddr ATLAS_A(0x00FEFBCC)
#define kRootReader ATLAS_A(0x00682337)  // reader: 2 opcode bytes, then the address
// The physics world (verified 2026-11-26, capstone on Steam 1.67): set at 0x687397 when it is made, cleared at 0x686D94,
// read by the getter 0x686A90. Non-null = the physics tree is built: its root size can no longer change.
#define kPhysicsWorld ATLAS_A(0x011CF490)
#define kSceneMgrPtr ATLAS_A(0x011D1860)
#define kSceneMgrSetter ATLAS_A(0x006E8340)  // setter: 4 bytes, opcode A1, then the address
static FILE* g_log;
static char g_logPath[MAX_PATH];

// During start the file is open (g_log); later lines are appended with an open and close per line.
// Later lines go out as one WriteFile on a FILE_APPEND_DATA handle, as oop.cpp's: the CRT's "a" mode seeks to the end
// and then writes, so two threads could write at the same offset and one line overwrote the other (0.3.20 smoke log).
void AtlasLogV(const char* fmt, va_list a) {
  if (g_log) { vfprintf(g_log, fmt, a); fputc('\n', g_log); fflush(g_log); return; }
  if (!g_logPath[0]) return;
  char line[4096];
  int n = _vsnprintf(line, sizeof line - 2, fmt, a);
  if (n < 0 || n > (int)sizeof line - 2) n = (int)sizeof line - 2;
  line[n++] = '\n';
  HANDLE f = CreateFileA(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_ALWAYS, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return;
  DWORD put = 0;
  WriteFile(f, line, (DWORD)n, &put, NULL);
  CloseHandle(f);
}
static void Log(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }
const char* AtlasLogPath() { return g_logPath; }  // sites.cpp: the EA offline check reads back the runtime self-checks' lines

static bool Readable(DWORD addr, SIZE_T n) { return AtlasReadable((DWORD_PTR)addr, n); }  // atlas_mem.h: every region the range spans

static DWORD PhysicsWorld() { return Readable(kPhysicsWorld, 4) ? *(const volatile DWORD*)(DWORD_PTR)kPhysicsWorld : 0xFFFFFFFF; }

static volatile LONG g_regOnSim;          // 1: released by the region store on the sim thread (not in DllMain)
bool AtlasPhysicsRebuild(float root, float from);  // physrebuild.cpp (docs/039 §8.5)

// True: the root size was written.
extern "C" bool AtlasGatePhysicsRoot();
static bool PhysicsRoot(const char* ini) {
  if (AtlasEdition() == kAtlasEdEa169 && !AtlasGatePhysicsRoot()) return false;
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

static char g_ini[MAX_PATH];
static DWORD g_stamp;
static void ConfigProbe();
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
  if (ok && GetPrivateProfileIntA("Diag", "ConfigProbe", 0, g_ini)) ConfigProbe();
  return 0;
}

// ---- B5 box: EA's default scene quadtree box (docs/052 §2) ----

#define kBoxMovss ATLAS_A(0x00EC9D23)
#define kBoxDepth ATLAS_A(0x00EC9D49)
static const BYTE kBoxMovssWant[8] = { 0xF3, 0x0F, 0x10, 0x05, 0xA8, 0x95, 0x07, 0x01 };  // movss xmm0, [0x10795A8]
static const BYTE kBoxDepthWant[5] = { 0xBF, 0x06, 0x00, 0x00, 0x00 };                    // mov edi, 6
static float g_sceneBoxM;  // what the patched movss reads
static BYTE g_boxWantEa[8];                       // EA 1.69: the live movss after its shape matched (operand = EA's 2048.0)
static const BYTE* g_boxWant = kBoxMovssWant;     // the movss the patch expects and restores

static bool PutBytes(BYTE* at, const BYTE* b, int n) {
  DWORD old = 0;
  if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
  memcpy(at, b, n);
  VirtualProtect(at, n, old, &old);
  FlushInstructionCache(GetCurrentProcess(), at, n);
  return memcmp(at, b, n) == 0;
}
static int BoxDepthFor(int m) { int d = 6; for (int s = 2048; s < m && d < 10; s <<= 1) d++; return d; }  // capped at 10 (65536 m: 10, not 11)
// 0 written, 1 off, -1 refused (why says it; nothing written). Addresses as parameters so the self-check uses buffers.
static int SceneBoxPatch(BYTE* movss, BYTE* depthAt, float* cell, int m, int depth, bool made, const char** why) {
  if (!m && !depth) return 1;
  if (m < 2048 || m > 65536) { *why = "SceneQuadTreeM must be 2048 to 65536"; return -1; }
  if (!depth) depth = BoxDepthFor(m);
  if (depth < 1 || depth > 10) { *why = "SceneQuadTreeDepth must be 1 to 10"; return -1; }
  if (made) { *why = "scene manager already made: app init ran before this install (held by [PagedLots] Oop=1?)"; return -1; }
  if (!Readable((DWORD)(DWORD_PTR)movss, 8) || !Readable((DWORD)(DWORD_PTR)depthAt, 5) || memcmp(movss, g_boxWant, 8) || memcmp(depthAt, kBoxDepthWant, 5)) {
    *why = "not the expected bytes (other game version, or patched already)"; return -1;
  }
  *cell = (float)m;
  BYTE a[8], d[5]; const DWORD p = (DWORD)(DWORD_PTR)cell;
  memcpy(a, g_boxWant, 4); memcpy(a + 4, &p, 4);
  d[0] = 0xBF; memcpy(d + 1, &depth, 4);
  if (!PutBytes(depthAt, d, 5)) { PutBytes(depthAt, kBoxDepthWant, 5); *why = "depth write failed (rolled back)"; return -1; }
  if (!PutBytes(movss, a, 8)) { PutBytes(movss, g_boxWant, 8); PutBytes(depthAt, kBoxDepthWant, 5); *why = "box write failed (rolled back)"; return -1; }
  return 0;
}
static const char* g_boxFirstFail;  // named on the stand-down line
static bool SceneBoxSelfCheck() {
  AtlasSyntheticScope synth_;  // fakes are Steam-shaped: Steam rules on this thread for the check (atlas_sites.h)
  int checks = 0, fails = 0; g_boxFirstFail = NULL;
  auto ck = [&](bool ok, const char* what) { checks++; if (!ok) { fails++; if (!g_boxFirstFail) g_boxFirstFail = what; Log("scene box self-check: FAIL %s", what); } };
  BYTE mv[8], dp[5]; float cell = 0; const char* why = NULL;
  auto reset = [&]() { memcpy(mv, kBoxMovssWant, 8); memcpy(dp, kBoxDepthWant, 5); cell = 0; why = NULL; };
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 0, 0, false, &why) == 1 && !memcmp(mv, kBoxMovssWant, 8), "off: nothing written");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 4096, 0, false, &why) == 0 && cell == 4096.0f && dp[0] == 0xBF && *(int*)(dp + 1) == 7
              && !memcmp(mv, kBoxMovssWant, 4) && *(DWORD*)(mv + 4) == (DWORD)(DWORD_PTR)&cell, "4096: our float, depth 7");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 8192, 0, false, &why) == 0 && *(int*)(dp + 1) == 8, "8192: depth 8");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 8192, 9, false, &why) == 0 && *(int*)(dp + 1) == 9, "explicit depth wins");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 2048, 0, false, &why) == 0 && *(int*)(dp + 1) == 6, "2048: vanilla depth");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 32768, 0, false, &why) == 0 && *(int*)(dp + 1) == 10, "32768: depth 10");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 65536, 0, false, &why) == 0 && cell == 65536.0f && *(int*)(dp + 1) == 10, "65536: auto depth capped at 10, accepted");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 131072, 0, false, &why) == -1 && !memcmp(mv, kBoxMovssWant, 8), "above 65536 refused");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 1024, 0, false, &why) == -1 && !memcmp(mv, kBoxMovssWant, 8), "below 2048 refused");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 4096, 11, false, &why) == -1 && !memcmp(dp, kBoxDepthWant, 5), "depth 11 refused");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 4096, 0, true, &why) == -1 && !memcmp(mv, kBoxMovssWant, 8) && !memcmp(dp, kBoxDepthWant, 5), "scene manager made: refused");
  reset(); mv[7] = 0x02; ck(SceneBoxPatch(mv, dp, &cell, 4096, 0, false, &why) == -1 && dp[1] == 6 && cell == 0, "other bytes: refused, nothing written");
  reset(); ck(SceneBoxPatch(mv, dp, &cell, 4096, 0, false, &why) == 0 && SceneBoxPatch(mv, dp, &cell, 4096, 0, false, &why) == -1, "a second install is refused");
  Log("scene box self-check: %s (%d checks, %d failed)", fails ? "FAIL" : "PASS", checks, fails);
  return !fails;
}
#pragma comment(linker, "/EXPORT:AtlasSelfCheckSceneBox=_AtlasSelfCheckSceneBox@16")
extern "C" void CALLBACK AtlasSelfCheckSceneBox(HWND, HINSTANCE, LPSTR, int) { SceneBoxSelfCheck(); }

// Gates (atlas_sites.h): on EA 1.69 each install below asks its gate first; AtlasSelfCheckEa169 runs them on the image.
extern "C" bool AtlasGateSceneBox() {
  AtlasGate g; AtlasGateBegin(&g, "scene box", 0);
  AtlasGateShape(&g, 0x00EC9D23, 0, kBoxMovssWant, 8, "default box movss");
  AtlasGateShape(&g, 0x00EC9D49, 0, kBoxDepthWant, 5, "default depth mov edi, 6");
  static const BYTE kSetter[4] = { 0x60, 0x18, 0x1D, 0x01 };  // the setter's store operand: the scene manager global 0x11D1860
  AtlasGateShape(&g, 0x006E8340, 5, kSetter, 4, "scene manager setter");
  AtlasGateSite(&g, 0x011D1860, "scene manager global");
  return AtlasGateEnd(&g);
}
extern "C" bool AtlasGatePhysicsRoot() {
  AtlasGate g; AtlasGateBegin(&g, "physics root", 0);
  static const BYTE kReaderOp[4] = { 0xCC, 0xFB, 0xFE, 0x00 };  // the reader's operand: the root constant 0xFEFBCC
  AtlasGateShape(&g, 0x00682337, 2, kReaderOp, 4, "root size reader");
  AtlasGateSite(&g, 0x00FEFBCC, "root size constant");
  AtlasGateSite(&g, 0x011CF490, "physics world global");
  return AtlasGateEnd(&g);
}
static bool InstallSceneBox() {
  const int m = (int)GetPrivateProfileIntA("WorldSize", "SceneQuadTreeM", 0, g_ini), depth = (int)GetPrivateProfileIntA("WorldSize", "SceneQuadTreeDepth", 0, g_ini);
  if (!m && !depth) { Log("scene box: off (SceneQuadTreeM=0)"); return false; }
  if (!SceneBoxSelfCheck()) { Log("scene box: SKIP self-check failed (first: %s)", g_boxFirstFail); return false; }
  if (AtlasEdition() == kAtlasEdEa169) {  // after the self-check: it feeds buffers with the Steam bytes
    if (!AtlasGateSceneBox()) return false;
    if (!AtlasShapeLive(0x00EC9D23, 0, kBoxMovssWant, 8, g_boxWantEa)) { Log("scene box: SKIP movss shape differs on EA 1.69"); return false; }
    g_boxWant = g_boxWantEa;
  }
  DWORD ref = 0, mgr = 0;
  if (!Rd(kSceneMgrSetter + 5, &ref) || ref != kSceneMgrPtr || !Rd(kSceneMgrPtr, &mgr)) { Log("scene box: SKIP not the expected game image"); return false; }
  const char* why = NULL;
  const int r = SceneBoxPatch((BYTE*)(DWORD_PTR)kBoxMovss, (BYTE*)(DWORD_PTR)kBoxDepth, &g_sceneBoxM, m, depth, mgr != 0, &why);
  if (r != 0) { Log("scene box: SKIP %s (SceneQuadTreeM=%d, SceneQuadTreeDepth=%d)", why, m, depth); return false; }
  Log("scene box: default 2048 m depth 6 -> %g m depth %d at 0x%08lX / 0x%08lX, read back ok (an ini SceneQuadTree line still wins)",
      g_sceneBoxM, *(const int*)(DWORD_PTR)(kBoxDepth + 1), kBoxMovss, kBoxDepth);
  return true;
}

// ---- [Diag] ConfigProbe: what EA's own config lookup returns (docs/052 §3, §3.1) ----
// 0x58C380: thiscall(registry [0x11CDD00], section, key, const wchar_t** value), ret 0xC, al = found [verified]. The
// registry holds the local ini path (Default.local.ini, written there by 0x58BC00) as a string at +0x2C [verified].
// [0x11CDD00] lifetime [verified, docs/052 §3.1]: only the getter 0x58B880 and the setter 0x58B890 touch it. Set non-zero
// once, at 0x58B597 in the config init 0x58B440 (app init 0xECB600, call 0xECB83D, before the scene box site 0xEC9D23);
// cleared only at 0x58B3F6 in the teardown 0x58B310, which runs at shutdown (0xEC9B40 / app dtor 0xECA300). So it is
// live when this probe runs (after the scene quadtree exists); a null still gets its own SKIP line after a 30 s wait.
// The registry merges Default.ini, Default.local.ini, Sims3.ini, Sims3.local.ini (that order, 0x58D890) and then the
// command line (0x58CD70 "Config" [inferred]); it keeps no record of which file a value came from, so the source line
// re-reads those files and names the ones whose value matches what the registry returned.
typedef bool (__fastcall* CfgGetFn)(void* self, void* edx, const wchar_t* sec, const wchar_t* key, const wchar_t** out);
#define kCfgReg ATLAS_A(0x011CDD00)
#define kCfgGet ATLAS_A(0x0058C380)
static const BYTE kCfgGetWant[8] = { 0x83, 0xEC, 0x2C, 0x8B, 0x44, 0x24, 0x30, 0x53 };
// 0 = EA's getter, 1 = a jmp hook at its entry (called through: that is what the game sees), -1 image, -2 registry
// global unreadable, -3 registry null. why gets the SKIP text. Bytes as parameters so the self-check feeds buffers.
static int CfgProbeWhy(bool codeRead, const BYTE* code, bool regRead, DWORD reg, char* why, int cap) {
  why[0] = 0;
  if (!codeRead) { _snprintf(why, cap, "image: getter 0x%08lX not mapped", kCfgGet); why[cap - 1] = 0; return -1; }
  const bool ours = !memcmp(code, kCfgGetWant, 8), hook = !ours && code[0] == 0xE9;
  if (!ours && !hook) {
    _snprintf(why, cap, "image: bytes at 0x%08lX are %02X %02X %02X %02X %02X %02X %02X %02X, not EA's getter (other game version, or another patch)",
              kCfgGet, code[0], code[1], code[2], code[3], code[4], code[5], code[6], code[7]);
    why[cap - 1] = 0; return -1;
  }
  if (!regRead) { _snprintf(why, cap, "registry global 0x%08lX not readable", kCfgReg); why[cap - 1] = 0; return -2; }
  if (!reg) { _snprintf(why, cap, "null registry: [0x%08lX] is 0 (set at app init 0x0058B597, cleared at shutdown 0x0058B3F6)", kCfgReg); why[cap - 1] = 0; return -3; }
  return hook ? 1 : 0;
}
// Raw value into out (text for the line) and val (the string itself, empty when missing). Returns found.
static bool CfgValue(DWORD reg, const wchar_t* key, char* out, int cap, wchar_t* val = NULL, int vcap = 0) {
  const wchar_t* v = NULL; bool found = false;
  if (val) val[0] = 0;
  __try { found = ((CfgGetFn)(DWORD_PTR)kCfgGet)((void*)(DWORD_PTR)reg, NULL, L"Config", key, &v); }
  __except (EXCEPTION_EXECUTE_HANDLER) { _snprintf(out, cap, "fault"); out[cap - 1] = 0; return false; }
  if (!found) _snprintf(out, cap, "missing");
  else if (!v || !Readable((DWORD)(DWORD_PTR)v, 2)) _snprintf(out, cap, "found, value unreadable");
  else {
    _snprintf(out, cap, "\"%.60ls\"", v);
    if (val) { int i = 0; for (; i < vcap - 1 && Readable((DWORD)(DWORD_PTR)(v + i), 2) && v[i]; i++) val[i] = v[i]; val[i] = 0; }
  }
  out[cap - 1] = 0;
  return found;
}
static void CfgTrim(wchar_t* s) {
  wchar_t* a = s; while (*a == L' ' || *a == L'\t' || *a == L'"') a++;
  size_t n = wcslen(a); while (n && (a[n - 1] == L' ' || a[n - 1] == L'\t' || a[n - 1] == L'"' || a[n - 1] == L'\r')) n--;
  memmove(s, a, n * sizeof(wchar_t)); s[n] = 0;
}
// Which of files[] hold key, in which section, and which of them match regVal (NULL = the registry has no key). One
// text, appended to out. Win32's ini reader, not EA's: a value match is how the supplier is named [inferred per run].
static void CfgSource(const wchar_t* const* files, int n, const wchar_t* key, const wchar_t* regVal, char* out, int cap) {
  char sup[512] = "", list[1400] = ""; int supN = 0;
  wchar_t want[256] = L""; if (regVal) { wcsncpy(want, regVal, 255); want[255] = 0; CfgTrim(want); }
  for (int f = 0; f < n; f++) {
    char one[300]; size_t at = strlen(list);
    if (!files[f] || !files[f][0]) continue;
    if (GetFileAttributesW(files[f]) == INVALID_FILE_ATTRIBUTES) { _snprintf(one, sizeof one, "%s%ls not found", at ? " | " : "", files[f]); }
    else {
      static wchar_t secs[8192]; DWORD got = GetPrivateProfileSectionNamesW(secs, 8192, files[f]); int hits = 0;
      _snprintf(one, sizeof one, "%s%ls", at ? " | " : "", files[f]); one[sizeof one - 1] = 0;
      for (const wchar_t* s = secs; got && *s; s += wcslen(s) + 1) {
        wchar_t v[256]; v[0] = 0;
        GetPrivateProfileStringW(s, key, L"\x1", v, 256, files[f]);
        if (v[0] == 1) continue;  // key not in this section
        CfgTrim(v); hits++;
        size_t o = strlen(one); _snprintf(one + o, sizeof one - o, " [%ls]=\"%.40ls\"", s, v); one[sizeof one - 1] = 0;
        if (regVal && !_wcsicmp(s, L"Config") && !wcscmp(v, want)) {
          size_t so = strlen(sup); _snprintf(sup + so, sizeof sup - so, "%s%ls [Config]", supN ? " and " : "", files[f]); sup[sizeof sup - 1] = 0; supN++;
        }
      }
      if (!hits) { size_t o = strlen(one); _snprintf(one + o, sizeof one - o, " no key"); }
    }
    one[sizeof one - 1] = 0;
    strncat(list, one, sizeof list - strlen(list) - 1);
  }
  if (!regVal) _snprintf(out, cap, "source none (the registry has no [Config] %ls); files: %s", key, list);
  else if (!supN) _snprintf(out, cap, "source not one of these ini files (no [Config] value matches \"%.40ls\": command line, or a patch?); files: %s", want, list);
  else _snprintf(out, cap, "source %s (value match%s); files: %s", sup, supN > 1 ? ", the later one in load order wins" : "", list);
  out[cap - 1] = 0;
}
// (Addresses: Steam 1.67 TS3W.exe; EA 1.69 differs.) The four files 0x58B440 loads, all from one base folder: "%lsDefault.ini" (0xFCC448) and "%ls%ls.ini" (Sims3,
// 0xFCC404) take its folder argument, and the local folder (registry +0x2C, "%lsDefault.local.ini" 0xFCC41C) is a copy
// of that folder unless a LocalIni / gameplayscripts option names another (0x58B4AF..0x58B506) [verified in the
// disassembly]. The base is not the exe's folder: on Steam with every pack it is EP11\Game\Bin (2026-11-27 run, local
// ini there); EA 1.69 (0x7D15C0) takes the first Sims subkey with ProductID 1001. So: the local ini's folder; the exe folder only when the registry has no local path [inferred: no
// LocalIni option on our launch command lines].
static void CfgFiles(const wchar_t* exeBin, const wchar_t* local, wchar_t (*f)[MAX_PATH]) {
  wchar_t loc[MAX_PATH] = L"";
  if (local && local[0] && local[0] != L'?') { wcsncpy(loc, local, MAX_PATH - 1); loc[MAX_PATH - 1] = 0; wchar_t* sl = wcsrchr(loc, L'\\'); if (sl) sl[1] = 0; else loc[0] = 0; }
  const wchar_t* base = loc[0] ? loc : exeBin;
  _snwprintf(f[0], MAX_PATH, L"%lsDefault.ini", base); _snwprintf(f[1], MAX_PATH, L"%ls%ls", loc, loc[0] ? L"Default.local.ini" : L"");
  _snwprintf(f[2], MAX_PATH, L"%lsSims3.ini", base); _snwprintf(f[3], MAX_PATH, L"%ls%ls", loc, loc[0] ? L"Sims3.local.ini" : L"");
  for (int i = 0; i < 4; i++) f[i][MAX_PATH - 1] = 0;
}
extern "C" bool AtlasGateConfigProbe() {
  AtlasGate g; AtlasGateBegin(&g, "config probe", 0);
  AtlasGateShape(&g, 0x0058C380, 0, kCfgGetWant, 8, "config getter entry");
  AtlasGateSite(&g, 0x011CDD00, "config registry global");
  return AtlasGateEnd(&g);
}
static void ConfigProbe() {
  if (AtlasEdition() == kAtlasEdEa169 && !AtlasGateConfigProbe()) return;
  DWORD reg = 0; char why[200]; BYTE code[8] = { 0 };
  const bool codeRead = Readable(kCfgGet, 8);
  if (codeRead) memcpy(code, (const void*)(DWORD_PTR)kCfgGet, 8);
  int r = CfgProbeWhy(codeRead, code, Rd(kCfgReg, &reg), reg, why, sizeof why);
  for (int i = 0; r == -3 && i < 60; i++) { Sleep(500); r = CfgProbeWhy(codeRead, code, Rd(kCfgReg, &reg), reg, why, sizeof why); }
  if (r < 0) { Log("config probe: SKIP %s", why); return; }
  wchar_t local[MAX_PATH] = L"?"; DWORD b = 0;
  if (Rd(reg + 0x2C, &b) && b && Readable(b, 2)) { int i = 0; for (; i < MAX_PATH - 1 && Readable(b + i * 2, 2) && ((const wchar_t*)(DWORD_PTR)b)[i]; i++) local[i] = ((const wchar_t*)(DWORD_PTR)b)[i]; local[i] = 0; }
  char q[96], d[96], s[96]; wchar_t qv[256];
  const bool qFound = CfgValue(reg, L"SceneQuadTree", q, sizeof q, qv, 256);
  CfgValue(reg, L"InstalledWorldsSubdirName", d, sizeof d);   // Default.ini [Config] only
  CfgValue(reg, L"Stroller_MinimumPathLength", s, sizeof s);  // Sims3.ini [Config] only
  char via[40] = "";
  if (r == 1) { DWORD to = kCfgGet + 5 + *(const LONG*)(code + 1); _snprintf(via, sizeof via, "; via a hook (jmp 0x%08lX)", to); via[sizeof via - 1] = 0; }
  Log("config probe: [Config] SceneQuadTree %s; Default.ini key InstalledWorldsSubdirName %s; Sims3.ini key Stroller_MinimumPathLength %s; local ini %ls%s", q, d, s, local, via);
  if (!qFound) Log("config probe: SKIP missing key: the registry has no [Config] SceneQuadTree (EA keeps its default box)");
  wchar_t bin[MAX_PATH] = L"", f[4][MAX_PATH];
  DWORD n = GetModuleFileNameW(NULL, bin, MAX_PATH); wchar_t* sl = n ? wcsrchr(bin, L'\\') : NULL; if (sl) sl[1] = 0; else bin[0] = 0;
  CfgFiles(bin, local, f);
  const wchar_t* files[4] = { f[0], f[1], f[2], f[3] };
  static char src[2200];
  CfgSource(files, 4, L"SceneQuadTree", qFound && qv[0] ? qv : NULL, src, sizeof src);
  Log("config probe: SceneQuadTree %s", src);
}
static bool ConfigProbeSelfCheck() {
  int checks = 0, fails = 0; char why[200], out[2200];
  auto ck = [&](bool ok, const char* what) { checks++; if (!ok) { fails++; Log("config probe self-check: FAIL %s (%s)", what, out); } };
  BYTE c[8]; memcpy(c, kCfgGetWant, 8); out[0] = 0;
  ck(CfgProbeWhy(true, c, true, 0x1000, why, sizeof why) == 0 && !why[0], "EA's bytes, live registry: call");
  ck(CfgProbeWhy(false, c, true, 0x1000, why, sizeof why) == -1 && strstr(why, "not mapped"), "getter unmapped: image SKIP");
  c[2] = 0x30; ck(CfgProbeWhy(true, c, true, 0x1000, why, sizeof why) == -1 && strstr(why, "83 EC 30 8B") && strstr(why, "not EA's getter"), "other bytes: image SKIP names them");
  c[0] = 0xE9; ck(CfgProbeWhy(true, c, true, 0x1000, why, sizeof why) == 1, "jmp hook: called through");
  ck(CfgProbeWhy(true, c, true, 0, why, sizeof why) == -3 && strstr(why, "null registry"), "hooked, null registry: null SKIP");
  memcpy(c, kCfgGetWant, 8);
  ck(CfgProbeWhy(true, c, true, 0, why, sizeof why) == -3 && strstr(why, "null registry") && !strstr(why, "image"), "null registry: own SKIP, not image");
  ck(CfgProbeWhy(true, c, false, 0, why, sizeof why) == -2 && strstr(why, "not readable"), "registry global unreadable: own SKIP");
  // Source: four temp ini files in the load order.
  wchar_t dir[MAX_PATH], f[4][MAX_PATH]; GetTempPathW(MAX_PATH, dir);
  const wchar_t* nm[4] = { L"atlas-cp-Default.ini", L"atlas-cp-Default.local.ini", L"atlas-cp-Sims3.ini", L"atlas-cp-missing.ini" };
  for (int i = 0; i < 4; i++) { _snwprintf(f[i], MAX_PATH, L"%ls%ls", dir, nm[i]); f[i][MAX_PATH - 1] = 0; DeleteFileW(f[i]); }
  WritePrivateProfileStringW(L"Config", L"InstalledWorldsSubdirName", L"InstalledWorlds", f[0]);
  WritePrivateProfileStringW(L"Options", L"SceneQuadTree", L"1024,512,5", f[1]);
  WritePrivateProfileStringW(L"Config", L"SceneQuadTree", L"4096,512,7", f[2]);
  const wchar_t* files[4] = { f[0], f[1], f[2], f[3] };
  CfgSource(files, 4, L"SceneQuadTree", L"4096,512,7", out, sizeof out);
  ck(strstr(out, "source ") == out && strstr(out, "atlas-cp-Sims3.ini [Config] (value match)") && !strstr(out, "and "), "value in Sims3.ini [Config]: named as the source");
  ck(strstr(out, "atlas-cp-Default.ini no key") != NULL, "file without the key: no key");
  ck(strstr(out, "[Options]=\"1024,512,5\"") != NULL, "key in another section: listed with its section");
  ck(strstr(out, "atlas-cp-missing.ini not found") != NULL, "missing file: not found");
  CfgSource(files, 4, L"SceneQuadTree", L"\"4096,512,7\" ", out, sizeof out);
  ck(strstr(out, "atlas-cp-Sims3.ini [Config] (value match)") != NULL, "quotes and spaces trimmed before the match");
  CfgSource(files, 4, L"SceneQuadTree", L"8192,512,8", out, sizeof out);
  ck(strstr(out, "source not one of these ini files") == out, "no file matches the registry value: says so");
  CfgSource(files, 4, L"SceneQuadTree", NULL, out, sizeof out);
  ck(strstr(out, "source none (the registry has no [Config] SceneQuadTree)") == out, "registry has no key: source none");
  WritePrivateProfileStringW(L"Config", L"SceneQuadTree", L"4096,512,7", f[0]);
  CfgSource(files, 4, L"SceneQuadTree", L"4096,512,7", out, sizeof out);
  ck(strstr(out, "atlas-cp-Default.ini [Config] and ") && strstr(out, "atlas-cp-Sims3.ini [Config]") && strstr(out, "later one in load order wins"), "two files match: both named");
  for (int i = 0; i < 4; i++) DeleteFileW(f[i]);
  out[0] = 0;
  CfgFiles(L"X\\Game\\Bin\\", L"X\\EP11\\Game\\Bin\\Default.local.ini", f);
  ck(!wcscmp(f[0], L"X\\EP11\\Game\\Bin\\Default.ini") && !wcscmp(f[2], L"X\\EP11\\Game\\Bin\\Sims3.ini") && !wcscmp(f[3], L"X\\EP11\\Game\\Bin\\Sims3.local.ini"), "files: Default.ini and Sims3.ini from the local ini's folder, not the exe's");
  CfgFiles(L"X\\Game\\Bin\\", L"?", f);
  ck(!wcscmp(f[0], L"X\\Game\\Bin\\Default.ini") && !f[1][0], "files: no local path, the exe folder");
  Log("config probe self-check: %s (%d checks, %d failed)", fails ? "FAIL" : "PASS", checks, fails);
  return !fails;
}
#pragma comment(linker, "/EXPORT:AtlasSelfCheckConfigProbe=_AtlasSelfCheckConfigProbe@16")
extern "C" void CALLBACK AtlasSelfCheckConfigProbe(HWND, HINSTANCE, LPSTR, int) { ConfigProbeSelfCheck(); }

// Always-on script log: Atlas.AtlasNative::Log (mods/atlas/src/AtlasNative.cs) is registered whenever atlas.asi loads on
// Steam 1.67, whatever the switches say, so always-on script code (the save bracket) reaches atlas.log with every
// feature off. Rate limit: the first kLogFirst lines per code (first two words), then one notice and a count at each
// power of two. Registered through AtlasIcallsAdd (below), like every other group.
#define kLogScriptHostPP ATLAS_A(0x011EE514)
#define kLogAddIcall ATLAS_A(0x00E82550)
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
// Registered(100 + group): 1 when the group's own atlas.ini switch is on, read now. The script half fails closed on it: a
// save while born or the region store is wanted but not registered is refused (G-686). Groups without an entry, and an
// older atlas.asi (0 for every code >= 32), read as off: the vanilla path.
static int IcWanted(int group) {
  const char* key = group == kIcGroupOop ? "Oop" : group == kIcGroupBorn ? "BornPaged" : group == kIcGroupReader ? "OwnReader" : NULL;
  return key && GetPrivateProfileIntA("PagedLots", key, 0, g_ini) == 1 ? 1 : 0;
}
static int __cdecl IcRegistered(int group) {
  if (group >= 100 && group < 132) return IcWanted(group - 100);
  return group == 0 ? IcReady() : group > 0 && group < 32 ? (int)((g_icGroups >> group) & 1) : 0;
}
// Eight names of the same call: a missing internal call may be tried once per method (docs/031 §12), so the script half
// spends one name per try and can ask again when it asked before atlas.asi registered (AtlasNative.cs TryProbe).
static const char* const kIcProbeNames[8] = { "Atlas.AtlasNative::Registered", "Atlas.AtlasNative::Registered1", "Atlas.AtlasNative::Registered2",
  "Atlas.AtlasNative::Registered3", "Atlas.AtlasNative::Registered4", "Atlas.AtlasNative::Registered5", "Atlas.AtlasNative::Registered6",
  "Atlas.AtlasNative::Registered7" };

// The registration path every group uses: on EA 1.69 its two sites are gated once; a stand-down refuses every group.
extern "C" bool AtlasGateIcalls() {
  AtlasGate g; AtlasGateBegin(&g, "internal calls", 0);
  AtlasGateSite(&g, 0x011EE514, "script host global");
  AtlasGateSite(&g, 0x00E82550, "mono_add_internal_call");
  return AtlasGateEnd(&g);
}
static volatile LONG g_icGate;  // EA: 0 not asked, 1 passed, 2 stood down
bool AtlasIcallsAdd(int group, const char* who, const AtlasIcall* ics, int n) {
  if (AtlasEdition() == kAtlasEdEa169) {
    if (!g_icGate) { AcquireSRWLockExclusive(&g_icLock); if (!g_icGate) g_icGate = AtlasGateIcalls() ? 1 : 2; ReleaseSRWLockExclusive(&g_icLock); }
    if (g_icGate != 1) { Log("atlas:icalls %s SKIP internal calls stood down on EA 1.69: %d internal calls not registered", who, n); return false; }
  }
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
  if (!AtlasEdition()) { Log("atlas:log SKIP not-steam-1.67, Atlas.AtlasNative::Log not registered"); return 0; }
  static const AtlasIcall kIcs[] = { { "Atlas.AtlasNative::Log", (const void*)IcAtlasLog } };
  if (!AtlasIcallsAdd(kIcGroupLog, "log", kIcs, 1)) return 0;
  Log("atlas:log native on, 1 internal call registered (Atlas.AtlasNative::Log)");
  return 0;
}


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
  ck(IcRegistered(100 + kIcGroupP1) == 0 && IcRegistered(100 + kIcGroupRings) == 0, "Registered(100+g): no switch entry = 0");
  ck(IcRegistered(100 + kIcGroupBorn) == (GetPrivateProfileIntA("PagedLots", "BornPaged", 0, g_ini) == 1 ? 1 : 0), "Registered(100+born) = [PagedLots] BornPaged");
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
  Log("atlas " ATLAS_VERSION " p1=%d loadA=%d w8192=%d rings=%d fz=%d rebase=%d oop=%d seed=%d born=%d tiles=%d paint=%d heights=%d fd=%d lr=%d built " __DATE__ " " __TIME__ ", %s link stamp 0x%08X",
      g_verP1, g_verLoadA, g_verW8192, g_verRings, g_verFz, g_verRb, g_verOop, g_verSeed, g_verBorn, g_verTp, g_verPp, g_verHp, g_verFd, g_verLr, name ? name + 1 : exe, stamp);
  strcpy(path + n - 3, "ini");
  strcpy(g_ini, path); g_stamp = stamp;
  AtlasEditionLine();
  Log("physics world [0x%08lX] = 0x%08lX at DllMain", kPhysicsWorld, PhysicsWorld());
  AtlasPatchRegister("physics-root", InstallPhysicsRoot);
  AtlasPatchRegister("scene-box", InstallSceneBox);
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
