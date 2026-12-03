// Native half of the far description store (docs/045 §3.7-§3.8, packages MH-3 and MH-8). Reads [FarDesc] Enable and
// Verbose from atlas.ini and, only with Enable=1, 2 or 3, registers the internal calls of the script half
// (mods/atlas/src/FarDesc.cs, class Atlas.FarDescNative):
//   Switch(string)                     -> Enable, Verbose, Version, MaxGroupSims, MovesPerTick as read, ThreadId (the
//                                         caller's OS thread id); -1 unknown
//   Log(string)                        -> one line in atlas.log
//   Put(key, ulong group, byte[], len) -> writes work\<group16>.fdr through .tmp and a rename: 0 ok, else a step code
//   GetLen(key, ulong group)           -> reads work\<group16>.fdr into a native buffer: length, -1 no record, -2 error
//   GetCopy(byte[] dst)                -> copies that buffer into dst (the length GetLen gave): bytes copied, -1 refused
//   Drop(key, ulong group)             -> deletes work\<group16>.fdr: 0 ok or already gone, else a step code
//   Scan(key)                          -> number of records in work\ (ids then by ScanId), -1 folder refused
//   ScanId(int i)                      -> group id i of the last Scan, 0 out of range
//   Bytes(key)                         -> KB of records in work\ (from the last Scan), -1 refused
//   Commit(from, to)                   -> after a save: work\ of key from becomes save\ of key to (save.new\, two
//                                         renames; from != to after a Save As: work\ copied to key to as well): 0 ok
//   Begin(key)                         -> at world load: work\ = a copy of save\ (or empty): records, else -(step)
//   Clean()                            -> test use: deletes every fd\<16 hex>\ folder tree; folders removed, -1 refused
//   FacetLoad(key, ulong group)        -> facet rows of one record, frame and CRC checked natively: Sims, -1 none, -2/-3 bad
//   FacetWord(int i, int w)            -> word w of facet row i of the last FacetLoad (the blob never enters the heap)
//   Quit()                             -> world quit: host copy and kept ops dropped, file store mode; ops dropped
//   Switch also reads the host client's sizes: PendOps, PendKB (ops kept until on disk), PendRefused, HostLost
// Files live under <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\fd\<key16>\ (key = the game guid, 16
// lower-case hex digits, checked here; no path is ever built from other script text). The .sims3 never holds any of
// it (memory rule: no mod data in saves; Atlas: pages are save data). With the switch off nothing is registered, the
// script half's first call throws and it stays off. Steam 1.67 only (link stamp as the other Atlas features).
//
// Host (docs/045 §3.8, protocol 5): with [FarDesc] Host=1 (default) and the Atlas plugin answering in Apex's 64-bit
// restart host, Begin opens the store there and every call above goes to it (atlas-oop fdstore.inl): records live in
// host memory, written behind to fd\<key16>\host\<session>\ (one folder per host process); Commit makes the host flush host\ before EA writes the .sims3,
// then this side promotes host\ to save\ with the file store's own rotation. The host writes host\ folders only, so a
// host that hangs and wakes up after a fallback cannot change work\ or save\.
// This side keeps each Put and Drop until the host reports it on disk; on any
// host failure (lost, timeout, refused) it stands the host down, copies host\ to work\, replays what was not on disk
// yet and goes on as the file store: nothing is lost and no call sees half of either store. A host still busy 2 s after
// the stand-down is latched lost (the wait is on the sim thread). Over 64 MB of ops not on disk a new Put is refused
// (rc 10: the eviction rolls back) instead of waiting. The next Begin tries the
// host again (unless Apex latched it lost). Quit() (world quit) drops the host's copy. Switch("Host"): 0 file store,
// 1 host, 2 fell back this session.
//
// Byte arrays: TS3's Mono 2.x MonoArray on x86 is {vtable, sync, bounds, max_length (uint32) at +12, data at +16}
// [inferred from Mono 2.x object-internals.h, not read in TS3W.exe]; every call checks max_length against the length
// passed and the memory as readable or writable before it copies.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <wchar.h>
#include "atlas_icall.h"
#include "atlas_oop.h"
#include "../atlas-oop/apex/oop_plugin.h"

#define FD_VERSION 2  // 2: the store in the Atlas host (protocol 5), file store as the fallback
extern const int g_verFd = FD_VERSION;  // atlas.cpp start line

// TS3W.exe Steam 1.67 and EA 1.69.47 TS3.exe (no own site: as atlas_sites.h AtlasEdition, inline because the store
// self-tests compile this file alone)
static const DWORD kFdHostStamp = 0x52DEC247, kFdHostSize = 0x00E5A000, kFdEaStamp = 0x6707155C, kFdEaSize = 0x00EB5000, kFdEaSize2 = 0x00EB7000;
static const int kFdMaxRecord = 8 << 20;                                  // FarDescCore.kMaxRecordBytes
static const int kFdMaxScan = 65536;

static wchar_t g_fdDir[MAX_PATH], g_fdRoot[MAX_PATH];
static int g_fdOn, g_fdVerbose, g_fdMaxGroup, g_fdPerTick, g_fdLen, g_fdScanN;
static unsigned char* g_fdBuf;
static unsigned long long* g_fdScan;
static long long g_fdScanBytes;
enum { kFdFile = 0, kFdHost = 1, kFdFellBack = 2 };
static int g_fdMode, g_fdHostOn = 1;     // g_fdMode: where this session's store is; g_fdHostOn: [FarDesc] Host
static DWORD g_fdWaitMs = 120000;        // [FarDesc] HostWaitMs: Begin and Commit wait at most this long for the host

// one writer for atlas.log (atlas.cpp AtlasLogV): an own "a" stream seeks to the end, then writes, and overwrote other
// lines at the same offset (main20j smoke 11-27: the rings start line lost its first 25 bytes to "atlas:fd off")
void AtlasLogV(const char* fmt, va_list a);
static void FdLog(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }

