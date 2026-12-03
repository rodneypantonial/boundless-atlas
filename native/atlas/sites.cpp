// Editions, per-edition sites, shapes and feature gates (atlas_sites.h, docs/034, docs/059).
//
// Steam 1.67: AtlasAddr returns the address, AtlasShapeCmp is memcmp at it, no gate runs: the module behaves as before,
// with one new start line "atlas: edition Steam 1.67, sites 437/437 matched". EA app 1.69.47: the table of
// sites-ea169.h, shapes compared with their absolute operands and rel32 targets mapped by the same table, and every feature
// runs its gate before it installs. Any other exe: every feature stands down at its own link-stamp check, as before.
//
// Self-checks: rundll32 atlas.asi,AtlasSelfCheckSites (table and compare rules on synthetic images; no game image) and
// rundll32 atlas.asi,AtlasSelfCheckEa169 [path] (every feature gate against the decrypted EA image read from disk,
// default game-copy\ea\TS3-1.69.47.exe above the asi's folder chain; SKIP when the file is absent).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "atlas_mem.h"
#include "atlas_sites.h"
#include "sites-ea169.h"

void AtlasLogV(const char* fmt, va_list a);  // atlas.cpp
static void Log(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }

static const DWORD kSteamStamp = 0x52DEC247, kSteamSize = 0x00E5A000, kImgBase = 0x00400000;
static const DWORD kEaSize2 = 0x00EB7000;  // grown .ooa stub, same code (ts3native HostBuildOk)

static volatile LONG g_ed = -1;       // cached edition (-1 not read yet)
static int g_force = -1;              // self-checks: forced edition
static const BYTE* g_offImg;          // self-checks: an image laid out at its sections (base kImgBase)
static DWORD g_offSize;

static int EditionOf(DWORD stamp, DWORD size) {
  if (stamp == kSteamStamp && size == kSteamSize) return kAtlasEdSteam167;
  if (stamp == ATLAS_EA169_PE && (size == ATLAS_EA169_SIZE || size == kEaSize2)) return kAtlasEdEa169;
  return kAtlasEdNone;
}
static void HostHeader(DWORD* stamp, DWORD* size) {
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  *stamp = *(const DWORD*)(nt + 8); *size = *(const DWORD*)(nt + 0x50);
}
static volatile LONG g_synth;              // open AtlasSyntheticScope count, any thread
static __declspec(thread) int t_synth;     // open scopes on this thread
void AtlasSyntheticEnter() { t_synth++; InterlockedIncrement(&g_synth); }
void AtlasSyntheticLeave() { InterlockedDecrement(&g_synth); t_synth--; }
int AtlasEdition() {
  if (g_synth && t_synth) return kAtlasEdSteam167;
  if (g_force >= 0) return g_force;
  LONG e = g_ed;
  if (e < 0) { DWORD st, sz; HostHeader(&st, &sz); e = EditionOf(st, sz); InterlockedExchange(&g_ed, e); }
  return (int)e;
}
const char* AtlasEditionName() { const int e = AtlasEdition(); return e == kAtlasEdSteam167 ? "Steam 1.67" : e == kAtlasEdEa169 ? "EA 1.69" : "unknown"; }
DWORD AtlasImageSize() {
  if (AtlasEdition() != kAtlasEdEa169) return kSteamSize;
  if (g_offImg) return g_offSize;
  DWORD st, sz; HostHeader(&st, &sz); return sz;
}

// self-check only: a row stand-in with how 4, since the table has no inferred row since 2026-12-03 (docs/034 §8)
static AtlasSitePair g_testRow;
static const AtlasSitePair* Row(DWORD steam) {
  if (g_testRow.steam && g_testRow.steam == steam) return &g_testRow;
  int lo = 0, hi = kAtlasEa169Count - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    if (kAtlasEa169[mid].steam == steam) return &kAtlasEa169[mid];
    if (kAtlasEa169[mid].steam < steam) lo = mid + 1; else hi = mid - 1;
  }
  return NULL;
}
static DWORD EaOf(DWORD steam) { const AtlasSitePair* r = Row(steam); return r && r->how ? r->ea : 0; }
DWORD AtlasAddr(DWORD steam) { return AtlasEdition() == kAtlasEdEa169 ? EaOf(steam) : steam; }

