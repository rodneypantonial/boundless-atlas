// Region store client (docs/025): atlas.asi's side of the Atlas plugin in Apex Radiance's 64-bit restart host.
// Compiled into atlas.asi beside atlas.cpp and pagedlots.cpp; reaches the host only through the ApexOop_* exports of
// ApexRadiance.asi (Apex PR #158, apex/oop_plugin.h), never through a mapping of its own.
//
// Switch: [PagedLots] Oop=0 (default off). Off: one log line, then every call below answers "no change" and nothing
// else runs. [PagedLots] OopVerbose=0: 1 adds a line per verify and per plugin job (tests only).
//
// On: one thread decides the dependency gate once per game start (docs/025 §6.1), then serves as the one Atlas worker
// that makes every channel call (§4.2); no game thread ever waits on the host. The worker only reaches the verdict:
// the sim thread arms at world load start (OopGate with wait), where it puts every held atlas.asi patch in
// (AtlasPatchesApply) when no world exists yet, else Atlas stands down (D8).
//   D1 ApexRadiance.asi loaded, ApexOop_* exported, ABI major 1      D5 ts3native.asi loaded, ts3native_caps exported
//   D2 restart host ready within 60 s (kD2WaitMs)                     D6 script half: Atlas save bracket live (both swaps)
//   D3 plugin 'ATLS' loaded (else its state: missing, wrong ABI ...)  D7 echo of 256 KB through the channel, compared
//   D4 Hello: protocol, page format and page-core hash equal; the page root is sent for the plugin's path check
//   D8 at world load start: it is the first world load of this process (the script half, loaded before the main menu,
//      reports every world load start and quit); the routing world and world manager are logged, not tested
//      (Atlas docs/039 §1.2: the routing world is set in app init and stays set, so it cannot tell a world apart)
// Any failure: Atlas stands down (no fallback, Rodney 2026-11-26): one line "[Atlas] stood down: Dn: ..." and the
// notice for the main menu; the probe then may not drop or page in anything (PageGate, PagingStopped).
// Host loss (a call timed out or the host ended, latched by Apex for the session): paging stops both ways, pending
// verifies count as bad (the lot stays live), saves that need page copies are refused (SaveOk), the player is told.
//
// Log lines: tag "atlas:oop" (ours) and "atlas:oop-host" (the plugin's key lines, drained through the channel once a
// second). One line per stage change, gate check, refusal and fault; per page only counters (calls, bytes, errors,
// worst us), printed by OopStatus and in a summary line every 30 min while armed and at a host loss. Identical lines
// are rate-limited: the first 5 per key, then counted.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "pagecore.h"
#include "atlas_oop.h"
#include "../atlas-oop/apex/oop_plugin.h"

#ifndef ATLAS_PAGECORE_HASH
#error ATLAS_PAGECORE_HASH: build with build.cmd (node pagecore-hash.ts)
#endif

#define OOP_CLIENT_VERSION 3  // 2: protocol 3, terrain store calls for terrainpager.cpp (docs/044); 3: protocol 4, paint store calls for paintpager.cpp

enum { kOopOff = 0, kOopGate, kOopArmed, kOopStoodDown, kOopHostLost };
static const char* const kStateText[] = { "off", "gate", "armed", "stood down", "host lost" };

static volatile LONG g_state;        // kOop*
static int g_check;                  // the failed gate check (1-7) or 0
static char g_notice[320];           // the sentence for the main menu / in-play notice
static int g_on, g_verbose;
static wchar_t g_log[MAX_PATH];
static CRITICAL_SECTION g_cs;        // verify queue, results, rate limit
static CRITICAL_SECTION g_decide;    // the one gate verdict: armed (patches in) or stood down, never both
static volatile LONG g_at;           // the gate check in progress (1-7), for a verdict forced by the world load
static volatile LONG g_passed;       // the worker passed D1-D7; the sim thread arms at world load start
static volatile LONG g_forgetAll;    // world quit: the worker tells the plugin to drop every cache entry
static volatile LONG g_worldStarts, g_worldQuits;  // reported by the script half: OopGate with wait, OopWorldQuit
extern const int g_verOop = 4;  // 4: D6 wait lines, script first-call lines (docs/052 §4.2). Feature integer on atlas.cpp's start line (docs/031 §5.2)
static volatile LONG g_scriptGate = -1;  // D6: -1 no report yet, 0 ok, else the script half's reason code
static DWORD g_scriptWaitMs = 600000;
static DWORD g_stamp;                // TS3W.exe link stamp: pages are sealed with it

// ---- log: one line per call, appended to atlas.log; identical keys rate-limited ----

// One write per line on an append-only handle: the OS puts it at the end, so lines of other threads (pagedlots.cpp,
// atlas.cpp) never overwrite it.
static void Append(const char* tag, const char* text) {
  char line[1100];
  int n = _snprintf(line, sizeof line - 2, "%s%s", tag, text);
  if (n < 0 || n > (int)sizeof line - 2) n = (int)sizeof line - 2;
  line[n++] = '\n';
  HANDLE f = g_log[0] ? CreateFileW(g_log, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_ALWAYS, 0, NULL) : INVALID_HANDLE_VALUE;
  if (f == INVALID_HANDLE_VALUE) return;
  DWORD put = 0;
  WriteFile(f, line, (DWORD)n, &put, NULL);
  CloseHandle(f);
}
static void LogV(const char* fmt, va_list a) {
  char s[1024];
  _vsnprintf(s, sizeof s, fmt, a);
  s[sizeof s - 1] = 0;
  Append("atlas:oop ", s);
}
static void Log(const char* fmt, ...) { va_list a; va_start(a, fmt); LogV(fmt, a); va_end(a); }
static struct { DWORD key; int n; } g_seen[32];  // reset at world quit: each world gets its first lines
static int g_suppressed;
static void LogKey(const char* key, const char* fmt, ...) {
  DWORD h = Fnv(key); bool show = true;
  EnterCriticalSection(&g_cs);
  for (int i = 0; i < 32; i++) {
    if (g_seen[i].key == h || !g_seen[i].key) { g_seen[i].key = h; show = ++g_seen[i].n <= 5; break; }
  }
  if (!show) g_suppressed++;
  LeaveCriticalSection(&g_cs);
  if (!show) return;
  va_list a; va_start(a, fmt); LogV(fmt, a); va_end(a);
}

// ---- Apex client calls (D1) ----

