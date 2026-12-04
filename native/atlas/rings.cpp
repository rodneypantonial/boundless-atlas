// Rings: EA distance fog set from the ring sizes, the imposter pager (D0 veto) and the paged-lot save guard (docs/029,
// designs docs/021 §7 and §9, docs/019 §T). Compiled into atlas.asi beside atlas.cpp; starts itself from a static
// initializer like pagedlots.cpp. Steam 1.67 only (link stamp and image size); every switch off by default.
//
// [Rings] Fog=1           writes EA's fog distance inputs on the sky object (sky = [[0x11ECBC4] + 0x64]): the near pair
//                         at sky+0x840 and the far pair at sky+0x850, each (start, end, start, start), both set to
//                         (start, end) from the rings: start = (D1Rings - 1) * SquareM, end = D1Rings * SquareM (1536 m
//                         and 2048 m at the defaults). EA recomputes FogParams (sky+0x7A0) from them every frame in
//                         0xC13310. Data writes only, no hook. The curves at sky+0x860 / +0x870 are not touched. The
//                         script half calls Tick every sim tick: four compares; a write only when EA re-read its config
//                         (0xC128C0) or at the first tick. The originals are restored at world quit and when the switch
//                         is turned off in atlas.ini during play (re-read every 200 ticks), and only when our values are
//                         still there. Apex draws the frame on the bridge: we log what EA computes (read-back of
//                         FogParams), not what Apex draws.
// [Rings] ImposterPager=1 a hook on the shown test of LotRenderer_Update 0xAEB2E0 (call 0x7E94E0 at 0xAEB34F; imposter
//                         state = LotRenderer+0x370), passed every frame by each lot with mask 0 and no detailed view; EA
//                         calls its show path 0xAD9F80 only for a lot not shown yet. A lot whose 512 m square is D0 (more than D1Rings squares from
//                         every viewer point) is not shown, and a shown one is freed with EA's own 0xAD9C00 (scene
//                         remove + release of the three scene objects) and marked not shown (+0x14). When the lot
//                         leaves D0 the veto lifts and EA's show path loads it again on the next frame. Never vetoed:
//                         EA's build running (+0x15) or a rebuild pending (+0x24), the active lot (lot+0xC1), and every
//                         lot the script half flags exempt (household home, active lot) or that is near a viewer point.
//                         Viewer points (script half): camera target, every Sim of the active household, the selected
//                         Sim, every Sim of unknown scope. No household = no viewer = nothing vetoed. The set is lifted
//                         outside live mode, in map view, during a save and travel.
// [PagedLots] SaveGuard=1 (a) a veto at the entry of Lot_MarkImposterDirty 0xAC3680 (World.RegenImposter's only caller
//                         is the script call at 0x784F74) for a lot that is paged out: the rebuild is owed and the script
//                         half asks for it after page-in; (b) a gate at the entry of the save script call
//                         LoadSaveManager_SaveGame_Impl 0x742A50 (cdecl handle, isTravelSave, isTraveling): a normal save
//                         is refused with code 4281420 while a block is set (P1 damaged, P1 page-out cycle open, loader A,
//                         harness test); EA shows its "save failed, error code" dialog and the file on disk is not
//                         touched (docs/353 rule 3 of sims3-modernization). A travel save cannot be refused: it is saved
//                         and logged. While a lot is paged, its imposter dirty byte lot+0xBA is held at 0 for the save
//                         (the rebuild gate 0xAD9730 then copies the stored imposter instead of baking an empty lot) and
//                         put back after it.
// [Rings] EdgeClouds=1    script half only: Island Paradise's hidden-island cloud effect (the first name of
//                         UnchartedIslandMarker.kEffectNames, about 100 m) placed along the D1 / D0 border around the
//                         camera's square, at most MaxClouds (48) effects, rebuilt when the camera changes square,
//                         removed at world quit, outside live mode, in map view and on switch-off. A visual only; no
//                         World_SetUnchartedLot (its radius never shrinks and discovery hands the lot over).
// [Rings] FogStages=1     docs/022 §8.8.29 item 5 step 4 (script half Fog.cs, pure part FogCore.cs): progressive fog per
//                         2048 m tile: general (terrain not ready) -> terrain (ground clear, a cloud per pending lot) ->
//                         lot-ready; "Fog tile", "Fog lot" and "Fog cost" lines. Native keeps the switch, the clouded-lot
//                         table the script half pushes every pager update (AtlasFogLotClouded: lane D's loader budget) and
//                         the producers' terrain marks (AtlasFogMarkTile: R-9 strip build, tile-local load).
// [Rings] CrossGate=1     step 5: SimRoutingComponent / CarRoutingComponent.DoRoute hold a route into a pending lot or tile
//                         (script half only; "Edge hold" lines). Household never moved; see FogCore.Gate.
// [Rings] Prefetch=1      step 6: pending terrain tiles first (AtlasFogNextTerrain for the producer), then the nearest born
//                         lots, paged in by Born.Tick as speculative work; prefetch hits on the cost line.
// [Rings] Verbose=1       one set line per pager update and a fog read-back per minute. Default 0: lines only on change.
// [Pixels] Table=1        docs/066 PX-1: the pixel table (64 m pixels: lot -> centre pixel, pixel -> lots) built once per
//                         world load from every lot's centre (the script half walks LotManager.AllLots) and the world
//                         bounds WM+0xB4..+0xC0 read at that moment; one summary line. Our own allocation, freed at world
//                         start and quit. The pure part is pixelcore.h (offline check native/atlas/test-pixels). A window
//                         shift ([Rebase] slide) makes it stale: nothing is rated on it, PxStale drops it with the tiers,
//                         seen marks and fill, and the script half feeds the lots again (after the slide, within 30 ticks).
// [Pixels] Rings=1        docs/066 PX-2: every pager update (30 sim ticks) rates each pixel by its Chebyshev distance in
//                         pixels to the nearest viewer point (the pager's viewer set: camera target, household, selected
//                         and unknown-scope Sims, plus the route ends of those Sims and of their routes held at the edge:
//                         PxGoal, rings only): R0 <= R0 (6), R1 <= R1 (9), R2 <= R2 (0 = no R3), else R3, with one
//                         pixel of hysteresis. Rated only when the pager's reason is "ok" (live mode, a household): map
//                         view, saves, travel and no household keep the last tiers. A log only until PX-5 reads it.
// [Pixels] MapHold=1      docs/066 PX-4: while the map view is open (the script half reports each change of
//                         CameraController.IsMapViewModeEnabled at once) no camera or speculative page-in starts (Born
//                         asks PxAsk), the PX-3 fill waits and the pager commits no new veto (a demotion); work for a
//                         household, selected or unknown-scope Sim still runs. Nothing is taken from a queue while held.
// [Pixels] MapClouds=1    docs/066 PX-4 marker: in map view, Island Paradise's cloud effect (EdgeClouds' effect, up to
//                         MaxClouds) on the pixels holding a lot that no viewer had within R0 pixels in live mode this
//                         session, nearest the camera target first; placed again when the camera changes square.
// [Pixels] Fill=1         docs/066 PX-3: when the map view closes a fill starts: born lots (docs/036; the only lots that
//                         page in during play) load in pixel order, the TTV-0 set first (camera target's pixel, then
//                         each household-viewer pixel), then rings out from the camera pixel, nearest first, up to born's
//                         reach ([PagedLots] FarM + one pixel; FillM > 0 only shortens it). Born.Tick takes FillLots lots per second
//                         (its own one-per-second slot, not while paused) through PxFillNext; backed-off lots are left out.
//                         With [Rings] Fog=1 the fog end follows the
//                         loaded radius (complete rings around the camera position x 64 m, never nearer than the docs/029
//                         start unless the camera target's pixel is pending; start 512 m inside it): inward at once, outward at most
//                         FogStepM per update (30 ticks); the fill ends when every ring is in and the fog is back at the
//                         docs/029 pair, after FillMaxS seconds, or when the map opens again (fog back at once).
//
// Log (atlas.log, tags atlas:rings / atlas:fog / atlas:imp / atlas:saveguard): start line with the switches read back,
// the shape check and the self-check; one line per decision (fog apply / restore, veto / reshow / drop / shown per lot,
// save refuse / allow, regen blocked); FAULT lines always; repeated kinds rate-limited (first 20 each, then counted in
// the summary). Counters in the summary line (every 5 min, at world quit, on Status).
//
// Household Sims: the pager only hides a far lot's picture; it never changes a Sim, and household lots are never vetoed
// (exempt + viewer points). The fog is drawn only. The save guard never changes a Sim either.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "atlas_mem.h"
#include "atlas_icall.h"
#include "selfscope.h"
#include <math.h>
#include "pixelcore.h"

#define RINGS_VERSION 8  // 7: pager hook on the shown test 0xAEB34F (frees lots shown before D0), save guard travel = isTravelSave only; 2: the save guard decides in the managed SaveBracket gate; 0x742A50 is the backstop; 3: [Pixels] Table (docs/066 PX-1); 4: [Pixels] Rings (PX-2); 5: MapHold, MapClouds (PX-4); 6: Fill (PX-3); 8: docs/066 review 2026-12-04 (fill reach FarM + one pixel, fog from the eye with a floor, PxGoal / PxBackoff / PxStale, no fill in a pause)
extern const int g_verRings = RINGS_VERSION;  // atlas.cpp start line
static const int kFogVersion = 1;  // [Rings] FogStages / CrossGate / Prefetch (docs/022 §8.8.29 item 5), read back by the start line
typedef unsigned __int64 u64;

void AtlasLogV(const char* fmt, va_list a);  // atlas.cpp

#define RD(addr) (*(DWORD*)(DWORD_PTR)(addr))
#define RB(addr) (*(BYTE*)(DWORD_PTR)(addr))

static bool g_selfTest;  // the self-check drives the real paths: only its own lines reach the log
static void Log(const char* fmt, ...) {
  if (g_selfTest && strncmp(fmt, "atlas:rings self-check", 22)) return;
  va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a);
}

// ---- rate limit: first kFirst lines of a kind, then counted ----
enum { kFogApply, kFogReadback, kImpVeto, kImpReshow, kImpDrop, kImpShown, kSaveDecide, kRegen, kDirtyHeld, kScript, kPxRings, kPxFill, kKinds };
static volatile LONG g_lines[kKinds], g_quiet;
static const LONG kFirst = 20;
static bool Allow(int kind) {
  if (InterlockedIncrement(&g_lines[kind]) <= kFirst) return true;
  InterlockedIncrement(&g_quiet);
  return false;
}

// ---- config ----
static int g_fogOn, g_impOn, g_guardOn, g_verbose, g_squareM = 512, g_d1Rings = 4, g_cloudsOn, g_maxClouds = 48;
static float g_fogStart, g_fogEnd;
static char g_ini[MAX_PATH];
static bool g_fogLive, g_impLive, g_guardLive;  // switch on, shape matched, hooks in
static bool g_fogOk, g_impHooked;               // what Reread may turn back on
static bool g_cloudsLive;                       // EdgeClouds: script only (effects), native keeps the switch
static bool g_impFaulted, g_fogFaulted;          // sticky for the session: after a fault Reread never turns the feature back on
static volatile LONG g_cloudCount;              // effects the script half holds (left-at-save check)

static const DWORD kHostStamp = 0x52DEC247, kHostSize = 0x00E5A000;
static const DWORD kWorldMgrPP = 0x011ECBC4, kLotVtable = 0x01065268;
static const DWORD aShow = 0x00AD9F80, aImpFree = 0x00AD9C00, aMarkDirty = 0x00AC3680, aSaveImpl = 0x007692B0, aSave = 0x00742A50;

static bool Readable(DWORD addr, SIZE_T n) { return AtlasReadable((DWORD_PTR)addr, n); }  // atlas_mem.h: every region the range spans

// ---- fog ----
// near pair at +0x840 and far pair at +0x850, each (start, end, start, start): 0xC128C0 builds them from FogDistances
// (a, b, c, d) as (a, c, a, a) and (b, d, b, b) [verified 0xC12E66..0xC12E85]; 0xC13310 takes min(weather, near) and
// lerps to far by the zoom factor [verified 0xC1335F..0xC133A7].
static void FogWant(float s, float e, float* v) { v[0] = s; v[1] = e; v[2] = s; v[3] = s; v[4] = s; v[5] = e; v[6] = s; v[7] = s; }
// FogParams = (-1 / (end - start), end / (end - start), factor, curve) [verified 021 §7]; false when not decodable
static bool FogDecode(const float* p, float* s, float* e) {
  if (!(p[0] < 0)) return false;
  float range = -1.0f / p[0];
  *e = p[1] * range; *s = *e - range;
  return true;
}
static DWORD Sky() {
  if (!Readable(kWorldMgrPP, 4)) return 0;
  DWORD wm = RD(kWorldMgrPP);
  if (!Readable(wm, 0x68) || !RB(wm + 0x41)) return 0;  // no world loaded
  DWORD sky = RD(wm + 0x64);
  return Readable(sky + 0x790, 0xF0) ? sky : 0;
}
static struct { DWORD sky; bool have; float orig[8], last[8]; int readbackIn; } g_fog;  // last: what we wrote last
static volatile LONG g_fogApplies, g_fogReapplies, g_fogRestores, g_fogKept, g_fogMoves;
static float g_wantS, g_wantE;       // what FogTick writes: the docs/029 pair, or PX-3's while a fill runs
static char g_fogRead[64] = "none";

