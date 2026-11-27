// Native half of the houseboat guards (docs/057 §6 HB-0..HB-2). Reads [Houseboat] from atlas.ini and registers three
// internal calls for the script half (mods/atlas/src/Houseboat.cs), group 14:
//   Atlas.HouseboatNative::Switch(string) -> ShownPos, HullGuard, StripCheck, Verbose or Version as read; -1 other names
//   Atlas.HouseboatNative::Log(string)    -> one line in atlas.log
//   Atlas.HouseboatNative::Strip(int)     -> 0 WM+0xB4 (min x), 1 WM+0xBC (max x), 2 WM+0xC0 (max z), 3 WM+0xC4 (strip
//                                            depth), 4 the physics root (0xFEFBCC, as patched); NaN when unreadable
// Registered whatever the switches say: ShownPos and HullGuard default to 1 (household guards that only refuse more), and
// the script half uses those defaults when this group is missing. Nothing here writes game memory.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>
#include <math.h>
#include "atlas_mem.h"
#include "atlas_icall.h"

#define HB_VERSION 1

static const DWORD kHbHostStamp = 0x52DEC247, kHbHostSize = 0x00E5A000;  // TS3W.exe Steam 1.67 (as freeze.cpp)
static const DWORD kHbWmPtr = 0x011ECBC4;                                  // WorldManager pointer (docs/022 §8.2)
static const DWORD kHbRootAddr = 0x00FEFBCC, kHbRootReader = 0x00682337;   // physics root, its one reader (atlas.cpp)
static const WORD kHbStripOff[4] = { 0xB4, 0xBC, 0xC0, 0xC4 };

static wchar_t g_hbDir[MAX_PATH];
static int g_hbShown = 1, g_hbHull = 1, g_hbStrip, g_hbVerbose;

static void HbLog(const char* fmt, ...) {
  wchar_t path[MAX_PATH]; _snwprintf(path, MAX_PATH, L"%satlas.log", g_hbDir); path[MAX_PATH - 1] = 0;
  FILE* f = _wfopen(path, L"a"); if (!f) return;
  va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
  fputc('\n', f); fclose(f);
}

static bool HbReadable(DWORD addr, SIZE_T n) { return AtlasReadable((DWORD_PTR)addr, n); }

// EA's MonoString is {vtable, length, UTF-16 at +8}; non-ASCII becomes '_'
static void HbStr(const void* ms, char* out, size_t cap) {
  out[0] = 0;
  if (!ms || !HbReadable((DWORD)(DWORD_PTR)ms, 8)) return;
  int n = *(const int*)((const BYTE*)ms + 4);
  if (n < 0 || n > 4096 || !HbReadable((DWORD)(DWORD_PTR)ms + 8, (SIZE_T)n * 2)) return;
  const wchar_t* w = (const wchar_t*)((const BYTE*)ms + 8);
  size_t i = 0;
  for (; i < (size_t)n && i + 1 < cap; i++) out[i] = w[i] >= 0x20 && w[i] < 0x7F ? (char)w[i] : '_';
  out[i] = 0;
}

static int HbSwitchByName(const char* s) {
  if (!strcmp(s, "ShownPos")) return g_hbShown;
  if (!strcmp(s, "HullGuard")) return g_hbHull;
  if (!strcmp(s, "StripCheck")) return g_hbStrip;
  if (!strcmp(s, "Verbose")) return g_hbVerbose;
  if (!strcmp(s, "Version")) return HB_VERSION;
  return -1;
}
static int __cdecl IcHbSwitch(const void* name) { char s[64]; HbStr(name, s, sizeof s); return HbSwitchByName(s); }
static void __cdecl IcHbLog(const void* line) { char s[1024]; HbStr(line, s, sizeof s); HbLog("%s", s); }

// wm / reader / root are parameters so the self-check can run it on fake memory
static float HbStripAt(int i, DWORD wmPtr, DWORD reader, DWORD root) {
  float nan = (float)NAN;
  if (i >= 0 && i < 4) {
    if (!HbReadable(wmPtr, 4)) return nan;
    DWORD wm = *(const DWORD*)(DWORD_PTR)wmPtr;
    if (!wm || !HbReadable(wm + kHbStripOff[i], 4)) return nan;
    return *(const float*)(DWORD_PTR)(wm + kHbStripOff[i]);
  }
  if (i == 4) {
    if (!HbReadable(reader + 2, 4) || *(const DWORD*)(DWORD_PTR)(reader + 2) != root || !HbReadable(root, 4)) return nan;
    return *(const float*)(DWORD_PTR)root;
  }
  return nan;
}
static float __cdecl IcHbStrip(int i) { return HbStripAt(i, kHbWmPtr, kHbRootReader, kHbRootAddr); }