typedef uint32_t(__cdecl* AbiFn)();
typedef uint32_t(__cdecl* HostStateFn)();
typedef uint32_t(__cdecl* ServiceFn)(uint32_t, ApexOopServiceInfo*);
typedef uint32_t(__cdecl* CallFn)(uint32_t, uint32_t, uint32_t, const void*, uint32_t, void*, uint32_t, uint32_t*, uint32_t);
static AbiFn pAbi; static HostStateFn pHostState; static ServiceFn pService; static CallFn pCall;
static uint32_t g_svc;
static const uint32_t kCallMs = 500;  // below the channel's 2 s; a timeout loses the host for every Apex service

// counters of our calls: written by the worker and by game threads, so every update is interlocked
static struct { volatile LONG calls, errors, busy, verifies, good, bad, refusedDrops, refusedIns, refusedOuts, refusedSaves, worstUs, lotReleases, lotForgets, lotQueueFull; volatile LONGLONG bytesIn, bytesOut; } c;
static void Inc(volatile LONG* v) { InterlockedIncrement(v); }
static void Add64(volatile LONGLONG* v, LONGLONG d) { InterlockedExchangeAdd64(v, d); }
static void Max(volatile LONG* v, LONG x) { for (LONG o = *v; o < x && InterlockedCompareExchange(v, x, o) != o; o = *v) {} }
static AoDrain g_host;  // the plugin's counters at the last drain
static const char* g_lastOp = "none";

static double Us() { LARGE_INTEGER q, f; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f); return q.QuadPart * 1e6 / f.QuadPart; }

static void Summary(const char* why) {
  Log("summary (%s): state %s, calls %ld, errors %ld, busy %ld, bytes out %lld in %lld, worst call %ld us; verifies %ld good %ld bad %ld; "
      "refused drops %ld, page-outs %ld, page-ins %ld, saves %ld; lot releases %ld forgets %ld queue full %ld; host: calls %u errors %u jobs %u bad %u verified %u, read %llu bytes, worst call %u us job %u us, "
      "cache %u MB %u pages, erased %u, lines suppressed %u dropped %u; ours suppressed %d",
      why, kStateText[g_state], c.calls, c.errors, c.busy, c.bytesOut, c.bytesIn, c.worstUs, c.verifies, c.good, c.bad,
      c.refusedDrops, c.refusedOuts, c.refusedIns, c.refusedSaves, c.lotReleases, c.lotForgets, c.lotQueueFull, g_host.calls, g_host.errors, g_host.jobs, g_host.bad, g_host.verified, g_host.bytesRead,
      g_host.worstCallUs, g_host.worstJobUs, g_host.cacheMb, g_host.cachePages, g_host.erased, g_host.suppressed, g_host.dropped, g_suppressed);
}

static void HostLost(const char* why) {
  if (InterlockedCompareExchange(&g_state, kOopHostLost, kOopArmed) != kOopArmed) return;
  _snprintf(g_notice, sizeof g_notice, "Region streaming stopped: the Apex restart host %s. Far lots stay as they are; Save As and "
            "saves that copy pages are refused. Save under the same name and restart the game.", why);
  g_notice[sizeof g_notice - 1] = 0;
  Log("host lost: %s during op %s; paging stopped both ways, page-copy saves refused", why, g_lastOp);
  Summary("host lost");
}

// One channel call from the worker. True: answered. Timeout / host gone latch HostLost.
static bool Call(uint32_t svc, uint32_t op, uint32_t arg, const void* in, uint32_t inLen, void* out, uint32_t cap, uint32_t* outLen, const char* name) {
  uint32_t n = 0;
  g_lastOp = name;
  const double t0 = Us();
  const uint32_t r = pCall(svc, op, arg, in, inLen, out, cap, &n, kCallMs);
  const DWORD us = (DWORD)(Us() - t0);
  Inc(&c.calls), Add64(&c.bytesOut, inLen), Add64(&c.bytesIn, r == kOopOk ? n : 0);
  Max(&c.worstUs, (LONG)us);
  if (outLen) *outLen = n;
  if (r == kOopOk) return true;
  if (r == kOopBusy) { Inc(&c.busy); return false; }
  Inc(&c.errors);
  if (r == kOopTimeout) HostLost("did not answer in time");
  else if (r == kOopHostGone) HostLost("ended");
  else LogKey(name, "call %s (service %u op %u) failed: result %u", name, svc, op, r);
  return false;
}

// ---- gate ----

void AtlasPatchesApply();                  // atlas.cpp: every held atlas.asi patch, once
void AtlasPatchesRefuse(const char* why);  // atlas.cpp: none of them, ever, this session
const wchar_t* AtlasPageRoot();            // pagedlots.cpp: ...\ts3native\lw\ (trailing backslash), or NULL

static bool StandDown(int check, const char* fmt, ...) {
  char what[240];
  va_list a; va_start(a, fmt); _vsnprintf(what, sizeof what, fmt, a); va_end(a); what[sizeof what - 1] = 0;
  EnterCriticalSection(&g_decide);
  if (g_state == kOopGate) {  // the first verdict counts; a later one (the worker after a forced stand-down) is dropped
    g_check = check;
    _snprintf(g_notice, sizeof g_notice, "Boundless Atlas is off: %s", what); g_notice[sizeof g_notice - 1] = 0;
    Log("[Atlas] stood down: D%d: %s", check, what);  // before the state: whoever sees the state finds the line
    AtlasPatchesRefuse("the region store gate stood down");
    InterlockedExchange(&g_state, kOopStoodDown);
  }
  LeaveCriticalSection(&g_decide);
  return false;
}

static const char* PluginStateText(uint32_t s) {
  switch (s) {
    case kApexOopMissing: return "atlas-oop.dll is missing next to ts3wrap.exe or has no ApexOopPluginInit";
    case kApexOopWrongAbi: return "atlas-oop.dll was built for another Apex plugin ABI: install matching Atlas and Apex versions";
    case kApexOopInitFailed: return "atlas-oop.dll failed to start";
    case kApexOopRefused: return "the [oop] plugins entry holds a path: list the bare name atlas-oop.dll";
    // a plugin that did not load reports no tag, so "missing" and "not listed" look the same through ApexOop_Service
    default: return "atlas-oop.dll is not loaded by the restart host: list it in [oop] plugins in ApexRadiance.toml and put it next to ts3wrap.exe";
  }
}

