// Paged-lot probe, native half (docs/007 P1, docs/016, docs/020). Compiled into atlas.asi beside atlas.cpp.
//
// Switch: [PagedLots] Probe=0 in atlas.ini (default off). Off: one log line, nothing registered, nothing called.
// On, and only on TS3W.exe Steam 1.67 (link stamp and image size checked): runs the page-format self-check, waits for
// the script host and registers the internal calls of Atlas.Native (mods/atlas/src/PagedLots.cs). Everything else
// happens on command, on the sim thread, inside the script task that made the internal call.
//
// What the calls do with EA's code (addresses Steam 1.67, docs/016 §1 and docs/020 §2, all [verified] statically,
// none run before this probe):
//   page-out  new package file (EA's DBPF writer, as Lot_Save_Slot 0xACBF50 does), stream context 0x7D76F0, I/O set
//             0x936EB0 / 0x9375A0 with an EA PersistWriter, begin script save 0x94ED90, lot vtable +0x28 (0xC6F520)
//             with lot+0x75 cleared for the call, resource table 0x7D6710, commit, close
//   page-in   package opened read-only, I/O set with an EA PersistReader, resource table 0x7D71C0, lot vtable +0x24
//             (0xC70320, which begins and drains the script state itself), names 0xC71740, scene add 0xAC1130
// Lot calls go through the lot's vtable, so another mod's hook on a slot is honoured.
//
// Household Sims: which lot may be paged is decided in the script half (it refuses household, active and pinned lots
// and lots any Sim refers to; unknown scope refuses). This file refuses on its own when no world is loaded, while a
// save is being written, and for anything that is not a plain lot with a loaded object layer.
//
// Files: the page is written under <Documents>\Electronic Arts\The Sims 3\ts3native\lw\<key>\<world>\ (docs/007
// §6.1), never under Saves\, and the .sims3 is never touched. Log: atlas.log (appended; atlas.cpp starts the file).
//
// This file starts itself from a static initializer instead of DllMain so that it does not edit atlas.cpp.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "atlas_mem.h"
#include "atlas_icall.h"
#include "selfscope.h"

#define P1_VERSION 3 // 2: loader A commands (loadera.inl); 3: LoadABudget, P1DecodeAhead (docs/022 §8.8.29 step 7)
extern const int g_verP1 = P1_VERSION;  // atlas.cpp start line
typedef unsigned __int64 u64;
typedef void* P;

void AtlasSaveBlock(int src, const char* why);        // rings.cpp: the save guard's shared block list (src 1 = page-out open)
void AtlasPagedLot(u64 id, DWORD lot, int on);         // rings.cpp: lots whose imposter rebuild and save bake are held
void AtlasRebaseShiftNow(int out[2]);                  // rebase-pageshift.inl: the window shift (metres) right now
int AtlasRebasePageInBegin(int recX, int recZ);        //   around EA's lot load: shift the new objects by now - recorded
int AtlasRebaseStripWait(const char* who);             // rebase-strip-bg.inl: hold until a background R-9 strip is built
int AtlasRebasePageInEnd(int* inexact);

// ---- log ----

static wchar_t g_dir[MAX_PATH];   // folder of the asi, with a trailing backslash
// one writer for atlas.log (atlas.cpp AtlasLogV): an own "a" stream seeks to the end, then writes, and overwrote other
// lines at the same offset (main20j smoke 11-27: the rings start line lost its first 25 bytes to "atlas:fd off")
void AtlasLogV(const char* fmt, va_list a);
static void Log(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }

// ---- page format: pagecore.h (shared with the 64-bit store plugin, native/atlas-oop; docs/025 §3.3) ----
#include "pagecore.h"
#include "decodecore.h" // decode ahead (loadera.inl, streamreader.inl), docs/022 §8.8.29 step 7b
#include "worldlots.h" // the lots of EA's world tree (one walk for every file)
#include "tilelocal.h"  // docs/022 §8.8.29: the page sidecar as tile id + tile origin (TileLocal=1)
// region store client (oop.cpp, docs/025): all answer "no change" while [PagedLots] Oop=0
void AtlasOopVerifySubmit(u64 lot, DWORD gen, const wchar_t* page, const PageHeader* h);
int AtlasOopPageGate(u64 lot, DWORD gen);
bool AtlasOopPagingStopped(bool out);
void AtlasOopLotDropped(u64 lot);  // oop.cpp: per-lot store cache (Release after drop, Forget after page-in)
void AtlasOopLotLive(u64 lot);

// Sidecar key (sims3-modernization SaveCleanupCore.PlayedKey / PlKeyOk): file name only, [A-Za-z0-9._-], 1-100 chars,
// no leading dot; empty save id -> unsaved_<world>.
static void Key(const char* saveId, const char* world, char* out, size_t cap) {
  const char* s = saveId;
  for (const char* c = saveId; *c; c++) if (*c == '\\' || *c == '/') s = c + 1;
  char tmp[160];
  if (!*s) { _snprintf(tmp, sizeof tmp, "unsaved_%s", *world ? world : "world"); tmp[sizeof tmp - 1] = 0; s = tmp; }
  size_t n = 0;
  for (; *s && n + 1 < cap && n < 100; s++) {
    char c = *s;
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    out[n++] = ok && !(n == 0 && c == '.') ? c : '_';
  }
  out[n] = 0;
}

// command line of the file-drop channel: "<word> [auto|<decimal>|0x<hex>]" -> code (0 = not a command)
static int ParseCmd(const char* line, u64* arg) {
  static const char* const kWords[] = { "", "inspect", "out", "drop", "in", "verify", "run", "status", "clean", "loadA" };
  char w[16] = "", a[40] = "";
  *arg = 0;
  if (sscanf(line, "%15s %39s", w, a) < 1) return 0;
  int code = 0;
  for (int i = 1; i < 10; i++) if (!strcmp(w, kWords[i])) code = i;
  if (!code || !*a || !strcmp(a, "auto")) return code;
  // picks made by the script half: the lot of the last page, or a pageable lot by object count
  static const char* const kPick[] = { "same", "small", "median", "dense" };
  for (int i = 0; i < 4; i++) if (!strcmp(a, kPick[i])) { *arg = ~(u64)i; return code; }
  char* end = NULL;
  *arg = _strtoui64(a, &end, (a[0] == '0' && (a[1] == 'x' || a[1] == 'X')) ? 16 : 10);
  return end && !*end && *arg ? code : 0;
}

// EA buffers made here: the io set init 0x936EB0 writes set+0x20 and set+0x30 with movaps, so 16-byte alignment
// or an access violation (seen in Inspect on a stack buffer); the other EA objects get the same alignment
typedef __declspec(align(16)) BYTE IoSetBuf[0x80];
static int g_checks, g_fails;
static const char* g_firstFail;  // the first failed check of the last self-check: named on the stand-down line
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; if (!g_firstFail) g_firstFail = what; Log("p1 self-check: FAIL %s", what); } }
static bool g_sawObjects;
static void SeeObjects(DWORD type, DWORD, u64 inst, DWORD size) { if (type == kTypeObjects && inst == 0x1122334455667788ull && size == 5) g_sawObjects = true; }

