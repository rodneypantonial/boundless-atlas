// 8192 m in-memory patches for TS3W.exe (docs/026; designs docs/008 B2 / B3, docs/010, docs/019 §2.2). Compiled into
// atlas.asi beside atlas.cpp, which calls World8192Install once at process start. Nothing on disk is edited.
//
// Switches, atlas.ini section [World8192], every one off by default, Steam 1.67 only (link stamp and image size; any
// other exe gets one SKIP line and nothing is written):
//   Routing=1     seven reader hooks for the lot portal's world-waypoint reference (portal +0x4C, chunk in 14 bits).
//                 Each hook replaces the one instruction that masks the chunk to 14 bits with a call to a stub that
//                 rebuilds the full chunk from the stored 14 bits and the portal's own world position (+0x50 / +0x54).
//                 Width and height come from the site's own routing graph (R2, R4-R7) or the routing world's (R1, R3).
//                 On a graph of 16,384 chunks or fewer (every EA world, everything up to 4096 m) the stub returns the
//                 vanilla 14 bits, so it is inert there. Writers, flag bits and the saved field are not touched. The
//                 stubs keep every register and the SSE / x87 state (fxsave around the C code).
//   PaintIndex=1  wide terrain paint tile index: format version 4 = the vanilla record (index high byte, low byte, flag
//                 byte) followed by two more index bytes (bits 16-23, then 24-31). Hooks: both readers' index build,
//                 the header check's upper bound (3 -> 4), the two savers' tag and the saver's flag-byte write. A map of
//                 65,536 tiles or fewer is read and written exactly as vanilla (version 3), and so is any map when the
//                 routing graph has 16,384 chunks or fewer or the destination is a player save. A short read of the two
//                 extra bytes takes the reader's own read-fail exit.
//   PhysicsRoot=1 lives in atlas.cpp (the data write at 0xFEFBCC, 8192 m).
//
// Every site: expected bytes (with the bytes before the site) compared first, written under VirtualProtect, read back,
// one log line "installed" or "skipped (reason)". A switch is all-or-nothing: one site that differs leaves the whole
// switch uninstalled, and a failed write rolls back the sites written before it; except routing site R7, which sims3-modernization's [EaCrashFixes] PortalFlagRefs owns when it
// is on (its 11-byte jump at 0x82A1CF covers R7); Atlas then leaves R7 alone.
//
// Household Sims: no exemption needed. Both patches make the game read the value the world file means (the true
// chunk, the true tile); on worlds up to 4096 m both return the vanilla value by construction. No Sim behaviour, cap,
// skip or throttle is added.
//
// Self-check (no game needed): rundll32 atlas.asi,AtlasSelfCheck8192, and at start before any site is written. It
// runs the rebuild formula over every chunk of a 256 x 256 graph, the paint index and tag math, the patch writer on a
// buffer with a rollback, and every stub through a register harness (general registers, xmm0-7, x87 stack, control
// word, MXCSR) with stand-ins for the game's globals, graphs, stream calls and read-fail exits.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "atlas_mem.h"
#include "atlas_sites.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>

void AtlasLogV(const char* fmt, va_list a);  // atlas.cpp
// Site-set version of the W8192 patches (R1-R7, paint index v4): read back on the atlas start line.
extern const int g_verW8192 = 1;
static bool g_quiet;  // the self-check's own install test: its FAILED / rolled back lines are not the game's
static void Log(const char* fmt, ...) { if (g_quiet) return; va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }

static bool Readable(DWORD_PTR addr, SIZE_T n);

// ---- routing: rebuild on read (docs/010 §2.1) ----

// how: 0 = graph fits 14 bits or nothing to rebuild (vanilla value), 1 = rebuilt, 2 = fallback to the vanilla value.
static DWORD FullChunk(DWORD field, float x, float z, float ox, float oz, DWORD w, DWORD h, int* how) {
  const DWORD stored = field & 0x3FFF;
  const unsigned __int64 n = (unsigned __int64)w * h;
  *how = 0;
  if (n <= 16384) return stored;
  if (x == 0 && z == 0) { if (field & 0xFFFFFF) *how = 2; return stored; }  // position never set
  *how = 2;
  if (n > 65536) return stored;  // past 8192 m every other form of the reference is 16-bit: not ours to fix here
  const double col = floor(((double)x - ox) / 32.0), row = floor(((double)z - oz) / 32.0);
  if (!(col >= 0 && col < w && row >= 0 && row < h)) return stored;  // also a NaN
  const long p = (long)row * (long)w + (long)col;                    // row x width + column, as the search (0x654B26)
  const long full = p + ((((long)stored - p + 8192) & 16383) - 8192);
  if (full < 0 || (unsigned __int64)full >= n) return stored;
  *how = 1;
  return (DWORD)full;
}

// The routing world (getter 0x8292D0 -> 0x836200 reads this pointer) and the world manager (origin x / z at +0xB4 /
// +0xB8). Pointers to the pointers so that the self-check can stand in for them. A routing graph is { width, height,
// chunk table, base } in chunks: the routing world holds one at +0x54 (R7 reads its table at +0x5C), and the readers
// at R2 and R4-R6 hold a pointer to theirs (table at +8, as the search at 0x654B0E reads it with width at +0).
static BYTE** g_ppRouteWorld = (BYTE**)(DWORD_PTR)0x011D9128;
static BYTE** g_ppWorldMgr = (BYTE**)(DWORD_PTR)0x011ECBC4;
static volatile LONG g_rtRebuilt, g_rtHigh, g_rtFallback, g_rtW, g_rtH;

// graph = the site's own routing graph, or NULL for the routing world's (R1, R3, and when the site's pointer is NULL).
static DWORD __stdcall RouteFull(const BYTE* portal, const BYTE* graph) {
  const DWORD field = *(const DWORD*)(portal + 0x4C);
  if (!graph) { const BYTE* rw = *g_ppRouteWorld; if (!rw) return field & 0x3FFF; graph = rw + 0x54; }
  const DWORD w = *(const DWORD*)graph, h = *(const DWORD*)(graph + 4);
  if ((unsigned __int64)w * h <= 16384) return field & 0x3FFF;  // the common case: no counter, no float work
  const BYTE* wm = *g_ppWorldMgr;
  int how = 2; DWORD full = field & 0x3FFF;
  const float x = *(const float*)(portal + 0x50), z = *(const float*)(portal + 0x54);
  if (wm) full = FullChunk(field, x, z, *(const float*)(wm + 0xB4), *(const float*)(wm + 0xB8), w, h, &how);
  g_rtW = (LONG)w; g_rtH = (LONG)h;
  if (how == 1) { InterlockedIncrement(&g_rtRebuilt); if (full > 16383) InterlockedIncrement(&g_rtHigh); }
  else if (how == 2 && InterlockedIncrement(&g_rtFallback) <= 8)
    Log("w8192 routing: fallback to the stored 14 bits: portal reference 0x%08lX at (%g, %g), graph %lu x %lu chunks%s",
        field, x, z, w, h, wm ? "" : ", no world manager");
  return full;
}

// RouteFull(portal, graph) with the caller's SSE and x87 state kept: the readers hold live xmm values across the site
// (R2: xmm0 from 0x654E32 is compared at 0x654F98) and the function of R4-R6 mixes x87 and SSE. fxsave into a 16-byte
// aligned 512-byte slot on this thread's stack, an empty x87 stack and the default MXCSR for the C code, fxrstor after.
// eax = result; ebx, esi, edi, ebp kept by the C code; ecx, edx are the stubs' (pushad). stdcall, ret 8.
static __declspec(naked) void RouteSafe() { __asm {
  push ebp
  mov ebp, esp
  sub esp, 528
  and esp, 0FFFFFFF0h
  fxsave [esp]
  fninit
  push 1F80h
  ldmxcsr [esp]
  add esp, 4
  push dword ptr [ebp + 12]
  push dword ptr [ebp + 8]
  call RouteFull
  fxrstor [esp]
  mov esp, ebp
  pop ebp
  ret 8 } }

// One stub per reader. pushad keeps every register; the result goes into the saved copy of the register the replaced
// instruction masked (pushad layout: +20 edx, +24 ecx), 16 bits where the instruction was 16-bit. In a stub, the
// site's esp is esp + 0x24 (pushad, return address).
static __declspec(naked) void StubR1() { __asm {  // 0x63DC60 and cx: portal = list [ebx], index ebp; graph: the routing world's
  pushad
  push 0
  mov eax, [ebx]
  push dword ptr [eax + ebp * 4]
  call RouteSafe
  mov word ptr [esp + 24], ax
  popad
  ret } }
