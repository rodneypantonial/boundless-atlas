// Live rebase: window restore at load, design A (docs/022 §8.8.18, G-606), included by rebase.cpp before Session.
// [Rebase] WindowRestore=0 (default off). Needs CellKeys=1 with every R-7 site in, TerrainSlide=1 (so GridKeys=1) and
// StripBuild=1, or it logs `window restore off` and changes nothing.
//
// The problem: after a one-way slide a save holds the window frame (objects, lots, routing, script positions), while
// the holders that come from the world file load at the origin frame. Design A: at load, the world-file subset gets the
// same one-way slide by the saved shift S, then R-9 builds the entered strip. Same code as a live slide: the run is
// Slice() of rebase.cpp with a RunState that lists only those holders (r.load = 1 skips effects, fog and the camera
// hooks), R-7 / R-8 / R-9 as in Session, then Verify against the snapshot, rollback on any FAIL.
//
// Hook sites [verified, capstone on the Steam 1.67 copy, 2026-11-27; byte checks below, all three or none]:
//   H1  0xC6D16E `68 D0 22 C6 00`: the push of world init 0xC622D0 (thiscall, ret 8), run on the main thread while the
//       sim waits. The imm32 points at WrInitThunk: EA's world init, then the restore. Before LoadLots, PostLoadInit's
//       per-lot terrain, the ponds and the G build, so nothing from the save is in the lists yet.
//   H1b 0xC6AFCD `E8 6E 83 EF FF`: PostLoadInit's call of the pond load 0xB63340 (thiscall on the new pond in edi,
//       3 args, ret 0xC). WrPondThunk calls it, then shifts the pond (PondItems + Apply) before EA stores it in
//       WM+0x100. A pond whose key point leaves the box is not instantiated: EA's own AddRef / Release (vtable 0x106DDF0
//       +0 / +4) destroys it, edi = 0 and false make EA skip the store and free nothing (0x4E51B0 returns on null).
//   H2  0xC6D3E4 `E8 C7 1E B2 FF`: the call of world event 0x0A (0x78F2B0, cdecl): the vacated-range scan, then the
//       event. A failed scan marks the session damaged (saves blocked), as a refused restore is by WindowCheck.
// Installed at Boot only before the first world load (as UH-8's hooks).
//
// Sidecar map: <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<game guid>.window.atlas, beside the
// .rebase.jsonl line, never in the .sims3. One JSON line: version, key, shift, epoch, grid, the region of every slot
// (in slot order), the held roads and ponds, FNV-1a hash of the line before the hash field. Written after the
// .rebase.jsonl line in the same SaveBracket Post (order 30), read at H1 with the key from EA's own
// GetCurrentGameGuid_Impl 0x742D00 (the script half's WindowCheck compares it after the load). A missing or bad file,
// or any refusal, is a plain vanilla load (logged); WindowCheck then marks a slid save damaged, as before this build.
//
// Refusals before any write (`window restore: RESULT REFUSED <code>`): wr-sidecar-bad, wr-shift-not-cells (R-8 moves
// whole 256 m cells only), wr-old-save-routing (routing world +0x981 set: R came from the world file, so the save was
// never slid), wr-needs-switches, wr-world-differs, wr-world-origin, wr-slot-map-differs, wr-not-main, wr-busy,
// wr-cells, wr-roads-shape, wr-bridges, wr-road-out-of-box (InferredSlots=0), wr-road-outside-box, wr-r8, wr-binade,
// wr-physics-root, wr-strip, wr-world-lot-tree, wr-memory.
//
// Roads and ponds whose world-file key point leaves the box after S (rule, docs/022 §8.8.18, Rodney confirmed 2026-11-27): as
// content of a leaving strip, not instantiated (pond destroyed EA's way, road element taken out of its RN list and put
// back at world quit), recorded in the sidecar map, and brought back only through R-9 when their region enters the
// window: R-9's strip step re-enters them (WrReenter at the end of this file; R9Gate plans it). Road detach rests on an
// inferred layout (InferredSlots=1); without it such a road refuses the restore.
//
// World-lot tree (UH-1): at H1 no save content is pinned, so the tree's vanilla origin (floor(rect - c)) covers the
// box and gives the same answers as a moved one; a tree that already has a root refuses (wr-world-lot-tree) [inferred
// that none has one at H1].
//
// Household Sims: nothing from the save is touched (Sims, lots, objects and routing load after H1 in the window frame);
// only world-file terrain, roads, ponds and their shapes move, by the exact step a live slide uses.
//
// Log: one line per stage (`window restore H1: ...`, `RESULT PASS|REFUSED|FAIL ...`, `H1b`, `H2`), counters at the
// end of each load and at world quit (`window restore counters`).

static int g_wrOn, g_wrSites;
static DWORD g_wrPondCallee = 0x00B63340, g_wrInitCallee = 0x00C622D0, g_wrEventCallee = 0x0078F2B0;
#define aWrGuid ATLAS_A(0x00742D00)
#define kWrPondVt ATLAS_A(0x0106DDF0)
static LONG g_wrLoads, g_wrRestored, g_wrPlain, g_wrRefused, g_wrFailed, g_wrPondsShifted, g_wrPondsDropped, g_wrRoadsHeld, g_wrRoadsBack, g_wrScans, g_wrScanBad;
static const int kWrHeldCap = 256;
struct WrHeld { char kind; BYTE a; DWORD p, idx; WORD list; int x, z; };   // kind 'r' road (p = element, list = RN offset, a = road kind), 'p' pond (p = 0, idx = its world-file index)
static struct WrState {
  int done, S[2], cols, rows, nHeld, pondSeq, inexact; long epoch; char key[20]; DWORD owner, wm, rn; Win box;
  char place[32], witness[48]; u64 ticks; int heldSet, heldCnt; DWORD heldSig;   // F1 / F15: the identity and held list of the map the restore used
  WrHeld held[kWrHeldCap];
  int nRe, plan[kWrHeldCap], nPlan, reThisRun; float reT[2]; WrHeld re[kWrHeldCap];   // R-9 re-entry: planned held entries, the ones re-entered (undo, only in the run that re-entered them, F2), target shift
} g_wr;
static int g_wrPlantOn, g_wrPlant[2];
// F1: the save's identity, set from WindowSave op 1 (the commit) and WindowCheck (rebase-p3.inl WrIdentity), the one
// identity path: ParkCore.PlaceKey(game guid, save id), SimClock ticks and the witness read from the save's own world
// state (Rebase.Witness), as the .rebase.jsonl line carries them
static char g_wrIdPlace[32], g_wrIdWitness[48]; static u64 g_wrIdTicks; static int g_wrIdSet;
static void WrIdentity(const char* place, u64 ticks, const char* witness) {
  g_wrIdSet = 0;
  if (strlen(place) >= sizeof g_wrIdPlace || strlen(witness) >= sizeof g_wrIdWitness) return;   // both checked by the caller (KeyOk, WitnessOk)
  strcpy(g_wrIdPlace, place); strcpy(g_wrIdWitness, witness); g_wrIdTicks = ticks; g_wrIdSet = 1;
}
static void WrPlantSaved(int rc);   // below WrPlant
// G-619 closed 2026-11-27 [verified]: the pond lookup fields G+0x8C..+0x9C / +0xB8 (G = pond+0x480, written by grid init
// 0xB62900 from the load) hold no x / z; the pond registers inside its load (scene node via 0x6E84B0, Pond_Activate
// 0xB63240, not re-entrant); the routing water grid is built later from the live (shifted) rect and nodes on message
// 0x38E3C1E (0xC6B076).
// G-625: the surface vertex buffer G+0x3C holds world positions (SHORT4 x, z in quarter metres, decl 0x106DAAC, writer
// 0xB60970) [verified]; after the shift it is rebuilt EA's way from the shifted nodes (WrPondSurface).
// G-626: a pond re-entered in a live slide is posted to EA's water grid dirty path 0xC61FE0 (as lot changes are); the
// routing water grid is rebuilt at once in the strip step as EA's build/buy exit does (0x8352E4: +0x983 set ->
// 0x82A030(routing world) -> +0x983 = 0), and again after a rollback took the pond out.
static int (*g_wrSurface)(DWORD pond);          // 1 rebuilt, 0 no vertices (fakes in the self-check)
static void (*g_wrGridDirty)(DWORD wm, const int* rect);
static int (*g_wrGridBuild)(DWORD rw);          // 1 built
static LONG g_wrSurfaces, g_wrSurfaceBad, g_wrGridPosts, g_wrGridBuilds, g_wrGridBad, g_wrPondRange;
static void (*g_wrRef)(DWORD obj);     // EA's AddRef / Release through the pond vtable (fakes in the self-check)
static void (*g_wrUnref)(DWORD obj);
static void EaWrRef(DWORD o) { ((void(__fastcall*)(P, P))(DWORD_PTR)RD(RD(o)))((P)(DWORD_PTR)o, 0); }
static void EaWrUnref(DWORD o) { ((void(__fastcall*)(P, P))(DWORD_PTR)RD(RD(o) + 4))((P)(DWORD_PTR)o, 0); }