// every page of [p, p+n) committed and accessible (writable when write); walks every region the range spans
static bool FdMem(const void* p, SIZE_T n, bool write) {
  if (!p) return false;
  DWORD_PTR at = (DWORD_PTR)p, end = at + n;
  if (end < at) return false;
  do {
    MEMORY_BASIC_INFORMATION m;
    if (!VirtualQuery((const void*)at, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    if (write && !(m.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY))) return false;
    at = (DWORD_PTR)m.BaseAddress + m.RegionSize;
  } while (at < end);
  return true;
}

// MonoString {vtable, length, UTF-16 at +8}; non-ASCII becomes '_'. Length, -1 when it does not fit.
static int FdStr(const void* ms, char* out, int cap) {
  out[0] = 0;
  if (!FdMem(ms, 8, false)) return -1;
  int n = *(const int*)((const BYTE*)ms + 4);
  if (n < 0 || n >= cap || !FdMem((const BYTE*)ms + 8, (SIZE_T)n * 2, false)) return -1;
  const wchar_t* w = (const wchar_t*)((const BYTE*)ms + 8);
  for (int i = 0; i < n; i++) out[i] = w[i] >= 0x20 && w[i] < 0x7F ? (char)w[i] : '_';
  out[n] = 0;
  return n;
}

// byte[] data pointer when max_length >= need and the bytes are accessible, else NULL
static unsigned char* FdArr(void* arr, int need, bool write) {
  if (need < 0 || !FdMem(arr, 16, false)) return NULL;
  unsigned int max = *(const unsigned int*)((const BYTE*)arr + 12);
  if (max < (unsigned int)need) return NULL;
  unsigned char* d = (unsigned char*)arr + 16;
  return need == 0 || FdMem(d, (SIZE_T)need, write) ? d : NULL;
}

// <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\fd\ (shell folder value; never creates the game folder)
static bool FdRoot() {
  if (g_fdRoot[0]) return true;
#ifdef FD_SELFTEST  // tools/selftest/fardesc/store.cmd: a scratch root, never the player's folder
  if (!GetEnvironmentVariableW(L"FD_TEST_ROOT", g_fdRoot, MAX_PATH - 2)) return false;
  wcscat(g_fdRoot, L"\\");
  return true;
#else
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
  wcscat(p, L"\\fd"); CreateDirectoryW(p, NULL);
  wcscat(p, L"\\");
  if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) return false;
  wcscpy(g_fdRoot, p);
  return true;
#endif
}

static bool FdHex16(const char* k) {
  for (int i = 0; i < 16; i++) if (!((k[i] >= '0' && k[i] <= '9') || (k[i] >= 'a' && k[i] <= 'f'))) return false;
  return k[16] == 0;
}

// <root><key16>\<sub>\ (sub: work, save, save.new, save.old, host); created when make
static bool FdDirK(const char* k, const wchar_t* sub, wchar_t* out, bool make) {
  if (!FdRoot()) return false;
  if (_snwprintf(out, MAX_PATH, L"%s%S", g_fdRoot, k) < 0) return false;
  out[MAX_PATH - 1] = 0;
  if (make) CreateDirectoryW(out, NULL);
  if (sub) { size_t n = wcslen(out); if (_snwprintf(out + n, MAX_PATH - n, L"\\%s", sub) < 0) return false; if (make) CreateDirectoryW(out, NULL); }
  size_t n = wcslen(out); if (n + 2 >= MAX_PATH) return false;
  out[n] = L'\\'; out[n + 1] = 0;
  return !make || GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES;
}
static bool FdDir(const void* keyStr, const wchar_t* sub, wchar_t* out, bool make) {
  char k[32];
  return FdStr(keyStr, k, sizeof k) == 16 && FdHex16(k) && FdDirK(k, sub, out, make);
}

static bool FdFile(const void* key, unsigned long long group, wchar_t* path, bool make) {
  wchar_t d[MAX_PATH];
  if (!FdDir(key, L"work", d, make)) return false;
  return _snwprintf(path, MAX_PATH, L"%s%016llx.fdr", d, group) > 0;
}

static int FdSwitchHost(const char* s);
static int __cdecl IcFdSwitch(const void* name) {
  char s[64]; FdStr(name, s, sizeof s);
  if (!strcmp(s, "Enable")) return g_fdOn;
  if (!strcmp(s, "Verbose")) return g_fdVerbose;
  if (!strcmp(s, "Version")) return FD_VERSION;
  if (!strcmp(s, "MaxGroupSims")) return g_fdMaxGroup;
  if (!strcmp(s, "MovesPerTick")) return g_fdPerTick;
  if (!strcmp(s, "ThreadId")) return (int)GetCurrentThreadId();
  if (!strcmp(s, "Host")) return g_fdMode;  // 0 file store, 1 host, 2 fell back  // the script half compares the sim thread with the thread it booted on
  return FdSwitchHost(s);
}
static void __cdecl IcFdLog(const void* line) { char s[1024]; if (FdStr(line, s, sizeof s) < 0) strcpy(s, "atlas:fd (line too long)"); FdLog("%s", s); }

static int WriteWhole(const wchar_t* path, const void* data, DWORD n) {
  wchar_t tmp[MAX_PATH];
  if (_snwprintf(tmp, MAX_PATH, L"%s.tmp", path) < 0) return 3;
  tmp[MAX_PATH - 1] = 0;
  HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return 4;
  DWORD put = 0;
  BOOL ok = WriteFile(f, data, n, &put, NULL) && put == n && FlushFileBuffers(f);
  CloseHandle(f);
  if (!ok) { DeleteFileW(tmp); return 5; }
  if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(tmp); return 6; }
  return 0;
}

// ---- host client (protocol 5): the store in atlas-oop.dll; every call from the thread the script half calls on ----
static int CopyRecords(const wchar_t* from, const wchar_t* to);
static int FdRotate(const wchar_t* src, const char* toK);
static bool Exists(const wchar_t* dir);
static const DWORD kFdCallMs = 500;      // as oop.cpp: below the channel's 2 s
static const uint32_t kFdIo = 256u << 10, kFdChunk = kFdIo - sizeof(AoFdIn);
typedef uint32_t(__cdecl* FdAbiFn)();
typedef uint32_t(__cdecl* FdHostStateFn)();
typedef uint32_t(__cdecl* FdServiceFn)(uint32_t, ApexOopServiceInfo*);
typedef uint32_t(__cdecl* FdCallFn)(uint32_t, uint32_t, uint32_t, const void*, uint32_t, void*, uint32_t, uint32_t*, uint32_t);
static FdAbiFn pFdAbi; static FdHostStateFn pFdHostState; static FdServiceFn pFdService; static FdCallFn pFdCall;
static uint32_t g_fdSvc, g_fdEpoch;
static bool g_fdLost, g_fdFinished = true;  // lost: Apex latched the host for the session; finished: a fallback's copy is done
static unsigned long long g_fdKey;          // the key the host holds (0: none)
static char g_fdKeyHex[17];
static wchar_t g_fdHostSub[48] = L"host";   // host\<session>: the folder of the host this session talks to (FdHello)
static unsigned char* g_fdIo;               // one request or answer (kFdIo), allocated on the first host use
struct FdPend { unsigned long long seq, group; unsigned char* data; int len; };  // data NULL: a drop; seq 0: not answered
static FdPend* g_fdPend;
static int g_fdPendN, g_fdPendCap;
static long long g_fdPendBytes;
static long g_fdFallbacks, g_fdReplayed, g_fdLostBusy, g_fdPendRefused;
static const DWORD kFdStandDownMs = 2000;          // FdFallBack: longest wait on the sim thread for a busy host
static const long long kFdPendCap = 64ll << 20;    // ops not on disk yet over this: a new Put (an eviction) is refused
static int FdSwitchHost(const char* s) {  // the host client's size counters for Switch; -1 unknown name
  if (!strcmp(s, "PendOps")) return g_fdPendN;                  // ops kept until the host has them on disk
  if (!strcmp(s, "PendKB")) return (int)(g_fdPendBytes >> 10);
  if (!strcmp(s, "PendRefused")) return (int)g_fdPendRefused;   // puts refused over kFdPendCap
  if (!strcmp(s, "HostLost")) return g_fdLost ? 1 : 0;
  return -1;
}

