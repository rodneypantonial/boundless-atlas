// 8192 m in-memory patches for TS3W.exe (docs/026; designs docs/008 B2 / B3, docs/010, docs/019 §2.2). Compiled into
// atlas.asi beside atlas.cpp, which calls World8192Install once at process start. Nothing on disk is edited.
//
// Switches, atlas.ini section [World8192], every one off by default, Steam 1.67 only (link stamp and image size; any
// other exe gets one SKIP line and nothing is written):
//   Routing=1     seven reader hooks for the lot portal's world-waypoint reference (portal +0x4C, chunk in 14 bits).
//                 Each hook replaces the one instruction that masks the chunk to 14 bits with a call to a stub that
//                 rebuilds the full chunk from the stored 14 bits and the portal's own world position (+0x50 / +0x54).
//                 On a graph of 16,384 chunks or fewer (every EA world, everything up to 4096 m) the stub returns the
//                 vanilla 14 bits, so it is inert there. Writers, flag bits and the saved field are not touched.
//   PaintIndex=1  wide terrain paint tile index: format version 4 = the vanilla record (index high byte, low byte, flag
//                 byte) followed by two more index bytes (bits 16-23, then 24-31). Hooks: both readers' index build,
//                 the header check's upper bound (3 -> 4), the two savers' tag and the saver's flag-byte write. A map of
//                 65,536 tiles or fewer is read and written exactly as vanilla (version 3).
//   PhysicsRoot=1 lives in atlas.cpp (the data write at 0xFEFBCC, 8192 m).
//
// Every site: expected bytes (with the bytes before the site) compared first, written under VirtualProtect, read back,
// one log line "installed" or "skipped (reason)". A switch is all-or-nothing: one site that differs leaves the whole
// switch uninstalled, except routing site R7, which sims3-modernization's [EaCrashFixes] PortalFlagRefs owns when it
// is on (its 11-byte jump at 0x82A1CF covers R7); Atlas then leaves R7 alone.
//
// Household Sims: no exemption needed. Both patches make the game read the value the world file means (the true
// chunk, the true tile); on worlds up to 4096 m both return the vanilla value by construction. No Sim behaviour, cap,
// skip or throttle is added.
//
// Self-check (no game needed): rundll32 atlas.asi,AtlasSelfCheck8192, and at start before any site is written. It
// runs the rebuild formula over every chunk of a 256 x 256 graph, the paint index and tag math, the patch writer on a
// buffer, and every stub through a register harness with stand-ins for the game's globals and stream calls.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>

void AtlasLogV(const char* fmt, va_list a);  // atlas.cpp
static void Log(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }

static const DWORD kHostStamp = 0x52DEC247, kHostSize = 0x00E5A000;  // TS3W.exe Steam 1.67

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

// The routing world (getter 0x8292D0 -> 0x836200 reads this pointer; R = +0x54: width, height in chunks) and the world
// manager (origin x / z at +0xB4 / +0xB8). Pointers to the pointers so that the self-check can stand in for them.
static BYTE** g_ppRouteWorld = (BYTE**)(DWORD_PTR)0x011D9128;
static BYTE** g_ppWorldMgr = (BYTE**)(DWORD_PTR)0x011ECBC4;
static volatile LONG g_rtRebuilt, g_rtHigh, g_rtFallback, g_rtW, g_rtH;

