// Born paged, BP-1 and BP-2 of docs/036 (Rodney 2026-11-26: any save may hold skipped far lots empty, their contents
// in our page files). Included by pagedlots.cpp after loadera.inl; not a translation unit.
//
// Switch: [PagedLots] BornPaged=0 (default off). Needs Probe=1 (the internal calls are registered with the probe's)
// and Steam 1.67 (the probe's gate). Off: one start line, the lot vtable is never written.
//
// BP-1, first-visit skip. The plain-lot vtable slot +0x24 (0x0106528C, EA's 0xC70320, the object load that
// Lot_LoadObjectLayer 0xACE0D0 calls at 0xACE19F once the empty layer lot+0x2D0 exists) points at BornThunk. The
// thunk skips a lot (returns 1, clears the transform flag; EA then names and scene-adds the empty layer) only when all
// hold, else it calls EA's 0xC70320 unchanged:
//   - a world load is running (world manager +0x41 still 0), so P1's and loader A's own page-ins are never touched;
//   - plain lot vtable, not the active lot (lot+0xC1);
//   - per-lot script state (script context of the set: +0x42 = 0, nothing begun): a load from a .world file. A save
//     load (+0x42 = 1, one world-level stream) is never skipped (docs/036 §2);
//   - the source package in lot+0x3A8 is an EA DBPF file package (vtable 0xFB2600), its path read from the string
//     at +0x24 (begin) / +0x28 (end), as its slot +0x28 0x6E8400 returns it;
//   - the lot is on the skip list of that world file, ts3native\lw\born-skip\<world file key>.txt, written by the
//     script half's "born mark" with P1's rules (community lot, no household, not a purchasable venue type, no
//     rabbit hole, urnstone or houseboat, only EA gameplay classes) and the docs/038 pins (classes with a world-start fixup, apartment shells). Lines
//     "<lot id hex> <objects> <class census> <lot worth>".
// The page of a skipped lot is the world file itself: page-in = P1's In with the world file opened read-only as the
// page (key table group 0xF0B54D, lot vtable +0x24, transform fix-up 0xAB5130 as EA, names), through loader A when
// LoaderA=1 (W1 checks the file's size and time instead of a page header).
//
// BP-2, saves. A lot still empty is saved empty (allowed). Per save, ts3native\lw\<save key>\<world key>\
// born.<clock ticks hex>.txt names the empty lots and the world file (size, time, path); the newest 5 per world are
// kept (docs/027 rule 6). A load from a save reads the manifest whose game guid and clock ticks match; none = the lots
// stay empty, logged, one notice. The save gate refuses a normal save while a born page-in is in flight (the travel
// save drains through loader A's handler); a page-in that left a lot partly built sets save-guard source 6.
//
// Household Sims: household, active and near-household lots are never skipped or left empty: the active lot natively
// here, the rest by the script half, which pages a lot in at once when the household or selected Sim nears it,
// refers to it, owns it, or a Sim of unknown scope does. [Experimental] HouseholdToo has no effect.
//
// docs/036 review fixes (2026-11-26): the skip list carries the world file's size and time (a list of another version of
// the file is refused whole and removed); the thunk also checks the native lot type (lot+0x408, 1 = community; read by
// World_GetLotType 0x787FF0); a page-in must create exactly the vanilla object count; a lot found with objects of
// another source at page-in (-7) stays born with the "foreign" flag (no save block, kept in the manifest); manifests are
// written to a temp file in the save's Pre handler and committed in its Post handler; a ledger (lw\born-ledger.txt)
// remembers every save key and world that has manifests, so a missing folder is reported, not taken for "never born".
//
// Logging: one start line; one "atlas:born load-summary" line per world load with counters; one line per page-in,
// manifest written or read; one line per skipped lot only with [PagedLots] Verbose=1.

#define kBornSlot ATLAS_A(0x0106528C)
#define kBornTransformFix ATLAS_A(0x00AB5130)
// born version 4: version 3 (0-lot manifests, fallback rule, dirty byte put back, page-in vs rebase; review 2026-11-27)
// plus the docs/050 predictor hooks ([Stream] Predict, group 12), merged in atlas-main18
static const int kBornVersion = 4, kBornMax = 512, kBornKeep = 5;
extern const int g_verBorn = kBornVersion;  // atlas.cpp start line
static int g_born, g_bornVerbose;
static bool g_bornLive;                        // the slot holds BornThunk
struct BornLot { u64 id; DWORD count, census, worth, flags; };  // vanilla object count, class census, lot worth (T9); flags kBornForeign
static const DWORD kBornForeign = 1;   // the lot holds objects of another source (a Sim dropped or moved them there); still born
static BornLot g_skip[kBornMax]; static int g_skipN;          // skip list of g_skipFor
static wchar_t g_skipFor[MAX_PATH];
static BornLot g_set[kBornMax]; static int g_setN;            // lots empty by born paged in this world
static wchar_t g_bornSrc[MAX_PATH]; static u64 g_bornSrcSize, g_bornSrcTime;  // the world file of every lot in g_set
static struct { LONG calls, skipped, why[11]; double eaMs; bool summarised; DWORD srcVt; } bc;
static const char* const kBornWhy[11] = { "skip", "world loaded", "not a plain lot", "active lot", "save load (world-level script state)",
                                         "source not a DBPF file", "not listed", "set full", "other world file", "fault", "not a community lot" };
static int g_bornFail; static u64 g_bornFailLot;  // test hook: the next n page-ins of that one lot fail at the source check (born mark op 3)
// pure (self-checked): true = this page-in of lot `req` is one of the armed failures; other lots never use them up
static bool BornFailHit(u64 req) { if (g_bornFail <= 0 || !g_bornFailLot || req != g_bornFailLot) return false; g_bornFail--; return true; }

// ---- pure helpers (self-checked) ----

