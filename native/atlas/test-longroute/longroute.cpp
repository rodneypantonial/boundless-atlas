// Offline self-check of the long-route game side (native/atlas/longroute.cpp: LR-2 pack and send, LR-5 guard) and the
// host tile store and tile graph (native/atlas-oop/longroute.inl: LR-4), x86 like atlas.asi. The host runs behind a
// fake channel; the routing graph R is a fake one in our memory with EA's layout (s3 docs/99 §1.4).
//
//   longroute.exe [<store.lrts>]   self-checks (PASS / FAIL, exit code); with a store made by tools/lr-cut.ts (build.cmd
//                                  passes the `fixture` one), the host also loads it: the TS cut and the C++ host agree
#define LR_TEST 1
#define NOMINMAX
#include "../longroute.cpp"
#include <vector>
#include <map>
#include <queue>
#include <string>
#include <unordered_map>
#include <algorithm>
#include <functional>

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

namespace host {
static int g_lines;
static void Line(const char*, const char* fmt, ...) { g_lines++; va_list a; va_start(a, fmt); if (getenv("LR_VERBOSE")) { vprintf(fmt, a); printf("\n"); } va_end(a); }
static double Us() { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return c.QuadPart * 1e6 / f.QuadPart; }
#include "../../atlas-oop/longroute.inl"
}

// ---- fakes of atlas.cpp, oop.cpp ----
static int g_armed = 1, g_calls;
void AtlasLogV(const char* fmt, va_list a) { if (getenv("LR_VERBOSE")) { vprintf(fmt, a); printf("\n"); } }
bool AtlasOopArmed() { return g_armed != 0; }
static wchar_t g_pageRoot[MAX_PATH];  // a scratch page root under %TEMP% (G-655 tile files), never the player's folder
const wchar_t* AtlasPageRoot() { return g_pageRoot[0] ? g_pageRoot : NULL; }
static std::vector<BYTE> g_chan(256u << 10);
bool AtlasOopTerCall(uint32_t op, uint32_t arg, const void* in, uint32_t inLen, void* out, uint32_t cap, uint32_t* outLen, const char*) {
  if (outLen) *outLen = 0;
  if (!g_armed || inLen > g_chan.size()) return false;
  memcpy(g_chan.data(), in, inLen);
  uint32_t n = 0;
  g_calls++;
  if (!host::LrHandle(op, arg, g_chan.data(), inLen, &n, (uint32_t)g_chan.size()) || n > cap) return false;
  if (out && n) memcpy(out, g_chan.data(), n);
  if (outLen) *outLen = n;
  return true;
}