static DWORD __stdcall RouteFull(const BYTE* portal) {
  const DWORD field = *(const DWORD*)(portal + 0x4C);
  const BYTE* rw = *g_ppRouteWorld;
  if (!rw) return field & 0x3FFF;
  const DWORD w = *(const DWORD*)(rw + 0x54), h = *(const DWORD*)(rw + 0x58);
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

// One stub per reader. pushad keeps every register; the result goes into the saved copy of the register the replaced
// instruction masked (pushad layout: +20 edx, +24 ecx), 16 bits where the instruction was 16-bit.
static __declspec(naked) void StubR1() { __asm {  // 0x63DC60 and cx: portal = list [ebx], index ebp
  pushad
  mov eax, [ebx]
  mov eax, [eax + ebp * 4]
  push eax
  call RouteFull
  mov word ptr [esp + 24], ax
  popad
  ret } }
static __declspec(naked) void StubR2() { __asm {  // 0x654E83 and ecx: portal = edi
  pushad
  push edi
  call RouteFull
  mov [esp + 24], eax
  popad
  ret } }
static __declspec(naked) void StubR3() { __asm {  // 0x655514 and cx: portal = ebx
  pushad
  push ebx
  call RouteFull
  mov word ptr [esp + 24], ax
  popad
  ret } }
static __declspec(naked) void StubR4() { __asm {  // 0x65C47C and cx: portal = [esi]
  pushad
  mov eax, [esi]
  push eax
  call RouteFull
  mov word ptr [esp + 24], ax
  popad
  ret } }
static __declspec(naked) void StubR5() { __asm {  // 0x65C786 and cx: portal = [edi]
  pushad
  mov eax, [edi]
  push eax
  call RouteFull
  mov word ptr [esp + 24], ax
  popad
  ret } }
static __declspec(naked) void StubR6() { __asm {  // 0x65CA9B and dx: portal = eax
  pushad
  push eax
  call RouteFull
  mov word ptr [esp + 20], ax
  popad
  ret } }
static __declspec(naked) void StubR7() { __asm {  // 0x82A1D4 and edx: portal = [edi]
  pushad
  mov eax, [edi]
  push eax
  call RouteFull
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
static volatile LONG g_ptWideRead, g_ptReadFail, g_ptMaxIdx, g_ptWideWritten, g_ptTagV3, g_ptTagV4;
static __declspec(thread) DWORD t_saveWide;  // set by the saver's tag, read by its per-tile writes on the same thread

// frame = the reader's stack at the site: index bytes at +0x12 / +0x13, the stream context at ctxOff (its "all reads
// ok" byte at +0x14), the file tag at tagOff. Returns the tile index; 0xFFFFFFFF (always past the tile count, so the
// reader's own range check drops the tile) when the two extra bytes cannot be read.
static DWORD __stdcall PaintRead(BYTE* frame, DWORD ctxOff, DWORD tagOff) {
  if (!TagWide(*(const DWORD*)(frame + tagOff))) return PaintIdx(frame[0x12], frame[0x13], 0, 0);
  BYTE e[2] = { 0, 0 }; BYTE* ctx = frame + ctxOff;
  g_readByte(ctx, NULL, &e[0]); g_readByte(ctx, NULL, &e[1]);
  if (!ctx[0x14]) { InterlockedIncrement(&g_ptReadFail); return 0xFFFFFFFF; }
  const DWORD idx = PaintIdx(frame[0x12], frame[0x13], e[0], e[1]);
  InterlockedIncrement(&g_ptWideRead);
  if ((LONG)idx > g_ptMaxIdx) g_ptMaxIdx = (LONG)idx;  // a diagnostic, a lost race only shows a smaller number
  return idx;
}
static __declspec(naked) void PaintStub1() { __asm {  // 0xC23BD4 in loader 0xC238E0: tag +0x2C, context +0x44
  lea eax, [esp + 4]
  push 0x2C
  push 0x44
  push eax
  call PaintRead
  ret } }
static __declspec(naked) void PaintStub2() { __asm {  // 0xC23F4A in reader 0xC23CB0: tag +0x20, context +0x40
  lea eax, [esp + 4]
  push 0x20
  push 0x40
  push eax
  call PaintRead
  ret } }

static DWORD __stdcall SaveTag(DWORD tiles) {
  const DWORD tag = SaveTagFor(tiles);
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
  BYTE want[24]; void* stub; BYTE put[16]; bool raw;  // raw: write `put` as given; else call stub, padded with no-ops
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
#define IDX15 0x0F, 0xB6, 0x44, 0x24, 0x12, 0x0F, 0xB6, 0x4C, 0x24, 0x13, 0xC1, 0xE0, 0x08, 0x03, 0xC1
static Site g_paint[7] = {
  { "reader 1 index", 0x00C23BD4, 0, 15, { IDX15 }, PaintStub1 },
  { "reader 2 index", 0x00C23F4A, 0, 15, { IDX15 }, PaintStub2 },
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
static bool Readable(DWORD_PTR addr, SIZE_T n) {
  MEMORY_BASIC_INFORMATION m;
  return VirtualQuery((void*)addr, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD))
      && addr + n <= (DWORD_PTR)m.BaseAddress + m.RegionSize;
}
// at = the site's first byte. NULL = written and read back; else the reason.
static const char* Match(const Site* s, const BYTE* at) {
  if (!Readable((DWORD_PTR)at - s->pre, (SIZE_T)s->pre + s->len)) return "address not mapped";
  return memcmp(at - s->pre, s->want, (size_t)s->pre + s->len) ? "bytes differ" : NULL;
}
static const char* Write(const Site* s, BYTE* at) {
  DWORD old = 0;
  if (!VirtualProtect(at, s->len, PAGE_EXECUTE_READWRITE, &old)) return "VirtualProtect failed";
  memcpy(at, s->put, s->len);
  VirtualProtect(at, s->len, old, &old);
  FlushInstructionCache(GetCurrentProcess(), at, s->len);
  return memcmp(at, s->put, s->len) ? "read-back differs" : NULL;
}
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
    if (why) Log("w8192 %s %s 0x%08lX: FAILED (%s)", group, s[i].name, s[i].addr, why);
    else { done++; Log("w8192 %s %s 0x%08lX: installed (%d bytes, expected bytes matched, read back ok)", group, s[i].name, s[i].addr, s[i].len); }
  }
  Log("w8192 %s: %d of %d sites installed%s", group, done, n, done == want && done ? "" : done ? " (PARTIAL)" : " (not installed)");
  return done;
}

// ---- self-check ----

static int g_checks, g_fails;
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; Log("w8192 self-check: FAIL %s", what); } }

