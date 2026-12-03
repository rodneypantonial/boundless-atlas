// Live rebase P3 (docs/022 §8.8.12, docs/038 §7), included by rebase.cpp after RunState. Native half of:
//   R-3  seam-link compaction: before a one-way slide rotates the routing graph R, every record of a kept chunk within
//        3 chunks of the dropped column drops its references into that column (compacted in place, the record keeps its
//        offset, the freed bytes become zeroed slack) and its original bytes go to the seam stash. A stashed record comes
//        back (orig bytes written over the slack) when every reference it held decodes to a live waypoint again. A full
//        bounds scan of R mirrors the decode of the flood 0x66CE10 and A* 0x67659B (c + dz * w + dx, no bounds and no
//        count check, V-022-61): after the clear it may find no more bad references than before the slide.
//   R-6  EA's whole-world rebuild (WM+0x46 -> 0xC6BE75 -> 0x8349C0) replaces R: a one-way slide is refused while WM+0x46
//        is set; a graph whose offset table, record area or table hash changed since the last slide counts as rebuilt,
//        and the stash is dropped as stale (counted).
//   R-1  save in window coordinates (docs/038 §7.1 T1): the shift (window = world + shift) and the slide epoch go to the
//        sidecar <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<save key>.rebase.jsonl after an EA save (the
//        script half's SaveBracket Post). Nothing is shifted on write or on load. The load hook at the entry of
//        WorldManager_LoadWorld 0xC6CF80 (s3 [LoadProf] retargets its call sites 0xAABE33 / 0xC6D9E8, so an entry jmp
//        composes with it) resets the window state: this build loads every region in its base slot, so a save written
//        with a shift other than (0, 0) cannot be restored; the script half's check after the load then marks the
//        session damaged (saves blocked, slides refused) instead of letting a wrong world be saved again.
//   §7.4 integer-keyed G maps ([Rebase] GridKeys, default 0): the shorelineMap keys (chunk << 16 | waypoint) move with
//        the chunk table, the blockedNodeMap nodes move to the bucket of their new cell index; run in pass Rt of a round
//        trip under the routing lock and undone by the rollback. A one-way slide with an entry in the dropped column is
//        refused (EA's erase is not called). Payload cells of the trees (reverse shoreline, lot shorelines, high-cost
//        footprints) are not mapped.
// Layouts [verified, capstone on the Steam 1.67 copy, 2026-11-26]: R records s3 docs/99 §1.2; G = routing world + 0x8C,
// width +0x04 (cells of 4 m, +1), height +0x08; shorelineMap EASTL rbtree, anchor G+0x30 (right +0x30, left +0x34, root
// +0x38), node right +0, left +4, parent +8, key u32 +0x10 (find 0x66F8D0); blockedNodeMap G+0x35C, buckets +0x360,
// count +0x364, size +0x368, node key +0, count byte +4, next +8, bucket = key mod count (find 0xD38B00); cell index
// z * width + x (0x66FC44).

static void Chk(bool ok, const char* what);
static void SetDamaged(const char* why);

// ---- R records ----

static int RecLen(const BYTE* r) { return 5 + 2 * r[0] + ((r[1] & 0x40) ? r[0] : 0); }
static BYTE* ChunkPtr(DWORD R, int c) { return (BYTE*)(DWORD_PTR)(RD(R + 0xC) + ((const DWORD*)(DWORD_PTR)RD(R + 8))[c]); }
static bool InMap(int x, int z, int w, int h) { return x >= 0 && z >= 0 && x < w && z < h; }
// the dropped column / row in pre-rotation chunk coordinates (the chunks Rotate wraps around)
static bool DroppedChunk(int x, int z, int w, int h, int dcx, int dcz) {
  return (dcx > 0 && x >= w - dcx) || (dcx < 0 && x < -dcx) || (dcz > 0 && z >= h - dcz) || (dcz < 0 && z < -dcz);
}
static bool NearDropped(int x, int z, int w, int h, int dcx, int dcz) {  // a reference reaches 3 chunks (s3 docs/99 §1.3)
  return (dcx > 0 && x >= w - dcx - 3) || (dcx < 0 && x < -dcx + 3) || (dcz > 0 && z >= h - dcz - 3) || (dcz < 0 && z < -dcz + 3);
}

// ---- the seam stash ----

// off: record offset in the record area; ax, az: world chunk of the record (window chunk - shift / 32); orig holds the
// original bytes (len) and then the compacted ones (clen); state 0 compacted, 1 restored in this run; run 1 = taken in
// this run (the rollback writes orig back)
struct SeamRec { DWORD off; WORD len, clen; int ax, az; BYTE state, run; BYTE* orig; };
static SeamRec* g_seam; static int g_nSeam, g_capSeam;
static LONG g_seamTaken, g_seamRestored, g_seamDropped, g_seamUndone;
static int g_shift[2]; static LONG g_epoch;           // window = world + shift (metres), one-way slides since the load
struct Fp { DWORD tab, area, size, hash; };
static Fp g_fp; static int g_fpSet; static LONG g_r6Seen, g_loadResets;
static int g_gridKeys;                                // [Rebase] GridKeys