static DWORD WINAPI HbBoot(LPVOID) {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_hbDir); ini[MAX_PATH - 1] = 0;
  g_hbShown = (int)GetPrivateProfileIntW(L"Houseboat", L"ShownPos", 1, ini);
  g_hbHull = (int)GetPrivateProfileIntW(L"Houseboat", L"HullGuard", 1, ini);
  g_hbStrip = (int)GetPrivateProfileIntW(L"Houseboat", L"StripCheck", 0, ini);
  g_hbVerbose = (int)GetPrivateProfileIntW(L"Houseboat", L"Verbose", 0, ini);
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (stamp != kHbHostStamp || size != kHbHostSize) { HbLog("atlas:houseboat SKIP not-steam-1.67 (link stamp 0x%08X, image size 0x%08X); script guards keep their defaults", stamp, size); return 0; }
  static const AtlasIcall kIcs[] = { { "Atlas.HouseboatNative::Switch", (const void*)IcHbSwitch }, { "Atlas.HouseboatNative::Log", (const void*)IcHbLog },
                                     { "Atlas.HouseboatNative::Strip", (const void*)IcHbStrip } };
  if (!AtlasIcallsAdd(kIcGroupHouseboat, "houseboat", kIcs, 3)) { HbLog("atlas:houseboat internal calls not registered; script guards keep their defaults"); return 0; }
  HbLog("atlas:houseboat native %d (ShownPos=%d, HullGuard=%d, StripCheck=%d, Verbose=%d), 3 internal calls registered", HB_VERSION, g_hbShown, g_hbHull, g_hbStrip, g_hbVerbose);
  return 0;
}

// ---- offline self-check on fake memory: rundll32 atlas.asi,AtlasSelfCheckHouseboat ----
static void HbSelfCheck() {
  int checks = 0, fails = 0;
#define HB_CHECK(c, what) do { checks++; if (!(c)) { fails++; HbLog("atlas:houseboat self-check FAIL %s", what); } } while (0)
  static float fakeWm[0x100 / 4];
  static DWORD fakePtr;
  static BYTE fakeReader[8];
  static float fakeRoot = 16384.0f;
  fakeWm[0xB4 / 4] = 0.0f; fakeWm[0xBC / 4] = 8192.0f; fakeWm[0xC0 / 4] = 8192.0f; fakeWm[0xC4 / 4] = 2048.0f;
  fakePtr = (DWORD)(DWORD_PTR)fakeWm;
  DWORD rootAddr = (DWORD)(DWORD_PTR)&fakeRoot;
  memcpy(fakeReader + 2, &rootAddr, 4);
  DWORD p = (DWORD)(DWORD_PTR)&fakePtr, r = (DWORD)(DWORD_PTR)fakeReader;
  HB_CHECK(HbStripAt(0, p, r, rootAddr) == 0.0f, "min x read from WM+0xB4");
  HB_CHECK(HbStripAt(1, p, r, rootAddr) == 8192.0f, "max x read from WM+0xBC");
  HB_CHECK(HbStripAt(2, p, r, rootAddr) == 8192.0f, "max z read from WM+0xC0");
  HB_CHECK(HbStripAt(3, p, r, rootAddr) == 2048.0f, "strip depth read from WM+0xC4");
  HB_CHECK(HbStripAt(4, p, r, rootAddr) == 16384.0f, "physics root through its reader");
  HB_CHECK(isnan(HbStripAt(4, p, r, rootAddr + 4)), "root refused when the reader names another address");
  HB_CHECK(isnan(HbStripAt(5, p, r, rootAddr)), "index past the table is NaN");
  HB_CHECK(isnan(HbStripAt(-1, p, r, rootAddr)), "negative index is NaN");
  fakePtr = 0;
  HB_CHECK(isnan(HbStripAt(2, p, r, rootAddr)), "no world manager: NaN");
  HB_CHECK(isnan(HbStripAt(2, 0x10, r, rootAddr)), "unreadable WM pointer: NaN");
  g_hbShown = 1; g_hbHull = 0; g_hbStrip = 1; g_hbVerbose = 0;
  HB_CHECK(HbSwitchByName("ShownPos") == 1 && HbSwitchByName("HullGuard") == 0 && HbSwitchByName("StripCheck") == 1, "switch names map to their values");
  HB_CHECK(HbSwitchByName("Version") == HB_VERSION && HbSwitchByName("shownpos") == -1 && HbSwitchByName("") == -1, "version, case-sensitive names, unknown -1");
#undef HB_CHECK
  HbLog("atlas:houseboat self-check %s (%d checks, %d failed)", fails ? "FAIL" : "PASS", checks, fails);
}
#pragma comment(linker, "/EXPORT:AtlasSelfCheckHouseboat=_AtlasSelfCheckHouseboat@16")
extern "C" void CALLBACK AtlasSelfCheckHouseboat(HWND, HINSTANCE, LPSTR, int) { HbSelfCheck(); }

// Runs before DllMain; the thread starts after the loader lock is released (as pagedlots.cpp). Not a registry boot:
// nothing here patches the game, so it is not held by [PagedLots] Oop=1 (ReadyCore.Held leaves group 14 out).
static struct HbStarter {
  HbStarter() {
    HMODULE self = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&HbBoot, &self)) return;
    DWORD n = GetModuleFileNameW(self, g_hbDir, MAX_PATH);
    while (n && g_hbDir[n - 1] != L'\\') n--;
    if (!n) return;
    g_hbDir[n] = 0;
    HANDLE t = AtlasIcBoot(HbBoot);
    if (t) CloseHandle(t);
  }
} g_hbStarter;