// ---- D2: ask the running Apex, long enough for Apex to start its features (docs/025 §6.1, G-657) ----
// Apex creates the helper channel (OopClient::EnablePlugins) and starts ts3wrap.exe (RestartHost::Start) only after its
// start-up settle (apex_main.cpp: the first Present plus a settle, at most 20 s, then GameAddr and LoadFeatures); until
// then ApexOop_HostState answers Off. D2 used to wait 10 s from ApexRadiance.asi's load, which ended before Apex's
// features started (the main18 smoke: "restart host is off" with restart_host = true). It now polls up to kD2WaitMs.
static const DWORD kD2WaitMs = 60000, kD2StepMs = 50;
// Polls fn until Ready or Gone or maxMs; *took = ms waited, *offMs = ms spent Off (Apex had no channel yet).
static uint32_t D2Wait(HostStateFn fn, DWORD maxMs, DWORD stepMs, DWORD* took, DWORD* offMs) {
  uint32_t hs = kApexOopHostOff; DWORD w = 0, off = 0;
  for (;; w += stepMs) {
    hs = fn();
    if (hs == kApexOopHostReady || hs == kApexOopHostGone || w >= maxMs) break;
    if (hs == kApexOopHostOff) off += stepMs;
    Sleep(stepMs);
  }
  *took = w; *offMs = off;
  return hs;
}
// [ui] restart_host in Apex's own file (Apex: ApexConfig::LoadSettings, (*ui)["restart_host"].value_or(false)): 1 true,
// 0 false, -1 no such key (Apex's default: off). Only for the refusal text; the verdict is Apex's own answer.
static int UiRestartHost(const char* t) {
  bool ui = false; int v = -1;
  for (const char* p = t; p && *p;) {
    const char* e = p; while (*e && *e != '\n') e++;
    const char* a = p; while (a < e && (*a == ' ' || *a == '\t')) a++;
    if (a < e && *a == '[') {
      const char* b = a + 1; while (b < e && *b == ' ') b++;
      ui = e - b >= 2 && !strncmp(b, "ui", 2) && (b + 2 == e || b[2] == ']' || b[2] == ' ');
      if (ui) { const char* q = b + 2; while (q < e && *q == ' ') q++; ui = q < e && *q == ']'; }
    } else if (ui && e - a > 12 && !strncmp(a, "restart_host", 12)) {
      const char* r = a + 12; while (r < e && (*r == ' ' || *r == '\t')) r++;
      if (r < e && *r == '=') {
        r++; while (r < e && (*r == ' ' || *r == '\t')) r++;
        if (e - r >= 4 && !strncmp(r, "true", 4)) v = 1; else if (e - r >= 5 && !strncmp(r, "false", 5)) v = 0;
      }
    }
    p = *e ? e + 1 : e;
  }
  return v;
}
// Apex's file: <Documents>\Electronic Arts\The Sims 3\Apex Radiance\ApexRadiance.toml (ApexPaths::ConfigFile).
// shortcut: the English game folder only (Apex resolves a localised one), as the page root; upgrade with a localised root.
static void D2Hint(char* out, int cap) {
  const wchar_t* root = AtlasPageRoot();  // ...\The Sims 3\ts3native\lw\ (trailing backslash)
  wchar_t path[MAX_PATH] = L"";
  if (root) { wcsncpy(path, root, MAX_PATH - 1); path[MAX_PATH - 1] = 0; wchar_t* s = wcsstr(path, L"\\ts3native\\lw\\"); if (s) wcscpy(s + 1, L"Apex Radiance\\ApexRadiance.toml"); else path[0] = 0; }
  if (!path[0]) { _snprintf(out, cap, "Apex's ApexRadiance.toml not looked at (no documents folder)"); out[cap - 1] = 0; return; }
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) { _snprintf(out, cap, "%ls not found (Apex's default: restart_host off)", path); out[cap - 1] = 0; return; }
  static char buf[64 << 10]; DWORD got = 0;
  ReadFile(f, buf, sizeof buf - 1, &got, NULL); CloseHandle(f); buf[got] = 0;
  const int v = UiRestartHost(buf);
  _snprintf(out, cap, "%ls has [ui] restart_host %s", path, v == 1 ? "= true" : v == 0 ? "= false" : "missing (off)"); out[cap - 1] = 0;
}

// D6: wait for the script half's report (AtlasOopScriptGate). Ends at the report, at a verdict forced meanwhile (the
// world load start stood the gate down), or after maxMs; one line every beatMs while it waits and one when it ends, so
// a job cut short still shows where the gate stood (docs/052 §4.2: 0.3.20 logged nothing after D5).
static volatile LONG g_scriptCalls;  // calls from the script half (OopGate, OopState, OopSaveOk, OopStatus, OopWorldQuit)
static LONG D6Wait(DWORD maxMs, DWORD stepMs, DWORD beatMs, DWORD* took) {
  const DWORD t0 = GetTickCount();  // real time: a counted Sleep(50) runs long (timer granularity), 600 s took ~15 min
  DWORD w = 0, beat = beatMs;
  while (g_scriptGate < 0 && g_state == kOopGate && w < maxMs) {
    Sleep(stepMs); w = GetTickCount() - t0;
    if (w >= beat && w < maxMs && g_scriptGate < 0) {
      Log("D6 waiting for the script half: %lu s of %lu s, no OopGate report yet (script calls so far %ld)", w / 1000, maxMs / 1000, g_scriptCalls);
      beat += beatMs;
    }
  }
  *took = w;
  const LONG v = g_scriptGate;
  Log("D6 wait ended after %lu ms: %s (script calls %ld)", w, v == 0 ? "the script half reported the save bracket live" : v > 0 ? "the script half reported a refusal" :
      g_state != kOopGate ? "the gate was decided meanwhile" : "no report in time", g_scriptCalls);
  return v;
}