static void SeamFreeAll(const char* why) {
  if (g_nSeam && why) { g_seamDropped += g_nSeam; Log("seam stash: %d records dropped (%s)", g_nSeam, why); }
  for (int i = 0; i < g_nSeam; i++) free(g_seam[i].orig);
  free(g_seam); g_seam = NULL; g_nSeam = g_capSeam = 0;
}
static bool SeamGrow() {
  if (g_nSeam < g_capSeam) return true;
  int cap = g_capSeam ? g_capSeam * 2 : 256;
  SeamRec* p = (SeamRec*)realloc(g_seam, (size_t)cap * sizeof(SeamRec));
  if (!p) return false;
  g_seam = p; g_capSeam = cap; return true;
}

// Compacts the kept records next to the dropped set (pre-rotation). 0 ok, -1 out of memory (what was taken stays in
// the stash with run = 1, so the rollback restores it).
static int SeamCompact(DWORD R, int w, int h, int dcx, int dcz, int* nrec, int* nref) {
  *nrec = *nref = 0;
  DWORD area = RD(R + 0xC);
  for (int z = 0; z < h; z++) for (int x = 0; x < w; x++) {
    if (DroppedChunk(x, z, w, h, dcx, dcz) || !NearDropped(x, z, w, h, dcx, dcz)) continue;
    BYTE* ch = ChunkPtr(R, z * w + x); int cnt = *(WORD*)ch;
    for (int i = 0; i < cnt; i++) {
      BYTE* rec = ch + ((WORD*)(ch + 2))[i]; int n = rec[0], drop = 0; bool eb = (rec[1] & 0x40) != 0;
      WORD* refs = (WORD*)(rec + 5);
      for (int k = 0; k < n; k++) {
        int tx = x + ((refs[k] >> 10) & 7) - 3, tz = z + (refs[k] >> 13) - 3;
        drop += InMap(tx, tz, w, h) && DroppedChunk(tx, tz, w, h, dcx, dcz);
      }
      if (!drop) continue;
      int len = RecLen(rec);
      if (!SeamGrow()) return -1;
      BYTE* o = (BYTE*)malloc((size_t)len * 2);
      if (!o) return -1;
      memcpy(o, rec, len);
      const WORD* oref = (const WORD*)(o + 5); const BYTE* oedge = o + 5 + 2 * n;
      int m = 0;
      for (int k = 0; k < n; k++) {
        int tx = x + ((oref[k] >> 10) & 7) - 3, tz = z + (oref[k] >> 13) - 3;
        if (InMap(tx, tz, w, h) && DroppedChunk(tx, tz, w, h, dcx, dcz)) continue;
        refs[m++] = oref[k];
      }
      if (eb) for (int k = 0, j = 0; k < n; k++) {
        int tx = x + ((oref[k] >> 10) & 7) - 3, tz = z + (oref[k] >> 13) - 3;
        if (!(InMap(tx, tz, w, h) && DroppedChunk(tx, tz, w, h, dcx, dcz))) rec[5 + 2 * m + j++] = oedge[k];
      }
      rec[0] = (BYTE)m;
      int clen = RecLen(rec);
      memset(rec + clen, 0, len - clen);                       // slack
      memcpy(o + len, rec, clen);
      SeamRec& s = g_seam[g_nSeam++];
      s.off = (DWORD)(rec - (BYTE*)(DWORD_PTR)area); s.len = (WORD)len; s.clen = (WORD)clen; s.orig = o; s.state = 0; s.run = 1;
      s.ax = x - g_shift[0] / 32; s.az = z - g_shift[1] / 32;
      g_seamTaken++; (*nrec)++; *nref += drop;
    }
  }
  return 0;
}

// Bounds scan as the flood and A* decode: bad = target index outside the table or waypoint >= the target's count;
// alias = target chunk off the map on x or z (the linear index lands in another row)
static void SeamScan(DWORD R, int w, int h, int* bad, int* alias) {
  *bad = *alias = 0;
  int n = w * h;
  for (int c = 0; c < n; c++) {
    const BYTE* ch = ChunkPtr(R, c); int cnt = *(const WORD*)ch, x = c % w, z = c / w;
    for (int i = 0; i < cnt; i++) {
      const BYTE* rec = ch + ((const WORD*)(ch + 2))[i]; const WORD* refs = (const WORD*)(rec + 5);
      for (int k = 0; k < rec[0]; k++) {
        int dx = ((refs[k] >> 10) & 7) - 3, dz = (refs[k] >> 13) - 3, t = c + dz * w + dx;
        if (!InMap(x + dx, z + dz, w, h)) (*alias)++;
        if (t < 0 || t >= n || (refs[k] & 0x3FF) >= *(const WORD*)ChunkPtr(R, t)) (*bad)++;
      }
    }
  }
}

// Records stashed by earlier slides whose every reference decodes to a live waypoint again get their bytes back.
// shiftNow: the shift after this slide. Returns records restored.
static int SeamRestore(DWORD R, int w, int h, const int* shiftNow) {
  DWORD area = RD(R + 0xC); int got = 0;
  for (int i = 0; i < g_nSeam; i++) {
    SeamRec& s = g_seam[i];
    if (s.run || s.state) continue;
    int x = s.ax + shiftNow[0] / 32, z = s.az + shiftNow[1] / 32;
    if (!InMap(x, z, w, h)) continue;
    const BYTE* ch = ChunkPtr(R, z * w + x); int cnt = *(const WORD*)ch; bool here = false;
    for (int k = 0; k < cnt && !here; k++) here = (DWORD)(ch + ((const WORD*)(ch + 2))[k] - (const BYTE*)(DWORD_PTR)area) == s.off;
    BYTE* rec = (BYTE*)(DWORD_PTR)(area + s.off);
    if (!here || memcmp(rec, s.orig + s.len, s.clen)) continue;  // not the record we compacted
    const WORD* oref = (const WORD*)(s.orig + 5); bool ok = true;
    for (int k = 0; k < s.orig[0] && ok; k++) {
      int tx = x + ((oref[k] >> 10) & 7) - 3, tz = z + (oref[k] >> 13) - 3;
      ok = InMap(tx, tz, w, h) && (oref[k] & 0x3FF) < *(const WORD*)ChunkPtr(R, tz * w + tx);
    }
    if (!ok) continue;
    memcpy(rec, s.orig, s.len); s.state = 1; got++;
  }
  return got;
}

