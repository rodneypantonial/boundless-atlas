// HB-4 far boat (docs/057 §6.2), [Houseboat] FarDock=1 (default 0). Rules in HouseboatCore.cs.
//
// An NPC houseboat that is unseen (HouseboatCore.Seen: the project's unseen rule; household, selected and unknown-scope
// hulls never take part, HouseboatGuard.HullHousehold over Scope.HouseholdExempt) leaves EA as a deterministic trip:
//   - a sailing hull (Status.Routing): its trip is read from EA's own route (points along Route.GetPointAtDistanceOnRoute,
//     arrival from Route.GetEstimatedTravelTime for the boat's walk style, in ticks), EA's route is cancelled (autopilot:
//     Houseboat.CancelAutopilot; a driver: its interaction queue), and on the next tick, once EA has set it stationary,
//     the hull is hidden (GameObject.RemoveFromWorld, which hides model and footprint, plus the boat's dynamic footprint);
//   - a docked or stationary hull is hidden only when a slide needs it out of the dropped column (HB-1 asks); it keeps
//     its point and status.
// Lot and deck are untouched: the houseboat lot stays in EA's strip and keeps its Sims.
// It comes back (EA's docking steps, as Gangway.CreateAndDockHouseboat: SetPosition / SetForward at the gangway's docking
// slot, AddToWorld, SetPortGangway, SetDocked) at the destination gangway on arrival while unseen, or at the computed
// point (SetPosition, AddToWorld; EA's at-sea status) when it is seen or a viewer nears that point. A seen point outside
// the live window keeps it parked; the dock fallback only happens unseen (the save).
// Save: a gate refuses a normal save while a parked hull has no place to come back; Pre puts every parked hull back in
// the world (the point when live, else the destination, else the origin gangway; no status change) so the .sims3 holds a
// vanilla hull; Post writes the trips to the sidecar (never the .sims3) and hides the hulls again. Load: a trip whose hull
// loaded where the save put it is replanned with EA's route planner to its destination's lead slot (HouseboatCore.
// TripMatches; any other trip is stale and dropped).
// A hull woken mid-trip with a destination resumes by EA's own sail: SetPortGangway(destination) as Helm.MoveToPort does,
// then Houseboat.RequestAutopilotReturnToPort (EA's ReturnToPort with no driver; EA's route sets the remaining time from
// the woken point). If EA gives up (HouseboatCore.Resume): docked at the nearest free gangway while unseen, else left
// at sea and logged. Counters in the world-quit line.
using System;
using System.Collections.Generic;
using System.Text;

using Sims3.Gameplay;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Objects.Island;
using Sims3.Gameplay.Objects.Vehicles;
using Sims3.Gameplay.Routing;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;

namespace Atlas
{
    public static class FarDock
    {
        public const string kVersion = "0.1.0-hb4";
        const int kStopWaitTicks = 30;      // sim minutes a cancelled EA route may take before the stop counts as failed
        const float kDestNearM = 40f;       // a route ending this close to the port gangway's lead or docking slot sails there

        sealed class Parked { public Houseboat Hb; public HouseboatCore.Trip T; public float Y; public int Waited; }
        static readonly Dictionary<ulong, Parked> sParked = new Dictionary<ulong, Parked>(), sStopping = new Dictionary<ulong, Parked>();
        static readonly List<HouseboatCore.Trip> sLoaded = new List<HouseboatCore.Trip>();
        static AlarmHandle sTick = AlarmHandle.kInvalidHandle;
        static string sBracket;
        sealed class Resuming { public Parked P; public int Waited; }
        static readonly Dictionary<ulong, Resuming> sResuming = new Dictionary<ulong, Resuming>();
        static int sNResumed, sNResumeAsked, sNResumeDocked, sNResumeLeft;
        static int sNParked, sNWokeSeen, sNWokeArrived, sNSaveOut, sNStops, sNStopFailed, sNNoEstimate, sNRestarted, sNReplanned, sNStale, sNSeenOutside, sNErrors;

