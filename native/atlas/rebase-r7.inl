// Live rebase R-7 (docs/022 §8.8.13, docs/038 §7.4), included by rebase.cpp before rebase-p3.inl. [Rebase] CellKeys=0
// (default off; needs Enable=1).
//
// A terrain cell's x / z (+4 / +8, metres) is both a world position (TerrainChunk_BuildHeightFieldShape 0xC83D00 passes
// it to the road network queries) and the instance of the cell's resources (z << 16) + x. S moves the x / z with a
// slide (holder "terrain cell" in pass T); I-patches at every play-time key build replace the x / z by the cell's
// source values from a side table, so the resources keep their keys. Sites [verified, capstone on the Steam 1.67 copy,
// 2026-11-26]: every play-time key build that reads a cell of the owner's cell vector +0xB0 / +0xB4 (owner vtable
// 0x107A664, ctor 0xC82330 from world init 0xC622D0):
//   A 0xC8035E  0xC80300 (caller 0xB893FB): z -> eax, x -> esi, then (z << 16) + x + (0x10000 << 32), type 0xAE39399F
//   B 0xC83D70  0xC83D00: eax:edx (EA's level part from 0xF7EB40) += z << 16, then + x (resume 0xC83D7F with ecx = x),
//               type 0xAE39399F; bytes 0xC83D78..0xC83D7E stay in place, dead behind the jmp
//   C 0xC7ED34  0xC7ECE0 (vtable slot; walks the cell vector, writes the cell's 0xB2D882 resource to a package): z -> edx, x -> eax
//   D 0xC7F8CA  0xC7F750 (cell = first argument): z -> ecx, x -> edx, key builder 0xC321B0 (0xB2D882, group 5)
//   E 0xC7F997  0xC7F750: z -> eax, x -> ecx, key builder 0xC32110 (0xB2D882)
//   F 0xC8489D  0xC845C0 (walks the cell vector): z -> eax, x -> ecx, key builder 0xC321B0 (0xB2D882, group 7)
//   G 0xC82762  0xC825F0 (cell = esi): z -> edx, x -> eax from the function's stack copies of +8 / +4 (0xC82634 /
//               0xC82631, not written again before 0xC82762, no branch back), key builder 0xC321B0 (0xB2D882, group 5)
// Not R-7 [verified]: 0xC2EDF2 (world-init loop over a different list, owner +0xAC, x at +0, once per load), 0xC274A0
// and 0xC24100..0xC29AE0 (world-builder and paint layers: x / z of other structures at +8 / +0xC), 0xC302D0..0xC317E0,
// 0xC60240, 0x67DCC0..0x67EE90 (type plumbing, no key build), 0xC64ED0 (lists every 0xAE39399F key at save).
// Cell layout (built only in world load, 0xC815E0 <- 0xC85360 <- 0xC622D0 <- 0xC6CF80, docs/022 §8.8.13.1): +4 / +8 x / z,
// +0x14 / +0x18 size, +0xC / +0x10 centre (key at 0xC82E6B, lookups 0xC2A470), +0x40..+0x4C rect. R-7 shifts +4 / +8 only.
//
// Patch: one locked 8-byte write per site (E9 rel32 + NOPs to the site length + the original bytes after it), all sites
// or none: every site's bytes are compared first; a write that loses a race rolls back the sites written before it.
// Stub: pushfd, pushad, push site, push &image, call R7Site (stdcall, edits the saved registers), popad, popfd, jmp to
// the end of the site. Registers and flags other than the site's outputs come back as they were.
// Side table: cell -> source x / z and the x / z we last wrote. A key build uses the source only while the cell still
// holds what we wrote (a cell changed by anything else keeps EA's key and counts as stale). Inserted on the sim thread
// before the first write of a run (entry filled first, cell published last); cleared at world load and world quit.
// Pass T runs on the main thread only (never in the sim-thread fallback), like the key builds we saw [inferred].

static bool Readable(DWORD addr, SIZE_T n);
static void Chk(bool ok, const char* what);

static int g_cellKeys;                     // [Rebase] CellKeys
static LONG g_r7On;                        // every site installed
static volatile DWORD g_r7Owner;           // last cell owner seen at sites A / B
#define kCellOwnerVt ATLAS_A(0x0107A664)
static volatile LONG g_r7Calls[8], g_r7Src, g_r7Stale, g_r7OwnerSeen, g_r7Refused;   // g_r7Shifted: rebase.cpp  // counters (plain adds at the sites)