// ---- a fake R: w x w chunks, two waypoints per chunk ----
// wp0 at (8, 8) m in its chunk: walk edges (byte 7) to wp0 of the 4 neighbours and to wp1; blocked in the wall column
// (cx == wallX, both waypoints) except at the gap row. wp1 at (24, 24): road (byte 3) to wp1 east and west on rows cz % 4 == 0.
struct FakeR {
  uint32_t w;
  std::vector<uint32_t> table;
  std::vector<BYTE> area;
  int wallX, gapZ;
};
static uint16_t Ref(int wp, int dx, int dz) { return (uint16_t)(wp | ((dx + 3) << 10) | ((dz + 3) << 13)); }
static FakeR MakeR(uint32_t w, int wallX, int gapZ) {
  FakeR r{w, std::vector<uint32_t>(w * w), {}, wallX, gapZ};
  for (uint32_t cz = 0; cz < w; cz++) for (uint32_t cx = 0; cx < w; cx++) {
    std::vector<BYTE> blk(2 + 4);
    blk[0] = 2;
    std::vector<BYTE> recs;
    for (int wp = 0; wp < 2; wp++) {
      std::vector<uint16_t> refs;
      std::vector<BYTE> eb;
      if (wp == 0) {
        const int d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (auto& v : d) if ((int)cx + v[0] >= 0 && (int)cz + v[1] >= 0 && cx + v[0] < w && cz + v[1] < w) refs.push_back(Ref(0, v[0], v[1])), eb.push_back(7);
        refs.push_back(Ref(1, 0, 0)), eb.push_back(7);
      } else {
        refs.push_back(Ref(0, 0, 0)), eb.push_back(7);
        if (cz % 4 == 0) {
          if (cx + 1 < w) refs.push_back(Ref(1, 1, 0)), eb.push_back(3);
          if (cx > 0) refs.push_back(Ref(1, -1, 0)), eb.push_back(3);
        }
      }
      const bool blocked = (int)cx == wallX && (int)cz != gapZ;
      const uint16_t at = (uint16_t)(6 + recs.size());
      memcpy(&blk[2 + 2 * wp], &at, 2);
      recs.push_back((BYTE)refs.size());
      recs.push_back((BYTE)(0x50 | (blocked ? 0x80 : 0)));
      recs.push_back(0);
      recs.push_back(wp ? 192 : 64), recs.push_back(wp ? 192 : 64);
      for (uint16_t x : refs) recs.push_back((BYTE)x), recs.push_back((BYTE)(x >> 8));
      for (BYTE e : eb) recs.push_back(e);
    }
    blk.insert(blk.end(), recs.begin(), recs.end());
    r.table[cz * w + cx] = (uint32_t)r.area.size();
    r.area.insert(r.area.end(), blk.begin(), blk.end());
  }
  return r;
}
static LrR View(const FakeR& f) { return LrR{f.w, f.w, f.table.data(), f.area.data(), (uint32_t)f.area.size()}; }

// Full Dijkstra over the whole fake R in one mode (the reference the coarse route is compared with).
static double FullCost(const FakeR& f, int mode, float sx, float sz, float gx, float gz) {
  const uint32_t n = f.w * f.w * 2;
  auto pos = [&](uint32_t i, float* x, float* z) { const uint32_t c = i / 2, wp = i % 2; *x = (c % f.w) * 32.0f + (wp ? 24.0f : 8.0f); *z = (c / f.w) * 32.0f + (wp ? 24.0f : 8.0f); };
  auto blocked = [&](uint32_t i) { const BYTE* b = &f.area[f.table[i / 2]]; return (b[*(const uint16_t*)(b + 2 + 2 * (i % 2)) + 1] & 0x80) != 0; };
  auto nearest = [&](float x, float z) {
    uint32_t best = 0; float bd = 1e30f;
    for (uint32_t i = 0; i < n; i++) {
      if (mode == kLrCar && !((i % 2) && (i / 2 / f.w) % 4 == 0)) continue;  // car: only road waypoints have usable edges
      if (mode == kLrWalk && blocked(i)) continue;
      float px, pz; pos(i, &px, &pz);
      if (hypotf(px - x, pz - z) < bd) bd = hypotf(px - x, pz - z), best = i;
    }
    return best;
  };
  const uint32_t s = nearest(sx, sz), g = nearest(gx, gz);
  std::vector<double> d(n, 1e300);
  typedef std::pair<double, uint32_t> Q;
  std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
  d[s] = 0, q.push({0, s});
  while (!q.empty()) {
    Q t = q.top(); q.pop();
    if (t.first > d[t.second]) continue;
    const uint32_t c = t.second / 2;
    const BYTE* b = &f.area[f.table[c]];
    const BYTE* p = b + *(const uint16_t*)(b + 2 + 2 * (t.second % 2));
    for (int k = 0; k < p[0]; k++) {
      const uint16_t ref = *(const uint16_t*)(p + 5 + 2 * k);
      const BYTE e = p[5 + 2 * p[0] + k];
      const int tx = (int)(c % f.w) + ((ref >> 10) & 7) - 3, tz = (int)(c / f.w) + (ref >> 13) - 3;
      const uint32_t to = (uint32_t)(tz * (int)f.w + tx) * 2 + (ref & 0x3FF);
      if (mode == kLrWalk ? (e == 0 || blocked(to)) : e != 3) continue;
      float ax, az, bx, bz; pos(t.second, &ax, &az), pos(to, &bx, &bz);
      const double nd = t.first + (mode == kLrWalk ? 10.0 : 1.0) * hypotf(bx - ax, bz - az);
      if (nd < d[to]) d[to] = nd, q.push({nd, to});
    }
  }
  return d[g];
}

