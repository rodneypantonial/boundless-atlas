// Long routes past the live window, game side (docs/046): LR-2 (pack a tile that leaves the window and send it to the
// region store host) and LR-5 (the native guard for far goals in Route_PlanCommon 0x7606E0).
//
// Switches ([LongRoute], each 0 = off, Steam 1.67 only):
//   Pack=1   tiles leaving the window are packed from the live graph R and sent to the host (protocol 6, ops 28-33);
//            needs the region store ([PagedLots] Oop=1). The caller is the slide (LR-3, not built): AtlasLrLeave.
//   Guard=1  the call of Route_PlanLocked 0x82C6E0 at 0x760DE1 inside Route_PlanCommon goes through Guard first.
//
// LR-2, pack (docs/022 §8.9.1, layout LRT1 in tools/lr-cut.ts): R = routing world + 0x54 [verified s3 docs/99 §1.4]:
// w +0x00, h +0x04, u32 chunk offsets +0x08, record area +0x0C, its size +0x10. A tile is the 16 x 16 chunks of one
// slot (cx0, cz0 in chunks); every chunk block (u16 count, u16 offsets, 5-byte-head records) is copied byte for byte,
// its size taken from its records, every offset and record checked against the area first. A reference that leaves the
// tile goes into the seam link table (it also stays in its record). The host answers with its FNV-1a of the tile; the
// slot counts as sent only when that equals ours (docs/025 verify-before-drop). Caller: routing lock world+0x918 held
// and the sim thread parked (the rebase gate, as LR-3's enter), so R cannot move while it is read.
//
// LR-5, guard (docs/046 §3.2 option B): a far goal is a goal point in a live-window slot marked not live
// (AtlasLrSlotLive, by the slide once a tile has left; none is marked before LR-3 runs), or outside R's box. When
// every goal point of the plan is far, Route_PlanLocked is not called and Guard returns 0 with the path list empty:
// Route_PlanCommon then takes EA's own early-out (mType 2 Failed, no blocker, s3 docs/15 §2), the same result EA gives
// a plan with no goal. Counted (lrUnrouted), the first 5 logged with the follower's id. Without the guard EA would snap
// the goal to the window edge and add a straight leg into unloaded land (docs/046 §1). Household rule (F5): only a
// follower the script half named an NPC (AtlasLrNpcSet: not household, not selected, scope known) is refused; every
// other follower, unknown scope included, gets EA's own plan unchanged (lrFarPassed). The follower is Route_PlanLocked's
// arguments 9-10, pushed from route+0x40 / +0x44 at 0x760D9F (the follower ObjectGuid, s3 docs/15) [verified bytes].
// Nothing calls AtlasLrNpcSet before LR-6 (the leg driver), so until then no plan is refused. A refusal is EA's own
// failure result, never a fake or a teleport, and in-window plans pass untouched (one bounds test per goal).
// Mixed plans (some goals far, some not) pass to EA unchanged and are counted (lrMixed).
// shortcut: mixed plans are not filtered; drop the far goals from the vector if LR-6 runs show lrMixed above 0.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "atlas_oop.h"

extern const int g_verLr = 1;  // feature integer on atlas.cpp's start line

void AtlasLogV(const char* fmt, va_list a);
bool AtlasOopArmed();
bool AtlasOopTerCall(uint32_t op, uint32_t arg, const void* in, uint32_t inLen, void* out, uint32_t cap, uint32_t* outLen, const char* name);

static void LogRaw(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }
static void Log(const char* fmt, ...) {
  char s[480];
  va_list a; va_start(a, fmt); _vsnprintf(s, sizeof s, fmt, a); va_end(a); s[sizeof s - 1] = 0;
  LogRaw("atlas:longroute %s", s);
}
static volatile LONG g_keys[4];
enum { kKeyRefuse, kKeyPack, kKeySend };
#define LOGKEY(k, ...) do { if (InterlockedIncrement(&g_keys[k]) <= 5) Log(__VA_ARGS__); } while (0)

