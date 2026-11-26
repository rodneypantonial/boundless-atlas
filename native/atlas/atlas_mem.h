// Readable check shared by every atlas.asi file (was one copy per file, each checking only the first memory region).
// True when [addr, addr + n) is committed and readable over every region it spans: VirtualQuery describes one region
// of equal attributes, so a block that crosses into the next region (Mono heap sections, adjacent allocations with
// other protections) needs one query per region. Self-check: tools/selftest/readable/run.cmd.
#pragma once
#include <windows.h>

static inline bool AtlasReadable(DWORD_PTR addr, SIZE_T n) {
  if (!addr || addr + n < addr) return false;
  DWORD_PTR end = addr + (n ? n : 1);
  for (DWORD_PTR a = addr; a < end;) {
    MEMORY_BASIC_INFORMATION m;
    if (!VirtualQuery((void*)a, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    DWORD_PTR next = (DWORD_PTR)m.BaseAddress + m.RegionSize;
    if (next <= a) return false;
    a = next;
  }
  return true;
}
