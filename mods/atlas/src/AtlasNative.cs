using System;
using System.Runtime.CompilerServices;

namespace Atlas
{
    // Registered by atlas.asi (mono_add_internal_call) as soon as the script host exists, whatever the switches say.
    // Always-on script code (SaveBracket) logs through this; PagedLots.Native.Log stays for Probe=1 code.
    public static class AtlasNative
    {
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Log(string line);
        public static void Say(string line) { try { Log(line); } catch (Exception) { } }
    }
}
