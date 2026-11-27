// x64 unit checks of the Atlas store plugin (atlas-oop.dll) without a host: the page core, then the plugin's handler
// through its real export ApexOopPluginInit with a fake host API. Usage: unit.exe <atlas-oop.dll> <work dir> [<store.lrts>]
// Built and run by run.ps1.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "../../atlas/atlas_oop.h"
#include "../apex/oop_plugin.h"
#include "testpages.h"
#include "../../atlas/terrainopt.h"
#include <stdio.h>
#include <math.h>
#include <algorithm>
#include <string>
#include <vector>

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

static const DWORD kStamp = 0x52DEC247;
static const uint32_t kPayload = 256u << 10;
static std::vector<BYTE> g_io(kPayload);
static ApexOopHandler g_h;
static void HostLog(const wchar_t*) {}

static bool Op(uint32_t op, uint32_t arg, const void* in, uint32_t inLen, std::vector<BYTE>* out = nullptr) {
  if (inLen) memcpy(g_io.data(), in, inLen);
  uint32_t n = 0;
  bool ok = g_h(op, arg, g_io.data(), inLen, &n);
  if (out) out->assign(g_io.begin(), g_io.begin() + n);
  return ok;
}
static AoPage Page(u64 lot, DWORD gen, const std::wstring& path) { AoPage p{}; p.lotId = lot, p.gen = gen; wcsncpy_s(p.path, path.c_str(), _TRUNCATE); return p; }
static bool Prepare(const AoPage& p) {
  std::vector<BYTE> in(sizeof(AoPrepareIn) + sizeof p), out;
  AoPrepareIn h{1, 0};
  memcpy(in.data(), &h, sizeof h), memcpy(in.data() + sizeof h, &p, sizeof p);
  return Op(kAoPrepare, 0, in.data(), (uint32_t)in.size(), &out) && out.size() == 4 && *(uint32_t*)out.data() == 1;
}
static AoStatus Status(u64 lot, DWORD gen, bool waitDone) {
  AoKey k{lot, gen, 0};
  AoStatus s{};
  std::vector<BYTE> out;
  for (int i = 0; i < 400; i++) {
    if (Op(kAoStatus, 0, &k, sizeof k, &out) && out.size() == sizeof s) memcpy(&s, out.data(), sizeof s);
    if (!waitDone || (s.state != kAoQueued && s.verify != kAoVerifyPending)) break;
    Sleep(5);
  }
  return s;
}
static std::vector<BYTE> FetchAll(u64 lot, DWORD gen, uint32_t buf, uint32_t size, int* calls) {
  std::vector<BYTE> all, out;
  *calls = 0;
  while (all.size() < size) {
    AoFetchIn f{lot, gen, buf, (uint32_t)all.size(), 0};
    if (!Op(kAoFetch, 0, &f, sizeof f, &out) || out.empty()) break;
    all.insert(all.end(), out.begin(), out.end());
    ++*calls;
  }
  return all;
}
static std::string Drain(AoDrain* d) {
  std::vector<BYTE> out;
  std::string lines;
  if (!Op(kAoDrain, 0, nullptr, 0, &out) || out.size() < sizeof(AoDrain)) return lines;
  memcpy(d, out.data(), sizeof *d);
  for (size_t i = sizeof(AoDrain); i < out.size(); i++) lines += out[i] ? (char)out[i] : '\n';
  return lines;
}

#include "fdunit.inl"  // far description store (protocol 5)