// Format self-check: no game needed (run at start with Probe=1, and by: rundll32 atlas.asi,AtlasSelfCheck).
static bool LotTreeCheck(); // the world tree walk, below
static bool SelfCheck() {
  g_checks = g_fails = 0; g_firstFail = NULL;
  Chk(Crc32((const BYTE*)"123456789", 9) == 0xCBF43926, "crc-32 vector");
  Chk(Fnv("a") == 0xE40C292C, "fnv-1a vector");
  Chk(sizeof(PageHeader) == 64, "header is 64 bytes");
  PageHeader h; memset(&h, 0, sizeof h);
  h.lotId = 0x1122334455667788ull; h.generation = 1; h.pkgLength = 200; h.linkStamp = 0x52DEC247; h.objectCount = 7; h.censusHash = 0xABCD;
  HeaderSeal(&h);
  Chk(!HeaderCheck(&h, sizeof h, 0x52DEC247), "sealed header accepted");
  Chk(HeaderCheck(&h, sizeof h - 1, 0x52DEC247) != NULL, "short header refused");
  Chk(HeaderCheck(&h, sizeof h, 0x11111111) != NULL, "other game build refused");
  PageHeader bad = h; bad.objectCount ^= 1; Chk(HeaderCheck(&bad, sizeof bad, 0x52DEC247) != NULL, "changed field refused");
  bad = h; bad.magic ^= 1; Chk(HeaderCheck(&bad, sizeof bad, 0x52DEC247) != NULL, "wrong magic refused");
  bad = h; bad.generation = 0; bad.headerCrc = Crc32((const BYTE*)&bad, 60); Chk(HeaderCheck(&bad, sizeof bad, 0x52DEC247) != NULL, "generation 0 refused");
  // a synthetic package: two resources, once with every index field per entry, once with a constant type and group
  for (int variant = 0; variant < 2; variant++) {
    BYTE pk[256]; memset(pk, 0, sizeof pk); memcpy(pk, "DBPF", 4);
    DWORD* d = (DWORD*)pk; d[1] = 2; d[9] = variant ? 1 : 2; d[16] = 110;
    memcpy(pk + 96, "OBJEC", 5); memcpy(pk + 101, "SCRIPTSTM", 9);
    DWORD* q = (DWORD*)(pk + 110), * q0 = q;
    if (variant) { *q++ = 3; *q++ = kTypeObjects; *q++ = 0; *q++ = 0x11223344; *q++ = 0x55667788; *q++ = 96; *q++ = 5 | 0x80000000; *q++ = 5; *q++ = 0x10000; }
    else {
      *q++ = 0;
      *q++ = kTypeObjects; *q++ = 0; *q++ = 0x11223344; *q++ = 0x55667788; *q++ = 96; *q++ = 5 | 0x80000000; *q++ = 5; *q++ = 0x10000;
      *q++ = kTypeScript; *q++ = 0; *q++ = 0; *q++ = 1; *q++ = 101; *q++ = 9 | 0x80000000; *q++ = 9; *q++ = 0x10000;
    }
    d[11] = (DWORD)((BYTE*)q - (BYTE*)q0);
    size_t len = (size_t)((BYTE*)q - pk);
    DWORD sz = 0; g_sawObjects = false;
    Chk(Dbpf(pk, len, kTypeObjects, 0x1122334455667788ull, &sz, SeeObjects) == (variant ? 1 : 2) && sz == 5 && g_sawObjects, "package index: object list found");
    if (!variant) Chk(Dbpf(pk, len, kTypeScript, 1, &sz, NULL) == 2 && sz == 9, "package index: script stream found");
    Chk(Dbpf(pk, len, kTypeTable, 1, &sz, NULL) >= 0 && sz == 0, "package index: absent resource reported absent");
    Chk(Dbpf(pk, len - 8, kTypeObjects, 0, &sz, NULL) == -1, "truncated package refused");
    d[1] = 1; Chk(Dbpf(pk, len, kTypeObjects, 0, &sz, NULL) == -1, "wrong package version refused");
  }
  char k[128];
  Key("C:\\x\\Saves\\My Town 2.sims3", "SunsetValley", k, sizeof k); Chk(!strcmp(k, "My_Town_2.sims3"), "key: folders cut, space replaced");
  Key("", "SunsetValley", k, sizeof k); Chk(!strcmp(k, "unsaved_SunsetValley"), "key: unsaved");
  Key(".hidden", "w", k, sizeof k); Chk(!strcmp(k, "_hidden"), "key: no leading dot");
  Key("..\\..\\evil", "w", k, sizeof k); Chk(!strcmp(k, "evil"), "key: no path escape");
  u64 a = 0;
  Chk(ParseCmd("run auto", &a) == 6 && a == 0, "command: run auto");
  Chk(ParseCmd("out 0x1122334455667788\n", &a) == 2 && a == 0x1122334455667788ull, "command: out hex");
  Chk(ParseCmd("verify", &a) == 5, "command: verify");
  Chk(ParseCmd("clean", &a) == 8, "command: clean");
  Chk(ParseCmd("out same", &a) == 2 && a == ~0ull, "command: out same");
  Chk(ParseCmd("out dense", &a) == 2 && a == ~3ull, "command: out dense");
  Chk(ParseCmd("loadA same", &a) == 9 && a == ~0ull, "command: loadA same");
  Chk(ParseCmd("format c:", &a) == 0 && ParseCmd("out 12x", &a) == 0 && ParseCmd("", &a) == 0, "command: junk refused");
  { IoSetBuf t; Chk(__alignof(IoSetBuf) == 16 && ((DWORD_PTR)t & 15) == 0, "io set buffer 16-byte aligned (movaps in 0x936EB0)"); }
  Chk(LotTreeCheck(), "lots found under layer nodes of the world tree (0xC66700 walk), not only top-level ones");
  Log("p1 self-check: %s (%d checks, %d failed), page format version 1, header %d bytes", g_fails ? "FAIL" : "PASS", g_checks, g_fails, (int)sizeof(PageHeader));
  return !g_fails;
}

#pragma comment(linker, "/EXPORT:AtlasSelfCheck=_AtlasSelfCheck@16")
extern "C" void CALLBACK AtlasSelfCheck(HWND, HINSTANCE, LPSTR, int) { SelfCheck(); }

// ---- game addresses (TS3W.exe Steam 1.67) ----

static const DWORD kHostStamp = 0x52DEC247, kHostSize = 0x00E5A000;
static const DWORD kWorldMgrPP = 0x011ECBC4, kObjSvcPP = 0x011DC350, kScriptHostPP = 0x011EE514, kLastIdP = 0x011D8900;
static const DWORD kLotVtable = 0x01065268, kScriptCtxVtable = 0x01043F8C, kPkgVtable = 0x00FB2600;
static const DWORD aNewTagged = 0x004E41F0, aNew = 0x004E4170, aPkgCtor = 0x004A8F70;
static const DWORD aCtxCtor = 0x007D76F0, aCtxDtor = 0x007D7760, aSetInit = 0x00936EB0, aSetFill = 0x009375A0, aSetMode = 0x00936DB0, aSetDtor = 0x00936CE0;
static const DWORD aWriterCtor = 0x007D3F70, aWriterInit = 0x007D4420, aWriterDtor = 0x007D3EC0, aReaderCtor = 0x007D3C30, aReaderDtor = 0x007D3C60;
static const DWORD aTableCtor = 0x007D69B0, aTableDtor = 0x007D6660, aTableSave = 0x007D6710, aTableLoad = 0x007D71C0;
static const DWORD aScriptSaveBegin = 0x0094ED90, aLotNames = 0x00C71740, aLotToScene = 0x00AC1130, aLotLoad = 0x00C70320, aLotSave = 0x00C6F520;

// thiscall through __fastcall (ecx = self, edx unused, callee pops): every `ret N` below was read in the disassembly
#define T0(f, s)                 ((DWORD(__fastcall*)(P, P))(DWORD_PTR)(f))((P)(s), 0)
#define T1(f, s, a)              ((DWORD(__fastcall*)(P, P, DWORD))(DWORD_PTR)(f))((P)(s), 0, (DWORD)(a))
#define T2(f, s, a, b)           ((DWORD(__fastcall*)(P, P, DWORD, DWORD))(DWORD_PTR)(f))((P)(s), 0, (DWORD)(a), (DWORD)(b))
#define T3(f, s, a, b, c)        ((DWORD(__fastcall*)(P, P, DWORD, DWORD, DWORD))(DWORD_PTR)(f))((P)(s), 0, (DWORD)(a), (DWORD)(b), (DWORD)(c))
#define T4(f, s, a, b, c, d)     ((DWORD(__fastcall*)(P, P, DWORD, DWORD, DWORD, DWORD))(DWORD_PTR)(f))((P)(s), 0, (DWORD)(a), (DWORD)(b), (DWORD)(c), (DWORD)(d))
#define T5(f, s, a, b, c, d, e)  ((DWORD(__fastcall*)(P, P, DWORD, DWORD, DWORD, DWORD, DWORD))(DWORD_PTR)(f))((P)(s), 0, (DWORD)(a), (DWORD)(b), (DWORD)(c), (DWORD)(d), (DWORD)(e))
#define RD(addr)                 (*(DWORD*)(DWORD_PTR)(addr))
#define RB(addr)                 (*(BYTE*)(DWORD_PTR)(addr))
#define RF(addr)                 (*(float*)(DWORD_PTR)(addr))
#define VT(obj, off)             RD(RD(obj) + (off))

static bool Readable(DWORD addr, SIZE_T n) { return AtlasReadable((DWORD_PTR)addr, n); }  // atlas_mem.h: every region the range spans

static int g_farM = 250;
static DWORD g_stamp;
static const char* volatile g_step = "";   // last step entered, named in the log when a call faults
static wchar_t g_root[MAX_PATH];           // ...\The Sims 3\ts3native\lw\ (trailing backslash)

static bool Root() {
  if (g_root[0]) return true;
  wchar_t doc[MAX_PATH] = L""; DWORD cb = sizeof doc;
  // as sims3-modernization's UserSims3Dir: the shell folder value follows a moved Documents folder
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders", L"Personal",
                   RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, doc, &cb) != ERROR_SUCCESS || !doc[0]) {
    if (!ExpandEnvironmentStringsW(L"%USERPROFILE%\\Documents", doc, MAX_PATH)) return false;
  }
  wchar_t p[MAX_PATH];
  if (_snwprintf(p, MAX_PATH, L"%s\\Electronic Arts\\The Sims 3", doc) < 0) return false;
  if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) return false; // never create the game's own folder
  wcscat(p, L"\\ts3native"); CreateDirectoryW(p, NULL);
  wcscat(p, L"\\lw"); CreateDirectoryW(p, NULL);
  wcscat(p, L"\\");
  if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) return false;
  wcscpy(g_root, p);
  return true;
}
// The page root for the region store's Hello (oop.cpp): the plugin reads only below it.
const wchar_t* AtlasPageRoot() { return Root() ? g_root : NULL; }

static BYTE* ReadAll(const wchar_t* path, DWORD* len) {
  *len = 0;
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return NULL;
  DWORD n = GetFileSize(f, NULL), got = 0;
  BYTE* p = n && n < 0x10000000 ? (BYTE*)malloc(n) : NULL;
  if (p && (!ReadFile(f, p, n, &got, NULL) || got != n)) { free(p); p = NULL; }
  CloseHandle(f);
  if (p) *len = n;
  return p;
}