// rollback of this run: restored records compacted again, records taken in this run written back (reverse order)
static int SeamUndoRun(DWORD R) {
  DWORD area = RD(R + 0xC); int n = 0;
  for (int i = g_nSeam - 1; i >= 0; i--) {
    SeamRec& s = g_seam[i]; BYTE* rec = (BYTE*)(DWORD_PTR)(area + s.off);
    if (s.state == 1) { memcpy(rec, s.orig + s.len, s.clen); memset(rec + s.clen, 0, s.len - s.clen); s.state = 0; n++; }
    if (s.run) { memcpy(rec, s.orig, s.len); n++; }
  }
  int k = 0;
  for (int i = 0; i < g_nSeam; i++) { if (g_seam[i].run) { free(g_seam[i].orig); g_seamUndone++; } else g_seam[k++] = g_seam[i]; }
  g_nSeam = k;
  return n;
}
// after a PASS: restored records leave the stash, the run's records stay compacted
static void SeamCommit() {
  int k = 0;
  for (int i = 0; i < g_nSeam; i++) {
    if (g_seam[i].state == 1) { free(g_seam[i].orig); g_seamRestored++; continue; }
    g_seam[i].run = 0; g_seam[k++] = g_seam[i];
  }
  g_nSeam = k;
}

static Fp FpOf(DWORD R, int n) {
  Fp f = { RD(R + 8), RD(R + 0xC), RD(R + 0x10), 2166136261u };
  const BYTE* t = (const BYTE*)(DWORD_PTR)f.tab;
  if (t) for (int i = 0; i < n * 4; i++) f.hash = (f.hash ^ t[i]) * 16777619u;
  return f;
}
static bool FpSame(const Fp& a, const Fp& b) { return a.tab == b.tab && a.area == b.area && a.size == b.size && a.hash == b.hash; }

// ---- G: shorelineMap keys and blockedNodeMap buckets ----

// in-order walk; adds addKey to every key; *dropped: keys whose chunk is in the dropped set (pre-rotation). -1 = shape
static int ShoreWalk(DWORD G, DWORD addKey, int w, int h, int dcx, int dcz, int* dropped, DWORD* hash) {
  DWORD stack[128]; int sp = 0, n = 0; DWORD q = RD(G + 0x38);
  if (dropped) *dropped = 0;
  while (q || sp) {
    while (q) { if (sp >= 128) return -1; stack[sp++] = q; q = RD(q + 4); }
    q = stack[--sp];
    DWORD k = RD(q + 0x10); int c = (int)(k >> 16);
    if (dropped && DroppedChunk(c % w, c / w, w, h, dcx, dcz)) (*dropped)++;
    if (hash) { const BYTE* b = (const BYTE*)(DWORD_PTR)(q + 0x10); for (int i = 0; i < 16; i++) *hash = (*hash ^ b[i]) * 16777619u; }
    if (addKey) RD(q + 0x10) = k + addKey;
    if (++n > 10000000) return -1;
    q = RD(q);
  }
  return n;
}
// moves every node to the bucket of key + dCell (prepend, in reverse of the collected order); *dropped: keys whose cell
// is in the dropped set (cells of the width x height grid); *hash: order-free sum over (key, count). -1 shape, -2 memory
static int BlockedRekey(DWORD G, int dCell, int cw, int chh, int dxc, int dzc, int* dropped, DWORD* hash) {
  DWORD map = G + 0x35C, bk = RD(map + 4), nb = RD(map + 8);
  if (!bk || !nb || nb > 0x1000000) return 0;
  int n = 0;
  for (DWORD b = 0; b < nb; b++) for (DWORD q = RD(bk + 4 * b); q; q = RD(q + 8)) if (++n > 0x1000000) return -1;
  if (dropped) *dropped = 0;
  DWORD* all = n && dCell ? (DWORD*)malloc((size_t)n * 4) : NULL;
  if (n && dCell && !all) return -2;
  int k = 0;
  for (DWORD b = 0; b < nb; b++) for (DWORD q = RD(bk + 4 * b); q; q = RD(q + 8)) {
    DWORD key = RD(q);
    if (dropped && cw > 0 && DroppedChunk((int)(key % (DWORD)cw), (int)(key / (DWORD)cw), cw, chh, dxc, dzc)) (*dropped)++;
    if (hash) { DWORD m = (key * 2654435761u) ^ (*(const BYTE*)(DWORD_PTR)(q + 4) * 40503u); *hash += m ^ (m >> 13); }
    if (all) all[k++] = q;
  }
  if (all) {
    for (DWORD b = 0; b < nb; b++) RD(bk + 4 * b) = 0;
    for (int i = k - 1; i >= 0; i--) {
      DWORD q = all[i], key = RD(q) + (DWORD)dCell, b = key % nb;
      RD(q) = key; RD(q + 8) = RD(bk + 4 * b); RD(bk + 4 * b) = q;
    }
    free(all);
  }
  return n;
}
// cells of 4 m (docs/100 §2: width = window / 4 + 1); 0 = the step is not whole cells
static int CellDelta(DWORD G, int dx, int dz) {
  int cw = (int)RD(G + 4);
  if (dx % 4 || dz % 4 || cw <= 0) return 0;
  return dx / 4 + (dz / 4) * cw;
}
// one direction of the G re-key: shoreline keys by whole chunks, blocked nodes by whole cells. 1 done, 0 refused
static int GridApply(DWORD G, int w, int h, float dx, float dz, int* nShore, int* nBlocked) {
  int dcx = (int)(dx / 32.0f), dcz = (int)(dz / 32.0f);
  DWORD add = (DWORD)(dcz * w + dcx) << 16;
  *nShore = ShoreWalk(G, add, w, h, 0, 0, NULL, NULL);
  *nBlocked = BlockedRekey(G, CellDelta(G, (int)dx, (int)dz), 0, 0, 0, 0, NULL, NULL);
  return *nShore >= 0 && *nBlocked >= 0;
}
static DWORD GridHash(DWORD G, int* nShore, int* nBlocked) {
  DWORD hs = 2166136261u, hb = 0;
  *nShore = ShoreWalk(G, 0, 1, 1, 0, 0, NULL, &hs);
  *nBlocked = BlockedRekey(G, 0, 0, 0, 0, 0, NULL, &hb);
  return hs ^ (hb * 31u) ^ (DWORD)*nShore ^ ((DWORD)*nBlocked << 16);
}
static DWORD AreaHash(DWORD R) {
  DWORD h = 2166136261u; const BYTE* a = (const BYTE*)(DWORD_PTR)RD(R + 0xC); DWORD n = RD(R + 0x10);
  if (a && n < 0x10000000) for (DWORD i = 0; i < n; i++) h = (h ^ a[i]) * 16777619u;
  return h;
}