static bool FdKeyOf(const void* keyStr, unsigned long long* k, char* hex) {
  char s[32];
  if (FdStr(keyStr, s, sizeof s) != 16 || !FdHex16(s)) return false;
  *k = _strtoui64(s, NULL, 16);
  if (hex) memcpy(hex, s, 17);
  return true;
}

static bool FdCall(uint32_t op, uint32_t arg, const void* in, uint32_t inLen, void* out, uint32_t cap, uint32_t* outLen) {
  if (outLen) *outLen = 0;
  if (!pFdCall || !g_fdSvc || g_fdLost) return false;
  for (int tries = 0; tries < 50; tries++) {  // Busy: every channel slot taken by another caller this moment
    uint32_t n = 0;
    const uint32_t r = pFdCall(g_fdSvc, op, arg, in, inLen, out, cap, &n, kFdCallMs);
    if (r == kOopOk) { if (outLen) *outLen = n; return true; }
    if (r == kOopTimeout || r == kOopHostGone) { g_fdLost = true; FdLog("atlas:fd host %s in op %u: lost for the session", r == kOopTimeout ? "did not answer" : "ended", op); return false; }
    if (r != kOopBusy) return false;
    Sleep(1);
  }
  return false;
}

static bool FdHostStatus(AoFdStatus* s) {  // the host's state, and its key lines into atlas.log
  AoFdIn in = {};
  uint32_t n = 0;
  if (!FdCall(kAoFdStatus, 0, &in, sizeof in, g_fdIo, kFdIo, &n) || n < sizeof *s) return false;
  memcpy(s, g_fdIo, sizeof *s);
  for (uint32_t at = sizeof *s, i = 0; i < s->lines && at < n; i++) {
    const char* l = (const char*)g_fdIo + at;
    size_t len = strnlen(l, n - at);
    if (at + len >= n) break;
    FdLog("atlas:fd-host %s", l);
    at += (uint32_t)len + 1;
  }
  return true;
}

// Apex's exports, the plugin service and FdHello (sent at every Begin: it also ends a stand-down). False: file store.
static bool FdHostUp() {
  if (!g_fdHostOn || g_fdLost || !FdRoot()) return false;
  if (!pFdCall) {
    HMODULE apex = GetModuleHandleW(L"ApexRadiance.asi");
    if (!apex) return false;
    pFdAbi = (FdAbiFn)GetProcAddress(apex, "ApexOop_Abi"); pFdHostState = (FdHostStateFn)GetProcAddress(apex, "ApexOop_HostState");
    pFdService = (FdServiceFn)GetProcAddress(apex, "ApexOop_Service"); pFdCall = (FdCallFn)GetProcAddress(apex, "ApexOop_Call");
    if (!pFdAbi || !pFdHostState || !pFdService || !pFdCall || pFdAbi() >> 16 != kApexOopAbi >> 16) { pFdCall = NULL; return false; }
  }
  if (pFdHostState() != kApexOopHostReady) return false;
  if (!g_fdSvc && !(g_fdSvc = pFdService(kAtlsTag, NULL))) return false;
  if (!g_fdIo && !(g_fdIo = (unsigned char*)malloc(kFdIo))) return false;
  AoFdHelloIn hi = {};
  hi.proto = kAtlasOopProto, hi.verbose = (uint32_t)g_fdVerbose;
  wcsncpy(hi.fdRoot, g_fdRoot, kAoPath - 1);
  AoFdHelloOut ho = {};
  uint32_t n = 0;
  if (!FdCall(kAoFdHello, 0, &hi, sizeof hi, &ho, sizeof ho, &n) || n != sizeof ho) { FdLog("atlas:fd host: no answer to FdHello (plugin older than protocol 5?): file store"); return false; }
  if (ho.proto != kAtlasOopProto || !ho.rootOk) {
    FdLog("atlas:fd host: plugin %u protocol %u (ours %u), fd root %s: file store", ho.pluginVersion, ho.proto, kAtlasOopProto, ho.rootOk ? "ok" : "refused");
    return false;
  }
  // the host's session folder under host\: only hex digits and '-' (it becomes part of a path here)
  size_t n2 = wcsnlen(ho.session, kAoFdSession);
  bool ok = n2 == 34;
  for (size_t i = 0; ok && i < n2; i++) ok = (ho.session[i] >= L'0' && ho.session[i] <= L'9') || (ho.session[i] >= L'a' && ho.session[i] <= L'f') || ho.session[i] == L'-';
  if (!ok) { FdLog("atlas:fd host: bad session name: file store"); return false; }
  _snwprintf(g_fdHostSub, sizeof g_fdHostSub / sizeof g_fdHostSub[0], L"host\\%s", ho.session);
  g_fdHostSub[sizeof g_fdHostSub / sizeof g_fdHostSub[0] - 1] = 0;
  return true;
}

static void FdPendFree() {
  for (int i = 0; i < g_fdPendN; i++) free(g_fdPend[i].data);
  g_fdPendN = 0, g_fdPendBytes = 0;
}
static void FdPendTrim(unsigned long long durable) {  // ops are kept in order; the answered ones at or below durable go
  int k = 0;
  while (k < g_fdPendN && g_fdPend[k].seq && g_fdPend[k].seq <= durable) { free(g_fdPend[k].data); g_fdPendBytes -= g_fdPend[k].len; k++; }
  if (k) { memmove(g_fdPend, g_fdPend + k, sizeof(FdPend) * (size_t)(g_fdPendN - k)); g_fdPendN -= k; }
}
static bool FdPendAdd(unsigned long long group, const unsigned char* d, int len) {
  if (g_fdPendN == g_fdPendCap) {
    int cap = g_fdPendCap ? g_fdPendCap * 2 : 64;
    FdPend* p = (FdPend*)realloc(g_fdPend, sizeof(FdPend) * (size_t)cap);
    if (!p) return false;
    g_fdPend = p, g_fdPendCap = cap;
  }
  FdPend e = { 0, group, NULL, 0 };
  if (d) { if (!(e.data = (unsigned char*)malloc((size_t)len))) return false; memcpy(e.data, d, (size_t)len); e.len = len; }
  g_fdPend[g_fdPendN++] = e, g_fdPendBytes += e.len;
  return true;
}

