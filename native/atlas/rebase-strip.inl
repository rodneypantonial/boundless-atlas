// Live rebase R-9, the entered-strip builder (docs/022 §8.8.15), included by rebase.cpp after rebase-tt.inl. [Rebase]
// StripBuild=0 (default off; needs TerrainSlide=1, so also CellKeys=1 and GridKeys=1). Only for a one-way slide of
// whole terrain cells, where R-8 leaves the cells that left the window wrapped into the entered strip.
//
// EA's own per-cell build and teardown [verified, capstone on the Steam 1.67 copy, 2026-11-27]:
//   build (world load): 0xC85360 -> 0xC815E0, per cell: ctor 0xC86170 in the 0x140-byte slot, x / z / w / h, centre,
//          rect and flags from descriptor i (0xC29EB0); then 0xC85270, per cell in live mode (TD+0x1C != 0): the stream
//          step 0xC83D00(owner; cell, &flag) and the physics shape: 0xC2A040(TD; centre x, centre z, &cell+0x70) clones
//          descriptor +0x38, PhysicsWorld [0x11CF490] add 0x686ED0(shape, 0). No geometry is loaded at build time: the
//          frame update 0xC845C0 calls 0xC83D00 for every cell whose state +0x5C differs from the wanted LOD +0x60
//          (0xC84AE0..0xC84AF2) and that loads 0xAE39399F (fallback 0xE1BC019F) by the key of site B (R-7 source key).
//          The scene model +0x6C is made by 0xC7FA70 at the end of 0xC83D00.
//   descriptor (world load, 0xC2ECA0 loop 0xC2EDF2..0xC2EEE6): GetResource {(z << 16) + x, 0x033B2B66, group 1};
//          kd = resource slot +0xC (0x033B2B66); 0xC2A840(TD; x, z, kd, 0, {0, TD+0x34 * 0.5, 0, 0}) frees +0x38, swaps
//          the kd-trees +0x30 / +0x34 and builds the +0x38 mesh shape; then resource slot +4 (release).
//   teardown (world unload 0xC7E6D0, from 0xC7F2C0): renderer [0x11D1860] remove 0x6E84C0(model +0x6C), physics remove
//          0x686F50(shape +0x70), cell dtor 0xC85F10 (every member +0x64..+0x120 released), block freed.
// None of them is reached only through the load chain: 0xC83D00 and the physics block run every frame from the main
// thread (0xC845C0), so the same calls from a main-thread slice are EA's own context [inferred from the callers].
//
// What the strip needs that EA cannot give here [verified census, docs/022 §8.8.15]:
//   1 cell resources of the entered place: keys (z << 16) + x of the source frame. The loaded world holds only its own
//     cells; region files are re-keyed to region-local instances (world-regions.ts split), so no registered database
//     answers an entered key today. Checked per cell with FindDatabase (resource manager slot +0x44): r9-no-source.
//   2 the grid half: the descriptor's paint-header record (0x9063660D, parsed for the whole world in 0xC2DC70), the type
//     map rows and the blend layer tiles of the strip. EA has no per-cell reader for them: r9-grid-source until a
//     source is built (scratch-TD load of the region package, docs/022 §8.8.15 option A2).
// So the gate refuses before anything is written and the entered strip stays in the unmapped list. The builder below is
// complete for the cell half and proved offline with fakes; it is not wired into the live run (it frees the cell's
// shape and model, which pass P / V items and snapshots still point at: the wiring is an atomic main-thread step after
// Verify, built with the grid half).
//
// Household rule: a lot of any kind (household, active, near or other) with a corner in the leaving strip refuses
// (r9-lot-in-leaving-strip); the dropped-column check (-9) and the script half's household test stand before it.

static int g_stripBuild;            // [Rebase] StripBuild
static int g_r9ShapeOk;             // every EA builder matched at start
static int g_r9GridTest;            // self-check only: pretend the grid half is there (no region files, no grid moves)
static int g_r9Proven;              // [Rebase] StripProve=1 (test only, the live comparison job): the strip leaves the unmapped list
static LONG g_r9Gates, g_r9Ready, g_r9Refused, g_r9Built, g_r9Undone;

