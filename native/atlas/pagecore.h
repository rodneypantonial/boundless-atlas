// Page core: the P1 page format and its checks (docs/020 §4), one source compiled twice (docs/025 §3.3):
//   x86 into atlas.asi (pagedlots.cpp: page-out check, the probe's read-back; oop.cpp: Hello)
//   x64 into the store plugin atlas-oop.dll (native/atlas-oop: Verify, Prepare)
// Both builds pass ATLAS_PAGECORE_HASH, an FNV-1a of this file's text (pagecore-hash.ts, line ends as LF), and the
// store's Hello refuses a plugin whose hash differs, so the two sides never check pages with different code.
// Pure functions only: no game address, no file I/O, no allocation.
#pragma once
#include <windows.h>
#include <string.h>

typedef unsigned __int64 u64;

// ---- page format: ours is the 64-byte header file; the page itself is an EA package written by EA's code ----
//
//   <lotid16>-<gen8>.page       EA package (DBPF 2.0): object list (0x4D1A5589, lot id), script stream (0x06B981ED, 1),
//                               resource table (0x05ED1226, group 0xF0B54D, lot id)
//   <lotid16>-<gen8>.page.hdr   PageHeader below, written last: a page without a valid header does not exist
#pragma pack(push, 1)
struct PageHeader {
  DWORD magic;        // 'ATLP'
  WORD version, size; // 1, 64
  u64 lotId;
  DWORD generation, worldHash;
  u64 gameGuid, simTicks;
  DWORD linkStamp;    // TS3W.exe build the page was written by
  DWORD pkgLength, pkgCrc;
  DWORD objectCount, censusHash; // FNV-1a over the sorted "id:class" lines (script half)
  DWORD headerCrc;    // CRC-32 of the 60 bytes before it
};
#pragma pack(pop)
static_assert(sizeof(PageHeader) == 64, "PageHeader: one layout for x86 and x64");
static const DWORD kMagic = 0x504C5441, kTypeObjects = 0x4D1A5589, kTypeScript = 0x06B981ED, kTypeTable = 0x05ED1226, kTableGroup = 0x00F0B54D;
static const DWORD kPageFormat = 1;

static inline DWORD Crc32(const BYTE* p, size_t n) {
  DWORD c = 0xFFFFFFFF;
  for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320 & (0 - (c & 1))); }
  return ~c;
}
static inline DWORD Fnv(const char* s) { DWORD h = 2166136261u; for (; *s; s++) { h ^= (BYTE)*s; h *= 16777619u; } return h; }

static inline void HeaderSeal(PageHeader* h) { h->magic = kMagic; h->version = 1; h->size = sizeof *h; h->headerCrc = Crc32((const BYTE*)h, 60); }
// NULL = good; else the reason the header is refused
static inline const char* HeaderCheck(const PageHeader* h, size_t n, DWORD linkStamp) {
  if (n != sizeof *h) return "length";
  if (h->magic != kMagic) return "magic";
  if (h->version != 1 || h->size != sizeof *h) return "version";
  if (h->headerCrc != Crc32((const BYTE*)h, 60)) return "header crc";
  if (!h->lotId || !h->generation || !h->pkgLength) return "empty field";
  if (h->linkStamp != linkStamp) return "game build";
  return NULL;
}

