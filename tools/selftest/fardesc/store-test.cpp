// Offline self-check of the far description store's native half (native/atlas/fardesc.cpp, docs/045 MH-3, MH-8):
// put / get / drop round trip, key and length refusals, scan, commit (work -> save) and begin (save -> work),
// a commit cut between its two renames, clean. Runs against a scratch root (FD_TEST_ROOT), never the player's folder.
// Built and run by store.cmd next to this file.
#define FD_SELFTEST 1
#include "../../../native/atlas/fardesc.cpp"
#include <stdio.h>

bool AtlasIcallsAdd(int, const char*, const AtlasIcall*, int) { return true; }
void AtlasPatchRegister(const char*, AtlasInstallFn) {}
bool AtlasStartBoot(LPTHREAD_START_ROUTINE) { return true; }

struct FakeStr { void* vt; int len; wchar_t s[64]; };
struct FakeArr { void* vt; void* sync; void* bounds; unsigned int max; unsigned char d[4096]; };

static int g_checks, g_fails;
static void Check(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; printf("FAIL %s\n", what); } }

static FakeStr Str(const char* a) { FakeStr s = {}; s.len = (int)strlen(a); for (int i = 0; i < s.len; i++) s.s[i] = (wchar_t)a[i]; return s; }

int main() {
  wchar_t root[MAX_PATH];
  if (!GetEnvironmentVariableW(L"FD_TEST_ROOT", root, MAX_PATH)) { printf("FD_TEST_ROOT not set\n"); return 2; }
  wcscpy(g_fdDir, root); wcscat(g_fdDir, L"\\");
  CreateDirectoryW(root, NULL);
  FakeStr key = Str("00000000000000f1"), bad = Str("00000000000000F1"), shortk = Str("abc"), slash = Str("..\\..\\..\\x12345");
  static FakeArr a, b;
  a.max = 4096; for (int i = 0; i < 3000; i++) a.d[i] = (unsigned char)(i * 13);
  IcFdClean();
  Check(IcFdBegin(&key) == 0, "begin on a new key: empty store");
  Check(IcFdPut(&key, 0x1122334455667788ULL, &a, 3000) == 0, "put");
  Check(IcFdPut(&bad, 1, &a, 10) == 7 && IcFdPut(&shortk, 1, &a, 10) == 7 && IcFdPut(&slash, 1, &a, 10) == 7, "upper-case, short and path keys refused");
  Check(IcFdPut(&key, 2, &a, 5000) == 2, "length over the array's max_length refused");
  Check(IcFdPut(&key, 2, &a, 0) == 1, "empty record refused");
  Check(IcFdGetLen(&key, 0x1122334455667788ULL) == 3000, "get length");
  b.max = 2999; Check(IcFdGetCopy(&b) == -1, "copy into a short array refused");
  Check(IcFdGetLen(&key, 0x1122334455667788ULL) == 3000, "get length again");
  b.max = 4096; int got = IcFdGetCopy(&b);
  Check(got == 3000 && !memcmp(a.d, b.d, 3000), "copy round trip");
  Check(IcFdGetCopy(&b) == -1, "one copy per read: the native buffer is freed");
  Check(IcFdGetLen(&key, 99) == -1, "missing record = -1");
  Check(IcFdPut(&key, 5, &a, 100) == 0 && IcFdScan(&key) == 2, "scan counts records");
  unsigned long long i0 = IcFdScanId(0), i1 = IcFdScanId(1);
  Check((i0 == 5 && i1 == 0x1122334455667788ULL) || (i1 == 5 && i0 == 0x1122334455667788ULL), "scan ids");
  Check(IcFdScanId(2) == 0 && IcFdScanId(-1) == 0, "scan id out of range = 0");
  Check(IcFdCommit(&key, &key) == 0, "commit");
  Check(IcFdDrop(&key, 5) == 0 && IcFdDrop(&key, 5) == 0 && IcFdScan(&key) == 1, "drop, drop again is ok");
  Check(IcFdBegin(&key) == 2 && IcFdScan(&key) == 2, "begin restores the saved set (the drop after the save is undone)");
  // a commit cut after save -> save.old: begin puts save.old back
  wchar_t s[MAX_PATH], o[MAX_PATH];
  _snwprintf(s, MAX_PATH, L"%s\\00000000000000f1\\save", root); _snwprintf(o, MAX_PATH, L"%s\\00000000000000f1\\save.old", root);
  Check(MoveFileExW(s, o, 0) != 0, "test setup: cut commit");
  Check(IcFdBegin(&key) == 2, "begin after a cut commit restores save.old");
  Check(GetFileAttributesW(o) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(s) != INVALID_FILE_ATTRIBUTES, "save.old gone, save back");
  // a record in FarDescCore.Encode's layout: header, Sims section (one id), facets section (one row), CRC
  static FakeArr r; r.max = 4096;
  unsigned char* p = r.d; int at = 0;
  auto u32 = [&](unsigned int v) { for (int i = 0; i < 4; i++) p[at++] = (unsigned char)(v >> (8 * i)); };
  auto u64 = [&](unsigned long long v) { u32((unsigned int)v); u32((unsigned int)(v >> 32)); };
  u32(0x31524446u); u32(1); u64(77); u64(88); u64(99); u32(2);
  u32(1); u32(8); u64(0xABCDEF0123456789ULL);
  u32(2); u32(64); for (int w = 0; w < 8; w++) u64(0x1000ULL + w);
  u32(Crc32(p, (size_t)at));
  Check(IcFdPut(&key, 77, &r, at) == 0 && IcFdFacetLoad(&key, 77) == 1, "facet load of a valid record: one Sim");
  Check(IcFdFacetWord(0, 0) == 0x1000ULL && IcFdFacetWord(0, 7) == 0x1007ULL && IcFdFacetWord(1, 0) == 0 && IcFdFacetWord(0, 8) == 0, "facet words");
  Check(g_fdBuf == NULL, "facet load frees the record buffer");
  r.d[40] ^= 1;
  Check(IcFdPut(&key, 78, &r, at) == 0 && IcFdFacetLoad(&key, 78) == -3 && IcFdFacetWord(0, 0) == 0, "a flipped bit fails the native CRC");
  Check(IcFdFacetLoad(&key, 79) == -1, "facet load of a missing record = -1");
  // Save As: the work folder of the load key becomes the save of a new key, and play goes on under the new key
  FakeStr key2 = Str("00000000000000f2");
  Check(IcFdCommit(&key, &key2) == 0 && IcFdScan(&key2) == IcFdScan(&key) && IcFdBegin(&key2) == IcFdScan(&key), "Save As: store copied to the new key, saved there");
  Check(IcFdClean() == 2 && IcFdScan(&key) == 0, "clean removes the key folders");
  printf("fardesc store selftest: %s (%d checks, %d failed)\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