static __declspec(naked) void StubR2() { __asm {  // 0x654E83 and ecx: portal = edi; graph = edx ([[esp+0x20]+0x10], loaded at 0x654E78)
  pushad
  push edx
  push edi
  call RouteSafe
  mov [esp + 24], eax
  popad
  ret } }
static __declspec(naked) void StubR3() { __asm {  // 0x655514 and cx: portal = ebx; graph: the routing world's
  pushad
  push 0
  push ebx
  call RouteSafe
  mov word ptr [esp + 24], ax
  popad
  ret } }
static __declspec(naked) void StubR4() { __asm {  // 0x65C47C and cx: portal = [esi]; graph = edi - 0x14 (edi = [[esp+0x20]+0x10] + 0x14 at 0x65C46B)
  pushad
  lea eax, [edi - 14h]
  push eax
  mov eax, [esi]
  push eax
  call RouteSafe
  mov word ptr [esp + 24], ax
  popad
  ret } }
static __declspec(naked) void StubR5() { __asm {  // 0x65C786 and cx: portal = [edi]; graph = edx ([[esp+0x20]+0x10], loaded at 0x65C77F)
  pushad
  push edx
  mov eax, [edi]
  push eax
  call RouteSafe
  mov word ptr [esp + 24], ax
  popad
  ret } }
static __declspec(naked) void StubR6() { __asm {  // 0x65CA9B and dx: portal = eax; graph = [[site esp+0x28]+0x10] (two cdecl arguments of 0x6564D0 still pushed)
  pushad
  mov ecx, [esp + 24h + 28h]
  push dword ptr [ecx + 10h]
  push eax
  call RouteSafe
  mov word ptr [esp + 20], ax
  popad
  ret } }
static __declspec(naked) void StubR7() { __asm {  // 0x82A1D4 and edx: portal = [edi]; graph = esi + 0x54 (the routing world R7 reads its table from)
  pushad
  lea eax, [esi + 54h]
  push eax
  mov eax, [edi]
  push eax
  call RouteSafe
  mov [esp + 20], eax
  popad
  ret } }

// ---- paint: wide tile index, format version 4 ----

static bool TagWide(DWORD tag) { return (tag >> 16) == 0xA5FF && ((tag >> 8) & 0xFF) == 4; }  // lowest byte ignored, as EA's check
static DWORD PaintIdx(BYTE hi, BYTE lo, BYTE e0, BYTE e1) { return (DWORD)e1 << 24 | (DWORD)e0 << 16 | (DWORD)hi << 8 | lo; }
static DWORD SaveTagFor(DWORD tiles) { return tiles > 65536 ? 0xA5FF0400 : 0xA5FF0300; }

// EA's stream calls, through pointers so that the self-check can stand in for them.
typedef void (__fastcall* ReadByteFn)(void* ctx, void* unused, BYTE* dst);  // 0x5FE380: thiscall(ctx), 1 argument, ret 4
typedef DWORD (__cdecl* WriteByteFn)(void* stream, DWORD value);            // 0x4DDA90: cdecl, writes the low byte, 1 = ok
static ReadByteFn g_readByte = (ReadByteFn)(DWORD_PTR)0x005FE380;
static WriteByteFn g_writeByte = (WriteByteFn)(DWORD_PTR)0x004DDA90;
static volatile LONG g_ptNarrowRead;  // tiles read under a version-3 tag: the reader ran, the map was not wide (docs/052 §5)
static volatile LONG g_ptWideRead, g_ptReadFail, g_ptMaxIdx, g_ptWideWritten, g_ptTagV3, g_ptTagV4, g_ptTagSmallGraph, g_ptTagPlayerSave;
static __declspec(thread) DWORD t_saveWide;  // set by the saver's tag, read by its per-tile writes on the same thread

// frame = the reader's stack at the site: index bytes at +0x12 / +0x13, the stream context at ctxOff (its "all reads
// ok" byte at +0x14), the file tag at tagOff. Returns the tile index. When the two extra bytes cannot be read the
// context's ok byte is 0 and the stub takes the reader's own read-fail exit, as EA's check right before the site does.
static DWORD __stdcall PaintRead(BYTE* frame, DWORD ctxOff, DWORD tagOff) {
  if (!TagWide(*(const DWORD*)(frame + tagOff))) { InterlockedIncrement(&g_ptNarrowRead); return PaintIdx(frame[0x12], frame[0x13], 0, 0); }
  BYTE e[2] = { 0, 0 }; BYTE* ctx = frame + ctxOff;
  g_readByte(ctx, NULL, &e[0]); g_readByte(ctx, NULL, &e[1]);
  if (!ctx[0x14]) { InterlockedIncrement(&g_ptReadFail); return 0; }
  const DWORD idx = PaintIdx(frame[0x12], frame[0x13], e[0], e[1]);
  InterlockedIncrement(&g_ptWideRead);
  if ((LONG)idx > g_ptMaxIdx) g_ptMaxIdx = (LONG)idx;  // a diagnostic, a lost race only shows a smaller number
  return idx;
}
// EA's read-fail exits (both reached from the "je" right before the site, at the site's stack depth: they free the
// buffer and return false). Pointers so that the self-check can stand in for them.
static DWORD_PTR g_paintFail1 = 0x00C23C75, g_paintFail2 = 0x00C23FD1;
static __declspec(naked) void PaintStub1() { __asm {  // 0xC23BD4 in loader 0xC238E0: tag +0x2C, context +0x44 (ok byte +0x58)
  lea eax, [esp + 4]
  push 0x2C
  push 0x44
  push eax
  call PaintRead
  cmp byte ptr [esp + 4 + 0x58], 0
  je fail
  ret
fail:
  add esp, 4
  jmp dword ptr [g_paintFail1] } }
static __declspec(naked) void PaintStub2() { __asm {  // 0xC23F4A in reader 0xC23CB0: tag +0x20, context +0x40 (ok byte +0x54)
  lea eax, [esp + 4]
  push 0x20
  push 0x40
  push eax
  call PaintRead
  cmp byte ptr [esp + 4 + 0x54], 0
  je fail
  ret
fail:
  add esp, 4
  jmp dword ptr [g_paintFail2] } }

// Where the save goes. The savers run only under 0xC6B090 (one caller, 0xC6CDD8 in 0xC6CC40), which first stores the
// package name at world manager +0xF0 (0xC6B0D1): the world file of LoadSaveManager.SaveWorld, which the game calls
// only in edit-in-game from CAW (docs/026 §3.3). A player save (.sims3 folder, .nhd) never reaches it from EA code; if
// it ever does (a script mod calling SaveWorld), the map is written as version 3 so the save stays vanilla-readable.
static bool PlayerSaveName(const wchar_t* p) {
  if (!p) return true;  // unknown destination counts as a player save
  size_t n = 0;
  for (; n < 1024; n++) { if (!Readable((DWORD_PTR)(p + n), sizeof *p)) return true; if (!p[n]) break; }
  if (n == 1024) return true;
  for (size_t i = 0; i + 6 <= n; i++) if (!_wcsnicmp(p + i, L".sims3", 6)) return true;
  return n >= 4 && !_wcsicmp(p + n - 4, L".nhd");
}
// shortcut: a 4096 m or smaller routing graph also forces version 3 (review rule), even with a paint map past 65,536
// tiles; no such world exists, upgrade only if one is built.
static bool g_caw;  // CAW's engine (World8192InstallCaw): it saves world files only, and has no routing world at these addresses
static DWORD __stdcall SaveTag(DWORD tiles) {
  DWORD tag = SaveTagFor(tiles);
  if (tag == 0xA5FF0400 && !g_caw) {
    const BYTE* rw = *g_ppRouteWorld; const BYTE* wm = *g_ppWorldMgr;
    const unsigned __int64 chunks = rw ? (unsigned __int64)*(const DWORD*)(rw + 0x54) * *(const DWORD*)(rw + 0x58) : 0;
    if (chunks <= 16384) { tag = 0xA5FF0300; InterlockedIncrement(&g_ptTagSmallGraph); }
    else if (!wm || PlayerSaveName(*(const wchar_t* const*)(wm + 0xF0))) { tag = 0xA5FF0300; InterlockedIncrement(&g_ptTagPlayerSave); }
  }
  t_saveWide = tag == 0xA5FF0400;
  InterlockedIncrement(t_saveWide ? &g_ptTagV4 : &g_ptTagV3);
  return tag;
}
// Replaces "push <version 3 tag>": the call's return address slot becomes the pushed tag. Every register is kept.
static __declspec(naked) void TagStub1() { __asm {  // 0xC22A9B in saver 0xC22A70: map = edi
  sub esp, 4
  push eax
  mov eax, [esp + 8]
  mov [esp + 4], eax
  push ecx
  push edx
  push dword ptr [edi + 0x18]
  call SaveTag
  pop edx
  pop ecx
  mov [esp + 8], eax
  pop eax
  ret } }
