// Boundless Atlas script half of the rings build (docs/028): drives the fog tick, feeds the imposter pager its viewer
// points and lots, and owns the script side of the paged-lot save guard. Native half: native/atlas/rings.cpp. Idle
// unless atlas.asi runs with [Rings] Fog=1, [Rings] ImposterPager=1 or [PagedLots] SaveGuard=1 (the internal calls are
// registered only then; the first call throws and the task never starts).
//
// Household Sims: every Sim of the active household, the selected Sim and every Sim of unknown scope (no household or
// no description) is a viewer point, so their squares are never D0; the household's home lot and the active lot are
// sent exempt. No active household = no viewer point = nothing vetoed. The pager only hides a far lot's picture: no Sim
// changes. [Experimental] HouseholdToo does not apply (nothing here is household-exempt work).
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Sims3.Gameplay;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;

namespace Atlas
{
    // Registered by atlas.asi (rings.cpp) once the script host exists, only when one of the three switches is on.
    public static class RingsNative
    {
        // fog check (every tick), runtime switch re-read, periodic summary; bit 1 fog, 2 pager, 4 save guard live
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Tick();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int SquareM();
        // positions in whole metres (x, z). One pager update: Begin, Viewer per viewer point, Lot per lot (1 = D0), Commit (why: 0 in force, else lifted)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Begin();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Viewer(int x, int z);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Lot(ulong lotId, int x, int z, int exempt);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Commit(int why);
        // world quit: fog restored, veto lifted, paged list cleared, summary line
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Quit();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Summary(string tag);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Say(string line);
        // save guard block source 0 (p1-damaged) or 3 (harness-test); null or "" clears it
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void SaveBlock(int source, string why);
        // 1 once when a RegenImposter of this lot was blocked while it was paged
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int RegenOwed(ulong lotId);
        // counters: 0 fog applies, 1 reapplies, 2 restores, 3 vetoes, 4 drops, 5 shown, 6 refused, 7 allowed, 8 regen
        // blocked, 9 dirty held, 10 faults, 11 quiet lines; 100 lots in D0 now
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Count(int what);
    }

    public class RingsTask : Task
    {
        const int kPagerEvery = 30;   // sim ticks between pager updates
        static RingsTask sInstance;
        bool mRunning = true;

        public static void Start()
        {
            Halt();
            int live;
            try { live = RingsNative.Tick(); } catch (Exception) { return; } // native half absent or every switch off
            if (live == 0) return;
            sInstance = new RingsTask();
            Simulator.AddObject(sInstance);
            Rings.Say("atlas:rings script ready (" + Rings.kBuild + ") live=" + live);
        }

        public static void Halt()
        {
            if (sInstance != null) { sInstance.mRunning = false; sInstance = null; }
        }

        public static void Quit()
        {
            bool was = sInstance != null;
            Halt();
            if (was) try { RingsNative.Quit(); } catch (Exception) { }
        }

        public override void Simulate()
        {
            int n = 0;
            while (mRunning)
            {
                int live = 0;
                try { live = RingsNative.Tick(); }
                catch (Exception e) { Rings.Fault("tick", e); }
                if ((live & 2) != 0 && ++n % kPagerEvery == 0) Rings.PagerUpdate();
                Simulator.Sleep(1);
            }
            Simulator.DestroyObject(ObjectId);
        }
    }

    public static class Rings
    {
        public const string kBuild = "rings-1"; // read back by the queue
        const int kOk = 0, kNotLive = 1, kMapView = 2, kNoHousehold = 3, kSave = 4, kTravel = 7;
        static int sFaults;
        static bool sPagerOff;

        public static void Say(string line)
        {
            try { RingsNative.Say(line); } catch (Exception) { }
        }

        public static void Fault(string step, Exception e)
        {
            if (++sFaults <= 3) Say("atlas:rings FAULT step=" + step + " " + e.GetType().Name + ": " + e.Message);
            if (sFaults == 3) { sPagerOff = true; Say("atlas:rings FAULT three script faults: pager updates off for the session (veto lifted)"); try { RingsNative.Commit(kNotLive); } catch (Exception) { } }
        }

        static bool SaveInProgress()
        {
            try { return Sims3.Gameplay.UI.Responder.Instance.OptionsModel.SaveGameInProgress; } catch (Exception) { return true; }
        }

        static int LiftWhy(Household hh)
        {
            if (GameStates.IsTravelling) return kTravel;
            if (!GameStates.IsLiveState) return kNotLive;
            if (SaveInProgress()) return kSave;
            if (CameraController.IsMapViewModeEnabled()) return kMapView;
            if (hh == null) return kNoHousehold;
            return kOk;
        }

        static void Viewer(Vector3 p) { RingsNative.Viewer((int)Math.Floor(p.x), (int)Math.Floor(p.z)); }

        public static void PagerUpdate()
        {
            if (sPagerOff) return;
            try
            {
                Household hh = Household.ActiveHousehold;
                int why = LiftWhy(hh);
                RingsNative.Begin();
                if (why == kOk)
                {
                    Viewer(CameraController.GetTarget());
                    if (Sim.ActiveActor != null) Viewer(Sim.ActiveActor.Position);
                    foreach (Sim s in hh.AllActors) if (s != null) Viewer(s.Position);
                    foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
                        if (s != null && (s.SimDescription == null || s.Household == null)) Viewer(s.Position); // unknown scope counts as household
                    Lot active = LotManager.ActiveLot, home = hh.LotHome;
                    foreach (object o in LotManager.AllLots)
                    {
                        Lot lot = o as Lot;
                        if (lot == null || lot.IsWorldLot) continue;
                        Vector3 c = lot.GetCenterPosition();
                        RingsNative.Lot(lot.LotId, (int)Math.Floor(c.x), (int)Math.Floor(c.z), lot == active || lot == home ? 1 : 0);
                    }
                }
                RingsNative.Commit(why);
            }
            catch (Exception e) { Fault("pager", e); }
        }

        // PagedLots: the session is damaged (source 0); harness: TestBlock (source 3)
        public static void SaveBlock(int source, string why)
        {
            try { RingsNative.SaveBlock(source, why); } catch (Exception) { }
        }

        // PagedLots after a page-in: a RegenImposter that was blocked while the lot was paged runs now, as EA's callers do it
        public static void RegenAfterPageIn(ulong lotId)
        {
            try
            {
                if (RingsNative.RegenOwed(lotId) == 0) return;
                World.RegenImposter(lotId);
                World.SetImposterMode(false);
            }
            catch (Exception e) { Fault("regen-after-page-in", e); }
        }

        // ---- harness entry points (reflect_call) ----

        // counters, and one summary line in atlas.log
        public static Dictionary<string, object> Status()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            string[] names = { "fogApplies", "fogReapplies", "fogRestores", "vetoes", "drops", "shown", "refused", "allowed", "regenBlocked", "dirtyHeld", "faults", "quiet" };
            try
            {
                for (int i = 0; i < names.Length; i++) r[names[i]] = RingsNative.Count(i);
                r["d0"] = RingsNative.Count(100);
                r["live"] = RingsNative.Tick();
                r["scriptFaults"] = sFaults;
                RingsNative.Summary("status");
                r["ok"] = true;
            }
            catch (Exception e) { r["ok"] = false; r["error"] = e.GetType().Name; }
            return r;
        }

        // a save block set by the test (source harness-test): the next normal save is refused while it is on
        public static string TestBlock(bool on)
        {
            RingsNative.SaveBlock(3, on ? "harness test block" : null);
            return on ? "blocked" : "cleared";
        }
    }
}
