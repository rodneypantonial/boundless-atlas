// Predictive streaming, script half (docs/050 PS-2, PS-3, PS-5, PS-6; native half native/atlas/predict.inl, pure part
// PredictCore.cs). Idle unless atlas.asi runs with [PagedLots] Probe=1, BornPaged=1 and [Stream] Predict=1
// (Native.StreamCfg(0) is then 1); off, Born.Tick keeps its reactive rule unchanged.
//
// Once a second, from Born.Tick: viewers (selected Sim, active-household Sims, unknown-scope Sims, the camera), their
// route goals and path metres left, their head and queued interaction targets' lots, the route end lot and a work or
// school start within the next sim hour feed the planner; born lots still empty are its candidates. Born.Tick then
// checks its reactive reasons in the planner's order, and only when none applies pages in the planner's head lot (a
// speculative page-in, budgeted, never while memory is under the retention trigger). The top lots are read ahead from
// the world file on the native worker; a lot whose only reason went stale (route or target changed) is cancelled.
//
// Household rule: this file only orders and times born page-ins. A lot still goes live in one step through loader A
// (publish after the last init) or EA's own path; nothing here touches a Sim, its route or its queue. A household
// wait hurries the page-in in flight after HurryMs (loader A releases everything at once: a cost, never a result).
// [Experimental] HouseholdToo has no effect.
//
// Leaks: the planner, the viewer id map and the warmed set are dropped at world quit (WorldQuit, from Born.WorldQuit),
// with their sizes in the quit line; the native worker frees its index and buffer there too.
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.ActorSystems;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Careers;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Interactions;
using Sims3.Gameplay.Interfaces;
using Sims3.Gameplay.Objects.Vehicles;
using Sims3.Gameplay.Routing;
using Sims3.SimIFace;

namespace Atlas
{
    public static partial class Native
    {
        // group 12 "stream" (native/atlas/predict.inl): switch values (0 Predict .. 9 ResumeMB), read-ahead queue and
        // cancel, counters, world quit, largest free block in MB
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int StreamCfg(int what);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int StreamWarm(ulong lotId);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int StreamCancel(ulong lotId);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int StreamCount(int what);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int StreamQuit();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int StreamHeadroom();
    }

    public static class Predict
    {
        const int kWarmTop = 4, kLines = 5;
        static readonly PredictCore.Planner sPlanner = new PredictCore.Planner();
        static readonly PredictCore.Budget sBudget = new PredictCore.Budget();
        static readonly PredictCore.Retention sRetain = new PredictCore.Retention();
        static readonly PredictCore.Limiter sLim = new PredictCore.Limiter();
        static readonly PredictCore.Ids sViewerIds = new PredictCore.Ids();
        static readonly Dictionary<ulong, bool> sWarmed = new Dictionary<ulong, bool>();
        static PredictCore.Pick sHead;
        static bool sStarted, sWasDemoting;
        static int sHeadroom = -1;
        static ulong sHeadroomUs, sSummaryUs, sCamUs;
        static float sCamX, sCamZ;
        static int sPlans, sReactive, sSpeculative, sDeferredMem, sDeferredBudget, sHurries, sCancelled, sFaults, sPromoted;

        static void Say(string line) { PagedLots.Say(line); }

        public static bool On()
        {
            if (!AtlasNative.Has(AtlasNative.kStream)) return false;   // never call a missing internal call (AtlasNative.cs)
            try
            {
                if (Native.StreamCfg(0) != 1) return false;
                if (!sStarted)
                {
                    sStarted = true;
                    sRetain.TriggerMB = Native.StreamCfg(8); sRetain.ResumeMB = Native.StreamCfg(9);
                    Say("atlas:stream script on version " + PredictCore.kVersion + " native " + Native.StreamCfg(6) + " HorizonS=" + Native.StreamCfg(2) + " HurryMs=" + Native.StreamCfg(3)
                        + " ReadAhead=" + Native.StreamCfg(1) + " Retain=" + Native.StreamCfg(7) + " TriggerMB=" + sRetain.TriggerMB + " ResumeMB=" + sRetain.ResumeMB);
                }
                return true;
            }
            catch (Exception) { return false; }
        }

        // live, unpaused play with no rebase running (pause / CAS / build / menu gating; review F4, F12)
        public static bool Allowed()
        {
            bool live, paused, cas, build;
            try
            {
                live = Sims3.Gameplay.GameStates.IsLiveState; cas = Sims3.Gameplay.GameStates.IsCasState; build = Sims3.Gameplay.GameStates.IsBuildBuyLikeState;
                paused = Sims3.Gameplay.Gameflow.CurrentGameSpeed == Sims3.SimIFace.Gameflow.GameSpeed.Pause;
            }
            catch (Exception) { return false; }
            return PredictCore.SpeculativeAllowed(live, paused, cas, build, Rebase.Busy);
        }