// DBPF 2.0 index walk. Returns the resource count, -1 when the bytes are not a complete package. each (may be NULL)
// sees every entry: offset, stored size, memory size and the compression word (low 16 bits: 0 stored, 0xFFFF RefPack).
struct DbpfEntry { DWORD type, group; u64 inst; DWORD off, fsz, msz, comp; };
typedef void (*DbpfEach)(const DbpfEntry& e, void* ctx);
static inline int DbpfWalk(const BYTE* p, size_t n, DbpfEach each, void* ctx) {
  if (n < 96 || memcmp(p, "DBPF", 4) || *(const DWORD*)(p + 4) != 2) return -1;
  DWORD count = *(const DWORD*)(p + 36), isize = *(const DWORD*)(p + 44), ioff = *(const DWORD*)(p + 64);
  if (!count) return 0;
  if (ioff < 96 || isize < 4 || (u64)ioff + isize > n) return -1;
  const DWORD* q = (const DWORD*)(p + ioff), * end = (const DWORD*)(p + ioff + (isize & ~3u));
  DWORD flags = *q++, k[4] = { 0, 0, 0, 0 };
  for (int i = 0; i < 4; i++) if (flags & (1u << i)) { if (q >= end) return -1; k[i] = *q++; }
  for (DWORD e = 0; e < count; e++) {
    DWORD f[4];
    for (int i = 0; i < 4; i++) if (flags & (1u << i)) f[i] = k[i]; else { if (q >= end) return -1; f[i] = *q++; }
    if (q + 4 > end) return -1;
    DbpfEntry x = { f[0], f[1], (u64)f[2] << 32 | f[3], q[0], q[1] & 0x7FFFFFFF, q[2], q[3] }; q += 4; // offset, file size, memory size, compression words
    if ((u64)x.off + x.fsz > n) return -1;
    if (each) each(x, ctx);
  }
  return (int)count;
}

// For each resource that matches (type, instance) *size gets its stored size. cb (may be NULL) sees every entry.
typedef void (*DbpfCb)(DWORD type, DWORD group, u64 inst, DWORD size);
struct DbpfFind { DWORD type; u64 inst; DWORD* size; DbpfCb cb; };
static inline void DbpfFindEach(const DbpfEntry& e, void* ctx) {
  const DbpfFind* f = (const DbpfFind*)ctx;
  if (f->cb) f->cb(e.type, e.group, e.inst, e.fsz);
  if (f->size && e.type == f->type && e.inst == f->inst) *f->size = e.fsz;
}
static inline int Dbpf(const BYTE* p, size_t n, DWORD type, u64 inst, DWORD* size, DbpfCb cb) {
  if (size) *size = 0;
  DbpfFind f = { type, inst, size, cb };
  return DbpfWalk(p, n, DbpfFindEach, &f);
}

// RefPack (EA's LZ77 variant, the 0xFFFF compression of a DBPF 2.0 entry). Returns the decoded length, or -1 when the
// stream is malformed or would not fit in cap. With out == NULL only the header is read (the decoded length).
static inline long long RefPack(const BYTE* s, size_t n, BYTE* out, size_t cap) {
  if (n < 5 || s[1] != 0xFB) return -1;
  size_t w = (s[0] & 0x80) ? 4 : 3, i = 2 + ((s[0] & 0x01) ? w : 0);
  if (i + w > n) return -1;
  size_t len = 0;
  for (size_t k = 0; k < w; k++) len = len << 8 | s[i++];
  if (!out) return (long long)len;
  if (len > cap) return -1;
  size_t o = 0;
  for (;;) {
    if (i >= n) return -1;
    BYTE b0 = s[i];
    size_t lit, copy = 0, off = 0, used;
    if (b0 < 0x80) { if (i + 2 > n) return -1; lit = b0 & 3; copy = ((b0 >> 2) & 7) + 3; off = ((size_t)(b0 & 0x60) << 3) + s[i + 1] + 1; used = 2; }
    else if (b0 < 0xC0) { if (i + 3 > n) return -1; lit = (s[i + 1] >> 6) & 3; copy = (b0 & 0x3F) + 4; off = ((size_t)(s[i + 1] & 0x3F) << 8) + s[i + 2] + 1; used = 3; }
    else if (b0 < 0xE0) { if (i + 4 > n) return -1; lit = b0 & 3; copy = ((size_t)(b0 & 0x0C) << 6) + s[i + 3] + 5; off = ((size_t)(b0 & 0x10) << 12) + ((size_t)s[i + 1] << 8) + s[i + 2] + 1; used = 4; }
    else if (b0 < 0xFC) { lit = ((size_t)(b0 & 0x1F) << 2) + 4; used = 1; }
    else { lit = b0 & 3; used = 1; }
    i += used;
    if (i + lit > n || o + lit > len) return -1;
    memcpy(out + o, s + i, lit); i += lit; o += lit;
    if (b0 >= 0xFC) return o == len ? (long long)o : -1;
    if (off > o || o + copy > len) return -1;
    for (size_t k = 0; k < copy; k++, o++) out[o] = out[o - off]; // byte by byte: the ranges may overlap
  }
}
