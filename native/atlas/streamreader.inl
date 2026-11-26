// Our own script stream reader, native half (docs/035 §4): switches and the stream bytes for the script half
// (mods/atlas/src/ReaderGame.cs). Included by pagedlots.cpp after loadera.inl: it uses loader A's state (the page W1
// checked) and that file's helpers.
//
// Switch: [PagedLots] OwnReader=0 (default off). 1: when loader A is at its call stage, the script half reads the page's
// script stream with our resumable reader over several ticks and EA's single read inside the call is replaced by the
// finished graph. 2: as 1, plus EA's own reader on the same bytes for a record-by-record compare (test only: EA's
// constructors run twice; refused unless TestHarness=1, which only the harness queue sets). ReaderK (records per tick, 1..65536) and ReaderBudgetUs (100..50000) bound one tick.
// Needs LoaderA=1 (the script half only runs it inside loadA). Nothing here writes game memory.
//
// Internal calls:
//   OwnReader(what)          0 switch, 1 budget us, 2 K, 3 Verbose ([PagedLots] Verbose), 4 loader A latched for a save,
//                            5 switches read (0: ask again later; before that every value reads as off)
//   LoadAState()             loader A's stage (0 idle, 1 W1, 2 ready for the call, 3.. after the call); no log line
//   ScriptStream(byte[] dst) the page's script stream (0x06B981ED, instance 1), RefPack unpacked: with a null or short
//                            dst returns -(size) and keeps the bytes; with dst of that size copies and returns size.
//                            Negative codes below -(1 << 28) are refusals (see kSr*), logged with their reason.
static int g_ownReader, g_srBudgetUs = 2000, g_srK = 64, g_srDropped;
static bool g_srInit;                         // switches read (StreamReaderInit runs in loader A's install, after the internal calls)
static BYTE* g_srBytes; static DWORD g_srLen;
static const int kSrState = -(1 << 28) - 1, kSrFile = kSrState - 1, kSrMissing = kSrState - 2, kSrPack = kSrState - 3, kSrCopy = kSrState - 4, kSrChanged = kSrState - 5;

static int SrSelfCheck(const char* file);
static void StreamReaderInit(const wchar_t* ini) {
  g_ownReader = (int)GetPrivateProfileIntW(L"PagedLots", L"OwnReader", 0, ini);
  if (g_ownReader < 0 || g_ownReader > 2) g_ownReader = 0;
  if (g_ownReader == 2 && GetPrivateProfileIntW(L"PagedLots", L"TestHarness", 0, ini) != 1) {
    Log("atlas:reader refused lot=0x0000000000000000 OwnReader=2 needs TestHarness=1 (harness queues only: EA's constructors run twice): OwnReader off");
    g_ownReader = 0;
  }
  g_srK = (int)GetPrivateProfileIntW(L"PagedLots", L"ReaderK", 64, ini);
  if (g_srK < 1) g_srK = 1; if (g_srK > 65536) g_srK = 65536;
  g_srBudgetUs = (int)GetPrivateProfileIntW(L"PagedLots", L"ReaderBudgetUs", 2000, ini);
  if (g_srBudgetUs < 100) g_srBudgetUs = 100; if (g_srBudgetUs > 50000) g_srBudgetUs = 50000;
  if (g_ownReader && SrSelfCheck(NULL)) { Log("atlas:reader start lot=0x0000000000000000 self-check FAIL: OwnReader off"); g_ownReader = 0; }
  Log("atlas:reader start lot=0x0000000000000000 OwnReader=%d ReaderK=%d ReaderBudgetUs=%d Verbose=%d LoaderA=%d%s", g_ownReader, g_srK, g_srBudgetUs,
      g_laVerbose, g_loaderA, g_ownReader && !g_loaderA ? " (OwnReader needs LoaderA=1: off)" : "");
  g_srInit = true;
}

