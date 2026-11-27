// Predictive streaming, native half (docs/050 PS-4): switches of [Stream] and the read-ahead worker. Included by
// pagedlots.cpp after born.inl (it uses born's source file, the log and the clock); not a translation unit.
//
// Switches ([Stream] in atlas.ini, all off by default; read at loader A's install, re-read never):
//   Predict=0      1 = the script half orders born page-ins by prediction (mods/atlas/src/Predict.cs) and asks this
//                  file to read ahead. 0 = off: Born.Tick keeps its reactive rule, nothing here runs.
//   ReadAhead=1    with Predict=1: the worker reads a predicted lot's resources from the world file ahead of its
//                  page-in (warms the file cache; the bytes are dropped, never parsed, never handed to EA). 0 = no reads.
//   HorizonS=30    lot lead in seconds (5..600), HurryMs=2000 household wait before finish-now (0..60000),
//   WasteCapMB=16  read-ahead per minute in MB (1..256), Verbose=0.
//   Retain=1       with Predict=1: keep, don't drop (docs/050 §13): speculative page-ins wait while the largest free
//                  block is under TriggerMB=1200 (until ResumeMB=1400); crossings logged. No demotion actuator exists
//                  in this build (born lots have no live page-out), so nothing is demoted yet.
//
// Thread: Warm, Cancel, Count, Quit run on the sim thread (internal calls, group 12 "stream"); the worker owns the
// index and the read buffer and touches no EA state: plain ReadFile on its own handle (FILE_SHARE_READ, as EA opens the
// file). Household rule: nothing here changes game state; a read-ahead only makes a later EA read a cache hit.
// Leaks: the index (16 bytes per world-file entry) and the 256 KB buffer are freed at world quit (Quit) and when the
// source file changes; the size counters are in the summary line.

#include "predictcore.h"

static const int kPsVersion = 1;
static int g_psPredict, g_psReadAhead = 1, g_psHorizonS = 30, g_psHurryMs = 2000, g_psWasteMB = 16, g_psVerbose, g_psRetain = 1, g_psTriggerMB = 1200, g_psResumeMB = 1400;
static CRITICAL_SECTION g_psLock;
static HANDLE g_psWake, g_psThread;
static PsRing g_psRing;
static PsMeter g_psMeter;
static wchar_t g_psSrc[MAX_PATH];      // source file of the queued requests (copied from born's at Warm)
static u64 g_psSrcSize, g_psSrcTime;
// worker-owned
static PsEntry* g_psIdx; static int g_psIdxN; static wchar_t g_psIdxSrc[MAX_PATH]; static u64 g_psIdxSize, g_psIdxTime;
static BYTE* g_psBuf;
static const DWORD kPsBuf = 256 * 1024;
static volatile LONG g_psGen;          // bumped at quit: a read in flight is dropped
static struct { long queued, dup, full, cancelled, warmed, refused, capped, faults, indexLoads; u64 bytes; double worstMs; } psc;
static int g_psLines;

static void PsLog(const char* fmt, ...) {
  if (g_psLines >= 200 && !g_psVerbose) return;   // light: the first 200 lines per session, then counters only
  g_psLines++;
  char m[600]; va_list a; va_start(a, fmt); _vsnprintf(m, sizeof m, fmt, a); va_end(a); m[sizeof m - 1] = 0;
  Log("atlas:stream %s", m);
}

static int PsClamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void PsFreeIndex() { free(g_psIdx); g_psIdx = NULL; g_psIdxN = 0; g_psIdxSrc[0] = 0; g_psIdxSize = g_psIdxTime = 0; }