struct WrSite { DWORD a; BYTE n; BYTE b[8]; const char* what; };
static const WrSite kWrSite[] = {
  { 0xC6D16E, 5, { 0x68, 0xD0, 0x22, 0xC6, 0x00 }, "H1 push of world init 0xC622D0" },
  { 0xC6AFCD, 5, { 0xE8, 0x6E, 0x83, 0xEF, 0xFF }, "H1b call of the pond load 0xB63340" },
  { 0xC6D3E4, 5, { 0xE8, 0xC7, 0x1E, 0xB2, 0xFF }, "H2 call of world event 0x78F2B0" },
  { 0xC6D3E1, 3, { 0x6A, 0x0A, 0x52 }, "H2 event 0x0A pushed" },
  { 0xC6AFC8, 5, { 0x51, 0x50, 0x52, 0x8B, 0xCF }, "H1b pond in edi (mov ecx, edi)" },
  { 0xC6AFD2, 8, { 0x84, 0xC0, 0x74, 0x5C, 0x85, 0xFF, 0x89, 0x7C }, "H1b false skips the store, edi kept" },
  { 0xC6B032, 7, { 0x8B, 0x0D, 0x64, 0xB8, 0x1C, 0x01, 0x57 }, "H1b false frees edi" },
  { 0x4E51B0, 6, { 0x8B, 0x44, 0x24, 0x04, 0x85, 0xC0 }, "heap free: null returns" },
  { 0xC622D0, 7, { 0x83, 0xEC, 0x1C, 0x53, 0x55, 0x56, 0x57 }, "world init entry" },
  { 0xC6277A, 3, { 0xC2, 0x08, 0x00 }, "world init ret 8" },
  { 0xB63340, 6, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0 }, "pond load entry" },
  { 0x78F2B0, 7, { 0x83, 0xEC, 0x44, 0x8B, 0x44, 0x24, 0x4C }, "world event entry" },
  { 0x742D00, 8, { 0x56, 0xE8, 0xAA, 0x65, 0x02, 0x00, 0x8B, 0xF0 }, "GetCurrentGameGuid_Impl" },
  { 0x4E3F90, 8, { 0x8B, 0x44, 0x24, 0x0C, 0x8B, 0x4C, 0x24, 0x04 }, "heap alloc (pond re-entry)" },
  { 0xC6AF92, 8, { 0x68, 0x74, 0x99, 0x07, 0x01, 0x68, 0x50, 0x05 }, "pond alloc tag 0x1079974, size 0x550" },
  { 0xB605E0, 5, { 0x53, 0x56, 0x33, 0xDB, 0x53 }, "pond ctor entry" },
  { 0x106DDF0, 8, { 0xC0, 0x44, 0x50, 0x00, 0x20, 0x27, 0x69, 0x00 }, "pond vtable AddRef 0x5044C0, Release 0x692720" },
  { 0xB7E960, 8, { 0x51, 0x56, 0x57, 0x8B, 0xF1, 0xE8, 0xC6, 0xF2 }, "RN teardown 0xB7E960 (calls the clear-all 0xB7DC30)" },
  { 0xB61E50, 8, { 0x83, 0xEC, 0x10, 0x80, 0x7C, 0x24, 0x18, 0x00 }, "pond surface rebuild 0xB61E50 (vertices 0xB614F0, count G+0, upload 0xB5E810)" },
  { 0x6FAC70, 8, { 0x85, 0xC9, 0x74, 0x05, 0x8D, 0x41, 0x18, 0xEB }, "SceneNode_MarkDirty 0x6FAC70" },
  { 0xC61FE0, 8, { 0x83, 0xB9, 0xB4, 0x01, 0x00, 0x00, 0x00, 0x74 }, "WorldManager_PostWaterGridDirty 0xC61FE0 (WM+0x1B4 test)" },
  { 0x82A030, 8, { 0x51, 0x53, 0x56, 0x8B, 0xF1, 0x57, 0x33, 0xDB }, "WaterGrid_BuildFromWorld 0x82A030 (thiscall routing world)" },
  { 0x8352E4, 7, { 0x80, 0xBE, 0x83, 0x09, 0x00, 0x00, 0x00 }, "build/buy exit tail: routing world +0x983 test before 0x82A030" } };
static const int kWrRnClear = 17;   // index of the RN teardown site (entry hook, held roads back first)
static const int kWrSiteN = (int)(sizeof kWrSite / sizeof kWrSite[0]);