enum { RI_EDI, RI_ESI, RI_EBP, RI_ESP, RI_EBX, RI_EDX, RI_ECX, RI_EAX, RI_NONE = 0xFF };
struct R7SiteDef { DWORD a; BYTE len, n; BYTE b[16]; BYTE cell, owner, zr, xr, sum; const char* what; };
static const R7SiteDef kR7[] = {
  { 0x00C8035E, 6, 8, { 0x8B, 0x46, 0x08, 0x8B, 0x76, 0x04, 0x33, 0xDB }, RI_ESI, RI_EBX, RI_EAX, RI_ESI, 0, "A 0xAE39399F key in 0xC80300" },
  { 0x00C83D70, 15, 15, { 0x8B, 0x4E, 0x08, 0xC1, 0xE1, 0x10, 0x33, 0xDB, 0x03, 0xC1, 0x8B, 0x4E, 0x04, 0x13, 0xD3 }, RI_ESI, RI_EDI, RI_NONE, RI_NONE, 1, "B 0xAE39399F key in 0xC83D00" },
  { 0x00C7ED34, 6, 8, { 0x8B, 0x56, 0x08, 0x8B, 0x46, 0x04, 0x6A, 0x05 }, RI_ESI, RI_NONE, RI_EDX, RI_EAX, 0, "C 0xB2D882 key in 0xC7ECE0 (package writer)" },
  { 0x00C7F8CA, 6, 8, { 0x8B, 0x4F, 0x08, 0x8B, 0x57, 0x04, 0x6A, 0x05 }, RI_EDI, RI_NONE, RI_ECX, RI_EDX, 0, "D 0xB2D882 key in 0xC7F750" },
  { 0x00C7F997, 6, 8, { 0x8B, 0x47, 0x08, 0x8B, 0x4F, 0x04, 0x6A, 0x01 }, RI_EDI, RI_NONE, RI_EAX, RI_ECX, 0, "E 0xB2D882 key in 0xC7F750" },
  { 0x00C8489D, 6, 8, { 0x8B, 0x46, 0x08, 0x8B, 0x4E, 0x04, 0x6A, 0x07 }, RI_ESI, RI_NONE, RI_EAX, RI_ECX, 0, "F 0xB2D882 key in 0xC845C0" },
  { 0x00C82762, 8, 8, { 0x8B, 0x54, 0x24, 0x38, 0x8B, 0x44, 0x24, 0x20 }, RI_ESI, RI_NONE, RI_EDX, RI_EAX, 0, "G 0xB2D882 key in 0xC825F0" },
  // R-8 (rebase-tt.inl, only with TerrainSlide=1): the centre copies [esp+0x24] / [esp+0x2C] (taken at 0xC82645 /
  // 0xC82649, not written again before the site, no branch into its bytes [verified]) minus the terrain shift
  { 0x00C82E6B, 8, 8, { 0x8B, 0x4C, 0x24, 0x24, 0x8B, 0x54, 0x24, 0x2C }, RI_NONE, RI_NONE, RI_ECX, RI_EDX, 2, "H 0xB2D882 key from the cell centre in 0xC825F0 (R-8)" },
};
static const int kR7N = 7;                 // the R-7 sites A..G; kR7[7] is R-8's site H
static int g_r7Sites = kR7N;               // sites installed: 8 with TerrainSlide=1

// ---- side table ----

