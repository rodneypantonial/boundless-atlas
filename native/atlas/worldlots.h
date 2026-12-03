// The lots of EA's world tree, shared by every atlas.asi file that needs them (pagedlots.cpp, rebase.cpp).
// EA's world list WM+0x9C..+0xA0 (WM = [0x11ECBC4], Steam 1.67) is a tree, not a list of lots [verified 1.67]: the factory
// 0xC64420 builds type 1 (lot, vtable 0x1065268, "Lot/ObjMgr - Lot") and type 2 (layer, vtable 0x10641B0, "Lot/ObjMgr -
// Layer"); a layer's children are the pointer vector +0xA0..+0xA4 (child count 0xAA93C0, child i 0xAA9190), and EA's own
// lot list rebuild 0xC68680 walks every top node through 0xC66700: type 1 = a lot, else recurse into the children.
// Sunset Valley's 32 top nodes are all layers (2026-11-27 diag: their ids are no lot's), so a top-level-only walk finds
// no lot. Every walk of WM+0x9C goes through AtlasCollectLots; tools/world-list-scan.ts fails on any other.
#pragma once
#include <windows.h>
#include <string.h>
#include "atlas_mem.h"
#include "atlas_sites.h"

// per edition (sites-ea169.h); inside a self-check scope these read the Steam values its fakes carry
#define kAtlasLotVtable ATLAS_A(0x01065268)
#define kAtlasLayerVtable ATLAS_A(0x010641B0)
static const int kAtlasMaxLots = 4096;

#define AWL_RD(a) (*(volatile DWORD*)(DWORD_PTR)(a))

// Every type-1 lot (vtable lotVt, readable 0x3C0) under the node vector [b, e). Writes the first cap into out (out may be
// NULL to count); returns the total. *layers counts the layer nodes walked, *other the nodes of neither kind (both may be NULL).
static int AtlasCollectLots(DWORD b, DWORD e, DWORD lotVt, DWORD* out, int cap, int* layers, int* other, int depth = 0) {
  if (!b || e < b || ((e - b) & 3) || (e - b) > 0x40000 || depth > 16 || !AtlasReadable(b, e - b)) return 0;
  int n = 0;
  for (DWORD p = b; p < e; p += 4) {
    const DWORD node = AWL_RD(p);
    if (!node || !AtlasReadable(node, 4)) { if (other) (*other)++; continue; }
    const DWORD vt = AWL_RD(node);
    if (vt == lotVt) { if (AtlasReadable(node, 0x3C0)) { if (out && n < cap) out[n] = node; n++; } }
    else if (vt == kAtlasLayerVtable && AtlasReadable(node, 0xB8)) {
      if (layers) (*layers)++;
      n += AtlasCollectLots(AWL_RD(node + 0xA0), AWL_RD(node + 0xA4), lotVt, out ? out + (n < cap ? n : cap) : NULL, n < cap ? cap - n : 0, layers, other, depth + 1);
    }
    else if (other) (*other)++;
  }
  return n;
}

// self-check: a fake tree (layer with a lot and a nested layer with a lot, a top lot, an unknown node, a null slot); it
// fails on a top-level-only walk
static bool AtlasLotTreeCheck() {
  static __declspec(align(16)) BYTE mem[6][0x400]; memset(mem, 0, sizeof mem);
  const DWORD lotA = (DWORD)(DWORD_PTR)mem[0], lotB = (DWORD)(DWORD_PTR)mem[1], lotC = (DWORD)(DWORD_PTR)mem[2];
  const DWORD lay1 = (DWORD)(DWORD_PTR)mem[3], lay2 = (DWORD)(DWORD_PTR)mem[4], unk = (DWORD)(DWORD_PTR)mem[5];
  static DWORD top[4], kids1[2], kids2[1];
  AWL_RD(lotA) = AWL_RD(lotB) = AWL_RD(lotC) = kAtlasLotVtable; AWL_RD(lay1) = AWL_RD(lay2) = kAtlasLayerVtable; AWL_RD(unk) = 0x01079D68;
  kids2[0] = lotC; kids1[0] = lotB; kids1[1] = lay2;
  AWL_RD(lay1 + 0xA0) = (DWORD)(DWORD_PTR)kids1; AWL_RD(lay1 + 0xA4) = (DWORD)(DWORD_PTR)(kids1 + 2);
  AWL_RD(lay2 + 0xA0) = (DWORD)(DWORD_PTR)kids2; AWL_RD(lay2 + 0xA4) = (DWORD)(DWORD_PTR)(kids2 + 1);
  top[0] = lay1; top[1] = lotA; top[2] = unk; top[3] = 0;
  const DWORD b = (DWORD)(DWORD_PTR)top, e = b + sizeof top;
  DWORD got[8] = {}; int layers = 0, other = 0;
  const int n = AtlasCollectLots(b, e, kAtlasLotVtable, got, 8, &layers, &other);
  DWORD two[2] = {}; const int nCap = AtlasCollectLots(b, e, kAtlasLotVtable, two, 2, NULL, NULL);
  return n == 3 && layers == 2 && other == 2 && got[0] == lotB && got[1] == lotC && got[2] == lotA
      && AtlasCollectLots(b, e, kAtlasLotVtable, NULL, 0, NULL, NULL) == 3 && nCap == 3 && two[0] == lotB && two[1] == lotC;
}
