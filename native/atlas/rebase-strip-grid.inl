// Live rebase R-9, the grid half (docs/022 §8.8.16), included by rebase-strip.inl: the paint header records, the type map
// rows and the blend tiles of the entered strip, loaded EA's way from the region's own world file into a scratch
// TerrainData and moved into the live one.
//
// Load [verified, static, Steam 1.67]: the region file is opened read-only as the strip pack is, never registered (EA's
// readers take the first key of a type in the database they are given, 0x7D9060 via db vt+0x30, and instance 1 for the
// type map, so a registered region would shadow the main world). Scratch TD as EA allocates one: 0x4E3FB0(0xD4, 4, 0,
// tag, 0, 0, 0, 0) cdecl, ctor 0xC2CCD0, +0x1C = 1 (live), +0x1F = 0; then the 0xC2ECA0 sequence without its descriptor
// mesh loop: header 0xC2DC70(td; db, flag, 1, &ver) ret 0x10; reader context 0x7D76F0(ctx; db, flag); ver < 0xB: old
// blend 0xC29DB0(td; db, flag), else type map 0xC2C4D0(td; db, flag) and +0x1F = 1; blend 0xC29CE0(td; &ctx) ret 4;
// context dtor 0x7D7760 (0xC2EDB0..0xC2EF89). Released as 0xB96150 releases a TD: +4 = 1, vt[0](1) = 0xC2D700.
// flag = (WM+0x43 == 0), as 0xC62588 passes it.
//
// Move: by value for plain data, by swap for owned heap data (the live TD gets the scratch's pointer, the scratch gets
// the live one's and frees it when it is released at run end), so no allocator is mixed and a second swap is the exact
// undo. Positions are moved from the region's frame to the window's by whole metres (exact). Before anything moves the
// scratch must have the live TD's shape: one quantisation (TD+0x34, +0x10), the same cell size, type-map stride per
// region and blend tile grid, the same layer count and palette; else r9-grid-shape / r9-grid-quant.

struct R9Grid { int rx, rz; DWORD pkg, td; WORD ver; };
static R9Grid g_r9g[4]; static int g_r9gN;
static int g_r9gTest;   // self-check: the scratch TDs are fakes made by the check (no load, no release)

static DWORD R9TdNew() {
  DWORD td = ((DWORD(__cdecl*)(DWORD, DWORD, DWORD, const char*, DWORD, DWORD, DWORD, DWORD))(DWORD_PTR)ATLAS_A(0x004E3FB0))(0xD4, 4, 0, "Atlas/StripTD", 0, 0, 0, 0);
  if (!td) return 0;
  ((DWORD(__fastcall*)(P, P))(DWORD_PTR)ATLAS_A(0x00C2CCD0))((P)(DWORD_PTR)td, 0);
  return td;
}
static void R9TdRelease(DWORD td) { if (!td) return; RD(td + 4) = 1; ((DWORD(__fastcall*)(P, P, DWORD))(DWORD_PTR)R9V(td, 0))((P)(DWORD_PTR)td, 0, 1); }
// The region file of grid (rx, rz): <root>\InstalledWorlds\<Set>.world or <Set>_rXX_ZZ.world, root and set from the pack
// path <root>\ts3native\atlas\sets\<Set>\<Set>.strip.package (tools/strip-pack.ts checks every region is there).
static bool R9RegionPath(int rx, int rz, wchar_t* out) {
  wchar_t p[MAX_PATH]; wcscpy(p, g_r9Pack);
  wchar_t* f = wcsrchr(p, L'\\'); if (!f) return false;
  wchar_t set[64]; const wchar_t* dot = wcsstr(f + 1, L".strip.package"); if (!dot || dot - (f + 1) >= 64) return false;
  wcsncpy(set, f + 1, dot - (f + 1)); set[dot - (f + 1)] = 0;
  for (int up = 0; up < 4; up++) { *f = 0; f = wcsrchr(p, L'\\'); if (!f) return false; }   // <Set>, sets, atlas, ts3native
  *f = 0;
  if (!rx && !rz) _snwprintf(out, MAX_PATH, L"%s\\InstalledWorlds\\%s.world", p, set);
  else _snwprintf(out, MAX_PATH, L"%s\\InstalledWorlds\\%s_r%02d_%02d.world", p, set, rx, rz);
  out[MAX_PATH - 1] = 0;
  return true;
}
static int R9GridFlag() { const DWORD wm = RD(ATLAS_A(0x011ECBC4));   // WorldManager (rebase.cpp kWorldMgrPP)
  return wm && !*(volatile BYTE*)(DWORD_PTR)(wm + 0x43); }
// 1 loaded, 0 failed (logged)
static int R9GridLoad(R9Grid& g) {
  wchar_t path[MAX_PATH];
  if (!R9RegionPath(g.rx, g.rz, path)) { Log("R-9 grid: no region path from StripPack"); return 0; }
  g.pkg = R9PkgOpen(path);
  if (!g.pkg) { Log("R-9 grid: region file %ls not opened", path); return 0; }
  g.td = R9TdNew();
  if (!g.td) { Log("R-9 grid: scratch TerrainData not allocated"); return 0; }
  const DWORD td = g.td, db = g.pkg, flag = (DWORD)R9GridFlag();
  *(BYTE*)(DWORD_PTR)(td + 0x1C) = 1; *(BYTE*)(DWORD_PTR)(td + 0x1F) = 0;
  WORD ver = 0;
  typedef DWORD(__fastcall* H)(P, P, DWORD, DWORD, DWORD, WORD*);
  int ok = (BYTE)((H)(DWORD_PTR)ATLAS_A(0x00C2DC70))((P)(DWORD_PTR)td, 0, db, flag, 1, &ver) != 0;
  __declspec(align(16)) BYTE ctx[0x40]; memset(ctx, 0, sizeof ctx);
  R9T2(ATLAS_A(0x007D76F0), (DWORD)(DWORD_PTR)ctx, db, flag);
  if (ok && ver < 0xB) ok = (BYTE)R9T2(ATLAS_A(0x00C29DB0), td, db, flag) != 0;
  else if (ok) { ok = (BYTE)R9T2(ATLAS_A(0x00C2C4D0), td, db, flag) != 0; *(BYTE*)(DWORD_PTR)(td + 0x1F) = 1; }
  if (ok) ok = (BYTE)R9T1(ATLAS_A(0x00C29CE0), td, (DWORD)(DWORD_PTR)ctx) != 0;
  ((DWORD(__fastcall*)(P, P))(DWORD_PTR)ATLAS_A(0x007D7760))((P)(DWORD_PTR)ctx, 0);
  g.ver = ver;
  Log("R-9 grid: region (%d, %d) %ls: header version %u, scratch TerrainData %s", g.rx, g.rz, path, ver, ok ? "loaded" : "FAILED");
  return ok;
}
static void R9GridFree() {
  for (int i = 0; i < g_r9gN; i++) {
    if (!g_r9gTest) {
      __try { R9TdRelease(g_r9g[i].td); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("R-9 ERROR grid: scratch release faulted (region (%d, %d))", g_r9g[i].rx, g_r9g[i].rz); }
      __try { if (g_r9g[i].pkg) R9PkgClose(g_r9g[i].pkg); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    g_r9g[i].td = g_r9g[i].pkg = 0;
  }
  g_r9gN = 0;
}
static R9Grid* R9GridOf(int sx, int sz, int g) {
  for (int i = 0; i < g_r9gN; i++) if (g_r9g[i].rx == sx / g && g_r9g[i].rz == sz / g) return &g_r9g[i];
  return NULL;
}