static volatile LONG c_packs, c_packBad, c_sent, c_sendBad, c_unrouted, c_mixed, c_farPassed, c_tileLost;
static int g_pack, g_guard;

static uint32_t Fnv(const BYTE* b, size_t n) {
  uint32_t h = 0x811C9DC5u;
  for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x01000193u;
  return h;
}

// ---- LR-2: pack ----
// Live R as the game holds it (s3 docs/99 §1.4); a test passes its own.
struct LrR { uint32_t w, h; const uint32_t* table; const BYTE* area; uint32_t size; };

// Size of the chunk block at off (u16 count, u16 offsets, records), or 0 when anything lies outside the area.
static uint32_t BlockSize(const LrR& r, uint32_t off) {
  if (off > r.size || r.size - off < 2) return 0;
  const BYTE* b = r.area + off;
  const uint32_t cnt = *(const uint16_t*)b;
  if (cnt > 1024 || (uint64_t)off + 2 + 2ull * cnt > r.size) return 0;
  uint32_t end = 2 + 2 * cnt;
  for (uint32_t i = 0; i < cnt; i++) {
    const uint32_t ro = *(const uint16_t*)(b + 2 + 2 * i);
    if ((uint64_t)off + ro + 5 > r.size) return 0;
    const uint32_t n = b[ro], len = 5 + 2 * n + ((b[ro + 1] & 0x40) ? n : 0);
    if ((uint64_t)off + ro + len > r.size) return 0;
    if (ro + len > end) end = ro + len;
  }
  return end;
}

// Packs slot (cx0, cz0) of R into out as an LRT1 tile of world tile (tx, tz). Returns its size; 0 = refused (*why).
// out = NULL: only the size.
uint32_t AtlasLrPack(const LrR& r, int cx0, int cz0, int32_t tx, int32_t tz, uint32_t epoch, BYTE* out, uint32_t cap, const char** why) {
  static const BYTE kEmpty[2] = {0, 0};
  *why = "";
  if (!r.table || !r.area || cx0 < 0 || cz0 < 0 || cx0 % kLrSide || cz0 % kLrSide) return *why = "no graph or a slot off the 16-chunk grid", 0;
  const BYTE* blk[256];
  uint32_t sz[256], rec = 0, links = 0;
  for (int c = 0; c < 256; c++) {
    const uint32_t x = cx0 + c % kLrSide, z = cz0 + c / kLrSide;
    if (x >= r.w || z >= r.h) { blk[c] = kEmpty, sz[c] = 2; rec += 2; continue; }  // past R: EA's empty chunk
    const uint32_t off = r.table[z * r.w + x];
    sz[c] = BlockSize(r, off);
    if (!sz[c]) return *why = "a chunk block runs past the record area", 0;
    blk[c] = r.area + off, rec += sz[c];
    const uint32_t cnt = *(const uint16_t*)blk[c];
    for (uint32_t i = 0; i < cnt; i++) {
      const BYTE* p = blk[c] + *(const uint16_t*)(blk[c] + 2 + 2 * i);
      for (uint32_t k = 0; k < p[0]; k++) {
        const uint16_t ref = *(const uint16_t*)(p + 5 + 2 * k);
        const int lx = c % kLrSide + ((ref >> 10) & 7) - 3, lz = c / kLrSide + (ref >> 13) - 3;
        links += lx < 0 || lz < 0 || lx >= (int)kLrSide || lz >= (int)kLrSide;
      }
    }
  }
  const uint32_t total = kLrHead + 256 * 6 + rec + links * kLrLink;
  if (!out) return total;
  if (total > cap) return *why = "tile larger than the buffer", 0;
  BYTE* tab = out + kLrHead;
  BYTE* area = tab + 256 * 6;
  BYTE* lk = area + rec;
  uint32_t at = 0, nl = 0;
  for (int c = 0; c < 256; c++) {
    const uint16_t cnt = *(const uint16_t*)blk[c];
    memcpy(tab + c * 6, &at, 4), memcpy(tab + c * 6 + 4, &cnt, 2);
    memcpy(area + at, blk[c], sz[c]);
    at += sz[c];
    for (uint32_t i = 0; i < cnt; i++) {
      const BYTE* p = blk[c] + *(const uint16_t*)(blk[c] + 2 + 2 * i);
      for (uint32_t k = 0; k < p[0]; k++) {
        const uint16_t ref = *(const uint16_t*)(p + 5 + 2 * k);
        const int lx = c % kLrSide + ((ref >> 10) & 7) - 3, lz = c / kLrSide + (ref >> 13) - 3;
        if (lx >= 0 && lz >= 0 && lx < (int)kLrSide && lz < (int)kLrSide) continue;
        const int dx = lx < 0 ? -1 : lx >= (int)kLrSide ? 1 : 0, dz = lz < 0 ? -1 : lz >= (int)kLrSide ? 1 : 0;
        BYTE* L = lk + nl++ * kLrLink;
        const uint16_t wp = (uint16_t)i, twp = ref & 0x3FF;
        L[0] = (BYTE)c, L[1] = (BYTE)k, memcpy(L + 2, &wp, 2), L[4] = (BYTE)(int8_t)dx, L[5] = (BYTE)(int8_t)dz;
        L[6] = (BYTE)((lz - dz * (int)kLrSide) * kLrSide + lx - dx * (int)kLrSide), L[7] = (p[1] & 0x40) ? p[5 + 2 * p[0] + k] : 0;
        memcpy(L + 8, &twp, 2), memcpy(L + 10, &ref, 2);
      }
    }
  }
  const uint32_t magic = kLrTileMagic;
  const uint16_t ver = 1, side = kLrSide;
  memset(out, 0, kLrHead);
  memcpy(out, &magic, 4), memcpy(out + 4, &ver, 2), memcpy(out + 6, &side, 2), memcpy(out + 8, &tx, 4), memcpy(out + 12, &tz, 4);
  memcpy(out + 16, &epoch, 4), memcpy(out + 20, &rec, 4), memcpy(out + 24, &links, 4);
  const uint32_t h = Fnv(out + kLrHead, total - kLrHead);
  memcpy(out + 28, &h, 4);
  return total;
}