// Register harness: loads eax, ecx, edx, ebx, ebp, esi, edi from s_in, calls s_fn, stores the same seven to s_out.
static DWORD s_in[7], s_out[7], s_tag; static void* s_fn;
enum { EAX, ECX, EDX, EBX, EBP, ESI, EDI };
static __declspec(naked) void Harness() { __asm {
  pushad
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
  popad
  ret } }
static bool Kept(unsigned changedMask) {  // every register not in the mask came back as it went in
  for (int i = 0; i < 7; i++) if (!(changedMask >> i & 1) && s_in[i] != s_out[i]) return false;
  return true;
}
static void Seed() { for (int i = 0; i < 7; i++) s_in[i] = 0x11110000u * (DWORD)(i + 1) + 0xA5A5; }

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
// The readers' frame for the paint stubs: 0x70 bytes copied to the stack, the stub called on it, copied back.
static BYTE s_frame[0x70];
static __declspec(naked) void FrameThunk() { __asm {
  sub esp, 0x70
  mov edi, esp
  mov esi, offset s_frame
  mov ecx, 0x70
  cld
  rep movsb
  call dword ptr [s_tag]
  mov esi, esp
  mov edi, offset s_frame
  mov ecx, 0x70
  rep movsb
  add esp, 0x70
  ret } }

static BYTE s_stream[8]; static int s_streamAt, s_streamFailAt;
static void __fastcall FakeRead(void* ctx, void*, BYTE* dst) {
  if (s_streamAt == s_streamFailAt) { ((BYTE*)ctx)[0x14] = 0; return; }
  *dst = s_stream[s_streamAt++ & 7];
}
static BYTE s_written[8]; static int s_writtenN; static void* s_writtenTo;
static DWORD __cdecl FakeWrite(void* stream, DWORD value) { s_writtenTo = stream; s_written[s_writtenN++ & 7] = (BYTE)value; return 1; }