// The live bytes [addr, addr + n), or NULL when not readable (offline: inside the image read from disk).
static const BYTE* Live(DWORD addr, size_t n) {
  if (g_offImg) return addr >= kImgBase && addr - kImgBase <= g_offSize && n <= g_offSize - (addr - kImgBase) ? g_offImg + (addr - kImgBase) : NULL;
  return AtlasReadable((DWORD_PTR)addr, n) ? (const BYTE*)(DWORD_PTR)addr : NULL;
}

static bool InSteam(DWORD a) { return a >= kImgBase && a < kImgBase + kSteamSize; }
static DWORD Rd32(const BYTE* p) { DWORD v; memcpy(&v, p, 4); return v; }

// EA compare: equal bytes, or a dword whose Steam value is a mapped address and whose live value is its EA address, or a
// rel32 after E8 / E9 / 0F 8x whose Steam target maps to the live target. Anything else differs.
static int RelocCmp(DWORD steamStart, DWORD eaStart, const BYTE* live, const BYTE* w, size_t n) {
  // a Steam address of the table left as it is in EA code names another place there: differs, even byte-equal
  for (size_t j = 0; j + 4 <= n; j++) { const DWORD sv = Rd32(w + j); if (InSteam(sv) && EaOf(sv) && EaOf(sv) != sv && Rd32(live + j) == sv) return 1; }
  for (size_t i = 0; i < n;) {
    if (live[i] == w[i]) { i++; continue; }
    bool ok = false;
    for (size_t j = i >= 3 ? i - 3 : 0; j <= i && j + 4 <= n && !ok; j++) {
      const DWORD sv = Rd32(w + j), lv = Rd32(live + j);
      if (InSteam(sv) && EaOf(sv) && EaOf(sv) == lv) ok = true;
      const bool rel = (j >= 1 && (w[j - 1] == 0xE8 || w[j - 1] == 0xE9)) || (j >= 2 && w[j - 2] == 0x0F && (w[j - 1] & 0xF0) == 0x80);
      if (!ok && rel) {
        const DWORD st = steamStart + (DWORD)j + 4 + sv, et = eaStart + (DWORD)j + 4 + lv;
        ok = InSteam(st) && EaOf(st) && EaOf(st) == et;
      }
      if (ok) i = j + 4;
    }
    // a shape that ends inside a call / jmp operand: its Steam bytes give no target, the opcode before it was compared
    for (size_t j = i >= 3 ? i - 3 : 1; !ok && j <= i; j++) if (j >= 1 && j + 4 > n && (w[j - 1] == 0xE8 || w[j - 1] == 0xE9)) ok = true, i = n;
    if (!ok) {
      if (g_offImg) {  // offline check: name the operand the table lacks (a row to add) or the first differing byte
        for (size_t j = i >= 3 ? i - 3 : 0; j <= i && j + 4 <= n; j++) {
          const DWORD sv = Rd32(w + j), st = steamStart + (DWORD)j + 4 + sv;
          if (InSteam(sv) && !EaOf(sv)) Log("ea169 offline: shape 0x%08lX +%u: absolute 0x%08lX has no row (live 0x%08lX)", steamStart, (unsigned)j, sv, Rd32(live + j));
          else if (j >= 1 && (w[j - 1] == 0xE8 || w[j - 1] == 0xE9) && InSteam(st) && !EaOf(st)) Log("ea169 offline: shape 0x%08lX +%u: rel32 target 0x%08lX has no row (live target 0x%08lX)", steamStart, (unsigned)j, st, eaStart + (DWORD)j + 4 + Rd32(live + j));
        }
        Log("ea169 offline: shape 0x%08lX first differing byte +%u (Steam %02X, live %02X)", steamStart, (unsigned)i, w[i], live[i]);
      }
      return 1;
    }
  }
  return 0;
}

int AtlasShapeCmp(DWORD steamSite, int off, const void* want, size_t n) {
  const bool ea = AtlasEdition() == kAtlasEdEa169;
  const DWORD site = ea ? EaOf(steamSite) : steamSite;
  if (!site) return 1;
  const BYTE* live = Live(site + off, n);
  if (!live) return 1;
  return ea ? RelocCmp(steamSite + off, site + off, live, (const BYTE*)want, n) : memcmp(live, want, n);
}