static __declspec(naked) void TagStub2() { __asm {  // 0xC22C54 in saver 0xC22C30: map = esi
  sub esp, 4
  push eax
  mov eax, [esp + 8]
  mov [esp + 4], eax
  push ecx
  push edx
  push dword ptr [esi + 0x18]
  call SaveTag
  pop edx
  pop ecx
  mov [esp + 8], eax
  pop eax
  ret } }

static DWORD __stdcall SaveExt(void* stream, DWORD index, DWORD ok) {
  if (!t_saveWide) return ok;
  const DWORD a = g_writeByte(stream, (index >> 16) & 0xFF), b = g_writeByte(stream, index >> 24);
  InterlockedIncrement(&g_ptWideWritten);
  return ok && a && b;
}
// Takes the place of the per-layer writer's two calls that write the flag byte (0xC228DC, 0xC22905; same cdecl
// arguments): writes the flag byte as before, then the two extra index bytes of a wide map. esi = the tile index.
static __declspec(naked) void SaveFlagWrap() { __asm {
  push dword ptr [esp + 8]
  push dword ptr [esp + 8]
  call dword ptr [g_writeByte]
  add esp, 8
  push eax
  push esi
  push dword ptr [esp + 0xC]
  call SaveExt
  ret } }

// ---- sites ----

struct Site {
  const char* name; DWORD addr; BYTE pre, len;  // want = `pre` bytes before the site, then the `len` bytes replaced
  BYTE want[32]; void* stub; BYTE put[16]; bool raw;  // raw: write `put` as given; else call stub, padded with no-ops
};
static Site g_route[7] = {
  { "R1", 0x0063DC60, 3, 5, { 0xC1, 0xEA, 0x0E, 0x66, 0x81, 0xE1, 0xFF, 0x3F }, StubR1 },
  { "R2", 0x00654E83, 2, 6, { 0x8B, 0xC8, 0x81, 0xE1, 0xFF, 0x3F, 0x00, 0x00 }, StubR2 },
  { "R3", 0x00655514, 3, 5, { 0x01, 0x00, 0x00, 0x66, 0x81, 0xE1, 0xFF, 0x3F }, StubR3 },
  { "R4", 0x0065C47C, 3, 5, { 0xC1, 0xE8, 0x0E, 0x66, 0x81, 0xE1, 0xFF, 0x3F }, StubR4 },
  { "R5", 0x0065C786, 3, 5, { 0x8B, 0x52, 0x10, 0x66, 0x81, 0xE1, 0xFF, 0x3F }, StubR5 },
  { "R6", 0x0065CA9B, 3, 5, { 0x8B, 0x4D, 0x1C, 0x66, 0x81, 0xE2, 0xFF, 0x3F }, StubR6 },
  { "R7", 0x0082A1D4, 2, 6, { 0x8B, 0xD1, 0x81, 0xE2, 0xFF, 0x3F, 0x00, 0x00 }, StubR7 },
};
// The paint readers' site is checked with EA's ok-byte test and read-fail jump before it (cmp byte [esp+ok], 0; je exit),
// so the stub's ok-byte offset and exit address are the ones in the file.
#define IDX15 0x0F, 0xB6, 0x44, 0x24, 0x12, 0x0F, 0xB6, 0x4C, 0x24, 0x13, 0xC1, 0xE0, 0x08, 0x03, 0xC1
static Site g_paint[7] = {
  { "reader 1 index", 0x00C23BD4, 11, 15, { 0x80, 0x7C, 0x24, 0x58, 0x00, 0x0F, 0x84, 0xA1, 0x00, 0x00, 0x00, IDX15 }, PaintStub1 },  // je 0xC23C75
  { "reader 2 index", 0x00C23F4A, 11, 15, { 0x80, 0x7C, 0x24, 0x54, 0x00, 0x0F, 0x84, 0x87, 0x00, 0x00, 0x00, IDX15 }, PaintStub2 },  // je 0xC23FD1
  { "header bound", 0x00C21A85, 0, 6, { 0x81, 0xFE, 0x00, 0x03, 0xFF, 0xA5 }, NULL, { 0x81, 0xFE, 0x00, 0x04, 0xFF, 0xA5 }, true },
  { "saver 1 tag", 0x00C22A9B, 1, 5, { 0x52, 0x68, 0x00, 0x03, 0xFF, 0xA5 }, TagStub1 },
  { "saver 2 tag", 0x00C22C54, 1, 5, { 0x50, 0x68, 0x00, 0x03, 0xFF, 0xA5 }, TagStub2 },
  { "saver flag write 1", 0x00C228DC, 3, 5, { 0x6A, 0x01, 0x50, 0xE8 }, SaveFlagWrap },  // push 1; push eax; call (target filled in below)
  { "saver flag write 2", 0x00C22905, 3, 5, { 0x6A, 0x00, 0x50, 0xE8 }, SaveFlagWrap },
};

static void Rel32(BYTE* at, DWORD from, DWORD_PTR target) { const DWORD rel = (DWORD)target - (from + 5); memcpy(at, &rel, 4); }
static void Prepare(Site* s, DWORD writeBase) {  // writeBase = where byte 0 of the site lives (the site itself, or a test buffer)
  if (s->raw) return;
  memset(s->put, 0x90, sizeof s->put);
  s->put[0] = 0xE8; Rel32(s->put + 1, writeBase, (DWORD_PTR)s->stub);
}
static bool Readable(DWORD_PTR addr, SIZE_T n) { return AtlasReadable((DWORD_PTR)addr, n); }  // atlas_mem.h: every region the range spans
// at = the site's first byte. NULL = written and read back; else the reason.
static const char* Match(const Site* s, const BYTE* at) {
  if (!Readable((DWORD_PTR)at - s->pre, (SIZE_T)s->pre + s->len)) return "address not mapped";
  return memcmp(at - s->pre, s->want, (size_t)s->pre + s->len) ? "bytes differ" : NULL;
}
static BYTE* g_putFailAt;  // self-check only: a write here fails, to test the rollback
static const char* Put(BYTE* at, const BYTE* bytes, SIZE_T n) {
  DWORD old = 0;
  if (at == g_putFailAt) return "test failure";
  if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return "VirtualProtect failed";
  memcpy(at, bytes, n);
  VirtualProtect(at, n, old, &old);
  FlushInstructionCache(GetCurrentProcess(), at, n);
  return memcmp(at, bytes, n) ? "read-back differs" : NULL;
}
static const char* Write(const Site* s, BYTE* at) { return Put(at, s->put, s->len); }
static const char* Restore(const Site* s, BYTE* at) { return Put(at, s->want + s->pre, s->len); }  // the matched original bytes
static void Hex(const BYTE* p, int n, char* out) { for (int i = 0; i < n; i++) out += sprintf(out, "%02X ", p[i]); if (n) out[-1] = 0; else *out = 0; }