// RefPack (EA QFS) as DBPF 2.0 stores a compressed resource. NULL on any inconsistency.
static BYTE* RefPack(const BYTE* s, DWORD n, DWORD* outLen) {
  DWORD p = 0;
  if (n < 5 || s[1] != 0xFB) return NULL;
  BYTE flags = s[0]; p = 2;
  int sb = flags & 0x80 ? 4 : 3;
  if (flags & 0x01) p += sb;
  if (p + sb > n) return NULL;
  DWORD size = 0; for (int i = 0; i < sb; i++) size = size << 8 | s[p++];
  if (!size || size > 0x10000000) return NULL;
  BYTE* o = (BYTE*)malloc(size); if (!o) return NULL;
  DWORD w = 0;
  for (;;) {
    if (p >= n) break;
    DWORD b0 = s[p++], plain, copy = 0, off = 0;
    if (b0 < 0x80) { if (p + 1 > n) break; DWORD b1 = s[p++]; plain = b0 & 3; copy = ((b0 & 0x1C) >> 2) + 3; off = ((b0 & 0x60) << 3) + b1 + 1; }
    else if (b0 < 0xC0) { if (p + 2 > n) break; DWORD b1 = s[p++], b2 = s[p++]; plain = b1 >> 6; copy = (b0 & 0x3F) + 4; off = ((b1 & 0x3F) << 8) + b2 + 1; }
    else if (b0 < 0xE0) { if (p + 3 > n) break; DWORD b1 = s[p++], b2 = s[p++], b3 = s[p++]; plain = b0 & 3; copy = ((b0 & 0x0C) << 6) + b3 + 5; off = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1; }
    else if (b0 < 0xFC) plain = ((b0 & 0x1F) << 2) + 4;
    else { plain = b0 & 3; if (p + plain > n || w + plain > size) break; memcpy(o + w, s + p, plain); w += plain; *outLen = w; if (w == size) return o; break; }
    if (p + plain > n || w + plain + copy > size || off > w + plain) break;
    memcpy(o + w, s + p, plain); w += plain; p += plain;
    for (DWORD i = 0; i < copy; i++, w++) o[w] = o[w - off]; // byte by byte: the ranges may overlap
  }
  free(o); return NULL;
}

// The script stream (0x06B981ED, instance 1) of a package in memory, into g_srBytes. 0 or a kSr* code.
static int SrFind(const BYTE* f, DWORD n) {
  free(g_srBytes); g_srBytes = NULL; g_srLen = 0;
  int r = kSrMissing;
  if (n >= 96 && !memcmp(f, "DBPF", 4) && *(const DWORD*)(f + 4) == 2) {
    DWORD count = *(const DWORD*)(f + 36), isize = *(const DWORD*)(f + 44), ioff = *(const DWORD*)(f + 64);
    if (ioff >= 96 && (u64)ioff + isize <= n && isize >= 4) {
      const DWORD* q = (const DWORD*)(f + ioff), * end = (const DWORD*)(f + ioff + (isize & ~3u));
      DWORD flags = *q++, k[4] = { 0, 0, 0, 0 };
      bool bad = false;
      for (int i = 0; i < 4 && !bad; i++) if (flags & (1u << i)) { if (q >= end) bad = true; else k[i] = *q++; }
      for (DWORD e = 0; e < count && !bad && r == kSrMissing; e++) {
        DWORD v[4];
        for (int i = 0; i < 4; i++) if (flags & (1u << i)) v[i] = k[i]; else { if (q >= end) { bad = true; break; } v[i] = *q++; }
        if (bad || q + 4 > end) { bad = true; break; }
        DWORD off = q[0], fsz = q[1] & 0x7FFFFFFF, csz = q[2]; WORD comp = (WORD)q[3]; q += 4;
        if (v[0] != kTypeScript || v[2] != 0 || v[3] != 1) continue;   // (type, instance 1); group not checked, as EA's open
        if ((u64)off + fsz > n) { r = kSrFile; break; }
        if (comp == 0) { g_srBytes = (BYTE*)malloc(fsz ? fsz : 1); if (g_srBytes) { memcpy(g_srBytes, f + off, fsz); g_srLen = fsz; r = 0; } else r = kSrCopy; }
        else if (comp == 0xFFFF) { DWORD got = 0; g_srBytes = RefPack(f + off, fsz, &got); if (g_srBytes && got == csz) { g_srLen = got; r = 0; } else { free(g_srBytes); g_srBytes = NULL; r = kSrPack; } }
        else r = kSrPack;
      }
    }
  }
  return r;
}

// The script stream of the page loader A checked
static int SrLoad() {
  if (la.state != 2) return kSrState;
  DWORD n = 0; BYTE* f = ReadAll(la.page, &n);
  if (!f) return kSrFile;
  if (n != la.h.pkgLength || Crc32(f, n) != la.h.pkgCrc) { free(f); return kSrChanged; } // not the bytes W1 checked
  int r = SrFind(f, n);
  free(f);
  return r;
}