struct R7Ent { volatile DWORD cell; int sx, sz, nx, nz; };
static const int kR7Bits = 14, kR7Cap = 1 << kR7Bits;
static R7Ent* g_r7Tab; static volatile LONG g_r7N;
static DWORD R7Hash(DWORD c) { return ((c >> 4) * 2654435761u) >> (32 - kR7Bits); }
static R7Ent* R7Find(DWORD cell) {
  if (!g_r7Tab || !g_r7N) return NULL;
  for (DWORD i = R7Hash(cell), k = 0; k < (DWORD)kR7Cap; k++, i = (i + 1) & (kR7Cap - 1)) {
    DWORD c = g_r7Tab[i].cell;
    if (c == cell) return &g_r7Tab[i];
    if (!c) return NULL;
  }
  return NULL;
}
// 1 added or present, 0 full / no memory. Sim thread, before the run writes anything.
static int R7Add(DWORD cell, int x, int z) {
  if (!g_r7Tab) { g_r7Tab = (R7Ent*)VirtualAlloc(NULL, sizeof(R7Ent) * kR7Cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (!g_r7Tab) return 0; }
  if (R7Find(cell)) return 1;
  if (g_r7N >= kR7Cap * 3 / 4) return 0;
  for (DWORD i = R7Hash(cell);; i = (i + 1) & (kR7Cap - 1)) {
    if (g_r7Tab[i].cell) continue;
    g_r7Tab[i].sx = g_r7Tab[i].nx = x; g_r7Tab[i].sz = g_r7Tab[i].nz = z;
    InterlockedExchange((volatile LONG*)&g_r7Tab[i].cell, (LONG)cell);   // published last
    InterlockedIncrement(&g_r7N);
    return 1;
  }
}
// after we wrote the cell's x / z (Apply, rollback)
static void R7Moved(DWORD cell) { R7Ent* e = R7Find(cell); if (e) { e->nx = (int)RD(cell + 4); e->nz = (int)RD(cell + 8); } }
static void R7Reset(const char* why) {
  if (g_r7N) Log("R-7: side table cleared at %s (%ld cells)", why, g_r7N);
  InterlockedExchange(&g_r7N, 0);
  if (g_r7Tab) memset(g_r7Tab, 0, sizeof(R7Ent) * kR7Cap);
  g_r7Owner = 0;
}
// the x / z a key build uses: the source while the cell holds what we wrote, else the cell's own
static void R7Src(DWORD cell, int* x, int* z) {
  *x = (int)RD(cell + 4); *z = (int)RD(cell + 8);
  R7Ent* e = R7Find(cell);
  if (!e) return;
  if (*x != e->nx || *z != e->nz) { g_r7Stale++; return; }
  if (*x != e->sx || *z != e->sz) g_r7Src++;
  *x = e->sx; *z = e->sz;
}

// ---- the site body: edits the pushad image (edi esi ebp esp ebx edx ecx eax) ----

static void __stdcall R7Site(DWORD* img, int site) {
  const R7SiteDef& s = kR7[site];
  g_r7Calls[site]++;
  if (s.sum == 2) {   // H: the stack copies of the centre minus the terrain shift (esp of the site = pushad image + 4)
    const DWORD sp = img[RI_ESP] + 4;
    if (g_ttShift[0] || g_ttShift[1]) g_r7Src++;
    img[RI_ECX] = RD(sp + 0x24) - (DWORD)g_ttShift[1]; img[RI_EDX] = RD(sp + 0x2C) - (DWORD)g_ttShift[0];
    return;
  }
  if (s.owner != RI_NONE && img[s.owner] != g_r7Owner) { g_r7Owner = img[s.owner]; g_r7OwnerSeen++; }
  int x, z; R7Src(img[s.cell], &x, &z);
  if (s.sum) {   // B: eax:edx += (u32)(z << 16); ebx = 0; ecx = x (0xC83D7F adds it)
    u64 v = ((u64)img[RI_EDX] << 32 | img[RI_EAX]) + (DWORD)((DWORD)z << 16);
    img[RI_EAX] = (DWORD)v; img[RI_EDX] = (DWORD)(v >> 32); img[RI_EBX] = 0; img[RI_ECX] = (DWORD)x;
  } else { img[s.zr] = (DWORD)z; img[s.xr] = (DWORD)x; }
}

// stub for site `site` at s, resuming at `resume`; 24 bytes
static int R7Stub(BYTE* s, int site, DWORD resume) {
  int k = 0;
  s[k++] = 0x9C; s[k++] = 0x60;                                   // pushfd; pushad
  s[k++] = 0x6A; s[k++] = (BYTE)site;                             // push site
  s[k++] = 0x8D; s[k++] = 0x44; s[k++] = 0x24; s[k++] = 0x04;     // lea eax, [esp + 4] (the image)
  s[k++] = 0x50;                                                  // push eax
  s[k] = 0xE8; *(LONG*)(s + k + 1) = (LONG)((DWORD_PTR)R7Site - ((DWORD_PTR)s + k + 5)); k += 5;
  s[k++] = 0x61; s[k++] = 0x9D;                                   // popad; popfd
  s[k] = 0xE9; *(LONG*)(s + k + 1) = (LONG)(resume - ((DWORD)(DWORD_PTR)s + k + 5)); k += 5;
  return k;
}
// one locked 8-byte write: `want` (n >= 8 bytes compared) -> jmp stub + NOPs to len + the rest. 1 written, 0 bytes
// differ or the write lost a race, -1 protection
static int R7Write(DWORD at, const BYTE* want, int n, int len, const BYTE* stub, LONGLONG* orig) {
  if (memcmp((const void*)(DWORD_PTR)at, want, n)) return 0;
  BYTE nb[8]; memcpy(nb, want, 8);
  nb[0] = 0xE9; *(LONG*)(nb + 1) = (LONG)((DWORD)(DWORD_PTR)stub - (at + 5));
  for (int i = 5; i < len && i < 8; i++) nb[i] = 0x90;
  DWORD old;
  if (!VirtualProtect((void*)(DWORD_PTR)at, 8, PAGE_EXECUTE_READWRITE, &old)) return -1;
  LONGLONG o, nw; memcpy(&o, want, 8); memcpy(&nw, nb, 8);
  LONGLONG was = InterlockedCompareExchange64((volatile LONGLONG*)(DWORD_PTR)at, nw, o);
  VirtualProtect((void*)(DWORD_PTR)at, 8, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)at, 8);
  if (was != o) return 0;
  *orig = o;
  return 1;
}
static void R7Unwrite(DWORD at, const BYTE* stub, LONGLONG orig) {
  BYTE nb[8]; memcpy(nb, (const void*)(DWORD_PTR)at, 8);
  if (nb[0] != 0xE9 || *(LONG*)(nb + 1) != (LONG)((DWORD)(DWORD_PTR)stub - (at + 5))) return;   // not ours any more
  DWORD old; LONGLONG cur; memcpy(&cur, nb, 8);
  if (!VirtualProtect((void*)(DWORD_PTR)at, 8, PAGE_EXECUTE_READWRITE, &old)) return;
  InterlockedCompareExchange64((volatile LONGLONG*)(DWORD_PTR)at, orig, cur);
  VirtualProtect((void*)(DWORD_PTR)at, 8, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)at, 8);
}
// Safe point for the writes (docs/022 §8.8.13): every other thread of the process is suspended and none has its EIP
// inside a site's first 8 bytes past the first byte (there it would resume in the middle of our jmp or skip an EA
// instruction behind the NOPs); EIP on the first byte runs our jmp, past byte 8 EA's own bytes. Between the snapshot
// and the resume only syscalls run here (no heap, no log): a held thread may own the heap or the CRT lock.
// shortcut: a thread created after the snapshot is not held; it starts in ntdll, far from the terrain code.
static const int kR7HoldCap = 1024;
static HANDLE g_r7Held[kR7HoldCap];
static int g_r7HeldN;
static DWORD g_r7HoldTries, g_r7HoldHits, g_r7HoldThreads, g_r7HitEip;   // last install: for its log line
static void R7Resume() { for (int i = g_r7HeldN - 1; i >= 0; i--) { ResumeThread(g_r7Held[i]); CloseHandle(g_r7Held[i]); } g_r7HeldN = 0; }
// 1 every other thread held, none inside a site; 0 a thread was inside (resumed, retry); -1 no snapshot / too many
// threads / a context unreadable (resumed, refuse)
static int R7HoldOnce(const DWORD* addr) {
  g_r7HeldN = 0;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE) return -1;
  const DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId();
  THREADENTRY32 te; te.dwSize = sizeof te;
  int rc = 1;
  for (BOOL more = Thread32First(snap, &te); more && rc == 1; te.dwSize = sizeof te, more = Thread32Next(snap, &te)) {
    if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
    HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
    if (!h) continue;                                             // ended since the snapshot
    if (SuspendThread(h) == (DWORD)-1) { CloseHandle(h); continue; }
    if (g_r7HeldN == kR7HoldCap) { ResumeThread(h); CloseHandle(h); rc = -1; break; }
    g_r7Held[g_r7HeldN++] = h;
    CONTEXT cx; memset(&cx, 0, sizeof cx); cx.ContextFlags = CONTEXT_CONTROL;   // waits until the suspension took
    if (!GetThreadContext(h, &cx)) {
      DWORD code = 0;
      if (GetExitCodeThread(h, &code) && code != STILL_ACTIVE) continue;   // ended while we looked: nothing to run
      rc = -1; break;
    }
    for (int i = 0; i < g_r7Sites; i++) if (cx.Eip > addr[i] && cx.Eip < addr[i] + 8) { g_r7HitEip = cx.Eip; rc = 0; break; }
  }
  CloseHandle(snap);
  if (rc != 1) R7Resume();
  return rc;
}
// up to `tries` holds, 2 ms apart; 1 held (call R7Resume after the writes), 0 always a thread inside, -1 refused
static int R7Hold(const DWORD* addr, int tries) {
  g_r7HoldTries = g_r7HoldHits = g_r7HoldThreads = 0; g_r7HitEip = 0;
  for (int t = 0; t < tries; t++) {
    g_r7HoldTries++;
    const int r = R7HoldOnce(addr);
    if (r == 1) { g_r7HoldThreads = (DWORD)g_r7HeldN; return 1; }
    if (r < 0) return -1;
    g_r7HoldHits++;
    Sleep(2);
  }
  return 0;
}