// All-or-nothing: every site that is not stood down must match before the first one is written.
static int InstallGroup(const char* group, Site* s, int n, const char* const* standDown) {
  int bad = 0, done = 0, want = 0; bool differs[8] = { false };
  for (int i = 0; i < n && i < 8; i++) {
    if (standDown && standDown[i]) continue;
    want++; Prepare(&s[i], s[i].addr);
    const char* why = Match(&s[i], (const BYTE*)(DWORD_PTR)s[i].addr);
    if (!why) continue;
    char found[80] = "";
    if (Readable(s[i].addr, s[i].len)) Hex((const BYTE*)(DWORD_PTR)s[i].addr, s[i].len, found);
    Log("w8192 %s %s 0x%08lX: skipped (%s; found %s)", group, s[i].name, s[i].addr, why, found);
    differs[i] = true; bad++;
  }
  for (int i = 0; i < n && i < 8; i++) {
    if (standDown && standDown[i]) { Log("w8192 %s %s 0x%08lX: skipped (%s)", group, s[i].name, s[i].addr, standDown[i]); continue; }
    if (bad) { if (!differs[i]) Log("w8192 %s %s 0x%08lX: skipped (another %s site differs, the switch is all-or-nothing)", group, s[i].name, s[i].addr, group); continue; }
    const char* why = Write(&s[i], (BYTE*)(DWORD_PTR)s[i].addr);
    if (!why) { done++; Log("w8192 %s %s 0x%08lX: installed (%d bytes, expected bytes matched, read back ok)", group, s[i].name, s[i].addr, s[i].len); continue; }
    Log("w8192 %s %s 0x%08lX: FAILED (%s)", group, s[i].name, s[i].addr, why);
    // all-or-nothing after the match phase too: the failed site and every site written before it get their bytes back
    for (int k = i; k >= 0; k--) {
      if (standDown && standDown[k]) continue;
      BYTE* at = (BYTE*)(DWORD_PTR)s[k].addr;
      if (k == i && !memcmp(at, s[k].want + s[k].pre, s[k].len)) { Log("w8192 %s %s 0x%08lX: not written, original bytes in place", group, s[k].name, s[k].addr); continue; }
      const char* r = Restore(&s[k], at);
      Log("w8192 %s %s 0x%08lX: %s", group, s[k].name, s[k].addr, r ? "rollback FAILED" : "rolled back (original bytes, read back ok)");
      if (r) { Log("w8192 %s: rollback FAILED at %s (%s), the switch is PARTIAL", group, s[k].name, r); return 1; }  // hooks may be live: keep the counters
      if (k < i) done--;
    }
    Log("w8192 %s: 0 of %d sites installed (not installed, rolled back after a failed write)", group, n);
    return 0;
  }
  Log("w8192 %s: %d of %d sites installed%s", group, done, n, done == want && done ? "" : done ? " (PARTIAL)" : " (not installed)");
  return done;
}

// ---- self-check ----

static int g_checks, g_fails;
static const char* g_firstFail;  // the first failed check of the last self-check: named on the stand-down line
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; if (!g_firstFail) g_firstFail = what; Log("w8192 self-check: FAIL %s", what); } }

// Register harness: loads eax, ecx, edx, ebx, ebp, esi, edi from s_in, calls s_fn, stores the same seven to s_out. Around
// the call: xmm0-7 from s_xin, three x87 values from s_fin, a game-like x87 control word (24-bit precision, as D3D9
// sets it) and MXCSR (round down), all read back after the call; s_site28 at [site esp + 0x28] (R6's frame slot).
static DWORD s_in[7], s_out[7], s_tag, s_site28; static void* s_fn;
static __declspec(align(16)) BYTE s_xin[128], s_xout[128];
static double s_fin[3], s_fout[3]; static WORD s_fcwIn = 0x007F, s_fcwOut, s_fcwSave, s_fswIn, s_fswOut; static DWORD s_mxIn = 0x3F80, s_mxOut, s_mxSave;
enum { EAX, ECX, EDX, EBX, EBP, ESI, EDI };
static __declspec(naked) void Harness() { __asm {
  pushad
  fnstcw word ptr [s_fcwSave]
  stmxcsr dword ptr [s_mxSave]
  fldcw word ptr [s_fcwIn]
  ldmxcsr dword ptr [s_mxIn]
  movups xmm0, xmmword ptr [s_xin]
  movups xmm1, xmmword ptr [s_xin + 16]
  movups xmm2, xmmword ptr [s_xin + 32]
  movups xmm3, xmmword ptr [s_xin + 48]
  movups xmm4, xmmword ptr [s_xin + 64]
  movups xmm5, xmmword ptr [s_xin + 80]
  movups xmm6, xmmword ptr [s_xin + 96]
  movups xmm7, xmmword ptr [s_xin + 112]
  fld qword ptr [s_fin]
  fld qword ptr [s_fin + 8]
  fld qword ptr [s_fin + 16]
  fnstsw word ptr [s_fswIn]
  sub esp, 40h
  mov eax, dword ptr [s_site28]
  mov [esp + 28h], eax
  mov eax, dword ptr [s_in]
  mov ecx, dword ptr [s_in + 4]
  mov edx, dword ptr [s_in + 8]
  mov ebx, dword ptr [s_in + 12]
  mov ebp, dword ptr [s_in + 16]
  mov esi, dword ptr [s_in + 20]
  mov edi, dword ptr [s_in + 24]
  call dword ptr [s_fn]
  mov dword ptr [s_out], eax
  mov dword ptr [s_out + 4], ecx
  mov dword ptr [s_out + 8], edx
  mov dword ptr [s_out + 12], ebx
  mov dword ptr [s_out + 16], ebp
  mov dword ptr [s_out + 20], esi
  mov dword ptr [s_out + 24], edi
  add esp, 40h
  fnstsw word ptr [s_fswOut]
  fstp qword ptr [s_fout + 16]
  fstp qword ptr [s_fout + 8]
  fstp qword ptr [s_fout]
  movups xmmword ptr [s_xout], xmm0
  movups xmmword ptr [s_xout + 16], xmm1
  movups xmmword ptr [s_xout + 32], xmm2
  movups xmmword ptr [s_xout + 48], xmm3
  movups xmmword ptr [s_xout + 64], xmm4
  movups xmmword ptr [s_xout + 80], xmm5
  movups xmmword ptr [s_xout + 96], xmm6
  movups xmmword ptr [s_xout + 112], xmm7
  fnstcw word ptr [s_fcwOut]
  stmxcsr dword ptr [s_mxOut]
  fldcw word ptr [s_fcwSave]
  ldmxcsr dword ptr [s_mxSave]
  popad
  ret } }
static bool FpKept() {  // xmm0-7, the three x87 values, the x87 status (stack top), control word and MXCSR came back as they went in
  return !memcmp(s_xin, s_xout, sizeof s_xin) && !memcmp(s_fin, s_fout, sizeof s_fin) && s_fswIn == s_fswOut && s_fcwOut == s_fcwIn && s_mxOut == s_mxIn;
}
static __declspec(naked) void Clobber() { __asm {  // control for FpKept: what an unguarded C call may do
  xorps xmm2, xmm2
  fld1
  fstp st(1)
  ret } }
static bool Kept(unsigned changedMask) {  // every register not in the mask came back as it went in
  for (int i = 0; i < 7; i++) if (!(changedMask >> i & 1) && s_in[i] != s_out[i]) return false;
  return true;
}
static void Seed() {
  for (int i = 0; i < 7; i++) s_in[i] = 0x11110000u * (DWORD)(i + 1) + 0xA5A5;
  for (int i = 0; i < 128; i++) s_xin[i] = (BYTE)(0x3B + i * 7);
  s_fin[0] = 1.25; s_fin[1] = -3.0e300; s_fin[2] = 1.0 / 3.0; s_site28 = 0;
}

static __declspec(naked) void TagThunk1() { __asm {
  call TagStub1
  pop dword ptr [s_tag]
  ret } }
static __declspec(naked) void TagThunk2() { __asm {
  call TagStub2
  pop dword ptr [s_tag]
  ret } }
static __declspec(naked) void FlagThunk() { __asm {  // the caller's side of the flag-byte write: push value, push stream
  push 1
  push 0x57AE4A11
  call SaveFlagWrap
  add esp, 8
  ret } }
// The readers' frame for the paint stubs: 0x70 bytes copied to the stack, the stub called on it, copied back. FailLand
// stands in for EA's read-fail exit: the stub drops its return address and jumps there at the site's stack depth.
static BYTE s_frame[0x70]; static DWORD s_failHit;
static __declspec(naked) void FrameAfter() { __asm {
  mov esi, esp
  mov edi, offset s_frame
  mov ecx, 0x70
  cld
  rep movsb
  add esp, 0x70
  ret } }
static __declspec(naked) void FailLand() { __asm {
  mov dword ptr [s_failHit], 1
  jmp FrameAfter } }
static __declspec(naked) void FrameThunk() { __asm {
  sub esp, 0x70
  mov edi, esp
  mov esi, offset s_frame
  mov ecx, 0x70
  cld
  rep movsb
  call dword ptr [s_tag]
  jmp FrameAfter } }