        // the why strings of speculative page-ins start with "predict": Born counts them as not household
        public static bool Speculative(string why) { return why != null && why.StartsWith("predict"); }

        // PS-5 hurry: a household reason waiting at least HurryMs
        // PS-5 hurry: a household reason waiting at least HurryMs (from the promotion for a promoted speculative page-in)
        public static bool Hurry(PredictCore.InFlight f, double nowMs)
        {
            if (!AtlasNative.Has(AtlasNative.kStream)) return false; // never call a missing internal call (icall-guard-check)
            if (!f.Hurry(nowMs, Native.StreamCfg(3))) return false;
            sHurries++;
            if (sLim.Take("hurry", kLines)) Say("atlas:stream hurry waited=" + (nowMs - f.StartMs).ToString("F0") + " ms why=" + f.Why + (f.Promoted ? " (promoted)" : ""));
            return true;
        }

        // a speculative page-in in flight that a household Sim now needs becomes a household page-in in place
        public static void Recheck(PredictCore.InFlight f, ulong id, double nowMs)
        {
            if (!AtlasNative.Has(AtlasNative.kStream)) return; // never call a missing internal call (icall-guard-check)
            if (f.Promoted || PredictCore.HouseholdReason(f.Why)) return;
            string hh;
            try { Lot lot = PagedLots.Find(id); hh = lot == null ? null : PagedLots.HouseholdRefusal(lot) ?? PagedLots.HurryReason(lot, Native.FarM()); }
            catch (Exception e) { hh = "check threw " + e.GetType().Name + " (unknown scope)"; }
            if (!f.Promote(hh, nowMs)) return;
            sPromoted++;
            if (sLim.Take("promote", kLines)) Say("atlas:stream promote lot=0x" + id.ToString("X16") + " why=" + hh);
        }

        static int ViewerId(ulong objectId) { return sViewerIds.Get(objectId); }

        static ulong LotOf(IGameObject o)
        {
            try { GameObject g = o as GameObject; Lot l = g != null ? g.LotCurrent : null; return l != null ? l.LotId : 0; } catch (Exception) { return 0; }
        }

        // one Sim as a viewer, with its targets (PS-2 route, PS-3 interactions and schedule)
        static void AddSim(Sim sim, int kind, Dictionary<ulong, bool> born)
        {
            PredictCore.Viewer v = new PredictCore.Viewer();
            v.Id = ViewerId(sim.ObjectId.Value); v.Kind = kind;
            Vector3 p = sim.Position; v.X = p.x; v.Z = p.z;
            List<Vector3> shown = new List<Vector3>();   // HB-0 (docs/057): a Sim on a houseboat views from its boat, not EA's strip
            HouseboatGuard.AddShown(sim, shown);
            if (shown.Count > 0) { v.X = shown[0].x; v.Z = shown[0].z; }
            float speed = sim.Parent is Vehicle ? PredictCore.kCar : PredictCore.kWalk;
            ulong routeEnd = 0;
            try
            {
                FollowRouteAction f = sim.RoutingComponent != null ? sim.RoutingComponent.GetCurrentRouteAction() as FollowRouteAction : null;
                Route r = f != null ? f.RouteToBeFollowed : null;
                Vector3 dest;
                if (r != null && r.GetDestPoint(out dest))
                {
                    v.Routing = true; v.DestX = dest.x; v.DestZ = dest.z; v.Remaining = r.GetDistanceRemaining(); v.Speed = speed;
                    Lot end = LotManager.GetLotAtPoint(dest);
                    routeEnd = end != null ? end.LotId : 0;
                }
            }
            catch (Exception) { v.Routing = false; }
            ulong head = 0;
            InteractionQueue q = sim.InteractionQueue;
            InteractionInstance h = q != null ? q.GetHeadInteraction() : null;
            if (h != null) head = LotOf(h.Target);
            sPlanner.View(v, head);
            if (routeEnd != 0 && born.ContainsKey(routeEnd)) sPlanner.Want(v.Id, routeEnd, PredictCore.Eta(v.Remaining, v.Speed));
            if (q != null)
            {
                int k = 0;
                foreach (InteractionInstance i in q.InteractionList)
                {
                    ulong lot = i != null ? LotOf(i.Target) : 0;
                    if (lot != 0 && born.ContainsKey(lot))
                    {
                        Lot l = PagedLots.Find(lot);
                        float d = l != null ? PagedLots.Dist(sim.Position, l) : 0f;
                        sPlanner.Want(v.Id, lot, k * PredictCore.kQueuedAheadS + d / speed);
                    }
                    if (++k >= PredictCore.kMaxTargetsPerViewer) break;
                }
            }
            SimDescription sd = sim.SimDescription;
            if (sd == null) return;
            Schedule(v.Id, sd.Occupation, born);
            if (sd.CareerManager != null) Schedule(v.Id, sd.CareerManager.School, born);
        }