static int WrShiftOut(int axis) { return g_wrPlantOn ? g_wrPlant[axis] : g_shift[axis]; }
static int WrFloorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// ---- the sidecar map ----
// slot regions for a shift: slot (i, j) holds the source (256 i - S0, 256 j - S1), region = floor(source / grid size)
static int WrSlots(char* out, size_t cap, int cols, int rows, int s0, int s1) {
  size_t o = 0; out[0] = 0;
  for (int j = 0; j < rows; j++) for (int i = 0; i < cols; i++) {
    int k = _snprintf(out + o, cap - o, "%s%d,%d", o ? " " : "", WrFloorDiv(256 * i - s0, 256 * cols), WrFloorDiv(256 * j - s1, 256 * rows));
    if (k < 0 || (size_t)k >= cap - o) return -1;
    o += (size_t)k;
  }
  return (int)o;
}
// the same from the live cells' R-7 sources (what really sits in each slot)
static int WrSlotsLive(char* out, size_t cap, DWORD owner, int cols, int rows) {
  size_t o = 0; out[0] = 0;
  for (int k = 0; k < cols * rows; k++) {
    DWORD c = RD(RD(owner + 0xB0) + 4 * k); if (!c) return -1;
    int sx, sz; R7Src(c, &sx, &sz);
    int n = _snprintf(out + o, cap - o, "%s%d,%d", o ? " " : "", WrFloorDiv(sx, 256 * cols), WrFloorDiv(sz, 256 * rows));
    if (n < 0 || (size_t)n >= cap - o) return -1;
    o += (size_t)n;
  }
  return (int)o;
}
static int WrHeldText(char* out, size_t cap) {
  size_t o = 0; out[0] = 0;
  for (int i = 0; i < g_wr.nHeld; i++) {
    const WrHeld& h = g_wr.held[i];
    int n = h.kind == 'p' ? _snprintf(out + o, cap - o, "%sp:%d:%d:%lu", o ? " " : "", h.x, h.z, h.idx) : _snprintf(out + o, cap - o, "%s%c:%d:%d", o ? " " : "", h.kind, h.x, h.z);
    if (n < 0 || (size_t)n >= cap - o) return -1;
    o += (size_t)n;
  }
  return (int)o;
}
static DWORD WrFnv(const char* s, size_t n) { DWORD h = 2166136261u; for (size_t i = 0; i < n; i++) h = (h ^ (BYTE)s[i]) * 16777619u; return h; }
// v2 (F1, F15): the save's identity (place key, clock ticks, witness) and the world file (set name, hash of name, size
// and write time) the map belongs to
static int WrMapFormat(char* b, size_t cap, const char* key, int s0, int s1, long epoch, int cols, int rows, const char* slots, const char* held,
                       const char* place, u64 ticks, const char* witness, DWORD world, const char* set) {
  int n = _snprintf(b, cap, "{\"atlasWindow\":2,\"key\":\"%s\",\"place\":\"%s\",\"ticks\":\"%016I64x\",\"witness\":\"%s\",\"world\":\"%08lX\",\"set\":\"%s\",\"shift\":[%d,%d],\"epoch\":%ld,\"grid\":[%d,%d],\"slots\":\"%s\",\"held\":\"%s\"",
                    key, place, ticks, witness, world, set, s0, s1, epoch, cols, rows, slots, held);
  if (n < 0 || (size_t)n + 32 >= cap) return -1;
  return n + _snprintf(b + n, cap - n, ",\"hash\":\"%08lX\"}\n", WrFnv(b, (size_t)n));
}
struct WrMap { int s0, s1, cols, rows; long epoch; char key[20]; const char* slots; int slotsN; const char* held; int heldN; char place[32], witness[48], set[64]; u64 ticks; DWORD world; };
static const char* WrStr(const char* line, const char* field, int* n) {   // the text of "field":"..." (no escapes in our values)
  const char* p = strstr(line, field); if (!p) return NULL;
  p += strlen(field); const char* e = strchr(p, '"'); if (!e) return NULL;
  *n = (int)(e - p); return p;
}
static bool WrCopy(const char* line, const char* field, char* out, int cap) { int n = 0; const char* p = WrStr(line, field, &n); if (!p || n >= cap) return false; memcpy(out, p, n); out[n] = 0; return true; }
// 1 parsed and the hash holds; < 0 the reason (logged by the caller)
static int WrMapParse(const char* b, WrMap* m) {
  memset(m, 0, sizeof *m);
  if (strncmp(b, "{\"atlasWindow\":2,", 17)) return -1;                               // version
  const char* h = strstr(b, ",\"hash\":\""); unsigned long hv = 0;
  if (!h || sscanf(h + 9, "%8lX", &hv) != 1 || WrFnv(b, (size_t)(h - b)) != hv) return -2;   // hash
  const char* p = strstr(b, "\"shift\":["); if (!p || sscanf(p + 9, "%d,%d", &m->s0, &m->s1) != 2) return -3;
  p = strstr(b, "\"epoch\":"); if (!p || sscanf(p + 8, "%ld", &m->epoch) != 1) return -3;
  p = strstr(b, "\"grid\":["); if (!p || sscanf(p + 8, "%d,%d", &m->cols, &m->rows) != 2 || m->cols <= 0 || m->rows <= 0 || m->cols > 64 || m->rows > 64) return -3;
  int kn = 0; const char* k = WrStr(b, "\"key\":\"", &kn); if (!k || kn != 16) return -3;
  memcpy(m->key, k, 16); m->key[16] = 0;
  if (!WrCopy(b, "\"place\":\"", m->place, sizeof m->place) || !WrCopy(b, "\"witness\":\"", m->witness, sizeof m->witness) || !WrCopy(b, "\"set\":\"", m->set, sizeof m->set)) return -3;
  p = strstr(b, "\"ticks\":\""); if (!p || sscanf(p + 9, "%16I64x", &m->ticks) != 1) return -3;
  p = strstr(b, "\"world\":\""); unsigned long wv = 0; if (!p || sscanf(p + 9, "%8lX", &wv) != 1) return -3; m->world = wv;
  m->slots = WrStr(b, "\"slots\":\"", &m->slotsN); m->held = WrStr(b, "\"held\":\"", &m->heldN);
  if (!m->slots || !m->held) return -3;
  return 1;
}
static const char* const kWrMapWhy[] = { "", "version", "hash", "field" };
static bool WrMapPath(const char* key, wchar_t* path) {   // <game guid>.window.atlas: H1 knows only the guid; the save id is checked after the load (F1)
  wchar_t dir[MAX_PATH]; char g[17];
  for (int i = 0; i < 16; i++) { g[i] = key[i]; if (!((g[i] >= '0' && g[i] <= '9') || (g[i] >= 'a' && g[i] <= 'f'))) return false; }
  g[16] = 0;
  return (!key[16] || key[16] == '-') && AtlasSidecarDir(dir) && _snwprintf(path, MAX_PATH, L"%s%S.window.atlas", dir, g) > 0;
}
// F15: the world file the map belongs to: the strip set name and FNV of (set, main world file size, write time); 0 / "" without a set
static DWORD WrWorldId(char* set, size_t cap) {
  set[0] = 0; const wchar_t* f = wcsrchr(g_r9Pack, L'\\'); const wchar_t* dot = f ? wcsstr(f + 1, L".strip.package") : NULL;
  if (!dot || (size_t)(dot - (f + 1)) >= cap) return 0;
  size_t k = 0; for (const wchar_t* c = f + 1; c < dot; c++) set[k++] = (char)(*c < 128 ? *c : '?'); set[k] = 0;
  DWORD h = WrFnv(set, k); wchar_t w[MAX_PATH]; WIN32_FILE_ATTRIBUTE_DATA a;
  if (R9RegionPath(0, 0, w) && GetFileAttributesExW(w, GetFileExInfoStandard, &a)) {
    const DWORD v[4] = { a.nFileSizeLow, a.nFileSizeHigh, a.ftLastWriteTime.dwLowDateTime, a.ftLastWriteTime.dwHighDateTime };
    for (int i = 0; i < 16; i++) h = (h ^ ((const BYTE*)v)[i]) * 16777619u;
  }
  return h;
}
// F15: the held list, order-free (sum of FNV per entry text) and its count
static DWORD WrHeldSig(const char* s, int n, int* cnt) {
  DWORD sum = 0; *cnt = 0; int i = 0;
  while (i < n) { int j = i; while (j < n && s[j] != ' ') j++; if (j > i) { sum += WrFnv(s + i, (size_t)(j - i)); (*cnt)++; } i = j + 1; }
  return sum;
}
// after the .rebase.jsonl line (WindowSaveImpl, SaveBracket Post): 0 written or off, else an error code
static int WrMapSave(const char* key, const wchar_t*) {
  if (!g_wrOn) return 0;
  wchar_t path[MAX_PATH], tmp[MAX_PATH];
  if (!WrMapPath(key, path) || _snwprintf(tmp, MAX_PATH, L"%s.tmp", path) < 0) return 5;
  tmp[MAX_PATH - 1] = 0;
  const int s0 = WrShiftOut(0), s1 = WrShiftOut(1);
  DWORD wm = RD(kWorldMgrPP), owner = wm ? RD(wm + 0x58) : 0;
  int cols = owner && Readable(owner, 0xC8) && RD(owner) == kCellOwnerVt ? (int)RD(owner + 0xC0) : 0, rows = cols ? (int)RD(owner + 0xC4) : 0;
  if (cols <= 0 || rows <= 0 || cols > 64 || rows > 64) { Log("window restore: map not saved for %s (no terrain grid)", key); return 6; }
  const size_t cap = (size_t)cols * rows * 12 + (size_t)kWrHeldCap * 32 + 512;
  char *slots = (char*)malloc(cap), *held = (char*)malloc(cap), *line = (char*)malloc(cap * 2 + 256), *calc = (char*)malloc(cap);
  int rc = 7; char set[64]; const DWORD world = WrWorldId(set, sizeof set);
  if (!g_wrIdSet) { Log("window restore: map NOT saved for %s (no save identity, WindowSave gave no identity)", key); rc = 9; }
  else if (slots && held && line && calc) {
    // what sits in each slot: the live R-7 sources, unless this save is a test plant (then the plant's shift)
    int ns = !g_wrPlantOn && g_r7On ? WrSlotsLive(slots, cap, owner, cols, rows) : WrSlots(slots, cap, cols, rows, s0, s1);
    int nc = WrSlots(calc, cap, cols, rows, s0, s1);
    if (ns >= 0 && nc >= 0 && strcmp(slots, calc)) Log("window restore: WARN wr-slot-map-live-differs: the live R-7 sources do not match shift (%d, %d); the map keeps the live slots (a load refuses)", s0, s1);
    int n = ns >= 0 && WrHeldText(held, cap) >= 0 ? WrMapFormat(line, cap * 2 + 256, key, s0, s1, g_epoch, cols, rows, slots, held, g_wrIdPlace, g_wrIdTicks, g_wrIdWitness, world, set) : -1;
    if (n > 0) {
      HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
      if (f != INVALID_HANDLE_VALUE) {
        DWORD put = 0; BOOL ok = WriteFile(f, line, (DWORD)n, &put, NULL) && put == (DWORD)n && FlushFileBuffers(f);
        CloseHandle(f);
        if (ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) rc = 0; else { DeleteFileW(tmp); rc = 8; }
      } else rc = 8;
    }
  }
  if (!rc) Log("window restore: map saved key %s place %s shift (%d, %d) grid %d x %d, held %d, set %s%s", key, g_wrIdPlace, s0, s1, cols, rows, g_wr.nHeld, set[0] ? set : "(none)", g_wrPlantOn ? " (TEST PLANT)" : "");
  else if (rc != 9) Log("window restore: map NOT saved key %s (code %d)", key, rc);
  g_wrIdSet = 0;
  WrPlantSaved(rc);
  free(slots); free(held); free(line); free(calc);
  return rc;
}
// 1 read (*m, the caller frees *buf), 0 no file, < 0 bad
static int WrMapRead(const char* key, WrMap* m, char** buf) {
  wchar_t path[MAX_PATH]; *buf = NULL;
  if (!WrMapPath(key, path)) return -3;
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return 0;
  DWORD size = GetFileSize(f, NULL), got = 0;
  char* b = size < (1u << 20) ? (char*)malloc(size + 1) : NULL;
  BOOL ok = b && ReadFile(f, b, size, &got, NULL) && got == size;
  CloseHandle(f);
  if (!ok) { free(b); return -3; }
  b[got] = 0; *buf = b;
  return WrMapParse(b, m);
}
// WindowCheckImpl, both sidecars' shifts equal: the map read at H1 must also name this save (F1): its game key, and the
// place key, clock ticks and witness WindowCheck carries from the loaded save (WrIdentity). Else damaged (saves refused).
static int WrKeyCheck(const char* key) {
  if (!g_wr.done) { g_wrIdSet = 0; return 0; }
  const char* why = strncmp(key, g_wr.key, 16) ? "wr-key-differs: the window was restored from another game's map"
                  : !g_wrIdSet ? "wr-witness-missing: no save identity at the load check"
                  : strcmp(g_wrIdPlace, g_wr.place) || g_wrIdTicks != g_wr.ticks || strcmp(g_wrIdWitness, g_wr.witness)
                    ? "wr-witness-differs: the window map names another file of this game (save id, clock or witness)" : NULL;
  if (why) Log("window restore: load check: map place %s ticks %016I64x witness %s, the save place %s ticks %016I64x witness %s: damaged", g_wr.place, g_wr.ticks, g_wr.witness,
               g_wrIdSet ? g_wrIdPlace : "-", g_wrIdTicks, g_wrIdSet ? g_wrIdWitness : "-");
  g_wrIdSet = 0;
  if (!why) return 0;
  SetDamaged(why);
  return 2;
}
// after the map save: a test plant writes one map (its first good save), never an autosave after it
static void WrPlantSaved(int rc) { if (!rc && g_wrPlantOn) { g_wrPlantOn = 0; Log("window restore: TEST PLANT written once, cleared"); } }
static int WrPlant(int dx, int dz) {
  if (!g_wrOn || !g_r9Proven) { Log("window restore: plant refused (needs WindowRestore=1 and StripProve=1, test only)"); return -1; }
  if (dx % 256 || dz % 256) { Log("window restore: plant refused (wr-shift-not-cells %d, %d)", dx, dz); return -2; }
  g_wrPlantOn = 1; g_wrPlant[0] = dx; g_wrPlant[1] = dz;
  Log("window restore: TEST PLANT: the next window save writes shift (%d, %d); this session's window stays at (%d, %d)", dx, dz, g_shift[0], g_shift[1]);
  return 0;
}
static void WrCounters(const char* when) {
  if (g_wrOn) Log("window restore counters at %s: loads %ld, restored %ld, plain %ld, refused %ld, failed %ld, ponds shifted %ld dropped %ld, roads held %ld back %ld, scans %ld bad %ld",
                  when, g_wrLoads, g_wrRestored, g_wrPlain, g_wrRefused, g_wrFailed, g_wrPondsShifted, g_wrPondsDropped, g_wrRoadsHeld, g_wrRoadsBack, g_wrScans, g_wrScanBad);
  if (g_wrOn && (g_wrSurfaces || g_wrSurfaceBad || g_wrGridPosts || g_wrGridBad || g_wrPondRange)) Log("window restore counters at %s: pond surfaces rebuilt %ld, failed %ld, water grid posts %ld, builds %ld failed %ld, out of range %ld", when, g_wrSurfaces, g_wrSurfaceBad, g_wrGridPosts, g_wrGridBuilds, g_wrGridBad, g_wrPondRange);
}