struct R9Fn { DWORD a; BYTE n; BYTE b[12]; const char* what; };
static const R9Fn kR9Fn[] = {
  { 0xC85F10, 12, { 0x56, 0x8B, 0xF1, 0x8B, 0x86, 0x20, 0x01, 0x00, 0x00, 0x85, 0xC0, 0x74 }, "cell dtor" },
  { 0xC86170, 12, { 0x53, 0x33, 0xDB, 0x56, 0x8B, 0xF1, 0x89, 0x1E, 0x88, 0x5E, 0x50, 0x88 }, "cell ctor" },
  { 0xC83D00, 12, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x44, 0x53, 0x56, 0x8B }, "cell stream step" },
  { 0xC2A040, 12, { 0x8B, 0x54, 0x24, 0x04, 0x8B, 0x81, 0xCC, 0x00, 0x00, 0x00, 0x56, 0x8B }, "shape clone" },
  { 0xC2A840, 12, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x8B, 0x55, 0x0C, 0x83, 0xEC, 0x24 }, "descriptor shape" },
  { 0x686A90, 6, { 0xA1, 0x90, 0xF4, 0x1C, 0x01, 0xC3 }, "physics world getter" },
  { 0x686ED0, 12, { 0x56, 0x8B, 0xF1, 0x83, 0x7E, 0x0C, 0x00, 0x74, 0x60, 0x57, 0xFF, 0x15 }, "physics add" },
  { 0x686F50, 12, { 0x56, 0x8B, 0xF1, 0x83, 0x7E, 0x0C, 0x00, 0x74, 0x5D, 0x57, 0xFF, 0x15 }, "physics remove" },
  { 0x6E8330, 6, { 0xA1, 0x60, 0x18, 0x1D, 0x01, 0xC3 }, "renderer getter" },
  { 0x6E84C0, 12, { 0x8B, 0x49, 0x08, 0x85, 0xC9, 0x74, 0x05, 0xE9, 0x54, 0xC4, 0xFF, 0xFF }, "renderer remove" },
  { 0x4AFDA0, 12, { 0x8B, 0x01, 0x8B, 0x40, 0x40, 0x8D, 0x54, 0x24, 0x04, 0x52, 0x8B, 0x54 }, "FindDatabase" },
  { 0xC84AE0, 10, { 0x8B, 0x06, 0x8B, 0x48, 0x5C, 0x3B, 0x48, 0x60, 0x74, 0x0D }, "frame update restream test" } };
static const int kR9FnN = (int)(sizeof kR9Fn / sizeof kR9Fn[0]);
#define kResManP ATLAS_A(0x11C78D8)
#define kResManVt ATLAS_A(0x00FB2DA0)
static const DWORD kTCell = 0x033B2B66, kTGeo = 0xAE39399F, kTGeo2 = 0xE1BC019F;
// thiscall through __fastcall (rebase.cpp's T1 / T2 come later in the file)
#define R9T1(f, s, a)    ((DWORD(__fastcall*)(P, P, DWORD))(DWORD_PTR)(f))((P)(DWORD_PTR)(s), 0, (DWORD)(a))
#define R9T2(f, s, a, b) ((DWORD(__fastcall*)(P, P, DWORD, DWORD))(DWORD_PTR)(f))((P)(DWORD_PTR)(s), 0, (DWORD)(a), (DWORD)(b))

// EA calls (fakes in the self-check)
static void (*g_r9Dtor)(DWORD cell);
static void (*g_r9Ctor)(DWORD cell);
static void (*g_r9Stream)(DWORD owner, DWORD cell);
static void (*g_r9Clone)(DWORD td, int cx, int cz, DWORD* out);
static void (*g_r9ShapeAdd)(DWORD shape);
static void (*g_r9ShapeRemove)(DWORD shape);
static void (*g_r9ModelRemove)(DWORD model);
static int (*g_r9DescBuild)(DWORD td, int x, int z, DWORD res);   // 1 built, 0 the resource has no tree (EA skips)
static int (*g_r9Has)(DWORD lo, DWORD hi, DWORD type);            // FindDatabase != 0
static int (*g_r9Shell)(DWORD lot);                               // 1: an empty paged shell (P1 drop or born paged)
static DWORD (*g_r9GetRes)(int x, int z);                         // held reference or 0
static void (*g_r9Release)(DWORD res);