// Sends one packed tile in pieces; true when the host stored it and its hash equals ours.
static BYTE* g_io;  // one channel buffer (256 KB), allocated at install
static const uint32_t kIo = 256u << 10;
static uint32_t g_piece = kIo;  // bytes per Put call, header included (the test makes it small)
bool AtlasLrSend(const BYTE* t, uint32_t n) {
  if (!g_io || n < kLrHead) return false;
  int32_t tx, tz;
  uint32_t epoch, want;
  memcpy(&tx, t + 8, 4), memcpy(&tz, t + 12, 4), memcpy(&epoch, t + 16, 4), memcpy(&want, t + 28, 4);
  AoLrAck a{};
  for (uint32_t off = 0; off < n;) {
    const uint32_t room = g_piece - (uint32_t)sizeof(AoLrPutIn), part = n - off < room ? n - off : room;
    const AoLrPutIn h{tx, tz, epoch, n, off, 0};
    memcpy(g_io, &h, sizeof h), memcpy(g_io + sizeof h, t + off, part);
    uint32_t got = 0;
    if (!AtlasOopTerCall(kAoLrPut, 0, g_io, (uint32_t)sizeof h + part, &a, sizeof a, &got, "lrput") || got != sizeof a || !a.state) {
      InterlockedIncrement(&c_sendBad);
      LOGKEY(kKeySend, "send of tile %d,%d refused at %u of %u bytes (reason %u)", tx, tz, off, n, a.reason);
      return false;
    }
    off += part;
  }
  if (a.state != 2 || a.hash != want) {
    InterlockedIncrement(&c_sendBad);
    LOGKEY(kKeySend, "tile %d,%d: host hash 0x%08X, ours 0x%08X (state %u): the slot stays live", tx, tz, a.hash, want, a.state);
    return false;
  }
  InterlockedIncrement(&c_sent);
  return true;
}

