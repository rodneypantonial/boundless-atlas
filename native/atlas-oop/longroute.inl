// Long-route tile store and tile graph of atlas-oop.dll (docs/046 LR-2, LR-4), included by plugin.cpp inside its
// namespace (and by native/atlas/test-longroute with stand-ins for Line and Us). Handlers run with g_mu held.
//
// Store: routing tiles of 16 x 16 chunks (512 m) in the LRT1 layout (tools/lr-cut.ts header), keyed by world tile
// (tx, tz). They come from the game (Put, a tile leaving the live window, LR-2: answered with the tile's hash so the
// game drops the slot only after the host holds the same bytes) or from an offline LRS1 store (Load, LR-9's output).
// Every tile is checked byte by byte (it crosses a trust boundary) before it replaces an older copy.
// Files (G-655): every tile the game Puts is also written to <page root>lr\host-<game pid>\<tx8><tz8>.lrt before the
// ack says stored, so after a host loss the game reads the tiles of its compacted slots back itself (longroute.cpp
// AtlasLrEnterRead). One folder per game process: a host restarted for the same game never reads them (the game latches
// the host lost). World quit and Drop delete them; the folders of game processes that are gone are swept at Hello.
//
// Tile graph (LR-4, the HPA* pattern of docs/046 §3.1), built per tile when it goes in, per travel mode:
//   walk: every in-tile edge with an edge byte other than 0 into a waypoint not blocked, cost 10 x metres;
//   car:  edge byte 3 only, cost 1 x metres (EA's mode 2 walls every other edge, s3 docs/99 §2.6).
//   Factors and walls follow EA's modes 1 and 2 without the sidewalk, street, trespass and lot-hub multipliers
//   [inferred: a coarse cost; the legs are EA's own plans, so the tile graph only picks the corridor].
//   Entrances: waypoints with a reference that leaves the tile (usable in the mode), grouped by side, tile-local
//   component and 128 m segment of the side; each group's waypoint nearest its mean stands for it. Distance table:
//   one Dijkstra per entrance inside the tile. Seam edges: from an entrance's reference to the target tile's entrance
//   holding the target waypoint; cost = entrance -> the reference's waypoint + the reference + target waypoint ->
//   its entrance, all real in-tile paths, so a route's cost is never below the true shortest path.
// Route: Dijkstra from the waypoint nearest the start (in its tile) and from the one nearest the goal (the graph is
// symmetric: EA's every edge has its reverse with the same byte, s3 docs/99 §0), then A* over entrances with the
// straight-line heuristic x factor. Expansions are capped (kLrCap); the answer says so.

const uint32_t kLrCap = 2000000;           // A* expansions per query
const size_t kLrMaxTileBytes = 16u << 20;  // a tile larger than this is refused
const float kLrInf = 3.0e38f;

struct LrEnt { uint32_t wp; float x, z; };
struct LrSeam { uint16_t ent; int8_t tdx, tdz; uint16_t tlc, twp; uint32_t from; float pre; };  // a reference into a neighbour tile; pre = cost entrance -> from
struct LrMode {
  std::vector<int32_t> comp;     // per waypoint: tile-local component, -1 = no usable edge in this mode
  std::vector<int16_t> entOf;    // per waypoint: its entrance or -1
  std::vector<LrEnt> ent;
  std::vector<float> dist;       // ent x ent, kLrInf when not connected inside the tile
  std::vector<float> repDist;    // per waypoint: cost from its entrance's standing waypoint (kLrInf: none)
  std::vector<LrSeam> seams;
};
struct LrTile {
  int32_t tx = 0, tz = 0;
  uint32_t epoch = 0, hash = 0;
  std::vector<uint8_t> bytes;
  std::vector<float> x, z;
  std::vector<uint32_t> first;   // per local chunk: index of its first waypoint (257 entries)
  std::vector<uint8_t> blocked;
  std::vector<uint32_t> adj;     // per waypoint: adj[i] .. adj[i + 1] in to / eb
  std::vector<uint32_t> to;
  std::vector<uint8_t> eb;
  std::vector<uint32_t> outFrom; // references that leave the tile: from waypoint, target, edge byte
  std::vector<LrSeam> outRef;    // (ent unused here)
  std::vector<uint8_t> outEb;
  LrMode mode[kLrModes];
  size_t Bytes() const { return bytes.size() + x.size() * 8 + to.size() * 5 + adj.size() * 4 + outFrom.size() * 12; }
};

