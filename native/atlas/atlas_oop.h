// The Atlas region store protocol (docs/025 §4.3): service 'ATLS' of a plugin in Apex Radiance's restart host.
// Shared by the x86 client (oop.cpp in atlas.asi) and the x64 plugin (native/atlas-oop/plugin.cpp): fixed-width
// fields only, one layout for both builds (checked below). The game always calls; the host never initiates.
#pragma once
#include <stdint.h>

static const uint32_t kAtlsTag = 0x534C5441;       // 'ATLS'
static const uint32_t kAtlasOopProto = 6;          // bump on any change below (2: Hello carries the page root, Forget all, erased; 3: terrain store ops 9-15; 4: paint ops 16-18;
                                                   // 5: far description store ops 19-27; 6: long-route tile store ops 28-33, docs/046 LR-2 / LR-4)
static const uint32_t kAtlasOopPluginVersion = 5;  // 2: terrain copy store (protocol 3, docs/044); 3: paint block store (protocol 4, docs/044 TP-6);
                                                   // 4: far description store (protocol 5, docs/045 §3.8); 5: long-route tiles and tile graph (protocol 6)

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
  // Far description store (docs/045 §3.8, fardesc.cpp): records of one game key in host memory, written behind to
  // fd\<key16>\host\ on the plugin's fd thread. The host writes host\ folders only; the game side promotes
  // host\ to save\ after Commit. Every op takes AoFdIn
  // and needs FdHello first (not the page Hello); an op whose epoch is not the current Begin's fails.
  kAoFdHello = 19,   // AoFdHelloIn -> AoFdHelloOut; ends a stand-down
  kAoFdBegin = 20,   // AoFdIn (epoch, key) -> nothing; drops any other store, then on the fd thread: host\ = save\ (read only), load (poll FdStatus)
  kAoFdStatus = 21,  // AoFdIn (epoch ignored) -> AoFdStatus + fd key log lines (NUL-terminated, back to back)
  kAoFdPut = 22,     // AoFdIn (key, group, total, offset) + bytes -> AoFdAck; the record goes in on its last chunk (seq != 0)
  kAoFdGet = 23,     // AoFdIn (key, group, offset) -> AoFdGetOut + up to one payload of the record
  kAoFdDrop = 24,    // AoFdIn (key, group) -> AoFdAck
  kAoFdList = 25,    // AoFdIn (key, offset = first row) -> AoFdListOut + rows AoFdRow[n]
  kAoFdCommit = 26,  // AoFdIn (key = from, group = to) -> nothing; on the fd thread: flush to host\, Save As copy to the new key's host\ (poll FdStatus)
  kAoFdQuit = 27,    // AoFdIn (arg 1: stand down until the next FdHello) -> nothing; drops the store from memory (world quit, fallback)
  // Long-route tile store and tile graph (docs/046 LR-2, LR-4; tile format LRT1 in tools/lr-cut.ts): routing tiles of
  // 512 m that left the live window (or were cut offline), and the coarse route over them. Keyed by world tile (tx, tz).
  kAoLrPut = 28,     // AoLrPutIn + bytes (one piece of a tile; offset 0 starts it) -> AoLrAck; the tile goes in on its last piece
  kAoLrLoad = 29,    // wchar_t path[kAoPath] of an LRS1 store under the page root -> nothing; read on the plugin's thread (poll LrStatus)
  kAoLrStatus = 30,  // nothing -> AoLrStatus
  kAoLrRoute = 31,   // AoLrRouteIn -> AoLrRouteOut + AoLrHop[count]
  kAoLrDrop = 32,    // AoLrKey -> nothing; arg 1: every tile (world quit drops them too, through Forget all)
  kAoLrGet = 33,     // AoLrGetIn -> AoLrGetOut + up to one payload of the tile's bytes from offset (LR-3's enter reads a tile back)
  kAoLastOp = kAoLrGet,   // the highest op this header defines; a merge that adds ops moves it
};

