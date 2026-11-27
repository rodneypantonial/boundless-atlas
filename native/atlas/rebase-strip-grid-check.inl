// R-9 grid half offline self-check (included by rebase.cpp after rebase-strip-check.inl): fake TerrainData tables
// (descriptor records, type map with detail blocks, one blend layer with weight and block tiles) for a live window whose
// entered strip holds wrapped content, a scratch region TD and a reference TD built at the shifted origin. The move must
// make the strip hash as the reference, the undo must give back both TDs bit for bit, and the shape checks refuse.

struct GFake { BYTE* arena; size_t used, cap; DWORD td, owner; int gm, shift; };
static DWORD GAlloc(GFake& f, size_t n) { n = (n + 15) & ~(size_t)15; if (f.used + n > f.cap) return 0; DWORD p = A32(f.arena + f.used); f.used += n; return p; }
static bool GJunk(int bx, int junk) { return junk && bx >= 768 && bx < 1024; }
// content is a function of the global position (table position + shift); junk: x in [768, 1024) holds other content
static void GFakeBuild(GFake& f, int gm, int shift, int junk) {
  f.cap = 6u << 20; f.arena = (BYTE*)TtZ(f.cap); f.used = 0; f.gm = gm; f.shift = shift;
  const int c = gm / 256, n = c * c, k = gm / 4, tw = gm / 16;
  const DWORD td = GAlloc(f, 0xD4); f.td = td;
  RD(td) = 0x01076B0C; RD(td + 0x10) = 7; RD(td + 0x34) = 0x1000; RD(td + 0x38) = 1; RD(td + 0xCC) = c; RD(td + 0xD0) = c;
  const DWORD pal = GAlloc(f, 8); RD(pal) = 0x11223344; RD(pal + 4) = 0x55667788; RD(td + 0x44) = pal; RD(td + 0x48) = pal + 8;
  const DWORD desc = GAlloc(f, 0x70 * n), grid = GAlloc(f, 4 * n);
  RD(td + 0xAC) = desc; RD(td + 0xB0) = desc + 0x70 * n; RD(td + 0xBC) = grid; RD(td + 0xC0) = grid + 4 * n;
  f.owner = GAlloc(f, 0x1B0); const DWORD vec = GAlloc(f, 4 * n);
  RD(f.owner) = kCellOwnerVt; RD(f.owner + 0x64) = td; RD(f.owner + 0xB0) = vec; RD(f.owner + 0xB4) = vec + 4 * n; RD(f.owner + 0xC0) = c; RD(f.owner + 0xC4) = c;
  for (int i = 0; i < n; i++) {
    const int x = 256 * (i % c), z = 256 * (i / c), gx = x + shift; const bool j = GJunk(x, junk);
    const DWORD d = desc + 0x70 * i, ids = GAlloc(f, 4), cl = GAlloc(f, 0x140);
    RD(grid + 4 * i) = d; RD(vec + 4 * i) = cl; RD(cl + 4) = x; RD(cl + 8) = z;
    RD(d) = x; RD(d + 4) = z; RD(d + 8) = RD(d + 0xC) = 256; RF(d + 0x10) = (float)(x + 128); RF(d + 0x14) = (float)(z + 128);
    RD(ids) = j ? 0xEEEEEEEE : (DWORD)(gx * 3 + z); RD(d + 0x3C) = ids; RD(d + 0x40) = ids + 4; RD(d + 0x44) = ids + 4;
    *(BYTE*)(DWORD_PTR)(d + 0x4C) = (BYTE)(j ? 0xEE : gx / 256); RD(d + 0x5C) = j ? 9 : (DWORD)(gx / 256 + z / 256);
    if (!j) { RF(d + 0x10) = (float)(x + 128) + 0.5f * (float)(gx / 256); }   // header float that depends on the source
  }
  // type map: detail blocks where (global bx + bz) % 3 == 0 (junk: every other block)
  const DWORD ti = GAlloc(f, 4 * k * k), tu = GAlloc(f, k * k);
  int nd = 0; for (int b = 0; b < k * k; b++) { const int bx = b % k, bz = b / k, g = bx + shift / 4; nd += GJunk(4 * bx, junk) ? !((bx + bz) & 1) : !((g + bz) % 3); }
  const DWORD det = GAlloc(f, 16 * (nd ? nd : 1)); nd = 0;
  for (int b = 0; b < k * k; b++) {
    const int bx = b % k, bz = b / k, g = bx + shift / 4; const bool j = GJunk(4 * bx, junk);
    *(BYTE*)(DWORD_PTR)(tu + b) = (BYTE)(j ? 0xEE : g * 7 + bz);
    const bool dt = j ? !((bx + bz) & 1) : !((g + bz) % 3);
    if (!dt) { RD(ti + 4 * b) = 0x80000000u; continue; }
    for (int q = 0; q < 16; q++) *(BYTE*)(DWORD_PTR)(det + 16 * nd + q) = (BYTE)(j ? 0xAB ^ (bx + 3 * bz + q) : g * 16 + bz + q);
    RD(ti + 4 * b) = (DWORD)nd++;
  }
  *(BYTE*)(DWORD_PTR)(td + 0xA8) = 1; RD(td + 0x6C) = k; RD(td + 0x64) = gm; RD(td + 0x68) = gm;
  RD(td + 0x74) = tu; RD(td + 0x78) = tu + k * k; RD(td + 0x84) = det; RD(td + 0x88) = det + 16 * nd; RD(td + 0x94) = ti; RD(td + 0x98) = ti + 4 * k * k;
  // blend: one play layer; a block tile where (global tx + tz) % 4 == 0, else a weight
  const DWORD bl = GAlloc(f, 0x88), lv = GAlloc(f, 4), L = GAlloc(f, 8), tiles = GAlloc(f, 4 * tw * tw);
  RD(td + 0x0C) = bl; RD(bl) = 0x01076334; RD(bl + 8) = RD(bl + 0xC) = gm; RD(bl + 0x10) = RD(bl + 0x14) = tw;
  RD(bl + 0x1C) = lv; RD(bl + 0x20) = lv + 4; RD(lv) = L; RD(L) = tiles; RD(L + 4) = tw * tw;
  for (int t = 0; t < tw * tw; t++) {
    const int tx = t % tw, tz = t / tw, g = tx + shift / 16; const bool j = GJunk(16 * tx, junk);
    if (j) { RD(tiles + 4 * t) = 0x11; continue; }
    if ((g + tz) % 4) { RD(tiles + 4 * t) = (DWORD)((g * 3 + tz) & 0xFF); continue; }
    const DWORD blk = GAlloc(f, 0x100); for (int q = 0; q < 0x100; q++) *(BYTE*)(DWORD_PTR)(blk + q) = (BYTE)(g + tz + q);
    RD(tiles + 4 * t) = blk;
  }
}
static DWORD GTables(DWORD td) {   // whole tables, pointers included (the undo gives back the same pointers)
  DWORD h = 2166136261u; const int k = (int)RD(td + 0x6C);
  h = TtFnv(h, RD(td + 0x94), (size_t)4 * k * k); h = TtFnv(h, RD(td + 0x74), (size_t)k * k); h = TtFnv(h, RD(td + 0x84), (size_t)VecBytes(td + 0x84));
  const DWORD bl = RD(td + 0x0C), L = RD(RD(bl + 0x1C)); h = TtFnv(h, RD(L), (size_t)4 * RD(L + 4));
  const int n = (int)(RD(td + 0xCC) * RD(td + 0xD0));
  for (int i = 0; i < n; i++) { const DWORD d = RD(td + 0xAC) + 0x70 * i; h = TtFnv(h, d, 0x70); h = TtFnv(h, RD(d + 0x3C), 4); }
  return h;
}
static void SelfCheckR9Grid() {
  const R9State saved = g_r9; const int sq = g_quiet; g_quiet = 1;
  GFake live, src, ref; memset(&live, 0, sizeof live); memset(&src, 0, sizeof src); memset(&ref, 0, sizeof ref);
  GFakeBuild(live, 1024, 512, 1); GFakeBuild(src, 1024, 1024, 0); GFakeBuild(ref, 1024, 512, 0);
  Chk(live.td && src.td && ref.td && live.used < live.cap, "r9 grid: fakes built");
  memset(&g_r9, 0, sizeof g_r9);
  g_r9.owner = live.owner; g_r9.td = live.td; g_r9.cols = g_r9.rows = 4; g_r9.n = 4;
  R9HCell hc[4];
  for (int i = 0; i < 4; i++) {
    R9Cell& e = g_r9.c[i]; e.slot = 3 + 4 * i; e.x = e.ox = 768; e.z = e.oz = 256 * i; e.sx = 1280; e.sz = 256 * i;
    hc[i].slot = e.slot; hc[i].x = 768; hc[i].z = 256 * i;
  }
  g_r9gTest = 1; g_r9gN = 1; memset(&g_r9g[0], 0, sizeof g_r9g[0]); g_r9g[0].rx = 1; g_r9g[0].rz = 0; g_r9g[0].td = src.td;
  Chk(R9GridOf(1280, 512, 1024) == &g_r9g[0] && !R9GridOf(256, 0, 1024), "r9 grid: region of a source");
  Chk(R9GridShape(src.td, live.td, 1024) == NULL, "r9 grid: matching scratch passes the shape check");
  RD(src.td + 0x34) ^= 1; Chk(R9GridShape(src.td, live.td, 1024) && !strcmp(R9GridShape(src.td, live.td, 1024), "r9-grid-quant"), "r9 grid: other height range refuses r9-grid-quant"); RD(src.td + 0x34) ^= 1;
  RD(RD(src.td + 0x44)) ^= 1; Chk(R9GridShape(src.td, live.td, 1024) && !strcmp(R9GridShape(src.td, live.td, 1024), "r9-grid-palette"), "r9 grid: other palette refuses r9-grid-palette"); RD(RD(src.td + 0x44)) ^= 1;
  Chk(R9GridShape(src.td, live.td, 2048) && !strcmp(R9GridShape(src.td, live.td, 2048), "r9-grid-shape"), "r9 grid: other region size refuses r9-grid-shape");
  DWORD hL[7], hR[7]; R9HashLog("t", live.owner, live.td, hc, 4, 0, 0, hL); R9HashLog("t", ref.owner, ref.td, hc, 4, 0, 0, hR);
  Chk(hL[4] != hR[4] && hL[5] != hR[5] && hL[6] != hR[6], "r9 grid: before the move the strip differs from the reference (the hash sees it)");
  const DWORD l0 = GTables(live.td), s0 = GTables(src.td);
  // refusals before any write: a shared detail block, too few detail blocks in the strip
  const DWORD LI = RD(live.td + 0x94); const int k = 256;
  DWORD a0 = RD(LI + 4 * (192 + 0)), a1 = RD(LI + 4 * (192 + 2));
  RD(LI + 4 * (192 + 2)) = a0; const char* sh = R9TypeMapMove(g_r9); Chk(sh && !strcmp(sh, "r9-grid-type-map-shared"), "r9 grid: a shared detail block refuses"); R9TablesFree(); RD(LI + 4 * (192 + 2)) = a1;
  Chk(GTables(live.td) == l0, "r9 grid: the refused move wrote nothing");
  DWORD* keep = (DWORD*)malloc(4 * k * k); memcpy(keep, (const void*)(DWORD_PTR)LI, 4 * k * k);
  for (int z = 0; z < k; z++) for (int x = 192; x < 256; x++) RD(LI + 4 * (z * k + x)) = 0x80000000u;
  const char* w = R9TypeMapMove(g_r9); Chk(w && !strcmp(w, "r9-grid-type-map-detail"), "r9 grid: too few detail blocks in the strip refuses"); R9TablesFree();
  memcpy((void*)(DWORD_PTR)LI, keep, 4 * k * k); free(keep);
  // the move
  const DWORD db0 = RD(live.td + 0x84), de0 = RD(live.td + 0x88);
  Chk(R9GridPrep(g_r9) == NULL, "r9 grid: prep moves the tables");
  for (int i = 0; i < 4; i++) R9GridDesc(g_r9, g_r9.c[i], RD(live.td + 0xAC) + 0x70 * g_r9.c[i].slot);
  R9HashLog("t", live.owner, live.td, hc, 4, 0, 0, hL);
  Chk(hL[4] == hR[4], "r9 grid: paint (layer ids, lot passes) equals the world at the shifted origin");
  Chk(hL[5] == hR[5], "r9 grid: type map equals the world at the shifted origin (detail blocks by content)");
  Chk(hL[6] == hR[6], "r9 grid: blend equals the world at the shifted origin");
  Chk(hL[1] == hR[1], "r9 grid: descriptor header floats equal the world at the shifted origin");
  Chk(RD(live.td + 0x84) == db0 && RD(live.td + 0x88) == de0 && g_r9detN > 0, "r9 grid: detail blocks reused in place, the live vector neither grew nor moved");
  // the undo (R9One has already moved +0x10 / +0x14 back; here ox == x)
  g_r9Back = 1; for (int i = 3; i >= 0; i--) R9GridDesc(g_r9, g_r9.c[i], RD(live.td + 0xAC) + 0x70 * g_r9.c[i].slot); g_r9Back = 0;
  R9GridUndo(g_r9);
  Chk(GTables(live.td) == l0, "r9 grid: undo gives back the live tables bit for bit");
  Chk(GTables(src.td) == s0, "r9 grid: undo gives back the scratch tables bit for bit");
  {   // kd-tree census check: the new shape and the cell's clone must both hold the descriptor's current kd-tree
    BYTE* kb = (BYTE*)TtZ(0x200); const DWORD d = A32(kb), kd = d + 0x80, ds = d + 0x100, cs = d + 0x180;
    RD(d + 0x30) = kd; RD(d + 0x38) = ds; RD(ds + 0x60) = kd; RD(cs + 0x60) = kd;
    Chk(R9KdOk(d, cs), "r9 kd: shape and clone hold the descriptor's kd-tree");
    RD(cs + 0x60) = kd + 4; Chk(!R9KdOk(d, cs), "r9 kd: a clone of the old kd-tree fails the check"); RD(cs + 0x60) = kd;
    RD(d + 0x38) = 0; Chk(!R9KdOk(d, cs), "r9 kd: no descriptor shape fails the check");
    _aligned_free(kb);
  }
  R9TablesFree(); R9GridFree();
  Chk(g_r9gN == 0 && !g_r9tm, "r9 grid: freed");
  g_r9gTest = 0;
  _aligned_free(live.arena); _aligned_free(src.arena); _aligned_free(ref.arena);
  g_r9 = saved; g_quiet = sq;
}
