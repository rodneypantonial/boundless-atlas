// Offline self-check of native/atlas/predictcore.h (docs/050 PS-4): split header / index parse, lot ranges, request
// ring, read-ahead cap. Synthetic packages only; no EA bytes.
//   native\atlas\test-predict\build.cmd
#include <stdio.h>
#include <string.h>
#include <vector>
#include "../predictcore.h"

static int g_checks, g_fails;
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; printf("FAIL %s\n", what); } }

struct E { ps_u32 type; ps_u64 inst; ps_u32 off, fsz; };
// builds a DBPF 2.0 file image: 96-byte header, data area, index (flags 0: every entry 8 words)
static std::vector<unsigned char> Package(const std::vector<E>& es, ps_u32 dataSize, bool constType) {
  std::vector<unsigned char> f(96 + dataSize, 0);
  memcpy(&f[0], "DBPF", 4); *(ps_u32*)&f[4] = 2;
  std::vector<ps_u32> idx;
  ps_u32 flags = constType ? 1u : 0u;
  idx.push_back(flags);
  if (constType) idx.push_back(es.empty() ? 0 : es[0].type);
  for (const E& e : es) {
    if (!constType) idx.push_back(e.type);
    idx.push_back(0); idx.push_back((ps_u32)(e.inst >> 32)); idx.push_back((ps_u32)e.inst);
    idx.push_back(e.off); idx.push_back(e.fsz | 0x80000000u); idx.push_back(e.fsz); idx.push_back(0);
  }
  ps_u32 ioff = (ps_u32)f.size(), isize = (ps_u32)(idx.size() * 4);
  f.resize(f.size() + isize);
  memcpy(&f[ioff], idx.data(), isize);
  *(ps_u32*)&f[36] = (ps_u32)es.size(); *(ps_u32*)&f[44] = isize; *(ps_u32*)&f[64] = ioff;
  return f;
}

int main() {
  const ps_u64 A = 0x1122334455667788ull, B = 0x0000000100000002ull;
  for (int variant = 0; variant < 2; variant++) {
    std::vector<E> es = { { 0x4D1A5589, A, 96, 100 }, { 7, B, 196, 50 }, { 0x06B981ED, A, 246, 40 }, { 9, A, 196 + 50 + 40, 10 },
                          { 3, B, 400, 0 }, { 5, A, 1000000, 10 } };   // last one outside the file: dropped
    if (variant) for (E& e : es) e.type = 0x4D1A5589;              // constant-type index form
    std::vector<unsigned char> f = Package(es, 400, variant == 1);
    ps_u32 count, ioff, isize;
    Chk(PsHeader(f.data(), f.size(), &count, &ioff, &isize) == 0 && count == 6, "header parsed");
    std::vector<PsEntry> out(count);
    int n = PsIndex(&f[ioff], isize, count, f.size(), out.data(), (int)count);
    Chk(n == 5, "entries outside the file are dropped");
    PsSort(out.data(), n);
    PsRange r[8]; ps_u64 bytes = 0;
    int k = PsLotRanges(out.data(), n, A, r, 8, &bytes);
    // A: 96+100 (alone), then 246+40 and 286+10 merge into one range
    Chk(k == 2 && r[0].off == 96 && r[0].len == 100 && r[1].off == 246 && r[1].len == 50 && bytes == 150, "lot A ranges merged, sizes summed");
    k = PsLotRanges(out.data(), n, B, r, 8, &bytes);
    Chk(k == 1 && r[0].off == 196 && r[0].len == 50 && bytes == 50, "lot B: zero-size entry skipped");
    Chk(PsLotRanges(out.data(), n, 42, r, 8, &bytes) == 0 && bytes == 0, "unknown lot has no range");
    k = PsLotRanges(out.data(), n, A, r, 1, &bytes);
    Chk(k == 1 && bytes == 100, "range cap: later ranges not counted");
    Chk(PsIndex(&f[ioff], isize - 8, count, f.size(), out.data(), (int)count) == -1, "short index refused");
  }
  {
    unsigned char h[96] = { 0 };
    ps_u32 c, o, s;
    memcpy(h, "DBPF", 4); *(ps_u32*)(h + 4) = 3;
    Chk(PsHeader(h, 1000, &c, &o, &s) == -1, "wrong version refused");
    *(ps_u32*)(h + 4) = 2; *(ps_u32*)(h + 36) = 1; *(ps_u32*)(h + 44) = 64; *(ps_u32*)(h + 64) = 990;
    Chk(PsHeader(h, 1000, &c, &o, &s) == -2, "index past the end refused");
  }
  {
    PsRing r; memset(&r, 0, sizeof r);
    Chk(PsRingAdd(&r, 5) == 1 && PsRingAdd(&r, 5) == 0 && PsRingAdd(&r, 6) == 1 && r.n == 2, "ring de-duplicates");
    Chk(PsRingCancel(&r, 5) == 1 && PsRingCancel(&r, 5) == 0 && r.n == 1, "cancel drops one");
    Chk(PsRingTake(&r) == 6 && PsRingTake(&r) == 0, "take oldest, then empty");
    int added = 0; for (int i = 1; i <= kPsRing + 3; i++) added += PsRingAdd(&r, (ps_u64)i) == 1;
    Chk(added == kPsRing && PsRingAdd(&r, 999) == -1, "ring full refuses");
    Chk(PsRingTake(&r) == 1 && PsRingAdd(&r, 999) == 1, "wraps after a take");
    int seen = 0; ps_u64 last = 0, v; while ((v = PsRingTake(&r)) != 0) { seen++; last = v; }
    Chk(seen == kPsRing && last == 999, "order kept across the wrap");
  }
  {
    PsMeter m; memset(&m, 0, sizeof m);
    const ps_u64 cap = 1000;
    Chk(PsMeterAllow(&m, 100, 600, cap) && !PsMeterAllow(&m, 101, 500, cap) && PsMeterAllow(&m, 101, 400, cap), "cap over 60 s");
    Chk(!PsMeterAllow(&m, 159, 1, cap), "still full 59 s later");
    Chk(PsMeterAllow(&m, 160, 600, cap), "the first second left the window");
    Chk(PsMeterAllow(&m, 1000, 1000, cap), "a long gap clears every slot");
  }
  printf("predict core self-check: %s %d checks, %d failed\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
