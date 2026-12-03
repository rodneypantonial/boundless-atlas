// Game editions and per-edition sites (docs/034, docs/059). Sources keep Steam 1.67 addresses (review stays against the
// Steam disassembly); every use of a game address goes through AtlasAddr, which on Steam 1.67 (and on any other host,
// where every feature stands down before it touches the game) returns the address unchanged, and on EA app 1.69.47 reads
// kAtlasEa169 (sites-ea169.h, 0 = no EA site). Shapes are compared with AtlasShapeCmp: on Steam exactly memcmp at the
// address; on EA the same Steam bytes at the mapped address, with absolute dwords and rel32 targets passed through the
// table (no EA bytes in the sources). Before a feature installs on EA it runs its gate (AtlasGate*): every site of its
// tag resolved, every shape equal, every inferred (how 4) site of its tag inside a passing shape; else one line
// "atlas: <feature> stands down on EA 1.69: <site/shape> <reason>" and nothing is installed.
#pragma once
#include <windows.h>

enum { kAtlasEdNone = 0, kAtlasEdSteam167 = 1, kAtlasEdEa169 = 2 };
// Self-checks on fake memory: AtlasEdition() reads Steam 1.67 on this thread while a scope is open, so their buffers are
// not looked up in the EA table (loader A "byte shape compare" failed in an EA game, 2026-11-27). Other threads keep the
// real edition.
void AtlasSyntheticEnter(); void AtlasSyntheticLeave();
struct AtlasSyntheticScope { AtlasSyntheticScope() { AtlasSyntheticEnter(); } ~AtlasSyntheticScope() { AtlasSyntheticLeave(); } };
int AtlasEdition();             // from the exe's link stamp (+ SizeOfImage): Steam 0x52DEC247, EA 0x6707155C
const char* AtlasEditionName(); // "Steam 1.67", "EA 1.69", "unknown"
DWORD AtlasImageSize();         // the game image size the code checks ranges against (Steam 0xE5A000 as before)
DWORD AtlasAddr(DWORD steam);   // see above
#define ATLAS_A(x) AtlasAddr(x)

// 0 when the n bytes of the Steam shape `want` (Steam address steamSite + off) are at the edition's address, else
// nonzero (also when unreadable or the site has no EA row).
int AtlasShapeCmp(DWORD steamSite, int off, const void* want, size_t n);
// When the shape matches, copies the live bytes (the edition's form of `want`) to out and returns true. Code that writes
// expected bytes back (rollback, restore) writes these on EA, never the Steam bytes.
bool AtlasShapeLive(DWORD steamSite, int off, const void* want, size_t n, void* out);

// Feature tag bits (tools/ea169-sites.ts TAGS, the json "feature" field).
enum {
  kAtlasTagP1 = 1 << 0, kAtlasTagRebase = 1 << 1, kAtlasTagW8192 = 1 << 2, kAtlasTagHeight = 1 << 3, kAtlasTagTerrain = 1 << 4,
  kAtlasTagBorn = 1 << 5, kAtlasTagPhysics = 1 << 6, kAtlasTagCore = 1 << 7, kAtlasTagHouseboat = 1 << 8, kAtlasTagRings = 1 << 9,
  kAtlasTagLongRoute = 1 << 10, kAtlasTagSea = 1 << 11, kAtlasTagPaint = 1 << 12, kAtlasTagLoaderA = 1 << 13, kAtlasTagOop = 1 << 14
};

// Gate of one feature: Begin, then every shape and site the feature checks or uses, then End (logs; true = may install).
// Only these calls read the game (through the offline image in AtlasSelfCheckEa169), so a gate can run without the game.
struct AtlasGate {
  const char* feature; unsigned mask;
  int shapes, shapesOk, sites, sitesOk;
  char first[200];
  DWORD okLo[128], okHi[128]; int nOk;  // passing shape ranges (Steam), for the inferred-site rule
};
void AtlasGateBegin(AtlasGate* g, const char* feature, unsigned tagMask);
void AtlasGateShape(AtlasGate* g, DWORD steamSite, int off, const void* want, size_t n, const char* what);
void AtlasGateSite(AtlasGate* g, DWORD steamSite, const char* what);
bool AtlasGateEnd(AtlasGate* g);