// ---- held roads: out of their RN list while held, back before EA's teardown ----
static int WrVecDel(DWORD at, DWORD p) {
  DWORD b = RD(at), e = RD(at + 4);
  for (DWORD q = b; q < e; q += 4) if (RD(q) == p) { memmove((void*)(DWORD_PTR)q, (const void*)(DWORD_PTR)(q + 4), e - q - 4); RD(at + 4) = e - 4; return 1; }
  return 0;
}
static int WrVecAdd(DWORD at, DWORD p) {   // only into the room the delete left (end < capacity +8)
  DWORD e = RD(at + 4);
  if (e + 4 > RD(at + 8)) return 0;
  RD(e) = p; RD(at + 4) = e + 4; return 1;
}
static void WrRoadsBack(const char* when) {
  int back = 0, lost = 0;
  for (int i = 0; i < g_wr.nHeld; i++) if (g_wr.held[i].kind == 'r' && g_wr.held[i].p) {
    if (g_wr.rn && WrVecAdd(g_wr.rn + g_wr.held[i].list, g_wr.held[i].p)) back++; else lost++;
    g_wr.held[i].p = 0;
  }
  if (back || lost) { g_wrRoadsBack += back; if (g_wr.rn) RoadsDirty(g_wr.rn); Log("window restore: %d held road elements back in EA's lists at %s%s", back, when, lost ? ", some could not go back (leaked)" : ""); }
}
static void WrQuit() { WrRoadsBack("world quit"); WrCounters("world quit"); memset(&g_wr, 0, sizeof g_wr); g_wrPlantOn = 0; }
// WorldManager_LoadWorld entry: runs before its world unload 0xC6B780 (-> 0xC6B500 -> RN teardown 0xB7E960); an RN
// teardown seen earlier zeroed g_wr.rn, so a set rn is still EA's live network [verified: call order at 0xC6CF92]
static void WrOnLoadEntry() {
  WrRoadsBack("world load");
  memset(&g_wr, 0, sizeof g_wr); g_wrPlantOn = 0;
}
// RN teardown entry 0xB7E960 (thiscall, RN in ecx; its first call is the clear-all 0xB7DC30, which frees every list
// element): the held road elements go back into their lists first, so EA frees them. Every EA teardown path reaches it:
// world unload 0xC6B780 / 0xC6B500 (load entry 0xC6CF92, 0xC6D282, 0xC6D3A2, 0xEC6F7A, 0xEC7384, 0xC6CC2A) and
// 0xB7F700 [verified: the only callers of 0xB7DC30 are 0xB7E965 and the loader 0xB80E55, which runs inside world
// init 0xC622D0, before H1]. Arguments: the registers EntryHook's stub saved (pushfd, pushad).
static void __cdecl WrRnClearPre(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD ecx, DWORD) {
  if (!ecx || ecx != g_wr.rn) return;
  __try { WrRoadsBack("road network teardown 0xB7E960"); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("window restore: fault putting held roads back at RN teardown"); }
  g_wr.rn = 0;   // freed by EA from here on: WrQuit and later steps never touch it
}

// ---- the restore: one-way slide of the world-file subset by S (main thread, end of world init) ----
struct WrIn { DWORD wm, rw, owner, realm, rn; Win box; int S[2]; long epoch; };
static const char* g_wrWhy;
// false: the held list (roads and ponds, kWrHeldCap together) is full; the caller keeps the entry (F14)
static bool WrHeldAdd(char kind, DWORD p, WORD list, float x, float z, BYTE a = 0, DWORD idx = 0) {
  if (g_wr.nHeld >= kWrHeldCap) return false;
  WrHeld& h = g_wr.held[g_wr.nHeld++]; h.kind = kind; h.p = p; h.list = list; h.a = a; h.idx = idx; h.x = (int)UhFloor(x); h.z = (int)UhFloor(z);
  return true;
}
// 1 restored; -1 refused before any write (g_wrWhy); -2 failed and rolled back; -3 failed, rollback incomplete (damaged)
static int WrRestore(const WrIn& in) {
  g_wrWhy = NULL;
  const float dx = (float)in.S[0], dz = (float)in.S[1];
#define WR_NO(w) do { g_wrWhy = (w); goto refused; } while (0)
  RunState& r = g_r; memset(&r, 0, sizeof r); r.lastAtomic = -1; g_mis = 0; g_nSnap = 0;
  r.oneWay = 1; r.nDirs = 1; r.load = 1; r.win[0] = in.box; r.win[1] = Moved(in.box, dx, dz);
  r.d[0][0] = dx; r.d[0][1] = dz; r.d[1][0] = -dx; r.d[1][1] = -dz; r.rn = in.rn;
  Item *P = NULL, *T = NULL; int nP = 0, nKept = 0, nT = 0, nRoad = 0, bridges = 0, roadsOut = 0, roadsOutside = 0;
  Item* held = NULL; int nHeldRoads = 0, nCe = 0, nRd = 0;
  if (in.rw && *(volatile BYTE*)(DWORD_PTR)(in.rw + 0x981)) WR_NO("wr-old-save-routing");
  {
    // UH-1: the world-lot tree must still be empty (its vanilla origin covers the box)
    DWORD pl = in.rw ? RD(in.rw + 0x95C) : 0, wl = pl && in.wm ? RD(in.wm + 0xB0) : 0;
    DWORD e = pl && wl && RD(pl + 0x4C) && RD(pl + 0x50) ? UhEntry(pl, RD(wl + 0x48) | (u64)RD(wl + 0x4C) << 32) : 0;
    if (e) for (DWORD q = RD(e + 0x74); q && q < RD(e + 0x78); q += 4) if (RD(q) && RD(RD(q) + 0x24)) WR_NO("wr-world-lot-tree");
  }
  nCe = EnumCells(in.owner, NULL, 0); nRd = EnumRoads(in.rn, NULL, 0);
  if (nCe <= 0) WR_NO("wr-cells");
  if (nRd < 0) WR_NO("wr-roads-shape");
  P = (Item*)calloc(nCe + 1, sizeof(Item)); T = (Item*)calloc(nCe + nRd + 1, sizeof(Item)); held = (Item*)calloc(nRd + 1, sizeof(Item));
  g_capSnap = 2 * nCe + 8 * nCe + 8 * nRd + 16; g_snap = (Snap*)calloc(g_capSnap, sizeof(Snap));
  if (!P || !T || !held || !g_snap) WR_NO("wr-memory");
  // roads: kept ones join T; one whose key point leaves the box is held (rule 4); bridges derive from objects that
  // load after H1 (not mapped here)
  if (EnumRoads(in.rn, T, nRd) != nRd) WR_NO("wr-roads-shape");
  for (int i = 0; i < nRd; i++) {
    const Item& it = T[i];
    if (it.holder == H_BRIDGE) { bridges++; continue; }
    SlotRef s[kMaxSlots]; Slots(it, s);
    const float kx = KeyF(s[0]), kz = KeyF(s[1]);
    if (!In(in.box, kx, kz)) { roadsOutside++; continue; }
    if (!In(in.box, Sh(kx, dx), Sh(kz, dz))) { held[nHeldRoads++] = it; roadsOut++; continue; }
    T[nRoad++] = it;
  }
  if (bridges) WR_NO("wr-bridges");
  if (roadsOutside) WR_NO("wr-road-outside-box");
  if (roadsOut && !g_inferred) WR_NO("wr-road-out-of-box");
  if (roadsOut > kWrHeldCap) WR_NO("wr-memory");
  // cells after the roads (pass T order of a live run); their shapes: kept cells' shapes move in P, the leaving
  // cells' shapes are replaced by R-9 (listed in P only for its remap, after the slice)
  if (EnumCells(in.owner, T + nRoad, nCe) != nCe) WR_NO("wr-cells");
  nT = nRoad + nCe;
  for (int i = nRoad; i < nT; i++) {
    const DWORD c = T[i].p, s = RD(c + 0x70);
    if (s && In(in.box, (float)(int)RD(c + 4) + dx, (float)(int)RD(c + 8) + dz)) { P[nP].p = s; P[nP].a = in.realm; P[nP].id = T[i].id; P[nP].holder = H_SHAPE; nP++; }
  }
  nKept = nP;
  for (int i = nRoad; i < nT; i++) {
    const DWORD c = T[i].p, s = RD(c + 0x70);
    if (s && !In(in.box, (float)(int)RD(c + 4) + dx, (float)(int)RD(c + 8) + dz)) { P[nP].p = s; P[nP].a = in.realm; P[nP].id = T[i].id; P[nP].holder = H_SHAPE; nP++; }
  }
  r.items[PS_P] = P; r.n[PS_P] = nKept; r.items[PS_T] = T; r.n[PS_T] = nT;
  // R-7: every cell's source is its world-file place
  for (int i = nRoad; i < nT; i++) if (!R7Add(T[i].p, (int)RD(T[i].p + 4), (int)RD(T[i].p + 8))) WR_NO("wr-memory");
  // R-8: the gate on every cell shape; G is built after the load (not listed)
  g_wrLoading = 1;
  { const int tg = TtGate(in.owner, in.wm, 0, in.S[0], in.S[1], in.box, P, nP, NULL, 0); g_wrLoading = 0; if (tg < 0 || !g_ttActive) WR_NO("wr-r8"); }
  {
    const int full = SnapTake(P, nKept, -1) < 0 || SnapTake(T, nT, -1) < 0;
    if (full) WR_NO("wr-memory");
    Pre pr; memset(&pr, 0, sizeof pr);
    Precheck(P, nKept, in.box, dx, dz, -1, &pr); Precheck(T, nT, in.box, dx, dz, -1, &pr);
    if (pr.inexact) WR_NO("wr-binade");
    DWORD tree = in.realm ? RD(in.realm + 4) : 0; const float root = tree ? RF(tree + 0xC) : 0.0f; int rootOut = 0;
    if (tree) for (int i = 0; i < nKept; i++) { float x = RF(P[i].p + 0x10) + dx, z = RF(P[i].p + 0x18) + dz; rootOut += x < 0 || x > root || z < 0 || z > root; }
    if (rootOut) WR_NO("wr-physics-root");
  }
  if (R9Gate(NULL, 0, in.S[0], in.S[1], 1) != 1) WR_NO(g_r9Why ? "wr-strip" : "wr-needs-switches");
  Log("window restore H1: shift (%d, %d): cells %d (shapes kept %d, replaced %d), roads %d (held %d), entered %d cells; lists proved, writing", in.S[0], in.S[1], nCe, nKept, nP - nKept, nRoad, nHeldRoads, g_r9.n);
  {
    // the run: the passes of a live slide (only P and T hold items), Verify, then R-9's strip step
    const int sl = Slice(0);
    int slots = 0;
    int mis = sl == 1 && !r.abortWhy ? Verify(((1 << H_N) - 1) & ~(1 << H_CAM), &slots) : 1;
    r.n[PS_P] = nP;   // R-9 re-points the replaced shapes
    const int strip = !mis ? R9Step() : 0;
    if (sl != 1 || r.abortWhy || mis || !strip) {
      Log("window restore: RESULT FAIL %s (slice %d, mismatches %d, strip %d): rollback", r.abortWhy ? r.abortWhy : "mismatch", sl, mis, strip);
      r.rollingBack = 1;
      const int rb = RollbackBody();
      for (int i = 0; i < g_nSnap; i++) g_snap[i].want = g_snap[i].old;
      int rs = 0; const int left = rb ? Verify(((1 << H_N) - 1) & ~(1 << H_CAM), &rs) : -1;
      g_wrFailed++;
      free(P); free(T); free(held); free(g_snap); g_snap = NULL; g_capSnap = g_nSnap = 0; memset(&r, 0, sizeof r); R9Free();
      if (!rb || left) { SetDamaged("window restore rollback did not restore every value"); return -3; }
      return -2;
    }
    Log("window restore: verify slots %d, mismatches 0; R-9 strip %d cells", slots, g_r9.n);
  }
  // held roads leave their lists only now (a refusal or a FAIL above left them in)
  for (int i = 0; i < nHeldRoads; i++) {
    SlotRef s[kMaxSlots]; Slots(held[i], s);
    const WORD list = (WORD)(held[i].id >> 32);
    if (g_wr.nHeld < kWrHeldCap && WrVecDel(in.rn + list, held[i].p)) { WrHeldAdd('r', held[i].p, list, KeyF(s[0]), KeyF(s[1]), (BYTE)held[i].a); g_wrRoadsHeld++; }
  }
  if (nHeldRoads) RoadsDirty(in.rn);
  free(P); free(T); free(held); free(g_snap); g_snap = NULL; g_capSnap = g_nSnap = 0; memset(&r, 0, sizeof r); R9Free();
  g_shift[0] = in.S[0]; g_shift[1] = in.S[1]; g_epoch = in.epoch;
  g_wr.done = 1; g_wr.S[0] = in.S[0]; g_wr.S[1] = in.S[1]; g_wr.box = in.box; g_wr.owner = in.owner; g_wr.wm = in.wm; g_wr.rn = in.rn;
  g_wr.cols = (int)RD(in.owner + 0xC0); g_wr.rows = (int)RD(in.owner + 0xC4); g_wr.epoch = in.epoch;
  g_wrRestored++;
  Log("window restore: RESULT PASS shift (%d, %d), epoch %ld: terrain %d cells, roads %d (held %d), window shift now (%d, %d), terrain shift (%d, %d)", in.S[0], in.S[1], in.epoch, nCe, nRoad, nHeldRoads,
      g_shift[0], g_shift[1], g_ttShift[0], g_ttShift[1]);
  return 1;
refused:
  g_wrLoading = 0; g_wrRefused++;
  g_ttActive = 0;   // nothing written: R-8 stays off
  R9Free(); R7Reset("window restore refused");
  free(P); free(T); free(held); free(g_snap); g_snap = NULL; g_capSnap = g_nSnap = 0; memset(&r, 0, sizeof r);
  Log("window restore: RESULT REFUSED %s%s%s%s; nothing written, plain load", g_wrWhy, g_wrWhy && !strcmp(g_wrWhy, "wr-r8") && g_ttWhy ? " (" : "", g_wrWhy && !strcmp(g_wrWhy, "wr-r8") && g_ttWhy ? g_ttWhy : "",
      g_wrWhy && !strcmp(g_wrWhy, "wr-r8") && g_ttWhy ? ")" : "");
  if (g_wrWhy && !strcmp(g_wrWhy, "wr-strip") && g_r9Why) Log("window restore: R-9 refused %s", g_r9Why);
  return -1;
#undef WR_NO
}

