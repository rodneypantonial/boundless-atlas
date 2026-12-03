// Live rebase R-9, the grid half's shape check and move (docs/022 §8.8.16), included by rebase-strip.inl after
// rebase-strip-grid.inl. Layouts [verified, static, Steam 1.67, RE follow-up 2026-11-27]: descriptor +0x3C..+0x48 the
// chunk's blend layer-id vector (begin, end, cap, allocator name), +0x4C a byte, +0x50..+0x6F the lot-pass hashtable
// (an empty one shares the static bucket array 0x114C900, safe to swap); type map +0x6C cols, +0x74 uniform bytes,
// +0x84 16-byte detail blocks, +0x94 dwords (bit 31 = uniform, else the detail block index; reader 0xC2A1F0); blend
// +0x10 / +0x14 tiles, layer vectors +0x1C / +0x2C / +0x3C of {u32* tiles, count}, a tile <= 0xFF a weight, else an
// owned 0x100-byte block. All on the one global heap [0x11CB864], so swapped pointers are freed by whichever TD ends up
// holding them.

// ---- shape: the scratch TD of a region against the live one (main thread, before anything moves) ----
static int VecBytes(DWORD at) { DWORD b = RD(at), e = RD(at + 4); return e >= b ? (int)(e - b) : -1; }
static const char* R9GridShape(DWORD s, DWORD live, int gm) {
  if (!Readable(s, 0xD4) || RD(s) != RD(live)) return "r9-grid-shape";
  if (RD(s + 0x34) != RD(live + 0x34) || RD(s + 0x38) != RD(live + 0x38) || RD(s + 0x10) != RD(live + 0x10)) return "r9-grid-quant";
  const int c = (int)RD(s + 0xCC), r = (int)RD(s + 0xD0);
  if (c * 256 != gm || r * 256 != gm || TtVecN(s + 0xAC, 0x70) != c * r || TtVecN(s + 0xBC, 4) != c * r) return "r9-grid-shape";
  const int pb = VecBytes(s + 0x44);
  if (pb < 0 || pb != VecBytes(live + 0x44) || (pb && memcmp((const void*)(DWORD_PTR)RD(s + 0x44), (const void*)(DWORD_PTR)RD(live + 0x44), pb))) return "r9-grid-palette";
  if (*(volatile BYTE*)(DWORD_PTR)(s + 0xA8) != *(volatile BYTE*)(DWORD_PTR)(live + 0xA8)) return "r9-grid-type-map";
  if (*(volatile BYTE*)(DWORD_PTR)(s + 0xA8)) {
    const int k = gm / 4;
    if ((int)RD(s + 0x6C) != k || TtVecN(s + 0x94, 4) != k * k || TtVecN(s + 0x74, 1) != k * k || TtVecN(s + 0x84, 16) < 0) return "r9-grid-type-map";
  }
  const DWORD sb = RD(s + 0x0C), lb = RD(live + 0x0C);
  if (!sb != !lb) return "r9-grid-blend";
  if (sb) {
    if (!Readable(sb, 0x4C) || RD(sb) != RD(lb) || (int)RD(sb + 0x10) != gm / 16 || (int)RD(sb + 0x14) != gm / 16) return "r9-grid-blend";
    for (int v = 0; v < 3; v++) {
      const int k = TtVecN(sb + 0x1C + 0x10 * v, 4);
      if (k < 0 || k != TtVecN(lb + 0x1C + 0x10 * v, 4)) return "r9-grid-blend-layers";
      for (int j = 0; j < k; j++) {
        const DWORD S = RD(RD(sb + 0x1C + 0x10 * v) + 4 * j), L = RD(RD(lb + 0x1C + 0x10 * v) + 4 * j);
        const bool se = !S || !RD(S), le = !L || !RD(L);
        if (se != le) return "r9-grid-blend-layers";
        if (!se && ((int)RD(S + 4) != (gm / 16) * (gm / 16) || (int)RD(L + 4) != (int)RD(lb + 0x10) * (int)RD(lb + 0x14))) return "r9-grid-blend-layers";
      }
    }
  }
  return NULL;
}