// write, flush, then rename over the final name
static bool WriteAll(const wchar_t* path, const void* data, DWORD n) {
  wchar_t tmp[MAX_PATH]; if (_snwprintf(tmp, MAX_PATH, L"%s.tmp", path) < 0) return false;
  HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return false;
  DWORD put = 0; bool ok = WriteFile(f, data, n, &put, NULL) && put == n && FlushFileBuffers(f);
  CloseHandle(f);
  return ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

// EA's MonoString is {vtable, length, UTF-16 at +8} (sims3-modernization autshadow-run.cpp); non-ASCII becomes '_'
static void Str(const void* ms, char* out, size_t cap) {
  out[0] = 0;
  if (!ms || !Readable((DWORD)(DWORD_PTR)ms, 8)) return;
  int n = *(const int*)((const BYTE*)ms + 4);
  if (n < 0 || n > 4096 || !Readable((DWORD)(DWORD_PTR)ms + 8, (SIZE_T)n * 2)) return;
  const wchar_t* w = (const wchar_t*)((const BYTE*)ms + 8);
  size_t i = 0;
  for (; i < (size_t)n && i + 1 < cap; i++) out[i] = w[i] >= 0x20 && w[i] < 0x7F ? (char)w[i] : '_';
  out[i] = 0;
}

// ---- lots ----

static DWORD World() { return Readable(kWorldMgrPP, 4) ? RD(kWorldMgrPP) : 0; }

// The lots of the world tree (worldlots.h: lots sit under layer nodes, EA walk 0xC66700). Not found = refused.
static DWORD FindLotIn(DWORD b, DWORD e, u64 id) {
  static DWORD lots[kAtlasMaxLots]; // sim thread only, like every caller
  const int n = AtlasCollectLots(b, e, kLotVtable, lots, kAtlasMaxLots, NULL, NULL);
  for (int i = 0; i < n && i < kAtlasMaxLots; i++) if (RD(lots[i] + 0x48) == (DWORD)id && RD(lots[i] + 0x4C) == (DWORD)(id >> 32)) return lots[i];
  return 0;
}
static DWORD FindLot(u64 id) {
  DWORD wm = World();
  if (!wm || !Readable(wm, 0xB4)) return 0;
  return FindLotIn(RD(wm + 0x9C), RD(wm + 0xA0), id);
}

// self-check: the shared tree walk, and the id match on a lot under a layer (full 64-bit id)
static bool LotTreeCheck() {
  static __declspec(align(16)) BYTE mem[2][0x400]; memset(mem, 0, sizeof mem);
  const DWORD lot = (DWORD)(DWORD_PTR)mem[0], lay = (DWORD)(DWORD_PTR)mem[1];
  static DWORD top[1], kids[1];
  RD(lot) = kLotVtable; RD(lot + 0x48) = 0xC; RD(lot + 0x4C) = 0x6C11001C; RD(lay) = kAtlasLayerVtable;
  kids[0] = lot; top[0] = lay; RD(lay + 0xA0) = (DWORD)(DWORD_PTR)kids; RD(lay + 0xA4) = (DWORD)(DWORD_PTR)(kids + 1);
  const DWORD b = (DWORD)(DWORD_PTR)top, e = b + sizeof top;
  return AtlasLotTreeCheck() && FindLotIn(b, e, 0x6C11001C0000000Cull) == lot && FindLotIn(b, e, 0xC) == 0 && FindLotIn(b, e, 0xD) == 0;
}

static int LotObjects(DWORD lot, DWORD* begin) {
  DWORD b = RD(lot + 0x14), e = RD(lot + 0x18);
  if (begin) *begin = b;
  if (!b) return 0;
  if (e < b || (e - b) > 0x400000 || !Readable(b, e - b)) return -1;
  return (int)((e - b) / 4);
}

// NULL when the native side may work on the world now
static const char* Busy() {
  DWORD wm = World();
  if (!wm || !Readable(wm, 0xB4)) return "no world manager";
  if (!RB(wm + 0x41)) return "no world loaded";
  if (RB(wm + 0x45)) return "a save is being written";
  return NULL;
}

// ---- the page in flight ----

static struct {
  int stage;                 // 0 idle, 1 page-out begun (script save cycle open)
  DWORD lot, pkg, script;
  u64 lotId, guid, ticks;
  DWORD gen, worldHash;
  wchar_t page[MAX_PATH], temp[MAX_PATH];
  __declspec(align(16)) BYTE ctx[0x40]; IoSetBuf set; __declspec(align(16)) BYTE rw[0x200]; __declspec(align(16)) BYTE table[0x100]; // EA sizes: 0x18, 0x40, 0xAC (writer) / 0x2C (reader), 0x84
} g;

// the log never holds an absolute path (user name): page files are named relative to the page root
static const wchar_t* Rel(const wchar_t* p) {
  size_t n = wcslen(g_root);
  return n && !wcsncmp(p, g_root, n) ? p + n : L"(outside the page root)";
}

// Which faults this file may catch: hardware faults raised inside TS3W.exe's image or inside this module. Anything
// else continues the search: software exceptions (C++ throws, RaiseException) and faults in other modules or in
// generated code belong to whoever raised them. EA's script host runs inside the lot save and load (managed
// callbacks); TS3W.exe imports both longjmp and RaiseException, and a managed exception that unwinds through these
// frames is not ours to stop [inferred which of the two Mono's interpreter uses; either way it passes: a longjmp
// never consults a filter, and a software exception code is not in the list].
static DWORD_PTR g_img, g_self;
static DWORD g_selfSize;
static bool OurFault(const EXCEPTION_POINTERS* x) {
  DWORD code = x->ExceptionRecord->ExceptionCode;
  DWORD_PTR at = (DWORD_PTR)x->ExceptionRecord->ExceptionAddress;
  bool hardware = code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_PRIV_INSTRUCTION;
  return hardware && ((at >= g_img && at < g_img + kHostSize) || (at >= g_self && at < g_self + g_selfSize));
}

static DWORD ScriptCtx(const BYTE* set, int* index, int* count) {
  DWORD n = *(const DWORD*)(set + 4), arr = *(const DWORD*)(set + 8);
  if (count) *count = (int)n;
  if (!arr || n > 64 || !Readable(arr, n * 4)) return 0;
  for (DWORD i = 0; i < n; i++) {
    DWORD c = RD(arr + i * 4);
    if (c && Readable(c, 0x44) && RD(c) == kScriptCtxVtable) { if (index) *index = (int)i; return c; }
  }
  return 0;
}

static DWORD OpenPackage(const wchar_t* path, bool write) {
  g_step = "package new";
  DWORD mem = write ? ((DWORD(__cdecl*)(DWORD, const char*, DWORD, DWORD, DWORD, DWORD))(DWORD_PTR)aNewTagged)(0x398, "Atlas/Page", 0, 0, 0, 0)
                    : ((DWORD(__cdecl*)(DWORD))(DWORD_PTR)aNew)(0x398);
  if (!mem) return 0;
  g_step = "package ctor";
  DWORD pkg = T2(aPkgCtor, mem, write ? path : NULL, 0);
  if (!pkg || RD(pkg) != kPkgVtable) { Log("p1: package object has vtable 0x%08X, expected 0x%08X", pkg ? RD(pkg) : 0, kPkgVtable); return 0; }
  T0(RD(RD(pkg + 4)), pkg + 4);                              // AddRef
  g_step = "package open";
  bool ok = true;
  if (!write) ok = (T1(VT(pkg, 0x2C), pkg, path) & 0xFF) != 0; // set path
  ok = ok && (T0(VT(pkg, 0x04), pkg) & 0xFF) && (T3(VT(pkg, 0x18), pkg, write ? 2 : 1, 6, 0) & 0xFF);
  if (!ok) { T0(VT(pkg, 0x08), pkg); T0(RD(RD(pkg + 4) + 4), pkg + 4); return 0; }
  return pkg;
}

static void ClosePackage(DWORD pkg, bool commit) {
  g_step = "package commit";
  if (commit) T0(VT(pkg, 0x1C), pkg);
  g_step = "package close";
  T0(VT(pkg, 0x08), pkg);
  T0(RD(RD(pkg + 4) + 4), pkg + 4);                          // Release
}

// teardown calls run from __finally blocks, also while a fault unwinds: each is fenced so one bad destructor cannot
// stop the others or replace the fault being reported
static void Quiet(const char* what, DWORD fn, void* self) {
  __try { T0(fn, self); }
  __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { Log("p1: fault in teardown of the %s", what); }
}
static void CloseQuiet(DWORD pkg, bool commit) {
  __try { ClosePackage(pkg, commit); }
  __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { Log("p1: fault in teardown of the package"); }
}

static void LogEntry(DWORD type, DWORD group, u64 inst, DWORD size) {
  Log("p1 page: resource type 0x%08X group 0x%08X instance 0x%016I64X, %lu bytes", type, group, inst, size);
}

// D-set (docs/022 §8.8.27): the window shift a page was written in, in "<page>.shift" ("x z", metres); absent = (0, 0)
// (born sources and pages of builds before it are in the world frame). [PagedLots] TileLocal=1 (docs/022 §8.8.29) writes
// "tile tx tz ox oz lx lz" instead: the lot's 2048 m tile, its origin in the window frame and the lot origin local to it
// (tilelocal.h). Both formats are read whatever the switch says; the step at page-in is the same whole-metre value.
static int g_tileLocal;   // [PagedLots] TileLocal, default 0
static bool ShiftWrite(const wchar_t* page, DWORD lot) {
  wchar_t f[MAX_PATH]; int s[2]; AtlasRebaseShiftNow(s);
  if (_snwprintf(f, MAX_PATH, L"%s.shift", page) < 0) return false;
  TlRec r; memset(&r, 0, sizeof r); r.kind = kTlOld; r.ox = s[0]; r.oz = s[1];
  if (g_tileLocal && Readable(lot + 0x190, 0xC)) {   // lot origin +0x190 / +0x198 [verified RB-0, rebase.cpp lot group L]
    r = TlMake(RF(lot + 0x190), RF(lot + 0x198), s[0], s[1]);
    Log("p1 out: tile-local sidecar: tile (%d, %d), origin (%d, %d), lot local (%.3f, %.3f), window (%d, %d)", r.tx, r.tz, r.ox, r.oz, r.lx, r.lz, s[0], s[1]);
  } else if (g_tileLocal) Log("p1 out: tile-local sidecar: lot origin not readable, shift format written (%d, %d)", s[0], s[1]);
  char t[96]; const int n = TlFormat(r, t, sizeof t);
  return n > 0 && WriteAll(f, t, (DWORD)n);
}
// the window shift of the page's write frame (what AtlasRebasePageInBegin takes as recorded)
static void ShiftRead(const wchar_t* page, DWORD lot, int out[2]) {
  out[0] = out[1] = 0;
  wchar_t f[MAX_PATH]; if (_snwprintf(f, MAX_PATH, L"%s.shift", page) < 0) return;
  DWORD n = 0; BYTE* p = ReadAll(f, &n); if (!p) return;
  char t[96]; const DWORD k = n < sizeof t - 1 ? n : sizeof t - 1; memcpy(t, p, k); t[k] = 0; free(p);
  const TlRec r = TlParse(t); TlFrame(r, out);
  if (r.kind != kTlTile) return;
  int now[2]; AtlasRebaseShiftNow(now);
  const float ex = TlAt(r.tx, r.lx, now[0]), ez = TlAt(r.tz, r.lz, now[1]);
  const bool rd = Readable(lot + 0x190, 0xC); const float lx = rd ? RF(lot + 0x190) : 0.0f, lz = rd ? RF(lot + 0x198) : 0.0f;
  const bool ok = rd && fabs(lx - ex) <= 0.01f && fabs(lz - ez) <= 0.01f;
  Log("p1 in: tile-local sidecar: tile (%d, %d), origin at write (%d, %d), now (%d, %d); lot origin %s (expected %.3f, %.3f; live %.3f, %.3f)",
      r.tx, r.tz, r.ox, r.oz, TlOrigin(r.tx, now[0]), TlOrigin(r.tz, now[1]), ok ? "ok" : rd ? "MOVED" : "unreadable", ex, ez, lx, lz);
}
static int OutBegin(u64 lotId, const char* saveId, const char* world, u64 guid, u64 ticks) {
  if (g.stage) return -1;
  if (AtlasOopPagingStopped(true)) return -7; // [PagedLots] Oop=1 and the store is not armed (logged there)
  const char* busy = Busy(); if (busy) { Log("p1 out: REFUSED %s", busy); return -2; }
  DWORD lot = FindLot(lotId);
  if (!lot) { Log("p1 out: REFUSED lot 0x%016I64X is not a plain lot of this world", lotId); return -3; }
  if (!RD(lot + 0x2D0)) { Log("p1 out: REFUSED lot has no object layer"); return -4; }
  if (LotObjects(lot, NULL) <= 0) { Log("p1 out: REFUSED lot object vector empty or unreadable"); return -5; }
  if (!Root()) { Log("p1 out: REFUSED page root not available"); return -6; }
  char key[128], wk[128]; Key(saveId, world, key, sizeof key); Key(world, "world", wk, sizeof wk);
  if (!key[0] || !wk[0]) return -7;
  wchar_t dir[MAX_PATH];
  _snwprintf(dir, MAX_PATH, L"%s%S", g_root, key); dir[MAX_PATH - 1] = 0; CreateDirectoryW(dir, NULL);
  wcscat(dir, L"\\"); { wchar_t w[128]; _snwprintf(w, 128, L"%S", wk); wcscat(dir, w); } CreateDirectoryW(dir, NULL);
  memset(&g, 0, sizeof g);
  for (g.gen = 1; g.gen < 100000; g.gen++) { // pages are immutable: a new generation each time
    if (_snwprintf(g.page, MAX_PATH, L"%s\\%016I64x-%08lx.page", dir, lotId, g.gen) < 0) return -8;
    if (GetFileAttributesW(g.page) == INVALID_FILE_ATTRIBUTES) break;
  }
  if (_snwprintf(g.temp, MAX_PATH, L"%s.temp", g.page) < 0) return -8;
  DeleteFileW(g.temp);
  g.lot = lot; g.lotId = lotId; g.guid = guid; g.ticks = ticks; g.worldHash = Fnv(wk);
  g.pkg = OpenPackage(g.temp, true);
  if (!g.pkg) { Log("p1 out: FAIL package not created at %S", Rel(g.temp)); return -9; }
  g_step = "stream context"; T2(aCtxCtor, g.ctx, g.pkg, 1);  // byte order 1, as EA's save
  g_step = "io set";
  T0(aSetInit, g.set);
  T0(aWriterCtor, g.rw); T0(aWriterInit, g.rw);
  T2(aSetFill, g.set, 0, g.rw);                              // (reader, writer): a per-lot save needs the writer
  T1(aSetMode, g.set, 0);                                    // persist tables per lot (set+0x19 = 0)
  int idx = -1, n = 0; g.script = ScriptCtx(g.set, &idx, &n);
  Log("p1 out: io set has %d contexts, script context index %d at 0x%08X, world-level %d, set+0x19 %d", n, idx, g.script, g.script ? RB(g.script + 0x42) : -1, g.set[0x19]);
  int err = !g.script ? -10 : RB(g.script + 0x42) ? -11 : RB(g.script + 0x41) || RB(g.script + 0x40) ? -12 : 0;
  if (!err) {
    g_step = "script save begin (0x94ED90)";
    T0(aScriptSaveBegin, g.script);                          // managed BeginSaveObjects: EA's writer exists from here
    if (!RB(g.script + 0x41)) err = -13;
  }
  if (err) { // nothing of the lot was touched
    g_step = "out cleanup";
    T0(aCtxDtor, g.ctx); T0(aSetDtor, g.set); T0(aWriterDtor, g.rw); ClosePackage(g.pkg, false); DeleteFileW(g.temp);
    Log("p1 out: FAIL script context not usable (%d)", err);
    return err;
  }
  T1(aTableCtor, g.table, 0);
  g.stage = 1;
  AtlasSaveBlock(1, "EA's script save cycle is open for a page-out");
  return 0;
}

static int OutWrite(DWORD count, DWORD census) {
  if (g.stage != 1) return -1;
  g.stage = 0;
  AtlasSaveBlock(1, NULL);
  DWORD lot = g.lot, r = 0;
  BYTE had75 = RB(lot + 0x75), ctxOk = 0;
  bool cycleOpen = true, wrote = false;
  __try {
    // no group record in a page (docs/016 §6.4): EA writes it only when lot+0x75 is set
    RB(lot + 0x75) = 0;
    g_step = "lot object save (vtable +0x28)";
    DWORD slot = VT(lot, 0x28);
    if (slot != aLotSave) Log("p1 out: lot vtable +0x28 is 0x%08X, not 0x%08X (another module's hook; called as it is)", slot, aLotSave);
    r = T3(slot, lot, g.ctx, g.table, g.set);
    RB(lot + 0x75) = had75;
    cycleOpen = RB(g.script + 0x41) != 0;
    g_step = "resource table save"; T5(aTableSave, g.table, g.ctx, kTableGroup, (DWORD)g.lotId, (DWORD)(g.lotId >> 32), 0);
    ctxOk = g.ctx[0x14];
    wrote = true;
  } __finally { // also when a fault or a script exception unwinds through here
    RB(lot + 0x75) = had75;
    Quiet("resource table", aTableDtor, g.table); Quiet("stream context", aCtxDtor, g.ctx); Quiet("io set", aSetDtor, g.set); Quiet("writer", aWriterDtor, g.rw);
    CloseQuiet(g.pkg, wrote);
    if (!wrote) DeleteFileW(g.temp);
  }
  Log("p1 out: lot save returned 0x%X, stream context ok %d, lot+0x75 was %d, script cycle %s", r & 0xFF, ctxOk, had75, cycleOpen ? "STILL OPEN" : "ended");
  if (cycleOpen) { Log("p1 out: FAIL EA's script save cycle did not end; the managed writer statics are still set"); DeleteFileW(g.temp); return -20; }
  g_step = "page check";
  DWORD len = 0; BYTE* p = ReadAll(g.temp, &len);
  DWORD objs = 0, script = 0;
  int entries = p ? Dbpf(p, len, kTypeObjects, g.lotId, &objs, LogEntry) : -1;
  if (p) Dbpf(p, len, kTypeScript, 1, &script, NULL);
  DWORD crc = p ? Crc32(p, len) : 0; free(p);
  if (entries < 0 || !objs || !script) { Log("p1 out: FAIL page is not a complete package (%d resources, object list %lu bytes, script stream %lu bytes), kept as %S", entries, objs, script, Rel(g.temp)); return -21; }
  if (!MoveFileExW(g.temp, g.page, MOVEFILE_WRITE_THROUGH)) { Log("p1 out: FAIL rename to %S (%lu)", Rel(g.page), GetLastError()); return -22; }
  PageHeader h; memset(&h, 0, sizeof h);
  h.lotId = g.lotId; h.generation = g.gen; h.worldHash = g.worldHash; h.gameGuid = g.guid; h.simTicks = g.ticks; h.linkStamp = g_stamp;
  h.pkgLength = len; h.pkgCrc = crc; h.objectCount = count; h.censusHash = census;
  HeaderSeal(&h);
  wchar_t hdr[MAX_PATH], last[MAX_PATH];
  if (_snwprintf(hdr, MAX_PATH, L"%s.hdr", g.page) < 0 || _snwprintf(last, MAX_PATH, L"%sp1-last.txt", g_root) < 0) return -23;
  if (!WriteAll(hdr, &h, sizeof h) || !WriteAll(last, hdr, (DWORD)((wcslen(hdr) + 1) * sizeof(wchar_t)))) { Log("p1 out: FAIL header not written (%lu)", GetLastError()); return -23; }
  if (!ShiftWrite(g.page, g.lot)) { Log("p1 out: FAIL shift sidecar not written (%lu)", GetLastError()); return -23; }
  Log("p1 out: page %S, %lu bytes, crc 0x%08X, generation %lu, object list %lu bytes, script stream %lu bytes, %d resources", Rel(g.page), len, crc, g.gen, objs, script, entries);
  AtlasOopVerifySubmit(g.lotId, g.gen, g.page, &h); // the host re-reads it before drop may destroy anything
  return 0;
}

// docs/023 §6: page-in step timers. Milliseconds from the performance counter.
static double Now() {
  LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f);
  return c.QuadPart * 1000.0 / f.QuadPart;
}
// begin and end of the script state load are calls EA makes through the script context's vtable (slots +8 and +0xC,
// 0x950240 and 0x94FB60, both two stack arguments, `ret 8` [verified, capstone]). They are timed without a hook: for
// the one call of the lot load the context points at a private copy of its vtable with these two thunks in it, and
// gets EA's vtable back before the set is destroyed. EA's shared vtable is never written. Slot +8 runs twice per
// load, so the thunks sum.
static DWORD g_vt[9], g_eaBegin, g_eaEnd;
static double g_tBegin, g_tEnd;
static DWORD __fastcall BeginThunk(P self, P, DWORD a, DWORD b) { double t = Now(); DWORD r = T2(g_eaBegin, self, a, b); g_tBegin += Now() - t; return r; }
static DWORD __fastcall EndThunk(P self, P, DWORD a, DWORD b) { double t = Now(); DWORD r = T2(g_eaEnd, self, a, b); g_tEnd += Now() - t; return r; }
static DWORD g_lastList, g_lastScript; // sizes of the two streams of the page LastPage checked

