// atlas-oop.dll: the Atlas region store, a 64-bit plugin of Apex Radiance's restart host ts3wrap.exe (docs/025).
// Loaded by the host from its own folder when listed in ApexRadiance.toml ([oop] plugins = ["atlas-oop.dll"]); the
// only export is ApexOopPluginInit (apex/oop_plugin.h, Apex PR #158). Service tag 'ATLS', protocol atlas_oop.h.
//
// Work here (docs/025 §2): page file read, header and CRC check, package index parse, record decode (stored or
// RefPack), the id pre-check against a live-id snapshot the game sends, and Verify of a freshly written page before
// the game destroys the lot's objects. The checks are pagecore.h, the same source atlas.asi compiles; Hello compares
// its hash. The page store never writes a file, never touches game memory and keeps nothing past the session. The far
// description store (fdstore.inl) writes only below the fd root of its FdHello (...\ts3native\atlas\fd\).
//
// Threads: the handler runs on the host's two shared workers and only queues, looks up and copies (no file I/O, no
// wait). One thread of our own reads and decodes. Cache cap 256 MB of decoded buffers, least recently used first.
//
// Log: the host has no log file (api->log goes to the debugger). Key lines (Hello, bad pages, faults) are queued here
// and drained by the game's Atlas worker (op Drain) into atlas.log; per-page work is counted, not logged. Identical
// lines (same reason) are rate-limited: the first 5, then counted as suppressed. Verbose (from Hello) adds one line per
// job.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "../atlas/pagecore.h"
#include "../atlas/atlas_oop.h"
#include "../atlas/terrainopt.h"
#include "apex/oop_plugin.h"
#include <stdio.h>
#include <stdarg.h>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <math.h>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef ATLAS_PAGECORE_HASH
#error ATLAS_PAGECORE_HASH: build with build.cmd (node ../atlas/pagecore-hash.ts)
#endif