static void BornNarrow(const wchar_t* w, char* out, size_t cap) {
  size_t i = 0; for (; w[i] && i + 1 < cap; i++) out[i] = w[i] >= 0x20 && w[i] < 0x7F ? (char)w[i] : '_';
  out[i] = 0;
}
// skip-list file of a world file: lw\born-skip\<file name as a key>.txt
static bool BornListPath(const wchar_t* world, wchar_t* out) {
  char n[MAX_PATH], k[128]; BornNarrow(world, n, sizeof n); Key(n, "world", k, sizeof k);
  return Root() && _snwprintf(out, MAX_PATH, L"%sborn-skip\\%S.txt", g_root, k) > 0;
}
// "<id hex> <objects> <census hex> <worth>" lines, '#' comments; returns entries read
static int BornParseList(const char* p, size_t n, BornLot* out, int cap) {
  int k = 0; char line[160];
  for (size_t i = 0; i < n && k < cap;) {
    size_t j = 0; while (i < n && p[i] != '\n') { if (j + 1 < sizeof line) line[j++] = p[i]; i++; } i++; line[j] = 0;
    u64 id = 0; unsigned long c = 0, h = 0, w = 0, f = 0;
    if (line[0] == '#' || sscanf(line, "%I64x %lu %lx %lu %lu", &id, &c, &h, &w, &f) < 1 || !id) continue;
    out[k].id = id; out[k].count = c; out[k].census = h; out[k].worth = w; out[k].flags = f; k++;
  }
  return k;
}
static int BornFind(const BornLot* a, int n, u64 id) { for (int i = 0; i < n; i++) if (a[i].id == id) return i; return -1; }
// manifest text: header line, then one line per lot; the path is the rest of the header line (UTF-8)
static int BornFormat(char* out, size_t cap, u64 guid, u64 ticks, u64 size, u64 time, const wchar_t* src, const BornLot* lots, int n) {
  char path[MAX_PATH * 3]; if (!WideCharToMultiByte(CP_UTF8, 0, src, -1, path, sizeof path, NULL, NULL)) return -1;
  int k = _snprintf(out, cap, "atlas-born 1 guid=%016I64x ticks=%016I64x size=%I64u time=%016I64x src=%s\n", guid, ticks, size, time, path);
  for (int i = 0; i < n && k > 0 && (size_t)k < cap; i++) {
    int m = _snprintf(out + k, cap - k, "%016I64x %lu %08lx %lu %lu\n", lots[i].id, lots[i].count, lots[i].census, lots[i].worth, lots[i].flags);
    k = m < 0 ? -1 : k + m;
  }
  return k > 0 && (size_t)k < cap ? k : -1;
}
static int BornParse(const char* p, size_t n, u64* guid, u64* ticks, u64* size, u64* time, wchar_t* src, BornLot* lots, int cap) {
  const char* e = (const char*)memchr(p, '\n', n);
  if (!e) return -1;
  char head[MAX_PATH * 3 + 200]; size_t hl = (size_t)(e - p); if (hl >= sizeof head) return -1;
  memcpy(head, p, hl); head[hl] = 0;
  int at = 0;
  if (sscanf(head, "atlas-born 1 guid=%I64x ticks=%I64x size=%I64u time=%I64x src=%n", guid, ticks, size, time, &at) != 4 || !at) return -1;
  if (!MultiByteToWideChar(CP_UTF8, 0, head + at, -1, src, MAX_PATH) || !src[0]) return -1;
  return BornParseList(e + 1, n - hl - 1, lots, cap);
}
static const char* BornSwap(DWORD at, DWORD want, DWORD put) {
  if (!Readable(at, 4)) return "slot not mapped";
  if (RD(at) != want) return "slot does not hold the expected function (another module's hook or another build)";
  DWORD old = 0;
  if (!VirtualProtect((void*)(DWORD_PTR)at, 4, PAGE_READWRITE, &old)) return "VirtualProtect failed";
  InterlockedExchange((LONG*)(DWORD_PTR)at, (LONG)put);
  VirtualProtect((void*)(DWORD_PTR)at, 4, old, &old);
  return RD(at) == put ? NULL : "read-back differs";
}

// ---- the skip decision ----

// path of the DBPF file package a lot was loaded from (lot+0x3A8 stream context, +0 package)
static bool BornSource(DWORD lot, wchar_t* out) {
  DWORD pkg = RD(lot + 0x3A8);
  if (!pkg || !Readable(pkg, 0x30)) return false;
  if (RD(pkg) != kPkgVtable) { bc.srcVt = RD(pkg); return false; }
  DWORD b = RD(pkg + 0x24), e = RD(pkg + 0x28), n = (e - b) / 2;
  if (!b || e <= b || n >= MAX_PATH || !Readable(b, n * 2)) return false;
  memcpy(out, (const void*)(DWORD_PTR)b, n * 2); out[n] = 0;
  return true;
}
static bool BornStat(const wchar_t* path, u64* size, u64* time);
// skip-list header: the world file version it was written for
static bool BornListHead(const char* p, size_t n, u64* size, u64* time) {
  char head[120]; size_t i = 0; for (; i < n && i + 1 < sizeof head && p[i] != '\n'; i++) head[i] = p[i]; head[i] = 0;
  return sscanf(head, "# atlas born-skip 2 size=%I64u time=%I64x", size, time) == 2;
}
static void BornReadList(const wchar_t* world) {
  if (!_wcsicmp(world, g_skipFor)) return;
  wcscpy(g_skipFor, world); g_skipN = 0;
  wchar_t f[MAX_PATH]; DWORD n = 0; BYTE* p = BornListPath(world, f) ? ReadAll(f, &n) : NULL;
  u64 ls = 0, lt = 0, ws = 0, wt = 0;
  const char* bad = !p ? NULL : !BornListHead((const char*)p, n, &ls, &lt) ? "no version header" : !BornStat(world, &ws, &wt) ? "world file not readable"
                  : ls != ws || lt != wt ? "written for another version of the world file" : NULL;
  if (p && !bad) g_skipN = BornParseList((const char*)p, n, g_skip, kBornMax);
  free(p);
  if (bad) { DeleteFileW(f); Log("atlas:born list world=%S refused whole and removed: %s", Rel(f), bad); return; }
  Log("atlas:born list world=%S lots=%d%s", Rel(f), g_skipN, p ? "" : " (no list file)");
}
// 0 = skip; else the reason (kBornWhy)
static int BornWhy(DWORD wm, DWORD lot, DWORD set, u64* id, wchar_t* src) {
  if (!wm || !Readable(wm, 0xB4) || RB(wm + 0x41)) return 1;
  if (!Readable(lot, 0x410) || RD(lot) != kLotVtable) return 2;
  if (RB(lot + 0xC1)) return 3;
  if (RD(lot + 0x408) != 1) return 10;             // LotType: 0 residential, 1 commercial (community), 2 tutorial
  DWORD sc = set && Readable(set, 0x40) ? ScriptCtx((const BYTE*)(DWORD_PTR)set, NULL, NULL) : 0;
  if (!sc || RB(sc + 0x42) || RB(sc + 0x40) || RB(sc + 0x41)) return 4;
  if (!BornSource(lot, src)) return 5;
  BornReadList(src);
  *id = RD(lot + 0x48) | (u64)RD(lot + 0x4C) << 32;
  if (BornFind(g_skip, g_skipN, *id) < 0) return 6;
  if (g_setN >= kBornMax) return 7;
  if (g_setN && _wcsicmp(src, g_bornSrc)) return 8;
  return 0;
}
static bool BornStat(const wchar_t* path, u64* size, u64* time) {
  WIN32_FILE_ATTRIBUTE_DATA a;
  if (!GetFileAttributesExW(path, GetFileExInfoStandard, &a)) return false;
  *size = (u64)a.nFileSizeHigh << 32 | a.nFileSizeLow; *time = (u64)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
  return true;
}
static DWORD __fastcall BornThunk(P lot, P, DWORD ctx, DWORD table, DWORD set, BYTE* flag) {
  InterlockedIncrement(&bc.calls);
  u64 id = 0; int why = 9; wchar_t src[MAX_PATH];
  __try { why = BornWhy(World(), (DWORD)(DWORD_PTR)lot, set, &id, src); }
  __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { why = 9; }
  if (why) {
    bc.why[why]++;
    if (why == 1) return T4(aLotLoad, lot, ctx, table, set, flag);   // not a world load: no timing, no counting noise
    double t = Now(); DWORD r = T4(aLotLoad, lot, ctx, table, set, flag); bc.eaMs += Now() - t;
    return r;
  }
  if (!g_setN) { wcscpy(g_bornSrc, src); if (!BornStat(src, &g_bornSrcSize, &g_bornSrcTime)) g_bornSrcSize = g_bornSrcTime = 0; }
  int k = BornFind(g_skip, g_skipN, id);
  g_set[g_setN++] = g_skip[k];
  bc.skipped++; bc.summarised = false;
  if (flag) *flag = 0;                         // no transform fix-up on the empty layer
  if (g_bornVerbose) Log("atlas:born skip lot=0x%016I64X vanilla objects %lu", id, g_skip[k].count);
  return 1;
}