// After a fallback: host\ (everything the host had on disk) becomes work\, then every op not yet on disk is replayed
// in order (whole-file writes and deletes, so an op the host did write is simply written again). Retried by every
// later call until it succeeds; until then those calls fail and the kept ops stay in memory.
static bool FdFinish() {
  if (g_fdFinished) return true;
  wchar_t host[MAX_PATH], work[MAX_PATH], path[MAX_PATH];
  if (!FdDirK(g_fdKeyHex, g_fdHostSub, host, false) || !FdDirK(g_fdKeyHex, L"work", work, true)) return false;
  int n = CopyRecords(host, work);
  if (n < 0) { FdLog("atlas:fd ERROR fallback: host\\ to work\\ copy failed (key %s, error %lu); %d ops kept, retried on the next call", g_fdKeyHex, GetLastError(), g_fdPendN); return false; }
  for (int i = 0; i < g_fdPendN; i++) {
    const FdPend& p = g_fdPend[i];
    if (_snwprintf(path, MAX_PATH, L"%s%016llx.fdr", work, p.group) < 0) return false;
    int rc = p.data ? WriteWhole(path, p.data, (DWORD)p.len) : (DeleteFileW(path) || GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : 2);
    if (rc) { FdLog("atlas:fd ERROR fallback: replay of group %016llx step %d; retried on the next call", p.group, rc); return false; }
  }
  g_fdReplayed += g_fdPendN;
  FdLog("atlas:fd fallback done: key %s, %d records from host\\, %d ops replayed (%lld bytes); the file store goes on", g_fdKeyHex, n, g_fdPendN, g_fdPendBytes);
  FdPendFree();
  g_fdFinished = true;
  return true;
}

// Any host failure: stand the host down (a live one stops at its next file; wait until its fd thread is idle), then
// FdFinish. From here the session is the file store.
static void FdFallBack(const char* why) {
  if (g_fdMode != kFdHost) return;
  g_fdMode = kFdFellBack, g_fdFallbacks++;
  FdLog("atlas:fd host failed (%s%s): falling back to the file store, key %s, %d ops not yet on disk", why, g_fdLost ? ", host lost" : "", g_fdKey ? g_fdKeyHex : "none", g_fdPendN);
  AoFdIn in = {};
  if (FdCall(kAoFdQuit, 1, &in, sizeof in, NULL, 0, NULL)) {
    AoFdStatus s;
    const DWORD t0 = GetTickCount();
    bool busy = true;
    // a live host finishes the file it is on; this runs on the sim thread, so at most kFdStandDownMs, then "host lost".
    // Copying host\ while a late write lands is safe: a torn copy fails (FdFinish retries), an old record is replayed.
    while ((busy = FdHostStatus(&s) && s.busy) && GetTickCount() - t0 < kFdStandDownMs) Sleep(5);
    if (busy) { g_fdLost = true; g_fdLostBusy++; FdLog("atlas:fd host still busy %lu ms after the stand-down: host lost for the session", kFdStandDownMs); }
  }
  if (g_fdKey) { g_fdFinished = false; FdFinish(); }
  g_fdKey = 0;
}
// the file store's calls in a fell-back session wait for FdFinish
static bool FdFileReady() { return g_fdMode != kFdFellBack || FdFinish(); }
static bool FdHostKey(const void* keyStr) {  // a host call for this key; another key while the host holds one: refused
  unsigned long long k;
  return g_fdMode == kFdHost && FdKeyOf(keyStr, &k, NULL) && k == g_fdKey;
}

