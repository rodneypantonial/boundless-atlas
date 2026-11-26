// Self-check of the far description store's host client (native/atlas/fardesc.cpp, protocol 5) against the real
// plugin code: an x86 build of atlas-oop.dll loaded in this process, reached through a stand-in of ApexOop_Call that
// can lose the host on demand. Checks: the store opens in the host, put / get / drop / scan / commit / Save As go
// there and land in the file store's layout, a host loss at a put and during a commit falls back with nothing lost,
// later calls and the next Begin run on the file store, Quit drops the host copy, Host=0 never asks the host.
// Usage: fdclient.exe <atlas-oop-x86.dll> <scratch dir>. Built and run by fd.ps1. No game, no Apex.
#define FD_SELFTEST 1
#include "../../atlas/fardesc.cpp"
#include <stdio.h>

bool AtlasIcallsAdd(int, const char*, const AtlasIcall*, int) { return true; }
void AtlasPatchRegister(const char*, AtlasInstallFn) {}
bool AtlasStartBoot(LPTHREAD_START_ROUTINE) { return true; }

struct FakeStr { void* vt; int len; wchar_t s[64]; };
struct FakeArr { void* vt; void* sync; void* bounds; unsigned int max; unsigned char d[700 << 10]; };

static int g_checks, g_fails;
static void Check(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; printf("FAIL %s\n", what); } }
static FakeStr Str(const char* a) { FakeStr s = {}; s.len = (int)strlen(a); for (int i = 0; i < s.len; i++) s.s[i] = (wchar_t)a[i]; return s; }

static ApexOopHandler g_h;
static unsigned char g_io[256 << 10];
static bool g_lost, g_hang;  // lost: the host ended; hang: it stops answering but goes on running
static int g_lostAfter = -1;  // >= 0: the host is lost after this many more calls
static long g_calls;
static uint32_t __cdecl FakeAbi() { return kApexOopAbi; }
static uint32_t __cdecl FakeHostState() { return kApexOopHostReady; }
static uint32_t __cdecl FakeService(uint32_t tag, ApexOopServiceInfo*) { return tag == kAtlsTag ? 16 : 0; }
static uint32_t __cdecl FakeCall(uint32_t svc, uint32_t op, uint32_t arg, const void* in, uint32_t inLen, void* out, uint32_t cap, uint32_t* outLen, uint32_t) {
  *outLen = 0;
  if (g_lostAfter == 0) {  // the host process ends: its fd thread stops at the next file (a dead process stops at once)
    g_lost = true, g_lostAfter = -1;
    AoFdIn q = {};
    uint32_t n = 0;
    memcpy(g_io, &q, sizeof q);
    g_h(kAoFdQuit, 1, g_io, sizeof q, &n);
    for (int i = 0; i < 5000; i++) { memcpy(g_io, &q, sizeof q); if (g_h(kAoFdStatus, 0, g_io, sizeof q, &n) && !((AoFdStatus*)g_io)->busy) break; Sleep(1); }
  }
  if (g_lostAfter > 0) g_lostAfter--;
  if (g_lost) return kOopHostGone;
  if (g_hang) return kOopTimeout;
  if (svc != 16 || inLen > sizeof g_io) return kOopFailed;
  g_calls++;
  if (inLen) memcpy(g_io, in, inLen);
  uint32_t n = 0;
  if (!g_h(op, arg, g_io, inLen, &n)) return kOopFailed;
  if (n > cap) return kOopFailed;
  if (n) memcpy(out, g_io, n);
  *outLen = n;
  return kOopOk;
}
static void HostLog(const wchar_t*) {}
static bool Direct(uint32_t op, uint32_t arg, const void* in, uint32_t inLen, ApexOopHandler h = NULL) {  // a plugin itself, past the client
  uint32_t n = 0;
  memcpy(g_io, in, inLen);
  return (h ? h : g_h)(op, arg, g_io, inLen, &n);
}
static void DirectIdle(ApexOopHandler h) {  // until that host's fd thread wrote everything it took
  for (int i = 0; i < 5000; i++) {
    AoFdIn q = {};
    if (Direct(kAoFdStatus, 0, &q, sizeof q, h) && !((AoFdStatus*)g_io)->busy && ((AoFdStatus*)g_io)->durable == ((AoFdStatus*)g_io)->seq) return;
    Sleep(1);
  }
}
static bool Dir(const wchar_t* d) { DWORD a = GetFileAttributesW(d); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }

static FakeArr a, b, c, big, out;
static bool SameFile(const wchar_t* path, const unsigned char* d, int n) {
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return false;
  static unsigned char buf[700 << 10];
  DWORD got = 0;
  BOOL ok = ReadFile(f, buf, sizeof buf, &got, NULL);
  CloseHandle(f);
  return ok && (int)got == n && !memcmp(buf, d, (size_t)n);
}
static bool Round(const FakeStr* key, unsigned long long g, const FakeArr& want, int n) {
  if (IcFdGetLen(key, g) != n) return false;
  out.max = sizeof out.d;
  return IcFdGetCopy(&out) == n && !memcmp(out.d, want.d, (size_t)n);
}

int wmain(int argc, wchar_t** argv) {
  if (argc < 3) return printf("usage: fdclient <atlas-oop-x86.dll> <scratch dir>\n"), 2;
  HMODULE dll = LoadLibraryW(argv[1]);
  ApexOopPluginInitFn init = dll ? (ApexOopPluginInitFn)GetProcAddress(dll, "ApexOopPluginInit") : NULL;
  if (!init) return printf("cannot load %S\n", argv[1]), 2;
  ApexOopHostApi api = { kApexOopAbi, 2, sizeof g_io, GetCurrentProcessId(), HostLog };
  ApexOopPluginInfo info = {};
  if (init(&api, &info) != kApexOopAbi) return printf("plugin init failed\n"), 2;
  g_h = info.handler;
  // a second host (Apex relaunched the game; the old host still runs): the same plugin as another module, own globals
  wchar_t dllB[MAX_PATH];
  _snwprintf(dllB, MAX_PATH, L"%s.b.dll", argv[1]); dllB[MAX_PATH - 1] = 0;
  CopyFileW(argv[1], dllB, FALSE);
  HMODULE dll2 = LoadLibraryW(dllB);
  ApexOopPluginInitFn init2 = dll2 ? (ApexOopPluginInitFn)GetProcAddress(dll2, "ApexOopPluginInit") : NULL;
  ApexOopPluginInfo info2 = {};
  if (!init2 || init2(&api, &info2) != kApexOopAbi) return printf("second plugin init failed\n"), 2;
  const ApexOopHandler hostB = info2.handler;

  // scratch: <dir>\ts3native\atlas\fd\ (the root the host accepts), atlas.log in <dir>\ ;
  wchar_t dir[MAX_PATH], fd[MAX_PATH];
  wcscpy(dir, argv[2]);
  CreateDirectoryW(dir, NULL);
  _snwprintf(fd, MAX_PATH, L"%s\\ts3native", dir); CreateDirectoryW(fd, NULL);
  wcscat(fd, L"\\atlas"); CreateDirectoryW(fd, NULL);
  wcscat(fd, L"\\fd"); CreateDirectoryW(fd, NULL);
  SetEnvironmentVariableW(L"FD_TEST_ROOT", fd);
  wcscpy(g_fdDir, dir); wcscat(g_fdDir, L"\\");
  g_fdVerbose = 1, g_fdWaitMs = 10000;
  pFdAbi = FakeAbi, pFdHostState = FakeHostState, pFdService = FakeService, pFdCall = FakeCall;

  FakeStr key = Str("00000000000000f1"), key2 = Str("00000000000000f2"), sw = Str("Host");
  a.max = b.max = c.max = big.max = sizeof a.d;
  for (int i = 0; i < 3000; i++) a.d[i] = (unsigned char)(i * 13);
  for (int i = 0; i < 100; i++) b.d[i] = (unsigned char)(255 - i);
  for (int i = 0; i < 500; i++) c.d[i] = (unsigned char)(i ^ 0x5A);
  for (int i = 0; i < (600 << 10); i++) big.d[i] = (unsigned char)(i * 7 + (i >> 11));
  const int kBig = 600 << 10;

  IcFdClean();
  Check(IcFdBegin(&key) == 0 && IcFdSwitch(&sw) == kFdHost, "begin opens the store in the host");
  long calls0 = g_calls;
  Check(IcFdPut(&key, 0x1122334455667788ULL, &a, 3000) == 0 && IcFdPut(&key, 5, &big, kBig) == 0 && g_calls - calls0 == 4, "put: one call, then three chunks");
  Check(Round(&key, 0x1122334455667788ULL, a, 3000) && Round(&key, 5, big, kBig), "get round trip from the host (chunked)");
  Check(IcFdGetLen(&key, 99) == -1, "missing record = -1");
  Check(IcFdPut(&key2, 1, &a, 10) == 7 && IcFdGetLen(&key2, 1) == -2, "another key while the host holds one: refused");
  Check(IcFdScan(&key) == 2 && IcFdBytes(&key) == (3000 + kBig) / 1024, "scan and bytes from the host");
  wchar_t work[MAX_PATH], host[MAX_PATH], save[MAX_PATH], p[MAX_PATH];
  _snwprintf(work, MAX_PATH, L"%s\\00000000000000f1\\work\\", fd); _snwprintf(host, MAX_PATH, L"%s\\00000000000000f1\\host\\", fd);
  _snwprintf(save, MAX_PATH, L"%s\\00000000000000f1\\save\\", fd);
  _snwprintf(p, MAX_PATH, L"%s0000000000000005.fdr", work);
  Check(GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES, "nothing written by the game side in host mode");
  Check(IcFdCommit(&key, &key) == 0 && g_fdPendN == 0, "commit through the host; every op on disk");
  _snwprintf(p, MAX_PATH, L"%s0000000000000005.fdr", save);
  Check(SameFile(p, big.d, kBig), "save\\ in the file store's layout, written by the host");
  Check(IcFdDrop(&key, 5) == 0 && IcFdScan(&key) == 1, "drop in the host");
  Check(IcFdBegin(&key) == 2 && IcFdSwitch(&sw) == kFdHost && Round(&key, 5, big, kBig), "begin restores the saved set in the host");

  // Save As through the host
  Check(IcFdCommit(&key, &key2) == 0 && IcFdScan(&key2) == 2 && IcFdPut(&key, 1, &a, 10) == 7, "Save As: the host store moves to the new key");
  _snwprintf(p, MAX_PATH, L"%s\\00000000000000f2\\save\\1122334455667788.fdr", fd);
  Check(SameFile(p, a.d, 3000), "Save As: saved under the new key");

  // host lost at a put: the put that never reached the host and everything before it survive in the file store
  Check(IcFdPut(&key2, 6, &b, 100) == 0, "put before the loss");
  g_lostAfter = 0;
  Check(IcFdPut(&key2, 7, &c, 500) == 0, "put at the loss: replayed into the file store");
  Check(IcFdSwitch(&sw) == kFdFellBack && g_fdLost && g_fdPendN == 0 && g_fdFinished, "fell back, latched lost, nothing kept");
  Check(Round(&key2, 6, b, 100) && Round(&key2, 7, c, 500) && Round(&key2, 5, big, kBig) && Round(&key2, 0x1122334455667788ULL, a, 3000), "no data lost: every record in the file store");
  Check(IcFdDrop(&key2, 6) == 0 && IcFdScan(&key2) == 3, "file store goes on: drop, scan");
  Check(IcFdCommit(&key2, &key2) == 0 && IcFdBegin(&key2) == 3 && IcFdSwitch(&sw) == kFdFile, "file commit, next begin on the file store (host latched lost)");
  Check(Round(&key2, 7, c, 500), "the replayed put is in the saved set");

  // host lost during a commit: the file store commits the same set
  g_lost = false, g_lostAfter = -1, g_fdLost = false;
  Check(IcFdBegin(&key2) == 3 && IcFdSwitch(&sw) == kFdHost, "host back (new process in real life): begin in the host");
  Check(IcFdPut(&key2, 8, &b, 100) == 0, "put");
  g_lostAfter = 2;  // the commit's status call and the commit request get through, the wait loses the host
  Check(IcFdCommit(&key2, &key2) == 0 && IcFdSwitch(&sw) == kFdFellBack, "commit at a host loss: the file store's commit");
  g_lost = false, g_lostAfter = -1, g_fdLost = false;
  Check(IcFdBegin(&key2) == 4 && Round(&key2, 8, b, 100), "the save holds the put made before the loss");

  // hung host (not dead): calls time out, the game falls back; later the host wakes up with the old epoch, takes a
  // late put and a commit and writes them. Only host\ may change: work\ and save\ keep what the game side wrote.
  Check(IcFdPut(&key2, 9, &b, 100) == 0 && IcFdCommit(&key2, &key2) == 0, "group 9 saved through the host");
  g_hang = true;
  Check(IcFdPut(&key2, 9, &c, 500) == 0 && IcFdSwitch(&sw) == kFdFellBack && g_fdLost && g_fdFinished, "put at a hang: timeout, fallback, replay");
  {
    unsigned char req[sizeof(AoFdIn) + 100];
    AoFdIn late = { g_fdEpoch, 0, 0xf2, 9, 100, 0 };
    memcpy(req, &late, sizeof late); memcpy(req + sizeof late, a.d, 100);
    Check(Direct(kAoFdPut, 0, req, sizeof req) && Direct(kAoFdCommit, 0, &(late = AoFdIn{ g_fdEpoch, 0, 0xf2, 0xf2, 0, 0 }), sizeof late), "the woken host takes a late put and a commit");
    for (int i = 0; i < 5000; i++) { AoFdIn q = {}; if (Direct(kAoFdStatus, 0, &q, sizeof q) && !((AoFdStatus*)g_io)->busy && ((AoFdStatus*)g_io)->durable == ((AoFdStatus*)g_io)->seq) break; Sleep(1); }
  }
  wchar_t w9[MAX_PATH], s9[MAX_PATH], h9[MAX_PATH];
  _snwprintf(w9, MAX_PATH, L"%s\\00000000000000f2\\work\\0000000000000009.fdr", fd); _snwprintf(s9, MAX_PATH, L"%s\\00000000000000f2\\save\\0000000000000009.fdr", fd);
  _snwprintf(h9, MAX_PATH, L"%s\\00000000000000f2\\%s\\0000000000000009.fdr", fd, g_fdHostSub);
  Check(SameFile(h9, a.d, 100), "the late write landed, in host\\ only");
  Check(SameFile(w9, c.d, 500) && SameFile(s9, b.d, 100), "work\\ and save\\ untouched by the late host");
  Check(Round(&key2, 9, c, 500) && IcFdCommit(&key2, &key2) == 0 && SameFile(s9, c.d, 500), "the game side's version is read and saved");
  g_hang = false, g_fdLost = false;
  Check(IcFdBegin(&key2) == 5 && IcFdSwitch(&sw) == kFdHost && Round(&key2, 9, c, 500), "next begin: host again, loads the saved version");

  // Apex relaunched the game: a new host B, the old host A still alive, same key. B gets its own session folder, Begin
  // sweeps only folders whose owner process is gone, a late write of A lands in A's folder, B's commit promotes B's only.
  {
    const ApexOopHandler hostA = g_h;
    const uint32_t epochA = g_fdEpoch;
    wchar_t subA[48], dA[MAX_PATH], dB[MAX_PATH], stale[MAX_PATH], f[MAX_PATH];
    wcscpy(subA, g_fdHostSub);
    // a session folder of a process that has ended (its owner is gone)
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi = {};
    wchar_t cmd[] = L"cmd.exe /d /c exit";
    Check(CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi) != 0, "test setup: a short-lived process");
    WaitForSingleObject(pi.hProcess, 10000);
    FILETIME cr = {}, x = {}, k = {}, u = {};
    GetProcessTimes(pi.hProcess, &cr, &x, &k, &u);
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    _snwprintf(stale, MAX_PATH, L"%s\\00000000000000f2\\host\\%08lx-%08lx%08lx-%08lx", fd, pi.dwProcessId, cr.dwHighDateTime, cr.dwLowDateTime, 7ul);
    CreateDirectoryW(stale, NULL);
    _snwprintf(f, MAX_PATH, L"%s\\0000000000000009.fdr", stale);
    HANDLE h = CreateFileW(f, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    // the new game process: a fresh client, its own host
    g_h = hostB, g_fdMode = kFdFile, g_fdLost = false, g_fdKey = 0;
    FdPendFree();
    Check(IcFdBegin(&key2) == 5 && IcFdSwitch(&sw) == kFdHost && wcscmp(g_fdHostSub, subA) != 0, "host B: begin, its own session folder");
    _snwprintf(dA, MAX_PATH, L"%s\\00000000000000f2\\%s", fd, subA); _snwprintf(dB, MAX_PATH, L"%s\\00000000000000f2\\%s", fd, g_fdHostSub);
    Check(!Dir(stale) && Dir(dA) && Dir(dB), "begin swept the dead owner's folder, kept the live old host's");
    // the old host A wakes up and writes group 9 again (its own epoch, its own folder)
    unsigned char req[sizeof(AoFdIn) + 100];
    AoFdIn late = { epochA, 0, 0xf2, 9, 100, 0 };
    memcpy(req, &late, sizeof late); memcpy(req + sizeof late, a.d, 100);
    Check(Direct(kAoFdPut, 0, req, sizeof req, hostA), "old host A takes a late put");
    DirectIdle(hostA);
    wchar_t a9[MAX_PATH], b9[MAX_PATH];
    _snwprintf(a9, MAX_PATH, L"%s\\0000000000000009.fdr", dA); _snwprintf(b9, MAX_PATH, L"%s\\0000000000000009.fdr", dB);
    Check(SameFile(a9, a.d, 100) && SameFile(b9, c.d, 500), "A's late write stays in A's folder; B's copy is the saved one");
    Check(IcFdPut(&key2, 10, &b, 100) == 0 && IcFdCommit(&key2, &key2) == 0 && SameFile(s9, c.d, 500) && Round(&key2, 9, c, 500), "B's commit promotes B's folder only");
    _snwprintf(f, MAX_PATH, L"%s\\00000000000000f2\\save\\000000000000000a.fdr", fd);
    Check(SameFile(f, b.d, 100), "B's new record is saved");
    AoFdIn q = {};
    Direct(kAoFdQuit, 0, &q, sizeof q, hostA);  // A ends: its copy leaves memory
  }

  // world quit drops the host copy; Host=0 never asks the host
  long q0 = g_calls;
  Check(IcFdQuit() == 0 && IcFdSwitch(&sw) == kFdFile && g_calls > q0, "quit: the host drops its copy");
  AoFdIn st = {};
  uint32_t n = 0;
  Check(FdCall(kAoFdStatus, 0, &st, sizeof st, g_fdIo, kFdIo, &n) && ((AoFdStatus*)g_fdIo)->records == 0 && ((AoFdStatus*)g_fdIo)->bytes == 0, "host holds nothing after quit");
  g_fdHostOn = 0;
  q0 = g_calls;
  Check(IcFdBegin(&key2) == 6 && IcFdSwitch(&sw) == kFdFile && g_calls == q0, "Host=0: the file store, no call");
  Check(IcFdClean() == 2, "clean");
  printf("fardesc host client selftest: %s (%d checks, %d failed), %ld channel calls, %ld fallbacks, %ld ops replayed\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails, g_calls,
         g_fdFallbacks, g_fdReplayed);
  return g_fails ? 1 : 0;
}