// H1: after EA's world init (main thread, the sim waits)
static int WrPlan(WrIn* in, const WrMap& m, const char* key) {
  g_wrWhy = NULL;
  if (strcmp(m.key, key)) { g_wrWhy = "wr-sidecar-bad"; return -1; }
  { char set[64]; const DWORD w = WrWorldId(set, sizeof set); if (w != m.world || strcmp(set, m.set)) { g_wrWhy = "wr-world-file-differs"; return -1; } }   // F15
  if (m.s0 % 256 || m.s1 % 256) { g_wrWhy = "wr-shift-not-cells"; return -1; }
  if (!g_r7On || !g_terrainSlide || !g_stripBuild) { g_wrWhy = "wr-needs-switches"; return -1; }
  memset(in, 0, sizeof *in);
  in->wm = RD(kWorldMgrPP); in->rw = RD(kRoutingWorldPP);
  DWORD pw = RD(kPhysWorldPP); in->realm = pw ? RD(pw + 8) : 0;
  in->owner = in->wm ? RD(in->wm + 0x58) : 0; in->rn = in->wm ? RD(in->wm + 0x5C) : 0;
  if (!in->wm || !in->owner || !Readable(in->owner, 0xC8) || RD(in->owner) != kCellOwnerVt) { g_wrWhy = "wr-cells"; return -1; }
  const int cols = (int)RD(in->owner + 0xC0), rows = (int)RD(in->owner + 0xC4);
  if (cols != m.cols || rows != m.rows) { g_wrWhy = "wr-world-differs"; return -1; }
  if (RF(in->wm + 0xB4) != 0.0f || RF(in->wm + 0xB8) != 0.0f) { g_wrWhy = "wr-world-origin"; return -1; }   // R-9 plans slots from 0
  in->box.x0 = 0.0f; in->box.x1 = 256.0f * cols; in->box.z0 = 0.0f; in->box.z1 = 256.0f * rows;
  in->S[0] = m.s0; in->S[1] = m.s1; in->epoch = m.epoch;
  const size_t cap = (size_t)cols * rows * 12 + 16; char* calc = (char*)malloc(cap);
  const int ok = calc && WrSlots(calc, cap, cols, rows, m.s0, m.s1) == m.slotsN && !strncmp(calc, m.slots, (size_t)m.slotsN);
  free(calc);
  if (!ok) { g_wrWhy = "wr-slot-map-differs"; return -1; }
  return 0;
}
static void WrH1() {
  g_wrLoads++;
  u64 guid = 0;
  __try { guid = ((u64(__cdecl*)())(DWORD_PTR)aWrGuid)(); } __except (EXCEPTION_EXECUTE_HANDLER) { guid = 0; }
  if (!guid) { g_wrPlain++; Log("window restore H1: no game key at world init (new game or CAW): plain load"); return; }
  char key[20]; _snprintf(key, sizeof key, "%016I64x", guid); key[16] = 0;
  strcpy(g_wr.key, key);
  WrMap m; char* buf = NULL; const int rd = WrMapRead(key, &m, &buf);
  if (rd == 0) { g_wrPlain++; Log("window restore H1: key %s has no window map: plain load", key); free(buf); return; }
  if (rd < 0) { g_wrRefused++; Log("window restore: RESULT REFUSED wr-sidecar-bad (%s) key %s; nothing written, plain load", kWrMapWhy[-rd], key); free(buf); return; }
  if (!m.s0 && !m.s1) { g_wrPlain++; Log("window restore H1: key %s shift (0, 0): nothing to restore", key); free(buf); return; }
  // the held list of the save comes back with the restore (the same world file and shift give the same set)
  WrIn in; int rc = WrPlan(&in, m, key);
  int hc = 0; const DWORD hs = WrHeldSig(m.held, m.heldN, &hc);
  free(buf);
  if (rc < 0) { g_wrRefused++; Log("window restore: RESULT REFUSED %s key %s shift (%d, %d); nothing written, plain load", g_wrWhy, key, m.s0, m.s1); return; }
  if (GetCurrentThreadId() != RD(kMainIdP)) { g_wrRefused++; Log("window restore: RESULT REFUSED wr-not-main; nothing written, plain load"); return; }
  if (InterlockedExchange(&g_busy, 1)) { g_wrRefused++; Log("window restore: RESULT REFUSED wr-busy; nothing written, plain load"); return; }
  __try { rc = WrRestore(in); }
  __except (Fault("window restore", GetExceptionInformation())) { rc = -99; Log("window restore: RESULT FAIL fault (damaged; do not save)"); }
  if (rc == 1) { strcpy(g_wr.place, m.place); strcpy(g_wr.witness, m.witness); g_wr.ticks = m.ticks; g_wr.heldSig = hs; g_wr.heldCnt = hc; g_wr.heldSet = 1; }
  InterlockedExchange(&g_busy, 0);
}
static DWORD __fastcall WrInitThunk(DWORD self, DWORD, DWORD a, DWORD b) {
  const DWORD r = ((DWORD(__fastcall*)(DWORD, DWORD, DWORD, DWORD))(DWORD_PTR)g_wrInitCallee)(self, 0, a, b);
  if ((BYTE)r && g_wrOn) WrH1();
  return r;
}

