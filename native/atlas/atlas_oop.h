// The Atlas region store protocol (docs/025 §4.3): service 'ATLS' of a plugin in Apex Radiance's restart host.
// Shared by the x86 client (oop.cpp in atlas.asi) and the x64 plugin (native/atlas-oop/plugin.cpp): fixed-width
// fields only, one layout for both builds (checked below). The game always calls; the host never initiates.
#pragma once
#include <stdint.h>

static const uint32_t kAtlsTag = 0x534C5441;       // 'ATLS'
static const uint32_t kAtlasOopProto = 6;          // bump on any change below (2: Hello carries the page root, Forget all, erased; 3: terrain store ops 9-15; 4: paint ops 16-18;
                                                   // 5: far description store ops 19-27, feature/far-desc-host-1127; 6: long-route tile store ops 28-33, docs/046 LR-2 / LR-4)
static const uint32_t kAtlasOopPluginVersion = 5;   // 2: terrain copy store (protocol 3, docs/044); 3: paint block store (protocol 4, docs/044 TP-6);
                                                   // 4: far description store (protocol 5); 5: long-route tiles and tile graph (protocol 6)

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
  // Terrain optimizer copy store (docs/044 TP-2): the host owns the N x N copy, the game fetches 64 x 64 tiles.
  kAoTerBegin = 9,      // AoTerBegin -> nothing; drops the previous copy, sizes the height buffer
  kAoTerPut = 10,       // AoTerPut + rows * count * 2 bytes of heights -> nothing
  kAoTerBuild = 11,     // uint32 gen -> nothing; needs every row Put; builds on the host's terrain thread (poll TerStatus)
  kAoTerStatus = 12,    // nothing -> AoTerStatus (build and threshold state, last threshold answer, counters)
  kAoTerTiles = 13,     // AoTerTilesIn + uint32 keys[count] (tz << 16 | tx) -> count tiles of kAoTile bytes, back to back
  kAoTerThreshold = 14, // AoTerThrIn -> nothing; runs on the terrain thread, answer in AoTerStatus.thr
  kAoTerEnd = 15,       // uint32 gen -> nothing; frees the copy (unload, quit, stand-down)
  // Paint block store (docs/044 TP-6): the 256-byte paint blocks of one map, keyed layer << 24 | tile.
  kAoPaintPut = 16,     // AoPaintIn + count x (uint32 key, 256 bytes) -> uint32 blocks held; a new gen drops the old map
  kAoPaintGet = 17,     // AoPaintIn + uint32 keys[count] -> count x 256 bytes; fails unless every key is held
  kAoPaintForget = 18,  // AoPaintIn (count 0) -> nothing; frees the map of that gen
  // 19-27: far description store (feature/far-desc-host-1127, protocol 5); never reuse them here.
  // Long-route tile store and tile graph (docs/046 LR-2, LR-4; tile format LRT1 in tools/lr-cut.ts): routing tiles of
  // 512 m that left the live window (or were cut offline), and the coarse route over them. Keyed by world tile (tx, tz).
  kAoLrPut = 28,     // AoLrPutIn + bytes (one piece of a tile; offset 0 starts it) -> AoLrAck; the tile goes in on its last piece
  kAoLrLoad = 29,    // wchar_t path[kAoPath] of an LRS1 store under the page root -> nothing; read on the plugin's thread (poll LrStatus)
  kAoLrStatus = 30,  // nothing -> AoLrStatus
  kAoLrRoute = 31,   // AoLrRouteIn -> AoLrRouteOut + AoLrHop[count]
  kAoLrDrop = 32,    // AoLrKey -> nothing; arg 1: every tile (world quit drops them too, through Forget all)
  kAoLrGet = 33,     // AoLrGetIn -> AoLrGetOut + up to one payload of the tile's bytes from offset (LR-3's enter reads a tile back)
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

