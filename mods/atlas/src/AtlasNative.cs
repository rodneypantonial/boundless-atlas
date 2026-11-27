using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

using Sims3.SimIFace;

namespace Atlas
{
    // atlas.asi registers every group of internal calls through one wait (atlas.cpp AtlasIcallsAdd, atlas_icall.h) and then
    // sets the group's flag; Registered(group) answers it. On TS3's Mono the first call of a missing internal call throws
    // MissingMethodException and every later call jumps to address 0 (a crash no catch stops, docs/031 §12). So nothing
    // calls a group before Has(group) says yes, and each name of Registered is tried at most once inside a catch.
    //
    // Startup race (docs/031 §16.2): a script boot can ask before atlas.asi's boot threads finished registering (the
    // tuning loader, or [PagedLots] Oop=1, where the held boots run only at world load start). A boot therefore asks
    // Decided(who, group, retry) first: false = not known yet, the boot returns and retry runs later (at the next startup
    // event, and in the world on a task, up to ReadyCore.kTimeoutMs after world load finished). Only a decided group that
    // Has() denies is off.
    public static class AtlasNative
    {
        // group numbers, as atlas_icall.h
        public const int kLog = 1, kP1 = 2, kOop = 3, kFreeze = 4, kRebase = 5, kRings = 6, kSeed = 7, kBorn = 8, kReader = 9, kPlace = 10, kFarDesc = 11, kStream = 12, kLongRoute = 13, kHouseboat = 14;

        // Registered by atlas.asi (mono_add_internal_call) as soon as the script domain exists, whatever the switches say.
        // Always-on script code (SaveBracket) logs through this; PagedLots.Native.Log stays for Probe=1 code.
        [MethodImpl(MethodImplOptions.InternalCall)] static extern void Log(string line);
        // eight names of one native call (atlas.cpp kIcProbeNames): a name whose first call threw is never called again
        [MethodImpl(MethodImplOptions.InternalCall)] static extern int Registered(int group);
        [MethodImpl(MethodImplOptions.InternalCall)] static extern int Registered1(int group);
        [MethodImpl(MethodImplOptions.InternalCall)] static extern int Registered2(int group);
        [MethodImpl(MethodImplOptions.InternalCall)] static extern int Registered3(int group);
        [MethodImpl(MethodImplOptions.InternalCall)] static extern int Registered4(int group);
        [MethodImpl(MethodImplOptions.InternalCall)] static extern int Registered5(int group);
        [MethodImpl(MethodImplOptions.InternalCall)] static extern int Registered6(int group);
        [MethodImpl(MethodImplOptions.InternalCall)] static extern int Registered7(int group);

        static int sProbe;      // 0 not known, 1 Registered answers (name sName), -1 every name missing (no atlas.asi)
        static int sName = -1, sTries, sLastTryMs;

        static int Call(int name, int group)
        {
            switch (name)
            {
                case 0: return Registered(group);
                case 1: return Registered1(group);
                case 2: return Registered2(group);
                case 3: return Registered3(group);
                case 4: return Registered4(group);
                case 5: return Registered5(group);
                case 6: return Registered6(group);
                default: return Registered7(group);
            }
        }

        // One try with the next unused name, at most one a second (ReadyCore.ProbeDue).
        static void TryProbe()
        {
            if (sProbe != 0) return;
            int now = System.Environment.TickCount;
            if (!ReadyCore.ProbeDue(sTries, sLastTryMs, now)) return;
            int name = sTries++;
            sLastTryMs = now;
            try { Call(name, 0); sName = name; sProbe = 1; }
            catch (Exception) { if (sTries >= ReadyCore.kProbeNames) sProbe = -1; }
        }

        // True: every internal call of the group is registered.
        public static bool Has(int group)
        {
            TryProbe();
            return sProbe > 0 && Call(sName, group) == 1;
        }

        // Registered(0): the native Ready bits (ReadyCore), 0 while unknown.
        public static int ReadyBits() { TryProbe(); return sProbe > 0 ? Call(sName, 0) : 0; }

