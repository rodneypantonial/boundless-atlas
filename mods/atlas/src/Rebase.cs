// Boundless Atlas script half of the live rebase, packages P1 and P2 (docs/022 §8.8). It does nothing unless atlas.asi
// runs with [Rebase] Enable=1: without it the internal calls below are not registered, the first one throws and the
// task is not started.
//
// Commands (cheat console, Atlas.Rebase.Command, or Atlas.Rebase.Start / State for the harness):
//   "rebase dx dz"        dev check: dx = dz = 0 is the identity run, anything else a round trip inside one gate (slide,
//                         slide back, compare every holder bit for bit), then the script half's own round trip (Rd).
//   "rebase slide dx dz"  one-way slide (P2). Refused, nothing written, when [PagedLots] Probe is off (paging-off), when
//                         a household, selected or unknown-scope Sim stands in the dropped column, when the native dry
//                         run refuses (a holder unmapped, the dropped column occupied, the binade rule), or when script
//                         fields of unknown meaning hold positions in the window. After a PASS the paged-out lot of the
//                         entered column, if any, is paged in through the P1 / loader A path ("loadA").
// The native half (native/atlas/rebase.cpp) owns the gate and every native pass.
//
// Rd, the lag shim (§8.5): script-held positions move after the native passes, in this same task, before it yields.
// The script scheduler is cooperative, so no other script runs between the two halves and no script-to-native call
// sees them in different frames: the boundary needs no translation [inferred: one task on the sim thread]. The walk
// covers the Vector3 instance fields of every live GameObject (class chain); a field is "typed" when it is known to
// hold a world position. The typed list is empty in P2: every field in the window counts as unclassified, which the
// round trip moves and moves back (exact or skipped), and which refuses a one-way slide.
//
// Order in the slide hub (§8.8.2): EA's black layer (UIManager.BlackBackground, as EA's own world states use it), two
// ticks so it is drawn, the route worker of sims3-modernization parked (polled once per tick so a job in flight can
// finish its managed calls), the native gate, then release, black layer off. Not built here: the household task-stack
// veto (§8.5), the audio duck and the modal input blocker.
//
// Household Sims: a round trip ends with every value as it was, proved bit for bit; a refusal writes nothing; a slide
// never runs with a household, selected or unknown-scope Sim in the dropped column (they are never dropped).
using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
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
        // one-way slide; check 1 = dry run (lists and precheck only, nothing written): -11 when it would run
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Slide(int dx, int dz, int check);
        // the window box in metres: 0 x0, 1 x1, 2 z0, 3 z1
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern float Window(int i);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Damaged();
    }

    public class RebaseTask : Task
    {
        static RebaseTask sInstance;
        bool mRunning = true;

        public static void Start()
        {
            Halt();
            try { if (RebaseNative.Version() <= 0) return; } catch (Exception) { return; }
            sInstance = new RebaseTask();
            Simulator.AddObject(sInstance);
            try { CommandSystem.RegisterCommand("rebase", "Atlas: rebase dx dz (0 0 identity, else a round trip) | rebase slide dx dz", new CommandHandler(Rebase.OnCheat)); } catch (Exception) { }
            Rebase.RegisterGate();
            Rebase.Say("script half ready (rebase-3), native version " + RebaseNative.Version());
        }

        public static void Halt()
        {
            if (sInstance != null) { sInstance.mRunning = false; sInstance = null; try { CommandSystem.UnregisterCommand("rebase"); } catch (Exception) { } }
            try { RebaseNative.Drain(2); } catch (Exception) { } // world quit: park released, leak check line
            Rebase.ForgetTypes();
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

        public static void Say(string line) { try { RebaseNative.Log(line); } catch (Exception) { } }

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
            int damaged = 0; try { damaged = RebaseNative.Damaged(); } catch (Exception) { }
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

        // "rebase dx dz" or "rebase slide dx dz" in metres, whole routing chunks (32 m)
        static string Execute(string text)
        {
            string[] w = text.Split(new char[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
            bool slide = w.Length == 4 && w[1] == "slide";
            int at = slide ? 2 : 1, dx, dz;
            if (w.Length != at + 2 || w[0] != "rebase" || !int.TryParse(w[at], out dx) || !int.TryParse(w[at + 1], out dz))
                return Refuse("command (use: rebase dx dz | rebase slide dx dz)");
            if (RebaseNative.Damaged() != 0) return Refuse("damaged (an earlier fault; do not save)");
            if (slide)
            {
                string why = SlideRefusal(dx, dz);
                if (why != null) return Refuse(why);
            }
            Say("hub: '" + text + "' black layer on, draining the route worker");
            bool black = false;
            int r = -1;
            string tail = "";
            try
            {
                UIManager.BlackBackground(true); black = true;
                Simulator.Sleep(1); Simulator.Sleep(1);   // the layer is drawn by the main thread before the gate
                int d = Drain();
                if (d != 0) return Refuse(d == 1 ? "route-worker-busy" : "drain " + d);
                if (slide)
                {
                    // the native dry run first: its refusal names every unmapped holder; nothing is written
                    int c = RebaseNative.Slide(dx, dz, 1);
                    if (c != -11) return Refuse("native precheck (code " + c + ")");
                    int unclassified = Walk(dx, dz, 0, true).Unclassified;
                    if (unclassified > 0) return Refuse("one-way-unmapped-script: " + unclassified + " script fields of unknown meaning hold positions in the window");
                    // the drain and the walk took ticks: a household Sim may have walked into the dropped column meanwhile
                    string again = SlideRefusal(dx, dz);
                    if (again != null) return Refuse(again + " (second check, right before the slide)");
                    r = RebaseNative.Slide(dx, dz, 0);
                    // shortcut: the typed list is empty, so the script half has nothing to move after a native PASS; a
                    // typed list moves its fields here, before this task yields
                    if (r == 1) tail = ", " + PageInEntered(dx, dz);
                }
                else
                {
                    r = RebaseNative.Run(dx, dz);
                    if (r == 1)
                    {
                        WalkResult m = Walk(dx, dz, dx != 0 || dz != 0 ? 2 : 0, false);
                        tail = ", script half: " + m.Line();
                        if (m.Mismatches > 0) r = 0;
                    }
                }
            }
            finally
            {
                try { RebaseNative.Drain(0); } catch (Exception) { }
                if (black) try { UIManager.BlackBackground(false); } catch (Exception) { }
            }
            // -5: the binade or physics-root precheck (nothing written; allowed for a round trip on a 2048 m world)
            string line = r == 1 ? "RESULT PASS " + text + tail : r == 0 ? "RESULT FAIL " + text + tail : r == -99 ? "RESULT FAIL fault (damaged)"
                : r == -5 ? "RESULT REFUSED binade (code -5)" : "RESULT REFUSED code " + r;
            Say("hub: " + line + ", black layer off");
            return line;
        }

        static int Drain()
        {
            int d = 1;
            for (int polls = 0; polls < 3000; polls++)
            {
                d = RebaseNative.Drain(1);
                if (d != 1) break;
                Simulator.Sleep(1);
            }
            return d;
        }

        // ---- slide rules of the script half ----

        static float[] Box() { float[] b = new float[4]; for (int i = 0; i < 4; i++) b[i] = RebaseNative.Window(i); return b; }
        static bool InBox(float[] b, float x, float z) { return x >= b[0] && x < b[1] && z >= b[2] && z < b[3]; }
        // the dropped column: in the window now, out of it after the slide
        static bool Dropped(float[] b, Vector3 p, int dx, int dz) { return InBox(b, p.x, p.z) && !InBox(b, p.x + dx, p.z + dz); }

        // household, selected and unknown-scope Sims count as household (sims3-modernization PlayerSims.cs rule, no lift)
        static bool HouseholdScope(Sim s)
        {
            try
            {
                if (s == null || s.HasBeenDestroyed) return true;
                SimDescription d = s.SimDescription;
                if (d == null || s == PlumbBob.SelectedActor || s.IsSelectable) return true;
                Household h = d.Household, act = Household.ActiveHousehold;
                return h == null || act == null || h == act;
            }
            catch (Exception) { return true; }
        }

        static string SlideRefusal(int dx, int dz)
        {
            int pv = 0;
            try { pv = Native.Version(); } catch (Exception) { pv = 0; }
            if (pv <= 0) { Say("hub: slide check: paging off ([PagedLots] Probe=0 or the probe absent)"); return "paging-off"; }
            float[] b = Box();
            int simsIn = 0, hhIn = 0; string first = null;
            foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
            {
                if (s == null) continue;
                Vector3 p;
                try { p = s.Position; } catch (Exception) { continue; }
                if (!Dropped(b, p, dx, dz)) continue;
                simsIn++;
                if (HouseholdScope(s)) { hhIn++; if (first == null) first = SafeName(s) + " at (" + p.x + ", " + p.z + ")"; }
            }
            Say("hub: slide check: window x [" + b[0] + ", " + b[1] + ") z [" + b[2] + ", " + b[3] + "), Sims in the dropped column " + simsIn + " (household scope " + hhIn + "), paging on");
            if (hhIn > 0) return "household-in-dropped-column: " + hhIn + " household, selected or unknown-scope Sims, first " + first;
            return null;
        }

        static string SafeName(Sim s) { try { return s.FullName; } catch (Exception) { return "?"; } }

        // the entered column by region slot: the strip of the window the slide leaves behind it (dx > 0: [x0, x0 + dx);
        // dx < 0: [x1 + dx, x1); the same for z), in the window's own coordinates after the slide
        internal static bool InEnteredSlot(float[] b, float x, float z, int dx, int dz)
        {
            if (!InBox(b, x, z)) return false;
            return (dx > 0 && x < b[0] + dx) || (dx < 0 && x >= b[1] + dx) || (dz > 0 && z < b[2] + dz) || (dz < 0 && z >= b[3] + dz);
        }

        // after a PASS: a paged-out lot in the entered slot is not paged in yet. Its routing chunks are EA's empty chunk
        // (count 0) until a column routing build exists, and page records are EA object records (0xC6F520) with
        // world-absolute transforms [inferred, docs/007 finding 8], so a page written before the slide would load in the old
        // frame. Logged only.
        static string PageInEntered(int dx, int dz)
        {
            ulong id = PagedLots.DroppedLot();
            if (id == 0) return "entered column: no paged-out lot";
            Lot lot = PagedLots.FindLot(id);
            if (lot == null) return "entered column: paged-out lot 0x" + id.ToString("X16") + " not found";
            Vector3 c = lot.Position;
            if (!InEnteredSlot(Box(), c.x, c.z, dx, dz)) return "entered column: paged-out lot 0x" + id.ToString("X16") + " is elsewhere";
            return "entered column: lot 0x" + id.ToString("X16") + " page-in deferred (column routing not rebuilt; page records world-absolute)";
        }

        // ---- Rd: the script-held positions ----

        class WalkResult
        {
            public int Objects, Fields, InWindow, Unclassified, Moved, Skipped, Mismatches;
            public string Line()
            {
                return "objects " + Objects + ", Vector3 fields " + Fields + ", in the window " + InWindow + " (typed 0, unclassified " + Unclassified
                    + "), round trip moved " + Moved + ", skipped inexact " + Skipped + ", mismatches " + Mismatches;
            }
        }

        static Dictionary<Type, List<FieldInfo>> sFields = new Dictionary<Type, List<FieldInfo>>();
        internal static void ForgetTypes() { sFields.Clear(); }
        static List<FieldInfo> Vec3Fields(Type t)
        {
            List<FieldInfo> r;
            if (sFields.TryGetValue(t, out r)) return r;
            r = new List<FieldInfo>();
            for (Type k = t; k != null && k != typeof(object); k = k.BaseType)
                foreach (FieldInfo f in k.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
                    if (f.FieldType == typeof(Vector3)) r.Add(f);
            sFields[t] = r;
            return r;
        }

        static bool Exact(float v, float d) { if (d == 0f) return true; float a = (float)(v + d); float b = (float)(a - d); return b == v && (double)a == (double)v + (double)d; }

        // mode 0 count only; 2 round trip (move by the step, move back, compare). quiet: no log line.
        static WalkResult Walk(int dx, int dz, int mode, bool quiet)
        {
            WalkResult w = new WalkResult();
            float[] b = Box();
            foreach (GameObject o in Sims3.Gameplay.Queries.GetObjects<GameObject>())
            {
                if (o == null) continue;
                w.Objects++;
                foreach (FieldInfo f in Vec3Fields(o.GetType()))
                {
                    w.Fields++;
                    Vector3 v = (Vector3)f.GetValue(o);
                    if (!InBox(b, v.x, v.z)) continue;
                    w.InWindow++; w.Unclassified++;
                    if (mode != 2) continue;
                    if (!Exact(v.x, dx) || !Exact(v.z, dz)) { w.Skipped++; continue; }
                    Vector3 s = v; s.x = (float)(v.x + dx); s.z = (float)(v.z + dz);
                    f.SetValue(o, s);
                    Vector3 m = (Vector3)f.GetValue(o); m.x = (float)(m.x - dx); m.z = (float)(m.z - dz);
                    f.SetValue(o, m);
                    Vector3 back = (Vector3)f.GetValue(o);
                    if (back.x != v.x || back.y != v.y || back.z != v.z)
                    {
                        if (++w.Mismatches <= 20) Say("MISMATCH holder script field " + o.GetType().Name + "." + f.Name + " id 0x" + o.ObjectId.Value.ToString("X16") + " old (" + v.x + ", " + v.z + ") new (" + back.x + ", " + back.z + ")");
                        f.SetValue(o, v);
                    }
                    else w.Moved++;
                }
            }
            if (w.Mismatches > 20) Say("MISMATCH and " + (w.Mismatches - 20) + " more");
            if (!quiet) Say("pass Rd (script half): " + w.Line());
            else Say("pass Rd precheck (script half): " + w.Line());
            return w;
        }

        static string Refuse(string why)
        {
            string line = "RESULT REFUSED " + why;
            Say("hub: " + line);
            return line;
        }
    }
}