// ---- page-in source (In and loader A's W1) ----

static bool BornPage(PageHeader* h, wchar_t* page) {
  int k = BornFind(g_set, g_setN, g_bornReq);
  u64 size = 0, time = 0;
  if (k < 0 || !g_bornSrc[0] || !BornStat(g_bornSrc, &size, &time) || size != g_bornSrcSize || time != g_bornSrcTime) return false;
  if (BornFailHit(g_bornReq)) return false;
  // EA opens the page as its package open does: stream open (1, 3, 1, 2) = 0x4DB4C0 GENERIC_READ, OPEN_EXISTING,
  // FILE_SHARE_READ, random access. The same open here first, so a sharing violation is a clear refusal, not EA's.
  HANDLE fh = CreateFileW(g_bornSrc, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (fh == INVALID_HANDLE_VALUE) { Log("atlas:born source-open lot=0x%016I64X error %lu %S", g_bornReq, GetLastError(), Rel(g_bornSrc)); return false; }
  CloseHandle(fh);
  memset(h, 0, sizeof *h);
  h->lotId = g_bornReq; h->objectCount = g_set[k].count; h->censusHash = g_set[k].census;
  wcscpy(page, g_bornSrc);
  return true;
}

// ---- internal calls ----

static void BornSummary() {
  if (bc.summarised || !bc.calls) return;
  bc.summarised = true;
  char w[400]; int k = 0;
  for (int i = 1; i < 10; i++) if (bc.why[i]) k += _snprintf(w + k, sizeof w - k, "%s%s %ld", k ? ", " : "", kBornWhy[i], bc.why[i]);
  w[k > 0 ? k : 0] = 0;
  Log("atlas:born load-summary lots %ld, skipped %ld, EA's load %.1f ms for the rest; not skipped: %s%s", bc.calls - bc.why[1], bc.skipped, bc.eaMs, k ? w : "none",
      bc.why[5] && bc.srcVt ? " (a source package had vtable other than 0xFB2600)" : "");
}
static int BornCountImpl() { if (!g_bornLive) return -1; BornSummary(); return g_setN; }
static int __cdecl IcBornCount() { GUARDED("BornCount", BornCountImpl()) }
static u64 __cdecl IcBornId(int i) { return i >= 0 && i < g_setN ? g_set[i].id : 0; }
// rings.cpp PX-3 (docs/066): ids of the lots still empty (skipped at load, not paged in yet, the one in flight
// included), at most cap; -1 when born paging is off. Sim thread, as the born internal calls.
int AtlasBornPending(u64* out, int cap) {
  if (!g_bornLive) return -1;
  int n = g_setN < cap ? g_setN : cap;
  for (int i = 0; i < n; i++) out[i] = g_set[i].id;
  return n;
}
static DWORD __cdecl IcBornExpect(DWORD lo, DWORD hi, int what) {
  int k = BornFind(g_set, g_setN, lo | (u64)hi << 32);
  return k < 0 ? 0 : what == 3 ? g_set[k].flags : what == 2 ? g_set[k].worth : what ? g_set[k].census : g_set[k].count;
}
static int BornBeginImpl(u64 id, u64 guid, const void* world, int base, int pace) {
  if (!g_bornLive || BornFind(g_set, g_setN, id) < 0) return -40;
  if (g_bornReq) return -41;
  g_bornReq = id;
  char w[128]; Str(world, w, sizeof w);
  int r = LoadABegin(guid, w, base, pace);  // 1 = loader A in flight (LoadAStep each tick), else the final code
  return r;
}
static int __cdecl IcBornBegin(DWORD lo, DWORD hi, DWORD gLo, DWORD gHi, const void* world, int base, int pace) {
  GUARDED("BornBegin", BornBeginImpl(lo | (u64)hi << 32, gLo | (u64)gHi << 32, world, base, pace))
}
// the page-in is over (rc as LoadAStep / In; censusOk = the script half's count, class census and worth equal the
// vanilla ones). -7 = the lot held objects of another source: it stays born, flagged foreign, no save block. Any other
// end with objects on the lot takes it out of the set; a partial or differing lot raises save-guard source 6.
static int BornDoneImpl(u64 id, int rc, int censusOk) {
  int k = BornFind(g_set, g_setN, id);
  g_bornReq = 0;
  if (k < 0) return -1;
  DWORD lot = FindLot(id);
  int now = lot ? LotObjects(lot, NULL) : -1;
  DWORD vanilla = g_set[k].count;
  if (rc == -7) { if (!(g_set[k].flags & kBornForeign)) Log("atlas:born foreign-objects lot=0x%016I64X objects=%d: stays born, page-in waits until they are gone", id, now); g_set[k].flags |= kBornForeign; return now; }
  if (rc == 0 || now != 0) g_set[k] = g_set[--g_setN];       // loaded, or partly: either way no longer an empty born lot
  if (now > 0 && (rc != 0 || !censusOk)) AtlasSaveBlock(6, rc != 0 ? "a born page-in left a lot partly built" : "a born lot differs from its vanilla census");
  Log("atlas:born pagein-native lot=0x%016I64X rc=%d objects=%d vanilla=%lu census=%s left=%d", id, rc, now, vanilla, censusOk ? "ok" : "differs", g_setN);
  return now;
}
static int __cdecl IcBornDone(DWORD lo, DWORD hi, int rc, int censusOk) { GUARDED("BornDone", BornDoneImpl(lo | (u64)hi << 32, rc, censusOk)) }
// the save gate: 1 = a born page-in is in flight (refuse a normal save)
static int BornGateImpl() { return g_bornReq ? 1 : 0; }
// F13 (G-636): born lots still empty get lot+0xBA (imposter dirty) 0 in the save's Pre (op 0), so the save does not
// bake an empty imposter for them, and 1 again in its Post (op 1 / 2), as rings does around EA's save for P1's lots.
// The list is the Pre's token (one save at a time). One owner per flag: Born clears only a 1 and puts back only its own
// 0; rings runs inside EA's body, after this Pre, sees the 0 and holds nothing of these lots.
static u64 g_bornHeld[kBornMax]; static int g_bornHeldN;
static int BornHoldDirty(DWORD (*find)(u64)) {
  g_bornHeldN = 0;
  for (int i = 0; i < g_setN && g_bornHeldN < kBornMax; i++) { DWORD lot = find(g_set[i].id); if (lot && RB(lot + 0xBA)) { RB(lot + 0xBA) = 0; g_bornHeld[g_bornHeldN++] = g_set[i].id; } }
  if (g_bornHeldN) Log("atlas:born save-pre lots=%d imposter dirty held 0 on %d empty born lots", g_setN, g_bornHeldN);
  return g_bornHeldN;
}
static int BornPutDirty(DWORD (*find)(u64)) {
  int put = 0;
  for (int i = 0; i < g_bornHeldN; i++) { DWORD lot = find(g_bornHeld[i]); if (lot && !RB(lot + 0xBA)) { RB(lot + 0xBA) = 1; put++; } }
  if (g_bornHeldN) Log("atlas:born save-post imposter dirty put back on %d of %d lots", put, g_bornHeldN);
  g_bornHeldN = 0;
  return put;
}
static int __cdecl IcBornGate() { GUARDED("BornGate", BornGateImpl()) }
static bool BornDir(const void* saveId, const void* world, wchar_t* dir, char* key, char* wk) {
  char s[300], w[128]; Str(saveId, s, sizeof s); Str(world, w, sizeof w);
  Key(s, w, key, 128); Key(w, "world", wk, 128);
  if (!Root() || !key[0] || !wk[0]) return false;
  _snwprintf(dir, MAX_PATH, L"%s%S", g_root, key); dir[MAX_PATH - 1] = 0; CreateDirectoryW(dir, NULL);
  wchar_t t[160]; _snwprintf(t, 160, L"\\%S", wk); t[159] = 0; wcscat(dir, t); CreateDirectoryW(dir, NULL);
  return true;
}
// keep the newest kBornKeep manifests of the folder (by file time)
static void BornPrune(const wchar_t* dir) {
  wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%s\\born.*.txt", dir); pat[MAX_PATH - 1] = 0;
  for (;;) {
    WIN32_FIND_DATAW d; HANDLE f = FindFirstFileW(pat, &d);
    if (f == INVALID_HANDLE_VALUE) return;
    int n = 0; FILETIME old = { 0xFFFFFFFF, 0xFFFFFFFF }; wchar_t name[MAX_PATH] = L"";
    do { n++; if (CompareFileTime(&d.ftLastWriteTime, &old) < 0) { old = d.ftLastWriteTime; wcscpy(name, d.cFileName); } } while (FindNextFileW(f, &d));
    FindClose(f);
    if (n <= kBornKeep || !name[0]) return;
    wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH, L"%s\\%s", dir, name); p[MAX_PATH - 1] = 0;
    if (!DeleteFileW(p)) return;
  }
}