static void FogReadback(DWORD sky) {
  float s = 0, e = 0;
  if (!FogDecode((const float*)(DWORD_PTR)(sky + 0x7A0), &s, &e)) { _snprintf(g_fogRead, sizeof g_fogRead, "undecodable"); return; }
  bool match = fabsf(s - g_wantS) < 1.0f && fabsf(e - g_wantE) < 1.0f;
  _snprintf(g_fogRead, sizeof g_fogRead, "%.0f-%.0f %s", s, e, match ? "match" : "differs");
  if (Allow(kFogReadback) || g_verbose)
    Log("atlas:fog readback sky=0x%08lX FogParams start=%.0f end=%.0f want=%.0f-%.0f %s", sky, s, e, g_wantS, g_wantE,
        match ? "match" : "differs (camera zoomed in below 200 m, weather or regional fog nearer, or under water)");
}

static void FogTick() {
  DWORD sky = Sky();
  if (!sky) return;
  float* cur = (float*)(DWORD_PTR)(sky + 0x840);
  float want[8]; FogWant(g_wantS, g_wantE, want);
  if (sky != g_fog.sky) { g_fog.sky = sky; g_fog.have = false; }
  if (!memcmp(cur, want, sizeof want)) {
    if (g_fog.readbackIn > 0 && --g_fog.readbackIn == 0) FogReadback(sky);
    return;
  }
  if (g_fog.have && !memcmp(cur, g_fog.last, sizeof want)) {  // our own last write: the want moved (PX-3 fill), EA's originals stay
    memcpy(cur, want, sizeof want); memcpy(g_fog.last, want, sizeof want);
    InterlockedIncrement(&g_fogMoves);
    return;
  }
  const char* why = g_fog.have ? "config-reread" : "first";
  memcpy(g_fog.orig, cur, sizeof want); g_fog.have = true;
  memcpy(cur, want, sizeof want); memcpy(g_fog.last, want, sizeof want);
  InterlockedIncrement(why[0] == 'f' ? &g_fogApplies : &g_fogReapplies);
  g_fog.readbackIn = 30;
  if (Allow(kFogApply))
    Log("atlas:fog apply why=%s sky=0x%08lX near %.0f-%.0f far %.0f-%.0f -> %.0f-%.0f", why, sky, g_fog.orig[0], g_fog.orig[1], g_fog.orig[4], g_fog.orig[5], g_wantS, g_wantE);
}

static void FogRestore(const char* why) {
  if (!g_fog.have) return;
  g_fog.have = false;
  DWORD sky = Sky();
  if (!sky || sky != g_fog.sky) { InterlockedIncrement(&g_fogKept); Log("atlas:fog restore-skip why=%s sky gone (the world's own values come with the next load)", why); return; }
  float* cur = (float*)(DWORD_PTR)(sky + 0x840);
  if (memcmp(cur, g_fog.last, sizeof g_fog.last)) { InterlockedIncrement(&g_fogKept); Log("atlas:fog restore-skip why=%s EA re-read its config since (its values are in place)", why); return; }
  memcpy(cur, g_fog.orig, sizeof g_fog.orig);
  InterlockedIncrement(&g_fogRestores);
  Log("atlas:fog restore why=%s sky=0x%08lX near %.0f-%.0f far %.0f-%.0f", why, sky, g_fog.orig[0], g_fog.orig[1], g_fog.orig[4], g_fog.orig[5]);
}

// ---- id sets (linear probing, key 0 = empty; lot ids are never 0) ----
struct IdSet { u64* keys; DWORD cap, n; };
static DWORD Hash(u64 k) { k ^= k >> 33; k *= 0xFF51AFD7ED558CCDull; k ^= k >> 33; return (DWORD)k; }
static bool SetHas(const IdSet* s, u64 k) {
  if (!s->n || !k) return false;
  DWORD m = s->cap - 1;
  for (DWORD i = Hash(k) & m; s->keys[i]; i = (i + 1) & m) if (s->keys[i] == k) return true;
  return false;
}
static bool SetAdd(IdSet* s, u64 k) {
  if (!k) return false;
  if ((s->n + 1) * 2 > s->cap) {
    DWORD cap = s->cap ? s->cap * 2 : 64;
    u64* keys = (u64*)calloc(cap, sizeof(u64));
    if (!keys) return false;
    IdSet t = { keys, cap, 0 };
    for (DWORD i = 0; i < s->cap; i++) if (s->keys[i]) SetAdd(&t, s->keys[i]);
    free(s->keys); *s = t;
  }
  DWORD m = s->cap - 1, i = Hash(k) & m;
  for (; s->keys[i]; i = (i + 1) & m) if (s->keys[i] == k) return false;
  s->keys[i] = k; s->n++;
  return true;
}
static bool SetDel(IdSet* s, u64 k) {  // backward-shift delete
  if (!s->n || !k) return false;
  DWORD m = s->cap - 1, i = Hash(k) & m;
  while (s->keys[i] && s->keys[i] != k) i = (i + 1) & m;
  if (!s->keys[i]) return false;
  s->keys[i] = 0; s->n--;
  for (DWORD j = (i + 1) & m; s->keys[j]; j = (j + 1) & m) {
    DWORD h = Hash(s->keys[j]) & m;
    if (((j - h) & m) >= ((j - i) & m)) { s->keys[i] = s->keys[j]; s->keys[j] = 0; i = j; }
  }
  return true;
}
static void SetClear(IdSet* s) { if (s->keys) memset(s->keys, 0, s->cap * sizeof(u64)); s->n = 0; }

// ---- rings (pure, self-checked) ----
static const int kMaxViewers = 64;
static int g_vx[kMaxViewers], g_vz[kMaxViewers], g_viewers; static bool g_viewerOverflow;
static int g_vpx[kMaxViewers], g_vpz[kMaxViewers];  // the same viewer points as 64 m pixels (docs/066 PX-2)
static int g_vmx[kMaxViewers], g_vmz[kMaxViewers];  // and in whole metres, for [Rebase] StripPrebuild's direction pick
static int Sq(float v) { return (int)floorf(v / (float)g_squareM); }
static int RingOf(int sx, int sz) {
  int best = 0x7FFFFFFF;
  for (int i = 0; i < g_viewers; i++) {
    int dx = abs(sx - g_vx[i]), dz = abs(sz - g_vz[i]), r = dx > dz ? dx : dz;
    if (r < best) best = r;
  }
  return best;
}
// Viewer points as square centres in metres, for the terrain pager's prefetch (terrainpager.cpp). Read without a lock:
// a torn list only moves a prefetch, never a result. 0 when the rings are off or no viewer is set.
int AtlasRingsViewers(float* xm, float* zm, int max) {
  int n = g_viewers < max ? g_viewers : max;
  for (int i = 0; i < n; i++) { xm[i] = (g_vx[i] + 0.5f) * (float)g_squareM; zm[i] = (g_vz[i] + 0.5f) * (float)g_squareM; }
  return n;
}
// 1 = the lot's square is D0 (veto); never with no viewer point, an overflowed viewer list, or an exempt lot
static int LotIsD0(float x, float z, int exempt) {
  if (exempt || !g_viewers || g_viewerOverflow) return 0;
  return RingOf(Sq(x), Sq(z)) > g_d1Rings ? 1 : 0;
}

// ---- pixels (docs/066; pure part in pixelcore.h). Sim thread only: the script half's tick and pager update ----
static int g_pxTableOn, g_pxRingsOn, g_pxHoldOn, g_pxCloudsOn;  // [Pixels] Table, Rings, MapHold, MapClouds read at boot
static PxHold g_hold;                // PX-4: on while the map view is open (MapHold=1)
static ULONGLONG g_holdSince;
static unsigned char* g_seen;        // PX-4 marker: pixels a viewer had within R0 in live mode this session
static int g_cloudPix[256], g_cloudPixN;
static int g_pxFillOn, g_fillLots = 1, g_fillM, g_fillMaxS = 120, g_fogStepM = 64;  // [Pixels] Fill and its tunables
static PxFill g_fill;                // PX-3: the fill running since the map view closed
static ULONGLONG g_fillSince;
static int g_fills;                  // fills started this session (summary)
static unsigned char* g_pend;        // PX-3: lots still to load per pixel, refreshed each update
static const int kPendCap = 1024;    // born keeps at most 512 (kBornMax)
static u64 g_pendIds[kPendCap];
int AtlasBornPending(u64* out, int cap);  // born.inl
int AtlasFarM();                          // pagedlots.cpp: [PagedLots] FarM, born's reach around the camera and household Sims
void AtlasRebaseShiftNow(int out[2]);     // rebase-pageshift.inl: the window shift (metres) right now
static const int kBackCap = 64;      // backed-off lots past this still count as pending (Born skips them itself)
static u64 g_backIds[kBackCap]; static int g_backN;  // PX-3: born lots backed off after a failed page-in, fed each pager update
static int g_eyeX, g_eyeZ; static bool g_eyeSet;     // PX-3: the camera position's pixel this update (the fog is measured from the eye)
static int g_vgx[kMaxViewers], g_vgz[kMaxViewers], g_goals; static bool g_goalOverflow;  // PX-2: where household-scope Sims are going (pixels)
static PxFrame g_pxFrame;            // the window shift the table was built at
static PxRingCfg g_pxCfg = { 6, 9, 0 };
static PxRings g_pxRings;
static bool g_pxLive;                // a Pixels switch on and the pixel self-check passed
static PxTable g_px;                 // built at world load and after a window shift; empty before and after
static PxLot* g_pxIn; static int g_pxInN, g_pxInCap;  // lot centres fed by the script half, consumed by the build

// the table and everything keyed on its pixels; the map view hold stays as it is
static void PxDrop() {
  PxFillFree(&g_fill); free(g_pend); g_pend = NULL; g_wantS = g_fogStart; g_wantE = g_fogEnd;
  PxFree(&g_px); PxRingsFree(&g_pxRings); free(g_seen); g_seen = NULL; g_cloudPixN = 0; free(g_pxIn); g_pxIn = NULL; g_pxInN = g_pxInCap = 0; g_pxFrame.have = 0;
}
static void PxReset() { PxDrop(); PxHoldSet(&g_hold, 0); }
// the window shifted since the table was built (docs/022 window mode: every position moved)
static bool PxStaleNow() { int s[2]; AtlasRebaseShiftNow(s); return PxFrameStale(&g_pxFrame, s[0], s[1]) != 0; }
static int g_pxChecks, g_pxFails; static const char* g_pxFirstFail;
static void PxBootChk(bool ok, const char* what) { g_pxChecks++; if (!ok) { g_pxFails++; if (!g_pxFirstFail) g_pxFirstFail = what; Log("atlas:pixels self-check FAIL %s", what); } }

// ---- imposter pager ----
static SRWLOCK g_d0Lock = SRWLOCK_INIT;
static IdSet g_d0, g_build;            // g_d0 read on the main thread under the lock; g_build sim thread only
static IdSet g_dropped;                // main thread only
static volatile LONG g_droppedClear;   // set by the sim thread at world quit, done by the main thread
static volatile LONG g_vetoes, g_drops, g_shown, g_skipBuild, g_skipActive, g_setChanges, g_faults;
static int g_liftWhy = -1;             // last commit reason (0 = set in force)
static const char* const kLiftWhy[] = { "ok", "not-live", "map-view", "no-household", "save", "world-quit", "switch-off", "travel" };

static void __fastcall ImpFreeEA(BYTE* imp) { ((void(__fastcall*)(BYTE*, void*))(DWORD_PTR)aImpFree)(imp, 0); }
static void(__fastcall* g_impFree)(BYTE*) = ImpFreeEA;  // the self-check puts a fake here