static BYTE s_stream[8]; static int s_streamAt, s_streamFailAt;
static void __fastcall FakeRead(void* ctx, void*, BYTE* dst) {
  if (s_streamAt == s_streamFailAt) { ((BYTE*)ctx)[0x14] = 0; return; }
  *dst = s_stream[s_streamAt++ & 7];
}
static BYTE s_written[8]; static int s_writtenN; static void* s_writtenTo;
static DWORD __cdecl FakeWrite(void* stream, DWORD value) { s_writtenTo = stream; s_written[s_writtenN++ & 7] = (BYTE)value; return 1; }

static bool SelfCheck() {
  AtlasSyntheticScope synth_;  // fakes are Steam-shaped: Steam rules on this thread for the check (atlas_sites.h)
  g_checks = g_fails = 0; g_firstFail = NULL;
  int how = 0;
  // 1. formula, docs/010 J1: every chunk of a 256 x 256 graph, portal in the same chunk and in each of its 8 neighbours
  long wrong = 0, notRebuilt = 0;
  for (long c = 0; c < 65536; c++) for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
    const long col = c % 256 + dx, row = c / 256 + dz;
    if (col < 0 || col > 255 || row < 0 || row > 255) continue;
    const DWORD field = 0xA5000000u | (7u << 14) | ((DWORD)c & 0x3FFF);  // flags and a waypoint ride along
    if (FullChunk(field, col * 32.0f + 16.0f, row * 32.0f + 16.0f, 0, 0, 256, 256, &how) != (DWORD)c) wrong++;
    if (how != 1) notRebuilt++;
  }
  Chk(!wrong && !notRebuilt, "formula: all 65,536 chunks x 9 portal places rebuild exactly");
  Chk(FullChunk(16383, 1.0f, 2047.0f, 0, 0, 256, 256, &how) == 16383 && how == 1, "formula: last 14-bit chunk stays");
  Chk(FullChunk(0, 1.0f, 2049.0f, 0, 0, 256, 256, &how) == 16384 && how == 1, "formula: first chunk past 14 bits");
  Chk(FullChunk(65535 & 0x3FFF, 8191.0f, 8191.0f, 0, 0, 256, 256, &how) == 65535 && how == 1, "formula: last chunk of 8192 m");
  Chk(FullChunk((40000 + 31 * 256) & 0x3FFF, 2080.0f, 5000.0f, 0, 0, 256, 256, &how) == 40000 + 31 * 256 && how == 1, "formula: waypoint 31 rows from the portal");
  Chk(FullChunk(20000 & 0x3FFF, 1032.0f + 500.0f, 2500.0f + 300.0f, 500.0f, 300.0f, 256, 256, &how) == 20000 && how == 1, "formula: world origin subtracted");
  Chk(FullChunk(0xFF000000u | 5000, 9000.0f, 9000.0f, 0, 0, 128, 128, &how) == 5000 && how == 0, "formula: 4096 m graph is vanilla");
  Chk(FullChunk(0xFFFFFFFF, 100.0f, 100.0f, 0, 0, 64, 64, &how) == 0x3FFF && how == 0, "formula: 2048 m graph is vanilla");
  Chk(FullChunk(0x00004123, 0, 0, 0, 0, 256, 256, &how) == 0x123 && how == 2, "fallback: position not set");
  Chk(FullChunk(0x20000000, 0, 0, 0, 0, 256, 256, &how) == 0 && how == 0, "no reference, no position: nothing to rebuild");
  Chk(FullChunk(100, -40.0f, 100.0f, 0, 0, 256, 256, &how) == 100 && how == 2, "fallback: portal left of the graph");
  Chk(FullChunk(100, 100.0f, 9000.0f, 0, 0, 256, 256, &how) == 100 && how == 2, "fallback: portal below the graph");
  Chk(FullChunk(16000, 8.0f, 8.0f, 0, 0, 256, 256, &how) == 16000 && how == 2, "fallback: rebuilt chunk would be negative");
  Chk(FullChunk(100, 100.0f, 100.0f, 0, 0, 512, 512, &how) == 100 && how == 2, "fallback: graph past 65,536 chunks");
  float nan = 0; DWORD nanBits = 0x7FC00000; memcpy(&nan, &nanBits, 4);
  Chk(FullChunk(100, nan, 5.0f, 0, 0, 256, 256, &how) == 100 && how == 2, "fallback: NaN position");
  Chk(FullChunk((93 * 256 + 128) & 0x3FFF, 4100.0f, 3000.0f, 0, 0, 256, 128, &how) == 93 * 256 + 128 && how == 1, "formula: 8192 x 4096 m graph, row x width + column");

  // 2. paint index and tag math
  Chk(PaintIdx(0xFF, 0xFF, 0, 0) == 65535 && PaintIdx(0, 0, 1, 0) == 65536 && PaintIdx(0xFF, 0xFF, 3, 0) == 262143 && PaintIdx(0x34, 0x12, 0x56, 0x78) == 0x78563412, "paint: index from four bytes");
  Chk(TagWide(0xA5FF0400) && TagWide(0xA5FF04C7) && !TagWide(0xA5FF0300) && !TagWide(0xA5FF0100) && !TagWide(0xA5FF0500) && !TagWide(0x12340400) && !TagWide(0xA5FF0304), "paint: only version 4 in the second byte is wide");
  Chk(SaveTagFor(65536) == 0xA5FF0300 && SaveTagFor(65537) == 0xA5FF0400 && SaveTagFor(262144) == 0xA5FF0400 && SaveTagFor(0) == 0xA5FF0300, "paint: maps up to 65,536 tiles keep version 3");
  for (DWORD idx = 0; idx < 262144; idx += 4099) Chk(PaintIdx((BYTE)(idx >> 8), (BYTE)idx, (BYTE)(idx >> 16), (BYTE)(idx >> 24)) == idx, "paint: saver split and reader join agree");

  // 3. patch writer on a buffer
  static BYTE buf[32];
  Site t = g_route[1]; t.addr = 0;
  memset(buf, 0xCC, sizeof buf); memcpy(buf + 8 - t.pre, t.want, (size_t)t.pre + t.len);
  Prepare(&t, (DWORD)(DWORD_PTR)(buf + 8));
  Chk(!Match(&t, buf + 8) && !Write(&t, buf + 8) && buf[8] == 0xE8 && buf[13] == 0x90 && buf[14] == 0xCC && buf[7] == t.want[t.pre - 1], "patch: matched, written, padded, neighbours untouched");
  DWORD rel = 0; memcpy(&rel, buf + 9, 4);
  Chk((DWORD)(DWORD_PTR)(buf + 13) + rel == (DWORD)(DWORD_PTR)StubR2, "patch: the call lands on the stub");
  Chk(Match(&t, buf + 8) != NULL, "patch: a patched site no longer matches (no double install)");
  buf[8 - t.pre] ^= 1; memcpy(buf + 8, t.want + t.pre, t.len);
  Chk(Match(&t, buf + 8) != NULL, "patch: a different byte before the site refuses it");
  Site r = g_paint[2]; memset(buf, 0xCC, sizeof buf); memcpy(buf + 8, r.want, r.len);
  Chk(!Match(&r, buf + 8) && !Write(&r, buf + 8) && buf[11] == 0x04 && buf[14] == 0xCC, "patch: header bound is a 6-byte data write, 3 -> 4");
  { // rollback: three sites on a buffer, the third write fails; the first two get their bytes back
    static BYTE rb[96], orig[96]; static Site grp[3];
    memset(rb, 0xCC, sizeof rb);
    for (int k = 0; k < 3; k++) {
      grp[k] = g_route[1]; grp[k].addr = (DWORD)(DWORD_PTR)(rb + 8 + k * 32);
      memcpy(rb + 8 + k * 32 - grp[k].pre, grp[k].want, (size_t)grp[k].pre + grp[k].len);
    }
    memcpy(orig, rb, sizeof rb);
    g_putFailAt = rb + 8 + 64; g_quiet = true;
    const int got = InstallGroup("Test", grp, 3, NULL);
    g_putFailAt = NULL; g_quiet = false;
    Chk(got == 0 && !memcmp(rb, orig, sizeof rb), "install: a failed write rolls back every site written before it");
    g_quiet = true; const int all = InstallGroup("Test", grp, 3, NULL); g_quiet = false;
    Chk(all == 3 && rb[8] == 0xE8 && rb[8 + 64] == 0xE8, "install: the same group installs when no write fails");
  }
  for (int i = 0; i < 7; i++) Chk(g_route[i].pre + g_route[i].len <= (int)sizeof g_route[i].want && g_paint[i].pre + g_paint[i].len <= (int)sizeof g_paint[i].want && g_route[i].len >= 5 && g_paint[i].len >= 5 && g_paint[i].len <= 16, "patch: site table sizes");

  // 4. routing stubs through the register harness, with a stand-in routing world, world manager and site graph
  static BYTE rw[0x60], wm[0x100], portal[0x80], graph[0x40], owner[0x20];
  BYTE* rwP = rw; BYTE* wmP = wm; BYTE** savedRw = g_ppRouteWorld; BYTE** savedWm = g_ppWorldMgr;
  g_ppRouteWorld = &rwP; g_ppWorldMgr = &wmP;
  const LONG c0[5] = { g_rtRebuilt, g_rtHigh, g_rtFallback, g_rtW, g_rtH };
  const DWORD chunk = 200 * 256 + 77;  // 51,277: needs 16 bits
  *(DWORD*)(portal + 0x4C) = 0x1A000000u | (333u << 14) | (chunk & 0x3FFF);
  *(float*)(portal + 0x50) = 77 * 32.0f + 3.0f; *(float*)(portal + 0x54) = 200 * 32.0f + 30.0f;
  static BYTE* arr[3]; arr[2] = portal; static BYTE** base; base = arr; static BYTE* slot; slot = portal;
  *(BYTE**)(owner + 0x10) = graph;  // R6: [site esp + 0x28] = the reader's object, its +0x10 = the graph
  const DWORD G = (DWORD)(DWORD_PTR)graph;
  // own: the stub reads the site's graph (R2, R4-R7); else the routing world's (R1, R3)
  struct { void* fn; int reg; DWORD val; int reg2; DWORD val2; int out; bool wide, own; const char* what; } rs[7] = {
    { StubR1, EBX, (DWORD)(DWORD_PTR)&base, EBP, 2, ECX, false, false, "stub R1 (list ebx, index ebp)" },
    { StubR2, EDI, (DWORD)(DWORD_PTR)portal, EDX, G, ECX, true, true, "stub R2 (edi, graph edx)" },
    { StubR3, EBX, (DWORD)(DWORD_PTR)portal, -1, 0, ECX, false, false, "stub R3 (ebx)" },
    { StubR4, ESI, (DWORD)(DWORD_PTR)&slot, EDI, G + 0x14, ECX, false, true, "stub R4 ([esi], graph edi - 0x14)" },
    { StubR5, EDI, (DWORD)(DWORD_PTR)&slot, EDX, G, ECX, false, true, "stub R5 ([edi], graph edx)" },
    { StubR6, EAX, (DWORD)(DWORD_PTR)portal, -1, 0, EDX, false, true, "stub R6 (eax, graph [[esp+0x28]+0x10])" },
    { StubR7, EDI, (DWORD)(DWORD_PTR)&slot, ESI, (DWORD)(DWORD_PTR)rw, EDX, true, true, "stub R7 ([edi], graph esi + 0x54)" } };
  // pass 0: both graphs 8192 m (rebuilt); pass 1: both 4096 m (vanilla); pass 2: routing world 4096 m, site graph 8192 m
  // (R7's site graph is the routing world itself, so it follows the routing world there)
  LONG rebuilt = 0;
  for (int pass = 0; pass < 3; pass++) {
    *(DWORD*)(rw + 0x54) = *(DWORD*)(rw + 0x58) = pass ? 128 : 256;
    *(DWORD*)graph = *(DWORD*)(graph + 4) = pass == 1 ? 128 : 256;
    for (int i = 0; i < 7; i++) {
      const bool big = pass == 0 || (pass == 2 && rs[i].own && i != 6);
      const DWORD expect = big ? chunk : (chunk & 0x3FFF);
      rebuilt += big;
      Seed(); s_in[rs[i].reg] = rs[i].val; if (rs[i].reg2 >= 0) s_in[rs[i].reg2] = rs[i].val2;
      if (i == 5) s_site28 = (DWORD)(DWORD_PTR)owner;
      s_fn = rs[i].fn; Harness();
      const DWORD got = s_out[rs[i].out], before = s_in[rs[i].out];
      Chk(rs[i].wide ? got == expect : got == ((before & 0xFFFF0000u) | expect), rs[i].what);
      Chk(Kept(1u << rs[i].out), "stub keeps every other register");
      Chk(FpKept(), "stub keeps xmm0-7, the x87 stack, its control word and MXCSR");
    }
  }
  Chk(g_rtRebuilt - c0[0] == rebuilt && g_rtHigh - c0[1] == rebuilt && g_rtFallback == c0[2], "routing counters: every 8192 m call rebuilt above 16383, none on the small graphs");
  Seed(); s_fn = Clobber; Harness();
  Chk(!FpKept(), "harness: a call that clobbers xmm2 and an x87 value is caught");
  rwP = NULL; Seed(); s_in[EBX] = (DWORD)(DWORD_PTR)portal; s_fn = StubR3; Harness();
  Chk((s_out[ECX] & 0xFFFF) == (chunk & 0x3FFF), "no routing world: vanilla 14 bits");
  *(BYTE**)(owner + 0x10) = NULL; Seed(); s_in[EAX] = (DWORD)(DWORD_PTR)portal; s_site28 = (DWORD)(DWORD_PTR)owner; s_fn = StubR6; Harness();
  Chk((s_out[EDX] & 0xFFFF) == (chunk & 0x3FFF) && FpKept(), "no site graph and no routing world: vanilla 14 bits");
  g_rtRebuilt = c0[0]; g_rtHigh = c0[1]; g_rtFallback = c0[2]; g_rtW = c0[3]; g_rtH = c0[4];

  // 5. paint stubs on a stand-in reader frame and stream
  const ReadByteFn savedRead = g_readByte; const WriteByteFn savedWrite = g_writeByte;
  g_readByte = FakeRead; g_writeByte = FakeWrite;
  const LONG pn0 = g_ptNarrowRead;
  const LONG p0[8] = { g_ptWideRead, g_ptReadFail, g_ptMaxIdx, g_ptWideWritten, g_ptTagV3, g_ptTagV4, g_ptTagSmallGraph, g_ptTagPlayerSave };
  const DWORD_PTR savedFail1 = g_paintFail1, savedFail2 = g_paintFail2;
  g_paintFail1 = g_paintFail2 = (DWORD_PTR)FailLand;
  struct { void* stub; int tagOff, ctxOff; } ps[2] = { { PaintStub1, 0x2C, 0x44 }, { PaintStub2, 0x20, 0x40 } };
  for (int i = 0; i < 2; i++) {
    for (int mode = 0; mode < 3; mode++) {  // 0 = version 3, 1 = version 4, 2 = version 4 with a short read
      memset(s_frame, 0, sizeof s_frame); s_frame[0x12] = 0xAB; s_frame[0x13] = 0xCD; s_frame[ps[i].ctxOff + 0x14] = 1;
      *(DWORD*)(s_frame + ps[i].tagOff) = mode ? 0xA5FF0400 : 0xA5FF0300;
      s_stream[0] = 0x03; s_stream[1] = 0x00; s_streamAt = 0; s_streamFailAt = mode == 2 ? 1 : -1;
      const LONG n0 = g_ptNarrowRead;
      Seed(); s_failHit = 0; s_fn = FrameThunk; s_tag = (DWORD)(DWORD_PTR)ps[i].stub; Harness();
      Chk(g_ptNarrowRead - n0 == (mode == 0 ? 1 : 0), "paint stub: a version-3 tile counts as a narrow read, a version-4 one does not");
      if (mode < 2) Chk(s_out[EAX] == (mode ? 0x3ABCDu : 0xABCDu) && !s_failHit, mode ? "paint stub: version 4 reads four bytes" : "paint stub: version 3 reads two bytes");
      else Chk(s_failHit == 1, "paint stub: short read takes the reader's read-fail exit at the site's stack depth");
      Chk(s_streamAt == (mode == 0 ? 0 : mode == 1 ? 2 : 1), "paint stub: stream bytes taken");
      Chk(s_out[EBX] == s_in[EBX] && s_out[EBP] == s_in[EBP], "paint stub keeps ebx and ebp");
      Chk(s_frame[ps[i].ctxOff + 0x14] == (mode == 2 ? 0 : 1), "paint stub: the stream's ok byte is the stream's own");
    }
  }
  g_paintFail1 = savedFail1; g_paintFail2 = savedFail2;
  struct { void* thunk; int reg; } ts[2] = { { TagThunk1, EDI }, { TagThunk2, ESI } };
  static DWORD map[8];
  static const wchar_t worldFile[] = L"C:\\Users\\x\\Documents\\Electronic Arts\\The Sims 3\\Library\\Strip.world";
  rwP = rw; *(DWORD*)(rw + 0x54) = *(DWORD*)(rw + 0x58) = 256; *(const wchar_t**)(wm + 0xF0) = worldFile;
  for (int i = 0; i < 2; i++) for (int wide = 0; wide < 2; wide++) {
    map[6] = wide ? 262144 : 65536;  // +0x18 = tile count
    Seed(); s_in[ts[i].reg] = (DWORD)(DWORD_PTR)map; s_tag = 0; s_fn = ts[i].thunk; Harness();
    Chk(s_tag == (wide ? 0xA5FF0400u : 0xA5FF0300u) && Kept(0), "tag stub: pushes the tag for the tile count, keeps every register");
    Seed(); s_in[ESI] = 0x00031234; s_writtenN = 0; s_writtenTo = NULL; s_fn = FlagThunk; Harness();
    Chk(s_out[EAX] == 1 && s_writtenTo == (void*)(DWORD_PTR)0x57AE4A11 && s_written[0] == 1 && s_writtenN == (wide ? 3 : 1), "flag write: flag byte first, extra bytes only on a wide map");
    if (wide) Chk(s_written[1] == 0x03 && s_written[2] == 0x00, "flag write: bits 16-23, then 24-31");
    Chk(s_out[EBX] == s_in[EBX] && s_out[EBP] == s_in[EBP] && s_out[ESI] == s_in[ESI] && s_out[EDI] == s_in[EDI], "flag write keeps ebx, ebp, esi, edi");
  }
  // the two guards: a 4096 m routing graph and a player save keep version 3 on a wide map
  static const wchar_t* const dest[] = { L"C:\\x\\Saves\\Town.sims3\\Strip_0x0859db43.nhd", L"C:\\x\\SAVES\\TOWN.SIMS3\\a.dat", L"C:\\x\\Strip.NHD", NULL, worldFile };
  for (int d = 0; d < 5; d++) {
    *(const wchar_t**)(wm + 0xF0) = dest[d]; map[6] = 262144;
    Seed(); s_in[EDI] = (DWORD)(DWORD_PTR)map; s_fn = TagThunk1; Harness();
    Chk(s_tag == (d == 4 ? 0xA5FF0400u : 0xA5FF0300u), d == 4 ? "save guard: a world file gets version 4" : "save guard: a player save (.sims3 folder, .nhd) or no name keeps version 3");
  }
  *(DWORD*)(rw + 0x54) = *(DWORD*)(rw + 0x58) = 128; Seed(); s_in[EDI] = (DWORD)(DWORD_PTR)map; s_fn = TagThunk1; Harness();
  Chk(s_tag == 0xA5FF0300u, "save guard: a routing graph of 16,384 chunks or fewer keeps version 3");
  rwP = NULL; Seed(); s_in[EDI] = (DWORD)(DWORD_PTR)map; s_fn = TagThunk1; Harness();
  Chk(s_tag == 0xA5FF0300u, "save guard: no routing world keeps version 3");
  Chk(g_ptTagSmallGraph - p0[6] == 2 && g_ptTagPlayerSave - p0[7] == 4, "save guard counters");
  g_caw = true; map[6] = 262144; Seed(); s_in[EDI] = (DWORD)(DWORD_PTR)map; s_fn = TagThunk1; Harness();
  Chk(s_tag == 0xA5FF0400u, "CAW mode: a wide map gets version 4 with no routing world (CAW writes world files only)");
  map[6] = 65536; Seed(); s_in[ESI] = (DWORD)(DWORD_PTR)map; s_fn = TagThunk2; Harness();
  Chk(s_tag == 0xA5FF0300u, "CAW mode: a 4096 m map stays version 3");
  g_caw = false;
  g_ppRouteWorld = savedRw; g_ppWorldMgr = savedWm;
  t_saveWide = 0;
  g_readByte = savedRead; g_writeByte = savedWrite;
  g_ptWideRead = p0[0]; g_ptReadFail = p0[1]; g_ptMaxIdx = p0[2]; g_ptWideWritten = p0[3]; g_ptTagV3 = p0[4]; g_ptTagV4 = p0[5]; g_ptTagSmallGraph = p0[6]; g_ptTagPlayerSave = p0[7]; g_ptNarrowRead = pn0;

  Log("w8192 self-check: %s (%d checks, %d failed)", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return !g_fails;
}