// ---- ledger: every save key and world that ever got a manifest (lw\born-ledger.txt, "<key> <world key> <guid>") ----

static bool BornLedgerPath(wchar_t* f) { return Root() && _snwprintf(f, MAX_PATH, L"%sborn-ledger.txt", g_root) > 0; }
// line of the ledger text equal to "<key> <wk> <guid>"; pure (self-checked)
static bool BornLedgerHas(const char* p, size_t n, const char* line) {
  size_t l = strlen(line);
  for (size_t i = 0; i + l <= n; ) {
    if (!memcmp(p + i, line, l) && (i + l == n || p[i + l] == '\r' || p[i + l] == '\n')) return true;
    while (i < n && p[i] != '\n') i++; i++;
  }
  return false;
}
static bool BornLedger(const char* key, const char* wk, u64 guid, bool add) {
  wchar_t f[MAX_PATH]; if (!BornLedgerPath(f)) return false;
  char line[300]; _snprintf(line, sizeof line, "%s %s %016I64x", key, wk, guid); line[sizeof line - 1] = 0;
  DWORD n = 0; BYTE* p = ReadAll(f, &n);
  bool has = p && BornLedgerHas((const char*)p, n, line);
  if (add && !has) {
    size_t l = strlen(line); char* q = (char*)malloc(n + l + 2);
    if (q) { if (p) memcpy(q, p, n); memcpy(q + n, line, l); q[n + l] = '\n'; WriteAll(f, q, (DWORD)(n + l + 1)); free(q); }
  }
  free(p);
  return has;
}

// ---- manifest: temp file in the save's Pre handler (op 0), commit in Post (1), discard (2) ----