bool AtlasShapeLive(DWORD steamSite, int off, const void* want, size_t n, void* out) {
  if (AtlasShapeCmp(steamSite, off, want, n)) return false;
  const BYTE* live = Live(AtlasAddr(steamSite) + off, n);
  if (!live) return false;
  memcpy(out, live, n);
  return true;
}

// ---- gates ----
static DWORD g_covLo[512], g_covHi[512]; static int g_nCov;  // offline: every passing shape range of every gate

void AtlasGateBegin(AtlasGate* g, const char* feature, unsigned tagMask) {
  memset(g, 0, sizeof *g);
  g->feature = feature; g->mask = tagMask;
  for (int i = 0; i < kAtlasEa169Count; i++) {
    if (!(kAtlasEa169[i].mask & tagMask)) continue;
    g->sites++;
    if (AtlasAddr(kAtlasEa169[i].steam)) g->sitesOk++;
    else if (!g->first[0]) _snprintf(g->first, sizeof g->first - 1, "site 0x%08lX has no %s address", kAtlasEa169[i].steam, AtlasEditionName());
  }
}
static void Fail(AtlasGate* g, const char* fmt, ...) {
  if (g->first[0]) return;
  va_list a; va_start(a, fmt); _vsnprintf(g->first, sizeof g->first - 1, fmt, a); va_end(a);
}
void AtlasGateShape(AtlasGate* g, DWORD steamSite, int off, const void* want, size_t n, const char* what) {
  g->shapes++;
  if (!AtlasAddr(steamSite)) { Fail(g, "shape 0x%08lX (%s): site has no %s address", steamSite, what, AtlasEditionName()); return; }
  if (AtlasShapeCmp(steamSite, off, want, n)) { Fail(g, "shape 0x%08lX (%s) differs", steamSite + off, what); return; }
  g->shapesOk++;
  if (g->nOk < 128) { g->okLo[g->nOk] = steamSite + off; g->okHi[g->nOk] = steamSite + off + (DWORD)n; g->nOk++; }
  if (g_offImg && g_nCov < 512) { g_covLo[g_nCov] = steamSite + off; g_covHi[g_nCov] = steamSite + off + (DWORD)n; g_nCov++; }
}
static bool Covered(const DWORD* lo, const DWORD* hi, int n, DWORD a) { for (int i = 0; i < n; i++) if (a >= lo[i] && a < hi[i]) return true; return false; }
void AtlasGateSite(AtlasGate* g, DWORD steamSite, const char* what) {
  g->sites++;
  const AtlasSitePair* r = Row(steamSite);
  if (AtlasEdition() == kAtlasEdEa169 && (!r || !r->how)) { Fail(g, "site 0x%08lX (%s) has no %s address", steamSite, what, AtlasEditionName()); return; }
  if (AtlasEdition() == kAtlasEdEa169 && r->how == 4 && !Covered(g->okLo, g->okHi, g->nOk, steamSite)) {
    Fail(g, "site 0x%08lX (%s) is inferred and no passing shape covers it", steamSite, what); return;
  }
  g->sitesOk++;
}
bool AtlasGateEnd(AtlasGate* g) {
  const bool ok = !g->first[0];
  if (ok) Log("atlas: %s on %s: sites %d/%d, shapes %d/%d matched", g->feature, AtlasEditionName(), g->sitesOk, g->sites, g->shapesOk, g->shapes);
  else Log("atlas: %s stands down on %s: %s", g->feature, AtlasEditionName(), g->first);
  return ok;
}

// The start line (atlas.cpp DllMain): which edition, how many sites it has.
void AtlasEditionLine() {
  const int e = AtlasEdition();
  if (e == kAtlasEdNone) { DWORD st, sz; HostHeader(&st, &sz); Log("atlas: edition unknown (link stamp 0x%08lX, image size 0x%08lX), every feature stands down", st, sz); return; }
  int ok = 0; for (int i = 0; i < kAtlasEa169Count; i++) ok += AtlasAddr(kAtlasEa169[i].steam) != 0;
  Log("atlas: edition %s, sites %d/%d matched", AtlasEditionName(), ok, kAtlasEa169Count);
}