// all sites or none; addr[i] = where site i sits (the game's own address, or a fake in the self-check).
// 1 installed; 0 refused (*why names it, nothing left written)
static int R7InstallAt(const R7SiteDef* def, const DWORD* addr, BYTE* stubs, const char** why, int* bad, bool log) {
  *why = ""; *bad = -1;
  for (int i = 0; i < g_r7Sites; i++) {
    if (!Readable(addr[i], def[i].n)) { *why = "r7-unreadable"; *bad = i; return 0; }
    if (memcmp((const void*)(DWORD_PTR)addr[i], def[i].b, def[i].n)) { *why = "r7-bytes-differ"; *bad = i; return 0; }
  }
  for (int i = 0; i < g_r7Sites; i++) R7Stub(stubs + 32 * i, i, addr[i] + def[i].len);
  FlushInstructionCache(GetCurrentProcess(), stubs, 32 * g_r7Sites);
  const int held = R7Hold(addr, 500);
  if (held != 1) { *why = held == 0 ? "r7-thread-inside" : "r7-hold"; return 0; }
  LONGLONG orig[8];
  int done = g_r7Sites;
  for (int i = 0; i < g_r7Sites && done == g_r7Sites; i++) {
    int w = R7Write(addr[i], def[i].b, def[i].n, def[i].len, stubs + 32 * i, &orig[i]);
    if (w == 1) continue;
    *why = w == 0 ? "r7-write-race" : "r7-protect"; *bad = i; done = i;
    for (int j = i - 1; j >= 0; j--) R7Unwrite(addr[j], stubs + 32 * j, orig[j]);
  }
  R7Resume();
  if (log) {
    Log("R-7 safe point: %lu other threads held, none inside a site, after %lu tries (%lu with a thread inside, last EIP 0x%08lX)",
        g_r7HoldThreads, g_r7HoldTries, g_r7HoldHits, g_r7HitEip);
    for (int i = 0; i < done; i++) Log(done == g_r7Sites ? "R-7 site 0x%06X on (%s, %d bytes, resume 0x%06X)" : "R-7 site 0x%06X rolled back (%s)",
                                         addr[i], def[i].what, def[i].len, addr[i] + def[i].len);
  }
  return done == g_r7Sites;
}
static void R7Install() {
  if (!g_cellKeys) { Log("R-7 off (CellKeys=0): terrain cells not shifted, key sites untouched"); return; }
  BYTE* stubs = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (!stubs) { g_r7Refused++; Log("R-7 REFUSED r7-memory: no stub page; nothing written"); return; }
  DWORD addr[16]; for (int i = 0; i < g_r7Sites; i++) addr[i] = ATLAS_A(kR7[i].a);   // no operand bytes: the Steam shape is EA's too
  const char* why; int bad;
  if (!R7InstallAt(kR7, addr, stubs, &why, &bad, true)) {
    g_r7Refused++; VirtualFree(stubs, 0, MEM_RELEASE);
    if (bad < 0) Log("R-7 REFUSED %s: %lu tries, %lu with a thread inside a site (last EIP 0x%08lX), %lu threads; nothing written, terrain cells not shifted",
                     why, g_r7HoldTries, g_r7HoldHits, g_r7HitEip, (DWORD)g_r7HeldN);
    else Log("R-7 REFUSED %s at site %s (0x%06X); nothing left written, terrain cells not shifted", why, kR7[bad].what, kR7[bad].a);
    return;
  }
  g_r7On = 1;
  Log("R-7 on: %d/%d key sites, side table %d cells", g_r7Sites, g_r7Sites, kR7Cap * 3 / 4);
}