        // ---- unseen rule ----
        public static bool Seen(Houseboat hb)
        {
            try
            {
                Vector3 p = hb.Position;
                return SeenAt(p.x, p.y, p.z, hb.InWorld && World.IsObjectOnScreen(hb.ObjectId));
            }
            catch (Exception) { return true; }
        }

        static bool SeenAt(float x, float y, float z, bool onScreen)
        {
            try
            {
                Household act = Household.ActiveHousehold;
                if (act == null) return true;   // no household to judge by: unknown, seen
                Vector3 t = CameraController.GetTarget(), c = CameraController.GetPosition();
                List<Vector3> v = new List<Vector3>();
                foreach (Sim s in act.AllActors) { if (s == null) continue; v.Add(s.Position); HouseboatGuard.AddShown(s, v); }
                if (Sim.ActiveActor != null) v.Add(Sim.ActiveActor.Position);
                float dh = float.MaxValue;
                foreach (Vector3 q in v) dh = Math.Min(dh, D(q, x, y, z));
                return HouseboatCore.Seen(CameraController.IsMapViewModeEnabled(), onScreen, D(t, x, y, z), D(c, x, y, z), HouseboatCore.Reach(c.y, t.y), dh);
            }
            catch (Exception) { return true; }
        }
        static float D(Vector3 a, float x, float y, float z) { float dx = a.x - x, dy = a.y - y, dz = a.z - z; return (float)Math.Sqrt(dx * dx + dy * dy + dz * dz); }

        // ---- leaving EA ----

        // HB-1 with FarDock=1, an unseen NPC hull in a slide's dropped column: null = parked (or already), else why not yet
        public static string ParkForSlide(Houseboat hb)
        {
            try
            {
                ulong id = hb.ObjectId.Value;
                if (sParked.ContainsKey(id)) return null;
                if (sStopping.ContainsKey(id)) return "boat-stopping (HB-4: EA's route is being cancelled; the slide retries)";
                int status = (int)hb.CurrentStatus;
                HouseboatCore.Trip t;
                bool est = status == 1 && ReadTrip(hb, hb.CurrentRoute, out t);
                switch (HouseboatCore.FarGo(false, false, status, est))
                {
                    case HouseboatCore.kParkNow: Park(hb, Still(hb)); return null;
                    case HouseboatCore.kStopFirst: BeginStop(hb); return "boat-stopping (HB-4: EA's route is being cancelled; the slide retries)";
                    case HouseboatCore.kNoEstimate: sNNoEstimate++; return "boat-no-travel-estimate (HB-4)";
                    default: return "boat-in-dropped-column (HB-4: status " + status + ")";
                }
            }
            catch (Exception e) { sNErrors++; return "boat-park-threw (HB-4: " + e.GetType().Name + ")"; }
        }

        static HouseboatCore.Trip Still(Houseboat hb)
        {
            HouseboatCore.Trip t = new HouseboatCore.Trip();
            Vector3 p = hb.Position;
            Gangway g = hb.GetPortGangway();
            t.Hull = hb.ObjectId.Value; t.Origin = g != null ? g.ObjectId.Value : 0; t.Dest = 0;
            t.Depart = t.Arrive = SimClock.CurrentTicks;
            t.Path = new float[] { p.x, p.z };
            return t;
        }