// Protocol and op registry (F23, docs/030 G-639, docs/025 §4.3.1): one number per store, given out on main so branches
// cannot collide and a merge cannot roll the protocol back. Protocol numbers only grow; each store keeps its ops and its
// plugin version whichever branch merges first. Predictive streaming has no protocol, op or plugin number.
//   store                 protocol  ops     plugin version
//   region pages          1-2       0-8     1
//   tile pager            3-4       9-18    2-3   (on main)
//   far description       5         19-27   4     (on main 0.3.18)
//   long route            6         28-33   5     (on main 0.3.18)
static const uint32_t kAoProtoTilePager = 4, kAoProtoFarDesc = 5, kAoProtoLongRoute = 6;
static const uint32_t kAoFarDescFirst = 19, kAoFarDescLast = 27, kAoLongRouteFirst = 28, kAoLongRouteLast = 33;
static const uint32_t kAoPluginFarDesc = 4, kAoPluginLongRoute = 5;
// the protocol covers every op range this header holds: a merge that brings long-route ops with protocol 5, or far
// description ops with protocol 4, does not compile
static_assert(kAtlasOopProto >= ((uint32_t)kAoLastOp >= kAoLongRouteFirst ? kAoProtoLongRoute : (uint32_t)kAoLastOp >= kAoFarDescFirst ? kAoProtoFarDesc : kAoProtoTilePager),
              "atlas oop: protocol older than the ops it holds (registry above)");
static_assert((uint32_t)kAoLastOp <= kAoLongRouteLast && kAoPaintForget + 1 == kAoFarDescFirst && kAoFarDescLast + 1 == kAoLongRouteFirst, "atlas oop: op ranges overlap or a gap moved (registry above)");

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
// Far description store (protocol 5). key: the game guid (the 16 hex digits of the folder name); group: the record id.
enum AoFdState : uint32_t { kAoFdNone = 0, kAoFdLoading, kAoFdReady, kAoFdCommitting, kAoFdBad, kAoFdStoodDown };
// fdRoot: ...\ts3native\atlas\fd\ with a trailing backslash; the plugin writes only below its final path
struct AoFdHelloIn { uint32_t proto, verbose, reserved[2]; wchar_t fdRoot[kAoPath]; };
// session: this host's folder under host\ ("<host pid 8 hex>-<its creation time 16 hex>-<start counter 8 hex>"); every
// host process writes only its own session folder, so an old host still alive after Apex relaunched the game cannot
// touch the new one. Begin removes the session folders of the key whose owner process is gone.
static const uint32_t kAoFdSession = 40;
struct AoFdHelloOut { uint32_t proto, pluginVersion, rootOk, reserved; wchar_t session[kAoFdSession]; };
struct AoFdIn { uint32_t epoch, arg; uint64_t key, group; uint32_t total, offset; };
struct AoFdAck { uint64_t seq, durable; };      // seq: this op's number (0: a Put chunk short of the end); durable: every op <= it is on disk
struct AoFdGetOut { uint32_t found, total; uint64_t seq; };
struct AoFdListOut { uint32_t total, n; uint64_t bytes; };
struct AoFdRow { uint64_t group; uint32_t bytes, reserved; };
struct AoFdStatus {
  uint32_t state, epoch, records, commits;      // commits: finished Commit jobs since FdHello
  uint64_t key, bytes, seq, durable;            // bytes: every record held; seq: the last op; durable: as AoFdAck
  int32_t beginRc, commitRc;                    // Begin: records or -(step); Commit: 0 or the file store's step code
  uint32_t writes, writeErrors, worstWriteUs, worstJobMs;
  uint64_t largestGroup;
  uint32_t largestBytes, lines, suppressed, dropped;
  uint32_t busy, reserved;                      // busy: the fd thread is at work (a file may still be written)
};
static const uint32_t kAoFdMaxRecord = 8u << 20;  // FarDescCore.kMaxRecordBytes

static_assert(sizeof(AoFdHelloIn) == 16 + kAoPath * 2 && sizeof(AoFdHelloOut) == 16 + kAoFdSession * 2 && sizeof(AoFdIn) == 32 && sizeof(AoFdAck) == 16, "atlas oop: one layout for x86 and x64");
static_assert(sizeof(AoFdGetOut) == 16 && sizeof(AoFdListOut) == 16 && sizeof(AoFdRow) == 16 && sizeof(AoFdStatus) == 104, "atlas oop: one layout for x86 and x64");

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