        // Registered(100 + group): the group's own atlas.ini switch is on (atlas.cpp IcWanted; born, oop, reader). False with no
        // atlas.asi, or an atlas.asi before G-686 (it answers 0): the vanilla path. The save gates fail closed on it (GuardCore).
        public static bool Wanted(int group) { TryProbe(); return sProbe > 0 && Call(sName, 100 + group) == 1; }

        // Why a group cannot be called, for refusal lines; null when it can.
        public static string Missing(int group)
        {
            if (Has(group)) return null;
            if (sProbe < 0) return "atlas.asi internal calls absent (no atlas.asi, or not Steam 1.67)";
            if ((sTimedOut & (1 << group)) != 0) return "group " + group + " internal calls not registered " + ReadyCore.kTimeoutMs / 1000 + " s after world load (native ready " + ReadyBits() + ")";
            return "group " + group + " internal calls not registered (switch off, SKIP, or no script domain)";
        }

        // ---- registration-complete wait ----
        public delegate void Retry();
        sealed class Waiter { public string Who; public int Group; public Retry Again; public int SinceMs; }
        static readonly List<Waiter> sWaiters = new List<Waiter>();
        static int sTimedOut;   // groups that timed out in a world: decided as off for the session
        static int sWorldMs;    // TickCount at world load finished, 0 outside a world
        static ReadyTask sTask;

        // True: the group is decided (registered, or native says it will not be): go on and ask Has. False: not known yet,
        // return now; again runs once it is decided (it replaces an earlier retry of the same who).
        public static bool Decided(string who, int group, Retry again)
        {
            int i = sWaiters.FindIndex(delegate(Waiter w) { return w.Who == who; });
            if (IsDecided(group)) { if (i >= 0) Resolve(i, "asked again"); return true; }
            if (i >= 0) { sWaiters[i].Again = again; return false; }
            sWaiters.Add(new Waiter { Who = who, Group = group, Again = again, SinceMs = System.Environment.TickCount });
            Say("atlas:ready " + who + " waiting for group " + group + " (native ready " + ReadyBits() + ", probe " + sProbe + ")");
            if (sWorldMs != 0) StartTask();
            return false;
        }

        static bool IsDecided(int group) { return sProbe < 0 || (sTimedOut & (1 << group)) != 0 || ReadyCore.Decided(Has(group), ReadyBits(), group); }

        static void Resolve(int i, string where)
        {
            Waiter w = sWaiters[i];
            sWaiters.RemoveAt(i);
            Say("atlas:ready " + w.Who + " group " + w.Group + " decided after " + unchecked(System.Environment.TickCount - w.SinceMs) / 1000 + " s at " + where + ": "
                + (Has(w.Group) ? "registered" : "off (" + Missing(w.Group) + ")"));
        }

        // Runs the retry of every waiter that is decided now; in a world also the timeout. Called at the startup events and
        // by the task.
        public static void Pump(string where)
        {
            if (Has(kLog)) Flush();
            for (int i = sWaiters.Count - 1; i >= 0; i--)
            {
                if (i >= sWaiters.Count) continue; // a retry may have resolved others
                Waiter w = sWaiters[i];
                if (!IsDecided(w.Group))
                {
                    if (!ReadyCore.TimedOut(sWorldMs, System.Environment.TickCount)) continue;
                    sTimedOut |= 1 << w.Group;
                    Say("atlas:ready " + w.Who + " TIMEOUT group " + w.Group + " not registered " + ReadyCore.kTimeoutMs / 1000 + " s after world load (native ready "
                        + ReadyBits() + ", probe " + sProbe + "): off this session");
                }
                Resolve(i, where);
                try { if (w.Again != null) w.Again(); } catch (Exception e) { Say("atlas:ready " + w.Who + " retry threw " + e.GetType().Name + " at " + where); }
            }
        }

        public static void WorldLoaded() { sWorldMs = System.Environment.TickCount; if (sWorldMs == 0) sWorldMs = 1; Pump("world-load-finished"); if (sWaiters.Count > 0) StartTask(); }
        public static void WorldQuit() { sWorldMs = 0; if (sTask != null) { sTask.mRunning = false; sTask = null; } }
        static void StartTask() { if (sTask != null) return; sTask = new ReadyTask(); Simulator.AddObject(sTask); }