        // the trip ahead on EA's route r; false when EA has no travel estimate for it (no trip is invented)
        static bool ReadTrip(Houseboat hb, Route r, out HouseboatCore.Trip t)
        {
            t = new HouseboatCore.Trip();
            if (r == null) return false;
            float len = r.GetRouteLength(), remaining = r.GetDistanceRemaining();
            if (!(len > 0f) || float.IsNaN(remaining)) return false;
            remaining = Math.Max(0f, Math.Min(len, remaining));
            // shortcut: EA's estimate is asked for path 0 and scaled by route length; boat routes seen so far have one path
            RouteAnimationSpec spec = new RouteAnimationSpec(SimWalkStyleRules.GetLocomotionStateForWalkStyle(hb.GetBoatWalkStyle(false)), 0u, 0u, (uint)hb.GetBoatSpecies());
            float est = r.GetEstimatedTravelTime(0u, hb.ObjectId, spec);
            if (!(est > 0f) || float.IsInfinity(est)) return false;
            int n = Math.Max(2, Math.Min(64, (int)(remaining / 8f) + 2));
            float[] path = new float[n * 2];
            Vector3 tan = Vector3.Zero; int node = 0;
            for (int i = 0; i < n; i++)
            {
                Vector3 q = r.GetPointAtDistanceOnRoute(len - remaining + remaining * i / (n - 1), ref tan, ref node);
                path[2 * i] = q.x; path[2 * i + 1] = q.z;
            }
            long now = SimClock.CurrentTicks;
            Gangway g = hb.GetPortGangway();
            t.Hull = hb.ObjectId.Value; t.Origin = g != null ? g.ObjectId.Value : 0;
            t.Dest = g != null && EndsAt(g, hb, path[2 * n - 2], path[2 * n - 1]) ? g.ObjectId.Value : 0;
            t.Depart = now; t.Arrive = HouseboatCore.Arrival(now, est, len, remaining);
            t.Path = path;
            return true;
        }

        static bool EndsAt(Gangway g, Houseboat hb, float x, float z)
        {
            HouseboatInfo info = HouseboatUtils.GetInfo(hb.Size);
            foreach (Slot s in new Slot[] { info.LeadSlot, info.DockingSlot })
            {
                Vector3 p = g.GetPositionOfSlot(s);
                float dx = p.x - x, dz = p.z - z;
                if (dx * dx + dz * dz < kDestNearM * kDestNearM) return true;
            }
            return false;
        }

        static void BeginStop(Houseboat hb)
        {
            HouseboatCore.Trip t;
            if (!ReadTrip(hb, hb.CurrentRoute, out t)) { sNNoEstimate++; return; }
            Stop(hb);
            sStopping[t.Hull] = new Parked { Hb = hb, T = t, Y = hb.Position.y };
            sNStops++;
        }

        static void Stop(Houseboat hb)
        {
            Sim d = hb.GetDriver();
            if (d == null) hb.CancelAutopilot();
            else if (!Scope.HouseholdExempt(d)) d.InteractionQueue.CancelAllInteractions();
        }

        static void Park(Houseboat hb, HouseboatCore.Trip t)
        {
            float y = hb.Position.y;
            BoatRoutingComponent rc = hb.RoutingComponent as BoatRoutingComponent;
            if (rc != null) rc.DisableDynamicFootprint();
            hb.RemoveFromWorld();
            sParked[t.Hull] = new Parked { Hb = hb, T = t, Y = y };
            sNParked++;
        }

        // ---- coming back ----

        static void Show(Houseboat hb)
        {
            hb.AddToWorld();
            BoatRoutingComponent rc = hb.RoutingComponent as BoatRoutingComponent;
            if (rc != null && hb.CurrentStatus != Houseboat.Status.Routing) rc.EnableDynamicFootprint();   // as EA at load
        }

        static Gangway FreeGangway(ulong id, Houseboat hb)
        {
            if (id == 0) return null;
            Gangway g = GameObject.GetObject<Gangway>(new ObjectGuid(id));
            if (g == null || g.HasBeenDestroyed) return null;
            Houseboat other = g.GetHouseboat();
            return other == null || other == hb ? g : null;
        }

