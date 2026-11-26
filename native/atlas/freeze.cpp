// Native half of the frozen left-behind Sim hold (docs/022 §11.3, build FZ-1). Reads [Regions] from atlas.ini and,
// only with FreezeLeftBehind=1, registers two internal calls for the script half (mods/atlas/src/Freeze.cs):
//   Atlas.FreezeNative::Switch(string) -> the value read back for FreezeLeftBehind, Verbose or Version
//   Atlas.FreezeNative::Log(string)    -> one line in atlas.log
// Version 2 (docs/042): Switch also answers FrozenPark, ParkWaitMin and Placement (the frozen park, Park.cs), and with
// Placement=1 three more calls hold the RG-3 placement file
// <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<game guid>.place.jsonl (never in the .sims3):
//   Atlas.ParkNative::PlaceLen(string key)            -> file read into the native buffer: length, -1 none, -2 refused
//   Atlas.ParkNative::PlaceChar(int)                  -> one byte of it, -1 past the end
//   Atlas.ParkNative::PlaceWrite(string key, string)  -> written through a temp file and a rename: 0 ok, else a code
// key must be 16 lower-case hex digits (the game guid), so no path is built from script text.
// Everything else is managed. With the switch off nothing is registered, the script half's first call throws and it
// stays off (no method is swapped): it asks AtlasNative.Has(4) first, so it never calls a missing one.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>
#include "atlas_icall.h"

#define FZ_VERSION 3
extern const int g_verFz = FZ_VERSION;  // atlas.cpp start line

static const DWORD kFzHostStamp = 0x52DEC247, kFzHostSize = 0x00E5A000;  // TS3W.exe Steam 1.67 (same as pagedlots.cpp)
static const int kFzPlaceMax = 32768;  // ParkCore.kPlaceMaxBytes

static wchar_t g_fzDir[MAX_PATH], g_fzRoot[MAX_PATH];
static int g_fzOn, g_fzVerbose, g_fzPark, g_fzWait, g_fzPlace, g_fzLen;
static char g_fzBuf[kFzPlaceMax];

static void FzLog(const char* fmt, ...) {
  wchar_t path[MAX_PATH]; _snwprintf(path, MAX_PATH, L"%satlas.log", g_fzDir); path[MAX_PATH - 1] = 0;
  FILE* f = _wfopen(path, L"a"); if (!f) return;
  va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
  fputc('\n', f); fclose(f);
}

static bool FzReadable(DWORD addr, SIZE_T n) {
  MEMORY_BASIC_INFORMATION m;
  return VirtualQuery((void*)(DWORD_PTR)addr, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD))
      && (DWORD_PTR)addr + n <= (DWORD_PTR)m.BaseAddress + m.RegionSize;
}

// EA's MonoString is {vtable, length, UTF-16 at +8}; non-ASCII becomes '_'
static void FzStr(const void* ms, char* out, size_t cap) {
  out[0] = 0;
  if (!ms || !FzReadable((DWORD)(DWORD_PTR)ms, 8)) return;
  int n = *(const int*)((const BYTE*)ms + 4);
  if (n < 0 || n > 4096 || !FzReadable((DWORD)(DWORD_PTR)ms + 8, (SIZE_T)n * 2)) return;
  const wchar_t* w = (const wchar_t*)((const BYTE*)ms + 8);
  size_t i = 0;
  for (; i < (size_t)n && i + 1 < cap; i++) out[i] = w[i] >= 0x20 && w[i] < 0x7F ? (char)w[i] : '_';
  out[i] = 0;
}

static int __cdecl IcFzSwitch(const void* name) {
  char s[64]; FzStr(name, s, sizeof s);
  if (!strcmp(s, "FreezeLeftBehind")) return g_fzOn;
  if (!strcmp(s, "Verbose")) return g_fzVerbose;
  if (!strcmp(s, "FrozenPark")) return g_fzPark;
  if (!strcmp(s, "ParkWaitMin")) return g_fzWait;
  if (!strcmp(s, "Placement")) return g_fzPlace;
  if (!strcmp(s, "Version")) return FZ_VERSION;
  return -1;
}
static void __cdecl IcFzLog(const void* line) { char s[1024]; FzStr(line, s, sizeof s); FzLog("%s", s); }

// ---- RG-3 placement file (Placement=1) ----

