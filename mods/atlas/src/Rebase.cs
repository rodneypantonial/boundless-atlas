// Boundless Atlas script half of the live rebase, package P1 (docs/022 §8.8). It does nothing unless atlas.asi runs
// with [Rebase] Enable=1: without it the internal calls below are not registered, the first one throws and the task
// is not started.
//
// The one command is the dev check "rebase dx dz" (cheat console, Atlas.Rebase.Command, or Atlas.Rebase.Start / State
// for the harness): dx = dz = 0 is the identity run, anything else a round trip inside one gate (slide, slide back,
// compare every holder bit for bit). The native half (native/atlas/rebase.cpp) owns the gate and every pass.
//
// Order in the slide hub (§8.8.2): EA's black layer (UIManager.BlackBackground, as EA's own world states use it), two
// ticks so it is drawn, the route worker of sims3-modernization parked (polled once per tick so a job in flight can
// finish its managed calls), the native gate, then release, black layer off. Not built here: the household task-stack
// veto (§8.5), the audio duck and the modal input blocker; the dev command never leaves a value moved, so none of them
// is needed for it.
//
// Household Sims: the dev command ends with every value as it was, proved bit for bit; a refusal writes nothing.
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Sims3.SimIFace;
using Sims3.UI;

namespace Atlas
{
    // Registered by atlas.asi (mono_add_internal_call) once the script host exists, only with [Rebase] Enable=1.
    public static class RebaseNative
    {
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Version();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Log(string line);
        // 1: ask the route worker to park and poll (0 parked and the mono worker idle, 1 keep polling, < 0 refused);
        // 0: release; 2: world quit (release and the leak check line)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Drain(int op);
        // the gate; blocks this thread until the run is done: 1 pass, 0 fail, < 0 refused, -99 fault
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Run(int dx, int dz);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Damaged();
    }

    public class RebaseTask : Task
    {
        static RebaseTask sInstance;
        bool mRunning = true;

        public static void Start()
        {
            Halt();
            if (!AtlasNative.Decided("rebase", AtlasNative.kRebase, Start)) return; // not known yet (docs/031 §16.2): retried
            if (!AtlasNative.Has(AtlasNative.kRebase)) return; // never call a missing internal call (AtlasNative.cs)
            try { if (RebaseNative.Version() <= 0) return; } catch (Exception) { return; }
            sInstance = new RebaseTask();
            Simulator.AddObject(sInstance);
            try { CommandSystem.RegisterCommand("rebase", "Atlas: rebase dx dz (dev check: 0 0 identity, else a round trip)", new CommandHandler(Rebase.OnCheat)); } catch (Exception) { }
            Rebase.RegisterGate();
            Rebase.Say("script half ready (rebase-2), native version " + RebaseNative.Version());
        }

        public static void Halt()
        {
            if (sInstance != null) { sInstance.mRunning = false; sInstance = null; try { CommandSystem.UnregisterCommand("rebase"); } catch (Exception) { } }
            if (AtlasNative.Has(AtlasNative.kRebase)) { try { RebaseNative.Drain(2); } catch (Exception) { } } // world quit: park released, leak check line
        }

        public override void Simulate()
        {
            while (mRunning)
            {
                try { Rebase.RunQueued(); }
                catch (Exception e) { Rebase.Say("RESULT FAIL command threw " + e.GetType().Name + ": " + e.Message); }
                Simulator.Sleep(10);
            }
            Simulator.DestroyObject(ObjectId);
        }
    }

    public static class Rebase
    {
        static string sQueued, sResult, sCommand;
        static bool sBusy;

        public static void Say(string line) { if (AtlasNative.Has(AtlasNative.kRebase)) { try { RebaseNative.Log(line); } catch (Exception) { } } }

        // SaveBracket gate "rebase" (order 20, after rings): a damaged session refuses every normal save until restart
        // (g_damaged is sticky; rings' block list is reset at world load, this gate is not). The owner notifies the player.
        static bool sGate;
        internal static void RegisterGate()
        {
            if (sGate) return;
            sGate = true;
            string why = SaveBracket.RegisterGate("rebase", 20, delegate(string kind, LoadSaveFileInfo info, bool travelling)
            {
                if (RebaseNative.Damaged() == 0) return 0;
                if (kind == "save")
                {
                    Say("save refused by the gate: the session is damaged (an earlier fault or a failed rollback)");
                    try { StyledNotification.Show(new StyledNotification.Format("Boundless Atlas refused this save: a world move (rebase) may have damaged the world. Your last save is intact. Quit to the menu and load it.", StyledNotification.NotificationStyle.kSystemMessage)); }
                    catch (Exception) { }
                }
                return SaveBracket.kRefuseCode;
            });
            if (why != null) Say("save gate not active: " + why + " (the native backstop still refuses)");
        }

