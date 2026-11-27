// Pure part of the predictive read-ahead (docs/050 PS-4): DBPF index from a header and an index block read apart
// (a world file is hundreds of MB, so it is never read or mapped whole), the byte ranges of one lot, a request ring
// with de-duplication and cancellation, and the per-minute read-ahead cap. No EA types, no Windows calls:
// native/atlas/test-predict checks it offline.
#pragma once
#include <string.h>
#include <stdlib.h>

typedef unsigned long long ps_u64;
typedef unsigned int ps_u32;

// one index entry we keep: instance, offset, stored size (16 bytes; the world file's entry count is the size counter)
struct PsEntry { ps_u64 inst; ps_u32 off, fsz; };

// Header fields of a DBPF 2.0 package (pagecore.h DbpfWalk reads the same offsets from a whole buffer).
// Returns 0 and the index offset and size, or a negative code: -1 not DBPF 2, -2 index outside the file.
static inline int PsHeader(const unsigned char* h96, ps_u64 fileSize, ps_u32* count, ps_u32* ioff, ps_u32* isize) {
  if (memcmp(h96, "DBPF", 4) || *(const ps_u32*)(h96 + 4) != 2) return -1;
  *count = *(const ps_u32*)(h96 + 36); *isize = *(const ps_u32*)(h96 + 44); *ioff = *(const ps_u32*)(h96 + 64);
  if (!*count) return 0;
  if (*ioff < 96 || *isize < 4 || (ps_u64)*ioff + *isize > fileSize) return -2;
  return 0;
}

// Walks an index block (the bytes at ioff, isize long) as DbpfWalk does and keeps (instance, offset, size) of every
// entry whose bytes lie inside the file. Returns the entries kept, or -1 when the block is short or damaged.
static inline int PsIndex(const unsigned char* idx, ps_u32 isize, ps_u32 count, ps_u64 fileSize, PsEntry* out, int cap) {
  const ps_u32* q = (const ps_u32*)idx, * end = (const ps_u32*)(idx + (isize & ~3u));
  if (q >= end) return -1;
  ps_u32 flags = *q++, k[4] = { 0, 0, 0, 0 };
  for (int i = 0; i < 4; i++) if (flags & (1u << i)) { if (q >= end) return -1; k[i] = *q++; }
  int n = 0;
  for (ps_u32 e = 0; e < count; e++) {
    ps_u32 f[4];
    for (int i = 0; i < 4; i++) if (flags & (1u << i)) f[i] = k[i]; else { if (q >= end) return -1; f[i] = *q++; }
    if (q + 4 > end) return -1;
    ps_u32 off = q[0], fsz = q[1] & 0x7FFFFFFF; q += 4;
    if ((ps_u64)off + fsz > fileSize) continue;
    if (n < cap) { out[n].inst = (ps_u64)f[2] << 32 | f[3]; out[n].off = off; out[n].fsz = fsz; n++; }
  }
  return n;
}

static inline int PsCmpEntry(const void* a, const void* b) {
  const PsEntry* x = (const PsEntry*)a, * y = (const PsEntry*)b;
  if (x->inst != y->inst) return x->inst < y->inst ? -1 : 1;
  return x->off < y->off ? -1 : x->off > y->off ? 1 : 0;
}
static inline void PsSort(PsEntry* e, int n) { qsort(e, (size_t)n, sizeof *e, PsCmpEntry); }

// The byte ranges of one lot: every entry whose instance is the lot id (EA keys a lot's resources in the world file by
// the lot id, docs/016 step 1), adjacent ranges merged. e must be sorted (PsSort). Returns the range count; *bytes = sum.
struct PsRange { ps_u32 off, len; };
static inline int PsLotRanges(const PsEntry* e, int n, ps_u64 lot, PsRange* out, int cap, ps_u64* bytes) {
  int lo = 0, hi = n;
  while (lo < hi) { int m = (lo + hi) / 2; if (e[m].inst < lot) lo = m + 1; else hi = m; }
  int k = 0; *bytes = 0;
  for (int i = lo; i < n && e[i].inst == lot; i++) {
    if (!e[i].fsz) continue;
    if (k && out[k - 1].off + out[k - 1].len == e[i].off) out[k - 1].len += e[i].fsz;
    else if (k < cap) { out[k].off = e[i].off; out[k].len = e[i].fsz; k++; }
    else continue;
    *bytes += e[i].fsz;
  }
  return k;
}

// Request ring: lot ids waiting for the worker, oldest first. Add refuses a duplicate (1 = added, 0 = already
// queued, -1 = full); Cancel drops one (1 = dropped); Take hands out the oldest (0 = empty).
enum { kPsRing = 32 };
struct PsRing { ps_u64 lot[kPsRing]; int head, n; };
static inline int PsRingAdd(PsRing* r, ps_u64 lot) {
  for (int i = 0; i < r->n; i++) if (r->lot[(r->head + i) % kPsRing] == lot) return 0;
  if (r->n == kPsRing) return -1;
  r->lot[(r->head + r->n++) % kPsRing] = lot;
  return 1;
}
static inline int PsRingCancel(PsRing* r, ps_u64 lot) {
  for (int i = 0; i < r->n; i++) {
    if (r->lot[(r->head + i) % kPsRing] != lot) continue;
    for (int j = i; j < r->n - 1; j++) r->lot[(r->head + j) % kPsRing] = r->lot[(r->head + j + 1) % kPsRing];
    r->n--;
    return 1;
  }
  return 0;
}
static inline ps_u64 PsRingTake(PsRing* r) {
  if (!r->n) return 0;
  ps_u64 v = r->lot[r->head]; r->head = (r->head + 1) % kPsRing; r->n--;
  return v;
}

// Read-ahead cap: bytes read ahead in the last 60 s (one slot per second). Allow = the read fits the cap.
struct PsMeter { ps_u64 slot[60]; ps_u64 lastSec; };
static inline void PsMeterAt(PsMeter* m, ps_u64 sec) {
  if (sec <= m->lastSec) return;
  ps_u64 gap = sec - m->lastSec;
  for (ps_u64 i = 1; i <= gap && i <= 60; i++) m->slot[(m->lastSec + i) % 60] = 0;
  m->lastSec = sec;
}
static inline ps_u64 PsMeterSum(const PsMeter* m) { ps_u64 s = 0; for (int i = 0; i < 60; i++) s += m->slot[i]; return s; }
static inline bool PsMeterAllow(PsMeter* m, ps_u64 sec, ps_u64 bytes, ps_u64 capBytes) {
  PsMeterAt(m, sec);
  if (PsMeterSum(m) + bytes > capBytes) return false;
  m->slot[sec % 60] += bytes;
  return true;
}