bool AtlasLotPaged(u64 id);       // rings.cpp: P1 dropped the lot and has not paged it in
bool AtlasLotBornEmpty(u64 id);   // pagedlots.cpp born.inl: born paged in this world, not paged in yet
static int EaR9Shell(DWORD l) { const u64 id = RD(l + 0x48) | (u64)RD(l + 0x4C) << 32; return AtlasLotPaged(id) || AtlasLotBornEmpty(id); }
struct R9Key { DWORD lo, hi, type, group; };
static DWORD R9ResMan() { DWORD m = Readable(kResManP, 4) ? RD(kResManP) : 0; return m && Readable(m, 4) && RD(m) == kResManVt ? m : 0; }
static int EaR9Has(DWORD lo, DWORD hi, DWORD type) {
  DWORD m = R9ResMan(); if (!m) return 0;
  R9Key k = { lo, hi, type, 1 };
  return R9T1(RD(RD(m) + 0x44), m, (DWORD)(DWORD_PTR)&k) != 0;
}
static DWORD EaR9GetRes(int x, int z) {   // as 0xC2EDF2..0xC2EE34: instance sign-extended, group 1
  DWORD m = R9ResMan(); if (!m) return 0;
  const LONG lo = (z << 16) + x; R9Key k = { (DWORD)lo, lo < 0 ? 0xFFFFFFFFu : 0, kTCell, 1 }; DWORD out = 0;
  typedef DWORD(__fastcall* G)(P, P, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
  BYTE ok = (BYTE)((G)(DWORD_PTR)RD(RD(m) + 0x18))((P)(DWORD_PTR)m, 0, (DWORD)(DWORD_PTR)&k, (DWORD)(DWORD_PTR)&out, 0, 0, 0, 0);
  return ok ? out : 0;
}
static void EaR9Release(DWORD res) { if (res) ((DWORD(__fastcall*)(P, P))(DWORD_PTR)RD(RD(res) + 4))((P)(DWORD_PTR)res, 0); }
static int EaR9DescBuild(DWORD td, int x, int z, DWORD res) {
  DWORD kd = res ? R9T1(RD(RD(res) + 0xC), res, kTCell) : 0;   // borrowed, as EA (no release of kd at 0xC2EED0)
  if (!kd) return 0;
  __declspec(align(16)) float pos[4] = { 0.0f, (float)RD(td + 0x34) * 0.5f, 0.0f, 0.0f };   // fild + 2^32 fix = u32
  typedef DWORD(__fastcall* B)(P, P, int, int, DWORD, DWORD, DWORD);
  ((B)(DWORD_PTR)ATLAS_A(0xC2A840))((P)(DWORD_PTR)td, 0, x, z, kd, 0, (DWORD)(DWORD_PTR)pos);
  return 1;
}
static void EaR9Dtor(DWORD c) { ((DWORD(__fastcall*)(P, P))(DWORD_PTR)ATLAS_A(0xC85F10))((P)(DWORD_PTR)c, 0); }
static void EaR9Ctor(DWORD c) { ((DWORD(__fastcall*)(P, P))(DWORD_PTR)ATLAS_A(0xC86170))((P)(DWORD_PTR)c, 0); }
static void EaR9Stream(DWORD owner, DWORD c) { BYTE f = 0; R9T2(ATLAS_A(0xC83D00), owner, c, (DWORD)(DWORD_PTR)&f); }
static void EaR9Clone(DWORD td, int cx, int cz, DWORD* out) {
  typedef DWORD(__fastcall* C)(P, P, int, int, DWORD);
  ((C)(DWORD_PTR)ATLAS_A(0xC2A040))((P)(DWORD_PTR)td, 0, cx, cz, (DWORD)(DWORD_PTR)out);
}
static void EaR9ShapeAdd(DWORD s) { DWORD pw = RD(ATLAS_A(0x11CF490)); if (pw) R9T2(ATLAS_A(0x686ED0), pw, s, 0); }
static void EaR9ShapeRemove(DWORD s) { DWORD pw = RD(ATLAS_A(0x11CF490)); if (pw) R9T1(ATLAS_A(0x686F50), pw, s); }
static void EaR9ModelRemove(DWORD m) { DWORD r = RD(ATLAS_A(0x11D1860)); if (r) R9T1(ATLAS_A(0x6E84C0), r, m); }

// ---- the strip pack: re-keyed region cell resources registered with EA's resource manager ----
// [Rebase] StripPack = <root>\ts3native\atlas\sets\<Set>\<Set>.strip.package (tools/strip-pack.ts). Opened read-only as
// P1 opens a page (DBPF ctor 0x4A8F70, set path vt+0x2C, init vt+0x04, open vt+0x18(1, 6, 0)) and added with
// RegisterDatabase (manager slot +0x34 = 0x4B2D00, thiscall (add, db, priority), ret 0xC) [verified, static]. Done at the
// world load entry (OnLoadWorld), the moment EA registers its own world database (0xC6CC40), and removed at the next
// load entry and at world quit; the array is walked unlocked by GetKeyList (0x4B1AE0), as for EA's own mid-load adds
// [inferred race, EA's]. Priority -2000, below every EA database (world 0, -1000..-1200): the pack holds only global keys
// of cells outside the main world, so it answers nothing else. We keep our own reference, so EA's remove never closes it.
static wchar_t g_r9Pack[MAX_PATH];
static DWORD g_r9Db;
static LONG g_r9DbAdds, g_r9DbDrops, g_r9DbFails;
static const int kR9Prio = -2000;
#define kR9PkgVt ATLAS_A(0x00FB2600)
#define R9V(o, off) RD(RD(o) + (off))
static DWORD R9PkgOpen(const wchar_t* path) {   // read-only, as pagedlots.cpp OpenPackage(path, false)
  DWORD mem = ((DWORD(__cdecl*)(DWORD))(DWORD_PTR)ATLAS_A(0x004E4170))(0x398);
  if (!mem) return 0;
  DWORD pkg = R9T2(ATLAS_A(0x004A8F70), mem, 0, 0);
  if (!pkg || RD(pkg) != kR9PkgVt) return 0;
  ((DWORD(__fastcall*)(P, P))(DWORD_PTR)R9V(pkg + 4, 0))((P)(DWORD_PTR)(pkg + 4), 0);   // AddRef
  bool ok = (R9T1(R9V(pkg, 0x2C), pkg, (DWORD)(DWORD_PTR)path) & 0xFF) != 0;
  ok = ok && (((DWORD(__fastcall*)(P, P))(DWORD_PTR)R9V(pkg, 0x04))((P)(DWORD_PTR)pkg, 0) & 0xFF);
  ok = ok && (((DWORD(__fastcall*)(P, P, DWORD, DWORD, DWORD))(DWORD_PTR)R9V(pkg, 0x18))((P)(DWORD_PTR)pkg, 0, 1, 6, 0) & 0xFF);
  if (!ok) { ((DWORD(__fastcall*)(P, P))(DWORD_PTR)R9V(pkg, 0x08))((P)(DWORD_PTR)pkg, 0); ((DWORD(__fastcall*)(P, P))(DWORD_PTR)R9V(pkg + 4, 4))((P)(DWORD_PTR)(pkg + 4), 0); return 0; }
  return pkg;
}
static void R9PkgClose(DWORD pkg) {   // close, then our reference (as pagedlots.cpp ClosePackage without commit)
  ((DWORD(__fastcall*)(P, P))(DWORD_PTR)R9V(pkg, 0x08))((P)(DWORD_PTR)pkg, 0);
  ((DWORD(__fastcall*)(P, P))(DWORD_PTR)R9V(pkg + 4, 4))((P)(DWORD_PTR)(pkg + 4), 0);
}
static int R9Register(DWORD pkg, int add) {
  DWORD m = R9ResMan(); if (!m) return 0;
  typedef DWORD(__fastcall* R)(P, P, DWORD, DWORD, int);
  return (BYTE)((R)(DWORD_PTR)R9V(m, 0x34))((P)(DWORD_PTR)m, 0, (DWORD)add, pkg, add ? kR9Prio : 0) != 0;
}
static void R9DbDrop(const char* why) {
  if (!g_r9Db) return;
  __try { R9Register(g_r9Db, 0); R9PkgClose(g_r9Db); } __except (EXCEPTION_EXECUTE_HANDLER) { g_r9DbFails++; }
  g_r9Db = 0; g_r9DbDrops++;
  Log("R-9 strip pack: removed at %s", why);
}
// [Rebase] StripPack: a full path, or a bare set name resolved under the user's game folder (as freeze.cpp FzRoot finds it)
static void R9PackPath() {
  if (!g_r9Pack[0] || wcschr(g_r9Pack, L'\\') || wcschr(g_r9Pack, L'/') || wcschr(g_r9Pack, L':') || wcslen(g_r9Pack) >= 64) return;
  wchar_t set[64]; wcscpy(set, g_r9Pack);
  wchar_t doc[MAX_PATH] = L""; DWORD cb = sizeof doc;
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders", L"Personal",
                   RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, doc, &cb) != ERROR_SUCCESS || !doc[0])
    if (!ExpandEnvironmentStringsW(L"%USERPROFILE%\\Documents", doc, MAX_PATH)) { g_r9Pack[0] = 0; return; }
  _snwprintf(g_r9Pack, MAX_PATH, L"%s\\Electronic Arts\\The Sims 3\\ts3native\\atlas\\sets\\%s\\%s.strip.package", doc, set, set);
  g_r9Pack[MAX_PATH - 1] = 0;
}
// World load entry: the previous world's pack goes, this world's comes (only with StripBuild=1 and a pack file).
static void R9DbLoad() {
  R9DbDrop("world load");
  if (!g_stripBuild || !g_r9Pack[0]) return;
  if (GetFileAttributesW(g_r9Pack) == INVALID_FILE_ATTRIBUTES) { Log("R-9 strip pack: %ls absent: entered strips refuse r9-no-source", g_r9Pack); return; }
  DWORD pkg = 0; int reg = 0;
  __try { pkg = R9PkgOpen(g_r9Pack); reg = pkg && R9Register(pkg, 1); } __except (EXCEPTION_EXECUTE_HANDLER) { pkg = 0; reg = 0; }
  if (!reg) { g_r9DbFails++; if (pkg) { __try { R9PkgClose(pkg); } __except (EXCEPTION_EXECUTE_HANDLER) {} } Log("R-9 strip pack: %ls not registered (open %s): entered strips refuse r9-no-source", g_r9Pack, pkg ? "ok" : "failed"); return; }
  g_r9Db = pkg; g_r9DbAdds++;
  Log("R-9 strip pack: %ls registered, priority %d (adds %ld, drops %ld, failures %ld)", g_r9Pack, kR9Prio, g_r9DbAdds, g_r9DbDrops, g_r9DbFails);
}