static wchar_t g_bornTmp[MAX_PATH], g_bornFinal[MAX_PATH], g_bornTmpDir[MAX_PATH];
static char g_bornTmpKey[128], g_bornTmpWk[128]; static u64 g_bornTmpGuid; static int g_bornTmpN, g_bornTmpForeign;
static int BornSaveImpl(int op, const void* saveId, const void* world, u64 guid, u64 ticks) {
  if (op == 2 || op == 1) {
    BornPutDirty(FindLot);
    if (!g_bornTmp[0]) return 0;
    bool ok = op == 1 && MoveFileExW(g_bornTmp, g_bornFinal, MOVEFILE_REPLACE_EXISTING);
    if (op == 1 && ok) { BornLedger(g_bornTmpKey, g_bornTmpWk, g_bornTmpGuid, true); BornPrune(g_bornTmpDir); }
    if (!ok) DeleteFileW(g_bornTmp);
    Log("atlas:born manifest-%s lots=%d foreign=%d %S", op == 2 ? "skip" : ok ? "written" : "fail", g_bornTmpN, g_bornTmpForeign, Rel(g_bornFinal));
    g_bornTmp[0] = 0;
    return op == 2 ? 0 : ok ? g_bornTmpN : -1;
  }
  g_bornTmp[0] = 0;
  BornHoldDirty(FindLot);
  BornLot keep[kBornMax]; int n = 0, foreign = 0;
  for (int i = 0; i < g_setN; i++) {
    DWORD lot = FindLot(g_set[i].id); int c = lot ? LotObjects(lot, NULL) : -1;
    if (c == 0 || (c > 0 && (g_set[i].flags & kBornForeign))) { keep[n++] = g_set[i]; if (c > 0) foreign++; }
  }
  wchar_t dir[MAX_PATH]; char key[128], wk[128];
  // F3 (G-631): a save with no empty born lot still writes a manifest (0 lots) when the ledger lists this save and world,
  // so its load never falls back to an older manifest that names lots the player has cleared since
  if (!n && (!BornDir(saveId, world, dir, key, wk) || !BornLedger(key, wk, guid, false))) return 0;
  if (n && !BornDir(saveId, world, dir, key, wk)) { Log("atlas:born manifest-fail lots=%d page root or key not available", n); return -1; }
  _snwprintf(g_bornFinal, MAX_PATH, L"%s\\born.%016I64x.txt", dir, ticks); g_bornFinal[MAX_PATH - 1] = 0;
  _snwprintf(g_bornTmp, MAX_PATH, L"%s\\born.%016I64x.tmp", dir, ticks); g_bornTmp[MAX_PATH - 1] = 0;
  static char buf[kBornMax * 64 + MAX_PATH * 3 + 200];
  int len = BornFormat(buf, sizeof buf, guid, ticks, g_bornSrcSize, g_bornSrcTime, g_bornSrc[0] ? g_bornSrc : L"-", keep, n);   // "-": 0 lots, no source
  if (len <= 0 || !WriteAll(g_bornTmp, buf, (DWORD)len)) { Log("atlas:born manifest-fail lots=%d temp not written %S", n, Rel(g_bornTmp)); g_bornTmp[0] = 0; return -1; }
  wcscpy(g_bornTmpDir, dir); strcpy(g_bornTmpKey, key); strcpy(g_bornTmpWk, wk); g_bornTmpGuid = guid; g_bornTmpN = n; g_bornTmpForeign = foreign;
  return n;
}
static int __cdecl IcBornSave(int op, const void* saveId, const void* world, DWORD gLo, DWORD gHi, DWORD tLo, DWORD tHi) {
  GUARDED("BornSave", BornSaveImpl(op, saveId, world, gLo | (u64)gHi << 32, tLo | (u64)tHi << 32))
}
// clock ticks from a manifest file name "born.<16 hex>.txt"; pure (self-checked)
static bool BornNameTicks(const wchar_t* name, u64* t) {
  return wcslen(name) == 25 && !_wcsnicmp(name, L"born.", 5) && !_wcsicmp(name + 21, L".txt") && swscanf(name + 5, L"%16I64x", t) == 1;
}
// the manifest a load reads (F3, G-631): its own clock time, else the newest earlier one only when no manifest is newer than
// that one (no Atlas save came after it: every Atlas save of a ledger-listed save writes one, 0 lots too); 0 = none. Pure
static u64 BornUse(u64 ticks, bool exact, u64 best, u64 newest) { return exact ? ticks : best && newest == best ? best : 0; }
// a load from a save: the manifest of this game and clock time fills the set; none with that time = the newest of the
// same game with an earlier time (a travel save or a save Atlas did not see). -2 = manifests should exist, none usable
static int BornOpenImpl(const void* saveId, const void* world, u64 guid, u64 ticks) {
  if (!g_bornLive) return -1;
  if (g_setN) return g_setN;                   // a first-visit load: the thunk filled the set
  wchar_t dir[MAX_PATH], f[MAX_PATH], pat[MAX_PATH]; char key[128], wk[128];
  if (!BornDir(saveId, world, dir, key, wk)) return -1;
  _snwprintf(pat, MAX_PATH, L"%s\\born.*.txt", dir); pat[MAX_PATH - 1] = 0;
  u64 best = 0, newest = 0; bool any = false, exact = false;
  WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(pat, &d);
  if (h != INVALID_HANDLE_VALUE) {
    do { u64 t; if (!BornNameTicks(d.cFileName, &t)) continue; any = true; if (t > newest) newest = t; if (t == ticks) exact = true; else if (t < ticks && t > best) best = t; } while (FindNextFileW(h, &d));
    FindClose(h);
  }
  if (!any) {
    if (!BornLedger(key, wk, guid, false)) return 0;  // never had born lots
    Log("atlas:born pages-missing %S: the ledger lists this save and world, its manifest folder is empty or gone; empty lots stay empty", Rel(dir));
    return -2;
  }
  u64 use = BornUse(ticks, exact, best, newest);
  if (!use && best) Log("atlas:born manifest-fallback refused: nearest earlier %016I64x, an Atlas save came after it (%016I64x)", best, newest);
  _snwprintf(f, MAX_PATH, L"%s\\born.%016I64x.txt", dir, use); f[MAX_PATH - 1] = 0;
  DWORD n = 0; BYTE* p = use ? ReadAll(f, &n) : NULL;
  static BornLot lots[kBornMax];
  u64 gid = 0, t = 0, size = 0, time = 0; wchar_t src[MAX_PATH];
  int k = p ? BornParse((const char*)p, n, &gid, &t, &size, &time, src, lots, kBornMax) : -1;
  free(p);
  const char* why = !use ? "no usable manifest at or before this save's clock time" : k < 0 ? "manifest unreadable" : gid != guid ? "manifest of another game" : NULL;
  u64 s2 = 0, t2 = 0;
  if (!why && k > 0 && (!BornStat(src, &s2, &t2) || s2 != size || t2 != time)) why = "world file missing or changed";   // 0 lots: no source to check
  if (why) { Log("atlas:born pages-missing %S: %s; empty lots stay empty", Rel(f), why); return -2; }
  if (k > 0) { wcscpy(g_bornSrc, src); g_bornSrcSize = size; g_bornSrcTime = time; }
  int notEmpty = 0, gone = 0, foreign = 0;
  for (int i = 0; i < k; i++) {
    DWORD lot = FindLot(lots[i].id);
    int c = lot ? LotObjects(lot, NULL) : -1;
    if (c == 0) { lots[i].flags &= ~kBornForeign; g_set[g_setN++] = lots[i]; }
    else if (c > 0 && (lots[i].flags & kBornForeign)) { g_set[g_setN++] = lots[i]; foreign++; }
    else if (c > 0) notEmpty++; else gone++;
  }
  Log("atlas:born manifest-read lots=%d of %d (foreign %d, not empty %d, not found %d)%s %S", g_setN, k, foreign, notEmpty, gone, exact ? "" : " nearest earlier", Rel(f));
  return g_setN;
}
static int __cdecl IcBornOpen(const void* saveId, const void* world, DWORD gLo, DWORD gHi, DWORD tLo, DWORD tHi) {
  GUARDED("BornOpen", BornOpenImpl(saveId, world, gLo | (u64)gHi << 32, tLo | (u64)tHi << 32))
}
// files under lw\<dir>\*\ matching pat; returns deleted
static int BornDeleteIn(const wchar_t* dir, const wchar_t* pat) {
  int k = 0; wchar_t q[MAX_PATH]; _snwprintf(q, MAX_PATH, L"%s\\*", dir); q[MAX_PATH - 1] = 0;
  WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(q, &d);
  if (h == INVALID_HANDLE_VALUE) return 0;
  do {
    if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == L'.') continue;
    wchar_t p2[MAX_PATH]; _snwprintf(p2, MAX_PATH, L"%s\\%s\\%s", dir, d.cFileName, pat); p2[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW e; HANDLE fe = FindFirstFileW(p2, &e);
    if (fe == INVALID_HANDLE_VALUE) continue;
    do { wchar_t f[MAX_PATH]; _snwprintf(f, MAX_PATH, L"%s\\%s\\%s", dir, d.cFileName, e.cFileName); f[MAX_PATH - 1] = 0; if (DeleteFileW(f)) k++; } while (FindNextFileW(fe, &e));
    FindClose(fe);
  } while (FindNextFileW(h, &d));
  FindClose(h);
  return k;
}
// drop ledger lines whose key matches keep(key) == false; returns lines dropped
static int BornLedgerFilter(bool (*keep)(const char* key)) {
  wchar_t f[MAX_PATH]; if (!BornLedgerPath(f)) return 0;
  DWORD n = 0; BYTE* p = ReadAll(f, &n); if (!p) return 0;
  char* out = (char*)malloc(n + 1); DWORD o = 0; int dropped = 0;
  for (DWORD i = 0; i < n && out; ) {
    DWORD j = i; while (j < n && p[j] != '\n') j++;
    char key[130]; DWORD l = 0; while (i + l < j && p[i + l] != ' ' && l < 129) { key[l] = (char)p[i + l]; l++; } key[l] = 0;
    if (j > i && keep(key)) { memcpy(out + o, p + i, j - i); o += j - i; out[o++] = '\n'; } else if (j > i) dropped++;
    i = j + 1;
  }
  if (out && dropped) { if (o) WriteAll(f, out, o); else DeleteFileW(f); }
  free(out); free(p);
  return dropped;
}
static bool BornKeepNotRepro(const char* key) { return strncmp(key, "Repro-", 6) != 0; }
// a save of this key still exists in Documents\...\The Sims 3\Saves (any folder whose Key equals it)
static bool BornSaveExists(const char* key) {
  wchar_t pat[MAX_PATH]; wcscpy(pat, g_root);
  size_t L = wcslen(pat); if (L < 14) return true;
  pat[L - 13] = 0;                             // strip "ts3native\lw\"
  wcscat(pat, L"Saves\\*");
  WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(pat, &d);
  if (h == INVALID_HANDLE_VALUE) return true;  // no Saves folder readable: keep everything
  bool found = false;
  do {
    if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == L'.') continue;
    char n[MAX_PATH], k[128]; BornNarrow(d.cFileName, n, sizeof n); Key(n, "x", k, sizeof k);
    if (!strcmp(k, key)) found = true;
  } while (!found && FindNextFileW(h, &d));
  FindClose(h);
  return found;
}
// manifests of saves that no longer exist (ledger keys with no save folder): deleted at start
static int BornPruneSaves() {
  wchar_t f[MAX_PATH]; if (!BornLedgerPath(f)) return 0;
  DWORD n = 0; BYTE* p = ReadAll(f, &n); if (!p) return 0;
  int k = 0;
  for (DWORD i = 0; i < n; ) {
    DWORD j = i; while (j < n && p[j] != '\n') j++;
    char key[130]; DWORD l = 0; while (i + l < j && p[i + l] != ' ' && l < 129) { key[l] = (char)p[i + l]; l++; } key[l] = 0;
    if (key[0] && !BornSaveExists(key)) {
      wchar_t dir[MAX_PATH]; _snwprintf(dir, MAX_PATH, L"%s%S", g_root, key); dir[MAX_PATH - 1] = 0;
      k += BornDeleteIn(dir, L"born.*.txt"); BornDeleteIn(dir, L"born.*.tmp");
    }
    i = j + 1;
  }
  free(p);
  BornLedgerFilter(BornSaveExists);
  return k;
}
// "born mark": op 0 begin (needs a world-file session: the lots' source is a DBPF file), 1 add, 2 write the skip list,
// 3 test hook: the next <count> page-ins fail at the source check, 4 clean: every skip list and the manifests and ledger
// lines of harness saves (keys "Repro-...")
static BornLot g_mark[kBornMax]; static int g_markN; static wchar_t g_markFor[MAX_PATH];
static int BornMarkImpl(int op, u64 id, DWORD count, DWORD census, DWORD worth) {
  if (op == 3) {
    if (!id || BornFind(g_set, g_setN, id) < 0) return -6;   // only an empty born lot of this session
    g_bornFailLot = id; g_bornFail = (int)count;
    Log("atlas:born test-fail armed: the next %d page-ins of lot 0x%016I64X fail", g_bornFail, id); return g_bornFail;
  }
  if (op == 4) {
    if (!Root()) return -3;
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%sborn-skip\\*.txt", g_root); pat[MAX_PATH - 1] = 0;
    int k = 0; WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(pat, &d);
    if (h != INVALID_HANDLE_VALUE) { do { wchar_t f[MAX_PATH]; _snwprintf(f, MAX_PATH, L"%sborn-skip\\%s", g_root, d.cFileName); f[MAX_PATH - 1] = 0; if (DeleteFileW(f)) k++; } while (FindNextFileW(h, &d)); FindClose(h); }
    _snwprintf(pat, MAX_PATH, L"%sRepro-*", g_root); pat[MAX_PATH - 1] = 0;
    h = FindFirstFileW(pat, &d);
    if (h != INVALID_HANDLE_VALUE) { do { wchar_t dir[MAX_PATH]; _snwprintf(dir, MAX_PATH, L"%s%s", g_root, d.cFileName); dir[MAX_PATH - 1] = 0; k += BornDeleteIn(dir, L"born.*.txt") + BornDeleteIn(dir, L"born.*.tmp"); } while (FindNextFileW(h, &d)); FindClose(h); }
    int dropped = BornLedgerFilter(BornKeepNotRepro);
    g_skipFor[0] = 0; g_bornFail = 0; g_bornFailLot = 0;
    Log("atlas:born clean files=%d ledger-lines=%d", k, dropped);
    return k;
  }
  if (op == 0) {
    g_markN = 0; g_markFor[0] = 0;
    DWORD lot = FindLot(id);
    return lot && BornSource(lot, g_markFor) ? 0 : -1;
  }
  if (!g_markFor[0]) return -1;
  if (op == 1) { if (g_markN >= kBornMax) return -2; g_mark[g_markN].id = id; g_mark[g_markN].count = count; g_mark[g_markN].census = census; g_mark[g_markN].worth = worth; g_mark[g_markN].flags = 0; return ++g_markN; }
  wchar_t f[MAX_PATH]; if (!BornListPath(g_markFor, f)) return -3;
  u64 size = 0, time = 0; if (!BornStat(g_markFor, &size, &time)) return -5;
  wchar_t dir[MAX_PATH]; wcscpy(dir, f); *wcsrchr(dir, L'\\') = 0; CreateDirectoryW(dir, NULL);
  static char buf[kBornMax * 64 + 128];
  int k = _snprintf(buf, sizeof buf, "# atlas born-skip 2 size=%I64u time=%016I64x\n# lot id, vanilla objects, class census, lot worth\n", size, time);
  for (int i = 0; i < g_markN; i++) k += _snprintf(buf + k, sizeof buf - k, "%016I64x %lu %08lx %lu\n", g_mark[i].id, g_mark[i].count, g_mark[i].census, g_mark[i].worth);
  bool ok = WriteAll(f, buf, (DWORD)k);
  g_skipFor[0] = 0;                            // read again at the next load
  Log("atlas:born mark-%s lots=%d %S", ok ? "written" : "fail", g_markN, Rel(f));
  return ok ? g_markN : -4;
}
static int __cdecl IcBornMark(int op, DWORD lo, DWORD hi, DWORD count, DWORD census, DWORD worth) { GUARDED("BornMark", BornMarkImpl(op, lo | (u64)hi << 32, count, census, worth)) }
static int BornQuitImpl() {
  int n = g_setN;
  if (g_bornTmp[0]) { DeleteFileW(g_bornTmp); g_bornTmp[0] = 0; }
  g_setN = 0; g_bornReq = 0; g_bornSrc[0] = 0; g_bornHeldN = 0; memset(&bc, 0, sizeof bc);
  AtlasSaveBlock(6, NULL);
  return n;
}
static int __cdecl IcBornQuit() { GUARDED("BornQuit", BornQuitImpl()) }