        // EA's docking steps on the existing hull; false when the gangway is gone or holds another hull
        static bool Dock(Parked p, ulong gangway, bool steps)
        {
            Gangway g = FreeGangway(gangway, p.Hb);
            if (g == null) return false;
            HouseboatInfo info = HouseboatUtils.GetInfo(p.Hb.Size);
            p.Hb.SetPosition(g.GetPositionOfSlot(info.DockingSlot));
            p.Hb.SetForward(g.GetForwardOfSlot(info.DockingSlot));
            Show(p.Hb);
            if (steps) { p.Hb.SetPortGangway(g); p.Hb.SetDocked(); }
            return true;
        }

        static void AtPoint(Parked p, float x, float z)
        {
            Vector3 q = new Vector3(x, p.Y, z);
            Vector3 from = p.Hb.Position;
            float dx = x - from.x, dz = z - from.z;
            p.Hb.SetPosition(q);
            if (dx * dx + dz * dz > 1f) p.Hb.SetForward(new Vector3(dx, 0f, dz).Normalize());
            Show(p.Hb);
        }

        static void Step(Parked p, long now)
        {
            if (p.Hb == null || p.Hb.HasBeenDestroyed) { sParked.Remove(p.T.Hull); sNStale++; return; }
            if (p.Hb.CurrentStatus == Houseboat.Status.Routing) { Stop(p.Hb); sNRestarted++; }   // EA started a route on the hidden hull
            float x, z;
            HouseboatCore.At(p.T.Path, p.T.Depart, p.T.Arrive, now, out x, out z);
            bool arrived = now >= p.T.Arrive;
            bool live = Rebase.LivePoint(x, z);
            if (SeenAt(x, p.Y, z, false))
            {
                if (!live) { sNSeenOutside++; return; }   // never a seen teleport to a dock: wait until the point is live
                if (arrived && p.T.Dest != 0 && Dock(p, p.T.Dest, true)) { sParked.Remove(p.T.Hull); sNWokeArrived++; return; }
                AtPoint(p, x, z); sParked.Remove(p.T.Hull); sNWokeSeen++;
                if (!arrived) AskResume(p);
                return;
            }
            if (arrived && p.T.Dest != 0)
            {
                Gangway g = FreeGangway(p.T.Dest, p.Hb);
                if (g == null) return;
                Vector3 d = g.GetPositionOfSlot(HouseboatUtils.GetInfo(p.Hb.Size).DockingSlot);
                if (!Rebase.LivePoint(d.x, d.z)) return;
                if (Dock(p, p.T.Dest, true)) { sParked.Remove(p.T.Hull); sNWokeArrived++; }
            }
        }

        static void AskResume(Parked p)
        {
            Gangway g = FreeGangway(p.T.Dest, p.Hb);
            if (g == null) { sNResumeLeft++; Say("atlas:fardock resume: hull 0x" + p.T.Hull.ToString("X16") + " woken mid-trip, destination gangway gone or taken: left at sea"); return; }
            p.Hb.SetPortGangway(g);
            p.Hb.RequestAutopilotReturnToPort();
            sResuming[p.T.Hull] = new Resuming { P = p };
            sNResumeAsked++;
        }