// ---- the load hook: entry jmp at WorldManager_LoadWorld 0xC6CF80 ----

static LONG g_loadHookOn;
// world load entry (any thread; no slide can run: the sim thread is not in our gate during a load)
static void R9DbLoad();   // rebase-strip.inl: the strip pack of this world registered, the last one's removed
static void WrOnLoadEntry();   // rebase-wr.inl: the last world's restore state goes
static void __cdecl OnLoadWorld() {
  InterlockedIncrement(&g_loadResets);
  if (g_shift[0] || g_shift[1] || g_nSeam || g_fpSet)
    Log("load: WorldManager_LoadWorld entry: window reset from shift (%d, %d), epoch %ld, seam stash %d", g_shift[0], g_shift[1], g_epoch, g_nSeam);
  SeamFreeAll("world load");
  g_shift[0] = g_shift[1] = 0; g_epoch = 0; g_fpSet = 0;
  if (g_r7On) R7Reset("world load");
  R9DbLoad();
  WrOnLoadEntry();
  g_ttShift[0] = g_ttShift[1] = 0;   // R-8: the terrain of the new world is unshifted   // the cells of the last world are gone [inferred: no key build of them runs at the load entry]
}
// Entry hook: 8 bytes at `at` (8-aligned) replaced in one locked write by E9 rel32 + NOPs up to `move` + the rest. Stub:
// pushad, pushfd, call pre, popfd, popad, the `move` original bytes (no relative operand), jmp at + move.
// 1 installed, 0 shape, -1 memory or protection.
// `steamAt` is a Steam 1.67 address (or a fake in the self-check): on EA 1.69 the hook goes in at the mapped address with the
// live bytes that matched the Steam shape (operands mapped), so the stub and the compare-exchange carry EA's own bytes.
static int EntryHook(DWORD steamAt, const BYTE* want8, int move, void (__cdecl* pre)(), BYTE** stubOut) {
  const DWORD at = ATLAS_A(steamAt); BYTE live8[8];
  if (AtlasEdition() == kAtlasEdEa169) { if (!at || !AtlasShapeLive(steamAt, 0, want8, 8, live8)) return 0; want8 = live8; }
  if ((at & 7) || move < 5 || move > 8 || memcmp((const void*)(DWORD_PTR)at, want8, 8)) return 0;
  BYTE* s = (BYTE*)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (!s) return -1;
  int k = 0;
  s[k++] = 0x60; s[k++] = 0x9C; s[k] = 0xE8; *(LONG*)(s + k + 1) = (LONG)((DWORD_PTR)pre - ((DWORD_PTR)s + k + 5)); k += 5;
  s[k++] = 0x9D; s[k++] = 0x61;
  memcpy(s + k, want8, move); k += move;
  s[k] = 0xE9; *(LONG*)(s + k + 1) = (LONG)((at + move) - ((DWORD)(DWORD_PTR)s + k + 5)); k += 5;
  FlushInstructionCache(GetCurrentProcess(), s, 64);
  BYTE nb[8]; memcpy(nb, want8, 8);
  nb[0] = 0xE9; *(LONG*)(nb + 1) = (LONG)((DWORD)(DWORD_PTR)s - (at + 5));
  for (int i = 5; i < move; i++) nb[i] = 0x90;
  DWORD old;
  if (!VirtualProtect((void*)(DWORD_PTR)at, 8, PAGE_EXECUTE_READWRITE, &old)) { VirtualFree(s, 0, MEM_RELEASE); return -1; }
  LONGLONG o, n; memcpy(&o, want8, 8); memcpy(&n, nb, 8);
  LONGLONG was = InterlockedCompareExchange64((volatile LONGLONG*)(DWORD_PTR)at, n, o);
  VirtualProtect((void*)(DWORD_PTR)at, 8, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)at, 8);
  if (was != o) { VirtualFree(s, 0, MEM_RELEASE); return 0; }
  if (stubOut) *stubOut = s;
  return 1;
}