// the last page: header path from p1-last.txt, header and package checked. NULL = good.
// the header path of the last page (p1-last.txt), checked to be below the page root. NULL = good.
static const char* LastHdr(wchar_t* hdr) {
  wchar_t last[MAX_PATH];
  if (!Root() || _snwprintf(last, MAX_PATH, L"%sp1-last.txt", g_root) < 0) return "no page root";
  DWORD n = 0; BYTE* p = ReadAll(last, &n);
  if (!p || n < 4 || n > MAX_PATH * sizeof(wchar_t) || (n & 1) || ((wchar_t*)p)[n / 2 - 1]) { free(p); return "no last page"; }
  memcpy(hdr, p, n); free(p);
  size_t len = wcslen(hdr);
  if (len < 5 || wcsncmp(hdr, g_root, wcslen(g_root)) || wcsstr(hdr, L"..")) return "last page is outside the page root";
  return NULL;
}
static const char* LastPage(PageHeader* h, wchar_t* page) {
  wchar_t hdr[MAX_PATH];
  const char* bad = LastHdr(hdr);
  if (bad) return bad;
  size_t len = wcslen(hdr);
  DWORD n = 0; BYTE* p = ReadAll(hdr, &n);
  const char* why = p ? HeaderCheck((const PageHeader*)p, n, g_stamp) : "header missing";
  if (!why) memcpy(h, p, sizeof *h);
  free(p);
  if (why || !page) return why;
  wcscpy(page, hdr); page[len - 4] = 0; // drop ".hdr"
  p = ReadAll(page, &n);
  if (!p) return "page missing";
  DWORD objs = 0, script = 0;
  if (n != h->pkgLength || Crc32(p, n) != h->pkgCrc) why = "page length or crc";
  else if (Dbpf(p, n, kTypeObjects, h->lotId, &objs, NULL) < 0 || !objs) why = "page has no object list for the lot";
  else if (Dbpf(p, n, kTypeScript, 1, &script, NULL) < 0 || !script) why = "page has no script stream";
  free(p);
  g_lastList = objs; g_lastScript = script;
  return why;
}