// ---- descriptor half (in R9One, before EA's descriptor build) ----
// The slot's record takes the source's paint header record: +0x10 / +0x14 by value (region frame to slot, whole metres),
// the layer-id vector +0x3C..+0x4F (with +0x4C) and the lot-pass table +0x50..+0x6F by swap. Back (undo): the same
// swap, +0x10 / +0x14 from the values saved forward (the wrapped cell's, moved back to its place). Record addresses never change (TD+0xBC points into them).
static int g_r9Back;   // set by R9Undo while it rebuilds
static float g_r9d10[kR9Cap], g_r9d14[kR9Cap];
static void R9Swap(DWORD a, DWORD b, int n) { for (int i = 0; i < n; i += 4) { DWORD t = RD(a + i); RD(a + i) = RD(b + i); RD(b + i) = t; } }
static DWORD R9SrcDesc(const R9Grid& g, int gm, int sx, int sz) {
  const int lx = sx - g.rx * gm, lz = sz - g.rz * gm;
  return RD(RD(g.td + 0xBC) + 4 * ((lz >> 8) * (int)RD(g.td + 0xCC) + (lx >> 8)));
}
static void R9GridDesc(const R9State& s, const R9Cell& e, DWORD d) {
  if (!g_r9gN) return;
  const int gm = s.cols * 256, i = (int)(&e - s.c); const R9Grid* g = R9GridOf(e.sx, e.sz, gm);
  if (!g || i < 0 || i >= kR9Cap) return;
  const DWORD sd = R9SrcDesc(*g, gm, e.sx, e.sz);
  R9Swap(d + 0x3C, sd + 0x3C, 0x14); R9Swap(d + 0x50, sd + 0x50, 0x20);
  if (!g_r9Back) {
    g_r9d10[i] = RF(d + 0x10); g_r9d14[i] = RF(d + 0x14);
    RF(d + 0x10) = Sh(RF(sd + 0x10), (float)(e.x - (e.sx - g->rx * gm))); RF(d + 0x14) = Sh(RF(sd + 0x14), (float)(e.z - (e.sz - g->rz * gm)));
  } else { RF(d + 0x10) = Sh(g_r9d10[i], (float)(e.ox - e.x)); RF(d + 0x14) = Sh(g_r9d14[i], (float)(e.oz - e.z)); }   // R9One already moved it back
}

