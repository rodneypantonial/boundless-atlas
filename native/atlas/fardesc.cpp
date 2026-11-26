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
// Files live under <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\fd\<key16>\ (key = the game guid, 16
// lower-case hex digits, checked here; no path is ever built from other script text). The .sims3 never holds any of
// it (memory rule: no mod data in saves; Atlas: pages are save data). With the switch off nothing is registered, the
// script half's first call throws and it stays off. Steam 1.67 only (link stamp as the other Atlas features).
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

#define FD_VERSION 1
extern const int g_verFd = FD_VERSION;  // atlas.cpp start line

static const DWORD kFdHostStamp = 0x52DEC247, kFdHostSize = 0x00E5A000;  // TS3W.exe Steam 1.67
static const int kFdMaxRecord = 8 << 20;                                  // FarDescCore.kMaxRecordBytes
static const int kFdMaxScan = 65536;

static wchar_t g_fdDir[MAX_PATH], g_fdRoot[MAX_PATH];
static int g_fdOn, g_fdVerbose, g_fdMaxGroup, g_fdPerTick, g_fdLen, g_fdScanN;
static unsigned char* g_fdBuf;
static unsigned long long* g_fdScan;
static long long g_fdScanBytes;

static void FdLog(const char* fmt, ...) {
  wchar_t path[MAX_PATH]; _snwprintf(path, MAX_PATH, L"%satlas.log", g_fdDir); path[MAX_PATH - 1] = 0;
  FILE* f = _wfopen(path, L"a"); if (!f) return;
  va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
  fputc('\n', f); fclose(f);
}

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
#endif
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
}

static bool FdHex16(const char* k) {
  for (int i = 0; i < 16; i++) if (!((k[i] >= '0' && k[i] <= '9') || (k[i] >= 'a' && k[i] <= 'f'))) return false;
  return k[16] == 0;
}

// <root><key16>\<sub>\ (sub: work, save, save.new, save.old); created when make
static bool FdDir(const void* keyStr, const wchar_t* sub, wchar_t* out, bool make) {
  char k[32];
  if (FdStr(keyStr, k, sizeof k) != 16 || !FdHex16(k) || !FdRoot()) return false;
  if (_snwprintf(out, MAX_PATH, L"%s%S", g_fdRoot, k) < 0) return false;
  out[MAX_PATH - 1] = 0;
  if (make) CreateDirectoryW(out, NULL);
  if (sub) { size_t n = wcslen(out); if (_snwprintf(out + n, MAX_PATH - n, L"\\%s", sub) < 0) return false; if (make) CreateDirectoryW(out, NULL); }
  size_t n = wcslen(out); if (n + 2 >= MAX_PATH) return false;
  out[n] = L'\\'; out[n + 1] = 0;
  return !make || GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES;
}

static bool FdFile(const void* key, unsigned long long group, wchar_t* path, bool make) {
  wchar_t d[MAX_PATH];
  if (!FdDir(key, L"work", d, make)) return false;
  return _snwprintf(path, MAX_PATH, L"%s%016llx.fdr", d, group) > 0;
}