struct LrStore {
  std::unordered_map<uint64_t, LrTile> tiles;
  uint32_t state = kLrNone, loadMs = 0, loaded = 0, bad = 0, queries = 0, worstUs = 0;
  // the one tile being Put
  int32_t ptx = 0, ptz = 0;
  uint32_t pepoch = 0, ptotal = 0;
  std::vector<uint8_t> piece;
  // Load: the path waiting for the plugin's thread
  std::wstring loadPath;
  bool loadBusy = false;
  uint32_t loadGen = 0;  // bumped by every Load and every drop of the store: a load result of an older one is thrown away
  size_t bytes = 0;
  std::wstring dir;  // <page root>lr\host-<game pid>\ (empty: no usable root, every Put is refused)
  uint32_t fileErrors = 0;
};
LrStore g_lr;

uint64_t LrKey(int32_t tx, int32_t tz) { return ((uint64_t)(uint32_t)tx << 32) | (uint32_t)tz; }

uint32_t LrFnv(const uint8_t* b, size_t n) {
  uint32_t h = 0x811C9DC5u;
  for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x01000193u;
  return h;
}

// ---- tile files (G-655) ----
std::wstring LrFileName(int32_t tx, int32_t tz) { wchar_t n[24]; swprintf_s(n, L"%08x%08x.lrt", (uint32_t)tx, (uint32_t)tz); return n; }
// .tmp, then a rename. No flush: a host crash leaves the bytes to the OS cache; a power loss ends the session anyway.
// shortcut: written with g_mu held (one tile, tens to hundreds of KB, about 1 ms); a writer thread if Put times show it.
bool LrWriteFile(int32_t tx, int32_t tz, const std::vector<uint8_t>& b) {
  if (g_lr.dir.empty()) return false;
  const std::wstring path = g_lr.dir + LrFileName(tx, tz), tmp = path + L".tmp";
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  DWORD put = 0;
  const bool ok = WriteFile(f, b.data(), (DWORD)b.size(), &put, nullptr) && put == b.size();
  CloseHandle(f);
  if (ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
  DeleteFileW(tmp.c_str());
  return false;
}
uint32_t LrDeleteFiles(const std::wstring& dir) {  // every .lrt (and a .tmp left over) in dir; files removed
  uint32_t n = 0;
  WIN32_FIND_DATAW w = {};
  HANDLE h = dir.empty() ? INVALID_HANDLE_VALUE : FindFirstFileW((dir + L"*.lrt*").c_str(), &w);
  if (h == INVALID_HANDLE_VALUE) return 0;
  do n += !(w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && DeleteFileW((dir + w.cFileName).c_str()); while (FindNextFileW(h, &w));
  FindClose(h);
  return n;
}
// root: the page root (trailing backslash, already checked). Makes lr\host-<pid>\ and sweeps host-<n>\ folders
// whose game process is gone. Folders removed.
uint32_t LrSetDir(const std::wstring& root, uint32_t pid) {
  g_lr.dir.clear();
  if (root.empty()) return 0;
  const std::wstring lr = root + L"lr\\";
  CreateDirectoryW(lr.c_str(), nullptr);
  uint32_t swept = 0;
  WIN32_FIND_DATAW w = {};
  HANDLE h = FindFirstFileW((lr + L"host-*").c_str(), &w);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      wchar_t* end = nullptr;
      const unsigned long other = wcstoul(w.cFileName + 5, &end, 10);
      if (!(w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !end || *end || other == pid) continue;
      HANDLE pr = OpenProcess(SYNCHRONIZE, FALSE, other);
      const bool gone = !pr || WaitForSingleObject(pr, 0) == WAIT_OBJECT_0;
      if (pr) CloseHandle(pr);
      if (!gone) continue;  // another game still running
      const std::wstring d = lr + w.cFileName + L"\\";
      LrDeleteFiles(d);
      swept += RemoveDirectoryW(d.c_str()) != 0;
    } while (FindNextFileW(h, &w));
    FindClose(h);
  }
  wchar_t sub[32];
  swprintf_s(sub, L"host-%u\\", pid);
  const std::wstring d = lr + sub;
  CreateDirectoryW(d.c_str(), nullptr);
  if (GetFileAttributesW(d.c_str()) != INVALID_FILE_ATTRIBUTES) g_lr.dir = d;  // kept files: world quit deletes them
  return swept;
}

void LrFree() {
  LrDeleteFiles(g_lr.dir);  // world quit or Drop all: the tiles of the old world go, on disk too
  std::unordered_map<uint64_t, LrTile>().swap(g_lr.tiles);
  std::vector<uint8_t>().swap(g_lr.piece);
  g_lr.bytes = 0, g_lr.ptotal = 0, g_lr.loaded = 0, g_lr.loadGen++;
  g_lr.state = kLrNone, g_lr.loadPath.clear();
}

// Dijkstra inside one tile from waypoint s over mode m; d sized to the tile's waypoints.
void LrDijkstra(const LrTile& t, int m, uint32_t s, std::vector<float>& d) {
  const float f = m == kLrWalk ? 10.0f : 1.0f;
  d.assign(t.x.size(), kLrInf);
  typedef std::pair<float, uint32_t> Q;
  std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
  d[s] = 0, q.push({0.0f, s});
  while (!q.empty()) {
    const Q top = q.top(); q.pop();
    if (top.first > d[top.second]) continue;
    const uint32_t a = top.second;
    for (uint32_t k = t.adj[a]; k < t.adj[a + 1]; k++) {
      const uint32_t b = t.to[k];
      if (m == kLrWalk ? (t.eb[k] == 0 || t.blocked[b]) : t.eb[k] != 3) continue;
      const float c = top.first + f * hypotf(t.x[b] - t.x[a], t.z[b] - t.z[a]);
      if (c < d[b]) d[b] = c, q.push({c, b});
    }
  }
}

// Checks the LRT1 bytes and builds the tile graph. False: refused (reason in *why).
bool LrBuild(LrTile& t, const char** why) {
  const std::vector<uint8_t>& b = t.bytes;
  const size_t n = b.size(), tab = kLrHead, area = tab + 256 * 6;
  uint32_t u32;
  auto rd32 = [&](size_t o) { memcpy(&u32, &b[o], 4); return u32; };
  auto rd16 = [&](size_t o) { uint16_t v; memcpy(&v, &b[o], 2); return v; };
  if (n < area || rd32(0) != kLrTileMagic || rd16(4) != 1 || rd16(6) != kLrSide) return *why = "not an LRT1 tile", false;
  memcpy(&t.tx, &b[8], 4), memcpy(&t.tz, &b[12], 4);
  t.epoch = rd32(16);
  const uint32_t rec = rd32(20), links = rd32(24);
  if ((uint64_t)area + rec + (uint64_t)links * kLrLink != n) return *why = "size differs from the header", false;
  if (LrFnv(&b[kLrHead], n - kLrHead) != rd32(28)) return *why = "hash differs", false;
  t.hash = rd32(28);
  // waypoints: positions from chunk corner + bx / bz x 0.125 m
  t.first.assign(257, 0);
  uint32_t nwp = 0;
  for (int c = 0; c < 256; c++) {
    const uint32_t off = rd32(tab + c * 6), cnt = rd16(tab + c * 6 + 4);
    if ((uint64_t)off + 2 + 2ull * cnt > rec || rd16(area + off) != cnt || cnt > 1024) return *why = "chunk table and record area disagree", false;
    t.first[c] = nwp, nwp += cnt;
  }
  t.first[256] = nwp;
  t.x.resize(nwp), t.z.resize(nwp), t.blocked.resize(nwp), t.adj.assign(nwp + 1, 0);
  t.to.clear(), t.eb.clear(), t.outFrom.clear(), t.outRef.clear(), t.outEb.clear();
  const float x0 = t.tx * 512.0f, z0 = t.tz * 512.0f;
  for (int c = 0; c < 256; c++) {
    const uint32_t off = rd32(tab + c * 6), cnt = rd16(tab + c * 6 + 4);
    const int lx = c % kLrSide, lz = c / kLrSide;
    for (uint32_t i = 0; i < cnt; i++) {
      const uint32_t r = off + rd16(area + off + 2 + 2 * i);
      if ((uint64_t)r + 5 > rec) return *why = "record past the area", false;
      const uint8_t nn = b[area + r], fl = b[area + r + 1];
      const uint32_t len = 5 + 2u * nn + ((fl & 0x40) ? nn : 0);
      if ((uint64_t)r + len > rec) return *why = "record past the area", false;
      const uint32_t w = t.first[c] + i;
      t.x[w] = x0 + lx * 32.0f + b[area + r + 3] * 0.125f, t.z[w] = z0 + lz * 32.0f + b[area + r + 4] * 0.125f;
      t.blocked[w] = (fl & 0x80) != 0;
      t.adj[w] = (uint32_t)t.to.size();
      for (uint32_t k = 0; k < nn; k++) {
        const uint16_t ref = rd16(area + r + 5 + 2 * k);
        const uint8_t e = (fl & 0x40) ? b[area + r + 5 + 2 * nn + k] : 0;
        const int tx = lx + ((ref >> 10) & 7) - 3, tz = lz + (ref >> 13) - 3, twp = ref & 0x3FF;
        if (tx >= 0 && tz >= 0 && tx < (int)kLrSide && tz < (int)kLrSide) {
          const int tc = tz * kLrSide + tx;
          if ((uint32_t)twp >= t.first[tc + 1] - t.first[tc]) return *why = "reference to a missing waypoint", false;
          t.to.push_back(t.first[tc] + twp), t.eb.push_back(e);
        } else {
          const int8_t dx = (int8_t)(tx < 0 ? -1 : tx >= (int)kLrSide ? 1 : 0), dz = (int8_t)(tz < 0 ? -1 : tz >= (int)kLrSide ? 1 : 0);
          t.outFrom.push_back(w);
          t.outRef.push_back({0, dx, dz, (uint16_t)((tz - dz * (int)kLrSide) * kLrSide + tx - dx * (int)kLrSide), (uint16_t)twp, w, 0.0f});
          t.outEb.push_back(e);
        }
      }
    }
  }
  t.adj[nwp] = (uint32_t)t.to.size();
  // the second loop filled adj in waypoint order (chunks and records in order), so the ranges are contiguous
  for (int m = 0; m < kLrModes; m++) {
    LrMode& md = t.mode[m];
    auto ok = [&](uint8_t e, uint32_t to) { return m == kLrWalk ? e != 0 && !t.blocked[to] : e == 3; };
    md.comp.assign(nwp, -1), md.entOf.assign(nwp, -1), md.ent.clear(), md.seams.clear();
    int32_t nc = 0;
    std::vector<uint32_t> st;
    std::vector<uint8_t> out(nwp, 0);
    for (size_t k = 0; k < t.outFrom.size(); k++) out[t.outFrom[k]] |= (uint8_t)(m == kLrWalk ? t.outEb[k] != 0 : t.outEb[k] == 3);
    for (uint32_t s = 0; s < nwp; s++) {  // components over usable edges, both directions
      if (md.comp[s] >= 0) continue;
      bool any = out[s] != 0;
      for (uint32_t k = t.adj[s]; k < t.adj[s + 1] && !any; k++) any = ok(t.eb[k], t.to[k]);
      if (!any) continue;
      md.comp[s] = nc, st.assign(1, s);
      while (!st.empty()) {
        const uint32_t a = st.back(); st.pop_back();
        for (uint32_t k = t.adj[a]; k < t.adj[a + 1]; k++)
          if (ok(t.eb[k], t.to[k]) && md.comp[t.to[k]] < 0) md.comp[t.to[k]] = nc, st.push_back(t.to[k]);
      }
      nc++;
    }
    // entrances: (side, component, 128 m segment) groups of waypoints with a usable reference out of the tile
    std::map<uint64_t, std::vector<uint32_t>> groups;
    std::vector<std::pair<uint32_t, uint64_t>> member;  // out reference index -> group key
    for (size_t k = 0; k < t.outFrom.size(); k++) {
      const uint32_t w = t.outFrom[k];
      if (md.comp[w] < 0 || !(m == kLrWalk ? t.outEb[k] != 0 : t.outEb[k] == 3)) continue;
      const LrSeam& o = t.outRef[k];
      const int side = o.tdx > 0 ? 0 : o.tdx < 0 ? 1 : o.tdz > 0 ? 2 : 3;
      const float along = side < 2 ? t.z[w] - z0 : t.x[w] - x0;
      const int seg = std::min(3, std::max(0, (int)(along / 128.0f)));
      const uint64_t key = ((uint64_t)md.comp[w] << 8) | (uint64_t)(side * 4 + seg);
      auto& g = groups[key];
      if (g.empty() || g.back() != w) g.push_back(w);
      member.push_back({(uint32_t)k, key});
    }
    std::map<uint64_t, uint16_t> idx;
    for (auto& g : groups) {
      if (md.ent.size() >= 0x7FFF) break;
      float mx = 0, mz = 0;
      for (uint32_t w : g.second) mx += t.x[w], mz += t.z[w];
      mx /= g.second.size(), mz /= g.second.size();
      uint32_t best = g.second[0];
      for (uint32_t w : g.second) if (hypotf(t.x[w] - mx, t.z[w] - mz) < hypotf(t.x[best] - mx, t.z[best] - mz)) best = w;
      idx[g.first] = (uint16_t)md.ent.size();
      for (uint32_t w : g.second) md.entOf[w] = (int16_t)md.ent.size();
      md.ent.push_back({best, t.x[best], t.z[best]});
    }
    for (auto& mb : member) {
      auto it = idx.find(mb.second);
      if (it == idx.end()) continue;
      LrSeam s = t.outRef[mb.first];
      s.ent = it->second;
      md.seams.push_back(s);
    }
    const size_t ne = md.ent.size();
    md.dist.assign(ne * ne, kLrInf), md.repDist.assign(nwp, kLrInf);
    std::vector<float> d;
    for (size_t i = 0; i < ne; i++) {
      LrDijkstra(t, m, md.ent[i].wp, d);
      for (size_t j = 0; j < ne; j++) md.dist[i * ne + j] = d[md.ent[j].wp];
      for (uint32_t w = 0; w < nwp; w++) if (md.entOf[w] == (int16_t)i) md.repDist[w] = d[w];
    }
    // a seam edge is a real path: entrance -> the reference's waypoint (in the tile), the reference, the target's
    // waypoint -> its entrance (target tile, at query time); so a route's cost is never below the true shortest one
    for (LrSeam& sm : md.seams) sm.pre = md.repDist[sm.from];
  }
  return true;
}

// A built tile replaces the older copy of its key. Caller holds g_mu.
void LrPlace(LrTile&& t) {
  const uint64_t k = LrKey(t.tx, t.tz);
  auto it = g_lr.tiles.find(k);
  if (it != g_lr.tiles.end()) g_lr.bytes -= it->second.Bytes();
  g_lr.bytes += t.Bytes();
  g_lr.tiles[k] = std::move(t);
}

// One complete tile in: checked, built, placed. Caller holds g_mu.
bool LrInsert(std::vector<uint8_t>&& bytes, uint32_t* hash, const char** why) {
  LrTile t;
  t.bytes = std::move(bytes);
  if (!LrBuild(t, why)) { g_lr.bad++; return false; }
  *hash = t.hash;
  LrPlace(std::move(t));
  return true;
}

// The tiles of an LRS1 store, as bytes (each checked later by LrBuild).
bool LrSplit(const std::vector<uint8_t>& b, std::vector<std::vector<uint8_t>>& out, const char** why) {
  uint32_t m, v, cnt;
  if (b.size() < 16) return *why = "store too short", false;
  memcpy(&m, &b[0], 4), memcpy(&v, &b[4], 4), memcpy(&cnt, &b[8], 4);
  if (m != kLrStoreMagic || v != 1) return *why = "not an LRS1 store", false;
  size_t o = 16;
  for (uint32_t i = 0; i < cnt; i++) {
    uint32_t n;
    if (o + 4 > b.size()) return *why = "store truncated", false;
    memcpy(&n, &b[o], 4);
    if (n > kLrMaxTileBytes || o + 4 + n > b.size()) return *why = "store truncated", false;
    out.emplace_back(b.begin() + o + 4, b.begin() + o + 4 + n);
    o += 4 + n;
  }
  return true;
}

// Synchronous load (the self-check; the plugin's thread builds outside g_mu instead). Returns the tiles taken.
uint32_t LrLoadStore(const std::vector<uint8_t>& b, const char** why) {
  std::vector<std::vector<uint8_t>> tiles;
  if (!LrSplit(b, tiles, why)) return 0;
  uint32_t taken = 0, h;
  for (auto& t : tiles) { const char* w = nullptr; if (LrInsert(std::move(t), &h, &w)) taken++; else *why = w; }
  return taken;
}

uint32_t LrNearest(const LrTile& t, int m, float x, float z) {
  uint32_t best = UINT32_MAX;
  float bd = kLrInf;
  for (uint32_t i = 0; i < t.x.size(); i++) {
    if (t.mode[m].comp[i] < 0) continue;
    const float d = hypotf(t.x[i] - x, t.z[i] - z);
    if (d < bd) bd = d, best = i;
  }
  return best;
}

// The coarse route. Caller holds g_mu; hops sized by the caller (maxHops).
AoLrRouteOut LrRoute(const AoLrRouteIn& q, AoLrHop* hops) {
  AoLrRouteOut r{};
  if (q.mode >= kLrModes) return r.found = kLrBadMode, r;
  const int m = (int)q.mode;
  const float f = m == kLrWalk ? 10.0f : 1.0f;
  auto tileAt = [](float v) { return (int32_t)floorf(v / 512.0f); };
  auto find = [](int32_t tx, int32_t tz) -> const LrTile* { auto it = g_lr.tiles.find(LrKey(tx, tz)); return it == g_lr.tiles.end() ? nullptr : &it->second; };
  const LrTile* S = find(tileAt(q.sx), tileAt(q.sz));
  const LrTile* G = find(tileAt(q.gx), tileAt(q.gz));
  if (!S || !G) return r.found = kLrNoTile, r;
  const uint32_t s = LrNearest(*S, m, q.sx, q.sz), g = LrNearest(*G, m, q.gx, q.gz);
  if (s == UINT32_MAX || g == UINT32_MAX) return r.found = kLrNoWaypoint, r;
  std::vector<float> ds, dg;
  LrDijkstra(*S, m, s, ds);
  LrDijkstra(*G, m, g, dg);
  double bestCost = S == G && ds[g] < kLrInf ? ds[g] : 1e300;
  // A* over (tile, entrance); node id = index into nodes
  struct Node { const LrTile* t; uint16_t e; double g; int32_t parent; };
  std::vector<Node> nodes;
  std::map<std::pair<uint64_t, uint16_t>, int32_t> seen;
  typedef std::pair<double, int32_t> Q;
  std::priority_queue<Q, std::vector<Q>, std::greater<Q>> open;
  auto h = [&](const LrTile* t, uint16_t e) { const LrEnt& x = t->mode[m].ent[e]; return f * hypot(x.x - q.gx, x.z - q.gz); };
  auto push = [&](const LrTile* t, uint16_t e, double cost, int32_t parent) {
    const std::pair<uint64_t, uint16_t> key(LrKey(t->tx, t->tz), e);
    auto it = seen.find(key);
    if (it != seen.end() && nodes[it->second].g <= cost) return;
    int32_t id;
    if (it == seen.end()) id = (int32_t)nodes.size(), nodes.push_back({t, e, cost, parent}), seen[key] = id;
    else id = it->second, nodes[id].g = cost, nodes[id].parent = parent;
    open.push({cost + h(t, e), id});
  };
  for (uint16_t e = 0; e < S->mode[m].ent.size(); e++) if (ds[S->mode[m].ent[e].wp] < kLrInf) push(S, e, ds[S->mode[m].ent[e].wp], -1);
  int32_t goalNode = -1;
  while (!open.empty() && r.expanded < kLrCap) {
    const Q top = open.top(); open.pop();
    const Node n = nodes[top.second];
    if (top.first - h(n.t, n.e) > n.g + 1e-6) continue;  // stale entry
    if (top.first >= bestCost) break;
    r.expanded++;
    const LrMode& md = n.t->mode[m];
    if (n.t == G && dg[md.ent[n.e].wp] < kLrInf && n.g + dg[md.ent[n.e].wp] < bestCost) bestCost = n.g + dg[md.ent[n.e].wp], goalNode = top.second;
    const size_t ne = md.ent.size();
    for (size_t j = 0; j < ne; j++) if (j != n.e && md.dist[n.e * ne + j] < kLrInf) push(n.t, (uint16_t)j, n.g + md.dist[n.e * ne + j], top.second);
    for (const LrSeam& sm : md.seams) {
      if (sm.ent != n.e) continue;
      const LrTile* T = find(n.t->tx + sm.tdx, n.t->tz + sm.tdz);
      if (!T || sm.tlc >= 256 || sm.twp >= T->first[sm.tlc + 1] - T->first[sm.tlc]) continue;
      const uint32_t tw = T->first[sm.tlc] + sm.twp;
      const int16_t te = T->mode[m].entOf[tw];
      if (te < 0 || sm.pre >= kLrInf || T->mode[m].repDist[tw] >= kLrInf || (m == kLrWalk && T->blocked[tw])) continue;
      push(T, (uint16_t)te, n.g + sm.pre + f * hypot(n.t->x[sm.from] - T->x[tw], n.t->z[sm.from] - T->z[tw]) + T->mode[m].repDist[tw], top.second);
    }
  }
  if (bestCost >= 1e299) return r.found = r.expanded >= kLrCap ? kLrCapped : kLrNoRoute, r;
  r.cost = (float)bestCost;
  if (goalNode < 0) return r.found = kLrDirect, r;
  std::vector<int32_t> path;
  for (int32_t i = goalNode; i >= 0; i = nodes[i].parent) path.push_back(i);
  r.found = kLrPath;
  for (size_t i = path.size(); i-- > 0 && r.count < q.maxHops;) {
    const Node& n = nodes[path[i]];
    hops[r.count++] = {n.t->tx, n.t->tz, n.t->mode[m].ent[n.e].x, n.t->mode[m].ent[n.e].z};
  }
  return r;
}

AoLrStatus LrStatus() {
  AoLrStatus s{};
  s.state = g_lr.state, s.tiles = (uint32_t)g_lr.tiles.size(), s.loadMs = g_lr.loadMs, s.loaded = g_lr.loaded, s.bad = g_lr.bad;
  s.queries = g_lr.queries, s.worstQueryUs = g_lr.worstUs, s.hostMb = (uint32_t)(g_lr.bytes >> 20);
  for (auto& kv : g_lr.tiles) for (int m = 0; m < kLrModes; m++) s.entrances[m] += (uint32_t)kv.second.mode[m].ent.size();
  return s;
}

// Ops 28, 30-33 (Load, 29, needs the plugin's file thread: plugin.cpp). Caller holds g_mu.
bool LrHandle(uint32_t op, uint32_t arg, uint8_t* io, uint32_t inLen, uint32_t* outLen, uint32_t cap) {
  if (op == kAoLrPut) {
    AoLrPutIn h;
    if (inLen < sizeof h || cap < sizeof(AoLrAck)) return false;
    memcpy(&h, io, sizeof h);
    const uint32_t n = inLen - (uint32_t)sizeof h;
    AoLrAck a{0, 0, 0, 0};
    if (h.offset == 0) g_lr.ptx = h.tx, g_lr.ptz = h.tz, g_lr.pepoch = h.epoch, g_lr.ptotal = h.total, g_lr.piece.clear();
    const bool same = h.tx == g_lr.ptx && h.tz == g_lr.ptz && h.epoch == g_lr.pepoch && h.total == g_lr.ptotal && h.offset == g_lr.piece.size();
    if (!same || h.total > kLrMaxTileBytes || (uint64_t)h.offset + n > h.total) {
      g_lr.piece.clear(), g_lr.ptotal = 0, g_lr.bad++, a.reason = 1;  // out of order or too large: the game starts over
      Line("lrput", "long-route put refused: tile %d,%d piece at %u of %u (out of order or too large)", h.tx, h.tz, h.offset, h.total);
    } else {
      g_lr.piece.insert(g_lr.piece.end(), io + sizeof h, io + sizeof h + n);
      a.state = 1;
      if (g_lr.piece.size() == h.total) {
        const char* why = nullptr;
        std::vector<uint8_t> t;
        t.swap(g_lr.piece);
        g_lr.ptotal = 0;
        int32_t tx, tz;
        memcpy(&tx, t.size() >= 16 ? &t[8] : (const uint8_t*)&h.tx, 4), memcpy(&tz, t.size() >= 16 ? &t[12] : (const uint8_t*)&h.tz, 4);
        if (tx != h.tx || tz != h.tz) a.state = 0, a.reason = 2, g_lr.bad++, Line("lrput", "long-route put refused: tile header %d,%d, request %d,%d", tx, tz, h.tx, h.tz);
        else if (!LrInsert(std::move(t), &a.hash, &why)) a.state = 0, a.reason = 3, Line("lrput", "long-route put refused: tile %d,%d: %s", h.tx, h.tz, why);
        else if (!LrWriteFile(h.tx, h.tz, g_lr.tiles[LrKey(h.tx, h.tz)].bytes))  // in memory, not on disk: the slot stays live
          a.state = 0, a.reason = 4, g_lr.fileErrors++, Line("lrfile", "long-route put refused: tile %d,%d not written to %S (error %lu)", h.tx, h.tz,
                                                             g_lr.dir.empty() ? L"(no page root)" : g_lr.dir.c_str(), GetLastError());
        else a.state = 2;
        if (g_lr.state == kLrNone) g_lr.state = kLrReady;
      }
    }
    a.tiles = (uint32_t)g_lr.tiles.size();
    memcpy(io, &a, sizeof a), *outLen = sizeof a;
    return true;
  }
  if (op == kAoLrStatus) {
    if (cap < sizeof(AoLrStatus)) return false;
    const AoLrStatus s = LrStatus();
    memcpy(io, &s, sizeof s), *outLen = sizeof s;
    return true;
  }
  if (op == kAoLrRoute) {
    AoLrRouteIn q;
    if (inLen < sizeof q) return false;
    memcpy(&q, io, sizeof q);
    q.maxHops = std::min<uint32_t>(q.maxHops, (cap - (uint32_t)sizeof(AoLrRouteOut)) / (uint32_t)sizeof(AoLrHop));
    const double t0 = Us();
    std::vector<AoLrHop> hops(q.maxHops ? q.maxHops : 1);
    AoLrRouteOut r = LrRoute(q, hops.data());
    r.us = (uint32_t)(Us() - t0);
    g_lr.queries++, g_lr.worstUs = std::max(g_lr.worstUs, r.us);
    memcpy(io, &r, sizeof r);
    if (r.count) memcpy(io + sizeof r, hops.data(), r.count * sizeof(AoLrHop));
    *outLen = (uint32_t)(sizeof r + r.count * sizeof(AoLrHop));
    return true;
  }
  if (op == kAoLrGet) {
    AoLrGetIn g;
    if (inLen < sizeof g || cap <= sizeof(AoLrGetOut)) return false;
    memcpy(&g, io, sizeof g);
    AoLrGetOut o{0, 0, 0, 0};
    auto it = g_lr.tiles.find(LrKey(g.tx, g.tz));
    if (it != g_lr.tiles.end() && g.offset <= it->second.bytes.size()) {
      const LrTile& t = it->second;
      o.total = (uint32_t)t.bytes.size(), o.hash = t.hash, o.epoch = t.epoch;
      o.count = std::min<uint32_t>(o.total - g.offset, cap - (uint32_t)sizeof o);
      if (o.count) memcpy(io + sizeof o, t.bytes.data() + g.offset, o.count);
    }
    memcpy(io, &o, sizeof o), *outLen = (uint32_t)sizeof o + o.count;
    return true;
  }
  if (op == kAoLrDrop) {
    if (arg == 1) { LrFree(); return true; }
    AoLrKey k;
    if (inLen < sizeof k) return false;
    memcpy(&k, io, sizeof k);
    auto it = g_lr.tiles.find(LrKey(k.tx, k.tz));
    if (it != g_lr.tiles.end()) g_lr.bytes -= it->second.Bytes(), g_lr.tiles.erase(it);
    if (!g_lr.dir.empty()) DeleteFileW((g_lr.dir + LrFileName(k.tx, k.tz)).c_str());
    return true;
  }
  return false;
}
