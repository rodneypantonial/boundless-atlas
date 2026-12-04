// Boundless Atlas script half of the live rebase, packages P1, P2 and P3 (docs/022 §8.8). It does nothing unless atlas.asi
// runs with [Rebase] Enable=1: without it the internal calls below are not registered, the first one throws and the
// task is not started.
//
// Commands (cheat console, Atlas.Rebase.Command, or Atlas.Rebase.Start / State for the harness):
//   "rebase dx dz"        dev check: dx = dz = 0 is the identity run, anything else a round trip inside one gate (slide,
//                         slide back, compare every holder bit for bit), then the script half's own round trip (Rd).
//   "rebase slide dx dz"  one-way slide (P2). Refused, nothing written, when [PagedLots] Probe is off (paging-off), when
//                         a household, selected or unknown-scope Sim stands in the dropped column, when the native dry
//                         run refuses (a holder unmapped, the dropped column occupied, the binade rule), or when script
//                         fields of unknown meaning hold positions in the window, or in Edit Town. After a PASS the
//                         paged-out lot of the entered column is only logged (page-in deferred).
//   "rebase walk dx dz"   P3 dry run of the heap walk (RebaseWalk.cs): the census of script-held positions, nothing written.
//   "rebase slidecheck dx dz" R-8 dry run of a one-way slide: the hub rules (reported, not stopping) and the native
//                         precheck (lists, R-8 terrain gate, unmapped list); nothing written, no black layer.
//   "rebase hhwatch n dx dz" P3 T3: n ticks of household counts (Sims and household-held positions in the dropped column).
//   "rebase striphash x0 z0 x1 z1 ox oz" R-9 reference half of the live comparison (docs/022 §8.8.16): hashes of the
//                         terrain structures of the cells in [x0, x1) x [z0, z1) of the loaded world, positions minus
//                         (ox, oz); read-only. The window world's half is "rebase slidecheck" with StripBuild=1.
//   "rebase restoreplant dx dz" TEST ONLY (WindowRestore=1, StripProve=1, docs/022 §8.8.18): the next save writes shift
//                         (dx, dz) to both sidecars, so its reload runs the window restore; this session is not moved.
// The native half (native/atlas/rebase.cpp) owns the gate and every native pass.
//
// Rd, the lag shim (§8.5): script-held positions move after the native passes, in this same task, before it yields.
// The script scheduler is cooperative, so no other script runs between the two halves and no script-to-native call
// sees them in different frames: the boundary needs no translation [inferred: one task on the sim thread]. P3: the walk
// is RebaseWalk, a bounded heap walk from every live GameObject and the statics of the script assemblies, with a
// classification table (shift / leave / refuse); an unclassified or refuse key, an unread static or a truncated walk
// refuses a one-way slide. The window shift goes to the sidecar after every EA save (SaveBracket handler "rebase",
// order 30) and is checked after a load.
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
        // P3: the window shift beside the save (sidecar <key>.rebase.jsonl, key ParkCore.PlaceKey); op 0 pending line at
        // the gate, 1 commit after EA's kNoError, 2 drop after a failed save; 0 done, else an error code (F1, G-630)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int WindowSave(int op, string key, long ticks, string witness);
        // 0 matches, 2 the save holds a shift (damaged), 3 the sidecar names another file of this slot (damaged), < 0 refused
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int WindowCheck(string key, long ticks, string witness);
        // R-9: hashes of the terrain structures of the cells in [x0, x1) x [z0, z1), positions minus (ox, oz); cells hashed, < 0 refused
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int StripHash(int x0, int z0, int x1, int z1, int ox, int oz);
        // window restore test plant: 0 set, < 0 refused
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int WindowPlant(int dx, int dz);
        // §8.8.37: op 0 clear the parked object ids, 1 add one (count, -1 full), 2 count the loaded save's sidecar named,
        // 3 that list's id at index id (native rebase 14+)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern long Parked(int op, ulong id);
    }

    public class RebaseTask : Task
    {
        static RebaseTask sInstance;
        bool mRunning = true;
        public static bool Running { get { return sInstance != null; } }  // the fallback start asks (docs/052 §4.1)

        public static void Start()
        {
            // script side only: Drain(2) is the native world quit (strip pack removed, window shift and held roads reset), so
            // running it here undid this load's R-9 pack registration and any window restore (pond rerun 3, 2026-12-04)
            StopTask();
            if (AtlasNative.Has(AtlasNative.kRebase)) { try { RebaseNative.Drain(0); } catch (Exception) { } } // park released
            Rebase.ForgetTypes();
            if (!AtlasNative.Decided("rebase", AtlasNative.kRebase, Start)) return; // not known yet (docs/031 §16.2): retried
            if (!AtlasNative.Has(AtlasNative.kRebase)) return; // never call a missing internal call (AtlasNative.cs)
            try { if (RebaseNative.Version() <= 0) return; } catch (Exception) { return; }
            sInstance = new RebaseTask();
            Simulator.AddObject(sInstance);
            try { CommandSystem.RegisterCommand("rebase", "Atlas: rebase dx dz (0 0 identity, else a round trip) | rebase slide dx dz | rebase walk dx dz | rebase hhwatch ticks dx dz", new CommandHandler(Rebase.OnCheat)); } catch (Exception) { }
            Rebase.RegisterGate();
            Rebase.RegisterWindow();
            try { Rebase.CheckWindow(); } catch (Exception e) { Rebase.Say("window check threw " + e.GetType().Name); }
            Rebase.Say("script half ready (rebase-5), native version " + RebaseNative.Version());
        }

        static void StopTask()
        {
            if (sInstance != null) { sInstance.mRunning = false; sInstance = null; try { CommandSystem.UnregisterCommand("rebase"); } catch (Exception) { } }
        }

        public static void Halt()
        {
            StopTask();
            if (AtlasNative.Has(AtlasNative.kRebase)) { try { RebaseNative.Drain(2); } catch (Exception) { } } // world quit: park released, leak check line
            Rebase.ForgetTypes();
        }

        public override void Simulate()
        {
            while (mRunning)
            {
                try { Rebase.RunQueued(); Rebase.CensusTick(); }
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
        internal static bool Busy { get { return sBusy || sQueued != null; } }   // Born.Tick starts no page-in meanwhile (F4, G-632)

        public static void Say(string line) { if (AtlasNative.Has(AtlasNative.kRebase)) { try { RebaseNative.Log(line); } catch (Exception) { } } }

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
            // §8.8.37: objects parked for a slide that did not happen are still inside the window: back into the world
            if (sParkedObj.Count > 0) { string back = RestoreParkedObjects(0, 0); if (back != null) Say("hub: after '" + text + "': " + back); }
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
                sSaveKey = null;   // a line pending from a save a later gate refused is never committed
                if (RebaseNative.Damaged() == 0) return kind == "travel-start" ? 0u : WindowGate(kind, info);   // a trip writes no sidecar line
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
            int ex, ez, en;
            if (w.Length == 4 && w[0] == "rebase" && w[1] == "walk" && int.TryParse(w[2], out ex) && int.TryParse(w[3], out ez)) return Said(WalkCommand(ex, ez));
            if (w.Length == 4 && w[0] == "rebase" && w[1] == "slidecheck" && int.TryParse(w[2], out ex) && int.TryParse(w[3], out ez)) return Said(SlideCheck(ex, ez));
            int[] h6 = new int[6];
            if (w.Length == 8 && w[0] == "rebase" && w[1] == "striphash")
            {
                for (int i = 0; i < 6; i++) if (!int.TryParse(w[2 + i], out h6[i])) return Refuse("command (use: rebase striphash x0 z0 x1 z1 ox oz)");
                int c = RebaseNative.StripHash(h6[0], h6[1], h6[2], h6[3], h6[4], h6[5]);
                return Said("RESULT CHECKED rebase striphash: " + (c >= 0 ? c + " cells hashed" : "refused " + c) + "; nothing written");
            }
            if (w.Length == 4 && w[0] == "rebase" && w[1] == "restoreplant" && int.TryParse(w[2], out ex) && int.TryParse(w[3], out ez))
            {
                int c = RebaseNative.WindowPlant(ex, ez);
                return c == 0 ? Said("RESULT CHECKED rebase restoreplant: the next save writes shift (" + ex + ", " + ez + ")") : Refuse("restoreplant (" + c + ": needs WindowRestore=1, StripProve=1, whole 256 m cells)");
            }
            if (w.Length == 5 && w[0] == "rebase" && w[1] == "hhwatch" && int.TryParse(w[2], out en) && int.TryParse(w[3], out ex) && int.TryParse(w[4], out ez)) return Said(HhWatch(Math.Max(1, Math.Min(en, 100000)), ex, ez));
            bool slide = w.Length == 4 && w[1] == "slide";
            int at = slide ? 2 : 1, dx, dz;
            if (w.Length != at + 2 || w[0] != "rebase" || !int.TryParse(w[at], out dx) || !int.TryParse(w[at + 1], out dz))
                return Refuse("command (use: rebase dx dz | rebase slide dx dz)");
            if (RebaseNative.Damaged() != 0) return Refuse("damaged (an earlier fault; do not save)");
            if (Sims3.Gameplay.GameStates.IsEditTownState) return Refuse("edit-town (Edit Town holds its own copies of lot positions)");
            if (slide)
            {
                // docs/022 §8.8.31: a household, selected or unknown-scope Sim is never dropped: the largest smaller step
                // that keeps them all inside, or wait (no timeout while the player can still move the Sim)
                int[] step = null; long waitedFrom = 0;
                while ((step = HouseholdStep(dx, dz)) == null)
                {
                    if (!RebaseTask.Running) return Refuse("halted while waiting for the household to leave the dropped column");
                    long now = ClockUs();
                    if (waitedFrom == 0 || now - waitedFrom > 60000000L) { Say("hub: waiting: household Sim in the dropped column of (" + dx + ", " + dz + "), checked again every tick"); waitedFrom = now; }
                    Simulator.Sleep(1);
                }
                if (step[0] != dx || step[1] != dz) { Say("hub: smaller step (" + step[0] + ", " + step[1] + ") of (" + dx + ", " + dz + "): the full step would drop a household Sim; the hub asks again after it"); dx = step[0]; dz = step[1]; }
                ParkSims(dx, dz);
                ParkObjects(dx, dz);
                string why = SlideRefusal(dx, dz, true);
                if (why != null) return Refuse(why);
            }
            // §8.8.29 BlackLayerSkipMs: no black layer when the previous in-window part was under N ms (first slide: black)
            int skipMs = (int)RebaseNative.Window(11);
            bool useBlack = !(skipMs > 0 && sLastInWindowMs >= 0 && sLastInWindowMs < skipMs);
            Say("hub: '" + text + "' black layer " + (useBlack ? "on" : "skipped (last in-window part " + sLastInWindowMs + " ms < " + skipMs + ")") + ", draining the route worker");
            bool black = false;
            int r = -1;
            string tail = "";
            long t0 = ClockUs(), tIn = -1;
            try
            {
                if (useBlack)
                {
                    UIManager.BlackBackground(true); black = true;
                    Simulator.Sleep(1); Simulator.Sleep(1);   // the layer is drawn by the main thread before the gate
                }
                int d = Drain();
                if (d != 0) return Refuse(d == 1 ? "route-worker-busy" : "drain " + d);
                if (slide)
                {
                    // the native dry run first: its refusal names every unmapped holder; nothing is written
                    int c = RebaseNative.Slide(dx, dz, 1);
                    if (c != -11) return Refuse("native precheck (code " + c + ")");
                    // Rd census in slices under the black layer: unclassified, refuse-class, unread statics, truncation or a
                    // shift position in the dropped column keep the slide refused. The heap can change between slices, so the
                    // recorded shift holders and the set of live objects are checked again in this tick, right before the
                    // slide (no yield between here and the native call); a change restarts the census, three tries.
                    RebaseWalk pre = null;
                    string block = "heap-changed between the walk's slices (3 tries)";
                    for (int tries = 1; tries <= 3; tries++)
                    {
                        long print = RootPrint();
                        pre = RdWalk(dx, dz, 0, "precheck", true);
                        string b = pre.Block();
                        if (b != null) { block = b; break; }
                        if (RootPrint() == print && pre.Validate()) { block = null; break; }
                        Say("pass Rd precheck: the heap changed between slices (try " + tries + "), census again");
                    }
                    if (block != null) return Refuse("one-way-unmapped-script: " + block);
                    // the drain and the walk took ticks: a household Sim may have walked into the dropped column meanwhile
                    ParkSims(dx, dz);   // a non-household Sim that walked in meanwhile (no yield: Destroy is EA's own, in this tick)
                    ParkObjects(dx, dz);
                    string again = SlideRefusal(dx, dz, false);
                    if (again != null) return Refuse(again + " (second check, right before the slide)");
                    r = RebaseNative.Slide(dx, dz, 0);
                    // the shift rows move right after the native PASS, before this task yields
                    if (r == 1)
                    {
                        int moved = pre.Apply();
                        int bad; string derived = Derived(null, out bad);   // same tick: the sim never sees the old cache
                        tIn = ClockUs();
                        tail = ", script half: shifted " + moved + " of " + pre.Recorded + " recorded holders, " + derived + ", " + PageInEntered(dx, dz) + ", " + RestoreParked(dx, dz) + ", " + (RestoreParkedObjects(dx, dz) ?? "parked objects: none");
                        if (moved != pre.Recorded || pre.Errors > 0 || bad > 0) { r = 0; Say("MISMATCH script half after a one-way slide: shifted " + moved + " of " + pre.Recorded + ", errors " + pre.Errors + ", " + derived + " (native side already moved: session damaged)"); }
                    }
                }
                else
                {
                    Dictionary<ulong, Matrix44> before = LotTransforms();
                    r = RebaseNative.Run(dx, dz);
                    if (r == 1)
                    {
                        // derived rows: the native round trip must give every lot transform back bit for bit (nothing written)
                        int bad; string derived = Derived(before, out bad);
                        RebaseWalk m = RdWalk(dx, dz, dx != 0 || dz != 0 ? 2 : 0, "round trip", false);
                        tIn = ClockUs();
                        tail = ", script half: " + m.Line() + ", " + derived;
                        // a walk that did not finish under the fade checked only part of the heap
                        if (m.Mismatches > 0 || m.Truncated || bad > 0) r = 0;
                    }
                }
            }
            finally
            {
                try { RebaseNative.Drain(0); } catch (Exception) { }
                if (black) try { UIManager.BlackBackground(false); } catch (Exception) { }
                long t1 = ClockUs();
                if (tIn >= 0) sLastInWindowMs = (int)((tIn - t0) / 1000);
                // cost (§8.8.29): the in-window part (drain + native gate + in-window Rd), the black layer as shown
                Say("Rd cost: in-window " + (tIn >= 0 ? ((tIn - t0) / 1000).ToString() : "-") + " ms, black layer " + (black ? ((t1 - t0) / 1000) + " ms" : "skipped")
                    + ", registry " + (sCensus == null ? "none" : sCensus.HitRoots.Count + " root types, depth " + sCensus.HitDepth + ", census " + sCensusAgeLine()) + ", pending at commit 0 (LazyOutside not built)");
            }
            // -5: the binade or physics-root precheck (nothing written; allowed for a round trip on a 2048 m world)
            string line = r == 1 ? "RESULT PASS " + text + tail : r == 0 ? "RESULT FAIL " + text + tail : r == -99 ? "RESULT FAIL fault (damaged)"
                : r == -5 ? "RESULT REFUSED binade (code -5)" : "RESULT REFUSED code " + r;
            Say("hub: " + line + ", black layer off");
            return line;
        }

        static int Drain()
        {
            if (!AtlasNative.Has(AtlasNative.kRebase)) return -1; // never call a missing internal call (icall-guard-check)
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
        // HB-4 (docs/057): a point is live when no rebase window is set or it lies in the window; unreadable = not live
        internal static bool LivePoint(float x, float z)
        {
            if (!AtlasNative.Has(AtlasNative.kRebase)) return true;   // no rebase: no window, every point live
            try { float[] b = Box(); if (!(b[1] > b[0]) || !(b[3] > b[2])) return true; return InBox(b, x, z); } catch (Exception) { return false; }
        }

        // household, selected and unknown-scope Sims count as household (sims3-modernization PlayerSims.cs rule, no lift)
        internal static bool HouseholdScope(Sim s) { return Scope.HouseholdExempt(s); }   // the shared predicate (AtlasNative.cs); LongRoute.cs too (G-654)

        // §8.8.31 parking: non-household Sims that a slide drops leave the world the way EA's GoToVirtualHome does it
        // (the actor destroyed, its SimDescription kept) and are instantiated again once their position is back inside
        // the window. Cleared at world teardown (ForgetTypes); nothing goes into the save (EA keeps the descriptions).
        static readonly List<SlideParkCore.Parked> sParked = new List<SlideParkCore.Parked>();
        static int sParkedTotal, sRestoredTotal, sRestoreSkipped;

        // the largest step toward (dx, dz) that drops no household-scope Sim (houseboat points included); null: wait
        static int[] HouseholdStep(int dx, int dz)
        {
            float[] b = Box();
            List<float[]> pts = new List<float[]>();
            foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
            {
                if (s == null || !HouseholdScope(s)) continue;
                try
                {
                    Vector3 p = s.Position; pts.Add(new float[] { p.x, p.z });
                    // HB-0: the boat's points count as the Sim's; a throw inside Any answers true: unknown, wait
                    if (HouseboatGuard.Any(s, delegate(float x, float z) { pts.Add(new float[] { x, z }); return false; })) return null;
                }
                catch (Exception) { return null; }   // position unreadable: unknown scope counts as household
            }
            foreach (GameObject o in Sims3.Gameplay.Queries.GetObjects<GameObject>())
            {
                if (o == null || o is Sim) continue;
                try { if (ObjectAction(o) == SlideParkCore.ObjAction.Hold) { Vector3 p = o.Position; pts.Add(new float[] { p.x, p.z }); } }
                catch (Exception) { }   // unreadable: left in place, the native precheck refuses if it is in the column
            }
            return SlideParkCore.Choose(b, pts, dx, dz);
        }

        // park every non-household Sim in the dropped column of (dx, dz); returns how many
        static int ParkSims(int dx, int dz)
        {
            float[] b = Box(); int n = 0;
            foreach (Sim s in new List<Sim>(Sims3.Gameplay.Queries.GetObjects<Sim>()))
            {
                if (s == null || HouseholdScope(s)) continue;   // household, selected and unknown scope: never moved
                try
                {
                    Vector3 p = s.Position;
                    if (!SlideParkCore.Dropped(b, p.x, p.z, dx, dz)) continue;
                    SimDescription d = s.SimDescription;
                    if (s.Parent != null || HouseboatGuard.Any(s, delegate(float x, float z) { return true; })) continue;   // riding or on a boat: the boat's own rule (HB-1)
                    s.InteractionQueue.CancelAllInteractions();
                    s.Destroy();
                    SlideParkCore.Add(sParked, new SlideParkCore.Parked(d.SimDescriptionId, p.x, p.y, p.z, d));
                    n++; sParkedTotal++;
                }
                catch (Exception e) { Say("hub: park: " + SafeName(s) + " threw " + e.GetType().Name + " (left in place; the native precheck refuses if it stays in the column)"); }
            }
            if (n > 0) Say("hub: parked " + n + " non-household Sims of the dropped column (" + dx + ", " + dz + "); parked now " + sParked.Count);
            return n;
        }

        // §8.8.37 objects outside lots: a non-Sim object of the world lot in the dropped column that is in no inventory,
        // not parented, not in use and not owned (SlideParkCore.ObjectRule) leaves the world through EA's RemoveFromWorld
        // (InWorld off, hidden flags all set; the object, its model and its shape stay in EA's lists, so the native slide
        // still moves them and its precheck lets their items leave: RebaseNative.Parked). Back with AddToWorld once its
        // position is inside the window again. The ids go into the window sidecar at a save; the load puts them back.
        static readonly List<SlideParkCore.Parked> sParkedObj = new List<SlideParkCore.Parked>();
        static int sObjParkedTotal, sObjRestoredTotal;
        static bool ParkedCall() { return AtlasNative.Has(AtlasNative.kRebase) && RebaseNative.Version() >= 14; }
        // owned: a vehicle (IOwnableVehicle) may belong to a household and its owner is not read: unknown counts as household
        static SlideParkCore.ObjAction ObjectAction(GameObject o)
        {
            Lot lot = o.LotCurrent;
            bool used = o.InUse || (o.ActorsUsingMe != null && o.ActorsUsingMe.Count > 0);
            return SlideParkCore.ObjectRule(o is Sim, o.InWorld, o.InInventory, o.Parent != null, lot != null && lot.IsWorldLot, used, o is Sims3.Gameplay.Objects.Vehicles.IOwnableVehicle);
        }
        // the native list = the script list (a slide asks the native gate right after)
        static bool SyncParkedNative()
        {
            if (!AtlasNative.Has(AtlasNative.kRebase) || !ParkedCall()) return false;
            RebaseNative.Parked(0, 0);
            foreach (SlideParkCore.Parked p in sParkedObj) if (RebaseNative.Parked(1, p.Id) < 0) { Say("hub: parked objects: the native list is full (" + sParkedObj.Count + ")"); return false; }
            return true;
        }
        static int ParkObjects(int dx, int dz)
        {
            if (!AtlasNative.Has(AtlasNative.kRebase) || !ParkedCall()) return 0;   // an older atlas.asi has no Parked call: nothing parked, the precheck refuses as before
            float[] b = Box(); int n = 0, odd = 0;
            foreach (GameObject o in new List<GameObject>(Sims3.Gameplay.Queries.GetObjects<GameObject>()))
            {
                if (o == null || o is Sim) continue;
                try
                {
                    Vector3 p = o.Position;
                    if (!SlideParkCore.Dropped(b, p.x, p.z, dx, dz) || ObjectAction(o) != SlideParkCore.ObjAction.Park) continue;
                    o.RemoveFromWorld();
                    if (o.InWorld) { odd++; continue; }   // an override that kept it in the world: left, the precheck refuses
                    SlideParkCore.Add(sParkedObj, new SlideParkCore.Parked(o.ObjectId.Value, p.x, p.y, p.z, o));
                    n++; sObjParkedTotal++;
                }
                catch (Exception) { odd++; }   // unknown state: left in place (native refusal, safety net)
            }
            if (!SyncParkedNative()) return n;
            if (n > 0 || odd > 0) Say("hub: parked " + n + " objects outside lots in the dropped column (" + dx + ", " + dz + "), left " + odd + " (unreadable or kept in the world); parked objects now " + sParkedObj.Count);
            return n;
        }
        // after a one-way slide (or (0, 0) after a slide that did not run): the ones inside the window come back
        static string RestoreParkedObjects(int dx, int dz)
        {
            if (!AtlasNative.Has(AtlasNative.kRebase) || !ParkedCall()) return null;
            SlideParkCore.Shift(sParkedObj, dx, dz);
            int back = 0, skip = 0;
            List<SlideParkCore.Parked> due = SlideParkCore.TakeDue(sParkedObj, Box());
            foreach (SlideParkCore.Parked p in due)
            {
                GameObject o = p.Handle as GameObject;
                try
                {
                    if (o == null || o.HasBeenDestroyed || o.InWorld) { skip++; continue; }   // gone, or EA put it back meanwhile
                    o.AddToWorld(); back++;
                }
                catch (Exception) { skip++; }
            }
            SyncParkedNative();
            sObjRestoredTotal += back;
            return due.Count == 0 && dx == 0 && dz == 0 ? null : "parked objects: restored " + back + ", skipped " + skip + ", still parked " + sParkedObj.Count + " (total parked " + sObjParkedTotal + ")";
        }
        // at the load: the objects the save's sidecar names (out of the world when saved) come back into the list, or into
        // the world when inside the window; gone or already in the world: dropped from the list (clean up on load)
        static void LoadParkedObjects()
        {
            if (!AtlasNative.Has(AtlasNative.kRebase) || !ParkedCall()) return;
            int n = (int)RebaseNative.Parked(2, 0), kept = 0, back = 0, gone = 0;
            if (n <= 0) return;
            float[] b = Box();
            for (int i = 0; i < n; i++)
            {
                ulong id = (ulong)RebaseNative.Parked(3, (ulong)i);
                try
                {
                    GameObject o = GameObject.GetObject(new ObjectGuid(id));
                    if (o == null || o.HasBeenDestroyed || o.InWorld) { gone++; continue; }
                    Vector3 p = o.Position;
                    if (SlideParkCore.InBox(b, p.x, p.z)) { o.AddToWorld(); back++; continue; }
                    World.ObjectSetHiddenFlags(o.ObjectId, uint.MaxValue);   // RemoveFromWorld's native half again (InWorld is already off)
                    SlideParkCore.Add(sParkedObj, new SlideParkCore.Parked(id, p.x, p.y, p.z, o)); kept++;
                }
                catch (Exception) { gone++; }
            }
            SyncParkedNative();
            Say("window check: parked objects of the save: " + n + ", still parked " + kept + ", back in the world " + back + ", gone or already in the world " + gone);
        }

        // after a one-way slide: parked positions follow it, the ones inside the window again come back
        static string RestoreParked(int dx, int dz)
        {
            SlideParkCore.Shift(sParked, dx, dz);
            int back = 0, skip = 0;
            foreach (SlideParkCore.Parked p in SlideParkCore.TakeDue(sParked, Box()))
            {
                SimDescription d = p.Handle as SimDescription;
                try
                {
                    // EA instantiated it meanwhile, or it is gone: nothing to bring back
                    if (d == null || d.CreatedSim != null) { skip++; continue; }
                    if (d.Instantiate(new Vector3(p.X, p.Y, p.Z)) != null) back++; else skip++;
                }
                catch (Exception) { skip++; }
            }
            sRestoredTotal += back; sRestoreSkipped += skip;
            return "parked Sims: restored " + back + ", skipped " + skip + ", still parked " + sParked.Count + " (total parked " + sParkedTotal + ")";
        }

        // page: page out the one ordinary lot of the leaving strip (R-9, real slides only; slidecheck and the second check
        // only classify)
        static string SlideRefusal(int dx, int dz, bool page)
        {
            int pv = 0;
            // P1's internal calls are missing at Probe=0: a second call of a missing one jumps to address 0, no catch helps
            // (AtlasNative.cs, docs/031 §12), so ask Has(kP1) first (EIP 0 crash on 'rebase slidecheck' at Probe=0, 2026-11-27)
            if (AtlasNative.Has(AtlasNative.kP1)) { try { pv = Native.Version(); } catch (Exception) { pv = 0; } }
            if (pv <= 0) { Say("hub: slide check: paging off ([PagedLots] Probe=0 or the probe absent; p1 group " + (AtlasNative.Has(AtlasNative.kP1) ? "registered" : "not registered") + ")"); return "paging-off"; }
            float[] b = Box();
            int simsIn = 0, hhIn = 0, posUnknown = 0; string first = null;
            foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
            {
                if (s == null) continue;
                Vector3 p = Vector3.Zero; bool ok = true, d = false;
                try
                {
                    p = s.Position;
                    // HB-0 (docs/057): a Sim on a houseboat stands in EA's strip; its boat may be in the column
                    d = Dropped(b, p, dx, dz) || HouseboatGuard.Any(s, delegate(float x, float z) { return Dropped(b, new Vector3(x, 0f, z), dx, dz); });
                }
                catch (Exception) { ok = false; }
                int k = HouseboatCore.SlideSim(ok, d && HouseholdScope(s), d);   // a throw is unknown scope: never skipped
                if (k == HouseboatCore.kUnknown) { posUnknown++; HouseboatGuard.CountPosUnknown(); continue; }
                if (k == HouseboatCore.kSkip) continue;
                simsIn++;
                if (k == HouseboatCore.kHouseholdIn) { hhIn++; if (first == null) first = SafeName(s) + " at (" + p.x + ", " + p.z + ")"; }
            }
            Say("hub: slide check: window x [" + b[0] + ", " + b[1] + ") z [" + b[2] + ", " + b[3] + "), Sims in the dropped column " + simsIn + " (household scope " + hhIn + "), position unreadable " + posUnknown + ", paging on");
            string simWhy = HouseboatCore.SlideSims(hhIn, posUnknown, first);
            if (simWhy != null) return simWhy;
            int hulls, hullsIn;   // HB-1 (docs/057): hulls are objects, not Sims; scope from their lot, driver and Sims on board
            string boat = HouseboatGuard.HullRefusal(delegate(float x, float z) { return Dropped(b, new Vector3(x, 0f, z), dx, dz); }, out hulls, out hullsIn);
            if (hulls > 0) Say("hub: slide check: houseboat hulls " + hulls + ", in the dropped column " + hullsIn);
            if (boat != null) return boat;
            return RebaseNative.Window(8) != 0.0f ? LeavingLots(b, dx, dz, page) : null;
        }

        // R-9 (docs/022 §8.8.16): lots in the leaving strip (origin or centre in the dropped column; with [Rebase] LotCells=1
        // also any corner of the footprint, docs/058 G-662). P1's Refusal keeps
        // every household, active, home, property, Sim-held, near (household Sim or camera within FarM) and unknown-scope
        // lot refused; an ordinary lot is paged out through P1 (out + drop), so the native gate sees an empty paged shell
        // that leaves with the step. P1 holds one page: a second ordinary lot refuses. The native gate stays the authority
        // (any live lot with a corner in the strip refuses there).
        static string sAuditKey;   // the last slide attempt the footprint audit line was written for
        static string LeavingLots(float[] b, int dx, int dz, bool page)
        {
            PagedLots.Scope scope = PagedLots.BuildScope();
            List<Lot> pageable = new List<Lot>();
            int shells = 0, straddle = 0;
            // [Rebase] LotCells=1 (docs/058 option C lot-only, G-662): the lot leaves when any corner of its footprint does, as
            // the native gate tests it; 0 keeps the origin-or-centre test (the native gate then refuses a corner-only lot)
            bool cells = RebaseNative.Window(9) != 0.0f;
            List<Sim> hhSims = cells ? HouseholdSims() : null;
            if (cells && hhSims == null) return "lot-in-leaving-strip: the Sim list threw (unknown scope)";
            // pass 1: the leaving lots (every one, before any refusal, so the audit line lists them all)
            List<Lot> leaving = new List<Lot>();
            int cornerOnly = 0; string ex = "";
            foreach (Lot lot in LotManager.AllLots)
            {
                if (lot == null || lot.IsWorldLot) continue;
                Vector3 o, c; int[] box = null;
                try { o = lot.Position; c = lot.GetCenterPosition(); if (cells) box = Footprint(lot); } catch (Exception) { return "lot-in-leaving-strip: a lot position threw (unknown scope)"; }
                bool point = Dropped(b, o, dx, dz) || Dropped(b, c, dx, dz);
                if (!point && (box == null || !LotFootprint.Leaving(b, box, dx, dz))) continue;
                if (!point) cornerOnly++;
                if (box != null && LotFootprint.Cells(box, 256).Count > 1) straddle++;   // over a 256 m line: one unit in every cell it touches
                if (box != null && leaving.Count < 3) ex += " 0x" + lot.LotId.ToString("X16") + " [" + box[0] + " " + box[1] + " " + box[2] + " " + box[3] + "]";
                leaving.Add(lot);
            }
            // I-058-5 / I-058-6 audit, once per slide attempt (step and window epoch; a real slide asks twice): joined with the
            // native "lot footprint native:" line by lot id (native int bounds inside this box; the same leaving count)
            string key = dx + "," + dz + "," + RebaseNative.Window(6);
            if (cells && key != sAuditKey) { sAuditKey = key; Say("lot footprint script: leaving " + leaving.Count + ", corner-only " + cornerOnly + ", over a 256 m line " + straddle + "; first 3:" + (ex.Length > 0 ? ex : " none")); }
            foreach (Lot lot in leaving)
            {
                if (PagedLots.DroppedLot() == lot.LotId) { shells++; continue; }   // P1's page is out and the lot is empty
                string hh = cells ? HouseholdLot(lot, hhSims) : null;
                if (hh != null) return "lot-in-leaving-strip: lot 0x" + lot.LotId.ToString("X16") + " '" + SafeLot(lot) + "': " + hh;
                string why = PagedLots.Refusal(lot, scope);
                if (why != null) return "lot-in-leaving-strip: lot 0x" + lot.LotId.ToString("X16") + " '" + SafeLot(lot) + "': " + why;
                pageable.Add(lot);
            }
            Say("hub: R-9 leaving strip: ordinary lots " + pageable.Count + ", paged shells " + shells + (cells ? ", over a 256 m line " + straddle + " (LotCells=1)" : "") + (page ? "" : " (classified only)"));
            if (pageable.Count == 0 || !page) return null;
            if (pageable.Count > 1) return "leaving-strip-lots-over-pager: " + pageable.Count + " ordinary lots, P1 holds one page";
            ulong id = pageable[0].LotId;
            string r = PagedLots.Run(PagedLots.kCmdOut, id);
            if (r.IndexOf("RESULT PASS") < 0) return "leaving-strip-page-out: lot 0x" + id.ToString("X16") + ": " + r;
            r = PagedLots.Run(PagedLots.kCmdDrop, 0);
            if (r.IndexOf("RESULT PASS") < 0) return "leaving-strip-drop: lot 0x" + id.ToString("X16") + ": " + r;
            Say("hub: R-9 leaving strip: lot 0x" + id.ToString("X16") + " paged out (P1 out + drop); a later refusal leaves it paged out ('p1 in' brings it back)");
            return null;
        }
        // the lot's integer footprint box from its four corners (LotFootprint.IntBox); throws when the corners are missing
        static int[] Footprint(Lot lot)
        {
            Corners k = lot.Corners;
            if (k == null) throw new InvalidOperationException("no corners");
            float[] xs = new float[4], zs = new float[4];
            for (int i = 0; i < 4; i++) { Vector3 p = k[i]; xs[i] = p.x; zs[i] = p.z; }
            return LotFootprint.IntBox(xs, zs);
        }

        // every Sim Scope.HouseholdExempt names (household, selected, unknown scope); null when the list throws
        static List<Sim> HouseholdSims()
        {
            try
            {
                List<Sim> l = new List<Sim>();
                foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>()) if (s != null && HouseholdScope(s)) l.Add(s);   // the selected Sim included
                return l;
            }
            catch (Exception) { return null; }
        }

        // LotCells: a lot a household-scope Sim stands on or lives on is never paged while controlled (household rule,
        // before P1's Refusal, which also refuses it); any doubt refuses
        static string HouseholdLot(Lot lot, List<Sim> hh)
        {
            foreach (Sim s in hh)
            {
                try
                {
                    if (s.LotCurrent == lot) return "household-scope Sim " + SafeName(s) + " on the lot";
                    if (s.LotHome == lot) return "home lot of household-scope Sim " + SafeName(s);
                }
                catch (Exception) { return "household-scope Sim check threw (unknown scope)"; }
            }
            return null;
        }

        static string SafeLot(Lot l) { try { return l.Name; } catch (Exception) { return "?"; } }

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

        // ---- Rd: the script-held positions (P3: RebaseWalk, a bounded heap walk from the live objects and the statics) ----

        static List<Type> sStaticTypes;
        internal static void ForgetTypes() { ForgetRegistry(); sParked.Clear(); sParkedObj.Clear(); sStaticTypes = null; sAuditKey = null; RebaseWalk.Forget(); if (sClock != null) { try { sClock.Dispose(); } catch (Exception) { } sClock = null; } }

        // EA's microsecond StopWatch for the walk's slices (the game's System.dll has no Stopwatch); freed at Halt
        static StopWatch sClock;
        static long ClockUs()
        {
            if (sClock == null) { sClock = StopWatch.Create(StopWatch.TickStyles.Microseconds); sClock.Start(); }
            return (long)sClock.GetElapsedTime();
        }

        // the static roots: every non-generic type of the game and mod script assemblies (System ones left out)
        static List<Type> StaticTypes()
        {
            if (sStaticTypes != null) return sStaticTypes;
            List<Type> l = new List<Type>();
            foreach (Assembly a in AppDomain.CurrentDomain.GetAssemblies())
            {
                string n = a.GetName().Name;
                if (n == "mscorlib" || n == "System" || n.StartsWith("System.") || n.StartsWith("Mono.")) continue;
                Type[] ts;
                try { ts = a.GetTypes(); } catch (ReflectionTypeLoadException e) { ts = e.Types; } catch (Exception) { continue; }
                foreach (Type t in ts) if (t != null && !t.ContainsGenericParameters && t != typeof(RebaseWalk)) l.Add(t);
            }
            sStaticTypes = l;
            return l;
        }

        // the live object set, for the check after a sliced census: count and the sum of the object ids
        // shortcut: a holder created and dropped inside one census with the same object set is not seen; a per-object
        // generation counter would catch it, once a census hit shows one
        static long RootPrint()
        {
            long n = 0, sum = 0;
            foreach (GameObject o in Sims3.Gameplay.Queries.GetObjects<GameObject>()) if (o != null) { n++; sum += (long)o.ObjectId.Value; }
            return sum ^ (n << 48);
        }

        static List<object> Roots()
        {
            List<object> l = new List<object>();
            foreach (GameObject o in Sims3.Gameplay.Queries.GetObjects<GameObject>()) if (o != null) l.Add(o);
            return l;
        }

        // a Sim root: household, selected or unknown scope; every other live object counts as not household (its own
        // Sims are roots of their own); statics count as household inside RebaseWalk
        static bool RootScope(object r) { Sim s = r as Sim; return s != null && HouseholdScope(s); }

        // ---- derived rows (RebaseWalk kTable "derived"): refetched from the native side, never shifted ----
        // Lot.mWorldToLotTransform is EA's cache of World.LotGetWorldToLotTransform (set in UpdateCornersAndPosition; no
        // script reader besides the public getter) [verified]. Its pos row is an inverse translation, so it is often
        // outside the window and the walk cannot see it: every non-world lot is refetched, whether the walk hit it or not.
        static FieldInfo sW2L;
        static FieldInfo W2L() { if (sW2L == null) sW2L = typeof(Lot).GetField("mWorldToLotTransform", BindingFlags.Instance | BindingFlags.NonPublic); return sW2L; }
        static Dictionary<ulong, Matrix44> LotTransforms()
        {
            Dictionary<ulong, Matrix44> d = new Dictionary<ulong, Matrix44>();
            foreach (Lot lot in LotManager.AllLots) if (lot != null && !lot.IsWorldLot) d[lot.LotId] = World.LotGetWorldToLotTransform(lot.LotId);
            return d;
        }
        static bool Same(Vector4 a, Vector4 b) { return Bits(a.x) == Bits(b.x) && Bits(a.y) == Bits(b.y) && Bits(a.z) == Bits(b.z) && Bits(a.w) == Bits(b.w); }
        static bool Same(Matrix44 a, Matrix44 b) { return Same(a.right, b.right) && Same(a.up, b.up) && Same(a.at, b.at) && Same(a.pos, b.pos); }
        static int Bits(float f) { return BitConverter.ToInt32(BitConverter.GetBytes(f), 0); }
        // before == null (one-way slide): write the native transform into every lot's cache, in the slide's tick.
        // before != null (round trip): compare the native transforms with the ones read before the native pass, write nothing.
        // bad: a lot missing or differing on the round trip, or the cache field gone (safety nets)
        internal static string Derived(Dictionary<ulong, Matrix44> before, out int bad)
        {
            bad = 0;
            FieldInfo f = W2L();
            if (f == null) { bad = 1; return "derived: Lot.mWorldToLotTransform not found"; }
            int n = 0, changed = 0;
            foreach (Lot lot in LotManager.AllLots)
            {
                if (lot == null || lot.IsWorldLot) continue;   // EA never sets the world lot's (UpdateLotPosition world branch)
                n++;
                Matrix44 now = World.LotGetWorldToLotTransform(lot.LotId);
                if (before != null)
                {
                    Matrix44 was;
                    if (!before.TryGetValue(lot.LotId, out was) || !Same(was, now)) bad++;
                    continue;
                }
                if (!Same((Matrix44)f.GetValue(lot), now)) changed++;
                f.SetValue(lot, now);
            }
            if (before != null && n != before.Count) bad++;
            return before != null ? "derived: lot transforms " + n + ", round trip differs " + bad : "derived: lot transforms " + n + " refetched, changed " + changed;
        }

        // mode 0 count, 1 one-way shift rows, 2 round trip; the precheck re-validates its record in the slide's tick
        // slices: under the black layer (precheck, round trip) 50 ms of walking per tick, at most 60 s; the dry run command
        // walks with the world running, 8 ms per tick, at most 120 s (a census, nothing written). The live SV round trip
        // spent two thirds of its 20 s cap in 758 yields of 8 ms slices and stopped at 236k objects (12-04).
        const int kSliceMs = 8, kBlackSliceMs = 50;

        // ---- registry (§8.8.29, [Rebase] RdRegistry): a background census (world running, small slices) finds the root
        // types and depth where non-leave script positions live; a slide walks only those (plus root types the census never
        // saw). RdRegistry=2 also runs the full walk and compares (debug). No census yet: the full walk, which then serves
        // as the census.
        static RebaseWalk sCensus;
        static long sCensusAtUs = -1;
        static int sLastInWindowMs = -1;
        const int kCensusSliceMs = 4, kCensusEveryMs = 300000;
        static string sCensusAgeLine() { return sCensusAtUs < 0 ? "-" : ((ClockUs() - sCensusAtUs) / 1000000) + " s old"; }
        internal static void ForgetRegistry() { sCensus = null; sCensusAtUs = -1; sLastInWindowMs = -1; }

        internal static void CensusTick()
        {
            if (sQueued != null || !AtlasNative.Has(AtlasNative.kRebase)) return;
            if ((int)RebaseNative.Window(10) == 0) return;
            if (sCensus != null && ClockUs() - sCensusAtUs < (long)kCensusEveryMs * 1000) return;
            float[] b = Box();
            RebaseWalk w = new RebaseWalk();
            w.X0 = b[0]; w.X1 = b[1]; w.Z0 = b[2]; w.Z1 = b[3]; w.Mode = 0;
            w.BudgetMs = kCensusSliceMs; w.MaxTotalMs = 600000; w.NowUs = ClockUs;
            // a queued command ends the census at its next slice (truncated: the old registry stays)
            w.Yield = delegate { Simulator.Sleep(0); if (sQueued != null) w.MaxTotalMs = 0; };
            w.Run(Roots(), RootScope, StaticTypes());
            if (w.Truncated) { Say("Rd registry census: cut short (" + w.Ms + " ms), registry kept"); sCensusAtUs = ClockUs(); return; }
            sCensus = w; sCensusAtUs = ClockUs();
            Say("Rd registry census: " + w.HitRoots.Count + " root types with positions, depth " + w.HitDepth + ", root types seen " + w.RootTypes.Count + ", " + w.Line());
        }

        // the slide's Rd: the registry walk when RdRegistry >= 1 and a census exists, else the full walk
        static RebaseWalk RdWalk(int dx, int dz, int mode, string what, bool record)
        {
            int reg = AtlasNative.Has(AtlasNative.kRebase) ? (int)RebaseNative.Window(10) : 0;
            if (reg == 0 || sCensus == null)
            {
                RebaseWalk f = Walk(dx, dz, mode, what, record);
                if (reg != 0 && !f.Truncated) { sCensus = f; sCensusAtUs = ClockUs(); }
                return f;
            }
            RebaseWalk w = Walk(dx, dz, mode, what + " (registry)", record, RebaseWalk.RegistryRoots(Roots(), sCensus), RebaseWalk.RegistryStatics(StaticTypes(), sCensus), sCensus.HitDepth);
            if (reg == 2)
            {
                RebaseWalk full = Walk(dx, dz, mode, what + " (full, registry check)", record);
                string d = RebaseWalk.Diff(full, w);
                Say("Rd registry check: " + (d == null ? "equal" : "DIFF " + d));
                if (d != null) { sCensus = full; sCensusAtUs = ClockUs(); return full; }   // the full walk is the authority
            }
            return w;
        }
        static RebaseWalk Walk(int dx, int dz, int mode, string what) { return Walk(dx, dz, mode, what, false); }
        static RebaseWalk Walk(int dx, int dz, int mode, string what, bool record) { return Walk(dx, dz, mode, what, record, Roots(), StaticTypes(), int.MaxValue); }
        static RebaseWalk Walk(int dx, int dz, int mode, string what, bool record, List<object> roots, List<Type> statics, int maxDepth)
        {
            float[] b = Box();
            RebaseWalk w = new RebaseWalk();
            bool dry = what == "dry run";
            w.X0 = b[0]; w.X1 = b[1]; w.Z0 = b[2]; w.Z1 = b[3]; w.Dx = dx; w.Dz = dz; w.Mode = mode;
            w.Record = record; w.BudgetMs = dry ? kSliceMs : kBlackSliceMs; w.MaxTotalMs = dry ? 120000 : 60000;
            w.NowUs = ClockUs; w.Yield = delegate { Simulator.Sleep(0); }; w.MaxDepth = maxDepth;
            WorldFrame(w);
            w.Run(roots, RootScope, statics);
            Say("pass Rd " + what + " (script half): " + w.Line());
            int n = 0;
            foreach (RebaseWalk.Row r in w.Sorted())
            {
                if (++n > 200) { Say("Rd row: and " + (w.Rows.Count - 200) + " more keys"); break; }   // every key the census saw (25 on SV 12-04)
                Say("Rd row: " + r.Kind.ToString().ToLowerInvariant() + " " + r.Key + " hits " + r.Hits + " (household scope " + r.Household + ", dropped column " + r.Dropped
                    + ", inexact " + r.Inexact + ") first (" + r.X + ", " + r.Z + ")" + (r.Family != null ? " [family " + r.Family + "]" : ""));
            }
            return w;
        }

        // §8.8.41 the world lot's corners, position and entry point come from World.GetTerrainExtents() (UpdateLotPosition,
        // world branch) [verified]; the terrain extents are the window's and do not move with a slide [inferred: the
        // window logs the same bounds before and after]: left, never shifted, never counted in the dropped column
        static void WorldFrame(RebaseWalk w)
        {
            try
            {
                Lot wl = LotManager.GetWorldLot();
                if (wl == null) return;
                w.Fixed[wl] = "mPosition";
                BindingFlags bf = BindingFlags.Instance | BindingFlags.NonPublic;
                FieldInfo e = typeof(Lot).GetField("mLotEntryPnts", bf), p = typeof(Corners).GetField("mPoints", bf);
                object ea = e != null ? e.GetValue(wl) : null, pa = p != null && wl.Corners != null ? p.GetValue(wl.Corners) : null;
                if (ea != null) w.Fixed[ea] = null;
                if (pa != null) w.Fixed[pa] = null;
            }
            catch (Exception) { }   // not found: the world lot's rows stay shift (the old behaviour)
        }

        // "rebase walk dx dz": the census of the script-held positions for that step, nothing written
        // "rebase slidecheck dx dz": the native dry run (code -11 = it would run) after the hub rules, which are only
        // reported here; the route worker is drained for the native gate and released after it. Nothing is written.
        static string SlideCheck(int dx, int dz)
        {
            if (RebaseNative.Damaged() != 0) return Refuse("damaged (an earlier fault; do not save)");
            string hub = SlideRefusal(dx, dz, false);
            int c = -1;
            try
            {
                int d = Drain();
                if (d != 0) return Refuse(d == 1 ? "route-worker-busy" : "drain " + d);
                c = RebaseNative.Slide(dx, dz, 1);
            }
            finally { try { RebaseNative.Drain(0); } catch (Exception) { } }
            return "RESULT CHECKED rebase slidecheck " + dx + " " + dz + ": native code " + c + (c == -11 ? " (would run)" : " (refused)") + ", hub " + (hub == null ? "ok" : "refuses: " + hub) + "; nothing written";
        }

        static string WalkCommand(int dx, int dz)
        {
            RebaseWalk w = Walk(dx, dz, 0, "dry run");
            string why = w.Block();
            return "RESULT PASS rebase walk " + dx + " " + dz + ": " + w.Line() + "; one-way " + (why == null ? "not blocked by the script half" : "blocked: " + why);
        }

        // ---- the window in the sidecar (docs/038 §7 T1): saved in window coordinates, the shift beside the save ----

        // F1 (G-630): the sidecar is keyed by game guid + save id (ParkCore.PlaceKey, as the placement file) and names its
        // save by clock ticks and a witness, so a Save As, an older backup of the slot, a crash between EA's save and Post
        // or a failed replace never applies another file's frame: the load marks the session damaged instead
        static string sBracket, sSaveKey, sSaveWitness;
        static long sSaveTicks;
        static string LoadedSaveId()
        {
            try { using (LoadSaveFileInfo info = LoadSaveManager.GetCurrentSaveGameInfo()) return info != null ? info.ID ?? "" : ""; } catch (Exception) { return ""; }
        }
        static string GameKey(string saveId) { try { return ParkCore.PlaceKey(LoadSaveManager.GetCurrentGameGuid(), saveId); } catch (Exception) { return null; } }
        // read from the save's own world state, live: id and whole-metre position of the lowest-id lot (pass L moves lots,
        // so a slid and an unslid file of one clock time differ); "none" without lots
        internal static string Witness()
        {
            Lot best = null;
            try { foreach (Lot l in LotManager.AllLots) if (l != null && l.LotId != 0 && (best == null || l.LotId < best.LotId)) best = l; } catch (Exception) { best = null; }
            if (best == null) return "none";
            try { Vector3 p = best.Position; return best.LotId.ToString("x") + ":" + (int)Math.Round(p.x) + "," + (int)Math.Round(p.z); } catch (Exception) { return "none"; }
        }

        // the gate (not damaged): pending sidecar line before EA's body; a slid window that cannot be recorded refuses the save
        static uint WindowGate(string kind, LoadSaveFileInfo info)
        {
            string id = null; try { id = info != null ? info.ID : null; } catch (Exception) { }
            sSaveKey = GameKey(string.IsNullOrEmpty(id) ? LoadedSaveId() : id);   // Save As: the new name, not the loaded one
            sSaveTicks = Sims3.Gameplay.Utilities.SimClock.CurrentTicks; sSaveWitness = Witness();
            int r = sSaveKey == null ? -1 : RebaseNative.WindowSave(0, sSaveKey, sSaveTicks, sSaveWitness);
            if (r == 0) return 0;
            bool slid = RebaseNative.Window(4) != 0 || RebaseNative.Window(5) != 0;
            Say("window save: pending line not written (code " + r + ")" + (slid ? ", the window is slid: save refused" : "; the load of this save is marked damaged"));
            if (!slid) return 0;
            if (kind == "save")
            {
                try { StyledNotification.Show(new StyledNotification.Format("Boundless Atlas refused this save: it could not record the world position beside it. Your last save is intact.", StyledNotification.NotificationStyle.kSystemMessage)); }
                catch (Exception) { }
            }
            return SaveBracket.kRefuseCode;
        }

        internal static void RegisterWindow()
        {
            if (sBracket != null) return;
            sBracket = SaveBracket.Register("rebase", 30, null, delegate(object token, string kind, uint result)
            {
                string k = sSaveKey; sSaveKey = null;
                if (k == null) return;   // no pending line (the gate did not run or had no key)
                int r = RebaseNative.WindowSave(result == 0 ? 1 : 2, k, sSaveTicks, sSaveWitness);
                if (r != 0) Say("window save: commit code " + r + " (the load of this save is marked damaged)");
            }) ?? "ok";
            if (sBracket != "ok") Say("window save not active: " + sBracket);
        }

        // after a world load: a sidecar line with a shift this build cannot restore, or one naming another file, marks the
        // session damaged
        internal static void CheckWindow()
        {
            string k = GameKey(LoadedSaveId());
            if (k == null) return;
            int r = RebaseNative.WindowCheck(k, Sims3.Gameplay.Utilities.SimClock.CurrentTicks, Witness());
            if (r == 2) Say("window check: the save was written after a slide; restore not built, session marked damaged (saves refused)");
            if (r == 3) Say("window check: the sidecar names another file of this slot (older backup, lost commit); plain load, session marked damaged (saves refused)");
            if (r == 0) LoadParkedObjects();
        }

        // ---- T3: household watch, counts only ----

        // "rebase hhwatch N": N ticks, each the slide check's household count and a dry-run walk over household roots;
        // a tick is clean when both are 0 (no household Sim in the dropped column, no household-held script position there)
        static string HhWatch(int ticks, int dx, int dz)
        {
            int clean = 0, dirty = 0;
            float[] b = Box();
            for (int i = 0; i < ticks; i++)
            {
                int hh = 0;
                List<object> roots = new List<object>();
                foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
                {
                    if (s == null || !HouseholdScope(s)) continue;
                    roots.Add(s);
                    Vector3 p; try { p = s.Position; } catch (Exception) { hh++; continue; }
                    if (Dropped(b, p, dx, dz) || HouseboatGuard.Any(s, delegate(float x, float z) { return Dropped(b, new Vector3(x, 0f, z), dx, dz); })) hh++;  // HB-0
                }
                RebaseWalk w = new RebaseWalk();
                w.X0 = b[0]; w.X1 = b[1]; w.Z0 = b[2]; w.Z1 = b[3]; w.Dx = dx; w.Dz = dz; w.Mode = 0; w.MaxDepth = 3;
                w.Run(roots, delegate(object r) { return true; }, null);
                int held = 0; foreach (RebaseWalk.Row r in w.Rows.Values) held += r.Dropped;
                if (hh == 0 && held == 0) clean++; else { dirty++; if (dirty <= 5) Say("hhwatch tick " + i + ": household Sims in the dropped column " + hh + ", household-held positions there " + held); }
                Simulator.Sleep(1);
            }
            return "RESULT PASS rebase hhwatch " + ticks + ": clean ticks " + clean + ", dirty " + dirty;
        }

        static string Said(string line) { Say("hub: " + line); return line; }

        static string Refuse(string why)
        {
            string line = "RESULT REFUSED " + why;
            Say("hub: " + line);
            return line;
        }
    }
}