static AoLrRouteOut Route(int mode, float sx, float sz, float gx, float gz, std::vector<AoLrHop>* hops = nullptr) {
  BYTE io[sizeof(AoLrRouteOut) + 64 * sizeof(AoLrHop)];
  const AoLrRouteIn q{(uint32_t)mode, 64, sx, sz, gx, gz};
  uint32_t got = 0;
  AoLrRouteOut r{};
  if (!AtlasOopTerCall(kAoLrRoute, 0, &q, sizeof q, io, sizeof io, &got, "route") || got < sizeof r) return r;
  memcpy(&r, io, sizeof r);
  if (hops) hops->assign((AoLrHop*)(io + sizeof r), (AoLrHop*)(io + sizeof r) + r.count);
  return r;
}

// ---- guard fakes ----
static int g_planCalls;
static bool __fastcall FakePlanLocked(void*, void*, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD) { g_planCalls++; return true; }
static BYTE g_wm[0x100];
static DWORD WINAPI FakeWorldMgr() { return (DWORD)(DWORD_PTR)g_wm; }

int main(int argc, char** argv) {
  g_io = (BYTE*)malloc(kIo);
  g_pack = 1;
  GetTempPathW(MAX_PATH, g_pageRoot);
  _snwprintf(g_pageRoot + wcslen(g_pageRoot), 64, L"atlas-lr-selftest-%lu\\", GetCurrentProcessId());
  CreateDirectoryW(g_pageRoot, NULL);
  host::LrSetDir(g_pageRoot, GetCurrentProcessId());
  CHECK(!host::g_lr.dir.empty());
  // 1. pack one inner tile of a 64 x 64-chunk R (4 x 4 tiles), host build
  FakeR f = MakeR(64, 20, 5);
  const char* why;
  const uint32_t n = AtlasLrPack(View(f), 32, 32, 7, -3, 9, NULL, 0, &why);
  CHECK(n > kLrHead + 256 * 6);
  std::vector<BYTE> t(n);
  CHECK(AtlasLrPack(View(f), 32, 32, 7, -3, 9, t.data(), n, &why) == n);
  uint32_t links, epoch;
  int32_t tx;
  memcpy(&links, &t[24], 4), memcpy(&epoch, &t[16], 4), memcpy(&tx, &t[8], 4);
  CHECK(links == 16 * 4 + 4 * 2 && epoch == 9 && tx == 7);  // wp0 on 4 sides, roads on 4 rows east and west
  CHECK(AtlasLrPack(View(f), 32, 32, 7, -3, 9, t.data(), n - 1, &why) == 0);  // buffer one byte short: refused
  CHECK(AtlasLrPack(View(f), 8, 16, 7, -3, 9, NULL, 0, &why) == 0);             // slot off the 16-chunk grid
  {
    host::LrTile ht;
    ht.bytes.assign(t.begin(), t.end());
    const char* w = nullptr;
    CHECK(host::LrBuild(ht, &w));
    CHECK(ht.x.size() == 512 && fabsf(ht.x[0] - (7 * 512.0f + 8.0f)) < 1e-3f && fabsf(ht.z[1] - (-3 * 512.0f + 24.0f)) < 1e-3f);
    CHECK(ht.outFrom.size() == links);
    CHECK(ht.mode[kLrWalk].ent.size() == 4 * 4 && ht.mode[kLrCar].ent.size() == 2 * 4);  // 4 sides x 4 segments; car: E / W x 4 road rows
    ht.bytes[kLrHead + 256 * 6 + 3] ^= 1;
    CHECK(!host::LrBuild(ht, &w) && !strcmp(w, "hash differs"));
  }
  // a damaged R: a record offset past the area
  {
    FakeR bad = f;
    bad.table[32 * 64 + 32] = (uint32_t)bad.area.size() - 3;
    CHECK(AtlasLrPack(View(bad), 32, 32, 7, -3, 9, NULL, 0, &why) == 0 && strstr(why, "past"));
  }
  // 2. send: one piece and many pieces, hash verified; a damaged tile is refused and the slot stays live
  CHECK(AtlasLrSend(t.data(), n));
  CHECK(host::g_lr.tiles.size() == 1);
  g_piece = 1000;
  const int c0 = g_calls;
  CHECK(AtlasLrSend(t.data(), n) && g_calls - c0 == (int)((n + 1000 - sizeof(AoLrPutIn) - 1) / (1000 - sizeof(AoLrPutIn))));
  CHECK(host::g_lr.tiles.size() == 1);  // the same key replaced
  std::vector<BYTE> dam(t);
  dam[n - 1] ^= 0x55;
  CHECK(!AtlasLrSend(dam.data(), n) && c_sendBad == 1);
  g_piece = kIo;
  {  // an out-of-order piece is refused
    BYTE in[sizeof(AoLrPutIn) + 8] = {};
    const AoLrPutIn h{7, -3, 9, n, 500, 0};
    memcpy(in, &h, sizeof h);
    AoLrAck a{};
    uint32_t got = 0;
    CHECK(AtlasOopTerCall(kAoLrPut, 0, in, sizeof in, &a, sizeof a, &got, "put") && a.state == 0);
  }
  {  // read the stored tile back in pieces (LR-3's enter): the same bytes
    std::vector<BYTE> back;
    BYTE io[4096];
    for (uint32_t off = 0;;) {
      const AoLrGetIn g{7, -3, off, 0};
      uint32_t got = 0;
      AoLrGetOut o{};
      CHECK(host::LrHandle(kAoLrGet, 0, (memcpy(io, &g, sizeof g), io), sizeof g, &got, sizeof io));
      memcpy(&o, io, sizeof o);
      back.insert(back.end(), io + sizeof o, io + sizeof o + o.count);
      off += o.count;
      if (!o.count || off >= o.total) break;
    }
    CHECK(back.size() == n && !memcmp(back.data(), t.data(), n));
    const AoLrGetIn none{99, 99, 0, 0};
    uint32_t got = 0;
    memcpy(io, &none, sizeof none);
    CHECK(host::LrHandle(kAoLrGet, 0, io, sizeof none, &got, sizeof io) && got == sizeof(AoLrGetOut) && ((AoLrGetOut*)io)->total == 0);
  }
  host::LrFree();
  // 3. AtlasLrLeave without the store armed packs nothing
  g_armed = 0;
  CHECK(AtlasLrLeave(16, 16, 0, 0, 1) == 0 && c_packs == 0);
  g_armed = 1;
  // 4. tile graph: 9 tiles of R as world tiles (0..2, 0..2), routes against a full Dijkstra over all of R
  for (int sz = 0; sz < 3; sz++) for (int sx = 0; sx < 3; sx++) {
    const uint32_t m = AtlasLrPack(View(f), sx * 16, sz * 16, sx, sz, 1, NULL, 0, &why);
    std::vector<BYTE> b(m);
    CHECK(AtlasLrPack(View(f), sx * 16, sz * 16, sx, sz, 1, b.data(), m, &why) == m && AtlasLrSend(b.data(), m));
  }
  CHECK(host::g_lr.tiles.size() == 9);
  const float pts[][4] = {{100, 100, 1400, 1400}, {40, 1500, 1500, 40}, {600, 300, 900, 1300}, {100, 700, 1450, 760}};
  for (auto& p : pts) {
    std::vector<AoLrHop> hops;
    const AoLrRouteOut r = Route(kLrWalk, p[0], p[1], p[2], p[3], &hops);
    const double full = FullCost(f, kLrWalk, p[0], p[1], p[2], p[3]);
    CHECK(r.found == kLrPath && r.count >= 2);
    CHECK(r.cost >= full * 0.999 && r.cost <= full * 1.5);  // coarse: never cheaper than the true shortest path, near it
    // every one of these crosses the wall (chunk column 20, in tile column 1): only at its gap, chunk row 5 = tile (1, 0)
    bool viaGap = false;
    for (auto& h : hops) viaGap |= h.tx == 1 && h.tz == 0;
    CHECK(viaGap);
    if (getenv("LR_VERBOSE")) printf("route %g,%g -> %g,%g: cost %g, full %g, %u hops, %u expanded, %u us\n", p[0], p[1], p[2], p[3], r.cost, full, r.count, r.expanded, r.us);
  }
  {  // same tile, connected: direct
    const AoLrRouteOut r = Route(kLrWalk, 40, 40, 400, 400);
    CHECK(r.found == kLrDirect && fabs(r.cost - FullCost(f, kLrWalk, 40, 40, 400, 400)) < 1e-2);
  }
  {  // car: along a road row across tiles (row cz 4: z 152); between rows there is no road
    const AoLrRouteOut a = Route(kLrCar, 30, 152, 1500, 152);
    CHECK(a.found == kLrPath && fabs(a.cost - FullCost(f, kLrCar, 30, 152, 1500, 152)) < 1.0);
    const AoLrRouteOut b = Route(kLrCar, 30, 152, 1500, 280);  // nearest road waypoint: row 8 (z 280)
    CHECK(b.found == kLrNoRoute);
  }
  CHECK(Route(kLrWalk, 100, 100, 5000, 100).found == kLrNoTile);
  CHECK(Route(7, 100, 100, 400, 100).found == kLrBadMode);
  // drop one tile on the only gap: walk west -> east across the wall has no route then
  {
    const AoLrKey k{1, 0};
    CHECK(AtlasOopTerCall(kAoLrDrop, 0, &k, sizeof k, NULL, 0, NULL, "drop"));
    CHECK(host::g_lr.tiles.size() == 8 && Route(kLrWalk, 100, 1400, 1400, 1400).found == kLrNoRoute);
  }
  {
    AoLrStatus s{};
    uint32_t got = 0;
    CHECK(AtlasOopTerCall(kAoLrStatus, 0, NULL, 0, &s, sizeof s, &got, "status") && got == sizeof s && s.tiles == 8 && s.queries >= 8);
  }
  CHECK(AtlasOopTerCall(kAoLrDrop, 1, NULL, 0, NULL, 0, NULL, "drop all") && host::g_lr.tiles.empty() && host::g_lr.bytes == 0);
  // 5. store load: two tiles and one damaged; the TS cut's store when given
  {
    std::vector<uint8_t> st(16, 0);
    const uint32_t m = kLrStoreMagic, v = 1, cnt = 3;
    memcpy(&st[0], &m, 4), memcpy(&st[4], &v, 4), memcpy(&st[8], &cnt, 4);
    for (int i = 0; i < 3; i++) {
      std::vector<BYTE> b(AtlasLrPack(View(f), 0, i * 16, 0, i, 1, NULL, 0, &why));
      AtlasLrPack(View(f), 0, i * 16, 0, i, 1, b.data(), (uint32_t)b.size(), &why);
      if (i == 2) b[40] ^= 1;
      const uint32_t sz = (uint32_t)b.size();
      st.insert(st.end(), (BYTE*)&sz, (BYTE*)&sz + 4), st.insert(st.end(), b.begin(), b.end());
    }
    const char* w = nullptr;
    CHECK(host::LrLoadStore(st, &w) == 2 && host::g_lr.bad >= 1);
    st.resize(st.size() - 10);
    std::vector<std::vector<uint8_t>> parts;
    CHECK(!host::LrSplit(st, parts, &w));  // truncated
    host::LrFree();
  }
  if (argc > 1) {
    FILE* fp = fopen(argv[1], "rb");
    CHECK(fp != NULL);
    if (fp) {
      std::vector<uint8_t> st;
      BYTE buf[65536];
      size_t k;
      while ((k = fread(buf, 1, sizeof buf, fp)) > 0) st.insert(st.end(), buf, buf + k);
      fclose(fp);
      const char* w = nullptr;
      const uint32_t bad0 = host::g_lr.bad, taken = host::LrLoadStore(st, &w);
      CHECK(taken == 16 && host::g_lr.bad == bad0);
      // the fixture is a 64 x 64-chunk grid at tile0 (10, 20): one waypoint per chunk centre, walk edges byte 7
      const AoLrRouteOut r = Route(kLrWalk, 10 * 512 + 16, 20 * 512 + 16, 13 * 512 + 500, 23 * 512 + 500);
      CHECK(r.found == kLrPath && r.cost >= 10.0f * (2048 - 32) * 2 * 0.999f && r.cost < 10.0f * 2048 * 2 * 1.2f);
      printf("store %s: %u tiles, route cost %g (%u hops)\n", argv[1], taken, r.cost, r.count);
      host::LrFree();
    }
  }
  // 5b. F20 / G-655: the read-back of a held tile checks every reply (epoch, size, hash); every stored tile is also a
  // file, and after a host loss the read goes to that file, checked the same way
  {
    wchar_t file[MAX_PATH];
    CHECK(AtlasLrSend(t.data(), n));
    CHECK(LrFile(7, -3, file) && GetFileAttributesW(file) != INVALID_FILE_ATTRIBUTES);  // stored = on disk too
    LrHold(2, 3, t.data(), n);
    std::vector<BYTE> back(n);
    CHECK(AtlasLrEnterRead(2, 3, back.data(), n) == n && back == t && c_tileLost == 0 && c_fileReads == 0);  // from the host
    CHECK(AtlasLrEnterRead(4, 4, back.data(), n) == 0 && c_tileLost == 0);                // never sent: nothing lost
    CHECK(AtlasLrEnterRead(2, 3, back.data(), n - 1) == 0 && g_held[3 * 16 + 2].held);    // short buffer: kept
    for (auto& kv : host::g_lr.tiles) kv.second.epoch = 10;                               // the host holds another epoch
    CHECK(AtlasLrEnterRead(2, 3, back.data(), n) == 0 && c_tileLost == 1 && !g_held[3 * 16 + 2].held);
    CHECK(AtlasLrSend(t.data(), n));
    LrHold(2, 3, t.data(), n), LrHold(5, 0, t.data(), n);
    g_armed = 0;                                                                          // host lost
    std::fill(back.begin(), back.end(), (BYTE)0);
    CHECK(AtlasLrEnterRead(2, 3, back.data(), n) == n && back == t && c_fileReads == 1 && c_tileLost == 1 && g_held[3 * 16 + 2].held);
    CHECK(AtlasLrLeave(0, 0, 0, 0, 0) == 0);                                              // no pack after a loss
    {  // a file that is not the tile sent: refused, the record goes
      FILE* w = _wfopen(file, L"r+b");
      CHECK(w && fseek(w, (long)n - 1, SEEK_SET) == 0 && fputc(t[n - 1] ^ 0x55, w) != EOF);
      if (w) fclose(w);
    }
    CHECK(AtlasLrEnterRead(5, 0, back.data(), n) == 0 && c_tileLost == 2 && !g_held[5].held);
    CHECK(DeleteFileW(file));                                                             // no file: lost
    CHECK(AtlasLrEnterRead(2, 3, back.data(), n) == 0 && c_tileLost == 3 && !g_held[3 * 16 + 2].held);
    g_armed = 1;
    CHECK(AtlasLrSend(t.data(), n));
    LrHold(2, 3, t.data(), n);
    AtlasOopTerCall(kAoLrDrop, 1, NULL, 0, NULL, 0, NULL, "drop all");                  // the host no longer has it
    CHECK(AtlasLrEnterRead(2, 3, back.data(), n) == 0 && c_tileLost == 4);
    CHECK(GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES);                           // drop all deletes the files
    host::g_lr.dir.clear();                                                               // no folder: a put is refused
    CHECK(!AtlasLrSend(t.data(), n));
    host::LrSetDir(g_pageRoot, GetCurrentProcessId());
    // a folder of an ended game is swept at the next Hello; this game's stays
    wchar_t stale[MAX_PATH], sf[MAX_PATH];
    _snwprintf(stale, MAX_PATH, L"%slr\\host-4000000000\\", g_pageRoot), stale[MAX_PATH - 1] = 0;
    CreateDirectoryW(stale, NULL);
    _snwprintf(sf, MAX_PATH, L"%sx.lrt", stale), sf[MAX_PATH - 1] = 0;
    FILE* sfp = _wfopen(sf, L"wb");
    if (sfp) fclose(sfp);
    CHECK(host::LrSetDir(g_pageRoot, GetCurrentProcessId()) == 1 && GetFileAttributesW(stale) == INVALID_FILE_ATTRIBUTES && !host::g_lr.dir.empty());
  }
  // 6. guard: a fake routing world (R at +0x54: 48 x 48 chunks, its own numbers) and world manager (origin +0xB4 / +0xB8)
  g_planLocked = FakePlanLocked;
  g_worldMgr = FakeWorldMgr;
  *(float*)(g_wm + 0xB4) = 100.0f, *(float*)(g_wm + 0xB8) = 200.0f;
  static BYTE world[0x100];
  *(uint32_t*)(world + 0x54) = 48, *(uint32_t*)(world + 0x58) = 48;
  static BYTE route[0x200];
  float pts64[3][16] = {};
  auto vec = [&](int a, int b, DWORD* v) { v[0] = (DWORD)(DWORD_PTR)pts64[a], v[1] = (DWORD)(DWORD_PTR)pts64[b]; };
  pts64[0][0] = 150, pts64[0][2] = 250;     // slot (0, 0)
  pts64[1][0] = 100 + 600, pts64[1][2] = 250;  // slot (1, 0)
  pts64[2][0] = 100 + 2000, pts64[2][2] = 250; // outside R's box (48 x 32 = 1536 m)
  DWORD v[3];
  const DWORD list = (DWORD)(DWORD_PTR)(route + 0xE0);
  vec(0, 2, v);
  CHECK(Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 0, 0) && g_planCalls == 1);  // both live: pass
  AtlasLrSlotLive(0, 0, false);
  vec(0, 1, v);
  // F5: no NPC named (before LR-6 nothing names one): unknown scope counts as household, EA's own plan
  CHECK(Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 7, 5) && g_planCalls == 2 && c_unrouted == 0 && c_farPassed == 1);
  const uint64_t npcs[2] = {0x0000000900000001ull, 0x0000000500000007ull};
  AtlasLrNpcSet(npcs, 2);
  CHECK(Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 8, 5) && g_planCalls == 3 && c_farPassed == 2);   // not named: passes
  g_planCalls = 1;
  CHECK(!Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 7, 5) && g_planCalls == 1 && c_unrouted == 1);  // named NPC, all far: refused
  vec(0, 2, v);
  CHECK(Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 0, 0) && g_planCalls == 2 && c_mixed == 1);    // mixed: pass, counted
  vec(2, 3, v);
  CHECK(!Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 7, 5) && c_unrouted == 2);                     // outside the box
  pts64[2][0] = NAN;
  CHECK(!Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 7, 5) && c_unrouted == 3);                     // NaN is far
  vec(0, 0, v);
  CHECK(Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 0, 0) && g_planCalls == 3);                     // no goal: EA's own early-out
  {  // G-654: the script half's NpcSet (a Mono ulong[]: max_length at +12, data at +16); a set older than 2 s counts as none
    struct { void* vt; void* sync; void* bounds; uint32_t max; uint64_t d[2]; } arr = {0, 0, 0, 2, {0x0000000500000007ull, 0x42ull}};
    CHECK(IcLrNpcSet((const BYTE*)&arr, 3) == -1 && IcLrNpcSet((const BYTE*)&arr, -1) == -1 && IcLrNpcSet(NULL, 0) == -1);  // over max_length, bad
    CHECK(IcLrNpcSet((const BYTE*)&arr, 2) == 2 && Npc(0x42ull) && Npc(0x0000000500000007ull) && !Npc(0x43ull));
    InterlockedExchange(&g_npcAt, (LONG)(GetTickCount() - 3000));
    vec(0, 1, v);  // one far goal (slot 0, 0 not live), follower named NPC above
    const int pc = g_planCalls;
    CHECK(!Npc(0x42ull) && Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 7, 5) && g_planCalls == pc + 1);  // stale: every follower passes
    CHECK(IcLrGuardOn() == g_guard);
    CHECK(IcLrNpcSet((const BYTE*)&arr, 0) == 0 && !Npc(0x42ull));                                  // empty push clears
    AtlasLrNpcSet(npcs, 2);
  }
  {  // round 3: household delta. A Sim EA's event named as joined passes at once, even while a push still names it NPC
    CHECK(Npc(0x0000000500000007ull) && Npc(0x0000000900000001ull));
    const LONG joins = c_hhJoins;
    CHECK(IcLrHhJoin(0x0000000500000007ull) == 1 && c_hhJoins == joins + 1);
    vec(0, 1, v);
    const int pc = g_planCalls;
    const LONG un = c_unrouted, hp = c_hhPassed;
    CHECK(Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 7, 5) && g_planCalls == pc + 1 && c_unrouted == un && c_hhPassed == hp + 1);
    CHECK(!Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 1, 9) && c_unrouted == un + 1);  // the other NPC: still refused
    AtlasLrNpcSet(npcs, 2);  // a stale-built push naming it again: the delta still holds
    CHECK(!Npc(0x0000000500000007ull) && Npc(0x0000000900000001ull));
    g_hhAt[(g_hhNext - 1) & 63] = GetTickCount() - 3000;  // past kHhKeepMs: the set decides again
    CHECK(Npc(0x0000000500000007ull));
    for (int i = 0; i < 64; i++) AtlasLrHhJoin(0x100ull + i);  // the ring wraps: the oldest drops, the newest holds
    CHECK(g_hh[(g_hhNext - 1) & 63] == 0x13Full && g_hhNext >= 65);
    AtlasLrHhJoin(0x0000000900000001ull);
  }
  AtlasLongRouteWorldQuit();
  CHECK(!Npc(0x0000000500000007ull) && !g_held[3 * 16 + 2].held && g_hhNext == 0 && !g_hh[0]);  // world quit: NPC set, delta, held cleared
  vec(0, 1, v);
  CHECK(Guard(world, NULL, list, 0, (DWORD)(DWORD_PTR)v, 0, 0, 0, 0, 0, 0, 0) && g_planCalls == 6 && !g_anyNotLive);  // world quit: every slot live
  AtlasLrSlotLive(16, 0, false);
  CHECK(!g_anyNotLive);  // a slot past the 16 x 16 window is ignored
  const BYTE good[5] = {0xE8, 0xFA, 0xB8, 0x0C, 0x00}, other[5] = {0xE8, 0x00, 0x00, 0x00, 0x00};
  CHECK(SiteOk(good) && !SiteOk(other));
  {  // scratch page root: every file and folder the checks made
    wchar_t d[MAX_PATH];
    _snwprintf(d, MAX_PATH, L"%slr\\host-%lu\\", g_pageRoot, GetCurrentProcessId()), d[MAX_PATH - 1] = 0;
    host::LrDeleteFiles(d);
    RemoveDirectoryW(d);
    _snwprintf(d, MAX_PATH, L"%slr", g_pageRoot), d[MAX_PATH - 1] = 0;
    RemoveDirectoryW(d);
    RemoveDirectoryW(g_pageRoot);
  }
  printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