// 0: done (in the host, or replayed into the file store); else a step code
static int FdHostPut(unsigned long long group, const unsigned char* d, int len) {
  if (g_fdPendBytes > kFdPendCap) {  // the host writes behind slower than we put: trim once, else refuse (no wait here)
    AoFdStatus s;
    if (FdHostStatus(&s)) {
      if (s.state == kAoFdBad) { FdFallBack("store bad"); return 9; }  // the next op would be refused anyway
      FdPendTrim(s.durable);
    }
    if (g_fdPendBytes > kFdPendCap) {
      if (g_fdPendRefused++ % 100 == 0) FdLog("atlas:fd put refused: %lld KB not on disk yet (cap %lld KB), %ld refused so far; the eviction rolls back", g_fdPendBytes >> 10, kFdPendCap >> 10, g_fdPendRefused);
      return 10;
    }
  }
  if (!FdPendAdd(group, d, len)) return 8;
  AoFdIn in = { g_fdEpoch, 0, g_fdKey, group, (uint32_t)len, 0 };
  AoFdAck ack = {};
  for (uint32_t off = 0; off < (uint32_t)len;) {
    const uint32_t n = (uint32_t)len - off < kFdChunk ? (uint32_t)len - off : kFdChunk;
    in.offset = off;
    memcpy(g_fdIo, &in, sizeof in); memcpy(g_fdIo + sizeof in, d + off, n);
    uint32_t got = 0;
    if (!FdCall(kAoFdPut, 0, g_fdIo, (uint32_t)sizeof in + n, &ack, sizeof ack, &got) || got != sizeof ack) { FdFallBack("put"); return g_fdFinished ? 0 : 9; }
    off += n;
  }
  if (!ack.seq) { FdFallBack("put without a sequence number"); return g_fdFinished ? 0 : 9; }
  g_fdPend[g_fdPendN - 1].seq = ack.seq;
  FdPendTrim(ack.durable);
  return 0;
}
static int FdHostDrop(unsigned long long group) {
  if (!FdPendAdd(group, NULL, 0)) return 8;
  AoFdIn in = { g_fdEpoch, 0, g_fdKey, group, 0, 0 };
  AoFdAck ack = {};
  uint32_t got = 0;
  if (!FdCall(kAoFdDrop, 0, &in, sizeof in, &ack, sizeof ack, &got) || got != sizeof ack || !ack.seq) { FdFallBack("drop"); return g_fdFinished ? 0 : 9; }
  g_fdPend[g_fdPendN - 1].seq = ack.seq;
  FdPendTrim(ack.durable);
  return 0;
}
// into g_fdBuf: length, -1 no record; -3: fell back (the caller reads the file store)
static int FdHostGet(unsigned long long group) {
  AoFdIn in = { g_fdEpoch, 0, g_fdKey, group, 0, 0 };
  unsigned long long seq = 0;
  uint32_t total = 0, at = 0;
  do {
    in.offset = at;
    uint32_t n = 0;
    AoFdGetOut g;
    if (!FdCall(kAoFdGet, 0, &in, sizeof in, g_fdIo, kFdIo, &n) || n < sizeof g) break;
    memcpy(&g, g_fdIo, sizeof g);
    if (!g.found) return -1;
    if (!at) {
      if (!g.total || g.total > kAoFdMaxRecord || !(g_fdBuf = (unsigned char*)malloc(g.total))) return -2;
      total = g.total, seq = g.seq;
    }
    const uint32_t part = n - (uint32_t)sizeof g;
    if (g.total != total || g.seq != seq || !part || at + part > total) break;
    memcpy(g_fdBuf + at, g_fdIo + sizeof g, part);
    at += part;
  } while (at < total);
  if (total && at == total) { g_fdLen = (int)total; return (int)total; }
  if (g_fdBuf) { free(g_fdBuf); g_fdBuf = NULL; }
  FdFallBack("get");
  return -3;
}
static bool FdHostScan() {
  AoFdIn in = { g_fdEpoch, 0, g_fdKey, 0, 0, 0 };
  uint32_t total = 0;
  do {
    in.offset = (uint32_t)g_fdScanN;
    uint32_t n = 0;
    AoFdListOut l;
    if (!FdCall(kAoFdList, 0, &in, sizeof in, g_fdIo, kFdIo, &n) || n < sizeof l) return false;
    memcpy(&l, g_fdIo, sizeof l);
    if (n != sizeof l + (size_t)l.n * sizeof(AoFdRow) || (!l.n && g_fdScanN < (int)l.total)) return false;
    total = l.total, g_fdScanBytes = (long long)l.bytes;
    for (uint32_t i = 0; i < l.n && g_fdScanN < kFdMaxScan; i++) { AoFdRow r; memcpy(&r, g_fdIo + sizeof l + (size_t)i * sizeof r, sizeof r); g_fdScan[g_fdScanN++] = r.group; }
  } while ((uint32_t)g_fdScanN < total && g_fdScanN < kFdMaxScan);
  return true;
}
// waits for the host's fd job: true when it finished (s filled), false on a failure, the store turning bad or the wait running out
static bool FdHostWait(bool commit, uint32_t commitsBefore, AoFdStatus* s) {
  const DWORD t0 = GetTickCount();
  for (;;) {
    if (!FdHostStatus(s) || s->epoch != g_fdEpoch || s->state == kAoFdBad || s->state == kAoFdStoodDown) return false;
    if (commit ? s->commits > commitsBefore : s->state != kAoFdLoading) return true;
    if (GetTickCount() - t0 >= g_fdWaitMs) return false;
    Sleep(2);
  }
}
// Begin in the host. True: *rc is the answer; false: the file store's Begin runs (the host stays out this session).
static bool FdHostBegin(const void* keyStr, int* rc) {
  unsigned long long k;
  char hex[17];
  if (!FdKeyOf(keyStr, &k, hex) || !FdHostUp()) return false;
  if (++g_fdEpoch == 0) g_fdEpoch = 1;
  AoFdIn in = { g_fdEpoch, 0, k, 0, 0, 0 };
  if (!FdCall(kAoFdBegin, 0, &in, sizeof in, NULL, 0, NULL)) { FdLog("atlas:fd host refused Begin: file store"); return false; }
  g_fdMode = kFdHost, g_fdKey = 0;  // no key until it loaded: a fallback now has nothing to copy
  memcpy(g_fdKeyHex, hex, sizeof hex);
  const DWORD t0 = GetTickCount();
  AoFdStatus s = {};
  if (!FdHostWait(false, 0, &s) || s.state != kAoFdReady || s.beginRc < 0) {
    FdFallBack(s.beginRc < 0 ? "begin step" : "begin");
    return false;
  }
  g_fdKey = k, *rc = s.beginRc;
  FdLog("atlas:fd store in the host: key %s, %d records, %llu KB, largest group %016llx %u bytes, %lu ms", hex, s.beginRc, s.bytes >> 10, s.largestGroup, s.largestBytes, GetTickCount() - t0);
  return true;
}
// Commit in the host. True: *rc is the answer; false: the host failed (fallen back), the file store's Commit runs.
static bool FdHostCommit(const void* toKey, int* rc) {
  unsigned long long to;
  char hex[17];
  if (!FdKeyOf(toKey, &to, hex)) { *rc = 1; return true; }
  AoFdStatus s = {};
  if (!FdHostStatus(&s)) { FdFallBack("commit status"); return false; }
  const uint32_t before = s.commits;
  AoFdIn in = { g_fdEpoch, 0, g_fdKey, to, 0, 0 };
  const DWORD t0 = GetTickCount();
  if (!FdCall(kAoFdCommit, 0, &in, sizeof in, NULL, 0, NULL)) { FdFallBack("commit"); return false; }
  if (!FdHostWait(true, before, &s)) {
    if (!g_fdLost && s.state == kAoFdCommitting && GetTickCount() - t0 >= g_fdWaitMs) {  // alive but slow: refuse this save, keep the host
      FdLog("atlas:fd host commit still running after %lu ms: save refused, the store stays in the host", g_fdWaitMs);
      *rc = 8;
      return true;
    }
    FdFallBack("commit");
    return false;
  }
  *rc = s.commitRc;
  if (s.commitRc == 0) {
    FdPendTrim(s.durable);
    g_fdKey = to; memcpy(g_fdKeyHex, hex, sizeof hex);
    // every op is in host\ now and the host is idle (nothing puts during a save); only this side promotes it to save\.
    // A copy, not a rename: the host goes on writing host\ after the save.
    wchar_t host[MAX_PATH];
    *rc = FdDirK(hex, g_fdHostSub, host, false) ? FdRotate(host, hex) : 1;  // only this session's folder
  }
  FdLog("atlas:fd host commit %s: rc %d, %u records, %llu KB, %lu ms, %d ops kept", hex, s.commitRc, s.records, s.bytes >> 10, GetTickCount() - t0, g_fdPendN);
  return true;
}

static int __cdecl IcFdPut(const void* key, unsigned long long group, void* arr, int len) {
  if (len <= 0 || len > kFdMaxRecord) return 1;
  const unsigned char* d = FdArr(arr, len, false);
  if (!d) return 2;
  if (g_fdMode == kFdHost) return FdHostKey(key) ? FdHostPut(group, d, len) : 7;
  if (!FdFileReady()) return 9;
  wchar_t path[MAX_PATH];
  if (!FdFile(key, group, path, true)) return 7;
  return WriteWhole(path, d, (DWORD)len);
}

