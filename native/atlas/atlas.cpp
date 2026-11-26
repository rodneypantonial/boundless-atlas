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
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

// 0.<minor>.<patch>, no feature tag (docs/031 §5.2): main bumps <patch> once per merged branch. Each feature keeps
// its own integer, all printed on the start line; queues read back the feature integer plus "atlas 0\.3\.\d+".
#define ATLAS_VERSION "0.3.6"
extern const int g_verP1, g_verLoadA, g_verW8192, g_verRings, g_verFz, g_verRb;  // pagedlots.cpp, loadera.inl,
                                                                    // world8192.cpp, rings.cpp, freeze.cpp, rebase.cpp

void World8192Install(const char* ini, DWORD stamp);  // world8192.cpp

static const DWORD kRootAddr = 0x00FEFBCC, kRootReader = 0x00682337; // reader: 2 opcode bytes, then the address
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

static bool Readable(DWORD addr, SIZE_T n) {
  MEMORY_BASIC_INFORMATION m;
  return VirtualQuery((void*)(DWORD_PTR)addr, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD))
      && (DWORD_PTR)addr + n <= (DWORD_PTR)m.BaseAddress + m.RegionSize;
}

static void PhysicsRoot(const char* ini) {
  int want = (int)GetPrivateProfileIntA("WorldSize", "PhysicsRootM", 0, ini);
  const char* by = "";
  if (!want && GetPrivateProfileIntA("World8192", "PhysicsRoot", 0, ini)) { want = 8192; by = ", [World8192] PhysicsRoot=1"; }
  DWORD ref = 0; float have = 0;
  if (!Readable(kRootReader + 2, 4) || !Readable(kRootAddr, 4)) { Log("physics root: SKIP address not mapped (PhysicsRootM=%d)", want); return; }
  memcpy(&ref, (void*)(DWORD_PTR)(kRootReader + 2), 4); memcpy(&have, (void*)(DWORD_PTR)kRootAddr, 4);
  if (ref != kRootAddr || have != 4096.0f) { Log("physics root: SKIP not the expected game image (reader 0x%08X, value %g, PhysicsRootM=%d)", ref, have, want); return; }
  if (want == 0) { Log("physics root: off (PhysicsRootM=0), 0x%08X holds %g", kRootAddr, have); return; }
  if (want < 4096 || want > 65536 || (want & (want - 1))) { Log("physics root: SKIP PhysicsRootM=%d is not a power of two from 4096 to 65536", want); return; }
  float v = (float)want; DWORD old = 0, bits = 0;
  if (!VirtualProtect((void*)(DWORD_PTR)kRootAddr, 4, PAGE_READWRITE, &old)) { Log("physics root: SKIP VirtualProtect failed (%lu)", GetLastError()); return; }
  memcpy((void*)(DWORD_PTR)kRootAddr, &v, 4);
  VirtualProtect((void*)(DWORD_PTR)kRootAddr, 4, old, &old);
  memcpy(&bits, (void*)(DWORD_PTR)kRootAddr, 4);
  DWORD put = 0; memcpy(&put, &v, 4);
  Log("physics root: %g -> %d m at 0x%08X, read back 0x%08X%s%s", have, want, kRootAddr, bits, bits == put ? "" : " (READ-BACK DIFFERS)", by);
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
  Log("atlas " ATLAS_VERSION " p1=%d loadA=%d w8192=%d rings=%d fz=%d rebase=%d built " __DATE__ " " __TIME__ ", %s link stamp 0x%08X",
      g_verP1, g_verLoadA, g_verW8192, g_verRings, g_verFz, g_verRb, name ? name + 1 : exe, stamp);
  strcpy(path + n - 3, "ini");
  PhysicsRoot(path);
  World8192Install(path, stamp);
  if (g_log) { fclose(g_log); g_log = NULL; }
  strcpy(path + n - 3, "log"); strcpy(g_logPath, path);
  HANDLE t = CreateThread(NULL, 0, SceneQuadTree, NULL, 0, NULL); // runs once the loader lock is released; read only
  if (t) CloseHandle(t);
  return TRUE;
}