// Terrain store (docs/044). One copy at a time, keyed by the game's generation number.
static const uint32_t kAoTileSide = 64, kAoTile = kAoTileSide * kAoTileSide * 4;
enum AoTerState : uint32_t { kAoTerNone = 0, kAoTerLoading, kAoTerBuilding, kAoTerReady, kAoTerBad };
struct AoTerBegin { uint32_t gen, k, n, count, flag, reserved; };
struct AoTerPut { uint32_t gen, row0, rows, reserved; };
struct AoTerTilesIn { uint32_t gen, count; };
struct AoTerThrIn { uint32_t gen, seq, budget, cs, cap, reserved; };
struct AoTerThr { uint32_t thr, levels, tris, splits, cs, chunk, x0, z0; };  // the optimizer fields 0xC88B30 leaves
struct AoTerStatus {
  uint32_t state, gen, buildMs, thrSeq;  // thrSeq: the seq of the last finished threshold (0: none yet)
  AoTerThr thr;
  uint32_t thrMs, tilesServed, hostMb, reserved;
};

static_assert(sizeof(AoKey) == 16 && sizeof(AoPage) == 16 + kAoPath * 2 && sizeof(AoFetchIn) == 24, "atlas oop: one layout for x86 and x64");
static_assert(sizeof(AoVerifyIn) == sizeof(AoPage) + 24 && sizeof(AoStatus) == 40 && sizeof(AoDrain) == 80 && sizeof(AoHelloIn) == 24 + kAoPath * 2, "atlas oop: one layout for x86 and x64");
// Paint store (docs/044 TP-6). One map at a time, keyed by the game's generation number.
struct AoPaintIn { uint32_t gen, count; };
static const uint32_t kAoPaintRec = 4 + 256;

static_assert(sizeof(AoPaintIn) == 8, "atlas oop: one layout for x86 and x64");
static_assert(sizeof(AoTerBegin) == 24 && sizeof(AoTerPut) == 16 && sizeof(AoTerThrIn) == 24 && sizeof(AoTerThr) == 32 && sizeof(AoTerStatus) == 64, "atlas oop: one layout for x86 and x64");

// Long-route tile store (docs/046 LR-2, LR-4). World tiles of 16 x 16 chunks (512 m); positions in world metres.
static const uint32_t kLrTileMagic = 0x3154524C, kLrStoreMagic = 0x3153524C, kLrHead = 32, kLrLink = 12, kLrSide = 16;
enum AoLrMode : uint32_t { kLrWalk = 0, kLrCar = 1, kLrModes = 2 };
enum AoLrState : uint32_t { kLrNone = 0, kLrLoading, kLrReady, kLrBad };
enum AoLrFound : uint32_t { kLrNoRoute = 0, kLrPath, kLrDirect, kLrNoTile, kLrNoWaypoint, kLrCapped, kLrBadMode };
struct AoLrPutIn { int32_t tx, tz; uint32_t epoch, total, offset, reserved; };
struct AoLrAck { uint32_t state, hash, tiles, reason; };       // state 1: piece taken, 2: tile stored (hash = its FNV-1a), 0: refused
struct AoLrKey { int32_t tx, tz; };
struct AoLrStatus { uint32_t state, tiles, entrances[kLrModes], loadMs, loaded, bad, queries, worstQueryUs, hostMb; };
struct AoLrRouteIn { uint32_t mode, maxHops; float sx, sz, gx, gz; };
struct AoLrRouteOut { uint32_t found, count, expanded, us; float cost; uint32_t reserved; };
struct AoLrHop { int32_t tx, tz; float x, z; };              // an entrance on the way, in order
struct AoLrGetIn { int32_t tx, tz; uint32_t offset, reserved; };
struct AoLrGetOut { uint32_t total, hash, epoch, count; };    // count: bytes that follow; total 0: no such tile
static_assert(sizeof(AoLrPutIn) == 24 && sizeof(AoLrAck) == 16 && sizeof(AoLrKey) == 8 && sizeof(AoLrStatus) == 40, "atlas oop: one layout for x86 and x64");
static_assert(sizeof(AoLrRouteIn) == 24 && sizeof(AoLrRouteOut) == 24 && sizeof(AoLrHop) == 16, "atlas oop: one layout for x86 and x64");
static_assert(sizeof(AoLrGetIn) == 16 && sizeof(AoLrGetOut) == 16, "atlas oop: one layout for x86 and x64");