// ---- type map and blend (once per step, before the cells) ----
// Type map: uniform bytes and uniform dwords by value; a detail block takes the index of a detail block the slot's old
// content held (each referenced once in the whole table, checked), so the live +0x84 vector never grows (no realloc
// under pointers 0xC2A1F0 handed out). Saved for the undo: every dword, byte and overwritten detail block.
// Blend: every tile entry of every layer swapped with the source's (involutive).
struct R9TmSave { DWORD at, d; BYTE u, pad[3]; };
static R9TmSave* g_r9tm; static int g_r9tmN;
static BYTE* g_r9det; static DWORD* g_r9detAt; static int g_r9detN;
static int g_r9tmDone, g_r9blDone;
static void R9TablesFree() { free(g_r9tm); free(g_r9det); free(g_r9detAt); g_r9tm = NULL; g_r9det = NULL; g_r9detAt = NULL; g_r9tmN = g_r9detN = 0; g_r9tmDone = g_r9blDone = 0; }
static const char* R9TypeMapMove(const R9State& s) {
  const DWORD td = s.td; if (!*(volatile BYTE*)(DWORD_PTR)(td + 0xA8)) return NULL;
  const int gm = s.cols * 256, ls = (int)RD(td + 0x6C), nI = TtVecN(td + 0x94, 4), nDet = TtVecN(td + 0x84, 16);
  if (ls <= 0 || nI <= 0 || nDet < 0) return "r9-grid-type-map";
  const DWORD LI = RD(td + 0x94), LU = RD(td + 0x74), LD = RD(td + 0x84);
  const int n = s.n * 64 * 64;
  BYTE* refs = (BYTE*)calloc(nDet > 0 ? nDet : 1, 1); DWORD* pool = (DWORD*)malloc((size_t)n * 4);
  g_r9tm = (R9TmSave*)malloc((size_t)n * sizeof(R9TmSave));
  if (!refs || !pool || !g_r9tm) { free(refs); free(pool); return "r9-memory"; }
  const char* why = NULL; int nPool = 0, need = 0;
  for (int b = 0; b < nI && !why; b++) { const DWORD d = RD(LI + 4 * b); if (!(d & 0x80000000u)) { if ((int)d >= nDet) why = "r9-grid-type-map-index"; else if (refs[d] < 2) refs[d]++; } }
  for (int i = 0; i < s.n && !why; i++) {
    const R9Cell& e = s.c[i]; const R9Grid* g = R9GridOf(e.sx, e.sz, gm);
    const DWORD SI = RD(g->td + 0x94); const int ss = (int)RD(g->td + 0x6C), lx = (e.sx - g->rx * gm) / 4, lz = (e.sz - g->rz * gm) / 4;
    const int sDet = TtVecN(g->td + 0x84, 16);
    for (int k = 0; k < 64 && !why; k++) for (int j = 0; j < 64; j++) {
      const DWORD d = RD(LI + 4 * ((e.z / 4 + k) * ls + e.x / 4 + j)), sd = RD(SI + 4 * ((lz + k) * ss + lx + j));
      if (!(d & 0x80000000u)) { if (refs[d] != 1) { why = "r9-grid-type-map-shared"; break; } pool[nPool++] = d; }
      if (!(sd & 0x80000000u)) { if ((int)sd >= sDet) { why = "r9-grid-type-map-index"; break; } need++; }
    }
  }
  free(refs);
  if (!why && need > nPool) { Log("R-9 grid: type map detail blocks %d needed, %d free in the strip", need, nPool); why = "r9-grid-type-map-detail"; }
  if (!why) { g_r9det = (BYTE*)malloc((size_t)(need ? need : 1) * 16); g_r9detAt = (DWORD*)malloc((size_t)(need ? need : 1) * 4); if (!g_r9det || !g_r9detAt) why = "r9-memory"; }
  if (why) { free(pool); return why; }
  int used = 0; g_r9tmN = 0;
  for (int i = 0; i < s.n; i++) {
    const R9Cell& e = s.c[i]; const R9Grid* g = R9GridOf(e.sx, e.sz, gm);
    const DWORD SI = RD(g->td + 0x94), SU = RD(g->td + 0x74), SD = RD(g->td + 0x84);
    const int ss = (int)RD(g->td + 0x6C), lx = (e.sx - g->rx * gm) / 4, lz = (e.sz - g->rz * gm) / 4;
    for (int k = 0; k < 64; k++) for (int j = 0; j < 64; j++) {
      const DWORD at = (DWORD)((e.z / 4 + k) * ls + e.x / 4 + j), sAt = (DWORD)((lz + k) * ss + lx + j);
      R9TmSave& v = g_r9tm[g_r9tmN++]; v.at = at; v.d = RD(LI + 4 * at); v.u = *(BYTE*)(DWORD_PTR)(LU + at);
      *(BYTE*)(DWORD_PTR)(LU + at) = *(BYTE*)(DWORD_PTR)(SU + sAt);
      const DWORD sd = RD(SI + 4 * sAt);
      if (sd & 0x80000000u) { RD(LI + 4 * at) = sd; continue; }
      const DWORD slot = pool[used]; g_r9detAt[used] = slot; memcpy(g_r9det + 16 * used, (const void*)(DWORD_PTR)(LD + 16 * slot), 16); used++;
      memcpy((void*)(DWORD_PTR)(LD + 16 * slot), (const void*)(DWORD_PTR)(SD + 16 * sd), 16);
      RD(LI + 4 * at) = slot;
    }
  }
  g_r9detN = used; free(pool); g_r9tmDone = 1;
  return NULL;
}
static void R9TypeMapUndo(const R9State& s) {
  if (!g_r9tmDone) return;
  const DWORD td = s.td, LI = RD(td + 0x94), LU = RD(td + 0x74), LD = RD(td + 0x84);
  for (int i = g_r9detN - 1; i >= 0; i--) memcpy((void*)(DWORD_PTR)(LD + 16 * g_r9detAt[i]), g_r9det + 16 * i, 16);
  for (int i = g_r9tmN - 1; i >= 0; i--) { RD(LI + 4 * g_r9tm[i].at) = g_r9tm[i].d; *(BYTE*)(DWORD_PTR)(LU + g_r9tm[i].at) = g_r9tm[i].u; }
  g_r9tmDone = 0;
}
static void R9BlendSwap(const R9State& s) {
  const DWORD lb = RD(s.td + 0x0C); if (!lb) return;
  const int gm = s.cols * 256, ltw = (int)RD(lb + 0x10), stw = gm / 16;
  for (int i = 0; i < s.n; i++) {
    const R9Cell& e = s.c[i]; const R9Grid* g = R9GridOf(e.sx, e.sz, gm); const DWORD sb = RD(g->td + 0x0C);
    const int lx = (e.sx - g->rx * gm) / 16, lz = (e.sz - g->rz * gm) / 16;
    for (int v = 0; v < 3; v++) for (int j = 0; j < TtVecN(lb + 0x1C + 0x10 * v, 4); j++) {
      const DWORD L = RD(RD(lb + 0x1C + 0x10 * v) + 4 * j), S = RD(RD(sb + 0x1C + 0x10 * v) + 4 * j);
      if (!L || !S || !RD(L) || !RD(S)) continue;
      for (int k = 0; k < 16; k++) for (int t = 0; t < 16; t++) {
        const DWORD a = RD(L) + 4 * ((e.z / 16 + k) * ltw + e.x / 16 + t), b = RD(S) + 4 * ((lz + k) * stw + lx + t);
        const DWORD x = RD(a); RD(a) = RD(b); RD(b) = x;
      }
    }
  }
  g_r9blDone ^= 1;
}
// Step half before the cells (main thread): regions loaded, shapes checked, tables moved. NULL = done.
static const char* R9GridPrep(R9State& s) {
  const int gm = s.cols * 256;
  if (!g_r9gTest) {
    for (int i = 0; i < s.n; i++) {
      if (R9GridOf(s.c[i].sx, s.c[i].sz, gm)) continue;
      if (g_r9gN >= 4) return "r9-grid-regions";
      R9Grid& g = g_r9g[g_r9gN++]; memset(&g, 0, sizeof g); g.rx = s.c[i].sx / gm; g.rz = s.c[i].sz / gm;
      if (!R9GridLoad(g)) return "r9-grid-load";
    }
  }
  for (int i = 0; i < s.n; i++) if (!R9GridOf(s.c[i].sx, s.c[i].sz, gm)) return "r9-grid-regions";
  for (int i = 0; i < g_r9gN; i++) { const char* w = R9GridShape(g_r9g[i].td, s.td, gm); if (w) { Log("R-9 grid: region (%d, %d) %s", g_r9g[i].rx, g_r9g[i].rz, w); return w; } }
  const char* w = R9TypeMapMove(s); if (w) return w;
  R9BlendSwap(s);
  Log("R-9 grid: %d regions, type map %d blocks (%d detail blocks reused), blend tiles swapped", g_r9gN, g_r9tmN, g_r9detN);
  return NULL;
}
static void R9GridUndo(const R9State& s) { R9TypeMapUndo(s); if (g_r9blDone) R9BlendSwap(s); }