// ---- F20: what the host holds ----
// Tiles live in host memory only (nothing on disk). Per window slot the game keeps which tile it sent (world tile,
// window epoch, size, hash); LR-3's enter reads it back through AtlasLrEnterRead, which checks every reply against that
// record. A host loss (oop.cpp latches it for the process: no restart reconnect) or a reply of another epoch, size or
// hash drops the record (lrTileLost): that tile is gone. g_notLive stays: the slot's R was compacted, so the guard keeps
// its goals far. shortcut: no re-send after a host loss (the game keeps no copy of a compacted slot); upgrade = the host
// writes tiles behind to disk as the far description store does.
struct LrHeld { int32_t tx, tz; uint32_t epoch, size, hash; bool held; };
static LrHeld g_held[256];  // slot sz * 16 + sx of the live window
static void LrHold(int sx, int sz, const BYTE* t, uint32_t n) {
  if (sx < 0 || sz < 0 || sx >= 16 || sz >= 16 || n < kLrHead) return;
  LrHeld& h = g_held[sz * 16 + sx];
  memcpy(&h.tx, t + 8, 4), memcpy(&h.tz, t + 12, 4), memcpy(&h.epoch, t + 16, 4), memcpy(&h.hash, t + 28, 4);
  h.size = n, h.held = true;
}
static void LrDropHeld(int b, const char* why) {
  if (!g_held[b].held) return;
  g_held[b].held = false;
  InterlockedIncrement(&c_tileLost);
  LOGKEY(kKeySend, "tile %d,%d of slot %d,%d lost (%s): lrTileLost %ld; the slot stays not live", g_held[b].tx, g_held[b].tz, b % 16, b / 16, why, c_tileLost);
}
static bool LrHostOk() {  // false after a host loss; every held record is dropped then
  if (AtlasOopArmed()) return true;
  for (int b = 0; b < 256; b++) LrDropHeld(b, "host lost");
  return false;
}

// LR-3's enter: the tile of slot (sx, sz) read back into out; its size, 0 = not held (never sent, host lost, a reply of
// another epoch, size or hash, bytes off the hash) or a failed call (the record stays for a retry).
uint32_t AtlasLrEnterRead(int sx, int sz, BYTE* out, uint32_t cap) {
  if (sx < 0 || sz < 0 || sx >= 16 || sz >= 16 || !g_io || !LrHostOk()) return 0;
  const int b = sz * 16 + sx;
  const LrHeld h = g_held[b];
  if (!h.held || h.size > cap) return 0;
  for (uint32_t off = 0; off < h.size;) {
    const AoLrGetIn g{h.tx, h.tz, off, 0};
    AoLrGetOut o{};
    uint32_t got = 0;
    if (!AtlasOopTerCall(kAoLrGet, 0, &g, sizeof g, g_io, kIo, &got, "lrget") || got < sizeof o) { LrHostOk(); return 0; }
    memcpy(&o, g_io, sizeof o);
    if (o.total != h.size || o.epoch != h.epoch || o.hash != h.hash || !o.count || got != sizeof o + o.count || o.count > h.size - off) {
      LrDropHeld(b, !o.total ? "the host no longer has it" : o.epoch != h.epoch ? "another epoch" : "another size or hash");
      return 0;
    }
    memcpy(out + off, g_io + sizeof o, o.count);
    off += o.count;
  }
  if (Fnv(out + kLrHead, h.size - kLrHead) != h.hash) { LrDropHeld(b, "bytes off the hash"); return 0; }
  return h.size;
}