static void PageCore() {
  CHECK(Crc32((const BYTE*)"123456789", 9) == 0xCBF43926);
  // RefPack: the 2-byte command with 3 literals and a 6-byte overlapping copy, then the end
  const BYTE a[] = { 0x10, 0xFB, 0, 0, 9, 0x0F, 0x02, 'a', 'b', 'c', 0xFC };
  BYTE o[16] = {};
  CHECK(RefPack(a, sizeof a, nullptr, 0) == 9 && RefPack(a, sizeof a, o, sizeof o) == 9 && !memcmp(o, "abcabcabc", 9));
  CHECK(RefPack(a, sizeof a, o, 8) == -1);                     // does not fit
  CHECK(RefPack(a, sizeof a - 1, o, sizeof o) == -1);          // no end command
  const BYTE far_[] = { 0x10, 0xFB, 0, 0, 9, 0x0F, 0x05, 'a', 'b', 'c', 0xFC };  // copy from 6 back with 3 written
  CHECK(RefPack(far_, sizeof far_, o, sizeof o) == -1);
  const BYTE e3[] = { 0x10, 0xFB, 0, 0, 7, 0xE0, 'w', 'x', 'y', 'z', 0xFF, 'q', 'r', 's' };  // 4-literal block, end with 3
  CHECK(RefPack(e3, sizeof e3, o, sizeof o) == 7 && !memcmp(o, "wxyzqrs", 7));
  const BYTE big[] = { 0x10, 0xFB, 0, 0, 8, 0xFC };            // size says 8, stream gives 0
  CHECK(RefPack(big, sizeof big, o, sizeof o) == -1);
  // the test encoder, long copies through the 4-byte command, against the decoder
  TestPage t = MakeTestPage(0x1122334455667788ull, 1, kStamp, 1000, 5000);
  std::vector<BYTE> packed = TestRefPack(t.script, 400), back(t.script.size());
  CHECK(RefPack(packed.data(), packed.size(), back.data(), back.size()) == (long long)t.script.size() && back == t.script);
  CHECK(packed.size() < t.script.size() / 4);
  CHECK(!HeaderCheck(&t.h, sizeof t.h, kStamp) && HeaderCheck(&t.h, sizeof t.h, kStamp + 1));
  DWORD sz = 0;
  CHECK(Dbpf(t.pkg.data(), t.pkg.size(), kTypeObjects, t.h.lotId, &sz, nullptr) == 3 && sz == 1000);
  CHECK(Dbpf(t.pkg.data(), t.pkg.size() - 4, kTypeObjects, t.h.lotId, &sz, nullptr) == -1);
}

