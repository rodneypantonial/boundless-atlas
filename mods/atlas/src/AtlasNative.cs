using System;
using System.Runtime.CompilerServices;

namespace Atlas
{
    // atlas.asi registers every group of internal calls through one wait (atlas.cpp AtlasIcallsAdd, atlas_icall.h) and then
    // sets the group's flag; Registered(group) answers it. On TS3's Mono the first call of a missing internal call throws
    // MissingMethodException and every later call jumps to address 0 (a crash no catch stops, docs/031 §12). So nothing
    // calls a group before Has(group) says yes, and Registered itself is called the first time inside a catch, once.
    public static class AtlasNative
    {
        // group numbers, as atlas_icall.h
        public const int kLog = 1, kP1 = 2, kOop = 3, kFreeze = 4, kRebase = 5, kRings = 6, kSeed = 7, kBorn = 8, kReader = 9, kPlace = 10, kFarDesc = 11;

        // Registered by atlas.asi (mono_add_internal_call) as soon as the script domain exists, whatever the switches say.
        // Always-on script code (SaveBracket) logs through this; PagedLots.Native.Log stays for Probe=1 code.
        [MethodImpl(MethodImplOptions.InternalCall)] static extern void Log(string line);
        [MethodImpl(MethodImplOptions.InternalCall)] static extern int Registered(int group);

        static int sProbe; // 0 not asked, 1 Registered exists, -1 missing (never called again)

        // True: every internal call of the group is registered.
        public static bool Has(int group)
        {
            if (sProbe == 0)
            {
                try { Registered(0); sProbe = 1; } catch (Exception) { sProbe = -1; }
            }
            return sProbe > 0 && Registered(group) == 1;
        }

        // Why a group cannot be called, for refusal lines; null when it can.
        public static string Missing(int group)
        {
            if (Has(group)) return null;
            return sProbe < 0 ? "atlas.asi internal calls absent (no atlas.asi, not Steam 1.67, or registered too late)" : "group " + group + " internal calls not registered (switch off or no script domain)";
        }

        // For the harness (reflect_call): one flag per group; jobs poll their feature's flag before their first call.
        // Safe from the first second: Has never calls a group that is not registered.
        public static System.Collections.Generic.Dictionary<string, object> Groups()
        {
            System.Collections.Generic.Dictionary<string, object> r = new System.Collections.Generic.Dictionary<string, object>();
            r["log"] = Has(kLog);
            r["probe"] = sProbe > 0; // Registered itself answered (atlas.asi on Steam 1.67)
            r["p1"] = Has(kP1); r["oop"] = Has(kOop); r["freeze"] = Has(kFreeze);
            r["rebase"] = Has(kRebase); r["rings"] = Has(kRings); r["seed"] = Has(kSeed); r["born"] = Has(kBorn); r["reader"] = Has(kReader); r["place"] = Has(kPlace); r["fd"] = Has(kFarDesc);
            return r;
        }

        public static void Say(string line) { if (Has(kLog)) { try { Log(line); } catch (Exception) { } } }
    }
}