// The slide's call for a tile in the dropped column (LR-3): pack from the live R, send, verify. 1 = the host holds it
// (the slot may now be compacted), 0 = keep the slot live. Routing lock held, sim thread parked (header).
static const DWORD kRoutingWorldPP = 0x011D9128;
static BYTE* g_tile;
static uint32_t g_tileCap;
int AtlasLrLeave(int cx0, int cz0, int32_t tx, int32_t tz, uint32_t epoch) {
  if (!g_pack || !LrHostOk()) return 0;
  const DWORD rw = *(const DWORD*)(DWORD_PTR)kRoutingWorldPP;
  if (!rw) return 0;
  const BYTE* R = (const BYTE*)(DWORD_PTR)(rw + 0x54);
  const LrR r{*(const uint32_t*)R, *(const uint32_t*)(R + 4), *(const uint32_t* const*)(R + 8), *(const BYTE* const*)(R + 0xC), *(const uint32_t*)(R + 0x10)};
  const char* why;
  const uint32_t n = AtlasLrPack(r, cx0, cz0, tx, tz, epoch, NULL, 0, &why);
  if (n && n > g_tileCap) {
    BYTE* b = (BYTE*)realloc(g_tile, n);
    if (b) g_tile = b, g_tileCap = n;
  }
  if (!n || n > g_tileCap || !AtlasLrPack(r, cx0, cz0, tx, tz, epoch, g_tile, g_tileCap, &why)) {
    InterlockedIncrement(&c_packBad);
    LOGKEY(kKeyPack, "pack of slot %d,%d (tile %d,%d) refused: %s", cx0, cz0, tx, tz, n ? why : why[0] ? why : "out of memory");
    return 0;
  }
  InterlockedIncrement(&c_packs);
  if (!AtlasLrSend(g_tile, n)) return 0;
  LrHold(cx0 / kLrSide, cz0 / kLrSide, g_tile, n);  // cx0, cz0: chunks of the live window
  return 1;
}

// ---- LR-5: guard ----
// Slots of the live window (16-bit chunk id: at most 256 x 256 chunks = 16 x 16 slots, docs/037 HS-2).
static volatile LONG g_notLive[8];   // 256 bits, slot sz * 16 + sx
static volatile LONG g_anyNotLive;   // fast path: 0 = every slot live, the guard only bounds-tests
static const DWORD kWorldMgrPP = 0x011ECBC4;
void AtlasLrSlotLive(int sx, int sz, bool live) {
  if (sx < 0 || sz < 0 || sx >= 16 || sz >= 16) return;
  const int b = sz * 16 + sx;
  if (live) InterlockedAnd(&g_notLive[b >> 5], ~(LONG)(1u << (b & 31)));
  else InterlockedOr(&g_notLive[b >> 5], (LONG)(1u << (b & 31)));
  LONG any = 0;
  for (int i = 0; i < 8; i++) any |= g_notLive[i];
  InterlockedExchange(&g_anyNotLive, any != 0);
}

// Is (x, z) far: outside R's box (origin ox, oz; w x h chunks) or in a slot not live.
static bool Far(float x, float z, float ox, float oz, uint32_t w, uint32_t h) {
  const float lx = x - ox, lz = z - oz;
  if (!(lx >= 0.0f && lz >= 0.0f && lx < w * 32.0f && lz < h * 32.0f)) return true;  // NaN is far too
  if (!g_anyNotLive) return false;
  const int sx = (int)(lx / 512.0f), sz = (int)(lz / 512.0f);
  if (sx >= 16 || sz >= 16) return true;
  const int b = sz * 16 + sx;
  return (g_notLive[b >> 5] >> (b & 31)) & 1;
}

// 0 = no goal far (pass), 1 = every goal far (refuse), 2 = mixed (pass, counted). Goals: EASTL vector {begin, end} of
// 64-byte route points, x at +0, z at +8 (s3 docs/15 §2).
static int GoalsFar(const DWORD* goals, float ox, float oz, uint32_t w, uint32_t h) {
  const BYTE *b = (const BYTE*)(DWORD_PTR)goals[0], *e = (const BYTE*)(DWORD_PTR)goals[1];
  if (!b || e <= b) return 0;  // no goal: EA's own early-out handles it
  int nf = 0, n = 0;
  for (const BYTE* p = b; p + 64 <= e; p += 64, n++) nf += Far(*(const float*)p, *(const float*)(p + 8), ox, oz, w, h);
  return nf == 0 ? 0 : nf == n ? 1 : 2;
}