// Self-check: a hand-built RefPack stream (literal run, overlapping back copy, stop code with a literal) and two damaged
// copies; with a file name on the command line also that package's script stream, logged as size and CRC-32 so that
// tools/stream-reader-check.ts can compare it with its own decoder. Returns the failed count.
static int SrSelfCheck(const char* file) {
  int fails = 0, checks = 0;
  static const BYTE kVec[] = { 0x10, 0xFB, 0x00, 0x00, 0x0A, 0xE0, 'a', 'b', 'c', 'a', 0x08, 0x02, 0xFD, 'X' };
  DWORD got = 0; BYTE* o = RefPack(kVec, sizeof kVec, &got);
  checks++; if (!o || got != 10 || memcmp(o, "abcabcabcX", 10)) fails++; free(o);
  BYTE bad[sizeof kVec]; memcpy(bad, kVec, sizeof kVec); bad[11] = 0x20;   // back copy before the start
  checks++; o = RefPack(bad, sizeof bad, &got); if (o) { fails++; free(o); }
  checks++; o = RefPack(kVec, sizeof kVec - 1, &got); if (o) { fails++; free(o); } // truncated
  if (file && *file) {
    char path[MAX_PATH]; strncpy(path, file + (*file == '"'), MAX_PATH - 1); path[MAX_PATH - 1] = 0; // rundll32 keeps the quotes
    for (char* q = path + strlen(path); q > path && (q[-1] == '"' || q[-1] == ' '); ) *--q = 0;
    wchar_t w[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, path, -1, w, MAX_PATH);
    DWORD n = 0; BYTE* f = ReadAll(w, &n);
    int r = f ? SrFind(f, n) : kSrFile;
    checks++; if (r) fails++;
    Log("atlas:reader self-check-file lot=0x0000000000000000 %s: code %d, %u bytes, crc 0x%08X", path, r, g_srLen, r ? 0 : Crc32(g_srBytes, g_srLen));
    free(f); free(g_srBytes); g_srBytes = NULL; g_srLen = 0;
  }
  Log("atlas:reader self-check lot=0x0000000000000000 %d checks, %d failed: %s", checks, fails, fails ? "FAIL" : "PASS");
  return fails;
}
#pragma comment(linker, "/EXPORT:AtlasReaderSelfCheck=_AtlasReaderSelfCheck@16")
extern "C" void CALLBACK AtlasReaderSelfCheck(HWND, HINSTANCE, LPSTR cmd, int) { SrSelfCheck(cmd); }

static int ScriptStream(BYTE* dst, int cap) {
  if (!dst || cap < (int)g_srLen || !g_srBytes) {
    int r = SrLoad();
    if (r) {
      static const char* kWhy[] = { "loader A is not at its call stage", "page file not read", "no script stream (0x06B981ED, 1) in the page", "stream compression not RefPack or RefPack damaged", "out of memory", "page length or crc changed since W1" };
      Log("atlas:reader stream-refused lot=0x%016I64X %s (code %d)", la.h.lotId, kWhy[kSrState - r], r);
      return r;
    }
    if (!dst || cap < (int)g_srLen) return -(int)g_srLen;
  }
  memcpy(dst, g_srBytes, g_srLen);
  int n = (int)g_srLen;
  free(g_srBytes); g_srBytes = NULL; g_srLen = 0;
  return n;
}

// loader A abort and world quit: stream bytes the script half never took
static void SrDrop() {
  if (!g_srBytes) return;
  g_srDropped++;
  Log("atlas:reader dropped lot=0x%016I64X %u stream bytes the script half did not take freed (%d this session)", la.h.lotId, g_srLen, g_srDropped);
  free(g_srBytes); g_srBytes = NULL; g_srLen = 0;
}

static int __cdecl IcOwnReader(int what) {
  switch (what) { case 0: return g_loaderA ? g_ownReader : 0; case 1: return g_srBudgetUs; case 2: return g_srK; case 3: return g_laVerbose; case 4: return la.saving ? 1 : 0; case 5: return g_srInit ? 1 : 0; }
  return -1;
}
static int __cdecl IcLoadAState() { return la.state; }
// a MonoArray of bytes: data at +16 (sims3-modernization autshadow-run.cpp); the length comes from the script half
static int __cdecl IcScriptStream(BYTE* arr, int cap) {
  int r = kSrCopy;
  __try { r = ScriptStream(arr ? arr + 16 : NULL, arr ? cap : 0); }
  __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { Log("atlas:reader fault lot=0x%016I64X in ScriptStream", la.h.lotId); r = kSrCopy; }
  return r;
}