// ---- plan ----
struct R9Cell { int slot, x, z, sx, sz, ox, oz, osx, osz; DWORD res, ores, held; };   // held: the shape pass P's list points at
static const int kR9Cap = 512;
struct R9State { int n, built, cols, rows; DWORD owner, td; int found, need, lots, shells; R9Cell c[kR9Cap]; };
static R9State g_r9;
static const char* g_r9Why;

// Slots that hold a wrapped cell after R-8 rotates by (sx, sz) cells: the source column or row left the grid.
static int R9Plan(int cols, int rows, int dx, int dz, const int shift[2]) {
  const int sx = dx / 256, sz = dz / 256; g_r9.n = 0;
  for (int j = 0; j < rows; j++) for (int i = 0; i < cols; i++) {
    const int fi = i - sx, fj = j - sz;
    if (fi >= 0 && fi < cols && fj >= 0 && fj < rows) continue;
    if (g_r9.n >= kR9Cap) return -1;
    R9Cell& e = g_r9.c[g_r9.n++]; memset(&e, 0, sizeof e);
    e.slot = j * cols + i; e.x = 256 * i; e.z = 256 * j;
    e.sx = e.x - (shift[0] + dx); e.sz = e.z - (shift[1] + dz);             // R-7 source frame after the step
    const int wi = ((fi % cols) + cols) % cols, wj = ((fj % rows) + rows) % rows;   // the cell that wraps in
    e.ox = 256 * wi + dx; e.oz = 256 * wj + dz;                            // its x / z after R-8's add
    e.osx = 256 * wi - shift[0]; e.osz = 256 * wj - shift[1];              // and its source
  }
  return g_r9.n;
}
static bool R9InLeaving(int cols, int rows, int dx, int dz, int x, int z) {
  if (x < 0 || z < 0) return false;
  const int i = x / 256, j = z / 256;
  if (i < 0 || i >= cols || j < 0 || j >= rows) return false;
  const int ti = i + dx / 256, tj = j + dz / 256;
  return ti < 0 || ti >= cols || tj < 0 || tj >= rows;
}

