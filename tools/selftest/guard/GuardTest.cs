using System;
using Atlas;

static class GuardTest
{
    static int n, fail;
    static void Chk(bool c, string what) { n++; if (!c) { fail++; Console.WriteLine("FAIL " + what); } }

    static int Main()
    {
        // Born.Gate / Oop.SaveGate
        Chk(!GuardCore.SaveRefused(false, false), "not registered, switch off: allow (vanilla)");
        Chk(GuardCore.SaveRefused(false, true), "not registered, switch on: refuse");
        Chk(!GuardCore.SaveRefused(true, true), "registered: the feature's own gate decides");
        Chk(!GuardCore.SaveRefused(true, false), "registered, switch read off: not refused here");
        // Atlas world
        Chk(!GuardCore.AtlasWorld(2048f, 2048f), "2048 m: an EA-sized world");
        Chk(GuardCore.AtlasWorld(4096f, 4096f), "4096 m: Atlas");
        Chk(GuardCore.AtlasWorld(2048f, 2049f), "one side over 2048 m: Atlas");
        Chk(!GuardCore.AtlasWorld(0f, 0f), "extents unknown (0): not Atlas");
        // ReaderGame.BeginHook
        Chk(GuardCore.ReaderPath(false, false, true) == GuardCore.kEa, "not armed: EA's body even on an Atlas world");
        Chk(GuardCore.ReaderPath(true, true, true) == GuardCore.kOurs, "armed and registered: ours");
        Chk(GuardCore.ReaderPath(true, false, false) == GuardCore.kEa, "armed, reader missing, EA-sized world: EA's body");
        Chk(GuardCore.ReaderPath(true, false, true) == GuardCore.kRefuse, "armed, reader missing, Atlas world: refuse");
        Console.WriteLine("guard selftest: " + (fail == 0 ? "PASS" : "FAIL") + " (" + n + " checks, " + fail + " failed)");
        return fail == 0 ? 0 : 1;
    }
}