#pragma comment(linker, "/EXPORT:AtlasSelfCheck8192=_AtlasSelfCheck8192@16")
extern "C" void CALLBACK AtlasSelfCheck8192(HWND, HINSTANCE, LPSTR, int) { SelfCheck(); }

// ---- start ----

// One line when a counter moved, every 15 s: what the hooks did on this world.
static DWORD WINAPI Counters(LPVOID) {
  LONG last = 0;
  for (;;) {
    Sleep(15000);
    const LONG sum = g_rtRebuilt + g_rtFallback + g_ptWideRead + g_ptReadFail + g_ptWideWritten + g_ptTagV3 + g_ptTagV4 + g_ptTagSmallGraph + g_ptTagPlayerSave + g_ptNarrowRead;
    if (sum == last) continue;
    last = sum;
    Log("w8192 counters: routing graph %ld x %ld chunks, rebuilt %ld (above 16383: %ld), fallback %ld; paint wide tiles read %ld (largest index %ld), read fails %ld, tags written v3 %ld v4 %ld, wide tiles written %ld; wide maps kept at v3: small graph %ld, player save %ld; paint v3 tiles read %ld",
        g_rtW, g_rtH, g_rtRebuilt, g_rtHigh, g_rtFallback, g_ptWideRead, g_ptMaxIdx, g_ptReadFail, g_ptTagV3, g_ptTagV4, g_ptWideWritten, g_ptTagSmallGraph, g_ptTagPlayerSave, g_ptNarrowRead);
  }
}