// Gate (sim thread, before any write, after R-8's gate): 1 ready, 0 off / not needed, -1 refused (logged).
static int WrReenterPlan(const R9Cell* c, int n, int dx, int dz, const char** why);   // rebase-wr.inl: held roads and ponds that enter
static int WrReenter();
static void WrReenterUndo();
static int SeaStep(float dx, float dz);   // rebase-sea.inl: [Rebase] SeaWindow (G-680)
static void SeaUndo(); static void SeaRunEnd(); static void SeaCounters(const char* when);
#include "rebase-strip-grid.inl"
#include "rebase-strip-move.inl"
static bool R9GridLive() { return !g_r9GridTest || g_r9gTest; }   // the grid half runs (live, or the grid self-check)

static const char* GsR9Gate(const R9State& s);   // rebase-gaps.inl: [Rebase] StripReaders (G-627)
static int R9Gate(const Item* L, int nL, int dx, int dz, int oneWay) {
  g_r9.n = 0; g_r9.built = 0; g_r9Why = NULL;
  if (!g_stripBuild || !oneWay || !g_ttActive) return 0;
  g_r9Gates++;
  R9State& s = g_r9; s.owner = g_tt.owner; s.td = g_tt.td; s.cols = g_tt.cols; s.rows = g_tt.rows; s.found = s.need = s.lots = s.shells = 0;
#define R9_NO(w) do { g_r9Why = (w); goto refused; } while (0)
  if (!g_r9ShapeOk) R9_NO("r9-shape");
  if (!Readable(RD(s.owner + 0x14), 0x1B8)) R9_NO("r9-owner-shape");
  // F16 (G-637): the grid half sizes a region as cols * 256 m on both axes (R9GridOf, R9GridShape, the type map and blend
  // moves, R9RegionPath below), while the slot grid uses rows for z: a non-square terrain is refused, not mis-sized
  if (s.cols != s.rows) R9_NO("r9-grid-not-square");
  if (R9Plan(s.cols, s.rows, dx, dz, g_ttShift) < 0) R9_NO("r9-strip-too-large");
  for (int i = 0; i < nL; i++) {
    if (L[i].holder != H_LOT) continue;
    const DWORD l = L[i].p;
    if (LotCornerAny(l, [&](int x, int z) { return R9InLeaving(s.cols, s.rows, dx, dz, x, z); })) {   // the one-way test's helper (G-661)
      // an empty shell the pager made (P1 drop, born paged) leaves with the step; a live lot of any scope refuses (the
      // script half pages out ordinary lots first and refuses household, active, near, selected and unknown-scope ones)
      if (g_r9Shell && g_r9Shell(l)) s.shells++; else s.lots++;
    }
  }
  if (s.lots) R9_NO("r9-lot-in-leaving-strip");
  for (int i = 0; i < s.n; i++) if (s.c[i].sx < 0 || s.c[i].sz < 0 || s.c[i].sx > 0xFF00 || s.c[i].sz > 0xFF00) R9_NO("r9-source-range");
  { const char* hw = NULL; if (WrReenterPlan(s.c, s.n, dx, dz, &hw) < 0) R9_NO(hw); }   // window restore: held roads and ponds in an entered source come back (G-622)
  for (int i = 0; i < s.n; i++) {   // the keys EA will ask for: descriptor 0x033B2B66, geometry for both LOD flags
    const DWORD lo = (DWORD)((s.c[i].sz << 16) + s.c[i].sx);
    s.need += 3;
    s.found += g_r9Has(lo, 0, kTCell) != 0;
    for (DWORD hi = 0; hi <= 0x10000; hi += 0x10000) s.found += g_r9Has(lo, hi, kTGeo) || g_r9Has(lo, hi, kTGeo2);
  }
  if (s.found != s.need) R9_NO("r9-no-source");
  if (!g_r9GridTest) {   // the grid half: every source region's own world file beside the pack (read at the step)
    if (!g_r9Pack[0]) R9_NO("r9-grid-source");
    for (int i = 0; i < s.n; i++) {
      wchar_t f[MAX_PATH];
      if (!R9RegionPath(s.c[i].sx / (s.cols * 256), s.c[i].sz / (s.cols * 256), f) || GetFileAttributesW(f) == INVALID_FILE_ATTRIBUTES) R9_NO("r9-grid-source");
    }
  }
  for (int i = 0; i < s.n; i++) {   // held before the first write, so no step after it can miss a resource
    s.c[i].res = g_r9GetRes(s.c[i].sx, s.c[i].sz); s.c[i].ores = g_r9GetRes(s.c[i].osx, s.c[i].osz);
    if (!s.c[i].res || !s.c[i].ores) { for (int k = 0; k <= i; k++) { g_r9Release(s.c[k].res); g_r9Release(s.c[k].ores); s.c[k].res = s.c[k].ores = 0; } R9_NO("r9-resource-load"); }
  }
  { const char* gw = GsR9Gate(s); if (gw) { for (int k = 0; k < s.n; k++) { g_r9Release(s.c[k].res); g_r9Release(s.c[k].ores); s.c[k].res = s.c[k].ores = 0; } R9_NO(gw); } }   // G-627 (rebase-gaps.inl)
  g_r9Ready++;
  Log("R-9 plan: step (%d, %d), entered %d cells, sources %d/%d, lots in the leaving strip 0 (paged shells %d): ready", dx, dz, s.n, s.found, s.need, s.shells);
  return 1;
refused:
  g_r9Refused++;
  Log("R-9 plan: step (%d, %d), entered %d cells (first source (%d, %d)), sources %d/%d, lots in the leaving strip %d (paged shells %d)", dx, dz, s.n,
      s.n ? s.c[0].sx : 0, s.n ? s.c[0].sz : 0, s.found, s.need, s.lots, s.shells);
  Log("R-9 REFUSED %s: entered strip not built, it stays unmapped; nothing written", g_r9Why);
  s.n = 0;
  return -1;
#undef R9_NO
}
// The StripProve bypass guard: 1 only on an Atlas generated test world with a test ini. Refused (0, *why) when
// StripProve is off, [Kit] Release=1, the strip set is not an Atlas set (name "Atlas...": sets are made only by
// tools/world-regions.ts split from our generated worlds), or the set's main world file is not installed. Lots are no
// test: the generated strip worlds carry lots (world-empty.ts --strip needs one past z = 2048 m).
static int ProveGuard(const char** why) {
  *why = NULL;
  if (!g_r9Proven) { *why = "StripProve=0"; return 0; }
  if (g_kitRelease) { *why = "release ini ([Kit] Release=1)"; return 0; }
  const wchar_t* f = wcsrchr(g_r9Pack, L'\\');
  if (!g_r9Pack[0] || !f || _wcsnicmp(f + 1, L"Atlas", 5)) { *why = "the strip set is not an Atlas generated set"; return 0; }
  wchar_t w[MAX_PATH];
  if (!g_r9GridTest && (!R9RegionPath(0, 0, w) || GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES)) { *why = "the set's main world file is not installed"; return 0; }
  return 1;
}
static void R9Free() { R9GridFree(); R9TablesFree(); for (int i = 0; i < g_r9.n; i++) { if (g_r9Release) { g_r9Release(g_r9.c[i].res); g_r9Release(g_r9.c[i].ores); } g_r9.c[i].res = g_r9.c[i].ores = 0; } g_r9.n = 0; g_r9.built = 0; }

