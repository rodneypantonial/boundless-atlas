// Terrain optimizer copy store of atlas-oop.dll (docs/044 TP-2), included by plugin.cpp inside its namespace.
// The game uploads the height rows of the map the optimizer would copy, the host builds the N x N copy with
// native/atlas/terrainopt.h (bit-identical to EA's code, tools/selftest/terrainopt) on its own thread, answers the
// whole-map threshold search there too, and serves 64 x 64 tiles. One copy at a time; generation numbers from the
// game make stale requests fail instead of returning another copy's tiles. Nothing is written to disk.
//
// Locking: the handler runs with g_mu held. The terrain thread takes g_mu only to pick up a job and publish its
// result; while it builds, the state is kAoTerBuilding and no handler op touches the grid. Reads of a ready grid
// (tiles, threshold) never write it.

struct TerJob { uint32_t kind, gen; AoTerThrIn thr; };  // kind 1 build, 2 threshold
struct Terrain {
  AoTerBegin shape{};
  uint32_t state = kAoTerNone, buildMs = 0, thrMs = 0, thrSeq = 0, tilesServed = 0, busy = 0, rowsPut = 0;
  AoTerThr thr{};
  std::vector<uint16_t> heights;  // count x count, dropped after the build
  std::vector<uint32_t> grid;     // N x N slots
};
Terrain g_ter;
std::deque<TerJob> g_terJobs;
std::condition_variable g_terCv;

void TerFree() {  // with g_mu held and the terrain thread idle
  std::vector<uint16_t>().swap(g_ter.heights);
  std::vector<uint32_t>().swap(g_ter.grid);
  g_ter.state = kAoTerNone;
}

DWORD WINAPI TerWorker(void*) {
  for (;;) {
    TerJob j;
    {
      std::unique_lock<std::mutex> lk(g_mu);
      g_terCv.wait(lk, [] { return !g_terJobs.empty(); });
      j = g_terJobs.front();
      g_terJobs.pop_front();
      if (j.gen != g_ter.shape.gen) continue;  // a newer Begin or an End came first
      g_ter.busy = 1;
    }
    const double t0 = Us();
    bool ok = true;
    AoTerThr out{};
    try {
      if (j.kind == 1) {
        const AoTerBegin& s = g_ter.shape;
        g_ter.grid.assign((size_t)s.n * s.n, 0);
        topt::build(g_ter.grid.data(), s.k, s.n, g_ter.heights.data(), s.count * 2, s.count, s.flag != 0);
      } else {
        topt::Fields f{};
        f.chunk = f.x0 = f.z0 = 0xFFFFFFFFu;  // fields the search leaves unset when there are no chunks
        topt::threshold(g_ter.grid.data(), g_ter.shape.n, j.thr.budget, j.thr.cs, j.thr.cap, f);
        out = {f.thr, f.levels, f.tris, f.splits, f.cs, f.chunk, f.x0, f.z0};
      }
    } catch (...) { ok = false; }
    const uint32_t ms = (uint32_t)((Us() - t0) / 1000);
    std::lock_guard<std::mutex> lk(g_mu);
    g_ter.busy = 0;
    if (j.gen != g_ter.shape.gen) { if (g_ter.state == kAoTerNone) TerFree(); continue; }  // ended meanwhile
    if (j.kind == 1) {
      std::vector<uint16_t>().swap(g_ter.heights);
      g_ter.state = ok ? kAoTerReady : kAoTerBad, g_ter.buildMs = ms;
      if (!ok) { std::vector<uint32_t>().swap(g_ter.grid); Line("terbuild", "terrain copy gen %u: build failed (out of memory?)", j.gen); }
      else if (g_cfg.verbose) Line("verbose", "terrain copy gen %u: N %u built in %u ms", j.gen, g_ter.shape.n, ms);
    } else if (ok) {
      g_ter.thr = out, g_ter.thrSeq = j.thr.seq, g_ter.thrMs = ms;
    } else Line("terthr", "terrain threshold gen %u: failed", j.gen);
  }
}

