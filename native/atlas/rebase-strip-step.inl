// Live rebase R-9, the strip step (docs/022 §8.8.16), included by rebase.cpp after Verify, before the rollback. The
// entered strip is built as one main-thread step after Verify passes, all or nothing: EA's per-cell teardown frees the
// cell's physics shape and scene model, so pass P's list and the snapshot are re-pointed at the new shape (R-8's model
// list follows in R9ModelSwap; models are never in pass V's list, R-8's gate refuses that). A failed step or check is a
// FAIL: the rollback rebuilds the cells that wrapped in (R9Undo, main thread) before R-8 and the snapshot go back.

// Pass P items and their snapshot slots: the shape EA's rebuild replaced (old is freed) becomes the new one. The
// snapshot keeps its gate values, so a rollback writes the old place into the new shape, as it would into the old one.
static void R9Remap(DWORD old, DWORD now) {
  if (!old || old == now) return;
  for (int i = 0; i < g_r.n[PS_P]; i++) if (g_r.items[PS_P] && g_r.items[PS_P][i].p == old) g_r.items[PS_P][i].p = now;
  for (int i = 0; i < g_nSnap; i++) if (g_snap[i].holder == H_SHAPE && g_snap[i].addr == old + g_snap[i].off) g_snap[i].addr = now + g_snap[i].off;
}
// descriptor d's new shape (+0x38) and the cell's clone cs both reference the descriptor's kd-tree (+0x30) at +0x60
static bool R9KdOk(DWORD d, DWORD cs) {
  const DWORD kd = RD(d + 0x30), ds = RD(d + 0x38);
  return kd && ds && cs && Readable(ds, 0x70) && Readable(cs, 0x70) && RD(ds + 0x60) == kd && RD(cs + 0x60) == kd;
}
// After the build: every entered cell at its slot place (x, z, rect), with a shape that pass P now lists, and its R-7
// source as planned. Returns the number of cells that differ (logged).
static int R9Check() {
  int bad = 0;
  for (int i = 0; i < g_r9.n; i++) {
    const R9Cell& e = g_r9.c[i]; const DWORD c = RD(RD(g_r9.owner + 0xB0) + 4 * e.slot);
    int sx = 0, sz = 0; R7Src(c, &sx, &sz);
    bool listed = false; for (int k = 0; k < g_r.n[PS_P] && !listed; k++) listed = g_r.items[PS_P][k].p == RD(c + 0x70);
    // live: the descriptor's new shape and the cell's physics clone both hold the new kd-tree (shape +0x60 = descriptor
    // +0x30; 0xC2A840 / clone copy ctor 0x682950), so nothing references the kd-tree the teardown released
    const bool kdOk = !R9GridLive() || R9KdOk(RD(g_r9.td + 0xAC) + 0x70 * e.slot, RD(c + 0x70));
    const bool ok = (int)RD(c + 4) == e.x && (int)RD(c + 8) == e.z && (int)RD(c + 0x40) == e.x && (int)RD(c + 0x44) == e.z &&
                    RD(c + 0x70) && listed && sx == e.sx && sz == e.sz && kdOk;
    if (!ok && bad++ < 4) Log("R-9 check: slot %d at (%d, %d) source (%d, %d), want (%d, %d) source (%d, %d), shape 0x%08lX listed %d kd-tree %d", e.slot,
                              (int)RD(c + 4), (int)RD(c + 8), sx, sz, e.x, e.z, e.sx, e.sz, RD(c + 0x70), listed, kdOk);
  }
  return bad + GsR9Check();   // G-627: physics realm and clone user data (rebase-gaps.inl)
}
// The step itself (main thread, one slice): 1 built and checked.
static int R9Step() {
  const int built = R9Build(), bad = R9Check(), re = built && !bad ? WrReenter() : 0, sea = built && !bad && re ? SeaStep(g_r.d[0][0], g_r.d[0][1]) : 0;
  Log("R-9 step: %d cells built, %d differ from the plan%s", g_r9.built, bad, built && !bad ? "" : ": FAIL (rollback rebuilds the cells that wrapped in)");
  if (built && !bad && g_r9gN) R9HashStrip();   // the window half of the live comparison (tools/strip-compare.ts)
  if (built && !bad && !re) Log("R-9 FAIL re-entry of held roads and ponds (rollback)");
  if (built && !bad && re && !sea) Log("R-9 FAIL sea tiles not rebuilt (rollback)");
  return built && !bad && re && sea;
}