// as FzStr, for text with newlines; the length, -1 when it does not fit
static int FzText(const void* ms, char* out, int cap) {
  out[0] = 0;
  if (!ms || !FzReadable((DWORD)(DWORD_PTR)ms, 8)) return -1;
  int n = *(const int*)((const BYTE*)ms + 4);
  if (n < 0 || n >= cap || !FzReadable((DWORD)(DWORD_PTR)ms + 8, (SIZE_T)n * 2)) return -1;
  const wchar_t* w = (const wchar_t*)((const BYTE*)ms + 8);
  for (int i = 0; i < n; i++) out[i] = (w[i] >= 0x20 && w[i] < 0x7F) || w[i] == L'\n' ? (char)w[i] : '_';
  out[n] = 0;
  return n;
}

// <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\ (as seedsims.cpp SdRoot: never creates the game folder)
static bool FzRoot() {
  if (g_fzRoot[0]) return true;
  wchar_t doc[MAX_PATH] = L""; DWORD cb = sizeof doc;
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders", L"Personal",
                   RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, doc, &cb) != ERROR_SUCCESS || !doc[0]) {
    if (!ExpandEnvironmentStringsW(L"%USERPROFILE%\\Documents", doc, MAX_PATH)) return false;
  }
  wchar_t p[MAX_PATH];
  if (_snwprintf(p, MAX_PATH, L"%s\\Electronic Arts\\The Sims 3", doc) < 0) return false;
  p[MAX_PATH - 1] = 0;
  if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) return false;
  wcscat(p, L"\\ts3native"); CreateDirectoryW(p, NULL);
  wcscat(p, L"\\atlas"); CreateDirectoryW(p, NULL);
  wcscat(p, L"\\");
  if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) return false;
  wcscpy(g_fzRoot, p);
  return true;
}

// key = ParkCore.PlaceKey: 16 lower-case hex digits (the game guid), '-', 8 (hash of the save id); anything else is refused
static bool FzPath(const void* keyStr, wchar_t* path) {
  char k[32];
  if (FzText(keyStr, k, sizeof k) != 25 || k[16] != '-') return false;
  for (int i = 0; i < 25; i++) if (i != 16 && !((k[i] >= '0' && k[i] <= '9') || (k[i] >= 'a' && k[i] <= 'f'))) return false;
  if (!FzRoot()) return false;
  return _snwprintf(path, MAX_PATH, L"%s%S.place.jsonl", g_fzRoot, k) > 0;
}

static int __cdecl IcFzPlaceLen(const void* key) {
  g_fzLen = 0;
  wchar_t path[MAX_PATH];
  if (!FzPath(key, path)) { FzLog("atlas:place SKIP read: key or folder refused"); return -2; }
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? -1 : -2;
  DWORD n = GetFileSize(f, NULL), got = 0;
  int rc = -2;
  if (n != INVALID_FILE_SIZE && n <= (DWORD)kFzPlaceMax && ReadFile(f, g_fzBuf, n, &got, NULL) && got == n) { g_fzLen = (int)n; rc = (int)n; }
  CloseHandle(f);
  return rc;
}
static int __cdecl IcFzPlaceChar(int i) { return i >= 0 && i < g_fzLen ? (unsigned char)g_fzBuf[i] : -1; }

static int __cdecl IcFzPlaceWrite(const void* key, const void* text) {
  wchar_t path[MAX_PATH], tmp[MAX_PATH];
  if (!FzPath(key, path)) return 1;
  static char body[kFzPlaceMax];
  int n = FzText(text, body, sizeof body);
  if (n <= 0) return 2;
  if (_snwprintf(tmp, MAX_PATH, L"%s.tmp", path) < 0) return 3;
  tmp[MAX_PATH - 1] = 0;
  HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return 4;
  DWORD put = 0;
  BOOL ok = WriteFile(f, body, (DWORD)n, &put, NULL) && put == (DWORD)n && FlushFileBuffers(f);
  CloseHandle(f);
  if (!ok) { DeleteFileW(tmp); return 5; }
  if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(tmp); return 6; }
  return 0;
}

// a save with nobody held: no file (and no temp file left)
static int __cdecl IcFzPlaceDelete(const void* key) {
  wchar_t path[MAX_PATH], tmp[MAX_PATH];
  if (!FzPath(key, path)) return 1;
  if (_snwprintf(tmp, MAX_PATH, L"%s.tmp", path) < 0) return 3;
  tmp[MAX_PATH - 1] = 0;
  DeleteFileW(tmp);
  if (!DeleteFileW(path) && GetLastError() != ERROR_FILE_NOT_FOUND) return 7;
  return 0;
}

