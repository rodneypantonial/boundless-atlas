// Offline self-check of native/atlas/atlas_mem.h AtlasReadable: a range that crosses from one committed region into
// the next (other protection = other region) is readable; one that reaches a guard, no-access or reserved page is not.
// The old per-file helpers checked only the first region and refused the crossing case.
#include "../../../native/atlas/atlas_mem.h"
#include <stdio.h>

static int g_checks, g_fails;
static void Check(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; printf("FAIL %s\n", what); } }

int main() {
  SYSTEM_INFO si; GetSystemInfo(&si);
  const SIZE_T pg = si.dwPageSize;
  BYTE* b = (BYTE*)VirtualAlloc(NULL, pg * 5, MEM_RESERVE, PAGE_NOACCESS);
  if (!b) { printf("VirtualAlloc failed\n"); return 2; }
  VirtualAlloc(b, pg, MEM_COMMIT, PAGE_READWRITE);                       // page 0: rw
  VirtualAlloc(b + pg, pg, MEM_COMMIT, PAGE_READONLY);                   // page 1: ro (a second region)
  VirtualAlloc(b + 2 * pg, pg, MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD); // page 2: guard
  VirtualAlloc(b + 3 * pg, pg, MEM_COMMIT, PAGE_NOACCESS);               // page 3: no access; page 4 reserved only
  DWORD_PTR a = (DWORD_PTR)b;
  Check(AtlasReadable(a + 16, 64), "inside one region");
  Check(AtlasReadable(a + pg - 8, 16), "across rw -> ro regions (the old helpers refused this)");
  Check(AtlasReadable(a, 2 * pg), "two whole regions");
  Check(!AtlasReadable(a + 2 * pg - 8, 16), "into a guard page");
  Check(!AtlasReadable(a + 3 * pg + 4, 4), "no-access page");
  Check(!AtlasReadable(a + 4 * pg, 4), "reserved, not committed");
  Check(!AtlasReadable(0, 4), "null");
  Check(!AtlasReadable((DWORD_PTR)-8, 16), "wraps the address space");
  Check(AtlasReadable(a, 0), "zero length inside a committed page");
  VirtualFree(b, 0, MEM_RELEASE);
  printf("atlas_mem readable selftest: %s (%d checks, %d failed)\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