        // a work or school start within one sim hour (60 s of play at normal speed [inferred]) wants its rabbit hole lot
        static void Schedule(int viewer, Occupation o, Dictionary<ulong, bool> born)
        {
            try
            {
                if (o == null || o.CareerLoc == null || o.CareerLoc.Owner == null) return;
                float hours = o.HoursUntilWork;
                if (hours < 0f || hours > 1f) return;
                ulong lot = LotOf(o.CareerLoc.Owner);
                if (lot != 0 && born.ContainsKey(lot)) sPlanner.Want(viewer, lot, hours * 60f);
            }
            catch (Exception) { }
        }

        // Builds the plan. Returns the born lot ids in priority order (planned lots first), for Born's reactive loop.
        public static List<ulong> Plan(float reach)
        {
            List<ulong> order = new List<ulong>();
            Dictionary<ulong, bool> born = new Dictionary<ulong, bool>();
            // Born.Tick only plans with born on; asked here too, so no path calls a missing born internal call (icall-guard-check)
            if (!AtlasNative.Has(AtlasNative.kBorn) || !AtlasNative.Has(AtlasNative.kStream)) return order;
            int n = Native.BornCount();
            for (int i = 0; i < n; i++) born[Native.BornId(i)] = true;
            sHead = null;
            try
            {
                sPlanner.Begin();
                Household hh = Household.ActiveHousehold;
                Sim selected = Sim.ActiveActor;
                Dictionary<ulong, bool> seen = new Dictionary<ulong, bool>();
                foreach (Sim sim in Sims3.Gameplay.Queries.GetObjects<Sim>())
                {
                    if (sim == null || sim.HasBeenDestroyed) continue;
                    int kind = sim == selected ? PredictCore.kSelected : sim.SimDescription == null || sim.Household == null ? PredictCore.kUnknown
                             : sim.Household == hh ? PredictCore.kHousehold : -1;
                    if (kind < 0) continue;
                    seen[sim.ObjectId.Value] = true;
                    try { AddSim(sim, kind, born); } catch (Exception) { HouseboatGuard.CountPosUnknown(); }  // one unreadable viewer no longer drops the tick; the reactive path (Born) still pages in on a throw
                }
                List<ulong> gone = new List<ulong>();
                foreach (ulong oid in sViewerIds.Keys()) if (!seen.ContainsKey(oid)) gone.Add(oid);
                foreach (ulong oid in gone) { int vid; if (sViewerIds.Remove(oid, out vid)) sPlanner.Forget(vid); }
                AddCamera();
                foreach (ulong id in born.Keys)
                {
                    Lot l = PagedLots.Find(id);
                    if (l != null) sPlanner.Add(id, l.Position.x, l.Position.z);
                }
                List<PredictCore.Pick> plan = sPlanner.Plan(reach, reach, Native.StreamCfg(2));
                sPlans++;
                foreach (ulong c in sPlanner.Cancelled) { if (sWarmed.Remove(c)) { Native.StreamCancel(c); sCancelled++; } }
                int warm = 0;
                foreach (PredictCore.Pick p in plan)
                {
                    order.Add(p.Id);
                    if (warm < kWarmTop && !sWarmed.ContainsKey(p.Id) && Native.StreamCfg(1) == 1) { if (Native.StreamWarm(p.Id) >= 0) sWarmed[p.Id] = true; warm++; }
                }
                if (plan.Count > 0) sHead = plan[0];
            }
            catch (Exception e)
            {
                sFaults++;
                if (sLim.Take("fault", kLines)) Say("atlas:stream fault plan " + e.GetType().Name + ": " + e.Message);
            }
            Dictionary<ulong, bool> inOrder = new Dictionary<ulong, bool>();
            foreach (ulong id in order) inOrder[id] = true;
            for (int i = 0; i < n; i++) { ulong id = Native.BornId(i); if (!inOrder.ContainsKey(id)) order.Add(id); }
            Summary(false);
            return order;
        }