// worker: (re)loads the index of src when the file changed; false = not usable (logged once per load try)
static bool PsLoadIndex(const wchar_t* src, u64 size, u64 time) {
  if (g_psIdx && !_wcsicmp(src, g_psIdxSrc) && size == g_psIdxSize && time == g_psIdxTime) return true;
  PsFreeIndex();
  psc.indexLoads++;
  HANDLE f = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, NULL);
  if (f == INVALID_HANDLE_VALUE) { PsLog("index-refused open error %lu", GetLastError()); return false; }
  unsigned char h[96]; DWORD got = 0; ps_u32 count = 0, ioff = 0, isize = 0;
  bool ok = ReadFile(f, h, 96, &got, NULL) && got == 96 && PsHeader(h, size, &count, &ioff, &isize) == 0 && count && isize <= (64u << 20);
  unsigned char* idx = ok ? (unsigned char*)malloc(isize) : NULL;
  LARGE_INTEGER at; at.QuadPart = ioff;
  ok = idx && SetFilePointerEx(f, at, NULL, FILE_BEGIN) && ReadFile(f, idx, isize, &got, NULL) && got == isize;
  CloseHandle(f);
  if (ok) { g_psIdx = (PsEntry*)malloc((size_t)count * sizeof(PsEntry)); ok = g_psIdx != NULL; }
  int n = ok ? PsIndex(idx, isize, count, size, g_psIdx, (int)count) : -1;
  free(idx);
  if (n <= 0) { PsFreeIndex(); PsLog("index-refused not a usable DBPF 2 index (entries %u, kept %d)", count, n); return false; }
  PsSort(g_psIdx, n);
  g_psIdxN = n; wcscpy(g_psIdxSrc, src); g_psIdxSize = size; g_psIdxTime = time;
  PsLog("index loaded entries=%d bytes=%u", n, (unsigned)(n * sizeof(PsEntry)));
  return true;
}

// worker: one lot. Returns bytes read, or a negative code: -1 index, -2 open, -3 capped, -4 read, -5 dropped (quit)
static long long PsWarmOne(u64 lot, const wchar_t* src, u64 size, u64 time, LONG gen) {
  if (!PsLoadIndex(src, size, time)) return -1;
  PsRange r[64]; ps_u64 bytes = 0;
  int k = PsLotRanges(g_psIdx, g_psIdxN, lot, r, 64, &bytes);
  if (!k) return 0;
  EnterCriticalSection(&g_psLock);
  bool allow = PsMeterAllow(&g_psMeter, (ps_u64)(Now() / 1000.0), bytes, (ps_u64)g_psWasteMB << 20);
  LeaveCriticalSection(&g_psLock);
  if (!allow) return -3;
  if (!g_psBuf && !(g_psBuf = (BYTE*)malloc(kPsBuf))) return -4;
  HANDLE f = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
  if (f == INVALID_HANDLE_VALUE) return -2;
  long long done = 0;
  for (int i = 0; i < k && done >= 0; i++) {
    LARGE_INTEGER at; at.QuadPart = r[i].off;
    if (!SetFilePointerEx(f, at, NULL, FILE_BEGIN)) { done = -4; break; }
    for (ps_u32 left = r[i].len; left;) {
      if (g_psGen != gen) { done = -5; break; }
      DWORD want = left < kPsBuf ? left : kPsBuf, got = 0;
      if (!ReadFile(f, g_psBuf, want, &got, NULL) || got != want) { done = -4; break; }
      left -= got; done += got;
    }
  }
  CloseHandle(f);
  return done;
}

static DWORD WINAPI PsWorker(LPVOID) {
  for (;;) {
    WaitForSingleObject(g_psWake, INFINITE);
    for (;;) {
      wchar_t src[MAX_PATH]; u64 size, time; LONG gen;
      EnterCriticalSection(&g_psLock);
      u64 lot = PsRingTake(&g_psRing);
      wcscpy(src, g_psSrc); size = g_psSrcSize; time = g_psSrcTime; gen = g_psGen;
      LeaveCriticalSection(&g_psLock);
      if (!lot) break;
      double t = Now();
      long long r = -99;
      __try { r = PsWarmOne(lot, src, size, time, gen); } __except (EXCEPTION_EXECUTE_HANDLER) { r = -99; }
      double ms = Now() - t;
      EnterCriticalSection(&g_psLock);
      if (r >= 0) { psc.warmed++; psc.bytes += (u64)r; if (ms > psc.worstMs) psc.worstMs = ms; }
      else if (r == -3) psc.capped++;
      else if (r == -99) psc.faults++;
      else if (r != -5) psc.refused++;
      LeaveCriticalSection(&g_psLock);
      if (r < 0 && r != -5) PsLog("warm-refused lot=0x%016I64X code %lld", lot, r);
      else if (g_psVerbose) PsLog("warm lot=0x%016I64X bytes=%lld ms=%.2f", lot, r, ms);
    }
    if (g_psGen & 0x40000000) { EnterCriticalSection(&g_psLock); PsFreeIndex(); free(g_psBuf); g_psBuf = NULL; InterlockedAnd(&g_psGen, ~0x40000000L); LeaveCriticalSection(&g_psLock); }
  }
}

