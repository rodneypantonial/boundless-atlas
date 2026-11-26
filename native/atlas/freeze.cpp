// Native half of the frozen left-behind Sim hold (docs/022 §11.3, build FZ-1). Reads [Regions] from atlas.ini and,
// only with FreezeLeftBehind=1, registers two internal calls for the script half (mods/atlas/src/Freeze.cs):
//   Atlas.FreezeNative::Switch(string) -> the value read back for FreezeLeftBehind, Verbose or Version
//   Atlas.FreezeNative::Log(string)    -> one line in atlas.log
// Everything else is managed. With the switch off nothing is registered, the script half's first call throws and it
// stays off (no method is swapped).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>

#define FZ_VERSION 1
extern const int g_verFz = FZ_VERSION;  // atlas.cpp start line

static const DWORD kFzHostStamp = 0x52DEC247, kFzHostSize = 0x00E5A000;  // TS3W.exe Steam 1.67 (same as pagedlots.cpp)
static const DWORD kFzScriptHostPP = 0x011EE514, aFzAddIcall = 0x00E82550;

static wchar_t g_fzDir[MAX_PATH];
static int g_fzOn, g_fzVerbose;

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
  if (!strcmp(s, "Version")) return FZ_VERSION;
  return -1;
}
static void __cdecl IcFzLog(const void* line) { char s[1024]; FzStr(line, s, sizeof s); FzLog("%s", s); }

static DWORD WINAPI FzBoot(LPVOID) {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_fzDir); ini[MAX_PATH - 1] = 0;
  g_fzOn = (int)GetPrivateProfileIntW(L"Regions", L"FreezeLeftBehind", 0, ini);
  g_fzVerbose = (int)GetPrivateProfileIntW(L"Regions", L"Verbose", 0, ini);
  if (g_fzOn != 1) { FzLog("atlas:freeze off (FreezeLeftBehind=%d)", g_fzOn); return 0; }
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (stamp != kFzHostStamp || size != kFzHostSize) { FzLog("atlas:freeze SKIP not-steam-1.67 (link stamp 0x%08X, image size 0x%08X)", stamp, size); return 0; }
  // the script half asks at tuning time: poll the script domain often so the calls exist before the tuning loader runs.
  // Fail-safe when this thread loses the race: the script half's first Switch call throws MissingMethodException, Boot()
  // catches it and the feature stays off (the retry at app start may fail the same way, Mono can keep the failed lookup
  // in the call's wrapper): nothing is swapped, no hold is possible, and the queue's required startup line fails the job.
  for (int i = 0; ; i++, Sleep(5)) {
    DWORD host = *(DWORD*)(DWORD_PTR)kFzScriptHostPP;
    if (host && FzReadable(host + 0xAC4, 4) && *(DWORD*)(DWORD_PTR)(host + 0xAC4)) break;
    if (i == 120000) { FzLog("atlas:freeze SKIP no-script-host (600 s)"); return 0; }
  }
  typedef void(__cdecl* AddIcall)(const char*, const void*);
  ((AddIcall)(DWORD_PTR)aFzAddIcall)("Atlas.FreezeNative::Switch", (const void*)IcFzSwitch);
  ((AddIcall)(DWORD_PTR)aFzAddIcall)("Atlas.FreezeNative::Log", (const void*)IcFzLog);
  FzLog("atlas:freeze native %d on (FreezeLeftBehind=1, Verbose=%d), 2 internal calls registered", FZ_VERSION, g_fzVerbose);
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