// temp files a crash left between write and rename: removed at boot (the .place.jsonl itself is always whole)
static int FzSweepTmp() {
  if (!FzRoot()) return 0;
  wchar_t pat[MAX_PATH], f[MAX_PATH]; int n = 0;
  if (_snwprintf(pat, MAX_PATH, L"%s*.place.jsonl.tmp", g_fzRoot) < 0) return 0;
  WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
  if (h == INVALID_HANDLE_VALUE) return 0;
  do { if (_snwprintf(f, MAX_PATH, L"%s%s", g_fzRoot, fd.cFileName) > 0 && DeleteFileW(f)) n++; } while (FindNextFileW(h, &fd));
  FindClose(h);
  return n;
}

static DWORD WINAPI FzBoot(LPVOID) {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_fzDir); ini[MAX_PATH - 1] = 0;
  g_fzOn = (int)GetPrivateProfileIntW(L"Regions", L"FreezeLeftBehind", 0, ini);
  g_fzVerbose = (int)GetPrivateProfileIntW(L"Regions", L"Verbose", 0, ini);
  g_fzPark = (int)GetPrivateProfileIntW(L"Regions", L"FrozenPark", 0, ini);
  g_fzWait = (int)GetPrivateProfileIntW(L"Regions", L"ParkWaitMin", 60, ini);
  g_fzPlace = (int)GetPrivateProfileIntW(L"Regions", L"Placement", 0, ini);
  if (g_fzOn != 1) { FzLog("atlas:freeze off (FreezeLeftBehind=%d)", g_fzOn); return 0; }
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (stamp != kFzHostStamp || size != kFzHostSize) { FzLog("atlas:freeze SKIP not-steam-1.67 (link stamp 0x%08X, image size 0x%08X)", stamp, size); return 0; }
  // the script half asks at tuning time: AtlasIcallsAdd polls the script domain every 5 ms so the calls exist before the
  // tuning loader runs. Fail-safe when this thread loses the race: the script half asks AtlasNative.Has(4) first, sees no
  // flag and the feature stays off: nothing is swapped, no hold is possible, and the queue's required startup line fails.
  static const AtlasIcall kIcs[] = { { "Atlas.FreezeNative::Switch", (const void*)IcFzSwitch }, { "Atlas.FreezeNative::Log", (const void*)IcFzLog } };
  if (!AtlasIcallsAdd(kIcGroupFreeze, "freeze", kIcs, 2)) { FzLog("atlas:freeze SKIP internal calls not registered"); return 0; }
  int calls = 2;
  // the RG-3 placement file (docs/042): its own group, so Park.cs asks Has(8) before any of these
  static const AtlasIcall kPl[] = { { "Atlas.ParkNative::PlaceLen", (const void*)IcFzPlaceLen }, { "Atlas.ParkNative::PlaceChar", (const void*)IcFzPlaceChar },
                                    { "Atlas.ParkNative::PlaceWrite", (const void*)IcFzPlaceWrite }, { "Atlas.ParkNative::PlaceDelete", (const void*)IcFzPlaceDelete } };
  if (g_fzPlace == 1) {
    int swept = FzSweepTmp();
    if (swept > 0) FzLog("atlas:place swept %d temp files", swept);
    if (AtlasIcallsAdd(kIcGroupPlace, "place", kPl, 4)) calls += 4;
    else FzLog("atlas:freeze placement internal calls not registered (Placement stays off)");
  }
  FzLog("atlas:freeze native %d on (FreezeLeftBehind=1, Verbose=%d, FrozenPark=%d, Placement=%d), %d internal calls registered%s", FZ_VERSION, g_fzVerbose,
        g_fzPark, g_fzPlace, calls, g_fzPlace == 1 ? (FzRoot() ? ", placement folder ok" : ", placement folder MISSING") : "");
  return 0;
}

// patch registry (atlas.cpp, docs/025 §6.1): the boot thread starts when the registry is released ([PagedLots] Oop=0:
// in DllMain, as before; Oop=1: when the region store arms on the sim thread), never after a stand-down
typedef bool (*AtlasInstallFn)();
void AtlasPatchRegister(const char* name, AtlasInstallFn fn);
bool AtlasStartBoot(LPTHREAD_START_ROUTINE fn);
static bool FzInstall() { return AtlasStartBoot(FzBoot); }

static struct FzStarter {
  FzStarter() {
    HMODULE self = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&FzBoot, &self)) return;
    DWORD n = GetModuleFileNameW(self, g_fzDir, MAX_PATH);
    while (n && g_fzDir[n - 1] != L'\\') n--;
    if (!n) return;
    g_fzDir[n] = 0;
    AtlasPatchRegister("freeze", FzInstall);
  }
} g_fzStarter;