// G-625: EA's own surface rebuild 0xB61E50 (thiscall G; seed, from-seed 1, upload 1, 0, 0; ret 0x14), the same steps as
// the load at 0xB63189..0xB631E2 [verified]: G+0x80 = G+0x7C, vertices 0xB614F0 from the nodes around the seed (pond+0x230,
// so after the shift), the count at G+0, upload 0xB5E810 (releases the old buffer when G+0xB5 is set), free; EA's world
// save 0xB62DF0 and the pond edit tools 0xC0E5F8 call it too. Then the scene node is marked dirty (0x6FAC70).
// Run where EA runs it: the load thread inside PostLoadInit (H1b) or the main thread (R-9 strip step, between frames,
// the sim thread parked at the gate, so the lot guard the terrain height 0xC6A250 writes is not raced [inferred]); the
// device is not multithreaded. Heights and normals are EA's at the new place (as a pond built there) [inferred equal].
// Range: WrPondFits keeps every shifted pond inside the signed short surface range (G-656).
static int EaWrSurface(DWORD pd) {
  const DWORD G = pd + 0x480;
  if (!RD(G + 0xA0)) return 0;   // the node grid is not set up (0xB614F0 needs it)
  ((void(__fastcall*)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD))(DWORD_PTR)ATLAS_A(0x00B61E50))(G, 0, pd + 0x230, 1, 1, 0, 0);
  ((void(__fastcall*)(DWORD, DWORD))(DWORD_PTR)ATLAS_A(0x006FAC70))(pd, 0);
  return RD(G) != 0;   // vertex count
}
static void EaWrGridDirty(DWORD wm, const int* rect) { ((void(__fastcall*)(DWORD, DWORD, const int*))(DWORD_PTR)ATLAS_A(0x00C61FE0))(wm, 0, rect); }
static int WrPondSurface(DWORD pd) {
  int ok = 0; __try { ok = g_wrSurface(pd); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; }
  if (ok) g_wrSurfaces++; else g_wrSurfaceBad++;
  return ok;
}
// EA's build/buy exit tail 0x8352E4..0x8352F6 with the flag set by us (the posted message sets it later, async): main
// thread strip step, sim thread parked at the gate, route workers drained, routing lock +0x918 held for the build.
static int EaWrGridBuild(DWORD rw) {
  if (!rw) return 0;
  if (g_lockEnter && g_lockEnter(rw + 0x918) <= 0) return 0;
  __try { *(volatile BYTE*)(DWORD_PTR)(rw + 0x983) = 1;
          ((void(__fastcall*)(DWORD, DWORD))(DWORD_PTR)ATLAS_A(0x0082A030))(rw, 0);
          *(volatile BYTE*)(DWORD_PTR)(rw + 0x983) = 0; }
  __finally { if (g_lockLeave) g_lockLeave(rw + 0x918); }
  return 1;
}
// G-626: EA's water grid dirty post with the pond's int rect +0x21C..+0x228 {x0, z0, x1, z1} (world metres, as lots pass
// lot+0x154): sea tiles for the rect (WorldManager_Update 0xC6D6FB) and EA's own routing flag; then the grid is built.
static void WrPondGrid(DWORD pd) {
  const int rect[4] = { (int)RD(pd + 0x21C), (int)RD(pd + 0x220), (int)RD(pd + 0x224), (int)RD(pd + 0x228) };
  g_wrGridDirty(g_wr.wm, rect); g_wrGridPosts++;
}
// 1 built (or no pond changed); a fault or a lock timeout leaves EA's grid as it was: the caller fails the step
static int WrWaterRebuild(const char* when) {
  int ok = 0; const ULONGLONG t0 = GetTickCount64();
  const DWORD rw = (DWORD_PTR)GetModuleHandleW(NULL) == 0x00400000 ? RD(kRoutingWorldPP) : 0;   // none in the self-check host
  __try { ok = g_wrGridBuild(rw); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; }
  if (ok) g_wrGridBuilds++; else g_wrGridBad++;
  Log("R-9 %s: routing water grid %s in %llu ms", when, ok ? "rebuilt" : "NOT rebuilt", GetTickCount64() - t0);
  return ok;
}
// G-656: the surface writer 0xB60970 stores floor(v + 0.5) * 4 with `mov word` (0xB60A5E / 0xB60A68), no clamp
// [verified], so x or z outside [-8192.5, 8191.5) wraps. Every shifted pond position (seed, lookup rect, int rect,
// nodes; the vertices lie on the nodes [inferred]) must stay in that range: 0 = a shift would put the pond outside.
// g_wrSpan = 32768 / the writer's x/z scale: 8192 m with EA's * 4, 32768 m with [Rebase] SeaLocal=1 (* 1, G-682).
static float g_wrSpan = 8192.0f;
static bool WrInShort(float v) { return v >= -g_wrSpan - 0.5f && v < g_wrSpan - 0.5f; }
static int WrPondFits(const Item* it, int n, float dx, float dz) {
  for (int i = 0; i < n; i++) {
    SlotRef s[kMaxSlots]; const int k = Slots(it[i], s);
    for (int j = 0; j < k; j++) { const float v = KeyF(s[j]) + (s[j].axis ? dz : dx); if (!WrInShort(v)) return 0; }
  }
  return 1;
}
// H1b: one pond, right after EA loaded it from the world file and before EA stores it. 1 keep, 0 not instantiated
static int __cdecl WrPondLoaded(DWORD pond, DWORD idx) {
  if (!g_wr.done) return 1;
  __try {
    const int cnt = PondItems(pond, idx, NULL, 0, 0);
    Item* it = cnt > 0 ? (Item*)calloc(cnt, sizeof(Item)) : NULL;
    const int n = it ? PondItems(pond, idx, it, cnt, 0) : -1;
    if (n <= 0) { free(it); SetDamaged("wr-pond-shape: a pond of unknown shape stays at the origin frame"); return 1; }
    SlotRef s[kMaxSlots]; Slots(it[0], s);
    const float kx = KeyF(s[0]), kz = KeyF(s[1]), dx = (float)g_wr.S[0], dz = (float)g_wr.S[1];
    const bool fits = WrPondFits(it, n, dx, dz) != 0;
    if (!fits) { g_wrPondRange++; SetDamaged("wr-pond-range: a pond would leave the signed short range of its surface (G-656); held, not shifted"); }
    if (!fits || !In(g_wr.box, Sh(kx, dx), Sh(kz, dz))) {
      if (RD(pond) != kWrPondVt && g_wrRef == EaWrRef) { free(it); SetDamaged("wr-pond-shape: pond vtable"); return 1; }
      if (!WrHeldAdd('p', 0, 0, kx, kz, 0, idx)) { free(it); SetDamaged("wr-held-full: a pond leaving the box could not be held; kept at the origin frame"); return 1; }
      g_wrRef(pond); g_wrUnref(pond);   // EA's own count: 0 -> 1 -> 0 runs the pond's destructor (vt +8)
      g_wrPondsDropped++; free(it);
      Log("window restore H1b: pond at (%g, %g) leaves the box after the shift: not instantiated, held", kx, kz);
      return 0;
    }
    Pre pr; memset(&pr, 0, sizeof pr);
    Precheck(it, n, g_wr.box, dx, dz, -1, &pr);
    for (int i = 0; i < n; i++) Apply(it[i], g_wr.box, dx, dz);
    g_wrPondsShifted++; free(it);
    if (!WrPondSurface(pond)) SetDamaged("wr-pond-surface: a kept pond's surface buffer could not be rebuilt at its new place (G-625)");
    if (pr.inexact) { g_wr.inexact += pr.inexact; SetDamaged("wr-pond-inexact: a pond value did not move exactly"); }
  } __except (Fault("window restore pond", GetExceptionInformation())) { return 1; }
  return 1;
}
static __declspec(naked) void WrPondThunk() {
  __asm {
    push ecx
    push dword ptr [esp + 16]
    push dword ptr [esp + 16]
    push dword ptr [esp + 16]
    call dword ptr [g_wrPondCallee]
    pop ecx
    test al, al
    jz done
    push eax
    push dword ptr [esp + 8]
    push ecx
    call WrPondLoaded
    add esp, 8
    test eax, eax
    pop eax
    jnz done
    xor edi, edi
    xor eax, eax
  done:
    ret 12
  }
}