// ---- sidecar ----

bool AtlasSidecarDir(wchar_t* out);   // seedsims.cpp: <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\ (trailing \)
// F1 (G-630): the key is ParkCore.PlaceKey(game guid, save id) = 16 + '-' + 8 lower-case hex digits, so a Save As to
// another slot never shares a file with the slot it came from
static bool KeyOk(const char* k) {
  if (strlen(k) != 25 || k[16] != '-') return false;
  for (int i = 0; i < 25; i++) if (i != 16 && !((k[i] >= '0' && k[i] <= '9') || (k[i] >= 'a' && k[i] <= 'f'))) return false;
  return true;
}
// the witness (Rebase.Witness: id and whole-metre position of the lowest-id lot, read live at the save and again at the
// load) and the clock ticks of the save name the file a sidecar line belongs to; [A-Za-z0-9:,._-], 1-47 chars
static bool WitnessOk(const char* w) {
  size_t n = strlen(w); if (!n || n > 47) return false;
  for (size_t i = 0; i < n; i++) { char c = w[i]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || strchr(":,._-", c))) return false; }
  return true;
}
// 1 the line names this save (same ticks and witness), 0 it names another file or has no identity (older format)
static int WindowSameSave(const char* line, u64 ticks, const char* witness) {
  const char* t = strstr(line, "\"ticks\":\""); const char* w = strstr(line, "\"witness\":\"");
  u64 lt = 0; if (!t || !w || sscanf(t + 9, "%16I64x", &lt) != 1 || lt != ticks) return 0;
  size_t n = strlen(witness); w += 11;
  return !strncmp(w, witness, n) && w[n] == '"';
}
static bool SidecarPath(const char* key, wchar_t* path) {
  wchar_t dir[MAX_PATH];
  return KeyOk(key) && AtlasSidecarDir(dir) && _snwprintf(path, MAX_PATH, L"%s%S.rebase.jsonl", dir, key) > 0;
}
static int WrShiftOut(int axis);   // rebase-wr.inl: g_shift, or the test plant (WindowPlant)
static int FormatWindow(char* b, size_t cap, const char* key, u64 ticks, const char* witness) {
  int n = _snprintf(b, cap, "{\"atlasRebase\":2,\"key\":\"%s\",\"ticks\":\"%016I64x\",\"witness\":\"%s\",\"shift\":[%d,%d],\"epoch\":%ld,\"stash\":%d,\"r6\":%ld}\n", key, ticks, witness, WrShiftOut(0), WrShiftOut(1), g_epoch, g_nSeam, g_r6Seen);
  if (n < 0 || n >= (int)cap) return -1;
  return n;
}
// 1 = a shift was found (*sx, *sz), 0 = no shift field
static int ParseShift(const char* s, int* sx, int* sz) {
  const char* p = strstr(s, "\"shift\":[");
  return p && sscanf(p + 9, "%d,%d", sx, sz) == 2;
}
// window restore (rebase-wr.inl): the slot map is written at the commit and checked at the load, both named by the
// identity WindowSave / WindowCheck carry (one identity path, F1)
static int WrMapSave(const char* key, const wchar_t* rebasePath);
static int WrKeyCheck(const char* key);
static void WrIdentity(const char* place, u64 ticks, const char* witness);
// F1 (G-630): saved in two steps like the born manifest. op 0 (the rebase gate, before EA's body) writes
// <key>.rebase.jsonl.new, op 1 (Post, EA's result 0) moves it over <key>.rebase.jsonl, op 2 (Post, EA failed) deletes it.
// A crash between EA's save and Post leaves the .new line; the load adopts it only when it names the loaded save.
// 0 done, else an error code
static bool PendingPath(const wchar_t* path, wchar_t* tmp) { int n = _snwprintf(tmp, MAX_PATH, L"%s.new", path); tmp[MAX_PATH - 1] = 0; return n > 0; }
static int WindowSaveImpl(int op, const char* key, u64 ticks, const char* witness) {
  wchar_t path[MAX_PATH], tmp[MAX_PATH]; char b[384];
  if (!SidecarPath(key, path) || !WitnessOk(witness)) return 1;
  if (!PendingPath(path, tmp)) return 2;
  if (op == 2) { DeleteFileW(tmp); Log("window: save of key %s failed in EA's body: pending line dropped", key); return 0; }
  if (op == 1) {
    if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { Log("window: commit of key %s failed (%lu): its load is marked damaged", key, GetLastError()); return 4; }
    Log("window: saved key %s ticks %016I64x witness %s shift (%d, %d) epoch %ld stash %d", key, ticks, witness, WrShiftOut(0), WrShiftOut(1), g_epoch, g_nSeam);
    // window restore: the slot map beside it (WindowRestore=1; 0 otherwise), named by this save's identity; its key is
    // the game guid half of the place key (H1 knows only the guid)
    char guid[17]; memcpy(guid, key, 16); guid[16] = 0;
    WrIdentity(key, ticks, witness);
    return WrMapSave(guid, path);
  }
  int n = FormatWindow(b, sizeof b, key, ticks, witness);
  if (n < 0) return 2;
  HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return 3;
  DWORD put = 0; BOOL ok = WriteFile(f, b, (DWORD)n, &put, NULL) && put == (DWORD)n && FlushFileBuffers(f);
  CloseHandle(f);
  if (!ok) { DeleteFileW(tmp); return 4; }
  return 0;
}
static bool ReadLine(const wchar_t* path, char* b, DWORD cap) {   // true: read (b holds the text), false: no file
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return false;
  DWORD got = 0; ReadFile(f, b, cap - 1, &got, NULL); b[got] = 0; CloseHandle(f);
  return true;
}
// after a world load: 0 the save's shift matches this world's (no file = (0, 0)); 2 it does not: damaged; 3 the sidecar
// names another file of this slot (older backup, lost commit, version-1 line): damaged, frame not applied; < 0 refused
static int WindowCheckImpl(const char* key, u64 ticks, const char* witness) {
  wchar_t path[MAX_PATH], tmp[MAX_PATH]; char b[512] = ""; int sx = 0, sz = 0;
  if (!SidecarPath(key, path) || !WitnessOk(witness) || !PendingPath(path, tmp)) { Log("window: check refused (key, witness or folder)"); return -1; }
  if (ReadLine(tmp, b, sizeof b)) {
    bool same = WindowSameSave(b, ticks, witness) == 1;
    if (same) MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); else DeleteFileW(tmp);
    Log("window: pending line of key %s %s", key, same ? "names this save (EA's save finished, Post did not): adopted" : "names another file (EA's save did not finish): dropped");
  }
  b[0] = 0;
  if (ReadLine(path, b, sizeof b)) {
    if (!WindowSameSave(b, ticks, witness)) {
      Log("window: sidecar of key %s does not name this save (ticks %016I64x witness %s): %.200s", key, ticks, witness, b);
      SetDamaged("window-sidecar-mismatch: the sidecar names another file of this slot; its frame is not applied");
      return 3;
    }
    if (!ParseShift(b, &sx, &sz)) { Log("window: sidecar of %s has no shift: ignored", key); sx = sz = 0; }
  }
  Log("window: load check key %s: sidecar shift (%d, %d), this world (%d, %d), load resets %ld", key, sx, sz, g_shift[0], g_shift[1], g_loadResets);
  if (sx == g_shift[0] && sz == g_shift[1]) { WrIdentity(key, ticks, witness); return WrKeyCheck(key); }   // window restore: the map read at H1 names this save
  SetDamaged("window-restore-unbuilt: the save holds window coordinates of a slid window; this build loads base slots");
  return 2;
}