// Followers the script half named NPCs (F5): sorted ObjectGuids, replaced as a whole; read by Guard on any thread.
static SRWLOCK g_npcLock = SRWLOCK_INIT;
static uint64_t* g_npc;
static int g_npcN;
static int CmpU64(const void* a, const void* b) { const uint64_t x = *(const uint64_t*)a, y = *(const uint64_t*)b; return x < y ? -1 : x > y; }
// ids of Sims that are not household, not selected and of known scope; n 0 clears (every follower passes again)
void AtlasLrNpcSet(const uint64_t* ids, int n) {
  uint64_t* c = n > 0 ? (uint64_t*)malloc(sizeof(uint64_t) * (size_t)n) : NULL;
  if (c) { memcpy(c, ids, sizeof(uint64_t) * (size_t)n); qsort(c, (size_t)n, sizeof *c, CmpU64); }
  AcquireSRWLockExclusive(&g_npcLock);
  uint64_t* old = g_npc;
  g_npc = c, g_npcN = c ? n : 0;
  ReleaseSRWLockExclusive(&g_npcLock);
  free(old);
}
static bool Npc(uint64_t id) {
  AcquireSRWLockShared(&g_npcLock);
  const bool hit = g_npcN && bsearch(&id, g_npc, (size_t)g_npcN, sizeof id, CmpU64) != NULL;
  ReleaseSRWLockShared(&g_npcLock);
  return hit;
}

typedef bool(__fastcall* PlanLockedFn)(void* world, void* edx, DWORD list, DWORD starts, DWORD goals, DWORD a4, DWORD a5, DWORD a6, DWORD a7, DWORD a8, DWORD a9, DWORD a10);
static PlanLockedFn g_planLocked = (PlanLockedFn)(DWORD_PTR)0x0082C6E0;
static DWORD WINAPI WorldMgr() { return *(const DWORD*)(DWORD_PTR)kWorldMgrPP; }
static DWORD(WINAPI* g_worldMgr)() = WorldMgr;  // the test points it at a fake

// Route_PlanLocked is __thiscall (ecx = routing world: 0x8292D0 -> 0x836200 is mov eax, [0x11D9128] [verified]), 10 stack dwords, ret 28h, bool in AL (s3 docs/15 §2):
// __fastcall with a dummy edx has the same stack layout and cleanup.
static bool __fastcall Guard(void* world, void* edx, DWORD list, DWORD starts, DWORD goals, DWORD a4, DWORD a5, DWORD a6, DWORD a7, DWORD a8, DWORD a9, DWORD a10) {
  const DWORD wm = g_worldMgr();
  if (world && wm && goals) {
    const BYTE* R = (const BYTE*)world + 0x54;
    const int f = GoalsFar((const DWORD*)(DWORD_PTR)goals, *(const float*)(DWORD_PTR)(wm + 0xB4), *(const float*)(DWORD_PTR)(wm + 0xB8), *(const uint32_t*)R, *(const uint32_t*)(R + 4));
    const uint64_t follower = (uint64_t)a10 << 32 | a9;  // route+0x44 : route+0x40, pushed at 0x760D9F
    if (f == 1 && !Npc(follower)) InterlockedIncrement(&c_farPassed);  // household, selected or unknown scope: EA's own plan
    else if (f == 1) {
      InterlockedIncrement(&c_unrouted);
      const float* g0 = (const float*)(DWORD_PTR)((const DWORD*)(DWORD_PTR)goals)[0];
      LOGKEY(kKeyRefuse, "far goal refused (lrUnrouted %ld): NPC follower 0x%016llX, goal %.1f, %.1f: EA's no-path result", c_unrouted,
             (unsigned long long)follower, g0[0], g0[2]);
      return false;
    }
    if (f == 2) InterlockedIncrement(&c_mixed);
  }
  return g_planLocked(world, edx, list, starts, goals, a4, a5, a6, a7, a8, a9, a10);
}