static int __cdecl IcFdGetLen(const void* key, unsigned long long group) {
  g_fdLen = 0;
  if (g_fdBuf) { free(g_fdBuf); g_fdBuf = NULL; }
  if (g_fdMode == kFdHost) {
    if (!FdHostKey(key)) return -2;
    int r = FdHostGet(group);
    if (r != -3) return r;
  }
  if (!FdFileReady()) return -2;
  wchar_t path[MAX_PATH];
  if (!FdFile(key, group, path, false)) return -2;
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? -1 : -2;
  DWORD n = GetFileSize(f, NULL), got = 0;
  int rc = -2;
  if (n != INVALID_FILE_SIZE && n > 0 && n <= (DWORD)kFdMaxRecord && (g_fdBuf = (unsigned char*)malloc(n)) != NULL
      && ReadFile(f, g_fdBuf, n, &got, NULL) && got == n) { g_fdLen = (int)n; rc = (int)n; }
  CloseHandle(f);
  if (rc < 0 && g_fdBuf) { free(g_fdBuf); g_fdBuf = NULL; }
  return rc;
}

static int __cdecl IcFdGetCopy(void* arr) {
  if (!g_fdBuf || g_fdLen <= 0) return -1;
  unsigned char* d = FdArr(arr, g_fdLen, true);
  if (!d) return -1;
  memcpy(d, g_fdBuf, (size_t)g_fdLen);
  int n = g_fdLen;
  free(g_fdBuf); g_fdBuf = NULL; g_fdLen = 0;  // one copy per read: nothing kept in the game process
  return n;
}

static int __cdecl IcFdDrop(const void* key, unsigned long long group) {
  if (g_fdMode == kFdHost) return FdHostKey(key) ? FdHostDrop(group) : 1;
  if (!FdFileReady()) return 9;
  wchar_t path[MAX_PATH];
  if (!FdFile(key, group, path, false)) return 1;
  if (DeleteFileW(path)) return 0;
  DWORD e = GetLastError();
  return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? 0 : 2;
}

// <16 hex>.fdr: 20 characters
static bool FdName(const wchar_t* c, unsigned long long* id) {
  if (wcslen(c) != 20 || wcscmp(c + 16, L".fdr")) return false;
  unsigned long long v = 0;
  for (int i = 0; i < 16; i++) {
    wchar_t h = c[i]; int x = h >= L'0' && h <= L'9' ? h - L'0' : h >= L'a' && h <= L'f' ? h - L'a' + 10 : -1;
    if (x < 0) return false;
    v = v << 4 | (unsigned)x;
  }
  *id = v;
  return true;
}

static int __cdecl IcFdScan(const void* key) {
  g_fdScanN = 0; g_fdScanBytes = 0;
  wchar_t d[MAX_PATH], pat[MAX_PATH];
  if (!g_fdScan && !(g_fdScan = (unsigned long long*)malloc(sizeof(unsigned long long) * kFdMaxScan))) return -1;
  if (g_fdMode == kFdHost) {
    if (!FdHostKey(key)) return -1;
    if (FdHostScan()) return g_fdScanN;
    g_fdScanN = 0; g_fdScanBytes = 0;
    FdFallBack("list");
  }
  if (!FdFileReady() || !FdDir(key, L"work", d, false)) return -1;
  if (_snwprintf(pat, MAX_PATH, L"%s*.fdr", d) < 0) return -1;
  WIN32_FIND_DATAW w; HANDLE h = FindFirstFileW(pat, &w);
  if (h == INVALID_HANDLE_VALUE) return 0;
  do {
    unsigned long long id;
    if (!(w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && FdName(w.cFileName, &id) && g_fdScanN < kFdMaxScan) {
      g_fdScan[g_fdScanN++] = id; g_fdScanBytes += w.nFileSizeLow;
    }
  } while (FindNextFileW(h, &w));
  FindClose(h);
  return g_fdScanN;
}
static unsigned long long __cdecl IcFdScanId(int i) { return g_fdScan && i >= 0 && i < g_fdScanN ? g_fdScan[i] : 0; }
static int __cdecl IcFdBytes(const void* key) { char k[32]; if (FdStr(key, k, sizeof k) != 16) return -1; return (int)(g_fdScanBytes / 1024); }

// copies every <16 hex>.fdr of from\ into to\ (to\ made empty first); -1 on any failure
// deletes every plain file in dir\ (records and leftovers of a broken copy); false when one stays
static bool EmptyFiles(const wchar_t* dir) {
  wchar_t pat[MAX_PATH], a[MAX_PATH];
  CreateDirectoryW(dir, NULL);
  if (_snwprintf(pat, MAX_PATH, L"%s*", dir) < 0) return false;
  WIN32_FIND_DATAW w; HANDLE h = FindFirstFileW(pat, &w);
  bool ok = true;
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
      if (_snwprintf(a, MAX_PATH, L"%s%s", dir, w.cFileName) > 0 && !DeleteFileW(a)) ok = false;
    } while (FindNextFileW(h, &w));
    FindClose(h);
  }
  return ok;
}

static int CopyRecords(const wchar_t* from, const wchar_t* to) {
  wchar_t pat[MAX_PATH], a[MAX_PATH], b[MAX_PATH];
  if (!EmptyFiles(to)) return -1;
  WIN32_FIND_DATAW w; HANDLE h;
  int n = 0;
  if (_snwprintf(pat, MAX_PATH, L"%s*.fdr", from) < 0) return -1;
  h = FindFirstFileW(pat, &w);
  if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? 0 : -1;
  int rc = 0;
  do {
    unsigned long long id;
    if ((w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !FdName(w.cFileName, &id)) continue;
    if (_snwprintf(a, MAX_PATH, L"%s%s", from, w.cFileName) < 0 || _snwprintf(b, MAX_PATH, L"%s%s", to, w.cFileName) < 0) { rc = -1; break; }
    if (!CopyFileW(a, b, FALSE)) { rc = -1; break; }
    n++;
  } while (FindNextFileW(h, &w));
  FindClose(h);
  return rc < 0 ? -1 : n;
}

static bool RemoveTree(const wchar_t* dir) {  // dir ends with a backslash; one level of files, then the folder
  wchar_t pat[MAX_PATH], a[MAX_PATH];
  if (_snwprintf(pat, MAX_PATH, L"%s*", dir) < 0) return false;
  WIN32_FIND_DATAW w; HANDLE h = FindFirstFileW(pat, &w);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (!wcscmp(w.cFileName, L".") || !wcscmp(w.cFileName, L"..")) continue;
      if (_snwprintf(a, MAX_PATH, L"%s%s", dir, w.cFileName) < 0) continue;
      if (w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { wcscat(a, L"\\"); RemoveTree(a); }
      else DeleteFileW(a);
    } while (FindNextFileW(h, &w));
    FindClose(h);
  }
  wcscpy(a, dir); size_t n = wcslen(a); if (n) a[n - 1] = 0;
  return RemoveDirectoryW(a) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
}

static bool Exists(const wchar_t* dir) { return GetFileAttributesW(dir) != INVALID_FILE_ATTRIBUTES; }
static void NoSlash(wchar_t* d) { size_t n = wcslen(d); if (n && d[n - 1] == L'\\') d[n - 1] = 0; }