int wmain(int argc, wchar_t** argv) {
  if (argc < 3) return printf("usage: unit <atlas-oop.dll> <work dir> [<store.lrts> from tools/lr-cut.ts fixture]\n"), 2;
  PageCore();

  HMODULE dll = LoadLibraryW(argv[1]);
  auto init = dll ? (ApexOopPluginInitFn)GetProcAddress(dll, "ApexOopPluginInit") : nullptr;
  CHECK(init != nullptr);
  if (!init) return 1;
  ApexOopHostApi bad{0x00020000, 2, kPayload, 1234, HostLog}, api{kApexOopAbi, 2, kPayload, 1234, HostLog};
  ApexOopPluginInfo info{};
  CHECK(init(&bad, &info) == 0);                                // another ABI major: refused
  CHECK(init(&api, &info) == kApexOopAbi && info.tag == kAtlsTag && info.pluginVersion == kAtlasOopPluginVersion && info.handler);
  g_h = info.handler;

  // work tree: <work>\Documents\ts3native\lw\key\ for good pages, <work>\elsewhere\ for a refused path
  std::wstring work = argv[2];
  if (work.back() != L'\\') work += L'\\';
  std::wstring dir = work + L"ts3native\\lw\\key\\";
  CreateDirectoryW(work.c_str(), nullptr), CreateDirectoryW((work + L"ts3native").c_str(), nullptr);
  CreateDirectoryW((work + L"ts3native\\lw").c_str(), nullptr), CreateDirectoryW(dir.c_str(), nullptr);
  CreateDirectoryW((work + L"elsewhere").c_str(), nullptr);

  const u64 L1 = 0x00000000000A0001ull, L2 = 0x00000000000A0002ull, L3 = 0x00000000000A0003ull, L4 = 0x00000000000A0004ull;
  TestPage p1 = MakeTestPage(L1, 1, kStamp, 300 << 10, 200000);  // object list over one payload: two fetches
  std::wstring path1 = WriteTestPage(dir, p1);

  // before Hello: only Hello and Drain answer
  CHECK(!Prepare(Page(L1, 1, path1)));
  AoHelloIn hi{kAtlasOopProto, kPageFormat, ATLAS_PAGECORE_HASH ^ 1, kStamp, 0, 0, {}};
  wcsncpy_s(hi.lwRoot, (work + L"ts3native\\lw\\").c_str(), _TRUNCATE);
  std::vector<BYTE> out;
  CHECK(Op(kAoHello, 0, &hi, sizeof hi, &out) && out.size() == sizeof(AoHelloOut));
  CHECK(((AoHelloOut*)out.data())->pageCoreHash == ATLAS_PAGECORE_HASH);
  CHECK(!Prepare(Page(L1, 1, path1)));                          // hash mismatch: still closed
  hi.pageCoreHash = ATLAS_PAGECORE_HASH;
  AoHelloIn wrongRoot = hi;                                      // a root that is not ...\ts3native\lw\: every page refused
  wcsncpy_s(wrongRoot.lwRoot, (work + L"elsewhere\\").c_str(), _TRUNCATE);
  CHECK(Op(kAoHello, 0, &wrongRoot, sizeof wrongRoot, &out) && !Prepare(Page(L1, 1, path1)));
  CHECK(Op(kAoHello, 0, &hi, sizeof hi, &out));
  AoDrain d{};
  std::string lines = Drain(&d);
  CHECK(lines.find("page root ") != std::string::npos && lines.find("is not usable") != std::string::npos);
  CHECK(lines.find("atlas-oop plugin " + std::to_string(kAtlasOopPluginVersion) + " loaded") != std::string::npos && lines.find("MISMATCH") != std::string::npos && lines.find(": match") != std::string::npos);

  // Prepare, Status, Fetch: decoded buffers equal what was written
  CHECK(Prepare(Page(L1, 1, path1)));
  AoStatus s = Status(L1, 1, true);
  CHECK(s.state == kAoReady && s.reason == kAoOk && s.resources == 3 && s.size[0] == p1.objects.size() && s.size[1] == p1.script.size() && s.size[2] == 64);
  CHECK(s.idHits == -1 && s.verify == kAoVerifyNone && s.pkgCrc == p1.h.pkgCrc);
  int calls = 0;
  CHECK(FetchAll(L1, 1, kAoObjects, s.size[0], &calls) == p1.objects && calls == 2);
  CHECK(FetchAll(L1, 1, kAoScript, s.size[1], &calls) == p1.script && calls == 1);
  CHECK(FetchAll(L1, 1, kAoTable, s.size[2], &calls) == p1.table);
  AoFetchIn f{L1, 1, 3, 0, 0};
  CHECK(!Op(kAoFetch, 0, &f, sizeof f));                        // no such buffer
  f.buffer = 0, f.offset = s.size[0] + 1;
  CHECK(!Op(kAoFetch, 0, &f, sizeof f));                        // past the end

  // bad pages: each has its reason, the lot is never "ready"
  TestPage p2 = MakeTestPage(L2, 1, kStamp, 4000, 3000);
  std::wstring path2 = WriteTestPage(dir, p2);
  { FILE* x = _wfopen(path2.c_str(), L"r+b"); fseek(x, 200, SEEK_SET); fputc(0x5A, x); fclose(x); }  // a byte flipped after the header was sealed
  CHECK(Prepare(Page(L2, 1, path2)));
  s = Status(L2, 1, true);
  CHECK(s.state == kAoBad && s.reason == kAoLengthCrc);
  TestPage p3 = MakeTestPage(L3, 1, kStamp + 1, 4000, 3000);    // written by another game build
  std::wstring path3 = WriteTestPage(dir, p3);
  CHECK(Prepare(Page(L3, 1, path3)));
  CHECK(Status(L3, 1, true).reason == kAoHeader);
  CHECK(Prepare(Page(L4, 1, TestPagePath(dir, L4, 1))));        // no files
  CHECK(Status(L4, 1, true).reason == kAoOpen);
  CHECK(!Prepare(Page(L1, 1, TestPagePath(work + L"elsewhere\\", L1, 1))));  // outside ...\ts3native\lw\: refused
  CHECK(!Prepare(Page(L1, 2, path1)));                          // the name is of another generation: refused
  CHECK(!Prepare(Page(L1, 1, dir + L"..\\key\\" + path1.substr(dir.size()))));  // ".." refused
  // a junction below the root that leads outside: the name passes, the final path does not
  const std::wstring outside = work + L"elsewhere\\", jdir = work + L"ts3native\\lw\\jkey";
  TestPage p5 = MakeTestPage(0xA0005, 1, kStamp, 4000, 3000);
  WriteTestPage(outside, p5);
  _wsystem((L"cmd /c rmdir \"" + jdir + L"\" 2>nul & mklink /J \"" + jdir + L"\" \"" + outside + L"\" >nul").c_str());
  CHECK(GetFileAttributesW(jdir.c_str()) != INVALID_FILE_ATTRIBUTES && (GetFileAttributesW(jdir.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT));
  CHECK(Prepare(Page(0xA0005, 1, TestPagePath(jdir + L"\\", 0xA0005, 1))));
  CHECK(Status(0xA0005, 1, true).reason == kAoPathRefused);

  // Verify: the game's view against the host's re-read; ids kept for the id pre-check
  std::vector<BYTE> vin(sizeof(AoVerifyIn) + 3 * 8);
  AoVerifyIn v{};
  v.page = Page(L1, 1, path1), v.pkgLength = p1.h.pkgLength, v.pkgCrc = p1.h.pkgCrc, v.objectCount = 12, v.censusHash = 0xC0FFEE, v.idCount = 3;
  const u64 ids[3] = { 0x900000001ull, 0x900000002ull, 0x900000003ull };
  memcpy(vin.data(), &v, sizeof v), memcpy(vin.data() + sizeof v, ids, sizeof ids);
  CHECK(Op(kAoVerify, 0, vin.data(), (uint32_t)vin.size(), &out) && *(uint32_t*)out.data() == 1);
  s = Status(L1, 1, true);
  CHECK(s.verify == kAoVerifyGood && s.idHits == 0);
  const u64 live[2] = { 0x900000003ull, 0x900000001ull };
  CHECK(Op(kAoLiveIds, 0, live, sizeof live, &out) && *(uint32_t*)out.data() == 2);
  CHECK(Status(L1, 1, false).idHits == 2);
  const u64 more[1] = { 0x900000002ull };
  CHECK(Op(kAoLiveIds, 1, more, sizeof more, &out) && *(uint32_t*)out.data() == 3 && Status(L1, 1, false).idHits == 3);
  v.censusHash ^= 1;                                             // the game wrote another census than the page holds
  memcpy(vin.data(), &v, sizeof v);
  CHECK(Op(kAoVerify, 0, vin.data(), (uint32_t)vin.size(), &out));
  s = Status(L1, 1, true);
  CHECK(s.verify == kAoVerifyBad && s.verifyReason == kAoExpected);
  v = AoVerifyIn{};
  v.page = Page(L2, 1, path2), v.pkgLength = p2.h.pkgLength, v.pkgCrc = p2.h.pkgCrc, v.objectCount = 12, v.censusHash = 0xC0FFEE;
  CHECK(Op(kAoVerify, 0, &v, sizeof v));
  s = Status(L2, 1, true);
  CHECK(s.verify == kAoVerifyBad && s.verifyReason == kAoLengthCrc);

  // Release keeps the verify answer, drops the bytes; Forget drops everything of the lot
  AoKey k{L1, 1, 0};
  CHECK(Op(kAoRelease, 0, &k, sizeof k));
  s = Status(L1, 1, false);
  CHECK(s.state == kAoUnknown && s.size[0] == 0 && s.verify == kAoVerifyBad);
  k.gen = 0;
  CHECK(Op(kAoForget, 0, &k, sizeof k) && Status(L1, 1, false).verify == kAoVerifyNone);

  // rate limit: the same bad reason over and over is 5 lines, the rest counted
  for (int i = 0; i < 8; i++) { CHECK(Prepare(Page(L2, 1, path2))); Status(L2, 1, true); k = {L2, 0, 0}; Op(kAoForget, 0, &k, sizeof k); }
  lines = Drain(&d);
  size_t crcLines = 0;
  for (size_t at = 0; (at = lines.find("length or crc", at)) != std::string::npos; at++) crcLines++;
  CHECK(crcLines == 5);  // prepare and verify of L2 above, 3 of the 8 here; 5 counted
  CHECK(d.suppressed == 5 && d.bad == 14 && d.errors == 4 && d.calls > 30 && d.worstCallUs < 100000);
  // world quit: Forget with lot 0 erases every entry, counted
  const uint32_t erasedBefore = d.erased;
  k = {0, 0, 0};
  CHECK(Op(kAoForget, 0, &k, sizeof k));
  Drain(&d);
  CHECK(d.cachePages == 0 && d.erased >= erasedBefore + 3);
  // ... and resets the rate limit: the next world logs its first bad page again
  CHECK(Prepare(Page(L2, 1, path2)));
  Status(L2, 1, true);
  lines = Drain(&d);
  CHECK(lines.find("length or crc") != std::string::npos && d.suppressed == 5);
  k = {0, 0, 0};
  CHECK(Op(kAoForget, 0, &k, sizeof k));
  printf("plugin counters: calls %u, errors %u, jobs %u, bad %u, verified %u, read %llu bytes, worst call %u us, worst job %u us, suppressed %u, erased %u\n",
         d.calls, d.errors, d.jobs, d.bad, d.verified, (unsigned long long)d.bytesRead, d.worstCallUs, d.worstJobUs, d.suppressed, d.erased);
  // terrain copy store (docs/044 TP-2): rows in, build on the host thread, tiles and threshold equal to terrainopt.h
  {
    const uint32_t count = 300, gen = 7;  // N 513: two chunks of 256 per side, partial edge tiles
    uint32_t tk, tn;
    topt::size_for(count - 1, tk, tn);
    std::vector<uint16_t> hm((size_t)count * count);
    uint32_t seed = 1126;
    for (auto& hv : hm) { seed = seed * 1103515245u + 12345u; hv = (uint16_t)(20000 + ((seed >> 16) % 3000)); }
    std::vector<uint32_t> ref((size_t)tn * tn);
    topt::build(ref.data(), tk, tn, hm.data(), count * 2, count, true);
    AoTerTilesIn early{gen, 1};
    CHECK(!Op(kAoTerTiles, 0, &early, sizeof early));  // nothing begun
    AoTerBegin b{gen, tk, tn, count, 1, 0};
    AoTerBegin badShape = b; badShape.n = tn + 2;
    CHECK(!Op(kAoTerBegin, 0, &badShape, sizeof badShape));  // sizing must match
    CHECK(Op(kAoTerBegin, 0, &b, sizeof b));
    CHECK(!Op(kAoTerBuild, 0, &gen, 4));  // rows missing
    const uint32_t per = (kPayload - (uint32_t)sizeof(AoTerPut)) / (count * 2);
    for (uint32_t r = 0; r < count; r += per) {
      const uint32_t rows = std::min(per, count - r);
      std::vector<BYTE> in(sizeof(AoTerPut) + (size_t)rows * count * 2);
      AoTerPut p{gen, r, rows, 0};
      memcpy(in.data(), &p, sizeof p);
      memcpy(in.data() + sizeof p, hm.data() + (size_t)r * count, (size_t)rows * count * 2);
      CHECK(Op(kAoTerPut, 0, in.data(), (uint32_t)in.size()));
    }
    CHECK(Op(kAoTerBuild, 0, &gen, 4));
    AoTerStatus ts{};
    std::vector<BYTE> tout;
    for (int i = 0; i < 400 && ts.state != kAoTerReady; i++) { Op(kAoTerStatus, 0, nullptr, 0, &tout); memcpy(&ts, tout.data(), sizeof ts); if (ts.state != kAoTerReady) Sleep(5); }
    CHECK(ts.state == kAoTerReady && ts.gen == gen);
    // every tile equals the reference grid, zeros past the edge
    const uint32_t tw = (tn + kAoTileSide - 1) / kAoTileSide;
    uint32_t badTiles = 0;
    for (uint32_t tz = 0; tz < tw; tz++)
      for (uint32_t tx0 = 0; tx0 < tw; tx0 += 16) {
        const uint32_t cnt = std::min(16u, tw - tx0);
        std::vector<BYTE> in(sizeof(AoTerTilesIn) + cnt * 4);
        AoTerTilesIn ti{gen, cnt};
        memcpy(in.data(), &ti, sizeof ti);
        for (uint32_t i = 0; i < cnt; i++) { uint32_t key = tz << 16 | (tx0 + i); memcpy(in.data() + sizeof ti + i * 4, &key, 4); }
        if (!Op(kAoTerTiles, 0, in.data(), (uint32_t)in.size(), &tout) || tout.size() != cnt * kAoTile) { badTiles += cnt; continue; }
        for (uint32_t i = 0; i < cnt; i++)
          for (uint32_t r = 0; r < kAoTileSide; r++)
            for (uint32_t c = 0; c < kAoTileSide; c++) {
              const uint32_t z = tz * kAoTileSide + r, x = (tx0 + i) * kAoTileSide + c;
              const uint32_t want = z < tn && x < tn ? ref[(size_t)z * tn + x] : 0, got = ((uint32_t*)tout.data())[i * kAoTileSide * kAoTileSide + r * kAoTileSide + c];
              if (want != got) { badTiles++; r = c = kAoTileSide; }
            }
      }
    CHECK(badTiles == 0);
    AoTerTilesIn wrong{gen + 1, 0};
    CHECK(!Op(kAoTerTiles, 0, &wrong, sizeof wrong));  // stale generation
    // threshold: same answer and fields as terrainopt.h on the same grid
    topt::Fields tf{};
    tf.chunk = tf.x0 = tf.z0 = 0xFFFFFFFFu;
    topt::threshold(ref.data(), tn, 3000, 256, 15000, tf);
    AoTerThrIn th{gen, 1, 3000, 256, 15000, 0};
    CHECK(Op(kAoTerThreshold, 0, &th, sizeof th));
    for (int i = 0; i < 400 && ts.thrSeq != 1; i++) { Op(kAoTerStatus, 0, nullptr, 0, &tout); memcpy(&ts, tout.data(), sizeof ts); if (ts.thrSeq != 1) Sleep(5); }
    CHECK(ts.thrSeq == 1 && ts.thr.thr == tf.thr && ts.thr.levels == tf.levels && ts.thr.tris == tf.tris && ts.thr.splits == tf.splits && ts.thr.chunk == tf.chunk && ts.thr.x0 == tf.x0 && ts.thr.z0 == tf.z0);
    AoTerThrIn badCs{gen, 2, 3000, 100, 15000, 0};
    CHECK(!Op(kAoTerThreshold, 0, &badCs, sizeof badCs));  // chunk size must be a power of two
    // End frees; world quit (Forget all) frees too
    CHECK(Op(kAoTerEnd, 0, &gen, 4));
    Op(kAoTerStatus, 0, nullptr, 0, &tout); memcpy(&ts, tout.data(), sizeof ts);
    CHECK(ts.state == kAoTerNone && ts.hostMb == 0);
    CHECK(Op(kAoTerBegin, 0, &b, sizeof b));
    k = {0, 0, 0};
    CHECK(Op(kAoForget, 0, &k, sizeof k));
    Op(kAoTerStatus, 0, nullptr, 0, &tout); memcpy(&ts, tout.data(), sizeof ts);
    CHECK(ts.state == kAoTerNone && ts.hostMb == 0);
    printf("terrain store: N %u built in %u ms, threshold %u in %u ms, %u tiles served\n", tn, ts.buildMs, tf.thr, ts.thrMs, ts.tilesServed);
  }
  // paint block store (docs/044 TP-6): Put, Get the exact bytes, stale generation and missing keys refused, Forget frees
  {
    const uint32_t per = (kPayload - (uint32_t)sizeof(AoPaintIn)) / kAoPaintRec, total = 3000;
    auto block = [](uint32_t key, uint32_t gen, BYTE* b) { for (int i = 0; i < 256; i++) b[i] = (BYTE)(key * 31 + i * 7 + gen); };
    auto put = [&](uint32_t gen, uint32_t from, uint32_t n) {
      std::vector<BYTE> in(sizeof(AoPaintIn) + (size_t)n * kAoPaintRec), ans;
      AoPaintIn h{gen, n};
      memcpy(in.data(), &h, sizeof h);
      for (uint32_t i = 0; i < n; i++) {
        const uint32_t key = ((from + i) % 3) << 24 | (from + i);
        memcpy(&in[sizeof h + (size_t)i * kAoPaintRec], &key, 4);
        block(key, gen, &in[sizeof h + (size_t)i * kAoPaintRec + 4]);
      }
      return Op(kAoPaintPut, 0, in.data(), (uint32_t)in.size(), &ans) && ans.size() == 4 ? *(uint32_t*)ans.data() : 0u;
    };
    auto get = [&](uint32_t gen, const std::vector<uint32_t>& keys, std::vector<BYTE>* got) {
      std::vector<BYTE> in(sizeof(AoPaintIn) + keys.size() * 4);
      AoPaintIn h{gen, (uint32_t)keys.size()};
      memcpy(in.data(), &h, sizeof h), memcpy(in.data() + sizeof h, keys.data(), keys.size() * 4);
      return Op(kAoPaintGet, 0, in.data(), (uint32_t)in.size(), got);
    };
    uint32_t held = 0;
    for (uint32_t at = 0; at < total; at += per) held = put(11, at, std::min(per, total - at));
    CHECK(held == total);
    CHECK(put(11, 5, 1) == total);  // the same key again replaces, no growth
    std::vector<uint32_t> keys;
    for (uint32_t i = 0; i < total; i += 3) keys.push_back((i % 3) << 24 | i);
    std::vector<BYTE> pout;
    CHECK(get(11, keys, &pout) && pout.size() == keys.size() * 256);
    bool same = true;
    BYTE b[256];
    for (size_t i = 0; i < keys.size(); i++) { block(keys[i], 11, b); same &= !memcmp(b, &pout[i * 256], 256); }
    CHECK(same);
    std::vector<uint32_t> big(1025, keys[0]);
    CHECK(!get(11, big, &pout));                    // answer larger than the payload
    CHECK(!get(12, keys, &pout));                   // stale generation
    CHECK(!get(11, {0xFF000001u}, &pout));          // a key never put
    CHECK(put(12, 0, 10) == 10 && !get(11, keys, &pout));  // a new generation drops the old map
    AoPaintIn fg{12, 0};
    CHECK(Op(kAoPaintForget, 0, &fg, sizeof fg) && !get(12, {0}, &pout));
    CHECK(put(13, 0, 10) == 10);
    k = {0, 0, 0};
    CHECK(Op(kAoForget, 0, &k, sizeof k) && !get(13, {0}, &pout));  // world quit frees it too
    AoPaintIn zero{0, 0};
    CHECK(!Op(kAoPaintPut, 0, &zero, sizeof zero));  // generation 0 is never valid
  }
  FarDescStore(work);  // its own FdHello; after the page counters above (its refused ops count as errors)
  // long-route tile store (docs/046 LR-2, LR-4): Load of the lr-cut fixture under the root, Route, Put in pieces
  // answered with the tile's hash, a path outside the root refused, world quit drops every tile
  if (argc > 3) {
    const std::wstring store = work + L"ts3native\\lw\\fixture.lrts";
    CHECK(CopyFileW(argv[3], store.c_str(), FALSE));
    std::vector<BYTE> st;
    { FILE* sf = _wfopen(argv[3], L"rb"); BYTE b[65536]; size_t n; while (sf && (n = fread(b, 1, sizeof b, sf)) > 0) st.insert(st.end(), b, b + n); if (sf) fclose(sf); }
    wchar_t path[kAoPath] = {};
    wcsncpy_s(path, (work + L"elsewhere\\fixture.lrts").c_str(), _TRUNCATE);
    CHECK(!Op(kAoLrLoad, 0, path, sizeof path));                // outside the page root
    wcsncpy_s(path, store.c_str(), _TRUNCATE);
    CHECK(Op(kAoLrLoad, 0, path, sizeof path));
    AoLrStatus ls{};
    std::vector<BYTE> lo;
    for (int i = 0; i < 500 && ls.state != kLrReady && ls.state != kLrBad; i++) { Sleep(10); Op(kAoLrStatus, 0, nullptr, 0, &lo); memcpy(&ls, lo.data(), sizeof ls); }
    CHECK(ls.state == kLrReady && ls.tiles == 16 && ls.bad == 0);
    const AoLrRouteIn q{kLrWalk, 32, 10 * 512 + 16, 20 * 512 + 16, 13 * 512 + 500, 23 * 512 + 500};
    CHECK(Op(kAoLrRoute, 0, &q, sizeof q, &lo) && lo.size() >= sizeof(AoLrRouteOut));
    AoLrRouteOut ro{};
    memcpy(&ro, lo.data(), sizeof ro);
    CHECK(ro.found == kLrPath && fabsf(ro.cost - 40320.0f) < 1.0f && lo.size() == sizeof ro + ro.count * sizeof(AoLrHop));
    // Put the first tile again in pieces of 4 KB: the last piece answers the tile's own hash
    uint32_t n0, h0;
    int32_t tx, tz;
    memcpy(&n0, &st[16], 4), memcpy(&h0, &st[20 + 28], 4), memcpy(&tx, &st[20 + 8], 4), memcpy(&tz, &st[20 + 12], 4);
    AoLrAck ack{};
    for (uint32_t off = 0; off < n0; off += 4096) {
      const uint32_t part = std::min<uint32_t>(4096, n0 - off);
      std::vector<BYTE> in(sizeof(AoLrPutIn) + part);
      const AoLrPutIn h{tx, tz, 1, n0, off, 0};
      memcpy(in.data(), &h, sizeof h), memcpy(in.data() + sizeof h, &st[20 + off], part);
      CHECK(Op(kAoLrPut, 0, in.data(), (uint32_t)in.size(), &lo) && lo.size() == sizeof ack);
      memcpy(&ack, lo.data(), sizeof ack);
    }
    CHECK(ack.state == 2 && ack.hash == h0 && ack.tiles == 16);
    // G-655: a stored Put is a file of the game's folder too (fake API game pid 1234); world quit deletes it
    wchar_t lrt[24];
    swprintf_s(lrt, L"%08x%08x.lrt", (uint32_t)tx, (uint32_t)tz);
    const std::wstring tileFile = work + L"ts3native\\lw\\lr\\host-1234\\" + lrt;
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    CHECK(GetFileAttributesExW(tileFile.c_str(), GetFileExInfoStandard, &fa) && fa.nFileSizeLow == n0);
    const AoKey all{0, 0, 0};
    CHECK(Op(kAoForget, 0, &all, sizeof all));
    CHECK(GetFileAttributesW(tileFile.c_str()) == INVALID_FILE_ATTRIBUTES);
    Op(kAoLrStatus, 0, nullptr, 0, &lo); memcpy(&ls, lo.data(), sizeof ls);
    CHECK(ls.tiles == 0 && ls.hostMb == 0 && ls.state == kLrNone);
    printf("long-route store: 16 tiles, route %u hops in %u us\n", ro.count, ro.us);
  }
  printf(g_fail ? "atlas-oop unit: FAIL (%d of %d checks)\n" : "atlas-oop unit: PASS (%d checks)\n", g_fail ? g_fail : g_checks, g_checks);
  return g_fail ? 1 : 0;
}