// ---- self-check and start ----

static int BornSelfCheck() {
  AtlasSyntheticScope synth_;  // fakes are Steam-shaped: Steam rules on this thread for the check (atlas_sites.h)
  int c0 = g_checks, f0 = g_fails; g_firstFail = NULL;
  BornLot l[4];
  const char* txt = "# x\n00000000004f3a21 214 0a0b0c0d 5120\r\nzz\n0000000000000007 3\n\n";
  int n = BornParseList(txt, strlen(txt), l, 4);
  Chk(n == 2 && l[0].id == 0x4F3A21 && l[0].count == 214 && l[0].census == 0x0A0B0C0D && l[0].worth == 5120 && l[1].id == 7 && l[1].worth == 0 && l[1].count == 3 && l[1].census == 0, "born: skip list parsed, junk and comments left out");
  Chk(BornParseList(txt, strlen(txt), l, 1) == 1, "born: skip list capped");
  static char buf[4096]; static BornLot back[4]; u64 gid, t, s, tm; wchar_t src[MAX_PATH];
  int k = BornFormat(buf, sizeof buf, 0x1122334455667788ull, 0x99, 123456789ull, 0xABCDEFull, L"C:\\G\\Sunset Valley.world", l, 2);
  Chk(k > 0 && BornParse(buf, (size_t)k, &gid, &t, &s, &tm, src, back, 4) == 2 && gid == 0x1122334455667788ull && t == 0x99 && s == 123456789ull && tm == 0xABCDEF
      && !wcscmp(src, L"C:\\G\\Sunset Valley.world") && back[0].id == 0x4F3A21 && back[0].worth == 5120 && back[1].count == 3, "born: manifest round trip (path with a space)");
  Chk(BornParse("atlas-born 2 guid=1\n", 20, &gid, &t, &s, &tm, src, back, 4) < 0 && BornParse("x", 1, &gid, &t, &s, &tm, src, back, 4) < 0, "born: bad manifest refused");
  DWORD slot = 0x00C70320, mine = 0x12345678;
  Chk(!BornSwap((DWORD)(DWORD_PTR)&slot, 0x00C70320, mine) && slot == mine, "born: slot swap writes and reads back");
  Chk(BornSwap((DWORD)(DWORD_PTR)&slot, 0x00C70320, 1) != NULL && slot == mine, "born: slot swap refused on another value");
  // the decision on synthetic memory: world manager, lot, package with a path, I/O set with a script context
  static BYTE wm[0xB4], lot[0x430], pkg[0x40], set[0x40], ctx[0x60]; static DWORD arr[1]; static wchar_t path[] = L"C:\\W\\Test World.world";
  memset(wm, 0, sizeof wm); memset(lot, 0, sizeof lot); memset(pkg, 0, sizeof pkg); memset(set, 0, sizeof set); memset(ctx, 0, sizeof ctx);
  *(DWORD*)lot = kLotVtable; *(DWORD*)(lot + 0x48) = 0x4F3A21; *(DWORD*)(lot + 0x3A8) = (DWORD)(DWORD_PTR)pkg; *(DWORD*)(lot + 0x408) = 1;
  *(DWORD*)pkg = kPkgVtable; *(DWORD*)(pkg + 0x24) = (DWORD)(DWORD_PTR)path; *(DWORD*)(pkg + 0x28) = (DWORD)(DWORD_PTR)(path + wcslen(path));
  *(DWORD*)ctx = kScriptCtxVtable; arr[0] = (DWORD)(DWORD_PTR)ctx; *(DWORD*)(set + 4) = 1; *(DWORD*)(set + 8) = (DWORD)(DWORD_PTR)arr;
  wcscpy(g_skipFor, path); g_skipN = 1; g_skip[0] = l[0]; g_setN = 0;
  u64 id = 0; wchar_t s2[MAX_PATH];
  DWORD W = (DWORD)(DWORD_PTR)wm, L = (DWORD)(DWORD_PTR)lot, S = (DWORD)(DWORD_PTR)set;
  Chk(BornWhy(W, L, S, &id, s2) == 0 && id == 0x4F3A21 && !wcscmp(s2, path), "born: listed lot of a world-file load is skipped");
  wm[0x41] = 1; Chk(BornWhy(W, L, S, &id, s2) == 1, "born: never once the world is loaded (P1 and loader A page-ins)"); wm[0x41] = 0;
  lot[0xC1] = 1; Chk(BornWhy(W, L, S, &id, s2) == 3, "born: active lot never skipped"); lot[0xC1] = 0;
  ctx[0x42] = 1; Chk(BornWhy(W, L, S, &id, s2) == 4, "born: save load (world-level script state) never skipped"); ctx[0x42] = 0;
  *(DWORD*)ctx = 0; Chk(BornWhy(W, L, S, &id, s2) == 4, "born: no script context, not skipped"); *(DWORD*)ctx = kScriptCtxVtable;
  *(DWORD*)pkg = 0x1234; Chk(BornWhy(W, L, S, &id, s2) == 5, "born: source not a DBPF file package, not skipped"); *(DWORD*)pkg = kPkgVtable;
  *(DWORD*)(lot + 0x48) = 8; Chk(BornWhy(W, L, S, &id, s2) == 6, "born: unlisted lot not skipped"); *(DWORD*)(lot + 0x48) = 0x4F3A21;
  *(DWORD*)lot = 0x1065269; Chk(BornWhy(W, L, S, &id, s2) == 2, "born: other lot class not skipped"); *(DWORD*)lot = kLotVtable;
  *(DWORD*)(lot + 0x408) = 0; Chk(BornWhy(W, L, S, &id, s2) == 10, "born: residential lot type never skipped (native lot+0x408)"); *(DWORD*)(lot + 0x408) = 1;
  wcscpy(g_bornSrc, L"C:\\W\\Other.world"); g_setN = 1; g_set[0].id = 1;
  Chk(BornWhy(W, L, S, &id, s2) == 8, "born: one world file per set"); g_setN = 0; g_bornSrc[0] = 0;
  g_skipFor[0] = 0; g_skipN = 0; bc.srcVt = 0;
  char k2[128], nw[MAX_PATH]; BornNarrow(L"C:\\Game\\Worlds\\Sunset Valley.world", nw, sizeof nw); Key(nw, "world", k2, sizeof k2);
  Chk(!strcmp(k2, "Sunset_Valley.world"), "born: list key from the world file name");
  g_bornFailLot = 5; g_bornFail = 2;
  Chk(!BornFailHit(7) && g_bornFail == 2 && BornFailHit(5) && BornFailHit(5) && !BornFailHit(5) && g_bornFail == 0, "born: test failures hit only the armed lot, then stop");
  g_bornFailLot = 0; g_bornFail = 0;
  u64 ls = 0, lt = 0; const char* hd = "# atlas born-skip 2 size=80331776 time=01db3f00aabbccdd\n0000000000000007 3\n";
  Chk(BornListHead(hd, strlen(hd), &ls, &lt) && ls == 80331776ull && lt == 0x01DB3F00AABBCCDDull && !BornListHead("# atlas born-skip 1\n", 19, &ls, &lt), "born: skip list version header read, old header refused");
  const char* lg = "Repro-a.sims3 SunsetValley 0000000000000001\r\nB.sims3 SunsetValley 0000000000000002\n";
  Chk(BornLedgerHas(lg, strlen(lg), "B.sims3 SunsetValley 0000000000000002") && BornLedgerHas(lg, strlen(lg), "Repro-a.sims3 SunsetValley 0000000000000001")
      && !BornLedgerHas(lg, strlen(lg), "B.sims3 SunsetValley 000000000000000") && !BornLedgerHas(lg, strlen(lg), "a.sims3 SunsetValley 0000000000000001"), "born: ledger lines matched whole");
  u64 nt = 0; Chk(BornNameTicks(L"born.00000a1b2c3d4e5f.txt", &nt) && nt == 0xA1B2C3D4E5Full && !BornNameTicks(L"born.00000a1b2c3d4e5f.tmp", &nt) && !BornNameTicks(L"born.1.txt", &nt), "born: manifest name ticks");
  // F3 (G-631): a 0-lot manifest round-trips; the load takes its own clock, else the newest earlier only when nothing is newer
  k = BornFormat(buf, sizeof buf, 0x77, 0xA0, 0, 0, L"-", l, 0);
  Chk(k > 0 && BornParse(buf, (size_t)k, &gid, &t, &s, &tm, src, back, 4) == 0 && t == 0xA0 && !wcscmp(src, L"-"), "born: 0-lot manifest round trip");
  Chk(BornUse(0xA0, true, 0x90, 0xB0) == 0xA0 && BornUse(0xA0, false, 0x90, 0x90) == 0x90 && BornUse(0xA0, false, 0x90, 0xB0) == 0 && BornUse(0xA0, false, 0, 0xB0) == 0,
      "born: fallback to an earlier manifest only when no Atlas save came after it");
  { // F13 (G-636): Pre holds lot+0xBA 0 only where it was 1, Post puts back only those; a lot EA cleaned stays as EA left it
    static BYTE fa[0xC0], fb[0xC0]; memset(fa, 0, sizeof fa); memset(fb, 0, sizeof fb); fa[0xBA] = 1;
    struct F { static DWORD Find(u64 id) { return id == 0x61 ? (DWORD)(DWORD_PTR)fa : id == 0x62 ? (DWORD)(DWORD_PTR)fb : 0; } };
    int n0 = g_setN; g_setN = 3; g_set[0].id = 0x61; g_set[1].id = 0x62; g_set[2].id = 0x63;
    Chk(BornHoldDirty(F::Find) == 1 && fa[0xBA] == 0 && fb[0xBA] == 0, "born: save Pre holds the dirty byte 0 on the dirty empty lot only");
    Chk(BornPutDirty(F::Find) == 1 && fa[0xBA] == 1 && fb[0xBA] == 0 && g_bornHeldN == 0, "born: save Post puts it back on that lot only");
    BornHoldDirty(F::Find); fa[0xBA] = 1;   // another owner wrote 1 meanwhile: kept, no double write
    Chk(BornPutDirty(F::Find) == 0 && fa[0xBA] == 1, "born: a 1 written by another owner during the save is kept");
    Chk(BornPutDirty(F::Find) == 0, "born: Post without Pre puts nothing back");
    g_setN = n0; }
  { // F4 (G-632): the lot of the page-in in flight is no empty shell for the rebase, and the gate sees the page-in
    bool AtlasLotBornEmpty(u64 id); bool AtlasBornBusy();
    int n0 = g_setN; u64 r0 = g_bornReq; g_setN = 2; g_set[0].id = 0x51; g_set[1].id = 0x52; g_bornReq = 0x52;
    Chk(AtlasLotBornEmpty(0x51) && !AtlasLotBornEmpty(0x52) && !AtlasLotBornEmpty(0x53) && AtlasBornBusy(), "born: page-in in flight is not an empty shell, busy");
    g_bornReq = 0; Chk(AtlasLotBornEmpty(0x52) && !AtlasBornBusy(), "born: no page-in: every set lot is a shell, not busy");
    g_setN = n0; g_bornReq = r0; }
  const char* fl = "0000000000000009 4 0000000a 7 1\n"; Chk(BornParseList(fl, strlen(fl), l, 4) == 1 && l[0].flags == kBornForeign && l[0].worth == 7, "born: foreign flag read");
  int checks = g_checks - c0, fails = g_fails - f0;
  Log("atlas:born self-check: %s (%d checks, %d failed)", fails ? "FAIL" : "PASS", checks, fails);
  return !fails;
}
#pragma comment(linker, "/EXPORT:AtlasBornSelfCheck=_AtlasBornSelfCheck@16")
extern "C" void CALLBACK AtlasBornSelfCheck(HWND, HINSTANCE, LPSTR, int) { BornSelfCheck(); }