// save\ is replaced as a whole from src\ (work\, or host\ after the host flushed it): save.new\ filled, save\ ->
// save.old\, save.new\ -> save\, save.old\ removed. Only the game side ever writes save\ (a hung host cannot touch it).
static int FdRotate(const wchar_t* src, const char* toK) {
  wchar_t save[MAX_PATH], nw[MAX_PATH], old[MAX_PATH];
  if (!FdDirK(toK, L"save", save, false) || !FdDirK(toK, L"save.new", nw, false) || !FdDirK(toK, L"save.old", old, false)) return 1;
  if (Exists(nw)) RemoveTree(nw);
  if (CopyRecords(src, nw) < 0) { RemoveTree(nw); return 2; }
  if (Exists(old)) RemoveTree(old);
  wchar_t s[MAX_PATH], n[MAX_PATH], o[MAX_PATH];
  wcscpy(s, save); NoSlash(s); wcscpy(n, nw); NoSlash(n); wcscpy(o, old); NoSlash(o);
  if (Exists(s) && !MoveFileExW(s, o, MOVEFILE_WRITE_THROUGH)) { RemoveTree(nw); return 3; }
  if (!MoveFileExW(n, s, MOVEFILE_WRITE_THROUGH)) { if (Exists(o)) MoveFileExW(o, s, MOVEFILE_WRITE_THROUGH); return 4; }
  RemoveTree(old);
  return 0;
}

// fromKey: the key the session loaded (its work folder holds the store now); toKey: the key of the save just written
// (Save As gives the save another game guid). from == to: the plain case. from != to: the work folder is copied to the
// new key too, so play goes on under it.
static int __cdecl IcFdCommit(const void* fromKey, const void* toKey) {
  if (g_fdMode == kFdHost) {
    if (!FdHostKey(fromKey)) return 1;
    int rc;
    if (FdHostCommit(toKey, &rc)) return rc;
  }
  if (!FdFileReady()) return 9;
  wchar_t work[MAX_PATH], toWork[MAX_PATH];
  unsigned long long k;
  char to[17];
  if (!FdKeyOf(toKey, &k, to) || !FdDir(fromKey, L"work", work, true) || !FdDir(toKey, L"work", toWork, true)) return 1;
  if (wcscmp(work, toWork) && CopyRecords(work, toWork) < 0) return 5;
  return FdRotate(work, to);
}

// a save.old\ without save\ is a commit cut between its renames: put it back; leftovers of a cut commit go
static int FdRepair(const char* k) {
  wchar_t save[MAX_PATH], nw[MAX_PATH], old[MAX_PATH];
  if (!FdDirK(k, L"save", save, false) || !FdDirK(k, L"save.new", nw, false) || !FdDirK(k, L"save.old", old, false)) return -1;
  wchar_t s[MAX_PATH], o[MAX_PATH];
  wcscpy(s, save); NoSlash(s); wcscpy(o, old); NoSlash(o);
  if (!Exists(s) && Exists(o)) { if (!MoveFileExW(o, s, MOVEFILE_WRITE_THROUGH)) return -2; FdLog("atlas:fd store: save.old put back as save (commit cut between renames)"); }
  if (Exists(nw)) RemoveTree(nw);
  if (Exists(o)) RemoveTree(old);
  return 0;
}

// world load: repair, then work\ = save\ (copied), or the host loads save\ into host\ and memory
static int __cdecl IcFdBegin(const void* key) {
  // a new world: nothing of the last one is kept (its ops not on disk were never saved), then the host if it answers
  if (g_fdMode == kFdHost) { AoFdIn q = {}; FdCall(kAoFdQuit, 0, &q, sizeof q, NULL, 0, NULL); }
  FdPendFree();
  g_fdMode = kFdFile, g_fdKey = 0, g_fdFinished = true;
  unsigned long long k;
  char hex[17];
  wchar_t work[MAX_PATH], save[MAX_PATH];
  if (!FdKeyOf(key, &k, hex) || !FdDir(key, L"work", work, true) || !FdDir(key, L"save", save, false)) return -1;
  int r = FdRepair(hex);
  if (r < 0) return r;
  int hrc;
  if (FdHostBegin(key, &hrc)) return hrc;
  wchar_t s[MAX_PATH];
  wcscpy(s, save); NoSlash(s);
  if (!Exists(s)) return EmptyFiles(work) ? 0 : -3;  // no save of this key yet: an empty store
  r = CopyRecords(save, work);
  return r < 0 ? -3 : r;
}

// Facet rows of one record without handing the record to the script half (the heap never sees the blob at load):
// the whole file is read into native memory, its CRC and frame checked (FarDescCore.Encode's layout), the facet section
// kept (8 words per Sim) and the rest freed. Returns the Sim count, -1 no record, -2 read error, -3 bad frame or CRC.
static unsigned long long* g_fdFacets;
static int g_fdFacetN;
static unsigned int Crc32(const unsigned char* b, size_t n) {
  static unsigned int t[256]; static bool init;
  if (!init) { for (unsigned int i = 0; i < 256; i++) { unsigned int c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; } init = true; }
  unsigned int c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) c = t[(c ^ b[i]) & 0xFF] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}
static unsigned int U32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24; }

static int __cdecl IcFdFacetLoad(const void* key, unsigned long long group) {
  if (g_fdFacets) { free(g_fdFacets); g_fdFacets = NULL; }
  g_fdFacetN = 0;
  int n = IcFdGetLen(key, group);
  if (n < 0) return n;
  int rc = -3;
  const unsigned char* b = g_fdBuf;
  if (n >= 40 && U32(b + n - 4) == Crc32(b, (size_t)n - 4) && U32(b) == 0x31524446u && U32(b + 4) == 1) {
    unsigned int count = U32(b + 32), p = 36;
    rc = 0;
    for (unsigned int s = 0; s < count && rc == 0; s++) {
      if (p + 8 > (unsigned int)n - 4) { rc = -3; break; }
      unsigned int tag = U32(b + p), len = U32(b + p + 4); p += 8;
      if (len > (unsigned int)n - 4 - p) { rc = -3; break; }
      if (tag == 2 && len % 64 == 0 && !g_fdFacets) {
        if ((g_fdFacets = (unsigned long long*)malloc(len ? len : 8)) == NULL) { rc = -2; break; }
        memcpy(g_fdFacets, b + p, len); g_fdFacetN = (int)(len / 64);
      }
      p += len;
    }
    if (rc == 0) rc = g_fdFacets ? g_fdFacetN : -3;
  }
  free(g_fdBuf); g_fdBuf = NULL; g_fdLen = 0;
  if (rc < 0 && g_fdFacets) { free(g_fdFacets); g_fdFacets = NULL; g_fdFacetN = 0; }
  return rc;
}
// word w (0-7) of facet row i of the last FacetLoad; 0 out of range
static unsigned long long __cdecl IcFdFacetWord(int i, int w) {
  return g_fdFacets && i >= 0 && i < g_fdFacetN && w >= 0 && w < 8 ? g_fdFacets[i * 8 + w] : 0;
}