// ---- cells: the owner's cell vector +0xB0 / +0xB4 ----

// owner from the key builds (0 = none seen yet). n cells, -1 owner shape, -2 cell unreadable, -3 out full
static int EnumCells(DWORD owner, Item* out, int cap) {
  if (!owner || !Readable(owner, 0xC0) || RD(owner) != kCellOwnerVt) return -1;
  DWORD b = RD(owner + 0xB0), e = RD(owner + 0xB4);
  if (e < b || (e - b) % 4 || (e - b) / 4 > (DWORD)(kR7Cap * 3 / 4) || (e > b && !Readable(b, e - b))) return -1;
  int n = 0;
  for (DWORD q = b; q < e; q += 4) {
    DWORD c = RD(q);
    if (!c || !Readable(c, 0xE0)) return -2;
    if (out) { if (n >= cap) return -3; out[n].p = c; out[n].a = 0; out[n].id = (q - b) / 4; out[n].holder = H_CELL; }
    n++;
  }
  return n;
}
static const char* R7CellWhy(int rc) { return rc == -1 ? "r7-owner-shape" : rc == -2 ? "r7-cell-unreadable" : "r7-list-changed"; }
static void R7Counters(const char* when) {
  Log("R-7 counters at %s: key builds A %ld B %ld C %ld D %ld E %ld F %ld G %ld, source keys used %ld, stale %ld, owners seen %ld, cells shifted %ld, side table %ld, refused %ld",
      when, g_r7Calls[0], g_r7Calls[1], g_r7Calls[2], g_r7Calls[3], g_r7Calls[4], g_r7Calls[5], g_r7Calls[6], g_r7Src, g_r7Stale, g_r7OwnerSeen, g_r7Shifted, g_r7N, g_r7Refused);
}