static bool Gate() {
  g_at = 1;
  HMODULE apex = NULL;
  for (int i = 0; i < 200 && !(apex = GetModuleHandleW(L"ApexRadiance.asi")); i++) Sleep(50);  // ASI load order: up to 10 s
  if (!apex) return StandDown(1, "Apex Radiance (ApexRadiance.asi) is not loaded: install Apex Radiance");
  pAbi = (AbiFn)GetProcAddress(apex, "ApexOop_Abi"); pHostState = (HostStateFn)GetProcAddress(apex, "ApexOop_HostState");
  pService = (ServiceFn)GetProcAddress(apex, "ApexOop_Service"); pCall = (CallFn)GetProcAddress(apex, "ApexOop_Call");
  if (!pAbi || !pHostState || !pService || !pCall) return StandDown(1, "this Apex Radiance has no plugin host (ApexOop_* exports): update Apex Radiance");
  const uint32_t abi = pAbi();
  if (abi >> 16 != kApexOopAbi >> 16) return StandDown(1, "Apex plugin ABI 0x%08X, Atlas needs major %u: install matching versions", abi, kApexOopAbi >> 16);
  Log("D1 pass: ApexRadiance.asi, plugin ABI 0x%08X", abi);

  g_at = 2;
  DWORD took = 0, offMs = 0;
  const uint32_t hs = D2Wait(pHostState, kD2WaitMs, kD2StepMs, &took, &offMs);
  if (hs != kApexOopHostReady) {
    char hint[400]; D2Hint(hint, sizeof hint);
    return StandDown(2, "the Apex restart host is %s after %lu s (Off %lu s; %s): turn on [ui] restart_host in ApexRadiance.toml and keep ts3wrap.exe next to ApexRadiance.asi",
                     hs == kApexOopHostGone ? "gone" : hs == kApexOopHostStarting ? "not answering" : "off", took / 1000, offMs / 1000, hint);
  }
  Log("D2 pass: restart host ready after %lu ms (Off for %lu ms while Apex started its features)", took, offMs);

  g_at = 3;
  ApexOopServiceInfo info = {};
  g_svc = pService(kAtlsTag, &info);
  if (!g_svc) return StandDown(3, "%s (plugin state %u)", PluginStateText(info.state), info.state);
  Log("D3 pass: plugin ATLS service %u, version %u, ABI 0x%08X", g_svc, info.pluginVersion, info.abi);

  g_at = 7;
  static BYTE ping[256 << 10], back[256 << 10];
  for (DWORD i = 0; i < sizeof ping; i++) ping[i] = (BYTE)(i * 131 + 7);
  uint32_t n = 0;
  if (!Call(0, 0, 0, ping, sizeof ping, back, sizeof back, &n, "echo") || n != sizeof ping || memcmp(ping, back, sizeof ping))
    return StandDown(7, "the Apex helper channel failed its 256 KB echo (%u bytes back)", n);
  Log("D7 pass: 256 KB echo compared");

  g_at = 4;
  AoHelloIn hi = { kAtlasOopProto, kPageFormat, ATLAS_PAGECORE_HASH, g_stamp, (uint32_t)g_verbose, 0, {} };
  const wchar_t* root = AtlasPageRoot();
  if (!root || wcslen(root) >= kAoPath) return StandDown(4, "the page root (Documents\\Electronic Arts\\The Sims 3\\ts3native\\lw) is not available");
  wcscpy(hi.lwRoot, root);
  AoHelloOut ho = {};
  if (!Call(g_svc, kAoHello, 0, &hi, sizeof hi, &ho, sizeof ho, &n, "hello") || n != sizeof ho)
    return StandDown(4, "the Atlas plugin did not answer Hello");
  if (ho.proto != kAtlasOopProto || ho.pageFormat != kPageFormat || ho.pageCoreHash != ATLAS_PAGECORE_HASH)
    return StandDown(4, "atlas.asi and atlas-oop.dll are from different builds (protocol %u/%u, page format %u/%u, page core 0x%08X/0x%08X): install both from one release",
                     kAtlasOopProto, ho.proto, kPageFormat, ho.pageFormat, ATLAS_PAGECORE_HASH, ho.pageCoreHash);
  Log("D4 pass: Hello match, protocol %u, page format %u, page core 0x%08X, plugin %u", ho.proto, ho.pageFormat, ho.pageCoreHash, ho.pluginVersion);

  g_at = 5;
  // shortcut: D5 checks presence and the caps block version only; the version range is open with s3 (docs/025 §11 item 1)
  HMODULE s3 = GetModuleHandleW(L"ts3native.asi");
  const uint32_t* caps = s3 ? (const uint32_t*)GetProcAddress(s3, "ts3native_caps") : NULL;
  if (!caps) return StandDown(5, "sims3-modernization (ts3native.asi) is %s: install sims3-modernization", s3 ? "too old (no ts3native_caps)" : "not loaded");
  if (caps[0] < 1) return StandDown(5, "ts3native.asi caps version %u is not supported", caps[0]);
  Log("D5 pass: ts3native.asi, caps version %u", caps[0]);

  g_at = 6;
  DWORD d6 = 0;
  D6Wait(g_scriptWaitMs, 50, 60000, &d6);
  if (g_scriptGate < 0) return StandDown(6, "the Atlas script half did not report in %lu s: install mods/atlas (atlas.package)", g_scriptWaitMs / 1000);
  if (g_scriptGate) return StandDown(6, "the script half reports the save bracket not live (SaveGame / SaveTravel swap refused, code %ld)", g_scriptGate);
  Log("D6 pass: script half reports the save bracket live (gate oop, order 30)");
  return true;
}

// ---- verify jobs: queued by the sim thread (VerifySubmit), sent and polled by the worker ----

struct Vj { u64 lot; DWORD gen; AoVerifyIn in; int state; double sent; };  // state: 0 queued, 1 sent, 2 good, 3 bad
static Vj g_vj[16];
static int g_nvj;

// ---- per-lot cache work (docs/025 §4.3 ops 4 and 6), sent by the worker: a dropped lot's page keeps only its verify
// answer and ids in the plugin (Release: the decoded bytes go); a lot that is live again (page-in done) or whose page
// verified bad loses every entry of the lot (Forget, gen 0). Without these the entries stayed until world quit.
struct Lq { u64 lot; DWORD gen; uint32_t op; };
static Lq g_lq[64];
static int g_nlq;
static void LotQueue(u64 lot, DWORD gen, uint32_t op) {
  if (!g_on || g_state != kOopArmed) return;
  EnterCriticalSection(&g_cs);
  const bool ok = g_nlq < 64;
  if (ok) g_lq[g_nlq++] = { lot, gen, op };
  LeaveCriticalSection(&g_cs);
  if (!ok) { Inc(&c.lotQueueFull); LogKey("lot queue full", "lot cache queue full: lot 0x%016I64X keeps its store entry until world quit", lot); }
}
static void LotStep() {
  Lq q[64];
  EnterCriticalSection(&g_cs);
  const int n = g_nlq;
  memcpy(q, g_lq, n * sizeof(Lq));
  g_nlq = 0;
  LeaveCriticalSection(&g_cs);
  for (int i = 0; i < n && g_state == kOopArmed; i++) {
    AoKey k = { q[i].lot, q[i].gen, 0 };
    if (!Call(g_svc, q[i].op, 0, &k, sizeof k, NULL, 0, NULL, q[i].op == kAoRelease ? "release" : "forget")) continue;
    Inc(q[i].op == kAoRelease ? &c.lotReleases : &c.lotForgets);
    if (g_verbose) Log("%s: lot 0x%016I64X gen %lu", q[i].op == kAoRelease ? "release" : "forget", q[i].lot, q[i].gen);
  }
}