// ---- feature gates, for the offline check (each file defines its own; a missing one links to GateMissing) ----
extern "C" bool AtlasGateMissing() { return false; }
#define ATLAS_GATES(X) X(PhysicsRoot) X(SceneBox) X(ConfigProbe) X(Icalls) X(PagedLots) X(LoaderA) X(Born) X(W8192) X(Rings) \
  X(Rebase) X(RebaseP3) X(RebaseGrid) X(RebaseUh) X(RebaseGaps) X(RebaseStrip) X(RebaseWr) X(RebaseSea) X(Oop) X(PhysRebuild) X(Terrain) X(Paint) \
  X(Height) X(LongRoute) X(Houseboat)
#define ATLAS_GATE_DECL(n) extern "C" bool AtlasGate##n(); __pragma(comment(linker, "/alternatename:_AtlasGate" #n "=_AtlasGateMissing"))
ATLAS_GATES(ATLAS_GATE_DECL)
#define ATLAS_GATE_ROW(n) { #n, AtlasGate##n },
static const struct { const char* name; bool (*fn)(); } kGates[] = { ATLAS_GATES(ATLAS_GATE_ROW) };

// ---- self-checks ----
static int g_checks, g_fails;
static const char* g_head = "sites self-check";
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; Log("%s: FAIL %s", g_head, what); } }