// ---- build: one cell, EA's teardown then EA's load-time build at (x, z), source (sx, sz) ----
static void R9ModelSwap(DWORD old, DWORD now) {
  for (int i = 0; i < g_tt.nModel; i++) if (g_tt.model[i] == old) {
    if (!now) { g_tt.nModel--; g_tt.model[i] = g_tt.model[g_tt.nModel]; g_tt.mox[i] = g_tt.mox[g_tt.nModel]; g_tt.moz[i] = g_tt.moz[g_tt.nModel]; return; }
    const float rx = (float)(g_ttShift[0] - g_tt.s0[0]), rz = (float)(g_ttShift[1] - g_tt.s0[1]);   // TtModels adds these back
    float fx = RF(now + 0xB0) - rx, fz = RF(now + 0xB8) - rz; g_tt.model[i] = now; memcpy(&g_tt.mox[i], &fx, 4); memcpy(&g_tt.moz[i], &fz, 4); return;
  }
}
static void R9Remap(DWORD old, DWORD now);   // rebase-strip-step.inl: pass P items and snapshot slots follow a new shape
// returns 1 when the new cell has a physics shape (EA's clone gave one), 0 otherwise
static int R9One(const R9State& s, R9Cell& e, int x, int z, int sx, int sz, DWORD res) {
  const int slot = e.slot;
  const DWORD c = RD(RD(s.owner + 0xB0) + 4 * slot), d = RD(s.td + 0xAC) + 0x70 * slot, oldModel = RD(c + 0x6C);
  if (!e.held) e.held = RD(c + 0x70);
  if (oldModel && g_r9ModelRemove) g_r9ModelRemove(oldModel);
  if (RD(c + 0x70)) g_r9ShapeRemove(RD(c + 0x70));
  g_r9Dtor(c);
  // descriptor: position fields to the slot (R-8's adds, exact on whole cells), then EA's kd-trees and shape
  const int ddx = x - (int)RD(d), ddz = z - (int)RD(d + 4);
  RD(d) = (DWORD)x; RD(d + 4) = (DWORD)z;
  RF(d + 0x10) = Sh(RF(d + 0x10), (float)ddx); RF(d + 0x14) = Sh(RF(d + 0x14), (float)ddz);
  RF(d + 0x20) = Sh(RF(d + 0x20), (float)ddx); RF(d + 0x28) = Sh(RF(d + 0x28), (float)ddz);
  R9GridDesc(s, e, d);   // the grid half: the source's paint header record (no-op without it)
  g_r9DescBuild(s.td, x, z, res);
  // cell: 0xC86170, then the 0xC815E0 loop body from the descriptor
  g_r9Ctor(c);
  const DWORD w = RD(d + 8), h = RD(d + 0xC), fl = RD(s.owner + 0x14);
  RD(c + 4) = (DWORD)x; RD(c + 8) = (DWORD)z; RD(c + 0x14) = w; RD(c + 0x18) = h;
  RD(c + 0xC) = (w >> 1) + (DWORD)x; RD(c + 0x10) = (h >> 1) + (DWORD)z;
  RD(c + 0x40) = (DWORD)x; RD(c + 0x44) = (DWORD)z; RD(c + 0x48) = w + (DWORD)x; RD(c + 0x4C) = h + (DWORD)z;
  *(BYTE*)(DWORD_PTR)(c + 0x50) = (BYTE)(RD(fl + 0x1B4) == 0); *(BYTE*)(DWORD_PTR)(c + 0x51) = *(BYTE*)(DWORD_PTR)(c + 0x52) = *(BYTE*)(DWORD_PTR)(c + 0x53) = 1;
  *(BYTE*)(DWORD_PTR)(c + 0x57) = 0; *(BYTE*)(DWORD_PTR)(c + 0x54) = (BYTE)(RD(fl + 0x1B4) == 0); RD(c + 0x5C) = 0;
  // R-7: the key sites read the new place's source key while the cell holds (x, z)
  R7Ent* r7 = R7Find(c); if (!r7 && R7Add(c, sx, sz)) r7 = R7Find(c);
  if (r7) { r7->sx = sx; r7->sz = sz; r7->nx = x; r7->nz = z; }
  // 0xC85270 live body for this cell: stream step, then the shape clone into the physics world
  g_r9Stream(s.owner, c);
  DWORD* sp = (DWORD*)(DWORD_PTR)(c + 0x70);
  g_r9Clone(s.td, (int)RD(c + 0xC), (int)RD(c + 0x10), sp);
  if (*sp) g_r9ShapeAdd(*sp);
  R9ModelSwap(oldModel, RD(c + 0x6C));
  if (!*sp) return 0;   // the lists keep pointing at the freed shape: the caller fails the step (undo remaps again)
  R9Remap(e.held, *sp); e.held = *sp;
  return 1;
}
// All entered cells; resources were held at the gate. 1 done.
static int R9Build() {
  int noShape = 0;
  if (R9GridLive()) {
    const char* w = R9GridPrep(g_r9);
    if (w) { Log("R-9 REFUSED %s: grid half not moved, no cell built (step FAIL, rollback)", w); return 0; }
  }
  for (int i = 0; i < g_r9.n; i++) { R9Cell& e = g_r9.c[i]; noShape += !R9One(g_r9, e, e.x, e.z, e.sx, e.sz, e.res); g_r9.built = i + 1; }
  g_r9Built++;
  Log("R-9: entered strip built, %d cells (EA's teardown 0xC85F10 and load-time build 0xC86170 / 0xC83D00 / 0xC2A040 / 0xC2A840), without a shape %d", g_r9.n, noShape);
  return noShape ? 0 : 1;
}
// Rollback: every built cell rebuilt as the cell that wrapped in (its place after R-8's add, its old source), in reverse.
// 1 = every rebuilt cell has its shape again (0: the caller marks the session damaged).
static int R9Undo() {
  int noShape = 0;
  g_r9Back = 1;
  for (int i = g_r9.built - 1; i >= 0; i--) { R9Cell& e = g_r9.c[i]; noShape += !R9One(g_r9, e, e.ox, e.oz, e.osx, e.osz, e.ores); }
  g_r9Back = 0;
  R9GridUndo(g_r9);
  if (noShape) Log("R-9 ERROR undo: %d rebuilt cells without a physics shape (lists point at a freed shape)", noShape);
  if (g_r9.built) { g_r9Undone++; Log("R-9: entered strip undone, %d cells rebuilt as the cells that wrapped in", g_r9.built); }
  g_r9.built = 0;
  return noShape == 0;
}
static void R9Counters(const char* when) {
  if (g_stripBuild) Log("R-9 counters at %s: gates %ld, ready %ld, refused %ld, built %ld, undone %ld", when, g_r9Gates, g_r9Ready, g_r9Refused, g_r9Built, g_r9Undone);
}
extern "C" bool AtlasGateRebaseStrip() {
  AtlasGate g; AtlasGateBegin(&g, "rebase R-9 strip", 0);
  for (const auto& s : kR9Fn) AtlasGateShape(&g, s.a, 0, s.b, s.n, s.what);
  return AtlasGateEnd(&g);
}
static void R9Start() {
  g_r9Dtor = EaR9Dtor; g_r9Ctor = EaR9Ctor; g_r9Stream = EaR9Stream; g_r9Clone = EaR9Clone; g_r9ShapeAdd = EaR9ShapeAdd; g_r9ShapeRemove = EaR9ShapeRemove;
  g_r9ModelRemove = EaR9ModelRemove; g_r9DescBuild = EaR9DescBuild; g_r9Has = EaR9Has; g_r9GetRes = EaR9GetRes; g_r9Release = EaR9Release; g_r9Shell = EaR9Shell;
  int ok = 0; const char* first = NULL;
  const bool gate = AtlasEdition() != kAtlasEdEa169 || AtlasGateRebaseStrip();   // EA: R-9 stands down whole on a differing builder
  for (int i = 0; gate && i < kR9FnN; i++) { if (Readable(ATLAS_A(kR9Fn[i].a), kR9Fn[i].n) && !AtlasShapeCmp(kR9Fn[i].a, 0, kR9Fn[i].b, kR9Fn[i].n)) ok++; else if (!first) first = kR9Fn[i].what; }
  if (!gate) { first = "stood down on EA 1.69"; g_stripBuild = 0; }
  g_r9ShapeOk = ok == kR9FnN;
  if (g_stripBuild && !g_terrainSlide) { Log("R-9 off: StripBuild=1 needs TerrainSlide=1"); g_stripBuild = 0; }
  Log("R-9: StripBuild=%d, EA builders %d/%d match%s%s; strip pack %ls; StripProve=%d (%s)", g_stripBuild, ok, kR9FnN,
      first ? ", first mismatch: " : "", first ? first : "", g_r9Pack[0] ? g_r9Pack : L"(none: r9-no-source)", g_r9Proven,
      g_r9Proven ? "test only: one-way slides with a ready strip pass the unmapped list" : "entered strip stays unmapped until the live comparison passes");
}