// Gate (atlas_sites.h): the lot vtable +0x24 slot must hold EA's lot load (the dword maps through the table on EA).
extern "C" bool AtlasGateBorn() {
  AtlasGate gt; AtlasGateBegin(&gt, "born", kAtlasTagBorn);
  static const BYTE kSlot[4] = { 0x20, 0x03, 0xC7, 0x00 };  // 0x00C70320
  AtlasGateShape(&gt, 0x0106528C, 0, kSlot, 4, "lot vtable +0x24 = lot load");
  return AtlasGateEnd(&gt);
}
static bool BornInit(const wchar_t* ini) {
  g_born = (int)GetPrivateProfileIntW(L"PagedLots", L"BornPaged", 0, ini);
  g_bornVerbose = (int)GetPrivateProfileIntW(L"PagedLots", L"Verbose", 0, ini) ? 1 : 0;
  int self = BornSelfCheck();
  if (!self && g_born == 1) Log("atlas:born SKIP self-check failed (first: %s)", g_firstFail);
  const char* why = g_born != 1 ? "off" : !self ? "SKIP self-check failed" : NULL;
  if (!why && AtlasEdition() == kAtlasEdEa169 && !AtlasGateBorn()) why = "stood down on EA 1.69 (its gate line says why)";
  if (!why) { why = BornSwap(kBornSlot, aLotLoad, (DWORD)(DWORD_PTR)BornThunk); g_bornLive = !why; }
  if (g_bornLive) { int k = BornPruneSaves(); if (k) Log("atlas:born prune manifests=%d of saves that no longer exist", k); }
  Log("atlas:born start version %d BornPaged=%d Verbose=%d self-check %s: %s%s", kBornVersion, g_born, g_bornVerbose, self ? "PASS" : "FAIL",
      !g_bornLive && g_born == 1 && self ? "SKIP " : "", g_bornLive ? "on, lot vtable +0x24 slot 0x0106528C 0x00C70320 -> born thunk, read back ok" : why);
  return g_bornLive;
}