// Terrain ops (with g_mu held). Returns false for a malformed or out-of-state request.
bool TerHandle(uint32_t op, uint8_t* io, uint32_t inLen, uint32_t* outLen, uint32_t cap) {
  if (op == kAoTerBegin) {
    AoTerBegin b;
    if (inLen < sizeof b || g_ter.busy) return false;
    memcpy(&b, io, sizeof b);
    uint32_t k, n;
    topt::size_for(b.count - 1, k, n);
    if (k != b.k || n != b.n || !topt::shape_ok(b.k, b.n, b.count)) return false;  // the game's sizing must match ours
    TerFree();
    g_ter.shape = b;
    g_ter.heights.assign((size_t)b.count * b.count, 0);
    g_ter.state = kAoTerLoading, g_ter.rowsPut = 0;
    return true;
  }
  if (op == kAoTerPut) {
    AoTerPut p;
    if (inLen < sizeof p) return false;
    memcpy(&p, io, sizeof p);
    const AoTerBegin& s = g_ter.shape;
    if (p.gen != s.gen || g_ter.state != kAoTerLoading || p.row0 > s.count || p.rows > s.count - p.row0) return false;
    const size_t bytes = (size_t)p.rows * s.count * 2;
    if (sizeof p + bytes > inLen) return false;
    memcpy(g_ter.heights.data() + (size_t)p.row0 * s.count, io + sizeof p, bytes);
    if (p.row0 == g_ter.rowsPut) g_ter.rowsPut += p.rows;  // rows arrive in order; Build needs all of them
    return true;
  }
  if (op == kAoTerBuild || op == kAoTerEnd) {
    uint32_t gen;
    if (inLen < 4) return false;
    memcpy(&gen, io, 4);
    if (gen != g_ter.shape.gen) return op == kAoTerEnd;  // ending an old copy is not an error
    if (op == kAoTerEnd) {
      g_ter.shape.gen = 0;  // a queued job for it is skipped; a running one frees on finish
      if (!g_ter.busy) TerFree(); else g_ter.state = kAoTerNone;
      return true;
    }
    if (g_ter.state != kAoTerLoading || g_ter.rowsPut < g_ter.shape.count) return false;
    g_ter.state = kAoTerBuilding;
    g_terJobs.push_back({1, gen, {}});
    g_terCv.notify_one();
    return true;
  }
  if (op == kAoTerThreshold) {
    AoTerThrIn t;
    if (inLen < sizeof t) return false;
    memcpy(&t, io, sizeof t);
    if (t.gen != g_ter.shape.gen || g_ter.state != kAoTerReady || t.cs < 4 || (t.cs & (t.cs - 1)) || t.cs > g_ter.shape.n - 1) return false;
    g_terJobs.push_back({2, t.gen, t});
    g_terCv.notify_one();
    return true;
  }
  if (op == kAoTerStatus) {
    AoTerStatus s{g_ter.state, g_ter.shape.gen, g_ter.buildMs, g_ter.thrSeq, g_ter.thr, g_ter.thrMs, g_ter.tilesServed,
                  (uint32_t)((g_ter.grid.size() * 4 + g_ter.heights.size() * 2) >> 20), 0};
    memcpy(io, &s, sizeof s), *outLen = sizeof s;
    return true;
  }
  if (op == kAoTerTiles) {
    AoTerTilesIn t;
    if (inLen < sizeof t) return false;
    memcpy(&t, io, sizeof t);
    const uint32_t n = g_ter.shape.n, tw = (n + kAoTileSide - 1) / kAoTileSide;
    if (t.gen != g_ter.shape.gen || g_ter.state != kAoTerReady || (uint64_t)t.count * 4 + sizeof t > inLen || (uint64_t)t.count * kAoTile > cap) return false;
    std::vector<uint32_t> keys(t.count);
    if (t.count) memcpy(keys.data(), io + sizeof t, (size_t)t.count * 4);  // copy first: the answer overwrites io
    for (uint32_t i = 0; i < t.count; i++) {
      const uint32_t tz = keys[i] >> 16, tx = keys[i] & 0xFFFF;
      if (tz >= tw || tx >= tw) return false;
      uint32_t* d = (uint32_t*)(io + (size_t)i * kAoTile);
      for (uint32_t r = 0; r < kAoTileSide; r++) {
        const uint32_t z = tz * kAoTileSide + r, x0 = tx * kAoTileSide;
        uint32_t* row = d + r * kAoTileSide;
        const uint32_t w = z < n ? std::min(kAoTileSide, n - x0) : 0;  // slots past the grid edge are zero
        if (w) memcpy(row, g_ter.grid.data() + (size_t)z * n + x0, w * 4);
        if (w < kAoTileSide) memset(row + w, 0, (kAoTileSide - w) * 4);
      }
    }
    g_ter.tilesServed += t.count;
    *outLen = t.count * kAoTile;
    return true;
  }
  return false;
}