#pragma comment(linker, "/EXPORT:AtlasSelfCheckSites=_AtlasSelfCheckSites@16")
extern "C" void CALLBACK AtlasSelfCheckSites(HWND, HINSTANCE, LPSTR, int) {
  g_checks = g_fails = 0; g_head = "sites self-check";
  bool sorted = true, how = true;
  for (int i = 0; i < kAtlasEa169Count; i++) {
    if (i && kAtlasEa169[i].steam <= kAtlasEa169[i - 1].steam) sorted = false;
    const unsigned char h = kAtlasEa169[i].how;
    if (!(h == 0 || h == 1 || h == 2 || h == 4) || !InSteam(kAtlasEa169[i].steam) || (h && !kAtlasEa169[i].ea) || !kAtlasEa169[i].mask) how = false;
  }
  Chk(sorted, "table sorted by the Steam address, no duplicates");
  Chk(how, "every row: how 0/1/2/4, Steam address in the image, EA address when matched, a feature tag");
  // Steam 1.67 and any other host: every address, in the table or not, is unchanged (the Steam constants as before)
  bool same = true;
  for (int ed = kAtlasEdNone; ed <= kAtlasEdSteam167; ed++) {
    g_force = ed;
    for (int i = 0; i < kAtlasEa169Count; i++) same &= AtlasAddr(kAtlasEa169[i].steam) == kAtlasEa169[i].steam;
    same &= AtlasAddr(0x00401234) == 0x00401234 && AtlasAddr(0x10001000) == 0x10001000 && AtlasImageSize() == kSteamSize;
  }
  Chk(same, "Steam / unknown host: AtlasAddr is the Steam address for every row and off the table, image size 0xE5A000");
  g_force = kAtlasEdEa169;
  bool ea = true;
  for (int i = 0; i < kAtlasEa169Count; i++) ea &= AtlasAddr(kAtlasEa169[i].steam) == (kAtlasEa169[i].how ? kAtlasEa169[i].ea : 0);
  Chk(ea, "EA: AtlasAddr is the table's EA address for every row");
  Chk(AtlasAddr(0x00401234) == 0 && AtlasAddr(kAtlasEa169[0].steam + 1) == 0, "EA: an address off the table has no EA site (0)");
  // compare rules on a synthetic EA image (only the pattern bytes are placed; the rest is zero)
  const DWORD fakeSize = ATLAS_EA169_SIZE;
  BYTE* img = (BYTE*)VirtualAlloc(NULL, fakeSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
  Chk(img != NULL, "fake image allocated");
  if (img) {
    g_offImg = img; g_offSize = fakeSize;
    const DWORD sSite = 0x0076B37F, eSite = EaOf(sSite), sClock = 0x011CDD48, eClock = EaOf(sClock);
    Chk(eSite && eClock, "rows for the test site and its operand");
    BYTE want[5] = { 0xB9 }; memcpy(want + 1, &sClock, 4);  // mov ecx, 0x11CDD48 (Steam bytes)
    BYTE* at = img + (eSite - kImgBase);
    at[0] = 0xB9; memcpy(at + 1, &eClock, 4);
    Chk(AtlasShapeCmp(sSite, 0, want, 5) == 0, "EA: an absolute operand that maps to the live dword matches");
    memcpy(at + 1, &sClock, 4);
    Chk(AtlasShapeCmp(sSite, 0, want, 5) != 0, "EA: the Steam operand left in place differs");
    DWORD other = eClock + 4; memcpy(at + 1, &other, 4);
    Chk(AtlasShapeCmp(sSite, 0, want, 5) != 0, "EA: another address differs");
    at[0] = 0xBA; memcpy(at + 1, &eClock, 4);
    Chk(AtlasShapeCmp(sSite, 0, want, 5) != 0, "EA: a changed opcode differs");
    // rel32: 0x6540E9 holds call 0x6735C0 at +5 (Steam e8 cd f4 01 00)
    const DWORD sCall = 0x006540E9, eCall = EaOf(sCall), sTgt = 0x006735C0, eTgt = EaOf(sTgt);
    const BYTE cw[10] = { 0x55, 0x57, 0x8D, 0x4E, 0x18, 0xE8, 0xCD, 0xF4, 0x01, 0x00 };
    Chk(sCall + 10 + *(const LONG*)(cw + 6) == sTgt, "test pattern calls 0x6735C0 on Steam");
    BYTE* c = img + (eCall - kImgBase); memcpy(c, cw, 10);
    const LONG rel = (LONG)(eTgt - (eCall + 10)); memcpy(c + 6, &rel, 4);
    Chk(AtlasShapeCmp(sCall, 0, cw, 10) == 0, "EA: a rel32 call whose Steam target maps to the live target matches");
    const LONG rel2 = rel + 0x10; memcpy(c + 6, &rel2, 4);
    Chk(AtlasShapeCmp(sCall, 0, cw, 10) != 0, "EA: a rel32 to another target differs");
    c[5] = 0x90; memcpy(c + 6, &rel, 4);
    Chk(AtlasShapeCmp(sCall, 0, cw, 10) != 0, "EA: a rel32 without its call opcode differs");
    memcpy(c, cw, 10); memcpy(c + 6, &rel, 4);
    Chk(AtlasShapeCmp(sCall, 2, cw + 2, 8) == 0 && AtlasShapeCmp(sCall, 6, cw + 6, 4) != 0, "EA: offset into a site; a rel32 without its opcode in the pattern differs");
    Chk(AtlasShapeCmp(0x00401234, 0, cw, 1) != 0, "EA: a site off the table never matches");
    // a shape that ends two bytes into a call operand (RN teardown entry 0xB7E960)
    const DWORD sRn = 0x00B7E960; const BYTE rw[8] = { 0x51, 0x56, 0x57, 0x8B, 0xF1, 0xE8, 0xC6, 0xF2 };
    BYTE* r = img + (EaOf(sRn) - kImgBase); memcpy(r, rw, 6); r[6] = 0xD6; r[7] = 0xF4;
    Chk(AtlasShapeCmp(sRn, 0, rw, 8) == 0, "EA: a trailing partial call operand is not compared");
    r[5] = 0xE9; Chk(AtlasShapeCmp(sRn, 0, rw, 8) != 0, "EA: its opcode still is");
    r[5] = 0xE8; r[4] = 0xF2; Chk(AtlasShapeCmp(sRn, 0, rw, 8) != 0, "EA: the bytes before it still are");
    // gates
    AtlasGate g;
    AtlasGateBegin(&g, "test", 0); AtlasGateShape(&g, sCall, 0, cw, 10, "call"); AtlasGateSite(&g, sTgt, "target");
    Chk(AtlasGateEnd(&g) && g.shapesOk == 1 && g.sitesOk == 1, "gate: a matching shape and a verified site pass");
    AtlasGateBegin(&g, "test", 0); AtlasGateShape(&g, sCall, 0, cw, 10, "call"); AtlasGateShape(&g, sSite, 0, want, 5, "clock");
    Chk(!AtlasGateEnd(&g) && strstr(g.first, "0x0076B37F") && strstr(g.first, "differs"), "gate: one differing shape stands the feature down and names it");
    AtlasGateBegin(&g, "test", 0); AtlasGateSite(&g, 0x00401234, "nowhere");
    Chk(!AtlasGateEnd(&g) && strstr(g.first, "no EA 1.69 address"), "gate: a site without an EA row stands down");
    const DWORD inf = 0x00ABD3DA;  // remote call result byte, made how 4 here (verified in the table)
    g_testRow = *Row(inf); g_testRow.how = 4;
    Chk(Row(inf) && Row(inf)->how == 4, "test row is inferred");
    AtlasGateBegin(&g, "test", 0); AtlasGateSite(&g, inf, "inferred");
    Chk(!AtlasGateEnd(&g) && strstr(g.first, "inferred"), "gate: an inferred site without a passing shape stands down");
    const BYTE iw[4] = { 0xC6, 0x46, 0x08, 0x01 }; memcpy(img + (EaOf(inf) - kImgBase), iw, 4);
    AtlasGateBegin(&g, "test", 0); AtlasGateShape(&g, inf, 0, iw, 4, "result byte"); AtlasGateSite(&g, inf, "inferred");
    Chk(AtlasGateEnd(&g), "gate: an inferred site inside a passing shape passes");
    g_testRow = AtlasSitePair();
    AtlasGateBegin(&g, "test", kAtlasTagRebase);
    Chk(AtlasGateEnd(&g) && g.sites == g.sitesOk && g.sites > 200, "gate: every rebase-tagged site resolves on EA");
    g_offImg = NULL; g_offSize = 0; g_nCov = 0;
    VirtualFree(img, 0, MEM_RELEASE);
  }
  g_force = kAtlasEdSteam167;
  BYTE buf[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }; const BYTE same8[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
  Chk(AtlasShapeCmp((DWORD)(DWORD_PTR)buf, 0, same8, 8) == 0 && AtlasShapeCmp((DWORD)(DWORD_PTR)buf, 2, same8 + 2, 6) == 0, "Steam: memcmp at the address");
  buf[5] = 0; Chk(AtlasShapeCmp((DWORD)(DWORD_PTR)buf, 0, same8, 8) != 0, "Steam: one byte off differs (no operand mapping)");
  Chk(AtlasShapeCmp(0x10, 0, same8, 4) != 0, "Steam: unreadable differs");
  g_force = -1;
  Log("sites self-check: %s (%d checks, %d failed)", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
}

// Reads a PE file into a buffer laid out at its section addresses (base 0x400000). NULL when absent or not a PE.
static BYTE* LoadImage(const char* path, DWORD* stamp, DWORD* size) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); const long len = ftell(f); fseek(f, 0, SEEK_SET);
  BYTE* file = len > 0x1000 ? (BYTE*)malloc((size_t)len) : NULL;
  const bool rd = file && fread(file, 1, (size_t)len, f) == (size_t)len;
  fclose(f);
  if (!rd) { free(file); return NULL; }
  BYTE* img = NULL;
  const LONG e = *(const LONG*)(file + 0x3C);
  if (e > 0 && e < len - 0x200 && !memcmp(file + e, "PE\0\0", 4)) {
    const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(file + e);
    *stamp = nt->FileHeader.TimeDateStamp; *size = nt->OptionalHeader.SizeOfImage;
    img = (BYTE*)VirtualAlloc(NULL, *size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (img) {
      memcpy(img, file, nt->OptionalHeader.SizeOfHeaders < (DWORD)len ? nt->OptionalHeader.SizeOfHeaders : (DWORD)len);
      const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
      for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        DWORD n = s[i].SizeOfRawData; if (s[i].Misc.VirtualSize && s[i].Misc.VirtualSize < n) n = s[i].Misc.VirtualSize;
        if (s[i].PointerToRawData < (DWORD)len && s[i].VirtualAddress < *size) {
          if (n > (DWORD)len - s[i].PointerToRawData) n = (DWORD)len - s[i].PointerToRawData;
          if (n > *size - s[i].VirtualAddress) n = *size - s[i].VirtualAddress;
          memcpy(img + s[i].VirtualAddress, file + s[i].PointerToRawData, n);
        }
      }
    }
  }
  free(file);
  return img;
}

// The self-checks a feature runs at install time, run again with the edition forced to EA 1.69: a case that feeds its own
// buffers through AtlasAddr / AtlasShapeCmp (not edition-mapped there) fails here as it does in an EA game (loader A
// "byte shape compare", 2026-11-27). Each must log no FAIL line.
const char* AtlasLogPath();  // atlas.cpp
extern "C" void CALLBACK AtlasSelfCheck(HWND, HINSTANCE, LPSTR, int);
extern "C" void CALLBACK AtlasLoaderASelfCheck(HWND, HINSTANCE, LPSTR, int);
extern "C" void CALLBACK AtlasBornSelfCheck(HWND, HINSTANCE, LPSTR, int);
extern "C" void CALLBACK AtlasReaderSelfCheck(HWND, HINSTANCE, LPSTR, int);
extern "C" void CALLBACK AtlasRebaseSelfCheck(HWND, HINSTANCE, LPSTR, int);
extern "C" void CALLBACK AtlasSelfCheck8192(HWND, HINSTANCE, LPSTR, int);
extern "C" void CALLBACK AtlasSelfCheckRings(HWND, HINSTANCE, LPSTR, int);
extern "C" void CALLBACK AtlasSelfCheckSceneBox(HWND, HINSTANCE, LPSTR, int);
static LONGLONG LogSize() {
  WIN32_FILE_ATTRIBUTE_DATA d;
  return AtlasLogPath()[0] && GetFileAttributesExA(AtlasLogPath(), GetFileExInfoStandard, &d) ? ((LONGLONG)d.nFileSizeHigh << 32) | d.nFileSizeLow : -1;
}
static int FailLinesSince(LONGLONG from, char* first, int cap) {  // lines after byte from holding "FAIL"; -1 log unreadable
  first[0] = 0;
  HANDLE f = CreateFileA(AtlasLogPath(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return -1;
  LARGE_INTEGER at; at.QuadPart = from; SetFilePointerEx(f, at, NULL, FILE_BEGIN);
  static char buf[1 << 20]; DWORD got = 0; ReadFile(f, buf, sizeof buf - 1, &got, NULL); CloseHandle(f); buf[got] = 0;
  int k = 0;
  for (char* p = buf; *p; ) {
    char* e = strchr(p, 0x0A); if (e) *e = 0;
    if (strstr(p, "FAIL") && !k++) { strncpy(first, p, cap - 1); first[cap - 1] = 0; }
    if (!e) break; p = e + 1;
  }
  return k;
}
static void RuntimeSelfChecksOnEa() {
  static const struct { const char* name; void (CALLBACK* fn)(HWND, HINSTANCE, LPSTR, int); } kRun[] = {
    { "p1", AtlasSelfCheck }, { "loader A", AtlasLoaderASelfCheck }, { "born", AtlasBornSelfCheck }, { "reader", AtlasReaderSelfCheck },
    { "rings", AtlasSelfCheckRings }, { "w8192", AtlasSelfCheck8192 }, { "scene box", AtlasSelfCheckSceneBox },
    { "rebase", AtlasRebaseSelfCheck } };  // last, as at install (rings before rebase): its fakes leave a rings save block set
  if (LogSize() < 0) { Log("ea169 offline check: runtime self-checks SKIP no atlas.log to read back"); return; }
  int ok = 0;
  for (const auto& r : kRun) {
    const LONGLONG at = LogSize();
    const int ga = g_checks, gf = g_fails; const char* gh = g_head;  // the self-checks of this file share Chk
    r.fn(NULL, NULL, (LPSTR)"", 0);
    g_checks = ga; g_fails = gf; g_head = gh;
    char first[200]; const int fails = FailLinesSince(at, first, sizeof first);
    char what[96]; _snprintf(what, sizeof what - 1, "runtime self-check %s passes with the edition EA 1.69", r.name); what[sizeof what - 1] = 0;
    Chk(fails == 0, what);
    if (fails) Log("ea169 offline check: %s on EA: %d FAIL lines, first: %s", r.name, fails, first);
    ok += fails == 0;
  }
  Log("ea169 offline check: runtime self-checks on EA %d/%d pass", ok, (int)(sizeof kRun / sizeof kRun[0]));
}

#pragma comment(linker, "/EXPORT:AtlasSelfCheckEa169=_AtlasSelfCheckEa169@16")
extern "C" void CALLBACK AtlasSelfCheckEa169(HWND, HINSTANCE, LPSTR cmd, int) {
  g_checks = g_fails = 0; g_nCov = 0; g_head = "ea169 offline check";
  char path[MAX_PATH] = "";
  if (cmd && *cmd) { strncpy(path, cmd, MAX_PATH - 1); for (char* p = path + strlen(path); p > path && (p[-1] == ' ' || p[-1] == '"'); ) *--p = 0; }
  if (path[0] == '"') memmove(path, path + 1, strlen(path));
  if (!path[0]) {  // the asi's folder and its parents: game-copy\ea\TS3-1.69.47.exe
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)AtlasSelfCheckEa169, &self);
    char dir[MAX_PATH]; GetModuleFileNameA(self, dir, MAX_PATH);
    for (char* p = strrchr(dir, '\\'); p; p = strrchr(dir, '\\')) {
      *p = 0; _snprintf(path, MAX_PATH - 1, "%s\\game-copy\\ea\\TS3-1.69.47.exe", dir);
      if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) break;
      path[0] = 0;
    }
  }
  DWORD stamp = 0, size = 0;
  BYTE* img = path[0] ? LoadImage(path, &stamp, &size) : NULL;
  if (!img) { Log("ea169 offline check: SKIP no EA 1.69 image (game-copy\\ea\\TS3-1.69.47.exe; pass a path)"); return; }
  Chk(EditionOf(stamp, size) == kAtlasEdEa169, "the image is EA 1.69.47 (link stamp 0x6707155C, image size 0xEB5000 / 0xEB7000)");
  // decrypted, not the on-disk DRM exe: an anchor of docs/034 §1 (IC_World_WaitForDetailedLots entry)
  static const BYTE kAnchor[7] = { 0x83, 0xEC, 0x20, 0x53, 0x55, 0x56, 0x57 };
  Chk(!memcmp(img + (0x790330 - kImgBase), kAnchor, 7), "the image is decrypted (anchor 0x790330)");
  g_offImg = img; g_offSize = size; g_force = kAtlasEdEa169;
  Log("ea169 offline check: image link stamp 0x%08lX, size 0x%08lX", stamp, size);
  AtlasEditionLine();
  int pass = 0;
  for (const auto& gt : kGates) {
    const bool missing = gt.fn == AtlasGateMissing;
    const bool ok = !missing && gt.fn();
    if (missing) Log("ea169 offline check: gate %s missing", gt.name);
    pass += ok;
    char what[96]; _snprintf(what, sizeof what - 1, "gate %s passes on the EA image", gt.name); what[sizeof what - 1] = 0;
    Chk(ok, what);
  }
  int cov = 0, inf = 0;
  for (int i = 0; i < kAtlasEa169Count; i++) if (kAtlasEa169[i].how == 4) { inf++; if (Covered(g_covLo, g_covHi, g_nCov, kAtlasEa169[i].steam)) cov++; else Log("ea169 offline check: inferred 0x%08lX not inside a passing shape", kAtlasEa169[i].steam); }
  Chk(cov == inf, "every inferred site sits inside a passing shape");
  Log("ea169 offline check: %d/%d gates pass, inferred sites covered %d/%d", pass, (int)(sizeof kGates / sizeof kGates[0]), cov, inf);
  g_offImg = NULL; g_offSize = 0;
  RuntimeSelfChecksOnEa();  // g_force still EA
  g_force = -1;
  VirtualFree(img, 0, MEM_RELEASE);
  Log("ea169 offline check: %s (%d checks, %d failed)", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
}