static void Drain() {
  static BYTE buf[256 << 10];
  uint32_t n = 0;
  if (!Call(g_svc, kAoDrain, 0, NULL, 0, buf, sizeof buf, &n, "drain") || n < sizeof(AoDrain)) return;
  memcpy(&g_host, buf, sizeof g_host);
  const char* p = (const char*)buf + sizeof(AoDrain), * end = (const char*)buf + n;
  for (uint32_t i = 0; i < g_host.lines && p < end; i++) {
    size_t len = strnlen(p, end - p);
    if (len == (size_t)(end - p)) break;
    Append("atlas:oop-host ", p);
    p += len + 1;
  }
}

static void VerifyStep() {
  for (int i = 0; i < 16 && g_state == kOopArmed; i++) {
    EnterCriticalSection(&g_cs);
    Vj j = g_vj[i];
    LeaveCriticalSection(&g_cs);
    if (!j.lot || j.state >= 2) continue;
    int st = j.state; uint32_t reason = kAoOk, n = 0;
    if (st == 0) {
      uint32_t ok = 0;
      if (Call(g_svc, kAoVerify, 0, &j.in, sizeof j.in, &ok, 4, &n, "verify")) { if (ok) st = 1, j.sent = Us(); else st = 3, reason = kAoPathRefused; }
    } else {
      AoKey k = { j.lot, j.gen, 0 }; AoStatus s = {};
      if (Call(g_svc, kAoStatus, 0, &k, sizeof k, &s, sizeof s, &n, "status") && s.verify >= kAoVerifyGood) st = s.verify == kAoVerifyGood ? 2 : 3, reason = s.verifyReason;
      else if (Us() - j.sent > 5e6) st = 3, reason = kAoTimeout;
    }
    if (g_state != kOopArmed) return;
    EnterCriticalSection(&g_cs);
    if (g_vj[i].lot == j.lot && g_vj[i].gen == j.gen) g_vj[i].state = st, g_vj[i].sent = j.sent;
    LeaveCriticalSection(&g_cs);
    if (st == 2) { Inc(&c.good); if (g_verbose) Log("verify good: lot 0x%016I64X gen %lu", j.lot, j.gen); }
    if (st == 3) { LotQueue(j.lot, j.gen, kAoForget); Inc(&c.bad); LogKey("verify bad", "verify bad: lot 0x%016I64X gen %lu: %s; the lot stays live (pageVerifyBad)", j.lot, j.gen, AoReasonText(reason)); }
  }
}


static DWORD WINAPI Worker(LPVOID) {
  if (!Gate()) return 0;
  EnterCriticalSection(&g_decide);
  if (g_state == kOopGate) {  // else the world load gave up waiting and Atlas stood down
    Log("verdict: D1-D7 pass, service %lu; patches and paging wait for the world load start (sim thread)", g_svc);
    InterlockedExchange(&g_passed, 1);
  }
  LeaveCriticalSection(&g_decide);
  double lastDrain = 0, lastSummary = Us();
  while (g_state == kOopGate) {  // keeps the host's lines coming until the sim thread decides
    if (Us() - lastDrain > 1e6) { Drain(); lastDrain = Us(); }
    Sleep(50);
  }
  while (g_state == kOopArmed) {
    VerifyStep();
    LotStep();
    if (InterlockedExchange(&g_forgetAll, 0)) {
      AoKey all = {};
      Drain();  // the counters before the clear
      const uint32_t pages = g_host.cachePages, mb = g_host.cacheMb, erased = g_host.erased;
      if (Call(g_svc, kAoForget, 0, &all, sizeof all, NULL, 0, NULL, "forget")) {
        Drain();
        Log("world quit: the store's cache was cleared: %u pages %u MB before, %u after, erased %u this world (lot releases %ld forgets %ld queue full %ld)",
            pages, mb, g_host.cachePages, g_host.erased - erased, c.lotReleases, c.lotForgets, c.lotQueueFull);
      }
    }
    const double now = Us();
    if (now - lastDrain > 1e6) { Drain(); lastDrain = now; }  // also the liveness ping: a dead host is seen within a second
    if (now - lastSummary > 1800e6) { Summary("30 min"); lastSummary = now; }
    Sleep(50);
  }
  return 0;
}

// ---- the calls of pagedlots.cpp and the script half ----

// After a page-out wrote page and header: queue the host's independent re-read. No wait.
void AtlasOopVerifySubmit(u64 lot, DWORD gen, const wchar_t* page, const PageHeader* h) {
  if (!g_on || g_state != kOopArmed) return;
  Vj j = {};
  j.lot = lot, j.gen = gen;
  j.in.page.lotId = lot, j.in.page.gen = gen;
  wcsncpy(j.in.page.path, page, kAoPath - 1);
  j.in.pkgLength = h->pkgLength, j.in.pkgCrc = h->pkgCrc, j.in.objectCount = h->objectCount, j.in.censusHash = h->censusHash;
  EnterCriticalSection(&g_cs);
  int slot = 0;
  for (int i = 0; i < 16; i++) if (g_vj[i].lot == lot || !g_vj[i].lot) { slot = i; break; } else if (g_vj[i].state >= 2) slot = i;
  g_vj[slot] = j;
  LeaveCriticalSection(&g_cs);
  Inc(&c.verifies);
}

// Before a lot's objects are destroyed: 0 = go (Oop off, or the host verified this page). 3 = verify pending,
// 4 = verify bad, 5 = the store is not armed (gate, stood down, host lost). Nonzero: the lot stays live.
int AtlasOopPageGate(u64 lot, DWORD gen) {
  if (!g_on) return 0;
  int r = 5;
  if (g_state == kOopArmed) {
    r = 3;
    EnterCriticalSection(&g_cs);
    for (int i = 0; i < 16; i++) if (g_vj[i].lot == lot && g_vj[i].gen == gen) r = g_vj[i].state == 2 ? 0 : g_vj[i].state == 3 ? 4 : 3;
    LeaveCriticalSection(&g_cs);
  }
  if (r) { Inc(&c.refusedDrops); LogKey("drop refused", "drop refused: lot 0x%016I64X gen %lu: %s", lot, gen, r == 3 ? "verify pending" : r == 4 ? "verify bad" : kStateText[g_state]); }
  return r;
}