// the page on disk in full (header, length, CRC, index), and that it is the page of this lot: 0 = good
static int PageOk(u64 lotId) {
  PageHeader h; wchar_t page[MAX_PATH];
  const char* why = LastPage(&h, page);
  if (why) { Log("p1 page: not good: %s", why); return 1; }
  if (h.lotId != lotId) { Log("p1 page: the last page is of lot 0x%016I64X, not 0x%016I64X", h.lotId, lotId); return 2; }
  if (int v = AtlasOopPageGate(h.lotId, h.generation)) return v; // 3 verify pending, 4 bad, 5 store not armed (logged there)
  return 0;
}

// loader A (loadera.inl): the page W1 checked on the worker, and the park around the lot load
static bool LoaderAPage(PageHeader* h, wchar_t* page, double* ms);
static void LoaderABefore();
static void LoaderAAfter(DWORD lot);
// born paged (born.inl, docs/036): the lot of the born page-in in flight; In and loader A's W1 then take the world file as the page
static u64 g_bornReq;
static bool BornPage(PageHeader* h, wchar_t* page);
static DWORD __fastcall BornThunk(P lot, P, DWORD ctx, DWORD table, DWORD set, BYTE* flag);

// Return codes: -1..-6 and -10..-12 = refused, nothing loaded; -20 / -21 = the load ran and did not give the page's
// objects (the lot may be partly created). mode 0: the probe's page-in. mode 1: loader A's call (docs/023 §9): the
// page was read and checked by W1 on a worker, the bound proxies are parked after the load, and the scene add is
// left to loader A for when the last init has run.
static int In(u64 guid, const char* world, int mode) {
  if (g.stage) return -1;
  const char* busy = Busy(); if (busy) { Log("p1 in: REFUSED %s", busy); return -2; }
  if (AtlasOopPagingStopped(false)) return -7; // [PagedLots] Oop=1 and the store is not armed (logged there)
  // [Rebase] StripBackground: no lot lands on terrain whose strip is still being built (P1, loader A and born page-in)
  if (AtlasRebaseStripWait("p1 in") < 0) { Log("p1 in: REFUSED strip-pending (the R-9 background strip did not finish)"); return -2; }
  PageHeader h; wchar_t page[MAX_PATH];
  double tFile = Now(), tOpen = 0, tTable = 0, tLoad = 0, tNames = 0, tScene = 0, tEa = -1;
  const char* why = mode ? (LoaderAPage(&h, page, &tFile) ? NULL : "loader A has no checked page") : g_bornReq ? (BornPage(&h, page) ? NULL : "born source not usable") : LastPage(&h, page);
  if (!mode) tFile = Now() - tFile;
  if (why) { Log("p1 in: REFUSED page: %s", why); return -3; }
  char wk[128]; Key(world, "world", wk, sizeof wk);
  if (!g_bornReq && (h.gameGuid != guid || h.worldHash != Fnv(wk))) { Log("p1 in: REFUSED the page was written by another game or world (guid %s, world %s)", h.gameGuid == guid ? "same" : "differs", h.worldHash == Fnv(wk) ? "same" : "differs"); return -6; }
  DWORD lot = FindLot(h.lotId);
  if (!lot || !RD(lot + 0x2D0)) { Log("p1 in: REFUSED lot 0x%016I64X not found or without object layer", h.lotId); return -4; }
  int before = LotObjects(lot, NULL);
  if (g_bornReq && before != 0) { Log("p1 in: REFUSED born lot 0x%016I64X is not empty (%d objects)", h.lotId, before); return -7; }
  tOpen = Now();
  DWORD pkg = OpenPackage(page, false);
  if (!pkg) { Log("p1 in: FAIL package not opened: %S", Rel(page)); return -5; }
  CRITICAL_SECTION* cs = (CRITICAL_SECTION*)(DWORD_PTR)(lot + 0xD0);
  int idx = -1, n = 0, err = 0;
  DWORD r = 0; BYTE flag = 1, ctxOk = 0;
  bool locked = false, table = false;
  DWORD script = 0, swapped = 0;
  unsigned __int64 eaRaw = 0; DWORD eaMode = 0;
  __try {
    g_step = "stream context"; T2(aCtxCtor, g.ctx, pkg, 1);
    tOpen = Now() - tOpen;
    g_step = "io set";
    memset(g.set, 0, sizeof g.set);                          // 0x936EB0 leaves set+0x19 alone
    T0(aSetInit, g.set);
    T0(aReaderCtor, g.rw);
    T2(aSetFill, g.set, g.rw, 0);
    script = ScriptCtx(g.set, &idx, &n);
    err = !script ? -10 : RB(script + 0x42) ? -11 : RB(script + 0x41) || RB(script + 0x40) ? -12 : 0;
    if (!err) {
      g_step = "resource table load"; T1(aTableCtor, g.table, 0); table = true;
      tTable = Now();
      T5(aTableLoad, g.table, g.ctx, kTableGroup, (DWORD)h.lotId, (DWORD)(h.lotId >> 32), 0);
      tTable = Now() - tTable;
      // private vtable copy for this one context (never EA's table); only when the two slots are EA's own
      memcpy(g_vt, (const void*)(DWORD_PTR)kScriptCtxVtable, sizeof g_vt);
      g_tBegin = g_tEnd = 0;
      if (g_vt[2] == 0x00950240 && g_vt[3] == 0x0094FB60) {
        g_eaBegin = g_vt[2]; g_eaEnd = g_vt[3];
        g_vt[2] = (DWORD)(DWORD_PTR)BeginThunk; g_vt[3] = (DWORD)(DWORD_PTR)EndThunk;
        RD(script) = (DWORD)(DWORD_PTR)g_vt; swapped = script;
      } else Log("p1 in: script context slots are 0x%08X / 0x%08X, begin and end not timed", g_vt[2], g_vt[3]);
      EnterCriticalSection(cs); locked = true;               // as Lot_FinishLoad
      g_step = "lot object load (vtable +0x24)";
      DWORD slot = VT(lot, 0x24);
      if (slot != aLotLoad && slot != (DWORD)(DWORD_PTR)BornThunk) Log("p1 in: lot vtable +0x24 is 0x%08X, not 0x%08X (another module's hook; called as it is)", slot, aLotLoad);
      if (mode) LoaderABefore();
      int rec[2]; ShiftRead(page, lot, rec);
      const int ps = AtlasRebasePageInBegin(rec[0], rec[1]);
      if (ps < 0) Log("p1 in: shift: object list not readable (%d), lot objects stay in the page frame (%d, %d)", ps, rec[0], rec[1]);
      tLoad = Now();
      r = T4(slot, lot, g.ctx, g.table, g.set, &flag);
      tLoad = Now() - tLoad;
      if (ps > 0) { int inexact = 0, now[2]; AtlasRebaseShiftNow(now); const int mv = AtlasRebasePageInEnd(&inexact);   // before EA's scene add
        Log("p1 in: shift: page frame (%d, %d), window (%d, %d): %d objects moved (%d rounded to the nearest float)", rec[0], rec[1], now[0], now[1], mv, inexact); }
      if (mode) LoaderAAfter(lot);
      ctxOk = g.ctx[0x14];
      if (Readable(script, 0x5C)) { eaRaw = *(const unsigned __int64*)(DWORD_PTR)(script + 0x50); eaMode = RD(script + 0x58); } // EA's own stopwatch, before the set goes
      // the scene part of Lot_LoadObjectLayer 0xACE0D0; 0xAB5130 runs only when the flag stays set (old record versions)
      // born: EA's world load runs the transform fix-up when the flag stays set (0xACE1B2, ecx = lot, plain ret 0xAB5288)
      if (flag && g_bornReq) { g_step = "transform fix-up (0xAB5130)"; T0(0x00AB5130, lot); }
      else if (flag) Log("p1 in: load left the transform flag set (record version <= 0x11), 0xAB5130 not called");
      tNames = Now();
      g_step = "object names (0xC71740)"; if (ctxOk) T3(aLotNames, lot, g.ctx, (DWORD)h.lotId, (DWORD)(h.lotId >> 32));
      tNames = Now() - tNames; tScene = Now();
      g_step = "scene add (0xAC1130)"; if (!mode) T2(aLotToScene, lot, 1, RB(lot + 0xC1) == 0);
      tScene = Now() - tScene;
    }
  } __finally { // also when a fault or a script exception unwinds through here
    if (swapped) RD(swapped) = kScriptCtxVtable; // EA's vtable back before the set is destroyed
    if (locked) LeaveCriticalSection(cs);
    if (table) Quiet("resource table", aTableDtor, g.table);
    Quiet("stream context", aCtxDtor, g.ctx); Quiet("io set", aSetDtor, g.set); Quiet("reader", aReaderDtor, g.rw);
    CloseQuiet(pkg, false);
  }
  int after = LotObjects(lot, NULL);
  Log("p1 in: io set %d contexts, script index %d (%d); load returned 0x%X, stream context ok %d, objects in the lot vector %d -> %d (page %lu)",
      n, idx, err, r & 0xFF, ctxOk, before, after, h.objectCount);
  if (err) return err;
  if (eaMode != 1) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); tEa = (double)(__int64)eaRaw * 1000.0 / f.QuadPart; }
  else Log("p1 time in: EA's script stopwatch is in rdtsc mode, raw sum %I64u ticks", eaRaw);
  Log("p1 time in: file %.2f open %.2f table %.2f load %.2f (begin %.2f create %.2f end %.2f, ea %.2f) names %.2f scene %.2f ms; %d objects, list %lu B, script %lu B",
      tFile, tOpen, tTable, tLoad, g_tBegin, tLoad - g_tBegin - g_tEnd, g_tEnd, tEa, tNames, tScene, (int)h.objectCount, g_lastList, g_lastScript);
  if (!(r & 1) || !ctxOk) return -20;
  if (g_bornReq) return after == (int)h.objectCount ? 0 : -21;   // born: the lot was empty (-7 above), so all or nothing
  return after - before == (int)h.objectCount ? 0 : -21;
}

