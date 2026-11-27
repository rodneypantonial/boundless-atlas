// One wait and one registration path for every internal call atlas.asi gives the script half (atlas.cpp).
//
// AtlasIcallsAdd waits (5 ms poll, a log line every 10 s, a timeout line at 600 s) until the script domain exists,
// registers the group's calls with mono_add_internal_call, then sets the group's bit. The first group also registers
// Atlas.AtlasNative::Registered(group), which answers that bit: the script half asks it (once per process, cached,
// mods/atlas/src/AtlasNative.cs) before it calls anything of a group, so it never calls a missing internal call. On TS3's
// Mono the first call of a missing one throws MissingMethodException, every later call jumps to address 0 (docs/031 §12).
#pragma once
#include <windows.h>

struct AtlasIcall { const char* name; const void* fn; };

// Bit numbers; mods/atlas/src/AtlasNative.cs has the same numbers.
enum { kIcGroupLog = 1, kIcGroupP1 = 2, kIcGroupOop = 3, kIcGroupFreeze = 4, kIcGroupRebase = 5, kIcGroupRings = 6, kIcGroupSeed = 7, kIcGroupBorn = 8, kIcGroupReader = 9, kIcGroupPlace = 10, kIcGroupFarDesc = 11, kIcGroupStream = 12 }; // 13: kIcGroupLongRoute (feature/long-route-build-1127)

// Steam 1.67 only (the caller checks the link stamp first). False: not registered (its line in atlas.log says why).
bool AtlasIcallsAdd(int group, const char* who, const AtlasIcall* ics, int n);

// Starts a thread that may register internal calls: counted until it returns, so Registered(0) can say when every
// group is final (bit 0: no counted boot runs; bit 1: also the patch registry released or stood down; atlas.cpp).
HANDLE AtlasIcBoot(LPTHREAD_START_ROUTINE fn);