// ---- offline self-check of P3 on fake memory ----

static BYTE* Z3(size_t n) { BYTE* p = (BYTE*)_aligned_malloc(n, 16); if (p) memset(p, 0, n); return p; }
#define A3(p) ((DWORD)(DWORD_PTR)(p))
static LONG g_fakeLoadCalls;
static void __cdecl FakeLoadPre() { g_fakeLoadCalls++; }

// fake R: w x h chunks, each chunk one waypoint record with refs to the given neighbours
static BYTE* FakeR(int w, int h, BYTE** rec, DWORD** tab) {
  int n = w * h; BYTE* area = Z3((size_t)n * 40); DWORD* t = (DWORD*)Z3((size_t)n * 4);
  for (int c = 0; c < n; c++) {
    t[c] = (DWORD)(c * 40); BYTE* ch = area + t[c];
    *(WORD*)ch = 1; ((WORD*)(ch + 2))[0] = 4;
    BYTE* r = ch + 4; int x = c % w, k = 0;
    r[1] = 0x40 | 0x10;
    if (x + 1 < w) { ((WORD*)(r + 5))[k++] = (WORD)(0 | ((1 + 3) << 10) | (3 << 13)); }   // east neighbour
    if (x > 0) { ((WORD*)(r + 5))[k++] = (WORD)(0 | ((-1 + 3) << 10) | (3 << 13)); }      // west neighbour
    if (x + 2 < w) { ((WORD*)(r + 5))[k++] = (WORD)(0 | ((2 + 3) << 10) | (3 << 13)); }   // two east
    r[0] = (BYTE)k;
    for (int j = 0; j < k; j++) r[5 + 2 * k + j] = (BYTE)(7 + j);
  }
  BYTE* R = Z3(0x40); *(DWORD*)R = w; *(DWORD*)(R + 4) = h; *(DWORD*)(R + 8) = A3(t); *(DWORD*)(R + 0xC) = A3(area); *(DWORD*)(R + 0x10) = (DWORD)n * 40;
  *rec = area; *tab = t; return R;
}