        public static int OnCheat(object[] p)
        {
            string text = "rebase";
            for (int i = 0; p != null && i < p.Length; i++) text += " " + p[i];
            try { Start(text); } catch (Exception e) { Say("RESULT REFUSED " + e.Message); }
            return 1;
        }

        // For people: runs on the next tick of the rebase task; the result is in atlas.log and in State().
        public static string Command(string text) { return Start(text); }

        // For the harness (ts3agent reflect_call): Start queues, State is polled.
        public static string Start(string text)
        {
            if (sBusy || sQueued != null) throw new InvalidOperationException("a rebase command is still running");
            string missing = AtlasNative.Missing(AtlasNative.kRebase);
            if (missing != null) { AtlasNative.Say("atlas:rebase RESULT REFUSED " + missing); throw new InvalidOperationException("atlas:rebase RESULT REFUSED " + missing); }
            if (RebaseNative.Version() <= 0) throw new InvalidOperationException("native rebase off");
            sResult = null; sQueued = sCommand = (text ?? "").Trim();
            return "queued";
        }

        public static Dictionary<string, object> State()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            bool busy = sBusy || sQueued != null, pass = !busy && sResult != null && sResult.StartsWith("RESULT PASS");
            r["busy"] = busy; r["pass"] = pass; r["failed"] = !busy && sResult != null && !pass;
            // done: a result is in; fail: a FAIL (a REFUSED wrote nothing: the round trip may be refused by the binade rule)
            r["done"] = !busy && sResult != null; r["fail"] = !busy && sResult != null && sResult.StartsWith("RESULT FAIL");
            r["result"] = sResult ?? ""; r["command"] = sCommand ?? "";
            int damaged = 0; if (AtlasNative.Has(AtlasNative.kRebase)) { try { damaged = RebaseNative.Damaged(); } catch (Exception) { } }
            r["damaged"] = damaged != 0;
            return r;
        }

        public static void RunQueued()
        {
            string text = sQueued;
            if (text == null) return;
            sBusy = true; sQueued = null;
            try { sResult = Execute(text); }
            catch (Exception e) { sResult = "RESULT FAIL " + e.GetType().Name + ": " + e.Message; Say(sResult); }
            finally { sBusy = false; }
        }

        // "rebase dx dz" in metres, whole routing chunks (32 m)
        static string Execute(string text)
        {
            string[] w = text.Split(new char[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
            int dx, dz;
            if (w.Length != 3 || w[0] != "rebase" || !int.TryParse(w[1], out dx) || !int.TryParse(w[2], out dz))
                return Refuse("command (use: rebase dx dz)");
            if (RebaseNative.Damaged() != 0) return Refuse("damaged (an earlier fault; do not save)");
            Say("hub: '" + text + "' black layer on, draining the route worker");
            bool black = false;
            int r = -1;
            try
            {
                UIManager.BlackBackground(true); black = true;
                Simulator.Sleep(1); Simulator.Sleep(1);   // the layer is drawn by the main thread before the gate
                int d = 1, polls = 0;
                for (; polls < 3000; polls++)
                {
                    d = RebaseNative.Drain(1);
                    if (d != 1) break;
                    Simulator.Sleep(1);
                }
                if (d != 0) return Refuse(d == 1 ? "route-worker-busy (no idle in " + polls + " ticks)" : "drain " + d);
                r = RebaseNative.Run(dx, dz);
            }
            finally
            {
                try { RebaseNative.Drain(0); } catch (Exception) { }
                if (black) try { UIManager.BlackBackground(false); } catch (Exception) { }
            }
            // -5: the binade or physics-root precheck (nothing written; allowed for a round trip on a 2048 m world)
            string line = r == 1 ? "RESULT PASS " + text : r == 0 ? "RESULT FAIL " + text : r == -99 ? "RESULT FAIL fault (damaged)"
                : r == -5 ? "RESULT REFUSED binade (code -5)" : "RESULT REFUSED code " + r;
            Say("hub: " + line + ", black layer off");
            return line;
        }

        static string Refuse(string why)
        {
            string line = "RESULT REFUSED " + why;
            Say("hub: " + line);
            return line;
        }
    }
}