// True: no page-out (out) or page-in may start (Oop on and the store is not armed).
bool AtlasOopPagingStopped(bool out) {
  if (!g_on || g_state == kOopArmed) return false;
  Inc(out ? &c.refusedOuts : &c.refusedIns);
  if (out) LogKey("out refused", "page-out refused: %s", kStateText[g_state]);
  else LogKey("in refused", "page-in refused: %s", kStateText[g_state]);
  return true;
}

// After the drop of a lot whose page the host verified (pagedlots.cpp Imposter op 1): the store drops the page's
// decoded bytes and keeps its verify answer and ids for the page-in (Release).
void AtlasOopLotDropped(u64 lot) {
  if (!g_on || g_state != kOopArmed) return;
  DWORD gen = 0; bool found = false;
  EnterCriticalSection(&g_cs);
  for (int i = 0; i < 16; i++) if (g_vj[i].lot == lot && g_vj[i].state == 2) gen = g_vj[i].gen, found = true;
  LeaveCriticalSection(&g_cs);
  if (found) LotQueue(lot, gen, kAoRelease);
}

// The lot is live again (page-in over, pagedlots.cpp Imposter op 2 / 3): every store entry of the lot goes (Forget).
void AtlasOopLotLive(u64 lot) { LotQueue(lot, 0, kAoForget); }

// Terrain and paint pagers (terrainpager.cpp, paintpager.cpp, docs/044): their store calls go straight to the channel from the calling thread
// (Apex claims one of 8 slots per call; every terrain call answers well under kCallMs, the long work is polled).
bool AtlasOopArmed() { return g_state == kOopArmed; }
bool AtlasOopTerCall(uint32_t op, uint32_t arg, const void* in, uint32_t inLen, void* out, uint32_t cap, uint32_t* outLen, const char* name) {
  if (g_state != kOopArmed) return false;
  return Call(g_svc, op, arg, in, inLen, out, cap, outLen, name);
}
void AtlasTilePagerWorldQuit();  // terrainpager.cpp
void AtlasPaintPagerWorldQuit();  // paintpager.cpp
void AtlasHeightPagerWorldQuit();  // heightpager.cpp
void AtlasLongRouteWorldQuit();  // longroute.cpp

// World quit (script half): the verify slots belong to the old world; the plugin's cache entries go too.
void AtlasOopWorldQuit() {
  AtlasTilePagerWorldQuit();
  AtlasPaintPagerWorldQuit();
  AtlasHeightPagerWorldQuit();
  AtlasLongRouteWorldQuit();
  if (!g_on) return;
  InterlockedIncrement(&g_worldQuits);  // D8
  int n = 0;
  EnterCriticalSection(&g_cs);
  for (int i = 0; i < 16; i++) n += g_vj[i].lot != 0;
  memset(g_vj, 0, sizeof g_vj);
  g_nlq = 0;                       // the Forget of every entry below covers them
  memset(g_seen, 0, sizeof g_seen);
  LeaveCriticalSection(&g_cs);
  InterlockedExchange(&g_forgetAll, 1);
  Log("world quit: %d verify slots reset, store cache clear queued (state %s)", n, kStateText[g_state]);
}

// docs/025 §6.2 item 3: 0 = the save may run; 2 = refused (host lost and the save needs pages copied, moved or
// re-stamped: Save As). Same-name saves stay allowed: every paged lot was verified before its objects went.
int AtlasOopSaveOk(int needsPageCopies) {
  if (!g_on || g_state != kOopHostLost || !needsPageCopies) return 0;
  Inc(&c.refusedSaves);
  LogKey("save refused", "save refused: host lost and the save needs page copies (Save As); save under the same name");
  return 2;
}

// D6, from the script half at script load: 0 = save gate oop registered with both SaveBracket swaps live, else its reason code.
void AtlasOopScriptGate(int code) { InterlockedExchange(&g_scriptGate, code); }

int AtlasOopState();
// D8 record (logged on the gate line, not tested): routing world, set at 0x836222 in the routing service's Start during app
// init and cleared at 0x836268 at exit (docs/039 §1.2 [verified]: non-zero from app init on, never per world); world
// manager, set at 0xC67883 / 0xC6D0CC, cleared at 0xC6B507 / 0xC7E281 (set time [open], docs/039 T2). Tests point them
// elsewhere. The D8 test is the world-load count below.
static const volatile DWORD* g_routingWorld = (const volatile DWORD*)(DWORD_PTR)0x011D9128;
static const volatile DWORD* g_worldManager = (const volatile DWORD*)(DWORD_PTR)0x011ECBC4;

// From the script half at world load start (sim thread): wait for the verdict; on a pass put every held patch in here,
// on this thread, before the world loads, or Atlas is off for the session. No verdict in ms, or a world already in
// memory: stand down; patching a world in load is never done.
int AtlasOopWaitVerdict(DWORD ms) {
  if (!g_on) return 0;
  const LONG nth = InterlockedIncrement(&g_worldStarts);
  for (DWORD w = 0; g_state == kOopGate && !g_passed && w < ms; w += 20) Sleep(20);
  EnterCriticalSection(&g_decide);
  if (g_state == kOopGate && !g_passed)
    StandDown(g_at ? g_at : 1, "the dependency gate did not decide before the first world load (at D%ld after %lu s)", g_at, ms / 1000);
  else if (g_state == kOopGate) {
    const DWORD rw = IsBadReadPtr((const void*)g_routingWorld, 4) ? 0xFFFFFFFF : *g_routingWorld;  // record only
    const DWORD wm = IsBadReadPtr((const void*)g_worldManager, 4) ? 0xFFFFFFFF : *g_worldManager;
    const LONG quits = g_worldQuits;
    if (nth != 1 || quits) StandDown(8, "a world was loaded before this one (world load start %ld, world quits %ld; routing world 0x%08lX, world manager 0x%08lX)", nth, quits, rw, wm);
    else {
      Log("armed: service %lu, D1-D8 pass on the sim thread (world load start 1, world quits 0; routing world 0x%08lX, world manager 0x%08lX); patches now", g_svc, rw, wm);
      AtlasPatchesApply();
      InterlockedExchange(&g_state, kOopArmed);
    }
  }
  LeaveCriticalSection(&g_decide);
  return AtlasOopState();
}
// low byte: state (0 off, 1 gate, 2 armed, 3 stood down, 4 host lost); next byte: the failed check (1-8)
int AtlasOopState() { return (int)g_state | g_check << 8; }
const char* AtlasOopNotice() { return g_notice; }
int AtlasOopStatus() { if (g_on) Summary("status"); return AtlasOopState(); }

