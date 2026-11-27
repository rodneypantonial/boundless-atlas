// Native half of seed-only far Sims, phases P1-P4 (sims-3-modernization docs/361 §6.1). Reads [Regions] SeedSims, Verbose,
// SeedLooksBake, SeedShadow and SeedSave (P2-P4, default 0, read back only; the script half acts on them)
// from atlas.ini and, only with SeedSims=1, registers the internal calls of the script half (mods/atlas/src/SeedSims.cs):
//   Atlas.SeedNative::Switch(string)        -> SeedSims, Verbose, SeedLooksBake, SeedShadow, SeedSave or Version as read
//                                              back; -1 unknown name
//   Atlas.SeedNative::Log(string)           -> one line in atlas.log
//   Atlas.SeedNative::ReadLen(string key)   -> reads <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<key>.seed.jsonl
//                                              into a buffer: length, -1 no file, -2 refused (key, size, read error)
//   Atlas.SeedNative::ReadChar(int i)       -> byte i of that buffer, -1 out of range
//   Atlas.SeedNative::Write(string, string) -> the same file through <name>.tmp and a rename: 0 ok, else a step code
//   Atlas.SeedNative::NewSeed()             -> 64 bits from the OS random source (rand_s), never EA's streams
//   Atlas.SeedNative::Clean()               -> test use: deletes every <16 hex>.seed.jsonl in that folder, nothing else;
//                                              the number deleted, -1 folder missing
// The file holds a world seed and a stamp, nothing per Sim and nothing of the .sims3 (docs/361 §1.4). With the switch
// off nothing is registered, the script half's first call throws and it stays off. Steam 1.67 only (addresses as
// pagedlots.cpp / freeze.cpp).
#define _CRT_RAND_S
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <wchar.h>
#include "atlas_mem.h"
#include "atlas_icall.h"

#define SD_VERSION 2  // 2: P2-P4 switches
extern const int g_verSeed = SD_VERSION;  // atlas.cpp start line

static const DWORD kSdHostStamp = 0x52DEC247, kSdHostSize = 0x00E5A000;  // TS3W.exe Steam 1.67
static const int kSdMaxFile = 65536;                                      // SeedCore.kMaxFileBytes

static wchar_t g_sdDir[MAX_PATH], g_sdRoot[MAX_PATH];
static int g_sdOn, g_sdVerbose, g_sdLen, g_sdBake, g_sdShadow, g_sdSave;
static char g_sdBuf[kSdMaxFile];

// one writer for atlas.log (atlas.cpp AtlasLogV): an own "a" stream seeks to the end, then writes, and overwrote other
// lines at the same offset (main20j smoke 11-27: the rings start line lost its first 25 bytes to "atlas:fd off")
void AtlasLogV(const char* fmt, va_list a);
static void SdLog(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }

static bool SdReadable(DWORD addr, SIZE_T n) { return AtlasReadable((DWORD_PTR)addr, n); }  // atlas_mem.h: every region the range spans

// EA's MonoString is {vtable, length, UTF-16 at +8}; non-ASCII becomes '_'. Returns the length, -1 when it does not fit.
static int SdStr(const void* ms, char* out, int cap) {
  out[0] = 0;
  if (!ms || !SdReadable((DWORD)(DWORD_PTR)ms, 8)) return -1;
  int n = *(const int*)((const BYTE*)ms + 4);
  if (n < 0 || n >= cap || !SdReadable((DWORD)(DWORD_PTR)ms + 8, (SIZE_T)n * 2)) return -1;
  const wchar_t* w = (const wchar_t*)((const BYTE*)ms + 8);
  for (int i = 0; i < n; i++) out[i] = (w[i] >= 0x20 && w[i] < 0x7F) || w[i] == L'\n' ? (char)w[i] : '_';
  out[n] = 0;
  return n;
}

// <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\ (as pagedlots.cpp Root: shell folder value, never creates the game folder)
static bool SdRoot() {
  if (g_sdRoot[0]) return true;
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
  wcscpy(g_sdRoot, p);
  return true;
}

// the sidecar folder for other Atlas features (rebase window, docs/022 §8.8.12); false = no folder
bool AtlasSidecarDir(wchar_t* out) { if (!SdRoot()) return false; wcscpy(out, g_sdRoot); return true; }

// key = 16 lower-case hex digits (the game guid); anything else is refused, so no path can be built from script text
static bool SdPath(const void* keyStr, wchar_t* path) {
  char k[32];
  if (SdStr(keyStr, k, sizeof k) != 16) return false;
  for (int i = 0; i < 16; i++) if (!((k[i] >= '0' && k[i] <= '9') || (k[i] >= 'a' && k[i] <= 'f'))) return false;
  if (!SdRoot()) return false;
  return _snwprintf(path, MAX_PATH, L"%s%S.seed.jsonl", g_sdRoot, k) > 0;
}

static int __cdecl IcSdSwitch(const void* name) {
  char s[64]; SdStr(name, s, sizeof s);
  if (!strcmp(s, "SeedSims")) return g_sdOn;
  if (!strcmp(s, "Verbose")) return g_sdVerbose;
  if (!strcmp(s, "SeedLooksBake")) return g_sdBake;
  if (!strcmp(s, "SeedShadow")) return g_sdShadow;
  if (!strcmp(s, "SeedSave")) return g_sdSave;
  if (!strcmp(s, "Version")) return SD_VERSION;
  return -1;
}
static void __cdecl IcSdLog(const void* line) { char s[1024]; if (SdStr(line, s, sizeof s) < 0) strcpy(s, "atlas:seed (line too long)"); SdLog("%s", s); }

