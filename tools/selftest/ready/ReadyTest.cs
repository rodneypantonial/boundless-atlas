using System;
using Atlas;

// Offline self-check of mods/atlas/src/ReadyCore.cs (docs/031 §16.2): a group counts as off only once native says no boot
// can still register it; held groups (registry boots) need bit 2, the others bit 1; probe tries are paced and capped;
// the timeout runs only in a world.
static class ReadyTest
{
    static int sChecks, sFails;
    static void Check(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }

    // AtlasNative.Say without the game: old = 0.3.20 (dropped before the log call), cur = with ReadyCore.EarlyLines
    static void Say(bool logReady, ReadyCore.EarlyLines q, System.Collections.Generic.List<string> old, System.Collections.Generic.List<string> cur, string line)
    {
        if (logReady) old.Add(line);
        if (!logReady) { q.Add(line); return; }
        string sum;
        cur.AddRange(q.Take(out sum));
        if (sum != null) cur.Add(sum);
        cur.Add(line);
    }

    static int Main()
    {
        int[] held = { 4, 5, 6, 7, 10, 11, 13 }, unheld = { 1, 2, 3, 8, 9, 12, 14 };
        foreach (int g in held) Check(ReadyCore.Held(g), "group " + g + " is held (registry boot)");
        foreach (int g in unheld) Check(!ReadyCore.Held(g), "group " + g + " is not held");
        for (int g = 1; g <= 14; g++)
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

        // Guard (docs/052 §4.1): world event steps run one by one; a throwing step stops only itself and is named.
        int ran = 0;
        Check(ReadyCore.Guard("ok", delegate { ran++; }) == null && ran == 1, "a step that returns: null, ran once");
        string gs = ReadyCore.Guard("seed load", delegate { throw new InvalidOperationException("boom"); });
        Check(gs == "seed load threw InvalidOperationException: boom", "a throwing step: named with the exception (" + gs + ")");
        Check(ReadyCore.Guard("null step", null) != null, "a null step is caught too");
        EventHandler multi = null; // EA's shape: one multicast, no try (World.OnWorldLoadFinished)
        multi += delegate { ReadyCore.Guard("early", delegate { throw new TypeLoadException("missing"); }); };
        multi += delegate { ReadyCore.Guard("p1 task", delegate { ran++; }); };
        try { multi(null, EventArgs.Empty); } catch (Exception) { ran = -100; }
        Check(ran == 2, "an earlier guarded handler that throws does not skip the p1 task start after it");

        // StartMissing (docs/052 §4.1 fallback): only tasks that are not running get a Start; only those that then run are named.
        bool p1 = false, rings = true, rebase = false, lr = false; int ringsStarts = 0, lrStarts = 0; string errs;
        string started = ReadyCore.StartMissing(new string[] { "p1 task", "rings task", "rebase task", "long route task" },
            new ReadyCore.Check[] { delegate { return p1; }, delegate { return rings; }, delegate { return rebase; }, delegate { return lr; } },
            new ReadyCore.Step[] { delegate { p1 = true; }, delegate { ringsStarts++; }, delegate { throw new TypeLoadException("x"); }, delegate { lrStarts++; } },
            out errs);
        Check(started == "p1 task", "fallback names only the task it started (" + started + ")");
        Check(ringsStarts == 0, "a running task is never restarted");
        Check(lrStarts == 1 && !lr, "an off task gets one Start and is not named");
        Check(errs == "rebase task threw TypeLoadException: x", "a Start that throws is reported, the others still run (" + errs + ")");
        started = ReadyCore.StartMissing(new string[] { "p1 task" }, new ReadyCore.Check[] { delegate { return p1; } },
            new ReadyCore.Step[] { delegate { p1 = false; } }, out errs);
        Check(started == "" && errs == null && p1, "idempotent: a second pass with the task running does nothing");

        // once-per-world load steps (houseboat line and FarDock start) are in the fallback too; their Check is "ran"
        Check(Array.IndexOf(ReadyCore.kFallback, "houseboat") >= 0, "the fallback runs the houseboat load step");
        Check(Array.IndexOf(ReadyCore.kFallback, "p1 task") == 0 && ReadyCore.kFallback.Length == 5, "fallback order: p1, rings, rebase, long route, houseboat");
        bool hbLoaded = false; int hbRuns = 0;
        ReadyCore.Check hbCheck = delegate { return hbLoaded; };
        ReadyCore.Step hbStep = delegate { if (hbLoaded) return; hbLoaded = true; hbRuns++; };
        started = ReadyCore.StartMissing(new string[] { "houseboat" }, new ReadyCore.Check[] { hbCheck }, new ReadyCore.Step[] { hbStep }, out errs);
        Check(started == "houseboat" && hbRuns == 1, "houseboat step skipped by a cut multicast: the fallback runs it and names it");
        started = ReadyCore.StartMissing(new string[] { "houseboat" }, new ReadyCore.Check[] { hbCheck }, new ReadyCore.Step[] { hbStep }, out errs);
        Check(started == "" && hbRuns == 1, "houseboat step ran by the handler: the fallback does not run it again");

        // OncePerWorld: keyed on the world's own object, so a new world counts as new with quit and load start both cut
        ReadyCore.OncePerWorld once = new ReadyCore.OncePerWorld();
        object w1 = new object(), w2 = new object();
        Check(!once.Ran(w1), "a new world has not run the step");
        once.Mark(w1);
        Check(once.Ran(w1), "the same world: ran");
        Check(!once.Ran(w2), "the next world with quit and load start both cut (no Clear): not ran, the step runs again");
        once.Mark(w2);
        Check(once.Ran(w2) && !once.Ran(w1), "marked for the next world only");
        once.Clear();
        Check(!once.Ran(w2), "Clear at quit / load start: not ran");
        once.Mark(null);
        Check(!once.Ran(null), "an unknown world (null) never counts as ran");
        GC.KeepAlive(w1);

        // docs/052 §4.2: lines said before the log call is registered. The 0.3.20 Say dropped them (the hang left no script line);
        // EarlyLines keeps them in order and the first Say with the log call writes them, then one summary line.
        ReadyCore.EarlyLines early = new ReadyCore.EarlyLines();
        string sum;
        Check(early.Take(out sum).Length == 0 && sum == null, "nothing said early: nothing written, no summary");
        early.Add("atlas:script pkg=x"); early.Add("atlas:oop save gate oop order 30 live"); early.Add("atlas:oop script D6 ok at script load");
        string[] got = early.Take(out sum);
        Check(got.Length == 3 && got[0] == "atlas:script pkg=x" && got[2] == "atlas:oop script D6 ok at script load", "early lines kept in order (pkg, save gate, D6)");
        Check(sum == "atlas:ready 3 early lines written late (said before the log call was registered)", "summary names the count: " + sum);
        Check(early.Count == 0 && early.Take(out sum).Length == 0 && sum == null, "each early line is written once");
        for (int i = 0; i < ReadyCore.kEarlyMax + 5; i++) early.Add("l" + i);
        got = early.Take(out sum);
        Check(got.Length == ReadyCore.kEarlyMax && got[ReadyCore.kEarlyMax - 1] == "l" + (ReadyCore.kEarlyMax - 1) && sum.EndsWith(", 5 dropped over " + ReadyCore.kEarlyMax), "cap: the first kEarlyMax kept, the rest counted: " + sum);
        Check(early.Dropped == 0, "the drop count resets with the take");
        // the old rule (write only when the log call answers) against the new, over the 0.3.20 boot order: the script load
        // says its lines before atlas.asi registered the log group, the world load comes later
        System.Collections.Generic.List<string> oldLog = new System.Collections.Generic.List<string>(), newLog = new System.Collections.Generic.List<string>();
        bool logReady = false;
        ReadyCore.EarlyLines q = new ReadyCore.EarlyLines();
        ReadyCore.Step[] boot = { delegate { Say(logReady, q, oldLog, newLog, "atlas:script pkg=y"); }, delegate { Say(logReady, q, oldLog, newLog, "atlas:oop script D6 ok at script load"); } };
        foreach (ReadyCore.Step b in boot) b();
        logReady = true;
        Say(logReady, q, oldLog, newLog, "atlas:ready oop group 3 decided");
        Check(oldLog.Count == 1, "old rule: the two script-load lines are lost (the 0.3.20 smoke)");
        Check(newLog.Count == 4 && newLog[0] == "atlas:script pkg=y" && newLog[1] == "atlas:oop script D6 ok at script load" && newLog[3] == "atlas:ready oop group 3 decided", "new rule: both script-load lines written first, then the summary, then the line");

        // docs/052 §4.3: a step that fails on a class load or type initializer gets "atlas:script init failed: <type>"
        System.Exception thrown;
        string gf = ReadyCore.Guard("freeze", delegate { throw new TypeInitializationException("Atlas.Freeze", new NullReferenceException("x")); }, out thrown);
        Check(gf != null && thrown is TypeInitializationException, "Guard hands back the exception");
        string t = ReadyCore.InitFailText("freeze", thrown);
        Check(t == "atlas:script init failed: Atlas.Freeze (step freeze): NullReferenceException: x", "type initializer: type, step, inner: " + t);
        t = ReadyCore.InitFailText("houseboat", new TypeLoadException());
        Check(t != null && t.StartsWith("atlas:script init failed: ") && t.Contains("(step houseboat): TypeLoadException"), "type load: named as init failed: " + t);
        t = ReadyCore.InitFailText("seed", new InvalidOperationException("wrapper", new TypeInitializationException("Atlas.SeedSims", null)));
        Check(t != null && t.StartsWith("atlas:script init failed: Atlas.SeedSims (step seed)"), "found in an inner exception: " + t);
        Check(ReadyCore.InitFailText("oop", new InvalidOperationException("plain")) == null, "an ordinary throw keeps the Guard line");
        Check(ReadyCore.Guard("ok", delegate { }, out thrown) == null && thrown == null, "a step that runs: no text, no exception");

        Console.WriteLine("ready selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }
}