// World quit (FarDesc.cs OnQuit): the host drops its copy; ops not on disk were never saved, so they go too.
// Returns the ops dropped (the script half counts them; Switch PendOps / PendKB / Host read 0 / 0 / 0 after it).
static int __cdecl IcFdQuit() {
  int was = g_fdMode, dropped = g_fdPendN;
  if (g_fdMode == kFdHost) { AoFdIn q = {}; FdCall(kAoFdQuit, 0, &q, sizeof q, NULL, 0, NULL); AoFdStatus s; FdHostStatus(&s); }
  if (was != kFdFile || g_fdPendN) FdLog("atlas:fd quit: %s, %d ops (%lld KB) not on disk dropped, %ld fallbacks, %ld ops replayed, %ld puts refused this process", was == kFdHost ? "host copy dropped" : "file store", g_fdPendN, g_fdPendBytes >> 10, g_fdFallbacks, g_fdReplayed, g_fdPendRefused);
  FdPendFree();
  free(g_fdBuf); g_fdBuf = NULL; g_fdLen = 0;
  g_fdMode = kFdFile, g_fdKey = 0, g_fdFinished = true;
  return dropped;
}

static int __cdecl IcFdClean() {
  IcFdQuit();
  if (!FdRoot()) return -1;
  wchar_t pat[MAX_PATH], d[MAX_PATH];
  if (_snwprintf(pat, MAX_PATH, L"%s*", g_fdRoot) < 0) return -1;
  WIN32_FIND_DATAW w; HANDLE h = FindFirstFileW(pat, &w);
  if (h == INVALID_HANDLE_VALUE) return 0;
  int n = 0;
  do {
    char k[32]; int i = 0;
    for (; w.cFileName[i] && i < 31; i++) k[i] = (char)w.cFileName[i];
    k[i] = 0;
    if (!(w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || i != 16 || !FdHex16(k)) continue;
    if (_snwprintf(d, MAX_PATH, L"%s%s\\", g_fdRoot, w.cFileName) > 0 && RemoveTree(d)) n++;
  } while (FindNextFileW(h, &w));
  FindClose(h);
  FdLog("atlas:fd clean: %d store folder(s) removed", n);
  return n;
}

static DWORD WINAPI FdBoot(LPVOID) {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_fdDir); ini[MAX_PATH - 1] = 0;
  g_fdOn = (int)GetPrivateProfileIntW(L"FarDesc", L"Enable", 0, ini);
  g_fdVerbose = (int)GetPrivateProfileIntW(L"FarDesc", L"Verbose", 0, ini);
  g_fdMaxGroup = (int)GetPrivateProfileIntW(L"FarDesc", L"MaxGroupSims", 64, ini);
  g_fdPerTick = (int)GetPrivateProfileIntW(L"FarDesc", L"MovesPerTick", 1, ini);
  g_fdHostOn = (int)GetPrivateProfileIntW(L"FarDesc", L"Host", 1, ini);
  g_fdWaitMs = GetPrivateProfileIntW(L"FarDesc", L"HostWaitMs", 120000, ini);
  if (g_fdWaitMs < 1000) g_fdWaitMs = 1000;
  if (g_fdOn < 1 || g_fdOn > 3) { FdLog("atlas:fd off (Enable=%d)", g_fdOn); return 0; }
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (!(stamp == kFdHostStamp && size == kFdHostSize) && !(stamp == kFdEaStamp && (size == kFdEaSize || size == kFdEaSize2))) { FdLog("atlas:fd SKIP not-steam-1.67 (link stamp 0x%08X, image size 0x%08X)", stamp, size); return 0; }
  static const AtlasIcall kIcs[] = {
    { "Atlas.FarDescNative::Switch", (const void*)IcFdSwitch }, { "Atlas.FarDescNative::Log", (const void*)IcFdLog },
    { "Atlas.FarDescNative::Put", (const void*)IcFdPut }, { "Atlas.FarDescNative::GetLen", (const void*)IcFdGetLen },
    { "Atlas.FarDescNative::GetCopy", (const void*)IcFdGetCopy }, { "Atlas.FarDescNative::Drop", (const void*)IcFdDrop },
    { "Atlas.FarDescNative::Scan", (const void*)IcFdScan }, { "Atlas.FarDescNative::ScanId", (const void*)IcFdScanId },
    { "Atlas.FarDescNative::Bytes", (const void*)IcFdBytes }, { "Atlas.FarDescNative::Commit", (const void*)IcFdCommit },
    { "Atlas.FarDescNative::Begin", (const void*)IcFdBegin }, { "Atlas.FarDescNative::Clean", (const void*)IcFdClean },
    { "Atlas.FarDescNative::FacetLoad", (const void*)IcFdFacetLoad }, { "Atlas.FarDescNative::FacetWord", (const void*)IcFdFacetWord },
    { "Atlas.FarDescNative::Quit", (const void*)IcFdQuit } };
  const int n = (int)(sizeof kIcs / sizeof kIcs[0]);
  if (!AtlasIcallsAdd(kIcGroupFarDesc, "fd", kIcs, n)) { FdLog("atlas:fd SKIP internal calls not registered"); return 0; }
  FdLog("atlas:fd native %d on (Enable=%d, Verbose=%d, MaxGroupSims=%d, MovesPerTick=%d, Host=%d, HostWaitMs=%lu), %d internal calls registered, folder %s",
        FD_VERSION, g_fdOn, g_fdVerbose, g_fdMaxGroup, g_fdPerTick, g_fdHostOn, g_fdWaitMs, n, FdRoot() ? "ok" : "MISSING");
  return 0;
}

// patch registry (atlas.cpp, docs/025 §6.1): the boot thread starts when the registry is released, never after a
// stand-down (the script half then finds no calls and stays off)
typedef bool (*AtlasInstallFn)();
void AtlasPatchRegister(const char* name, AtlasInstallFn fn);
bool AtlasStartBoot(LPTHREAD_START_ROUTINE fn);
static bool FdInstall() { return AtlasStartBoot(FdBoot); }

static struct FdStarter {
  FdStarter() {
    HMODULE self = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&FdBoot, &self)) return;
    DWORD n = GetModuleFileNameW(self, g_fdDir, MAX_PATH);
    while (n && g_fdDir[n - 1] != L'\\') n--;
    if (!n) return;
    g_fdDir[n] = 0;
    AtlasPatchRegister("fd", FdInstall);
  }
} g_fdStarter;