static int __cdecl IcSdReadLen(const void* key) {
  g_sdLen = 0;
  wchar_t path[MAX_PATH];
  if (!SdPath(key, path)) { SdLog("atlas:seed SKIP read: key or folder refused"); return -2; }
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? -1 : -2;
  DWORD n = GetFileSize(f, NULL), got = 0;
  int rc = -2;
  if (n != INVALID_FILE_SIZE && n <= (DWORD)kSdMaxFile && ReadFile(f, g_sdBuf, n, &got, NULL) && got == n) { g_sdLen = (int)n; rc = (int)n; }
  CloseHandle(f);
  return rc;
}
static int __cdecl IcSdReadChar(int i) { return i >= 0 && i < g_sdLen ? (unsigned char)g_sdBuf[i] : -1; }

static int __cdecl IcSdWrite(const void* key, const void* text) {
  wchar_t path[MAX_PATH], tmp[MAX_PATH];
  if (!SdPath(key, path)) return 1;
  static char body[kSdMaxFile];
  int n = SdStr(text, body, sizeof body);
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

static unsigned long long __cdecl IcSdNewSeed() {
  unsigned int a = 0, b = 0;
  if (rand_s(&a) || rand_s(&b)) { a = GetTickCount() ^ GetCurrentProcessId(); b = (unsigned int)GetCurrentThreadId() * 2654435761u; }
  return ((unsigned long long)a << 32) | b;
}

static int __cdecl IcSdClean() {
  if (!SdRoot()) return -1;
  wchar_t pat[MAX_PATH], f[MAX_PATH];
  if (_snwprintf(pat, MAX_PATH, L"%s*.seed.jsonl", g_sdRoot) < 0) return -1;
  pat[MAX_PATH - 1] = 0;
  WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(pat, &d);
  if (h == INVALID_HANDLE_VALUE) return 0;
  int n = 0;
  do {
    // exactly 16 lower-case hex digits + ".seed.jsonl" (27 characters), a plain file
    const wchar_t* c = d.cFileName; bool ok = wcslen(c) == 27 && !wcscmp(c + 16, L".seed.jsonl") && !(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    for (int i = 0; ok && i < 16; i++) ok = (c[i] >= L'0' && c[i] <= L'9') || (c[i] >= L'a' && c[i] <= L'f');
    if (ok && _snwprintf(f, MAX_PATH, L"%s%s", g_sdRoot, c) > 0 && DeleteFileW(f)) n++;
  } while (FindNextFileW(h, &d));
  FindClose(h);
  SdLog("atlas:seed clean: %d seed sidecar(s) deleted", n);
  return n;
}

static DWORD WINAPI SdBoot(LPVOID) {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_sdDir); ini[MAX_PATH - 1] = 0;
  g_sdOn = (int)GetPrivateProfileIntW(L"Regions", L"SeedSims", 0, ini);
  g_sdVerbose = (int)GetPrivateProfileIntW(L"Regions", L"Verbose", 0, ini);
  g_sdBake = (int)GetPrivateProfileIntW(L"Regions", L"SeedLooksBake", 0, ini);
  g_sdShadow = (int)GetPrivateProfileIntW(L"Regions", L"SeedShadow", 0, ini);
  g_sdSave = (int)GetPrivateProfileIntW(L"Regions", L"SeedSave", 0, ini);
  if (g_sdOn != 1) { SdLog("atlas:seed off (SeedSims=%d)", g_sdOn); return 0; }
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (stamp != kSdHostStamp || size != kSdHostSize) { SdLog("atlas:seed SKIP not-steam-1.67 (link stamp 0x%08X, image size 0x%08X)", stamp, size); return 0; }
  static const AtlasIcall kIcs[] = {
    { "Atlas.SeedNative::Switch", (const void*)IcSdSwitch }, { "Atlas.SeedNative::Log", (const void*)IcSdLog },
    { "Atlas.SeedNative::ReadLen", (const void*)IcSdReadLen }, { "Atlas.SeedNative::ReadChar", (const void*)IcSdReadChar },
    { "Atlas.SeedNative::Write", (const void*)IcSdWrite }, { "Atlas.SeedNative::NewSeed", (const void*)IcSdNewSeed },
    { "Atlas.SeedNative::Clean", (const void*)IcSdClean } };
  if (!AtlasIcallsAdd(kIcGroupSeed, "seed", kIcs, 7)) { SdLog("atlas:seed SKIP internal calls not registered"); return 0; }
  SdLog("atlas:seed native %d on (SeedSims=1, Verbose=%d), 7 internal calls registered, folder %s", SD_VERSION, g_sdVerbose, SdRoot() ? "ok" : "MISSING");
  SdLog("atlas:seed native switches SeedLooksBake=%d SeedShadow=%d SeedSave=%d", g_sdBake, g_sdShadow, g_sdSave);
  return 0;
}

// patch registry (atlas.cpp, docs/025 §6.1): the boot thread (7 internal calls with SeedSims=1) starts when the registry is
// released ([PagedLots] Oop=0: in DllMain, as before; Oop=1: when the region store arms on the sim thread), never after a
// stand-down (the script half then finds no calls and stays off)
typedef bool (*AtlasInstallFn)();
void AtlasPatchRegister(const char* name, AtlasInstallFn fn);
bool AtlasStartBoot(LPTHREAD_START_ROUTINE fn);
static bool SdInstall() { return AtlasStartBoot(SdBoot); }

static struct SdStarter {
  SdStarter() {
    HMODULE self = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&SdBoot, &self)) return;
    DWORD n = GetModuleFileNameW(self, g_sdDir, MAX_PATH);
    while (n && g_sdDir[n - 1] != L'\\') n--;
    if (!n) return;
    g_sdDir[n] = 0;
    AtlasPatchRegister("seed", SdInstall);
  }
} g_sdStarter;