static void SelfCheckP3() {
  int s0 = g_shift[0], s1 = g_shift[1];
  g_shift[0] = g_shift[1] = 0;
  // R-3: 8 x 2 chunks, slide +2 chunks east: dropped columns x 6, 7; band x 3..5
  { BYTE* area; DWORD* t; BYTE* R = FakeR(8, 2, &area, &t);
    DWORD h0 = AreaHash(A3(R)); int bad0, al0; SeamScan(A3(R), 8, 2, &bad0, &al0);
    Chk(bad0 == 0 && al0 == 0, "seam: fake R has no bad or aliasing reference");
    int nrec, nref; Chk(SeamCompact(A3(R), 8, 2, 2, 0, &nrec, &nref) == 0, "seam: compaction ran");
    // x 4 (two east -> 6), x 5 (east -> 6, two east -> 7): per row 2 records, 3 references
    Chk(nrec == 4 && nref == 6 && g_nSeam == 4, "seam: references into the dropped columns compacted (4 records, 6 refs)");
    BYTE* r5 = area + 5 * 40 + 4;
    Chk(r5[0] == 1 && r5[5 + 2] == 8 && r5[5 + 3] == 0 && r5[5 + 4] == 0, "seam: record keeps its west ref and edge byte, slack zeroed");
    // rotate as Rt does, clear the wrapped columns, then the scan finds nothing bad
    DWORD tmp[16]; Rotate(t, tmp, 8, 2, 2, 0);
    Route rt; memset(&rt, 0, sizeof rt); rt.R = A3(R); rt.w = 8; rt.h = 2; WORD cnt[4]; rt.cnt = cnt; rt.nCnt = 4;
    Chk(ColumnClear(rt, 2, 0) == 4, "seam: wrapped columns cleared");
    int bad, al; SeamScan(A3(R), 8, 2, &bad, &al);
    Chk(bad == 0, "seam: no bad reference after compaction, rotation and clear");
    // without the compaction the same slide leaves bad references (the R-3 case)
    { BYTE* a2; DWORD* t2; BYTE* R2 = FakeR(8, 2, &a2, &t2); DWORD tmp2[16]; Rotate(t2, tmp2, 8, 2, 2, 0);
      Route r2; memset(&r2, 0, sizeof r2); r2.R = A3(R2); r2.w = 8; r2.h = 2; ColumnClear(r2, 2, 0);
      int b2, al2; SeamScan(A3(R2), 8, 2, &b2, &al2); Chk(b2 > 0, "seam: R-3 reproduced without the compaction (references into count-0 chunks)");
      _aligned_free(R2); _aligned_free(a2); _aligned_free(t2); }
    // rollback of the run: columns back, table back, records back -> the area is byte-identical
    ColumnRestore(rt, 2, 0); Rotate(t, tmp, 8, 2, -2, 0);
    SeamUndoRun(A3(R));
    Chk(g_nSeam == 0 && AreaHash(A3(R)) == h0, "seam: rollback writes every record back (area hash equal)");
    // commit, then the region comes back: a later state where the dropped columns hold their waypoints again
    SeamCompact(A3(R), 8, 2, 2, 0, &nrec, &nref); SeamCommit();
    Chk(g_nSeam == 4 && !g_seam[0].run, "seam: commit keeps the compacted records stashed");
    int sh[2] = { 0, 0 };
    Chk(SeamRestore(A3(R), 8, 2, sh) == 4 && AreaHash(A3(R)) == h0, "seam: records restored when every target is live again");
    SeamCommit(); Chk(g_nSeam == 0 && g_seamRestored >= 4, "seam: restored records leave the stash");
    // a target chunk still at count 0: no restore
    SeamCompact(A3(R), 8, 2, 2, 0, &nrec, &nref); SeamCommit();
    *(WORD*)(area + 6 * 40) = 0;
    Chk(SeamRestore(A3(R), 8, 2, sh) == 2, "seam: records whose target is still empty stay compacted");
    SeamUndoRun(A3(R)); SeamCommit();
    Chk(g_nSeam == 4 && g_seam[0].state == 0 && g_seam[3].state == 0, "seam: undo of a restore compacts again");
    SeamFreeAll("self-check"); *(WORD*)(area + 6 * 40) = 1;
    // R-6 fingerprint
    Fp a = FpOf(A3(R), 16); t[3] ^= 1; Fp b = FpOf(A3(R), 16); t[3] ^= 1;
    Chk(!FpSame(a, b) && FpSame(a, FpOf(A3(R), 16)), "R-6: a changed offset table changes the fingerprint");
    _aligned_free(R); _aligned_free(area); _aligned_free(t); }
  // G maps: a 7-node rbtree (balanced by hand) and a 5-bucket hash
  { BYTE* G = Z3(0x800); BYTE* nodes = Z3(7 * 0x20);
    *(DWORD*)(G + 4) = 33; *(DWORD*)(G + 8) = 32;        // 128 m window of 4 m cells: width 33, height 32
    DWORD keys[7] = { 0x00010000, 0x00020001, 0x00030000, 0x00040002, 0x00050000, 0x00060001, 0x00070000 };
    for (int i = 0; i < 7; i++) *(DWORD*)(nodes + i * 0x20 + 0x10) = keys[i];
    // root 3; 1 (0, 2); 5 (4, 6): right +0, left +4, parent +8
    BYTE* N[7]; for (int i = 0; i < 7; i++) N[i] = nodes + i * 0x20;
    *(DWORD*)(N[3] + 4) = A3(N[1]); *(DWORD*)(N[3]) = A3(N[5]);
    *(DWORD*)(N[1] + 4) = A3(N[0]); *(DWORD*)(N[1]) = A3(N[2]); *(DWORD*)(N[5] + 4) = A3(N[4]); *(DWORD*)(N[5]) = A3(N[6]);
    *(DWORD*)(G + 0x38) = A3(N[3]);
    BYTE* bk = Z3(6 * 4); BYTE* bn = Z3(4 * 12);
    DWORD bkeys[4] = { 5, 40, 41, 100 };
    for (int i = 0; i < 4; i++) { BYTE* q = bn + i * 12; *(DWORD*)q = bkeys[i]; q[4] = (BYTE)(i + 1); DWORD b = bkeys[i] % 5; *(DWORD*)(q + 8) = *(DWORD*)(bk + 4 * b); *(DWORD*)(bk + 4 * b) = A3(q); }
    *(DWORD*)(G + 0x360) = A3(bk); *(DWORD*)(G + 0x364) = 5; *(DWORD*)(G + 0x368) = 4;
    int ns, nbk; DWORD h0 = GridHash(A3(G), &ns, &nbk);
    Chk(ns == 7 && nbk == 4, "G: walk finds 7 shoreline keys and 4 blocked nodes");
    int dr; ShoreWalk(A3(G), 0, 4, 4, 1, 0, &dr, NULL);
    Chk(dr == 2, "G: shoreline keys in the dropped column counted (chunks 3, 7 of a 4 x 4 graph)");
    GridApply(A3(G), 4, 4, 32.0f, 0.0f, &ns, &nbk);
    Chk(*(DWORD*)(N[0] + 0x10) == 0x00020000 && *(DWORD*)(N[6] + 0x10) == 0x00080000, "G: shoreline keys moved by one chunk");
    bool found = false; for (DWORD q = *(DWORD*)(bk + 4 * (48 % 5)); q; q = *(DWORD*)(DWORD_PTR)(q + 8)) found |= *(DWORD*)(DWORD_PTR)q == 48;
    Chk(found, "G: blocked node 40 re-keyed to 48 and found in its new bucket");
    Chk(GridHash(A3(G), &ns, &nbk) != h0, "G: the hash sees the re-key");
    GridApply(A3(G), 4, 4, -32.0f, 0.0f, &ns, &nbk);
    Chk(GridHash(A3(G), &ns, &nbk) == h0, "G: a round trip restores keys and buckets (hash equal)");
    int bd = 0; BlockedRekey(A3(G), 0, 33, 32, 1, 0, &bd, NULL);
    Chk(bd == 0, "G: no blocked cell in the dropped column of a 4 m step");
    _aligned_free(G); _aligned_free(nodes); _aligned_free(bk); _aligned_free(bn); }
  // entry hook on a fake function: sub esp,0x510; push ebx; pop ebx; add esp,0x510; mov eax,ecx; ret 8
  { BYTE* f = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    static const BYTE fn[] = { 0x81, 0xEC, 0x10, 0x05, 0x00, 0x00, 0x53, 0x5B, 0x81, 0xC4, 0x10, 0x05, 0x00, 0x00, 0x8B, 0xC1, 0xC2, 0x08, 0x00 };
    if (f) {
      memcpy(f, fn, sizeof fn); BYTE* stub = NULL; g_fakeLoadCalls = 0;
      BYTE bad8[8] = { 0x81, 0xEC, 0x10, 0x05, 0x00, 0x00, 0x53, 0x55 };
      Chk(EntryHook(A3(f), bad8, 6, FakeLoadPre, &stub) == 0 && f[0] == 0x81, "load hook: other bytes, not installed");
      Chk(EntryHook(A3(f), fn, 6, FakeLoadPre, &stub) == 1 && f[0] == 0xE9 && f[5] == 0x90 && f[6] == 0x53, "load hook: entry jmp written");
      DWORD r = ((DWORD(__fastcall*)(P, P, DWORD, DWORD))(DWORD_PTR)f)((P)(DWORD_PTR)0x1234, 0, 1, 2);
      Chk(r == 0x1234 && g_fakeLoadCalls == 1, "load hook: pre ran once, the function ran with this and its args");
      if (stub) VirtualFree(stub, 0, MEM_RELEASE);
      VirtualFree(f, 0, MEM_RELEASE);
    } else Chk(false, "load hook: no executable page");
  }
  // sidecar text
  { char b[256]; g_shift[0] = -2048; g_shift[1] = 64; int sx = 0, sz = 0;
    Chk(FormatWindow(b, sizeof b, "0123456789abcdef-01234567", 0x1A2B3C4D5E6Full, "1f:120,-64") > 0 && ParseShift(b, &sx, &sz) && sx == -2048 && sz == 64, "window: sidecar line round trip");
    Chk(!KeyOk("0123456789ABCDEF-01234567") && !KeyOk("..\\x") && !KeyOk("0123456789abcdef") && !KeyOk("0123456789abcdef_01234567") && KeyOk("0123456789abcdef-01234567"),
        "window: only game guid '-' save hash (lower-case hex) names a file");
    // F1 (G-630): a line names one save: same ticks and witness; another clock, a witness prefix or a version-1 line do not
    Chk(WindowSameSave(b, 0x1A2B3C4D5E6Full, "1f:120,-64") == 1, "window: line names its own save");
    Chk(WindowSameSave(b, 0x1A2B3C4D5E70ull, "1f:120,-64") == 0 && WindowSameSave(b, 0x1A2B3C4D5E6Full, "1f:120,-6") == 0 && WindowSameSave(b, 0x1A2B3C4D5E6Full, "1f:120,-640") == 0,
        "window: other ticks or witness: another file");
    Chk(WindowSameSave("{\"atlasRebase\":1,\"key\":\"0123456789abcdef\",\"shift\":[0,0]}", 0, "1f:120,-64") == 0, "window: a version-1 line has no identity");
    Chk(WitnessOk("1f:120,-64") && WitnessOk("none") && !WitnessOk("") && !WitnessOk("a\"b") && !WitnessOk("a\\b"), "window: witness characters"); }
  g_shift[0] = s0; g_shift[1] = s1;
}