        // In-world poll: one Pump per few ticks until no boot waits (or the world quits).
        public class ReadyTask : Task
        {
            internal bool mRunning = true;
            public override void Simulate()
            {
                while (mRunning && sWaiters.Count > 0)
                {
                    try { Pump("tick"); } catch (Exception) { }
                    Simulator.Sleep(10);
                }
                if (sTask == this) sTask = null;
                Simulator.DestroyObject(ObjectId);
            }
        }

        // For the harness (reflect_call): one flag per group; jobs poll their feature's flag before their first call.
        // Safe from the first second: Has never calls a group that is not registered.
        public static Dictionary<string, object> Groups()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            r["log"] = Has(kLog);
            r["pkg"] = BuildId.Pkg;  // script half build id (tools/build-mod.ts)
            r["probe"] = sProbe > 0; // Registered itself answered (atlas.asi on Steam 1.67)
            r["ready"] = ReadyBits(); // 3 = every group final (docs/031 §16.2)
            r["waiting"] = sWaiters.Count;
            r["stage"] = Stage;       // "" = Instantiator's static constructor never ran (no boot, no world handler)
            r["early"] = sEarly.Count; // lines still waiting for the log call
            if (Has(kLog)) Flush();
            r["p1"] = Has(kP1); r["oop"] = Has(kOop); r["freeze"] = Has(kFreeze);
            r["rebase"] = Has(kRebase); r["rings"] = Has(kRings); r["seed"] = Has(kSeed); r["born"] = Has(kBorn); r["reader"] = Has(kReader); r["place"] = Has(kPlace); r["fd"] = Has(kFarDesc); r["stream"] = Has(kStream);
            return r;
        }

        // Before the log call is registered a line waits in sEarly (ReadyCore.EarlyLines) instead of being dropped; the first
        // Say or Pump that finds the log call writes them first. No atlas.asi (probe -1): dropped, nothing can write them.
        static readonly ReadyCore.EarlyLines sEarly = new ReadyCore.EarlyLines();
        public static void Say(string line)
        {
            if (!Has(kLog)) { if (sProbe >= 0) sEarly.Add(line); return; }
            Flush();
            try { Log(line); } catch (Exception) { }
        }
        static void Flush()
        {
            if (sEarly.Count == 0 && sEarly.Dropped == 0) return;
            string summary;
            foreach (string l in sEarly.Take(out summary)) { try { Log(l); } catch (Exception) { } }
            if (summary != null) try { Log(summary); } catch (Exception) { }
        }

        // Where the script half got to (Instantiator, PagedLots.cs): "" = its static constructor never ran. Read by Groups.
        public static string Stage = "";
        // one player-visible system notice (EA's StyledNotification), never throws
        public static void Notice(string text)
        {
            try { Sims3.UI.StyledNotification.Show(new Sims3.UI.StyledNotification.Format(text, Sims3.UI.StyledNotification.NotificationStyle.kSystemMessage)); } catch (Exception) { }
        }
    }

    // The shared household predicate (sims3-modernization Fixes.HouseholdExempt / PlayerSims.cs rule): true for every Sim the
    // player controls or may control (active household, selected, selectable) and for unknown scope (no Sim, destroyed, no
    // description, no household, no active household, any throw). Atlas never parks, skips, fakes or moves these;
    // [Experimental] HouseholdToo does not lift it (docs/030 G-633).
    public static class Scope
    {
        public static bool HouseholdExempt(Sims3.Gameplay.Actors.Sim s)
        {
            try
            {
                if (s == null || s.HasBeenDestroyed) return true;
                Sims3.Gameplay.CAS.SimDescription d = s.SimDescription;
                if (d == null || s == Sims3.Gameplay.Actors.Sim.ActiveActor || s == Sims3.Gameplay.Core.PlumbBob.SelectedActor || s.IsSelectable) return true;
                Sims3.Gameplay.CAS.Household h = d.Household, act = Sims3.Gameplay.CAS.Household.ActiveHousehold;
                return h == null || act == null || h == act || !ReferenceEquals(d.CreatedSim, s);
            }
            catch (Exception) { return true; }
        }
    }
}