        static void StepResume(Resuming r)
        {
            Houseboat hb = r.P.Hb;
            if (hb == null || hb.HasBeenDestroyed || sParked.ContainsKey(r.P.T.Hull) || sStopping.ContainsKey(r.P.T.Hull)) { sResuming.Remove(r.P.T.Hull); return; }   // went far again: the trip owns it
            if (++r.Waited < 2) return;   // EA's one-shot function starts on a later tick
            Gangway near = null;
            float best = float.MaxValue;
            bool docked = hb.IsDocked, auto = hb.IsAutopiloting, routing = hb.CurrentStatus == Houseboat.Status.Routing, seen = Seen(hb);
            if (!docked && !auto && !routing && !seen)
            {
                Vector3 q = hb.Position;
                foreach (Gangway g in Sims3.Gameplay.Queries.GetObjects<Gangway>())
                {
                    if (FreeGangway(g == null ? 0 : g.ObjectId.Value, hb) == null) continue;
                    Vector3 d = g.Position;
                    float dd = (d.x - q.x) * (d.x - q.x) + (d.z - q.z) * (d.z - q.z);
                    if (dd < best && Rebase.LivePoint(d.x, d.z)) { best = dd; near = g; }
                }
            }
            switch (HouseboatCore.Resume(docked, auto, routing, seen, near != null))
            {
                case HouseboatCore.kResumeWait: return;
                case HouseboatCore.kResumeDone: sNResumed++; break;
                case HouseboatCore.kResumeDockNearest: if (Dock(r.P, near.ObjectId.Value, true)) sNResumeDocked++; else sNResumeLeft++; break;
                default:
                    sNResumeLeft++;
                    Say("atlas:fardock resume: EA refused the sail of hull 0x" + r.P.T.Hull.ToString("X16") + (seen ? " (seen)" : " (no free gangway)") + ": left at sea");
                    break;
            }
            sResuming.Remove(r.P.T.Hull);
        }

        static void Tick()
        {
            if (!HouseboatGuard.FarOn) return;
            long now = SimClock.CurrentTicks;
            try
            {
                if (sLoaded.Count > 0) Replan();
                foreach (Resuming r in new List<Resuming>(sResuming.Values)) StepResume(r);
                foreach (Parked p in new List<Parked>(sStopping.Values))
                {
                    if (p.Hb == null || p.Hb.HasBeenDestroyed) { sStopping.Remove(p.T.Hull); continue; }
                    if (p.Hb.CurrentStatus != Houseboat.Status.Routing)
                    {
                        sStopping.Remove(p.T.Hull);
                        if (!HouseboatGuard.HullHousehold(p.Hb) && !Seen(p.Hb)) Park(p.Hb, p.T);
                    }
                    else if (++p.Waited > kStopWaitTicks) { sStopping.Remove(p.T.Hull); sNStopFailed++; }
                }
                foreach (Houseboat hb in Sims3.Gameplay.Queries.GetObjects<Houseboat>())
                {
                    if (hb == null || hb.HasBeenDestroyed || !hb.InWorld || hb.CurrentStatus != Houseboat.Status.Routing) continue;
                    ulong id = hb.ObjectId.Value;
                    if (sParked.ContainsKey(id) || sStopping.ContainsKey(id)) continue;
                    bool hh = HouseboatGuard.HullHousehold(hb), seen = hh || Seen(hb);
                    HouseboatCore.Trip t;
                    bool est = !hh && !seen && ReadTrip(hb, hb.CurrentRoute, out t);
                    int go = HouseboatCore.FarGo(hh, seen, (int)hb.CurrentStatus, est);
                    if (go == HouseboatCore.kStopFirst) BeginStop(hb);
                    else if (go == HouseboatCore.kNoEstimate) sNNoEstimate++;
                }
                foreach (Parked p in new List<Parked>(sParked.Values)) Step(p, now);
            }
            catch (Exception e) { sNErrors++; if (sNErrors <= 3) Say("atlas:fardock tick threw " + e.GetType().Name + ": " + e.Message); }
        }

        // ---- save and load ----

        static string Key() { try { return LoadSaveManager.GetCurrentGameGuid().ToString("x16"); } catch (Exception) { return null; } }

        static int PlaceFor(Parked p, long now, out float x, out float z)
        {
            HouseboatCore.At(p.T.Path, p.T.Depart, p.T.Arrive, now, out x, out z);
            bool hasDest = FreeGangway(p.T.Dest, p.Hb) != null, hasOrigin = FreeGangway(p.T.Origin, p.Hb) != null;
            return HouseboatCore.WakePlace(now >= p.T.Arrive, hasDest, hasOrigin, Rebase.LivePoint(x, z));
        }

