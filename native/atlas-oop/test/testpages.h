// Synthetic P1 pages for the store checks (unit.cpp x64, roundtrip.cpp x86): an EA-shaped DBPF 2.0 package with the
// three resources of a page, the script stream RefPack-compressed, and its sealed 64-byte header. No game content.
#pragma once
#include "../../atlas/pagecore.h"
#include <stdio.h>
#include <string>
#include <vector>

struct TestPage {
  std::vector<BYTE> objects, script, table;  // decoded contents
  std::vector<BYTE> pkg;                     // the package as written
  PageHeader h;
};

// RefPack with literal blocks and one long back reference (4-byte command): enough to exercise the decoder's paths.
static inline std::vector<BYTE> TestRefPack(const std::vector<BYTE>& d, size_t lits) {
  std::vector<BYTE> s = { 0x10, 0xFB, (BYTE)(d.size() >> 16), (BYTE)(d.size() >> 8), (BYTE)d.size() };
  size_t i = 0;
  for (; i + 4 <= lits; ) { size_t n = lits - i >= 112 ? 112 : (lits - i) & ~(size_t)3; s.push_back((BYTE)(0xE0 | ((n - 4) >> 2))); s.insert(s.end(), d.begin() + i, d.begin() + i + n); i += n; }
  while (i < d.size()) {  // d repeats with period lits: copies of up to 1028 bytes from lits back
    size_t len = d.size() - i > 1028 ? 1028 : d.size() - i;
    if (len < 5) break;
    size_t off = lits - 1, l = len - 5;
    s.push_back((BYTE)(0xC0 | ((off >> 12) & 0x10) | ((l >> 6) & 0x0C))); s.push_back((BYTE)(off >> 8)); s.push_back((BYTE)off); s.push_back((BYTE)l);
    i += len;
  }
  size_t rest = d.size() - i;  // 0-4 bytes left: a 4-literal block, then the end command with up to 3
  if (rest == 4) { s.push_back(0xE0); s.insert(s.end(), d.begin() + i, d.end()); rest = 0; i = d.size(); }
  s.push_back((BYTE)(0xFC | rest)); s.insert(s.end(), d.begin() + i, d.end());
  return s;
}

// repeat: the script stream is a 400-byte block repeated (so the copy path runs); objBytes: object list size.
static inline TestPage MakeTestPage(u64 lotId, DWORD gen, DWORD linkStamp, size_t objBytes, size_t scriptBytes) {
  TestPage t;
  for (size_t i = 0; i < objBytes; i++) t.objects.push_back((BYTE)(i * 31 + gen));
  for (size_t i = 0; i < scriptBytes; i++) t.script.push_back((BYTE)((i % 400) * 7 + 1));
  for (size_t i = 0; i < 64; i++) t.table.push_back((BYTE)(255 - i));
  std::vector<BYTE> packed = TestRefPack(t.script, scriptBytes < 400 ? scriptBytes & ~(size_t)3 : 400);
  struct R { DWORD type, group; u64 inst; const std::vector<BYTE>* data; DWORD msz, comp; };
  R rs[3] = { { kTypeObjects, 0, lotId, &t.objects, (DWORD)t.objects.size(), 0x10000 },
              { kTypeScript, 0, 1, &packed, (DWORD)t.script.size(), 0x1FFFF },
              { kTypeTable, kTableGroup, lotId, &t.table, (DWORD)t.table.size(), 0x10000 } };
  t.pkg.assign(96, 0);
  memcpy(t.pkg.data(), "DBPF", 4);
  DWORD offs[3];
  for (int i = 0; i < 3; i++) { offs[i] = (DWORD)t.pkg.size(); t.pkg.insert(t.pkg.end(), rs[i].data->begin(), rs[i].data->end()); }
  DWORD ioff = (DWORD)t.pkg.size();
  std::vector<DWORD> idx = { 0 };
  for (int i = 0; i < 3; i++) {
    DWORD e[8] = { rs[i].type, rs[i].group, (DWORD)(rs[i].inst >> 32), (DWORD)rs[i].inst, offs[i], (DWORD)rs[i].data->size() | 0x80000000, rs[i].msz, rs[i].comp };
    idx.insert(idx.end(), e, e + 8);
  }
  t.pkg.insert(t.pkg.end(), (const BYTE*)idx.data(), (const BYTE*)(idx.data() + idx.size()));
  DWORD* d = (DWORD*)t.pkg.data();
  d[1] = 2; d[9] = 3; d[11] = (DWORD)(idx.size() * 4); d[16] = ioff;
  memset(&t.h, 0, sizeof t.h);
  t.h.lotId = lotId; t.h.generation = gen; t.h.worldHash = Fnv("TestWorld"); t.h.linkStamp = linkStamp;
  t.h.pkgLength = (DWORD)t.pkg.size(); t.h.pkgCrc = Crc32(t.pkg.data(), t.pkg.size()); t.h.objectCount = 12; t.h.censusHash = 0xC0FFEE;
  HeaderSeal(&t.h);
  return t;
}

static inline std::wstring TestPagePath(const std::wstring& dir, u64 lotId, DWORD gen) {
  wchar_t n[48]; swprintf_s(n, L"%016llx-%08lx.page", (unsigned long long)lotId, (unsigned long)gen);
  return dir + n;
}

static inline bool TestWrite(const std::wstring& path, const void* p, size_t n) {
  FILE* f = _wfopen(path.c_str(), L"wb");
  if (!f) return false;
  bool ok = fwrite(p, 1, n, f) == n;
  return fclose(f) == 0 && ok;
}

// Writes page and header into dir (which ends in a backslash). Returns the page path.
static inline std::wstring WriteTestPage(const std::wstring& dir, const TestPage& t) {
  std::wstring p = TestPagePath(dir, t.h.lotId, t.h.generation);
  TestWrite(p, t.pkg.data(), t.pkg.size());
  TestWrite(p + L".hdr", &t.h, sizeof t.h);
  return p;
}