static int __cdecl IcFdSwitch(const void* name) {
  char s[64]; FdStr(name, s, sizeof s);
  if (!strcmp(s, "Enable")) return g_fdOn;
  if (!strcmp(s, "Verbose")) return g_fdVerbose;
  if (!strcmp(s, "Version")) return FD_VERSION;
  if (!strcmp(s, "MaxGroupSims")) return g_fdMaxGroup;
  if (!strcmp(s, "MovesPerTick")) return g_fdPerTick;
  if (!strcmp(s, "ThreadId")) return (int)GetCurrentThreadId();  // the script half compares the sim thread with the thread it booted on
  return -1;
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

static int __cdecl IcFdPut(const void* key, unsigned long long group, void* arr, int len) {
  if (len <= 0 || len > kFdMaxRecord) return 1;
  const unsigned char* d = FdArr(arr, len, false);
  if (!d) return 2;
  wchar_t path[MAX_PATH];
  if (!FdFile(key, group, path, true)) return 7;
  return WriteWhole(path, d, (DWORD)len);
}

static int __cdecl IcFdGetLen(const void* key, unsigned long long group) {
  g_fdLen = 0;
  if (g_fdBuf) { free(g_fdBuf); g_fdBuf = NULL; }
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
  if (!FdDir(key, L"work", d, false)) return -1;
  if (!g_fdScan && !(g_fdScan = (unsigned long long*)malloc(sizeof(unsigned long long) * kFdMaxScan))) return -1;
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

// save\ is replaced as a whole: save.new\ filled, save\ -> save.old\, save.new\ -> save\, save.old\ removed
// fromKey: the key the session loaded (its work folder holds the store now); toKey: the key of the save just written
// (Save As gives the save another game guid). from == to: the plain case. from != to: the work folder is copied to the
// new key too, so play goes on under it.
static int __cdecl IcFdCommit(const void* fromKey, const void* toKey) {
  wchar_t work[MAX_PATH], save[MAX_PATH], nw[MAX_PATH], old[MAX_PATH], toWork[MAX_PATH];
  if (!FdDir(fromKey, L"work", work, true) || !FdDir(toKey, L"work", toWork, true) || !FdDir(toKey, L"save", save, false)
      || !FdDir(toKey, L"save.new", nw, false) || !FdDir(toKey, L"save.old", old, false)) return 1;
  if (wcscmp(work, toWork) && CopyRecords(work, toWork) < 0) return 5;
  if (Exists(nw)) RemoveTree(nw);
  if (CopyRecords(work, nw) < 0) { RemoveTree(nw); return 2; }
  if (Exists(old)) RemoveTree(old);
  wchar_t s[MAX_PATH], n[MAX_PATH], o[MAX_PATH];
  wcscpy(s, save); NoSlash(s); wcscpy(n, nw); NoSlash(n); wcscpy(o, old); NoSlash(o);
  if (Exists(s) && !MoveFileExW(s, o, MOVEFILE_WRITE_THROUGH)) { RemoveTree(nw); return 3; }
  if (!MoveFileExW(n, s, MOVEFILE_WRITE_THROUGH)) { if (Exists(o)) MoveFileExW(o, s, MOVEFILE_WRITE_THROUGH); return 4; }
  RemoveTree(old);
  return 0;
}

// world load: a save.old\ without save\ is a commit cut between its renames (put it back); then work\ = save\ (copied)
static int __cdecl IcFdBegin(const void* key) {
  wchar_t work[MAX_PATH], save[MAX_PATH], nw[MAX_PATH], old[MAX_PATH];
  if (!FdDir(key, L"work", work, true) || !FdDir(key, L"save", save, false) || !FdDir(key, L"save.new", nw, false) || !FdDir(key, L"save.old", old, false)) return -1;
  wchar_t s[MAX_PATH], o[MAX_PATH];
  wcscpy(s, save); NoSlash(s); wcscpy(o, old); NoSlash(o);
  if (!Exists(s) && Exists(o)) { if (!MoveFileExW(o, s, MOVEFILE_WRITE_THROUGH)) return -2; FdLog("atlas:fd store: save.old put back as save (commit cut between renames)"); }
  if (Exists(nw)) RemoveTree(nw);
  if (Exists(o)) RemoveTree(old);
  if (!Exists(s)) return EmptyFiles(work) ? 0 : -3;  // no save of this key yet: an empty store
  int r = CopyRecords(save, work);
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

static int __cdecl IcFdClean() {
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
  if (g_fdOn < 1 || g_fdOn > 3) { FdLog("atlas:fd off (Enable=%d)", g_fdOn); return 0; }
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (stamp != kFdHostStamp || size != kFdHostSize) { FdLog("atlas:fd SKIP not-steam-1.67 (link stamp 0x%08X, image size 0x%08X)", stamp, size); return 0; }
  static const AtlasIcall kIcs[] = {
    { "Atlas.FarDescNative::Switch", (const void*)IcFdSwitch }, { "Atlas.FarDescNative::Log", (const void*)IcFdLog },
    { "Atlas.FarDescNative::Put", (const void*)IcFdPut }, { "Atlas.FarDescNative::GetLen", (const void*)IcFdGetLen },
    { "Atlas.FarDescNative::GetCopy", (const void*)IcFdGetCopy }, { "Atlas.FarDescNative::Drop", (const void*)IcFdDrop },
    { "Atlas.FarDescNative::Scan", (const void*)IcFdScan }, { "Atlas.FarDescNative::ScanId", (const void*)IcFdScanId },
    { "Atlas.FarDescNative::Bytes", (const void*)IcFdBytes }, { "Atlas.FarDescNative::Commit", (const void*)IcFdCommit },
    { "Atlas.FarDescNative::Begin", (const void*)IcFdBegin }, { "Atlas.FarDescNative::Clean", (const void*)IcFdClean },
    { "Atlas.FarDescNative::FacetLoad", (const void*)IcFdFacetLoad }, { "Atlas.FarDescNative::FacetWord", (const void*)IcFdFacetWord } };
  if (!AtlasIcallsAdd(kIcGroupFarDesc, "fd", kIcs, 14)) { FdLog("atlas:fd SKIP internal calls not registered"); return 0; }
  FdLog("atlas:fd native %d on (Enable=%d, Verbose=%d, MaxGroupSims=%d, MovesPerTick=%d), 14 internal calls registered, folder %s",
        FD_VERSION, g_fdOn, g_fdVerbose, g_fdMaxGroup, g_fdPerTick, FdRoot() ? "ok" : "MISSING");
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