        static uint Gate(string kind, LoadSaveFileInfo info, bool travelling)
        {
            if (sParked.Count == 0) return 0;
            long now = SimClock.CurrentTicks;
            foreach (Parked p in sParked.Values)
            {
                float x, z;
                if (PlaceFor(p, now, out x, out z) == HouseboatCore.kWakeNot)
                {
                    Say("atlas:fardock save refused: parked hull 0x" + p.T.Hull.ToString("X16") + " has no place to come back (point outside the window, no free gangway)");
                    return SaveBracket.kRefuseCode;
                }
            }
            return 0;
        }

        static object Pre(string kind, bool travelling)
        {
            List<Parked> outNow = new List<Parked>();
            long now = SimClock.CurrentTicks;
            foreach (Parked p in new List<Parked>(sParked.Values))
            {
                try
                {
                    float x, z;
                    int w = PlaceFor(p, now, out x, out z);
                    bool ok = w == HouseboatCore.kWakeAtPoint ? Placed(p, x, z) : w == HouseboatCore.kWakeDockDest ? Dock(p, p.T.Dest, false) : w == HouseboatCore.kWakeDockOrigin && Dock(p, p.T.Origin, false);
                    if (!ok) continue;   // travel save (unrefusable) of an unplaceable hull: it stays hidden, logged by the count
                    Vector3 q = p.Hb.Position;
                    p.T.SavedX = q.x; p.T.SavedZ = q.z;
                    outNow.Add(p); sNSaveOut++;
                }
                catch (Exception) { sNErrors++; }
            }
            return outNow;
        }
        static bool Placed(Parked p, float x, float z) { AtPoint(p, x, z); return true; }

        static void Post(object token, string kind, uint result)
        {
            if (!AtlasNative.Has(AtlasNative.kHouseboat)) return; // never call a missing internal call (icall-guard-check)
            List<Parked> outNow = token as List<Parked>;
            if (outNow == null) return;
            if (result == 0)
            {
                string key = Key();
                StringBuilder b = new StringBuilder();
                foreach (Parked p in outNow) if (p.T.Path != null && p.T.Path.Length >= 4 && SimClock.CurrentTicks < p.T.Arrive) b.Append(HouseboatCore.Line(p.T)).Append('\n');
                int rc = key == null ? -1 : b.Length > 0 ? HouseboatNative.TripWrite(key, b.ToString()) : HouseboatNative.TripDelete(key);
                if (rc != 0) Say("atlas:fardock sidecar " + (b.Length > 0 ? "write" : "delete") + " failed (" + rc + ")");
            }
            foreach (Parked p in outNow)
            {
                try
                {
                    if (!HouseboatGuard.HullHousehold(p.Hb) && !Seen(p.Hb))
                    {
                        BoatRoutingComponent rc = p.Hb.RoutingComponent as BoatRoutingComponent;
                        if (rc != null) rc.DisableDynamicFootprint();
                        p.Hb.RemoveFromWorld();
                    }
                    else sParked.Remove(p.T.Hull);   // seen now: it stays where the save put it
                }
                catch (Exception) { sNErrors++; }
            }
        }

        static void ReadSidecar()
        {
            if (!AtlasNative.Has(AtlasNative.kHouseboat)) return; // never call a missing internal call (icall-guard-check)
            sLoaded.Clear();
            string key = Key();
            if (key == null) return;
            int n = HouseboatNative.TripLen(key);
            if (n <= 0) return;
            StringBuilder b = new StringBuilder(n);
            for (int i = 0; i < n; i++) { int c = HouseboatNative.TripChar(i); if (c < 0) break; b.Append((char)c); }
            foreach (string line in b.ToString().Split('\n'))
            {
                HouseboatCore.Trip t;
                if (HouseboatCore.Parse(line, out t)) sLoaded.Add(t);
            }
        }

