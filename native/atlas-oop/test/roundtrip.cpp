// x86 round trip: atlas.asi's store client (oop.cpp, built with ATLAS_OOP_TEST) against the real 64-bit host of Apex
// PR #158 (oop_host.cpp in its test host) with atlas-oop.dll loaded as a plugin, through Apex's own game-side client
// (features/oop_client.cpp in a test ApexRadiance.asi). No game. One mode per run (run.ps1 runs them all):
//   full         gate passes; verify good / bad / unknown through the channel; Prepare + Fetch of real pages
//                compared byte for byte; then the host is killed: host lost, paging stops, page-copy saves refused
//   off          [PagedLots] Oop=0: nothing starts, every call answers "no change"
//   noapex D1, noplugin D3 (a listed plugin that is not there), badhash D4, nots3native D5, noscript D6
//   late         the world load waits for a verdict that does not come (no script report): forced stand-down at D6,
//                the worker's own later verdict is dropped, no patches
//   worldup      the gate passes but the script half reported a world quit first (not the first world): stand-down at
//                D8, no patches. Every mode runs with both D8 record globals non-zero, as the routing world is in the
//                game from app init (docs/039 §1.2): they must not decide D8
// Patches (atlas.cpp's AtlasPatchesApply) must run exactly once in full, only from the world-load call, never in any
// other mode; every stand-down refuses them (AtlasPatchesRefuse).
// Usage: roundtrip.exe <mode> <oop_host.exe> <work dir>
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "../../atlas/atlas_oop.h"
#include "../apex/oop_plugin.h"
#include "testpages.h"
#include <stdio.h>
#include <string>
#include <vector>

void AtlasOopBoot(const wchar_t* dir, DWORD linkStamp);
void AtlasOopTestScriptWait(DWORD ms);
void AtlasOopScriptGate(int code);
int AtlasOopState();
void AtlasOopVerifySubmit(u64 lot, DWORD gen, const wchar_t* page, const PageHeader* h);
int AtlasOopPageGate(u64 lot, DWORD gen);
bool AtlasOopPagingStopped(bool out);
void AtlasOopWorldQuit();
void AtlasOopLotDropped(u64 lot);
void AtlasOopLotLive(u64 lot);
// oop.cpp's world quit also tells the pagers (terrainpager.cpp, paintpager.cpp, heightpager.cpp); not linked here
void AtlasTilePagerWorldQuit() {}
void AtlasPaintPagerWorldQuit() {}
void AtlasHeightPagerWorldQuit() {}
void AtlasOopTestGuards(const volatile DWORD* routingWorld, const volatile DWORD* worldManager);
int AtlasOopSaveOk(int needsPageCopies);
int AtlasOopStatus();
const char* AtlasOopNotice();
int AtlasOopWaitVerdict(DWORD ms);

static volatile LONG g_patches, g_refused;
void AtlasPatchesApply() { InterlockedIncrement(&g_patches); }  // atlas.cpp's in the game: counted here
void AtlasPatchesRefuse(const char*) { InterlockedIncrement(&g_refused); }
static std::wstring g_root;
const wchar_t* AtlasPageRoot() { return g_root.c_str(); }  // pagedlots.cpp's in the game
static volatile DWORD g_routingWorld, g_worldManager;      // the D8 guards in the game: 0x011D9128, 0x011ECBC4

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)
static const DWORD kStamp = 0x52DEC247;

typedef uint32_t(__cdecl* ServiceFn)(uint32_t, ApexOopServiceInfo*);
typedef uint32_t(__cdecl* CallFn)(uint32_t, uint32_t, uint32_t, const void*, uint32_t, void*, uint32_t, uint32_t*, uint32_t);