// EA 1.69 gate (atlas_sites.h): R1-R6 and the seven paint sites with their checked bytes (the saver calls completed with
// the Steam call target, as the install does). R7 is only a site: ts3native's PortalFlagRefs may own its bytes, and R7
// keeps its own stand-down below.
extern "C" bool AtlasGateW8192() {
  AtlasGate g; AtlasGateBegin(&g, "w8192", kAtlasTagW8192);
  for (int i = 0; i < 6; i++) AtlasGateShape(&g, g_route[i].addr, -g_route[i].pre, g_route[i].want, (size_t)g_route[i].pre + g_route[i].len, g_route[i].name);
  AtlasGateSite(&g, g_route[6].addr, g_route[6].name);
  for (int i = 0; i < 7; i++) {
    BYTE w[32]; memcpy(w, g_paint[i].want, sizeof w);
    if (i >= 5) Rel32(w + 4, g_paint[i].addr, (DWORD_PTR)0x004DDA90);
    AtlasGateShape(&g, g_paint[i].addr, -g_paint[i].pre, w, (size_t)g_paint[i].pre + g_paint[i].len, g_paint[i].name);
  }
  static const DWORD kMore[] = { 0x005FE380, 0x004DDA90, 0x00C23C75, 0x00C23FD1, 0x011D9128, 0x011ECBC4, 0x0082A1CF };
  for (DWORD a : kMore) AtlasGateSite(&g, a, "call, exit or global");
  return AtlasGateEnd(&g);
}
// EA 1.69: each site moves to its EA address and its expected bytes become the live bytes that matched the Steam shape
// (absolute operands and rel32 mapped), so the match, write and rollback below work as on Steam. A site that does not
// match keeps its Steam bytes at the EA address and fails its own match (R7 under ts3native's hook). Steam: nothing.
static void EditionSites(Site* s, int n) {
  static const Site* moved[2]; static int nMoved;  // once per table: a second call would map EA addresses again
  if (AtlasEdition() != kAtlasEdEa169) return;
  for (int k = 0; k < nMoved; k++) if (moved[k] == s) return;
  if (nMoved < 2) moved[nMoved++] = s;
  for (int i = 0; i < n; i++) {
    BYTE live[32];
    const size_t len = (size_t)s[i].pre + s[i].len;
    if (AtlasShapeLive(s[i].addr, -s[i].pre, s[i].want, len, live)) memcpy(s[i].want, live, len);
    s[i].addr = ATLAS_A(s[i].addr);
  }
}
void World8192Install(const char* ini, DWORD stamp) {
  const int routing = (int)GetPrivateProfileIntA("World8192", "Routing", 0, ini);
  const int paint = (int)GetPrivateProfileIntA("World8192", "PaintIndex", 0, ini);
  if (!routing) Log("w8192 Routing: off (Routing=0)");
  if (!paint) Log("w8192 PaintIndex: off (PaintIndex=0)");
  if (!routing && !paint) return;
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const DWORD size = img ? *(const DWORD*)(img + *(const LONG*)(img + 0x3C) + 0x50) : 0;
  if (!AtlasEdition()) {
    Log("w8192: SKIP not TS3W.exe Steam 1.67 (link stamp 0x%08lX, image size 0x%08lX); Routing=%d and PaintIndex=%d not installed, EA 1.69 is not mapped", stamp, size, routing, paint);
    return;
  }
  if (AtlasEdition() == kAtlasEdEa169 && !AtlasGateW8192()) { Log("w8192: SKIP stood down on EA 1.69; Routing=%d and PaintIndex=%d not installed", routing, paint); return; }
  if (!SelfCheck()) { Log("w8192: SKIP self-check failed (first: %s); Routing=%d and PaintIndex=%d not installed", g_firstFail, routing, paint); return; }
  // EA's stream calls, read-fail exits and globals for this edition (Steam: the same addresses as before)
  g_readByte = (ReadByteFn)(DWORD_PTR)ATLAS_A(0x005FE380); g_writeByte = (WriteByteFn)(DWORD_PTR)ATLAS_A(0x004DDA90);
  g_paintFail1 = ATLAS_A(0x00C23C75); g_paintFail2 = ATLAS_A(0x00C23FD1);
  g_ppRouteWorld = (BYTE**)(DWORD_PTR)ATLAS_A(0x011D9128); g_ppWorldMgr = (BYTE**)(DWORD_PTR)ATLAS_A(0x011ECBC4);
  int done = 0;
  if (routing) {
    EditionSites(g_route, 7);
    // R7: sims3-modernization's PortalFlagRefs replaces 11 bytes at 0x82A1CF, which cover R7. Read its switch from its
    // ini next to us, so the answer does not depend on which module loads first; a jump already there counts too.
    const char* down[7] = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
    char modIni[MAX_PATH]; strncpy(modIni, ini, MAX_PATH - 1); modIni[MAX_PATH - 1] = 0;
    char* slash = strrchr(modIni, '\\');
    if (slash && slash + 16 < modIni + MAX_PATH) strcpy(slash + 1, "ts3native.ini");
    if (GetPrivateProfileIntA("EaCrashFixes", "PortalFlagRefs", 0, modIni))
      down[6] = "ts3native.ini [EaCrashFixes] PortalFlagRefs=1 owns 0x0082A1CF..0x0082A1D9; its stub keeps the 14-bit decode";
    else if (Readable(ATLAS_A(0x0082A1CF), 1) && *(const BYTE*)(DWORD_PTR)ATLAS_A(0x0082A1CF) == 0xE9)
      down[6] = "a jump is already at 0x0082A1CF (another module owns the site)";
    else if (Match(&g_route[6], (const BYTE*)(DWORD_PTR)g_route[6].addr))
      down[6] = "bytes differ at R7 only; R1-R6 do not depend on it";
    done += InstallGroup("Routing", g_route, 7, down);
  }
  if (paint) {
    for (int i = 5; i < 7; i++) Rel32(g_paint[i].want + 4, g_paint[i].addr, (DWORD_PTR)0x004DDA90);  // the call the wrapper takes over (Steam form)
    EditionSites(g_paint, 7);
    done += InstallGroup("PaintIndex", g_paint, 7, NULL);
  }
  if (done) { HANDLE t = CreateThread(NULL, 0, Counters, NULL, 0, NULL); if (t) CloseHandle(t); }
}