        // a mid-trip boat replans: EA's planner from where the save put it to its destination's lead slot
        static void Replan()
        {
            foreach (HouseboatCore.Trip t in sLoaded)
            {
                try
                {
                    Houseboat hb = GameObject.GetObject<Houseboat>(new ObjectGuid(t.Hull));
                    if (hb == null || hb.HasBeenDestroyed) { sNStale++; continue; }
                    Vector3 p = hb.Position;
                    if (!HouseboatCore.TripMatches(t, t.Hull, p.x, p.z) || HouseboatGuard.HullHousehold(hb) || Seen(hb)) { sNStale++; continue; }
                    Gangway g = FreeGangway(t.Dest, hb);
                    if (g == null) { sNStale++; continue; }
                    Route r = hb.CreateRoute();
                    if (!r.PlanToSlot(g, HouseboatUtils.GetInfo(hb.Size).LeadSlot).Succeeded()) { sNStale++; continue; }
                    HouseboatCore.Trip nt;
                    if (!ReadTrip(hb, r, out nt)) { sNNoEstimate++; continue; }
                    nt.Dest = t.Dest; nt.Origin = t.Origin;
                    Park(hb, nt);
                    sNReplanned++;
                }
                catch (Exception) { sNErrors++; }
            }
            sLoaded.Clear();
        }

        // ---- lifecycle (HouseboatGuard.OnLoadFinished / WorldQuit) ----

        public static void OnLoadFinished()
        {
            if (!HouseboatGuard.FarOn) return;
            try
            {
                if (sBracket == null)
                {
                    string g = SaveBracket.RegisterGate("houseboat", 45, Gate);
                    string h = SaveBracket.Register("houseboat", 45, Pre, Post);
                    sBracket = g == null && h == null ? "ok" : (g ?? h);
                }
                ReadSidecar();
                sTick = AlarmManager.Global.AddAlarmRepeating(1f, TimeUnit.Minutes, Tick, 1f, TimeUnit.Minutes, "Atlas far dock tick", AlarmType.NeverPersisted, null);
                Say("atlas:fardock " + kVersion + " on: save bracket " + sBracket + ", sidecar trips " + sLoaded.Count);
            }
            catch (Exception e) { Say("atlas:fardock start threw " + e.GetType().Name + ": " + e.Message); }
        }

        public static void WorldQuit()
        {
            if (sTick != AlarmHandle.kInvalidHandle) { try { AlarmManager.Global.RemoveAlarm(sTick); } catch (Exception) { } }
            sTick = AlarmHandle.kInvalidHandle;
            if (sNParked + sNStops + sNReplanned + sNStale + sNErrors > 0 || sParked.Count > 0)
                Say("atlas:fardock world quit: parked now " + sParked.Count + ", parked " + sNParked + ", woken seen " + sNWokeSeen + ", arrived " + sNWokeArrived
                    + ", save placements " + sNSaveOut + ", stops " + sNStops + " (failed " + sNStopFailed + ", restarted " + sNRestarted + "), no estimate " + sNNoEstimate
                    + ", seen outside the window " + sNSeenOutside + ", resume asked " + sNResumeAsked + " (sailed " + sNResumed + ", docked nearest " + sNResumeDocked + ", left " + sNResumeLeft + ")" + ", replanned " + sNReplanned + ", stale " + sNStale + ", errors " + sNErrors);
            sParked.Clear(); sStopping.Clear(); sLoaded.Clear(); sResuming.Clear();
            sNResumed = sNResumeAsked = sNResumeDocked = sNResumeLeft = 0;
            sNParked = sNWokeSeen = sNWokeArrived = sNSaveOut = sNStops = sNStopFailed = sNNoEstimate = sNRestarted = sNReplanned = sNStale = sNSeenOutside = sNErrors = 0;
        }

        static void Say(string line)
        {
            try { if (AtlasNative.Has(AtlasNative.kHouseboat)) { HouseboatNative.Log(line); return; } } catch (Exception) { }
            AtlasNative.Say(line);
        }
    }
}