// ---- hashes for the live comparison (tools/strip-compare.ts): per structure over cells in (z, x) order ----
// Positions minus (ox, oz) so the window world (ox = oz = 0, its frame) and the reference world (loaded at the shifted
// origin, minus the offset) agree; keys stay in the set's frame. Type map detail blocks and blend tiles are hashed by
// content, never by index or pointer.
struct R9HCell { int slot, x, z; };
static void R9HashLog(const char* who, DWORD owner, DWORD td, const R9HCell* c, int n, int ox, int oz, DWORD* out = NULL) {
  enum { HC, HD, HS, HK, HP, HT, HB, HN };
  static const char* kName[HN] = { "cells", "descriptors", "shapes", "keys", "paint", "type-map", "blend" };
  DWORD h[HN]; for (int i = 0; i < HN; i++) h[i] = 2166136261u;
  const DWORD lb = RD(td + 0x0C); const int ls = (int)RD(td + 0x6C), ltw = lb ? (int)RD(lb + 0x10) : 0;
  for (int i = 0; i < n; i++) {
    const DWORD cl = RD(RD(owner + 0xB0) + 4 * c[i].slot), d = RD(td + 0xAC) + 0x70 * c[i].slot, sh = RD(d + 0x38);
    int v[8] = { (int)RD(cl + 4) - ox, (int)RD(cl + 8) - oz, (int)RD(cl + 0x14), (int)RD(cl + 0x18), (int)RD(cl + 0x40) - ox, (int)RD(cl + 0x44) - oz, (int)RD(cl + 0x48) - ox, (int)RD(cl + 0x4C) - oz };
    h[HC] = TtFnv(h[HC], (DWORD)(DWORD_PTR)v, sizeof v);
    float f[4] = { RF(d + 0x10) - (float)ox, RF(d + 0x14) - (float)oz, RF(d + 0x20) - (float)ox, RF(d + 0x28) - (float)oz };
    int dv[4] = { (int)RD(d) - ox, (int)RD(d + 4) - oz, (int)RD(d + 8), (int)RD(d + 0xC) };
    h[HD] = TtFnv(TtFnv(h[HD], (DWORD)(DWORD_PTR)dv, sizeof dv), (DWORD)(DWORD_PTR)f, sizeof f);
    if (sh) { float s3[3] = { RF(sh + 0x10) - (float)ox, RF(sh + 0x14), RF(sh + 0x18) - (float)oz }; h[HS] = TtFnv(h[HS], (DWORD)(DWORD_PTR)s3, sizeof s3); }
    int sx = 0, sz = 0; R7Src(cl, &sx, &sz); int kv[2] = { sx, sz }; h[HK] = TtFnv(h[HK], (DWORD)(DWORD_PTR)kv, sizeof kv);
    const int pb = VecBytes(d + 0x3C); if (pb > 0 && pb < 0x10000) h[HP] = TtFnv(h[HP], RD(d + 0x3C), (size_t)pb);
    h[HP] = TtFnv(h[HP], d + 0x4C, 1); h[HP] = TtFnv(h[HP], d + 0x5C, 4);
    if (*(volatile BYTE*)(DWORD_PTR)(td + 0xA8)) {
      const DWORD LI = RD(td + 0x94), LU = RD(td + 0x74), LD = RD(td + 0x84);
      for (int k = 0; k < 64; k++) for (int j = 0; j < 64; j++) {
        const DWORD at = (DWORD)((c[i].z / 4 + k) * ls + c[i].x / 4 + j), dw = RD(LI + 4 * at);
        h[HT] = TtFnv(h[HT], LU + at, 1);
        if (!(dw & 0x80000000u)) h[HT] = TtFnv(h[HT], LD + 16 * dw, 16);
      }
    }
    if (lb) for (int vv = 0; vv < 3; vv++) for (int j = 0; j < TtVecN(lb + 0x1C + 0x10 * vv, 4); j++) {
      const DWORD L = RD(RD(lb + 0x1C + 0x10 * vv) + 4 * j); if (!L || !RD(L)) continue;
      for (int k = 0; k < 16; k++) for (int t = 0; t < 16; t++) {
        const DWORD e = RD(RD(L) + 4 * ((c[i].z / 16 + k) * ltw + c[i].x / 16 + t));
        h[HB] = e <= 0xFF ? TtFnv(h[HB], (DWORD)(DWORD_PTR)&e, 4) : TtFnv(h[HB], e, 0x100);
      }
    }
  }
  for (int i = 0; i < HN; i++) { if (out) out[i] = h[i]; else Log("R-9 hash %s %s cells %d: %08lX", who, kName[i], n, h[i]); }
}
// F22: roads and ponds whose key point lies in the hashed cells, positions minus (ox, oz); order-free (sum of FNV per
// item over its slots), so a re-entered road at the end of its list hashes as one loaded in file order
static void R9HashWorld(const char* who, DWORD rn, DWORD wm, const R9HCell* c, int n, int ox, int oz, DWORD* out = NULL) {
  DWORD h[2] = { 0, 0 }; int cnt[2] = { 0, 0 };
  for (int pass = 0; pass < 2; pass++) {
    const DWORD at = pass ? wm : rn; if (!at) continue;
    const int m = pass ? EnumPonds(at, NULL, 0) : EnumRoads(at, NULL, 0); if (m <= 0) continue;
    Item* it = (Item*)calloc(m, sizeof(Item)); if (!it) continue;
    const int k = pass ? EnumPonds(at, it, m) : EnumRoads(at, it, m);
    for (int i = 0; i < k; i++) {
      SlotRef s[kMaxSlots]; const int ns = Slots(it[i], s); if (ns < 2) continue;
      const float kx = KeyF(s[0]), kz = KeyF(s[1]); bool in = false;
      for (int j = 0; j < n && !in; j++) in = kx >= (float)c[j].x && kx < (float)(c[j].x + 256) && kz >= (float)c[j].z && kz < (float)(c[j].z + 256);
      if (!in) continue;
      DWORD e = TtFnv(2166136261u, (DWORD)(DWORD_PTR)&it[i].holder, sizeof it[i].holder);
      for (int q = 0; q < ns; q++) {
        const int o = s[q].axis ? oz : ox;
        if (s[q].isInt) { const int v[2] = { (int)s[q].off, (int)RD(s[q].addr) - o }; e = TtFnv(e, (DWORD)(DWORD_PTR)v, sizeof v); }
        else { const float v = RF(s[q].addr) - (float)o; const int w = (int)s[q].off; e = TtFnv(TtFnv(e, (DWORD)(DWORD_PTR)&w, 4), (DWORD)(DWORD_PTR)&v, 4); }
      }
      h[pass] += e; cnt[pass]++;
    }
    free(it);
  }
  static const char* kName[2] = { "roads", "ponds" };
  for (int p = 0; p < 2; p++) { if (out) { out[2 * p] = h[p]; out[2 * p + 1] = (DWORD)cnt[p]; } else Log("R-9 hash %s %s cells %d: %08lX", who, kName[p], cnt[p], h[p]); }
}
// F24: both hash logs under SEH (a bad pointer in a live world logs and returns -1 instead of faulting the caller)
static int R9HashSafe(const char* who, DWORD owner, DWORD td, const R9HCell* c, int n, int ox, int oz, DWORD rn, DWORD wm) {
  __try { R9HashLog(who, owner, td, c, n, ox, oz); R9HashWorld(who, rn, wm, c, n, ox, oz); return 0; }
  __except (EXCEPTION_EXECUTE_HANDLER) { Log("R-9 hash %s: fault while hashing (no comparison lines)", who); return -1; }
}
static int R9HCmp(const void* a, const void* b) { const R9HCell *x = (const R9HCell*)a, *y = (const R9HCell*)b; return x->z != y->z ? (x->z < y->z ? -1 : 1) : (x->x < y->x ? -1 : x->x > y->x); }
// strip side: the entered cells after the step, in the window's own frame
static void R9HashStrip() {
  R9HCell c[kR9Cap]; for (int i = 0; i < g_r9.n; i++) { c[i].slot = g_r9.c[i].slot; c[i].x = g_r9.c[i].x; c[i].z = g_r9.c[i].z; }
  qsort(c, g_r9.n, sizeof c[0], R9HCmp);
  const DWORD wm = (DWORD_PTR)GetModuleHandleW(NULL) == 0x00400000 ? RD(ATLAS_A(0x011ECBC4)) : 0;   // WorldManager (rebase.cpp kWorldMgrPP); none in the self-check host
  R9HashSafe("strip", g_r9.owner, g_r9.td, c, g_r9.n, 0, 0, wm ? RD(wm + 0x5C) : 0, wm);
}
// reference side ('rebase striphash'): the loaded world's cells with origin in [x0, x1) x [z0, z1); cells hashed or < 0
static int R9HashRef(DWORD owner, int x0, int z0, int x1, int z1, int ox, int oz) {
  if (!owner || !Readable(owner, 0x1B0) || RD(owner) != kCellOwnerVt) { Log("R-9 hash ref: no terrain cell owner (R-7 CellKeys=1 needed)"); return -1; }
  const DWORD td = RD(owner + 0x64); const int cols = (int)RD(owner + 0xC0), rows = (int)RD(owner + 0xC4), n = cols * rows;
  if (!td || !Readable(td, 0xD4) || n <= 0 || n > 4096 || TtVecN(owner + 0xB0, 4) != n || TtVecN(td + 0xAC, 0x70) != n) { Log("R-9 hash ref: terrain shape unknown"); return -2; }
  R9HCell* c = (R9HCell*)malloc((size_t)n * sizeof(R9HCell)); if (!c) return -3;
  int m = 0;
  for (int i = 0; i < n; i++) {
    const DWORD cl = RD(RD(owner + 0xB0) + 4 * i); if (!cl) continue;
    const int x = (int)RD(cl + 4), z = (int)RD(cl + 8);
    if (x >= x0 && x < x1 && z >= z0 && z < z1) { c[m].slot = i; c[m].x = x; c[m].z = z; m++; }
  }
  qsort(c, m, sizeof c[0], R9HCmp);
  const DWORD wm = (DWORD_PTR)GetModuleHandleW(NULL) == 0x00400000 ? RD(ATLAS_A(0x011ECBC4)) : 0;   // WorldManager (rebase.cpp kWorldMgrPP); none in the self-check host
  const int ok = R9HashSafe("ref", owner, td, c, m, ox, oz, wm ? RD(wm + 0x5C) : 0, wm);
  free(c);
  if (ok < 0) return -4;
  return m;
}