// ---- offline self-check ----

static DWORD g_execCode;
// r: eax ecx edx ebx esi edi ebp eflags; runs g_execCode with them and reads them back
static __declspec(naked) void __cdecl R7Exec(DWORD* /*r*/) {
  __asm {
    push ebp
    push ebx
    push esi
    push edi
    mov edi, [esp + 20]
    push edi
    push dword ptr [edi + 28]
    popfd
    mov eax, [edi + 0]
    mov ecx, [edi + 4]
    mov edx, [edi + 8]
    mov ebx, [edi + 12]
    mov esi, [edi + 16]
    mov ebp, [edi + 24]
    mov edi, [edi + 20]
    call dword ptr [g_execCode]
    pushfd
    push edi
    mov edi, [esp + 8]
    mov [edi + 0], eax
    mov [edi + 4], ecx
    mov [edi + 8], edx
    mov [edi + 12], ebx
    mov [edi + 16], esi
    mov [edi + 24], ebp
    pop eax
    mov [edi + 20], eax
    pop eax
    mov [edi + 28], eax
    add esp, 4
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret
  }
}
static const int kRx[8] = { RI_EAX, RI_ECX, RI_EDX, RI_EBX, RI_ESI, RI_EDI, RI_EBP, -1 };   // R7Exec slot -> image index
static int ExecSlot(int ri) { for (int i = 0; i < 7; i++) if (kRx[i] == ri) return i; return -1; }