        static void AddCamera()
        {
            Vector3 t = CameraController.GetTarget(), e = CameraController.GetPosition();
            PredictCore.Viewer c = new PredictCore.Viewer();
            c.Id = 0; c.Kind = PredictCore.kCamera; c.X = t.x; c.Z = t.z;
            ulong now = Native.Micros();
            if (sCamUs != 0 && now > sCamUs) { float dt = (now - sCamUs) / 1e6f; c.Vx = (t.x - sCamX) / dt; c.Vz = (t.z - sCamZ) / dt; }
            sCamUs = now; sCamX = t.x; sCamZ = t.z;
            float lx = t.x - e.x, lz = t.z - e.z, ln = (float)Math.Sqrt(lx * lx + lz * lz);
            if (ln > 0.5f) { c.ViewX = lx / ln; c.ViewZ = lz / ln; }
            sPlanner.View(c, 0);
        }

        // Born.Tick found no reactive reason: the planner's head lot, if the budget and the retention gate allow it
        public static ulong Next(out string why)
        {
            why = null;
            if (sHead == null || !Allowed() || !AtlasNative.Has(AtlasNative.kStream)) return 0;
            ulong now = Native.Micros();
            if (Native.StreamCfg(7) == 1)
            {
                if (sHeadroom < 0 || now - sHeadroomUs >= 2000000) { sHeadroom = Native.StreamHeadroom(); sHeadroomUs = now; sRetain.Demote(new List<PredictCore.Item>(), sHeadroom, (long)(now / 1000)); }
                if (sRetain.Demoting != sWasDemoting)
                {
                    sWasDemoting = sRetain.Demoting;
                    Say("atlas:stream retain " + (sRetain.Demoting ? "pressure" : "clear") + " largest-free=" + sHeadroom + " MB trigger=" + sRetain.TriggerMB + " resume=" + sRetain.ResumeMB + " (no demotion actuator in this build)");
                }
                if (!sRetain.AllowsSpeculative(sHeadroom)) { sDeferredMem++; return 0; }
            }
            if (!sBudget.AllowSpeculative((long)(now / 1000), false)) { sDeferredBudget++; return 0; }
            sSpeculative++;
            why = "predict " + (sHead.Cls == PredictCore.kC1 ? "C1" : sHead.Cls == PredictCore.kC2 ? "C2" : "C3") + " " + sHead.Why + " ttv=" + sHead.Ttv.ToString("F1");
            if (sLim.Take("pick", kLines)) Say("atlas:stream pick lot=0x" + sHead.Id.ToString("X16") + " " + why + " viewer=" + sHead.Viewer);
            sWarmed.Remove(sHead.Id);
            return sHead.Id;
        }

        public static void Reactive(ulong id, string why)
        {
            sReactive++;
            sWarmed.Remove(id);
            if (sLim.Take("reactive", kLines)) Say("atlas:stream reactive lot=0x" + id.ToString("X16") + " why=" + why);
        }

        static void Summary(bool force)
        {
            if (!AtlasNative.Has(AtlasNative.kStream)) return; // never call a missing internal call (icall-guard-check)
            ulong now = Native.Micros();
            if (!force && now - sSummaryUs < 60000000) return;
            sSummaryUs = now;
            Say("atlas:stream summary-script plans " + sPlans + " reactive " + sReactive + " speculative " + sSpeculative + " deferred-memory " + sDeferredMem + " deferred-budget " + sDeferredBudget
                + " cancelled " + sCancelled + " hurries " + sHurries + " promoted " + sPromoted + " epochs " + sPlanner.Epochs + " stale " + sPlanner.Stale + " faults " + sFaults + " viewers " + sPlanner.ViewerCount
                + " ids " + sViewerIds.Count + " warmed " + sWarmed.Count + " lots " + sPlanner.LotCount + " largest-free " + sHeadroom + " MB suppressed " + sLim.Suppressed
                + " | native queued " + Native.StreamCount(0) + " warmed " + Native.StreamCount(4) + " read " + Native.StreamCount(8) + " KB capped " + Native.StreamCount(6)
                + " refused " + Native.StreamCount(5) + " index " + Native.StreamCount(9) + " entries " + Native.StreamCount(10) + " KB");
        }

        // world quit (Born.WorldQuit): sizes first, then everything goes
        public static void WorldQuit()
        {
            if (!sStarted) return;
            try { Summary(true); } catch (Exception) { }
            sPlanner.Clear(); sViewerIds.Clear(); sWarmed.Clear(); sLim.Clear(); sHead = null;
            sHeadroom = -1; sHeadroomUs = sSummaryUs = sCamUs = 0; sWasDemoting = false; sRetain.Demoting = false;
            sPlans = sReactive = sSpeculative = sDeferredMem = sDeferredBudget = sHurries = sCancelled = sFaults = sPromoted = 0;
            try { if (AtlasNative.Has(AtlasNative.kStream)) Native.StreamQuit(); } catch (Exception) { }
            sStarted = false;
        }
    }
}