static bool PageName(const wchar_t* n) { // <16 hex>-<8 hex>.page[...]
  for (int i = 0; i < 25; i++) {
    wchar_t c = n[i];
    if (i == 16 ? c != L'-' : !((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f'))) return false;
  }
  return !wcsncmp(n + 25, L".page", 5);
}

// Removes what the probe wrote: every page file of every generation and the last-page pointer; folders only when
// empty. Returns the number of files removed.
static int Clean() {
  if (g.stage) return -1;
  if (!Root()) return -2;
  int removed = 0;
  wchar_t p[MAX_PATH], q[MAX_PATH], f[MAX_PATH];
  if (_snwprintf(p, MAX_PATH, L"%sp1-last.txt", g_root) > 0 && DeleteFileW(p)) removed++;
  WIN32_FIND_DATAW dk, dw, df;
  if (_snwprintf(p, MAX_PATH, L"%s*", g_root) < 0) return removed;
  HANDLE hk = FindFirstFileW(p, &dk);
  if (hk == INVALID_HANDLE_VALUE) return removed;
  do {
    if (!(dk.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || dk.cFileName[0] == L'.') continue;
    if (_snwprintf(q, MAX_PATH, L"%s%s\\*", g_root, dk.cFileName) < 0) continue;
    HANDLE hw = FindFirstFileW(q, &dw);
    if (hw == INVALID_HANDLE_VALUE) continue;
    do {
      if (!(dw.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || dw.cFileName[0] == L'.') continue;
      if (_snwprintf(f, MAX_PATH, L"%s%s\\%s\\*.page*", g_root, dk.cFileName, dw.cFileName) < 0) continue;
      HANDLE hf = FindFirstFileW(f, &df);
      if (hf != INVALID_HANDLE_VALUE) {
        do {
          if (!PageName(df.cFileName) || _snwprintf(f, MAX_PATH, L"%s%s\\%s\\%s", g_root, dk.cFileName, dw.cFileName, df.cFileName) < 0) continue;
          if (DeleteFileW(f)) removed++;
        } while (FindNextFileW(hf, &df));
        FindClose(hf);
      }
      if (_snwprintf(f, MAX_PATH, L"%s%s\\%s", g_root, dk.cFileName, dw.cFileName) > 0) RemoveDirectoryW(f); // only when empty
    } while (FindNextFileW(hw, &dw));
    FindClose(hw);
    if (_snwprintf(q, MAX_PATH, L"%s%s", g_root, dk.cFileName) > 0) RemoveDirectoryW(q);
  } while (FindNextFileW(hk, &dk));
  FindClose(hk);
  Log("p1 clean: %d files removed under the page root", removed);
  return removed;
}

// docs/016 §8, the part a running game can answer: read only, except for one I/O set made and destroyed.
static int Inspect() {
  DWORD wm = World();
  Log("p1 inspect: world manager 0x%08X, loaded %d, save writing %d, +0x40 %d, global layer 0x%08X, object service 0x%08X, script host 0x%08X, last id 0x%08X%08X",
      wm, wm ? RB(wm + 0x41) : -1, wm ? RB(wm + 0x45) : -1, wm ? RB(wm + 0x40) : -1, wm ? RD(wm + 0xB0) : 0, RD(kObjSvcPP), RD(kScriptHostPP), RD(kLastIdP + 4), RD(kLastIdP));
  static const struct { const char* name; DWORD a; } kEntries[] = {
    { "lot load", aLotLoad }, { "lot save", aLotSave }, { "script save begin", aScriptSaveBegin }, { "script load begin", 0x0094FF00 }, { "script drain", 0x0094EF80 },
    { "set init", aSetInit }, { "set fill", aSetFill }, { "set dtor", aSetDtor }, { "ctx ctor", aCtxCtor }, { "ctx open", 0x007D8290 }, { "pkg ctor", aPkgCtor },
    { "table save", aTableSave }, { "table load", aTableLoad }, { "names", aLotNames }, { "scene add", aLotToScene }, { "destroy by id", 0x00939420 }, { "new id", 0x007CFC00 } };
  for (int i = 0; i < (int)(sizeof kEntries / sizeof kEntries[0]); i++) { // a jmp at an entry = somebody's detour
    const BYTE* b = (const BYTE*)(DWORD_PTR)kEntries[i].a;
    Log("p1 inspect: %s 0x%08X starts %02X %02X %02X %02X %02X%s", kEntries[i].name, kEntries[i].a, b[0], b[1], b[2], b[3], b[4], b[0] == 0xE9 || b[0] == 0xEB ? " (detoured)" : "");
  }
  const char* busy = Busy();
  if (busy) { Log("p1 inspect: %s, set not probed", busy); return 1; }
  DWORD b = RD(wm + 0x9C), e = RD(wm + 0xA0);
  static DWORD all[kAtlasMaxLots];
  int layerNodes = 0, hooked = 0, groups = 0, layers = 0;
  const int nodes = (int)((e - b) / 4), lots = AtlasCollectLots(b, e, kLotVtable, all, kAtlasMaxLots, &layerNodes, NULL);
  for (int i = 0; i < lots && i < kAtlasMaxLots; i++) {
    DWORD lot = all[i];
    groups += RB(lot + 0x75); layers += RD(lot + 0x2D0) != 0;
    if ((VT(lot, 0x24) != aLotLoad && VT(lot, 0x24) != (DWORD)(DWORD_PTR)BornThunk) || VT(lot, 0x28) != aLotSave) hooked++;
  }
  Log("p1 inspect: %d nodes in the world list, %d layer nodes in the tree, %d lots, %d with a script object group (lot+0x75), %d with an object layer, %d with a foreign load/save slot", nodes, layerNodes, lots, groups, layers, hooked);
  g_step = "inspect io set";
  IoSetBuf set; memset(set, 0, sizeof set);
  T0(aSetInit, set); T2(aSetFill, set, 0, 0);
  int idx = -1, n = 0; DWORD s = ScriptCtx(set, &idx, &n);
  Log("p1 inspect: fresh io set: %d contexts, script context index %d, world-level (+0x42) %d, load begun %d, save begun %d, set+0x19 %d",
      n, idx, s ? RB(s + 0x42) : -1, s ? RB(s + 0x40) : -1, s ? RB(s + 0x41) : -1, set[0x19]);
  T0(aSetDtor, set);
  Log("p1 inspect: EA 1.69 addresses are not mapped; this probe runs on Steam 1.67 only (link stamp 0x%08X)", g_stamp);
  return s && !RB(s + 0x42) ? 0 : 2;
}


// docs/021 §3: EA rebuilds a lot's imposter at save only when lot+0xBA (dirty) is set (gate 0xAD9730); a rebuild
// while the lot is paged out would bake an empty lot. The probe notes the byte before page-out and puts it back
// after the drop and after page-in, so its own destroys and creates leave the gate as it was [inferred that this is
// enough; World.RegenImposter from script is not blocked here]. op 0 = note, 1 = after drop, 2 = after page-in, 3 = after
// a loader A page-in: log and end the paged state in rings (loader A held the byte while the lot was half done and
// published EA's value with it).
static BYTE g_dirtyWas;
static DWORD g_dirtyLot;
static int g_inCount;
static int Imposter(u64 lotId, int op) {
  if (op == 1) AtlasOopLotDropped(lotId); else if (op >= 2) AtlasOopLotLive(lotId);  // before any exit: the store's entries of the lot
  DWORD lot = FindLot(lotId);
  if (!lot) { if (op >= 2) AtlasPagedLot(lotId, 0, 0); return -1; }  // the page-in is over either way: no longer paged
  BYTE now = RB(lot + 0xBA);
  if (op == 0) { if (lot != g_dirtyLot) g_inCount = 0; /* memory reuse is compared per lot */ g_dirtyWas = now; g_dirtyLot = lot; Log("p1 imposter: lot+0xBA (imposter dirty) is %d before page-out", now); return now; }
  if (lot != g_dirtyLot) { if (op >= 2) AtlasPagedLot(lotId, lot, 0); return -1; }
  if (op == 3) {
    AtlasPagedLot(lotId, lot, 0);  // docs/031 C3: the page-in is over, the lot is no longer paged for rings
    Log("p1 imposter: lot+0xBA %d after page-in, kept as loader A published it (%d before page-out)", now, g_dirtyWas);
    return now;
  }
  if (now != g_dirtyWas) RB(lot + 0xBA) = g_dirtyWas;
  AtlasPagedLot(lotId, lot, op == 1);  // [PagedLots] SaveGuard holds the imposter rebuild while the lot is empty
  Log("p1 imposter: lot+0xBA %d %s, %s %d", now, op == 1 ? "after drop" : "after page-in", now != g_dirtyWas ? "put back to" : "unchanged from", g_dirtyWas);
  return now;
}

// Address-space state of the process at a probe step. shortcut: process level only (private committed bytes, free
// space, largest free run); the main heap's own core list (core count, free bytes inside cores) is not read here:
// that needs a static read of the heap at [0x11CB864] first. Reuse note: Rodney's rule is that cores EA does not
// return are fine as long as the freed space is used again, so the second cycle is compared with the first.
static double g_inCommit[2];
static int Mem(const char* tag) {
  MEMORY_BASIC_INFORMATION m;
  unsigned __int64 priv = 0, freeAll = 0, largest = 0;
  DWORD regions = 0;
  for (DWORD_PTR a = 0x10000; a < 0xFFFE0000 && VirtualQuery((void*)a, &m, sizeof m); a = (DWORD_PTR)m.BaseAddress + m.RegionSize) {
    if (m.State == MEM_FREE) { freeAll += m.RegionSize; if (m.RegionSize > largest) largest = m.RegionSize; }
    else if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE) { priv += m.RegionSize; regions++; }
    if ((DWORD_PTR)m.BaseAddress + m.RegionSize < a) break; // wrapped
  }
  const double MB = 1048576.0;
  Log("p1 mem %s: private committed %.1f MB in %lu regions, free %.1f MB, largest free run %.1f MB", tag, priv / MB, regions, freeAll / MB, largest / MB);
  if (!strcmp(tag, "after in")) {
    if (g_inCount < 2) g_inCommit[g_inCount] = priv / MB;
    if (++g_inCount == 2) {
      double pct = g_inCommit[0] > 0 ? (g_inCommit[1] - g_inCommit[0]) * 100.0 / g_inCommit[0] : 0;
      Log("p1 mem reuse: private committed after page-in %.1f MB (cycle 1) -> %.1f MB (cycle 2), %+.2f%%: %s (recorded, not a gate; main-heap core count not read)",
          g_inCommit[0], g_inCommit[1], pct, pct <= 5.0 ? "within 5%" : "ABOVE 5%");
    }
  }
  return (int)(priv / MB);
}

// ---- internal calls (cdecl; u64 as low, high) ----

// -99 to the script half, which then marks the session damaged and refuses every later command
static int Fault(const char* what, const EXCEPTION_POINTERS* x) {
  if (!OurFault(x)) return EXCEPTION_CONTINUE_SEARCH;
  Log("p1: native fault 0x%08X at 0x%p in %s, step '%s'. The world may be damaged: do not save.", x->ExceptionRecord->ExceptionCode, x->ExceptionRecord->ExceptionAddress, what, g_step);
  g.stage = 0;
  AtlasSaveBlock(0, "a P1 native fault: the world may be damaged");
  AtlasSaveBlock(1, NULL);
  return EXCEPTION_EXECUTE_HANDLER;
}
#define GUARDED(name, expr) \
  int r = -99; g_step = ""; \
  __try { r = (expr); } __except (Fault(name, GetExceptionInformation())) { r = -99; } \
  return r;

#include "loadera.inl" // loader A, build A of docs/023 §9: compiled here so it shares this file's helpers
#include "born.inl"    // born paged, docs/036: skip far lots at a first-visit load, page them in from the world file
// rebase R-9 (docs/022 §8.8.16): a lot born paged in this world and not paged in yet is an empty shell (sim thread); the
// lot of the page-in in flight is not (F4, G-632: loader A may still be building it at the old coordinates)
bool AtlasLotBornEmpty(u64 id) { return id != g_bornReq && BornFind(g_set, g_setN, id) >= 0; }
// the rebase gate refuses while a born page-in is in flight (F4, G-632)
bool AtlasBornBusy() { return g_bornReq != 0; }
#include "streamreader.inl" // our own script stream reader, native half (docs/035)
#include "predict.inl"      // predictive streaming read-ahead and [Stream] switches (docs/050 PS-4)

static int __cdecl IcVersion() { return P1_VERSION; }
static int __cdecl IcFarM() { return g_farM; }
int AtlasFarM() { return g_farM; }  // rings.cpp PX-3 (docs/066): the fill's reach is born's
static int g_lotRect;   // [PagedLots] LotRect (docs/058 G-666): the script's PagedLots.Dist measures to the lot rectangle
static int __cdecl IcLotRect() { return g_lotRect; }
static int g_routeAware;   // [PagedLots] RouteAware (docs/020 §12): route-aware page-out in the script (RouteAware.cs)
static int __cdecl IcRouteAware() { return g_routeAware; }
static void __cdecl IcLog(const void* line) { char s[1024]; Str(line, s, sizeof s); Log("%s", s); }
static u64 g_pollArg;
static int __cdecl IcPoll() {
  wchar_t path[MAX_PATH]; _snwprintf(path, MAX_PATH, L"%satlas-cmd.txt", g_dir); path[MAX_PATH - 1] = 0;
  if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return 0;
  DWORD n = 0; BYTE* p = ReadAll(path, &n);
  if (!DeleteFileW(path)) { free(p); return 0; } // a command that cannot be consumed would run every second
  char line[64] = ""; if (p) memcpy(line, p, n < 63 ? n : 63); free(p);
  for (char* c = line; *c; c++) if (*c == '\r' || *c == '\n') *c = 0;
  int code = ParseCmd(line, &g_pollArg);
  Log("p1: command file '%s' -> %s", line, code ? "accepted" : "not a command");
  return code;
}
static u64 __cdecl IcPollArg() { return g_pollArg; }
static int LotCountImpl(u64 id) { DWORD lot = FindLot(id); return lot ? LotObjects(lot, NULL) : -1; }
static int __cdecl IcLotCount(DWORD lo, DWORD hi) { GUARDED("LotCount", LotCountImpl(lo | (u64)hi << 32)) }
static u64 __cdecl IcLotObject(DWORD lo, DWORD hi, int index) {
  u64 id = 0;
  __try {
    DWORD b = 0, lot = FindLot(lo | (u64)hi << 32);
    int n = lot ? LotObjects(lot, &b) : 0;
    DWORD obj = index >= 0 && index < n ? RD(b + (DWORD)index * 4) : 0;
    if (obj && Readable(obj, 0x10)) id = RD(obj + 8) | (u64)RD(obj + 0xC) << 32;
  } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { id = 0; }
  return id;
}
static int __cdecl IcInspect() { GUARDED("Inspect", Inspect()) }
static int OutBeginImpl(DWORD lo, DWORD hi, const void* saveId, const void* world, u64 guid, u64 ticks) {
  char s[300], w[128]; Str(saveId, s, sizeof s); Str(world, w, sizeof w);
  return OutBegin(lo | (u64)hi << 32, s, w, guid, ticks);
}
static int __cdecl IcOutBegin(DWORD lo, DWORD hi, const void* saveId, const void* world, DWORD gLo, DWORD gHi, DWORD tLo, DWORD tHi) {
  GUARDED("OutBegin", OutBeginImpl(lo, hi, saveId, world, gLo | (u64)gHi << 32, tLo | (u64)tHi << 32))
}
static int __cdecl IcOutWrite(int count, DWORD census) { GUARDED("OutWrite", OutWrite((DWORD)count, census)) }
static int __cdecl IcPageOk(DWORD lo, DWORD hi) { return PageOk(lo | (u64)hi << 32); }
static int InImpl(u64 guid, const void* world) { char w[128]; Str(world, w, sizeof w); return In(guid, w, 0); }
static int __cdecl IcIn(DWORD gLo, DWORD gHi, const void* world) { GUARDED("In", InImpl(gLo | (u64)gHi << 32, world)) }
static int __cdecl IcClean() { return Clean(); }
static int __cdecl IcImposter(DWORD lo, DWORD hi, int op) { int r = -1; __try { r = Imposter(lo | (u64)hi << 32, op); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -1; } return r; }
static int __cdecl IcMem(const void* tag) { char t[64]; Str(tag, t, sizeof t); return Mem(t); }
static u64 __cdecl IcMicros() { return (u64)(Now() * 1000.0); }
static DWORD __cdecl IcLast(int what) {
  PageHeader h;
  if (LastPage(&h, NULL)) return 0;
  return what == 0 ? (DWORD)h.lotId : what == 1 ? (DWORD)(h.lotId >> 32) : what == 2 ? h.objectCount : what == 3 ? h.censusHash : 0;
}

typedef bool (*AtlasInstallFn)();
void AtlasPatchRegister(const char* name, AtlasInstallFn fn);  // atlas.cpp
// Loader A through the patch registry: until it is released g_loaderA stays 0 and "loadA" takes EA's path.
static wchar_t g_laIni[MAX_PATH];
static bool LoaderAInstall() { LoaderAInit(g_laIni); StreamReaderInit(g_laIni); return g_loaderA && g_laShape; } // the reader needs loader A (docs/035)
// born paged (docs/036) through the same registry: the slot swap happens only when the registry releases it
static bool BornInstall() { bool on = BornInit(g_laIni); PredictInit(g_laIni); return on; } // [Stream] needs born's state (docs/050)

static DWORD WINAPI Boot(LPVOID) {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_dir); ini[MAX_PATH - 1] = 0;
  int probe = (int)GetPrivateProfileIntW(L"PagedLots", L"Probe", 0, ini);
  g_farM = (int)GetPrivateProfileIntW(L"PagedLots", L"FarM", 250, ini);
  if (g_farM < 150) g_farM = 150;                            // measured to the lot corner (or rectangle, LotRect=1): stays well past a lot's diagonal
  g_lotRect = (int)GetPrivateProfileIntW(L"PagedLots", L"LotRect", 0, ini) == 1;
  g_tileLocal = (int)GetPrivateProfileIntW(L"PagedLots", L"TileLocal", 0, ini) == 1;
  g_routeAware = (int)GetPrivateProfileIntW(L"PagedLots", L"RouteAware", 0, ini) == 1;
  if (probe != 1) { Log("paged lots: off (Probe=%d)", probe); return 0; }
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  g_img = (DWORD_PTR)img;
  g_stamp = *(const DWORD*)(nt + 8);
  DWORD size = *(const DWORD*)(nt + 0x50);
  if (g_stamp != kHostStamp || size != kHostSize) { Log("paged lots: SKIP not TS3W.exe Steam 1.67 (link stamp 0x%08X, image size 0x%08X); EA 1.69 is not mapped", g_stamp, size); return 0; }
  if (!SelfCheck()) { Log("paged lots: SKIP self-check failed (first: %s)", g_firstFail); return 0; }
  static const AtlasIcall kIcs[] = {
    { "Atlas.Native::Version", (const void*)IcVersion }, { "Atlas.Native::Log", (const void*)IcLog }, { "Atlas.Native::Poll", (const void*)IcPoll },
    { "Atlas.Native::PollArg", (const void*)IcPollArg }, { "Atlas.Native::LotCount", (const void*)IcLotCount }, { "Atlas.Native::LotObject", (const void*)IcLotObject },
    { "Atlas.Native::Inspect", (const void*)IcInspect }, { "Atlas.Native::OutBegin", (const void*)IcOutBegin }, { "Atlas.Native::OutWrite", (const void*)IcOutWrite },
    { "Atlas.Native::PageOk", (const void*)IcPageOk }, { "Atlas.Native::In", (const void*)IcIn }, { "Atlas.Native::Last", (const void*)IcLast },
    { "Atlas.Native::FarM", (const void*)IcFarM }, { "Atlas.Native::Clean", (const void*)IcClean }, { "Atlas.Native::LotRect", (const void*)IcLotRect },
    { "Atlas.Native::RouteAware", (const void*)IcRouteAware },
    { "Atlas.Native::Imposter", (const void*)IcImposter }, { "Atlas.Native::Mem", (const void*)IcMem },
    { "Atlas.Native::Micros", (const void*)IcMicros },
    { "Atlas.Native::LoadABegin", (const void*)IcLoadABegin }, { "Atlas.Native::LoadAStep", (const void*)IcLoadAStep },
    { "Atlas.Native::LoadAAbort", (const void*)IcLoadAAbort }, { "Atlas.Native::LoadAPath", (const void*)IcLoadAPath },
    { "Atlas.Native::LoadAStatus", (const void*)IcLoadAStatus }, { "Atlas.Native::LoadAHurry", (const void*)IcLoadAHurry },
    { "Atlas.Native::LoadASaveDrain", (const void*)IcLoadASaveDrain },
    { "Atlas.Native::LoadABudget", (const void*)IcLoadABudget }, { "Atlas.Native::P1DecodeAhead", (const void*)IcP1DecodeAhead } };
  if (!AtlasIcallsAdd(kIcGroupP1, "p1", kIcs, (int)(sizeof kIcs / sizeof kIcs[0]))) { Log("paged lots: SKIP internal calls not registered"); return 0; }
  // born paged (docs/036): its own group so the script half and the harness ask for it apart from P1; registered with
  // Probe=1 whatever BornPaged says ("born mark" writes the skip list from an off run; BornCount is -1 while off)
  static const AtlasIcall kBornIcs[] = {
    { "Atlas.Native::BornCount", (const void*)IcBornCount }, { "Atlas.Native::BornId", (const void*)IcBornId },
    { "Atlas.Native::BornExpect", (const void*)IcBornExpect }, { "Atlas.Native::BornBegin", (const void*)IcBornBegin },
    { "Atlas.Native::BornDone", (const void*)IcBornDone }, { "Atlas.Native::BornGate", (const void*)IcBornGate },
    { "Atlas.Native::BornSave", (const void*)IcBornSave }, { "Atlas.Native::BornOpen", (const void*)IcBornOpen },
    { "Atlas.Native::BornMark", (const void*)IcBornMark }, { "Atlas.Native::BornQuit", (const void*)IcBornQuit } };
  AtlasIcallsAdd(kIcGroupBorn, "born", kBornIcs, (int)(sizeof kBornIcs / sizeof kBornIcs[0]));  // false: its line says why; P1 stays on
  // our own script stream reader (docs/035): group 9, registered with Probe=1 whatever OwnReader says (OwnReader(5) is 0
  // until loader A's install read the switches); the script half asks Has(kReader) before every call (ReaderGame.cs)
  static const AtlasIcall kReaderIcs[] = {
    { "Atlas.Native::OwnReader", (const void*)IcOwnReader }, { "Atlas.Native::LoadAState", (const void*)IcLoadAState },
    { "Atlas.Native::ScriptStream", (const void*)IcScriptStream }, { "Atlas.Native::ClassInited", (const void*)IcClassInited } };
  AtlasIcallsAdd(kIcGroupReader, "reader", kReaderIcs, (int)(sizeof kReaderIcs / sizeof kReaderIcs[0]));  // false: its line says why; P1 stays on
  // predictive streaming (docs/050): group 12, registered with Probe=1 whatever [Stream] Predict says (StreamCfg(0) is 0
  // until born's install read the switches); the script half asks Has(kStream) before every call (Predict.cs)
  static const AtlasIcall kStreamIcs[] = {
    { "Atlas.Native::StreamCfg", (const void*)IcStreamCfg }, { "Atlas.Native::StreamWarm", (const void*)IcStreamWarm },
    { "Atlas.Native::StreamCancel", (const void*)IcStreamCancel }, { "Atlas.Native::StreamCount", (const void*)IcStreamCount },
    { "Atlas.Native::StreamQuit", (const void*)IcStreamQuit }, { "Atlas.Native::StreamHeadroom", (const void*)IcStreamHeadroom } };
  AtlasIcallsAdd(kIcGroupStream, "stream", kStreamIcs, (int)(sizeof kStreamIcs / sizeof kStreamIcs[0]));  // false: its line says why; P1 stays on
  Log("paged lots: probe on (Probe=1, FarM=%d), %d internal calls registered, command file atlas-cmd.txt next to the asi", g_farM, (int)(sizeof kIcs / sizeof kIcs[0]));
  Log("paged lots: LotRect=%d (docs/058 G-666: distance to the lot rectangle)", g_lotRect);
  Log("paged lots: RouteAware=%d (docs/020 12: route-aware page-out, needs [Rings] CrossGate=1)", g_routeAware);
  Log("paged lots: TileLocal=%d (docs/022 8.8.29: page sidecar as tile id + tile origin)", g_tileLocal);
  wcscpy(g_laIni, ini);
  AtlasPatchRegister("loader-a", LoaderAInstall);
  AtlasPatchRegister("born", BornInstall);
  return 0;
}

// Runs before DllMain; the thread starts after the loader lock is released, so atlas.cpp has written its lines.
static struct Starter {
  Starter() {
    HMODULE self = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&Boot, &self)) return;
    const BYTE* me = (const BYTE*)self;
    g_self = (DWORD_PTR)me; g_selfSize = *(const DWORD*)(me + *(const LONG*)(me + 0x3C) + 0x50);
    DWORD n = GetModuleFileNameW(self, g_dir, MAX_PATH);
    while (n && g_dir[n - 1] != L'\\') n--;
    if (!n) return;
    g_dir[n] = 0;
    HANDLE t = AtlasIcBoot(Boot);
    if (t) CloseHandle(t);
  }
} g_starter;