// ---- internal calls (group 12 "stream") ----

// 0 Predict, 1 ReadAhead, 2 HorizonS, 3 HurryMs, 4 WasteCapMB, 5 Verbose, 6 version, 7 Retain, 8 TriggerMB, 9 ResumeMB
static int __cdecl IcStreamCfg(int what) {
  switch (what) {
    case 0: return g_psPredict; case 1: return g_psReadAhead; case 2: return g_psHorizonS; case 3: return g_psHurryMs;
    case 4: return g_psWasteMB; case 5: return g_psVerbose; case 6: return kPsVersion; case 7: return g_psRetain;
    case 8: return g_psTriggerMB; case 9: return g_psResumeMB; default: return -1;
  }
}
// largest free block of the address space in MB (VirtualQuery walk; the script half asks every 2 s at most)
static int __cdecl IcStreamHeadroom() {
  MEMORY_BASIC_INFORMATION m; unsigned __int64 largest = 0;
  for (DWORD_PTR a = 0x10000; a < 0xFFFE0000 && VirtualQuery((void*)a, &m, sizeof m); a = (DWORD_PTR)m.BaseAddress + m.RegionSize) {
    if (m.State == MEM_FREE && m.RegionSize > largest) largest = m.RegionSize;
    if ((DWORD_PTR)m.BaseAddress + m.RegionSize < a) break;
  }
  return (int)(largest >> 20);
}
// queue a read-ahead of a born lot: 1 queued, 0 already queued, -1 ring full, -2 off, -3 not a born lot, -4 no source
static int PsWarmImpl(u64 lot) {
  if (g_psPredict != 1 || !g_psReadAhead || !g_psWake) return -2;
  if (!g_bornLive || BornFind(g_set, g_setN, lot) < 0) return -3;
  if (!g_bornSrc[0]) return -4;
  EnterCriticalSection(&g_psLock);
  if (_wcsicmp(g_psSrc, g_bornSrc)) { wcscpy(g_psSrc, g_bornSrc); g_psSrcSize = g_bornSrcSize; g_psSrcTime = g_bornSrcTime; }
  int r = PsRingAdd(&g_psRing, lot);
  if (r == 1) psc.queued++; else if (r == 0) psc.dup++; else psc.full++;
  LeaveCriticalSection(&g_psLock);
  if (r == 1) SetEvent(g_psWake);
  return r;
}
static int __cdecl IcStreamWarm(DWORD lo, DWORD hi) { GUARDED("StreamWarm", PsWarmImpl(lo | (u64)hi << 32)) }
static int PsCancelImpl(u64 lot) {
  if (!g_psWake) return 0;
  EnterCriticalSection(&g_psLock);
  int r = PsRingCancel(&g_psRing, lot);
  if (r) psc.cancelled++;
  LeaveCriticalSection(&g_psLock);
  return r;
}
static int __cdecl IcStreamCancel(DWORD lo, DWORD hi) { GUARDED("StreamCancel", PsCancelImpl(lo | (u64)hi << 32)) }
// counters: 0 queued, 1 dup, 2 full, 3 cancelled, 4 warmed, 5 refused, 6 capped, 7 faults, 8 KB read, 9 index entries,
// 10 index KB, 11 ring length, 12 read buffer KB, 13 worst warm ms
static int __cdecl IcStreamCount(int what) {
  if (!g_psWake) return 0;
  EnterCriticalSection(&g_psLock);
  long v = what == 0 ? psc.queued : what == 1 ? psc.dup : what == 2 ? psc.full : what == 3 ? psc.cancelled : what == 4 ? psc.warmed
         : what == 5 ? psc.refused : what == 6 ? psc.capped : what == 7 ? psc.faults : what == 8 ? (long)(psc.bytes >> 10)
         : what == 9 ? g_psIdxN : what == 10 ? (long)((g_psIdxN * sizeof(PsEntry)) >> 10) : what == 11 ? g_psRing.n
         : what == 12 ? (g_psBuf ? (long)(kPsBuf >> 10) : 0) : what == 13 ? (long)psc.worstMs : -1;
  LeaveCriticalSection(&g_psLock);
  return (int)v;
}
static void PsSummary(const char* tag) {
  Log("atlas:stream summary (%s) queued %ld dup %ld full %ld cancelled %ld warmed %ld refused %ld capped %ld faults %ld read %I64u KB worst %.1f ms index %d entries %u KB ring %d buffer %u KB",
      tag, psc.queued, psc.dup, psc.full, psc.cancelled, psc.warmed, psc.refused, psc.capped, psc.faults, psc.bytes >> 10, psc.worstMs,
      g_psIdxN, (unsigned)((g_psIdxN * sizeof(PsEntry)) >> 10), g_psRing.n, g_psBuf ? (unsigned)(kPsBuf >> 10) : 0u);
}
// world quit: ring emptied, reads in flight dropped, the worker frees the index and the buffer; summary line first
static int PsQuitImpl() {
  if (!g_psWake) return 0;
  EnterCriticalSection(&g_psLock);
  PsSummary("world quit");
  int n = g_psRing.n;
  memset(&g_psRing, 0, sizeof g_psRing); memset(&g_psMeter, 0, sizeof g_psMeter); g_psSrc[0] = 0;
  memset(&psc, 0, sizeof psc);
  InterlockedOr(&g_psGen, 0x40000000L); InterlockedIncrement(&g_psGen);
  LeaveCriticalSection(&g_psLock);
  SetEvent(g_psWake);
  return n;
}
static int __cdecl IcStreamQuit() { GUARDED("StreamQuit", PsQuitImpl()) }