// H2: before world event 0x0A (the load thread): every world-file holder where the restore put it. bad count
static int WrScan(char* why, size_t cap) {
  int bad = 0; why[0] = 0;
  const int cols = g_wr.cols, rows = g_wr.rows;
  for (int k = 0; k < cols * rows; k++) {
    const DWORD c = RD(RD(g_wr.owner + 0xB0) + 4 * k);
    int sx = 0, sz = 0; if (c) R7Src(c, &sx, &sz);
    const int x = 256 * (k % cols), z = 256 * (k / cols);
    if (!c || (int)RD(c + 4) != x || (int)RD(c + 8) != z || sx != x - g_wr.S[0] || sz != z - g_wr.S[1]) { if (!bad++) _snprintf(why, cap, "cell slot %d", k); }
  }
  const int np = g_wr.wm ? EnumPonds(g_wr.wm, NULL, 0) : 0;
  Item* it = np > 0 ? (Item*)calloc(np, sizeof(Item)) : NULL;
  const int n = it ? EnumPonds(g_wr.wm, it, np) : np;
  for (int i = 0; it && i < n; i++) if (it[i].holder == H_POND) { SlotRef s[kMaxSlots]; Slots(it[i], s); if (!In(g_wr.box, KeyF(s[0]), KeyF(s[1])) && !bad++) _snprintf(why, cap, "pond %d", i); }
  if ((n < 0 || (np > 0 && !it)) && !bad++) _snprintf(why, cap, "pond list");
  free(it);
  const int nr = g_wr.rn ? EnumRoads(g_wr.rn, NULL, 0) : 0;
  Item* rd = nr > 0 ? (Item*)calloc(nr, sizeof(Item)) : NULL;
  if (rd && EnumRoads(g_wr.rn, rd, nr) == nr) for (int i = 0; i < nr; i++) {
    if (rd[i].holder != H_ROAD) continue;
    SlotRef s[kMaxSlots]; Slots(rd[i], s);
    if (!In(g_wr.box, KeyF(s[0]), KeyF(s[1])) && !bad++) _snprintf(why, cap, "road 0x%08lX", rd[i].p);
    for (int h = 0; h < g_wr.nHeld; h++) if (g_wr.held[h].p && g_wr.held[h].p == rd[i].p && !bad++) _snprintf(why, cap, "held road listed");
  }
  free(rd);
  if (g_wr.heldSet) {   // F15: the held list the restore and H1b built equals the one the map was saved with
    char* t = (char*)malloc((size_t)kWrHeldCap * 32 + 16); int c = 0;
    const int tn = t ? WrHeldText(t, (size_t)kWrHeldCap * 32 + 16) : -1;
    if ((tn < 0 || WrHeldSig(t, tn, &c) != g_wr.heldSig || c != g_wr.heldCnt) && !bad++) _snprintf(why, cap, "held list (%d now, %d in the map)", c, g_wr.heldCnt);
    free(t);
  }
  why[cap - 1] = 0;
  return bad;
}
static void WrH2() {
  if (!g_wr.done) return;
  char why[96]; int bad = 0;
  __try { bad = WrScan(why, sizeof why); } __except (EXCEPTION_EXECUTE_HANDLER) { bad = 1; strcpy(why, "fault"); }
  g_wrScans++;
  if (bad) { g_wrScanBad++; SetDamaged("wr-vacated-scan: a world-file holder is not where the restore put it"); }
  Log("window restore H2: vacated-range scan %s (%d bad%s%s), held %d, ponds shifted %ld dropped %ld", bad ? "FAIL" : "ok", bad, bad ? ", first " : "", bad ? why : "", g_wr.nHeld, g_wrPondsShifted, g_wrPondsDropped);
  if (g_r9Proven && !bad) {   // the window half of the live restore comparison (tools/strip-compare.ts, who = strip)
    const int n = g_wr.cols * g_wr.rows; R9HCell* c = (R9HCell*)malloc((size_t)n * sizeof(R9HCell));
    if (c) { for (int k = 0; k < n; k++) { c[k].slot = k; c[k].x = 256 * (k % g_wr.cols); c[k].z = 256 * (k / g_wr.cols); }
             qsort(c, n, sizeof c[0], R9HCmp);
             if (R9HashSafe("strip", g_wr.owner, RD(g_wr.owner + 0x64), c, n, 0, 0, g_wr.rn, g_wr.wm) < 0) Log("window restore H2: hash log faulted (no comparison lines)");
             free(c); }
  }
  WrCounters("load");
}
static DWORD __cdecl WrEventThunk(DWORD a, DWORD b, DWORD c, DWORD d) {
  if (g_wrOn) WrH2();
  return ((DWORD(__cdecl*)(DWORD, DWORD, DWORD, DWORD))(DWORD_PTR)g_wrEventCallee)(a, b, c, d);
}