static int ImpVetoBody(BYTE* imp, const char** step) {
  if (g_droppedClear) { SetClear(&g_dropped); g_droppedClear = 0; }
  *step = "lookup";
  u64 id = *(u64*)(imp + 0x30);
  AcquireSRWLockShared(&g_d0Lock); bool d0 = SetHas(&g_d0, id); ReleaseSRWLockShared(&g_d0Lock);
  if (!d0) {
    if (g_dropped.n && SetDel(&g_dropped, id)) {
      InterlockedIncrement(&g_shown);
      if (Allow(kImpShown)) Log("atlas:imp shown lot=0x%016I64X EA show path runs again (left D0)", id);
    }
    return 0;
  }
  if (imp[0x15] || imp[0x24]) { InterlockedIncrement(&g_skipBuild); return 0; }  // EA's build running or a rebuild pending: EA first
  DWORD lot = *(DWORD*)(imp + 0x2C);
  if (lot && (!Readable(lot, 0x430) || RD(lot) != kLotVtable || RB(lot + 0xC1))) { InterlockedIncrement(&g_skipActive); return 0; }  // active or not a plain lot
  InterlockedIncrement(&g_vetoes);
  if (*(DWORD*)(imp + 8) || *(DWORD*)(imp + 0xC) || *(DWORD*)(imp + 0x10) || imp[0x14]) {
    *step = "free (0xAD9C00)";
    g_impFree(imp);
    imp[0x14] = 0;
    SetAdd(&g_dropped, id);
    InterlockedIncrement(&g_drops);
    if (Allow(kImpDrop)) Log("atlas:imp drop lot=0x%016I64X imposter freed (D0)", id);
  }
  return 1;
}
static int Fault(const char* area, const char* step, const EXCEPTION_POINTERS* x) {
  InterlockedIncrement(&g_faults);
  Log("atlas:%s FAULT step=%s code=0x%08lX at 0x%p", area, step, x->ExceptionRecord->ExceptionCode, x->ExceptionRecord->ExceptionAddress);
  return EXCEPTION_EXECUTE_HANDLER;
}
// 1 = veto (the stub returns), 0 = EA's show path
static int __fastcall ImpVeto(BYTE* imp) {
  if (!g_impLive) return 0;
  const char* step = "enter";
  __try { return ImpVetoBody(imp, &step); }
  __except (Fault("imp", step, GetExceptionInformation())) { g_impLive = false; g_impFaulted = true; Log("atlas:imp FAULT pager off for the session (fallback: EA shows every imposter)"); return 0; }
}
// The hook is the shown test in LotRenderer_Update: the call 0x7E94E0 (returns imposter+0x14) at 0xAEB34F. EA calls the
// show path 0xAD9F80 only when that byte is 0, so a veto at the show entry never saw a lot that was shown before its
// square went D0 (the 12-03 rings runs: vetoes=0 drops=0). Here every lot with mask 0 and no detailed view passes each
// frame: a D0 lot is freed once and reported shown, so EA skips its show path; any other lot gets EA's byte. The other
// show callers (0xADA542 after a rebuild, 0xAE60F8, 0xAE6356, 0xAEA5DB) stay EA's; a D0 lot one of them shows is freed
// again by the next frame's update.
static int __fastcall ImpGate(BYTE* imp) { return ImpVeto(imp) ? 1 : imp[0x14]; }
static __declspec(naked) void ImpStub() { __asm {
  push ecx
  call ImpGate
  pop ecx
  push 0x00AEB354
  ret
} }

static void Commit(int why) {
  if (why) SetClear(&g_build);
  if (why == 5 || why == 6) g_droppedClear = 1;  // world quit, switch-off: the main thread forgets what it freed
  DWORD added = 0, removed = 0;
  for (DWORD i = 0; i < g_build.cap; i++) {
    u64 k = g_build.keys[i];
    if (k && !SetHas(&g_d0, k)) { added++; if (Allow(kImpVeto)) Log("atlas:imp veto lot=0x%016I64X why=D0 ring>%d", k, g_d1Rings); }
  }
  for (DWORD i = 0; i < g_d0.cap; i++) {
    u64 k = g_d0.keys[i];
    if (k && !SetHas(&g_build, k)) { removed++; if (Allow(kImpReshow)) Log("atlas:imp reshow lot=0x%016I64X why=%s", k, why ? kLiftWhy[why] : "left-D0"); }
  }
  AcquireSRWLockExclusive(&g_d0Lock);
  IdSet t = g_d0; g_d0 = g_build; g_build = t;
  ReleaseSRWLockExclusive(&g_d0Lock);
  if (added || removed) InterlockedIncrement(&g_setChanges);
  if (why != g_liftWhy) Log("atlas:imp set why=%s d0=%lu viewers=%d%s", kLiftWhy[why], g_d0.n, g_viewers, g_viewerOverflow ? " (viewer list full: nothing vetoed)" : "");
  else if (added || removed || g_verbose) Log("atlas:imp set why=%s d0=%lu +%lu -%lu viewers=%d", kLiftWhy[why], g_d0.n, added, removed, g_viewers);
  g_liftWhy = why;
}

// ---- save guard ----
static CRITICAL_SECTION g_cs;
static const int kSources = 7;  // 5 "rebase-damaged": rebase.cpp SetDamaged (docs/031 C6); 6 "born-partial": born.inl (docs/036)
static const char* const kSrc[kSources] = { "p1-damaged", "p1-pageout-open", "loadA", "harness-test", "paged-list-full", "rebase-damaged", "born-partial" };
static volatile LONG g_refusePending = -1;  // source of the last refusal, read by the script half for its notification
static char g_block[kSources][160];
struct Paged { u64 id; DWORD lot; bool owed; };
static Paged g_paged[16]; static int g_pagedN;
static u64 g_owed[16]; static int g_owedN;
static volatile LONG g_refused, g_allowed, g_travel, g_regenBlocked, g_dirtyHeld;
static const DWORD kRefuseCode = 4281420;  // 'ATL': never one of EA's eLoadSaveErrorCode values (0..17)

// Shared helper for P1 (pagedlots.cpp), loader A and the script half: why = NULL or "" clears the source.
void AtlasSaveBlock(int src, const char* why) {
  if (src < 0 || src >= kSources) return;
  EnterCriticalSection(&g_cs);
  bool was = g_block[src][0] != 0, now = why && *why;
  if (now) { strncpy(g_block[src], why, sizeof g_block[src] - 1); g_block[src][sizeof g_block[src] - 1] = 0; } else g_block[src][0] = 0;
  LeaveCriticalSection(&g_cs);
  if (was != now && (g_guardLive || g_verbose)) Log("atlas:saveguard block src=%s %s%s", kSrc[src], now ? "set why=" : "cleared", now ? why : "");
}
// P1 calls this after a drop (on = 1) and after the page-in (on = 0).
void AtlasPagedLot(u64 id, DWORD lot, int on) {
  EnterCriticalSection(&g_cs);
  int i = 0;
  while (i < g_pagedN && g_paged[i].id != id) i++;
  bool full = false;
  if (on && i == g_pagedN) {
    if (g_pagedN < 16) { g_paged[g_pagedN].id = id; g_paged[g_pagedN].lot = lot; g_paged[g_pagedN].owed = false; g_pagedN++; } else full = true;
  } else if (!on && i < g_pagedN) {
    if (g_paged[i].owed) { if (g_owedN < 16) g_owed[g_owedN++] = id; else full = true; }
    g_paged[i] = g_paged[--g_pagedN];
  }
  LeaveCriticalSection(&g_cs);
  if (full) {  // a lot we cannot track could bake an empty imposter into the save: refuse saves for this world
    Log("atlas:saveguard FAULT step=paged-list lot=0x%016I64X list full (16)", id);
    AtlasSaveBlock(4, "the paged-lot list is full: a lot's imposter bake could not be held");
  }
  if (g_guardLive || g_verbose) Log("atlas:saveguard paged lot=0x%016I64X %s", id, on ? "on (imposter rebuild and save bake held)" : "off");
}
static bool Paged_(u64 id) { for (int i = 0; i < g_pagedN; i++) if (g_paged[i].id == id) return true; return false; }
// rebase R-9 (docs/022 §8.8.16): a lot P1 dropped and has not paged in again is an empty shell
bool AtlasLotPaged(u64 id) { EnterCriticalSection(&g_cs); bool r = Paged_(id); LeaveCriticalSection(&g_cs); return r; }

static int __fastcall RegenGuard(DWORD lot) {
  if (!g_guardLive || !lot) return 0;
  u64 id = RD(lot + 0x48) | (u64)RD(lot + 0x4C) << 32;
  EnterCriticalSection(&g_cs);
  bool paged = Paged_(id);
  for (int i = 0; paged && i < g_pagedN; i++) if (g_paged[i].id == id) g_paged[i].owed = true;
  LeaveCriticalSection(&g_cs);
  if (!paged) return 0;
  InterlockedIncrement(&g_regenBlocked);
  if (Allow(kRegen)) Log("atlas:saveguard regen-blocked lot=0x%016I64X why=paged (rebuild owed after page-in)", id);
  return 1;
}
static __declspec(naked) void RegenStub() { __asm {
  push ecx
  call RegenGuard
  pop ecx
  test eax, eax
  jz pass
  ret
pass:
  push esi
  mov esi, ecx
  cmp dword ptr [esi + 0x364], 0
  push 0x00AC368A
  ret
} }

static __declspec(naked) DWORD __cdecl SaveOrigEA(DWORD, DWORD, DWORD) { __asm {
  push esi
  mov eax, 0x007692B0
  call eax
  push 0x00742A56
  ret
} }
static DWORD(__cdecl* g_saveOrig)(DWORD, DWORD, DWORD) = SaveOrigEA;  // the self-check puts a fake here

static int BlockReason(char* why, size_t cap) {
  int src = -1;
  EnterCriticalSection(&g_cs);
  for (int i = 0; i < kSources && src < 0; i++) if (g_block[i][0]) { src = i; strncpy(why, g_block[i], cap - 1); why[cap - 1] = 0; }
  LeaveCriticalSection(&g_cs);
  return src;
}
static DWORD __cdecl SaveEntry(DWORD handle, DWORD travelSave, DWORD traveling) {
  if (!g_guardLive) return g_saveOrig(handle, travelSave, traveling);
  // travel = isTravelSave only (low byte: EA reads it with cmp byte ptr at 0xAB1049, 0xAB1117, 0xAB1319). isTraveling is
  // OptionsModel.SaveGame's HasTravelData || MovingWorldName != null: a normal, refusable menu save sets it while a trip
  // is on (EA tests it alone at 0xAB1174); SaveTravel sets both.
  bool travel = (BYTE)travelSave != 0, onTrip = (BYTE)traveling != 0;
  char why[160] = ""; int src = BlockReason(why, sizeof why);
  if (src >= 0 && !travel) {  // the SaveBracket gate (IcGate) allowed this save or is not in: a race or a missing script half
    InterlockedIncrement(&g_refused);
    InterlockedExchange(&g_refusePending, src);
    Log("atlas:saveguard backstop-refused src=%s why=%s code=%lu (the save bracket allowed it or is not in; EA's save-failed dialog)", kSrc[src], why, kRefuseCode);
    return kRefuseCode;
  }
  if (src >= 0) { InterlockedIncrement(&g_travel); Log("atlas:saveguard travel-unrefusable src=%s why=%s: saved anyway", kSrc[src], why); }
  // the save writes no vetoed state: every imposter goes back to EA for the save (the next pager update vetoes again)
  if (g_impLive) __try { Commit(4); } __except (Fault("imp", "save-lift", GetExceptionInformation())) { g_impLive = false; g_impFaulted = true; }
  if (g_cloudCount > 0) Log("atlas:clouds left-at-save n=%ld (the script half clears them when the save flag rises)", g_cloudCount);
  DWORD held[16]; u64 heldId[16]; int nHeld = 0, nPaged;
  EnterCriticalSection(&g_cs);
  nPaged = g_pagedN;
  for (int i = 0; i < g_pagedN; i++) {
    DWORD lot = g_paged[i].lot;
    if (!Readable(lot, 0x430) || RD(lot) != kLotVtable || (RD(lot + 0x48) | (u64)RD(lot + 0x4C) << 32) != g_paged[i].id) continue;
    if (RB(lot + 0xBA)) { RB(lot + 0xBA) = 0; heldId[nHeld] = g_paged[i].id; held[nHeld++] = lot; }
  }
  LeaveCriticalSection(&g_cs);
  for (int i = 0; i < nHeld; i++) { InterlockedIncrement(&g_dirtyHeld); if (Allow(kDirtyHeld)) Log("atlas:saveguard dirty-held lot=0x%016I64X lot+0xBA 0 for the save (no empty bake)", heldId[i]); }
  DWORD r = 0;
  __try { r = g_saveOrig(handle, travelSave, traveling); }
  __finally { for (int i = 0; i < nHeld; i++) RB(held[i] + 0xBA) = 1; }
  InterlockedIncrement(&g_allowed);
  if (Allow(kSaveDecide) || nPaged || g_verbose) Log("atlas:saveguard allow travel=%d paged=%d dirty-held=%d result=%lu on-trip=%d", travel ? 1 : 0, nPaged, nHeld, r, onTrip ? 1 : 0);
  return r;
}

