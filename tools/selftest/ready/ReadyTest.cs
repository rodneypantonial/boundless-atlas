using System;
using Atlas;

// Offline self-check of mods/atlas/src/ReadyCore.cs (docs/031 §16.2): a group counts as off only once native says no boot
// can still register it; held groups (registry boots) need bit 2, the others bit 1; probe tries are paced and capped;
// the timeout runs only in a world.
static class ReadyTest
{
    static int sChecks, sFails;
    static void Check(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }

    static int Main()
    {
        int[] held = { 4, 5, 6, 7, 10 }, unheld = { 1, 2, 3, 8, 9 };
        foreach (int g in held) Check(ReadyCore.Held(g), "group " + g + " is held (registry boot)");
        foreach (int g in unheld) Check(!ReadyCore.Held(g), "group " + g + " is not held");
        for (int g = 1; g <= 10; g++)
        {
            Check(ReadyCore.Decided(true, 0, g), "group " + g + ": a set flag is decided at once");
            Check(!ReadyCore.Decided(false, 0, g), "group " + g + ": no flag, nothing final = not decided (the race: never off yet)");
            Check(ReadyCore.Decided(false, 3, g), "group " + g + ": no flag and every group final = decided (off)");
            Check(ReadyCore.Decided(false, 1, g) == !ReadyCore.Held(g), "group " + g + ": bit 1 alone decides only the groups outside the registry");
        }
        Check(!ReadyCore.Decided(false, 1, 4), "freeze with the registry still held (Oop=1 before world load) waits");
        Check(ReadyCore.Decided(false, 1, 9), "reader is final once the static boots returned");

        Check(ReadyCore.ProbeDue(0, 0, 0), "first try at once");
        Check(!ReadyCore.ProbeDue(1, 5000, 5500), "second try waits a second");
        Check(ReadyCore.ProbeDue(1, 5000, 6000), "second try after a second");
        Check(ReadyCore.ProbeDue(1, int.MaxValue - 100, int.MinValue + 1000), "TickCount wrap");
        Check(!ReadyCore.ProbeDue(ReadyCore.kProbeNames, 0, 100000), "no names left: no try");
        Check(ReadyCore.ProbeDue(ReadyCore.kProbeNames - 1, 0, 100000), "the last name is tried");

        Check(!ReadyCore.TimedOut(0, 1000000), "no timeout outside a world");
        Check(!ReadyCore.TimedOut(1000, 1000 + ReadyCore.kTimeoutMs - 1), "in world, before the timeout");
        Check(ReadyCore.TimedOut(1000, 1000 + ReadyCore.kTimeoutMs), "in world, at the timeout");
        Check(ReadyCore.TimedOut(int.MaxValue - 10, unchecked(int.MaxValue - 10 + ReadyCore.kTimeoutMs)), "timeout across the TickCount wrap");
        Console.WriteLine("ready selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }
}