static bool SelfCheck() {
  g_checks = g_fails = 0;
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
  for (int i = 0; i < 7; i++) Chk(g_route[i].pre + g_route[i].len <= 24 && g_route[i].len >= 5 && g_paint[i].len >= 5 && g_paint[i].len <= 16, "patch: site table sizes");

  // 4. routing stubs through the register harness, with a stand-in routing world and world manager
  static BYTE rw[0x60], wm[0xC0], portal[0x80];
  BYTE* rwP = rw; BYTE* wmP = wm; BYTE** savedRw = g_ppRouteWorld; BYTE** savedWm = g_ppWorldMgr;
  g_ppRouteWorld = &rwP; g_ppWorldMgr = &wmP;
  const LONG c0[5] = { g_rtRebuilt, g_rtHigh, g_rtFallback, g_rtW, g_rtH };
  *(DWORD*)(rw + 0x54) = 256; *(DWORD*)(rw + 0x58) = 256;
  const DWORD chunk = 200 * 256 + 77;  // 51,277: needs 16 bits
  *(DWORD*)(portal + 0x4C) = 0x1A000000u | (333u << 14) | (chunk & 0x3FFF);
  *(float*)(portal + 0x50) = 77 * 32.0f + 3.0f; *(float*)(portal + 0x54) = 200 * 32.0f + 30.0f;
  static BYTE* arr[3]; arr[2] = portal; static BYTE** base; base = arr; static BYTE* slot; slot = portal;
  struct { void* fn; int reg; DWORD val; int out; bool wide; const char* what; } rs[7] = {
    { StubR1, EBX, (DWORD)(DWORD_PTR)&base, ECX, false, "stub R1 (list ebx, index ebp)" }, { StubR2, EDI, (DWORD)(DWORD_PTR)portal, ECX, true, "stub R2 (edi)" },
    { StubR3, EBX, (DWORD)(DWORD_PTR)portal, ECX, false, "stub R3 (ebx)" }, { StubR4, ESI, (DWORD)(DWORD_PTR)&slot, ECX, false, "stub R4 ([esi])" },
    { StubR5, EDI, (DWORD)(DWORD_PTR)&slot, ECX, false, "stub R5 ([edi])" }, { StubR6, EAX, (DWORD)(DWORD_PTR)portal, EDX, false, "stub R6 (eax)" },
    { StubR7, EDI, (DWORD)(DWORD_PTR)&slot, EDX, true, "stub R7 ([edi])" } };
  for (int pass = 0; pass < 2; pass++) {  // pass 0: 8192 m graph, rebuilt; pass 1: 4096 m graph, the vanilla 14 bits
    *(DWORD*)(rw + 0x54) = *(DWORD*)(rw + 0x58) = pass ? 128 : 256;
    const DWORD expect = pass ? (chunk & 0x3FFF) : chunk;
    for (int i = 0; i < 7; i++) {
      Seed(); s_in[rs[i].reg] = rs[i].val; if (i == 0) s_in[EBP] = 2;
      s_fn = rs[i].fn; Harness();
      const DWORD got = s_out[rs[i].out], before = s_in[rs[i].out];
      Chk(rs[i].wide ? got == expect : got == ((before & 0xFFFF0000u) | expect), rs[i].what);
      Chk(Kept(1u << rs[i].out), "stub keeps every other register");
    }
  }
  Chk(g_rtRebuilt - c0[0] == 7 && g_rtHigh - c0[1] == 7 && g_rtFallback == c0[2], "routing counters: 7 rebuilt above 16383, none on the small graph");
  rwP = NULL; Seed(); s_in[EDI] = (DWORD)(DWORD_PTR)portal; s_fn = StubR2; Harness();
  Chk(s_out[ECX] == (chunk & 0x3FFF), "no routing world: vanilla 14 bits");
  g_ppRouteWorld = savedRw; g_ppWorldMgr = savedWm;
  g_rtRebuilt = c0[0]; g_rtHigh = c0[1]; g_rtFallback = c0[2]; g_rtW = c0[3]; g_rtH = c0[4];

  // 5. paint stubs on a stand-in reader frame and stream
  const ReadByteFn savedRead = g_readByte; const WriteByteFn savedWrite = g_writeByte;
  g_readByte = FakeRead; g_writeByte = FakeWrite;
  const LONG p0[6] = { g_ptWideRead, g_ptReadFail, g_ptMaxIdx, g_ptWideWritten, g_ptTagV3, g_ptTagV4 };
  struct { void* stub; int tagOff, ctxOff; } ps[2] = { { PaintStub1, 0x2C, 0x44 }, { PaintStub2, 0x20, 0x40 } };
  for (int i = 0; i < 2; i++) {
    for (int mode = 0; mode < 3; mode++) {  // 0 = version 3, 1 = version 4, 2 = version 4 with a short read
      memset(s_frame, 0, sizeof s_frame); s_frame[0x12] = 0xAB; s_frame[0x13] = 0xCD; s_frame[ps[i].ctxOff + 0x14] = 1;
      *(DWORD*)(s_frame + ps[i].tagOff) = mode ? 0xA5FF0400 : 0xA5FF0300;
      s_stream[0] = 0x03; s_stream[1] = 0x00; s_streamAt = 0; s_streamFailAt = mode == 2 ? 1 : -1;
      Seed(); s_fn = FrameThunk; s_tag = (DWORD)(DWORD_PTR)ps[i].stub; Harness();
      const DWORD expect = mode == 0 ? 0xABCDu : mode == 1 ? 0x3ABCDu : 0xFFFFFFFFu;
      Chk(s_out[EAX] == expect, mode == 0 ? "paint stub: version 3 reads two bytes" : mode == 1 ? "paint stub: version 4 reads four bytes" : "paint stub: short read drops the tile");
      Chk(s_streamAt == (mode == 0 ? 0 : mode == 1 ? 2 : 1), "paint stub: stream bytes taken");
      Chk(s_out[EBX] == s_in[EBX] && s_out[EBP] == s_in[EBP], "paint stub keeps ebx and ebp");
      Chk(s_frame[ps[i].ctxOff + 0x14] == (mode == 2 ? 0 : 1), "paint stub: the stream's ok byte is the stream's own");
    }
  }
  struct { void* thunk; int reg; } ts[2] = { { TagThunk1, EDI }, { TagThunk2, ESI } };
  static DWORD map[8];
  for (int i = 0; i < 2; i++) for (int wide = 0; wide < 2; wide++) {
    map[6] = wide ? 262144 : 65536;  // +0x18 = tile count
    Seed(); s_in[ts[i].reg] = (DWORD)(DWORD_PTR)map; s_tag = 0; s_fn = ts[i].thunk; Harness();
    Chk(s_tag == (wide ? 0xA5FF0400u : 0xA5FF0300u) && Kept(0), "tag stub: pushes the tag for the tile count, keeps every register");
    Seed(); s_in[ESI] = 0x00031234; s_writtenN = 0; s_writtenTo = NULL; s_fn = FlagThunk; Harness();
    Chk(s_out[EAX] == 1 && s_writtenTo == (void*)(DWORD_PTR)0x57AE4A11 && s_written[0] == 1 && s_writtenN == (wide ? 3 : 1), "flag write: flag byte first, extra bytes only on a wide map");
    if (wide) Chk(s_written[1] == 0x03 && s_written[2] == 0x00, "flag write: bits 16-23, then 24-31");
    Chk(s_out[EBX] == s_in[EBX] && s_out[EBP] == s_in[EBP] && s_out[ESI] == s_in[ESI] && s_out[EDI] == s_in[EDI], "flag write keeps ebx, ebp, esi, edi");
  }
  t_saveWide = 0;
  g_readByte = savedRead; g_writeByte = savedWrite;
  g_ptWideRead = p0[0]; g_ptReadFail = p0[1]; g_ptMaxIdx = p0[2]; g_ptWideWritten = p0[3]; g_ptTagV3 = p0[4]; g_ptTagV4 = p0[5];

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
    const LONG sum = g_rtRebuilt + g_rtFallback + g_ptWideRead + g_ptReadFail + g_ptWideWritten + g_ptTagV3 + g_ptTagV4;
    if (sum == last) continue;
    last = sum;
    Log("w8192 counters: routing graph %ld x %ld chunks, rebuilt %ld (above 16383: %ld), fallback %ld; paint wide tiles read %ld (largest index %ld), read fails %ld, tags written v3 %ld v4 %ld, wide tiles written %ld",
        g_rtW, g_rtH, g_rtRebuilt, g_rtHigh, g_rtFallback, g_ptWideRead, g_ptMaxIdx, g_ptReadFail, g_ptTagV3, g_ptTagV4, g_ptWideWritten);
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
  if (stamp != kHostStamp || size != kHostSize) {
    Log("w8192: SKIP not TS3W.exe Steam 1.67 (link stamp 0x%08lX, image size 0x%08lX); Routing=%d and PaintIndex=%d not installed, EA 1.69 is not mapped", stamp, size, routing, paint);
    return;
  }
  if (!SelfCheck()) { Log("w8192: SKIP self-check failed; Routing=%d and PaintIndex=%d not installed", routing, paint); return; }
  int done = 0;
  if (routing) {
    // R7: sims3-modernization's PortalFlagRefs replaces 11 bytes at 0x82A1CF, which cover R7. Read its switch from its
    // ini next to us, so the answer does not depend on which module loads first; a jump already there counts too.
    const char* down[7] = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
    char modIni[MAX_PATH]; strncpy(modIni, ini, MAX_PATH - 1); modIni[MAX_PATH - 1] = 0;
    char* slash = strrchr(modIni, '\\');
    if (slash && slash + 16 < modIni + MAX_PATH) strcpy(slash + 1, "ts3native.ini");
    if (GetPrivateProfileIntA("EaCrashFixes", "PortalFlagRefs", 0, modIni))
      down[6] = "ts3native.ini [EaCrashFixes] PortalFlagRefs=1 owns 0x0082A1CF..0x0082A1D9; its stub keeps the 14-bit decode";
    else if (Readable(0x0082A1CF, 1) && *(const BYTE*)(DWORD_PTR)0x0082A1CF == 0xE9)
      down[6] = "a jump is already at 0x0082A1CF (another module owns the site)";
    else if (Match(&g_route[6], (const BYTE*)(DWORD_PTR)g_route[6].addr))
      down[6] = "bytes differ at R7 only; R1-R6 do not depend on it";
    done += InstallGroup("Routing", g_route, 7, down);
  }
  if (paint) {
    for (int i = 5; i < 7; i++) Rel32(g_paint[i].want + 4, g_paint[i].addr, (DWORD_PTR)0x004DDA90);  // the call the wrapper takes over
    done += InstallGroup("PaintIndex", g_paint, 7, NULL);
  }
  if (done) { HANDLE t = CreateThread(NULL, 0, Counters, NULL, 0, NULL); if (t) CloseHandle(t); }
}