static std::string ReadLog(const std::wstring& path) {
  std::string s;
  FILE* f = _wfopen(path.c_str(), L"rb");
  if (!f) return s;
  char b[4096]; size_t n;
  while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
  fclose(f);
  return s;
}
static bool Has(const std::string& log, const char* what) {
  if (log.find(what) != std::string::npos) return true;
  printf("  log has no \"%s\"\n", what);
  return false;
}
static int WaitState(int notThis, DWORD ms) {
  for (DWORD w = 0; (AtlasOopState() & 0xFF) == notThis && w < ms; w += 20) Sleep(20);
  return AtlasOopState();
}
static int WaitGate(u64 lot, DWORD gen) {
  int r = 3;
  for (int i = 0; i < 300 && (r = AtlasOopPageGate(lot, gen)) == 3; i++) Sleep(20);
  return r;
}

int wmain(int argc, wchar_t** argv) {
  if (argc < 4) return printf("usage: roundtrip <mode> <oop_host.exe> <work dir>\n"), 2;
  const std::wstring mode = argv[1], hostExe = argv[2];
  std::wstring work = argv[3];
  if (work.back() != L'\\') work += L'\\';
  CreateDirectoryW(work.c_str(), nullptr);
  wchar_t exeDir[MAX_PATH];
  DWORD n = GetModuleFileNameW(nullptr, exeDir, MAX_PATH);
  while (n && exeDir[n - 1] != L'\\') n--;
  exeDir[n] = 0;

  const std::wstring ini = work + L"atlas.ini", logPath = work + L"atlas.log";
  DeleteFileW(logPath.c_str());
  WritePrivateProfileStringW(L"PagedLots", L"Oop", mode == L"off" ? L"0" : L"1", ini.c_str());
  WritePrivateProfileStringW(L"PagedLots", L"OopVerbose", mode == L"full" ? L"1" : L"0", ini.c_str());

  // the page root exists before Hello (pagedlots.cpp creates it in the game)
  std::wstring dir = work + L"ts3native\\";
  CreateDirectoryW(dir.c_str(), nullptr), CreateDirectoryW((dir += L"lw\\").c_str(), nullptr);
  g_root = dir;
  CreateDirectoryW((dir += L"key\\").c_str(), nullptr);
  g_routingWorld = 0x0BADF00D, g_worldManager = 0x12345678;  // fake memory: set before any world, as in the game
  AtlasOopTestGuards(&g_routingWorld, &g_worldManager);

  if (mode != L"nots3native") CHECK(LoadLibraryW((std::wstring(exeDir) + L"ts3native.asi").c_str()) != nullptr);
  HMODULE apex = nullptr;
  if (mode != L"noapex") {
    apex = LoadLibraryW((std::wstring(exeDir) + L"ApexRadiance.asi").c_str());
    CHECK(apex != nullptr);
    auto start = apex ? (bool(__cdecl*)(const wchar_t*, const char*))GetProcAddress(apex, "ApexTest_Start") : nullptr;
    const char* plugin = mode == L"noplugin" ? "atlas-oop-missing.dll" : mode == L"badhash" ? "atlas-oop-badhash.dll" : "atlas-oop.dll";
    CHECK(start && start(hostExe.c_str(), plugin));
  }
  AtlasOopTestScriptWait(mode == L"noscript" ? 1000 : mode == L"late" ? 4000 : 15000);
  if (mode != L"noscript" && mode != L"late") AtlasOopScriptGate(0);
  AtlasOopBoot(work.c_str(), kStamp);

  if (mode == L"late") {
    const int st = AtlasOopWaitVerdict(1500);
    CHECK((st & 0xFF) == 3 && st >> 8 == 6);
    Sleep(4000);  // the worker's D6 wait ends now: its stand-down is dropped, the first verdict stays
    const std::string log = ReadLog(logPath);
    CHECK(Has(log, "[Atlas] stood down: D6: the dependency gate did not decide before the first world load (at D6"));
    CHECK(log.find("stood down") == log.rfind("stood down") && g_patches == 0 && g_refused == 1 && AtlasOopState() == (3 | 6 << 8));
  } else if (mode == L"worldup") {
    AtlasOopWorldQuit();
    const int st = AtlasOopWaitVerdict(30000);
    CHECK((st & 0xFF) == 3 && st >> 8 == 8 && g_patches == 0 && g_refused == 1);
    Sleep(200);
    const std::string log = ReadLog(logPath);
    CHECK(Has(log, "verdict: D1-D7 pass, service 16") && Has(log, "[Atlas] stood down: D8: a world was loaded before this one (world load start 1, world quits 1; routing world 0x0BADF00D, world manager 0x12345678)"));
    CHECK(AtlasOopPageGate(1, 1) == 5 && AtlasOopPagingStopped(true) && AtlasOopPagingStopped(false));
  } else

  if (mode == L"off") {
    CHECK(AtlasOopState() == 0 && g_patches == 0 && AtlasOopWaitVerdict(100) == 0 && AtlasOopPageGate(1, 1) == 0 && !AtlasOopPagingStopped(true) && !AtlasOopPagingStopped(false) && AtlasOopSaveOk(1) == 0);
    CHECK(Has(ReadLog(logPath), "atlas:oop start: client 3, Oop=0 OopVerbose=0"));
  } else if (mode != L"full") {
    const int want = mode == L"noapex" ? 1 : mode == L"noplugin" ? 3 : mode == L"badhash" ? 4 : mode == L"nots3native" ? 5 : 6;
    const int st = WaitState(1, 30000);
    CHECK((st & 0xFF) == 3 && st >> 8 == want);
    char line[48]; sprintf_s(line, "[Atlas] stood down: D%d: ", want);
    const std::string log = ReadLog(logPath);
    CHECK(Has(log, line) && Has(log, "Oop=1 OopVerbose=0"));
    CHECK(AtlasOopPageGate(1, 1) == 5 && AtlasOopPagingStopped(false) && AtlasOopSaveOk(1) == 0);
    CHECK(strstr(AtlasOopNotice(), "Boundless Atlas is off: ") == AtlasOopNotice() && g_patches == 0 && g_refused == 1);
    printf("  %S: %s\n", mode.c_str(), AtlasOopNotice());
  } else {
    Sleep(300);
    CHECK((AtlasOopState() & 0xFF) == 1 && g_patches == 0);    // the worker alone never arms
    CHECK(AtlasOopPagingStopped(true));                         // nor may a page-out start before the world-load call
    const int st = AtlasOopWaitVerdict(30000);                  // the sim thread at world load start
    CHECK(st == 2 && g_patches == 1 && g_refused == 0);
    CHECK(AtlasOopWaitVerdict(100) == 2 && g_patches == 1);  // the world load after arming: no wait, nothing again
    CHECK(!AtlasOopPagingStopped(true) && !AtlasOopPagingStopped(false));
    TestPage good = MakeTestPage(0xB0001, 1, kStamp, 116 << 10, 30000), bad = MakeTestPage(0xB0002, 1, kStamp, 4000, 3000);
    TestPage large = MakeTestPage(0xB0003, 1, kStamp, 1 << 20, 100000);
    const std::wstring pGood = WriteTestPage(dir, good), pBad = WriteTestPage(dir, bad), pLarge = WriteTestPage(dir, large);
    { FILE* x = _wfopen(pBad.c_str(), L"r+b"); fseek(x, 300, SEEK_SET); fputc(0xA5, x); fclose(x); }

    // verify-before-destroy through the client: good -> 0, bad -> 4, never submitted -> 3
    AtlasOopVerifySubmit(good.h.lotId, 1, pGood.c_str(), &good.h);
    AtlasOopVerifySubmit(bad.h.lotId, 1, pBad.c_str(), &bad.h);
    CHECK(WaitGate(good.h.lotId, 1) == 0);
    CHECK(WaitGate(bad.h.lotId, 1) == 4);
    CHECK(AtlasOopPageGate(0xB0009, 1) == 3);
    CHECK(!AtlasOopPagingStopped(false) && AtlasOopSaveOk(1) == 0);

    // the raw service through Apex's exports: Prepare, Status, Fetch, bytes compared on the game side
    auto service = (ServiceFn)GetProcAddress(apex, "ApexOop_Service");
    auto call = (CallFn)GetProcAddress(apex, "ApexOop_Call");
    ApexOopServiceInfo info{};
    const uint32_t svc = service ? service(kAtlsTag, &info) : 0;
    CHECK(svc >= 16 && info.state == kApexOopLoaded && info.pluginVersion == kAtlasOopPluginVersion);
    static BYTE io[256 << 10];
    const TestPage* pages[2] = { &good, &large };
    const std::wstring* paths[2] = { &pGood, &pLarge };
    for (int pi = 0; pi < 2 && svc; pi++) {
      const TestPage& t = *pages[pi];
      std::vector<BYTE> in(sizeof(AoPrepareIn) + sizeof(AoPage));
      AoPrepareIn ph{1, 0};
      AoPage pg{}; pg.lotId = t.h.lotId, pg.gen = 1; wcsncpy_s(pg.path, paths[pi]->c_str(), _TRUNCATE);
      memcpy(in.data(), &ph, sizeof ph), memcpy(in.data() + sizeof ph, &pg, sizeof pg);
      uint32_t got = 0, acc = 0;
      CHECK(call(svc, kAoPrepare, 0, in.data(), (uint32_t)in.size(), &acc, 4, &got, 500) == kOopOk && acc == 1);
      AoKey k{t.h.lotId, 1, 0};
      AoStatus s{};
      for (int i = 0; i < 200; i++) {
        CHECK(call(svc, kAoStatus, 0, &k, sizeof k, &s, sizeof s, &got, 500) == kOopOk);
        if (s.state != kAoQueued) break;
        Sleep(10);
      }
      CHECK(s.state == kAoReady && s.size[0] == t.objects.size() && s.size[1] == t.script.size() && s.size[2] == t.table.size());
      LARGE_INTEGER t0, t1, fq; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&t0);
      int calls = 0;
      for (uint32_t b = 0; b < kAoBuffers; b++) {
        const std::vector<BYTE>& want = b == 0 ? t.objects : b == 1 ? t.script : t.table;
        std::vector<BYTE> all;
        while (all.size() < want.size()) {
          AoFetchIn f{t.h.lotId, 1, b, (uint32_t)all.size(), 0};
          if (call(svc, kAoFetch, 0, &f, sizeof f, io, sizeof io, &got, 500) != kOopOk || !got) break;
          all.insert(all.end(), io, io + got);
          calls++;
        }
        CHECK(all == want);
      }
      QueryPerformanceCounter(&t1);
      printf("  fetch of page %d: %zu KB decoded in %d calls, %.0f us\n", pi, (t.objects.size() + t.script.size() + t.table.size()) >> 10, calls,
             (t1.QuadPart - t0.QuadPart) * 1e6 / fq.QuadPart);
      CHECK(call(svc, kAoRelease, 0, &k, sizeof k, nullptr, 0, &got, 500) == kOopOk);
    }
    // per-lot cache work: drop = Release (bytes go, verify answer stays), live again = Forget (entry gone); a page that
    // verified bad was forgotten by the worker already
    if (svc) {
      auto stOf = [&](u64 lot) { AoKey k{lot, 1, 0}; AoStatus s{}; uint32_t got = 0; call(svc, kAoStatus, 0, &k, sizeof k, &s, sizeof s, &got, 500); return s; };
      TestPage drop = MakeTestPage(0xB0004, 1, kStamp, 64 << 10, 20000);
      const std::wstring pDrop = WriteTestPage(dir, drop);
      AtlasOopVerifySubmit(drop.h.lotId, 1, pDrop.c_str(), &drop.h);
      CHECK(WaitGate(drop.h.lotId, 1) == 0);
      AoStatus s = stOf(drop.h.lotId);
      CHECK(s.state == kAoReady && s.size[0] == drop.objects.size() && s.verify == kAoVerifyGood);
      AtlasOopLotDropped(drop.h.lotId);
      Sleep(300);
      s = stOf(drop.h.lotId);
      CHECK(s.state == kAoUnknown && s.size[0] == 0 && s.verify == kAoVerifyGood);
      AtlasOopLotLive(drop.h.lotId);
      Sleep(300);
      CHECK(stOf(drop.h.lotId).verify == kAoVerifyNone);
      CHECK(stOf(bad.h.lotId).verify == kAoVerifyNone);
    }
    AtlasOopWorldQuit();
    Sleep(1200);  // the worker sends the Forget, then one drain: the plugin's key lines and counters reach atlas.log
    AtlasOopStatus();

    // host loss: the next liveness ping (once a second) latches it
    auto kill = (void(__cdecl*)())GetProcAddress(apex, "ApexTest_Kill");
    CHECK(kill != nullptr);
    if (kill) kill();
    const int lost = WaitState(2, 5000);
    CHECK(lost == 4);
    CHECK(AtlasOopPageGate(good.h.lotId, 1) == 5 && AtlasOopPagingStopped(false) && AtlasOopPagingStopped(true));
    CHECK(AtlasOopSaveOk(1) == 2 && AtlasOopSaveOk(0) == 0);
    CHECK(strstr(AtlasOopNotice(), "Region streaming stopped") == AtlasOopNotice());
    Sleep(200);  // the host-loss lines follow the state change
    const std::string log = ReadLog(logPath);
    CHECK(Has(log, "atlas:oop start: client 3, Oop=1 OopVerbose=1") && Has(log, "D1 pass") && Has(log, "D2 pass") && Has(log, "D3 pass: plugin ATLS service 16"));
    CHECK(Has(log, "verdict: D1-D7 pass, service 16") && Has(log, "armed: service 16, D1-D8 pass on the sim thread (world load start 1, world quits 0; routing world 0x0BADF00D, world manager 0x12345678); patches now"));
    CHECK(Has(log, "world quit: 3 verify slots reset") && Has(log, "world quit: the store's cache was cleared") && Has(log, "page-out refused: gate"));
    CHECK(Has(log, "(lot releases 1 forgets 2 queue full 0)"));
    CHECK(Has(log, "D1 pass") && Has(log, "D7 pass") && Has(log, "D4 pass: Hello match") && Has(log, "D5 pass") && Has(log, "D6 pass") && Has(log, "atlas:oop armed"));
    CHECK(Has(log, "atlas:oop-host atlas-oop plugin 3 loaded") && Has(log, "atlas:oop-host hello: ") && Has(log, ": match, link stamp 0x52DEC247, verbose 1"));
    CHECK(Has(log, "atlas:oop verify bad: lot 0x00000000000B0002 gen 1: length or crc") && Has(log, "atlas:oop-host verify bad: lot 0x00000000000B0002"));
    CHECK(Has(log, "atlas:oop verify good: lot 0x00000000000B0001") && Has(log, "gen 1: verify pending")); // the B0009 line may be rate-limited (first 5 refusals per key, poll count varies)
    CHECK(Has(log, "summary (status)") && Has(log, "atlas:oop host lost: ended") && Has(log, "summary (host lost)"));
    CHECK(Has(log, "save refused: host lost") && Has(log, "page-in refused: host lost"));
  }
  printf(g_fail ? "roundtrip %S: FAIL (%d of %d checks)\n" : "roundtrip %S: PASS (%d checks)\n", mode.c_str(), g_fail ? g_fail : g_checks, g_checks);
  fflush(stdout);
  ExitProcess(g_fail ? 1 : 0);  // the client's worker thread may still wait (D1-D6 loops): end the process with it
}