// ---- CAW (docs/008 B7, docs/032): the same paint stubs in CAW's engine ----
// Sims3Common.dll of CAW 1.0.5004.18610 has the game's paint code with the same stack layout at every site (docs/032 §3:
// reader 1 0x101F3190, reader 2 0x101F3560, header check 0x101EFB50, header writers 0x101F10E0 / 0x101F12A0, per-layer
// writer 0x101F0DE0), so PaintStub1/2, TagStub1/2 and SaveFlagWrap are reused as they are; only the addresses differ.
// Addresses are RVAs from the module base (preferred 0x10000000). Called from the CAW patch DLL (native/caw-b7).
static const DWORD kCawStamp = 0x52334CBE, kCawSize = 0x00CF9000;  // Sims3Common.dll of CAW 1.0.5004.18610
static const DWORD kCawSiteRva[7] = { 0x1F3484, 0x1F37FA, 0x1EFBB5, 0x1F110B, 0x1F12C4, 0x1F0F4C, 0x1F0F75 };
static const DWORD kCawReadRva = 0x1D7960, kCawWriteRva = 0x911800, kCawFail1Rva = 0x1F3525, kCawFail2Rva = 0x1F3881;
// thiscall read(ctx, &byte): reads through [ctx + 8], ANDs the result into ctx + 0x14 (as the game's 0x5FE380)
static const BYTE kCawReadWant[13] = { 0x8B, 0x44, 0x24, 0x04, 0x56, 0x8B, 0xF1, 0x8B, 0x4E, 0x08, 0x50, 0x51, 0xE8 };
static Site g_cawPaint[7];

// s3c = Sims3Common.dll's base in this process. Returns the number of sites installed (0 or 7).
int World8192InstallCaw(const char* ini, BYTE* s3c) {
  if (!GetPrivateProfileIntA("CawB7", "PaintIndex", 0, ini)) { Log("caw PaintIndex: off (PaintIndex=0)"); return 0; }
  if (!s3c || !Readable((DWORD_PTR)s3c, 0x400)) { Log("caw PaintIndex: SKIP Sims3Common.dll not loaded"); return 0; }
  const BYTE* nt = s3c + *(const LONG*)(s3c + 0x3C);
  const DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50), B = (DWORD)(DWORD_PTR)s3c;
  if (stamp != kCawStamp || size != kCawSize) {
    Log("caw PaintIndex: SKIP not CAW 1.0.5004 Sims3Common.dll (link stamp 0x%08lX, image size 0x%08lX)", stamp, size);
    return 0;
  }
  if (!Readable(B + kCawReadRva, sizeof kCawReadWant) || memcmp((const void*)(DWORD_PTR)(B + kCawReadRva), kCawReadWant, sizeof kCawReadWant)) {
    Log("caw PaintIndex: SKIP read helper 0x%08lX: bytes differ", B + kCawReadRva);
    return 0;
  }
  if (!SelfCheck()) { Log("caw PaintIndex: SKIP self-check failed (first: %s)", g_firstFail); return 0; }
  for (int i = 0; i < 7; i++) { g_cawPaint[i] = g_paint[i]; g_cawPaint[i].addr = B + kCawSiteRva[i]; }
  for (int i = 5; i < 7; i++) Rel32(g_cawPaint[i].want + 4, g_cawPaint[i].addr, (DWORD_PTR)(B + kCawWriteRva));
  g_readByte = (ReadByteFn)(DWORD_PTR)(B + kCawReadRva);
  g_writeByte = (WriteByteFn)(DWORD_PTR)(B + kCawWriteRva);
  g_paintFail1 = B + kCawFail1Rva; g_paintFail2 = B + kCawFail2Rva;
  g_caw = true;
  const int done = InstallGroup("caw PaintIndex", g_cawPaint, 7, NULL);
  if (done) { HANDLE t = CreateThread(NULL, 0, Counters, NULL, 0, NULL); if (t) CloseHandle(t); }
  return done;
}