static void SelfCheckR7() {
  int savedOn = g_r7On; DWORD savedOwner = g_r7Owner; LONG savedN = g_r7N; R7Ent* savedTab = g_r7Tab;
  g_r7Tab = NULL; g_r7N = 0;
  // side table
  BYTE* cell = (BYTE*)_aligned_malloc(0x100, 16); memset(cell, 0, 0x100);
  DWORD c = (DWORD)(DWORD_PTR)cell; RD(c + 4) = 1024; RD(c + 8) = 2048;
  int x, z; R7Src(c, &x, &z); Chk(x == 1024 && z == 2048, "r7: no entry = the cell's own x / z");
  Chk(R7Add(c, 1024, 2048) == 1 && R7Find(c) && g_r7N == 1, "r7: entry added");
  RD(c + 4) = 1024 + 64; R7Moved(c); R7Src(c, &x, &z); Chk(x == 1024 && z == 2048, "r7: shifted cell gives its source");
  RD(c + 4) = 7; R7Src(c, &x, &z); Chk(x == 7 && z == 2048, "r7: cell changed by someone else keeps its own (stale)");
  RD(c + 4) = 1024; R7Moved(c); R7Src(c, &x, &z); Chk(x == 1024 && z == 2048, "r7: back home = source");
  Chk(R7Add(c, 5, 5) == 1 && R7Find(c)->sx == 1024, "r7: second add keeps the first source");
  // fake owner and cell vector
  BYTE* own = (BYTE*)_aligned_malloc(0x100, 16); memset(own, 0, 0x100);
  DWORD vec[3] = { c, c, c }; DWORD o = (DWORD)(DWORD_PTR)own;
  RD(o) = kCellOwnerVt; RD(o + 0xB0) = (DWORD)(DWORD_PTR)vec; RD(o + 0xB4) = (DWORD)(DWORD_PTR)(vec + 3);
  Item ci[4]; Chk(EnumCells(o, NULL, 0) == 3 && EnumCells(o, ci, 4) == 3 && ci[2].holder == H_CELL && ci[2].id == 2, "r7: cells listed from the owner");
  Chk(EnumCells(o, ci, 2) == -3, "r7: list overflow");
  RD(o) = 0x1234; Chk(EnumCells(o, NULL, 0) == -1, "r7: wrong owner vtable refused"); RD(o) = kCellOwnerVt;
  Chk(EnumCells(0, NULL, 0) == -1, "r7: no owner");
  { SlotRef s[kMaxSlots]; Chk(Slots(ci[0], s) == 2 && s[0].isInt && s[1].isInt && s[0].addr == c + 4 && s[1].addr == c + 8 && KeyF(s[0]) == 1024.0f, "r7: cell slots +4 / +8, integer key");
    Win w = { 0.0f, 4096.0f, 0.0f, 4096.0f }; LONG sh = g_r7Shifted;
    Chk(Apply(ci[0], w, 32.0f, -64.0f) == 1 && (int)RD(c + 4) == 1056 && (int)RD(c + 8) == 1984 && g_r7Shifted == sh + 1, "r7: Apply shifts the integers");
    R7Src(c, &x, &z); Chk(x == 1024 && z == 2048, "r7: source after Apply");
    Apply(ci[0], w, -32.0f, 64.0f); Chk((int)RD(c + 4) == 1024 && (int)RD(c + 8) == 2048, "r7: and back"); }
  // every site: the stub gives the source x / z in the site's registers, the rest (and the flags) as they were
  BYTE* code = (BYTE*)VirtualAlloc(NULL, 4096 * 2, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (code) {
    BYTE* stubs = code + 4096; DWORD addr[16];
    // fake site i: the site bytes up to its end, then ret (the defs compared at install say so)
    R7SiteDef fk[16]; memcpy(fk, kR7, sizeof kR7);
    for (int i = 0; i < kR7N; i++) {
      for (int k = fk[i].len; k < 16; k++) fk[i].b[k] = k == fk[i].len ? 0xC3 : 0x90;
      if (fk[i].n < fk[i].len + 1) fk[i].n = (BYTE)(fk[i].len + 1);
      BYTE* f = code + 64 * i; memcpy(f, fk[i].b, 16); addr[i] = (DWORD)(DWORD_PTR)f;
    }
    // vanilla runs (all but G, which reads its own stack copies) on a cell at x 1280, z 2560: EA's code is the reference
    RD(c + 4) = 1280; RD(c + 8) = 2560;
    DWORD in[8] = { 0x11111111, 0x22222222, 0x33333333, 0x44444444, 0x55555555, 0x66666666, 0x77777777, 0x202 };
    DWORD van[8][8];
    for (int i = 0; i < kR7N; i++) {
      memcpy(van[i], in, sizeof in); van[i][ExecSlot(fk[i].cell)] = c;
      if (fk[i].sum) { van[i][0] = 0xFFFF8000; van[i][2] = 0x00010000; }   // level part with a carry out of eax
      if (i == 6) { van[i][ExecSlot(RI_EDX)] = 2560; van[i][ExecSlot(RI_EAX)] = 1280; continue; }   // G: z -> edx, x -> eax
      g_execCode = addr[i]; R7Exec(van[i]);
    }
    Chk(van[0][0] == 2560 && van[0][4] == 1280 && van[0][3] == in[3], "r7 A vanilla: z -> eax, x -> esi");
    Chk(van[1][0] == (DWORD)(0xFFFF8000u + (2560u << 16)) && van[1][2] == 0x00010000 + 1 && van[1][3] == 0 && van[1][1] == 1280, "r7 B vanilla: level + z << 16 with carry, ecx = x, ebx = 0");
    Chk(van[2][2] == 2560 && van[2][0] == 1280 && van[3][1] == 2560 && van[3][2] == 1280 && van[4][0] == 2560 && van[4][1] == 1280 && van[5][0] == 2560 && van[5][1] == 1280,
        "r7 C-F vanilla: z / x registers");
    // patch the fakes, then run: no entry = vanilla; a shifted cell with its entry = vanilla at the source
    const char* why; int bad;
    // safe point: a thread parked (never started) with its EIP inside fake site A refuses the install, nothing written;
    // on the site's first byte or at its byte 8 it does not
    { HANDLE t = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)(void*)Sleep, (LPVOID)(DWORD_PTR)INFINITE, CREATE_SUSPENDED, NULL);
      CONTEXT cx; memset(&cx, 0, sizeof cx); cx.ContextFlags = CONTEXT_CONTROL;
      bool got = t && GetThreadContext(t, &cx); const DWORD eip0 = cx.Eip; int rIn = 9, r0 = 9, r8 = 9;
      if (got) { cx.Eip = addr[0] + 3; if (SetThreadContext(t, &cx)) { rIn = R7Hold(addr, 3); if (rIn == 1) R7Resume(); } }
      Chk(rIn == 0 && g_r7HoldTries == 3 && g_r7HoldHits == 3 && g_r7HitEip == addr[0] + 3, "r7 safe point: a thread inside a site is never held for the writes");
      Chk(rIn != 0 || R7InstallAt(fk, addr, stubs, &why, &bad, false) == 0 && !strcmp(why, "r7-thread-inside") && !memcmp(code, fk[0].b, fk[0].n),
          "r7 safe point: install refused, site bytes untouched");
      if (got) { cx.Eip = addr[0]; if (SetThreadContext(t, &cx)) { r0 = R7Hold(addr, 3); if (r0 == 1) R7Resume(); } }
      if (got) { cx.Eip = addr[0] + 8; if (SetThreadContext(t, &cx)) { r8 = R7Hold(addr, 3); if (r8 == 1) R7Resume(); } }
      Chk(r0 == 1 && r8 == 1 && g_r7HoldThreads >= 1 && g_r7HeldN == 0, "r7 safe point: EIP on the site start or past byte 8 is held, all resumed");
      if (got) { cx.Eip = eip0; SetThreadContext(t, &cx); }
      if (t) { TerminateThread(t, 0); WaitForSingleObject(t, 1000); CloseHandle(t); } }
    Chk(R7InstallAt(fk, addr, stubs, &why, &bad, false) == 1, "r7: fake sites patched");
    Chk(*(BYTE*)(DWORD_PTR)addr[0] == 0xE9 && *(BYTE*)(DWORD_PTR)(addr[0] + 5) == 0x90 && *(BYTE*)(DWORD_PTR)(addr[0] + 6) == 0xC3, "r7: jmp, NOP to the site end, the bytes after left");
    Chk(*(BYTE*)(DWORD_PTR)(addr[1] + 8) == 0x03, "r7: site B bytes past the 8-byte write left in place");
    InterlockedExchange(&g_r7N, 0); memset(g_r7Tab, 0, sizeof(R7Ent) * kR7Cap);
    LONG src0 = g_r7Src;
    for (int pass = 0; pass < 2; pass++) {
      if (pass == 1) { R7Add(c, 1280, 2560); RD(c + 4) = (DWORD)(1280 - 2048); RD(c + 8) = 2560 + 96; R7Moved(c); }
      for (int i = 0; i < kR7N; i++) {
        DWORD r[8]; memcpy(r, in, sizeof r); r[ExecSlot(fk[i].cell)] = c;
        if (fk[i].sum) { r[0] = 0xFFFF8000; r[2] = 0x00010000; }
        g_execCode = addr[i]; R7Exec(r);
        // B's flags are dead at its resume (0xC83D7F add writes every arithmetic flag): not compared
        bool same = !memcmp(r, van[i], 28) && (fk[i].sum || ((r[7] ^ van[i][7]) & 0x8D5) == 0);
        char what[96]; _snprintf(what, sizeof what, "r7 site %c %s: registers and flags as EA's code", 'A' + i, pass ? "shifted cell" : "no entry"); what[95] = 0;
        Chk(same, what);
      }
    }
    Chk(g_r7Calls[0] == 2 && g_r7Calls[6] == 2 && g_r7Src - src0 == kR7N && g_r7OwnerSeen >= 1, "r7: site counters");
    // refusal: one differing byte leaves every fake untouched
    for (int i = 0; i < kR7N; i++) memcpy(code + 64 * i, fk[i].b, 16);
    code[64 * 3 + 1] ^= 0xFF;
    Chk(R7InstallAt(fk, addr, stubs, &why, &bad, false) == 0 && bad == 3 && !strcmp(why, "r7-bytes-differ"), "r7: differing bytes refused");
    bool untouched = true; for (int i = 0; i < kR7N; i++) if (i != 3 && memcmp(code + 64 * i, fk[i].b, fk[i].n)) untouched = false;
    Chk(untouched, "r7: nothing written on a refusal");
    code[64 * 3 + 1] ^= 0xFF;
    { LONGLONG o0; Chk(R7Write(addr[0], fk[0].b, fk[0].n, fk[0].len, stubs, &o0) == 1 && code[0] == 0xE9, "r7: single write");
      R7Unwrite(addr[0], stubs, o0); Chk(!memcmp(code, fk[0].b, fk[0].n), "r7: rollback restores the bytes"); }
    VirtualFree(code, 0, MEM_RELEASE);
  } else Chk(false, "r7: no executable page for the site check");
  memset((void*)g_r7Calls, 0, sizeof g_r7Calls); g_r7Src = g_r7Stale = g_r7OwnerSeen = g_r7Shifted = 0;
  if (g_r7Tab) VirtualFree(g_r7Tab, 0, MEM_RELEASE);
  g_r7Tab = savedTab; g_r7N = savedN; g_r7On = savedOn; g_r7Owner = savedOwner;
  _aligned_free(cell); _aligned_free(own);
}