// SaveBracket gate (Rings.cs): the same block list, asked before any save handler runs. travel = 1 for SaveTravel:
// the code is returned so the bracket can log travel-unrefusable, the save still runs. 0 = allow.
static DWORD __cdecl IcGate(int travel) {
  if (!g_guardLive) return 0;
  char why[160] = ""; int src = BlockReason(why, sizeof why);
  if (src < 0) return 0;
  if (!travel) InterlockedIncrement(&g_refused);
  Log("atlas:saveguard %s src=%s why=%s code=%lu", travel ? "gate travel-unrefusable" : "gate refuse", kSrc[src], why, kRefuseCode);
  return kRefuseCode;
}
// source of the current block (-1 none), for the gate owner's notification text
static int __cdecl IcBlockSource() { char why[160]; return g_guardLive ? BlockReason(why, sizeof why) : -1; }

// ---- hook sites ----
struct Hook { const char* name; DWORD addr; BYTE len; BYTE want[10]; void* to; };
static Hook g_hShow = { "shown test 0xAEB34F", 0x00AEB34F, 5, { 0xE8, 0x8C, 0xE1, 0xCF, 0xFF }, (void*)ImpStub };  // call 0x7E94E0
static Hook g_hRegen = { "regen 0xAC3680", 0x00AC3680, 10, { 0x56, 0x8B, 0xF1, 0x83, 0xBE, 0x64, 0x03, 0x00, 0x00, 0x00 }, (void*)RegenStub };
static Hook g_hSave = { "save 0x742A50", 0x00742A50, 6, { 0x56, 0xE8, 0x5A, 0x68, 0x02, 0x00 }, (void*)SaveEntry };  // call rel32 -> 0x7692B0
// read-only shape sites (bytes of EA's code the switches depend on)
struct Shape { const char* name; DWORD addr; BYTE len; BYTE want[8]; };
static const Shape kFogShape[] = {
  { "fog near store 0xC12E7E", 0x00C12E7E, 7, { 0x0F, 0x29, 0x86, 0x40, 0x08, 0x00, 0x00 } },
  { "fog far store 0xC12E85", 0x00C12E85, 7, { 0x0F, 0x29, 0x8E, 0x50, 0x08, 0x00, 0x00 } },
  { "fog near read 0xC1335F", 0x00C1335F, 7, { 0x0F, 0x28, 0x9E, 0x40, 0x08, 0x00, 0x00 } },
  { "fog far read 0xC13386", 0x00C13386, 7, { 0x0F, 0x28, 0x9E, 0x50, 0x08, 0x00, 0x00 } },
  { "sky 0xC6D825", 0x00C6D825, 3, { 0x8B, 0x4E, 0x64 } } };
static const Shape kImpShape[] = { { "shown branch 0xAEB354", 0x00AEB354, 4, { 0x84, 0xC0, 0x75, 0x07 } },  // test al, al; jne 0xAEB35F
                                   { "show call 0xAEB35A", 0x00AEB35A, 5, { 0xE8, 0x21, 0xEC, 0xFE, 0xFF } },
                                   { "shown byte 0x7E94E0", 0x007E94E0, 4, { 0x8A, 0x41, 0x14, 0xC3 } },  // mov al, [ecx+0x14]; ret
                                   { "free 0xAD9C00", 0x00AD9C00, 6, { 0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x08 } } };
static const Shape kGuardShape[] = { { "regen call 0x784F74", 0x00784F74, 5, { 0xE8, 0x07, 0xE7, 0x33, 0x00 } },
                                     { "save slot 0x11601E0", 0x011601E0, 4, { 0x50, 0x2A, 0x74, 0x00 } } };

static int g_shapeOk, g_shapeAll;
static bool ShapesMatch(const Shape* s, int n, const char* sw) {
  bool ok = true;
  for (int i = 0; i < n; i++) {
    g_shapeAll++;
    if (Readable(s[i].addr, s[i].len) && !memcmp((void*)(DWORD_PTR)s[i].addr, s[i].want, s[i].len)) { g_shapeOk++; continue; }
    ok = false; Log("atlas:rings shape-mismatch switch=%s site=%s", sw, s[i].name);
  }
  return ok;
}
static bool HookMatch(const Hook* h, const BYTE* at) { g_shapeAll++; bool ok = !memcmp(at, h->want, h->len); if (ok) g_shapeOk++; return ok; }
// jmp rel32 to the stub, the rest no-ops; NULL = written and read back
static const char* HookWrite(const Hook* h, BYTE* at) {
  BYTE put[10]; memset(put, 0x90, sizeof put);
  put[0] = 0xE9; DWORD rel = (DWORD)(DWORD_PTR)h->to - ((DWORD)(DWORD_PTR)at + 5); memcpy(put + 1, &rel, 4);
  DWORD old = 0;
  if (!VirtualProtect(at, h->len, PAGE_EXECUTE_READWRITE, &old)) return "VirtualProtect failed";
  memcpy(at, put, h->len);
  VirtualProtect(at, h->len, old, &old);
  FlushInstructionCache(GetCurrentProcess(), at, h->len);
  return memcmp(at, put, h->len) ? "read-back differs" : NULL;
}
static bool Install(Hook* h, const char* sw) {
  BYTE* at = (BYTE*)(DWORD_PTR)h->addr;
  if (!Readable(h->addr, h->len) || !HookMatch(h, at)) { Log("atlas:rings shape-mismatch switch=%s site=%s (another module's patch or another game build)", sw, h->name); return false; }
  const char* why = HookWrite(h, at);
  if (why) { Log("atlas:rings FAULT step=install site=%s %s", h->name, why); return false; }
  return true;
}

// ---- self-check (no game needed): rundll32 atlas.asi,AtlasSelfCheckRings, and at start before any hook is written ----
static int g_checks, g_fails;
static const char* g_firstFail;  // the first failed check of the last self-check: named on the stand-down line
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; if (!g_firstFail) g_firstFail = what; Log("atlas:rings self-check FAIL %s", what); } }
static int g_fakeFrees; static void __fastcall FakeFree(BYTE* imp) { g_fakeFrees++; *(DWORD*)(imp + 8) = 0; *(DWORD*)(imp + 0xC) = 0; *(DWORD*)(imp + 0x10) = 0; }
static DWORD g_fakeSaveCalls; static BYTE* g_fakeLot;
static BYTE g_seenBA;
static DWORD __cdecl FakeSave(DWORD, DWORD, DWORD) { g_fakeSaveCalls++; g_seenBA = g_fakeLot[0xBA]; return 0; }