// at loader A's install (patch registry): switches, then the worker when Predict=1
static void PredictInit(const wchar_t* ini) {
  g_psPredict = (int)GetPrivateProfileIntW(L"Stream", L"Predict", 0, ini) == 1 ? 1 : 0;
  g_psReadAhead = (int)GetPrivateProfileIntW(L"Stream", L"ReadAhead", 1, ini) ? 1 : 0;
  g_psHorizonS = PsClamp((int)GetPrivateProfileIntW(L"Stream", L"HorizonS", 30, ini), 5, 600);
  g_psHurryMs = PsClamp((int)GetPrivateProfileIntW(L"Stream", L"HurryMs", 2000, ini), 0, 60000);
  g_psWasteMB = PsClamp((int)GetPrivateProfileIntW(L"Stream", L"WasteCapMB", 16, ini), 1, 256);
  g_psVerbose = (int)GetPrivateProfileIntW(L"Stream", L"Verbose", 0, ini) ? 1 : 0;
  g_psRetain = (int)GetPrivateProfileIntW(L"Stream", L"Retain", 1, ini) ? 1 : 0;
  g_psTriggerMB = PsClamp((int)GetPrivateProfileIntW(L"Stream", L"TriggerMB", 1200, ini), 900, 3000);   // above the 800 MB line
  g_psResumeMB = PsClamp((int)GetPrivateProfileIntW(L"Stream", L"ResumeMB", 1400, ini), g_psTriggerMB + 50, 3500);
  if (g_psPredict && !g_psWake) {
    InitializeCriticalSection(&g_psLock);
    g_psWake = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_psThread = g_psWake ? CreateThread(NULL, 0, PsWorker, NULL, 0, NULL) : NULL;
    if (!g_psThread) { if (g_psWake) CloseHandle(g_psWake); g_psWake = NULL; g_psPredict = 0; }
  }
  Log("atlas:stream start version %d Predict=%d ReadAhead=%d HorizonS=%d HurryMs=%d WasteCapMB=%d Retain=%d TriggerMB=%d ResumeMB=%d Verbose=%d born=%d%s",
      kPsVersion, g_psPredict, g_psReadAhead, g_psHorizonS, g_psHurryMs, g_psWasteMB, g_psRetain, g_psTriggerMB, g_psResumeMB, g_psVerbose, g_bornLive ? 1 : 0,
      g_psPredict ? ", worker on" : (int)GetPrivateProfileIntW(L"Stream", L"Predict", 0, ini) == 1 ? ", SKIP worker not started" : ", off");
}