namespace {

const size_t kCacheCap = 256u << 20;
const uint32_t kMaxLines = 64, kRepeat = 5, kMaxKeys = 64;

struct Entry {
  uint32_t state = kAoUnknown, reason = kAoOk, resources = 0, pkgCrc = 0;
  uint32_t verify = kAoVerifyNone, verifyReason = kAoOk;
  std::vector<BYTE> buf[kAoBuffers];
  std::vector<uint64_t> ids;  // sorted; empty = unknown
  uint64_t lastUse = 0;
  size_t Bytes() const { return buf[0].size() + buf[1].size() + buf[2].size(); }
};
struct Job { uint64_t lotId; uint32_t gen; bool verify; std::wstring path; AoVerifyIn want; std::vector<uint64_t> ids; };

std::mutex g_mu;
std::condition_variable g_cv;
std::deque<Job> g_jobs;
std::map<std::pair<uint64_t, uint32_t>, Entry> g_cache;
std::vector<uint64_t> g_live;  // sorted snapshot of live ids
uint64_t g_tick;
size_t g_cacheBytes;
bool g_hello;
AoHelloIn g_cfg;
std::wstring g_root, g_rootFinal;  // the page root from Hello, and its final path (empty: not resolved, every page refused)
AoDrain g_ctr;
std::deque<std::string> g_lines;
std::map<std::string, uint32_t> g_seen;  // rate limit: count per line key; cleared by Forget all (world quit), capped at kMaxKeys
const ApexOopHostApi* g_api;

// Queues a key line for the game's log (call with g_mu held). key groups identical lines for the rate limit.
void Line(const char* key, const char* fmt, ...) {
  // the keys are a closed set (hello, root, init, path, verbose, bad<reason>, fault<op>); the cap only guards a new one
  if ((g_seen.size() >= kMaxKeys && !g_seen.count(key)) || ++g_seen[key] > kRepeat) { g_ctr.suppressed++; return; }
  char s[512];
  va_list a; va_start(a, fmt); _vsnprintf_s(s, sizeof s, _TRUNCATE, fmt, a); va_end(a);
  if (g_api && g_api->log) { wchar_t w[540]; swprintf_s(w, L"[atlas:oop-host] %S\n", s); g_api->log(w); }
  if (g_lines.size() >= kMaxLines) { g_lines.pop_front(); g_ctr.dropped++; }
  g_lines.push_back(s);
}

double Us() { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return c.QuadPart * 1e6 / f.QuadPart; }

#include "terrain.inl"
#include "paint.inl"
#include "longroute.inl"

// The final path of an open handle (GetFinalPathNameByHandleW, without the "\\?\" prefix). Empty: unknown.
std::wstring FinalPath(HANDLE f) {
  wchar_t b[1024];
  const DWORD n = GetFinalPathNameByHandleW(f, b, 1024, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
  if (!n || n >= 1024) return std::wstring();
  std::wstring s(b, n);
  if (s.compare(0, 8, L"\\\\?\\UNC\\") == 0) s = L"\\" + s.substr(7);
  else if (s.compare(0, 4, L"\\\\?\\") == 0) s = s.substr(4);
  return s;
}

// Hello: the page root the game sends, and where it really is. A root that is not ...\ts3native\lw\ or does not open
// leaves g_rootFinal empty: every page is then refused.
void SetRoot(const wchar_t* r) {
  wchar_t root[kAoPath];
  memcpy(root, r, sizeof root);
  root[kAoPath - 1] = 0;  // a copy, terminated: the request is shared memory
  g_root = root, g_rootFinal.clear(), g_lr.dir.clear();
  const size_t n = g_root.size();
  if (n < 16 || root[1] != L':' || wcsstr(root, L"..") || _wcsicmp(root + n - 14, L"\\ts3native\\lw\\")) return;
  HANDLE d = CreateFileW(root, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
  if (d == INVALID_HANDLE_VALUE) return;
  g_rootFinal = FinalPath(d);
  CloseHandle(d);
  if (!g_rootFinal.empty() && g_rootFinal.back() != L'\\') g_rootFinal += L'\\';
  if (!g_rootFinal.empty()) {  // long-route tile files (docs/046 §4.9, G-655)
    const uint32_t swept = LrSetDir(g_root, g_api ? g_api->gamePid : GetCurrentProcessId());
    Line("lrdir", "long-route tile files: %S, %u stale folder(s) of ended games removed", g_lr.dir.empty() ? L"NONE (every put refused)" : g_lr.dir.c_str(), swept);
  }
}

// A page path we accept: absolute, under the Hello root (prefix), no "..", file name <lotid16>-<gen8>.page of this key.
bool PathOk(const wchar_t* p, uint64_t lotId, uint32_t gen) {
  size_t n = wcsnlen(p, kAoPath);
  if (n < 30 || n >= kAoPath || p[1] != L':' || wcsstr(p, L"..") || g_rootFinal.empty() || n <= g_root.size() || _wcsnicmp(p, g_root.c_str(), g_root.size())) return false;
  wchar_t want[48];
  swprintf_s(want, L"\\%016llx-%08lx.page", (unsigned long long)lotId, (unsigned long)gen);
  size_t w = wcslen(want);
  return n > w && !_wcsicmp(p + n - w, want);
}

// Whole file, read-only with full sharing so the game's rename or delete is never blocked. The opened file must be where
// its name says: its final path is the root's final path plus the same tail, so no junction or link below the root is
// followed. *moved: it was not (reported as a refused path).
bool ReadFileAll(const std::wstring& path, std::vector<BYTE>& out, bool* moved) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  const std::wstring fin = FinalPath(f);
  if (fin.size() <= g_rootFinal.size() || _wcsnicmp(fin.c_str(), g_rootFinal.c_str(), g_rootFinal.size()) ||
      _wcsicmp(fin.c_str() + g_rootFinal.size(), path.c_str() + g_root.size())) {
    CloseHandle(f);
    *moved = true;
    return false;
  }
  LARGE_INTEGER sz{};
  bool ok = GetFileSizeEx(f, &sz) && sz.QuadPart > 0 && sz.QuadPart < (256ll << 20);
  DWORD got = 0;
  if (ok) { out.resize((size_t)sz.QuadPart); ok = ReadFile(f, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size(); }
  CloseHandle(f);
  return ok;
}

struct Want { DWORD type, group; uint64_t inst; bool anyGroup; DbpfEntry hit; bool found; };
void FindEach(const DbpfEntry& e, void* ctx) {
  Want* w = static_cast<Want*>(ctx);
  if (!w->found && e.type == w->type && e.inst == w->inst && (w->anyGroup || e.group == w->group)) w->hit = e, w->found = true;
}

// One stored record as the game reads it: copied, or RefPack-decoded. False: not decodable.
bool Decode(const std::vector<BYTE>& pkg, const DbpfEntry& e, std::vector<BYTE>& out) {
  const BYTE* s = pkg.data() + e.off;
  if ((e.comp & 0xFFFF) == 0) { out.assign(s, s + e.fsz); return true; }
  if ((e.comp & 0xFFFF) != 0xFFFF) return false;  // zlib and the rest: not written by EA's lot writer [inferred]
  long long len = RefPack(s, e.fsz, nullptr, 0);
  if (len < 0 || len > (64ll << 20)) return false;
  out.resize((size_t)len);
  return RefPack(s, e.fsz, out.data(), out.size()) == len;
}

// Reads, checks and decodes one page (no lock held). reason = kAoOk or why not; hdrWhy = HeaderCheck's text.
uint32_t LoadPage(const Job& j, Entry& e, PageHeader& h, const char** hdrWhy, size_t* read) {
  *hdrWhy = nullptr;
  std::vector<BYTE> hb, pkg;
  bool moved = false;
  if (!ReadFileAll(j.path + L".hdr", hb, &moved)) return moved ? kAoPathRefused : kAoOpen;
  if ((*hdrWhy = HeaderCheck(reinterpret_cast<const PageHeader*>(hb.data()), hb.size(), g_cfg.linkStamp)) != nullptr) return kAoHeader;
  memcpy(&h, hb.data(), sizeof h);
  if (h.lotId != j.lotId || h.generation != j.gen) return kAoName;
  if (!ReadFileAll(j.path, pkg, &moved)) return moved ? kAoPathRefused : kAoRead;
  *read = pkg.size() + hb.size();
  if (pkg.size() != h.pkgLength || Crc32(pkg.data(), pkg.size()) != h.pkgCrc) return kAoLengthCrc;
  Want w[kAoBuffers] = { { kTypeObjects, 0, h.lotId, true }, { kTypeScript, 0, 1, true }, { kTypeTable, kTableGroup, h.lotId, false } };
  int count = 0;
  for (Want& x : w) count = DbpfWalk(pkg.data(), pkg.size(), FindEach, &x);
  if (count < 0 || !w[0].found || !w[0].hit.fsz) return kAoNoObjects;
  if (!w[1].found || !w[1].hit.fsz) return kAoNoScript;
  for (uint32_t b = 0; b < kAoBuffers; b++)
    if (w[b].found && !Decode(pkg, w[b].hit, e.buf[b])) return kAoDecode;
  e.resources = (uint32_t)count;
  e.pkgCrc = h.pkgCrc;
  return kAoOk;
}

void Evict() {  // with g_mu held: least recently used ready pages until under the cap
  while (g_cacheBytes > kCacheCap) {
    auto lru = g_cache.end();
    for (auto it = g_cache.begin(); it != g_cache.end(); ++it)
      if (it->second.state == kAoReady && it->second.Bytes() && (lru == g_cache.end() || it->second.lastUse < lru->second.lastUse)) lru = it;
    if (lru == g_cache.end()) return;
    g_cacheBytes -= lru->second.Bytes();
    for (auto& b : lru->second.buf) std::vector<BYTE>().swap(b);
    lru->second.state = kAoUnknown;  // a later Prepare reads it again
  }
}

DWORD WINAPI Worker(void*) {
  for (;;) {
    Job j;
    {
      std::unique_lock<std::mutex> lk(g_mu);
      g_cv.wait(lk, [] { return !g_jobs.empty(); });
      j = std::move(g_jobs.front());
      g_jobs.pop_front();
    }
    const double t0 = Us();
    Entry fresh;
    PageHeader h{};
    const char* hdrWhy = nullptr;
    uint32_t r = kAoMemory;
    size_t read = 0;
    try { r = LoadPage(j, fresh, h, &hdrWhy, &read); } catch (...) { r = kAoMemory; }
    if (j.verify && r == kAoOk && (h.pkgLength != j.want.pkgLength || h.pkgCrc != j.want.pkgCrc || h.objectCount != j.want.objectCount || h.censusHash != j.want.censusHash))
      r = kAoExpected;
    const uint32_t us = (uint32_t)(Us() - t0);
    std::lock_guard<std::mutex> lk(g_mu);
    Entry& e = g_cache[{j.lotId, j.gen}];
    g_cacheBytes -= e.Bytes();
    for (uint32_t b = 0; b < kAoBuffers; b++) e.buf[b] = r == kAoOk ? std::move(fresh.buf[b]) : std::vector<BYTE>();
    e.state = r == kAoOk ? kAoReady : kAoBad, e.reason = r, e.resources = fresh.resources, e.pkgCrc = fresh.pkgCrc, e.lastUse = ++g_tick;
    if (j.verify) { e.verify = r == kAoOk ? kAoVerifyGood : kAoVerifyBad, e.verifyReason = r; if (!j.ids.empty()) e.ids = std::move(j.ids); }
    g_cacheBytes += e.Bytes();
    g_ctr.jobs++, g_ctr.bytesRead += read;
    g_ctr.worstJobUs = std::max(g_ctr.worstJobUs, us);
    if (r == kAoOk && j.verify) g_ctr.verified++;
    if (r != kAoOk) {
      g_ctr.bad++;
      char key[48]; sprintf_s(key, "bad%u", r);
      Line(key, "%s bad: lot 0x%016llX gen %u: %s%s%s", j.verify ? "verify" : "prepare", (unsigned long long)j.lotId, j.gen, AoReasonText(r),
           hdrWhy ? ": " : "", hdrWhy ? hdrWhy : "");
    } else if (g_cfg.verbose) {
      Line("verbose", "%s good: lot 0x%016llX gen %u, %u resources, %zu/%zu/%zu bytes, %u us", j.verify ? "verify" : "prepare",
           (unsigned long long)j.lotId, j.gen, e.resources, e.buf[0].size(), e.buf[1].size(), e.buf[2].size(), us);
    }
    Evict();
    g_ctr.cacheMb = (uint32_t)(g_cacheBytes >> 20), g_ctr.cachePages = (uint32_t)g_cache.size();
  }
}

// Queues a read of the page (with g_mu held). False: refused path.
bool Enqueue(const AoPage& p, bool verify, const AoVerifyIn* want, const uint64_t* ids, uint32_t idCount) {
  wchar_t path[kAoPath];
  memcpy(path, p.path, sizeof path);
  path[kAoPath - 1] = 0;  // a copy, terminated: the request is shared memory
  if (!PathOk(path, p.lotId, p.gen)) {
    char key[16] = "path";
    Line(key, "refused path for lot 0x%016llX gen %u", (unsigned long long)p.lotId, p.gen);
    return false;
  }
  Entry& e = g_cache[{p.lotId, p.gen}];
  e.lastUse = ++g_tick;
  if (verify) e.verify = kAoVerifyPending;
  else if (e.state == kAoQueued || e.state == kAoReady) return true;  // already there or on its way
  e.state = kAoQueued;
  Job j{p.lotId, p.gen, verify, path, want ? *want : AoVerifyIn{}, {}};
  if (ids && idCount) { j.ids.assign(ids, ids + idCount); std::sort(j.ids.begin(), j.ids.end()); }
  g_jobs.push_back(std::move(j));
  g_cv.notify_one();
  return true;
}

// Long-route store Load (op 29, docs/046 LR-4): one thread of its own reads the LRS1 file and builds every tile's graph
// outside g_mu, then places them under it. A path we accept: under the Hello root, no "..", ending in .lrts.
std::condition_variable g_lrCv;
bool LrPathOk(const wchar_t* p) {
  const size_t n = wcsnlen(p, kAoPath);
  return n > 6 && n < kAoPath && p[1] == L':' && !wcsstr(p, L"..") && !g_rootFinal.empty() && n > g_root.size() &&
         !_wcsnicmp(p, g_root.c_str(), g_root.size()) && !_wcsicmp(p + n - 5, L".lrts");
}
DWORD WINAPI LrWorker(LPVOID) {
  for (;;) {
    std::wstring path;
    uint32_t gen;
    {
      std::unique_lock<std::mutex> lk(g_mu);
      g_lrCv.wait(lk, [] { return !g_lr.loadPath.empty(); });
      path.swap(g_lr.loadPath);
      gen = g_lr.loadGen, g_lr.loadBusy = true;
    }
    const double t0 = Us();
    std::vector<BYTE> file;
    std::vector<std::vector<uint8_t>> parts;
    bool moved = false;
    const char* why = "read failed";
    // shortcut: ReadFileAll caps a file at 256 MB (about 1,400 tiles); stream the store by tile once worlds need more
    const bool ok = ReadFileAll(path, file, &moved) && LrSplit(file, parts, &why);
    std::vector<BYTE>().swap(file);
    std::vector<LrTile> built;
    uint32_t bad = 0;
    for (auto& p : parts) {
      LrTile t;
      t.bytes = std::move(p);
      const char* w = nullptr;
      if (LrBuild(t, &w)) built.push_back(std::move(t));
      else bad++, why = w;
    }
    std::lock_guard<std::mutex> lk(g_mu);
    g_lr.loadBusy = false;
    if (gen != g_lr.loadGen) continue;  // a newer Load, a Drop all or a world quit came meanwhile: this result is stale
    for (auto& t : built) LrPlace(std::move(t));
    g_lr.loaded += (uint32_t)built.size(), g_lr.bad += bad;
    g_lr.loadMs = (uint32_t)((Us() - t0) / 1000);
    g_lr.state = ok ? kLrReady : kLrBad;
    Line("lrload", "long-route store %S: %s, %u tiles, %u refused%s%s, %u ms", path.c_str(), ok ? "loaded" : "NOT loaded", (unsigned)built.size(), bad,
         bad || !ok ? ": " : "", bad || !ok ? (moved ? "path moved below the root" : why) : "", g_lr.loadMs);
  }
}

int32_t IdHits(const Entry& e) {
  if (e.ids.empty()) return -1;
  int32_t n = 0;
  for (uint64_t id : e.ids) n += std::binary_search(g_live.begin(), g_live.end(), id);
  return n;
}

#include "fdstore.inl"  // far description store (protocol 5, docs/045 §3.8)

bool Handle(uint32_t op, uint32_t arg, uint8_t* io, uint32_t inLen, uint32_t* outLen) {
  const uint32_t cap = g_api ? g_api->payloadBytes : (256u << 10);
  *outLen = 0;
  if (op == kAoHello) {
    if (inLen < sizeof(AoHelloIn)) return false;
    memcpy(&g_cfg, io, sizeof g_cfg);
    SetRoot(g_cfg.lwRoot);
    const AoHelloOut out{kAtlasOopProto, kPageFormat, ATLAS_PAGECORE_HASH, kAtlasOopPluginVersion};
    const bool same = g_cfg.proto == kAtlasOopProto && g_cfg.pageFormat == kPageFormat && g_cfg.pageCoreHash == ATLAS_PAGECORE_HASH;
    g_hello = same;
    Line("hello", "hello: client protocol %u page format %u page core 0x%08X, plugin %u / %u / 0x%08X: %s, link stamp 0x%08X, verbose %u",
         g_cfg.proto, g_cfg.pageFormat, g_cfg.pageCoreHash, kAtlasOopProto, kPageFormat, ATLAS_PAGECORE_HASH, same ? "match" : "MISMATCH",
         g_cfg.linkStamp, g_cfg.verbose);
    if (g_rootFinal.empty()) Line("root", "hello: page root %S is not usable (not ...\\ts3native\\lw\\ or does not open): every page is refused", g_root.c_str());
    memcpy(io, &out, sizeof out);
    *outLen = sizeof out;
    return true;
  }
  if (op == kAoDrain) {
    AoDrain d = g_ctr;
    d.lines = 0;
    uint32_t at = sizeof d;
    while (!g_lines.empty() && at + g_lines.front().size() + 1 <= cap) {
      memcpy(io + at, g_lines.front().c_str(), g_lines.front().size() + 1);
      at += (uint32_t)g_lines.front().size() + 1, d.lines++;
      g_lines.pop_front();
    }
    memcpy(io, &d, sizeof d);
    *outLen = at;
    return true;
  }
  if (op >= kAoFdHello && op <= kAoFdQuit) return FdHandle(op, arg, io, inLen, outLen, cap);  // its own FdHello, not the page Hello
  if (!g_hello) return false;  // every other op needs a matching Hello first
  if (op >= kAoTerBegin && op <= kAoTerEnd) return TerHandle(op, io, inLen, outLen, cap);
  if (op >= kAoPaintPut && op <= kAoPaintForget) return PaintHandle(op, io, inLen, outLen, cap);
  if (op == kAoLrLoad) {
    if (inLen < kAoPath * sizeof(wchar_t)) return false;
    wchar_t p[kAoPath];
    memcpy(p, io, sizeof p);
    p[kAoPath - 1] = 0;  // a copy, terminated: the request is shared memory
    if (!LrPathOk(p)) { Line("lrpath", "long-route store path refused (not an .lrts under the page root): %S", p); return false; }
    g_lr.loadPath = p, g_lr.state = kLrLoading, g_lr.loadGen++;
    g_lrCv.notify_one();
    return true;
  }
  if (op >= kAoLrPut && op <= kAoLrGet) return LrHandle(op, arg, io, inLen, outLen, cap);
  if (op == kAoPrepare) {
    AoPrepareIn h;
    if (inLen < sizeof h) return false;
    memcpy(&h, io, sizeof h);
    if ((uint64_t)h.count * sizeof(AoPage) + sizeof h > inLen) return false;
    uint32_t accepted = 0;
    for (uint32_t i = 0; i < h.count; i++) {
      AoPage p;
      memcpy(&p, io + sizeof h + (size_t)i * sizeof p, sizeof p);
      accepted += Enqueue(p, false, nullptr, nullptr, 0);
    }
    memcpy(io, &accepted, 4), *outLen = 4;
    return true;
  }
  if (op == kAoVerify) {
    AoVerifyIn v;
    if (inLen < sizeof v) return false;
    memcpy(&v, io, sizeof v);
    if ((uint64_t)v.idCount * 8 + sizeof v > inLen) return false;
    std::vector<uint64_t> ids(v.idCount);
    if (v.idCount) memcpy(ids.data(), io + sizeof v, (size_t)v.idCount * 8);
    const uint32_t accepted = Enqueue(v.page, true, &v, ids.data(), v.idCount);
    memcpy(io, &accepted, 4), *outLen = 4;
    return true;
  }
  if (op == kAoLiveIds) {
    if (inLen % 8) return false;
    if (arg == 0) g_live.clear();
    const size_t at = g_live.size();
    g_live.resize(at + inLen / 8);
    if (inLen) memcpy(g_live.data() + at, io, inLen);
    std::sort(g_live.begin(), g_live.end());
    const uint32_t n = (uint32_t)g_live.size();
    memcpy(io, &n, 4), *outLen = 4;
    return true;
  }
  if (op == kAoFetch) {
    AoFetchIn f;
    if (inLen < sizeof f) return false;
    memcpy(&f, io, sizeof f);
    if (f.buffer >= kAoBuffers) return false;
    auto it = g_cache.find({f.lotId, f.gen});
    if (it == g_cache.end() || it->second.state != kAoReady) return false;
    const std::vector<BYTE>& b = it->second.buf[f.buffer];
    if (f.offset > b.size()) return false;
    const uint32_t n = std::min<uint32_t>(cap, (uint32_t)b.size() - f.offset);
    if (n) memcpy(io, b.data() + f.offset, n);
    it->second.lastUse = ++g_tick;
    *outLen = n;
    return true;
  }
  AoKey k;
  if (inLen < sizeof k) return false;
  memcpy(&k, io, sizeof k);
  if (op == kAoStatus) {
    AoStatus s{};
    auto it = g_cache.find({k.lotId, k.gen});
    if (it != g_cache.end()) {
      const Entry& e = it->second;
      s.state = e.state, s.reason = e.reason, s.resources = e.resources, s.verify = e.verify, s.verifyReason = e.verifyReason, s.pkgCrc = e.pkgCrc;
      for (uint32_t b = 0; b < kAoBuffers; b++) s.size[b] = (uint32_t)e.buf[b].size();
      s.idHits = IdHits(e);
    } else s.idHits = -1;
    memcpy(io, &s, sizeof s), *outLen = sizeof s;
    return true;
  }
  if (op == kAoRelease || op == kAoForget) {
    for (auto it = g_cache.begin(); it != g_cache.end();) {
      const bool hit = (op == kAoForget && !k.lotId) || (it->first.first == k.lotId && (it->first.second == k.gen || (op == kAoForget && !k.gen)));
      if (!hit || it->second.state == kAoQueued) { ++it; continue; }  // a queued job still owns its entry
      g_cacheBytes -= it->second.Bytes();
      if (op == kAoRelease && it->second.verify != kAoVerifyNone) {  // keep the verify answer and ids, drop the bytes
        for (auto& b : it->second.buf) std::vector<BYTE>().swap(b);
        it->second.state = kAoUnknown;
        ++it;
      } else it = g_cache.erase(it), g_ctr.erased++;
    }
    if (op == kAoForget && !k.lotId) {  // world quit: the next world gets its first lines again, and no terrain copy or paint map stays
      g_seen.clear();
      g_ter.shape.gen = 0;
      if (!g_ter.busy) TerFree(); else g_ter.state = kAoTerNone;
      PaintFree();
      LrFree();  // a Load still reading finds its generation gone and drops its result
    }
    g_ctr.cacheMb = (uint32_t)(g_cacheBytes >> 20), g_ctr.cachePages = (uint32_t)g_cache.size();
    return true;
  }
  return false;
}

bool Handler(uint32_t op, uint32_t arg, uint8_t* io, uint32_t inLen, uint32_t* outLen) {
  const double t0 = Us();
  bool ok = false;
  std::lock_guard<std::mutex> lk(g_mu);
  try { ok = Handle(op, arg, io, inLen, outLen); }
  catch (...) { ok = false; char key[16]; sprintf_s(key, "fault%u", op); Line(key, "fault in op %u (out of memory?)", op); }
  if (!ok) *outLen = 0;
  g_ctr.calls++, g_ctr.errors += !ok, g_ctr.bytesIn += inLen, g_ctr.bytesOut += *outLen;
  g_ctr.worstCallUs = std::max(g_ctr.worstCallUs, (uint32_t)(Us() - t0));
  return ok;
}

} // namespace

extern "C" __declspec(dllexport) uint32_t ApexOopPluginInit(const ApexOopHostApi* api, ApexOopPluginInfo* info) {
  if (!api || !info || api->abi >> 16 != kApexOopAbi >> 16 || api->payloadBytes < (64u << 10)) return 0;
  g_api = api;
  HANDLE t = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
  if (!t) return 0;
  CloseHandle(t);
  t = CreateThread(nullptr, 0, TerWorker, nullptr, 0, nullptr);  // terrain copy builds and threshold searches (docs/044)
  if (!t) return 0;
  CloseHandle(t);
  t = CreateThread(nullptr, 0, FdWorker, nullptr, 0, nullptr);  // far description store: every file operation (docs/045 §3.8)
  if (!t) return 0;
  CloseHandle(t);
  t = CreateThread(nullptr, 0, LrWorker, nullptr, 0, nullptr);  // long-route store loads (docs/046 LR-4)
  if (!t) return 0;
  CloseHandle(t);
  {
    std::lock_guard<std::mutex> lk(g_mu);
    Line("init", "atlas-oop plugin %u loaded: protocol %u, page format %u, page core 0x%08X, game pid %u, payload %u", kAtlasOopPluginVersion,
         kAtlasOopProto, kPageFormat, ATLAS_PAGECORE_HASH, api->gamePid, api->payloadBytes);
  }
  *info = {kAtlsTag, kAtlasOopPluginVersion, Handler};
  return kApexOopAbi;
}