// The call site: e8 rel32 -> 0x82C6E0 at 0x760DE1 (Route_PlanCommon 0x7606E0, s3 docs/15 §2) [verified bytes, Steam 1.67].
static const DWORD kGuardSite = 0x00760DE1;
static const BYTE kGuardBytes[5] = {0xE8, 0xFA, 0xB8, 0x0C, 0x00};
static bool SiteOk(const BYTE* at) { return !memcmp(at, kGuardBytes, 5); }

#ifndef LR_TEST
static bool Write(DWORD at, const BYTE* b, int n) {
  DWORD old;
  if (!VirtualProtect((void*)(DWORD_PTR)at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
  memcpy((void*)(DWORD_PTR)at, b, n);
  VirtualProtect((void*)(DWORD_PTR)at, n, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)at, n);
  return !memcmp((void*)(DWORD_PTR)at, b, n);
}

bool AtlasLongRouteInstall(const char* ini) {
  g_pack = GetPrivateProfileIntA("LongRoute", "Pack", 0, ini) == 1;
  const bool guard = GetPrivateProfileIntA("LongRoute", "Guard", 0, ini) == 1;
  if (g_pack && GetPrivateProfileIntA("PagedLots", "Oop", 0, ini) != 1) { Log("Pack off: needs the region store ([PagedLots] Oop=1, docs/025)"); g_pack = 0; }
  if (g_pack && !(g_io = (BYTE*)VirtualAlloc(NULL, kIo, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) { Log("Pack off: no channel buffer"); g_pack = 0; }
  if (guard) {
    if (!SiteOk((const BYTE*)(DWORD_PTR)kGuardSite)) Log("Guard SKIP: bytes at 0x%08lX differ (not Steam 1.67, or another mod patched the call): nothing patched", kGuardSite);
    else {
      BYTE p[5] = {0xE8};
      *(int32_t*)(p + 1) = (int32_t)((DWORD)(DWORD_PTR)Guard - (kGuardSite + 5));
      if (Write(kGuardSite, p, 5)) g_guard = 1;
      else Log("Guard SKIP: write at 0x%08lX failed", kGuardSite);
    }
  }
  if (!g_pack && !g_guard) { Log("off ([LongRoute] Pack=0 Guard=0)"); return false; }
  Log("on: Pack %d (protocol %u ops %u-%u), Guard %d (call 0x%08lX -> Route_PlanLocked 0x82C6E0 in Route_PlanCommon 0x7606E0)", g_pack, kAtlasOopProto,
      kAoLrPut, kAoLrDrop, g_guard, kGuardSite);
  return true;
}
#endif

// World quit: every slot live again (the next world's window starts whole), one count line; the host drops its tiles
// through oop.cpp's Forget all. Buffers stay for the process (one each).
void AtlasLongRouteWorldQuit() {
  if (!g_pack && !g_guard) return;
  for (int i = 0; i < 8; i++) InterlockedExchange(&g_notLive[i], 0);
  InterlockedExchange(&g_anyNotLive, 0);
  memset(g_held, 0, sizeof g_held);  // the host drops its tiles through Forget all
  AtlasLrNpcSet(NULL, 0);
  Log("world quit: lrUnrouted %ld, lrFarPassed %ld, lrMixed %ld, packs %ld (refused %ld), sent %ld (refused %ld), lrTileLost %ld", c_unrouted, c_farPassed,
      c_mixed, c_packs, c_packBad, c_sent, c_sendBad, c_tileLost);
  free(g_tile), g_tile = NULL, g_tileCap = 0;
}