// Reads the switches and starts the worker. dir: folder of atlas.ini / atlas.log with a trailing backslash.
void AtlasOopBoot(const wchar_t* dir, DWORD linkStamp) {
  InitializeCriticalSection(&g_cs);
  InitializeCriticalSection(&g_decide);
  wchar_t ini[MAX_PATH];
  _snwprintf(ini, MAX_PATH, L"%satlas.ini", dir); ini[MAX_PATH - 1] = 0;
  _snwprintf(g_log, MAX_PATH, L"%satlas.log", dir); g_log[MAX_PATH - 1] = 0;
  g_on = (int)GetPrivateProfileIntW(L"PagedLots", L"Oop", 0, ini) == 1;
  g_verbose = (int)GetPrivateProfileIntW(L"PagedLots", L"OopVerbose", 0, ini);
  g_stamp = linkStamp;
  Log("start: client %d, Oop=%d OopVerbose=%d (read back), protocol %u, page format %u, page core 0x%08X, link stamp 0x%08lX",
      OOP_CLIENT_VERSION, g_on, g_verbose, kAtlasOopProto, kPageFormat, ATLAS_PAGECORE_HASH, linkStamp);
  if (!g_on) return;
  g_state = kOopGate;
  HANDLE t = CreateThread(NULL, 0, Worker, NULL, 0, NULL);
  if (t) CloseHandle(t);
  else StandDown(7, "the Atlas worker thread did not start (%lu)", GetLastError());
}

#ifdef ATLAS_OOP_TEST
void AtlasOopTestScriptWait(DWORD ms) { g_scriptWaitMs = ms; }

void AtlasOopTestGuards(const volatile DWORD* routingWorld, const volatile DWORD* worldManager) { g_routingWorld = routingWorld, g_worldManager = worldManager; }
#else
#include "atlas_icall.h"
#include "atlas_sites.h"
// ---- in the game: start from a static initializer (like pagedlots.cpp) and register the script half's calls ----


// code: D6 from the script half (0 = save bracket live); wait 1 at world load start (blocks up to 10 s)
// The first call of each from the script half is logged: tells "the script half never ran" from "it ran, lines lost" (docs/052 §4.2).
static volatile LONG g_firstGate, g_firstState;
static void ScriptCall(volatile LONG* first, const char* what) { InterlockedIncrement(&g_scriptCalls); if (!InterlockedExchange(first, 1)) Log("script half first call: %s", what); }
static void __cdecl IcOopGate(int code, int wait) {
  char w[64]; _snprintf(w, sizeof w, "OopGate(%d, %d)", code, wait); w[sizeof w - 1] = 0;
  ScriptCall(&g_firstGate, w);
  AtlasOopScriptGate(code); if (wait) AtlasOopWaitVerdict(10000);
}
static int __cdecl IcOopState() { ScriptCall(&g_firstState, "OopState"); return AtlasOopState(); }
static int __cdecl IcOopSaveOk(int needsCopies) { InterlockedIncrement(&g_scriptCalls); return AtlasOopSaveOk(needsCopies); }
static int __cdecl IcOopStatus() { InterlockedIncrement(&g_scriptCalls); return AtlasOopStatus(); }
static void __cdecl IcOopWorldQuit() { InterlockedIncrement(&g_scriptCalls); AtlasOopWorldQuit(); }

static wchar_t g_dir[MAX_PATH];

// Runs after the loader lock is released, so atlas.cpp has started atlas.log; a failure here ends the gate at D6.
// Gate (atlas_sites.h): the D8 record reads the routing world and world manager globals.
extern "C" bool AtlasGateOop() { AtlasGate g; AtlasGateBegin(&g, "oop", kAtlasTagOop); return AtlasGateEnd(&g); }

static DWORD WINAPI Register(LPVOID) {
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  if (AtlasEdition() == kAtlasEdEa169) {  // the edition's globals, set before the gate can read them (Steam: the initialisers above)
    g_routingWorld = (const volatile DWORD*)(DWORD_PTR)ATLAS_A(0x011D9128); g_worldManager = (const volatile DWORD*)(DWORD_PTR)ATLAS_A(0x011ECBC4);
  }
  AtlasOopBoot(g_dir, *(const DWORD*)(nt + 8));
  if (!g_on) return 0;
  if (!AtlasEdition() || (AtlasEdition() == kAtlasEdEa169 && !AtlasGateOop())) {
    if (AtlasEdition()) Log("script calls not registered: oop stood down on EA 1.69");
    else Log("script calls not registered: not TS3W.exe Steam 1.67 (EA 1.69 is not mapped)");
    AtlasOopScriptGate(98);
    return 0;
  }
  static const AtlasIcall kIcs[] = {
    { "Atlas.Native::OopGate", (const void*)IcOopGate }, { "Atlas.Native::OopState", (const void*)IcOopState },
    { "Atlas.Native::OopSaveOk", (const void*)IcOopSaveOk }, { "Atlas.Native::OopStatus", (const void*)IcOopStatus },
    { "Atlas.Native::OopWorldQuit", (const void*)IcOopWorldQuit } };
  if (!AtlasIcallsAdd(kIcGroupOop, "oop", kIcs, 5)) { Log("script calls not registered: no script domain in 600 s"); AtlasOopScriptGate(99); return 0; }
  Log("script calls registered: OopGate, OopState, OopSaveOk, OopStatus, OopWorldQuit");
  return 0;
}

static struct OopStarter {
  OopStarter() {
    HMODULE self = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&Register, &self)) return;
    DWORD n = GetModuleFileNameW(self, g_dir, MAX_PATH);
    while (n && g_dir[n - 1] != L'\\') n--;
    if (!n) return;
    g_dir[n] = 0;
    HANDLE t = AtlasIcBoot(Register);
    if (t) CloseHandle(t);
  }
} g_oopStarter;
#endif

