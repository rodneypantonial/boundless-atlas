// The Atlas region store protocol (docs/025 §4.3): service 'ATLS' of a plugin in Apex Radiance's restart host.
// Shared by the x86 client (oop.cpp in atlas.asi) and the x64 plugin (native/atlas-oop/plugin.cpp): fixed-width
// fields only, one layout for both builds (checked below). The game always calls; the host never initiates.
#pragma once
#include <stdint.h>

static const uint32_t kAtlsTag = 0x534C5441;       // 'ATLS'
static const uint32_t kAtlasOopProto = 2;          // bump on any change below (2: Hello carries the page root, Forget all, erased)
static const uint32_t kAtlasOopPluginVersion = 1;

enum AtlasOp : uint32_t {
  kAoHello = 0,    // AoHelloIn -> AoHelloOut
  kAoPrepare = 1,  // AoPrepareIn + AoPage[count] -> uint32 accepted (read, check, decode on the plugin's thread)
  kAoStatus = 2,   // AoKey -> AoStatus
  kAoFetch = 3,    // AoFetchIn -> up to one payload of the decoded buffer
  kAoRelease = 4,  // AoKey -> nothing (drops the decoded buffers of that page)
  kAoVerify = 5,   // AoVerifyIn + uint64 ids[idCount] -> uint32 accepted; the result comes back in AoStatus.verify
  kAoForget = 6,   // AoKey with gen = 0: every generation of the lot; else that one; lotId 0: every entry (world quit)
  kAoLiveIds = 7,  // arg 0: replace, 1: append; uint64 ids[] (sorted or not) -> uint32 snapshot size
  kAoDrain = 8,    // nothing -> AoDrain + key log lines (NUL-terminated, back to back); also the client's liveness ping
};

// Why a page is bad (AoStatus.reason, AoStatus.verifyReason). Text: AoReasonText.
enum AoReason : uint32_t {
  kAoOk = 0, kAoNoHello, kAoPathRefused, kAoOpen, kAoRead, kAoHeader, kAoName, kAoLengthCrc, kAoNoObjects,
  kAoNoScript, kAoDecode, kAoExpected, kAoMemory, kAoTimeout, kAoHostLost, kAoReasons
};
static inline const char* AoReasonText(uint32_t r) {
  static const char* const k[] = { "ok", "no hello", "path refused", "open", "read", "header", "name differs from header",
    "length or crc", "no object list", "no script stream", "decode", "differs from the game's page-out", "out of memory",
    "verify timeout", "host lost" };
  return r < kAoReasons ? k[r] : "unknown";
}

static const uint32_t kAoPath = 260;

enum AoPageState : uint32_t { kAoUnknown = 0, kAoQueued, kAoReady, kAoBad };
enum AoVerifyState : uint32_t { kAoVerifyNone = 0, kAoVerifyPending, kAoVerifyGood, kAoVerifyBad };
enum AoBuffer : uint32_t { kAoObjects = 0, kAoScript = 1, kAoTable = 2, kAoBuffers = 3 };


// lwRoot: the page root (...\ts3native\lw\ with a trailing backslash); the plugin only reads files whose final path
// (GetFinalPathNameByHandleW) lies under the final path of this root: no reparse point below it is followed.
struct AoHelloIn { uint32_t proto, pageFormat, pageCoreHash, linkStamp, verbose, reserved; wchar_t lwRoot[kAoPath]; };
struct AoHelloOut { uint32_t proto, pageFormat, pageCoreHash, pluginVersion; };
struct AoKey { uint64_t lotId; uint32_t gen, reserved; };
// path: the full path of <lotid16>-<gen8>.page under ...\ts3native\lw\ (the header is path + ".hdr")
struct AoPage { uint64_t lotId; uint32_t gen, reserved; wchar_t path[kAoPath]; };
struct AoPrepareIn { uint32_t count, reserved; };
struct AoFetchIn { uint64_t lotId; uint32_t gen, buffer, offset, reserved; };
// The game's view of the page it just wrote; the plugin re-reads the files and compares. ids: the lot's object ids
// (kept for the id pre-check of a later Prepare of that page, this session only).
struct AoVerifyIn { AoPage page; uint32_t pkgLength, pkgCrc, objectCount, censusHash, idCount, reserved; };
struct AoStatus {
  uint32_t state, reason;          // AoPageState, AoReason
  uint32_t size[kAoBuffers];       // decoded bytes of each buffer when ready
  uint32_t resources;              // package resource count (the AsyncLoader key list length)
  int32_t idHits;                  // ids of this page found in the live snapshot; -1: the page's ids are unknown
  uint32_t verify, verifyReason;   // AoVerifyState, AoReason
  uint32_t pkgCrc;
};
// Counters of the plugin since Hello; the lines after it are the key log lines queued since the last drain.
struct AoDrain {
  uint32_t calls, errors, jobs, bad, verified, suppressed, lines, dropped;
  uint64_t bytesIn, bytesOut, bytesRead;
  uint32_t worstCallUs, worstJobUs, cacheMb, cachePages;
  uint32_t erased, reserved;       // cache entries erased by Forget / Release since Hello
};

static_assert(sizeof(AoKey) == 16 && sizeof(AoPage) == 16 + kAoPath * 2 && sizeof(AoFetchIn) == 24, "atlas oop: one layout for x86 and x64");
static_assert(sizeof(AoVerifyIn) == sizeof(AoPage) + 24 && sizeof(AoStatus) == 40 && sizeof(AoDrain) == 80 && sizeof(AoHelloIn) == 24 + kAoPath * 2, "atlas oop: one layout for x86 and x64");