static void __cdecl IcWorldStart(); static int __cdecl IcRefused();
static bool SelfCheck() {
  SelfCheckScope sc("rings");   // live state the checks drive (selfscope.h); the ini is read already
  SC_KEEP(sc, g_squareM); SC_KEEP(sc, g_d1Rings); SC_KEEP(sc, g_selfTest); SC_KEEP(sc, g_impLive); SC_KEEP(sc, g_guardLive); SC_KEEP(sc, g_impFree); SC_KEEP(sc, g_saveOrig); SC_KEEP(sc, g_hRegen); SC_KEEP(sc, g_hShow); SC_KEEP(sc, g_hSave); SC_KEEP(sc, g_liftWhy); SC_KEEP(sc, g_droppedClear); SC_KEEP(sc, g_viewers); SC_KEEP(sc, g_viewerOverflow); SC_KEEP(sc, g_d0.n); SC_KEEP(sc, g_build.n); SC_KEEP(sc, g_dropped.n); SC_KEEP(sc, g_pagedN); SC_KEEP(sc, g_owedN);
  SC_DRIVEN(sc, g_lines); SC_DRIVEN(sc, g_quiet); SC_DRIVEN(sc, g_vetoes); SC_DRIVEN(sc, g_drops); SC_DRIVEN(sc, g_shown); SC_DRIVEN(sc, g_skipBuild); SC_DRIVEN(sc, g_skipActive); SC_DRIVEN(sc, g_setChanges); SC_DRIVEN(sc, g_faults); SC_DRIVEN(sc, g_refused); SC_DRIVEN(sc, g_allowed); SC_DRIVEN(sc, g_travel); SC_DRIVEN(sc, g_regenBlocked); SC_DRIVEN(sc, g_dirtyHeld); SC_DRIVEN(sc, g_shapeOk); SC_DRIVEN(sc, g_shapeAll);
  g_checks = g_fails = 0; g_firstFail = NULL; g_selfTest = true;
  int sq = g_squareM, d1 = g_d1Rings; g_squareM = 512; g_d1Rings = 4;
  // fog vectors and the FogParams decode
  float v[8]; FogWant(1536, 2048, v);
  Chk(v[0] == 1536 && v[1] == 2048 && v[2] == 1536 && v[3] == 1536 && v[4] == 1536 && v[5] == 2048, "fog vectors (start, end, start, start)");
  float p[4] = { -1.0f / 512.0f, 2048.0f / 512.0f, 1, 1 }, s = 0, e = 0;
  Chk(FogDecode(p, &s, &e) && fabsf(s - 1536) < 0.01f && fabsf(e - 2048) < 0.01f, "FogParams decode");
  p[0] = 0; Chk(!FogDecode(p, &s, &e), "FogParams decode refuses a zero range");
  // ring math
  Chk(Sq(0) == 0 && Sq(511.9f) == 0 && Sq(512) == 1 && Sq(-0.5f) == -1, "square of a coordinate (floor)");
  g_viewers = 0; g_viewerOverflow = false;
  Chk(LotIsD0(9000, 9000, 0) == 0, "no viewer point: nothing is D0");
  g_vx[0] = 0; g_vz[0] = 0; g_viewers = 1;
  Chk(LotIsD0(4 * 512 + 10, 0, 0) == 0, "ring 4 is D1");
  Chk(LotIsD0(5 * 512 + 10, 0, 0) == 1, "ring 5 is D0");
  Chk(LotIsD0(5 * 512 + 10, 5 * 512 + 10, 0) == 1, "diagonal ring 5 is D0 (Chebyshev)");
  Chk(LotIsD0(-4 * 512 + 10, 0, 0) == 0 && LotIsD0(-5 * 512 - 10, 0, 0) == 1, "negative side: -4 is D1, -6 is D0");
  Chk(LotIsD0(5 * 512 + 10, 0, 1) == 0, "exempt lot is never D0");
  g_vx[1] = 8; g_vz[1] = 0; g_viewers = 2;  // squares: the lot (square 5) is ring 3 from it
  Chk(LotIsD0(5 * 512 + 10, 0, 0) == 0, "second viewer point nearer: not D0");
  g_viewerOverflow = true; Chk(LotIsD0(5000, 5000, 0) == 0, "overflowed viewer list: nothing is D0");
  g_viewerOverflow = false; g_viewers = 0;
  // id set
  IdSet t = { NULL, 0, 0 };
  for (u64 k = 1; k <= 300; k++) SetAdd(&t, k * 0x9E3779B97F4A7C15ull);
  bool all = true; for (u64 k = 1; k <= 300; k++) all = all && SetHas(&t, k * 0x9E3779B97F4A7C15ull);
  Chk(all && t.n == 300 && !SetHas(&t, 7), "id set add / has / miss after growth");
  Chk(!SetAdd(&t, 1 * 0x9E3779B97F4A7C15ull) && t.n == 300, "id set refuses a duplicate");
  for (u64 k = 1; k <= 300; k += 2) SetDel(&t, k * 0x9E3779B97F4A7C15ull);
  all = true; for (u64 k = 1; k <= 300; k++) all = all && (SetHas(&t, k * 0x9E3779B97F4A7C15ull) == ((k & 1) == 0));
  Chk(all && t.n == 150, "id set delete keeps every other key reachable");
  free(t.keys);
  // veto decisions on a fake imposter state and lot
  BYTE* lot = (BYTE*)calloc(1, 0x430); BYTE* imp = (BYTE*)calloc(1, 0x40);
  *(DWORD*)lot = kLotVtable; *(DWORD*)(imp + 0x2C) = (DWORD)(DWORD_PTR)lot; *(u64*)(imp + 0x30) = 0x1122334455667788ull;
  void(__fastcall* realFree)(BYTE*) = g_impFree; g_impFree = FakeFree;
  bool live = g_impLive; g_impLive = true;
  SetClear(&g_d0); SetClear(&g_dropped); g_fakeFrees = 0;
  Chk(ImpVeto(imp) == 0, "not in D0: EA's show path");
  SetAdd(&g_d0, 0x1122334455667788ull);
  *(DWORD*)(imp + 8) = 0x1234; imp[0x14] = 1;
  Chk(ImpVeto(imp) == 1 && g_fakeFrees == 1 && imp[0x14] == 0 && !*(DWORD*)(imp + 8) && SetHas(&g_dropped, 0x1122334455667788ull), "D0 and shown: freed, not shown, remembered");
  Chk(ImpVeto(imp) == 1 && g_fakeFrees == 1, "D0 and not shown: veto without a second free");
  imp[0x15] = 1; Chk(ImpVeto(imp) == 0, "EA's build running: EA first"); imp[0x15] = 0;
  imp[0x24] = 1; Chk(ImpVeto(imp) == 0, "rebuild pending: EA first"); imp[0x24] = 0;
  lot[0xC1] = 1; Chk(ImpVeto(imp) == 0, "active lot: never vetoed"); lot[0xC1] = 0;
  SetClear(&g_d0);
  LONG shown = g_shown; Chk(ImpVeto(imp) == 0 && g_shown == shown + 1 && !g_dropped.n, "left D0: EA shows again, counted once");
  imp[0x14] = 1; Chk(ImpGate(imp) == 1, "shown test: a shown lot outside D0 keeps EA's byte");
  SetAdd(&g_d0, 0x1122334455667788ull); *(DWORD*)(imp + 8) = 0x1234; g_fakeFrees = 0;
  Chk(ImpGate(imp) == 1 && g_fakeFrees == 1 && imp[0x14] == 0, "shown test: a lot shown before D0 is freed, EA skips its show");
  SetClear(&g_d0); Chk(ImpGate(imp) == 0, "shown test: left D0, EA shows again");
  g_impLive = false; SetAdd(&g_d0, 0x1122334455667788ull); Chk(ImpVeto(imp) == 0, "pager off: never vetoes");
  SetClear(&g_d0); g_impFree = realFree; g_impLive = live;
  // save guard on a fake lot
  *(DWORD*)(lot + 0x48) = 0x55667788; *(DWORD*)(lot + 0x4C) = 0x11223344; lot[0xBA] = 1;
  DWORD(__cdecl* realSave)(DWORD, DWORD, DWORD) = g_saveOrig; g_saveOrig = FakeSave; g_fakeLot = lot;
  bool guard = g_guardLive; g_guardLive = true; g_fakeSaveCalls = 0;
  Chk(SaveEntry(1, 0, 0) == 0 && g_fakeSaveCalls == 1, "no block: the save runs");
  AtlasSaveBlock(3, "self-check");
  Chk(SaveEntry(1, 0, 0) == kRefuseCode && g_fakeSaveCalls == 1, "block set: normal save refused with our code");
  Chk(IcRefused() == 3 && IcRefused() == -1, "refusal: the script half reads its source once");
  Chk(SaveEntry(1, 1, 0) == 0 && g_fakeSaveCalls == 2, "block set: travel save still runs");
  Chk(SaveEntry(1, 0x7F00, 0xAB00) == kRefuseCode && g_fakeSaveCalls == 2, "block set: bool slots with upper-byte garbage are a normal save");
  Chk(IcRefused() == 3, "refusal: garbage-slot refusal read once");
  Chk(SaveEntry(1, 0, 1) == kRefuseCode && g_fakeSaveCalls == 2, "block set: a menu save during a trip (isTraveling only) is a normal save");
  Chk(IcRefused() == 3, "refusal: on-trip refusal read once");
  Chk(IcGate(0) == kRefuseCode && IcGate(1) == kRefuseCode && IcBlockSource() == 3 && g_fakeSaveCalls == 2, "gate: a block refuses (travel: code for the log), EA not called");
  AtlasSaveBlock(3, NULL);
  Chk(IcGate(0) == 0 && IcGate(1) == 0 && IcBlockSource() == -1, "gate: no block allows");
  AtlasPagedLot(0x1122334455667788ull, (DWORD)(DWORD_PTR)lot, 1);
  g_seenBA = 9;
  Chk(SaveEntry(1, 0, 0) == 0 && g_seenBA == 0 && lot[0xBA] == 1, "paged lot: lot+0xBA held 0 during the save, put back after");
  Chk(RegenGuard((DWORD)(DWORD_PTR)lot) == 1, "paged lot: RegenImposter blocked");
  AtlasPagedLot(0x1122334455667788ull, (DWORD)(DWORD_PTR)lot, 0);
  Chk(g_owedN == 1 && g_owed[0] == 0x1122334455667788ull, "page-in: the blocked rebuild is owed");
  g_owedN = 0;
  Chk(RegenGuard((DWORD)(DWORD_PTR)lot) == 0, "not paged: RegenImposter runs");
  bool il = g_impLive; g_impLive = true; SetAdd(&g_d0, 0x99ull);
  Chk(SaveEntry(1, 0, 0) == 0 && g_d0.n == 0, "save: the veto set is lifted before EA's save runs");
  g_impLive = il;
  for (u64 k = 1; k <= 17; k++) AtlasPagedLot(k, 0, 1);
  Chk(g_pagedN == 16 && g_block[4][0], "paged list full: saves blocked (source paged-list-full)");
  Chk(SaveEntry(1, 0, 0) == kRefuseCode, "paged list full: normal save refused");
  IcWorldStart();
  Chk(g_pagedN == 0 && !g_block[4][0] && IcRefused() == -1, "world start: blocks, paged list and refusal cleared");
  g_saveOrig = realSave; g_guardLive = guard;
  // hook write on a buffer
  BYTE* buf = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (buf) {
    memcpy(buf, g_hRegen.want, g_hRegen.len);
    Hook h = g_hRegen; h.to = (void*)(buf + 0x800);
    Chk(HookMatch(&h, buf), "hook bytes match before the write");
    Chk(!HookWrite(&h, buf) && buf[0] == 0xE9 && *(DWORD*)(buf + 1) == 0x800 - 5 && buf[5] == 0x90 && buf[9] == 0x90, "hook write: jmp rel32 to the stub, no-ops after");
    Chk(!HookMatch(&h, buf), "a written site no longer matches (no double install)");
    VirtualFree(buf, 0, MEM_RELEASE);
  } else Chk(false, "test buffer");
  free(lot); free(imp);
  g_squareM = sq; g_d1Rings = d1;
  // rate limit last: it uses up a kind's budget
  LONG q = g_quiet; for (int i = 0; i < 25; i++) Allow(kScript);
  Chk(g_quiet == q + 5, "rate limit: 20 lines, then counted");
  // the self-check went through the real paths: counters, rate limits and shape tallies start from zero for the game
  g_selfTest = false;
  for (int i = 0; i < kKinds; i++) g_lines[i] = 0;
  g_quiet = 0; g_vetoes = g_drops = g_shown = g_skipBuild = g_skipActive = g_setChanges = g_faults = 0;
  g_refused = g_allowed = g_travel = g_regenBlocked = g_dirtyHeld = 0; g_shapeOk = g_shapeAll = 0;
  SetClear(&g_d0); SetClear(&g_dropped); SetClear(&g_build); g_pagedN = g_owedN = 0;
  g_liftWhy = -1; g_droppedClear = 0;   // last commit reason and the world-quit flag the driven commits set (found by the scope: they leaked into the game)
  { const int leaks = sc.Finish(); Chk(!leaks, sc.first ? sc.first : "self-check leaves live state as the ini set it"); }
  Log("atlas:rings self-check %s (%d checks, %d failed)", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return !g_fails;
}
#pragma comment(linker, "/EXPORT:AtlasSelfCheckRings=_AtlasSelfCheckRings@16")
extern "C" void CALLBACK AtlasSelfCheckRings(HWND, HINSTANCE, LPSTR, int) { SelfCheck(); }

// ---- summary ----
static ULONGLONG g_lastSummary;
static void Summary(const char* tag) {
  Log("atlas:rings summary tag=%s fog applies=%ld reapplies=%ld moves=%ld restores=%ld kept=%ld readback=%s; imp d0=%lu vetoes=%ld drops=%ld shown=%ld skip-build=%ld skip-active=%ld set-changes=%ld; "
      "saveguard refused=%ld allowed=%ld travel=%ld regen-blocked=%ld dirty-held=%ld paged=%d; pixels %dx%d rings updates=%d changes=%d flaps=%d R0=%d R1=%d R2=%d R3=%d holds=%d fills=%d; quiet=%ld faults=%ld",
      tag, g_fogApplies, g_fogReapplies, g_fogMoves, g_fogRestores, g_fogKept, g_fogRead, g_d0.n, g_vetoes, g_drops, g_shown, g_skipBuild, g_skipActive, g_setChanges,
      g_refused, g_allowed, g_travel, g_regenBlocked, g_dirtyHeld, g_pagedN, g_px.w, g_px.h, g_pxRings.updates, g_pxRings.changes, g_pxRings.flaps,
      g_pxRings.count[0], g_pxRings.count[1], g_pxRings.count[2], g_pxRings.count[3], g_hold.holds, g_fills, g_quiet, g_faults);
}

// ---- internal calls (cdecl; u64 as low, high; sim thread) ----
static void Str(const void* ms, char* out, size_t cap) {  // EA's MonoString {vtable, length, UTF-16 at +8}
  out[0] = 0;
  if (!ms || !Readable((DWORD)(DWORD_PTR)ms, 8)) return;
  int n = *(const int*)((const BYTE*)ms + 4);
  if (n < 0 || n > 4096 || !Readable((DWORD)(DWORD_PTR)ms + 8, (SIZE_T)n * 2)) return;
  const wchar_t* w = (const wchar_t*)((const BYTE*)ms + 8);
  size_t i = 0;
  for (; i < (size_t)n && i + 1 < cap; i++) out[i] = w[i] >= 0x20 && w[i] < 0x7F ? (char)w[i] : '_';
  out[i] = 0;
}
// ---- docs/022 §8.8.29 item 5: progressive fog, crossing gate, prefetch (switches; clouded-lot table; terrain marks) ----
static int g_fsOn, g_cgOn, g_pfOn;            // boot values of FogStages, CrossGate, Prefetch
static bool g_fsLive, g_cgLive, g_pfLive;
static const int kFogLotCap = 8192, kFogTileCap = 256;
static u64 g_fogLot[kFogLotCap], g_fogStageLot[kFogLotCap];
static unsigned char g_fogLotState[kFogLotCap], g_fogStageState[kFogLotCap];
static int g_fogLotN, g_fogStageN;
struct FogMark { int tx, tz, pending, terrainMs, routingMs; };
static FogMark g_fogMarks[kFogTileCap], g_fogTaken[kFogTileCap];
static int g_fogMarkN, g_fogTakenN, g_fogMarkDropped;
static int g_fogNextOk, g_fogNextTx, g_fogNextTz;
// lane D (loader A budget): 0 not clouded (or fog off), 1 clouded, 2 clouded and a Sim waits to enter it. Any thread.
int AtlasFogLotClouded(unsigned long long lotId) {
  int r = 0;
  EnterCriticalSection(&g_cs);
  for (int i = 0; i < g_fogLotN; i++) if (g_fogLot[i] == lotId) { r = g_fogLotState[i]; break; }
  LeaveCriticalSection(&g_cs);
  return r;
}
// lanes A / E (tile-local load, R-9 strip build): terrain of window tile (tx, tz) = floor(metres / 2048) pending (1) or
// done (0, with the producer's own terrain and routing ms, -1 unknown). Any thread; the script half takes the marks
// every pager update (a done mark is delivered once, then dropped).
void AtlasFogMarkTile(int tx, int tz, int pending, int terrainMs, int routingMs) {
  EnterCriticalSection(&g_cs);
  int i = 0;
  for (; i < g_fogMarkN; i++) if (g_fogMarks[i].tx == tx && g_fogMarks[i].tz == tz) break;
  if (i == g_fogMarkN) { if (g_fogMarkN < kFogTileCap) g_fogMarkN++; else { i = -1; g_fogMarkDropped++; } }
  if (i >= 0) { FogMark m = { tx, tz, pending ? 1 : 0, terrainMs, routingMs }; g_fogMarks[i] = m; }
  LeaveCriticalSection(&g_cs);
  Log("atlas:fog mark tile %d,%d %s terrain %d ms routing %d ms%s", tx, tz, pending ? "pending" : "done", terrainMs, routingMs, i < 0 ? " DROPPED (table full)" : "");
}
// the producer asks which terrain tile prefetch wants next: 1 and (tx, tz), or 0 none
int AtlasFogNextTerrain(int* tx, int* tz) {
  EnterCriticalSection(&g_cs);
  int ok = g_fogNextOk; if (ok) { *tx = g_fogNextTx; *tz = g_fogNextTz; }
  LeaveCriticalSection(&g_cs);
  return ok;
}
static void FogClear() {
  EnterCriticalSection(&g_cs); g_fogLotN = 0; g_fogStageN = 0; g_fogMarkN = 0; g_fogTakenN = 0; g_fogNextOk = 0; LeaveCriticalSection(&g_cs);
}
static int __cdecl IcFogSwitch(int which) { return which == 0 ? g_fsOn : which == 1 ? g_cgOn : which == 2 ? g_pfOn : -1; }
static void __cdecl IcFogBegin() { g_fogStageN = 0; }  // sim thread only (script half)
static int __cdecl IcFogLot(DWORD lo, DWORD hi, int state) {
  if (g_fogStageN >= kFogLotCap) return 0;
  g_fogStageLot[g_fogStageN] = lo | (u64)hi << 32; g_fogStageState[g_fogStageN++] = (unsigned char)(state == 2 ? 2 : 1);
  return 1;
}
static int __cdecl IcFogCommit() {
  EnterCriticalSection(&g_cs);
  memcpy(g_fogLot, g_fogStageLot, sizeof(u64) * g_fogStageN); memcpy(g_fogLotState, g_fogStageState, g_fogStageN); g_fogLotN = g_fogStageN;
  LeaveCriticalSection(&g_cs);
  return g_fogLotN;
}
static void __cdecl IcFogMark(int tx, int tz, int pending, int terrainMs, int routingMs) { AtlasFogMarkTile(tx, tz, pending, terrainMs, routingMs); }
// takes a snapshot of the marks for FogTileAt; done marks leave the live table
static int __cdecl IcFogTiles() {
  EnterCriticalSection(&g_cs);
  memcpy(g_fogTaken, g_fogMarks, sizeof(FogMark) * g_fogMarkN); g_fogTakenN = g_fogMarkN;
  int k = 0; for (int i = 0; i < g_fogMarkN; i++) if (g_fogMarks[i].pending) g_fogMarks[k++] = g_fogMarks[i];
  g_fogMarkN = k;
  LeaveCriticalSection(&g_cs);
  return g_fogTakenN;
}
static int __cdecl IcFogTileAt(int i, int what) {  // 0 tx, 1 tz, 2 pending, 3 terrain ms, 4 routing ms
  if (i < 0 || i >= g_fogTakenN) return -1;
  const FogMark& m = g_fogTaken[i];
  return what == 0 ? m.tx : what == 1 ? m.tz : what == 2 ? m.pending : what == 3 ? m.terrainMs : what == 4 ? m.routingMs : -1;
}
static void __cdecl IcFogNext(int ok, int tx, int tz) { EnterCriticalSection(&g_cs); g_fogNextOk = ok; g_fogNextTx = tx; g_fogNextTz = tz; LeaveCriticalSection(&g_cs); }
static void FogReread() {
  static const char* const k[] = { "FogStages", "CrossGate", "Prefetch" };
  const int* on[] = { &g_fsOn, &g_cgOn, &g_pfOn }; bool* live[] = { &g_fsLive, &g_cgLive, &g_pfLive };
  for (int i = 0; i < 3; i++) {
    int v = (int)GetPrivateProfileIntA("Rings", k[i], 0, g_ini);
    if (*on[i] == 1 && (v == 1) != *live[i]) { *live[i] = v == 1; Log("atlas:fog switch %s=%d", k[i], v); }
  }
}
static int g_ticks;
static void Reread() {  // runtime switch-off (and back on) of Fog and ImposterPager
  int fog = (int)GetPrivateProfileIntA("Rings", "Fog", 0, g_ini), imp = (int)GetPrivateProfileIntA("Rings", "ImposterPager", 0, g_ini);
  int clouds = (int)GetPrivateProfileIntA("Rings", "EdgeClouds", 0, g_ini);
  if (g_cloudsOn == 1 && (clouds == 1) != g_cloudsLive) { g_cloudsLive = clouds == 1; Log("atlas:clouds switch EdgeClouds=%d", clouds); }
  FogReread();
  if (g_fogOk && !g_fogFaulted && (fog == 1) != g_fogLive) { g_fogLive = fog == 1; Log("atlas:fog switch Fog=%d", fog); if (!g_fogLive) FogRestore("switch-off"); }
  if (g_impHooked && !g_impFaulted && (imp == 1) != g_impLive) { g_impLive = imp == 1; Log("atlas:imp switch ImposterPager=%d", imp); if (!g_impLive) Commit(6); }
}
void AtlasStripViewers(const int* x, const int* z, int n, ULONGLONG nowMs); int AtlasStripPrebuildOn();   // rebase-strip-pre.inl ([Rebase] StripPrebuild)
static int __cdecl IcTick() {
  __try {
    if (++g_ticks % 200 == 0) Reread();
    if (g_fogLive) FogTick();
    ULONGLONG now = GetTickCount64();
    if (now - g_lastSummary > 300000) { g_lastSummary = now; Summary("periodic"); }
    if (g_verbose && g_fogLive && g_ticks % 3600 == 0 && g_fog.have) FogReadback(g_fog.sky);
  } __except (Fault("fog", "tick", GetExceptionInformation())) { g_fogLive = false; g_fogFaulted = true; Log("atlas:fog FAULT fog writes off for the session"); }
  return (g_fogLive ? 1 : 0) | (g_impLive ? 2 : 0) | (g_guardLive ? 4 : 0) | (g_cloudsLive ? 8 : 0) | (g_pxLive ? 16 : 0) | (g_pxLive && (g_pxRingsOn == 1 || g_pxCloudsOn == 1 || g_pxFillOn == 1) ? 32 : 0)
       | (g_pxLive && (g_pxHoldOn == 1 || g_pxFillOn == 1) ? 64 : 0) | (g_pxLive && g_pxCloudsOn == 1 ? 128 : 0)
       | (g_fsLive ? 256 : 0) | (g_cgLive ? 512 : 0) | (g_pfLive ? 1024 : 0) | (AtlasStripPrebuildOn() ? 2048 : 0);   // 2048: StripView wanted
}
// PX-3: a fill starts when the map view closes and ends when every ring is in, after FillMaxS or when the map opens
static void PxFillBegin() {
  int rings = PxFillReach(g_fillM, AtlasFarM());  // born's reach + one pixel: the fill reorders, it does not load more
  PxFillStart(&g_fill, rings, g_fogStart, g_fogEnd, (float)g_fogStepM);
  g_fillSince = GetTickCount64(); g_fills++;
  Log("atlas:pixels fill start (map view closed) rings=%d (%d m) FillLots=%d FogStepM=%d FillMaxS=%d fog %s", rings, rings * kPxM, g_fillLots, g_fogStepM, g_fillMaxS,
      g_fogLive ? "follows the loaded radius" : "not written ([Rings] Fog off)");
}
static void PxFillEnd(const char* why) {
  g_fill.on = 0; g_wantS = g_fogStart; g_wantE = g_fogEnd;
  Log("atlas:pixels fill %s after %llu ms: %d updates, rings complete %d of %d, fog back at %.0f-%.0f", why, GetTickCount64() - g_fillSince, g_fill.updates,
      g_fill.loaded > g_fill.rings ? g_fill.rings + 1 : g_fill.loaded, g_fill.rings + 1, g_fogStart, g_fogEnd);
}
static void PxFillTick() {
  if (!g_pend && !(g_pend = (unsigned char*)malloc((size_t)g_px.w * g_px.h))) { PxFillEnd("ended (no memory)"); return; }
  int n = AtlasBornPending(g_pendIds, kPendCap);
  n = PxDropIds(g_pendIds, n > 0 ? n : 0, g_backIds, g_backN);  // pending = what born would load now: not the backed-off lots
  PxPendMap(&g_px, g_pend, g_pendIds, n);
  int loaded = g_fill.loaded; float end = g_fill.fogEnd;
  int ex = g_eyeSet ? g_eyeX : g_vpx[0], ez = g_eyeSet ? g_eyeZ : g_vpz[0];  // no eye fed: the target
  int more = PxFillUpdate(&g_fill, &g_px, g_pend, g_vpx[0], g_vpz[0], ex, ez, g_vpx + 1, g_vpz + 1, g_viewers - 1);  // viewer 0 = camera target (Rings.Viewers)
  if (((loaded != g_fill.loaded || end != g_fill.fogEnd) && Allow(kPxFill)) || g_verbose)
    Log("atlas:pixels fill update=%d pending=%d rings complete %d of %d fog %.0f-%.0f", g_fill.updates, n, g_fill.loaded, g_fill.rings + 1, g_fill.fogStart, g_fill.fogEnd);
  if (more) { g_wantS = g_fill.fogStart; g_wantE = g_fill.fogEnd; } else PxFillEnd("done");
}
// PX-2: the tiers from this update's viewer points (the pager's Begin / Viewer), only with the reason "ok"
static void PxCommit(int why) {
  // checked under every reason: a fill held by a save, travel or no household never keeps the fog near
  if (g_fill.on && GetTickCount64() - g_fillSince > (ULONGLONG)g_fillMaxS * 1000) PxFillEnd("gave up (FillMaxS)");
  if (!g_px.start || why != 0 || PxStaleNow()) return;  // a table of the frame before a window shift rates nothing: PxStale drops it
  if (g_pxCloudsOn == 1) {
    if (!g_seen) g_seen = (unsigned char*)calloc((size_t)g_px.w * g_px.h, 1);
    if (g_seen) PxSeenMark(g_seen, &g_px, g_vpx, g_vpz, g_viewerOverflow ? 0 : g_viewers, g_pxCfg.r0);
  }
  if (g_pxFillOn == 1 && g_fill.on && g_viewers > 0) PxFillTick();
  if (g_pxRingsOn != 1) return;
  // ring viewers = the standing viewers plus where household-scope Sims are going, so a destination is R0 before they arrive
  int vx[2 * kMaxViewers], vz[2 * kMaxViewers], full = g_viewerOverflow || g_goalOverflow;
  int nv = g_viewers > 0 ? PxViewJoin(vx, vz, g_vpx, g_vpz, g_viewers, g_vgx, g_vgz, g_goals) : 0;
  int n = PxRingsUpdate(&g_pxRings, &g_px, &g_pxCfg, vx, vz, nv, full ? 1 : 0);
  if (n < 0) { if (Allow(kPxRings)) Log("atlas:pixels rings FAILED no memory for %dx%d tiers", g_px.w, g_px.h); return; }
  if ((n > 0 && Allow(kPxRings)) || g_verbose)
    Log("atlas:pixels rings update=%d viewers=%d goals=%d%s R0=%d R1=%d R2=%d R3=%d changes=%d flaps=%d", g_pxRings.updates, g_viewers, g_goals, full ? " (list full: all R0)" : "",
        g_pxRings.count[0], g_pxRings.count[1], g_pxRings.count[2], g_pxRings.count[3], n, g_pxRings.flaps);
}
// PX-4: the script half reports each change of the map view (1 open, 0 closed); returns the hold state
static int __cdecl IcPxView(int on) {
  if (!g_pxLive) return 0;
  if (g_pxFillOn == 1 && g_px.start) {  // PX-3: the map shows the docs/029 fog; a fill starts each time it closes
    if (on && g_fill.on) PxFillEnd("cancelled (map view)");
    else if (!on && !g_fill.on) PxFillBegin();
  }
  if (g_pxHoldOn != 1 || (on != 0) == (g_hold.on != 0)) return g_hold.on;
  ULONGLONG now = GetTickCount64();
  if (on) { PxHoldSet(&g_hold, 1); g_holdSince = now; Log("atlas:pixels hold on (map view): no camera or speculative page-in, no fill, no demotion; holds=%d", g_hold.holds); }
  else {
    PxHoldSet(&g_hold, 0);
    Log("atlas:pixels hold off after %llu ms: held camera=%d speculative=%d fill=%d demote=%d (queued work resumes)", now - g_holdSince,
        g_hold.held[kPxWorkCamera], g_hold.held[kPxWorkSpeculative], g_hold.held[kPxWorkFill], g_hold.held[kPxWorkDemote]);
  }
  return g_hold.on;
}
// PX-3: born lots Born.Tick may page in this second for the fill (FillLots), 0 = no fill running, the hold is on or
// the script half says speculative work is not allowed now (paused, CAS, build, a rebase: Predict.Allowed)
static int __cdecl IcPxFillLots(int paused) { return g_pxLive && g_pxFillOn == 1 && !PxStaleNow() ? PxFillLotsNow(&g_fill, &g_hold, paused, g_fillLots) : 0; }
// PX-3: the nth born lot still to load in fill order (pending checked now, backed-off lots left out), 0 = none or held
static u64 __cdecl IcPxFillNext(int nth) {
  if (!g_pxLive || !g_fill.on || !g_pend || nth < 0 || !PxHoldAsk(&g_hold, kPxWorkFill)) return 0;
  int n = AtlasBornPending(g_pendIds, kPendCap);
  n = PxDropIds(g_pendIds, n > 0 ? n : 0, g_backIds, g_backN);
  if (n <= 0) return 0;
  PxIdList l = { g_pendIds, n };
  return PxFillNext(&g_fill, &g_px, g_pend, nth, PxInList, &l);
}
// PX-4: 1 = start this kind of work now (1 camera, 2 speculative, 3 fill), 0 = held by the map view
static int __cdecl IcPxAsk(int kind) { return g_pxLive ? PxHoldAsk(&g_hold, kind) : 1; }
// PX-4 marker: the unseen pixels holding a lot nearest the camera (whole metres), at most max; returns the count
static int __cdecl IcPxClouds(int x, int z, int max) {
  g_cloudPixN = 0;
  if (!g_pxLive || g_pxCloudsOn != 1 || !g_px.start || !g_seen) return 0;
  if (max > 256) max = 256;
  g_cloudPixN = PxUnseen(&g_px, g_seen, PxFloor((float)x), PxFloor((float)z), g_cloudPix, max);
  return g_cloudPixN;
}
// centre of the i-th marker pixel in whole metres: axis 0 x, 1 z
static int __cdecl IcPxCloudAt(int i, int axis) {
  if (i < 0 || i >= g_cloudPixN) return 0;
  int p = g_cloudPix[i];
  return axis ? (g_px.z0 + p / g_px.w) * kPxM + kPxM / 2 : (g_px.x0 + p % g_px.w) * kPxM + kPxM / 2;
}
// PX-1: one lot centre (whole metres, as Lot) for the table the next PxBuild makes
static int __cdecl IcPxLot(DWORD lo, DWORD hi, int x, int z) {
  if (!g_pxLive) return 0;
  if (g_pxInN == g_pxInCap) {
    int cap = g_pxInCap ? g_pxInCap * 2 : 256;
    PxLot* p = (PxLot*)realloc(g_pxIn, (size_t)cap * sizeof(PxLot));
    if (!p) return 0;
    g_pxIn = p; g_pxInCap = cap;
  }
  PxLot l = { lo | (u64)hi << 32, (float)x, (float)z };
  g_pxIn[g_pxInN++] = l;
  return g_pxInN;
}
// PX-1: the table from the fed centres and the world bounds now (WM+0xB4 min x, +0xB8 min z, +0xBC max x, +0xC0 max z);
// 0 built, -1 bounds not usable, -2 out of memory, -3 no world
static int __cdecl IcPxBuild() {
  if (!g_pxLive) return -1;
  int rc = -3;
  float b[4] = { 0, 0, 0, 0 };
  __try {
    DWORD wm = Readable(kWorldMgrPP, 4) ? RD(kWorldMgrPP) : 0;
    if (wm && Readable(wm + 0xB4, 16)) { memcpy(b, (const void*)(DWORD_PTR)(wm + 0xB4), sizeof b); rc = PxBuild(&g_px, b[0], b[1], b[2], b[3], g_pxIn, g_pxInN); }
  } __except (Fault("pixels", "build", GetExceptionInformation())) { PxFree(&g_px); rc = -3; }
  int fed = g_pxInN;
  free(g_pxIn); g_pxIn = NULL; g_pxInN = g_pxInCap = 0;
  if (rc) { Log("atlas:pixels table FAILED rc=%d lots=%d bounds %.0f,%.0f-%.0f,%.0f (-1 bounds not usable, -2 out of memory, -3 no world)", rc, fed, b[0], b[1], b[2], b[3]); return rc; }
  int shift[2]; AtlasRebaseShiftNow(shift);
  g_pxFrame.sx = shift[0]; g_pxFrame.sz = shift[1]; g_pxFrame.have = 1;
  int busy, most; long long bytes;
  PxStats(&g_px, &busy, &most, &bytes);
  Log("atlas:pixels table pixels=%dx%d bounds %.0f,%.0f-%.0f,%.0f lots=%d inside=%d outside=%d skipped=%d busy=%d most=%d kb=%lld",
      g_px.w, g_px.h, b[0], b[1], b[2], b[3], g_px.lots, g_px.inside, g_px.outside, g_px.skipped, busy, most, (bytes + 1023) / 1024);
  return 0;
}
// PX-1: 1 = the window shifted since the table was built (docs/022 window mode: every position moved): the table, tiers,
// seen marks and a running fill are dropped, the fog is back at the docs/029 pair, and the script half feeds the lots again
static int __cdecl IcPxStale() {
  if (!g_pxLive || !g_px.start || !PxStaleNow()) return 0;
  int s[2]; AtlasRebaseShiftNow(s);
  Log("atlas:pixels table stale: window shift (%d, %d) -> (%d, %d): table, tiers, seen marks and fill dropped, rebuild", g_pxFrame.sx, g_pxFrame.sz, s[0], s[1]);
  if (g_fill.on) PxFillEnd("cancelled (window shift)");
  PxDrop();
  return 1;
}
// PX-3: the camera position of this update (whole metres): EA measures the fog from the eye, not from the target
static void __cdecl IcPxEye(int x, int z) { g_eyeX = PxFloor((float)x); g_eyeZ = PxFloor((float)z); g_eyeSet = true; }
// PX-2: a point a household-scope Sim is going to (its route's end, or the end of a route held at the edge), whole
// metres: a ring viewer only, never a pager viewer, a "seen" mark or a fill head
static void __cdecl IcPxGoal(int x, int z) {
  if (g_goals >= kMaxViewers) { g_goalOverflow = true; return; }
  g_vgx[g_goals] = PxFloor((float)x); g_vgz[g_goals++] = PxFloor((float)z);
}
// PX-3: a born lot Born holds back after a failed page-in (fed each update): born would not load it now
static void __cdecl IcPxBackoff(DWORD lo, DWORD hi) { if (g_backN < kBackCap) g_backIds[g_backN++] = lo | (u64)hi << 32; }
static int __cdecl IcMaxClouds() { return g_maxClouds; }
static int __cdecl IcBound(int what) {  // world bounds WM+0xB4 min x, +0xB8 min z, +0xBC max x, +0xC0 max z [verified 021 §8]
  if (what < 0 || what > 3 || !Readable(kWorldMgrPP, 4)) return 0;
  DWORD wm = RD(kWorldMgrPP);
  if (!Readable(wm + 0xB4, 16)) return 0;
  return (int)floorf(*(const float*)(DWORD_PTR)(wm + 0xB4 + 4 * what));
}
static int __cdecl IcD1Rings() { return g_d1Rings; }
static int __cdecl IcSquareM() { return g_squareM; }
static void __cdecl IcBegin() { SetClear(&g_build); g_viewers = 0; g_viewerOverflow = false; g_goals = 0; g_goalOverflow = false; g_backN = 0; g_eyeSet = false; }
// metres as int: the Mono internal-call ABI for int is certain, for float it is not checked here
static void __cdecl IcViewer(int x, int z) {
  if (g_viewers >= kMaxViewers) { g_viewerOverflow = true; return; }
  g_vx[g_viewers] = Sq((float)x); g_vz[g_viewers] = Sq((float)z);
  g_vpx[g_viewers] = PxFloor((float)x); g_vpz[g_viewers] = PxFloor((float)z); g_vmx[g_viewers] = x; g_vmz[g_viewers] = z; g_viewers++;
}
// [Rebase] StripPrebuild (rebase-strip-pre.inl): this update's viewer points (camera target first, then household,
// selected and unknown-scope Sims) for the strip direction pick; read only
static void __cdecl IcStripView() { AtlasStripViewers(g_vmx, g_vmz, g_viewers, GetTickCount64()); }
static int __cdecl IcLot(DWORD lo, DWORD hi, int x, int z, int exempt) {
  int d0 = LotIsD0((float)x, (float)z, exempt);
  if (d0) SetAdd(&g_build, lo | (u64)hi << 32);
  return d0;
}
static int __cdecl IcCommit(int why) {
  if (why < 0 || why >= (int)(sizeof kLiftWhy / sizeof kLiftWhy[0])) why = 1;
  if (why == 0 && g_pxLive && !PxHoldAsk(&g_hold, kPxWorkDemote)) why = 2;  // PX-4: in the hold the pager lifts as in map view, no new veto
  if (g_pxLive) __try { PxCommit(why); } __except (Fault("pixels", "commit", GetExceptionInformation())) {
    g_pxLive = false; g_fill.on = 0; g_wantS = g_fogStart; g_wantE = g_fogEnd;  // a fault mid-fill must not leave the fog at the fill's near pair for the session
    Log("atlas:pixels FAULT pixels off for the session (fog back at the docs/029 pair)");
  }
  if (!g_impLive) return 0;
  __try { Commit(why); } __except (Fault("imp", "commit", GetExceptionInformation())) { g_impLive = false; g_impFaulted = true; Log("atlas:imp FAULT pager off for the session"); }
  return (int)g_d0.n;
}
static void ClearBlocks() { for (int i = 0; i < kSources; i++) AtlasSaveBlock(i, NULL); InterlockedExchange(&g_refusePending, -1); }
// world load: nothing of a previous world's veto set, paged list or save blocks survives
static void __cdecl IcWorldStart() {
  __try {
    ClearBlocks();
    EnterCriticalSection(&g_cs); g_pagedN = 0; g_owedN = 0; LeaveCriticalSection(&g_cs);
    g_droppedClear = 1; g_cloudCount = 0;
    FogClear();
    if (g_impLive) Commit(1);
    PxReset();
  } __except (Fault("rings", "world-start", GetExceptionInformation())) {}
}
static int __cdecl IcRefused() { return (int)InterlockedExchange(&g_refusePending, -1); }  // source of a refusal since the last call, -1 none
static void __cdecl IcClouds(int n) { g_cloudCount = n; }
// a switch write into atlas.ini, as a player edits it (harness switch-off step); Reread picks it up within 200 ticks
static int __cdecl IcIniSet(int which, int value) {
  static const char* const k[] = { "Fog", "ImposterPager", "EdgeClouds", "FogStages", "CrossGate", "Prefetch" };
  if (which < 0 || which > 5) return 0;
  BOOL ok = WritePrivateProfileStringA("Rings", k[which], value ? "1" : "0", g_ini);
  Log("atlas:rings ini-set %s=%d %s", k[which], value ? 1 : 0, ok ? "written" : "FAILED");
  return ok ? 1 : 0;
}
static void __cdecl IcQuit() {
  __try {
    ClearBlocks();
    FogRestore("world-quit");
    if (g_impLive) Commit(5);
    g_droppedClear = 1;
    EnterCriticalSection(&g_cs); g_pagedN = 0; g_owedN = 0; LeaveCriticalSection(&g_cs);
    PxReset();
    FogClear();
  } __except (Fault("rings", "world-quit", GetExceptionInformation())) {}
  Summary("world-quit");
}
static void __cdecl IcSummary(const void* tag) {  // Atlas.Rings.Status: a fog read-back at the current camera, then the summary
  char t[32]; Str(tag, t, sizeof t);
  __try { if (g_fogLive && g_fog.have && Sky() == g_fog.sky) FogReadback(g_fog.sky); } __except (Fault("fog", "readback", GetExceptionInformation())) {}
  Summary(t[0] ? t : "status");
}
static void __cdecl IcSay(const void* line) { char s[512]; Str(line, s, sizeof s); if (Allow(kScript) || strstr(s, "FAULT")) Log("%s", s); }
static void __cdecl IcSaveBlock(int src, const void* why) {
  if (src != 0 && src != 3) return;  // the script half owns p1-damaged and harness-test only
  char w[160]; Str(why, w, sizeof w); AtlasSaveBlock(src, w);
}
static int __cdecl IcRegenOwed(DWORD lo, DWORD hi) {
  u64 id = lo | (u64)hi << 32; int r = 0;
  EnterCriticalSection(&g_cs);
  for (int i = 0; i < g_owedN; i++) if (g_owed[i] == id) { g_owed[i] = g_owed[--g_owedN]; r = 1; break; }
  LeaveCriticalSection(&g_cs);
  if (r) Log("atlas:saveguard regen-owed lot=0x%016I64X asked after page-in", id);
  return r;
}
static int __cdecl IcCount(int what) {
  const volatile LONG* c[] = { &g_fogApplies, &g_fogReapplies, &g_fogRestores, &g_vetoes, &g_drops, &g_shown, &g_refused, &g_allowed, &g_regenBlocked, &g_dirtyHeld, &g_faults, &g_quiet };
  if (what == 100) return (int)g_d0.n;
  return what >= 0 && what < (int)(sizeof c / sizeof c[0]) ? (int)*c[what] : -1;
}

static DWORD WINAPI Boot(LPVOID) {
  g_fogOn = (int)GetPrivateProfileIntA("Rings", "Fog", 0, g_ini);
  g_impOn = (int)GetPrivateProfileIntA("Rings", "ImposterPager", 0, g_ini);
  g_guardOn = (int)GetPrivateProfileIntA("PagedLots", "SaveGuard", 0, g_ini);
  g_verbose = (int)GetPrivateProfileIntA("Rings", "Verbose", 0, g_ini);
  g_cloudsOn = (int)GetPrivateProfileIntA("Rings", "EdgeClouds", 0, g_ini);
  g_maxClouds = (int)GetPrivateProfileIntA("Rings", "MaxClouds", 48, g_ini);
  g_fsOn = (int)GetPrivateProfileIntA("Rings", "FogStages", 0, g_ini);
  g_cgOn = (int)GetPrivateProfileIntA("Rings", "CrossGate", 0, g_ini);
  g_pfOn = (int)GetPrivateProfileIntA("Rings", "Prefetch", 0, g_ini);
  if (g_maxClouds < 1 || g_maxClouds > 256) g_maxClouds = 48;
  g_squareM = (int)GetPrivateProfileIntA("Rings", "SquareM", 512, g_ini);
  g_d1Rings = (int)GetPrivateProfileIntA("Rings", "D1Rings", 4, g_ini);
  if (g_squareM < 64 || g_squareM > 4096) g_squareM = 512;
  if (g_d1Rings < 1 || g_d1Rings > 64) g_d1Rings = 4;
  g_fogStart = (float)((g_d1Rings - 1) * g_squareM); g_fogEnd = (float)(g_d1Rings * g_squareM);
  g_pxTableOn = (int)GetPrivateProfileIntA("Pixels", "Table", 0, g_ini);
  g_pxRingsOn = (int)GetPrivateProfileIntA("Pixels", "Rings", 0, g_ini);
  g_pxHoldOn = (int)GetPrivateProfileIntA("Pixels", "MapHold", 0, g_ini);
  g_pxCloudsOn = (int)GetPrivateProfileIntA("Pixels", "MapClouds", 0, g_ini);
  g_pxFillOn = (int)GetPrivateProfileIntA("Pixels", "Fill", 0, g_ini);
  g_fillLots = (int)GetPrivateProfileIntA("Pixels", "FillLots", 1, g_ini); if (g_fillLots < 1 || g_fillLots > 4) g_fillLots = 1;
  g_fillM = (int)GetPrivateProfileIntA("Pixels", "FillM", 0, g_ini); if (g_fillM < 0 || g_fillM > 65536) g_fillM = 0;
  g_fillMaxS = (int)GetPrivateProfileIntA("Pixels", "FillMaxS", 120, g_ini); if (g_fillMaxS < 10 || g_fillMaxS > 3600) g_fillMaxS = 120;
  g_fogStepM = (int)GetPrivateProfileIntA("Pixels", "FogStepM", 64, g_ini); if (g_fogStepM < 8 || g_fogStepM > 2048) g_fogStepM = 64;
  g_wantS = g_fogStart; g_wantE = g_fogEnd;
  g_pxCfg.r0 = (int)GetPrivateProfileIntA("Pixels", "R0", 6, g_ini); g_pxCfg.r1 = (int)GetPrivateProfileIntA("Pixels", "R1", 9, g_ini);
  g_pxCfg.r2 = (int)GetPrivateProfileIntA("Pixels", "R2", 0, g_ini);
  if (g_pxCfg.r0 < 0 || g_pxCfg.r1 <= g_pxCfg.r0 || (g_pxCfg.r2 && g_pxCfg.r2 <= g_pxCfg.r1)) { g_pxCfg.r0 = 6; g_pxCfg.r1 = 9; g_pxCfg.r2 = 0; }
  const bool pxWant = g_pxTableOn == 1 || g_pxRingsOn == 1 || g_pxHoldOn == 1 || g_pxCloudsOn == 1 || g_pxFillOn == 1;  // any switch builds the table
  bool pxOn = pxWant;
  char head[200];
  _snprintf(head, sizeof head, "atlas:rings start version %d Fog=%d ImposterPager=%d SaveGuard=%d EdgeClouds=%d MaxClouds=%d Verbose=%d SquareM=%d D1Rings=%d fog %.0f-%.0f m",
            RINGS_VERSION, g_fogOn, g_impOn, g_guardOn, g_cloudsOn, g_maxClouds, g_verbose, g_squareM, g_d1Rings, g_fogStart, g_fogEnd);
  Log("atlas:pixels start Table=%d Rings=%d R0=%d R1=%d R2=%d MapHold=%d MapClouds=%d Fill=%d FillLots=%d FillM=%d FillMaxS=%d FogStepM=%d", g_pxTableOn, g_pxRingsOn,
      g_pxCfg.r0, g_pxCfg.r1, g_pxCfg.r2, g_pxHoldOn, g_pxCloudsOn, g_pxFillOn, g_fillLots, g_fillM, g_fillMaxS, g_fogStepM);
  Log("atlas:fog stages start version %d FogStages=%d CrossGate=%d Prefetch=%d tile 2048 m", kFogVersion, g_fsOn, g_cgOn, g_pfOn);
  const bool fsWant = g_fsOn == 1 || g_cgOn == 1 || g_pfOn == 1;
  if (g_fogOn != 1 && g_impOn != 1 && g_guardOn != 1 && g_cloudsOn != 1 && !pxOn && !fsWant) { Log("%s: off", head); return 0; }
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (stamp != kHostStamp || size != kHostSize) { Log("%s: SKIP not TS3W.exe Steam 1.67 (link stamp 0x%08lX, image size 0x%08lX)", head, stamp, size); return 0; }
  if (!SelfCheck()) { Log("%s: SKIP self-check failed (first: %s)", head, g_firstFail); return 0; }
  bool fogShape = g_fogOn == 1 && ShapesMatch(kFogShape, sizeof kFogShape / sizeof kFogShape[0], "Fog");
  bool impShape = g_impOn == 1 && ShapesMatch(kImpShape, sizeof kImpShape / sizeof kImpShape[0], "ImposterPager");
  bool guardShape = g_guardOn == 1 && ShapesMatch(kGuardShape, sizeof kGuardShape / sizeof kGuardShape[0], "SaveGuard");
  // the game has no world yet: nothing runs the patched entries while they are written [inferred: boot thread, before the menu]
  g_impLive = impShape && Install(&g_hShow, "ImposterPager");
  g_guardLive = guardShape && Install(&g_hRegen, "SaveGuard");
  if (g_guardLive && !Install(&g_hSave, "SaveGuard")) {
    // all-or-nothing: put the regen entry back
    DWORD old = 0; BYTE* at = (BYTE*)(DWORD_PTR)g_hRegen.addr;
    if (VirtualProtect(at, g_hRegen.len, PAGE_EXECUTE_READWRITE, &old)) { memcpy(at, g_hRegen.want, g_hRegen.len); VirtualProtect(at, g_hRegen.len, old, &old); FlushInstructionCache(GetCurrentProcess(), at, g_hRegen.len); }
    g_guardLive = false; Log("atlas:rings FAULT step=install SaveGuard rolled back (regen entry restored)");
  }
  g_fogLive = g_fogOk = fogShape;
  g_impHooked = g_impLive;
  g_cloudsLive = g_cloudsOn == 1;
  g_fsLive = g_fsOn == 1; g_cgLive = g_cgOn == 1; g_pfLive = g_pfOn == 1;
  if (pxOn) {  // pure checks only (no game bytes): a FAIL keeps every Pixels switch off, the rest of rings is unaffected
    PxSelfCheck(PxBootChk);
    if (g_pxFails) { Log("atlas:pixels SKIP self-check failed (first: %s): pixels off", g_pxFirstFail); pxOn = false; }
    else Log("atlas:pixels self-check PASS (%d checks)", g_pxChecks);
    g_pxLive = pxOn;
  }
  Log("%s shape %d/%d self-check PASS: fog %s, pager %s, saveguard %s, clouds %s, pixels %s", head, g_shapeOk, g_shapeAll,
      g_fogLive ? "on" : g_fogOn == 1 ? "SKIP" : "off", g_impLive ? "on" : g_impOn == 1 ? "SKIP" : "off", g_guardLive ? "on" : g_guardOn == 1 ? "SKIP" : "off",
      g_cloudsLive ? "on" : "off", g_pxLive ? "on" : pxWant ? "SKIP" : "off");
  if (g_fogLive) Log("atlas:fog apex=%s: we set EA's fog inputs only; what the bridge draws is Apex's (look job screenshots)", GetModuleHandleA("ApexRadiance.asi") ? "present" : "absent");
  if (!g_fogLive && !g_impLive && !g_guardLive && !g_cloudsLive && !g_pxLive && !fsWant) return 0;
  static const AtlasIcall kIcs[] = {
    { "Atlas.RingsNative::Tick", (const void*)IcTick }, { "Atlas.RingsNative::SquareM", (const void*)IcSquareM },
    { "Atlas.RingsNative::Begin", (const void*)IcBegin }, { "Atlas.RingsNative::Viewer", (const void*)IcViewer },
    { "Atlas.RingsNative::Lot", (const void*)IcLot }, { "Atlas.RingsNative::Commit", (const void*)IcCommit },
    { "Atlas.RingsNative::Quit", (const void*)IcQuit }, { "Atlas.RingsNative::Summary", (const void*)IcSummary },
    { "Atlas.RingsNative::Say", (const void*)IcSay }, { "Atlas.RingsNative::SaveBlock", (const void*)IcSaveBlock },
    { "Atlas.RingsNative::RegenOwed", (const void*)IcRegenOwed }, { "Atlas.RingsNative::Count", (const void*)IcCount },
    { "Atlas.RingsNative::MaxClouds", (const void*)IcMaxClouds }, { "Atlas.RingsNative::D1Rings", (const void*)IcD1Rings },
    { "Atlas.RingsNative::Bound", (const void*)IcBound }, { "Atlas.RingsNative::WorldStart", (const void*)IcWorldStart },
    { "Atlas.RingsNative::Refused", (const void*)IcRefused }, { "Atlas.RingsNative::Clouds", (const void*)IcClouds },
    { "Atlas.RingsNative::IniSet", (const void*)IcIniSet }, { "Atlas.RingsNative::Gate", (const void*)IcGate },
    { "Atlas.RingsNative::BlockSource", (const void*)IcBlockSource }, { "Atlas.RingsNative::PxLot", (const void*)IcPxLot },
    { "Atlas.RingsNative::PxBuild", (const void*)IcPxBuild }, { "Atlas.RingsNative::PxView", (const void*)IcPxView },
    { "Atlas.RingsNative::PxAsk", (const void*)IcPxAsk }, { "Atlas.RingsNative::PxClouds", (const void*)IcPxClouds },
    { "Atlas.RingsNative::PxCloudAt", (const void*)IcPxCloudAt }, { "Atlas.RingsNative::PxFillLots", (const void*)IcPxFillLots },
    { "Atlas.RingsNative::PxFillNext", (const void*)IcPxFillNext }, { "Atlas.RingsNative::FogSwitch", (const void*)IcFogSwitch },
    { "Atlas.RingsNative::PxStale", (const void*)IcPxStale }, { "Atlas.RingsNative::PxEye", (const void*)IcPxEye },
    { "Atlas.RingsNative::PxGoal", (const void*)IcPxGoal }, { "Atlas.RingsNative::PxBackoff", (const void*)IcPxBackoff },
    { "Atlas.RingsNative::FogBegin", (const void*)IcFogBegin }, { "Atlas.RingsNative::FogLot", (const void*)IcFogLot },
    { "Atlas.RingsNative::FogCommit", (const void*)IcFogCommit }, { "Atlas.RingsNative::FogMark", (const void*)IcFogMark },
    { "Atlas.RingsNative::FogTiles", (const void*)IcFogTiles }, { "Atlas.RingsNative::FogTileAt", (const void*)IcFogTileAt },
    { "Atlas.RingsNative::FogNext", (const void*)IcFogNext }, { "Atlas.RingsNative::StripView", (const void*)IcStripView } };
  if (!AtlasIcallsAdd(kIcGroupRings, "rings", kIcs, (int)(sizeof kIcs / sizeof kIcs[0]))) { Log("atlas:rings FAULT step=icalls not registered (script half idle; hooks stay inert)"); return 0; }
  Log("atlas:rings icalls %d registered", (int)(sizeof kIcs / sizeof kIcs[0]));
  return 0;
}

// patch registry (atlas.cpp, docs/025 §6.1): the boot thread starts when the registry is released ([PagedLots] Oop=0:
// in DllMain, as before; Oop=1: when the region store arms on the sim thread), never after a stand-down
typedef bool (*AtlasInstallFn)();
void AtlasPatchRegister(const char* name, AtlasInstallFn fn);
bool AtlasStartBoot(LPTHREAD_START_ROUTINE fn);
static bool RingsInstall() { return AtlasStartBoot(Boot); }

static struct RingsStarter {
  RingsStarter() {
    InitializeCriticalSection(&g_cs);
    HMODULE self = NULL;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(void*)&Boot, &self)) return;
    DWORD n = GetModuleFileNameA(self, g_ini, MAX_PATH);
    if (n < 4 || n >= MAX_PATH) { g_ini[0] = 0; return; }
    // rundll32 (self-check) must not start the boot thread: only inside the game exe
    char exe[MAX_PATH] = ""; GetModuleFileNameA(NULL, exe, MAX_PATH);
    const char* base = strrchr(exe, '\\'); base = base ? base + 1 : exe;
    strcpy(g_ini + n - 3, "ini");
    if (_stricmp(base, "TS3W.exe")) return;
    AtlasPatchRegister("rings", RingsInstall);
  }
} g_ringsStarter;