// rundll32 atlas.asi,AtlasSelfCheckOopD2: the D2 wait against fake host states, and the toml key reader.
static LONG g_fakeN, g_fakeOff, g_fakeStart;  // fake: Off for g_fakeOff calls, Starting for g_fakeStart, then Ready
static uint32_t __cdecl FakeHost() { LONG n = InterlockedIncrement(&g_fakeN); return n <= g_fakeOff ? kApexOopHostOff : n <= g_fakeOff + g_fakeStart ? kApexOopHostStarting : kApexOopHostReady; }
static uint32_t __cdecl FakeOff() { return kApexOopHostOff; }
static uint32_t __cdecl FakeGone() { return kApexOopHostGone; }
static void D2SelfCheck() {
  int checks = 0, fails = 0;
  if (!g_log[0]) {  // rundll32: the oop boot has not run, so name atlas.log next to the asi here
    HMODULE m = NULL; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&D2Wait, &m);
    DWORD n = GetModuleFileNameW(m, g_log, MAX_PATH); while (n && g_log[n - 1] != L'\\') n--; g_log[n] = 0; wcscat(g_log, L"atlas.log");
  }
  auto ck = [&](bool ok, const char* what) { checks++; if (!ok) { fails++; Log("oop D2 self-check: FAIL %s", what); } };
  DWORD took = 0, off = 0;
  g_fakeN = 0; g_fakeOff = 30; g_fakeStart = 5;
  ck(D2Wait(FakeHost, 5000, 1, &took, &off) == kApexOopHostReady && off == 30 && took == 35, "Off for a while (Apex still starting its features), then Starting, then Ready: pass");
  ck(D2Wait(FakeOff, 40, 1, &took, &off) == kApexOopHostOff && took == 40, "Off for the whole window: off, after the window");
  ck(D2Wait(FakeGone, 5000, 1, &took, &off) == kApexOopHostGone && took == 0, "Gone: at once");
  g_fakeN = 0; g_fakeOff = 0; g_fakeStart = 0;
  ck(D2Wait(FakeHost, 5000, 1, &took, &off) == kApexOopHostReady && took == 0, "Ready at the first ask");
  ck(kD2WaitMs >= 3 * 20000, "the window covers Apex's 20 s settle cap with room for ts3wrap's start");
  ck(UiRestartHost("[ui]\nrestart_host = true\n") == 1, "toml: true");
  ck(UiRestartHost("[ui]\r\nfont_scale = 1.0\r\nrestart_host=false\r\n") == 0, "toml: false, CRLF, no spaces");
  ck(UiRestartHost("[oop]\nrestart_host = true\n[ui]\nlanguage = 1\n") == -1, "toml: the key in another section does not count");
  ck(UiRestartHost("[ui]\n  restart_host = true # on\n[oop]\nplugins = [\"atlas-oop.dll\"]\n") == 1, "toml: indented, comment after");
  ck(UiRestartHost("[ui_extra]\nrestart_host = true\n") == -1, "toml: [ui_extra] is not [ui]");
  ck(UiRestartHost("") == -1, "toml: empty file: missing");
  Log("oop D2 self-check: %s (%d checks, %d failed)", fails ? "FAIL" : "PASS", checks, fails);
}
// rundll32 atlas.asi,AtlasSelfCheckOopD6: the D6 wait on its own (docs/052 §4.2). "No report" is the 0.3.20 hang: the wait
// runs to its end with one line per beat and an end line; a report ends it at once; a verdict forced meanwhile too.
static DWORD WINAPI LateReport(LPVOID ms) { Sleep((DWORD)(DWORD_PTR)ms); AtlasOopScriptGate(0); return 0; }
static void D6SelfCheck() {
  int checks = 0, fails = 0;
  if (!g_log[0]) {
    HMODULE m = NULL; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&D6Wait, &m);
    DWORD n = GetModuleFileNameW(m, g_log, MAX_PATH); while (n && g_log[n - 1] != L'\\') n--; g_log[n] = 0; wcscat(g_log, L"atlas.log");
  }
  auto ck = [&](bool ok, const char* what) { checks++; if (!ok) { fails++; Log("oop D6 self-check: FAIL %s", what); } };
  auto lines = [&](const char* needle) {  // count of lines in atlas.log holding needle
    HANDLE f = CreateFileW(g_log, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return -1;
    static char buf[1 << 20]; DWORD got = 0; ReadFile(f, buf, sizeof buf - 1, &got, NULL); CloseHandle(f); buf[got] = 0;
    int k = 0; for (const char* p = buf; (p = strstr(p, needle)) != NULL; p++) k++;
    return k;
  };
  const LONG st0 = g_state, sg0 = g_scriptGate;
  DWORD took = 0;
  const int beats0 = lines("D6 waiting for the script half"), none0 = lines(": no report in time");
  g_state = kOopGate; g_scriptGate = -1;
  ck(D6Wait(400, 10, 150, &took) == -1 && took >= 400 && took < 1000, "no report (the 0.3.20 hang): the wait runs to its end");
  ck(lines("D6 waiting for the script half") - beats0 == 2, "no report: one line per beat while waiting (150 and 300 ms)");
  ck(lines(": no report in time") - none0 == 1, "no report: one end line");
  g_scriptGate = -1;
  HANDLE t = CreateThread(NULL, 0, LateReport, (LPVOID)(DWORD_PTR)100, 0, NULL);
  ck(D6Wait(5000, 10, 60000, &took) == 0 && took >= 80 && took < 2000, "a report before any world ends the wait at once (no world load needed)");
  if (t) { WaitForSingleObject(t, 5000); CloseHandle(t); }
  ck(lines("the script half reported the save bracket live") >= 1, "report: end line names the pass");
  g_scriptGate = 2;
  ck(D6Wait(5000, 10, 60000, &took) == 2 && took == 0, "a refusal reported at script load ends it at once");
  g_scriptGate = -1; g_state = kOopStoodDown;
  ck(D6Wait(5000, 10, 60000, &took) == -1 && took == 0 && lines("the gate was decided meanwhile") >= 1, "a verdict forced by the world load ends it at once");
  g_state = st0; g_scriptGate = sg0;
  Log("oop D6 self-check: %s (%d checks, %d failed)", fails ? "FAIL" : "PASS", checks, fails);
}
#pragma comment(linker, "/EXPORT:AtlasSelfCheckOopD6=_AtlasSelfCheckOopD6@16")
extern "C" void CALLBACK AtlasSelfCheckOopD6(HWND, HINSTANCE, LPSTR, int) { D6SelfCheck(); }
#pragma comment(linker, "/EXPORT:AtlasSelfCheckOopD2=_AtlasSelfCheckOopD2@16")
extern "C" void CALLBACK AtlasSelfCheckOopD2(HWND, HINSTANCE, LPSTR, int) { D2SelfCheck(); }