// ---- Boot: switches, byte checks, the three patches (all or none, before the first world load) ----
// the five bytes of a push imm32 (0x68) or call rel32 (0xE8) at `at` redirected to fn
static void WrPatchBytes(BYTE* out, const BYTE* was, DWORD at, DWORD fn) {
  out[0] = was[0];
  const DWORD v = was[0] == 0x68 ? fn : fn - (at + 5);
  memcpy(out + 1, &v, 4);
}
static int WrWrite(DWORD at, const BYTE* now, SIZE_T n = 5) {
  DWORD old;
  if (!VirtualProtect((void*)(DWORD_PTR)at, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
  memcpy((void*)(DWORD_PTR)at, now, n);
  VirtualProtect((void*)(DWORD_PTR)at, n, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)at, n);
  return 1;
}
// what WrBoot still needs (NULL: ready). F8: InferredSlots=1 (held roads and stickers use the inferred slots a live
// slide refuses without it); F21: [Terrain] PaintPager=1 pages the paint R-8 must move (r8-paint-paged every load)
static const char* WrBootNeeds(bool early, int paint) {
  return !early ? "after the first world load" : !g_r7On ? "CellKeys=1 with every R-7 site" : !g_terrainSlide ? "TerrainSlide=1" : !g_stripBuild ? "StripBuild=1"
       : !g_inferred ? "InferredSlots=1 (held roads and road stickers)" : paint == 1 ? "PaintPager=0 (r8-paint-paged: R-8 refuses a paged paint map)" : NULL;
}
extern "C" bool AtlasGateRebaseWr() {
  AtlasGate g; AtlasGateBegin(&g, "rebase window restore", 0);
  for (const auto& s : kWrSite) AtlasGateShape(&g, s.a, 0, s.b, s.n, s.what);
  return AtlasGateEnd(&g);
}
static void WrBoot(const wchar_t* ini) {
  g_wrOn = (int)GetPrivateProfileIntW(L"Rebase", L"WindowRestore", 0, ini) == 1;
  if (AtlasEdition() == kAtlasEdEa169) {   // the callees the thunks call on (Steam: the static values)
    g_wrPondCallee = ATLAS_A(0x00B63340); g_wrInitCallee = ATLAS_A(0x00C622D0); g_wrEventCallee = ATLAS_A(0x0078F2B0);
    if (g_wrOn && !AtlasGateRebaseWr()) g_wrOn = 0;   // its own stand-down line; the off line below follows
  }
  g_wrRef = EaWrRef; g_wrUnref = EaWrUnref; g_wrSurface = EaWrSurface; g_wrGridDirty = EaWrGridDirty; g_wrGridBuild = EaWrGridBuild;
  if (!g_wrOn) { Log("window restore: WindowRestore=0 (a load of a slid save is marked damaged by WindowCheck)"); return; }
  int ok = 0; const char* first = NULL;
  for (int i = 0; i < kWrSiteN; i++) { const bool m = Readable(ATLAS_A(kWrSite[i].a), kWrSite[i].n) && !AtlasShapeCmp(kWrSite[i].a, 0, kWrSite[i].b, kWrSite[i].n); ok += m; if (!m && !first) first = kWrSite[i].what; }
  BYTE orig[3][5]; DWORD at[3];   // H1 / H1b / H2 as they are (EA: its own operands), what a rollback writes back
  for (int i = 0; i < 3; i++) { at[i] = ATLAS_A(kWrSite[i].a); if (!AtlasShapeLive(kWrSite[i].a, 0, kWrSite[i].b, 5, orig[i])) memcpy(orig[i], kWrSite[i].b, 5); }
  const bool early = g_loadHookOn && g_loadResets == 0;
  const char* why = ok != kWrSiteN ? first : WrBootNeeds(early, (int)GetPrivateProfileIntW(L"Terrain", L"PaintPager", 0, ini));
  if (!why) {
    BYTE b[3][5];
    WrPatchBytes(b[0], orig[0], at[0], (DWORD)(DWORD_PTR)WrInitThunk);
    WrPatchBytes(b[1], orig[1], at[1], (DWORD)(DWORD_PTR)WrPondThunk);
    WrPatchBytes(b[2], orig[2], at[2], (DWORD)(DWORD_PTR)WrEventThunk);
    int w = 0;
    for (int i = 0; i < 3; i++) w += WrWrite(at[i], b[i]);
    if (w != 3) for (int i = 0; i < 3; i++) WrWrite(at[i], orig[i]);
    // the RN teardown hook first: EntryHook writes nothing when it fails
    const int th = EntryHook(kWrSite[kWrRnClear].a, kWrSite[kWrRnClear].b, 5, (void(__cdecl*)())WrRnClearPre, NULL);
    if (th != 1) why = "the RN teardown hook 0xB7E960";
    else if (w != 3) { for (int i = 0; i < 3; i++) WrWrite(at[i], orig[i]); why = "protection"; }
    else g_wrSites = 3;
  }
  if (why) { g_wrOn = 0; Log("window restore off: sites %d/%d, needs %s", ok, kWrSiteN, why); return; }
  Log("window restore: WindowRestore=1, sites %d/%d, H1 0xC6D16E H1b 0xC6AFCD H2 0xC6D3E4 and RN teardown 0xB7E960 patched; held roads detached (InferredSlots=1)", ok, kWrSiteN);
}

// ---- R-9 re-entry of held roads and ponds (G-622, Rodney 2026-11-27: held outside the window, rebuilt on re-entry) ----
// A held entry whose world-file key point lies in the source rect of an entered cell comes back in R-9's strip step
// (main thread, after the cells are built), at its world-file place plus the terrain shift after the step:
//   road: the element is still allocated (only out of its RN list since H1), so it goes back into its list and is
//     shifted with the slide's own Apply (EA's recompute through g_elemFix). Connections are live pointers (spline
//     ends +0x174 / +0x178 x 2, intersection ports +0x90 x 4, bridge +0x38; ids only in the file, renumbered from
//     the lists at each world-file save 0xB88650) and the element is never freed, so the graph is the one EA built;
//     queries walk the lists only, as for EA's own hidden lists [verified, G-618]. RoadsDirty marks every tile.
//   pond: EA's own create path of PostLoadInit (0xC6AF8A..0xC6B032): heap alloc 0x4E3F90 (0x550, tag 0x1079974),
//     ctor 0xB605E0 (WM), load 0xB63340 (world-file index, WM+0x80, WM+0x43 == 0), AddRef, then the WM+0x100 store;
//     shifted with PondItems + Apply, its surface rebuilt (WrPondSurface, G-625), its rect posted (0xC61FE0) and the
//     routing water grid rebuilt once after the loop (WrWaterRebuild, G-626).
// The gate plans (exact step, room in the lists); a failed step rolls the re-entry back first (WrReenterUndo).
static DWORD EaWrPondNew(DWORD wm, DWORD idx) {
  const DWORD mem = ((DWORD(__cdecl*)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD))(DWORD_PTR)ATLAS_A(0x004E3F90))(0x550, ATLAS_A(0x01079974), 0, 0, 0, 0);
  if (!mem) return 0;
  const DWORD pd = ((DWORD(__fastcall*)(DWORD, DWORD, DWORD))(DWORD_PTR)ATLAS_A(0x00B605E0))(mem, 0, wm);
  const BYTE ok = (BYTE)((DWORD(__fastcall*)(DWORD, DWORD, DWORD, DWORD, DWORD))(DWORD_PTR)g_wrPondCallee)(pd, 0, idx, RD(wm + 0x80), *(volatile BYTE*)(DWORD_PTR)(wm + 0x43) == 0);
  if (!ok) { g_wrRef(pd); g_wrUnref(pd); return 0; }   // EA's count 0 -> 1 -> 0 destroys it
  return pd;
}
static DWORD (*g_wrPondNew)(DWORD wm, DWORD idx) = EaWrPondNew;
static LONG g_wrReRoads, g_wrRePonds, g_wrReUndone;
static const Win kWrAll = { -1.0e9f, 1.0e9f, -1.0e9f, 1.0e9f };
static Item WrRoadItem(const WrHeld& h) { Item it; memset(&it, 0, sizeof it); it.p = h.p; it.a = h.a; it.holder = H_ROAD; return it; }
static bool WrInEntered(const WrHeld& h, const R9Cell* c, int n) {
  for (int i = 0; i < n; i++) if (h.x >= c[i].sx && h.x < c[i].sx + 256 && h.z >= c[i].sz && h.z < c[i].sz + 256) return true;
  return false;
}
// R9Gate, before any write: 0 nothing held enters or every entering entry can come back; < 0 refused (reason in *why)
static int WrReenterPlan(const R9Cell* c, int n, int dx, int dz, const char** why) {
  g_wr.nPlan = 0; g_wr.nRe = 0; g_wr.reThisRun = 0; *why = NULL;
  g_wr.reT[0] = (float)(g_ttShift[0] + dx); g_wr.reT[1] = (float)(g_ttShift[1] + dz);
  int roads[12] = { 0 }, ponds = 0;
  for (int h = 0; h < g_wr.nHeld; h++) {
    const WrHeld& e = g_wr.held[h];
    if (!WrInEntered(e, c, n)) continue;
    if (e.kind == 'r') {
      if (!e.p || !g_wr.rn) { *why = "r9-held-road-lost"; return -1; }
      Item it = WrRoadItem(e); Pre pr; memset(&pr, 0, sizeof pr);
      Precheck(&it, 1, kWrAll, g_wr.reT[0], g_wr.reT[1], -1, &pr);
      if (pr.inexact) { *why = "r9-held-binade"; return -1; }
      int l = 0; while (l < 12 && kRoadLists[l] != e.list) l++;
      if (l == 12) { *why = "r9-held-road-list"; return -1; }
      roads[l]++;
    } else {
      if (g_wrPondNew == EaWrPondNew && g_wrSites != 3) { *why = "r9-held-pond-sites"; return -1; }
      if (!g_wr.wm) { *why = "r9-held-pond-lost"; return -1; }
      ponds++;
    }
    if (g_wr.nPlan >= kWrHeldCap) { *why = "r9-held-too-many"; return -1; }
    g_wr.plan[g_wr.nPlan++] = h;
  }
  for (int l = 0; l < 12; l++) if (roads[l] && RD(g_wr.rn + kRoadLists[l] + 4) + 4 * roads[l] > RD(g_wr.rn + kRoadLists[l] + 8)) { *why = "r9-held-road-room"; return -1; }
  if (ponds && RD(g_wr.wm + 0x104) + 4 * ponds > RD(g_wr.wm + 0x108)) { *why = "r9-held-pond-room"; return -1; }
  return 0;
}
// R9Step after the cells (main thread): 1 every planned entry back; 0 a failure (the rollback undoes what came back)
static int WrReenter() {
  int roads = 0, ok = 1;
  g_wr.reThisRun = 1;
  for (int k = 0; ok && k < g_wr.nPlan; k++) {
    WrHeld& e = g_wr.held[g_wr.plan[k]];
    WrHeld back = e;
    if (e.kind == 'r') {
      if (!WrVecAdd(g_wr.rn + e.list, e.p)) { ok = 0; break; }
      Apply(WrRoadItem(e), kWrAll, g_wr.reT[0], g_wr.reT[1]); roads++; g_wrReRoads++;
    } else {
      const DWORD pd = g_wrPondNew(g_wr.wm, e.idx);
      if (!pd) { Log("R-9 re-entry: pond %lu not loaded by EA", e.idx); ok = 0; break; }
      const int cnt = PondItems(pd, e.idx, NULL, 0, 0);
      Item* it = cnt > 0 ? (Item*)calloc(cnt, sizeof(Item)) : NULL;
      if (!it || PondItems(pd, e.idx, it, cnt, 0) != cnt) { free(it); g_wrRef(pd); g_wrUnref(pd); ok = 0; break; }
      if (!WrPondFits(it, cnt, g_wr.reT[0], g_wr.reT[1])) {   // G-656: refused before any write to the pond
        g_wrPondRange++; Log("R-9 re-entry: pond %lu refused (r9-held-pond-range): outside the signed short surface range at shift (%g, %g)", e.idx, g_wr.reT[0], g_wr.reT[1]);
        free(it); g_wrRef(pd); g_wrUnref(pd); ok = 0; break; }
      for (int i = 0; i < cnt; i++) Apply(it[i], kWrAll, g_wr.reT[0], g_wr.reT[1]);
      free(it);
      if (!WrPondSurface(pd)) { g_wrRef(pd); g_wrUnref(pd); ok = 0; break; }   // G-625 (main thread: the strip step)
      g_wrRef(pd);
      if (!WrVecAdd(g_wr.wm + 0x100, pd)) { g_wrUnref(pd); ok = 0; break; }
      WrPondGrid(pd);   // G-626
      back.p = pd; g_wrRePonds++;
    }
    g_wr.re[g_wr.nRe++] = back;
    e.kind = 0;   // no longer held
  }
  // compact on both paths (F14): what came back leaves the held list, so the rollback has room for every entry of re[]
  int o = 0; for (int h = 0; h < g_wr.nHeld; h++) if (g_wr.held[h].kind) g_wr.held[o++] = g_wr.held[h];
  g_wr.nHeld = o; g_wr.nPlan = 0;
  if (roads) RoadsDirty(g_wr.rn);
  int ponds = 0; for (int k = 0; k < g_wr.nRe; k++) ponds += g_wr.re[k].kind == 'p';
  if (ok && ponds && !WrWaterRebuild("re-entry")) ok = 0;   // G-626 (the rollback takes the ponds out again)
  if (g_wr.nRe || !ok) Log("R-9 re-entry: %d held roads and ponds back at shift (%g, %g), %d still held%s", g_wr.nRe, g_wr.reT[0], g_wr.reT[1], g_wr.nHeld, ok ? "" : "; a step failed (the rollback holds them again)");
  return ok;
}
// rollback (before R9Undo): what came back is held again, at the world-file place
// F2: only the run whose strip step re-entered them (reThisRun, cleared by FreeRun through WrRunEnd)
static void WrReenterUndo() {
  if (!g_wr.reThisRun) return;
  int roads = 0, ponds = 0;
  for (int k = g_wr.nRe - 1; k >= 0; k--) {
    WrHeld e = g_wr.re[k];
    if (g_wr.nHeld >= kWrHeldCap) {   // F14: no room (never by construction): it stays in EA's list where it came back, not leaked
      SetDamaged("wr-held-full: a re-entered road or pond could not be held again at the rollback"); continue; }
    if (e.kind == 'r') { Apply(WrRoadItem(e), kWrAll, -g_wr.reT[0], -g_wr.reT[1]); WrVecDel(g_wr.rn + e.list, e.p); roads++; }
    else { WrPondGrid(e.p); WrVecDel(g_wr.wm + 0x100, e.p); g_wrUnref(e.p); e.p = 0; ponds++; }   // EA's count back to 0 destroys the rebuilt pond
    g_wr.held[g_wr.nHeld++] = e;
    g_wrReUndone++;
  }
  if (roads) RoadsDirty(g_wr.rn);
  if (ponds && !WrWaterRebuild("rollback")) SetDamaged("wr-water-grid: the routing water grid was not rebuilt after the rollback took a pond out (G-626)");
  g_wr.nRe = 0; g_wr.reThisRun = 0;
}
static void WrRunEnd() { g_wr.nRe = 0; g_wr.reThisRun = 0; }   // FreeRun (F2)
